/* The sound's equality test (2026-11-11, native-plan stage 8 "What is left"): a sound recording (host/port/iop.c's
 * kh1_iop_rec: the Vita's config.txt sndrec=1, or tools/host/sndplay.c's SNDPLAY_REC=FILE) replayed through the
 * user's driver (host/port/iop.c, its translation out/gen/iop_rec.c) and the mix (host/port/spu2.c) once per
 * setting of their switches, each setting's output compared sample by sample with the first's (the plain C: sndneon=0,
 * iopmem=0).  Also the time the ticks and the mix took per setting (the host's own clock: the comparison between
 * settings is what counts).
 *
 *   cc -O2 -DKH1_HOST -DKH1_IOP_REC -Iinclude -Iout/gen -Ihost/port -o snd_test tests/host/snd_test.c \
 *       host/port/iop.c host/port/spu2.c
 *   snd_test REC [SNDNEON:IOPMEM ...]          # default settings: 0:0 7:0 127:0 127:1 (see kh1_spu2_neon)
 *   snd_test REC --from T0 --to T1 ...         # compare (and time) only ticks T0..T1 (the replay still runs them all)
 *   snd_test REC --wav OUT.wav                 # also write the first setting's output
 *   snd_test REC --stop T --nofork 7:1         # the first T ticks only, in this process (for a profiler)
 *   snd_test REC --prof 127:1 255:1            # also the mix by pass (spu2.c's sndprof, 2026-11-19 #216) per setting
 *
 * It runs on any host: the recording holds every byte the driver took from the EE, so no EE address is read (the
 * replay's hooks in iop.c), and every answer that depends on the Vita's mix timing (ENVX 'E', libsd's other reads
 * 'A').  A recording made before 2026-11-21 (#220) holds no 'A': its replay answers those reads itself and can lose
 * the sync with its own 'O' records ("a sceSifGetOtherData ... the recording does not hold").  The ARM builds
 * (-mfpu=neon under qemu-arm, or aarch64) run the NEON forms; elsewhere the bits pick the forms' C.  Exit 1 when any
 * setting's output differs from the first's. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include "common.h"
#include "iop.h"

int kh1_spu2_find_presets(const u8 *irx, u32 size);
void kh1_spu2_reset(void);
void kh1_spu2_mix(s16 *out, int frames);
void kh1_spu2_set_deferred(int on);
void kh1_spu2_tick_mark(void);
int kh1_spu2_apply_tick(void);
extern u32 (*kh1_spu2_replay_env)(u32 param);
extern u32 (*kh1_iop_replay_sd)(int fn, u32 param, u32 live);
extern int kh1_spu2_neon;
extern int kh1_iop_mem_fast;
extern u32 kh1_spu2_calls[8];
extern int kh1_spu2_prof;
extern u64 (*kh1_spu2_clock_ns)(void);
extern u64 kh1_spu2_prof_ns[7];
extern u32 kh1_spu2_prof_n[8];
static int prof; /* --prof: spu2.c's per-pass times and voice counts */

static u8 *rec;
static u32 stop_at = 0xFFFFFFFFu; /* --stop T: the replay ends after T ticks (a profile's short run) */
static int no_fork;               /* --nofork: one setting, in this process (a profiler's run) */
static size_t rec_size;
typedef struct { u32 tag, a, b, c, d, len; } Hdr;

static const Hdr *at(size_t off) { return (const Hdr *)(rec + off); }
static size_t next_off(size_t off) { return off + sizeof(Hdr) + ((at(off)->len + 3) & ~3u); }

