/* The native renderer's CPU side (host/port/natdraw.c, include/platform/natdraw.h, docs/native-renderer.md), with
 * made-up matrices and strips (no game data): tests/port_selftest.sh builds it with gcc -m32 when that works.
 *
 *   fold      F = N x M (kh1_nat_fold) applied as the native vertex shader does (F's row dot (x, y, z, 1), the
 *             divide, the viewport) lands where the GS path puts P18's vertex: kh1_nat_ref_xyz's position to
 *             12.4 as P18's FTOI4, then vertex.h's kh1_vertex_of; within the 12.4 truncation in x / y and one
 *             Z step in z, at two scales, both Z buffer formats and an X shift.
 *   cull      a strip's triangles from kh1_nat_tris kept by the one winding rule (cross(p1 - p0, p2 - p0) >= 0
 *             in GS space, y down) are exactly those P18 does not mark ADC (its cross product of the last two
 *             screen edges, the operands swapped by the parity (h[3] + j) & 1, negative), at both parities.
 *   tris      the strips' triangle count, a vertex whose matrix index is past the run's dropped, the vertex's
 *             fields and pad[0] the index, and *lost when out is full.
 *   skin      2026-11-01: kh1_nat_tris_skin on a KH1_NAT_SKIN record (3 qwords a vertex) beside a plain one: the
 *             skinned record's triangles only, in kh1_nat_tris's order and winding, both bones' positions, weights
 *             and indices in the vertex, the lin bit on mi only, a second index past the run dropped; kh1_nat_tris
 *             skips the skinned record and still reads the plain one after it (KH1_NAT_REC_QW).
 *   mirror    2026-11-17 (issue #157): the joins' cached copy of the arena's indices (natvbixm) is made when a writer
 *             asks for it before natvb's first reset (natmap's room in the first room after a load), and that reset
 *             keeps it and what was written into it; with natvbixm=0 none is made. */
#include "common.h"
#include "platform/natdraw.h"
#include "platform/vertex.h"
#include "platform/depth.h"

int printf(const char *, ...);
void *memset(void *, int, __SIZE_TYPE__);

static int fails, checks;
#define CHECK(name, cond) do { checks++; if (!(cond)) { printf("natdraw_test: %s\n", name); fails++; } } while (0)

static f32 f32_of(u32 v) { union { u32 u; f32 f; } x; x.u = v; return x.f; }
static u32 bits_of(f32 v) { union { u32 u; f32 f; } x; x.f = v; return x.u; }

static u32 seed = 12345;
static f32 rnd(f32 lo, f32 hi) { /* a uniform float in lo .. hi */
    seed = seed * 1103515245u + 12345u;
    return lo + (hi - lo) * (f32)(seed >> 8 & 0xFFFF) / 65535.0f;
}

/* a P18-like matrix in VU column order: x, y about the screen's centre in GS units, w the depth, z a Z24-ish
 * depth that falls with distance */
static void mat(u32 *m) {
    f32 c[16];
    u32 k;
    f32 sx = rnd(150.0f, 400.0f), sy = rnd(150.0f, 400.0f);
    c[0] = sx; c[1] = rnd(-30.0f, 30.0f); c[2] = rnd(-1000.0f, 1000.0f); c[3] = rnd(-0.05f, 0.05f);
    c[4] = rnd(-30.0f, 30.0f); c[5] = sy; c[6] = rnd(-1000.0f, 1000.0f); c[7] = rnd(-0.05f, 0.05f);
    c[8] = 2048.0f; c[9] = 2048.0f; c[10] = rnd(-20000.0f, 20000.0f); c[11] = 1.0f;
    c[12] = 2048.0f * 6.0f; c[13] = 2048.0f * 6.0f; c[14] = 6.0e6f; c[15] = 6.0f;
    for (k = 0; k < 16; k++) m[k] = bits_of(c[k]);
}

/* the native vertex shader on one vertex (shadergen.c's statements: r2 = u_m rows . (pos, 1), z clamped 0 .. w),
 * then the GPU's divide and viewport: window pixels and depth */
static void shade(const f32 *um, const KH1GpuVert *v, const KH1RenderPass *p, f32 out[3]) {
    const f32 *m = um + v->pad[0] * 16;
    f32 c[4];
    u32 k;
    for (k = 0; k < 4; k++) c[k] = m[k * 4] * v->x + m[k * 4 + 1] * v->y + m[k * 4 + 2] * v->z + m[k * 4 + 3];
    if (c[2] < 0.0f) c[2] = 0.0f;
    if (c[2] > c[3]) c[2] = c[3];
    out[0] = (c[0] / c[3] + 1.0f) * 0.5f * (f32)p->w;
    out[1] = (c[1] / c[3] + 1.0f) * 0.5f * (f32)p->h;
    out[2] = c[2] / c[3];
}

