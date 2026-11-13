/* The operations tools/host/vu0r_translate.py's C is written in: the hand-written VU0 packet builders of
 * src/asm/vu0_render_1.s / vu0_render_2.s (docs/vita-port-plan.md 5.1b), translated instruction by instruction
 * from their disassembly at build time into out/gen/vu0r_tr.c, which host/port/vu0r.c includes.
 *
 * The EE's general registers are 128 bits: each one is two u64 locals (the low and the high half); an
 * instruction that is not MMI writes only the low half, as on the EE.  The VU0 registers are include/platform/
 * vu.h's register file PlatVu0 (the same one the vu2c-translated asm of src/ppp/ uses), so what the game's
 * other VU0 code leaves there is read as on the PS2.  Memory is the host's: the game's addresses are 32 bits on
 * every port platform (the Vita, the -m32 host, 32-bit ARM Linux).  Not part of the PS2 build. */
#ifndef KH1_VU0R_OPS_H
#define KH1_VU0R_OPS_H
#include "common.h"
#include "platform/vu.h"

typedef unsigned long kh1_uptr;
/* KH1_VU0R_FAST (host/port/vu0r_fast.c, 2026-11-10 "ppp-native" (c)): the same translation compiled a second time
 * with every op below forced inline (the Vita's gcc kept vu_fmac, vu_ftoi, vu_itof, vu_clipw, vu_move out of line:
 * one call an op, a switch and four-lane loops each) and, on ARM, the FMAC / FTOI / ITOF / CLIPW / MOVE ops as
 * four NEON lanes of PlatVu0's registers.  vu0r.c picks that copy or this one by config vu0rfast=.  Exact against
 * the scalar form on the Vita: its VFP runs with flush-to-zero (host/vita/main.c), as NEON always does; MAX / MINI
 * keep the scalar form's choice on equal or unordered operands (a select, not vmax / vmin). */
#ifdef KH1_VU0R_FAST
#define VR_INL static __inline__ __attribute__((always_inline))
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#define VR_NEON 1
#include <arm_neon.h>
#endif
#else
#define VR_INL static __inline__
#endif
#ifdef KH1_VITA
/* 0.0.68 (the 0.0.67 Vita crash at the Dive's door, eventse/dh_003: a data abort in func_001afac0's store to
 * 0xa1812cb0): the builders OR 0x20000000 into a game pointer for the EE's uncached mirror of the same RAM.  On the
 * Vita the game's memory is the user range below 0xA0000000 (0x81xxxxxx-0x9xxxxxxx), so a pointer in 0xA0000000 -
 * 0xBFFFFFFF is that mirror: bit 29 off is the same bytes, as the EE reads them (kh1-decomp PR 250 did the same for the
 * motion tables).  The -m32 host's heap can sit anywhere, so it is left as it was */
VR_INL u32 vr_ram(u32 a) { return (a & 0xE0000000u) == 0xA0000000u ? a & ~0x20000000u : a; }
#define VR_P(a) ((void *)(kh1_uptr)vr_ram((u32)(a)))
#define VR_UNC(b) (b)
#else
#define VR_P(a) ((void *)(kh1_uptr)(u32)(a))
/* the translator's uncached-mirror ORs (vu0r_translate.py uncached_or): the host's game memory is wherever its
 * heap and data are, so the bit is not added (the same bytes) */
#define VR_UNC(b) 0
#endif
#define SE32(x) ((u64)(s64)(s32)(u32)(x))
/* %hi / %lo of a symbol, as the assembler splits it (the low half sign-extended) */
#define VR_HI(a) (((u32)(kh1_uptr)(a) + 0x8000u) >> 16)
#define VR_LO(a) ((s32)(s16)(u16)(kh1_uptr)(a))

/* the EE's hardware registers (0x1000xxxx: the DMA channels) the builders read and write by address:
 * host/port/vu0r.c turns them into the platform's DMA calls */
u32 kh1_vu0r_hw_rd(u32 a);
void kh1_vu0r_hw_wr(u32 a, u32 v);
void kh1_vu0r_fail(const char *fn, u32 pc);
#define VR_ISHW(a) (((u32)(a) >> 16) == 0x1000u)

