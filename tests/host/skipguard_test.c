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
 *     in 1,000;
 *   - issue 457 (Traverse Town's first event, Vita3K): a skip run that stands still while a voice clip plays (a stream
 *     of kind 1 in the sound driver's status block) waits for the clip, not the player.  With skipvoice='s default
 *     (1200) it is not lifted while the clip plays (the TT case: still 220 frames, then the script moves on), a still one
 *     is lifted about 120 frames after its clip has ended, an object's sound (kind 0) holds nothing, and a clip that
 *     never ends holds it for 1200 frames at most; with skipvoice=0 it is lifted after 120 frames, as before.
 *   - issue 463 (Vita 0.8.306, Traverse Town's scene from world 3 room 0 into world 15 and back): a skip run that a room
 *     load ends (bit 0 and the event bit cleared by the load, the event bit raised again by the new room's script) goes
 *     on into the new room's event with skipchain='s default (1), and ends where the scene's last part ends ("event
 *     ends"); it does not when the script ended its skip itself (no room load), when the guard lifted it, when the new
 *     room has no event, or when its event cannot be skipped (not the field); with skipchain=0 the skip ends at the
 *     load, as before.
 *   - issue 521 (Disney Castle rooms 4 and 5 on the Vita): a skip run that reaches script library 409 (wait until the
 *     event's sounds have ended) stops the sounds of the event's bank (-8) and a voice clip, and passes at the next
 *     step; the sounds of other banks and an object's sound are left alone, a played event and skipsnd=0 stop nothing,
 *     and a stop that did not take is sent again after 8 frames, not every frame.
 *   - issue 524 (Traverse Town's first event): the voice playing at the START is stopped there, so the script library's
 *     other waits (250, 443, 512 stand for them) pass at once: a script clip, one the script had asked for just before
 *     the START, and an object's voice (a stream of kind 1 that a slot of D_00551670 names).  An object's voice that
 *     starts in the skip run, an object's sound, and any voice after the skip run (over, lifted, or into the next room)
 *     play on; skipsnd=0 and a played event stop nothing.
 * Built (tests/port_selftest.sh): gcc -std=gnu89 -O1 -w -DKH1_HOST -Iinclude -Ihost/include
 * tests/host/skipguard_test.c host/port/sceneskip.c. */
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "data/types/vm_rec.h"

typedef s32 (*VmOpFn)(VmRec *, s32);

extern u8 D_0063D640[];
static int se_used(s32 bank);
static int disp_calls;
static int streams_used(void);
u8 D_00551670[4 * 0x14]; /* the 4 object sounds: state +0, kind +1, address +0xc */
/* the game's dispatcher; library 409 as event/sound.c's func_001e9048: 6 (done) when no stream and no sound of bank -8
 * is in use, else 4 (wait); 250, 443 and 512 as waits for every stream (func_0011e340) */
s32 func_001dcad0(VmRec *vm, s32 k) {
    (void)vm;
    disp_calls++;
    if (k == 250 || k == 443 || k == 512) return streams_used() ? 4 : 6;
    return k == 409 ? (streams_used() || se_used(-8) ? 4 : 6) : 2;
}
s32 func_001dca88(VmRec *vm) { (void)vm; return 2; }
VmOpFn D_0037A198[33] = {[24] = func_001dcad0};

s32 D_0037A378, D_002BBDE0, D_002C130C, D_004D9330, D_004D9340, D_0039A570, D_003A7980, D_003B4D90, D_003C21A0;
volatile s32 D_002C1308;
u8 D_00389C90[0x4000], D_00629E70[0x400];
u8 D_0063D640[0x2100]; /* the sound driver's status block: streams at +0x1800 (kind +0, used +4), 0x48 bytes each */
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
u32 kh1_room_changes;           /* host/null/room.c */
s32 kh1_room_last[5];
extern int kh1_skip_scenes, kh1_skip_guard, kh1_skip_stall, kh1_skip_voice, kh1_skip_chain, kh1_skip_snd;
void kh1_sceneskip_pad(u8 *data);

/* the sound driver: its 24 effect slots (used +0, sub +4, bank +0xc, id +0x10) and its stop command, done at its next
 * tick (snd_tick) as the real one does; deaf: the stop is lost */
static int stops, stop_deaf, stop_due;
static s32 stop_arg[3];
void func_0011c850(s32 bank, s32 id, s32 sub) {
    stops++;
    stop_arg[0] = bank;
    stop_arg[1] = id;
    stop_arg[2] = sub;
    stop_due = !stop_deaf;
}
static void se(int i, int used, s32 bank, s32 id, s32 sub) {
    u8 *p = D_0063D640 + i * 0xb4;
    p[0] = (u8)used;
    *(s32 *)(p + 4) = sub;
    *(s32 *)(p + 0xc) = bank;
    *(s32 *)(p + 0x10) = id;
}
static int se_used(s32 bank) {
    int i, n = 0;
    for (i = 0; i < 24; i++) n += D_0063D640[i * 0xb4] && *(s32 *)(D_0063D640 + i * 0xb4 + 0xc) == bank;
    return n;
}
/* the voice clip's stop: by its address (0 here would be the object's stream too: it must not be asked for) */
static int clip_stops;
static s32 clip_due;
s32 func_001ed6b0(s32 addr) {
    clip_stops++;
    if (!stop_deaf) clip_due = addr;
    return 0;
}
static void strm(int i, int used, int kind, s32 addr) {
    u8 *p = D_0063D640 + 0x1800 + i * 0x48;
    p[0] = (u8)kind;
    p[4] = (u8)used;
    *(s32 *)(p + 0x10) = addr;
}
/* an object's sound slot (objse.c): its state (0 free, 1 a delay, 2-4 its sound), its kind (1 a voice of its own set) */
static void oslot(int i, int state, int kind, s32 addr) {
    u8 *o = D_00551670 + i * 0x14;
    o[0] = (u8)state;
    o[1] = (u8)kind;
    *(s32 *)(o + 0xc) = addr;
}
static int streams_used(void) {
    int i, n = 0;
    for (i = 0; i < 4; i++) n += D_0063D640[0x1800 + i * 0x48 + 4] != 0;
    return n;
}
static void snd_tick(void) {
    int i;
    for (i = 0; clip_due && i < 4; i++) {
        u8 *p = D_0063D640 + 0x1800 + i * 0x48;
        if (*(s32 *)(p + 0x10) == clip_due) p[4] = 0;
    }
    clip_due = 0;
    for (i = 0; stop_due && i < 24; i++) {
        u8 *p = D_0063D640 + i * 0xb4;
        if ((stop_arg[0] == -100 || *(s32 *)(p + 0xc) == stop_arg[0]) &&
            (stop_arg[1] < 0 || *(s32 *)(p + 0x10) == stop_arg[1]) &&
            (stop_arg[2] < 0 || *(s32 *)(p + 4) == stop_arg[2]))
            p[0] = 0;
    }
    stop_due = 0;
}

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

/* stream 1 of the sound driver: a voice clip (kind 1), an object's sound (kind 0), or none */
static void stream(int used, int kind) {
    u8 *p = D_0063D640 + 0x1800 + 0x48;
    p[0] = (u8)kind;
    p[4] = (u8)used;
}

/* a skip run, still from its start, with a stream playing for the first `play` frames (-1: for ever); the frame
 * it is lifted at (-1: not in `n`); `move_at` > 0: the VM moves on at that frame and every frame after */
static int voiced_run(int play, int kind, int n, int move_at) {
    int i, at = -1;
    event();
    skip();
    D_0038D170[0].pc = 0;
    for (i = 1; i <= n && at < 0; i++) {
        stream(play < 0 || i <= play, kind);
        if (move_at > 0 && i >= move_at) D_0038D170[0].pc = (i & 31) + 1;
        pad(0);
        if (!(D_0037A378 & 1)) at = i;
    }
    stream(0, 0);
    D_0038D170[0].pc = 0;
    return at;
}

/* issue 521: an event whose script waits in library 409 from its first frame on, with 2 sounds of the event's bank and
 * one each of the world's (-1) and the common (2) playing; `lib`: the library it calls; the frame the call says "done"
 * at (-1: not in `n`) */
static s32 late_voice; /* an object's voice that starts in the skip run (stream 2, sound slot 1): 409's own stop */
static int sound_wait(int skipped, s32 lib, int n) {
    static VmRec vm;
    int i, at = -1;
    event();
    if (skipped) skip();
    D_0038D170[0].pc = 0;
    memset(D_0063D640, 0, 24 * 0xb4);
    se(0, 1, -1, 21001, 0);
    se(3, 1, -8, 18142, 0);
    se(4, 1, -8, 18143, 1);
    se(9, 1, 2, 11, 0);
    if (late_voice) {
        oslot(1, 4, 1, late_voice);
        strm(2, 1, 1, late_voice);
    }
    stops = stop_due = 0;
    for (i = 1; i <= n && at < 0; i++) {
        if (D_0037A198[24](&vm, lib) != 4) at = i;
        snd_tick();
        pad(0);
    }
    return at;
}

/* issue 524: an event whose script waits for every stream in library `lib` from the START on; the frame it passes at
 * (-1: not in `n`).  The caller sets the streams and slots */
static int voice_wait(s32 lib, int n) {
    static VmRec vm;
    int i;
    for (i = 1; i <= n; i++) {
        snd_tick();
        if (D_0037A198[24](&vm, lib) != 4) return i;
        pad(0);
    }
    return -1;
}
static void quiet(void) {
    memset(D_0063D640, 0, sizeof D_0063D640);
    memset(D_00551670, 0, sizeof D_00551670);
    clip_stops = stops = stop_due = 0;
    clip_due = 0;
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

    /* issue 457: a voice clip playing in a still skip run */
    kh1_skip_guard = 1;
    check(kh1_skip_voice == 1200, "skipvoice 1200 by default");
    i = voiced_run(300, 1, 1000, 221);
    snprintf(what, sizeof what, "TT: still 220 frames while a clip plays, then the script moves: not lifted (at %d)", i);
    check(i < 0, what);
    i = voiced_run(300, 1, 1000, 0);
    snprintf(what, sizeof what, "a still skip run lifted about 120 frames after its clip ends at 300 (at %d)", i);
    check(i >= 418 && i <= 422, what);
    i = voiced_run(300, 0, 1000, 0);
    snprintf(what, sizeof what, "an object's sound (kind 0) holds nothing: lifted after about 120 (at %d)", i);
    check(i >= 118 && i <= 122, what);
    i = voiced_run(-1, 1, 2000, 0);
    snprintf(what, sizeof what, "a clip that never ends holds it 1200 frames at most: lifted at about 1320 (at %d)", i);
    check(i >= 1318 && i <= 1322, what);
    kh1_skip_voice = 0;
    i = voiced_run(300, 1, 1000, 221);
    snprintf(what, sizeof what, "skipvoice=0: the TT case lifted after about 120 frames, as before (at %d)", i);
    check(i >= 118 && i <= 122, what);
    kh1_skip_voice = 1200;

    /* issue 463: a skip run that a room load ends */
    check(kh1_skip_chain == 1, "skipchain on by default");
    for (i = 0; i < 2; i++) {
        kh1_skip_chain = i == 0;
        event();
        skip();
        pad(0);
        D_0037A378 = 2; /* the load cleared bits 0 and 1; the new room's script raised 1 again */
        kh1_room_changes++;
        kh1_room_last[1] = 15;
        pad(0);
        if (i == 0) {
            check((D_0037A378 & 3) == 3, "skipchain=1: the skip run goes on into the next room's event");
            pad(0);
            D_0037A378 = 2; /* the scene's next part in another room: the load again */
            kh1_room_changes++;
            kh1_room_last[1] = 3;
            pad(0);
            pad(0);
            check((D_0037A378 & 3) == 3, "skipchain=1: and on over a second load");
            D_0037A378 &= ~2; /* the scene's last part ends in the skip run */
            pad(0);
            check(D_0037A378 == 0, "skipchain=1: the skip run ends with the scene's last part");
        } else {
            check((D_0037A378 & 3) == 2, "skipchain=0: the skip ends at the load, the next room's event plays");
        }
    }
    kh1_skip_chain = 1;
    /* the script's own end of its skip (lib 477), no room load: the event goes on as played */
    event();
    skip();
    D_0037A378 &= ~1;
    pad(0);
    check((D_0037A378 & 3) == 2, "skipchain: no room load (the script's own end of its skip): not carried on");
    /* the guard lifted it, then the room changed */
    event();
    skip();
    D_0037A198[24](&vm, 392);
    name_closed = 1;
    kh1_room_changes++;
    pad(0);
    check((D_0037A378 & 3) == 2, "skipchain: a lifted skip run is not carried on");
    /* the new room has no event */
    event();
    skip();
    D_0037A378 = 0;
    kh1_room_changes++;
    pad(0);
    check(D_0037A378 == 0, "skipchain: the new room has no event: the skip ends");
    /* the new room's event cannot be skipped (not the field) */
    event();
    skip();
    D_0037A378 = 2;
    D_002BBDE0 = 5;
    kh1_room_changes++;
    pad(0);
    check((D_0037A378 & 3) == 2, "skipchain: the next event out of the field: the skip ends");
    D_002BBDE0 = 3;

    /* issue 521: the end of the event's sounds (library 409) in a skip run */
    check(kh1_skip_snd == 1, "skipsnd on by default");
    late_voice = 0x1060; /* a voice plays too */
    clip_stops = 0;
    i = sound_wait(1, 409, 1000);
    late_voice = 0;
    oslot(1, 0, 0, 0);
    snprintf(what, sizeof what, "library 409 in a skip run passes at the next step (at %d, %d + %d stops)", i, stops,
             clip_stops);
    check(i == 2 && stops == 1 && clip_stops == 1, what);
    check((D_0037A378 & 1) != 0, "library 409: the skip run goes on (not lifted)");
    check(stop_arg[0] == -8 && se_used(-8) == 0, "library 409: the event's bank is stopped");
    check(se_used(-1) == 1 && se_used(2) == 1, "library 409: the sounds of other banks play on");
    check(streams_used() == 0, "library 409: the voice clip is stopped");
    strm(0, 1, 0, 0x2060); /* an object's sound */
    late_voice = 0x1060;
    clip_stops = 0;
    i = sound_wait(1, 409, 20);
    late_voice = 0;
    oslot(1, 0, 0, 0);
    check(i < 0 && clip_stops == 1 && streams_used() == 1 && D_0063D640[0x1800 + 4] == 1,
          "library 409: an object's sound is left alone, and waited for");
    strm(0, 0, 0, 0);
    strm(3, 1, 1, 0x1060);
    clip_stops = 0;
    i = sound_wait(0, 409, 1000);
    check(i < 0 && stops == 0 && clip_stops == 0 && se_used(-8) == 2 && streams_used() == 1,
          "library 409 in a played event waits for its sounds, none stopped");
    i = sound_wait(1, 250, 1);
    check(stops == 0 && se_used(-8) == 2, "another library in a skip run stops no sound effect");
    strm(3, 0, 0, 0);
    kh1_skip_snd = 0;
    sound_wait(1, 409, 118);
    check(stops == 0 && (D_0037A378 & 1), "skipsnd=0: no sound stopped, the skip run stands still");
    sound_wait(1, 409, 130);
    check(stops == 0 && !(D_0037A378 & 1), "skipsnd=0: lifted by the guard, as before");
    kh1_skip_snd = 1;
    stop_deaf = 1; /* the driver loses the stops */
    sound_wait(1, 409, 33);
    snprintf(what, sizeof what, "a stop that did not take is sent again every 8 frames (%d in 33)", stops);
    check(stops == 5, what);
    stop_deaf = 0;
    event(); /* only another bank's sounds: nothing to stop, 409 passes at once */
    skip();
    memset(D_0063D640, 0, 24 * 0xb4);
    se(0, 1, -1, 21001, 0);
    stops = 0;
    check(D_0037A198[24](&vm, 409) == 6 && stops == 0 && se_used(-1) == 1, "no sound of the event's: nothing stopped");
    memset(D_0063D640, 0, 24 * 0xb4);

    /* issue 524: the scene's voice at the START */
    {
        static const s32 lib[3] = {250, 443, 512};
        for (i = 0; i < 3; i++) {
            int at;
            quiet();
            strm(1, 1, 1, 0x1060);
            strm(2, 1, 2, 0x3060); /* a stream of another kind */
            se(3, 1, -8, 18142, 0);
            event();
            check(clip_stops == 0, "the voice of a played event plays on");
            skip();
            strm(2, 0, 0, 0);
            at = voice_wait(lib[i], 100);
            snprintf(what, sizeof what, "library %d's wait passes at once after a START in a line (at %d, %d stops)",
                     (int)lib[i], at, clip_stops);
            check(at == 1 && clip_stops == 1 && stops == 0 && se_used(-8) == 1 && (D_0037A378 & 1), what);
        }
    }
    quiet();
    strm(2, 1, 2, 0x3060);
    event();
    skip();
    snd_tick();
    check(clip_stops == 0 && streams_used() == 1, "a stream that is no voice is not stopped");
    /* the clip the script asked for just before the START: the driver reports it 3 frames later */
    quiet();
    event();
    skip();
    pad(0);
    strm(1, 1, 1, 0x1060);
    pad(0);
    i = voice_wait(250, 100);
    snprintf(what, sizeof what, "a clip reported 3 frames after the START is stopped (at %d, %d stops)", i, clip_stops);
    check(i == 1 && clip_stops == 1, what);
    /* a lost stop is sent again every 8 frames */
    quiet();
    stop_deaf = 1;
    strm(1, 1, 1, 0x1060);
    event();
    skip(); /* 2 frames, the first the START's */
    voice_wait(250, 30);
    snprintf(what, sizeof what, "a voice's stop that did not take is sent again every 8 frames (%d in 32)", clip_stops);
    check(clip_stops == 4, what);
    stop_deaf = 0;
    /* an object's voice playing at the START, and one that waits for its turn there */
    quiet();
    strm(1, 1, 1, 0x5060);
    oslot(1, 4, 1, 0x5060);
    oslot(2, 2, 1, 0x6060);
    event();
    skip();
    i = voice_wait(250, 100);
    check(i == 1 && clip_stops == 1, "an object's voice playing at the START is stopped");
    oslot(1, 0, 0, 0);
    oslot(2, 4, 1, 0x6060);
    strm(1, 1, 1, 0x6060);
    for (i = 0; i < 8; i++) pad(0);
    snd_tick();
    check(clip_stops == 2 && streams_used() == 0, "and one its object was about to speak");
    /* one that starts in the skip run, in the slot and at the address of one that was stopped */
    oslot(2, 0, 0, 0);
    pad(0);
    oslot(2, 4, 1, 0x6060);
    strm(1, 1, 1, 0x6060);
    for (i = 0; i < 20; i++) pad(0);
    snd_tick();
    check(clip_stops == 2 && streams_used() == 1, "an object's voice that starts in the skip run plays on");
    /* an object's sound (kind 0) */
    quiet();
    strm(0, 1, 0, 0x2060);
    oslot(0, 4, 0, 0x2060);
    event();
    skip();
    for (i = 0; i < 20; i++) pad(0);
    check(clip_stops == 0 && streams_used() == 1, "an object's sound playing at the START plays on");
    /* the field's voice after the skip */
    quiet();
    strm(1, 1, 1, 0x1060);
    event();
    skip();
    snd_tick();
    D_0037A378 &= ~2; /* the event ended in its skip run */
    strm(1, 1, 1, 0x1060);
    for (i = 0; i < 20; i++) pad(0);
    snd_tick();
    check(clip_stops == 1 && streams_used() == 1, "a voice after the skip run is not cut");
    /* the next room's, whose event is played (skipchain=0) */
    quiet();
    kh1_skip_chain = 0;
    strm(1, 1, 1, 0x1060);
    event();
    skip();
    snd_tick();
    D_0037A378 = 2;
    kh1_room_changes++;
    strm(1, 1, 1, 0x1060);
    for (i = 0; i < 20; i++) pad(0);
    snd_tick();
    check(clip_stops == 1 && streams_used() == 1, "the next room's voice is not cut");
    kh1_skip_chain = 1;
    /* skipchain: the skip goes on into the next room's event: an object's voice that starts there plays on, a script's
     * clip does not */
    quiet();
    event();
    skip();
    D_0037A378 = 2;
    kh1_room_changes++;
    oslot(1, 4, 1, 0x5060);
    strm(1, 1, 1, 0x5060);
    strm(2, 1, 1, 0x1060);
    for (i = 0; i < 20; i++) {
        pad(0);
        snd_tick();
    }
    check((D_0037A378 & 3) == 3 && clip_stops == 1 && streams_used() == 1 && D_0063D640[0x1800 + 0x48 + 4] == 1,
          "skipchain: in the next room only a script's clip is stopped");
    /* the line played once the guard has lifted the skip run */
    quiet();
    event();
    skip();
    D_0037A198[24](&vm, 392);
    name_closed = 1;
    strm(1, 1, 1, 0x1060);
    for (i = 0; i < 20; i++) pad(0);
    check(clip_stops == 0 && (D_0037A378 & 3) == 2, "a voice after a lifted skip run is not cut");
    /* off */
    quiet();
    kh1_skip_snd = 0;
    strm(1, 1, 1, 0x1060);
    event();
    skip();
    i = voice_wait(250, 100);
    check(i < 0 && clip_stops == 0 && streams_used() == 1, "skipsnd=0: the voice plays on and is waited for");
    kh1_skip_snd = 1;
    quiet();

    printf("skipguard_test: %d of %d checks passed\n", checks - fails, checks);
    return fails != 0;
}
