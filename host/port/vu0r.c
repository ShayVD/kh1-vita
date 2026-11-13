/* The hand-written VU0 packet builders (docs/vita-port-plan.md 5.1b, 2026-11-09 "vu0-effects"): the six model
 * builders opdma.c's func_001aaf88 picks from a model's flags and keshptail's trail draw func_001b8198.  Session 62
 * left them as stubs that returned the packet pointer unchanged, so the effects drawn through them (magic,
 * particles, the trails) drew nothing.  Their C is tools/host/vu0r_translate.py's translation of the original's
 * disassembly (src/asm/vu0_render_*.s), made at build time into out/gen/vu0r_tr.c (KH1_VU0R_TR, never
 * committed): it writes exactly the packets the original writes, so the DMA walk, renderer B and the GS worker
 * take them as they are.
 *
 * Each builder has a switch, bit n of kh1_vu0r_on (config.txt vu0r=, host KH1_HOST_VU0R; default all on), in the
 * order below; a builder switched off is the old stub (nothing drawn).  kh1_vu0r_calls counts the calls of each
 * (on or off), for the log's line.
 *
 * The builders of models with flag 4 (func_001b3870, func_001b6910) and the trail draw send what they built in
 * the scratchpad to the GS themselves, by writing DMA channel 2's registers (TADR, QWC, CHCR) after waiting for
 * it to be idle; the others copy each block they built in the scratchpad out to the packet buffer with channel 8
 * (from the scratchpad: SADR, MADR, QWC, CHCR).  kh1_vu0r_hw_rd / _wr take
 * those accesses: the channels are always idle (the port's sends are done when they return), a CHCR write that
 * starts channel 8 copies the block at once, and one that starts channel 2 is the platform's GIF send (PlatDmaPutGifTadr / PlatDmaPutGifChcr, as the overlays'
 * draw-list nodes are sent: plat_null.c).  Not part of the PS2 build. */
#include "common.h"
#include "platform/vu.h"
#include "platform/dma.h"
#include "platform/gs.h"
#include "vu0r_ops.h"
#include "platform/deep_profile.h"
#include "vu0r_params.h"
#include "platform/vu1.h"
#include <stdio.h>

extern u8 *D_00616224;
void PlatDmaPutGifChcr(u32 v);
void PlatDmaPutGifQwc(u32 v);
void PlatDmaPutGifTadr(u32 v);

/* the builders, in kh1_vu0r_on's bit order */
static const char *const vu0r_names[7] = {"ab0e0", "ae010", "afac0", "b1ab8", "b3870", "b6910", "b8198"};
int kh1_vu0r_on = 0xff; /* bit 7: func_001aa1f8, the 16 x 16 image loads */
int kh1_vu0r_mat = 1;
u32 kh1_vu0r_mat_native, kh1_vu0r_mat_fallback;
u32 kh1_vu0r_mat_mac_native, kh1_vu0r_mat_mac_fallback;
int kh1_vu0r_cover=1;
u32 kh1_vu0r_cover_hits[KH1_VU0R_COVER_POINTS];
static const u32 cover_pc[]={
#define VU0R_COVER(id,pc) pc,
#include "vu0r_cover.def"
#undef VU0R_COVER
};
typedef char cover_size_check[(sizeof cover_pc/sizeof cover_pc[0]==KH1_VU0R_COVER_POINTS)?1:-1];
u32 kh1_vu0r_calls[7];
u32 kh1_vu0r_bytes[7]; /* the packet bytes each one wrote */
u32 kh1_vu0r_gif;      /* channel 2 sends started by register */
u32 kh1_vu0r_fails;
static u32 hw_unknown;
/* 2026-11-11 (vu0-native): config vu0rtime=1 (host KH1_HOST_VU0RTIME; opt-in, default 0) times each builder's calls
 * and, inside them, the channel-2 sends they start by register (kh1_vu1_clock's microseconds), for the log's line.
 * kh1_vu0r_b8198_kind counts func_001b8198's calls by the loop they take (bit 3 of the source's flags: four
 * vertices a sprite; the param's 0xc00 bits: the fog form; its +28: a second matrix) and their sprites */
int kh1_vu0r_time;
u32 kh1_vu0r_us[7], kh1_vu0r_gif_us;
u32 kh1_vu0r_b8198_kind[6], kh1_vu0r_b8198_sprites;

