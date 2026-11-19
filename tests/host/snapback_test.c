/* #195: pipes.c's return to the GPU thread's copies after a failed copy (snap_give_up / snap_try / snap_tried), on the
 * texel copy of tests/host/snapchunk_test.c: a forced failure (KH1_HOST_SNAPFAIL's window) and a real one (the heap
 * capped as on 0.0.170) are given up, tried again after KH1_SNAP_RETRY frame ops, the gap doubled while the tries fail,
 * and the copies taken up again with the cache's bytes; lz_off's switches restored; snapback=0 never tries.
 * #221: with KH1_SNAPBACK_ENV naming a header that holds host/null/main.c's KH1_HOST_SNAPBACK block (cut from main.c
 * at build time by tests/port_selftest.sh), (6) runs that block: unset and =1 come back once, =0 never tries and
 * leaves snapchunk alone.  Includes pipes.c directly; built as snapchunk_test is (tests/port_selftest.sh). */
#include <stddef.h>
#include <stdlib.h>
static size_t t_max = (size_t)-1;
static void *t_malloc(size_t n) { return n > t_max ? 0 : malloc(n); }
#define malloc t_malloc
#include "pipes.c"
#undef malloc

static u32 rng = 777;
static u32 rnd(void) { rng = rng * 1103515245u + 12345u; return rng >> 8; }
static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

#define NS 120
static u32 worker_frames, gpu_frames, tries_seen[16], ntries;

static void fill(int i, u32 n) {
    u32 j;
    free(tex->slot[i].tex);
    tex->slot[i].n = n;
    tex->slot[i].tex = (u32 *)malloc(n * 4);
    for (j = 0; j < n; j++) tex->slot[i].tex[j] = rnd();
}

/* one frame op as kh1_pipes_frame runs it, the copy reduced to the texels' (snap_marked's part this test covers) */
static void frame(int big) {
    int i;
    kh1_gsmem_frames++;
    if (snap_lost && kh1_pipes_snapback && (s32)(kh1_gsmem_frames - snap_retry_at) >= 0 && ntries < 16)
        tries_seen[ntries++] = kh1_gsmem_frames;
    snap_try();
    if (kh1_pipes_snap) {
        snap_c ^= 1;
        memset(snap_hastex, 0, sizeof snap_hastex);
        for (i = 0; i < NS; i++)
            if (big ? rnd() % 4 != 0 : rnd() % 12 == 0) snap_hastex[i] = 1;
        if (snap_texels()) {
            snap_c ^= 1;
            snap_give_up();
        } else {
            snap_rc = snap_c;
            for (i = 0; i < NS; i++)
                if (snap_hastex[i])
                    CHECK(kh1_pipes_frame_texels(i) && !memcmp(kh1_pipes_frame_texels(i), tex->slot[i].tex,
                          tex->slot[i].n * 4), "frame %u slot %d: the copy's bytes", kh1_gsmem_frames, i);
            gpu_frames++;
        }
    }
    if (!kh1_pipes_snap) { /* the GPU frame on the worker: the live entries */
        for (i = 0; i < NS; i++) CHECK(kh1_pipes_frame_texels(i) == tex->slot[i].tex, "live slot %d", i);
        worker_frames++;
    }
    snap_tried();
    for (i = 0; i < 4; i++) fill(rnd() % NS, 64 + rnd() % 70000);
}

/* (5) a frame as the GPU work reads it: the same marks either way, hashed through kh1_pipes_frame_texels (the copy's
 * entries, or the live cache's once the copies are given up), as host/null/main.c's KH1_HOST_SUBHASH hashes them */
