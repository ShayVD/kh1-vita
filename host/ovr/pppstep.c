/* Issue 187 (docs/perfcount.md ppp.*): the effect (PPP) stepper's work counters.  Overrides, through
 * host/ovr/overrides.tsv (no mask bit: always on), of the stepper src/ppp/pppsys.nostrict.c func_00181738 (one pass
 * over the 256 effect slots a game step, from pppapi.c func_00175af0) and of one effect's step src/ppp/pppsys.c
 * func_00183840, which the stepper runs once for every 2 vblanks of game time (64 times an effect in a skip run's
 * 128-vblank step: docs/di-room3-game-stall.md).  Each runs the game's own C (kh1c_<name>) and adds to the running
 * totals in host/port/ppp.c with plain increments; host/vita/perfcount.c turns them into vpk-perfcount's ppp.steps,
 * ppp.effects and ppp.parts.
 *
 * Issue 186 (docs/di-room3-game-stall.md "The fix"; config.txt pppffwd=1, the default; host KH1_HOST_PPPFFWD): in a
 * cutscene's skip run (D_002BC740 == 1, every game step 128 vblanks long, the screen black) each live effect is
 * stepped once a pass of the stepper instead of 64 times.  The stepper's catch-up loop is the game's own C, unchanged:
 * for each effect it calls func_00183840 (the step: the system's modules, its due instances made, every particle's
 * frame functions) and func_00183878 (the check: the drawn classes' frame functions, the modules' end of step, then the
 * effect's time moved on by 0x1000 and its end tested), and fires the end handlers (the sound stop func_0011d3c8,
 * func_00182788, func_001827f0) when the check says the effect has ended.  Here, within a skip run's pass, the first
 * step and the first check of an effect run as they are; the effect's later steps are left out, and its later checks
 * only move its time on and test its end (time_only: func_00183878's own tail, also overridden here).  So an effect's
 * clock runs the whole 128 vblanks, and one whose life ends inside them ends at the same sub-step with the game's
 * handlers; its particles are one step on instead of 64 (not seen under the skip run's black).  An effect that ends
 * with its last instance (+0x84 and +0x85 set) ends later than it did: at the pass its instances die in, or when the
 * room goes.  pppffwd=0: every step as the game has it.  Not part of the PS2 build. */
#include "common.h"
#include "../port/ppp_batch.h"

/* the parts of an effect func_00182ec0 (pppsys.nostrict.c) steps: slots of particles, cnt each */
typedef struct {
    void *prog;
    void *obj;
    s32 val;
    u16 cnt;
    s8 idx;
    u8 padf;
} PppStepSlot;
typedef struct {
    u8 pad0[0x68];
    s32 nslot; /* +0x68 */
    u8 pad6c[0x80 - 0x6c];
    PppStepSlot *slots; /* +0x80 */
} PppStepSys;
/* what func_00183878 (src/ppp/pppsys.c, its H39Sys) reads after the drawn classes' frames */
typedef struct {
    u8 pad00[0x54];
    s32 end;   /* +0x54 */
    s32 time;  /* +0x58 */
    s32 prev;  /* +0x5C */
    u8 pad60[0x14];
    s32 unk74; /* +0x74: the instances alive (func_00182788 frees them) */
    u8 pad78[0xC];
    u8 unk84;  /* +0x84: no end time */
    u8 unk85;  /* +0x85: then it ends with its last instance */
    u8 pad86[0x2A];
    u64 flags; /* +0xB0 */
} PppTimeSys;

void kh1c_func_00181738(void);
void kh1c_func_00183840(void *e);
s32 kh1c_func_00183878(void *e, s32 draw);
extern s32 D_002BC740; /* display.c func_001104e0: 1 in a cutscene's skip run (a step of 128 vblanks) */
extern s32 D_00615E60; /* the effect being stepped (pppsys.c) */
extern s32 D_0061621C; /* the effects paused (pppsys.c) */

static const void *prev; /* the effect stepped last in this pass of the stepper */
static u32 nstep, nchk;  /* its steps and checks in this pass */
static int ffwd;         /* this pass is a skip run's, with pppffwd on */

void func_00181738(void) {
    prev = 0;
    ffwd = kh1_ppp_ffwd && D_002BC740 == 1;
    kh1c_func_00181738();
    ffwd = 0;
}

void func_00183840(void *e) {
    const PppStepSys *o = e;
    s32 i;
    u32 n = 0;
    if (e != prev) {
        prev = e;
        nstep = nchk = 0;
        kh1_ppp_effects_total++;
    }
    if (ffwd && nstep++) { /* a skip run: a later step of this effect, left out */
        if (nstep == 2) kh1_ppp_ffwd_total++;
        kh1_ppp_ffwd_steps++;
        return;
    }
    kh1c_func_00183840(e);
    kh1_ppp_steps_total++;
    /* the particles in its slots after the step (func_00182ec0, the step's last part, ran over these) */
    for (i = 0; i < o->nslot; i++) n += o->slots[i].cnt;
    kh1_ppp_parts_total += n;
}

/* func_00183878 past its pppStepPrograms and func_001823d8: the effect's time a step on, and whether it has ended */
static s32 time_only(PppTimeSys *s) {
    s32 t;
    D_00615E60 = (s32)(long)s;
    if (D_0061621C != 0 || (s->flags & 0xFF0000FF00ULL)) return 0;
    t = s->time;
    s->prev = t;
    s->time = t + 0x1000;
    if (s->unk84) {
        if (s->unk85) return s->unk74 == 0;
        if (s->time > 0x6FFFFFFF) {
            s->time = 0x70000000;
            s->prev = 0x6FFFF000;
        }
        return 0;
    }
    return s->time >= s->end;
}

s32 func_00183878(void *e, s32 draw) {
    if (ffwd && e == prev && nchk++) return time_only(e);
    return kh1c_func_00183878(e, draw);
}
