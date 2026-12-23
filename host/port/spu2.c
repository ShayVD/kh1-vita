/* The SPU2 off the PS2 (docs/sound-spec.md "The IOP on the port"): libsd's calls from the user's
 * sound driver (host/port/iop.c) answered against a model of the SPU2's two cores, mixed to 48 kHz
 * stereo by kh1_spu2_mix.
 *
 *   - 2 MiB of sound RAM; sceSdVoiceTrans copies IOP RAM into it (or back) at once and raises the
 *     transfer interrupt the driver set;
 *   - 48 voices (24 a core): SPU ADPCM (16-byte blocks of 28 samples, the five filters, the loop
 *     start / end / repeat flags and ENDX), the pitch counter (0x1000 = 48 kHz), a 4-point cubic
 *     interpolation (the SPU2's own is a Gaussian table, not reproduced), the ADSR envelope (the
 *     PSX / PS2 rate and step rules, ENVX readable), fixed or sweeping volumes, VMIXL / VMIXR;
 *   - each core's voices summed and scaled by its master volume; core 0's output is core 1's
 *     external input (AVOL), as the PS2's DAC hears it;
 *   - reverb: the PSX / PS2 algorithm (same-side and cross reflections, four combs, two all-pass
 *     filters) at half rate, on the voices with VMIXEL / VMIXER, scaled by EVOL, with the preset of
 *     the mode sceSdSetEffectAttr picks.  The presets are libsd's own table, read at run time from
 *     the disc's LIBSD.IRX (kh1_spu2_find_presets); without it the reverb stays off.  The work area
 *     is the model's own buffer, not sound RAM (the driver keeps its waves out of it anyway).
 *
 *   - the noise generator (the PSX / PS2 one, a core's clock from sceSdSetCoreAttr SD_C_NOISE_CLK): a
 *     voice with its NON bit plays the core's noise in place of its wave, under its envelope;
 *
 * Not modelled: pitch modulation, the core sound-data input (sceSdBlockTrans:
 * the movie's PCM), the SPU2's IRQ address, the echo / delay modes' delay and feedback.  Not part of
 * the PS2 build. */
#include "common.h"
#include "iop.h"
#include "sndngs.h"
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#endif

int printf(const char *, ...);
void *memcpy(void *, const void *, unsigned int);
void *memset(void *, int, unsigned int);
void *memmove(void *, const void *, unsigned int);

#define SPU_RAM 0x200000

typedef struct {
    s32 counter;
    s32 step;
    u32 inc;
    u8 rate, dec, exp;
} Env;

enum { PH_OFF, PH_ATTACK, PH_DECAY, PH_SUSTAIN, PH_RELEASE };

typedef struct {
    u16 voll, volr, pitch, adsr1, adsr2;
    u32 ssa, lsa, nax; /* byte addresses in sound RAM */
    u8 lsa_written, lsa_manual;
    u8 phase, flags;
    s32 env;
    Env adsr;
    s32 vol[2];       /* the current volumes (fixed, or where a sweep has got to) */
    Env sweep[2];
    u32 counter;      /* pitch counter: 12 bits of fraction */
    s16 dec[28];      /* the block being played */
    int idx;          /* next sample in dec[] (28: decode the next block) */
    s32 hist1, hist2; /* ADPCM history */
    s16 s[4];         /* the last four samples, for the interpolation */
    u32 ngs_gen;      /* sndngs: the key on's number (ngs_keyons), 0 never keyed on */
    u32 ngs_t;        /* sndngs: the frame (ngs_mt) the key on came at */
    u32 start;        /* the SSA it was keyed on with (voice_streams: SSA may be the next clip's already) */
} Voice;

typedef struct {
    Voice v[24];
    u32 vmixl, vmixr, vmixel, vmixer, pmon, non, endx;
    u16 mmix, mvoll, mvolr, evoll, evolr, avoll, avolr, bvoll, bvolr;
    u32 esa, eea, irqa;
    u16 fx_on;
    s32 fx_mode, fx_delay, fx_feedback, fx_depth_l, fx_depth_r;
    u16 noise_clk;  /* SD_C_NOISE_CLK: bits 0-1 the step - 4, bits 2-5 the shift */
    u16 noise_lvl;
    s32 noise_timer;
} Core;

/* the reverb's work area (in samples, a power of two past the largest preset's reach) and its
 * half-rate state */
#define RV_SIZE 0x20000
typedef struct {
    s16 buf[RV_SIZE];
    u32 pos;
    s32 in[2], out[2], prev[2];
    int phase;
} Reverb;
static Reverb rv[2];
static u16 rv_preset[10][32];
static int rv_have;

static u8 spu_ram[SPU_RAM];
static Core core[2];
static u32 ngs_keyons; /* sndngs: key ons so far (never reset, so a voice's number is new after sceSdInit) */
static u32 ngs_mt;     /* sndngs: the frames the model has mixed */

/* 2026-11-09 (native-plan stage 8 step 2): the mix's NEON passes, config.txt sndneon= (host KH1_HOST_SNDNEON):
 * bit 0 the interpolation over the stretch's samples (wave_pass_lin), bit 1 the reverb of both cores in four lanes
 * (reverb_run4), bit 2 the master volumes four samples at a time (mix_tail).  2026-11-11 ("What is left"): bit 3 the
 * ADPCM decode in two parts (decode_block_split), bit 4 the envelope pass's division by a shift and its runs stored
 * four at a time (env_pass), bit 5 (with bit 1) the reverb's memory moved in blocks (reverb_run4b), bit 6 the noise
 * generator's stretches without a step at once (noise_run).  127 by default; 7 is 0.0.47's mix.  Each gives the same
 * samples as the plain C (sndneon=0, tests/host/snd_test.c).  On a build without NEON (the x86 host) the bits still pick the passes' C forms.
 * 2026-11-19 (#216): bit 7 skips the interpolation and the sums of a silent voice (its envelope 0 over the whole
 * stretch, or its volumes 0 on every side it is routed to, with no sweep): its wave still steps and decodes (the
 * pitch counter, the blocks' flags, ENDX, the ADPCM history), so its state and every output sample are the same.
 * Bit 8 sums a voice routed to at most one sum a side (dry only or wet only) into those two alone, not four with two
 * into a sink.  511 by default (bits 7 and 8 are not NEON: they live here so the sndneonab / sndneonb A/B and
 * snd_test's settings take them; 127 is the mix before them). */
int kh1_spu2_neon = 511;
/* how often each form ran (tests/host/snd_test.c prints them, so a setting's comparison says what it covered):
 * 0 the reverb in the C, 1 reverb_run4, 2 reverb_run4b, 3 decode_block, 4 decode_block_split, 5 wave_pass, 6 wave_pass_lin,
 * 7 the silent voice-stretches bit 7 skipped */
u32 kh1_spu2_calls[8];

/* 2026-11-19 (#216): the mix by pass, opt-in (config.txt sndprof=1, host KH1_HOST_SNDPROF=1): each pass timed with
 * kh1_spu2_clock_ns (the Vita's process clock in microseconds, so a pass of a few microseconds is timed by chance:
 * summed over a window the rounding averages out), and the voices counted.  It adds two clock reads a pass a voice
 * and two a decoded block (counted in KH1_SP_CLOCKS, so their cost can be taken out).  Off, each pass pays one test.
 * The times (kh1_spu2_prof_ns):                    the counts (kh1_spu2_prof_n): */
enum { KH1_SP_NOISE, KH1_SP_ENV, KH1_SP_WAVE, KH1_SP_DECODE, KH1_SP_SUMS, KH1_SP_REVERB, KH1_SP_MASTER, KH1_SP_T };
/*   the clears and the noise generator, the envelope pass, the wave pass (the decode inside it), the decode alone,
 *   the volumes and sums, the reverb, the master volumes */
enum { KH1_SP_STRETCHES, KH1_SP_VOICES, KH1_SP_ENV0, KH1_SP_VOL0, KH1_SP_ENDED, KH1_SP_BLOCKS, KH1_SP_SAMPLES, KH1_SP_CLOCKS,
       KH1_SP_N };
/*   stretches mixed, voice-stretches rendered, of them silent by the envelope (0 throughout), silent by the volumes,
 *   ended inside the stretch (release or a block end), ADPCM blocks decoded, voice samples rendered, clock reads */
int kh1_spu2_prof;
u64 (*kh1_spu2_clock_ns)(void);
u64 kh1_spu2_prof_ns[KH1_SP_T];
u32 kh1_spu2_prof_n[KH1_SP_N];
static __inline__ __attribute__((always_inline)) u64 prof_now(void) {
    kh1_spu2_prof_n[KH1_SP_CLOCKS]++;
    return kh1_spu2_clock_ns ? kh1_spu2_clock_ns() : 0;
}
#define PROF_BEGIN(t) u64 t = kh1_spu2_prof ? prof_now() : 0
#define PROF_END(t, k)                                                    \
    do {                                                                  \
        if (kh1_spu2_prof) {                                              \
            u64 e_ = prof_now();                                          \
            kh1_spu2_prof_ns[k] += e_ - (t);                              \
            (t) = e_;                                                     \
        }                                                                 \
    } while (0)

/* ---- envelopes ---- */

static void env_set(Env *e, int rate, int dec, int exp) {
    e->rate = (u8)rate;
    e->dec = (u8)dec;
    e->exp = (u8)exp;
    e->counter = 0;
    e->step = dec ? -8 + (rate & 3) : 7 - (rate & 3);
    e->inc = 0x8000;
    if (rate < 44) e->step *= 1 << (11 - (rate >> 2));
    else if (rate >= 48) e->inc >>= (rate >> 2) - 11;
}

static __inline__ __attribute__((always_inline)) s32 env_tick(Env *e, s32 level) {
    s32 step = e->step;
    u32 inc = e->inc;
    if (e->exp) {
        if (e->dec) step = (step * level) >> 15;
        else if (level >= 0x6000) {
            if (e->rate < 40) step >>= 2;
            else if (e->rate >= 44) inc >>= 2;
            else { step >>= 1; inc >>= 1; }
        }
    }
    e->counter += (s32)inc;
    if (!(e->counter & 0x8000)) return level;
    e->counter = 0;
    level += step;
    if (level < 0) level = 0;
    if (level > 0x7FFF) level = 0x7FFF;
    return level;
}

static void adsr_phase(Voice *v, int ph) {
    v->phase = (u8)ph;
    switch (ph) {
    case PH_ATTACK: env_set(&v->adsr, (v->adsr1 >> 8) & 0x7F, 0, v->adsr1 >> 15); break;
    case PH_DECAY: env_set(&v->adsr, ((v->adsr1 >> 4) & 0xF) << 2, 1, 1); break;
    case PH_SUSTAIN: env_set(&v->adsr, (v->adsr2 >> 6) & 0x7F, (v->adsr2 >> 14) & 1, v->adsr2 >> 15); break;
    case PH_RELEASE: env_set(&v->adsr, (v->adsr2 & 0x1F) << 2, 1, (v->adsr2 >> 5) & 1); break;
    }
}

static __inline__ __attribute__((always_inline)) void adsr_tick(Voice *v) {
    s32 sl;
    switch (v->phase) {
    case PH_ATTACK:
        v->env = env_tick(&v->adsr, v->env);
        if (v->env >= 0x7FFF) adsr_phase(v, PH_DECAY);
        break;
    case PH_DECAY:
        v->env = env_tick(&v->adsr, v->env);
        sl = ((v->adsr1 & 0xF) + 1) * 0x800;
        if (sl > 0x7FFF) sl = 0x7FFF;
        if (v->env <= sl) adsr_phase(v, PH_SUSTAIN);
        break;
    case PH_SUSTAIN:
        v->env = env_tick(&v->adsr, v->env);
        break;
    case PH_RELEASE:
        v->env = env_tick(&v->adsr, v->env);
        if (v->env == 0) v->phase = PH_OFF;
        break;
    }
}

/* a volume register: bit 15 clear, a fixed 15-bit value; set, a sweep (bit 14 exponential, 13
 * decreasing, 12 negative phase, 6-0 the rate) */
static void vol_set(Voice *v, int side, u16 reg) {
    if (!(reg & 0x8000)) {
        v->vol[side] = (s16)(reg << 1);
        return;
    }
    env_set(&v->sweep[side], reg & 0x7F, (reg >> 13) & 1, (reg >> 14) & 1);
}

static __inline__ __attribute__((always_inline)) void vol_tick(Voice *v, int side, u16 reg) {
    s32 lv;
    if (!(reg & 0x8000)) return;
    lv = v->vol[side] < 0 ? -v->vol[side] : v->vol[side];
    lv = env_tick(&v->sweep[side], lv);
    v->vol[side] = (reg & 0x1000) ? -lv : lv;
}

/* ---- ADPCM ---- */

static const s32 adpcm_f0[5] = { 0, 60, 115, 98, 122 };
static const s32 adpcm_f1[5] = { 0, 0, -52, -55, -60 };

