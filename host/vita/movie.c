/* The Vita's movie player (track B, docs/native-plan.md): host/port/movie.c's back end
 * (platform/movieplay.h), playing the PS2's own movie files straight from the user's disc image:
 * nothing to convert or copy, the ISO is all the player needs.
 *
 * The six movies (movies.c's func_0024b9a8: opn.dat ... ffx2.dat) are files in KINGDOM.IMG, found
 * through the game's own KINGDOM.IDX (func_00120190), read through a second reader of the image
 * (host/port/cd_image.c: its own file handle) and decoded by host/port/moviedec.c as the PS2 player
 * decoded them (the IPU's MPEG-2 intra pictures, the packed PCM):
 *   - a reader thread takes the chunks in order: their sound into a ring of samples, their picture
 *     into a queue;
 *   - two decoder threads take the pictures (each picture is whole in itself: the two work on
 *     alternate ones) into GPU-mapped frames, planar YCbCr 4:2:0 that the GPU turns into colour
 *     (GXM's YUV420P3, BT.601: the PS2's pictures are SD);
 *   - the sound thread plays the ring on the BGM audio port at 48 kHz (the hardware mixes it with
 *     the game's, audio.c's main port; the game pauses its own sound while a movie plays), at the mod
 *     menu's volume, faded out over a skip's frames.  It is the clock: the picture on screen is the
 *     one its samples have reached (1,600 a picture, 30 a second), so a decoder that falls behind
 *     drops pictures, never the sound or the sync;
 *   - display.c's draw shows the newest due picture over the whole screen, letterboxed: the PS2
 *     display's pixels are 448 / 480 as wide as tall (640 x 448 for 4:3).
 * The status flow, the frame count and the skip are movie.c's (the PS2 player's).  config.txt's
 * movies=0 turns the player off (each movie ends at once, the old behaviour); so does a pad script
 * (pad=, whose frame numbers assume that) unless movies=1 is given.  Not part of the PS2 build. */
#include <psp2/audioout.h>
#include <psp2/gxm.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include "vgl_ui.h"
#include "common.h"
#include "platform/movieplay.h"
#include "platform/moviedec.h"
#include "vita.h"

#define vlog kh1_vita_log

int kh1_vita_movies = -1; /* config.txt's movies=: 1 on, 0 off; unset, on unless a pad script drives the run */
extern const char *kh1_vita_pad_script; /* host/null/pad.c: config.txt's pad= */

void *func_00120190(s32 name); /* src/io/discfile.c: KINGDOM.IDX's entry for a name */
int kh1_cd_image_search(const char *name, u32 *lsn, u32 *size);
void *kh1_cd_image_reader_open(void);
int kh1_cd_image_reader_read(void *r, u32 lsn, u32 n, void *buf);
void kh1_cd_image_reader_close(void *r);

#define SLOTS 6    /* decoded pictures */
#define CHUNKS 6   /* read chunks waiting for a decoder */
#define WORKERS 2
#define GRAIN 1024 /* stereo samples a sound output */
#define RING 65536 /* stereo samples of sound read ahead (1.4 s) */
#define PER_PIC (KH1_MVD_RATE / KH1_MVD_FPS)
#define PAR (448.0f / 480.0f) /* the PS2 display's pixel: 640 x 448 is 4:3 */

enum { S_FREE, S_DECODING, S_READY, S_SHOWN, S_RETIRED };
enum { C_FREE, C_PENDING, C_TAKEN };

typedef struct {
    u8 *mem; /* Y, then Cb, then Cr */
    SceUID block;
    int state, index, tex_ready;
    u32 retired_at; /* n_draws when it left the screen: free 2 draws later (the GPU done with it) */
} Slot;

typedef struct {
    u8 *buf;
    int state, index, off, len; /* the picture packet at buf + off */
} Chunk;

