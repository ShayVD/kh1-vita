/* #352 (#329, host/null/gsmem.c's snapoff paths, config snapoff=): gsmem.c's frame copy with snapoff on, on made-up
 * pixels.  A random stream of pixel writes over 16 CT32 pages, a growing set of wanted pages, frame ops that take a
 * copy only when kh1_gsmem_snap_need says so (one copy, then two by turns as snap2), and after each frame op:
 *   - every wanted page read from the copy the readers read equals GS memory as it was at the last take into it,
 *     and as it is now (a frame op that takes no copy changed no wanted page);
 *   - a read of a page left out is counted (kh1_gsmem_snap_stale) and that page is wanted from then on;
 *   - a frame op with no write to a wanted page takes no copy;
 *   - snapoff 0 copies every written page (the pages counted).
 * Built (tests/port_selftest.sh, with gsmem.c alone): gcc [-m32 -malign-double] -std=gnu89 -O1 -w -DKH1_HOST
 * -Iinclude -Ihost/include -Ihost/null tests/host/snapoff_test.c host/null/gsmem.c.  The selftest also builds it
 * against copies of gsmem.c with one snapoff rule broken each (no take for a store to a wanted page, a stale read
 * not learnt, a take that skips the wanted pages, snapoff 0 still leaving pages out), and each must fail. */
#include <stdlib.h>
#include <string.h>
#include "common.h"
#include "gsmem.h"
int printf(const char *, ...);
extern int kh1_gsmem_snapoff;
void kh1_gsmem_snap_want_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h);
void kh1_gsmem_snap_flush(void);
int kh1_gsmem_snap_need(int k);
void kh1_gsmem_snap_skip(void);
int kh1_gsmem_snap_changed(void);
int kh1_gsmem_snap_wanted(u32 p);
extern int kh1_gsmem_snapage;
extern int kh1_gsmem_snapver; /* 2026-12-11: a page's version moves only with its bytes (part 5's versions) */
extern u32 kh1_gsmem_snapver_n[3];
u32 kh1_gsmem_snap_tex_ver(u32 lo, u32 hi); /* 2026-12-11: 1 a page wanted by the frame it is handed in (part 5) */
extern u32 kh1_gsmem_snap_left, kh1_gsmem_snap_skips;
extern volatile u32 kh1_gsmem_snap_reads, kh1_gsmem_snap_stale;

/* what gsmem.c references from the rest of the host (pipes.c, the cd and room code, the VU1 clock), unused here */
unsigned int kh1_host_cd_reads, kh1_room_changes, kh1_ndt[64];
int kh1_ndt_cur;
unsigned int (*kh1_vu1_clock)(void);

static int fails;
#define CHECK(name, cond) do { if (!(cond)) { printf("snapoff_test: FAIL %s\n", name); fails++; } } while (0)
static u32 rs = 7;
static u32 R(void) { rs = rs * 1103515245u + 12345u; return rs >> 8 ^ rs << 13; }

#define NP 16
#define PG(p) (0x0800u + (p) * 32u) /* page p's base block (pages 64..79), one CT32 page of 64 x 32 pixels */
static u32 at[2][NP][64 * 32]; /* each copy's pages as GS memory held them at its last take */
static u32 buf[64 * 32], cur[64 * 32];

static void page_now(u32 p, u32 *o) { kh1_gsmem_read_rect(KH1_PSMCT32, PG(p), 1, 0, 0, 64, 32, o, 64); }

static void run(int two, u32 rounds) {
    u32 r, i, p, k = 0, takes = 0, skips0 = kh1_gsmem_snap_skips, bad = 0, nostale_bad = 0;
    kh1_gsmem_reset();
    kh1_gsmem_snap2 = two;
    kh1_gsmem_snapoff = 1;
    kh1_gsmem_snap_want_rect(KH1_PSMCT32, PG(0), 1, 0, 0, 64, 32); /* page 0 wanted from the start */
    kh1_gsmem_snap_take_into(0); /* (the first take copies every page) */
    if (two) kh1_gsmem_snap_take_into(1);
    for (p = 0; p < NP; p++) { page_now(p, at[0][p]); memcpy(at[1][p], at[0][p], sizeof at[0][p]); }
    for (r = 0; r < rounds; r++) {
        u32 n = R() % 4, nk;
        for (i = 0; i < n; i++) kh1_gsmem_write_pixel(KH1_PSMCT32, PG(R() % NP), 1, R() % 64, R() % 32, R());
        if (R() % 40 == 0) { /* a page wanted (an upload into a target, a loose texture) */
            p = R() % NP;
            kh1_gsmem_snap_want_rect(KH1_PSMCT32, PG(p), 1, R() % 64, R() % 32, 1, 1);
        }
        nk = two ? k ^ 1 : 0;
        if (kh1_gsmem_snap_changed()) kh1_gsmem_snap_flush();
        if (kh1_gsmem_snap_need((int)nk)) {
            kh1_gsmem_snap_take_into((int)nk);
            for (p = 0; p < NP; p++) page_now(p, at[nk][p]);
            k = nk;
            takes++;
        } else
            kh1_gsmem_snap_skip();
        kh1_gsmem_snap_select((int)k);
        /* the readers: each wanted page equals GS memory at the last take into copy k; no stale read on it */
        for (p = 0; p < NP; p++) {
            u32 s0 = kh1_gsmem_snap_stale;
            if (!kh1_gsmem_snap_wanted(PG(p) >> 5)) continue;
            kh1_gsmem_snap_read_rect(KH1_PSMCT32, PG(p), 1, 0, 0, 64, 32, buf, 64);
            if (memcmp(buf, at[k][p], sizeof buf)) bad++;
            page_now(p, cur); /* (and as GS memory is now: a frame op that skips its take changed no wanted page) */
            if (memcmp(buf, cur, sizeof buf)) bad++;
            if (kh1_gsmem_snap_stale != s0) nostale_bad++;
        }
    }
    printf("snapoff_test: snap2=%d: %u rounds, %u takes, %u skipped, %u pages left out so far, %u wanted pages wrong, "
           "%u stale reads of wanted pages\n", two, rounds, takes, kh1_gsmem_snap_skips - skips0, kh1_gsmem_snap_left, bad,
           nostale_bad);
    CHECK("wanted pages as GS memory was at the take", bad == 0);
    CHECK("no stale read of a wanted page", nostale_bad == 0);
    CHECK("some frame ops without a take", kh1_gsmem_snap_skips - skips0 > 0);
    CHECK("some takes", takes > 0);
}

