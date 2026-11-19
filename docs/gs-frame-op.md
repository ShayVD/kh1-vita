# The GS worker's frame op: Traverse Town's 30-45 ms frames (#182)

## What was seen

The owner played Traverse Town on the Vita on 2026-11-18 with build 0.0.170 (`renderer=native skipscenes=1`; the log
is `runtime/hw-pull-20261118T1415/kh1.log`, which is not in git). The game ran at 11-16 pictures/s in two places:
world 3 room 0 on the second visit (frames ~12,160-13,700) and world 3 room 10 (frames ~15,600-18,240). In both, one
GS worker op, `8132ab4d`, took 575-920 ms over ~20 calls in each 2 s window, which is 30-45 ms a call. In the
`gs worker's frame op:` line all of that time fell under "the rest" (650-1,370 ms a window). 41 windows of the log
have "the rest" at 700 ms or more.

## The op

`8132ab4d` is `w_gpu_frame` (`host/vita/main.c`), the frame op that `put_frame` puts on the GS queue once per game
frame. It runs `kh1_pipes_frame` (`host/null/pipes.c`). The address works out like this:

- The log's `image: code 8101e000+48fd4c` line shows that build 0.0.170 ran with its code moved by +0x1e000 from the
  link address 0x81000000. That makes `8132ab4d` the linked Thumb address 0x8130cb4d. (The issue says the code
  starts at 0x8103a000, but the log of that run says 0x8101e000.)
- In the newest local build (`build/work/vita/kh1.elf`), `w_gpu_frame` is at 0x8130ce44. Its neighbours there,
  `put_frame` and `j_frame` just before it and `timed_prim`, `w_store` and `vita_frame` just after it, are all
  `host/vita/main.c` statics. The 0x2f7 bytes of difference are code added since 0.0.170.
- The op runs once per frame (120 calls in 2 s at the 60/s title), and its time follows the frame op line.

## Why it took 30-45 ms

The log has this line once, at game frame ~12,155: the event ends, the room's models load, and the frame stretch
begins.

    kh1-host: pipes: the frame's copy failed (no memory): the GPU frame on the GS worker from now

When the frame's GPU work runs on the GPU thread (`kh1_pipes_snap`), the GS worker first copies what that work reads:
GS memory, plus the texels and palettes of the texture cache entries the frame decoded. The texel copy was a single
buffer. Whenever a frame needed more, the old buffer was freed and a new one 1.5 times the need was allocated. In
that frame the texture cache grew from 5,593 K to 7,843 K texels, so ~2.2 M texels (~9 MiB) were decoded and ~13 MiB
was asked for in one piece. The heap had about 25 MiB free (`heap 125426 KiB in use of 154936`), but in smaller
pieces. The allocation failed.

On a failed copy the frame op gave up on the GPU thread for good. From then on, every frame ran the recorder's hook
(`vita_frame`: the GXM frame and the present) on the GS worker itself. That is "the rest", 30-45 ms a frame, and the
game waited for it. Averages per window, before the failure and after:

| | before the failure | after the failure |
|---|---|---|
| game's wait for the GS worker | ~301 ms | ~550 ms |
| pictures | ~47.8 (late Traverse Town) | ~32.4 |

Other signs of the fallback in the frame op line: "the copies for it" is 0, "the passes on the GPU thread" is 0, and
"waiting for the recording" is no longer 0.

## The fix: the texel copy in chunks (`snapchunk=1`, on by default)

`host/null/pipes.c` `snap_texels` now copies the marked entries into 1 MiB chunks:

- Chunks are kept from frame to frame, separately for each of the two copies (snap2).
- An entry larger than a chunk gets a chunk of its own size. No allocation is ever larger than a chunk or the largest
  entry (a 1024 x 1024 texture is 4 MiB), so a room load no longer needs one 13 MiB block.
- If a 1 MiB chunk cannot be allocated, the copy tries the exact size of the entry.
- Chunks that no copy has used for 600 frame ops are freed, so a room load's peak does not stay held. The old buffer
  stayed at 1.5 times the peak for the rest of the run.

The bytes the GPU thread reads have not changed: `kh1_pipes_frame_texels` returns a pointer to the entry's copy,
which now sits in a chunk instead of at an offset in the buffer.

Switches:

- `snapchunk=0` (config.txt; host `KH1_HOST_SNAPCHUNK=0`): the old single buffer, for A/B runs.
- `snapchunk=2`: the check mode. Each entry's texels are hashed when copied and hashed again after the submit that
  read them, on the thread that ran it. The `frameparts=1` line counts "checked" and "changed". A non-zero "changed"
  means a chunk was written while a submit could still read it.

The give-up path is also safer now:

- `snap_give_up` waits for the recording thread's frame ops and the GPU thread's submits before it clears
  `kh1_pipes_snap`. Before, with snap2, a submit still running could start reading live GS memory partway through.