static SceKernelLwMutexWork lock;
static volatile int open_now, playing, paused, quit, failed, reader_done, workers_live;
static void *reader;
static KH1MvdHeader head;
static u32 file_lsn, file_size, *offs, chunk_max;
static Slot slot[SLOTS];
static int nslots, current = -1;
static Chunk chunk[CHUNKS];
static s16 *ring;
static volatile u32 ring_w, ring_r, clock_samples; /* stereo samples: written, played; the clock */
static volatile u32 fade_frames, fade_start;
static volatile u32 n_decoded, n_dropped, n_late, n_draws, n_shown, n_sound, decode_us, decode_max_us, last_clock_us;
static u32 started_us;
static SceUID th_reader = -1, th_audio = -1, th_worker[WORKERS] = { -1, -1 };
static int audio_port = -1;
static GLuint tex[SLOTS];
static int tex_made;

static u32 now_us(void) { return (u32)sceKernelGetProcessTimeWide(); }
static void lk(void) { sceKernelLockLwMutex(&lock, 1, 0); }
static void ulk(void) { sceKernelUnlockLwMutex(&lock, 1); }

/* the picture due now: the clock, moved on by the time since its last grain (at most a grain: the port
 * takes its grains in bursts on some systems), less the audio port's two grains in flight */
static int due_picture(void) {
    u32 c = clock_samples, t;
    if (!paused && c) {
        t = (u32)((unsigned long long)(now_us() - last_clock_us) * KH1_MVD_RATE / 1000000u);
        c += t < GRAIN ? t : GRAIN;
    }
    return c > 2 * GRAIN ? (int)((c - 2 * GRAIN) / PER_PIC) : 0;
}

/* ---- the frames: GPU-mapped blocks (CDRAM, else physically contiguous RAM) ---- */

static u8 *frame_alloc(u32 size, SceUID *out) {
    void *base = 0;
    SceUID b;
    size = (size + 0x3FFFF) & ~0x3FFFFu;
    b = sceKernelAllocMemBlock("kh1_movie_frame", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, size, 0);
    if (b < 0) {
        size = (size + 0xFFFFF) & ~0xFFFFFu;
        b = sceKernelAllocMemBlock("kh1_movie_frame", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, size, 0);
    }
    if (b < 0 || sceKernelGetMemBlockBase(b, &base) < 0) return 0;
    if (sceGxmMapMemory(base, size, SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE) < 0) {
        sceKernelFreeMemBlock(b);
        return 0;
    }
    *out = b;
    return (u8 *)base;
}

static void frame_free(Slot *s) {
    if (!s->mem) return;
    sceGxmUnmapMemory(s->mem);
    sceKernelFreeMemBlock(s->block);
    s->mem = 0;
}

/* ---- the reader: the chunks in order, the sound to the ring, the pictures to the decoders ---- */

static int reader_main(SceSize args, void *argp) {
    static s16 pcm[KH1_MVD_SOUND_FRAMES * 2];
    u8 *tmp = 0;
    int k;
    (void)args;
    (void)argp;
    for (k = 0; k < head.pictures && !quit; k++) {
        u32 a = head.data + offs[k], b = head.data + offs[k + 1], first = a >> 11, n;
        KH1MvdChunk c;
        int i, ci = -1, s;
        if (b <= a || b > file_size) break;
        n = ((b + 2047) >> 11) - first;
        for (;;) { /* a free chunk buffer, and room for a chunk's sound */
            lk();
            for (i = 0; i < CHUNKS && ci < 0; i++)
                if (chunk[i].state == C_FREE) ci = i;
            s = RING - (int)(ring_w - ring_r) >= KH1_MVD_MAX_SOUND * KH1_MVD_SOUND_FRAMES;
            ulk();
            if ((ci >= 0 && s) || quit) break;
            ci = -1;
            sceKernelDelayThread(2000);
        }
        if (quit) break;
        tmp = chunk[ci].buf;
        if (!kh1_cd_image_reader_read(reader, file_lsn + first, n, tmp)) {
            vlog("kh1-movie: read failed at picture %d (sector %u)\n", k, (unsigned)(file_lsn + first));
            failed = k == 0;
            break;
        }
        if (kh1_mvd_chunk(tmp + (a - (first << 11)), (int)(b - a), &c)) {
            vlog("kh1-movie: picture %d: a packet of an unknown type, the movie ends there\n", k);
            failed = k == 0;
            break;
        }
        for (s = 0; s < c.nsound; s++) {
            u32 w;
            int j;
            if (c.sound_mode[s] == 1 || kh1_mvd_sound(c.sound[s], c.sound_len[s], c.sound_mode[s], pcm)) continue;
            w = ring_w;
            for (j = 0; j < KH1_MVD_SOUND_FRAMES; j++) {
                u32 at = ((w + (u32)j) & (RING - 1)) * 2;
                ring[at] = pcm[2 * j];
                ring[at + 1] = pcm[2 * j + 1];
            }
            lk();
            ring_w = w + KH1_MVD_SOUND_FRAMES;
            ulk();
        }
        if (c.picture) {
            lk();
            chunk[ci].index = k;
            chunk[ci].off = (int)(c.picture - tmp);
            chunk[ci].len = c.picture_len;
            chunk[ci].state = C_PENDING;
            ulk();
        }
    }
    reader_done = 1;
    return 0;
}

