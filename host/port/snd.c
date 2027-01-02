/* The game's sound server (RPC 17) on the port (docs/sound-spec.md "The IOP on the port"): the
 * user's own IOP sound driver, LIBSSL.IRX from the disc image's root, run by host/port/iop.c over
 * host/port/spu2.c.  src/sound/snd_rpc.c stays as it is: platform/iop.h's PlatSifCallRpc hands its
 * calls here (host/null/plat_null.c) when the driver is loaded, and the null server
 * (host/null/sound.c) answers them otherwise (no disc image, or the sound off).
 *
 * Two ways to run it:
 *   - with threads (the Vita, host/vita/audio.c): a tick thread runs the driver's 240 Hz ticks
 *     (kh1_snd_tick_step) a few ticks ahead of a mixer thread (kh1_snd_mix_step), which applies
 *     each tick's SPU2 writes and mixes its 200 samples (spu2.c's deferred mode); the game thread's
 *     queue sends (RPC 30, every frame) are copied into a FIFO and run by the tick thread before its
 *     next tick, so the game does not wait for the driver; the other calls (the game reads their
 *     answer) drain the FIFO and run at once.  One lock (kh1_snd_set_lock) keeps the game thread
 *     and the tick thread out of each other.
 *   - without one (the host runner): every call runs at once and kh1_snd_frame (kh1_host_vblank)
 *     runs four ticks a frame, mixing into an optional WAV file (KH1_HOST_SND=wav:FILE).
 *
 * Not part of the PS2 build. */
#include "common.h"
#include "iop.h"

int printf(const char *, ...);
void *memcpy(void *, const void *, unsigned int);
char *getenv(const char *);
int strncmp(const char *, const char *, unsigned int);
int kh1_cd_image_is_open(void);
int kh1_cd_image_search(const char *name, u32 *lsn, u32 *size);
int kh1_cd_image_read(u32 lsn, u32 n, void *buf);
void kh1_spu2_reset(void);
void kh1_spu2_mix(s16 *out, int frames);
int kh1_spu2_find_presets(const u8 *irx, u32 size);

#define SND_SID 17
#define SND_TICK_SAMPLES 200 /* 48000 / 240 */
#define SND_FIFO 16 /* about five frames of sends queue while the Vita's mixer is ahead */
#define SND_MSG 0x2000

static int snd_on;
static int snd_threaded;
static void (*snd_lock_fn)(void);
static void (*snd_unlock_fn)(void);

/* the queued RPC 30 sends (threaded mode) */
static u8 fifo_buf[SND_FIFO][SND_MSG];
static int fifo_size[SND_FIFO];
static u32 fifo_num[SND_FIFO];
static volatile int fifo_head, fifo_tail;

u32 kh1_snd_ticks, kh1_snd_rpcs, kh1_snd_fifo_full;

static void lock(void) { if (snd_lock_fn) snd_lock_fn(); }
static void unlock(void) { if (snd_unlock_fn) snd_unlock_fn(); }

void kh1_snd_set_lock(void (*l)(void), void (*u)(void)) {
    snd_lock_fn = l;
    snd_unlock_fn = u;
}

int kh1_snd_active(void) { return snd_on; }

/* #514 (docs/sound-boot-hang.md): the status block's transfer count (+0x1F00, D_0063F540) with the driver on a thread
 * of its own.  The boot (src/sound/sndctl.c func_0011cd20) queues the sound bank's two transfers, adding one each to the
 * count, sends the queue and then loops while the count is ZERO, a vblank a turn: the PS2's transfers take their
 * time, so its count is seen up.  Here they are done in the tick that takes them: when the tick thread ran the queue before the
 * game thread's first look, the driver's 0 was already there and nothing would ever raise it again (a black screen,
 * 1 of 134 console runs).  So a sent transfer stays in the count until the game has been through a vblank after the
 * send: its first look comes before that vblank.  kh1_snd_count_hold=0: the driver's writes as they come */
