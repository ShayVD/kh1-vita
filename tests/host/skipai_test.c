/* An enemy that a skipped scene hands back to its own script (issue 565: host/port/sceneskip.c's skipai=;
 * docs/skip-run-stalls.md "The first blow after a skipped scene").  sceneskip.c as it is, over stand-ins for the script VMs
 * (script_vm.c's func_001c1f80), the queue of their messages to the objects (func_001c4640, func_00133a88), the objects and
 * the length of a frame, in the order the game runs them: the pad, the scripts, the messages, the objects, the field's copy of
 * the skip bit (D_002BC740), and the length of the next frame from that copy (display.c: 128 vblanks in a skip run).
 * The enemies' own script is the first Darkside's: from the hand-back it waits 384 vblanks and strikes.
 *   gcc -std=gnu89 -O1 -w -DKH1_HOST -Iinclude -Ihost/include -o skipai_test tests/host/skipai_test.c host/port/sceneskip.c
 * Not part of the PS2 build. */
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "data/types/vm_rec.h"
#include "vm/script_vm.h"

/* ---- what sceneskip.c names of the game and the port ---- */
s32 D_0037A378, D_002BBDE0, D_002C130C, D_004D9330, D_004D9340, D_0039A570, D_003A7980, D_003B4D90, D_003C21A0, D_002BC740;
volatile s32 D_002C1308;
u8 D_00389C90[0x4000], D_00629E70[0x400];
VmRec D_0038D170[6], D_0039A580[1], D_003A7990[1], D_003B4DA0[1];
VmMsg D_006257E0[256];
s32 D_006277E0, D_006277E4;
void func_001caae0(void) {}
static unsigned long frame;
unsigned long kh1_host_frame(void) { return frame; }
int kh1_movie_skip(void) { return 0; }
int kh1_movie_skippable(void) { return 0; }
s32 func_0024d490(void) { return 1; }
unsigned int kh1_host_cd_reads;
u32 kh1_room_changes;
s32 kh1_room_last[5];
extern int kh1_skip_scenes, kh1_skip_guard, kh1_skip_ai;
void kh1_sceneskip_pad_live(u8 *data, int live);
static f32 dt; /* D_002BBDFC: the frame's length in vblanks */

/* ---- the objects ---- */
enum { SORA, BOSS, HEARTLESS, PERSON, FRIEND, OBJS };
typedef struct {
    u32 x0;
    s32 id;
    u8 pad8[0x144 - 8];
    u8 pad148[0x370 - 0x144];
    u64 flags;     /* +0x370: bit 48, a script of its own */
    u8 pad378[0x408 - 0x378];
    void *react;   /* +0x408: func_00139cb8 for those of the enemies' update */
    u8 pad410[0x440 - 0x410];
    u64 x440;      /* bit 32: a scene's script holds it */
    int gone, blow; /* (stand-in) removed; the frame of its first blow */
    f32 clock;
} Obj;
static Obj obj[OBJS];
#define HELD(o) ((int)((o)->x440 >> 32) & 1)
s32 func_00139cb8(void *o, void *m) { return 0; }
/* by its id, or by its number with 0xb in the id's third byte (actor.c) */
void *func_00123488(s32 id) {
    int i;
    for (i = 0; i < OBJS; i++)
        if (!obj[i].gone && (obj[i].id == id || (0xb0000 | i) == id)) return &obj[i];
    return 0;
}
static int no_room; /* the message queue takes nothing */
s32 func_001c4640(VmMsg *m) {
    if (no_room || (D_006277E4 + 1) % 256 == D_006277E0) return -1;
    if (!func_00123488(m->x) && m->type != 40) return 0;
    D_006257E0[D_006277E4] = *m;
    D_006277E4 = (D_006277E4 + 1) % 256;
    return 0;
}
static char seen[4096]; /* the messages the objects got: "type.object " */
static int overrun; /* the queue's end was not a place in the queue */
static void messages(void) { /* objcmd.nostrict.c func_00133a88 */
    int n = 0;
    for (; D_006277E0 != D_006277E4; D_006277E0 = (D_006277E0 + 1) % 256) {
        VmMsg *m = &D_006257E0[D_006277E0];
        Obj *o = func_00123488(m->x);
        int i;
        if (++n > 256) { overrun = 1; D_006277E0 = D_006277E4 = 0; return; }
        if (strlen(seen) < sizeof seen - 16) sprintf(seen + strlen(seen), "%d.%d ", m->type, o ? (int)(o - obj) : -1);
        if (m->type == 13 && o) o->x440 &= ~(1ULL << 32);
        if (m->type == 14 && o) o->x440 |= 1ULL << 32;
        if (m->type == 40) /* actor.nostrict.c func_00124a28: the enemies that are not held go */
            for (i = 0; i < OBJS; i++)
                if (i != SORA && i != FRIEND && (obj[i].flags >> 48 & 1) && !HELD(&obj[i])) obj[i].gone = 1;
    }
}
static void objects(void) {
    int i;
    for (i = 0; i < OBJS; i++) {
        Obj *o = &obj[i];
        if (o->gone || HELD(o) || !(o->flags >> 48 & 1)) continue; /* objreact.c func_0013a0f0 */
        o->clock += dt;
        if (!o->blow && o->clock > 384.0f) o->blow = (int)frame;
    }
}
static void room_objects(void) {
    int i;
    memset(obj, 0, sizeof obj);
    for (i = 0; i < OBJS; i++) obj[i].id = 0x30000 + i;
    obj[SORA].id = 0;
    for (i = BOSS; i <= HEARTLESS; i++) obj[i].react = (void *)func_00139cb8;
    obj[PERSON].react = (void *)func_00139cb8; /* (the same update, no script of its own; a friend has one, and another update) */
    for (i = 0; i < OBJS; i++)
        if (i != PERSON && i != SORA) obj[i].flags = 1ULL << 48;
}

