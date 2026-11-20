/* libvu0 in C for every port platform (docs/vita-port-plan.md section 1, vu.h):
 * the sceVu0 routines the game calls through include/platform/vu.h, with the
 * signatures of include/sce/libvu0.h.  Each follows the PS2 library the game
 * links (src/sdk/libvu0/vu0.s and the C parts in src/sdk/), field for field:
 * which lanes it writes, which it copies and which it zeroes.  The VU's own
 * float rules (no denormals, NaN or infinity) are not modelled.  Not part of
 * the PS2 build (it lives outside src/). */
#include <float.h>
#include "common.h"
#include "platform/vu.h"
#include "sce/libvu0.h"

f32 cosf(f32);
f32 sinf(f32);

typedef f32 Mtx[4][4];

/* 0.0.33: the rotations' cosf / sinf remembered by the angle's bits (the same argument, the same results: libm's own), a
 * direct-mapped table of 4096; the Dive's stained glass takes three angles a shard, 2,500 shards a frame, most of them
 * the same as the frame before until the shard falls.  The game thread is the only caller (the port's other threads do
 * not use libvu0).  KH1_VU0_NOMEMO calls libm every time.
 *
 * #235 (docs/di-room3-cutscene.md stage 6): the memo is a cache, not state: a slot answers only for its angle's own
 * bits, with what cosf / sinf gave for them, so whether a call filled it changes no later result.  It is not locked:
 * its only callers are the game's code (sceVu0RotMatrix*, from the game thread and its tasks, which share that thread),
 * never the DMA walker, the GS worker, the GPU or recording threads, the read, sound or log threads.  The host checks
 * that: the first caller's thread owns the table and calls from any other are counted (kh1_vu0_cs_foreign, printed at
 * the end by host/ovr/ovr.c; 0 is the only right answer). */
#ifndef KH1_VU0_NOMEMO
static struct {
    u32 key, ok;
    f32 c, s;
} vu0_cs[4096];
#endif
#if !defined(KH1_VITA) && !defined(KH1_PS2)
#include <pthread.h>
u32 kh1_vu0_cs_calls, kh1_vu0_cs_foreign;
static pthread_t vu0_cs_owner;
static void vu0_cs_thread(void) {
    pthread_t t = pthread_self();
    if (kh1_vu0_cs_calls++ == 0) vu0_cs_owner = t;
    else if (!pthread_equal(t, vu0_cs_owner)) kh1_vu0_cs_foreign++;
}
#else
#define vu0_cs_thread() ((void)0)
#endif
static void vu0_cossin(f32 a, f32 *c, f32 *s) {
    vu0_cs_thread();
#ifndef KH1_VU0_NOMEMO
    union { f32 f; u32 u; } k;
    u32 i;
    k.f = a;
    i = (k.u * 2654435761u) >> 20;
    if (vu0_cs[i].ok && vu0_cs[i].key == k.u) {
        *c = vu0_cs[i].c;
        *s = vu0_cs[i].s;
        return;
    }
    *c = cosf(a);
    *s = sinf(a);
    vu0_cs[i].key = k.u;
    vu0_cs[i].c = *c;
    vu0_cs[i].s = *s;
    vu0_cs[i].ok = 1;
#else
    *c = cosf(a);
    *s = sinf(a);
#endif
}

/* 0.0.33 (docs/native-plan.md stage 9): the matrix products four lanes at once on NEON.  Each lane is still
 * ((m[0] x + m[1] y) + m[2] z) + m[3] w, a multiply rounded then an add rounded (NEON's VMLA is not fused, as
 * -ffp-contract=off keeps the scalar form's), so the same bits but for denormals (NEON flushes them).  The 0.0.32
 * Vita log: the Dive's stained glass (xs_dh_break, 2,500 shards a frame, each a rotation, four matrix products and
 * four points through a matrix) at ~1.65 s of the game's own code a 2 s window.  KH1_VU0_SCALAR builds the scalar
 * form */
