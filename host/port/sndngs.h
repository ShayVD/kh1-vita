/* sndngs (2026-12-13, docs/spu2-ngs.md): the backend that plays host/port/spu2.c's voices off the ARM.  The Vita's is
 * host/vita/sndngs.c (SceNgs, the audio DSP); the host's tests use tools/host/ngsstub.c, a software stand-in.
 * Voice i is core i / 24's voice i % 24; bus 2c is core c's dry sum, 2c + 1 its wet (reverb) sum.
 * Not part of the PS2 build. */
#ifndef KH1_SNDNGS_H
#define KH1_SNDNGS_H

#define KH1_NGS_GRAIN_MAX 1024

typedef struct {
    int grain; /* frames a render makes (at most KH1_NGS_GRAIN_MAX) */
    /* key on: b0 (n0 bytes of SPU ADPCM) played loop0 + 1 times (-1: for ever), then buffer next0 (1: b1, -1: the
     * end); b1 played loop1 + 1 times (-1: for ever), then the end.  pitch: 1.0 is 48 kHz.  lead: the frames of
     * silence before b0 in the next render (the key on's place in that grain) */
    void (*start)(int voice, const void *b0, unsigned n0, int loop0, int next0, const void *b1, unsigned n1, int loop1,
                  float pitch, int lead);
    void (*stop)(int voice);
    void (*pitch)(int voice, float pitch);
    void (*gain)(int voice, int wet, float l, float r);
    int (*render)(short *const bus[4]); /* grain stereo frames into each bus; < 0 a failure (silence) */
} Kh1NgsOps;

/* spu2.c: the backend (0: the ARM mix), set before the mixer starts; its counters (the watchdog's sound line) */
enum { KH1_NGS_GRAINS, KH1_NGS_STARTS, KH1_NGS_STOPS, KH1_NGS_PITCHES, KH1_NGS_GAINS, KH1_NGS_FLAG7, KH1_NGS_STATS };
extern const Kh1NgsOps *kh1_spu2_ngs;
extern unsigned int kh1_spu2_ngs_stats[KH1_NGS_STATS];

#endif
