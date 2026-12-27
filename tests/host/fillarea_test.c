/* #527 (docs/DEBUG.md "How much of the screen the draws cover"): the fill counters' area, fillstat= and gsfill=
 * (host/port/cmdbuf.c kh1_cmd_tri_area, fill_frame).
 *
 *   triangles  kh1_cmd_tri_area on made-up triangles: inside the rectangle, across each edge and corner, around it,
 *              outside, with no area, with a corner that is a NaN, an infinity or far off any screen; 4,000 random
 *              ones against a second method (the width integrated line by line), and the parts of one triangle in nine
 *              tiles adding up to the whole
 *   scene      a recorded frame of known size, fed to the recorder as cmdbuf_test.c does: sprites inside, across the
 *              edge and outside, a strip's triangles, lines, a column group (the sprite repeated under 16 column
 *              scissors, one command), a draw into a smaller target, the bulk path; at scale 1 and 2, and with the
 *              keys off
 *
 * A vertex lies half a GS pixel right and down of its place (the GS samples at whole positions, a GPU at the middle of a
 * pixel), so a sprite over the whole target reads half a pixel short on two sides.
 *
 * Includes cmdbuf.c itself (CMDBUF_C: tests/port_selftest.sh's mutants give another copy).  Made-up data only. */
#ifndef CMDBUF_C
#define CMDBUF_C "../../host/port/cmdbuf.c"
#endif
#include CMDBUF_C
#include "platform/canvas.h"

static unsigned long now;
unsigned long kh1_host_frame(void) { return now; }

static int fails, checks;
#define CHECK(name, cond) do { checks++; if (!(cond)) { printf("fillarea_test: FAIL %s\n", name); fails++; } } while (0)
static int near(double a, double b, double eps) { return a - b < eps && b - a < eps; }
static f32 bits(u32 w) { f32 f; memcpy(&f, &w, 4); return f; }

