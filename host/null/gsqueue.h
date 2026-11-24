/* The GS side on a worker thread (session 141, host/null/gsqueue.c, docs/vita-build.md "On a real Vita:
 * speed"): the game thread hands the GS model's work (the GIF streams' decode in host/null/dmawalk.c, the
 * register file host/null/gsregs.c, GS memory host/null/gsmem.c and the GPU command recorder
 * host/null/pipes.c) to one worker thread through an ordered queue, so it runs alongside the game's own
 * code and the VIF1 / VU1 programs.  Each op is a function, up to 7 argument words and a copy of its data
 * qwords; the worker runs the ops in the order they were put.  Anything on the game thread that reads GS
 * state first calls kh1_gsq_sync.  Off (kh1_gsq_on 0) every op runs at once on the caller's thread, as
 * before.  Not part of the PS2 build. */
#ifndef KH1_HOST_GSQUEUE_H
#define KH1_HOST_GSQUEUE_H

typedef void (*KH1GsqFn)(const u32 *args, const u32 *data, u32 nqw);

/* 1 once kh1_gsq_start has made the worker */
extern int kh1_gsq_on;
/* makes the queue (bytes of ring, a power of two) and its worker; 0 when it runs */
int kh1_gsq_start(u32 bytes);
/* 2026-11-11 (docs/native-plan.md "Stage 7: the GS worker retired", config.txt gsworker=0, host KH1_HOST_GSWORKER=0):
 * the queue made with no worker thread: its ops run on the GPU frame's thread (kh1_gpuq_start first), between that
 * thread's jobs.  The producer's side is unchanged.  kh1_gsq_gq is then 1 */
extern int kh1_gsq_gq;
int kh1_gsq_start_gq(u32 bytes);
/* 2026-11-12 (docs/native-plan.md "Stage 7: the GS ops on the game thread", config.txt gsworker=2, host
 * KH1_HOST_GSWORKER=2): the queue made with no consumer thread: each publish (every few KiB, kh1_gsq_flush, a sync
 * or a wait) runs the ops put so far on the producer's thread, in order, with the same joins and holds as the
 * worker's.  The recording ops they put go to the GPU thread (kh1_recq), the producer's now.  kh1_gsq_inline is then 1 */
extern int kh1_gsq_inline;
int kh1_gsq_start_inline(u32 bytes);
/* fn(args, data, nqw) on the worker after every op put before it; data (nqw qwords) is copied, so the
 * caller may change it at once.  An op put right after one of the same fn and args, still unpublished,
 * joins it (fn then sees both ops' data as one).  Runs fn at once when the queue is off. */
void kh1_gsq_put(KH1GsqFn fn, const u32 *args, u32 nargs, const u32 *data, u32 nqw);
/* 2026-11-07 (docs/native-plan.md "PATH2's split images joined"): set by the producer while a joined op's data is a
 * GIF IMAGE packet still coming (dmawalk.c direct_qwords, config p2join=): the op is not published every few KiB, so
 * it reaches the worker whole (up to a quarter of the ring) */
/* 2026-11-14 (objtex, dmawalk.c): while kh1_gsq_guard is set, the GS queue's consumer calls kh1_gsq_guard_fn with each
 * op (its function, arguments and data) before it runs the op (an object texture waiting in its file is uploaded before any op that could
 * read or write GS memory) */
extern int kh1_gsq_guard;
extern void (*kh1_gsq_guard_fn)(KH1GsqFn fn, const u32 *args, const u32 *data, u32 nqw);
extern int kh1_gsq_hold;
/* the same with data of any length (copied, then padded with zeros to whole qwords; never joined): fn
 * reads the length from its arguments */
void kh1_gsq_put_bytes(KH1GsqFn fn, const u32 *args, u32 nargs, const void *data, u32 bytes);
/* the queue's position after the ops put so far, and a wait until the worker has run every op before a
 * position (kh1_gsq_wait(kh1_gsq_pos()) is kh1_gsq_sync): the Vita's vblank keeps one frame in flight */
u32 kh1_gsq_pos(void);
void kh1_gsq_wait(u32 pos);
int kh1_gsq_passed(u32 pos); /* 2026-11-14: kh1_gsq_wait's test with no wait: 1 when every op put before pos has run */
/* the ops put so far handed to the worker (put publishes on its own every few KiB) */
void kh1_gsq_flush(void);
/* returns once every op put so far has run: the GS model is then the game thread's to read or change
 * until the next put */
