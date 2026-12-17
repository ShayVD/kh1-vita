/*
 * 0.4.9 (config crashrep=; docs/tenkaichi3-comparison.md item 2): a crash's report written by the game itself.
 *
 * kubridge (the kernel plugin most Vita setups carry; libkubridge_stub_weak: without it the registration fails and
 * the log says so) calls a handler in the crashing thread on a data abort, a prefetch abort or an undefined
 * instruction.  The handler writes ux0:data/kh1/crash.txt: the kind, the thread's name, PC and LR as addresses in
 * the ELF (out/vita/kh1.elf is linked at 0x81000000: `arm-vita-eabi-addr2line -fe out/vita/kh1.elf <address>`
 * names the function), the fault address, the registers, and the words on the thread's stack that point into the
 * code (the calls that led there, nearest first; some are stale).
 *
 *   crashrep=1 (the default): after writing it, the handlers are released and the handler returns, so the fault
 *              happens again with no handler and the system writes its psp2core as before;
 *   crashrep=2: the process ends after writing it (no psp2core; for a console where a crashed game stays frozen);
 *   crashrep=0: no handlers.
 *
 * At the next start, kh1_vita_crashrep_init copies a crash.txt it finds into kh1.log (the lines start "kh1-crash:")
 * and renames it crash.txt.1, so the log pulled over FTP has the last crash in it.
 */
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <kubridge.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef unsigned int u32;

extern void kh1_vita_log(const char *fmt, ...);
#define vlog kh1_vita_log
extern const char kh1_vita_dir[];

int kh1_vita_crashrep = 1;

#define ELF_BASE 0x81000000u /* (the ELF's first LOAD segment: the code) */

static char cr_path[96];
static char cr_buf[4096];
static int cr_len;
static volatile int cr_busy;
static u32 code_at, code_size, data_at, data_size;

static void cr_put(const char *fmt, ...) {
    va_list ap;
    int n;
    if (cr_len >= (int)sizeof cr_buf - 1) return;
    va_start(ap, fmt);
    n = vsnprintf(cr_buf + cr_len, sizeof cr_buf - (unsigned)cr_len, fmt, ap);
    va_end(ap);
    if (n > 0) cr_len = cr_len + n < (int)sizeof cr_buf - 1 ? cr_len + n : (int)sizeof cr_buf - 1;
}

/* an address in the code as the ELF's address, or 0 */
static u32 in_code(u32 a) { return code_size && a - code_at < code_size ? a - code_at + ELF_BASE : 0; }

static void cr_addr(const char *name, u32 a) {
    u32 e = in_code(a & ~1u);
    if (e)
        cr_put("kh1-crash: %s %08x (ELF %08x)\n", name, a, e);
    else if (data_size && a - data_at < data_size)
        cr_put("kh1-crash: %s %08x (data +%x)\n", name, a, a - data_at);
    else
        cr_put("kh1-crash: %s %08x\n", name, a);
}

