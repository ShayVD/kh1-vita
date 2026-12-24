/* host/null/gsimage.c, the null platform's image loads and stores (session 101, vita-port-plan 5.1an's
 * contract), on made-up pixels in the GS memory model (no game data): tests/port_selftest.sh builds it with
 * gcc -m32 when that works.  Under a wide view (kh1_gs_view, KH1_HOST_WIDE's margin) every store must
 * still hand main memory the PS2's shapes: the target 512 x 384 CT24 is 0x90000 bytes, 0x600 a row;
 * the capture at 0x3600 256 x 192 is 0x24000; and a load of the same bytes puts the pixels back. */
#include "common.h"
#include "platform/gs.h"
#include "../../host/null/gsregs.h"
#include "../../host/null/gsmem.h"
#include "../../host/null/gsqueue.h"

int printf(const char *, ...);
void *memset(void *, int, __SIZE_TYPE__);

int kh1_host_trace = 2;

#define GUARD 0x5A
static u8 buf[0x90000 + 64];
static u32 pk[28];      /* a sceGsStoreImage's 0x70 bytes */
static u32 lpk[24 + 4]; /* a sceGsLoadImage's 0x60, and a guard */

/* stage 4 finish (ldtrust): the game's frame, which the large uploads' trust counts (vu1_none.c's weak one is 0) */
static unsigned long t_frame;
unsigned long kh1_host_frame(void) { return t_frame; }

static int checks, fails;
#define CHECK(name, cond) do { checks++; if (!(cond)) { printf("gsimage_test: %s\n", name); fails++; } } while (0)

/* #427 (smapskip): an op that holds the GS worker until sm_gate is set, and #423's check's hook: the worker let go and
 * run dry between that check's scratch write and its compare */
int usleep(unsigned);
static volatile int sm_gate;
static void w_gate(const u32 *a, const u32 *d, u32 n) {
    (void)a;
    (void)d;
    (void)n;
    while (!sm_gate) usleep(50);
}
static void sm_let_go(void) {
    sm_gate = 1;
    kh1_gsq_sync();
}
static void sm_load(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h, void *src) {
    PlatGsSetDefLoadImage(lpk, (short)bp, (short)bw, (short)psm, (short)x, (short)y, (short)w, (short)h);
    PlatGsExecLoadImage(lpk, src);
}
void kh1_gs_smap_gif(const u32 *n);
void kh1_gs_smap_gif_w(const u32 *d, u32 cnt);
static void w_gif(const u32 *a, const u32 *d, u32 n) {
    (void)a;
    kh1_gs_smap_gif_w(d, n / 2);
}

static u32 pat(u32 x, u32 y, u32 salt) { return (x * 0x9E37u ^ y * 0x7F4Au ^ salt) & 0xFFFFFF; }

static void fill(u32 psm, u32 bp, u32 bw, u32 w, u32 h, u32 salt) {
    u32 x, y;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) kh1_gsmem_write_pixel(psm, bp, bw, x, y, pat(x, y, salt));
}

/* stores w x h at block bp into buf; returns the bytes written (the first guard byte left) */
static u32 store(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h) {
    u32 n = 0;
    memset(buf, GUARD, sizeof buf);
    memset(pk, 0xEE, sizeof pk);
    PlatGsSetDefStoreImage(pk, (short)bp, (short)bw, (short)psm, (short)x, (short)y, (short)w, (short)h);
    PlatGsExecStoreImage(pk, buf);
    for (n = sizeof buf; n && buf[n - 1] == GUARD; n--) {}
    return n;
}

