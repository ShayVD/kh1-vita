/* sndngs (2026-12-13, docs/spu2-ngs.md): host/port/spu2.c's voices played by the Vita's audio DSP through SceNgs, so
 * the ARM no longer decodes, interpolates and sums them.  config.txt sndngs=1; off by default since
 * 2026-12-22 (#469: it saved no CPU worth having on the console and broke the voice clips, which spu2.c now keeps on
 * the ARM: docs/voice-streams.md); sndngs=0, or a failed setup, is the ARM mix.  The model (spu2.c) still runs every
 * register, envelope and the reverb; this file only holds the DSP's side (host/port/sndngs.h):
 *   - one system (512-frame grains at 48 kHz), 48 SimpleVoices and 4 MasterBusses (core 0's dry and wet sums,
 *     core 1's), each voice patched to its core's two busses;
 *   - a voice plays the SPU's ADPCM straight from the model's sound RAM as HE-ADPCM (the player's type 1, its filters
 *     0-4 being the SPU's), after a few silent blocks that put its start at the key on's frame in the grain;
 *   - every module but the player is bypassed (flag 2, ngsproto 0.2) except the envelope, held flat at 1.0: the
 *     model's envelope reaches the DSP as the patch gains, set once a grain;
 *   - sound RAM is the model's own array, written by the CPU: user code has no cache write-back call, and ngsproto's
 *     buffers (written the same way) played right, so the DSP is taken to see it;
 *   - render: sceNgsSystemUpdate, then each bus's output (int16 stereo).  The update waits on the DSP (ngsproto 0.2:
 *     about 70% of its time), on the mixer thread (host/vita/audio.c), never the game's.
 * The structs come from Vita3K's reverse engineering (ngs_defs.h), checked on the console by tools/ngsproto.
 * Not part of the PS2 build. */
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/sysmodule.h>
#include <malloc.h>
#include <string.h>
#include "common.h"
#include "ngs_defs.h"
#include "../port/sndngs.h"

void kh1_vita_log(const char *fmt, ...);
#define vlog kh1_vita_log

#define GRAIN 512
#define VOICES 48
#define SIL_BLOCKS 80 /* silence before a start: up to a grain at 4x pitch (0x3FFF), in 28-sample blocks */
#define ENVELOPE 2    /* SimpleVoice's envelope module */
#define BYPASS 2      /* the bypass flag ngsproto 0.2 found (1 is INVALID_ARG) */

int kh1_vita_sndngs = 0; /* config.txt sndngs= */
static SceNgsHSynSystem sys;
static SceNgsHRack rack_bus, rack_voice;
static SceNgsHVoice bus[4], voice[VOICES];
static SceNgsHPatch patch[VOICES][2];
static u8 silence[SIL_BLOCKS * 16] __attribute__((aligned(64)));
static u32 update_us, update_n, errs;
static SceInt32 last_err;

/* the calling thread's own CPU time in microseconds (its run clocks), so a wait on the DSP is not counted */
static u64 update_cpu, calls_cpu;
static u64 cpu_now(void) {
    SceKernelThreadInfo ti;
    memset(&ti, 0, sizeof ti);
    ti.size = sizeof ti;
    return sceKernelGetThreadInfo(sceKernelGetThreadId(), &ti) < 0 ? 0 : (u64)ti.runClocks;
}

static void err(SceInt32 r) {
    if (r >= 0) return;
    errs++;
    last_err = r;
}

static void flat_envelope(SceNgsHVoice v) {
    SceNgsBufferInfo bi;
    SceNgsEnvelopeParams *e;
    if (sceNgsVoiceLockParams(v, ENVELOPE, SCE_NGS_ENVELOPE_PARAMS_STRUCT_ID, &bi) < 0) { errs++; return; }
    e = bi.data;
    memset(e, 0, sizeof *e);
    e->desc.id = SCE_NGS_ENVELOPE_PARAMS_STRUCT_ID;
    e->desc.size = sizeof *e;
    e->points[0].msecs_to_next = 1;
    e->points[0].amplitude = 1.0f;
    e->points[1].msecs_to_next = 0;
    e->points[1].amplitude = 1.0f;
    e->num_points = 2;
    e->release_msecs = 0;
    e->loop_start = 0;
    e->loop_end = -1;
    err(sceNgsVoiceUnlockParams(v, ENVELOPE));
}

