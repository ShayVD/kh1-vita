/* Stage 9: the override table's mask and timing (ovr.h). */
#include "ovr.h"

u32 kh1_ovr_mask = ~0u;
int kh1_ovr_prof;
u32 kh1_ovr_calls[OVR_COUNT], kh1_ovr_us[OVR_COUNT], kh1_ovr_timed[OVR_COUNT];
const char *const kh1_ovr_names[OVR_COUNT] = { "p21", "mtxmul", "apply1", "aabb", "clip8", "cull8", "mdldraw", "objwin", "mdlgs", "nodes", "ik", "motion", "mofuse", "wmpose", "wmobj", "wmcurve" };

char *getenv(const char *);
unsigned long strtoul(const char *, char **, int);

#ifdef KH1_VITA
unsigned long long sceKernelGetProcessTimeWide(void);
u32 kh1_ovr_now_us(void) { return (u32)sceKernelGetProcessTimeWide(); }
void kh1_ovr_env(void) {}
#else
#include <time.h>
/* (the host's neonprof=1 slows each timed call by a clock read, a system call under qemu: there the Dive's run
 * crashes in mapcoll at frame 4,741 whichever form runs, KH1_HOST_NEON=0 too, as it does not with the clock reads
 * replaced by a count; a timing-dependent path of the host's, not the overrides': docs/native-plan.md stage 9) */
u32 kh1_ovr_now_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u32)ts.tv_sec * 1000000u + (u32)(ts.tv_nsec / 1000);
}
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "capture.h"
static const char *cap_dir;
static u32 cap_n = 200000, cap_seen[OVR_COUNT], cap_kept[OVR_COUNT];
static FILE *cap_f[OVR_COUNT];
/* #235: the cos / sin memos' callers on other threads than their owner's (libvu0.c, skel.c); both must be 0 */
extern u32 kh1_vu0_cs_calls, kh1_vu0_cs_foreign, kh1_ovr_cs_calls, kh1_ovr_cs_foreign;
static void cs_report(void) {
    if (kh1_vu0_cs_calls || kh1_ovr_cs_calls)
        printf("kh1-host: cos / sin memos: libvu0's %u calls, %u from another thread; the overrides' %u calls, %u from "
               "another thread\n", kh1_vu0_cs_calls, kh1_vu0_cs_foreign, kh1_ovr_cs_calls, kh1_ovr_cs_foreign);
}
void kh1_ovr_env(void) {
    const char *m = getenv("KH1_HOST_NEON"), *p = getenv("KH1_HOST_NEONPROF"), *c = getenv("KH1_HOST_NEONCAP");
    if (m) kh1_ovr_mask = (u32)strtoul(m, 0, 0);
    if (p) kh1_ovr_prof = (int)strtoul(p, 0, 0);
    { /* natrb-8: KH1_HOST_IKPF (config ikpf=, host/ovr/ik.c) */
        extern int kh1_ovr_ikpf;
        const char *f = getenv("KH1_HOST_IKPF");
        if (f) kh1_ovr_ikpf = atoi(f);
    }
    { /* natrb-9: KH1_HOST_MOPF (config mopf=, host/ovr/motion.c) */
        extern int kh1_ovr_mopf;
        const char *f = getenv("KH1_HOST_MOPF");
        if (f) kh1_ovr_mopf = atoi(f);
    }
    if (c) { /* DIR[:N] */
        static char dir[512];
        char *k;
        snprintf(dir, sizeof dir, "%s", c);
        k = strchr(dir, ':');
        if (k) {
            *k = 0;
            cap_n = (u32)strtoul(k + 1, 0, 0);
        }
        cap_dir = dir;
    }
    atexit(cs_report);
}
/* the first cap_n calls, then 1 in 16 until 4 cap_n are kept */
int kh1_ovr_cap_on(int id) {
    u32 s;
    if (!cap_dir) return 0;
    s = cap_seen[id]++;
    if (cap_kept[id] >= 4 * cap_n) return 0;
    return s < cap_n || (s & 15) == 0;
}
void kh1_ovr_cap_put(int id, const void *rec, u32 n) {
    if (!cap_f[id]) {
        char path[600];
        snprintf(path, sizeof path, "%s/%s.cap", cap_dir, kh1_ovr_names[id]);
        cap_f[id] = fopen(path, "wb");
        if (!cap_f[id]) {
            perror(path);
            cap_dir = 0;
            return;
        }
    }
    fwrite(rec, 1, n, cap_f[id]);
    if (++cap_kept[id] % 4096 == 0) fflush(cap_f[id]);
}
#endif
