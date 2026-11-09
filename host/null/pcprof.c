/* Stage 9 (docs/native-plan.md): a sampling profile of the game thread on Linux, for the ARM build under
 * qemu-arm (tools/vita/build.py --linux-arm) and the x86 host alike.
 *
 *   KH1_HOST_PCPROF=F:N:FILE   frames F to F+N: every millisecond of the calling thread's CPU time
 *                              (timer_create on CLOCK_THREAD_CPUTIME_ID, delivered to that thread
 *                              only), the interrupted pc and lr are kept; at frame F+N they are written
 *                              to FILE as "pc lr frame" lines (pc and lr in hex).  tools/host/pcprof.py maps them to
 *                              functions with nm (self time, and a leaf's time by its caller).
 *
 * kh1_pcprof_frame is called on each vblank from the game thread (host/null/main.c), so the samples are
 * that thread's: the game's code, its DMA walks and whatever port code it calls.  Under qemu a sample
 * is a slice of the host's time translating and running the guest, not an A9 cycle count: a guide for
 * which functions to look at, then timed on the Vita (host/port/override.c's ovprof). */
#if defined(__linux__)
#define _GNU_SOURCE
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/ucontext.h>
#include <unistd.h>
#include <sys/syscall.h>

#define PCPROF_MAX (4u << 20)

static unsigned long pp_from, pp_to;
static const char *pp_file;
static unsigned *pp_buf;
static volatile unsigned pp_n;
static volatile unsigned long pp_frame;
static timer_t pp_timer;
static int pp_state; /* 0 unread, 1 waiting, 2 running, 3 done / off */

static void pp_sig(int sig, siginfo_t *si, void *ctx) {
    ucontext_t *uc = (ucontext_t *)ctx;
    unsigned pc, lr;
    (void)sig;
    (void)si;
#if defined(__arm__)
    pc = (unsigned)uc->uc_mcontext.arm_pc;
    lr = (unsigned)uc->uc_mcontext.arm_lr;
#elif defined(__i386__)
    pc = (unsigned)uc->uc_mcontext.gregs[REG_EIP];
    lr = 0;
#elif defined(__x86_64__)
    pc = (unsigned)uc->uc_mcontext.gregs[REG_RIP];
    lr = 0;
#else
    pc = lr = 0;
#endif
    if (pp_n < PCPROF_MAX) {
        pp_buf[3 * pp_n] = pc;
        pp_buf[3 * pp_n + 1] = lr;
        pp_buf[3 * pp_n + 2] = (unsigned)pp_frame;
        pp_n++;
    }
}

/* KH1_HOST_SEGVPC=1: a fault prints the thread's pc, lr, sp and the address, then exits */
static void pp_segv(int sig, siginfo_t *si, void *ctx) {
    ucontext_t *uc = (ucontext_t *)ctx;
    char b[160];
    int n;
#if defined(__arm__)
    n = snprintf(b, sizeof b, "kh1-pcprof: signal %d at pc %08lx lr %08lx sp %08lx, address %p, frame %lu\n", sig,
                 (unsigned long)uc->uc_mcontext.arm_pc, (unsigned long)uc->uc_mcontext.arm_lr,
                 (unsigned long)uc->uc_mcontext.arm_sp, si->si_addr, pp_frame);
#else
    n = snprintf(b, sizeof b, "kh1-pcprof: signal %d, address %p, frame %lu\n", sig, si->si_addr, pp_frame);
    (void)uc;
#endif
    write(2, b, n);
    _exit(139);
}

void kh1_pcprof_frame(unsigned long frame) {
    pp_frame = frame;
    if (pp_state == 0 && getenv("KH1_HOST_SEGVPC")) {
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_sigaction = pp_segv;
        sa.sa_flags = SA_SIGINFO;
        sigaction(SIGSEGV, &sa, 0);
        sigaction(SIGBUS, &sa, 0);
    }
    if (pp_state == 0) {
        const char *p = getenv("KH1_HOST_PCPROF"), *c;
        pp_state = 3;
        if (!p) return;
        pp_from = strtoul(p, 0, 0);
        c = strchr(p, ':');
        pp_to = pp_from + (c ? strtoul(c + 1, 0, 0) : 600);
        c = c ? strchr(c + 1, ':') : 0;
        pp_file = c ? c + 1 : "pcprof.txt";
        pp_buf = (unsigned *)malloc(PCPROF_MAX * 12);
        if (pp_buf) pp_state = 1;
    }
    if (pp_state == 1 && frame >= pp_from) {
        struct sigaction sa;
        struct sigevent sev;
        struct itimerspec it;
        memset(&sa, 0, sizeof sa);
        sa.sa_sigaction = pp_sig;
        sa.sa_flags = SA_SIGINFO | SA_RESTART;
        sigaction(SIGPROF, &sa, 0);
        memset(&sev, 0, sizeof sev);
        sev.sigev_notify = SIGEV_THREAD_ID;
        sev.sigev_signo = SIGPROF;
        sev._sigev_un._tid = (int)syscall(SYS_gettid);
        if (timer_create(CLOCK_THREAD_CPUTIME_ID, &sev, &pp_timer)) {
            perror("kh1-pcprof: timer_create");
            pp_state = 3;
            return;
        }
        memset(&it, 0, sizeof it);
        it.it_interval.tv_nsec = it.it_value.tv_nsec = 1000000;
        timer_settime(pp_timer, 0, &it, 0);
        pp_state = 2;
        printf("kh1-pcprof: sampling frames %lu-%lu\n", pp_from, pp_to);
    }
    if (pp_state == 2 && frame >= pp_to) {
        FILE *f;
        unsigned i, n;
        timer_delete(pp_timer);
        pp_state = 3;
        n = pp_n;
        f = fopen(pp_file, "w");
        if (!f) {
            perror(pp_file);
            return;
        }
        fprintf(f, "# frames %lu-%lu, %u samples\n", pp_from, pp_to, n);
        for (i = 0; i < n; i++) fprintf(f, "%08x %08x %u\n", pp_buf[3 * i], pp_buf[3 * i + 1], pp_buf[3 * i + 2]);
        fclose(f);
        printf("kh1-pcprof: %u samples to %s\n", n, pp_file);
    }
}
#else
void kh1_pcprof_frame(unsigned long frame) { (void)frame; }
#endif
