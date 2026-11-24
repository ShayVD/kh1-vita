/* The cutscene skip (config.txt's skipscenes=1, the mod menu's "Skip cutscenes", KH1_HOST_SKIPSCENES=1 on the
 * host): START during a scene skips it, through the game's own paths only.  Every port's pad read passes its
 * libpad2 bytes through kh1_sceneskip_pad (host/vita/pad.c, host/null/pad.c), once a game frame.
 *
 *   - An event scene (the script VM's event, D_0037A378 bit 1: func_001cd748 sets it at the event's start,
 *     func_001cd7e8 clears it at its end; pause.c's func_001140a0 then picks the event pause, mode 1): START
 *     sets D_0037A378 bit 0, the engine's skip run.  Final Mix's event code still honours it everywhere:
 *     the frame's time D_002BBDFC is 128 instead of at most 5 (display.c), so the script's waits, moves and
 *     camera tweens end at once (vm_lib.nofill.c, script_vm.c's wait end places the entities); the message
 *     windows (msgwin.c), voices (voice.nofill.c), sounds (sound.c) and event effects (effect.norlo.c) are
 *     left out; the screen is black (brightfade.c, with system message 0xF after 120 frames).  The script
 *     itself runs every instruction to its end, so its flags, items, party, room and positions are the ones
 *     a full play leaves.  The script's own end of a skip (lib 477, func_001d87d8) clears the bit, as does a
 *     new room's script (func_001c2ec8); if the event ends with it still set, it is cleared here, so the
 *     field never runs at the skip's speed.  Nothing in Final Mix's main ELF sets the bit any more, and what
 *     set it also freed the message windows' bookkeeping: in a skip run a window's task drops it without its
 *     close callback (objwin.c), so a window open at the START would hold its template for ever and the next
 *     event to use it would wait on it (Vita3K: the Dive's sword pedestal hung).  The skip run's end here
 *     resets it with the game's func_001caae0.  A choice waiting for its answer is never skipped (a skip run
 *     would not answer it); a later choice inside a skipped scene takes the answer the script already holds.
 *   - A movie the event script plays (the opening and the endings, movie.c's open 0 / 1 / 2 / 4): START
 *     ends it as the stub's movie of no frames ends, after the sound's fade (kh1_movie_skip); the script's
 *     wait then goes on as after a full play.  The title's attract demo and FFX-2 trailer (3 / 5) are the
 *     game's own (any button / START skips them: gamestate.c 13 / 18), so START goes to the game there.
 *
 * A START that skips is kept from the game until it is let go (the event pause would open on it).  START in
 * the event pause, a menu, a battle or a choice screen (mode 3) is the game's as before.  Off by default.
 * Not part of the PS2 build. */
#include <stdio.h>
#include "common.h"
#include "data/types/vm_rec.h"

int kh1_skip_scenes; /* config.txt's skipscenes= (host/vita/menu.c), KH1_HOST_SKIPSCENES (host/null/main.c) */

/* Event scenes in time when pictures are late (host/ovr/scenetime.c, docs/game-time.md "Event scenes"): config.txt's
 * scenetime= (1, the default; KH1_HOST_SCENETIME) and scenelog= (KH1_HOST_SCENELOG: each event's start and end and
 * each voice clip the script plays, with their frames).  The ports' vblank hooks count the vblanks they give the
 * game and those they drop over the cap; the script's drivers read them.  The counts of the ports' lines: steps of
 * an event, script passes, vblanks over the cap made up and left out, the vblanks the script was
 * given, the most passes in a step.  Kept here because this file is in every build; the x86 host build has no
 * override table and so no scenetime (its drivers are the game's) */
int kh1_scene_time = 1, kh1_scene_log;
volatile u32 kh1_scene_vblanks, kh1_scene_lost;
u32 kh1_scene_stat[6];

int kh1_movie_skip(void); /* movie.c: 1 when a script movie was playing and now ends */
unsigned long kh1_host_frame(void);

extern s32 D_0037A378;          /* the script VM's event bits */
extern s32 D_002BBDE0;          /* the game state: 3 the field */
extern volatile s32 D_002C1308; /* pause.c's modes 4 / 5 (a menu the script opened) */
extern s32 D_002C130C;
extern s32 D_004D9330;          /* pause.c: the field menu opening / open */
extern s32 D_004D9340;          /* pause.c / fade.c: the event pause up */

#define PAD_START_BIT 0x08 /* libpad2's byte 0, active low */

extern u8 D_00389C90[];        /* the script manager (include/vm/vm_mgr.h) */
void func_001caae0(void);       /* msgwin.c: the message windows' bookkeeping reset */

static int armed, hiding, old_start;

/* an event, in the field, no menu or pause up, and no choice waiting for its answer (D_00389C90.f3070 bit 32,
 * func_001cac98 / func_001cac60): a skip run would never answer it */
