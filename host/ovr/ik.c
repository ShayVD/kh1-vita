/* #217 (docs/di-room3-cutscene.md): the override of func_001636d0 (host/ovr/overrides.tsv, bit 10, "ik"), the skeleton's
 * pass that turns each bone's local pose into its matrices (the two-bone IK, the aim and the plain bones).  It is the
 * draft nonmatchings/session23-match/s23m3__001636d0_394w_b2.c (shift/drafts.tsv) with one change: a plain bone (the
 * outer switch's default, the inner switch's case 0, no parent pose, no aim, no ground hit, flags 0x01800003 and the
 * bone-number fields clear: most of a character's bones) is done here in one piece instead of eight calls:
 *
 *   s = a * parent's s (func_001627d0), pos = the parent's matrix applied to t (func_00162848), the bone's local matrix
 *   from its angles (func_00162cd0, unless flag 0x02000000 keeps it), the matrix by its parent's (func_00162c5c), its
 *   rows 0-2 scaled by s (sceVu0ScaleVectorXYZ) into the world matrix, whose row 3 is pos (sceVu0CopyVector).
 *
 * Each step is the form the call reaches today (forms.h's ovr_apply1 / ovr_p21 / ovr_mtxmul when their neon= bits are
 * set, the matching C when not), so the results are the same bits; the scaling's multiplies are NEON's (a denormal is a
 * zero of its sign, forms.h's tolerance).  Every other bone runs the draft's code as it is.  neon= without bit 10
 * (0x3ff) calls the game's code (kh1c_func_001636d0) instead.
 *
 * Check mode (host KH1_HOST_IKCHECK=1): each call runs the game's code first, keeps what it wrote (the model's s, world
 * and local matrices, D_00351E10's rows, D_00573F10's joint rows, D_00574F10 / F20, the flags and xC), puts the inputs
 * back, runs this form and compares; the counts of calls compared, that differ (must be 0) and too large to keep (#236:
 * must be 0 too; up to 1,024 bones and 256 joints are kept) are printed at the end. */
#include "common.h"
#include "ovr.h"
#include "forms.h"

typedef f32 IkMtx[4][4];
typedef struct {
    f32 a[4];
    f32 b[4];
    union {
        f32 t[4];
        struct { f32 x, y, z; u32 par; } p;
    } u;
} IkBone;
typedef struct {
    f32 len[4];   /* +0x00 */
    s32 x10;      /* +0x10 */
    u8 pad14[0xC];
    s32 x20;      /* +0x20 */
    u8 pad24[0x90 - 0x24];
    s32 bone[4];  /* +0x90 */
} IkHdr;
typedef struct {
    s16 n;
    IkBone *bones;
    IkHdr *h;
} IkMdl;
typedef struct { f32 a[4]; f32 s[4]; f32 r[4]; f32 t[4]; } IkXf;
typedef struct {
    IkMdl **mdl;
    u8 pad4[8];
    s32 xC;
    u8 pad10[0x150 - 0x10];
    IkXf *x150;
    IkMtx *x154;
    IkMtx *x158;
} IkObj;
typedef struct {
    u8 pad[0x14];
    u32 *fl;      /* +0x14: the bones' flags */
    u8 pad18[0x2C - 0x18];
    s32 nj;       /* +0x2C: the joints (host/ovr/motion.c's MoBits n2C; read by the check mode only) */
} IkAnim;
typedef struct {
    f32 p0[4];
    f32 p1[4];
    f32 hit[4];
    s16 id;
    u8 pad[14];
} IkRay;

extern IkMtx D_00351E10[];
extern IkMtx D_00573F10[];
extern f32 D_00574F10[];
extern f32 D_00574F20[];

void func_00118590(IkRay *, s32);
void func_001625c8(IkMtx, IkMtx);
void func_001627d0(f32 *, f32 *, f32 *);
void func_00162848(f32 *, IkMtx, f32 *);
void func_001628a0(IkMtx, IkMtx, f32 *);
void func_00162c5c(IkMtx, IkMtx, IkMtx);
void func_00162cd0(f32 *, f32 *, IkMtx);
void func_00162d00(f32 *, s32, IkMtx, IkMtx, f32 *, f32, f32, f32, f32);
void func_00163150(IkObj *, s32);
void func_00267370(f32 *, f32 *, f32 *);
void func_002673b8(f32 *, f32 *);
void func_00267530(f32 *, f32 *, f32 *);
void func_002675a8(f32 *, f32 *);
void func_00267768(IkMtx, IkMtx, f32);
void func_00267e90(f32 *, f32 *, f32);
void sceVu0UnitMatrix(IkMtx);

