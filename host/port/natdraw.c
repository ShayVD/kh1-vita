/* The native renderer's CPU side (include/platform/natdraw.h, docs/native-renderer.md): a run's strips as GPU
 * triangles, and the run's matrices folded with the screen mapping.  Plain C with no libc but memcpy (the Vita
 * build compiles host/port/).  Not part of the PS2 build. */
#include "common.h"
#include "platform/natdraw.h"
#include "platform/natmap.h"
#pragma weak kh1_natmap_reserve /* (2026-11-13: a test without natmap.c reserves nothing) */
u32 kh1_natobj_reserve(u32 arena_bytes);
#pragma weak kh1_natobj_reserve /* (2026-11-13, natobj.h O4: the same for the objects' meshes) */
#include "platform/depth.h"

void *memcpy(void *, const void *, __SIZE_TYPE__);
void *memset(void *, int, __SIZE_TYPE__);
int memcmp(const void *, const void *, __SIZE_TYPE__);
void *malloc(__SIZE_TYPE__); /* (0.0.54: the indices' cached copy) */
void free(void *);

static f32 nf(u32 v) {
    union { u32 u; f32 f; } x;
    x.u = v;
    return x.f;
}

static void put(KH1GpuVert *o, const u32 *v, u32 add, u32 rgba, u32 f) {
    o->x = nf(v[0]);
    o->y = nf(v[1]);
    o->z = nf(v[2]);
    o->s = nf(v[4]);
    o->t = nf(v[5]);
    o->q = nf(v[6]);
    o->rgba[0] = (u8)rgba;
    o->rgba[1] = (u8)(rgba >> 8);
    o->rgba[2] = (u8)(rgba >> 16);
    o->rgba[3] = (u8)(rgba >> 24);
    o->f = (u8)f;
    o->pad[0] = (u8)(v[3] + add);
    o->pad[1] = o->pad[2] = 0;
}

/* 2026-11-13 (natobj.h, O4 step 2a): put for the objects' part meshes, which renumber the matrix index themselves */
void kh1_nat_put(KH1GpuVert *o, const u32 *v, u32 rgba, u32 f) { put(o, v, 0, rgba, f); }

/* 2026-11-01 (native-plan.md stage 1, the GPU thread's recording): each strip vertex goes to the GPU's form once
 * (put / put0 into sv) and its triangles are copies of those (32 bytes each), where it was converted again for each of
 * the up to 3 triangles it is in.  The same vertices out, in the same order.  kh1_nat_once 0 (config.txt recfast=0,
 * host KH1_HOST_RECFAST=0) converts per triangle as before */
int kh1_nat_once = 1;
#define SV_MAX 512
/* 2026-11-04 (pipes.c natinplace): the records are read where the game thread wrote them, from another core, so each
 * new cache line of them misses (the triangles' listing 109 -> 201 ms a fight window on the Vita once nothing copied
 * them first).  kh1_nat_prefetch 1 (the default; config natpf=0, host KH1_HOST_NATPF=0 to leave it out) asks for the
 * line PF_AHEAD bytes on as each vertex is converted, so it is there by the time the listing reaches it.  A hint only:
 * nothing read changes */
int kh1_nat_prefetch = 1;
#define PF_AHEAD 512
#define PF(p) do { if (kh1_nat_prefetch) __builtin_prefetch((const char *)(p) + PF_AHEAD); } while (0)
static KH1GpuVert sv[SV_MAX];

u32 kh1_nat_tris(const u32 *data, u32 nrec, u32 nmat, u32 rgba, u32 f, KH1GpuVert *out, u32 max, u32 *lost) {
    return kh1_nat_tris_at(data, nrec, nmat, 0, rgba, f, out, max, lost);
}
u32 kh1_nat_tris_at(const u32 *data, u32 nrec, u32 nmat, u32 add, u32 rgba, u32 f, KH1GpuVert *out, u32 max,
                    u32 *lost) {
    u32 r, j, n = 0;
    *lost = 0;
    for (r = 0; r < nrec; r++) {
        u32 nv = data[2], par = data[3], vc = par & KH1_NAT_VCOL; /* 0.0.34: P12's own colours */
        const u32 *v = data + 4;
        if (par & (KH1_NAT_SKIN | KH1_NAT_VB)) { /* 2026-11-01: kh1_nat_tris_skin's; 2026-11-02: a cached record's */
            data += KH1_NAT_REC_QW(data) * 4;
            continue;
        }
        if (kh1_nat_once && nv <= SV_MAX) {
            u32 bad = 0; /* bit k of the last 3: vertex j - 2 + k's matrix index past the run's */
            for (j = 0; j < nv; j++) {
                PF(v + j * 8);
                put(&sv[j], v + j * 8, add, vc ? v[j * 8 + 7] : rgba, f);
            }
            for (j = 0; j < nv; j++) {
                bad = (bad >> 1) | (v[j * 8 + 3] + add >= nmat) << 2;
                if (j < 2 || bad) continue;
                if (n + 3 > max) { (*lost)++; continue; }
                if ((par + j) & 1) {
                    out[n] = sv[j - 2];
                    out[n + 1] = sv[j - 1];
                } else {
                    out[n] = sv[j - 1];
                    out[n + 1] = sv[j - 2];
                }
                out[n + 2] = sv[j];
                n += 3;
            }
            data += 4 + nv * 8;
            continue;
        }
        for (j = 2; j < nv; j++) {
            const u32 *a = v + (j - 2) * 8, *b = v + (j - 1) * 8, *c = v + j * 8;
            if (a[3] + add >= nmat || b[3] + add >= nmat || c[3] + add >= nmat) continue;
            if (n + 3 > max) { (*lost)++; continue; }
            if ((par + j) & 1) { /* odd: kept as it is when its area >= 0 */
                put(&out[n], a, add, vc ? a[7] : rgba, f);
                put(&out[n + 1], b, add, vc ? b[7] : rgba, f);
            } else { /* even: P18's operands swapped, so its mirror */
                put(&out[n], b, add, vc ? b[7] : rgba, f);
                put(&out[n + 1], a, add, vc ? a[7] : rgba, f);
            }
            put(&out[n + 2], c, add, vc ? c[7] : rgba, f);
            n += 3;
        }
        data += 4 + nv * 8;
    }
    return n;
}

/* 2026-11-01: a KH1_NAT_SKIN record's vertex (natdraw.h) */
static void put_sk(KH1GpuVertSk *o, const u32 *v, u32 add, u32 rgba, u32 f, u32 lin) {
    o->x = nf(v[0]);
    o->y = nf(v[1]);
    o->z = nf(v[2]);
    o->w = nf(v[7]);
    o->s = nf(v[4]);
    o->t = nf(v[5]);
    o->q = nf(v[6]);
    o->rgba[0] = (u8)rgba;
    o->rgba[1] = (u8)(rgba >> 8);
    o->rgba[2] = (u8)(rgba >> 16);
    o->rgba[3] = (u8)(rgba >> 24);
    o->f = (u8)f;
    o->mi = (u8)((v[3] + add) | lin);
    o->mi2 = (u8)((v[3] + add) >> 16);
    o->pad = 0;
    o->x2 = nf(v[8]);
    o->y2 = nf(v[9]);
    o->z2 = nf(v[10]);
    o->w2 = nf(v[11]);
}

u32 kh1_nat_tris_skin(const u32 *data, u32 nrec, u32 nmat, u32 rgba, u32 f, u32 lin, KH1GpuVertSk *out, u32 max, u32 *lost) {
    return kh1_nat_tris_skin_at(data, nrec, nmat, 0, rgba, f, lin, out, max, lost);
}
u32 kh1_nat_tris_skin_at(const u32 *data, u32 nrec, u32 nmat, u32 add, u32 rgba, u32 f, u32 lin, KH1GpuVertSk *out,
                         u32 max, u32 *lost) {
    u32 r, j, n = 0;
    *lost = 0;
    for (r = 0; r < nrec; r++) {
        u32 nv = data[2], par = data[3] & 0xFFFF, vq = data[3] & KH1_NAT_SKIN ? 12 : 8;
        const u32 *v = data + 4;
        if (data[3] & KH1_NAT_VB) { /* 2026-11-02: a cached record (natvb) */
            data += KH1_NAT_REC_QW(data) * 4;
            continue;
        }
        for (j = 2; j < nv; j++) {
            const u32 *a = v + (j - 2) * vq, *b = v + (j - 1) * vq, *c = v + j * vq;
            u32 wa = a[3] + add, wb = b[3] + add, wc = c[3] + add;
            PF(c);
            if (vq != 12 || (wa & 0xFFFF) >= nmat || (wb & 0xFFFF) >= nmat || (wc & 0xFFFF) >= nmat || wa >> 16 >= nmat ||
                wb >> 16 >= nmat || wc >> 16 >= nmat)
                continue;
            if (n + 3 > max) { (*lost)++; continue; }
            if ((par + j) & 1) {
                put_sk(&out[n], a, add, rgba, f, lin);
                put_sk(&out[n + 1], b, add, rgba, f, lin);
            } else {
                put_sk(&out[n], b, add, rgba, f, lin);
                put_sk(&out[n + 1], a, add, rgba, f, lin);
            }
            put_sk(&out[n + 2], c, add, rgba, f, lin);
            n += 3;
        }
        data += 4 + nv * vq;
    }
    return n;
}

/* 2026-11-15 (natdraw.h KH1_NAT_FLIFT, docs/di-decal-lift.md): the near-plane fans of an overlay drawn a fraction k of
 * their distance nearer the eye.  The folded matrix gives clip z = A w + B along any ray (depth z / w = A + B / w, the
 * GS's Z scaled: larger is nearer), A the z row's part along the w row.  A point at w (1 - k) on the same ray has the
 * depth A + B / (w (1 - k)), to first order (z + k (z - A w)) / w: the z row plus k times its part across the w row,
 * with x, y and w as they are.  The raise is k B, the same at every vertex, so a fan is raised evenly from its points
 * on the near plane (which the GPU then clips at z = w: the part within k of the plane's distance) to its far ones */
f32 kh1_nat_lift_k = 1.0f / (f32)(1u << KH1_NAT_LIFT_DEF);
int kh1_nat_lift_top;
u32 kh1_nat_lift_put;
f32 kh1_nat_lift_ab[2];
void kh1_nat_lift_set(int n) {
    kh1_nat_lift_top = n < 0;
    kh1_nat_lift_k = n <= 0 ? 0.0f : 1.0f / (f32)(1u << (n == 1 ? KH1_NAT_LIFT_DEF : n > 30 ? 30 : n));
}
void kh1_nat_lift_mat(const f32 *m, f32 *out) {
    f32 ww = (m[12] * m[12] + m[13] * m[13]) + m[14] * m[14], a;
    u32 k;
    for (k = 0; k < 16; k++) out[k] = m[k];
    if (!(ww > 0.0f)) return; /* no perspective: nothing to move along */
    a = ((m[8] * m[12] + m[9] * m[13]) + m[10] * m[14]) / ww;
    kh1_nat_lift_ab[0] = a;
    kh1_nat_lift_ab[1] = m[11] - a * m[15];
    for (k = 0; k < 4; k++) out[8 + k] = m[8 + k] + kh1_nat_lift_k * (m[8 + k] - a * m[12 + k]);
}

/* P0's vertex: (x, y, z, flags), (s, t, 1, rgba); with f KH1_NAT_FOGV (P2 / P3) (s, t, F, rgba) */
static void put0(KH1GpuVert *o, const u32 *v, u32 f) {
    u32 top = 0;
    o->x = nf(v[0]);
    o->y = nf(v[1]);
    o->z = nf(v[2]);
    o->s = nf(v[4]);
    o->t = nf(v[5]);
    if (f & KH1_NAT_FOGV) {
        o->q = 1.0f;
        if (f & KH1_NAT_LIFTOK && v[6] & KH1_NAT_FLIFT) { /* 2026-11-15 (natp23lift): the lifted matrix, or the top */
            top = kh1_nat_lift_top ? KH1_NAT_MI_TOP : f >> 16 & 31;
            kh1_nat_lift_put++;
        }
        f = v[6];
        top |= f & KH1_NAT_FTOP ? KH1_NAT_MI_TOP : 0;
    } else
        o->q = nf(v[6]);
    o->rgba[0] = (u8)v[7];
    o->rgba[1] = (u8)(v[7] >> 8);
    o->rgba[2] = (u8)(v[7] >> 16);
    o->rgba[3] = (u8)(v[7] >> 24);
    o->f = (u8)f;
    /* matrix 0, z not clamped (shadergen.c: the GPU clips it at P0's near and far planes); 2026-11-12 (natp23far): a P2
     * / P3 vertex past the far plane whose Z the GS clamps, at the largest depth */
    o->pad[0] = (u8)(0x80 | top);
    o->pad[1] = o->pad[2] = 0;
}
/* 2026-10-31: P0's records (natdraw.h): the triangle ending at vertex j is drawn when its flag word's low half is
 * not 0; with bit 0x20 (the Z sign flag of P0's cross product times the flag as a float) it is dropped when the
 * product is negative.  P0's product is -cross(p1 - p0, p2 - p0) in screen space (y down), so with a positive flag
 * the triangle is kept when that cross is <= 0 (listed with its first two vertices swapped, to the one winding rule
 * the cull mode keeps), with a negative flag when >= 0 (as it is).  Without 0x20 (0x02: only a zero product, a
 * triangle with no area, which draws nothing anyway) it is not culled.  culled 1 lists the first kind, 0 the
 * second */
u32 kh1_nat_tris0(const u32 *data, u32 nrec, u32 f, int culled, KH1GpuVert *out, u32 max, u32 *lost) {
    u32 r, j, n = 0;
    *lost = 0;
    for (r = 0; r < nrec; r++) {
        u32 nv = data[2];
        const u32 *v = data + 4;
        if (data[3] & KH1_NAT_VB) { /* 2026-11-06: a cached batch's stub (natvbmap): pipes.c draws it from GPU memory */
            data += KH1_NAT_REC_QW(data) * 4;
            continue;
        }
        if (kh1_nat_once && nv <= SV_MAX) { /* each vertex converted once (kh1_nat_tris), only those a triangle uses */
            u32 done = 0; /* sv holds vertices 0 .. done - 1 */
            PF(v);
            PF(v + 8);
            for (j = 2; j < nv; j++) {
                u32 fl;
                PF(v + j * 8);
                fl = v[j * 8 + 3] & 0xFFFF;
                if (!fl || ((fl & 0x20) != 0) != (culled != 0)) continue;
                if (n + 3 > max) { (*lost)++; continue; }
                if (done < j - 2) done = j - 2;
                for (; done <= j; done++) put0(&sv[done], v + done * 8, f);
                if (culled && !(v[j * 8 + 3] >> 31)) {
                    out[n] = sv[j - 1];
                    out[n + 1] = sv[j - 2];
                } else {
                    out[n] = sv[j - 2];
                    out[n + 1] = sv[j - 1];
                }
                out[n + 2] = sv[j];
                n += 3;
            }
            data += 4 + nv * 8;
            continue;
        }
        for (j = 2; j < nv; j++) {
            const u32 *a = v + (j - 2) * 8, *b = v + (j - 1) * 8, *c = v + j * 8;
            u32 fl = c[3] & 0xFFFF;
            if (!fl || ((fl & 0x20) != 0) != (culled != 0)) continue;
            if (n + 3 > max) { (*lost)++; continue; }
            if (culled && !(c[3] >> 31)) {
                put0(&out[n], b, f);
                put0(&out[n + 1], a, f);
            } else {
                put0(&out[n], a, f);
                put0(&out[n + 1], b, f);
            }
            put0(&out[n + 2], c, f);
            n += 3;
        }
        data += 4 + nv * 8;
    }
    return n;
}

/* 2026-11-14 (natfold; docs/native-plan.md "The GPU thread's recording in Traverse Town"; config.txt natfold=, host
 * KH1_HOST_NATFOLD).  Every native draw's matrices are folded with the pass's mapping on the GPU thread, one float at a
 * time through a 4 x 4 array on the stack (Traverse Town's busier view: the matrices' fold 101 ms of a 2 s window on the
 * Vita).  With NEON a matrix is four loads, a transpose, five multiplies (two of them accumulating) and four stores.
 * The products and sums are the scalar form's, each rounded once in the same order (VFPv3 and NEON on the A9 have no
 * fused multiply-add), so the folded matrix is the same bits; NEON flushes denormals to zero where the scalar form
 * keeps them, which only a matrix with elements under 1.2e-38 would show.  0: the scalar form, as before; 2: check
 * mode, both forms and the bytes compared (kh1_nat_fold_bad), the scalar form's kept.  Builds without NEON (the host's)
 * have the scalar form only.  kh1_nat_fold_n counts the matrices folded */
int kh1_nat_foldfast = 1;
u32 kh1_nat_fold_n, kh1_nat_fold_bad;
static void fold_c(f32 ax, f32 ay, f32 bx, f32 by, f32 kz, const u32 *mats, u32 nmat, f32 *out) {
    u32 i, k;
    for (i = 0; i < nmat; i++, mats += 16, out += 16) {
        f32 row[4][4];
        for (k = 0; k < 4; k++) { /* M's rows from its columns */
            row[0][k] = nf(mats[k * 4]);
            row[1][k] = nf(mats[k * 4 + 1]);
            row[2][k] = nf(mats[k * 4 + 2]);
            row[3][k] = nf(mats[k * 4 + 3]);
        }
        for (k = 0; k < 4; k++) {
            out[k] = ax * row[0][k] + bx * row[3][k];
            out[4 + k] = ay * row[1][k] + by * row[3][k];
            out[8 + k] = kz * row[2][k];
            out[12 + k] = row[3][k];
        }
    }
}
#if defined(__ARM_NEON)
#include <arm_neon.h>
static void fold_neon(f32 ax, f32 ay, f32 bx, f32 by, f32 kz, const u32 *mats, u32 nmat, f32 *out) {
    u32 i;
    for (i = 0; i < nmat; i++, mats += 16, out += 16) {
        float32x4_t c0 = vreinterpretq_f32_u32(vld1q_u32(mats)), c1 = vreinterpretq_f32_u32(vld1q_u32(mats + 4));
        float32x4_t c2 = vreinterpretq_f32_u32(vld1q_u32(mats + 8)), c3 = vreinterpretq_f32_u32(vld1q_u32(mats + 12));
        float32x4x2_t t01 = vtrnq_f32(c0, c1), t23 = vtrnq_f32(c2, c3); /* M's rows from its columns */
        float32x4_t r0 = vcombine_f32(vget_low_f32(t01.val[0]), vget_low_f32(t23.val[0]));
        float32x4_t r1 = vcombine_f32(vget_low_f32(t01.val[1]), vget_low_f32(t23.val[1]));
        float32x4_t r2 = vcombine_f32(vget_high_f32(t01.val[0]), vget_high_f32(t23.val[0]));
        float32x4_t r3 = vcombine_f32(vget_high_f32(t01.val[1]), vget_high_f32(t23.val[1]));
        vst1q_f32(out, vmlaq_n_f32(vmulq_n_f32(r0, ax), r3, bx));
        vst1q_f32(out + 4, vmlaq_n_f32(vmulq_n_f32(r1, ay), r3, by));
        vst1q_f32(out + 8, vmulq_n_f32(r2, kz));
        vst1q_f32(out + 12, r3);
    }
}
#endif
/* 2026-12-18 (rbfold; docs/native-rb.md "The matrices' fold once a mapping, its rows fetched ahead"; config rbfold=,
 * host KH1_HOST_RBFOLD).  The recording of renderer B's ops (0.4.31-0.4.41 logs, [RB] "recording of natobj's ops") gives
 * the matrices' fold ~120-150 ms of a 2 s window at the island's horizon, ~20 us an op, where the GPU thread's
 * recording sits on core 3 all the window (recthread=1).  Before recthread (0.4.3-0.4.11, core 2) it was ~0.6 us a
 * matrix, ~260 cycles of the A9 for a NEON fold of ~30: the rest is the wait for the matrices' lines, written by the
 * game thread on another core (rbpay / rbcms read them where they are).  1 (the default): the mapping's five
 * coefficients are computed once for each distinct pass, X shift and Z format (the same expressions in the same order,
 * so the same bits: the key holds every input, floats by their bits) and kept while they stand, and the rows are
 * fetched ahead (PLD) a few matrices before the fold reads them (pipes.c also fetches an op's matrices and records
 * as it starts).  0: as before.  2: check mode, the coefficients computed again for every call and compared with the
 * kept ones (kh1_nat_rbfold_n[3] the differing), the call's own used.  Only the recording thread folds.  Counted:
 * [0] calls on kept coefficients, [1] coefficients computed for a new key, [2] compared, [3] differing */