int main(void) {
    u32 x, y, n, ok;

    { /* 2026-11-14: the checks below are of imgtrust's own period (a missed change seen within 8 frames): the whole
       * compare's back-off (ldback=, 64 the default) is off here and has its own test (ldback_test.c) */
        extern int kh1_gs_ldback;
        kh1_gs_ldback = 0;
    }
    kh1_gs_reset();
    kh1_gs_view(-1325, 10842); /* the Vita's 960:544: canvas -82.8 .. 594.8 (KH1_HOST_WIDE=1) */

    /* the packets' shape: libgraph's, so a packet the game keeps in data reads the same */
    memset(pk, 0xEE, sizeof pk);
    PlatGsSetDefStoreImage(pk, 0x1A00, 8, KH1_PSMCT24, 0, 0, 512, 384);
    CHECK("store packet: A+D tag NLOOP 5", (pk[4] & 0x7FFF) == 5 && pk[6] == 0xE);
    CHECK("store packet: BITBLTBUF source", pk[8] == (0x1A00 | 8 << 16 | KH1_PSMCT24 << 24) && pk[9] == 0 && pk[10] == 0x50);
    CHECK("store packet: TRXREG", pk[16] == 512 && pk[17] == 384 && pk[18] == 0x52);
    CHECK("store packet: TRXDIR 1 last, in 0x70 bytes", pk[24] == 1 && pk[26] == 0x53);
    memset(lpk, 0xEE, sizeof lpk);
    PlatGsSetDefLoadImage(lpk, 0xE00, 8, KH1_PSMCT24, 0, 0, 512, 192);
    CHECK("load packet: BITBLTBUF destination", lpk[4] == 0 && lpk[5] == (0xE00 | 8 << 16 | KH1_PSMCT24 << 24));
    CHECK("load packet: TRXDIR 0, IMAGE tag, 0x60 bytes", lpk[16] == 0 && lpk[18] == 0x53 && lpk[21] >> 26 == 2 &&
                                                         lpk[24] == 0xEEEEEEEE);

    /* capture.c func_00109d98: the target 0x1A00, FBW 8, CT24, 512 x 384 -> D_00F20000 */
    fill(KH1_PSMCT32, 0x1A00, 8, 512, 384, 0xA00000); /* the top byte must not reach main memory */
    for (y = 0; y < 384; y++) kh1_gsmem_write_pixel(KH1_PSMCT32, 0x1A00, 8, 0, y, pat(0, y, 0xA00000) | 0x80000000u);
    n = store(KH1_PSMCT24, 0x1A00, 8, 0, 0, 512, 384);
    CHECK("target: 0x90000 bytes", n == 0x90000);
    for (ok = 1, y = 0; y < 384; y++)
        for (x = 0; x < 512; x += 7) {
            const u8 *p = buf + y * 0x600 + x * 3;
            ok &= (u32)(p[0] | p[1] << 8 | p[2] << 16) == pat(x, y, 0xA00000);
        }
    CHECK("target: 0x600 a row, 3 bytes a pixel, RGB without the alpha byte", ok);

    /* the stored frame back into the Z area as two 512 x 192 halves (func_00109cd0), read as CT24 */
    PlatGsSetDefLoadImage(lpk, 0xE00, 8, KH1_PSMCT24, 0, 0, 512, 192);
    PlatGsExecLoadImage(lpk, buf);
    PlatGsSetDefLoadImage(lpk, 0x1400, 8, KH1_PSMCT24, 0, 0, 512, 192);
    PlatGsExecLoadImage(lpk, buf + 0x48000);
    for (ok = 1, y = 0; y < 384; y += 3)
        for (x = 0; x < 512; x += 5)
            ok &= kh1_gsmem_read_pixel(KH1_PSMCT24, y < 192 ? 0xE00 : 0x1400, 8, x, y % 192) == pat(x, y, 0xA00000);
    CHECK("the halves loaded back: the same pixels", ok && kh1_gsmem_stats()->extra == 0);

    /* an odd source address (the load copies through words) */
    PlatGsSetDefLoadImage(lpk, 0x3A00, 1, KH1_PSMCT24, 0, 0, 16, 16);
    PlatGsExecLoadImage(lpk, buf + 1);
    ok = kh1_gsmem_read_pixel(KH1_PSMCT24, 0x3A00, 1, 0, 0) == (u32)(buf[1] | buf[2] << 8 | buf[3] << 16) &&
         kh1_gsmem_read_pixel(KH1_PSMCT24, 0x3A00, 1, 15, 15) == (u32)(buf[766] | buf[767] << 8 | buf[768] << 16);
    CHECK("load from an unaligned source", ok);

    /* capture.c func_0010a3e8: the half-size capture 0x3600, FBW 4, 256 x 192 -> 0x24000 bytes */
    fill(KH1_PSMCT24, 0x3600, 4, 256, 192, 0x330000);
    n = store(KH1_PSMCT24, 0x3600, 4, 0, 0, 256, 192);
    CHECK("capture: 0x24000 bytes", n == 0x24000);
    CHECK("capture: 0x300 a row", (u32)(buf[191 * 0x300 + 255 * 3] | buf[191 * 0x300 + 255 * 3 + 1] << 8 |
                                        buf[191 * 0x300 + 255 * 3 + 2] << 16) == pat(255, 191, 0x330000));

    /* kelnscls: the Z buffer, PSMZ24, a box at (100, 60) 24 x 8 -> 3 bytes a pixel, w8 a row */
    fill(KH1_PSMZ24, 0x0E00, 8, 512, 128, 0x123000);
    n = store(KH1_PSMZ24, 0x0E00, 8, 100, 60, 24, 8);
    CHECK("Z24 box: 24 x 8 x 3 bytes", n == 24 * 8 * 3);
    CHECK("Z24 box: the rectangle's own pixels", (u32)(buf[(7 * 24 + 23) * 3] | buf[(7 * 24 + 23) * 3 + 1] << 8 |
                                                       buf[(7 * 24 + 23) * 3 + 2] << 16) == pat(123, 67, 0x123000));

    /* session 102: once a draw has gone through that Z buffer (ZTE on, ZMSK off) the model holds no
     * depth there: the box reads 0, so the flare's count (z < the light's) sees every pixel */
    kh1_gsmem_draw(0xD0 | 8 << 16, 0, 0x70 | 1 << 24, 0, 511 << 16, 383 << 16, 1 << 16);
    CHECK("Z24 drawn: the page is a draw's", kh1_gsmem_drawn(KH1_PSMZ24, 0x0E00, 8, 100, 60));
    n = store(KH1_PSMZ24, 0x0E00, 8, 100, 60, 24, 8);
    for (ok = n == 24 * 8 * 3, x = 0; x < n; x++) ok &= buf[x] == 0;
    CHECK("Z24 drawn: the box reads 0, the farthest", ok);
    kh1_gsmem_write_pixel(KH1_PSMZ24, 0x0E00, 8, 100, 60, 0x654321);
    n = store(KH1_PSMZ24, 0x0E00, 8, 100, 60, 24, 8);
    /* a write gives its page (64 x 32) back to the model: rows 60-63 are the model's, 64-67 still a draw's */
    CHECK("Z24 written after the draw: the model's bytes again, by page", n == 24 * 8 * 3 &&
          (u32)(buf[0] | buf[1] << 8 | buf[2] << 16) == 0x654321 &&
          (u32)(buf[(3 * 24 + 23) * 3] | buf[(3 * 24 + 23) * 3 + 1] << 8 | buf[(3 * 24 + 23) * 3 + 2] << 16) == pat(123, 63, 0x123000) &&
          (u32)(buf[(4 * 24) * 3] | buf[(4 * 24) * 3 + 1] << 8 | buf[(4 * 24) * 3 + 2] << 16) == 0);
    /* a colour target the draws wrote keeps the model's bytes (the flat and textured sprites are drawn) */
    CHECK("CT24 of a drawn page: not zeroed", kh1_gsmem_read_pixel(KH1_PSMCT24, 0x1A00, 8, 5, 5) == pat(5, 5, 0xA00000));

    /* menubg func_0020a8f0: the display, CT32, 16 x 1 at (256, 4) */
    fill(KH1_PSMCT32, 0, 8, 512, 8, 0x456000);
    n = store(KH1_PSMCT32, 0, 8, 256, 4, 16, 1);
    CHECK("display: 16 CT32 pixels", n == 64 && (u32)(buf[0] | buf[1] << 8 | buf[2] << 16) == pat(256, 4, 0x456000));

    /* the same with the 4:3 view: the shapes do not depend on it */
    kh1_gs_view(0, 8192);
    n = store(KH1_PSMCT24, 0x1A00, 8, 0, 0, 512, 384);
    CHECK("target under 4:3: 0x90000 bytes", n == 0x90000);

    /* session 147d: the large uploads on the worker (gsimage.c load_big): with the queue on, 12 CT32 rectangles of
     * 128 x 128 (64 KiB, LOAD_HERE) loaded again and again, each time its bytes the same, one byte changed, or back
     * again, with pixel writes into the rectangles between (the kept bytes no longer GS memory's), more rectangles
     * than load_big keeps; GS memory after each against the bytes loaded */
    /* stage 4 part 2: under ldsrc 1 / 0 with texsrc 1, 2 and 0 (bound to the kept copy, the old path, check mode), the
     * frame copy taken at each check and read back (kh1_gsmem_snap_read_rect: its notes decoded) as GS memory is */
    {
        static u8 src[12][0x10000];
        static u32 row[128];
        static const int modes[5][2] = { { 1, 1 }, { 0, 1 }, { 1, 2 }, { 1, 0 }, { 1, 1 } };
        extern int kh1_gs_ldsrc;
        extern u32 kh1_gs_ld_src, kh1_gs_ld_drops;
        u32 it, r, rs = 147, bad = 0, sbad = 0, m, ld0 = kh1_gs_ld_src, dr0 = kh1_gs_ld_drops, nsrc = 0, srcbad = 0;
        CHECK("the queue starts", kh1_gsq_start(1u << 20) == 0);
        for (r = 0; r < 12; r++)
            for (x = 0; x < 0x10000; x++) src[r][x] = (u8)(pat(x, r, 0x147) >> 3);
        for (m = 0; m < 5; m++) {
            kh1_gsq_sync();
            kh1_gs_ldsrc = modes[m][0];
            kh1_gsmem_texsrc = modes[m][1];
            for (it = 0; it < 400; it++) {
                u32 k, bp;
                rs = rs * 1103515245u + 12345u;
                r = it < 24 ? it % 12 : (rs >> 16) % (it & 64 ? 12 : 4);
                bp = 0x1000 + r * 0x100; /* 128 x 128 CT32 = 0x100 blocks */
                k = rs >> 8 & 7;
                if (k == 0) src[r][(rs >> 4) & 0xFFFF] ^= 0x40; /* a byte changed */
                if (k == 1) kh1_gsmem_write_pixel(KH1_PSMCT32, bp, 2, rs >> 5 & 127, rs >> 12 & 127, rs);
                PlatGsSetDefLoadImage(lpk, (short)bp, 2, KH1_PSMCT32, 0, 0, 128, 128);
                PlatGsExecLoadImage(lpk, src[r]);
                if (k == 2) src[r][(rs >> 4) & 0xFFFF] ^= 0x10; /* changed after the call: the copy was taken */
                if (it % 7 == 0 || k == 2) {
                    u32 snap = it % 2;
                    kh1_gsq_sync();
                    if (snap) { /* (the frame copy first: its notes, then GS memory's reads) */
                        kh1_gsmem_snap_take();
                        for (y = 0; y < 128; y += 8) /* stage 4 finish (pendsrc): a noted block read from its source */
                            for (x = 0; x < 128; x += 8) {
                                u32 sw, b = kh1_gsmem_addr(KH1_PSMCT32, bp, 2, x, y) >> 6, ly, lx;
                                const u32 *sp = kh1_gsmem_snap_src32(b, &sw);
                                if (!sp) continue;
                                nsrc++;
                                for (ly = 0; ly < 8; ly++)
                                    for (lx = 0; lx < 8; lx++) {
                                        u32 o = ((y + ly) * 128 + x + lx) * 4;
                                        u32 v = src[r][o] | src[r][o + 1] << 8 | src[r][o + 2] << 16 | (u32)src[r][o + 3] << 24;
                                        if (k == 2 && o <= ((rs >> 4) & 0xFFFF) && ((rs >> 4) & 0xFFFF) < o + 4)
                                            v ^= 0x10u << ((rs >> 4) & 3) * 8;
                                        srcbad += sp[ly * sw + lx] != v;
                                    }
                            }
                    }
                    for (y = 0; y < 128; y += 3) {
                        if (snap) kh1_gsmem_snap_read_rect(KH1_PSMCT32, bp, 2, 0, y, 128, 1, row, 128);
                        for (x = 0; x < 128; x += 1) {
                            u32 o = (y * 128 + x) * 4, v = src[r][o] | src[r][o + 1] << 8 | src[r][o + 2] << 16 | (u32)src[r][o + 3] << 24;
                            if (k == 2 && o <= ((rs >> 4) & 0xFFFF) && ((rs >> 4) & 0xFFFF) < o + 4) v ^= 0x10u << ((rs >> 4) & 3) * 8;
                            if (snap) sbad += row[x] != v;
                            bad += kh1_gsmem_read_pixel(KH1_PSMCT32, bp, 2, x, y) != v;
                        }
                    }
                    if (k == 2) src[r][(rs >> 4) & 0xFFFF] ^= 0x10;
                }
            }
        }
        kh1_gsq_sync();
        CHECK("the large uploads on the worker: GS memory as the bytes loaded", bad == 0);
        CHECK("the large uploads on the worker: the frame copy as the bytes loaded", sbad == 0);
        CHECK("pendsrc: the frame copy's notes read from their source as loaded", nsrc > 50 && srcbad == 0);
        CHECK("ldsrc: large uploads bound to their kept copy", kh1_gs_ld_src - ld0 > 100);
        CHECK("ldsrc: kept copies replaced, not overwritten", kh1_gs_ld_drops - dr0 > 20);
        CHECK("ldsrc: replaced copies freed", kh1_gsmem_src_freed > 20);
        printf("gsimage_test: ldsrc: %u large uploads bound, %u copies replaced, %u freed, %u frame copy notes decoded, %u "
               "noted blocks read from their source\n", kh1_gs_ld_src - ld0, kh1_gs_ld_drops - dr0, kh1_gsmem_src_freed,
               kh1_gsmem_snp_put, nsrc);
    }

    /* stage 4 finish (gsimage.c ldtrust): a 64 KiB upload again and again, a frame each, its source taken as the same by
     * its sample once 60 quiet frames passed (compared whole one frame in imgtrust's 8).  A change in a sampled word is
     * seen at once; one the sample misses is seen at the next whole compare, and the source is never trusted again; a GS
     * store into the source stops the trust; check mode (2) compares every time and counts what the sample missed */
    {
        static u8 ts[4][0x10000];
        extern int kh1_gs_ldtrust, kh1_gs_ldsrc;
        extern u32 kh1_gs_ld_trusted, kh1_gs_ld_trust_full, kh1_gs_ld_trust_bad, kh1_gs_ld_trust_vol;
        u32 i, f, tr0, caught = 0, bad = 0, vol0 = kh1_gs_ld_trust_vol;
#define TLOAD(bp, s) do { PlatGsSetDefLoadImage(lpk, (short)(bp), 2, KH1_PSMCT32, 0, 0, 128, 128); \
                          PlatGsExecLoadImage(lpk, (s)); } while (0)
#define TWORD(bp, s, x) (kh1_gsmem_read_pixel(KH1_PSMCT32, (bp), 2, (x), 0) == \
                         ((s)[(x) * 4] | (s)[(x) * 4 + 1] << 8 | (s)[(x) * 4 + 2] << 16 | (u32)(s)[(x) * 4 + 3] << 24))
        kh1_gsq_sync();
        kh1_gs_ldsrc = 0;
        kh1_gsmem_texsrc = 1;
        kh1_gs_ldtrust = 1;
        for (i = 0; i < 4; i++)
            for (x = 0; x < 0x10000; x++) ts[i][x] = (u8)(pat(x, i, 0x51) >> 5);
        t_frame = 1000;
        for (f = 0; f < 80; f++, t_frame++) TLOAD(0x2000, ts[0]);
        kh1_gsq_sync();
        CHECK("ldtrust: repeats taken by their sample", kh1_gs_ld_trusted > 50);
        CHECK("ldtrust: GS memory holds the source", TWORD(0x2000, ts[0], 0) && TWORD(0x2000, ts[0], 1));
        ts[0][0] ^= 0x40; /* a sampled word (the first): seen at once */
        TLOAD(0x2000, ts[0]);
        kh1_gsq_sync();
        CHECK("ldtrust: a change in a sampled word seen at once", TWORD(0x2000, ts[0], 0));
        CHECK("ldtrust: and that source found changed in place", kh1_gs_ld_trust_vol == vol0 + 1);
        for (f = 0; f < 20; f++, t_frame++) TLOAD(0x2300, ts[3]);
        tr0 = kh1_gs_ld_trusted;
        ts[3][4] ^= 0x40; /* word 1: not sampled, seen at the next whole compare */
        for (f = 0; f < 9 && !caught; f++, t_frame++) {
            TLOAD(0x2300, ts[3]);
            kh1_gsq_sync();
            caught = TWORD(0x2300, ts[3], 1);
        }
        CHECK("ldtrust: the source was taken by its sample before that", kh1_gs_ld_trusted > tr0);
        CHECK("ldtrust: a change the sample misses seen within imgtrust's frames", caught);
        CHECK("ldtrust: that source found changed in place", kh1_gs_ld_trust_vol == vol0 + 2);
        tr0 = kh1_gs_ld_trusted;
        for (f = 0; f < 30; f++, t_frame++) TLOAD(0x2300, ts[3]);
        CHECK("ldtrust: a source changed in place never trusted again", kh1_gs_ld_trusted == tr0);
        for (f = 0; f < 20; f++, t_frame++) TLOAD(0x2100, ts[1]);
        tr0 = kh1_gs_ld_trusted;
        for (f = 0, bad = 0; f < 2; f++, t_frame++) { /* (two frames: one of them is not the whole compare's) */
            void kh1_gsmem_stored(const void *dst, u32 bytes);
            kh1_gsmem_stored(ts[1] + 0x8000, 16); /* a GS store into it: compared whole until found the same again */
            ts[1][4 + f * 4] ^= 0x40;
            TLOAD(0x2100, ts[1]);
            kh1_gsq_sync();
            bad += !TWORD(0x2100, ts[1], 1 + f);
        }
        CHECK("ldtrust: a source a GS store wrote compared whole", kh1_gs_ld_trusted == tr0 && !bad);
        bad = 0;
        kh1_gs_ldtrust = 2;
        for (f = 0; f < 20; f++, t_frame++) TLOAD(0x2200, ts[2]);
        tr0 = kh1_gs_ld_trust_bad;
        for (f = 0; f < 8; f++, t_frame++) {
            ts[2][4 + f * 4] ^= 0x40; /* (unsampled words, a new one each frame) */
            TLOAD(0x2200, ts[2]);
            kh1_gsq_sync();
            bad += !TWORD(0x2200, ts[2], 1 + f);
        }
        CHECK("ldtrust=2: every upload compared, GS memory always the source", bad == 0);
        CHECK("ldtrust=2: the sample's misses counted", kh1_gs_ld_trust_bad > tr0);
        printf("gsimage_test: ldtrust: %u taken by their sample, %u compared whole, %u missed in check mode, %u changed in place\n",
               kh1_gs_ld_trusted, kh1_gs_ld_trust_full, kh1_gs_ld_trust_bad, kh1_gs_ld_trust_vol);
        kh1_gs_ldtrust = 1;
