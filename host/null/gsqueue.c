/* The GS side's ordered queue and its worker thread (session 141, host/null/gsqueue.h).
 *
 * One ring of words, one producer (the game thread) and one consumer (the worker).  An op is a 4-word
 * head (fn, data qwords, argument words, unused), its arguments padded to 4 words, then its data; an op
 * never wraps (a head with fn 0 sends the worker back to the ring's start).  The producer writes at wpos
 * and publishes head (release) every PUBLISH words or at kh1_gsq_flush / kh1_gsq_sync; the worker runs
 * the ops up to head and moves tail (release) after each.  Either side that finds nothing to do spins a
 * little, then sleeps on a semaphore the other side posts when it sees the sleeper's flag (both flags and
 * positions go through sequentially consistent atomics, so a post is never missed; a spare post only
 * costs a spurious wake, and every wait rechecks).  The Vita's worker is a kernel thread on the second
 * core; the host runner's (and qemu's ARM Linux build's) a POSIX thread.  Session 146: the recording queue
 * (kh1_recq) is a second ring of the same kind, the GS worker its producer and the GPU frame's thread its consumer.
 * Not part of the PS2 build. */
#include "common.h"
#include "gsqueue.h"
/* gsmem.c's (gsprov; weak: the queue's own test links without gsmem.c) */
extern int kh1_gsmem_gsprov __attribute__((weak));
extern u32 kh1_gsmem_prov_fn __attribute__((weak));
#include "platform/vu1.h"
#include "platform/deep_profile.h"

void *malloc(__SIZE_TYPE__);
void *memcpy(void *, const void *, __SIZE_TYPE__);

int kh1_gsq_on;
volatile u32 kh1_gsq_us_busy, kh1_gsq_us_wait, kh1_gsq_waits;

#define PUBLISH 4096 /* words (16 KiB) put before the worker is told */
#define SPINS 4000   /* polls before a side sleeps */

/* session 146: the ring and its two sides as a struct, so the recording queue (gsqueue.h's kh1_recq) is a second
 * one: its consumer is the GPU frame's thread, which sleeps on its own semaphore for either work */
typedef struct {
    u32 *ring, mask;
    u32 wpos;                  /* the producer's own end */
    u32 last_op;               /* the head of the last op put, while it is unpublished */
    volatile u32 head, tail;
    volatile int *csleeps;     /* the consumer's sleep flag */
    volatile int psleeps;      /* the producer's */
    void (*cwake)(void);       /* posts the consumer's semaphore */
    void (*pwait)(void), (*pwake)(void);
    volatile u32 *us_wait, *waits;
    volatile u32 waiting, want; /* session 149: the producer is in q_wait_tail, for want (the watchdog's) */
    u32 site;                  /* waitprof: the caller of the wait being made (1: a put, the ring full) */
} KH1Q;

static KH1Q gsq = { 0, 0, 0, ~0u };
static volatile int worker_sleeps;
static KH1Q recq = { 0, 0, 0, ~0u }; /* session 146: the recording queue (below) */
/* 2026-11-09 (item B): the recording queue's ops run on the GPU frame's thread (between its jobs), not on a thread of
 * their own (kh1_recq_thread) */
static volatile int recq_gq;
/* 2026-11-11 (docs/native-plan.md "Stage 7", config gsworker=0, host KH1_HOST_GSWORKER=0): the GS queue's ops run on
 * the GPU frame's thread (gq_worker), not on a worker of their own (kh1_gsq_start_gq) */
int kh1_gsq_gq;
int kh1_gsq_inline;          /* 2026-11-12 (stage 7, gsworker=2): no consumer thread, the producer runs the ops */
static int gsq_inline_run;   /* set while it does */
int kh1_recq_on;
int kh1_pool_on;
void (*kh1_gsq_idle_hook)(void);

#define LOAD(p) __atomic_load_n(&(p), __ATOMIC_SEQ_CST)
#define STORE(p, v) __atomic_store_n(&(p), (v), __ATOMIC_SEQ_CST)

/* ---- the thread and its two semaphores (0: work for the worker, 1: room or done for the producer) ---- */
static void worker(void);
#ifdef KH1_VITA
void kh1_vita_thread_note(int uid, const char *name); /* host/vita/main.c: the watchdog's `threads:` line */
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>
static void nap(void) { sceKernelDelayThread(50); }
static unsigned long wp_me(void) { return (unsigned long)sceKernelGetThreadId(); }
static SceUID sem[2];
static void sem_wait(int i) { sceKernelWaitSema(sem[i], 1, 0); }
static void sem_post(int i) { sceKernelSignalSema(sem[i], 1); }
static int worker_entry(SceSize n, void *p) {
    (void)n;
    (void)p;
    worker();
    return 0;
}
static SceUID gq_sem[3];
static void gq_sem_wait(int i) { sceKernelWaitSema(gq_sem[i], 1, 0); }
static void gq_sem_post(int i) { sceKernelSignalSema(gq_sem[i], 1); }
static void gq_worker(void);
static int gq_entry(SceSize n, void *p) {
    (void)n;
    (void)p;
    gq_worker();
    return 0;
}
/* session 142: the GPU frame's thread on the third core (with the watchdog, which sleeps); 2 MiB of stack for
 * SceShaccCg, as the GS worker's.  Session 146: semaphore 2 is the recording queue's producer's */
static int gq_thread_start(void) {
    static const char *names[3] = { "kh1_gpu_work", "kh1_gpu_done", "kh1_rec_room" };
    SceUID t;
    int i;
    for (i = 0; i < 3; i++)
        if ((gq_sem[i] = sceKernelCreateSema(names[i], 0, 0, 0x7FFFFFFF, 0)) < 0) return -1;
    t = sceKernelCreateThread("kh1_gpu", gq_entry, 0x10000100, 0x200000, 0, SCE_KERNEL_CPU_MASK_USER_2, 0);
    if (t < 0) return -1;
    kh1_vita_thread_note(t, "gpu");
    return sceKernelStartThread(t, 0, 0) < 0 ? -1 : 0;
}
/* 2026-11-09 (item B): the recording queue's own thread, on mask's cores (the fourth's: SCE_KERNEL_CPU_MASK_SYSTEM);
 * the recording reads no shader compiler, 512 KiB of stack */
static SceUID rt_sem;
static void rt_sem_wait(void) { sceKernelWaitSema(rt_sem, 1, 0); }
static void rt_sem_post(void) { sceKernelSignalSema(rt_sem, 1); }
static void rt_worker(void);
static int rt_entry(SceSize n, void *p) {
    (void)n;
    (void)p;
    rt_worker();
    return 0;
}
static int rt_sem_make(void) { return (rt_sem = sceKernelCreateSema("kh1_rec_work", 0, 0, 0x7FFFFFFF, 0)) < 0 ? -1 : 0; }
/* 2026-12-18 (recprio; docs/native-rb.md "The recording thread's priority"): config.txt's recprio=, added to the
 * recording thread's priority (0x10000100, the game threads'): 0 as before; negative above them (-5: above the sound's
 * tick and mix threads, 0x10000100 + sndprio -4, on core 3; still below the sound's output and the log) */
