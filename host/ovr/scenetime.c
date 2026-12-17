/* Event scenes in time when pictures are late (config.txt's scenetime=1, the default; host KH1_HOST_SCENETIME;
 * docs/game-time.md "Event scenes").  Overrides of the script VM's two per-step drivers, script_vm.c's
 * func_001c1f80 (the room's script) and func_001c3408 (the second script set), through host/ovr/overrides.tsv.
 *
 * gametime=1 gives a late step the vblanks it took, and the game scales the step by them (D_002BBDFC, 3 to 5 where
 * the PS2 always had 2 in a 30 pictures/s room).  The engine's movement, animation and camera follow that.  The
 * script VM does not: its drivers run each VM once a step, so
 *   - a timed wait ends at the first step after its time, and what ran over is lost.  A wait of 2 vblanks takes a
 *     whole step of 4; a script made of short waits (a voice clip's own wait is 4) runs at the picture rate, not
 *     the clock's, and falls behind its voices and music;
 *   - the scripted moves are stepped (int)(D_002BBDFC / 2) times a step (vm_lib.c func_001dcea8): 1 for a step of
 *     3, 2 for 5, so they lose a third or a fifth of their speed;
 *   - the colour and fade tweens count steps (vm_lib.c func_001cebe8 / func_001cff28 / func_001cfff8).
 * And the vblanks of a stall over the cap (gametimecap, the game's own clamp of 5) are dropped, so a hitch inside a
 * scene (a texture's first upload, a shader's first use) moves the whole script later against a voice that plays on.
 *
 * Here, while an event runs (D_0037A378 bit 1, not its skip run), the script steps at the room's own rate whatever
 * the pictures do.  A driver's call stands for the vblanks since its last call; for every D_002BBE0C + 1 of them (2
 * in a 30 pictures/s room: the PS2's step) the script gets one pass with D_002BBDFC set to that step's time, the
 * remainder carried to the next call.  The first pass is the game's driver.  The others are catch-up passes, made
 * here: the moves and tweens step, the timed waits count down, and a VM whose wait ends runs on until it yields.  A
 * VM that is not in a timed wait is left for the next step's driver: it waits on the engine (a move's end, a load,
 * a one-step yield), and the engine has not run in between.  The driver's own start of a step (the messages from
 * the game, the reaction table's reset, the camera tweens' tasks) is not repeated.
 *
 * The vblanks over the cap are not dropped for the script: it is given them as passes, at most MAX_PASSES a step,
 * what is left owed to the next steps (at most MAX_DEBT vblanks).  The scene's music and voices play on through a
 * hitch, and the script is what starts the next line and the next cut.  A stall with a disc read in it is a load
 * and is dropped as before (nothing to keep in time with; the PS2's loads were clamped the same way), as is one
 * longer than MAX_DEBT.  The engine's own step stays clamped (the animation and the camera lose a hitch's time over the cap).
 *
 * A step in time (the count is the room's) is one pass with the game's own D_002BBDFC: the game's code, unchanged.
 * scenetime=0: the drivers as they are.  Not part of the PS2 build. */
#include <stdio.h>
#include "common.h"
#include "data/types/vm_rec.h"
#include "vm/script_vm.h"
#include "vm/vm_mgr.h"
#include "data/pieces/D_0038D170.h"
#include "data/pieces/D_0039A580.h"
#include "data/pieces/D_003A7990.h"
#include "data/pieces/D_003B4DA0.h"
#include "data/pieces/D_0037A378.h"
#include "data/pieces/D_003DACA0.h"

#define MAX_PASSES 8  /* script passes in one step */
#define MAX_DEBT 120  /* vblanks owed to the script at most (2 s) */
#define GAME_CLAMP 5  /* display.c func_001104e0: the most vblanks the game scales a step by */

