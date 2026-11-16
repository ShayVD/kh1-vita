/* Host tests for the vitasdk-facing modules (log with its writer thread, clocks, watchdog: the threads line and
 * hang detection, procparam) against fakes of the few SDK calls they make (fake_psp2/ declares them, this file
 * defines them).  test/run_host_tests.sh builds it with -DVPK_LOG_NO_STDIO_REDIRECT (funopen and _GLOBAL_REENT are
 * newlib's) and -DVPK_LOG_WRAP_EXIT, and again with -DVPK_LOG_MUTANT=1 (a full ring drops the line) and
 * -DVPK_WATCHDOG_MUTANT=1 (a suspend counts as time without progress): both mutants must fail.
 * No thread runs here: the log's writer is played by the fake sceKernelDelayThread (a caller waiting for room
 * gives the writer its turn), the watchdog's loop by calls to vpk_watchdog_step with a fake clock. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include "../log/vpk_log.h"
#include "../clocks/vpk_clocks.h"
#include "../watchdog/vpk_watchdog.h"
#include "../procparam/vpk_procparam.h"
#include "../costack/vpk_costack.h"

int printf(const char *, ...); /* vpk_log_stdio.c's: everything below that prints goes to the fake log */
static int fails;
static char report[1024];
#define CHECK(c) do { if (!(c)) { snprintf(report + strlen(report), sizeof report - strlen(report), "FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

/* the fakes */
static char logbuf[1 << 20];
static int loglen, removed, opened = 7;
static SceUInt64 now;
SceUID sceIoOpen(const char *file, int flags, int mode) { (void)file; (void)flags; (void)mode; return opened; }
int sceIoRemove(const char *file) { (void)file; removed++; return 0; }
int sceIoWrite(SceUID fd, const void *data, unsigned int size) {
    (void)fd;
    if (loglen + (int)size <= (int)sizeof logbuf) memcpy(logbuf + loglen, data, size), loglen += size;
    return (int)size;
}
SceUInt64 sceKernelGetProcessTimeWide(void) { return now += 5; }
static int clk[4] = {333, 111, 111, 111};
int scePowerGetArmClockFrequency(void) { return clk[0]; }
int scePowerGetBusClockFrequency(void) { return clk[1]; }
int scePowerGetGpuClockFrequency(void) { return clk[2]; }
int scePowerGetGpuXbarClockFrequency(void) { return clk[3]; }
int scePowerSetArmClockFrequency(int f) { clk[0] = f > 444 ? 444 : f; return 0; }
int scePowerSetBusClockFrequency(int f) { clk[1] = f; return 0; }
int scePowerSetGpuClockFrequency(int f) { clk[2] = f; return 0; }
int scePowerSetGpuXbarClockFrequency(int f) { clk[3] = f; return 0; }
#define NFAKE 6 /* thread ids 0-5 exist */
static SceUInt64 run[NFAKE];
static unsigned int status[NFAKE] = {SCE_THREAD_RUNNING, SCE_THREAD_READY, SCE_THREAD_WAITING, SCE_THREAD_WAITING,
                                     SCE_THREAD_WAITING, SCE_THREAD_WAITING};
