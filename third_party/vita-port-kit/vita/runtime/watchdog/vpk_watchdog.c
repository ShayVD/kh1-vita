/* The watchdog thread, the threads line and hang detection (vpk_watchdog.h).
 * From kh1-decomp host/vita/main.c @ e1575e1a; the hang detection, the thread states and the trap from spyro-vita
 * src/platform/vita/watchdog.c @ bb62f38 (its D73), with the game's breadcrumbs left to a callback. */
#include <psp2/kernel/threadmgr.h>
#include <stdio.h>
#include <string.h>
#include "vpk_watchdog.h"
#include "../log/vpk_log.h"

#ifndef VPK_WATCHDOG_MUTANT
#define VPK_WATCHDOG_MUTANT 0 /* tests only: 1 counts the time across a suspend as time without progress */
#endif

static struct {
    SceUID uid;
    const char *name;
    SceUInt64 run;      /* the threads line's last look */
    unsigned int pre;
    SceUInt64 look_run; /* the watchdog's last look, and the CPU time in the look before it */
    SceUInt64 look_dt;
} threads[VPK_THREADS_MAX];
static int nthreads;

void vpk_thread_note(int uid, const char *name) {
    if (uid < 0 || nthreads >= VPK_THREADS_MAX) return;
    threads[nthreads].uid = uid;
    threads[nthreads++].name = name;
}

int vpk_threads_line(char *line, int size, const char *head) {
    int i, len = snprintf(line, size, "%s", head);
    for (i = 0; i < nthreads && len < size - 80; i++) {
        SceKernelThreadInfo ti;
        SceUInt64 run;
        unsigned int pre;
        memset(&ti, 0, sizeof ti);
        ti.size = sizeof ti;
        if (sceKernelGetThreadInfo(threads[i].uid, &ti) < 0) continue;
        run = (SceUInt64)ti.runClocks;
        pre = ti.threadPreemptCount + ti.intrPreemptCount;
        len += snprintf(line + len, size - len, "%s %s %u ms (core %d, mask %x, prio %x, %u preempted)", i ? "," : "",
                        threads[i].name, (unsigned int)((run - threads[i].run) / 1000), (int)ti.lastExecutedCpuId,
                        (unsigned int)ti.currentCpuAffinityMask, (unsigned int)ti.currentPriority, pre - threads[i].pre);
        threads[i].run = run;
        threads[i].pre = pre;
    }
    return len;
}

int vpk_thread_start(const char *name, SceKernelThreadEntry entry, int prio, int stack, int cpu_mask) {
    SceUID t = sceKernelCreateThread(name, entry, prio, stack, 0, cpu_mask, 0);
    if (t >= 0) sceKernelStartThread(t, 0, 0);
    vpk_thread_note(t, name);
    return t;
}

/* ---- hang detection ---- */

#define US 1000000ull

int vpk_watchdog_look(VpkWatchdogState *s, const VpkWatchdogConfig *c, unsigned int limit_s, unsigned long long t_us,
                      unsigned int progress) {
    unsigned long long dt, gap = (c->gap_s ? c->gap_s : 3) * US;
    int armed_now = 0;
    if (!limit_s) { /* no hang detection: a limit later starts the count afresh */
        s->started = 0;
        return VPK_WATCHDOG_NOTHING;
    }
    if (!s->armed) {
        if (progress < c->arm_at) return VPK_WATCHDOG_NOTHING;
        s->armed = armed_now = 1;
        s->started = 0;
    }
    if (!s->started) { /* the count starts here */
        s->started = 1;
        s->last = progress;
        s->t_last = t_us;
        s->stuck_us = 0;
        s->logged = 0;
        return armed_now ? VPK_WATCHDOG_ARMED : VPK_WATCHDOG_NOTHING;
    }
    dt = t_us - s->t_last;
    s->t_last = t_us;
    if (progress != s->last) {
        int over = s->logged;
        s->was_us = s->stuck_us + dt;
        s->last = progress;
        s->stuck_us = 0;
        s->logged = 0;
        return over ? VPK_WATCHDOG_OVER : VPK_WATCHDOG_NOTHING;
    }
#if VPK_WATCHDOG_MUTANT != 1
    if (dt > gap) { /* the app was suspended (PS button, standby): that time is not the game's */
        s->was_us = dt;
        s->stuck_us = 0;
        s->logged = 0;
        return VPK_WATCHDOG_SUSPEND;
    }
#else
    (void)gap;
#endif
    s->stuck_us += dt;
    if (!s->logged && s->stuck_us >= limit_s * US) {
        s->logged = 1;
        return VPK_WATCHDOG_HANG;
    }
    if (s->logged && c->dump_after_s && s->stuck_us >= (limit_s + c->dump_after_s) * US) return VPK_WATCHDOG_TRAP;
    return VPK_WATCHDOG_NOTHING;
}

