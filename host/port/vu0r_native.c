/* The VU0 packet builders that run in every effects scene, written by hand as whole C functions (2026-11-11,
 * vu0-native; docs/native-plan.md "The VU0 builders as native C").
 *
 * host/port/vu0r.c runs the seven builders of src/asm/vu0_render_*.s as tools/host/vu0r_translate.py's translation:
 * every VU0 instruction an op on the global register file PlatVu0 and every EE instruction one on a pair of u64
 * halves.  The user's logs (0.2.0: func_001b8198 933,175 calls, func_001b3870 174,141, the other five none) say which
 * ones matter.  Here they are C with the VU registers in locals (host/port/vu0r_v4.h: NEON on the Vita), the EE's
 * integer side as plain 32-bit C, and the control flow as loops; vu0r.c calls these instead of the translation when
 * config vu0rnat= (host KH1_HOST_VU0RNAT) has the builder's bit, as vu0r= numbers them (0x10 func_001b3870, 0x40
 * func_001b8198; default both).
 *
 * Each one writes what the translation writes, bit for bit: the packet, the globals, the same channel-2 register
 * writes in the same order, the return value, and PlatVu0 as the translation leaves it (every VF register it
 * writes, ACC, Q with the divider's latency, the MAC / status flags of its last flagged FMAC and the sticky bits of
 * all of them, the clip flags of its last vclipw).  tests/host/vu0r_native_test.c checks that against the
 * translation on random inputs, x86 and ARM (qemu); vu0r.c's host check (KH1_HOST_VU0RCHECK) digests both on the
 * game's routes.  Not part of the PS2 build. */
#include "common.h"
#include "platform/view.h"
#include "platform/vu.h"
#include "vu0r_ops.h"
#include "vu0r_v4.h"
#include "platform/b3870mesh.h"
#include "platform/pppnat.h"
/* #226 (KH1_HOST_B3870GPU, b3870mesh.c): the host's stand-in for b3870gpu=1 in profiles */
extern int kh1_b3870_host;
const KH1B3870GpuMesh *kh1_b3870_host_begin(u32 s2, u32 prm);
void kh1_b3870_host_cmd(const KH1B3870GpuMesh *g, u32 prm, u32 c);
void kh1_b3870_host_mark(int on);
/* #268 (b3870mesh.c): why a call is refused the GPU path, by calls, work and time */
unsigned long long kh1_b3870_why_begin(void);
void kh1_b3870_why_end(unsigned long long t0, u32 nv, u32 nq, u32 nc);

extern u8 *D_00616224;
extern u8 D_00372800[];
extern u8 D_00372EA0[];
extern u8 D_00372EA8[];
extern u8 D_003730A0[];
extern u8 D_00616228[];
extern u8 D_00616230[];
extern u8 D_0061E830[];
extern u8 D_0061E860[];
extern u8 D_0061EEA0[];

/* tests/host/vu0r_native_test.c compiles faults in with KH1_VU0RN_BREAK=n to see each caught */
#ifndef KH1_VU0RN_BREAK
#define KH1_VU0RN_BREAK 0
#endif

/* memory as the game sees it: 32-bit addresses (vu0r_ops.h VR_P) */
#define P8(a) ((u8 *)VR_P(a))
#define LW(a) vr_lw((u32)(a))
#define SW(a, v) vr_sw((u32)(a), (u32)(v))
#define SD(a, v) vr_sd64((u32)(a), (u64)(v))
#define LH(a) (*(s16 *)VR_P(a))
#define LHU(a) (*(u16 *)VR_P(a))
#define ADR(sym) ((u32)(kh1_uptr)(sym))
/* sq / sqc2: 16 bytes at the address rounded down to 16 */
#define SQ(a, v) v4_st(VR_P((u32)(a) & ~15u), v)
/* lq / lqc2: 16 bytes from the address rounded down to 16 */
#define LQ(a) v4_ld(VR_P((u32)(a) & ~15u))
#define SQW(a, lo, hi)                                                                                                 \
    do {                                                                                                               \
        u32 sqw_ = (u32)(a) & ~15u;                                                                                    \
        vr_sd64(sqw_, lo);                                                                                             \
        vr_sd64(sqw_ + 8, hi);                                                                                         \
    } while (0)

/* ---- func_001b8198: the sprite and trail list (keshptail, kelns, keshptailx) ----
 *
 * func_001b8198(src, prm, n): src is a list of sprites (+0 flags: bit 3 four corners a sprite, else two; +2 the
 * count; +4 the colours' offset, 8 bytes a sprite; +16 the GIF tag's base; +32 the corners, s16 x / y pairs in
 * 1/16ths and an ST pair in 1/4096ths, 16 or 24 bytes a sprite); prm (+2 flags, +4 a colour scale, +8 / +10 two
 * fields added to the tag, +12 a priority, +16 the matrix, +20 the packet pointer, +28 a second matrix for z).
 * Each sprite's corners go through the matrix (and the second one's z), are divided by w, tested against the
 * screen and guard band (vf12-14 from D_003730A0), and written as a GIF packet of 112 (two corners: a SPRITE) or 224
 * bytes (four: a strip) with the colour scaled by prm's (and in the fog form, prm flags 0xc00, by a fog factor
 * from D_00372800).  Then the packet's header: with prm flag 0x80 linked into the ordering table D_0061EEA0 at the
 * packet buffer D_00616224, else sent at once on channel 2 from the scratchpad block D_00372EA8 hands out. */

/* the corner (x, y) in 1/16ths as qmtc2 + vitof4.xy leave it: z the word 0, w the word of 1.0 */
V4_INL V4 n8_pos(u32 a) { return v4_set((f32)LH(a) * 0.0625f, (f32)LH(a + 2) * 0.0625f, 0.0f, 1.0f); }
/* (s, t) in 1/4096ths as qmtc2 + vitof12.xy leave them: z the word of 1.0, w 0 */
V4_INL V4 n8_st(u32 a) { return v4_set((f32)LH(a) * (1.0f / 4096.0f), (f32)LH(a + 2) * (1.0f / 4096.0f), 1.0f, 0.0f); }
/* a colour word's four bytes as floats (pextlb, pextlh, qmtc2, vitof0) */
V4_INL V4 n8_col(u32 c) { return v4_set((f32)(c & 0xff), (f32)(c >> 8 & 0xff), (f32)(c >> 16 & 0xff), (f32)(c >> 24)); }

/* the matrix's columns times a vector: ACC the first three products' sum, d the four's */
#define PROJ_HEAD(M, v) (acc = v4_mul(M[0], v4_bc(v, 0)))
#define PROJ_TAIL(d, M, v)                                                                                             \
    do {                                                                                                               \
        acc = v4_madd(acc, M[1], v4_bc(v, 1));                                                                         \
        acc = v4_madd(acc, M[2], v4_bc(v, 2));                                                                         \
        d = v4_madd(acc, M[3], v4_bc(v, 3));                                                                           \
    } while (0)
#define PROJ(d, M, v)                                                                                                  \
    do {                                                                                                               \
        PROJ_HEAD(M, v);                                                                                               \
        PROJ_TAIL(d, M, v);                                                                                            \
    } while (0)
/* an FMAC that sets the MAC flags: the last one's are what PlatVu0 keeps, the sticky bits all of theirs */
#define FLAG(r)                                                                                                        \
    do {                                                                                                               \
        lastf = (r);                                                                                                   \
        flagged = 1;                                                                                                   \
        v4_sticky_add(&stk, lastf);                                                                                    \
    } while (0)
#define QV v4_dup(q)
/* vf1-4 the corners less the centre vf12, vf5 / vf6 their largest / smallest (xyz) */
#define CLIP_PREP2()                                                                                                   \
    do {                                                                                                               \
        v1 = v4_mrg(14, v4_sub(v20, v12), v1);                                                                         \
        v4 = v4_mrg(14, v4_sub(v23, v12), v4);                                                                         \
        v5 = v4_mrg(14, v4_max(v1, v4), v5);                                                                           \
        v6 = v4_mrg(14, v4_min(v1, v4), v6);                                                                           \
    } while (0)
#define CLIP_PREP4()                                                                                                   \
    do {                                                                                                               \
        v1 = v4_mrg(14, v4_sub(v20, v12), v1);                                                                         \
        v2 = v4_mrg(14, v4_sub(v21, v12), v2);                                                                         \
        v3 = v4_mrg(14, v4_sub(v22, v12), v3);                                                                         \
        v4 = v4_mrg(14, v4_sub(v23, v12), v4);                                                                         \
        v5 = v4_mrg(14, v4_max(v1, v2), v5);                                                                           \
        v6 = v4_mrg(14, v4_min(v1, v2), v6);                                                                           \
        v5 = v4_mrg(14, v4_max(v5, v3), v5);                                                                           \
        v6 = v4_mrg(14, v4_min(v6, v3), v6);                                                                           \
        v5 = v4_mrg(14, v4_max(v5, v4), v5);                                                                           \
        v6 = v4_mrg(14, v4_min(v6, v4), v6);                                                                           \
    } while (0)
/* the six vclipw's tests (vf5 / vf6 against vf13.w, vf14.w, vf12.w): the first read of the clip flags, masked with
 * 0x28514A, is off screen or past the guard band in x / y; the second, masked with 0x810, out of range in z */
V4_INL f32 n8_abs(f32 w) { return w < 0.0f ? -w : w; }
V4_INL int n8_clip1(V4 v5, V4 v6, f32 a13, f32 b13, f32 a14) {
    f32 x5 = v4_x(v5), y5 = v4_y(v5), x6 = v4_x(v6), y6 = v4_y(v6);
    return x5 < -a13 || y5 < -b13 || x6 > a13 || y6 > b13 || x5 > a14 || y5 > a14 || x6 < -a14 || y6 < -a14;
}
/* #540: the limit in y.  vf13.w is the view's half width (host/port/view.c: 256 at 4:3, 338.8 at 16:9) and the
 * original tests y by it too; without the margin it is the game's own 256 under every view (the view's rows are the
 * same), so what is above or below the picture is not written for the wide view's sake */
#define N8_ROWS(a13) ((a13) - PLAT_VIEW_SIDE)
V4_INL int n8_clip2(V4 v5, V4 v6, f32 a12) { return v4_z(v5) < -a12 || (KH1_VU0RN_BREAK != 4 && v4_z(v6) > a12); }
/* the sprite's GIF tag (the tag base plus the colours' byte 7 at bit 37, as paddw: no carry between words), its
 * +16 qword (the second colour word's bytes 0 and 1, then the register 66) */
#define TAG(t8, a1)                                                                                                    \
    do {                                                                                                               \
        u32 c_ = LW(a1 + 4);                                                                                           \
        SQW(t8, (u64)(u32)t3 | (u64)((u32)(t3 >> 32) + ((u32)P8(a1)[7] << 5)) << 32, 0);                             \
        SD(t8 + 16, (u64)(c_ & 0xff) | (u64)(c_ >> 8 & 0xff) << 32);                                                   \
        SD(t8 + 24, 66);                                                                                               \
    } while (0)

/* docs/ppp-natively.md (pppnat, platform/pppnat.h): host/port/ppp.c sets this while the PPP draw runs with pppnat on;
 * the builders' native packets and their primitives, counted */
int kh1_pppnat_emit;
u32 kh1_np_built, kh1_np_built_prims;
/* docs/ppp-natively.md (pppnat, platform/pppnat.h): with kh1_pppnat_emit on, each loop the code below writes at t8 in
 * the GIF form (TEX0 and A+D at +0 / +16, then ST, RGBAQ, XYZF2 qwords: [ST RGBAQ XYZF2 ST XYZF2] a sprite,
 * [ST RGBAQ XYZF2] x 4 a quad) is packed where it stands into the native packet's form (the same words: the TEX0 and
 * A+D values, each vertex's ST words, RGBAQ's low bytes and XYZF2's words), 80 bytes for 112 or 144 for 224.  Returns
 * the bytes it takes */
/* a state qword: [lo, hi, the register's word, kind] (an A+D qword's layout: the word at +8 is what the priority below
 * reads at t8 - 8 after the tail, as from the GIF form) */
static void np_ent(u32 a, u32 kind, u32 reg, u32 lo, u32 hi) {
    SW(a, lo);
    SW(a + 4, hi);
    SW(a + 8, reg);
    SW(a + 12, kind);
}
static u32 np_vert(u32 *o, u32 st, u32 rgbaq, u32 xyz) {
    o[0] = LW(st);
    o[1] = LW(st + 4);
    o[2] = LW(st + 8);
    o[3] = (LW(rgbaq) & 0xFF) | (LW(rgbaq + 4) & 0xFF) << 8 | (LW(rgbaq + 8) & 0xFF) << 16 | (LW(rgbaq + 12) & 0xFF) << 24;
    o[4] = LW(xyz);
    o[5] = LW(xyz + 4);
    o[6] = LW(xyz + 8);
    o[7] = LW(xyz + 12);
    return 8;
}
static u32 np_pack(u32 t8, int quad) {
    u32 w[36], i, k = 4;
    w[0] = LW(t8);
    w[1] = LW(t8 + 4);
    w[2] = LW(t8 + 16);
    w[3] = LW(t8 + 20);
    if (quad)
        for (i = 0; i < 4; i++) k += np_vert(w + k, t8 + 32 + i * 48, t8 + 48 + i * 48, t8 + 64 + i * 48);
    else {
        k += np_vert(w + k, t8 + 32, t8 + 48, t8 + 64);
        k += np_vert(w + k, t8 + 80, t8 + 48, t8 + 96); /* (no RGBAQ of its own: the sprite's second vertex reads none) */
    }
    for (i = 0; i < k; i++) SW(t8 + i * 4, w[i]);
    kh1_np_built_prims++;
    return k * 4;
}

/* pppnat (docs/ppp-natively.md): func_001b3870's batch of t quads of a textured type (6, 7: [ST RGBAQ XYZF2] x 4 a
 * loop, 48 bytes a vertex from b + 32, its GIF tag at b + 16, the DMA tag at b) packed where it stands into a native
 * packet of form KH1_NP_STRIP4 (the tag's PRE and PRIM, two qwords a vertex).  Returns the DMA tag's QWC */
static u32 np_b3870(u32 b, u32 t) {
    u32 w1 = LW(b + 20), i, n = t * 4, v[8];
    for (i = 0; i < n; i++) { /* (vertex i's words read before it is written: 32 bytes a vertex in, 48 out) */
        np_vert(v, b + 32 + i * 48, b + 48 + i * 48, b + 64 + i * 48);
        SW(b + 48 + i * 32, v[0]), SW(b + 52 + i * 32, v[1]), SW(b + 56 + i * 32, v[2]), SW(b + 60 + i * 32, v[3]);
        SW(b + 64 + i * 32, v[4]), SW(b + 68 + i * 32, v[5]), SW(b + 72 + i * 32, v[6]), SW(b + 76 + i * 32, v[7]);
    }
    SW(b + 32, KH1_NP_MAGIC);
    SW(b + 36, KH1_NP_STRIP4 | (w1 >> 14 & 1) << 15 | (w1 >> 15 & 0x7FF) << 16);
    SW(b + 40, t);
    SW(b + 44, 0);
    SW(b + 16, KH1_NP_TAG0(1 + n * 2));
    SW(b + 20, KH1_NP_TAG1);
    SW(b + 24, KH1_NP_TAG2);
    SW(b + 28, KH1_NP_TAG3);
    kh1_np_built++;
    kh1_np_built_prims += t;
    return 2 + n * 2;
}