static SceUID wait_id[NFAKE] = {0, 0, 200, 300, 400, 0x105d5}; /* a semaphore, an event flag, a mutex, unknown */
static unsigned char fake_stack[1 << 20];
static int stack_mode; /* 0: a thread of the threads line; 1: the main thread's stack around the caller */
static int created;
SceUID sceKernelCreateThread(const char *name, SceKernelThreadEntry entry, int prio, SceSize stack, unsigned int attr,
                             int cpu_mask, const void *option) {
    (void)name; (void)entry; (void)prio; (void)stack; (void)attr; (void)cpu_mask; (void)option;
    created++;
    return 42;
}
int sceKernelStartThread(SceUID id, SceSize args, void *argp) { (void)id; (void)args; (void)argp; return 0; }
/* the log's writer: off, or draining whenever a waiting caller sleeps (after `stall` sleeps each time) */
static int writer_on, stall, stall_left, delays;
int sceKernelDelayThread(unsigned int us) {
    (void)us;
    delays++;
    if (writer_on) {
        if (stall_left > 0)
            stall_left--;
        else
            vpk_log_drain(), stall_left = stall;
    }
    return 0;
}
SceUID sceKernelGetThreadId(void) { return 1; }
int sceKernelGetThreadInfo(SceUID id, SceKernelThreadInfo *ti) {
    volatile unsigned char probe;
    if (stack_mode) { /* a 1 MiB "stack" whose top is just above here */
        ti->stack = (unsigned char *)&probe - (512 << 10);
        ti->stackSize = 1 << 20;
        return 0;
    }
    if (id < 0 || id >= NFAKE) return -1;
    ti->runClocks = run[id];
    ti->lastExecutedCpuId = id;
    ti->currentCpuId = id;
    ti->currentCpuAffinityMask = 0x10000 << id;
    ti->currentPriority = 0x40 + id;
    ti->threadPreemptCount = 3 * (unsigned int)id;
    ti->intrPreemptCount = 1;
    ti->status = status[id];
    ti->waitId = status[id] == SCE_THREAD_WAITING ? wait_id[id] : 0;
    ti->waitType = id == 2 ? 0x20 : id == 5 ? 0x10000 : 0x40;
    return 0;
}
static SceInt64 sys_now;
SceInt64 sceKernelGetSystemTimeWide(void) { return sys_now; }
static int locked, lock_errors, signals;
SceUID sceKernelCreateMutex(const char *name, SceUInt attr, int init, void *option) {
    (void)name; (void)attr; (void)init; (void)option;
    return 100;
}
int sceKernelLockMutex(SceUID id, int count, unsigned int *timeout) {
    (void)count; (void)timeout;
    if (id != 100 || locked) lock_errors++;
    locked = 1;
    return 0;
}
int sceKernelUnlockMutex(SceUID id, int count) {
    (void)count;
    if (id != 100 || !locked) lock_errors++;
    locked = 0;
    return 0;
}
SceUID sceKernelCreateSema(const char *name, SceUInt attr, int init, int max, void *option) {
    (void)name; (void)attr; (void)init; (void)max; (void)option;
    return 101;
}
int sceKernelSignalSema(SceUID id, int n) { (void)id; (void)n; signals++; return 0; }
int sceKernelWaitSema(SceUID id, int n, SceUInt *timeout) { (void)id; (void)n; (void)timeout; return 0; }
int sceKernelGetSemaInfo(SceUID id, SceKernelSemaInfo *info) {
    if (id != 200) return -1;
    strcpy(info->name, "game_wait_render");
    info->currentCount = 0;
    return 0;
}
int sceKernelGetEventFlagInfo(SceUID id, SceKernelEventFlagInfo *info) {
    if (id != 300) return -1;
    strcpy(info->name, "mixer_go");
    info->currentPattern = 0x4;
    return 0;
}
int sceKernelGetMutexInfo(SceUID id, SceKernelMutexInfo *info) {
    if (id != 400) return -1;
    strcpy(info->name, "disc_lock");
    info->currentOwnerId = 2;
    return 0;
}
int __real_sceKernelExitProcess(int res);
int __wrap_sceKernelExitProcess(int res);
static int exit_res = -1, exit_loglen;
int __real_sceKernelExitProcess(int res) { exit_res = res; exit_loglen = loglen; return 0; }

static int has(const char *s);
static int traps, trap_saw_line;
static void fake_trap(void *user) {
    (void)user;
    traps++; /* the line before the trap is in the file already: the log was flushed */
    trap_saw_line = has("vpk-watchdog: hang: stopping the app for a crash dump (a .psp2dmp in ux0:data)\n");
}
static int windows;
static void fake_window(void *user) { (void)user; windows++; }
static int game_text(char *buf, int size, void *user) { (void)user; return snprintf(buf, size, "game: in the level load"); }

static int has(const char *s) { logbuf[loglen < (int)sizeof logbuf ? loglen : (int)sizeof logbuf - 1] = 0; return strstr(logbuf, s) != 0; }

static char expect[600000], big[200000];

