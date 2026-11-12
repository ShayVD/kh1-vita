/* Four-lane VU0 arithmetic on local registers, for host/port/vu0r_native.c's hand-written builders (2026-11-11,
 * vu0-native).  Each op gives the bits host/port/vu0r_ops.h's op gives on the same platform: on ARM the NEON form
 * vu0r_ops.h uses with KH1_VU0R_FAST (exact against its scalar form under the Vita's flush-to-zero), elsewhere the
 * scalar form (the -m32 host's SSE floats).  MADD is a multiply then an add (two roundings, as the VU's FMAC and the
 * translation do; the build has -ffp-contract=off), MAX / MINI a compare and select (the scalar form's choice on
 * equal or unordered operands), FTOI truncating and saturating, ITOF a convert then a multiply by 2^-frac.
 * The VU registers live in locals of these types; the caller writes them back to PlatVu0 when it is done.
 * Not part of the PS2 build. */
#ifndef KH1_VU0R_V4_H
#define KH1_VU0R_V4_H
#include "common.h"
#include "platform/vu.h"

#define V4_INL static __inline__ __attribute__((always_inline))

#if (defined(__ARM_NEON) || defined(__ARM_NEON__)) && !defined(KH1_VU0R_V4_SCALAR)
#define V4_NEON 1
#include <arm_neon.h>
typedef float32x4_t V4;
/* a > b lane by lane (vcgt.f32 by inline asm: gcc does vcgtq_f32 as four scalar compares without
 * -funsafe-math-optimizations, host/port/vu0r_ops.h) */
V4_INL uint32x4_t v4_gtm(V4 a, V4 b) {
    uint32x4_t m;
    __asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(m) : "w"(a), "w"(b));
    return m;
}
V4_INL V4 v4_ld(const void *p) { return vld1q_f32((const f32 *)p); }
V4_INL void v4_st(void *p, V4 a) { vst1q_f32((f32 *)p, a); }
V4_INL V4 v4_set(f32 x, f32 y, f32 z, f32 w) {
    f32 t[4] __attribute__((aligned(16)));
    t[0] = x, t[1] = y, t[2] = z, t[3] = w;
    return vld1q_f32(t);
}
V4_INL V4 v4_dup(f32 a) { return vdupq_n_f32(a); }
V4_INL f32 v4_x(V4 a) { return vgetq_lane_f32(a, 0); }
V4_INL f32 v4_y(V4 a) { return vgetq_lane_f32(a, 1); }
V4_INL f32 v4_z(V4 a) { return vgetq_lane_f32(a, 2); }
V4_INL f32 v4_w(V4 a) { return vgetq_lane_f32(a, 3); }
/* field i (0 x .. 3 w) in every lane */
V4_INL V4 v4_bc(V4 a, int i) {
    return i == 0 ? vdupq_lane_f32(vget_low_f32(a), 0) : i == 1 ? vdupq_lane_f32(vget_low_f32(a), 1)
         : i == 2 ? vdupq_lane_f32(vget_high_f32(a), 0) : vdupq_lane_f32(vget_high_f32(a), 1);
}
V4_INL V4 v4_add(V4 a, V4 b) { return vaddq_f32(a, b); }
V4_INL V4 v4_sub(V4 a, V4 b) { return vsubq_f32(a, b); }
V4_INL V4 v4_mul(V4 a, V4 b) { return vmulq_f32(a, b); }
V4_INL V4 v4_madd(V4 acc, V4 a, V4 b) { return vaddq_f32(acc, vmulq_f32(a, b)); }
V4_INL V4 v4_max(V4 a, V4 b) { return vbslq_f32(v4_gtm(a, b), a, b); }
V4_INL V4 v4_min(V4 a, V4 b) { return vbslq_f32(v4_gtm(b, a), a, b); }
/* the lanes of n in the VU field mask m (8 x, 4 y, 2 z, 1 w), the others from o */
V4_INL V4 v4_mrg(int m, V4 n, V4 o) {
    uint32x4_t k;
    if (m == 15)
        return n;
    k = vcombine_u32(vcreate_u32((m & 8 ? 0xffffffffull : 0) | (m & 4 ? 0xffffffff00000000ull : 0)),
                     vcreate_u32((m & 2 ? 0xffffffffull : 0) | (m & 1 ? 0xffffffff00000000ull : 0)));
    return vbslq_f32(k, n, o);
}
V4_INL V4 v4_ftoi(V4 a, int frac) {
    if (frac)
        a = vmulq_f32(a, vdupq_n_f32((f32)(1 << frac)));
    return vreinterpretq_f32_s32(vcvtq_s32_f32(a));
}
V4_INL V4 v4_itof(V4 a, int frac) {
    return vmulq_f32(vcvtq_f32_s32(vreinterpretq_s32_f32(a)), vdupq_n_f32(1.0f / (f32)(1 << frac)));
}
/* the four words, as integers (an FTOI's result or a QMTC2's bits) */
V4_INL V4 v4_words(u32 a, u32 b, u32 c, u32 d) {
    return vreinterpretq_f32_u32(vcombine_u32(vcreate_u32(a | (u64)b << 32), vcreate_u32(c | (u64)d << 32)));
}
V4_INL u32 v4_wordw(V4 a) { return vgetq_lane_u32(vreinterpretq_u32_f32(a), 3); }
/* MAC-flag history (vu0r_ops.h vu_flags, kept over a run of flagged FMACs): any lane 0 so far / any lane's sign
 * bit so far */