void kh1_gsq_sync(void);
/* 2026-11-22 (natmapop, dmawalk.c nmo_*): set by the producer while it holds ops not yet put (a map chain's DIRECTs,
 * PATH1 marks and payloads, put as one op); every put, flush, sync, wait and position call first clears it and calls
 * it, so the held ops go on the queue before anything else and in their place */
extern void (*kh1_gsq_pend)(void);

/* the watchdog's counts (host/vita/main.c): microseconds the worker spent running ops, microseconds the
 * game thread waited for it (syncs and a full ring), the syncs that had to wait; kh1_vu1_clock's */
extern volatile u32 kh1_gsq_us_busy, kh1_gsq_us_wait, kh1_gsq_waits;
/* 2026-11-14 (gsqueue.c q_wake_producer; config.txt qwake=, host KH1_HOST_QWAKE): a waiting producer woken only at the
 * position it waits for; the signals sent and the ops that sent none, by queue (GS, recording, walk) */
extern int kh1_gsq_qwake;
extern volatile u32 kh1_gsq_wake_n[3], kh1_gsq_wake_kept[3];
/* session 147b: the worker's time by op function since the last take (up to KH1_GSQ_OPS functions, the last
 * slot also taking any beyond): fn the op's function address (out/vita/kh1.elf's symbols name it), us, n;
 * the count returned, each slot's time and count zeroed */
#define KH1_GSQ_OPS 32 /* gs-native: 12 before, whose last slot (the rest) took ~0.3 s a window under one name */
int kh1_gsq_ops_take(u32 *fn, u32 *us, u32 *n);
int kh1_recq_ops_take(u32 *fn, u32 *us, u32 *n); /* 2026-11-03: the same for the GPU thread's recording ops */
/* 2026-11-03: set while the GPU thread runs a recording op that is timed (1 in 8): its parts' own clocks (pipes.c
 * kh1_pipes_nat_us) time only those, x8, so the untimed ones pay no clock reads */
extern u32 kh1_recq_timed;

/* Session 142 (docs/vita-build.md "The GPU frame on the third core"): one more thread, for the frame's GPU
 * work.  kh1_gpuq_put runs fn(args, 0, 0) on it after the jobs before (session 145: up to two posted and not
 * yet ended; a third put waits for the first), kh1_gpuq_wait returns once every job posted has ended.  Off (kh1_gpuq_on 0) fn
 * runs at once on the caller's thread.  The Vita's runs on the third core (the GS worker on the second) */
#define KH1_GPUQ_ARGS 4
extern int kh1_gpuq_on;
int kh1_gpuq_start(void);
void kh1_gpuq_put(KH1GsqFn fn, const u32 *args, u32 nargs);
void kh1_gpuq_wait(void);
/* microseconds the thread ran jobs, microseconds its callers waited for it, the waits that had to wait */
extern volatile u32 kh1_gpuq_us_busy, kh1_gpuq_us_wait, kh1_gpuq_waits;

/* Session 146 (docs/vita-build.md "The recording on the third core"): a second ordered queue of ops, the
 * gsq's kind (an op put right after one of the same fn and args joins it), whose ops run on the GPU frame's
 * thread between its jobs (a posted job first).  The GS worker puts the command recorder's work there
 * (host/null/pipes.c), so the recording runs beside the worker's GIF decode and GS memory.  kh1_recq_start
 * needs kh1_gpuq_on; off (kh1_recq_on 0) every op runs at once on the caller's thread.  kh1_recq_sync returns
 * once every op put so far has run */
extern int kh1_recq_on;
int kh1_recq_start(u32 bytes);
void kh1_recq_put(KH1GsqFn fn, const u32 *args, u32 nargs, const u32 *data, u32 nqw);
void kh1_recq_sync(void);
/* 2026-10-31 (pipes.c's frame op as a recording op): the queue's position after the ops put so far, a wait until
 * the thread has run every op before a position, and the ops put so far handed to the thread (an op put after a
 * flush never joins one before it) */
u32 kh1_recq_pos(void);
void kh1_recq_wait(u32 pos);
void kh1_recq_flush(void);
/* 2026-11-09 (docs/native-plan.md "Item B", config.txt recthread=, host KH1_HOST_RECTHREAD): the recording queue with
 * a consumer thread of its own instead of the GPU frame's thread (mask: its CPU affinity on the Vita, the fourth core's
 * SCE_KERNEL_CPU_MASK_SYSTEM; refused, any core: kh1_recq_mask then 0).  The GPU frame's thread is then left the jobs:
 * pipes.c's frame op, run on the recording thread, posts the frame's submit there (kh1_gpuq_put) and records the next
 * frame meanwhile.  No thread made: as kh1_recq_start (kh1_recq_thread stays 0).  Either way 0 once the queue runs */