void kh1c_func_001636d0(IkObj *o, IkAnim *an);
void kh1c_func_00162848(f32 *d, f32 (*m)[4], const f32 *v);
void kh1c_func_00162cd0(const f32 *rot, const f32 *t, f32 (*m)[4]);
void kh1c_func_00162c5c(f32 (*d)[4], f32 (*a)[4], f32 (*b)[4]);

/* bones done here (plain) and all bones, over the run (the coverage: neonprof=1's "ik" calls are the passes) */
u32 kh1_ovr_ik_plain, kh1_ovr_ik_bones;
/* natrb-4 (docs/native-rb.md step 5): the pass's make-up, counted always: [0] plain bones, [1] case 1 (one bone to a
 * target), [2] case 2 / 3 (the two-bone IK), [3] their ground rays (func_00118590), [4] the default's other bones,
 * [5] func_00163150's calls; in the calls neonprof times (1 in OVR_SAMPLE): [6] us in runs of plain bones, [7] us in
 * the other bones, [8] us in func_00163150, [9] the calls so timed */
u32 kh1_ovr_ik_n[16];
/* natrb-8 (docs/native-rb.md step 5, config ikpf=, host KH1_HOST_IKPF): the next bones' rows asked for ahead (PLD), as
 * the Vita's plain bone (~2.6 us, ~1,150 cycles for ~150 of NEON) waits on its rows coming from memory.  Only loads
 * hinted: no value read or written changes.  1 the default, 0 off, 2 the A/B: neonprof's timed passes (and every pass
 * by the same parity) alternate it, and kh1_ovr_ik_n[10..15] keep the timed passes' plain bones apart: [10] / [11] us
 * with / without, [12] / [13] their plain bones, [14] / [15] the passes */
int kh1_ovr_ikpf = 1;
#define IK_PF 3 /* bones ahead */
static __inline__ __attribute__((always_inline)) void ik_pf(const IkObj *o, const IkBone *bn, s32 i, s32 n) {
    if (i + IK_PF < n) {
        const char *b = (const char *)(bn + IK_PF), *x = (const char *)&o->x150[i + IK_PF],
                   *l = (const char *)&o->x158[i + IK_PF], *w = (const char *)&o->x154[i + IK_PF],
                   *t = (const char *)&D_00351E10[i + IK_PF];
        __builtin_prefetch(b);
        __builtin_prefetch(b + 32);
        __builtin_prefetch(x);
        __builtin_prefetch(x + 32);
        __builtin_prefetch(l);
        __builtin_prefetch(l + 32);
        __builtin_prefetch(w, 1);
        __builtin_prefetch(w + 32, 1);
        __builtin_prefetch(t, 1);
        __builtin_prefetch(t + 32, 1);
    }
}
static u32 ik_tt;
static int ik_tk;
#define IK_SECT(k)                                                                                                     \
    do {                                                                                                               \
        if (tim && ik_tk != (k)) {                                                                                     \
            u32 ik_now = kh1_ovr_now_us();                                                                             \
            kh1_ovr_ik_n[6 + ik_tk] += ik_now - ik_tt;                                                                 \
            ik_tt = ik_now;                                                                                            \
            ik_tk = (k);                                                                                               \
        }                                                                                                              \
    } while (0)
#define IK_163150(o, i)                                                                                                \
    do {                                                                                                               \
        kh1_ovr_ik_n[5]++;                                                                                             \
        if (tim) {                                                                                                     \
            int ik_k0 = ik_tk;                                                                                         \
            IK_SECT(2);                                                                                                \
            func_00163150(o, i);                                                                                       \
            IK_SECT(ik_k0);                                                                                            \
        } else                                                                                                         \
            func_00163150(o, i);                                                                                       \
    } while (0)

