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
 * it to be idle; the others wait for channel 8 (from the scratchpad) the same way.  kh1_vu0r_hw_rd / _wr take
 * those accesses: the channels are always idle (the port's sends are done when they return) and a CHCR write
 * that starts channel 2 is the platform's GIF send (PlatDmaPutGifTadr / PlatDmaPutGifChcr, as the overlays'
 * draw-list nodes are sent: plat_null.c).  Not part of the PS2 build. */
#include "common.h"
#include "platform/vu.h"
#include "platform/dma.h"
#include "vu0r_ops.h"
#include <stdio.h>

extern u8 *D_00616224;
void PlatDmaPutGifChcr(u32 v);
void PlatDmaPutGifQwc(u32 v);
void PlatDmaPutGifTadr(u32 v);

/* the builders, in kh1_vu0r_on's bit order */
static const char *const vu0r_names[7] = {"ab0e0", "ae010", "afac0", "b1ab8", "b3870", "b6910", "b8198"};
int kh1_vu0r_on = 0x7f;
u32 kh1_vu0r_calls[7];
u32 kh1_vu0r_bytes[7]; /* the packet bytes each one wrote */
u32 kh1_vu0r_gif;      /* channel 2 sends started by register */
u32 kh1_vu0r_fails;
static u32 hw_unknown;

#ifdef KH1_VU0R_TR
#include "vu0r_tr.c"
#endif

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

u32 kh1_vu0r_hw_rd(u32 a) {
    if (a == 0x1000A000u || a == 0x1000D000u)
        return a == 0x1000A000u ? gif_regs[0] & ~0x100u : 0; /* idle: STR clear */
    if (a == 0x1000A030u)
        return gif_regs[3];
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
    case 0x1000A000u:
        gif_regs[0] = v;
        if (v & 0x100) {
            kh1_vu0r_gif++;
            if ((v >> 2 & 3) != 1 && hw_unknown++ < 8)
                printf("kh1-vu0r: channel 2 started in mode %u (only chains are modelled)\n", v >> 2 & 3);
            PlatDmaPutGifChcr(v);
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
        kh1_vu0r_calls[i]++;                                                                                          \
        if (!(kh1_vu0r_on >> (i) & 1))                                                                                \
            return D_00616224;                                                                                        \
        r_ = (u8 *)(kh1_uptr)(call);                                                                                  \
        if (r_ > p0_)                                                                                                 \
            kh1_vu0r_bytes[i] += r_ - p0_;                                                                            \
        return r_;                                                                                                    \
    } while (0)
#else
#define VU0R_CALL(i, call)                                                                                            \
    do {                                                                                                              \
        kh1_vu0r_calls[i]++;                                                                                          \
        return D_00616224;                                                                                            \
    } while (0)
#endif

u8 *func_001ab0e0(void *m, void *p) { VU0R_CALL(0, kh1_vu0r_func_001ab0e0((u32)(kh1_uptr)m, (u32)(kh1_uptr)p)); }
u8 *func_001ae010(void *m, void *p) { VU0R_CALL(1, kh1_vu0r_func_001ae010((u32)(kh1_uptr)m, (u32)(kh1_uptr)p)); }
u8 *func_001afac0(void *m, void *p) { VU0R_CALL(2, kh1_vu0r_func_001afac0((u32)(kh1_uptr)m, (u32)(kh1_uptr)p)); }
u8 *func_001b1ab8(void *m, void *p) { VU0R_CALL(3, kh1_vu0r_func_001b1ab8((u32)(kh1_uptr)m, (u32)(kh1_uptr)p)); }
u8 *func_001b3870(void *m, void *p) { VU0R_CALL(4, kh1_vu0r_func_001b3870((u32)(kh1_uptr)m, (u32)(kh1_uptr)p)); }
u8 *func_001b6910(void *m, void *p) { VU0R_CALL(5, kh1_vu0r_func_001b6910((u32)(kh1_uptr)m, (u32)(kh1_uptr)p)); }
u8 *func_001b8198(void *src, void *p, s32 n) {
    VU0R_CALL(6, kh1_vu0r_func_001b8198((u32)(kh1_uptr)src, (u32)(kh1_uptr)p, (u32)n));
}

/* The log's line: each builder's calls and packet KiB since the last line ("-" when switched off). */
int kh1_vu0r_line(char *buf, int n) {
    static u32 c0[7], b0[7], g0;
    int i, k;
    k = snprintf(buf, n, "vu0r=0x%02x%s:", kh1_vu0r_on,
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
        k += snprintf(buf + k, n - k, ", %u GIF sends by register", kh1_vu0r_gif - g0);
    g0 = kh1_vu0r_gif;
    return k;
}
