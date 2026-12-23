/* A voice stream through the SPU2 model (2026-12-22, #469 and #383; docs/voice-streams.md): the game's sound driver
 * plays a voice clip through a 4 KiB ring in sound RAM and polls the voice's NAX to know which 2 KiB half it may
 * overwrite.  This test is that driver in miniature (no disc, no driver needed): it streams numbered clips as the
 * Vita's two sound threads do (the ticks AHEAD of the mix, spu2.c's deferred mode) and checks that the output holds
 * every block once, in order, from the first, on the ARM mix and with the voices on the audio DSP's stand-in
 * (tools/host/ngsstub.c, sndngs=1).  It then does the same with the two threads short of CPU (starve below): two cores
 * in virtual time, with a load above the sound's priority on them as the recording thread's is.
 *   cc -std=gnu89 -DKH1_HOST -Iinclude -Ihost/include -Ihost/port -o sndstream_test tests/host/sndstream_test.c \
 *       tools/host/ngsstub.c host/port/spu2.c
 * Not part of the PS2 build. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common.h"
#include "iop.h"
#include "sndngs.h"

void kh1_spu2_reset(void);
void kh1_spu2_mix(s16 *out, int frames);
void kh1_spu2_set_deferred(int on);
void kh1_spu2_tick_mark(void);
int kh1_spu2_apply_tick(void);
extern const Kh1NgsOps kh1_ngs_stub;
extern int kh1_spu2_naxsync;
extern u32 kh1_spu2_stream_n[4];

/* the IOP side spu2.c links against */
static u8 iop_ram[0x2000];
u8 *kh1_iop_ptr(u32 addr, u32 size) { return addr + size <= sizeof iop_ram ? iop_ram + addr : 0; }
void kh1_iop_rec(u32 tag, u32 a, u32 b, u32 c, u32 d, const void *p, u32 len) {}
void kh1_iop_raise_trans(int core) {}
void kh1_iop_set_trans_handler(int core, u32 func, u32 arg) {}

#define BUF 0x6000  /* the stream's ring in sound RAM, as the driver's first stream has it */
#define HALF 0x800
#define TICK 200
#define V(reg) ((reg) << 8 | 1) /* core 1's voice 0 */
#define MAXB 1000

static u32 sd(int fn, u32 a, u32 b) {
    u32 p[5];
    p[0] = a, p[1] = b, p[2] = p[3] = p[4] = 0;
    return kh1_sd_call(fn, p);
}

/* a clip: the 48-byte VAG header ("VAGp": its 'A' is the first block's flag byte), then blocks of one level each,
 * 1 + block % 7, so a block's place in the clip shows in the output.  No end flag: the driver plays on into silence and
 * then keys the voice off, wherever in the ring it is */
static u8 clip[48 + 16 * MAXB + 2 * HALF];
static int clip_blocks;
static void make_clip(int blocks) {
    int k;
    memset(clip, 0, sizeof clip);
    memcpy(clip, "VAGp", 4);
    for (k = 0; k < blocks; k++) memset(clip + 48 + 16 * k + 2, (1 + k % 7) * 0x11, 14);
    clip_blocks = blocks;
}
/* the clip's nth 2 KiB (silence past its end) into the ring's half n & 1; the second half's last block loops back */
static int chunk;
static void load(void) {
    u32 p[5];
    if (chunk * HALF >= 48 + 16 * clip_blocks) memset(iop_ram, 0, HALF);
    else memcpy(iop_ram, clip + chunk * HALF, HALF);
    if (chunk & 1) iop_ram[HALF - 15] = 3;
    p[0] = 1, p[1] = 0, p[2] = 0, p[3] = BUF + (chunk & 1) * HALF, p[4] = HALF;
    kh1_sd_call(17, p);
    chunk++;
}

static int half; /* the half NAX was last seen in */
static void start(int blocks) {
    make_clip(blocks);
    chunk = half = 0;
    load();
    load();
    sd(9, V(0x20), BUF + 48); /* SSA past the header, LSA the ring's start */
    sd(9, V(0x21), BUF);
    sd(5, V(0x00), 0x3FFF);
    sd(5, V(0x01), 0x3FFF);
    sd(5, V(0x02), 0x1000);
    sd(5, V(0x03), 0x00FF); /* attack at once, no decay, a held sustain */
    sd(5, V(0x04), 0x1FC0);
    sd(7, V(0x15), 1);
}
static void poll(void) {
    int h = ((sd(10, V(0x22), 0) - BUF) & HALF) != 0;
    if (h != half) half = h, load(); /* the half the voice has left */
}

