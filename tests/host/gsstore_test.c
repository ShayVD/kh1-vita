/* 2026-11-16 (docs/gs-store-readback.md): the GS store's fast form (host/vita/gsstore.h, config gsstore=1) against
 * the old loop (host/vita/vitagl.c kh1_vita_gxm_store with gsstore=0, copied here as ref_store / ref_box) on made-up
 * targets: the Vita's shapes (960 x 544 targets at 544 / 384 with the wide view's squeeze, the 1:1 and 2x scales),
 * random ones, and colours made to land on the rounding's halfway points.  Every byte must be the same.  Built with
 * -ffp-contract=off (no fused multiply-add, as the Vita build) and SSE floats on x86 (no x87 excess precision); on
 * ARM with NEON it checks the NEON rows.  2026-11-18 (#140): each store is also made through kh1_gsst_store_blocks
 * (gsstoredma=1's rows moved in blocks, here by memcpy standing in for sceDmacMemcpy) with block sizes from one row
 * to the whole target, and with a block copy that declines every other block (the CPU's copy then), and through the
 * split's timer; every byte must again be the old loop's. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common.h"
#include "../../host/vita/gsstore.h"

static u32 load_alpha(u32 a8) { return (a8 * 128 + 127) / 255; } /* host/port/blend.c kh1_blend_load_alpha */

typedef struct {
    u32 *mem, stride, w, h;
    f32 sc;
} Tgt;

/* vitagl.c's store_box and loop, as they were (0.8.0) */
static u32 ref_box(const Tgt *t, u32 ty, f32 a, f32 b) {
    const u32 *row = (const u32 *)t->mem + ty * t->stride;
    f32 acc[4] = { 0.0f, 0.0f, 0.0f, 0.0f }, wsum = 0.0f;
    u32 x = (u32)a, k, g;
    for (; (f32)x < b && x < t->w; x++) {
        f32 lo = (f32)x > a ? (f32)x : a, hi = (f32)(x + 1) < b ? (f32)(x + 1) : b, wt = hi - lo;
        if (wt <= 0.0f) continue;
        g = row[x];
        for (k = 0; k < 4; k++) acc[k] += wt * (f32)(g >> k * 8 & 0xFF);
        wsum += wt;
    }
    if (wsum <= 0.0f) return 0;
    for (g = 0, k = 0; k < 4; k++) g |= (u32)(acc[k] / wsum + 0.5f) << k * 8;
    return g;
}
static void ref_store(const Tgt *t, u32 n, u32 x, u32 y, u32 w, u32 h, f32 vw, u32 gw, u8 *dst) {
    u32 i, j;
    f32 sc = t->sc > 0.0f ? t->sc : 1.0f, ox = 0.0f, kx = 0.0f;
    if (gw && vw > (f32)gw) {
        if (x == 0 && w == gw) kx = vw / (f32)gw * sc;
        else ox = (vw - (f32)gw) * 0.5f;
    }
    for (j = 0; j < h; j++) {
        u32 ty = (u32)((y + j) * sc);
        for (i = 0; i < w; i++) {
            u32 tx = (u32)(((f32)(x + i) + ox) * sc), g = 0, v, k;
            if (kx > 0.0f) {
                if (ty < t->h) g = ref_box(t, ty, (f32)i * kx, (f32)(i + 1) * kx);
            } else if (tx < t->w && ty < t->h) {
                g = ((const u32 *)t->mem)[ty * t->stride + tx];
            }
            v = (g & 0xFFFFFF) | load_alpha(g >> 24) << 24;
            for (k = 0; k < n; k++) *dst++ = (u8)(v >> k * 8);
        }
    }
}

