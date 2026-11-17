/* 2026-11-17 (issue #154, natdraw.h kh1_natvb_ahead, docs/natvb-ahead.md): natvb's GPU ring full of runs drawn every
 * frame (a Second District fight), with new runs coming in.  With only the head leaving the lookup (natvbahead=0) the
 * ring moves about one entry a frame and the new runs fail for frames on end; with the margin ahead they are placed
 * within a few frames.  Also: no entry the GPU may still read (seq past kh1_natvb_done) is ever freed, the scout's counts
 * stay in step with the ring, an entry out of the lookup ahead is made again by its run, and natvbdiag's walk sees the
 * in-flight head. */
#include <stdio.h>
#include "../../host/port/natdraw.c"
static u8 gpu[256 << 10]; /* (64 entries of 4 KiB) */
static int fails;
#define EXPECT(x) do { if (!(x)) { printf("vbahead_test: line %d\n", __LINE__); fails++; } } while (0)
#define RUNS 160u
#define LAG 2u /* (frames the GPU is behind: framewait=0's two frames in flight) */
static const u32 words[RUNS];
static u32 frame_seq[LAG + 1];
static int freed_young;
/* a run's frame: its entry found (a hit names it with a new seq), or made (an allocation that can fail: "no room") */
static void run_one(u32 i, u32 *noroom, u32 *made) {
    KH1NatVb *e = kh1_natvb_find(&words[i], 1, 18, 0, 0, 0);
    u32 b, seq;
    if (!e) {
        u32 nr = kh1_natvb_noroom;
        if (!(e = vb_alloc(4096, 2))) {
            EXPECT(kh1_natvb_noroom == nr + 1);
            ++*noroom;
            return;
        }
        e->src = &words[i];
        e->lim = 1;
        e->prog = 18;
        e->rgba = e->f = e->flags = 0;
        b = vb_key(e->src, 1, 18, 0, 0, 0) & (VB_BUCKETS - 1);
        e->next = vb_bucket[b];
        vb_bucket[b] = (s32)(e - vbe);
        e->inmap = 1;
        ++*made;
    }
    seq = ++kh1_natvb_seq;
    e->seq = seq;
}
static void check_ring(void) {
    u32 k, sg = 0, done = kh1_natvb_done;
    for (k = 0; k < vb_scout; k++) {
        KH1NatVb *e = &vbe[(vb_head_e + k) % VB_ENTRIES];
        EXPECT(e->live && !e->inmap);
        sg += e->gpu_len;
    }
    EXPECT(sg == vb_sg && vb_scout <= vb_n);
    for (k = 0; k < VB_ENTRIES; k++) /* (a slot not live holds no seq the GPU may still read) */
        if (!vbe[k].live && vbe[k].seq && (s32)(vbe[k].seq - done) > 0) freed_young++;
}
/* 50 hot runs fill most of the ring (64 entries), then the view turns: `join` new runs join and only the `stay` oldest
 * (the ring's head) stay in view */
static u32 run(int ahead, u32 stay, u32 join, u32 *made_out) {
    u32 f, i, k, noroom = 0, made = 0;
    kh1_natvb_ahead = ahead;
    kh1_natvb_reset();
    kh1_natvb_done = kh1_natvb_seq;
    for (k = 0; k <= LAG; k++) frame_seq[k] = kh1_natvb_seq;
    for (f = 0; f < 400; f++) {
        /* the GPU is done with the frame LAG frames back */
        kh1_natvb_publish(frame_seq[f % (LAG + 1)]);
        for (i = 0; i < RUNS; i++)
            if (f < 100 ? i < 50 : i < stay || (i >= 50 && i < 50 + join)) run_one(i, &noroom, &made);
        frame_seq[f % (LAG + 1)] = kh1_natvb_seq;
        check_ring();
    }
    *made_out = made;
    return noroom;
}
int main(void) {
    u32 off, on, made_off, made_on, a0;
    kh1_natvb_mem = gpu;
    kh1_natvb_bytes = sizeof gpu;
    kh1_natvb_mirror = 0;
    EXPECT(kh1_natvb_ahead == 4); /* (on by default) */
    EXPECT(!kh1_natvb_diag);      /* (the diagnostic is opt-in) */
    kh1_natvb_diag = 1;
    off = run(0, 20, 30, &made_off);
    EXPECT(kh1_natvb_ahead_out == 0 && kh1_natvb_ahead_freed == 0);
    /* natvbdiag: the ring was full and its head in flight at the failures */
    EXPECT(kh1_natvb_dg.fails == off && kh1_natvb_dg.walks == off / 8);
    EXPECT(kh1_natvb_dg.walks && kh1_natvb_dg.headrun > 0 && kh1_natvb_dg.flight >= kh1_natvb_dg.headrun);
    EXPECT(kh1_natvb_dg.freerun_max < 4096);
    on = run(4, 20, 30, &made_on);
    EXPECT(kh1_natvb_ahead_out > 0 && kh1_natvb_ahead_freed > 0);
    printf("vbahead_test: no room %u with natvbahead=0 (%u entries made), %u with 4 (%u made, %u taken out ahead)\n", off,
           made_off, on, made_on, kh1_natvb_ahead_out);
    EXPECT(off >= 1000);             /* (the stall: new runs wait on hot heads one at a time) */
    EXPECT(on * 5 < off);            /* (the margin ahead: a few frames of failures, not one entry a frame) */
    EXPECT(made_on < made_off + 50); /* (the hot entries made again: a few) */
    /* the FIFO's own case (the departing runs are the oldest): nothing taken ahead, no failure either way */
    a0 = kh1_natvb_ahead_out;
    EXPECT(run(0, 50, 12, &made_off) == 0 && run(4, 50, 12, &made_on) == 0 && made_on == made_off);
    EXPECT(kh1_natvb_ahead_out == a0);
    EXPECT(!freed_young);
    printf("vbahead_test: %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
