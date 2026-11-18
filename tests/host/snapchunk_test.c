/* #182 / #194: pipes.c's texel copy for the GPU thread, snapchunk=1 (chunks) against snapchunk=0 (one buffer):
 * every marked entry's bytes as the cache held them at the copy, the other copy's untouched while this one is
 * written, and a frame whose texels need far more than the largest allocation the heap gives copied in chunks where
 * the one buffer fails. Includes pipes.c directly (tests/port_selftest.sh builds it with -I host/null). */
#include <stddef.h>
#include <stdlib.h>
static size_t t_max = (size_t)-1, t_live;
static void *t_malloc(size_t n) { return n > t_max ? 0 : malloc(n); }
#define malloc t_malloc
#include "pipes.c"
#undef malloc
/* no <stdio.h>: pipes.c declares FILE itself; printf comes with its headers */

static u32 rng = 12345;
static u32 rnd(void) { rng = rng * 1103515245u + 12345u; return rng >> 8; }
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

#define NS 200
static u32 prev_h[2][KH1_TEXCACHE_SLOTS];
static u8 prev_has[2][KH1_TEXCACHE_SLOTS];

static void fill(int i, u32 n) {
    u32 j;
    free(tex->slot[i].tex);
    tex->slot[i].n = n;
    tex->slot[i].tex = (u32 *)malloc(n * 4);
    for (j = 0; j < n; j++) tex->slot[i].tex[j] = rnd();
}

static int run(int mode, int frames) {
    int f, i, k;
    kh1_pipes_snapchunk = mode;
    for (f = 0; f < frames; f++) {
        int big = f % 50 == 7; /* a room load: most entries in one frame */
        snap_c = f & 1;
        memset(snap_hastex, 0, sizeof snap_hastex);
        for (i = 0; i < NS; i++)
            if (big ? rnd() % 4 != 0 : rnd() % 16 == 0) snap_hastex[i] = 1;
        if (snap_texels()) return -1;
        /* the copy's bytes are the cache's, no two entries overlap */
        for (i = 0; i < NS; i++)
            if (snap_hastex[i]) {
                const u32 *p = snap_texpb[snap_c][i];
                CHECK(!memcmp(p, tex->slot[i].tex, tex->slot[i].n * 4), "mode %d frame %d slot %d bytes", mode, f, i);
                for (k = 0; k < NS; k++)
                    if (k != i && snap_hastex[k]) {
                        const u32 *q = snap_texpb[snap_c][k];
                        CHECK(p + tex->slot[i].n <= q || q + tex->slot[k].n <= p, "mode %d frame %d overlap %d %d",
                              mode, f, i, k);
                    }
            }
        /* the other copy (the submit before reads it) unchanged by this one */
        if (mode)
            for (i = 0; i < NS; i++)
                if (prev_has[snap_c ^ 1][i])
                    CHECK(tex_hash(snap_texpb[snap_c ^ 1][i], snap_texnb[snap_c ^ 1][i]) == prev_h[snap_c ^ 1][i],
                          "mode %d frame %d: the other copy's slot %d changed", mode, f, i);
        for (i = 0; i < NS; i++) {
            prev_has[snap_c][i] = snap_hastex[i];
            if (snap_hastex[i]) {
                snap_texnb[snap_c][i] = tex->slot[i].n;
                prev_h[snap_c][i] = tex_hash(snap_texpb[snap_c][i], tex->slot[i].n);
            }
        }
        /* the cache moves on: some entries decoded again, some with another size */
        for (i = 0; i < 8; i++) {
            int s = rnd() % NS;
            fill(s, 64 + rnd() % (rnd() % 8 ? 70000 : 600000));
        }
    }
    return 0;
}

int main(void) {
    int i, r;
    u32 total = 0;
    tex = (KH1TexCache *)calloc(1, sizeof *tex);
    tex_ok = 1;
    for (i = 0; i < NS; i++) fill(i, 64 + rnd() % (i % 10 ? 70000 : 600000));
    r = run(1, 400);
    CHECK(r == 0, "chunks: a copy failed with no limit");
    r = run(0, 120);
    CHECK(r == 0, "one buffer: a copy failed with no limit");
    /* the heap gives no more than 3 MiB at once (the largest entry is under 2.3 MiB): the one buffer fails at the
     * room load, the chunks do not */
    for (i = 0; i < NS; i++) total += tex->slot[i].n;
    printf("cache: %u KiB in %d entries\n", total >> 8, NS);
    t_max = 3u << 20;
    memset(prev_has, 0, sizeof prev_has);
    for (i = 0; i < 2; i++) { snap_c = i; free(snap_texbuf); snap_texbuf = 0; snap_texcap = 0; }
    r = run(1, 400);
    CHECK(r == 0, "chunks: a copy failed under the 3 MiB limit (fail %u, %u KiB asked)", kh1_pipes_snap_fail,
          kh1_pipes_snap_fail_bytes >> 10);
    kh1_pipes_snap_fail = 0;
    r = run(0, 60);
    CHECK(r == -1 && kh1_pipes_snap_fail == 3, "one buffer: expected the room load's copy to fail under the limit");
    printf("one buffer under the limit: failed asking %u KiB (as build 0.0.170 at Traverse Town)\n",
           kh1_pipes_snap_fail_bytes >> 10);
    /* idle chunks freed: many small frames after the big ones */
    t_max = (size_t)-1;
    {
        u32 before = kh1_pipes_ck_bytes;
        int f, j;
        kh1_pipes_snapchunk = 1;
        for (f = 0; f < 2 * (KH1_SNAPCK_IDLE + 2); f++) {
            snap_c = f & 1;
            memset(snap_hastex, 0, sizeof snap_hastex);
            for (j = 0; j < 3; j++) snap_hastex[rnd() % NS] = 1;
            if (snap_texels()) { CHECK(0, "small frame failed"); break; }
        }
        printf("chunks: %u KiB held after the big frames, %u KiB after %d small ones; %u allocated, %u freed\n",
               before >> 10, kh1_pipes_ck_bytes >> 10, f, kh1_pipes_ck_allocs, kh1_pipes_ck_frees);
        CHECK(kh1_pipes_ck_bytes < before && kh1_pipes_ck_bytes <= 2 * 3 * (2400u << 10), "idle chunks not freed");
    }
    printf("snapchunk test: %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
