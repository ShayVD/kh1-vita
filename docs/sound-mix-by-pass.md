# The sound mix by pass (#216)

Issue #216. In the owner's Traverse Town fight (`runtime/hw-manual-20261119-tt/kh1.log`, world 3 room 24, 0.x with
`sndneon=127`, `iopmem=1`, the sound threads on core 1 with the GS worker), the sound took 650-800 ms of CPU a 2 s
window. This note splits the mix (`host/port/spu2.c`) by pass, says where the time goes, and records the two exact
cuts that came out of it and the candidates that were looked at and dropped.

## What the owner's log says

104 watchdog windows with sound. From the `kh1-vita: sound:` lines:

- the tick thread (the driver, `host/port/iop.c`) follows the IOP instruction count, not the tick count: 18 ms for
  2.1 M instructions when idle, 92-134 ms for 8-11 M in the town, 175-201 ms for 17-23 M in the fight. 480 ticks run
  in every window, so a per-tick cost (waking the thread, the lock) is not what grows: about 9-11 ms per million IOP
  instructions throughout;
- the mixer: a least-squares fit over the 104 windows gives **mix ms = 111 + 12.1 x voices on**. The voices count is
  the one at the line's moment, so the fit is rough, but the shape is clear: about 110 ms of every window is fixed
  (the reverb of both cores, the master volumes, the clears, at 0 voices: the idle windows show 75 ms), and each
  playing voice adds ~12 ms per 2 s.

## The per-pass line (opt-in)

`config.txt sndprof=1` (host: `KH1_HOST_SNDPROF=1`; `tests/host/snd_test.c --prof`) times each pass of the mix with
the process clock and counts the voices. It is off by default: it reads the clock twice a pass a voice and twice a
decoded ADPCM block (about 100 K reads per 2 s in a fight), and the line reports the reads so their cost can be
taken out. On the Vita the clock is in microseconds, so a single pass of a few microseconds is timed by chance; summed
over a window the rounding averages out. One line per watchdog window, after the sound line:

    kh1-vita: sound by pass: A ms clears+noise, B envelope, C interpolation, D ADPCM decode, E volumes+sums, F reverb,
    G master; S stretches, V voice-stretches (Q silent by envelope, W by volume, X ended), K blocks, R clock reads,
    sndneon=M

- interpolation is the wave pass less the decode inside it (the pitch counter's stepping, the copy of the decoded
  samples, the 4-tap Catmull-Rom);
- a voice-stretch is one voice mixed over one tick's 200 samples; "silent" ones still cost their envelope and wave
  passes (see bit 7 below), "ended" ones stopped inside the stretch (release to 0, or a block end without a loop).

## Measurements

No Vita run was made (the owner runs the hardware). Two Vita3K routes recorded the sound's input with `sndrec=1`
(`runtime/autopilot/runs/auto-216-1/`, VPK `autopilot-4f5d1c28.vpk`, the route's config with `snd=1 sndrec=1` in place
of `snd=0`): `dj` (Deep Jungle's Bamboo Thicket fight, 18,147 ticks, 75.6 s) and `tt` (the First District, 28,796
ticks). The recordings were replayed on the host by `tests/host/snd_test.c`. Vita3K's own timing is not evidence and
the Mac was at a load of 70-90 during the work, so the numbers below are host replays: a split by pass and ARM
instruction counts, not Vita milliseconds.

### By pass (`snd_test --prof`, macOS arm64 NEON, the whole `dj` replay, ms per 2 s of sound)

| pass | 0:0 (plain C) | 127:1 (before) | 511:1 (now) |
| --- | --- | --- | --- |
| clears + noise | 0.62 | 0.16 | 0.23 |
| envelope | 1.68 | 1.92 | 1.32 |
| interpolation | 15.71 | 5.43 | 4.86 |
| ADPCM decode | 14.53 | 7.66 | 6.34 |
| volumes + sums | 3.04 | 3.02 | 2.21 |
| reverb | 10.30 | 2.82 | 2.26 |
| master | (in the reverb) | 0.25 | 0.35 |

Per 2 s of the `dj` replay: 7,744 voice-stretches (16 voices on average), 36,681 ADPCM blocks, 1.54 M voice
samples; 15 voice-stretches silent by the envelope, 185 by the volumes, 53 ended. The wall times include the clock
reads (107 K per 2 s, about a third of them in the decode) and the machine's load; read them as shares:

- by wall time the ADPCM decode and the interpolation are ~60 % of the mix with the NEON forms (decode ~35 %,
  interpolation ~25 %), then the sums (~13 %), the reverb (~13 %) and the envelope (~8 %). The decode's share is
  inflated by its clock reads; the instruction counts below give it ~18 %;
- silent and ended voices are rare here (~3 % of the voice-stretches): the "voices on" of the sound line are nearly
  all audible.

### ARM instructions in the fight (qemu-arm, cortex-a9 NEON)

