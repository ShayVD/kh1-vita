/* NGS prototype (docs/spu2-ngs.md): can the Vita's audio DSP (SceNgs) play what the SPU2 model mixes on the ARM?
 * A standalone app, not part of the game.  It runs five tests, plays them on the speaker and logs each step's return
 * code, the output's peak and the ARM time of sceNgsSystemUpdate to ux0:data/kh1/ngsproto.log:
 *   T1  system, racks (48 SimpleVoices -> 1 MasterBuss), routing
 *   T2  one PCM voice (a 400 Hz tone) with an envelope: attack, hold, key off and its release
 *   T3  a sample's intro then its loop (buffer 0 once, then buffer 1 for ever): the SPU2's loop point
 *   T4  a pitch sweep set every grain (the SPU2's pitch register)
 *   T5  48 voices at once (the SPU2's two cores), with and without every voice's params set every grain
 * The struct layouts come from Vita3K (ngs_defs.h); a wrong one shows up as an error code or silence. */
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <stdint.h>
#include <psp2/audioout.h>
#include <psp2/sysmodule.h>
#include <malloc.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "ngs_defs.h"

typedef int16_t s16;
typedef uint64_t u64;

#define GRAIN 512
#define RATE 48000
#define VOICES 48
#define LOGPATH "ux0:data/kh1/ngsproto.log"