VR_INL u64 vr_ld64(u32 a) { u64 v; __builtin_memcpy(&v, VR_P(a), 8); return v; }
VR_INL void vr_sd64(u32 a, u64 v) { __builtin_memcpy(VR_P(a), &v, 8); }
VR_INL u32 vr_lw(u32 a) { u32 v; __builtin_memcpy(&v, VR_P(a), 4); return v; }
VR_INL void vr_sw(u32 a, u32 v) { __builtin_memcpy(VR_P(a), &v, 4); }
VR_INL u32 vr_hlw(u32 a) { return VR_ISHW(a) ? kh1_vu0r_hw_rd(a) : vr_lw(a); }
VR_INL void vr_hsw(u32 a, u32 v) {
    if (VR_ISHW(a))
        kh1_vu0r_hw_wr(a, v);
    else
        vr_sw(a, v);
}

/* the words of a 128-bit register (w0 the lowest) */
#define W0(lo) ((u32)(lo))
#define W1(lo) ((u32)((lo) >> 32))
#define WQ(a, b) ((u64)(u32)(a) | (u64)(u32)(b) << 32)

/* pextlb / pextlh: the low 8 bytes (4 halves) of rt and rs interleaved, rt's first */
VR_INL void vr_pextlb(u64 *dl, u64 *dh, u64 s, u64 t) {
    u64 l = 0, h = 0;
    int i;
    for (i = 0; i < 4; i++)
        l |= (t >> (8 * i) & 0xff) << (16 * i) | (s >> (8 * i) & 0xff) << (16 * i + 8);
    for (i = 0; i < 4; i++)
        h |= (t >> (8 * (i + 4)) & 0xff) << (16 * i) | (s >> (8 * (i + 4)) & 0xff) << (16 * i + 8);
    *dl = l;
    *dh = h;
}
VR_INL void vr_pextlh(u64 *dl, u64 *dh, u64 s, u64 t) {
    u64 l = 0, h = 0;
    int i;
    for (i = 0; i < 2; i++)
        l |= (t >> (16 * i) & 0xffff) << (32 * i) | (s >> (16 * i) & 0xffff) << (32 * i + 16);
    for (i = 0; i < 2; i++)
        h |= (t >> (16 * (i + 2)) & 0xffff) << (32 * i) | (s >> (16 * (i + 2)) & 0xffff) << (32 * i + 16);
    *dl = l;
    *dh = h;
}

/* the LO / HI pair: 128 bits each (pdivw writes both halves; mult / div the low one) */
VR_INL void vr_div(u64 *lo, u64 *hi, u32 s, u32 t) {
    s32 a = (s32)s, b = (s32)t;
    if (b == 0) {
        *lo = SE32(a < 0 ? 1 : -1);
        *hi = SE32(a);
    } else if (a == (s32)0x80000000 && b == -1) {
        *lo = SE32(a);
        *hi = 0;
    } else {
        *lo = SE32(a / b);
        *hi = SE32(a % b);
    }
}
VR_INL void vr_divu(u64 *lo, u64 *hi, u32 s, u32 t) {
    if (t == 0) {
        *lo = SE32(0xffffffffu);
        *hi = SE32(s);
    } else {
        *lo = SE32(s / t);
        *hi = SE32(s % t);
    }
}

/* ---- VU0 (macro mode) ---- */
#define VF(n) PlatVu0.vf[n]

/* the MAC and status flags of a result (vu0.c's vu0_set): Z bits 0-3, S bits 4-7, w in the low bit */
VR_INL void vu_flags(int mask, const f32 *r) {
    u32 mac = 0, st;
    int i;
    for (i = 0; i < 4; i++) {
        if (!(mask & (8 >> i)))
            continue;
        if (r[i] == 0.0f)
            mac |= 8 >> i;
        if (PlatVu0Bits(r[i]) & 0x80000000)
            mac |= 0x80 >> i;
    }
    st = (mac & 0x0f ? 1 : 0) | (mac & 0xf0 ? 2 : 0);
    PlatVu0.mac = mac;
    PlatVu0.stat = (PlatVu0.stat & ~3u) | st | (st << 6);
}

/* fd (d < 0: ACC) = fs op ft (bc: ft's field 0-3, 4 Q, -1 the vector); MADD / MSUB from ACC.  flags: set the
 * MAC / status flags (only where the function reads them) */
#ifdef VR_NEON
/* a > b and a < b lane by lane.  Not vcgtq_f32 / vcltq_f32: without -funsafe-math-optimizations gcc (15) does those
 * as four scalar compares (NEON's flush to zero is not IEEE), moving each lane out and the mask back through memory */