/* pppnat (docs/ppp-natively.md "Step 3"): func_001b3870's per-command set-up (the chain at b + 256: an END tag, a
 * GIF tag of NREG 4 or 5 A+D, TEX0 / ALPHA / TEST / CLAMP ...) as a native packet of state alone, written where no batch
 * reaches (the first batch half's last 128 bytes: a batch ends 1,568 bytes into its half at most), since the set-up
 * itself is rewritten in place for each command.  Returns the chain's address to kick (the set-up's own when its GIF
 * tag is not that form) */
static u32 np_b3870_hdr(u32 b) {
    u32 g0 = LW(b + 272), g1 = LW(b + 276), r0 = LW(b + 280), n = g1 >> 28, h = b + 4096 - 128, i;
    if (!n || n > 5 || (g0 & 0x7FFF) != 1 || (g1 & 0x0FFFFFFFu) || (r0 & (0xFFFFFFFFu >> ((8 - n) * 4))) != (0xEEEEEEEEu >> ((8 - n) * 4)))
        return b + 256;
    for (i = 0; i < n; i++) /* (A+D: [lo, hi, the register's word, 0] -> a state qword [lo, hi, the word, REG]) */
        np_ent(h + 48 + i * 16, KH1_NPS_REG, LW(b + 296 + i * 16), LW(b + 288 + i * 16), LW(b + 292 + i * 16));
    SW(h, 0x70000000u | (2 + n)); /* (END, the NP's tag, its first qword, n state qwords) */
    SW(h + 4, 0);
    SW(h + 8, 0);
    SW(h + 12, 0);
    SW(h + 16, KH1_NP_TAG0(1 + n));
    SW(h + 20, KH1_NP_TAG1);
    SW(h + 24, KH1_NP_TAG2);
    SW(h + 28, KH1_NP_TAG3);
    SW(h + 32, KH1_NP_MAGIC);
    SW(h + 36, KH1_NP_STATE);
    SW(h + 40, 0);
    SW(h + 44, n);
    kh1_np_built++;
    return h;
}

/* the sprites the native func_001b8198 wrote (the log's vu0r line) */
u32 kh1_vu0rn_b8198_drawn;