/* how many of the clip's blocks are not in their place in out[from..to), counted from its first sound */
static int check(const char *what, const s16 *out, int from, int to, int blocks) {
    int first = -1, k, bad = 0;
    for (k = from; k < to && first < 0; k++)
        if (out[2 * k] > 1000) first = k;
    for (k = 0; k < blocks; k++) {
        int at = first + 28 * k + 14, v = first >= 0 && at < to ? out[2 * at] : 0;
        int full = 4096 * 0x7FFE / 0x8000 * 0x7FFE / 0x8000, lev = (v + full / 2) / full;
        if (lev != 1 + k % 7) {
            if (bad++ < 3) printf("  %s: block %d plays level %d, not %d\n", what, k, lev, 1 + k % 7);
        }
    }
    return bad;
}

/* plays the clip and compares the output's blocks with the clip's; returns how many are wrong */
static int play(const char *what, int blocks, int ahead) {
    static s16 out[2 * TICK * 400];
    int t, ticks = (blocks * 28) / TICK + ahead + 24, mixed = 0, bad;
    start(blocks);
    for (t = 0; t < ticks; t++) {
        if (t) poll();
        kh1_spu2_tick_mark();
        for (; mixed <= t - ahead && kh1_spu2_apply_tick(); mixed++) kh1_spu2_mix(out + 2 * TICK * mixed, TICK);
    }
    while (kh1_spu2_apply_tick()) kh1_spu2_mix(out + 2 * TICK * mixed++, TICK);
    bad = check(what, out, 0, TICK * mixed, blocks);
    printf("%s: %d blocks, %d wrong\n", what, blocks, bad);
    sd(7, V(0x16), 1); /* the voice stays where it stopped */
    kh1_spu2_tick_mark();
    while (kh1_spu2_apply_tick()) kh1_spu2_mix(out, TICK);
    return bad;
}

/* the next clip's SSA written while a key on still waits: NAX is the key on's */
static int ssa_ahead(void) {
    u32 nax;
    kh1_spu2_reset();
    kh1_spu2_ngs = 0;
    kh1_spu2_set_deferred(1);
    sd(9, V(0x20), BUF + 48);
    sd(7, V(0x15), 1);
    sd(9, V(0x20), 0x9000);
    nax = sd(10, V(0x22), 0);
    kh1_spu2_tick_mark();
    kh1_spu2_apply_tick();
    printf("SSA rewritten behind a key on: NAX %x, then %x\n", nax, sd(10, V(0x22), 0));
    return nax != BUF + 48 || sd(10, V(0x22), 0) != BUF + 48;
}

static const int blocks[4] = { 700, 450, 880, 390 }; /* ends in both halves: the next clip finds NAX in either */
static void begin(const Kh1NgsOps *ngs) {
    kh1_spu2_reset();
    kh1_spu2_ngs = ngs;
    sd(5, 0x0900 | 1, 0x3FFF);
    sd(5, 0x0A00 | 1, 0x3FFF);
    sd(7, 0x1800 | 1, 1);
    sd(7, 0x1A00 | 1, 1);
    kh1_spu2_set_deferred(1);
}

/* four clips on one voice; *lost: the counter of chunks written over sound not played yet */
static int run(const char *name, const Kh1NgsOps *ngs, int ahead, u32 *lost) {
    char what[64];
    int bad = 0, i;
    u32 lost0 = kh1_spu2_stream_n[2];
    begin(ngs);
    for (i = 0; i < 4; i++) {
        sprintf(what, "%s, clip %d", name, i);
        bad += play(what, blocks[i], ahead);
    }
    kh1_spu2_set_deferred(0);
    *lost = kh1_spu2_stream_n[2] - lost0;
    printf("%s: %u chunks over sound not played yet\n", name, *lost);
    return bad;
}

/* ---- the two threads short of CPU ----
 * host/vita/audio.c's tick thread, mixer and output in virtual time, STEP us at a time: the tick thread at most AHEAD
 * ticks ahead, the mixer filling the ring to LEAD frames, the output taking GRAIN frames when they are due (a grain the
 * ring cannot fill is "short": silence, a gap).  The load runs above both threads' priority: busy us of every period
 * us, on `cores` cores at once; the sound has those cores only.  The costs are the console's (0.4.43: ~520 ms of every
 * 2 s for the two).  What a tick writes to sound RAM and reads of NAX happens as it starts, and its register writes
 * reach the log as it ends, so a tick the load interrupts is caught half done. */
