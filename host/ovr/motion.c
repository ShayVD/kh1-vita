/* #225 (docs/di-room3-cutscene.md stage 5): the override of func_001655e0 (host/ovr/overrides.tsv, bit 11, "motion"),
 * the motion's pose builder: each frame it evaluates the motion's key curves into the bones' poses and the joints, builds
 * each joint's matrix and its product with its parent's (D_00573F10), then runs the skeleton's pass (func_001636d0).
 * It is the game's code (src/model/motion.nostrict.c) with its key curves (func_00164768, a call per curve, ~100 a
 * pass here) evaluated by a copy of the game's function inlined into the two loops.  The search stays the game's binary
 * search: the issue's "start from the last key" applies to a linear search, and a binary search's span cannot be taken
 * from the last call's unless the curve's keys are in time order, which nothing cheap proves (a remembered "in order"
 * goes stale when a motion is loaded where another was: a fuzz of that left 246 of 6.3 million values different).
 *
 * The joints' matrices (func_001626f0 and its product, func_00162c5c) are built in one piece by #235's form below
 * (neon= bit 12, "mofuse"); without it they are the game's calls (docs/di-room3-cutscene.md stages 5 and 6).
 *
 * neon= without bit 11 (0x7ff) runs the game's code (kh1c_func_001655e0); so does a call without a motion.
 *
 * Check mode (host KH1_HOST_MOTIONCHECK=1): every call runs the game's code first, keeps all it writes (the model's
 * object, its bones' x150 / x154 / x158 rows, D_00351E10, D_00573F10, D_00574F10 / F20, the joints, the flags), puts
 * the inputs back, runs this form, compares the bytes and puts the game's results back; the first differences and the
 * counts go to stderr (the differences must be 0). */
#include "common.h"
#include "ovr.h"
#include "forms.h"
#include "platform/math.h"

/* ---- the game's types (motion.nostrict.c) ---- */
typedef struct { s32 w; f32 v; f32 in; f32 out; } MoKey;
typedef struct { u16 h0; u16 r0:4; u16 pre:2; u16 post:2; u16 r1:8; u16 start; } MoCurveX;
typedef struct { u8 b0; u8 b1; u8 b2; u8 n; u16 start; } MoCurveB;
typedef union { MoCurveX c; MoCurveB b; } MoCurve;

typedef f32 MoMtx[4][4];
typedef struct { u8 pad[0x90]; s32 x90[4]; } MoSk8;
typedef struct { s16 n; s16 pad2; s32 x4; MoSk8 *p8; s32 xC; } MoHdr;
typedef struct { u16 idx; u8 type; u8 pad3[3]; } MoCh;
typedef struct { f32 t[3]; s32 parent; f32 r[3]; f32 s[3]; } MoJnt;
typedef struct { f32 t[4]; f32 x[4]; f32 r[4]; f32 s[4]; } MoPose;
typedef struct {
    u8 pad[0x10];
    s32 n10;      /* 0x10 */
    u32 *p14;     /* 0x14: the bones' flags */
    s32 n18;      /* 0x18 */
    MoCh *p1C;    /* 0x1C */
    s32 n20;      /* 0x20 */
    MoCh *p24;    /* 0x24 */
    void *p28;    /* 0x28 */
    s32 n2C;      /* 0x2C */
    MoJnt *p30;   /* 0x30 */
} MoBits;
typedef struct {
    MoHdr **p0;   /* 0x0 */
    MoBits *p4;   /* 0x4 */
    f32 f8;       /* 0x8 */
    u32 wC;       /* 0xC */
    u8 pad10[0x90 - 0x10];
    f32 v90[4];   /* 0x90 */
    f32 vA0[4];   /* 0xA0 */
    f32 vB0[4];   /* 0xB0 */
    f32 vC0[4];   /* 0xC0 */
    MoMtx mD0;    /* 0xD0 */
    MoMtx m110;   /* 0x110 */
    MoMtx *p150;  /* 0x150 */
    MoMtx *p154;  /* 0x154 */
    MoMtx *p158;  /* 0x158 */
    u8 tail[0x170 - 0x15C];
} MoMdl;

extern MoMtx D_00573F10[];
extern f32 D_00574F10[4];
extern f32 D_00574F20[4];

