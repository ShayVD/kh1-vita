/* docs/native-b3870.md G2 (2026-11-17): a PPP flag-4 model's mesh and the CPU reference of func_001b3870's form the
 * waterfall uses (platform/b3870mesh.h).  The reference follows kh1_vu0rn_func_001b3870 (vu0r_native.c) step by step
 * with the same vu0r_v4.h operations, so its output is the builder's to the bit: the projection into a table (the
 * matrix at prm +32, z through prm +68's), then each type-6 command's quads: culled by the screen winding (prm flag
 * 0x10), dropped whole out of the guard band (n8_clip1) or z (n8_clip2), coloured (the record's bytes x the colour
 * scale + the offset, clamped), their ST plus the command's scroll over the texture's size, x 1 / w, and their XYZ
 * as 12.4, written eight quads a batch behind the command's GIF tag.  Port code. */
#include <stdio.h>
#include <stdlib.h>
#include "common.h"
#include "platform/vu.h"
#include "vu0r_ops.h"
#include "vu0r_v4.h"
#include "platform/b3870mesh.h"

extern u8 D_003728C0[];
extern u8 D_003730A0[];

#define LW(a) vr_lw((u32)(a))
#define LH(a) (*(s16 *)VR_P(a))
#define LHU(a) (*(u16 *)VR_P(a))
#define LQ(a) v4_ld(VR_P((u32)(a) & ~15u))
#define ADR(sym) ((u32)(kh1_uptr)(sym))
#define P8(a) ((u8 *)VR_P(a))

/* #268: why kh1_b3870_mesh refused its last call (B3870_WHY_*, below; B3870_WHY_GPU when it did not) */
u32 kh1_b3870_mesh_why;
extern int kh1_b3870_dbg; /* (#270 diagnostic, below) */
extern u32 kh1_b3870_dbg_n[2][6];
extern f32 kh1_b3870_dbg_b[2][4];
extern f32 kh1_b3870_dbg_z[2][2], kh1_b3870_dbg_st[2][4];
extern u32 kh1_vita_ppp_n[4] __attribute__((weak));
extern char kh1_vita_ppp_s[3][640] __attribute__((weak));
extern u32 kh1_vita_ppp_h[2][2] __attribute__((weak));
#define B3870_WHY_GPU 0   /* taken: drawn on the GPU (the host: by the stand-in) */
#define B3870_WHY_FLOAT 1 /* form: float vertices (prm 0x400) */
#define B3870_WHY_LIGHT 2 /* form: light vectors (prm 0x40) */
#define B3870_WHY_LIT 3   /* form: lit normals */
#define B3870_WHY_TYPE 4  /* form: a command not of type 6 */
#define B3870_WHY_NV 5    /* the limits: more vertices than the mesh holds */
#define B3870_WHY_NQ 6    /* the limits: more quads */
#define B3870_WHY_NC 7    /* the limits: more commands */
#define B3870_WHY_EMPTY 8 /* no quads, or the GPU vertices not built */
#define B3870_WHY_FULL 9  /* natobj's reserve full (the Vita) */
#define B3870_WHY_OFF 10  /* not asked: b3870gpu=0 and no stand-in, or no PPP shader / native path */
#define B3870_WHY_N 11
#define MESH_WHY(w, r) return (kh1_b3870_mesh_why = (w), (r))
/* #268 (docs/native-b3870.md "Why calls are refused"): type 2's commands (textured triangles, unlit) in the mesh too.
 * di3scene's refused calls, most of b3870's time there, are a 481-vertex model with a type-2 command of 480 triangles.
 * A triangle is kept as a quad whose fourth corner is its third (the same index, colour and ST): the GPU's strip
 * (0 1 2, 1 2 3) draws 0 1 2 and a triangle of no area, and the shader's cull, guard band and z tests on the four
 * corners are the builder's on the three.  KH1B3870Cmd's pad holds the command's type (2 or 6).  Off by default since
 * #269: with it on, visible type-2 effects (the Dive's pedestal orb, ribbons and sword glow) are not drawn.  Config
 * b3870tri=1 (the host's KH1_HOST_B3870TRI=1) turns it on for testing. */
int kh1_b3870_tri = -1; /* (-1: off; the host reads KH1_HOST_B3870TRI at the first call) */
static int tri_on(void) {
#ifndef KH1_VITA
    if (kh1_b3870_tri < 0) kh1_b3870_tri = getenv("KH1_HOST_B3870TRI") ? atoi(getenv("KH1_HOST_B3870TRI")) != 0 : 0;
#endif
    if (kh1_b3870_tri < 0) kh1_b3870_tri = 0;
    return kh1_b3870_tri != 0;
}
int kh1_b3870_mesh(u32 s2, u32 prm, KH1B3870Mesh *m) {
    u32 flags = LW(prm), vl = LW(prm + 56), t8, i, k;
    s32 nv = (s32)LHU(s2 + 18);
    m->nv = m->ncmd = m->nq = 0;
    if (flags & 0x400) MESH_WHY(B3870_WHY_FLOAT, KH1_B3870_MESH_FORM);
    if (flags & 0x40) MESH_WHY(B3870_WHY_LIGHT, KH1_B3870_MESH_FORM);
    if (LH(s2 + 20) != 0 && !(flags & 0x20)) MESH_WHY(B3870_WHY_LIT, KH1_B3870_MESH_FORM);
    if (!vl) vl = s2 + LW(s2 + 8);
    m->model = s2;
    m->verts = vl;
    if ((u32)nv > m->vcap) MESH_WHY(B3870_WHY_NV, KH1_B3870_MESH_ROOM);
    for (i = 0; i < (u32)nv; i++)
        for (k = 0; k < 3; k++) m->pos[i * 3 + k] = LH(vl + i * 6 + k * 2);
    m->nv = (u32)nv;
    for (t8 = s2 + LW(s2 + 4);;) {
        s32 cmd = (s8)P8(t8)[1], n;
        KH1B3870Cmd *c;
        if ((u64)(s64)cmd >= 33 || (cmd >= 8 && cmd != 32)) break; /* (the end, as the builder's table) */
        if (cmd != 6 && (cmd != 2 || !tri_on())) MESH_WHY(B3870_WHY_TYPE, KH1_B3870_MESH_FORM);
        n = LH(t8 + 2);
        if (n < 0) MESH_WHY(B3870_WHY_TYPE, KH1_B3870_MESH_FORM);
        if (m->ncmd == m->ccap) MESH_WHY(B3870_WHY_NC, KH1_B3870_MESH_ROOM);
        if (m->nq + (u32)n > m->qcap) MESH_WHY(B3870_WHY_NQ, KH1_B3870_MESH_ROOM);
        c = &m->cmd[m->ncmd++];
        c->nq = (u16)n;
        c->pad = (u16)cmd;
        c->q0 = m->nq;
        c->tex_lo = LW(t8 + 8);
        c->tex_hi = LW(t8 + 12);
        t8 += 16;
        if (cmd == 2) /* (records of 32 bytes: three colours, three indices at +12, three ST words at +20) */
            for (i = 0; i < (u32)n; i++, t8 += 32) {
                KH1B3870Quad *q = &m->quad[m->nq++];
                for (k = 0; k < 4; k++) {
                    u32 k3 = k < 3 ? k : 2;
                    q->col[k] = LW(t8 + 4 * k3);
                    q->idx[k] = LHU(t8 + 12 + 2 * k3);
                    q->st[k] = LW(t8 + 20 + 4 * k3);
                }
            }
        else
            for (i = 0; i < (u32)n; i++, t8 += 40) {
                KH1B3870Quad *q = &m->quad[m->nq++];
                for (k = 0; k < 4; k++) {
                    q->col[k] = LW(t8 + 4 * k);
                    q->idx[k] = LHU(t8 + 16 + 2 * k);
                    q->st[k] = LW(t8 + 24 + 4 * k);
                }
            }
    }
    MESH_WHY(B3870_WHY_GPU, KH1_B3870_MESH_OK);
}

/* n3_texoff's (vu0r_native.c): the scroll's remainder by the width << 16, / 16, by the width */
static u32 r_texoff(s32 size, u32 tbl) {
    u64 lo, hi;
    s32 w = (s32)LW(tbl);
    vr_div(&lo, &hi, (u32)size, (u32)w << 16);
    vr_div(&lo, &hi, (u32)((s32)(u32)hi >> 4), (u32)w);
    return (u32)lo;
}
static V4 r_bytes(u32 c) { return v4_words(c & 0xff, c >> 8 & 0xff, c >> 16 & 0xff, c >> 24); }
static void r_put(KH1B3870Out *o, V4 v) {
    if (o->nqw < o->qwcap) v4_st(o->qw[o->nqw], v);
    o->nqw++;
}

void kh1_b3870_ref(const KH1B3870Mesh *m, u32 prm, KH1B3870Out *o) {
    static V4 tab[4096];
    V4 v0 = v4_ld(PlatVu0.vf[0]), M24[4], M20[4], v27, c848, c880, v19, v20, v28;
    u32 mx = LW(prm + 32), m2 = LW(prm + 68), pf = LW(prm), i, k, c;
    f32 a27, a28, a29, q;
    o->nqw = o->ntex0 = 0;
    o->drawn = o->culled = o->guard = o->z = 0;
    for (k = 0; k < 4; k++) M24[k] = LQ(mx + 16 * k);
    if (m2)
        for (k = 0; k < 4; k++) M20[k] = LQ(m2 + 16 * k);
    /* the projection (the builder's s16 path) */
    v28 = v0;
    for (i = 0; i < m->nv && i < 4096; i++) {
        V4 v29 = v4_words((u32)(s32)m->pos[i * 3], (u32)(s32)m->pos[i * 3 + 1], (u32)(s32)m->pos[i * 3 + 2], 0), v31, v30, acc,
           e;
        int bad;
        v28 = v4_mrg(14, v4_itof(v29, 0), v28);
        acc = v4_mul(M24[0], v4_bc(v28, 0));
        acc = v4_madd(acc, M24[1], v4_bc(v28, 1));
        acc = v4_madd(acc, M24[2], v4_bc(v28, 2));
        v31 = v4_madd(acc, M24[3], v4_bc(v28, 3));
        q = v4_div(v4_w(v0), v4_w(v31));
        bad = v4_wbad(v31);
        e = v0;
        if (!bad) {
            e = v4_mrg(14, v4_mul(v31, v4_dup(q)), v29);
            e = v4_mrg(1, v4_mul(v0, v4_dup(q)), e);
            if (m2) {
                acc = v4_mul(M20[0], v4_bc(v28, 0));
                acc = v4_madd(acc, M20[1], v4_bc(v28, 1));
                acc = v4_madd(acc, M20[2], v4_bc(v28, 2));
                v30 = v4_madd(acc, M20[3], v4_bc(v28, 3));
                q = v4_div(v4_w(v0), v4_w(v30));
                e = v4_mrg(2, v4_mul(v30, v4_dup(q)), e);
            }
        }
        tab[i] = e;
    }
    /* the call's constants */
    c848 = v4_mul(v4_itof(r_bytes(LW(prm + 24)), 0), v4_words(0x3C000000u, 0x3C000000u, 0x3C000000u, 0x3C000000u));
    c880 = v4_itof(r_bytes(LW(prm + 28)), 0);
    v19 = v4_itof(r_bytes(0x01000000u), 0);
    v20 = v4_itof(r_bytes(0xFFFFFFFFu), 0);
    v27 = LQ(ADR(D_003730A0) + 48);
    a27 = v4_w(v27) < 0.0f ? -v4_w(v27) : v4_w(v27);
    a28 = v4_w(LQ(ADR(D_003730A0) + 64)), a28 = a28 < 0.0f ? -a28 : a28;
    a29 = v4_w(LQ(ADR(D_003730A0) + 80)), a29 = a29 < 0.0f ? -a29 : a29;
    for (c = 0; c < m->ncmd; c++) {
        const KH1B3870Cmd *cm = &m->cmd[c];
        u32 lo = cm->tex_lo + LHU(prm + 12), hi = cm->tex_hi + ((u32)LHU(prm + 14) << 5), o0, o1, n = cm->nq, j = 0;
        u32 nv = cm->pad == 2 ? 3 : 4; /* (#268: type 2's triangles) */
        u64 t = (u64)lo | (u64)hi << 32;
        if (o->ntex0 < 64) o->tex0[o->ntex0][0] = lo, o->tex0[o->ntex0][1] = hi;
        o->ntex0++;
        o0 = r_texoff((s32)LW(prm + 16), ADR(D_003728C0) + (u32)((s64)t >> 24 & 0x3c));
        o1 = r_texoff((s32)LW(prm + 20), ADR(D_003728C0) + (u32)((s64)t >> 28 & 0x3c));
        while (j < n) {
            u32 tag = o->nqw, t6 = 0;
            if (nv == 3) /* (type 2's template: triangles, 3 x STQ, RGBA, XYZ2) */
                r_put(o, v4_words(0x00008001u, 0x902DC000u, 0x12412412u, 0x00000004u));
            else
                r_put(o, v4_words(0x00008001u, 0xC02E4000u, 0x12412412u, 0x00004124u)); /* (the template; NLOOP below) */
            for (; t6 < 8 && j < n; j++) {
                const KH1B3870Quad *qd = &m->quad[cm->q0 + j];
                V4 p[4], d[4], mx5, mn6, col[4], stq[4];
                u32 xyz[4][4];
                for (k = 0; k < 4; k++) p[k] = tab[qd->idx[k] < 4096 ? qd->idx[k] : 0];
                if (pf & 0x10) { /* (CROSS's z, as 12.4) */
                    V4 v7 = v4_sub(p[0], p[1]), v8 = v4_sub(p[2], p[1]);
                    f32 a0 = v4_x(v7), a1 = v4_y(v7), b0 = v4_x(v8), b1 = v4_y(v8), c2 = a0 * b1;
                    V4 z = v4_ftoi(v4_set(0.0f, 0.0f, c2 - b0 * a1, 0.0f), 4);
                    if ((s32)PlatVu0Bits(v4_z(z)) >= 0) { o->culled++; continue; }
                }
                for (k = 0; k < 4; k++) d[k] = v4_sub(p[k], v27);
                mx5 = v4_max(v4_max(v4_max(d[0], d[1]), d[2]), d[3]);
                mn6 = v4_min(v4_min(v4_min(d[0], d[1]), d[2]), d[3]);
                {
                    f32 x5 = v4_x(mx5), y5 = v4_y(mx5), x6 = v4_x(mn6), y6 = v4_y(mn6);
                    if (x5 < -a28 || y5 < -a28 || x6 > a28 || y6 > a28 || x5 > a29 || y5 > a29 || x6 < -a29 || y6 < -a29) {
                        o->guard++;
                        continue;
                    }
                    if (v4_z(mx5) < -a27 || v4_z(mn6) > a27) { o->z++; continue; }
                }
                for (k = 0; k < 4; k++) {
                    V4 ci = v4_itof(r_bytes(qd->col[k]), 0), s;
                    u32 w = qd->st[k];
                    col[k] = v4_ftoi(v4_max(v4_min(v4_add(v4_mul(ci, c848), c880), v20), v19), 0);
                    s = v4_itof(v4_words((w & 0xffff) + o0, (w >> 16) + o1, 4096, 0), 12);
                    stq[k] = v4_mrg(14, v4_mul(s, v4_bc(p[k], 3)), ci); /* (w: the colour's alpha, as the builder) */
                    v4_st(xyz[k], v4_mrg(1, v4_words(0, 0, 0, 0), v4_mrg(14, v4_ftoi(p[k], 4), p[k])));
                }
                if (nv == 4) xyz[0][3] = 0x8000, xyz[1][3] = 0x8000; /* (ADC: the strip's first two draw nothing) */
                for (k = 0; k < nv; k++) {
                    r_put(o, stq[k]);
                    r_put(o, col[k]);
                    r_put(o, v4_ld(xyz[k]));
                }
                t6++;
                o->drawn++;
            }
            if (!t6) { o->nqw = tag; continue; } /* (the builder sends no empty batch) */
            if (tag < o->qwcap) o->qw[tag][0] = (o->qw[tag][0] & ~0xffu) | t6;
        }
    }
}

