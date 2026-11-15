# Past 30 fps: stages 8 and 9 (moved from native-plan.md)

The stage 8 (sound) and stage 9 (NEON game math) sections of [native-plan.md](native-plan.md), moved here unchanged
on 2026-11-15 to keep that file under the repository's 512 KiB file limit (tools/check_no_assets.sh). Both stages
are closed. "Above" and "below" in the text refer to native-plan.md's order: these sections sat between "Stage 1
again" and "The GPU thread's recording, split".

### Stage 8: sound on the Vita natively

**Steps 1 and 2 done 2026-10-31** (sound-spec 6, "The driver as C and the mix in passes"): the whole driver is
translated to C at build time rather than function by function, and the mix runs in passes with NEON sums; host
output byte-identical, ~2.5x fewer ARM instructions. **Measured on the Vita and cut further 2026-11-09 (0.0.47)**:
see "Stage 8 on the Vita" below. No short buffers anywhere; the sound threads' time down by a third; step 3 not
needed. **Closed 2026-11-13 (0.4.70)**: every switch timed on the Vita, all kept on (the sound threads -38 to -40%
against 0.0.44's sound, no underruns); see "Stage 8 on the Vita, closed".

Three steps, cheapest first; each stops if the sound line shows no short buffers and its threads' time is small:

1. **More of the driver as C**: profile the IOP instructions per function on the Vita (the interpreter counts
   them), and turn the hot ones into C the way func_00150 / 00434 / 004f0 / 0d8dc were (patched only on a
   matching hash, `KH1_HOST_IOP=nonative` turns them off). The per-tick sequencer and voice loop are the
   candidates. Gain: the tick thread's time roughly halved.
2. **The mix in NEON**: spu2.c's ADPCM decode, the 4-point interpolation and the volume mix four or eight
   samples at a time, and the reverb's taps. Gain: the mixer thread's time roughly halved (the title's music kept
   it busy ~1.2 s per 2 s).
3. **The Vita's own voices (optional)**: sceNgs plays PS-ADPCM (VAG) voices and has a reverb, so the SPU2's voices
   could map to NGS voices and the mix leave the A9. It does not match the SPU2 exactly (ADSR rates, the reverb
   algorithm, no pitch modulation), so it is a choice to make only if 1 and 2 are not enough.

- The driver itself (sequences, banks, the SE table) stays the disc's: rewriting it from its formats is not
  planned (sound-spec 6 explains why the port runs it).
- **Tested by**: tools/host/sndplay.c's WAV over music110 and the Dive run's WAV byte-identical for steps 1-2 (a
  NEON mix may differ by rounding: then within one LSB, checked by a sample compare); the Vita's sound line.

#### Stage 8 on the Vita (0.0.47, 2026-11-09): the first numbers, the callbacks as C, the mix in NEON

**How it was measured.** One VPK (0.0.47) with every change behind a switch, and the switch flipped every watchdog
window inside one run (`sndneonab=1`, `iopcbab=1`, below), so "off" and "on" see the same scenes a window apart.
Two pad scripts on Shay's Vita (renderer=native, the sound on cores 0-2 above the game's threads, sndprio=-4: core 3
was refused, no CapUnlocker): dive_en.txt to frame 11,600 (the title and its music, New Game, the Dive) and
shop_vita.txt to 10,100 (the title, a save, the world map, Depart, a Traverse Town walk). Every number is a mean of
the 2 s windows in a stretch; "ms" is the thread's wall time in the driver or the mix per 2 s window (preemption
included); "pics" the pictures shown in the window.

**The first numbers (everything off, as main 0.0.44 ran).**

| stretch | voices | tick ms | mix ms | short buffers | IOP instructions (interpreted) |
| --- | --- | --- | --- | --- | --- |
| title, idle (dive_en 0-1,000) | 0 | 28 | 158 | 0 | 2.1 M (0) |
| title music (dive_en 1,800-3,000) | 23 | 152 | 660 | 0 | 10.5 M (15 K) |
| the Dive (dive_en 8,000-11,600) | 14 | 240 | 453 | 0 | 9.1 M (0.98 M) |
| world map, Depart (shop_vita 4,400-8,000) | 15 | 173 | 533 | 0 | 9.3 M (0.61 M) |
| Traverse Town walk (shop_vita 8,000-10,100) | 21 | 190 | 626 | 0 | 9.7 M (0.44 M) |

No buffer came out short in any window of any run, at sndprio=-4. The two threads took ~700-820 ms of the 2 s in
the busy stretches (the mixer about two thirds of it), on the same cores as the game, the GS worker and the GPU
thread. The tick thread never waited for the lock (0-1 ms a window: the game's own RPCs are short).

**Step 1: the driver's callbacks as C** (tools/host/iop_translate.py). The sound line's new count of the
instructions the interpreter still ran (0.98 M a window in the Dive) pointed at the translator, not at the driver's
hot functions: a profile (iop.c built with `-DKH1_IOP_PROF`, the host runner over the Dive, `KH1_HOST_IOPPROF=FILE`)
put 97% of them in +0x2a10 ... +0x2fb8, a dozen functions the driver keeps in a table in its data (+0xecc8) and calls
with jalr: the sequencer's event handlers. The translator only took `jal` targets and lui / addiu pointers, so these
ran on the interpreter, nested, at every queued send. It now also takes every code pointer in the data that starts
right after a `jr ra` and that no function found before reaches: 263 of 269 functions as C (was 93 of 98; 170 of
them callbacks; the 6 left can block). The functions found before are checked to come out the same, and the
translation marks the callbacks so they can be switched: config.txt `iopcb=0` (host `KH1_HOST_IOP=nocb`) leaves them
to the interpreter, `iopcbab=1` switches them every window (iop.c `kh1_iop_set_callbacks`, under the sound lock).

**Step 2: the mix in NEON** (host/port/spu2.c, config.txt `sndneon=MASK`, host `KH1_HOST_SNDNEON`, 7 by default;
`sndneonab=1` alternates it with 0 every window):
- bit 0, the interpolation (wave_pass_lin): the samples a voice's stretch steps into are first copied out of the
  ADPCM blocks into one line (block ends, loops and a stop at the same points as before), then four outputs at a
  time take their four inputs from the line and their weights from the table; the sum in 32 bits and the
  saturating narrow are the C's clamp exactly. The copy works a block's run at a time.
- bit 1, the reverb (reverb_run4): both cores' left and right as four lanes (each lane its side's taps and
  coefficients, loads and stores per lane), the C's arithmetic in the C's order. A core's two sides share a work
  area and the lanes read a stage's taps for both before storing either, so the preset's offsets are checked once a
  stretch for a store that lands on a tap the other side reads in the same stage; then (or when the cores' reverbs
  are not both on and in step) the C runs.
- bit 2, the master volumes and core 0 into core 1, four samples at a time.
- Not done: the ADPCM decode. Each sample depends on the two before it (the filter), so only the nibble's shift
  could go four wide; the decode is ~15 ARM instructions a sample and 14% of what is left of the mix.
- qemu-arm instruction counts (3 s of music110): interpolation pass 94.5 M -> 33.7 M, reverb 54 M -> 30 M, the
  volumes 14.9 M -> 1.5 M; the whole sndplay run 306 M -> 183 M.

**The A/B on the Vita** (same runs, all off = `sndneon=0 iopcb=0`, all on = the defaults):

| stretch | tick ms off -> on | mix ms off -> on | both threads | pics / 2 s off -> on |
| --- | --- | --- | --- | --- |
| title, idle | 28 -> 30 | 158 -> 77 | 186 -> 107 | 121 -> 113 (the logos; noise) |
| title music | 152 -> 147 | 660 -> 374 | 812 -> 521 (-36%) | 139 -> 146 |
| the Dive | 240 -> 167 | 453 -> 270 | 693 -> 437 (-37%) | 57.1 -> 62.8 |
| world map, Depart | 173 -> 125 | 533 -> 311 | 706 -> 436 (-38%) | 43.2 -> 45.6 |
| Traverse Town walk | 190 -> 157 | 626 -> 379 | 816 -> 536 (-34%) | 25.9 -> 27.1 |

