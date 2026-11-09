/* Stage 9: the hand-written forms of the overridden game functions (host/ovr/overrides.tsv), as pure functions of
 * their inputs so host/ovr's dispatchers and tests/host/ovr_test.c run the same code.  Each NEON form computes every
 * result with the matching C's operations in its order, a multiply rounded then an add rounded (VMLA is not fused,
 * as -ffp-contract=off keeps the C's), so the bits are the C's but where an operand or a result is denormal: ARMv7's
 * NEON flushes those to a zero of the same sign, VFP keeps them (the same tolerance as libvu0.c's 0.0.33 forms).
 * Without NEON (the x86 host) each form is the matching C's scalar code. */
#ifndef KH1_OVR_FORMS_H
#define KH1_OVR_FORMS_H
#include "common.h"
#include "platform/vu.h"

f32 cosf(f32);
f32 sinf(f32);

/* KH1_OVR_BREAK=n (tests/host/ovr_test.c only): a deliberate fault in one form, which the test must catch:
 * 1 mtxmul's sum reassociated, 2 apply1's last two terms swapped, 3 p21's cosf / sinf memo trusting a slot without
 * its angle's bits, 4 aabb's triangles test their unused fourth lane, 5 clip8 counting the eighth corner's +z.  (A -0 in place of p21's 0 to start its sums
 * was tried: no result can differ, as each sum adds a +0 or a nonzero term after the first.) */
#ifndef KH1_OVR_BREAK
#define KH1_OVR_BREAK 0
#endif

#if defined(__ARM_NEON) && !defined(KH1_OVR_SCALAR)
#include <arm_neon.h>
#define OVR_NEON 1
#define OVR_INLINE static __inline__ __attribute__((always_inline))
#else
#define OVR_INLINE static __inline__
#endif

/* ---- func_00162c5c (host/port/asm_c.c, the game's asm): row i of d = a applied to row i of b, every load before
 * a store (d may be a or b).  Each lane ((a0 x + a1 y) + a2 z) + a3 w, as PlatVu0Apply. */
OVR_INLINE void ovr_mtxmul(f32 (*d)[4], f32 (*a)[4], f32 (*b)[4]) {
#ifdef OVR_NEON
    float32x4_t a0 = vld1q_f32(a[0]), a1 = vld1q_f32(a[1]), a2 = vld1q_f32(a[2]), a3 = vld1q_f32(a[3]);
    float32x4_t b0 = vld1q_f32(b[0]), b1 = vld1q_f32(b[1]), b2 = vld1q_f32(b[2]), b3 = vld1q_f32(b[3]);
#define OVR_ROW(bi)                                                                                    \
    vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(a0, vget_low_f32(bi), 0), a1,          \
                                                 vget_low_f32(bi), 1), a2, vget_high_f32(bi), 0), a3, \
                   vget_high_f32(bi), 1)
#if KH1_OVR_BREAK == 1
#undef OVR_ROW
#define OVR_ROW(bi)                                                                                    \
    vaddq_f32(vmlaq_lane_f32(vmulq_lane_f32(a0, vget_low_f32(bi), 0), a1, vget_low_f32(bi), 1),         \
              vmlaq_lane_f32(vmulq_lane_f32(a2, vget_high_f32(bi), 0), a3, vget_high_f32(bi), 1))
#endif
    float32x4_t r0 = OVR_ROW(b0), r1 = OVR_ROW(b1), r2 = OVR_ROW(b2), r3 = OVR_ROW(b3);
#undef OVR_ROW
    vst1q_f32(d[0], r0);
    vst1q_f32(d[1], r1);
    vst1q_f32(d[2], r2);
    vst1q_f32(d[3], r3);
#else
    f32 ma[4][4], r[4][4];
    s32 i, j;
    __builtin_memcpy(ma, a, sizeof(ma));
    for (i = 0; i < 4; i++) {
        f32 x = b[i][0], y = b[i][1], z = b[i][2], w = b[i][3];
        for (j = 0; j < 4; j++)
            r[i][j] = KH1_OVR_BREAK == 1 ? (ma[0][j] * x + ma[1][j] * y) + (ma[2][j] * z + ma[3][j] * w)
                                         : ma[0][j] * x + ma[1][j] * y + ma[2][j] * z + ma[3][j] * w;
    }
    __builtin_memcpy(d, r, sizeof(r));
#endif
}

/* ---- func_00162848 (src/hand/vu0.c): d = m applied to (v.xyz, 1); d may be v.  The C's last term m[3] * 1.0 is
 * m[3] exactly, so the NEON form adds the row. */