VR_INL uint32x4_t vn_gt(float32x4_t a, float32x4_t b) {
    uint32x4_t m;
    __asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(m) : "w"(a), "w"(b));
    return m;
}
#define vn_lt(a, b) vn_gt(b, a)
/* PlatVu0's registers read and written as plain vectors (4-byte aligned), not by vld1q / vst1q: gcc then knows which
 * register a store wrote and keeps the values in NEON registers from one op to the next instead of reloading them */
typedef float32x4_t vn_q __attribute__((aligned(4)));
#define VN_LD(p) (*(const vn_q *)(p))
/* 2026-11-13 (busy-profile, docs/native-plan.md "Busier scenes"): vu_flags on the NEON result itself.  The scalar form
 * stores the vector and tests each field with a VFP compare (r == 0.0f, a vcmpe and a vmrs) and its sign bit; here
 * zero is the bits without the sign all 0 (vceq.i32 on the bits shifted left by one), the sign the top bit, both as
 * NEON integer masks against each field's MAC bit, joined into one word.  The same flags: a NEON result is never a
 * denormal (NEON flushes them), so "all 0 but the sign" is exactly what r == 0.0f says, and a NaN is neither.  The
 * translated builders' flagged FMACs (ab0e0's vertex loop, b6910's) were their hottest lines after the divide.
 * kh1_vu0r_nflags (config vu0rflags=, host KH1_HOST_VU0RFLAGS; 1 by default) 0: vu_flags as before. */