int kh1_nat_rbfold = 1;
u32 kh1_nat_rbfold_n[4];
typedef struct {
    u32 w, h, scale, ox, oy; /* (the floats by their bits) */
    s32 ofx, ofy, xs;
    u32 zf;
    f32 ax, ay, bx, by, kz;
    int ok;
} FoldCtx;
static FoldCtx fold_ctx;
static u32 fbits(f32 f) {
    u32 b;
    memcpy(&b, &f, 4);
    return b;
}
static void fold_coef(const KH1RenderPass *p, u32 zbuf_lo, s32 xshift16, FoldCtx *c) {
    /* vertex.h's x: ((X - OFX + 8) / 16 + ox) x scale with X = 16 x gx (+ the shift), then x 2 / w - 1 */
    c->ax = p->w ? 2.0f * p->scale / (f32)p->w : 0.0f;
    c->ay = p->h ? 2.0f * p->scale / (f32)p->h : 0.0f;
    c->bx = c->ax * (((f32)(8 + xshift16 - p->ofx)) / 16.0f + p->ox) - 1.0f;
    c->by = c->ay * (((f32)(8 - p->ofy)) / 16.0f + p->oy) - 1.0f;
    c->kz = kh1_depth_f32(1, 0x30 | (zbuf_lo >> 24 & 15)); /* Z x 2^-bits */
}
static const FoldCtx *fold_get(const KH1RenderPass *p, u32 zbuf_lo, s32 xshift16) {
    FoldCtx *c = &fold_ctx;
    u32 zf = zbuf_lo >> 24 & 15;
    if (c->ok && c->w == p->w && c->h == p->h && c->scale == fbits(p->scale) && c->ox == fbits(p->ox) &&
        c->oy == fbits(p->oy) && c->ofx == p->ofx && c->ofy == p->ofy && c->xs == xshift16 && c->zf == zf) {
        kh1_nat_rbfold_n[0]++;
        if (kh1_nat_rbfold == 2) {
            FoldCtx t;
            fold_coef(p, zbuf_lo, xshift16, &t);
            kh1_nat_rbfold_n[2]++;
            if (fbits(t.ax) != fbits(c->ax) || fbits(t.ay) != fbits(c->ay) || fbits(t.bx) != fbits(c->bx) ||
                fbits(t.by) != fbits(c->by) || fbits(t.kz) != fbits(c->kz)) {
                kh1_nat_rbfold_n[3]++;
                *c = t; /* (the call's own: the key is refreshed below) */
                goto key;
            }
        }
        return c;
    }
    kh1_nat_rbfold_n[1]++;
    fold_coef(p, zbuf_lo, xshift16, c);
key:
    c->w = p->w, c->h = p->h, c->scale = fbits(p->scale), c->ox = fbits(p->ox), c->oy = fbits(p->oy);
    c->ofx = p->ofx, c->ofy = p->ofy, c->xs = xshift16, c->zf = zf;
    c->ok = 1;
    return c;
}
/* rbfold: the rows of matrices [i + 3] fetched ahead while matrix i is folded (two 32-byte lines a matrix) */
#define FOLD_AHEAD 3u
#if defined(__ARM_NEON)
static void fold_neon_pld(f32 ax, f32 ay, f32 bx, f32 by, f32 kz, const u32 *mats, u32 nmat, f32 *out) {
    u32 i;
    for (i = 0; i < nmat; i++, mats += 16, out += 16) {
        float32x4_t c0, c1, c2, c3, r0, r1, r2, r3;
        float32x4x2_t t01, t23;
        if (i + FOLD_AHEAD < nmat) {
            __builtin_prefetch(mats + FOLD_AHEAD * 16);
            __builtin_prefetch(mats + FOLD_AHEAD * 16 + 8);
        }
        c0 = vreinterpretq_f32_u32(vld1q_u32(mats)), c1 = vreinterpretq_f32_u32(vld1q_u32(mats + 4));
        c2 = vreinterpretq_f32_u32(vld1q_u32(mats + 8)), c3 = vreinterpretq_f32_u32(vld1q_u32(mats + 12));
        t01 = vtrnq_f32(c0, c1), t23 = vtrnq_f32(c2, c3); /* M's rows from its columns (fold_neon's) */
        r0 = vcombine_f32(vget_low_f32(t01.val[0]), vget_low_f32(t23.val[0]));
        r1 = vcombine_f32(vget_low_f32(t01.val[1]), vget_low_f32(t23.val[1]));
        r2 = vcombine_f32(vget_high_f32(t01.val[0]), vget_high_f32(t23.val[0]));
        r3 = vcombine_f32(vget_high_f32(t01.val[1]), vget_high_f32(t23.val[1]));
        vst1q_f32(out, vmlaq_n_f32(vmulq_n_f32(r0, ax), r3, bx));
        vst1q_f32(out + 4, vmlaq_n_f32(vmulq_n_f32(r1, ay), r3, by));
        vst1q_f32(out + 8, vmulq_n_f32(r2, kz));
        vst1q_f32(out + 12, r3);
    }
}
#endif
/* the first matrices' lines fetched (pipes.c, as an op starts: its matrices are read a little later) */
void kh1_nat_fold_ahead(const u32 *mats, u32 nmat) {
    u32 i;
    if (kh1_nat_rbfold != 1 || !mats) return;
    if (nmat > FOLD_AHEAD) nmat = FOLD_AHEAD;
    for (i = 0; i < nmat; i++) {
        __builtin_prefetch(mats + i * 16);
        __builtin_prefetch(mats + i * 16 + 8);
    }
}
static void fold_old(const KH1RenderPass *p, u32 zbuf_lo, s32 xshift16, const u32 *mats, u32 nmat, f32 *out) {
    /* vertex.h's x: ((X - OFX + 8) / 16 + ox) x scale with X = 16 x gx (+ the shift), then x 2 / w - 1 */
    f32 ax = p->w ? 2.0f * p->scale / (f32)p->w : 0.0f, ay = p->h ? 2.0f * p->scale / (f32)p->h : 0.0f;
    f32 bx = ax * (((f32)(8 + xshift16 - p->ofx)) / 16.0f + p->ox) - 1.0f;
    f32 by = ay * (((f32)(8 - p->ofy)) / 16.0f + p->oy) - 1.0f;
    f32 kz = kh1_depth_f32(1, 0x30 | (zbuf_lo >> 24 & 15)); /* Z x 2^-bits */
#if defined(__ARM_NEON)
    if (kh1_nat_foldfast == 1) {
        fold_neon(ax, ay, bx, by, kz, mats, nmat, out);
        return;
    }
    if (kh1_nat_foldfast == 2 && nmat <= KH1_NAT_MATS) {
        f32 t[KH1_NAT_MATS * 16];
        fold_neon(ax, ay, bx, by, kz, mats, nmat, t);
        fold_c(ax, ay, bx, by, kz, mats, nmat, out);
        if (memcmp(t, out, nmat * 64)) kh1_nat_fold_bad++;
        return;
    }
#endif
    fold_c(ax, ay, bx, by, kz, mats, nmat, out);
}
void kh1_nat_fold(const KH1RenderPass *p, u32 zbuf_lo, s32 xshift16, const u32 *mats, u32 nmat, f32 *out) {
    const FoldCtx *c;
    kh1_nat_fold_n += nmat;
    if (kh1_nat_rbfold != 1 && kh1_nat_rbfold != 2) {
        fold_old(p, zbuf_lo, xshift16, mats, nmat, out);
        return;
    }
    c = fold_get(p, zbuf_lo, xshift16);
#if defined(__ARM_NEON)
    if (kh1_nat_foldfast == 1) {
        if (kh1_nat_rbfold == 1) fold_neon_pld(c->ax, c->ay, c->bx, c->by, c->kz, mats, nmat, out);
        else fold_neon(c->ax, c->ay, c->bx, c->by, c->kz, mats, nmat, out);
        return;
    }
    if (kh1_nat_foldfast == 2 && nmat <= KH1_NAT_MATS) {
        f32 t[KH1_NAT_MATS * 16];
        fold_neon(c->ax, c->ay, c->bx, c->by, c->kz, mats, nmat, t);
        fold_c(c->ax, c->ay, c->bx, c->by, c->kz, mats, nmat, out);
        if (memcmp(t, out, nmat * 64)) kh1_nat_fold_bad++;
        return;
    }
#endif
    fold_c(c->ax, c->ay, c->bx, c->by, c->kz, mats, nmat, out);
}

/* 2026-11-17 (docs/native-b3870.md G3b): KH1_NAT_PPP_PROG's rows: the payload's as they are (bits), then the pass's
 * part as kh1_nat_fold's mapping: row 9's w the depth factor (Z x 2^-bits, as kh1_nat_fold's), row 13 (ax, ay, bx, by) */
void kh1_nat_fold_ppp(const KH1RenderPass *p, u32 zbuf_lo, s32 xshift16, const u32 *mats, u32 nmat, f32 *out) {
    f32 ax = p->w ? 2.0f * p->scale / (f32)p->w : 0.0f, ay = p->h ? 2.0f * p->scale / (f32)p->h : 0.0f;
    f32 bx = ax * (((f32)(8 + xshift16 - p->ofx)) / 16.0f + p->ox) - 1.0f;
    f32 by = ay * (((f32)(8 - p->ofy)) / 16.0f + p->oy) - 1.0f;
    f32 kz = kh1_depth_f32(1, 0x30 | (zbuf_lo >> 24 & 15));
    memcpy(out, mats, nmat * 64);
    if (nmat < 4) return;
    /* (0.0.180 on the Vita, b3870gpuz's three runs: x 16 drew the effects over nearer scenery, 0 hid them; Z x 2^-bits,
     * the other native draws' scale, sits them where the PS2 path does) */
    out[9 * 4 + 3] = kz;
    out[13 * 4] = ax, out[13 * 4 + 1] = ay, out[13 * 4 + 2] = bx, out[13 * 4 + 3] = by;
}

void kh1_nat_ref_xyz(const u32 *m, const f32 *pos, f32 out[3]) {
    f32 c[4];
    u32 k;
    for (k = 0; k < 4; k++) c[k] = nf(m[k]) * pos[0] + nf(m[4 + k]) * pos[1] + nf(m[8 + k]) * pos[2] + nf(m[12 + k]);
    out[0] = c[0] / c[3];
    out[1] = c[1] / c[3];
    out[2] = c[2] / c[3];
}


/* ------------------------------------------------------------------------------------------------------------------
 * 2026-11-02: natvb, renderer B's vertices cached by the records' address (natdraw.h).  Everything below but
 * kh1_natvb_publish runs on the game thread.  The entries' GPU data (vertices, then indices) and their CPU data (the
 * stub records a hit sends, the matrix plan) are each a ring in allocation order: the oldest entry goes first, and only
 * once the GPU has read the last record that names it (its seq <= kh1_natvb_done); an entry still in flight is dropped
 * from the lookup instead (no more hits, so its seq stops growing) and the allocation fails for now.  The default is 2
 * (2026-11-02 Vita A/B: hashing every word cost as much as the parse it saves; one qword in 8 halves P18 / P11). */
int kh1_natvb = 2;
u8 *kh1_natvb_mem;
u32 kh1_natvb_bytes;
volatile u32 kh1_natvb_done;
int kh1_natvb_fenced;
u32 kh1_natvb_seq;
u32 kh1_natvb_hits, kh1_natvb_miss, kh1_natvb_made, kh1_natvb_stale, kh1_natvb_evict, kh1_natvb_noroom, kh1_natvb_bad,
    kh1_natvb_big;

void kh1_natvb_publish(u32 seq) {
    if ((s32)(seq - kh1_natvb_done) > 0) {
        __sync_synchronize(); /* the GPU's reads before the number */
        kh1_natvb_done = seq;
    }
}

/* #247: the GPU's done count as the test of seq should see it (the host's threaded runs).  On the Vita it is the GPU's
 * progress.  On the host with the frame's GPU work on its own thread (KH1_HOST_GPUQ=1) the number is published by that
 * thread, so a test made by the game thread raced it and the allocator's answers (and natobj's reserve reset) varied
 * from run to run, as natmap's did (#238, natmap.c nm_behind).  When seq is not yet done and the host has set
 * kh1_natvb_gpu_sync (host/null/main.c host_natsync, KH1_HOST_NATSYNC, on by default), it is called (the queues behind
 * the game thread emptied: every frame ended so far has published its number, as with no threads) and the number read
 * again.  The Vita leaves it 0: the number as before.  (Its own pointer, not natmap's: natdraw.c's tests link without
 * natmap.c) */
void (*kh1_natvb_gpu_sync)(void);
u32 kh1_natvb_syncs, kh1_natvb_sync_behind; /* (the host's waits; those still behind after: seq in a frame not ended) */
u32 kh1_natvb_done_for(u32 seq) {
    u32 done = kh1_natvb_done;
    __sync_synchronize();
    if ((s32)(seq - done) <= 0 || !kh1_natvb_gpu_sync) return done;
    kh1_natvb_syncs++;
    kh1_natvb_gpu_sync();
    done = kh1_natvb_done;
    __sync_synchronize();
    if ((s32)(seq - done) > 0) kh1_natvb_sync_behind++;
    return done;
}

#define VB_ENTRIES 12288 /* 2026-11-06: 4096 before natvbmap (the map's batches: ~600 a Dive picture); 0.0.45: 8192 was full in the
                         * 0.0.44 log's Destiny Islands (8192 of 8192, ~160 dropped a window) before natvb3's P2 / P3 entries */
#define VB_BUCKETS 8192
/* 0.0.31: the second sighting's candidates, a set of 4 ways a key (was one slot a key, 1,024 of them: two runs whose
 * keys share a slot overwrote each other every frame and neither was ever learned; the 0.0.30 Vita log had ~2,300-2,900
 * of dh00_03's map batches a 2 s window missing that way, every frame the same ones) */
#define VB_CSETS 2048u
#define VB_CWAYS 4u
#define VB_CPU_QW (256u * 1024) /* 4 MiB of stub records and plans.  0.0.37: 2 MiB was the limit in the 0.0.36 log (every
                                 * failed allocation lacked CPU room, at 7.5-11.5 of the 16 MiB of GPU room in use; the
                                 * Dive event eventse/dh_003 ~7,000 misses a window, none made); 2 MiB served ~7.5 */
#define VB_MAX_V 1024           /* strip vertices an entry holds (a run is at most VU1's 1024 qwords) */
#define VB_MAX_I 3072

struct KH1NatVb {
    const u32 *src;
    u32 lim, prog, rgba, f, flags;
    u32 hf[2], hs[2];            /* the hashes: every word but the matrices', and one qword in 8 */
    u32 nrec, nmat, mbody;
    u32 home;                    /* the vertices' matrix indices are the run's plus this (natdraw.h KH1_NAT_VB_HOME) */
    s32 last[3];
    u32 gpu_off, gpu_len, cpu_off, cpu_len; /* (the lengths take a wrapped ring's skipped end too) */
    u32 gpu_own; /* (#505) its own bytes at gpu_off, without that end */
    u32 seq;                     /* the last hand-over that named it */
    s32 next;                    /* the bucket's chain, -1 the end */
    u8 live, inmap;
    u8 sk;                       /* 2026-11-07: the vertices' form (natdraw.h KH1_NAT_VB_SK): KH1GpuVert, Sk, Sk4 */
    KH1GpuVert *v;               /* nv vertices, then the indices (2026-11-07: of the form's size) */
    u16 *ix;
    u32 nv, ni;
    u32 (*stub)[4];              /* nrec x 2 qwords */
    s16 *msrc;                   /* nmat */
    /* 2026-11-06 (P13, kh1_natvb_learn13): the matrix records' bodies the hash skips (P18 / P11 / P10: msrc), and P13's
     * registers after the run */
    s16 *skip;
    u32 nskip;
    s32 x13[KH1_NATVB_X13];
    /* 2026-11-06 (natvbmap): a P0 / P4 entry's own key (src is w[1], lim the vertex count, prog 0x100 | the program,
     * rgba a hash of sc, flags fmt) */
    const u32 *w4[4];
    u32 sc[4];
    f32 box[6]; /* 0.0.45 (natvb3): a P2 / P3 entry's positions' bounds (min x y z, max x y z); 2026-11-10: P0 / P4's too */
    u32 gen;    /* 0.0.51: its allocation's number (never 0): a pointer kept elsewhere is this entry while it matches */
    /* 2026-11-12 (natgummivb): a Gummi batch's items, kicks' qwords and colour blocks' sources (in the CPU ring) */
    u32 gnitem, gncb, gh[2];
    const u32 *gitem, *gblk;
    const u32 (*gkq)[4];
    u8 gmove; /* #207 (gumhome): a chain from this Gummi entry had a hit out of reach: its next chain from a home-0 copy */
};
static u32 vb_gen; /* 0.0.51: the last allocation's number */
/* #230 (vu1.c natp13tpl): entries that left the lookup (vb_unmap) and resets; while it stands still, every entry that
 * was live and findable still is, with its allocation number (an entry is freed or its slot reused only after it
 * leaves the lookup), so kh1_natvb0_pinned would say yes for each */
u32 kh1_natvb_unpins;
static KH1NatVb vbe[VB_ENTRIES];
static s32 vb_bucket[VB_BUCKETS];
static u32 vb_head_e, vb_n;              /* the ring of entries: the oldest at vb_head_e, vb_n of them */
static u32 vb_cand[VB_CSETS][VB_CWAYS];
static u8 vb_cnext[VB_CSETS];
/* 1 when v (a candidate's key and hash, never 0) was seen before under key, which then forgets it; else it is kept (a
 * free way first, then the set's ways in turn) and 0 */
static int vb_seen(u32 key, u32 v) {
    u32 *s = vb_cand[key & (VB_CSETS - 1)], k;
    if (!v) v = 1;
    for (k = 0; k < VB_CWAYS; k++)
        if (s[k] == v) {
            s[k] = 0;
            return 1;
        }
    for (k = 0; k < VB_CWAYS; k++)
        if (!s[k]) {
            s[k] = v;
            return 0;
        }
    s[vb_cnext[key & (VB_CSETS - 1)]++ & (VB_CWAYS - 1)] = v;
    return 0;
}
static u32 vb_cpu[VB_CPU_QW][4];
typedef struct { u32 size, head, tail, used; } VbRing;
static VbRing vr_gpu, vr_cpu;
static int vb_ready;
static u32 vb_scout, vb_sg; /* natvbahead: the entries from the head already out of the lookup, and their GPU bytes */
static u32 vb_hold_done; /* natvbhot: the GPU's done count at the guard's last answer, */
static int vb_hold;      /* and the answer: 0 none yet, 1 hold, 2 take the margin */
static u8 *vb_mem_was;

u32 kh1_natvb_used(void) { return vr_gpu.used; }
u32 kh1_natvb_cpu_used(void) { return vr_cpu.used * 16; }
u32 kh1_natvb_entries(void) { return vb_n; }
u32 kh1_natvb_cpu_cap(void) { return VB_CPU_QW * 16; }
u32 kh1_natvb_entries_cap(void) { return VB_ENTRIES; }
u32 kh1_natvb_ring_bytes(void) { return vr_gpu.size; }
/* 0.0.36: what each failed allocation lacked (several may count): GPU room, CPU room, an entry; and the oldest entry
 * still in flight (it blocks the rings: they free in order) */
u32 kh1_natvb_noroom_why[4];

static u32 vb_key(const u32 *src, u32 lim, u32 prog, u32 rgba, u32 f, u32 flags) {
    u32 h = (u32)(unsigned long)src * 0x9E3779B1u;
    h ^= (lim * 0x85EBCA6Bu) ^ (prog << 24) ^ flags;
    h = (h ^ (h >> 15)) * 0x2C1B3C6Du;
    h ^= rgba * 0x27D4EB2Fu ^ f * 0x165667B1u;
    return h ^ (h >> 13);
}

int kh1_natvb_home = 1;
u32 kh1_nat_mats = KH1_NAT_MATS; /* (natdraw.h: the A/B limit, 2026-11-16) */
void kh1_nat_mats_set(int n) { kh1_nat_mats = n < 4 ? 4u : n > KH1_NAT_MATS ? KH1_NAT_MATS : (u32)n; }
static u32 vb_home_next; /* the next entry's home: right after the last entry's matrices */

/* 0.0.54 (docs/native-plan.md "Step 4, first: the joins' indices from a cached copy"; config natvbixm=): the GPU thread's
 * joins (cmdbuf.c vb_join) read every joined run's indices to write the joined draw's 32-bit ones, and natvb's memory is
 * uncached for the CPU: 43,000 joins a Destiny Islands landscape window cost ~405 ms of that thread.  A copy of the
 * arena's index bytes in cached memory, at the same offsets, written as an entry is made (its indices read back once from
 * GPU memory then: entries are made rarely, the joins every frame), lets the joins read them from there */
int kh1_natvb_mirror = 1;
u8 *kh1_natvb_ixm;
static u32 ixm_bytes;
/* 2026-11-17 (issue #157): the copy made before the first index is written into the arena.  It was made by the first
 * kh1_natvb_reset alone, and natmap's room (natmap.c gpu_cell) and natobj's meshes (natobj.c), which write their own
 * indices at the arena's top, wrote none into it while it did not exist: in the first room after a load (the Accessory
 * Shop from a save made there) natmap laid out every P0 cell before the reset that made the copy, so the joins widened
 * those cells' indices from bytes no one wrote and the room's P0 map drew nothing (black).  Every writer asks for it
 * here first; it is made once (the arena's size does not change) */
void kh1_natvb_epoch_hand(void);
/* 2026-12-25 (#505, natdraw.h kh1_natvb_ixc): the copy as pages.  Its pool and its free list have one writer, the thread
 * that walks; with a walker thread (dmaasync, off by default) b3870mesh.c writes on another, so the full copy is made
 * then.  The mutants (host, for the check mode): 1 the last index of every list put wrong, 2 a page's slot given back with
 * the first list of it dropped, not the last (another page's lists are then written over the ones left) */