extern int kh1_recq_prio;
static int rt_thread_start(u32 mask) {
    SceUID t = sceKernelCreateThread("kh1_rec", rt_entry, 0x10000100 + kh1_recq_prio, 0x80000, 0, mask, 0);
    if (t < 0) return -1;
    if (sceKernelStartThread(t, 0, 0) < 0) {
        sceKernelDeleteThread(t);
        return -1;
    }
    kh1_vita_thread_note(t, "rec");
    return 0;
}
static SceUID wk_sem[2];
static SceUID wk_producer;
static void wk_note_producer(void) { wk_producer = sceKernelGetThreadId(); }
static int wk_is_producer(void) { return sceKernelGetThreadId() == wk_producer; }
static void wk_sem_wait(int i) { sceKernelWaitSema(wk_sem[i], 1, 0); }
static void wk_sem_post(int i) { sceKernelSignalSema(wk_sem[i], 1); }
static void walker(void);
static int walker_entry(SceSize n, void *p) {
    (void)n;
    (void)p;
    walker();
    return 0;
}
/* 0.0.19: the walker, on mask's cores (the fourth's with CapUnlocker, SCE_KERNEL_CPU_MASK_SYSTEM); 1 MiB of stack */
static int wk_thread_start(u32 mask) {
    SceUID t;
    int i;
    for (i = 0; i < 2; i++)
        if ((wk_sem[i] = sceKernelCreateSema(i ? "kh1_walk_done" : "kh1_walk_work", 0, 0, 0x7FFFFFFF, 0)) < 0) return -1;
    t = sceKernelCreateThread("kh1_walk", walker_entry, 0x10000100, 0x100000, 0, mask, 0);
    if (t < 0) return t;
    kh1_vita_thread_note(t, "walker");
    return sceKernelStartThread(t, 0, 0) < 0 ? -1 : 0;
}
static int sem_make(void) {
    int i;
    for (i = 0; i < 2; i++)
        if ((sem[i] = sceKernelCreateSema(i ? "kh1_gsq_done" : "kh1_gsq_work", 0, 0, 0x7FFFFFFF, 0)) < 0) return -1;
    return 0;
}
static int thread_start(void) {
    SceUID t;
    if (sem_make()) return -1;
    /* the second core (the game thread stays on the first, host/vita/main.c); 2 MiB of stack: the frame's
     * commands run here too, and gxm.c compiles a new shader with SceShaccCg in them */
    t = sceKernelCreateThread("kh1_gs", worker_entry, 0x10000100, 0x200000, 0, SCE_KERNEL_CPU_MASK_USER_1, 0);
    if (t < 0) return -1;
    kh1_vita_thread_note(t, "gs worker");
    return sceKernelStartThread(t, 0, 0) < 0 ? -1 : 0;
}
#else
#include <pthread.h>
#include <semaphore.h>
int usleep(unsigned);
static void nap(void) { usleep(50); }
static unsigned long wp_me(void) { return (unsigned long)pthread_self(); }
static sem_t sem[2];
static void sem_wait_(int i) {
    while (sem_wait(&sem[i])) ; /* EINTR */
}
static void sem_post_(int i) { sem_post(&sem[i]); }
static sem_t gq_sem[3];
static void gq_sem_wait(int i) {
    while (sem_wait(&gq_sem[i])) ; /* EINTR */
}
static void gq_sem_post(int i) { sem_post(&gq_sem[i]); }
static void gq_worker(void);
static void *gq_entry(void *p) {
    (void)p;
    gq_worker();
    return 0;
}
static int gq_thread_start(void) {
    pthread_t t;
    if (sem_init(&gq_sem[0], 0, 0) || sem_init(&gq_sem[1], 0, 0) || sem_init(&gq_sem[2], 0, 0)) return -1;
    return pthread_create(&t, 0, gq_entry, 0) ? -1 : 0;
}
static sem_t rt_sem; /* 2026-11-09 (item B): the recording queue's own thread */
static void rt_sem_wait(void) {
    while (sem_wait(&rt_sem)) ; /* EINTR */
}
static void rt_sem_post(void) { sem_post(&rt_sem); }
static void rt_worker(void);
static void *rt_entry(void *p) {
    (void)p;
    rt_worker();
    return 0;
}
static int rt_sem_make(void) { return sem_init(&rt_sem, 0, 0) ? -1 : 0; }
static int rt_thread_start(u32 mask) {
    pthread_t t;
    (void)mask;
    return pthread_create(&t, 0, rt_entry, 0) ? -1 : 0;
}
static sem_t wk_sem[2];
static pthread_t wk_producer;
static void wk_note_producer(void) { wk_producer = pthread_self(); }
static int wk_is_producer(void) { return pthread_equal(pthread_self(), wk_producer); }
static void wk_sem_wait(int i) {
    while (sem_wait(&wk_sem[i])) ; /* EINTR */
}
static void wk_sem_post(int i) { sem_post(&wk_sem[i]); }
static void walker(void);
static void *walker_entry(void *p) {
    (void)p;
    walker();
    return 0;
}
static int wk_thread_start(u32 mask) {
    pthread_t t;
    (void)mask;
    if (sem_init(&wk_sem[0], 0, 0) || sem_init(&wk_sem[1], 0, 0)) return -1;
    return pthread_create(&t, 0, walker_entry, 0) ? -1 : 0;
}
#define sem_wait sem_wait_
#define sem_post sem_post_
static void *worker_entry(void *p) {
    (void)p;
    worker();
    return 0;
}
static int sem_make(void) { return sem_init(&sem[0], 0, 0) || sem_init(&sem[1], 0, 0) ? -1 : 0; }
static int thread_start(void) {
    pthread_t t;
    if (sem_make()) return -1;
    return pthread_create(&t, 0, worker_entry, 0) ? -1 : 0;
}
#endif

static u32 clock_us(void) { return kh1_vu1_clock ? kh1_vu1_clock() : 0; }

/* ---- 2026-11-13: waitprof (gsqueue.h): the threads' waits by reason, the queue waits' callers, the timeline ---- */
int kh1_wp_on;
const char *const kh1_wp_names[KH1_WP_REASONS] = {
    "GS queue", "recording queue", "GPU job", "pool room", "submit count", "idle", "vblank", "GPU at the frame's start",
    "GPU for an upload", "GPU for a CLUT readback", "GPU for a blit", "vitaGL lock", "swap"
};
typedef struct { volatile u32 us, asleep, n; } WpAcc;
static WpAcc wp_acc[KH1_WP_THREADS][KH1_WP_REASONS];
#define WP_SITES 8
typedef struct { volatile u32 site, us, n; } WpSite;
static WpSite wp_sites[2][WP_SITES]; /* KH1_WP_GSQ's and KH1_WP_RECQ's, each one thread's in a run */
static volatile unsigned long wp_tid[KH1_WP_OTHER];
typedef struct { u32 t0, dur, code, arg; } WpEv;
static WpEv wp_tl[KH1_WP_TL];
static volatile u32 wp_tl_n, wp_tl_t0;
static volatile int wp_tl_st;