extern int kh1_vu0r_nflags;
#ifndef KH1_VU0R_FLAGS_BREAK
#define KH1_VU0R_FLAGS_BREAK 0 /* tests/host/vu0r_flags_test.c compiles a fault in with 1..3 */
#endif
VR_INL void vn_flags(int mask, float32x4_t r) {
    const u32 zb[4] = {mask & 8 ? 8u : 0u, mask & 4 ? 4u : 0u, mask & 2 ? 2u : 0u, mask & 1 ? 1u : 0u};
    const u32 sb[4] = {mask & 8 ? 0x80u : 0u, mask & 4 ? 0x40u : 0u, mask & 2 ? 0x20u : 0u,
                       mask & 1 ? (KH1_VU0R_FLAGS_BREAK == 1 ? 0u : 0x10u) : 0u};
    uint32x4_t u = vreinterpretq_u32_f32(r), z, sg, m;
    uint32x2_t f;
    u32 mac, st;
    z = vceqq_u32(vshlq_n_u32(u, KH1_VU0R_FLAGS_BREAK == 2 ? 2 : 1), vdupq_n_u32(0)); /* +-0 */
    sg = vreinterpretq_u32_s32(vshrq_n_s32(vreinterpretq_s32_u32(u), 31));          /* the sign: all ones */
    m = vorrq_u32(vandq_u32(z, vld1q_u32(zb)), vandq_u32(sg, vld1q_u32(sb)));
    f = vorr_u32(vget_low_u32(m), vget_high_u32(m));
    f = vorr_u32(f, vrev64_u32(f));
    mac = vget_lane_u32(f, 0);
    st = (mac & 0x0f ? 1 : 0) | (mac & 0xf0 ? 2 : 0);
    PlatVu0.mac = mac;
    PlatVu0.stat = (PlatVu0.stat & ~3u) | st | (KH1_VU0R_FLAGS_BREAK == 3 ? 0 : st << 6);
}
/* a result into fd's (or ACC's) fields in mask */
VR_INL void vn_st(f32 *p, int mask, float32x4_t r) {
    if (mask == 15) {
        *(vn_q *)p = r;
        return;
    }
    if (mask & 8)
        vst1q_lane_f32(p, r, 0);
    if (mask & 4)
        vst1q_lane_f32(p + 1, r, 1);
    if (mask & 2)
        vst1q_lane_f32(p + 2, r, 2);
    if (mask & 1)
        vst1q_lane_f32(p + 3, r, 3);
}
VR_INL void vn_put(int d, int mask, float32x4_t r) {
    if (d < 0)
        vn_st(PlatVu0.acc, mask, r);
    else if (d > 0)
        vn_st(VF(d), mask, r);
}
VR_INL void vu_fmac(int op, int d, int mask, int s, int t, int bc, int flags) {
    float32x4_t a = VN_LD(VF(s)), b, r;
    b = bc < 0 ? VN_LD(VF(t)) : bc == 4 ? vdupq_n_f32(PlatVu0.q) : vdupq_n_f32(VF(t)[bc]);
    switch (op) {
    case PLAT_VU0_ADD: r = vaddq_f32(a, b); break;
    case PLAT_VU0_SUB: r = vsubq_f32(a, b); break;
    case PLAT_VU0_MUL: r = vmulq_f32(a, b); break;
    case PLAT_VU0_MADD: r = vaddq_f32(VN_LD(PlatVu0.acc), vmulq_f32(a, b)); break;
    case PLAT_VU0_MSUB: r = vsubq_f32(VN_LD(PlatVu0.acc), vmulq_f32(a, b)); break;
    case PLAT_VU0_MAX: r = vbslq_f32(vn_gt(a, b), a, b); break;
    default: r = vbslq_f32(vn_lt(a, b), a, b); break;
    }
    if (flags && op != PLAT_VU0_MAX && op != PLAT_VU0_MINI) {
        if (kh1_vu0r_nflags)
            vn_flags(mask, r);
        else {
            f32 f_[4];
            vst1q_f32(f_, r);
            vu_flags(mask, f_);
        }
    }
    vn_put(d, mask, r);
}
#else
VR_INL void vu_fmac(int op, int d, int mask, int s, int t, int bc, int flags) {
    f32 r[4];
    int i;
    for (i = 0; i < 4; i++) {
        f32 a = VF(s)[i];
        f32 b = bc < 0 ? VF(t)[i] : bc == 4 ? PlatVu0.q : VF(t)[bc];
        switch (op) {
        case PLAT_VU0_ADD: r[i] = a + b; break;
        case PLAT_VU0_SUB: r[i] = a - b; break;
        case PLAT_VU0_MUL: r[i] = a * b; break;
        case PLAT_VU0_MADD: r[i] = PlatVu0.acc[i] + a * b; break;
        case PLAT_VU0_MSUB: r[i] = PlatVu0.acc[i] - a * b; break;
        case PLAT_VU0_MAX: r[i] = a > b ? a : b; break;
        default: r[i] = a < b ? a : b; break;
        }
    }
    if (flags && op != PLAT_VU0_MAX && op != PLAT_VU0_MINI)
        vu_flags(mask, r);
    for (i = 0; i < 4; i++)
        if (mask & (8 >> i)) {
            if (d < 0)
                PlatVu0.acc[i] = r[i];
            else if (d > 0)
                VF(d)[i] = r[i];
        }
}
#endif
VR_INL void vu_opmula(int s, int t, int flags) {
    f32 *a = VF(s), *b = VF(t), r[4];
    r[0] = a[1] * b[2];
    r[1] = a[2] * b[0];
    r[2] = a[0] * b[1];
    r[3] = 0.0f;
    if (flags)
        vu_flags(0xe, r);
    PlatVu0.acc[0] = r[0];
    PlatVu0.acc[1] = r[1];
    PlatVu0.acc[2] = r[2];
}
VR_INL void vu_opmsub(int d, int s, int t, int flags) {
    f32 *a = VF(s), *b = VF(t), r[4];
    r[0] = PlatVu0.acc[0] - a[1] * b[2];
    r[1] = PlatVu0.acc[1] - a[2] * b[0];
    r[2] = PlatVu0.acc[2] - a[0] * b[1];
    r[3] = 0.0f;
    if (flags)
        vu_flags(0xe, r);
    if (d) {
        VF(d)[0] = r[0];
        VF(d)[1] = r[1];
        VF(d)[2] = r[2];
    }
}
#ifdef VR_NEON
VR_INL void vu_move(int d, int mask, int s, int rot) {
    float32x4_t a = VN_LD(VF(s));
    if (d > 0)
        vn_st(VF(d), mask, rot & 3 ? (rot & 3) == 1 ? vextq_f32(a, a, 1) : (rot & 3) == 2 ? vextq_f32(a, a, 2)
                                                                                        : vextq_f32(a, a, 3)
                                   : a);
}
VR_INL void vu_ftoi(int d, int mask, int s, int frac) {
    float32x4_t a = VN_LD(VF(s));
    if (frac)
        a = vmulq_f32(a, vdupq_n_f32((f32)(1 << frac)));
    if (d > 0)
        vn_st(VF(d), mask, vreinterpretq_f32_s32(vcvtq_s32_f32(a)));
}
VR_INL void vu_itof(int d, int mask, int s, int frac) {
    float32x4_t r = vcvtq_f32_s32(vreinterpretq_s32_f32(VN_LD(VF(s))));
    r = vmulq_f32(r, vdupq_n_f32(1.0f / (f32)(1 << frac)));
    if (d > 0)
        vn_st(VF(d), mask, r);
}
#else
VR_INL void vu_move(int d, int mask, int s, int rot) {
    f32 r[4];
    int i;
    for (i = 0; i < 4; i++)
        r[i] = VF(s)[(i + rot) & 3];
    if (d)
        for (i = 0; i < 4; i++)
            if (mask & (8 >> i))
                VF(d)[i] = r[i];
}
VR_INL void vu_ftoi(int d, int mask, int s, int frac) {
    f32 r[4];
    int i;
    for (i = 0; i < 4; i++)
        r[i] = PlatVu0Float((u32)PlatVu0Ftoi0(VF(s)[i] * (f32)(1 << frac)));
    if (d)
        for (i = 0; i < 4; i++)
            if (mask & (8 >> i))
                VF(d)[i] = r[i];
}
VR_INL void vu_itof(int d, int mask, int s, int frac) {
    f32 r[4];
    int i;
    for (i = 0; i < 4; i++)
        r[i] = (f32)(s32)PlatVu0Bits(VF(s)[i]) * (1.0f / (f32)(1 << frac));
    if (d)
        for (i = 0; i < 4; i++)
            if (mask & (8 >> i))
                VF(d)[i] = r[i];
}
#endif
/* vdiv / vsqrt (the result, which the translation puts in Q when the divider is done): the VU has no infinity: x / 0 is the largest float with the quotient's sign */
VR_INL f32 vu_div(int s, int sf, int t, int tf) {
    f32 a = VF(s)[sf], b = VF(t)[tf];
    if (b == 0.0f) {
        u32 sg = (PlatVu0Bits(a) ^ PlatVu0Bits(b)) & 0x80000000;
        return PlatVu0Float(sg | 0x7F7FFFFF);
    }
    return a / b;
}
VR_INL f32 vu_sqrt(int t, int tf) { return PlatVu0Sqrt(VF(t)[tf]); }
/* vclipw.xyz fs, ft.w: the clip flag register shifts six bits up and takes the judgments of fs.xyz against
 * |ft.w| (+x 1, -x 2, +y 4, -y 8, +z 0x10, -z 0x20); 24 bits are kept */