extern VmMgr D_00389C90;
extern s32 D_0039A570, D_003A7980, D_003B4D90, D_003C21A0;
extern f32 D_002BBDFC, D_002BBDEC, D_002BBE00;
extern s32 D_002BBE0C, D_002BBE10;
s32 kh1c_func_001c1f80(void);
s32 kh1c_func_001c3408(void);
s32 kh1c_func_001e0338(VmRec *vm);
extern unsigned int kh1_host_cd_reads; /* the ports' count of disc reads */
s32 func_001c1e30(void);  /* script_vm.c: the script box the player stands in */
void func_001cebe8(void); /* vm_lib.c: the per-step tweens of the room script's driver */
void func_001cff28(void);
void func_001cfff8(void);
void func_001d8f38(void);
void func_001dcea8(VmRec *);
void func_001dcfd0(VmRec *);
unsigned long kh1_host_frame(void);

/* host/port/sceneskip.c: the switch, the vblanks given to the game and those dropped over the cap (the ports' vblank
 * hooks count them), the log switch and the counts of the ports' lines */
extern int kh1_scene_time, kh1_scene_log;
extern volatile u32 kh1_scene_vblanks, kh1_scene_lost;
extern u32 kh1_scene_stat[6];
enum { ST_STEPS, ST_PASSES, ST_MADE, ST_LEFT, ST_VBL, ST_MOST };

struct drv {
    u32 ticks, lost; /* the counts at the driver's last call */
    u32 reads;       /* the disc reads then */
    int acc;         /* vblanks not yet given to the script */
};
static struct drv d0, d1;

static int active(void) {
    return kh1_scene_time && (D_0037A378 & 3) == 2 && !D_002BBE10 && D_002BBDFC > 0.0f && D_002BBDFC <= (f32)GAME_CLAMP &&
           D_002BBE00 > 0.0f;
}

/* the script passes of this call: 0 when the fix is not on (the driver runs as it is) */
static int plan(struct drv *d) {
    u32 v = kh1_scene_vblanks - d->ticks, lost = kh1_scene_lost - d->lost, over;
    int q = D_002BBE0C + 1, n, reads;
    d->ticks = kh1_scene_vblanks;
    d->lost = kh1_scene_lost;
    if (!active()) {
        d->acc = 0;
        return 0;
    }
    if (q < 1) q = 1;
    over = lost + (v > GAME_CLAMP ? v - GAME_CLAMP : 0);
    reads = kh1_host_cd_reads != d->reads;
    d->reads = kh1_host_cd_reads;
    if (v + lost > MAX_DEBT || reads) { /* the driver was not running, or a load: the game's own clamp */
        if (v + lost <= MAX_DEBT) kh1_scene_stat[ST_LEFT] += over;
        if (v > GAME_CLAMP) v = GAME_CLAMP;
    } else {
        kh1_scene_stat[ST_MADE] += over;
        v += lost;
    }
    kh1_scene_stat[ST_VBL] += v;
    d->acc += (int)v;
    n = d->acc / q;
    if (n < 1) { /* (a call before the room's count has passed: a wait inside the step) */
        d->acc = 0;
        return 1;
    }
    if (n > MAX_PASSES) n = MAX_PASSES;
    d->acc -= n * q;
    if (d->acc > MAX_DEBT) {
        kh1_scene_stat[ST_LEFT] += (u32)(d->acc - MAX_DEBT);
        d->acc = MAX_DEBT;
    }
    kh1_scene_stat[ST_STEPS]++;
    kh1_scene_stat[ST_PASSES] += (u32)n;
    if ((u32)n > kh1_scene_stat[ST_MOST]) kh1_scene_stat[ST_MOST] = (u32)n;
    return n;
}

/* Issue 332: an opcode outside the 32 handlers in a catch-up pass (D_0037A198 has 33 words; past them is other data):
 * the VM's code is no script, so the pass names it and stops that VM instead of calling through that word */
static int bad_op(VmRec *vm, s32 op) {
    if ((u32)op < 32) return 0;
    printf("kh1-scene: frame %lu: script opcode %d out of range: VM %p (entity %d) at pc %d, code %p: VM stopped\n",
           kh1_host_frame(), (int)op, (void *)vm, (int)vm->x0, (int)vm->pc, (void *)vm->code);
    vm->fl.x |= 0x100;
    return 1;
}

/* a catch-up pass of the room script's VMs (func_001c1f80's loop, without its start of a step).  0: no more passes
 * this step; 4: the driver's task ends */