#ifdef KH1_VU0R_TR
#include "vu0r_tr.c"
/* host/port/vu0r_fast.c: the same translation with the ops inline and in NEON; kh1_vu0r_fast (config vu0rfast=,
 * host KH1_HOST_VU0RFAST; default 1) picks it */
u32 kh1_vu0rf_func_001ab0e0(u32, u32);
u32 kh1_vu0rf_func_001ae010(u32, u32);
u32 kh1_vu0rf_func_001afac0(u32, u32);
u32 kh1_vu0rf_func_001b1ab8(u32, u32);
u32 kh1_vu0rf_func_001b3870(u32, u32);
u32 kh1_vu0rf_func_001b6910(u32, u32);
u32 kh1_vu0rf_func_001b8198(u32, u32, u32);
#endif
int kh1_vu0r_fast = 1;
/* 2026-11-13 (busy-profile): vu0r_ops.h vn_flags, the flagged FMACs' MAC / status flags in NEON (config vu0rflags=,
 * host KH1_HOST_VU0RFLAGS) */
int kh1_vu0r_nflags = 1;
/* 2026-11-13 (busy-profile): vu0r_ops.h vu_clipw2 / 3 / 4, a run of vclipw judged in NEON and moved once (config
 * vu0rclip=, host KH1_HOST_VU0RCLIP) */
int kh1_vu0r_nclip = 1;
/* 2026-11-11 (vu0-native): host/port/vu0r_native.c's hand-written builders in place of the translation, by vu0r='s
 * bits (0x10 func_001b3870, 0x40 func_001b8198; config vu0rnat=, host KH1_HOST_VU0RNAT; default both, 0 for the
 * translation).  The same packets, register writes and PlatVu0 (tests/host/vu0r_native_test.c) */
int kh1_vu0r_nat = 0x50;
/* config vu0rnatab=1 (opt-in): each log window (each kh1_vu0r_line) flips vu0rnat between 0 and the configured mask,
 * so one run alternates the translation and the native builders over the same scenes (the line says which ran) */
int kh1_vu0r_natab;
u32 kh1_vu0rn_func_001b3870(u32, u32);
u32 kh1_vu0rn_func_001b8198(u32, u32, u32);
extern u32 kh1_vu0rn_b8198_drawn, kh1_vu0rn_b3870_cmds[9], kh1_vu0rn_b3870_tris;
/* host check (KH1_HOST_VU0RCHECK=N, host/null/main.c): a running FNV-1a of every builder's packet bytes and the VU0
 * registers it leaves, and of the PPP batches' GIF streams (host/port/ppp.c), printed every N frames, so vu0rfast=0
 * and 1 (or any later change to the builders) can be compared output for output.  The packets' DMA tags hold
 * addresses: compare runs of one binary (the GS digests compare across builds) */
int kh1_vu0r_check;
u32 kh1_vu0r_digest = 2166136261u;
void kh1_vu0r_hash(const void *p, u32 n) {
    const u8 *b = (const u8 *)p;
    u32 h = kh1_vu0r_digest;
    while (n--) h = (h ^ *b++) * 16777619u;
    kh1_vu0r_digest = h;
}

void kh1_vu0r_fail(const char *fn, u32 pc) {
    if (kh1_vu0r_fails++ < 8)
        printf("kh1-vu0r: %s at 0x%08X: the original's error path (a full packet or an unknown case)\n", fn, pc);
}

/* channel 2's TADR as the builders write it: the scratchpad's address with bit 31 (the EE's "from the scratchpad");
 * the port's scratchpad is the plain buffer PlatSpr (dma.h), whose address may or may not have bit 31 */
static u32 spr_addr(u32 v) {
    u32 lo = (u32)(kh1_uptr)PlatSpr, hi = lo + sizeof PlatSpr;
    if (v >= lo && v < hi)
        return v;
    if ((v & 0x7fffffffu) >= (lo & 0x7fffffffu) && (v & 0x7fffffffu) < (hi & 0x7fffffffu))
        return (v & 0x7fffffffu) | (lo & 0x80000000u);
    return v;
}

static u32 gif_regs[4]; /* CHCR, MADR, QWC, TADR as last written */
static u32 spr_regs[4]; /* channel 8 (from the scratchpad): CHCR, MADR, QWC, SADR */
u32 kh1_vu0r_fromspr, kh1_vu0r_fromspr_qw;