#undef TLOAD
#undef TWORD
    }

    /* stage 4 finish (gsimage.c ldsmall): a 4 KiB upload (copied into the ring, a new address each time) from the same
     * buffer, a worker frame each: taken as the same by its dense sample once 60 quiet frames passed; a change the
     * sample misses (word 17 of 1,024: the sample takes the first and last 16 words and one in 16) seen within
     * imgtrust's 8 frames; check mode (2) compares the trusted too and counts the miss */
    {
        static u8 sb[2][0x1000];
        extern int kh1_gs_ldsmall;
        extern volatile u32 kh1_gsmem_frames;
        u32 f, tr0, caught = 0, i, bad = 0, wf;
#define SLOAD(bp, s) do { PlatGsSetDefLoadImage(lpk, (short)(bp), 1, KH1_PSMCT32, 0, 0, 32, 32); \
                          PlatGsExecLoadImage(lpk, (s)); } while (0)
#define SWORD(bp, s, x) (kh1_gsmem_read_pixel(KH1_PSMCT32, (bp), 1, (x) & 31, (x) >> 5) == \
                         ((s)[(x) * 4] | (s)[(x) * 4 + 1] << 8 | (s)[(x) * 4 + 2] << 16 | (u32)(s)[(x) * 4 + 3] << 24))
        extern int kh1_gs_ldgen;
        kh1_gsq_sync();
        kh1_gs_ldgen = 0; /* (the worker's own check: ldgen below keeps them on the game thread) */
        kh1_gs_ldsmall = 1;
        for (i = 0; i < 2; i++)
            for (x = 0; x < 0x1000; x++) sb[i][x] = (u8)(pat(x, i, 0x5a) >> 4);
        kh1_gsmem_frames = 5000;
        for (f = 0; f < 80; f++) {
            SLOAD(0x2800, sb[0]);
            kh1_gsq_sync();
            kh1_gsmem_frames++;
        }
        CHECK("ldsmall: small repeats taken by their sample", kh1_gsmem_small_trusted > 50);
        tr0 = kh1_gsmem_small_trusted;
        sb[0][17 * 4] ^= 0x40;
        for (f = 0; f < 9 && !caught; f++) {
            SLOAD(0x2800, sb[0]);
            kh1_gsq_sync();
            kh1_gsmem_frames++;
            caught = SWORD(0x2800, sb[0], 17);
        }
        CHECK("ldsmall: a change the sample misses seen within imgtrust's frames", caught && kh1_gsmem_small_trusted > tr0);
        sb[0][0] ^= 0x40; /* a sampled word: at once */
        SLOAD(0x2800, sb[0]);
        kh1_gsq_sync();
        CHECK("ldsmall: a sampled change seen at once", SWORD(0x2800, sb[0], 0));
        kh1_gs_ldsmall = 2;
        for (f = 0, wf = 0; f < 70; f++, kh1_gsmem_frames++) { /* (wf: a frame it was compared whole, imgtrust's turn) */
            u32 t = kh1_gsmem_small_trusted;
            SLOAD(0x2900, sb[1]);
            kh1_gsq_sync();
            if (f > 10 && kh1_gsmem_small_trusted == t) wf = kh1_gsmem_frames;
        }
        if (!((kh1_gsmem_frames - wf) % 8)) kh1_gsmem_frames++; /* (the change on a frame the sample answers) */
        tr0 = kh1_gsmem_small_bad;
        for (f = 0; f < 8; f++, kh1_gsmem_frames++) {
            sb[1][(20 + f) * 4] ^= 0x40;
            SLOAD(0x2900, sb[1]);
            kh1_gsq_sync();
            bad += !SWORD(0x2900, sb[1], 20 + f);
        }
        CHECK("ldsmall=2: GS memory always the source", bad == 0);
        CHECK("ldsmall=2: the sample's misses counted", kh1_gsmem_small_bad > tr0);
        printf("gsimage_test: ldsmall: %u small uploads taken by their sample, %u missed in check mode\n",
               kh1_gsmem_small_trusted, kh1_gsmem_small_bad);
        kh1_gs_ldsmall = 1;