#define SND_COUNT 0x1F00
int kh1_snd_count_hold = 1;
u32 kh1_snd_count_held; /* the driver's zeros held back so far */
unsigned long kh1_host_frame(void);
extern void (*kh1_iop_sif_put)(u8 *dst, const u8 *from, u32 size); /* iop.c: the driver's writes to the EE */
static volatile s32 *count_ee;   /* the EE's word */
static int count_unseen;         /* a queue with transfers was sent and no vblank has passed on the game thread */
static unsigned long count_frame; /* the frame of that send */
static s32 count_owed;           /* what the held-back zero still has to take off the word */

/* the driver's write to the EE (iop.c sceSifSetDma), under the lock */
static void sif_put(u8 *dst, const u8 *from, u32 size) {
    u8 *w = (u8 *)count_ee;
    if (w && dst <= w && w + 4 <= dst + size) {
        u32 at = (u32)(w - dst);
        s32 v;
        memcpy(&v, from + at, 4);
        if (count_unseen && v <= 0) {
            memcpy(dst, from, at);
            memcpy(w + 4, from + at + 4, size - at - 4);
            count_owed = *count_ee;
            kh1_snd_count_held++;
            return;
        }
        count_owed = 0;
    }
    memcpy(dst, from, size);
}

/* a queue the game thread sends, under the lock: its transfers (commands 3, 4, 0xB and 0x28) */
static void count_sent(const s32 *q, int ssize) {
    int i, n = 0;
    for (i = 0; i < ssize / 32 && q[i * 8] != -1; i++) {
        s32 c = q[i * 8];
        if (c == 3 || c == 4 || c == 0xB || c == 0x28) n++;
    }
    if (!n || !count_ee || !kh1_snd_count_hold) return;
    count_unseen = 1;
    count_frame = kh1_host_frame();
    if (*count_ee <= 0) *count_ee = n; /* the driver wrote its own count over the EE's additions before the send */
}

/* the tick thread, under the lock, the queue drained: the held-back zero once the game has been through a vblank.
 * Taken off rather than written: the game may have added its next transfers since */
static void count_release(void) {
    if (!count_unseen || kh1_host_frame() == count_frame) return;
    count_unseen = 0;
    if (count_owed) __sync_fetch_and_sub(count_ee, count_owed);
    count_owed = 0;
}

/* Issue 562 (docs/skip-run-stalls.md "The music of a skipped scene"): the music sections a script chains.  Script library
 * 504 asks for the section loaded on a track with "next" (RPC 0x2F): at the end of a bar the driver stops the other
 * track's and starts this one at the volume that one had.  505 waits until it plays (RPC 0x30); then the script loads the
 * section after it on the track that is free now.  Kept here, in the order the driver gets the calls (under the lock):
 *   - next_want: asked for, and the game has not seen it play; a load, a start or a stop of the track's own ends that;
 *   - next_heard: it has played since;
 *   - track_vol: the volume each track was last given.  A stop, and a fade to 0 (the driver stops the track there), leave
 *     the driver's own 0x3FFF.
 * sceneskip.c's skipmusic= asks kh1_snd_next_owed.
 *
 * config.txt sndnext= (KH1_HOST_SNDNEXT; 1 the default): the port's own menu (menu.c) holds the game and not the sound.
 * With it open for some seconds early in the first Darkside's scene (world 0 room 4) a section that plays once (137 and
 * 138: 6 and 12 s) starts and ends behind it, the wait then asks for a track that never plays again, and the fight's
 * loop, the section after it, is never loaded.  On the PS2 a pause in an event freezes the driver's tracks too (RPC 0xF
 * with 2).  So the track asked for is looked at 15 times a second until it has played, and a section that has played and
 * ended since is answered "plays", once.  sndnext=0: the driver's own answer, and no look */
int kh1_snd_next_seen = 1;
u32 kh1_snd_next_n; /* the answers given for a section that had ended */
#define VOL_IDLE 0x3FFF
static s32 track_vol[2] = { VOL_IDLE, VOL_IDLE };
static u8 next_want[2], next_heard[2];