static void cr_handler(KuKernelExceptionContext *c) {
    static const char *const kind[3] = { "data abort", "prefetch abort", "undefined instruction" };
    const SceUInt32 *r = &c->r0;
    SceKernelThreadInfo ti;
    SceUID fd;
    int i, n = 0, k;
    if (__atomic_exchange_n(&cr_busy, 1, __ATOMIC_ACQ_REL)) /* (another thread crashed while this one writes) */
        for (;;) sceKernelDelayThread(1000000);
    memset(&ti, 0, sizeof ti);
    ti.size = sizeof ti;
    if (sceKernelGetThreadInfo(sceKernelGetThreadId(), &ti) < 0) ti.name[0] = 0;
    cr_len = 0;
    cr_put("kh1-crash: %s in thread \"%s\"\n", c->exceptionType < 3 ? kind[c->exceptionType] : "exception", ti.name);
    cr_addr("pc", c->pc);
    cr_addr("lr", c->lr);
    cr_addr("fault address", c->FAR);
    cr_put("kh1-crash: fsr %08x spsr %08x fpscr %08x\n", c->FSR, c->SPSR, c->FPSCR);
    for (i = 0; i < 13; i += 4) {
        cr_put("kh1-crash:");
        for (k = i; k < i + 4 && k < 13; k++) cr_put(" r%d %08x", k, r[k]);
        cr_put("\n");
    }
    cr_put("kh1-crash: sp %08x, the thread's stack %08x + %x\n", c->sp, (u32)ti.stack, (u32)ti.stackSize);
    cr_put("kh1-crash: code addresses on the stack (ELF), nearest first:");
    if (!(c->sp & 3) && ti.stack && c->sp - (u32)ti.stack < (u32)ti.stackSize) {
        const u32 *p = (const u32 *)c->sp, *end = (const u32 *)((u32)ti.stack + (u32)ti.stackSize);
        for (; p < end && n < 64; p++) {
            u32 e = (*p & 1) ? in_code(*p & ~1u) : 0; /* (Thumb return addresses have bit 0 set) */
            if (e) {
                cr_put(" %08x", e);
                n++;
            }
        }
    }
    cr_put("\n");
    fd = sceIoOpen(cr_path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd >= 0) {
        sceIoWrite(fd, cr_buf, (SceSize)cr_len);
        sceIoClose(fd);
    }
    if (kh1_vita_crashrep == 2) sceKernelExitProcess(0);
    for (k = 0; k < 3; k++) kuKernelReleaseExceptionHandler((SceUInt32)k); /* (the fault again, the system's dump) */
}

/* at the start, after the log opens: the last run's crash.txt into the log, then the handlers */
void kh1_vita_crashrep_init(void) {
    static SceKernelModuleInfo mi;
    char old[100];
    SceUID fd, id;
    int k, r;
    snprintf(cr_path, sizeof cr_path, "%s/crash.txt", kh1_vita_dir);
    fd = sceIoOpen(cr_path, SCE_O_RDONLY, 0);
    if (fd >= 0) {
        int got = sceIoRead(fd, cr_buf, sizeof cr_buf - 1);
        char *s, *e;
        sceIoClose(fd);
        cr_buf[got > 0 ? got : 0] = 0;
        vlog("kh1-vita: crashrep: the last run crashed (%s, kept as crash.txt.1):\n", cr_path);
        for (s = cr_buf; *s; s = e) {
            e = strchr(s, '\n');
            e = e ? e + 1 : s + strlen(s);
            vlog("%.*s%s", (int)(e - s), s, e[-1] == '\n' ? "" : "\n");
        }
        snprintf(old, sizeof old, "%s.1", cr_path);
        sceIoRemove(old);
        sceIoRename(cr_path, old);
    }
    if (!kh1_vita_crashrep) {
        vlog("kh1-vita: crashrep=0: no crash report\n");
        return;
    }
    id = sceKernelGetModuleIdByAddr((void *)&kh1_vita_crashrep_init);
    mi.size = sizeof mi;
    if (id >= 0 && sceKernelGetModuleInfo(id, &mi) >= 0) {
        code_at = (u32)mi.segments[0].vaddr;
        code_size = mi.segments[0].memsz;
        data_at = (u32)mi.segments[1].vaddr;
        data_size = mi.segments[1].memsz;
    }
    for (k = 0; k < 3; k++)
        if ((r = kuKernelRegisterExceptionHandler((SceUInt32)k, cr_handler, NULL, NULL)) < 0) {
            while (k--) kuKernelReleaseExceptionHandler((SceUInt32)k);
            vlog("kh1-vita: crashrep=%d: no crash report (kubridge's exception handlers: 0x%08x; is kubridge.skprx in "
                 "ur0:tai/config.txt?)\n", kh1_vita_crashrep, (u32)r);
            return;
        }
    vlog("kh1-vita: crashrep=%d: a crash is written to %s (%s after it)\n", kh1_vita_crashrep, cr_path,
         kh1_vita_crashrep == 2 ? "the game ends" : "the system's psp2core as before");
}
