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

void kh1_sceneskip_pad(u8 *data) {
    int start;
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
