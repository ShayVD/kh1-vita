/* host/port/canvas.c, the 2D canvas map and the full-screen rules (include/platform/canvas.h,
 * docs/renderer-spec.md 5.3 step 1 and 5.4 "Session 93"), on made-up values: tests/port_selftest.sh builds
 * it with gcc -m32 when that works. */
#include "common.h"
#include "platform/canvas.h"
#include "platform/view.h"

int printf(const char *, ...);

static int fails, checks;
#define CHECK(name, cond) do { checks++; if (!(cond)) { printf("canvas_test: %s\n", name); fails++; } } while (0)

static int near(f32 a, f32 b) { return a - b < 0.01f && b - a < 0.01f; }

/* session 95: host/port/view.c is linked too, for kh1_view_init's margin; its matrix code needs these */
f32 D_00469F90[4], D_00469FA0[4], D_003730A0[140];
void sceVu0UnitMatrix(f32 m[4][4]) { (void)m; }
void sceVu0MulMatrix(f32 a[4][4], f32 b[4][4], f32 c[4][4]) { (void)a; (void)b; (void)c; }

int main(void) {
    KH1Canvas c;
    f32 x, y;
    s32 x0, x1, k, prev;

    /* the Vita: 4:3 canvas at 725.3 x 544, pillarboxed by 117.3; the view -1325 .. 9517 sixteenths */
    kh1_canvas_fit(&c, 960.0f, 544.0f);
    CHECK("vita: scale", near(c.s, 544.0f / 384.0f));
    CHECK("vita: offset", near(c.ox, (960.0f - 512.0f * 544.0f / 384.0f) / 2.0f) && near(c.oy, 0.0f));
    CHECK("vita: view", c.vx0 == -1325 && c.vw == 10842);
    kh1_canvas_map(&c, 0x7000, 0x7400, &x, &y);
    CHECK("vita: canvas top left", near(x, c.ox) && near(y, 0.0f));
    kh1_canvas_map(&c, 0x9000, 0x8C00, &x, &y);
    CHECK("vita: canvas bottom right", near(x, 960.0f - c.ox) && near(y, 544.0f));
    kh1_canvas_map(&c, 0x7000 + 256 * 16, 0x7400 + 192 * 16, &x, &y);
    CHECK("vita: centre", near(x, 480.0f) && near(y, 272.0f));
    /* the view's edges are the screen's (to a sixteenth's rounding) */
    kh1_canvas_map(&c, 0x7000 + c.vx0, 0x7400, &x, &y);
    CHECK("vita: view left = screen 0", x > -0.1f && x < 0.1f);
    kh1_canvas_map(&c, 0x7000 + c.vx0 + c.vw, 0x7400, &x, &y);
    CHECK("vita: view right = screen 960", x > 959.9f && x < 960.1f);

    /* a 4:3 screen: no bars, the view the canvas */
    kh1_canvas_fit(&c, 640.0f, 480.0f);
    CHECK("4:3: scale, no bars, view", near(c.s, 1.25f) && near(c.ox, 0.0f) && near(c.oy, 0.0f) && c.vx0 == 0 &&
          c.vw == 8192);
    /* narrower than 4:3: scaled to the width, letterboxed */
    kh1_canvas_fit(&c, 512.0f, 512.0f);
    CHECK("square: letterbox", near(c.s, 1.0f) && near(c.ox, 0.0f) && near(c.oy, 64.0f) && c.vw == 8192);

    /* the stretch: identity at 4:3; the canvas's edges to the view's; a point left of 0 rounds down */
    CHECK("stretch: 4:3 identity", kh1_canvas_stretch_x(0x7000, 0, 8192) == 0x7000 &&
          kh1_canvas_stretch_x(0x8234, 0, 8192) == 0x8234 && kh1_canvas_stretch_u(0x2008, 8192) == 0x2008);
    CHECK("stretch: left edge", kh1_canvas_stretch_x(0x7000, -1325, 10842) == 0x7000 - 1325);
    CHECK("stretch: right edge", kh1_canvas_stretch_x(0x9000, -1325, 10842) == 0x7000 + 9517);
    CHECK("stretch: centre stays", kh1_canvas_stretch_x(0x8000, -1325, 10842) == 0x8000);
    /* 1790.5 (the copy into the Z area): -1.5 px x 1.3235 = -1.985 px = -31.76 sixteenths -> -32 */
    CHECK("stretch: left of the canvas", kh1_canvas_stretch_x(0x7000 - 24, -1325, 10842) == 0x7000 - 1325 - 32);
    CHECK("stretch: u", kh1_canvas_stretch_u(0x2000, 10842) == 10842 && kh1_canvas_stretch_u(0, 10842) == 0 &&
          kh1_canvas_stretch_u(8, 10842) == 11);

    /* #546: an offset a packet has on purpose is kept, not stretched.  The frame copy's 16 strips (X 0 .. 512, u 0.5 ..
     * 512.5) read the middle of their own texels at every strip's edge and every screen's width, where the stretch alone
     * put them 10 or 11 sixteenths in at 960 x 544; an X of its own (the copy into the Z area's -1.5) likewise */
    {
        static const f32 scr[][2] = {{960, 544}, {1920, 1080}, {1280, 720}, {2560, 1080}, {800, 480}, {640, 480}};
        s32 i, u_ok = 1, x_ok = 1, same = 1, was = 1;
        for (i = 0; i < (s32)(sizeof scr / sizeof scr[0]); i++) {
            kh1_canvas_fit(&c, scr[i][0], scr[i][1]);
            for (k = 0; k <= 16; k++) {
                s32 at = kh1_canvas_stretch_x(0x7000 + k * 512, c.vx0, c.vw) - 0x7000 - c.vx0, d;
                if (kh1_canvas_stretch_u_off(k * 512 + 8, c.vw, 8) != at + 8) u_ok = 0;
                if (kh1_canvas_stretch_x_off(0x7000 + k * 512 - 24, c.vx0, c.vw, -24) - 0x7000 - c.vx0 != at - 24) x_ok = 0;
                if (kh1_canvas_stretch_u_off(k * 512 + 8, c.vw, 0) != kh1_canvas_stretch_u(k * 512 + 8, c.vw) ||
                    kh1_canvas_stretch_x_off(0x7000 + k * 512, c.vx0, c.vw, 0) - 0x7000 - c.vx0 != at) same = 0;
                d = kh1_canvas_stretch_u(k * 512 + 8, c.vw) - at;
                if (i == 0 && d != 10 && d != 11) was = 0;
            }
        }
        CHECK("offset: u's half texel kept", u_ok);
        CHECK("offset: X's 1.5 pixels kept", x_ok);
        CHECK("offset: none is the stretch", same);
        CHECK("offset: the stretch alone, 10 or 11 sixteenths", was);
        CHECK("offset: the ends", kh1_canvas_stretch_u_off(8, 10842, 8) == 8 && kh1_canvas_stretch_u_off(0x2008, 10842, 8) == 10850);
        CHECK("offset: 4:3 identity", kh1_canvas_stretch_u_off(0x1238, 8192, 8) == 0x1238 &&
              kh1_canvas_stretch_x_off(0x7000 - 24, 0, 8192, -24) == 0x7000 - 24);
    }

    /* the scissor rule: the full canvas is the view, a column the view's column; others their own */
    CHECK("scissor: full", kh1_canvas_scissor(0x01FF0000, 0x017F0000, -1325, 10842, &x0, &x1) == 1 &&
          x0 == -1325 && x1 == 9517);
    CHECK("scissor: full at 4:3", kh1_canvas_scissor(0x01FF0000, 0x017F0000, 0, 8192, &x0, &x1) == 1 &&
          x0 == 0 && x1 == 8192);
    CHECK("scissor: the display's full", kh1_canvas_scissor(0x01FF0000, 0x01BF0000, -1325, 10842, &x0, &x1) == 1 &&
          x0 == -1325 && x1 == 9517);
    CHECK("scissor: no column on the display", kh1_canvas_scissor(0x003F0020, 0x01BF0000, -1325, 10842, &x0, &x1) == 0);
    prev = -1325;
    for (k = 0; k < 16; k++) { /* the 16 columns tile the view without gaps */
        u32 lo = (u32)(k * 32) | (u32)(k * 32 + 31) << 16;
        if (kh1_canvas_scissor(lo, 0x017F0000, -1325, 10842, &x0, &x1) != 1 || x0 != prev || x1 <= x0) break;
        prev = x1;
    }
    CHECK("scissor: columns tile the view", k == 16 && prev == 9517);
    CHECK("scissor: column 1", kh1_canvas_scissor(0x003F0020, 0x017F0000, -1325, 10842, &x0, &x1) == 1 &&
          x0 == -1325 + 678 && x1 == -1325 + 1355);
    CHECK("scissor: a window", kh1_canvas_scissor(0x00FF0010, 0x017F0000, -1325, 10842, &x0, &x1) == 0 &&
          x0 == 16 * 16 && x1 == 256 * 16);
    CHECK("scissor: not the full height", kh1_canvas_scissor(0x01FF0000, 0x00BF0000, -1325, 10842, &x0, &x1) == 0 &&
          x0 == 0 && x1 == 8192);
    CHECK("scissor: an odd column", kh1_canvas_scissor(0x003F0010, 0x017F0000, -1325, 10842, &x0, &x1) == 0);

    /* session 94: the lens grid's REGION_CLAMP MAXU 510 grows with the view (510 + 166 at 960 x 544);
     * MINU, WMT and the high bits stay; REPEAT / CLAMP untouched; 1023 at most */
    {
        u32 lo = 2 | 2 << 2 | 3 << 4 | 510u << 14 | 1u << 24;
        CHECK("clamp: wide", kh1_canvas_stretch_clamp(lo, 10842) == ((lo & ~(0x3FFu << 14)) | 676u << 14));
        CHECK("clamp: 4:3", kh1_canvas_stretch_clamp(lo, 8192) == lo);
        CHECK("clamp: not a region", kh1_canvas_stretch_clamp(510u << 14 | 1, 10842) == (510u << 14 | 1));
        CHECK("clamp: at most 1023", (kh1_canvas_stretch_clamp(2 | 1000u << 14, 10842) >> 14 & 0x3FF) == 1023);
    }
    /* the inverse map: a screen pixel back to the canvas, and the bars outside 0 .. 512 */
    kh1_canvas_fit(&c, 960.0f, 544.0f);
    kh1_canvas_unmap(&c, 480.0f, 272.0f, &x, &y);
    CHECK("unmap: centre", near(x, 256.0f) && near(y, 192.0f));
    kh1_canvas_unmap(&c, 0.0f, 0.0f, &x, &y);
    CHECK("unmap: the left bar", x < -82.7f && x > -82.9f && near(y, 0.0f));
    kh1_canvas_map(&c, 0x7000 + 100 * 16, 0x7400 + 50 * 16, &x, &y);
    kh1_canvas_unmap(&c, x, y, &x, &y);
    CHECK("unmap: round trip", near(x, 100.0f) && near(y, 50.0f));

    /* session 95: one rounded margin.  The C passes (kh1_view_init, platform/view.h) and the present /
     * stretch (kh1_canvas_fit) give the same sixteenths, and every view.h form is exact in them */
    {
        static const f32 scr[][2] = {{960, 544}, {1920, 1080}, {1280, 720}, {2560, 1080}, {800, 480}, {640, 480}};
        for (k = 0; k < (s32)(sizeof scr / sizeof scr[0]); k++) {
            kh1_canvas_fit(&c, scr[k][0], scr[k][1]);
            kh1_view_init(scr[k][0] / scr[k][1]);
            CHECK("margin: view.c = canvas.c", kh1_view_side16 == -c.vx0 && PLAT_VIEW_W16 == c.vw);
            CHECK("margin: GX edges", PLAT_VIEW_GX0 == 0x7000 + c.vx0 && PLAT_VIEW_GX1 == 0x7000 + c.vx0 + c.vw);
            CHECK("margin: pixel edges", PLAT_VIEW_X0 * 16.0f == (f32)c.vx0 &&
                  PLAT_VIEW_X1 * 16.0f == (f32)(c.vx0 + c.vw) && PLAT_VIEW_SIDE * 16.0f == (f32)-c.vx0);
            CHECK("margin: markers", D_00469F90[0] == 1792.0f - PLAT_VIEW_SIDE && D_00469FA0[0] == 2304.0f + PLAT_VIEW_SIDE);
            CHECK("margin: the effects' screen limit (#540)", D_003730A0[19] == 256.0f + PLAT_VIEW_SIDE);
        }
        kh1_view_init(960.0f / 544.0f);
        CHECK("margin: vita 1325", kh1_view_side16 == 1325);
    }

    if (fails) { printf("canvas_test: %d of %d failed\n", fails, checks); return 1; }
    printf("canvas_test: PASS (%d checks)\n", checks);
    return 0;
}