static KH1GsstPlan plan;
static u32 rowbuf[GSST_COLS * GSST_TEX + 64];
static u32 blkbuf[1088 * 1100 + 64];
static u32 copies, declines, ticks;
/* sceDmacMemcpy's stand-in: copies, or declines every third block (kh1_gsst_copy then) when mode is 2 */
static int blk_mode;
static int blk_copy(void *dst, const void *src, u32 bytes) {
    copies++;
    if (blk_mode == 2 && copies % 3 == 0) {
        declines++;
        return 0;
    }
    memcpy(dst, src, bytes);
    return 1;
}
static u32 fake_clk(void) { return ++ticks; }
/* the block form: cap texels of buffer (0: the whole target) */
static int blk_store(const Tgt *t, u32 n, u32 x, u32 y, u32 w, u32 h, f32 vw, u32 gw, u8 *dst, u32 cap, int split) {
    f32 sc = t->sc > 0.0f ? t->sc : 1.0f, ox = 0.0f, kx = 0.0f;
    KH1GsstSplit sp;
    if (gw && vw > (f32)gw) {
        if (x == 0 && w == gw) kx = vw / (f32)gw * sc;
        else ox = (vw - (f32)gw) * 0.5f;
    }
    if (!kh1_gsst_plan(&plan, t->w, x, w, sc, ox, kx, load_alpha)) return 0;
    if (cap < plan.hi - plan.lo) cap = plan.hi - plan.lo;
    if (!cap) cap = 1;
    if (cap > sizeof blkbuf / 4) return 0;
    memset(&sp, 0, sizeof sp);
    sp.clk = split ? fake_clk : 0;
    kh1_gsst_store_blocks(&plan, t->mem, t->stride, t->h, sc, y, h, n, dst, blkbuf, cap, blk_copy, &sp);
    if (split && h && !sp.avg_us) return -1; /* the split must time the averaging */
    if (!split && (sp.copy_us || sp.avg_us)) return -1;
    return 1;
}
/* the new form, as vitagl.c calls it; 0 when it declines (the old loop then) */
static int new_store(const Tgt *t, u32 n, u32 x, u32 y, u32 w, u32 h, f32 vw, u32 gw, u8 *dst) {
    f32 sc = t->sc > 0.0f ? t->sc : 1.0f, ox = 0.0f, kx = 0.0f;
    if (gw && vw > (f32)gw) {
        if (x == 0 && w == gw) kx = vw / (f32)gw * sc;
        else ox = (vw - (f32)gw) * 0.5f;
    }
    if (!kh1_gsst_plan(&plan, t->w, x, w, sc, ox, kx, load_alpha)) return 0;
    if (plan.hi - plan.lo > sizeof rowbuf / 4) return 0;
    kh1_gsst_store(&plan, t->mem, t->stride, t->h, sc, y, h, n, dst, rowbuf, 0);
    return 1;
}

static u32 rs = 12345;
static u32 R(void) {
    rs = rs * 1103515245u + 12345u;
    return rs >> 8 ^ rs << 13;
}

static u8 a_out[2048 * 1100 * 4], b_out[2048 * 1100 * 4];
static u32 cases, declined, fails, pixels, bcases;
static void one(const char *name, Tgt *t, u32 n, u32 x, u32 y, u32 w, u32 h, f32 vw, u32 gw) {
    u32 bytes = w * h * n;
    memset(a_out, 0xA5, bytes + 16);
    memset(b_out, 0xA5, bytes + 16);
    ref_store(t, n, x, y, w, h, vw, gw, a_out);
    cases++;
    if (!new_store(t, n, x, y, w, h, vw, gw, b_out)) {
        declined++;
        return;
    }
    pixels += w * h;
    if (memcmp(a_out, b_out, bytes + 16)) {
        u32 i;
        for (i = 0; i < bytes && a_out[i] == b_out[i]; i++)
            ;
        if (fails++ < 10)
            printf("gsstore_test: %s: %u x %u at (%u, %u) psm %u vw %g gw %u sc %g: byte %u: %02x, fast %02x\n", name, w,
                   h, x, y, n, vw, gw, t->sc, i, a_out[i], b_out[i]);
    }
    /* 2026-11-18 (#140): the block form, blocks of one row, a few rows, 64 KB (gsstoredma's 256 KB scaled to the
     * test's targets) and the whole target; the CPU's copy for every third block; the split's timer on */
    {
        static const u32 caps[5] = { 0, 1, 3000, 16384, 1088 * 1100 };
        u32 c;
        for (c = 0; c < 6; c++) {
            int r;
            blk_mode = c == 5 ? 2 : 1;
            memset(b_out, 0xA5, bytes + 16);
            r = blk_store(t, n, x, y, w, h, vw, gw, b_out, caps[c < 5 ? c : 2], c == 4 || c == 5);
            if (!r) continue;
            bcases++;
            if (r < 0 || memcmp(a_out, b_out, bytes + 16)) {
                if (fails++ < 10)
                    printf("gsstore_test: %s (blocks, cap %u%s): %u x %u at (%u, %u) differs\n", name,
                           caps[c < 5 ? c : 2], c == 5 ? ", CPU copies" : "", w, h, x, y);
            }
        }
    }
}

