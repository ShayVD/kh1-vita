/* The SDK functions the game still calls by address, named (docs/sdk.md, the disassembly in
 * `kh1tool.py asm`) and mapped to the host libc or to nothing, for every port platform; plus the
 * libc pieces whose PS2 behaviour (newlib) the host libc does not share.  Not part of the PS2
 * build (it lives outside src/). */
#include "common.h"
#include "platform/dma.h"
#include "platform/gs.h"

typedef unsigned int size_t_;
void *bsearch(const void *, const void *, size_t_, size_t_, int (*)(const void *, const void *));
void *memset(void *, int, size_t_);
float cosf(float);
float sinf(float);
float tanf(float);
float acosf(float);
float kh1_ee_acosf(float);
float atan2f(float, float);
float fmodf(float, float);
int printf(const char *, ...);
void abort(void);

float asinf(float);
/* 2026-12-02 (tools/host/census.py EE_MATH, docs/black-after-scenes.md "Wonderland, 0.0.245"): the SDK's fdlibm
 * acosf / asinf as the EE ran them.  Out of [-1, 1] (or a NaN's bits, which the EE's FPU reads as a large number) they
 * return (x - x) / (x - x), a 0 / 0, which the EE's FPU makes +FLT_MAX (sign of 0 ^ 0); in range they are the libm's
 * (the same fdlibm code), but for acosf's two constant answers (#565): near 0 (up to 2^-57 either way) it returns
 * pio2_hi + pio2_lo, which ee-gcc chopped to 0x3FC90FDA (0x0026CD00), just under pi / 2, and at -1 pi + 2 * pio2_lo,
 * chopped to 0x40490FDA (0x0026CCB4); the ports' libm rounds both to nearest, one step up and past the true angle.  A
 * turn by acosf(0) (src/util/vecutil.c func_00121860) then ends on the wrong side: an actor moved straight up or down
 * (the first Darkside, raised by its event) turned round.  Other answers may still differ from the EE's in the last bit */
unsigned int kh1_nan_kept[32]; /* (include/platform/math.h PlatKeepf: the camera yaw's stores that would have been NaN) */
u32 kh1_ee_math_n[2]; /* acosf, asinf calls out of [-1, 1] (the watchdog's eemath line) */
int kh1_ee_math = 1;   /* config eemath=, host KH1_HOST_EEMATH; 0: the libm's NaN and its own acosf(0), as before */
/* 2026-12-07 (docs/black-after-scenes.md "Deep Jungle, 0.0.259"): who calls out of range, and with what: a NaN
 * argument (a NaN made before the call) or a finite one past 1 (the call's own 0 / 0).  The first 8 callers by
 * return address, each with its counts; the watchdog's eemath line prints them (address - the log's code base + the
 * ELF's link address, then addr2line) */
u32 kh1_ee_math_nan[2]; /* of kh1_ee_math_n: NaN arguments */
struct kh1_ee_caller { const void *ra; u32 fn, n, nan; } kh1_ee_callers[8];
static void ee_note(int fn, u32 w, const void *ra) {
    int i, nan = (w & 0x7F800000u) == 0x7F800000u && (w & 0x7FFFFFu);
    kh1_ee_math_n[fn]++; /* (counted with eemath=0 too) */
    if (nan) kh1_ee_math_nan[fn]++;
    for (i = 0; i < 8; i++)
        if (!kh1_ee_callers[i].ra || (kh1_ee_callers[i].ra == ra && kh1_ee_callers[i].fn == (u32)fn)) {
            kh1_ee_callers[i].ra = ra;
            kh1_ee_callers[i].fn = (u32)fn;
            kh1_ee_callers[i].n++;
            if (nan) kh1_ee_callers[i].nan++;
            return;
        }
}
float kh1_ee_acosf(float x) {
    u32 w;
    __builtin_memcpy(&w, &x, 4);
    if (kh1_ee_math && (w & 0x7FFFFFFFu) <= 0x23000000u) return 1.57079625f; /* 0x3FC90FDA */
    if (kh1_ee_math && w == 0xBF800000u) return 3.1415925f;                  /* 0x40490FDA */
    if ((w & 0x7FFFFFFFu) <= 0x3F800000u) return acosf(x);
    ee_note(0, w, __builtin_return_address(0));
    return kh1_ee_math ? 3.40282347e38f : acosf(x);
}
float kh1_ee_asinf(float x) {
    u32 w;
    __builtin_memcpy(&w, &x, 4);
    if ((w & 0x7FFFFFFFu) <= 0x3F800000u) return asinf(x);
    ee_note(1, w, __builtin_return_address(0));
    return kh1_ee_math ? 3.40282347e38f : asinf(x);
}
#ifndef KH1_VITA
int printf(const char *, ...);
char *getenv(const char *);
int atoi(const char *);
__attribute__((constructor)) static void ee_math_env(void) {
    if (getenv("KH1_HOST_EEMATH")) kh1_ee_math = atoi(getenv("KH1_HOST_EEMATH"));
}
__attribute__((destructor)) static void ee_math_report(void) {
    printf("kh1-host: eemath=%d: %u acosf and %u asinf calls out of [-1, 1] answered +FLT_MAX (the EE's 0 / 0)\n",
           kh1_ee_math, kh1_ee_math_n[0], kh1_ee_math_n[1]);
    {
        unsigned i, n = 0;
        for (i = 0; i < 32; i++) n += kh1_nan_kept[i];
        printf("kh1-host: nankeep: %u camera yaw stores kept from a NaN", n);
        for (i = 0; i < 32; i++)
            if (kh1_nan_kept[i]) printf(" #%u:%u", i, kh1_nan_kept[i]);
        printf("\n");
    }
}
#endif