/* the writer thread: lines queue in the ring and the writer writes them, every byte in order */
static void log_thread_tests(void) {
    int i, n = 0;
    loglen = 0;
    CHECK(vpk_log_flush() == 1); /* no writer thread: nothing to do */
    CHECK(vpk_log_start_thread(0xB8, SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2) == 1);
    CHECK(vpk_log_start_thread(0xB8, 0) == 1 && created == 1); /* once */
    CHECK(loglen == 0); /* its own line is queued, not written */
    CHECK(vpk_log_drain() > 0);
    CHECK(has("vpk-log: written by a thread of its own (priority 0xb8, cores 0x60000), through a 128 KB ring\n"));

    /* a slow card: the writer gets its turn only every third wait.  Over three rings' worth of lines from vpk_log,
     * printf, puts and one write bigger than the ring: all of it, in order, and the callers waited */
    loglen = 0;
    writer_on = 1;
    stall = stall_left = 2;
    for (i = 0; i < 16000; i++) {
        if (i % 3 == 0) vpk_log("line %05d from vpk_log\n", i), n += sprintf(expect + n, "line %05d from vpk_log\n", i);
        else if (i % 3 == 1) printf("line %05d from printf\n", i), n += sprintf(expect + n, "line %05d from printf\n", i);
        else puts("a line from puts"), n += sprintf(expect + n, "a line from puts\n");
        if (i == 8000) {
            memset(big, 'b', sizeof big);
            big[sizeof big - 1] = '\n';
            vpk_log_write(big, (int)sizeof big);
            memcpy(expect + n, big, sizeof big);
            n += (int)sizeof big;
        }
    }
    writer_on = 0;
    CHECK(n > 3 * VPK_LOG_RING);
    CHECK(vpk_log_full_waits > 0);
    CHECK(vpk_log_flush() == 1);
    CHECK(loglen == n && !memcmp(logbuf, expect, (size_t)n));
    CHECK(!locked && lock_errors == 0);

    /* flush: what is queued goes out though the writer never runs; the exit wrapper flushes before the real exit */
    loglen = 0;
    vpk_log("queued %d\n", 1);
    vpk_log("queued %d\n", 2);
    CHECK(loglen == 0);
    CHECK(vpk_log_flush() == 1 && loglen == 18 && !memcmp(logbuf, "queued 1\nqueued 2\n", 18));
    vpk_log("the last line\n");
    CHECK(__wrap_sceKernelExitProcess(3) == 0 && exit_res == 3 && exit_loglen == 32);
}

/* the rule by itself: arming, a hang, the trap, progress again, a suspend, limits */
static void watchdog_rule_tests(void) {
    VpkWatchdogConfig c = VPK_WATCHDOG_DEFAULTS;
    VpkWatchdogState s;
    unsigned long long t = 0;
    unsigned int p = 0;
    int i, ev, hangs = 0, traps_seen = 0, suspends = 0;
    memset(&s, 0, sizeof s);
    c.arm_at = 600;
    CHECK(vpk_watchdog_look(&s, &c, 10, t += 1000000, p += 300) == VPK_WATCHDOG_NOTHING); /* start-up: not armed */
    for (i = 0; i < 20; i++) CHECK(vpk_watchdog_look(&s, &c, 10, t += 1000000, p) == VPK_WATCHDOG_NOTHING);
    CHECK(vpk_watchdog_look(&s, &c, 10, t += 1000000, p += 300) == VPK_WATCHDOG_ARMED);
    for (i = 0; i < 5; i++) CHECK(vpk_watchdog_look(&s, &c, 10, t += 1000000, p += 60) == VPK_WATCHDOG_NOTHING);
    /* stuck: the hang at 10 s, nothing more until 30 s, then the trap at every look */
    for (i = 1; i <= 32; i++) {
        ev = vpk_watchdog_look(&s, &c, 10, t += 1000000, p);
        if (ev == VPK_WATCHDOG_HANG) { hangs++; CHECK(i == 10); }
        if (ev == VPK_WATCHDOG_TRAP) { traps_seen++; CHECK(i >= 30); }
    }
    CHECK(hangs == 1 && traps_seen == 3);
    CHECK(vpk_watchdog_look(&s, &c, 10, t += 1000000, ++p) == VPK_WATCHDOG_OVER && s.was_us == 33000000);
    /* a look 2.9 s late counts; over 3 s is a suspend, and the count starts again after it */
    CHECK(vpk_watchdog_look(&s, &c, 10, t += 2900000, p) == VPK_WATCHDOG_NOTHING && s.stuck_us == 2900000);
    for (i = 0; i < 5; i++) {
        ev = vpk_watchdog_look(&s, &c, 10, t += 1000000, p);
        hangs += ev == VPK_WATCHDOG_HANG;
    }
    ev = vpk_watchdog_look(&s, &c, 10, t += 600000000ull, p); /* ten minutes in standby, nothing moved */
    suspends += ev == VPK_WATCHDOG_SUSPEND;
    CHECK(ev == VPK_WATCHDOG_SUSPEND && s.stuck_us == 0 && s.was_us == 600000000ull);
    for (i = 1; i <= 10; i++) {
        ev = vpk_watchdog_look(&s, &c, 10, t += 1000000, p);
        if (ev == VPK_WATCHDOG_HANG) { hangs++; CHECK(i == 10); }
        CHECK(ev != VPK_WATCHDOG_TRAP);
    }
    CHECK(hangs == 2 && suspends == 1);
    /* a suspend in the middle of a hang: the hang's count starts again too (no trap for the standby's time) */
    for (i = 0; i < 5; i++) CHECK(vpk_watchdog_look(&s, &c, 10, t += 1000000, p) == VPK_WATCHDOG_NOTHING);
    CHECK(vpk_watchdog_look(&s, &c, 10, t += 3600000000ull, p) == VPK_WATCHDOG_SUSPEND);
    for (i = 1; i <= 9; i++) CHECK(vpk_watchdog_look(&s, &c, 10, t += 1000000, p) == VPK_WATCHDOG_NOTHING);
    /* limit 0: nothing; a limit again counts afresh; a longer limit (a menu) and no dump */
    for (i = 0; i < 100; i++) CHECK(vpk_watchdog_look(&s, &c, 0, t += 1000000, p) == VPK_WATCHDOG_NOTHING);
    c.dump_after_s = 0;
    for (i = 1; i <= 100; i++) {
        ev = vpk_watchdog_look(&s, &c, 60, t += 1000000, p);
        CHECK(ev == (i == 61 ? VPK_WATCHDOG_HANG : VPK_WATCHDOG_NOTHING)); /* (the first look starts the count) */
    }
}