Each switch alone (dive2 / tt2 for iopcb, dive / tt for sndneon): the callbacks take the tick thread's queued sends
from ~88 to ~19 ms a window in the Dive (the interpreted instructions from ~1 M to ~2 K) and leave the mix alone; the
NEON passes take the mix from 461 to 258 (Dive), 661 to 376 (title music), 629 to 381 (TT walk) and leave the ticks
alone. The frame rate gains are a few percent and noisy (the windows alternate, and a stretch's scenes are not all
alike), but the sound now takes ~0.25 s less of the three cores every 2 s.

**Checked.**
- tools/host/sndplay.c, 30 s of music110: the same WAV (SHA-1 970a4d9b...) from main's code and from every mask and
  iopcb setting, on x86 (`-m32`) and on ARM (cortex-a9 NEON, `-mfpu=neon`, under qemu-arm); the same IOP instruction
  count (110,962,475). All 38 music .dat files on the disc, 20 s each, ARM NEON, masks 7 and 1 against main's code:
  identical (the NEON mix is exact, no 1-LSB slack needed).
- The host runner over dive_en.txt to frame 91,000 (`KH1_HOST_SND=wav:`): the 291 MB WAV (SHA-1 d7f5d0ef...) and the
  log the same for sndneon 0 and 7 with the 93-function translation, and for the 263-function one with and without
  `KH1_HOST_IOP=nocb`; the same 2,013,470,563 IOP instructions. The x86 host has no NEON, so this run checks the
  passes' C forms and the callbacks; the NEON forms are checked by sndplay on ARM.
- The Vita: no short buffers in any window of the six runs. Nobody has listened to 0.0.47 yet: the samples are the
  host's, the Vita's ears are still to come.

**What is left.** Per 2 s in the busy rooms: ~150-170 ms of ticks (the driver's own C now: its memory helpers check
bounds and alignment on every access) and ~270-380 ms of mixing (what is left: the wave pass ~33%, the reverb ~30%,
the ADPCM decode ~25%). Step 3 (sceNgs) is not needed for the sound to play clean; it would only give back that
time, at the cost of the SPU2's exact behaviour.

**The tools.** The sound line now reads `... I IOP instructions (J interpreted) ..., sndneon=M; ticking: L ms waiting
for the lock, D ms in the queued sends (Q IOP instructions), iopcb=C`. tools/vita/sndab.py averages a run's windows by form and stretch
(`python3 tools/vita/sndab.py kh1.log 0,1800,3000,8000,11700 --cb`).

#### Stage 8, what was left (2026-11-11): the driver's fast form, four more mix forms, the equality test

**The equality test.** host/port/iop.c can now record everything the driver takes from outside, in order
(`kh1_iop_rec`): the module, libsd's presets, each RPC's bytes, each tick, the bytes each sceSifGetOtherData pulled
from the EE, and, in the Vita's deferred mode, the ENVX answers the driver got. The Vita records with config.txt
`sndrec=1` (ux0:data/kh1/sndrec.bin, flushed every watchdog window, off by default); tools/host/sndplay.c with
`SNDPLAY_REC=FILE`. tests/host/snd_test.c replays a recording through the driver and the mix once per setting
(`SNDNEON:IOPMEM`), each in its own process, and compares every output sample and the IOP instruction count with the
first setting's (the plain C, `0:0`). It also prints how often each form ran, so a pass says what it covered. A
recording holds disc bytes, so none is in the repo: `KH1_SNDREC=FILE[:FILE]` makes tests/port_selftest.sh run it
(x86 and, with the cross gcc and qemu-arm, cortex-a9 NEON).

**The changes**, each behind a switch, on by default:

- config.txt `iopmem=1` (host `KH1_HOST_IOPMEM`): the build translates the driver twice (iop_translate.py's output
  is included twice by iop.c). `iopmem=0` is the old checked form. The fast form:
  - masks each access into the 2 MiB. The IOP's RAM mirrors itself every 2 MiB, so in-range accesses are the same,
    and the checked form reports any access outside RAM (none in any recording);
  - hands a "closed" callee (all of its calls stay in translated C: 114 of 263) only the registers it and its
    callees keep, and takes back only those they write;
  - calls the SPU2 model directly for libsd imports. Before, each import was a full hand-over plus hle()'s
    string-compared dispatch.
  - `iopmemab=1` alternates the two forms every watchdog window.
- config.txt `sndneon=` new bits (127 by default; 7 is 0.0.47's mix; `sndneonb=MASK` sets the mask `sndneonab=1`
  alternates with, 0 by default):
  - bit 3: the ADPCM decode in two parts. NEON shifts all 28 nibbles first, then the filter runs with an `ssat`
    clamp; a filter-0 block is the shifted values.
  - bit 4: the envelope pass. Its division by the increment (always a power of two; the A9 has no divide) is a
    shift, and its constant runs are stored four at a time. In the instruction profile this pass was the largest
    single cost of the mix (~29%), almost all of it the one-at-a-time fill.
  - bit 5: the reverb's memory moved more cheaply, with reverb_run4's arithmetic unchanged. Each tap is a pointer,
    remade only when a tap reaches its buffer's end, in place of 56 masked addresses a step. The wet and dry sums
    move four frames at a time through a 4x4 transpose.
  - bit 6: a noise-generator stretch in which the timer does not run out is applied at once. Its level is written
    only when a voice plays the noise.
- Looked at and not done: a constant-weight interpolation for voices at exactly 48 kHz. No voice in the recordings
  plays at step 0x1000 (92% upsample), so it would never run.

**Checked.**
- snd_test over two sndplay recordings: music110 and music100, 30 s each, 7,210 ticks, 111 M and 39 M IOP
  instructions. Settings 0:0, 7:0, 7:1, 127:0 and 127:1 give the same samples and the same instruction count on:
  - macOS arm64 (NEON);
  - arm-linux-gnueabihf cortex-a9 NEON under qemu-arm.
- Every new form ran in those comparisons: 7,210 reverb_run4b calls, 604 K split decodes.
- Two deliberate breaks are caught: the decode's filter-0 history off by one sample (33 K samples differ), and one
  reverb tap's pointer off by one (941 K differ).
- music110's WAV from sndplay is still SHA-1 970a4d9b..., as in 0.0.47.

**Host numbers.** ARM instructions under qemu-arm, 960 ticks of music110, by pass, 0.0.47's mix
(`sndneon=7`, checked driver) -> this one (`127`, `iopmem=1`):

| | 7:0 | 127:1 |
| --- | --- | --- |
| the whole replay | 17.6 M | 15.7 M before bits 4 and 6 |
| env_pass | 4.96 M | 4.66 M before bit 4's NEON runs |
| __udivsi3 (the envelope's divide) | 0.76 M | 0 |
| the reverb | 0.68 M (run4) | 0.59 M (run4b) |
| the driver's hot functions (0a2a8, 04568, 00650, 09e14, 04980) | 2.84 M | 1.24 M |

Under qemu-arm the driver's ticks over the whole 30 s took 10.7 s checked and 6.4 s fast (before the direct libsd
calls). The x86 / macOS wall times are not worth quoting: the machine ran at a load of ~56 during this work.

**On the Vita.** Measured 2026-11-13 with VPK 0.4.70: see "Stage 8 on the Vita, closed" below.

#### Stage 8 on the Vita, closed (0.4.70, 2026-11-13)