#if defined(__ARM_NEON) && !defined(KH1_VU0_SCALAR)
#include <arm_neon.h>
#define VU0_NEON 1
static __inline__ __attribute__((always_inline)) float32x4_t vu0_apply(float32x4_t m0, float32x4_t m1, float32x4_t m2,
                                                                       float32x4_t m3, const f32 *v) {
    float32x4_t a = vmulq_n_f32(m0, v[0]);
    a = vmlaq_n_f32(a, m1, v[1]);
    a = vmlaq_n_f32(a, m2, v[2]);
    return vmlaq_n_f32(a, m3, v[3]);
}
/* d's rows = each row of b through the matrix (r0 .. r3); d may be b */
static __inline__ __attribute__((always_inline)) void vu0_rows(float (*d)[4], float32x4_t r0, float32x4_t r1,
                                                               float32x4_t r2, float32x4_t r3, float (*b)[4]) {
    float32x4_t o0 = vu0_apply(r0, r1, r2, r3, b[0]), o1 = vu0_apply(r0, r1, r2, r3, b[1]),
                o2 = vu0_apply(r0, r1, r2, r3, b[2]), o3 = vu0_apply(r0, r1, r2, r3, b[3]);
    vst1q_f32(d[0], o0);
    vst1q_f32(d[1], o1);
    vst1q_f32(d[2], o2);
    vst1q_f32(d[3], o3);
}
#endif

/* v0 = m0[0] v1.x + m0[1] v1.y + m0[2] v1.z + m0[3] v1.w */
void sceVu0ApplyMatrix(float *v0, float (*m0)[4], float *v1) {
#ifdef VU0_NEON
    vst1q_f32(v0, vu0_apply(vld1q_f32(m0[0]), vld1q_f32(m0[1]), vld1q_f32(m0[2]), vld1q_f32(m0[3]), v1));
#else
    PlatVu0Apply(v0, m0, v1);
#endif
}

/* row i of m0 = row i of m2 by m1 (m0 may be m1 or m2) */
void sceVu0MulMatrix(float (*m0)[4], float (*m1)[4], float (*m2)[4]) {
#ifdef VU0_NEON
    vu0_rows(m0, vld1q_f32(m1[0]), vld1q_f32(m1[1]), vld1q_f32(m1[2]), vld1q_f32(m1[3]), m2);
#else
    Mtx a, r;
    int i;
    __builtin_memcpy(a, m1, sizeof(a));
    for (i = 0; i < 4; i++)
        PlatVu0Apply(r[i], a, m2[i]);
    __builtin_memcpy(m0, r, sizeof(r));
#endif
}

void sceVu0OuterProduct(float *v0, float *v1, float *v2) {
    PlatVu0Cross3(v0, v1, v2);
}

float sceVu0InnerProduct(float *v0, float *v1) {
    return PlatVu0Dot3(v0, v1);
}

/* xyz / |xyz|, w 0 */
void sceVu0Normalize(float *v0, float *v1) {
    PlatVu0Normalize3(v0, v1);
}

void sceVu0TransposeMatrix(float (*m0)[4], float (*m1)[4]) {
    Mtx r;
    int i, j;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            r[i][j] = m1[j][i];
    __builtin_memcpy(m0, r, sizeof(r));
}

/* the inverse of a rigid transform: rows 0-2 the transposed 3x3 (w 0), row 3
 * minus the translation by it, w kept */
void sceVu0InversMatrix(float (*m0)[4], float (*m1)[4]) {
    Mtx r;
    f32 t[4];
    int i, j;
    __builtin_memcpy(t, m1[3], 16);
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++)
            r[i][j] = m1[j][i];
        r[i][3] = 0.0f;
    }
    for (j = 0; j < 3; j++)
        r[3][j] = -(r[0][j] * t[0] + r[1][j] * t[1] + r[2][j] * t[2]);
    r[3][3] = t[3];
    __builtin_memcpy(m0, r, sizeof(r));
}