/* ---- the scripts and their VMs ---- */
typedef s32 (*VmOpFn)(VmRec *, s32);
#define I(op, a) ((s32)((op) << 24 | ((a) & 0xffffff)))
#define PUSH(a) I(9, a)
#define LIB(k) I(24, k)
#define END I(5, 0)
#define WAIT(n) PUSH(n), LIB(8)
#define HOLD(k) PUSH(k), LIB(378)
#define BACK(k) PUSH(k), LIB(377)
#define BEGIN LIB(511)
#define OVER LIB(512)
#define ROOM LIB(700)     /* (stand-in) the script changes the room */
#define STRUCK LIB(701)   /* (stand-in) a wait for the boss's first blow */
#define LEAVES LIB(702)   /* (stand-in) the boss is removed */
#define RENAME LIB(703)   /* (stand-in) the boss's VM bound to it by its other id (library 10) */
#define PLACE LIB(704)    /* (stand-in) message 3 to the person, 4 to the boss: the scene moves them */
#define SINCE LIB(705)    /* (stand-in) the frame of the scene's last hand-back */
#define OWN LIB(706)      /* (stand-in) the boss's own VM runs its label */
#define OWNEND LIB(707)   /* (stand-in) a wait for that label's end */
static const s32 *next_room;
static int asked, struck;
static void table(const s32 *s);
static int step(void);
static void send(int type, s32 id) {
    VmMsg m;
    memset(&m, 0, sizeof m);
    m.type = type;
    m.x = id;
    func_001c4640(&m);
}
s32 func_001dca88(VmRec *vm) { return 2; }
s32 func_001dcad0(VmRec *vm, s32 k) {
    s32 i;
    switch (k) {
    case 8: vm->fl.x |= 4; vm->x2f4 = vm->stk[vm->sp--]; return 6;
    case 54: send(13, vm->x0); return 2;                                                       /* vm_ent.c */
    case 55: send(14, vm->x0); return 2;
    case 377: send(13, D_0038D170[vm->stk[vm->sp--]].x0); return 2;
    case 378: send(14, D_0038D170[vm->stk[vm->sp--]].x0); return 2;
    case 150: case 151: for (i = 0; i < D_0039A570; i++) send(k == 150 ? 13 : 14, D_0038D170[i].x0); return 2; /* vm_lib.c */
    case 346: case 347: for (i = BOSS; i <= HEARTLESS; i++) send(k == 346 ? 13 : 14, obj[i].id); return 2;
    case 470: case 471: send(40, 0); return 2;
    case 511: D_0037A378 |= 2; return 2;
    case 512: D_0037A378 &= ~2; return 2;
    case 700: /* script_vm.c func_001c2ec8: the queue is emptied, the load runs the new script's first lines */
        kh1_room_changes++;
        D_0037A378 = D_006277E0 = D_006277E4 = 0;
        room_objects();
        obj[BOSS].x440 = 1ULL << 32; /* (the room's own set-up holds it) */
        table(next_room);
        step();
        return 12;
    case 701: return obj[BOSS].blow ? 2 : 4;
    case 702: obj[BOSS].gone = 1; return 2;
    case 703: D_0038D170[1].x0 = 0xb0000 | BOSS; return 2;
    case 704: send(3, obj[PERSON].id); send(4, obj[BOSS].id); return 2;
    case 705: asked = (int)frame; return 2;
    case 706: D_0038D170[1].fl.x &= ~8; D_0038D170[1].pc = 0; D_0038D170[1].sp = -1; return 2;
    case 707: return D_0038D170[1].fl.x & 8 ? 2 : 4;
    }
    return 2;
}
static s32 op_end(VmRec *v, s32 a) { v->fl.x |= 8; return 4; }
static s32 op_push(VmRec *v, s32 a) { v->stk[++v->sp] = a; return 2; }
VmOpFn D_0037A198[33] = { [5] = op_end, [9] = op_push, [24] = func_001dcad0 };

