/* The sampler state a port draws a texture with (host/port/sampler.c, renderer-spec 4.13 "Session
 * 120", vita-port-plan 5.1bh), tested with made-up texels (no game data): tests/port_selftest.sh builds it
 * with gcc -m32 when that works.
 *
 *   decode   CLAMP / TEX1 values the game writes (CLAMP_1 5, the REGION_CLAMP windows 1 .. 255 and
 *            0 .. 510, the dump's REGION_REPEAT mask 255, TEX1 0x60 / 0x61 / 0 / 0x21) and the edge
 *            cases (a region past the texture, a split filter, mipmaps) mapped to the GPU mode and the
 *            shader's step expected.
 *   sweep    every wrap mode on each axis (regions inside, at the edges and one past the texture),
 *            point and bilinear, at every 1/16 texel from 4 texels left of the texture to 4 past it:
 *            the port's sample (the shader's clamp or taps, the GPU's mode) is the GS's.
 *   regmap   (2026-11-15, sampler.h kh1_sampler_remap) the sweep again with every region axis a mapped copy, and the
 *            copies themselves: kh1_sampler_axis_map and kh1_texfmt_remap on P8, P4 and RGBA8 texels, each texel of the
 *            copy read with the GPU's repeat or clamp at every tap from 3 texels left of the texture to 3 past it is
 *            the source's texel at the GS's rule for that tap.
 *   sprites  point-sampled REPEAT / CLAMP against host/null/gsmem.c's sprite: a 16 x 16 CT32 texture
 *            drawn 48 x 48 with UV running to 48 texels, DECAL TCC 1, each pixel the port's sample. */
#include "common.h"
#include "../../host/null/gsmem.h"
#include "platform/sampler.h"
#include "platform/texfmt.h"

int printf(const char *, ...);
void *memset(void *, int, __SIZE_TYPE__);
int sprintf(char *, const char *, ...);

static int fails, checks;
#define CHECK(name, cond) do { checks++; if (!(cond)) { printf("sampler_test: %s\n", name); fails++; } } while (0)

/* CLAMP's two words from WMS / WMT and the four region fields */
static void clamp_words(u32 wms, u32 wmt, u32 minu, u32 maxu, u32 minv, u32 maxv, u32 *lo, u32 *hi) {
    *lo = wms | wmt << 2 | minu << 4 | maxu << 14 | (minv & 0xFF) << 24;
    *hi = minv >> 8 | maxv << 2;
}

