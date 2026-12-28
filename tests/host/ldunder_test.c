/* #516 (host/null/gsmem.c ldunder, docs/gs-worker-ops.md "Two images in one slot"): on made-up pixels (no game data)
 *  - the item menu's pair: a CT32 sheet bound to its kept copy and a CT24 picture that cannot be, in turn into one slot:
 *    from the second round on the picture stores no pixel, its texture's signature hashes no block, and every reader
 *    gets what ldunder=0 gives;
 *  - what must end it: GS memory written under the sheet, by a reader's store of the sheet or by another upload;
 *  - random sequences of bound and stored uploads (every format), reads, signatures, pixel writes, copies, draws and frame copies,
 *    the same with ldunder 0, 1 and 2: every answer and the whole of GS memory are ldunder=0's, the check mode
 *    finds nothing.
 * tests/port_selftest.sh builds it with gsmem.c, and once more with a mutant that forgets GS memory's version (the bytes
 * taken as held whatever was stored): the check mode must count it (argument "mut": exit 0 when it does). */
#include <stdlib.h>
#include <string.h>
#include "common.h"
#include "../../host/null/gsmem.h"
int printf(const char *, ...);
extern int kh1_gsmem_ldunder;
extern u32 kh1_gsmem_und_n[8], kh1_gsmem_image_gen;
extern volatile u32 kh1_gsmem_frames;
int kh1_gsmem_snap_src_block(u32 b, u32 *out);

static int fails;
#define CHECK(name, cond) do { if (!(cond)) { printf("ldunder_test: %s\n", name); fails++; } } while (0)
static u32 rs;
static u32 R(void) { rs = rs * 1103515245u + 12345u; return rs >> 8 ^ rs << 13; }
static u32 H(u32 h, u32 v) { h = (h ^ v) * 0x9E3779B1u; return h ^ h >> 15; }

#define NB 14
static u8 *img[NB]; /* the "kept copies": never written once made */
static u32 bytes_of(u32 psm, u32 n) {
    switch (psm) {
    case KH1_PSMCT32: case KH1_PSMZ32: return n * 4;
    case KH1_PSMCT24: case KH1_PSMZ24: return n * 3;
    case KH1_PSMCT16: case KH1_PSMCT16S: return n * 2;
    case KH1_PSMT8: case KH1_PSMT8H: return n;
    }
    return n / 2;
}
/* gsimage.c load_image from a kept copy of generation gen (0: a send's own bytes): bound: tried as a binding; 1 the same */
static int up(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h, const u8 *s, u32 gen, int bound) {
    u32 n = bytes_of(psm, w * h);
    int r;
    kh1_gsmem_trxdir(0, 0, bp | bw << 16 | psm << 24, 0, x | y << 16, w, h);
    kh1_gsmem_image_gen = gen;
    if (bound) {
        kh1_gsmem_src_tag = gen;
        r = kh1_gsmem_image_src(s, n);
        kh1_gsmem_src_tag = 0;
        if (r) { kh1_gsmem_image_gen = 0; return 2; }
    }
    r = kh1_gsmem_image_same(s, n);
    if (!r) {
        kh1_gsmem_image((const u32 *)(const void *)s, n / 4);
        kh1_gsmem_image_kept(s, n);
    }
    kh1_gsmem_image_gen = 0;
    return r;
}
static u32 tex(u32 psm, u32 bp, u32 bw, u32 tw, u32 th) { return bp | bw << 14 | psm << 20 | tw << 26 | th << 30; }
static u32 ta[1024 * 1024], tb[1024 * 1024];