static SceUID logfd = -1;
static void lg(const char *fmt, ...) {
    char b[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof b - 1) n = sizeof b - 1;
    sceClibPrintf("%s", b);
    if (logfd >= 0) sceIoWrite(logfd, b, n);
}
static int fails;
#define CK(call)                                                                                                     \
    ({                                                                                                               \
        SceInt32 r_ = (call);                                                                                        \
        if (r_ < 0) fails++;                                                                                         \
        lg("  %-58s -> 0x%08x%s\n", #call, (unsigned)r_, r_ < 0 ? "  FAILED" : "");                                 \
        r_;                                                                                                          \
    })

static SceNgsHSynSystem sys;
static SceNgsHRack rack_master, rack_voices;
static SceNgsHVoice master, voice[VOICES];
static SceNgsHPatch patch[VOICES];
static int port = -1, port_off;
static s16 out[GRAIN * 2];

/* a tone of `hz` (a divisor of 48000, so the buffer loops without a click), `cycles` periods */
static s16 *tone(int hz, int cycles, int *bytes) {
    int n = RATE / hz * cycles, i;
    s16 *b = memalign(64, n * 2);
    for (i = 0; i < n; i++) b[i] = (s16)(sinf(6.2831853f * hz * i / RATE) * 12000.0f);
    *bytes = n * 2;
    return b;
}

static int set_player(SceNgsHVoice v, const void *b0, int n0, int loop0, int next0, const void *b1, int n1, float scalar,
                      int quiet) {
    SceNgsBufferInfo bi;
    SceInt32 r = sceNgsVoiceLockParams(v, SIMPLE_PLAYER, SCE_NGS_PLAYER_PARAMS_STRUCT_ID, &bi);
    if (r < 0 || !bi.data || bi.size < sizeof(SceNgsPlayerParams)) {
        if (!quiet) lg("  player lock -> 0x%08x, buffer %p size %u (want %u)  FAILED\n", (unsigned)r, bi.data, bi.size,
                       (unsigned)sizeof(SceNgsPlayerParams));
        fails++;
        if (r >= 0) sceNgsVoiceUnlockParams(v, SIMPLE_PLAYER);
        return -1;
    }
    SceNgsPlayerParams *p = bi.data;
    memset(p, 0, sizeof *p);
    p->descriptor.id = SCE_NGS_PLAYER_PARAMS_STRUCT_ID;
    p->descriptor.size = sizeof *p;
    p->buffer_params[0].buffer = b0;
    p->buffer_params[0].bytes_count = n0;
    p->buffer_params[0].loop_count = (SceInt16)loop0;
    p->buffer_params[0].next_buffer_index = (SceInt16)next0;
    if (b1) {
        p->buffer_params[1].buffer = b1;
        p->buffer_params[1].bytes_count = n1;
        p->buffer_params[1].loop_count = -1;
        p->buffer_params[1].next_buffer_index = -1;
    }
    p->playback_frequency = RATE;
    p->playback_scalar = scalar;
    p->channels = 1;
    p->channel_map[0] = 0;
    p->channel_map[1] = 0;
    p->type = 0; /* PCM */
    p->start_buffer = 0;
    r = sceNgsVoiceUnlockParams(v, SIMPLE_PLAYER);
    if (r < 0) {
        fails++;
        if (!quiet) lg("  player unlock -> 0x%08x  FAILED\n", (unsigned)r);
    }
    return r;
}

static void set_scalar(SceNgsHVoice v, float scalar) {
    SceNgsBufferInfo bi;
    if (sceNgsVoiceLockParams(v, SIMPLE_PLAYER, SCE_NGS_PLAYER_PARAMS_STRUCT_ID, &bi) < 0) return;
    ((SceNgsPlayerParams *)bi.data)->playback_scalar = scalar;
    sceNgsVoiceUnlockParams(v, SIMPLE_PLAYER);
}

/* attack to 1.0 in `attack` ms, then hold; release in `release` ms after key off */
static void set_envelope(SceNgsHVoice v, int attack, int release) {
    SceNgsBufferInfo bi;
    if (CK(sceNgsVoiceLockParams(v, SIMPLE_ENVELOPE, SCE_NGS_ENVELOPE_PARAMS_STRUCT_ID, &bi)) < 0) return;
    lg("  envelope buffer %p size %u (struct %u)\n", bi.data, bi.size, (unsigned)sizeof(SceNgsEnvelopeParams));
    SceNgsEnvelopeParams *e = bi.data;
    memset(e, 0, sizeof *e);
    e->desc.id = SCE_NGS_ENVELOPE_PARAMS_STRUCT_ID;
    e->desc.size = sizeof *e;
    e->points[0].msecs_to_next = (SceUInt32)attack;
    e->points[0].amplitude = 0.0f;
    e->points[0].curve = 0;
    e->points[1].msecs_to_next = 0;
    e->points[1].amplitude = 1.0f;
    e->points[1].curve = 0;
    e->num_points = 2;
    e->release_msecs = (SceUInt32)release;
    e->loop_start = 0;
    e->loop_end = -1;
    CK(sceNgsVoiceUnlockParams(v, SIMPLE_ENVELOPE));
}

typedef struct {
    u64 update_us, max_us, other_us, cpu_us;
    int grains, peak;
    u64 wall0, idle0[4];
} Stat;

/* this thread's CPU time (runClocks) and the four cores' idle clocks: a wait on the DSP costs wall time, not CPU */
static u64 thread_cpu(void) {
    SceKernelThreadInfo ti;
    memset(&ti, 0, sizeof ti);
    ti.size = sizeof ti;
    return sceKernelGetThreadInfo(sceKernelGetThreadId(), &ti) < 0 ? 0 : (u64)ti.runClocks;
}
static void idle_now(u64 *idle) {
    SceKernelSystemInfo si;
    memset(&si, 0, sizeof si);
    si.size = sizeof si;
    if (sceKernelGetSystemInfo(&si) < 0) return;
    for (int c = 0; c < 4; c++) idle[c] = si.cpuInfo[c].idleClock;
}
static void stat_begin(Stat *s) {
    memset(s, 0, sizeof *s);
    s->wall0 = sceKernelGetProcessTimeWide();
    idle_now(s->idle0);
}

/* one grain: update, read the master's output, hand it to the speaker (blocking: real time) */
static void grain(Stat *s) {
    u64 c0 = thread_cpu();
    u64 t0 = sceKernelGetProcessTimeWide();
    sceNgsSystemUpdate(sys);
    u64 t1 = sceKernelGetProcessTimeWide();
    s->cpu_us += thread_cpu() - c0;
    memset(out, 0, sizeof out);
    sceNgsVoiceGetStateData(master, MASTER_OUTPUT, out, sizeof out);
    u64 dt = t1 - t0;
    s->update_us += dt;
    if (dt > s->max_us) s->max_us = dt;
    s->grains++;
    for (int i = 0; i < GRAIN * 2; i++) {
        int a = out[i] < 0 ? -out[i] : out[i];
        if (a > s->peak) s->peak = a;
    }
    if (port >= 0 && !port_off) sceAudioOutOutput(port, out);
}
static void run(Stat *s, int grains) {
    for (int g = 0; g < grains; g++) grain(s);
}
static void report(const char *name, const Stat *s) {
    double k = s->grains ? (2.0 * RATE / GRAIN) / s->grains / 1000.0 : 0;
    u64 idle[4] = { 0 }, wall = sceKernelGetProcessTimeWide() - s->wall0;
    idle_now(idle);
    lg("  %s: %d grains; per 2 s of sound: update %.1f ms wall (%llu us avg, %llu max), %.1f ms of this thread's CPU; "
       "other work %.1f ms; output peak %d%s\n",
       name, s->grains, s->update_us * k, s->grains ? s->update_us / s->grains : 0ull, s->max_us, s->cpu_us * k,
       s->other_us * k, s->peak, s->peak ? "" : "  (SILENT)");
    lg("    cores busy over the test (wall %llu ms): %.0f%% %.0f%% %.0f%% %.0f%%\n", wall / 1000,
       wall ? 100.0 - 100.0 * (idle[0] - s->idle0[0]) / wall : 0, wall ? 100.0 - 100.0 * (idle[1] - s->idle0[1]) / wall : 0,
       wall ? 100.0 - 100.0 * (idle[2] - s->idle0[2]) / wall : 0, wall ? 100.0 - 100.0 * (idle[3] - s->idle0[3]) / wall : 0);
}
/* 0.1 tried flag 1: 0x804a0002 (INVALID_ARG) on every module.  The SDK's bypass flag is a bit mask; try 2, then 4 */
static int bypass_flag = -1;
static SceInt32 bypass(SceNgsHVoice v, SceUInt32 module) {
    static const SceUInt32 flags[] = { 2, 4, 0x100, 1 };
    if (bypass_flag >= 0) return sceNgsVoiceBypassModule(v, module, (SceUInt32)bypass_flag);
    for (unsigned i = 0; i < sizeof flags / sizeof flags[0]; i++) {
        SceInt32 r = sceNgsVoiceBypassModule(v, module, flags[i]);
        lg("  bypass flag 0x%x -> 0x%08x\n", (unsigned)flags[i], (unsigned)r);
        if (r >= 0) {
            bypass_flag = (int)flags[i];
            return r;
        }
    }
    bypass_flag = 0x7fffffff; /* none: stop trying, every later call fails and is counted */
    return -1;
}
static int grains_of(int ms) { return ms * RATE / 1000 / GRAIN; }

int main(void) {
    sceIoMkdir("ux0:data/kh1", 0777);
    logfd = sceIoOpen(LOGPATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    lg("ngsproto 0.2: SceNgs prototype for the KH1 port (docs/spu2-ngs.md)\n");
    lg("struct sizes: system init %u, rack %u, player %u, envelope %u, patch %u\n",
       (unsigned)sizeof(SceNgsSystemInitParams), (unsigned)sizeof(SceNgsRackDescription),
       (unsigned)sizeof(SceNgsPlayerParams), (unsigned)sizeof(SceNgsEnvelopeParams),
       (unsigned)sizeof(SceNgsPatchSetupInfo));

    /* ---- T1 ---- */
    lg("T1: system, racks, routing\n");
    CK(sceSysmoduleLoadModule(SCE_SYSMODULE_NGS));
    SceNgsSystemInitParams sp = { 2, VOICES + 1, GRAIN, RATE, 0 };
    SceUInt32 sz = 0;
    if (CK(sceNgsSystemGetRequiredMemorySize(&sp, &sz)) < 0) goto done;
    lg("  system memory %u bytes\n", sz);
    void *sysmem = memalign(256, sz);
    if (CK(sceNgsSystemInit(sysmem, sz, &sp, &sys)) < 0) goto done;

    SceNgsRackDescription rd;
    SceNgsBufferInfo rb;
    memset(&rd, 0, sizeof rd);
    rd.definition = sceNgsVoiceDefGetMasterBuss();
    rd.voice_count = 1;
    rd.channels_per_voice = 2;
    rd.max_patches_per_input = VOICES;
    rd.patches_per_output = 0;
    lg("  master buss definition %p, simple voice definition %p\n", rd.definition, sceNgsVoiceDefGetSimpleVoice());
    if (CK(sceNgsRackGetRequiredMemorySize(sys, &rd, &sz)) < 0) goto done;
    rb.data = memalign(256, sz);
    rb.size = sz;
    lg("  master rack memory %u bytes\n", sz);
    if (CK(sceNgsRackInit(sys, &rb, &rd, &rack_master)) < 0) goto done;
    CK(sceNgsRackGetVoiceHandle(rack_master, 0, &master));
    CK(sceNgsVoiceInit(master, NULL, 0));
    CK(sceNgsVoicePlay(master));

    memset(&rd, 0, sizeof rd);
    rd.definition = sceNgsVoiceDefGetSimpleVoice();
    rd.voice_count = VOICES;
    rd.channels_per_voice = 1;
    rd.max_patches_per_input = 0;
    rd.patches_per_output = 1;
    if (CK(sceNgsRackGetRequiredMemorySize(sys, &rd, &sz)) < 0) goto done;
    rb.data = memalign(256, sz);
    rb.size = sz;
    lg("  voice rack memory %u bytes (%u a voice)\n", sz, sz / VOICES);
    if (CK(sceNgsRackInit(sys, &rb, &rd, &rack_voices)) < 0) goto done;
    for (int i = 0; i < VOICES; i++) {
        int quiet = i > 0; /* the first voice's calls logged, the others counted */
        SceInt32 r[8];
        r[0] = sceNgsRackGetVoiceHandle(rack_voices, i, &voice[i]);
        r[1] = sceNgsVoiceInit(voice[i], NULL, 0);
        r[2] = bypass(voice[i], SIMPLE_EQ);
        r[3] = bypass(voice[i], SIMPLE_PAUSER);
        r[4] = bypass(voice[i], SIMPLE_FILTER1);
        r[5] = bypass(voice[i], SIMPLE_FILTER2);
        SceNgsPatchSetupInfo pi = { voice[i], 0, 0, master, 0 };
        r[6] = sceNgsPatchCreateRouting(&pi, &patch[i]);
        r[7] = 0;
        if (bypass_flag == 0x7fffffff) r[2] = r[3] = r[4] = r[5] = 0; /* (counted once below, not per voice) */
        for (int k = 0; k < 7; k++)
            if (r[k] < 0) {
                fails++;
                if (!r[7]) lg("  voice %d: step %d -> 0x%08x  FAILED\n", i, k, (unsigned)r[k]);
                r[7] = 1;
            }
        if (!quiet)
            lg("  voice 0: handle 0x%08x, init 0x%08x, bypasses 0x%08x 0x%08x 0x%08x 0x%08x, patch 0x%08x (0x%08x)\n",
               voice[i], (unsigned)r[1], (unsigned)r[2], (unsigned)r[3], (unsigned)r[4], (unsigned)r[5],
               (unsigned)r[6], patch[i]);
        sceNgsVoicePatchSetVolume(patch[i], 0, 0, 1.0f);
        sceNgsVoicePatchSetVolume(patch[i], 0, 1, 1.0f);
    }
    lg("  T1 done: %d failures so far\n", fails);

    port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, GRAIN, RATE, SCE_AUDIO_OUT_MODE_STEREO);
    lg("  audio port 0x%08x\n", (unsigned)port);
    if (port < 0) port = -1;

    int n400, n300, n600;
    s16 *b400 = tone(400, 100, &n400), *b300 = tone(300, 150, &n300), *b600 = tone(600, 60, &n600);
    Stat s;

    /* ---- T2 ---- */
    lg("T2: one voice, 400 Hz, envelope attack 30 ms, key off after 2 s, release 400 ms (hear: a tone that fades)\n");
    set_player(voice[0], b400, n400, -1, -1, 0, 0, 1.0f, 0);
    set_envelope(voice[0], 30, 400);
    CK(sceNgsVoicePlay(voice[0]));
    stat_begin(&s);
    run(&s, grains_of(2000));
    report("T2 held", &s);
    CK(sceNgsVoiceKeyOff(voice[0]));
    stat_begin(&s);
    run(&s, grains_of(200));
    report("T2 first 200 ms of the release", &s);
    stat_begin(&s);
    run(&s, grains_of(800));
    report("T2 after the release (expect silence)", &s);
    {
        SceNgsPlayerStates ps;
        memset(&ps, 0, sizeof ps);
        CK(sceNgsVoiceGetStateData(voice[0], SIMPLE_PLAYER, &ps, sizeof ps));
        lg("  player state: buffer %d at byte %d, %d samples since key on, %d total\n", ps.current_buffer,
           ps.current_byte_position_in_buffer, ps.samples_generated_since_key_on, ps.samples_generated_total);
    }
    sceNgsVoiceKill(voice[0]);

    /* ---- T3 ---- */
    lg("T3: intro 300 Hz once (0.5 s), then 600 Hz looped (hear: a low beep, then a steady higher tone for 1.5 s)\n");
    set_player(voice[0], b300, n300, 0, 1, b600, n600, 1.0f, 0);
    set_envelope(voice[0], 5, 50);
    CK(sceNgsVoicePlay(voice[0]));
    stat_begin(&s);
    run(&s, grains_of(250));
    {
        SceNgsPlayerStates ps;
        sceNgsVoiceGetStateData(voice[0], SIMPLE_PLAYER, &ps, sizeof ps);
        lg("  at 250 ms: buffer %d (expect 0)\n", ps.current_buffer);
        run(&s, grains_of(1750));
        sceNgsVoiceGetStateData(voice[0], SIMPLE_PLAYER, &ps, sizeof ps);
        lg("  at 2 s: buffer %d (expect 1)\n", ps.current_buffer);
    }
    report("T3", &s);
    CK(sceNgsVoiceKill(voice[0]));
    run(&s, grains_of(300));

    /* ---- T4 ---- */
    lg("T4: pitch sweep 0.5x .. 2x over 2 s, set every grain (hear: a rising tone)\n");
    set_player(voice[0], b400, n400, -1, -1, 0, 0, 0.5f, 0);
    set_envelope(voice[0], 5, 100);
    CK(sceNgsVoicePlay(voice[0]));
    stat_begin(&s);
    {
        int n = grains_of(2000);
        for (int g = 0; g < n; g++) {
            u64 t0 = sceKernelGetProcessTimeWide();
            set_scalar(voice[0], 0.5f + 1.5f * g / n);
            s.other_us += sceKernelGetProcessTimeWide() - t0;
            grain(&s);
        }
    }
    report("T4", &s);
    sceNgsVoiceKeyOff(voice[0]);
    run(&s, grains_of(300));
    sceNgsVoiceKill(voice[0]);

    /* ---- T5 ---- */
    lg("T5: 16, 24 and %d voices at once (hear: three chords), then %d with every voice's pitch set every grain\n",
       VOICES, VOICES);
    for (int i = 0; i < VOICES; i++) {
        set_player(voice[i], b400, n400, -1, -1, 0, 0, 0.5f + i * 0.03f, 1);
        sceNgsVoicePatchSetVolume(patch[i], 0, 0, 1.0f / 24);
        sceNgsVoicePatchSetVolume(patch[i], 0, 1, 1.0f / 24);
    }
    {
        static const int counts[] = { 16, 24, VOICES };
        int on = 0;
        for (int c = 0; c < 3; c++) {
            char name[64];
            for (; on < counts[c]; on++)
                if (sceNgsVoicePlay(voice[on]) < 0) fails++;
            stat_begin(&s);
            run(&s, grains_of(1500));
            snprintf(name, sizeof name, "T5 %d voices, params untouched", counts[c]);
            report(name, &s);
        }
    }
    stat_begin(&s);
    {
        int n = grains_of(2000);
        for (int g = 0; g < n; g++) {
            u64 t0 = sceKernelGetProcessTimeWide();
            for (int i = 0; i < VOICES; i++) set_scalar(voice[i], 0.5f + i * 0.03f + 0.02f * (g & 7));
            s.other_us += sceKernelGetProcessTimeWide() - t0;
            grain(&s);
        }
    }
    report("T5 48 voices, every voice's pitch set every grain (other work = the 48 locks)", &s);
    for (int i = 0; i < VOICES; i++) sceNgsVoiceKill(voice[i]);
    stat_begin(&s);
    run(&s, grains_of(500));
    report("T5 after the kill (expect silence)", &s);
    stat_begin(&s);
    port_off = 1;
    run(&s, grains_of(1000));
    report("T6 0 voices, no speaker output (the update alone, nothing waiting on sceAudioOut)", &s);

done:
    lg("ngsproto: done, %d failures\n", fails);
    if (logfd >= 0) sceIoClose(logfd);
    sceKernelExitProcess(0);
    return 0;
}