/* the side streams the replay's hooks read, each its own cursor over the whole file */
static size_t o_cur, e_cur, a_cur;
static int has_a; /* the recording holds libsd's reads ('A', 2026-11-21 #220); older ones replay their own */
static u32 n_bad;
static size_t seek(size_t cur, u32 tag) {
    while (cur < rec_size && at(cur)->tag != tag) cur = next_off(cur);
    return cur;
}
static const u8 *other(u32 size) {
    const u8 *p;
    o_cur = seek(o_cur, 'O');
    if (o_cur >= rec_size || at(o_cur)->len != size) {
        if (n_bad++ < 4) printf("snd_test: a sceSifGetOtherData of %u bytes the recording does not hold\n", size);
        return 0;
    }
    p = rec + o_cur + sizeof(Hdr);
    o_cur = next_off(o_cur);
    return p;
}
static u32 env(u32 param) {
    u32 v;
    e_cur = seek(e_cur, 'E');
    if (e_cur >= rec_size || at(e_cur)->a != param) {
        if (n_bad++ < 4) printf("snd_test: an ENVX read (0x%x) the recording does not hold\n", param);
        return 0;
    }
    v = at(e_cur)->b;
    e_cur = next_off(e_cur);
    return v;
}

static u32 sd_read(int fn, u32 param, u32 live) {
    u32 v;
    if (!has_a) return live;
    a_cur = seek(a_cur, 'A');
    if (a_cur >= rec_size || at(a_cur)->a != (u32)fn || at(a_cur)->b != param) {
        if (n_bad++ < 4) printf("snd_test: a libsd read (%d, 0x%x) the recording does not hold\n", fn, param);
        return live;
    }
    v = at(a_cur)->c;
    a_cur = next_off(a_cur);
    return v;
}

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

typedef struct {
    double tick_s, mix_s;
    u32 ticks, insns, bad;
    u32 calls[8];
    u64 prof_ns[7];
    u32 prof_n[8];
} Stats;

static u64 clock_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (u64)t.tv_sec * 1000000000u + (u64)t.tv_nsec;
}

/* one replay: every tick's 200 stereo samples into out; the time of ticks t0..t1 */
static void replay(int neon, int mem, s16 *out, u32 t0, u32 t1, Stats *st) {
    static u8 sendbuf[0x2000], recvbuf[0x2000];
    size_t off;
    int deferred = 0;
    u32 t = 0;
    double a, b, c;
    memset(st, 0, sizeof *st);
    kh1_spu2_reset();
    kh1_spu2_neon = neon;
    kh1_iop_mem_fast = mem;
    kh1_spu2_prof = prof;
    kh1_spu2_clock_ns = clock_ns;
    kh1_iop_replay_other = other;
    kh1_iop_replay_no_ee = 1;
    kh1_spu2_replay_env = env;
    kh1_iop_replay_sd = sd_read;
    o_cur = e_cur = a_cur = 0;
    n_bad = 0;
    for (off = 0; off < rec_size; off = next_off(off)) {
        const Hdr *h = at(off);
        const u8 *p = rec + off + sizeof(Hdr);
        switch (h->tag) {
        case 'S': kh1_spu2_find_presets(p, h->len); break;
        case 'L':
            if (kh1_iop_load(p, h->len) != 0) { printf("snd_test: the driver did not load\n"); exit(2); }
            break;
        case 'D':
            deferred = (int)h->a;
            kh1_spu2_set_deferred(deferred);
            break;
        case 'R':
            if (h->c > sizeof sendbuf || h->d > sizeof recvbuf) { printf("snd_test: an RPC too big\n"); exit(2); }
            memcpy(sendbuf, p, h->len);
            memset(sendbuf + h->len, 0xFF, h->c - h->len);
            kh1_iop_rpc(h->a, h->b, sendbuf, (int)h->c, recvbuf, (int)h->d);
            break;
        case 'T':
            a = now();
            kh1_iop_tick();
            if (deferred) kh1_spu2_tick_mark();
            b = now();
            if (deferred) kh1_spu2_apply_tick();
            kh1_spu2_mix(out + 400 * (size_t)t, 200);
            c = now();
            if (t >= t0 && t <= t1) {
                st->tick_s += b - a;
                st->mix_s += c - b;
                st->ticks++;
            }
            t++;
            break;
        }
        if (t >= stop_at) break;
    }
    st->insns = kh1_iop_insns;
    st->bad = n_bad;
    memcpy(st->calls, kh1_spu2_calls, sizeof st->calls);
    memcpy(st->prof_ns, kh1_spu2_prof_ns, sizeof st->prof_ns);
    memcpy(st->prof_n, kh1_spu2_prof_n, sizeof st->prof_n);
}