static void decode(void) {
    KH1Sampler s;
    u32 lo, hi;
    kh1_sampler_of(5, 0, 0x60, 0, 8, 8, &s);
    CHECK("CLAMP_1 5, TEX1 0x60: GPU clamp both axes, bilinear",
          s.u.addr == KH1_ADDR_CLAMP && s.v.addr == KH1_ADDR_CLAMP && !s.u.shader && !s.v.shader && s.linear && !s.split && !s.mips);
    kh1_sampler_of(0, 0, 0, 0, 4, 4, &s);
    CHECK("REPEAT, TEX1 0: GPU repeat, point", s.u.addr == KH1_ADDR_REPEAT && s.v.addr == KH1_ADDR_REPEAT && !s.u.shader && !s.linear);
    clamp_words(2, 2, 1, 255, 1, 255, &lo, &hi);
    kh1_sampler_of(lo, hi, 0x61, 0, 8, 8, &s);
    CHECK("texspot's REGION_CLAMP 1 .. 255 of 256, TEX1 0x61: the shader's clamp, bilinear",
          s.u.shader == KH1_SHADER_CLAMP && s.u.lo == 1 && s.u.hi == 255 && s.v.shader == KH1_SHADER_CLAMP && s.v.lo == 1 &&
          s.linear && !s.u.past);
    clamp_words(2, 2, 0, 510, 0, 510, &lo, &hi);
    kh1_sampler_of(lo, hi, 0x60, 0, 9, 9, &s);
    CHECK("the lens grid's REGION_CLAMP 0 .. 510 of 512: the shader's clamp", s.u.shader == KH1_SHADER_CLAMP && s.u.hi == 510 &&
          s.v.hi == 510);
    clamp_words(2, 2, 0, 255, 0, 127, &lo, &hi);
    kh1_sampler_of(lo, hi, 0x60, 0, 8, 7, &s);
    CHECK("REGION_CLAMP over the whole texture: a plain clamp", s.u.addr == KH1_ADDR_CLAMP && !s.u.shader && !s.v.shader);
    clamp_words(2, 1, 0, 676, 0, 0, &lo, &hi);
    kh1_sampler_of(lo, hi, 0x60, 0, 9, 9, &s);
    CHECK("REGION_CLAMP past the texture (the wide lens grid's 676 of 512): clamped to 511, counted",
          s.u.past && s.u.hi == 511 && !s.u.shader && s.v.addr == KH1_ADDR_CLAMP);
    clamp_words(3, 3, 255, 0, 255, 0, &lo, &hi);
    kh1_sampler_of(lo, hi, 0x60, 0, 8, 8, &s);
    CHECK("REGION_REPEAT mask 255 on 256: GPU repeat", s.u.addr == KH1_ADDR_REPEAT && !s.u.shader && !s.v.shader);
    kh1_sampler_of(lo, hi, 0x60, 0, 9, 8, &s);
    CHECK("REGION_REPEAT mask 255 on 512: the shader's taps", s.u.shader == KH1_SHADER_TAPS && !s.v.shader);
    clamp_words(3, 0, 63, 128, 0, 0, &lo, &hi);
    kh1_sampler_of(lo, hi, 0x60, 0, 8, 8, &s);
    CHECK("REGION_REPEAT mask 63 fix 128 (an atlas tile): the shader's taps", s.u.shader == KH1_SHADER_TAPS && s.u.lo == 63 &&
          s.u.hi == 128);
    kh1_sampler_of(5, 0, 0x21, 0, 8, 8, &s);
    CHECK("TEX1 0x21 (LCM 1, MMAG 1, MMIN 0, K 0): bilinear, not split", s.linear && !s.split);
    kh1_sampler_of(5, 0, 0x21, 0x10, 8, 8, &s);
    CHECK("TEX1 LCM 1 K 1.0: minified, MMIN's point", !s.linear);
    kh1_sampler_of(5, 0, 0x20, 0, 8, 8, &s);
    CHECK("TEX1 MMAG 1 MMIN 0, LCM 0: split", s.split && s.linear);
    kh1_sampler_of(5, 0, 0x60 | 1 << 2, 0, 8, 8, &s);
    CHECK("TEX1 MXL 1: mipmaps flagged", s.mips);
    kh1_sampler_of(5, 0, 0x20 | 5 << 6, 0, 8, 8, &s);
    CHECK("TEX1 MMIN LINEAR_MIPMAP_LINEAR with one level: bilinear, not split", s.linear && !s.split);
}

#define TW 16
#define TH 8
static u32 tex[TH][TW];
static u32 fetch(u32 x, u32 y, void *ctx) {
    (void)ctx;
    if (x >= TW || y >= TH) return 0xDEADBEEF; /* a tap outside the texture: never equal by chance */
    return tex[y][x];
}

