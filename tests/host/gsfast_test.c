/* Session 135: the GS memory model's fast paths (host/null/gsmem.c: the address tables, the clear,
 * copy and cached-art loops, tex_scan's memo, kh1_gsmem_read_rect) against the model with them off
 * (kh1_gsmem_fast(0): every pixel's address computed, every pixel through the general loop), on
 * made-up pixels (no game data): random sprites of the shapes the title draws (its clears, the frame
 * copy's 16 strips, blended art from the texture and palette caches) and of every other shape, each
 * from the same starting memory both ways; the whole 4 MB must come out the same, and the sprite's
 * answer and the counters with it.  tests/port_selftest.sh builds it with gcc -m32 when that works. */
#include <stdlib.h>
#include <string.h>
#include "common.h"
#include "../../host/null/gsmem.h"
int kh1_gsmem_snap_src_block(u32 b, u32 *out); /* #328 (gsmem.c, read by vitagl.c) */
extern int kh1_gsmem_snapoff; /* #448 (srcwait_test) */
int kh1_gsmem_snap_src_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h, u32 *out, u32 stride);

int printf(const char *, ...);
void *memset(void *, int, __SIZE_TYPE__);
int memcmp(const void *, const void *, __SIZE_TYPE__);
void *memcpy(void *, const void *, __SIZE_TYPE__);
void *memset(void *, int, __SIZE_TYPE__);

static int fails;
#define CHECK(name, cond) do { if (!(cond)) { printf("gsfast_test: %s\n", name); fails++; } } while (0)

static u32 rs;
static u32 R(void) { rs = rs * 1103515245u + 12345u; return rs >> 8 ^ rs << 13; }

/* the present's caches as host/null/present.c keeps them: the texels as GS memory holds them at the
 * draw (the index for an indexed PSM), the palette as kh1_gsmem_clut gives it */
static u32 tex_buf[1024 * 1024], pal_buf[256];
/* session 147d: an answer kh1_gsmem_clut_id names is the same entries whenever that id comes back */
static struct { u32 id, n, e[256]; } ids[256];
static u32 id_seen, id_again, id_bad;
static void id_note(u32 n, const u32 *e) {
    u32 id = kh1_gsmem_clut_id(), k = id & 255;
    if (!id || !n) return;
    id_seen++;
    if (ids[k].id == id) {
        id_again++;
        if (ids[k].n != n || memcmp(ids[k].e, e, n * 4)) id_bad++;
        return;
    }
    ids[k].id = id;
    ids[k].n = n;
    memcpy(ids[k].e, e, n * 4);
}
static const u32 *texels(u32 lo, u32 hi) {
    u32 w = 1u << (lo >> 26 & 15), h = 1u << ((lo >> 30 | hi << 2) & 15), x, y;
    (void)hi;
    if (kh1_gsmem_tex_target(lo, hi)) return 0;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) tex_buf[y * w + x] = kh1_gsmem_read_pixel(lo >> 20 & 63, lo & 0x3FFF, lo >> 14 & 63, x, y);
    return tex_buf;
}
static const u32 *palette(u32 lo, u32 hi, u32 texa_lo, u32 texa_hi) {
    return kh1_gsmem_clut(lo, hi, texa_lo, texa_hi, pal_buf) ? pal_buf : 0;
}

static const u32 fpsms[] = { KH1_PSMCT32, KH1_PSMCT24, KH1_PSMCT16, KH1_PSMCT16S, KH1_PSMCT32, KH1_PSMCT24 };
static const u32 tpsms[] = { KH1_PSMCT32, KH1_PSMCT24, KH1_PSMCT16, KH1_PSMCT16S, KH1_PSMT8, KH1_PSMT4,
                             KH1_PSMT8H, KH1_PSMT4HL, KH1_PSMT4HH, KH1_PSMZ32, KH1_PSMZ24 };

/* a sprite; shape 0 any, 1 the clear / copy / art shapes */
static void make(KH1GsSprite *s, int shape) {
    u32 tw, th, i, fbw;
    memset(s, 0, sizeof *s);
    s->prim = 6 | (R() & 1) << 4 | 0x100 | (R() & 1) << 6 | (R() % 8 == 0) << 5;
    fbw = R() % 8 ? 1 + R() % 16 : 0;
    s->frame_lo = (R() % 512) | fbw << 16 | fpsms[R() % 6] << 24;
    s->frame_hi = R() % 4 ? 0 : R() & 1 ? 0xFF000000u : R();
    tw = R() % 11;
    th = R() % 11;
    if (R() & 1) { tw = R() % 7; th = R() % 7; }
    s->tex0_lo = (R() & 0x3FFF) | (1 + R() % 16) << 14 | tpsms[R() % 11] << 20 | tw << 26 | th << 30;
    s->tex0_hi = th >> 2 | (R() & 1) << 2 | (R() % 6 ? R() % 2 : 2) << 3 | (R() % 0x4000) << 5 |
                 (R() % 3 == 0 ? 0 : R() % 2 ? 2 : 10) << 19 | (R() % 2 ? 0 : R() % 32) << 24 | (R() % 4 == 0) << 29;
    s->tex1_lo = R() % 8 ? 0 : 0x60;
    s->clamp_lo = R() % 8 ? (R() % 2) | (R() % 2) << 2 : R() % 16;
    s->test_lo = R() % 2 ? 0x30000 : R() % 2 ? (R() & 0xFFF) | 0x30000 : R() & 0xFFFFF;
    s->tests = R() % 8;
    s->alpha_lo = R() % 2 ? 0x44 : R() & 0xFF;
    s->alpha_hi = R() & 0xFF;
    s->xyoffset_lo = s->xyoffset_hi = R() % 2 ? 0x7000 : 0;
    s->scissor_lo = (R() % 64) | (R() % 1100) << 16;
    s->scissor_hi = (R() % 64) | (R() % 1100) << 16;
    if (R() % 2) { s->scissor_lo = 0x01FF0000; s->scissor_hi = 0x01BF0000; }
    s->texa_lo = R() & 0x80FF;
    s->texa_hi = R() & 0xFF;
    for (i = 0; i < 2; i++) {
        u32 big = R() % 2;
        s->xy[i] = (s->xyoffset_lo + R() % (big ? 600 * 16 : 80 * 16)) | (s->xyoffset_hi + R() % (big ? 500 * 16 : 80 * 16)) << 16;
        s->uv[i] = (R() % 0x4000) | (R() % 0x4000) << 16;
    }
    if (R() % 3 == 0) { /* texel for pixel, as the frame copy */
        s->uv[0] = 8 | 8 << 16;
        s->uv[1] = ((s->xy[1] & 0xFFFF) - (s->xy[0] & 0xFFFF) + 8) | 0x1808u << 16;
    }
    s->rgba = R() % 2 ? 0x80808080u : R();
    s->uorg = R() % 4 ? 0 : (s32)(R() % 64) - 16;
    s->zbuf_lo = (R() % 512) | (R() % 16) << 24;
    s->zbuf_hi = R() & 1;
    s->z = R();
    s->f = R();
    s->fogcol = R();
    if (R() % 4 == 0) { /* session 135: a TRISTRIP rectangle's corner colours (gsregs.c's gs_quad) */
        s->quad = 1;
        for (i = 0; i < 4; i++) s->rgbav[i] = R() % 2 ? 0x00808080u | (R() & 0xFF) << 24 : R();
    }
    if (shape) {
        s->prim = 0x106 | (R() % 4 ? 0x10 : 0) | (R() % 2 ? 0x40 : 0);
        s->frame_lo = (s->frame_lo & 0xFFFFFF) | (R() % 2) << 24;
        s->frame_hi = 0;
        if (R() % 2) s->tex0_lo = (s->tex0_lo & ~(63u << 20)) | (R() % 2) << 20;
        s->tex0_hi = (s->tex0_hi & ~(3u << 3)) | (R() % 2) << 3;
        if (R() % 2) s->rgba = 0x80808080u;
        else if (R() % 2) s->rgba = 0x00808080u | R() << 24;
        if (R() % 4) s->test_lo = 0x30000;
        s->clamp_lo &= 5;
    }
}

static u32 snap_hash(void) {
    u32 h = 2166136261u, x, y;
    for (y = 0; y < 1024; y++)
        for (x = 0; x < 1024; x++) h = (h ^ kh1_gsmem_read_pixel(KH1_PSMCT32, 0, 16, x, y)) * 16777619u;
    return h;
}

/* one sprite from seed's memory, with the fast paths on or off: its answer, counters and memory */
static int run(u32 seed, int fast, int cached, int flat, u32 *hash, KH1GsMemStats *st, int shape) {
    KH1GsSprite s;
    int i, r;
    rs = seed;
    kh1_gsmem_reset();
    kh1_gsmem_fast(fast);
    kh1_gsmem_flat(1);
    kh1_gsmem_texels = cached ? texels : 0;
    kh1_gsmem_palette = cached ? palette : 0;
    for (i = 0; i < 20000; i++) kh1_gsmem_write_pixel(KH1_PSMCT32, 0, 16, R() % 1024, R() % 1024, R());
    make(&s, shape);
    /* and over the texture's own blocks, so that its every byte matters (CT24's top one too) */
    for (i = 0; i < 8000; i++)
        kh1_gsmem_write_pixel(KH1_PSMCT32, s.tex0_lo & 0x3FFF, s.tex0_lo >> 14 & 63, R() % 128, R() % 128, R());
    if (R() % 3) kh1_gsmem_tex0(s.tex0_lo, s.tex0_hi | 2u << 29); /* a CLUT */
    r = flat ? kh1_gsmem_flat_sprite(&s) : kh1_gsmem_sprite(&s);
    /* the same sprite again: the memos (tex_scan, the tables) answer the second */
    r = r << 1 | (flat ? kh1_gsmem_flat_sprite(&s) : kh1_gsmem_sprite(&s));
    *hash = snap_hash();
    *st = *kh1_gsmem_stats();
    return r;
}

/* session 135: uploads (the kept addresses, trx_addrs; CT32's word a pixel): seed's memory, then the
 * same few rectangles uploaded twice in random pieces, then again with other bytes; the memory, the
 * stamps of textures over them and the counters must not depend on the fast paths */
static const u32 upsms[] = { KH1_PSMCT32, KH1_PSMCT24, KH1_PSMCT16, KH1_PSMCT16S, KH1_PSMT8, KH1_PSMT4,
                             KH1_PSMT8H, KH1_PSMT4HL, KH1_PSMT4HH, KH1_PSMZ32, KH1_PSMZ16 };
static u32 run_up(u32 seed, int fast, u32 *hash, KH1GsMemStats *st) {
    static u32 words[1 << 17];
    u32 i, j, r, stamps = 0, st0 = 0, st1;
    rs = seed;
    kh1_gsmem_reset();
    kh1_gsmem_fast(fast);
    for (i = 0; i < 5000; i++) kh1_gsmem_write_pixel(KH1_PSMCT32, 0, 16, R() % 1024, R() % 1024, R());
    /* a draw's pages (a render target) under some of them */
    for (i = 0; i < 3; i++) kh1_gsmem_draw((R() % 512) | (1 + R() % 8) << 16, 0, 0, 0, (R() % 512) << 16, (R() % 512) << 16, 0);
    for (r = 0; r < 3; r++) {
        u32 psm = upsms[R() % 11], bp = R() % 0x4000, bw = 1 + R() % 8, x = R() % 64, y = R() % 64;
        u32 w = 1 + R() % 80, h = 1 + R() % 40, pass, data = R();
        if (r == 2 && seed % 3 == 0) { /* session 141: a large one, past the first blocks' row and column */
            x = R() % 1500; y = R() % 1500; w = 1 + R() % 540; h = 1 + R() % 200; bw = 1 + R() % 32;
        }
        if (seed % 3 == 1 && R() % 4) { /* session 148: whole blocks of CT32 / Z32 / T8 (gsmem.c band_*), some not */
            static const u32 bpsms[] = { KH1_PSMCT32, KH1_PSMZ32, KH1_PSMT8, KH1_PSMT8, KH1_PSMT4, KH1_PSMT4 };
            psm = bpsms[R() % 6];
            x = R() % 8 * 16 + (R() % 6 == 0 ? 8 : 0);
            y = R() % 8 * 16 + (R() % 6 == 0 ? 4 : 0) + (psm != KH1_PSMT8 && R() % 3 == 0 ? 8 : 0);
            w = (1 + R() % 16) * 16 + (R() % 8 == 0 ? 8 : 0);
            h = (1 + R() % 8) * 16 + (R() % 8 == 0 ? 3 : 0);
            bw = (w + 63) / 64 + R() % 3;
            if (psm == KH1_PSMT8) bw = (bw + 1) & ~1u; /* T8's width in pairs of 64 */
            if (psm == KH1_PSMT4) { /* 2026-11-04: T4's blocks 32 x 16, its width in pairs of 64 */
                x = x / 32 * 32 + (R() % 6 == 0 ? 16 : 0);
                w = (w + 31) / 32 * 32 + (R() % 8 == 0 ? 16 : 0);
                bw = ((w + 63) / 64 + R() % 3 + 1) & ~1u;
            }
            if (R() % 4 == 0) bp = R() % 0x4000 & ~31u; /* page aligned */
        }
        u32 lo = bp | bw << 14 | psm << 20 | 7u << 26 | 7u << 30;
        for (pass = 0; pass < 3; pass++) {
            u32 left = (w * h * (psm == KH1_PSMT4 || psm == KH1_PSMT4HL || psm == KH1_PSMT4HH ? 4 : psm == KH1_PSMCT32 || psm == KH1_PSMZ32 ? 32 :
                        psm == KH1_PSMCT24 ? 24 : psm == KH1_PSMCT16 || psm == KH1_PSMCT16S || psm == KH1_PSMZ16 ? 16 : 8) + 31) / 32;
            u32 ds = pass == 2 ? data + 1 : data;
            kh1_gsmem_trxdir(0, 0, bp | bw << 16 | psm << 24, 0, x | y << 16, w, h);
            for (i = 0; i < left; i++) { ds = ds * 1103515245u + 12345u; words[i] = ds ^ ds >> 16; }
            for (i = 0; i < left; i += j) { /* pieces of 1 .. 64 words; session 148: or whole, or up to 8 KiB */
                j = seed % 3 == 1 && R() % 2 ? (R() % 2 ? left : 1 + R() % 2048) : 1 + R() % 64;
                if (j > left - i) j = left - i;
                kh1_gsmem_image(words + i, j);
            }
            /* the stamp's moves (its value counts every write since the start, not reset) */
            st1 = kh1_gsmem_tex_stamp(lo, 1);
            stamps = stamps * 3 + (pass ? (st1 != st0) + 1 : 0);
            stamps = stamps * 7 + kh1_gsmem_tex_target(lo, 1);
            st0 = st1;
            { /* 2026-11-03: a 32 x 32 texture's content signature: the block uploads' hashes (band_*, NEON under
               * qemu-arm) against the ones kh1_gsmem_tex_sig makes itself with them off */
                u32 sg[2], lo2 = bp | bw << 14 | psm << 20 | 5u << 26 | 1u << 30;
                if (kh1_gsmem_tex_sig(lo2, 1, sg)) stamps = stamps * 31 + (sg[0] ^ sg[1] * 3);
            }
        }
    }
    *hash = snap_hash();
    *st = *kh1_gsmem_stats();
    return stamps;
}

/* session 146: an upload as gsimage.c's load_image sends it, with kh1_gsmem_image_same (same 1) or always whole */
static int up(int same, u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h, const u8 *b, u32 bytes) {
    u32 done = 0, buf[64];
    kh1_gsmem_trxdir(0, 0, psm << 24 | bw << 16 | bp, 0, x | y << 16, w, h);
    if (same && kh1_gsmem_image_same(b, bytes)) return 1;
    while (done < bytes) {
        u32 k = bytes - done < sizeof buf ? bytes - done : sizeof buf, i;
        for (i = 0; i < (k + 3) / 4; i++) buf[i] = 0;
        memcpy(buf, b + done, k);
        kh1_gsmem_image(buf, (k + 3) / 4);
        done += k;
    }
    kh1_gsmem_image_kept(b, bytes);
    return 0;
}

/* the state a reader can see: every pixel's bits (CT32 view), each page's drawn bits for each PSM, a few
 * textures' targets and whether their stamps moved since the last call (stamps are seq values, which the
 * skip's own bookkeeping moves differently) */
static u32 stamp_was[64];
static int sh_nostamp; /* 2026-11-10: src_test's texsrc=1 runs leave the stamps out */
static u32 state_hash(void) {
    static const u32 ps[] = { KH1_PSMCT32, KH1_PSMCT24, KH1_PSMT8H, KH1_PSMT4HL, KH1_PSMT4HH, KH1_PSMT8 };
    static u32 all[1024 * 1024];
    u32 h = 2166136261u, p, i;
    kh1_gsmem_read_rect(KH1_PSMCT32, 0, 16, 0, 0, 1024, 1024, all, 1024);
    for (i = 0; i < 1024 * 1024; i++) h = (h ^ all[i]) * 16777619u;
    for (p = 0; p < 512; p++)
        for (i = 0; i < 6; i++)
            h = (h ^ (u32)kh1_gsmem_drawn(ps[i], p * 32, 1, 0, 0)) * 16777619u;
    for (i = 0; i < 64; i++) {
        u32 lo = (i * 256) | 4u << 14 | ps[i % 6] << 20 | 8u << 26 | 2u << 30, hi = 1;
        u32 st0 = kh1_gsmem_tex_stamp(lo, hi);
        if (!sh_nostamp) h = (h ^ (st0 != stamp_was[i])) * 16777619u;
        stamp_was[i] = st0;
        h = (h ^ kh1_gsmem_tex_target(lo, hi)) * 16777619u;
    }
    return h;
}

