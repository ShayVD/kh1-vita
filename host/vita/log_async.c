/* 0.0.45: the log written from a thread of its own (config.txt logasync=, on by default).
 *
 * Why: the 0.0.44 log's run went to sleep at the Dive's door and came back with each write to ux0: taking 130-750 ms
 * (the watchdog's `log:` line: 3 writes, 406 / 891 / 1,167 / 2,238 ms a window).  The writes were each caller's own
 * sceIoWrite, so the game thread's line every 60 frames (`frame N, M disc reads`) waited behind the watchdog's on the
 * same file: frames of 385-528 ms (the `cpu:` line's slowest frame), the hitch the user saw.
 *
 * Now every write (vpk_log_write: kh1_vita_log, the watchdog's batch, the game's printf) is copied into a ring under a
 * light lock and a writer thread on core 3, below the sound's priority, writes it out (vpk_log_write_now).  No thread
 * but the writer waits on the card; when the ring is full a line is dropped and counted, and the writer says so.
 * kh1_log_async_sync (kh1_vita_quit) waits until what is queued is written.  The ring's logic is tested on the host
 * (tests/host/log_async_test.c, KH1_LOG_ASYNC_TEST: the lock, the signal and the clock are the test's). */
#include <stdio.h>
#include <string.h>
#include "log_async.h"
#ifndef KH1_LOG_ASYNC_TEST
#include "../../third_party/vita-port-kit/vita/runtime/log/vpk_log.h"
#endif

void vpk_log_write_now(const void *buf, int n);

#define RING (256u * 1024u) /* a power of two */
static char ring[RING];
static volatile unsigned head, tail; /* bytes put and written so far (head under the lock, tail the writer's) */
static volatile unsigned dropped, dropped_lines;
static int on;
static int writer_id = -1;
int kh1_log_async_thread(void) { return writer_id; }

#ifdef KH1_LOG_ASYNC_TEST
void kh1_log_async_test_lock(int on);
void kh1_log_async_test_signal(void);
#define LOCK() kh1_log_async_test_lock(1)
#define UNLOCK() kh1_log_async_test_lock(0)
#define SIGNAL() kh1_log_async_test_signal()
#else
#include <psp2/kernel/threadmgr.h>
static SceKernelLwMutexWork lock;
static SceUID sema = -1;
#define LOCK() sceKernelLockLwMutex(&lock, 1, 0)
#define UNLOCK() sceKernelUnlockLwMutex(&lock, 1)
#define SIGNAL() sceKernelSignalSema(sema, 1)
#endif

/* vpk_log_sink: the bytes queued, or dropped when the ring has no room for them all */
static void sink(const void *buf, int n) {
    unsigned h, k;
    if (n <= 0) return;
    LOCK();
    h = head;
    if ((unsigned)n > RING - (h - tail)) {
        dropped += (unsigned)n;
        dropped_lines++;
        UNLOCK();
        return;
    }
    k = RING - (h & (RING - 1));
    if (k > (unsigned)n) k = (unsigned)n;
    memcpy(ring + (h & (RING - 1)), buf, k);
    if ((unsigned)n > k) memcpy(ring, (const char *)buf + k, (unsigned)n - k);
    __atomic_store_n(&head, h + (unsigned)n, __ATOMIC_RELEASE);
    UNLOCK();
    SIGNAL();
}

/* what is queued, written (the writer thread's; the test's); 1 when anything was */
static int draining; /* 0.0.47: one drainer at a time (the writer, or the watchdog when the writer is stuck) */
static volatile unsigned drained;
unsigned kh1_log_async_progress(void) { return drained; }
int kh1_log_async_drain(void) {
    unsigned h, t, any = 0, d;
    if (__atomic_exchange_n(&draining, 1, __ATOMIC_ACQUIRE)) return 0;
    h = __atomic_load_n(&head, __ATOMIC_ACQUIRE);
    t = tail;
    while (t != h) {
        unsigned k = RING - (t & (RING - 1));
        if (k > h - t) k = h - t;
        vpk_log_write_now(ring + (t & (RING - 1)), (int)k);
        t += k;
        __atomic_store_n(&tail, t, __ATOMIC_RELEASE);
        drained += k;
        any = 1;
        h = __atomic_load_n(&head, __ATOMIC_ACQUIRE);
    }
    if ((d = __atomic_exchange_n(&dropped_lines, 0, __ATOMIC_ACQ_REL)) != 0) {
        char m[128];
        int n = snprintf(m, sizeof m, "kh1-vita: log: %u lines (%u bytes) dropped, the ring full while the card was slow\n", d,
                         __atomic_exchange_n(&dropped, 0, __ATOMIC_ACQ_REL));
        vpk_log_write_now(m, n);
        any = 1;
    }
    __atomic_store_n(&draining, 0, __ATOMIC_RELEASE);
    return (int)any;
}

unsigned kh1_log_async_queued(void) { return __atomic_load_n(&head, __ATOMIC_ACQUIRE) - tail; }

#ifdef KH1_LOG_ASYNC_TEST
void kh1_log_async_test_start(void) {
    head = tail = dropped = dropped_lines = 0;
    on = 1;
    vpk_log_sink = sink;
}
void kh1_log_async_sync(void) { kh1_log_async_drain(); }
#else
static int writer(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    for (;;) {
        sceKernelWaitSema(sema, 1, 0);
        kh1_log_async_drain();
    }
    return 0;
}

int kh1_log_async_start(int prio, int cpu_mask) {
    SceUID t;
    static int made;
    if (on) return 1;
    if (!made) { /* (once: a second try with another core reuses them) */
        if (sceKernelCreateLwMutex(&lock, "kh1_log", 0, 0, 0) < 0) return 0;
        if ((sema = sceKernelCreateSema("kh1_log", 0, 0, 0x7FFFFFFF, 0)) < 0) return 0;
        made = 1;
    }
    t = sceKernelCreateThread("kh1_log", writer, prio, 0x4000, 0, cpu_mask, 0);
    if (t < 0) {
        vpk_log("kh1-vita: logasync: no writer thread (0x%08x, priority 0x%x, cores 0x%x)\n", (unsigned)t, prio, cpu_mask);
        return 0;
    }
    writer_id = t;
    if (sceKernelStartThread(t, 0, 0) < 0) return 0;
    on = 1;
    vpk_log_sink = sink;
    return 1;
}

/* everything queued so far written (the quit's), waiting at most ~3 s for the card */
void kh1_log_async_sync(void) {
    int i;
    if (!on) return;
    for (i = 0; i < 3000 && kh1_log_async_queued(); i++) sceKernelDelayThread(1000);
}
#endif
