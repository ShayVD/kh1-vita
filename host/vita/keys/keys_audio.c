/* config.txt's keys of
 * the sound (host/vita/audio.c, host/port/spu2.c, iop.c: the IOP's callbacks and memory)
 * (#342: host/vita/main.c's config_key hands them to this table, host/vita/keys/keys.h).
 *
 *   ux0:data/kh1/config.txt   optional "key=value" lines:
 *       snd=N                 1 (the default) plays the game's sound: the disc's own sound driver (LIBSSL.IRX) in
 *                             host/port/iop.c's IOP and spu2.c's SPU2, out through host/vita/audio.c; 0 keeps the
 *                             null server (silence)
 *       sndprio=N             the sound's tick thread and mixer's priority against the game's threads (2026-10-31):
 *                             -4, the default, above them; 16 below them, as before (the sound then breaks up
 *                             when the cores are busy)
 *       sndneon=MASK          2026-11-09, spu2.c's mix passes in NEON (native-plan stage 8 step 2): bit 0 the
 *                             interpolation, bit 1 the reverb (both cores in four lanes), bit 2 the master volumes;
 *                             2026-11-11: bit 3 the ADPCM decode in two parts, bit 4 the envelope pass (a shift for
 *                             its division, its runs four at a time), bit 5 the reverb's memory in blocks, bit 6 the
 *                             noise generator's quiet stretches at once; 2026-11-19 (#216): bit 7 skips a silent
 *                             voice's interpolation and sums, bit 8 sums a dry-only or wet-only voice into two sums,
 *                             not four; 511 (the default) all, 127 the mix before #216, 7 0.0.47's, 0 the plain C.
 *                             The same samples either way
 *       iopcb=N               2026-11-09: 1 (the default) the sound driver's callbacks (the ones it calls through
 *                             tables in its data) run as the build's C; 0 leaves them to the IOP interpreter
 *       iopmem=N              2026-11-11: 1 (the default) the sound driver's fast translation (each access masked into
 *                             the IOP's 2 MiB, narrow register hand-overs between its functions); 0 the checked one
 *                             (reports an access outside the IOP's RAM).  The same results either way
 *       sndrec=1              2026-11-11: records everything the sound driver takes from the game into
 *                             ux0:data/kh1/sndrec.bin (tests/host/snd_test.c replays it); off by default
 *       sndprof=1             2026-11-19 (#216): a "sound by pass" line each window, the mix's time split by pass
 *                             and its voices counted (spu2.c); off by default (it reads the clock per pass and block)
 *       sndngs=N              2026-12-13 (docs/spu2-ngs.md): 1 plays the voices, but the streamed ones, on the audio DSP
 *                             (SceNgs, host/vita/sndngs.c): the ARM keeps the driver, the envelopes and the reverb;
 *                             0, the default since 2026-12-22 (#469), the ARM mix (also what a failed setup falls
 *                             back to)
 *       sndnax=N              2026-12-22 (#469, #383; docs/voice-streams.md): 1 (the default) a voice clip's NAX reads
 *                             its start until the mixer has keyed it on; 0 the mixer's own, as before (clips lose
 *                             their first 163 ms)
 *       crashrep=N            0.4.9 (host/vita/crashrep.c): 1 (the default) a crash writes ux0:data/kh1/crash.txt
 *                             (kubridge's exception handlers), then the system's psp2core as before; 2 the game ends
 *                             after writing it; 0 none.  The next start copies it into kh1.log ("kh1-crash:" lines)
 *       fastcmp=N             0.4.9 (host/vita/fastcmp.c): 1 (the default) memcmp 16 bytes a pass (--wrap=memcmp,
 *                             vitaGL's calls included); 0 newlib's
 *       sndmask=HEX           #437 (host/vita/main.c snd_mask_apply): the three sound threads' CPU mask (hex, of
 *                             0x70000: 10000 core 0, 20000 core 1, 40000 core 2), set over audio.c's as each thread
 *                             starts; 50000 keeps them off core 1, the GS worker's, for the console's A/B of
 *                             Destiny Islands' room 8.  0, the default: as before (sndcore= decides).  Ignored with
 *                             sndcore=-2 and for a thread on the system's core 3
 *       sndcount=N            #514 (docs/sound-boot-hang.md): 1 (the default) a sound transfer just sent stays in the
 *                             driver's count until the game has passed a vblank; 0 the driver's count as it writes it
 *                             (a start can then hang on a black screen)
 *       sndnext=N             #562 (docs/skip-run-stalls.md "The music of a skipped scene"): 1 (the default) a scene's
 *                             music section that has played and ended behind the port's own menu still counts as played,
 *                             so its script goes on to the next one; 0 the driver's own answer (the first Darkside's
 *                             fight can then be silent)
 *
 * Not part of the PS2 build. */
#include "keys.h"

int kh1_keys_audio(char *line, char *v) {
    if (strcmp(line, "snd") == 0) kh1_vita_snd = atoi(v);
    else if (strcmp(line, "sndprio") == 0) kh1_vita_snd_prio = atoi(v);
    else if (strcmp(line, "sndneon") == 0) kh1_spu2_neon = (int)strtol(v, 0, 0); /* 2026-11-09: spu2.c's NEON passes */
    else if (strcmp(line, "iopmem") == 0) kh1_iop_mem_fast = atoi(v); /* 2026-11-11: iop.c's fast translated driver */
    else if (strcmp(line, "sndrec") == 0) kh1_vita_snd_rec = atoi(v); /* 2026-11-11: audio.c's sound recording */
    else if (strcmp(line, "sndprof") == 0) { extern int kh1_spu2_prof; kh1_spu2_prof = atoi(v); } /* #216: the mix by pass */
    else if (strcmp(line, "sndngs") == 0) { extern int kh1_vita_sndngs; kh1_vita_sndngs = atoi(v); } /* 2026-12-13: sndngs.c */
    else if (strcmp(line, "sndnax") == 0) { extern int kh1_spu2_naxsync; kh1_spu2_naxsync = atoi(v); } /* 2026-12-22: spu2.c */
    else if (strcmp(line, "crashrep") == 0) { extern int kh1_vita_crashrep; kh1_vita_crashrep = atoi(v); } /* 0.4.9: crashrep.c */
    else if (strcmp(line, "fastcmp") == 0) { extern int kh1_vita_fastcmp; kh1_vita_fastcmp = atoi(v); } /* 0.4.9: fastcmp.c */
    else if (strcmp(line, "sndmask") == 0) { extern int kh1_vita_snd_mask; kh1_vita_snd_mask = (int)strtoul(v, 0, 16); } /* #437 */
    else if (strcmp(line, "sndcount") == 0) { extern int kh1_snd_count_hold; kh1_snd_count_hold = atoi(v); } /* #514: snd.c */
    else if (strcmp(line, "sndnext") == 0) { extern int kh1_snd_next_seen; kh1_snd_next_seen = atoi(v) != 0; } /* #562: snd.c */
    else if (strcmp(line, "iopcb") == 0) kh1_iop_cb = atoi(v); /* 2026-11-09: iop.c, before the driver loads */
    else return 0;
    return 1;
}