static int remap; /* the sweep's samplers through kh1_sampler_remap_of */
static void sweep(void) {
    /* (wm, lo, hi) per axis; regions inside, at an edge, a tile */
    static const u32 modes[][3] = {
        { 0, 0, 0 }, { 1, 0, 0 }, { 2, 0, 15 }, { 2, 3, 9 }, { 2, 0, 4 }, { 2, 11, 15 }, { 2, 5, 5 }, { 2, 2, 40 },
        { 3, 15, 0 }, { 3, 7, 0 }, { 3, 7, 8 }, { 3, 3, 4 }, { 3, 1, 14 },
    };
    u32 n = sizeof modes / sizeof modes[0], i, j, f, x, y, lo, hi, ok, bad = 0, gs_out = 0;
    s32 u, v;
    KH1Sampler s;
    char msg[96];
    for (y = 0; y < TH; y++)
        for (x = 0; x < TW; x++) tex[y][x] = (x * 0x3B + y * 0x95) * 0x01010101u ^ (x << 24 | y << 3);
    for (i = 0; i < n; i++)
        for (j = 0; j < n; j++)
            for (f = 0; f < 2; f++) {
                u32 mv0 = modes[j][1] & (TH - 1), mv1 = modes[j][2];
                if (modes[j][0] == 2 && mv1 > 15) mv1 = 40;
                else if (modes[j][0] >= 2) mv1 &= TH - 1;
                if (modes[j][0] == 2 && mv0 > mv1) mv0 = mv1;
                clamp_words(modes[i][0], modes[j][0], modes[i][1], modes[i][2], mv0, mv1, &lo, &hi);
                kh1_sampler_of(lo, hi, f ? 0x60 : 0, 0, 4, 3, &s);
                if (remap) kh1_sampler_remap_of(&s);
                ok = 1;
                for (v = -4 * 16; v < (TH + 4) * 16; v++)
                    for (u = -4 * 16; u < (TW + 4) * 16; u += 3) {
                        u32 g, p;
                        /* the GS reads past the texture only with REGION_CLAMP's MAX past it: skip those */
                        if ((s.u.past || s.v.past)) continue;
                        g = kh1_sampler_gs(&s, fetch, 0, u, v);
                        p = kh1_sampler_port(&s, fetch, 0, u, v);
                        if (g == 0xDEADBEEF) gs_out++;
                        if (g != p) {
                            if (ok) printf("sampler_test: modes %u / %u %s at (%d, %d)/16: port %08x, GS %08x\n", i, j,
                                           f ? "bilinear" : "point", u, v, p, g);
                            ok = 0;
                        }
                    }
                if (!ok) bad++;
            }
    sprintf(msg, "sweep: the port's sample is the GS's in every mode pair and filter (%u failed)", bad);
    CHECK(msg, bad == 0);
    CHECK("sweep: no GS tap outside the texture in the modes swept", gs_out == 0);
    /* the region past the texture: the port clamps it to n - 1, which is the GS's wherever the GS
     * stays in the texture */
    clamp_words(2, 1, 2, 40, 0, 0, &lo, &hi);
    kh1_sampler_of(lo, hi, 0x60, 0, 4, 3, &s);
    ok = 1;
    for (u = 2 * 16 + 8; u <= (TW - 1) * 16 + 8; u++)
        if (kh1_sampler_port(&s, fetch, 0, u, 40) != kh1_sampler_gs(&s, fetch, 0, u, 40)) ok = 0;
    CHECK("a region past the texture: the GS's inside it", ok && s.u.past);
}

/* 2026-11-15 (regmap): the mapped copies.  A source of TW x TH texels in each format, a copy for each pair of region
 * rules, and every tap c the GPU's address mode can be given: the copy's texel there against the source's at the GS's
 * rule for c (written out here, not sampler.c's) */