OVR_INLINE void ovr_apply1(f32 *d, f32 (*m)[4], const f32 *v) {
#ifdef OVR_NEON
    float32x4_t a = vmulq_n_f32(vld1q_f32(m[0]), v[0]);
    a = vmlaq_n_f32(a, vld1q_f32(m[1]), v[1]);
#if KH1_OVR_BREAK == 2
    vst1q_f32(d, vmlaq_n_f32(vaddq_f32(a, vld1q_f32(m[3])), vld1q_f32(m[2]), v[2]));
#else
    a = vmlaq_n_f32(a, vld1q_f32(m[2]), v[2]);
    vst1q_f32(d, vaddq_f32(a, vld1q_f32(m[3])));
#endif
#else
    f32 x = v[0], y = v[1], z = v[2], r[4];
    s32 j;
    for (j = 0; j < 4; j++)
        r[j] = KH1_OVR_BREAK == 2 ? m[0][j] * x + m[1][j] * y + m[3][j] * 1.0f + m[2][j] * z
                                  : m[0][j] * x + m[1][j] * y + m[2][j] * z + m[3][j] * 1.0f;
    for (j = 0; j < 4; j++)
        d[j] = r[j];
#endif
}

/* ---- func_00162cd0 (src/hand/vu0.c, VU0 microprogram P21): rows 0-2 of Rx(rot.x) Ry(rot.y) Rz(rot.z) as
 * host/port/vu0.c's PlatVu0RotRows builds them (each product a three-term sum from 0, over the whole 3x3 factors,
 * zeros and ones included, so even the zeros' signs are the C's), row 3 the translation t with w 1.
 *
 * cosf / sinf are remembered by the angle's bits (a direct-mapped table: the same argument, libm's same results):
 * a skeleton's bones keep most of their angles from one frame to the next.  The game thread is the only caller. */
typedef struct {
    u32 key, ok;
    f32 c, s;
} OvrCosSin;
extern OvrCosSin kh1_ovr_cs[4096];
OVR_INLINE void ovr_cossin(f32 a, f32 *c, f32 *s) {
    union { f32 f; u32 u; } k;
    u32 i;
    k.f = a;
    i = (k.u * 2654435761u) >> 20;
    if (kh1_ovr_cs[i].ok && (kh1_ovr_cs[i].key == k.u || KH1_OVR_BREAK == 3)) {
        *c = kh1_ovr_cs[i].c;
        *s = kh1_ovr_cs[i].s;
        return;
    }
    *c = cosf(a);
    *s = sinf(a);
    kh1_ovr_cs[i].key = k.u;
    kh1_ovr_cs[i].c = *c;
    kh1_ovr_cs[i].s = *s;
    kh1_ovr_cs[i].ok = 1;
}

OVR_INLINE void ovr_p21(const f32 *rot, const f32 *t, f32 (*m)[4]) {
    f32 cx, sx, cy, sy, cz, sz;
    ovr_cossin(rot[0], &cx, &sx);
    ovr_cossin(rot[1], &cy, &sy);
    ovr_cossin(rot[2], &cz, &sz);
    {
        /* Rx rows (1,0,0) (0,cx,sx) (0,-sx,cx); Ry (cy,0,-sy) (0,1,0) (sy,0,cy); Rz (cz,sz,0) (-sz,cz,0) (0,0,1) */
        f32 rx[3][3];
        rx[0][0] = 1; rx[0][1] = 0; rx[0][2] = 0;
        rx[1][0] = 0; rx[1][1] = cx; rx[1][2] = sx;
        rx[2][0] = 0; rx[2][1] = -sx; rx[2][2] = cx;
#ifdef OVR_NEON
        {
            const f32 ry0[4] = { cy, 0, -sy, 0 }, ry2[4] = { sy, 0, cy, 0 };
            const f32 rz0[4] = { cz, sz, 0, 0 }, rz1[4] = { -sz, cz, 0, 0 };
            float32x4_t RY0 = vld1q_f32(ry0), RY1 = { 0, 1, 0, 0 }, RY2 = vld1q_f32(ry2);
            float32x4_t RZ0 = vld1q_f32(rz0), RZ1 = vld1q_f32(rz1), RZ2 = { 0, 0, 1, 0 };
            float32x4_t z = vdupq_n_f32(0.0f);
            s32 i;
            for (i = 0; i < 3; i++) {
                float32x4_t ti = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(z, RY0, rx[i][0]), RY1, rx[i][1]), RY2, rx[i][2]);
                float32x4_t o = vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(z, RZ0, vget_low_f32(ti), 0), RZ1,
                                                              vget_low_f32(ti), 1), RZ2, vget_high_f32(ti), 0);
                /* lane 3: 0 + t * 0 ... is +0 for finite t; the C's out[i][3] = 0 */
                vst1q_f32(m[i], vsetq_lane_f32(0.0f, o, 3));
            }
        }