void func_001626f0(f32 *, f32 *, f32 *, MoMtx);
void func_00162c5c(MoMtx, MoMtx, MoMtx);
void func_00163490(MoMdl *);
void func_001636d0(MoMdl *, MoBits *);
void func_00164ba8(MoMdl *, MoBits *);
void func_00165450(MoMdl *, MoBits *, f32);
void kh1c_func_001655e0(f32 (*pos)[4], MoMdl *o, f32 f, MoBits *b);

/* the coverage (neonprof=1's watchdog line, the host's line at the end): the passes done here and their curves */
u32 kh1_ovr_mo_passes, kh1_ovr_mo_curves;
/* natrb-9 (docs/native-rb.md step 5, config mopf=, host KH1_HOST_MOPF): ik.c's ikpf for the pose builder's own loops: curve
 * i + MO_PF's channel, its first and last keys and the row it writes, and joint j + MO_PF's record and matrix row, asked
 * for (PLD) as curve i / joint j starts.  Only loads hinted: no value changes.  1 the default, 0 off, 2 the A/B (neonprof's
 * timed passes alternate it): kh1_ovr_mo_ab [0] / [1] us from the pass's start to the skeleton's pass (the curves and
 * the joints) with / without, [2] / [3] their curves, [4] / [5] the passes */
int kh1_ovr_mopf = 1;
u32 kh1_ovr_mo_ab[6];
static u32 mo_abn;
#define MO_PF 3
static __inline__ __attribute__((always_inline)) void mo_pf_ch(const MoKey *keys, const MoCh *ch, const void *rows,
                                                                 u32 rowsz) {
    const MoCurve *c = (const MoCurve *)ch;
    const MoKey *a = keys + c->c.start;
    __builtin_prefetch(a);
    if (c->b.n > 1) __builtin_prefetch(a + c->b.n - 1);
    __builtin_prefetch((const char *)rows + (u32)ch->idx * rowsz, 1);
}

/* ---- func_00164768, the game's code as it is (inlined into the pose builder's two curve loops) ---- */
OVR_INLINE f32 mo_curve(MoKey *k, MoCurve *c, s32 t) {
    s32 lo, hi, mid, t0, t1, tm;
    MoKey *a, *b;
    f32 slope, dt, span;
    if (c->b.n == 1) return k[c->c.start].v;
    lo = c->c.start;
    a = (MoKey *)((u32)(lo << 4) + (u32)k);
    t0 = a->w >> 8;
    if (t <= t0) {
        switch (c->c.pre) {
        case 0:
            return a->v;
        case 1:
            {
            MoKey *p, *n1; k = a; p = k; n1 = k + 1;
            dt = (f32)((n1->w >> 8) - t0);
            if ((u8)p->w == 1 && dt != 0.0f) slope = (n1->v - p->v) / dt;
            else slope = p->in;
            return p->v - (f32)((p->w >> 8) - t) * slope;
            }
        case 2:
            dt = (f32)t0;
            span = (f32)((k[lo + c->b.n - 1].w >> 8) - t0);
            while ((f32)t < dt) t = (f32)t + span;
            break;
        }
    }
    b = &k[lo + c->b.n] - 1;
    t1 = b->w >> 8;
    if (t >= t1) {
        switch (c->c.post) {
        case 0:
            return b->v;
        case 1:
            {
            MoKey *p1 = b - 1;
            dt = (f32)(t1 - (p1->w >> 8));
            if ((u8)b->w == 1 && dt != 0.0f) slope = (b->v - p1->v) / dt;
            else slope = b->out;
            return b->v + (f32)(t - (b->w >> 8)) * slope;
            }
        case 2:
            dt = (f32)t1;
            span = (f32)(t1 - (k[c->c.start].w >> 8));
            while (dt < (f32)t) t = (f32)t - span;
            break;
        }
    }
    hi = lo + c->b.n - 1;
    while (hi - lo >= 2) {
        mid = (lo + hi) / 2;
        tm = k[mid].w >> 8;
        if (t < tm) hi = mid;
        else if (tm < t) lo = mid;
        else return k[mid].v;
    }
    k += hi;
    {
        f32 va, ta, oa; u8 ty;
        f32 tb, vb, ib;
        vb = k->v;
        tb = (f32)(k->w >> 8);
        ib = k->in;
        k--;
        oa = k->out;
        ta = (f32)(k->w >> 8);
        va = k->v;
        ty = (u8)k->w;

        switch (ty) {
        case 0:
            return va;
        case 1:
            return va + ((vb - va) * ((f32)t - ta)) / (tb - ta);
        default: {
            f32 inv, d2, inv2, d3, r, q, p, s;
            inv = 1.0f / (tb - ta);
            dt = (f32)t - ta;
            d2 = dt * dt;
            inv2 = inv * inv;
            d3 = d2 * dt;
            r = d2 * 3.0f * inv2;
            q = d2 * inv;
            p = d3 * inv2;
            s = p * 2.0f * inv;
            return va * (s - r + 1.0f) + vb * (r - s) + oa * (p - q * 2.0f + dt) + ib * (p - q);
        }
        }
    }
}