#undef SLOAD
#undef SWORD
    }

    /* stage 7 (gsimage.c ldgen): the small loads kept on the game thread, handed to the worker by generation.  A 4 KiB
     * load again and again (a game frame each) is taken as the same by its dense sample once 60 quiet frames passed, with
     * no sample or compare on the worker; a change the sample misses is seen within imgtrust's frames, a sampled one at
     * once; the source changed right after the load (before the worker ran it) still leaves the bytes loaded; a random
     * stream over rectangles a draw also writes leaves GS memory the source after every load (imgtrust=1: compared
     * whole); more keys than the table holds, and more bytes than its budget, are evicted and still loaded right;
     * ldgen=2 compares the trusted too and counts the miss */
    {
        static u8 gb[4][0x8000];
        extern int kh1_gs_ldgen, kh1_gs_ldsmall;
        extern u32 kh1_gs_lg_trusted, kh1_gs_lg_bad, kh1_gs_lg_new, kh1_gs_lg_evict, kh1_gs_lg_same;
        u32 f, i, tr0, w0, caught = 0, bad = 0, it, rs = 77;
#define GLOAD(bp, bw, w, h, s) do { PlatGsSetDefLoadImage(lpk, (short)(bp), (short)(bw), KH1_PSMCT32, 0, 0, (short)(w), (short)(h)); \
                                    PlatGsExecLoadImage(lpk, (s)); } while (0)
#define GWORD(bp, bw, w, s, x) (kh1_gsmem_read_pixel(KH1_PSMCT32, (bp), (bw), (x) % (w), (x) / (w)) == \
                                ((s)[(x) * 4] | (s)[(x) * 4 + 1] << 8 | (s)[(x) * 4 + 2] << 16 | (u32)(s)[(x) * 4 + 3] << 24))
        kh1_gsq_sync();
        kh1_gs_ldgen = 1;
        kh1_gs_ldsmall = 1;
        for (i = 0; i < 4; i++)
            for (x = 0; x < 0x8000; x++) gb[i][x] = (u8)(pat(x, i, 0x6e) >> 4);
        w0 = kh1_gsmem_small_trusted;
        t_frame = 3000;
        for (f = 0; f < 80; f++, t_frame++) GLOAD(0x2a00, 1, 32, 32, gb[0]);
        kh1_gsq_sync();
        CHECK("ldgen: repeats taken by their sample on the game thread", kh1_gs_lg_trusted > 50);
        CHECK("ldgen: no sample on the worker", kh1_gsmem_small_trusted == w0);
        for (x = 0, bad = 0; x < 1024; x++) bad += !GWORD(0x2a00, 1, 32, gb[0], x);
        CHECK("ldgen: GS memory holds the source", bad == 0);
        tr0 = kh1_gs_lg_trusted;
        gb[0][17 * 4] ^= 0x40; /* (word 17: not in the dense sample) */
        for (f = 0; f < 9 && !caught; f++, t_frame++) {
            GLOAD(0x2a00, 1, 32, 32, gb[0]);
            kh1_gsq_sync();
            caught = GWORD(0x2a00, 1, 32, gb[0], 17);
        }
        CHECK("ldgen: a change the sample misses seen within imgtrust's frames", caught && kh1_gs_lg_trusted > tr0);
        for (f = 0; f < 3; f++, t_frame++) GLOAD(0x2a00, 1, 32, 32, gb[0]);
        gb[0][0] ^= 0x40; /* a sampled word: at once */
        GLOAD(0x2a00, 1, 32, 32, gb[0]);
        kh1_gsq_sync();
        CHECK("ldgen: a sampled change seen at once", GWORD(0x2a00, 1, 32, gb[0], 0));
        /* the source changed right after the load is put: the worker loads the bytes as they were */
        for (f = 0; f < 4; f++) {
            u32 was = gb[1][8], ok = 1;
            GLOAD(0x2b00, 1, 32, 32, gb[1]);
            gb[1][8] ^= 0x5a;
            kh1_gsq_sync();
            ok = (kh1_gsmem_read_pixel(KH1_PSMCT32, 0x2b00, 1, 2, 0) & 0xFF) == was;
            CHECK("ldgen: the bytes as they were when loaded", ok);
            t_frame++;
        }
        /* a random stream: 6 rectangles of 32 x 32 to 64 x 64, 4 sources changed in random words, draws' pixels written
         * into the rectangles between, GS memory checked whole after each load (imgtrust=1: every load compared) */
        {
            extern int kh1_gsmem_imgtrust;
            int it0 = kh1_gsmem_imgtrust;
            static const u32 rw[6] = { 32, 64, 32, 64, 64, 32 }, rh[6] = { 32, 32, 64, 64, 16, 8 };
            kh1_gsmem_imgtrust = 1;
            for (it = 0, bad = 0; it < 600; it++) {
                u32 r, sidx, bp, n;
                rs = rs * 1103515245u + 12345u;
                r = (rs >> 16) % 6;
                sidx = (rs >> 8) % 4;
                bp = 0x3000 + r * 0x40;
                if ((rs >> 20 & 7) == 0) gb[sidx][(rs >> 4) % (rw[r] * rh[r] * 4)] ^= 0x11;
                if ((rs >> 23 & 7) == 1) {
                    kh1_gsq_sync();
                    kh1_gsmem_write_pixel(KH1_PSMCT32, bp, rw[r] / 64 ? rw[r] / 64 : 1, (rs >> 3) % rw[r], (rs >> 9) % rh[r], rs);
                }
                GLOAD(bp, rw[r] / 64 ? rw[r] / 64 : 1, rw[r], rh[r], gb[sidx]);
                kh1_gsq_sync();
                for (n = 0; n < rw[r] * rh[r]; n++) bad += !GWORD(bp, rw[r] / 64 ? rw[r] / 64 : 1, rw[r], gb[sidx], n);
                if (it % 50 == 0) t_frame++;
            }
            CHECK("ldgen: a random stream with draws between leaves GS memory the source", bad == 0);
            kh1_gsmem_imgtrust = it0;
        }
        /* more keys than the table (256) and more bytes than its budget (8 MiB): 300 rectangles of 32 KiB, twice */
        {
            u32 e0 = kh1_gs_lg_evict, pass;
            for (pass = 0, bad = 0; pass < 2; pass++)
                for (it = 0; it < 300; it++) {
                    u32 bp = 0x0 + (it % 50) * 0x80, s = it & 3;
                    gb[s][it & 0x7fff] ^= (u8)(1 + pass); /* (each its own bytes) */
                    PlatGsSetDefLoadImage(lpk, (short)bp, 1, KH1_PSMCT32, 0, (short)(it / 50 * 128), 64, 128);
                    PlatGsExecLoadImage(lpk, gb[s]);
                    if (it % 37 == 0) {
                        kh1_gsq_sync();
                        bad += kh1_gsmem_read_pixel(KH1_PSMCT32, bp, 1, (it & 0x7fff) / 4 % 64, it / 50 * 128 + (it & 0x7fff) / 256) !=
                               (gb[s][(it & 0x7fff) & ~3u] | gb[s][((it & 0x7fff) & ~3u) + 1] << 8 |
                                gb[s][((it & 0x7fff) & ~3u) + 2] << 16 | (u32)gb[s][((it & 0x7fff) & ~3u) + 3] << 24);
                    }
                }
            kh1_gsq_sync();
            CHECK("ldgen: keys evicted (table and budget)", kh1_gs_lg_evict > e0 + 100);
            CHECK("ldgen: evicted keys still loaded right", bad == 0);
        }
        /* ldgen=2: the trusted compared whole too, the miss counted and loaded */
        kh1_gs_ldgen = 2;
        for (f = 0; f < 70; f++, t_frame++) GLOAD(0x2c00, 1, 32, 32, gb[2]);
        tr0 = kh1_gs_lg_bad;
        for (f = 0, bad = 0; f < 8; f++, t_frame++) {
            gb[2][(20 + f) * 4] ^= 0x40;
            GLOAD(0x2c00, 1, 32, 32, gb[2]);
            kh1_gsq_sync();
            bad += !GWORD(0x2c00, 1, 32, gb[2], 20 + f);
        }
        CHECK("ldgen=2: GS memory always the source", bad == 0);
        CHECK("ldgen=2: the sample's misses counted", kh1_gs_lg_bad > tr0);
        printf("gsimage_test: ldgen: %u small loads unchanged (%u by their sample), %u new bytes, %u keys evicted, %u missed in "
               "check mode\n", kh1_gs_lg_same, kh1_gs_lg_trusted, kh1_gs_lg_new, kh1_gs_lg_evict, kh1_gs_lg_bad);
        kh1_gs_ldgen = 1;