extern int kh1_recq_thread;
extern u32 kh1_recq_mask;
int kh1_recq_start_thread(u32 bytes, u32 mask);
/* flush to here: every recording op put so far run, and every job (the frames' submits) posted so far ended.  The
 * producer's call (the GS worker), or another thread's while the producer puts nothing (the menu's pause).  The GS
 * store from a GPU target (the field menu's background) drains both stages through it */
void kh1_recq_drain(void);
/* waits (spinning, then napping) until *c reaches want: a count another thread moves up */
void kh1_q_wait_count(volatile u32 *c, u32 want);
/* session 149: the three queues' positions, waits and sleeps as a line (the Vita's watchdog, at a stall) */
void kh1_gsq_state(char *b, int n);
/* microseconds the thread ran the queue's ops, microseconds the producer waited for it (room, syncs), the
 * waits that had to wait */
extern volatile u32 kh1_recq_us_busy, kh1_recq_us_wait, kh1_recq_waits;

/* 0.0.19 (dmaasync=, docs/VITAGL-MIGRATION.md "DMA assíncrona"): the walk queue.  The game thread puts the DMA
 * sends' walks (host/null/plat_null.c) and its own GS side work in order here, and a walker thread runs them, so the
 * VIF1 walk with its VU1 programs runs beside the game's code as the PS2's DMA does.  The walker is then the GS
 * queue's (and the pool's) only producer: the game thread calls kh1_walkq_sync before it touches either itself.
 * Off (kh1_walkq_on 0) a put runs fn at once and the rest do nothing.  mask: the walker's CPU affinity (0 any) */
extern int kh1_walkq_on;
int kh1_walkq_start(u32 bytes, u32 mask);
void kh1_walkq_put(KH1GsqFn fn, const u32 *args, u32 nargs, const void *data, u32 bytes);
u32 kh1_walkq_pos(void);
void kh1_walkq_wait(u32 pos);
void kh1_walkq_sync(void);
/* the walker's time running jobs, the game thread's waits for it (microseconds, count) */
extern volatile u32 kh1_walkq_us_busy, kh1_walkq_us_wait, kh1_walkq_waits;
/* 1 on the thread that started the walk queue (its producer, the game thread), or when the queue is off */
int kh1_walkq_producer(void);
/* host/null/plat_null.c: kh1_walkq_sync from the game thread, timed by reason (the watchdog's walker line) */
enum { KH1_WALK_SYNC_PATH, KH1_WALK_SYNC_HERE, KH1_WALK_SYNC_FRAME, KH1_WALK_SYNC_GS, KH1_WALK_SYNC_CD, KH1_WALK_SYNC_OVL };
void kh1_walk_sync(int why);
extern u32 kh1_walk_sync_n[8], kh1_walk_sync_us[8], kh1_walk_here_n;

/* 2026-11-01 (docs/native-plan.md "Native payloads by reference", config.txt natref=): a ring of qwords the game thread
 * writes data into that the GS worker hands on to the GPU thread by reference, so neither queue copies it.  One
 * writer (the game thread: kh1_pool_get), one freer (whoever ran the data's last reader: kh1_pool_free, in order).
 * kh1_pool_get returns room for nqw contiguous qwords (0 when nqw is more than a quarter of the pool) and sets *end
 * to the position after it; kh1_pool_free(end) frees everything before end.  A get that finds no room publishes the
 * GS queue and waits (counted in kh1_pool_us_wait / kh1_pool_waits).  While the pool is on (kh1_pool_on, set by
 * kh1_pool_start) the GS worker publishes the recording queue before it sleeps, so a free put there is never held
 * back while the game thread waits for it */
extern int kh1_pool_on;
/* run on the GS worker before it sleeps while the pool is on (pipes.c: a pool free held back) */
extern void (*kh1_gsq_idle_hook)(void);
int kh1_pool_start(u32 bytes);
u32 *kh1_pool_get(u32 nqw, u32 *end);
void kh1_pool_free(u32 end);
/* 2026-11-01 (natchain): kh1_pool_room waits as kh1_pool_get would for maxqw and returns where they would go without
 * taking them; kh1_pool_take(nqw) takes the first nqw of that room (nqw <= maxqw, no other get or room between) and
 * returns the position after them, kh1_pool_get's *end */