/* the scene's VM is 0; VM 1 is the boss's, 2 the Heartless's, 3 Sora's, 4 the person's, 5 the friend's.  The first Darkside's scene: the boss and then Sora are
 * handed back, each with the frame a wait for its VM takes, and the scene is over */
#define DARKSIDE BEGIN, LIB(151), PLACE, WAIT(600), WAIT(700), WAIT(20)
static const s32 darkside[] = { DARKSIDE, BACK(1), SINCE, WAIT(1), BACK(3), WAIT(1), OVER, END };
/* ... all at once, before the scene's end; right after it; a frame after it; by the libraries of the enemies */
static const s32 all_before[] = { DARKSIDE, LIB(150), SINCE, WAIT(30), OVER, END };
static const s32 all_after[] = { DARKSIDE, OVER, LIB(150), SINCE, END };
static const s32 frame_after[] = { DARKSIDE, OVER, WAIT(1), LIB(150), SINCE, END };
static const s32 enemies[] = { BEGIN, LIB(347), WAIT(900), LIB(346), SINCE, WAIT(1), OVER, END };
/* by the boss's own VM, as the disc's scene does it (library 54, world 0 room 4 script 5, VM 5 label 16) */
static const s32 by_own[] = { DARKSIDE, OWN, SINCE, OWNEND, BACK(3), WAIT(1), OVER, END };
static const s32 own_back[] = { LIB(54), END };
/* handed back and held again: the scene leaves the boss held */
static const s32 again[] = { DARKSIDE, BACK(1), WAIT(1), HOLD(1), WAIT(1), OVER, END };
static const s32 again_all[] = { DARKSIDE, LIB(150), WAIT(1), LIB(151), WAIT(1), OVER, END };
static const s32 again_enemies[] = { DARKSIDE, BACK(1), WAIT(1), LIB(347), WAIT(1), OVER, END };
static const s32 again_own[] = { DARKSIDE, OWN, OWNEND, WAIT(1), OVER, END };
static const s32 own_both[] = { LIB(54), WAIT(1), LIB(55), END };
static const s32 by_name[] = { DARKSIDE, BACK(1), WAIT(1), RENAME, HOLD(1), WAIT(1), OVER, END };
/* handed back twice; the other enemy held after it */
static const s32 twice[] = { DARKSIDE, BACK(1), WAIT(1), BACK(1), WAIT(1), OVER, END };
static const s32 other[] = { DARKSIDE, BACK(1), WAIT(1), HOLD(2), WAIT(1), OVER, END };
/* it waits for what the boss's own script does */
static const s32 waits[] = { DARKSIDE, BACK(1), SINCE, STRUCK, OVER, END };
/* it clears the field after the hand-back; it removes the boss after it */
static const s32 clears[] = { DARKSIDE, HOLD(2), BACK(1), WAIT(1), LIB(471), WAIT(1), OVER, END };
static const s32 clears_470[] = { DARKSIDE, HOLD(2), BACK(1), WAIT(1), LIB(470), WAIT(1), OVER, END };
static const s32 leaves[] = { DARKSIDE, BACK(1), WAIT(1), LEAVES, WAIT(1), OVER, END };
/* it goes on in another room, whose set-up holds that room's boss */
static const s32 room1[] = { DARKSIDE, BACK(1), WAIT(1), ROOM, END };
static const s32 room2[] = { BEGIN, WAIT(600), OVER, END };
static const s32 no_scene[] = { WAIT(5), END };