#define STEP 50
#define TICK_US 450
#define MIX_US 650
#define AHEAD 8
#define LEAD 3072
#define GRAIN 256
typedef struct { const char *name; int cores, busy, period; } Load;
static int starve(const char *path, const Kh1NgsOps *ngs, const Load *l, int *shorts, u32 *lost) {
    static s16 out[2 * TICK * 1200];
    int from[5], tleft = 0, mleft = 0, ticks = 0, mixed = 0, level = 0, due = 0, played = 0, now, i, t = 0, clip_n = 0;
    int bad = 0, grains = 0;
    u32 lost0 = kh1_spu2_stream_n[2];
    char what[96];
    *shorts = 0;
    begin(ngs);
    for (i = 0; i < 5; i++) from[i] = 0;
    for (now = 0; clip_n < 4 || mixed < ticks; now += STEP) {
        int cpu = now % l->period < l->busy ? 0 : l->cores;
        if (now > 60000000) { printf("  %s, %s: stuck\n", path, l->name); return 1; }
        /* the tick thread */
        if (!tleft && clip_n < 4 && ticks - mixed < AHEAD) {
            int len = blocks[clip_n] * 28 / TICK + AHEAD + 24;
            if (!t) from[clip_n] = ticks * TICK, start(blocks[clip_n]);
            else if (t < len) poll();
            else if (t == len) sd(7, V(0x16), 1);
            if (++t > len + 12) t = 0, clip_n++; /* a pause, so the key off is out before the next clip */
            tleft = TICK_US;
        }
        if (tleft && cpu) {
            cpu--;
            if (!(tleft -= STEP)) kh1_spu2_tick_mark(), ticks++;
        }
        /* the mixer */
        if (!mleft && level < LEAD && mixed < ticks && kh1_spu2_apply_tick()) {
            kh1_spu2_mix(out + 2 * TICK * mixed, TICK);
            mleft = MIX_US;
        }
        if (mleft && cpu && !(mleft -= STEP)) mixed++, level += TICK;
        /* the output, from the first full ring on: 48 frames a ms */
        if (level >= LEAD) played = 1;
        if (played && (due += 48 * STEP) >= GRAIN * 1000) {
            due -= GRAIN * 1000, grains++;
            if (level < GRAIN) ++*shorts, level = 0;
            else level -= GRAIN;
        }
    }
    from[4] = TICK * mixed;
    for (i = 0; i < 4; i++) {
        sprintf(what, "%s, %s, clip %d", path, l->name, i);
        bad += check(what, out, from[i], from[i + 1], blocks[i]);
    }
    kh1_spu2_set_deferred(0);
    *lost = kh1_spu2_stream_n[2] - lost0;
    printf("%s, %s: %d blocks wrong, %u lost chunks, %d of %d buffers short\n", path, l->name, bad, *lost, *shorts, grains);
    return bad;
}

static const Load loads[] = {
    { "no load", 2, 0, 16650 },
    { "load 8.6 of 16.7 ms on both cores", 2, 8600, 16650 }, /* the recording's ~1,030 ms of 2 s, on each */
    { "load 8.6 of 16.7 ms, one core", 1, 8600, 16650 },
    { "both cores gone 40 of 100 ms", 2, 40000, 100000 },
    { "both cores gone 150 of 400 ms", 2, 150000, 400000 },
    { "load 14 of 16.7 ms, one core", 1, 14000, 16650 }, /* no room for the sound: it must run dry */
};
#define ROOM 4 /* the loads that leave the sound enough: no short buffer */

int main(void) {
    u32 lost, all = 0;
    int bad = run("ARM mix, no lead", 0, 0, &lost);
    all += lost;
    bad += run("ARM mix, 8 ticks ahead", 0, 8, &lost);
    all += lost;
    bad += run("sndngs, 8 ticks ahead", &kh1_ngs_stub, 8, &lost);
    all += lost;
    if (all) { printf("sndstream_test: FAIL (the counter saw %u lost chunks)\n", all); return 1; }
    if (bad) { printf("sndstream_test: FAIL (%d blocks wrong)\n", bad); return 1; }
    if (ssa_ahead()) { printf("sndstream_test: FAIL (NAX is not the key on's start)\n"); return 1; }
    /* short of CPU the output may run dry, but what it plays is still every block of the clips in order */
    {
        u32 i, j;
        for (j = 0; j < 2; j++)
            for (i = 0; i < sizeof loads / sizeof *loads; i++) {
                int shorts;
                bad += starve(j ? "sndngs" : "ARM mix", j ? &kh1_ngs_stub : 0, &loads[i], &shorts, &lost);
                bad += lost;
                if ((shorts != 0) != (i >= ROOM)) { printf("sndstream_test: FAIL (%s: %d short)\n", loads[i].name, shorts); return 1; }
            }
        if (bad) { printf("sndstream_test: FAIL (%d blocks wrong or lost short of CPU)\n", bad); return 1; }
    }
    /* the off switch is the mix before the fix: the clips lose their start, and the log's counter says so */
    kh1_spu2_naxsync = 0;
    if (!run("sndnax=0, 8 ticks ahead", 0, 8, &lost) || !lost) {
        printf("sndstream_test: FAIL (sndnax=0 lost nothing, or the counter missed it: %u)\n", lost);
        return 1;
    }
    printf("sndstream_test: PASS\n");
    return 0;
}