int kh1_natvb_ixc = 1, kh1_natvb_ixc_mut;
u32 kh1_natvb_ixc_kb = 4096;
KH1NatVbIxPage *kh1_natvb_ixc_tab;
u8 *kh1_natvb_ixc_mem;
u32 kh1_natvb_ixc_n[4];
static u16 *ixc_free; /* (the free slots, a stack of ixc_nfree) */
static u32 ixc_nfree, ixc_bytes;
#ifndef KH1_VITA
static u8 ixc_early[0x10000]; /* (mutant 2: the pages whose slot is given back already) */
#endif
extern int kh1_walkq_on __attribute__((weak));
static int ixc_make(void) {
    u32 np = (kh1_natvb_bytes + KH1_NATVB_IXP - 1) / KH1_NATVB_IXP, ns = kh1_natvb_ixc_kb * (1024 / KH1_NATVB_IXP), i;
    if (kh1_natvb_ixc_tab && ixc_bytes == kh1_natvb_bytes) return 1;
    if (ns > np) ns = np;
    if (ns > 0xFFFF) ns = 0xFFFF;
    if (!ns) return 0;
    free(kh1_natvb_ixc_mem);
    /* (one block: the pool, the table, the free list; 4 and 2 bytes a page) */
    kh1_natvb_ixc_mem = (u8 *)malloc(ns * KH1_NATVB_IXP + np * sizeof(KH1NatVbIxPage) + ns * 2);
    kh1_natvb_ixc_tab = 0;
    if (!kh1_natvb_ixc_mem) return 0;
    ixc_free = (u16 *)(void *)(kh1_natvb_ixc_mem + ns * KH1_NATVB_IXP + np * sizeof(KH1NatVbIxPage));
    for (i = 0; i < ns; i++) ixc_free[i] = (u16)(ns - 1 - i);
    ixc_nfree = ns;
    kh1_natvb_ixc_n[0] = 0;
    kh1_natvb_ixc_n[3] = ns;
    ixc_bytes = kh1_natvb_bytes;
    {
        KH1NatVbIxPage *t = (KH1NatVbIxPage *)(void *)(kh1_natvb_ixc_mem + ns * KH1_NATVB_IXP);
        for (i = 0; i < np; i++) t[i].mask = 0, t[i].slot = 0xFFFF;
        __sync_synchronize();
        kh1_natvb_ixc_tab = t;
    }
    return 1;
}
void kh1_natvb_ix_put(u32 off, const void *src, u32 bytes) {
    const u8 *s = (const u8 *)src;
    u32 a, n;
    if (!kh1_natvb_ixc_tab || !bytes || off + bytes > ixc_bytes) return;
    for (; bytes; off += n, s += n, bytes -= n) {
        KH1NatVbIxPage *p = &kh1_natvb_ixc_tab[off / KH1_NATVB_IXP];
        u8 *d;
        a = off % KH1_NATVB_IXP;
        n = bytes < KH1_NATVB_IXP - a ? bytes : KH1_NATVB_IXP - a;
        if (p->slot == 0xFFFF) {
            if (!ixc_nfree) {
                kh1_natvb_ixc_n[2]++;
                continue;
            }
            p->slot = ixc_free[--ixc_nfree];
            if (++kh1_natvb_ixc_n[0] > kh1_natvb_ixc_n[1]) kh1_natvb_ixc_n[1] = kh1_natvb_ixc_n[0];
        }
        d = kh1_natvb_ixc_mem + p->slot * KH1_NATVB_IXP + a;
        memcpy(d, s, n);
        if (kh1_natvb_ixc_mut == 1 && n == bytes) d[n - 2] ^= 1;
        p->mask = (u16)(p->mask | KH1_NATVB_IXBITS(a, n));
    }
}
/* arena memory freed (off and bytes multiples of 32): its indices leave the pool */
void kh1_natvb_ix_drop(u32 off, u32 bytes) {
    u32 a, n;
    if (!kh1_natvb_ixc_tab || !bytes || off + bytes > ixc_bytes) return;
    for (; bytes; off += n, bytes -= n) {
        KH1NatVbIxPage *p = &kh1_natvb_ixc_tab[off / KH1_NATVB_IXP];
        a = off % KH1_NATVB_IXP;
        n = bytes < KH1_NATVB_IXP - a ? bytes : KH1_NATVB_IXP - a;
        if (p->slot == 0xFFFF) continue;
        p->mask = (u16)(p->mask & ~KH1_NATVB_IXBITS(a, n));
#ifndef KH1_VITA
        if (kh1_natvb_ixc_mut == 2) { /* (the mutant: the slot given back once, here, with lists left) */
            u8 *w = &ixc_early[(off / KH1_NATVB_IXP) & 0xFFFF];
            if (!*w) ixc_free[ixc_nfree++] = p->slot, kh1_natvb_ixc_n[0]--;
            *w = p->mask != 0;
            if (!p->mask) p->slot = 0xFFFF;
            continue;
        }
#endif
        if (p->mask) continue;
        ixc_free[ixc_nfree++] = p->slot;
        kh1_natvb_ixc_n[0]--;
        p->slot = 0xFFFF;
    }
}
void kh1_natvb_mirror_ready(void) {
    kh1_natvb_epoch_hand(); /* (#250: natmap's and natobj's frees handed to the recording before they write) */
    if (kh1_natvb_mirror && kh1_natvb_ixc && kh1_natvb_mem && kh1_natvb_bytes && !(&kh1_walkq_on && kh1_walkq_on)) {
        ixc_make(); /* (#505; no room for it: the joins read the arena, asked again at the next write) */
        if (kh1_natvb_ixc != 2) return;
    }
    if (kh1_natvb_mirror && kh1_natvb_mem && kh1_natvb_bytes && ixm_bytes != kh1_natvb_bytes) { /* (0.0.54) */
        free(kh1_natvb_ixm);
        kh1_natvb_ixm = (u8 *)malloc(kh1_natvb_bytes);
        ixm_bytes = kh1_natvb_ixm ? kh1_natvb_bytes : 0;
    }
}
static void vb_mirror(const KH1NatVb *e) {
    kh1_natvb_ix_put((u32)((const u8 *)e->ix - kh1_natvb_mem), e->ix, e->ni * 2); /* (#505) */
    if (!kh1_natvb_ixm || !e->ni || (u32)((const u8 *)e->ix - kh1_natvb_mem) + e->ni * 2 > ixm_bytes) return;
    memcpy(kh1_natvb_ixm + ((const u8 *)e->ix - kh1_natvb_mem), e->ix, e->ni * 2);
}
/* 0.0.55 (cmdbuf.c's join cache, natjc): each 1/64 of the arena's GPU memory counts the times memory in it was freed
 * (its entries' bytes may then be another entry's).  The GPU thread keeps joined index lists across frames; a list
 * whose runs' memory lies in pages none of whose counts moved since it was made still reads the same entries */
volatile u32 kh1_natvb_page_epoch[KH1_NATVB_PAGES];
/* #250: the counts handed to the recording in the game's order (the host's threaded runs).  The game thread bumps the
 * counts above (here, natmap.c gpu_reset, natobj.c no_res_reset) and the recording thread read them live (cmdbuf.c
 * jc_psum), so when a recording saw a bump depended on how far that thread lagged: with natvb's ring full
 * (KH1_HOST_NATVBMB=2) natjc's lists made and dropped, and so the submission hash, varied from run to run.  With the
 * host's sync on (kh1_natvb_gpu_sync set: KH1_HOST_NATSYNC, on by default) and KH1_HOST_NATEPOCH not 0, the game thread
 * hands every change of the counts over as an op in the GS queue's order (kh1_natvb_epoch_hand: the GS queue's
 * consumer puts it on the recording queue, as pipes.c puts its own ops), and the recording thread reads its copy,
 * kh1_natvb_page_epoch_rec, which then holds the counts as of the records it is recording.  The hand-over runs after
 * every bump here and before natmap / natobj write into the arena (kh1_natvb_mirror_ready), so a record that can name
 * memory freed and written again comes after the counts that say so.  The Vita sets no hook: jc_psum reads the live
 * counts as before and nothing is handed over */
u32 kh1_natvb_page_epoch_rec[KH1_NATVB_PAGES];
void kh1_gsq_put_bytes(void (*fn)(const u32 *, const u32 *, u32), const u32 *args, u32 nargs, const void *data, u32 bytes)
    __attribute__((weak));
void kh1_recq_put(void (*fn)(const u32 *, const u32 *, u32), const u32 *args, u32 nargs, const u32 *data, u32 nqw)
    __attribute__((weak));
#ifndef KH1_VITA
char *getenv(const char *);
#endif
int kh1_natvb_epoch_rec(void) { /* (the hook is set before the threads start; the switch read once) */
    static int on = -1;
    if (!kh1_natvb_gpu_sync) return 0;
    if (on < 0) {
        const char *s = 0;
#ifndef KH1_VITA
        s = getenv("KH1_HOST_NATEPOCH");
#endif
        on = !(s && s[0] == '0' && !s[1]);
    }
    return on;
}
static void vb_epoch_rec(const u32 *a, const u32 *d, u32 nqw) { /* (the recording's side: the last counts put) */
    (void)a;
    if (nqw >= KH1_NATVB_PAGES / 4) memcpy(kh1_natvb_page_epoch_rec, d + (nqw - KH1_NATVB_PAGES / 4) * 4, sizeof kh1_natvb_page_epoch_rec);
}
void kh1_natvb_epoch_gs(const u32 *a, const u32 *d, u32 nqw) { /* (the GS queue's consumer: the recording queue's producer) */
    if (kh1_recq_put) kh1_recq_put(vb_epoch_rec, a, 0, d, nqw);
    else vb_epoch_rec(a, d, nqw);
}
void kh1_natvb_epoch_hand(void) {
    static u32 sent[KH1_NATVB_PAGES];
    u32 i;
    if (!kh1_natvb_epoch_rec()) return;
    for (i = 0; i < KH1_NATVB_PAGES && sent[i] == kh1_natvb_page_epoch[i]; i++) ;
    if (i == KH1_NATVB_PAGES) return;
    for (i = 0; i < KH1_NATVB_PAGES; i++) sent[i] = kh1_natvb_page_epoch[i];
    if (kh1_gsq_put_bytes) kh1_gsq_put_bytes(kh1_natvb_epoch_gs, 0, 0, sent, sizeof sent); /* (never joined: always its data) */
    else kh1_natvb_epoch_gs(0, sent, KH1_NATVB_PAGES / 4);
}
static void vb_pages_freed(u32 off, u32 len) {
    u32 p, q, sz = kh1_natvb_bytes / KH1_NATVB_PAGES;
    if (!sz || !len) return;
    q = (off + len - 1) / sz;
    for (p = off / sz; p <= q && p < KH1_NATVB_PAGES; p++) kh1_natvb_page_epoch[p]++;
    __sync_synchronize();
    kh1_natvb_epoch_hand(); /* (#250) */
}
void kh1_natvb_reset(void) {
    u32 i;
    for (i = 0; i < KH1_NATVB_PAGES; i++) kh1_natvb_page_epoch[i]++; /* (0.0.55: every page's memory is free again) */
    kh1_natvb_epoch_hand(); /* (#250) */
    kh1_natvb_map_drops++; /* (0.0.63) */
    kh1_natvb_mirror_ready();
    kh1_natvb_ix_drop(0, vr_gpu.size); /* (#505: the ring's lists alone: natmap's and natobj's memory is not freed here) */
    vb_home_next = 0;
    for (i = 0; i < VB_BUCKETS; i++) vb_bucket[i] = -1;
    for (i = 0; i < VB_ENTRIES; i++) vbe[i].live = vbe[i].inmap = 0;
    kh1_natvb_unpins++; /* (#230) */
    memset(vb_cand, 0, sizeof vb_cand);
    memset(vb_cnext, 0, sizeof vb_cnext);
    vb_head_e = vb_n = 0;
    /* 2026-11-13 (natmap.h kh1_natmap_reserve): the arena's top kept for the native map's room (natmap=2), so this ring
     * never reaches it */
    vr_gpu.size = (kh1_natvb_bytes - (kh1_natmap_reserve ? kh1_natmap_reserve(kh1_natvb_bytes) : 0) -
                   (kh1_natobj_reserve ? kh1_natobj_reserve(kh1_natvb_bytes) : 0)) & ~31u;
    vr_cpu.size = VB_CPU_QW;
    vr_gpu.head = vr_gpu.tail = vr_gpu.used = 0;
    vr_cpu.head = vr_cpu.tail = vr_cpu.used = 0;
    vb_mem_was = kh1_natvb_mem;
    vb_ready = kh1_natvb_mem && vr_gpu.size;
    vb_scout = vb_sg = 0;
    vb_hold = 0;
}

/* 0.0.63 (natgrid.c natgridchain): every map entry (P0 / P4, P2 / P3: VB0_PROG in prog) taken out of the lookup, so a
 * pinned cell checked at one count still names live, findable entries while the count is the same */
volatile u32 kh1_natvb_map_drops;
static void vb_unmap(KH1NatVb *e) {
    s32 *p;
    u32 b;
    if (!e->inmap) return;
    kh1_natvb_unpins++;
    if (e->prog & 0x100u) kh1_natvb_map_drops++; /* (VB0_PROG, below) */
    b = vb_key(e->src, e->lim, e->prog, e->rgba, e->f, e->flags) & (VB_BUCKETS - 1);
    for (p = &vb_bucket[b]; *p >= 0; p = &vbe[*p].next)
        if (&vbe[*p] == e) {
            *p = e->next;
            break;
        }
    e->inmap = 0;
}

/* room for len units at the ring's head (allocations in order, freed from the tail in order); ~0u when none */
static u32 ring_at(VbRing *r, u32 len) {
    if (len > r->size) return ~0u;
    if (!r->used) r->head = r->tail = 0;
    if (r->used && r->head <= r->tail) return r->tail - r->head >= len ? r->head : ~0u;
    if (r->size - r->head >= len) return r->head;
    return r->tail >= len ? 0 : ~0u;
}

/* the oldest entry freed when the GPU is done with it (1), else dropped from the lookup (0) */
static int vb_free_oldest(void) {
    KH1NatVb *e = &vbe[vb_head_e];
    u32 done = e->seq ? kh1_natvb_done_for(e->seq) : kh1_natvb_done; /* (#247) */
    if (e->seq && (s32)(e->seq - done) > 0) {
        vb_unmap(e);
        return 0;
    }
    vb_unmap(e);
    e->live = 0;
    if (vb_scout) { /* (natvbahead: it was out of the lookup ahead of its turn) */
        vb_scout--;
        vb_sg -= e->gpu_len;
    }
    vb_pages_freed(e->gpu_off, e->gpu_len);
    kh1_natvb_ix_drop(e->gpu_off, e->gpu_own); /* (#505: not the skipped end's length, which reaches the entries after) */
    vb_head_e = (vb_head_e + 1) % VB_ENTRIES;
    vb_n--;
    vr_gpu.used -= e->gpu_len;
    vr_cpu.used -= e->cpu_len;
    if (vb_n) {
        vr_gpu.tail = vbe[vb_head_e].gpu_off;
        vr_cpu.tail = vbe[vb_head_e].cpu_off;
    }
    kh1_natvb_evict++;
    return 1;
}

/* 2026-11-17 (issue #154, docs/natvb-ahead.md; config natvbahead=, host KH1_HOST_NATVBAHEAD): when an allocation does
 * not fit, the entries next in line leave the lookup together, a margin of N / 16 of the ring's GPU bytes from the head
 * on (default 4, 1-8).  Their seq stops growing, so the GPU is done with all of them a frame or two later and they are
 * freed at the next allocation; a hot one is made again at the tail by its run (seen twice: two frames on VU1).  Without
 * it (0) only the head leaves the lookup when an allocation needs it: with the ring full of runs drawn every frame (a
 * Second District fight: the 10 MiB ring full, every failure's head in flight) the next head is just as hot, the ring
 * moves about one entry a frame, and every new run goes back to VU1 meanwhile (up to 4,060 failures a 2 s window).
 * Nothing is freed while the GPU may still read it: an entry is freed only once its seq <= kh1_natvb_done, as before.
 * The guard (natvbhot=P, default 50): no margin is taken while the ring's findable entries in flight (the runs drawn in
 * the last frame or two, by GPU bytes) are more than P % of the ring.  When the runs drawn every frame fill the ring, each
 * margin puts hot runs back on VU1, their rebuilds push out more hot runs, and the ring thrashes (Vita3K, natvbmb=2: ~69 %
 * in flight when it started, then ~21,500 entries out of the lookup a window and cached runs 19,500 -> 300); natvbahead=0
 * then does better, so the allocation does as it does.  Answered again each time the GPU's done count moves; 100 no guard */
int kh1_natvb_ahead = 4, kh1_natvb_ahead_hot = 50;
u32 kh1_natvb_ahead_out, kh1_natvb_ahead_freed, kh1_natvb_ahead_held;
static int vb_ahead_on(void) { return kh1_natvb_ahead > 0 && kh1_natvb_ahead <= 8; }
static int vb_head_done(void) {
    const KH1NatVb *e = &vbe[vb_head_e];
    return !e->seq || (s32)(e->seq - kh1_natvb_done_for(e->seq)) <= 0; /* (#247) */
}
static void vb_ahead_free(void) { /* the entries out of the lookup ahead that the GPU is done with: freed */
    while (vb_scout && vb_head_done()) {
        vb_free_oldest();
        kh1_natvb_ahead_freed++;
    }
}
static void vb_ahead(void) { /* an allocation does not fit: a margin ahead of the head out of the lookup */
    u32 m = (vr_gpu.size >> 4) * (u32)kh1_natvb_ahead, k, fl = 0, done;
    if (vb_sg >= m) return;
    if (kh1_natvb_ahead_hot < 100) { /* the guard: one answer while the GPU's done count stands still */
        /* (#247: only called with the head in flight, after vb_head_done's sync: on the host the number read here is
         * then the one a run with no threads has) */
        done = kh1_natvb_done;
        __sync_synchronize();
        if (vb_hold <= 0 || done != vb_hold_done) {
            for (k = 0; k < vb_n; k++) { /* the ring's findable bytes in flight */
                const KH1NatVb *e = &vbe[(vb_head_e + k) % VB_ENTRIES];
                if (e->inmap && e->seq && (s32)(e->seq - done) > 0) fl += e->gpu_len;
            }
            vb_hold = (u64)fl * 100 > (u64)vr_gpu.size * (u32)kh1_natvb_ahead_hot ? 1 : 2;
            vb_hold_done = done;
        }
        if (vb_hold == 1) {
            kh1_natvb_ahead_held++;
            return;
        }
    }
    while (vb_sg < m && vb_scout < vb_n) {
        KH1NatVb *e = &vbe[(vb_head_e + vb_scout) % VB_ENTRIES];
        if (e->inmap) kh1_natvb_ahead_out++;
        vb_unmap(e);
        vb_sg += e->gpu_len;
        vb_scout++;
    }
}

/* 2026-11-17 (issue #154; config natvbdiag=1, host KH1_HOST_NATVBDIAG=1; opt-in): what a failed allocation saw.  Every
 * failure: the bytes asked for and the GPU ring's largest free run; one failure in 8 also walks the live entries for the
 * bytes the GPU may still read (seq > done), how many of those are out of the lookup already, and the in-flight run from
 * the head (what blocks the ring: it frees in order) */
int kh1_natvb_diag;
KH1NatVbDiag kh1_natvb_dg;
static void vb_diag_fail(u32 gpu_len) {
    u32 fr, k, done, run = 1;
    KH1NatVbDiag *d = &kh1_natvb_dg;
    if (!vr_gpu.used) fr = vr_gpu.size;
    else if (vr_gpu.head <= vr_gpu.tail) fr = vr_gpu.tail - vr_gpu.head;
    else fr = vr_gpu.size - vr_gpu.head > vr_gpu.tail ? vr_gpu.size - vr_gpu.head : vr_gpu.tail;
    d->fails++;
    d->ask += gpu_len;
    d->freerun += fr;
    if (fr > d->freerun_max) d->freerun_max = fr;
    if (d->fails & 7) return;
    done = kh1_natvb_done;
    __sync_synchronize();
    d->walks++;
    for (k = 0; k < vb_n; k++) {
        const KH1NatVb *e = &vbe[(vb_head_e + k) % VB_ENTRIES];
        int fl = e->seq && (s32)(e->seq - done) > 0;
        if (fl) {
            d->flight += e->gpu_len;
            d->flight_n++;
            if (!e->inmap) d->flight_out += e->gpu_len;
        }
        if (run && fl) d->headrun += e->gpu_len;
        else run = 0;
    }
}