u32 kh1_wp_clock(void) { return clock_us(); }
void kh1_wp_thread(int thread) {
    if (thread >= 0 && thread < KH1_WP_OTHER) STORE(wp_tid[thread], wp_me());
}
static int wp_self(void) {
    unsigned long me = wp_me();
    int i;
    for (i = 0; i < KH1_WP_OTHER; i++)
        if (LOAD(wp_tid[i]) == me) return i;
    return KH1_WP_OTHER;
}
void kh1_wp_mark(int thread, int kind, u32 t0, u32 t1, u32 arg) {
    u32 i;
    if (LOAD(wp_tl_st) != 1) return;
    if (thread < 0) thread = wp_self();
    i = __atomic_fetch_add(&wp_tl_n, 1, __ATOMIC_SEQ_CST);
    if (i >= KH1_WP_TL) {
        STORE(wp_tl_st, 2);
        return;
    }
    wp_tl[i].t0 = t0;
    wp_tl[i].dur = t1 - t0;
    wp_tl[i].code = (u32)thread << 8 | (u32)kind;
    wp_tl[i].arg = arg;
}
void kh1_wp_wait(int thread, int reason, u32 site, u32 t0, u32 t1, u32 asleep) {
    WpAcc *a;
    if (!kh1_wp_on) return;
    if (thread < 0) thread = wp_self();
    a = &wp_acc[thread][reason];
    __atomic_fetch_add(&a->us, t1 - t0, __ATOMIC_RELAXED);
    __atomic_fetch_add(&a->asleep, asleep, __ATOMIC_RELAXED);
    __atomic_fetch_add(&a->n, 1, __ATOMIC_RELAXED);
    if (reason <= KH1_WP_RECQ) {
        WpSite *t = wp_sites[reason];
        int i;
        for (i = 0; i < WP_SITES - 1 && t[i].site && t[i].site != site; i++) ;
        t[i].site = site; /* (full: the last slot takes the rest under the last caller's name) */
        __atomic_fetch_add(&t[i].us, t1 - t0, __ATOMIC_RELAXED);
        __atomic_fetch_add(&t[i].n, 1, __ATOMIC_RELAXED);
    }
    kh1_wp_mark(thread, reason, t0, t1, site);
}
void kh1_wp_take(int thread, u32 *us, u32 *asleep, u32 *n) {
    int r;
    for (r = 0; r < KH1_WP_REASONS; r++) {
        WpAcc *a = &wp_acc[thread][r];
        us[r] = __atomic_exchange_n(&a->us, 0, __ATOMIC_RELAXED);
        asleep[r] = __atomic_exchange_n(&a->asleep, 0, __ATOMIC_RELAXED);
        n[r] = __atomic_exchange_n(&a->n, 0, __ATOMIC_RELAXED);
    }
}
int kh1_wp_sites_take(int reason, u32 *site, u32 *us, u32 *n, int max) {
    WpSite *t = wp_sites[reason];
    int i, k = 0;
    for (i = 0; i < WP_SITES && t[i].site; i++) {
        u32 u = __atomic_exchange_n(&t[i].us, 0, __ATOMIC_RELAXED), c = __atomic_exchange_n(&t[i].n, 0, __ATOMIC_RELAXED);
        if (c && k < max) {
            site[k] = t[i].site;
            us[k] = u;
            n[k++] = c;
        }
    }
    return k;
}
void kh1_wp_tl_start(void) {
    if (!kh1_wp_on || LOAD(wp_tl_st)) return;
    STORE(wp_tl_n, 0);
    STORE(wp_tl_t0, clock_us());
    STORE(wp_tl_st, 1);
}
int kh1_wp_tl_state(void) { return LOAD(wp_tl_st); }
void kh1_wp_tl_stop_after(u32 us) {
    if (LOAD(wp_tl_st) == 1 && clock_us() - LOAD(wp_tl_t0) > us) STORE(wp_tl_st, 2);
}
u32 kh1_wp_tl_get(u32 i, u32 *t0, u32 *dur, u32 *thread, u32 *kind, u32 *arg) {
    u32 n = LOAD(wp_tl_n);
    if (n > KH1_WP_TL) n = KH1_WP_TL;
    if (i < n) {
        *t0 = wp_tl[i].t0 - LOAD(wp_tl_t0);
        *dur = wp_tl[i].dur;
        *thread = wp_tl[i].code >> 8;
        *kind = wp_tl[i].code & 0xFF;
        *arg = wp_tl[i].arg;
    }
    return n;
}
void kh1_wp_tl_done(void) { STORE(wp_tl_st, 0); }

/* ---- either queue's two sides ---- */
/* 2026-11-14 (docs/native-plan.md "The game thread's port work in Traverse Town"; config.txt qwake=, host
 * KH1_HOST_QWAKE; 1 the default): a producer asleep in q_wait_tail was woken after every op the consumer ran, whatever
 * position it waited for: a kernel signal on the consumer's side (the GPU thread's, while the GS worker waits for the
 * frame before to be recorded: 682 ms of each 2 s in Traverse Town's First District) and on the producer's a wake,
 * SPINS polls and a sleep again, until the op it wanted had run.  Now only once the tail has reached the position it
 * waits for (want, set before psleeps; within a ring of the tail while it sleeps, so the signed difference holds).
 * The order is the wait's own: the producer sets psleeps and tests the tail again before it sleeps, the consumer
 * stores the tail and then reads psleeps, so the op that reaches want either is seen by the producer or sees it
 * asleep.  0: woken after every op, as before.  Counted for the log: signals sent, and ops that sent none */
int kh1_gsq_qwake = 1;
volatile u32 kh1_gsq_wake_n[3], kh1_gsq_wake_kept[3]; /* the GS queue, the recording queue, the walk queue */
static int q_index(const KH1Q *q) { return q == &gsq ? 0 : q == &recq ? 1 : 2; }
static void q_wake_producer(KH1Q *q) {
    if (LOAD(q->psleeps)) {
        int i = q_index(q);
        if (kh1_gsq_qwake && (s32)(LOAD(q->tail) - LOAD(q->want)) < 0) {
            kh1_gsq_wake_kept[i]++;
            return;
        }
        STORE(q->psleeps, 0);
        q->pwake();
        kh1_gsq_wake_n[i]++;
    }
}

/* session 147b: the GS worker's time by op function, for the Vita's watchdog (kh1_gsq_ops_take); the watchdog's
 * take races the worker's adds, so a window's numbers can be a few ops off */
typedef struct { u32 fn, us, n; } KH1QOp;
u32 kh1_gsq_cur_fn; /* 2026-12-18 (lkop2, 0.4.42): the GS queue's op running now (its function's address) */
static KH1QOp ops[KH1_GSQ_OPS], rops[KH1_GSQ_OPS]; /* 2026-11-03: rops, the recording queue's (the GPU thread's) */
static void op_add(KH1QOp *t, u32 fn, u32 us) {
    u32 i;
    for (i = 0; i < KH1_GSQ_OPS && t[i].fn && t[i].fn != fn; i++) ;
    if (i == KH1_GSQ_OPS) i = KH1_GSQ_OPS - 1; /* full: the last slot takes the rest */
    if (!t[i].fn) t[i].fn = fn;
    t[i].us += us;
    t[i].n++;
}
static int ops_take(KH1QOp *t, u32 *fn, u32 *us, u32 *n) {
    int i, k = 0;
    for (i = 0; i < KH1_GSQ_OPS && t[i].fn; i++, k++) {
        fn[i] = t[i].fn;
        us[i] = t[i].us;
        n[i] = t[i].n;
        t[i].us = t[i].n = 0;
    }
    return k;
}
int kh1_gsq_ops_take(u32 *fn, u32 *us, u32 *n) { return ops_take(ops, fn, us, n); }
int kh1_recq_ops_take(u32 *fn, u32 *us, u32 *n) { return ops_take(rops, fn, us, n); }
u32 kh1_recq_timed; /* the recording op running now is the one in 8 timed (its parts may time themselves, x8): its
                     * number (odd), 0 when not timed */
static u32 rq_seq;