static void decode_block_split(Voice *v);
static void decode_block_form(Voice *v, int c, int n);
static void decode_block(Voice *v, int c, int n) {
    if (kh1_spu2_prof) { /* sndprof=1: the decode's own time and count */
        u64 t = prof_now();
        decode_block_form(v, c, n);
        kh1_spu2_prof_ns[KH1_SP_DECODE] += prof_now() - t;
        kh1_spu2_prof_n[KH1_SP_BLOCKS]++;
        return;
    }
    decode_block_form(v, c, n);
}
static void decode_block_form(Voice *v, int c, int n) {
    if (kh1_spu2_neon & 8) {
        kh1_spu2_calls[4]++;
        decode_block_split(v);
        return;
    }
    kh1_spu2_calls[3]++;
    {
    const u8 *b = spu_ram + (v->nax & (SPU_RAM - 16) & ~15u);
    int shift = b[0] & 15, filt = (b[0] >> 4) & 7, i;
    s32 f0, f1, h1 = v->hist1, h2 = v->hist2;
    s16 *d = v->dec;
    if (shift > 12) shift = 9;
    if (filt > 4) filt = 4;
    f0 = adpcm_f0[filt];
    f1 = adpcm_f1[filt];
    v->flags = b[1];
    if ((v->flags & 4) && !v->lsa_manual) v->lsa = v->nax & ~15u;
    /* the history in locals (the stores into dec[] would make the compiler reload it from the voice) */
    for (i = 0; i < 28; i += 2) {
        u32 by = b[2 + i / 2];
        s32 s = ((s32)(s16)(by << 12)) >> shift;
        s += (h1 * f0 + h2 * f1 + 32) >> 6;
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;
        h2 = h1;
        h1 = s;
        d[i] = (s16)s;
        s = ((s32)(s16)((by >> 4) << 12)) >> shift;
        s += (h1 * f0 + h2 * f1 + 32) >> 6;
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;
        h2 = h1;
        h1 = s;
        d[i + 1] = (s16)s;
    }
    v->hist1 = h1;
    v->hist2 = h2;
    }
    (void)c;
    (void)n;
}

/* 2026-11-11 (sndneon= bit 3): the same block decode in two parts.  The nibbles' shifted values do not depend on the
 * history, so they are made first (sixteen at a time in NEON: each nibble to the top of a halfword, then the block's
 * shift right, arithmetic, as the C's (s16)(n << 12) >> shift); then the filter runs sample by sample on them, its
 * clamp a saturate.  Filter 0 adds nothing (its products are 0 and (0 + 32) >> 6 is 0) and its values are in range,
 * so its block is the values themselves. */
static void decode_block_split(Voice *v) {
    const u8 *b = spu_ram + (v->nax & (SPU_RAM - 16) & ~15u);
    int shift = b[0] & 15, filt = (b[0] >> 4) & 7, i;
    s32 f0, f1, h1 = v->hist1, h2 = v->hist2;
    s16 *d = v->dec;
    s16 pre[32] __attribute__((aligned(16))); /* pre[4 + i]: sample i's nibble, shifted (0-3: the header's bytes) */
    if (shift > 12) shift = 9;
    if (filt > 4) filt = 4;
    f0 = adpcm_f0[filt];
    f1 = adpcm_f1[filt];
    v->flags = b[1];
    if ((v->flags & 4) && !v->lsa_manual) v->lsa = v->nax & ~15u;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    {
        uint8x16_t by = vld1q_u8(b);
        int16x8_t sh = vdupq_n_s16((s16)-shift);
        /* low nibble n to n << 12 (the byte << 12, its high nibble then gone past bit 15), high nibble to n << 12 */
        int16x8_t lo0 = vreinterpretq_s16_u16(vshlq_n_u16(vmovl_u8(vget_low_u8(by)), 12));
        int16x8_t lo1 = vreinterpretq_s16_u16(vshlq_n_u16(vmovl_u8(vget_high_u8(by)), 12));
        int16x8_t hi0 = vreinterpretq_s16_u16(vshlq_n_u16(vandq_u16(vmovl_u8(vget_low_u8(by)), vdupq_n_u16(0xF0)), 8));
        int16x8_t hi1 = vreinterpretq_s16_u16(vshlq_n_u16(vandq_u16(vmovl_u8(vget_high_u8(by)), vdupq_n_u16(0xF0)), 8));
        int16x8x2_t z0 = vzipq_s16(vshlq_s16(lo0, sh), vshlq_s16(hi0, sh));
        int16x8x2_t z1 = vzipq_s16(vshlq_s16(lo1, sh), vshlq_s16(hi1, sh));
        vst1q_s16(pre, z0.val[0]);
        vst1q_s16(pre + 8, z0.val[1]);
        vst1q_s16(pre + 16, z1.val[0]);
        vst1q_s16(pre + 24, z1.val[1]);
    }
#else
    for (i = 0; i < 28; i += 2) {
        u32 by = b[2 + i / 2];
        pre[4 + i] = (s16)(((s32)(s16)(by << 12)) >> shift);
        pre[4 + i + 1] = (s16)(((s32)(s16)((by >> 4) << 12)) >> shift);
    }
#endif
    if (!filt) {
        memcpy(d, pre + 4, 56);
        v->hist1 = pre[31];
        v->hist2 = pre[30];
        return;
    }
    for (i = 0; i < 28; i++) {
        s32 x = pre[4 + i] + ((h1 * f0 + h2 * f1 + 32) >> 6);
#if defined(__ARM_ARCH) && __ARM_ARCH >= 6 && !defined(__aarch64__)
        __asm__("ssat %0, #16, %1" : "=r"(x) : "r"(x));
#else
        x = x > 32767 ? 32767 : x < -32768 ? -32768 : x;
#endif
        h2 = h1;
        h1 = x;
        d[i] = (s16)x;
    }
    v->hist1 = h1;
    v->hist2 = h2;
}

/* the block just played has ended: follow its flags */
static void block_end(Voice *v, int c, int n) {
    if (v->flags & 1) {
        core[c].endx |= 1u << n;
        v->nax = v->lsa;
        if (!(v->flags & 2)) {
            v->phase = PH_RELEASE;
            v->env = 0;
            v->phase = PH_OFF;
        }
    } else {
        v->nax = (v->nax + 16) & (SPU_RAM - 1);
    }
}

static s16 next_sample(Voice *v, int c, int n) {
    if (v->idx >= 28) {
        if (v->idx != 99) block_end(v, c, n);
        decode_block(v, c, n);
        v->idx = 0;
    }
    return v->dec[v->idx++];
}

static void key_on(int c, int n) {
    Voice *v = &core[c].v[n];
    v->lsa_manual = v->lsa_written;
    v->lsa_written = 0;
    v->nax = v->start = v->ssa & ~15u;
    v->idx = 99; /* decode from SSA without a block end first */
    v->counter = 0;
    v->hist1 = v->hist2 = 0;
    v->s[0] = v->s[1] = v->s[2] = v->s[3] = 0;
    v->env = 0;
    adsr_phase(v, PH_ATTACK);
    core[c].endx &= ~(1u << n);
    v->ngs_gen = ++ngs_keyons;
    v->ngs_t = ngs_mt;
}

/* 2026-12-22 (#469, docs/voice-streams.md): a voice the driver streams from the EE: a ring in sound RAM it refills while
 * the voice plays, the first pass starting past the clip's VAG header (SSA = the ring + 0x30, LSA the ring's start, set
 * by the driver).  No bank sample is rewritten under a voice; the few whose loop is also below their start are only
 * treated with the same care */
static int voice_streams(const Voice *v) { return v->lsa_manual && v->lsa < v->start; }

static void key_off(int c, int n) {
    Voice *v = &core[c].v[n];
    if (v->phase != PH_OFF) adsr_phase(v, PH_RELEASE);
}

/* ---- mixing ---- */

/* Catmull-Rom between s[1] and s[2] at 256 steps (the pitch counter's top 8 fraction bits): four
 * 15-bit weights a step, made once (kh1_spu2_reset).  The console's own filter is Gaussian. */
static s32 interp_w[256][4];

static s32 round15(double x) { x *= 32768.0; return x >= 0 ? (s32)(x + 0.5) : -(s32)(0.5 - x); }

static void interp_init(void) {
    int i;
    for (i = 0; i < 256; i++) {
        double t = i / 256.0, t2 = t * t, t3 = t2 * t;
        interp_w[i][0] = round15((-t3 + 2 * t2 - t) * 0.5);
        interp_w[i][1] = round15((3 * t3 - 5 * t2 + 2) * 0.5);
        interp_w[i][2] = round15((-3 * t3 + 4 * t2 + t) * 0.5);
        interp_w[i][3] = round15((t3 - t2) * 0.5);
    }
}

static __inline__ __attribute__((always_inline)) s32 cubic(const s16 *s, u32 frac) {
    const s32 *w = interp_w[frac >> 4];
    s32 r = (s[0] * w[0] + s[1] * w[1] + s[2] * w[2] + s[3] * w[3]) >> 15;
    return r > 32767 ? 32767 : r < -32768 ? -32768 : r;
}

/* one 48 kHz sample of one voice, before its volumes: 0 for a voice that is off.  nz: the core's
 * noise for this sample when the voice's NON bit is set (the wave still plays on underneath, for its
 * loop and end flags) */
static __inline__ __attribute__((always_inline)) s32 voice_sample(Voice *v, int c, int n, const s16 *nz) {
    s32 out;
    u32 step;
    if (v->phase == PH_OFF) return 0;
    out = nz ? *nz : cubic(v->s, v->counter & 0xFFF);
    out = (out * v->env) >> 15;
    step = v->pitch > 0x3FFF ? 0x3FFF : v->pitch;
    v->counter += step;
    while (v->counter >= 0x1000) {
        v->counter -= 0x1000;
        v->s[0] = v->s[1];
        v->s[1] = v->s[2];
        v->s[2] = v->s[3];
        v->s[3] = next_sample(v, c, n);
        if (v->phase == PH_OFF) break;
    }
    adsr_tick(v);
    return out;
}

static s32 clamp16(s32 x) { return x > 32767 ? 32767 : x < -32768 ? -32768 : x; }

/* ---- reverb ---- */

/* libsd's presets (10 modes of 32 halfwords, 0x44 bytes apart, mode 1 "room" first after "off")
 * found in the user's LIBSD.IRX by the room preset's first three registers */
int kh1_spu2_find_presets(const u8 *irx, u32 size) {
    u32 i, m, k;
    kh1_iop_rec('S', 0, 0, 0, 0, irx, size); /* the sound recording (iop.c) */
    for (i = 0x44; i + 9 * 0x44 + 64 <= size; i += 2) {
        if (irx[i] != 0x7D || irx[i + 1] || irx[i + 2] != 0x5B || irx[i + 3] || irx[i + 4] != 0x80 || irx[i + 5] != 0x6D)
            continue;
        for (m = 0; m < 10; m++)
            for (k = 0; k < 32; k++) {
                const u8 *p = irx + i + ((int)m - 1) * 0x44 + 2 * k; /* m 0 ("off") is the 0x44 before the room preset */
                rv_preset[m][k] = (u16)(p[0] | p[1] << 8);
            }
        rv_have = 1;
        return 0;
    }
    return -1;
}

#define RV(r, off) ((r)->buf[((r)->pos + (u32)(off)) & (RV_SIZE - 1)])
#define VR(i) ((s32)(s16)p[i])
#define MR(i) ((u32)p[i] * 4) /* an address register: 8-byte units, 4 samples */

/* one half-rate step of a core's reverb on its wet input; returns the output pair in r->out */
static void reverb_step(Reverb *r, const u16 *p, s32 evl, s32 evr) {
    /* the buffer and position in locals (RV through r reloads them after every store) */
    s16 *__restrict__ rb = r->buf;
    u32 rpos = r->pos;
#undef RV
#define RV(r, off) (rb[(rpos + (u32)(off)) & (RV_SIZE - 1)])
    s32 lin = (VR(30) * r->in[0]) >> 15, rin = (VR(31) * r->in[1]) >> 15;
    s32 viir = VR(2), vwall = VR(7), vapf1 = VR(8), vapf2 = VR(9), l, rr, t;
    /* same side, then cross reflections */
    t = (lin + ((RV(r, MR(16)) * vwall) >> 15) - RV(r, MR(10) - 1)) * viir >> 15;
    RV(r, MR(10)) = (s16)clamp16(t + RV(r, MR(10) - 1));
    t = (rin + ((RV(r, MR(17)) * vwall) >> 15) - RV(r, MR(11) - 1)) * viir >> 15;
    RV(r, MR(11)) = (s16)clamp16(t + RV(r, MR(11) - 1));
    t = (lin + ((RV(r, MR(25)) * vwall) >> 15) - RV(r, MR(18) - 1)) * viir >> 15;
    RV(r, MR(18)) = (s16)clamp16(t + RV(r, MR(18) - 1));
    t = (rin + ((RV(r, MR(24)) * vwall) >> 15) - RV(r, MR(19) - 1)) * viir >> 15;
    RV(r, MR(19)) = (s16)clamp16(t + RV(r, MR(19) - 1));
    /* the combs */
    l = (VR(3) * RV(r, MR(12)) + VR(4) * RV(r, MR(14)) + VR(5) * RV(r, MR(20)) + VR(6) * RV(r, MR(22))) >> 15;
    rr = (VR(3) * RV(r, MR(13)) + VR(4) * RV(r, MR(15)) + VR(5) * RV(r, MR(21)) + VR(6) * RV(r, MR(23))) >> 15;
    /* the two all-pass filters */
    l = clamp16(l - ((vapf1 * RV(r, MR(26) - MR(0))) >> 15));
    t = RV(r, MR(26) - MR(0));
    RV(r, MR(26)) = (s16)l;
    l = clamp16(((l * vapf1) >> 15) + t);
    rr = clamp16(rr - ((vapf1 * RV(r, MR(27) - MR(0))) >> 15));
    t = RV(r, MR(27) - MR(0));
    RV(r, MR(27)) = (s16)rr;
    rr = clamp16(((rr * vapf1) >> 15) + t);
    l = clamp16(l - ((vapf2 * RV(r, MR(28) - MR(1))) >> 15));
    t = RV(r, MR(28) - MR(1));
    RV(r, MR(28)) = (s16)l;
    l = clamp16(((l * vapf2) >> 15) + t);
    rr = clamp16(rr - ((vapf2 * RV(r, MR(29) - MR(1))) >> 15));
    t = RV(r, MR(29) - MR(1));
    RV(r, MR(29)) = (s16)rr;
    rr = clamp16(((rr * vapf2) >> 15) + t);
    r->prev[0] = r->out[0];
    r->prev[1] = r->out[1];
    r->out[0] = (l * evl) >> 15;
    r->out[1] = (rr * evr) >> 15;
    r->pos = (rpos + 1) & (RV_SIZE - 1);
#undef RV
#define RV(r, off) ((r)->buf[((r)->pos + (u32)(off)) & (RV_SIZE - 1)])
}