/* ---- the decoders: the oldest waiting picture each, into a free frame ---- */

static int worker_main(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    while (!quit) {
        int i, ci = -1, si = -1, late, r;
        u32 t0, dt;
        Slot *sl;
        lk();
        for (i = 0; i < CHUNKS; i++)
            if (chunk[i].state == C_PENDING && (ci < 0 || chunk[i].index < chunk[ci].index)) ci = i;
        if (ci >= 0) chunk[ci].state = C_TAKEN;
        ulk();
        if (ci < 0) {
            if (reader_done) break;
            sceKernelDelayThread(1000);
            continue;
        }
        /* late: a newer picture is already due (the last one is always shown) */
        late = chunk[ci].index < due_picture() && chunk[ci].index != head.pictures - 1;
        while (!late && !quit) {
            lk();
            for (i = 0; i < nslots && si < 0; i++)
                if (slot[i].state == S_FREE) si = i;
            if (si >= 0) slot[si].state = S_DECODING;
            ulk();
            if (si >= 0) break;
            sceKernelDelayThread(1000);
            late = chunk[ci].index < due_picture() && chunk[ci].index != head.pictures - 1;
        }
        if (late || quit) {
            lk();
            chunk[ci].state = C_FREE;
            if (si >= 0) slot[si].state = S_FREE;
            if (late) n_late++;
            ulk();
            continue;
        }
        sl = &slot[si];
        t0 = now_us();
        r = kh1_mvd_picture(chunk[ci].buf + chunk[ci].off, chunk[ci].len, head.width, head.height, sl->mem, head.width,
                            sl->mem + head.width * head.height, sl->mem + head.width * head.height * 5 / 4,
                            head.width / 2);
        dt = now_us() - t0;
        lk();
        if (r) {
            if (n_dropped < 5) vlog("kh1-movie: picture %d: decode error %d\n", chunk[ci].index, r);
            sl->state = S_FREE;
            n_dropped++;
        } else {
            sl->index = chunk[ci].index;
            sl->state = S_READY;
            n_decoded++;
            decode_us += dt;
            if (dt > decode_max_us) decode_max_us = dt;
        }
        chunk[ci].state = C_FREE;
        ulk();
    }
    lk();
    workers_live--;
    ulk();
    return 0;
}

/* ---- the sound, and the clock ---- */

static int audio_main(SceSize args, void *argp) {
    static s16 buf[GRAIN * 2] __attribute__((aligned(64)));
    (void)args;
    (void)argp;
    while (!quit) {
        u32 i, gain, avail, take = 0;
        lk();
        avail = ring_w - ring_r;
        if (!paused) {
            if (avail >= GRAIN)
                take = GRAIN;
            else if (reader_done) /* the end: what is left, then silence, the clock running on */
                take = avail;
        }
        for (i = 0; i < take; i++) {
            u32 at = ((ring_r + i) & (RING - 1)) * 2;
            buf[2 * i] = ring[at];
            buf[2 * i + 1] = ring[at + 1];
        }
        ring_r += take;
        if (!paused && (take == GRAIN || reader_done)) {
            clock_samples += GRAIN;
            last_clock_us = now_us();
        }
        ulk();
        memset(buf + 2 * take, 0, (GRAIN - take) * 4);
        /* the volume: the menu's, faded out over a skip's frames (33 ms each) */
        gain = 32768u * (u32)kh1_vita_volume / 100u;
        if (fade_frames) {
            u32 t = now_us() - fade_start, len = fade_frames * 33333u;
            gain = t >= len ? 0 : (u32)((unsigned long long)gain * (len - t) / len);
        }
        if (gain < 32768u)
            for (i = 0; i < take * 2; i++) buf[i] = (s16)((s32)buf[i] * (s32)gain >> 15);
        n_sound += take;
        if (audio_port >= 0)
            sceAudioOutOutput(audio_port, buf);
        else
            sceKernelDelayThread(GRAIN * 1000000u / KH1_MVD_RATE);
    }
    return 0;
}