u32 *kh1_pool_room(u32 maxqw);
u32 kh1_pool_take(u32 nqw);
extern volatile u32 kh1_pool_us_wait, kh1_pool_waits;

/* 2026-11-13 (docs/native-plan.md "Traverse Town's waits", config.txt waitprof=; off by default, the Vita's
 * watchdog prints it): each thread's blocked time by what it waited on, a 2 s window.  Every wait in gsqueue.c reports itself
 * (kh1_wp_wait) and the Vita's own waits (the vblank, the GPU's fences, the vitaGL lock, the present) do the same;
 * thread -1 is "whoever calls".  us is the whole wait (the polls before the sleep too), asleep the part spent in the
 * kernel's wait: a thread's window is then its run clock + asleep + the rest (preempted, or a wait not named here).
 * site is the waiter's caller for the queue waits (1: a put that found the ring full).
 * kh1_wp_mark puts one event on the captured timeline (kh1_wp_tl_start: WP_TL events from then, or 2.5 s), which
 * also takes every wait: the per-picture critical path (tools/vita/waitprof.py) */
enum { KH1_WP_GAME, KH1_WP_WORKER, KH1_WP_GPU, KH1_WP_OTHER, KH1_WP_THREADS };
enum {
    KH1_WP_GSQ,    /* the GS queue's tail (a sync, a wait for a position, a full ring) */
    KH1_WP_RECQ,   /* the recording queue's tail */
    KH1_WP_GPUQ,   /* a job on the GPU frame's thread */
    KH1_WP_POOL,   /* room in the pool */
    KH1_WP_COUNT,  /* kh1_q_wait_count (item B's submit count) */
    KH1_WP_IDLE,   /* a consumer with nothing put for it */
    KH1_WP_VBLANK, /* the Vita's vblank */
    KH1_WP_GPUHW,  /* the GPU itself: +0 the frame's start, +1 an upload into a target, +2 a CLUT readback, +3 a blit */
    KH1_WP_VGL = KH1_WP_GPUHW + 4, /* the vitaGL context's lock */
    KH1_WP_SWAP,   /* vglSwapBuffers (its CPU time too: asleep is not known) */
    KH1_WP_REASONS,
    /* the timeline's marks */
    KH1_WP_M_VBL = 32, /* the game's vblank handler begins (arg: the frame) */
    KH1_WP_M_FPUT,     /* the frame op put on the GS queue (arg: its number, bit 31: a whole picture) */
    KH1_WP_M_WFRAME,   /* the frame op on the GS worker (a span; arg as M_FPUT) */
    KH1_WP_M_SUBMIT,   /* the frame's commands on the GPU thread (a span; arg as M_FPUT) */
    KH1_WP_M_PRESENT   /* the present after it (a span; arg: pictures shown so far) */
};
extern int kh1_wp_on;
extern const char *const kh1_wp_names[KH1_WP_REASONS];
u32 kh1_wp_clock(void);
void kh1_wp_thread(int thread); /* the calling thread is `thread` from now */
void kh1_wp_wait(int thread, int reason, u32 site, u32 t0, u32 t1, u32 asleep);
void kh1_wp_mark(int thread, int kind, u32 t0, u32 t1, u32 arg);
/* the watchdog's: a thread's waits since the last take (us, asleep, n: KH1_WP_REASONS each) */
void kh1_wp_take(int thread, u32 *us, u32 *asleep, u32 *n);
/* the queue waits' callers since the last take (up to max; reason KH1_WP_GSQ or KH1_WP_RECQ): the count */
int kh1_wp_sites_take(int reason, u32 *site, u32 *us, u32 *n, int max);
#define KH1_WP_TL 4096
void kh1_wp_tl_start(void);
int kh1_wp_tl_state(void);  /* 0 idle, 1 capturing, 2 captured (kh1_wp_tl_get, then kh1_wp_tl_done) */
void kh1_wp_tl_stop_after(u32 us); /* a capture older than us ends */
u32 kh1_wp_tl_get(u32 i, u32 *t0, u32 *dur, u32 *thread, u32 *kind, u32 *arg); /* the events' count; i's fields */
void kh1_wp_tl_done(void);

#endif