static u32 pic_h;
static void frame_h(void) {
    static u8 m[NS];
    int i;
    u32 j;
    kh1_gsmem_frames++;
    snap_try();
    for (i = 0; i < NS; i++) m[i] = rnd() % 10 == 0;
    if (kh1_pipes_snap) {
        snap_c ^= 1;
        memset(snap_hastex, 0, sizeof snap_hastex);
        for (i = 0; i < NS; i++) snap_hastex[i] = m[i];
        if (snap_texels()) {
            snap_c ^= 1;
            snap_give_up();
        } else
            snap_rc = snap_c;
    }
    for (i = 0; i < NS; i++)
        if (m[i]) {
            const u32 *t = kh1_pipes_frame_texels(i);
            for (j = 0; t && j < tex->slot[i].n; j++) pic_h = (pic_h ^ t[j]) * 16777619u;
            pic_h = (pic_h ^ (t ? tex->slot[i].n : 0xdead)) * 16777619u;
        }
    snap_tried();
    for (i = 0; i < 4; i++) fill(rnd() % NS, 64 + rnd() % 70000);
}
static u32 pic_run(u32 from, u32 to) {
    int f, i;
    rng = 4242;
    for (i = 0; i < NS; i++) fill(i, 64 + rnd() % 70000);
    kh1_gsmem_frames = 0;
    snap_fail_from = from;
    snap_fail_to = to;
    pic_h = 2166136261u;
    for (f = 0; f < 600; f++) frame_h();
    return pic_h;
}

static void reset(void);
#ifdef KH1_SNAPBACK_ENV
/* (6) host/null/main.c's KH1_HOST_SNAPBACK block as it is, then one forced failure at frame 50 */
static void snapback_env(void) {
#include KH1_SNAPBACK_ENV
}
static void env_run(const char *v, u32 want_back, u32 want_tries, int want_snapback) {
    int f;
    if (v) setenv("KH1_HOST_SNAPBACK", v, 1); else unsetenv("KH1_HOST_SNAPBACK");
    kh1_pipes_snapback = 1;
    kh1_pipes_snapchunk = 1;
    snapback_env();
    CHECK(kh1_pipes_snapback == want_snapback, "6: KH1_HOST_SNAPBACK=%s: snapback %d", v ? v : "(unset)",
          kh1_pipes_snapback);
    reset();
    kh1_gsmem_frames = 0;
    snap_fail_from = 50;
    snap_fail_to = 51;
    for (f = 0; f < 600; f++) frame(0);
    CHECK(kh1_pipes_snap_back == want_back && ntries == want_tries && kh1_pipes_snapchunk == 1,
          "6: KH1_HOST_SNAPBACK=%s: back %u, tries %u, snapchunk %d", v ? v : "(unset)", kh1_pipes_snap_back, ntries,
          kh1_pipes_snapchunk);
    printf("6: KH1_HOST_SNAPBACK=%s: snapback %d, back %u, tries %u, snapchunk %d, %u frames on the worker\n",
           v ? v : "(unset)", kh1_pipes_snapback, kh1_pipes_snap_back, ntries, kh1_pipes_snapchunk, worker_frames);
}
#endif

static void reset(void) {
    kh1_pipes_snap = 1;
    snap_lost = snap_trying = 0;
    snap_retry_gap = 0;
    kh1_pipes_snap_fail_frame = 0;
    kh1_pipes_snap_lost = kh1_pipes_snap_back = 0;
    worker_frames = gpu_frames = ntries = 0;
    kh1_gsmem_kblazy = 1;
    kh1_gsmem_texsrc = 1;
}