/* channel 8 started: QWC quadwords from the scratchpad at SADR to main memory at MADR, at once (normal mode, what
 * the model builders use: each block they built in the scratchpad goes out to the packet buffer that way) */
static void fromspr(void) {
    u32 lo = (u32)(kh1_uptr)PlatSpr, sadr = spr_regs[3], n = spr_regs[2] * 16;
    u8 *src;
    if (sadr - lo < sizeof PlatSpr)
        sadr -= lo;
    sadr &= 0x3ff0;
    if (sadr + n > sizeof PlatSpr) {
        if (hw_unknown++ < 8)
            printf("kh1-vu0r: channel 8: %u bytes from scratchpad offset 0x%x run past its end\n", n, sadr);
        n = sizeof PlatSpr - sadr;
    }
    src = PlatSpr + sadr;
    __builtin_memcpy(VR_P(spr_regs[1]), src, n);
    kh1_vu0r_fromspr++;
    kh1_vu0r_fromspr_qw += n >> 4;
}

u32 kh1_vu0r_hw_rd(u32 a) {
    if (a == 0x1000A000u || a == 0x1000D000u)
        return a == 0x1000A000u ? gif_regs[0] & ~0x100u : spr_regs[0]; /* idle: STR clear */
    if (a == 0x1000A030u)
        return gif_regs[3];
    if (a == 0x1000D010u || a == 0x1000D020u || a == 0x1000D080u)
        return spr_regs[a == 0x1000D010u ? 1 : a == 0x1000D020u ? 2 : 3];
    if (hw_unknown++ < 8)
        printf("kh1-vu0r: read of 0x%08X not modelled (0)\n", a);
    return 0;
}

void kh1_vu0r_hw_wr(u32 a, u32 v) {
    switch (a) {
    case 0x1000A030u:
        gif_regs[3] = spr_addr(v);
        PlatDmaPutGifTadr(gif_regs[3]);
        return;
    case 0x1000A020u:
        gif_regs[2] = v;
        PlatDmaPutGifQwc(v);
        return;
    case 0x1000A010u:
        gif_regs[1] = v;
        return;
    case 0x1000D010u:
        spr_regs[1] = v;
        return;
    case 0x1000D020u:
        spr_regs[2] = v & 0xffff;
        return;
    case 0x1000D080u:
        spr_regs[3] = v;
        return;
    case 0x1000D000u:
        spr_regs[0] = v & ~0x100u;
        if (v & 0x100) {
            if ((v >> 2 & 3) != 0 && hw_unknown++ < 8)
                printf("kh1-vu0r: channel 8 started in mode %u (only normal mode is modelled)\n", v >> 2 & 3);
            fromspr();
        }
        return;
    case 0x1000A000u:
        gif_regs[0] = v;
        if (v & 0x100) {
            u32 t0_ = kh1_vu0r_time && kh1_vu1_clock ? kh1_vu1_clock() : 0;
            kh1_vu0r_gif++;
            if ((v >> 2 & 3) != 1 && hw_unknown++ < 8)
                printf("kh1-vu0r: channel 2 started in mode %u (only chains are modelled)\n", v >> 2 & 3);
            PlatDmaPutGifChcr(v);
            if (kh1_vu0r_time && kh1_vu1_clock)
                kh1_vu0r_gif_us += kh1_vu1_clock() - t0_;
        }
        return;
    }
    if (hw_unknown++ < 8)
        printf("kh1-vu0r: write of 0x%08X to 0x%08X not modelled\n", v, a);
}