/* G3a: the vertex shader's float form (b3870mesh.h).  Each corner: P = M24 (columns at prm +32) x (p, 1); w <= 0 (or
 * -0) the builder's (0, 0, 0, 1); else x / w, y / w, and z through prm +68's matrix (z / w there) or the first.  Then
 * the quad's tests on its four corners as the builder's: the screen winding of corners 0-2 (cross x 16 truncated >= 0
 * drops it), the guard band and z against D_003730A0's rows.  A drawn quad's vertices: the colour bytes x the scale
 * (+24's bytes / 128) + the offset (+28's), clamped to 0 .. 255 (alpha 1 .. 255) and truncated; S, T the ST words
 * plus the scroll, / 4096 */
static f32 gf(u32 a) { f32 f; __builtin_memcpy(&f, VR_P(a), 4); return f; }
void kh1_b3870_gpu_ref(const KH1B3870Mesh *m, u32 prm, KH1B3870GpuQuad *out) {
    u32 mx = LW(prm + 32), m2 = LW(prm + 68), pf = LW(prm), sc = LW(prm + 24), of = LW(prm + 28), c, j, k, n = 0;
    f32 M[16], Z[16], g[12], a27, a28, a29;
    for (k = 0; k < 16; k++) M[k] = gf(mx + 4 * k), Z[k] = m2 ? gf(m2 + 4 * k) : 0.0f;
    for (k = 0; k < 12; k++) g[k] = gf(ADR(D_003730A0) + 48 + 4 * k);
    a27 = g[3] < 0.0f ? -g[3] : g[3];
    a28 = g[7] < 0.0f ? -g[7] : g[7];
    a29 = g[11] < 0.0f ? -g[11] : g[11];
    for (c = 0; c < m->ncmd; c++) {
        const KH1B3870Cmd *cm = &m->cmd[c];
        u32 lo = cm->tex_lo + LHU(prm + 12), hi = cm->tex_hi + ((u32)LHU(prm + 14) << 5);
        u64 t = (u64)lo | (u64)hi << 32;
        s32 o0 = (s32)r_texoff((s32)LW(prm + 16), ADR(D_003728C0) + (u32)((s64)t >> 24 & 0x3c));
        s32 o1 = (s32)r_texoff((s32)LW(prm + 20), ADR(D_003728C0) + (u32)((s64)t >> 28 & 0x3c));
        for (j = 0; j < cm->nq; j++, n++) {
            const KH1B3870Quad *qd = &m->quad[cm->q0 + j];
            KH1B3870GpuQuad *o = &out[n];
            f32 sx[4], sy[4], sz[4], iw[4], mxx = 0, mxy = 0, mxz = 0, mnx = 0, mny = 0, mnz = 0;
            for (k = 0; k < 4; k++) {
                const s16 *p = &m->pos[3 * (qd->idx[k] < m->nv ? qd->idx[k] : 0)];
                f32 x = p[0], y = p[1], z = p[2];
                f32 P0 = M[0] * x + M[4] * y + M[8] * z + M[12], P1 = M[1] * x + M[5] * y + M[9] * z + M[13];
                f32 P2 = M[2] * x + M[6] * y + M[10] * z + M[14], P3 = M[3] * x + M[7] * y + M[11] * z + M[15];
                u32 wb;
                __builtin_memcpy(&wb, &P3, 4);
                if (P3 == 0.0f || (wb & 0x80000000u)) sx[k] = sy[k] = sz[k] = 0.0f, iw[k] = 1.0f;
                else {
                    iw[k] = 1.0f / P3;
                    sx[k] = P0 * iw[k], sy[k] = P1 * iw[k], sz[k] = P2 * iw[k];
                    if (m2) {
                        f32 Q2 = Z[2] * x + Z[6] * y + Z[10] * z + Z[14], Q3 = Z[3] * x + Z[7] * y + Z[11] * z + Z[15];
                        sz[k] = Q2 * (1.0f / Q3);
                    }
                }
                o->x[k] = sx[k], o->y[k] = sy[k], o->z[k] = sz[k] * 16.0f, o->w[k] = iw[k];
            }
            o->drawn = 0;
            if (pf & 0x10) {
                f32 cr = (sx[0] - sx[1]) * (sy[2] - sy[1]) - (sx[2] - sx[1]) * (sy[0] - sy[1]);
                if ((s32)(cr * 16.0f) >= 0) { o->why = 1; continue; }
            }
            for (k = 0; k < 4; k++) {
                f32 dx = sx[k] - g[0], dy = sy[k] - g[1], dz = sz[k] - g[2];
                if (!k || dx > mxx) mxx = dx;
                if (!k || dy > mxy) mxy = dy;
                if (!k || dz > mxz) mxz = dz;
                if (!k || dx < mnx) mnx = dx;
                if (!k || dy < mny) mny = dy;
                if (!k || dz < mnz) mnz = dz;
            }
            if (mxx < -a28 || mxy < -a28 || mnx > a28 || mny > a28 || mxx > a29 || mxy > a29 || mnx < -a29 || mny < -a29) {
                o->why = 2;
                continue;
            }
            if (mxz < -a27 || mnz > a27) { o->why = 3; continue; }
            o->drawn = 1, o->why = 0;
            for (k = 0; k < 4; k++) {
                u32 w = qd->st[k], ch;
                for (ch = 0; ch < 4; ch++) {
                    f32 v = (f32)(qd->col[k] >> (8 * ch) & 0xff) * ((f32)(sc >> (8 * ch) & 0xff) * (1.0f / 128.0f)) +
                            (f32)(of >> (8 * ch) & 0xff);
                    f32 lo2 = ch == 3 ? 1.0f : 0.0f;
                    v = v < lo2 ? lo2 : v > 255.0f ? 255.0f : v;
                    o->rgba[k][ch] = (u8)(s32)v;
                }
                o->s[k] = (f32)(s32)((w & 0xffff) + (u32)o0) * (1.0f / 4096.0f);
                o->t[k] = (f32)(s32)((w >> 16) + (u32)o1) * (1.0f / 4096.0f);
            }
        }
    }
}

/* G3b: KH1GpuVertPpp's for the mesh (b3870mesh.h) */
u32 kh1_b3870_gpu_verts(const KH1B3870Mesh *m, KH1GpuVertPpp *v, u32 vcap, u16 *ix, u32 icap) {
    u32 i, k, c;
    if (m->nq * 4 > vcap || m->nq * 6 > icap || m->nq * 4 > 0x10000) return 0;
    for (i = 0; i < m->nq; i++) {
        const KH1B3870Quad *q = &m->quad[i];
        f32 corner[4][3];
        for (k = 0; k < 4; k++)
            for (c = 0; c < 3; c++) corner[k][c] = (f32)m->pos[3 * (q->idx[k] < m->nv ? q->idx[k] : 0) + c];
        for (k = 0; k < 4; k++) {
            KH1GpuVertPpp *o = &v[i * 4 + k];
            __builtin_memcpy(o->q0, corner[0], 12);
            __builtin_memcpy(o->q1, corner[1], 12);
            __builtin_memcpy(o->q2, corner[2], 12);
            __builtin_memcpy(o->q3, corner[3], 12);
            o->s = (f32)(q->st[k] & 0xffff);
            o->t = (f32)(q->st[k] >> 16);
            for (c = 0; c < 4; c++) o->rgba[c] = (u8)(q->col[k] >> (8 * c));
            o->corner = (u8)k;
            o->pad[0] = o->pad[1] = o->pad[2] = 0;
        }
        ix[i * 6] = (u16)(i * 4), ix[i * 6 + 1] = (u16)(i * 4 + 1), ix[i * 6 + 2] = (u16)(i * 4 + 2);
        ix[i * 6 + 3] = (u16)(i * 4 + 1), ix[i * 6 + 4] = (u16)(i * 4 + 2), ix[i * 6 + 5] = (u16)(i * 4 + 3);
    }
    return m->nq * 4;
}

/* ---- #268: why calls are refused, by calls, work and time (docs/native-b3870.md "Why calls are refused") ----
 * The builder (vu0r_native.c) calls kh1_b3870_why_begin before it asks the GPU path (or the host's stand-in) and
 * kh1_b3870_why_end at its end with the call's vertices, quads and commands.  kh1_b3870_gpu_begin / host_begin leave
 * their verdict in kh1_b3870_why_last.  The calls and work are always counted (a few adds a call); the time only with
 * kh1_b3870_why_t (the Vita's config b3870why=1, the host's KH1_HOST_B3870WHY=1): the Vita's process clock, the host's
 * thread CPU clock. */
#ifdef KH1_VITA
#include <psp2/kernel/processmgr.h>
#else
#include <stdlib.h>
#include <time.h>
#endif
u32 kh1_b3870_why_last = B3870_WHY_OFF;
int kh1_b3870_why_t = -1; /* (-1: the host reads KH1_HOST_B3870WHY at the first call; the Vita's 0 unless config) */
u32 kh1_b3870_why_n[B3870_WHY_N][4];   /* calls, vertices, quads, commands */
unsigned long long kh1_b3870_why_ns[B3870_WHY_N];
u32 kh1_b3870_why_big[8]; /* the limits' refusals: max vertices, quads, commands; would fit with 2048 / 32, 4096 / 64,
                           * 16384 (the GPU's u16 indices) / 64, larger; and their quads past 1,024 */
static unsigned long long why_clock(void) {
#ifdef KH1_VITA
    return (unsigned long long)sceKernelGetProcessTimeWide() * 1000ull;
#else
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return (unsigned long long)t.tv_sec * 1000000000ull + (unsigned long long)t.tv_nsec;
#endif
}
/* #440 (docs/native-b3870.md "The GPU path's time, split"): the GPU path's parts on the game thread, timed only with
 * kh1_b3870_why_t (b3870why=1): 0 the key (the walk of the headers and the hash or sample, refused calls too), 1 the
 * mesh made (kh1_b3870_mesh, the GPU vertices, the room), 2 the payload's rows (gm_rows), 3 PPP's batch handed over
 * and the walk's sync (kh1_ppp_barrier, kh1_walk_sync), 4 the hand-over (kh1_vu1_draw and the reserve's marks).  The
 * meshes made by why are always counted: the slot empty, another model in it, this model's words changed, its room
 * gone or the reserve laid out again */