/* The VU's `vdiv Q, vf0w, q`: 1 / 0 is +-max (the sign of q's zero), not infinity, so a zero vector
 * divided by zero stays zero (0 x max = 0) where the host's 0 x inf was NaN (session 142: a loaded
 * save's first motion frame divides the party's zero matrix rows by their zero lengths, func_001655e0,
 * and the NaN reached their positions; cf. PlatVu0Normalize3) */
static float vu_rcp(float q) {
    if (q == 0.0f) return __builtin_signbit(q) ? -FLT_MAX : FLT_MAX;
    return 1.0f / q;
}

void sceVu0DivVector(float *v0, float *v1, float q) {
    PlatVu0Scale4(v0, v1, vu_rcp(q));
}

void sceVu0DivVectorXYZ(float *v0, float *v1, float q) {
    PlatVu0Scale3W(v0, v1, vu_rcp(q));
}

/* v1 t + v2 (1 - t) */
void sceVu0InterVector(float *v0, float *v1, float *v2, float t) {
    f32 u = 1.0f - t;
    int i;
    for (i = 0; i < 4; i++)
        v0[i] = v1[i] * t + v2[i] * u;
}

void sceVu0InterVectorXYZ(float *v0, float *v1, float *v2, float t) {
    f32 u = 1.0f - t, w = v1[3];
    int i;
    for (i = 0; i < 3; i++)
        v0[i] = v1[i] * t + v2[i] * u;
    v0[3] = w;
}

void sceVu0AddVector(float *v0, float *v1, float *v2) {
    PlatVu0Add4(v0, v1, v2);
}

void sceVu0SubVector(float *v0, float *v1, float *v2) {
    PlatVu0Sub4(v0, v1, v2);
}

void sceVu0MulVector(float *v0, float *v1, float *v2) {
    int i;
    for (i = 0; i < 4; i++)
        v0[i] = v1[i] * v2[i];
}

void sceVu0ScaleVector(float *v0, float *v1, float t) {
    PlatVu0Scale4(v0, v1, t);
}

void sceVu0ScaleVectorXYZ(float *v0, float *v1, float s) {
    PlatVu0Scale3W(v0, v1, s);
}

/* m1 with tv added to its translation */
void sceVu0TransMatrix(float (*m0)[4], float (*m1)[4], float *tv) {
    f32 t[4];
    int i;
    for (i = 0; i < 3; i++)
        t[i] = m1[3][i] + tv[i];
    t[3] = m1[3][3];
    if (m0 != m1)
        __builtin_memcpy(m0, m1, 48);
    __builtin_memcpy(m0[3], t, 16);
}

void sceVu0CopyVector(float *v0, float *v1) {
    __builtin_memcpy(v0, v1, 16);
}

void sceVu0CopyVectorXYZ(float *v0, float *v1) {
    v0[0] = v1[0];
    v0[1] = v1[1];
    v0[2] = v1[2];
}

void sceVu0CopyMatrix(float (*m0)[4], float (*m1)[4]) {
    __builtin_memcpy(m0, m1, 64);
}

void sceVu0FTOI4Vector(int *v0, float *v1) {
    int i;
    for (i = 0; i < 4; i++)
        v0[i] = PlatVu0Ftoi4(v1[i]);
}

void sceVu0FTOI0Vector(int *v0, float *v1) {
    int i;
    for (i = 0; i < 4; i++)
        v0[i] = PlatVu0Ftoi0(v1[i]);
}

void sceVu0ITOF4Vector(float *v0, int *v1) {
    int i;
    for (i = 0; i < 4; i++)
        v0[i] = (f32)v1[i] / 16.0f;
}

void sceVu0ITOF0Vector(float *v0, int *v1) {
    int i;
    for (i = 0; i < 4; i++)
        v0[i] = (f32)v1[i];
}