**How it was measured.** VPK 0.4.70 (main 290f25d9, every stage 8 switch on by default), on the user's Vita,
renderer=native fps=1 wide=1. The sound runs on cores 0-2 (core 3 still refused). Two routes, each switch alternated
every 2 s watchdog window inside one run, as in 0.0.47:
- `di`: distart=1 to frame 8,000. The title and its music (1,000-3,000), then the Destiny Islands room from ~3,600.
- `dive`: dive_en.txt to 11,600. The title music, the Dive's map, then the floor breaking and the first fight
  (10,000-11,700).

The "threads ms" columns come from the `threads:` line: the scheduler's run time per window for the game, GS worker,
GPU and the three sound threads (ticks + mix + out). tools/vita/sndab.py has two new switches:
- `--all` groups the windows by sndneon / iopcb / iopmem together;
- `--threads` adds the threads columns. The threads line is printed at the end of the same watchdog pass as the
  sound line, so it is the same window's.

**Everything off vs everything on** (`sndneonab=1 sndneonb=0 iopcbab=1 iopmemab=1`: 0.0.44's sound against today's):

| stretch | tick ms off -> on | mix ms off -> on | sound threads ms | game ms | GPU ms | pics / 2 s |
| --- | --- | --- | --- | --- | --- | --- |
| DI: title music | 121 -> 75 | 585 -> 328 | 780 -> 473 (-39%) | 391 -> 350 | 731 -> 711 | 121 -> 114 |
| DI: the room (3,600-8,000) | 210 -> 101 | 395 -> 229 | 690 -> 415 (-40%) | 1,143 -> 1,191 | 1,195 -> 1,235 | 57.7 -> 57.5 |
| Dive: title music | 127 -> 83 | 627 -> 354 | 827 -> 512 (-38%) | 465 -> 472 | 818 -> 890 | 119.6 -> 120.4 |
| Dive: the map (3,000-8,000) | 207 -> 102 | 429 -> 247 | 718 -> 431 (-40%) | 883 -> 912 | 1,120 -> 1,119 | 59.5 -> 57.5 |
| Dive: floor, fight (10,000-11,700) | 227 -> 118 | 468 -> 283 | 775 -> 482 (-38%) | 1,013 -> 1,048 | 970 -> 1,033 | 58.1 -> 59.1 |

**0.0.47's sound vs today's** (`sndneonab=1 sndneonb=7 iopmemab=1`: the four new mix forms and the driver's fast
form together; iopcb stays on):

| stretch | tick ms (iopmem 0 -> 1) | mix ms (sndneon 7 -> 127) | sound threads ms |
| --- | --- | --- | --- |
| DI: title music | 120 -> 75 | 354 -> 327 | 548 -> 473 |
| DI: the room | 137 -> 101 | 234 -> 229 | 454 -> 414 |
| Dive: the map | 140 -> 102 | 257 -> 246 | 480 -> 430 |
| Dive: 8,000-10,000 | 140 -> 102 | 242 -> 234 | 465 -> 421 |
| Dive: floor, fight | 156 -> 117 | 282 -> 282 | 519 -> 480 |

**Each new mix bit alone** (`sndneonb=` 127 without bit 3, 4, 5 or 6; `di`): in the room, where the two forms' windows
play the same voices (11.5 a window), each bit is worth 0-3 ms of the mix per 2 s. That is within the noise:
- bit 3 (the split ADPCM decode): 233 -> 230;
- bit 4 (the envelope runs): 229 -> 230;
- bit 5 (the reverb's pointers): 227 -> 230;
- bit 6 (the noise stretch): 231 -> 230.

Over the title music the "off" windows happened to fall on more voices (23 vs 21), so that stretch does not split
the bits fairly.

**What it shows.**
- No short buffer in any window of the eight runs (~300 windows): no underruns, with or without the switches.
- Stage 8 as a whole takes ~0.28-0.31 s of the three cores' time back every 2 s in busy rooms (-38 to -40% of the
  sound threads).
- The pictures and frames per 2 s do not move. Destiny Islands and the Dive run at the 30 fps cap with fps=1, so here
  the time freed shows as idle time, not as FPS. The game and GPU threads' own ms are within their window-to-window
  noise (±5%).