u32 kh1_vu0rn_func_001b8198(u32 src, u32 prm, u32 n) {
    u32 a3 = LHU(prm + 2), t8, t9, a1, a2, fog = ADR(D_00372800), cnt = 0;
    u32 sf = LHU(src), kind;
    s32 t7;
    u64 t3;
    V4 M28[4], M8[4], v0, v1, v2, v3, v4, v5, v6, v7, v12, v13, v14, v15, v18, v19;
    V4 v20, v21, v22, v23, v24, v25, v26, v27, acc, lastf;
    f32 q, qp, a12, a13, a14, b13;
    int flagged = 0, clipped = 0, np = kh1_pppnat_emit;
    V4Sticky stk;

    if (a3 & 0x80) {
        if (!((s32)(LW(D_00616228) + n) < (s32)LW(D_00616230)))
            return LW(&D_00616224);
        t8 = (LW(prm + 20) + 15) & ~15u;
    } else {
        s8 i = (s8)D_00372EA0[0];
        t8 = LW(ADR(D_00372EA8) + (u32)(s32)i * 4);
        D_00372EA0[0] = (u8)(i + 1);
        SW(ADR(D_00372EA8) + (u32)((s32)i + 1) * 4, t8 + 8192);
        a3 = LHU(prm + 2);
    }
    t9 = t8;
    a1 = src + LW(src + 4);
    a2 = src + 32;
    v12 = LQ(ADR(D_003730A0) + 48);
    v13 = LQ(ADR(D_003730A0) + 64);
    v14 = LQ(ADR(D_003730A0) + 80);
    t8 = t9 + (a3 & 0x10 ? 96 : 80);
    /* the six loops: two corners or four, the fog form (0xc00) with both matrices, else a second matrix or not */
    kind = (sf & 8 ? 3 : 0) + (a3 & 0xc00 ? 0 : LW(prm + 28) ? 1 : 2);

    /* the set-up the six share */
    t7 = (s32)LHU(src + 2);
    v1 = v4_words(0x3C000000u, 0, 0, 0);
    v15 = v4_mul(n8_col(LW(prm + 4)), v4_bc(v1, 0));
    {
        u32 m = LW(prm + 16), m2;
        M28[0] = LQ(m);
        M28[1] = LQ(m + 16);
        M28[2] = LQ(m + 32);
        M28[3] = LQ(m + 48);
        if (kind != 2 && kind != 5) {
            m2 = LW(prm + 28);
            if (!m2)
                m2 = m;
            M8[0] = LQ(m2);
            M8[1] = LQ(m2 + 16);
            M8[2] = LQ(m2 + 32);
            M8[3] = LQ(m2 + 48);
            v4_st(PlatVu0.vf[8], M8[0]);
            v4_st(PlatVu0.vf[9], M8[1]);
            v4_st(PlatVu0.vf[10], M8[2]);
            v4_st(PlatVu0.vf[11], M8[3]);
        } else
            M8[0] = M8[1] = M8[2] = M8[3] = M28[0]; /* unused */
    }
    t3 = vr_ld64(src + 16) + ((u64)LHU(prm + 10) << 37 | LHU(prm + 8));
    if (kind == 0 || kind == 3) {
        u32 f = LHU(prm + 2);
        v19 = LQ(fog + (f & 0x400 ? 32 : 48));
        v7 = LQ(fog + (f & 0x800 ? 0 : 16));
        v4_st(PlatVu0.vf[19], v19);
        v4_st(PlatVu0.vf[7], v7);
    } else
        v19 = v7 = v12; /* unused */
    v4_st(PlatVu0.vf[12], v12);
    v4_st(PlatVu0.vf[13], v13);
    v4_st(PlatVu0.vf[14], v14);
    v4_st(PlatVu0.vf[15], v15);
    v4_st(PlatVu0.vf[28], M28[0]);
    v4_st(PlatVu0.vf[29], M28[1]);
    v4_st(PlatVu0.vf[30], M28[2]);
    v4_st(PlatVu0.vf[31], M28[3]);

    /* the registers the loops write, as they are (a loop that stops early leaves the rest) */
    v0 = v4_ld(PlatVu0.vf[0]);
    v2 = v4_ld(PlatVu0.vf[2]);
    v3 = v4_ld(PlatVu0.vf[3]);
    v4 = v4_ld(PlatVu0.vf[4]);
    v5 = v4_ld(PlatVu0.vf[5]);
    v6 = v4_ld(PlatVu0.vf[6]);
    v18 = v4_ld(PlatVu0.vf[18]);
    v20 = v4_ld(PlatVu0.vf[20]);
    v21 = v4_ld(PlatVu0.vf[21]);
    v22 = v4_ld(PlatVu0.vf[22]);
    v23 = v4_ld(PlatVu0.vf[23]);
    v24 = v4_ld(PlatVu0.vf[24]);
    v25 = v4_ld(PlatVu0.vf[25]);
    v26 = v4_ld(PlatVu0.vf[26]);
    v27 = v4_ld(PlatVu0.vf[27]);
    acc = v4_ld(PlatVu0.acc);
    lastf = acc;
    q = PlatVu0.q;
    qp = 0.0f;
    v4_sticky_init(&stk);
    a12 = n8_abs(v4_w(v12));
    a13 = n8_abs(v4_w(v13));
    a14 = n8_abs(v4_w(v14));
    b13 = N8_ROWS(a13);

    switch (kind) {
    case 0: /* two corners, the fog form (0x001B8344) */
        do {
            v20 = n8_pos(a2);
            v24 = v20;
            PROJ(v20, M28, v20);
            FLAG(v20);
            qp = v4_div(v4_w(v0), v4_w(v20));
            q = qp;
            if (KH1_VU0RN_BREAK != 5)
                PROJ_HEAD(M8, v24);
            if (v4_wbad(v20))
                goto next0;
            PROJ_TAIL(v24, M8, v24);
            v18 = v20;
            acc = v4_mrg(1, v4_mul(v0, v4_bc(v7, 0)), acc);
            v4 = v4_mrg(1, v4_mul(v0, v4_bc(v7, 1)), v4);
            v20 = v4_mrg(14, v4_mul(v20, QV), v20);
            qp = v4_div(v4_w(v0), v4_w(v24));
            if (KH1_VU0RN_BREAK == 1)
                q = qp;
            v4 = v4_mrg(1, v4_madd(acc, v4, QV), v4); /* Q still 1 / the first corner's w: its fog */
            v4 = v4_mrg(1, v4_min(v4, v4_bc(v7, 2)), v4);
            v4 = v4_mrg(1, v4_max(v4, v4_bc(v7, 3)), v4);
            q = qp;
            v23 = n8_pos(a2 + 4);
            v24 = v4_mrg(2, v4_mul(v24, QV), v24);
            PROJ(v23, M28, v23);
            qp = v4_div(v4_w(v0), v4_w(v23));
            v20 = v4_mrg(2, v24, v20);
            v20 = v4_mrg(1, v4, v20);
            q = qp;
            v23 = v4_mrg(14, v4_mul(v23, QV), v23);
            v23 = v4_mrg(2, v24, v23);
            v23 = v4_mrg(1, v4, v23);
            CLIP_PREP2();
            clipped = 1;
            if (n8_clip1(v5, v6, a13, b13, a14))
                goto next0;
            v20 = v4_ftoi(v20, 4);
            v23 = v4_ftoi(v23, 4);
            if (n8_clip2(v5, v6, a12))
                goto next0;
            TAG(t8, a1);
            v1 = v4_mul(n8_col(LW(a1)), v15);
            v2 = v4_words(0x3C000000u, 0, 0, 0);
            v4 = v4_mrg(1, v4_mul(v18, v4_bc(v19, 0)), v4);
            v4 = v4_mrg(1, v4_add(v4, v4_bc(v19, 1)), v4);
            v4 = v4_mrg(1, v4_min(v4, v4_bc(v19, 2)), v4);
            v4 = v4_mrg(1, v4_max(v4, v4_bc(v19, 3)), v4);
            v1 = v4_mul(v1, v4_bc(v4, 3));
            v1 = v4_mul(v1, v4_bc(v2, 0));
            v1 = v4_ftoi(v1, 0);
            SQ(t8 + 48, v1);
            v1 = n8_st(a2 + 8);
            v4 = n8_st(a2 + 12);
            v4 = v4_mrg(12, v4_add(v1, v4), v4);
            SQ(t8 + 64, v20);
            SQ(t8 + 96, v23);
            SQ(t8 + 32, v1);
            SQ(t8 + 80, v4);
            cnt++;
            t8 += np ? np_pack(t8, 0) : 112;
        next0:
            a2 += 16;
            a1 += 8;
        } while (--t7 > 0);
        break;
    case 1: /* two corners, z from the second matrix (0x001B85EC) */
    case 2: /* two corners, one matrix (0x001B8834) */
        do {
            v20 = n8_pos(a2);
            if (kind == 1)
                v24 = v20;
            PROJ(v20, M28, v20);
            FLAG(v20);
            qp = v4_div(v4_w(v0), v4_w(v20));
            q = qp;
            if (kind == 1) {
                PROJ_HEAD(M8, v24);
                if (v4_wbad(v20))
                    goto next1;
                PROJ_TAIL(v24, M8, v24);
                v20 = v4_mrg(14, v4_mul(v20, QV), v20);
                qp = v4_div(v4_w(v0), v4_w(v24));
                v23 = n8_pos(a2 + 4);
                q = qp;
                v24 = v4_mrg(2, v4_mul(v24, QV), v24);
                PROJ(v23, M28, v23);
                qp = v4_div(v4_w(v0), v4_w(v23));
                v20 = v4_mrg(2, v24, v20);
                q = qp;
                v23 = v4_mrg(14, v4_mul(v23, QV), v23);
                v23 = v4_mrg(2, v24, v23);
            } else {
                if (v4_wbad(v20))
                    goto next1;
                v23 = n8_pos(a2 + 4);
                v20 = v4_mrg(14, v4_mul(v20, QV), v20);
                PROJ(v23, M28, v23);
                qp = v4_div(v4_w(v0), v4_w(v23));
                q = qp;
                v23 = v4_mrg(14, v4_mul(v23, QV), v23);
            }
            CLIP_PREP2();
            clipped = 1;
            if (n8_clip1(v5, v6, a13, b13, a14))
                goto next1;
            v20 = v4_ftoi(v20, 4);
            v23 = v4_ftoi(v23, 4);
            if (n8_clip2(v5, v6, a12))
                goto next1;
            TAG(t8, a1);
            v1 = v4_ftoi(v4_mul(n8_col(LW(a1)), v15), 0);
            SQ(t8 + 48, v1);
            v1 = n8_st(a2 + 8);
            v4 = n8_st(a2 + 12);
            v4 = v4_mrg(12, v4_add(v1, v4), v4);
            SQ(t8 + 64, v20);
            SQ(t8 + 96, v23);
            SW(t8 + 76, 0);
            SW(t8 + 108, 0);
            SQ(t8 + 32, v1);
            SQ(t8 + 80, v4);
            cnt++;
            t8 += np ? np_pack(t8, 0) : 112;
        next1:
            a2 += 16;
            a1 += 8;
        } while (--t7 > 0);
        break;
    case 3: /* four corners, the fog form (0x001B9178) */
    case 4: /* four corners, z from the second matrix (0x001B8A8C) */
        do {
            v20 = n8_pos(a2);
            v24 = v20;
            PROJ(v20, M28, v20);
            FLAG(v20);
            qp = v4_div(v4_w(v0), v4_w(v20));
            q = qp;
            PROJ_HEAD(M8, v24);
            if (v4_wbad(v20))
                goto next3;
            PROJ_TAIL(v24, M8, v24);
            if (kind == 3) {
                v18 = v20;
                acc = v4_mrg(1, v4_mul(v0, v4_bc(v7, 0)), acc);
                v4 = v4_mrg(1, v4_mul(v0, v4_bc(v7, 1)), v4);
                v20 = v4_mrg(14, v4_mul(v20, QV), v20);
                qp = v4_div(v4_w(v0), v4_w(v24));
                v4 = v4_mrg(1, v4_madd(acc, v4, QV), v4); /* the old Q: the first corner's fog */
                v4 = v4_mrg(1, v4_min(v4, v4_bc(v7, 2)), v4);
                v4 = v4_mrg(1, v4_max(v4, v4_bc(v7, 3)), v4);
            } else {
                v20 = v4_mrg(14, v4_mul(v20, QV), v20);
                qp = v4_div(v4_w(v0), v4_w(v24));
            }
            q = qp;
            v21 = n8_pos(a2 + 4);
            v25 = v21;
            v20 = v4_mrg(2, v4_mul(v24, QV), v20);
            if (kind == 3)
                v20 = v4_mrg(1, v4, v20);
            PROJ(v21, M28, v21);
            FLAG(v21);
            qp = v4_div(v4_w(v0), v4_w(v21));
            q = qp;
            PROJ_HEAD(M8, v25);
            if (v4_wbad(v21))
                goto next3;
            PROJ_TAIL(v25, M8, v25);
            v21 = v4_mrg(14, v4_mul(v21, QV), v21);
            qp = v4_div(v4_w(v0), v4_w(v25));
            q = qp;
            v22 = n8_pos(a2 + 8);
            v26 = v22;
            v21 = v4_mrg(2, v4_mul(v25, QV), v21);
            if (kind == 3)
                v21 = v4_mrg(1, v4, v21);
            PROJ(v22, M28, v22);
            FLAG(v22);
            qp = v4_div(v4_w(v0), v4_w(v22));
            q = qp;
            PROJ_HEAD(M8, v26);
            if (v4_wbad(v22))
                goto next3;
            PROJ_TAIL(v26, M8, v26);
            v22 = v4_mrg(14, v4_mul(v22, QV), v22);
            qp = v4_div(v4_w(v0), v4_w(v26));
            q = qp;
            v23 = n8_pos(a2 + 12);
            v27 = v23;
            v22 = v4_mrg(2, v4_mul(v26, QV), v22);
            if (kind == 3)
                v22 = v4_mrg(1, v4, v22);
            PROJ(v23, M28, v23);
            FLAG(v23);
            qp = v4_div(v4_w(v0), v4_w(v23));
            q = qp;
            PROJ_HEAD(M28, v27); /* the original's: the fourth corner's z through the first matrix */
            if (v4_wbad(v23))
                goto next3;
            if (KH1_VU0RN_BREAK == 2)
                PROJ(v27, M8, v27);
            else
                PROJ_TAIL(v27, M28, v27);
            v23 = v4_mrg(14, v4_mul(v23, QV), v23);
            qp = v4_div(v4_w(v0), v4_w(v27));
            q = qp;
            v23 = v4_mrg(2, v4_mul(v27, QV), v23);
            if (kind == 3)
                v23 = v4_mrg(1, v4, v23);
            CLIP_PREP4();
            clipped = 1;
            if (n8_clip1(v5, v6, a13, b13, a14))
                goto next3;
            v20 = v4_ftoi(v20, 4);
            v21 = v4_ftoi(v21, 4);
            v22 = v4_ftoi(v22, 4);
            v23 = v4_ftoi(v23, 4);
            if (n8_clip2(v5, v6, a12))
                goto next3;
            TAG(t8, a1);
            v1 = v4_mul(n8_col(LW(a1)), v15);
            if (kind == 3) {
                v2 = v4_words(0x3C000000u, 0, 0, 0);
                v4 = v4_mrg(1, v4_mul(v18, v4_bc(v19, 0)), v4);
                v4 = v4_mrg(1, v4_add(v4, v4_bc(v19, 1)), v4);
                v4 = v4_mrg(1, v4_min(v4, v4_bc(v19, 2)), v4);
                v4 = v4_mrg(1, v4_max(v4, v4_bc(v19, 3)), v4);
                v1 = v4_mul(v1, v4_bc(v4, 3));
                v1 = v4_mul(v1, v4_bc(v2, 0));
            }
            v1 = v4_ftoi(v1, 0);
            SQ(t8 + 48, v1);
            SQ(t8 + 96, v1);
            SQ(t8 + 144, v1);
            SQ(t8 + 192, v1);
            v1 = n8_st(a2 + 16);
            v4 = n8_st(a2 + 20);
            v2 = v4_mrg(8, v4_add(v1, v4), v1);
            v3 = v4_mrg(4, v4_add(v1, v4), v1);
            v4 = v4_mrg(12, v4_add(v1, v4), v4);
            SQ(t8 + 64, v20);
            SQ(t8 + 112, v21);
            SQ(t8 + 160, v22);
            SQ(t8 + 208, v23);
            if (kind == 3) {
                u32 w = 0x8000u | v4_wordw(v23);
                SW(t8 + 76, w);
                SW(t8 + 124, w);
            } else {
                SW(t8 + 76, 0x8000u);
                SW(t8 + 124, 0x8000u);
                SW(t8 + 172, 0);
                SW(t8 + 220, 0);
            }
            SQ(t8 + 32, v1);
            SQ(t8 + 80, v2);
            SQ(t8 + 128, v3);
            SQ(t8 + 176, v4);
            cnt++;
            t8 += np ? np_pack(t8, 1) : 224;
        next3:
            a2 += 24;
            a1 += 8;
        } while (--t7 > 0);
        break;
    default: /* four corners, one matrix (0x001B8E0C) */
        do {
            v20 = n8_pos(a2);
            PROJ(v20, M28, v20);
            FLAG(v20);
            qp = v4_div(v4_w(v0), v4_w(v20));
            q = qp;
            if (v4_wbad(v20))
                goto next5;
            v21 = n8_pos(a2 + 4);
            v20 = v4_mrg(14, v4_mul(v20, QV), v20);
            PROJ(v21, M28, v21);
            FLAG(v21);
            qp = v4_div(v4_w(v0), v4_w(v21));
            q = qp;
            if (v4_wbad(v21))
                goto next5;
            v22 = n8_pos(a2 + 8);
            v21 = v4_mrg(14, v4_mul(v21, QV), v21);
            PROJ(v22, M28, v22);
            FLAG(v22);
            qp = v4_div(v4_w(v0), v4_w(v22));
            q = qp;
            if (v4_wbad(v22))
                goto next5;
            v23 = n8_pos(a2 + 12);
            v22 = v4_mrg(14, v4_mul(v22, QV), v22);
            PROJ(v23, M28, v23);
            FLAG(v23);
            qp = v4_div(v4_w(v0), v4_w(v23));
            q = qp;
            if (v4_wbad(v23))
                goto next5;
            v23 = v4_mrg(14, v4_mul(v23, QV), v23);
            CLIP_PREP4();
            clipped = 1;
            if (n8_clip1(v5, v6, a13, b13, a14))
                goto next5;
            v20 = v4_ftoi(v20, 4);
            v21 = v4_ftoi(v21, 4);
            v22 = v4_ftoi(v22, 4);
            v23 = v4_ftoi(v23, 4);
            if (n8_clip2(v5, v6, a12))
                goto next5;
            TAG(t8, a1);
            v1 = v4_ftoi(v4_mul(n8_col(LW(a1)), v15), 0);
            SQ(t8 + 48, v1);
            SQ(t8 + 96, v1);
            SQ(t8 + 144, v1);
            SQ(t8 + 192, v1);
            v1 = n8_st(a2 + 16);
            v4 = n8_st(a2 + 20);
            v2 = v4_mrg(8, v4_add(v1, v4), v1);
            v3 = v4_mrg(4, v4_add(v1, v4), v1);
            v4 = v4_mrg(12, v4_add(v1, v4), v4);
            SQ(t8 + 64, v20);
            SQ(t8 + 112, v21);
            SQ(t8 + 160, v22);
            SQ(t8 + 208, v23);
            SW(t8 + 76, 0x8000u);
            SW(t8 + 124, 0x8000u);
            SW(t8 + 172, 0);
            SW(t8 + 220, 0);
            SQ(t8 + 32, v1);
            SQ(t8 + 80, v2);
            SQ(t8 + 128, v3);
            SQ(t8 + 176, v4);
            cnt++;
            t8 += np ? np_pack(t8, 1) : 224;
        next5:
            a2 += 24;
            a1 += 8;
        } while (--t7 > 0);
        break;
    }

    /* PlatVu0 as the translation leaves it */
    v4_st(PlatVu0.vf[1], v1);
    v4_st(PlatVu0.vf[2], v2);
    v4_st(PlatVu0.vf[3], v3);
    v4_st(PlatVu0.vf[4], v4);
    v4_st(PlatVu0.vf[5], v5);
    v4_st(PlatVu0.vf[6], v6);
    v4_st(PlatVu0.vf[18], v18);
    v4_st(PlatVu0.vf[20], v20);
    v4_st(PlatVu0.vf[21], v21);
    v4_st(PlatVu0.vf[22], v22);
    v4_st(PlatVu0.vf[23], v23);
    v4_st(PlatVu0.vf[24], v24);
    v4_st(PlatVu0.vf[25], v25);
    v4_st(PlatVu0.vf[26], v26);
    v4_st(PlatVu0.vf[27], v27);
    v4_st(PlatVu0.acc, acc);
    PlatVu0.q = q;
    if (flagged) {
        u32 mac = v4_mac(lastf), st = (mac & 0x0f ? 1 : 0) | (mac & 0xf0 ? 2 : 0);
        PlatVu0.mac = mac;
        PlatVu0.stat = (PlatVu0.stat & ~3u) | st | (KH1_VU0RN_BREAK == 3 ? st : v4_sticky_st(&stk)) << 6;
    }
    if (clipped)
        PlatVu0.clip = v4_clipj(v5, v4_w(v14)) << 18 | v4_clipj(v6, v4_w(v14)) << 12 | v4_clipj(v5, v4_w(v12)) << 6 |
                       v4_clipj(v6, v4_w(v12));

    /* the packet's header (0x001B94C8) */
    {
        u32 nl = cnt & 0xffff, fge = a3 & 0x800 ? 32 : 0, quad = LHU(src) & 8;
        u64 prim = (u64)(fge | (quad ? 0x54 : 0x56)) << 47;
        u64 regs = quad ? 0x412412412412E6ull : 0x42412E6ull;
        u64 nreg = quad ? 0xE000400000000000ull : 0x7000400000000000ull;
        s32 d, qwc;
        if (!nl)
            goto done;
        if (np) { /* (pppnat: the native packet's header and state in the GIF form's room, its tail as the GIF form's) */
            u32 e = t9 + 48, npost = 0, c = ADR(D_0061E830), z = ADR(D_0061E860);
            np_ent(e, KH1_NPS_REG, 8, 5, 0); /* CLAMP_1 5 (PACKED) */
            e += 16;
            if (a3 & 0x10) {
                np_ent(e, KH1_NPS_REG, 71, 0x3000D, 0); /* TEST_1 (A+D 71) */
                e += 16;
            }
            if (a3 & 0x80)
                np_ent(e, KH1_NPS_NONE, 0, 0, 0); /* (NOP) */
            else
                np_ent(e, KH1_NPS_REG, LW(c + 8), LW(c), LW(c + 4)); /* (A+D: the register in the low byte) */
            if (a3 & 0x10) { /* the tail: a tag and the A+D of D_0061E860 */
                np_ent(t8, KH1_NPS_TAG, 0, 0, 0);
                np_ent(t8 + 16, KH1_NPS_REG, LW(z + 8), LW(z), LW(z + 4));
                t8 += 32;
                npost = 2;
            }
            SW(t9 + 16, KH1_NP_TAG0((t8 - t9 - 32) >> 4));
            SW(t9 + 20, KH1_NP_TAG1);
            SW(t9 + 24, KH1_NP_TAG2);
            SW(t9 + 28, KH1_NP_TAG3);
            SW(t9 + 32, KH1_NP_MAGIC);
            SW(t9 + 36, (quad ? KH1_NP_QUADS : KH1_NP_SPRITES) | 1u << 15 | (fge | (quad ? 0x54u : 0x56u)) << 16);
            SW(t9 + 40, nl);
            SW(t9 + 44, (a3 & 0x10 ? 3u : 2u) | npost << 8 | 66u << 16);
            kh1_np_built++;
        } else if (a3 & 0x10) {
            SD(t9 + 16, 0x3000000000000001ull);
            SD(t9 + 24, a3 & 0x80 ? 4072 : 3816);
            SD(t9 + 32, 5);
            SD(t9 + 48, 0x3000D);
            SD(t9 + 56, 71);
            if (a3 & 0x80)
                SQW(t9 + 64, 0, 0);
            else
                SQ(t9 + 64, LQ(ADR(D_0061E830)));
            SD(t9 + 80, (u64)nl | prim | nreg);
            SD(t9 + 88, regs);
            SD(t8 + 8, 14);
            SD(t8 + 0, 0x1000000000008001ull);
            SQ(t8 + 16, LQ(ADR(D_0061E860)));
            t8 += 32;
        } else {
            SD(t9 + 16, 0x2000000000000001ull);
            SD(t9 + 24, a3 & 0x80 ? 248 : 232);
            SD(t9 + 32, 5);
            if (a3 & 0x80)
                SQW(t9 + 48, 0, 0);
            else
                SQ(t9 + 48, LQ(ADR(D_0061E830)));
            SD(t9 + 72, regs);
            SD(t9 + 64, (u64)(nl | 0x8000) | prim | nreg);
        }
        d = (s32)(t8 - t9);
        a3 = LHU(prm + 2);
        qwc = (d < 0 ? d + 15 : d) >> 4;
        if (a3 & 0x80) {
            /* into the ordering table at the priority: prm's +12, or the packet's last depth / 12288, 0-255 */
            s32 pr = a3 & 0x20 ? (s32)LH(prm + 12) : (s32)LW(t8 - 8) / 12288;
            u32 node, tail;
            pr = pr < 0 ? 0 : pr < 256 ? pr : 255;
            SQW(t9, (u64)0x20000000u | (u64)(s64)(qwc - 1), 0);
            node = ADR(D_0061EEA0) + 0x100 + (u32)pr * 16;
            tail = LW(node + 8);
            SW(node + 8, t9);
            SW(tail + 4, t9);
            SW(t9 + 4, node + 16);
        } else {
            /* sent at once on channel 2 from the scratchpad (a chain of one END tag) */
            SD(t9 + 8, 0);
            SD(t9, (u64)(s64)(qwc - 1) | 0x70000000u);
            while (kh1_vu0r_hw_rd(0x1000A000u) & 0x100)
                ;
            if (kh1_vu0r_hw_rd(0x1000A030u) != 0xffffffffu)
                kh1_vu0r_hw_wr(0x1000A030u, t9 | 0x80000000u);
            kh1_vu0r_hw_wr(0x1000A020u, 0);
            /* CHCR: (the polled word & 0x100, which the poll left 0) & ~0xc | 0x105: a chain, started */
            kh1_vu0r_hw_wr(0x1000A000u, 0x105);
            while (kh1_vu0r_hw_rd(0x1000A000u) & 0x100)
                ;
            a3 = LHU(prm + 2);
        }
    }
done:
    kh1_vu0rn_b8198_drawn += cnt;
    if (a3 & 0x80) {
        u32 a = ADR(D_00616228);
        SW(a, LW(a) + (t8 - LW(&D_00616224)));
        return t8;
    }
    D_00372EA0[0] = (u8)((s8)D_00372EA0[0] - 1);
    return LW(prm + 20);
}