int main(int argc, char **argv) {
    static const char *defaults[] = { "0:0", "7:0", "127:0", "127:1" };
    const char *sets[32];
    int nset = 0, i, fail = 0;
    u32 t0 = 0, t1 = 0xFFFFFFFFu, ticks = 0;
    const char *wav_path = 0;
    FILE *f;
    size_t off;
    s16 *outs;
    Stats *stats;
    if (argc < 2) {
        fprintf(stderr, "usage: snd_test REC [--from T] [--to T] [--wav OUT] [SNDNEON:IOPMEM ...]\n");
        return 2;
    }
    for (i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--from") && i + 1 < argc) t0 = (u32)strtoul(argv[++i], 0, 0);
        else if (!strcmp(argv[i], "--to") && i + 1 < argc) t1 = (u32)strtoul(argv[++i], 0, 0);
        else if (!strcmp(argv[i], "--wav") && i + 1 < argc) wav_path = argv[++i];
        else if (!strcmp(argv[i], "--stop") && i + 1 < argc) stop_at = (u32)strtoul(argv[++i], 0, 0);
        else if (!strcmp(argv[i], "--nofork")) no_fork = 1;
        else if (!strcmp(argv[i], "--prof")) prof = 1;
        else if (nset < 32) sets[nset++] = argv[i];
    }
    if (!nset)
        for (i = 0; i < (int)(sizeof defaults / sizeof *defaults); i++) sets[nset++] = defaults[i];
    f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 2; }
    fseek(f, 0, SEEK_END);
    rec_size = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    rec = malloc(rec_size + 16);
    if (!rec || fread(rec, 1, rec_size, f) != rec_size) { perror(argv[1]); return 2; }
    fclose(f);
    for (off = 0; off + sizeof(Hdr) <= rec_size; off = next_off(off))
        if (at(off)->tag == 'T') ticks++;
        else if (at(off)->tag == 'A') has_a = 1;
    if (off != rec_size) {
        rec_size = off; /* a recording cut short (the Vita stopped mid-write): replay its whole records */
        printf("snd_test: the recording ends inside a record: the last one is left out\n");
    }
    if (t1 >= ticks) t1 = ticks ? ticks - 1 : 0;
    if (stop_at && t1 >= stop_at) t1 = stop_at - 1;
    printf("snd_test: %s: %u ticks (%.1f s of sound), %zu bytes; ticks %u..%u compared\n", argv[1], ticks, ticks / 240.0,
           rec_size, t0, t1);
    /* each setting in its own process (the driver's and the mix's state start from nothing), into shared memory */
    outs = mmap(0, (size_t)nset * ticks * 800 + 16, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    stats = mmap(0, sizeof(Stats) * (size_t)nset, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (outs == MAP_FAILED || stats == MAP_FAILED) { perror("mmap"); return 2; }
    for (i = 0; i < nset; i++) {
        int neon = 0, mem = 0, status;
        pid_t pid;
        sscanf(sets[i], "%i:%i", &neon, &mem);
        fflush(stdout);
        if (no_fork) {
            replay(neon, mem, outs + (size_t)i * ticks * 400, t0, t1, &stats[i]);
            continue;
        }
        pid = fork();
        if (pid == 0) {
            replay(neon, mem, outs + (size_t)i * ticks * 400, t0, t1, &stats[i]);
            _exit(0);
        }
        waitpid(pid, &status, 0);
        if (!WIFEXITED(status) || WEXITSTATUS(status)) { printf("snd_test: setting %s crashed\n", sets[i]); return 1; }
    }
    for (i = 0; i < nset; i++) {
        const s16 *a = outs, *b = outs + (size_t)i * ticks * 400;
        size_t k, n0 = (size_t)t0 * 400, n1 = ((size_t)t1 + 1) * 400, diff = 0, first = 0;
        int maxd = 0;
        for (k = n0; k < n1; k++)
            if (a[k] != b[k]) {
                int d = abs(a[k] - b[k]);
                if (!diff++) first = k;
                if (d > maxd) maxd = d;
            }
        int neon = 0, mem = 0;
        sscanf(sets[i], "%i:%i", &neon, &mem);
        printf("snd_test: sndneon=%-3d iopmem=%d  ticks %7.1f ms  mix %7.1f ms  (per 2 s: %6.2f / %6.2f ms)  %u IOP insns  "
               "%s",
               neon, mem, stats[i].tick_s * 1e3,
               stats[i].mix_s * 1e3, stats[i].ticks ? stats[i].tick_s * 1e3 * 480 / stats[i].ticks : 0,
               stats[i].ticks ? stats[i].mix_s * 1e3 * 480 / stats[i].ticks : 0, stats[i].insns,
               stats[i].bad ? "REPLAY OFF ITS RECORDING " : "");
        if (diff) {
            printf("DIFFERS: %zu samples, the first at tick %zu, by up to %d\n", diff, first / 400, maxd);
            fail = 1;
        } else
            printf("same\n");
        printf("snd_test:   forms run: reverb C %u, run4 %u, run4b %u; decode %u, split %u; wave %u, lin %u; quiet skipped %u\n",
               stats[i].calls[0], stats[i].calls[1], stats[i].calls[2], stats[i].calls[3], stats[i].calls[4],
               stats[i].calls[5], stats[i].calls[6], stats[i].calls[7]);
        if (prof) { /* the whole replay's passes, per 2 s of sound (480 ticks); the clock reads' own time included */
            const u64 *p = stats[i].prof_ns;
            const u32 *q = stats[i].prof_n;
            double k = q[0] ? 1e-6 * 480.0 / (q[0] / 1.0) : 0; /* stretches: one a tick here (200 frames) */
            printf("snd_test:   by pass, ms per 2 s: noise+clear %.2f, envelope %.2f, interpolation %.2f, decode %.2f, "
                   "sums %.2f, reverb %.2f, master %.2f\n",
                   p[0] * k, p[1] * k, (p[2] - p[3]) * k, p[3] * k, p[4] * k, p[5] * k, p[6] * k);
            printf("snd_test:   per 2 s: %.1f voice-stretches (%.1f silent by envelope, %.1f by volume, %.1f ended), "
                   "%.0f blocks, %.0f voice samples, %.0f clock reads\n",
                   q[1] * 480.0 / q[0], q[2] * 480.0 / q[0], q[3] * 480.0 / q[0], q[4] * 480.0 / q[0], q[5] * 480.0 / q[0],
                   q[6] * 480.0 / q[0], q[7] * 480.0 / q[0]);
        }
        if (stats[i].bad) fail = 1;
        if (i && stats[i].insns != stats[0].insns) {
            printf("snd_test:   the IOP instruction count differs from the first's (%u)\n", stats[0].insns);
            fail = 1;
        }
    }
    if (wav_path && (f = fopen(wav_path, "wb")) != 0) {
        u32 n = ticks * 800, riff = 36 + n;
        static const u8 fmt[16] = { 16, 0, 0, 0, 1, 0, 2, 0, 0x80, 0xBB, 0, 0, 0, 0xEE, 2, 0 };
        fwrite("RIFF", 1, 4, f);
        fwrite(&riff, 4, 1, f);
        fwrite("WAVEfmt ", 1, 8, f);
        fwrite(fmt, 1, 16, f);
        fwrite("\4\0\20\0data", 1, 8, f);
        fwrite(&n, 4, 1, f);
        fwrite(outs, 1, n, f);
        fclose(f);
    }
    printf("snd_test: %s\n", fail ? "FAILED" : "every setting the same");
    return fail;
}
