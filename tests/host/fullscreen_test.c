/* host/port/fullscreen.c's table under host/null/dmawalk.c's walk (#414), on made-up packets of the underwater sway's
 * shapes (no game data): the sway (sceneeff.c func_001032b0) queues its copy of the target by reference in a chain of
 * its own, so the packet is no send's start.  The table's symbols are defined here and its own rows are what the walk
 * finds.  tests/port_selftest.sh builds it with gcc -m32 when that works. */
#include "common.h"
#include "../../host/null/dmawalk.h"
#include "../../host/null/gsregs.h"
#include "../../host/null/gsqueue.h"
#include "platform/canvas.h"
#include "platform/fullscreen.h"

int printf(const char *, ...);

int kh1_host_trace = 2;

/* the packets the table lists: the two this test sends, the others by name only */
u32 D_002A5CE0[47][4] ALIGNED(16); /* the copy into the Z area */
u32 D_002A5FD0[1][4] ALIGNED(16);  /* its REFE tag, the lens grid's send */
#define NAMED(x) u32 x[4] ALIGNED(16)
NAMED(D_002A6500); NAMED(D_002A6890); NAMED(D_002A6070); NAMED(D_002A61E0); NAMED(D_002A4ED0); NAMED(D_002A4FC0);
NAMED(D_002B6760); NAMED(D_002BC980); NAMED(D_002A6110); NAMED(D_002B66B0); NAMED(D_002A4DD0); NAMED(D_002A4B60);
NAMED(D_002A5A90); NAMED(D_002A5620); NAMED(D_002A5AC0); NAMED(D_002A6A40); NAMED(D_002A6AA0); NAMED(D_002B65E0);
NAMED(D_003DAE30); NAMED(D_003DAF60); NAMED(D_003DB050);

static u32 chain[48][4] ALIGNED(16); /* the sway's own chain: REF tags and an END (dmapool.c's D_00494A90) */
static u32 fan[6][4] ALIGNED(16);    /* its triangle fan, written from C (func_00106ca8) */
static u32 state[19][4] ALIGNED(16); /* the copy's end state, 16 column scissors of one qword each, the last state */
static u32 cols[16][2][4] ALIGNED(16);
static u32 other[8][4] ALIGNED(16);  /* a send that is in no row */

static const char *where(u32 a, u32 n) {
    static const struct { const void *p; u32 n; } r[] = {
        { D_002A5CE0, sizeof D_002A5CE0 }, { D_002A5FD0, sizeof D_002A5FD0 }, { chain, sizeof chain }, { fan, sizeof fan },
        { state, sizeof state }, { cols, sizeof cols }, { other, sizeof other },
    };
    u32 i;
    for (i = 0; i < sizeof r / sizeof r[0]; i++)
        if (a >= (u32)(unsigned long)r[i].p && a + n <= (u32)(unsigned long)r[i].p + r[i].n) return "mem";
    return 0;
}

static void q(u32 (*p)[4], u32 a, u32 b, u32 c, u32 d) { (*p)[0] = a; (*p)[1] = b; (*p)[2] = c; (*p)[3] = d; }

/* D_002A5CE0's shape (as tests/host/present_test.c's zcopy_packet): FRAME_1 the Z area, TEX0_1 the target, 16 strips
 * of 32 pixels, each 1.5 left of and above its texels: x 32k - 1.5 .. 32k + 30.5, u 32k .. 32k + 32 */