static __inline__ f32 mo_wrap(f32 v) {
    for (;;) {
        if (v > 3.14159251f) { v -= 6.28318501f; continue; }
        if (v < -3.14159251f) { v += 6.28318501f; continue; }
        break;
    }
    return v;
}

/* #235: the joints' matrices in one piece (neon= bit 12, "mofuse", on by default; neon=0xfff, host KH1_HOST_NEON=0xfff,
 * keeps the game's calls).  func_001626f0 (the scale rows, then its sceVu0RotMatrixX / Y / Z for each angle that is not
 * 0, then the translation) as libvu0.c's NEON rows, its cos / sin from forms.h's memo (libm's, as libvu0.c's own memo),
 * then the product with the parent's matrix as ovr_mtxmul: the same operations in the same order, so the same bits.
 * Row 3 of the rotated unit matrix is (0, 0, 0, 1) for finite angles; a joint with an angle that is not finite takes the
 * game's calls.  Only with the product's override on (bit 1), whose NEON form this is.  Check mode
 * (KH1_HOST_MOTIONCHECK=1) compares the whole pass, these joints included.
 *
 * #225 dropped this form because its runs' submission hashes and GS "state" digests varied from run to run.  That was not
 * this form: GS memory and registers stayed the same in every run, and the hash followed natmap's "pending" count, the
 * native map renderer's check whether the GPU thread has read the last room's draws (host/port/natmap.c), a timing
 * dependence of the host's threaded pipeline (with KH1_HOST_GPUQ=2, no GPU thread, every run gives one hash, this form on
 * or off).  Both cos / sin memos are the game thread's alone (docs/di-room3-cutscene.md stage 6). */