void sceVu0UnitMatrix(float (*m0)[4]) {
    __builtin_memset(m0, 0, 64);
    m0[0][0] = m0[1][1] = m0[2][2] = m0[3][3] = 1.0f;
}

/* m0 = each row of m1 by the rotation r (the library takes sin / cos by a
 * series, _sceVu0ecossin; libm's are close to it) */
static void rot_rows(float (*m0)[4], float (*m1)[4], Mtx r) {
    sceVu0MulMatrix(m0, r, m1);
}

#ifdef VU0_NEON
/* the rotation's rows as vectors (the unit matrix's zeros and ones where the scalar form leaves them) */
static __inline__ __attribute__((always_inline)) float32x4_t vu0_row(f32 a, f32 b, f32 c, f32 d) {
    const f32 t[4] = { a, b, c, d };
    return vld1q_f32(t);
}
#endif
/* rows (c, s, 0, 0) (-s, c, 0, 0) (0, 0, 1, 0) (0, 0, 0, 1) */
void sceVu0RotMatrixZ(float (*m0)[4], float (*m1)[4], float rz) {
    Mtx r;
    f32 c, s;
    vu0_cossin(rz, &c, &s);
#ifdef VU0_NEON
    { /* row i of m0 = row i of m1 by r */
        vu0_rows(m0, vu0_row(c, s, 0.0f, 0.0f), vu0_row(-s, c, 0.0f, 0.0f), vu0_row(0.0f, 0.0f, 1.0f, 0.0f),
                 vu0_row(0.0f, 0.0f, 0.0f, 1.0f), m1);
        return;
    }
#endif
    sceVu0UnitMatrix(r);
    r[0][0] = c;
    r[0][1] = s;
    r[1][0] = -s;
    r[1][1] = c;
    rot_rows(m0, m1, r);
}

/* rows (1, 0, 0, 0) (0, c, s, 0) (0, -s, c, 0) (0, 0, 0, 1) */
void sceVu0RotMatrixX(float (*m0)[4], float (*m1)[4], float rx) {
    Mtx r;
    f32 c, s;
    vu0_cossin(rx, &c, &s);
#ifdef VU0_NEON
    {
        vu0_rows(m0, vu0_row(1.0f, 0.0f, 0.0f, 0.0f), vu0_row(0.0f, c, s, 0.0f), vu0_row(0.0f, -s, c, 0.0f),
                 vu0_row(0.0f, 0.0f, 0.0f, 1.0f), m1);
        return;
    }
#endif
    sceVu0UnitMatrix(r);
    r[1][1] = c;
    r[1][2] = s;
    r[2][1] = -s;
    r[2][2] = c;
    rot_rows(m0, m1, r);
}

/* rows (c, 0, -s, 0) (0, 1, 0, 0) (s, 0, c, 0) (0, 0, 0, 1) */
void sceVu0RotMatrixY(float (*m0)[4], float (*m1)[4], float ry) {
    Mtx r;
    f32 c, s;
    vu0_cossin(ry, &c, &s);
#ifdef VU0_NEON
    {
        vu0_rows(m0, vu0_row(c, 0.0f, -s, 0.0f), vu0_row(0.0f, 1.0f, 0.0f, 0.0f), vu0_row(s, 0.0f, c, 0.0f),
                 vu0_row(0.0f, 0.0f, 0.0f, 1.0f), m1);
        return;
    }
#endif
    sceVu0UnitMatrix(r);
    r[0][0] = c;
    r[0][2] = -s;
    r[2][0] = s;
    r[2][2] = c;
    rot_rows(m0, m1, r);
}

/* Z, then Y, then X */
void sceVu0RotMatrix(float (*m0)[4], float (*m1)[4], float *rot) {
    sceVu0RotMatrixZ(m0, m1, rot[2]);
    sceVu0RotMatrixY(m0, m0, rot[1]);
    sceVu0RotMatrixX(m0, m0, rot[0]);
}