/* a plain bone: the steps the draft takes for it, in its order (see the header) */
static __inline__ __attribute__((always_inline)) void ik_plain(IkObj *o, IkBone *bn, s32 i, u32 f) {
    s32 k = bn->u.p.par & 0x3FF;
    IkMtx *par, *tm = &D_00351E10[i], *lm = &o->x158[i], *wm = &o->x154[i];
    IkXf *x = &o->x150[i];
    f32 pos[4] __attribute__((aligned(16)));
    f32 *pm;
    if (k == 0x3FF) {
        par = D_00573F10;
        x->s[0] = x->a[0];
        x->s[1] = x->a[1];
        x->s[2] = x->a[2];
        pm = D_00573F10[0][0];
    } else {
        par = &D_00351E10[k];
        x->s[0] = o->x150[k].s[0] * x->a[0]; /* func_001627d0: xyz, w kept */
        x->s[1] = o->x150[k].s[1] * x->a[1];
        x->s[2] = o->x150[k].s[2] * x->a[2];
        pm = o->x154[k][0];
    }
    if (OVR_ON(OVR_APPLY1)) ovr_apply1(pos, (f32 (*)[4])pm, x->t);
    else kh1c_func_00162848(pos, (f32 (*)[4])pm, x->t);
    pos[3] = 1.0f;
    if (!((f >> 25) & 1)) {
        if (OVR_ON(OVR_P21)) ovr_p21(x->r, x->t, *lm);
        else kh1c_func_00162cd0(x->r, x->t, *lm);
    }
#ifdef OVR_NEON
    if (OVR_ON(OVR_MTXMUL)) {
        f32 (*a)[4] = *par, (*b)[4] = *lm;
        float32x4_t a0 = vld1q_f32(a[0]), a1 = vld1q_f32(a[1]), a2 = vld1q_f32(a[2]), a3 = vld1q_f32(a[3]);
        float32x4_t b0 = vld1q_f32(b[0]), b1 = vld1q_f32(b[1]), b2 = vld1q_f32(b[2]);
#define IK_ROW(bi)                                                                                     \
    vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(a0, vget_low_f32(bi), 0), a1,          \
                                                 vget_low_f32(bi), 1), a2, vget_high_f32(bi), 0), a3, \
                   vget_high_f32(bi), 1)
        float32x4_t r0 = IK_ROW(b0), r1 = IK_ROW(b1), r2 = IK_ROW(b2);
#undef IK_ROW
        const float32x4_t e3 = { 0.0f, 0.0f, 0.0f, 1.0f };
        /* the product's row 3 is written over by vf0 below (the draft's sqc2 after the switch), and the world
         * matrix's row 3 by pos: neither is read in between */
        vst1q_f32((*tm)[0], r0);
        vst1q_f32((*tm)[1], r1);
        vst1q_f32((*tm)[2], r2);
        vst1q_f32((*tm)[3], e3);
        /* sceVu0ScaleVectorXYZ: xyz by s, w the product's */
        vst1q_f32((*wm)[0], vsetq_lane_f32(vgetq_lane_f32(r0, 3), vmulq_n_f32(r0, x->s[0]), 3));
        vst1q_f32((*wm)[1], vsetq_lane_f32(vgetq_lane_f32(r1, 3), vmulq_n_f32(r1, x->s[1]), 3));
        vst1q_f32((*wm)[2], vsetq_lane_f32(vgetq_lane_f32(r2, 3), vmulq_n_f32(r2, x->s[2]), 3));
        vst1q_f32((*wm)[3], vld1q_f32(pos));
        return;
    }
#endif
    if (OVR_ON(OVR_MTXMUL)) ovr_mtxmul(*tm, *par, *lm);
    else kh1c_func_00162c5c(*tm, *par, *lm);
    {
        s32 r;
        for (r = 0; r < 3; r++) {
            (*wm)[r][0] = (*tm)[r][0] * x->s[r];
            (*wm)[r][1] = (*tm)[r][1] * x->s[r];
            (*wm)[r][2] = (*tm)[r][2] * x->s[r];
            (*wm)[r][3] = (*tm)[r][3];
        }
        __builtin_memcpy((*wm)[3], pos, 16);
        (*tm)[3][0] = 0.0f, (*tm)[3][1] = 0.0f, (*tm)[3][2] = 0.0f, (*tm)[3][3] = 1.0f;
    }
}