/* 5. 2026-12-11 (snapage=1): each frame its readers' pages are handed (want_rect) and only those are read; every page
 * so read equals GS memory now (as at the take into the copy read), no read of one is stale, and pages handed in
 * earlier frames only are left out of takes */
static u32 lastv[NP], lastb[NP][64 * 32];
static void run_age(int two, u32 rounds) {
    u32 r, i, p, k = 0, bad = 0, stale = 0, nread = 0, left0, sel[NP], vbad = 0, vkept = 0, stood0 = kh1_gsmem_snapver_n[0];
    kh1_gsmem_reset();
    memset(lastv, 0, sizeof lastv);
    kh1_gsmem_snap2 = two;
    kh1_gsmem_snapoff = 1;
    kh1_gsmem_snapage = 1;
    kh1_gsmem_snap_take_into(0);
    if (two) kh1_gsmem_snap_take_into(1);
    left0 = kh1_gsmem_snap_left;
    for (r = 0; r < rounds; r++) {
        u32 n = R() % 6, nk;
        for (i = 0; i < n; i++) kh1_gsmem_write_pixel(KH1_PSMCT32, PG(R() % NP), 1, R() % 64, R() % 32, R());
        for (i = R() % 8; i; i--) { /* (snapver: pixels stored again with the bits they hold, the page touched) */
            u32 x = R() % 64, y = R() % 32, v;
            p = R() % NP;
            kh1_gsmem_read_rect(KH1_PSMCT32, PG(p), 1, x, y, 1, 1, &v, 1);
            kh1_gsmem_write_pixel(KH1_PSMCT32, PG(p), 1, x, y, v);
        }
        for (p = 0; p < NP; p++) /* (this frame's readers: a page in four) */
            if ((sel[p] = R() % 4 == 0)) kh1_gsmem_snap_want_rect(KH1_PSMCT32, PG(p), 1, R() % 64, R() % 32, 1, 1);
        nk = two ? k ^ 1 : 0;
        if (kh1_gsmem_snap_changed()) kh1_gsmem_snap_flush();
        if (kh1_gsmem_snap_need((int)nk)) {
            kh1_gsmem_snap_take_into((int)nk);
            k = nk;
        } else
            kh1_gsmem_snap_skip();
        kh1_gsmem_snap_select((int)k);
        for (p = 0; p < NP; p++) {
            u32 s0 = kh1_gsmem_snap_stale, v;
            if (!sel[p]) continue;
            /* (the page as a 64 x 32 CT32 texture: its version standing, its texels as when last read) */
            v = kh1_gsmem_snap_tex_ver(PG(p) | 1u << 14 | 6u << 26 | 1u << 30, 1);
            kh1_gsmem_snap_read_rect(KH1_PSMCT32, PG(p), 1, 0, 0, 64, 32, buf, 64);
            if (r && v == lastv[p]) {
                vkept++;
                vbad += memcmp(buf, lastb[p], sizeof buf) != 0;
            }
            lastv[p] = v;
            memcpy(lastb[p], buf, sizeof buf);
            page_now(p, cur);
            bad += memcmp(buf, cur, sizeof buf) != 0;
            stale += kh1_gsmem_snap_stale != s0;
            nread++;
        }
    }
    printf("snapoff_test: snapage=1 snap2=%d: %u rounds, %u pages read, %u wrong, %u stale, %u pages left out; snapver=1: "
           "%u reads at a version read before (%u of them other texels), %u versions stood at a take\n", two, rounds,
           nread, bad, stale, kh1_gsmem_snap_left - left0, vkept, vbad, kh1_gsmem_snapver_n[0] - stood0);
    CHECK("snapver: a version read again, the same texels", vbad == 0);
    CHECK("snapver: versions stood at takes", kh1_gsmem_snapver_n[0] - stood0 > 0);
    CHECK("snapage: the frame's pages as GS memory is", bad == 0);
    CHECK("snapage: no stale read of a frame's page", stale == 0);
    CHECK("snapage: pages of earlier frames left out", kh1_gsmem_snap_left - left0 > 0);
    kh1_gsmem_snapage = 0;
}

