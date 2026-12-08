/* natra-9 (host/port/atfree.c, include/platform/atfree.h): the alpha test that cannot fail, with made-up textures and
 * palettes (no game data): tests/port_selftest.sh builds it with gcc -m32.
 *
 *   ranges   every ATST, AREFs 0-255, every TFX / TCC / no texture, and texel and vertex ranges: whenever
 *            kh1_atfree_test answers 1, the texel and vertex alphas in the ranges (each end and every 13th / 11th
 *            between, and one past each fragment alpha) pass atest.c's kh1_atest after the GS's texture function;
 *            and the answer is 1 for the plain cases (opaque texels and vertices under GREATER 0 / GEQUAL 0x80).
 *   textures an 8-bit and a 4-bit texture's used indices against a palette (an unused transparent entry left out, a
 *            used one in), CT32's alpha bytes, CT24 / CT16 under TEXA (AEM's 0), a narrow texture's padding (index 0
 *            in), and the memo against the fresh summary after the entry changes. */
#include "common.h"
#include "platform/atfree.h"
#include "platform/atest.h"
#include "platform/texfmt.h"
#include "platform/texfunc.h"

int printf(const char *, ...);
void *memset(void *, int, __SIZE_TYPE__);

static int fails, checks;
#define CHECK(name, cond) do { checks++; if (!(cond)) { printf("atfree_test: %s\n", name); fails++; } } while (0)

static u32 gs_tf(u32 tex, u32 tcc, u32 tfx, u32 t, u32 v) {
    u32 a;
    if (!tex || !tcc) return v;
    if (tfx == KH1_TFX_MODULATE) a = t * v >> 7;
    else if (tfx == KH1_TFX_HIGHLIGHT) a = t + v;
    else a = t;
    return a > 255 ? 255 : a;
}

static void ranges(void) {
    static const u32 lo[] = { 0, 1, 2, 64, 127, 128, 129, 200, 255 };
    u32 atst, aref, tex, tcc, tfx, a, b, c, e, wrong = 0, yes = 0;
    KH1ShaderKey k;
    for (atst = 0; atst < 8; atst++)
        for (aref = 0; aref < 256; aref += aref < 20 ? 1 : 29)
            for (tex = 0; tex < 2; tex++)
                for (tcc = 0; tcc < 2; tcc++)
                    for (tfx = 0; tfx < 4; tfx++) {
                        memset(&k, 0, sizeof k);
                        k.tex = tex ? KH1_TEXFMT_P8 : 0;
                        k.tcc = (u8)tcc;
                        k.tfx = (u8)tfx;
                        for (a = 0; a < 9; a++)
                            for (b = a; b < 9; b += 2)
                                for (c = 0; c < 9; c++)
                                    for (e = c; e < 9; e += 3) {
                                        u32 amin, amax, t, v;
                                        kh1_atfree_frag(&k, lo[a], lo[b], lo[c], lo[e], &amin, &amax);
                                        if (!kh1_atfree_test(atst, aref, amin, amax)) continue;
                                        yes++;
                                        for (t = lo[a]; t <= lo[b]; t = t < lo[b] && t + 13 > lo[b] ? lo[b] : t + 13)
                                            for (v = lo[c]; v <= lo[e]; v = v < lo[e] && v + 11 > lo[e] ? lo[e] : v + 11) {
                                                u32 f = gs_tf(tex, tcc, tfx, t, v);
                                                if (!kh1_atest(atst, f, aref) || (f && !kh1_atest(atst, f - 1, aref)) ||
                                                    (f < 255 && !kh1_atest(atst, f + 1, aref)))
                                                    wrong++;
                                            }
                                    }
                    }
    CHECK("a range said to pass fails somewhere", wrong == 0);
    CHECK("some ranges pass", yes > 100);
    memset(&k, 0, sizeof k);
    k.tex = KH1_TEXFMT_P8;
    k.tcc = 1;
    {
        u32 amin, amax;
        kh1_atfree_frag(&k, 0x80, 0x80, 0x80, 0x80, &amin, &amax);
        CHECK("opaque modulate is 0x80", amin == 0x80 && amax == 0x80);
        CHECK("opaque passes GREATER 0", kh1_atfree_test(KH1_ATST_GREATER, 0, amin, amax));
        CHECK("opaque fails GEQUAL 0x80 (the margin)", !kh1_atfree_test(KH1_ATST_GEQUAL, 0x80, amin, amax));
        CHECK("opaque passes GEQUAL 0x7F", kh1_atfree_test(KH1_ATST_GEQUAL, 0x7F, amin, amax));
        kh1_atfree_frag(&k, 0, 0x80, 0x80, 0x80, &amin, &amax);
        CHECK("a cutout fails GREATER 0", !kh1_atfree_test(KH1_ATST_GREATER, 0, amin, amax));
        kh1_atfree_frag(&k, 2, 0x80, 0x80, 0x80, &amin, &amax);
        CHECK("alpha 2 passes GREATER 0", kh1_atfree_test(KH1_ATST_GREATER, 0, amin, amax));
        kh1_atfree_frag(&k, 0x80, 0x80, 1, 0x80, &amin, &amax);
        CHECK("vertex alpha 1 modulated is 1: fails with the margin", !kh1_atfree_test(KH1_ATST_GREATER, 0, amin, amax));
        CHECK("NEVER never passes", !kh1_atfree_test(KH1_ATST_NEVER, 0, 0x80, 0x80));
        CHECK("ALWAYS passes", kh1_atfree_test(KH1_ATST_ALWAYS, 0, 0, 255));
    }
}