- Its message now says what failed (the palettes', GS memory's or the texels' copy), how many KiB were asked, and at
  which GS worker frame.

## Back to the copies (#195, on by default)

Chunks make a failed copy much less likely, but before #195 one failure still put the GPU frame on the GS worker for
the rest of the run. Now the port tries the copies again:

- After a failure, `snap_give_up` (`host/null/pipes.c`) sets the next try for 60 frame ops later. Each failed try
  doubles the gap, up to 3,840 frame ops (about a minute at 60 frame ops/s). A try that succeeds resets the gap.
- `snap_try` runs at the start of a frame op once the gap has passed. Nothing runs on the recording thread or the GPU
  thread at that point, because each frame op since the failure ran the GPU frame on the worker after both threads had
  finished. So the readers can switch to the copies at that frame. `snap_try` turns back on the waiting blocks and the
  source bindings (`kh1_gsmem_kblazy`, `kh1_gsmem_texsrc`) that `kh1_gsmem_lz_off` turned off at the failure, and sets
  `kh1_pipes_snap` to 1.
- The frame op then copies as usual. A try's frame always takes the copies (`rq_frame`'s `copy`) and never takes the
  empty-frame path. The copy the last frame op read is from before the live frames, so `kh1_gsmem_snap_same` alone
  could otherwise send the frame to stale copies. GS memory's take copies every page stored since the failure
  (`gsmem.c` keeps them marked while no take runs). The texels and palettes are this frame's marks, which are made
  either way.
- If the copy fails again, the give-up runs as before and the next try is set. If it holds, `snap_tried` prints:

      kh1-host: pipes: the frame's copies again at the GS worker's frame N (lost at L, K times so far): the GPU frame on
      the GPU thread

  and clears `kh1_pipes_snap_fail_frame`. The Vita's `frameparts=1` line then says "the copies kept" again. While the
  copies are lost it says "given up at the GS worker's frame L".

`host/vita/vitagl.c` keyed two things on whichever GS memory the readers used. Neither was safe across a switch:

- **Loose textures** (`gs_tex_stamp`). With the copies, a loose texture's stamp counts the copy's takes
  (`kh1_gsmem_snap_tex_ver`). Without them, it counts the live pages' content versions (`kh1_gsmem_tex_ver`) or
  their write stamps (`kh1_gsmem_tex_stamp`). These are unrelated counts, so a stamp kept from before a switch could
  equal one after it for different texels. Each loose texture now also keeps where its stamp came from
  (`gs_tex_src`, `Texture.src`), and a texture from another source is read again. With `loosesame` (the default),
  unchanged texels are compared, not stored again.
- **upstamp's held blocks** (`ps_ok`). `ps_store` and `ps_test` work only with the copies, so while the live model is
  read, the target uploads are not followed. A block held from before the failure could have been overwritten in its
  target. If the copy's id is still the same after the return, upstamp would then skip writing it. When
  `kh1_pipes_snap` changes, the frame (`kh1_vita_gxm_frame_in`) now drops every target's held blocks (`ps_reset`), so
  the first frame back writes its pending blocks whole.

`host/vita/gxm.c` (the sceGxm renderer) had the same `gs_tex_stamp` and the same `ps_test`/`ps_store` gating on
`kh1_pipes_snap`. It is not in the VPK: `tools/vita/build.py`'s Vita target leaves it out (`("vita", ("gxm.c",))`),
and `vitagl.c` defines the same entry points (`kh1_vita_gxm_frame` and the rest). It is built only for the host's
stand-ins: `tools/vita/gxmcheck.sh` (x86, on `tests/host/gxm_mock.c`) and `build.py --linux-arm --gxm` (ARM). Both
link `host/null/pipes.c` with the host runner, so with `KH1_HOST_GPUQ=1` the gxm renderer reads the copies, and
`KH1_HOST_SNAPFAIL=N[:M]` (or a real allocation failure) takes it through the loss and the return. #203 gave it the
same fix: its loose entries (`Loose.src`, from `gs_tex_src`) are read again when their stamp is from another source,
and `kh1_vita_gxm_frame` calls `ps_reset` on every target when `kh1_pipes_snap` changes.

Switches:

- `snapback=0` (config.txt; host `KH1_HOST_SNAPBACK=0`; #204): the copies are given up for good, as before #195.
  The give-up message then ends "from now (snapback=0: no tries)". `snapback=1` is the default. `snapchunk=` keeps
  only the copy mode (0, 1, 2).
- The old form from #195, `snapchunk=` plus 10 (config.txt `snapchunk=11`, or `10` / `12`; host
  `KH1_HOST_SNAPCHUNK=11`), is still accepted: it sets `snapback=0` and the ones digit is the copy mode. It was used
  because #195 could not edit the config parser in `host/vita/main.c`. Prefer `snapback=0`.
- Test hook (host only): `KH1_HOST_SNAPFAIL=N[:M]` makes the texels' copy fail at the GS worker's frames N to N + M - 1
  (M is 1 when left out). Its give-up message says "forced, KH1_HOST_SNAPFAIL" instead of "no memory".

At the end of a host run, `kh1-host: the frame's copies given up N times, taken up again M times` follows the
`snapchunk=` line. A failed try counts as one more give-up. The `snapchunk=` line ends "the copies kept", "given up"
(still lost at the end) or "back".