/* a core's wet pair at 48 kHz: steps at every other sample on the two inputs' average, the output
 * between the last two steps' */
static void reverb(int c, const s32 *wet, s32 *dry) {
    Core *k = &core[c];
    Reverb *r = &rv[c];
    if (!rv_have || !k->fx_on || k->fx_mode <= 0 || k->fx_mode > 9) return;
    r->in[0] += wet[0];
    r->in[1] += wet[1];
    if (r->phase ^= 1) {
        dry[0] += (r->prev[0] + r->out[0]) >> 1;
        dry[1] += (r->prev[1] + r->out[1]) >> 1;
        return;
    }
    r->in[0] = clamp16(r->in[0] >> 1);
    r->in[1] = clamp16(r->in[1] >> 1);
    reverb_step(r, rv_preset[k->fx_mode], (s16)k->evoll, (s16)k->evolr);
    r->in[0] = r->in[1] = 0;
    dry[0] += r->out[0];
    dry[1] += r->out[1];
}

static s32 mvol(u16 reg) { return reg & 0x8000 ? 0x7FFF : (s16)(reg << 1); }

/* the mix runs voice by voice over a stretch of samples (the driver's ticks fall between calls, so no
 * register changes inside one), into these sums per core and side; then the reverb and the master
 * volumes sample by sample.  The sums are the same as a sample-by-sample loop's. */
#define MIX_MAX 256
static int sd_deferred;
static void publish_env(void);
static s32 mix_dry[2][2][MIX_MAX], mix_wet[2][2][MIX_MAX];
static s16 mix_noise[2][MIX_MAX];

/* the core's noise generator over a stretch (psx-spx "SPU Noise Generator"; it runs whether or not a
 * voice listens, as the hardware's does) */
static void noise_run(Core *k, s16 *out, int frames, int wanted) {
    s32 step = (k->noise_clk & 3) + 4, reload = 0x20000 >> ((k->noise_clk >> 2) & 15);
    u32 lvl = k->noise_lvl;
    s32 t = k->noise_timer;
    int i;
    /* 2026-11-11 (sndneon= bit 6): a stretch in which the timer does not run out holds one level (each sample the
     * same t -= step, no reload): the timer moved at once, the level written only when a voice plays the noise */
    if ((kh1_spu2_neon & 64) && t - step * frames >= 0) {
        k->noise_timer = t - step * frames;
        if (wanted)
            for (i = 0; i < frames; i++) out[i] = (s16)lvl;
        return;
    }
    for (i = 0; i < frames; i++) {
        t -= step;
        if (t < 0) {
            lvl = ((lvl << 1) | (((lvl >> 15) ^ (lvl >> 12) ^ (lvl >> 11) ^ (lvl >> 10) ^ 1) & 1)) & 0xFFFF;
            t += reload;
            if (t < 0) t += reload;
        }
        out[i] = (s16)lvl;
    }
    k->noise_lvl = (u16)lvl;
    k->noise_timer = t;
}

/* The voice's mix over a stretch in three passes (2026-10-31, docs/sound-spec.md "The mix in passes"),
 * the same numbers as voice_sample()'s sample-by-sample loop (kept below for KH1_SPU2_SLOWMIX):
 *   1. the envelope: env_at[i], the ENVX sample i is scaled by; it changes only when the envelope's
 *      counter overflows, so the samples between are filled in one go.  It stops where the release
 *      reaches 0 (the voice's last sample is the one whose tick turned it off);
 *   2. the wave: the interpolated samples (or the noise) up to there, the pitch counter, the ADPCM
 *      blocks and their end flags, with the voice's state in locals; a block end that stops the voice
 *      stops it here (env 0, off) as block_end() does;
 *   3. the volumes and the sums: with no sweep the volumes are constants, and the four sums are
 *      straight loops (NEON on the Vita). */
static __inline__ __attribute__((always_inline)) u32 env_inc(const Env *e, s32 level) {
    u32 inc = e->inc;
    if (e->exp && !e->dec && level >= 0x6000) {
        if (e->rate < 40) ;
        else if (e->rate >= 44) inc >>= 2;
        else inc >>= 1;
    }
    return inc;
}

/* pass 1: how many samples the voice plays (frames, or fewer if the envelope ends) */
static int env_pass(Voice *__restrict__ v, int frames, s32 *__restrict__ env_at, s32 *__restrict__ any) {
    int i = 0;
    s32 seen = 0; /* the levels written, or'd: 0 when the voice is silent throughout (2026-11-19, #216) */
    while (i < frames) {
        int ph = v->phase, m;
        u32 inc;
        if (ph == PH_OFF) break;
        seen |= v->env;
        env_at[i++] = v->env;
        adsr_tick(v);
        if (v->phase != ph || v->phase == PH_OFF) continue;
        /* the same phase, its condition false at this level: the ticks until the next overflow change
         * nothing but the counter */
        inc = env_inc(&v->adsr, v->env);
        if (!inc) m = frames - i;
        else if (kh1_spu2_neon & 16) /* 2026-11-11 (bit 4): inc is a power of two (env_set, env_inc), the A9 has no divide */
            m = (int)((0x8000u - (u32)v->adsr.counter + inc - 1) >> __builtin_ctz(inc)) - 1;
        else m = (int)((0x8000u - (u32)v->adsr.counter + inc - 1) / inc) - 1;
        if (m > frames - i) m = frames - i;
        if (m > 0) {
            s32 e = v->env;
            int j = 0;
            seen |= e;
            v->adsr.counter += (s32)(inc * (u32)m);
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
            if (kh1_spu2_neon & 16) { /* 2026-11-11 (bit 4): the run of one level four at a time */
                int32x4_t q = vdupq_n_s32(e);
                for (; j + 4 <= m; j += 4) vst1q_s32(env_at + i + j, q);
            }
#endif
            for (; j < m; j++) env_at[i + j] = e;
            i += m;
        }
    }
    *any = seen;
    return i;
}

/* pass 2: the wave; returns the samples played (fewer than cnt if a block end stopped the voice) */
static int wave_pass(Voice *__restrict__ v, int c, int n, int cnt, const s16 *__restrict__ nz, s32 *__restrict__ raw) {
    u32 counter = v->counter, step = v->pitch > 0x3FFF ? 0x3FFF : v->pitch;
    s16 s0 = v->s[0], s1 = v->s[1], s2 = v->s[2], s3 = v->s[3];
    int idx = v->idx, i, off = 0;
    for (i = 0; i < cnt; i++) {
        if (!raw) ;
        else if (nz) raw[i] = nz[i];
        else {
            const s32 *w = interp_w[(counter & 0xFFF) >> 4];
            s32 r = (s0 * w[0] + s1 * w[1] + s2 * w[2] + s3 * w[3]) >> 15;
            raw[i] = r > 32767 ? 32767 : r < -32768 ? -32768 : r;
        }
        counter += step;
        while (counter >= 0x1000) {
            counter -= 0x1000;
            s0 = s1;
            s1 = s2;
            s2 = s3;
            if (idx >= 28) {
                if (idx != 99) {
                    block_end(v, c, n);
                    if (v->phase == PH_OFF) off = 1;
                }
                decode_block(v, c, n);
                idx = 0;
            }
            s3 = v->dec[idx++];
            if (off) break;
        }
        if (off) { i++; break; }
    }
    v->counter = counter;
    v->s[0] = s0;
    v->s[1] = s1;
    v->s[2] = s2;
    v->s[3] = s3;
    v->idx = idx;
    return i;
}

/* 2026-11-09 (native-plan stage 8 step 2, sndneon= bit 0): pass 2 in two parts, the same numbers and the same
 * side effects as wave_pass().
 *   a. the samples the stretch steps into, in order, into lin[]: lin[0..3] the four the voice holds, then each one the
 *      pitch counter takes (the ADPCM blocks, their end flags and a stop handled at the same points as wave_pass);
 *   b. the interpolation over lin[]: sample i is at counter0 + i * step, so its four inputs are lin[that >> 12 ...]
 *      and its weights interp_w[(that & 0xFFF) >> 4].  On the Vita four samples at a time in NEON: the products and
 *      their sum in 32 bits wrap as the C's do, and the clamp is the saturating narrow. */
#define LIN_MAX (4 + ((0xFFF + 0x3FFF * MIX_MAX) >> 12) + 8)
static int wave_pass_lin(Voice *__restrict__ v, int c, int n, int cnt, const s16 *__restrict__ nz, s32 *__restrict__ raw) {
    static s16 lin[LIN_MAX] __attribute__((aligned(16)));
    u32 counter = v->counter, step = v->pitch > 0x3FFF ? 0x3FFF : v->pitch;
    u32 need = (counter + step * (u32)cnt) >> 12, j, took;
    int idx = v->idx, i, off = 0;
    lin[0] = v->s[0];
    lin[1] = v->s[1];
    lin[2] = v->s[2];
    lin[3] = v->s[3];
    for (j = 0; j < need;) {
        u32 k;
        if (idx >= 28) {
            if (idx != 99) {
                block_end(v, c, n);
                if (v->phase == PH_OFF) off = 1;
            }
            decode_block(v, c, n);
            idx = 0;
            if (off) { /* the block's first sample is the last one the voice takes */
                lin[4 + j++] = v->dec[idx++];
                break;
            }
        }
        k = 28 - (u32)idx;
        if (k > need - j) k = need - j;
        memcpy(lin + 4 + j, v->dec + idx, 2 * k);
        idx += (int)k;
        j += k;
    }
    if (off) {
        /* the sample that stopped the voice was the jth: the output whose step took it is the last played */
        took = j;
        cnt = (int)((((took << 12) - counter) + step - 1) / step);
        counter = counter + step * (u32)cnt - (took << 12);
    } else {
        took = need;
        counter = (counter + step * (u32)cnt) & 0xFFF;
    }
    if (!raw) {
        /* a silent voice (sndneon= bit 7): the samples it stepped through, nothing interpolated */
    } else if (nz) {
        for (i = 0; i < cnt; i++) raw[i] = nz[i];
    } else {
        u32 at = v->counter;
        i = 0;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
        for (; i + 4 <= cnt; i += 4) {
            u32 a0 = at, a1 = at + step, a2 = a1 + step, a3 = a2 + step;
            int32x4_t m0 = vmulq_s32(vmovl_s16(vld1_s16(lin + (a0 >> 12))), vld1q_s32(interp_w[(a0 & 0xFFF) >> 4]));
            int32x4_t m1 = vmulq_s32(vmovl_s16(vld1_s16(lin + (a1 >> 12))), vld1q_s32(interp_w[(a1 & 0xFFF) >> 4]));
            int32x4_t m2 = vmulq_s32(vmovl_s16(vld1_s16(lin + (a2 >> 12))), vld1q_s32(interp_w[(a2 & 0xFFF) >> 4]));
            int32x4_t m3 = vmulq_s32(vmovl_s16(vld1_s16(lin + (a3 >> 12))), vld1q_s32(interp_w[(a3 & 0xFFF) >> 4]));
            int32x2_t s01 = vpadd_s32(vpadd_s32(vget_low_s32(m0), vget_high_s32(m0)), vpadd_s32(vget_low_s32(m1), vget_high_s32(m1)));
            int32x2_t s23 = vpadd_s32(vpadd_s32(vget_low_s32(m2), vget_high_s32(m2)), vpadd_s32(vget_low_s32(m3), vget_high_s32(m3)));
            vst1q_s32(raw + i, vmovl_s16(vqmovn_s32(vshrq_n_s32(vcombine_s32(s01, s23), 15))));
            at = a3 + step;
        }
#endif
        for (; i < cnt; i++, at += step) {
            const s16 *s = lin + (at >> 12);
            const s32 *w = interp_w[(at & 0xFFF) >> 4];
            s32 r = (s[0] * w[0] + s[1] * w[1] + s[2] * w[2] + s[3] * w[3]) >> 15;
            raw[i] = r > 32767 ? 32767 : r < -32768 ? -32768 : r;
        }
    }
    v->counter = counter;
    v->s[0] = lin[took];
    v->s[1] = lin[took + 1];
    v->s[2] = lin[took + 2];
    v->s[3] = lin[took + 3];
    v->idx = idx;
    return cnt;
}

static __inline__ __attribute__((always_inline)) void voice_sums(Voice *__restrict__ v, int cnt, int sweep_l, int sweep_r,
                                                                  int ml, int mr, int mel, int mer, const s32 *__restrict__ raw,
                                                                  const s32 *__restrict__ env_at, s32 (*__restrict__ dry)[MIX_MAX],
                                                                  s32 (*__restrict__ wet)[MIX_MAX]);