/* 2026-11-07: kept blocks copied when read (gsmem.c lz_*, kblazy=): textures streamed through slots that share
 * pages (whole blocks, CT32 / Z32 / T8 / T4), enough of them that the kept pool starts again, with draws, pixel
 * writes, reads of single pixels and blocks, CLUT loads from a slot, the textures' raw words, signatures and the
 * frame copy between: kblazy 0 and 1 give the same answers at every read, and the same pixels, marks, stamps,
 * targets and signatures after every few ops; blocks were left to copy and copied when read */
/* small: a build with a small kept pool (KB_BLKS), where it starts again often (`gsfast_test lz`) */
static void lz_test(int small) {
        static const u32 tps[] = { KH1_PSMCT32, KH1_PSMZ32, KH1_PSMT8, KH1_PSMT4 };
    static u8 tbytes[40][128 * 64 * 4];
    static u32 raw[2][64 * 1024];
    static u32 lz_stamp;
    u32 run, op, lz0 = kh1_gsmem_lz_blocks, lc0 = kh1_gsmem_lz_copied, r0 = kh1_gsmem_kb_resets;
    for (run = 0; run < 10; run++) {
        u32 ha[300], hb[300], k, sl[3][7], cs[300];
        for (k = 0; k < 3; k++) { /* psm, bp, bw, x, y, w, h: slots 0 and 1 share pages in most runs */
            sl[k][0] = tps[R() % 4]; sl[k][1] = k == 1 && run % 3 ? sl[0][1] : (R() % 0x3000) & ~31u; sl[k][2] = 4;
            sl[k][3] = R() % 3 * 64; sl[k][4] = R() % 2 * 32; sl[k][5] = 64 << R() % 2; sl[k][6] = 32 << R() % 2;
            if (k == 2) { sl[k][0] = KH1_PSMCT32; sl[k][5] = sl[k][6] = 16; sl[k][3] = 0; } /* a CLUT */
        }
        for (k = 0; k < 2; k++) {
            u32 j, n;
            rs = run * 15485863u + 3;
            kh1_gsmem_kblazy = k;
            kh1_gsmem_reset();
            kh1_gsmem_fast(1);
            memset(stamp_was, 0, sizeof stamp_was);
            lz_stamp = 0;
            state_hash();
            for (j = 0; j < 40; j++)
                for (n = 0; n < sizeof tbytes[j]; n++) tbytes[j][n] = (u8)R();
            for (op = 0; op < 300; op++) {
                u32 c = R() % 20, j = R() % 40, h = 0, *q = sl[j % 3 == 2 ? 2 : j & 1], psm = q[0];
                u32 nb = psm == KH1_PSMT4 ? q[5] * q[6] / 2 : psm == KH1_PSMT8 ? q[5] * q[6] : q[5] * q[6] * 4;
                u32 lo = q[1] | q[2] << 14 | q[0] << 20 | 7u << 26 | 6u << 30;
                if (c < 9) { /* mostly the slot's few textures again, so they are kept */
                    if (c < 7) j = (j & 7) | (j % 3 == 2 ? 2 : 0);
                    up(1, psm, q[1], q[2], q[3], q[4], q[5], q[6], tbytes[j], nb);
                } else if (c < 10 && op % 2 == 0) { /* all 40 through slot j & 1, twice: kept, so the pool starts again */
                    q = sl[j & 1];
                    psm = q[0];
                    nb = psm == KH1_PSMT4 ? q[5] * q[6] / 2 : psm == KH1_PSMT8 ? q[5] * q[6] : q[5] * q[6] * 4;
                    for (n = 0; n < 80; n++) up(1, psm, q[1], q[2], q[3], q[4], q[5], q[6], tbytes[(n + op) % 40], nb);
                } else if (c < 10) {
                    h = kh1_gsmem_read_pixel(psm, q[1], q[2], q[3], q[4]);
                } else if (c < 11) /* a draw (and its Z) over some pages */
                    kh1_gsmem_draw((q[1] >> 5) | q[2] << 16 | (R() % 2 ? 1u : 0) << 24, 0, (sl[R() % 2][1] >> 5) | 1u << 24,
                                   0, (R() % 256) << 16, (R() % 128) << 16, R() % 2 ? 0x10000 : 0);
                else if (c < 12) kh1_gsmem_write_pixel(psm, q[1], q[2], q[3] + R() % q[5], q[4] + R() % q[6], R());
                else if (c < 13) tbytes[j][R() % nb] ^= 1 + R() % 255; /* new bytes for its next upload */
                else if (c < 14) h = kh1_gsmem_read_pixel(psm, q[1], q[2], q[3] + R() % q[5], q[4] + R() % q[6]);
                else if (c < 15) { /* a block's words */
                    u32 w[64], i;
                    kh1_gsmem_read_block(q[1] + R() % 64, w);
                    for (i = 0; i < 64; i++) h = (h ^ w[i]) * 16777619u;
                } else if (c < 16) { /* a CLUT load from the CLUT slot, its palette */
                    u32 pal[256], i, cl = KH1_PSMT8 << 20 | 4u << 26 | 4u << 30, ch = 1u << 29 | sl[2][1] << 5;
                    kh1_gsmem_tex0(cl, ch);
                    n = (u32)kh1_gsmem_clut(cl, ch & ~(7u << 29), 0, 0, pal);
                    for (i = 0; i < n; i++) h = (h ^ pal[i]) * 16777619u;
                } else if (c < 17) { /* the texture's raw words, compared where they lie */
                    u32 i;
                    n = kh1_gsmem_tex_raw(lo, 1, raw[k], 64 * 1024);
                    for (i = 0; i < n; i++) h = (h ^ raw[k][i]) * 16777619u;
                    h ^= (u32)kh1_gsmem_tex_raw_same(lo, 1, raw[k], n) << 31;
                } else if (c < 18) { /* a whole-page texture's signature and a smaller one's */
                    u32 sg[2] = { 0, 0 };
                    /* (a whole-page texture has a signature only with kblazy=1: called, not compared) */
                    (void)kh1_gsmem_tex_sig(q[1] | 4u << 14 | KH1_PSMT8 << 20 | 8u << 26 | 0u << 30, 2, sg);
                    if (kh1_gsmem_tex_sig(lo, 1, sg)) h = (h ^ sg[0] ^ sg[1] * 3) * 16777619u;
                    n = kh1_gsmem_tex_stamp(lo, 1);
                    h = (h ^ (n != lz_stamp)) * 16777619u; /* whether it moved since the last asked */
                    lz_stamp = n;
                } else if (c < 19) {
                    kh1_gsmem_snap_take(); /* the frame copy: every block's bytes, as the GPU frame reads them */
                    kh1_gsmem_snap_read_block(q[1] + R() % 64, raw[k]);
                    for (n = 0; n < 64; n++) h = (h ^ raw[k][n]) * 16777619u;
                } else { /* the texture's texels decoded from memory */
                    static u32 tx[128 * 64];
                    memset(tx, 0, sizeof tx);
                    if (!kh1_gsmem_read_rect(psm, q[1], q[2], q[3], q[4], q[5] < 128 ? q[5] : 128, 64, tx, 128))
                        for (n = 0; n < 128 * 64; n++) h = (h ^ tx[n]) * 16777619u;
                }
                if (op % 10 == 9 || op == 299) h ^= state_hash();
                (k ? hb : ha)[op] = h;
                cs[op] = c | psm << 8;
            }
        }
        kh1_gsmem_kblazy = 1;
        for (op = 0; op < 300; op++)
            if (ha[op] != hb[op]) {
                printf("gsfast_test: kept blocks copied when read: run %u differs after op %u (op kind %u, psm %x)\n", run, op, cs[op] & 255, cs[op] >> 8);
                fails++;
                break;
            }
    }
    { /* a CLUT's kept blocks left waiting while other uploads start the pool again (several times in the `lz` build):
       * read back, they are still its bytes */
        u32 got[256], n, r1 = kh1_gsmem_kb_resets, w0 = kh1_gsmem_lz_blocks, bad = 0;
        kh1_gsmem_reset();
        kh1_gsmem_fast(1);
        kh1_gsmem_snap_take(); /* (2026-12-01, kbnote: the copy's notes into the kept pool go, so the pool may start again) */
        for (n = 0; n < 5; n++) /* A, B, A, B, A: the last two from kept blocks, A's blocks waiting */
            up(1, KH1_PSMCT32, 0x3A00, 1, 0, 0, 16, 16, tbytes[n & 1 ? 1 : 0], 1024);
        CHECK("the CLUT's blocks wait", kh1_gsmem_lz_blocks - w0 >= 4);
        for (n = 0; n < 160; n++) /* 40 textures twice (kept the second time) into a slot of their own */
            up(1, KH1_PSMCT32, 0x1000, 4, 0, 0, 128, 64, tbytes[n % 40], 128 * 64 * 4);
        if (small) CHECK("the pool started again meanwhile", kh1_gsmem_kb_resets > r1);
        kh1_gsmem_read_rect(KH1_PSMCT32, 0x3A00, 1, 0, 0, 16, 16, got, 16);
        for (n = 0; n < 256; n++) bad += got[n] != ((const u32 *)tbytes[0])[n];
        CHECK("the waiting CLUT still holds its bytes", bad == 0);
    }
    CHECK("kept blocks were left to copy", kh1_gsmem_lz_blocks - lz0 > 1000);
    CHECK("and copied when read", kh1_gsmem_lz_copied - lc0 > 100);
    CHECK("with the kept pool started again", kh1_gsmem_kb_resets > r0 + (small ? 20 : 0));
    printf("gsfast_test: kblazy: %u kept blocks left to copy, %u copied when read, %u pool resets\n",
           kh1_gsmem_lz_blocks - lz0, kh1_gsmem_lz_copied - lc0, kh1_gsmem_kb_resets - r0);
}

/* 2026-11-10 (stage 4, gsmem.c texsrc): uploads bound to their source.  The same random ops as lz_test's (slots that
 * share pages, mostly at 0, 0 so their textures are a binding; draws, pixel writes and reads, block reads, CLUT loads,
 * raw words, signatures, frame copies, rectangle decodes), each upload from a source that never changes once given (a
 * new byte makes a new source, gifref's rule): texsrc 0, 1 and 2 give the same answers at every read and the same
 * pixels, marks and targets (stamps moved are left out for 1: a binding moves them whether or not a byte changed;
 * 2 must match 0 exactly).  Every texture a binding answers decodes from its source to what GS memory then reads */
static u8 sp_pool[192][128 * 64 * 4] __attribute__((aligned(16)));
static int up_m(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h, const u8 *b, u32 bytes) {
    u32 done = 0, buf[64];
    int note;
    kh1_gsmem_trxdir(0, 0, psm << 24 | bw << 16 | bp, 0, x | y << 16, w, h);
    if (kh1_gsmem_texsrc == 1 && kh1_gsmem_image_src(b, bytes)) return 2;
    note = kh1_gsmem_texsrc == 2 && kh1_gsmem_src_note(b, bytes);
    if (!kh1_gsmem_image_same(b, bytes)) {
        while (done < bytes) {
            u32 k = bytes - done < sizeof buf ? bytes - done : sizeof buf, i;
            for (i = 0; i < (k + 3) / 4; i++) buf[i] = 0;
            memcpy(buf, b + done, k);
            kh1_gsmem_image(buf, (k + 3) / 4);
            done += k;
        }
        kh1_gsmem_image_kept(b, bytes);
    }
    if (note) kh1_gsmem_src_after(b, bytes);
    return 0;
}
static u32 lg2(u32 v) { u32 n = 0; while (1u << n < v) n++; return n; }

/* 2026-11-15 (docs/target-uploads.md "Stamps"; gsmem.c blk_id): the frame copy's block ids against the copy's bytes.
 * Random uploads of a few buffers' bytes (whole blocks and not; plain, through kh1_gsmem_image_same, and bound to
 * their source with texsrc), local copies (whole blocks and not), pixel writes and resets, a frame copy every few
 * ops; after each copy every block is read from it, and a block with the id it had at the copy before must hold the
 * bytes it had then.  Both must happen often: ids that stay (of each kind) and ids that move.  srchash 0: the
 * bound blocks have no source key (a binding too large for the memo is the same): their id is the binding's store
 * number */
