/* The music a skipped scene changes section by section (issue 562: host/port/sceneskip.c's skipmusic=, host/port/snd.c's
 * kh1_snd_next_owed; docs/skip-run-stalls.md "The music of a skipped scene").  Both files as they are, over a stand-in for
 * the game's script VMs (script_vm.c's func_001c1f80: a table of VMs that goes with VM 0's program) and one for the sound
 * driver's two music tracks.  The scripts have the shape of the first Darkside's (world 0 room 4): the scene's own VM asks for
 * a section (library 504) and raises a variable, and a second VM, which polls it in a loop that never ends, waits until
 * the section plays (505), loads the next, asks for it, waits, and so on to the loop the fight plays.
 *
 * The driver, as the disc's LIBSSL.IRX was measured to act: commands are done at its next tick, in order; "next" (RPC
 * 0x2F) marks the other track, whose bar's end stops it and starts the asked one at its volume of that moment, or starts it at
 * once when the other is idle; a stop, and a fade that reaches 0, leave the volume 0x3FFF and drop the mark; a section
 * that plays once keeps its volume when it has ended.
 *   gcc -std=gnu89 -O1 -w -DKH1_HOST -Iinclude -Ihost/include -Ihost/port -o skipmusic_test tests/host/skipmusic_test.c \
 *     host/port/sceneskip.c host/port/snd.c
 * Not part of the PS2 build. */
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "data/types/vm_rec.h"
typedef s32 (*VmOpFn)(VmRec *, s32);

/* ---- the driver's two music tracks (kh1_iop_*: what snd.c runs) ---- */
enum { NONE, A, B, C, D }; /* A plays before the scene and loops, B and C play once, D is the fight's loop */
static const int bar[] = { 1, 1400, 1460, 2900, 2900 }, once[] = { 0, 0, 1, 1, 0 }; /* ticks between two hand-overs */
static struct { int on, vol, age, marked; } trk[2];
static int seq[2]; /* the section loaded on each track */
static int deaf;   /* the driver starts nothing any more */
static int null_server; /* no driver: "plays" is the answer to every 0x30 (host/null/sound.c) */
static s32 cmd[64][4];
static int cmds;
static void begin(int t, int v) {
    if (deaf || !seq[t]) return;
    trk[t].on = seq[t];
    trk[t].vol = v;
    trk[t].age = trk[t].marked = 0;
}
static void stop(int t) { trk[t].on = trk[t].marked = 0; trk[t].vol = 0x3FFF; }
int kh1_iop_rpc(u32 sid, u32 fno, const void *send, int ssize, void *recv, int rsize) {
    const s32 *w = send;
    int i;
    if (fno == 30)
        for (i = 0; i < ssize / 32 && w[i * 8] != -1; i++) memcpy(cmd[cmds++], w + i * 8, sizeof cmd[0]);
    if (fno == 0x2F) { cmd[cmds][0] = 0x2F; cmd[cmds++][1] = w[0]; }
    if (fno == 0x30) *(s32 *)recv = null_server ? 1 : trk[w[0]].on;
    return 0;
}
void kh1_iop_tick(void) {
    int i, t, m;
    for (i = 0; i < cmds; i++) {
        t = cmd[i][1] & 1;
        if (cmd[i][0] == 0xC) begin(t, cmd[i][3]);
        if (cmd[i][0] == 0xD) stop(t);
        if (cmd[i][0] == 0xE) { trk[t].vol = cmd[i][2]; if (!cmd[i][2]) stop(t); }
        if (cmd[i][0] == 0x2F) { if (trk[!t].on) trk[!t].marked = 1; else begin(t, trk[!t].vol); }
    }
    cmds = 0;
    for (t = 0; t < 2; t++) {
        if (!trk[t].on || ++trk[t].age % bar[trk[t].on]) continue;
        m = trk[t].marked;
        i = trk[t].vol;
        if (m) stop(t);
        else if (once[trk[t].on]) trk[t].on = 0;
        if (m) begin(!t, i);
    }
}
/* the rest snd.c names */
void (*kh1_iop_sif_put)(u8 *, const u8 *, u32);
u32 kh1_iop_insns;
int kh1_iop_load(const u8 *irx, u32 size) { return 0; }
u32 kh1_iop_timer_hz(void) { return 240; }
int kh1_cd_image_is_open(void) { return 1; }
int kh1_cd_image_search(const char *n, u32 *lsn, u32 *size) { *lsn = 0; *size = 4; return 1; }
int kh1_cd_image_read(u32 lsn, u32 n, void *buf) { return 1; }
void kh1_spu2_reset(void) {}
void kh1_spu2_mix(s16 *out, int frames) {}
int kh1_spu2_find_presets(const u8 *irx, u32 size) { return 0; }
void kh1_spu2_set_deferred(int on) {}
u32 kh1_spu2_log_room(void) { return 1 << 20; }
void kh1_spu2_tick_mark(void) {}
int kh1_spu2_apply_tick(void) { return 1; }

