/* #465 (docs/vita-build.md "Wide screen", renderer-spec 5.4 "#465"): the menus' window fills under a wide view.
 * tests/port_selftest.sh links the game's own C (src/text/winpart.nostrict.c, --gc-sections: only the two fills
 * and what they reach) under gcc -m32 with the callees stubbed here, and reads the packet each sends:
 * - func_00205938, the flat fill (the Load Menu's veil over the title), one sprite x0 .. x1;
 * - func_00205e30, the gradient fill (the field menu's, the Load / Save Menus' and the journal's header, footer
 *   and backdrop panels), a strip of four corners.
 * A fill that covers the whole 4:3 canvas (x 0x7000 .. 0x9000) runs to the view's edges (PLAT_VIEW_GX0 / GX1)
 * when kh1_widemenu is on and the view is wide, its other corners and colours unchanged; a narrower window, the
 * 4:3 view (margin 0: wide=0 / wide=2) and widemenu=0 keep the window's own x; the window's zoom (+0x48 bit 0)
 * scales the widened fill about the window's centre.  Before #465 the canvas-wide fills stayed at the 4:3 edges
 * (the "wide" cases fail). */
#include "common.h"
#include "platform/dma.h"
#include "platform/gs.h"
#include "platform/view.h"
#include "text/textwin.h"
#include "data/pieces/D_003F1A70.h"
#include "data/pieces/D_003F1E70.h"

int printf(const char *, ...);
void *memset(void *, int, __SIZE_TYPE__);

s32 kh1_view_side16; /* host/port/view.c's */
s32 kh1_widemenu = 1;
Q_3f1a70 D_003F1A70, D_003F1E70;

/* the callees */
static u64 scratch[64] __attribute__((aligned(16)));
static const u8 *sent;
static int nsent;
u64 *func_00122048(s32 n, s32 al) { (void)n; (void)al; memset(scratch, 0xEE, sizeof scratch); return scratch; }
void func_001220b8(void *p) { (void)p; }
u32 func_001edd88(u32 c, s32 a) { (void)a; return c; }
s32 func_001f4570(TextWin *w) { (void)w; return 0x8000; } /* the window's centre */
s32 func_001f45e0(TextWin *w) { (void)w; return 0x7A00; }
PlatDmaChan *PlatDmaGetChan(int id) { (void)id; return (PlatDmaChan *)0; }
void PlatDmaSend(PlatDmaChan *ch, void *tag) {
    (void)ch;
    if (tag != (void *)&D_003F1A70 && tag != (void *)&D_003F1E70) { sent = (const u8 *)tag; nsent++; }
}
int PlatGsSyncPath(int a, unsigned short b) { (void)a; (void)b; return 0; }

void func_00205938(TextWin *, s32);
void func_00205e30(TextWin *, s32 *);

static int fails, checks;
#define CHECK(what, cond) do { checks++; if (!(cond)) { fails++; printf("FAIL: %s\n", what); } } while (0)

/* the flat fill's sprite: Q3 tag, then tag, ad, d2 .. d5 (6 u64), then x0 y0 z0 w0 x1 y1 z1 w1 */
static void flat(TextWin *w, s32 *x0, s32 *x1, s32 *y0, s32 *y1) {
    const s32 *v;
    sent = 0;
    func_00205938(w, 0x64000000);
    v = (const s32 *)(sent + 16 + 48);
    *x0 = v[0]; *y0 = v[1]; *x1 = v[4]; *y1 = v[5];
}

/* the gradient fill's corners: two u64 of DMA tag, four u64 of header, then four {rgba, q, x y z w} */
static void grad(TextWin *w, s32 x[4], s32 y[4], u32 c[4]) {
    static s32 col[4] = { 0x80101010, 0x80202020, 0x80303030, 0x80404040 };
    int i;
    sent = 0;
    func_00205e30(w, col);
    for (i = 0; i < 4; i++) {
        const u8 *e = sent + 16 + 32 + i * 32;
        c[i] = (u32) * (const u64 *)e;
        x[i] = ((const s32 *)(e + 16))[0];
        y[i] = ((const s32 *)(e + 16))[1];
    }
}