## "The rest" split into parts (`frameparts=1`, opt-in)

The frame op line keeps its meaning. One change: the `kh1_gsmem_snap_same` check of a recording-side frame op used to
count under "the passes" and now counts under "the rest". The empty-frame (Dive) path is now counted too.

With `frameparts=1` the watchdog adds one line per window:

    kh1-vita: gs worker's frame op's rest (frameparts=1): A ms the GPU frame on the GS worker (N frames), B the posts
    to the GPU thread, C the frame's end, D the recording queue's put, E the copy check, F other; snapchunk=1: K KiB in
    chunks, M allocated, X checked (Y changed); the copies kept

Parts (`kh1_pipes_rest_us`, `pr_mark`):

- **The GPU frame on the GS worker**: the recorder's hook run on the worker itself, with no GPU thread or after the
  copies were given up. This was 0.0.170's 30-45 ms.
- **The posts to the GPU thread**: putting the hook or an empty frame's hook on the GPU thread's queue.
- **The frame's end**: `frame_end`, or the caches' frame ends after a recording-side frame op.
- **The recording queue's put**: the frame op's `kh1_recq_put` and its flush.
- **The copy check**: `kh1_gsmem_snap_same`.

The host prints a `kh1-host: snapchunk=...` line at the end of a run: chunk bytes, allocations and frees, entries
checked and changed, and frames whose GPU work ran on the worker.

## Checks

- Compile: `host/null/pipes.c` and `host/vita/main.c` build with `tools/vita/build.py`'s Vita flags (exit 0).
- `make test`.
- A scratch check (not in `tests/host`, which is outside the issue's files) includes `pipes.c` and drives
  `snap_texels` over a 200-entry, ~48 MiB cache for 400 frames with room-load frames. It checks four things:
  - every copied entry's bytes equal the cache's;
  - no two entries overlap;
  - the other copy stays unchanged while this one is written;
  - with the heap capped at 3 MiB per allocation, the chunks copy every frame while the one buffer fails (as in
    0.0.170), and idle chunks are freed afterwards.

  It passed in the `kh1-host-tc` container. The source is kept in the autopilot run directory for #182.
- #195: a host test of the return path, `snapback_test.c`, built like `tests/host/snapchunk_test.c`. It is kept in
  the autopilot run directory for #195, to be filed under `tests/host`. It runs `snap_give_up`, `snap_try` and
  `snap_tried` around the texel copy. It checks five cases:
  - one forced failure: the copies are back 60 frame ops later, and `kh1_gsmem_kblazy` and `kh1_gsmem_texsrc` are
    restored;
  - failures over 700 frames: tries at +60, +180, +420 and +900, with the last one holding;
  - `snapback=0` (formerly `snapchunk=11`): no tries;
  - a real failure (one buffer under a 3 MiB heap cap at a room load): back once the heap gives again;
  - 600 frames' texels, read through `kh1_pipes_frame_texels` and hashed as `KH1_HOST_SUBHASH` hashes them: the
    same hash with no failure, with failures at frames 100-129, and with one at frame 300.

  `host/null/pipes.c` and `host/vita/vitagl.c` compile with `tools/vita/build.py`'s Vita flags.

## The console run that should confirm it

Use a build with this change and config.txt `renderer=native skipscenes=1 frameparts=1` (`snapchunk` stays at its
default, 1). Play Traverse Town as on 2026-11-18: the First District's second visit (world 3 room 0, frames
~12,160-13,700) and world 3 room 10 (frames ~15,600-18,240). The `kh1-vita: frame N` lines give the frame.

In the log:

1. `kh1-host: pipes: the frame's copy failed` does not appear. If it does, it now names what failed and how much was
   asked. Since #195, a `kh1-host: pipes: the frame's copies again` line should follow 60 frame ops later, or later
   if tries fail. The frame op's numbers return to the before-failure values from that frame on.
2. `gs worker's frame op:`: "the rest" drops from 650-1,370 ms a window to a few ms. "The copies for it" (~100-140 ms)
   and "the passes on the GPU thread" are back, and "waiting for the recording" is ~0 again.
3. `gs worker ops:`: `w_gpu_frame` (`8132ab4d` in 0.0.170; the address moves with each build) drops from 575-920 ms
   over ~20 calls to about one call per frame at a few ms each, as before frame 12,155.
4. `gs worker: ... the game waited N ms for it` drops from ~1,062 ms (room 0) toward the ~300 ms of the play before
   the failure.
5. `frameparts=1`: "the GPU frame on the GS worker (0 frames)", "the copies kept", and the chunk KiB falls back after a
   room load.
6. Pictures: rooms 0 and 10 should come up from 11-16/s toward the ~24/s of rooms 1 and 24 (the hardware run says how
   far).

For an A/B on the same route, `snapchunk=0` should reproduce the failure at the room load if the heap is as
fragmented as in 0.0.170. `snapchunk=2` runs the check: "changed" must stay 0.
