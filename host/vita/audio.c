/* The Vita's sound output (docs/sound-spec.md "The IOP on the port", docs/vita-build.md "Sound"):
 * once host/port/snd.c has the user's own sound driver running (the game's bind, RPC 0), three
 * threads play it.
 *   - the tick thread (kh1_snd_iop) runs the driver's 240 Hz ticks a few ticks ahead of the mixer;
 *   - the mixer (kh1_snd_mix) applies each tick's SPU2 writes and mixes its 200 samples into a ring
 *     about 64 ms ahead of the output.
 *     Both run at a lower priority than the game's own threads and on any core (config.txt's
 *     sndcore= pins both to one), so they take the time the game leaves, on two cores at once, and
 *     never hold up a frame;
 *   - the output (kh1_snd_out) hands the ring's samples to sceAudioOut's main port at 48 kHz, 256 at a
 *     time, and blocks until the last ones have played: it is paced by the audio hardware and does
 *     almost no work, so it runs at a high priority.  When the ring runs dry it plays silence for
 *     the gap (counted as short on the watchdog's sound line) rather than wait.
 * The game thread only copies its per-frame command queue into snd.c's FIFO; the sounds it starts
 * play about 100 ms later.  The ring and the output thread are vita-port-kit's (vita/runtime/audioout, vendored:
 * docs/vita-port-kit.md): the plain ring, the mixer paced by its level.
 * Not part of the PS2 build. */
#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/cpu.h>
#include <psp2/io/fcntl.h>
#include <string.h>
#include "common.h"
#include "../../third_party/vita-port-kit/vita/runtime/audioout/vpk_audio_out.h"
void kh1_vita_thread_note(int uid, const char *name); /* main.c: the watchdog's `threads:` line */

void kh1_vita_log(const char *fmt, ...);
#define vlog kh1_vita_log
int kh1_snd_tick_step(void);
int kh1_snd_mix_step(s16 *out);
void kh1_snd_threads_begin(void);
void kh1_snd_set_lock(void (*l)(void), void (*u)(void));
extern void (*kh1_snd_started)(void);
extern int kh1_snd_wanted;

#define AUDIO_GRAIN 256
#define RING 8192        /* frames (stereo pairs), a power of two */
#define LEAD 3072        /* how far the mixer runs ahead: 64 ms (the tick thread adds up to 33) */

int kh1_vita_snd = 1;       /* config.txt's snd= (0: the null server, no sound) */
/* config.txt's sndcore= (-1: any of cores 0-2; 0, 1 or 2 pins the tick thread and the mixer; 3, the default since
 * 0.0.13: all three sound threads on the fourth core, SCE_KERNEL_CPU_MASK_SYSTEM, which apps share with the system).
 * The 0.0.12 logs: the sound took ~700-800 ms of CPU every 2 s above the game's priority on cores 0-2, all three of
 * them the frame's limit by turns.  When the system refuses the mask (no CapUnlocker kernel plugin): with no
 * sndcore= line the tick thread and the mixer float over cores 0-2 (#213, 2026-11-19: 0.7.10 to 0.8.x pinned them
 * to core 1, the GS worker's, +0.7 pictures/s on a First District walk, but in Traverse Town's fights the worker's
 * particle draws and the sound's ~750 ms filled core 1; floating: 24.8 against 22.9 pictures/s in the fight's room,
 * the worst window 14.0 against 8.5, docs/sndcore-default.md); sndcore=1 pins them to core 1 as 0.7.10 did (the off
 * switch for this default), and sndcore=-1 asks for floating outright.
 * #218 (2026-11-20): in game-bound scenes (Destiny Islands' room 3 cutscene, the owner's log of 2026-11-19) floating
 * left the sound on core 0, the game thread's, in 74 of 77 windows while cores 1 and 2 had room.  Two settings that
 * never use core 0, for the console's A/B (docs/sndcore-default.md); the default is unchanged until it is measured:
 *   sndcore=12 (or 1-2)  the tick thread and the mixer on cores 1-2 (SCE_KERNEL_CPU_MASK_USER_1 | _USER_2), the
 *                        scheduler choosing between the GS worker's core and the GPU thread's;
 *   sndcore=-2           follows the load: core 1 while the GS worker leaves room for the sound, core 2 otherwise
 *                        (kh1_vita_snd_follow, once a watchdog window, from the threads' run clocks) */