/* the running watchdog: its lines, the thread states with the wait objects' names, the flush and the trap */
static void watchdog_run_tests(void) {
    VpkWatchdogConfig c = VPK_WATCHDOG_DEFAULTS;
    int i;
    vpk_thread_note(3, "mixer");
    vpk_thread_note(4, "disc");
    vpk_thread_note(5, "vblank");
    c.arm_at = 600;
    c.window = fake_window;
    c.hang_text = game_text;
    c.trap = fake_trap;
    loglen = 0;
    sys_now = 5000000;
    CHECK(vpk_watchdog_run("wd", &c, 0xB0, SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2) == 42);
    vpk_log_flush();
    CHECK(has("vpk-watchdog: priority 0xb0, cores 0x60000; from progress 600, a hang line after 10 s without progress; "
              "then a crash dump if still stuck\n"));
    for (i = 0; i < 700; i++) vpk_watchdog_progress();
    sys_now += 1000000;
    CHECK(vpk_watchdog_step() == VPK_WATCHDOG_ARMED && windows == 1);
    for (i = 1; i <= 9; i++) {
        sys_now += 1000000;
        run[0] += 1000000; /* the game thread spins */
        run[3] += 2000;
        CHECK(vpk_watchdog_step() == VPK_WATCHDOG_NOTHING);
    }
    sys_now += 1000000;
    run[0] += 998000;
    run[3] += 2000;
    CHECK(vpk_watchdog_step() == VPK_WATCHDOG_HANG);
    vpk_log_flush();
    CHECK(has("vpk-watchdog: hang: no progress for 10 s (limit 10 s) at progress 700; game: running on core 0, 998 ms CPU "
              "in the last 1000 ms; gpu: waiting on semaphore game_wait_render (count 0, wait type 0x20), 0 ms CPU in "
              "the last 1000 ms; gone: no thread info, 0 ms CPU in the last 1000 ms;"));
    CHECK(has("; mixer: waiting on event flag mixer_go (pattern 0x4, wait type 0x40), 2 ms CPU in the last 1000 ms; "
              "disc: waiting on mutex disc_lock (owner 0x2, wait type 0x40), 0 ms CPU in the last 1000 ms; vblank: "
              "waiting (wait type 0x10000, on 0x105d5), 0 ms CPU in the last 1000 ms; wd: no thread info, 0 ms CPU in "
              "the last 1000 ms; game: in the level load\n"));
    CHECK(has("vpk-watchdog: hang: a crash dump in 20 s if it stays stuck\n"));
    /* standby for a minute: no trap for that; then the menu's longer limit, then stuck for good: the trap */
    sys_now += 60000000;
    CHECK(vpk_watchdog_step() == VPK_WATCHDOG_SUSPEND);
    vpk_watchdog_limit(60);
    for (i = 1; i <= 50; i++) {
        sys_now += 1000000;
        CHECK(vpk_watchdog_step() == VPK_WATCHDOG_NOTHING);
    }
    vpk_watchdog_limit(10);
    for (i = 1; i <= 31 && !traps; i++) sys_now += 1000000, vpk_watchdog_step();
    CHECK(traps == 1 && i == 32 && trap_saw_line); /* the first look starts the count: 10 + 20 s after it */
    vpk_log_flush();
    CHECK(has("vpk-watchdog: 60 s between two looks: the app was suspended; the count starts again\n"));
    vpk_watchdog_progress();
    sys_now += 1000000;
    CHECK(vpk_watchdog_step() == VPK_WATCHDOG_OVER);
    vpk_log_flush();
    CHECK(has("vpk-watchdog: hang: over, progress again after 31 s (progress 701)\n"));
}