static int catch0(void) {
    VmRec *vm;
    s32 *cnt;
    s32 i, op, arg, r;
    if (!active() || D_00389C90.f3070.b.b40) return 0;
    if (D_00389C90.x3034 == 0) { vm = D_0038D170; cnt = &D_0039A570; }
    else { vm = D_0039A580; cnt = &D_003A7980; }
    if (D_00389C90.x3038 > 0) { /* the second set runs: the room script's waits only count down */
        for (i = 0; i < *cnt; i++, vm++) {
            if ((vm->fl.x & 0x14) == 4) {
                vm->x2f4 -= D_002BBDFC;
                if (!(0.0f < vm->x2f4)) vm->fl.x &= ~4;
            }
        }
        return 1;
    }
    if ((*(Bits_37a378 *)&D_0037A378).b2) return 0;
    if (D_00389C90.f3078.b.b12 == 1 || D_00389C90.f3078.b.b13 == 1) return 0;
    if (D_00389C90.x3034 == 0 && func_001c1e30() > 0) return 0; /* a script box: the driver loads its script */
    if (vm->fl.b.b3) return 0;                                   /* the script is over: the driver's next call */
    if (D_00389C90.f3070.b.b43 == 1) func_001cebe8();
    if (D_00389C90.f3070.b.b38 == 1) func_001cff28();
    if (D_00389C90.f3070.b.b39 == 1) func_001cfff8();
    if (D_00389C90.f3078.b.b1 == 1) func_001d8f38();
    if (D_00389C90.f3070.b.b53) return 1;
    for (i = 0; i < *cnt; i++, vm++) {
        if (vm->fl.b.b3 || vm->fl.b.b8 || vm->fl.b.b13) continue;
        func_001dcea8(vm);
        func_001dcfd0(vm);
        if ((vm->fl.x & 0x14) != 4) continue; /* not in a timed wait: the next step's driver */
        vm->x2f4 -= D_002BBDFC;
        if (0.0f < vm->x2f4) continue;
        vm->fl.x &= ~4;
        for (;;) {
            op = func_001c1ce8(vm->code, vm->pc);
            arg = func_001c1cf8(vm->code, vm->pc);
            if (bad_op(vm, op)) break;
            r = D_0037A198[op](vm, arg);
            if (r & 2) vm->pc++;
            if (r & 4) break;
            if (r & 8) return D_00389C90.f3070.b.b40 ? 4 : 0;
        }
    }
    return 1;
}

/* the same for the second set (func_001c3408's loop; its VMs have no moves of their own) */
static int catch1(void) {
    VmRec *e;
    s32 *cnt;
    s32 i, op, arg, r;
    if (!active() || ((s32)(D_00389C90.f3070.x >> 40) & 1)) return 0;
    if (D_00389C90.x3038 == 0) { e = D_003A7990; cnt = &D_003B4D90; }
    else { e = D_003B4DA0; cnt = &D_003C21A0; }
    if (e->fl.b.b3) return 0;
    for (i = 0; i < *cnt; i++, e++) {
        if (e->fl.b.b3 || e->fl.b.b8 || !e->fl.b.b2) continue;
        e->x2f4 -= D_002BBDFC;
        if (e->x2f4 > 0.0f) continue;
        e->fl.b.b2 = 0;
        for (;;) {
            op = func_001c1ce8(e->code, e->pc);
            arg = func_001c1cf8(e->code, e->pc);
            if (bad_op(e, op)) break;
            r = D_0037A198[op](e, arg);
            if (r & 2) e->pc++;
            if (r & 4) break;
            if ((r & 8) || ((s32)(D_00389C90.f3070.x >> 40) & 1)) { /* as the driver: its task is over */
                D_00389C90.f3070.x &= ~0x40000000000ULL;
                return 4;
            }
        }
    }
    return 1;
}