/* 2026-11-01: prof times 1 op in GSQ_SAMPLE (and counts the time GSQ_SAMPLE times): the two clock reads an op cost
 * ~0.68 us each on a Vita, ~80 ms of the worker's 2.1 s window at ~60 K ops (fps-next 9a95cf9 log).  The op is
 * picked by a cheap LCG's top bits, not every 8th, so a repeating op pattern cannot alias with the sample.  The
 * counts (n) stay exact; the times are estimates, good to a few percent for an op run a few hundred times a
 * window. */
#define GSQ_SAMPLE 8

/* the consumer: runs the ops from *t up to h, moving tail after each (prof: ops sampled and timed into that table,
 * op_add; each consumer thread its own table and lcg) */
static void q_run(KH1Q *q, u32 *t, u32 h, KH1QOp *prof, u32 *lcg) {
    while (*t != h) {
        const u32 *op = q->ring + (*t & q->mask);
        if (!op[0]) { /* the rest of the ring is unused: the next op is at its start */
            *t += q->mask + 1 - (*t & q->mask);
        } else {
            u32 nqw = op[1], na = op[2], pa = (na + 3) & ~3u, t0 = 0, timed = 0;
            if (prof) {
                *lcg = *lcg * 1664525u + 1013904223u;
                if ((timed = (*lcg >> 29) == 0)) t0 = clock_us(); /* top 3 bits: 1 in 8 */
            }
            if (prof == rops) kh1_recq_timed = timed ? ++rq_seq | 1 : 0; /* a new number each timed op */
            if (&kh1_gsmem_gsprov && kh1_gsmem_gsprov && q == &gsq) kh1_gsmem_prov_fn = op[0]; /* (gsprov: the stores' writer) */
            if (q == &gsq) kh1_gsq_cur_fn = op[0]; /* 2026-12-18 (lkop2, 0.4.42: pipes.c's lookups by op) */
            if (kh1_gsq_guard && q == &gsq) kh1_gsq_guard_fn((KH1GsqFn)(unsigned long)op[0], op + 4, op + 4 + pa, nqw); /* 2026-11-14 (objtex) */
            ((KH1GsqFn)(unsigned long)op[0])(op + 4, op + 4 + pa, nqw);
            if (prof == rops) kh1_recq_timed = 0;
            if (prof) op_add(prof, op[0], timed ? (clock_us() - t0) * GSQ_SAMPLE : 0);
            *t += 4 + pa + nqw * 4;
        }
        STORE(q->tail, *t);
        q_wake_producer(q);
    }
}

/* 2026-11-12 (docs/native-plan.md "Stage 7: the GS ops on the game thread", config gsworker=2, host
 * KH1_HOST_GSWORKER=2): the GS queue with no consumer thread at all: a publish runs the ops published on the producer's own thread (the game thread, or
 * the walker), in the order put, then hands the recording ops they put to the GPU thread as the worker does when it
 * runs dry.  The ring, the joins and kh1_gsq_hold are as with the worker, so every op sees the same data; only the
 * thread differs.  gsq_inline_run guards against an op that publishes (none should) */
static u32 gsq_inline_lcg = 1;
static void q_run(KH1Q *q, u32 *t, u32 h, KH1QOp *prof, u32 *lcg);
static void q_publish(KH1Q *q);
static void gsq_inline_publish(void) {
    u32 t, t0;
    if (gsq_inline_run) return;
    gsq_inline_run = 1;
    t = LOAD(gsq.tail);
    t0 = clock_us();
    while (t != gsq.wpos) { /* an op that put more (none should) has them run too */
        STORE(gsq.head, gsq.wpos);
        gsq.last_op = ~0u;
        q_run(&gsq, &t, gsq.wpos, kh1_vu1_clock ? ops : 0, &gsq_inline_lcg);
    }
    kh1_gsq_us_busy += clock_us() - t0;
    if (kh1_pool_on && kh1_gsq_idle_hook) kh1_gsq_idle_hook();
    if (LOAD(kh1_recq_on)) q_publish(&recq);
    gsq_inline_run = 0;
}

static void q_publish(KH1Q *q) {
    if (q == &gsq && kh1_gsq_inline) {
        STORE(q->head, q->wpos);
        q->last_op = ~0u;
        if (!gsq_inline_run && LOAD(q->tail) != q->wpos) gsq_inline_publish();
        return;
    }
    if (LOAD(q->head) == q->wpos) return;
    STORE(q->head, q->wpos);
    q->last_op = ~0u;
    if (LOAD(*q->csleeps)) {
        STORE(*q->csleeps, 0);
        q->cwake();
    }
}

/* 2026-11-02: whether the consumer's tail has reached want, a position the producer has already put (want <= wpos).
 * Measured back from wpos, not as (s32)(tail - want): the tail is never more than a ring behind wpos, so the test
 * holds for any want up to 2^32 words old.  The signed difference turned negative once want was over 2^31 words
 * behind, and the wait never ended: gsimage.c's load_big waits for the last op that read a kept copy, and a copy
 * last used early in the game (position 0x16e1d48) was reused at the end of the Dive with the tail at 0xa6d13ce0,
 * the game thread asleep in this wait for good (the Vita's "no vblank since the last" hang, Oct 30 and Nov 2 logs).
 * A want more than 2^32 words old reads as recent and only costs a wait for the ops put so far, which always ends */
static int q_reached(const KH1Q *q, u32 want) {
    return q->wpos - LOAD(q->tail) <= q->wpos - want;
}

/* waits until the consumer's tail reaches at least want (words past it free, or everything done); the ops
 * put so far are published first, so the consumer can get there.  The producer's call only (wpos is its own) */
static void q_wait_tail(KH1Q *q, u32 want) {
    u32 spin, t0, ws = 0, t1;
    if (q_reached(q, want)) return;
    if (q == &gsq && gsq_inline_run) return; /* an op waiting on the ops around it: nothing can run them */
    q_publish(q);
    t0 = clock_us();
    (*q->waits)++;
    q->want = want;
    q->waiting = 1;
    for (;;) {
        for (spin = 0; spin < SPINS && !q_reached(q, want); spin++) ;
        if (q_reached(q, want)) break;
        STORE(q->psleeps, 1);
        if (!q_reached(q, want)) {
            u32 s0 = kh1_wp_on ? clock_us() : 0;
            q->pwait();
            if (kh1_wp_on) ws += clock_us() - s0;
        }
        STORE(q->psleeps, 0);
    }
    q->waiting = 0;
    t1 = clock_us();
    *q->us_wait += t1 - t0;
    if (kh1_wp_on && (q == &gsq || q == &recq)) kh1_wp_wait(-1, q == &gsq ? KH1_WP_GSQ : KH1_WP_RECQ, q->site, t0, t1, ws);
}

/* room for n contiguous words at wpos (a wrap marker and the wait for the consumer as needed) */
static void q_room(KH1Q *q, u32 n) {
    u32 size = q->mask + 1, end = size - (q->wpos & q->mask);
    q->site = 1; /* (waitprof: a wait here is for room) */
    if (end < n) {
        q_wait_tail(q, q->wpos + end - size); /* the marker's word must be free too */
        q->ring[q->wpos & q->mask] = 0;
        q->wpos += end;
        q->last_op = ~0u;
    }
    if (q->wpos + n - LOAD(q->tail) > size) q_wait_tail(q, q->wpos + n - size);
}