/* ---- func_001b3870: the PPP models drawn straight to the GS (opdma.c func_001aaf88, model flag 4) ----
 *
 * func_001b3870(model, prm): prm is 80 bytes copied into the scratchpad block D_00372EA8 hands out (at +768): +0
 * flags, +4 the projected-vertex table, +8 / +9 a TEX1-ish pair, +12 / +14 texture offsets, +16 / +20 the texture's
 * size, +24 / +28 two colours (a scale and an offset), +32 the matrix, +36 / +40 / +44 the lighting matrices,
 * +52 the return value, +56 / +60 the vertex and normal lists (else the model's), +68 a second matrix for z.
 * First the model's vertices are projected into the table at prm +4 (x / w, y / w, z / w, 1 / w, or (0, 0, 0, 1)
 * behind the eye): from floats (flag 0x400) or s16 triples, or with the light vectors of flag 0x40, and the normals
 * lit into the table after it (func_001b99b8's light matrix).  Then the model's command list: each command (byte 1:
 * 0-7, 32) a list of triangles (0-3, 32) or quads (4-7), lit by normal (the odd ones) or flat, textured (2, 3,
 * 6, 7, 32) or not, culled (prm flag 0x10, the winding), clipped against the screen and guard band (vf27-29 from
 * D_003730A0), and written eight at a time into one of two 2 KiB halves of the scratchpad block, each batch sent on
 * channel 2 as it fills, after a header (the GIF tag, TEX0) sent per command. */
extern u8 D_003728C0[];
extern u8 D_0061E800[];
extern u8 D_0061E8B0[];
s32 func_001b99b8(s32, s32, s32);

/* the native func_001b3870's commands by type (0-7, 8 type 32) and their triangles written, for the log */
u32 kh1_vu0rn_b3870_cmds[9], kh1_vu0rn_b3870_tris;
/* 2026-11-17 (docs/native-b3870.md G1): calls by prm flag (0x400 float vertices, 0x40 light vectors, 0x20 no normals
 * lit, 0x10 culled, lit normals present), primitives looked at / culled / out of the guard band / failing z, vertices
 * projected / behind the eye */
u32 kh1_vu0rn_g1[12];

/* channel 2: wait for it, then a chain from the scratchpad at a (the original's register writes, in order) */
static void n3_kick(u32 a) {
    while (kh1_vu0r_hw_rd(0x1000A000u) & 0x100)
        ;
    if (kh1_vu0r_hw_rd(0x1000A030u) != 0xffffffffu)
        kh1_vu0r_hw_wr(0x1000A030u, a | 0x80000000u);
    kh1_vu0r_hw_wr(0x1000A020u, 0);
    kh1_vu0r_hw_wr(0x1000A000u, 0x105); /* (the poll's word & 0x100: 0) & ~0xc | 0x105 */
}
/* a word's four bytes as the integers pextlb / pextlh leave (qmtc2 without the vitof) */
V4_INL V4 n3_bytes(u32 c) { return v4_words(c & 0xff, c >> 8 & 0xff, c >> 16 & 0xff, c >> 24); }
/* TEX0's size for the texture's ST offsets (types 2-7, 32): the remainder of the size by width << 16, / 16, by the
 * width (EE div: 32-bit, a zero divisor as the translation's vr_div) */
static u32 n3_texoff(s32 size, u32 tbl) {
    u64 lo, hi;
    s32 w = (s32)LW(tbl);
    vr_div(&lo, &hi, (u32)size, (u32)w << 16);
    vr_div(&lo, &hi, (u32)((s32)(u32)hi >> 4), (u32)w);
    return (u32)lo;
}

/* the opmula / opmsub cross product's z (vu0r_ops.h's scalar forms), vf9 and ACC as they leave them */
#define CROSS()                                                                                                        \
    do {                                                                                                               \
        f32 a0_ = v4_x(v7), a1_ = v4_y(v7), a2_ = v4_z(v7), b0_ = v4_x(v8), b1_ = v4_y(v8), b2_ = v4_z(v8);             \
        f32 c0_ = a1_ * b2_, c1_ = a2_ * b0_, c2_ = a0_ * b1_;                                                         \
        acc = v4_set(c0_, c1_, c2_, v4_w(acc));                                                                        \
        v9 = v4_set(c0_ - b1_ * a2_, c1_ - b2_ * a0_, c2_ - b0_ * a1_, v4_w(v9));                                        \
    } while (0)

/* one command's triangles (NV 3) or quads (NV 4): LIT by the light table (normal indices at NRM), TEX with ST words
 * at STO, STRIDE bytes a record; vertex indices at IDX; each vertex VS bytes in the batch (STQ, colour, XYZ) */
#define N3_LOOP(NV, LIT, TEX, STRIDE, IDX, NRM, STO, VS)                                                               \
    do {                                                                                                               \
        for (;;) {                                                                                                     \
            u32 t7, t6;                                                                                                \
            t5 += 1;                                                                                                   \
            if (s3 == 0)                                                                                               \
                break;                                                                                                 \
            t5 &= 1;                                                                                                   \
            t7 = s4 + (t5 << 11) + 2080;                                                                               \
            memcpy(VR_P((t7 - 16) & ~15u), VR_P((s4 + 496) & ~15u), 16);                                               \
            t6 = 0;                                                                                                    \
            do {                                                                                                       \
                v15 = LQ(s1 + ((u32)LHU(t8 + IDX) << 4));                                                              \
                v16 = LQ(s1 + ((u32)LHU(t8 + IDX + 2) << 4));                                                          \
                v17 = LQ(s1 + ((u32)LHU(t8 + IDX + 4) << 4));                                                          \
                if (NV == 4)                                                                                           \
                    v18 = LQ(s1 + ((u32)LHU(t8 + IDX + 6) << 4));                                                      \
                kh1_vu0rn_g1[5]++;                                                                                     \
                if (pf & 0x10) {                                                                                       \
                    v7 = v4_sub(v15, v16);                                                                             \
                    v8 = v4_sub(v17, v16);                                                                             \
                    CROSS();                                                                                           \
                    v9 = v4_mrg(2, v4_ftoi(v9, 4), v9);                                                                \
                    if ((s32)PlatVu0Bits(v4_z(v9)) >= (KH1_VU0RN_BREAK == 6)) {                                       \
                        kh1_vu0rn_g1[6]++;                                                                             \
                        goto skip_##NV##LIT##TEX;                                                                      \
                    }                                                                                                  \
                }                                                                                                      \
                v1 = v4_mrg(14, v4_sub(v15, v27), v1);                                                                 \
                v2 = v4_mrg(14, v4_sub(v16, v27), v2);                                                                 \
                v3 = v4_mrg(14, v4_sub(v17, v27), v3);                                                                 \
                v5 = v4_mrg(14, v4_max(v1, v2), v5);                                                                   \
                v5 = v4_mrg(14, v4_max(v5, v3), v5);                                                                   \
                v6 = v4_mrg(14, v4_min(v1, v2), v6);                                                                   \
                v6 = v4_mrg(14, v4_min(v6, v3), v6);                                                                   \
                if (NV == 4) {                                                                                         \
                    v4 = v4_mrg(14, v4_sub(v18, v27), v4);                                                             \
                    v5 = v4_mrg(14, v4_max(v5, v4), v5);                                                               \
                    v6 = v4_mrg(14, v4_min(v6, v4), v6);                                                               \
                }                                                                                                      \
                c5 = v5, c6 = v6, clipped = 1;                                                                         \
                if (n8_clip1(v5, v6, a28, b28, a29)) {                                                                 \
                    kh1_vu0rn_g1[7]++;                                                                                 \
                    goto skip_##NV##LIT##TEX;                                                                          \
                }                                                                                                      \
                if (n8_clip2(v5, v6, a27)) {                                                                           \
                    kh1_vu0rn_g1[8]++;                                                                                 \
                    goto skip_##NV##LIT##TEX;                                                                          \
                }                                                                                                      \
                if (LIT) {                                                                                             \
                    v22 = LQ(s5 + ((u32)LHU(t8 + NRM) << 4));                                                          \
                    v23 = LQ(s5 + ((u32)LHU(t8 + NRM + 2) << 4));                                                      \
                    v24 = LQ(s5 + ((u32)LHU(t8 + NRM + 4) << 4));                                                      \
                    if (NV == 4)                                                                                       \
                        v25 = LQ(s5 + ((u32)LHU(t8 + NRM + 6) << 4));                                                  \
                    v1 = v4_itof(n3_bytes(LW(t8)), 0);                                                                 \
                    v2 = v4_itof(n3_bytes(LW(t8 + 4)), 0);                                                             \
                    v3 = v4_itof(n3_bytes(LW(t8 + 8)), 0);                                                             \
                    if (NV == 4)                                                                                       \
                        v4 = v4_itof(n3_bytes(LW(t8 + 12)), 0);                                                        \
                    v9 = c880, v10 = c848;                                                                             \
                    v1 = v4_mrg(14, v4_mul(v1, v22), v1);                                                              \
                    v2 = v4_mrg(14, v4_mul(v2, v23), v2);                                                              \
                    v3 = v4_mrg(14, v4_mul(v3, v24), v3);                                                              \
                    if (NV == 4)                                                                                       \
                        v4 = v4_mrg(14, v4_mul(v4, v25), v4);                                                          \
                    v1 = v4_mul(v1, v10);                                                                              \
                    v2 = v4_mul(v2, v10);                                                                              \
                    v3 = v4_mul(v3, v10);                                                                              \
                    if (NV == 4)                                                                                       \
                        v4 = v4_mul(v4, v10);                                                                          \
                } else if (NV == 3) {                                                                                  \
                    v4 = v4_itof(n3_bytes(LW(t8)), 0);                                                                 \
                    v5 = v4_itof(n3_bytes(LW(t8 + 4)), 0);                                                             \
                    v6 = v4_itof(n3_bytes(LW(t8 + 8)), 0);                                                             \
                    v9 = c880, v10 = c848;                                                                             \
                    v1 = v4_mul(v4, v10);                                                                              \
                    v2 = v4_mul(v5, v10);                                                                              \
                    v3 = v4_mul(v6, v10);                                                                              \
                } else {                                                                                               \
                    v5 = v4_itof(n3_bytes(LW(t8)), 0);                                                                 \
                    v6 = v4_itof(n3_bytes(LW(t8 + 4)), 0);                                                             \
                    v7 = v4_itof(n3_bytes(LW(t8 + 8)), 0);                                                             \
                    v8 = v4_itof(n3_bytes(LW(t8 + 12)), 0);                                                            \
                    v9 = c880, v10 = c848;                                                                             \
                    v1 = v4_mul(v5, v10);                                                                              \
                    v2 = v4_mul(v6, v10);                                                                              \
                    v3 = v4_mul(v7, v10);                                                                              \
                    v4 = v4_mul(v8, v10);                                                                              \
                }                                                                                                      \
                v1 = v4_ftoi(v4_max(v4_min(v4_add(v1, v9), v20), v19), 0);                                             \
                v2 = v4_ftoi(v4_max(v4_min(v4_add(v2, v9), v20), v19), 0);                                             \
                v3 = v4_ftoi(v4_max(v4_min(v4_add(v3, v9), v20), v19), 0);                                             \
                if (NV == 4)                                                                                           \
                    v4 = v4_ftoi(v4_max(v4_min(v4_add(v4, v9), v20), v19), 0);                                         \
                SQ(t7 + VS - 32 + 0, v1);                                                                              \
                SQ(t7 + VS - 32 + VS, v2);                                                                             \
                SQ(t7 + VS - 32 + 2 * VS, v3);                                                                         \
                if (NV == 4)                                                                                           \
                    SQ(t7 + VS - 32 + 3 * VS, v4);                                                                     \
                if (TEX) {                                                                                             \
                    u32 o0 = LW(s4 + 864), o1 = LW(s4 + 868), o2 = LW(s4 + 872), o3 = LW(s4 + 876), w_;               \
                    if (KH1_VU0RN_BREAK == 8)                                                                          \
                        o1 = o0;                                                                                       \
                    w_ = LW(t8 + STO);                                                                                 \
                    v1 = v4_itof(v4_words((w_ & 0xffff) + o0, (w_ >> 16) + o1, 4096 + o2, o3), 12);                    \
                    v1 = v4_mrg(14, v1, v4_words(0, 0, 0, o3));                                                        \
                    w_ = LW(t8 + STO + 4);                                                                             \
                    v2 = v4_mrg(14, v4_itof(v4_words((w_ & 0xffff) + o0, (w_ >> 16) + o1, 4096 + o2, o3), 12),        \
                                v4_words(0, 0, 0, o3));                                                                \
                    w_ = LW(t8 + STO + 8);                                                                             \
                    v3 = v4_mrg(14, v4_itof(v4_words((w_ & 0xffff) + o0, (w_ >> 16) + o1, 4096 + o2, o3), 12),        \
                                v4_words(0, 0, 0, o3));                                                                \
                    if (NV == 3) {                                                                                     \
                        v4 = v4_mrg(14, v4_mul(v1, v4_bc(v15, 3)), v4);                                                \
                        v5 = v4_mrg(14, v4_mul(v2, v4_bc(v16, 3)), v5);                                                \
                        v6 = v4_mrg(14, v4_mul(v3, v4_bc(v17, 3)), v6);                                                \
                        SQ(t7, v4);                                                                                    \
                        SQ(t7 + 48, v5);                                                                               \
                        SQ(t7 + 96, v6);                                                                               \
                    } else {                                                                                           \
                        w_ = LW(t8 + STO + 12);                                                                        \
                        v4 = v4_mrg(14, v4_itof(v4_words((w_ & 0xffff) + o0, (w_ >> 16) + o1, 4096 + o2, o3), 12),    \
                                    v4_words(0, 0, 0, o3));                                                            \
                        v5 = v4_mrg(14, v4_mul(v1, v4_bc(v15, 3)), v5);                                                \
                        v6 = v4_mrg(14, v4_mul(v2, v4_bc(v16, 3)), v6);                                                \
                        v7 = v4_mrg(14, v4_mul(v3, v4_bc(v17, 3)), v7);                                                \
                        v8 = v4_mrg(14, v4_mul(v4, v4_bc(v18, 3)), v8);                                                \
                        SQ(t7, v5);                                                                                    \
                        SQ(t7 + 48, v6);                                                                               \
                        SQ(t7 + 96, v7);                                                                               \
                        SQ(t7 + 144, v8);                                                                              \
                    }                                                                                                  \
                }                                                                                                      \
                v15 = v4_mrg(14, v4_ftoi(v15, 4), v15);                                                                \
                v16 = v4_mrg(14, v4_ftoi(v16, 4), v16);                                                                \
                v17 = v4_mrg(14, v4_ftoi(v17, 4), v17);                                                                \
                SQ(t7 + VS - 16, v4_mrg(1, v4_words(0, 0, 0, 0), v15));                                                \
                SQ(t7 + 2 * VS - 16, v4_mrg(1, v4_words(0, 0, 0, 0), v16));                                            \
                SQ(t7 + 3 * VS - 16, v4_mrg(1, v4_words(0, 0, 0, 0), v17));                                           \
                if (NV == 4) {                                                                                         \
                    v18 = v4_mrg(14, v4_ftoi(v18, 4), v18);                                                            \
                    SQ(t7 + 4 * VS - 16, v4_mrg(1, v4_words(0, 0, 0, 0), v18));                                        \
                    SW(t7 + VS - 4, KH1_VU0RN_BREAK == 7 ? 0 : 0x8000);                                                \
                    SW(t7 + 2 * VS - 4, 0x8000);                                                                       \
                }                                                                                                      \
                t7 += NV * VS;                                                                                         \
                t6++;                                                                                                  \
                kh1_vu0rn_b3870_tris++;                                                                                \
            skip_##NV##LIT##TEX:                                                                                       \
                s3--;                                                                                                  \
                t8 += STRIDE;                                                                                          \
            } while ((s32)t6 - 8 < 0 && s3 > 0);                                                                       \
            if (t6) {                                                                                                  \
                u32 b_ = s4 + (t5 << 11) + 2048, n_;                                                                   \
                while (kh1_vu0r_hw_rd(0x1000A000u) & 0x100)                                                            \
                    ;                                                                                                  \
                n_ = (u32)P8(b_)[23] >> 4;                                                                             \
                P8(b_)[16] = (u8)t6;                                                                                   \
                SQW(b_, 0, 0);                                                                                         \
                P8(b_)[3] = 112;                                                                                       \
                *(u16 *)VR_P(b_) = (u16)(n_ * t6 + 1);                                                                 \
                if (NV == 4 && TEX && np3)                                                                             \
                    *(u16 *)VR_P(b_) = (u16)np_b3870(b_, t6); /* (pppnat) */                                            \
                if (kh1_vu0r_hw_rd(0x1000A030u) != 0xffffffffu)                                                        \
                    kh1_vu0r_hw_wr(0x1000A030u, b_ | 0x80000000u);                                                     \
                kh1_vu0r_hw_wr(0x1000A020u, 0);                                                                        \
                kh1_vu0r_hw_wr(0x1000A000u, 0x105);                                                                    \
            }                                                                                                          \
        }                                                                                                              \
    } while (0)

