/* The Vita's movie player (track B, docs/native-plan.md): host/port/movie.c's back end
 * (platform/movieplay.h) on sceAvPlayer, the system's H.264 player on the hardware decoder.
 *
 * The files are the user's own movies, made once on their computer by tools/vita/movies.py
 * (KINGDOM.IMG's opn.dat ... ffx2.dat, the PS2's IPU pictures and packed PCM, to H.264 + AAC MP4)
 * and copied to ux0:data/kh1/movies/NAME.mp4 (README "Movies").  config.txt's movies=0 turns the
 * player off; with it on, a movie whose file is missing ends at once, as before (movie.c's stub).
 *
 *   - the picture: sceAvPlayerGetVideoData from display.c's draw (the GPU frame's thread, inside
 *     the vitaGL scene), each new frame's NV12 buffer pointed at by one of a few GL textures'
 *     GXM descriptors (YUV420P2, BT.601: the PS2's pictures are SD) and drawn over the whole screen,
 *     letterboxed: the PS2 display's pixels are 448 / 480 as wide as tall (640 x 448 for 4:3);
 *   - the sound: its own thread on the BGM audio port at 48 kHz, which the hardware mixes with the
 *     game's (audio.c, the main port; the game pauses its own sound while a movie plays), at the mod
 *     menu's volume; faded out over the skip's frames;
 *   - the status flow, the frame count and the skip are movie.c's (the PS2 player's).
 * The frame buffers are GPU-mapped CDRAM blocks (the decoder writes them, the GPU samples them).
 * Not part of the PS2 build. */
#include <psp2/avplayer.h>
#include <psp2/audioout.h>
#include <psp2/sysmodule.h>
#include <psp2/gxm.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include "vgl_ui.h"
#include "common.h"
#include "platform/movieplay.h"
#include "vita.h"

#define vlog kh1_vita_log

int kh1_vita_movies = 1; /* config.txt's movies= */

#define TEXTURES 4
#define GRAIN 1024
#define PAR (448.0f / 480.0f) /* the PS2 display's pixel: 640 x 448 is 4:3 */

static SceAvPlayerHandle player;
static SceKernelLwMutexWork lock;
static volatile int open_now, playing, paused, ready_ev, failed, quit, seen_frame;
static volatile u32 n_pictures, n_draws, n_sound; /* the close's log line */
static uint64_t last_ts;
static volatile u32 fade_frames, fade_start;
static int polls, info_tries;
static u32 started_us;
static unsigned length_ms;
static SceUID audio_thread = -1;
static int audio_port = -1;
static GLuint tex[TEXTURES];
static int tex_made, tex_cur = -1;
static u32 tex_w, tex_h;

static u32 now_us(void) { return (u32)sceKernelGetProcessTimeWide(); }

static void *mem_alloc(void *p, uint32_t align, uint32_t size) {
    (void)p;
    return memalign(align < 16 ? 16 : align, size);
}
static void mem_free(void *p, void *ptr) {
    (void)p;
    free(ptr);
}
/* the decoder's frames: GPU-mapped blocks (CDRAM, else physically contiguous RAM) */
static void *frame_alloc(void *p, uint32_t align, uint32_t size) {
    void *base = 0;
    SceUID b;
    (void)p;
    (void)align;
    size = (size + 0x3FFFF) & ~0x3FFFFu;
    b = sceKernelAllocMemBlock("kh1_movie_frame", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, size, 0);
    if (b < 0) {
        size = (size + 0xFFFFF) & ~0xFFFFFu;
        b = sceKernelAllocMemBlock("kh1_movie_frame", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, size, 0);
    }
    if (b < 0 || sceKernelGetMemBlockBase(b, &base) < 0) {
        vlog("kh1-movie: no memory for a frame (%u bytes, 0x%08x)\n", size, b);
        return 0;
    }
    if (sceGxmMapMemory(base, size, SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE) < 0) {
        sceKernelFreeMemBlock(b);
        return 0;
    }
    return base;
}
static void frame_free(void *p, void *ptr) {
    SceUID b;
    (void)p;
    if (!ptr) return;
    b = sceKernelFindMemBlockByAddr(ptr, 0);
    sceGxmUnmapMemory(ptr);
    if (b >= 0) sceKernelFreeMemBlock(b);
}