static void id_test(int srchash) {
    static const u32 ps[] = { KH1_PSMCT32, KH1_PSMT8, KH1_PSMT4, KH1_PSMCT24, KH1_PSMCT16 };
    static u32 was_id[16384][3], now[64];
    static u8 was[16384][256];
    u32 op, b, takes = 0, stay[4] = { 0, 0, 0, 0 }, moved = 0, bad = 0, r, sm = kh1_gsmem_texsrc, bs0, sh = kh1_gsmem_srchash;
    rs = 20261115;
    kh1_gsmem_srchash = srchash;
    kh1_gsmem_reset();
    kh1_gsmem_src_reset();
    kh1_gsmem_fast(1);
    kh1_gsmem_idchk = 1;
    bs0 = kh1_gsmem_idchk_bad;
    for (r = 0; r < 24; r++)
        for (b = 0; b < sizeof sp_pool[0]; b++) sp_pool[r][b] = (u8)R();
    memset(was_id, 0, sizeof was_id);
    for (op = 0; op < 6000; op++) {
        u32 c = R() % 16, j = R() % 5, psm = ps[j], bw = j == 2 ? 32 : j == 1 || j == 4 ? 16 : 8, bh = j == 1 || j == 2 ? 16 : 8;
        u32 whole = R() % 4 != 0, w = whole ? bw * (1 + R() % (128 / bw)) : 1 + R() % 128, h = whole ? bh * (1 + R() % (64 / bh)) : 1 + R() % 64;
        u32 x = whole ? bw * (R() % 4) : R() % 64, y = whole ? bh * (R() % 4) : R() % 32, bp = (R() % 6) * 0x40, tbw = 4;
        u32 n = psm == KH1_PSMT4 ? (w * h + 1) / 2 : w * h * (psm == KH1_PSMCT32 ? 4 : psm == KH1_PSMCT24 ? 3 : psm == KH1_PSMCT16 ? 2 : 1);
        const u8 *src = sp_pool[R() % 24];
        if (psm == KH1_PSMT4 && (w & 1)) w++, n = (w * h + 1) / 2;
        if (c < 4) up(1, psm, bp, tbw, x, y, w, h, src, n);
        else if (c < 6) up(0, psm, bp, tbw, x, y, w, h, src, n);
        else if (c < 10) {
            kh1_gsmem_texsrc = 1;
            up_m(psm, bp, tbw, x, y, w, h, src, n);
            kh1_gsmem_texsrc = sm;
        } else if (c < 12) /* a local copy between two of the buffers (the same one: overlapping) */
            kh1_gsmem_trxdir(2, (R() % 6) * 0x40 | tbw << 16 | psm << 24, bp | tbw << 16 | psm << 24,
                             (whole ? bw * (R() % 4) : R() % 64) | (whole ? bh * (R() % 4) : R() % 32) << 16, x | y << 16, w, h);
        else if (c < 14) {
            u32 k, cnt = 1 + R() % 8;
            for (k = 0; k < cnt; k++) {
                u32 px = R() % 256, py = R() % 96, v = kh1_gsmem_read_pixel(psm, bp, tbw, px, py);
                kh1_gsmem_write_pixel(psm, bp, tbw, px, py, R() & 1 ? v : R());
            }
        } else if (c == 14 && R() % 64 == 0) kh1_gsmem_reset();
        else if (c == 14) /* a source's bytes change under the same address: its sample moves (texsrc's trust) */
            ;
        if (R() % 3) continue;
        CHECK("the copy is taken", kh1_gsmem_snap_take() >= 0);
        takes++;
        for (b = 0; b < 16384; b++) {
            const u32 *id = kh1_gsmem_snap_id[b];
            int same_id = was_id[b][2] && id[0] == was_id[b][0] && id[1] == was_id[b][1] && id[2] == was_id[b][2];
            if (!id[2]) {
                bad++;
                continue;
            }
            if (same_id && b >= 0x200) { /* (never written: one read in eight) */
                if ((b ^ takes) & 7) continue;
            }
            kh1_gsmem_snap_read_block(b, now);
            if (same_id) {
                stay[id[2] & 3] += b < 0x200;
                if (memcmp(now, was[b], 256)) {
                    if (bad++ < 8) printf("gsfast_test: block %04x keeps its id (kind %u) with other bytes after op %u\n", b, id[2], op);
                }
            } else {
                moved++;
                memcpy(was[b], now, 256);
                was_id[b][0] = id[0]; was_id[b][1] = id[1]; was_id[b][2] = id[2];
            }
        }
    }
    fails += bad != 0;
    CHECK("frame copies are taken", takes > 1000);
    CHECK("ids of each kind stay over a copy", stay[1] > 10000 && (srchash ? stay[2] > 300 : !stay[2]) && stay[3] > 10000);
    CHECK("ids move", moved > 20000);
    CHECK("the take's own check finds nothing", kh1_gsmem_idchk_bad == bs0 && kh1_gsmem_idchk_n > 10000);
    printf("gsfast_test: ids (srchash=%d): %u copies, ids kept by a written block: hash %u, source key %u, store number %u; moved %u; %u bad; "
           "the take's check: %u blocks, %u bad\n", srchash, takes, stay[1], stay[2], stay[3], moved, bad, kh1_gsmem_idchk_n,
           kh1_gsmem_idchk_bad - bs0);
    kh1_gsmem_idchk = 0;
    kh1_gsmem_srchash = (int)sh;
}
/* stage 4 part 2: run under each snapsrc (the frame copy's notes, read back by snap_read_block / _rect) */
static void src_test_one(void);
static void src_test(void) {
    u32 sv, p0, c0, u0;
    for (sv = 0; sv < 3; sv++) {
        u0 = kh1_gsmem_src_undrawn;
        p0 = kh1_gsmem_snp_put;
        c0 = kh1_gsmem_snp_checked;
        kh1_gsmem_snapsrc = (int)sv;
        src_test_one();
        if (sv == 1) CHECK("snapsrc: frame copy notes were decoded by readers", kh1_gsmem_snp_put - p0 > 50);
        if (sv == 2) CHECK("snapsrc: check mode compared blocks", kh1_gsmem_snp_checked - c0 > 50);
        if (sv == 1) CHECK("snapsrc: bindings kept over draw marks", kh1_gsmem_src_undrawn - u0 > 5);
        printf("gsfast_test: snapsrc %u: %u notes decoded by readers, %u checked, %u bindings kept over draw marks\n", sv,
               kh1_gsmem_snp_put - p0, kh1_gsmem_snp_checked - c0, kh1_gsmem_src_undrawn - u0);
    }
    CHECK("snapsrc: check mode found no difference", kh1_gsmem_snp_bad == 0);
    kh1_gsmem_snapsrc = 1;
    { /* stage 4 finish (clutsrc): CLUT loads over waiting blocks compared from the source (the runs above, clutsrc=1),
       * then once more in check mode */
        extern int kh1_gsmem_clutsrc;
        extern u32 kh1_gsmem_clutsrc_n, kh1_gsmem_clutsrc_same, kh1_gsmem_clutsrc_bad;
        u32 n0 = kh1_gsmem_clutsrc_n, s0 = kh1_gsmem_clutsrc_same;
        CHECK("clutsrc: CLUT loads compared with their source, the same kept", kh1_gsmem_clutsrc_n > 20 && kh1_gsmem_clutsrc_same > 10);
        kh1_gsmem_clutsrc = 2;
        src_test_one();
        kh1_gsmem_clutsrc = 1;
        CHECK("clutsrc=2: the source's blocks as stored", kh1_gsmem_clutsrc_n > n0 && kh1_gsmem_clutsrc_bad == 0);
        printf("gsfast_test: clutsrc: %u CLUT loads compared from a source, %u the same; check mode %u, %u differ\n", n0, s0,
               kh1_gsmem_clutsrc_n - n0, kh1_gsmem_clutsrc_bad);
    }
    { /* #327 (clutnostore): the missed CLUT loads above read from their blocks' sources (their palettes hashed into the
       * texsrc runs' state, compared with texsrc=0's), then once more in check mode (read both ways) and once with it off */
        extern int kh1_gsmem_clutnostore;
        extern u32 kh1_gsmem_clutnostore_n, kh1_gsmem_clutnostore_bad, kh1_gsmem_clut_stores;
        u32 n0 = kh1_gsmem_clutnostore_n, st0, st1, n1;
        CHECK("clutnostore: CLUT loads read from their sources", n0 > 10);
        kh1_gsmem_clutnostore = 2;
        src_test_one();
        n1 = kh1_gsmem_clutnostore_n;
        kh1_gsmem_clutnostore = 1;
        CHECK("clutnostore=2: the entries as the stored blocks give them", n1 > n0 && kh1_gsmem_clutnostore_bad == 0);
        st0 = kh1_gsmem_clut_stores;
        src_test_one();
        st0 = kh1_gsmem_clut_stores - st0;
        kh1_gsmem_clutnostore = 0;
        st1 = kh1_gsmem_clut_stores;
        src_test_one();
        st1 = kh1_gsmem_clut_stores - st1;
        kh1_gsmem_clutnostore = 1;
        CHECK("clutnostore: fewer blocks stored by CLUT loads than with it off", st0 < st1);
        printf("gsfast_test: clutnostore: %u CLUT loads from their sources, check mode %u, %u differ; blocks stored by CLUT "
               "loads a pass %u (off: %u)\n", n0, n1 - n0, kh1_gsmem_clutnostore_bad, st0, st1);
    }
}
static void src_test_one(void) {
    static const u32 tps[] = { KH1_PSMCT32, KH1_PSMZ32, KH1_PSMT8, KH1_PSMT4 };
    static u32 raw[3][64 * 1024], ta[128 * 128], tb[128 * 128];
    u32 run, op, b0 = kh1_gsmem_src_binds, st0 = kh1_gsmem_src_stored, rp0 = kh1_gsmem_src_repeats, tex_seen = 0;
    u32 chk_seen = 0, bad = 0, view_seen = 0, sprites_drawn = 0, multi_seen = 0, keybad = 0, kt_n = 0;
    static u32 kt[256][6];
    extern u32 kh1_gsmem_src_multi;
    u32 gr_n = 0, gr_bad = 0, gb_n = 0, gb_bad = 0, ga_n = 0, ga_bad = 0;
    for (run = 0; run < 12; run++) {
        u32 hv[3][300], k, sl[3][7], cs[300];
        for (k = 0; k < 3; k++) { /* psm, bp, bw, x, y, w, h: slots 0 and 1 share pages in most runs */
            sl[k][0] = tps[R() % 4]; sl[k][1] = k == 1 && run % 3 ? sl[0][1] : (R() % 0x3000) & ~31u; sl[k][2] = 4;
            sl[k][3] = R() % 4 ? 0 : 64; sl[k][4] = 0; sl[k][5] = 64 << R() % 2; sl[k][6] = 32 << R() % 2;
            if (k == 1 && sl[1][1] == sl[0][1] && sl[0][3] == 0) sl[1][4] = 64; /* below slot 0 in the same pages */
            if (k == 2) { sl[k][0] = KH1_PSMCT32; sl[k][5] = sl[k][6] = 16; sl[k][3] = 0; } /* a CLUT */
        }
        for (k = 0; k < 3; k++) {
            u32 j, n, cur[40], next = 40;
            rs = run * 7368787u + 11;
            kt_n = 0; /* (stage 4 finish: keys are this run's: a buffer given again may bring other bytes) */
            kh1_gsmem_texsrc = (int)k;
            kh1_gsmem_reset();
            kh1_gsmem_fast(1);
            kh1_gsmem_flat(1);
            memset(stamp_was, 0, sizeof stamp_was);
            sh_nostamp = 1;
            state_hash();
            for (j = 0; j < 40; j++) {
                cur[j] = j;
                for (n = 0; n < sizeof sp_pool[j]; n++) sp_pool[j][n] = (u8)R();
            }
            for (op = 0; op < 300; op++) {
                u32 c = R() % 21, j = R() % 40, h = 0, *q = sl[j % 3 == 2 ? 2 : j & 1], psm = q[0];
                u32 nb = psm == KH1_PSMT4 ? q[5] * q[6] / 2 : psm == KH1_PSMT8 ? q[5] * q[6] : q[5] * q[6] * 4;
                u32 lo = q[1] | q[2] << 14 | q[0] << 20 | lg2(q[5]) << 26 | (lg2(q[6]) & 3) << 30, hi = lg2(q[6]) >> 2;
                if (c < 9) {
                    if (c < 7) j = (j & 7) | (j % 3 == 2 ? 2 : 0);
                    up_m(psm, q[1], q[2], q[3], q[4], q[5], q[6], sp_pool[cur[j]], nb);
                } else if (c < 10 && op % 2 == 0) { /* a stream through slot j & 1: A, B, A, ... */
                    q = sl[j & 1];
                    psm = q[0];
                    nb = psm == KH1_PSMT4 ? q[5] * q[6] / 2 : psm == KH1_PSMT8 ? q[5] * q[6] : q[5] * q[6] * 4;
                    for (n = 0; n < 12; n++) up_m(psm, q[1], q[2], q[3], q[4], q[5], q[6], sp_pool[cur[(n + op) % 40]], nb);
                } else if (c < 10) {
                    h = kh1_gsmem_read_pixel(psm, q[1], q[2], q[3], q[4]);
                } else if (c < 11)
                    kh1_gsmem_draw((q[1] >> 5) | q[2] << 16 | (R() % 2 ? 1u : 0) << 24, 0, (sl[R() % 2][1] >> 5) | 1u << 24,
                                   0, (R() % 256) << 16, (R() % 128) << 16, R() % 2 ? 0x10000 : 0);
                else if (c < 12) kh1_gsmem_write_pixel(psm, q[1], q[2], q[3] + R() % q[5], q[4] + R() % q[6], R());
                else if (c < 13) { /* new bytes for its next upload: a new source (the old one stays as it was) */
                    u32 f = next < 192 ? next++ : 40 + R() % 152, g = R() % nb;
                    if (k && f >= 40 && next >= 192) /* (a buffer given again: what waits in it stored first) */
                        kh1_gsmem_src_forget(sp_pool[f], sizeof sp_pool[f], 0), kt_n = 0;
                    if (f != cur[j]) {
                        memcpy(sp_pool[f], sp_pool[cur[j]], sizeof sp_pool[f]);
                        cur[j] = f;
                    }
                    sp_pool[f][g] ^= (u8)(1 + R() % 255);
                } else if (c < 14) h = kh1_gsmem_read_pixel(psm, q[1], q[2], q[3] + R() % q[5], q[4] + R() % q[6]);
                else if (c < 15) {
                    u32 w[64], i;
                    kh1_gsmem_read_block(q[1] + R() % 64, w);
                    for (i = 0; i < 64; i++) h = (h ^ w[i]) * 16777619u;
                } else if (c < 16) {
                    u32 pal[256], i, cl = KH1_PSMT8 << 20 | 4u << 26 | 4u << 30, ch = 1u << 29 | sl[2][1] << 5;
                    kh1_gsmem_tex0(cl, ch);
                    n = (u32)kh1_gsmem_clut(cl, ch & ~(7u << 29), 0, 0, pal);
                    for (i = 0; i < n; i++) h = (h ^ pal[i]) * 16777619u;
                } else if (c < 17) {
                    u32 i;
                    n = kh1_gsmem_tex_raw(lo, hi, raw[k], 64 * 1024);
                    for (i = 0; i < n; i++) h = (h ^ raw[k][i]) * 16777619u;
                    h ^= (u32)kh1_gsmem_tex_raw_same(lo, hi, raw[k], n) << 31;
                } else if (c < 18) {
                    u32 sg[2] = { 0, 0 };
                    if (kh1_gsmem_tex_sig(lo, hi, sg)) h = (h ^ sg[0] ^ sg[1] * 3) * 16777619u;
                } else if (c < 19) {
                    kh1_gsmem_snap_take();
                    { /* #328 (vitagl.c gsreadsrc): the copy's readers answered from its notes' sources, before any
                       * reader below decodes a note: the same texels and words as the copy then gives */
                        u32 bb = q[1] + R() % 64, wb[64], wc[64];
                        memset(ta, 0, sizeof ta);
                        if (!kh1_gsmem_snap_src_rect(psm, q[1], q[2], q[3], q[4], q[5], q[6], ta, q[5])) {
                            memset(tb, 0, sizeof tb);
                            kh1_gsmem_snap_read_rect(psm, q[1], q[2], q[3], q[4], q[5], q[6], tb, q[5]);
                            gr_n++;
                            if (memcmp(ta, tb, q[5] * q[6] * 4) && gr_bad++ < 4)
                                printf("gsfast_test: gsreadsrc: run %u op %u: psm %x rectangle from its notes differs\n", run,
                                       op, psm);
                        }
                        { /* 2026-12-10 (srcany): the same blocks read in another PSM, anywhere in them */
                            static const u32 ps[4] = { KH1_PSMCT32, KH1_PSMT8, KH1_PSMT4, KH1_PSMCT16 };
                            u32 p2 = ps[R() % 4], bw2 = q[2] < 2 ? 2 : q[2] & ~1u, x2 = R() % 40, y2 = R() % 40,
                                w2 = 1 + R() % 64, h2 = 1 + R() % 64;
                            memset(ta, 0, sizeof ta);
                            if (p2 != psm && !kh1_gsmem_snap_src_rect(p2, q[1], bw2, x2, y2, w2, h2, ta, w2)) {
                                memset(tb, 0, sizeof tb);
                                kh1_gsmem_snap_read_rect(p2, q[1], bw2, x2, y2, w2, h2, tb, w2);
                                ga_n++;
                                if (memcmp(ta, tb, w2 * h2 * 4) && ga_bad++ < 4)
                                    printf("gsfast_test: srcany: run %u op %u: psm %x read as %x at %u,%u %ux%u differs\n",
                                           run, op, psm, p2, x2, y2, w2, h2);
                            }
                        }
                        if (kh1_gsmem_snap_src_block(bb, wb)) {
                            kh1_gsmem_snap_read_block(bb, wc);
                            gb_n++;
                            gb_bad += memcmp(wb, wc, 256) != 0;
                        }
                    }
                    kh1_gsmem_snap_read_block(q[1] + R() % 64, raw[k]);
                    for (n = 0; n < 64; n++) h = (h ^ raw[k][n]) * 16777619u;
                    if (R() % 2) { /* (stage 4 part 2: a rectangle from the copy, its notes decoded) */
                        memset(tb, 0, sizeof tb);
                        if (!kh1_gsmem_snap_read_rect(psm, q[1], q[2], q[3], q[4], q[5], q[6], tb, q[5]))
                            for (n = 0; n < q[5] * q[6]; n++) h = (h ^ tb[n]) * 16777619u;
                    }
                } else if (c == 19 && R() % 2) { /* stage 4 part 2: another PSM's view of the slot's blocks */
                    static const u32 vp[3] = { KH1_PSMCT32, KH1_PSMT8, KH1_PSMT4 };
                    u32 key[3], vpsm = vp[R() % 3], tw = 3 + R() % 4, th = 3 + R() % 4, vbw = q[2] >> (R() % 2);
                    u32 vlo = q[1] | (vbw ? vbw : 1) << 14 | vpsm << 20 | tw << 26 | (th & 3) << 30, vhi = th >> 2, src = 0;
                    u32 m0 = kh1_gsmem_src_multi, kind = kh1_gsmem_tex_src(vlo, vhi, key);
                    if (kind && !kh1_gsmem_tex_src_read(vlo, vhi, ta)) {
                        src = 1;
                        if (k == 1) view_seen++;
                        if (k == 1 && kh1_gsmem_src_multi != m0) multi_seen++;
                    }
                    memset(tb, 0, sizeof tb);
                    if (!kh1_gsmem_read_rect(vpsm, q[1], vbw ? vbw : 1, 0, 0, 1u << tw, 1u << th, tb, 1u << tw)) {
                        u32 th0 = 2166136261u, e;
                        for (n = 0; n < (1u << tw << th); n++) h = (h ^ tb[n]) * 16777619u;
                        for (n = 0; n < (1u << tw << th); n++) th0 = (th0 ^ tb[n]) * 16777619u;
                        /* stage 4 finish: a source key (a view's, one binding or several) names the texels: the same key
                         * with the same TEX0 again must give the same ones (the cache answers from it) */
                        for (e = 0; kind && e < kt_n; e++)
                            if (kt[e][0] == key[0] && kt[e][1] == key[1] && kt[e][2] == key[2] && kt[e][3] == vlo &&
                                kt[e][4] == vhi) {
                                if (kt[e][5] != th0 && keybad++ < 4)
                                    printf("gsfast_test: texsrc %u: run %u op %u: TEX0 %08x %08x: a source key named other texels\n",
                                           k, run, op, vlo, vhi);
                                break;
                            }
                        if (kind && e == kt_n && kt_n < 256) {
                            kt[kt_n][0] = key[0]; kt[kt_n][1] = key[1]; kt[kt_n][2] = key[2];
                            kt[kt_n][3] = vlo; kt[kt_n][4] = vhi; kt[kt_n][5] = th0;
                            kt_n++;
                        }
                        if (src && memcmp(ta, tb, (1u << tw << th) * 4)) {
                            if (bad++ < 4) printf("gsfast_test: texsrc %u: run %u op %u: view TEX0 %08x %08x: the source's texels differ from GS memory's\n", k, run, op, vlo, vhi);
                        }
                    }
                } else if (c == 20 && R() % 2) { /* stage 4 part 2: a sprite from one slot's texture into another's
                                                  * pages (it stores only its rectangles' waiting blocks) */
                    KH1GsSprite sp;
                    u32 *o = q, *tq = sl[(j + 1) % 3], fl = R() % 2; /* (into q's blocks, from another slot's) */
                    make(&sp, (int)(R() % 2));
                    sp.tex0_lo = tq[1] | tq[2] << 14 | tq[0] << 20 | (3 + R() % 4) << 26 | (R() % 4) << 30;
                    sp.tex0_hi = (sp.tex0_hi & ~3u) | 1;
                    sp.frame_lo = (o[1] >> 5 & 0x1FF) | o[2] << 16 | (R() % 2 ? KH1_PSMCT24 : KH1_PSMCT32) << 24;
                    sp.prim = 0x116;
                    sp.frame_hi = 0;
                    sp.test_lo = 0x30000;
                    sp.tests = 0;
                    sp.tex1_lo = 0;
                    sp.clamp_lo = 0;
                    sp.quad = R() % 2;
                    sp.xyoffset_lo = sp.xyoffset_hi = 0;
                    sp.scissor_lo = 0x01FF0000;
                    sp.scissor_hi = 0x01BF0000;
                    sp.xy[0] = (R() % 128 * 16) | (R() % 64 * 16) << 16;
                    sp.xy[1] = sp.xy[0] + ((8 + R() % 56) * 16 | (8 + R() % 56) * 16 << 16);
                    sp.uv[0] = 0;
                    sp.uv[1] = (R() % 64 * 16) | (R() % 64 * 16) << 16;
                    h = (u32)(fl ? kh1_gsmem_flat_sprite(&sp) : kh1_gsmem_sprite(&sp)) | fl << 4;
                    if (k == 1) sprites_drawn += h & 1;
                } else { /* the slot's texture: from its source when a binding is it, then GS memory's decode */
                    u32 key[3], w = q[5], hh = q[6], src = 0;
                    if (kh1_gsmem_tex_src(lo, hi, key) && !kh1_gsmem_tex_src_read(lo, hi, ta)) {
                        src = 1;
                        if (k == 1) tex_seen++;
                        else chk_seen++;
                    }
                    memset(tb, 0, sizeof tb);
                    if (!kh1_gsmem_read_rect(psm, q[1], q[2], 0, 0, w, hh, tb, w)) {
                        for (n = 0; n < w * hh; n++) h = (h ^ tb[n]) * 16777619u;
                        if (src && memcmp(ta, tb, w * hh * 4)) {
                            if (bad++ < 4) printf("gsfast_test: texsrc %u: run %u op %u: TEX0 %08x %08x: the source's texels differ from GS memory's\n", k, run, op, lo, hi);
                        }
                    }
                }
                if (op % 10 == 9 || op == 299) h ^= state_hash();
                hv[k][op] = h;
                cs[op] = c | psm << 8;
            }
        }
        sh_nostamp = 0;
        kh1_gsmem_texsrc = 1;
        for (k = 1; k < 3; k++)
            for (op = 0; op < 300; op++)
                if (hv[0][op] != hv[k][op]) {
                    printf("gsfast_test: texsrc %u: run %u differs after op %u (op kind %u, psm %x)\n", k, run, op,
                           cs[op] & 255, cs[op] >> 8);
                    fails++;
                    break;
                }
    }
    CHECK("texsrc: every texture from a source decodes as GS memory does", bad == 0);
    CHECK("texsrc: uploads were bound", kh1_gsmem_src_binds - b0 > 500);
    CHECK("texsrc: and stored from their source when read", kh1_gsmem_src_stored - st0 > 500);
    CHECK("texsrc: textures were a binding", tex_seen > 20 && chk_seen > 20);
    if (kh1_gsmem_snapsrc == 1) CHECK("texsrc: other PSMs' views were decoded from a source", view_seen > 8);
    CHECK("texsrc: a source key never named other texels", keybad == 0);
    printf("gsfast_test: texmulti: %u views over several bindings\n", multi_seen);
    CHECK("texsrc: sprites drawn over waiting blocks", sprites_drawn > 20);
    if (kh1_gsmem_snapsrc == 1) {
        CHECK("gsreadsrc: rectangles and blocks answered from the copy's notes", gr_n > 4 && gb_n > 4);
        CHECK("gsreadsrc: the same texels and words as the copy's", gr_bad == 0 && gb_bad == 0);
        if (kh1_gsmem_srcany) {
            CHECK("srcany: rectangles in other PSMs answered from the notes", ga_n > 4);
            CHECK("srcany: the same texels as the copy's", ga_bad == 0);
        }
    }
    printf("gsfast_test: srcany=%d: %u rectangles in another PSM from notes (%u differ)\n", kh1_gsmem_srcany, ga_n, ga_bad);
    printf("gsfast_test: gsreadsrc: %u rectangles from notes (%u differ), %u blocks (%u differ)\n", gr_n, gr_bad, gb_n,
           gb_bad);
    printf("gsfast_test: texsrc: %u views decoded from a source, %u sprites drawn\n", view_seen, sprites_drawn);
    printf("gsfast_test: texsrc: %u uploads bound (%u the same again), %u blocks stored from a source, %u / %u textures "
           "from a source (1 / 2)\n", kh1_gsmem_src_binds - b0, kh1_gsmem_src_repeats - rp0, kh1_gsmem_src_stored - st0,
           tex_seen, chk_seen);
}