unsigned long long kh1_b3870_part_ns[5];
u32 kh1_b3870_part_n[5];
u32 kh1_b3870_made_n[4];
extern u32 kh1_b3870_key_n[12];
extern int kh1_b3870_key, kh1_b3870_keyn;
extern int kh1_b3870_pos;
extern u32 kh1_b3870_pos_n[3];
#define PT() (kh1_b3870_why_t > 0 ? why_clock() : 0ull)
#define PT_ADD(i, t)                                                                                                   \
    do {                                                                                                               \
        if (t) kh1_b3870_part_ns[i] += why_clock() - (t), kh1_b3870_part_n[i]++;                                       \
    } while (0)
unsigned long long kh1_b3870_why_begin(void) {
    kh1_b3870_why_last = B3870_WHY_OFF;
#ifndef KH1_VITA
    if (kh1_b3870_why_t < 0) kh1_b3870_why_t = getenv("KH1_HOST_B3870WHY") ? atoi(getenv("KH1_HOST_B3870WHY")) != 0 : 0;
#endif
    return kh1_b3870_why_t > 0 ? why_clock() : 0;
}
int kh1_b3870_why_line(char *b, int n, int total);
#ifndef KH1_VITA
/* the host (host/null/main.c has the frame count): the line at the vu0r line's cadence, every 300 frames (at the first
 * call past each 300th; with the stand-in KH1_HOST_B3870GPU or KH1_HOST_B3870WHY), and the run's totals at exit */
unsigned long kh1_host_frame(void) __attribute__((weak));
extern int kh1_b3870_host;
static void why_host_exit(void) {
    char b[1536];
    kh1_b3870_why_line(b, sizeof b, 1);
    printf("kh1-host: %s\n", b);
    fflush(stdout);
}
static void why_host_line(void) {
    static unsigned long last;
    static int reg;
    unsigned long f;
    if ((!kh1_b3870_host && kh1_b3870_why_t <= 0) || !kh1_host_frame) return;
    if (!reg) reg = 1, atexit(why_host_exit), last = kh1_host_frame() / 300;
    f = kh1_host_frame() / 300;
    if (f != last) {
        char b[1536];
        last = f;
        kh1_b3870_why_line(b, sizeof b, 0);
        printf("kh1-host: frame %lu: %s\n", f * 300, b);
    }
}
#else
static void why_host_line(void) {}
#endif
void kh1_b3870_why_end(unsigned long long t0, u32 nv, u32 nq, u32 nc) {
    u32 w = kh1_b3870_why_last < B3870_WHY_N ? kh1_b3870_why_last : B3870_WHY_OFF;
    kh1_b3870_why_n[w][0]++;
    kh1_b3870_why_n[w][1] += nv;
    kh1_b3870_why_n[w][2] += nq;
    kh1_b3870_why_n[w][3] += nc;
    if (kh1_b3870_why_t > 0 && t0) kh1_b3870_why_ns[w] += why_clock() - t0;
    why_host_line();
    if (w >= B3870_WHY_NV && w <= B3870_WHY_NC) {
        u32 big = nv > nq ? nv : nq;
        if (nv > kh1_b3870_why_big[0]) kh1_b3870_why_big[0] = nv;
        if (nq > kh1_b3870_why_big[1]) kh1_b3870_why_big[1] = nq;
        if (nc > kh1_b3870_why_big[2]) kh1_b3870_why_big[2] = nc;
        kh1_b3870_why_big[big <= 2048 && nc <= 32 ? 3 : big <= 4096 && nc <= 64 ? 4 : big <= 16384 && nc <= 64 ? 5 : 6]++;
        kh1_b3870_why_big[7] += nq > 1024 ? nq - 1024 : 0;
    }
}
/* the line (the Vita's watchdog, the host's vu0r cadence): since the last line, or the run's totals with total */
static int tab_line(char *b, int n, int total);
int kh1_b3870_why_line(char *b, int n, int total) {
    static const char *const name[B3870_WHY_N] = {"GPU", "float vertices", "light vectors", "lit normals", "another type",
                                                  "over 1024 vertices", "over 1024 quads", "over 16 commands",
                                                  "no quads", "reserve full", "not asked"};
    static u32 n0[B3870_WHY_N][4], g0[8];
    static unsigned long long t0[B3870_WHY_N];
    u32 d[B3870_WHY_N][4], g[8], i, k, all[4] = {0, 0, 0, 0};
    unsigned long long dt[B3870_WHY_N], tall = 0;
    int o;
    for (i = 0; i < B3870_WHY_N; i++) {
        for (k = 0; k < 4; k++) d[i][k] = kh1_b3870_why_n[i][k] - (total ? 0 : n0[i][k]), all[k] += d[i][k];
        dt[i] = kh1_b3870_why_ns[i] - (total ? 0 : t0[i]), tall += dt[i];
    }
    for (i = 0; i < 8; i++) g[i] = kh1_b3870_why_big[i] - (total || i < 3 ? 0 : g0[i]);
    o = snprintf(b, n, "b3870why%s: %u calls, %u vertices, %u quads%s", total ? " (the run)" : "", all[0], all[1], all[2],
                 kh1_b3870_why_t > 0 ? "" : " (time: b3870why=1 / KH1_HOST_B3870WHY=1)");
    if (kh1_b3870_why_t > 0 && o < n) o += snprintf(b + o, n - o, ", %llu us", tall / 1000ull);
    for (i = 0; i < B3870_WHY_N && o < n; i++) {
        if (!d[i][0]) continue;
        o += snprintf(b + o, n - o, "; %s %u calls %u vertices %u quads %u commands", name[i], d[i][0], d[i][1], d[i][2],
                      d[i][3]);
        if (kh1_b3870_why_t > 0 && o < n)
            o += snprintf(b + o, n - o, " %llu us (%u%%)", dt[i] / 1000ull, tall ? (u32)(dt[i] * 100ull / tall) : 0);
    }
    if ((g[3] | g[4] | g[5] | g[6]) && o < n)
        o += snprintf(b + o, n - o, "; over the limits: the largest %u vertices %u quads %u commands, would fit at "
                      "2048/32 %u, 4096/64 %u, 16384/64 %u, not %u; %u quads past 1024", g[0], g[1], g[2], g[3], g[4],
                      g[5], g[6], g[7]);
    if (kh1_b3870_dbg & 32 && o < n) {
        o += snprintf(b + o, n - o, "; dbg type2 %u cmds %u tris %u dropped %u bad-w %u drawn x %.1f..%.1f y %.1f..%.1f;"
                      " type6 %u cmds %u tris %u dropped %u bad-w %u drawn x %.1f..%.1f y %.1f..%.1f",
                      kh1_b3870_dbg_n[0][0], kh1_b3870_dbg_n[0][1], kh1_b3870_dbg_n[0][2], kh1_b3870_dbg_n[0][3],
                      kh1_b3870_dbg_n[0][4], kh1_b3870_dbg_b[0][0], kh1_b3870_dbg_b[0][1], kh1_b3870_dbg_b[0][2],
                      kh1_b3870_dbg_b[0][3], kh1_b3870_dbg_n[1][0], kh1_b3870_dbg_n[1][1], kh1_b3870_dbg_n[1][2],
                      kh1_b3870_dbg_n[1][3], kh1_b3870_dbg_n[1][4], kh1_b3870_dbg_b[1][0], kh1_b3870_dbg_b[1][1],
                      kh1_b3870_dbg_b[1][2], kh1_b3870_dbg_b[1][3]);
        __builtin_memset(kh1_b3870_dbg_n, 0, sizeof kh1_b3870_dbg_n);
        if (o < n) o += snprintf(b + o, n - o, "; z type2 %g..%g type6 %g..%g", kh1_b3870_dbg_z[0][0], kh1_b3870_dbg_z[0][1],
                                 kh1_b3870_dbg_z[1][0], kh1_b3870_dbg_z[1][1]);
        if (o < n) o += snprintf(b + o, n - o, "; st type2 %g..%g %g..%g type6 %g..%g %g..%g", kh1_b3870_dbg_st[0][0],
                                 kh1_b3870_dbg_st[0][1], kh1_b3870_dbg_st[0][2], kh1_b3870_dbg_st[0][3], kh1_b3870_dbg_st[1][0],
                                 kh1_b3870_dbg_st[1][1], kh1_b3870_dbg_st[1][2], kh1_b3870_dbg_st[1][3]);
        if (&kh1_vita_ppp_n && o < n) {
            o += snprintf(b + o, n - o, "; vita PPP draws %u: natvb %u ring %u (%u vertices)", kh1_vita_ppp_n[0],
                          kh1_vita_ppp_n[1], kh1_vita_ppp_n[2], kh1_vita_ppp_n[3]);
            __builtin_memset(kh1_vita_ppp_n, 0, sizeof kh1_vita_ppp_n);
            if (&kh1_vita_ppp_h && o < n) {
                o += snprintf(b + o, n - o, "; hash at draw: type6 same %u differ %u, type2 same %u differ %u",
                              kh1_vita_ppp_h[0][0], kh1_vita_ppp_h[0][1], kh1_vita_ppp_h[1][0], kh1_vita_ppp_h[1][1]);
                __builtin_memset(kh1_vita_ppp_h, 0, sizeof kh1_vita_ppp_h);
            }
            if (o < n) o += snprintf(b + o, n - o, "; T6 [%s]; T2 [%s]; GS [%s]", kh1_vita_ppp_s[0], kh1_vita_ppp_s[1],
                                     kh1_vita_ppp_s[2]);
            kh1_vita_ppp_s[2][0] = 0; /* (#272: the GS part only when drawn since the last line) */
        }
    }
    { /* #440: the meshes made by why, the key's work, and (b3870why=1) the GPU path's parts */
        static u32 m0[4], k0[12], pn0[5];
        static unsigned long long p0[5];
        u32 dm[4], dk[12], dn[5];
        unsigned long long dp[5];
        for (i = 0; i < 4; i++) dm[i] = kh1_b3870_made_n[i] - (total ? 0 : m0[i]);
        for (i = 0; i < 12; i++) dk[i] = kh1_b3870_key_n[i] - (total ? 0 : k0[i]);
        for (i = 0; i < 5; i++) dp[i] = kh1_b3870_part_ns[i] - (total ? 0 : p0[i]), dn[i] = kh1_b3870_part_n[i] - (total ? 0 : pn0[i]);
        if ((dm[0] | dm[1] | dm[2] | dm[3]) && o < n)
            o += snprintf(b + o, n - o, "; made %u: empty slot %u, another model %u, new words %u, room gone %u",
                          dm[0] + dm[1] + dm[2] + dm[3], dm[0], dm[1], dm[2], dm[3]);
        if (dk[0] && o < n) o += tab_line(b + o, n - o, total); /* #441 */
        if (kh1_b3870_pos_n[0] && o < n) { /* #476 */
            static u32 q0[3];
            o += snprintf(b + o, n - o, "; b3870pos=%d: %u made by the positions, %u checked, %u differ", kh1_b3870_pos,
                          kh1_b3870_pos_n[0] - (total ? 0 : q0[0]), kh1_b3870_pos_n[1] - (total ? 0 : q0[1]),
                          kh1_b3870_pos_n[2] - (total ? 0 : q0[2]));
            if (!total)
                for (i = 0; i < 3; i++) q0[i] = kh1_b3870_pos_n[i];
        }
        if (dk[0] && o < n)
            o += snprintf(b + o, n - o, "; b3870key=%d/%d: %u keyed, %u fast, %u whole; sample: %u taken%s (%u turns), "
                          "%u misses, %u never trusted, %u not quiet, %u words, %u blind; fast misses %u",
                          kh1_b3870_key, kh1_b3870_keyn, dk[0], dk[9], dk[2], dk[1],
                          kh1_b3870_key == 2 ? " (would be)" : "", dk[3], dk[4], dk[5], dk[6], dk[7], dk[8], dk[10]);
        if (kh1_b3870_why_t > 0 && (dn[0] | dn[2]) && o < n)
            o += snprintf(b + o, n - o, "; parts us: key %llu (%u), made %llu (%u), rows %llu (%u), barrier+sync %llu, "
                          "hand-over %llu", dp[0] / 1000ull, dn[0], dp[1] / 1000ull, dn[1], dp[2] / 1000ull, dn[2],
                          dp[3] / 1000ull, dp[4] / 1000ull);
        if (!total) {
            for (i = 0; i < 4; i++) m0[i] = kh1_b3870_made_n[i];
            for (i = 0; i < 12; i++) k0[i] = kh1_b3870_key_n[i];
            for (i = 0; i < 5; i++) p0[i] = kh1_b3870_part_ns[i], pn0[i] = kh1_b3870_part_n[i];
        }
    }
    if (!total) {
        for (i = 0; i < B3870_WHY_N; i++) {
            for (k = 0; k < 4; k++) n0[i][k] = kh1_b3870_why_n[i][k];
            t0[i] = kh1_b3870_why_ns[i];
        }
        for (i = 0; i < 8; i++) g0[i] = kh1_b3870_why_big[i];
    }
    return o < n ? o : n - 1;
}

