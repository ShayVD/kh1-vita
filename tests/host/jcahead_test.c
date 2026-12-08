/* 2026-11-17 (cmdbuf.h kh1_cmd_natjcahead, docs/natjc-pool0-ahead.md): pool 0 full of lists read every frame (the
 * First District's map ops), with new ops coming in.  With only the head leaving the lookup (natjcahead=0) the ring
 * moves about one entry every JC_KEEP frames and the new ops fail for frames on end; with the margin ahead they are
 * placed within a few frames.  Also: no entry read within JC_KEEP frames is ever freed, the scout's counts stay in
 * step with the ring, and an entry out of the lookup ahead is made again by its op. */
#include <stdio.h>
#include "../../host/port/cmdbuf.c"
static u8 gpu[1 << 17]; /* (64 KiB a pool) */
static int fails;
#define EXPECT(x) do { if (!(x)) { printf("jcahead_test: line %d\n", __LINE__); fails++; } } while (0)
#define OPS 160u
static JcEnt *slot[OPS];
static u32 slot_gen[OPS];
static int freed_young;
static JcEnt *find(u32 h) {
    s32 x;
    for (x = jc_bucket[h & (JC_BUCKETS - 1)]; x >= 0; x = jce[x].next)
        if (jce[x].hash == h && jce[x].live && jce[x].inmap) return &jce[x];
    return 0;
}
/* an op's frame: its list found (read), or made (an allocation that can fail: "no room") */
static int op(u32 i, u32 *noroom, u32 *made) {
    u32 h = 0x1000u + i * 7919u;
    JcEnt *e = find(h);
    if (!e) {
        if (!(e = jc_alloc(512, 2, 0))) {
            ++*noroom;
            return 0;
        }
        e->hash = h;
        e->next = jc_bucket[h & (JC_BUCKETS - 1)];
        jc_bucket[h & (JC_BUCKETS - 1)] = (s32)(e - jce);
        e->inmap = 1;
        ++*made;
        slot[i] = e;
        slot_gen[i] = e->gen;
    }
    e->last = jc_frame;
    return 1;
}
static void check_scout(void) {
    u32 k, sg = 0;
    for (k = 0; k < jc_pool[0].scout; k++) {
        JcEnt *e = &jce[jc_pool[0].base + ((jc_pool[0].head + k) & (jc_pool[0].capacity - 1))];
        EXPECT(e->live && !e->inmap);
        sg += e->glen;
    }
    EXPECT(sg == jc_pool[0].sg && jc_pool[0].scout <= jc_pool[0].n);
}
/* 100 hot ops fill pool 0 (64 KiB of 512-byte lists: 128), then the view turns: `join` new ops join and only the `stay`
 * oldest (the ring's head) stay in view */
static u32 run(int ahead, u32 stay, u32 join, u32 *made_out) {
    u32 f, i, noroom = 0, made = 0, j;
    kh1_cmd_natjcahead = ahead;
    jc_reset();
    jc_frame = 100;
    for (f = 0; f < 400; f++) {
        for (i = 0; i < OPS; i++)
            if (f < 100 ? i < 100 : i < stay || (i >= 100 && i < 100 + join)) op(i, &noroom, &made);
        jc_frame++;
        for (i = 0; i < OPS; i++) /* nothing read within JC_KEEP frames was freed */
            if (slot[i] && slot[i]->gen == slot_gen[i] && !slot[i]->live && jc_frame - slot[i]->last <= JC_KEEP)
                freed_young++;
        check_scout();
    }
    for (j = 0; j < OPS; j++) slot[j] = 0;
    *made_out = made;
    return noroom;
}
int main(void) {
    u32 off, on, made_off, made_on, a0;
    kh1_cmd_natjcmap = 4; /* (natra-7: the halves this test's stall is sized for) */
    kh1_natjc_mem = gpu;
    kh1_natjc_bytes = sizeof gpu;
    EXPECT(kh1_cmd_natjcahead == 4); /* (on by default) */
    off = run(0, 60, 60, &made_off);
    EXPECT(kh1_cmd_natjc_ahead == 0 && kh1_cmd_natjc_aheadfreed == 0);
    on = run(4, 60, 60, &made_on);
    EXPECT(kh1_cmd_natjc_ahead > 0 && kh1_cmd_natjc_aheadfreed > 0);
    printf("jcahead_test: no room %u with natjcahead=0 (%u lists made), %u with 4 (%u made, %u taken out ahead)\n", off,
           made_off, on, made_on, kh1_cmd_natjc_ahead);
    EXPECT(off > 5000);                 /* (the stall: new ops wait on hot heads one at a time) */
    EXPECT(on * 10 < off);              /* (the margin ahead: an order of magnitude fewer) */
    EXPECT(made_on < made_off + 60);    /* (the hot entries made again: a few) */
    /* the FIFO's own case (the departing ops are the oldest): nothing taken ahead, no failure either way */
    a0 = kh1_cmd_natjc_ahead;
    EXPECT(run(0, 60, 20, &made_off) == 0 && run(4, 60, 20, &made_on) == 0 && made_on == made_off);
    EXPECT(kh1_cmd_natjc_ahead == a0);
    EXPECT(!freed_young);
    printf("jcahead_test: %s\n", fails ? "FAIL" : "PASS");
    return fails != 0;
}