static void drain(void);
/* the volume the driver will start music track t at, when it was asked for with "next" and has yet to start; else -1.
 * The queues sent before the call run first: a fade among them counts */
s32 kh1_snd_next_owed(s32 t) {
    s32 v;
    lock();
    drain();
    v = next_want[t] && !next_heard[t] ? track_vol[!t] : -1;
    unlock();
    return v;
}

static void next_plays(int t) {
    next_heard[t] = 1;
    track_vol[t] = track_vol[!t];
    track_vol[!t] = VOL_IDLE;
}

/* after a tick, under the lock: every 16th (the shortest section lasts seconds), so that a section asked for and never
 * started, which can stay so until the next music change, costs next to nothing */
static void next_look(void) {
    s32 b[4] = { 0, 0, 0, 0 };
    int t;
    if (!kh1_snd_next_seen || (kh1_snd_ticks & 15)) return;
    for (t = 0; t < 2; t++) {
        if (!next_want[t] || next_heard[t]) continue;
        b[0] = t; /* (still there when the driver could not take the call) */
        if (kh1_iop_rpc(SND_SID, 0x30, b, sizeof b, b, sizeof b) == 0 && b[0]) next_plays(t);
    }
}

/* the queue's music commands: 0x26 1 a sequence freed, 0xB loaded, 0xC started (from, to), 0xD stopped, 0xE faded (to) */
static void next_queue(const s32 *q, int ssize) {
    int i;
    for (i = 0; i < ssize / 32 && q[i * 8] != -1; i++) {
        const s32 *c = q + i * 8;
        s32 t = c[0] == 0x26 ? c[2] : c[1];
        if (t != 0 && t != 1) continue;
        if (c[0] == 0xB || c[0] == 0xC || c[0] == 0xD || (c[0] == 0x26 && c[1] == 1)) next_want[t] = 0;
        if (c[0] == 0xC) track_vol[t] = c[3];
        else if (c[0] == 0xD) track_vol[t] = VOL_IDLE;
        else if (c[0] == 0xE) track_vol[t] = c[2] ? c[2] : VOL_IDLE;
    }
}

/* the driver from the disc: 0 when it is running */
int kh1_snd_start(void) {
    static u8 irx[0x20000];
    u32 lsn, size;
    if (snd_on) return 0;
    if (!kh1_cd_image_is_open() || !kh1_cd_image_search("\\LIBSSL.IRX;1", &lsn, &size)) {
        printf("kh1-snd: no LIBSSL.IRX on the disc image: no sound\n");
        return -1;
    }
    if (size > sizeof irx || !kh1_cd_image_read(lsn, (size + 2047) / 2048, irx)) {
        printf("kh1-snd: LIBSSL.IRX (%u bytes) could not be read\n", size);
        return -1;
    }
    kh1_spu2_reset();
    {
        /* libsd's reverb presets, from the disc's own LIBSD.IRX (spu2.c) */
        static u8 sd[0x10000];
        u32 sl, ss;
        if (kh1_cd_image_search("\\LIBSD.IRX;1", &sl, &ss) && ss <= sizeof sd &&
            kh1_cd_image_read(sl, (ss + 2047) / 2048, sd) && kh1_spu2_find_presets(sd, ss) == 0)
            printf("kh1-snd: reverb presets from LIBSD.IRX\n");
        else
            printf("kh1-snd: no reverb presets (LIBSD.IRX): reverb off\n");
    }
    if (kh1_iop_load(irx, size) != 0) {
        printf("kh1-snd: the sound driver did not start: no sound\n");
        return -1;
    }
    printf("kh1-snd: sound driver LIBSSL.IRX (%u bytes) running, tick %u Hz\n", size, kh1_iop_timer_hz());
    snd_on = 1;
    return 0;
}