u32 kh1_vu0rn_func_001b3870(u32 s2, u32 prm) {
    int np3 = kh1_pppnat_emit; /* (pppnat: the textured quads' batches as native packets) */
    u32 s4, s6, s7, s0, s5, s1 = 0, t3, t8, t9, k;
    s32 i8;
    V4 v1, v2, v3, v4, v5, v6, v7, v8, v9, v10, v11, v12, v13, v14, v15, v16, v17, v18, v19, v20, v21, v22, v23,
        v24, v25, v26, v27, v28, v29, v30, v31, v0, acc, lastf, c5, c6, c880, c848;
    f32 q, qp, a27, a28, a29, b28;
    int flagged = 0, clipped = 0;
    V4Sticky stk;
    u8 lmat[64 + 16] __attribute__((aligned(16))); /* func_001b99b8's light matrix (the original's stack) */
    const KH1B3870GpuMesh *gpu, *hgpu;
    u32 gpu_c = 0, why_q = 0, why_c = 0;
    unsigned long long why_t = kh1_b3870_why_begin(); /* (#268) */

#define LDV(n) v##n = v4_ld(PlatVu0.vf[n])
    LDV(0), LDV(1), LDV(2), LDV(3), LDV(4), LDV(5), LDV(6), LDV(7), LDV(8), LDV(9), LDV(10), LDV(11), LDV(12);
    LDV(13), LDV(14), LDV(15), LDV(16), LDV(17), LDV(18), LDV(19), LDV(20), LDV(21), LDV(22), LDV(23), LDV(24);
    LDV(25), LDV(26), LDV(27), LDV(28), LDV(29), LDV(30), LDV(31);
#undef LDV
    acc = v4_ld(PlatVu0.acc);
    lastf = c5 = c6 = acc;
    q = PlatVu0.q;
    qp = 0.0f;
    v4_sticky_init(&stk);

    /* the scratchpad block, prm into it */
    i8 = (s8)D_00372EA0[0];
    s6 = LW(ADR(D_00372EA8) + (u32)i8 * 4);
    D_00372EA0[0] = (u8)(i8 + 1);
    SW(ADR(D_00372EA8) + (u32)(i8 + 1) * 4, s6 + 6144);
    s4 = s6;
    s7 = s6 + 768;
    for (k = 0; k < 80; k += 16)
        memcpy(VR_P((s7 + k) & ~15u), VR_P((prm + k) & ~15u), 16);
    s0 = LW(s7 + 56);
    if (!s0)
        s0 = s2 + LW(s2 + 8);
    s5 = LW(s7 + 60);
    if (!s5)
        s5 = s2 + LW(s2 + 12);
    SW(s7 + 56, s0);
    SW(s7 + 60, s5);
    v30 = v4_words(0x3C000000u, 0x3C000000u, 0x3C000000u, 0x3C000000u);
    v31 = v4_mul(v4_itof(n3_bytes(LW(s7 + 24)), 0), v30);
    SQ(s4 + 848, v31);
    v31 = v4_itof(n3_bytes(LW(s7 + 28)), 0);
    SQ(s4 + 880, v31);
    SW(s6 + 912, LW(s7 + 4) + ((u32)(s32)LH(s2 + 18) << 4));
    SW(s6 + 916, LW(s7 + 4));
    t3 = LW(s7);
    /* 2026-11-17 (docs/native-b3870.md G3b, b3870gpu): the waterfall's form drawn on the GPU: no projection here, each
     * command's header sent as before (its GS state), then its payload instead of its batches */
    gpu = kh1_b3870_gpu ? kh1_b3870_gpu_begin(s2, prm) : 0;
    /* #226 (KH1_HOST_B3870GPU): the host's stand-in, a call the Vita would draw on the GPU: the game thread's part
     * done as the Vita's (b3870mesh.c), the projection and batches still done here but out of the host's profile */
    hgpu = !gpu && kh1_b3870_host ? kh1_b3870_host_begin(s2, prm) : 0;
    kh1_vu0rn_g1[0]++; /* (G1) */
    if (t3 & 0x400) kh1_vu0rn_g1[1]++;
    if (t3 & 0x40) kh1_vu0rn_g1[2]++;
    if (t3 & 0x20) kh1_vu0rn_g1[3]++;
    if (t3 & 0x10) kh1_vu0rn_g1[4]++;
    if (LH(s2 + 20) != 0 && !(t3 & 0x20)) kh1_vu0rn_g1[11]++;

    if (t3 & 0x40) {
        /* light vectors (0x001B3D88) */
        u32 r13 = LW(s6 + 916), r17 = LW(s6 + 912), r21 = s5;
        s32 n = LH(s2 + 18);
        u32 m;
        V4 M16[4], M20[4], M24[4], M28[4];
        m = LW(s7 + 32);
        v16 = LQ(m), v17 = LQ(m + 16), v18 = LQ(m + 32), v19 = LQ(m + 48);
        m = LW(s7 + 36);
        v20 = LQ(m), v21 = LQ(m + 16), v22 = LQ(m + 32), v23 = LQ(m + 48);
        m = LW(s7 + 40);
        v24 = LQ(m), v25 = LQ(m + 16), v26 = LQ(m + 32), v27 = LQ(m + 48);
        m = LW(s7 + 44);
        v28 = LQ(m), v29 = LQ(m + 16), v30 = LQ(m + 32), v31 = LQ(m + 48);
#define UNIT(src, dst)                                                                                                 \
    do {                                                                                                               \
        v1 = v4_mrg(14, v4_mul(src, src), v1);                                                                         \
        v1 = v4_mrg(8, v4_add(v1, v4_bc(v1, 1)), v1);                                                                  \
        v1 = v4_mrg(8, v4_add(v1, v4_bc(v1, 2)), v1);                                                                  \
        qp = PlatVu0Sqrt(v4_x(v1));                                                                                    \
        q = qp;                                                                                                        \
        v1 = v4_mrg(8, v4_add(v0, v4_dup(q)), v1);                                                                     \
        qp = v4_div(v4_w(v0), v4_x(v1));                                                                               \
        v2 = v4_sub(v0, v0);                                                                                           \
        q = qp;                                                                                                        \
        dst = v4_mrg(14, v4_mul(src, v4_dup(q)), dst);                                                                 \
    } while (0)
        UNIT(v28, v12);
        UNIT(v29, v13);
        UNIT(v30, v14);
#undef UNIT
        M16[0] = v16, M16[1] = v17, M16[2] = v18, M16[3] = v19;
        M20[0] = v20, M20[1] = v21, M20[2] = v22, M20[3] = v23;
        M24[0] = v24, M24[1] = v25, M24[2] = v26, M24[3] = v27;
        M28[0] = v28, M28[1] = v29, M28[2] = v30, M28[3] = v31;
        (void)M24;
        if (n > 0)
            do {
                V4 M[4];
                v1 = v4_itof(v4_words((u32)(s32)LH(s0), (u32)(s32)LH(s0 + 2), (u32)(s32)LH(s0 + 4), 1), 0);
                PROJ(v2, M28, v1);
#define TOL(d, s, l, cw)                                                                                               \
    do {                                                                                                               \
        d = v4_mrg(14, v4_sub(cw, v2), d);                                                                             \
        l = v4_mrg(14, v4_mul(d, d), l);                                                                               \
    } while (0)
                TOL(v8, v8, v4, v24);
                TOL(v9, v9, v5, v25);
                TOL(v10, v10, v6, v26);
                TOL(v11, v11, v7, v27);
#undef TOL
                v4 = v4_mrg(8, v4_add(v4, v4_bc(v4, 1)), v4);
                v5 = v4_mrg(8, v4_add(v5, v4_bc(v5, 1)), v5);
                v6 = v4_mrg(8, v4_add(v6, v4_bc(v6, 1)), v6);
                v7 = v4_mrg(8, v4_add(v7, v4_bc(v7, 1)), v7);
                v4 = v4_mrg(8, v4_add(v4, v4_bc(v4, 2)), v4);
                v5 = v4_mrg(8, v4_add(v5, v4_bc(v5, 2)), v5);
                v6 = v4_mrg(8, v4_add(v6, v4_bc(v6, 2)), v6);
                v7 = v4_mrg(8, v4_add(v7, v4_bc(v7, 2)), v7);
                v3 = v4_sub(v3, v3);
                qp = v4_div(v4_w(v0), v4_x(v4));
                v8 = v4_mrg(14, v4_mul(v8, v4_bc(v24, 3)), v8);
                q = qp;
                v8 = v4_mrg(14, v4_mul(v8, v4_dup(q)), v8);
                qp = v4_div(v4_w(v0), v4_x(v5));
                v9 = v4_mrg(14, v4_mul(v9, v4_bc(v25, 3)), v9);
                q = qp;
                v9 = v4_mrg(14, v4_mul(v9, v4_dup(q)), v9);
                qp = v4_div(v4_w(v0), v4_x(v6));
                v10 = v4_mrg(14, v4_mul(v10, v4_bc(v26, 3)), v10);
                q = qp;
                v10 = v4_mrg(14, v4_mul(v10, v4_dup(q)), v10);
                qp = v4_div(v4_w(v0), v4_x(v7));
                v11 = v4_mrg(14, v4_mul(v11, v4_bc(v27, 3)), v11);
                q = qp;
                v11 = v4_mrg(14, v4_mul(v11, v4_dup(q)), v11);
                v8 = v4_mrg(1, v3, v8);
                v9 = v4_mrg(1, v3, v9);
                v10 = v4_mrg(1, v3, v10);
                v11 = v4_mrg(1, v3, v11);
                {
                    /* the four vectors transposed (qmfc2, pextlw / pextuw, pcpyld / pcpyud, qmtc2) */
                    V4 a_ = v8, b_ = v9, c_ = v10, d_ = v11;
                    v8 = v4_set(v4_x(a_), v4_x(b_), v4_x(c_), v4_x(d_));
                    v9 = v4_set(v4_y(a_), v4_y(b_), v4_y(c_), v4_y(d_));
                    v10 = v4_set(v4_z(a_), v4_z(b_), v4_z(c_), v4_z(d_));
                    v11 = v4_set(v4_w(a_), v4_w(b_), v4_w(c_), v4_w(d_));
                }
                M[0] = v8, M[1] = v9, M[2] = v10;
#define MAT3(d, x)                                                                                                     \
    do {                                                                                                               \
        acc = v4_mul(M[0], v4_bc(x, 0));                                                                               \
        acc = v4_madd(acc, M[1], v4_bc(x, 1));                                                                         \
        d = v4_madd(acc, M[2], v4_bc(x, 2));                                                                           \
    } while (0)
                MAT3(v4, KH1_VU0RN_BREAK == 9 ? v13 : v12);
                MAT3(v5, v13);
                MAT3(v6, v14);
#undef MAT3
                PROJ(v2, M16, v1);
                qp = v4_div(v4_w(v0), v4_w(v2));
                q = qp;
                v2 = v4_mrg(14, v4_mul(v2, v4_dup(q)), v2);
                v2 = v4_mrg(1, v4_mul(v0, v4_dup(q)), v2);
                SQ(r13, v2);
                v1 = v4_itof(v4_words((u32)(s32)LH(r21), (u32)(s32)LH(r21 + 2), (u32)(s32)LH(r21 + 4), 1), 12);
                v3 = v4_sub(v3, v3);
                M[0] = v4, M[1] = v5, M[2] = v6, M[3] = v11;
                PROJ(v1, M, v1);
                v1 = v4_max(v1, v3);
                PROJ(v1, M20, v1);
                v1 = v4_max(v1, v3);
                SQ(r17, v1);
                s0 += 6;
                r13 += 16;
                r21 += 6;
                r17 += 16;
            } while (--n > 0);
        s1 = r17;
        t9 = LW(s6 + 916);
        s5 = LW(s6 + 912);
        goto header;
    }
    if (!gpu) {
        /* the vertices: floats (0x400) or s16 triples, through vf24-27, z through a second matrix (prm +68) */
        if (hgpu) kh1_b3870_host_mark(1);
        u32 m = LW(s7 + 32), m2 = LW(s7 + 68), r8 = LW(s7 + 56), r7 = LW(s4 + 916), fl = t3 & 0x400;
        s32 n = (s32)LHU(s2 + 18);
        V4 M24[4], M20[4];
        v28 = v0;
        v24 = LQ(m), v25 = LQ(m + 16), v26 = LQ(m + 32), v27 = LQ(m + 48);
        M24[0] = v24, M24[1] = v25, M24[2] = v26, M24[3] = v27;
        if (m2) {
            v20 = LQ(m2), v21 = LQ(m2 + 16), v22 = LQ(m2 + 32), v23 = LQ(m2 + 48);
        } else
            SW(s7 + 68, LW(s7 + 32));
        M20[0] = v20, M20[1] = v21, M20[2] = v22, M20[3] = v23;
        if (n > 0)
            do {
                int bad;
                if (fl) {
                    v28 = LQ(r8);
                    v28 = v4_mrg(1, v0, v28);
                } else {
                    v29 = v4_words((u32)(s32)LH(r8), (u32)(s32)LH(r8 + 2), (u32)(s32)LH(r8 + 4), 0);
                    v28 = v4_mrg(14, v4_itof(v29, 0), v28);
                }
                PROJ(v31, M24, v28);
                FLAG(v31);
                qp = v4_div(v4_w(v0), v4_w(v31));
                bad = v4_wbad(v31);
                kh1_vu0rn_g1[9]++;
                kh1_vu0rn_g1[10] += bad != 0;
                q = qp;
                SQ(r7, v0);
                if (m2) {
                    PROJ_HEAD(M20, v28);
                    if (!bad) {
                        PROJ_TAIL(v30, M20, v28);
                        v29 = v4_mrg(14, v4_mul(v31, v4_dup(q)), v29);
                        v29 = v4_mrg(1, v4_mul(v0, v4_dup(q)), v29);
                        qp = v4_div(v4_w(v0), v4_w(v30));
                        q = qp;
                        v29 = v4_mrg(2, v4_mul(v30, v4_dup(q)), v29);
                        SQ(r7, v29);
                    }
                } else if (!bad) {
                    v29 = v4_mrg(14, v4_mul(v31, v4_dup(q)), v29);
                    v29 = v4_mrg(1, v4_mul(v0, v4_dup(q)), v29);
                    SQ(r7, v29);
                }
                r8 += fl ? 16 : 6;
                r7 += 16;
            } while (--n > 0);
        if (hgpu) kh1_b3870_host_mark(0);
    }
    /* the normals lit (0x001B3C98) */
    if (LH(s2 + 20) != 0 && !(t3 & 0x20)) {
        u32 r2 = s5, m;
        s32 n;
        V4 M20[4], M24[4];
        s0 = ADR(lmat);
        m = LW(s7 + 40);
        s1 = LW(s6 + 912);
        func_001b99b8((s32)s0, (s32)LW(s7 + 40), (s32)LW(s7 + 44));
        (void)m;
        v20 = LQ(s0), v21 = LQ(s0 + 16), v22 = LQ(s0 + 32), v23 = LQ(s0 + 48);
        m = LW(s7 + 36);
        v24 = LQ(m), v25 = LQ(m + 16), v26 = LQ(m + 32), v27 = LQ(m + 48);
        M20[0] = v20, M20[1] = v21, M20[2] = v22, M20[3] = v23;
        M24[0] = v24, M24[1] = v25, M24[2] = v26, M24[3] = v27;
        n = LH(s2 + 20);
        if (n > 0)
            do {
                v29 = v4_words((u32)(s32)LH(r2), (u32)(s32)LH(r2 + 2), (u32)(s32)LH(r2 + 4), 4096);
                v30 = v4_itof(v29, 12);
                v31 = v4_sub(v31, v31);
                PROJ(v30, M20, v30);
                v30 = v4_max(v30, v31);
                PROJ(v30, M24, v30);
                v30 = v4_max(v30, v31);
                SQ(s1, v30);
                s1 += 16;
                r2 += 6;
            } while (--n > 0);
    }
    s5 = LW(s6 + 912);
    t9 = LW(s6 + 916);

header:
    /* the per-call header (0x001B4068) */
    SD(s6 + 256, 0x70000005u);
    SD(s6 + 272, 0x4000000000008001ull);
    SD(s6 + 280, 0xEEEEEEEEu);
    SD(s6 + 296, 6);
    t8 = s2 + LW(s2 + 4);
    SD(s6 + 264, 0);
    if (LH(s7 + 8) != 0) {
        SW(s6 + 304, P8(s7)[8]);
        SW(s6 + 308, P8(s7)[9]);
    } else {
        SW(s6 + 304, P8(s2)[22]);
        SW(s6 + 308, P8(s2)[23]);
    }
    SD(s6 + 312, 66);
    SQ(s6 + 320, LQ(ADR(LW(s7) & 8 ? D_0061E8B0 : D_0061E800) + 48));
    SD(s6 + 336, LW(s2) & 4 ? 0 : 5);
    SD(s6 + 344, 8);
    v27 = LQ(ADR(D_003730A0) + 48);
    v28 = LQ(ADR(D_003730A0) + 64);
    v29 = LQ(ADR(D_003730A0) + 80);
    a27 = n8_abs(v4_w(v27));
    a28 = n8_abs(v4_w(v28));
    a29 = n8_abs(v4_w(v29));
    b28 = N8_ROWS(a28);

    /* the commands (0x001B4144) */
    for (;;) {
        s32 cmd = (s8)P8(t8)[1], s3;
        u32 t5 = 0, pf, ty;
        u64 tmpl, regs;
        if ((u64)(s64)cmd >= 33)
            break;
        ty = cmd == 32 ? 8 : (u32)cmd < 8 ? (u32)cmd : 9;
        if (ty == 9)
            break; /* the jump table's other entries: the end */
        kh1_vu0rn_b3870_cmds[ty]++;
        tmpl = ty < 2 ? 0x6025C00000008001ull : ty < 4 || ty == 8 ? 0x902DC00000008001ull
             : ty < 6 ? 0x8026400000008001ull : 0xC02E400000008001ull;
        regs = ty < 2 ? 0x414141u : ty < 4 || ty == 8 ? 0x412412412ull : ty < 6 ? 0x41414141u : 0x412412412412ull;
        SD(s6 + 496, tmpl);
        SD(s6 + 504, regs);
        if ((ty >= 2 && ty < 4) || ty >= 6) {
            /* TEX0 (+288) and the texture's ST offsets (+864) */
            u64 t;
            SW(s6 + 288, LW(t8 + 8) + LHU(s7 + 12));
            SW(s6 + 292, LW(t8 + 12) + ((u32)LHU(s7 + 14) << 5));
            SQW(s4 + 864, 0, 0);
            t = (u64)LW(s4 + 288) | (u64)LW(s4 + 292) << 32;
            SW(s4 + 864, n3_texoff((s32)LW(s7 + 16), ADR(D_003728C0) + (u32)((s64)t >> 24 & 0x3c)));
            SW(s4 + 868, n3_texoff((s32)LW(s7 + 20), ADR(D_003728C0) + (u32)((s64)t >> 28 & 0x3c)));
        }
        if (ty == 8) {
            SD(s6 + 256, 0x70000006u);
            SD(s6 + 272, 0x5000000000008001ull);
            SD(s6 + 336, vr_ld64(t8 + 24));
            SW(s6 + 352, LW(t8 + 16));
            SD(s6 + 360, 6);
            SW(s6 + 356, LW(t8 + 20));
        }
        n3_kick(np3 ? np_b3870_hdr(s4) : s4 + 256);
        s3 = LH(t8 + 2);
        why_q += s3 > 0 ? (u32)s3 : 0, why_c++;
        t8 += ty == 8 ? 32 : 16;
        SQW(s4 + 1008, s0, 0);
        SQW(s4 + 992, s1, 0);
        SQW(s4 + 976, s2, 0);
        pf = LW(s4 + 768);
        {
            u32 b = ((u32)P8(s4)[503] >> 4) + 2;
            *(u16 *)VR_P(s4 + 706) = (u16)b;
            *(u16 *)VR_P(s4 + 704) = (u16)(b << 4);
        }
        v19 = v4_itof(n3_bytes(0x01000000u), 0);
        v20 = v4_itof(n3_bytes(0xFFFFFFFFu), 0);
        c880 = LQ(s4 + 880);
        c848 = LQ(s4 + 848);
        s1 = t9;
        if (gpu) { /* (b3870gpu: the mesh's quads; type 6's records 40 bytes) */
            kh1_b3870_gpu_cmd(gpu, prm, gpu_c++);
            t8 += (u32)s3 * (ty == 2 ? 32 : 40); /* (#268: type 2's records 32 bytes) */
        } else {
            if (hgpu) kh1_b3870_host_mark(1); /* (#226: the Vita's GPU does this part) */
            switch (ty) {
            case 0: N3_LOOP(3, 0, 0, 20, 12, 0, 0, 32); break;
            case 1: N3_LOOP(3, 1, 0, 28, 12, 20, 0, 32); break;
            case 2: case 8: N3_LOOP(3, 0, 1, 32, 12, 0, 20, 48); break;
            case 3: N3_LOOP(3, 1, 1, 40, 12, 32, 20, 48); break;
            case 4: N3_LOOP(4, 0, 0, 24, 16, 0, 0, 32); break;
            case 5: N3_LOOP(4, 1, 0, 32, 16, 24, 0, 32); break;
            case 6: N3_LOOP(4, 0, 1, 40, 16, 0, 24, 48); break;
            default: N3_LOOP(4, 1, 1, 48, 16, 40, 24, 48); break;
            }
            if (hgpu) {
                kh1_b3870_host_mark(0);
                kh1_b3870_host_cmd(hgpu, prm, gpu_c++);
            }
        }
        s1 = LW(s4 + 992);
        s0 = LW(s4 + 1008);
    }

    /* the end (0x001B68B0) */
    while (kh1_vu0r_hw_rd(0x1000A000u) & 0x100)
        ;
#define STV(n) v4_st(PlatVu0.vf[n], v##n)
    STV(1), STV(2), STV(3), STV(4), STV(5), STV(6), STV(7), STV(8), STV(9), STV(10), STV(11), STV(12), STV(13);
    STV(14), STV(15), STV(16), STV(17), STV(18), STV(19), STV(20), STV(21), STV(22), STV(23), STV(24), STV(25);
    STV(26), STV(27), STV(28), STV(29), STV(30), STV(31);
#undef STV
    v4_st(PlatVu0.acc, acc);
    PlatVu0.q = q;
    if (flagged) {
        u32 mac = v4_mac(lastf), st = (mac & 0x0f ? 1 : 0) | (mac & 0xf0 ? 2 : 0);
        PlatVu0.mac = mac;
        PlatVu0.stat = (PlatVu0.stat & ~3u) | st | v4_sticky_st(&stk) << 6;
    }
    if (clipped)
        PlatVu0.clip = v4_clipj(c5, v4_w(v29)) << 18 | v4_clipj(c6, v4_w(v29)) << 12 | v4_clipj(c5, v4_w(v27)) << 6 |
                       v4_clipj(c6, v4_w(v27));
    D_00372EA0[0] = (u8)((s8)D_00372EA0[0] - 1);
    kh1_b3870_why_end(why_t, (u32)LHU(s2 + 18), why_q, why_c);
    return LW(s6 + 820);
}

