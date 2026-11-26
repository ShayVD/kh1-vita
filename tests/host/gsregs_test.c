/* host/null/gsregs.c on made-up writes and chains (no game data): tests/port_selftest.sh builds it with
 * gcc -m32 when that works, with host/null/dmawalk.c feeding it the way the host run does. */
#include "common.h"
#include "../../host/null/dmawalk.h"
#include "../../host/null/gsregs.h"
#include "platform/canvas.h"

int printf(const char *, ...);
int memcmp(const void *, const void *, __SIZE_TYPE__);
void *memset(void *, int, __SIZE_TYPE__);

int kh1_host_trace = 2;

static u32 mem[64][4] ALIGNED(16);

static const char *where(u32 a, u32 n) {
    return a >= (u32)(unsigned long)mem && a + n <= (u32)(unsigned long)mem + sizeof mem ? "mem" : 0;
}

#define A(i) ((u32)(unsigned long)mem[i])
static void q(int i, u32 a, u32 b, u32 c, u32 d) { mem[i][0] = a; mem[i][1] = b; mem[i][2] = c; mem[i][3] = d; }
static void clear(void) { int i; for (i = 0; i < 64; i++) q(i, 0, 0, 0, 0); }

static int fails;
#define CHECK(name, cond) do { if (!(cond)) { printf("gsregs_test: %s\n", name); fails++; } } while (0)

static KH1GsDraw d[8];

/* 2026-11-25 (hudquad): the primitives the hook gets, for the HUD quad loop's comparison */
#define HQ_MAX 16
static struct { u32 prim, n, state; KH1GsVert v[3]; } hq_got[2][HQ_MAX];
static u32 hq_n[2];
static int hq_side;
static void hq_hook(u32 prim, const KH1GsVert *v, u32 n, u32 state) {
    u32 i, k = hq_n[hq_side]++;
    if (k >= HQ_MAX) return;
    hq_got[hq_side][k].prim = prim;
    hq_got[hq_side][k].n = n;
    hq_got[hq_side][k].state = state;
    for (i = 0; i < n && i < 3; i++) hq_got[hq_side][k].v[i] = v[i];
}
u32 kh1_gs_packed_quad(const u32 *q, u32 nloop);
void kh1_gs_quad_check(int step, int bad);
extern u32 kh1_gs_hq_loops, kh1_gs_hq_slow, kh1_gs_hq_same, kh1_gs_hq_chk_n, kh1_gs_hq_chk_bad;
/* the HUD's environment and a GIF tag's PRE PRIM 0x15B, as func_002370c8 / func_002388b8 leave them */
static void hq_env(void) {
    kh1_gs_reset();
    kh1_gs_write(0x4C, 0x00A00000, 0);         /* FRAME_1: FBW 10 */
    kh1_gs_write(0x47, 0x0003000E, 0);         /* TEST_1 */
    kh1_gs_write(0x42, 0x00000044, 0x00000080); /* ALPHA_1 */
    kh1_gs_write(0x40, 0x027F0000, 0x01BF0000); /* SCISSOR_1 */
    kh1_gs_write(0x18, 0x6C00 << 0, 0x7900);   /* XYOFFSET_1 */
    kh1_gs_giftag(1, 0x15B);
}
/* n quads' loops (two a quad) at mem[0..]: [TEXFLUSH, TEX0_1, CLAMP_1, (UV, RGBAQ, XYZF2) x 3] */
static void hq_quads(int nq) {
    int i, l, j;
    for (i = 0; i < nq; i++)
        for (l = 0; l < 2; l++) {
            int b = (i * 2 + l) * 12;
            u32 x0 = 0x6C00 + 0x100 * i, y0 = 0x7900 + 0x80 * i;
            q(b + 0, 0, 0, 0x3F, 0);
            q(b + 1, 0x2A00C000u | (u32)i, 0x20000065, 0x06, 0); /* TEX0_1 (PSMT8 with a CLUT): the same twice a quad */
            q(b + 2, 0, 0, 0x08, 0);
            for (j = 0; j < 3; j++) {
                u32 c = (u32)(l ? (j == 0 ? 2 : j == 1 ? 1 : 3) : j); /* the second triangle: v2, v1, v3 */
                q(b + 3 + j * 3, (c & 1) * 0x100, (c >> 1) * 0x80, 0, 0);
                q(b + 4 + j * 3, 0x80, 0x40 + i, 0x20, 0x80);
                q(b + 5 + j * 3, x0 + (c & 1) * 0x200, y0 + (c >> 1) * 0x100, 0x10 << 4, 0);
            }
        }
}
static void hq_regs(int nloop) { /* the loops register by register, as gif_qword reads them */
    static const u32 desc[12] = { 0xE, 0xE, 0xE, 3, 1, 4, 3, 1, 4, 3, 1, 4 };
    int i, j;
    for (i = 0; i < nloop; i++)
        for (j = 0; j < 12; j++) kh1_gs_packed(desc[j], mem[i * 12 + j]);
}