- iopmem=1 (the driver's fast form) is the biggest of the 2026-11-11 changes: the tick thread -26 to -28%
  (137-156 -> 101-117 ms).
- The four new mix bits together give 3-8% of the mix (5-27 ms per 2 s); one at a time they are below the noise.

**Defaults.** Every switch wins or ties, and every form is exact (the equality test below), so all stay on:
- `sndneon=127`, `iopcb=1`, `iopmem=1`;
- the off switches stay for comparisons: `sndneon=0` or a mask, `iopcb=0`, `iopmem=0`, and `sndneonab` /
  `sndneonb` / `iopcbab` / `iopmemab` for A/B runs.

**The equality test.** tests/host/snd_test.c, main's code, macOS arm64 (NEON), over the stage8-mix recordings of
music110 and music100 (30 s each). These settings give the same samples and the same 110,962,475 IOP instructions
as the plain C (`0:0`): 0:1, 7:1, 127:0, 127:1, each new bit alone (15, 23, 39, 71) and 127 without each new bit
(119, 111, 95, 63). A `sndrec=1` run (`di`, 8,000 frames) recorded the Vita's own driver input. That recording is
17 MB: the title, its music and the Destiny Islands room, 33,396 ticks (139 s), 550 M IOP instructions. Over it,
settings 0:0, 7:0, 7:1, 127:0, 127:1, 119:1, 111:1, 95:1 and 63:1 give the same samples and instruction count.
Every form ran: run4b 33,371 times, the split decode 1.8 M blocks. The recording holds disc bytes, so it is not in
the repo.

**Listened.** Nobody has listened on the Vita in this session; the runs were unattended. The sound line's short
buffers (0) and the equality test are the checks. A listen on the user's next play is still the one to make.

**What is left of stage 8: nothing worth doing now.**
- Step 3 (sceNgs voices) is not needed: no underruns, and the sound threads are at ~0.42-0.48 s per 2 s on
  three cores whose other threads keep the game at its cap.
- A constant-weight 48 kHz interpolation would never run (see above).
- The ADPCM filter cannot go wider than bit 3 does: each sample depends on the two before it.
- Core 3 (`sndcore=3`, refused without CapUnlocker) would move the sound off the game's cores. It is a choice for the
  user's setup, not a stage 8 change.

### Stage 9: NEON in the game's hot math

Last, because it only matters once the game thread's own code (~0.66 s per 2.4 s in the Dive) is the limit.

- First a profile of game code on the A9 (the qemu instruction counter of session 143 per function, then a Vita
  log): matrix and vector helpers (libvu0.c's sceVu0 calls, port code already), the skeleton build
  (func_00163490 and P21's Euler to matrix, renderer-spec 2.4), collision (mapcoll / colobj), particles (ppp).
- libvu0.c is port code: NEON it directly. For game functions, a **port override table**: the Vita build links a
  hand-written NEON function in place of the matching C by name, listed in one file, with the matching C kept
  and a host test comparing both on recorded inputs (bit-exact, or within the tolerance the caller allows, as
  vu1nat=2 does for the VU1 programs).
- **Gain**: game thread −0.1 to −0.2 s; more in busy rooms with many skeletons.
- **Tested by**: per-function differential tests on inputs captured from a Dive run; the census and pad
  scripts reaching the same frames with the same positions (dive_en.txt to 91,000).

#### Stage 9, first part (0.0.40, 2026-11-08): the profile, the override table, four NEON overrides

**The profile.** host/null/pcprof.c (`KH1_HOST_PCPROF=F:N:FILE`, Linux only) samples the game thread's pc and lr
every millisecond of that thread's CPU time (a CLOCK_THREAD_CPUTIME_ID timer aimed at the thread). tools/host/pcprof.py
maps the samples to functions with nm: self time, plus the leaf helpers (libvu0, PlatVu0, libm) under their callers.
The ARM build under qemu-arm (`KH1_HOST_GSQ=1 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1`, dive_en.txt, frames 4,000-18,000:
the Dive's map, the floor breaking, the fights) gave 232,966 samples. qemu's time is not the A9's (its VFP and NEON
are emulated, so float code weighs more than it does on the Vita), so take it as a ranking only. The VU1 programs
(`nat_*`, `tr_*`), the walk, the GS model and the ring copies are other stages' areas. Of the rest, the game's own
math:

| function | what | share | |
| --- | --- | --- | --- |
| func_00162c5c | a 4x4 product (the game's asm; port C in asm_c.c), mostly the skeleton build's | 2.43 % | override |
| func_001606d0 | mdldraw: a model's draw lists (the bone matrices into its packets) | 1.18 % | too big |
| func_001636d0 | the skeleton's IK pass (unmatched, shift/unmatched) | 0.96 % | asm |
| PlatVu0RotRows + libm | P21 (func_00162cd0): a bone's Euler angles to its matrix, six sinf / cosf a call | ~0.9 % | override |
| func_00115940 | mapcoll: a map triangle against the query box | 0.76 % | override |
| func_0015fd20 | mdlgs: a model's GS packets | 0.71 % | |
| sceVu0RotMatrix | libvu0 (already NEON, #18), xs_dh_break's shards | 0.62 % | |
| func_001655e0 | objmotion | 0.48 % | |
| func_00162848 | a point (w 1) through a matrix (the bone's position) | 0.46 % | override |
| func_00107ab8 | three points' clip test (VU0 asm) | 0.43 % | |
| sceVu0FTOI4Vector | libvu0, xs_dh_break's shard corners | 0.38 % | |
| func_00183be0, func_0011ab88 (colobj), func_00120ef0 | ppp's world matrices, object collision, vecutil | 0.35-0.38 % each | |

By stretch: the Dive's map (4,000-9,000) and the fights (12,700-18,000) look alike (func_00162c5c 3.0 % / 2.2 %);
the floor breaking (10,000-12,600) adds xs_dh_break's own code (4.0 %), sceVu0RotMatrix (3.8 %) and
sceVu0FTOI4Vector (2.5 %). The particles (ppp*) are each under 0.2 %.

**The port override table** (host/ovr/overrides.tsv): the game functions an ARM build (the Vita, and
`tools/vita/build.py --linux-arm`) replaces by name. The game's object is compiled as always; then
tools/vita/build.py runs objcopy on it: `--weaken-symbol=func_X` and `--add-symbol kh1c_func_X=<the same
code>`. host/ovr's strong func_X then takes every call (those from the game's own file too: their relocations name
func_X), and calls kh1c_func_X when its bit of `kh1_ovr_mask` is 0. func_00162c5c is port code, so asm_c.c names
its C kh1c_func_00162c5c and makes func_00162c5c a weak alias. src/ and kh1.elf are untouched. The x86 host links no
host/ovr, so it runs the matching C as before.

- config `neon=MASK` (host `KH1_HOST_NEON`): bit 0 P21, 1 the 4x4 product, 2 the point, 3 the box test; every bit
  by default, `neon=0` runs the matching C for all.
- config `neonprof=1` (host `KH1_HOST_NEONPROF`): times 1 call in 16 of each, either form, and adds a watchdog line:
  `neon=0x...: p21 N calls M ms; mtxmul ...` (M estimated for every call).
- host `KH1_HOST_NEONCAP=DIR[:N]`: each override runs the matching C and records its inputs and results
  (host/ovr/capture.h) for tests/host/ovr_test.c.

**The forms** (host/ovr/forms.h) are pure functions, shared by the overrides and the test. Each lane does the C's
operations in the C's order: a multiply rounded, then an add rounded. VMLA is not fused, and -ffp-contract=off keeps
the C unfused too. So the bits are the C's except where an operand or a result is denormal: ARMv7's NEON flushes those
to a signed zero, as for libvu0.c's 0.0.33 forms.

- func_00162c5c: four rows of vmul / vmla by lane, every load before the stores (d may be a or b).
- func_00162848: the same, with the C's `m[3] * 1.0` as an add of m[3] (exact).
- func_00162cd0: PlatVu0RotRows's two 3x3 products as three-term sums from 0 over the whole factors (zeros and
  ones included, so even zero signs match). The six cosf / sinf are remembered by the angle's bits: a direct-mapped
  table of 4,096, the same arguments and libm's same results, as libvu0's memo. A skeleton keeps most of its angles
  from one frame to the next.
- func_00115940: the C's six sign-flag tests (box max − the vertices, the vertices − box min, per axis) have no side
  effects, so they are taken at once. A triangle's unused fourth lane is forced set, as the C's 0xe0 mask leaves it.

**Checked.**
- tests/host/ovr_test.c compares each form with the port's matching C (PlatVu0RotRows from vu0.c, src/hand/vu0.c's
  bodies, asm_c.c's, mapcoll.c's tests through PlatVu0SubFlags) bit for bit, on random cases (signed zeros, ones,
  cancellations, 2^-20 to 2^20, faces of the box) and on 1.46 M calls recorded in a Dive run (`KH1_HOST_NEONCAP`,
  frames 0-18,000).
  - The x86 host (`-m32 -msse2 -mfpmath=sse`, as census.py builds the game): 0 differences.
  - arm-linux-gnueabihf (Cortex-A9 NEON) under qemu-arm: 0 differences, 7 product cases that differ only by a
    denormal.
  - aarch64 (macOS arm64): 0 differences.
  - The recorded ARM results equal the x86 C's too, P21 included (glibc's sinf / cosf on both).
  - Four deliberate breaks (`-DKH1_OVR_BREAK=1..4`: the product's sum reassociated, the point's last two terms
    swapped, the memo trusting a slot without its angle, the box test reading a triangle's unused lane) are each
    caught on all three. tests/port_selftest.sh runs the x86 and qemu-arm sets and fails if a break passes.
    (A −0 start to P21's sums was tried as a break first: no output can differ, since each sum adds a +0 or a
    nonzero term after the first.)
- The ARM build under qemu-arm, dive_en.txt to frame 18,000 with GS digests every 50 frames
  (`KH1_HOST_GSQ_CHECK=50`): all 360 digests identical with every override on and with `KH1_HOST_NEON=0`, and with
  each bit alone to 5,200. Two runs with the overrides off agree with each other too.
- Vita3K (0.0.40, dive_en.txt to 11,600): runs clean to `frames: stop`, 0 bad DMA sends, the default and
  `neonprof=1` alike. With neonprof, a 2 s window holds about 5-15 K P21 calls, 42 K products, 38 K points and
  16-24 K box tests (Vita3K's ms are its JIT's, not the A9's).
- **A host-only finding**: under qemu-arm with `KH1_HOST_NEONPROF=1`, the run crashes at frame 4,741 in mapcoll
  (func_00119128 -> func_00104eb0 reads a triangle index far out of range). It crashes with `KH1_HOST_NEON=0` too
  (the matching C, only the timing added), and it does not crash with the clock reads replaced by a count, or with
  glibc's clock_gettime replaced by the raw system call. A run slowed another way (the capture's writes) does not
  crash, but its digests leave the others' at frame 13,500 (the fights). So the host has a path that depends on
  wall-clock time. It is not the overrides'. `KH1_HOST_SEGVPC=1` (pcprof.c) prints a fault's pc / lr.
- **Vita A/B (2026-11-08, Shay's Vita, hw_run.sh, VPK 0.0.40, dive_en.txt to 11,600, `vu1=1 renderer=native
  wide=1`, off / on / off / on, one run each)**: every run reached `frames: stop`. The `split:` line's "the rest
  (the game's code)", ms a 2 s window:

  | run | neon | all 101 windows | windows 31+ (the map on) |
  |---|---|---|---|
  | 1 | 0 | 778.9 | 811.4 |
  | 2 | default | 740.2 | 752.3 |
  | 3 | 0 | 770.4 | 795.9 |
  | 4 | default | 749.9 | 773.4 |

  Off 774.6 against on 745.0: −30 ms a window, 3.8 % of the game's code (windows 31+: −41 ms, 5.1 %), a little more
  than qemu's shares suggested (the A9's scalar VFP is slower against NEON than qemu's). About 0.015 s of game
  thread a second, so well short of the stage's −0.1 to −0.2 s.
- `neonprof=1` (run 5, windows 31+): a window holds about 8.1 K P21 calls, 37.7 K products, 33.3 K points and
  19.4 K box tests. Its ms (24 / 46 / 35 / 26 a window, 1-3 µs a call) are mostly the timer: each timed call reads
  sceKernelGetProcessTimeWide twice, a system call of about a µs, so they are an upper bound, good for the counts
  and for spotting a function gone slow, not for the saving. The run's game code was 766.8 ms a window, between the
  off and on runs'.
- Next candidates by the profile: func_001606d0's matrix products (VU_MUL_MTX), sceVu0FTOI4Vector and the
  remaining libvu0 calls (port code: NEON in libvu0.c directly), func_00107ab8.

#### Stage 9, round 2 (0.0.71, 2026-11-09): Traverse Town, the Gummi flight, the fights; three more overrides

**The profiles.** The ARM build under qemu-arm (`KH1_HOST_GSQ=1 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1`, pcprof as in the
first part) over three routes: Traverse Town's First District walk (gbx_en.txt, frames 8,000-10,050, 15,771
samples), the Gummi flight (gummi_en.txt, 8,400-11,000, 7,682) and the Dive's fights (fight_en.txt, 12,700-18,000,
15,973). Two things about this host first:

- qemu-arm now runs in the kh1fast VM on an aarch64 host. It emulates each NEON instruction by a helper and delivers
  the profile's signal only at the end of a translation block, so a NEON callee's time lands on its caller's return
  address: func_001636d0 (the IK pass) showed 15.9 % "self" in Traverse Town, 2,307 of its 2,504 samples on the
  instruction after a call, most of them after `bl func_00162c5c` (the round 1 product). Counting return-address
  samples as the callee's: func_00162c5c 12.3 % / 1.2 % / 9.3 % (TT / Gummi / fights), sceVu0MulMatrix 5.4 / 24.6 /
  2.7 %, sceVu0RotMatrixX/Y/Z 2.8 / 20.7 / 1.7 %. Those are NEON already (round 1, libvu0's 0.0.33 forms) and far
  heavier under qemu than on the A9; the ranking below is of the scalar code only.
- With vu0r on (the VU0 packet builders, default 0xff) the ARM build faults at gbx_en.txt's frame 2,638 and
  fight_en.txt's 5,225 in kh1_vu0r_func_001b3870 (vu_lq reading 0xa69c880): reported to the vu0-effects session;
  these runs use `KH1_HOST_VU0R=0xef` (that one builder off).

Self time, return-address samples apart, of the game's own scalar code (the vu0r builders' translated ops, vu_fmac /
vu_clipw / vu_ftoi / vu0_set, are another stage's: 14.8 % + 3.7 % + 3.0 % + 1.7 % in the fights):

| function | what | TT | Gummi | fights | |
| --- | --- | --- | --- | --- | --- |
| func_00107ab8 | grideff: a map grid cell's box, eight corners through the camera and clipped (VU0 asm, port C) | 18.5 % | 2.3 % | 1.8 % | override |
| func_001606d0 | mdldraw: a model's bone matrices through the camera (VU_MUL_MTX, four PlatVu0Apply a bone) | 4.4 % | 0.8 % | 4.2 % | override |
| func_00162cd0 | P21 (round 1's override, its cosf / sinf) | 3.7 % | 0.5 % | 4.1 % | done |
| func_0015fd20 | mdlgs: the bone matrices copied into the GS packets (memcpy) | 2.3 % | 0.4 % | 2.0 % | a copy |
| aabb | mapcoll's box test (round 1's override) | 1.7 % | 0.2 % | 1.1 % | done |
| func_0024edf0 | the same eight-corner test for objvis / ppp / the shadows / the rooms (port C, asm_c.c) | 1.2 % | | 0.3 % | override |
| func_00164768, func_001627d0 | a motion curve's value, a vector helper | 0.5 % each | | 0.7 / 0.3 % | |

func_001636d0 (the IK pass) keeps 1.2 % / 0.8 % of its own once its callees' samples move to them, the Gummi's wm.x
code (wm_00f65480, wm_00f5dd78, wm_00f3be50) under 1.4 % each: their time is libvu0's. The gummi-perf branch
(feat/gummi-perf, not merged) changes VU1 draws only, none of these.

**The overrides** (host/ovr/overrides.tsv, bits 4-6; `neon=0xf` runs round 1's alone, `neon=0` none):

- **bit 4, func_00107ab8** (src/hand/vu0.c, weakened by the table; host/ovr/clip.c) and **bit 5, func_0024edf0**
  (host/port/asm_c.c, now kh1c_func_0024edf0 with a weak alias, as func_00162c5c): forms.h's ovr_clip8. The C runs
  eight PlatVu0Apply and PlatVu0ClipW, six VFP compares a point, each a vcmpe and a vmrs into the flags (48 a call).
  The NEON form takes four points a pass: the four products as round 1's rows (a multiply, then three
  multiply-adds by lane: the C's order, VMLA unfused), a vtrn to x, y, z and w of the four, then the six tests as
  lane compares against vabs(w) and its negation, ANDed and ORed across the lanes. The C's w (|w| but a −0 or NaN
  kept) and vabs's give the same compares. func_00107ab8 counts the first seven corners' +z only: the second pass
  masks the eighth lane.
- **bit 6, func_001606d0** (host/ovr/mdl.c): the function's C copied from src/model/mdldraw.nostrict.c with only
  VU_LOAD_MTX / VU_MUL_MTX changed: the product is ovr_mtxmul (row i of d = vu_mtx applied to row i of s, the
  macro's four PlatVu0Apply). tools/host/ovrcopy.py (in port_selftest.sh) checks that every other line of the copy is
  still the source's text; a change to the source's function fails it until mdl.c follows (a deliberately changed
  line was caught). mdldraw's own time is nearly all in that loop (about 1,280 of its 1,374 TT and fight samples, on vu.h's
  PlatVu0Apply lines and the loop's).
- Not taken: func_0015fd20 (the matrices' copy is a memcpy into uncached packets: no arithmetic), the IK pass (its
  time is its callees', overridden in round 1), libvu0's MulMatrix / Rot* (NEON since 0.0.33), wm.x's callers of them.

**Checked.**
- tests/host/ovr_test.c: clip8 / cull8 against src/hand/vu0.c's func_00107ab8 body and asm_c.c's func_0024edf0 on
  random boxes (a random matrix, or a scaled identity so that corners sit exactly on ±|w|; w 1, random, ±0; the
  answers 0 / 1 / 2 a third each) and on 284,622 + 73,915 calls recorded from gbx_en.txt to 10,100
  (`KH1_HOST_NEONCAP`): 0 differences on the x86 host (`-m32 -msse2`), arm-linux-gnueabihf NEON under qemu-arm (and
  176 product cases that differ only by a denormal, round 1's tolerance) and aarch64. Break 5 (the eighth corner's
  +z counted) is caught on all three; port_selftest.sh runs breaks 1-5.
- The ARM build under qemu-arm with GS digests every 50 frames (`KH1_HOST_TRACE=2 KH1_HOST_GSQ_CHECK=50`),
  `KH1_HOST_NEON=0xf` against every bit: gbx_en.txt to 10,100 (202 digests), gummi_en.txt to 11,000 (220) and
  fight_en.txt to 18,000 (360) all identical, and the runs' logs (Sora's positions on the pad's goto lines) the same.
- **Vita A/B** (Shay's Vita, hw_run.sh, VPK 0.0.71, `renderer=native fps=1`, `neon=0xf` (round 1) against the
  default (every bit), the pad scripts tt_vita.txt to 7,000 (the walk 3,400-5,600), gummi_vita.txt to 11,500 (the
  flight 8,400-11,000) and fight_en.txt to 18,000 (the fights 12,700-18,000)). Every run reached `frames: stop`. The
  split's "the rest (the game's code)" in ms a 2 s window and pictures a second, averaged over the stretch's windows:

  | route (stretch) | run | game code, neon=0xf | every bit | pictures/s, 0xf | every bit |
  | --- | --- | --- | --- | --- | --- |
  | Traverse Town walk (3,400-5,600, 38 windows) | 1 | 1056.1 | 1047.0 | 14.40 | 14.44 |
  | | 2 | 1058.0 | 1041.0 | 14.40 | 14.40 |
  | the Dive's fights (12,700-18,000, 50-51 windows) | 1 | 1076.6 | 1053.8 | 26.58 | 26.00 |
  | | 2 | 1068.6 | 1084.2 | 26.50 | 25.92 |
  | the Gummi flight (8,400-11,000, 74-75 windows) | 1 | 280.4 | 273.6 | 8.69 | 8.59 |
  | | 2 | 271.3 | 283.0 | 8.59 | 8.70 |

  - Traverse Town: −13 ms a window (1057.1 → 1044.0, −1.2 %), the same in both pairs. Pictures/s do not move: the
    walk is held by the GPU thread (tt-perf's finding), and in a sample window of the stretch the game thread's 2 s
    were ~635 ms of DMA walks, ~780 ms of the frame's commands, the game's own code most of the rest.
  - The fights: −4 ms (1072.6 → 1069.0), inside the runs' spread (the second pair went the other way). Both "every
    bit" runs took one 2 s window more for the stretch (pictures/s −0.6); the GS digests say the frames are the same,
    and the game thread's CPU time moved by less than its spread (1,254 / 1,241 ms a window against
    1,258 / 1,271), so I read it as noise but did not settle it. A third fight pair: not run yet (the first attempt hung at boot,
    below; the Vita is the user's again, further checks in Vita3K and on the host).
  - The Gummi flight: noise (+2 ms). It runs 8.6-8.7 pictures/s with only ~280 ms of game code a window: the flight
    is not held by the game thread (gummi-perf's area), so no game-math change can move it.
- Calls a window (Vita3K, `neonprof=1`, fight_en.txt to 14,000, the fights): clip8 2.0-2.4 K, cull8 0.4-0.5 K,
  mdldraw 0.2-0.36 K (a model each, its bones' products inside), against round 1's 39-45 K products and 29-37 K
  points. The hardware's `neonprof=1` runs (TT and the fights) both stopped with the Vita not answering FTP for
  180 s and no log, while the plain runs before and after (and another session's in between) were clean; one more
  plain run then hung at boot (frame 4, 23 min), so the Vita itself needed a restart. Vita3K runs the same build
  with `neonprof=1` to `frames: stop`.
- **Gain**: about 1 % of Traverse Town's game code, nothing measurable in the fights or the Gummi flight. qemu's
  18 % for func_00107ab8 was mostly its emulation of VFP compares and vmrs, as round 1's shares overweighted the
  float code: on the A9 a few thousand eight-corner tests a window (2.0-2.4 K in the fights) are
  a few ms whichever form runs. With rounds 1 and 2 the game's math
  is no longer where the game thread's time goes on these routes; what is left on it is the DMA walks, the frame's
  commands and (in effects) the vu0r builders' translated VU0 ops, each another stage's.
- Next, if stage 9 goes on: a NEON pass over host/port/vu0r_ops.h's vu_fmac / vu_clipw / vu_ftoi (with vu0-effects:
  ~23 % of the fights' qemu samples, scalar code); otherwise stage 9 is done for the game's own math.

#### Stage 9, round 3 (0.0.95, 2026-11-10): the Destiny Islands room; NEON compares that were not; three overrides; per-unit -O3

**The profiles.** The ARM build under qemu-arm (as round 2: `KH1_HOST_GSQ=1 KH1_HOST_VU1=1 KH1_HOST_VU1TR=1`,
`KH1_HOST_VU0R=0xef`: with b3870 on the build still faults in vu_lq at the jump's frame 4,957), pcprof at 1 ms of the
game thread's CPU, over two routes:
- **The Destiny Islands jump** (the 0.0.67 plan's "~26 ms a picture without effects"): tests/host/pads/di_prof.txt with
  `KH1_HOST_WARP=runtime/di_start.sav`, frames 6,000-12,000. The save image comes from this English disc
  (`KH1_HOST_SAVEDUMP` on di_start.txt, the door at frame 28,123, hash 0de1f233; runtime/, out of git). The room loads
  at 4,893; after the intro's CIRCLEs Sora walks 5,750-6,550 and then stands by the islanders (the later gotos no
  longer move him): the room's map, its four skeletons and their collision, no effects.
- **Traverse Town**, gbx_en.txt 8,000-10,050 as round 2 (it needs the card: `KH1_HOST_MC=build/mc0 KH1_HOST_CD=go`;
  without it the run sits at the title and gives 373 samples).

tools/host/pcprof_ra.py counts a sample on the instruction after a `bl` / `blx` as that call's target (round 2's
caveat: qemu delivers the signal at a translation block's end, so a callee ending its block in NEON / VFP code shows on
its caller's return address), drops excluded names and sums by game object (`--units`). The game's own scalar code
(the vu0r builders' ops, the walks, the port's renderer and the earlier overrides excluded), share of all samples:

| function | what | DI room | TT | |
| --- | --- | --- | --- | --- |
| func_0015fd20 | mdlgs: the bone matrices copied into the GS packet, a word at a time | 3.6 % | 2.7 % | override (bit 8) |
| func_00164768 | a motion curve's value (binary search, Hermite: two divides) | 2.4 % | 1.2 % | |
| func_0010a4d8 | objwin's quads: four vertices through a matrix, / w, to 12.4 (VU0 asm, port C) | 2.1 % | — | override (bit 7) |
| func_001655e0 | objmotion: the curves of a model's channels, its joints | 1.8 % | 0.9 % | -O3 (motion.nostrict.c) |
| func_001636d0 | the IK pass (its own time; its callees' are libvu0's and round 1's) | 0.8 % | 0.6 % | |
| func_00116368 | mapcoll's tree walk: each node's box against the query box, 12 VFP compares | 0.7 % | 0.9 % | override (bit 9) |
| func_001627d0, func_00162c20 | VU0 helpers (xyz product, normalize): call cost | 0.7 / 0.4 % | 0.6 / 0.6 % | |

By object: motion.nostrict.c 4.5 / 2.5 %, mdlgs.nostrict.c 4.0 / 3.1 %, hand/vu0.c 3.2 / 1.3 %, mapcoll.c 2.9 / 2.8 %,
then nothing above 0.8 %. So the game's own code is diffuse: no function left is a large share, which is why the gains
below are a few percent. Above all of it sat round 2's clip8 (21 % / 17 %), which led to the finding below.

**The NEON compares were scalar.** gcc's arm_neon.h (gcc 13 and vitasdk's gcc 15.2 alike) writes `vcgtq_f32`,
`vcgeq_f32`, `vcltq_f32` and `vcleq_f32` as generic vector compares (`a > b`), and without
`-funsafe-math-optimizations` gcc does not put float vector operations on ARMv7's NEON (it flushes denormals): it
splits them into a scalar `vcmpe` + `vmrs` and lane moves each. Round 2's clip8 and cull8 were built that way: 24
`vmrs` a call each and no NEON compare, in the ARM Linux build and in the Vita's (round 2's text says otherwise; that
is what the source asked for, not what gcc made). The results were right (scalar compares are IEEE), only slower.
forms.h's `ovr_cgt` / `ovr_cge` are the instructions themselves (inline asm on 32-bit ARM; on AArch64 the intrinsics,
whose NEON is IEEE): clip8 and cull8 now have 6 `vcgt` / `vcge` and no `vmrs`. Only the four compares are affected;
the arithmetic intrinsics (vmulq, vmlaq, vaddq ...) are real NEON builtins. Like every NEON form here they see a
denormal as a zero of its sign (round 1's tolerance).

**The overrides** (host/ovr/overrides.tsv, bits 7-9; `neon=0x7f` runs rounds 1-2 alone, `neon=0` none):
- **bit 7, func_0010a4d8** (src/hand/vu0.c, host/ovr/draw.c, forms.h `ovr_objwin`): the four lanes of each vertex by
  NEON (round 1's lane order, VMLA unfused), w again by VFP in the C's order for its exact `1 / w` (taking the lane out
  of the NEON register goes through the core, slow on the A9; the first version did), the 12.4 positions by
  `vcvt.s32.f32 #4` (`ftoi0(x * 16)`: the scaling is exact, both truncate and saturate, a NaN gives 0 on ARM).
- **bit 8, func_0015fd20** (src/model/mdlgs.nostrict.c, draw.c, `ovr_mdlgs`): the same walk of the packet's list, each
  matrix copied in qwords (`vld1` / `vst1`, 4 or 7 a matrix) instead of the C's 16 / 28 `ldr` + `str`. Plain copies:
  the bytes are the C's on every target.
- **bit 9, func_00116368** (src/coll/mapcoll.c, host/ovr/coll.c, `ovr_nodebox`): the function's C copied with only
  its two static box tests replaced (tools/host/ovrcopy.py checks the copy, as round 2's mdl.c): one NEON test of the
  node's box gives both "overlap" and "inside" (4 compares, one move to the core) for the C's 12 compares and `vmrs`.
- Not taken: func_00164768 (scalar Hermite with two divides: nothing for NEON; its order must stay), func_001655e0
  (game logic around calls; -O3 below), the VU0 helpers (their cost is the call).

**Per-unit flags** (tools/vita/build.py `UNIT_OPT`, `KH1_VITA_UNITOPT=0` builds without): `-O3` on the four objects
above (motion.nostrict.c, mdlgs.nostrict.c, hand/vu0.c, mapcoll.c) after the game's `-O2`. No float result changes (no
`-ffast-math`, `-ffp-contract=off` stays, and gcc makes no float vector code for ARMv7 NEON without unsafe math).
apply_overrides now refuses a clone (`.constprop` / `.isra` / `.part`) of an overridden function: at -O3 mapcoll.c
gets four clones, none of them of func_00115940 / func_00116368, whose calls stay relocations to their symbols.

**Checked.**
- tests/host/ovr_test.c: objwin, mdlgs and the node test against the source's C (copied into the test) on random cases
  (w 1 and projected, ±0 and 0 w, NaN and out-of-range ftoi inputs; packets with every tag; boxes sharing faces, ±0,
  NaN) and on calls recorded from the room (`KH1_HOST_NEONCAP`, di_prof.txt to 12,000: 193,154 objwin calls and
  186,759 node tests, beside rounds 1-2's 351,500 clip8, 115,833 cull8, 557,343 products ...; and from gbx_en.txt to
  10,100: 188,817 node tests, 285,622 clip8, 74,915 cull8): 0 differences on the
  x86 host (`-m32 -msse2`), arm-linux-gnueabihf NEON under qemu-arm and aarch64, and the recorded ARM C results equal
  each host's C. Breaks 6-8 (objwin's colour by w, a 112-byte copy one qword short, "inside" with <=) are caught on all
  three; port_selftest.sh runs breaks 1-8 and the copy checks of mdl.c and coll.c.
- The ARM build under qemu-arm with GS digests every 50 frames (`KH1_HOST_TRACE=2 KH1_HOST_GSQ_CHECK=50`): di_prof.txt
  to 12,000, all 240 digests identical for round 2's build (default), this build with every override and this build
  with `KH1_HOST_NEON=0` (the per-unit -O3 and the matching C); gbx_en.txt to 10,100, all 202 identical for the same
  three.
- The build's calls: every game call of the three goes to the override (`bl func_X` at the override's address, the
  `kh1c_` names called only from the dispatch).

**Host numbers** (qemu-arm, game thread's CPU in ms over the stretch: 6,000 frames of the room, 2,050 of TT). The VM
is shared with other sessions' builds and runs, which inflates thread CPU time by up to ~20 % (a round 2 binary run
under heavy load gave 23 % more samples in code that no change touches), so each run is also scaled by the samples of
that untouched code (round 1's NEON forms and libvu0) to the route's mean: "normalised". Two runs of the same binary
agree within 0.5 % normalised.

| route | run | samples | normalised | |
| --- | --- | --- | --- | --- |
| DI room | round 2 build, clip8 / cull8 off (`0x4f`) | 50,633 | 43,236 | |
| | round 2 build, default | 41,051 | 42,777 | **before** |
| | this build, `0x4f` | 41,318 | 42,964 | -O3: −0.6 % |
| | this build, `0x7f` (rounds 1-2) | 38,070 | 39,703 | the NEON compares: −7.6 % |
| | this build, default (every bit) | 37,377 | 39,155 | round 3's overrides: −1.4 %; **after: −8.5 %** |
| TT | round 2 build, `0x4f` | 23,624 | 19,794 | |
| | round 2 build, default (two runs) | 18,615 / 18,542 | 19,300 / 19,210 | **before** |
| | this build, `0x4f` | 18,999 | 19,618 | -O3: −0.9 % |
| | this build, `0x7f` | 17,368 | 18,112 | the NEON compares: −7.7 % |
| | this build, default | 17,412 | 17,821 | round 3's overrides: −1.6 %; **after: −7.4 %** |

By function (DI, before → after): clip8 8,736 → 5,236, cull8 402 → 232, func_0010a4d8 675 → 461, func_0015fd20
868 → 767, func_00116368 207 → 17 (+ 239 in the copy's own name), func_001655e0 761 → 493 (-O3). qemu emulates VFP
and NEON by helpers, so these shares overweight float code against the A9: the hardware's saving is likely a smaller
share of its 26 ms. On the A9 the compares fix removes 48 `vmrs` (each waits for the VFP pipeline to drain) from each
of the 2-2.4 K clip8 and 0.4-0.5 K cull8 calls a 2 s window (round 2's counts in the fights).

**Vita: not run yet** (the Vita was not free for this round). VPK 0.0.95 (build/VPK/KH-Vita-0.0.95.vpk, vitaGL at the
committed pin 0a7602f) is the build to A/B with: `neon=0x7f` (rounds 1-2 with the fixed compares) against the
default, and against round 2's `neon=0x4f` for the compares; the per-unit -O3 needs a second VPK built with
`KH1_VITA_UNITOPT=0`. In the Vita's ELF clip8, cull8 and the node test have the NEON compares and no `vmrs`.
- Vita3K (0.0.95, di_start.txt to 28,950, `renderer=native fps=1 neonprof=1`): runs clean to `frames: stop`, 0 bad DMA
  sends, through the Dive's three stations (Vita3K's slower loads leave the route short of the door). The busiest 2 s
  window held 3.6 K objwin calls, 1.8 K mdlgs copies and 1.3 K tree walks, beside 2.7 K clip8 and 54 K products (the
  ms are Vita3K's JIT and the timer's, not the A9's).
- **Gain**: on the host, game thread −8.5 % in the Destiny Islands room and −7.4 % in Traverse Town (normalised), most of
  it the compares fix of round 2's forms; round 3's three overrides −1.4 / −1.6 %, per-unit -O3 under 1 %. The A9's
  numbers wait for the Vita. With this round the game's own math has no function left above ~2.5 % of the room's
  qemu samples; what remains of the game thread's ~26 ms a picture is spread over the motion, collision and object
  code, and the vu0r builders' ops (another stage's).

#### Stage 9, round 4 (0.5.50 / 0.5.52, 2026-11-13): the Vita's own function profile; the overrides' A/B there; no new override

Rounds 1-3 ranked functions under qemu, which overweights float code, and round 3's Vita A/B was never run. This
round measures on the A9 itself.

**The profiler (fnprof, opt-in twice).** A VPK built with `KH1_FNPROF=1 make vpk` compiles the game's files,
host/ovr and the port files the game calls into with `-finstrument-functions` (tools/vita/build.py; the inline
helper headers are excluded, which cut the hook sites from 37,089 to 8,866). The hooks (host/vita/fnprof.c) keep two
words: the function just entered, or the address a call returned to, and the call site. With config.txt `fnprof=1`
(`fnprofstart=` / `fnprofend=` bound the frames) a thread on the system core reads them every 440-503 µs, counts the
pair only when the game thread's status is RUNNING, and prints `kh1-fnprof: s FN SITE COUNT` lines at `frames: stop`.
`tools/vita/fnprof.py RUN/kh1.log --elf <that build's unstripped kh1.elf> --units` names and ranks them; the Vita
loads the eboot at another address each run, so the script takes the slide from the profiler's own init line. A
regular build has no hooks and never starts the thread. The hooks cost: Traverse Town's game code 839-861 → 923 ms a
window, 22.2 → 20.7 pictures/s; call-heavy small functions are weighted up, so the table is a ranking, not ms. Time
in callees that are not instrumented (libm, memcpy, vitaGL) counts for the instrumented caller.

**Routes** (`renderer=native fps=1 wide=1`): TT = tests/host/pads/tt_vita.txt, `frames=7000`, frames 3,000-7,000;
TT2 = tt2_vita.txt, `frames=6800 goto=3,1,0` (the Second District, fought as fight_en.txt does), frames 4,200-6,600.
summon_fight_vita.txt never reaches its fight room on the Vita (last room change world 8 room 2 at 3,858), and
fight_en.txt with the first profiling build stopped logging near frame 7,600; neither was used.

**Ranked, share of the samples taken while the game thread ran** (0.5.52; TT 91,639 samples, TT2 42,937):

| function (file) | TT | TT2 | what it is | NEON |
| --- | --- | --- | --- | --- |
| dma_walk and the rest of host/null/dmawalk.c | 15.8 % | 34.7 % | the DMA walks | port code, other work |
| func_001b3870 / func_001b8198 + host/port/vu0r* | 10.3 % | 4.8 % | the native VU0 builders | already (vu0r_v4.h) |
| func_001636d0 + its helpers in host/ovr/skel.c, func_00267e90, func_002675a8 | 9.1 % | 3.2 % | the IK / bone pass | helpers already (bits 1, 2, 9); the pass left, see below |
| nd_out, kh1_vu1_bdraw (host/port/vu1_draw.h) | 6.5 % | 5.9 % | VU1 draws issued in the walk | port code |
| kh1_host_vblank | 6.2 % | 1.4 % | the vblank hook (its waits) | not math |
| clip8 + host/ovr/clip.c | 4.7 % | 5.6 % | the map grid's clip | already (bit 4) |
| func_00180ab8 / func_00180b40 (src/ppp/pppsys.c) | 3.7 % | 5.8 % | GS image loads of the effects | not math |
| PlatCdRead | 3.6 % | 0.2 % | disc reads | not math |
| func_0015fd20 (host/ovr/draw.c) | 3.4 % | 3.3 % | the models' packet copy | already (bit 8) |
| func_00164768 + func_001655e0 (motion) | 3.3 % | 1.1 % | keyframe curves | left, see below |
| kh1_natgrid_replay + natgrid.c | 2.6 % | 4.2 % | the native grid | port code |
| aabb, overlap, func_00116368 (host/ovr/coll.c) | 2.4 % | under 0.5 % | collision boxes | already (bits 3, 7) |
| PlatGsExecStoreImage, func_0010c4b0 (fldtext) | 3.3 % | 2.0 % | GS image store, font upload | not math |
| host/port/libvu0.c + src/hand/vu0.c (every scalar VU0 helper) | 5.3 % | 3.0 % | 30-odd small helpers, none above 0.7 % | left, see below |
| func_00107548 / func_00107120 (src/gfx/grideff.c) | 0.2 % | 2.5 % | grid effects | left: under 1.2 % each |

**No new conversion.** On the A9, as under qemu after round 3, the game's own math is spread thin and its hot loops
are the forms rounds 1-3 already made. What is left above 1 %:
- func_001636d0 (3.1 % in TT, 1.1 % in TT2): per-bone branching (which constraint, which axis) around calls that are
  already NEON forms; its own body has no loop over lanes to vectorise.
- func_00164768 (2.3 % / 0.7 %): one Hermite value a call, with divides. ARMv7 NEON has no IEEE divide (`vrecpe` is an
  estimate, not bit-exact), so only the VFP scalar form matches, and that is what it runs now.
- The scalar VU0 helpers: 3-multiply bodies called from hundreds of sites; no single one reaches 0.7 %, and
  `vu0inl=` already inlines the builders' share of them.
The larger rows are the port's own code (walks, builders, VU1 draws, the native grid) and GS traffic, which belong
to the walk / GS / renderer work, not to this stage.

**The existing overrides on the Vita, same VPK (0.5.50 = main 9961219b), `neon=0` against the default** (2 s windows
averaged; "game code" is the split line's rest):

| route | `neon=` | pictures/s | game thread ms | game code ms | walks ms | GPU thread ms |
| --- | --- | --- | --- | --- | --- | --- |
| TT | default | 22.34 | 1,291 | 839 | 518 | 1,352 |
| TT | default (main's 0.5.0 VPK) | 22.16 | 1,304 | 861 | 506 | - |
| TT | 0 | 21.67 | 1,343 | 928 | 481 | 1,331 |
| TT | 0 (second run) | 21.64 | 1,338 | 906 | 498 | 1,328 |
| TT2 | default | 24.22 | 1,320 | 625 | 876 | 1,830 |
| TT2 | 0 | 24.12 | 1,365 | 678 | 887 | 1,822 |

- TT: the overrides save 45-67 ms of game code a window (7-10 %) and 47-52 ms of the game thread; +0.5-0.7
  pictures/s (2-3 %).
- TT2: 53 ms of game code (8 %), 45 ms of the game thread; pictures/s within noise (+0.1), the room is bound by the
  GPU thread (1.8 s of each 2 s) and the walks.
- **Measured on the Vita**: both profiles, the six A/B runs above. **Not measured**: a second default run on 0.5.50
  in TT and the whole second pair in TT2 (the Vita hung at launch on the seventh run, log at `log open`; TT2's
  figures are one run a side); the builders' ms with `vu0rtime=1`; any per-bit split of `neon=`; a route with a
  boss or summon fight. No host exactness run was needed: no form changed.

**What stage 9 has left.** Nothing ranked: no function of the game's own math is above ~3 % of the game thread on the
A9 without already being a NEON form, and the two that are near it cannot be made bit-exact or have nothing to
vectorise. The game thread's remaining time is the walks (0.5-0.9 s a window) and the port's builders and draws.
Worth doing only if a later profile shows it: a fight-heavy route (the IK pass and collision rise with the number of
actors), and the repeat runs above. fnprof stays as the tool for that.