void sceVu0ClampVector(float *v0, float *v1, float min, float max) {
    int i;
    for (i = 0; i < 4; i++) {
        f32 x = v1[i] > min ? v1[i] : min;
        v0[i] = x < max ? x : max;
    }
}

/* the camera's frame (x = yd x zd, z = zd, y = z x x, all normalized, at p),
 * inverted */
void sceVu0CameraMatrix(float (*m)[4], float *p, float *zd, float *yd) {
    Mtx c;
    f32 t[4];
    sceVu0UnitMatrix(c);
    sceVu0OuterProduct(t, yd, zd);
    sceVu0Normalize(c[0], t);
    sceVu0Normalize(c[2], zd);
    sceVu0OuterProduct(c[1], c[2], c[0]);
    sceVu0TransMatrix(c, c, p);
    sceVu0InversMatrix(m, c);
}

/* the three light directions negated and normalized, transposed */
void sceVu0NormalLightMatrix(float (*m)[4], float *l0, float *l1, float *l2) {
    f32 v[4];
    sceVu0ScaleVector(v, l0, -1.0f);
    sceVu0Normalize(m[0], v);
    sceVu0ScaleVector(v, l1, -1.0f);
    sceVu0Normalize(m[1], v);
    sceVu0ScaleVector(v, l2, -1.0f);
    sceVu0Normalize(m[2], v);
    m[3][0] = m[3][1] = m[3][2] = 0.0f;
    m[3][3] = 1.0f;
    sceVu0TransposeMatrix(m, m);
}

void sceVu0LightColorMatrix(float (*m)[4], float *c0, float *c1, float *c2, float *a) {
    sceVu0CopyVector(m[0], c0);
    sceVu0CopyVector(m[1], c1);
    sceVu0CopyVector(m[2], c2);
    sceVu0CopyVector(m[3], a);
}

void sceVu0ViewScreenMatrix(float (*m)[4], float scrz, float ax, float ay, float cx, float cy,
                            float zmin, float zmax, float nearz, float farz) {
    Mtx mt;
    f32 az, cz;
    cz = (-zmax * nearz + zmin * farz) / (-nearz + farz);
    az = farz * nearz * (-zmin + zmax) / (-nearz + farz);
    sceVu0UnitMatrix(m);
    m[0][0] = scrz;
    m[1][1] = scrz;
    m[2][2] = 0.0f;
    m[3][2] = 1.0f;
    m[2][3] = 1.0f;
    m[3][3] = 0.0f;
    sceVu0UnitMatrix(mt);
    mt[0][0] = ax;
    mt[1][1] = ay;
    mt[2][2] = az;
    mt[3][0] = cx;
    mt[3][1] = cy;
    mt[3][2] = cz;
    sceVu0MulMatrix(m, mt, m);
}

/* as src/sdk/gcc991111_01/text_00260000_s7_w6.c: a parallel light (mode 1)
 * or a point light onto the plane n */
void sceVu0DropShadowMatrix(float (*m)[4], float *n, float lx, float ly, float lz, int mode) {
    f32 nx = n[0], ny = n[1], nz = n[2], d, s;
    if (mode) {
        d = 1.0f - (lx * nx + ly * ny + lz * nz);
        m[0][0] = lx * nx + d;
        m[1][0] = ly * nx;
        m[2][0] = lz * nx;
        m[3][0] = -nx;
        m[0][1] = lx * ny;
        m[1][1] = ly * ny + d;
        m[2][1] = lz * ny;
        m[3][1] = -ny;
        m[0][2] = lx * nz;
        m[1][2] = ly * nz;
        m[2][2] = lz * nz + d;
        m[3][2] = -nz;
        m[0][3] = lx;
        m[1][3] = ly;
        m[2][3] = lz;
        m[3][3] = d - 1.0f;
    } else {
        d = lx * nx + ly * ny + lz * nz;
        s = -1.0f / d;
        m[0][0] = s * (lx * nx - d);
        m[1][0] = s * (ly * nx);
        m[2][0] = s * (lz * nx);
        m[3][0] = s * -nx;
        m[0][1] = s * (lx * ny);
        m[1][1] = s * (ly * ny - d);
        m[2][1] = s * (lz * ny);
        m[3][1] = s * -ny;
        m[0][2] = s * (lx * nz);
        m[1][2] = s * (ly * nz);
        m[2][2] = s * (lz * nz - d);
        m[3][2] = s * -nz;
        m[0][3] = 0.0f;
        m[1][3] = 0.0f;
        m[2][3] = 0.0f;
        m[3][3] = s * -d;
    }
}