/* a vertex as A+D writes it: RGBAQ then XYZ2 */
static void vert(u32 x, u32 y) {
    kh1_gs_write(0x01, 0x80808080, 0x3F800000);
    kh1_gs_write(0x05, x | y << 16, 0);
}

int main(void) {
    const KH1GsState *s = kh1_gs_state();
    u32 v[4];
    int n;

    /* the HUD's environment in one send (A+D: FRAME_1, TEST_1 ignore Z, CLAMP_1 5, ALPHA_1), then
     * a SPRITE with TME and ABE (PRE) of 2 PACKED RGBAQ + XYZ2 in the next: the state stays across
     * sends */
    kh1_gs_reset();
    clear();
    q(0, 0x70000005, 0, 0, 0);
    q(1, 4 | 1 << 15, 1 << 28, 0xE, 0);
    q(2, 0x00080000, 0, 0x4C, 0);
    q(3, 0x00030003, 0, 0x47, 0);
    q(4, 5, 0, 0x08, 0);
    q(5, 0x44, 0x80, 0x42, 0);
    CHECK("environment walk", kh1_dma_walk(2, 0x104, A(0), where) == 0);
    CHECK("environment: no draw", kh1_gs_draws(d, 8) == 0);
    CHECK("environment: TEST_1", s->ctx[0].test.lo == 0x30003 && s->ctx[0].clamp.lo == 5);
    clear();
    q(10, 0x70000005, 0, 0, 0);
    q(11, 2 | 1 << 15, 1 << 14 | 0x56 << 15 | 2 << 28, 0x51, 0);
    q(12, 0x80, 0x40, 0x20, 0x80);
    q(13, 0x100, 0x200, 0x10, 0);
    q(14, 0x80, 0x40, 0x20, 0x80);
    q(15, 0x300, 0x400, 0x10, 0);
    CHECK("sprite walk", kh1_dma_walk(2, 0x104, A(10), where) == 0);
    n = kh1_gs_draws(d, 8);
    CHECK("sprite: one state, 2 kicks, 1 prim", n == 1 && d[0].kicks == 2 && d[0].draws == 1);
    CHECK("sprite: the HUD's state", d[0].prim == 0x56 && d[0].ctx.test.lo == 0x30003 && d[0].ctx.clamp.lo == 5 &&
          d[0].ctx.frame.lo == 0x00080000 && d[0].ctx.alpha.lo == 0x44 && d[0].ctx.alpha.hi == 0x80);
    CHECK("sprite: PACKED RGBAQ, Q 1.0 from the tag", s->rgbaq.lo == 0x80204080 && s->rgbaq.hi == 0x3F800000);

    /* without TME the texture registers are not part of the state */
    kh1_gs_clear_draws();
    kh1_gs_write(0x00, 6, 0);
    vert(0, 0); vert(16, 16);
    kh1_gs_write(0x06, 0x1234, 0);
    vert(0, 0); vert(16, 16);
    n = kh1_gs_draws(d, 8);
    CHECK("no TME: one state", n == 1 && d[0].draws == 2 && d[0].ctx.tex0.lo == 0 && d[0].ctx.alpha.lo == 0);
    /* PRMODECONT 0: the attributes come from PRMODE (ABE here), the type from PRIM */
    kh1_gs_clear_draws();
    kh1_gs_write(0x1B, 0x40, 0);
    kh1_gs_write(0x1A, 0, 0);
    vert(0, 0); vert(16, 16);
    kh1_gs_write(0x1A, 1, 0);
    n = kh1_gs_draws(d, 8);
    CHECK("PRMODE", n == 1 && d[0].prim == 0x46);

    /* ZTE 0 (the text headers' TEST_1): a state of its own, the same sprite otherwise */
    kh1_gs_clear_draws();
    kh1_gs_write(0x00, 6, 0);
    vert(0, 0); vert(16, 16);
    kh1_gs_write(0x47, 0x00030003 & ~0x10000u, 0);
    vert(0, 0); vert(16, 16);
    n = kh1_gs_draws(d, 8);
    CHECK("ZTE 0: two states", n == 2 && d[0].draws == 1 && d[1].draws == 1 && !(d[1].ctx.test.lo >> 16 & 1));

    /* opdma's PRIM 0 with no vertex: nothing drawn, the queue empty */
    kh1_gs_clear_draws();
    kh1_gs_write(0x00, 0, 0);
    CHECK("PRIM 0: no draw", kh1_gs_draws(d, 8) == 0 && s->nvert == 0 && s->prim.lo == 0);

    /* TEX2 changes PSM and the CLUT fields only: TBP0 / TBW / TW / TH / TCC / TFX stay */
    kh1_gs_write(0x06, 0x12345678 & ~0x03F00000u, 0x00000015);
    kh1_gs_write(0x16, 0x13 << 20 | 0x5678, 0xABCDE000 | 0x0A);
    CHECK("TEX2: PSM and CLUT", s->ctx[0].tex0.lo == ((0x12345678 & ~0x03F00000u) | 0x13 << 20) &&
          s->ctx[0].tex0.hi == (0xABCDE000 | 0x15));

    /* PRIM's CTXT bit chooses context 2; TRISTRIP of 5 vertices draws 3; XYZ3 kicks without drawing */
    kh1_gs_clear_draws();
    kh1_gs_write(0x48, 0x5000D, 0);
    kh1_gs_write(0x00, 4 | 1 << 9, 0);
    vert(0, 0); vert(1, 0); vert(0, 1); vert(1, 1); vert(2, 1);
    kh1_gs_write(0x0D, 0, 0);
    n = kh1_gs_draws(d, 8);
    CHECK("CTXT 2 strip", n == 1 && d[0].ctx.test.lo == 0x5000D && d[0].kicks == 6 && d[0].draws == 3);
    /* TRIANGLE: 7 vertices are 2 triangles and one queued */
    kh1_gs_clear_draws();
    kh1_gs_write(0x00, 3, 0);
    vert(0, 0); vert(1, 0); vert(0, 1); vert(1, 1); vert(2, 1); vert(2, 2); vert(3, 3);
    n = kh1_gs_draws(d, 8);
    CHECK("triangles", n == 1 && d[0].draws == 2 && s->nvert == 1);

    /* REGLIST (PRIM, XYZ2 x 2 for a LINE) and PACKED ST's Q reaching the next RGBAQ */
    kh1_gs_reset();
    clear();
    q(0, 0x70000003, 0, 0, 0);
    q(1, 1 | 1 << 15, 1 << 26 | 3 << 28, 0x550, 0);
    q(2, 1, 0, 0x00100010, 0);
    q(3, 0x00200020, 0, 0, 0);
    CHECK("reglist walk", kh1_dma_walk(2, 0x104, A(0), where) == 0);
    n = kh1_gs_draws(d, 8);
    CHECK("reglist line", n == 1 && d[0].prim == 1 && d[0].kicks == 2 && d[0].draws == 1);
    v[0] = 0x3F000000; v[1] = 0x3E800000; v[2] = 0x40000000; v[3] = 0;
    kh1_gs_packed(0x2, v);
    v[0] = 1; v[1] = 2; v[2] = 3; v[3] = 4;
    kh1_gs_packed(0x1, v);
    CHECK("ST then RGBAQ", s->st.lo == 0x3F000000 && s->rgbaq.lo == 0x04030201 && s->rgbaq.hi == 0x40000000);
    /* XYZF2 PACKED with ADC: XYZF3, no drawing (SPRITE needs 2: the second draws) */
    kh1_gs_write(0x00, 6, 0);
    v[0] = 0x10; v[1] = 0x20; v[2] = 0x123450; v[3] = 0x8070;
    kh1_gs_packed(0x4, v);
    v[3] = 0x70;
    kh1_gs_packed(0x4, v);
    n = kh1_gs_draws(d, 8);
    CHECK("ADC", n == 2 && d[1].kicks == 2 && d[1].draws == 1);
    /* the field text (renderer-spec 4.10, session 81): a REGLIST header writes PRIM
     * SPRITE|TME|ABE|FST as a register and RGBAQ; the glyph's REGLIST tag (NREG 6 TEX0_1, RGBAQ, UV,
     * XYZ2, UV, XYZ2, regs 0x535316) has no PRE and draws with that PRIM; a PRE bit and PRIM field
     * in a REGLIST tag are ignored (PRE is PACKED's only) */
    kh1_gs_reset();
    clear();
    q(0, 0x70000006, 0, 0, 0);
    q(1, 1 | 1 << 15, 1 << 26 | 2 << 28, 0x10, 0);
    q(2, 0x156, 0, 0x80808080, 0x3F800000);
    q(3, 1 | 1 << 15, 1 << 14 | 3 << 15 | 1 << 26 | 6u << 28, 0x535316, 0);
    q(4, 0x3600 | 8 << 14 | 0x14 << 20 | 9 << 26 | 1u << 30, 2 | 0x3FDC << 5 | 1 << 29, 0x80808080, 0x3F800000);
    q(5, 0x00100010, 0, 0x01000100, 0x00FFFFFE);
    q(6, 0x00200020, 0, 0x02000200, 0x00FFFFFE);
    CHECK("field text walk", kh1_dma_walk(2, 0x104, A(0), where) == 0);
    n = kh1_gs_draws(d, 8);
    CHECK("field text: REGLIST PRIM", n == 1 && d[0].prim == 0x156 && d[0].kicks == 2 && d[0].draws == 1 &&
          d[0].ctx.tex0.lo == (0x3600 | 8 << 14 | 0x14 << 20 | 9 << 26 | 1u << 30) && s->prim.lo == 0x156);
    /* the list frame (func_00208458): TRISTRIP|IIP|ABE NLOOP 18 of (A+D RGBAQ, XYZF2), ADC on v6 / v7
     * and v12 / v13: three 6-vertex strips in one tag, 4 triangles each, none across a restart */
    kh1_gs_reset();
    clear();
    q(0, 0x70000000 | 37, 0, 0, 0);
    q(1, 18 | 1 << 15, 1 << 14 | 0x4C << 15 | 2u << 28, 0x4E, 0);
    for (n = 0; n < 18; n++) {
        q(2 + 2 * n, 0x80808080, 0x3F800000, 0x01, 0);
        q(3 + 2 * n, n * 16, n & 1 ? 0x100 : 0, 0x1000000, n == 6 || n == 7 || n == 12 || n == 13 ? 0x8000 : 0);
    }
    CHECK("list frame walk", kh1_dma_walk(2, 0x104, A(0), where) == 0);
    n = kh1_gs_draws(d, 8);
    CHECK("list frame: ADC restarts", n == 1 && d[0].prim == 0x4C && d[0].kicks == 18 && d[0].draws == 12);
    /* a restart also holds in a TRIFAN (the HUD arcs' kind): ADC vertices draw nothing */
    kh1_gs_clear_draws();
    kh1_gs_write(0x00, 5, 0);
    vert(0, 0); vert(1, 0); vert(1, 1);
    kh1_gs_write(0x0D, 0, 0);
    vert(0, 1);
    n = kh1_gs_draws(d, 8);
    CHECK("fan: XYZ3 kept, no draw", n == 1 && d[0].kicks == 5 && d[0].draws == 2);

    /* session 91: the extent is in 1/16 pixels from the drawing context's XYOFFSET */
    kh1_gs_clear_draws();
    kh1_gs_write(0x18, 0x7000, 0x7400);
    kh1_gs_write(0x00, 6, 0);
    vert(0x7000 + (16 << 4), 0x7400 + (260 << 4));
    vert(0x7000 + (116 << 4), 0x7400 + (368 << 4));
    vert(0x7000 - 16, 0x7400 + 8);
    vert(0x7000, 0x7400);
    n = kh1_gs_draws(d, 8);
    CHECK("extent", n == 1 && d[0].draws == 2 && d[0].x0 == -16 && d[0].y0 == 0 && d[0].x1 == 116 << 4 &&
          d[0].y1 == 368 << 4);

    /* session 92: the HUD's anchors (kh1_dma_hud_anchors).  An environment send (A+D XYOFFSET_1) then
     * a sprite (16, 260)-(116, 280) from the staging buffer: a left part moves by -margin, a right one
     * by +margin, an environment not in the table and the switch off leave it */
    {
        static KH1HudAnchor tab[2];
        static const s32 envq[3] = { 0, 20, 10 }, side[3] = { -1, 1, 0 };
        int k;
        tab[0].env = mem[0]; tab[0].side = -1; tab[0].name = "left";
        tab[1].env = mem[20]; tab[1].side = 1; tab[1].name = "right";
        kh1_gs_reset();
        clear();
        for (k = 0; k < 3; k++) {
            q(envq[k], 0x70000002, 0, 0, 0);
            q(envq[k] + 1, 1 | 1 << 15, 1 << 28, 0xE, 0);
            q(envq[k] + 2, 0x7000, 0x7400, 0x18, 0);
        }
        q(40, 0x70000003, 0, 0, 0);
        q(41, 2 | 1 << 15, 1 << 14 | 6 << 15 | 1 << 28, 0x5, 0);
        q(42, 0x7000 + (16 << 4), 0x7400 + (260 << 4), 0, 0);
        q(43, 0x7000 + (116 << 4), 0x7400 + (280 << 4), 0, 0);
        kh1_dma_hud_anchors(tab, 2, A(40), 24 * 16, 1325); /* 82.8 pixels: 960 x 544 */
        for (k = 0; k < 4; k++) {
            s32 sh = k < 3 ? side[k] * 1325 : 0;
            if (k == 3) kh1_dma_hud_anchors(tab, 0, 0, 0, 0);
            CHECK("anchor: environment walk", kh1_dma_walk(2, 0x104, A(envq[k < 3 ? k : 0]), where) == 0);
            CHECK("anchor: staging walk", kh1_dma_walk(2, 0x104, A(40), where) == 0);
            n = kh1_gs_draws(d, 8);
            CHECK(k == 0 ? "anchor: left" : k == 1 ? "anchor: right" : k == 2 ? "anchor: not listed" : "anchor: off",
                  n == 1 && d[0].draws == 1 && d[0].x0 == (16 << 4) + sh && d[0].x1 == (116 << 4) + sh &&
                  d[0].y0 == 260 << 4 && d[0].y1 == 280 << 4);
        }
        /* 2026-11-11: a send of only TEXFLUSH between a part's environment and its staging send (the gauges' TIM2
         * loads, timload.c) keeps the part's shift, and so does the gauges' face picture (an END packet writing TEX0_1
         * 0x20078005A1313A00, then a sprite) right after a staging send; that face after another send does not */
        q(25, 0x70000002, 0, 0, 0);
        q(26, 0x8001, 0x10000000, 0xE, 0);
        q(27, 0, 0, 0x3F, 0);
        q(30, 0x70000005, 0, 0, 0);
        q(31, 4 | 1 << 15, 1 << 28, 0xE, 0);
        q(32, 0xA1313A00, 0x20078005, 6, 0);
        q(33, 6, 0, 0, 0);
        q(34, 0x7000 + (200 << 4), 0x7400 + (260 << 4), 5, 0);
        q(35, 0x7000 + (240 << 4), 0x7400 + (280 << 4), 5, 0);
        for (k = 0; k < 2; k++) {
            kh1_gs_reset();
            kh1_dma_hud_anchors(tab, 2, A(40), 24 * 16, 1325);
            CHECK("anchor: environment walk", kh1_dma_walk(2, 0x104, A(20), where) == 0);
            CHECK("anchor: texflush walk", kh1_dma_walk(2, 0x104, A(25), where) == 0);
            if (k == 0) {
                CHECK("anchor: staging walk", kh1_dma_walk(2, 0x104, A(40), where) == 0);
                n = kh1_gs_draws(d, 8);
                CHECK("anchor: a texture flush keeps the shift",
                      n == 1 && d[0].x0 == (16 << 4) + 1325 && d[0].x1 == (116 << 4) + 1325);
            }
            CHECK("anchor: face walk", kh1_dma_walk(2, 0x104, A(30), where) == 0);
            n = kh1_gs_draws(d, 8);
            if (k == 0)
                CHECK("anchor: the face after a staging send keeps it",
                      n >= 1 && d[n - 1].x0 == (200 << 4) + 1325 && d[n - 1].x1 == (240 << 4) + 1325);
            else
                CHECK("anchor: a face after no staging send", n >= 1 && d[n - 1].x0 == 200 << 4 && d[n - 1].x1 == 240 << 4);
        }
        kh1_dma_hud_anchors(tab, 0, 0, 0, 0);
        /* X's 16 bits only: a shift left of XYOFFSET is a negative extent, Y stays */
        kh1_gs_reset();
        kh1_gs_write(0x18, 0x7000, 0x7400);
        kh1_gs_xshift(-0x20);
        kh1_gs_write(0x00, 6, 0);
        vert(0x7010, 0x7430); vert(0x7040, 0x7450);
        n = kh1_gs_draws(d, 8);
        CHECK("anchor: X only", n == 1 && d[0].x0 == -0x10 && d[0].x1 == 0x20 && d[0].y0 == 0x30 && d[0].y1 == 0x50);
        kh1_gs_reset();
    }

    /* session 93: the static full-screen packets' stretch (kh1_dma_fullscreen) and the scissor rule
     * (kh1_gs_view).  A send of A+D XYOFFSET_1, SCISSOR_1 0..511 x 0..383, PRIM SPRITE|TME|FST and two
     * UV + XYZ2 vertices across the canvas (u 0.5 .. 512.5); 960 x 544's view -1325 .. 9517 */
    {
        static KH1FullScreen tab[2];
        static const u32 what[4] = { KH1_FS_X | KH1_FS_U, KH1_FS_XS, 0, 0 };
        int k;
        kh1_gs_reset();
        clear();
        tab[0].send = mem[0]; tab[0].what = KH1_FS_X | KH1_FS_U; tab[0].name = "copy";
        tab[1].send = mem[20]; tab[1].what = KH1_FS_XS; tab[1].name = "capture";
        for (k = 0; k < 3; k++) {
            int b = k * 20;
            q(b, 0x70000008, 0, 0, 0);
            q(b + 1, 7 | 1 << 15, 1 << 28, 0xE, 0);
            q(b + 2, 0x7000, 0x7400, 0x18, 0);
            q(b + 3, 0x01FF0000, 0x017F0000, 0x40, 0);
            q(b + 4, 0x116, 0, 0x00, 0);
            q(b + 5, 8, 0, 0x03, 0);
            q(b + 6, 0x7000 | 0x7400 << 16, 0, 0x05, 0);
            q(b + 7, 0x2008 | 384 << 4 << 16, 0, 0x03, 0);
            q(b + 8, (k == 1 ? 0x8000 : 0x9000) | 0x8C00 << 16, 0, 0x05, 0);
        }
        kh1_dma_fullscreen(tab, 2, -1325, 10842);
        kh1_gs_view(-1325, 10842);
        for (k = 0; k < 4; k++) {
            s32 x1 = k == 0 ? 9517 : k == 1 ? 5421 : 8192;
            if (k == 3) { kh1_dma_fullscreen(tab, 0, 0, 0); kh1_gs_view(0, 8192); }
            CHECK("stretch: walk", kh1_dma_walk(2, 0x104, A(k < 3 ? k * 20 : 0), where) == 0);
            n = kh1_gs_draws(d, 8);
            CHECK(k == 0 ? "stretch: X and u" : k == 1 ? "stretch: X from the buffer's edge" : k == 2 ?
                  "stretch: not listed" : "stretch: off",
                  n == 1 && d[0].draws == 1 && d[0].x0 == (what[k] & KH1_FS_X ? -1325 : 0) && d[0].x1 == x1 &&
                  d[0].y0 == 0 && d[0].y1 == 384 << 4);
            CHECK(k == 0 ? "stretch: u stretched" : "stretch: u left",
                  (s->uv.lo & 0x3FFF) == (u32)(k == 0 ? kh1_canvas_stretch_u(0x2008, 10842) : 0x2008));
            CHECK(k < 3 ? "scissor rule: the full canvas is the view" : "scissor rule: off at 4:3",
                  k < 3 ? d[0].vx0 == -1325 && d[0].vx1 == 9517 : d[0].vx0 == 0 && d[0].vx1 == 0);
        }
        /* a column of the PS2's texture-cache trick is the view's column; a window is its own */
        kh1_gs_reset();
        kh1_gs_view(-1325, 10842);
        kh1_gs_write(0x18, 0x7000, 0x7400);
        kh1_gs_write(0x40, 0x003F0020, 0x017F0000);
        kh1_gs_write(0x00, 6, 0);
        vert(0x7000, 0x7400); vert(0x9000, 0x8C00);
        kh1_gs_write(0x40, 0x00FF0010, 0x017F0000);
        vert(0x7000, 0x7400); vert(0x9000, 0x8C00);
        n = kh1_gs_draws(d, 8);
        CHECK("scissor rule: a column, a window", n == 2 && d[0].vx0 == -1325 + 678 && d[0].vx1 == -1325 + 1355 &&
              d[1].vx0 == 0 && d[1].vx1 == 0);
        kh1_gs_reset();
    }

    /* session 94: the lens grid's CLAMP_1 (KH1_FS_CLAMP): REGION_CLAMP MAXU 510 grows by the view's
     * added width in a listed send, stays in any other */
    {
        static KH1FullScreen tab[1];
        u32 lo = 2 | 2 << 2 | 510u << 14;
        int k;
        kh1_gs_reset();
        clear();
        tab[0].send = mem[0]; tab[0].what = KH1_FS_CLAMP; tab[0].name = "lens grid";
        for (k = 0; k < 2; k++) {
            q(k * 4, 0x70000002, 0, 0, 0);
            q(k * 4 + 1, 1 | 1 << 15, 1 << 28, 0xE, 0);
            q(k * 4 + 2, lo, 0, 0x08, 0);
        }
        kh1_dma_fullscreen(tab, 1, -1325, 10842);
        CHECK("clamp: walk", kh1_dma_walk(2, 0x104, A(0), where) == 0);
        CHECK("clamp: REGION grown", s->ctx[0].clamp.lo == ((lo & ~(0x3FFu << 14)) | 676u << 14));
        CHECK("clamp: walk 2", kh1_dma_walk(2, 0x104, A(4), where) == 0);
        CHECK("clamp: not listed", s->ctx[0].clamp.lo == lo);
        kh1_dma_fullscreen(tab, 0, 0, 0);
        kh1_gs_reset();
    }

    { /* 2026-11-25 (hudquad): the HUD's quad loops in one pass leave what the qwords one by one leave: the registers,
       * the draw records and the hooked triangles (both quads' four loops, the second TEX0 of each quad the first's) */
        KH1GsState st[2];
        int i;
        KH1GsDraw dr[2][8];
        int nd[2];
        clear();
        hq_quads(2);
        kh1_gs_prim_hook = hq_hook;
        hq_side = 0;
        hq_n[0] = hq_n[1] = 0;
        memset(hq_got, 0, sizeof hq_got);
        hq_env();
        hq_regs(4);
        st[0] = *s;
        nd[0] = kh1_gs_draws(dr[0], 8);
        hq_side = 1;
        hq_env();
        CHECK("hudquad: all four loops taken", kh1_gs_packed_quad(mem[0], 4) == 4 && kh1_gs_hq_slow == 0);
        st[1] = *s;
        nd[1] = kh1_gs_draws(dr[1], 8);
        CHECK("hudquad: four triangles each way", hq_n[0] == 4 && hq_n[1] == 4);
        CHECK("hudquad: the same triangles", !memcmp(hq_got[0], hq_got[1], sizeof hq_got[0]));
        CHECK("hudquad: the same registers", !memcmp(&st[0], &st[1], sizeof st[0]));
        CHECK("hudquad: the same draw records", nd[0] == nd[1] && nd[0] >= 1 && !memcmp(dr[0], dr[1], nd[0] * sizeof dr[0][0]));
        CHECK("hudquad: each quad's second loop seen as its repeat", kh1_gs_hq_same == 2);
        /* the check mode's steps on the same loops (dmawalk.c hq_loops' order): nothing differs */
        hq_env();
        for (n = 0; n < 4; n++) {
            kh1_gs_quad_check(1, 0);
            CHECK("hudquad check: a loop", kh1_gs_packed_quad(mem[n * 12], 1) == 1);
            kh1_gs_quad_check(2, 0);
            for (i = 0; i < 12; i++) {
                static const u32 desc[12] = { 0xE, 0xE, 0xE, 3, 1, 4, 3, 1, 4, 3, 1, 4 };
                kh1_gs_packed(desc[i], mem[n * 12 + i]);
            }
            kh1_gs_quad_check(3, 0);
        }
        CHECK("hudquad check: four loops, none bad", kh1_gs_hq_chk_n == 4 && kh1_gs_hq_chk_bad == 0);
        /* a loop whose vertex has ADC (XYZF3) is left to the qwords */
        mem[5][3] |= 0x8000;
        hq_env();
        CHECK("hudquad: ADC refused", kh1_gs_packed_quad(mem[0], 4) == 0);
        /* the PRIM in force no triangle: the vertices one by one, the same as the qwords */
        mem[5][3] &= ~0x8000u;
        hq_side = 0;
        hq_n[0] = hq_n[1] = 0;
        memset(hq_got, 0, sizeof hq_got);
        hq_env();
        kh1_gs_write(0x00, 0x15C, 0); /* (TRISTRIP) */
        hq_regs(2);
        st[0] = *s;
        hq_side = 1;
        hq_env();
        kh1_gs_write(0x00, 0x15C, 0);
        CHECK("hudquad: strip loops taken slowly", kh1_gs_packed_quad(mem[0], 2) == 2 && kh1_gs_hq_slow == 2);
        st[1] = *s;
        CHECK("hudquad: strip the same", hq_n[0] == hq_n[1] && !memcmp(hq_got[0], hq_got[1], sizeof hq_got[0]) &&
                                         !memcmp(&st[0], &st[1], sizeof st[0]));
        kh1_gs_prim_hook = 0;
        kh1_gs_reset();
    }

    /* dropped registers are counted, not kept; a non-register is unknown */
    kh1_gs_write(0x45, 0, 0);
    kh1_gs_write(0x46, 1, 0);
    kh1_gs_write(0x7F, 0, 0);
    CHECK("dropped / unknown", s->dropped == 2 && s->unknown == 1);

    if (fails) { printf("gsregs_test: %d failed\n", fails); return 1; }
    printf("gsregs_test: PASS\n");
    return 0;
}