/* One builder: the translation when it is there and switched on, else the stub (the packet pointer unchanged). */
#ifdef KH1_VU0R_TR
#define VU0R_CALL(i, call)                                                                                            \
    do {                                                                                                              \
        u8 *p0_ = D_00616224, *r_;                                                                                    \
        Kh1ProfileScope timer_;                                                                                       \
        u8 aligned_params_[KH1_VU0R_PARAM_BYTES] ALIGNED(16);                                                           \
        u32 us_ = 0;                                                                                                  \
        kh1_vu0r_calls[i]++;                                                                                          \
        if (!(kh1_vu0r_on >> (i) & 1))                                                                                \
            return D_00616224;                                                                                        \
        timer_ = kh1_profile_scope_begin();                                                                            \
        if (kh1_vu0r_time && kh1_vu1_clock)                                                                           \
            us_ = kh1_vu1_clock();                                                                                    \
        if((i)<6) p=kh1_vu0r_align_params(p,aligned_params_);                                                           \
        r_ = (u8 *)(kh1_uptr)(call);                                                                                  \
        if (kh1_vu0r_time && kh1_vu1_clock)                                                                           \
            kh1_vu0r_us[i] += kh1_vu1_clock() - us_;                                                                  \
        kh1_profile_scope_end(i,timer_);                                                                               \
        if (r_ > p0_)                                                                                                 \
            kh1_vu0r_bytes[i] += r_ - p0_;                                                                            \
        if (kh1_vu0r_check) {                                                                                         \
            if (r_ > p0_ && r_ - p0_ < (1 << 20))                                                                     \
                kh1_vu0r_hash(p0_, (u32)(r_ - p0_));                                                                  \
            kh1_vu0r_hash(&PlatVu0, sizeof PlatVu0);                                                                  \
        }                                                                                                             \
        return r_;                                                                                                    \
    } while (0)
#else
#define VU0R_CALL(i, call)                                                                                            \
    do {                                                                                                              \
        kh1_vu0r_calls[i]++;                                                                                          \
        return D_00616224;                                                                                            \
    } while (0)
#endif

u8 *func_001ab0e0(void *m, void *p) { VU0R_CALL(0, (kh1_vu0r_fast ? kh1_vu0rf_func_001ab0e0 : kh1_vu0r_func_001ab0e0)((u32)(kh1_uptr)m, (u32)(kh1_uptr)p)); }
u8 *func_001ae010(void *m, void *p) { VU0R_CALL(1, (kh1_vu0r_fast ? kh1_vu0rf_func_001ae010 : kh1_vu0r_func_001ae010)((u32)(kh1_uptr)m, (u32)(kh1_uptr)p)); }
u8 *func_001afac0(void *m, void *p) { VU0R_CALL(2, (kh1_vu0r_fast ? kh1_vu0rf_func_001afac0 : kh1_vu0r_func_001afac0)((u32)(kh1_uptr)m, (u32)(kh1_uptr)p)); }
u8 *func_001b1ab8(void *m, void *p) { VU0R_CALL(3, (kh1_vu0r_fast ? kh1_vu0rf_func_001b1ab8 : kh1_vu0r_func_001b1ab8)((u32)(kh1_uptr)m, (u32)(kh1_uptr)p)); }
u8 *func_001b3870(void *m, void *p) {
    VU0R_CALL(4, (kh1_vu0r_nat & 0x10 ? kh1_vu0rn_func_001b3870 : kh1_vu0r_fast ? kh1_vu0rf_func_001b3870
                                                                                : kh1_vu0r_func_001b3870)((u32)(kh1_uptr)m, (u32)(kh1_uptr)p));
}
u8 *func_001b6910(void *m, void *p) { VU0R_CALL(5, (kh1_vu0r_fast ? kh1_vu0rf_func_001b6910 : kh1_vu0r_func_001b6910)((u32)(kh1_uptr)m, (u32)(kh1_uptr)p)); }
u8 *func_001b8198(void *src, void *p, s32 n) {
    if (kh1_vu0r_time) {
        u16 sf = *(u16 *)src, pf = *(u16 *)((u8 *)p + 2);
        kh1_vu0r_b8198_kind[(sf & 8 ? 3 : 0) + (pf & 0xc00 ? 0 : *(u32 *)((u8 *)p + 28) ? 1 : 2)]++;
        kh1_vu0r_b8198_sprites += *(u16 *)((u8 *)src + 2);
    }
    VU0R_CALL(6, (kh1_vu0r_nat & 0x40 ? kh1_vu0rn_func_001b8198 : kh1_vu0r_fast ? kh1_vu0rf_func_001b8198
                                                                                : kh1_vu0r_func_001b8198)((u32)(kh1_uptr)src, (u32)(kh1_uptr)p, (u32)n));
}