/* ---- G3b: the GPU path (b3870mesh.h, docs/native-b3870.md) ---- */
#include "platform/natdraw.h"
/* (weak: the host's builder tests link this file without natobj.c, natdraw.c or the walk) */
extern int kh1_vita_gxm_ppp_ok __attribute__((weak));
int kh1_natobj_res_alloc(u32 bytes, u32 *off) __attribute__((weak));
int kh1_natobj_res_full(void) __attribute__((weak));
void kh1_natobj_res_seq(void) __attribute__((weak));
extern u32 kh1_natobj_res_gen __attribute__((weak));
/* #344 (natobj.c, config b3870room=): a room of its own a mesh, given back when the mesh is replaced */
int kh1_natobj_fx_on(void) __attribute__((weak));
int kh1_natobj_fx_alloc(u32 bytes, u32 *off, u32 *id) __attribute__((weak));
int kh1_natobj_fx_live(u32 id) __attribute__((weak));
void kh1_natobj_fx_drawn(u32 id) __attribute__((weak));
void kh1_natobj_fx_free(u32 id) __attribute__((weak));
extern void (*kh1_vu1_draw)(const u32 *q, u32 nqw) __attribute__((weak));
extern u8 *kh1_natvb_mem __attribute__((weak));
extern u8 *kh1_natvb_ixm __attribute__((weak));
void kh1_natvb_ix_put(u32 off, const void *src, u32 bytes) __attribute__((weak)); /* (#505, natdraw.h kh1_natvb_ixc) */
extern u32 kh1_natvb_seq __attribute__((weak));
void kh1_ppp_barrier(void) __attribute__((weak));
void kh1_walk_sync(int why) __attribute__((weak));
u32 kh1_vu0r_hw_rd(u32 a) __attribute__((weak));
void kh1_vu0r_hw_wr(u32 a, u32 v) __attribute__((weak));
extern u8 D_00372EA0[] __attribute__((weak));
extern u8 D_00372EA8[] __attribute__((weak));
int kh1_b3870_dbg; /* (#270 diagnostic: config b3870dbg=) */
int kh1_b3870_gpu; /* config b3870gpu= (the host's 0; the Vita's 1 since 0.0.181: host/vita/main.c config) */
u32 kh1_b3870_gpu_n[6];
#define GM_CMDS 16
#define GM_SETS 128u
#define GM_WAYS 4u
#define GM_TAB (GM_SETS * GM_WAYS)
struct KH1B3870GpuMesh {
    u32 model, verts, hash, gen, nq, ncmd;
    u32 voff, ioff;
    u32 room; /* (#344, b3870room: its room's id in natobj's reserve, kh1_natobj_fx_alloc's; 0 the set's) */
    u32 samp, send, sok, svol; /* (#440, b3870key: the sample, the command list's end, the sample kept, never trusted) */
    u32 fh, vh;                /* (#440, b3870key=2: the fast key and gm_full's vertex part, for the misses) */
    u32 ch, nv, cok;           /* (#476, b3870pos: the command list's own hash, the vertices, whether ch was taken) */
    KH1B3870Cmd cmd[GM_CMDS];
};
static KH1B3870GpuMesh gm_tab[GM_TAB]; /* (set * GM_WAYS + way; the host's stand-in uses it too: never both) */
/* #441 (docs/native-b3870.md "The mesh cache, set-associative"; config b3870tab=, the host's KH1_HOST_B3870TAB): which
 * mesh a call's model has.
 * 1 (the default): GM_SETS sets of GM_WAYS ways, the least recently used way of a full set replaced.  A set's keys are
 *   one 32-byte cache line apart from the meshes (316 bytes each), so a lookup reads one line whatever way it hits.
 * 0: as before, GM_SETS entries of one way (way 0), the old index.
 * b3870tabage= (0 never): a mesh no call asked for in that many frames is dropped and its room given back as a replaced
 *   one's is, GM_AGE_STEP entries looked at a picture; only with b3870tab=1.
 * A way whose key is 0 holds nothing.  A mesh dropped or replaced is never freed here: kh1_natobj_fx_free only marks its
 * room dead with its last draw's seq, and natobj.c gives the bytes back once the GPU is past that seq (no_fr_sweep) */
#define GM_AGE_STEP 16u
typedef struct {
    u32 model[GM_WAYS], verts[GM_WAYS]; /* the keys */
    u32 turn[GM_WAYS], frame[GM_WAYS];  /* the last call that asked for it: its number, its frame */
} GmSet;
static GmSet gm_set[GM_SETS] __attribute__((aligned(32)));
int kh1_b3870_tab = -1; /* (-1: the host reads KH1_HOST_B3870TAB at the first call, else 1) */
int kh1_b3870_tabage = 120;
u32 kh1_b3870_tab_n[4]; /* lookups, ways compared, meshes dropped by age, spare */
static u32 gm_turn, gm_age_f, gm_age_k;
static int tab_mode(void) {
    if (kh1_b3870_tab < 0) {
#ifndef KH1_VITA
        const char *e = getenv("KH1_HOST_B3870TAB"), *a = getenv("KH1_HOST_B3870TABAGE");
        kh1_b3870_tab = e ? atoi(e) != 0 : 1;
        if (a) kh1_b3870_tabage = atoi(a);
#else
        kh1_b3870_tab = 1;
#endif
    }
    return kh1_b3870_tab;
}
/* the entry for (model, verts): the one that holds it, else the one to put it in (an empty way, else the least recently
 * used); marked as used now.  (Not static: tests/host/vu0r_native_test.c) */
u32 kh1_b3870_tab_at(u32 model, u32 verts, u32 frame) {
    GmSet *t;
    u32 k, i, v;
    kh1_b3870_tab_n[0]++;
    if (!tab_mode()) {
        k = ((model >> 4) ^ (verts >> 4) * 2654435761u) & (GM_SETS - 1);
        kh1_b3870_tab_n[1]++;
        t = &gm_set[k], v = 0;
    } else {
        /* (verts is most often model + a small offset: both mixed, and the product's high bits taken) */
        k = (((model >> 4) + (verts >> 4) * 0x9E3779B1u) * 2654435761u) >> 25;
        t = &gm_set[k];
        for (i = 0; i < GM_WAYS; i++)
            if (t->model[i] == model && t->verts[i] == verts) break;
        kh1_b3870_tab_n[1] += i < GM_WAYS ? i + 1 : GM_WAYS;
        v = i;
        if (i == GM_WAYS)
            for (v = 0, i = 0; i < GM_WAYS; i++) {
                if (!t->model[i]) {
                    v = i;
                    break;
                }
                if ((s32)(t->turn[i] - t->turn[v]) < 0) v = i;
            }
    }
    t->turn[v] = ++gm_turn, t->frame[v] = frame;
    return k * GM_WAYS + v;
}
/* entry k holds (model, verts) now, or nothing (0, 0) */
void kh1_b3870_tab_set(u32 k, u32 model, u32 verts) {
    gm_set[k / GM_WAYS].model[k % GM_WAYS] = model, gm_set[k / GM_WAYS].verts[k % GM_WAYS] = verts;
}
/* the next entry that no call asked for in kh1_b3870_tabage frames (its key taken out), GM_TAB when none of this
 * picture's GM_AGE_STEP is; called until then */
u32 kh1_b3870_tab_old(u32 frame) {
    static u32 left;
    if (kh1_b3870_tabage <= 0 || !tab_mode()) return GM_TAB;
    if (frame != gm_age_f) gm_age_f = frame, left = GM_AGE_STEP;
    while (left) {
        u32 k = gm_age_k;
        GmSet *t = &gm_set[k / GM_WAYS];
        left--, gm_age_k = (k + 1) % GM_TAB;
        if (t->model[k % GM_WAYS] && frame - t->frame[k % GM_WAYS] > (u32)kh1_b3870_tabage) {
            kh1_b3870_tab_set(k, 0, 0);
            kh1_b3870_tab_n[2]++;
            return k;
        }
    }
    return GM_TAB;
}
static s16 gm_pos[3 * 1024];
static KH1B3870Cmd gm_cmds[GM_CMDS];
static KH1B3870Quad gm_quads[1024];
/* #268: a call's key without building its mesh.  The host's di3scene profile with type 2 taken had gm_hash (each
 * call's mesh hashed byte by byte, 480 triangles' worth) at 3.5 % of the game thread and kh1_b3870_mesh at 1.3 %, more
 * than the builder left.  gm_walk takes kh1_b3870_mesh's form and limit checks (the same verdicts, kh1_b3870_mesh_why)
 * walking only the command headers; gm_full hashes the model's own words: the vertex list's halfwords and the command
 * list as 32-bit words, from its start to its end.  The mesh is built only when that key is not the cached one. */
typedef struct {
    u32 vl, nv, t0, t8, nq, nc, hd; /* hd: the command headers' words, hashed on the walk */
} GmWalk;
static int gm_walk(u32 s2, u32 prm, GmWalk *w) {
    u32 flags = LW(prm), vl = LW(prm + 56), t8, nc = 0, nq = 0, hd = 2166136261u;
    u32 nv = LHU(s2 + 18);
    if (flags & 0x400) MESH_WHY(B3870_WHY_FLOAT, 1);
    if (flags & 0x40) MESH_WHY(B3870_WHY_LIGHT, 1);
    if (LH(s2 + 20) != 0 && !(flags & 0x20)) MESH_WHY(B3870_WHY_LIT, 1);
    if (!vl) vl = s2 + LW(s2 + 8);
    if (nv > 1024) MESH_WHY(B3870_WHY_NV, 1);
    for (w->t0 = t8 = s2 + LW(s2 + 4);;) {
        s32 cmd = (s8)P8(t8)[1], n;
        if ((u64)(s64)cmd >= 33 || (cmd >= 8 && cmd != 32)) break;
        if (cmd != 6 && (cmd != 2 || !tri_on())) MESH_WHY(B3870_WHY_TYPE, 1);
        n = LH(t8 + 2);
        if (n < 0) MESH_WHY(B3870_WHY_TYPE, 1);
        if (nc == GM_CMDS) MESH_WHY(B3870_WHY_NC, 1);
        if (nq + (u32)n > 1024) MESH_WHY(B3870_WHY_NQ, 1);
        hd = (hd ^ LW(t8)) * 16777619u, hd = (hd ^ LW(t8 + 4)) * 16777619u;
        hd = (hd ^ LW(t8 + 8)) * 16777619u, hd = (hd ^ LW(t8 + 12)) * 16777619u;
        nc++, nq += (u32)n;
        t8 += 16 + (u32)n * (cmd == 2 ? 32 : 40);
    }
    if (!nq) MESH_WHY(B3870_WHY_EMPTY, 1);
    w->vl = vl, w->nv = nv, w->t8 = t8, w->nq = nq, w->nc = nc, w->hd = hd;
    kh1_b3870_mesh_why = B3870_WHY_GPU;
    return 0;
}
static u32 gm_full(const GmWalk *w) {
    u32 h = 2166136261u, i;
    for (i = 0; i < w->nv * 3; i++) h = (h ^ LHU(w->vl + 2 * i)) * 16777619u;
    for (i = w->t0; i < w->t8; i += 4) h = (h ^ LW(i)) * 16777619u;
    return h ^ w->nq * 31u ^ w->nc;
}
/* #440 (docs/native-b3870.md "The cheap key"; config b3870key=, the host's KH1_HOST_B3870KEY; 1 the default): the
 * full hash above was ~890 guest reads a call of the room-5 storm event's ~90 vertices and ~62 quads, every picture,
 * one serial FNV-1a step (a multiply's latency) a halfword or word.
 * 1: gm_fast, the same words (the vertex list's 6 bytes a vertex, the command list from its start to its end) read as
 *    32-bit words through one host pointer each, in four FNV-1a lanes (word i into lane i % 4), the lanes folded at
 *    the end.  Each lane's xor-then-multiply by an odd number is one-to-one in each word, so a change of any one word
 *    always changes the key, as gm_full's; the four chains overlap.  No sample, no trust rules.
 * 3: (opt-in) a slot that holds this model (the same model and vertex-list addresses, the same command list's extent,
 *    quads and commands) takes the call as unchanged by a sample: the command headers (read by the walk anyway), every
 *    7th vertex halfword and every 7th command-list word, and the last of both.  Not taken by the sample: within 60
 *    frames of a room change or a disc read (gsmem.c kh1_gsmem_trust_quiet_at), the slot's frame of b3870keyn (16,
 *    staggered by the slot) to be hashed whole, and a slot whose whole hash once changed while its sample did not.
 *    Check mode found it blind once in Deep Jungle (docs/native-b3870.md), so it is not the default.
 * 2: check mode: gm_full decides (as 0) and gm_fast and the sample are judged against it: the calls whose fast key
 *    or sample found the slot's model the same while gm_full did not are counted (the b3870why line's misses), and
 *    the first 16 of them logged (b3870keymiss: the model, the frame, which part changed).
 * 0: gm_full every call, as before */
int kh1_b3870_key = -1;  /* (-1: the host reads KH1_HOST_B3870KEY at the first call, else 1) */
int kh1_b3870_keyn = 16; /* (the host's KH1_HOST_B3870KEYN) */
u32 kh1_b3870_key_n[12]; /* keyed calls; 3: taken by the sample (2: would be); gm_full's; 3: whole on the slot's turn;
                          * the sample's misses (2: it would have taken a changed model; 3: a turn found a change it
                          * did not); slots marked never-trusted; not quiet; the sample's words read; the sample blind
                          * (its words the same, gm_full's not, any rule); gm_fast's; gm_fast's misses (2); spare */