static void menu_test(int mode) {
    const u32 bp = 0x3600, lo = tex(KH1_PSMCT24, bp, 4, 8, 8), hi = 8 >> 2, ls = tex(KH1_PSMCT32, bp, 4, 8, 8);
    u32 n, z, sig[2], s0[2] = { 0, 0 }, u0[8];
    kh1_gsmem_reset();
    kh1_gsmem_ldunder = mode;
    memset(kh1_gsmem_und_n, 0, sizeof kh1_gsmem_und_n);
    for (n = 0; n < 6; n++) {
        CHECK("menu: the sheet bound", up(KH1_PSMCT32, bp, 4, 0, 0, 256, 256, img[0], 11, 1) == 2);
        CHECK("menu: the sheet's texture", kh1_gsmem_tex_sig(ls, hi, sig));
        up(KH1_PSMCT24, bp, 4, 0, 0, 256, 192, img[1], 12, 1);
        z = kh1_gsmem_sig_lazy();
        CHECK("menu: a signature", kh1_gsmem_tex_sig(lo, hi, sig));
        z = kh1_gsmem_sig_lazy() - z;
        if (!n) { s0[0] = sig[0]; s0[1] = sig[1]; }
        CHECK("menu: the signature stays", s0[0] == sig[0] && s0[1] == sig[1]);
        if (n && mode == 1) CHECK("menu: no block hashed", z == 0);
        if (n && !mode) CHECK("menu: ldunder=0 hashes the picture's blocks", z == 768);
        CHECK("menu: taken so far", kh1_gsmem_und_n[1] == (mode ? n : 0) && kh1_gsmem_und_n[3] == (mode ? n * 768 : 0));
        CHECK("menu: a take", kh1_gsmem_snap_take() >= 0);
    }
    kh1_gsmem_read_rect(KH1_PSMCT24, bp, 4, 0, 0, 256, 192, ta, 256);
    for (n = z = 0; n < 256 * 192; n++) z += ta[n] != (img[1][n * 3] | img[1][n * 3 + 1] << 8 | img[1][n * 3 + 2] << 16);
    CHECK("menu: the picture's pixels", !z);
    /* the sheet stored by a reader, then the picture again: its pages must be stored */
    memcpy(u0, kh1_gsmem_und_n, sizeof u0);
    up(KH1_PSMCT32, bp, 4, 0, 0, 256, 256, img[0], 11, 1);
    kh1_gsmem_read_rect(KH1_PSMCT32, bp, 4, 0, 0, 64, 32, ta, 64); /* (page 0x3600's: GS memory holds the sheet's now) */
    up(KH1_PSMCT32, bp, 4, 0, 0, 256, 256, img[0], 11, 1);
    up(KH1_PSMCT24, bp, 4, 0, 0, 256, 192, img[1], 12, 1);
    if (mode) CHECK("menu: the blocks written under it are stored", kh1_gsmem_und_n[4] - u0[4] == 32 && kh1_gsmem_und_n[2] - u0[2] == 736);
    kh1_gsmem_read_rect(KH1_PSMCT24, bp, 4, 0, 0, 256, 192, ta, 256);
    for (n = z = 0; n < 256 * 192; n++) z += ta[n] != (img[1][n * 3] | img[1][n * 3 + 1] << 8 | img[1][n * 3 + 2] << 16);
    CHECK("menu: the picture's pixels after it", !z);
    /* a palette loaded into one block of the picture's rectangle every round, as the menu's: that block alone is stored */
    for (n = 0; n < 4; n++) {
        up(KH1_PSMCT32, bp, 4, 0, 0, 256, 256, img[0], 11, 1);
        up(KH1_PSMCT32, 0x38F5, 1, 0, 0, 8, 2, img[2] + n * 64, 0, 0);
        memcpy(u0, kh1_gsmem_und_n, sizeof u0);
        z = kh1_gsmem_sig_lazy();
        up(KH1_PSMCT24, bp, 4, 0, 0, 256, 192, img[1], 12, 1);
        CHECK("menu: a signature", kh1_gsmem_tex_sig(lo, hi, sig));
        z = kh1_gsmem_sig_lazy() - z;
        if (mode) CHECK("menu: a palette's block alone is stored", kh1_gsmem_und_n[4] - u0[4] == 1 && kh1_gsmem_und_n[2] - u0[2] == 767);
        if (mode && n) CHECK("menu: and alone hashed", z == 1);
        CHECK("menu: a take", kh1_gsmem_snap_take() >= 0);
    }
    kh1_gsmem_read_rect(KH1_PSMCT24, bp, 4, 0, 0, 256, 192, ta, 256);
    for (n = z = 0; n < 256 * 192; n++) z += ta[n] != (img[1][n * 3] | img[1][n * 3 + 1] << 8 | img[1][n * 3 + 2] << 16);
    CHECK("menu: the picture's pixels after the palettes", !z);
    CHECK("menu: the check mode finds nothing", !kh1_gsmem_und_n[7] && (kh1_gsmem_und_n[6] != 0) == (mode == 2));
}

/* one random step, its answers folded (stamps go on counting over a reset, so from the run's first; of a version, which
 * ldunder numbers otherwise, whether it moved since the same texture's last look) */