static KH1NatVb *vb_alloc(u32 gpu_len, u32 cpu_len) {
    u32 g, c, slot;
    KH1NatVb *e;
    if (vb_ahead_on()) vb_ahead_free();
    for (;;) {
        g = ring_at(&vr_gpu, gpu_len);
        c = ring_at(&vr_cpu, cpu_len);
        if (g != ~0u && c != ~0u && vb_n < VB_ENTRIES) break;
        if (vb_n && vb_ahead_on() && !vb_head_done()) vb_ahead(); /* (natvbahead: before the head is waited for) */
        if (!vb_n || !vb_free_oldest()) {
            kh1_natvb_noroom_why[0] += g == ~0u;
            kh1_natvb_noroom_why[1] += c == ~0u;
            kh1_natvb_noroom_why[2] += vb_n >= VB_ENTRIES;
            kh1_natvb_noroom_why[3] += vb_n != 0;
            kh1_natvb_noroom++;
            if (kh1_natvb_diag) vb_diag_fail(gpu_len);
            return 0;
        }
    }
    slot = (vb_head_e + vb_n) % VB_ENTRIES;
    e = &vbe[slot];
    vb_n++;
    /* the used counts take the skipped end of a wrapped ring too, so the tail moves past it */
    vr_gpu.used += (g == 0 && vr_gpu.head ? vr_gpu.size - vr_gpu.head : 0) + gpu_len;
    vr_cpu.used += (c == 0 && vr_cpu.head ? vr_cpu.size - vr_cpu.head : 0) + cpu_len;
    e->gpu_len = (g == 0 && vr_gpu.head ? vr_gpu.size - vr_gpu.head : 0) + gpu_len;
    e->cpu_len = (c == 0 && vr_cpu.head ? vr_cpu.size - vr_cpu.head : 0) + cpu_len;
    e->gpu_off = g;
    e->gpu_own = gpu_len;
    e->cpu_off = c;
    vr_gpu.head = g + gpu_len;
    vr_cpu.head = c + cpu_len;
    if (vb_n == 1) {
        vr_gpu.tail = g;
        vr_cpu.tail = c;
    }
    e->live = 1;
    e->inmap = 0;
    e->seq = 0;
    e->sk = 0;
    e->gmove = 0; /* (#207) */
    if (!++vb_gen) vb_gen = 1;
    e->gen = vb_gen;
    return e;
}

/* the stream's words but the matrix records' bodies: every qword (step 1) or the qwords at multiples of 8 (step 8),
 * four lanes */
/* 2026-11-09 (tt-perf, docs/native-plan.md "Traverse Town"; config.txt natvbpld=, host KH1_HOST_NATVBPLD): the sampled
 * hash's words fetched four samples ahead (and natone's entries before its tests, vu1.c kh1_vu1_bdraw): its qwords are
 * 128 bytes apart, each a cache miss on the Vita (natone's staleness tests ~11 us a packet in Traverse Town).  Only a
 * hint: the words read and the hash are the same.  0: no prefetch */
int kh1_natvb_pld = 1;
void kh1_natvb_pld_entry(const KH1NatVb *e, const u32 *src) {
    __builtin_prefetch(e);
    __builtin_prefetch((const char *)e + 32);
    __builtin_prefetch(src);
}
/* 2026-11-11 (natonepin, vu1.c kh1_vu1_bdraw): with a kept chain's hash left out, the payload's sources are no longer
 * brought in by the hash: the stub records and the matrix plan first (pay1), then the matrices in the packet (pay2) */
void kh1_natvb_pld_pay1(const KH1NatVb *e) {
    __builtin_prefetch(e->stub);
    __builtin_prefetch((const char *)e->stub + 64);
    __builtin_prefetch(e->msrc);
}
void kh1_natvb_pld_pay2(const KH1NatVb *e, const u32 *src) {
    u32 m;
    for (m = 0; m < e->nmat && m < 8; m++)
        if (e->msrc[m] >= 0) {
            __builtin_prefetch(src + e->msrc[m] * 4);
            __builtin_prefetch(src + e->msrc[m] * 4 + 12);
        }
}
static void vb_hash(const KH1NatVb *e, const u32 *src, u32 step, u32 *out) {
    u32 h0 = 0x811C9DC5u, h1 = 0x01000193u, h2 = 0x6A09E667u, h3 = 0xBB67AE85u, o = 0, m = 0, end;
    for (;;) {
        /* the next matrix body at or after o (msrc rises for the stream's matrices) */
        while (m < e->nskip && (e->skip[m] < 0 || (u32)e->skip[m] + e->mbody <= o)) m++;
        end = m < e->nskip ? (u32)e->skip[m] : e->lim;
        if (step > 1) o = (o + step - 1) & ~(step - 1);
        for (; o < end; o += step) {
            const u32 *w = src + o * 4;
            if (kh1_natvb_pld && o + 4 * step < end) __builtin_prefetch(w + 16 * step); /* 4 samples ahead */
            h0 = (h0 ^ w[0]) * 0x01000193u;
            h1 = (h1 ^ w[1]) * 0x9E3779B1u;
            h2 = (h2 ^ w[2]) * 0x85EBCA6Bu;
            h3 = (h3 ^ w[3]) * 0xC2B2AE35u;
        }
        if (m >= e->nskip) break;
        o = (u32)e->skip[m] + e->mbody;
        m++;
    }
    out[0] = h0 ^ (h2 << 7 | h2 >> 25);
    out[1] = h1 ^ (h3 << 13 | h3 >> 19) ^ e->lim;
}

/* 2026-11-07 (natcall=2, host/null/dmawalk.c's check mode): 1 during a dry pass, which must leave the cache as it found it
 * (no entry made, dropped or marked, no count) */
int kh1_natvb_dry;
KH1NatVb *kh1_natvb_find(const u32 *src, u32 lim, u32 prog, u32 rgba, u32 f, u32 flags) {
    s32 i;
    if (!vb_ready || vb_mem_was != kh1_natvb_mem) kh1_natvb_reset();
    if (!vb_ready) return 0;
    for (i = vb_bucket[vb_key(src, lim, prog, rgba, f, flags) & (VB_BUCKETS - 1)]; i >= 0; i = vbe[i].next) {
        KH1NatVb *e = &vbe[i];
        if (e->src == src && e->lim == lim && e->prog == prog && e->rgba == rgba && e->f == f && e->flags == flags) return e;
    }
    if (!kh1_natvb_dry) kh1_natvb_miss++;
    return 0;
}

int kh1_natvb_same(KH1NatVb *e, const u32 *src) {
    u32 h[2];
    int ok;
    if (kh1_natvb == 2) {
        vb_hash(e, src, 8, h);
        ok = h[0] == e->hs[0] && h[1] == e->hs[1];
    } else {
        vb_hash(e, src, 1, h);
        ok = h[0] == e->hf[0] && h[1] == e->hf[1];
    }
    if (!ok && !kh1_natvb_dry) {
        kh1_natvb_stale++;
        vb_unmap(e);
    }
    return ok;
}

/* 2026-11-11 (natonepin, vu1.c kh1_vu1_bdraw): kh1_natvb_still in two halves, the entry's key (live, findable, the same
 * key: no word of the packet read) and its words' hash */
int kh1_natvb_still_key(const KH1NatVb *e, const u32 *src, u32 lim, u32 prog, u32 rgba, u32 f, u32 flags) {
    return vb_ready && vb_mem_was == kh1_natvb_mem && e->live && e->inmap && e->src == src && e->lim == lim &&
           e->prog == prog && e->rgba == rgba && e->f == f && e->flags == flags;
}
/* 2026-11-13 (natonetpl, vu1.c bd_tpl_make): what kh1_natvb_payload reads of an entry, for a chain's template: the
 * matrix plan (KH1_NAT_MATS at most; the count returned), the slots' last loads and the allocation number; the
 * payload's image (the header and the stubs as the payload has them but for the sequence number; its qwords returned);
 * and what a hand-over notes in the entry */
u32 kh1_natvb_tpl_plan(const KH1NatVb *e, s16 *plan, s32 *last, u32 *gen) {
    u32 i;
    for (i = 0; i < e->nmat && i < KH1_NAT_MATS; i++) plan[i] = e->msrc[i];
    for (i = 0; i < 3; i++) last[i] = e->last[i];
    *gen = e->gen;
    return e->nmat;
}
u32 kh1_natvb_tpl_img(const KH1NatVb *e, u32 (*ob)[4]) {
    u32 rq = e->nrec * 2;
    ob[0][0] = KH1_NAT_MAGIC | e->prog;
    ob[0][1] = e->nrec;
    ob[0][2] = e->nmat;
    ob[0][3] = rq;
    ob[1][0] = e->rgba;
    ob[1][1] = e->f;
    ob[1][2] = e->flags & 1;
    ob[1][3] = e->flags >> 1 & 1;
    memcpy(ob[2], e->stub, rq * 16);
    return 2 + rq;
}
void kh1_natvb_tpl_seq(KH1NatVb *e, u32 seq) {
    e->seq = seq;
    kh1_natvb_hits++;
}
/* #232 (vu1.c natp13pay): a chain's n hand-overs noted at once, in order (an entry twice keeps its last number) */
void kh1_natvb_tpl_seqs(KH1NatVb *const *e, const u32 *seq, u32 n) {
    u32 i;
    for (i = 0; i < n; i++) e[i]->seq = seq[i];
    kh1_natvb_hits += n;
}
u32 kh1_natvb_seq_of(const KH1NatVb *e) { return e->seq; } /* (natp13pay's check mode) */
int kh1_natvb_still_why(const KH1NatVb *e, const u32 *src, u32 lim, u32 prog, u32 rgba, u32 f, u32 flags) {
    if (!vb_ready || vb_mem_was != kh1_natvb_mem) return 1;
    if (!e->live) return 2;
    if (!e->inmap) return 3;
    return e->src != src ? 4 : e->lim != lim ? 5 : e->prog != prog ? 6 : e->rgba != rgba ? 7 : e->f != f ? 8 : e->flags != flags ? 9 : 0;
}
int kh1_natvb_still_words(const KH1NatVb *e, const u32 *src) {
    u32 h[2];
    if (kh1_natvb == 2) {
        vb_hash(e, src, 8, h);
        return h[0] == e->hs[0] && h[1] == e->hs[1];
    }
    vb_hash(e, src, 1, h);
    return h[0] == e->hf[0] && h[1] == e->hf[1];
}
int kh1_natvb_still(const KH1NatVb *e, const u32 *src, u32 lim, u32 prog, u32 rgba, u32 f, u32 flags) {
    u32 h[2];
    if (!vb_ready || vb_mem_was != kh1_natvb_mem || !e->live || !e->inmap || e->src != src || e->lim != lim ||
        e->prog != prog || e->rgba != rgba || e->f != f || e->flags != flags)
        return 0;
    if (kh1_natvb == 2) {
        vb_hash(e, src, 8, h);
        return h[0] == e->hs[0] && h[1] == e->hs[1];
    }
    vb_hash(e, src, 1, h);
    return h[0] == e->hf[0] && h[1] == e->hf[1];
}
u32 kh1_natvb_qw(const KH1NatVb *e) { return 2 + e->nrec * 2 + e->nmat * 4; }

u32 kh1_natvb_payload(KH1NatVb *e, const u32 *src, const u32 *const *mats_reg, u32 (*ob)[4], u32 (*mats)[4][4], u32 *nmat,
                      s32 *last) {
    u32 i, rq = e->nrec * 2, seq = ++kh1_natvb_seq;
    if (!seq) seq = ++kh1_natvb_seq;
    memcpy(ob[2], e->stub, rq * 16);
    for (i = 0; i < e->nrec; i++) ob[3 + i * 2][3] = seq;
    for (i = 0; i < e->nmat; i++) {
        const u32 *m = e->msrc[i] >= 0 ? src + e->msrc[i] * 4 : mats_reg[-1 - e->msrc[i]];
        memcpy(mats ? mats[i] : ob[2 + rq + i * 4], m, 64); /* (2026-11-07: no mats, straight into the payload) */
    }
    if (mats) memcpy(ob[2 + rq], mats, e->nmat * 64);
    ob[0][0] = KH1_NAT_MAGIC | e->prog;
    ob[0][1] = e->nrec;
    ob[0][2] = e->nmat;
    ob[0][3] = rq;
    ob[1][0] = e->rgba;
    ob[1][1] = e->f;
    ob[1][2] = e->flags & 1;
    ob[1][3] = e->flags >> 1 & 1;
    for (i = 0; i < 3; i++) last[i] = e->last[i];
    *nmat = e->nmat;
    if (kh1_natvb_dry) return 2 + rq + e->nmat * 4;
    e->seq = seq;
    kh1_natvb_hits++;
    return 2 + rq + e->nmat * 4;
}

static void vb_learn(const u32 *src, u32 lim, u32 prog, u32 flags, const u32 *pay, const s16 *msrc, u32 mbody,
                     const s32 *last, u32 lin, const s16 *skip, u32 nskip, const s32 *x13) {
    u32 nrec = pay[1], nmat = pay[2], rgba = pay[4], f = pay[5], r, j, nv = 0, ni = 0, key, gl, cl, b;
    const u32 *d = pay + 8;
    KH1NatVb *e, tmp;
    u16 *ix;
    KH1GpuVert *v;
    if (!vb_ready || !nrec || !nmat || kh1_natvb_dry) return;
    /* seen twice (the same key and words) before an entry is made: a colour that changes every frame makes none */
    key = vb_key(src, lim, prog, rgba, f, flags);
    tmp.nmat = nmat;
    tmp.msrc = (s16 *)msrc;
    tmp.skip = (s16 *)skip;
    tmp.nskip = nskip;
    tmp.mbody = mbody;
    tmp.lim = lim;
    vb_hash(&tmp, src, 1, tmp.hf);
    if (!vb_seen(key, key ^ tmp.hf[0] ^ 1)) return;
    for (r = 0; r < nrec; r++) {
        u32 n = d[2];
        if (d[3] & (KH1_NAT_SKIN | KH1_NAT_VB)) return;
        nv += n;
        ni += n > 2 ? (n - 2) * 3 : 0;
        d += 4 + n * 8;
    }
    if (nv > VB_MAX_V || ni > VB_MAX_I || nv > 0xFFFF) {
        kh1_natvb_big++;
        return;
    }
    gl = (nv * 32 + ni * 2 + 31) & ~31u;
    cl = nrec * 2 + ((nmat + (skip != msrc ? nskip : 0)) * 2 + 15) / 16; /* the stubs, then the plan (s16s), P13's skips */
    e = vb_alloc(gl, cl);
    if (!e) return;
    e->src = src;
    e->lim = lim;
    e->prog = prog;
    e->rgba = rgba;
    e->f = f;
    e->flags = flags;
    e->nrec = nrec;
    e->nmat = nmat;
    e->mbody = mbody;
    /* entries are made in the order their runs are drawn (each the second time it is seen), so consecutive runs get
     * consecutive homes and their draws can join on the GPU thread */
    e->home = kh1_natvb_home && vb_home_next + nmat <= kh1_nat_mats ? vb_home_next : 0;
    vb_home_next = e->home + nmat;
    for (j = 0; j < 3; j++) e->last[j] = last[j];
    e->v = v = (KH1GpuVert *)(void *)(kh1_natvb_mem + e->gpu_off);
    e->ix = ix = (u16 *)(void *)(kh1_natvb_mem + e->gpu_off + nv * 32);
    e->stub = &vb_cpu[e->cpu_off];
    e->msrc = (s16 *)(void *)&vb_cpu[e->cpu_off + nrec * 2];
    memcpy(e->msrc, msrc, nmat * 2);
    if (skip == msrc) e->skip = e->msrc;
    else {
        e->skip = e->msrc + nmat;
        memcpy(e->skip, skip, nskip * 2);
    }
    e->nskip = nskip;
    for (j = 0; j < KH1_NATVB_X13; j++) e->x13[j] = x13 ? x13[j] : -1;
    e->hf[0] = tmp.hf[0];
    e->hf[1] = tmp.hf[1];
    vb_hash(e, src, 8, e->hs);
    /* the vertices once each and kh1_nat_tris's triangles as indices, a record at a time; its stub */
    d = pay + 8;
    nv = ni = 0;
    for (r = 0; r < nrec; r++) {
        u32 n = d[2], par = d[3], i0 = ni, bad = 0;
        const u32 *w = d + 4;
        KH1GpuVert t;
        for (j = 0; j < n; j++) {
            put(&t, w + j * 8, 0, rgba, f);
            t.pad[0] = (u8)((w[j * 8 + 3] < nmat ? t.pad[0] + e->home : t.pad[0]) | lin); /* (an ADC index is never drawn) */
            memcpy(&v[nv + j], &t, sizeof t); /* one store pass into GPU memory */
        }
        for (j = 0; j < n; j++) {
            bad = (bad >> 1) | (w[j * 8 + 3] >= nmat) << 2;
            if (j < 2 || bad) continue;
            if ((par + j) & 1) {
                ix[ni] = (u16)(nv + j - 2);
                ix[ni + 1] = (u16)(nv + j - 1);
            } else {
                ix[ni] = (u16)(nv + j - 1);
                ix[ni + 1] = (u16)(nv + j - 2);
            }
            ix[ni + 2] = (u16)(nv + j);
            ni += 3;
        }
        e->stub[r * 2][0] = d[0];
        e->stub[r * 2][1] = d[1];
        e->stub[r * 2][2] = n;
        e->stub[r * 2][3] = (par & 0xFFFF) | KH1_NAT_VB;
        e->stub[r * 2 + 1][0] = (u32)(unsigned long)v;
        e->stub[r * 2 + 1][1] = (u32)(unsigned long)(ix + i0);
        e->stub[r * 2 + 1][2] = (ni - i0) | e->home << 24;
        e->stub[r * 2 + 1][3] = 0;
        nv += n;
        d += 4 + n * 8;
    }
    e->nv = nv;
    e->ni = ni;
    b = key & (VB_BUCKETS - 1);
    e->next = vb_bucket[b];
    vb_bucket[b] = (s32)(e - vbe);
    vb_mirror(e); /* (0.0.54: the indices' cached copy for the GPU thread's joins) */
    e->inmap = 1;
    kh1_natvb_made++;
}
void kh1_natvb_learn(const u32 *src, u32 lim, u32 prog, u32 flags, const u32 *pay, const s16 *msrc, u32 mbody,
                     const s32 *last, u32 lin) {
    vb_learn(src, lim, prog, flags, pay, msrc, mbody, last, lin, msrc, pay[2], 0);
}
void kh1_natvb_learn13(const u32 *src, u32 lim, u32 flags, const u32 *pay, const s16 *msrc, const s16 *skip, u32 nskip,
                       const s32 *x13) {
    static const s32 none[3] = { -1, -1, -1 };
    vb_learn(src, lim, 13, flags, pay, msrc, 7, none, KH1_NAT_LIN, skip, nskip, x13);
}
const s32 *kh1_natvb_x13(const KH1NatVb *e) { return e->x13; }

/* ------------------------------------------------------------------------------------------------------------------
 * 2026-11-07 (natdraw.h "GPU-skinned P13 entries"; config natvb13=2 / 3).  Game thread only, as above */
u32 kh1_natvb_sk_made[6];

int kh1_natvb_cand13(const u32 *src, u32 lim, u32 rgba, u32 f, u32 flags, const s16 *skip, u32 nskip) {
    u32 key;
    KH1NatVb tmp;
    if (!vb_ready || kh1_natvb_dry) return 0;
    key = vb_key(src, lim, 13, rgba, f, flags);
    tmp.skip = (s16 *)skip;
    tmp.nskip = nskip;
    tmp.mbody = 7;
    tmp.lim = lim;
    vb_hash(&tmp, src, 1, tmp.hf);
    return vb_seen(key, key ^ tmp.hf[0] ^ 1);
}

/* an "all bones" vertex (natdraw.h KH1_NAT_ALLB_VQ qwords at w) as form fm's GPU vertex at o; matrix indices plus home,
 * lin or'd into the first (an unused bone: the first's index, its position 0 as given) */
static void put_sk_all(u8 *o, const u32 *w, u32 fm, u32 home, u32 rgba, u32 f, u32 lin) {
    u32 mi[KH1_NAT_ALLB_BONES], b;
    for (b = 0; b < KH1_NAT_ALLB_BONES; b++) {
        u32 m = KH1_NAT_ALLB_MI(w[3], b);
        mi[b] = (m == KH1_NAT_ALLB_NONE ? KH1_NAT_ALLB_MI(w[3], 0) : m) + home;
    }
    if (fm == KH1_NAT_SK5) { /* 2026-11-12: five bones */
        KH1GpuVertSk5 t;
        memcpy(&t.x, w + 4, 16);
        memcpy(&t.x2, w + 8, 16);
        memcpy(&t.x3, w + 12, 16);
        memcpy(&t.x4, w + 16, 16);
        memcpy(&t.x5, w + 20, 16);
        memcpy(&t.s, w, 12);
        t.rgba[0] = (u8)rgba;
        t.rgba[1] = (u8)(rgba >> 8);
        t.rgba[2] = (u8)(rgba >> 16);
        t.rgba[3] = (u8)(rgba >> 24);
        t.f = (u8)f;
        t.mi = (u8)(mi[0] | lin);
        t.mi2 = (u8)mi[1];
        t.mi3 = (u8)mi[2];
        t.mi4 = (u8)mi[3];
        t.mi5 = (u8)mi[4];
        t.pad[0] = t.pad[1] = 0;
        memcpy(o, &t, sizeof t);
    } else if (fm == 2) {
        KH1GpuVertSk4 t;
        memcpy(&t.x, w + 4, 16);
        memcpy(&t.x2, w + 8, 16);
        memcpy(&t.x3, w + 12, 16);
        memcpy(&t.x4, w + 16, 16);
        memcpy(&t.s, w, 12);
        t.rgba[0] = (u8)rgba;
        t.rgba[1] = (u8)(rgba >> 8);
        t.rgba[2] = (u8)(rgba >> 16);
        t.rgba[3] = (u8)(rgba >> 24);
        t.f = (u8)f;
        t.mi = (u8)(mi[0] | lin);
        t.mi2 = (u8)mi[1];
        t.mi3 = (u8)mi[2];
        t.mi4 = (u8)mi[3];
        t.pad[0] = t.pad[1] = t.pad[2] = 0;
        memcpy(o, &t, sizeof t);
    } else {
        KH1GpuVertSk t;
        memcpy(&t.x, w + 4, 16);
        memcpy(&t.x2, w + 8, 16);
        memcpy(&t.s, w, 12);
        t.rgba[0] = (u8)rgba;
        t.rgba[1] = (u8)(rgba >> 8);
        t.rgba[2] = (u8)(rgba >> 16);
        t.rgba[3] = (u8)(rgba >> 24);
        t.f = (u8)f;
        t.mi = (u8)(mi[0] | lin);
        t.mi2 = (u8)mi[1];
        t.pad = 0;
        memcpy(o, &t, sizeof t);
    }
}
static u32 sk_size(u32 fm) {
    return fm == KH1_NAT_SK5 ? (u32)sizeof(KH1GpuVertSk5) : fm == 2 ? (u32)sizeof(KH1GpuVertSk4)
           : fm ? (u32)sizeof(KH1GpuVertSk) : (u32)sizeof(KH1GpuVert);
}