/* the player's events (SCE_AVPLAYER_STATE_*: 2 ready, 3 play, 1 stop; Vita3K sends ready from AddSource) */
static void on_event(void *p, int32_t id, int32_t source, void *data) {
    (void)p;
    (void)source;
    (void)data;
    if (id == 2 || id == 3) ready_ev = 1;
}

/* the sound: AvPlayer's frames (1,024 stereo samples of 48 kHz for AAC) to the BGM port */
static int audio_main(SceSize args, void *argp) {
    static s16 buf[GRAIN * 2 * 4] __attribute__((aligned(64)));
    u32 grain = GRAIN, rate = 48000, mode = SCE_AUDIO_OUT_MODE_STEREO;
    (void)args;
    (void)argp;
    while (!quit) {
        SceAvPlayerFrameInfo f;
        u32 n, i, ch, gain;
        int got;
        /* the player's calls one at a time (the lock display.c's draw takes for the pictures): Vita3K's player
         * decodes the sound and the pictures from one demuxer and failed when both ran at once */
        sceKernelLockLwMutex(&lock, 1, 0);
        got = !paused && sceAvPlayerGetAudioData(player, &f);
        if (got) {
            ch = f.details.audio.channelCount ? f.details.audio.channelCount : 2;
            n = f.details.audio.size / (2 * ch);
            if (!n || n * ch > sizeof buf / 2 || !f.pData) got = 0;
            else memcpy(buf, f.pData, n * ch * 2);
        }
        sceKernelUnlockLwMutex(&lock, 1);
        if (!got) {
            sceKernelDelayThread(2000);
            continue;
        }
        if (n != grain || f.details.audio.sampleRate != rate || (ch == 1) != (mode == SCE_AUDIO_OUT_MODE_MONO)) {
            grain = n;
            rate = f.details.audio.sampleRate ? f.details.audio.sampleRate : 48000;
            mode = ch == 1 ? SCE_AUDIO_OUT_MODE_MONO : SCE_AUDIO_OUT_MODE_STEREO;
            sceAudioOutSetConfig(audio_port, (int)grain, (int)rate, (SceAudioOutMode)mode);
        }
        /* the volume: the menu's, faded out over a skip's frames (33 ms each) */
        gain = 32768u * (u32)kh1_vita_volume / 100u;
        if (fade_frames) {
            u32 t = now_us() - fade_start, len = fade_frames * 33333u;
            gain = t >= len ? 0 : (u32)((unsigned long long)gain * (len - t) / len);
        }
        n *= ch;
        if (gain < 32768u)
            for (i = 0; i < n; i++) buf[i] = (s16)((s32)buf[i] * (s32)gain >> 15);
        sceAudioOutOutput(audio_port, buf);
        n_sound += n / ch;
    }
    return 0;
}

static void stop_audio(void) {
    if (audio_thread >= 0) {
        SceUInt timeout = 1000000;
        quit = 1;
        sceKernelWaitThreadEnd(audio_thread, 0, &timeout);
        sceKernelDeleteThread(audio_thread);
        audio_thread = -1;
    }
    if (audio_port >= 0) {
        sceAudioOutReleasePort(audio_port);
        audio_port = -1;
    }
}

static void mv_close(void) {
    if (!open_now) return;
    sceKernelLockLwMutex(&lock, 1, 0);
    playing = 0; /* display.c draws the game's picture again */
    sceKernelUnlockLwMutex(&lock, 1);
    stop_audio();
    vita2d_wait_rendering_done(); /* no scene samples the frames once they are freed */
    sceAvPlayerStop(player);
    sceAvPlayerClose(player);
    player = 0;
    tex_cur = -1;
    open_now = 0;
    vlog("kh1-movie: closed after %u ms: %u pictures decoded, %u screens drawn, %u sound samples (%u ms) played\n",
         (unsigned)((now_us() - started_us) / 1000), (unsigned)n_pictures, (unsigned)n_draws, (unsigned)n_sound,
         (unsigned)((unsigned long long)n_sound * 1000 / 48000));
}