static void copy_packet(void) {
    int i = 0, k;
    q(&D_002A5CE0[i++], 1, 6u << 28, 0xEEEEEE, 0);
    q(&D_002A5CE0[i++], 0x31u << 24, 1, 0x4E, 0);
    q(&D_002A5CE0[i++], 0x70 | 8 << 16 | 1 << 24, 0, 0x4C, 0);
    q(&D_002A5CE0[i++], 0x1A00 | 8 << 14 | 1 << 20 | 9u << 26 | 1u << 30, 2 | 1 << 2, 0x06, 0);
    q(&D_002A5CE0[i++], 1 << 16 | 1 << 17, 0, 0x47, 0);
    q(&D_002A5CE0[i++], 0x44, 0, 0x42, 0);
    q(&D_002A5CE0[i++], 1 << 5 | 1 << 6, 0, 0x14, 0);
    q(&D_002A5CE0[i++], 1, 1u << 26 | 2u << 28, 0x10, 0);
    q(&D_002A5CE0[i++], 0x116, 0, 0x80808080, 0x3F800000);
    q(&D_002A5CE0[i++], 16, 1u << 26 | 4u << 28, 0x5353, 0);
    for (k = 0; k < 16; k++) {
        q(&D_002A5CE0[i++], (u32)(k * 512), 0, (u32)(0x6FE8 + k * 512) | 0x73E8u << 16, 0xFFFFFFFE);
        q(&D_002A5CE0[i++], (u32)(k * 512 + 512) | 0x1800u << 16, 0, (u32)(0x6FE8 + k * 512 + 512) | 0x8BE8u << 16, 0xFFFFFFFE);
    }
    q(&D_002A5CE0[i++], 1 | 1 << 15, 4u << 28, 0xEEEE, 0);
    q(&D_002A5CE0[i++], 0x70 | 0x31u << 24, 0, 0x4E, 0);
    q(&D_002A5CE0[i++], 0xD0 | 8 << 16, 0, 0x4C, 0);
    q(&D_002A5CE0[i++], 0x44, 0, 0x42, 0);
    q(&D_002A5CE0[i++], 0x0E00 | 8 << 14 | 1 << 20 | 9u << 26 | 1u << 30, 2 | 1 << 2, 0x06, 0);
    q(&D_002A5FD0[0], 47, (u32)(unsigned long)D_002A5CE0, 0, 0); /* REFE */
}

/* the sway's chain under a view with side sixteenths at each side, as func_001032b0 queues it (PLAT_VIEW_GX0 / GX1 /
 * W16): the copy, its end state, then the copy drawn back as one fan a column, u0 sixteenths in from its edges */
static u32 sway(s32 side, u32 u0) {
    u32 u1 = (u32)(8192 + 2 * side) - u0, v0 = 64, v1 = 0x1800 - 64, gx0 = (u32)(0x7000 - side), gx1 = (u32)(0x9000 + side);
    int k, n = 0;
#define REF(p, qwc) (q(&chain[n], (qwc) | 0x30000000u, (u32)(unsigned long)(p), 0, 0), n++)
    q(&state[0], 1 | 1 << 15, 2u << 28, 0xEE, 0);
    q(&state[1], 1 << 16 | 1 << 17, 0, 0x47, 0);
    q(&state[2], 0x70 | 0x31u << 24, 1, 0x4E, 0);
    q(&state[3], 1 | 1 << 15, 2u << 28, 0xEE, 0);
    q(&state[4], 511u << 16, 383u << 16, 0x40, 0);
    q(&state[5], 0x70 | 0x31u << 24, 0, 0x4E, 0);
    q(&fan[0], 1 | 1 << 15, 1u << 26 | 10u << 28, 0x53535310, 0x53);
    q(&fan[1], 0x115, 0, 0x80808080, 1);
    q(&fan[2], u0 | v0 << 16, 0, gx0 | 0x7400u << 16, 0xFFFFFFFE);
    q(&fan[3], u1 | v0 << 16, 0, gx1 | 0x7400u << 16, 0xFFFFFFFE);
    q(&fan[4], u1 | v1 << 16, 0, gx1 | 0x8C00u << 16, 0xFFFFFFFE);
    q(&fan[5], u0 | v1 << 16, 0, gx0 | 0x8C00u << 16, 0xFFFFFFFE);
    REF(D_002A5CE0, 47);
    REF(state, 3);
    for (k = 0; k < 16; k++) {
        q(&cols[k][0], 1 | 1 << 15, 1u << 28, 0xE, 0);
        q(&cols[k][1], (u32)(k * 32) | (u32)(k * 32 + 31) << 16, 383u << 16, 0x40, 0);
        REF(cols[k], 2);
        REF(fan, 6);
    }
    REF(state + 3, 3);
    q(&chain[n], 0x70000000, 0, 0, 0);
    return (u32)(unsigned long)chain;
}