/* the pixels: 0 random, 1 smooth (neighbours near each other), 2 few values (halfway sums), 3 one colour */
static void fill(Tgt *t, int kind) {
    u32 i, j, c = R();
    for (j = 0; j < t->h; j++)
        for (i = 0; i < t->stride; i++) {
            u32 g;
            if (kind == 0) g = R();
            else if (kind == 1) g = (c + i * 0x01010101u + j * 0x00020103u) ^ (R() & 0x03030303u);
            else if (kind == 2) g = (R() & 1 ? 0x80808080u : 0x81818181u) ^ (R() & 0x01000100u);
            else g = c;
            t->mem[j * t->stride + i] = g;
        }
}

int main(void) {
    static u32 mem[1088 * 1100];
    Tgt t;
    int kind, r;
    /* #262: 100 random shapes in the selftest's quick set (KH1_SELFTEST_QUICK=1, the emulated Linux container) */
    int nshapes = getenv("KH1_SELFTEST_QUICK") && !strcmp(getenv("KH1_SELFTEST_QUICK"), "1") ? 100 : 400;
    t.mem = mem;
    for (kind = 0; kind < 4; kind++) {
        /* the Vita's targets: 960 x 544 (stride 960 or 1024) at 544 / 384, the view 960 x 544 over a 512 x 384
         * canvas (vw 677.647 GS pixels); the fade's 512 x 384 and the menu's 256 x 192 stores */
        f32 vws[3] = { 960.0f * 384.0f / 544.0f, 0.0f, 600.0f };
        u32 s;
        for (s = 0; s < 3; s++) {
            t.w = 960, t.h = 544, t.stride = 1024, t.sc = 544.0f / 384.0f;
            fill(&t, kind);
            one("vita 512", &t, 4, 0, 0, 512, 384, vws[s], 512);
            one("vita 512 ct24", &t, 3, 0, 0, 512, 384, vws[s], 512);
            one("vita 256 of 256", &t, 3, 0, 0, 256, 192, vws[s] * 0.5f, 256);
            one("vita 256 of 512", &t, 3, 0, 0, 256, 192, vws[s], 512);
            one("vita narrow", &t, 4, 16, 8, 200, 100, vws[s], 512);
            one("vita pixel", &t, 4, 3, 5, 1, 1, vws[s], 512);
        }
        t.w = 512, t.h = 384, t.stride = 512, t.sc = 1.0f;
        fill(&t, kind);
        one("1:1", &t, 4, 0, 0, 512, 384, 0.0f, 512);
        one("1:1 wide", &t, 4, 0, 0, 512, 384, 677.647f, 512);
        t.w = 1024, t.h = 768, t.stride = 1024, t.sc = 2.0f;
        fill(&t, kind);
        one("2x", &t, 3, 0, 0, 512, 384, 0.0f, 512);
        one("2x wide", &t, 4, 0, 0, 512, 384, 677.647f, 512);
        one("2x halfway", &t, 4, 0, 0, 512, 384, 512.0f * 1.5f, 512); /* kx 3: weights 1, 1, 1 */
        one("2x even", &t, 4, 0, 0, 256, 192, 256.0f, 256);          /* kx 2: two texels, equal weights */
    }
    /* random shapes */
    for (r = 0; r < nshapes; r++) {
        u32 n = R() & 1 ? 3 : 4, gw = 64 << (R() % 5), w, h, x, y;
        f32 vw;
        t.sc = r & 3 ? 0.5f + (f32)(R() % 2000) / 1000.0f : 1.0f;
        t.w = 64 + R() % 1024;
        t.h = 16 + R() % 700;
        t.stride = (t.w + 15) & ~15u;
        if (t.stride > 1088) t.stride = 1088, t.w = 1088;
        fill(&t, R() % 4);
        vw = R() % 3 ? (f32)gw * (1.0f + (f32)(R() % 3000) / 1000.0f) : 0.0f;
        if (R() % 2) x = 0, w = gw;
        else x = R() % gw, w = 1 + R() % (gw - x);
        y = R() % 64;
        h = 1 + R() % 400;
        one("random", &t, n, x, y, w, h, vw, gw);
    }
    if (!declines) printf("gsstore_test: the block copy never declined\n"), fails++;
    printf("gsstore_test (%s): %u stores, %u declined (the old loop), %u pixels, %u block stores (%u copies, %u by the "
           "CPU), %u differ\n",
           GSST_NEON ? "NEON" : "scalar", cases, declined, pixels, bcases, copies, declines, fails);
    return fails != 0;
}