static void run_rpc(u32 num, const void *send, int ssize, void *recv, int rsize) {
    s32 t = send && ssize >= 4 ? *(const s32 *)send : -1; /* (read first: the answer can come back in the same buffer) */
    s32 *a = recv && rsize >= 4 ? recv : 0;
    kh1_snd_rpcs++;
    if (num == 30 && send) next_queue(send, ssize);
    if (num == 0x2F && (t == 0 || t == 1)) {
        next_want[t] = 1;
        next_heard[t] = 0;
    }
    if (kh1_iop_rpc(SND_SID, num, send, ssize, recv, rsize) != 0) return;
    if (num != 0x30 || (t != 0 && t != 1) || !a || !next_want[t]) return;
    if (*a && !next_heard[t]) next_plays(t);
    if (!*a && next_heard[t]) { /* (only a look sets that and leaves the question open: never with sndnext=0) */
        *a = 1;
        kh1_snd_next_n++;
    }
    if (*a) next_want[t] = 0;
}

static void drain(void) {
    while (fifo_tail != fifo_head) {
        int t = fifo_tail;
        run_rpc(fifo_num[t], fifo_buf[t], fifo_size[t], 0, 0);
        fifo_tail = (t + 1) % SND_FIFO;
    }
}

/* PlatSifCallRpc for server 17 (from the game thread) */
void kh1_snd_rpc(unsigned num, void *send, int ssize, void *recv, int rsize) {
    u32 n;
    if (ssize > SND_MSG) ssize = SND_MSG;
    if (num == 0 && send && ssize >= 4) { /* the bind: the status block's address */
        lock();
        count_ee = (volatile s32 *)(unsigned long)(((const u32 *)send)[0] + SND_COUNT);
        count_unseen = 0;
        count_owed = 0;
        unlock();
    }
    if (snd_threaded && num == 30 && send && ssize > 0) {
        /* the queue: the answer is never read (sound-spec 1), the audio thread runs it */
        int h;
        lock();
        h = fifo_head;
        if ((h + 1) % SND_FIFO == fifo_tail) {
            kh1_snd_fifo_full++;
            drain();
        }
        memcpy(fifo_buf[h], send, (unsigned)ssize);
        fifo_size[h] = ssize;
        fifo_num[h] = num;
        fifo_head = (h + 1) % SND_FIFO;
        count_sent(send, ssize);
        unlock();
        return;
    }
    lock();
    drain();
    n = kh1_snd_next_n;
    run_rpc(num, send, ssize, recv, rsize);
    unlock();
    if (n != kh1_snd_next_n)
        printf("kh1-snd: frame %lu: sndnext: a music section had played and ended before the game looked: answered "
               "\"plays\" (%u so far)\n", kh1_host_frame(), (unsigned)kh1_snd_next_n);
}

/* ---- the Vita's two threads (host/vita/audio.c) ----
 * The tick thread runs the driver's ticks (and the queued sends before each) up to SND_AHEAD ticks
 * ahead of the mixer; spu2.c's deferred mode logs each tick's writes to the SPU2, and the mixer
 * applies one tick's writes and mixes its 200 samples. */
#define SND_AHEAD 8 /* ticks: 33 ms */
static volatile u32 ticks_run, ticks_mixed;
void kh1_spu2_set_deferred(int on);
u32 kh1_spu2_log_room(void);
void kh1_spu2_tick_mark(void);
int kh1_spu2_apply_tick(void);

void kh1_snd_threads_begin(void) {
    lock();
    snd_threaded = 1;
    kh1_iop_sif_put = sif_put;
    kh1_spu2_set_deferred(1);
    unlock();
}

/* the tick thread: 1 when it ran a tick, 0 when it is far enough ahead (or the log is full) */
/* 2026-11-09: where the tick thread's time goes (the Vita's sound line): waiting for the lock (the game thread holds
 * it while it runs an RPC whose answer it reads), running the queued sends, and the ticks; the clock is audio.c's */
u32 (*kh1_snd_clock_us)(void);
u32 kh1_snd_lock_us, kh1_snd_drain_us, kh1_snd_drain_insns;

/* the Vita's watchdog: hold the driver still (iopcbab=1 switches its callbacks between two calls) */
void kh1_snd_lock_driver(int on) {
    if (on) lock();
    else unlock();
}