#ifdef VR_NEON
VR_INL void vu_clipw(int s, int t) {
    static const u32 hi_[4] = {1, 4, 0x10, 0}, lo_[4] = {2, 8, 0x20, 0};
    float32x4_t a = VN_LD(VF(s)), w = vdupq_n_f32(VF(t)[3]);
    uint32x4_t m;
    uint32x2_t f;
    w = vabsq_f32(w);
    m = vorrq_u32(vandq_u32(vn_gt(a, w), vld1q_u32(hi_)), vandq_u32(vn_lt(a, vnegq_f32(w)), vld1q_u32(lo_)));
    f = vorr_u32(vget_low_u32(m), vget_high_u32(m));
    PlatVu0.clip = ((PlatVu0.clip << 6) | vget_lane_u32(f, 0) | vget_lane_u32(f, 1)) & 0xffffff;
}
/* 2026-11-13 (busy-profile, docs/native-plan.md "Busier scenes"): a run of 2-4 vclipw (vu0r_translate.py fuse_clips:
 * ab0e0's and the other builders' triangles test six a time, four and two).  Each judgment as vu_clipw makes it, in
 * its six bits of the run (the first highest), ORed in NEON and moved to the clip register once: what the vclipw one
 * after another leave, bit for bit (the register shifts 6 a test and keeps 24 bits; vclipw reads no register another
 * writes).  kh1_vu0r_nclip (config vu0rclip=, host KH1_HOST_VU0RCLIP; 1 by default) 0: one vu_clipw after another. */