int kh1_gsmem_trust_quiet_at(u32 frame, u32 *was, u32 *since) __attribute__((weak));
extern void kh1_vita_log(const char *fmt, ...) __attribute__((weak));
static u32 gk_was = ~0u, gk_since;
static int key_mode(void) {
    if (kh1_b3870_key < 0) {
#ifndef KH1_VITA
        const char *e = getenv("KH1_HOST_B3870KEY"), *n = getenv("KH1_HOST_B3870KEYN");
        kh1_b3870_key = e ? atoi(e) : 1;
        if (n && atoi(n) > 0) kh1_b3870_keyn = atoi(n);
#else
        kh1_b3870_key = 1;
#endif
    }
    return kh1_b3870_key;
}
/* gm_fast's lanes over n bytes at p (a tail of 1-3 bytes zero-padded into lane 1) */
static void fast_lanes(u32 *l, const u8 *p, u32 n) {
    u32 a = l[0], b = l[1], c = l[2], d = l[3], i, w0, w1, w2, w3;
    for (i = 0; i + 16 <= n; i += 16) {
        __builtin_memcpy(&w0, p + i, 4), __builtin_memcpy(&w1, p + i + 4, 4);
        __builtin_memcpy(&w2, p + i + 8, 4), __builtin_memcpy(&w3, p + i + 12, 4);
        a = (a ^ w0) * 16777619u, b = (b ^ w1) * 16777619u, c = (c ^ w2) * 16777619u, d = (d ^ w3) * 16777619u;
    }
    for (; i + 4 <= n; i += 4) __builtin_memcpy(&w0, p + i, 4), a = (a ^ w0) * 16777619u;
    if (i < n) w0 = 0, __builtin_memcpy(&w0, p + i, n - i), b = (b ^ w0 ^ 0x9E3779B9u) * 16777619u;
    l[0] = a, l[1] = b, l[2] = c, l[3] = d;
}
static u32 rotl32(u32 x, u32 r) { return x << r | x >> (32 - r); }
static u32 fast_fold(const u32 *l) { return l[0] ^ rotl32(l[1], 8) ^ rotl32(l[2], 16) ^ rotl32(l[3], 24); }
/* #476 (docs/native-b3870.md "Only the positions change"; config b3870pos=, the host's KH1_HOST_B3870POS): a mesh whose
 * vertex list alone changed (98 % of room 5's storm event's builds) is made by pos_make, without kh1_b3870_mesh's copy.
 * 1 (the default); 0: every mesh by kh1_b3870_mesh and kh1_b3870_gpu_verts, as before; 2: check mode, each such mesh
 * built whole too and compared.  Only with b3870key=1, whose hash then keeps the command list's part apart */
int kh1_b3870_pos = -1;  /* (-1: the host reads KH1_HOST_B3870POS at the first call, else 1) */
u32 kh1_b3870_pos_n[3]; /* meshes made by the positions, checked, differing */
static int pos_mode(void) {
    if (kh1_b3870_pos < 0) {
#ifndef KH1_VITA
        const char *e = getenv("KH1_HOST_B3870POS");
        kh1_b3870_pos = e ? atoi(e) : 1;
#else
        kh1_b3870_pos = 1;
#endif
    }
    return kh1_b3870_pos;
}
/* gm_fast with the two parts hashed apart (*ch the command list's): each part's one-word change changes that part's hash,
 * so the key, as gm_fast's */
static u32 gm_fast2(const GmWalk *w, u32 *ch) {
    u32 l[4] = {2166136261u, 0x811C9DC6u, 0x27D4EB2Fu, 0x165667B1u}, v;
    fast_lanes(l, (const u8 *)VR_P(w->vl), w->nv * 6);
    v = (fast_fold(l) ^ w->nv) * 16777619u;
    l[0] = 2166136261u, l[1] = 0x811C9DC6u, l[2] = 0x27D4EB2Fu, l[3] = 0x165667B1u;
    fast_lanes(l, (const u8 *)VR_P(w->t0), w->t8 - w->t0);
    *ch = fast_fold(l) ^ w->nq * 31u ^ w->nc;
    kh1_b3870_key_n[9]++;
    return v ^ *ch;
}
static u32 gm_fast(const GmWalk *w) {
    u32 l[4] = {2166136261u, 0x811C9DC6u, 0x27D4EB2Fu, 0x165667B1u};
    fast_lanes(l, (const u8 *)VR_P(w->vl), w->nv * 6);
    l[0] = rotl32(l[0], 5) ^ w->nv; /* (the vertices' bytes apart from the commands') */
    fast_lanes(l, (const u8 *)VR_P(w->t0), w->t8 - w->t0);
    kh1_b3870_key_n[9]++;
    return fast_fold(l) ^ w->nq * 31u ^ w->nc;
}
static u32 gm_vpart(const GmWalk *w) { /* (check mode's log: the vertices' part of gm_full) */
    u32 h = 2166136261u, i;
    for (i = 0; i < w->nv * 3; i++) h = (h ^ LHU(w->vl + 2 * i)) * 16777619u;
    return h;
}
static u32 gm_sample(const GmWalk *w) {
    u32 h = w->hd ^ w->nq * 31u ^ w->nc, i, nh = w->nv * 3, nw = (w->t8 - w->t0) / 4, r = 4;
    for (i = 0; i < nh; i += 7) h = (h ^ LHU(w->vl + 2 * i)) * 16777619u;
    if (nh) h = (h ^ LHU(w->vl + 2 * (nh - 1))) * 16777619u;
    for (i = 0; i < nw; i += 7) h = (h ^ LW(w->t0 + 4 * i)) * 16777619u;
    if (nw) h = (h ^ LW(w->t0 + 4 * (nw - 1))) * 16777619u;
    r += (nh + 6) / 7 + 1 + (nw + 6) / 7 + 1;
    kh1_b3870_key_n[7] += r;
    return h;
}
/* the call's key for slot g (gm_tab's index k), and (*took) whether the sample took it as the slot's;
 * k->s, fh, vh: the sample, the fast key and the vertices' part, kept by gm_keep when the slot holds this mesh */
typedef struct {
    u32 s, fh, vh, ch, cok; /* (ch, cok: #476) */
} GmKeep;
unsigned long kh1_host_frame(void) __attribute__((weak));
static u32 gm_key(KH1B3870GpuMesh *g, u32 k, u32 s2, const GmWalk *w, GmKeep *kp, int *took) {
    int mode = key_mode(), here, same, can, turn = 0, fsame;
    u32 h, f;
    *took = 0;
    kp->s = kp->fh = kp->vh = kp->ch = kp->cok = 0;
    kh1_b3870_key_n[0]++;
    if (mode == 1 && pos_mode()) {
        kp->cok = 1;
        return gm_fast2(w, &kp->ch);
    }
    if (mode == 1) return gm_fast(w);
    if (!mode) {
        kh1_b3870_key_n[2]++;
        return gm_full(w);
    }
    here = g->sok && g->model == s2 && g->verts == w->vl && g->send == w->t8 && g->nq == w->nq && g->ncmd == w->nc;
    kp->s = gm_sample(w);
    same = here && kp->s == g->samp;
    can = same && !g->svol;
    f = kh1_host_frame ? (u32)kh1_host_frame() : 0;
    if (can && &kh1_gsmem_trust_quiet_at && !kh1_gsmem_trust_quiet_at(f, &gk_was, &gk_since)) can = 0, kh1_b3870_key_n[6]++;
    if (can && (kh1_b3870_keyn <= 1 || !((f + k) % (u32)kh1_b3870_keyn))) can = 0, turn = 1;
    if (can) kh1_b3870_key_n[1]++;
    if (can && mode == 3) {
        *took = 1;
        return g->hash;
    }
    h = gm_full(w);
    kh1_b3870_key_n[2]++;
    if (turn) {
        kh1_b3870_key_n[3]++;
        if (h != g->hash) {
            if (mode == 3) kh1_b3870_key_n[4]++; /* (found late: the sample took it since its last turn) */
            g->svol = 1, kh1_b3870_key_n[5]++;
        }
    }
    if (mode != 2) return h;
    kp->fh = gm_fast(w), kp->vh = gm_vpart(w);
    fsame = here && kp->fh == g->fh;
    if (can && h != g->hash) kh1_b3870_key_n[4]++;
    if (same && h != g->hash) kh1_b3870_key_n[8]++;
    if (fsame && h != g->hash) kh1_b3870_key_n[10]++;
    if (((same || fsame) && h != g->hash)) {
        static u32 said;
        if (said < 16) {
            said++;
#ifdef KH1_VITA
            if (kh1_vita_log)
                kh1_vita_log("kh1-vita: b3870keymiss: frame %u model %08x verts %08x nv %u nq %u nc %u: %s%s, the %s changed\n",
                             f, s2, w->vl, w->nv, w->nq, w->nc, same ? "the sample" : "", fsame ? " the fast key" : "",
                             kp->vh != g->vh ? "vertices" : "command list");
#else
            printf("kh1-host: b3870keymiss: frame %u model %08x verts %08x nv %u nq %u nc %u: %s%s, the %s changed\n", f, s2,
                   w->vl, w->nv, w->nq, w->nc, same ? "the sample" : "", fsame ? " the fast key" : "",
                   kp->vh != g->vh ? "vertices" : "command list");
#endif
        }
    }
    return h;
}
/* #441: the why line's part: the table, the ways compared a call, the meshes it holds now (their vertices' and indices'
 * bytes) and those dropped by age */
static int tab_line(char *b, int n, int total) {
    static u32 n0[4];
    u32 d[4], i, live = 0, by = 0;
    for (i = 0; i < 4; i++) d[i] = kh1_b3870_tab_n[i] - (total ? 0 : n0[i]);
    if (!total)
        for (i = 0; i < 4; i++) n0[i] = kh1_b3870_tab_n[i];
    for (i = 0; i < GM_TAB; i++) {
        const KH1B3870GpuMesh *g = &gm_tab[i];
        if (!g->nq || (g->room && !kh1_natobj_fx_live(g->room))) continue;
        live++, by += g->nq * (4 * (u32)sizeof(KH1GpuVertPpp) + 12) + 64;
    }
    return snprintf(b, n, "; b3870tab=%d/%d: %u lookups, %u.%02u ways a lookup, %u meshes held (%u KiB), %u dropped by age",
                    kh1_b3870_tab, kh1_b3870_tabage, d[0], d[0] ? d[1] / d[0] : 0,
                    d[0] ? (u32)((u64)(d[1] % d[0]) * 100 / d[0]) : 0, live, by >> 10, d[2]);
}
/* the slot holds the call's mesh (found or just built): what gm_key needs next time */
static void gm_keep(KH1B3870GpuMesh *g, const GmWalk *w, const GmKeep *kp, int fresh) {
    if (fresh) g->svol = 0;
    g->samp = kp->s, g->fh = kp->fh, g->vh = kp->vh, g->send = w->t8, g->sok = kh1_b3870_key >= 2;
    g->ch = kp->ch, g->nv = w->nv, g->cok = kp->cok;
}
/* #476: entry g (reason: why its mesh is made, kh1_b3870_made_n's) has this call's command list, so only the vertex list
 * differs: g->cmd and the index list stay as they are */
static int pos_can(const KH1B3870GpuMesh *g, const GmWalk *w, const GmKeep *kp, u32 reason) {
    return reason >= 2 && kp->cok && g->cok && g->ch == kp->ch && g->nv == w->nv && w->nv && !(kh1_b3870_dbg & 128);
}
/* the index list of any mesh (kh1_b3870_gpu_verts'), in cached memory */
static const u16 *pos_ix(void) {
    static u16 ix[1024 * 6];
    u32 i;
    if (!ix[1])
        for (i = 0; i < 1024; i++) {
            ix[i * 6] = (u16)(i * 4), ix[i * 6 + 1] = (u16)(i * 4 + 1), ix[i * 6 + 2] = (u16)(i * 4 + 2);
            ix[i * 6 + 3] = (u16)(i * 4 + 1), ix[i * 6 + 4] = (u16)(i * 4 + 2), ix[i * 6 + 5] = (u16)(i * 4 + 3);
        }
    return ix;
}
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif
/* the vertices of g's mesh with the vertex list as it is now.  A vertex holds its quad's four corners, so the new room
 * needs all 64 bytes of each; the 16 that did not change (ST, colour, corner) are taken from the command list's records,
 * which the key has just read, not from the old room, whose memory the CPU reads uncached */