#define SND_CORES12 12
#define SND_FOLLOW (-2)
int kh1_vita_snd_core = 3;
int kh1_vita_snd_core_set; /* main.c: config.txt had a sndcore= line */
static int snd_on_core3;
static SceUID snd_tick_uid = -1, snd_mix_uid = -1; /* the tick thread and the mixer (sndcore=-2 moves them) */
static int follow_core = 1;                        /* sndcore=-2: the core they are on now */
/* 2026-10-31: config.txt's sndprio=, the tick thread's and the mixer's priority against the game's threads
 * (0x10000100): negative above them, positive below.  -4, the default since Shay's Vita run of the Dive with
 * renderer=native: at 16 (below, as before) the three cores were busy and about a third of the buffers came out
 * short (garbled sound); at -4 the sound played clean.  The two threads are paced by the output (the mixer stops
 * 64 ms ahead), so above the game they take only what the sound needs */
int kh1_vita_snd_prio = -4;
u32 kh1_vita_snd_us;        /* the mixer's time mixing (the watchdog's sound line) */
u32 kh1_vita_snd_tick_us;   /* the tick thread's time in the driver */
u32 kh1_vita_snd_bufs;      /* buffers played */
u32 kh1_vita_snd_under;     /* buffers the ring could not fill (silence played in their gap) */
u32 kh1_vita_snd_queued;    /* frames in the ring at the last buffer */

static SceKernelLwMutexWork snd_mutex;
static SceUID room;         /* signalled by the output when it has taken a buffer */
static SceUID ticked, mixed; /* a tick done (for the mixer), a tick mixed (for the tick thread) */
static int port = -1;
static VpkAudioRing ring;   /* the plain ring (no rate control): RING frames */
static VpkAudioOut out;     /* the port and the output thread */

static void snd_lock(void) { sceKernelLockLwMutex(&snd_mutex, 1, 0); }
static u32 snd_clock(void) { return (u32)sceKernelGetProcessTimeWide(); }
extern u32 (*kh1_snd_clock_us)(void);
static void snd_unlock(void) { sceKernelUnlockLwMutex(&snd_mutex, 1); }
/* spu2.c's sndprof=1 (2026-11-19, #216): its passes' clock, the process clock's microseconds in nanoseconds */
enum { KH1_SP_NOISE, KH1_SP_ENV, KH1_SP_WAVE, KH1_SP_DECODE, KH1_SP_SUMS, KH1_SP_REVERB, KH1_SP_MASTER, KH1_SP_T };
enum { KH1_SP_STRETCHES, KH1_SP_VOICES, KH1_SP_ENV0, KH1_SP_VOL0, KH1_SP_ENDED, KH1_SP_BLOCKS, KH1_SP_SAMPLES, KH1_SP_CLOCKS,
       KH1_SP_N };
extern int kh1_spu2_prof, kh1_spu2_neon;
extern u64 (*kh1_spu2_clock_ns)(void);
extern u64 kh1_spu2_prof_ns[KH1_SP_T];
extern u32 kh1_spu2_prof_n[KH1_SP_N];
static u64 snd_clock_ns(void) { return (u64)sceKernelGetProcessTimeWide() * 1000u; }

static int tick_thread(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    for (;;) {
        u32 t0 = (u32)sceKernelGetProcessTimeWide();
        if (kh1_snd_tick_step()) {
            kh1_vita_snd_tick_us += (u32)sceKernelGetProcessTimeWide() - t0;
            sceKernelSignalSema(ticked, 1);
        } else {
            SceUInt timeout = 10000;
            sceKernelWaitSema(mixed, 1, &timeout);
        }
    }
    return 0;
}

/* 2026-12-03: the cutscene pause menu (menu.c) holds the game's sound: the mixer stops taking ticks, so the tick
 * thread, which runs at most SND_AHEAD ticks ahead of it (host/port/snd.c), stops too and nothing is made up after;
 * the output plays silence meanwhile */
volatile int kh1_vita_snd_hold;

