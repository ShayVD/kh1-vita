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
 *     resets it with the game's func_001caae0.  A question is the player's: one waiting for its answer, or on its
 *     way up, is never skipped, and a skip run that comes to one ends there, so the player sees it and answers it
 *     (issue 536: "The questions" below).
 *   - A movie the event script plays (the opening and the endings, movie.c's open 0 / 1 / 2 / 4): START
 *     ends it as the stub's movie of no frames ends, after the sound's fade (kh1_movie_skip); the script's
 *     wait then goes on as after a full play.  The title's attract demo and FFX-2 trailer (3 / 5) are the
 *     game's own (any button / START skips them: gamestate.c 13 / 18), so START goes to the game there.
 *
 * A START that skips is kept from the game until it is let go (the event pause would open on it).  START in
 * the event pause, a menu, a battle or a choice screen (mode 3) is the game's as before.  Off by default for a pad
 * script (skipscenes=1 turns it on).  2026-12-03: the player's own START no longer skips at once: it opens the
 * port's cutscene pause menu (scenepause=1, the default; kh1_sceneskip_pad_live below), whose "skip" runs the
 * same skip.
 * A skip run that reaches what only the player can answer (a question, the raft's name entry, its race) is lifted by
 * the guard below (skipguard=, on by default; docs/skip-run-stalls.md, docs/skip-run-windows.md for the questions).
 * A skip run that a room load ends goes on into the next room's part of the scene (skipchain=, on by default; issue 463,
 * docs/skip-run-windows.md).
 * Not part of the PS2 build. */
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "data/types/vm_rec.h"
#include "vm/script_vm.h" /* VmMsg */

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

/* The skip run's guard (config.txt skipguard=, 1 the default; KH1_HOST_SKIPGUARD; docs/skip-run-stalls.md): a skip
 * run that reaches what only the player can answer is lifted so the player can answer it.  Vita 0.8.295 (Destiny
 * Islands' second day, the Cove): the raft's event was skipped after its name entry, and the skip run reached the
 * race, whose scripts wait for the race's result (script variable 2348) that only a race run by the player gives;
 * skipped earlier, the skip run waits in the name entry's own wait (script library 497) behind a black screen.
 * Four parts, each off with skipguard=0:
 *   - a question's choice (script library 88) is the player's: "The questions" below;
 *   - the name entry (script library 392, nameentry.c's func_0024d418) is the player's: it lifts a skip run that
 *     reaches it at once, and while it is open START is its own (the cursor to "end") and skips nothing;
 *   - a skip run in which no script VM moves (the same code, pc and stack in both VM tables) and no disc read ends
 *     for skipstall= frames (120) is lifted, with the waiting VMs in the log; frames in which a voice clip plays
 *     are not counted (skipvoice=, below);
 *   - lifting clears the skip run's bit as the script's own end of a skip does (D_0037A378 bit 0), so the event goes
 *     on as played from where its scripts wait, and START can skip its rest again. */
int kh1_skip_guard = 1;
/* config.txt skipstall= (KH1_HOST_SKIPSTALL): the frames a skip run may stand still before it is lifted.  300 until
 * 2026-12-12; a player's report (v0.3, "Now Loading" frozen with the sound on after a skip, Olympus after Hades' scene)
 * and the owner's 0.3.7 Dive skip (1,076 frames of black, 300 of them standing still) showed that at the field's 15-30
 * pictures a second 300 frames is 10-20 s of the skip run's black "Now Loading", read as a hang.  A skip run's scripted
 * waits end in the frame they start (128 vblanks a frame) and a disc read moves the signature, so 120 still frames are
 * a wait for the player; one lifted too early only plays the rest of its event. */
int kh1_skip_stall = 120;
#define SKIP_STALL_FRAMES (kh1_skip_stall > 0 ? kh1_skip_stall : 1)
/* config.txt skipvoice= (KH1_HOST_SKIPVOICE; issue 457, docs/skip-run-stalls.md): a skip run whose scripts stand
 * still while a voice clip plays waits for the sound, not for the player, and is not counted as still for up to this
 * many frames (1200 the default; 0: counted, as before).  The skip run leaves a voice clip that was playing at the
 * START to its end, and a script that changes the music waits for every voice to end first (sndctl.c's
 * func_0011e340, polled by event/sound.c's load callbacks; script library 250 waits for the change): Traverse Town's
 * first event, skipped at Vita3K frame 5,700, stood still from 5,848 on library 250 (the music change) and ended by
 * itself at 6,066 with skipstall=300, but skipstall=120 lifted it at 5,968 (the clip as the holder is read from the
 * code; the sound: lines below name it on the next run).  The clip is a stream of kind 1 in the sound driver's status block,
 * the one snd_rpc.c's func_001ecd08 counts. */
int kh1_skip_voice = 1200;
extern u8 D_0063D640[] __attribute__((weak)); /* src/data/data_0063.s: the sound driver's status block */
#define SND_STREAMS 0x1800  /* its 4 streams (snd_rpc.c's SndStream): kind +0 (1 a voice), used +4 */
#define SND_STREAM_SIZE 0x48
#define SND_SE_SIZE 0xb4    /* its 24 sound-effect slots at +0 (SndSe: used +0) */
#define SND_PENDING 0x1f00  /* the bank transfers not yet done */
/* config.txt skipsnd= (KH1_HOST_SKIPSND; issue 521, docs/skip-run-stalls.md): a skip run that reaches the end of its
 * event's sounds (script library 409, event/sound.c's func_001e9048: wait until they have ended, then release the
 * event's sound bank) stops them instead of waiting for them: the sound effects of the event's bank, and a voice clip.
 * A skip run starts none of either, but one the event had started before the START plays on in the sound driver's own
 * time: Disney Castle room 4's first effect is 12.5 s long and room 5's 17.9 s, no script line stops either, and the
 * skip run stood still under its black screen until skipguard lifted it (Vita 0.8.300 and 0.8.303).  409 is over only
 * when all of them are, so nothing after it can be using one.  Bank -8 only, the bank 409 releases next: the room's
 * and the world's sounds (-1, -6, 2), the objects' sounds and the music are left as they are, and the game's own test
 * still decides when 409 is over.  An event that is played waits as before.  1 the default; 0: the skip run waits for
 * them, as before.
 * The scene's voice (issue 524): the line being spoken at the START is stopped with it, not at each wait.  It held every
 * other wait of the skip run until it had ended (the music changes 250, 406, 410, 651 and 726, the waits for a clip 443
 * and for the streams 461 and 580, the event's end 512): Traverse Town's first event, skipped at 5,700 with the sound
 * on, was over at 6,072 instead of 5,802.  A skip run plays no script clip (func_001e0338) and lib 443 passes for one that does not play, so nothing is
 * cut that the script would start or wait for next.  See skip_voices below. */
int kh1_skip_snd = 1;
#define SND_EVENT_BANK (-8) /* eventse/ *.dat: event/sound.c's func_001e8e38 / func_0011d080 */
#define SND_SE_N 24
#define SE_USED(p) ((s8)(p)[0])
#define SE_SUB(p) (*(const s32 *)((p) + 4))
#define SE_BANK(p) (*(const s32 *)((p) + 0xc))
#define SE_ID(p) (*(const s32 *)((p) + 0x10))
void func_0011c850(s32 bank, s32 id, s32 sub) __attribute__((weak)); /* sndctl.c: stop (-1: any id, any sub) */
s32 func_001ed6b0(s32 addr) __attribute__((weak)); /* snd_rpc.c: stop the voice clip at addr (library 125's stop) */
extern u8 D_00551670[] __attribute__((weak)); /* objse.nostrict.c: the 4 object sounds, 0x14 bytes: state +0, kind +1
                                                 (1: a voice of the object's own set, a stream of kind 1), its address +0xc */
extern s32 D_004E3A18 __attribute__((weak)), D_004E3A1C __attribute__((weak)); /* sndctl.c: a voice / an event sound
                                                                                  just asked for (2 frames) */
/* config.txt skipmusic= (KH1_HOST_SKIPMUSIC; issue 562, docs/skip-run-stalls.md "The music of a skipped scene"): the
 * music a scene changes section by section.  A script asks for the next section with library 504 (the driver hands over at
 * the end of a bar) and waits until it plays with 505, loads the one after it, asks for that one, and so on.  The driver's
 * bars run no faster in a skip run: the first Darkside's scene (world 0 room 4, script 5) was over in 80 frames, its
 * program ended, and the VM that still had two sections to ask for went with it (script_vm.c's func_001c1f80), so the
 * fight went silent when the section then playing had ended.  With skipmusic=1 (the default), in a skip run:
 *   - a 505 that waits for a section asked for with 504 makes the driver's hand-over there and then (skip_music): the other
 *     track stopped and this one started at the volume the driver would have given it.  A 505 after no 504 is left alone;
 *   - the event's end (library 512) waits while another VM of the script goes on to a 505 (music_ahead), so the scene leaves
 *     the music that a full play leaves.
 * Only while the skip guard is on, which lifts a skip run that stands still: a VM that waits for ever before its 505 holds
 * the end for skipstall= frames, not for good.  A played event and a lifted skip run wait and end as before. */
int kh1_skip_music = 1;
void func_0011c7a8(s32 track, s32 v0, s32 v1, s32 time, s32 resume, s32 delay) __attribute__((weak)); /* sndctl.c: start */
void func_0011c7d8(s32 track) __attribute__((weak)); /* stop */
s32 kh1_snd_next_owed(s32 track) __attribute__((weak)); /* snd.c: the volume of a section asked for and not started, or -1 */
/* config.txt skipai= (KH1_HOST_SKIPAI; issue 565, docs/skip-run-stalls.md "The first blow after a skipped scene"): the
 * enemies' own scripts in a skip run.  A scene holds an enemy while it moves it (message 14 to the object) and hands it
 * back to its own script (message 13) a few frames before the scene ends.  The waits of that script count vblanks, 128
 * a frame in a skip run and in the frame after it: the first Darkside, handed back 2 frames before its scene's end, had
 * the 384 vblanks before its first blow behind it when the player got the controls, and hit at once; after the played
 * scene the blow comes some 380 frames later.  With skipai=1 (the default) an enemy handed back in a skip run stays held
 * until the frames have their normal length again, and is handed back then.
 * Only the hand-back waits.  What the scene does with the enemy goes on as before: its moves come from the scene's script,
 * by messages, while the enemy is held.  No scene of the disc waits for what an enemy's own script does; one that did
 * would stand still until the skip guard lifts its skip run, so nothing is kept with skipguard=0. */
int kh1_skip_ai = 1;
extern VmMsg D_006257E0[256] __attribute__((weak)); /* script_vm.c: the messages of the scripts to the objects, */
extern s32 D_006277E4 __attribute__((weak));        /* ... and where the next one goes */
extern s32 func_001c4640(VmMsg *m) __attribute__((weak));     /* put one there (-1: no room) */
extern void *func_00123488(s32 id) __attribute__((weak));     /* actor.c: the object of an id */
extern s32 func_00139cb8(void *o, void *m) __attribute__((weak)); /* objreact.nostrict.c */
static int naming; /* script library 392 opened the name entry and it has not closed */
static u32 lifted; /* skip runs lifted */
static int lift_now; /* the guard lifted the skip run (its end is not a room load's) */

/* config.txt skipchain= (KH1_HOST_SKIPCHAIN; issue 463, docs/skip-run-windows.md "A skip that a room load ends"): a story
 * scene that goes on in other rooms is one event to the player, but several to the game.  The skipped event's own script
 * changes the room; the new room's script load (script_vm.c's func_001c2ec8 with 0) clears the skip run's bit 0 and the
 * event bit 1 (func_001c29d8), and its first instructions, run in that same call, start the next room's part of the
 * scene (func_001cd748 sets bit 1 again).  Vita 0.8.306 (Traverse Town, world 3 room 0's tw01_t021, skipped at frame
 * 12,338): the skip run ended at the load of world 15 room 0 (12,475) and the scene's three more parts played in full,
 * pc01_o041 there and tw05_t011 / tw06_t011 in world 3 rooms 4 and 5 (voice sets tw_008 and tw_009), the player's
 * position still and the HUD hidden, until a second START skipped the last part at 18,124.  The event bit was never
 * stale: each room's script had raised it.  With skipchain=1 (the default) a skip run that a room load ended goes on
 * when the new room's script has started an event the skip could take (event_skippable: in the field, no menu, no
 * choice, not the name entry), so one START skips the whole scene to where the player plays; 0: as before, the skip
 * ends at the load. */
int kh1_skip_chain = 1;
extern u32 kh1_room_changes __attribute__((weak));   /* host/null/room.c: the room changes the game asked for */
extern s32 kh1_room_last[5] __attribute__((weak));  /* kind, world, room, area, entrance */
static u32 arm_rooms; /* kh1_room_changes when the skip run started */
static u32 chained;   /* skip runs carried over a room load */
static u32 room_changes(void) { return &kh1_room_changes ? kh1_room_changes : 0; }
s32 func_0024d490(void); /* nameentry.c: D_0046A53C, 1 once the name entry has closed */

static int naming_open(void) {
    if (naming && func_0024d490()) naming = 0;
    return naming;
}

static int question_coming(void);

/* an event, in the field, no menu or pause up, and no choice waiting for its answer (D_00389C90.f3070 bit 32,
 * func_001cac98 / func_001cac60) or about to: a skip run would never answer it */
static int event_skippable(void) {
    if (kh1_skip_guard && (naming_open() || question_coming())) return 0;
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

/* scenelog=1 (issue 466): the message windows' whole state, at a skip run's start, its end, each skipchain and, for
 * 3,000 frames after a skip run, every 30 frames while a window is held: the bookkeeping (wst, the template each shows,
 * tst / cnt of the 8 templates), each window's own state (Win.state +0x18, its close callback +0x14) and its text
 * object (+0x80: the state +0x92, the glyph buffer +0xa0), and the flags that keep text from being drawn (fldtext.c's
 * func_0010e4f0: D_002C5958 bit 13, D_002C1304), the skip state the window tasks read (D_002BC740) and the window
 * tasks started so far (D_00495254) */
extern s32 D_002C5958 __attribute__((weak)), D_002C1304 __attribute__((weak)), D_002BC740 __attribute__((weak));
extern s32 D_00495254 __attribute__((weak)), D_002BBE18 __attribute__((weak));
#define WEAK_S32(x) (&(x) ? (int)(x) : -1)
static unsigned long win_until;
static void win_dump(const char *why) {
    char line[1200];
    int i, len = 0;
    const s32 *cnt = (const s32 *)(D_00389C90 + 0x1010);
    if (!kh1_scene_log) return;
    for (i = 0; i < 4; i++) {
        const u8 *w = D_00629E70 + i * MSGWIN_SIZE;
        len += snprintf(line + len, sizeof line - len, " [%d: wst %d tpl %d state %d cb %x text %d/%d buf %x]", i,
                        D_00389C90[i], (int)(s8)D_00389C90[0x1030 + i], (int)*(const s32 *)(w + WIN_STATE),
                        (unsigned)*(const u32 *)(w + 0x14), w[0x91], w[0x92], (unsigned)*(const u32 *)(w + 0xa0));
        if (D_00389C90[i]) /* the draw's fields (objwin.nostrict.c func_0010b6c0's Win_0b6c0) */
            len += snprintf(line + len, sizeof line - len,
                            " {f6 %d anim %d kind %d f1c %.2f pos %.0f,%.0f size %.1fx%.1f s %.2f,%.2f}",
                            *(const u16 *)(w + 6), *(const u16 *)(w + 8), *(const u16 *)(w + 0xa),
                            *(const f32 *)(w + 0x1c), *(const f32 *)(w + 0x30), *(const f32 *)(w + 0x34),
                            *(const f32 *)(w + 0x40), *(const f32 *)(w + 0x44), *(const f32 *)(w + 0x50),
                            *(const f32 *)(w + 0x54));
    }
    printf("kh1-skip: frame %lu: windows (%s): bits %x skiprun %d flags5958 %x gameover %d tasks %d be18 %d;%s\n",
           kh1_host_frame(), why, (unsigned)D_0037A378, WEAK_S32(D_002BC740), (unsigned)WEAK_S32(D_002C5958),
           WEAK_S32(D_002C1304), WEAK_S32(D_00495254), WEAK_S32(D_002BBE18), line);
    for (len = 0, i = 0; i < 8; i++)
        len += snprintf(line + len, sizeof line - len, " %d/%d", D_00389C90[4 + i], (int)cnt[i]);
    printf("kh1-skip: frame %lu: templates (tst/cnt):%s\n", kh1_host_frame(), line);
}
static void win_watch(void) {
    unsigned long f = kh1_host_frame();
    if (!kh1_scene_log || armed || f % 30) return;
    if (D_00389C90[0] | D_00389C90[1] | D_00389C90[2] | D_00389C90[3])
        win_dump(f > win_until ? "a window" : "after a skip");
}

/* With scenelog=1, every 300 frames while a skip run lasts: the event bits, and each script VM that is not idle
 * (instruction 9) with its pc, instruction, argument (24: the script library's entry) and the top of its stack, so a
 * skip run that does not end names what its script waits for (issue 243). */
extern s32 D_0039A570, D_003A7980, D_003B4D90, D_003C21A0; /* the VM tables' counts */
extern VmRec D_0038D170[], D_0039A580[], D_003A7990[], D_003B4DA0[];
#define VM_ARG(c) ((int)((c)[0] | ((c)[1] << 8) | ((s8)(c)[2] << 16))) /* an instruction's 24-bit argument */
static void vm_code(const char *set, s32 k, VmRec *v);
static void vm_dump(const char *set, VmRec *v, s32 n) {
    s32 i;
    for (i = 0; i < n && i < 64; i++, v++) {
        const u8 *c;
        if (!v->code) continue;
        c = (const u8 *)v->code + v->pc * 4;
        if (c[3] == 9) continue;
        printf("kh1-skip: frame %lu: %s VM %d: pc %d instruction %d argument %d, stack top %d, flags %08x\n",
               kh1_host_frame(), set, (int)i, (int)v->pc, (int)(s8)c[3], VM_ARG(c),
               v->sp >= 0 && v->sp < 33 ? (int)v->stk[v->sp] : -1, (unsigned)v->fl.i[0]);
        if (kh1_scene_log >= 2) vm_code(set, i, v);
    }
}

/* the room's and the second script's VM tables (the manager's 0x3034 / 0x3038 pick one of two) */
static VmRec *room_vms(s32 *n) {
    s32 room = *(s32 *)(D_00389C90 + 0x3034);
    *n = room == 0 ? D_0039A570 : D_003A7980;
    return room == 0 ? D_0038D170 : D_0039A580;
}
static VmRec *second_vms(s32 *n) {
    s32 second = *(s32 *)(D_00389C90 + 0x3038);
    *n = second == 0 ? D_003B4D90 : D_003C21A0;
    return second == 0 ? D_003A7990 : D_003B4DA0;
}

/* scenelog=2: a waiting VM's code from its label to just past its pc ("pc: instruction argument"), and when it waits
 * on a variable (16 push32), the VMs of both tables whose code writes it (17 pop32), so the log names what the
 * skip run did not do.  The code's length is not known: the scan for writers stops 64 words past the last label. */
static void vm_code(const char *set, s32 k, VmRec *v) {
    const u8 *c = (const u8 *)v->code;
    s32 from = 0, j, n, t;
    char line[512];
    int len = 0;
    for (j = 0; j < 64 && j < v->n; j++)
        if (v->lbl[j] <= v->pc && v->lbl[j] > from) from = v->lbl[j];
    if (v->pc - from > 24) from = v->pc - 24;
    for (j = from; j <= v->pc + 3 && len < (int)sizeof line - 32; j++)
        len += snprintf(line + len, sizeof line - len, " %d:%d/%d", (int)j, (int)(s8)c[j * 4 + 3], VM_ARG(c + j * 4));
    printf("kh1-skip: frame %lu: %s VM %d code from %d:%s\n", kh1_host_frame(), set, (int)k, (int)from, line);
    if ((s8)c[v->pc * 4 + 3] != 16) return;
    t = VM_ARG(c + v->pc * 4);
    for (j = 0; j < 2; j++) {
        VmRec *w = j ? second_vms(&n) : room_vms(&n);
        s32 i, p, end;
        for (i = 0; i < n && i < 64; i++, w++) {
            const u8 *d = (const u8 *)w->code;
            if (!d) continue;
            for (end = 0, p = 0; p < 64 && p < w->n; p++)
                if (w->lbl[p] > end) end = w->lbl[p];
            for (p = 0; p < end + 64; p++)
                if ((s8)d[p * 4 + 3] == 17 && VM_ARG(d + p * 4) == t)
                    printf("kh1-skip: frame %lu: variable %d written by %s VM %d at pc %d (it is at pc %d, instruction %d)\n",
                           kh1_host_frame(), (int)t, j ? "second" : "room", (int)i, (int)p, (int)w->pc,
                           (int)(s8)d[w->pc * 4 + 3]);
        }
    }
}

/* skipvoice: a voice clip plays (a stream of kind 1 in use, as func_001ecd08 counts them) */
static int voice_playing(void) {
    int i;
    if (!D_0063D640) return 0;
    for (i = 0; i < 4; i++) {
        const u8 *p = D_0063D640 + SND_STREAMS + i * SND_STREAM_SIZE;
        if ((s8)p[4] && (p[0] & 0x7f) == 1) return 1;
    }
    return 0;
}

/* skipsnd, the voice (issue 524): called at the START (`start`) and once a frame while the skip run lasts.
 *   - A clip of the script's own (a stream of kind 1 that no object's sound slot names): stopped whenever it plays, since
 *     a skip run starts none.  So one the script had asked for just before the START, which the driver reports a few
 *     frames later, is stopped too, and a stop that did not take is sent again after 8 frames.
 *   - An object's voice (objse.c's func_001577a0 plays the voice of an object with its own set as a stream of kind 1): one
 *     whose slot was in use at the START belongs to the skipped scene and is stopped; the slot frees itself when the
 *     stream has ended (func_00157c60).  One that starts in the skip run is left: the skip can end in the field, where
 *     it is heard.
 *   - An object's sound (kind 0) is left; it ends by itself.
 * The stop goes in the sound queue behind any play already in it, so a voice that starts later, at the same address
 * too, is not reached.  Nothing is sent once the skip run is over or lifted.  The line's message window is not tied to
 * its voice: the skip run takes it down (free_taken_down). */
static void skip_voices(int start) {
    static unsigned long sent;
    static s32 scene[4]; /* the objects' voices of the START, by sound slot, until the slot is free or speaks another */
    unsigned long f = kh1_host_frame();
    static int said;
    char line[128];
    int i, k, n = 0, len = 0;
    if (!kh1_skip_snd || !D_0063D640 || !func_001ed6b0) return;
    if (start) sent = said = 0;
    for (k = 0; D_00551670 && k < 4; k++) {
        const u8 *o = D_00551670 + k * 0x14;
        s32 a = (s8)o[0] >= 2 && o[1] == 1 ? *(const s32 *)(o + 0xc) : 0; /* (state 1: a delay, no voice named yet) */
        if (start) scene[k] = a;
        else if (scene[k] != a) scene[k] = 0;
    }
    if (sent && f >= sent && f - sent < 8) return;
    for (i = 0; i < 4; i++) {
        const u8 *p = D_0063D640 + SND_STREAMS + i * SND_STREAM_SIZE;
        s32 addr = *(const s32 *)(p + 0x10);
        int obj = 0, leave = 0;
        if (!(s8)p[4] || (p[0] & 0x7f) != 1) continue;
        for (k = 0; D_00551670 && k < 4; k++) {
            const u8 *o = D_00551670 + k * 0x14;
            if ((s8)o[0] < 2 || o[1] != 1 || *(const s32 *)(o + 0xc) != addr) continue;
            obj = 1;
            leave |= scene[k] != addr;
        }
        if (leave) continue;
        func_001ed6b0(addr);
        n++;
        len += snprintf(line + len, sizeof line - len, " %x%s", (unsigned)addr, obj ? " (an object's)" : "");
    }
    if (!n) return;
    sent = f;
    if (said++ >= 4) return; /* (a stop the driver never takes: not a line every 8 frames) */
    printf("kh1-skip: frame %lu: skipsnd: the skipped scene's voice stopped: %d clips:%s\n", f, n, line);
}

/* the sound-effect slots in use as " bank/id:sub", those of `bank` only when it is not 0; their number */
static int se_list(char *line, int size, s32 bank) {
    int i, len = 0, n = 0;
    line[0] = 0;
    for (i = 0; i < SND_SE_N; i++) {
        const u8 *p = D_0063D640 + i * SND_SE_SIZE;
        if (!SE_USED(p) || (bank && SE_BANK(p) != bank)) continue;
        n++;
        if (len < size - 40)
            len += snprintf(line + len, size - len, " %d/%d:%d", (int)SE_BANK(p), (int)SE_ID(p), (int)SE_SUB(p));
    }
    return n;
}

/* the sound driver's state in the skip-run dumps: the streams in use (kind 1 a voice clip, 0 an object's sound), the
 * sound-effect slots in use (bank/id:sub; bank -8 is the event's), the bank transfers not yet done and the script
 * manager's sound-load bits (D_00389C90's 0x3070 bits 51-57: event/sound.c's music and wave loads; script library 250
 * waits on bit 51); then the rest of what library 409 waits for: the object sounds' states and the two requests */
static void snd_dump(void) {
    char line[160], ses[640];
    int i, len = 0, se;
    if (!D_0063D640) return;
    for (i = 0; i < 4; i++) {
        const u8 *p = D_0063D640 + SND_STREAMS + i * SND_STREAM_SIZE;
        if ((s8)p[4])
            len += snprintf(line + len, sizeof line - len, " %d:kind %d addr %x", i, p[0] & 0x7f,
                            (unsigned)*(const s32 *)(p + 0x10));
    }
    se = se_list(ses, sizeof ses, 0);
    printf("kh1-skip: frame %lu: sound: streams in use%s, sound effects %d%s%s, transfers pending %d, load bits %x",
           kh1_host_frame(), len ? line : " none", se, se ? ":" : "", ses,
           (int)*(const s32 *)(D_0063D640 + SND_PENDING),
           (unsigned)((*(u64 *)(D_00389C90 + 0x3070) >> 51) & 0x7f));
    if (D_00551670)
        printf(", object sounds %d %d %d %d", (s8)D_00551670[0], (s8)D_00551670[0x14], (s8)D_00551670[0x28],
               (s8)D_00551670[0x3c]);
    printf(", requests %d %d\n", WEAK_S32(D_004E3A18), WEAK_S32(D_004E3A1C));
}

static void skip_log(void) {
    static unsigned long next;
    unsigned long f = kh1_host_frame();
    VmRec *v;
    s32 n;
    if (!kh1_scene_log || !armed || f < next) return;
    next = f + 300;
    printf("kh1-skip: frame %lu: in the skip run: event bits %x, windows %d %d %d %d, %u slots freed so far\n", f,
           (unsigned)D_0037A378, D_00389C90[0], D_00389C90[1], D_00389C90[2], D_00389C90[3], (unsigned)freed);
    v = room_vms(&n);
    vm_dump("room", v, n);
    v = second_vms(&n);
    vm_dump("second", v, n);
    snd_dump();
}

/* skipguard's stall test: a hash of both VM tables' code, pc and stack depth, the event bits and the disc reads
 * (a skip run that waits for a file is not stalled) */
extern unsigned int kh1_host_cd_reads; /* host/null/main.c, host/vita/main.c */
static u32 skip_sig(void) {
    u32 h = 2166136261u;
    s32 j, i, n;
    for (j = 0; j < 2; j++) {
        VmRec *v = j ? second_vms(&n) : room_vms(&n);
        h = (h ^ (u32)n) * 16777619u;
        for (i = 0; i < n && i < 64; i++, v++) {
            h = (h ^ (u32)(unsigned long)v->code) * 16777619u;
            h = (h ^ (u32)v->pc) * 16777619u;
            h = (h ^ (u32)v->sp) * 16777619u;
        }
    }
    h = (h ^ (u32)D_0037A378) * 16777619u;
    return (h ^ kh1_host_cd_reads) * 16777619u;
}

/* lift the skip run (skipguard): the bit the script's own end of a skip clears (lib 477, func_001d87d8); the pad's
 * read then ends it as before ("the event's skip run is over": the windows' bookkeeping reset) */
static void skip_lift(const char *why) {
    VmRec *v;
    s32 n;
    lifted++;
    printf("kh1-skip: frame %lu: skipguard: %s: skip run lifted (%u so far), the event goes on as played\n",
           kh1_host_frame(), why, (unsigned)lifted);
    v = room_vms(&n);
    vm_dump("room", v, n);
    v = second_vms(&n);
    vm_dump("second", v, n);
    snd_dump();
    D_0037A378 &= ~1;
    lift_now = 1;
}

/* same: the still frames counted toward the lift; still: all still frames since the scripts last moved; voiced: those
 * of them a voice clip kept from being counted (skipvoice=), told once a stretch when they reach the window */
static void skip_stall(void) {
    static u32 sig, same, still, voiced, said;
    char why[48];
    u32 s;
    if (!kh1_skip_guard || !armed || !(D_0037A378 & 1)) {
        same = still = voiced = said = 0;
        return;
    }
    s = skip_sig();
    if (s != sig) {
        sig = s;
        same = still = voiced = said = 0;
        return;
    }
    still++;
    if (kh1_skip_voice > 0 && voiced < (u32)kh1_skip_voice && voice_playing()) {
        voiced++;
        same = 0; /* the window starts again when the clip has ended */
        if (!said && still >= (u32)SKIP_STALL_FRAMES) {
            said = 1;
            printf("kh1-skip: frame %lu: skipguard: no script moved for %u frames while a voice clip plays: not lifted "
                   "(skipvoice=%d)\n", kh1_host_frame(), (unsigned)still, kh1_skip_voice);
            snd_dump();
        }
        return;
    }
    if (++same >= SKIP_STALL_FRAMES) {
        same = 0;
        snprintf(why, sizeof why, "no script moved for %d frames", SKIP_STALL_FRAMES);
        skip_lift(why);
    }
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
 * that is no library function.  Every port (this file is in every build), set at the program's start (a constructor:
 * the x86 host's run with no pad script never reads the pad).  Not part of the PS2 build. */
#define VM_LIB_N 0x2fb /* vm_lib.c's D_003D9FE0[0x2fb] */
s32 func_001dcad0(VmRec *vm, s32 k); /* vm_lib.c: the game's dispatcher, D_0037A198[24] */
s32 func_001dca88(VmRec *vm);        /* vm_lib.c: the PS2's entry 763 (push func_0021add8()) */
typedef s32 (*VmOpFn)(VmRec *vm, s32 arg);
extern VmOpFn D_0037A198[];
static u32 lib763; /* lib 763 calls so far */

/* skipsnd (issue 521): library 409 called in a skip run while sounds of the event's bank or a voice clip play: stop
 * them.  The driver frees their slots on its next tick and the game's test, asked again at the VM's next step, passes.
 * Sent again every 8 frames while one is still in use (a sound asked for just before the START reaches the driver a
 * frame late). */
static void skip_event_sounds(void) {
    static unsigned long sent;
    unsigned long f = kh1_host_frame();
    char ses[640];
    int i, n, clips = 0;
    if (!kh1_skip_snd || !(D_0037A378 & 1) || !D_0063D640 || !func_0011c850 || !func_001ed6b0) return;
    if (sent && f >= sent && f - sent < 8) return;
    n = se_list(ses, sizeof ses, SND_EVENT_BANK);
    if (n) func_0011c850(SND_EVENT_BANK, -1, -1);
    for (i = 0; i < 4; i++) { /* each clip by its address: an object's sound (kind 0) is not touched */
        const u8 *p = D_0063D640 + SND_STREAMS + i * SND_STREAM_SIZE;
        if (!(s8)p[4] || (p[0] & 0x7f) != 1) continue;
        func_001ed6b0(*(const s32 *)(p + 0x10));
        clips++;
    }
    if (!n && !clips) return;
    sent = f;
    printf("kh1-skip: frame %lu: skipsnd: script library 409 waits for the event's sounds: stopped %d effects%s%s, "
           "%d voice clips\n", f, n, n ? ":" : "", ses, clips);
}

/* The questions (issue 536, docs/skip-run-windows.md "A skip that passed a question"): a script asks with library 88
 * (msgwin.c's func_001cac98), which looks for the open window of a template, puts the choices in it and sets
 * D_00389C90.f3070 bit 32; library 89 waits for that bit and func_001cac60 writes the answer (1, 2, ...) to the script's
 * variable.  In a skip run no window opens (libraries 0 and 177 return at once), so 88 found none and returned: the
 * variable kept what it held.
 * The Dive's pedestals (dh01.ard, scripts 4 and 5) set it to 0 first and act on 1 and 2 only, so after a skip the
 * weapon was neither taken nor put back, or the event had no end at all.
 *
 * With skipguard=1 a skip run ends where the script puts up a question:
 *   - an open (0, or 177: a window that stays) or a message (1) in a skip run is looked at first: if the VM's code goes
 *     on from there to a choice with that window still up (choice_ahead), the skip run is lifted and the VM waits at
 *     that instruction (4: asked again at its next step) until the skip run is wholly over: its windows taken down,
 *     their bookkeeping reset (skip_over) and D_002BC740, the frame's copy of the skip bit the window tasks read, 0.
 *     Then the question comes up as in a full play, its text with it, and the player answers;
 *   - a message whose window an earlier part of the script opened (Traverse Town's tw06, the Dive's three islanders)
 *     has no window after a skip: it is opened here, as library 177 opens it;
 *   - START while a question comes up (its window open, the choice not there yet) skips nothing (question_coming), as
 *     START at the question itself: its window would be taken down.
 * Of the disc's 141 choices 140 come after such an open in the same label, one (tw06) after its message only; none is
 * in a label the script's load runs (where a wait would never end).  The code between the two is at most a few hundred
 * instructions, in labels of at most 1,971. */
#define VM_LIB_OPEN 0       /* func_001cbbd0: open template k's window; it closes after its last message */
#define VM_LIB_MSG 1        /* func_001cb960: a message for template k */
#define VM_LIB_CLOSE 2      /* func_001cae78: close it */
#define VM_LIB_WINDOWS 33   /* func_001cc470: wait until no window is up */
#define VM_LIB_CHOICE 88    /* func_001cac98 */
#define VM_LIB_WINDOW 107   /* func_001cc508: wait until template k's window is closed, or idle (177) */
#define VM_LIB_OPENSTAY 177 /* func_001cbfc0: open it; it stays until it is closed */
#define ASK_SPAN 2048
static VmRec *ask_vm; /* the VM held at its question while the skip run ends, and where */
static s32 ask_pc;
static u32 asked;

/* the script's code from `pc` on reaches a choice with template tpl's window still up (stay: one library 177 opened).
 * One pass forward over the label: jumps back are not followed */
static int choice_ahead(const VmRec *vm, s32 pc, s32 tpl, int stay) {
    u8 on[ASK_SPAN / 8];
    const u8 *c = (const u8 *)vm->code + pc * 4;
    s32 p, last = 0;
#define ASK_ON(k) (last = (k) > last ? (k) : last, on[(k) >> 3] |= 1 << ((k) & 7))
    memset(on, 0, sizeof on);
    ASK_ON(0);
    for (p = 0; p <= last; p++, c += 4) {
        s32 op = (s8)c[3], a = VM_ARG(c);
        if (!((on[p >> 3] >> (p & 7)) & 1) || op == 5) continue; /* (5: the label's end) */
        if (op == 24) {
            if (a == VM_LIB_CHOICE) return 1;
            if (a == VM_LIB_WINDOWS) continue;
            if ((a == VM_LIB_CLOSE || (a == VM_LIB_WINDOW && !stay)) && (s8)c[-1] == 9 && VM_ARG(c - 4) == tpl)
                continue; /* this window goes before any choice */
        }
        if ((op == 2 || op == 3) && a > 0 && p + a < ASK_SPAN) ASK_ON(p + a); /* jump, jump if 0 */
        if (op != 2 && p + 1 < ASK_SPAN) ASK_ON(p + 1);
    }
#undef ASK_ON
    return 0;
}

/* the slot of template tpl's window, -1 when none is open */
static s32 window_of(s32 tpl) {
    s32 i;
    for (i = 0; i < 4; i++)
        if (D_00389C90[i] && (s8)D_00389C90[0x1030 + i] == tpl) return i;
    return -1;
}

/* how the VM's label opened template tpl's window before instruction `pc`: its library (0 or 177), -1 when the label did
 * not (an earlier part of the script did, and only a window that stays takes a message later) */
static s32 opened_by(const VmRec *v, s32 pc, s32 tpl) {
    const u8 *c = (const u8 *)v->code;
    s32 from = 0, j;
    for (j = 0; j < 64 && j < v->n; j++)
        if (v->lbl[j] <= pc && v->lbl[j] > from) from = v->lbl[j];
    while (--pc > from) {
        s32 a = VM_ARG(c + pc * 4);
        if ((s8)c[pc * 4 + 3] == 24 && (a == VM_LIB_OPEN || a == VM_LIB_OPENSTAY) && (s8)c[pc * 4 - 1] == 9 &&
            VM_ARG(c + pc * 4 - 4) == tpl)
            return a;
    }
    return -1;
}

/* a question comes up: a window is open and the script that opened it, or put its last message in it, goes on to a
 * choice with it */
static int question_coming(void) {
    s32 t, i, w, n;
    for (t = 0; t < 2; t++) {
        VmRec *v = t ? second_vms(&n) : room_vms(&n);
        for (i = 0; i < n && i < 64; i++, v++) {
            const u8 *c = (const u8 *)v->code;
            if (!c || v->pc < 1) continue;
            for (w = 0; w < 4; w++) {
                s32 tpl = (s8)D_00389C90[0x1030 + w], by, p;
                if (!D_00389C90[w]) continue;
                by = opened_by(v, v->pc, tpl);
                for (p = v->pc - 1; by < 0 && p >= 2 && (s8)c[p * 4 + 3] != 5; p--) /* a message in this label */
                    if ((s8)c[p * 4 + 3] == 24 && VM_ARG(c + p * 4) == VM_LIB_MSG && (s8)c[p * 4 - 5] == 9 &&
                        VM_ARG(c + p * 4 - 8) == tpl)
                        by = VM_LIB_OPENSTAY;
                if (by >= 0 && choice_ahead(v, v->pc, tpl, by == VM_LIB_OPENSTAY)) {
                    printf("kh1-skip: frame %lu: START while a question comes up (template %d): nothing is skipped\n",
                           kh1_host_frame(), (int)tpl);
                    return 1;
                }
            }
        }
    }
    return 0;
}

/* library k at a VM's pc: 4 while the VM is held at a question (above), 0 when the library is to run */
static s32 question(VmRec *vm, s32 k) {
    static VmRec opener;
    s32 i, tpl;
    if (!kh1_skip_guard || (k != VM_LIB_OPEN && k != VM_LIB_OPENSTAY && k != VM_LIB_MSG)) return 0;
    tpl = vm->stk[k == VM_LIB_MSG ? vm->sp - 1 : vm->sp];
    if (D_0037A378 & 1) {
        i = k == VM_LIB_MSG ? opened_by(vm, vm->pc, tpl) : k;
        if (!choice_ahead(vm, vm->pc + 1, tpl, i != VM_LIB_OPEN)) return 0;
        ask_vm = vm; /* (before the wait: skip_stall may lift the skip run in it) */
        ask_pc = vm->pc;
        for (i = 0; i < 4; i++) /* a window of the START's still up: the skip run takes it down first */
            if (D_00389C90[i] && *(s32 *)(D_00629E70 + i * MSGWIN_SIZE + WIN_STATE) != 0) return 4;
        skip_lift("a question for the player");
        asked++;
        return 4;
    }
    if (!ask_vm) return 0;
    if (armed || (&D_002BC740 && D_002BC740 == 1)) return 4; /* a window opened now would go down with the skip run's */
    if (vm != ask_vm || vm->pc != ask_pc) return 0;
    if (k == VM_LIB_MSG && window_of(tpl) < 0) {
        opener.sp = 0;
        opener.stk[0] = tpl;
        if (func_001dcad0(&opener, VM_LIB_OPENSTAY) == 4) return 4; /* no free window yet */
    }
    ask_vm = 0;
    printf("kh1-skip: frame %lu: the question comes up (template %d; %u so far)\n", kh1_host_frame(), (int)tpl,
           (unsigned)asked);
    return 0;
}

/* scenelog=1: a choice asked: its template, the script variable its answer goes to and what that holds */
static void choice_asked(const VmRec *vm) {
    s32 tpl = vm->stk[vm->sp - 3];
    if (!kh1_scene_log) return;
    printf("kh1-skip: frame %lu: a choice: template %d, variable %d (it holds %d)%s\n", kh1_host_frame(), (int)tpl,
           (int)vm->stk[32], (int)vm->stk[vm->sp], window_of(tpl) < 0 ? ": NO WINDOW, passed with no answer" : "");
}

/* scenelog=1: the player's answer to it (1 the first choice) */
static void choice_log(void) {
    static int was;
    int now = (int)((*(u64 *)(D_00389C90 + 0x3070) >> 32) & 1);
    if (kh1_scene_log && was && !now)
        printf("kh1-skip: frame %lu: the choice answered: %d\n", kh1_host_frame(), (int)*(s32 *)(D_00389C90 + 0x3140));
    was = now;
}

#define VM_LIB_WAIT 8        /* func_001cd280: a timed wait */
#define VM_LIB_MUSICWAIT 505 /* func_001e8b50: wait until music track 1 / 2 plays */
#define VM_LIB_EVENTEND 512  /* func_001cd7e8: the event's end */

/* skipmusic: a VM waits (505) in a skip run for the section it asked for: the driver's hand-over, now.  The driver takes
 * both commands in its next tick */
static void skip_music(const VmRec *vm) {
    s32 t = vm->stk[vm->sp] - 1, v;
    if (!kh1_skip_music || !(D_0037A378 & 1) || (t & ~1) || !func_0011c7a8 || !func_0011c7d8 || !kh1_snd_next_owed) return;
    v = kh1_snd_next_owed(t);
    if (v < 0) return;
    func_0011c7d8(!t);
    func_0011c7a8(t, v, v, 0, 0, 0);
    printf("kh1-skip: frame %lu: skipmusic: the next music section started now on track %d, not at the end of a bar "
           "(volume %x)\n", kh1_host_frame(), (int)t + 1, (unsigned)v);
}

/* skipmusic: a VM goes on to a 505 from where it stands.  First its way is followed on a copy, with the variables as they
 * are, through what reads and does not write (constants, registers, variables, sums, tests, jumps) and through timed
 * waits: a music script polls a variable for its cue in a loop, before its chain and again after it, with the 505s right
 * behind the test, and must not count as having one ahead (one that never leaves the loop runs out of steps).  From the
 * first other instruction on, its code is read in line to its label's end, whatever it jumps over */
#define VM_OPS(a, b) ((2u << (b)) - (1u << (a)))
#define VM_READS (VM_OPS(0, 4) | VM_OPS(6, 12) | VM_OPS(14, 14) | VM_OPS(16, 16) | VM_OPS(18, 21) | VM_OPS(26, 30))
static int music_wait_ahead(const VmRec *vm) {
    static VmRec v;
    int i, line = 0;
    if (!vm->code || (vm->fl.x & 0x108)) return 0; /* (its program is over, or it was stopped) */
    v = *vm;
    for (i = 0; i < 256; i++) {
        const u8 *c = (const u8 *)v.code + v.pc * 4;
        s32 op = (s8)c[3], a = VM_ARG(c);
        if (op == 5) return 0;
        if (op == 24 && a == VM_LIB_MUSICWAIT) return 1;
        if (!line && op == 24 && a == VM_LIB_WAIT) v.sp--;
        else if (!line && op >= 0 && op < 32 && ((VM_READS >> op) & 1) && D_0037A198[op]) {
            if (!(D_0037A198[op](&v, a) & 2)) continue; /* (a jump: it has set the pc) */
        } else line = 1;
        v.pc++;
    }
    return 0;
}

/* skipmusic: the event's end is asked for and another VM of the script still has a section to wait for */
static int music_ahead(const VmRec *vm) {
    static const VmRec *said;
    s32 n, k;
    VmRec *v;
    if (!kh1_skip_music || !kh1_skip_guard || !(D_0037A378 & 1)) return 0;
    for (v = room_vms(&n), k = 0; k < n && k < 64; k++, v++) {
        if (v == vm || !music_wait_ahead(v)) continue;
        if (said != v)
            printf("kh1-skip: frame %lu: skipmusic: the event's end waits for VM %d, which has a music section to wait "
                   "for\n", kh1_host_frame(), (int)k);
        said = v;
        return 1;
    }
    said = 0;
    return 0;
}

/* skipai: the messages that hold an object for the script and hand it back (vm_ent.c, vm_lib.c), and the libraries that
 * send them: to a VM's own object, to another VM's, to every VM's, to every enemy */
#define VM_MSG_BACK 13
#define VM_MSG_HOLD 14
#define VM_LIB_BACK 54
#define VM_LIB_HOLD 55
#define VM_LIB_BACK_ALL 150
#define VM_LIB_HOLD_ALL 151
#define VM_LIB_BACK_ENEMIES 346
#define VM_LIB_HOLD_ENEMIES 347
#define VM_LIB_BACK_VM 377
#define VM_LIB_HOLD_VM 378
#define VM_LIB_CLEAR 470  /* 470 and 471: every enemy that is not held goes (message 40, actor.nostrict.c's func_00124a28) */
#define VM_LIB_CLEAR2 471
#define OBJ_FLAGS 0x370 /* an object's flags: bit 48, it has a script of its own */
#define OBJ_REACT 0x408 /* func_00139cb8 in those that the enemies' update (objreact.c's func_0013a0f0) runs */
#define AI_KEPT 96 /* (all of the game's objects, D_002C64A0) */
static struct { s32 id; u32 rooms; } ai_kept[AI_KEPT]; /* the enemies whose hand-back waits, and the room they are in */
static int ai_n;
static unsigned long ai_since;

/* this frame is 128 vblanks long: a skip run, or the frame after one (display.c reads the last frame's copy of the bit) */
static int long_frame(void) { return (D_0037A378 & 1) || (&D_002BC740 && D_002BC740 == 1); }

/* an object with a script of its own that the enemies' update runs: the Heartless, the bosses and those the player duels;
 * not the player, the party or the people of a room */
static int enemy(s32 id) {
    const u8 *o = func_00123488(id);
    return o && ((*(const u64 *)(o + OBJ_FLAGS) >> 48) & 1) && *(void *const *)(o + OBJ_REACT) == (void *)func_00139cb8;
}

/* (by the object: a script can name one in two ways, func_00123488) */
static void ai_forget(s32 id) {
    const void *o = func_00123488(id);
    int i;
    for (i = 0; i < ai_n; i++)
        if (func_00123488(ai_kept[i].id) == o) ai_kept[i--] = ai_kept[--ai_n];
}

static int ai_keep(s32 id) {
    ai_forget(id);
    if (ai_n == AI_KEPT) return 0;
    if (!ai_n) ai_since = kh1_host_frame();
    ai_kept[ai_n].id = id;
    ai_kept[ai_n++].rooms = room_changes();
    return 1;
}

/* the enemies kept go back to their own scripts; those of a room that was left are dropped */
static void ai_release(void) {
    int i, n = 0, left = 0;
    s32 id = 0;
    for (i = 0; i < ai_n; i++) {
        VmMsg m;
        if (ai_kept[i].rooms != room_changes()) continue;
        memset(&m, 0, sizeof m);
        m.type = VM_MSG_BACK;
        m.x = id = ai_kept[i].id;
        m.v[3] = 1.0f;
        if (func_001c4640(&m) < 0) ai_kept[left++] = ai_kept[i]; /* (no room in the queue: at the next frame) */
        else n++;
    }
    ai_n = left;
    if (n)
        printf("kh1-skip: frame %lu: skipai: %d enemies handed back to their own scripts now (the last %x): the scene asked "
               "for it from frame %lu on, in the skip run\n", kh1_host_frame(), n, (unsigned)id, ai_since);
}

/* a library that holds objects or hands them back: the game's own, then the messages it put in the queue are gone
 * through: an enemy's hand-back in a long frame is taken out and kept, an enemy the script holds again is forgotten */
static s32 hand_over(VmRec *vm, s32 k) {
    s32 i, out, end, r;
    if (!kh1_skip_ai || !kh1_skip_guard || !&D_006277E4 || !func_001c4640 || !func_00123488) return func_001dcad0(vm, k);
    if ((k == VM_LIB_CLEAR || k == VM_LIB_CLEAR2) && ai_n) ai_release(); /* (as in a played scene: they are not held) */
    i = out = D_006277E4;
    r = func_001dcad0(vm, k);
    for (end = D_006277E4; i != end; i = (i + 1) % 256) {
        const VmMsg *m = &D_006257E0[i];
        if (m->type == VM_MSG_HOLD) ai_forget(m->x);
        if (m->type == VM_MSG_BACK && long_frame() && enemy(m->x) && ai_keep(m->x)) continue;
        if (out != i) D_006257E0[out] = *m;
        out = (out + 1) % 256;
    }
    D_006277E4 = out;
    return r;
}

#define VM_LIB_NAMEENTRY 392 /* func_001d6600: func_0024d418, the name entry (the raft's, Destiny Islands) */
#define VM_LIB_SNDEND 409    /* func_001e9048: wait for the end of the event's sounds, then release their bank */
static s32 lib_call(VmRec *vm, s32 k) {
    if (question(vm, k) == 4) return 4;
    if (k == VM_LIB_CHOICE) choice_asked(vm);
    if (k == VM_LIB_SNDEND) skip_event_sounds();
    if (k == VM_LIB_EVENTEND && music_ahead(vm)) return 4;
    if (k == VM_LIB_MUSICWAIT) {
        s32 r = func_001dcad0(vm, k);
        if (r == 4) skip_music(vm);
        return r;
    }
    switch (k) {
    case VM_LIB_BACK: case VM_LIB_HOLD: case VM_LIB_BACK_ALL: case VM_LIB_HOLD_ALL: case VM_LIB_BACK_ENEMIES:
    case VM_LIB_HOLD_ENEMIES: case VM_LIB_BACK_VM: case VM_LIB_HOLD_VM: case VM_LIB_CLEAR: case VM_LIB_CLEAR2:
        return hand_over(vm, k);
    }
    if (k == VM_LIB_NAMEENTRY) { /* skipguard: the name is the player's */
        naming = 1;
        if (kh1_skip_guard && (D_0037A378 & 1)) skip_lift("the name entry (script library 392)");
    }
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

__attribute__((constructor)) static void vm_lib_fix(void) {
    if (D_0037A198[24] == func_001dcad0) D_0037A198[24] = lib_call;
}

/* scenelog=2: the bytes of the save image's blocks 0-3 (saveimage.c's func_00232cc0: the party, the script's bytes, ...)
 * that changed since the last event's start or end or room change, as "offset:old>new", so a skipped event can be
 * compared with the same event played */
#define SAVE_LOG 0x2400
extern u8 D_003F8380[] __attribute__((weak));
static void save_log(const char *why) {
    static u8 old[SAVE_LOG];
    static int have;
    char line[400];
    int i, n = 0, len = 0;
    if (kh1_scene_log < 2 || !D_003F8380) return;
    for (i = 0; i < SAVE_LOG; i++) {
        if (have && old[i] != D_003F8380[i] && n < 400) {
            n++;
            len += snprintf(line + len, sizeof line - len, " %x:%d>%d", i, old[i], D_003F8380[i]);
        }
        if (len && (len > (int)sizeof line - 40 || i == SAVE_LOG - 1)) {
            printf("kh1-skip: frame %lu: save image, %s:%s\n", kh1_host_frame(), why, line);
            len = 0;
        }
        old[i] = D_003F8380[i];
    }
    have = 1;
}

/* skip what START was pressed in: a script movie (ended after its sound's fade) or an event (the game's skip run);
 * 1 when there was one */
static int skip_it(void) {
    if (kh1_movie_skip()) return 1;
    if (!event_skippable()) return 0;
    D_0037A378 |= 1;
    armed = 1;
    arm_rooms = room_changes();
    lift_now = 0;
    ask_vm = 0;
    printf("kh1-skip: frame %lu: event skipped (the script runs to its end in the game's skip run)\n", kh1_host_frame());
    skip_voices(1);
    win_dump("the skip");
    return 1;
}

/* skipchain: the skip run that just ended (bit 0 clear, the windows reset) ended at a room load, not by the script's own
 * end of a skip (lib 477) or the guard, and the new room's script has started an event the skip can take: the skip run
 * goes on there; 1 when it does */
static int skip_chain(void) {
    int loaded = room_changes() != arm_rooms;
    if (!kh1_skip_chain || lift_now || !loaded || !(D_0037A378 & 2)) return 0;
    if (!event_skippable()) {
        printf("kh1-skip: frame %lu: skipchain: the next room's event (bits %x) cannot be skipped now: the skip ends\n",
               kh1_host_frame(), (unsigned)D_0037A378);
        return 0;
    }
    D_0037A378 |= 1;
    armed = 1;
    arm_rooms = room_changes();
    chained++;
    printf("kh1-skip: frame %lu: skipchain: the skip run ended at a room load (world %d room %d) and that room's script "
           "runs the scene on: the skip goes on (%u so far)\n", kh1_host_frame(), &kh1_room_last ? (int)kh1_room_last[1] : -1,
           &kh1_room_last ? (int)kh1_room_last[2] : -1, (unsigned)chained);
    return 1;
}

/* The cutscene pause menu (2026-12-03, config.txt scenepause=, 1 the default; the Vita's menu.c draws it): a live
 * pad's START in a scene START could skip no longer skips it at once.  It is kept from the game and asks the port
 * for its pause menu (kh1_scene_pause_ask, read in the Vita's vblank), which pauses the game, the movie and the
 * sound and offers "skip the scene" / "continue"; a skip is done here at the next pad read, through skip_it, as
 * START's own skip was.  A pad script's START (the host's KH1_HOST_SKIPSCENES, the Vita's pad routes) still skips
 * at once with skipscenes=1: no one is there to choose. */
int kh1_scene_pause = 1;
volatile int kh1_scene_pause_ask; /* 1 movie, 2 event: the port opens its pause menu, then calls kh1_sceneskip_choose */
static int skip_asked;            /* the pause menu chose "skip": done at the next pad read */
extern int kh1_movie_skippable(void); /* movie.c: a script movie START could skip */

void kh1_sceneskip_choose(int skip) {
    printf("kh1-skip: frame %lu: the pause menu: %s\n", kh1_host_frame(), skip ? "skip the scene" : "continue");
    kh1_scene_pause_ask = 0;
    skip_asked = skip;
    hiding = 1; /* a START still held from the menu stays the port's until let go */
}

/* live: the player's own pad (the pause menu's START); 0 a pad script's (skipscenes=1 skips at once) */
void kh1_sceneskip_pad_live(u8 *data, int live) {
    int start, on = live ? kh1_scene_pause : kh1_skip_scenes;
    static int said;
    if (!said) {
        said = 1;
        printf("kh1-skip: skipguard=%d (a skip run that reaches the name entry or stalls %d frames is lifted; "
               "skipvoice=%d, skipsnd=%d, skipmusic=%d, skipai=%d)\n", kh1_skip_guard, SKIP_STALL_FRAMES, kh1_skip_voice,
               kh1_skip_snd, kh1_skip_music, kh1_skip_ai);
    }
    if (armed && (D_0037A378 & 1)) free_taken_down();
    skip_log();
    skip_stall();
    if (armed && !(D_0037A378 & 1)) { /* the script (or a room load) ended the skip run */
        printf("kh1-skip: frame %lu: the event's skip run is over\n", kh1_host_frame());
        win_dump("the skip run's end");
        skip_over();
        if (skip_chain()) win_dump("skipchain");
        lift_now = 0;
        win_until = kh1_host_frame() + 3000;
    } else if (armed && !(D_0037A378 & 2)) { /* the event is over with the skip run still on */
        D_0037A378 &= ~1;
        printf("kh1-skip: frame %lu: the event ended in its skip run: skip run off\n", kh1_host_frame());
        win_dump("the event's end");
        skip_over();
        win_until = kh1_host_frame() + 3000;
    }
    if (armed && (D_0037A378 & 1)) skip_voices(0);
    if (ai_n && !long_frame()) ai_release();
    choice_log();
    win_watch();
    if (on || kh1_scene_log) { /* the log's trace of the events START could skip */
        static int was;
        int ev = (D_0037A378 & 2) != 0;
        if (ev != was) {
            printf("kh1-skip: frame %lu: event %s\n", kh1_host_frame(), ev ? "starts" : "ends");
            save_log(ev ? "an event's start" : "its end");
        }
        was = ev;
    }
    if (kh1_scene_log >= 2) {
        static int rooms;
        if (rooms != room_changes()) save_log("a room change");
        rooms = room_changes();
    }
    { /* host/ovr/scenetime.c: the event's voice clips and the windows left up, at its end */
        void kh1_scene_voice_edge(int ev) __attribute__((weak)); /* (weak: lib763_test links sceneskip.c without it) */
        if (&kh1_scene_voice_edge) kh1_scene_voice_edge((D_0037A378 & 2) != 0);
    }
    start = !(data[0] & PAD_START_BIT);
    if (skip_asked) { /* the pause menu's "skip" (its START, if still held, stays the port's) */
        skip_asked = 0;
        if (!skip_it()) printf("kh1-skip: frame %lu: nothing left to skip\n", kh1_host_frame());
        hiding = 1;
    }
    if (!on) {
        if (!start) hiding = 0;
        old_start = start;
        if (hiding) data[0] |= PAD_START_BIT;
        return;
    }
    if (start && !old_start && !hiding) {
        if (kh1_scene_pause_ask) {
            hiding = 1; /* the menu is on its way: this START is the port's too */
        } else if (!live) {
            if (skip_it()) hiding = 1;
        } else if (kh1_movie_skippable() || event_skippable()) {
            kh1_scene_pause_ask = kh1_movie_skippable() ? 1 : 2;
            hiding = 1;
            printf("kh1-skip: frame %lu: START in a %s: the pause menu\n", kh1_host_frame(),
                   kh1_scene_pause_ask == 1 ? "movie" : "event");
        }
    }
    old_start = start;
    if (hiding) {
        if (start) data[0] |= PAD_START_BIT;
        else hiding = 0;
    }
}

void kh1_sceneskip_pad(u8 *data) { kh1_sceneskip_pad_live(data, 0); }