void kh1_natvb_learn13sk(const u32 *src, u32 lim, u32 flags, const u32 *all, const s16 *msrc, const s16 *skip, u32 nskip,
                         const s32 *x13, u32 fm) {
    u32 nrec = all[1], nmat = all[2], rgba = all[4], f = all[5], r, j, nv = 0, ni = 0, key, gl, cl, b, vs = sk_size(fm), voff;
    const u32 *d = all + 8;
    KH1NatVb *e;
    u16 *ix;
    u8 *v;
    if (!vb_ready || !nrec || !nmat || !(fm == 1 || fm == 2 || fm == KH1_NAT_SK5)) return;
    for (r = 0; r < nrec; r++) {
        u32 n = d[2];
        nv += n;
        ni += n > 2 ? (n - 2) * 3 : 0;
        for (j = 0; j < n; j++) { /* (only this form's bones: a third one in a two-bone form would be lost) */
            u32 mw = d[4 + j * KH1_NAT_ALLB_VQ * 4 + 3];
            if (fm == 1 && (KH1_NAT_ALLB_MI(mw, 2) != KH1_NAT_ALLB_NONE || KH1_NAT_ALLB_MI(mw, 3) != KH1_NAT_ALLB_NONE ||
                            KH1_NAT_ALLB_MI(mw, 4) != KH1_NAT_ALLB_NONE)) return;
            if (fm == 2 && KH1_NAT_ALLB_MI(mw, 4) != KH1_NAT_ALLB_NONE) return;
        }
        d += 4 + n * KH1_NAT_ALLB_VQ * 4;
    }
    if (nv > VB_MAX_V || ni > VB_MAX_I || nv > 0xFFFF) {
        kh1_natvb_big++;
        return;
    }
    gl = (vs + nv * vs + ni * 2 + 31) & ~31u; /* (room to start the vertices at a multiple of vs) */
    cl = nrec * 2 + ((nmat + nskip) * 2 + 15) / 16;
    e = vb_alloc(gl, cl);
    if (!e) return;
    key = vb_key(src, lim, 13, rgba, f, flags);
    e->src = src;
    e->lim = lim;
    e->prog = 13;
    e->rgba = rgba;
    e->f = f;
    e->flags = flags;
    e->nrec = nrec;
    e->nmat = nmat;
    e->mbody = 7;
    e->sk = (u8)fm;
    e->home = kh1_natvb_home && vb_home_next + nmat <= kh1_nat_mats ? vb_home_next : 0;
    vb_home_next = e->home + nmat;
    for (j = 0; j < 3; j++) e->last[j] = -1;
    voff = (e->gpu_off + vs - 1) / vs * vs;
    e->v = (KH1GpuVert *)(void *)(v = kh1_natvb_mem + voff);
    e->ix = ix = (u16 *)(void *)(kh1_natvb_mem + voff + nv * vs);
    e->stub = &vb_cpu[e->cpu_off];
    e->msrc = (s16 *)(void *)&vb_cpu[e->cpu_off + nrec * 2];
    memcpy(e->msrc, msrc, nmat * 2);
    e->skip = e->msrc + nmat;
    memcpy(e->skip, skip, nskip * 2);
    e->nskip = nskip;
    for (j = 0; j < KH1_NATVB_X13; j++) e->x13[j] = x13[j];
    vb_hash(e, src, 1, e->hf);
    vb_hash(e, src, 8, e->hs);
    d = all + 8;
    nv = ni = 0;
    for (r = 0; r < nrec; r++) {
        u32 n = d[2], par = d[3], i0 = ni;
        const u32 *w = d + 4;
        u8 t[sizeof(KH1GpuVertSk5)];
        for (j = 0; j < n; j++) {
            put_sk_all(t, w + j * KH1_NAT_ALLB_VQ * 4, fm, e->home, rgba, f, KH1_NAT_LIN);
            memcpy(v + (nv + j) * vs, t, vs); /* one store pass into GPU memory */
        }
        for (j = 2; j < n; j++) { /* (P13 has no ADC vertex: every triangle of the strip, in kh1_nat_tris's winding) */
            if ((par + j) & 1) {
                ix[ni] = (u16)(nv + j - 2);
                ix[ni + 1] = (u16)(nv + j - 1);
            } else {
                ix[ni] = (u16)(nv + j - 1);
                ix[ni + 1] = (u16)(nv + j - 2);
            }
            ix[ni + 2] = (u16)(nv + j);
            ni += 3;
        }
        e->stub[r * 2][0] = d[0];
        e->stub[r * 2][1] = d[1];
        e->stub[r * 2][2] = n;
        e->stub[r * 2][3] = (par & 0xFFFF) | KH1_NAT_VB | KH1_NAT_VB_SKW(fm);
        e->stub[r * 2 + 1][0] = (u32)(unsigned long)v; /* (the entry's vertices: its indices count from them) */
        e->stub[r * 2 + 1][1] = (u32)(unsigned long)(ix + i0);
        e->stub[r * 2 + 1][2] = (ni - i0) | e->home << 24;
        e->stub[r * 2 + 1][3] = 0;
        nv += n;
        d += 4 + n * KH1_NAT_ALLB_VQ * 4;
    }
    e->nv = nv;
    e->ni = ni;
    b = key & (VB_BUCKETS - 1);
    e->next = vb_bucket[b];
    vb_bucket[b] = (s32)(e - vbe);
    vb_mirror(e); /* (0.0.54: the indices' cached copy for the GPU thread's joins) */
    e->inmap = 1;
    kh1_natvb_made++;
    kh1_natvb_sk_made[fm]++;
}

u32 kh1_natvb_sk(const KH1NatVb *e) { return e->sk; }

int kh1_natvb_check13sk(const KH1NatVb *e, const u32 *all) {
    const u32 *d = all + 8;
    u32 r, j, k, n = 0, vs = sk_size(e->sk), nv = 0;
    const u8 *v = (const u8 *)e->v;
    if (!e->sk || all[1] != e->nrec || all[2] != e->nmat || all[4] != e->rgba || all[5] != e->f) return 0;
    for (r = 0; r < all[1]; r++) {
        u32 cnt = d[2], par = d[3];
        const u32 *w = d + 4;
        if (e->stub[r * 2][2] != cnt || (e->stub[r * 2][3] & 0xFFFF) != (par & 0xFFFF)) return 0;
        for (j = 2; j < cnt; j++) {
            u32 o[3];
            o[0] = (par + j) & 1 ? j - 2 : j - 1;
            o[1] = (par + j) & 1 ? j - 1 : j - 2;
            o[2] = j;
            if (n + 3 > e->ni) return 0;
            for (k = 0; k < 3; k++) {
                u8 t[sizeof(KH1GpuVertSk5)];
                if (e->ix[n + k] != nv + o[k]) return 0;
                put_sk_all(t, w + o[k] * KH1_NAT_ALLB_VQ * 4, e->sk, e->home, e->rgba, e->f, KH1_NAT_LIN);
                if (memcmp(t, v + e->ix[n + k] * vs, vs)) return 0;
            }
            n += 3;
        }
        nv += cnt;
        d += 4 + cnt * KH1_NAT_ALLB_VQ * 4;
    }
    return n == e->ni;
}

/* Runs on the game thread, so not through kh1_nat_tris: its kh1_nat_once scratch (sv) belongs to the GPU thread, and sharing it
 * both failed good runs here and spoilt that thread's triangles (2026-11-02, found by the 7000-frame dive run).  This is
 * kh1_nat_tris's per-triangle path, each triangle compared as it is made. */
int kh1_natvb_check(const KH1NatVb *e, const u32 *pay, u32 lin) {
    const u32 *data = pay + 8;
    u32 nmat = pay[2], rgba = pay[4], f = pay[5], r, j, n = 0, k;
    if (pay[1] != e->nrec || nmat != e->nmat) return 0;
    for (r = 0; r < pay[1]; r++) {
        u32 nv = data[2], par = data[3];
        const u32 *v = data + 4;
        if (par & (KH1_NAT_SKIN | KH1_NAT_VB)) return 0;
        for (j = 2; j < nv; j++) {
            const u32 *a = v + (j - 2) * 8, *b = v + (j - 1) * 8, *c = v + j * 8, *o[3];
            if (a[3] >= nmat || b[3] >= nmat || c[3] >= nmat) continue;
            if (n + 3 > e->ni) return 0;
            o[0] = (par + j) & 1 ? a : b;
            o[1] = (par + j) & 1 ? b : a;
            o[2] = c;
            for (k = 0; k < 3; k++) {
                KH1GpuVert t;
                put(&t, o[k], 0, rgba, f);
                t.pad[0] = (u8)((t.pad[0] + e->home) | lin);
                if (memcmp(&t, &e->v[e->ix[n + k]], sizeof t)) return 0;
            }
            n += 3;
        }
        data += 4 + nv * 8;
    }
    return n == e->ni;
}

/* ------------------------------------------------------------------------------------------------------------------
 * 0.0.42 (natdraw.h "P12's lit entries"; config natvb12).  Game thread only, as above, but kh1_nat_fold3 (the GPU
 * thread's) */
int kh1_natvb12 = 1;
u32 kh1_natvb12_hits, kh1_natvb12_made, kh1_natvb12_neg, kh1_natvb12_big, kh1_natvb12_bigm;

void kh1_nat_fold_lit(const KH1RenderPass *p, u32 zbuf_lo, s32 xshift16, const u32 *mats, u32 nmat, f32 *out) {
    u32 i;
    for (i = 0; i < nmat; i++, mats += 16, out += 16) {
        if (i & 1) kh1_nat_fold(p, zbuf_lo, xshift16, mats, 1, out);
        else memcpy(out, mats, 64); /* (the colours and the light rows: the shader reads them as they are) */
    }
}

void kh1_nat_fold_litp(const KH1RenderPass *p, u32 zbuf_lo, s32 xshift16, const u32 *mats, u32 nmat, f32 *out) {
    if (!nmat) return;
    memcpy(out, mats, 64); /* (the colour block: as it is) */
    if (nmat > 1) kh1_nat_fold(p, zbuf_lo, xshift16, mats + 16, nmat - 1, out + 16);
}

KH1NatVb *kh1_natvb12_find(const u32 *src, u32 lim, u32 f, u32 flags) {
    return kh1_natvb_find(src, lim, KH1_NAT_LIT_PROG, 0, f, flags);
}

/* a P12 payload vertex (P11's record format: 8 words) and its normal as the entry's vertex: the matrix index i becomes
 * 1 + 2 i + home (an ADC index, past the run's m, as it is), KH1_NAT_LIN or'd in; the colour block's index (home) in
 * pad[1] */
static void put_lit(KH1GpuVertLit *o, const u32 *w, const u32 *n, u32 m, u32 home, u32 f) {
    KH1GpuVert t;
    put(&t, w, 0, 0x80808080u, f);
    memcpy(o, &t, sizeof t);
    o->pad[0] = (u8)((w[3] < m ? 1 + w[3] * 2 + home : w[3]) | KH1_NAT_LIN);
    o->pad[1] = (u8)home;
    o->nx = nf(n[0]);
    o->ny = nf(n[1]);
    o->nz = nf(n[2]);
}

void kh1_natvb12_learn(const u32 *src, u32 lim, u32 flags, const u32 *pay, const u32 (*nrm)[3], const s16 *msrc,
                       const s32 *last) {
    u32 nrec = pay[1], m = pay[2], f = pay[5], r, j, nv = 0, ni = 0, key, gl, cl, b, vs = (u32)sizeof(KH1GpuVertLit), voff;
    const u32 *d = pay + 8;
    KH1NatVb *e, tmp;
    u16 *ix;
    u8 *v;
    if (!vb_ready || !nrec || !m || kh1_natvb_dry) return;
    if (1 + m * 2 > kh1_nat_mats) { /* (the colour block and two matrices a slot load would not fit u_m) */
        kh1_natvb_big++;
        kh1_natvb12_big++;
        if (m > kh1_natvb12_bigm) kh1_natvb12_bigm = m;
        return;
    }
    key = vb_key(src, lim, KH1_NAT_LIT_PROG, 0, f, flags);
    tmp.nmat = m;
    tmp.msrc = (s16 *)msrc;
    tmp.skip = (s16 *)msrc;
    tmp.nskip = m;
    tmp.mbody = 7;
    tmp.lim = lim;
    vb_hash(&tmp, src, 1, tmp.hf);
    if (!vb_seen(key, key ^ tmp.hf[0] ^ 1)) return;
    for (r = 0; r < nrec; r++) {
        u32 n = d[2];
        if (d[3] & (KH1_NAT_SKIN | KH1_NAT_VB) || !(d[3] & KH1_NAT_VCOL)) return;
        nv += n;
        ni += n > 2 ? (n - 2) * 3 : 0;
        d += 4 + n * 8;
    }
    if (nv > VB_MAX_V || ni > VB_MAX_I || nv > 0xFFFF) {
        kh1_natvb_big++;
        kh1_natvb12_big++;
        return;
    }
    gl = (vs + nv * vs + ni * 2 + 31) & ~31u; /* (room to start the vertices at a multiple of vs) */
    cl = nrec * 2 + (m * 2 + 15) / 16;
    e = vb_alloc(gl, cl);
    if (!e) return;
    e->src = src;
    e->lim = lim;
    e->prog = KH1_NAT_LIT_PROG;
    e->rgba = 0;
    e->f = f;
    e->flags = flags;
    e->nrec = nrec;
    e->nmat = m; /* (the run's matrices: a hit hands over the colour block and 2 each) */
    e->mbody = 7;
    e->sk = 3;
    e->home = kh1_natvb_home && vb_home_next + 1 + m * 2 <= kh1_nat_mats ? vb_home_next : 0;
    vb_home_next = e->home + 1 + m * 2;
    for (j = 0; j < 3; j++) e->last[j] = last[j];
    voff = (e->gpu_off + vs - 1) / vs * vs;
    e->v = (KH1GpuVert *)(void *)(v = kh1_natvb_mem + voff);
    e->ix = ix = (u16 *)(void *)(kh1_natvb_mem + voff + nv * vs);
    e->stub = &vb_cpu[e->cpu_off];
    e->msrc = (s16 *)(void *)&vb_cpu[e->cpu_off + nrec * 2];
    memcpy(e->msrc, msrc, m * 2);
    e->skip = e->msrc;
    e->nskip = m;
    for (j = 0; j < KH1_NATVB_X13; j++) e->x13[j] = -1;
    e->hf[0] = tmp.hf[0];
    e->hf[1] = tmp.hf[1];
    vb_hash(e, src, 8, e->hs);
    d = pay + 8;
    nv = ni = 0;
    for (r = 0; r < nrec; r++) {
        u32 n = d[2], par = d[3], i0 = ni, bad = 0;
        const u32 *w = d + 4;
        for (j = 0; j < n; j++) {
            KH1GpuVertLit t;
            put_lit(&t, w + j * 8, nrm[nv + j], m, e->home, f);
            memcpy(v + (nv + j) * vs, &t, vs); /* one store pass into GPU memory */
        }
        for (j = 0; j < n; j++) {
            bad = (bad >> 1) | (w[j * 8 + 3] >= m) << 2;
            if (j < 2 || bad) continue;
            if ((par + j) & 1) {
                ix[ni] = (u16)(nv + j - 2);
                ix[ni + 1] = (u16)(nv + j - 1);
            } else {
                ix[ni] = (u16)(nv + j - 1);
                ix[ni + 1] = (u16)(nv + j - 2);
            }
            ix[ni + 2] = (u16)(nv + j);
            ni += 3;
        }
        e->stub[r * 2][0] = d[0];
        e->stub[r * 2][1] = d[1];
        e->stub[r * 2][2] = n;
        e->stub[r * 2][3] = (par & 0xFFFF) | KH1_NAT_VB | 3u << KH1_NAT_VB_SK_SHIFT;
        e->stub[r * 2 + 1][0] = (u32)(unsigned long)v; /* (the entry's vertices: its indices count from them) */
        e->stub[r * 2 + 1][1] = (u32)(unsigned long)(ix + i0);
        e->stub[r * 2 + 1][2] = (ni - i0) | e->home << 24;
        e->stub[r * 2 + 1][3] = 0;
        nv += n;
        d += 4 + n * 8;
    }
    e->nv = nv;
    e->ni = ni;
    b = key & (VB_BUCKETS - 1);
    e->next = vb_bucket[b];
    vb_bucket[b] = (s32)(e - vbe);
    vb_mirror(e); /* (0.0.54: the indices' cached copy for the GPU thread's joins) */
    e->inmap = 1;
    kh1_natvb_made++;
    kh1_natvb12_made++;
}

const s16 *kh1_natvb12_msrc(const KH1NatVb *e, u32 *nmat) {
    *nmat = e->nmat;
    return e->msrc;
}

/* P12 uniforms use transposed colours and light rows. */
void kh1_natvb12_colours(u32 (*cb)[4], const u32 (*col)[4]) {
    u32 k;
    for (k = 0; k < 3; k++) {
        cb[k][0] = col[0][k];
        cb[k][1] = col[1][k];
        cb[k][2] = col[2][k];
        cb[k][3] = col[3][k];
    }
    cb[3][0] = cb[3][1] = cb[3][2] = 0;
    cb[3][3] = nf(col[3][3]) > 0.0f ? col[3][3] : 0;
}

void kh1_natvb12_matrix(u32 (*dst)[4], const u32 *src) {
    u32 k;
    memcpy(dst, src, 64);
    for (k = 0; k < 3; k++) {
        dst[4 + k][0] = src[16 + k];
        dst[4 + k][1] = src[20 + k];
        dst[4 + k][2] = src[24 + k];
        dst[4 + k][3] = 0;
    }
    dst[7][0] = dst[7][1] = dst[7][2] = dst[7][3] = 0;
}

u32 kh1_natvb12_payload(KH1NatVb *e, const u32 *src, const u32 *const *mats_reg, const u32 (*col)[4], u32 (*ob)[4],
                        s32 *last) {
    u32 i, rq = e->nrec * 2, seq = ++kh1_natvb_seq, (*mo)[4], cb[4][4];
    if (!seq) seq = ++kh1_natvb_seq;
    memcpy(ob[2], e->stub, rq * 16);
    for (i = 0; i < e->nrec; i++) ob[3 + i * 2][3] = seq;
    mo = ob + 2 + rq;
    kh1_natvb12_colours(cb, col);
    memcpy(mo, cb, 64);
    mo += 4;
    for (i = 0; i < e->nmat; i++, mo += 8) {
        const u32 *m = e->msrc[i] >= 0 ? src + e->msrc[i] * 4 : mats_reg[-1 - e->msrc[i]];
        kh1_natvb12_matrix(mo, m);
    }
    ob[0][0] = KH1_NAT_MAGIC | KH1_NAT_LIT_PROG;
    ob[0][1] = e->nrec;
    ob[0][2] = 1 + e->nmat * 2;
    ob[0][3] = rq;
    ob[1][0] = 0x80808080u;
    ob[1][1] = e->f;
    ob[1][2] = e->flags & 1;
    ob[1][3] = e->flags >> 1 & 1;
    for (i = 0; i < 3; i++) last[i] = e->last[i];
    if (kh1_natvb_dry) return 2 + rq + (1 + e->nmat * 2) * 4;
    e->seq = seq;
    kh1_natvb_hits++;
    kh1_natvb12_hits++;
    return 2 + rq + (1 + e->nmat * 2) * 4;
}

int kh1_natvb12_check(const KH1NatVb *e, const u32 *pay, const u32 (*nrm)[3]) {
    const u32 *data = pay + 8;
    u32 m = pay[2], r, j, n = 0, k, nv = 0;
    const KH1GpuVertLit *v = (const KH1GpuVertLit *)(const void *)e->v;
    if (e->sk != 3 || pay[1] != e->nrec || m != e->nmat || pay[5] != e->f) return 0;
    for (r = 0; r < pay[1]; r++) {
        u32 cnt = data[2], par = data[3];
        const u32 *w = data + 4;
        if (e->stub[r * 2][2] != cnt || (e->stub[r * 2][3] & 0xFFFF) != (par & 0xFFFF)) return 0;
        for (j = 2; j < cnt; j++) {
            u32 o[3];
            if (w[(j - 2) * 8 + 3] >= m || w[(j - 1) * 8 + 3] >= m || w[j * 8 + 3] >= m) continue;
            o[0] = (par + j) & 1 ? j - 2 : j - 1;
            o[1] = (par + j) & 1 ? j - 1 : j - 2;
            o[2] = j;
            if (n + 3 > e->ni) return 0;
            for (k = 0; k < 3; k++) {
                KH1GpuVertLit t;
                if (e->ix[n + k] != nv + o[k]) return 0;
                put_lit(&t, w + o[k] * 8, nrm[nv + o[k]], m, e->home, e->f);
                if (memcmp(&t, &v[e->ix[n + k]], sizeof t)) return 0;
            }
            n += 3;
        }
        nv += cnt;
        data += 4 + cnt * 8;
    }
    return n == e->ni;
}

