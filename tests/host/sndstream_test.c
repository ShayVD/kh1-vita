/* A voice stream through the SPU2 model (2026-12-22, #469 and #383; docs/voice-streams.md): the game's sound driver
 * plays a voice clip through a 4 KiB ring in sound RAM and polls the voice's NAX to know which 2 KiB half it may
 * overwrite.  This test is that driver in miniature (no disc, no driver needed): it streams numbered clips as the
 * Vita's two sound threads do (the ticks AHEAD of the mix, spu2.c's deferred mode) and checks that the output holds
 * every block once, in order, from the first, on the ARM mix and with the voices on the audio DSP's stand-in
 * (tools/host/ngsstub.c, sndngs=1).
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

/* plays the clip and compares the output's blocks with the clip's; returns how many are wrong */
static int play(const char *what, int blocks, int ahead) {
    static s16 out[2 * TICK * 400];
    int t, ticks = (blocks * 28) / TICK + ahead + 24, mixed = 0, half = 0, first = -1, k, bad = 0;
    make_clip(blocks);
    chunk = 0;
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
    for (t = 0; t < ticks; t++) {
        if (t) {
            int h = ((sd(10, V(0x22), 0) - BUF) & HALF) != 0;
            if (h != half) half = h, load(); /* the half the voice has left */
        }
        kh1_spu2_tick_mark();
        for (; mixed <= t - ahead && kh1_spu2_apply_tick(); mixed++) kh1_spu2_mix(out + 2 * TICK * mixed, TICK);
    }
    while (kh1_spu2_apply_tick()) kh1_spu2_mix(out + 2 * TICK * mixed++, TICK);
    for (k = 0; k < TICK * mixed && first < 0; k++)
        if (out[2 * k] > 1000) first = k;
    for (k = 0; k < blocks; k++) {
        int at = first + 28 * k + 14, v = first >= 0 && at < TICK * mixed ? out[2 * at] : 0;
        int full = 4096 * 0x7FFE / 0x8000 * 0x7FFE / 0x8000, lev = (v + full / 2) / full;
        if (lev != 1 + k % 7) {
            if (bad++ < 3) printf("  %s: block %d plays level %d, not %d\n", what, k, lev, 1 + k % 7);
        }
    }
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

/* four clips on one voice; *lost: the counter of chunks written over sound not played yet */
static int run(const char *name, const Kh1NgsOps *ngs, int ahead, u32 *lost) {
    char what[64];
    int bad = 0, i;
    u32 lost0 = kh1_spu2_stream_n[2];
    static const int blocks[4] = { 700, 450, 880, 390 }; /* ends in both halves: the next clip finds NAX in either */
    kh1_spu2_reset();
    kh1_spu2_ngs = ngs;
    sd(5, 0x0900 | 1, 0x3FFF);
    sd(5, 0x0A00 | 1, 0x3FFF);
    sd(7, 0x1800 | 1, 1);
    sd(7, 0x1A00 | 1, 1);
    kh1_spu2_set_deferred(1);
    for (i = 0; i < 4; i++) {
        sprintf(what, "%s, clip %d", name, i);
        bad += play(what, blocks[i], ahead);
    }
    kh1_spu2_set_deferred(0);
    *lost = kh1_spu2_stream_n[2] - lost0;
    printf("%s: %u chunks over sound not played yet\n", name, *lost);
    return bad;
}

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
    /* the off switch is the mix before the fix: the clips lose their start, and the log's counter says so */
    kh1_spu2_naxsync = 0;
    if (!run("sndnax=0, 8 ticks ahead", 0, 8, &lost) || !lost) {
        printf("sndstream_test: FAIL (sndnax=0 lost nothing, or the counter missed it: %u)\n", lost);
        return 1;
    }
    printf("sndstream_test: PASS\n");
    return 0;
}