/* ---- the game's sound calls (sndctl.c, snd_rpc.c): commands go once a frame, 0x2F and 0x30 at once ---- */
void kh1_snd_rpc(unsigned num, void *send, int ssize, void *recv, int rsize);
int kh1_snd_start(void);
void kh1_snd_frame(void);
static s32 ee[256][8];
static int eeq, game, port_cmds; /* game: the script's own library runs (else the port sends) */
static void put(s32 c, s32 t, s32 a, s32 b) { ee[eeq][0] = c; ee[eeq][1] = t; ee[eeq][2] = a; ee[eeq++][3] = b; port_cmds += !game; }
static s32 call(unsigned num, s32 t) {
    static s32 b[0x800];
    b[0] = t;
    kh1_snd_rpc(num, b, sizeof b, b, sizeof b);
    return b[0];
}
static void flush(void) {
    if (!eeq) return;
    memset(ee[eeq], 0xFF, sizeof ee[0] * (256 - eeq));
    kh1_snd_rpc(30, ee, sizeof ee, 0, 0);
    eeq = 0;
}
void func_0011c7a8(s32 t, s32 v0, s32 v1, s32 time, s32 resume, s32 delay) { put(0xC, t, v0, v1); }
void func_0011c7d8(s32 t) { put(0xD, t, 0, 0); }

/* ---- what sceneskip.c names of the game and the port ---- */
s32 D_0037A378, D_002BBDE0, D_002C130C, D_004D9330, D_004D9340, D_0039A570, D_003A7980, D_003B4D90, D_003C21A0, D_002BC740;
volatile s32 D_002C1308;
u8 D_00389C90[0x4000], D_00629E70[0x400], D_0063D640[0x2100];
VmRec D_0038D170[3], D_0039A580[1], D_003A7990[1], D_003B4DA0[1];
void func_001caae0(void) {}
static unsigned long frame;
unsigned long kh1_host_frame(void) { return frame; }
int kh1_movie_skip(void) { return 0; }
int kh1_movie_skippable(void) { return 0; }
s32 func_0024d490(void) { return 1; }
unsigned int kh1_host_cd_reads;
u32 kh1_room_changes;
s32 kh1_room_last[5];
extern int kh1_skip_scenes, kh1_skip_guard, kh1_skip_music;
void kh1_sceneskip_pad_live(u8 *data, int live);
void kh1_sceneskip_choose(int skip);
extern volatile int kh1_scene_pause_ask;
static int live; /* the player's own pad: START opens the port's pause menu, which chooses "skip the scene" */

/* ---- the scripts and their VMs ---- */
#define I(op, a) ((s32)((op) << 24 | ((a) & 0xffffff)))
#define PUSH(a) I(9, a)
#define LIB(k) I(24, k)
#define END I(5, 0)
#define EQ I(1, 6)
#define JMP(a) I(2, a)
#define JZ(a) I(3, a)
#define VAR I(16, 2308)
#define SET I(17, 2308)
#define WAIT(n) PUSH(n), LIB(8)
#define LOAD(t, s) PUSH(t), PUSH(s), LIB(405), LIB(406), PUSH(t), PUSH(s), LIB(249), LIB(250) /* wave, then sequence */
#define ROOM LIB(700)  /* (stand-in) the script changes the room */
#define NEVER LIB(701) /* (stand-in) a wait for something that never comes */
static s32 var;
static int load_left, load_frames, loads;
static const s32 *next_room;
static void table(const s32 *s, const s32 *m);
static int step(void);

