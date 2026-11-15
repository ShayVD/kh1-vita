/* 2026-11-12 (vitagl.c texswz): host/port/texfmt.c kh1_texfmt_swizzle against a transcription of vitaGL's
 * utils/texture_swizzler.cpp SwizzleTexData1x1 (the per-texel loop vitaGL runs for SCE_GXM_TEXTURE_SWIZZLED data,
 * tileSize = min(w, h)), for every power-of-two shape from 8 to 1024 a side and 1, 2 and 4 bytes a texel; and that the
 * result is a permutation (every source texel written once). */
#include "common.h"
#include "platform/texfmt.h"

int printf(const char *, ...);
void *malloc(__SIZE_TYPE__);
void free(void *);
void *memset(void *, int, __SIZE_TYPE__);
int memcmp(const void *, const void *, __SIZE_TYPE__);
void *memcpy(void *, const void *, __SIZE_TYPE__);

static u32 checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; if (fails < 20) { printf("texswz_test: "); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static u32 part1by1(u32 x) {
    x &= 0x0000ffff;
    x = (x ^ (x << 8)) & 0x00ff00ff;
    x = (x ^ (x << 4)) & 0x0f0f0f0f;
    x = (x ^ (x << 2)) & 0x33333333;
    x = (x ^ (x << 1)) & 0x55555555;
    return x;
}
/* vitaGL's SwizzleTexData1x1 (x 0, y 0, stride = width), copied as written */
static void ref(u8 *dst, const u8 *src, u32 width, u32 height, u32 tile, u32 px) {
    const u32 xm = 0xAAAAAAAAu | ~((tile * tile) - 1), ym = 0x55555555u | ~((tile * tile) - 1);
    u32 xt0 = part1by1(0) << 1, xt = xt0, yt = part1by1(0), yp, xp, k;
    for (yp = 0; yp < height; yp++) {
        const u8 *row = src + yp * width * px;
        for (xp = 0; xp < width; xp++) {
            for (k = 0; k < px; k++) dst[(xt + yt) * px + k] = row[xp * px + k];
            xt = (xt - xm) & xm;
        }
        xt = xt0;
        yt = (yt - ym) & ym;
    }
}

/* a texel of a texture in kh1_texfmt_convert's form (linear rows of stride bytes, or swizzled for 1-4 bytes) */
static u32 texel(const u8 *t, u32 bpp, int swz, u32 stride, u32 w, u32 h, u32 x, u32 y) {
    u32 o, v = 0, k;
    if (!bpp) return t[y * stride + x / 2] >> (x & 1) * 4 & 15; /* P4 */
    o = swz ? kh1_texfmt_swizzle_at(x, y, w, h) * bpp : y * stride + x * bpp;
    for (k = 0; k < bpp; k++) v |= (u32)t[o + k] << 8 * k;
    return v;
}
/* kh1_texfmt_tile: every texel of the result is the source's at (x & mu, y & mv), for P4 / P8 / CT16 / CT32, linear
 * and swizzled sources, tiles from 8 texels to the side - 1 */
static u32 tiles;
static void tile_check(void) {
    static const u32 psms[4] = { 0x14, 0x13, 0x02, 0x00 }, bpps[4] = { 0, 1, 2, 4 };
    u32 p, lw, lh, mu, mv;
    int swz;
    for (p = 0; p < 4; p++)
        for (swz = 0; swz <= (bpps[p] != 0); swz++)
            for (lw = 3; lw <= 9; lw++)
                for (lh = 3; lh <= 8; lh++)
                    for (mu = 7; mu < (1u << lw); mu = mu * 2 + 1)
                        for (mv = 7; mv <= (1u << lh) - 1; mv = mv * 2 + 1) {
                            u32 w = 1u << lw, h = 1u << lh, stride = kh1_texfmt_stride(psms[p], w), n = stride * h, x, y, i, bad = 0;
                            u8 *lin = (u8 *)malloc(n), *src = (u8 *)malloc(n), *dst = (u8 *)malloc(n);
                            for (i = 0; i < n; i++) lin[i] = (u8)((i + p * 7 + lw * 131) * 2654435761u >> 11);
                            if (swz) kh1_texfmt_swizzle(lin, src, w, h, bpps[p]);
                            else memcpy(src, lin, n);
                            CHECK(kh1_texfmt_tile(psms[p], src, swz, w, h, mu, mv, dst) == n, "tile size");
                            for (y = 0; y < h; y++)
                                for (x = 0; x < w; x++)
                                    bad += texel(dst, bpps[p], 0, stride, w, h, x, y) !=
                                           texel(src, bpps[p], swz, stride, w, h, x & mu, y & mv);
                            CHECK(!bad, "tile psm %02x swz %d %ux%u mask %u/%u: %u texels off", psms[p], swz, w, h, mu, mv, bad);
                            tiles++;
                            free(lin);
                            free(src);
                            free(dst);
                        }
}

int main(void) {
    u32 lw, lh, bpp, shapes = 0;
    for (bpp = 1; bpp <= 4; bpp *= 2)
        for (lw = 3; lw <= 10; lw++)
            for (lh = 3; lh <= 10; lh++) {
                u32 w = 1u << lw, h = 1u << lh, n = w * h * bpp, i, t = w < h ? w : h;
                u8 *src, *a, *b, *seen;
                if (bpp == 4 && w * h > 65536) continue;
                src = (u8 *)malloc(n);
                a = (u8 *)malloc(n);
                b = (u8 *)malloc(n);
                seen = (u8 *)malloc(w * h);
                for (i = 0; i < n; i++) src[i] = (u8)(i * 2654435761u >> 13);
                memset(a, 0xEE, n);
                memset(b, 0xEE, n);
                CHECK(kh1_texfmt_swizzle(src, a, w, h, bpp) == 1, "%ux%u bpp %u refused", w, h, bpp);
                ref(b, src, w, h, t, bpp);
                CHECK(!memcmp(a, b, n), "%ux%u bpp %u differs from vitaGL's swizzle", w, h, bpp);
                { /* kh1_texfmt_swizzle_at names where each texel went */
                    u32 x, y, bad = 0;
                    for (y = 0; y < h; y++)
                        for (x = 0; x < w; x++)
                            bad += memcmp(a + kh1_texfmt_swizzle_at(x, y, w, h) * bpp, src + (y * w + x) * bpp, bpp) != 0;
                    CHECK(!bad, "%ux%u bpp %u: swizzle_at off for %u texels", w, h, bpp, bad);
                }
                if (bpp == 4) { /* a permutation: tag each texel with its index */
                    u32 *s4 = (u32 *)src, *a4 = (u32 *)a, bad = 0;
                    for (i = 0; i < w * h; i++) s4[i] = i;
                    kh1_texfmt_swizzle(src, a, w, h, 4);
                    memset(seen, 0, w * h);
                    for (i = 0; i < w * h; i++) bad += a4[i] >= w * h || seen[a4[i]]++;
                    CHECK(!bad, "%ux%u not a permutation (%u)", w, h, bad);
                }
                shapes++;
                free(src);
                free(a);
                free(b);
                free(seen);
            }
    CHECK(kh1_texfmt_swizzle(0, 0, 24, 16, 4) == 0, "a width not a power of two taken");
    CHECK(kh1_texfmt_swizzle(0, 0, 16, 16, 3) == 0, "3 bytes a texel taken");
    tile_check();
    printf("texswz_test: %u shapes, %u tile textures, %u checks, %u failed\n", shapes, tiles, checks, fails);
    printf(fails ? "texswz_test: FAIL\n" : "texswz_test: PASS\n");
    return fails != 0;
}