static u32 gs_rule(u32 wm, u32 lo, u32 hi, u32 n, s32 c) {
    if (wm == 2) return c < (s32)lo ? lo : c > (s32)hi ? hi : (u32)c;
    return (((u32)c & lo) | hi) & (n - 1);
}
static u32 texel_at(u32 psm, const u8 *b, u32 x, u32 y) {
    u32 st = kh1_texfmt_stride(psm, TW), v;
    if (psm == 0x13) return b[y * st + x];
    if (psm == 0x14) return b[y * st + (x >> 1)] >> (x & 1) * 4 & 15;
    v = b[y * st + x * 4] | b[y * st + x * 4 + 1] << 8 | b[y * st + x * 4 + 2] << 16 | (u32)b[y * st + x * 4 + 3] << 24;
    return v;
}
static void copies(void) {
    static const u32 psms[3] = { 0x13, 0x14, 0x00 };
    static const u32 modes[][3] = { { 2, 3, 9 }, { 2, 0, 4 }, { 2, 11, 15 }, { 2, 5, 5 }, { 3, 7, 0 }, { 3, 7, 8 }, { 3, 3, 4 }, { 3, 1, 14 },
                                    { 3, 15, 0 }, { 2, 0, 15 } };
    u32 n = sizeof modes / sizeof modes[0], f, i, j, x, y, lo, hi, bad = 0, made = 0, plain = 0;
    s32 cu, cv;
    char msg[128];
    kh1_sampler_remap = 1;
    for (f = 0; f < 3; f++) {
        u8 src[TW * TH * 4], dst[TW * TH * 4];
        u16 mx[TW], my[TH];
        u32 st = kh1_texfmt_stride(psms[f], TW);
        for (x = 0; x < sizeof src; x++) src[x] = (u8)(x * 0x6D + (x >> 3) * 0x35 + f * 0x51);
        for (i = 0; i < n; i++)
            for (j = 0; j < n; j++) {
                KH1Sampler s;
                u32 v0 = modes[j][1] & (TH - 1), v1 = modes[j][2] & (TH - 1);
                if (modes[j][0] == 2 && v0 > v1) v0 = v1;
                clamp_words(modes[i][0], modes[j][0], modes[i][1], modes[i][2], v0, v1, &lo, &hi);
                kh1_sampler_of(lo, hi, 0x60, 0, 4, 3, &s);
                kh1_sampler_remap_of(&s);
                if (s.u.shader || s.v.shader) { bad++; continue; } /* (every region axis is a copy's or the GPU's own) */
                if (!s.u.tile && !s.v.tile) { plain++; continue; }
                kh1_sampler_axis_map(&s.u, TW, mx);
                kh1_sampler_axis_map(&s.v, TH, my);
                memset(dst, 0xEE, sizeof dst);
                if (kh1_texfmt_remap(psms[f], src, 0, TW, TH, mx, my, dst) != st * TH) { bad++; continue; }
                made++;
                for (cv = -3; cv < (s32)TH + 3; cv++)
                    for (cu = -3; cu < (s32)TW + 3; cu++) {
                        /* the GPU's address mode on the tap, then the copy's texel */
                        u32 gx = s.u.addr == KH1_ADDR_REPEAT ? (u32)cu & (TW - 1) : cu < 0 ? 0 : cu > TW - 1 ? TW - 1 : (u32)cu;
                        u32 gy = s.v.addr == KH1_ADDR_REPEAT ? (u32)cv & (TH - 1) : cv < 0 ? 0 : cv > TH - 1 ? TH - 1 : (u32)cv;
                        /* the GS's rule on the tap, then the source's texel (a plain axis: the GPU's mode is the rule) */
                        u32 sx = s.u.tile ? gs_rule(modes[i][0], s.u.lo, s.u.hi, TW, cu) : gx;
                        u32 sy = s.v.tile ? gs_rule(modes[j][0], s.v.lo, s.v.hi, TH, cv) : gy;
                        if (texel_at(psms[f], dst, gx, gy) != texel_at(psms[f], src, sx, sy)) {
                            if (bad < 4) printf("sampler_test: copy psm %02x modes %u / %u tap (%d, %d): copy (%u, %u), source (%u, %u)\n",
                                                psms[f], i, j, cu, cv, gx, gy, sx, sy);
                            bad++;
                        }
                    }
            }
    }
    kh1_sampler_remap = 0;
    sprintf(msg, "regmap: every tap of %u mapped copies (P8, P4, RGBA8) is the source's texel at the GS's rule (%u wrong)", made, bad);
    CHECK(msg, bad == 0 && made >= 200 && plain >= 3);
}

/* point-sampled REPEAT / CLAMP against the model's sprite */
#define FBP 0x50
static u32 fetch_gs(u32 x, u32 y, void *ctx) { return kh1_gsmem_read_pixel(KH1_PSMCT32, *(u32 *)ctx, 1, x, y); }