int kh1_snd_tick_step(void) {
    u32 t0 = 0, t1, t2, i0;
    if (ticks_run - ticks_mixed >= SND_AHEAD || kh1_spu2_log_room() < 4096) return 0;
    if (kh1_snd_clock_us) t0 = kh1_snd_clock_us();
    lock();
    i0 = kh1_iop_insns;
    if (kh1_snd_clock_us) {
        t1 = kh1_snd_clock_us();
        drain();
        t2 = kh1_snd_clock_us();
        kh1_snd_lock_us += t1 - t0;
        kh1_snd_drain_us += t2 - t1;
    } else
        drain();
    kh1_snd_drain_insns += kh1_iop_insns - i0;
    count_release();
    kh1_iop_tick();
    kh1_snd_ticks++;
    next_look();
    kh1_spu2_tick_mark();
    unlock();
    ticks_run++;
    return 1;
}

/* the mixer: the next tick's SND_TICK_SAMPLES 48 kHz stereo samples; 0 when no tick is ready */
int kh1_snd_mix_step(s16 *out) {
    if (!kh1_spu2_apply_tick()) return 0;
    kh1_spu2_mix(out, SND_TICK_SAMPLES);
    __sync_synchronize();
    ticks_mixed++;
    return SND_TICK_SAMPLES;
}

/* ---- the host runner: four ticks a frame, an optional WAV file ---- */

typedef struct _FILE FILE;
FILE *fopen(const char *, const char *);
unsigned int fwrite(const void *, unsigned int, unsigned int, FILE *);
int fseek(FILE *, long, int);
int fflush(FILE *);
static FILE *wav;
static u32 wav_bytes;

static void wav_header(void) {
    u8 h[44];
    static const u8 fmt[16] = { 16, 0, 0, 0, 1, 0, 2, 0, 0x80, 0xBB, 0, 0, 0, 0xEE, 2, 0 };
    u32 riff = 36 + wav_bytes;
    memcpy(h, "RIFF", 4);
    h[4] = (u8)riff; h[5] = (u8)(riff >> 8); h[6] = (u8)(riff >> 16); h[7] = (u8)(riff >> 24);
    memcpy(h + 8, "WAVEfmt ", 8);
    memcpy(h + 16, fmt, 16);
    h[32] = 4; h[33] = 0; h[34] = 16; h[35] = 0;
    memcpy(h + 36, "data", 4);
    h[40] = (u8)wav_bytes; h[41] = (u8)(wav_bytes >> 8); h[42] = (u8)(wav_bytes >> 16); h[43] = (u8)(wav_bytes >> 24);
    fseek(wav, 0, 0);
    fwrite(h, 1, 44, wav);
    fseek(wav, 0, 2);
}

/* KH1_HOST_SND=iop runs the driver; =wav:FILE also writes what it plays (from host/null/main.c) */
int kh1_snd_host_init(void) {
    const char *s = getenv("KH1_HOST_SND");
    if (!s || (strncmp(s, "iop", 3) != 0 && strncmp(s, "wav:", 4) != 0)) return 0;
    if (!strncmp(s, "wav:", 4)) {
        wav = fopen(s + 4, "wb");
        if (wav) wav_header();
        else printf("kh1-snd: %s: cannot write\n", s + 4);
    }
    return 1;
}

void kh1_snd_frame(void) {
    static s16 buf[SND_TICK_SAMPLES * 2];
    int i;
    if (!snd_on || snd_threaded) return;
    for (i = 0; i < 4; i++) {
        kh1_iop_tick();
        kh1_snd_ticks++;
        next_look();
        kh1_spu2_mix(buf, SND_TICK_SAMPLES);
        if (wav) {
            fwrite(buf, 4, SND_TICK_SAMPLES, wav);
            wav_bytes += SND_TICK_SAMPLES * 4;
        }
    }
    if (wav && (kh1_snd_ticks & 255) == 0) {
        wav_header();
        fflush(wav);
    }
}

void kh1_snd_host_end(void) {
    if (wav) {
        wav_header();
        fflush(wav);
    }
}