static VpkWatchdogConfig wd;
static VpkWatchdogState wd_state;
static volatile unsigned int wd_limit, wd_limit_gen;
static unsigned int wd_limit_seen;
volatile unsigned int vpk_watchdog_count;

void vpk_watchdog_limit(unsigned int limit_s) {
    wd_limit = limit_s;
    wd_limit_gen++;
}

/* each noted thread's CPU time over the last look */
static void sample(void) {
    int i;
    for (i = 0; i < nthreads; i++) {
        SceKernelThreadInfo ti;
        memset(&ti, 0, sizeof ti);
        ti.size = sizeof ti;
        if (sceKernelGetThreadInfo(threads[i].uid, &ti) < 0) continue;
        threads[i].look_dt = threads[i].look_run ? (SceUInt64)ti.runClocks - threads[i].look_run : 0;
        threads[i].look_run = (SceUInt64)ti.runClocks;
    }
}

/* "running on core 0", "ready (no core free)", "waiting on semaphore NAME (count 0, wait type 0x...)", ... */
static int thread_state(char *buf, int n, SceUID uid) {
    SceKernelThreadInfo ti;
    memset(&ti, 0, sizeof ti);
    ti.size = sizeof ti;
    if (sceKernelGetThreadInfo(uid, &ti) < 0) return snprintf(buf, n, "no thread info");
    if (ti.status & SCE_THREAD_RUNNING) return snprintf(buf, n, "running on core %d", (int)ti.currentCpuId);
    if (ti.status & SCE_THREAD_READY) return snprintf(buf, n, "ready (no core free)");
    if (ti.status & SCE_THREAD_WAITING) {
        SceKernelSemaInfo sema;
        SceKernelEventFlagInfo evf;
        SceKernelMutexInfo mutex;
        memset(&sema, 0, sizeof sema);
        memset(&evf, 0, sizeof evf);
        memset(&mutex, 0, sizeof mutex);
        sema.size = sizeof sema;
        evf.size = sizeof evf;
        mutex.size = sizeof mutex;
        /* the wait object's kind from which call knows its id (no wait-type table needed) */
        if (ti.waitId > 0 && sceKernelGetSemaInfo(ti.waitId, &sema) >= 0)
            return snprintf(buf, n, "waiting on semaphore %.32s (count %d, wait type 0x%x)", sema.name,
                            sema.currentCount, (unsigned int)ti.waitType);
        if (ti.waitId > 0 && sceKernelGetEventFlagInfo(ti.waitId, &evf) >= 0)
            return snprintf(buf, n, "waiting on event flag %.32s (pattern 0x%x, wait type 0x%x)", evf.name,
                            (unsigned int)evf.currentPattern, (unsigned int)ti.waitType);
        if (ti.waitId > 0 && sceKernelGetMutexInfo(ti.waitId, &mutex) >= 0)
            return snprintf(buf, n, "waiting on mutex %.32s (owner 0x%x, wait type 0x%x)", mutex.name,
                            (unsigned int)mutex.currentOwnerId, (unsigned int)ti.waitType);
        return snprintf(buf, n, "waiting (wait type 0x%x, on 0x%x)", (unsigned int)ti.waitType,
                        (unsigned int)ti.waitId);
    }
    return snprintf(buf, n, "status 0x%x", (unsigned int)ti.status);
}

static char hang_line[3072];