/* ---- func_001ab0e0: the PPP models drawn through the ordering table (opdma.c func_001aaf88, model flags 0) ----
 *
 * #322 (2026-11-24): func_001b3870's sibling.  The front is b3870's (prm into the scratchpad block, here 10 KiB; the
 * vertices projected into the table at prm +4, s16 triples only, z through prm +68; the light vectors of flag 0x40;
 * the normals lit), with prm +52 (the packet pointer) rounded up to 64 bytes first (the original's mask 0x0FFFFFC0,
 * the translation's 0xFFFFFFC0).  The commands are types 0-7 only, and every primitive is its own DMA packet: a NEXT
 * tag (the type's, +256), the GIF tag (+496), the A+D set-up (TEX0 at +288 for the textured types, +304, +352), its
 * vertices; linked into the ordering table D_0061EEA0 + 0x100 by its depth (the sum of its 12.4 z's by 0x9000 a
 * triangle, 0xc000 a quad, clamped to 0..255), the table's tail made the packet's address where it will land.  Eight
 * at a time are built in one of two 4 KiB halves of the block and copied out to the packet buffer (prm +52, which
 * moves on) with channel 8 (from the scratchpad).  The VU side of each loop is b3870's instruction for instruction
 * (the same registers, flags, Q and clip judgments), so the PlatVu0 it leaves is computed as in N3_LOOP.  config
 * vu0rnat= bit 0x01 (vu0r.c). */
u32 kh1_vu0rn_ab0e0_cmds[8], kh1_vu0rn_ab0e0_prims;

/* a qword copied as the EE's lq / sq (bits, no float) */
#define CPQ(d, s) memcpy(VR_P((u32)(d) & ~15u), VR_P((u32)(s) & ~15u), 16)
/* a register's low word stored by sq with its upper half 0 (the translation's registers: lw / addiu sign-extend) */
#define SQSE(a, v) SQW(a, (u64)(s64)(s32)(u32)(v), 0)

