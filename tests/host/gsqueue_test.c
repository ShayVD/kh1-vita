/* host/null/gsqueue.c's two ordered queues (session 146): the GS worker's (kh1_gsq) and the recording queue
 * the GPU frame's thread runs between its jobs (kh1_recq).  A producer puts ops of random sizes (joined runs of
 * the same op, ops past half the ring that run at once on the producer, wraps of a small ring) and jobs; the
 * consumer side checks each op's arguments and data and that the ops ran in the order put, and the syncs
 * return only once everything put has run.  2026-11-01: the pool (kh1_pool_*, natref) in the native payloads' pipeline:
 * the producer writes payloads into a small pool and puts references to the worker, the worker hands each on to the
 * recording queue, whose op checks the payload in place and frees the pool to its end (so the producer's waits for
 * room depend on the worker publishing the recording queue before it sleeps).  `gsqueue_test thread`: the same with the
 * recording queue on its own thread (item B), its ops posting the jobs.  Not part of the PS2 build. */
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <unistd.h>
#include "common.h"
#include "../../host/null/gsqueue.h"

static u32 rnd_s = 12345;
static u32 rnd(void) {
    rnd_s = rnd_s * 1103515245u + 12345u;
    return rnd_s >> 8;
}

static u32 word(u32 seq, u32 i) { return seq * 2654435761u ^ i * 40503u; }

/* each queue's check: the next op number expected, the words seen, the failures */
typedef struct {
    u32 next, words, bad;
} Seen;
static Seen seen[2];
static volatile u32 jobs_run;

/* an op: a[0] its number, a[1] the queue; each data qword word(number, 0..3); a joined run repeats the number */
static void op(const u32 *a, const u32 *d, u32 nqw) {
    Seen *s = &seen[a[1]];
    u32 i;
    if (a[0] != s->next && a[0] + 1 != s->next) s->bad++; /* in order (a join repeats the last number) */
    s->next = a[0] + 1;
    for (i = 0; i < nqw * 4; i++)
        if (d[i] != word(a[0], i % 4)) s->bad++;
    s->words += nqw * 4;
}

static void job(const u32 *a, const u32 *d, u32 nqw) {
    (void)a;
    (void)d;
    (void)nqw;
    jobs_run++;
}

/* 2026-11-09 (item B, `gsqueue_test thread`): the recording queue on its own thread (kh1_recq_start_thread), which
 * posts the jobs itself as pipes.c's frame op posts the frame's submit: a recording op waits for the jobs before (as the
 * frame op waits for the submit before), then posts one; kh1_recq_drain must return only once every op put and every
 * job they posted has run */
static int thread_mode;
static volatile u32 jobs_posted, job_overlap;
static void post(const u32 *a, const u32 *d, u32 nqw) {
    (void)d;
    (void)nqw;
    kh1_gpuq_wait();
    if (jobs_run != jobs_posted) job_overlap++; /* the wait returned with a job still to run */
    jobs_posted++;
    kh1_gpuq_put(job, a, 1);
}

static u32 buf[1 << 16];

/* 2026-11-02: a wait that never returns ends the test (the stale-position waits below) */
static void hung(int sig) {
    (void)sig;
    printf("gsqueue_test: FAILED: a wait for a position over 2^31 words old never returned\n");
    fflush(stdout);
    _exit(1);
}

static void put_ops(int q, u32 n, u32 *words) {
    u32 k, i, nq, seq = 0, reps, args[2];
    for (k = 0; k < n; k++) {
        nq = rnd() % 8 == 0 ? rnd() % 9000 : rnd() % 40; /* now and then past half the ring */
        reps = rnd() % 4 == 0 ? 1 + rnd() % 5 : 1;      /* a run of the same op: joined */
        for (i = 0; i < nq * 4; i++) buf[i] = word(seq, i % 4);
        args[0] = seq;
        args[1] = (u32)q;
        for (i = 0; i < reps; i++) {
            if (q) kh1_recq_put(op, args, 2, buf, nq);
            else kh1_gsq_put(op, args, 2, buf, nq);
            *words += nq * 4;
        }
        if (q && rnd() % 16 == 0) {
            if (thread_mode) kh1_recq_put(post, args, 1, 0, 0);
            else kh1_gpuq_put(job, args, 1);
        }
        seq++;
    }
}