u32 kh1_ovr_mo_fused;
#ifdef OVR_NEON
OVR_INLINE float32x4_t mo_r4(f32 a, f32 b, f32 c, f32 d) {
    const f32 t[4] = { a, b, c, d };
    return vld1q_f32(t);
}
OVR_INLINE float32x4_t mo_ap(float32x4_t r0, float32x4_t r1, float32x4_t r2, float32x4_t r3, float32x4_t v) {
    float32x4_t a = vmulq_lane_f32(r0, vget_low_f32(v), 0);
    a = vmlaq_lane_f32(a, r1, vget_low_f32(v), 1);
    a = vmlaq_lane_f32(a, r2, vget_high_f32(v), 0);
    return vmlaq_lane_f32(a, r3, vget_high_f32(v), 1);
}
static int mo_joint_fused(MoJnt *jp, MoMtx d, MoMtx par) {
    const f32 *sc = jp->t, *rot = jp->r, *tr = jp->s; /* func_001626f0(scale, rot, trans): the game's argument order */
    float32x4_t m0, m1, m2, m3, e3 = { 0.0f, 0.0f, 0.0f, 1.0f };
    union { f32 f; u32 u; } q;
    s32 i;
    for (i = 0; i < 3; i++) {
        q.f = rot[i];
        if ((q.u & 0x7F800000u) == 0x7F800000u) return 0; /* not finite: the game's calls */
    }
    m0 = mo_r4(sc[0], 0.0f, 0.0f, 0.0f);
    m1 = mo_r4(0.0f, sc[1], 0.0f, 0.0f);
    m2 = mo_r4(0.0f, 0.0f, sc[2], 0.0f);
    if (rot[0] != 0.0f) {
        f32 c, s;
        float32x4_t r0 = { 1.0f, 0.0f, 0.0f, 0.0f }, r1, r2;
        ovr_cossin(rot[0], &c, &s);
        r1 = mo_r4(0.0f, c, s, 0.0f);
        r2 = mo_r4(0.0f, -s, c, 0.0f);
        m0 = mo_ap(r0, r1, r2, e3, m0);
        m1 = mo_ap(r0, r1, r2, e3, m1);
        m2 = mo_ap(r0, r1, r2, e3, m2);
    }
    if (rot[1] != 0.0f) {
        f32 c, s;
        float32x4_t r0, r1 = { 0.0f, 1.0f, 0.0f, 0.0f }, r2;
        ovr_cossin(rot[1], &c, &s);
        r0 = mo_r4(c, 0.0f, -s, 0.0f);
        r2 = mo_r4(s, 0.0f, c, 0.0f);
        m0 = mo_ap(r0, r1, r2, e3, m0);
        m1 = mo_ap(r0, r1, r2, e3, m1);
        m2 = mo_ap(r0, r1, r2, e3, m2);
    }
    if (rot[2] != 0.0f) {
        f32 c, s;
        float32x4_t r0, r1, r2 = { 0.0f, 0.0f, 1.0f, 0.0f };
        ovr_cossin(rot[2], &c, &s);
        r0 = mo_r4(c, s, 0.0f, 0.0f);
        r1 = mo_r4(-s, c, 0.0f, 0.0f);
        m0 = mo_ap(r0, r1, r2, e3, m0);
        m1 = mo_ap(r0, r1, r2, e3, m1);
        m2 = mo_ap(r0, r1, r2, e3, m2);
    }
    m3 = mo_r4(tr[0], tr[1], tr[2], 1.0f); /* row 3 (0, 0, 0, 1) through finite rotations stays so */
    {
        float32x4_t a0 = vld1q_f32(par[0]), a1 = vld1q_f32(par[1]), a2 = vld1q_f32(par[2]), a3 = vld1q_f32(par[3]);
        float32x4_t o0 = mo_ap(a0, a1, a2, a3, m0), o1 = mo_ap(a0, a1, a2, a3, m1), o2 = mo_ap(a0, a1, a2, a3, m2),
                    o3 = mo_ap(a0, a1, a2, a3, m3);
        vst1q_f32(d[0], o0);
        vst1q_f32(d[1], o1);
        vst1q_f32(d[2], o2);
        vst1q_f32(d[3], o3);
    }
    return 1;
}
#endif