static SceUID start_thread(const char *name, SceKernelThreadEntry fn, int prio, int stack, const char *note) {
    SceUID t = sceKernelCreateThread(name, fn, prio, stack, 0, SCE_KERNEL_CPU_MASK_USER_ALL, 0);
    if (t < 0) return -1;
    if (sceKernelStartThread(t, 0, 0) < 0) {
        sceKernelDeleteThread(t);
        return -1;
    }
    kh1_vita_thread_note(t, note);
    return t;
}

static void join(SceUID *t) {
    SceUInt timeout = 2000000;
    if (*t < 0) return;
    sceKernelWaitThreadEnd(*t, 0, &timeout);
    sceKernelDeleteThread(*t);
    *t = -1;
}

static void release(void) {
    int i;
    for (i = 0; i < SLOTS; i++) frame_free(&slot[i]);
    for (i = 0; i < CHUNKS; i++) {
        free(chunk[i].buf);
        chunk[i].buf = 0;
    }
    free(offs);
    offs = 0;
    free(ring);
    ring = 0;
    if (reader) kh1_cd_image_reader_close(reader);
    reader = 0;
    nslots = 0;
}

static void mv_close(void) {
    int i;
    if (!open_now) return;
    lk();
    playing = 0; /* display.c draws the game's picture again */
    ulk();
    quit = 1;
    join(&th_reader);
    for (i = 0; i < WORKERS; i++) join(&th_worker[i]);
    join(&th_audio);
    if (audio_port >= 0) {
        sceAudioOutReleasePort(audio_port);
        audio_port = -1;
    }
    vita2d_wait_rendering_done(); /* no scene samples the frames once they are freed */
    release();
    current = -1;
    open_now = 0;
    vlog("kh1-movie: closed after %u ms: %u pictures decoded (%u us each, %u at most), %u skipped late, %u decoded "
         "but passed over, %u shown, %u screens drawn, %u sound samples (%u ms) played\n",
         (unsigned)((now_us() - started_us) / 1000), (unsigned)n_decoded,
         (unsigned)(n_decoded ? decode_us / n_decoded : 0), (unsigned)decode_max_us, (unsigned)n_late, (unsigned)n_dropped,
         (unsigned)n_shown, (unsigned)n_draws, (unsigned)n_sound, (unsigned)((unsigned long long)n_sound * 1000 / 48000));
}