/* ------------------------------------------------------------------------------------------------------------------
 * 2026-11-06 (natdraw.h natvbmap): renderer A's P0 / P4 batches in the same arena.  Game thread only, as above */
int kh1_natvb_map = 1;
u32 kh1_natvb0_hits, kh1_natvb0_miss, kh1_natvb0_made, kh1_natvb0_stale, kh1_natvb0_bad;
#define VB0_PROG 0x100u /* or'd into an entry's prog: never a renderer B program's number */

static u32 vb0_sch(const u32 *sc) {
    return (sc[0] * 0x9E3779B1u) ^ (sc[1] * 0x85EBCA6Bu) ^ (sc[2] * 0xC2B2AE35u) ^ (sc[3] * 0x27D4EB2Fu);
}
/* the words of the four unpacks: the tag's 4, the positions' 4 a vertex, the colours' 1, ST's 1 (V2-16) or 2 (V4-16) */
static void vb0_spans(const u32 *const *w, u32 nv, u32 fmt, u32 *len) {
    (void)w;
    len[0] = 4;
    len[1] = nv * 4;
    len[2] = nv;
    len[3] = fmt & 4 ? nv * 2 : nv;
}
/* every word (step 1), or the four words of every eighth qword of each unpack (step 8); the tag always whole */
static void vb0_hash(const u32 *const *w, u32 nv, u32 fmt, u32 step, u32 *out) {
    u32 h0 = 0x811C9DC5u, h1 = 0x01000193u, h2 = 0x6A09E667u, h3 = 0xBB67AE85u, len[4], k, i, j;
    vb0_spans(w, nv, fmt, len);
    for (k = 0; k < 4; k++) {
        const u32 *p = w[k];
        u32 st = k && step > 1 ? step * 4 : 4;
        for (i = 0; i < len[k]; i += st) {
            u32 n = len[k] - i < 4 ? len[k] - i : 4, x[4] = { 0, 0, 0, 0 };
            for (j = 0; j < n; j++) x[j] = p[i + j];
            h0 = (h0 ^ x[0]) * 0x01000193u;
            h1 = (h1 ^ x[1]) * 0x9E3779B1u;
            h2 = (h2 ^ x[2]) * 0x85EBCA6Bu;
            h3 = (h3 ^ x[3]) * 0xC2B2AE35u;
        }
        h0 ^= k;
    }
    out[0] = h0 ^ (h2 << 7 | h2 >> 25);
    out[1] = h1 ^ (h3 << 13 | h3 >> 19) ^ nv;
}

KH1NatVb *kh1_natvb0_find(const u32 *const *w, u32 nv, u32 prog, const u32 *sc, u32 f, u32 fmt) {
    s32 i;
    u32 sh = vb0_sch(sc), pg = VB0_PROG | prog;
    if (!vb_ready || vb_mem_was != kh1_natvb_mem) kh1_natvb_reset();
    if (!vb_ready) return 0;
    for (i = vb_bucket[vb_key(w[1], nv, pg, sh, f, fmt) & (VB_BUCKETS - 1)]; i >= 0; i = vbe[i].next) {
        KH1NatVb *e = &vbe[i];
        if (e->src == w[1] && e->lim == nv && e->prog == pg && e->rgba == sh && e->f == f && e->flags == fmt &&
            e->w4[0] == w[0] && e->w4[2] == w[2] && e->w4[3] == w[3] && !memcmp(e->sc, sc, 16))
            return e;
    }
    kh1_natvb0_miss++;
    return 0;
}

int kh1_natvb0_same(KH1NatVb *e) {
    u32 h[2];
    int ok;
    if (kh1_natvb == 2) {
        vb0_hash(e->w4, e->lim, e->flags, 8, h);
        ok = h[0] == e->hs[0] && h[1] == e->hs[1];
    } else {
        vb0_hash(e->w4, e->lim, e->flags, 1, h);
        ok = h[0] == e->hf[0] && h[1] == e->hf[1];
    }
    if (!ok) {
        kh1_natvb0_stale++;
        vb_unmap(e);
    }
    return ok;
}

u32 kh1_natvb0_payload(KH1NatVb *e, u32 (*ob)[4], const u32 *mat) {
    u32 seq = ++kh1_natvb_seq;
    if (!seq) seq = ++kh1_natvb_seq;
    ob[0][0] = KH1_NAT_MAGIC | 0;
    ob[0][1] = 1;
    ob[0][2] = 1;
    ob[0][3] = 2;
    ob[1][0] = e->f;
    ob[1][1] = ob[1][2] = ob[1][3] = 0;
    memcpy(ob[2], e->stub, 32);
    ob[3][3] = seq;
    memcpy(ob[4], mat, 64);
    e->seq = seq;
    kh1_natvb0_hits++;
    return 8;
}

/* 0.0.51 (docs/native-plan.md "Stage 6, phase 2b"): an entry kept by pointer elsewhere (natgrid's pinned cells) is still
 * that entry, findable, while its number is the one kept: an entry dropped (room, stale words) or its slot reused has
 * another or is out of the map */
u32 kh1_natvb0_gen(const KH1NatVb *e) { return e->gen; }
int kh1_natvb0_pinned(const KH1NatVb *e, u32 gen) { return e->gen == gen && e->live && e->inmap; }
u32 kh1_natvb_gen(const KH1NatVb *e) { return e->gen; } /* #227 (vu1.c bd_s13) */
int kh1_natvb_valid(void) { return vb_ready && vb_mem_was == kh1_natvb_mem; } /* #230 (vu1.c natp13tpl) */
/* 0.0.61 (natgrid.c natgridpld): the lines a pinned check reads (its number, live / inmap) and P3's bounds, on their way */
void kh1_natvb0_prefetch(const KH1NatVb *e) {
    __builtin_prefetch(&e->live);
    __builtin_prefetch(&e->gen);
    __builtin_prefetch(&e->box[0]);
}
/* a hit's stub alone (2 qwords at dst, its own sequence number), as kh1_natvb0_payload writes it at ob[2] */
void kh1_natvb0_stub(KH1NatVb *e, u32 (*dst)[4]) {
    u32 seq = ++kh1_natvb_seq;
    if (!seq) seq = ++kh1_natvb_seq;
    memcpy(dst, e->stub, 32);
    dst[1][3] = seq;
    e->seq = seq;
    kh1_natvb0_hits++;
}

/* P0's triangle rule (kh1_nat_tris0): the triangle ending at vertex j of a flag word fl (the vertex's word 3); 0 none, 1 the
 * culled list (its first two swapped when the flag is positive), 2 the double-sided list */
static u32 vb0_kind(u32 fw) {
    u32 fl = fw & 0xFFFF;
    return !fl ? 0 : fl & 0x20 ? 1 : 2;
}

void kh1_natvb0_learn(const u32 *const *w, u32 nv, u32 prog, const u32 *sc, u32 f, u32 fmt, const u32 *pay) {
    u32 key, gl, b, j, nc = 0, nd = 0, sh = vb0_sch(sc), pg = VB0_PROG | prog, hf[2];
    const u32 *v = pay + 12;
    KH1NatVb *e;
    KH1GpuVert *gv;
    u16 *ix;
    if (!vb_ready || pay[1] != 1 || pay[8 + 2] != nv || nv < 3) return;
    key = vb_key(w[1], nv, pg, sh, f, fmt);
    vb0_hash(w, nv, fmt, 1, hf);
    if (!vb_seen(key, key ^ hf[0] ^ 1)) return; /* seen twice first, as kh1_natvb_learn */
    for (j = 2; j < nv; j++) {
        u32 k = vb0_kind(v[j * 8 + 3]);
        nc += k == 1;
        nd += k == 2;
    }
    nc *= 3;
    nd *= 3;
    if (nv > VB_MAX_V || nc > 0xFFF || nd > 0xFFF) {
        kh1_natvb_big++;
        return;
    }
    gl = (nv * 32 + (nc + nd) * 2 + 31) & ~31u;
    e = vb_alloc(gl, 2);
    if (!e) return;
    e->src = w[1];
    e->lim = nv;
    e->prog = pg;
    e->rgba = sh;
    e->f = f;
    e->flags = fmt;
    for (j = 0; j < 4; j++) {
        e->w4[j] = w[j];
        e->sc[j] = sc[j];
    }
    e->nrec = 1;
    e->nmat = 1;
    e->mbody = 0;
    e->home = 0;
    e->last[0] = e->last[1] = e->last[2] = -1;
    e->v = gv = (KH1GpuVert *)(void *)(kh1_natvb_mem + e->gpu_off);
    e->ix = ix = (u16 *)(void *)(kh1_natvb_mem + e->gpu_off + nv * 32);
    e->stub = &vb_cpu[e->cpu_off];
    e->msrc = 0;
    e->skip = 0; /* (natvb13's fields: vb0_hash is this entry's) */
    e->nskip = 0;
    e->hf[0] = hf[0];
    e->hf[1] = hf[1];
    vb0_hash(w, nv, fmt, 8, e->hs);
    for (j = 0; j < nv; j++) {
        KH1GpuVert t;
        f32 x = nf(v[j * 8]), y = nf(v[j * 8 + 1]), z = nf(v[j * 8 + 2]);
        put0(&t, v + j * 8, f);
        memcpy(&gv[j], &t, sizeof t); /* one store pass into GPU memory */
        /* 2026-11-10 (vu1_draw.h natp0near): the bounds, as natvb3's, for the near-plane test of each hit */
        if (!j || x < e->box[0]) e->box[0] = x;
        if (!j || y < e->box[1]) e->box[1] = y;
        if (!j || z < e->box[2]) e->box[2] = z;
        if (!j || x > e->box[3]) e->box[3] = x;
        if (!j || y > e->box[4]) e->box[4] = y;
        if (!j || z > e->box[5]) e->box[5] = z;
    }
    nc = 0;
    for (j = 2; j < nv; j++) { /* the culled list: kh1_nat_tris0's culled 1, in its order */
        u32 fw = v[j * 8 + 3];
        if (vb0_kind(fw) != 1) continue;
        ix[nc] = (u16)(fw >> 31 ? j - 2 : j - 1);
        ix[nc + 1] = (u16)(fw >> 31 ? j - 1 : j - 2);
        ix[nc + 2] = (u16)j;
        nc += 3;
    }
    nd = 0;
    for (j = 2; j < nv; j++) { /* then the double-sided one */
        if (vb0_kind(v[j * 8 + 3]) != 2) continue;
        ix[nc + nd] = (u16)(j - 2);
        ix[nc + nd + 1] = (u16)(j - 1);
        ix[nc + nd + 2] = (u16)j;
        nd += 3;
    }
    e->nv = nv;
    e->ni = nc + nd;
    e->stub[0][0] = pay[8];
    e->stub[0][1] = pay[9];
    e->stub[0][2] = nv;
    e->stub[0][3] = KH1_NAT_VB;
    e->stub[1][0] = (u32)(unsigned long)gv;
    e->stub[1][1] = (u32)(unsigned long)ix;
    e->stub[1][2] = nc | nd << 12;
    e->stub[1][3] = 0;
    b = key & (VB_BUCKETS - 1);
    e->next = vb_bucket[b];
    vb_bucket[b] = (s32)(e - vbe);
    vb_mirror(e); /* (0.0.54: the indices' cached copy for the GPU thread's joins) */
    e->inmap = 1;
    kh1_natvb0_made++;
}

/* game thread: kh1_nat_tris0's per-triangle path (not its sv scratch, the GPU thread's), each triangle compared */
int kh1_natvb0_check(const KH1NatVb *e, const u32 *pay) {
    const u32 *v = pay + 12;
    u32 nv = pay[10], f = pay[4], pass, j, n = 0, k;
    if (pay[1] != 1 || nv != e->nv || f != e->f) return 0;
    for (pass = 0; pass < 2; pass++)
        for (j = 2; j < nv; j++) {
            const u32 *a = v + (j - 2) * 8, *b = v + (j - 1) * 8, *c = v + j * 8, *o[3];
            if (vb0_kind(c[3]) != pass + 1) continue;
            if (n + 3 > e->ni) return 0;
            o[0] = !pass && !(c[3] >> 31) ? b : a;
            o[1] = !pass && !(c[3] >> 31) ? a : b;
            o[2] = c;
            for (k = 0; k < 3; k++) {
                KH1GpuVert t;
                put0(&t, o[k], f);
                if (memcmp(&t, &e->v[e->ix[n + k]], sizeof t)) return 0;
            }
            n += 3;
        }
    return n == e->ni && KH1_NAT_VB0_NC(e->stub[1][2]) + KH1_NAT_VB0_ND(e->stub[1][2]) == n;
}

/* ------------------------------------------------------------------------------------------------------------------
 * 0.0.45 (natdraw.h "P2 / P3 entries", config natvb3): the fogged map (P2) and the cells' translucent layer (P3) in the
 * natvbmap arena, their fog and UV scroll left to the vertex shader (vertex.h KH1_VERT_MAP).  Game thread only, as
 * above, but kh1_nat_fold_map (the GPU thread's) */
int kh1_natvb3 = 1;
u32 kh1_natvb3_hits, kh1_natvb3_made, kh1_natvb3_box, kh1_natvb3_not, kh1_natvb3_bad;

void kh1_nat_fold_map(const KH1RenderPass *p, u32 zbuf_lo, s32 xshift16, const u32 *mats, u32 nmat, f32 *out) {
    if (!nmat) return;
    kh1_nat_fold(p, zbuf_lo, xshift16, mats, 1, out);
    memcpy(out + 16, mats + 16, (nmat - 1) * 64); /* (the fog row and the scroll table: the shader reads them as they are) */
}

KH1NatVb *kh1_natvb3_find(const u32 *const *w, u32 nv, u32 prog, const u32 *sc, u32 fmt) {
    return kh1_natvb0_find(w, nv, prog, sc, 0, fmt);
}

/* the map form's vertex: P0's (put0) with ST before the scroll, q 1, no F (the shader's), the scroll index in pad[1] */
static void put3(KH1GpuVert *o, const u32 *v, const u32 *st, u32 fl) {
    o->x = nf(v[0]);
    o->y = nf(v[1]);
    o->z = nf(v[2]);
    o->s = nf(st[0]);
    o->t = nf(st[1]);
    o->q = 1.0f;
    o->rgba[0] = (u8)v[7];
    o->rgba[1] = (u8)(v[7] >> 8);
    o->rgba[2] = (u8)(v[7] >> 16);
    o->rgba[3] = (u8)(v[7] >> 24);
    o->f = 0;
    o->pad[0] = 0x80; /* matrix 0, z not clamped (as P0's) */
    o->pad[1] = (u8)fl;
    o->pad[2] = 0;
}

void kh1_natvb3_learn(const u32 *const *w, u32 nv, u32 prog, const u32 *sc, u32 fmt, const u32 *pay, const u32 (*st)[2],
                      const u8 *fl) {
    u32 key, gl, b, j, nc = 0, nd = 0, sh = vb0_sch(sc), pg = VB0_PROG | prog, hf[2];
    const u32 *v = pay + 12;
    KH1NatVb *e;
    KH1GpuVert *gv;
    u16 *ix;
    if (!vb_ready || pay[1] != 1 || pay[8 + 2] != nv || nv < 3) return;
    key = vb_key(w[1], nv, pg, sh, 0, fmt);
    vb0_hash(w, nv, fmt, 1, hf);
    if (!vb_seen(key, key ^ hf[0] ^ 3)) return; /* seen twice first, as kh1_natvb0_learn */
    for (j = 0; j < nv; j++)
        if (fl[j] > KH1_NAT_MAP_SCROLLS) {
            kh1_natvb3_not++;
            return;
        }
    for (j = 2; j < nv; j++) {
        u32 k = vb0_kind(v[j * 8 + 3]);
        nc += k == 1;
        nd += k == 2;
    }
    nc *= 3;
    nd *= 3;
    if (nv > VB_MAX_V || nc > 0xFFF || nd > 0xFFF) {
        kh1_natvb_big++;
        return;
    }
    gl = (nv * 32 + (nc + nd) * 2 + 31) & ~31u;
    e = vb_alloc(gl, 2);
    if (!e) return;
    e->src = w[1];
    e->lim = nv;
    e->prog = pg;
    e->rgba = sh;
    e->f = 0;
    e->flags = fmt;
    for (j = 0; j < 4; j++) {
        e->w4[j] = w[j];
        e->sc[j] = sc[j];
    }
    e->nrec = 1;
    e->nmat = KH1_NAT_MAP_MATS;
    e->mbody = 0;
    e->home = 0;
    e->sk = 4;
    e->last[0] = e->last[1] = e->last[2] = -1;
    e->v = gv = (KH1GpuVert *)(void *)(kh1_natvb_mem + e->gpu_off);
    e->ix = ix = (u16 *)(void *)(kh1_natvb_mem + e->gpu_off + nv * 32);
    e->stub = &vb_cpu[e->cpu_off];
    e->msrc = 0;
    e->skip = 0;
    e->nskip = 0;
    e->hf[0] = hf[0];
    e->hf[1] = hf[1];
    vb0_hash(w, nv, fmt, 8, e->hs);
    for (j = 0; j < nv; j++) {
        KH1GpuVert t;
        f32 x = nf(v[j * 8]), y = nf(v[j * 8 + 1]), z = nf(v[j * 8 + 2]);
        put3(&t, v + j * 8, st[j], fl[j]);
        memcpy(&gv[j], &t, sizeof t); /* one store pass into GPU memory */
        if (!j || x < e->box[0]) e->box[0] = x;
        if (!j || y < e->box[1]) e->box[1] = y;
        if (!j || z < e->box[2]) e->box[2] = z;
        if (!j || x > e->box[3]) e->box[3] = x;
        if (!j || y > e->box[4]) e->box[4] = y;
        if (!j || z > e->box[5]) e->box[5] = z;
    }
    nc = 0;
    for (j = 2; j < nv; j++) { /* the culled list, then the double-sided one: kh1_natvb0_learn's */
        u32 fw = v[j * 8 + 3];
        if (vb0_kind(fw) != 1) continue;
        ix[nc] = (u16)(fw >> 31 ? j - 2 : j - 1);
        ix[nc + 1] = (u16)(fw >> 31 ? j - 1 : j - 2);
        ix[nc + 2] = (u16)j;
        nc += 3;
    }
    nd = 0;
    for (j = 2; j < nv; j++) {
        if (vb0_kind(v[j * 8 + 3]) != 2) continue;
        ix[nc + nd] = (u16)(j - 2);
        ix[nc + nd + 1] = (u16)(j - 1);
        ix[nc + nd + 2] = (u16)j;
        nd += 3;
    }
    e->nv = nv;
    e->ni = nc + nd;
    e->stub[0][0] = pay[8];
    e->stub[0][1] = pay[9];
    e->stub[0][2] = nv;
    e->stub[0][3] = KH1_NAT_VB | 0u << KH1_NAT_VB_SK_SHIFT; /* (the form is the payload's program: KH1_NAT_MAP_PROG) */
    e->stub[1][0] = (u32)(unsigned long)gv;
    e->stub[1][1] = (u32)(unsigned long)ix;
    e->stub[1][2] = nc | nd << 12;
    e->stub[1][3] = 0;
    b = key & (VB_BUCKETS - 1);
    e->next = vb_bucket[b];
    vb_bucket[b] = (s32)(e - vbe);
    vb_mirror(e); /* (0.0.54: the indices' cached copy for the GPU thread's joins) */
    e->inmap = 1;
    kh1_natvb3_made++;
}

u32 kh1_natvb3_payload(KH1NatVb *e, u32 (*ob)[4], const u32 *mat, const u32 *fog, const u32 (*scroll)[4]) {
    u32 seq = ++kh1_natvb_seq, k;
    if (!seq) seq = ++kh1_natvb_seq;
    ob[0][0] = KH1_NAT_MAGIC | KH1_NAT_MAP_PROG;
    ob[0][1] = 1;
    ob[0][2] = KH1_NAT_MAP_MATS;
    ob[0][3] = 2;
    memset(ob[1], 0, 16);
    memcpy(ob[2], e->stub, 32);
    ob[3][3] = seq;
    memcpy(ob[4], mat, 64);  /* u_m[0 .. 3] */
    memcpy(ob[8], fog, 16);  /* u_m[4]: (fa, fb, 0, 0) */
    memset(ob[9], 0, 16);    /* u_m[5]: scroll index 0, none */
    for (k = 1; k <= KH1_NAT_MAP_SCROLLS; k++) /* u_m[5 + k]: P3's table at qw 15 + k (P2: none) */
        if (scroll) memcpy(ob[9 + k], scroll[k - 1], 16);
        else memset(ob[9 + k], 0, 16);
    for (k = 10 + KH1_NAT_MAP_SCROLLS; k < 4 + KH1_NAT_MAP_MATS * 4; k++) memset(ob[k], 0, 16);
    e->seq = seq;
    kh1_natvb3_hits++;
    return 4 + KH1_NAT_MAP_MATS * 4;
}