/* the game's func_001655e0 (motion.nostrict.c) with the curves and joints above; b is not 0 */
static void mo_form(f32 (*pos)[4], MoMdl *o, f32 f, MoBits *b) {
    MoMtx m __attribute__((aligned(16)));
    s32 fi;
    s32 i, k;
    f32 v;
    MoJnt *jp;
    s32 j;
    MoKey *keys;
    int tim, pf;
    u32 t0 = 0;

    tim = kh1_ovr_mopf == 2 && kh1_ovr_prof && ((kh1_ovr_calls[OVR_MOTION] - 1) & (OVR_SAMPLE - 1)) == 0;
    pf = kh1_ovr_mopf == 1 || (kh1_ovr_mopf == 2 && !(mo_abn & 1));
    if (tim) t0 = kh1_ovr_now_us();
    fi = f * 256.0f;
    D_00574F20[0] = PlatSqrtf(PlatVu0InnerProduct(pos[0], pos[0]));
    D_00574F20[1] = PlatSqrtf(PlatVu0InnerProduct(pos[1], pos[1]));
    D_00574F20[2] = PlatSqrtf(PlatVu0InnerProduct(pos[2], pos[2]));
    if (o->p4 != b) func_00164ba8(o, b);
    o->p4 = b;
    o->wC &= 0xFFFF;
    o->f8 = f;
    PlatVu0CopyMatrix(D_00573F10[0], pos);
    D_00573F10[0][1][0] = -D_00573F10[0][1][0];
    D_00573F10[0][1][1] = -D_00573F10[0][1][1];
    D_00573F10[0][1][2] = -D_00573F10[0][1][2];
    D_00573F10[0][2][0] = -D_00573F10[0][2][0];
    D_00573F10[0][2][1] = -D_00573F10[0][2][1];
    D_00573F10[0][2][2] = -D_00573F10[0][2][2];
    PlatVu0CopyMatrix(o->mD0, D_00573F10[0]);
    PlatVu0DivVector(D_00573F10[0][0], D_00573F10[0][0], D_00574F20[0]);
    PlatVu0DivVector(D_00573F10[0][1], D_00573F10[0][1], D_00574F20[1]);
    PlatVu0DivVector(D_00573F10[0][2], D_00573F10[0][2], D_00574F20[2]);
    D_00574F10[0] = D_00573F10[0][3][0];
    D_00574F10[1] = D_00573F10[0][3][1];
    D_00574F10[2] = D_00573F10[0][3][2];
    o->vA0[2] = D_00573F10[0][3][2] = o->vA0[1] = D_00573F10[0][3][1] = o->vA0[0] = D_00573F10[0][3][0] = 0.0f;
    keys = (MoKey *)b->p28;
    kh1_ovr_mo_passes++;
    kh1_ovr_mo_curves += (u32)(b->n18 > 0 ? b->n18 : 0) + (u32)(b->n20 > 0 ? b->n20 : 0);
    if (pf)
        for (i = 0; i < MO_PF && i < b->n18; i++) mo_pf_ch(keys, &b->p1C[i], o->p150, sizeof(MoPose));
    for (i = 0; i < b->n18; i++) {
        MoCh *ch = &b->p1C[i];
        if (pf && i + MO_PF < b->n18) mo_pf_ch(keys, ch + MO_PF, o->p150, sizeof(MoPose));
        v = mo_curve(keys, (MoCurve *)ch, fi);
        k = ch->type & 0xF;
        switch (k) {
        case 1: case 2: case 3:
            ((MoPose *)o->p150)[ch->idx].t[k - 1] = v;
            break;
        case 4: case 5: case 6:
            v = mo_wrap(v);
            ((MoPose *)o->p150)[ch->idx].r[k - 4] = v;
            break;
        case 7: case 8: case 9:
            ((MoPose *)o->p150)[ch->idx].s[k - 7] = v;
            break;
        }
    }
    if (pf)
        for (i = 0; i < MO_PF && i < b->n20; i++) mo_pf_ch(keys, &b->p24[i], b->p30, sizeof(MoJnt));
    for (i = 0; i < b->n20; i++) {
        MoCh *ch = &b->p24[i];
        if (pf && i + MO_PF < b->n20) mo_pf_ch(keys, ch + MO_PF, b->p30, sizeof(MoJnt));
        v = mo_curve(keys, (MoCurve *)ch, fi);
        k = ch->type & 0xF;
        switch (k) {
        case 1: case 2: case 3:
            b->p30[ch->idx].t[k - 1] = v;
            break;
        case 4: case 5: case 6:
            v = mo_wrap(v);
            b->p30[ch->idx].r[k - 4] = v;
            break;
        case 7: case 8: case 9:
            b->p30[ch->idx].s[k - 7] = v;
            break;
        }
    }
    jp = &b->p30[1];
    for (j = 1; j < b->n2C; j++, jp++) {
        if (pf && j + MO_PF < b->n2C) {
            __builtin_prefetch(jp + MO_PF);
            __builtin_prefetch((const char *)(jp + MO_PF) + 32);
            __builtin_prefetch(D_00573F10[j + MO_PF], 1);
            __builtin_prefetch((const char *)D_00573F10[j + MO_PF] + 32, 1);
        }
#ifdef OVR_NEON
        if (OVR_ON(OVR_MOFUSE) && OVR_ON(OVR_MTXMUL) && mo_joint_fused(jp, D_00573F10[j], D_00573F10[jp->parent])) {
            kh1_ovr_mo_fused++;
            continue;
        }
#endif
        func_001626f0(jp->t, jp->r, jp->s, m);
        func_00162c5c(D_00573F10[j], D_00573F10[jp->parent], m);
    }
    o->vA0[0] = D_00573F10[b->n2C - 1][3][0] * D_00574F20[0];
    o->vA0[1] = D_00573F10[b->n2C - 1][3][1] * D_00574F20[1];
    o->vA0[2] = D_00573F10[b->n2C - 1][3][2] * D_00574F20[2];
    if (tim) { /* (natrb-9: mopf=2's A/B, the curves and joints of a timed pass) */
        u32 k2 = pf ? 0 : 1;
        kh1_ovr_mo_ab[k2] += kh1_ovr_now_us() - t0;
        kh1_ovr_mo_ab[2 + k2] += (u32)(b->n18 > 0 ? b->n18 : 0) + (u32)(b->n20 > 0 ? b->n20 : 0);
        kh1_ovr_mo_ab[4 + k2]++;
        mo_abn++;
    }
    func_001636d0(o, b);
    func_00165450(o, b, f);
    if (fabsf(D_00574F20[0] - 1.0f) > 0.005f || fabsf(D_00574F20[1] - 1.0f) > 0.005f
        || fabsf(D_00574F20[2] - 1.0f) > 0.005f) {
        PlatVu0UnitMatrix(m);
        m[0][0] = D_00574F20[0];
        m[1][1] = D_00574F20[1];
        m[2][2] = D_00574F20[2];
        for (i = 0; i < (*o->p0)->n; i++) func_00162c5c(o->p154[i], m, o->p154[i]);
    }
    o->v90[0] = o->vA0[0] + D_00574F10[0];
    o->v90[1] = o->vA0[1] + D_00574F10[1];
    o->v90[2] = o->vA0[2] + D_00574F10[2];
    for (i = 0; i < (*o->p0)->n; i++) {
        o->p154[i][3][0] += D_00574F10[0];
        o->p154[i][3][1] += D_00574F10[1];
        o->p154[i][3][2] += D_00574F10[2];
    }
}