static void voice_render(Voice *__restrict__ v, int c, int n, int frames, s32 (*__restrict__ dry)[MIX_MAX], s32 (*__restrict__ wet)[MIX_MAX]) {
    static s32 env_at[MIX_MAX] __attribute__((aligned(16))), raw[MIX_MAX] __attribute__((aligned(16)));
    const Core *k = &core[c];
    u32 bit = 1u << n;
    int ml = (k->vmixl & bit) != 0, mr = (k->vmixr & bit) != 0, mel = (k->vmixel & bit) != 0, mer = (k->vmixer & bit) != 0;
    int sweep_l = v->voll & 0x8000, sweep_r = v->volr & 0x8000, i, cnt, ph = v->phase;
    const s16 *nz = (k->non & bit) ? mix_noise[c] : 0;
    s32 seen;
    int env0, vol0, quiet;
    PROF_BEGIN(t);
    cnt = env_pass(v, frames, env_at, &seen);
    PROF_END(t, KH1_SP_ENV);
    if (!cnt) return;
    /* 2026-11-19 (#216): silent throughout the stretch, by its envelope (every level 0) or its volumes (0 on each side
     * it is routed to, no sweep): every sum it would add is (x * 0) >> 15 = 0 */
    env0 = seen == 0;
    vol0 = !sweep_l && !sweep_r && (!v->vol[0] || !(ml | mel)) && (!v->vol[1] || !(mr | mer));
    quiet = (kh1_spu2_neon & 128) && (env0 || vol0);
    if (kh1_spu2_prof) {
        kh1_spu2_prof_n[KH1_SP_VOICES]++;
        kh1_spu2_prof_n[KH1_SP_SAMPLES] += (u32)cnt;
        if (env0) kh1_spu2_prof_n[KH1_SP_ENV0]++;
        else if (vol0) kh1_spu2_prof_n[KH1_SP_VOL0]++;
    }
    /* pass 2 reads the phase only for a block end's stop: give it the phase the voice had */
    {
        int ph_env = v->phase;
        s32 e_env = v->env;
        int got;
        v->phase = (u8)ph;
        kh1_spu2_calls[5 + (kh1_spu2_neon & 1)]++;
        /* a quiet voice's wave still steps (its blocks, flags, ENDX and history), with nothing interpolated */
        got = (kh1_spu2_neon & 1) ? wave_pass_lin(v, c, n, cnt, nz, quiet ? 0 : raw)
                                  : wave_pass(v, c, n, cnt, nz, quiet ? 0 : raw);
        if (got < cnt || v->phase == PH_OFF) {
            cnt = got;          /* stopped by a block end: env 0, off (block_end) */
            v->env = 0;
            v->phase = PH_OFF;
        } else {
            v->phase = (u8)ph_env;
            v->env = e_env;
        }
    }
    PROF_END(t, KH1_SP_WAVE);
    if (kh1_spu2_prof && v->phase == PH_OFF) kh1_spu2_prof_n[KH1_SP_ENDED]++;
    if (quiet) {
        kh1_spu2_calls[7]++;
        /* the sweeps still move, a tick a sample (an envelope-silent voice can have them) */
        for (i = 0; i < cnt; i++) {
            if (sweep_l) vol_tick(v, 0, v->voll);
            if (sweep_r) vol_tick(v, 1, v->volr);
        }
        PROF_END(t, KH1_SP_SUMS);
        return;
    }
    voice_sums(v, cnt, sweep_l, sweep_r, ml, mr, mel, mer, raw, env_at, dry, wet);
    PROF_END(t, KH1_SP_SUMS);
}

/* pass 3: the volumes and the sums */
static __inline__ __attribute__((always_inline)) void voice_sums(Voice *__restrict__ v, int cnt, int sweep_l, int sweep_r,
                                                                  int ml, int mr, int mel, int mer, const s32 *__restrict__ raw,
                                                                  const s32 *__restrict__ env_at, s32 (*__restrict__ dry)[MIX_MAX],
                                                                  s32 (*__restrict__ wet)[MIX_MAX]) {
    int i;
    if (sweep_l || sweep_r) {
        for (i = 0; i < cnt; i++) {
            s32 s = (raw[i] * env_at[i]) >> 15, l, r;
            if (sweep_l) vol_tick(v, 0, v->voll);
            if (sweep_r) vol_tick(v, 1, v->volr);
            l = (s * v->vol[0]) >> 15;
            r = (s * v->vol[1]) >> 15;
            if (ml) dry[0][i] += l;
            if (mr) dry[1][i] += r;
            if (mel) wet[0][i] += l;
            if (mer) wet[1][i] += r;
        }
        return;
    }
    if ((kh1_spu2_neon & 256) && !(ml && mel) && !(mr && mer)) {
        /* 2026-11-19 (#216, sndneon= bit 8): at most one sum a side (dry only, a quarter of the dj fight's voices, or
         * wet only): two stores a sample, not four with two into the sink.  The same additions in the same order */
        static s32 sink2[MIX_MAX] __attribute__((aligned(16)));
        s32 vl = v->vol[0], vr = v->vol[1];
        s32 *a0 = ml ? dry[0] : mel ? wet[0] : sink2, *a1 = mr ? dry[1] : mer ? wet[1] : sink2;
        i = 0;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
        {
            int32x4_t qvl = vdupq_n_s32(vl), qvr = vdupq_n_s32(vr);
            for (; i + 4 <= cnt; i += 4) {
                int32x4_t s = vshrq_n_s32(vmulq_s32(vld1q_s32(raw + i), vld1q_s32(env_at + i)), 15);
                vst1q_s32(a0 + i, vaddq_s32(vld1q_s32(a0 + i), vshrq_n_s32(vmulq_s32(s, qvl), 15)));
                vst1q_s32(a1 + i, vaddq_s32(vld1q_s32(a1 + i), vshrq_n_s32(vmulq_s32(s, qvr), 15)));
            }
        }
#endif
        for (; i < cnt; i++) {
            s32 s = (raw[i] * env_at[i]) >> 15;
            a0[i] += (s * vl) >> 15;
            a1[i] += (s * vr) >> 15;
        }
        return;
    }
    {
        /* a sum the voice is not routed to goes to a sink (adding 0 to it would be the same) */
        static s32 sink[MIX_MAX] __attribute__((aligned(16)));
        s32 vl = v->vol[0], vr = v->vol[1];
        s32 *d0 = ml ? dry[0] : sink, *d1 = mr ? dry[1] : sink, *w0 = mel ? wet[0] : sink, *w1 = mer ? wet[1] : sink;
        i = 0;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
        {
            int32x4_t qvl = vdupq_n_s32(vl), qvr = vdupq_n_s32(vr);
            for (; i + 4 <= cnt; i += 4) {
                int32x4_t s = vshrq_n_s32(vmulq_s32(vld1q_s32(raw + i), vld1q_s32(env_at + i)), 15);
                int32x4_t l = vshrq_n_s32(vmulq_s32(s, qvl), 15), r = vshrq_n_s32(vmulq_s32(s, qvr), 15);
                vst1q_s32(d0 + i, vaddq_s32(vld1q_s32(d0 + i), l));
                vst1q_s32(w0 + i, vaddq_s32(vld1q_s32(w0 + i), l));
                vst1q_s32(d1 + i, vaddq_s32(vld1q_s32(d1 + i), r));
                vst1q_s32(w1 + i, vaddq_s32(vld1q_s32(w1 + i), r));
            }
        }
#endif
        for (; i < cnt; i++) {
            s32 s = (raw[i] * env_at[i]) >> 15, l = (s * vl) >> 15, r = (s * vr) >> 15;
            d0[i] += l;
            w0[i] += l;
            d1[i] += r;
            w1[i] += r;
        }
    }
}

#ifdef KH1_SPU2_SLOWMIX
static void voice_render_slow(Voice *__restrict__ v, int c, int n, int frames, s32 (*__restrict__ dry)[MIX_MAX], s32 (*__restrict__ wet)[MIX_MAX]) {
    const Core *k = &core[c];
    u32 bit = 1u << n;
    s32 ml = -(s32)((k->vmixl & bit) != 0), mr = -(s32)((k->vmixr & bit) != 0);
    s32 mel = -(s32)((k->vmixel & bit) != 0), mer = -(s32)((k->vmixer & bit) != 0);
    int sweep_l = v->voll & 0x8000, sweep_r = v->volr & 0x8000, i;
    const s16 *nz = (k->non & bit) ? mix_noise[c] : 0;
    for (i = 0; i < frames && v->phase != PH_OFF; i++) {
        s32 s = voice_sample(v, c, n, nz ? nz + i : 0), l, r;
        if (sweep_l) vol_tick(v, 0, v->voll);
        if (sweep_r) vol_tick(v, 1, v->volr);
        l = (s * v->vol[0]) >> 15;
        r = (s * v->vol[1]) >> 15;
        dry[0][i] += l & ml;
        dry[1][i] += r & mr;
        wet[0][i] += l & mel;
        wet[1][i] += r & mer;
    }
}
#define voice_render voice_render_slow
#endif

/* ---- the stretch's tail in passes (2026-11-09, native-plan stage 8 step 2, sndneon= bits 1 and 2) ----
 * The reverb over the whole stretch into mix_dry (bit 1: both cores' left and right as four NEON lanes), then the
 * master volumes over the whole stretch (bit 2: four samples at a time).  The numbers are mix_part's sample loop's.
 *
 * The reverb in lanes: lane 0 core 0's left, 1 its right, 2 core 1's left, 3 its right.  Each lane does its side's
 * arithmetic in the C's order (32-bit products and sums wrap the same, the clamps are saturating narrows); the loads
 * and stores are per lane at its own address.  The two cores' work areas are apart, but a core's left and right share
 * one, and the lanes read a stage's taps for both sides before storing either side's: the C's order differs only
 * where the left's store lands on a tap the right reads in the same stage, which rv4_hazard() rules out for the
 * preset (the offsets are fixed, the position cancels).  It runs only when both cores' reverbs are on and in step. */
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
static int rv4_hazard(const u16 *p) {
#define D(a, b) ((((u32)(a)) - ((u32)(b))) & (RV_SIZE - 1)) == 0
    return D(MR(10), MR(17)) || D(MR(10), MR(11) - 1) || D(MR(18), MR(24)) || D(MR(18), MR(19) - 1) ||
           D(MR(26), MR(27) - MR(0)) || D(MR(28), MR(29) - MR(1));
#undef D
}
#endif

static int rv_active(int c) {
    const Core *k = &core[c];
    return rv_have && k->fx_on && k->fx_mode > 0 && k->fx_mode <= 9;
}

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
/* the taps, by stage: each an offset per lane from its core's position */
enum { T_W1, T_R1A, T_R1B, T_W2, T_R2A, T_R2B, T_C1, T_C2, T_C3, T_C4, T_A1R, T_A1W, T_A2R, T_A2W, T_N };