/* check mode: the entry's vertices through its two lists against pay's (nd_23's, ST before the scroll st, scroll
 * indices fl) in kh1_nat_tris0's order */
int kh1_natvb3_check(const KH1NatVb *e, const u32 *pay, const u32 (*st)[2], const u8 *fl) {
    const u32 *v = pay + 12;
    u32 nv = pay[10], pass, j, n = 0, k;
    if (pay[1] != 1 || nv != e->nv) return 0;
    for (pass = 0; pass < 2; pass++)
        for (j = 2; j < nv; j++) {
            u32 c = v[j * 8 + 3], o[3];
            if (vb0_kind(c) != pass + 1) continue;
            if (n + 3 > e->ni) return 0;
            o[0] = !pass && !(c >> 31) ? j - 1 : j - 2;
            o[1] = !pass && !(c >> 31) ? j - 2 : j - 1;
            o[2] = j;
            for (k = 0; k < 3; k++) {
                KH1GpuVert t;
                put3(&t, v + o[k] * 8, st[o[k]], fl[o[k]]);
                if (memcmp(&t, &e->v[e->ix[n + k]], sizeof t)) return 0;
            }
            n += 3;
        }
    return n == e->ni;
}
const f32 *kh1_natvb3_box_of(const KH1NatVb *e) { return e->box; }

/* ------------------------------------------------------------------------------------------------------------------
 * 2026-11-12 (natdraw.h "natgummivb"; docs/native-renderer.md "The Gummi batches on the GPU").  Game thread only, as
 * above */
int kh1_natvbgum = 1;
u32 kh1_natvbgum_hits, kh1_natvbgum_made, kh1_natvbgum_not, kh1_natvbgum_light, kh1_natvbgum_stale, kh1_natvbgum_chk,
    kh1_natvbgum_bad, kh1_natvbgum_off1, kh1_natvbgum_notw[6];
#define GUM_PROG 0x200u /* or'd into an entry's prog: never a renderer B program's number, nor VB0_PROG */
#define GUM_MAX_V 4096
/* #198 (docs/tt-room10-walks.md "#198"; vu1_draw.h NDG_MORE): bit 0 caches the Gummi batches with a UV scroll slot
 * (scroll rows after the colour blocks, a vertex's row in pad[2]), bit 1 the ones with more than 30 colour blocks; 3
 * both, 0 (the default since #254: the console's flight had the same pictures/s and ~6% less GPU thread) as before.
 * Host KH1_HOST_GUMMORE (read at the first Gummi batch that asks); the Vita's config key gummore= (host/vita/main.c).  kh1_natvbgum_more_n: [0] hits with scroll rows, [1] hits with more than 30 colour blocks, [2]
 * entries made with scroll rows, [3] entries made with more than 30 colour blocks, [4] the most matrices an entry made
 * has, [5] check mode: scrolled vertices compared */
int kh1_natvbgum_more = 3; /* (#279: 3 the default again, with gumcb's compact matrices; 0 the A/B switch) */
/* #279 (docs/gummi-flight-profile.md candidate 2; config gumcb=, host KH1_HOST_GUMCB): a Gummi entry's colour blocks
 * built in the lit shader.  1 (the default): a hit hands over matrix 0 vf01-04, 1 the light rows, 2 the colour matrix L
 * (row k < 3: vf09-12's k-th lanes, the last times max(vf08.w, 0); row 3: 0, 0, 0, vf12.w), then each colour block's
 * multiplier as one row (block b at u_m[12 + b], four a matrix), then one matrix a scroll slot (row 0: sx, sy, 0, 0);
 * so 3 + ceil(ncb / 4) + ns matrices.  A vertex's ci.y (pad[2]) is its multiplier's row and its ci.x (pad[1]) that row's
 * matrix, or its scroll slot's matrix (past the multipliers); the shader tells the form by ci.x >= ci.y / 4 (the old
 * form's ci.y is 0 or a scroll row past its colour block's matrix) and colours the vertex (L x (n', 1)) times the
 * multiplier, nd_gum's own order.  0: a colour block a matrix, made on the CPU (#198's form, as before) */
int kh1_natvbgum_cb = 1;
/* #279 (config gumcbfit=, host KH1_HOST_GUMCBFIT): how a compact hit sits at gumhome's homes, spaced by #198's form's
 * matrices (hs, kh1_natvbgum_at).  1, the default: padded with 0 matrices to hs (vu1_draw.h ndg_hit), so a draw joined
 * across homes has no gap in its matrices; 0: it hands over its own matrices, the rest of its home a gap; 2: at home 0
 * always (no copies, no joins across homes).  Vita3K's gummi route under natvbreb=0 gumhome=-8 (#287's comparison)
 * drew frame 7,650 broken with 0 (stretched flat triangles over the scene, the ship gone) and right with 1 and 2, as
 * the base build (runtime/autopilot/runs/auto-279-2/); the host's checks pass with all three */
int kh1_natvbgum_cbfit = 1;
/* (an entry of shape ncbw, its low 16 bits, in the compact form: gumcb=1 and fewer matrices than #198's form; so 3
 * colour blocks at least.  An entry of one or two blocks keeps #198's form: no fewer matrices, and in the compact form
 * the most hit entries (one block, 3 matrices against 4) took other homes than #198's, so gumhome's copies moved every
 * frame (the host flight: 18,665 moves against 3,189, natvb's entries made 2,054 against 990)) */
u32 kh1_natvbgum_cbuse(u32 ncbw) {
    u32 ncb = ncbw & 0xFF, ns = ncbw >> 8 & 0xFF;
    return kh1_natvbgum_cb && 3 + (ncb + 3) / 4 + ns < 2 + ncb + (ns + 3) / 4;
}
u32 kh1_natvbgum_nmat(u32 ncbw) { /* (an entry's matrices) */
    u32 ncb = ncbw & 0xFF, ns = ncbw >> 8 & 0xFF;
    return kh1_natvbgum_cbuse(ncbw) ? 3 + (ncb + 3) / 4 + ns : 2 + ncb + (ns + 3) / 4;
}
static u32 gum_recent; /* (#207, kh1_natvbgum_at; host KH1_HOST_GUMRECENT, 0 off) */
u32 kh1_natvbgum_more_n[6];
#ifndef KH1_VITA
char *getenv(const char *);
int atoi(const char *);
int atexit(void (*)(void));
int printf(const char *, ...);
static void gum_more_report(void) {
    printf("kh1-host: gummore=%d gumcb=%d: %u Gummi hits with scroll rows, %u with more than 30 colour blocks; entries made: %u with "
           "scroll rows, %u with more than 30 colour blocks, the most matrices an entry has %u; check mode: %u scrolled "
           "vertices compared\n", kh1_natvbgum_more, kh1_natvbgum_cb, kh1_natvbgum_more_n[0], kh1_natvbgum_more_n[1], kh1_natvbgum_more_n[2],
           kh1_natvbgum_more_n[3], kh1_natvbgum_more_n[4], kh1_natvbgum_more_n[5]);
}
static void gum_home_report(void); /* (#207, by kh1_natvbgum_at) */
#endif
void kh1_natvbgum_more_env(void) {
#ifndef KH1_VITA
    static int done;
    if (done) return;
    done = 1;
    if (getenv("KH1_HOST_GUMMORE")) kh1_natvbgum_more = atoi(getenv("KH1_HOST_GUMMORE")) & 3;
    if (getenv("KH1_HOST_GUMCB")) kh1_natvbgum_cb = atoi(getenv("KH1_HOST_GUMCB")) != 0; /* (#279) */
    if (getenv("KH1_HOST_GUMCBFIT")) kh1_natvbgum_cbfit = atoi(getenv("KH1_HOST_GUMCBFIT")) & 3; /* (#279) */
    atexit(gum_more_report); /* (a host run that met a Gummi batch prints the line at its end) */
    atexit(gum_home_report); /* (#207) */
    if (getenv("KH1_HOST_GUMRECENT")) gum_recent = (u32)atoi(getenv("KH1_HOST_GUMRECENT"));
#endif
}

KH1NatVb *kh1_natvbgum_find(const u32 *src, u32 lim, u32 kind, const u32 *h) {
    s32 i;
    u32 pg = GUM_PROG | kind;
    if (!vb_ready || vb_mem_was != kh1_natvb_mem) kh1_natvb_reset();
    if (!vb_ready) return 0;
    for (i = vb_bucket[vb_key(src, lim, pg, 0, 0, 0) & (VB_BUCKETS - 1)]; i >= 0; i = vbe[i].next) {
        KH1NatVb *e = &vbe[i];
        if (e->src == src && e->lim == lim && e->prog == pg && !e->rgba && !e->f && !e->flags) {
            if (e->gh[0] == h[0] && e->gh[1] == h[1]) return e;
            kh1_natvbgum_stale++;
            vb_unmap(e);
            return 0;
        }
    }
    return 0;
}

void kh1_natvbgum_learn(const u32 *src, u32 lim, const u32 *h, const KH1GumLearn *l) {
    u32 key, gl, cl, b, r, j, ni = 0, nkick = 0, vs = (u32)sizeof(KH1GpuVertLit), voff, qo;
    KH1NatVb *e;
    u16 *ix;
    u8 *v;
    u32 ncb = l->ncb & 0xFF, ns = l->ncb >> 8 & 0xFF; /* (#198: the scroll slots in ncb's next byte) */
    if (!vb_ready || kh1_natvb_dry || !l->nrec || !l->nv || kh1_natvbgum_nmat(l->ncb) > KH1_NAT_MATS) return;
    key = vb_key(src, lim, GUM_PROG | l->kind, 0, 0, 0);
    if (!vb_seen(key, key ^ h[0] ^ 1)) return; /* seen twice first, as kh1_natvb_learn */
    for (r = 0; r < l->nrec; r++) {
        u32 nc = 0, nd = 0, v0 = l->rec[r][3], cnt = l->rec[r][2];
        for (j = 2; j < cnt; j++) {
            u32 k = vb0_kind(l->v[v0 + j][3]);
            nc += k == 1;
            nd += k == 2;
        }
        if (nc * 3 > 0xFFF || nd * 3 > 0xFFF) {
            kh1_natvbgum_not++;
            kh1_natvbgum_notw[5]++;
            return;
        }
        ni += (nc + nd) * 3;
    }
    for (j = 0; j < l->nitem; j++) nkick += l->item[j] >> 31;
    if (l->nv > GUM_MAX_V || ni > 0xFFFF * 3) {
        kh1_natvbgum_not++;
        kh1_natvbgum_notw[4]++;
        return;
    }
    gl = (vs + l->nv * vs + ni * 2 + 31) & ~31u; /* (room to start the vertices at a multiple of vs) */
    cl = l->nrec * 2 + nkick * 2 + (l->nitem + 3) / 4 + (ncb + ns + 3) / 4;
    e = vb_alloc(gl, cl);
    if (!e) return;
    e->src = src;
    e->lim = lim;
    e->prog = GUM_PROG | l->kind;
    e->rgba = e->f = e->flags = 0;
    e->nrec = l->nrec;
    e->nmat = kh1_natvbgum_nmat(l->ncb);
    e->mbody = 0;
    e->home = 0;
    e->sk = 3;
    e->last[0] = e->last[1] = e->last[2] = -1;
    e->hf[0] = e->hf[1] = e->hs[0] = e->hs[1] = 0;
    e->gh[0] = h[0];
    e->gh[1] = h[1];
    e->msrc = 0;
    e->skip = 0;
    e->nskip = 0;
    for (j = 0; j < KH1_NATVB_X13; j++) e->x13[j] = -1;
    voff = (e->gpu_off + vs - 1) / vs * vs;
    e->v = (KH1GpuVert *)(void *)(v = kh1_natvb_mem + voff);
    e->ix = ix = (u16 *)(void *)(kh1_natvb_mem + voff + l->nv * vs);
    e->stub = &vb_cpu[e->cpu_off];
    qo = e->cpu_off + l->nrec * 2;
    e->gkq = (const u32 (*)[4])vb_cpu[qo];
    for (j = r = 0; j < l->nitem; j++)
        if (l->item[j] >> 31) {
            memcpy(vb_cpu[qo + r * 2], l->kq[(l->item[j] & 0xFFFF) * 2], 32);
            r++;
        }
    qo += nkick * 2;
    {
        u32 *it = &vb_cpu[qo][0], k = 0;
        for (j = 0; j < l->nitem; j++) it[j] = l->item[j] >> 31 ? 0x80000000u | k++ : l->item[j];
        e->gitem = it;
    }
    e->gnitem = l->nitem;
    qo += (l->nitem + 3) / 4;
    memcpy(&vb_cpu[qo][0], l->blk, (ncb + ns) * 4);
    e->gblk = &vb_cpu[qo][0];
    e->gncb = ncb | ns << 8; /* (kh1_natvbgum_shape's low 16 bits) */
    for (j = 0; j < l->nv; j++) {
        KH1GpuVertLit t;
        const u32 *w = l->v[j], *n = l->nrm[w[7] & 0xFFFF];
        t.x = nf(w[0]);
        t.y = nf(w[1]);
        t.z = nf(w[2]);
        t.s = nf(w[4]);
        t.t = nf(w[5]);
        t.q = nf(w[6]);
        t.rgba[0] = t.rgba[1] = t.rgba[2] = t.rgba[3] = 0x80;
        t.f = 0;
        t.pad[0] = 0x80; /* (matrix 0, z not clamped: put0's) */
        if (kh1_natvbgum_cbuse(l->ncb)) { /* #279: its multiplier's row, and that row's matrix or its scroll slot's */
            u32 b = w[7] >> 16 & 0xFF, sj = w[7] >> 24;
            t.pad[2] = (u8)(12 + b);
            t.pad[1] = (u8)(sj ? 3 + (ncb + 3) / 4 + sj - 1 : 3 + b / 4);
        } else {
            t.pad[1] = (u8)(2 + (w[7] >> 16 & 0xFF));
            t.pad[2] = (u8)(w[7] >> 24 ? 4 * (2 + ncb) + (w[7] >> 24) - 1 : 0); /* (#198: its scroll row in u_m, 0 none) */
        }
        t.nx = nf(n[0]);
        t.ny = nf(n[1]);
        t.nz = nf(n[2]);
        memcpy(v + j * vs, &t, vs); /* one store pass into GPU memory */
    }
    ni = 0;
    for (r = 0; r < l->nrec; r++) { /* each record's culled list (kh1_nat_tris0's culled 1, in its order), then its double */
        u32 v0 = l->rec[r][3], cnt = l->rec[r][2], i0 = ni, nc;
        for (j = 2; j < cnt; j++) {
            u32 fw = l->v[v0 + j][3];
            if (vb0_kind(fw) != 1) continue;
            ix[ni] = (u16)(v0 + (fw >> 31 ? j - 2 : j - 1));
            ix[ni + 1] = (u16)(v0 + (fw >> 31 ? j - 1 : j - 2));
            ix[ni + 2] = (u16)(v0 + j);
            ni += 3;
        }
        nc = ni - i0;
        for (j = 2; j < cnt; j++) {
            if (vb0_kind(l->v[v0 + j][3]) != 2) continue;
            ix[ni] = (u16)(v0 + j - 2);
            ix[ni + 1] = (u16)(v0 + j - 1);
            ix[ni + 2] = (u16)(v0 + j);
            ni += 3;
        }
        e->stub[r * 2][0] = l->rec[r][0];
        e->stub[r * 2][1] = l->rec[r][1];
        e->stub[r * 2][2] = cnt;
        e->stub[r * 2][3] = KH1_NAT_VB | 3u << KH1_NAT_VB_SK_SHIFT;
        e->stub[r * 2 + 1][0] = (u32)(unsigned long)v; /* (the entry's vertices: its indices count from them) */
        e->stub[r * 2 + 1][1] = (u32)(unsigned long)(ix + i0);
        e->stub[r * 2 + 1][2] = nc | (ni - i0 - nc) << 12;
        e->stub[r * 2 + 1][3] = 0;
    }
    e->nv = l->nv;
    e->ni = ni;
    b = key & (VB_BUCKETS - 1);
    e->next = vb_bucket[b];
    vb_bucket[b] = (s32)(e - vbe);
    vb_mirror(e);
    e->inmap = 1;
    kh1_natvb_made++;
    kh1_natvbgum_made++;
    if (ns) kh1_natvbgum_more_n[2]++;
    if (ncb > KH1_GUM_BLKS) kh1_natvbgum_more_n[3]++;
    if (e->nmat > kh1_natvbgum_more_n[4]) kh1_natvbgum_more_n[4] = e->nmat;
}

u32 kh1_natvbgum_shape(const KH1NatVb *e, const u32 **blk, const u32 **item, const u32 (**kq)[4]) {
    *blk = e->gblk;
    *item = e->gitem;
    *kq = e->gkq;
    return e->gncb | e->gnitem << 16;
}

u32 kh1_natvbgum_payload(KH1NatVb *e, u32 r0, u32 n, u32 (*ob)[4], const u32 (*mats)[4], u32 nmat) {
    u32 i, seq = ++kh1_natvb_seq;
    if (!seq) seq = ++kh1_natvb_seq;
    ob[0][0] = KH1_NAT_MAGIC | KH1_NAT_GUM_PROG;
    ob[0][1] = n;
    ob[0][2] = nmat;
    ob[0][3] = n * 2;
    ob[1][0] = ob[1][1] = ob[1][2] = ob[1][3] = 0;
    memcpy(ob[2], e->stub[r0 * 2], n * 32);
    for (i = 0; i < n; i++) ob[3 + i * 2][3] = seq;
    memcpy(ob[2 + n * 2], mats, nmat * 64);
    if (kh1_natvb_dry) return 2 + n * 2 + nmat * 4;
    e->seq = seq;
    return 2 + n * 2 + nmat * 4;
}

/* #197 (docs/tt-room10-walks.md "F3 made"; config gumhome=, host KH1_HOST_GUMHOME): kh1_natvbgum_at gives the entry a hit
 * hands over, at a home (natdraw.h KH1_NAT_VB_HOME) the GPU thread's draw can join.  A Gummi entry's vertices read u_m[0
 * ..] (matrix 0, colour blocks 2 + b), so two runs joined only when all their matrices were the same.  Each hit now picks
 * a home h = k x nmat (k < gumhome, h + nmat <= natmats) at or after the end of the one before it (the same home when its
 * matrices are the one before's, so the hit's payloads and the ops pipes.c merges by equal matrices share it), and an
 * entry at h is a copy of e with h added to every vertex's matrix and colour block index (made on first use, in the same
 * ring, stale with e).  gumhome 0 or 1 (or -1): every hit at home 0, as before; -N: N homes without #207's moves (below).
 * kh1_natgumhome_n: hits at home 0, hits from a copy at a home past 0, copies made, copies not made (no room: drawn at
 * home 0).  Game thread only; declared where
 * it is used (vu1_draw.h, host/vita/main.c, host/null/main.c) */
int kh1_natgumhome = 8;
u32 kh1_natgumhome_n[4];
extern u32 kh1_natgumhome_mv[4];
u32 kh1_natgumhome_ws[3]; /* #207 (host): the Gummi's entries' bytes drawn from in a frame: the most, frames, KiB summed */
unsigned long kh1_host_frame(void) __attribute__((weak));
u32 kh1_natgumhome_rel[6]; /* #207 (host): hits past home 0 of their chain's first entry: in reach, before it, too far after;
                           * of another entry: the same three */