static u32 last_op, stamp0, vlast[3][9][3], g[7];
static u32 step(u32 h) {
    static const u32 psms[] = { KH1_PSMCT32, KH1_PSMCT24, KH1_PSMT8, KH1_PSMT4, KH1_PSMCT24, KH1_PSMT8H, KH1_PSMCT16, KH1_PSMT4HL, KH1_PSMZ24 };
    u32 op = R() % 20, k, n, sig[2], lo, hi, v[8], i;
    u32 bp = 0x3600 + (R() % 4 ? 0 : R() % 3 * 0x100);
    last_op = op;
    if (op < 6) { /* a bound upload: one of six fixed ones */
        k = R() % 6;
        switch (k) {
        case 0: case 1: return H(h, up(KH1_PSMCT32, 0x3600, 4, 0, 0, 256, 256, img[k * 2], 100 + k, 1));
        case 2: return H(h, up(KH1_PSMT8, 0x3600, 4, 0, 0, 256, 128, img[3], 103, 1));
        case 3: return H(h, up(KH1_PSMT4, 0x3700, 4, 0, 0, 256, 256, img[4], 104, 1));
        case 4: return H(h, up(KH1_PSMCT32, 0x3640, 2, 64, 32, 64, 64, img[5], 105, 1));
        default: return H(h, up(KH1_PSMCT32, 0x3A00, 4, 0, 0, 128, 64, img[6], 106, 1));
        }
    }
    if (op < 12) { /* one of seven stored ones, matched by generation or by its bytes; now and then other bytes */
        const u32 r = R();
        k = r % 7;
        if ((r >> 12) % 23 == 0) g[k] += 1;
        i = 7 + g[k] % 7;
        n = r >> 8 & 1 ? 1000 + g[k] : 0;
        switch (k) {
        case 0: return H(h, up(KH1_PSMCT24, 0x3600, 4, 0, 0, 256, 192, img[i], n, 1));
        case 1: up(KH1_PSMCT24, 0x3800, 4, 0, 0, 256, 64, img[i], n, 1); break;
        case 2: up(KH1_PSMT8H, 0x3600, 4, 0, 0, 256, 128, img[i], n, 1); break;
        case 3: up(KH1_PSMCT16, 0x3700, 4, 0, 0, 128, 128, img[i], n, 1); break;
        case 4: up(KH1_PSMT4HL, 0x3700, 4, 0, 0, 256, 64, img[i], n, 1); break;
        case 5: up(KH1_PSMCT24, 0x3620, 4, 4, 3, 100, 60, img[i], n, 1); break; /* (part blocks) */
        default: up(KH1_PSMCT32, 0x3900, 4, 0, 0, 64, 64, img[i], n, 0); break;
        }
        return H(h, k);
    }
    n = R() % 9;
    k = 6 + R() % 3;
    lo = tex(psms[n], bp, 4, k, 7);
    hi = 7 >> 2;
    switch (op) {
    case 12: case 13:
        if (!kh1_gsmem_tex_sig(lo, hi, sig)) return h;
        return H(H(h, sig[0]), sig[1]);
    case 14: {
        u32 ver = kh1_gsmem_tex_ver(lo, hi), moved = ver != vlast[(bp - 0x3600) >> 8][n][k - 6];
        vlast[(bp - 0x3600) >> 8][n][k - 6] = ver;
        i = kh1_gsmem_tex_stamp(lo, hi);
        return H(H(h, i ? i - stamp0 : 0), moved);
    }
    case 15: {
        u32 c = 1u << k;
        kh1_gsmem_read_rect(psms[n], bp, 4, 0, 0, c, 32, ta, c);
        for (i = 0; i < c * 32; i++) h = H(h, ta[i]);
        return h;
    }
    case 16: {
        u32 x = R() % 200, y = R() % 100, val = R();
        kh1_gsmem_write_pixel(psms[n], bp, 4, x, y, val);
        return h;
    }
    case 17: { /* a local copy */
        u32 d = 0x3600 + R() % 4 * 0x80;
        kh1_gsmem_trxdir(2, 0x3A00 | 4u << 16 | KH1_PSMCT32 << 24, d | 4u << 16 | KH1_PSMCT32 << 24, 0, 0, 64, 32);
        return h;
    }
    case 18: /* a draw into the slot */
        kh1_gsmem_draw(0x3600 / 32 | 4u << 16 | (R() & 1 ? KH1_PSMCT24 : KH1_PSMCT32) << 24, 0, 0x100, 1, 0 | 255u << 16, 0 | 63u << 16, 0x30000);
        return h;
    default: /* a frame copy, some blocks of it as its reader gets them */
        kh1_gsmem_frames++;
        if (kh1_gsmem_snap_take() < 0) return h;
        for (i = 0; i < 24; i++) {
            static u32 o[64];
            u32 b = 0x3600 + R() % 0x600, j;
            if (!kh1_gsmem_snap_src_block(b, o)) kh1_gsmem_snap_read_block(b, o);
            for (j = 0; j < 64; j++) h = H(h, o[j]);
        }
        return h;
    }
}
static u32 memory(void) {
    u32 b, i, o[64], h = 1;
    for (b = 0x3400; b < 0x4000; b++) {
        kh1_gsmem_read_block(b, o);
        for (i = 0; i < 64; i++) h = H(h, o[i]);
    }
    return h;
}
#define STEPS 1500
#ifndef SEEDS
#define SEEDS 60
#endif
static u32 got[2][STEPS + 1], ops[STEPS + 1];
static void run(u32 seed, int mode, u32 *o) {
    u32 i, h = 1;
    kh1_gsmem_reset();
    kh1_gsmem_ldunder = mode;
    kh1_gsmem_frames = 1000;
    memset(vlast, 0, sizeof vlast);
    for (i = 0; i < 7; i++) g[i] = i + 1;
    kh1_gsmem_snap_take();
    kh1_gsmem_write_pixel(KH1_PSMCT32, 0x3600, 4, 0, 0, 1);
    stamp0 = kh1_gsmem_tex_stamp(tex(KH1_PSMCT32, 0x3600, 4, 3, 3), 0);
    rs = seed * 7919 + 17;
    for (i = 0; i < STEPS; i++) {
        h = step(h);
        if (i % 251 == 250) h = H(h, memory());
        o[i] = h;
        ops[i] = last_op;
    }
    o[STEPS] = memory();
}