int main(void) {
    u32 p, s0, l0;
    kh1_gsmem_snapage = 0; /* (parts 1-4: a page handed once wanted for good, the rule before snapage) */
    /* 1. a page left out: its read counted, then wanted and copied at the next take */
    kh1_gsmem_reset();
    kh1_gsmem_snapoff = 1;
    kh1_gsmem_snap_take_into(0);
    kh1_gsmem_snap_select(0);
    kh1_gsmem_snap_want_rect(KH1_PSMCT32, PG(1), 1, 0, 0, 64, 32);
    l0 = kh1_gsmem_snap_left;
    kh1_gsmem_write_pixel(KH1_PSMCT32, PG(2), 1, 5, 5, 0x12345678);
    kh1_gsmem_snap_flush();
    CHECK("a store to a page not wanted: no take needed", !kh1_gsmem_snap_need(0));
    kh1_gsmem_snap_skip();
    kh1_gsmem_write_pixel(KH1_PSMCT32, PG(1), 1, 5, 5, 0x9abcdef0);
    kh1_gsmem_snap_flush();
    CHECK("a store to a wanted page: a take", kh1_gsmem_snap_need(0));
    kh1_gsmem_snap_take_into(0);
    CHECK("the page not wanted left out", kh1_gsmem_snap_left == l0 + 1);
    kh1_gsmem_snap_read_rect(KH1_PSMCT32, PG(1), 1, 0, 0, 64, 32, buf, 64);
    CHECK("the wanted page's store in the copy", buf[5 * 64 + 5] == 0x9abcdef0);
    s0 = kh1_gsmem_snap_stale;
    kh1_gsmem_snap_read_rect(KH1_PSMCT32, PG(2), 1, 0, 0, 64, 32, buf, 64);
    CHECK("a read of the page left out counted", kh1_gsmem_snap_stale == s0 + 1);
    CHECK("and the page wanted now", kh1_gsmem_snap_wanted(PG(2) >> 5));
    CHECK("so a take is needed", kh1_gsmem_snap_need(0));
    kh1_gsmem_snap_take_into(0);
    s0 = kh1_gsmem_snap_stale;
    kh1_gsmem_snap_read_rect(KH1_PSMCT32, PG(2), 1, 0, 0, 64, 32, buf, 64);
    CHECK("the page copied at that take", buf[5 * 64 + 5] == 0x12345678 && kh1_gsmem_snap_stale == s0);
    CHECK("no store since: no change, no take", !kh1_gsmem_snap_changed() && !kh1_gsmem_snap_need(0));
    /* 2. snapoff 0: every stored page copied */
    kh1_gsmem_snapoff = 0;
    p = kh1_gsmem_snap_pages;
    kh1_gsmem_write_pixel(KH1_PSMCT32, PG(9), 1, 1, 1, 1);
    kh1_gsmem_write_pixel(KH1_PSMCT32, PG(10), 1, 1, 1, 1);
    kh1_gsmem_snap_take_into(0);
    CHECK("snapoff 0: both pages copied", kh1_gsmem_snap_pages - p >= 2);
    /* 5 here: only pages 1 and 2 are wanted for good so far (snap_want is not reset; parts 3-4 want every page) */
    run_age(0, 3000);
    run_age(1, 3000);
    /* 3. random streams, one copy and two */
    run(0, 3000);
    run(1, 3000);
    /* 4. 2026-12-02 (snapblk): the takes above copied only the blocks whose id moved (1, the default); some left, and
     * the check mode finds none of those different; snapblk 0 (whole pages) gives the same reads */
    {
        u32 left0 = kh1_gsmem_sbk_n[1];
        CHECK("snapblk: blocks left as the copy held them", left0 > 0);
        kh1_gsmem_snapblk = 2;
        run(0, 3000);
        run(1, 3000);
        printf("snapoff_test: snapblk=2: %u blocks copied, %u left, %u compared, %u different\n", kh1_gsmem_sbk_n[0],
               kh1_gsmem_sbk_n[1], kh1_gsmem_sbk_n[2], kh1_gsmem_sbk_n[3]);
        CHECK("snapblk=2: blocks compared", kh1_gsmem_sbk_n[2] > 0);
        CHECK("snapblk=2: none different", kh1_gsmem_sbk_n[3] == 0);
        kh1_gsmem_snapblk = 0;
        run(1, 3000);
        kh1_gsmem_snapblk = 1;
    }
    printf("snapoff_test: %s\n", fails ? "FAIL" : "ok");
    return fails != 0;
}