static s32 drive(struct drv *d, s32 (*driver)(void), int (*catch_up)(void)) {
    int n = plan(d), i, c;
    f32 dt = D_002BBDFC;
    s32 r;
    if (n == 0) return driver();
    D_002BBDFC = (f32)(D_002BBE0C + 1) * D_002BBDEC * D_002BBE00; /* the step of a picture in time */
    r = driver();
    for (i = 1; i < n && r == 0; i++) {
        c = catch_up();
        if (c == 4) r = 4;
        if (c != 1) break;
    }
    D_002BBDFC = dt;
    return r;
}

s32 func_001c1f80(void) { return drive(&d0, kh1c_func_001c1f80, catch0); }
s32 func_001c3408(void) { return drive(&d1, kh1c_func_001c3408, catch1); }

/* ---- the script's voice clips (voice.nofill.c), 2026-12-12 (docs/reddit-report-2026-12.md "Agrabah") ----
 * A script plays a clip (func_001e0338: the play goes in the sound queue, a wait of 4), then waits while it plays
 * (func_001e0528: func_0011e340, the clip's slot guard of 2 steps, then the IOP's stream status) and stops it or
 * plays the next (func_001e0498).  On the Vita the queue goes to the driver's tick thread, and with scenetime's
 * catch-up passes the wait of 4 can end in the step of the play itself, so the first look at the IOP's status can
 * come before the driver has started the stream: the wait ends at once, and the script's next line (its stop, the
 * next clip, the caption's close) cuts a clip that has not been heard.
 *
 * voicehold=1 (the default; KH1_HOST_VOICEHOLD): a wait that ends in the first VOICE_HOLD vblanks of a clip's play,
 * before its length, is held (the op runs again the next step) until the IOP reports it playing and then not, or
 * VOICE_HOLD has passed.  A clip that ends well before its length (size from the set's table, 44.1 kHz ADPCM) is
 * printed, held or not; so is a stop before the end, and at each event's end the clips' counts and the message
 * windows still up (a caption left on the screen).  voicehold=0: the waits as they are (the lines still print). */
s32 kh1c_func_001e0498(VmRec *vm);
s32 kh1c_func_001e0528(VmRec *vm);
int kh1_voice_hold = 1;
#define VOICE_HOLD 30 /* vblanks: a clip's start the IOP may still be late for */
#define VOICE_CLIPS 8
#define VOICE_LINES 48
typedef struct { void *p; s32 k; u32 at, len; u8 seen, done; } Clip;
static Clip clips[VOICE_CLIPS];
static int clip_last = -1;
static u32 vc_played, vc_short, vc_held, vc_stopped, vc_lines;

static Tbl_3daca0 *vset(void) { return D_003DACA0; }

/* the clip of stk value k (-1: the last played); 0 when not one of the script's own */
static Clip *clip_of(s32 k) {
    Tbl_3daca0 *t = vset();
    void *p;
    int i;
    if (k == -1) return clip_last >= 0 ? &clips[clip_last] : 0;
    if (!t || k < 0 || k >= t->n) return 0;
    p = (u8 *)t + t->tbl[k + t->n];
    for (i = 0; i < VOICE_CLIPS; i++)
        if (clips[i].p == p) return &clips[i];
    return 0;
}

static int skip_run(void) { return (D_0037A378 & 1) != 0; }

/* voice.nofill.c: the script plays a voice clip.  With the log on (config.txt's scenelog=1, KH1_HOST_SCENELOG) its
 * frame is printed: a scene's clips against the clock, to compare two runs */
s32 func_001e0338(VmRec *vm) {
    Tbl_3daca0 *t = vset();
    s32 k = vm->stk[vm->sp - 2];
    if (kh1_scene_log)
        printf("kh1-scene: frame %lu: voice clip %d (script %d)\n", kh1_host_frame(), (int)k, (int)vm->x0);
    if (!skip_run() && t && k >= 0 && k < t->n) {
        int i = (clip_last + 1) % VOICE_CLIPS;
        clips[i].p = (u8 *)t + t->tbl[k + t->n];
        clips[i].k = k;
        clips[i].at = kh1_scene_vblanks;
        clips[i].len = (u32)t->tbl[k] / 420; /* bytes / 16 * 28 samples at 44.1 kHz, in vblanks */
        clips[i].seen = clips[i].done = 0;
        clip_last = i;
        vc_played++;
    }
    return kh1c_func_001e0338(vm);
}