s32 func_001dca88(VmRec *vm) { return 2; }
static s32 lib(VmRec *vm, s32 k) {
    s32 t = vm->stk[vm->sp] - 1;
    switch (k) {
    case 8: vm->fl.x |= 4; vm->x2f4 = vm->stk[vm->sp--] * 2.0f; return 6;
    case 249: case 405: /* ask for a section's sequence / wave: read from the disc, then on the track */
        t = vm->stk[vm->sp - 1] - 1;
        load_left = load_frames + 1; /* (a transfer to the driver is never over in the frame that asks for it) */
        if (k == 249) { put(0x26, 1, t, 0); put(0xB, t, 0, 0); seq[t] = vm->stk[vm->sp]; loads++; }
        vm->sp -= 2;
        return 2;
    case 250: case 406: if (load_left > 0) { load_left--; kh1_host_cd_reads++; return 4; } return 2;
    case 251: put(0xC, t, 0, 0x2000); vm->sp--; return 2;
    case 427: put(0xE, vm->stk[vm->sp - 1] - 1, vm->stk[vm->sp], 0); vm->sp -= 2; return 2; /* (track, volume) */
    case 504: call(0x2F, t); vm->sp--; return 2;
    case 505: if (!call(0x30, t)) return 4; vm->sp--; return 2; /* event/sound.c func_001e8b50 */
    case 511: D_0037A378 |= 2; return 2;
    case 512: D_0037A378 &= ~2; return 2;
    case 700: kh1_room_changes++; D_0037A378 = 0; table(next_room, 0); step(); return 12; /* (the load runs its first lines) */
    case 701: return 4;
    }
    return 2;
}
s32 func_001dcad0(VmRec *vm, s32 k) {
    s32 r;
    game++;
    r = lib(vm, k);
    game--;
    return r;
}
static s32 op_calc(VmRec *v, s32 a) { v->sp--; v->stk[v->sp] = v->stk[v->sp] == v->stk[v->sp + 1]; return 2; }
static s32 op_jmp(VmRec *v, s32 a) { v->pc += a; return a < 0 ? 4 : 1; }
static s32 op_jz(VmRec *v, s32 a) { if (v->stk[v->sp--]) return 2; return op_jmp(v, a); }
static s32 op_end(VmRec *v, s32 a) { v->fl.x |= 8; return 4; }
static s32 op_push(VmRec *v, s32 a) { v->stk[++v->sp] = a; return 2; }
static s32 op_var(VmRec *v, s32 a) { v->stk[++v->sp] = var; return 2; }
static s32 op_set(VmRec *v, s32 a) { var = v->stk[v->sp--]; return 2; }
VmOpFn D_0037A198[33] = { [1] = op_calc, [2] = op_jmp, [3] = op_jz, [5] = op_end, [9] = op_push, [16] = op_var,
                          [17] = op_set, [24] = func_001dcad0 };

/* the Darkside's scene, about 2,900 frames, and its music VM: label 1 at 1, as on the disc */
static const s32 scene[] = { LIB(511), WAIT(10), PUSH(2), LIB(504), PUSH(1), SET, WAIT(1200), WAIT(200), LIB(409), WAIT(20), WAIT(20), LIB(512), END };
static const s32 music[] = { END, PUSH(1), JZ(38), VAR, PUSH(1), EQ, JZ(33), PUSH(2), LIB(505), LOAD(1, C), PUSH(1), LIB(504), WAIT(1), PUSH(1), LIB(505),
                             LOAD(2, D), PUSH(2), LIB(504), WAIT(1), PUSH(2), LIB(505), PUSH(0), SET, JMP(-38), END };