/* ---- triangles ---- */
static double area(f32 ax, f32 ay, f32 bx, f32 by, f32 cx, f32 cy, s32 x0, s32 y0, s32 x1, s32 y1) {
    KH1GpuVert v[3];
    memset(v, 0, sizeof v);
    v[0].x = ax; v[0].y = ay;
    v[1].x = bx; v[1].y = by;
    v[2].x = cx; v[2].y = cy;
    return kh1_cmd_tri_area(v, x0, y0, x1, y1);
}
/* the second method: the triangle's width between x0 and x1 on many lines of the rectangle */
static double lines_area(const f32 *t, s32 x0, s32 y0, s32 x1, s32 y1) {
    const int per = 64;
    double sum = 0.0;
    s32 i;
    for (i = y0 * per; i < y1 * per; i++) {
        const double y = (i + 0.5) / per;
        double lo = 1e9, hi = -1e9;
        int e;
        for (e = 0; e < 3; e++) {
            const f32 *a = t + e * 2, *b = t + (e + 1) % 3 * 2;
            double x;
            if ((a[1] <= y) == (b[1] <= y)) continue;
            x = a[0] + (y - a[1]) * ((double)b[0] - a[0]) / ((double)b[1] - a[1]);
            if (x < lo) lo = x;
            if (x > hi) hi = x;
        }
        if (lo < x0) lo = x0;
        if (hi > x1) hi = x1;
        if (hi > lo) sum += hi - lo;
    }
    return sum / per;
}
static u32 seed = 527;
static f32 rnd(f32 lo, f32 hi) {
    seed = seed * 1103515245u + 12345u;
    return lo + (hi - lo) * (f32)(seed >> 8 & 0xFFFF) / 65536.0f;
}
static void triangles(void) {
    const f32 nan = bits(0x7FC00000u), inf = bits(0x7F800000u), ninf = bits(0xFF800000u);
    u32 i, bad = 0;
    CHECK("inside: its whole area", near(area(10, 10, 110, 10, 10, 60, 0, 0, 678, 384), 2500, 0.01));
    CHECK("inside, the other winding", near(area(10, 10, 10, 60, 110, 10, 0, 0, 678, 384), 2500, 0.01));
    CHECK("across the left edge", near(area(-50, 0, 50, 0, -50, 100, 0, 0, 678, 384), 1250, 0.01));
    CHECK("across the top edge", near(area(0, -50, 100, -50, 0, 50, 0, 0, 678, 384), 1250, 0.01));
    CHECK("across the right edge", near(area(628, 0, 728, 0, 628, 100, 0, 0, 678, 384), 3750, 0.01));
    CHECK("across the bottom edge", near(area(0, 334, 100, 334, 0, 434, 0, 0, 678, 384), 3750, 0.01));
    CHECK("the right edge is the rectangle's, not a fixed 678", near(area(206, 0, 306, 0, 206, 100, 0, 0, 256, 192), 3750, 0.01));
    CHECK("the bottom edge is the rectangle's, not a fixed 384", near(area(0, 142, 100, 142, 0, 242, 0, 0, 256, 192), 3750, 0.01));
    CHECK("around the whole rectangle: the rectangle", near(area(-1000, -1000, 3000, -1000, -1000, 3000, 0, 0, 256, 192), 256 * 192, 0.5));
    CHECK("over a corner", near(area(-10, -10, 30, -10, -10, 30, 0, 0, 678, 384), 200, 0.01));
    CHECK("a rectangle not at 0, 0", near(area(0, 0, 200, 0, 0, 200, 50, 50, 100, 100), 2500, 0.01));
    CHECK("outside, left", area(-50, 0, -10, 0, -50, 100, 0, 0, 678, 384) == 0);
    CHECK("outside, right", area(700, 0, 900, 0, 700, 100, 0, 0, 678, 384) == 0);
    CHECK("outside, above", area(0, -100, 50, -100, 0, -10, 0, 0, 678, 384) == 0);
    CHECK("outside, below", area(0, 400, 50, 400, 0, 500, 0, 0, 678, 384) == 0);
    CHECK("outside, its box over the corner", area(-60, 20, 20, -60, -60, -60, 0, 0, 678, 384) == 0);
    CHECK("touching the edge from outside", area(-50, 0, 0, 0, 0, 100, 0, 0, 678, 384) == 0);
    CHECK("no area: a point", area(5, 5, 5, 5, 5, 5, 0, 0, 678, 384) == 0);
    CHECK("no area: a line", near(area(5, 5, 105, 105, 55, 55, 0, 0, 678, 384), 0, 0.001));
    CHECK("no area: an empty rectangle", area(0, 0, 100, 0, 0, 100, 50, 0, 50, 384) == 0 && area(0, 0, 100, 0, 0, 100, 60, 0, 50, 384) == 0);
    for (i = 0; i < 6; i++) {
        f32 t[6] = { 10, 10, 110, 10, 10, 60 };
        const f32 w[5] = { nan, inf, ninf, 1.0e20f, -2.0e6f };
        u32 j;
        for (j = 0; j < 5; j++) {
            double a;
            t[i] = w[j];
            a = area(t[0], t[1], t[2], t[3], t[4], t[5], 0, 0, 678, 384);
            if (a != 0) bad++; /* (a NaN is unequal too) */
        }
    }
    CHECK("a corner that is no position: 0", !bad);
    for (bad = i = 0; i < 4000; i++) {
        f32 t[6];
        double a, b;
        u32 j;
        for (j = 0; j < 6; j++) t[j] = i & 1 ? rnd(-40, 100) : rnd(-300, 400);
        a = area(t[0], t[1], t[2], t[3], t[4], t[5], 0, 0, 64, 48);
        b = lines_area(t, 0, 0, 64, 48);
        if (!near(a, b, 0.25)) bad++;
    }
    CHECK("random triangles: the same as by lines", !bad);
    for (bad = i = 0; i < 20000; i++) {
        f32 t[6];
        double sum = 0, all;
        s32 x, y;
        u32 j;
        for (j = 0; j < 6; j++) t[j] = rnd(0, 300);
        all = area(t[0], t[1], t[2], t[3], t[4], t[5], 0, 0, 300, 300);
        for (y = 0; y < 3; y++)
            for (x = 0; x < 3; x++) sum += area(t[0], t[1], t[2], t[3], t[4], t[5], x * 100, y * 100, x * 100 + 100, y * 100 + 100);
        if (!near(sum, all, 0.25)) bad++;
    }
    CHECK("the parts in nine tiles add up", !bad);
}