int main(void) {
    char line[640], big0[6000];
    VpkClocks c;
    unsigned int pool;

    /* log: nothing before it is open; the first line; formatted lines; the cut; printf / puts; the counters */
    vpk_log("lost\n");
    CHECK(loglen == 0);
    CHECK(vpk_log_open("ux0:data/x/x.log", "x: log open\n") == 7 && removed == 1);
    CHECK(loglen == 12 && !memcmp(logbuf, "x: log open\n", 12));
    loglen = 0;
    vpk_log("a %d %s\n", 5, "b");
    printf("c%d\n", 7);
    puts("d");
    CHECK(loglen == 11 && !memcmp(logbuf, "a 5 b\nc7\nd\n", 11));
    CHECK(vpk_log_writes == 4 && vpk_log_us == 4 * 5);
    loglen = 0;
    memset(big0, 'z', sizeof big0 - 1);
    big0[sizeof big0 - 1] = 0;
    vpk_log("%s", big0);
    CHECK(loglen == 4607);

    /* clocks: set, and what the Vita accepted read back */
    vpk_clocks_set(VPK_CLOCKS_MAX, &c);
    CHECK(c.arm_was == 333 && c.arm == 444 && c.bus == 222 && c.gpu == 222 && c.gpu_xbar == 166);
    vpk_clocks_set(500, 222, 222, 166, &c);
    CHECK(c.arm_was == 444 && c.arm == 444);

    /* the threads line: CPU time and preemptions since the last line; a uid the kernel does not know left out */
    vpk_thread_note(0, "game");
    vpk_thread_note(-1, "failed");
    vpk_thread_note(2, "gpu");
    vpk_thread_note(9, "gone");
    run[0] = 12000; run[2] = 3000;
    vpk_threads_line(line, sizeof line, "x: threads:");
    CHECK(!strcmp(line, "x: threads: game 12 ms (core 0, mask 10000, prio 40, 1 preempted), gpu 3 ms (core 2, mask 40000, "
                        "prio 42, 7 preempted)"));
    run[0] = 20000;
    vpk_threads_line(line, sizeof line, "x: threads:");
    CHECK(!strncmp(line, "x: threads: game 8 ms (core 0, mask 10000, prio 40, 0 preempted), gpu 0 ms", 74));
    CHECK(vpk_thread_start("t", 0, 0x10000100, 0x4000, 0) == 42);
    created = 0;

    log_thread_tests();
    watchdog_rule_tests();
    watchdog_run_tests();

    /* procparam: the main stack below the caller, less the own part, becomes the pool */
    stack_mode = 1;
    pool = vpk_main_stack_to_costack(256 << 10);
    CHECK(pool > 256 << 10 && pool < 280 << 10); /* 512 KiB above the fake probe, less 256, plus the frames between */
    CHECK(vpk_costack_owns((unsigned long)vpk_costack_alloc(4096), 4096));
    (void)fake_stack;
    (void)delays;
    (void)signals;

    fputs(report, stderr);
    fprintf(stderr, fails ? "vita_modules_test: %d failed\n" : "vita_modules_test: ok\n", fails);
    return fails != 0;
}