static void sprites(void) {
    static const u32 cl[4][2] = { { 0, 0 }, { 1, 1 }, { 0, 1 }, { 1, 0 } };
    static const char *name[4] = { "REPEAT / REPEAT", "CLAMP / CLAMP", "REPEAT / CLAMP", "CLAMP / REPEAT" };
    u32 tbp = 0x1000, x, y, i, ok, lo, hi;
    KH1GsSprite s = { 0 };
    KH1Sampler sm;
    char msg[96];
    kh1_gsmem_reset();
    for (y = 0; y < 16; y++)
        for (x = 0; x < 16; x++) kh1_gsmem_write_pixel(KH1_PSMCT32, tbp, 1, x, y, (x * 0x2F1B3 + y * 0x91D7 + 0x3C) * 2654435761u);
    s.prim = 6 | 1 << 4 | 1 << 8; /* SPRITE, TME, FST */
    s.frame_lo = FBP | 1 << 16 | KH1_PSMCT32 << 24;
    s.tex0_lo = tbp | 1u << 14 | KH1_PSMCT32 << 20 | 4u << 26;
    s.tex0_hi = 1 | 1 << 2 | 1 << 3; /* TH 4, TCC, DECAL */
    s.scissor_lo = 63u << 16;
    s.scissor_hi = 63u << 16;
    s.xy[1] = 48 << 4 | (48 << 4) << 16;
    s.uv[1] = 48 << 4 | (48 << 4) << 16;
    s.rgba = 0x80808080u;
    for (i = 0; i < 4; i++) {
        clamp_words(cl[i][0], cl[i][1], 0, 0, 0, 0, &lo, &hi);
        s.clamp_lo = lo;
        kh1_sampler_of(lo, hi, 0, 0, 4, 4, &sm);
        ok = kh1_gsmem_sprite(&s);
        for (y = 0; ok && y < 48; y++)
            for (x = 0; x < 48; x++)
                if (kh1_gsmem_read_pixel(KH1_PSMCT32, FBP * 32, 1, x, y) != kh1_sampler_port(&sm, fetch_gs, &tbp, x * 16, y * 16)) {
                    printf("sampler_test: %s (%u, %u)\n", name[i], x, y);
                    ok = 0;
                    break;
                }
        sprintf(msg, "sprite %s: the model's pixels are the port's point samples", name[i]);
        CHECK(msg, ok);
    }
}

int main(void) {
    KH1Sampler t;
    u32 lo_, hi_;
    decode();
    sweep();
    /* 2026-11-12 (regtile): the same sweep with tile textures; the REGION_REPEAT mask 7 on 16 texels takes them */
    kh1_sampler_tile = 1;
    sweep();
    kh1_sampler_of(3 | 7 << 4, 0, 0x60, 0, 4, 3, &t);
    CHECK("regtile: REGION_REPEAT mask 7 fix 0 on 16 x 8 is a tile on u, a repeat on v", t.u.tile && !t.u.shader &&
          t.u.addr == KH1_ADDR_REPEAT && !t.v.shader);
    kh1_sampler_of(3 | 7 << 4 | 8 << 14, 0, 0x60, 0, 4, 3, &t);
    CHECK("regtile: a fix keeps the shader's taps", !t.u.tile && t.u.shader == KH1_SHADER_TAPS);
    kh1_sampler_of(3 | 3 << 4, 0, 0x60, 0, 4, 3, &t);
    CHECK("regtile: a tile under 8 texels keeps the taps", !t.u.tile && t.u.shader == KH1_SHADER_TAPS);
    kh1_sampler_tile = 0;
    /* 2026-11-15 (regmap): the sweep with every region axis a mapped copy, alone and with regtile's tiles */
    kh1_sampler_remap = 1;
    remap = 1;
    sweep();
    kh1_sampler_tile = 1;
    sweep();
    kh1_sampler_tile = 0;
    clamp_words(2, 3, 1, 255, 63, 128, &lo_, &hi_);
    kh1_sampler_of(lo_, hi_, 0x60, 0, 8, 8, &t);
    kh1_sampler_remap_of(&t);
    CHECK("regmap: REGION_CLAMP 1 .. 255 and REGION_REPEAT mask 63 fix 128: copies, the GPU's clamp and repeat, no shader step",
          t.u.tile == 3 && t.u.addr == KH1_ADDR_CLAMP && !t.u.shader && t.u.lo == 1 && t.u.hi == 255 && t.v.tile == 2 &&
          t.v.addr == KH1_ADDR_REPEAT && !t.v.shader && t.v.lo == 63 && t.v.hi == 128);
    kh1_sampler_of(5, 0, 0x60, 0, 8, 8, &t);
    kh1_sampler_remap_of(&t);
    CHECK("regmap: a plain clamp stays the GPU's own", !t.u.tile && !t.v.tile && !t.u.shader);
    kh1_sampler_remap = 0;
    remap = 0;
    kh1_sampler_of(lo_, hi_, 0x60, 0, 8, 8, &t);
    kh1_sampler_remap_of(&t);
    CHECK("regmap off: the shader's steps", t.u.shader == KH1_SHADER_CLAMP && t.v.shader == KH1_SHADER_TAPS && !t.u.tile && !t.v.tile);
    copies();
    sprites();
    printf("sampler_test: %s (%d checks)\n", fails ? "FAIL" : "PASS", checks);
    return fails != 0;
}