static void reverb_run4(int frames) {
    static u32 off[T_N][4];
    const u16 *pp[2];
    s16 *rb[2];
    u32 pos[2];
    int f, c, phase = rv[0].phase;
    int32x4_t vin, viir, vwall, vapf1, vapf2, vc3, vc4, vc5, vc6, vev, in, out, prev;
    for (c = 0; c < 2; c++) {
        const u16 *p = rv_preset[core[c].fx_mode];
        int l = 2 * c, r = 2 * c + 1;
        pp[c] = p;
        rb[c] = rv[c].buf;
        pos[c] = rv[c].pos;
        off[T_W1][l] = MR(10), off[T_W1][r] = MR(11);
        off[T_R1A][l] = MR(16), off[T_R1A][r] = MR(17);
        off[T_R1B][l] = MR(10) - 1, off[T_R1B][r] = MR(11) - 1;
        off[T_W2][l] = MR(18), off[T_W2][r] = MR(19);
        off[T_R2A][l] = MR(25), off[T_R2A][r] = MR(24);
        off[T_R2B][l] = MR(18) - 1, off[T_R2B][r] = MR(19) - 1;
        off[T_C1][l] = MR(12), off[T_C1][r] = MR(13);
        off[T_C2][l] = MR(14), off[T_C2][r] = MR(15);
        off[T_C3][l] = MR(20), off[T_C3][r] = MR(21);
        off[T_C4][l] = MR(22), off[T_C4][r] = MR(23);
        off[T_A1R][l] = MR(26) - MR(0), off[T_A1R][r] = MR(27) - MR(0);
        off[T_A1W][l] = MR(26), off[T_A1W][r] = MR(27);
        off[T_A2R][l] = MR(28) - MR(1), off[T_A2R][r] = MR(29) - MR(1);
        off[T_A2W][l] = MR(28), off[T_A2W][r] = MR(29);
    }
#define LANES(e0, e1, e2, e3) vcombine_s32(vset_lane_s32((e1), vdup_n_s32(e0), 1), vset_lane_s32((e3), vdup_n_s32(e2), 1))
    vin = LANES((s16)pp[0][30], (s16)pp[0][31], (s16)pp[1][30], (s16)pp[1][31]);
    viir = LANES((s16)pp[0][2], (s16)pp[0][2], (s16)pp[1][2], (s16)pp[1][2]);
    vwall = LANES((s16)pp[0][7], (s16)pp[0][7], (s16)pp[1][7], (s16)pp[1][7]);
    vapf1 = LANES((s16)pp[0][8], (s16)pp[0][8], (s16)pp[1][8], (s16)pp[1][8]);
    vapf2 = LANES((s16)pp[0][9], (s16)pp[0][9], (s16)pp[1][9], (s16)pp[1][9]);
    vc3 = LANES((s16)pp[0][3], (s16)pp[0][3], (s16)pp[1][3], (s16)pp[1][3]);
    vc4 = LANES((s16)pp[0][4], (s16)pp[0][4], (s16)pp[1][4], (s16)pp[1][4]);
    vc5 = LANES((s16)pp[0][5], (s16)pp[0][5], (s16)pp[1][5], (s16)pp[1][5]);
    vc6 = LANES((s16)pp[0][6], (s16)pp[0][6], (s16)pp[1][6], (s16)pp[1][6]);
    vev = LANES((s16)core[0].evoll, (s16)core[0].evolr, (s16)core[1].evoll, (s16)core[1].evolr);
    in = LANES(rv[0].in[0], rv[0].in[1], rv[1].in[0], rv[1].in[1]);
    out = LANES(rv[0].out[0], rv[0].out[1], rv[1].out[0], rv[1].out[1]);
    prev = LANES(rv[0].prev[0], rv[0].prev[1], rv[1].prev[0], rv[1].prev[1]);
#define AT(c, t, ln) (&rb[c][(pos[c] + off[t][ln]) & (RV_SIZE - 1)])
#define LD(t)                                                         \
    ({                                                                \
        int16x4_t x_ = vld1_dup_s16(AT(0, t, 0));                     \
        x_ = vld1_lane_s16(AT(0, t, 1), x_, 1);                       \
        x_ = vld1_lane_s16(AT(1, t, 2), x_, 2);                       \
        x_ = vld1_lane_s16(AT(1, t, 3), x_, 3);                       \
        vmovl_s16(x_);                                                \
    })
#define ST(t, v16)                                \
    do {                                          \
        int16x4_t y_ = (v16);                     \
        vst1_lane_s16(AT(0, t, 0), y_, 0);        \
        vst1_lane_s16(AT(0, t, 1), y_, 1);        \
        vst1_lane_s16(AT(1, t, 2), y_, 2);        \
        vst1_lane_s16(AT(1, t, 3), y_, 3);        \
    } while (0)
#define MUL15(a, b) vshrq_n_s32(vmulq_s32((a), (b)), 15)
#define SAT(a) vqmovn_s32(a)
#define CL(a) vmovl_s16(vqmovn_s32(a))
    for (f = 0; f < frames; f++) {
        /* lanes from and to memory: the A9 stalls on a move from a NEON register to an ARM one */
        int32x4_t wet = vld1q_dup_s32(&mix_wet[0][0][f]), dry = vld1q_dup_s32(&mix_dry[0][0][f]);
        wet = vld1q_lane_s32(&mix_wet[0][1][f], wet, 1);
        wet = vld1q_lane_s32(&mix_wet[1][0][f], wet, 2);
        wet = vld1q_lane_s32(&mix_wet[1][1][f], wet, 3);
        dry = vld1q_lane_s32(&mix_dry[0][1][f], dry, 1);
        dry = vld1q_lane_s32(&mix_dry[1][0][f], dry, 2);
        dry = vld1q_lane_s32(&mix_dry[1][1][f], dry, 3);
        in = vaddq_s32(in, CL(wet));
        if (phase ^= 1) {
            dry = vaddq_s32(dry, vshrq_n_s32(vaddq_s32(prev, out), 1));
        } else {
            int32x4_t lin, a, b, t, l;
            in = CL(vshrq_n_s32(in, 1));
            lin = MUL15(vin, in);
            /* same side, then cross reflections */
            a = LD(T_R1A);
            b = LD(T_R1B);
            t = MUL15(vsubq_s32(vaddq_s32(lin, MUL15(a, vwall)), b), viir);
            ST(T_W1, SAT(vaddq_s32(t, b)));
            a = LD(T_R2A);
            b = LD(T_R2B);
            t = MUL15(vsubq_s32(vaddq_s32(lin, MUL15(a, vwall)), b), viir);
            ST(T_W2, SAT(vaddq_s32(t, b)));
            /* the combs */
            l = vmulq_s32(vc3, LD(T_C1));
            l = vmlaq_s32(l, vc4, LD(T_C2));
            l = vmlaq_s32(l, vc5, LD(T_C3));
            l = vmlaq_s32(l, vc6, LD(T_C4));
            l = vshrq_n_s32(l, 15);
            /* the two all-pass filters */
            a = LD(T_A1R);
            l = CL(vsubq_s32(l, MUL15(vapf1, a)));
            ST(T_A1W, vqmovn_s32(l)); /* l is in range: the narrow is exact */
            l = CL(vaddq_s32(MUL15(l, vapf1), a));
            a = LD(T_A2R);
            l = CL(vsubq_s32(l, MUL15(vapf2, a)));
            ST(T_A2W, vqmovn_s32(l));
            l = CL(vaddq_s32(MUL15(l, vapf2), a));
            prev = out;
            out = MUL15(l, vev);
            pos[0] = (pos[0] + 1) & (RV_SIZE - 1);
            pos[1] = (pos[1] + 1) & (RV_SIZE - 1);
            in = vdupq_n_s32(0);
            dry = vaddq_s32(dry, out);
        }
        vst1q_lane_s32(&mix_dry[0][0][f], dry, 0);
        vst1q_lane_s32(&mix_dry[0][1][f], dry, 1);
        vst1q_lane_s32(&mix_dry[1][0][f], dry, 2);
        vst1q_lane_s32(&mix_dry[1][1][f], dry, 3);
    }
#undef AT
#undef LD
#undef ST
#undef MUL15
#undef SAT
#undef CL
#undef LANES
    for (c = 0; c < 2; c++) {
        rv[c].pos = pos[c];
        rv[c].phase = phase;
    }
    {
        s32 t[4];
        vst1q_s32(t, in);
        rv[0].in[0] = t[0], rv[0].in[1] = t[1], rv[1].in[0] = t[2], rv[1].in[1] = t[3];
        vst1q_s32(t, out);
        rv[0].out[0] = t[0], rv[0].out[1] = t[1], rv[1].out[0] = t[2], rv[1].out[1] = t[3];
        vst1q_s32(t, prev);
        rv[0].prev[0] = t[0], rv[0].prev[1] = t[1], rv[1].prev[0] = t[2], rv[1].prev[1] = t[3];
    }
}
#endif

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
/* 2026-11-11 (sndneon= bit 5): reverb_run4's arithmetic, its memory moved more cheaply.
 *   - the taps: each lane's tap address is a pointer made at the start of a run of steps in which no tap reaches its
 *     buffer's end (then the step's index added); at the run's end the pointers are made again from the positions.
 *     reverb_run4 masked each of the 56 addresses a step;
 *   - the wet and dry sums: four frames at a time, each of the eight arrays one load (or store) and a 4x4 transpose
 *     into the lanes, where reverb_run4 moved each lane of each frame alone.
 * The numbers are reverb_run4's (the same operations on the same values in the same order). */
static void reverb_run4b(int frames) {
    s16 *ptr[T_N][4];
    u32 off[T_N][4];
    const u16 *pp[2];
    s16 *rb[2];
    u32 pos[2], j = 0, room = 0;
    int f, c, t, phase = rv[0].phase;
    int32x4_t vin, viir, vwall, vapf1, vapf2, vc3, vc4, vc5, vc6, vev, in, out, prev;
    for (c = 0; c < 2; c++) {
        const u16 *p = rv_preset[core[c].fx_mode];
        int l = 2 * c, r = 2 * c + 1;
        pp[c] = p;
        rb[c] = rv[c].buf;
        pos[c] = rv[c].pos;
        off[T_W1][l] = MR(10), off[T_W1][r] = MR(11);
        off[T_R1A][l] = MR(16), off[T_R1A][r] = MR(17);
        off[T_R1B][l] = MR(10) - 1, off[T_R1B][r] = MR(11) - 1;
        off[T_W2][l] = MR(18), off[T_W2][r] = MR(19);
        off[T_R2A][l] = MR(25), off[T_R2A][r] = MR(24);
        off[T_R2B][l] = MR(18) - 1, off[T_R2B][r] = MR(19) - 1;
        off[T_C1][l] = MR(12), off[T_C1][r] = MR(13);
        off[T_C2][l] = MR(14), off[T_C2][r] = MR(15);
        off[T_C3][l] = MR(20), off[T_C3][r] = MR(21);
        off[T_C4][l] = MR(22), off[T_C4][r] = MR(23);
        off[T_A1R][l] = MR(26) - MR(0), off[T_A1R][r] = MR(27) - MR(0);
        off[T_A1W][l] = MR(26), off[T_A1W][r] = MR(27);
        off[T_A2R][l] = MR(28) - MR(1), off[T_A2R][r] = MR(29) - MR(1);
        off[T_A2W][l] = MR(28), off[T_A2W][r] = MR(29);
    }
#define LANES(e0, e1, e2, e3) vcombine_s32(vset_lane_s32((e1), vdup_n_s32(e0), 1), vset_lane_s32((e3), vdup_n_s32(e2), 1))
    vin = LANES((s16)pp[0][30], (s16)pp[0][31], (s16)pp[1][30], (s16)pp[1][31]);
    viir = LANES((s16)pp[0][2], (s16)pp[0][2], (s16)pp[1][2], (s16)pp[1][2]);
    vwall = LANES((s16)pp[0][7], (s16)pp[0][7], (s16)pp[1][7], (s16)pp[1][7]);
    vapf1 = LANES((s16)pp[0][8], (s16)pp[0][8], (s16)pp[1][8], (s16)pp[1][8]);
    vapf2 = LANES((s16)pp[0][9], (s16)pp[0][9], (s16)pp[1][9], (s16)pp[1][9]);
    vc3 = LANES((s16)pp[0][3], (s16)pp[0][3], (s16)pp[1][3], (s16)pp[1][3]);
    vc4 = LANES((s16)pp[0][4], (s16)pp[0][4], (s16)pp[1][4], (s16)pp[1][4]);
    vc5 = LANES((s16)pp[0][5], (s16)pp[0][5], (s16)pp[1][5], (s16)pp[1][5]);
    vc6 = LANES((s16)pp[0][6], (s16)pp[0][6], (s16)pp[1][6], (s16)pp[1][6]);
    vev = LANES((s16)core[0].evoll, (s16)core[0].evolr, (s16)core[1].evoll, (s16)core[1].evolr);
    in = LANES(rv[0].in[0], rv[0].in[1], rv[1].in[0], rv[1].in[1]);
    out = LANES(rv[0].out[0], rv[0].out[1], rv[1].out[0], rv[1].out[1]);
    prev = LANES(rv[0].prev[0], rv[0].prev[1], rv[1].prev[0], rv[1].prev[1]);
#define LD(t)                                                         \
    ({                                                                \
        int16x4_t x_ = vld1_dup_s16(ptr[t][0] + j);                   \
        x_ = vld1_lane_s16(ptr[t][1] + j, x_, 1);                     \
        x_ = vld1_lane_s16(ptr[t][2] + j, x_, 2);                     \
        x_ = vld1_lane_s16(ptr[t][3] + j, x_, 3);                     \
        vmovl_s16(x_);                                                \
    })
#define ST(t, v16)                                \
    do {                                          \
        int16x4_t y_ = (v16);                     \
        vst1_lane_s16(ptr[t][0] + j, y_, 0);      \
        vst1_lane_s16(ptr[t][1] + j, y_, 1);      \
        vst1_lane_s16(ptr[t][2] + j, y_, 2);      \
        vst1_lane_s16(ptr[t][3] + j, y_, 3);      \
    } while (0)
#define MUL15(a, b) vshrq_n_s32(vmulq_s32((a), (b)), 15)
#define SAT(a) vqmovn_s32(a)
#define CL(a) vmovl_s16(vqmovn_s32(a))
    /* one frame on its lanes: wet in, dry in and out (a step on every other frame) */
#define FRAME(wet, dry)                                                                       \
    do {                                                                                      \
        in = vaddq_s32(in, CL(wet));                                                          \
        if (phase ^= 1) {                                                                     \
            dry = vaddq_s32(dry, vshrq_n_s32(vaddq_s32(prev, out), 1));                       \
        } else {                                                                              \
            int32x4_t lin, a, b, tt, l;                                                       \
            if (j == room) { /* a tap would reach its buffer's end: the pointers again */    \
                room = 0xFFFFFFFFu;                                                           \
                for (t = 0; t < T_N; t++)                                                     \
                    for (c = 0; c < 4; c++) {                                                 \
                        u32 at = (pos[c >> 1] + off[t][c]) & (RV_SIZE - 1);                   \
                        ptr[t][c] = rb[c >> 1] + at;                                          \
                        if (RV_SIZE - at < room) room = RV_SIZE - at;                         \
                    }                                                                         \
                j = 0;                                                                        \
            }                                                                                 \
            in = CL(vshrq_n_s32(in, 1));                                                      \
            lin = MUL15(vin, in);                                                             \
            a = LD(T_R1A);                                                                    \
            b = LD(T_R1B);                                                                    \
            tt = MUL15(vsubq_s32(vaddq_s32(lin, MUL15(a, vwall)), b), viir);                  \
            ST(T_W1, SAT(vaddq_s32(tt, b)));                                                  \
            a = LD(T_R2A);                                                                    \
            b = LD(T_R2B);                                                                    \
            tt = MUL15(vsubq_s32(vaddq_s32(lin, MUL15(a, vwall)), b), viir);                  \
            ST(T_W2, SAT(vaddq_s32(tt, b)));                                                  \
            l = vmulq_s32(vc3, LD(T_C1));                                                     \
            l = vmlaq_s32(l, vc4, LD(T_C2));                                                  \
            l = vmlaq_s32(l, vc5, LD(T_C3));                                                  \
            l = vmlaq_s32(l, vc6, LD(T_C4));                                                  \
            l = vshrq_n_s32(l, 15);                                                           \
            a = LD(T_A1R);                                                                    \
            l = CL(vsubq_s32(l, MUL15(vapf1, a)));                                            \
            ST(T_A1W, vqmovn_s32(l));                                                         \
            l = CL(vaddq_s32(MUL15(l, vapf1), a));                                            \
            a = LD(T_A2R);                                                                    \
            l = CL(vsubq_s32(l, MUL15(vapf2, a)));                                            \
            ST(T_A2W, vqmovn_s32(l));                                                         \
            l = CL(vaddq_s32(MUL15(l, vapf2), a));                                            \
            prev = out;                                                                       \
            out = MUL15(l, vev);                                                              \
            pos[0] = (pos[0] + 1) & (RV_SIZE - 1);                                            \
            pos[1] = (pos[1] + 1) & (RV_SIZE - 1);                                            \
            j++;                                                                              \
            in = vdupq_n_s32(0);                                                              \
            dry = vaddq_s32(dry, out);                                                        \
        }                                                                                     \
    } while (0)
    /* rows (one array's four frames) to columns (one frame's four lanes) and back */
#define T4(r0, r1, r2, r3)                                                                       \
    do {                                                                                         \
        int32x4x2_t a_ = vtrnq_s32(r0, r1), b_ = vtrnq_s32(r2, r3);                              \
        r0 = vcombine_s32(vget_low_s32(a_.val[0]), vget_low_s32(b_.val[0]));                     \
        r1 = vcombine_s32(vget_low_s32(a_.val[1]), vget_low_s32(b_.val[1]));                     \
        r2 = vcombine_s32(vget_high_s32(a_.val[0]), vget_high_s32(b_.val[0]));                   \
        r3 = vcombine_s32(vget_high_s32(a_.val[1]), vget_high_s32(b_.val[1]));                   \
    } while (0)
    for (f = 0; f + 4 <= frames; f += 4) {
        int32x4_t w0 = vld1q_s32(&mix_wet[0][0][f]), w1 = vld1q_s32(&mix_wet[0][1][f]);
        int32x4_t w2 = vld1q_s32(&mix_wet[1][0][f]), w3 = vld1q_s32(&mix_wet[1][1][f]);
        int32x4_t d0 = vld1q_s32(&mix_dry[0][0][f]), d1 = vld1q_s32(&mix_dry[0][1][f]);
        int32x4_t d2 = vld1q_s32(&mix_dry[1][0][f]), d3 = vld1q_s32(&mix_dry[1][1][f]);
        T4(w0, w1, w2, w3);
        T4(d0, d1, d2, d3);
        FRAME(w0, d0);
        FRAME(w1, d1);
        FRAME(w2, d2);
        FRAME(w3, d3);
        T4(d0, d1, d2, d3);
        vst1q_s32(&mix_dry[0][0][f], d0);
        vst1q_s32(&mix_dry[0][1][f], d1);
        vst1q_s32(&mix_dry[1][0][f], d2);
        vst1q_s32(&mix_dry[1][1][f], d3);
    }
    for (; f < frames; f++) {
        int32x4_t wet = vld1q_dup_s32(&mix_wet[0][0][f]), dry = vld1q_dup_s32(&mix_dry[0][0][f]);
        wet = vld1q_lane_s32(&mix_wet[0][1][f], wet, 1);
        wet = vld1q_lane_s32(&mix_wet[1][0][f], wet, 2);
        wet = vld1q_lane_s32(&mix_wet[1][1][f], wet, 3);
        dry = vld1q_lane_s32(&mix_dry[0][1][f], dry, 1);
        dry = vld1q_lane_s32(&mix_dry[1][0][f], dry, 2);
        dry = vld1q_lane_s32(&mix_dry[1][1][f], dry, 3);
        FRAME(wet, dry);
        vst1q_lane_s32(&mix_dry[0][0][f], dry, 0);
        vst1q_lane_s32(&mix_dry[0][1][f], dry, 1);
        vst1q_lane_s32(&mix_dry[1][0][f], dry, 2);
        vst1q_lane_s32(&mix_dry[1][1][f], dry, 3);
    }
#undef T4
#undef FRAME
#undef LD
#undef ST
#undef MUL15
#undef SAT
#undef CL
#undef LANES
    for (c = 0; c < 2; c++) {
        rv[c].pos = pos[c];
        rv[c].phase = phase;
    }
    {
        s32 tq[4];
        vst1q_s32(tq, in);
        rv[0].in[0] = tq[0], rv[0].in[1] = tq[1], rv[1].in[0] = tq[2], rv[1].in[1] = tq[3];
        vst1q_s32(tq, out);
        rv[0].out[0] = tq[0], rv[0].out[1] = tq[1], rv[1].out[0] = tq[2], rv[1].out[1] = tq[3];
        vst1q_s32(tq, prev);
        rv[0].prev[0] = tq[0], rv[0].prev[1] = tq[1], rv[1].prev[0] = tq[2], rv[1].prev[1] = tq[3];
    }
}
#endif

