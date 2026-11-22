/* 2026-11-07 (natcall=1, host/port/vu1.c nc_owe / nc_flush, docs/native-plan.md "Stage 5"): the unpacks a P13 hit leaves
 * owed against writing every unpack at once.  Random sequences of V4-32 unpacks (starts 0, 0x100, 0x200 and 0x3F0, which
 * wraps; lengths 1-256), each either owed (held, then nc_owe, as nd_13's hit), written at once (held, then nc_flush, as
 * any other unpack), or two held and owed together, with reads (what start_run, unpack and the parses do before they
 * touch VU memory: nc_flush when anything is owed) and the send's end (kh1_vif1_end) among them.  At every read and end
 * VU memory must be what writing each unpack at once gives; some owed unpacks must have gone unwritten (covered by a
 * later one of the same start), and the owed list never grows past NC_MAX.  No game data. */
#include <stdlib.h>
#include <string.h>
#include "common.h"
#include "../../host/port/vu1.c"
#include "../../host/port/natdraw.c"
float kh1_depth_f32(u32 z, u32 psm) { return (float)z * (float)psm; }
unsigned long kh1_host_frame(void) { return 0; }
int printf(const char *, ...);
void *malloc(__SIZE_TYPE__);

static u32 rs = 777;
static u32 rnd(void) {
    rs = rs * 1103515245u + 12345u;
    return rs >> 8;
}

static u32 ref[DATA_QW][4];
static u32 pool[1 << 16][4], np;
static const u32 starts[4] = { 0, 0x100, 0x200, 0x3F0 };

/* an unpack's words, its entry in nc_q (held as kh1_vif1_data_n holds one) and its write into ref */
static void hold(void) {
    u32 a = starts[rnd() & 3], n = 1 + rnd() % 256, j, f;
    NcUp *e = &nc_q[nc_n++];
    if (np + n > sizeof pool / 16) np = 0;
    for (j = 0; j < n; j++)
        for (f = 0; f < 4; f++) pool[np + j][f] = rnd() ^ rnd() << 12;
    e->w = pool[np];
    e->cmd = 0x6C;
    e->imm = 0x8000;
    e->num = n;
    e->words = n * 4;
    e->cl = e->wl = 1;
    e->addr = a;
    for (j = 0; j < n; j++) memcpy(ref[(a + j) & (DATA_QW - 1)], pool[np + j], 16);
    np += n;
}

int main(void) {
    u32 seq, step, reads = 0, bad = 0, maxlz = 0, i;
    /* #262: 5000 sequences in the selftest's quick set (KH1_SELFTEST_QUICK=1, the emulated Linux container) */
    u32 nseq = getenv("KH1_SELFTEST_QUICK") && !strcmp(getenv("KH1_SELFTEST_QUICK"), "1") ? 5000u : 20000u;
    kh1_vu1_natcall = 1;
    kh1_vu1_natchain = 1;
    for (seq = 0; seq < nseq; seq++) {
        kh1_vif1_reset();
        np = 0;
        for (i = 0; i < DATA_QW; i++) {
            u32 f;
            for (f = 0; f < 4; f++) mem[i][f] = ref[i][f] = rnd();
        }
        for (step = 0; step < 40; step++) {
            u32 r = rnd() % 10;
            if (r < 6) { /* a hit: held, then owed */
                hold();
                nc_owe();
            } else if (r < 8) { /* any other unpack: written now (the owed ones first) */
                hold();
                nc_flush();
            } else if (r == 8) { /* two held, owed together */
                hold();
                hold();
                nc_owe();
            } else { /* something reads VU memory */
                if (NC_ANY) nc_flush();
                reads++;
                if (memcmp(mem, ref, sizeof mem) && !bad++)
                    printf("vu1owe: sequence %u step %u: VU memory differs at a read\n", seq, step);
            }
            if (nc_lzn > maxlz) maxlz = nc_lzn;
        }
        kh1_vif1_end();
        reads++;
        if ((NC_ANY || memcmp(mem, ref, sizeof mem)) && !bad++)
            printf("vu1owe: sequence %u: VU memory differs at the send's end\n", seq);
    }
    printf("vu1owe: %u reads, %u owed, %u of them never written (%u qwords), at most %u owed at once\n", reads,
           kh1_vu1_nc_owed, kh1_vu1_nc_saved, kh1_vu1_nc_saved_qw, maxlz);
    if (bad || !kh1_vu1_nc_saved || maxlz > NC_MAX) {
        printf("vu1owe_test: FAIL (%u differ)\n", bad);
        return 1;
    }
    printf("vu1owe_test: PASS\n");
    return 0;
}
