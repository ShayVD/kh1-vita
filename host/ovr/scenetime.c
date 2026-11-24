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
void kh1_vm_lib_fix(void); /* host/port/sceneskip.c: the script library's entry 763 (issue 332) */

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
    int n, i, c;
    f32 dt = D_002BBDFC;
    s32 r;
    kh1_vm_lib_fix();
    n = plan(d);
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

/* voice.nofill.c: the script plays a voice clip.  With the log on (config.txt's scenelog=1, KH1_HOST_SCENELOG) its
 * frame is printed: a scene's clips against the clock, to compare two runs */
s32 func_001e0338(VmRec *vm) {
    if (kh1_scene_log)
        printf("kh1-scene: frame %lu: voice clip %d (script %d)\n", kh1_host_frame(), (int)vm->stk[vm->sp - 2], (int)vm->x0);
    return kh1c_func_001e0338(vm);
}