/* ---- the recorded scene ---- */
static KH1CmdRec rec;
static u8 vm[KH1_RING_FRAMES][64 << 10] __attribute__((aligned(64))), um[KH1_RING_FRAMES][16 << 10] __attribute__((aligned(64)));
static f32 scale = 1.0f;
#define F_MAIN (0xD0 | 8 << 16)
#define F_SLOT (0x1B0 | 4 << 16)
#define SC(a, b) ((u32)(a) | (u32)((b) - 1) << 16)
#define OVER 0x44
static u32 x16(s32 px) { return (u32)(0x7000 + px * 16) & 0xFFFF; }
/* n corners (window pixels) of a PRIM in a state; the primitives it makes go to the recorder one at a time, or with
 * bulk the first so and the rest together (kh1_cmd_prims_put) */
static void draw(u32 frame_lo, u32 prim, u32 sc_lo, u32 sc_hi, const s32 *xy, u32 n, u32 alpha, int bulk) {
    static const KH1Canvas c43 = { 1.0f, 0.0f, 0.0f, 0, 8192 };
    static KH1GpuVert bv[384];
    KH1DrawRegs g;
    KH1DrawState d;
    KH1RenderPass p;
    KH1PrimAsm pa;
    KH1PaVert v, out[6];
    KH1VertCtx vc;
    KH1GpuVert gv[6];
    u32 i, k, k2, sig, nb = 0, per = 0, done = 0;
    memset(&g, 0, sizeof g);
    g.prim = prim;
    g.frame_lo = frame_lo;
    g.zbuf_lo = 0x31000070;
    g.zbuf_hi = 1;
    g.alpha_lo = OVER;
    g.clamp_lo = 5;
    kh1_drawstate_of(&g, &d);
    kh1_target_of(frame_lo, 0, g.zbuf_lo, g.zbuf_hi, 0, sc_lo, sc_hi, 0x7000, 0x7000, &c43, scale, &p);
    kh1_vertex_ctx(&vc, &p, g.zbuf_lo, prim, 0, 0);
    memset(&pa, 0, sizeof pa);
    memset(&v, 0, sizeof v);
    kh1_pa_prim(&pa, prim);
    v.rgba = 0x808080u | alpha << 24;
    for (i = 0; i < n; i++) {
        v.xy = x16(xy[i * 2]) | x16(xy[i * 2 + 1]) << 16;
        k = kh1_pa_vertex(&pa, &v, 1, out);
        if (!k) continue;
        kh1_vertex_of(&vc, out, k, gv);
        if (bulk && done) {
            memcpy(bv + nb, gv, k * sizeof *gv);
            nb += k;
            per = k;
            continue;
        }
        for (sig = prim, k2 = 0; k2 < k; k2++) sig = sig * 31 + (u32)(s32)gv[k2].x * 977 + (u32)(s32)gv[k2].y * 7919;
        kh1_cmd_prim(&rec, &d, &p, gv, k, sig | 1); /* (the same primitive has the same signature: a column group) */
        done = 1;
    }
    if (nb && !kh1_cmd_prims_put(&rec, &d, bv, per, nb / per)) CHECK("the bulk path took the triangles", 0);
}
#define TRIS (3 | 1 << 6)
#define STRIP (4 | 1 << 6)
#define LINES (1 | 1 << 6)
#define SPRITE (6 | 1 << 6)
static void sprite(u32 frame_lo, u32 sc_lo, u32 sc_hi, s32 x0, s32 y0, s32 x1, s32 y1, u32 alpha) {
    s32 xy[4];
    xy[0] = x0; xy[1] = y0; xy[2] = x1; xy[3] = y1;
    draw(frame_lo, SPRITE, sc_lo, sc_hi, xy, 2, alpha, 0);
}
static void one_frame(void) {
    kh1_cmd_frame(&rec);
    now++;
}
static void done_frame(void) { kh1_cmd_reset_frame(&rec); }
static u32 kpx0, bkpx0, prims0, a0k0, a0p0;
static void mark(void) {
    kpx0 = kh1_cmd_fill_kpx; bkpx0 = kh1_cmd_fill_bkpx; prims0 = kh1_cmd_fill_prims;
    a0k0 = kh1_cmd_fill_a0kpx; a0p0 = kh1_cmd_fill_a0prims;
}
/* one frame of what's recorded: K pixels, of them of alpha 0, triangles, triangles of alpha 0; and gsfill's part, the
 * pixels of the draws into the 3D target */