#ifndef KH1_VITA
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int mo_check = -1;
static u32 mo_checked, mo_differ, mo_skipped;
static void mo_report(void) {
    if (mo_check)
        fprintf(stderr, "kh1-host: motioncheck: %u passes compared, %u differ (%u too large to keep)\n", mo_checked,
                mo_differ, mo_skipped);
    fprintf(stderr, "kh1-host: motion (neon bit 11%s): %u passes, %u key curves evaluated inline; %u joints in one piece (neon bit 12%s)\n",
            OVR_ON(OVR_MOTION) ? "" : ", off", kh1_ovr_mo_passes, kh1_ovr_mo_curves, kh1_ovr_mo_fused,
            OVR_ON(OVR_MOFUSE) && OVR_ON(OVR_MTXMUL) ? "" : ", off");
}
static void mo_env(void) {
    if (mo_check < 0) {
        const char *e = getenv("KH1_HOST_MOTIONCHECK");
        mo_check = e && atoi(e);
        atexit(mo_report);
    }
}
/* what a pass writes: the object, its bones' rows (two more than its bones, as host/ovr/ik.c's), D_00351E10's rows,
 * the joints' matrices (D_00573F10: 64 rows before D_00574F10, and as many as the joints when there are more, as the
 * game then writes over D_00574F10 / F20 and on), D_00574F10 / F20, the joints and the flags */