#undef GLOAD
#undef GWORD
    }

    /* stage 7 (gsmem.c lzcopy): local->local copies out of and into blocks still waiting in a source (large uploads bound
     * to their kept copy: ldsrc=1, texsrc=1), and between two plain rectangles; lzcopy 0 (every waiting block copied in
     * first) and 1 (only the copy's own) leave the same pixels, and with 1 the other bindings' blocks still wait */
    {
        static u8 cs[2][0x10000];
        extern int kh1_gs_ldsrc;
        u32 m, i, bad = 0, n0 = kh1_gsmem_lzcopy_n;
#define CPIX(s, x, y) ((s)[((y) * 128 + (x)) * 4] | (s)[((y) * 128 + (x)) * 4 + 1] << 8 | (s)[((y) * 128 + (x)) * 4 + 2] << 16 | \
                       (u32)(s)[((y) * 128 + (x)) * 4 + 3] << 24)
        for (i = 0; i < 2; i++)
            for (x = 0; x < 0x10000; x++) cs[i][x] = (u8)(pat(x, i, 0x7c) >> 2);
        for (m = 0; m < 2; m++) {
            kh1_gsq_sync();
            kh1_gs_ldsrc = 1;
            kh1_gsmem_texsrc = 1;
            kh1_gsmem_lzcopy = (int)m;
            for (i = 0; i < 3; i++) { /* (A at 0x3400, B at 0x3500: 128 x 128 CT32, bound to their kept copies) */
                PlatGsSetDefLoadImage(lpk, 0x3400, 2, KH1_PSMCT32, 0, 0, 128, 128);
                PlatGsExecLoadImage(lpk, cs[0]);
                PlatGsSetDefLoadImage(lpk, 0x3500, 2, KH1_PSMCT32, 0, 0, 128, 128);
                PlatGsExecLoadImage(lpk, cs[1]);
            }
            kh1_gsq_sync();
            /* A (8, 8) 40 x 24 -> C (0x3600) at (4, 4); A (0, 0) 16 x 16 -> B at (24, 40), into B's waiting blocks; C -> C
             * overlapping (DIR 3, bottom right first) */
            kh1_gsmem_trxdir(2, 0x3400 | 2 << 16 | KH1_PSMCT32 << 24, 0x3600 | 2 << 16 | KH1_PSMCT32 << 24, 8 | 8 << 16, 4 | 4 << 16,
                             40, 24);
            kh1_gsmem_trxdir(2, 0x3400 | 2 << 16 | KH1_PSMCT32 << 24, 0x3500 | 2 << 16 | KH1_PSMCT32 << 24, 0, 24 | 40 << 16, 16, 16);
            kh1_gsmem_trxdir(2, 0x3600 | 2 << 16 | KH1_PSMCT32 << 24, 0x3600 | 2 << 16 | KH1_PSMCT32 << 24, 4 | 4 << 16,
                             6 | 6 << 16 | 3u << 27, 40, 24);
            for (y = 0; y < 24; y++)
                for (x = 0; x < 40; x++)
                    bad += kh1_gsmem_read_pixel(KH1_PSMCT32, 0x3600, 2, 6 + x, 6 + y) != CPIX(cs[0], 8 + x, 8 + y);
            for (y = 0; y < 64; y++)
                for (x = 0; x < 64; x++) {
                    int in = x >= 24 && x < 40 && y >= 40 && y < 56;
                    bad += kh1_gsmem_read_pixel(KH1_PSMCT32, 0x3500, 2, x, y) != (in ? CPIX(cs[0], x - 24, y - 40) : CPIX(cs[1], x, y));
                }
            for (y = 0; y < 128; y += 7)
                for (x = 0; x < 128; x += 5) bad += kh1_gsmem_read_pixel(KH1_PSMCT32, 0x3400, 2, x, y) != CPIX(cs[0], x, y);
        }
        CHECK("lzcopy 0 / 1: local copies from and into waiting blocks as the pixels were", bad == 0);
        CHECK("lzcopy=1: other blocks left waiting", kh1_gsmem_lzcopy_n > n0);
        printf("gsimage_test: lzcopy: %u copies left other blocks waiting\n", kh1_gsmem_lzcopy_n - n0);
        kh1_gs_ldsrc = 0;
        kh1_gsmem_lzcopy = 1;