The wall times above are a loaded Mac's. For a count that does not depend on the load, `snd_test` was built for
cortex-a9 NEON (`arm-linux-gnueabihf-gcc -O2 -mcpu=cortex-a9 -mfpu=neon -fno-inline-functions-called-once`, in the
`kh1-host-test:1` container) and run under `qemu-arm -d in_asm,exec,nochain`, the instructions summed by function
(stage 8's `tbprof.py`). The fight is the `dj` replay's ticks 13,200-15,600 (10 s, the Bamboo Thicket's Heartless:
the count to tick 15,600 less the count to 13,200). Millions of ARM instructions per 2 s of sound:

| function (pass) | 127:1 (before) | 511:1 (now) | change |
| --- | --- | --- | --- |
| wave_pass_lin (stepping, the samples' copy, interpolation) | 36.3 | 34.2 | -5.8 % |
| decode_block_split (ADPCM) | 20.3 | 20.3 | 0 |
| voice_render (the volumes and sums, inlined) | 19.1 | 16.3 | -15.0 % |
| env_pass (envelope) | 19.1 | 19.1 | 0 |
| reverb_run4b (both cores' reverb) | 15.5 | 15.5 | 0 |
| **these five** | **110.3** | **105.4** | **-4.5 %** |
| the whole replay (the driver too) | 153.5 | 148.5 | -3.2 % |

So in the fight, by ARM instructions: the wave pass ~33 %, the decode ~18 %, the sums ~17 %, the envelope ~17 %, the
reverb ~14 %. The reverb is the fixed cost the owner's idle windows show (~15 M instructions per 2 s whether or not
anything plays). The driver's functions (`recf_*`) are the same in both settings, as they must be.

## The changes

Both are exact (the same samples, checked by `snd_test`), so both are on by default; each is a bit of `sndneon=` so
the existing A/B switches (`sndneonab=1 sndneonb=MASK`) and `snd_test`'s `SNDNEON:IOPMEM` settings cover them.
`sndneon=511` is the new default; `127` is the mix before #216.

- **bit 7 (128): skip a silent voice's interpolation and sums.** A voice whose envelope is 0 over the whole stretch,
  or whose volumes are 0 on every side it is routed to (no sweep), adds `(x * 0) >> 15 = 0` to every sum. Its wave
  pass still steps the pitch counter and decodes its blocks (the loop and end flags, ENDX, the ADPCM history the next
  stretch needs) with nothing interpolated, and its volume sweeps still tick. The envelope pass now ORs the levels it
  writes, which costs one instruction a run.
- **bit 8 (256): two sums, not four, for a voice routed to at most one sum a side.** The mix's general loop adds
  each voice into dry L/R and wet L/R, pointing the unrouted ones at a scratch sink. A quarter of the `dj` fight's
  voice-stretches are dry only (`vmixl`/`vmixr` set, no `vmixel`/`vmixer`): they now store two arrays, not four.

## Candidates looked at and not done

- **The reverb at half rate:** it already is. `reverb()` / `reverb_run4b()` step every other output sample on the
  two inputs' average, and output the average of the last two steps between them (24 kHz at a 48 kHz output; the
  PSX / PS2 SPU runs its reverb at half its 44.1 / 48 kHz rate). There is nothing to halve again without changing
  the sound, so there is no new A/B either.
- **An ADPCM decode cache** keyed by the block's address, bytes and the two history samples (the decode depends on
  all three): measured with a 4,096-entry direct-mapped table in an experiment, 34 % of the `dj` decodes, 40 % of the
  `tt` ones and 49 % of the music110 ones would hit. A hit still compares 24 bytes and copies 56, against a decode of
  ~28 filter steps, and the table (~400 KiB with its outputs) would not stay in the A9's caches next to the game. The
  expected saving is a fraction of the decode's third at best, with a real chance of a loss on the Vita; not done.
- **Batching the tick's IOP work:** the tick thread's time follows the IOP instructions, not the ticks (above), so
  running ticks in batches would save only the per-tick wake and lock, a few ms per 2 s. Not done.
- **Constant-weight interpolation at 48 kHz:** no voice in the recordings plays at pitch 0x1000 (93 % play below it),
  as stage 8 found.

## Follow-ups

- `tests/port_selftest.sh` runs `snd_test` (with `KH1_SNDREC=`) on the settings `0:0 7:0 127:0 127:1`, which leave
  bits 7 and 8 out: `511:1` should be added there (outside this issue's files).
- The `tt` recording's replay goes off its recording at tick ~24,800 (a `sceSifGetOtherData` the recording does not
  hold), with the code before #216 too: the recording or its replay misses something late in the route. The
  comparisons above stop that replay at tick 24,700.
- A hardware run with `sndprof=1` (and `sndneonab=1 sndneonb=127` for the A/B of bits 7 and 8) would give the split
  in Vita milliseconds.