static void ik_form(IkObj *o, IkAnim *an)
{
    f32 v0[4] __attribute__((aligned(16)));
    f32 pos[4] __attribute__((aligned(16)));
    f32 d[4] __attribute__((aligned(16)));
    f32 up[4] __attribute__((aligned(16)));
    f32 tgt[4] __attribute__((aligned(16)));
    IkMtx pm __attribute__((aligned(16)));
    IkMtx rm __attribute__((aligned(16)));
    IkMtx sm __attribute__((aligned(16)));
    IkRay ray __attribute__((aligned(16)));
    f32 cr[4] __attribute__((aligned(16)));
    s32 i;
    s32 flg;
    s32 j;
    f32 *trow;
    f32 *pp;
    IkBone *bn;
    IkHdr *h;
    IkMtx *par, *tm, *lm, *lm1;
    u32 f;
    s32 s2;
    s32 k, s0, s1, hit;
    f32 hl;
    f32 *xs;
    IkMtx *wm;
    s32 n;
    IkMtx *src;
    int tim, pf;
    s32 nb;
    u32 ik_p0 = 0, ik_u0 = 0;

    h = (*o->mdl)->h;
    flg = (o->xC >> 4) & 1;
    if (h->x20 != -1) {
        an->fl[h->x20 - 1] &= ~0x02000000;
    } else if (h->x10 != 1) {
        an->fl[h->x10 - 1] &= ~0x02000000;
    }
    bn = (*o->mdl)->bones;
    kh1_ovr_ik_bones += (*o->mdl)->n;
    tim = kh1_ovr_prof && ((kh1_ovr_calls[OVR_IK] - 1) & (OVR_SAMPLE - 1)) == 0; /* (natrb-4: OVR_DISPATCH's timed call) */
    /* (natrb-8: ikpf=2 by the timed passes' parity, every pass between them as the last timed one) */
    pf = kh1_ovr_ikpf == 1 || (kh1_ovr_ikpf == 2 && !(kh1_ovr_ik_n[9] & 1));
    if (tim) {
        kh1_ovr_ik_n[9]++;
        ik_tt = kh1_ovr_now_us();
        ik_tk = 0;
        ik_p0 = kh1_ovr_ik_n[0];
        ik_u0 = kh1_ovr_ik_n[6];
    }
    nb = (*o->mdl)->n;
    if (pf) /* (the first bones' rows too) */
        for (i = 0; i < IK_PF && i < nb; i++) ik_pf(o, bn + i - IK_PF, i - IK_PF, nb);
    for (i = 0; i < (*o->mdl)->n; i++, bn++) {
        if (pf) ik_pf(o, bn, i, nb);
        f = an->fl[i];
        if ((f >> 26) & 1) continue;
        /* #217: a plain bone (the default case with f & 3 == 0, no bit 23 / 24, no bone number in s0) */
        if (!(f & 0x01E00003u) && !(((f >> 19) & 0x200) | ((f >> 11) & 0x1FF))) {
            IK_SECT(0);
            ik_plain(o, bn, i, f);
            kh1_ovr_ik_plain++;
            kh1_ovr_ik_n[0]++;
            if (o->xC & 0xC) IK_163150(o, i);
            continue;
        }
        IK_SECT(1);
        kh1_ovr_ik_n[(f >> 21 & 3) == 1 ? 1 : (f >> 21 & 2) ? 2 : 4]++;
        j = i;
        k = bn->u.p.par & 0x3FF;
        if (k == 0x3FF) {
            par = D_00573F10;
            o->x150[i].s[0] = o->x150[i].a[0];
            o->x150[i].s[1] = o->x150[i].a[1];
            o->x150[i].s[2] = o->x150[i].a[2];
        } else {
            par = &D_00351E10[k];
            func_001627d0(o->x150[i].s, o->x150[k].s, o->x150[i].a);
        }
        s2 = f >> 21;
        hit = 0;
        tm = &D_00351E10[i];
        hl = 0.0f;
        lm = &o->x158[i];
        switch (s2 & 3) {
        case 1:
            (*lm)[3][0] = o->x150[j].t[0];
            (*lm)[3][1] = o->x150[j].t[1];
            (*lm)[3][2] = o->x150[j].t[2];
            func_001625c8(o->x154[bn->u.p.par & 0x3FF], pm);
            s0 = ((an->fl[i + 1] >> 19) & 0x200) | ((an->fl[i + 1] >> 11) & 0x1FF);
            pos[3] = 1.0f;
            n = s0 - 1;
            pos[0] = D_00573F10[n][3][0];
            pos[1] = D_00573F10[n][3][1];
            pos[2] = D_00573F10[n][3][2];
            func_00162848(v0, pm, pos);
            if ((f & 3) == 3) {
                s1 = ((f >> 18) & 0x200) | ((f >> 2) & 0x1FF);
                func_00162848(tgt, pm, D_00573F10[s1 - 1][3]);
                func_00162d00(v0, 0, *lm, 0, tgt, o->x150[j].a[0] * bn[1].u.t[0], hl, o->x150[j].r[0], hl);
            } else {
                func_00162d00(v0, 0, *lm, 0, 0, o->x150[j].a[0] * bn[1].u.t[0], hl, o->x150[j].r[0], hl);
            }
            trow = (*tm)[3];
            xs = o->x150[i].a;
            func_00267e90(sm[0], (*lm)[0], xs[0]);
            func_00267e90(sm[1], (*lm)[1], xs[1]);
            func_00267e90(sm[2], (*lm)[2], xs[2]);
            func_002675a8(sm[3], (*lm)[3]);
            func_00162c5c(o->x154[i], o->x154[bn->u.p.par & 0x3FF], sm);
            func_00162848(o->x154[i][3], o->x154[bn->u.p.par & 0x3FF], o->x150[i].t);
            o->x154[i][3][3] = 1.0f;
            func_001628a0(*tm, o->x154[i], o->x150[i].s);
            func_00162848(o->x154[i + 1][3], o->x154[i], bn[1].u.t);
            o->x154[i + 1][3][3] = 1.0f;
            break;
        case 2:
        case 3:
            if (o->xC & 3) {
                for (k = 0; k < 4; k++) {
                    if (i == (*o->mdl)->h->bone[k] - 1) {
                        hit = 1;
                        hl = (*o->mdl)->h->len[k];
                        break;
                    }
                }
            }
            (*lm)[3][0] = o->x150[i].t[0];
            (*lm)[3][1] = o->x150[i].t[1];
            (*lm)[3][2] = o->x150[i].t[2];
            func_001625c8(o->x154[bn->u.p.par & 0x3FF], pm);
            lm1 = &o->x158[i + 1];
            func_001627d0(o->x150[i + 1].s, o->x150[i].s, o->x150[i + 1].a);
            s0 = ((an->fl[i + 2] >> 19) & 0x200) | ((an->fl[i + 2] >> 11) & 0x1FF);
            pos[3] = 1.0f;
            n = s0 - 1;
            pos[0] = D_00573F10[n][3][0];
            pos[1] = D_00573F10[n][3][1];
            pos[2] = D_00573F10[n][3][2];
            if (hit) {
                IkBone *b2 = &bn[2];
                ray.p0[0] = pos[0] * D_00574F20[0] + D_00574F10[0];
                ray.p0[2] = pos[2] * D_00574F20[2] + D_00574F10[2];
                ray.p0[3] = 1.0f;
                ray.p1[0] = 0.0f;
                ray.p0[1] = (pos[1] - b2->u.t[0]) * D_00574F20[1] + D_00574F10[1];
                ray.p1[3] = 1.0f;
                ray.p1[2] = 0.0f;
                ray.p1[1] = (b2->u.t[0] + b2->u.t[0] + hl) * D_00574F20[1];
                kh1_ovr_ik_n[3]++;
                func_00118590(&ray, flg);
                if (ray.id != -1 && ((o->xC & 2) || ray.hit[1] < (pos[1] + hl) * D_00574F20[1] + D_00574F10[1])) {
                    ray.hit[1] = (ray.hit[1] - D_00574F10[1]) / D_00574F20[1] - hl;
                    ray.hit[0] = (ray.hit[0] - D_00574F10[0]) / D_00574F20[0];
                    ray.hit[2] = (ray.hit[2] - D_00574F10[2]) / D_00574F20[2];
                    func_00162848(v0, pm, ray.hit);
                    o->xC |= 0x200000;
                } else {
                    func_00162848(v0, pm, pos);
                }
            } else {
                func_00162848(v0, pm, pos);
            }
            if ((f & 3) == 3) {
                s1 = ((f >> 18) & 0x200) | ((f >> 2) & 0x1FF);
                func_00162848(tgt, pm, D_00573F10[s1 - 1][3]);
                func_00162d00(v0, (s2 & 3) - 2, *lm, *lm1, tgt, o->x150[i].a[0] * bn[1].u.t[0], o->x150[i].a[0] * o->x150[i + 1].a[0] * bn[2].u.t[0], o->x150[i].r[0], o->x150[i + 1].r[0]);
            } else {
                func_00162d00(v0, (s2 & 3) - 2, *lm, *lm1, 0, o->x150[i].a[0] * bn[1].u.t[0], o->x150[i].a[0] * o->x150[i + 1].a[0] * bn[2].u.t[0], o->x150[i].r[0], o->x150[i + 1].r[0]);
            }
            trow = (*tm)[3];
            xs = o->x150[i].a;
            func_00267e90(sm[0], (*lm)[0], xs[0]);
            func_00267e90(sm[1], (*lm)[1], xs[1]);
            func_00267e90(sm[2], (*lm)[2], xs[2]);
            func_002675a8(sm[3], (*lm)[3]);
            func_00162c5c(o->x154[i], o->x154[bn->u.p.par & 0x3FF], sm);
            func_00162848(o->x154[i][3], o->x154[bn->u.p.par & 0x3FF], o->x150[i].t);
            o->x154[i][3][3] = 1.0f;
            func_001628a0(*tm, o->x154[i], o->x150[i].s);
            sceVu0UnitMatrix(sm);
            sm[0][0] = 1.0f / o->x150[i].a[0];
            sm[1][1] = 1.0f / o->x150[i].a[1];
            sm[2][2] = 1.0f / o->x150[i].a[2];
            func_00162c5c(sm, sm, *lm1);
            func_001627d0(o->x150[i + 1].s, o->x150[i].a, o->x150[i + 1].a);
            xs = o->x150[i + 1].s;
            func_00267e90(sm[0], sm[0], xs[0]);
            func_00267e90(sm[1], sm[1], xs[1]);
            func_00267e90(sm[2], sm[2], xs[2]);
            func_002675a8(sm[3], sm[3]);
            func_00162c5c(o->x154[i + 1], o->x154[i], sm);
            func_00162848(o->x154[i + 1][3], o->x154[i], bn[1].u.t);
            o->x154[i + 1][3][3] = 1.0f;
            func_001628a0(D_00351E10[i + 1], o->x154[i + 1], o->x150[i + 1].s);
            func_00162848(o->x154[i + 2][3], o->x154[i + 1], bn[2].u.t);
            o->x154[i + 2][3][3] = 1.0f;
            func_001625c8(o->x154[i], pm);
            func_00162c5c(*lm1, pm, o->x154[i + 1]);
            o->x150[i + 1].a[3] = o->x150[i + 1].r[0];
            i++;
            bn++;
            break;
        default:
            s1 = ((f >> 18) & 0x200) | ((f >> 2) & 0x1FF);
            s0 = ((f >> 19) & 0x200) | ((f >> 11) & 0x1FF);
            s2 = f >> 23;
            if ((s2 & 1) || s0 || (f & 0x01000003)) {
                k = bn->u.p.par & 0x3FF;
                if (k == 0x3FF) func_001625c8(D_00573F10[0], pm);
                else func_001625c8(o->x154[k], pm);
            }
            if (s2 & 1) {
                pp = pos;
                pos[0] = o->x154[i][3][0];
                pos[1] = o->x154[i][3][1];
                pos[3] = 1.0f;
                pos[2] = o->x154[i][3][2];
                func_00162848((*lm)[3], pm, pos);
            } else if (s0) {
                pp = pos;
                n = s0 - 1;
                pos[0] = D_00573F10[n][3][0];
                pos[1] = D_00573F10[n][3][1];
                pos[2] = D_00573F10[n][3][2];
                pos[3] = 1.0f;
                func_00162848((*lm)[3], pm, pp);
            } else {
                k = bn->u.p.par & 0x3FF;
                if (k == 0x3FF) {
                    pp = pos;
                    func_00162848(pos, D_00573F10[0], o->x150[i].t);
                } else {
                    pp = pos;
                    func_00162848(pos, o->x154[k], o->x150[i].t);
                }
                pos[3] = 1.0f;
            }
            switch ((s32)f & 3) {
            case 2:
                src = &D_00573F10[s1 - 1];
                { s32 r;
                for (r = 0; r < 3; r++) {
                    for (s0 = 0; s0 < 3; s0++) {
                        (*tm)[r][s0] = (*src)[r][s0];
                    }
                } }
                func_002673b8((*tm)[0], (*tm)[0]);
                trow = (*tm)[3];
                func_002673b8((*tm)[1], (*tm)[1]);
                func_002673b8((*tm)[2], (*tm)[2]);
                wm = &o->x154[i];
                xs = o->x150[i].s;
                func_00267e90((*wm)[0], (*tm)[0], xs[0]);
                func_00267e90((*wm)[1], (*tm)[1], xs[1]);
                func_00267e90((*wm)[2], (*tm)[2], xs[2]);
                func_002675a8((*wm)[3], trow);
                break;
            case 1:
                func_00162848(v0, pm, D_00573F10[s1 - 1][3]);
                if ((s2 & 1) || s0) {
                    func_00267530(d, v0, (*lm)[3]);
                } else {
                    func_00267530(d, v0, o->x150[i].t);
                    func_002675a8((*lm)[3], o->x150[i].t);
                }
                up[0] = 0.0f;
                up[1] = 1.0f;
                up[2] = 0.0f;
                (*lm)[2][3] = 0.0f;
                (*lm)[1][3] = 0.0f;
                trow = (*tm)[3];
                (*lm)[0][3] = 0.0f;
                func_002673b8((*lm)[0], d);
                func_00267370(cr, d, up);
                func_00267370((*lm)[1], cr, d);
                func_002673b8((*lm)[1], (*lm)[1]);
                func_00267370((*lm)[2], d, (*lm)[1]);
                func_002673b8((*lm)[2], (*lm)[2]);
                sceVu0UnitMatrix(rm);
                func_00267768(rm, rm, o->x150[i].r[0]);
                func_00162c5c(*lm, *lm, rm);
                func_00162c5c(*tm, *par, *lm);
                wm = &o->x154[i];
                xs = o->x150[i].s;
                func_00267e90((*wm)[0], (*tm)[0], xs[0]);
                func_00267e90((*wm)[1], (*tm)[1], xs[1]);
                func_00267e90((*wm)[2], (*tm)[2], xs[2]);
                func_002675a8((*wm)[3], trow);
                break;
            case 0:
                if ((f >> 24) & 1) {
                    func_00162cd0(o->x150[i].r, o->x150[i].t, *lm);
                    func_00162c5c(*tm, D_00573F10[0], *lm);
                } else {
                    if (!((f >> 25) & 1)) func_00162cd0(o->x150[i].r, o->x150[i].t, *lm);
                    func_00162c5c(*tm, *par, *lm);
                }
                xs = o->x150[i].s;
                trow = (*tm)[3];
                wm = &o->x154[i];
                func_00267e90((*wm)[0], (*tm)[0], xs[0]);
                func_00267e90((*wm)[1], (*tm)[1], xs[1]);
                func_00267e90((*wm)[2], (*tm)[2], xs[2]);
                func_002675a8((*wm)[3], trow);
                break;
            default:
                trow = (*tm)[3];
                break;
            }
            func_002675a8(o->x154[i][3], pp);
            if (f & 0x01000003) {
                func_00162c5c(*lm, pm, o->x154[j]);
                func_001628a0(*lm, *lm, d);
            }
            break;
        }
        trow[0] = 0.0f, trow[1] = 0.0f, trow[2] = 0.0f, trow[3] = 1.0f; /* vf0 */
        if (o->xC & 0xC) IK_163150(o, i);
    }
    if (tim) {
        kh1_ovr_ik_n[6 + ik_tk] += kh1_ovr_now_us() - ik_tt;
        if (kh1_ovr_ikpf == 2) { /* (the pass's plain bones' us and count, by its side of the A/B) */
            kh1_ovr_ik_n[pf ? 10 : 11] += kh1_ovr_ik_n[6] - ik_u0;
            kh1_ovr_ik_n[pf ? 12 : 13] += kh1_ovr_ik_n[0] - ik_p0;
            kh1_ovr_ik_n[pf ? 14 : 15]++;
        }
    }
}
#undef IK_SECT
#undef IK_163150