/* func_001aa1f8 (src, n, dbp, sync), written by hand from text_001aa1f8.s (~100 instructions): n (at most 16)
 * 16 x 16 PSMCT32 images, 1 KiB each one after another from src, to GS memory at dbp, dbp + 4, ... (DBW 1), as one
 * chain built in the scratchpad (func_001aa950(2048)) and sent on channel 2: a REF to the first five quadwords of
 * a LoadImage packet (the A+D GIF tag, BITBLTBUF, TRXPOS, TRXREG, TRXDIR), then per image a CNT of a one-register
 * A+D GIF tag with BITBLTBUF's DBP replaced and the LoadImage's IMAGE GIF tag, and a REF to the image's 64
 * quadwords; an END.  sync: wait for the path.  The original sends with bit 31 on the scratchpad addresses; the
 * port's tags hold plain pointers (PLAT_DMA_SPR_ADDR).  Bit 7 of kh1_vu0r_on (0x80); off: nothing loaded. */
s32 func_001aa950(s32 n);
void func_001aa9d0(void);
u32 kh1_vu0r_img_calls, kh1_vu0r_img_n;
s32 func_001aa1f8(s32 src, u8 n, u16 dbp, s32 sync) {
    u32 *lp, *t;
    u32 i;
    kh1_vu0r_img_calls++;
    if (n >= 17 || !(kh1_vu0r_on & 0x80))
        return 0;
    kh1_vu0r_img_n += n;
    lp = (u32 *)(kh1_uptr)(u32)func_001aa950(2048);
    PlatGsSetDefLoadImage(lp, (s16)dbp, 1, 0, 0, 0, 16, 16);
    /* the IMAGE tag: libgraph's sceGsSetDefLoadImage sets its NLOOP (here 64: 16 x 16 x 4 bytes) and EOP; the
     * port's sets them in PlatGsExecLoadImage, which is not called here */
    lp[20] = 64 | 1u << 15;
    lp[21] = 2u << 26;
    t = lp + 64; /* +256 */
    t[0] = 0x30000005;
    t[1] = PLAT_DMA_SPR_ADDR(lp);
    t[2] = t[3] = 0;
    t += 4;
    for (i = 0; i < n; i++, t += 20) {
        t[0] = 0x10000003;
        t[1] = t[2] = t[3] = 0;
        t[4] = 0x8001;
        t[5] = 0x10000000;
        t[6] = 14;
        t[7] = 0;
        __builtin_memcpy(t + 8, lp + 4, 16);
        *(u16 *)(t + 9) = (u16)(dbp + 4 * i);
        __builtin_memcpy(t + 12, lp + 20, 16);
        t[16] = 0x30000040;
        t[17] = (u32)src + 1024 * i;
        t[18] = t[19] = 0;
    }
    t[0] = 0x70000000;
    t[1] = t[2] = t[3] = 0;
    kh1_vu0r_hw_wr(0x1000A020u, 0);
    kh1_vu0r_hw_wr(0x1000A030u, PLAT_DMA_SPR_ADDR(lp + 64));
    kh1_vu0r_hw_wr(0x1000A000u, 0x105);
    if (sync)
        PlatGsSyncPath(0, 0);
    func_001aa9d0();
    return 0;
}