static void pos_make(const KH1B3870GpuMesh *g, const GmWalk *w, KH1GpuVertPpp *o) {
    static f32 pf[1024 + 4][4] __attribute__((aligned(16)));
    const u8 *p = (const u8 *)VR_P(w->vl), *t = (const u8 *)VR_P(w->t0);
    u32 i = 0, k, c;
#ifdef __ARM_NEON
    static const u32 cn[4] = {0, 1, 2, 3};
    const uint32x4_t corner = vld1q_u32(cn);
    for (; i + 4 <= w->nv; i += 4) {
        int16x4x3_t a = vld3_s16((const s16 *)(const void *)(p + i * 6));
        float32x4x4_t f;
        f.val[0] = vcvtq_f32_s32(vmovl_s16(a.val[0])), f.val[1] = vcvtq_f32_s32(vmovl_s16(a.val[1]));
        f.val[2] = vcvtq_f32_s32(vmovl_s16(a.val[2])), f.val[3] = vdupq_n_f32(0.0f);
        vst4q_f32(pf[i], f);
    }
#endif
    for (; i < w->nv; i++)
        for (k = 0; k < 3; k++) {
            s16 h;
            __builtin_memcpy(&h, p + i * 6 + k * 2, 2);
            pf[i][k] = (f32)h;
        }
    for (c = 0; c < w->nc; c++) {
        u32 n = g->cmd[c].nq, tri = g->cmd[c].pad == 2;
        for (t += 16, i = 0; i < n; i++, t += tri ? 32 : 40, o += 4) {
            KH1B3870Quad q;
            const f32 *v[4];
            if (tri) { /* (kh1_b3870_mesh's: the third corner twice) */
                __builtin_memcpy(q.col, t, 12), __builtin_memcpy(q.idx, t + 12, 6), __builtin_memcpy(q.st, t + 20, 12);
                q.col[3] = q.col[2], q.idx[3] = q.idx[2], q.st[3] = q.st[2];
            } else
                __builtin_memcpy(q.col, t, 16), __builtin_memcpy(q.idx, t + 16, 8), __builtin_memcpy(q.st, t + 24, 16);
            for (k = 0; k < 4; k++) v[k] = pf[q.idx[k] < w->nv ? q.idx[k] : 0];
#ifdef __ARM_NEON
            {
                float32x4_t a = vld1q_f32(v[0]), b = vld1q_f32(v[1]), cc = vld1q_f32(v[2]), d = vld1q_f32(v[3]);
                float32x4_t r0 = vsetq_lane_f32(v[1][0], a, 3);
                float32x4_t r1 = vcombine_f32(vget_low_f32(vextq_f32(b, b, 1)), vget_low_f32(cc));
                float32x4_t r2 = vextq_f32(vdupq_lane_f32(vget_high_f32(cc), 0), d, 3);
                uint16x8_t st = vld1q_u16((const u16 *)(const void *)q.st);
                float32x4_t s0 = vcvtq_f32_u32(vmovl_u16(vget_low_u16(st))), s1 = vcvtq_f32_u32(vmovl_u16(vget_high_u16(st)));
                uint32x4x2_t cz = vzipq_u32(vld1q_u32(q.col), corner);
                float32x4_t z0 = vreinterpretq_f32_u32(cz.val[0]), z1 = vreinterpretq_f32_u32(cz.val[1]);
                f32 *f = (f32 *)(void *)o;
#define PUT(at, tail) vst1q_f32(f + (at), r0), vst1q_f32(f + (at) + 4, r1), vst1q_f32(f + (at) + 8, r2), vst1q_f32(f + (at) + 12, tail)
                PUT(0, vcombine_f32(vget_low_f32(s0), vget_low_f32(z0)));
                PUT(16, vcombine_f32(vget_high_f32(s0), vget_high_f32(z0)));
                PUT(32, vcombine_f32(vget_low_f32(s1), vget_low_f32(z1)));
                PUT(48, vcombine_f32(vget_high_f32(s1), vget_high_f32(z1)));
#undef PUT
            }
#else
            for (k = 0; k < 4; k++) {
                __builtin_memcpy(o[k].q0, v[0], 12), __builtin_memcpy(o[k].q1, v[1], 12);
                __builtin_memcpy(o[k].q2, v[2], 12), __builtin_memcpy(o[k].q3, v[3], 12);
                o[k].s = (f32)(q.st[k] & 0xffff), o[k].t = (f32)(q.st[k] >> 16);
                __builtin_memcpy(o[k].rgba, &q.col[k], 4);
                o[k].corner = (u8)k, o[k].pad[0] = o[k].pad[1] = o[k].pad[2] = 0;
            }
#endif
        }
    }
}
/* check mode (b3870pos=2): the mesh pos_make left at v (its indices at ix, g->cmd) against the whole mesh built aside */
static void pos_check(const KH1B3870GpuMesh *g, u32 s2, u32 prm, const GmWalk *w, const KH1GpuVertPpp *v, const u16 *ix) {
    static KH1GpuVertPpp *cv;
    static u16 *ci;
    static u32 said;
    KH1B3870Mesh m;
    int bad;
    if (!cv) cv = (KH1GpuVertPpp *)malloc(1024 * 4 * sizeof *cv), ci = (u16 *)malloc(1024 * 6 * 2);
    if (!cv || !ci) return; /* (not counted as checked) */
    m.pos = gm_pos, m.cmd = gm_cmds, m.quad = gm_quads, m.vcap = 1024, m.ccap = GM_CMDS, m.qcap = 1024;
    bad = kh1_b3870_mesh(s2, prm, &m) != KH1_B3870_MESH_OK || m.nq != w->nq || m.ncmd != w->nc ||
          !kh1_b3870_gpu_verts(&m, cv, 1024 * 4, ci, 1024 * 6);
    if (!bad)
        bad = __builtin_memcmp(cv, v, m.nq * 4 * sizeof *cv) ? 2 : __builtin_memcmp(ci, ix, m.nq * 12) ? 3 :
              __builtin_memcmp(m.cmd, g->cmd, m.ncmd * sizeof *m.cmd) ? 4 : 0;
    kh1_b3870_pos_n[1]++;
    if (!bad) return;
    kh1_b3870_pos_n[2]++;
    if (said++ < 16) {
#ifdef KH1_VITA
        if (kh1_vita_log)
            kh1_vita_log("kh1-vita: b3870pos: model %08x verts %08x nq %u: the %s differ\n", s2, w->vl, w->nq,
                         bad == 1 ? "forms" : bad == 2 ? "vertices" : bad == 3 ? "indices" : "commands");
#else
        printf("kh1-host: b3870pos: model %08x verts %08x nq %u: the %s differ\n", s2, w->vl, w->nq,
               bad == 1 ? "forms" : bad == 2 ? "vertices" : bad == 3 ? "indices" : "commands");
#endif
    }
}
static const KH1B3870GpuMesh *gpu_begin(u32 s2, u32 prm);
/* ---- #284 diagnostics (b3870dbg bits, 0 the default; docs/native-b3870.md "b3870gpu=1 against b3870gpu=0") ----
 * 256: a line per picture with b3870 calls (b3870pic: the frame, the calls, those on the GPU, those refused for a full
 *      reserve, and two order-sensitive hashes: h over each call's model address, its 80 prm bytes and its two matrices'
 *      64 bytes each, hm over the model addresses and prm flags only);
 * 512: every call refused after it is traced (the CPU path with b3870gpu=1: the reference run for 256's hashes);
 * 1024: a call on the GPU path also writes the scratchpad's vertex table (LW(prm +4)) as the CPU path's projection does;
 * 2048: a line per call (b3870call) in the frames W .. W+3, W = (b3870dbg >> 16) x 8;
 * 4096: a command on the GPU path kicks its header again on channel 2 once per batch the CPU path would send
 *      (ceil(quads / 8)), so the channel's sends and their handlers run as often as the CPU path's (the GS state the
 *      same, the header resent);
 * 8192: the type-2 bits 2, 4, 8 and 16 (kh1_b3870_gpu_cmd) act on type 6's payloads too;
 * 16384: calls with a z matrix (prm +68) refused (the CPU path);
 * 32768 (without 2048): the model whose (address >> 4) & 0x7fff is b3870dbg >> 16 refused (the CPU path) */
extern void kh1_vita_log(const char *fmt, ...) __attribute__((weak));
unsigned long kh1_host_frame(void) __attribute__((weak));
static unsigned long tr_f = ~0ul;
static u32 tr_n, tr_g, tr_full, tr_h, tr_hm;
#ifdef KH1_VITA
#define TR_SAY(...) do { if (kh1_vita_log) kh1_vita_log(__VA_ARGS__); } while (0)
#define TR_PRE "kh1-vita: "
#else
#define TR_SAY(...) printf(__VA_ARGS__)
#define TR_PRE "kh1-host: "
#endif
static u32 tr_fnv(u32 h, u32 w) { return (h ^ w) * 16777619u; }
static void tr_call(u32 s2, u32 prm, int gpu, u32 why) {
    unsigned long f = kh1_host_frame ? kh1_host_frame() : 0, w0 = (unsigned long)((u32)kh1_b3870_dbg >> 16) * 8ul;
    u32 h = 2166136261u, i, m;
    if (f != tr_f) {
        if (tr_n && kh1_b3870_dbg & 256)
            TR_SAY(TR_PRE "b3870pic f=%lu n=%u gpu=%u full=%u h=%08x hm=%08x\n", tr_f, tr_n, tr_g, tr_full, tr_h, tr_hm);
        tr_f = f, tr_n = tr_g = tr_full = 0, tr_h = tr_hm = 2166136261u;
    }
    h = tr_fnv(h, s2);
    for (i = 0; i < 80; i += 4) h = tr_fnv(h, LW(prm + i));
    if ((m = LW(prm + 32)) != 0)
        for (i = 0; i < 64; i += 4) h = tr_fnv(h, LW(m + i));
    if ((m = LW(prm + 68)) != 0)
        for (i = 0; i < 64; i += 4) h = tr_fnv(h, LW(m + i));
    tr_h = tr_fnv(tr_h, h);
    tr_hm = tr_fnv(tr_fnv(tr_hm, s2), LW(prm));
    if (kh1_b3870_dbg & 2048 && f >= w0 && f < w0 + 4) {
        u32 t8 = s2 + LW(s2 + 4), ty = 0, nq = 0, nc = 0, tex = 0;
        for (;;) {
            s32 cmd = (s8)P8(t8)[1], n = LH(t8 + 2);
            if ((u64)(s64)cmd >= 33 || (cmd >= 8 && cmd != 32) || nc >= 16) break;
            if (!nc) tex = LW(t8 + 8);
            ty |= 1u << (cmd & 31), nq += n > 0 ? (u32)n : 0, nc++;
            t8 += cmd == 32 ? 32 : 16;
            t8 += (u32)(n > 0 ? n : 0) * (cmd == 0 ? 20 : cmd == 1 ? 28 : cmd == 2 || cmd == 32 ? 32 : cmd == 3 ? 40 :
                                          cmd == 4 ? 24 : cmd == 5 ? 32 : cmd == 6 ? 40 : 48);
        }
        TR_SAY(TR_PRE "b3870call f=%lu i=%u s2=%08x key=%u fl=%08x mfl=%08x nv=%u cmds=%u types=%x quads=%u tex=%08x "
               "m2=%d sc=%08x of=%08x h=%08x gpu=%d why=%u\n", f, tr_n, s2, s2 >> 4 & 0x7fff, LW(prm), LW(s2),
               (u32)LHU(s2 + 18), nc, ty, nq, tex, LW(prm + 68) != 0, LW(prm + 24), LW(prm + 28), h, gpu, why);
    }
    tr_n++, tr_g += gpu != 0, tr_full += why == B3870_WHY_FULL;
}
/* 1024: the CPU path's vertex table (vu0r_native.c's projection, kh1_b3870_ref's): each s16 vertex by M24, x / w, w's
 * reciprocal in w, z through M20 when given; (0, 0, 0, 1) behind the eye */