#undef CPIX
    }

    /* without KH1_HOST_TRACE >= 2 the model is not fed: a load does nothing */
    kh1_host_trace = 0;
    memset(buf, 0, 768);
    PlatGsSetDefLoadImage(lpk, 0x3A00, 1, KH1_PSMCT24, 0, 0, 16, 16);
    PlatGsExecLoadImage(lpk, buf);
    CHECK("no trace: the model untouched", kh1_gsmem_read_pixel(KH1_PSMCT24, 0x3A00, 1, 0, 0) != 0);

    /* gs-native (gsmem.c cpfast): local->local copies by their address tables leave GS memory, every block's bytes, and the
     * textures' stamps and content versions exactly as the pixel-at-a-time copy does: random rectangles in eight PSMs
     * (CT32, CT24, CT16, CT16S, T8, T4, T8H, T4HL / HH, Z32), the same and mixed formats, overlapping (left to the slow
     * path) or not, over a region filled in several layouts first */
    {
        static const u32 ps[] = { KH1_PSMCT32, KH1_PSMCT24, KH1_PSMCT16, KH1_PSMCT16S, KH1_PSMT8, KH1_PSMT4, KH1_PSMT8H,
                                  KH1_PSMT4HL, KH1_PSMT4HH, KH1_PSMZ32 };
        u32 m, i, b, r, hs[2] = { 0, 0 }, st[2] = { 0, 0 }, fast = 0, w0[64];
        extern int kh1_gsmem_cpfast;
        extern u32 kh1_gsmem_cp_fast;
        kh1_host_trace = 2;
        for (m = 0; m < 2; m++) {
            u32 f0 = kh1_gsmem_cp_fast;
            kh1_gsq_sync();
            kh1_gsmem_reset();
            kh1_gsmem_cpfast = (int)m;
            fill(KH1_PSMCT32, 0x2000, 4, 256, 128, 0x31);
            fill(KH1_PSMT8, 0x2400, 4, 256, 128, 0x52);
            fill(KH1_PSMT4, 0x2800, 4, 256, 128, 0x17);
            fill(KH1_PSMCT16, 0x2C00, 4, 256, 128, 0x66);
            r = 12345;
            for (i = 0; i < 400; i++) {
                u32 sp, dp, sb, db, sx, sy, dx, dy, w, h;
#define RND(n) (r = r * 1664525u + 1013904223u, (r >> 8) % (n))
                sp = RND(10);
                dp = RND(4) ? sp : RND(10);
                sb = 0x2000 + RND(4) * 0x400;
                db = RND(3) ? 0x2000 + RND(4) * 0x400 : sb;
                w = 1 + RND(96);
                h = 1 + RND(64);
                sx = RND(256 - w);
                sy = RND(128 - h);
                dx = RND(256 - w);
                dy = RND(128 - h);
                kh1_gsmem_trxdir(2, sb | 4 << 16 | ps[sp] << 24, db | 4 << 16 | ps[dp] << 24, sx | sy << 16,
                                 dx | dy << 16 | RND(4) << 27, w, h);
#undef RND
            }
            for (b = 0; b < 16384; b++) {
                kh1_gsmem_read_block(b, w0);
                for (i = 0; i < 64; i++) hs[m] = (hs[m] ^ w0[i]) * 16777619u + b;
            }
            for (i = 0; i < 4; i++) {
                u32 lo = (0x2000 + i * 0x400) | 4 << 14 | ps[i * 2] << 20 | 8u << 26, hi = 7;
                st[m] = st[m] * 31 + kh1_gsmem_tex_stamp(lo, hi);
                st[m] = st[m] * 31 + kh1_gsmem_tex_ver(lo, hi);
            }
            if (m) fast = kh1_gsmem_cp_fast - f0;
        }
        CHECK("cpfast 0 / 1: the same GS memory after 400 local copies", hs[0] == hs[1]);
        CHECK("cpfast 0 / 1: the same texture stamps and versions", st[0] == st[1]);
        CHECK("cpfast=1: most copies by their address tables", fast > 200);
        printf("gsimage_test: cpfast: %u of 400 copies by their address tables\n", fast);
        kh1_gsmem_cpfast = 1;
    }

    /* gs-ops (gsmem.c cpblk): a copy of whole blocks in one format, a block at a time, leaves GS memory and the textures'
     * stamps and content versions as cpfast's pixels do: random block-aligned rectangles in CT32, T8, T4 and CT16 over
     * the four filled regions (the same region or another, overlapping or not), 1 in 8 not aligned, with texture
     * lookups between them.  A reset keeps the stamp and version counters going, so both are taken from the first
     * region's after the fills; and the fills' uploads are stored the first time, kept the second and copied from the
     * kept blocks from the third on (each moving the counters its own way), so two passes come first and the two
     * compared are the third and fourth */
    {
        static const u32 ps[] = { KH1_PSMCT32, KH1_PSMT8, KH1_PSMT4, KH1_PSMCT16 };
        static const u32 bwd[] = { 8, 16, 32, 16 }, bhd[] = { 8, 16, 16, 8 };
        u32 pass, m, i, b, r, hs[2] = { 0, 0 }, st[2] = { 0, 0 }, blk = 0, w0[64], s0, v0;
        extern int kh1_gsmem_cpblk;
        extern u32 kh1_gsmem_cp_blk;
        kh1_host_trace = 2;
        for (pass = 0; pass < 4; pass++) {
            u32 f0 = kh1_gsmem_cp_blk;
            m = pass & 1;
            hs[m] = st[m] = 0;
            kh1_gsq_sync();
            kh1_gsmem_reset();
            kh1_gsmem_cpblk = pass == 3;
            fill(KH1_PSMCT32, 0x2000, 4, 256, 128, 0x31);
            fill(KH1_PSMT8, 0x2400, 4, 256, 128, 0x52);
            fill(KH1_PSMT4, 0x2800, 4, 256, 128, 0x17);
            fill(KH1_PSMCT16, 0x2C00, 4, 256, 128, 0x66);
            s0 = kh1_gsmem_tex_stamp(0x2000 | 4 << 14 | KH1_PSMCT32 << 20 | 8u << 26 | 3u << 30, 1);
            v0 = kh1_gsmem_tex_ver(0x2000 | 4 << 14 | KH1_PSMCT32 << 20 | 8u << 26 | 3u << 30, 1);
            r = 777;
            for (i = 0; i < 600; i++) {
                u32 p, sb, db, sx, sy, dx, dy, w, h, al;
#define RND(n) (r = r * 1664525u + 1013904223u, (r >> 8) % (n))
                p = RND(4);
                al = RND(8) != 0; /* 1 in 8 not aligned: cpfast's either way */
                sb = 0x2000 + RND(4) * 0x400;
                db = RND(3) ? 0x2000 + RND(4) * 0x400 : sb;
                w = (1 + RND(128 / bwd[p])) * bwd[p];
                h = (1 + RND(64 / bhd[p])) * bhd[p];
                sx = RND((256 - w) / bwd[p] + 1) * bwd[p];
                sy = RND((128 - h) / bhd[p] + 1) * bhd[p];
                dx = RND((256 - w) / bwd[p] + 1) * bwd[p];
                dy = RND((128 - h) / bhd[p] + 1) * bhd[p];
                if (!al && w > 1 && sx + w < 256) sx += 1 + RND(3), w -= RND(w - 1);
                kh1_gsmem_trxdir(2, sb | 4 << 16 | ps[p] << 24, db | 4 << 16 | ps[p] << 24, sx | sy << 16,
                                 dx | dy << 16 | RND(4) << 27, w, h);
                if (!(i % 7)) { /* a texture read between copies: versions and hashes asked, as the cache does */
                    u32 lo = (0x2000 + RND(4) * 0x400) | 4 << 14 | ps[p] << 20 | 6u << 26 | 2u << 30, hi = 1, sg[2];
                    st[m] = st[m] * 31 + kh1_gsmem_tex_stamp(lo, hi) - s0;
                    st[m] = st[m] * 31 + kh1_gsmem_tex_ver(lo, hi) - v0;
                    if (kh1_gsmem_tex_sig(lo, hi, sg)) st[m] = (st[m] * 31 + sg[0]) * 31 + sg[1];
                }
#undef RND
            }
            for (b = 0; b < 16384; b++) {
                kh1_gsmem_read_block(b, w0);
                for (i = 0; i < 64; i++) hs[m] = (hs[m] ^ w0[i]) * 16777619u + b;
            }
            for (i = 0; i < 16; i++) {
                u32 lo = (0x2000 + (i & 3) * 0x400) | 4 << 14 | ps[i >> 2] << 20 | 8u << 26 | 3u << 30, hi = 1; /* 256 x 128 */
                st[m] = st[m] * 31 + kh1_gsmem_tex_stamp(lo, hi) - s0;
                st[m] = st[m] * 31 + kh1_gsmem_tex_ver(lo, hi) - v0;
            }
            if (pass == 3) blk = kh1_gsmem_cp_blk - f0;
        }
        CHECK("cpblk 0 / 1: the same GS memory after 600 local copies", hs[0] == hs[1]);
        CHECK("cpblk 0 / 1: the same texture stamps, versions and signatures", st[0] == st[1]);
        CHECK("cpblk=1: most aligned copies by whole blocks", blk > 200);
        printf("gsimage_test: cpblk: %u of 600 copies by whole blocks\n", blk);
        kh1_gsmem_cpblk = 1;
    }

    /* #427 (gsimage.c smapskip): the send-side block map with the writes it already holds left out, against the worker's
     * mirror, which makes every one (smap=2) */
    {
        static u8 bigs[2][512 * 192 * 4], sm[16][64 * 64 * 4];
        extern int kh1_gs_smap, kh1_gs_smapskip, kh1_gs_smap_mut;
        extern u32 kh1_gs_smap_n[8], kh1_gs_smap_thr[2], kh1_gs_smap_old[4];
        extern void (*kh1_gs_smap_old_hook)(void);
        u32 kh1_gs_smap_differ(void);
        u32 n0[8], wr[2], up[2], held = 0, dif, pass, i, j, rs, *nn = kh1_gs_smap_n;
#define N0() for (j = 0; j < 8; j++) n0[j] = nn[j]
#define DN(k) (nn[k] - n0[k])
        extern int kh1_gs_ldsrc;
        kh1_host_trace = 2;
        kh1_gsmem_texsrc = 1;
        kh1_gs_ldsrc = 1;
        for (i = 0; i < 2; i++)
            for (x = 0; x < sizeof bigs[0]; x++) bigs[i][x] = (u8)(pat(x, i, 0x427) >> 4);
        for (i = 0; i < 16; i++)
            for (x = 0; x < sizeof sm[0]; x++) sm[i][x] = (u8)(pat(x, i, 0x42) >> 2);
        kh1_gsq_sync();
        kh1_gsmem_reset();
        kh1_gs_smap = 2;

        /* the same random uploads with every write made and with the held ones left out: large and small loads, bound and
         * stored (part blocks), the GIF path's notes, one that reaches its blocks twice, most of them repeats */
        for (pass = 0; pass < 2; pass++) {
            kh1_gs_smapskip = pass;
            N0();
            for (rs = 427, dif = i = 0; i < 6000; i++) {
                u32 k, r;
                rs = rs * 1103515245u + 12345u;
                k = rs >> 16 & 255;
                r = i % 24; /* (a frame of 24 uploads, the same each time but for the odd ones below) */
                t_frame = i / 24;
                if (k == 1) sm[rs >> 8 & 15][rs >> 20 & 0xFFF] ^= 1;
                if (k == 2) sm_load(KH1_PSMCT32, 0x1000 + (rs >> 22 & 0x3FF), 8, 4, 4, 9, 9, sm[0]); /* part blocks */
                if (k == 3) sm_load(KH1_PSMT8, 0x1000 + (rs >> 22 & 0x3E0), 4, 0, 0, 64, 64, sm[1]);
                if (r == 0) sm_load(KH1_PSMCT32, 0x1000, 8, 0, 0, 512, 192, bigs[0]);
                else if (r == 1 && !(rs >> 24 & 15)) sm_load(KH1_PSMCT32, 0x1400, 8, 0, 0, 512, 192, bigs[1]);
                else if (r == 2 && !(rs >> 26 & 3)) sm_load(KH1_PSMCT32, 0x2000, 4, 0, 0, 512, 64, bigs[0]); /* 512 wide in a 256 buffer */
                else if (r < 14) sm_load(r & 1 ? KH1_PSMCT32 : KH1_PSMT8, 0x1800 + r * 0x40, 1, 0, 0, 64, 64, sm[r & 15]);
                else if (r < 18) sm_load(KH1_PSMCT16, 0x2800 + r * 0x20, 1, 0, 0, 64, 32, sm[r & 15]); /* stored */
                else {
                    u32 g[8];
                    g[0] = (0x1C00 + (r & 3) * 0x40) | 1 << 16 | (r & 4 ? KH1_PSMT8 : KH1_PSMCT32) << 24;
                    g[1] = 0;
                    g[2] = 64;
                    g[3] = 64;
                    g[4] = r & 4 ? 4096 : 16384;
                    g[5] = 1 + (r & 1);
                    g[6] = r & 1 ? 0 : 0x1000 + r;
                    g[7] = r & 1 ? 0 : r * 77;
                    kh1_gs_smap_gif(g);
                    kh1_gsq_put(w_gif, 0, 0, g, 2);
                }
                if (!(i % 41)) {
                    kh1_gsq_sync();
                    dif += kh1_gs_smap_differ();
                }
            }
            kh1_gsq_sync();
            dif += kh1_gs_smap_differ();
            CHECK(pass ? "smapskip=1: the map as the worker's mirror" : "smapskip=0: the map as the worker's mirror", dif == 0);
            CHECK("smapskip: no write left out that the map did not hold", DN(5) == 0);
            CHECK("smapskip: the whole map as with every write", DN(7) == 0 && (!pass || DN(6) > 5));
            wr[pass] = DN(2);
            up[pass] = DN(0);
            held = DN(4);
            CHECK("smapskip=0: nothing left out", pass || !held);
        }
        CHECK("smapskip: the same uploads both times", up[0] == up[1] && up[0] > 5000);
        CHECK("smapskip=1: less than half the blocks written", wr[1] * 2 < wr[0]);
        CHECK("smapskip: uploads bound; the loads and the map's writes from one thread", DN(1) > 1000 &&
              kh1_gs_smap_thr[0] == 1 && kh1_gs_smap_thr[1] == 1);
        printf("gsimage_test: smapskip: %u uploads, %u left out, blocks %u -> %u\n", up[1], held, wr[0], wr[1]);

        /* #423's wrong skip: a 512 x 192 CT32 load the map holds is sent again while the worker mirrors a small upload.
         * #423's check listed the blocks to compare through one static its mirror wrote too, so it compared the small
         * upload's block; the load's own blocks all held it.  The gate makes the order certain */
        for (i = 0; i < 4; i++) {
            sm_load(KH1_PSMCT32, 0x2600, 8, 0, 0, 512, 192, bigs[0]);
            kh1_gsq_sync();
            N0();
            sm_gate = 0;
            kh1_gs_smap_old[0] = kh1_gs_smap_old[1] = 0;
            kh1_gs_smap_mut = 2;
            kh1_gs_smap_old_hook = sm_let_go;
            kh1_gsq_put(w_gate, 0, 0, 0, 0);
            if (i) sm_load(KH1_PSMCT16, 0x38F5 + i, 1, 0, 0, 16, 8, sm[2]); /* (not the first time: nothing to mirror) */
            sm_load(KH1_PSMCT32, 0x2600, 8, 0, 0, 512, 192, bigs[0]);
            kh1_gs_smap_mut = 0;
            kh1_gs_smap_old_hook = 0;
            sm_gate = 1;
            kh1_gsq_sync();
            CHECK("#423's skip: the load, bound, left out", DN(4) == 1 && DN(1) == 1 && kh1_gs_smap_old[0] == 1);
            CHECK("#423's check: wrong only with an upload mirrored meanwhile", kh1_gs_smap_old[1] == (i != 0));
            CHECK("#423's check: the block it named is not the load's", !i ||
                  (kh1_gs_smap_old[3] == 0x2600 && kh1_gs_smap_old[2] == 0x38F5 + i));
            CHECK("#423's skip: right (its blocks, and the map as the mirror)", DN(5) == 0 && kh1_gs_smap_differ() == 0);
        }

        /* a mutant the check must catch: a store over one of the load's blocks not taken from its count */
        for (pass = 0; pass < 2; pass++) {
            kh1_gsq_sync();
            kh1_gsmem_reset();
            sm_load(KH1_PSMCT32, 0x2600, 8, 0, 0, 512, 192, bigs[0]);
            kh1_gs_smap_mut = pass;
            sm_load(KH1_PSMCT32, 0x2600, 8, 4, 4, 2, 2, sm[3]);
            kh1_gs_smap_mut = 0;
            N0();
            for (i = 0; i < 5; i++) sm_load(KH1_PSMCT32, 0x2600, 8, 0, 0, 512, 192, bigs[0]);
            kh1_gsq_sync();
            CHECK("smapskip: a load stored over is written again, once", pass || (DN(2) == 1536 && DN(4) == 4 && DN(5) == 0));
            CHECK("smapskip: ... and the map is the mirror", pass || kh1_gs_smap_differ() == 0);
            CHECK("smapskip mutant: each of the 5 wrong skips caught", !pass || (DN(4) == 5 && DN(5) == 5));
            CHECK("smapskip mutant: the stored block differs from the mirror's", !pass || kh1_gs_smap_differ() == 1);
        }
        kh1_gsq_sync();
        kh1_gsmem_reset();
        kh1_gs_smap = 0;
#undef N0
#undef DN
    }

    /* #501 (gsimage.c ldown): loads first copied while texsrc was off, as after a failed frame copy (pipes.c
     * snap_give_up: kh1_gsmem_lz_off; snap_try turns both back on).  With texsrc on again the same bytes bind to that
     * copy: nothing stored from then on though the rectangle is stored over before each, GS memory, the frame copy and
     * the send-side map (smap=2) right; new bytes then go into another buffer, the frame copy's notes still read the old
     * one's.  ldown=0: stored every time, as before.  Large and small, smlsrc=2 checking the small copies */
    {
        static u8 ob[0x10000];
        static u32 row[128];
        extern int kh1_gs_ldsrc, kh1_gs_smlsrc, kh1_gs_smap, kh1_gs_ldown;
        extern u32 kh1_gs_ld_src, kh1_gs_ld_drops, kh1_gs_ld_owned[2], kh1_gs_ld_stores, kh1_gs_sml_n[4], kh1_gs_smap_n[8];
        extern u32 kh1_gsmem_bg_hits, kh1_gsmem_bg_blocks;
        u32 kh1_gs_smap_differ(void);
        u32 m, i, w, bp, own, bnd, st, bg, bb, map, drp, chk, bad, kb0 = kh1_gsmem_kblazy, blocks;
#define OPIX(x, y) (ob[((y) * w + (x)) * 4] | ob[((y) * w + (x)) * 4 + 1] << 8 | ob[((y) * w + (x)) * 4 + 2] << 16 | \
                    (u32)ob[((y) * w + (x)) * 4 + 3] << 24)