static const s32 none[] = { END, END };
/* a scene that never raises the variable: the music VM idles through it; the same with a timed wait in the loop */
static const s32 mute[] = { LIB(511), WAIT(1400), LIB(512), END };
static const s32 slow_poll[] = { END, VAR, JZ(2), JMP(4), WAIT(1), JMP(-5), PUSH(2), LIB(505), END };
/* a VM that has a section to wait for behind something that never comes */
static const s32 stuck[] = { END, NEVER, PUSH(2), LIB(505), END };
/* the shape of the Dive's other rooms: the scene's own script waits for the section */
static const s32 waiter[] = { LIB(511), WAIT(10), PUSH(2), LIB(504), WAIT(1), PUSH(2), LIB(505), WAIT(200), LIB(512), END };
/* ... for a track that was started (251), not asked for with 504: it plays at the driver's next tick */
static const s32 starter[] = { LIB(511), WAIT(60), PUSH(2), LIB(251), PUSH(2), LIB(505), WAIT(200), LIB(512), END };
/* a fade after the section was asked for: the hand-over takes the volume of its own time */
static const s32 fader[] = { LIB(511), WAIT(10), PUSH(2), LIB(504), WAIT(1), PUSH(1), PUSH(0x800), LIB(427), WAIT(1), PUSH(2), LIB(505), LIB(512), END };
/* asked for in one room, waited for in the next one's part of the scene */
static const s32 room1[] = { LIB(511), WAIT(400), PUSH(2), LIB(504), WAIT(1), ROOM, END };
static const s32 room2[] = { LIB(511), WAIT(1), PUSH(2), LIB(505), WAIT(400), LIB(512), END };

static s8 code[2][64 * 4];
static void load_vm(int i, const s32 *w, int pc) {
    int n, k;
    for (n = 0; n < 64; n++)
        for (k = 0; k < 4; k++) code[i][n * 4 + k] = (s8)(w[n] >> (k * 8));
    memset(&D_0038D170[i], 0, sizeof D_0038D170[i]);
    D_0038D170[i].code = code[i];
    D_0038D170[i].sp = -1;
    D_0038D170[i].pc = pc;
    D_0038D170[i].n = 1;
    D_0038D170[i].rsp = 7;
}
static const s32 *padded(const s32 *w) { /* (to 64 words: load_vm copies that many) */
    static s32 b[2][64];
    static int k;
    int n;
    k = !k;
    for (n = 0; n < 64; n++) b[k][n] = END;
    for (n = 0; n < 64 && (n < 1 || w[n] != END); n++) b[k][n] = w[n];
    return b[k];
}
static void table(const s32 *s, const s32 *m) {
    D_0039A570 = m ? 2 : 1;
    load_vm(0, padded(s), 0);
    if (m) load_vm(1, padded(m), 1);
}
/* one frame of the table (script_vm.c func_001c1f80); 0 when VM 0's program is over: the others go with it */
static int step(void) {
    float t = D_0037A378 & 1 ? 128.0f : 1.0f; /* D_002BBDFC (display.c) */
    int i, n, r;
    for (i = 0; i < D_0039A570; i++) {
        VmRec *vm = &D_0038D170[i];
        if (vm->fl.x & 8) { if (i) continue; return 0; }
        if (vm->fl.x & 4) {
            vm->x2f4 -= t;
            if (vm->x2f4 > 0.0f) continue;
            vm->fl.x &= ~4;
        }
        for (n = 0; n < 200; n++) {
            const u8 *c = (const u8 *)vm->code + vm->pc * 4;
            r = D_0037A198[c[3]](vm, c[0] | c[1] << 8 | (s8)c[2] << 16);
            if (r & 2) vm->pc++;
            if (r & 8) return 1; /* another table */
            if (r & 4) break;
        }
    }
    return 1;
}