/* the zoom as the C does it: about the centre 0x8000 by 0.5 in floats, truncated to s32 */
#define ZS(v) ((s32)(32768.0f + (f32)((v) - 0x8000) * 0.5f))

static void win(TextWin *w, s32 x, s32 wd, int zoom) {
    memset(w, 0, sizeof *w);
    w->x90 = 0x80;
    w->xb0 = x;
    w->xb4 = 0x7400 + 16 * 16;
    w->xb8 = (s16)wd;
    w->xba = 40 * 16;
    if (zoom) { w->u48.w.lo = 1; w->x74 = 0.5f; w->x78 = 0.5f; }
}

int main(void) {
    TextWin w;
    s32 x0, x1, y0, y1, x[4], y[4];
    u32 c[4];
    int wide, wm;
    for (wide = 0; wide < 2; wide++)
        for (wm = 0; wm < 2; wm++) {
            s32 l, r;
            kh1_view_side16 = wide ? 1325 : 0;
            kh1_widemenu = wm;
            l = wide && wm ? 0x7000 - 1325 : 0x7000;
            r = wide && wm ? 0x9000 + 1325 : 0x9000;
            /* a window at canvas 0, 512 wide: the menus' panels */
            win(&w, 0x7000, 0x2000, 0);
            flat(&w, &x0, &x1, &y0, &y1);
            CHECK(wide ? (wm ? "flat, wide: the view's edges" : "flat, wide, widemenu=0: 4:3") : "flat, 4:3: 4:3",
                  x0 == l && x1 == r);
            CHECK("flat: y kept", y0 == 0x7400 + 256 && y1 == 0x7400 + 256 + 640);
            grad(&w, x, y, c);
            CHECK(wide ? (wm ? "gradient, wide: the view's edges" : "gradient, wide, widemenu=0: 4:3")
                       : "gradient, 4:3: 4:3",
                  x[0] == l && x[2] == l && x[1] == r && x[3] == r);
            CHECK("gradient: y kept", y[0] == y[1] && y[2] == y[3] && y[0] == 0x7400 + 256 && y[2] == 0x7400 + 896);
            CHECK("gradient: colours kept", c[0] == 0x80101010 && c[1] == 0x80202020 && c[2] == 0x80303030 &&
                                                c[3] == 0x80404040);
            /* a narrower window (a list box) and one that starts inside the canvas: their own x */
            win(&w, 0x7000, 0x1000, 0);
            flat(&w, &x0, &x1, &y0, &y1);
            CHECK("flat: a half-width window keeps its x", x0 == 0x7000 && x1 == 0x8000);
            grad(&w, x, y, c);
            CHECK("gradient: a half-width window keeps its x", x[0] == 0x7000 && x[1] == 0x8000);
            win(&w, 0x7100, 0x1F00, 0);
            flat(&w, &x0, &x1, &y0, &y1);
            CHECK("flat: a window to the right edge keeps its x", x0 == 0x7100 && x1 == 0x9000);
            grad(&w, x, y, c);
            CHECK("gradient: a window to the right edge keeps its x", x[0] == 0x7100 && x[3] == 0x9000);
            /* an opening window (zoom 0.5 about its centre 0x8000): the widened fill scaled */
            win(&w, 0x7000, 0x2000, 1);
            flat(&w, &x0, &x1, &y0, &y1);
            CHECK("flat: the zoom scales the widened fill", x0 == ZS(l) && x1 == ZS(r));
            grad(&w, x, y, c);
            CHECK("gradient: the zoom scales the widened fill",
                  x[0] == ZS(l) && x[1] == ZS(r) && x[2] == x[0] && x[3] == x[1]);
        }
    CHECK("each fill one send", nsent == 4 * 2 * 4);
    printf("winfill: %d checks, %d failed (the menus' canvas-wide window fills under the wide view, #465)\n", checks, fails);
    return fails != 0;
}