#ifndef KH1_VITA
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int ik_check = -1;
static u32 ik_checked, ik_differ, ik_skipped;
static void ik_report(void) {
    if (ik_check)
        printf("kh1-host: ikcheck: %u passes compared, %u differ, %u skipped (too large to keep)\n", ik_checked, ik_differ,
               ik_skipped);
    printf("kh1-host: ik (neon bit 10%s): %u of %u bones done as plain bones\n", OVR_ON(OVR_IK) ? "" : ", off",
           kh1_ovr_ik_plain, kh1_ovr_ik_bones);
}
/* what a pass writes: the model's bones' s, world and local matrices, D_00351E10's rows, the flags and xC (two more
 * rows than bones: the two-bone case writes i + 2); and, as host/ovr/motion.c's check (#225), the joints' matrices it
 * reads (D_00573F10: 64 rows before D_00574F10, as many as the joints when there are more, which then run on over
 * D_00574F10 / F20) and D_00574F10 / F20, so a write to them would show.  #236: 1,024 bones and 256 joints (it was 256
 * bones, and larger models were passed over without a word). */
#define IK_ROWS 1026
#define IK_JOINTS 256
typedef struct {
    u32 n, jr;
    IkXf x150[IK_ROWS];
    IkMtx x154[IK_ROWS], x158[IK_ROWS], t[IK_ROWS];
    IkMtx jm[IK_JOINTS];
    f32 f10[4], f20[4];
    u32 fl[IK_ROWS];
    s32 xC;
} IkSnap;
static IkSnap ik_in, ik_c;
static int ik_take(IkSnap *s, IkObj *o, IkAnim *an) {
    u32 n = (u32)(*o->mdl)->n + 2, nj = an->nj > 0 ? (u32)an->nj : 0;
    if (n > IK_ROWS || nj > IK_JOINTS) return 0;
    s->n = n;
    s->jr = nj > 64 ? nj : 64;
    memcpy(s->x150, o->x150, n * sizeof(IkXf));
    memcpy(s->x154, o->x154, n * 64);
    memcpy(s->x158, o->x158, n * 64);
    memcpy(s->t, D_00351E10, n * 64);
    memcpy(s->jm, D_00573F10, s->jr * 64);
    memcpy(s->f10, D_00574F10, 16);
    memcpy(s->f20, D_00574F20, 16);
    memcpy(s->fl, an->fl, n * 4);
    s->xC = o->xC;
    return 1;
}
/* the first part that differs, by name, or 0 */
static const char *ik_diff(const IkSnap *a, const IkSnap *b) {
    u32 n = a->n;
    if (n != b->n || a->jr != b->jr) return "count";
    if (a->xC != b->xC) return "xC";
    if (memcmp(a->x150, b->x150, n * sizeof(IkXf))) return "x150";
    if (memcmp(a->x154, b->x154, n * 64)) return "x154";
    if (memcmp(a->x158, b->x158, n * 64)) return "x158";
    if (memcmp(a->t, b->t, n * 64)) return "D_00351E10";
    if (memcmp(a->jm, b->jm, a->jr * 64)) return "D_00573F10";
    if (memcmp(a->f10, b->f10, 16)) return "D_00574F10";
    if (memcmp(a->f20, b->f20, 16)) return "D_00574F20";
    if (memcmp(a->fl, b->fl, n * 4)) return "flags";
    return 0;
}
static void ik_put(const IkSnap *s, IkObj *o, IkAnim *an) {
    memcpy(o->x150, s->x150, s->n * sizeof(IkXf));
    memcpy(o->x154, s->x154, s->n * 64);
    memcpy(o->x158, s->x158, s->n * 64);
    memcpy(D_00351E10, s->t, s->n * 64);
    memcpy(D_00573F10, s->jm, s->jr * 64);
    memcpy(D_00574F10, s->f10, 16);
    memcpy(D_00574F20, s->f20, 16);
    memcpy(an->fl, s->fl, s->n * 4);
    o->xC = s->xC;
}
#endif