static int event_skippable(void) {
    return (D_0037A378 & 2) && !(D_0037A378 & (1 | 8)) && D_002BBDE0 == 3 && !D_002C1308 && !D_002C130C &&
           !D_004D9330 && !D_004D9340 && !((*(u64 *)(D_00389C90 + 0x3070) >> 32) & 1);
}

/* the skip run is over (the script's lib 477, a room's script load, or here at the event's end): the message
 * windows it ended were taken down by their tasks without their close callbacks (objwin.c's func_0010ba98 under
 * D_002BC740), so the windows' bookkeeping (wst / tst / cnt) still holds them and the next event that opens one of
 * those templates would wait for ever.  func_001caae0, the game's own reset of it, frees them */
static void skip_over(void) {
    func_001caae0();
    armed = 0;
}

/* Issue 243 (docs/skip-run-windows.md): the message windows open when a skip run starts.  In the skip run each window's
 * task takes its window down at its next step without the close callback (objwin.c's func_0010ba98: Win.state set to
 * 0 under D_002BC740), so msgwin.c's func_001cae20 never frees the window's slot (wst) and its template (tst, cnt).
 * A script that waits for that template to close (the script library's 107, func_001cc508: tst 0 or 4) then waits
 * for ever, and the skip run never ends: Disney Castle's courtyard (dc02_a011, the second day's end), skipped while
 * its first window was up, stayed in the skip run with one effect fast-forwarded for ~80 s and then black.  Here,
 * while the skip run lasts, a window slot still held whose window the skip run has taken down (Win.state, +0x18, 0)
 * is freed as func_001cae20 would have freed it.  No window opens in a skip run (func_001cbbd0 / func_001cbfc0 /
 * func_001cb120 ... return at once under D_0037A378 bit 0), so a freed slot is not taken again before the skip run's
 * end, where skip_over resets the rest. */
#define MSGWIN_SIZE 0xb0  /* include/msgwin/msgwin.h: the 4 windows D_00629E70, 0xb0 bytes each */
#define WIN_STATE 0x18    /* objwin.c's Win.state */
extern u8 D_00629E70[];   /* msgwin.h's MsgWin D_00629E70[4] */
static u32 freed;         /* window slots freed in skip runs */

static void free_taken_down(void) {
    s32 i;
    for (i = 0; i < 4; i++) {
        u8 *wst = D_00389C90 + 0x0, *tst = D_00389C90 + 0x4;
        s32 *cnt = (s32 *)(D_00389C90 + 0x1010);
        s8 k = (s8)D_00389C90[0x1030 + i];
        if (!wst[i] || *(s32 *)(D_00629E70 + i * MSGWIN_SIZE + WIN_STATE) != 0) continue;
        wst[i] = 0;
        if (k >= 0 && k < 8) {
            tst[k] = 0;
            cnt[k] = 0;
        }
        freed++;
        printf("kh1-skip: frame %lu: window %d (template %d) taken down by the skip run: its slot freed\n",
               kh1_host_frame(), (int)i, (int)k);
    }
}

/* With scenelog=1, every 300 frames while a skip run lasts: the event bits, and each script VM that is not idle
 * (instruction 9) with its pc, instruction, argument (24: the script library's entry) and the top of its stack, so a
 * skip run that does not end names what its script waits for (issue 243). */
extern s32 D_0039A570, D_003A7980, D_003B4D90, D_003C21A0; /* the VM tables' counts */
extern VmRec D_0038D170[], D_0039A580[], D_003A7990[], D_003B4DA0[];
static void vm_dump(const char *set, VmRec *v, s32 n) {
    s32 i;
    for (i = 0; i < n && i < 64; i++, v++) {
        const u8 *c;
        if (!v->code) continue;
        c = (const u8 *)v->code + v->pc * 4;
        if (c[3] == 9) continue;
        printf("kh1-skip: frame %lu: %s VM %d: pc %d instruction %d argument %d, stack top %d, flags %08x\n",
               kh1_host_frame(), set, (int)i, (int)v->pc, (int)(s8)c[3], (int)(c[0] | (c[1] << 8) | ((s8)c[2] << 16)),
               v->sp >= 0 && v->sp < 33 ? (int)v->stk[v->sp] : -1, (unsigned)v->fl.i[0]);
    }
}

static void skip_log(void) {
    static unsigned long next;
    unsigned long f = kh1_host_frame();
    s32 room, second;
    if (!kh1_scene_log || !armed || f < next) return;
    next = f + 300;
    room = *(s32 *)(D_00389C90 + 0x3034);
    second = *(s32 *)(D_00389C90 + 0x3038);
    printf("kh1-skip: frame %lu: in the skip run: event bits %x, windows %d %d %d %d, %u slots freed so far\n", f,
           (unsigned)D_0037A378, D_00389C90[0], D_00389C90[1], D_00389C90[2], D_00389C90[3], (unsigned)freed);
    vm_dump("room", room == 0 ? D_0038D170 : D_0039A580, room == 0 ? D_0039A570 : D_003A7980);
    vm_dump("second", second == 0 ? D_003A7990 : D_003B4DA0, second == 0 ? D_003B4D90 : D_003C21A0);
}

