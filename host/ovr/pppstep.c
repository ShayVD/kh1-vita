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
 * with its last instance (+0x84 and +0x85 set) is stepped in full (issue 200, ending() below): stepped once a pass its
 * instances died one step a pass, so it ended passes later.  pppffwd=0: every step as the game has it.  Not part of
 * the PS2 build.
 *
 * 2026-12-02 (docs/ppp-heap.md "Skip runs filled the heap"; config pppffwdchk=, 1 the default; host
 * KH1_HOST_PPPFFWDCHK): with the later checks cut to time_only, an effect's instances aged one frame a pass (their
 * frames move on, and those past their life are freed, in the check's pppStepPrograms) while its emitters went on
 * making new ones, so they piled up: in Disney Castle's hangar at the second day's end (world 2 room 5) one effect's
 * instances went from 105 to 1,868 and the effects' heap from ~60 KiB to 712 on the host, and past its 1 MiB on the
 * Vita, where func_00182588 wrote through the allocator's NULL (0.0.68).  With pppffwdchk=1 every check runs in full
 * (the game's func_00183878, its draw flag 0 as the stepper passes it) and only the later steps are left out:
 * instances age and end on the game's schedule (that effect stays at ~96, the heap at 65 KiB at the most).
 * pppffwdchk=0 keeps the time-only checks. */
#include <stdio.h>
#include "common.h"
#include "../port/ppp_batch.h"
#include "data/pieces/D_00364130.h"
#include "data/types/text_00110000_h3.h"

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
    s32 unk74; /* +0x74: the instances alive, a list (func_00182788 frees them); 0 when none */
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

extern SndSlot *D_004E3450; /* sndctl.c: the sound slots func_0011cfa8 starts (x4: the effect a 3D sound follows) */
extern s32 D_004E344C;      /* their count */
extern int kh1_scene_log;   /* host/port/sceneskip.c: config.txt scenelog=, KH1_HOST_SCENELOG */
unsigned long kh1_host_frame(void);

static const void *prev; /* the effect stepped last in this pass of the stepper */
static u32 nstep, nchk;  /* its steps and checks in this pass */
static int ffwd;         /* this pass is a skip run's, with pppffwd on */

/* Issue 200 (docs/di-room3-game-stall.md "Effects left after a skip run"; opt-in with scenelog=1, host
 * KH1_HOST_SCENELOG=1): the effects and effect sounds alive when a skip run starts, when it is over, and 30 and 150 frames later, to
 * compare pppffwd=0 with =1.  live: slots in use (+0x86 bit 0); ended: of those, ended in the stepper and not yet
 * freed (bit 4); snd: of those, with a sound bank (their owner's +0xFC); inst: of those, without an end time that
 * end with their last instance (+0x84 and +0x85), and of those the ones with instances alive (+0x74, their list);
 * then the sound slots in use, and of them those that follow an effect; hash: FNV-1a over each live effect's slot,
 * data key, flags, time and instance count and each sound slot's sound, so two runs' effects compare exactly. */
/* Issue 201: each census line is built here and printed whole, with its "\n" in the same printf.  On the Vita a lone
 * printf("\n") becomes putchar, which the kit's vpk_log_stdio.c does not replace (host/vita/main.c now does), and a
 * line printed in pieces is one log write a piece, which another thread's line can split. */
static char line[1000]; /* under vpk_log_stdio.c's 1,024-byte printf */

/* the line's length after a piece snprintf returned k for: a piece that did not fit is cut, and "..." marks it */
static int line_add(char *b, int n, int k) {
    if (k >= 0 && n + k < (int)sizeof line - 4) return n + k;
    if (n > (int)sizeof line - 4) n = (int)sizeof line - 4;
    b[n] = 0;
    return n + snprintf(b + n, sizeof line - n, "...");
}

/* the effects' heap's manager (src/ppp/pppsys.nostrict.c func_00183a48; docs/ppp-heap.md): +0xC the bytes in use */
extern u8 D_00615E40[] __asm__("D_00615E40");
static u32 heap_peak; /* the most bytes in use since the last census */

static u32 heap_used(void) {
    return ((const u32 *)(void *)D_00615E40)[3];
}

static void census(const char *when) {
    U00364130 *t = &D_00364130;
    int n;
    u32 live = 0, ended = 0, snd = 0, inst = 0, ninst = 0, slots = 0, fx = 0, h = 2166136261u;
    s32 i;
    for (i = 0; i < 256; i++) {
        PObj_364130 *e = &t->pObj[i];
        const PppTimeSys *s = (const PppTimeSys *)e;
        if (!(e->flags & 1)) continue;
        live++;
        /* which slots, their data, flags, clocks and instances: the same in both runs when the effects are */
        h = (h ^ (u32)i) * 16777619u;
        h = (h ^ (u32)e->key) * 16777619u;
        h = (h ^ (u32)e->flags) * 16777619u;
        h = (h ^ (u32)s->time) * 16777619u;
        h = (h ^ (u32)s->unk74) * 16777619u;
        if (e->flags & 0x10) ended++;
        if (e->own && e->own->xfc) snd++;
        if (s->unk84 && s->unk85) {
            inst++;
            ninst += s->unk74 != 0;
        }
    }
    if (D_004E3450)
        for (i = 0; i < D_004E344C; i++) {
            const SndSlot *o = &D_004E3450[i];
            u32 a = (u32)o->x4, lo = (u32)(unsigned long)t, hi = lo + sizeof(*t);
            if (!o->active) continue;
            slots++;
            if (a >= lo && a < hi) fx++;
            h = (h ^ (u32)o->id) * 16777619u;
            h = (h ^ (u32)o->x10) * 16777619u;
        }
    printf("kh1-ppp: frame %lu: %s: pppffwd=%d: %u effects live (%u ended, %u with sound, %u ending with their last "
           "instance, %u of them with instances), %u sound slots in use (%u following an effect), hash %08x; heap %u KiB "
           "in use, the most since the last line %u\n", kh1_host_frame(), when, kh1_ppp_ffwd, live, ended, snd, inst, ninst,
           slots, fx, (unsigned)h, heap_used() >> 10, heap_peak >> 10);
    heap_peak = heap_used();
    if (live && live <= 24) { /* each: slot, data key, flags (+0x86), time (+0x58), 1 if it has instances (+0x74), * if it ends
                                 * with its last instance, then / and its instances (2026-12-02) */
        n = snprintf(line, sizeof line, "kh1-ppp: frame %lu: %s: effects:", kh1_host_frame(), when);
        for (i = 0; i < 256; i++) {
            const PObj_364130 *e = &t->pObj[i];
            const PppTimeSys *s = (const PppTimeSys *)e;
            const PppStepSys *o = (const PppStepSys *)e; /* its instances: the slots' counts */
            u32 ni = 0;
            s32 j;
            if (!(e->flags & 1)) continue;
            for (j = 0; j < o->nslot; j++) ni += o->slots[j].cnt;
            n = line_add(line, n, snprintf(line + n, sizeof line - n, " %d:%08x:%x:%x:%d%s/%u", (int)i, (unsigned)e->key,
                                           (unsigned)e->flags, (unsigned)s->time, s->unk74 != 0,
                                           s->unk84 && s->unk85 ? "*" : "", ni));
        }
        printf("%s\n", line);
    }
    if (slots && D_004E3450) { /* each sound slot in use: sound, its number (x10), kind, e if it follows an effect */
        n = snprintf(line, sizeof line, "kh1-ppp: frame %lu: %s: sound slots:", kh1_host_frame(), when);
        for (i = 0; i < D_004E344C; i++) {
            const SndSlot *o = &D_004E3450[i];
            u32 a = (u32)o->x4, lo = (u32)(unsigned long)t;
            if (o->active)
                n = line_add(line, n, snprintf(line + n, sizeof line - n, " %d:%d:%d%s", (int)o->id, (int)o->x10,
                                               (int)o->kind, a >= lo && a < lo + sizeof(*t) ? "e" : ""));
        }
        printf("%s\n", line);
    }
}

static int skipping;          /* the last pass was a skip run's */
static unsigned long skipend; /* the frame the last skip run was over at */
static int later;             /* the later censuses still due: 2, 1, 0 */

void func_00181738(void) {
    int skip = D_002BC740 == 1;
    if (kh1_scene_log) {
        unsigned long f = kh1_host_frame();
        if (heap_used() > heap_peak) heap_peak = heap_used();
        if (!skipping && skip) census("skip run starts");
        if (skipping && !skip) {
            skipend = f;
            later = 2;
            census("skip run over");
        } else if (later == 2 && f >= skipend + 30) {
            later = 1;
            census("30 frames after");
        } else if (later == 1 && f >= skipend + 150) {
            later = 0;
            census("150 frames after");
        }
        if (kh1_scene_log >= 2 && skip && skipping && f % 16 == 0) census("in the skip run");
    }
    skipping = skip;
    prev = 0;
    ffwd = kh1_ppp_ffwd && skip;
    kh1c_func_00181738();
    ffwd = 0;
}

/* Issue 200: an effect that ends with its last instance (+0x84 and +0x85 set: its owner has stopped it, or it was
 * made so) gets every step and check as the game has it, also in a skip run, so its instances die and it ends (its
 * sound stopped by func_0011d3c8) in the same pass as with pppffwd=0, not one instance step a pass later (the Dive's
 * first room: an effect stopped at the skip run's start lived on 17 passes, docs/di-room3-game-stall.md). */
static int ending(const void *e) {
    const PppTimeSys *s = e;
    return s->unk84 && s->unk85;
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
    if (ffwd && nstep++ && !ending(e)) { /* a skip run: a later step of this effect, left out */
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
    if (ffwd && !kh1_ppp_ffwd_chk && e == prev && nchk++ && !ending(e)) return time_only(e);
    return kh1c_func_00183878(e, draw);
}