/* a flat sprite over the 4:3 canvas in an END tag: in no row, so never stretched */
static u32 other_send(void) {
    q(&other[0], 0x70000004, 0, 0, 0);
    q(&other[1], 3 | 1 << 15, 1u << 28, 0xE, 0);
    q(&other[2], 6, 0, 0x00, 0);
    q(&other[3], 0x7000 | 0x7400u << 16, 0, 0x05, 0);
    q(&other[4], 0x9000 | 0x8C00u << 16, 0, 0x05, 0);
    return (u32)(unsigned long)other;
}

/* the primitives a walk draws, as the hook gets them */
static struct { u32 prim, n; KH1GsVert v[3]; } got[64];
static u32 ngot;
static void hook(u32 prim, const KH1GsVert *v, u32 n, u32 st) {
    u32 i;
    (void)st;
    if (ngot < 64) {
        got[ngot].prim = prim;
        got[ngot].n = n;
        for (i = 0; i < n && i < 3; i++) got[ngot].v[i] = v[i];
    }
    ngot++;
}
#define GX(p, i) ((s32)(got[p].v[i].xy & 0xFFFF) - 0x7000) /* canvas sixteenths */
#define GU(p, i) ((s32)(got[p].v[i].uv & 0x3FFF))

static int fails, checks;
#define CHECK(name, cond) do { checks++; if (!(cond)) { printf("fullscreen_test: %s: %s\n", what, name); fails++; } } while (0)

static void walk(const char *what, u32 tadr) {
    ngot = 0;
    CHECK("the walk", kh1_dma_walk(2, 0x104, tadr, where) == 0);
    if (kh1_gsq_on) kh1_gsq_sync();
}

/* the game's environment before the effects, the view on (m > 0) or off as plat_null.c's kh1_null_hud_wide does */
static void view(s32 m) {
    kh1_gs_reset();
    kh1_gs_write(0x18, 0x7000, 0x7400);
    kh1_gs_write(0x40, 511u << 16, 383u << 16);
    if (m) {
        kh1_dma_fullscreen(kh1_fullscreen, kh1_nfullscreen, -m, 8192 + 2 * m);
        kh1_gs_view(-m, 8192 + 2 * m);
    } else {
        kh1_dma_fullscreen(0, 0, 0, 0);
        kh1_gs_view(0, 8192);
    }
}