/* Issue 332: the script library's entry 763.  The script instruction `lib k` (opcode 24, D_0037A198[24] = vm_lib.c's
 * func_001dcad0) calls D_003D9FE0[k].  The decomp's table has 763 entries (0x2fb), but on the PS2 the word right after
 * it, the data piece D_003DABCC (src/data/data_003D.s: `.word func_001dca88`), is entry 763: the PS2's
 * `lw D_003D9FE0(k)` reads it.  In the port the two are separate objects (the C array in vm_lib.c, the piece in
 * data_003D.s, linked far apart), so `lib 763` read the padding after the array (0 on the Vita and the x86 host) and
 * jumped to 0: the ending's script after end3.dat (Vita 0.8.282, a prefetch abort at 0 from func_001c1f80's dispatch,
 * r1 = 763), whether its movie was skipped or not.  Here D_0037A198[24] is pointed, once, at lib_call: the game's
 * dispatcher for 0..762, func_001dca88 for 763 (what the PS2 reads there), and for any other number a log line naming
 * the VM, its pc and its code, and that VM stopped (bit 8: the drivers pass it over) instead of a jump through a word
 * that is no library function.  Every port (this file is in every build); kh1_vm_lib_fix runs from the first pad read,
 * long before a room's script, and from the script drivers (host/ovr/scenetime.c).  Not part of the PS2 build. */
#define VM_LIB_N 0x2fb /* vm_lib.c's D_003D9FE0[0x2fb] */
s32 func_001dcad0(VmRec *vm, s32 k); /* vm_lib.c: the game's dispatcher, D_0037A198[24] */
s32 func_001dca88(VmRec *vm);        /* vm_lib.c: the PS2's entry 763 (push func_0021add8()) */
typedef s32 (*VmOpFn)(VmRec *vm, s32 arg);
extern VmOpFn D_0037A198[];
static u32 lib763; /* lib 763 calls so far */

static s32 lib_call(VmRec *vm, s32 k) {
    if ((u32)k < VM_LIB_N) return func_001dcad0(vm, k);
    if (k == VM_LIB_N) {
        if (!lib763++)
            printf("kh1-skip: frame %lu: script library entry 763 (func_001dca88, the word after the decomp's table)\n",
                   kh1_host_frame());
        return func_001dca88(vm);
    }
    printf("kh1-skip: frame %lu: script library entry %d out of range: VM %p (entity %d) at pc %d, code %p: VM stopped\n",
           kh1_host_frame(), (int)k, (void *)vm, (int)vm->x0, (int)vm->pc, (void *)vm->code);
    vm->fl.x |= 0x100;
    return 4;
}

void kh1_vm_lib_fix(void) {
    if (D_0037A198[24] == func_001dcad0) D_0037A198[24] = lib_call;
}

void kh1_sceneskip_pad(u8 *data) {
    int start;
    kh1_vm_lib_fix();
    if (armed && (D_0037A378 & 1)) free_taken_down();
    skip_log();
    if (armed && !(D_0037A378 & 1)) { /* the script (or a room load) ended the skip run */
        printf("kh1-skip: frame %lu: the event's skip run is over\n", kh1_host_frame());
        skip_over();
    } else if (armed && !(D_0037A378 & 2)) { /* the event is over with the skip run still on */
        D_0037A378 &= ~1;
        printf("kh1-skip: frame %lu: the event ended in its skip run: skip run off\n", kh1_host_frame());
        skip_over();
    }
    if (kh1_skip_scenes || kh1_scene_log) { /* the log's trace of the events START could skip */
        static int was;
        int ev = (D_0037A378 & 2) != 0;
        if (ev != was) printf("kh1-skip: frame %lu: event %s\n", kh1_host_frame(), ev ? "starts" : "ends");
        was = ev;
    }
    if (!kh1_skip_scenes) {
        hiding = 0;
        return;
    }
    start = !(data[0] & PAD_START_BIT);
    if (start && !old_start && !hiding) {
        if (kh1_movie_skip()) {
            hiding = 1;
        } else if (event_skippable()) {
            D_0037A378 |= 1;
            armed = hiding = 1;
            printf("kh1-skip: frame %lu: event skipped (the script runs to its end in the game's skip run)\n", kh1_host_frame());
        }
    }
    old_start = start;
    if (hiding) {
        if (start) data[0] |= PAD_START_BIT;
        else hiding = 0;
    }
}