static void mix_tail(s16 *out, int frames) {
    int f, c;
    PROF_BEGIN(t);
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    if ((kh1_spu2_neon & 2) && rv_active(0) && rv_active(1) && rv[0].phase == rv[1].phase &&
        !rv4_hazard(rv_preset[core[0].fx_mode]) && !rv4_hazard(rv_preset[core[1].fx_mode])) {
        if (kh1_spu2_neon & 32) reverb_run4b(frames), kh1_spu2_calls[2]++;
        else reverb_run4(frames), kh1_spu2_calls[1]++;
    } else
#endif
        for (c = 0; c < 2; c++) {
            if (!rv_active(c)) continue;
            kh1_spu2_calls[0]++;
            for (f = 0; f < frames; f++) {
                s32 wet[2], lr[2];
                lr[0] = mix_dry[c][0][f];
                lr[1] = mix_dry[c][1][f];
                wet[0] = clamp16(mix_wet[c][0][f]);
                wet[1] = clamp16(mix_wet[c][1][f]);
                reverb(c, wet, lr);
                mix_dry[c][0][f] = lr[0];
                mix_dry[c][1][f] = lr[1];
            }
        }
    PROF_END(t, KH1_SP_REVERB);
    {
        s32 m0l = mvol(core[0].mvoll), m0r = mvol(core[0].mvolr), al = (s16)core[1].avoll, ar = (s16)core[1].avolr;
        s32 m1l = mvol(core[1].mvoll), m1r = mvol(core[1].mvolr);
        f = 0;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
        if (kh1_spu2_neon & 4) {
            int32x4_t q0l = vdupq_n_s32(m0l), q0r = vdupq_n_s32(m0r), qal = vdupq_n_s32(al), qar = vdupq_n_s32(ar);
            int32x4_t q1l = vdupq_n_s32(m1l), q1r = vdupq_n_s32(m1r);
#define CL(a) vmovl_s16(vqmovn_s32(a))
            for (; f + 4 <= frames; f += 4) {
                int32x4_t l0 = CL(vshrq_n_s32(vmulq_s32(CL(vld1q_s32(mix_dry[0][0] + f)), q0l), 15));
                int32x4_t r0 = CL(vshrq_n_s32(vmulq_s32(CL(vld1q_s32(mix_dry[0][1] + f)), q0r), 15));
                int32x4_t l = vaddq_s32(vld1q_s32(mix_dry[1][0] + f), vshrq_n_s32(vmulq_s32(l0, qal), 15));
                int32x4_t r = vaddq_s32(vld1q_s32(mix_dry[1][1] + f), vshrq_n_s32(vmulq_s32(r0, qar), 15));
                int16x4x2_t o;
                o.val[0] = vqmovn_s32(vshrq_n_s32(vmulq_s32(CL(l), q1l), 15));
                o.val[1] = vqmovn_s32(vshrq_n_s32(vmulq_s32(CL(r), q1r), 15));
                vst2_s16(out + 2 * f, o);
            }
#undef CL
        }
#endif
        for (; f < frames; f++) {
            s32 l0 = clamp16((clamp16(mix_dry[0][0][f]) * m0l) >> 15);
            s32 r0 = clamp16((clamp16(mix_dry[0][1][f]) * m0r) >> 15);
            s32 l = mix_dry[1][0][f] + ((l0 * al) >> 15);
            s32 r = mix_dry[1][1][f] + ((r0 * ar) >> 15);
            out[2 * f] = (s16)clamp16((clamp16(l) * m1l) >> 15);
            out[2 * f + 1] = (s16)clamp16((clamp16(r) * m1r) >> 15);
        }
    }
    PROF_END(t, KH1_SP_MASTER);
}

static void mix_part(s16 *out, int frames) {
    int f, c, n;
    if (kh1_spu2_prof) kh1_spu2_prof_n[KH1_SP_STRETCHES]++;
    for (c = 0; c < 2; c++) {
        PROF_BEGIN(t);
        memset(mix_dry[c], 0, sizeof mix_dry[c]);
        memset(mix_wet[c], 0, sizeof mix_wet[c]);
        noise_run(&core[c], mix_noise[c], frames, core[c].non != 0);
        PROF_END(t, KH1_SP_NOISE);
        for (n = 0; n < 24; n++)
            if (core[c].v[n].phase != PH_OFF) voice_render(&core[c].v[n], c, n, frames, mix_dry[c], mix_wet[c]);
    }
    if (kh1_spu2_neon & 6) {
        mix_tail(out, frames);
        return;
    }
    {
    PROF_BEGIN(t); /* the plain C's sample loop: the reverb and the master volumes together, counted as the reverb */
    kh1_spu2_calls[0] += rv_active(0) + rv_active(1);
    for (f = 0; f < frames; f++) {
        s32 lr[2][2];
        for (c = 0; c < 2; c++) {
            s32 wet[2];
            lr[c][0] = mix_dry[c][0][f];
            lr[c][1] = mix_dry[c][1][f];
            wet[0] = clamp16(mix_wet[c][0][f]);
            wet[1] = clamp16(mix_wet[c][1][f]);
            reverb(c, wet, lr[c]);
        }
        /* core 0's output into core 1 (AVOL), then core 1's master volume */
        {
            s32 l0 = clamp16((clamp16(lr[0][0]) * mvol(core[0].mvoll)) >> 15);
            s32 r0 = clamp16((clamp16(lr[0][1]) * mvol(core[0].mvolr)) >> 15);
            /* AVOL is a plain 16-bit volume (no sweep bit) */
            s32 l = lr[1][0] + ((l0 * (s16)core[1].avoll) >> 15);
            s32 r = lr[1][1] + ((r0 * (s16)core[1].avolr) >> 15);
            out[2 * f] = (s16)clamp16((clamp16(l) * mvol(core[1].mvoll)) >> 15);
            out[2 * f + 1] = (s16)clamp16((clamp16(r) * mvol(core[1].mvolr)) >> 15);
        }
    }
    PROF_END(t, KH1_SP_REVERB);
    }
}

/* ---- sndngs: the voices played by the Vita's audio DSP (2026-12-13, docs/spu2-ngs.md) ----
 * With a backend (kh1_spu2_ngs, host/vita/sndngs.c on the Vita; tools/host/ngsstub.c's software stand-in on the
 * host) the model keeps every register, envelope, sweep, ENDX and ENVX as before, but a voice's wave is not decoded,
 * interpolated or summed here: the backend's voice plays the sample straight from sound RAM (NGS's HE-ADPCM player
 * reads the SPU's ADPCM blocks: its filters 0-4 are the SPU's, x128), at the voice's pitch, into four busses, a
 * core's dry and wet sums.  The model gives each voice its gains (volume x envelope, per routing bit) and pitch once
 * a backend grain; the busses' output fills mix_dry / mix_wet, and mix_tail adds the reverb and master volumes as
 * before.  Noise voices (NON) are still rendered here, and since 2026-12-22 (#469) streams (voice_streams): the DSP
 * plays a grain behind the model, so the driver, which refills a half once the model's NAX has left it, overwrote what
 * the DSP had still to play (a pop each refill), and a loop scanned at the key on is not the one a refilled ring has
 * (the VAG header's 'A' read as an end flag: the clip went silent after its first 4 KiB).  The block flags are the model's: the backend gets the
 * sample's intro (SSA up to the loop start) once and its loop (the loop start up to the end block) for ever, or the
 * whole sample once when the end block does not repeat. */
const Kh1NgsOps *kh1_spu2_ngs;
u32 kh1_spu2_ngs_stats[KH1_NGS_STATS];
typedef struct {
    u32 gen;      /* the key on it plays (0: none) */
    u16 pitch;
    u8 on;
    float g[4];   /* dry L, dry R, wet L, wet R */
} NgsShadow;
static NgsShadow ngs_sh[48];
#define NGS_FIFO (2 * (KH1_NGS_GRAIN_MAX + MIX_MAX))
static s16 ngs_fifo[4][NGS_FIFO];
static s16 ngs_grain[4][2 * KH1_NGS_GRAIN_MAX];
static int ngs_fifo_n;  /* frames */
static int ngs_primed; /* the fifo starts a grain of silence ahead: the model's frame t is the busses' t + grain */
static u32 ngs_out;    /* frames taken from the fifo */

/* the blocks from a to the first with the end flag; *lsa follows the loop-start flags unless the driver set it */
static u32 ngs_scan(u32 a, u32 *lsa, int manual, int *flags) {
    u32 n;
    for (n = 0; a + 16 <= SPU_RAM && n < SPU_RAM / 16; n++, a += 16) {
        u8 f = spu_ram[a + 1];
        if ((f & 7) == 7) kh1_spu2_ngs_stats[KH1_NGS_FLAG7]++;
        if ((f & 4) && !manual) *lsa = a;
        if (f & 1) {
            *flags = f;
            return a;
        }
    }
    *flags = 1; /* ran off sound RAM's end: an end without a repeat */
    return SPU_RAM - 16;
}

static void ngs_start(int i, Voice *v, int lead) {
    u32 s = v->ssa & ~15u, lsa = v->lsa & ~15u, e, e2, lsa2;
    int f, f2;
    float scalar = (float)(v->pitch > 0x3FFF ? 0x3FFF : v->pitch ? v->pitch : 1) / 4096.0f;
    e = ngs_scan(s, &lsa, v->lsa_manual, &f);
    if (!(f & 2)) /* no repeat: the sample once */
        kh1_spu2_ngs->start(i, spu_ram + s, e + 16 - s, 0, -1, 0, 0, 0, scalar, lead);
    else if (lsa == s)
        kh1_spu2_ngs->start(i, spu_ram + s, e + 16 - s, -1, -1, 0, 0, 0, scalar, lead);
    else if (lsa > s && lsa <= e)
        kh1_spu2_ngs->start(i, spu_ram + s, lsa - s, 0, 1, spu_ram + lsa, e + 16 - lsa, -1, scalar, lead);
    else { /* the loop goes somewhere else: that stretch, looped if it comes back to itself */
        lsa2 = lsa;
        e2 = ngs_scan(lsa, &lsa2, v->lsa_manual, &f2);
        kh1_spu2_ngs->start(i, spu_ram + s, e + 16 - s, 0, 1, spu_ram + lsa, e2 + 16 - lsa,
                            (f2 & 2) && lsa2 == lsa ? -1 : 0, scalar, lead);
    }
    kh1_spu2_ngs_stats[KH1_NGS_STARTS]++;
}

static int ngs_gain_moved(float now, float was) {
    float d = now - was, m = (now < 0 ? -now : now) > (was < 0 ? -was : was) ? (now < 0 ? -now : now) : (was < 0 ? -was : was);
    if (d < 0) d = -d;
    if ((now == 0.0f) != (was == 0.0f)) return 1;
    return d > m * 0.01f;
}