static s8 code[6][64 * 4];
static void load_vm(int i, const s32 *w, s32 id) {
    int n, k, end = 0;
    for (n = 0; n < 64; n++) {
        s32 x = end ? END : w[n];
        if (x == END) end = 1;
        for (k = 0; k < 4; k++) code[i][n * 4 + k] = (s8)(x >> (k * 8));
    }
    memset(&D_0038D170[i], 0, sizeof D_0038D170[i]);
    D_0038D170[i].code = code[i];
    D_0038D170[i].sp = -1;
    D_0038D170[i].n = 1;
    D_0038D170[i].rsp = 7;
    D_0038D170[i].x0 = id;
}
static const s32 *boss_vm; /* the label of the boss's own VM, which OWN starts (0: it has none) */
static void table(const s32 *s) {
    static const s32 idle[] = { END };
    D_0039A570 = 6;
    load_vm(0, s, 0x7fff0000); /* (no object) */
    load_vm(1, boss_vm ? boss_vm : idle, obj[BOSS].id);
    if (boss_vm) D_0038D170[1].fl.x |= 8;
    load_vm(2, idle, obj[HEARTLESS].id);
    load_vm(3, idle, obj[SORA].id);
    load_vm(4, idle, obj[PERSON].id);
    load_vm(5, idle, obj[FRIEND].id);
}
/* one frame of the table; 0 when VM 0's program is over */
static int step(void) {
    int i, n, r;
    for (i = 0; i < D_0039A570; i++) {
        VmRec *vm = &D_0038D170[i];
        if (vm->fl.x & 8) { if (i) continue; return 0; }
        if (vm->fl.x & 4) {
            vm->x2f4 -= dt;
            if (vm->x2f4 > 0.0f) continue;
            vm->fl.x &= ~4;
        }
        for (n = 0; n < 200; n++) {
            const u8 *c = (const u8 *)vm->code + vm->pc * 4;
            r = D_0037A198[c[3]](vm, c[0] | c[1] << 8 | (s8)c[2] << 16);
            if (r & 2) vm->pc++;
            if (r & 8) return 1;
            if (r & 4) break;
        }
    }
    return 1;
}

static int fails, checks;
static void check(int ok, const char *what) {
    checks++;
    if (!ok) { fails++; fprintf(stderr, "skipai_test: FAIL %s\n", what); }
}
static int over, sora_back; /* the frame the event was over at, and the one Sora was let go at */
static int full;            /* the queue takes nothing for so many frames after the event */
static int queue_at = 250;  /* the queue's place at the scene's start (it wraps in the scene) */
/* the scene from its start with START at frame `at` (0: none), and 900 frames after its script's end */
static void play(const s32 *s, int at) {
    int i, k, held, alive = 1, left = 900, in = 0;
    unsigned long f0 = frame;
    u8 d[8];
    D_0037A378 = D_002BC740 = 0;
    D_002BBDE0 = 3;
    D_006277E0 = D_006277E4 = queue_at;
    dt = 1.0f;
    over = sora_back = asked = 0;
    seen[0] = 0;
    room_objects();
    table(s);
    for (i = 1; i < 6000 && left > 0; i++) {
        memset(d, 0xff, sizeof d);
        if (i == at) d[0] &= ~0x08;
        frame++;
        no_room = over && i <= over + full;
        kh1_sceneskip_pad_live(d, 0);
        if (alive) alive = step();
        else left--;
        if (D_0037A378 & 2) in = 1;
        else if (in && !over) over = i;
        held = HELD(&obj[SORA]);
        messages();
        if (held && !HELD(&obj[SORA])) sora_back = i;
        objects();
        D_002BC740 = D_0037A378 & 1; /* fieldtask */
        dt = D_002BC740 == 1 ? 128.0f : 1.0f;
    }
    asked -= f0;
    for (k = 0; k < OBJS; k++) if (obj[k].blow) obj[k].blow -= f0;
}