extern int kh1_vu0r_nclip;
#ifndef KH1_VU0R_CLIP_BREAK
#define KH1_VU0R_CLIP_BREAK 0 /* tests/host/vu0r_flags_test.c compiles a fault in with 1..2 */
#endif
VR_INL uint32x4_t vn_clipj(int s, int t) {
    const u32 hi_[4] = {1, 4, 0x10, 0}, lo_[4] = {2, KH1_VU0R_CLIP_BREAK == 1 ? 4 : 8, 0x20, 0};
    float32x4_t a = VN_LD(VF(s)), w = vabsq_f32(vdupq_n_f32(VF(t)[3]));
    return vorrq_u32(vandq_u32(vn_gt(a, w), vld1q_u32(hi_)), vandq_u32(vn_lt(a, vnegq_f32(w)), vld1q_u32(lo_)));
}
VR_INL void vn_clipput(uint32x4_t m, int n) {
    uint32x2_t f = vorr_u32(vget_low_u32(m), vget_high_u32(m));
    f = vorr_u32(f, vrev64_u32(f));
    u32 old = n >= 4 ? 0 : PlatVu0.clip << (6 * n + (KH1_VU0R_CLIP_BREAK == 2 ? 6 : 0)); /* n tests shift it 6n */
    PlatVu0.clip = (old | vget_lane_u32(f, 0)) & 0xffffff;
}
VR_INL void vu_clipw2(int s1, int t1, int s2, int t2) {
    if (!kh1_vu0r_nclip) {
        vu_clipw(s1, t1), vu_clipw(s2, t2);
        return;
    }
    vn_clipput(vorrq_u32(vshlq_n_u32(vn_clipj(s1, t1), 6), vn_clipj(s2, t2)), 2);
}
VR_INL void vu_clipw3(int s1, int t1, int s2, int t2, int s3, int t3) {
    if (!kh1_vu0r_nclip) {
        vu_clipw(s1, t1), vu_clipw(s2, t2), vu_clipw(s3, t3);
        return;
    }
    vn_clipput(vorrq_u32(vorrq_u32(vshlq_n_u32(vn_clipj(s1, t1), 12), vshlq_n_u32(vn_clipj(s2, t2), 6)),
                         vn_clipj(s3, t3)), 3);
}
VR_INL void vu_clipw4(int s1, int t1, int s2, int t2, int s3, int t3, int s4, int t4) {
    if (!kh1_vu0r_nclip) {
        vu_clipw(s1, t1), vu_clipw(s2, t2), vu_clipw(s3, t3), vu_clipw(s4, t4);
        return;
    }
    vn_clipput(vorrq_u32(vorrq_u32(vshlq_n_u32(vn_clipj(s1, t1), 18), vshlq_n_u32(vn_clipj(s2, t2), 12)),
                         vorrq_u32(vshlq_n_u32(vn_clipj(s3, t3), 6), vn_clipj(s4, t4))), 4);
}
#else
VR_INL void vu_clipw(int s, int t) {
    f32 w = VF(t)[3];
    u32 f = 0;
    int i;
    if (w < 0.0f)
        w = -w;
    for (i = 0; i < 3; i++) {
        if (VF(s)[i] > w)
            f |= 1u << (i * 2);
        if (VF(s)[i] < -w)
            f |= 2u << (i * 2);
    }
    PlatVu0.clip = ((PlatVu0.clip << 6) | f) & 0xffffff;
}
/* vu0r_translate.py fuse_clips's runs, one vclipw after another */
#define vu_clipw2(s1, t1, s2, t2) (vu_clipw(s1, t1), vu_clipw(s2, t2))
#define vu_clipw3(s1, t1, s2, t2, s3, t3) (vu_clipw(s1, t1), vu_clipw(s2, t2), vu_clipw(s3, t3))
#define vu_clipw4(s1, t1, s2, t2, s3, t3, s4, t4) (vu_clipw(s1, t1), vu_clipw(s2, t2), vu_clipw(s3, t3), vu_clipw(s4, t4))
#endif
VR_INL void vu_lq(int n, u32 a) {
    if (n)
        __builtin_memcpy(VF(n), VR_P(a & ~15u), 16);
}
VR_INL void vu_sq(int n, u32 a) { __builtin_memcpy(VR_P(a & ~15u), VF(n), 16); }
VR_INL void vu_qmtc2(int n, u64 lo, u64 hi) {
    if (!n)
        return;
    VF(n)[0] = PlatVu0Float(W0(lo));
    VF(n)[1] = PlatVu0Float(W1(lo));
    VF(n)[2] = PlatVu0Float(W0(hi));
    VF(n)[3] = PlatVu0Float(W1(hi));
}
VR_INL void vu_qmfc2(u64 *lo, u64 *hi, int n) {
    *lo = WQ(PlatVu0Bits(VF(n)[0]), PlatVu0Bits(VF(n)[1]));
    *hi = WQ(PlatVu0Bits(VF(n)[2]), PlatVu0Bits(VF(n)[3]));
}

#include "vu0r_mat.h"
#endif