/* the sway under a view m sixteenths wider at each side (0: the PS2's), with the inset u0 */
static void sway_case(const char *what, s32 m, u32 u0) {
    s32 w = 8192 + 2 * m, last, reads;
    u32 k, i, ok_x, ok_off, ok_fan;
    view(m);
    walk(what, sway(m, u0));
    CHECK("16 strips and 16 fans of two triangles", ngot == 48);
    if (ngot != 48) return;
    /* the copy: strips that meet from the view's left edge to its right, each texel on its own pixel: X is 1.5 pixels
     * left of u as in the packet, whatever the view's width (1.5: the bilinear sample is one texel's middle), to the
     * sixteenth that the stretch rounds an edge by (canvas.c scale13); scaled with the rest it would be 2 pixels */
    for (k = 0, ok_x = ok_off = 1; k < 16; k++) {
        if (got[k].prim != 0x116 || got[k].n != 2 || GU(k, 0) != kh1_canvas_stretch_u((s32)(k * 512), w) ||
            GU(k, 1) != kh1_canvas_stretch_u((s32)(k * 512 + 512), w) || (k && GX(k, 0) != GX(k - 1, 1))) ok_x = 0;
        for (i = 0; i < 2; i++) {
            s32 d = GX(k, i) + m - GU(k, i) + 24;
            if (d < -1 || d > 1 || (!m && d)) ok_off = 0;
        }
    }
    CHECK("the copy's strips over the whole view", ok_x && GU(0, 0) == 0 && GU(15, 1) == w && GX(0, 0) <= -m);
    CHECK("the copy one texel a pixel", ok_off);
    /* the fans drawn from C are the view's already: not stretched again */
    for (k = 16, ok_fan = 1; k < 48; k += 2)
        if (got[k].prim != 0x115 || got[k].n != 3 || GX(k, 0) != -m || GX(k, 1) != 8192 + m || GU(k, 0) != (s32)u0 ||
            GU(k, 1) != w - (s32)u0 || GX(k + 1, 2) != -m || GU(k + 1, 2) != (s32)u0) ok_fan = 0;
    CHECK("the fans as C wrote them", ok_fan);
    /* the fans read no column the copy did not write: pixel p is drawn where x0 <= p < x1, and the view's last pixel
     * reads (bilinear) up to the texel at u + 0.5 */
    last = (GX(15, 1) + m + 15) / 16 - 1;
    k = (u32)(w + 15) / 16 - 1; /* the view's last pixel column */
    reads = (s32)(((f32)u0 + (f32)(k * 16) * (f32)(w - 2 * (s32)u0) / (f32)w) / 16.0f - 0.5f + 0.001f) + 1;
    if (reads > last) printf("fullscreen_test: %s: the fan reads column %d, the copy's last is %d\n", what, reads, last);
    CHECK("no column read that the copy left out", reads <= last);
    /* the next send has no stretch left over */
    walk(what, other_send());
    CHECK("the next send as it is", ngot == 1 && GX(0, 0) == 0 && GX(0, 1) == 8192);
}

/* the lens grid's send of the same packet, listed by its tag: its own row's stretch, before and after a sway */
static void lens_case(const char *what, s32 m) {
    s32 w = 8192 + 2 * m;
    u32 k, ok = 1;
    view(m);
    walk(what, (u32)(unsigned long)D_002A5FD0);
    CHECK("16 strips", ngot == 16);
    for (k = 0; k < 16 && ngot == 16; k++)
        if (GX(k, 0) != kh1_canvas_stretch_x(0x6FE8 + (s32)k * 512, -m, w) - 0x7000 ||
            GU(k, 1) != kh1_canvas_stretch_u((s32)(k * 512 + 512), w)) ok = 0;
    CHECK("stretched by its own row", ok);
    walk(what, other_send());
    CHECK("the next send as it is", ngot == 1 && GX(0, 0) == 0 && GX(0, 1) == 8192);
}

int main(void) {
    copy_packet();
    kh1_gs_prim_hook = hook;
    /* 960 x 544's view (host/port/view.c: 1325 sixteenths a side) and the PS2's 4:3, at the sway's least inset (one
     * pixel) and its most (seven), then the same with the blocks on the GS worker's queue, where they join in runs */
    sway_case("wide", 1325, 16);
    sway_case("wide, the most inset", 1325, 112);
    lens_case("wide, the lens grid", 1325);
    sway_case("wide off", 0, 16);
    lens_case("wide off, the lens grid", 0);
    if (kh1_gsq_start_inline(1u << 20)) {
        printf("fullscreen_test: no GS queue\n");
        fails++;
    } else {
        kh1_dma_quiet = 1;
        sway_case("wide, queued", 1325, 16);
        lens_case("wide, the lens grid queued", 1325);
        sway_case("wide off, queued", 0, 16);
        kh1_dma_quiet = 0;
    }
    if (fails) {
        printf("fullscreen_test: %d of %d checks failed\n", fails, checks);
        return 1;
    }
    printf("fullscreen_test: PASS (%d checks)\n", checks);
    return 0;
}