static void expect(const char *name, u32 kpx, u32 a0k, u32 tris, u32 a0p, double main_px) {
    const double g0 = gf_all;
    one_frame();
    if (kh1_cmd_fill_kpx - kpx0 != kpx || kh1_cmd_fill_bkpx - bkpx0 != kpx || kh1_cmd_fill_a0kpx - a0k0 != a0k ||
        kh1_cmd_fill_prims - prims0 != tris || kh1_cmd_fill_a0prims - a0p0 != a0p || !near(gf_all - g0, main_px, 1.0))
        printf("fillarea_test: %s at scale %.0f: %u K pixels (%u blended, %u alpha 0), %u triangles (%u alpha 0), %.0f pixels "
               "in the 3D target; expected %u, %u, %u (%u), %.0f\n", name, scale, kh1_cmd_fill_kpx - kpx0,
               kh1_cmd_fill_bkpx - bkpx0, kh1_cmd_fill_a0kpx - a0k0, kh1_cmd_fill_prims - prims0,
               kh1_cmd_fill_a0prims - a0p0, gf_all - g0, kpx, a0k, tris, a0p, main_px);
    CHECK(name, kh1_cmd_fill_kpx - kpx0 == kpx && kh1_cmd_fill_bkpx - bkpx0 == kpx && kh1_cmd_fill_a0kpx - a0k0 == a0k &&
          kh1_cmd_fill_prims - prims0 == tris && kh1_cmd_fill_a0prims - a0p0 == a0p && near(gf_all - g0, main_px, 1.0));
    done_frame();
}
static void scene(void) {
    const u32 s2 = (u32)(scale * scale), full = SC(0, 512), tall = SC(0, 384);
    s32 xy[128 * 6];
    u32 i;
    mark();
    sprite(F_MAIN, full, tall, 64, 64, 192, 128, 0x40);
    expect("a sprite inside: once, two triangles", 8 * s2, 0, 2, 0, 8192.0 * s2);
    mark();
    sprite(F_MAIN, full, tall, 64, 64, 192, 128, 0);
    expect("a sprite of alpha 0: counted there too", 8 * s2, 8 * s2, 2, 2, 8192.0 * s2);
    mark();
    sprite(F_MAIN, full, tall, 448, 64, 1472, 128, 0x40);
    sprite(F_MAIN, full, tall, -960, 0, 64, 64, 0x40);
    expect("across the target's right and left edge: the parts inside", 8 * s2, 0, 4, 0, 8192.0 * s2);
    mark();
    sprite(F_MAIN, full, tall, 600, 0, 1624, 384, 0x40);
    sprite(F_MAIN, full, tall, 0, 400, 512, 700, 0x40);
    sprite(F_MAIN, full, tall, -800, -800, -1, -1, 0x40);
    expect("outside: nothing", 0, 0, 6, 0, 0.0);
    mark();
    sprite(F_MAIN, SC(0, 64), SC(0, 64), -512, -512, 1024, 1024, 0x40);
    expect("a scissor in the target: its part", 4 * s2, 0, 2, 0, 4096.0 * s2);
    mark();
    for (i = 0; i < 16; i++) sprite(F_MAIN, SC(32 * i, 32 * i + 32), tall, 0, 0, 512, 384, 0x40);
    expect("16 columns of one sprite: the screen once", (u32)(511.5 * 383.5 * s2 / 1024), 0, 2, 0, 511.5 * 383.5 * s2);
    mark();
    sprite(F_SLOT, SC(0, 1024), SC(0, 1024), 0, 0, 2048, 2048, 0x40);
    i = rec.npass ? rec.pass[0].w * rec.pass[0].h : 0;
    printf("fillarea_test: the small target %u x %u\n", rec.pass[0].w, rec.pass[0].h);
    CHECK("the small target is smaller than 678 x 384", i && i < 678u * 384u * s2);
    expect("over a smaller target: that target's size", i / 1024, 0, 2, 0, 0.0);
    mark();
    xy[0] = 0; xy[1] = 0; xy[2] = 128; xy[3] = 0; xy[4] = 0; xy[5] = 128; xy[6] = 128; xy[7] = 128; xy[8] = 0; xy[9] = 256;
    draw(F_MAIN, STRIP, full, tall, xy, 5, 0x40, 0);
    expect("a strip: its three triangles", 24 * s2, 0, 3, 0, 24576.0 * s2);
    mark();
    xy[0] = 0; xy[1] = 0; xy[2] = 500; xy[3] = 300;
    draw(F_MAIN, LINES, full, tall, xy, 2, 0x40, 0);
    expect("a line: no area", 0, 0, 0, 0, 0.0);
    mark();
    for (i = 0; i < 128; i++) { /* 128 triangles of 32 pixels: each less than a K pixel */
        const s32 x = (s32)(i % 32) * 8, y = (s32)(i / 32) * 8;
        s32 *t = &xy[i * 6];
        t[0] = x; t[1] = y; t[2] = x + 8; t[3] = y; t[4] = x; t[5] = y + 8;
    }
    draw(F_MAIN, TRIS, full, tall, xy, 128 * 3, 0x40, 0);
    expect("small triangles add up", 4 * s2, 0, 128, 0, 4096.0 * s2);
    mark();
    draw(F_MAIN, TRIS, full, tall, xy, 128 * 3, 0x40, 1);
    expect("and in bulk", 4 * s2, 0, 128, 0, 4096.0 * s2);
    mark();
    sprite(F_MAIN, full, tall, 8, 8, 40, 24, 0x40);
    expect("half a K pixel: not yet one", (u32)(512 * s2 / 1024), 0, 2, 0, 512.0 * s2);
    mark();
    sprite(F_MAIN, full, tall, 8, 8, 40, 24, 0x40);
    expect("but the next frame's half makes one", (u32)(1024 * s2 / 1024) - (u32)(512 * s2 / 1024), 0, 2, 0, 512.0 * s2);
    /* a corner gone NaN: that triangle is left out, its neighbours count */
    mark();
    xy[0] = 0; xy[1] = 0; xy[2] = 128; xy[3] = 0; xy[4] = 0; xy[5] = 64; xy[6] = 0; xy[7] = 0; xy[8] = 128; xy[9] = 0; xy[10] = 0; xy[11] = 64;
    draw(F_MAIN, TRIS, full, tall, xy, 6, 0x40, 0);
    ((KH1GpuVert *)(void *)kh1_cmd_verts(&rec, &rec.cmd[0]))[1].x = bits(0x7FC00000u);
    expect("a NaN corner: only the other triangle", 4 * s2, 0, 2, 0, 4096.0 * s2);
}
int main(void) {
    u32 k, n0;
    double g0;
    triangles();
    kh1_cmd_init(&rec, vm, sizeof vm[0], um, sizeof um[0]);
    /* the keys off: a frame counts nothing */
    mark();
    for (k = 0; k < 2; k++) {
        sprite(F_MAIN, SC(0, 512), SC(0, 384), 0, 0, 512, 384, 0);
        one_frame();
        done_frame();
    }
    CHECK("the keys off: nothing counted, no table", kh1_cmd_fill_kpx == kpx0 && kh1_cmd_fill_prims == prims0 && !gfg && !gfn);
    kh1_cmd_fillstat = 1;
    kh1_cmd_gsfill_f0 = (u32)now;
    kh1_cmd_gsfill_f1 = (u32)now + 1000;
    scene();
    scale = 2.0f;
    scene();
    /* gsfill's windows: F0 to F1, then every STEP */
    CHECK("gsfill: a picture is a frame with a draw into the 3D target", gf_pics == 2 * 13);
    n0 = gfn;
    CHECK("gsfill: its groups", n0 >= 1 && !gf_lost);
    now = kh1_cmd_gsfill_f1;
    kh1_cmd_gsfill_step = 10;
    g0 = 0;
    for (k = 0; k < 25; k++) {
        sprite(F_MAIN, SC(0, 512), SC(0, 384), 0, 0, 64, 64, 0x40);
        one_frame();
        done_frame();
        g0 = gf_all;
    }
    CHECK("gsfill: a window every STEP frames, counted from its start", near(g0, 5 * 4096.0 * 4, 1.0) && gf_pics == 5 && !gf_done);
    kh1_cmd_gsfill_step = 0;
    now = kh1_cmd_gsfill_f1;
    one_frame();
    CHECK("gsfill: with no STEP one window", gf_done == 1);
    printf("fillarea_test: %s (%d checks, %d failed)\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails != 0;
}