void func_001636d0(IkObj *o, IkAnim *an) {
#ifndef KH1_VITA
    if (ik_check < 0) {
        const char *e = getenv("KH1_HOST_IKCHECK");
        ik_check = e && atoi(e);
        atexit(ik_report);
    }
    if (OVR_ON(OVR_IK)) kh1_ovr_cs_thread(); /* (#235: its P21 reaches forms.h's memo) */
    if (ik_check && OVR_ON(OVR_IK)) {
        IkSnap *got = &ik_c;
        const char *d;
        if (!ik_take(&ik_in, o, an)) {
            if (!ik_skipped++)
                printf("kh1-host: ikcheck: a pass too large to keep (model of %d bones, %d joints)\n", (*o->mdl)->n, an->nj);
            ik_form(o, an);
            return;
        }
        kh1c_func_001636d0(o, an);
        ik_take(got, o, an);
        ik_put(&ik_in, o, an);
        ik_form(o, an);
        ik_take(&ik_in, o, an); /* (ik_in now holds this form's results) */
        ik_checked++;
        d = ik_diff(&ik_in, got);
        if (d && ik_differ++ < 4)
            printf("kh1-host: ikcheck: a pass differs (model of %d bones, %d joints): %s\n", (*o->mdl)->n, an->nj, d);
        return;
    }
#endif
    OVR_DISPATCH(OVR_IK, ik_form(o, an), kh1c_func_001636d0(o, an));
}