/* bytes of data (the op's qwords padded with zeros), joining the last op when join is set */
static void q_put(KH1Q *q, KH1GsqFn fn, const u32 *args, u32 nargs, const void *data, u32 bytes, int join) {
    u32 nqw = (bytes + 15) / 16, pa = (nargs + 3) & ~3u, n = 4 + pa + nqw * 4, i, *op;
    /* the last op again with more data: its data grows in place when it is the ring's last words */
    if (join && q->last_op != ~0u && nqw) {
        op = q->ring + (q->last_op & q->mask);
        if (op[0] == (u32)(unsigned long)fn && op[2] == nargs && (q->last_op & q->mask) + 4 + pa + (op[1] + nqw) * 4 <= q->mask + 1 &&
            q->wpos + nqw * 4 - LOAD(q->tail) <= q->mask + 1) {
            for (i = 0; i < nargs && op[4 + i] == args[i]; i++) ;
            if (i == nargs) {
                memcpy(q->ring + (q->wpos & q->mask), data, nqw * 16);
                op[1] += nqw;
                q->wpos += nqw * 4;
                /* 2026-11-07: kh1_gsq_hold (a PATH2 IMAGE packet still coming) keeps the op open past PUBLISH, so
                 * the worker gets the packet whole; never past a quarter of the ring */
                if (q->wpos - LOAD(q->head) >= (kh1_gsq_hold && q == &gsq ? (q->mask + 1) / 4 : PUBLISH)) q_publish(q);
                return;
            }
        }
    }
    if (n > (q->mask + 1) / 2) { /* larger than the ring can take: run it here, the consumer idle */
        q->site = 1;
        q_wait_tail(q, q->wpos);
        fn(args, (const u32 *)data, nqw);
        return;
    }
    q_room(q, n);
    op = q->ring + (q->wpos & q->mask);
    op[0] = (u32)(unsigned long)fn;
    op[1] = nqw;
    op[2] = nargs;
    op[3] = 0;
    for (i = 0; i < nargs; i++) op[4 + i] = args[i];
    if (nqw) {
        op[4 + pa + nqw * 4 - 1] = op[4 + pa + nqw * 4 - 2] = op[4 + pa + nqw * 4 - 3] = op[4 + pa + nqw * 4 - 4] = 0;
        memcpy(op + 4 + pa, data, bytes);
    }
    q->last_op = join ? q->wpos : ~0u;
    q->wpos += n;
    if (q->wpos - LOAD(q->head) >= (kh1_gsq_hold && join && q == &gsq ? (q->mask + 1) / 4 : PUBLISH)) q_publish(q);
}

static int q_init(KH1Q *q, u32 bytes) {
    if (sizeof(void *) != 4 || bytes & (bytes - 1)) return -1; /* fn is kept in a word */
    q->ring = (u32 *)malloc(bytes);
    if (!q->ring) return -1;
    q->mask = bytes / 4 - 1;
    q->last_op = ~0u;
    return 0;
}

/* ---- the GS worker ---- */
/* 2026-12-14 (gsmem.c kh1_gsmem_read_rect_src): 1 on the GS worker's own thread (the recording also runs inline on
 * the game thread for the native ops, while the worker changes the source bindings) */
static volatile unsigned long wk_id;
int kh1_gsq_on_worker(void) { return LOAD(wk_id) && wp_me() == LOAD(wk_id); }
static void worker(void) {
    u32 t = LOAD(gsq.tail), lcg = 1;
    STORE(wk_id, wp_me());
    kh1_wp_thread(KH1_WP_WORKER);
    for (;;) {
        kh1_profile_cpu_tick(1);
        u32 h = LOAD(gsq.head), spin, t0;
        if (t == h) {
            u32 i0 = kh1_wp_on ? clock_us() : 0;
            for (spin = 0; spin < SPINS && (h = LOAD(gsq.head)) == t; spin++) ;
            if (h == t) {
                /* 2026-11-01: with the pool (natref), the recording ops put so far go to the GPU thread first: a pool
                 * free among them may be what the game thread waits for */
                if (kh1_pool_on) {
                    if (kh1_gsq_idle_hook) kh1_gsq_idle_hook();
                    if (LOAD(kh1_recq_on)) q_publish(&recq);
                }
                STORE(worker_sleeps, 1);
                if (LOAD(gsq.head) == t) {
                    u32 s0 = kh1_wp_on ? clock_us() : 0, s1;
                    sem_wait(0);
                    if (kh1_wp_on) {
                        s1 = clock_us();
                        kh1_wp_wait(KH1_WP_WORKER, KH1_WP_IDLE, 0, i0, s1, s1 - s0);
                    }
                }
                STORE(worker_sleeps, 0);
                continue;
            }
        }
        t0 = clock_us();
        q_run(&gsq, &t, h, kh1_vu1_clock ? ops : 0, &lcg);
        kh1_gsq_us_busy += clock_us() - t0;
    }
}

static void gsq_cwake(void) { sem_post(0); }
static void gsq_pwait(void) { sem_wait(1); }
static void gsq_pwake(void) { sem_post(1); }

/* 2026-11-22 (natmapop, gsqueue.h kh1_gsq_pend): the producer's held ops put before anything else touches the queue */
void (*kh1_gsq_pend)(void);
#define GSQ_PEND()                                                                                                     \
    do {                                                                                                               \
        if (kh1_gsq_pend) {                                                                                            \
            void (*f_)(void) = kh1_gsq_pend;                                                                           \
            kh1_gsq_pend = 0;                                                                                          \
            f_();                                                                                                      \
        }                                                                                                              \
    } while (0)

void kh1_gsq_flush(void) {
    GSQ_PEND();
    if (kh1_gsq_on) q_publish(&gsq);
}

void kh1_gsq_sync(void) {
    GSQ_PEND();
    gsq.site = (u32)(unsigned long)__builtin_return_address(0);
    if (kh1_gsq_on) q_wait_tail(&gsq, gsq.wpos);
}

u32 kh1_gsq_pos(void) {
    GSQ_PEND();
    return gsq.wpos;
}

/* 2026-11-14 (ppp.c pppref): whether the consumer has run every op put before pos, with no wait (the producer's
 * call, as kh1_gsq_wait; ops put and not yet published count as not run) */
int kh1_gsq_passed(u32 pos) {
    GSQ_PEND();
    return !kh1_gsq_on || q_reached(&gsq, pos);
}

void kh1_gsq_wait(u32 pos) {
    GSQ_PEND();
    gsq.site = (u32)(unsigned long)__builtin_return_address(0);
    if (kh1_gsq_on) q_wait_tail(&gsq, pos);
}

int kh1_gsq_hold; /* 2026-11-07 (gsqueue.h) */
int kh1_gsq_guard;
void (*kh1_gsq_guard_fn)(KH1GsqFn fn, const u32 *args, const u32 *data, u32 nqw);
u32 kh1_gsq_puts, kh1_gsq_put_bytes_n; /* native-plan.md stage 0: ops and bytes the game thread copied into the ring */
void kh1_gsq_put(KH1GsqFn fn, const u32 *args, u32 nargs, const u32 *data, u32 nqw) {
    GSQ_PEND();
    if (!kh1_gsq_on) fn(args, data, nqw);
    else {
        kh1_gsq_puts++;
        kh1_gsq_put_bytes_n += nqw * 16;
        q_put(&gsq, fn, args, nargs, data, nqw * 16, 1);
    }
}