static void fold(void) {
    static const f32 scales[2] = {1.0f, 1.4166666f};
    static const u32 zbufs[2] = {0x01000000u, 0x02000000u}; /* PSM Z24, Z16 */
    static const s32 shifts[2] = {0, 8};
    KH1RenderPass p;
    u32 mats[16 * 4], i, k, t, bad = 0, zbad = 0;
    f32 um[16 * 4], worst = 0.0f;
    for (t = 0; t < 8; t++) {
        f32 sc = scales[t & 1];
        u32 zbuf = zbufs[t >> 1 & 1];
        s32 xs = shifts[t >> 2 & 1];
        KH1VertCtx ctx;
        memset(&p, 0, sizeof p);
        p.ofx = (2048 - 320) * 16;
        p.ofy = (2048 - 224) * 16;
        p.ox = 32.0f;
        p.oy = 16.0f;
        p.scale = sc;
        p.w = (u32)((640 + 64) * sc);
        p.h = (u32)((448 + 32) * sc);
        kh1_vertex_ctx(&ctx, &p, zbuf, 0x14, 0, 0); /* TRISTRIP, ST / Q */
        for (k = 0; k < 4; k++) mat(mats + k * 16);
        kh1_nat_fold(&p, zbuf, xs, mats, 4, um);
        for (i = 0; i < 200; i++) {
            f32 pos[3], ref[3], got[3], d;
            KH1PaVert pv;
            KH1GpuVert gs, nv;
            u32 mi = i & 3, zmax = (zbuf >> 24 & 15) == 2 ? 0xFFFF : 0xFFFFFF, z;
            s32 x16, y16;
            pos[0] = rnd(-1.0f, 1.0f);
            pos[1] = rnd(-1.0f, 1.0f);
            pos[2] = rnd(-3.0f, 6.0f);
            kh1_nat_ref_xyz(mats + mi * 16, pos, ref);
            /* P18's FTOI4 (truncation) and the GS's Z clamp (gsregs.c), then the GS path's vertex */
            x16 = (s32)(ref[0] * 16.0f) + xs;
            y16 = (s32)(ref[1] * 16.0f);
            z = ref[2] < 0.0f ? 0 : ref[2] >= (f32)zmax ? zmax : (u32)ref[2];
            memset(&pv, 0, sizeof pv);
            pv.xy = ((u32)x16 & 0xFFFF) | (u32)y16 << 16;
            pv.z = z;
            kh1_vertex_of(&ctx, &pv, 1, &gs);
            memset(&nv, 0, sizeof nv);
            nv.x = pos[0];
            nv.y = pos[1];
            nv.z = pos[2];
            nv.pad[0] = (u8)mi;
            shade(um, &nv, &p, got);
            /* x / y: the GS path truncated to sixteenths, so the native position is up to 1/16 GS pixel right of
             * or below it */
            d = got[0] - gs.x;
            if (d < -0.002f || d > sc / 16.0f + 0.002f) bad++;
            if (d > worst) worst = d;
            d = got[1] - gs.y;
            if (d < -0.002f || d > sc / 16.0f + 0.002f) bad++;
            /* z: within one Z step of the truncated Z (the scale is 2^-bits) */
            d = got[2] - gs.z;
            if (d < -1e-6f || d > kh1_depth_f32(1, 0x30 | (zbuf >> 24 & 15)) + 1e-6f) zbad++;
        }
    }
    printf("natdraw_test: fold: 1600 vertices, the native position at most %.4f px past the GS path's\n", (double)worst);
    CHECK("fold: x / y within the 12.4 truncation of the GS path's (two scales, an X shift)", !bad);
    CHECK("fold: z within one Z step of the GS path's (Z24, Z16)", !zbad);
}

/* P18's ADC for vertex j of a strip (j >= 2) from the screen positions s: the edges e = s[j] - s[j-1],
 * l = s[j-1] - s[j-2]; at odd (h3 + j) the cross z of (l, e), else of (e, l); negative is ADC */
static int p18_adc(const f32 (*s)[2], u32 j, u32 h3) {
    f32 ex = s[j][0] - s[j - 1][0], ey = s[j][1] - s[j - 1][1];
    f32 lx = s[j - 1][0] - s[j - 2][0], ly = s[j - 1][1] - s[j - 2][1];
    f32 c = (h3 + j) & 1 ? lx * ey - ex * ly : ex * ly - lx * ey;
    return c < 0.0f;
}