/* stage 4 finish (gsmem.c texmulti): a CT32 texture 64 x 64 over two uploads of 64 x 32 (a page each), so over two
 * bindings: keyed as one (kh1_gsmem_tex_src 2) only while every block waits, its texels as GS memory then reads them,
 * the same key for the same sources again, another key when a half comes from another source or when the bindings'
 * order leaves other blocks in each */
extern int kh1_gsmem_texkept;
extern u32 kh1_gsmem_tk_n;
static void multi_test(void) {
    extern int kh1_gsmem_texmulti;
    extern u32 kh1_gsmem_src_multi;
    static u32 ta[64 * 64], tb[64 * 64];
    const u32 bp = 0x1000, lo = bp | 1u << 14 | KH1_PSMCT32 << 20 | 6u << 26 | (6u & 3) << 30, hi = 6u >> 2;
    u32 k1[3], k2[3], k3[3], k4[3], m0, n;
    kh1_gsmem_texsrc = 1;
    kh1_gsmem_snapsrc = 1;
    kh1_gsmem_texmulti = 1;
    kh1_gsmem_reset();
    kh1_gsmem_fast(1);
    for (n = 0; n < 4 * 32 * 64 * 4; n++) sp_pool[n / (32 * 64 * 4)][n % (32 * 64 * 4)] ^= (u8)(n * 7 + 1);
#define HALVES(a, b) (up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 32, sp_pool[a], 64 * 32 * 4), \
                      up_m(KH1_PSMCT32, bp, 1, 0, 32, 64, 32, sp_pool[b], 64 * 32 * 4))
    HALVES(0, 1);
    m0 = kh1_gsmem_src_multi;
    CHECK("texmulti: a texture over two bindings keyed", kh1_gsmem_tex_src(lo, hi, k1) == 2 && kh1_gsmem_src_multi == m0 + 1);
    CHECK("texmulti: read from its sources", kh1_gsmem_tex_src_read(lo, hi, ta) == 0);
    kh1_gsmem_read_rect(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, tb, 64);
    CHECK("texmulti: its texels as GS memory's", memcmp(ta, tb, sizeof ta) == 0);
    kh1_gsmem_texkept = 0; /* (#419: texkept keeps a stored block's identity; kept_test) */
    CHECK("texmulti: not keyed once its blocks were stored", kh1_gsmem_tex_src(lo, hi, k2) == 0);
    kh1_gsmem_texkept = 1;
    HALVES(0, 1);
    CHECK("texmulti: the same sources again, the same key", kh1_gsmem_tex_src(lo, hi, k2) == 2 && !memcmp(k1, k2, sizeof k1));
    HALVES(2, 1);
    CHECK("texmulti: another source for a half, another key", kh1_gsmem_tex_src(lo, hi, k3) == 2 && memcmp(k1, k3, sizeof k1));
    up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, sp_pool[3], 64 * 64 * 4); /* the whole, then the top half again */
    up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 32, sp_pool[0], 64 * 32 * 4);
    CHECK("texmulti: an upload's blocks under another, keyed by what is left", kh1_gsmem_tex_src(lo, hi, k4) == 2 &&
          memcmp(k4, k1, sizeof k1) && memcmp(k4, k3, sizeof k1));
    CHECK("texmulti: and read as GS memory then reads it", kh1_gsmem_tex_src_read(lo, hi, ta) == 0 &&
          (kh1_gsmem_read_rect(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, tb, 64), !memcmp(ta, tb, sizeof ta)));
    kh1_gsmem_texmulti = 0;
    HALVES(0, 1);
    CHECK("texmulti=0: not keyed", kh1_gsmem_tex_src(lo, hi, k2) == 0);
    kh1_gsmem_texmulti = 1;
#undef HALVES
}

/* #419 (gsmem.c texkept): a texture over two bindings keeps its key once its blocks were stored from their sources
 * (read back), its texels as GS memory's; a store that changes a block's bytes ends that block's identity; a texture
 * over blocks never written since the reset is keyed; texkept=0 keys neither */
static void kept_test(void) {
    extern int kh1_gsmem_texmulti;
    static u32 ta[64 * 64], tb[64 * 64];
    const u32 bp = 0x1000, lo = bp | 1u << 14 | KH1_PSMCT32 << 20 | 6u << 26 | (6u & 3) << 30, hi = 6u >> 2;
    const u32 lz = 0x2000 | 1u << 14 | KH1_PSMCT32 << 20 | 6u << 26 | (6u & 3) << 30;
    u32 k1[3], k2[3], k3[3], n0;
    kh1_gsmem_texsrc = 1;
    kh1_gsmem_snapsrc = 1;
    kh1_gsmem_texmulti = 1;
    kh1_gsmem_texkept = 1;
    kh1_gsmem_reset();
    kh1_gsmem_fast(1);
    up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 32, sp_pool[0], 64 * 32 * 4);
    up_m(KH1_PSMCT32, bp, 1, 0, 32, 64, 32, sp_pool[1], 64 * 32 * 4);
    CHECK("texkept: keyed while its blocks wait", kh1_gsmem_tex_src(lo, hi, k1) == 2);
    kh1_gsmem_read_rect(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, tb, 64); /* (stores every block from its source) */
    n0 = kh1_gsmem_tk_n;
    CHECK("texkept: the same key once its blocks were stored", kh1_gsmem_tex_src(lo, hi, k2) == 2 &&
          !memcmp(k1, k2, sizeof k1) && kh1_gsmem_tk_n == n0 + 1);
    CHECK("texkept: read as GS memory reads it", kh1_gsmem_tex_src_read(lo, hi, ta) == 0 && !memcmp(ta, tb, sizeof ta));
    kh1_gsmem_write_pixel(KH1_PSMCT32, bp, 1, 5, 40, tb[40 * 64 + 5]); /* (the same bits: nothing changed) */
    CHECK("texkept: the same bits stored again keep the key", kh1_gsmem_tex_src(lo, hi, k2) == 2 && !memcmp(k1, k2, sizeof k1));
    kh1_gsmem_write_pixel(KH1_PSMCT32, bp, 1, 5, 40, ~tb[40 * 64 + 5]);
    CHECK("texkept: a changed block ends the key", kh1_gsmem_tex_src(lo, hi, k2) == 0);
    CHECK("texkept: never written blocks keyed", kh1_gsmem_tex_src(lz, hi, k3) == 2);
    kh1_gsmem_texkept = 0;
    CHECK("texkept=0: never written blocks not keyed", kh1_gsmem_tex_src(lz, hi, k3) == 0);
    up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 32, sp_pool[0], 64 * 32 * 4);
    up_m(KH1_PSMCT32, bp, 1, 0, 32, 64, 32, sp_pool[1], 64 * 32 * 4);
    kh1_gsmem_read_rect(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, tb, 64);
    CHECK("texkept=0: not keyed once its blocks were stored", kh1_gsmem_tex_src(lo, hi, k2) == 0);
    kh1_gsmem_texkept = 1;
}

/* #327 (gsmem.c srcrect): two rectangles of one base (a CT32 64 x 64 texture's halves) uploaded in turn from the same
 * sources, as ldsrc's small loads fill Traverse Town's event texture piece by piece: with srcrect=1 the second round
 * binds nothing (each half finds its own binding again, the base's newest being the other half's) and the texture's
 * version stays; srcrect=0 binds both halves again.  The texels read as GS memory's either way */
static void srcrect_test(void) {
    extern int kh1_gsmem_srcrect, kh1_gsmem_texmulti;
    extern u32 kh1_gsmem_srcrect_repeats;
    static u32 ta[64 * 64], tb[64 * 64];
    const u32 bp = 0x1000, lo = bp | 1u << 14 | KH1_PSMCT32 << 20 | 6u << 26 | (6u & 3) << 30, hi = 6u >> 2;
    u32 n, on;
    int was = kh1_gsmem_srcback;
    kh1_gsmem_srcback = 0; /* (#448: srcback takes the halves back where srcrect=0 binds them again) */
    for (on = 0; on < 2; on++) {
        u32 b0, r0, rr0, v0;
        kh1_gsmem_srcrect = (int)(1 - on);
        kh1_gsmem_texsrc = 1;
        kh1_gsmem_snapsrc = 1;
        kh1_gsmem_texmulti = 1;
        kh1_gsmem_reset();
        kh1_gsmem_src_reset();
        kh1_gsmem_fast(1);
        for (n = 0; n < 2 * 32 * 64 * 4; n++) sp_pool[n / (32 * 64 * 4)][n % (32 * 64 * 4)] = (u8)(n * 11 + 5);
#define HALVES() (up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 32, sp_pool[0], 64 * 32 * 4), \
                  up_m(KH1_PSMCT32, bp, 1, 0, 32, 64, 32, sp_pool[1], 64 * 32 * 4))
        HALVES();
        b0 = kh1_gsmem_src_binds;
        r0 = kh1_gsmem_src_repeats;
        rr0 = kh1_gsmem_srcrect_repeats;
        v0 = kh1_gsmem_tex_ver(lo, hi);
        HALVES();
        if (!on) {
            CHECK("srcrect: both halves again bind nothing", kh1_gsmem_src_binds == b0 && kh1_gsmem_src_repeats == r0 + 2);
            CHECK("srcrect: the first half found by its rectangle", kh1_gsmem_srcrect_repeats == rr0 + 1);
            CHECK("srcrect: the texture's version stays", kh1_gsmem_tex_ver(lo, hi) == v0);
        } else {
            CHECK("srcrect=0: both halves bound again", kh1_gsmem_src_binds == b0 + 2 && kh1_gsmem_srcrect_repeats == rr0);
        }
        CHECK("srcrect: read from its sources", kh1_gsmem_tex_src_read(lo, hi, ta) == 0);
        kh1_gsmem_read_rect(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, tb, 64);
        CHECK("srcrect: its texels as GS memory's", memcmp(ta, tb, sizeof ta) == 0);
#undef HALVES
    }
    kh1_gsmem_srcrect = 1;
    kh1_gsmem_srcback = was;
}

/* #448 (gsmem.c srcback): three kept copies (a generation each) loaded in turn into one rectangle, as the effects fill their
 * shared slots: with srcback=1 the rounds after the first bind nothing new, each load takes its copy's binding back,
 * srcback=0 binds each again.  The texels and the texture's key are the same either way; a copy given up takes its
 * bindings with it (none found after), and the check mode finds nothing */
static void srcback_test(void) {
    static u32 ta[64 * 64], tb[64 * 64], keys[2][12][3];
    const u32 bp = 0x1000, lo = bp | 1u << 14 | KH1_PSMCT32 << 20 | 6u << 26 | (6u & 3) << 30, hi = 6u >> 2;
    u32 mode, n, c, b0, k0, f0;
    int was = kh1_gsmem_srcback;
    kh1_gsmem_texsrc = kh1_gsmem_snapsrc = 1;
    for (n = 0; n < 3; n++)
        for (c = 0; c < 64 * 64 * 4; c++) sp_pool[n][c] = (u8)(c * (n * 2 + 3) + (c >> 8) * 7 + n);
    for (mode = 0; mode < 3; mode++) {
        kh1_gsmem_reset();
        kh1_gsmem_fast(1);
        kh1_gsmem_srcback = (int)mode;
        memset(kh1_gsmem_src_back, 0, sizeof kh1_gsmem_src_back);
        b0 = kh1_gsmem_src_binds;
        for (n = 0; n < 12; n++) {
            kh1_gsmem_src_tag = 100 + n % 3;
            up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, sp_pool[n % 3], 64 * 64 * 4);
            kh1_gsmem_src_tag = 0;
            memset(keys[mode != 0][n], 0, sizeof keys[0][n]);
            CHECK("srcback: the texture keyed by its source", kh1_gsmem_tex_src(lo, hi, keys[mode != 0][n]) != 0);
            if (mode) CHECK("srcback: the key as srcback=0's", !memcmp(keys[0][n], keys[1][n], sizeof keys[0][n]));
            CHECK("srcback: read from its source", kh1_gsmem_tex_src_read(lo, hi, ta) == 0);
            if (n % 4 == 3) { /* (now and then stored, so a binding is taken back after its blocks were) */
                kh1_gsmem_read_rect(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, tb, 64);
                CHECK("srcback: its texels as GS memory's", memcmp(ta, tb, sizeof ta) == 0);
                CHECK("srcback: the copy's bytes", memcmp(tb, sp_pool[n % 3], sizeof tb) == 0);
            }
        }
        CHECK("srcback: bindings made", kh1_gsmem_src_binds - b0 == (mode ? 3u : 12u));
        CHECK("srcback: bindings taken back", kh1_gsmem_src_back[0] == (mode ? 9u : 0u));
        CHECK("srcback: the check mode finds nothing", kh1_gsmem_src_back[3] == 0 && (kh1_gsmem_src_back[2] != 0) == (mode == 2));
        f0 = kh1_gsmem_src_forgot;
        kh1_gsmem_src_forget(sp_pool[2], 64 * 64 * 4, 0);
        CHECK("srcback: a copy given up", kh1_gsmem_src_forgot - f0 == (mode ? 1u : 4u) && !kh1_gsmem_src_back[3]);
        k0 = kh1_gsmem_src_binds;
        kh1_gsmem_src_tag = 102;
        up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, sp_pool[2], 64 * 64 * 4);
        kh1_gsmem_src_tag = 0;
        CHECK("srcback: its next load bound anew", kh1_gsmem_src_binds == k0 + 1);
    }
    /* the check mode sees a kept copy written under its binding */
    sp_pool[0][5] ^= 1;
    kh1_gsmem_src_tag = 100;
    up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, sp_pool[0], 64 * 64 * 4);
    kh1_gsmem_src_tag = 0;
    CHECK("srcback=2: a copy written in place is seen", kh1_gsmem_src_back[3] == 1);
    kh1_gsmem_srcback = was;
}