#define MO_ROWS 1026
#define MO_JOINTS 256
extern MoMtx D_00351E10[];
typedef struct {
    u32 n, nj, jr;
    u8 o[sizeof(MoMdl)];
    MoMtx x150[MO_ROWS], x154[MO_ROWS], x158[MO_ROWS], t[MO_ROWS];
    MoMtx jm[MO_JOINTS];
    f32 f10[4], f20[4];
    MoJnt jn[MO_JOINTS];
    u32 fl[MO_ROWS];
} MoSnap;
static MoSnap mo_in, mo_c, mo_out;
static int mo_take(MoSnap *s, MoMdl *o, MoBits *b) {
    u32 n = (u32)(*o->p0)->n + 2, nj = b->n2C > 0 ? (u32)b->n2C : 0;
    if (n > MO_ROWS || nj > MO_JOINTS) return 0;
    s->n = n;
    s->nj = nj;
    s->jr = nj > 64 ? nj : 64;
    memcpy(s->o, o, sizeof(MoMdl));
    memcpy(s->x150, o->p150, n * 64);
    memcpy(s->x154, o->p154, n * 64);
    memcpy(s->x158, o->p158, n * 64);
    memcpy(s->t, D_00351E10, n * 64);
    memcpy(s->jm, D_00573F10, s->jr * sizeof(MoMtx));
    memcpy(s->f10, D_00574F10, 16);
    memcpy(s->f20, D_00574F20, 16);
    memcpy(s->jn, b->p30, nj * sizeof(MoJnt));
    memcpy(s->fl, b->p14, n * 4);
    return 1;
}
static void mo_put(const MoSnap *s, MoMdl *o, MoBits *b) {
    memcpy(o, s->o, sizeof(MoMdl));
    memcpy(o->p150, s->x150, s->n * 64);
    memcpy(o->p154, s->x154, s->n * 64);
    memcpy(o->p158, s->x158, s->n * 64);
    memcpy(D_00351E10, s->t, s->n * 64);
    memcpy(D_00573F10, s->jm, s->jr * sizeof(MoMtx));
    memcpy(D_00574F10, s->f10, 16);
    memcpy(D_00574F20, s->f20, 16);
    memcpy(b->p30, s->jn, s->nj * sizeof(MoJnt));
    memcpy(b->p14, s->fl, s->n * 4);
}
/* the first part that differs, by name and byte offset, or 0 */
static const char *mo_diff(const MoSnap *a, const MoSnap *c, u32 *at) {
    static const struct { const char *name; u32 off, n; } part[] = {
        { "object", __builtin_offsetof(MoSnap, o), sizeof(MoMdl) },
        { "x150", __builtin_offsetof(MoSnap, x150), 0 },
        { "x154", __builtin_offsetof(MoSnap, x154), 0 },
        { "x158", __builtin_offsetof(MoSnap, x158), 0 },
        { "D_00351E10", __builtin_offsetof(MoSnap, t), 0 },
        { "D_00573F10", __builtin_offsetof(MoSnap, jm), 3 },
        { "D_00574F10", __builtin_offsetof(MoSnap, f10), 16 },
        { "D_00574F20", __builtin_offsetof(MoSnap, f20), 16 },
        { "joints", __builtin_offsetof(MoSnap, jn), 1 },
        { "flags", __builtin_offsetof(MoSnap, fl), 2 },
    };
    u32 i, b;
    if (a->n != c->n || a->nj != c->nj) {
        *at = 0;
        return "count";
    }
    for (i = 0; i < sizeof part / sizeof part[0]; i++) {
        u32 n = part[i].n == 0 ? a->n * 64 : part[i].n == 1 ? a->nj * (u32)sizeof(MoJnt) : part[i].n == 2 ? a->n * 4
                : part[i].n == 3 ? a->jr * (u32)sizeof(MoMtx) : part[i].n;
        const u8 *x = (const u8 *)a + part[i].off, *y = (const u8 *)c + part[i].off;
        for (b = 0; b < n; b++) {
            if (x[b] != y[b]) {
                *at = b;
                return part[i].name;
            }
        }
    }
    return 0;
}
#endif

void func_001655e0(f32 (*pos)[4], MoMdl *o, f32 f, MoBits *b) {
    if (!b) { /* no motion: the game's code (func_00163490's pose), nothing here to do in one piece */
        kh1c_func_001655e0(pos, o, f, b);
        return;
    }
#ifndef KH1_VITA
    mo_env();
    if (OVR_ON(OVR_MOTION) && OVR_ON(OVR_MOFUSE)) kh1_ovr_cs_thread(); /* (#235: its joints reach forms.h's memo) */
    if (mo_check && OVR_ON(OVR_MOTION)) {
        if (!mo_take(&mo_in, o, b)) {
            mo_skipped++;
            kh1c_func_001655e0(pos, o, f, b);
            return;
        }
        kh1c_func_001655e0(pos, o, f, b);
        mo_take(&mo_c, o, b);
        mo_put(&mo_in, o, b);
        mo_form(pos, o, f, b);
        mo_take(&mo_out, o, b);
        mo_checked++;
        {
            u32 at;
            const char *d = mo_diff(&mo_out, &mo_c, &at);
            if (d && mo_differ++ < 4) {
                fprintf(stderr, "kh1-host: motioncheck: a pass differs (model of %d bones, %d joints, motion %p): %s at byte %u\n",
                        (*o->p0)->n, b->n2C, (void *)b, d, at);
                fflush(stderr);
            }
        }
        mo_put(&mo_c, o, b); /* the game's results go on */
        return;
    }
#endif
    OVR_DISPATCH(OVR_MOTION, mo_form(pos, o, f, b), kh1c_func_001655e0(pos, o, f, b));
}