static int mix_thread(SceSize args, void *argp) {
    static s16 buf[200 * 2] __attribute__((aligned(64)));
    (void)args;
    (void)argp;
    for (;;) {
        u32 level = vpk_audio_ring_level(&ring), t0, n;
        if (kh1_vita_snd_hold) {
            sceKernelDelayThread(5000);
            continue;
        }
        if (level > RING - 200 || level >= LEAD) {
            SceUInt timeout = 20000;
            sceKernelWaitSema(room, 1, &timeout);
            continue;
        }
        t0 = (u32)sceKernelGetProcessTimeWide();
        n = (u32)kh1_snd_mix_step(buf);
        if (!n) {
            SceUInt timeout = 10000;
            sceKernelWaitSema(ticked, 1, &timeout);
            continue;
        }
        kh1_vita_snd_us += (u32)sceKernelGetProcessTimeWide() - t0;
        sceKernelSignalSema(mixed, 1);
        vpk_audio_ring_push(&ring, buf, (int)n); /* fits: the level was checked above */
    }
    return 0;
}

/* the output thread (the kit's vpk_audio_out) after each grain's pull, before the grain plays: when the ring could
 * not fill it, silence played in the gap */
static void out_pulled(void *user, int got, const VpkAudioRing *r) {
    (void)user;
    if (got < AUDIO_GRAIN && !kh1_vita_snd_hold) kh1_vita_snd_under++;
    kh1_vita_snd_queued = r->last_level;
    sceKernelSignalSema(room, 1);
    kh1_vita_snd_bufs++;
}

/* the mod menu's volume (menu.c, config.txt's volume=): 0-100, of the output's 0 dB */
int kh1_vita_volume = 100;
void kh1_vita_audio_volume(int percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    kh1_vita_volume = percent;
    if (port >= 0) vpk_audio_out_volume(&out, percent);
}