/* the pool's pipeline: a reference qword (address, qwords, the pool's end after it, its number) */
static u32 pool_next, pool_bad, pool_qw;
static void pool_rec(const u32 *a, const u32 *d, u32 nqw) {
    (void)a;
    for (; nqw; nqw--, d += 4) {
        const u32 *p = (const u32 *)(unsigned long)d[0];
        u32 i;
        if (d[3] != pool_next) pool_bad++;
        pool_next = d[3] + 1;
        for (i = 0; i < d[1] * 4; i++)
            if (p[i] != word(d[3] + 7, i)) pool_bad++;
        pool_qw += d[1];
        kh1_pool_free(d[2]);
    }
}
static void pool_work(const u32 *a, const u32 *d, u32 nqw) {
    (void)a;
    for (; nqw; nqw--, d += 4) kh1_recq_put(pool_rec, 0, 0, d, 1); /* joined while unpublished */
}
static u32 put_pool(u32 n) {
    u32 k, i, r[4], *p, qw = 0;
    for (k = 0; k < n; k++) {
        u32 nq = 1 + (rnd() % 8 == 0 ? rnd() % 1024 : rnd() % 64);
        if (!(p = kh1_pool_get(nq, &r[2]))) return ~0u;
        for (i = 0; i < nq * 4; i++) p[i] = word(k + 7, i);
        r[0] = (u32)(unsigned long)p;
        r[1] = nq;
        r[3] = k;
        kh1_gsq_put(pool_work, 0, 0, r, 1);
        qw += nq;
        if (rnd() % 64 == 0) kh1_gsq_flush();
    }
    return qw;
}

int main(int argc, char **argv) {
    u32 w0 = 0, w1 = 0, fails = 0;
    thread_mode = argc > 1 && argv[1][0] == 't';
    if (argc > 2 && argv[2][0] == 'w') kh1_gsq_qwake = 0; /* 2026-11-14: `gsqueue_test MODE w`: a wake after every op, as before */
    if (kh1_gsq_start(1u << 16) || kh1_gpuq_start() ||
        (thread_mode ? kh1_recq_start_thread(1u << 16, 0) : kh1_recq_start(1u << 16)) || thread_mode != kh1_recq_thread) {
        printf("gsqueue_test: no threads\n");
        return 1;
    }
    put_ops(0, 20000, &w0);
    kh1_gsq_sync();
    put_ops(1, 20000, &w1);
    if (thread_mode) {
        kh1_recq_drain();
        if (jobs_run != jobs_posted || !jobs_posted || job_overlap) {
            printf("gsqueue_test: the recording thread's jobs: %u run of %u posted after the drain, %u waits returned early\n",
                   jobs_run, jobs_posted, job_overlap);
            fails++;
        }
    }
    kh1_recq_sync();
    kh1_gpuq_wait();
    if (seen[0].bad || seen[0].words != w0 || seen[0].next != 20000) {
        printf("gsqueue_test: the GS worker's queue: %u bad, %u of %u words, %u ops\n", seen[0].bad, seen[0].words, w0,
               seen[0].next);
        fails++;
    }
    if (seen[1].bad || seen[1].words != w1 || seen[1].next != 20000) {
        printf("gsqueue_test: the recording queue: %u bad, %u of %u words, %u ops\n", seen[1].bad, seen[1].words, w1,
               seen[1].next);
        fails++;
    }
    { /* a 64 KiB pool (4096 qwords): payloads up to 1024 qwords, so it wraps and waits often */
        u32 qw;
        if (kh1_pool_start(1u << 16)) {
            printf("gsqueue_test: no pool\n");
            return 1;
        }
        qw = put_pool(20000);
        kh1_gsq_sync();
        kh1_recq_sync();
        if (qw == ~0u || pool_bad || pool_next != 20000 || pool_qw != qw) {
            printf("gsqueue_test: the pool: %u bad, %u of %u qwords, %u payloads\n", pool_bad, pool_qw, qw, pool_next);
            fails++;
        }
        printf("gsqueue_test: the pool: %u payloads (%u qwords), %u waits for room\n", pool_next, pool_qw, kh1_pool_waits);
    }
    { /* 2026-11-02: a wait for a position put long ago (load_big's kept copy, last read over 2^31 words before: the
       * Vita's hang at the end of the Dive) returns at once, ops still queued or not; one put just now still waits */
        u32 k, args[2];
        signal(SIGALRM, hung);
        alarm(10);
        for (k = 0; k < 3; k++) {
            kh1_gsq_wait(kh1_gsq_pos() - 0x90000000u);
            kh1_gsq_wait(kh1_gsq_pos() - 0xFFFFFF00u);
            kh1_recq_wait(kh1_recq_pos() - 0x90000000u);
            args[0] = 20000 + k;
            args[1] = 0;
            kh1_gsq_put(op, args, 2, 0, 0); /* queued, unpublished: the stale wait must not need it */
        }
        kh1_gsq_wait(kh1_gsq_pos());
        alarm(0);
        if (seen[0].next != 20003 || seen[0].bad) {
            printf("gsqueue_test: the waits after the stale ones: %u ops run of 20003, %u bad\n", seen[0].next, seen[0].bad);
            fails++;
        }
    }
    printf("gsqueue_test: qwake=%d: the waiting producers signalled %u + %u times, %u + %u ops sent none\n", kh1_gsq_qwake,
           kh1_gsq_wake_n[0], kh1_gsq_wake_n[1], kh1_gsq_wake_kept[0], kh1_gsq_wake_kept[1]);
    printf("gsqueue_test: %s (%u + %u words through the two queues, %u jobs between%s)\n", fails ? "FAILED" : "ok", w0, w1,
           jobs_run, thread_mode ? ", the recording queue on its own thread posting them" : "");
    return fails != 0;
}
