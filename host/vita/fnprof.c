/* Stage 9 (docs/native-plan.md, 2026-11-13): an opt-in function profile of the game thread on the Vita itself.
 *
 * A build made with KH1_FNPROF=1 (tools/vita/build.py) compiles the game's files, host/ovr and a few port files
 * with -finstrument-functions.  The hooks below keep two words: where the game thread is (the function just
 * entered, or the address a call just returned to) and, for a function just entered, its call site.  With
 * config.txt `fnprof=1` a thread on the system core reads those two words about 2,000 times a second while the
 * game thread is running and counts the pairs; at the run's stop the counts go to the log as
 * `kh1-fnprof: s FN SITE COUNT` lines, which tools/vita/fnprof.py maps to names with the ELF's symbols.
 *
 * No stack is kept (the game's own threads are coroutines on this one thread, so a shadow stack would tear): time
 * in a callee that is not instrumented (libm, memcpy, the port's renderer and walk) counts for the instrumented
 * function it was called from.  A regular build has no hooks and never starts the thread. */
#ifdef KH1_VITA
#include "common.h"
#include "vita.h"
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>

#define NOI __attribute__((no_instrument_function))
#define SLOTS 32768 /* a power of two; the pairs seen in a run are a few thousand */

extern volatile u32 kh1_vita_game_frame;
int kh1_fnprof_on;                           /* config fnprof=1 */
u32 kh1_fnprof_start, kh1_fnprof_end = ~0u;  /* config fnprofstart= / fnprofend=: the frames sampled */

volatile u32 kh1_fnprof_cur[2];
static u32 game_tp;
static SceUID game_tid;
static volatile int stop;
static struct { u32 fn, site, n; } slot[SLOTS];
static u32 taken, idle, lost;

static inline NOI u32 tls(void) {
    u32 v;
    __asm__("mrc p15, 0, %0, c13, c0, 3" : "=r"(v));
    return v;
}

NOI void __cyg_profile_func_enter(void *fn, void *site) {
    if (tls() == game_tp) {
        kh1_fnprof_cur[1] = (u32)site;
        kh1_fnprof_cur[0] = (u32)fn;
    }
}

NOI void __cyg_profile_func_exit(void *fn, void *site) {
    (void)fn;
    if (tls() == game_tp) {
        kh1_fnprof_cur[0] = (u32)site;
        kh1_fnprof_cur[1] = 0;
    }
}

static NOI int sampler(SceSize n, void *p) {
    u32 r = 12345;
    (void)n; (void)p;
    while (!stop) {
        SceKernelThreadInfo ti;
        u32 f, a, b, h;
        r = r * 1664525u + 1013904223u;
        sceKernelDelayThread(440 + (r >> 26)); /* 440-503 us: no beat with the frame */
        f = kh1_vita_game_frame;
        if (f < kh1_fnprof_start || f >= kh1_fnprof_end) continue;
        ti.size = sizeof ti;
        if (sceKernelGetThreadInfo(game_tid, &ti) < 0 || ti.status != SCE_THREAD_RUNNING) { idle++; continue; }
        a = kh1_fnprof_cur[0];
        b = kh1_fnprof_cur[1];
        for (h = (a * 2654435761u ^ b * 40503u) >> 17;; h = (h + 1) & (SLOTS - 1)) {
            if (slot[h].n == 0) {
                if (taken >= SLOTS - SLOTS / 8) { lost++; break; }
                slot[h].fn = a; slot[h].site = b; taken++;
            }
            if (slot[h].fn == a && slot[h].site == b) { slot[h].n++; break; }
        }
    }
    stop = 2;
    return 0;
}

/* on the game thread, before the game's main */
NOI void kh1_fnprof_init(void) {
    SceUID t;
    if (!kh1_fnprof_on) return;
    game_tid = sceKernelGetThreadId();
    t = sceKernelCreateThread("kh1_fnprof", sampler, 0x10000100 - 16, 0x4000, 0, SCE_KERNEL_CPU_MASK_SYSTEM, 0);
    if (t < 0) t = sceKernelCreateThread("kh1_fnprof", sampler, 0x10000100 - 16, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_ALL, 0);
    kh1_vita_log("kh1-fnprof: fnprof=1 frames %u-%u, sampler thread %08x, base %08x\n", kh1_fnprof_start,
                 kh1_fnprof_end, (u32)t, (u32)(void *)kh1_fnprof_init);
    if (t < 0) return;
    kh1_vita_thread_note(t, "fnprof");
    game_tp = tls();
    sceKernelStartThread(t, 0, 0);
}

/* at the run's stop, before its last line */
NOI void kh1_fnprof_dump(void) {
    u32 i, sum = 0;
    if (!kh1_fnprof_on || !game_tp) return;
    stop = 1;
    for (i = 0; i < 100 && stop != 2; i++) sceKernelDelayThread(1000);
    for (i = 0; i < SLOTS; i++)
        if (slot[i].n) {
            kh1_vita_log("kh1-fnprof: s %08x %08x %u\n", slot[i].fn, slot[i].site, slot[i].n);
            sum += slot[i].n;
        }
    kh1_vita_log("kh1-fnprof: end %u samples in %u pairs, %u with the game thread not running, %u lost\n", sum, taken, idle, lost);
}
#endif