int main(void) {
    static const int when[] = { 3, 60, 400, 700, 1290, 1318 }; /* (the last: in the scene's last wait before the hand-back) */
    static const struct { const s32 *s; const char *what; int two; const s32 *vm; } backs[] = {
        { darkside, "the boss handed back, then Sora, then the end" }, { all_before, "all at once 30 vblanks before the end" },
        { all_after, "all right after the end" }, { frame_after, "all a frame after the end" }, { enemies, "every enemy", 1 },
        { by_own, "the boss by its own VM", 0, own_back } };
    char what[300], was[sizeof seen];
    int i, k, n, end, played, sora;
    kh1_skip_scenes = 1;
    check(kh1_skip_ai == 1, "skipai on by default");
    for (k = 0; k < 6; k++) {
        boss_vm = backs[k].vm;
        play(backs[k].s, 0);
        played = obj[BOSS].blow - over;
        end = over;
        snprintf(what, sizeof what, "%s, played in full: the first blow 384 vblanks after the hand-back (%d; %d after the "
                 "event)", backs[k].what, obj[BOSS].blow - asked, played);
        check(obj[BOSS].blow - asked == 384 && played >= 350, what);
        for (i = 0; i < 6; i++) {
            int at = when[i] < end - 3 ? when[i] : end - 8 + i; /* (a shorter scene: in its last frames) */
            play(backs[k].s, at);
            snprintf(what, sizeof what, "%s, START at %d (over at %d): the first blow as late as in the played scene (%d "
                     "frames after the event, %d there)", backs[k].what, at, over, obj[BOSS].blow - over, played);
            check(over > at && over < at + 60 && obj[BOSS].blow - over >= played && obj[BOSS].blow - over <= played + 40, what);
            if (backs[k].two) check(obj[HEARTLESS].blow == obj[BOSS].blow, "both enemies at once");
        }
    }
    boss_vm = 0;
    /* START in each frame from ten before the hand-back to the end.  In the hand-back's own frame only the skip bit says that
     * the next frame is a long one.  After it the boss runs on its own (docs: "What it does not cover"): the skip run's frames
     * count for it, so it strikes sooner than in the played scene, but never at once */
    play(darkside, 0);
    n = asked;
    end = over;
    played = obj[BOSS].blow - over;
    for (i = n - 10; i <= end; i++) {
        play(darkside, i);
        k = obj[BOSS].blow - over;
        snprintf(what, sizeof what, "START %d frames after the hand-back: the first blow %d frames after the event, %d played", i - n,
                 k, played);
        check(i <= n ? k >= played && k <= played + 40 : k >= 100 && k <= played + 40, what);
    }
    kh1_skip_ai = 0;
    play(darkside, 60);
    n = over;
    sora = sora_back;
    strcpy(was, seen);
    snprintf(what, sizeof what, "skipai=0: the blow lands at once, as before (%d frames after the event)", obj[BOSS].blow - over);
    check(obj[BOSS].blow - over >= 0 && obj[BOSS].blow - over <= 2, what);
    kh1_skip_ai = 1;
    play(darkside, 60);
    snprintf(what, sizeof what, "the scene is as long as before (%d, %d), Sora let go at the same frame (%d, %d)", over, n, sora_back,
             sora);
    check(over == n && sora_back == sora && sora > 0, what);
    kh1_skip_ai = 0;
    play(all_before, 60);
    strcpy(was, seen);
    kh1_skip_ai = 1;
    play(all_before, 60);
    snprintf(what, sizeof what, "the other messages in their order, the enemies' hand-backs last (%s; as before %s)", seen, was);
    check(strstr(was, "3.3 4.1 13.1 13.2 13.0 13.3 13.4 ") && strstr(seen, "3.3 4.1 13.0 13.3 13.4 13.") &&
          strstr(seen, "13.1") && strstr(seen, "13.2") && strlen(seen) == strlen(was), what);
    for (queue_at = 236; queue_at < 256; queue_at++) { /* the queue's end falls inside every one of the calls in turn */
        play(all_before, 0);
        played = obj[BOSS].blow - over;
        play(all_before, 60);
        snprintf(what, sizeof what, "the queue from place %d: the same messages in the same order (%s), the blow in time (%d, %d)",
                 queue_at, seen, obj[BOSS].blow - over, played);
        check(strstr(seen, "3.3 4.1 13.0 13.3 13.4 13.") && strstr(seen, "13.1") && strstr(seen, "13.2") &&
              strlen(seen) == strlen(was) && obj[BOSS].blow - over >= played && obj[BOSS].blow - over <= played + 40, what);
    }
    queue_at = 250;
    play(again, 60);
    check(HELD(&obj[BOSS]) && !obj[BOSS].blow, "handed back and held again: held after the scene");
    play(again_enemies, 60);
    check(over && HELD(&obj[BOSS]) && !obj[BOSS].blow, "held again with every enemy: held after the scene");
    boss_vm = own_both;
    play(again_own, 60);
    check(over && HELD(&obj[BOSS]) && !obj[BOSS].blow, "handed back and held again by its own VM: held after the scene");
    boss_vm = 0;
    play(again_all, 60);
    check(HELD(&obj[BOSS]) && HELD(&obj[HEARTLESS]) && !obj[BOSS].blow, "all handed back and held again: held after the scene");
    play(by_name, 60);
    check(HELD(&obj[BOSS]) && !obj[BOSS].blow, "held again under its other id: held after the scene");
    play(twice, 60);
    check(strstr(seen, "13.1") && !strstr(strstr(seen, "13.1") + 4, "13.1"), "handed back twice: one message after the scene");
    play(other, 0);
    n = obj[BOSS].blow - over;
    play(other, 60);
    check(obj[BOSS].blow - over >= n && HELD(&obj[HEARTLESS]), "another enemy held after it: that one stays, this one goes");
    play(waits, 0);
    n = over - asked;
    play(waits, 60);
    snprintf(what, sizeof what, "a scene that waits for the enemy's own script: lifted by the guard, the event ends (%d frames "
             "after the hand-back, played %d)", over - asked, n);
    check(over && over - asked >= 384 && over - asked < 384 + 140, what);
    play(clears, 0);
    check(obj[BOSS].gone && !obj[HEARTLESS].gone, "played: the field is cleared of the enemy that was handed back");
    play(clears, 60);
    check(obj[BOSS].gone && !obj[HEARTLESS].gone, "skipped: the field is cleared of it too");
    play(clears_470, 60);
    check(obj[BOSS].gone && !obj[HEARTLESS].gone, "skipped, by library 470: the field is cleared of it too");
    play(leaves, 60);
    check(over && obj[BOSS].gone && !strstr(seen, "13.1"), "removed before its hand-back: nothing sent");
    next_room = room2;
    play(room1, 60);
    snprintf(what, sizeof what, "handed back, then another room: that room's boss stays held (%s)", seen);
    check(over && HELD(&obj[BOSS]) && !strstr(seen, "13.1"), what);
    full = 20;
    play(darkside, 60);
    snprintf(what, sizeof what, "a full queue: sent when there is room (%d)", obj[BOSS].blow - over);
    check(obj[BOSS].blow - over >= 384 + 20 && obj[BOSS].blow - over <= 384 + 25, what);
    full = 0;
    kh1_skip_guard = 0;
    play(waits, 60);
    snprintf(what, sizeof what, "with no guard to lift the skip run nothing is kept (over %d after the hand-back)", over - asked);
    check(over && over - asked < 10, what);
    kh1_skip_guard = 1;
    play(no_scene, 0);
    check(!strstr(seen, "13."), "nothing left over for the next room");
    check(!overrun, "the queue's end is always a place in the queue");
    printf("skipai_test: %d of %d checks passed\n", checks - fails, checks);
    return fails != 0;
}