void kh1_gsq_put_bytes(KH1GsqFn fn, const u32 *args, u32 nargs, const void *data, u32 bytes) {
    GSQ_PEND();
    if (!kh1_gsq_on) fn(args, (const u32 *)data, (bytes + 15) / 16);
    else {
        kh1_gsq_puts++;
        kh1_gsq_put_bytes_n += bytes;
        q_put(&gsq, fn, args, nargs, data, bytes, 0);
    }
}

int kh1_gsq_start(u32 bytes) {
    if (kh1_gsq_on) return 0;
    gsq.csleeps = &worker_sleeps;
    gsq.cwake = gsq_cwake;
    gsq.pwait = gsq_pwait;
    gsq.pwake = gsq_pwake;
    gsq.us_wait = &kh1_gsq_us_wait;
    gsq.waits = &kh1_gsq_waits;
    if (q_init(&gsq, bytes)) return -1;
    if (thread_start()) return -1;
    kh1_gsq_on = 1;
    return 0;
}

/* ---- 0.0.19: the walk queue (gsqueue.h's kh1_walkq_*): the game thread puts, the walker runs ---- */
int kh1_walkq_on;
volatile u32 kh1_walkq_us_busy, kh1_walkq_us_wait, kh1_walkq_waits;
static KH1Q walkq = { 0, 0, 0, ~0u };
static volatile int walker_sleeps;
/* the walker's jobs from *t up to h: q_run's, with the GS queue published before each job's tail moves, so a game
 * thread that has seen the tail reach its put (kh1_walkq_sync) finds the GS queue all its own: the walker touches it
 * no more until the next job */
static void wk_run(u32 *t, u32 h) {
    while (*t != h) {
        const u32 *op = walkq.ring + (*t & walkq.mask);
        if (!op[0]) *t += walkq.mask + 1 - (*t & walkq.mask);
        else {
            u32 nqw = op[1], pa = (op[2] + 3) & ~3u;
            ((KH1GsqFn)(unsigned long)op[0])(op + 4, op + 4 + pa, nqw);
            *t += 4 + pa + nqw * 4;
        }
        if (kh1_gsq_on) q_publish(&gsq);
        STORE(walkq.tail, *t);
        q_wake_producer(&walkq);
    }
}
static void walker(void) {
    u32 t = LOAD(walkq.tail);
    for (;;) {
        u32 h = LOAD(walkq.head), spin, t0;
        if (t == h) {
            for (spin = 0; spin < SPINS && (h = LOAD(walkq.head)) == t; spin++) ;
            if (h == t) {
                STORE(walker_sleeps, 1);
                if (LOAD(walkq.head) == t) wk_sem_wait(0);
                STORE(walker_sleeps, 0);
                continue;
            }
        }
        t0 = clock_us();
        wk_run(&t, h);
        kh1_walkq_us_busy += clock_us() - t0;
    }
}
static void walkq_cwake(void) { wk_sem_post(0); }
static void walkq_pwait(void) { wk_sem_wait(1); }
static void walkq_pwake(void) { wk_sem_post(1); }

int kh1_walkq_start(u32 bytes, u32 mask) {
    int r;
    if (kh1_walkq_on) return 0;
    if (!kh1_gsq_on) return -1;
    walkq.csleeps = &walker_sleeps;
    walkq.cwake = walkq_cwake;
    walkq.pwait = walkq_pwait;
    walkq.pwake = walkq_pwake;
    walkq.us_wait = &kh1_walkq_us_wait;
    walkq.waits = &kh1_walkq_waits;
    if (q_init(&walkq, bytes)) return -1;
    wk_note_producer();
    if ((r = wk_thread_start(mask)) != 0) return r;
    STORE(kh1_walkq_on, 1);
    return 0;
}

/* each job published at once: a walk is the walker's work for a while, so it starts on it now */
void kh1_walkq_put(KH1GsqFn fn, const u32 *args, u32 nargs, const void *data, u32 bytes) {
    if (!kh1_walkq_on) {
        fn(args, (const u32 *)data, (bytes + 15) / 16);
        return;
    }
    q_put(&walkq, fn, args, nargs, data, bytes, 0);
    q_publish(&walkq);
}

u32 kh1_walkq_pos(void) { return walkq.wpos; }

int kh1_walkq_producer(void) { return !kh1_walkq_on || wk_is_producer(); }

void kh1_walkq_wait(u32 pos) {
    if (kh1_walkq_on) q_wait_tail(&walkq, pos);
}

/* every job put so far run, and what they put published to the GS worker: the GS queue and the pool are then the
 * game thread's to put into until the next walkq put */
void kh1_walkq_sync(void) {
    if (kh1_walkq_on) q_wait_tail(&walkq, walkq.wpos);
}

/* ---- session 142: the GPU frame's thread (gsqueue.h's kh1_gpuq_*); session 145: two jobs may wait; session 146:
 * it runs the recording queue's ops too, a posted job first ---- */
int kh1_gpuq_on;
volatile u32 kh1_gpuq_us_busy, kh1_gpuq_us_wait, kh1_gpuq_waits;
static KH1GsqFn gq_fn[2];
static u32 gq_args[2][KH1_GPUQ_ARGS];
static volatile u32 gq_posted, gq_done;
static volatile int gq_worker_sleeps, gq_waiter_sleeps, gq_waiting;

volatile u32 kh1_recq_us_busy, kh1_recq_us_wait, kh1_recq_waits;

/* 2026-11-11 (stage 7): with kh1_gsq_gq the GS queue's ops are this thread's third kind of work, after a posted job and
 * the recording queue's ops (gt: its tail here); they are timed into the GS worker's counts (kh1_gsq_us_busy, ops) */
static int gq_more(u32 seen, u32 rt, u32 gt) {
    return LOAD(gq_posted) != seen || (LOAD(recq_gq) && LOAD(recq.head) != rt) || (LOAD(kh1_gsq_gq) && LOAD(gsq.head) != gt);
}
static void gq_worker(void) {
    u32 seen = 0, rt = 0, gt = 0, lcg = 1, glcg = 1;
    kh1_wp_thread(KH1_WP_GPU);
    for (;;) {
        kh1_profile_cpu_tick(2);
        u32 spin, t0, h, i0 = kh1_wp_on ? clock_us() : 0;
        for (spin = 0; spin < SPINS && !gq_more(seen, rt, gt); spin++) ;
        if (LOAD(gq_posted) != seen) {
            t0 = clock_us();
            gq_fn[seen & 1](gq_args[seen & 1], 0, 0);
            kh1_gpuq_us_busy += clock_us() - t0;
            seen++;
            STORE(gq_done, seen);
            if (LOAD(gq_waiter_sleeps)) {
                STORE(gq_waiter_sleeps, 0);
                gq_sem_post(1);
            }
            continue;
        }
        if (LOAD(recq_gq) && (h = LOAD(recq.head)) != rt) {
            t0 = clock_us();
            q_run(&recq, &rt, h, kh1_vu1_clock ? rops : 0, &lcg); /* 2026-11-03: timed by op too */
            kh1_recq_us_busy += clock_us() - t0;
            continue;
        }
        if (LOAD(kh1_gsq_gq) && (h = LOAD(gsq.head)) != gt) {
            t0 = clock_us();
            q_run(&gsq, &gt, h, kh1_vu1_clock ? ops : 0, &glcg);
            kh1_gsq_us_busy += clock_us() - t0;
            continue;
        }
        /* as the GS worker before it sleeps: with the pool (natref), a free held back may be what the game waits for */
        if (LOAD(kh1_gsq_gq) && kh1_pool_on && kh1_gsq_idle_hook) kh1_gsq_idle_hook();
        STORE(gq_worker_sleeps, 1);
        if (!gq_more(seen, rt, gt)) {
            u32 s0 = kh1_wp_on ? clock_us() : 0, s1;
            gq_sem_wait(0);
            if (kh1_wp_on) {
                s1 = clock_us();
                kh1_wp_wait(KH1_WP_GPU, KH1_WP_IDLE, 0, i0, s1, s1 - s0);
            }
        }
        STORE(gq_worker_sleeps, 0);
    }
}

