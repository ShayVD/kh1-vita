/* The skip run's guard (host/port/sceneskip.c, config.txt skipguard=, docs/skip-run-stalls.md).  Vita 0.8.295 froze
 * after a skipped event on Destiny Islands' second day: the skip run reached the raft's race (and, skipped earlier,
 * the name entry), which wait for the player, and never ended.  Here, with sceneskip.c alone and stand-ins for the
 * game symbols it names, the pad's read (kh1_sceneskip_pad) once a "frame":
 *   - START in an event starts a skip run (D_0037A378 bit 0), as before;
 *   - the name entry (script library 392) reached in a skip run lifts it at once (bit 0 cleared, "the event's skip run
 *     is over" next frame); with skipguard=0 the skip run stays;
 *   - while the name entry is open START is the game's (not hidden) and starts no skip run; once it closes
 *     (func_0024d490) START skips again;
 *   - a skip run whose VMs do not move is lifted after about 120 frames (118-122, skipstall='s default; 300 with
 *     skipstall=300); one whose VM moves every frame is not lifted in 1,000; with skipguard=0 a still one is not lifted
 *     in 1,000.
 * Built (tests/port_selftest.sh): gcc -std=gnu89 -O1 -w -DKH1_HOST -Iinclude -Ihost/include
 * tests/host/skipguard_test.c host/port/sceneskip.c. */
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "data/types/vm_rec.h"

typedef s32 (*VmOpFn)(VmRec *, s32);

static int disp_calls;
s32 func_001dcad0(VmRec *vm, s32 k) { (void)vm; (void)k; disp_calls++; return 2; }
s32 func_001dca88(VmRec *vm) { (void)vm; return 2; }
VmOpFn D_0037A198[33] = {[24] = func_001dcad0};

s32 D_0037A378, D_002BBDE0, D_002C130C, D_004D9330, D_004D9340, D_0039A570, D_003A7980, D_003B4D90, D_003C21A0;
volatile s32 D_002C1308;
u8 D_00389C90[0x4000], D_00629E70[0x400];
VmRec D_0038D170[2], D_0039A580[1], D_003A7990[1], D_003B4DA0[1];
static int resets;
void func_001caae0(void) { resets++; }
static unsigned long frame;
unsigned long kh1_host_frame(void) { return frame; }
int kh1_movie_skip(void) { return 0; }
int kh1_movie_skippable(void) { return 0; } /* the cutscene pause menu (2026-12-03) */
static s32 name_closed = 1;
s32 func_0024d490(void) { return name_closed; }
unsigned int kh1_host_cd_reads; /* the ports' main.c */
extern int kh1_skip_scenes, kh1_skip_guard, kh1_skip_stall;
void kh1_sceneskip_pad(u8 *data);

static int fails, checks;
static void check(int ok, const char *what) {
    checks++;
    if (!ok) {
        fails++;
        fprintf(stderr, "skipguard_test: FAIL %s\n", what);
    }
}

static s8 code[64 * 4]; /* the VMs' code: instruction 16 (push32) everywhere, so a VM is never "idle" (9) */

/* a pad read; START held or not; returns the pad's byte 0 as the game would read it */
static u8 pad(int start) {
    u8 d[8];
    memset(d, 0xff, sizeof d);
    if (start) d[0] &= ~0x08;
    frame++;
    kh1_sceneskip_pad(d);
    return d[0];
}

/* a fresh event in the field, no skip run (the file's statics settle over a few released frames) */
static void event(void) {
    int i;
    D_0037A378 = 2;
    D_002BBDE0 = 3;
    name_closed = 1;
    for (i = 0; i < 3; i++) pad(0);
}

static void skip(void) {
    pad(1);
    pad(0);
}

int main(void) {
    static VmRec vm;
    char what[160];
    int i, lifted_at;
    u8 b;

    for (i = 0; i < 64; i++) code[i * 4 + 3] = 16;
    D_0039A570 = 2;
    D_0038D170[0].code = code;
    D_0038D170[1].code = code;
    kh1_skip_scenes = 1;
    check(kh1_skip_guard == 1, "skipguard on by default");

    /* START skips */
    event();
    skip();
    check((D_0037A378 & 3) == 3, "START in an event starts a skip run");

    /* the name entry in the skip run lifts it */
    D_0037A198[24](&vm, 392);
    check(!(D_0037A378 & 1), "the name entry (lib 392) lifts the skip run");
    name_closed = 0;
    i = resets;
    pad(0);
    check(resets == i + 1, "the lifted skip run is over at the next read (windows' bookkeeping reset)");

    /* START in the open name entry is the game's */
    pad(0);
    b = pad(1);
    check(!(D_0037A378 & 1) && !(b & 0x08), "START in the open name entry: no skip run, START reaches the game");
    pad(0);
    name_closed = 1;
    skip();
    check((D_0037A378 & 1) != 0, "START skips again once the name entry has closed");

    /* skipguard=0: the name entry does not lift */
    kh1_skip_guard = 0;
    event();
    skip();
    D_0037A198[24](&vm, 392);
    check((D_0037A378 & 1) != 0, "skipguard=0: the name entry leaves the skip run on");
    name_closed = 1;
    kh1_skip_guard = 1;

    /* a still skip run is lifted after about 120 frames (skipstall='s default), 300 with skipstall=300 */
    {
        static const int stall[2] = {0, 300};
        int k;
        for (k = 0; k < 2; k++) {
            int want = stall[k] ? stall[k] : 120;
            if (stall[k]) kh1_skip_stall = stall[k];
            D_0037A378 = 2;
            event();
            skip();
            lifted_at = -1;
            for (i = 1; i <= 1000 && lifted_at < 0; i++) {
                pad(0);
                if (!(D_0037A378 & 1)) lifted_at = i;
            }
            snprintf(what, sizeof what, "a still skip run lifted after about %d frames (at %d)", want, lifted_at);
            check(lifted_at >= want - 2 && lifted_at <= want + 2, what);
        }
        kh1_skip_stall = 120;
    }

    /* one that moves is not */
    event();
    skip();
    for (i = 1; i <= 1000; i++) {
        D_0038D170[0].pc = i & 31;
        pad(0);
    }
    check((D_0037A378 & 1) != 0, "a skip run whose VM moves every frame is not lifted in 1,000 frames");

    /* skipguard=0: a still one stays */
    kh1_skip_guard = 0;
    event();
    skip();
    for (i = 1; i <= 1000; i++) pad(0);
    check((D_0037A378 & 1) != 0, "skipguard=0: a still skip run is not lifted");

    printf("skipguard_test: %d of %d checks passed\n", checks - fails, checks);
    return fails != 0;
}