static int mv_open(const char *name) {
    static char path[96];
    SceAvPlayerInitData init;
    SceIoStat st;
    char base[16];
    int i;
    if (open_now) mv_close();
    for (i = 0; name[i] && name[i] != '.' && i < (int)sizeof base - 1; i++) base[i] = name[i];
    base[i] = 0;
    snprintf(path, sizeof path, "%s/movies/%s.mp4", kh1_vita_dir, base);
    if (sceIoGetstat(path, &st) < 0) {
        vlog("kh1-movie: %s: no file (tools/vita/movies.py makes it)\n", path);
        return -1;
    }
    memset(&init, 0, sizeof init);
    init.memoryReplacement.allocate = mem_alloc;
    init.memoryReplacement.deallocate = mem_free;
    init.memoryReplacement.allocateTexture = frame_alloc;
    init.memoryReplacement.deallocateTexture = frame_free;
    init.eventReplacement.eventCallback = on_event;
    init.basePriority = 0xA0;
    init.numOutputVideoFrameBuffers = 3;
    init.autoStart = 0;
    ready_ev = failed = quit = paused = seen_frame = 0;
    n_pictures = n_draws = n_sound = 0;
    fade_frames = 0;
    polls = info_tries = 0;
    length_ms = 0;
    player = sceAvPlayerInit(&init); /* a pointer (0x8xxxxxxx too): 0 is the only failure */
    if (!player) {
        vlog("kh1-movie: sceAvPlayerInit failed\n");
        return -1;
    }
    i = sceAvPlayerAddSource(player, path);
    if (i < 0) {
        vlog("kh1-movie: %s: sceAvPlayerAddSource failed (0x%08x)\n", path, i);
        sceAvPlayerClose(player);
        player = 0;
        return -1;
    }
    open_now = 1;
    vlog("kh1-movie: %s opened (%lld bytes)\n", path, (long long)st.st_size);
    return 0;
}

/* buffered: the ready event, or (a player that sends none) after 2 s of game frames */
static int mv_ready(void) {
    if (failed) return -1;
    return ready_ev || ++polls >= 60 ? 1 : 0;
}

static void mv_start(void) {
    SceUID t;
    audio_port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, GRAIN, 48000, SCE_AUDIO_OUT_MODE_STEREO);
    if (audio_port < 0) vlog("kh1-movie: no BGM audio port (0x%08x): the movie plays without sound\n", audio_port);
    else {
        quit = 0;
        t = sceKernelCreateThread("kh1_movie_snd", audio_main, 0x10000100 - 20, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_ALL, 0);
        if (t >= 0 && sceKernelStartThread(t, 0, 0) >= 0) {
            audio_thread = t;
            kh1_vita_thread_note(t, "movie sound");
        } else {
            sceAudioOutReleasePort(audio_port);
            audio_port = -1;
        }
    }
    sceKernelLockLwMutex(&lock, 1, 0);
    playing = 1;
    sceKernelUnlockLwMutex(&lock, 1);
    started_us = now_us();
    sceKernelLockLwMutex(&lock, 1, 0);
    sceAvPlayerStart(player);
    sceKernelUnlockLwMutex(&lock, 1);
}

static void mv_pause(int on) {
    sceKernelLockLwMutex(&lock, 1, 0);
    paused = on;
    if (on) sceAvPlayerPause(player);
    else sceAvPlayerResume(player);
    sceKernelUnlockLwMutex(&lock, 1);
}

static void mv_fade(int frames) {
    fade_start = now_us();
    fade_frames = (u32)(frames > 0 ? frames : 1);
}

static int mv_poll(unsigned *ms, unsigned *len) {
    int active;
    if (!open_now) return 1;
    /* the length, from the video stream's info: asked until the video stream answers (30 frames at most), and
     * never again after, as asking for the sound stream's makes Vita3K's player take a sound frame on this
     * thread while the sound thread decodes (its AAC decoder then failed an assertion ~60 s in) */
    if (info_tries < 30) {
        u32 i;
        info_tries++;
        for (i = 0; i < 2; i++) {
            SceAvPlayerStreamInfo si;
            int r;
            memset(&si, 0, sizeof si);
            sceKernelLockLwMutex(&lock, 1, 0);
            r = sceAvPlayerGetStreamInfo(player, i, &si);
            sceKernelUnlockLwMutex(&lock, 1);
            if (r == 0 && si.type == SCE_AVPLAYER_VIDEO) {
                length_ms = (unsigned)si.duration; /* 0 when the player does not say (Vita3K) */
                info_tries = 30;
                break;
            }
        }
    }
    *len = length_ms;
    sceKernelLockLwMutex(&lock, 1, 0);
    *ms = (unsigned)sceAvPlayerCurrentTime(player);
    active = sceAvPlayerIsActive(player);
    sceKernelUnlockLwMutex(&lock, 1);
    /* the end: the player no longer active once it has shown a picture (or never, after 5 s) */
    if (!paused && !active && (seen_frame || now_us() - started_us > 5000000u)) return 1;
    return 0;
}