static void start_output(void) {
    static const SceUInt masks[3] = { SCE_KERNEL_CPU_MASK_USER_0, SCE_KERNEL_CPU_MASK_USER_1, SCE_KERNEL_CPU_MASK_USER_2 };
    SceUID t;
    SceUInt mix_mask = kh1_vita_snd_core >= 0 && kh1_vita_snd_core <= 2 ? masks[kh1_vita_snd_core]
                       : kh1_vita_snd_core == 3                        ? SCE_KERNEL_CPU_MASK_SYSTEM
                       : kh1_vita_snd_core == SND_CORES12 ? SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2
                       : kh1_vita_snd_core == SND_FOLLOW  ? SCE_KERNEL_CPU_MASK_USER_1 /* follow from core 1 */
                                                          : SCE_KERNEL_CPU_MASK_USER_ALL;
    static const VpkAudioRingConfig rc = { RING, 0, 0, 0, 0, 0, 0 };
    /* the output above the game's threads (0x10000100): it only copies and waits */
    VpkAudioOutConfig oc = { SCE_AUDIO_OUT_PORT_TYPE_MAIN, AUDIO_GRAIN, 48000, 0, "kh1_snd_out", 0x10000100 - 16,
                             SCE_KERNEL_CPU_MASK_USER_ALL, 0x4000, out_pulled, 0 };
    oc.volume = kh1_vita_volume;
    if (kh1_vita_snd_core == 3) oc.cpu_mask = SCE_KERNEL_CPU_MASK_SYSTEM;
    vpk_audio_ring_init(&ring, &rc);
    port = vpk_audio_out_open(&out, &ring, &oc);
    if (port < 0) {
        vlog("kh1-vita: sound: no audio port (0x%08x)\n", port);
        return;
    }
    room = sceKernelCreateSema("kh1_snd_room", 0, 0, 64, 0);
    ticked = sceKernelCreateSema("kh1_snd_ticked", 0, 0, 64, 0);
    mixed = sceKernelCreateSema("kh1_snd_mixed", 0, 0, 64, 0);
    { /* 2026-12-13 (docs/spu2-ngs.md): the voices on the audio DSP, before the mixer's first stretch */
        int kh1_vita_ngs_init(void);
        kh1_vita_ngs_init();
    }
    kh1_snd_threads_begin();
    /* the game's threads run at 0x10000100: the tick thread and the mixer below them, the output above */
    t = sceKernelCreateThread("kh1_snd_iop", tick_thread, 0x10000100 + kh1_vita_snd_prio, 0x8000, 0, mix_mask, 0);
    if (t < 0 && mix_mask == SCE_KERNEL_CPU_MASK_SYSTEM) { /* the fourth core refused: cores 0-2 as before */
        /* #213 (2026-11-19): the default floats over cores 0-2 (0.7.10 to 0.8.x pinned it to core 1; sndcore=1 does) */
        vlog("kh1-vita: sound: core 3 refused (0x%08x), the sound on cores 0-2 (the default; sndcore=1 pins it to "
             "core 1)\n", t);
        kh1_vita_snd_core = -1;
        mix_mask = SCE_KERNEL_CPU_MASK_USER_ALL;
        t = sceKernelCreateThread("kh1_snd_iop", tick_thread, 0x10000100 + kh1_vita_snd_prio, 0x8000, 0, mix_mask, 0);
    }
    snd_on_core3 = mix_mask == SCE_KERNEL_CPU_MASK_SYSTEM;
    if (t < 0 || sceKernelStartThread(t, 0, 0) < 0) {
        vlog("kh1-vita: sound: no tick thread (0x%08x)\n", t);
        return;
    }
    kh1_vita_thread_note(t, "sound ticks");
    snd_tick_uid = t;
    t = sceKernelCreateThread("kh1_snd_mix", mix_thread, 0x10000100 + kh1_vita_snd_prio, 0x8000, 0, mix_mask, 0);
    if (t < 0 || sceKernelStartThread(t, 0, 0) < 0) {
        vlog("kh1-vita: sound: no mixer thread (0x%08x)\n", t);
        return;
    }
    kh1_vita_thread_note(t, "sound mix");
    snd_mix_uid = t;
    t = vpk_audio_out_start(&out);
    if (t < 0 && oc.cpu_mask == SCE_KERNEL_CPU_MASK_SYSTEM) { /* only the output refused core 3 */
        vlog("kh1-vita: sound: the output refused core 3 (0x%08x), on cores 0-2\n", t);
        out.cfg.cpu_mask = SCE_KERNEL_CPU_MASK_USER_ALL;
        t = vpk_audio_out_start(&out);
    }
    if (t < 0) {
        vlog("kh1-vita: sound: no output thread (0x%08x)\n", t);
        return;
    }
    kh1_vita_thread_note(t, "sound out");
    if (snd_on_core3)
        vlog("kh1-vita: sound: the disc's driver ticking and mixing on core 3 (the system's, shared; sndcore=3), "
             "%d ms ahead, 48 kHz\n", LEAD * 1000 / 48000);
    else if (kh1_vita_snd_core >= 0 && kh1_vita_snd_core <= 2)
        vlog("kh1-vita: sound: the disc's driver ticking and mixing on core %d, %d ms ahead, 48 kHz\n",
             kh1_vita_snd_core, LEAD * 1000 / 48000);
    else if (kh1_vita_snd_core == SND_CORES12)
        vlog("kh1-vita: sound: the disc's driver ticking and mixing on cores 1-2 (never the game thread's core 0; "
             "sndcore=12), %d ms ahead, 48 kHz\n", LEAD * 1000 / 48000);
    else if (kh1_vita_snd_core == SND_FOLLOW)
        vlog("kh1-vita: sound: the disc's driver ticking and mixing on core 1, moved to core 2 when the GS worker "
             "leaves it no room (sndcore=-2: each move logged), %d ms ahead, 48 kHz\n", LEAD * 1000 / 48000);
    else
        vlog("kh1-vita: sound: the disc's driver ticking and mixing on any cores %s the game's threads (sndprio=%d), "
             "%d ms ahead, 48 kHz\n", kh1_vita_snd_prio > 0 ? "below" : kh1_vita_snd_prio < 0 ? "above" : "level with",
             kh1_vita_snd_prio, LEAD * 1000 / 48000);
    /* #218: the mask the tick thread and the mixer got, for the console's A/B (the `threads:` line has it per window) */
    vlog("kh1-vita: sound: sndcore=%d: tick and mix threads' mask 0x%05x (%s), the output's 0x%05x\n", kh1_vita_snd_core,
         (unsigned)mix_mask,
         mix_mask == SCE_KERNEL_CPU_MASK_SYSTEM                                  ? "core 3"
         : mix_mask == SCE_KERNEL_CPU_MASK_USER_ALL                              ? "cores 0-2"
         : mix_mask == (SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2) ? "cores 1-2"
         : mix_mask == SCE_KERNEL_CPU_MASK_USER_0                                ? "core 0"
         : mix_mask == SCE_KERNEL_CPU_MASK_USER_1                                ? "core 1"
                                                                                 : "core 2",
         (unsigned)out.cfg.cpu_mask);
}