/* Wait while clip stk[sp] (-1: any) plays */
s32 func_001e0528(VmRec *vm) {
    Clip *c = clip_of(vm->stk[vm->sp]);
    s32 r = kh1c_func_001e0528(vm);
    u32 e;
    if (!c || c->done || skip_run()) return r;
    e = kh1_scene_vblanks - c->at;
    if (r != 2) { /* still playing: past the slot's guard, the IOP's own word */
        if (e > 10) c->seen = 1; /* (the guard is 2 steps, 10 vblanks at most) */
        return r;
    }
    if (kh1_voice_hold && !c->seen && e < VOICE_HOLD && e < c->len) {
        if (vc_held++ < VOICE_LINES / 2)
            printf("kh1-scene: frame %lu: voice clip %d not reported playing %u vblanks after its play (%u long): "
                   "voicehold=1 waits on\n", kh1_host_frame(), (int)c->k, e, c->len);
        vm->sp++; /* the op as it was: it runs again next step */
        return 4;
    }
    c->done = 1;
    if (e + 6 < c->len - c->len / 10) {
        vc_short++;
        if (vc_lines++ < VOICE_LINES)
            printf("kh1-scene: frame %lu: voice clip %d ended after %u vblanks of its %u (%s)\n", kh1_host_frame(),
                   (int)c->k, e, c->len, c->seen ? "cut" : "never reported playing");
    }
    return r;
}

/* Stop clip stk[sp] (-1: all) */
s32 func_001e0498(VmRec *vm) {
    s32 k = vm->stk[vm->sp];
    Clip *c = clip_of(k);
    if (c && !c->done && !skip_run()) {
        u32 e = kh1_scene_vblanks - c->at;
        c->done = 1;
        if (e + 6 < c->len - c->len / 10) {
            vc_stopped++;
            if (vc_lines++ < VOICE_LINES)
                printf("kh1-scene: frame %lu: voice clip %d stopped by the script after %u vblanks of its %u\n",
                       kh1_host_frame(), (int)c->k, e, c->len);
        }
    }
    return kh1c_func_001e0498(vm);
}

/* host/port/sceneskip.c, each step: at an event's end its clips' counts and the message windows still held (msgwin's
 * slots D_00389C90 +0, their templates +0x1030: a caption left up) */
void kh1_scene_voice_edge(int ev) {
    static int was;
    static unsigned long start;
    if (kh1_scene_log && (ev || was)) { /* the windows' states and the page shown, each change (to time captions) */
        static u8 ow[4], ot[8];
        static s32 opage = -1;
        extern s32 D_003C5890; /* msgwin.c: the message id the last page change asked for */
        int i;
        for (i = 0; i < 4; i++)
            if (D_00389C90.wst[i] != ow[i]) {
                printf("kh1-scene: frame %lu: window %d state %d -> %d (template %d)\n", kh1_host_frame(), i, ow[i],
                       D_00389C90.wst[i], (int)D_00389C90.ids[i]);
                ow[i] = D_00389C90.wst[i];
            }
        for (i = 0; i < 8; i++)
            if (D_00389C90.tst[i] != ot[i]) {
                printf("kh1-scene: frame %lu: template %d state %d -> %d\n", kh1_host_frame(), i, ot[i], D_00389C90.tst[i]);
                ot[i] = D_00389C90.tst[i];
            }
        if (D_003C5890 != opage) {
            printf("kh1-scene: frame %lu: caption page %d\n", kh1_host_frame(), (int)D_003C5890);
            opage = D_003C5890;
        }
    }
    if (ev && !was) {
        start = kh1_host_frame();
        vc_played = vc_short = vc_held = vc_stopped = 0;
        clip_last = -1;
    } else if (!ev && was) {
        const u8 *m = (const u8 *)&D_00389C90;
        int i, up = 0;
        for (i = 0; i < 4; i++) up += m[i] != 0;
        if (vc_played || up)
            printf("kh1-scene: event %lu-%lu: %u voice clips, %u ended early, %u held for the IOP (voicehold=%d), %u stopped "
                   "before their end; %d message windows still up\n", start, kh1_host_frame(), vc_played, vc_short,
                   vc_held, kh1_voice_hold, vc_stopped, up);
        for (i = 0; i < 4; i++)
            if (m[i]) printf("kh1-scene: frame %lu: window %d (template %d) still up at the event's end\n",
                             kh1_host_frame(), i, (int)(s8)m[0x1030 + i]);
    }
    was = ev;
}

