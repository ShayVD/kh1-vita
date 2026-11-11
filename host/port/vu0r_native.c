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
#include "platform/vu.h"
#include "vu0r_ops.h"
#include "vu0r_v4.h"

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
        u32 a_ = (u32)(a) & ~15u;                                                                                      \
        vr_sd64(a_, lo);                                                                                               \
        vr_sd64(a_ + 8, hi);                                                                                           \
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
V4_INL int n8_clip1(V4 v5, V4 v6, f32 a13, f32 a14) {
    f32 x5 = v4_x(v5), y5 = v4_y(v5), x6 = v4_x(v6), y6 = v4_y(v6);
    return x5 < -a13 || y5 < -a13 || x6 > a13 || y6 > a13 || x5 > a14 || y5 > a14 || x6 < -a14 || y6 < -a14;
}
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

/* the sprites the native func_001b8198 wrote (the log's vu0r line) */
u32 kh1_vu0rn_b8198_drawn;

u32 kh1_vu0rn_func_001b8198(u32 src, u32 prm, u32 n) {
    u32 a3 = LHU(prm + 2), t8, t9, a1, a2, fog = ADR(D_00372800), cnt = 0;
    u32 sf = LHU(src), kind;
    s32 t7;
    u64 t3;
    V4 M28[4], M8[4], v0, v1, v2, v3, v4, v5, v6, v7, v12, v13, v14, v15, v18, v19;
    V4 v20, v21, v22, v23, v24, v25, v26, v27, acc, lastf;
    f32 q, qp, a12, a13, a14;
    int flagged = 0, clipped = 0;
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
            if (n8_clip1(v5, v6, a13, a14))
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
            t8 += 112;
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
            if (n8_clip1(v5, v6, a13, a14))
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
            t8 += 112;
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
            if (n8_clip1(v5, v6, a13, a14))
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
            t8 += 224;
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
            if (n8_clip1(v5, v6, a13, a14))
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
            t8 += 224;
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
        if (a3 & 0x10) {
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