#define OLOAD() sm_load(KH1_PSMCT32, bp, w / 64, 0, 0, w, w, ob)
#define OBAD() for (y = 0; y < w; y++) for (x = 0; x < w; x++) \
                   bad += kh1_gsmem_read_pixel(KH1_PSMCT32, bp, w / 64, x, y) != OPIX(x, y)
#define BOUND() (small ? kh1_gs_sml_n[0] : kh1_gs_ld_src)
        kh1_gs_ldsrc = 1;
        kh1_gs_smap = 2;
        for (m = 0; m < 4; m++) { /* (bit 0 small, bit 1 ldown=0) */
            int small = m & 1, on = !(m & 2);
            kh1_gsq_sync();
            kh1_gsmem_reset();
            kh1_gs_smlsrc = 2;
            kh1_gs_ldown = on;
            w = small ? 64 : 128;
            blocks = w * w / 64;
            bp = 0x2000 + m * 0x200;
            for (x = 0; x < w * w * 4; x++) ob[x] = (u8)(pat(x, m, 0x501) >> 3);
            own = kh1_gs_ld_owned[small];
            bnd = BOUND();
            kh1_gsmem_lz_off();
            for (i = 0, bad = 0; i < 4; i++, t_frame++) {
                OLOAD();
                kh1_gsq_sync();
                OBAD();
                kh1_gsmem_write_pixel(KH1_PSMCT32, bp, w / 64, 9 + i, 11, 0x12345678); /* (stored over between) */
            }
            CHECK("ldown: texsrc off: the loads stored, none bound", !bad && BOUND() == bnd && kh1_gs_ld_owned[small] == own);
            CHECK("ldown: texsrc off: the map as the mirror", kh1_gs_smap_differ() == 0);
            chk = kh1_gs_sml_n[3]; /* (from here: the first load above may give up a copy made with smlsrc=1, not hashed) */
            kh1_gsmem_texsrc = 1; /* (snap_try) */
            kh1_gsmem_kblazy = kb0;
            st = kh1_gs_ld_stores;
            bg = kh1_gsmem_bg_hits;
            bb = kh1_gsmem_bg_blocks;
            map = kh1_gs_smap_n[1];
            for (i = 0; i < 20; i++, t_frame++) {
                OLOAD();
                kh1_gsq_sync();
                if (i % 5 == 4) { /* (read back now and then: a source's block is stored by it) */
                    OBAD();
                }
                kh1_gsmem_write_pixel(KH1_PSMCT32, bp, w / 64, 9 + i, 11, 0x12345678);
            }
            CHECK("ldown: texsrc on again: GS memory the bytes loaded", bad == 0);
            CHECK("ldown: the map as the mirror", kh1_gs_smap_differ() == 0);
            if (!on) {
                CHECK("ldown=0: the loads never bound, stored every time", BOUND() == bnd && kh1_gs_ld_owned[small] == own &&
                      kh1_gs_smap_n[1] == map && kh1_gsmem_bg_hits - bg + kh1_gs_ld_stores - st == 20);
                continue;
            }
            CHECK("ldown: the copy its uploads' source, once", kh1_gs_ld_owned[small] == own + 1);
            CHECK("ldown: every load bound to it", BOUND() == bnd + 20);
            CHECK("ldown: none stored", kh1_gs_ld_stores == st && kh1_gsmem_bg_hits == bg && kh1_gsmem_bg_blocks == bb);
            CHECK("ldown: the send-side map told so", kh1_gs_smap_n[1] == map + 20);
            /* the frame copy's notes point into the copy; other bytes then go into another buffer */
            OLOAD();
            kh1_gsq_sync();
            kh1_gsmem_snap_take();
            for (i = y = 0; y < w; y += 8)
                for (x = 0; x < w; x += 8) {
                    u32 sw;
                    i += kh1_gsmem_snap_src32(kh1_gsmem_addr(KH1_PSMCT32, bp, w / 64, x, y) >> 6, &sw) != 0;
                }
            CHECK("ldown: the frame copy notes every block of it", i == blocks);
            CHECK("ldown: smlsrc=2: the copy not changed", kh1_gs_sml_n[3] == chk);
            drp = small ? kh1_gs_sml_n[1] : kh1_gs_ld_drops;
            for (x = 0; x < w * w * 4; x++) ob[x] ^= 0xFF;
            for (i = 0; i < 300 && (small ? kh1_gs_sml_n[1] : kh1_gs_ld_drops) == drp; i++) { /* (its copy the oldest) */
                static u8 oth[0x10000];
                if (!i) OLOAD();
                oth[0] = (u8)i, oth[1] = (u8)(i >> 8), oth[2] = (u8)m;
                sm_load(KH1_PSMCT32, 0x3000, w / 64, 0, 0, w, w, oth);
            }
            kh1_gsq_sync();
            for (x = 0; x < w * w * 4; x++) ob[x] ^= 0xFF;
            for (y = 0, bad = 0; y < w; y++) {
                kh1_gsmem_snap_read_rect(KH1_PSMCT32, bp, w / 64, 0, y, w, 1, row, w);
                for (x = 0; x < w; x++) bad += row[x] != OPIX(x, y);
            }
            CHECK("ldown: the copy given up, not written again: the frame copy still reads the old bytes", i < 300 && !bad);
            for (x = 0; x < w * w * 4; x++) ob[x] ^= 0xFF;
            bad = 0;
            OBAD();
            CHECK("ldown: and GS memory the new ones", bad == 0);
        }
        kh1_gsq_sync();
        kh1_gsmem_reset();
        kh1_gs_smap = 0;
        kh1_gs_smlsrc = 1;
        kh1_gs_ldown = 1;
        printf("gsimage_test: ldown: %u large and %u small copies made their uploads' source\n", kh1_gs_ld_owned[0],
               kh1_gs_ld_owned[1]);
#undef OPIX
#undef OLOAD
#undef OBAD
#undef BOUND
    }

    if (fails) { printf("gsimage_test: %d of %d failed\n", fails, checks); return 1; }
    printf("gsimage_test: PASS (%d checks)\n", checks);
    return 0;
}
