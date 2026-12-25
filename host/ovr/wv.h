/* #307: four floats and a matrix's rows, on NEON or as plain C, for host/ovr/wmpose.c and wmobj.c.  A row product is
 * ((m0 x + m1 y) + m2 z) + m3 w, a multiply rounded then an add rounded, as forms.h's ovr_mtxmul and libvu0.c's
 * vu0_apply: the same bits as theirs. */
#ifndef KH1_OVR_WV_H
#define KH1_OVR_WV_H
#include "forms.h"

#ifdef OVR_NEON
typedef float32x4_t WV;
OVR_INLINE WV wv_ld(const f32 *p) { return vld1q_f32(p); }
OVR_INLINE void wv_st(f32 *p, WV v) { vst1q_f32(p, v); }
OVR_INLINE WV wv_add(WV a, WV b) { return vaddq_f32(a, b); }
OVR_INLINE WV wv_w0(WV a) { return vsetq_lane_f32(0.0f, a, 3); }
OVR_INLINE WV wv_w1(WV a) { return vsetq_lane_f32(1.0f, a, 3); }
#define WV_LO(b) vget_low_f32(b)
#define WV_HI(b) vget_high_f32(b)
OVR_INLINE WV wv_row3(WV m0, WV m1, WV m2, WV b) {
    return vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(m0, WV_LO(b), 0), m1, WV_LO(b), 1), m2, WV_HI(b), 0);
}
OVR_INLINE WV wv_row(WV m0, WV m1, WV m2, WV m3, WV b) {
    return vmlaq_lane_f32(wv_row3(m0, m1, m2, b), m3, WV_HI(b), 1);
}
OVR_INLINE WV wv_scale(WV a, f32 t) { return vmulq_n_f32(a, t); }
#else
typedef struct { f32 v[4]; } WV;
OVR_INLINE WV wv_ld(const f32 *p) { WV r; __builtin_memcpy(r.v, p, 16); return r; }
OVR_INLINE void wv_st(f32 *p, WV v) { __builtin_memcpy(p, v.v, 16); }
OVR_INLINE WV wv_add(WV a, WV b) { s32 j; for (j = 0; j < 4; j++) a.v[j] += b.v[j]; return a; }
OVR_INLINE WV wv_w0(WV a) { a.v[3] = 0.0f; return a; }
OVR_INLINE WV wv_w1(WV a) { a.v[3] = 1.0f; return a; }
OVR_INLINE WV wv_row3(WV m0, WV m1, WV m2, WV b) {
    WV r; s32 j;
    for (j = 0; j < 4; j++) r.v[j] = m0.v[j] * b.v[0] + m1.v[j] * b.v[1] + m2.v[j] * b.v[2];
    return r;
}
OVR_INLINE WV wv_row(WV m0, WV m1, WV m2, WV m3, WV b) {
    WV r = wv_row3(m0, m1, m2, b); s32 j;
    for (j = 0; j < 4; j++) r.v[j] += m3.v[j] * b.v[3];
    return r;
}
OVR_INLINE WV wv_scale(WV a, f32 t) { s32 j; for (j = 0; j < 4; j++) a.v[j] *= t; return a; }
#endif

typedef struct { WV r[4]; } WM;
OVR_INLINE WM wm_ld(f32 (*m)[4]) {
    WM r;
    r.r[0] = wv_ld(m[0]);
    r.r[1] = wv_ld(m[1]);
    r.r[2] = wv_ld(m[2]);
    r.r[3] = wv_ld(m[3]);
    return r;
}
OVR_INLINE void wm_st(f32 (*m)[4], WM a) {
    wv_st(m[0], a.r[0]);
    wv_st(m[1], a.r[1]);
    wv_st(m[2], a.r[2]);
    wv_st(m[3], a.r[3]);
}
/* row b through m, and every row of b through m (sceVu0MulMatrix(d, m, b)) */
OVR_INLINE WV wm_row(WM m, WV b) { return wv_row(m.r[0], m.r[1], m.r[2], m.r[3], b); }
OVR_INLINE WM wm_mul(WM m, WM b) {
    WM d;
    d.r[0] = wm_row(m, b.r[0]);
    d.r[1] = wm_row(m, b.r[1]);
    d.r[2] = wm_row(m, b.r[2]);
    d.r[3] = wm_row(m, b.r[3]);
    return d;
}
#endif