typedef struct {
    uint32x4_t z, s;
} V4Sticky;
V4_INL void v4_sticky_init(V4Sticky *k) { k->z = k->s = vdupq_n_u32(0); }
V4_INL void v4_sticky_add(V4Sticky *k, V4 r) {
    k->z = vorrq_u32(k->z, vceqq_f32(r, vdupq_n_f32(0.0f)));
    k->s = vorrq_u32(k->s, vreinterpretq_u32_f32(r));
}
V4_INL u32 v4_sticky_st(const V4Sticky *k) {
    uint32x2_t z = vorr_u32(vget_low_u32(k->z), vget_high_u32(k->z));
    uint32x2_t s = vorr_u32(vget_low_u32(k->s), vget_high_u32(k->s));
    return ((vget_lane_u32(z, 0) | vget_lane_u32(z, 1)) ? 1 : 0) |
           ((vget_lane_u32(s, 0) | vget_lane_u32(s, 1)) & 0x80000000u ? 2 : 0);
}
#else
typedef struct {
    f32 f[4];
} V4;
V4_INL V4 v4_ld(const void *p) {
    V4 r;
    __builtin_memcpy(r.f, p, 16);
    return r;
}
V4_INL void v4_st(void *p, V4 a) { __builtin_memcpy(p, a.f, 16); }
V4_INL V4 v4_set(f32 x, f32 y, f32 z, f32 w) {
    V4 r;
    r.f[0] = x, r.f[1] = y, r.f[2] = z, r.f[3] = w;
    return r;
}
V4_INL V4 v4_dup(f32 a) { return v4_set(a, a, a, a); }
V4_INL f32 v4_x(V4 a) { return a.f[0]; }
V4_INL f32 v4_y(V4 a) { return a.f[1]; }
V4_INL f32 v4_z(V4 a) { return a.f[2]; }
V4_INL f32 v4_w(V4 a) { return a.f[3]; }
V4_INL V4 v4_bc(V4 a, int i) { return v4_dup(a.f[i]); }
#define V4_LANES(e)                                                                                                    \
    V4 r;                                                                                                              \
    int i;                                                                                                             \
    for (i = 0; i < 4; i++)                                                                                            \
        r.f[i] = e;                                                                                                    \
    return r