static int fails, checks;
static void check(int ok, const char *what) {
    checks++;
    if (!ok) { fails++; fprintf(stderr, "skipmusic_test: FAIL %s\n", what); }
}
static int ev_over, over_playing; /* the frame the event ended at (512 passed), and whether a section played then */
static int start_load; /* the frames a load had to go at the START */
/* the event from its start, START at frame `at` (0: none), then `after` frames of the field */
static void play(const s32 *s, const s32 *m, int at, int vol, int after) {
    int i, alive = 1, left = after, in = 0;
    u8 d[8];
    memset(trk, 0, sizeof trk);
    cmds = eeq = loads = load_left = var = 0;
    D_0037A378 = 0;
    D_002BBDE0 = 3;
    seq[0] = A;
    seq[1] = B;
    put(0xD, 0, 0, 0); put(0xD, 1, 0, 0); put(0xC, 0, 0, vol); /* the music before the scene */
    flush();
    for (i = 0; i < 40; i++) kh1_snd_frame();
    port_cmds = 0;
    table(s, m);
    ev_over = -1;
    for (i = 1; i < 6000 && left > 0; i++) {
        memset(d, 0xff, sizeof d);
        if (i == at) { d[0] &= ~0x08; start_load = load_left; }
        frame++;
        kh1_sceneskip_pad_live(d, live);
        if (kh1_scene_pause_ask) kh1_sceneskip_choose(1);
        if (alive) alive = step();
        else left--;
        if (D_0037A378 & 2) in = 1;
        else if (in && ev_over < 0 && (!m || !alive || D_0039A570)) ev_over = i;
        flush();
        kh1_snd_frame();
        if (ev_over == i) over_playing = trk[0].on || trk[1].on;
    }
}
static int fight(int vol) { return trk[1].on == D && trk[1].vol == vol && !trk[0].on; }