/* a voice of the DSP's mode that is still mixed here */
static int voice_on_arm(const Core *k, const Voice *v, u32 bit) { return (k->non & bit) || voice_streams(v); }

/* before a backend grain that starts at the busses' frame o: start the key ons due in it (a key on at the model's frame t
 * plays from the busses' t + grain, the backend's lead the frames before it in the grain), stop the voices the model has
 * ended, push pitches and gains (the model's, a grain or less ahead) */
static void ngs_sync(u32 o, int grain) {
    int c, n;
    for (c = 0; c < 2; c++) {
        const Core *k = &core[c];
        for (n = 0; n < 24; n++) {
            Voice *v = &core[c].v[n];
            NgsShadow *h = &ngs_sh[c * 24 + n];
            u32 bit = 1u << n;
            float g[4], e;
            int j;
            if (v->phase == PH_OFF || voice_on_arm(k, v, bit)) {
                if (h->on) {
                    kh1_spu2_ngs->stop(c * 24 + n);
                    kh1_spu2_ngs_stats[KH1_NGS_STOPS]++;
                    h->on = 0;
                }
                continue;
            }
            if (h->gen != v->ngs_gen || !h->on) {
                s32 lead = (s32)(v->ngs_t + (u32)grain - o);
                if (lead >= grain) continue; /* due in a later grain */
                if (lead < 0) lead = 0;
                if (h->on) kh1_spu2_ngs->stop(c * 24 + n);
                ngs_start(c * 24 + n, v, (int)lead);
                h->gen = v->ngs_gen;
                h->on = 1;
                h->pitch = v->pitch;
                for (j = 0; j < 4; j++) h->g[j] = -2.0f; /* pushed below */
            } else if (h->pitch != v->pitch) {
                kh1_spu2_ngs->pitch(c * 24 + n, (float)(v->pitch > 0x3FFF ? 0x3FFF : v->pitch ? v->pitch : 1) / 4096.0f);
                kh1_spu2_ngs_stats[KH1_NGS_PITCHES]++;
                h->pitch = v->pitch;
            }
            e = (float)v->env * (1.0f / 32768.0f);
            g[0] = (k->vmixl & bit) ? e * (float)v->vol[0] * (1.0f / 32768.0f) : 0.0f;
            g[1] = (k->vmixr & bit) ? e * (float)v->vol[1] * (1.0f / 32768.0f) : 0.0f;
            g[2] = (k->vmixel & bit) ? e * (float)v->vol[0] * (1.0f / 32768.0f) : 0.0f;
            g[3] = (k->vmixer & bit) ? e * (float)v->vol[1] * (1.0f / 32768.0f) : 0.0f;
            /* 0.4.5's log: every grain pushed ~15 voices' gains (an envelope or a sweep moves a little each grain), 5,000
             * pushes a window.  Only a change of more than 1% (or to or from silence) goes now; the pushed value is kept */
            for (j = 0; j < 4; j += 2)
                if (ngs_gain_moved(g[j], h->g[j]) || ngs_gain_moved(g[j + 1], h->g[j + 1])) {
                    kh1_spu2_ngs->gain(c * 24 + n, j / 2, g[j], g[j + 1]);
                    kh1_spu2_ngs_stats[KH1_NGS_GAINS]++;
                    h->g[j] = g[j];
                    h->g[j + 1] = g[j + 1];
                }
        }
    }
}

/* a voice's stretch with no wave: the envelope (env_pass), the sweeps, and the blocks the pitch counter crosses (their
 * flags, the loop start, ENDX and the stop at an end without a repeat), as wave_pass steps them, without decoding */
static void voice_step(Voice *__restrict__ v, int c, int n, int frames) {
    static s32 env_at[MIX_MAX] __attribute__((aligned(16)));
    s32 seen;
    int ph = v->phase, ph_env, i, cnt, sweep_l = v->voll & 0x8000, sweep_r = v->volr & 0x8000, off = 0;
    s32 e_env;
    u32 step = v->pitch > 0x3FFF ? 0x3FFF : v->pitch, total, adv;
    cnt = env_pass(v, frames, env_at, &seen);
    if (!cnt) return;
    ph_env = v->phase;
    e_env = v->env;
    v->phase = (u8)ph;
    total = v->counter + step * (u32)cnt;
    adv = total >> 12;
    v->counter = total & 0xFFF;
    while (adv) {
        u32 take;
        if (v->idx >= 28) {
            if (v->idx != 99) {
                block_end(v, c, n);
                if (v->phase == PH_OFF) { off = 1; break; }
            }
            { /* the block's flags, as decode_block reads them */
                const u8 *b = spu_ram + (v->nax & (SPU_RAM - 16) & ~15u);
                v->flags = b[1];
                if ((v->flags & 4) && !v->lsa_manual) v->lsa = v->nax & ~15u;
            }
            v->idx = 0;
        }
        take = 28u - (u32)v->idx;
        if (take > adv) take = adv;
        v->idx += (int)take;
        adv -= take;
    }
    if (off) {
        v->env = 0;
        v->phase = PH_OFF;
    } else {
        v->phase = (u8)ph_env;
        v->env = e_env;
    }
    for (i = 0; i < cnt && (sweep_l || sweep_r); i++) {
        if (sweep_l) vol_tick(v, 0, v->voll);
        if (sweep_r) vol_tick(v, 1, v->volr);
    }
}

static void mix_part_ngs(s16 *out, int frames) {
    int f, c, n, b, grain = kh1_spu2_ngs->grain;
    for (c = 0; c < 2; c++) {
        memset(mix_dry[c], 0, sizeof mix_dry[c]);
        memset(mix_wet[c], 0, sizeof mix_wet[c]);
        noise_run(&core[c], mix_noise[c], frames, core[c].non != 0);
        for (n = 0; n < 24; n++) {
            Voice *v = &core[c].v[n];
            if (v->phase == PH_OFF) continue;
            if (voice_on_arm(&core[c], v, 1u << n)) voice_render(v, c, n, frames, mix_dry[c], mix_wet[c]);
            else voice_step(v, c, n, frames);
        }
    }
    ngs_mt += (u32)frames;
    if (!ngs_primed) {
        memset(ngs_fifo, 0, sizeof ngs_fifo);
        ngs_fifo_n = grain;
        ngs_primed = 1;
    }
    while (ngs_fifo_n < frames) {
        s16 *bus[4] = { ngs_grain[0], ngs_grain[1], ngs_grain[2], ngs_grain[3] };
        ngs_sync(ngs_out + (u32)ngs_fifo_n, grain);
        if (kh1_spu2_ngs->render(bus) < 0) { /* the DSP failed: the ARM mix from here (the voices' state is the model's) */
            kh1_spu2_ngs = 0;
            memset(ngs_grain, 0, sizeof ngs_grain);
            mix_tail(out, frames);
            return;
        }
        kh1_spu2_ngs_stats[KH1_NGS_GRAINS]++;
        for (b = 0; b < 4; b++) memcpy(ngs_fifo[b] + 2 * ngs_fifo_n, ngs_grain[b], (unsigned)grain * 4u);
        ngs_fifo_n += grain;
    }
    for (c = 0; c < 2; c++) {
        const s16 *d = ngs_fifo[2 * c], *w = ngs_fifo[2 * c + 1];
        for (f = 0; f < frames; f++) {
            mix_dry[c][0][f] += d[2 * f];
            mix_dry[c][1][f] += d[2 * f + 1];
            mix_wet[c][0][f] += w[2 * f];
            mix_wet[c][1][f] += w[2 * f + 1];
        }
    }
    ngs_fifo_n -= frames;
    ngs_out += (u32)frames;
    for (b = 0; b < 4; b++) memmove(ngs_fifo[b], ngs_fifo[b] + 2 * frames, (unsigned)ngs_fifo_n * 4u);
    mix_tail(out, frames);
}

void kh1_spu2_mix(s16 *out, int frames) {
    while (frames > 0) {
        int n = frames < MIX_MAX ? frames : MIX_MAX;
        if (kh1_spu2_ngs) mix_part_ngs(out, n);
        else mix_part(out, n);
        out += 2 * n;
        frames -= n;
    }
    if (sd_deferred) publish_env();
}

char *getenv(const char *);
long strtol(const char *, char **, int);
void kh1_spu2_reset(void) {
    const char *e = getenv("KH1_HOST_SNDNEON");
    if (e && *e) kh1_spu2_neon = (int)strtol(e, 0, 0);
    e = getenv("KH1_HOST_SNDPROF");
    if (e && *e) kh1_spu2_prof = (int)strtol(e, 0, 0);
    interp_init();
    memset(core, 0, sizeof core);
    memset(rv, 0, sizeof rv);
    memset(spu_ram, 0, sizeof spu_ram);
}

int kh1_spu2_voices_on(void) {
    int c, n, k = 0;
    for (c = 0; c < 2; c++)
        for (n = 0; n < 24; n++) k += core[c].v[n].phase != PH_OFF;
    return k;
}

/* ---- libsd ---- */

static u32 sd_trans_func[2], sd_trans_arg[2];

/* sceSdSetCoreAttr(entry, value): SD_C_EFFECT_ENABLE (2) and SD_C_NOISE_CLK (8), with the core in bit 0,
 * are the ones that change the mix */
static void core_attr(u32 entry, u32 val) {
    switch (entry & ~1u) {
    case 2: core[entry & 1].fx_on = (u16)(val != 0); break;
    case 8: core[entry & 1].noise_clk = (u16)(val & 0x3F); break;
    }
}

static void set_param(u32 p, u32 val) {
    int c = p & 1, n = (p >> 1) & 31, reg = (p >> 8) & 0xFF;
    Core *k = &core[c];
    Voice *v = n < 24 ? &k->v[n] : 0;
    u16 x = (u16)val;
    switch (reg) {
    case 0x00: if (v) { v->voll = x; vol_set(v, 0, x); } break;
    case 0x01: if (v) { v->volr = x; vol_set(v, 1, x); } break;
    case 0x02: if (v) v->pitch = x; break;
    case 0x03: if (v) { v->adsr1 = x; if (v->phase == PH_ATTACK || v->phase == PH_DECAY) adsr_phase(v, v->phase); } break;
    case 0x04: if (v) { v->adsr2 = x; if (v->phase == PH_SUSTAIN || v->phase == PH_RELEASE) adsr_phase(v, v->phase); } break;
    case 0x05: if (v) v->env = x & 0x7FFF; break;
    case 0x06: if (v) v->vol[0] = (s16)x; break;
    case 0x07: if (v) v->vol[1] = (s16)x; break;
    case 0x08: k->mmix = x; break;
    case 0x09: k->mvoll = x; break;
    case 0x0A: k->mvolr = x; break;
    case 0x0B: k->evoll = x; break;
    case 0x0C: k->evolr = x; break;
    case 0x0D: k->avoll = x; break;
    case 0x0E: k->avolr = x; break;
    case 0x0F: k->bvoll = x; break;
    case 0x10: k->bvolr = x; break;
    default: break;
    }
}

static u32 get_param(u32 p) {
    int c = p & 1, n = (p >> 1) & 31, reg = (p >> 8) & 0xFF;
    Core *k = &core[c];
    Voice *v = n < 24 ? &k->v[n] : 0;
    switch (reg) {
    case 0x00: return v ? v->voll : 0;
    case 0x01: return v ? v->volr : 0;
    case 0x02: return v ? v->pitch : 0;
    case 0x03: return v ? v->adsr1 : 0;
    case 0x04: return v ? v->adsr2 : 0;
    case 0x05: return v ? (u32)v->env : 0;
    case 0x06: return v ? (u16)v->vol[0] : 0;
    case 0x07: return v ? (u16)v->vol[1] : 0;
    case 0x08: return k->mmix;
    case 0x09: return k->mvoll;
    case 0x0A: return k->mvolr;
    case 0x0B: return k->evoll;
    case 0x0C: return k->evolr;
    case 0x0D: return k->avoll;
    case 0x0E: return k->avolr;
    default: return 0;
    }
}

static void set_switch(u32 p, u32 val) {
    int c = p & 1, reg = (p >> 8) & 0xFF, n;
    Core *k = &core[c];
    val &= 0xFFFFFF;
    switch (reg) {
    case 0x13: k->pmon = val; break;
    case 0x14: k->non = val; break;
    case 0x15: for (n = 0; n < 24; n++) if (val & (1u << n)) key_on(c, n); break;
    case 0x16: for (n = 0; n < 24; n++) if (val & (1u << n)) key_off(c, n); break;
    case 0x17: k->endx = val; break;
    case 0x18: k->vmixl = val; break;
    case 0x19: k->vmixel = val; break;
    case 0x1A: k->vmixr = val; break;
    case 0x1B: k->vmixer = val; break;
    default: break;
    }
}

static u32 get_switch(u32 p) {
    int c = p & 1, reg = (p >> 8) & 0xFF;
    Core *k = &core[c];
    switch (reg) {
    case 0x13: return k->pmon;
    case 0x14: return k->non;
    case 0x17: return k->endx;
    case 0x18: return k->vmixl;
    case 0x19: return k->vmixel;
    case 0x1A: return k->vmixr;
    case 0x1B: return k->vmixer;
    default: return 0;
    }
}

static void set_addr(u32 p, u32 val) {
    int c = p & 1, n = (p >> 1) & 31, reg = (p >> 8) & 0xFF;
    Core *k = &core[c];
    Voice *v = n < 24 ? &k->v[n] : 0;
    val &= SPU_RAM - 1;
    switch (reg) {
    case 0x1C: k->esa = val; break;
    case 0x1D: k->eea = val; break;
    case 0x1F: k->irqa = val; break;
    case 0x20: if (v) v->ssa = val; break;
    case 0x21: if (v) { v->lsa = val & ~15u; v->lsa_written = 1; if (v->phase != PH_OFF) v->lsa_manual = 1; } break;
    case 0x22: if (v) v->nax = val; break;
    default: break;
    }
}