/* #448 attempt 2 (gsmem.c srcwait): a kept copy bound, left alone for some takes (its blocks stored for their age), then
 * sent again every take, as an effect that starts again: its blocks wait again and the frame copy notes them (the GPU
 * thread reads the source); srcwait=0 leaves every one to the copy.  The bytes read are the same, no version moves */
static void srcwait_test(void) {
    static u32 ta[64 * 64], tb[64 * 64];
    const u32 bp = 0x1000, lo = bp | 1u << 14 | KH1_PSMCT32 << 20 | 6u << 26 | (6u & 3) << 30, hi = 6u >> 2;
    u32 on, n, b, noted, w[64], st[2] = { 0, 0 };
    int was = kh1_gsmem_srcback, off = kh1_gsmem_snapoff;
    kh1_gsmem_texsrc = kh1_gsmem_snapsrc = 1;
    kh1_gsmem_snapoff = 0; /* (every page wanted) */
    for (n = 0; n < 64 * 64 * 4; n++) sp_pool[0][n] = (u8)(n * 5 + (n >> 8) * 3 + 1);
    for (on = 0; on < 3; on++) {
        kh1_gsmem_reset();
        kh1_gsmem_fast(1);
        kh1_gsmem_srcback = on == 2 ? 2 : 1;
        kh1_gsmem_srcwait = on != 0;
        memset(kh1_gsmem_src_wait, 0, sizeof kh1_gsmem_src_wait);
        memset(kh1_gsmem_src_back, 0, sizeof kh1_gsmem_src_back);
        for (n = 0; n < 9; n++) {
            if (n == 0 || n > 4) {
                kh1_gsmem_src_tag = 100;
                up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, sp_pool[0], 64 * 64 * 4);
                kh1_gsmem_src_tag = 0;
            }
            CHECK("srcwait: the copy is taken", kh1_gsmem_snap_take() >= 0);
            if (n == 4) st[0] = kh1_gsmem_snap_tex_stamp(lo, hi);
            for (b = noted = 0; b < 64; b++) noted += kh1_gsmem_snap_src_block(bp + b, w);
            if (n == 0) CHECK("srcwait: a new binding is noted", noted == 64);
            if (n == 4) CHECK("srcwait: its blocks stored for their age", noted == 0);
            if (n == 8) CHECK("srcwait: a repeated one's blocks noted again", noted == (on ? 64u : 0u));
        }
        st[1] = kh1_gsmem_snap_tex_stamp(lo, hi);
        CHECK("srcwait: the page's stamp stands", st[0] == st[1]);
        CHECK("srcwait: counted", kh1_gsmem_src_wait[2] == (on ? 64u : 0u) && !kh1_gsmem_src_wait[3] && !kh1_gsmem_src_back[3]);
        kh1_gsmem_snap_read_rect(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, ta, 64);
        CHECK("srcwait: the copy's bytes", !memcmp(ta, sp_pool[0], sizeof ta));
        kh1_gsmem_read_rect(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, ta, 64);
        CHECK("srcwait: GS memory's bytes", !memcmp(ta, sp_pool[0], sizeof ta));
        /* a worker's read each take finds the bytes in GS memory: the blocks stay waiting, none stored and put back */
        for (n = 0; n < 80; n++) {
            kh1_gsmem_read_rect(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, ta, 64);
            CHECK("srcwait: a worker's read", !memcmp(ta, sp_pool[0], sizeof ta));
            kh1_gsmem_read_block(bp + n % 64, w); /* (the CLUTs' read) */
            kh1_gsmem_read_rect(0x3F, bp, 1, 0, 0, 64, 64, tb, 64); /* (a format not known: every waiting block's flush) */
            kh1_gsmem_src_tag = 100;
            up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, sp_pool[0], 64 * 64 * 4);
            kh1_gsmem_src_tag = 0;
            kh1_gsmem_snap_take();
        }
        for (b = noted = 0; b < 64; b++) noted += kh1_gsmem_snap_src_block(bp + b, w);
        CHECK("srcwait: still noted after the reads", noted == (on ? 64u : 0u));
        /* the CLUTs' read alone, its bytes as the frame copy's note gives them */
        for (b = n = 0; b < 64; b++) {
            u32 v[64];
            kh1_gsmem_read_block(bp + b, w);
            if (kh1_gsmem_snap_src_block(bp + b, v)) n += !memcmp(v, w, sizeof v);
        }
        CHECK("srcwait: a block's read", n == (on ? 64u : 0u));
        CHECK("srcwait: not back and forth", kh1_gsmem_src_wait[2] == (on ? 64u : 0u) && !kh1_gsmem_src_wait[3]);
        /* a write over a waiting block is seen, by the next read and as no repeat */
        for (n = 0; n < 64 * 64; n++) ta[n] = n * 77 + 5;
        up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 32, (const u8 *)ta, 64 * 32 * 4);
        kh1_gsmem_read_rect(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, tb, 64);
        CHECK("srcwait: written over", !memcmp(tb, ta, 64 * 32 * 4) &&
              !memcmp(tb + 64 * 32, sp_pool[0] + 64 * 32 * 4, 64 * 32 * 4) && !kh1_gsmem_src_wait[3]);
    }
    kh1_gsmem_srcback = was;
    kh1_gsmem_srcwait = 1;
    kh1_gsmem_snapoff = off;
}

/* #489 (gsmem.c lzfmt): a rectangle read in a format the model has not (the texture lookups of a draw's leftover TEX0)
 * while an upload's blocks wait in their source: none is stored, each read later gives the source's bytes; lzfmt=0
 * stores all of them at the first such read.  (Weak: the test also runs, and fails, against a gsmem.c without it) */
extern int kh1_gsmem_lzfmt __attribute__((weak));
extern u32 kh1_gsmem_lzfmt_n[4] __attribute__((weak));
static u32 lf_tex[64 * 64];
static const u32 *lf_texels(u32 lo, u32 hi) { /* a texel read through the hooks, as the present's texture cache does */
    (void)lo; (void)hi;
    kh1_gsmem_read_rect(KH1_PSMCT32, 0x3000, 1, 0, 0, 64, 64, lf_tex, 64);
    return lf_tex;
}
static void lzfmt_test(void) {
    static u32 ta[64 * 64];
    const u32 bp = 0x1000;
    const u32 *(*tx)(u32, u32) = kh1_gsmem_texels;
    const u32 *(*pl)(u32, u32, u32, u32) = kh1_gsmem_palette;
    int has = &kh1_gsmem_lzfmt != 0;
    u32 on, n, psm, s0, w0[16];
    kh1_gsmem_texsrc = kh1_gsmem_snapsrc = 1;
    for (n = 0; n < 64 * 64 * 4; n++) sp_pool[0][n] = (u8)(n * 7 + (n >> 8) * 5 + 3);
    for (on = has ? 0 : 1; on < (has ? 3u : 2u); on++) {
        kh1_gsmem_reset();
        kh1_gsmem_fast(1);
        if (has) kh1_gsmem_lzfmt = (int)on, memset(kh1_gsmem_lzfmt_n, 0, 4 * sizeof(u32));
        up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, sp_pool[0], 64 * 64 * 4);
        s0 = kh1_gsmem_src_stored;
        for (psm = n = 0; psm < 64; psm++) {
            if (kh1_gsmem_addr(psm, 0, 1, 0, 0) != ~0u) continue;
            memset(ta, 0x5A, sizeof ta);
            CHECK("lzfmt: the read refused", kh1_gsmem_read_rect(psm, bp, 1, 0, 0, 64, 64, ta, 64) == -1);
            CHECK("lzfmt: nothing written", ta[0] == 0x5A5A5A5Au && ta[64 * 64 - 1] == 0x5A5A5A5Au);
            CHECK("lzfmt: a pixel is 0", kh1_gsmem_read_pixel(psm, bp, 1, 3, 5) == 0);
            n++;
        }
        CHECK("lzfmt: formats not known", n == 51);
        CHECK("lzfmt: the blocks stored by them", kh1_gsmem_src_stored - s0 == (on ? 0u : 64u));
        kh1_gsmem_read_rect(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, ta, 64);
        CHECK("lzfmt: the source's bytes", !memcmp(ta, sp_pool[0], sizeof ta));
        CHECK("lzfmt: all stored by a read that reaches them", kh1_gsmem_src_stored - s0 == 64);
        if (!has) continue;
        CHECK("lzfmt: check mode", kh1_gsmem_lzfmt_n[2] == (on == 2 ? 64u : 0u) && !kh1_gsmem_lzfmt_n[3]);
        if (on == 2) { /* a source written after such a read, its upload not sent again: the check sees it */
            kh1_gsmem_reset();
            up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, sp_pool[0], 64 * 64 * 4);
            kh1_gsmem_read_rect(0x2B, bp, 1, 0, 0, 64, 64, ta, 64);
            sp_pool[0][5] ^= 1;
            kh1_gsmem_read_rect(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, ta, 64);
            sp_pool[0][5] ^= 1;
            CHECK("lzfmt=2: moved bytes are seen", kh1_gsmem_lzfmt_n[2] == 128 && kh1_gsmem_lzfmt_n[3] == 1);
            up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, sp_pool[1], 64 * 64 * 4);
            kh1_gsmem_read_rect(0x2B, bp, 1, 0, 0, 64, 64, ta, 64);
            kh1_gsmem_snap_take();
            CHECK("lzfmt=2: compared at a frame copy", kh1_gsmem_lzfmt_n[2] >= 192 && kh1_gsmem_lzfmt_n[3] == 1);
        }
    }
    if (has) kh1_gsmem_lzfmt = 1;
    { /* (sb_why) a flat sprite whose texels were read through the hooks: its frame's blocks are the sprite's stores */
        KH1GsSprite s;
        memset(&s, 0, sizeof s);
        kh1_gsmem_reset();
        kh1_gsmem_flat(1);
        kh1_gsmem_texels = lf_texels;
        kh1_gsmem_palette = 0;
        up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 64, sp_pool[0], 64 * 64 * 4);
        s.prim = 6 | 1 << 4 | 1 << 8;
        s.frame_lo = bp >> 5 | 1u << 16 | KH1_PSMCT32 << 24;
        s.tex0_lo = 0x3000 | 1u << 14 | KH1_PSMCT32 << 20 | 6u << 26 | (6u & 3) << 30;
        s.tex0_hi = 6u >> 2 | 1u << 2 | 1u << 3;
        s.scissor_lo = s.scissor_hi = 63u << 16;
        s.xy[1] = 64u << 4 | 64u << 20;
        s.uv[1] = 64u << 4 | 64u << 20;
        memcpy(w0, kh1_gsmem_sb_why, sizeof w0);
        CHECK("sb_why: the sprite drawn", kh1_gsmem_flat_sprite(&s) == 1);
        CHECK("sb_why: a sprite's stores are its own", kh1_gsmem_sb_why[10] - w0[10] == 64 && kh1_gsmem_sb_why[2] == w0[2]);
        kh1_gsmem_flat(0);
        kh1_gsmem_texels = tx;
        kh1_gsmem_palette = pl;
    }
}

/* #327 (gsmem.c freeclean): a buffer given up (kh1_gsmem_src_forget, free_it) waits for the next take to be freed.
 * It marked page 0 dirty for that, so the take copied page 0 and moved its version, and a texture over page 0 was read
 * again from the copy (Traverse Town: a T8H 256 x 256 at TBP 0 every frame).  With freeclean=1 the take still comes
 * (kh1_gsmem_snap_same says no) and page 0's version stays; 0 marks page 0, and its version moves with snapver=0 (since
 * 0.4.0's snapver=1 a page's version moves only when a block of it was copied, so it stays there too) */
static void freeclean_test(void) {
    extern int kh1_gsmem_freeclean, kh1_gsmem_snapver;
    const u32 lo = 0 | 1u << 14 | KH1_PSMCT32 << 20 | 6u << 26 | (6u & 3) << 30, hi = 6u >> 2;
    int sv = kh1_gsmem_snapver;
    u32 on;
    for (on = 0; on < 3; on++) {
        u32 v0;
        void *buf = malloc(4096);
        kh1_gsmem_freeclean = on == 0;
        kh1_gsmem_snapver = on == 2 ? 1 : 0;
        kh1_gsmem_reset();
        kh1_gsmem_fast(1);
        kh1_gsmem_snap_take();
        kh1_gsmem_snap_take();
        v0 = kh1_gsmem_snap_tex_ver(lo, hi);
        CHECK("freeclean: nothing new, the take would copy nothing", kh1_gsmem_snap_same());
        kh1_gsmem_src_forget(buf, 4096, 1);
        CHECK("freeclean: a buffer to free, a take comes", !kh1_gsmem_snap_same());
        kh1_gsmem_snap_take();
        if (on == 0) CHECK("freeclean: page 0's version stays", kh1_gsmem_snap_tex_ver(lo, hi) == v0);
        else if (on == 1) CHECK("freeclean=0 snapver=0: page 0's version moves", kh1_gsmem_snap_tex_ver(lo, hi) != v0);
        else CHECK("freeclean=0 snapver=1: page 0's version stays", kh1_gsmem_snap_tex_ver(lo, hi) == v0);
        CHECK("freeclean: then nothing new again", kh1_gsmem_snap_same());
    }
    kh1_gsmem_freeclean = 1;
    kh1_gsmem_snapver = sv;
}

/* 2026-11-16 (docs/road-to-30.md step 11, docs/gs-ops-wait.md; gsmem.c srcsig): a texture bound to its source again
 * under the same key takes its blocks' hashes from srchash's memo; its signature then leaves the blocks waiting
 * (srcsig 0: notes in the frame copy, decoded by the copy's reader) or stores them on the worker (srcsig 1: no notes).
 * Either way the signature and the copy's bytes are the same */
static void srcsig_test(void) {
    static u32 sgs[2][2], cp[2][64][64];
    u32 sv, bp = 0x100, nb = 64 * 32, lo = 0x100 | 4u << 14 | (u32)KH1_PSMT8 << 20 | 6u << 26 | 1u << 30, hi = 1, i;
    int ss = kh1_gsmem_srcsig, sh = kh1_gsmem_srchash, sm = kh1_gsmem_texsrc, sn = kh1_gsmem_snapsrc;
    for (i = 0; i < nb; i++) sp_pool[0][i] = (u8)(i * 7 + 3), sp_pool[1][i] = (u8)(i * 13 + 5);
    for (sv = 0; sv < 2; sv++) {
        u32 h0, n0, l0, put0, b, bad = 0, sg[2];
        kh1_gsmem_srcsig = (int)sv;
        kh1_gsmem_srchash = 1;
        kh1_gsmem_texsrc = 1;
        kh1_gsmem_snapsrc = 1;
        kh1_gsmem_reset();
        kh1_gsmem_src_reset();
        kh1_gsmem_fast(1);
        CHECK("srcsig: the first upload is bound to its source", up_m(KH1_PSMT8, bp, 4, 0, 0, 64, 32, sp_pool[0], nb) == 2);
        CHECK("srcsig: the first signature", kh1_gsmem_tex_sig(lo, hi, sg));
        kh1_gsmem_snap_take();
        up_m(KH1_PSMT8, bp, 4, 0, 0, 64, 32, sp_pool[1], nb);
        kh1_gsmem_snap_take();
        h0 = kh1_gsmem_srchash_hits;
        n0 = kh1_gsmem_srcsig_n;
        CHECK("srcsig: bound again", up_m(KH1_PSMT8, bp, 4, 0, 0, 64, 32, sp_pool[0], nb) == 2);
        CHECK("srcsig: the signature", kh1_gsmem_tex_sig(lo, hi, sgs[sv]));
        CHECK("srcsig: the hashes came from the memo", kh1_gsmem_srchash_hits > h0);
        l0 = kh1_gsmem_snp_left;
        put0 = kh1_gsmem_snp_put;
        kh1_gsmem_snap_take();
        for (b = 0; b < 64; b++) { /* (T8 64 x 32 at bw 4: blocks bp..bp+63 hold it and more) */
            u32 live[64];
            kh1_gsmem_snap_read_block(bp + b, cp[sv][b]);
            kh1_gsmem_read_block(bp + b, live);
            bad += memcmp(live, cp[sv][b], 256) != 0;
        }
        CHECK("srcsig: the copy holds what memory holds", bad == 0);
        if (sv) {
            CHECK("srcsig 1: the signature stored the waiting blocks", kh1_gsmem_srcsig_n - n0 >= 8);
            CHECK("srcsig 1: no notes in the copy", kh1_gsmem_snp_left == l0 && kh1_gsmem_snp_put == put0);
        } else {
            CHECK("srcsig 0: none stored", kh1_gsmem_srcsig_n == n0);
            CHECK("srcsig 0: notes in the copy, decoded by its reader", kh1_gsmem_snp_left - l0 >= 8 && kh1_gsmem_snp_put - put0 >= 8);
        }
        printf("gsfast_test: srcsig %u: %u memo hits, %u blocks stored for the signature, %u notes, %u decoded by the reader\n", sv,
               kh1_gsmem_srchash_hits - h0, kh1_gsmem_srcsig_n - n0, kh1_gsmem_snp_left - l0, kh1_gsmem_snp_put - put0);
    }
    CHECK("srcsig: the same signature either way", sgs[0][0] == sgs[1][0] && sgs[0][1] == sgs[1][1]);
    CHECK("srcsig: the same copy either way", !memcmp(cp[0], cp[1], sizeof cp[0]));
    kh1_gsmem_srcsig = ss;
    kh1_gsmem_srchash = sh;
    kh1_gsmem_texsrc = sm;
    kh1_gsmem_snapsrc = sn;
}
/* 2026-12-11 (gsmem.c sigct32): srcsig=2 with a CT32 binding, as the PPP reloads.  sigct32 0 stores the signature's
 * waiting blocks at the take; 1 leaves them waiting, noted, and a reader of the copy has their rows from the source
 * (kh1_gsmem_snap_src32) - the same words as memory's and as sigct32 0's copy */