int main(int argc, char **argv) {
    u32 i, j, s, m, taken = 0, put = 0, chk = 0;
    int mut = argc > 1 && !strcmp(argv[1], "mut");
    rs = 5;
    for (i = 0; i < NB; i++) {
        img[i] = malloc(256 * 256 * 4 + 16);
        for (j = 0; j < 256 * 256 * 4; j++) img[i][j] = (u8)(R() >> 7);
    }
    kh1_gsmem_texsrc = kh1_gsmem_snapsrc = 1;
    if (!mut) for (m = 0; m < 3; m++) menu_test((int)m);
    run(1, 0, got[0]); /* (the kept pool and the bindings outlive a reset: no run is the first) */
    for (s = 1; s <= SEEDS; s++) {
        run(s, 0, got[0]);
        for (m = mut ? 2 : 1; m < 3; m++) {
            memset(kh1_gsmem_und_n, 0, sizeof kh1_gsmem_und_n);
            run(s, (int)m, got[1]);
            if (m == 1) taken += kh1_gsmem_und_n[2], put += kh1_gsmem_und_n[4];
            else chk += kh1_gsmem_und_n[7];
            for (i = 0; i <= STEPS && got[0][i] == got[1][i]; i++) ;
            if (i <= STEPS) {
                printf("ldunder_test: seed %u, ldunder=%u: other than ldunder=0's from step %u (operation %u)\n", s, m, i, ops[i]);
                fails++;
            }
            if (m == 2 && kh1_gsmem_und_n[7] && !mut) {
                printf("ldunder_test: seed %u: the check mode counts %u of %u\n", s, kh1_gsmem_und_n[7], kh1_gsmem_und_n[6]);
                fails++;
            }
        }
    }
    if (mut) {
        printf("ldunder_test: the mutant: the check mode counts %u blocks\n", chk);
        return chk ? 0 : 1;
    }
    CHECK("random: blocks taken and blocks stored", taken > SEEDS * 500 && put > SEEDS * 50);
    printf("ldunder_test: %d failures; %u random sequences of %u steps with ldunder 0, 1, 2 (%u blocks taken by 1, %u stored)\n", fails, SEEDS, STEPS, taken, put);
    return fails != 0;
}