/* The log's line: each builder's calls and packet KiB since the last line ("-" when switched off). */
int kh1_vu0r_line(char *buf, int n) {
    static u32 c0[7], b0[7], g0, i0, n0, f0, q0, mn0, mf0, mcn0, mcf0;
    int i, k;
    k = snprintf(buf, n, "vu0r=0x%02x%s%s:", kh1_vu0r_on, kh1_vu0r_fast ? " fast" : "",
#ifdef KH1_VU0R_TR
                 ""
#else
                 " (no translation: stubs)"
#endif
    );
    for (i = 0; i < 7 && k < n; i++) {
        k += snprintf(buf + k, n - k, " %s %u%s/%uK", vu0r_names[i], kh1_vu0r_calls[i] - c0[i],
                      kh1_vu0r_on >> i & 1 ? "" : "-", (kh1_vu0r_bytes[i] - b0[i]) >> 10);
        c0[i] = kh1_vu0r_calls[i];
        b0[i] = kh1_vu0r_bytes[i];
    }
    if (k < n)
        k += snprintf(buf + k, n - k, ", %u GIF sends by register, %u copies out of the scratchpad (%u KiB), %u image "
                      "loads (%u images)", kh1_vu0r_gif - g0, kh1_vu0r_fromspr - f0, (kh1_vu0r_fromspr_qw - q0) >> 6,
                      kh1_vu0r_img_calls - i0, kh1_vu0r_img_n - n0);
    f0 = kh1_vu0r_fromspr;
    q0 = kh1_vu0r_fromspr_qw;
    g0 = kh1_vu0r_gif;
    i0 = kh1_vu0r_img_calls;
    n0 = kh1_vu0r_img_n;
    if (k < n)
        k += snprintf(buf + k, n - k, "; vu0rmat=%d: %u NEON transforms, %u scalar transforms",
                      kh1_vu0r_mat,kh1_vu0r_mat_native-mn0,kh1_vu0r_mat_fallback-mf0);
    mn0=kh1_vu0r_mat_native;
    mf0=kh1_vu0r_mat_fallback;
    if(k<n)k+=snprintf(buf+k,n-k,"; MAC subset %u NEON/%u scalar",
                       kh1_vu0r_mat_mac_native-mcn0,kh1_vu0r_mat_mac_fallback-mcf0);
    mcn0=kh1_vu0r_mat_mac_native;
    mcf0=kh1_vu0r_mat_mac_fallback;
    if (k < n) {
        static u32 sd0, cm0, tr0;
        u32 cm = 0;
        for (i = 0; i < 9; i++)
            cm += kh1_vu0rn_b3870_cmds[i];
        static int mask_;
        k += snprintf(buf + k, n - k, "; vu0rnat=0x%x: b8198 %u sprites, b3870 %u commands %u triangles", kh1_vu0r_nat,
                      kh1_vu0rn_b8198_drawn - sd0, cm - cm0, kh1_vu0rn_b3870_tris - tr0);
        sd0 = kh1_vu0rn_b8198_drawn, cm0 = cm, tr0 = kh1_vu0rn_b3870_tris;
        if (kh1_vu0r_natab) {
            if (!mask_)
                mask_ = kh1_vu0r_nat ? kh1_vu0r_nat : 0x50;
            kh1_vu0r_nat = kh1_vu0r_nat ? 0 : mask_;
            if (k < n)
                k += snprintf(buf + k, n - k, " (vu0rnatab: next window 0x%x)", kh1_vu0r_nat);
        }
    }
    if (kh1_vu0r_time && k < n) {
        static u32 u0[7], gu0, kd0[6], sp0;
        k += snprintf(buf + k, n - k, "; vu0rtime: b3870 %u ms, b8198 %u ms, others %u ms, of which %u ms in their "
                      "channel-2 sends; b8198 kinds %u/%u/%u %u/%u/%u, %u sprites", (kh1_vu0r_us[4] - u0[4]) / 1000,
                      (kh1_vu0r_us[6] - u0[6]) / 1000,
                      (kh1_vu0r_us[0] - u0[0] + kh1_vu0r_us[1] - u0[1] + kh1_vu0r_us[2] - u0[2] + kh1_vu0r_us[3] -
                       u0[3] + kh1_vu0r_us[5] - u0[5]) / 1000, (kh1_vu0r_gif_us - gu0) / 1000,
                      kh1_vu0r_b8198_kind[0] - kd0[0], kh1_vu0r_b8198_kind[1] - kd0[1], kh1_vu0r_b8198_kind[2] - kd0[2],
                      kh1_vu0r_b8198_kind[3] - kd0[3], kh1_vu0r_b8198_kind[4] - kd0[4], kh1_vu0r_b8198_kind[5] - kd0[5],
                      kh1_vu0r_b8198_sprites - sp0);
        for (i = 0; i < 7; i++)
            u0[i] = kh1_vu0r_us[i];
        for (i = 0; i < 6; i++)
            kd0[i] = kh1_vu0r_b8198_kind[i];
        gu0 = kh1_vu0r_gif_us;
        sp0 = kh1_vu0r_b8198_sprites;
    }
    return k;
}

int kh1_vu0r_coverage_line(char *buf,int n) {
    static u32 previous[KH1_VU0R_COVER_POINTS];
    u32 i,changed=0;
    int k=snprintf(buf,n,"b3870 coverage (vu0rcover=%d):",kh1_vu0r_cover);
    for(i=0;i<KH1_VU0R_COVER_POINTS;i++) {
        u32 now=kh1_vu0r_cover_hits[i],delta=now-previous[i];
        previous[i]=now;
        if(delta) {
            changed++;
            if(k<n)k+=snprintf(buf+k,n-k," %08x=%u",cover_pc[i],delta);
        }
    }
    if(!changed && k<n)k+=snprintf(buf+k,n-k," none");
    return k;
}