static u32 rec[4 + 12 * 8];
static void cull(void) {
    static const f32 ident[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    u32 mats[16], t, j, bad = 0, kept = 0, total = 0;
    KH1GpuVert out[64];
    for (j = 0; j < 16; j++) mats[j] = bits_of(ident[j]);
    for (t = 0; t < 400; t++) {
        f32 s[12][2];
        u32 nv = 3 + t % 9, h3 = t >> 1 & 1, n, lost, k;
        rec[0] = 0x8000;
        rec[1] = 0x412 << 15 >> 15;
        rec[2] = nv;
        rec[3] = h3;
        for (j = 0; j < nv; j++) {
            u32 *v = rec + 4 + j * 8;
            s[j][0] = rnd(1800.0f, 2300.0f);
            s[j][1] = rnd(1800.0f, 2300.0f);
            v[0] = bits_of(s[j][0]);
            v[1] = bits_of(s[j][1]);
            v[2] = bits_of(1.0f);
            v[3] = 0;
            v[4] = v[5] = v[6] = bits_of(0.5f);
            v[7] = 0;
        }
        n = kh1_nat_tris(rec, 1, 1, 0x80808080u, 0, out, 64, &lost);
        if (n != (nv - 2) * 3 || lost) { bad++; continue; }
        for (k = 0; k < n / 3; k++) {
            const KH1GpuVert *a = &out[k * 3], *b = &out[k * 3 + 1], *c = &out[k * 3 + 2];
            f32 area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
            int keep = area >= 0.0f, adc = p18_adc((const f32 (*)[2])s, k + 2, h3);
            if (area > -1e-3f && area < 1e-3f) continue; /* degenerate: sign of a rounding */
            total++;
            kept += keep;
            if (keep == adc) bad++;
        }
    }
    (void)mats;
    printf("natdraw_test: cull: %u triangles, %u kept by the winding rule\n", total, kept);
    CHECK("cull: the winding rule keeps exactly the triangles P18 does not mark ADC (both parities)", !bad && kept && kept < total);
}

static void tris(void) {
    u32 r[2][4 + 4 * 8], i, n, lost;
    KH1GpuVert out[16];
    memset(r, 0, sizeof r);
    for (i = 0; i < 2; i++) {
        u32 j;
        r[i][2] = 4;
        r[i][3] = i;
        for (j = 0; j < 4; j++) {
            u32 *v = r[i] + 4 + j * 8;
            v[0] = bits_of((f32)j);
            v[1] = bits_of((f32)(j * 2));
            v[2] = bits_of(3.0f);
            v[3] = i == 1 && j == 3 ? 5 : i;
            v[4] = bits_of(0.25f);
            v[5] = bits_of(0.5f);
            v[6] = bits_of(2.0f);
        }
    }
    n = kh1_nat_tris(r[0], 2, 2, 0x11223344u, 0x55, out, 16, &lost);
    /* record 0: 2 triangles; record 1: its second triangle uses index 5 (past 2 matrices): 1 */
    CHECK("tris: two strips of 4, one vertex's matrix past the run's: 3 triangles", n == 9 && !lost);
    CHECK("tris: even parity's first two swapped (record 0, triangle 0: 1, 0, 2)",
          out[0].x == 1.0f && out[1].x == 0.0f && out[2].x == 2.0f);
    CHECK("tris: odd parity in order (record 0, triangle 1: 1, 2, 3)",
          out[3].x == 1.0f && out[4].x == 2.0f && out[5].x == 3.0f);
    CHECK("tris: a vertex's fields, rgba / f the run's, pad[0] the matrix",
          out[6].y == 0.0f && out[6].z == 3.0f && out[6].s == 0.25f && out[6].t == 0.5f && out[6].q == 2.0f &&
          out[6].rgba[0] == 0x44 && out[6].rgba[3] == 0x11 && out[6].f == 0x55 && out[6].pad[0] == 1);
    n = kh1_nat_tris(r[0], 2, 2, 0, 0, out, 5, &lost);
    CHECK("tris: out full: 1 triangle written, 2 lost", n == 3 && lost == 2);
}

/* 2026-10-31: P0's records (natdraw.h kh1_nat_tris0): one triangle at a time with each flag word P0's meshes use,
 * drawn natively (the double-sided list, or the culled list with the winding rule) exactly when P0 draws it:
 * its flag's low half not 0, and with 0x20 the Z sign flag of -cross(p1 - p0, p2 - p0) x the flag clear */
static void tris0(void) {
    static const u32 flags[5] = { 0, 0x3F800020u, 0xBF800020u, 0x3F800002u, 0xBF800002u };
    u32 r[4 + 3 * 8], t, j, bad = 0, drawn = 0, total = 0, n, lost;
    KH1GpuVert out[8];
    for (t = 0; t < 2000; t++) {
        f32 s[3][2], z;
        u32 fl = flags[t % 5];
        int p0, nat;
        memset(r, 0, sizeof r);
        r[2] = 3;
        for (j = 0; j < 3; j++) {
            u32 *v = r + 4 + j * 8;
            s[j][0] = rnd(1800.0f, 2300.0f);
            s[j][1] = rnd(1800.0f, 2300.0f);
            v[0] = bits_of(s[j][0]);
            v[1] = bits_of(s[j][1]);
            v[2] = bits_of(1.0f);
            v[3] = j == 2 ? fl : 0;
            v[7] = 0x80402010u;
        }
        z = -((s[1][0] - s[0][0]) * (s[2][1] - s[0][1]) - (s[1][1] - s[0][1]) * (s[2][0] - s[0][0]));
        if (z > -1e-3f && z < 1e-3f) continue;
        if (fl >> 31) z = -z;
        p0 = (fl & 0xFFFF) && !((fl & 0x20) && z < 0.0f);
        n = kh1_nat_tris0(r, 1, 0x77, 0, out, 8, &lost);
        nat = n == 3;
        if (!nat) {
            n = kh1_nat_tris0(r, 1, 0x77, 1, out, 8, &lost);
            nat = n == 3 && (out[1].x - out[0].x) * (out[2].y - out[0].y) - (out[1].y - out[0].y) * (out[2].x - out[0].x) >= 0.0f;
        }
        if (n == 3 && (out[0].rgba[0] != 0x10 || out[0].rgba[3] != 0x80 || out[0].f != 0x77 || out[0].pad[0] != 0x80)) bad++;
        total++;
        drawn += p0;
        if (nat != p0) bad++;
    }
    printf("natdraw_test: tris0: %u triangles, %u drawn by P0's rule\n", total, drawn);
    CHECK("tris0: P0's flags and back-face test as the culled / double-sided lists and the winding rule", !bad && drawn && drawn < total);
}

static void skin(void) {
    u32 d[2 * 4 + 4 * 12 + 3 * 8], *r = d, *v, i, n, lost, nplain, bad = 0;
    KH1GpuVertSk out[16];
    KH1GpuVert pl[8];
    memset(d, 0, sizeof d);
    r[2] = 4;
    r[3] = 1 | KH1_NAT_SKIN; /* parity 1 */
    for (i = 0; i < 4; i++) {
        v = r + 4 + i * 12;
        v[0] = bits_of(1.0f + i);
        v[1] = bits_of(2.0f + i);
        v[2] = bits_of(3.0f + i);
        v[3] = (i & 1) | (i == 3 ? 5u : 2u) << 16; /* bones 0 / 1 and 2; vertex 3's second bone past the run */
        v[4] = bits_of(0.5f);
        v[5] = bits_of(0.25f);
        v[6] = bits_of(1.0f);
        v[7] = bits_of(0.25f * (f32)(i + 1)); /* w1 */
        v[8] = bits_of(-1.0f - i);
        v[9] = bits_of(-2.0f);
        v[10] = bits_of(4.0f);
        v[11] = bits_of(1.0f - 0.25f * (f32)(i + 1)); /* w2 */
    }
    CHECK("skin: KH1_NAT_REC_QW of a skinned record", KH1_NAT_REC_QW(r) == 13);
    r += KH1_NAT_REC_QW(r) * 4;
    r[2] = 3;
    r[3] = 1;
    CHECK("skin: KH1_NAT_REC_QW of a plain one", KH1_NAT_REC_QW(r) == 7);
    n = kh1_nat_tris_skin(d, 2, 3, 0x80402010u, 0x55, KH1_NAT_LIN, out, 16, &lost);
    /* triangles ending at 2 (odd: a, b, c as they are) and 3 (dropped: its second bone is 5, past 3 matrices) */
    CHECK("skin: one triangle of the skinned record, none of the plain one", n == 3 && !lost);
    for (i = 0; i < 3 && n == 3; i++) {
        const KH1GpuVertSk *o = &out[i];
        if (o->x != 1.0f + i || o->y != 2.0f + i || o->z != 3.0f + i || o->w != 0.25f * (f32)(i + 1) ||
            o->x2 != -1.0f - i || o->y2 != -2.0f || o->z2 != 4.0f || o->w2 != 1.0f - 0.25f * (f32)(i + 1) || o->s != 0.5f ||
            o->t != 0.25f || o->q != 1.0f || o->rgba[0] != 0x10 || o->rgba[3] != 0x80 || o->f != 0x55 ||
            o->mi != ((i & 1) | KH1_NAT_LIN) || o->mi2 != 2 || o->pad)
            bad++;
    }
    CHECK("skin: the vertices' fields", !bad);
    n = kh1_nat_tris_skin(d, 2, 3, 0, 0, 0, out, 2, &lost);
    CHECK("skin: lost when out is full", n == 0 && lost == 1);
    nplain = kh1_nat_tris(d, 2, 3, 0, 0, pl, 8, &lost);
    CHECK("skin: kh1_nat_tris skips the skinned record and reads the plain one", nplain == 3);
}

/* 2026-11-14 (natdraw.c natfold): the NEON fold against the scalar one, bit for bit, over made-up matrices of every
 * count a draw can have, both Z formats, a scale and an X shift (a build without NEON has the scalar form only: the
 * same answers trivially; tests/port_selftest.sh also runs this for ARM under qemu-arm) */
int memcmp(const void *, const void *, __SIZE_TYPE__);
extern int kh1_nat_foldfast;
extern u32 kh1_nat_fold_n, kh1_nat_fold_bad;
static void foldfast(void) {
    static u32 m[KH1_NAT_MATS * 16];
    static f32 a[KH1_NAT_MATS * 16], b[KH1_NAT_MATS * 16];
    KH1RenderPass p;
    u32 i, n, t, bad = 0, n0 = kh1_nat_fold_n;
    for (t = 0; t < 2000; t++) {
        memset(&p, 0, sizeof p);
        p.w = t & 1 ? 960 : 512;
        p.h = t & 2 ? 544 : 448;
        p.scale = t & 4 ? 1.5f : 1.0f;
        p.ox = t & 8 ? 53.0f : 0.0f;
        p.ofx = 0x7000;
        p.ofy = 0x7200;
        n = 1 + t % KH1_NAT_MATS;
        for (i = 0; i < n * 16; i++) m[i] = bits_of(rnd(-4096.0f, 4096.0f) * (i % 7 == 3 ? 1.0e-6f : 1.0f));
        if (t % 5 == 0) m[t % (n * 16)] = 0;
        kh1_nat_foldfast = 0;
        kh1_nat_fold(&p, t & 16 ? 0x0A000070u : 0x01000070u, t & 32 ? 37 : 0, m, n, a);
        kh1_nat_foldfast = 1;
        kh1_nat_fold(&p, t & 16 ? 0x0A000070u : 0x01000070u, t & 32 ? 37 : 0, m, n, b);
        if (memcmp(a, b, n * 64)) bad++;
        kh1_nat_foldfast = 2;
        kh1_nat_fold(&p, t & 16 ? 0x0A000070u : 0x01000070u, t & 32 ? 37 : 0, m, n, b);
        if (memcmp(a, b, n * 64)) bad++;
    }
    kh1_nat_foldfast = 1;
    CHECK("natfold: the fast fold's bytes are the scalar fold's", bad == 0);
    CHECK("natfold: check mode found no difference", kh1_nat_fold_bad == 0);
    CHECK("natfold: the matrices are counted", kh1_nat_fold_n - n0 == 3u * (2000 / KH1_NAT_MATS) * (KH1_NAT_MATS * (KH1_NAT_MATS + 1) / 2) + 3u * ((2000 % KH1_NAT_MATS) * (2000 % KH1_NAT_MATS + 1) / 2));
}

/* 2026-12-18 (natdraw.c rbfold): the fold on kept coefficients against the fold computing them every call, bit for bit:
 * a sequence of calls changing one input of the mapping at a time (width, height, scale, ox, oy, OFX, OFY, the X shift,
 * the Z format; negative zero and a zero size among them), each folded with rbfold 0, 1 and 2; the lit and packed forms
 * too.  A kept key missing any of those inputs gives some call the coefficients of the one before it.  Built with SSE
 * maths as the host's census build (x87's excess precision would round the old path's ax differently from a kept one) */
extern int kh1_nat_rbfold;
extern u32 kh1_nat_rbfold_n[4];
void kh1_nat_fold_lit(const KH1RenderPass *p, u32 zbuf_lo, s32 xshift16, const u32 *mats, u32 nmat, f32 *out);
void kh1_nat_fold_litp(const KH1RenderPass *p, u32 zbuf_lo, s32 xshift16, const u32 *mats, u32 nmat, f32 *out);
static void rbfold(void) {
    static u32 m[KH1_NAT_MATS * 16];
    static f32 a[KH1_NAT_MATS * 16], b[KH1_NAT_MATS * 16], c[KH1_NAT_MATS * 16];
    KH1RenderPass p;
    u32 i, n, t, bad = 0, badchk = 0, badlit = 0, k0, m0, c0, d0, field[9] = {0};
    s32 xs = 0;
    u32 zbuf = 0x01000070u;
    memset(&p, 0, sizeof p);
    p.w = 960, p.h = 544, p.scale = 1.5f, p.ox = 32.0f, p.oy = 16.0f, p.ofx = 0x7000, p.ofy = 0x7200;
    k0 = kh1_nat_rbfold_n[0], m0 = kh1_nat_rbfold_n[1], c0 = kh1_nat_rbfold_n[2], d0 = kh1_nat_rbfold_n[3];
    for (t = 0; t < 6000; t++) {
        u32 f = t % 11; /* 0 .. 8 one input changed; 9, 10 none (the kept coefficients) */
        switch (f) {
        case 0: p.w = t & 64 ? 0 : 512 + (t & 7) * 64; field[0]++; break;
        case 1: p.h = t & 128 ? 0 : 448 + (t & 3) * 32; field[1]++; break;
        case 2: p.scale = t & 32 ? -0.0f : t & 16 ? 0.0f : 1.0f + (f32)(t & 7) * 0.125f; field[2]++; break;
        case 3: p.ox = t & 8 ? -0.0f : (f32)(t & 63); field[3]++; break;
        case 4: p.oy = t & 8 ? -0.0f : (f32)(t & 31) * 0.5f; field[4]++; break;
        case 5: p.ofx = 0x7000 + (s32)(t & 15) * 16; field[5]++; break;
        case 6: p.ofy = 0x7200 - (s32)(t & 15) * 8; field[6]++; break;
        case 7: xs = t & 4 ? 0 : (s32)(t & 63) - 20; field[7]++; break;
        case 8: zbuf = (t & 2 ? 0x0A000070u : t & 4 ? 0x02000070u : 0x01000070u); field[8]++; break;
        }
        n = 1 + t % KH1_NAT_MATS;
        for (i = 0; i < n * 16; i++) m[i] = bits_of(rnd(-4096.0f, 4096.0f));
        if (t % 7 == 0) m[t % (n * 16)] = 0x80000000u;
        kh1_nat_rbfold = 0;
        kh1_nat_fold(&p, zbuf, xs, m, n, a);
        kh1_nat_rbfold = 1;
        kh1_nat_fold(&p, zbuf, xs, m, n, b);
        if (memcmp(a, b, n * 64)) bad++;
        kh1_nat_rbfold = 2;
        kh1_nat_fold(&p, zbuf, xs, m, n, b);
        if (memcmp(a, b, n * 64)) badchk++;
        kh1_nat_rbfold = 0;
        kh1_nat_fold_lit(&p, zbuf, xs, m, n, a);
        kh1_nat_fold_litp(&p, zbuf, xs, m, n, c);
        kh1_nat_rbfold = 1;
        kh1_nat_fold_lit(&p, zbuf, xs, m, n, b);
        if (memcmp(a, b, n * 64)) badlit++;
        kh1_nat_fold_litp(&p, zbuf, xs, m, n, b);
        if (memcmp(c, b, n * 64)) badlit++;
    }
    kh1_nat_rbfold = 1;
    CHECK("rbfold: the kept coefficients fold the bytes of the computed ones", bad == 0);
    CHECK("rbfold: check mode's fold the same bytes", badchk == 0);
    CHECK("rbfold: the lit and packed forms the same bytes", badlit == 0);
    CHECK("rbfold: check mode found no kept coefficients differing", kh1_nat_rbfold_n[3] == d0);
    CHECK("rbfold: check mode compared", kh1_nat_rbfold_n[2] - c0 > 1000);
    CHECK("rbfold: most folds on kept coefficients", kh1_nat_rbfold_n[0] - k0 > 3u * (kh1_nat_rbfold_n[1] - m0));
    for (i = 0; i < 9; i++) CHECK("rbfold: every input changed", field[i] > 300);
    { /* a stale key is caught: the coefficients of another width under the same key */
        f32 x[16], y[16];
        for (i = 0; i < 16; i++) m[i] = bits_of(rnd(-8.0f, 8.0f));
        p.scale = 1.5f;
        p.w = 640;
        kh1_nat_fold(&p, zbuf, xs, m, 1, x);
        p.w = 960;
        kh1_nat_fold(&p, zbuf, xs, m, 1, y);
        CHECK("rbfold: another width folds other bytes", memcmp(x, y, 64) != 0);
    }
}

/* 2026-11-15 (natdraw.h KH1_NAT_FLIFT, docs/di-decal-lift.md): kh1_nat_lift_mat's matrix draws a point with the depth
 * of the point a fraction k of its distance nearer the eye, at the same x, y and w */
static void lift(void) {
    static const int sizes[5] = { 1, 13, 10, 8, 6 };
    u32 t, i, k, bad = 0, same = 0, n = 0;
    f32 worst = 0.0f;
    for (t = 0; t < 400; t++) {
        f32 m[16], o[16], A = rnd(-0.5f, 0.5f), B = rnd(0.5f, 8.0f), kk;
        for (i = 0; i < 16; i++) m[i] = rnd(-2.0f, 2.0f);
        m[12] *= 0.01f; m[13] *= 0.01f; m[14] *= 0.01f; /* (w: a view direction, a unit or so) */
        m[15] = rnd(-40.0f, 40.0f);
        for (i = 0; i < 4; i++) m[8 + i] = A * m[12 + i] + (i == 3 ? B : 0.0f); /* z = A w + B */
        kh1_nat_lift_set(sizes[t % 5]);
        kk = kh1_nat_lift_k;
        if (kk != 1.0f / (f32)(1u << (sizes[t % 5] == 1 ? KH1_NAT_LIFT_DEF : sizes[t % 5])) || kh1_nat_lift_top) bad++;
        kh1_nat_lift_mat(m, o);
        if (memcmp(m, o, 32) || memcmp(m + 12, o + 12, 16)) bad++; /* x, y and w rows: the same bits */
        for (i = 0; i < 50; i++) { /* (the reference in doubles: the float sums of coordinates in the thousands are not the point) */
            double pos[3], z0, w0, z1, w1, d;
            pos[0] = rnd(-3000.0f, 3000.0f); pos[1] = rnd(-3000.0f, 3000.0f); pos[2] = rnd(-3000.0f, 3000.0f);
            z0 = (double)m[8] * pos[0] + (double)m[9] * pos[1] + (double)m[10] * pos[2] + m[11];
            z1 = (double)o[8] * pos[0] + (double)o[9] * pos[1] + (double)o[10] * pos[2] + o[11];
            w0 = (double)m[12] * pos[0] + (double)m[13] * pos[1] + (double)m[14] * pos[2] + m[15];
            w1 = (double)o[12] * pos[0] + (double)o[13] * pos[1] + (double)o[14] * pos[2] + o[15];
            if (!(w0 > 1.0)) continue;
            n++;
            /* the raise is k B at every point (so k B / w in depth: A + B / (w (1 - k)) to first order in k) */
            d = ((z1 - z0) - (double)kk * B) / ((double)kk * B);
            if (d < 0.0) d = -d;
            if ((f32)d > worst) worst = (f32)d;
            if (d > 2.0e-2) bad++; /* (the z row's float rounding times the coordinates: under 1% of the raise) */
            if (!(z1 / w1 > z0 / w0)) bad++; /* in front */
        }
    }
    { /* no perspective (the w row constant): the matrix as it is; natp23lift=0 and the check mode: no fraction */
        f32 m[16], o[16];
        for (i = 0; i < 16; i++) m[i] = rnd(-2.0f, 2.0f);
        m[12] = m[13] = m[14] = 0.0f;
        kh1_nat_lift_set(8);
        kh1_nat_lift_mat(m, o);
        same += !memcmp(m, o, 64);
        kh1_nat_lift_set(0);
        same += kh1_nat_lift_k == 0.0f && !kh1_nat_lift_top;
        kh1_nat_lift_set(-1);
        same += kh1_nat_lift_k == 0.0f && kh1_nat_lift_top == 1;
        kh1_nat_lift_set(1);
        same += kh1_nat_lift_k == 1.0f / (f32)(1u << KH1_NAT_LIFT_DEF) && !kh1_nat_lift_top;
    }
    if (bad) printf("lift: %u bad of %u points, worst %g\n", bad, n, worst);
    CHECK("natp23lift: the lifted matrix keeps x, y and w and gives the depth a fraction k nearer the eye", !bad && n > 5000);
    CHECK("natp23lift: no perspective leaves the matrix; 0, -1 and 1 set off, the check mode and the default", same == 4);
}

void *malloc(__SIZE_TYPE__);
void free(void *);
static void mirror(void) {
    static u8 arena[64 * 1024];
    u8 *was;
    kh1_natvb_mem = arena;
    kh1_natvb_bytes = sizeof arena;
    kh1_natvb_ixc = 0; /* (#505: the full copy; ixcopy below has the compact one) */
    kh1_natvb_mirror = 0;
    kh1_natvb_mirror_ready();
    CHECK("mirror: natvbixm=0 makes no copy", !kh1_natvb_ixm);
    kh1_natvb_mirror = 1;
    kh1_natvb_mirror_ready();
    CHECK("mirror: made when a writer asks, before natvb's first reset", kh1_natvb_ixm != 0);
    was = kh1_natvb_ixm;
    if (was) was[sizeof arena - 2] = 0x5A; /* (natmap's room writes at the arena's top) */
    kh1_natvb_reset();
    CHECK("mirror: natvb's first reset keeps the copy and what was written into it",
          kh1_natvb_ixm == was && was && was[sizeof arena - 2] == 0x5A);
    kh1_natvb_mirror_ready();
    CHECK("mirror: asked again, the same copy", kh1_natvb_ixm == was);
}

/* #505: the compact copy (natdraw.h kh1_natvb_ixc) against the arena: lists put and dropped at random, every live list
 * read whole after each step.  The pool is small, so many find no room (they are read from the arena).  Returns the
 * lists read wrong */
static u32 ix_list_bad(u32 off, u32 bytes, u32 *gpu) {
    u32 at, n;
    for (at = 0; at < bytes; at += n) {
        const u8 *q;
        n = bytes - at;
        q = kh1_natvb_ixc_at(off + at, &n);
        if (!q) ++*gpu;
        else if (memcmp(q, kh1_natvb_mem + off + at, n)) return 1;
    }
    return 0;
}
static u32 ix_random(u32 *gpu, u32 *cached) {
    enum { LISTS = 48 };
    static struct { u32 a0, len, off, bytes; } l[LISTS];
    u32 step, i, k, bad = 0;
    memset(l, 0, sizeof l);
    for (step = 0; step < 20000; step++) {
        i = (u32)rnd(0.0f, (f32)LISTS - 0.01f);
        if (l[i].len) {
            kh1_natvb_ix_drop(l[i].a0, l[i].len);
            l[i].len = 0;
        } else {
            /* neighbours share pages: list i's place starts right at the end of a 1,344-byte step, not at a page's */
            l[i].a0 = i * 1344;
            l[i].bytes = ((u32)rnd(1.0f, 500.0f)) * 2;
            l[i].off = l[i].a0 + ((u32)rnd(0.0f, 150.0f)) * 2; /* (vertices before the list) */
            l[i].len = (l[i].off + l[i].bytes - l[i].a0 + 31) & ~31u;
            for (k = 0; k < l[i].len; k++) kh1_natvb_mem[l[i].a0 + k] = (u8)rnd(0.0f, 255.0f);
            kh1_natvb_ix_put(l[i].off, kh1_natvb_mem + l[i].off, l[i].bytes);
        }
        for (i = 0; i < LISTS; i++)
            if (l[i].len) {
                u32 g = *gpu;
                bad += ix_list_bad(l[i].off, l[i].bytes, gpu);
                *cached += g == *gpu;
            }
    }
    for (i = 0; i < LISTS; i++)
        if (l[i].len) kh1_natvb_ix_drop(l[i].a0, l[i].len);
    return bad;
}
static void ixcopy(void) {
    static u8 arena[80 * 1024], arena2[72 * 1024];
    u32 gpu = 0, cached = 0, bad;
    u8 *full = kh1_natvb_ixm;
    kh1_natvb_mirror = 1;
    kh1_natvb_ixc = 1;
    kh1_natvb_ixc_kb = 256; /* (more than the arena's pages: a slot each) */
    kh1_natvb_mem = arena;
    kh1_natvb_bytes = sizeof arena;
    kh1_natvb_mirror_ready();
    CHECK("natvbixc: made with a slot a page, no full copy", kh1_natvb_ixc_tab && kh1_natvb_ixc_n[3] == 160 && kh1_natvb_ixm == full);
    bad = ix_random(&gpu, &cached);
    CHECK("natvbixc: every live list read right, all from the copy", !bad && !gpu && cached > 1000);
    CHECK("natvbixc: every page given back once its lists are dropped", !kh1_natvb_ixc_n[0] && !kh1_natvb_ixc_n[2]);
    kh1_natvb_ixc_kb = 9;
    kh1_natvb_ixc_n[1] = 0;
    kh1_natvb_mem = arena2;
    kh1_natvb_bytes = sizeof arena2;
    kh1_natvb_mirror_ready();
    cached = 0;
    bad = ix_random(&gpu, &cached);
    CHECK("natvbixc full: every live list read right, some from the arena", !bad && gpu > 1000 && cached > 1000);
    CHECK("natvbixc full: puts refused, never over the pool, all given back",
          kh1_natvb_ixc_n[2] > 100 && kh1_natvb_ixc_n[1] == 18 && !kh1_natvb_ixc_n[0]);
    kh1_natvb_ixc_mut = 1;
    CHECK("natvbixc: the mutant that puts a wrong index is seen", ix_random(&gpu, &cached) > 0);
    kh1_natvb_ixc_mut = 2;
    CHECK("natvbixc: the mutant that gives a page back too early is seen", ix_random(&gpu, &cached) > 0);
    kh1_natvb_ixc_mut = 0;
}

int main(void) {
    mirror();
    ixcopy();
    lift();
    foldfast();
    rbfold();
    skin();
    fold();
    cull();
    tris();
    tris0();
    if (fails) { printf("natdraw_test: %d of %d checks failed\n", fails, checks); return 1; }
    printf("natdraw_test: PASS (%d checks)\n", checks);
    return 0;
}