/* returns once at most `left` jobs are posted and not yet ended */
static void gq_wait_left(u32 left) {
    u32 spin, t0, ws = 0, t1;
    if (LOAD(gq_posted) - LOAD(gq_done) <= left) return;
    t0 = clock_us();
    kh1_gpuq_waits++;
    gq_waiting = 1;
    for (;;) {
        for (spin = 0; spin < SPINS && LOAD(gq_posted) - LOAD(gq_done) > left; spin++) ;
        if (LOAD(gq_posted) - LOAD(gq_done) <= left) break;
        STORE(gq_waiter_sleeps, 1);
        if (LOAD(gq_posted) - LOAD(gq_done) > left) {
            u32 s0 = kh1_wp_on ? clock_us() : 0;
            gq_sem_wait(1);
            if (kh1_wp_on) ws += clock_us() - s0;
        }
        STORE(gq_waiter_sleeps, 0);
    }
    gq_waiting = 0;
    t1 = clock_us();
    kh1_gpuq_us_wait += t1 - t0;
    if (kh1_wp_on) kh1_wp_wait(-1, KH1_WP_GPUQ, 0, t0, t1, ws);
}

void kh1_gpuq_wait(void) {
    if (kh1_gpuq_on) gq_wait_left(0);
}

void kh1_gpuq_put(KH1GsqFn fn, const u32 *args, u32 nargs) {
    u32 i, p;
    if (!kh1_gpuq_on) {
        fn(args, 0, 0);
        return;
    }
    gq_wait_left(1); /* a slot free: the job before may still run */
    p = LOAD(gq_posted);
    gq_fn[p & 1] = fn;
    for (i = 0; i < nargs && i < KH1_GPUQ_ARGS; i++) gq_args[p & 1][i] = args[i];
    STORE(gq_posted, p + 1);
    if (LOAD(gq_worker_sleeps)) {
        STORE(gq_worker_sleeps, 0);
        gq_sem_post(0);
    }
}

int kh1_gpuq_start(void) {
    if (kh1_gpuq_on) return 0;
    if (gq_thread_start()) return -1;
    kh1_gpuq_on = 1;
    return 0;
}

/* 2026-11-11 (docs/native-plan.md "Stage 7: the GS worker retired"): the GS queue with no worker thread: its ops run on
 * the GPU frame's thread (kh1_gpuq_start first), between that thread's jobs, in the order put.  The producer's side is
 * as before (puts, syncs and waits); the consumer's sleep and wake are the GPU thread's */
static void gsq_gq_cwake(void) { gq_sem_post(0); }
int kh1_gsq_start_gq(u32 bytes) {
    if (kh1_gsq_on) return 0;
    if (!kh1_gpuq_on) return -1;
    gsq.csleeps = &gq_worker_sleeps;
    gsq.cwake = gsq_gq_cwake;
    gsq.pwait = gsq_pwait;
    gsq.pwake = gsq_pwake;
    gsq.us_wait = &kh1_gsq_us_wait;
    gsq.waits = &kh1_gsq_waits;
    if (sem_make() || q_init(&gsq, bytes)) return -1;
    STORE(kh1_gsq_gq, 1);
    kh1_gsq_on = 1;
    return 0;
}

/* 2026-11-12 (stage 7, gsworker=2): the GS queue with no consumer thread: its ops run on the producer's thread at each
 * publish (gsq_inline_publish).  Needs nothing else started; the recording queue, when on, is the producer's then */
static volatile int inline_sleeps; /* never set: no consumer sleeps */
static void inline_cwake(void) {}
static void inline_pwait(void) {} /* never waited on: a publish runs everything put */
int kh1_gsq_start_inline(u32 bytes) {
    if (kh1_gsq_on) return 0;
    gsq.csleeps = &inline_sleeps;
    gsq.cwake = inline_cwake;
    gsq.pwait = inline_pwait;
    gsq.pwake = inline_cwake;
    gsq.us_wait = &kh1_gsq_us_wait;
    gsq.waits = &kh1_gsq_waits;
    if (q_init(&gsq, bytes)) return -1;
    kh1_gsq_inline = 1;
    kh1_gsq_on = 1;
    return 0;
}

/* ---- session 146: the recording queue (gsqueue.h's kh1_recq_*) ---- */
static void recq_cwake(void) { gq_sem_post(0); }
static void recq_pwait(void) { gq_sem_wait(2); }
static void recq_pwake(void) { gq_sem_post(2); }

/* 2026-11-09 (docs/native-plan.md "Item B"): the recording queue on a thread of its own (kh1_recq_start_thread), so
 * the GPU frame's thread is left the frame's submit (pipes.c's frame op posts it there as a job).  The same loop as the
 * GPU thread's recording part, timed into the same counts */
int kh1_recq_thread;
u32 kh1_recq_mask;
static volatile int rt_sleeps;
static void rt_worker(void) {
    u32 rt = LOAD(recq.tail), lcg = 1;
    for (;;) {
        u32 spin, t0, h = LOAD(recq.head);
        for (spin = 0; spin < SPINS && h == rt; spin++) h = LOAD(recq.head);
        if (h != rt) {
            t0 = clock_us();
            q_run(&recq, &rt, h, kh1_vu1_clock ? rops : 0, &lcg);
            kh1_recq_us_busy += clock_us() - t0;
            continue;
        }
        STORE(rt_sleeps, 1);
        if (LOAD(recq.head) == rt) rt_sem_wait();
        STORE(rt_sleeps, 0);
    }
}
static void rt_cwake(void) { rt_sem_post(); }

static int recq_init(u32 bytes) {
    recq.csleeps = &gq_worker_sleeps;
    recq.cwake = recq_cwake;
    recq.pwait = recq_pwait;
    recq.pwake = recq_pwake;
    recq.us_wait = &kh1_recq_us_wait;
    recq.waits = &kh1_recq_waits;
    return q_init(&recq, bytes);
}

int kh1_recq_start(u32 bytes) {
    if (kh1_recq_on) return 0;
    if (!kh1_gpuq_on) return -1;
    if (recq_init(bytes)) return -1;
    STORE(recq_gq, 1);
    STORE(kh1_recq_on, 1);
    return 0;
}

int kh1_recq_prio; /* 2026-12-18 (recprio; the comment at rt_thread_start) */
int kh1_recq_start_thread(u32 bytes, u32 mask) {
    if (kh1_recq_on) return 0;
    if (!kh1_gpuq_on) return -1;
    if (recq_init(bytes)) return -1;
    recq.csleeps = &rt_sleeps;
    recq.cwake = rt_cwake;
    /* 2026-12-18: on any core the recording keeps the game threads' priority (recprio is for its own core) */
    if (rt_sem_make() == 0 && (rt_thread_start(mask) == 0 || (mask && (kh1_recq_prio = 0, rt_thread_start(mask = 0)) == 0))) {
        kh1_recq_mask = mask; /* 0 when the cores asked for refused the thread and any core took it */
        STORE(kh1_recq_thread, 1);
    } else { /* no thread: the GPU frame's thread runs the ops, as kh1_recq_start */
        recq.csleeps = &gq_worker_sleeps;
        recq.cwake = recq_cwake;
        STORE(recq_gq, 1);
    }
    STORE(kh1_recq_on, 1);
    return 0;
}