int main(void) {
    static const int when[] = { 3, 12, 25, 60, 420, 700, 900, 1500, 2400 }; /* before the ask, after it, in B, in C, in D */
    static const int vols[] = { 0x3000, 0x1800 };
    char what[240];
    int i, v, n, plain;
    kh1_snd_start();
    kh1_skip_scenes = 1;
    check(kh1_skip_music == 1, "skipmusic on by default");
    play(scene, music, 0, 0x3000, 2000);
    n = ev_over;
    snprintf(what, sizeof what, "played in full: the driver's own hand-overs, the port sends nothing (%d commands, %d loads, "
             "section %d at %x, %d frames)", port_cmds, loads, trk[1].on, trk[1].vol, n);
    check(fight(0x3000) && loads == 2 && !port_cmds && n > 2800, what);
    for (v = 0; v < 2; v++)
        for (i = 0; i < 9; i++) {
            play(scene, music, when[i], vols[v], 2000);
            snprintf(what, sizeof what, "START at frame %d, volume %x: the fight's music plays on (sections %d at %x and %d "
                     "at %x; %d loaded)", when[i], vols[v], trk[0].on, trk[0].vol, trk[1].on, trk[1].vol, loads);
            check(fight(vols[v]) && loads == 2, what);
            snprintf(what, sizeof what, "START at frame %d: the skip is still quick (%d frames)", when[i], ev_over - when[i]);
            check(ev_over > 0 && ev_over - when[i] <= 60, what);
        }
    live = 1;
    play(scene, music, 38, 0x3000, 2000);
    snprintf(what, sizeof what, "the pause menu's \"skip the scene\": the fight's music plays on (%d loaded, over at %d)", loads,
             ev_over);
    check(fight(0x3000) && loads == 2 && ev_over < 120, what);
    live = 0;
    load_frames = 45; /* a slow card.  38 is before the first section, 330 and 360 are inside C's load, 690 and 730 inside
                         D's: the wait before that load has passed before the START */
    for (i = 0; i < 5; i++) {
        static const int slow[] = { 38, 330, 360, 690, 730 };
        play(scene, music, slow[i], 0x3000, 2000);
        snprintf(what, sizeof what, "a slow card, START at %d (%d frames of a load to go): the fight's music plays on (%d loaded, "
                 "%d frames of skip run)", slow[i], start_load, loads, ev_over - slow[i]);
        check(fight(0x3000) && loads == 2 && ev_over > 0 && ev_over - slow[i] <= 260 && (start_load > 5) == (i > 0), what);
    }
    load_frames = 0;
    play(mute, music, 38, 0x3000, 200);
    plain = ev_over;
    play(mute, slow_poll, 38, 0x3000, 200);
    i = ev_over;
    play(mute, none, 38, 0x3000, 200);
    snprintf(what, sizeof what, "a music script that idles holds nothing (the event over at %d, with a wait in its loop %d, "
             "without one %d)", plain, i, ev_over);
    check(plain == ev_over && i == ev_over && !port_cmds && trk[0].on == A, what);
    play(mute, stuck, 38, 0x3000, 200);
    snprintf(what, sizeof what, "a script that waits for ever before its section: lifted by the guard, the event ends (%d)", ev_over);
    check(ev_over > 38 + 100 && ev_over < 38 + 200, what);
    kh1_skip_guard = 0;
    play(mute, stuck, 38, 0x3000, 200);
    snprintf(what, sizeof what, "with no guard to lift it nothing is held (%d)", ev_over);
    check(ev_over > 0 && ev_over < 38 + 60, what);
    kh1_skip_guard = 1;
    play(waiter, 0, 20, 0x3000, 2000);
    snprintf(what, sizeof what, "a scene that waits itself: over in %d frames, its section plays", ev_over - 20);
    check(ev_over - 20 <= 30 && !trk[0].on && over_playing, what);
    play(starter, 0, 20, 0x3000, 200);
    snprintf(what, sizeof what, "a wait for a track that was started, not asked for: nothing sent (%d commands), the other track "
             "plays on (%d), %x", port_cmds, trk[0].on, trk[1].vol);
    check(!port_cmds && trk[0].on == A && trk[1].on == B && trk[1].vol == 0x2000, what);
    play(fader, 0, 20, 0x3000, 200);
    snprintf(what, sizeof what, "a fade after the section was asked for: it starts at that volume (%x)", trk[1].vol);
    check(port_cmds == 2 && trk[1].on == B && trk[1].vol == 0x800 && !trk[0].on, what);
    next_room = room2;
    play(room1, 0, 20, 0x3000, 200);
    snprintf(what, sizeof what, "asked for in one room, waited for in the next: the skip that goes on there starts it (%d "
             "commands, over at %d)", port_cmds, ev_over);
    check(port_cmds == 2 && trk[1].on == B && !trk[0].on && ev_over < 60, what);
    deaf = 1; /* a driver that starts nothing: the guard lifts the skip run and nothing holds the event's end */
    play(scene, music, 38, 0x3000, 200);
    snprintf(what, sizeof what, "a section that never starts: lifted, the event ends (at %d)", ev_over);
    check(ev_over > 0 && ev_over < 38 + 1700, what);
    deaf = 0;
    null_server = 1;
    play(scene, music, 38, 0x3000, 200);
    snprintf(what, sizeof what, "no driver (every wait answered at once): nothing sent (%d), nothing held (%d)", port_cmds, ev_over);
    check(!port_cmds && loads == 2 && ev_over - 38 <= 60, what);
    null_server = 0;
    play(scene, none, 38, 0x3000, 200);
    plain = ev_over;
    kh1_skip_music = 0;
    play(scene, none, 38, 0x3000, 200);
    check(plain == ev_over, "a scene without a music script: skipped as before");
    play(scene, music, 38, 0x3000, 2000);
    snprintf(what, sizeof what, "skipmusic=0: as before, the fight goes silent (sections %d and %d, %d loaded, %d commands)", trk[0].on,
             trk[1].on, loads, port_cmds);
    check(!trk[0].on && !trk[1].on && loads == 0 && !port_cmds && plain == ev_over, what);
    printf("skipmusic_test: %d of %d checks passed\n", checks - fails, checks);
    return fails != 0;
}