/* ---- the text's clock (fldtext.nogcse_nosib.c func_0010cf38), 2026-12-13 (docs/reddit-report-2026-12.md "Agrabah") ----
 * A text object (a caption's window) has up to 16 timed entries: a time on its clock x8 and a hold.  The game moves
 * the clock 2 vblanks a step and, once an entry's time is reached, counts its hold down 1 a step (the page shown
 * until the hold ends): the PS2's step in a 30 pictures/s room.  gametime=1 gives a late step the 3 to 5 vblanks it
 * took and the voices play in real time, but the text still moved one step's worth: at 20 pictures/s a caption page
 * stayed 1.5 times its voice and the captions fell further behind each line (the owner's 0.4.2 log: the Genie scene
 * ended with two windows still up; host, dc_scene_en.txt under vbpat 3,3,4: a page 250 vblanks against 148 in time,
 * the steps' ratio).  texttime=1 (the default; KH1_HOST_TEXTTIME): both move by the room's own steps the step stood
 * for (D_002BBDFC against the step in time), and in an event, as scenetime gives its script, also by the vblanks of
 * a hitch over the game's cap (not a load's, nor one longer than MAX_DEBT).  texttime=0: the game's own function. */
typedef struct {
    u16 x0; u16 x2; u8 pad4[4]; f32 x8; u8 padc[0x1810 - 0xc]; f32 t[16]; f32 v[16];
} TextSeq;
void kh1c_func_0010cf38(TextSeq *o, void *a);
void func_0010cd40(TextSeq *, void *);
s32 func_0010cf20(void);
void func_0010ced0(void *, s32);
int kh1_text_time = 1;
static f32 text_steps(void) { /* this step in the room's own steps (1 in time), once a step */
    static u32 vbl, lost, reads;
    static f32 k = 1.0f;
    if (kh1_scene_vblanks != vbl) {
        f32 unit = D_002BBDEC * D_002BBE00, step = (f32)(D_002BBE0C + 1) * unit, dt = D_002BBDFC;
        u32 l = kh1_scene_lost - lost;
        if ((D_0037A378 & 3) == 2 && kh1_host_cd_reads == reads && l <= MAX_DEBT) dt += (f32)l * unit;
        k = step > 0.0f && dt > 0.0f ? dt / step : 1.0f;
        if (k > (f32)MAX_PASSES) k = (f32)MAX_PASSES;
        vbl = kh1_scene_vblanks;
        lost = kh1_scene_lost;
        reads = kh1_host_cd_reads;
    }
    return k;
}
void func_0010cf38(TextSeq *o, void *a) {
    s32 i, n;
    f32 v, k;
    if (!kh1_text_time) {
        kh1c_func_0010cf38(o, a);
        return;
    }
    k = text_steps();
    o->x8 += 2.0f * k;
    if (o->x2 == 0) return;
    n = o->x2;
    for (i = 0; i < n; i++) {
        f32 *p = &o->t[i];
        if (p[0] == 0.0f) continue;
        if (!(p[0] <= o->x8)) continue;
        o->x8 = p[0];
        func_0010cd40(o, a);
        if (func_0010cf20() && p[16] < 1000000.0f) goto clr;
        v = p[16];
        if (v == 123456.0f) return;
        if (v >= 2000000.0f) {
            func_0010ced0(a, o->x0);
            v = p[16] - 2000000.0f;
        } else if (v >= 1000000.0f) {
            v -= 1000000.0f;
        }
        if (v <= 0.0f) {
clr:
            p[0] = 0.0f;
        } else {
            p[16] -= v < k ? v : k; /* (the game: 1; not past 0, so the encoded holds keep their kind) */
        }
        return;
    }
}
