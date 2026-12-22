# Voice clips: how they stream, and what broke them (#469, #383; 2026-12-22)

## How a clip plays

The game starts a clip (a cutscene line, a battle shout) with command `0x12`. The disc's sound driver plays it through a
4 KiB ring in sound RAM, filled 2 KiB (128 ADPCM blocks) at a time from EE memory. The first pass starts at the ring +
0x30, past the clip's `VAGp` header. The loop start is the ring's start. The driver polls the voice's current address
(`sceSdGetAddr` NAX) and refills a half once NAX has left it. The clips are 44.1 kHz, so a half lasts about 81 ms.

## Trimmed starts (#383, in v0.4.0 and before)

On the Vita the driver's ticks run up to 8 ticks (33 ms) ahead of the mixer, and its key ons wait in a log. Its NAX
reads did not wait: until the mixer took the key on, they gave the address where the clip before had stopped. When that
was in the ring's second half, the driver took the first half as played and wrote chunk 3 over chunk 1, then chunk 4
over chunk 2. The clip then began at block 256: its first 163 ms were lost.

Now a NAX read while a key on waits answers that key on's start address, as the console's would. `sndnax=0` is the off
switch.

## Pops and gaps (#469, new in v0.4.5)

v0.4.5 turned on `sndngs=1` (docs/spu2-ngs.md), which plays the voices from sound RAM on the audio DSP. That cannot
hold for a ring that is rewritten while it plays:

- **Gaps.** The loop was scanned once, at the key on. The ring's start then still held the `VAGp` header, whose `A`
  (0x41) reads as an end flag. The DSP played the first 4 KiB once, then the header, then nothing: silence after 254
  blocks (161 ms), for the rest of the line.
- **Pops.** The DSP plays about a grain (10.7 ms) behind the model whose NAX the driver reads, so the end of each half
  was overwritten before the DSP had played it.

The output never ran dry, so the sound line's `short` count stayed at 1-4 in a whole run. The thread changes of 0.4.41
to 0.4.44 (`recprio`, `sndcore=12`) are not the cause and are unchanged.

Now `sndngs=0` is the default, and with `sndngs=1` these voices are mixed on the ARM, as noise voices are.

## Checking

- `tests/host/sndstream_test.c` (in `make test`) streams numbered clips as the driver does and checks every block, on
  both paths. Its streams failed on v0.4.5's mix, on both paths. It also checks that `sndnax=0` loses the starts and that the counter sees it.
- On the Vita, a line each watchdog window with clips in it:
  `kh1-vita: sound streams: N clips started, N chunks, N over sound not played yet (N so far), ...`.
  "Over sound not played yet" is a lost piece of a clip: 0 when all is well.

## Left as it is

When a line cuts off another on the same voice, the old voice can play up to 33 ms of the new clip's data before its key
off reaches the mixer. The new clip itself plays whole.