/* every op put so far recorded and every frame submit posted so far ended (the producer's call, or any thread's while the
 * producer puts nothing) */
void kh1_recq_drain(void) {
    kh1_recq_sync();
    if (kh1_gpuq_on) gq_wait_left(0);
}

/* waits until *c has reached want (a count another thread moves up: pipes.c's submits ended), naps between polls */
void kh1_q_wait_count(volatile u32 *c, u32 want) {
    u32 spin, t0 = kh1_wp_on ? clock_us() : 0, napped = 0;
    for (;;) {
        for (spin = 0; spin < SPINS && (s32)(LOAD(*c) - want) < 0; spin++) ;
        if ((s32)(LOAD(*c) - want) >= 0) break;
        nap();
        napped = 1;
    }
    if (kh1_wp_on && napped) {
        u32 t1 = clock_us();
        kh1_wp_wait(-1, KH1_WP_COUNT, 0, t0, t1, t1 - t0);
    }
}

/* 2026-11-27 (pipes.c grspan): called before every put while set (an open run of w_grec's primitives kept past its
 * op is put first, so it keeps its place before whatever any other op records); it clears itself */
void (*kh1_recq_before)(void);
u32 kh1_recq_puts; /* (2026-11-27: the puts so far, with or without the queue: pipes.c's CLUT counts) */
/* 2026-12-01 (dmawalk.c grecrep's measure): when set, every put's function, args and data mixed into it */
u32 *kh1_recq_tap;
void kh1_recq_put(KH1GsqFn fn, const u32 *args, u32 nargs, const u32 *data, u32 nqw) {
    if (kh1_recq_before) kh1_recq_before();
    if (kh1_recq_tap) {
        u32 h = *kh1_recq_tap, i;
        h = (h ^ (u32)(unsigned long)fn) * 16777619u;
        for (i = 0; i < nargs; i++) h = (h ^ args[i]) * 16777619u;
        for (i = 0; i < nqw * 4; i++) h = (h ^ data[i]) * 16777619u;
        *kh1_recq_tap = h ^ nqw;
    }
    kh1_recq_puts++;
    if (!kh1_recq_on) fn(args, data, nqw);
    else q_put(&recq, fn, args, nargs, data, nqw * 16, 1);
}

void kh1_recq_sync(void) {
    recq.site = (u32)(unsigned long)__builtin_return_address(0);
    if (kh1_recq_on) q_wait_tail(&recq, recq.wpos);
}

/* 2026-10-31: the queue's position after the ops put so far, a wait until the ops before a position have run, and
 * the ops put so far handed to the thread (pipes.c's frame op on the GPU thread) */
u32 kh1_recq_pos(void) { return recq.wpos; }

void kh1_recq_wait(u32 pos) {
    recq.site = (u32)(unsigned long)__builtin_return_address(0);
    if (kh1_recq_on) q_wait_tail(&recq, pos);
}

void kh1_recq_flush(void) {
    if (kh1_recq_on) q_publish(&recq);
}

/* session 149: the queues' state, for the Vita's watchdog when no frame has ended in its window (3d-zq froze at a
 * scene change with the game thread's time all "the rest": a wait that never ends is counted only when it does) */
int snprintf(char *, __SIZE_TYPE__, const char *, ...);
void kh1_gsq_state(char *b, int n) {
    snprintf(b, (__SIZE_TYPE__)n, "gsq head %x tail %x wpos %x%s%x, worker %s; gpu jobs %u posted %u ended%s, "
             "thread %s; recq head %x tail %x wpos %x%s%x%s",
             LOAD(gsq.head), LOAD(gsq.tail), gsq.wpos, gsq.waiting ? ", waited for until " : " ", gsq.waiting ? gsq.want : 0,
             LOAD(worker_sleeps) ? "asleep" : "awake", LOAD(gq_posted), LOAD(gq_done), gq_waiting ? " (waited for)" : "",
             LOAD(gq_worker_sleeps) ? "asleep" : "awake", LOAD(recq.head), LOAD(recq.tail), recq.wpos,
             recq.waiting ? ", waited for until " : " ", recq.waiting ? recq.want : 0,
             !kh1_recq_thread ? "" : LOAD(rt_sleeps) ? ", rec thread asleep" : ", rec thread awake");
}

/* ---- 2026-11-01: the pool for data handed on by reference (gsqueue.h's kh1_pool_*) ---- */
volatile u32 kh1_pool_us_wait, kh1_pool_waits;
static u32 (*pool)[4], pool_mask, pool_w; /* qwords; the writer's position */
static volatile u32 pool_freed;             /* the freer's: everything before it is free */

int kh1_pool_start(u32 bytes) {
    if (kh1_pool_on) return 0;
    if (bytes & (bytes - 1) || bytes < 4096) return -1;
    pool = (u32(*)[4])malloc(bytes);
    if (!pool) return -1;
    pool_mask = bytes / 16 - 1;
    kh1_pool_on = 1;
    return 0;
}

/* waits until the freer has passed want (the GS queue published first, so the worker can get there) */
static void pool_wait(u32 want) {
    u32 spin, t0;
    if ((s32)(LOAD(pool_freed) - want) >= 0) return;
    kh1_gsq_flush();
    t0 = clock_us();
    kh1_pool_waits++;
    for (;;) {
        for (spin = 0; spin < SPINS && (s32)(LOAD(pool_freed) - want) < 0; spin++) ;
        if ((s32)(LOAD(pool_freed) - want) >= 0) break;
        nap();
    }
    {
        u32 t1 = clock_us();
        kh1_pool_us_wait += t1 - t0;
        if (kh1_wp_on) kh1_wp_wait(-1, KH1_WP_POOL, 0, t0, t1, t1 - t0);
    }
}

u32 *kh1_pool_get(u32 nqw, u32 *end) {
    u32 size = pool_mask + 1, at = pool_w & pool_mask, *p;
    if (!kh1_pool_on || !nqw || nqw > size / 4) return 0;
    if (size - at < nqw) pool_w += size - at; /* never wraps: the rest of the ring is skipped (freed with what follows) */
    pool_wait(pool_w + nqw - size);
    p = pool[pool_w & pool_mask];
    pool_w += nqw;
    *end = pool_w;
    return p;
}

/* 2026-11-01 (natchain): room for up to maxqw, the position not moved until kh1_pool_take says how much was written */
u32 *kh1_pool_room(u32 maxqw) {
    u32 size = pool_mask + 1, at = pool_w & pool_mask;
    if (!kh1_pool_on || !maxqw || maxqw > size / 4) return 0;
    if (size - at < maxqw) pool_w += size - at; /* as kh1_pool_get */
    pool_wait(pool_w + maxqw - size);
    return pool[pool_w & pool_mask];
}
u32 kh1_pool_take(u32 nqw) {
    pool_w += nqw;
    return pool_w;
}

void kh1_pool_free(u32 end) {
    if ((s32)(end - LOAD(pool_freed)) > 0) STORE(pool_freed, end);
}
