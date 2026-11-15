/* The kept loads' whole compare backed off (host/null/gsimage.c ldback, config ldback=; docs/native-plan.md "The game
 * thread's port work in Traverse Town"), with the GS queue's worker running: an unchanged small load is compared whole
 * every imgtrust's 8 frames with ldback=0, and with 64 on its turns at periods 16, 32, 64 after the first; a change
 * the sample sees is uploaded at once and puts the period back; a change the sample cannot see is found at the next
 * turn (and counted by ldgen=2's check mode at once); the large loads the same.  tests/port_selftest.sh links it as
 * zstore_test. */
#include "common.h"
#include "platform/gs.h"
#include "../../host/null/gsregs.h"
#include "../../host/null/gsmem.h"
#include "../../host/null/gsqueue.h"

int printf(const char *, ...);
void *memset(void *, int, __SIZE_TYPE__);

int kh1_host_trace = 2;
static unsigned long frame_no = 100; /* (past the 60 quiet frames after the start) */
unsigned long kh1_host_frame(void) { return frame_no; }
extern int kh1_gs_ldback, kh1_gs_ldgen, kh1_gs_ldtrust;
extern u32 kh1_gs_lg_n, kh1_gs_lg_same, kh1_gs_lg_trusted, kh1_gs_lg_full, kh1_gs_lg_bad, kh1_gs_lg_new, kh1_gs_ld_backed;
extern u32 kh1_gs_loads, kh1_gs_loads_same, kh1_gs_ld_trusted, kh1_gs_ld_trust_full, kh1_gs_ld_trust_bad;

static int checks, fails;
#define CHECK(name, cond) do { checks++; if (!(cond)) { printf("ldback_test: %s\n", name); fails++; } } while (0)

static u32 small_px[64 * 64], big_px[256 * 128]; /* 16 KiB (ldgen's), 128 KiB (a large upload) */
static u32 px2[64 * 64], px3[64 * 64];
static void load(u32 bp, u32 *px, u32 w, u32 h) {
    u32 lp[24];
    PlatGsSetDefLoadImage(lp, (short)bp, (short)(w / 64), KH1_PSMCT32, 0, 0, (short)w, (short)h);
    PlatGsExecLoadImage(lp, px);
}
/* a pixel of GS memory, the worker done */
static u32 pixel(u32 bp, u32 bw, u32 x, u32 y) {
    kh1_gsq_sync();
    return kh1_gsmem_read_pixel(KH1_PSMCT32, bp, bw, x, y);
}
/* n frames of the small load; the whole compares made */
static u32 frames_small(u32 n) {
    u32 f0 = kh1_gs_lg_full, i;
    for (i = 0; i < n; i++, frame_no++) load(0x2000, small_px, 64, 64);
    return kh1_gs_lg_full - f0;
}
static u32 frames_at(u32 bp, u32 *px, u32 n) {
    u32 f0 = kh1_gs_lg_full, i;
    for (i = 0; i < n; i++, frame_no++) load(bp, px, 64, 64);
    return kh1_gs_lg_full - f0;
}
static u32 frames_big(u32 n) {
    u32 f0 = kh1_gs_ld_trust_full, i;
    for (i = 0; i < n; i++, frame_no++) load(0x2800, big_px, 256, 128);
    return kh1_gs_ld_trust_full - f0;
}

int main(void) {
    u32 i, n, b0;
    for (i = 0; i < 64 * 64; i++) small_px[i] = i * 2654435761u;
    for (i = 0; i < 256 * 128; i++) big_px[i] = i * 40503u + 7;
    kh1_gs_reset();
    if (kh1_gsq_start(1u << 20)) {
        printf("ldback_test: no GS queue\n");
        return 1;
    }
    /* ldback=0: the code before, a whole compare every 8 frames */
    kh1_gs_ldback = 0;
    frames_small(64); /* new bytes, and the 60 frames after the start, every one compared whole */
    n = frames_small(512);
    printf("ldback_test: ldback=0 small: %u whole compares in 512 frames\n", n);
    CHECK("ldback=0: 64 whole compares in 512 frames", n == 64);
    CHECK("ldback=0: nothing counted as backed off", kh1_gs_ld_backed == 0);
    n = frames_big(2);
    n = frames_big(512);
    printf("ldback_test: ldback=0 large: %u whole compares in 512 frames\n", n);
    CHECK("ldback=0, large: 64 whole compares in 512 frames", n == 64);

    /* ldback=64: the periods 8 -> 16 -> 32 -> 64 */
    kh1_gs_ldback = 64;
    b0 = kh1_gs_ld_backed;
    n = frames_small(1024);
    printf("ldback_test: ldback=64 small: %u whole compares in 1024 frames, %u turns left out\n", n, kh1_gs_ld_backed - b0);
    /* (turns at the periods' multiples: 1 at 8, 1 at 16, 1 at 32, then every 64: at most 3 + 1024 / 64 + 1) */
    CHECK("ldback=64: the whole compares fall to one in 64 frames", n >= 14 && n <= 20);
    CHECK("ldback=64: the turns left out are counted", kh1_gs_ld_backed - b0 >= 1024 / 8 - n - 2);
    CHECK("the bytes in GS memory", pixel(0x2000, 1, 5, 0) == small_px[5]);
    n = frames_big(1024);
    CHECK("ldback=64, large: the whole compares fall to one in 64 frames", n >= 14 && n <= 20);

    /* a change the dense sample reads (a word of the first 64 bytes): new bytes at once, and the period back at 8 */
    small_px[5] ^= 0x00ff00ff;
    b0 = kh1_gs_lg_new;
    frames_small(1);
    CHECK("a sampled change is uploaded at once", kh1_gs_lg_new == b0 + 1 && pixel(0x2000, 1, 5, 0) == small_px[5]);
    n = frames_small(64);
    CHECK("a source that changed in place is compared whole every frame from then on (as before)", n == 64);

    /* a change the sample does not read (16 KiB: a word in 64 past the first 16; word 17 is not one): found at the
     * next turn, at most 64 frames later */
    for (i = 0; i < 64 * 64; i++) px2[i] = px3[i] = i * 97u + 3;
    frames_at(0x2100, px2, 600); /* (the period at 64) */
    px2[17] ^= 0x1000;
    b0 = kh1_gs_lg_new;
    for (i = 0; i < 64 && kh1_gs_lg_new == b0; i++) frames_at(0x2100, px2, 1);
    printf("ldback_test: an unsampled change found after %u frames\n", i);
    CHECK("an unsampled change is found within ldback's frames", kh1_gs_lg_new == b0 + 1 && i <= 64);
    CHECK("and uploaded", pixel(0x2100, 1, 17, 0) == px2[17]);
    /* ldgen=2, the check mode: found at once, on a frame that is no turn, and counted */
    frames_at(0x2200, px3, 600);
    kh1_gs_ldgen = 2;
    px3[17] ^= 0x1000;
    b0 = kh1_gs_lg_bad;
    frames_at(0x2200, px3, 1);
    CHECK("check mode: the unsampled change is counted and uploaded at once",
          kh1_gs_lg_bad == b0 + 1 && pixel(0x2200, 1, 17, 0) == px3[17]);
    kh1_gs_ldgen = 1;
    kh1_gsq_sync();
    if (fails) {
        printf("ldback_test: %d of %d checks FAILED\n", fails, checks);
        return 1;
    }
    printf("ldback_test: PASS (%d checks)\n", checks);
    return 0;
}