#else
        {
            f32 ry[3][3], rz[3][3], tt[3][3];
            s32 i, j, k;
            ry[0][0] = cy; ry[0][1] = 0; ry[0][2] = -sy;
            ry[1][0] = 0; ry[1][1] = 1; ry[1][2] = 0;
            ry[2][0] = sy; ry[2][1] = 0; ry[2][2] = cy;
            rz[0][0] = cz; rz[0][1] = sz; rz[0][2] = 0;
            rz[1][0] = -sz; rz[1][1] = cz; rz[1][2] = 0;
            rz[2][0] = 0; rz[2][1] = 0; rz[2][2] = 1;
            for (i = 0; i < 3; i++)
                for (j = 0; j < 3; j++) {
                    tt[i][j] = 0.0f;
                    for (k = 0; k < 3; k++)
                        tt[i][j] += rx[i][k] * ry[k][j];
                }
            for (i = 0; i < 3; i++) {
                for (j = 0; j < 3; j++) {
                    m[i][j] = 0.0f;
                    for (k = 0; k < 3; k++)
                        m[i][j] += tt[i][k] * rz[k][j];
                }
                m[i][3] = 0.0f;
            }
        }
#endif
    }
    __builtin_memcpy(m[3], t, 16);
    m[3][3] = 1.0f;
}

#ifdef OVR_NEON
/* both lanes: the AND of t's four */
OVR_INLINE uint32x2_t ovr_and4(uint32x4_t t) {
    uint32x2_t x = vand_u32(vget_low_u32(t), vget_high_u32(t));
    return vand_u32(x, vrev64_u32(x));
}
#endif

/* ---- func_00115940 (src/coll/mapcoll.c): a collision triangle (or quad) against the query box D_002C1260.  The C
 * tests, per axis, the sign flags of (box max - the vertices' coordinates) and of (the coordinates - box min) and
 * drops the triangle when every vertex's flag is set; the six tests have no side effects, so the NEON form takes
 * all of them at once.  quad: 4 vertices (the C's default case), else 3 (v[3] -1 / -2).  Answers 1 to keep. */
OVR_INLINE s32 ovr_aabb_keep(const f32 *p0, const f32 *p1, const f32 *p2, const f32 *p3, s32 quad,
                             const f32 (*mn)[4], const f32 (*mx)[4]) {
#ifdef OVR_NEON
    float32x4_t vx, vy, vz;
    uint32x4_t lanes = quad || KH1_OVR_BREAK == 4 ? vdupq_n_u32(0) : (uint32x4_t){ 0, 0, 0, 0x80000000u }; /* lane 3 counts as set */
    uint32x4_t sx0, sx1, sy0, sy1, sz0, sz1;
    uint32x2_t h;
    vx = (float32x4_t){ p0[0], p1[0], p2[0], quad ? p3[0] : 0.0f };
    vy = (float32x4_t){ p0[1], p1[1], p2[1], quad ? p3[1] : 0.0f };
    vz = (float32x4_t){ p0[2], p1[2], p2[2], quad ? p3[2] : 0.0f };
    sx0 = vreinterpretq_u32_f32(vsubq_f32(vld1q_f32(mx[0]), vx));
    sx1 = vreinterpretq_u32_f32(vsubq_f32(vx, vld1q_f32(mn[0])));
    sy0 = vreinterpretq_u32_f32(vsubq_f32(vld1q_f32(mx[1]), vy));
    sy1 = vreinterpretq_u32_f32(vsubq_f32(vy, vld1q_f32(mn[1])));
    sz0 = vreinterpretq_u32_f32(vsubq_f32(vld1q_f32(mx[2]), vz));
    sz1 = vreinterpretq_u32_f32(vsubq_f32(vz, vld1q_f32(mn[2])));
    /* a test rejects when its four lanes' signs are all set: AND across the lanes, per test, then any test */
    h = vorr_u32(vorr_u32(ovr_and4(vorrq_u32(sx0, lanes)), ovr_and4(vorrq_u32(sx1, lanes))),
                 vorr_u32(ovr_and4(vorrq_u32(sy0, lanes)), ovr_and4(vorrq_u32(sy1, lanes))));
    h = vorr_u32(h, vorr_u32(ovr_and4(vorrq_u32(sz0, lanes)), ovr_and4(vorrq_u32(sz1, lanes))));
    return !(vget_lane_u32(h, 0) >> 31);
#else
    const f32 *p[4];
    s32 k, i, n = quad || KH1_OVR_BREAK == 4 ? 4 : 3;
    static const f32 zero3[3] = { 0, 0, 0 }; /* a triangle's unused fourth lane, as the NEON form's */
    p[0] = p0; p[1] = p1; p[2] = p2; p[3] = quad ? p3 : zero3;
    for (k = 0; k < 3; k++) {
        s32 a = 1, b = 1;
        for (i = 0; i < n; i++) {
            union { f32 f; u32 u; } d0, d1;
            d0.f = mx[k][i] - p[i][k];
            d1.f = p[i][k] - mn[k][i];
            if (!(d0.u >> 31)) a = 0;
            if (!(d1.u >> 31)) b = 0;
        }
        if (a || b) return 0;
    }
    return 1;
#endif
}

