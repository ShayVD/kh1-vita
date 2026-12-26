/* #513 (config snapbits=): pipes.c's answer whether an upload lies in a target's pages, by the bit map (1), by the
 * bytes one by one (0) and by the check mode (2), against a model of its own, while targets are added, grow (also past
 * page 511) and stay as they are.  `mut`: only the check mode, exit 0 when it reports a difference (for a pipes.c with
 * an update of the bit map left out).  Includes pipes.c directly (tests/port_selftest.sh builds it with -I host/null). */
#include <stddef.h>
#include <stdlib.h>
#include <pthread.h>
#include "pipes.c"
/* no <stdio.h>: pipes.c declares FILE itself; printf comes with its headers */

static u32 rng;
static u32 rnd(void) { rng = rng * 1103515245u + 12345u; return rng >> 8; }
static int fails;
#define CHECK(c, ...) do { if (!(c)) { if (fails++ < 10) { printf("FAIL: " __VA_ARGS__); printf("\n"); } } } while (0)

static u8 truth[512];
static u32 ups, hits;

static void fresh(void) {
    memset(rec, 0, sizeof *rec);
    memset((void *)snap_tpg, 0, sizeof snap_tpg);
    memset((void *)snap_tbit, 0, sizeof snap_tbit);
    memset(truth, 0, sizeof truth);
}
/* the recorder's targets change as tgt_find and the passes change them: one more, or one of more pages */
static void change(void) {
    u32 k = rnd() % 4, i, p;
    if (k == 0 && rec->ntgt < KH1_CMD_TARGETS) {
        rec->tgt[rec->ntgt] = rnd() % 8 | (rnd() % 16 ? rnd() % 512 : 512 + rnd() % 100) << 8 | (rnd() % 16) << 20;
        rec->tpages[rec->ntgt++] = rnd() % 4 ? rnd() % 40 : 0;
    } else if (k == 1 && rec->ntgt) {
        i = rnd() % rec->ntgt;
        rec->tpages[i] += 1 + rnd() % (rnd() % 8 ? 6 : 200);
    }
    for (i = 0; i < rec->ntgt; i++)
        for (p = 0; p < 512; p++)
            if (p >= (rec->tgt[i] >> 8 & 0xFFF) && p - (rec->tgt[i] >> 8 & 0xFFF) < rec->tpages[i]) truth[p] = 1;
}
static void upload(const char *what) {
    static const u8 psms[] = { 0x00, 0x01, 0x02, 0x0A, 0x13, 0x14, 0x1B, 0x24, 0x2C, 0x30, 0x32, 0x3A };
    u32 psm = psms[rnd() % sizeof psms], bp = rnd() % 0x4000, bw = 1 + rnd() % 16, x = rnd() % 64, y = rnd() % 64;
    u32 w = 1 + rnd() % (rnd() % 8 ? 64 : 640), h = 1 + rnd() % (rnd() % 8 ? 64 : 448), pg[16], p, want = 0, n0, got;
    if (rnd() % 4) bp &= ~31u;
    if (psm == 0x13 || psm == 0x14) bw = (bw + 1) & ~1u;
    kh1_cmd_rect_pages(psm, bp, bw, x, y, w, h, pg);
    for (p = 0; p < 512; p++) want |= (pg[p >> 5] >> (p & 31) & 1) & truth[p];
    n0 = kh1_pipes_snapoff_xwant;
    snap_want_xfer(0, 0, bp | bw << 16 | psm << 24, 0, x | y << 16, w, h);
    got = kh1_pipes_snapoff_xwant - n0;
    ups++;
    hits += got;
    CHECK(got == want, "%s: snapbits=%d: psm %02x bp %04x bw %u (%u, %u) %u x %u: wanted %u, not %u", what,
          kh1_pipes_snapbits, psm, bp, bw, x, y, w, h, got, want);
}
/* mode 3: any of the three at each frame op and upload */
static void run(int mode, const char *what) {
    int s, f, i;
    u32 p;
    rng = 513;
    ups = hits = 0;
    memset(kh1_pipes_snapbits_n, 0, sizeof kh1_pipes_snapbits_n);
    for (s = 0; s < 60; s++) {
        fresh();
        for (f = 0; f < 60; f++) {
            change();
            kh1_pipes_snapbits = mode == 3 ? rnd() % 3 : mode;
            snap_targets();
            for (p = 0; p < 512; p++) {
                CHECK(snap_tpg[p] == truth[p], "%s: scene %d frame %d: page %u's byte", what, s, f, p);
                CHECK((snap_tbit[p >> 5] >> (p & 31) & 1) == truth[p], "%s: scene %d frame %d: page %u's bit", what, s, f, p);
            }
            for (i = 0; i < 40; i++) {
                if (mode == 3) kh1_pipes_snapbits = rnd() % 3;
                upload(what);
            }
        }
    }
    CHECK(!kh1_pipes_snapbits_n[1] && !kh1_pipes_snapbits_n[2], "%s: check: %u differ, %u not compared", what,
          kh1_pipes_snapbits_n[1], kh1_pipes_snapbits_n[2]);
    if (mode == 2) CHECK(kh1_pipes_snapbits_n[0] == ups, "%s: %u of %u compared", what, kh1_pipes_snapbits_n[0], ups);
    printf("%s: %u uploads, %u into a target's pages; check: %u compared, %u differ\n", what, ups, hits,
           kh1_pipes_snapbits_n[0], kh1_pipes_snapbits_n[1]);
}