/* one command's primitives: NV 3 or 4 vertices, LIT, TEX as N3_LOOP; PSZ bytes a packet, DIV the depth divisor */
#define N0_LOOP(NV, LIT, TEX, STRIDE, IDX, NRM, STO, VS, PSZ, DIV)                                                     \
    do {                                                                                                               \
        u32 t5 = 0;                                                                                                    \
        while (cn != 0) {                                                                                              \
            u32 t7, t6, vb;                                                                                            \
            t5 &= 1;                                                                                                   \
            t7 = s3 + (t5 << 12) + 2048;                                                                               \
            t6 = 0;                                                                                                    \
            do {                                                                                                       \
                u32 z_;                                                                                                \
                v15 = LQ(s1 + ((u32)LHU(t9 + IDX) << 4));                                                              \
                v16 = LQ(s1 + ((u32)LHU(t9 + IDX + 2) << 4));                                                          \
                v17 = LQ(s1 + ((u32)LHU(t9 + IDX + 4) << 4));                                                          \
                if (NV == 4)                                                                                           \
                    v18 = LQ(s1 + ((u32)LHU(t9 + IDX + 6) << 4));                                                      \
                if (pf & 0x10) {                                                                                       \
                    v7 = v4_sub(v15, v16);                                                                             \
                    v8 = v4_sub(v17, v16);                                                                             \
                    CROSS();                                                                                           \
                    v9 = v4_mrg(2, v4_ftoi(v9, 4), v9);                                                                \
                    if ((s32)PlatVu0Bits(v4_z(v9)) >= 0)                                                               \
                        goto skip0_##NV##LIT##TEX;                                                                     \
                }                                                                                                      \
                v1 = v4_mrg(14, v4_sub(v15, v27), v1);                                                                 \
                v2 = v4_mrg(14, v4_sub(v16, v27), v2);                                                                 \
                v3 = v4_mrg(14, v4_sub(v17, v27), v3);                                                                 \
                v5 = v4_mrg(14, v4_max(v1, v2), v5);                                                                   \
                v5 = v4_mrg(14, v4_max(v5, v3), v5);                                                                   \
                v6 = v4_mrg(14, v4_min(v1, v2), v6);                                                                   \
                v6 = v4_mrg(14, v4_min(v6, v3), v6);                                                                   \
                if (NV == 4) {                                                                                         \
                    v4 = v4_mrg(14, v4_sub(v18, v27), v4);                                                             \
                    v5 = v4_mrg(14, v4_max(v5, v4), v5);                                                               \
                    v6 = v4_mrg(14, v4_min(v6, v4), v6);                                                               \
                }                                                                                                      \
                c5 = v5, c6 = v6, clipped = 1;                                                                         \
                if (n8_clip1(v5, v6, a28, b28, a29) || n8_clip2(v5, v6, a27))                                          \
                    goto skip0_##NV##LIT##TEX;                                                                         \
                if (LIT) {                                                                                             \
                    v22 = LQ(s5 + ((u32)LHU(t9 + NRM) << 4));                                                          \
                    v23 = LQ(s5 + ((u32)LHU(t9 + NRM + 2) << 4));                                                      \
                    v24 = LQ(s5 + ((u32)LHU(t9 + NRM + 4) << 4));                                                      \
                    if (NV == 4)                                                                                       \
                        v25 = LQ(s5 + ((u32)LHU(t9 + NRM + 6) << 4));                                                  \
                    v1 = v4_itof(n3_bytes(LW(t9)), 0);                                                                 \
                    v2 = v4_itof(n3_bytes(LW(t9 + 4)), 0);                                                             \
                    v3 = v4_itof(n3_bytes(LW(t9 + 8)), 0);                                                             \
                    if (NV == 4)                                                                                       \
                        v4 = v4_itof(n3_bytes(LW(t9 + 12)), 0);                                                        \
                    v9 = c880, v10 = c848;                                                                             \
                    v1 = v4_mrg(14, v4_mul(v1, v22), v1);                                                              \
                    v2 = v4_mrg(14, v4_mul(v2, v23), v2);                                                              \
                    v3 = v4_mrg(14, v4_mul(v3, v24), v3);                                                              \
                    if (NV == 4)                                                                                       \
                        v4 = v4_mrg(14, v4_mul(v4, v25), v4);                                                          \
                    v1 = v4_mul(v1, v10);                                                                              \
                    v2 = v4_mul(v2, v10);                                                                              \
                    v3 = v4_mul(v3, v10);                                                                              \
                    if (NV == 4)                                                                                       \
                        v4 = v4_mul(v4, v10);                                                                          \
                } else if (NV == 3) {                                                                                  \
                    v4 = v4_itof(n3_bytes(LW(t9)), 0);                                                                 \
                    v5 = v4_itof(n3_bytes(LW(t9 + 4)), 0);                                                             \
                    v6 = v4_itof(n3_bytes(LW(t9 + 8)), 0);                                                             \
                    v9 = c880, v10 = c848;                                                                             \
                    v1 = v4_mul(v4, v10);                                                                              \
                    v2 = v4_mul(v5, v10);                                                                              \
                    v3 = v4_mul(v6, v10);                                                                              \
                } else {                                                                                               \
                    v5 = v4_itof(n3_bytes(LW(t9)), 0);                                                                 \
                    v6 = v4_itof(n3_bytes(LW(t9 + 4)), 0);                                                             \
                    v7 = v4_itof(n3_bytes(LW(t9 + 8)), 0);                                                             \
                    v8 = v4_itof(n3_bytes(LW(t9 + 12)), 0);                                                            \
                    v9 = c880, v10 = c848;                                                                             \
                    v1 = v4_mul(v5, v10);                                                                              \
                    v2 = v4_mul(v6, v10);                                                                              \
                    v3 = v4_mul(v7, v10);                                                                              \
                    v4 = v4_mul(v8, v10);                                                                              \
                }                                                                                                      \
                v1 = v4_ftoi(v4_max(v4_min(v4_add(v1, v9), v20), v19), 0);                                             \
                v2 = v4_ftoi(v4_max(v4_min(v4_add(v2, v9), v20), v19), 0);                                             \
                v3 = v4_ftoi(v4_max(v4_min(v4_add(v3, v9), v20), v19), 0);                                             \
                if (NV == 4)                                                                                           \
                    v4 = v4_ftoi(v4_max(v4_min(v4_add(v4, v9), v20), v19), 0);                                         \
                vb = t7 + (TEX ? 80 : 64);                                                                             \
                SQ(vb + VS - 32 + 0, v1);                                                                              \
                SQ(vb + VS - 32 + VS, v2);                                                                             \
                SQ(vb + VS - 32 + 2 * VS, v3);                                                                         \
                if (NV == 4)                                                                                           \
                    SQ(vb + VS - 32 + 3 * VS, v4);                                                                     \
                if (TEX) {                                                                                             \
                    u32 o0 = LW(s3 + 864), o1 = LW(s3 + 868), o2 = LW(s3 + 872), o3 = LW(s3 + 876), w_;               \
                    w_ = LW(t9 + STO);                                                                                 \
                    v1 = v4_mrg(14, v4_itof(v4_words((w_ & 0xffff) + o0, (w_ >> 16) + o1, 4096 + o2, o3), 12),        \
                                v4_words(0, 0, 0, o3));                                                                \
                    w_ = LW(t9 + STO + 4);                                                                             \
                    v2 = v4_mrg(14, v4_itof(v4_words((w_ & 0xffff) + o0, (w_ >> 16) + o1, 4096 + o2, o3), 12),        \
                                v4_words(0, 0, 0, o3));                                                                \
                    w_ = LW(t9 + STO + 8);                                                                             \
                    v3 = v4_mrg(14, v4_itof(v4_words((w_ & 0xffff) + o0, (w_ >> 16) + o1, 4096 + o2, o3), 12),        \
                                v4_words(0, 0, 0, o3));                                                                \
                    if (NV == 3) {                                                                                     \
                        v4 = v4_mrg(14, v4_mul(v1, v4_bc(v15, 3)), v4);                                                \
                        v5 = v4_mrg(14, v4_mul(v2, v4_bc(v16, 3)), v5);                                                \
                        v6 = v4_mrg(14, v4_mul(v3, v4_bc(v17, 3)), v6);                                                \
                        SQ(vb, v4);                                                                                    \
                        SQ(vb + 48, v5);                                                                               \
                        SQ(vb + 96, v6);                                                                               \
                    } else {                                                                                           \
                        w_ = LW(t9 + STO + 12);                                                                        \
                        v4 = v4_mrg(14, v4_itof(v4_words((w_ & 0xffff) + o0, (w_ >> 16) + o1, 4096 + o2, o3), 12),    \
                                    v4_words(0, 0, 0, o3));                                                            \
                        v5 = v4_mrg(14, v4_mul(v1, v4_bc(v15, 3)), v5);                                                \
                        v6 = v4_mrg(14, v4_mul(v2, v4_bc(v16, 3)), v6);                                                \
                        v7 = v4_mrg(14, v4_mul(v3, v4_bc(v17, 3)), v7);                                                \
                        v8 = v4_mrg(14, v4_mul(v4, v4_bc(v18, 3)), v8);                                                \
                        SQ(vb, v5);                                                                                    \
                        SQ(vb + 48, v6);                                                                               \
                        SQ(vb + 96, v7);                                                                               \
                        SQ(vb + 144, v8);                                                                              \
                    }                                                                                                  \
                }                                                                                                      \
                v15 = v4_mrg(14, v4_ftoi(v15, 4), v15);                                                                \
                v16 = v4_mrg(14, v4_ftoi(v16, 4), v16);                                                                \
                v17 = v4_mrg(14, v4_ftoi(v17, 4), v17);                                                                \
                SQ(vb + VS - 16, v4_mrg(1, v4_words(0, 0, 0, 0), v15));                                                \
                SQ(vb + 2 * VS - 16, v4_mrg(1, v4_words(0, 0, 0, 0), v16));                                            \
                SQ(vb + 3 * VS - 16, v4_mrg(1, v4_words(0, 0, 0, 0), v17));                                           \
                z_ = PlatVu0Bits(v4_z(v15)) + PlatVu0Bits(v4_z(v16)) + PlatVu0Bits(v4_z(v17));                         \
                if (NV == 4) {                                                                                         \
                    v18 = v4_mrg(14, v4_ftoi(v18, 4), v18);                                                            \
                    SQ(vb + 4 * VS - 16, v4_mrg(1, v4_words(0, 0, 0, 0), v18));                                        \
                    SW(vb + VS - 4, 0x8000);                                                                           \
                    SW(vb + 2 * VS - 4, 0x8000);                                                                       \
                    z_ += PlatVu0Bits(v4_z(v18));                                                                      \
                }                                                                                                      \
                /* the packet's head: the tag, the GIF tag, the A+D set-up */                                         \
                CPQ(t7, s3 + 256);                                                                                     \
                CPQ(t7 + 16, s3 + 496);                                                                                \
                if (TEX) {                                                                                             \
                    CPQ(t7 + 32, s3 + 288);                                                                            \
                    CPQ(t7 + 48, s3 + 304);                                                                            \
                    CPQ(t7 + 64, s3 + 352);                                                                            \
                } else {                                                                                               \
                    CPQ(t7 + 32, s3 + 304);                                                                            \
                    CPQ(t7 + 48, s3 + 352);                                                                            \
                }                                                                                                      \
                {                                                                                                      \
                    /* the depth (pdivw), the ordering table's entry, its tail linked to where the packet will land */ \
                    s32 d_ = (s32)z_ / (s32)(DIV);                                                                     \
                    u32 e_, tl_;                                                                                       \
                    if (KH1_VU0RN_BREAK == 10) d_ += 1;                                                                \
                    e_ = LW(s3 + 384) + ((u32)(d_ < 0 ? 0 : d_ > 255 ? 255 : d_) << 4);                                \
                    SW(s3 + 576 + (t6 << 2), e_);                                                                      \
                    tl_ = vr_hlw(e_ + 8);                                                                              \
                    vr_hsw(e_ + 8, t7);                                                                                \
                    vr_hsw(tl_ + 4, LW(s3 + 820) + (u32)LHU(s3 + 704) * t6);                                           \
                    SW(t7 + 4, e_ + 16);                                                                               \
                }                                                                                                      \
                t7 += PSZ;                                                                                             \
                t6++;                                                                                                  \
                kh1_vu0rn_ab0e0_prims++;                                                                               \
            skip0_##NV##LIT##TEX:                                                                                      \
                cn--;                                                                                                  \
                t9 += STRIDE;                                                                                          \
            } while ((s32)t6 - 8 < 0 && cn > 0);                                                                       \
            if (t6) {                                                                                                  \
                /* the tails made the packets' addresses; then channel 8 copies the half out */                       \
                u32 a1_ = LW(s3 + 820), i_, n_;                                                                        \
                for (i_ = 0; i_ < t6; i_++)                                                                            \
                    SW(LW(s3 + 576 + 4 * i_) + 8, a1_ + i_ * (u32)LHU(s3 + 704));                                      \
                while (kh1_vu0r_hw_rd(0x1000D000u) & 0x100)                                                            \
                    ;                                                                                                  \
                n_ = (u32)LHU(s3 + 706) * t6;                                                                          \
                kh1_vu0r_hw_wr(0x1000D080u, s3 + (t5 << 12) + 2048);                                                   \
                a1_ = LW(s3 + 820);                                                                                    \
                kh1_vu0r_hw_wr(0x1000D010u, a1_);                                                                      \
                kh1_vu0r_hw_wr(0x1000D020u, n_);                                                                       \
                SW(s3 + 820, (n_ << 4) + a1_);                                                                         \
                kh1_vu0r_hw_wr(0x1000D000u, 256);                                                                      \
                t5++;                                                                                                  \
            }                                                                                                          \
        }                                                                                                              \
    } while (0)