static void ngs_start(int i, const void *b0, unsigned n0, int loop0, int next0, const void *b1, unsigned n1, int loop1,
                      float pitch, int lead) {
    SceNgsBufferInfo bi;
    SceNgsPlayerParams *p;
    u64 c0 = cpu_now();
    int k = 0, sil = (int)((float)lead * pitch / 28.0f + 0.5f);
    if (sil > SIL_BLOCKS) sil = SIL_BLOCKS;
    if (sceNgsVoiceLockParams(voice[i], SIMPLE_PLAYER, SCE_NGS_PLAYER_PARAMS_STRUCT_ID, &bi) < 0) { errs++; return; }
    p = bi.data;
    memset(p, 0, sizeof *p);
    p->descriptor.id = SCE_NGS_PLAYER_PARAMS_STRUCT_ID;
    p->descriptor.size = sizeof *p;
    if (sil) {
        p->buffer_params[0].buffer = silence;
        p->buffer_params[0].bytes_count = sil * 16;
        p->buffer_params[0].loop_count = 0;
        p->buffer_params[0].next_buffer_index = 1;
        k = 1;
    }
    p->buffer_params[k].buffer = b0;
    p->buffer_params[k].bytes_count = (SceInt32)n0;
    p->buffer_params[k].loop_count = (SceInt16)loop0;
    p->buffer_params[k].next_buffer_index = (SceInt16)(next0 == 1 ? k + 1 : -1);
    if (next0 == 1) {
        p->buffer_params[k + 1].buffer = b1;
        p->buffer_params[k + 1].bytes_count = (SceInt32)n1;
        p->buffer_params[k + 1].loop_count = (SceInt16)loop1;
        p->buffer_params[k + 1].next_buffer_index = -1;
    }
    p->playback_frequency = 48000.0f;
    p->playback_scalar = pitch;
    p->channels = 1;
    p->type = 1; /* HE-ADPCM */
    p->start_buffer = 0;
    err(sceNgsVoiceUnlockParams(voice[i], SIMPLE_PLAYER));
    flat_envelope(voice[i]);
    err(sceNgsVoicePlay(voice[i]));
    calls_cpu += cpu_now() - c0;
}

static void ngs_stop(int i) {
    u64 c0 = cpu_now();
    err(sceNgsVoiceKill(voice[i]));
    calls_cpu += cpu_now() - c0;
}

static void ngs_pitch(int i, float pitch) {
    SceNgsBufferInfo bi;
    u64 c0 = cpu_now();
    if (sceNgsVoiceLockParams(voice[i], SIMPLE_PLAYER, SCE_NGS_PLAYER_PARAMS_STRUCT_ID, &bi) < 0) { errs++; return; }
    ((SceNgsPlayerParams *)bi.data)->playback_scalar = pitch;
    err(sceNgsVoiceUnlockParams(voice[i], SIMPLE_PLAYER));
    calls_cpu += cpu_now() - c0;
}

/* both sides in one call (sceNgsVoicePatchSetVolumes: the source channel's row, Vita3K's SceNgs.cpp); if the console
 * refuses it, the two single calls from then on */
static int volumes_bad;
static void ngs_gain(int i, int wet, float l, float r) {
    u64 c0 = cpu_now();
    float v[2] = { l, r };
    if (!volumes_bad && sceNgsVoicePatchSetVolumes(patch[i][wet], 0, v, 2) < 0) {
        volumes_bad = 1;
        vlog("kh1-vita: sndngs: sceNgsVoicePatchSetVolumes refused, two sceNgsVoicePatchSetVolume calls a gain\n");
    }
    if (volumes_bad) {
        err(sceNgsVoicePatchSetVolume(patch[i][wet], 0, 0, l));
        err(sceNgsVoicePatchSetVolume(patch[i][wet], 0, 1, r));
    }
    calls_cpu += cpu_now() - c0;
}

static int ngs_render(short *const out[4]) {
    u32 t0 = (u32)sceKernelGetProcessTimeWide();
    u64 c0 = cpu_now();
    SceInt32 r = sceNgsSystemUpdate(sys);
    int b;
    update_cpu += cpu_now() - c0;
    update_us += (u32)sceKernelGetProcessTimeWide() - t0;
    update_n++;
    if (r < 0) { err(r); return -1; }
    for (b = 0; b < 4; b++) err(sceNgsVoiceGetStateData(bus[b], MASTER_OUTPUT, out[b], GRAIN * 4));
    return GRAIN;
}

static const Kh1NgsOps ops = { GRAIN, ngs_start, ngs_stop, ngs_pitch, ngs_gain, ngs_render };

#define TRY(step, call)                                                                                              \
    do {                                                                                                             \
        SceInt32 r_ = (call);                                                                                        \
        if (r_ < 0) {                                                                                                \
            vlog("kh1-vita: sndngs: %s failed (0x%08x), the ARM mix stays\n", step, (unsigned)r_);                  \
            return -1;                                                                                               \
        }                                                                                                            \
    } while (0)