#ifndef KH1_VITA
static void gum_home_report(void) {
    const u32 *g = kh1_natgumhome_rel;
    printf("kh1-host: gumhome=%d: hits that may join from their draw's first entry: of the same entry %u in reach, %u "
           "before it, %u too far after; of another entry %u, %u, %u; copies moved into reach %u, home-0 copies made %u, "
           "hits left out of order %u (%u of them moved recently); entries' bytes drawn from a frame: at most %u KiB, %u KiB on average over %u "
           "frames\n", kh1_natgumhome, g[0], g[1], g[2], g[3], g[4], g[5], kh1_natgumhome_mv[0], kh1_natgumhome_mv[1],
           kh1_natgumhome_mv[2], kh1_natgumhome_mv[3], kh1_natgumhome_ws[0] >> 10,
           kh1_natgumhome_ws[1] ? kh1_natgumhome_ws[2] / kh1_natgumhome_ws[1] : 0, kh1_natgumhome_ws[1]);
}
#endif
static u32 gh_end, gh_nm, gh_h, gh_valid;
static u32 gh_m[KH1_NAT_MATS * 16]; /* (#198: up to KH1_NAT_MATS, was KH1_GUM_BLKS + 2) */
/* e's copy at home h: found, or made from e (its vertices read back once, the indices from their cached copy) */
#define GUM_H0 (1u << 18) /* (#207: or'd into a home-0 copy's prog, which would otherwise be e's own) */
static KH1NatVb *gum_copy_pg(KH1NatVb *e, u32 h, u32 pg);
static KH1NatVb *gum_copy(KH1NatVb *e, u32 h) { return gum_copy_pg(e, h, e->prog | h << 12); }
static KH1NatVb *gum_copy_pg(KH1NatVb *e, u32 h, u32 pg) {
    u32 vs = (u32)sizeof(KH1GpuVertLit), gl, cl, voff, j, r, gen = e->gen, seq0 = e->seq, c;
    const u8 *sv, *si;
    u8 *dv;
    u16 *dx;
    KH1NatVb *v;
    s32 i;
    static u8 tmp[64 * sizeof(KH1GpuVertLit)];
    for (i = vb_bucket[vb_key(e->src, e->lim, pg, 0, 0, 0) & (VB_BUCKETS - 1)]; i >= 0; i = vbe[i].next) {
        v = &vbe[i];
        if (v->src == e->src && v->lim == e->lim && v->prog == pg && !v->rgba && !v->f && !v->flags) {
            if (v->gh[0] == e->gh[0] && v->gh[1] == e->gh[1] && v->nv == e->nv && v->ni == e->ni) return v;
            vb_unmap(v);
            break;
        }
    }
    gl = (vs + e->nv * vs + e->ni * 2 + 31) & ~31u;
    cl = e->nrec * 2;
    /* e in flight while the ring makes room, so it is not freed under the copy (at worst it leaves the lookup) */
    e->seq = kh1_natvb_seq + 1 ? kh1_natvb_seq + 1 : 1;
    v = vb_alloc(gl, cl);
    e->seq = seq0;
    if (!v) return 0;
    if (!e->live || e->gen != gen) return 0; /* (cannot happen: e was in flight) */
    v->src = e->src;
    v->lim = e->lim;
    v->prog = pg;
    v->rgba = v->f = v->flags = 0;
    v->nrec = e->nrec;
    v->nmat = e->nmat;
    v->mbody = 0;
    v->home = h;
    v->sk = 3;
    v->last[0] = v->last[1] = v->last[2] = -1;
    v->hf[0] = v->hf[1] = v->hs[0] = v->hs[1] = 0;
    v->gh[0] = e->gh[0];
    v->gh[1] = e->gh[1];
    v->msrc = v->skip = 0;
    v->nskip = 0;
    for (j = 0; j < KH1_NATVB_X13; j++) v->x13[j] = -1;
    v->gitem = v->gblk = 0;
    v->gkq = 0;
    v->gnitem = v->gncb = 0;
    voff = (v->gpu_off + vs - 1) / vs * vs;
    dv = kh1_natvb_mem + voff;
    dx = (u16 *)(void *)(dv + e->nv * vs);
    v->v = (KH1GpuVert *)(void *)dv;
    v->ix = dx;
    v->nv = e->nv;
    v->ni = e->ni;
    v->stub = &vb_cpu[v->cpu_off];
    sv = (const u8 *)e->v;
    for (j = 0; j < e->nv; j += c) { /* (a block at a time through cached memory: one read pass, one write pass) */
        u32 k;
        c = e->nv - j < 64 ? e->nv - j : 64;
        memcpy(tmp, sv + j * vs, c * vs);
        for (k = 0; k < c; k++) {
            KH1GpuVertLit *t = (KH1GpuVertLit *)(void *)(tmp + k * vs);
            t->pad[0] = (u8)((t->pad[0] & 0x80) | ((t->pad[0] & 0x7F) + h));
            t->pad[1] = (u8)(t->pad[1] + h);
            if (t->pad[2]) t->pad[2] = (u8)(t->pad[2] + 4 * h); /* (#198: the scroll row, u_m's row) */
        }
        memcpy(dv + j * vs, tmp, c * vs);
    }
    si = (const u8 *)e->ix;
    if (kh1_natvb_ixc_tab) { /* (#505: a page's piece at a time, from the pool where it has it) */
        u32 at, n, left = e->ni * 2;
        for (at = 0; left; at += n, left -= n) {
            const u8 *q;
            n = left;
            q = kh1_natvb_ixc_at((u32)(si - kh1_natvb_mem) + at, &n);
            memcpy((u8 *)dx + at, q ? q : si + at, n);
        }
    } else {
        if (kh1_natvb_ixm && (u32)(si - kh1_natvb_mem) + e->ni * 2 <= ixm_bytes) si = kh1_natvb_ixm + (si - kh1_natvb_mem);
        memcpy(dx, si, e->ni * 2);
    }
    for (r = 0; r < e->nrec; r++) {
        memcpy(v->stub[r * 2], e->stub[r * 2], 32);
        v->stub[r * 2 + 1][0] = (u32)(unsigned long)dv;
        v->stub[r * 2 + 1][1] = (u32)(unsigned long)(dx + ((const u16 *)(unsigned long)e->stub[r * 2 + 1][1] - e->ix));
        v->stub[r * 2 + 1][2] = KH1_NAT_VB_COUNT(e->stub[r * 2 + 1][2]) | h << 24;
    }
    j = vb_key(v->src, v->lim, v->prog, 0, 0, 0) & (VB_BUCKETS - 1);
    v->next = vb_bucket[j];
    vb_bucket[j] = (s32)(v - vbe);
    vb_mirror(v);
    v->inmap = 1;
    kh1_natgumhome_n[2]++;
    return v;
}
/* #207 (docs/tt-room10-walks.md "#207"): the GPU thread joins a run only when its vertices lie at or after the draw's
 * first run's, within VB_JOIN_SPAN vertices of them (cmdbuf.c vb_join, natvbrel).  A chain of hits (one at home 0, then
 * each at a home past the one before: one GPU draw where the state allows) mostly mixes entries (the host flight: ~90 %
 * of its hits past home 0 are of another entry than its first), and a copy was made where natvb's ring head was when it
 * was first used, while the chain's first entry lies wherever its entry was learned: copies before it or too far after
 * it were 7,914 + 766 of the host flight's 8,680 Gummi "no room" refusals.  With gumhome > 0 the hits a draw may join
 * are kept in the ring's order:
 * - a run may join the draw before it (the GPU's draws are runs of hits, cut where the state changes) when it is a hit
 *   past home 0, or a hit at home 0 whose matrices are the draw's first ones (vb_join's overlap path).  Such a hit's
 *   entry must lie at or after the hit before it, within the span of the draw's first entry; one that does not is made
 *   again at the ring's head (a copy past home 0; at home 0 a copy of e under GUM_H0), the old one left out of the
 *   lookup and freed once the GPU is done with it.  The game draws the Gummi in the same order every frame, so after a
 *   frame of moves the copies lie in that order and stay (the Gummi's entries drawn from in a frame: ~1.2 MiB on the
 *   host, under the span's ~2.8).  An entry wanted at two places of the order would move every frame; the host flight
 *   shows none (3,189 moves in 9,000 frames), and host KH1_HOST_GUMRECENT=N keeps a copy made within the last N vertices
 *   of the head where it is (default 0: no such guard).  The moves show in kh1_natgumhome_n's copies made;
 * - when the head itself is out of the draw's reach (its first entry too far behind it), the first entry's entry is
 *   marked (gmove) and the next chain it starts draws from a home-0 copy made at the head; later chains find that copy.
 * Each move is one entry's vertices and indices copied.  gumhome = -N: N homes without the moves (#197's placement, the
 * A/B switch).  kh1_natgumhome_mv: copies moved, home-0 copies made, hits left out of order (the head out of reach, or
 * moved recently), of them moved recently */
u32 kh1_natgumhome_mv[4];
#define GUM_SPAN (65536u - 1024u) /* (cmdbuf.c VB_JOIN_SPAN) */
static int gum_reach(const u8 *base, const u8 *a, u32 nv) {
    return a >= base && (u32)(a - base) / sizeof(KH1GpuVertLit) + nv < GUM_SPAN;
}
/* e's home-0 copy (made at the head: force, or e marked), or e */
static KH1NatVb *gum_first(KH1NatVb *e, int force) {
    KH1NatVb *c;
    s32 i;
    for (i = vb_bucket[vb_key(e->src, e->lim, e->prog | GUM_H0, 0, 0, 0) & (VB_BUCKETS - 1)]; i >= 0; i = vbe[i].next) {
        c = &vbe[i];
        if (c->src == e->src && c->lim == e->lim && c->prog == (e->prog | GUM_H0) && !c->rgba && !c->f && !c->flags) {
            if (!force && !e->gmove && c->gh[0] == e->gh[0] && c->gh[1] == e->gh[1] && c->nv == e->nv && c->ni == e->ni)
                return c;
            vb_unmap(c);
            break;
        }
    }
    if (!force && !e->gmove) return e;
    e->gmove = 0;
    c = gum_copy_pg(e, 0, e->prog | GUM_H0);
    if (!c) return e;
    kh1_natgumhome_mv[1]++;
    return c;
}
/* #249 (docs/tt-room10-walks.md "#249"; vu1_draw.h kh1_vu1_gumhand): same, a hit whose matrices are the ones of the
 * call before (vu1_draw.h ndg_hit knows: its matrices were not written since).  Then gh_m holds them when the call
 * before went past the early return (gh_last), and the comparison with the draw's first matrices bm is the one the call
 * before made or set (gh_bmk known, gh_bmv its result), so neither memcmp is made again.  gumhand=2 makes them anyway
 * and compares.  kh1_natgumhand_n: [0] memcmps made, [1] skipped, [2] check mode: compared, [3] differ */
u32 kh1_natgumhand_n[4];
int kh1_vu1_gumhand = 1; /* (the switch: defined here, where the self-tests that link natdraw.c without vu1.c find it) */
static u32 gh_last, gh_bmk, gh_bmv;
/* #279 (gumcb=1): a compact hit's matrices against ref's, n matrices: only the rows its vertices read (matrices 0-2, its
 * colour blocks' multiplier rows, its scroll slots' matrices), not the rows past its last block in the last multiplier
 * matrix.  Equal, the hit hands over ref's bytes (mats made ref's: the rows it reads are the same), so vb_join's overlap
 * (cmdbuf.c: the held matrices' bytes) and gumhome's next compare see the matrices the GPU holds.  Else those rows
 * are 0 in the hit and a block in ref, and a hit with fewer blocks than its draw's first does not join it where #198's
 * form does (on the host flight it changed little: the moves were kh1_natvbgum_cbuse's one-block entries) */
static int gum_cbeq(u32 (*mats)[4], const u32 (*ref)[4], u32 n, u32 ncbw) {
    u32 ncb = ncbw & 0xFF, r0 = 12 + ncb, r1 = 4 * (3 + (ncb + 3) / 4);
    if (r0 > 4 * n) r0 = 4 * n;
    if (r1 > 4 * n) r1 = 4 * n;
    if (memcmp(mats, ref, r0 * 16) || memcmp(mats + r1, ref + r1, (4 * n - r1) * 16)) return 0;
    if (r1 > r0) memcpy(mats + r0, ref + r0, (r1 - r0) * 16);
    return 1;
}
static int gum_hcmp(int known, int kv, void *a, const void *b, u32 n, u32 cbw) {
    int r;
    if (known && kh1_vu1_gumhand != 2) {
        kh1_natgumhand_n[1]++;
        return kv;
    }
    kh1_natgumhand_n[0]++;
    r = cbw ? gum_cbeq((u32 (*)[4])a, (const u32 (*)[4])b, n / 64, cbw) : !memcmp(a, b, n);
    if (known) {
        kh1_natgumhand_n[2]++;
        if (r != kv && !kh1_natgumhand_n[3]++)
            printf("kh1-natdraw: gumhand=2: a Gummi hit's matrices compared otherwise than the hit before's said\n");
    }
    return r;
}
KH1NatVb *kh1_natvbgum_at(KH1NatVb *e, u32 (*mats)[4], u32 nmat, int same) {
    static const u8 *base, *prev; /* (#207: the draw's first entry's vertices, the hit before's) */
    static KH1NatVb *be;          /* (the entry the draw's first hit was found under, its allocation) */
    static u32 bgen, bnm, bm[KH1_NAT_MATS * 16];
    u32 h, k, homes = (u32)(kh1_natgumhome < 0 ? -kh1_natgumhome : kh1_natgumhome), mv = kh1_natgumhome > 0, cont, hs = nmat,
              cbw = kh1_natvbgum_cbuse(e->gncb) ? e->gncb | 0x10000u : 0; /* (#279: gum_cbeq's, 0 a plain memcmp) */
    KH1NatVb *v;
    if (!same) gh_bmk = 0;
    if (cbw) {
        /* #279 (gumcb=1): the homes spaced by #198's form's matrices (hs), as before.  Spaced by the compact form's fewer
         * matrices, an entry had more homes and so more copies: on the host flight they overran natvb's ring (72,854
         * copies made against 5,140, 5,023 entries made against 990, 12,364 parses against 1,980) */
        u32 ncb = e->gncb & 0xFF, ns = e->gncb >> 8 & 0xFF;
        hs = 2 + ncb + (ns + 3) / 4;
        if (hs < nmat) hs = nmat;
    }
    if (homes < 2 || kh1_natvb_dry || !nmat || hs > KH1_NAT_MATS || hs * 2 > kh1_nat_mats || (cbw && kh1_natvbgum_cbfit == 2)) {
        kh1_natgumhome_n[0]++;
        gh_last = gh_bmk = 0;
        return e;
    }
    if (gh_valid && nmat == gh_nm && gum_hcmp(same && gh_last, 1, mats, gh_m, nmat * 64, cbw))
        h = gh_h; /* (the one before's matrices: its home) */
    else {
        k = (gh_end + hs - 1) / hs;
        if (k >= homes || (k + 1) * hs > kh1_nat_mats) k = 0;
        h = k * hs;
        memcpy(gh_m, mats, nmat * 64);
        gh_nm = nmat;
        gh_valid = 1;
    }
    /* (#207: may it join the draw before?  At home 0 only through vb_join's overlap: the draw's first matrices) */
    if (mv && base && !h) { /* (#249: known from the call before when the matrices are its own) */
        gh_bmv = (u32)gum_hcmp((int)gh_bmk, (int)gh_bmv, mats, bm, (nmat < bnm ? nmat : bnm) * 64, cbw);
        gh_bmk = 1;
        if (cbw && gh_bmv) memcpy(gh_m, mats, nmat * 64); /* (#279: what it hands over, bm's rows where it reads none) */
    }
    cont = mv && base && (h || gh_bmv);
    v = h ? gum_copy(e, h) : mv ? gum_first(e, 0) : e;
    if (v && cont && ((const u8 *)v->v < prev || !gum_reach(base, (const u8 *)v->v, v->nv))) {
        /* #207: out of the draw's order: made again at the head when that is in order (a copy starts at most a vertex
         * past the head's offset, rounded to the vertex size) and it was not just made there; else the draw's first
         * entry is marked when the head is out of its reach */
        const u8 *hd = kh1_natvb_mem + vr_gpu.head;
        int recent = (const u8 *)v->v <= hd && (u32)(hd - (const u8 *)v->v) / sizeof(KH1GpuVertLit) < gum_recent;
        if (hd >= prev && gum_reach(base, hd, e->nv + 1) && !recent) {
            KH1NatVb *w;
            if (h) {
                vb_unmap(v);
                w = gum_copy(e, h);
            } else
                w = gum_first(e, 1);
            if (w && w != e) {
                v = w;
                kh1_natgumhome_mv[0]++;
            } else if (h)
                v = 0;
        } else {
            kh1_natgumhome_mv[2]++;
            if (recent) kh1_natgumhome_mv[3]++;
            if (!gum_reach(base, hd, e->nv + 1) && be && be->live && be->gen == bgen) be->gmove = 1;
        }
    }
    if (!v) {
        kh1_natgumhome_n[3]++;
        h = 0;
        v = e;
        cont = 0;
    }
    if (!cont && !h) { /* (a new draw's first hit, as far as the game thread can tell) */
        base = (const u8 *)v->v;
        be = e;
        bgen = e->gen;
        bnm = nmat;
        memcpy(bm, mats, nmat * 64);
        gh_bmk = gh_bmv = 1;
    } else if (!cont)
        base = 0; /* (a hit past home 0 after a copy that could not be made: nothing to keep in order) */
    prev = (const u8 *)v->v;
    gh_h = h;
    gh_end = h + hs;
    gh_last = 1;
    kh1_natgumhome_n[h ? 1 : 0]++;
#ifndef KH1_VITA
    { /* #207 (host): where the hit's vertices lie from its draw's first entry's, by vb_join's natvbrel rule; and the bytes
       * of the distinct entries the Gummi's hits draw from a frame (the moves' working set) */
        static const void *bsrc;
        static u32 seen[VB_ENTRIES], fr, ws;
        unsigned long f = kh1_host_frame ? kh1_host_frame() : 0;
        if (!cont && !h) bsrc = v->src;
        else if (base) {
            const u8 *a = (const u8 *)v->v;
            u32 w = v->src == bsrc ? 0 : 3;
            w += a < base ? 1 : (u32)(a - base) / sizeof(KH1GpuVertLit) >= GUM_SPAN ? 2 : 0;
            kh1_natgumhome_rel[w]++;
        }
        if ((u32)f + 1 != fr) {
            if (ws > kh1_natgumhome_ws[0]) kh1_natgumhome_ws[0] = ws;
            if (ws) kh1_natgumhome_ws[1]++, kh1_natgumhome_ws[2] += ws >> 10;
            fr = (u32)f + 1;
            ws = 0;
        }
        if (seen[v - vbe] != fr) {
            seen[v - vbe] = fr;
            ws += v->gpu_len;
        }
    }
#endif
    return v;
}

/* #279: a lit vertex of gumcb's compact form (shadergen.c "ci.x >= ci.y / 4") */
static int gum_cbform(const KH1GpuVertLit *t) { return t->pad[2] && t->pad[1] >= t->pad[2] / 4u; }
/* the vertex shader's colour (shadergen.c KH1_VERT_LIT) of a lit vertex with the hit's matrices, a channel at a time;
 * #279: the compact form's (L x (n', 1)) times the multiplier row */
static u32 gum_rgba(const KH1GpuVertLit *t, const u32 (*mats)[4]) {
    f32 a[4], c, nn[3];
    u32 k, ci = t->pad[1], rgba = 0, cb = (u32)gum_cbform(t);
    nn[0] = t->nx;
    nn[1] = t->ny;
    nn[2] = t->nz;
    for (k = 0; k < 3; k++) {
        const u32 *L = mats[4 + k];
        c = nf(L[0]) * nn[0] + nf(L[1]) * nn[1] + nf(L[2]) * nn[2];
        a[k] = c < 0.0f ? 0.0f : c > 1000000.0f ? 1000000.0f : c;
    }
    a[3] = 1.0f;
    for (k = 0; k < 4; k++) {
        const u32 *C = cb ? mats[8 + k] : mats[4 * ci + k];
        u32 b;
        c = nf(C[0]) * a[0] + nf(C[1]) * a[1] + nf(C[2]) * a[2] + nf(C[3]) * a[3];
        if (cb) c = c * nf(mats[t->pad[2]][k]);
        c = c < 0.0f ? 0.0f : c > 255.0f ? 255.0f : c;
        b = (u32)c;
        rgba |= b << (k * 8);
    }
    return rgba;
}

int kh1_natvbgum_check(const KH1NatVb *e, u32 r0, u32 n, const u32 *pay, u32 nrec, const u32 (*mats)[4], u32 *off1) {
    const u32 *d = pay;
    const KH1GpuVertLit *v = (const KH1GpuVertLit *)(const void *)e->v;
    u32 r, pass, j, k;
    if (nrec != n) return 0;
    for (r = 0; r < n; r++) {
        const u32 *st = e->stub[(r0 + r) * 2], *w = d + 4;
        const u16 *x = (const u16 *)(unsigned long)st[5];
        u32 cnt = d[2], m = 0, lim = KH1_NAT_VB0_NC(st[6]) + KH1_NAT_VB0_ND(st[6]);
        if (d[0] != st[0] || d[1] != st[1] || cnt != st[2]) return 0;
        for (pass = 0; pass < 2; pass++)
            for (j = 2; j < cnt; j++) {
                u32 c = w[j * 8 + 3], o[3];
                if (vb0_kind(c) != pass + 1) continue;
                if (m + 3 > lim) return 0;
                o[0] = !pass && !(c >> 31) ? j - 1 : j - 2;
                o[1] = !pass && !(c >> 31) ? j - 2 : j - 1;
                o[2] = j;
                for (k = 0; k < 3; k++) {
                    const KH1GpuVertLit *t = &v[x[m + k]];
                    const u32 *p = w + o[k] * 8;
                    u32 a = gum_rgba(t, mats), b = p[7], q, cb = (u32)gum_cbform(t);
                    /* #198: ST plus its scroll row, as the shader adds it; #279: the compact form's scroll slot's matrix
                     * (ci.x past its multiplier's matrix), row 0 */
                    u32 sr = cb ? (t->pad[1] > t->pad[2] / 4u ? 4u * t->pad[1] : 0) : t->pad[2];
                    if (sr) {
                        f32 st[2];
                        st[0] = t->s + nf(mats[sr][0]);
                        st[1] = t->t + nf(mats[sr][1]);
                        kh1_natvbgum_more_n[5]++;
                        if (memcmp(&t->x, p, 12) || memcmp(st, p + 4, 8) || memcmp(&t->q, p + 6, 4)) return 0;
                    } else if (memcmp(&t->x, p, 12) || memcmp(&t->s, p + 4, 12)) return 0;
                    for (q = 0; q < 4; q++) {
                        s32 dd = (s32)(a >> (q * 8) & 0xFF) - (s32)(b >> (q * 8) & 0xFF);
                        if (dd > 1 || dd < -1) return 0;
                        if (dd) (*off1)++;
                    }
                }
                m += 3;
            }
        if (m != lim) return 0;
        d += 4 + cnt * 8;
    }
    return 1;
}