/* libc / libm (0x0024f318 ... 0x0026b9c0) */
void *func_0024f318(const void *key, const void *base, size_t_ n, size_t_ size,
                    int (*cmp)(const void *, const void *)) {
    return bsearch(key, base, n, size, cmp); /* bsearch */
}
void *func_00250054(void *d, int c, size_t_ n) { return memset(d, c, n); } /* memset */
float func_0026b6f8(float x) { return cosf(x); }
float func_0026b7d0(float x) { return sinf(x); }
float func_0026b8b8(float x) { return tanf(x); }
float func_0026b978(float x) { return kh1_ee_acosf(x); } /* (2026-12-02: the EE's answer, below) */
float func_0026b9a8(float y, float x) { return atan2f(y, x); }
float func_0026b9c0(float x, float y) { return fmodf(x, y); }

/* newlib's rand (0x00250d50 / 0x00250d68, docs/sdk.md): the host libc's differs, and the game's
 * random sequences (drops, AI) should not */
static u64 rand_next = 1;
void srand(unsigned int seed) { rand_next = seed; }
int rand(void) {
    rand_next = rand_next * 0x5851F42D4C957F2DULL + 1;
    return (int)((rand_next >> 32) & 0x7FFFFFFF);
}

/* newlib's __assert(file, line, expression): glibc's takes (expression, file, line).  The Vita's
 * libc is newlib: its own __assert is the same call */
#ifndef KH1_VITA
void __assert(const char *file, int line, const char *expr) {
    printf("assertion \"%s\" failed: file \"%s\", line %d\n", expr, file, line);
    abort();
}
#endif

/* __main (0x00262c78): gcc's once-only __do_global_ctors; the host runs constructors itself */
void func_00262c78(void) {}

/* sceGsSyncVCallback (0x00266a10: replaces the INTC 2 (VBlank start) handler, returns the old
 * one): kept for the platform's vsync to call (kh1_vsync_cb); the null platform never does */
void *kh1_vsync_cb;
#define vsync_cb kh1_vsync_cb
void *func_00266a10(void *fn) {
    void *old = vsync_cb;
    vsync_cb = fn;
    return old;
}

/* sceDmaGetChan / sceDmaSend (0x00266c08 / 0x00266f38) and sceGsSyncPath, which three drafts
 * of unmatched functions (shift/drafts.tsv) call directly: the dma.h / gs.h calls */
void *func_00266c08(int id) { return PlatDmaGetChan(id); }
void func_00266f38(void *ch, void *tag) { PlatDmaSend((PlatDmaChan *)ch, tag); }
int sceGsSyncPath(int mode, unsigned short timeout) { return PlatGsSyncPath(mode, timeout); }

/* sceDmaReset (0x00266c30): dma.h's chains need no reset */
int func_00266c30(int mode) { return 0; }

/* sceIpuInit / sceIpuSync (src/game/dkmovie.c): the movie decision (vita-port-plan section 3) */
void sceIpuInit(void) {}
int sceIpuSync(int mode, unsigned short timeout) { return 0; }

/* Entries of SDK tables in the data blob (src/data/data_0035.s, data_0046.s: FlushCache /
 * SyncDCache, newlib's stdio and the kernel's handlers); the game never calls them off the EE */
void func_002583e0(void) {} /* FlushCache */
void func_00258a58(void) {} /* SyncDCache */
void func_00259468(void) {} /* a putchar that writes \r before \n (func_00259380) */
void func_0025f3f0(void) {} /* word copies of kernel tables */
void func_0025f428(void) {}
void func_0025f620(void) {}
void func_0025f790(void) {}
void func_0025fa40(void) {}
void func_002608e0(void) {}