/* before the sound threads start (audio.c): 0 with spu2.c's backend set */
int kh1_vita_ngs_init(void) {
    SceNgsSystemInitParams sp = { 2, VOICES + 4, GRAIN, 48000, 0 };
    SceNgsRackDescription rd;
    SceNgsBufferInfo rb;
    SceUInt32 sz = 0;
    int i, w;
    if (!kh1_vita_sndngs) return -1;
    TRY("loading SceNgs", sceSysmoduleLoadModule(SCE_SYSMODULE_NGS));
    TRY("the system's size", sceNgsSystemGetRequiredMemorySize(&sp, &sz));
    TRY("the system", sceNgsSystemInit(memalign(256, sz), sz, &sp, &sys));
    memset(&rd, 0, sizeof rd);
    rd.definition = sceNgsVoiceDefGetMasterBuss();
    rd.voice_count = 4;
    rd.channels_per_voice = 2;
    rd.max_patches_per_input = 24;
    TRY("the busses' size", sceNgsRackGetRequiredMemorySize(sys, &rd, &sz));
    rb.data = memalign(256, sz);
    rb.size = sz;
    TRY("the busses", sceNgsRackInit(sys, &rb, &rd, &rack_bus));
    for (i = 0; i < 4; i++) {
        TRY("a bus", sceNgsRackGetVoiceHandle(rack_bus, (SceUInt32)i, &bus[i]));
        TRY("a bus's init", sceNgsVoiceInit(bus[i], NULL, 0));
        TRY("a bus's play", sceNgsVoicePlay(bus[i]));
    }
    memset(&rd, 0, sizeof rd);
    rd.definition = sceNgsVoiceDefGetSimpleVoice();
    rd.voice_count = VOICES;
    rd.channels_per_voice = 1;
    rd.patches_per_output = 2;
    TRY("the voices' size", sceNgsRackGetRequiredMemorySize(sys, &rd, &sz));
    rb.data = memalign(256, sz);
    rb.size = sz;
    TRY("the voices", sceNgsRackInit(sys, &rb, &rd, &rack_voice));
    for (i = 0; i < VOICES; i++) {
        TRY("a voice", sceNgsRackGetVoiceHandle(rack_voice, (SceUInt32)i, &voice[i]));
        TRY("a voice's init", sceNgsVoiceInit(voice[i], NULL, 0));
        TRY("the EQ's bypass", sceNgsVoiceBypassModule(voice[i], SIMPLE_EQ, BYPASS));
        TRY("the pauser's bypass", sceNgsVoiceBypassModule(voice[i], SIMPLE_PAUSER, BYPASS));
        TRY("a filter's bypass", sceNgsVoiceBypassModule(voice[i], SIMPLE_FILTER1, BYPASS));
        TRY("a filter's bypass", sceNgsVoiceBypassModule(voice[i], SIMPLE_FILTER2, BYPASS));
        for (w = 0; w < 2; w++) {
            SceNgsPatchSetupInfo pi = { voice[i], 0, w, bus[(i / 24) * 2 + w], 0 };
            TRY("a patch", sceNgsPatchCreateRouting(&pi, &patch[i][w]));
            TRY("a patch's volume", sceNgsVoicePatchSetVolume(patch[i][w], 0, 0, 0.0f));
            TRY("a patch's volume", sceNgsVoicePatchSetVolume(patch[i][w], 0, 1, 0.0f));
        }
    }
    kh1_spu2_ngs = &ops;
    vlog("kh1-vita: sndngs: the voices on the audio DSP (SceNgs: %d voices, 4 busses, %d-frame grains); sndngs=0 "
         "for the ARM mix\n", VOICES, GRAIN);
    return 0;
}

/* the watchdog's window (main.c): what the DSP's side did since the last one */
void kh1_vita_ngs_report(void) {
    static u32 s0[KH1_NGS_STATS], us0, n0, e0;
    static u64 uc0, cc0;
    u32 *s = kh1_spu2_ngs_stats;
    if (!kh1_spu2_ngs && !update_n) return;
    vlog("kh1-vita: sndngs: %u grains (%u ms in the update, %u us a grain; CPU: %u ms the update's, %u ms the calls'), "
         "%u starts, %u stops, %u pitches, %u gains, "
         "%u blocks with flags 7, %u errors (last 0x%08x)%s\n",
         s[KH1_NGS_GRAINS] - s0[KH1_NGS_GRAINS], (update_us - us0) / 1000,
         update_n - n0 ? (update_us - us0) / (update_n - n0) : 0, (u32)((update_cpu - uc0) / 1000),
         (u32)((calls_cpu - cc0) / 1000), s[KH1_NGS_STARTS] - s0[KH1_NGS_STARTS],
         s[KH1_NGS_STOPS] - s0[KH1_NGS_STOPS], s[KH1_NGS_PITCHES] - s0[KH1_NGS_PITCHES],
         s[KH1_NGS_GAINS] - s0[KH1_NGS_GAINS], s[KH1_NGS_FLAG7] - s0[KH1_NGS_FLAG7], errs - e0, (unsigned)last_err,
         kh1_spu2_ngs ? "" : " (the ARM mix took over)");
    memcpy(s0, s, sizeof s0);
    us0 = update_us;
    uc0 = update_cpu;
    cc0 = calls_cpu;
    n0 = update_n;
    e0 = errs;
}