extern int kh1_gsmem_sigct32;
extern u32 kh1_gsmem_sigct32_n[2], kh1_gsmem_srcsig_n;
static void sigct32_test(void) {
    static u32 cp[2][32][64];
    u32 sv, bp = 0x200, nb = 64 * 32 * 4, lo = 0x200 | 1u << 14 | (u32)KH1_PSMCT32 << 20 | 6u << 26 | 1u << 30, hi = 1, i;
    int ss = kh1_gsmem_srcsig, sh = kh1_gsmem_srchash, sm = kh1_gsmem_texsrc, sn = kh1_gsmem_snapsrc, sc = kh1_gsmem_sigct32;
    for (i = 0; i < nb; i++) sp_pool[0][i] = (u8)(i * 7 + 3), sp_pool[1][i] = (u8)(i * 13 + 5);
    for (sv = 0; sv < 2; sv++) {
        u32 n0, g0, b, bad = 0, fromsrc = 0, sg[2];
        kh1_gsmem_srcsig = 2;
        kh1_gsmem_sigct32 = (int)sv;
        kh1_gsmem_srchash = 1;
        kh1_gsmem_texsrc = 1;
        kh1_gsmem_snapsrc = 1;
        kh1_gsmem_reset();
        kh1_gsmem_src_reset();
        kh1_gsmem_fast(1);
        CHECK("sigct32: the first upload is bound to its source", up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 32, sp_pool[0], nb) == 2);
        CHECK("sigct32: the first signature", kh1_gsmem_tex_sig(lo, hi, sg));
        kh1_gsmem_snap_take();
        up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 32, sp_pool[1], nb);
        kh1_gsmem_snap_take();
        n0 = kh1_gsmem_srcsig_n;
        g0 = kh1_gsmem_sigct32_n[0];
        CHECK("sigct32: bound again", up_m(KH1_PSMCT32, bp, 1, 0, 0, 64, 32, sp_pool[0], nb) == 2);
        CHECK("sigct32: the signature", kh1_gsmem_tex_sig(lo, hi, sg));
        kh1_gsmem_snap_take();
        for (b = 0; b < 32; b++) { /* (CT32 64 x 32 at bw 1: blocks bp..bp+31) */
            u32 live[64], sw = 0, y, x;
            const u32 *s = kh1_gsmem_snap_src32(bp + b, &sw);
            if (s) { /* (the source's rows: pixel (x, y) of the block at s[y * sw + x], memory's word order) */
                u32 bx, by;
                fromsrc++;
                kh1_gsmem_read_rect(KH1_PSMCT32, bp, 1, 0, 0, 64, 32, (u32 *)cp[sv], 64); /* (memory's whole page) */
                bx = (s - (const u32 *)(const void *)sp_pool[0]) % 64;
                by = (u32)(s - (const u32 *)(const void *)sp_pool[0]) / 64;
                for (y = 0; y < 8; y++)
                    for (x = 0; x < 8; x++) bad += s[y * sw + x] != ((const u32 *)cp[sv])[(by + y) * 64 + bx + x];
            }
            kh1_gsmem_snap_read_block(bp + b, cp[sv][b]);
            kh1_gsmem_read_block(bp + b, live);
            bad += memcmp(live, cp[sv][b], 256) != 0;
        }
        CHECK("sigct32: the copy (and the source's rows) hold what memory holds", bad == 0);
        if (sv) {
            CHECK("sigct32 1: none stored for the signature", kh1_gsmem_srcsig_n == n0);
            CHECK("sigct32 1: the blocks left waiting", kh1_gsmem_sigct32_n[0] - g0 >= 8);
            CHECK("sigct32 1: their rows from the source", fromsrc >= 8);
        } else {
            CHECK("sigct32 0: the signature's blocks stored", kh1_gsmem_srcsig_n - n0 >= 8);
            CHECK("sigct32 0: none read from the source", fromsrc == 0);
        }
        printf("gsfast_test: sigct32 %u: %u blocks stored for the signature, %u left waiting, %u read from the source, "
               "%u differ\n", sv, kh1_gsmem_srcsig_n - n0, kh1_gsmem_sigct32_n[0] - g0, fromsrc, bad);
    }
    kh1_gsmem_srcsig = ss;
    kh1_gsmem_srchash = sh;
    kh1_gsmem_texsrc = sm;
    kh1_gsmem_snapsrc = sn;
    kh1_gsmem_sigct32 = sc;
}
/* natrec-8 (gsmem.c sigany): the same with a T8 binding, as func_00180ab8's PPP textures.  sigany 0 stores the
 * signature's waiting blocks at the take; 1 leaves them waiting, noted, and a reader of the copy has each block decoded
 * from its source (kh1_gsmem_snap_src_block, as gsreadsrc) - the same bytes as memory's and as sigany 0's copy */
extern int kh1_gsmem_sigany;
extern u32 kh1_gsmem_sigany_n[2][3];
static void sigany_test(void) {
    static u32 cp[2][32][64];
    u32 sv, bp = 0x400, nb = 128 * 64, hi = 1, i;
    u32 lo = 0x400 | 2u << 14 | (u32)KH1_PSMT8 << 20 | 7u << 26 | 2u << 30; /* (T8 128 x 64, tbw 2: one page) */
    int ss = kh1_gsmem_srcsig, sh = kh1_gsmem_srchash, sm = kh1_gsmem_texsrc, sn = kh1_gsmem_snapsrc, sa = kh1_gsmem_sigany;
    for (i = 0; i < nb; i++) sp_pool[2][i] = (u8)(i * 11 + 1), sp_pool[3][i] = (u8)(i * 5 + 9);
    for (sv = 0; sv < 2; sv++) {
        u32 n0, g0, b, bad = 0, fromsrc = 0, sg[2];
        kh1_gsmem_srcsig = 2;
        kh1_gsmem_sigany = (int)sv;
        kh1_gsmem_srchash = 1;
        kh1_gsmem_texsrc = 1;
        kh1_gsmem_snapsrc = 1;
        kh1_gsmem_reset();
        kh1_gsmem_src_reset();
        kh1_gsmem_fast(1);
        CHECK("sigany: the first upload is bound to its source", up_m(KH1_PSMT8, bp, 2, 0, 0, 128, 64, sp_pool[2], nb) == 2);
        CHECK("sigany: the first signature", kh1_gsmem_tex_sig(lo, hi, sg));
        kh1_gsmem_snap_take();
        up_m(KH1_PSMT8, bp, 2, 0, 0, 128, 64, sp_pool[3], nb);
        kh1_gsmem_snap_take();
        n0 = kh1_gsmem_srcsig_n;
        g0 = kh1_gsmem_sigany_n[0][0];
        CHECK("sigany: bound again", up_m(KH1_PSMT8, bp, 2, 0, 0, 128, 64, sp_pool[2], nb) == 2);
        CHECK("sigany: the signature", kh1_gsmem_tex_sig(lo, hi, sg));
        kh1_gsmem_snap_take();
        for (b = 0; b < 32; b++) { /* (T8 128 x 64 at bw 2: blocks bp..bp+31) */
            u32 live[64], dec[64];
            if (kh1_gsmem_snap_src_block(bp + b, dec)) { /* (the note decoded from the source: gsreadsrc's answer) */
                fromsrc++;
                kh1_gsmem_read_block(bp + b, live);
                bad += memcmp(live, dec, 256) != 0;
            }
            kh1_gsmem_snap_read_block(bp + b, cp[sv][b]);
            kh1_gsmem_read_block(bp + b, live);
            bad += memcmp(live, cp[sv][b], 256) != 0;
        }
        CHECK("sigany: the copy (and the decoded notes) hold what memory holds", bad == 0);
        if (sv) {
            CHECK("sigany 1: none stored for the signature", kh1_gsmem_srcsig_n == n0);
            CHECK("sigany 1: the T8 blocks left waiting", kh1_gsmem_sigany_n[0][0] - g0 >= 8);
            CHECK("sigany 1: decoded from the source", fromsrc >= 8);
        } else {
            CHECK("sigany 0: the signature's blocks stored", kh1_gsmem_srcsig_n - n0 >= 8);
            CHECK("sigany 0: none decoded from the source", fromsrc == 0);
        }
        printf("gsfast_test: sigany %u: %u blocks stored for the signature, %u T8 left waiting, %u decoded from the "
               "source, %u differ\n", sv, kh1_gsmem_srcsig_n - n0, kh1_gsmem_sigany_n[0][0] - g0, fromsrc, bad);
    }
    kh1_gsmem_srcsig = ss;
    kh1_gsmem_srchash = sh;
    kh1_gsmem_texsrc = sm;
    kh1_gsmem_snapsrc = sn;
    kh1_gsmem_sigany = sa;
}
/* #547 (gsmem.c atrows): a rectangle's address table and pages made in runs of a block (atrows=1) and by the loops before
 * it (0), each against kh1_gsmem_addr a pixel: every address, every page's bit, the lowest and the highest page, and no
 * word written past the table's end.  Every format the model has; odd offsets and sizes, single pixels and rows, whole
 * blocks, buffers narrower than the rectangle, blocks that wrap at the end of GS memory, rectangles past 2048 (a pixel at
 * a time either way) and a room's large ones.  Then real uploads with atrows=2, whose own count must find nothing: the
 * check mode, and kb_ok's answer from the format's places against its walk over the table */