/* v1 by m0, xyz divided by w, ftoi4 (z and w ftoi0 when mode is set) */
void sceVu0RotTransPers(int *v0, float (*m0)[4], float *v1, int mode) {
    f32 v[4], q;
    PlatVu0Apply(v, m0, v1);
    q = 1.0f / v[3];
    v[0] *= q;
    v[1] *= q;
    v[2] *= q;
    v0[0] = PlatVu0Ftoi4(v[0]);
    v0[1] = PlatVu0Ftoi4(v[1]);
    v0[2] = mode ? PlatVu0Ftoi0(v[2]) : PlatVu0Ftoi4(v[2]);
    v0[3] = mode ? PlatVu0Ftoi0(v[3]) : PlatVu0Ftoi4(v[3]);
}

/* n vertices (the loop runs once for n 0, as the library's does not check) */
void sceVu0RotTransPersN(int *v0, float (*m0)[4], float *v1, int n, int mode) {
    do {
        sceVu0RotTransPers(v0, m0, v1, mode);
        v0 += 4;
        v1 += 4;
    } while (--n != 0);
}

/* the sticky zero / sign flags (0x40 / 0x80) of x, y, w and 4096 - x,
 * 4096 - y: 0 when the point is inside the 4096 x 4096 screen with w > 0 */
static int clip_screen(const f32 *v) {
    f32 t[5];
    int f = 0, i;
    t[0] = v[0];
    t[1] = v[1];
    t[2] = v[3];
    t[3] = 4096.0f - v[0];
    t[4] = 4096.0f - v[1];
    for (i = 0; i < 5; i++) {
        if (t[i] == 0.0f)
            f |= 0x40;
        if (PlatVu0Bits(t[i]) & 0x80000000)
            f |= 0x80;
    }
    return f;
}

int sceVu0ClipScreen(float *v0) {
    return clip_screen(v0);
}

int sceVu0ClipScreen3(float *v0, float *v1, float *v2) {
    return clip_screen(v0) | clip_screen(v1) | clip_screen(v2);
}

/* 0 as soon as one of the n vertices vm (by ms) is strictly inside the box
 * minv * w .. maxv * w in x and y with minv.w < w < maxv.w, else 1 */
int sceVu0ClipAll(float *minv, float *maxv, float (*ms)[4], float *vm, int n) {
    f32 v[4], t[6];
    int i, f;
    do {
        PlatVu0Apply(v, ms, vm);
        t[0] = v[0] - minv[0] * v[3];
        t[1] = v[1] - minv[1] * v[3];
        t[2] = v[3] - minv[3];
        t[3] = maxv[0] * v[3] - v[0];
        t[4] = maxv[1] * v[3] - v[1];
        t[5] = maxv[3] - v[3];
        f = 0;
        for (i = 0; i < 6; i++)
            if (t[i] == 0.0f || (PlatVu0Bits(t[i]) & 0x80000000))
                f = 1;
        if (!f)
            return 0;
        vm += 4;
    } while (--n != 0);
    return 1;
}

/* the VU0 reset: nothing to do off the EE */
void sceVpu0Reset(void) {}