static const KH1MoviePlayer vita_player = { mv_open, mv_ready, mv_start, mv_pause, mv_fade, mv_poll, mv_close };

/* from main() after config.txt and vitaGL: the player module, and movie.c's back end */
void kh1_vita_movie_init(void) {
    int r;
    if (!kh1_vita_movies) {
        vlog("kh1-movie: off (config.txt movies=0): each movie ends at once\n");
        return;
    }
    r = sceSysmoduleLoadModule(SCE_SYSMODULE_AVPLAYER);
    if (r < 0) {
        vlog("kh1-movie: SceAvPlayer did not load (0x%08x): each movie ends at once\n", r);
        return;
    }
    sceKernelCreateLwMutex(&lock, "kh1_movie", 0, 0, 0);
    kh1_movie_player = &vita_player;
    vlog("kh1-movie: sceAvPlayer, the movies from %s/movies/*.mp4 (movies=1)\n", kh1_vita_dir);
}

int kh1_vita_movies_on(void) { return playing; }

/* display.c's draw, in the vitaGL scene (the vgl lock held): the movie's newest picture over the whole
 * screen; 0 when no movie plays (the game's picture is drawn instead) */
int kh1_vita_movie_draw(void) {
    SceAvPlayerFrameInfo f;
    int drawn = 0;
    if (!playing) return 0;
    sceKernelLockLwMutex(&lock, 1, 0);
    if (playing) {
        if (!tex_made) {
            static const u32 black = 0;
            int i;
            glGenTextures(TEXTURES, tex);
            for (i = 0; i < TEXTURES; i++) {
                glBindTexture(GL_TEXTURE_2D, tex[i]);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &black);
            }
            tex_made = 1;
        }
        if (sceAvPlayerGetVideoData(player, &f) && f.pData && f.details.video.width && f.details.video.height) {
            SceGxmTexture *g;
            tex_cur = (tex_cur + 1) % TEXTURES;
            tex_w = f.details.video.width;
            tex_h = f.details.video.height;
            glBindTexture(GL_TEXTURE_2D, tex[tex_cur]);
            g = vglGetGxmTexture(GL_TEXTURE_2D);
            sceGxmTextureInitLinear(g, f.pData, SCE_GXM_TEXTURE_FORMAT_YVU420P2_CSC0, tex_w, tex_h, 0);
            sceGxmTextureSetMinFilter(g, SCE_GXM_TEXTURE_FILTER_LINEAR);
            sceGxmTextureSetMagFilter(g, SCE_GXM_TEXTURE_FILTER_LINEAR);
            sceGxmTextureSetUAddrMode(g, SCE_GXM_TEXTURE_ADDR_CLAMP);
            sceGxmTextureSetVAddrMode(g, SCE_GXM_TEXTURE_ADDR_CLAMP);
            if (!seen_frame) vlog("kh1-movie: first picture %ux%u\n", (unsigned)tex_w, (unsigned)tex_h);
            seen_frame = 1;
            if (f.timeStamp != last_ts || n_pictures == 0) n_pictures++; /* Vita3K hands the last frame again */
            last_ts = f.timeStamp;
        }
        vita2d_clear_screen(); /* the letterbox's black */
        if (tex_cur >= 0) {
            float a = (float)tex_w * PAR / (float)tex_h, w = 960.0f, h = 960.0f / a;
            if (h > 544.0f) {
                h = 544.0f;
                w = 544.0f * a;
            }
            kh1_vgl_ui_quad(tex[tex_cur], (960.0f - w) * 0.5f, (544.0f - h) * 0.5f, w, h, 0, 0, 1, 1, 0xFFFFFFFFu, 1);
        }
        drawn = 1;
        n_draws++;
    }
    sceKernelUnlockLwMutex(&lock, 1);
    return drawn;
}