static void tr_table(u32 s2, u32 prm) {
    V4 v0 = v4_ld(PlatVu0.vf[0]), M24[4], M20[4], v28 = v0;
    u32 mx = LW(prm + 32), m2 = LW(prm + 68), vl = LW(prm + 56), r7 = LW(prm + 4), i, k, nv = LHU(s2 + 18);
    f32 q;
    if (!vl) vl = s2 + LW(s2 + 8);
    for (k = 0; k < 4; k++) M24[k] = LQ(mx + 16 * k);
    if (m2)
        for (k = 0; k < 4; k++) M20[k] = LQ(m2 + 16 * k);
    for (i = 0; i < nv; i++, r7 += 16) {
        V4 v29 = v4_words((u32)(s32)LH(vl + i * 6), (u32)(s32)LH(vl + i * 6 + 2), (u32)(s32)LH(vl + i * 6 + 4), 0), v31, v30,
           acc, e = v0;
        v28 = v4_mrg(14, v4_itof(v29, 0), v28);
        acc = v4_mul(M24[0], v4_bc(v28, 0));
        acc = v4_madd(acc, M24[1], v4_bc(v28, 1));
        acc = v4_madd(acc, M24[2], v4_bc(v28, 2));
        v31 = v4_madd(acc, M24[3], v4_bc(v28, 3));
        q = v4_div(v4_w(v0), v4_w(v31));
        if (!v4_wbad(v31)) {
            e = v4_mrg(14, v4_mul(v31, v4_dup(q)), v29);
            e = v4_mrg(1, v4_mul(v0, v4_dup(q)), e);
            if (m2) {
                acc = v4_mul(M20[0], v4_bc(v28, 0));
                acc = v4_madd(acc, M20[1], v4_bc(v28, 1));
                acc = v4_madd(acc, M20[2], v4_bc(v28, 2));
                v30 = v4_madd(acc, M20[3], v4_bc(v28, 3));
                q = v4_div(v4_w(v0), v4_w(v30));
                e = v4_mrg(2, v4_mul(v30, v4_dup(q)), e);
            }
        }
        v4_st(VR_P(r7 & ~15u), e);
    }
}
const KH1B3870GpuMesh *kh1_b3870_gpu_begin(u32 s2, u32 prm) {
    const KH1B3870GpuMesh *g;
    if (!(kh1_b3870_dbg & (256 | 512 | 1024 | 2048 | 16384 | 32768))) return gpu_begin(s2, prm);
    if (kh1_b3870_dbg & 512 || (kh1_b3870_dbg & 16384 && LW(prm + 68)) ||
        (kh1_b3870_dbg & 32768 && !(kh1_b3870_dbg & 2048) && (s2 >> 4 & 0x7fff) == ((u32)kh1_b3870_dbg >> 16 & 0x7fff))) {
        kh1_b3870_why_last = B3870_WHY_OFF;
        kh1_b3870_gpu_n[5]++;
        tr_call(s2, prm, 0, B3870_WHY_OFF);
        return 0;
    }
    g = gpu_begin(s2, prm);
    if (g && kh1_b3870_dbg & 1024) tr_table(s2, prm);
    tr_call(s2, prm, g != 0, kh1_b3870_why_last);
    return g;
}
static const KH1B3870GpuMesh *gpu_begin(u32 s2, u32 prm) {
    KH1B3870Mesh m;
    KH1B3870GpuMesh *g;
    GmWalk w;
    u32 h, k, vb, ib, off, vl, room = 0, f;
    GmKeep smp;
    int rm, took; /* (#344: rooms one a mesh) */
    unsigned long long t0, t1;
    if (!kh1_b3870_gpu || !&kh1_vita_gxm_ppp_ok || !kh1_vita_gxm_ppp_ok || !&kh1_vu1_draw || !kh1_vu1_draw ||
        !&kh1_natobj_res_alloc || !&kh1_natvb_mem || !kh1_natvb_mem) {
        kh1_b3870_why_last = B3870_WHY_OFF;
        kh1_b3870_gpu_n[5]++;
        return 0;
    }
    if (&kh1_natobj_res_full && kh1_natobj_res_full()) { /* (full: no draw from it until laid out again) */
        kh1_b3870_why_last = B3870_WHY_FULL;
        kh1_b3870_gpu_n[2]++;
        return 0;
    }
    t0 = PT();
    if (gm_walk(s2, prm, &w)) {
        kh1_b3870_why_last = kh1_b3870_mesh_why;
        kh1_b3870_gpu_n[1]++;
        PT_ADD(0, t0);
        return 0;
    }
    vl = w.vl;
    rm = &kh1_natobj_fx_on && kh1_natobj_fx_on();
    f = kh1_host_frame ? (u32)kh1_host_frame() : 0;
    while ((k = kh1_b3870_tab_old(f)) < GM_TAB) { /* (#441: a mesh long not asked for: its room given back) */
        g = &gm_tab[k];
        if (rm && g->nq && g->room) kh1_natobj_fx_free(g->room);
        g->nq = 0, g->room = 0, g->model = g->verts = 0;
    }
    k = kh1_b3870_tab_at(s2, vl, f);
    g = &gm_tab[k];
    h = gm_key(g, k, s2, &w, &smp, &took);
    t1 = PT();
    PT_ADD(0, t0);
    if (g->model != s2 || g->verts != vl || g->hash != h || !g->nq ||
        (rm ? !g->room || !kh1_natobj_fx_live(g->room) : g->room || g->gen != (&kh1_natobj_res_gen ? kh1_natobj_res_gen : 0))) {
        int fresh = g->model != s2 || g->verts != vl;
        /* #440: why (the b3870why line's "made": the slot empty, another model in it, this model's words changed, its
         * room gone or the reserve laid out again) */
        u32 reason = !g->nq ? 0 : fresh ? 1 : g->hash != h ? 2 : 3;
        int pos = pos_can(g, &w, &smp, reason); /* (#476) */
        kh1_b3870_made_n[reason]++;
        if (took) h = gm_full(&w); /* (the mesh is built from the words as they are: the hash too) */
        /* #344: the mesh this one replaces (another key in the slot, or its hash moved) gives its room back, once the GPU
         * is past its last draw (natobj.c no_fr_sweep); a room natobj evicted is gone already (fx_live 0) */
        if (rm && g->nq && g->room) kh1_natobj_fx_free(g->room);
        if (rm) g->nq = 0, g->room = 0;
        kh1_b3870_tab_set(k, 0, 0); /* (#441: nothing, until the mesh is made) */
        m.pos = gm_pos, m.cmd = gm_cmds, m.quad = gm_quads, m.vcap = 1024, m.ccap = GM_CMDS, m.qcap = 1024;
        if (pos) m.nq = w.nq, m.ncmd = w.nc;
        else if (kh1_b3870_mesh(s2, prm, &m) != KH1_B3870_MESH_OK || !m.nq || m.nq * 4 > 0x10000) {
            kh1_b3870_why_last = kh1_b3870_mesh_why != B3870_WHY_GPU ? kh1_b3870_mesh_why : B3870_WHY_EMPTY;
            kh1_b3870_gpu_n[1]++;
            return 0;
        }
        vb = m.nq * 4 * (u32)sizeof(KH1GpuVertPpp);
        ib = (m.nq * 6 * 2 + 31) & ~31u;
        if (!(rm ? kh1_natobj_fx_alloc(vb + ib + 64, &off, &room) : kh1_natobj_res_alloc(vb + ib + 64, &off))) {
            kh1_b3870_why_last = B3870_WHY_FULL;
            kh1_b3870_gpu_n[2]++;
            return 0;
        }
        off = (off + 63) & ~63u; /* (the vertices at a multiple of their size: natdraw.h) */
        if (pos) {
            pos_make(g, &w, (KH1GpuVertPpp *)(void *)(kh1_natvb_mem + off));
            __builtin_memcpy(kh1_natvb_mem + off + vb, pos_ix(), m.nq * 12);
            kh1_b3870_pos_n[0]++;
        } else if (!kh1_b3870_gpu_verts(&m, (KH1GpuVertPpp *)(void *)(kh1_natvb_mem + off), m.nq * 4,
                                 (u16 *)(void *)(kh1_natvb_mem + off + vb), m.nq * 6)) {
            if (room) kh1_natobj_fx_free(room); /* (#344: never drawn, given back) */
            kh1_b3870_why_last = B3870_WHY_EMPTY;
            kh1_b3870_gpu_n[2]++;
            return 0;
        }
        if (kh1_b3870_dbg & 128) { /* (#272 diagnostic: type 2's second triangle the first reversed, not 1 2 2) */
            u16 *ix = (u16 *)(void *)(kh1_natvb_mem + off + vb);
            u32 c2, j;
            for (c2 = 0; c2 < m.ncmd; c2++)
                if (m.cmd[c2].pad == 2)
                    for (j = m.cmd[c2].q0; j < m.cmd[c2].q0 + m.cmd[c2].nq; j++)
                        ix[j * 6 + 3] = (u16)(j * 4 + 2), ix[j * 6 + 4] = (u16)(j * 4 + 1), ix[j * 6 + 5] = (u16)(j * 4);
        }
        if (&kh1_natvb_ixm && kh1_natvb_ixm) /* (pos: from the cached list, not read back from the GPU's memory) */
            __builtin_memcpy(kh1_natvb_ixm + off + vb, pos ? (const u8 *)pos_ix() : kh1_natvb_mem + off + vb, m.nq * 12);
        if (&kh1_natvb_ix_put)
            kh1_natvb_ix_put(off + vb, pos ? (const void *)pos_ix() : (const void *)(kh1_natvb_mem + off + vb), m.nq * 12);
        g->model = s2, g->verts = vl, g->hash = h, g->gen = &kh1_natobj_res_gen ? kh1_natobj_res_gen : 0;
        g->nq = m.nq, g->ncmd = m.ncmd, g->voff = off, g->ioff = off + vb, g->room = room;
        kh1_b3870_tab_set(k, s2, vl);
        if (!pos) __builtin_memcpy(g->cmd, m.cmd, m.ncmd * sizeof(KH1B3870Cmd));
        gm_keep(g, &w, &smp, fresh);
        kh1_b3870_gpu_n[4]++;
        PT_ADD(1, t1);
        if (pos && kh1_b3870_pos == 2)
            pos_check(g, s2, prm, &w, (const KH1GpuVertPpp *)(const void *)(kh1_natvb_mem + off),
                      (const u16 *)(const void *)(kh1_natvb_mem + off + vb));
    } else
        gm_keep(g, &w, &smp, 0);
    kh1_b3870_why_last = B3870_WHY_GPU;
    kh1_b3870_gpu_n[0]++;
    return g;
}
/* the payload's shader rows for command cm (shadergen.c's KH1_VERT_PPP): 0-3 the projection, 4-7 z's, 8 the guard
 * centre and a27, 9 a28, a29, the cull flag (w: the GPU thread's), 10 the colour scale, 11 the offset, 12 the scroll
 * (13: the GPU thread's) */
static void gm_rows(const KH1B3870Cmd *cm, u32 prm, f32 *row) {
    u32 mx = LW(prm + 32), m2 = LW(prm + 68), sc = LW(prm + 24), of = LW(prm + 28), i, k;
    f32 gw;
    for (i = 0; i < 4; i++)
        for (k = 0; k < 4; k++) {
            row[i * 4 + k] = gf(mx + 16 * k + 4 * i);
            row[16 + i * 4 + k] = gf((m2 ? m2 : mx) + 16 * k + 4 * i);
        }
    for (k = 0; k < 3; k++) row[32 + k] = gf(ADR(D_003730A0) + 48 + 4 * k);
    gw = gf(ADR(D_003730A0) + 60), row[35] = gw < 0.0f ? -gw : gw;
    gw = gf(ADR(D_003730A0) + 76), row[36] = gw < 0.0f ? -gw : gw;
    gw = gf(ADR(D_003730A0) + 92), row[37] = gw < 0.0f ? -gw : gw;
    row[38] = LW(prm) & 0x10 ? 1.0f : 0.0f;
    for (k = 0; k < 4; k++) {
        row[40 + k] = (f32)(sc >> (8 * k) & 0xff) * (1.0f / 128.0f);
        row[44 + k] = (f32)(of >> (8 * k) & 0xff);
    }
    {
        u32 lo = cm->tex_lo + LHU(prm + 12), hi = cm->tex_hi + ((u32)LHU(prm + 14) << 5);
        u64 t = (u64)lo | (u64)hi << 32;
        row[48] = (f32)(s32)r_texoff((s32)LW(prm + 16), ADR(D_003728C0) + (u32)((s64)t >> 24 & 0x3c));
        row[49] = (f32)(s32)r_texoff((s32)LW(prm + 20), ADR(D_003728C0) + (u32)((s64)t >> 28 & 0x3c));
    }
}
/* #270 diagnostic (b3870dbg=32): the vertex shader's tests on the GPU vertices and indices as written, per type (0: 2,
 * 1: 6): commands, triangles (index triples), dropped, any w <= 0, drawn, and the drawn ones' screen bounds */