extern int kh1_gsmem_atrows;
extern u32 kh1_gsmem_atrows_n[10];
const u32 *kh1_gsmem_at_anew(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h, u32 *pg);
static void atrows_test(void) {
    static const u32 ps[] = { KH1_PSMCT32, KH1_PSMCT24, KH1_PSMCT16, KH1_PSMCT16S, KH1_PSMT8, KH1_PSMT4, KH1_PSMT8H,
                              KH1_PSMT4HL, KH1_PSMT4HH, KH1_PSMZ32, KH1_PSMZ24, KH1_PSMZ16, KH1_PSMZ16S };
    static const u32 psb[] = { KH1_PSMCT32, KH1_PSMZ32, KH1_PSMT8, KH1_PSMT4 };
    static u32 want[512 * 256];
    static u8 bytes[256 * 128 * 4];
    const u32 kinds = 40, nf = sizeof ps / sizeof *ps, was = (u32)kh1_gsmem_atrows;
    u32 it, i, x, y, m, n0[10], wrapped = 0, past = 0, small = 0, large = 0, over = 0, bad = 0, *n = kh1_gsmem_atrows_n;
    rs = 547;
    kh1_gsmem_reset();
    kh1_gsmem_fast(1);
    for (it = 0; it < nf * kinds; it++) {
        u32 psm = ps[it % nf], kind = it / nf, bp = R() % 0x4000, bw = R() % 33, x0 = R() % 300, y0 = R() % 300;
        u32 w = 1 + R() % 70, h = 1 + R() % 40, sh, wp[18];
        if (kind % 8 == 2) { x0 &= ~31u; y0 &= ~15u; w = (1 + R() % 4) * 32; h = (1 + R() % 4) * 16; } /* whole blocks */
        if (kind % 8 == 3) *(R() & 1 ? &w : &h) = 1;
        if (kind == 7) w = h = 1;
        if (kind % 8 == 6) { x0 = 2048 - R() % 40; x0 -= x0 == 2048; } /* past 2048 (or, a few, just up to it) */
        if (kind == 14) { x0 = 100; y0 = 2047 - R() % 20; }
        if (kind == 15) { x0 = 2048 - w; y0 = 2048 - h; } /* the last pixel */
        if (kind == 0) { /* a room's: 512 x 256, whole blocks, the buffer 8 pages wide */
            x0 = R() % 2 * 32; y0 = R() % 2 * 16; w = 512; h = 256; bw = 8;
            large++;
        }
        sh = psm == KH1_PSMT8 ? 13 : psm == KH1_PSMT4 ? 14 : psm == KH1_PSMCT16 || psm == KH1_PSMCT16S || psm == KH1_PSMZ16 ||
             psm == KH1_PSMZ16S ? 12 : 11; /* (an 8 KiB page in the format's units) */
        if (kind % 4 == 1) /* the first pixel in the last blocks of GS memory: the rest wrap to its start */
            bp = (0x3FF8 + R() % 8 - (kh1_gsmem_addr(psm, 0, bw, x0, y0) >> (sh - 5))) & 0x3FFF;
        memset(wp, 0, sizeof wp);
        wp[0] = 511;
        for (i = y = 0; y < h; y++)
            for (x = 0; x < w; x++, i++) {
                u32 a = want[i] = kh1_gsmem_addr(psm, bp, bw, x0 + x, y0 + y), p = a >> sh;
                if (p > 511) p = 511, bad++; /* (never: 512 pages) */
                wp[2 + p / 32] |= 1u << p % 32;
                if (p < wp[0]) wp[0] = p;
                if (p > wp[1]) wp[1] = p;
            }
        wrapped += (wp[2] & 1) && wp[17] >> 31 && w * h < 4096; /* (the last page and the first) */
        past += x0 + w > 2048 || y0 + h > 2048;
        small += w < (sh == 14 ? 32u : sh > 11 ? 16u : 8u) || h < (sh > 12 ? 16u : 8u); /* (a side under its block's) */
        for (m = 0; m < 2; m++) {
            u32 pg[18], *end, d = ~0u;
            const u32 *a;
            kh1_gsmem_atrows = (int)m;
            memset(pg, 0x5A, sizeof pg);
            if (!(a = kh1_gsmem_at_anew(psm, bp, bw, x0, y0, w, h, pg))) { bad++; continue; }
            end = (u32 *)a + w * h; /* made again over a mark past its end */
            for (i = 0; i < 16; i++) end[i] = 0xDEAD0000u + i;
            for (i = 0; i < w * h; i++) ((u32 *)a)[i] = 0xBAD00000u;
            a = kh1_gsmem_at_anew(psm, bp, bw, x0, y0, w, h, pg);
            for (i = 0; i < w * h && d == ~0u; i++)
                if (a[i] != want[i]) d = i;
            for (i = 0; i < 16; i++)
                if (end[i] != 0xDEAD0000u + i) d = w * h + i;
            if (d == ~0u && !memcmp(pg, wp, sizeof wp)) continue;
            if (bad++ >= 6) continue;
            printf("gsfast_test: atrows=%u: psm %02x bp %04x bw %u (%u, %u) %u x %u: ", m, psm, bp, bw, x0, y0, w, h);
            if (d != ~0u) printf("address %u of %u\n", d, w * h);
            else printf("its pages, %u-%u for %u-%u\n", pg[0], pg[1], wp[0], wp[1]);
        }
    }
    CHECK("atrows: a table or its pages differ from kh1_gsmem_addr's", !bad);
    CHECK("atrows: some rectangles wrap at the end of GS memory", wrapped >= nf);
    CHECK("atrows: some reach past 2048", past >= nf);
    for (i = 0; i < 10; i++) n0[i] = n[i];
    for (i = 0; i < sizeof bytes; i++) bytes[i] = (u8)R();
    kh1_gsmem_atrows = 2;
    kh1_gsmem_reset();
    for (it = 0; it < 60; it++) { /* uploads: a third of them no whole blocks, some of either kind past 2048 */
        u32 psm = psb[it & 3], w = (1 + R() % 4) * 32, h = (1 + R() % 4) * 16, x0 = R() % 8 * 32, odd = it % 3 == 2;
        if (it % 7 == 3) { x0 = 2016; w += 32; over++; }
        w -= odd && R() & 1 ? 1 + R() % 6 : 0;
        up(1, psm, R() % 0x4000, 2 + R() % 4 * 2, x0 + (odd ? 1 + R() % 7 : 0), R() % 8 * 16, w, h, bytes,
           psm == KH1_PSMT4 ? (w * h + 1) / 2 : psm == KH1_PSMT8 ? w * h : w * h * 4);
    }
    CHECK("atrows=2: the tables were compared", n[4] - n0[4] > 60000 && n[6] - n0[6] == 60 - over);
    CHECK("atrows=2: whole blocks were asked for", n[8] - n0[8] >= 40);
    CHECK("atrows=2: an address, a page or a whole-block answer differs", n[5] == n0[5] && n[7] == n0[7] && n[9] == n0[9]);
    printf("gsfast_test: atrows: %u rectangles in %u formats both ways (%u wrap, %u past 2048, %u under a block, %u large); "
           "check mode: %u addresses, %u pages, %u whole-block answers, %u uploads past 2048\n", nf * kinds, nf, wrapped, past,
           small, large, n[4] - n0[4], n[6] - n0[6], n[8] - n0[8], over);
    /* (tests/port_selftest.sh reads this of the broken copies: the check mode itself must count what each breaks) */
    printf("gsfast_test: atrows=2 counts as wrong: addresses %u, pages %u, answers %u\n", n[5] - n0[5], n[7] - n0[7],
           n[9] - n0[9]);
    kh1_gsmem_atrows = (int)was;
}
int main(int argc, char **argv) {
    u32 it, h0, h1, drawn = 0, x, y, hits = 0;
    /* #262: the selftest's quick set (KH1_SELFTEST_QUICK=1, the emulated Linux container) draws 100 sprites, not 600 */
    u32 sprites = getenv("KH1_SELFTEST_QUICK") && !strcmp(getenv("KH1_SELFTEST_QUICK"), "1") ? 100u : 600u;
    KH1GsMemStats s0, s1;
    static u32 rect[256 * 256];
    if (getenv("KH1_HOST_SRCBACK")) kh1_gsmem_srcback = atoi(getenv("KH1_HOST_SRCBACK")); /* #448 */
    if (argc > 1 && !strcmp(argv[1], "rect")) { /* #327: srcrect and freeclean only */
        srcrect_test();
        srcback_test();
        srcwait_test();
        lzfmt_test();
        freeclean_test();
        printf("gsfast_test: %s (rect: uploads into one base's rectangles in turn, a given-up buffer and page 0)\n",
               fails ? "FAIL" : "PASS");
        return fails != 0;
    }
    if (argc > 1 && argv[1][0] == 'm') { /* stage 4 finish: the texture over two bindings only */
        multi_test();
        kept_test();
        printf("gsfast_test: %s (multi: a texture over two bindings)\n", fails ? "FAIL" : "PASS");
        return fails != 0;
    }
    if (argc > 1 && !strcmp(argv[1], "sig")) { /* 2026-11-16: srcsig */
        srcsig_test();
        sigct32_test();
        sigany_test();
        printf("gsfast_test: %s (sig: a memo-hashed signature's waiting blocks and the frame copy)\n", fails ? "FAIL" : "PASS");
        return fails != 0;
    }
    if (argc > 1 && argv[1][0] == 'i' && argv[1][1] == 'd') { /* 2026-11-15: the frame copy's block ids */
        id_test(1);
        id_test(0);
        printf("gsfast_test: %s (id: the frame copy's block ids against its bytes)\n", fails ? "FAIL" : "PASS");
        return fails != 0;
    }
    if (argc > 1 && argv[1][0] == 'l' && argv[1][1] == 'z') { /* 2026-11-07: kblazy only, with a small kept pool */
        lz_test(1);
        { /* 2026-12-01 (gsmem.c kbnote): the same runs with the frame copy's notes of kept blocks checked (kbnote=2:
           * each note's bytes hashed when noted, compared when read), then with the take copying them (kbnote=0) */
            u32 n0 = kh1_gsmem_kbn_noted, d0 = kh1_gsmem_kbn_deferred, f0 = kh1_gsmem_kbn_flushed;
            u32 c0 = kh1_gsmem_kbn_checked, b0 = kh1_gsmem_kbn_bad, s0 = kh1_gsmem_kbn_same;
            kh1_gsmem_kbnote = 2;
            lz_test(1);
            CHECK("kbnote: kept blocks were noted in the frame copy", kh1_gsmem_kbn_noted - n0 > 100);
            CHECK("kbnote: notes were read back and checked", kh1_gsmem_kbn_checked - c0 > 20);
            CHECK("kbnote: pool resets waited for a take", kh1_gsmem_kbn_deferred - d0 > 0);
            CHECK("kbnote: no note read other bytes than noted", kh1_gsmem_kbn_bad == b0);
            CHECK("kbnote: notes standing from an earlier take were passed over", kh1_gsmem_kbn_same - s0 > 0);
            printf("gsfast_test: kbnote 2: %u notes (%u passed over), %u checked (%u differ), %u resets waited (%u notes "
                   "copied in)\n", kh1_gsmem_kbn_noted - n0, kh1_gsmem_kbn_same - s0, kh1_gsmem_kbn_checked - c0,
                   kh1_gsmem_kbn_bad - b0,
                   kh1_gsmem_kbn_deferred - d0, kh1_gsmem_kbn_flushed - f0);
            n0 = kh1_gsmem_kbn_noted;
            kh1_gsmem_kbnote = 0;
            lz_test(1);
            CHECK("kbnote=0: no note made", kh1_gsmem_kbn_noted == n0);
            kh1_gsmem_kbnote = 1;
        }
        src_test();
        printf("gsfast_test: %s (lz: kept blocks copied when read, texsrc)\n", fails ? "FAIL" : "PASS");
        return fails != 0;
    }
    atrows_test();
    if (argc > 1 && !strcmp(argv[1], "atrows")) { /* #547 */
        printf("gsfast_test: %s (atrows: address tables in runs of a block)\n", fails ? "FAIL" : "PASS");
        return fails != 0;
    }
    for (it = 0; it < (argc > 1 ? 0u : sprites); it++) {
        int flat = it % 4 != 3, cached = it % 3 != 0, shape = it % 2, r0, r1;
        r0 = run(it * 7919u + 1, 0, cached, flat, &h0, &s0, shape);
        r1 = run(it * 7919u + 1, 1, cached, flat, &h1, &s1, shape);
        if (r0 != r1 || h0 != h1 || memcmp(&s0, &s1, sizeof s0)) {
            printf("gsfast_test: sprite %u (flat %d, cached %d, shape %d): answer %d / %d, memory %08x / %08x%s\n", it, flat,
                   cached, shape, r0, r1, h0, h1, memcmp(&s0, &s1, sizeof s0) ? ", counters differ" : "");
            fails++;
        }
        drawn += (r1 & 1) != 0;
    }
    CHECK("most sprites draw", argc > 1 || drawn > sprites / 3);
    for (it = 0; it < 150; it++) {
        if (argc > 1 && (it * 104729u + 7) % 3 != 1) continue; /* session 148: `up`, the block uploads only (qemu-arm) */
        u32 s0v = run_up(it * 104729u + 7, 0, &h0, &s0), s1v = run_up(it * 104729u + 7, 1, &h1, &s1);
        if (s0v != s1v || h0 != h1 || memcmp(&s0, &s1, sizeof s0)) {
            printf("gsfast_test: uploads %u: stamps %08x / %08x, memory %08x / %08x%s\n", it, s0v, s1v, h0, h1,
                   memcmp(&s0, &s1, sizeof s0) ? ", counters differ" : "");
            fails++;
        }
    }
    if (argc > 1) {
        printf("gsfast_test: %s (%s: 50 block upload runs)\n", fails ? "FAIL" : "PASS", argv[1]);
        return fails != 0;
    }
    kh1_gsmem_texels = 0;
    kh1_gsmem_palette = 0;
    /* kh1_gsmem_read_rect against kh1_gsmem_read_pixel, every PSM, inside and across the 0x4000 wrap */
    rs = 99;
    kh1_gsmem_reset();
    kh1_gsmem_fast(1);
    for (it = 0; it < 30000; it++) kh1_gsmem_write_pixel(KH1_PSMCT32, 0, 16, R() % 1024, R() % 1024, R());
    for (it = 0; it < 200; it++) {
        u32 psm = it < 22 ? tpsms[it % 11] : it % 3 ? fpsms[it % 6] : tpsms[R() % 11];
        u32 bp = it % 5 == 0 ? 0x3F00 + R() % 0x100 : R() % 0x4000, bw = 1 + R() % 16;
        u32 x0 = R() % 600, y0 = R() % 600, w = 1 + R() % 256, hh = 1 + R() % 256, bad = 0;
        CHECK("read_rect answers", kh1_gsmem_read_rect(psm, bp, bw, x0, y0, w, hh, rect, 256) == 0);
        for (y = 0; y < hh && !bad; y++)
            for (x = 0; x < w; x++)
                if (rect[y * 256 + x] != kh1_gsmem_read_pixel(psm, bp, bw, x0 + x, y0 + y)) { bad = 1; break; }
        if (bad) printf("gsfast_test: read_rect psm %02x bp %04x bw %u (%u, %u) %u x %u differs\n", psm, bp, bw, x0, y0, w, hh);
        fails += bad;
    }
    /* session 146: the frame copy's read_rect (the GPU thread's, its own fast paths) against the live one, and
     * its texture version: moved by a take that copied the texture's pages, not by a draw marking them */
    {
        u32 i, lo = 0x0E00 | 8 << 14 | (u32)KH1_PSMCT24 << 20 | 9u << 26, hi = 2, v0, v1, n = 0;
        static u32 live[256 * 256];
        CHECK("the copy is taken", kh1_gsmem_snap_take() >= 0);
        for (it = 0; it < 200; it++) {
            u32 psm = it < 22 ? tpsms[it % 11] : it % 3 ? fpsms[it % 6] : tpsms[R() % 11];
            u32 bp = it % 5 == 0 ? 0x3F00 + R() % 0x100 : R() % 0x4000, bw = 1 + R() % 16;
            u32 x0 = R() % 600, y0 = R() % 600, w = 1 + R() % 256, hh = 1 + R() % 256;
            CHECK("snap read_rect answers", kh1_gsmem_snap_read_rect(psm, bp, bw, x0, y0, w, hh, rect, 256) == 0);
            kh1_gsmem_read_rect(psm, bp, bw, x0, y0, w, hh, live, 256);
            for (y = 0; y < hh; y++)
                if (memcmp(rect + y * 256, live + y * 256, w * 4)) {
                    printf("gsfast_test: snap read_rect psm %02x bp %04x bw %u (%u, %u) %u x %u differs\n", psm, bp, bw, x0,
                           y0, w, hh);
                    fails++;
                    break;
                }
            n++;
        }
        kh1_gsmem_snap_take();
        v0 = kh1_gsmem_snap_tex_ver(lo, hi);
        v1 = kh1_gsmem_tex_stamp(lo, hi);
        CHECK("a version", v0 != 0);
        kh1_gsmem_draw(0x70 | 8 << 16 | 1u << 24, 0, 0x70 | 1u << 24, 0, 511u << 16, 255u << 16, 0x10000);
        CHECK("the draw moves the stamp", kh1_gsmem_tex_stamp(lo, hi) != v1);
        kh1_gsmem_snap_take();
        CHECK("a draw's mark keeps the version", kh1_gsmem_snap_tex_ver(lo, hi) == v0);
        for (i = 0; i < 4; i++) kh1_gsmem_write_pixel(KH1_PSMCT24, 0x0E00, 8, 100 + i, 50, R());
        CHECK("no take, the same version", kh1_gsmem_snap_tex_ver(lo, hi) == v0);
        kh1_gsmem_snap_take();
        v1 = kh1_gsmem_snap_tex_ver(lo, hi);
        CHECK("a write and a take move it", v1 != v0);
        kh1_gsmem_write_pixel(KH1_PSMCT32, 0x2000, 8, 0, 0, 1);
        kh1_gsmem_snap_take();
        CHECK("a write elsewhere keeps it", kh1_gsmem_snap_tex_ver(lo, hi) == v1);
        /* 2026-11-03: a store of the bits a pixel already holds keeps the content version (kh1_gsmem_tex_ver); other
         * bits move it */
        {
            u32 px = kh1_gsmem_read_pixel(KH1_PSMCT24, 0x0E00, 8, 7, 3), t0 = kh1_gsmem_tex_ver(lo, hi);
            kh1_gsmem_write_pixel(KH1_PSMCT24, 0x0E00, 8, 7, 3, px);
            CHECK("the same bits keep the version", kh1_gsmem_tex_ver(lo, hi) == t0);
            kh1_gsmem_write_pixel(KH1_PSMCT24, 0x0E00, 8, 7, 3, px ^ 1);
            CHECK("other bits move the version", kh1_gsmem_tex_ver(lo, hi) != t0);
        }
        CHECK("200 copy rectangles", n == 200);
        /* 2026-11-14 (snap2): two copies taken by turns, each read back as GS memory was at its own take, and a page's
         * version moving with its bytes only, whichever copy is read */
        {
            static u32 at[2][256 * 256], got[256 * 256];
            u32 r, k, va, vb, bad2 = 0;
            kh1_gsmem_snap2 = 1;
            for (r = 0; r < 6; r++) {
                k = r & 1;
                for (i = 0; i < 300; i++) kh1_gsmem_write_pixel(KH1_PSMCT32, 0x0E00 + (R() % 4) * 0x800, 8, R() % 512, R() % 256, R());
                kh1_gsmem_snap_take_into((int)k);
                kh1_gsmem_read_rect(KH1_PSMCT32, 0x0E00, 8, 0, 0, 256, 256, at[k], 256);
                kh1_gsmem_snap_select((int)(k ^ 1));
                if (r) { /* (the other copy still answers as at its own take) */
                    kh1_gsmem_snap_read_rect(KH1_PSMCT32, 0x0E00, 8, 0, 0, 256, 256, got, 256);
                    bad2 += memcmp(got, at[k ^ 1], sizeof got) != 0;
                }
                kh1_gsmem_snap_select((int)k);
                kh1_gsmem_snap_read_rect(KH1_PSMCT32, 0x0E00, 8, 0, 0, 256, 256, got, 256);
                bad2 += memcmp(got, at[k], sizeof got) != 0;
            }
            CHECK("snap2: each copy as GS memory was at its take", !bad2);
            /* no store between two takes: both copies hold the same bytes, at the same version */
            kh1_gsmem_snap_take_into(0);
            kh1_gsmem_snap_take_into(1);
            kh1_gsmem_snap_select(0);
            va = kh1_gsmem_snap_tex_ver(lo, hi);
            kh1_gsmem_snap_select(1);
            vb = kh1_gsmem_snap_tex_ver(lo, hi);
            CHECK("snap2: the same bytes, the same version in both copies", va == vb && va);
            kh1_gsmem_write_pixel(KH1_PSMCT24, 0x0E00, 8, 3, 3, R());
            kh1_gsmem_snap_take_into(0);
            kh1_gsmem_snap_select(0);
            CHECK("snap2: a store moves the copy's version", kh1_gsmem_snap_tex_ver(lo, hi) != va);
            kh1_gsmem_snap_take_into(1);
            kh1_gsmem_snap_select(1);
            vb = kh1_gsmem_snap_tex_ver(lo, hi);
            kh1_gsmem_snap_select(0);
            CHECK("snap2: the other copy takes it with that version", vb == kh1_gsmem_snap_tex_ver(lo, hi));
            kh1_gsmem_snap2 = 0;
            kh1_gsmem_snap_select(0);
        }
    }
    /* session 146: uploads of the bytes a rectangle already holds, over pages draws marked, skipped
     * (kh1_gsmem_image_same) or sent whole: the same pixels, marks, stamps and targets after every op */
    {
        static const u32 ups[] = { KH1_PSMCT24, KH1_PSMCT32, KH1_PSMT8, KH1_PSMT4, KH1_PSMT8H, KH1_PSMCT16 };
        static u8 bytes[6][128 * 64 * 4];
        u32 run, op, skips = 0, marked = 0, gens[6], gen_next = 1, part0 = kh1_gsmem_part_pages;
        for (run = 0; run < 8; run++) {
            u32 ha[120], hb[120], k, rect[6][5];
            for (k = 0; k < 6; k++) {
                rect[k][0] = (R() % 0x3000) & ~31u; rect[k][1] = 2 + R() % 3;
                rect[k][2] = R() % 64; rect[k][3] = 1 + R() % 128; rect[k][4] = 1 + R() % 64;
            }
            for (k = 0; k < 2; k++) {
                u32 j, ss = run * 7919u + 1;
                rs = ss;
                kh1_gsmem_reset();
                kh1_gsmem_fast(1);
                memset(stamp_was, 0, sizeof stamp_was);
                state_hash();
                for (j = 0; j < 6; j++) {
                    u32 n;
                    for (n = 0; n < sizeof bytes[j]; n++) bytes[j][n] = (u8)R();
                    gens[j] = gen_next++;
                }
                for (op = 0; op < 120; op++) {
                    u32 c = R() % 10, j = R() % 6, psm = ups[j], *q = rect[j];
                    u32 n = psm == KH1_PSMT4 ? (q[3] * q[4] + 1) / 2 : q[3] * q[4] * (psm == KH1_PSMCT32 ? 4 : psm == KH1_PSMCT24 ? 3 : psm == KH1_PSMCT16 ? 2 : 1);
                    if (c < 6) {
                        int was = kh1_gsmem_drawn(psm, q[0], q[1], q[2], 0), sk;
                        /* 2026-10-31: the odd rectangles as gsimage.c's large uploads, matched by a generation */
                        kh1_gsmem_image_gen = j & 1 ? gens[j] : 0;
                        sk = up(k == 0, psm, q[0], q[1], q[2], 0, q[3], q[4], bytes[j], n);
                        kh1_gsmem_image_gen = 0;
                        if (sk) {
                            skips++;
                            marked += was;
                        }
                    }
                    else if (c < 8) /* a draw (and its Z) over some pages */
                        kh1_gsmem_draw((q[0] >> 5) | q[1] << 16 | (R() % 2 ? 1u : 0) << 24, 0, (rect[R() % 6][0] >> 5) | 1u << 24, 0,
                                       (R() % 256) << 16, (R() % 128) << 16, R() % 2 ? 0x10000 : 0);
                    else if (c < 9) kh1_gsmem_write_pixel(psm, q[0], q[1], q[2] + R() % q[3], R() % q[4], R());
                    else {
                        bytes[j][R() % n] ^= 1 + R() % 255; /* new bytes for the next upload */
                        gens[j] = gen_next++;
                    }
                    (k ? hb : ha)[op] = op % 8 == 7 || op == 119 ? state_hash() : 0; /* stamps compared hash to hash */
                }
            }
            for (op = 0; op < 120; op++)
                if (ha[op] != hb[op]) {
                    printf("gsfast_test: same-skip run %u differs after op %u\n", run, op);
                    fails++;
                    break;
                }
        }
        CHECK("uploads were skipped", skips > 100);
        CHECK("some of them over a draw's marks", marked > 20);
        CHECK("some stored only the pages written since (2026-10-31)", kh1_gsmem_part_pages > part0);
        printf("gsfast_test: %u pages stored by part stores, %u left\n", kh1_gsmem_part_pages - part0, kh1_gsmem_part_skipped);
        printf("gsfast_test: %u uploads skipped, %u of them over a draw's marks\n", skips, marked);
    }
    /* 2026-11-04: the stored-block cache (gsmem.c kb_*): eight textures streamed through two slots (A, B, A as Select
     * World's), CT32 / Z32 / T8 / T4 in whole blocks (in some runs one slot not), with draws, pixel writes and new
     * bytes between, each upload through kh1_gsmem_image_same with the cache on and off: the same pixels, marks,
     * stamps, targets and content signatures after every few ops, and the cache used */
    {
        static const u32 tps[] = { KH1_PSMCT32, KH1_PSMZ32, KH1_PSMT8, KH1_PSMT4 };
        static u8 tbytes[8][128 * 64 * 4];
        u32 run, op, h0v = kh1_gsmem_kb_hits;
        for (run = 0; run < 12; run++) {
            u32 ha[200], hb[200], k, sl[2][7];
            for (k = 0; k < 2; k++) { /* psm, bp, bw, x, y, w, h */
                sl[k][0] = tps[R() % 4]; sl[k][1] = (R() % 0x3000) & ~31u; sl[k][2] = 4;
                sl[k][3] = R() % 3 * 64; sl[k][4] = R() % 2 * 32; sl[k][5] = 64 << R() % 2; sl[k][6] = 32 << R() % 2;
                if (run % 4 == 3 && k) sl[k][3] += 8; /* not whole blocks: stored as before */
            }
            for (k = 0; k < 2; k++) {
                u32 j, n;
                rs = run * 104723u + 11;
                kh1_gsmem_texblk = k == 0;
                kh1_gsmem_reset();
                kh1_gsmem_fast(1);
                memset(stamp_was, 0, sizeof stamp_was);
                state_hash();
                for (j = 0; j < 8; j++)
                    for (n = 0; n < sizeof tbytes[j]; n++) tbytes[j][n] = (u8)R();
                for (op = 0; op < 200; op++) {
                    u32 c = R() % 12, j = R() % 8, *q = sl[j & 1], psm = q[0];
                    u32 nb = psm == KH1_PSMT4 ? q[5] * q[6] / 2 : psm == KH1_PSMT8 ? q[5] * q[6] : q[5] * q[6] * 4;
                    if (c < 8) up(1, psm, q[1], q[2], q[3], q[4], q[5], q[6], tbytes[j], nb);
                    else if (c < 9) /* a draw (and its Z) over some pages */
                        kh1_gsmem_draw((q[1] >> 5) | q[2] << 16 | (R() % 2 ? 1u : 0) << 24, 0, (sl[R() % 2][1] >> 5) | 1u << 24,
                                       0, (R() % 256) << 16, (R() % 128) << 16, R() % 2 ? 0x10000 : 0);
                    else if (c < 10) kh1_gsmem_write_pixel(psm, q[1], q[2], q[3] + R() % q[5], q[4] + R() % q[6], R());
                    else if (c < 11) tbytes[j][R() % nb] ^= 1 + R() % 255; /* new bytes for its next upload */
                    else kh1_gsmem_write_pixel(psm, q[1], q[2], q[3] + R() % q[5], q[4] + R() % q[6],
                                               kh1_gsmem_read_pixel(psm, q[1], q[2], q[3], q[4])); /* often the same bits */
                    if (op % 8 == 7 || op == 199) {
                        u32 sg[2] = { 0, 0 }, t, h = state_hash();
                        for (t = 0; t < 2; t++) {
                            u32 lo = sl[t][1] | sl[t][2] << 14 | sl[t][0] << 20 | 7u << 26 | 6u << 30;
                            if (kh1_gsmem_tex_sig(lo, 1, sg)) h = (h ^ sg[0] ^ sg[1] * 3) * 16777619u;
                            h = (h ^ (kh1_gsmem_tex_ver(lo, 1) != 0)) * 16777619u;
                        }
                        (k ? hb : ha)[op] = h;
                    } else {
                        (k ? hb : ha)[op] = 0;
                    }
                }
            }
            kh1_gsmem_texblk = 1;
            for (op = 0; op < 200; op++)
                if (ha[op] != hb[op]) {
                    printf("gsfast_test: stored-block cache run %u differs after op %u\n", run, op);
                    fails++;
                    break;
                }
        }
        CHECK("uploads came from kept blocks", kh1_gsmem_kb_hits - h0v > 300);
        printf("gsfast_test: %u uploads from kept blocks (%u blocks), %u kept, %u not found\n", kh1_gsmem_kb_hits - h0v,
               kh1_gsmem_kb_blocks, kh1_gsmem_kb_keeps, kh1_gsmem_kb_misses);
    }
    /* 2026-11-06: large uploads matched by their generation (gsimage.c load_big) into whole-block slots, with draws,
     * pixel writes and other uploads storing into their pages between: biggen 0 (the part store) and 1 (the kept
     * blocks by the generation's hash) leave the same pixels, marks, stamps, targets and content signatures */
    {
        static const u32 tps[] = { KH1_PSMCT32, KH1_PSMZ32, KH1_PSMT8, KH1_PSMT4 };
        static u8 tbytes[8][128 * 64 * 4];
        u32 run, op, h0v = kh1_gsmem_bg_hits, p0 = kh1_gsmem_bg_parts, gens[8], gen_next = 1000;
        for (run = 0; run < 12; run++) {
            u32 ha[200], hb[200], k, sl[2][7], last[2];
            for (k = 0; k < 2; k++) { /* psm, bp, bw, x, y, w, h: the two slots share pages in most runs */
                sl[k][0] = tps[R() % 4]; sl[k][1] = k && run % 3 ? sl[0][1] : (R() % 0x3000) & ~31u; sl[k][2] = 4;
                sl[k][3] = R() % 3 * 64; sl[k][4] = R() % 2 * 32; sl[k][5] = 64 << R() % 2; sl[k][6] = 32 << R() % 2;
                if (run % 4 == 3 && k) sl[k][3] += 8; /* not whole blocks: the part store either way */
            }
            for (k = 0; k < 2; k++) {
                u32 j, n;
                rs = run * 7907u + 5;
                kh1_gsmem_biggen = k == 1;
                last[0] = 2;
                last[1] = 3;
                kh1_gsmem_reset();
                kh1_gsmem_fast(1);
                memset(stamp_was, 0, sizeof stamp_was);
                state_hash();
                for (j = 0; j < 8; j++) {
                    for (n = 0; n < sizeof tbytes[j]; n++) tbytes[j][n] = (u8)R();
                    gens[j] = gen_next++;
                }
                for (op = 0; op < 200; op++) {
                    u32 c = R() % 12, j = R() % 8, *q = sl[j & 1], psm = q[0];
                    u32 nb = psm == KH1_PSMT4 ? q[5] * q[6] / 2 : psm == KH1_PSMT8 ? q[5] * q[6] : q[5] * q[6] * 4;
                    if (c < 4) { /* the slot's last texture again, by its generation (j's slot, the last j there) */
                        j = q == sl[0] ? last[0] : last[1];
                        kh1_gsmem_image_gen = gens[j];
                        up(1, psm, q[1], q[2], q[3], q[4], q[5], q[6], tbytes[j], nb);
                        kh1_gsmem_image_gen = 0;
                    } else if (c < 7) {
                        last[j & 1] = j;
                        kh1_gsmem_image_gen = j & 2 ? gens[j] : 0;
                        up(1, psm, q[1], q[2], q[3], q[4], q[5], q[6], tbytes[j], nb);
                        kh1_gsmem_image_gen = 0;
                    } else if (c < 9) /* a draw (and its Z) over some pages */
                        kh1_gsmem_draw((q[1] >> 5) | q[2] << 16 | (R() % 2 ? 1u : 0) << 24, 0, (sl[R() % 2][1] >> 5) | 1u << 24,
                                       0, (R() % 256) << 16, (R() % 128) << 16, R() % 2 ? 0x10000 : 0);
                    else if (c < 10) kh1_gsmem_write_pixel(psm, q[1], q[2], q[3] + R() % q[5], q[4] + R() % q[6], R());
                    else if (c < 11) {
                        tbytes[j][R() % nb] ^= 1 + R() % 255; /* new bytes, a new generation */
                        gens[j] = gen_next++;
                    } else kh1_gsmem_write_pixel(psm, q[1], q[2], q[3] + R() % q[5], q[4] + R() % q[6],
                                               kh1_gsmem_read_pixel(psm, q[1], q[2], q[3], q[4])); /* often the same bits */
                    if (op % 8 == 7 || op == 199) {
                        u32 sg[2] = { 0, 0 }, t, h = state_hash();
                        for (t = 0; t < 2; t++) {
                            u32 lo = sl[t][1] | sl[t][2] << 14 | sl[t][0] << 20 | 7u << 26 | 6u << 30;
                            if (kh1_gsmem_tex_sig(lo, 1, sg)) h = (h ^ sg[0] ^ sg[1] * 3) * 16777619u;
                            h = (h ^ (kh1_gsmem_tex_ver(lo, 1) != 0)) * 16777619u;
                        }
                        (k ? hb : ha)[op] = h;
                    } else {
                        (k ? hb : ha)[op] = 0;
                    }
                }
            }
            kh1_gsmem_biggen = 1;
            for (op = 0; op < 200; op++)
                if (ha[op] != hb[op]) {
                    printf("gsfast_test: large uploads' kept blocks run %u differs after op %u\n", run, op);
                    fails++;
                    break;
                }
        }
        CHECK("large uploads came from kept blocks", kh1_gsmem_bg_hits - h0v > 50);
        printf("gsfast_test: %u large uploads from kept blocks (%u blocks), %u part stores (%u kept)\n",
               kh1_gsmem_bg_hits - h0v, kh1_gsmem_bg_blocks, kh1_gsmem_bg_parts - p0, kh1_gsmem_bg_keeps);
    }
    lz_test(0);
    src_test();
    multi_test();
    srcrect_test();
    srcback_test();
    srcwait_test();
    lzfmt_test();
    freeclean_test();
    /* tex_scan's memo: a write into the texture's pages, or a draw into them, is seen at once */
    kh1_gsmem_reset();
    {
        u32 lo = 0x1000 | 1 << 14 | 6u << 26 | 6u << 30, st0, st1;
        st0 = kh1_gsmem_tex_stamp(lo, 1);
        CHECK("no target yet", kh1_gsmem_tex_target(lo, 1) == 0);
        kh1_gsmem_write_pixel(KH1_PSMCT32, 0x1000, 1, 5, 5, 1);
        st1 = kh1_gsmem_tex_stamp(lo, 1);
        CHECK("a write moves the stamp", st1 != st0);
        kh1_gsmem_draw(0x80 | 1 << 16, 0, 0, 0, 63u << 16, 63u << 16, 0);
        CHECK("a draw makes it a target", kh1_gsmem_tex_target(lo, 1) != 0);
        CHECK("and moves the stamp", kh1_gsmem_tex_stamp(lo, 1) != st1);
    }
    /* session 141: tex_scan by pages (a texture of whole pages) against its block scan, over pages that
     * uploads wrote and draws into a few targets marked, aligned bp or not, across the 0x4000 wrap */
    for (it = 0; it < 400; it++) {
        u32 i, psm = tpsms[it % 11], lo, hi, tw, th, s0v, s1v, t0v, t1v;
        rs = it * 15485863u + 3;
        kh1_gsmem_reset();
        kh1_gsmem_fast(1);
        for (i = 0; i < 1 + R() % 6; i++)
            kh1_gsmem_draw((R() % 512) | (1 + R() % 16) << 16 | (R() % 2 ? 0 : 2u) << 24, 0, (R() % 512) | 1u << 24, 0,
                           (R() % 1024) << 16, (R() % 1024) << 16, R() % 2 ? 0x10000 : 0);
        for (i = 0; i < R() % 300; i++) kh1_gsmem_write_pixel(tpsms[R() % 11], R() % 0x4000, 1 + R() % 16, R() % 512, R() % 512, R());
        tw = 5 + R() % 6;
        th = 5 + R() % 6;
        lo = (it % 4 == 0 ? 0x3F00 + R() % 0x100 : it % 2 ? (R() % 512) * 32 : R() % 0x4000) | (1 + R() % 16) << 14 |
             psm << 20 | tw << 26 | th << 30;
        hi = th >> 2;
        kh1_gsmem_fast(0);
        s0v = kh1_gsmem_tex_stamp(lo, hi);
        t0v = kh1_gsmem_tex_target(lo, hi);
        kh1_gsmem_fast(1);
        s1v = kh1_gsmem_tex_stamp(lo, hi);
        t1v = kh1_gsmem_tex_target(lo, hi);
        hits += t1v != 0;
        if (s0v != s1v || t0v != t1v) {
            printf("gsfast_test: tex_scan %u psm %02x tex0 %08x: stamp %u / %u, target %u / %u\n", it, psm, lo, s0v, s1v, t0v, t1v);
            fails++;
        }
    }
    CHECK("some textures read a target", hits > 40);
    /* session 147c: the CLUT loads' kept entries (gsmem.c clut_kept): a few CBPs loaded again and again, 8-bit and
     * 4-bit, CT32 / CT16 / CT16S, with pixel writes between that land in the CLUTs' blocks or beside them (often the
     * same value again), each load's palette against a load with the fast paths off */
    {
        static const u32 cps[] = { KH1_PSMCT32, KH1_PSMCT16, KH1_PSMCT16S };
        u32 cbps[4], pa[256], pb[256], pc[256], pd[256], na, nb, hitsame = 0, loads = 0;
        kh1_gsmem_reset();
        rs = 147;
        for (it = 0; it < 4; it++) cbps[it] = R() % 0x3FF0;
        for (it = 0; it < 6000; it++) {
            u32 cbp = cbps[R() % 4], cpsm = cps[R() % 3], b8 = R() & 1, csa = b8 ? 0 : R() % 16, lo, hi, k;
            lo = (b8 ? KH1_PSMT8 : KH1_PSMT4) << 20 | 1u << 14;
            hi = cpsm << 19 | cbp << 5 | csa << 24 | 1u << 29;
            for (k = 0; k < R() % 3; k++) { /* writes into a CLUT's area (its 16 x 16) or near it */
                u32 v = R() % 3 ? kh1_gsmem_read_pixel(cps[R() % 3], cbps[R() % 4], 1, R() % 16, R() % 16) : R();
                kh1_gsmem_write_pixel(cps[R() % 3], cbps[R() % 4] + (R() % 4 ? 0 : R() % 8), 1, R() % 16, R() % 24, v);
            }
            kh1_gsmem_fast(1);
            for (k = 0; k < R() % 3; k++) /* other loads first: another CBP, CPSM, size or CSA, or this one */
                kh1_gsmem_tex0((R() & 1 ? KH1_PSMT8 : KH1_PSMT4) << 20 | 1u << 14,
                               cps[R() % 3] << 19 | (R() % 2 ? cbp : cbps[R() % 4]) << 5 | (R() % 2 ? csa : R() % 16) << 24 | 1u << 29);
            kh1_gsmem_tex0(lo, hi);
            if (R() & 1) kh1_gsmem_tex0(lo, hi); /* again: the buffer holds it already */
            nb = (u32)kh1_gsmem_clut(lo, hi, 0x80, 0x80, pb);
            id_note(nb, pb);
            /* kh1_gsmem_clut's kept answer: the same question again, then another TEXA (CT16's alpha) */
            if (kh1_gsmem_clut(lo, hi, 0x80, 0x80, pc) != (int)nb || memcmp(pc, pb, nb * 4)) fails++;
            id_note(nb, pc);
            id_note((u32)kh1_gsmem_clut(lo, hi, 0x8040, 0x10, pc), pc);
            kh1_gsmem_fast(0);
            kh1_gsmem_tex0(lo, hi);
            kh1_gsmem_clut(lo, hi, 0x8040, 0x10, pd);
            if (memcmp(pc, pd, nb * 4)) fails++;
            na = (u32)kh1_gsmem_clut(lo, hi, 0x80, 0x80, pa);
            loads++;
            hitsame += na == nb && na && memcmp(pa, pb, na * 4) == 0;
            if (na != nb || memcmp(pa, pb, na * 4)) {
                if (fails < 20) printf("gsfast_test: CLUT load %u cpsm %u cbp %04x %s: the kept entries differ\n", it, cpsm, cbp, b8 ? "8-bit" : "4-bit");
                fails++;
            }
        }
        CHECK("the CLUT loads compared", hitsame == loads);
        CHECK("an id's entries are the same each time it comes back", id_bad == 0);
        CHECK("ids come back", id_seen > 3000 && id_again > 1000);
    }
    CHECK("read_rect refuses a PSM the model has not", kh1_gsmem_read_rect(0x3B, 0, 1, 0, 0, 4, 4, rect, 256) == -1);
    printf("gsfast_test: %s (%u sprites both ways, %u drawn; 150 upload runs; 200 rectangles, 200 from the copy; 400 texture scans, %u on a target)\n", fails ? "FAIL" : "PASS", sprites, drawn, hits);
    return fails != 0;
}