/* the frame op on its own thread (the recording thread): the check mode must not call a map half written a difference */
static volatile int stop;
static void *frames(void *a) {
    u32 r = 99, n = 0;
    volatile u32 w;
    (void)a;
    while (!stop) {
        r = r * 1103515245u + 12345u;
        if (++n % 256 == 0) { /* (the maps empty again, inside the count, so there is always something to write) */
            u32 i;
            __atomic_store_n(&snap_tseq, snap_tseq + 1, __ATOMIC_SEQ_CST);
            __atomic_thread_fence(__ATOMIC_SEQ_CST);
            for (i = 0; i < 512; i++) snap_tpg[i] = 0;
            for (i = 0; i < 16; i++) snap_tbit[i] = 0;
            __atomic_store_n(&snap_tseq, snap_tseq + 1, __ATOMIC_SEQ_CST);
            rec->ntgt = 0;
        }
        if (rec->ntgt < KH1_CMD_TARGETS) {
            rec->tgt[rec->ntgt] = (r >> 8 & 511) << 8;
            rec->tpages[rec->ntgt++] = r >> 20 & 31;
        }
        snap_targets();
        for (w = 0; w < 3000; w++) ; /* (the time between two frame ops) */
    }
    return 0;
}
static void race(void) {
    pthread_t t;
    u32 i;
    fresh();
    memset(kh1_pipes_snapbits_n, 0, sizeof kh1_pipes_snapbits_n);
    kh1_pipes_snapbits = 2;
    stop = 0;
    if (pthread_create(&t, 0, frames, 0)) { CHECK(0, "no thread"); return; }
    for (i = 0; i < 1000000; i++) snap_want_xfer(0, 0, (rnd() % 512) << 5 | 4 << 16, 0, 0, 64 + rnd() % 128, 32 + rnd() % 64);
    stop = 1;
    pthread_join(t, 0);
    printf("two threads: %u compared, %u differ, %u not compared\n", kh1_pipes_snapbits_n[0], kh1_pipes_snapbits_n[1],
           kh1_pipes_snapbits_n[2]);
    CHECK(kh1_pipes_snapbits_n[0] > 0 && !kh1_pipes_snapbits_n[1], "two threads: %u differ", kh1_pipes_snapbits_n[1]);
}

int main(int argc, char **argv) {
    rec = (KH1CmdRec *)calloc(1, sizeof *rec);
    kh1_pipes_snapoff = 1;
    if (argc > 1 && !strcmp(argv[1], "mut")) {
        run(2, "check");
        printf("snapbits_test mut: %u of %u differ\n", kh1_pipes_snapbits_n[1], kh1_pipes_snapbits_n[0]);
        return kh1_pipes_snapbits_n[1] ? 0 : 1;
    }
    run(0, "bytes");
    run(1, "bits");
    run(2, "check");
    run(3, "in turn");
    CHECK(hits > ups / 20 && hits < ups * 19 / 20, "%u of %u uploads hit: the test does not tell", hits, ups);
    race();
    printf("snapbits test: %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