/* #218, sndcore=-2: where the tick thread and the mixer go for the next window, from the last one's run clocks (ms
 * of the thread's own CPU, so time others took from it is not counted).  w: the GS worker (core 1), g: the GPU
 * frame's thread (core 2), s: the sound's tick thread and mixer together, win: the window's wall time.  Core 1 while
 * the worker leaves the sound room there (w + s at most 85% of the window); otherwise core 2 when the GPU thread
 * is the lighter of the two by a margin.  Back to core 1 once w + s fits in 75%, or the worker is the lighter by the
 * margin, so a window near the line does not move the sound every time.  No worker (gsworker=0 / 2): core 1. */
#define FOLLOW_MARGIN_PCT 10
static int follow_pick(int cur, int have_worker, u32 w, u32 g, u32 s, u32 win) {
    u32 margin = win * FOLLOW_MARGIN_PCT / 100;
    if (!have_worker || !win) return 1;
    if (cur == 1) return w + s > win * 85 / 100 && g + margin < w ? 2 : 1;
    return w + s <= win * 75 / 100 || w + margin < g ? 1 : 2;
}

static u64 run_us(SceUID uid) {
    SceKernelThreadInfo ti;
    if (uid < 0) return 0;
    memset(&ti, 0, sizeof ti);
    ti.size = sizeof ti;
    return sceKernelGetThreadInfo(uid, &ti) < 0 ? 0 : (u64)ti.runClocks;
}

/* main.c's kh1_vita_thread_note: the GS worker's and the GPU frame's threads, for sndcore=-2 */
SceUID kh1_vita_snd_gsw_uid = -1, kh1_vita_snd_gpu_uid = -1;
u32 kh1_vita_snd_follow_moves;

/* once a watchdog window (main.c, before the sound line); nothing unless sndcore=-2 */
void kh1_vita_snd_follow(void) {
    static u64 w0, g0, s0, t0;
    u64 w, g, s, t;
    u32 wms, gms, sms, win;
    int want, have = kh1_vita_snd_gsw_uid >= 0;
    if (kh1_vita_snd_core != SND_FOLLOW || snd_tick_uid < 0 || snd_mix_uid < 0) return;
    w = run_us(kh1_vita_snd_gsw_uid);
    g = run_us(kh1_vita_snd_gpu_uid);
    s = run_us(snd_tick_uid) + run_us(snd_mix_uid);
    t = (u64)sceKernelGetProcessTimeWide();
    if (!t0) { /* the first look only sets the marks */
        w0 = w, g0 = g, s0 = s, t0 = t;
        return;
    }
    wms = (u32)((w - w0) / 1000), gms = (u32)((g - g0) / 1000), sms = (u32)((s - s0) / 1000);
    win = (u32)((t - t0) / 1000);
    w0 = w, g0 = g, s0 = s, t0 = t;
    want = follow_pick(follow_core, have, wms, gms, sms, win);
    if (want == follow_core) return;
    {
        int mask = want == 1 ? SCE_KERNEL_CPU_MASK_USER_1 : SCE_KERNEL_CPU_MASK_USER_2;
        int r1 = sceKernelChangeThreadCpuAffinityMask(snd_tick_uid, mask);
        int r2 = sceKernelChangeThreadCpuAffinityMask(snd_mix_uid, mask);
        vlog("kh1-vita: sound: sndcore=-2: core %d -> %d (GS worker %u ms, GPU thread %u ms, sound %u ms in %u ms)%s\n",
             follow_core, want, wms, gms, sms, win, r1 < 0 || r2 < 0 ? " refused" : "");
        if (r1 < 0 || r2 < 0) { /* put both back where they were */
            int back = follow_core == 1 ? SCE_KERNEL_CPU_MASK_USER_1 : SCE_KERNEL_CPU_MASK_USER_2;
            sceKernelChangeThreadCpuAffinityMask(snd_tick_uid, back);
            sceKernelChangeThreadCpuAffinityMask(snd_mix_uid, back);
            return;
        }
        follow_core = want;
        kh1_vita_snd_follow_moves++;
    }
}

/* 2026-11-11: config.txt sndrec=1, a sound recording of the run (host/port/iop.c's kh1_iop_rec: everything the driver
 * takes from the game, for tests/host/snd_test.c) into ux0:data/kh1/sndrec.bin.  Written under the sound lock by the
 * game thread and the tick thread through a buffer, flushed when it fills and every watchdog window
 * (kh1_vita_snd_rec_flush).  Off by default: it adds file writes to the sound's threads. */