u32 kh1_b3870_dbg_n[2][6];
/* #272 diagnostic: n 16-bit indices and the 64-byte vertices they name (lowest to highest), FNV-1a over their words */
u32 kh1_b3870_dbg_hash(const u8 *v, const u16 *ix, u32 n) {
    u32 h = 2166136261u, lo = 0xffffu, hi = 0, i;
    for (i = 0; i < n; i++) {
        h = (h ^ ix[i]) * 16777619u;
        lo = ix[i] < lo ? ix[i] : lo, hi = ix[i] > hi ? ix[i] : hi;
    }
    for (i = lo * 16u; n && i < (hi + 1u) * 16u; i++) {
        u32 w;
        __builtin_memcpy(&w, v + 4 * i, 4);
        h = (h ^ w) * 16777619u;
    }
    return h;
}
f32 kh1_b3870_dbg_b[2][4];
f32 kh1_b3870_dbg_z[2][2], kh1_b3870_dbg_st[2][4];
static void dbg_emu(const KH1B3870GpuMesh *g, const KH1B3870Cmd *cm, const f32 *r) {
    const KH1GpuVertPpp *v = (const KH1GpuVertPpp *)(const void *)(kh1_natvb_mem + g->voff);
    const u16 *ix = (const u16 *)(const void *)(kh1_natvb_mem + g->ioff) + cm->q0 * 6;
    u32 t = cm->pad == 2 ? 0 : 1, i, k, c;
    kh1_b3870_dbg_n[t][0]++;
    for (i = 0; i < cm->nq * 6u; i += 3) {
        int drop = 0, bad = 0;
        kh1_b3870_dbg_n[t][1]++;
        for (k = 0; k < 3; k++) {
            const KH1GpuVertPpp *x = &v[ix[i + k]];
            const f32 *q[4] = {x->q0, x->q1, x->q2, x->q3};
            f32 S[4][3], mx[3], mn[3], cr;
            for (c = 0; c < 4; c++) {
                f32 P[4], z, zw;
                u32 j;
                for (j = 0; j < 4; j++) P[j] = r[j * 4] * q[c][0] + r[j * 4 + 1] * q[c][1] + r[j * 4 + 2] * q[c][2] + r[j * 4 + 3];
                z = r[24] * q[c][0] + r[25] * q[c][1] + r[26] * q[c][2] + r[27];
                zw = r[28] * q[c][0] + r[29] * q[c][1] + r[30] * q[c][2] + r[31];
                if (P[3] > 0.0f) S[c][0] = P[0] / P[3], S[c][1] = P[1] / P[3], S[c][2] = z / zw;
                else S[c][0] = S[c][1] = S[c][2] = 0.0f, bad = 1;
            }
            cr = (S[0][0] - S[1][0]) * (S[2][1] - S[1][1]) - (S[2][0] - S[1][0]) * (S[0][1] - S[1][1]);
            if (r[38] != 0.0f && cr * 16.0f > -1.0f) drop = 1;
            for (c = 0; c < 3; c++) {
                u32 j;
                mx[c] = mn[c] = S[0][c] - r[32 + c];
                for (j = 1; j < 4; j++) {
                    f32 d = S[j][c] - r[32 + c];
                    mx[c] = d > mx[c] ? d : mx[c], mn[c] = d < mn[c] ? d : mn[c];
                }
            }
            if (mx[0] < -r[36] || mx[1] < -r[36] || mn[0] > r[36] || mn[1] > r[36]) drop = 1;
            if (mx[0] > r[37] || mx[1] > r[37] || mn[0] < -r[37] || mn[1] < -r[37]) drop = 1;
            if (mx[2] < -r[35] || mn[2] > r[35]) drop = 1;
            if (!drop) {
                f32 sx = S[x->corner < 4 ? x->corner : 3][0], sy = S[x->corner < 4 ? x->corner : 3][1];
                f32 sz = S[x->corner < 4 ? x->corner : 3][2];
                f32 ss = (x->s + r[48]) * (1.0f / 4096.0f), tt = (x->t + r[49]) * (1.0f / 4096.0f);
                f32 *sb = kh1_b3870_dbg_st[t];
                if (!kh1_b3870_dbg_n[t][4] && !k) sb[0] = sb[1] = ss, sb[2] = sb[3] = tt;
                sb[0] = ss < sb[0] ? ss : sb[0], sb[1] = ss > sb[1] ? ss : sb[1];
                sb[2] = tt < sb[2] ? tt : sb[2], sb[3] = tt > sb[3] ? tt : sb[3];
                f32 *zb = kh1_b3870_dbg_z[t];
                if (!kh1_b3870_dbg_n[t][4] && !k) zb[0] = zb[1] = sz;
                zb[0] = sz < zb[0] ? sz : zb[0], zb[1] = sz > zb[1] ? sz : zb[1];
                f32 *b = kh1_b3870_dbg_b[t];
                if (!kh1_b3870_dbg_n[t][4] && !k) b[0] = b[1] = sx, b[2] = b[3] = sy;
                b[0] = sx < b[0] ? sx : b[0], b[1] = sx > b[1] ? sx : b[1];
                b[2] = sy < b[2] ? sy : b[2], b[3] = sy > b[3] ? sy : b[3];
            }
        }
        kh1_b3870_dbg_n[t][2] += drop;
        kh1_b3870_dbg_n[t][3] += bad;
        kh1_b3870_dbg_n[t][4] += !drop;
    }
}
void kh1_b3870_gpu_cmd(const KH1B3870GpuMesh *g, u32 prm, u32 c) {
    static u32 pay[2 + 2 + 16][4] __attribute__((aligned(16)));
    const KH1B3870Cmd *cm;
    u32 seq;
    unsigned long long t0, t1, t2;
    if (!g || c >= g->ncmd) return;
    cm = &g->cmd[c];
    if (!cm->nq) return;
    __builtin_memset(pay, 0, sizeof pay);
    pay[0][0] = KH1_NAT_MAGIC | KH1_NAT_PPP_PROG;
    pay[0][1] = 1;
    pay[0][2] = 4;
    pay[0][3] = 2;
    pay[2][0] = 0x00008001u, pay[2][1] = 0xC02E4000u; /* (the batches' GIF tag: PRE and PRIM, O4's lesson) */
    if (cm->pad == 2) pay[2][1] = 0x902DC000u; /* (#268: type 2's, triangles: the PRIM the GS has after its batches) */
    pay[2][2] = cm->nq * 4;
    pay[2][3] = KH1_NAT_VB | KH1_NAT_VB_SKW(6);
    seq = ++kh1_natvb_seq;
    if (!seq) seq = ++kh1_natvb_seq;
    pay[3][0] = (u32)(unsigned long)(kh1_natvb_mem + g->voff);
    pay[3][1] = (u32)(unsigned long)(kh1_natvb_mem + g->ioff + cm->q0 * 12);
    pay[3][2] = cm->nq * 6;
    pay[3][3] = seq;
    t0 = PT();
    gm_rows(cm, prm, (f32 *)(void *)pay[4]);
    t1 = PT();
    PT_ADD(2, t0);
    if ((cm->pad == 2 || kh1_b3870_dbg & 8192) && kh1_b3870_dbg) { /* (#270 diagnostic; #284: 8192 type 6 too) */
        f32 *rw = (f32 *)(void *)pay[4];
        u32 k;
        if (kh1_b3870_dbg & 1) pay[2][1] = 0xC02E4000u;
        if (kh1_b3870_dbg & 64) pay[2][1] &= ~(0x10u << 15); /* (no TME) */
        if (kh1_b3870_dbg & 2) rw[38] = 0.0f, rw[35] = rw[36] = rw[37] = 1e30f;
        if (kh1_b3870_dbg & 4) for (k = 0; k < 4; k++) rw[24 + k] *= 16.0f;
        if (kh1_b3870_dbg & 8) for (k = 0; k < 4; k++) rw[24 + k] = rw[28 + k] * 1e9f;
        if (kh1_b3870_dbg & 16) rw[40] = rw[41] = rw[42] = rw[43] = 2.0f, rw[44] = rw[45] = rw[46] = rw[47] = 255.0f;
    }
    if (kh1_b3870_dbg & 32 && cm->pad == 2) ((f32 *)(void *)pay[4])[50] = 1.0f; /* (row 12.z: type 2, for vitagl's log) */
    if (kh1_b3870_dbg & 32) { /* (#272 diagnostic: the command's indices and vertices hashed into row 12.w, for vitagl.c
                               * to hash again at the draw: kh1_b3870_dbg_hash) */
        u32 h = kh1_b3870_dbg_hash((const u8 *)(kh1_natvb_mem + g->voff),
                                   (const u16 *)(const void *)(kh1_natvb_mem + g->ioff) + cm->q0 * 6, cm->nq * 6u);
        __builtin_memcpy(&((f32 *)(void *)pay[4])[51], &h, 4);
    }
    if (kh1_b3870_dbg & 32) dbg_emu(g, cm, (const f32 *)(void *)pay[4]);
    /* 0.0.178 on the Vita: the command's header (its TEX0, ALPHA, TEST) went to PPP's batch (ppp.c kh1_ppp_capture:
     * a PPP draw's channel-2 sends are batched and handed over later), so the payload reached the GS worker first and
     * drew in the effect before's state (an additive save point black and opaque).  The batch so far handed over first,
     * the walker's earlier jobs published (ppp.c emit's order), then the payload */
    if (&kh1_ppp_barrier) kh1_ppp_barrier();
    if (&kh1_walk_sync) kh1_walk_sync(0); /* (gsqueue.h KH1_WALK_SYNC_PATH) */
    t2 = PT();
    PT_ADD(3, t1);
    kh1_vu1_draw(pay[0], 20);
    if (&kh1_natobj_res_seq) kh1_natobj_res_seq();
    if (g->room && &kh1_natobj_fx_drawn) kh1_natobj_fx_drawn(g->room); /* (#344: the room kept until the GPU is past this) */
    PT_ADD(4, t2);
    kh1_b3870_gpu_n[3]++;
    if (kh1_b3870_dbg & 4096 && &kh1_vu0r_hw_wr && &kh1_vu0r_hw_rd && D_00372EA0 && D_00372EA8) { /* (#284 diagnostic: the CPU path's channel-2 sends, the header again) */
        s8 bi = (s8)D_00372EA0[0];
        u32 s6 = LW(ADR(D_00372EA8) + (u32)(bi - 1) * 4), b;
        for (b = 0; b < (cm->nq + 7u) / 8u; b++) {
            while (kh1_vu0r_hw_rd(0x1000A000u) & 0x100)
                ;
            if (kh1_vu0r_hw_rd(0x1000A030u) != 0xffffffffu) kh1_vu0r_hw_wr(0x1000A030u, (s6 + 256) | 0x80000000u);
            kh1_vu0r_hw_wr(0x1000A020u, 0);
            kh1_vu0r_hw_wr(0x1000A000u, 0x105);
        }
    }
}

/* #226 (KH1_HOST_B3870GPU, host/null/main.c; docs/native-b3870.md "Host profiles"): the host's stand-in for the Vita's
 * b3870gpu=1 in profiles.  The host has no PPP shader, so its calls never take the GPU path (kh1_b3870_gpu_begin's "no
 * path").  With kh1_b3870_host set, a call the Vita would hand to the GPU is found the way kh1_b3870_gpu_begin finds it
 * (the same mesh, hash and cache, the vertices built into a scratch buffer instead of natobj's reserve) and each of its
 * commands' payload rows are filled, so the game thread does the Vita's work for it.  The builder then still projects
 * and batches the call as before (the submission and GS digests stay the host's), with that part bracketed by
 * kh1_b3870_host_hide: main.c keeps the profiler's samples out of it and times it (kh1_b3870_host_ns).  Not modelled:
 * the Vita's "no room" refusals (natobj's reserve full) and the payload's hand-over (kh1_vu1_draw and its barriers) */
int kh1_b3870_host;
u32 kh1_b3870_host_n[4];
unsigned long long kh1_b3870_host_ns;
void (*kh1_b3870_host_hide)(int on);
static KH1GpuVertPpp hm_v[1024 * 4];
static u16 hm_ix[1024 * 6];
static f32 hm_rows[16 * 4] __attribute__((aligned(16)));
const KH1B3870GpuMesh *kh1_b3870_host_begin(u32 s2, u32 prm) {
    KH1B3870Mesh m;
    KH1B3870GpuMesh *g;
    GmWalk w;
    u32 h, k, vl, f;
    GmKeep smp;
    int took;
    if (!kh1_b3870_host) return 0;
    if (gm_walk(s2, prm, &w)) {
        kh1_b3870_why_last = kh1_b3870_mesh_why;
        kh1_b3870_host_n[1]++;
        return 0;
    }
    vl = w.vl;
    f = kh1_host_frame ? (u32)kh1_host_frame() : 0;
    while ((k = kh1_b3870_tab_old(f)) < GM_TAB) gm_tab[k].nq = 0, gm_tab[k].model = gm_tab[k].verts = 0;
    k = kh1_b3870_tab_at(s2, vl, f);
    g = &gm_tab[k];
    h = gm_key(g, k, s2, &w, &smp, &took);
    if (g->model != s2 || g->verts != vl || g->hash != h || !g->nq) {
        int fresh = g->model != s2 || g->verts != vl;
        u32 reason = !g->nq ? 0 : fresh ? 1 : 2;
        int pos = pos_can(g, &w, &smp, reason);
        kh1_b3870_made_n[reason]++;
        g->nq = 0;
        kh1_b3870_tab_set(k, 0, 0); /* (#441: nothing, until the mesh is made) */
        m.pos = gm_pos, m.cmd = gm_cmds, m.quad = gm_quads, m.vcap = 1024, m.ccap = GM_CMDS, m.qcap = 1024;
        if (pos) m.nq = w.nq, m.ncmd = w.nc;
        else if (kh1_b3870_mesh(s2, prm, &m) != KH1_B3870_MESH_OK || !m.nq || m.nq * 4 > 0x10000) {
            kh1_b3870_why_last = kh1_b3870_mesh_why != B3870_WHY_GPU ? kh1_b3870_mesh_why : B3870_WHY_EMPTY;
            kh1_b3870_host_n[1]++;
            return 0;
        }
        if (pos) {
            pos_make(g, &w, hm_v);
            __builtin_memcpy(hm_ix, pos_ix(), m.nq * 12);
            kh1_b3870_pos_n[0]++;
            if (kh1_b3870_pos == 2) pos_check(g, s2, prm, &w, hm_v, hm_ix);
        } else if (!kh1_b3870_gpu_verts(&m, hm_v, 1024 * 4, hm_ix, 1024 * 6)) {
            kh1_b3870_why_last = B3870_WHY_EMPTY;
            kh1_b3870_host_n[1]++;
            return 0;
        }
        g->model = s2, g->verts = vl, g->hash = h, g->gen = 0;
        g->nq = m.nq, g->ncmd = m.ncmd, g->voff = g->ioff = 0;
        kh1_b3870_tab_set(k, s2, vl);
        if (!pos) __builtin_memcpy(g->cmd, m.cmd, m.ncmd * sizeof(KH1B3870Cmd));
        gm_keep(g, &w, &smp, fresh);
        kh1_b3870_host_n[3]++;
    } else
        gm_keep(g, &w, &smp, 0);
    kh1_b3870_why_last = B3870_WHY_GPU;
    kh1_b3870_host_n[0]++;
    return g;
}
void kh1_b3870_host_cmd(const KH1B3870GpuMesh *g, u32 prm, u32 c) {
    if (!g || c >= g->ncmd || !g->cmd[c].nq) return;
    gm_rows(&g->cmd[c], prm, hm_rows);
    kh1_b3870_host_n[2]++;
}
void kh1_b3870_host_mark(int on) {
    if (kh1_b3870_host_hide) kh1_b3870_host_hide(on);
}
