# SPU2 on the Vita's audio DSP (SceNgs): the prototype (2026-12-13)

**2026-12-22 (#469): `sndngs=0` is the default again**, and with `sndngs=1` the streamed voice clips are mixed on the
ARM. On the DSP they went silent after 161 ms and popped at each refill (docs/voice-streams.md). The mixer's CPU on
the same Vita routes, median a 2 s window, 0.8.304 (ARM) against 0.8.305 (NGS): di3 304 / 303 ms, tt 287-294 /
284-286 ms, dj 324-326 / 295-300 ms.

The owner chose to try a native SPU2: the mix done by the Vita's audio DSP through SceNgs instead of the ARM model
(`host/port/spu2.c`, 185-263 ms of mix and 43 ms of output a 2 s window in the 0.4.3 logs, on cores 0-2). Step 0 is a
standalone prototype, before any change to the game.

## What is known before the console run

- vitasdk has the stubs (`libSceNgsUser_stub`, `libSceNgs_stub`) but no struct definitions (`psp2/ngs_internal.h`:
  "missing structs"). `tools/ngsproto/ngs_defs.h` transcribes them from Vita3K's reverse-engineered layouts
  (`vita3k/ngs/include/ngs/types.h`, `modules/player.h`, `envelope.h`, `vita3k/modules/SceNgsUser/SceNgs.cpp`,
  `ngs/src/definitions.cpp`, `modules/output.cpp`).
- No open-source homebrew was found that uses SceNgs (FMOD-PSV's source is empty), so the layouts are unproved on
  hardware.
- The NGS player takes 16-bit PCM or HE-ADPCM (HEVAG), not the PS2's VAG. The game's samples would be decoded to PCM
  once (per sample in SPU2 RAM) and handed to the player as PCM.
- Its loops are per buffer (`loop_count`, `next_buffer_index`, at most 4 buffers), not the VAG block flags: a sample
  becomes an intro buffer and a loop buffer.
- ADSR maps to the envelope module (at most 4 points, a release time); the SPU2's reverb would become NGS's own
  reverb buss (a different sound); the master output is int16 stereo, `granularity` frames a `sceNgsSystemUpdate`,
  read with `sceNgsVoiceGetStateData(master, 1, ...)` and sent to `sceAudioOut` by the app.

## The prototype (`tools/ngsproto`, VPK `build/VPK/ngsproto-0.1.vpk`, title KHNG00001)

```
cmake -S tools/ngsproto -B build/ngsproto && cmake --build build/ngsproto
```

It logs every call's return code, the output's peak and the ARM time of `sceNgsSystemUpdate` to
`ux0:data/kh1/ngsproto.log`, and plays each test on the speaker:

| test | what it checks | what to hear |
| --- | --- | --- |
| T1 | system, a MasterBuss rack, 48 SimpleVoices, routing | nothing |
| T2 | one PCM voice, envelope attack, key off, release | a 400 Hz tone for 2 s that fades |
| T3 | intro buffer once then loop buffer (the SPU2's loop point) | a low beep, then a steady higher tone |
| T4 | pitch set every grain (the SPU2's pitch register) | a rising tone |
| T5 | 48 voices (both SPU2 cores), then every voice's params set every grain | a chord |

What decides the next step:

- any `FAILED` line or `(SILENT)` where sound is expected: a layout is wrong; fix it from the return code;
- T5's "ms per 2 s of sound" for the update and for the 48 locks: if the ARM time stays well under the model's
  ~230-300 ms, wiring `kh1_sd_call` to NGS voices (behind `sndngs=1`, the model kept as the fallback) is worth it;
- whether the update blocks on the DSP (a high average with a flat cost per voice) or runs on the ARM (a cost that
  grows with the voices).

Not done: no change to the game, no Vita run yet.

## 0.1 on the console (2026-12-13, `logs/ngsproto/ngsproto.log`)

The layouts from Vita3K are right. Every call but one returned 0, and every test sounded as planned:

- the player played PCM (peak 12000, the tone's amplitude);
- the envelope's release ended in silence;
- the loop moved from buffer 0 to buffer 1;
- the pitch set every grain worked;
- 48 voices played at once.

`sceNgsVoiceBypassModule(voice, module, 1)` returned 0x804a0002 (INVALID_ARG) for the EQ, the pauser and the two
filters, so those four modules ran in every voice.

Wall time of `sceNgsSystemUpdate` per 2 s of sound (512-frame grains at 48 kHz):

| voices | ms |
| --- | --- |
| 0 (after the kill) | 100 |
| 1 | 161 |
| 48 | 629 |
| 48, every voice's pitch set every grain | 684, plus 59 for the 48 locks |

That is about 10 ms a voice, close to the ARM model's ~12. The 0.1 build could not tell whether that time is this
thread's CPU or a wait on the DSP.

0.2 (`build/VPK/ngsproto-0.2.vpk`) adds:

- the thread's CPU time (`runClocks`) next to the wall time;
- each core's busy share over each test (`sceKernelGetSystemInfo` idle clocks);
- bypass flags 2, 4 and 0x100 tried in turn;
- runs of 16, 24 and 48 voices;
- T6: the update with no speaker output.

## 0.2 on the console (2026-12-13, `logs/ngsproto/ngsproto-0.2.log`)

0 failures. `sceNgsVoiceBypassModule(voice, module, 2)` works: the bypass is bit 1, not 1. Per 2 s of sound:

| voices | update, wall | update, this thread's CPU |
| --- | --- | --- |
| 0 (T6, no speaker) | 99 ms | 35 ms |
| 0 (after the kill) | 101 ms | 28 ms |
| 1 | 161 ms | 36 ms |
| 16 | 288 ms | 72 ms |
| 24 | 360 ms | 96 ms |
| 48 | 629 ms | 189 ms |
| 48, every voice's pitch set every grain | 685 ms | 279 ms, plus 60 ms for the 48 locks (~6.7 us a lock) |

About 70 % of the update's wall time is a wait on the DSP. The cores' busy shares stay low during the 48-voice test
(1-11 %; the idle-clock readings are noisy), so NGS does not move the mix onto another ARM core. The CPU left is
about 30 ms fixed plus ~3.3 ms a voice.

The ARM model was fitted as 111 + 12.1 x voices ms (sound-mix-by-pass.md), so the two compare as follows:

| voices | ARM model | NGS (this thread's CPU) |
| --- | --- | --- |
| 16 (a usual scene) | ~300 ms | ~72 ms |
| 48 | ~690 ms | ~190 ms |

The model's figure includes its reverb, and NGS here has none. The update's wall time blocks its thread (3.4 ms of
each 10.7 ms grain at 48 voices), so it needs a thread of its own, as the sound already has.

Not yet covered:

- the SPU2 reverb, which becomes the NGS reverb buss: a different sound and an extra cost;
- decoding the game's VAG samples to PCM: memory and the time per sample load;
- mapping SPU2 ADSR rates to the envelope's points and the pitch register to `playback_scalar`;
- the IOP driver, which stays translated (91-110 ms).

## In the game: sndngs=1 (2026-12-13, first console run pending)

config.txt `sndngs=1` (the default; `sndngs=0` is the ARM mix as before, and a failed setup or a failed update falls
back to it by itself, logged).

- **The split.** host/port/spu2.c keeps everything the driver can see: the registers, the envelopes, the sweeps,
  the blocks' flags, ENDX and ENVX, the reverb and the master volumes. In sndngs mode a voice's stretch only steps
  its envelope and its block position (`voice_step`: no ADPCM decode, no interpolation, no sums). Noise voices are
  still rendered on the ARM.
- **The DSP's side** (host/vita/sndngs.c, behind host/port/sndngs.h): 48 SimpleVoices and 4 MasterBusses (core 0
  dry and wet, core 1 dry and wet). A key on gives the player the sample straight from the model's sound RAM as
  HE-ADPCM (type 1): the HE-VAG table's rows 0-4 are the SPU's filters x 128 (Vita3K's codec/src/pcm.cpp), so no
  decode and no extra memory. The buffers: the intro (SSA to the loop start) once, then the loop (the loop start to
  the end block) for ever, or the whole sample once when the end block does not repeat.
- **Gains and pitch** go once a 512-frame grain, only when they changed: dry L/R and wet L/R = volume x envelope per
  routing bit, pitch / 4096 as the playback scalar.
- **Timing.** The busses run one grain behind the model, and each start gets silent ADPCM blocks in front, so a key on
  sounds at its own frame in the grain (to 28 samples), not at the grain's start.
- **What the DSP does not do the same:** the interpolation (its resampler against the model's cubic), the envelope
  stepped once a grain (10.7 ms) instead of each sample, and frames whose flag nibble is 7 decoded as silence by
  HE-VAG (counted on the log line). Untested on the console: the history reset Vita3K does when the pitch changes,
  and whether the DSP sees sound RAM the CPU just wrote (no user-mode cache write-back exists; ngsproto's buffers
  were written the same way).

Host check (tools/host/sndplay.c with tools/host/ngsstub.c, a software stand-in that decodes as Vita3K does; 30 s of
music110): the ARM path's WAV is unchanged (SHA-1 970a4d9b...); the sndngs WAV has the same loudness per 3 s (RMS
within ~10%) and lines up with the ARM one a grain late, at 10-13 dB SNR (the linear resample and the per-grain gains).

The log has a `kh1-vita: sndngs:` line per watchdog window: grains, the update's time, starts, stops, pitch and gain
pushes, flag-7 blocks and errors. Compare the `sound mix` thread's CPU on the `threads:` line with a sndngs=0 run.

## 0.4.5 on the console (2026-12-13) and 0.4.6's changes

0.4.5 (Destiny Islands, `logs/0.4.4/kh1.log`): the setup worked, 0 errors, 0 flag-7 blocks, the sound right (the
owner). 20-100 starts a window, the update 2.0-2.6 ms a grain. The `sound mix` thread's CPU: median 309 ms a window
at 16-18 voices, against 413 ms in 0.4.4's (world 8, 20-28 voices, the ARM mix): no clear saving at like voices (the
ARM fit gives ~315 ms at 17). 2,000-5,500 gain pushes a window (each two SetVolume calls) and 180-560 pitch pushes.

0.4.6: a gain goes only when it moved more than 1% (or to or from 0), both sides in one sceNgsVoicePatchSetVolumes
(two SetVolume calls if the console refuses it, logged); the sndngs line splits the CPU: the update's own and the
calls' (start, stop, pitch, gain), from the thread's run clocks. Host: the ARM WAV unchanged, the sndngs WAV's SNR
against it unchanged (9-13 dB). Wanted: the same stretch with sndngs=0 and sndngs=1.

## 0.4.6 on the console (2026-12-13): no CPU saved yet

Both 0.4.6 logs ran sndngs=1 (no sndngs=0 run to pair). The update's own CPU (run clocks) is 171 ms a window at a
median of 17 voices (Destiny Islands) and 226 ms at 19 (Agrabah), against ngsproto's 72 ms at 16 voices with one bus,
one patch a voice and PCM. The calls (start, stop, pitch, gain) round to 0 ms; the gain pushes fell to 1,500-3,300 a
window. The `sound mix` thread: median 347 ms (DI) and 410 ms (Agrabah), the same as the ARM mix's 413 ms in 0.4.4's
Agrabah windows. So far the DSP's side costs about what the ARM's decode, interpolation and sums did. Suspects, not
measured: the four busses and two patches a voice (the prototype had one of each), the envelope module (not
bypassed), HE-ADPCM against PCM. Next: a sndngs=0 / 1 pair at one spot, then ngsproto runs that add each of those
in turn.

## 0.4.7 with sndngs=0 against 0.4.6 with sndngs=1 (same rooms)

The `sound mix` thread's CPU (the `threads:` lines, median a window): Agrabah 8:19, ARM 364 ms (17 voices) against
NGS 387 ms (16 voices); 8:5, ARM 492 ms (26 voices) against NGS 422 ms (21 voices). Voice for voice the same: the NGS
backend as it stands saves no CPU. Its update's own CPU (171-226 ms a window) is what to cut, in ngsproto first.