static u32 get_addr(u32 p) {
    int c = p & 1, n = (p >> 1) & 31, reg = (p >> 8) & 0xFF;
    Core *k = &core[c];
    Voice *v = n < 24 ? &k->v[n] : 0;
    switch (reg) {
    case 0x1C: return k->esa;
    case 0x1D: return k->eea;
    case 0x1F: return k->irqa;
    case 0x20: return v ? v->ssa : 0;
    case 0x21: return v ? v->lsa : 0;
    case 0x22: return v ? v->nax : 0;
    default: return 0;
    }
}

static int sd_log_n;

/* ---- the deferred mode (the Vita's two sound threads, host/vita/audio.c) ----
 * The driver's ticks run on one thread and the mix on another, a few ticks behind.  The writes a tick
 * makes (SetParam, SetSwitch, SetAddr, SetCoreAttr, ClearEffectWorkArea) go into a log with a mark at
 * each tick's end, and the mixer applies one tick's worth before it mixes that tick's 200 samples.
 * The driver's only read of the mix's state, GetParam ENVX (to find voices that have ended), answers
 * the envelope the mixer published after its last tick.  Sound RAM transfers and the reverb's
 * attributes still take effect at once.  The host runs everything on one thread, as before.
 * 2026-12-22 (#469, #383): GetAddr NAX is read too, by the driver's streams, to know which half of a voice's ring to
 * refill (docs/voice-streams.md).  Between a key on's push and the mixer applying it, up to 8 ticks later, the voice's
 * own NAX is still where the clip before it stopped: in the ring's second half, the driver took the first half for
 * played and wrote the clip's third and fourth chunks over the first two, and the clip began 256 blocks in (163 ms at
 * 44.1 kHz).  So a NAX read in that time answers the key on's start address, as the console's would (kon_*). */
typedef struct {
    u32 fn, a0, a1; /* fn 0: the end of a tick */
} SdCmd;
#define SD_LOG 32768 /* commands, a power of two */
static SdCmd sd_log[SD_LOG];
static volatile u32 sd_log_head, sd_log_tail, sd_marks_in, sd_marks_out;
static volatile s32 env_pub[2][24];
int kh1_spu2_naxsync = 1; /* config.txt sndnax=: 0 answers the mixer's NAX as before 2026-12-22 */
static u32 kon_ssa[2][24], kon_lsa[2][24]; /* the tick thread's: the last SSA and LSA pushed */
static u32 kon_at[2][24];                  /* the tick thread's: the SSA at the last key on pushed */
static u32 kon_in[2][24];                  /* the tick thread's: key ons pushed */
static volatile u32 kon_out[2][24];        /* the mixer's: key ons applied */
static u32 koff_mask[2];                   /* the tick thread's: voices keyed off since their last key on */
/* the streams' counters (the watchdog's "sound streams" line): clips keyed on, chunks written into a ring in use, of
 * them over sound not played yet (a part of the clip lost: 0 when all is well), NAX reads answered by a key on's start */
u32 kh1_spu2_stream_n[4];

static int kon_waits(int c, int n) { return sd_deferred && kon_in[c][n] != kon_out[c][n]; }

/* the tick thread, a deferred write: what a NAX read before the mixer takes it must know */
static void kon_push(u32 fn, u32 p, u32 val) {
    int c = p & 1, n = (p >> 1) & 31, reg = (p >> 8) & 0xFF;
    if (fn == 9 && n < 24 && reg == 0x20) kon_ssa[c][n] = val & (SPU_RAM - 1) & ~15u;
    else if (fn == 9 && n < 24 && reg == 0x21) kon_lsa[c][n] = val & (SPU_RAM - 1) & ~15u;
    else if (fn == 7 && reg == 0x16) koff_mask[c] |= val;
    else if (fn == 7 && reg == 0x15) {
        koff_mask[c] &= ~val;
        for (n = 0; n < 24; n++)
            if (val & (1u << n)) kon_at[c][n] = kon_ssa[c][n], kon_in[c][n]++;
    }
}

/* a chunk of size bytes on its way to sound RAM at spu: is it a stream's, and over what the voice has yet to play? */
static void stream_write(u32 spu, u32 size) {
    int c, n;
    for (c = 0; c < 2; c++)
        for (n = 0; n < 24; n++) {
            const Voice *v = &core[c].v[n];
            int waits = kon_waits(c, n);
            if (koff_mask[c] & (1u << n)) continue; /* a clip cut off: its ring is the next one's */
            u32 ring = waits ? kon_lsa[c][n] : v->lsa, at = waits ? kon_at[c][n] : v->nax;
            if (waits ? kon_lsa[c][n] >= kon_at[c][n] : v->phase == PH_OFF || !voice_streams(v)) continue;
            if (spu < ring || spu >= ring + 0x1000) continue; /* the driver's rings are 4 KiB */
            kh1_spu2_stream_n[1]++;
            if (at >= spu && at < spu + size) kh1_spu2_stream_n[2]++;
        }
}

/* the replay (tests/host/snd_test.c): the ENVX answers a deferred-mode recording holds */
u32 (*kh1_spu2_replay_env)(u32 param);

static void sd_apply(u32 fn, u32 a0, u32 a1) {
    switch (fn) {
    case 5: set_param(a0, a1); break;
    case 7:
        set_switch(a0, a1);
        if (((a0 >> 8) & 0xFF) == 0x15) {
            int n;
            __sync_synchronize(); /* the voice's NAX first, then the count that lets it be read */
            for (n = 0; n < 24; n++)
                if (a1 & (1u << n)) {
                    kon_out[a0 & 1][n]++;
                    if (voice_streams(&core[a0 & 1].v[n])) kh1_spu2_stream_n[0]++;
                }
        }
        break;
    case 9: set_addr(a0, a1); break;
    case 11: core_attr(a0, a1); break;
    case 25: memset(&rv[a0 & 1], 0, sizeof rv[0]); break;
    }
}

static void sd_push(u32 fn, u32 a0, u32 a1) {
    u32 h = sd_log_head; /* never full: the tick thread waits for kh1_spu2_log_room first */
    sd_log[h & (SD_LOG - 1)].fn = fn;
    sd_log[h & (SD_LOG - 1)].a0 = a0;
    sd_log[h & (SD_LOG - 1)].a1 = a1;
    __sync_synchronize();
    sd_log_head = h + 1;
}

void kh1_spu2_set_deferred(int on) {
    int c, n;
    kh1_iop_rec('D', (u32)on, 0, 0, 0, 0, 0);
    koff_mask[0] = koff_mask[1] = 0;
    for (c = 0; c < 2; c++)
        for (n = 0; n < 24; n++) {
            env_pub[c][n] = core[c].v[n].env;
            kon_ssa[c][n] = core[c].v[n].ssa & ~15u;
            kon_lsa[c][n] = core[c].v[n].lsa;
            kon_in[c][n] = kon_out[c][n] = 0;
        }
    sd_deferred = on;
}

/* the tick thread: room for one more tick's writes, and the mark at a tick's end */
u32 kh1_spu2_log_room(void) { return SD_LOG - (sd_log_head - sd_log_tail); }
void kh1_spu2_tick_mark(void) {
    sd_push(0, 0, 0);
    __sync_synchronize();
    sd_marks_in++;
}

/* the mixer: apply the next tick's writes; 0 when the tick thread has not finished one yet */
int kh1_spu2_apply_tick(void) {
    u32 t;
    if (sd_marks_out == sd_marks_in) return 0;
    __sync_synchronize();
    for (t = sd_log_tail; t != sd_log_head; t++) {
        const SdCmd *e = &sd_log[t & (SD_LOG - 1)];
        if (e->fn == 0) { t++; break; }
        sd_apply(e->fn, e->a0, e->a1);
    }
    __sync_synchronize();
    sd_log_tail = t;
    sd_marks_out++;
    return 1;
}

static void publish_env(void) {
    int c, n;
    for (c = 0; c < 2; c++)
        for (n = 0; n < 24; n++) env_pub[c][n] = core[c].v[n].phase == PH_OFF ? 0 : core[c].v[n].env;
}

/* libsd's exports by number (its import table in the driver) */
u32 kh1_sd_call(int fn, const u32 *a) {
    if (sd_deferred) {
        switch (fn) {
        case 5: case 7: case 9: case 11: case 25:
            kon_push((u32)fn, a[0], a[1]);
            sd_push((u32)fn, a[0], a[1]);
            return 0;
        case 6:
            if (((a[0] >> 8) & 0xFF) == 0x05 && ((a[0] >> 1) & 31) < 24) {
                u32 e = kh1_spu2_replay_env ? kh1_spu2_replay_env(a[0]) : (u32)env_pub[a[0] & 1][(a[0] >> 1) & 31];
                kh1_iop_rec('E', a[0], e, 0, 0, 0, 0);
                return e;
            }
            break;
        case 10:
            if (((a[0] >> 8) & 0xFF) == 0x22 && ((a[0] >> 1) & 31) < 24) { /* NAX */
                int c = a[0] & 1, n = (a[0] >> 1) & 31;
                if (kh1_spu2_naxsync && kon_waits(c, n)) {
                    kh1_spu2_stream_n[3]++;
                    return kon_at[c][n];
                }
                __sync_synchronize();
            }
            break;
        }
    }
    switch (fn) {
    case 4: /* sceSdInit(flag) */
        memset(core, 0, sizeof core);
        return 0;
    case 5: set_param(a[0], a[1]); return 0;
    case 6: return get_param(a[0]);
    case 7: set_switch(a[0], a[1]); return 0;
    case 8: return get_switch(a[0]);
    case 9: set_addr(a[0], a[1]); return 0;
    case 10: return get_addr(a[0]);
    case 11: core_attr(a[0], a[1]); return 0; /* sceSdSetCoreAttr */
    case 12: return 0;
    case 17: { /* sceSdVoiceTrans(channel, mode, iop address, spu address, size) */
        u32 size = a[4], spu = a[3] & (SPU_RAM - 1);
        u8 *iop = kh1_iop_ptr(a[2], size);
        if (spu + size > SPU_RAM) size = SPU_RAM - spu;
        if (iop) {
            if (a[1] & 1) memcpy(iop, spu_ram + spu, size);
            else {
                stream_write(spu, size);
                memcpy(spu_ram + spu, iop, size);
            }
        }
        kh1_iop_raise_trans((int)(a[0] & 1));
        return size;
    }
    case 18: return 0;          /* sceSdBlockTrans: the core sound-data input is not modelled */
    case 19: return 1;          /* sceSdVoiceTransStatus: done */
    case 20: return 0;          /* sceSdBlockTransStatus */
    case 23: { /* sceSdSetEffectAttr(core, {core, mode, depth_L, depth_R, delay, feedback}) */
        const u8 *e = kh1_iop_ptr(a[1], 20);
        Core *k = &core[a[0] & 1];
        if (e) {
            k->fx_mode = *(const s32 *)(e + 4);
            k->fx_depth_l = *(const s16 *)(e + 8);
            k->fx_depth_r = *(const s16 *)(e + 10);
            k->fx_delay = *(const s32 *)(e + 12);
            k->fx_feedback = *(const s32 *)(e + 16);
            if ((k->fx_delay || k->fx_feedback) && sd_log_n++ < 16)
                printf("kh1-spu2: reverb delay %d / feedback %d not modelled\n", k->fx_delay, k->fx_feedback);
        }
        return 0;
    }
    case 24: { /* sceSdGetEffectAttr(core, attr) */
        u8 *e = kh1_iop_ptr(a[1], 20);
        Core *k = &core[a[0] & 1];
        if (e) {
            *(s32 *)(e + 0) = (s32)(a[0] & 1);
            *(s32 *)(e + 4) = k->fx_mode;
            *(s16 *)(e + 8) = (s16)k->fx_depth_l;
            *(s16 *)(e + 10) = (s16)k->fx_depth_r;
            *(s32 *)(e + 12) = k->fx_delay;
            *(s32 *)(e + 16) = k->fx_feedback;
        }
        return 0;
    }
    case 25: /* sceSdClearEffectWorkArea(core, channel, mode) */
        memset(&rv[a[0] & 1], 0, sizeof rv[0]);
        return 0;
    case 26:           /* sceSdSetTransIntrHandler(channel, func, arg) */
        sd_trans_func[a[0] & 1] = a[1];
        sd_trans_arg[a[0] & 1] = a[2];
        kh1_iop_set_trans_handler((int)(a[0] & 1), a[1], a[2]);
        return 0;
    case 27: return 0; /* sceSdSetSpu2IntrHandler: no IRQ address is modelled */
    case 30: return 0; /* sceSdStopTrans */
    default:
        if (sd_log_n++ < 16) printf("kh1-spu2: libsd %d not answered\n", fn);
        return 0;
    }
}

/* the voices' state on stdout (tools/host/sndplay.c, SNDPLAY_DUMP=1) */
void kh1_spu2_dump(void) {
    int c, n;
    for (c = 0; c < 2; c++) {
        Core *k = &core[c];
        printf("core %d: mmix %04x mvol %04x/%04x avol %04x/%04x evol %04x/%04x vmix %06x/%06x wet %06x/%06x fx %d\n", c, k->mmix,
               k->mvoll, k->mvolr, k->avoll, k->avolr, k->evoll, k->evolr, k->vmixl, k->vmixr, k->vmixel, k->vmixer,
               k->fx_mode);
        for (n = 0; n < 24; n++) {
            Voice *v = &k->v[n];
            if (v->phase == PH_OFF && !v->pitch) continue;
            printf("  v%02d ph %d env %04x vol %04x/%04x (%d/%d) pitch %04x adsr %04x/%04x ssa %06x lsa %06x nax %06x\n", n,
                   v->phase, v->env, v->voll, v->volr, v->vol[0], v->vol[1], v->pitch, v->adsr1, v->adsr2, v->ssa, v->lsa,
                   v->nax);
        }
    }
}