/* ---- func_00107ab8 (src/hand/vu0.c) and func_0024edf0 (host/port/asm_c.c): eight points p[0..7] (a box's
 * corners) through m, as PlatVu0Apply ((m[0] x + m[1] y) + m[2] z) + m[3] w, and each one's vclipw.xyz flags against
 * its |w| (PlatVu0ClipW: +x > |w| 1, x < -|w| 2, y 4 / 8, z 0x10 / 0x20).  Answers the AND of the eight's flags (63
 * to start) and, in *z, the OR of the first seven's 0x10 (func_00107ab8 does not count the eighth corner's +z).
 * The NEON form takes four points a pass: their products in four registers, transposed to x, y, z and w of the four,
 * then the six compares lane-wise, with no VFP compare and its vmrs a test (48 a call in the C).  |w| as vabs: where
 * the C keeps a -0 (or NaN) w, the compares come out the same.  KH1_OVR_BREAK 5 counts the eighth corner's +z. */
OVR_INLINE u32 ovr_clip8(f32 (*m)[4], f32 (*p)[4], u32 *z) {
#ifdef OVR_NEON
    float32x4_t m0 = vld1q_f32(m[0]), m1 = vld1q_f32(m[1]), m2 = vld1q_f32(m[2]), m3 = vld1q_f32(m[3]);
    uint32x4_t all = vdupq_n_u32(63), zz = vdupq_n_u32(0);
    static const u32 zmask[2][4] = { { 0x10, 0x10, 0x10, 0x10 }, { 0x10, 0x10, 0x10, KH1_OVR_BREAK == 5 ? 0x10 : 0 } };
    s32 k;
    uint32x2_t h;
    for (k = 0; k < 2; k++) {
        float32x4_t r[4], x, y, zv, w, aw, nw;
        float32x4x2_t t01, t23;
        uint32x4_t f;
        s32 j;
        for (j = 0; j < 4; j++) {
            float32x4_t v = vld1q_f32(p[k * 4 + j]);
            r[j] = vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(m0, vget_low_f32(v), 0), m1, vget_low_f32(v), 1),
                                                 m2, vget_high_f32(v), 0),
                                  m3, vget_high_f32(v), 1);
        }
        t01 = vtrnq_f32(r[0], r[1]); /* (x0 x1 z0 z1) (y0 y1 w0 w1) */
        t23 = vtrnq_f32(r[2], r[3]);
        x = vcombine_f32(vget_low_f32(t01.val[0]), vget_low_f32(t23.val[0]));
        y = vcombine_f32(vget_low_f32(t01.val[1]), vget_low_f32(t23.val[1]));
        zv = vcombine_f32(vget_high_f32(t01.val[0]), vget_high_f32(t23.val[0]));
        w = vcombine_f32(vget_high_f32(t01.val[1]), vget_high_f32(t23.val[1]));
        aw = vabsq_f32(w);
        nw = vnegq_f32(aw);
        f = vorrq_u32(vandq_u32(vcgtq_f32(x, aw), vdupq_n_u32(1)), vandq_u32(vcltq_f32(x, nw), vdupq_n_u32(2)));
        f = vorrq_u32(f, vorrq_u32(vandq_u32(vcgtq_f32(y, aw), vdupq_n_u32(4)), vandq_u32(vcltq_f32(y, nw), vdupq_n_u32(8))));
        f = vorrq_u32(f, vorrq_u32(vandq_u32(vcgtq_f32(zv, aw), vdupq_n_u32(0x10)),
                                   vandq_u32(vcltq_f32(zv, nw), vdupq_n_u32(0x20))));
        all = vandq_u32(all, f);
        zz = vorrq_u32(zz, vandq_u32(f, vld1q_u32(zmask[k])));
    }
    h = vorr_u32(vget_low_u32(zz), vget_high_u32(zz));
    *z = vget_lane_u32(vorr_u32(h, vrev64_u32(h)), 0);
    return vget_lane_u32(ovr_and4(all), 0);
#else
    u32 all = 63, zs = 0, f;
    s32 i;
    for (i = 0; i < 8; i++) {
        f32 v[4];
        PlatVu0Apply(v, m, p[i]);
        f = PlatVu0ClipW(v);
        all &= f;
        if (i < 7 || KH1_OVR_BREAK == 5)
            zs |= f & 0x10;
    }
    *z = zs;
    return all;
#endif
}

#endif
