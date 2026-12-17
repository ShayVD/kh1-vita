/* A software stand-in for SceNgs on the host (2026-12-13, docs/spu2-ngs.md): host/port/spu2.c's sndngs backend
 * (host/port/sndngs.h) for tools/host/sndplay.c (SNDPLAY_NGS=1), so the model's side (the buffers a key on gives, the
 * gains, the pitch) can be heard and compared with the ARM mix without a Vita.  It plays the buffers as Vita3K's player
 * does (vita3k/ngs/src/modules/player.cpp, codec/src/pcm.cpp, read 2026-12-13): HE-ADPCM 16-byte frames, the
 * shift 20 - the low nibble, the filter the high nibble (with byte 1's high nibble) into the HE-VAG table's first five
 * rows, no rounding term, frames whose flag nibble is 7 or more silent, the history kept across the buffers and the
 * loops; then a linear resample by the pitch and the patch gains into four int16 stereo busses.  The DSP's own
 * resampler is not known: this one is the plainest.  Not part of the PS2 build. */
#include <string.h>
#include "common.h"
#include "sndngs.h"

#define GRAIN 512
typedef struct {
    const u8 *b[2];
    unsigned n[2];
    int loop[2], next0, cur, done, on, primed, wait;
    unsigned pos;   /* byte in the current buffer */
    int loops_left;
    s32 h1, h2;
    s16 dec[28];
    int di;         /* next in dec (28: decode) */
    double frac, pitch;
    s32 s0, s1;     /* the two samples the resample is between */
    float g[4];
} StubVoice;
static StubVoice sv[48];
static const s32 coef[5][2] = { { 0, 0 }, { 7680, 0 }, { 14720, -6656 }, { 12544, -7040 }, { 15616, -7680 } };

static void st_start(int i, const void *b0, unsigned n0, int loop0, int next0, const void *b1, unsigned n1, int loop1,
                     float pitch, int lead) {
    StubVoice *v = &sv[i];
    float g[4];
    memcpy(g, v->g, sizeof g);
    memset(v, 0, sizeof *v);
    memcpy(v->g, g, sizeof g);
    v->b[0] = b0; v->n[0] = n0; v->loop[0] = loop0; v->next0 = next0;
    v->b[1] = b1; v->n[1] = n1; v->loop[1] = loop1;
    v->loops_left = loop0;
    v->di = 28;
    v->pitch = pitch;
    v->on = 1;
    v->wait = lead;
}
static void st_stop(int i) { sv[i].on = 0; }
static void st_pitch(int i, float p) { sv[i].pitch = p; }
static void st_gain(int i, int wet, float l, float r) { sv[i].g[2 * wet] = l; sv[i].g[2 * wet + 1] = r; }

static void decode(StubVoice *v) {
    const u8 *f;
    int shift, filt, flag, k;
    if (v->done || v->pos + 16 > v->n[v->cur]) { /* the buffer's end: loop, next, or the end */
        if (!v->done) {
            if (v->loop[v->cur] == -1 || v->loops_left-- > 0) v->pos = 0;
            else if (v->cur == 0 && v->next0 == 1) { v->cur = 1; v->pos = 0; v->loops_left = v->loop[1]; }
            else v->done = 1;
        }
        if (v->done || v->pos + 16 > v->n[v->cur]) { v->done = 1; memset(v->dec, 0, sizeof v->dec); v->di = 0; return; }
    }
    f = v->b[v->cur] + v->pos;
    v->pos += 16;
    shift = 20 - (f[0] & 15);
    filt = ((f[0] >> 4) & 15) | (f[1] & 0xF0);
    flag = f[1] & 15;
    if (filt > 4) filt = 0; /* the table's other rows are not the SPU's */
    for (k = 0; k < 28; k++) {
        s32 nib = (f[2 + k / 2] >> ((k & 1) * 4)) & 15, s = 0;
        if (nib >= 8) nib -= 16;
        if (flag < 7) {
            s = (nib << shift) + ((v->h1 * coef[filt][0] + v->h2 * coef[filt][1]) >> 5);
            s >>= 8;
            if (s > 32767) s = 32767;
            if (s < -32768) s = -32768;
        }
        v->h2 = v->h1;
        v->h1 = s;
        v->dec[k] = (s16)s;
    }
    v->di = 0;
}
static s32 next(StubVoice *v) {
    if (v->di >= 28) decode(v);
    return v->dec[v->di++];
}

static int st_render(short *const bus[4]) {
    int i, f, c;
    static s32 acc[4][2 * GRAIN];
    memset(acc, 0, sizeof acc);
    for (i = 0; i < 48; i++) {
        StubVoice *v = &sv[i];
        int b = (i / 24) * 2;
        if (!v->on) continue;
        if (!v->primed) { v->s0 = next(v); v->s1 = next(v); v->primed = 1; }
        for (f = v->wait; f < GRAIN; f++) {
            float s = (float)v->s0 + (float)(v->s1 - v->s0) * (float)v->frac;
            acc[b][2 * f] += (s32)(s * v->g[0]);
            acc[b][2 * f + 1] += (s32)(s * v->g[1]);
            acc[b + 1][2 * f] += (s32)(s * v->g[2]);
            acc[b + 1][2 * f + 1] += (s32)(s * v->g[3]);
            v->frac += v->pitch;
            while (v->frac >= 1.0) { v->frac -= 1.0; v->s0 = v->s1; v->s1 = next(v); }
        }
        v->wait = 0;
    }
    for (c = 0; c < 4; c++)
        for (f = 0; f < 2 * GRAIN; f++) bus[c][f] = (short)(acc[c][f] > 32767 ? 32767 : acc[c][f] < -32768 ? -32768 : acc[c][f]);
    return GRAIN;
}

const Kh1NgsOps kh1_ngs_stub = { GRAIN, st_start, st_stop, st_pitch, st_gain, st_render };