u32 kh1_vu0rn_func_001ab0e0(u32 mdl, u32 prm) {
    u32 s3, s6, s7, s0, s1 = 0, s2, s4, s5, t4, t5v, t9, k, pf;
    s32 i8, cn;
    V4 v1, v2, v3, v4, v5, v6, v7, v8, v9, v10, v11, v12, v13, v14, v15, v16, v17, v18, v19, v20, v21, v22, v23,
        v24, v25, v26, v27, v28, v29, v30, v31, v0, acc, lastf, c5, c6, c880, c848;
    f32 q, qp, a27, a28, a29, b28;
    int flagged = 0, clipped = 0;
    V4Sticky stk;
    u8 lmat[64 + 16] __attribute__((aligned(16))); /* func_001b99b8's light matrix (the original's stack) */

#define LDV(n) v##n = v4_ld(PlatVu0.vf[n])
    LDV(0), LDV(1), LDV(2), LDV(3), LDV(4), LDV(5), LDV(6), LDV(7), LDV(8), LDV(9), LDV(10), LDV(11), LDV(12);
    LDV(13), LDV(14), LDV(15), LDV(16), LDV(17), LDV(18), LDV(19), LDV(20), LDV(21), LDV(22), LDV(23), LDV(24);
    LDV(25), LDV(26), LDV(27), LDV(28), LDV(29), LDV(30), LDV(31);
#undef LDV
    acc = v4_ld(PlatVu0.acc);
    lastf = c5 = c6 = acc;
    q = PlatVu0.q;
    qp = 0.0f;
    v4_sticky_init(&stk);

    /* the scratchpad block (10 KiB), prm into it, the packet pointer rounded up to 64 bytes */
    i8 = (s8)D_00372EA0[0];
    s6 = LW(ADR(D_00372EA8) + (u32)i8 * 4);
    D_00372EA0[0] = (u8)(i8 + 1);
    SW(ADR(D_00372EA8) + (u32)(i8 + 1) * 4, s6 + 10240);
    s3 = s6;
    s7 = s6 + 768;
    for (k = 0; k < 80; k += 16)
        CPQ(s7 + k, prm + k);
    SW(s7 + 52, (LW(s7 + 52) + 63) & 0xFFFFFFC0u);
    s4 = LW(s7 + 56);
    if (!s4)
        s4 = mdl + LW(mdl + 8);
    s2 = LW(s7 + 60);
    if (!s2)
        s2 = mdl + LW(mdl + 12);
    SW(s7 + 56, s4);
    SW(s7 + 60, s2);
    v30 = v4_words(0x3C000000u, 0x3C000000u, 0x3C000000u, 0x3C000000u);
    v31 = v4_mul(v4_itof(n3_bytes(LW(s7 + 24)), 0), v30);
    SQ(s3 + 848, v31);
    v31 = v4_itof(n3_bytes(LW(s7 + 28)), 0);
    SQ(s3 + 880, v31);
    t5v = LW(s7 + 4) + ((u32)(s32)LH(mdl + 18) << 4);
    SW(s6 + 912, t5v);
    t4 = LW(s7 + 4);
    SW(s6 + 916, t4);
    s0 = LW(s7);
    pf = s0;

    if (pf & 0x40) {
        /* light vectors (0x001AB4C8): b3870's */
        u32 r13 = LW(s6 + 916), r17 = LW(s6 + 912);
        s32 n = LH(mdl + 18);
        u32 m;
        V4 M16[4], M20[4], M28[4];
        t4 = r13; /* (the header's s4) */
        t5v = r17;
        s1 = r17;
        m = LW(s7 + 32);
        v16 = LQ(m), v17 = LQ(m + 16), v18 = LQ(m + 32), v19 = LQ(m + 48);
        m = LW(s7 + 36);
        v20 = LQ(m), v21 = LQ(m + 16), v22 = LQ(m + 32), v23 = LQ(m + 48);
        m = LW(s7 + 40);
        v24 = LQ(m), v25 = LQ(m + 16), v26 = LQ(m + 32), v27 = LQ(m + 48);
        m = LW(s7 + 44);
        v28 = LQ(m), v29 = LQ(m + 16), v30 = LQ(m + 32), v31 = LQ(m + 48);
#define UNIT(src, dst)                                                                                                 \
    do {                                                                                                               \
        v1 = v4_mrg(14, v4_mul(src, src), v1);                                                                         \
        v1 = v4_mrg(8, v4_add(v1, v4_bc(v1, 1)), v1);                                                                  \
        v1 = v4_mrg(8, v4_add(v1, v4_bc(v1, 2)), v1);                                                                  \
        qp = PlatVu0Sqrt(v4_x(v1));                                                                                    \
        q = qp;                                                                                                        \
        v1 = v4_mrg(8, v4_add(v0, v4_dup(q)), v1);                                                                     \
        qp = v4_div(v4_w(v0), v4_x(v1));                                                                               \
        v2 = v4_sub(v0, v0);                                                                                           \
        q = qp;                                                                                                        \
        dst = v4_mrg(14, v4_mul(src, v4_dup(q)), dst);                                                                 \
    } while (0)
        UNIT(v28, v12);
        UNIT(v29, v13);
        UNIT(v30, v14);
#undef UNIT
        M16[0] = v16, M16[1] = v17, M16[2] = v18, M16[3] = v19;
        M20[0] = v20, M20[1] = v21, M20[2] = v22, M20[3] = v23;
        M28[0] = v28, M28[1] = v29, M28[2] = v30, M28[3] = v31;
        if (n > 0)
            do {
                V4 M[4];
                v1 = v4_itof(v4_words((u32)(s32)LH(s4), (u32)(s32)LH(s4 + 2), (u32)(s32)LH(s4 + 4), 1), 0);
                PROJ(v2, M28, v1);
#define TOL(d, l, cw)                                                                                                  \
    do {                                                                                                               \
        d = v4_mrg(14, v4_sub(cw, v2), d);                                                                             \
        l = v4_mrg(14, v4_mul(d, d), l);                                                                               \
    } while (0)
                TOL(v8, v4, v24);
                TOL(v9, v5, v25);
                TOL(v10, v6, v26);
                TOL(v11, v7, v27);
#undef TOL
                v4 = v4_mrg(8, v4_add(v4, v4_bc(v4, 1)), v4);
                v5 = v4_mrg(8, v4_add(v5, v4_bc(v5, 1)), v5);
                v6 = v4_mrg(8, v4_add(v6, v4_bc(v6, 1)), v6);
                v7 = v4_mrg(8, v4_add(v7, v4_bc(v7, 1)), v7);
                v4 = v4_mrg(8, v4_add(v4, v4_bc(v4, 2)), v4);
                v5 = v4_mrg(8, v4_add(v5, v4_bc(v5, 2)), v5);
                v6 = v4_mrg(8, v4_add(v6, v4_bc(v6, 2)), v6);
                v7 = v4_mrg(8, v4_add(v7, v4_bc(v7, 2)), v7);
                v3 = v4_sub(v3, v3);
                qp = v4_div(v4_w(v0), v4_x(v4));
                v8 = v4_mrg(14, v4_mul(v8, v4_bc(v24, 3)), v8);
                q = qp;
                v8 = v4_mrg(14, v4_mul(v8, v4_dup(q)), v8);
                qp = v4_div(v4_w(v0), v4_x(v5));
                v9 = v4_mrg(14, v4_mul(v9, v4_bc(v25, 3)), v9);
                q = qp;
                v9 = v4_mrg(14, v4_mul(v9, v4_dup(q)), v9);
                qp = v4_div(v4_w(v0), v4_x(v6));
                v10 = v4_mrg(14, v4_mul(v10, v4_bc(v26, 3)), v10);
                q = qp;
                v10 = v4_mrg(14, v4_mul(v10, v4_dup(q)), v10);
                qp = v4_div(v4_w(v0), v4_x(v7));
                v11 = v4_mrg(14, v4_mul(v11, v4_bc(v27, 3)), v11);
                q = qp;
                v11 = v4_mrg(14, v4_mul(v11, v4_dup(q)), v11);
                v8 = v4_mrg(1, v3, v8);
                v9 = v4_mrg(1, v3, v9);
                v10 = v4_mrg(1, v3, v10);
                v11 = v4_mrg(1, v3, v11);
                {
                    V4 a_ = v8, b_ = v9, c_ = v10, d_ = v11;
                    v8 = v4_set(v4_x(a_), v4_x(b_), v4_x(c_), v4_x(d_));
                    v9 = v4_set(v4_y(a_), v4_y(b_), v4_y(c_), v4_y(d_));
                    v10 = v4_set(v4_z(a_), v4_z(b_), v4_z(c_), v4_z(d_));
                    v11 = v4_set(v4_w(a_), v4_w(b_), v4_w(c_), v4_w(d_));
                }
                M[0] = v8, M[1] = v9, M[2] = v10;
#define MAT3(d, x)                                                                                                     \
    do {                                                                                                               \
        acc = v4_mul(M[0], v4_bc(x, 0));                                                                               \
        acc = v4_madd(acc, M[1], v4_bc(x, 1));                                                                         \
        d = v4_madd(acc, M[2], v4_bc(x, 2));                                                                           \
    } while (0)
                MAT3(v4, v12);
                MAT3(v5, v13);
                MAT3(v6, v14);
#undef MAT3
                PROJ(v2, M16, v1);
                qp = v4_div(v4_w(v0), v4_w(v2));
                q = qp;
                v2 = v4_mrg(14, v4_mul(v2, v4_dup(q)), v2);
                v2 = v4_mrg(1, v4_mul(v0, v4_dup(q)), v2);
                SQ(r13, v2);
                v1 = v4_itof(v4_words((u32)(s32)LH(s2), (u32)(s32)LH(s2 + 2), (u32)(s32)LH(s2 + 4), 1), 12);
                v3 = v4_sub(v3, v3);
                M[0] = v4, M[1] = v5, M[2] = v6, M[3] = v11;
                PROJ(v1, M, v1);
                v1 = v4_max(v1, v3);
                PROJ(v1, M20, v1);
                v1 = v4_max(v1, v3);
                SQ(s1, v1);
                s4 += 6;
                r13 += 16;
                s2 += 6;
                s1 += 16;
            } while (--n > 0);
    } else {
        /* the vertices (0x001AB268): s16 triples through vf24-27, z through a second matrix (prm +68) */
        u32 m = LW(s7 + 32), m2, r8 = LW(s7 + 56), r7;
        s32 n = (s32)LHU(mdl + 18);
        V4 M24[4], M20[4];
        v28 = v0;
        v24 = LQ(m), v25 = LQ(m + 16), v26 = LQ(m + 32), v27 = LQ(m + 48);
        M24[0] = v24, M24[1] = v25, M24[2] = v26, M24[3] = v27;
        m2 = LW(s7 + 68);
        r7 = LW(s3 + 916);
        if (m2) {
            v20 = LQ(m2), v21 = LQ(m2 + 16), v22 = LQ(m2 + 32), v23 = LQ(m2 + 48);
        } else
            SW(s7 + 68, LW(s7 + 32));
        M20[0] = v20, M20[1] = v21, M20[2] = v22, M20[3] = v23;
        if (n > 0)
            do {
                int bad;
                v29 = v4_words((u32)(s32)LH(r8), (u32)(s32)LH(r8 + 2), (u32)(s32)LH(r8 + 4), 0);
                v28 = v4_mrg(14, v4_itof(v29, 0), v28);
                PROJ(v31, M24, v28);
                FLAG(v31);
                qp = v4_div(v4_w(v0), v4_w(v31));
                bad = v4_wbad(v31);
                q = qp;
                SQ(r7, v0);
                if (m2) {
                    PROJ_HEAD(M20, v28);
                    if (!bad) {
                        PROJ_TAIL(v30, M20, v28);
                        v29 = v4_mrg(14, v4_mul(v31, v4_dup(q)), v29);
                        v29 = v4_mrg(1, v4_mul(v0, v4_dup(q)), v29);
                        qp = v4_div(v4_w(v0), v4_w(v30));
                        q = qp;
                        v29 = v4_mrg(2, v4_mul(v30, v4_dup(q)), v29);
                        SQ(r7, v29);
                    }
                } else if (!bad) {
                    v29 = v4_mrg(14, v4_mul(v31, v4_dup(q)), v29);
                    v29 = v4_mrg(1, v4_mul(v0, v4_dup(q)), v29);
                    SQ(r7, v29);
                }
                r8 += 6;
                r7 += 16;
            } while (--n > 0);
        /* the normals lit (0x001AB3D8); s0 the light matrix's (stack) address whenever the model has normals */
        if (LH(mdl + 20) != 0)
            s0 = ADR(lmat); /* (the branch's delay slot: also when flag 0x20 skips them) */
        if (LH(mdl + 20) != 0 && !(pf & 0x20)) {
            u32 r2 = s2;
            s32 nn;
            V4 N20[4], N24[4];
            s1 = t5v;
            func_001b99b8((s32)s0, (s32)LW(s7 + 40), (s32)LW(s7 + 44));
            v20 = LQ(s0), v21 = LQ(s0 + 16), v22 = LQ(s0 + 32), v23 = LQ(s0 + 48);
            m = LW(s7 + 36);
            v24 = LQ(m), v25 = LQ(m + 16), v26 = LQ(m + 32), v27 = LQ(m + 48);
            N20[0] = v20, N20[1] = v21, N20[2] = v22, N20[3] = v23;
            N24[0] = v24, N24[1] = v25, N24[2] = v26, N24[3] = v27;
            nn = LH(mdl + 20);
            if (nn > 0)
                do {
                    v29 = v4_words((u32)(s32)LH(r2), (u32)(s32)LH(r2 + 2), (u32)(s32)LH(r2 + 4), 4096);
                    v30 = v4_itof(v29, 12);
                    v31 = v4_sub(v31, v31);
                    PROJ(v30, N20, v30);
                    v30 = v4_max(v30, v31);
                    PROJ(v30, N24, v30);
                    v30 = v4_max(v30, v31);
                    SQ(s1, v30);
                    s1 += 16;
                    r2 += 6;
                } while (--nn > 0);
            t4 = LW(s6 + 916);
            t5v = LW(s6 + 912);
        }
    }

    /* the per-call header (0x001AB7A8) */
    s4 = t4;
    s5 = t5v;
    SD(s6 + 272, 0x5000000000008001ull);
    SD(s6 + 280, 0x000EEEEEu);
    SD(s6 + 296, 6);
    t9 = mdl + LW(mdl + 4);
    if (LH(s7 + 8) != 0) {
        SW(s6 + 304, P8(s7)[8]);
        SW(s6 + 308, P8(s7)[9]);
    } else {
        SW(s6 + 304, P8(mdl)[22]);
        SW(s6 + 308, P8(mdl)[23]);
    }
    SD(s6 + 312, 66);
    CPQ(s6 + 320, ADR(D_0061E8B0) + 96);
    CPQ(s6 + 336, ADR(D_0061E800) + 48);
    SD(s6 + 352, LW(mdl) & 4 ? 0 : 5);
    SD(s6 + 360, 8);
    v27 = LQ(ADR(D_003730A0) + 48);
    v28 = LQ(ADR(D_003730A0) + 64);
    v29 = LQ(ADR(D_003730A0) + 80);
    a27 = n8_abs(v4_w(v27));
    a28 = n8_abs(v4_w(v28));
    a29 = n8_abs(v4_w(v29));
    b28 = N8_ROWS(a28);
    SW(s6 + 384, ADR(D_0061EEA0) + 0x100);
    while (kh1_vu0r_hw_rd(0x1000D000u) & 0x100)
        ;

    /* the commands (0x001AB8A8) */
    for (;;) {
        s32 cmd = (s8)P8(t9)[1];
        u32 ty;
        static const u64 tags[4] = {0x20000009u, 0x2000000Du, 0x2000000Bu, 0x20000010u};
        static const u64 tmpl[4] = {0x8025C00000008001ull, 0xC02DC00000008001ull, 0xA026400000008001ull,
                                    0xF02E400000008001ull};
        static const u64 regs[4] = {0x414141EEull, 0x412412412EEEull, 0x41414141EEull, 0x0412412412412EEEull};
        if ((u64)(s64)cmd >= 8)
            break;
        ty = (u32)cmd;
        kh1_vu0rn_ab0e0_cmds[ty]++;
        SD(s6 + 256, tags[ty >> 1]);
        SD(s6 + 496, tmpl[ty >> 1]);
        SD(s6 + 504, regs[ty >> 1]);
        if (ty & 2) {
            /* TEX0 (+288) and the texture's ST offsets (+864), as b3870 */
            u64 t;
            SW(s6 + 288, LW(t9 + 8) + LHU(s7 + 12));
            SD(s6 + 296, 6);
            SW(s6 + 292, LW(t9 + 12) + ((u32)LHU(s7 + 14) << 5));
            SQW(s3 + 864, 0, 0);
            t = (u64)LW(s3 + 288) | (u64)LW(s3 + 292) << 32;
            SW(s3 + 864, n3_texoff((s32)LW(s7 + 16), ADR(D_003728C0) + (u32)((s64)t >> 24 & 0x3c)));
            SW(s3 + 868, n3_texoff((s32)LW(s7 + 20), ADR(D_003728C0) + (u32)((s64)t >> 28 & 0x3c)));
        }
        cn = LH(t9 + 2);
        t9 += 16;
        SQSE(s3 + 1008, s0);
        SQSE(s3 + 992, s1);
        SQSE(s3 + 976, s2);
        pf = LW(s3 + 768);
        s1 = s4;
        {
            u32 b = ((u32)P8(s3)[503] >> 4) + 2;
            *(u16 *)VR_P(s3 + 706) = (u16)b;
            *(u16 *)VR_P(s3 + 704) = (u16)(b << 4);
        }
        v19 = v4_itof(n3_bytes(0x01000000u), 0);
        v20 = v4_itof(n3_bytes(0xFFFFFFFFu), 0);
        c880 = LQ(s3 + 880);
        c848 = LQ(s3 + 848);
        switch (ty) {
        case 0: N0_LOOP(3, 0, 0, 20, 12, 0, 0, 32, 160, 0x9000); break;
        case 1: N0_LOOP(3, 1, 0, 28, 12, 20, 0, 32, 160, 0x9000); break;
        case 2: N0_LOOP(3, 0, 1, 32, 12, 0, 20, 48, 224, 0x9000); break;
        case 3: N0_LOOP(3, 1, 1, 40, 12, 32, 20, 48, 224, 0x9000); break;
        case 4: N0_LOOP(4, 0, 0, 24, 16, 0, 0, 32, 192, 0xc000); break;
        case 5: N0_LOOP(4, 1, 0, 32, 16, 24, 0, 32, 192, 0xc000); break;
        case 6: N0_LOOP(4, 0, 1, 40, 16, 0, 24, 48, 272, 0xc000); break;
        default: N0_LOOP(4, 1, 1, 48, 16, 40, 24, 48, 272, 0xc000); break;
        }
        while (kh1_vu0r_hw_rd(0x1000D000u) & 0x100)
            ;
        s2 = LW(s3 + 976);
        s1 = LW(s3 + 992);
        s0 = LW(s3 + 1008);
    }

    /* the end (0x001ADFC8) */
#define STV(n) v4_st(PlatVu0.vf[n], v##n)
    STV(1), STV(2), STV(3), STV(4), STV(5), STV(6), STV(7), STV(8), STV(9), STV(10), STV(11), STV(12), STV(13);
    STV(14), STV(15), STV(16), STV(17), STV(18), STV(19), STV(20), STV(21), STV(22), STV(23), STV(24), STV(25);
    STV(26), STV(27), STV(28), STV(29), STV(30), STV(31);
#undef STV
    v4_st(PlatVu0.acc, acc);
    PlatVu0.q = q;
    if (flagged) {
        u32 mac = v4_mac(lastf), st = (mac & 0x0f ? 1 : 0) | (mac & 0xf0 ? 2 : 0);
        PlatVu0.mac = mac;
        PlatVu0.stat = (PlatVu0.stat & ~3u) | st | v4_sticky_st(&stk) << 6;
    }
    if (clipped)
        PlatVu0.clip = v4_clipj(c5, v4_w(v29)) << 18 | v4_clipj(c6, v4_w(v29)) << 12 | v4_clipj(c5, v4_w(v27)) << 6 |
                       v4_clipj(c6, v4_w(v27));
    D_00372EA0[0] = (u8)((s8)D_00372EA0[0] - 1);
    return LW(s6 + 820);
}
