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
 *     field never runs at the skip's speed.  A scene's choice (a message window that asks) is not asked in a
 *     skip run: the script takes the answer it already holds, so START is best kept for scenes without one.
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

int kh1_movie_skip(void); /* movie.c: 1 when a script movie was playing and now ends */
unsigned long kh1_host_frame(void);

extern s32 D_0037A378;          /* the script VM's event bits */
extern s32 D_002BBDE0;          /* the game state: 3 the field */
extern volatile s32 D_002C1308; /* pause.c's modes 4 / 5 (a menu the script opened) */
extern s32 D_002C130C;
extern s32 D_004D9330;          /* pause.c: the field menu opening / open */
extern s32 D_004D9340;          /* pause.c / fade.c: the event pause up */

#define PAD_START_BIT 0x08 /* libpad2's byte 0, active low */

static int armed, hiding, old_start;

static int event_skippable(void) {
    return (D_0037A378 & 2) && !(D_0037A378 & (1 | 8)) && D_002BBDE0 == 3 && !D_002C1308 && !D_002C130C &&
           !D_004D9330 && !D_004D9340;
}

void kh1_sceneskip_pad(u8 *data) {
    int start;
    if (armed && !(D_0037A378 & 2)) { /* the event is over */
        if (D_0037A378 & 1) {
            D_0037A378 &= ~1;
            printf("kh1-skip: frame %lu: the event ended in its skip run: skip run off\n", kh1_host_frame());
        } else
            printf("kh1-skip: frame %lu: the event's skip run is over\n", kh1_host_frame());
        armed = 0;
    }
    if (kh1_skip_scenes) { /* the log's trace of the events START could skip */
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