static u32 texels[64 * 64];
static void textures(void) {
    KH1TexSlot s;
    KH1ShaderKey k;
    KH1DrawUniforms u;
    u32 pal[256], i, lo = 0, hi = 0;
    memset(&s, 0, sizeof s);
    memset(&k, 0, sizeof k);
    memset(&u, 0, sizeof u);
    for (i = 0; i < 256; i++) pal[i] = 0x80000000u | i;
    pal[0] = 0; /* (a transparent entry) */
    pal[7] = 0x40000000u;
    for (i = 0; i < 64 * 64; i++) texels[i] = 1 + i % 5; /* (indices 1-5) */
    s.tex = texels;
    s.n = 64 * 64;
    s.hash = 0x1234;
    k.tex = KH1_TEXFMT_P8;
    kh1_atfree_reset();
    CHECK("T8: an unused transparent entry left out", kh1_atfree_tex(3, &s, 0x13, 6, &k, pal, 256, &u, &lo, &hi) &&
                                                          lo == 0x80 && hi == 0x80);
    texels[100] = 7;
    CHECK("the memo keeps the summary while the hash is the same",
          kh1_atfree_tex(3, &s, 0x13, 6, &k, pal, 256, &u, &lo, &hi) && lo == 0x80);
    s.hash = 0x1235;
    CHECK("a new hash: the used entry 7 in", kh1_atfree_tex(3, &s, 0x13, 6, &k, pal, 256, &u, &lo, &hi) && lo == 0x40 &&
                                                 hi == 0x80);
    CHECK("fresh agrees", kh1_atfree_tex_fresh(&s, 0x13, 6, &k, pal, 256, &u, &lo, &hi) && lo == 0x40);
    texels[100] = 0;
    s.hash = 0x1236;
    CHECK("index 0 used: alpha 0", kh1_atfree_tex(3, &s, 0x13, 6, &k, pal, 256, &u, &lo, &hi) && lo == 0);
    texels[100] = 1;
    s.n = 4 * 4; /* (4 wide: the row's padding, index 0) */
    s.hash = 0x1237;
    CHECK("a narrow texture's padding: index 0 in", kh1_atfree_tex(3, &s, 0x13, 2, &k, pal, 256, &u, &lo, &hi) && lo == 0);
    s.n = 64 * 64;
    k.tex = KH1_TEXFMT_P4;
    s.hash = 0x1238;
    CHECK("T4: indices past 16 refused with 16 entries", kh1_atfree_tex(4, &s, 0x14, 6, &k, pal, 16, &u, &lo, &hi) &&
                                                             lo == 0x80);
    CHECK("T4 with no palette refused", !kh1_atfree_tex(4, &s, 0x14, 6, &k, 0, 0, &u, &lo, &hi));
    for (i = 0; i < 64 * 64; i++) texels[i] = (0x60u + i % 0x20) << 24 | 0x123456;
    k.tex = KH1_TEXFMT_RGBA8;
    s.hash = 0x1239;
    CHECK("CT32: its alpha bytes", kh1_atfree_tex(5, &s, 0x00, 6, &k, 0, 0, &u, &lo, &hi) && lo == 0x60 && hi == 0x7F);
    k.texa = 1;
    CHECK("CT32 with TEXA refused (not its form)", !kh1_atfree_tex(5, &s, 0x00, 6, &k, 0, 0, &u, &lo, &hi));
    u.ta0 = 0x80;
    u.ta1 = 0x20;
    s.hash = 0x123A;
    CHECK("CT24: TA0", kh1_atfree_tex(6, &s, 0x01, 6, &k, 0, 0, &u, &lo, &hi) && lo == 0x80 && hi == 0x80);
    u.aem = 1;
    CHECK("CT24 with AEM: 0 in", kh1_atfree_tex(6, &s, 0x01, 6, &k, 0, 0, &u, &lo, &hi) && lo == 0);
    u.aem = 0;
    for (i = 0; i < 64 * 64; i++) texels[i] = 0x1234;
    k.tex = KH1_TEXFMT_A1B5G5R5;
    s.hash = 0x123B;
    CHECK("CT16 all STP 0: TA0", kh1_atfree_tex(7, &s, 0x02, 6, &k, 0, 0, &u, &lo, &hi) && lo == 0x80 && hi == 0x80);
    texels[9] = 0x9234;
    s.hash = 0x123C;
    CHECK("CT16 with an STP 1: TA1 too", kh1_atfree_tex(7, &s, 0x02, 6, &k, 0, 0, &u, &lo, &hi) && lo == 0x20 &&
                                             hi == 0x80);
    k.texa = 0;
    CHECK("CT16 without TEXA in the key refused", !kh1_atfree_tex(7, &s, 0x02, 6, &k, 0, 0, &u, &lo, &hi));
}

int main(void) {
    ranges();
    textures();
    printf("atfree_test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
