/* Issue 187 (docs/perfcount.md ppp.*): the effect (PPP) stepper's work counters.  Overrides, through
 * host/ovr/overrides.tsv (no mask bit: always on), of the stepper src/ppp/pppsys.nostrict.c func_00181738 (one pass
 * over the 256 effect slots a game step, from pppapi.c func_00175af0) and of one effect's step src/ppp/pppsys.c
 * func_00183840, which the stepper runs once for every 2 vblanks of game time (64 times an effect in a skip run's
 * 128-vblank step: docs/di-room3-game-stall.md).  Each runs the game's own C (kh1c_<name>) and adds to the running
 * totals in host/port/ppp.c with plain increments; host/vita/perfcount.c turns them into vpk-perfcount's ppp.steps,
 * ppp.effects and ppp.parts.  Not part of the PS2 build. */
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

void kh1c_func_00181738(void);
void kh1c_func_00183840(void *e);

static const void *prev; /* the effect stepped last in this pass of the stepper */

void func_00181738(void) {
    prev = 0;
    kh1c_func_00181738();
}

void func_00183840(void *e) {
    const PppStepSys *o = e;
    s32 i;
    u32 n = 0;
    kh1c_func_00183840(e);
    kh1_ppp_steps_total++;
    if (e != prev) {
        prev = e;
        kh1_ppp_effects_total++;
    }
    /* the particles in its slots after the step (func_00182ec0, the step's last part, ran over these) */
    for (i = 0; i < o->nslot; i++) n += o->slots[i].cnt;
    kh1_ppp_parts_total += n;
}