V4_INL V4 v4_add(V4 a, V4 b) { V4_LANES(a.f[i] + b.f[i]); }
V4_INL V4 v4_sub(V4 a, V4 b) { V4_LANES(a.f[i] - b.f[i]); }
V4_INL V4 v4_mul(V4 a, V4 b) { V4_LANES(a.f[i] * b.f[i]); }
V4_INL V4 v4_madd(V4 acc, V4 a, V4 b) { V4_LANES(acc.f[i] + a.f[i] * b.f[i]); }
V4_INL V4 v4_max(V4 a, V4 b) { V4_LANES(a.f[i] > b.f[i] ? a.f[i] : b.f[i]); }
V4_INL V4 v4_min(V4 a, V4 b) { V4_LANES(a.f[i] < b.f[i] ? a.f[i] : b.f[i]); }
V4_INL V4 v4_mrg(int m, V4 n, V4 o) { V4_LANES(m & (8 >> i) ? n.f[i] : o.f[i]); }
V4_INL V4 v4_ftoi(V4 a, int frac) { V4_LANES(PlatVu0Float((u32)PlatVu0Ftoi0(a.f[i] * (f32)(1 << frac)))); }
V4_INL V4 v4_itof(V4 a, int frac) { V4_LANES((f32)(s32)PlatVu0Bits(a.f[i]) * (1.0f / (f32)(1 << frac))); }
#undef V4_LANES
V4_INL V4 v4_words(u32 a, u32 b, u32 c, u32 d) {
    return v4_set(PlatVu0Float(a), PlatVu0Float(b), PlatVu0Float(c), PlatVu0Float(d));
}
V4_INL u32 v4_wordw(V4 a) { return PlatVu0Bits(a.f[3]); }
typedef struct {
    u32 st;
} V4Sticky;
V4_INL void v4_sticky_init(V4Sticky *k) { k->st = 0; }
V4_INL void v4_sticky_add(V4Sticky *k, V4 r) {
    int i;
    for (i = 0; i < 4; i++) {
        if (r.f[i] == 0.0f)
            k->st |= 1;
        if (PlatVu0Bits(r.f[i]) & 0x80000000u)
            k->st |= 2;
    }
}
V4_INL u32 v4_sticky_st(const V4Sticky *k) { return k->st; }
#endif

/* vdiv Q, vf0w, x (vu0r_ops.h vu_div): the VU has no infinity, x / 0 is the largest float with the quotient's sign */
V4_INL f32 v4_div(f32 a, f32 b) {
    if (b == 0.0f)
        return PlatVu0Float(((PlatVu0Bits(a) ^ PlatVu0Bits(b)) & 0x80000000u) | 0x7F7FFFFFu);
    return a / b;
}
/* a MAC flag word (vu0r_ops.h vu_flags with every field): Z bits 0-3, S bits 4-7, w in the low bit */
V4_INL u32 v4_mac(V4 r) {
    u32 mac = 0;
    f32 f[4];
    int i;
    f[0] = v4_x(r), f[1] = v4_y(r), f[2] = v4_z(r), f[3] = v4_w(r);
    for (i = 0; i < 4; i++) {
        if (f[i] == 0.0f)
            mac |= 8 >> i;
        if (PlatVu0Bits(f[i]) & 0x80000000u)
            mac |= 0x80 >> i;
    }
    return mac;
}
/* the MAC flags' w bits (Zw | Sw: 0x11) of a result: w zero or negative */
V4_INL int v4_wbad(V4 r) {
    f32 w = v4_w(r);
    return w == 0.0f || (PlatVu0Bits(w) & 0x80000000u);
}
/* vclipw.xyz a, b.w's judgments (vu0r_ops.h vu_clipw): +x 1, -x 2, +y 4, -y 8, +z 0x10, -z 0x20 */
V4_INL u32 v4_clipj(V4 a, f32 w) {
    u32 f = 0;
    f32 x = v4_x(a), y = v4_y(a), z = v4_z(a);
    if (w < 0.0f)
        w = -w;
    if (x > w)
        f |= 1;
    if (x < -w)
        f |= 2;
    if (y > w)
        f |= 4;
    if (y < -w)
        f |= 8;
    if (z > w)
        f |= 0x10;
    if (z < -w)
        f |= 0x20;
    return f;
}
#endif