static int mv_open(const char *name) {
    const u32 *e;
    u8 sec[2048];
    u32 tab, i, fsize;
    if (open_now) mv_close();
    e = (const u32 *)func_00120190((s32)(unsigned long)name);
    if (!e) {
        vlog("kh1-movie: %s is not in KINGDOM.IDX\n", name);
        return -1;
    }
    if (e[1] & 1) {
        vlog("kh1-movie: %s is stored compressed (not expected)\n", name);
        return -1;
    }
    file_lsn = e[2];
    file_size = e[3];
    reader = kh1_cd_image_reader_open();
    if (!reader) {
        vlog("kh1-movie: the disc image cannot be opened a second time\n");
        return -1;
    }
    if (!kh1_cd_image_reader_read(reader, file_lsn, 1, sec) || kh1_mvd_header(sec, &head)) {
        vlog("kh1-movie: %s (sector %u): not a movie header\n", name, (unsigned)file_lsn);
        release();
        return -1;
    }
    /* the chunk offsets (and one past the end) */
    tab = 0x30 + 4u * (u32)(head.pictures + 1);
    fsize = (tab + 2047) & ~2047u;
    offs = (u32 *)malloc(fsize);
    if (!offs || !kh1_cd_image_reader_read(reader, file_lsn, fsize >> 11, offs)) {
        vlog("kh1-movie: %s: the chunk table could not be read\n", name);
        release();
        return -1;
    }
    memmove(offs, (u8 *)offs + 0x30, 4u * (u32)(head.pictures + 1));
    chunk_max = 0;
    for (i = 0; i < (u32)head.pictures; i++)
        if (offs[i + 1] > offs[i] && offs[i + 1] - offs[i] > chunk_max) chunk_max = offs[i + 1] - offs[i];
    if (!chunk_max || chunk_max > 1u << 20) {
        vlog("kh1-movie: %s: bad chunk table\n", name);
        release();
        return -1;
    }
    ring = (s16 *)memalign(64, RING * 4);
    for (i = 0; i < CHUNKS; i++) {
        chunk[i].buf = (u8 *)memalign(64, ((chunk_max + 2047) & ~2047u) + 2048);
        chunk[i].state = C_FREE;
    }
    for (nslots = 0; nslots < SLOTS; nslots++) {
        Slot *s = &slot[nslots];
        s->mem = frame_alloc((u32)(head.width * head.height * 3 / 2), &s->block);
        if (!s->mem) break;
        s->state = S_FREE;
        s->tex_ready = 0;
    }
    if (!ring || !chunk[CHUNKS - 1].buf || nslots < 3) {
        vlog("kh1-movie: no memory for the movie (%d frames)\n", nslots);
        release();
        return -1;
    }
    quit = failed = reader_done = paused = 0;
    ring_w = ring_r = clock_samples = 0;
    fade_frames = 0;
    n_decoded = n_dropped = n_late = n_draws = n_shown = n_sound = decode_us = decode_max_us = 0;
    current = -1;
    open_now = 1;
    vlog("kh1-movie: %s from the disc (sector %u, %u bytes): %dx%d, %d pictures (%d s), %d frames\n", name,
         (unsigned)file_lsn, (unsigned)file_size, head.width, head.height, head.pictures, head.pictures / KH1_MVD_FPS,
         nslots);
    return 0;
}

static int mv_ready(void) { return failed ? -1 : 1; }

static void mv_start(void) {
    int i;
    audio_port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, GRAIN, KH1_MVD_RATE, SCE_AUDIO_OUT_MODE_STEREO);
    if (audio_port < 0) vlog("kh1-movie: no BGM audio port (0x%08x): the movie plays without sound\n", audio_port);
    workers_live = WORKERS;
    th_reader = start_thread("kh1_movie_read", reader_main, 0x10000100 - 10, 0x8000, "movie reader");
    for (i = 0; i < WORKERS; i++) {
        th_worker[i] = start_thread("kh1_movie_dec", worker_main, 0x10000100, 0x4000, "movie decoder");
        if (th_worker[i] < 0) workers_live--;
    }
    th_audio = start_thread("kh1_movie_snd", audio_main, 0x10000100 - 20, 0x4000, "movie sound");
    if (th_reader < 0 || th_audio < 0 || !workers_live) {
        vlog("kh1-movie: the movie's threads did not start\n");
        failed = 1;
    }
    started_us = last_clock_us = now_us();
    lk();
    playing = 1;
    ulk();
}

static void mv_pause(int on) {
    if (!on) last_clock_us = now_us(); /* the stall check's clock starts again */
    paused = on;
}

static void mv_fade(int frames) {
    fade_start = now_us();
    fade_frames = (u32)(frames > 0 ? frames : 1);
}

static int mv_poll(unsigned *ms, unsigned *len) {
    int i, waiting = 0, busy = 0;
    if (!open_now || failed) return 1;
    *len = (unsigned)((unsigned long long)head.pictures * 1000 / KH1_MVD_FPS);
    *ms = (unsigned)((unsigned long long)(u32)(due_picture() * PER_PIC) * 1000 / KH1_MVD_RATE);
    lk();
    for (i = 0; i < nslots; i++)
        if (slot[i].state == S_READY || slot[i].state == S_DECODING) waiting = 1;
    for (i = 0; i < CHUNKS; i++)
        if (chunk[i].state != C_FREE) busy = 1;
    ulk();
    /* the end: everything read, decoded, shown and heard */
    if (reader_done && !busy && !waiting && ring_r == ring_w && due_picture() >= head.pictures - 1) return 1;
    /* a clock that stopped (no sound read for 5 s): ended */
    if (!paused && now_us() - last_clock_us > 5000000u) {
        vlog("kh1-movie: the movie stalled at picture %d, ended\n", due_picture());
        return 1;
    }
    return 0;
}

