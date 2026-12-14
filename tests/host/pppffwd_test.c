/* The skip run's effect fast-forward (host/ovr/pppstep.c; config.txt pppffwd=, pppffwdchk=; docs/ppp-heap.md "Skip runs
 * filled the heap").  0.0.68 crashed on the Vita in a skip run in Disney Castle's hangar (world 2 room 5): with the
 * later checks cut to their time, an effect's instances aged one frame a pass of the stepper while the instances due
 * in the pass's 64 steps were still made, so they piled up until the effects' heap had no room and func_00182588
 * wrote through the allocator's NULL.  Here pppstep.c runs alone, with stand-ins for the game's stepper and for one
 * effect's step and check, modelled on the game's:
 *   - the stepper (kh1c_func_00181738) gives the effect 64 steps and checks a pass in a skip run (D_002BC740 == 1),
 *     one otherwise;
 *   - the step makes every instance due by the effect's time (one each 0x1000, as func_001837a8 makes the slots'
 *     instances), so a step left out only delays them to the next step;
 *   - the check ages each instance one frame and frees those LIFE frames old (pppStepPrograms), then moves the
 *     effect's time on 0x1000 (func_00183878's tail).
 * Checked: with pppffwdchk=1 (the port's default, tests/port_selftest.sh checks ppp.c) the instances stay at most
 * LIFE + 64 over 100 skip-run passes, as with pppffwd=0, and the later steps are still left out; with pppffwdchk=0
 * they climb past 1,000 (the crash's way); outside skip runs nothing is left out.
 * Built (tests/port_selftest.sh): gcc -std=gnu89 -O1 -w -DKH1_HOST -Iinclude -Ihost/include
 * tests/host/pppffwd_test.c host/ovr/pppstep.c. */
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "../port/ppp_batch.h"
#include "data/pieces/D_00364130.h"
#include "data/types/text_00110000_h3.h"

#define LIFE 20
#define CAP 100000

/* pppstep.c's game symbols */
U00364130 D_00364130;
SndSlot *D_004E3450;
s32 D_004E344C, D_002BC740, D_00615E60, D_0061621C;
u8 D_00615E40[16] __asm__("D_00615E40");
int kh1_scene_log;
unsigned long kh1_host_frame(void) { return 0; }
/* ppp.c's (the defaults are ppp.c's own, checked by tests/port_selftest.sh) */
int kh1_ppp_ffwd = 1, kh1_ppp_ffwd_chk = 1;
u32 kh1_ppp_ffwd_total, kh1_ppp_ffwd_steps, kh1_ppp_steps_total, kh1_ppp_effects_total, kh1_ppp_parts_total;

void func_00183840(void *e);
s32 func_00183878(void *e, s32 draw);
void func_00181738(void);

static u32 age[CAP]; /* the effect's instances, their frames */
static u32 ninst, made_to, most;
static PObj_364130 *fx;

static s32 *ftime(void) { return &fx->x58; }

void kh1c_func_00183840(void *e) { /* the step: the instances due by the effect's time */
    (void)e;
    while (made_to + 0x1000 <= (u32)*ftime()) {
        made_to += 0x1000;
        if (ninst < CAP) age[ninst++] = 0;
    }
    if (ninst > most) most = ninst;
}

s32 kh1c_func_00183878(void *e, s32 draw) { /* the check: instances a frame on, the old ones freed, the time on */
    u32 i, k = 0;
    (void)e; (void)draw;
    for (i = 0; i < ninst; i++)
        if (++age[i] < LIFE) age[k++] = age[i];
    ninst = k;
    *ftime() += 0x1000;
    return 0;
}

void kh1c_func_00181738(void) { /* the stepper: 64 steps a pass in a skip run (128 vblanks, a step every 2) */
    int i, n = D_002BC740 == 1 ? 64 : 1;
    for (i = 0; i < n; i++) {
        func_00183840(fx);
        func_00183878(fx, 0);
    }
}

static void reset(void) {
    memset(&D_00364130, 0, sizeof D_00364130);
    fx = &D_00364130.pObj[0];
    fx->flags = 1;
    *(s32 *)((u8 *)fx + 0x54) = 0x7FFFFFFF; /* its end: never */
    ninst = made_to = most = 0;
    kh1_ppp_ffwd_steps = 0;
}

static u32 run(int ffwd, int chk, int skip, int passes) {
    int i;
    reset();
    kh1_ppp_ffwd = ffwd;
    kh1_ppp_ffwd_chk = chk;
    D_002BC740 = skip;
    for (i = 0; i < passes; i++) func_00181738();
    return most;
}

static int fails, checks;
static void check(int ok, const char *what) {
    checks++;
    if (!ok) {
        fails++;
        printf("pppffwd_test: FAIL %s\n", what);
    }
}

int main(void) {
    u32 full, chk1, chk0, steps;
    full = run(0, 1, 1, 100);
    check(full <= LIFE + 64, "pppffwd=0: the instances stay at most LIFE + 64");
    chk1 = run(1, 1, 1, 100);
    steps = kh1_ppp_ffwd_steps;
    printf("pppffwd_test: the most instances in 100 skip-run passes: pppffwd=0 %u, pppffwdchk=1 %u, ", full, chk1);
    check(chk1 <= LIFE + 64, "pppffwdchk=1: the instances stay at most LIFE + 64");
    check(steps == 100 * 63, "pppffwdchk=1: the later steps still left out (63 a pass)");
    chk0 = run(1, 0, 1, 100);
    printf("pppffwdchk=0 %u\n", chk0);
    check(chk0 > 1000, "pppffwdchk=0: the instances pile up (the time-only checks)");
    run(1, 1, 0, 1000);
    check(kh1_ppp_ffwd_steps == 0 && most <= LIFE + 1, "outside skip runs: nothing left out");
    if (fails) return 1;
    printf("pppffwd_test: %d of %d checks passed\n", checks, checks);
    return 0;
}
