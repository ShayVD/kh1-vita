/* A watchdog thread and a per-thread CPU line for it.  A second thread that logs every couple of seconds of
 * wall time shows where the app is even when the game thread hangs or the screen is black; the threads line
 * gives each noted thread's CPU time over the window (the kernel's run clock, so time another thread took from
 * it is not counted), the core it last ran on, its affinity mask and priority, and how often it was preempted.
 * vpk_watchdog_run adds hang detection: the game reports progress (vpk_watchdog_progress, e.g. once a frame), and
 * no progress for limit_s seconds gives one "hang:" line with every noted thread's state (running, ready, or
 * waiting and on which semaphore, event flag or mutex, by name) and CPU time; still stuck dump_after_s seconds
 * later, it flushes the log and stops the app with an undefined instruction, so the Vita writes a crash dump.  A
 * look that comes far later than its period (the app was suspended) starts the count again.
 * From kh1-decomp host/vita/main.c (watchdog, threads_line, kh1_vita_thread_note) @ e1575e1a; the hang detection,
 * thread states and trap from spyro-vita src/platform/vita/watchdog.c @ bb62f38 (its D73). */
#ifndef VPK_WATCHDOG_H
#define VPK_WATCHDOG_H

#include <psp2/kernel/threadmgr.h>

#define VPK_THREADS_MAX 12

/* remember a thread for vpk_threads_line and the hang line (uid < 0, or more than VPK_THREADS_MAX: ignored) */
void vpk_thread_note(int uid, const char *name);
/* "HEAD name N ms (core C, mask M, prio P, K preempted), ..." for the noted threads since the last call, into
 * line (size bytes, no newline); its length */
int vpk_threads_line(char *line, int size, const char *head);

/* creates, starts and notes a thread (prio: the kernel's, e.g. 0x10000100 + offset; cpu_mask:
 * SCE_KERNEL_CPU_MASK_USER_n or 0 for any); its uid, or < 0 */
int vpk_thread_start(const char *name, SceKernelThreadEntry entry, int prio, int stack, int cpu_mask);

/* a watchdog that calls window(user) every period_us of wall time, forever, on a thread of its own (noted under
 * name); its uid, or < 0.  No hang detection: vpk_watchdog_run's config with limit_s 0. */
int vpk_watchdog_start(const char *name, unsigned int period_us, void (*window)(void *user), void *user, int prio,
                       int cpu_mask);

/* ---- hang detection ---- */

typedef struct VpkWatchdogConfig {
    unsigned int period_us;    /* between two looks (0: 1 s) */
    unsigned int limit_s;      /* no progress for this long: the hang line (0: no hang detection) */
    unsigned int dump_after_s; /* still stuck this long after the hang line: flush the log, trap (0: never) */
    unsigned int gap_s;        /* a look more than this after the last: suspended, count again (0: 3 s) */
    unsigned int arm_at;       /* hang detection from the progress count reaching this (start-up's stalls) */
    const char *prefix;        /* the lines' prefix (0: "vpk-watchdog") */
    void (*window)(void *user); /* every look, after the hang check (0: none) */
    /* the game's breadcrumbs for the hang line ("; " and this text are appended): its length (0: none) */
    int (*hang_text)(char *buf, int size, void *user);
    void (*trap)(void *user);  /* the trap (0: __builtin_trap; tests replace it) */
    void *user;
} VpkWatchdogConfig;

/* spyro-vita's numbers (D73): a look a second, a hang line after 10 s without progress, a crash dump 20 s later,
 * 3 s between two looks taken as a suspend.  Set arm_at past start-up (spyro: vblank 600). */
#define VPK_WATCHDOG_DEFAULTS {1000000u, 10u, 20u, 3u, 0u, 0, 0, 0, 0, 0}

/* starts the watchdog thread with c (copied; prio and cpu_mask as vpk_thread_start: spyro-vita runs it at 0xB0,
 * behind its game thread's 0xA0, on SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2); its uid, or < 0.
 * Logs its settings when limit_s > 0.  One watchdog per app. */
int vpk_watchdog_run(const char *name, const VpkWatchdogConfig *c, int prio, int cpu_mask);

/* the progress count: the game thread adds to it (once a frame; also from a menu that pauses the frames) */
extern volatile unsigned int vpk_watchdog_count;
static inline void vpk_watchdog_progress(void) { vpk_watchdog_count++; }
/* a new limit from now on (a menu that compiles shaders: spyro-vita 60 s; 0: no hang detection, e.g. while the
 * game holds on purpose); the running count starts again */
void vpk_watchdog_limit(unsigned int limit_s);

/* The rule by itself, for tests and for a game with its own watchdog loop: one look at time t_us with the
 * progress count, against c's limit (limit_s here, which may differ from c's), dump_after_s, gap_s and arm_at. */
typedef struct VpkWatchdogState {
    unsigned int last;              /* the progress count at the last look */
    unsigned long long t_last;      /* the last look's time */
    unsigned long long stuck_us;    /* without progress since */
    unsigned long long was_us;      /* the stall that just ended (OVER), the gap (SUSPEND) */
    int armed, logged, started;
} VpkWatchdogState;
enum {
    VPK_WATCHDOG_NOTHING,
    VPK_WATCHDOG_ARMED,   /* the progress count reached arm_at */
    VPK_WATCHDOG_SUSPEND, /* the look came more than gap_s after the last: the count starts again */
    VPK_WATCHDOG_HANG,    /* limit_s without progress: log the hang line */
    VPK_WATCHDOG_OVER,    /* progress again after a hang line */
    VPK_WATCHDOG_TRAP     /* dump_after_s more after the hang line: the crash dump */
};
int vpk_watchdog_look(VpkWatchdogState *s, const VpkWatchdogConfig *c, unsigned int limit_s, unsigned long long t_us,
                      unsigned int progress);
/* one look of the running watchdog (its thread's loop body, after the sleep): the time, the threads' CPU, the rule,
 * the lines, the trap; the event.  Tests call it directly. */
int vpk_watchdog_step(void);

#endif /* VPK_WATCHDOG_H */