int main(void) {
    int i, f;
    tex = (KH1TexCache *)calloc(1, sizeof *tex);
    tex_ok = 1;
    for (i = 0; i < NS; i++) fill(i, 64 + rnd() % (i % 10 ? 70000 : 600000));

    /* 1. one forced failure at frame 100: back at 160 */
    reset();
    snap_fail_from = 100;
    snap_fail_to = 101;
    for (f = 1; f <= 400; f++) frame(f % 50 == 7);
    CHECK(kh1_pipes_snap_lost == 1 && kh1_pipes_snap_back == 1, "1: lost %u back %u", kh1_pipes_snap_lost,
          kh1_pipes_snap_back);
    CHECK(ntries == 1 && tries_seen[0] == 100 + KH1_SNAP_RETRY, "1: tried %u times, first at %u", ntries, tries_seen[0]);
    CHECK(worker_frames == KH1_SNAP_RETRY, "1: %u frames on the worker", worker_frames);
    CHECK(kh1_pipes_snap && !kh1_pipes_snap_fail_frame, "1: the copies kept at the end");
    CHECK(kh1_gsmem_kblazy == 1 && kh1_gsmem_texsrc == 1, "1: lz_off's switches not restored");
    printf("1: one failure at 100: back at %u, %u frames on the worker\n", tries_seen[0], worker_frames);

    /* 2. failures from 300 to 1000: tries at 360, 480, 720 fail; 1200 holds */
    reset();
    kh1_gsmem_frames = 200;
    snap_fail_from = 300;
    snap_fail_to = 1000;
    for (f = 0; f < 1300; f++) frame(0);
    CHECK(ntries == 4 && tries_seen[0] == 360 && tries_seen[1] == 480 && tries_seen[2] == 720 && tries_seen[3] == 1200,
          "2: tries %u: %u %u %u %u", ntries, tries_seen[0], tries_seen[1], tries_seen[2], tries_seen[3]);
    CHECK(kh1_pipes_snap_lost == 4 && kh1_pipes_snap_back == 1 && kh1_pipes_snap, "2: lost %u back %u",
          kh1_pipes_snap_lost, kh1_pipes_snap_back);
    printf("2: failing 300-999: tries at %u %u %u %u, back at the last\n", tries_seen[0], tries_seen[1], tries_seen[2],
           tries_seen[3]);

    /* 3. snapback=0: given up for good */
    reset();
    kh1_pipes_snapback = 0;
    kh1_gsmem_frames = 0;
    snap_fail_from = 50;
    snap_fail_to = 51;
    for (f = 0; f < 600; f++) frame(0);
    CHECK(ntries == 0 && !kh1_pipes_snap && kh1_pipes_snap_back == 0 && worker_frames == 551, "3: back with snapback 0");
    printf("3: snapback 0: %u frames on the worker\n", worker_frames);
    kh1_pipes_snapback = 1;

    /* 4. a real failure: one buffer (snapchunk=0) under a 3 MiB heap at a room load, back once the heap gives again */
    reset();
    snap_fail_to = 0;
    kh1_pipes_snapchunk = 0;
    for (i = 0; i < 2; i++) { snap_c = i; free(snap_texbuf); snap_texbuf = 0; snap_texcap = 0; }
    kh1_gsmem_frames = 0;
    t_max = 3u << 20;
    for (f = 0; f < 10; f++) frame(f == 5);
    CHECK(!kh1_pipes_snap && kh1_pipes_snap_fail == 3 && kh1_pipes_snap_fail_frame == 6, "4: no failure at the load");
    t_max = (size_t)-1;
    for (f = 0; f < 200; f++) frame(0);
    CHECK(kh1_pipes_snap && kh1_pipes_snap_back == 1 && tries_seen[0] == 6 + KH1_SNAP_RETRY, "4: not back (%u)",
          tries_seen[0]);
    printf("4: one buffer under 3 MiB: lost at the load (frame 6), back at %u\n", tries_seen[0]);

    /* 5. the frames' texels as read: the same hash with no failure, and with failures at 100-129 and 300 */
    {
        u32 h0, h1, h2;
        reset();
        kh1_pipes_snapchunk = 1;
        h0 = pic_run(0, 0);
        CHECK(kh1_pipes_snap_lost == 0, "5: lost with no failure");
        reset();
        h1 = pic_run(100, 130);
        CHECK(kh1_pipes_snap_lost >= 1 && kh1_pipes_snap_back == 1 && kh1_pipes_snap, "5: lost %u back %u",
              kh1_pipes_snap_lost, kh1_pipes_snap_back);
        reset();
        h2 = pic_run(300, 301);
        CHECK(h0 == h1 && h0 == h2, "5: the frames' texels differ: %08x %08x %08x", h0, h1, h2);
        printf("5: 600 frames' texels as read: %08x with no failure, %08x failing 100-129, %08x failing at 300\n", h0,
               h1, h2);
    }
#ifdef KH1_SNAPBACK_ENV
    /* 6. host/null/main.c's KH1_HOST_SNAPBACK: unset and =1 back once, =0 never tries; snapchunk left alone */
    env_run(0, 1, 1, 1);
    env_run("1", 1, 1, 1);
    env_run("0", 0, 0, 0);
    unsetenv("KH1_HOST_SNAPBACK");
    kh1_pipes_snapback = 1;
#else
    printf("6: skipped (no KH1_SNAPBACK_ENV)\n");
#endif
    printf("snapback test: %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