static const KH1MoviePlayer vita_player = { mv_open, mv_ready, mv_start, mv_pause, mv_fade, mv_poll, mv_close };

/* from main() after config.txt and vitaGL: movie.c's back end */
void kh1_vita_movie_init(void) {
    if (kh1_vita_movies < 0) {
        /* the pad scripts (tests/host/pads) count frames as if each movie ended at once */
        kh1_vita_movies = kh1_vita_pad_script ? 0 : 1;
        if (!kh1_vita_movies) {
            vlog("kh1-movie: off under a pad script (movies=1 plays them anyway): each movie ends at once\n");
            return;
        }
    }
    if (!kh1_vita_movies) {
        vlog("kh1-movie: off (config.txt movies=0): each movie ends at once\n");
        return;
    }
    sceKernelCreateLwMutex(&lock, "kh1_movie", 0, 0, 0);
    kh1_movie_player = &vita_player;
    vlog("kh1-movie: the movies play from the disc image (movies=1)\n");
}

int kh1_vita_movies_on(void) { return playing; }

/* display.c's draw, in the vitaGL scene (the vgl lock held): the movie's due picture over the whole screen;
 * 0 when no movie plays (the game's picture is drawn instead) */
int kh1_vita_movie_draw(void) {
    int i, due, best = -1;
    if (!playing) return 0;
    if (!tex_made) {
        static const u32 black = 0;
        glGenTextures(SLOTS, tex);
        for (i = 0; i < SLOTS; i++) {
            glBindTexture(GL_TEXTURE_2D, tex[i]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &black);
        }
        tex_made = 1;
    }
    due = due_picture();
    lk();
    n_draws++;
    for (i = 0; i < nslots; i++) {
        Slot *s = &slot[i];
        if (s->state == S_RETIRED && n_draws - s->retired_at >= 3) s->state = S_FREE;
        if ((s->state == S_READY || s->state == S_SHOWN) && s->index <= due &&
            (best < 0 || s->index > slot[best].index))
            best = i;
    }
    if (best >= 0 && best != current) {
        for (i = 0; i < nslots; i++) /* the one on screen, and any older ones never shown */
            if (i != best && (slot[i].state == S_SHOWN || (slot[i].state == S_READY && slot[i].index < slot[best].index))) {
                if (slot[i].state == S_READY) n_dropped++;
                slot[i].state = S_RETIRED;
                slot[i].retired_at = n_draws;
            }
        slot[best].state = S_SHOWN;
        current = best;
        n_shown++;
    }
    ulk();
    vita2d_clear_screen(); /* the letterbox's black */
    if (current >= 0) {
        Slot *s = &slot[current];
        float a = (float)head.width * PAR / (float)head.height, w = 960.0f, h = 960.0f / a;
        glBindTexture(GL_TEXTURE_2D, tex[current]);
        if (!s->tex_ready) {
            SceGxmTexture *g = vglGetGxmTexture(GL_TEXTURE_2D);
            sceGxmTextureInitLinear(g, s->mem, SCE_GXM_TEXTURE_FORMAT_YUV420P3_CSC0, (unsigned)head.width,
                                    (unsigned)head.height, 0);
            sceGxmTextureSetMinFilter(g, SCE_GXM_TEXTURE_FILTER_LINEAR);
            sceGxmTextureSetMagFilter(g, SCE_GXM_TEXTURE_FILTER_LINEAR);
            sceGxmTextureSetUAddrMode(g, SCE_GXM_TEXTURE_ADDR_CLAMP);
            sceGxmTextureSetVAddrMode(g, SCE_GXM_TEXTURE_ADDR_CLAMP);
            s->tex_ready = 1;
        }
        if (h > 544.0f) {
            h = 544.0f;
            w = 544.0f * a;
        }
        kh1_vgl_ui_quad(tex[current], (960.0f - w) * 0.5f, (544.0f - h) * 0.5f, w, h, 0, 0, 1, 1, 0xFFFFFFFFu, 1);
    }
    return 1;
}