int kh1_vita_snd_rec;
static SceUID rec_fd = -1;
static u8 rec_buf[256 * 1024];
static u32 rec_n, rec_total;
extern void (*kh1_iop_rec_write)(const void *p, u32 n);

static void rec_flush(void) {
    if (rec_n && rec_fd >= 0) sceIoWrite(rec_fd, rec_buf, rec_n);
    rec_n = 0;
}
static void rec_write(const void *p, u32 n) {
    const u8 *b = (const u8 *)p;
    rec_total += n;
    while (n) {
        u32 k = sizeof rec_buf - rec_n;
        if (k > n) k = n;
        memcpy(rec_buf + rec_n, b, k);
        rec_n += k;
        b += k;
        n -= k;
        if (rec_n == sizeof rec_buf) rec_flush();
    }
}
/* the watchdog (main.c), under the sound lock: what the window recorded, onto the card; the bytes so far */
u32 kh1_vita_snd_rec_flush(void) {
    rec_flush();
    return rec_total;
}

/* from main(), before the game runs: the lock, and the output started when snd.c starts the driver */
void kh1_vita_audio_init(void) {
    if (!kh1_vita_snd) {
        vlog("kh1-vita: sound: off (config.txt snd=0)\n");
        return;
    }
    if (kh1_vita_snd_rec) {
        rec_fd = sceIoOpen("ux0:data/kh1/sndrec.bin", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
        if (rec_fd >= 0) kh1_iop_rec_write = rec_write;
        vlog("kh1-vita: sound: recording the driver's input to ux0:data/kh1/sndrec.bin (sndrec=1)%s\n",
             rec_fd >= 0 ? "" : ": cannot open it");
    }
    sceKernelCreateLwMutex(&snd_mutex, "kh1_snd", 0, 0, 0);
    kh1_snd_set_lock(snd_lock, snd_unlock);
    kh1_snd_clock_us = snd_clock;
    if (kh1_spu2_prof) kh1_spu2_clock_ns = snd_clock_ns;
    kh1_snd_started = start_output;
    kh1_snd_wanted = 1;
}

/* 2026-11-19 (#216): config.txt sndprof=1, the mix by pass (spu2.c), a line each watchdog window after the sound line.
 * Off by default: it reads the process clock twice a pass a voice and twice an ADPCM block (the line counts the reads;
 * each costs the mixer about a syscall's time, so take them out before comparing with a sndprof=0 run). */
void kh1_vita_snd_prof_report(void) {
    static u64 ns0[KH1_SP_T];
    static u32 n0[KH1_SP_N];
    u64 ns[KH1_SP_T];
    u32 n[KH1_SP_N];
    int i;
    for (i = 0; i < KH1_SP_T; i++) ns[i] = kh1_spu2_prof_ns[i] - ns0[i], ns0[i] += ns[i];
    for (i = 0; i < KH1_SP_N; i++) n[i] = kh1_spu2_prof_n[i] - n0[i], n0[i] += n[i];
    vlog("kh1-vita: sound by pass: %u ms clears+noise, %u envelope, %u interpolation, %u ADPCM decode, %u volumes+sums, "
         "%u reverb, %u master; %u stretches, %u voice-stretches (%u silent by envelope, %u by volume, %u ended), "
         "%u blocks, %u clock reads, sndneon=%d\n",
         (u32)(ns[KH1_SP_NOISE] / 1000000), (u32)(ns[KH1_SP_ENV] / 1000000),
         (u32)((ns[KH1_SP_WAVE] - ns[KH1_SP_DECODE]) / 1000000), (u32)(ns[KH1_SP_DECODE] / 1000000),
         (u32)(ns[KH1_SP_SUMS] / 1000000), (u32)(ns[KH1_SP_REVERB] / 1000000), (u32)(ns[KH1_SP_MASTER] / 1000000),
         n[KH1_SP_STRETCHES], n[KH1_SP_VOICES], n[KH1_SP_ENV0], n[KH1_SP_VOL0], n[KH1_SP_ENDED], n[KH1_SP_BLOCKS],
         n[KH1_SP_CLOCKS], kh1_spu2_neon);
}