static void log_hang(unsigned int limit_s, unsigned int progress) {
    int i, len, size = (int)sizeof hang_line;
    len = snprintf(hang_line, size, "%s: hang: no progress for %u s (limit %u s) at progress %u", wd.prefix,
                   (unsigned int)(wd_state.stuck_us / US), limit_s, progress);
    for (i = 0; i < nthreads && len < size - 200; i++) {
        len += snprintf(hang_line + len, size - len, "; %s: ", threads[i].name);
        len += thread_state(hang_line + len, size - len, threads[i].uid);
        len += snprintf(hang_line + len, size - len, ", %u ms CPU in the last %u ms",
                        (unsigned int)(threads[i].look_dt / 1000), wd.period_us / 1000);
    }
    if (wd.hang_text && len < size - 3) {
        int k;
        len += snprintf(hang_line + len, size - len, "; ");
        k = wd.hang_text(hang_line + len, size - len, wd.user);
        if (k > 0) len += k;
    }
    if (len > size - 1) len = size - 1;
    hang_line[len] = 0;
    vpk_log("%s\n", hang_line);
}

int vpk_watchdog_step(void) {
    unsigned long long t = (unsigned long long)sceKernelGetSystemTimeWide();
    unsigned int progress = vpk_watchdog_count, limit = wd_limit, gen = wd_limit_gen;
    int ev;
    if (gen != wd_limit_seen) { /* a new limit: count afresh */
        wd_limit_seen = gen;
        wd_state.started = 0;
    }
    if (limit) sample();
    ev = vpk_watchdog_look(&wd_state, &wd, limit, t, progress);
    switch (ev) {
    case VPK_WATCHDOG_ARMED:
        vpk_log("%s: armed at progress %u\n", wd.prefix, progress);
        break;
    case VPK_WATCHDOG_SUSPEND:
        vpk_log("%s: %u s between two looks: the app was suspended; the count starts again\n", wd.prefix,
                (unsigned int)(wd_state.was_us / US));
        break;
    case VPK_WATCHDOG_HANG:
        log_hang(limit, progress);
        if (wd.dump_after_s)
            vpk_log("%s: hang: a crash dump in %u s if it stays stuck\n", wd.prefix, wd.dump_after_s);
        break;
    case VPK_WATCHDOG_OVER:
        vpk_log("%s: hang: over, progress again after %u s (progress %u)\n", wd.prefix,
                (unsigned int)(wd_state.was_us / US), progress);
        break;
    case VPK_WATCHDOG_TRAP:
        vpk_log("%s: hang: stopping the app for a crash dump (a .psp2dmp in ux0:data)\n", wd.prefix);
        vpk_log_flush();
        sceKernelDelayThread(200000);
        if (wd.trap)
            wd.trap(wd.user);
        else
            __builtin_trap();
        break;
    }
    if (wd.window) wd.window(wd.user);
    return ev;
}

static int wd_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    for (;;) {
        sceKernelDelayThread(wd.period_us);
        vpk_watchdog_step();
    }
    return 0;
}

int vpk_watchdog_run(const char *name, const VpkWatchdogConfig *c, int prio, int cpu_mask) {
    SceUID t;
    wd = *c;
    if (!wd.period_us) wd.period_us = 1000000;
    if (!wd.gap_s) wd.gap_s = 3;
    if (!wd.prefix) wd.prefix = "vpk-watchdog";
    memset(&wd_state, 0, sizeof wd_state);
    wd_limit = wd.limit_s;
    t = vpk_thread_start(name, wd_entry, prio, 0x4000, cpu_mask);
    if (t < 0 && wd.limit_s)
        vpk_log("%s: no thread (%08x)\n", wd.prefix, (unsigned int)t);
    else if (wd.limit_s)
        vpk_log("%s: priority 0x%x, cores 0x%x; from progress %u, a hang line after %u s without progress; %s\n",
                wd.prefix, (unsigned int)prio, (unsigned int)cpu_mask, wd.arm_at, wd.limit_s,
                wd.dump_after_s ? "then a crash dump if still stuck" : "no crash dump");
    return t;
}

int vpk_watchdog_start(const char *name, unsigned int period_us, void (*window)(void *user), void *user, int prio,
                       int cpu_mask) {
    VpkWatchdogConfig c;
    memset(&c, 0, sizeof c);
    c.period_us = period_us;
    c.window = window;
    c.user = user;
    return vpk_watchdog_run(name, &c, prio, cpu_mask);
}
