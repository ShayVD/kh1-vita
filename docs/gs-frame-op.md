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

## The frame copy only where it is read (`snapoff=`, #329, on by default)

### Why

Each frame op that stored to GS memory took a copy of every page stored to (`kh1_gsmem_snap_take_into`), so the GPU
thread could read GS memory as the frame left it while the GS worker went on. The console's 0.8.282 runs put that copy
at 38-106 ms a window on the worker, 510-1,440 pages (`docs/emulation-map.md` section 3c), plus the worker's wait for
the GPU thread's last frame before each copy (single copy, the Vita's default: the copy is written only once the frame
that read it has ended).

After #328 (`gsreadsrc=1`) the readers of the copy on the GPU thread are few. `host/vita/vitagl.c` (and `gxm.c`) read
GS memory's copy in two places only:

| reader | when | which pages |
| --- | --- | --- |
| uploads into targets (`pend_add` -> `pend_write`, `pend_src`, upstamp's ids, pendunder) | a `KH1_GXM_TARGET_UPLOAD` or a `KH1_GXM_BLIT` with no source target; written then or lazily later (`pendlazy`) | the upload's rectangle, inside a recorder target's pages (cmdbuf.c `tgt_at`) |
| loose textures (`loose_texture`, `loose_part`, `gs_tex_stamp`) | a draw whose texture the texture cache did not keep (slot -1) | the texture's (TEX0) |

Everything else the GPU frame reads is not GS memory: the texture cache's texels and palettes (`snap_texels`, kept),
the targets' own GPU memory (CLUT readbacks, blits between targets, samples of a target). On the console (0.8.284) the
copy's readers read 0 blocks in most windows of the dc courtyard route and in Traverse Town's event, and thousands a
window in tt walk, di3 and dj (uploads into targets).

### What changed

`host/null/gsmem.c` and `host/null/pipes.c`, config.txt `snapoff=` (host `KH1_HOST_SNAPOFF`):

- **The wanted pages** (`snap_want`, 512 flags, never cleared). The GS worker marks them as it hands the recorder what
  makes a reader read: `pipes.c` `on_xfer` marks every upload's or local copy's destination rectangle whose pages lie
  in a recorder target's range (the targets' page ranges are taken from the recorder at each frame op,
  `snap_targets`, exactly as `tgt_at` reads them); `tex_lookup` marks a loose texture's pages.
- **The take** copies only the wanted pages among those stored to. A page not wanted stays marked (`dirty_pg`, the other
  copy's `snap_pend`) and is "left out" of that copy (`snap_left[k]`): its bytes there are older than the take. Its
  source notes (snapsrc) are dropped, and a block waiting in a source on such a page is not noted, so no reader can
  decode a source the page no longer holds. A page left out is copied by the first take after it is wanted.
- **No take at all** when nothing a reader can read changed (`kh1_gsmem_snap_need`: a wanted page stored to, still to
  come from the other copy or left out before, or a waiting block on a wanted page the copy does not note where it now
  is). The frame op then reads the copy the last take wrote, and the GS worker does not wait for the GPU thread. The
  texels' and palettes' copies are unchanged: a frame that decoded or filled an entry still copies those.
- **The take's GS memory half** (`take_flush`: the signatures' stores, the waiting blocks' ageing) is split from the
  copy and runs at the same frame ops as before #329, the ones that stored to GS memory (`kh1_gsmem_snap_changed`, the
  question `kh1_gsmem_snap_same` asked), copy or not. So a block waiting in its source is stored after the same number
  of frame ops as before, and GS memory is the same.
- **Readers that reach a page left out are counted** (`kh1_gsmem_snap_stale`: in `kh1_gsmem_snap_block`,
  `_read_block`, `_read_rect`, `_tex_ver`, `_tex_stamp`) and that page is wanted from then on, so a reader the marks
  missed costs one stale read, not a stale page for the rest of the run. 0 means the wanted pages held every page read.

Switches:

- `snapoff=1`, the default when `gsreadsrc` is on (`host/vita/main.c` sets it after the config; the host takes 1).
- `snapoff=0`, the default when `gsreadsrc=0`: every stored page copied at every frame op that stored one, as before.
- `snapoff=2`: every upload's pages wanted, a target's or not (a wider set, for comparisons).

The Vita's watchdog adds a line after `gpu thread:` (`host/vita/keys/keys_gs.c` case 20):

    kh1-vita: snapoff=1: the frame copy took N pages and left out L; S of F frame ops without a take; the copy read R
    times, T on a page left out; U of X uploads into targets' pages, W pages wanted

`N` is also perfcount's `gs.snap.pages`. The host prints the same counts at the end of a run
(`kh1-host: snapoff=...`) and, with `KH1_HOST_SNAPLOG=N`, every N GS worker frames.

### Measured (host, 2026-11-25)

ARM `kh1-arm-gxm` (the Vita's GPU renderer `gxm.c` on its stand-in), `KH1_HOST_GSQ=1 GPUQ=1 RECQ=1 VITALIKE=1`,
GS digests every 50 frames, picture hashes (`KH1_HOST_GXM_HASH=1`: display and 3D targets), `KH1_HOST_SNAPLOG=300`;
`KH1_HOST_SNAPOFF=0` against `1`, the same binary. Run scripts and logs: `runtime/autopilot/runs/issue-329-1/`.

| route | pages copied (off / on) | frame ops without a take | reads of a page left out | picture hashes | GS digests |
| --- | --- | --- | --- | --- | --- |
| tt (`tt_vita.txt`, `goto=3,0,0`, 7,000 frames; pictures every 501 from 3,001) | 54,635 / 53,152 | 4,791 of 7,000 | 0 | 24 of 24 identical | 140 of 140 identical |
| dcscene (`dc_scene_en.txt`, `goto=2,0,2`, 4,200 frames; pictures every 301 from 1,501) | 21,860 / 20,771 | 3,545 of 4,200 | 0 | 27 of 27 identical | 84 of 84 identical |

The copy's readers by 300-frame stretch (both runs read the copy the same number of times):

- **No reader of a stored page** (the boot, title and menus, frames 300-3,000 of both routes): 0-147 pages copied a
  stretch before, **0-32** with snapoff (0 in most), and no take in 298-300 of 300 frame ops. Where the GPU thread
  reads only a loose texture whose pages nothing stores to (frames 1,500-3,000, ~1.2 M reads a stretch), nothing is
  copied.
- **Uploads into targets** (tt from frame ~2,700, dc from ~3,000: 4,000-16,000 uploads a stretch, nearly all of them
  into a target's pages): the wanted pages grow to 424-500 of 512, so the copy takes nearly what it took before
  (1,884-12,450 pages a stretch against 2,682-12,450). Only the frame ops that stored nothing a reader reads go
  without a take (about half in Traverse Town's 30 fps rooms).

So `gs.snap.pages` goes to 0 only where the GPU thread reads no stored page. Where uploads go into targets, the
readers still read most of GS memory: those blocks have no source the copy could name (docs/target-uploads.md "What
it cannot answer"), and taking them to 0 is #327's work (image loads keyed by source). Once those uploads leave GS
memory, the same marks leave their pages unwanted and the copy shrinks with no further change here.

The console (0.8.284) read 0 GS memory blocks in most windows of the dc courtyard route while copying ~1,140 pages a
window; whether those windows have no upload into a target's pages is for the console run to show (the `snapoff=`
line's "uploads into targets' pages").

### Checks

- `make test` (macOS): PASS.
- Vita flags (`tools/vita/build.py`'s, `-O2 -DKH1_VITA`): `gsmem.c`, `pipes.c`, `main.c`, `keys/keys_gs.c` exit 0.
- A scratch test (`snapoff_test.c` in the run directory; `tests/host` is outside #329's files): 3,000 random frame ops
  over 16 pages with one copy and with two (snap2). After each frame op every wanted page read from the copy equals
  GS memory now; a read of a page left out is counted and wanted from then on; a store to a page not wanted takes no
  copy; `snapoff=0` copies every stored page. Three mutants (no take for a stored wanted page, the other copy's pages
  not copied, a stale read not making the page wanted) each fail it.

### The console run that should confirm it

The same routes with `snapoff=0` against the default: the `snapoff=` line's "on a page left out" must stay 0; the
`gpu thread:` line's pages copied, `gs worker's frame op:`'s "waiting for the GPU thread" and "the copies for it"
should fall in the windows with no upload into a target's pages, and stay where uploads into targets go on.

## The native ops' GS side (`natgsdirect=`, #324, on by default)

### Why

On the console (0.8.287, `gs worker ops` named against `build/symbols/0.8.287/kh1.elf`, the module's load offset taken
from `w_gpu_frame`), the native ops cost the GS worker, ms a 2 s window (ops a window):

| scene (frames) | `w_native_dir` | `w_nmap` | `w_path1` | sum |
| --- | --- | --- | --- | --- |
| tt event (3,600-5,700) | 124 (3,532) | 155 (107) | 33 (27,033) | 312 |
| tt walk (6,000-6,900) | 178 (3,206) | 131 (118) | 24 (18,423) | 333 |
| di3 (3,300-7,200) | 146 (4,060) | 150 (119) | 41 (32,206) | 337 |
| tt2 fight (4,000-10,000) | 79 (2,068) | 274 (121) | 13 (9,307) | 366 |

The same windows' `natdirect=` and `natmapop=` lines give the payloads: tt event 7,115 natdirect payloads a window,
3,481 of them inside the map chains' `w_nmap` ops (10,573 records). So `w_native_dir` ran about one payload an op: the
payload ops could not join in the GS queue because a PATH1 mark op (`w_path1`) came between each two. A PATH1 mark is
a counter and a GS memory target mark (`gsregs.c` `kh1_gs_path1`); only its place among the other ops matters
(docs/dma-vif-native.md "The hunt").

### What changed

`host/null/dmawalk.c` (`pm_*`, `path1_put`), config.txt `natgsdirect=` (host `KH1_HOST_NATGSDIRECT`):

- Every PATH1 mark the walk and the native senders put (the 16 `w_path1` sites, natgrid's `w_path1n` runs) goes
  through `path1_put`. With `natgsdirect=1` and the GS queue on, the marks are held on the game thread as a count and
  handed over with the op that comes next:
  - a natdirect payload's op (`nat_put`): the count rides in the payload reference's word 3, and `w_native_dir` makes
    the marks (`kh1_gs_path1`, or `kh1_gs_path1_n` for more than one) before the payload's `nat_one`;
  - a map chain's held op (`nmo_room`): a `{2, n}` record, as natmap's own marks;
  - anything else: `kh1_gsq_pend` puts them first as one `w_path1` / `w_path1n` op.
- The worker makes the same calls in the same order (n marks with nothing between are `kh1_gs_path1_n`'s, as natgrid=2
  has used since 0.0.31), so the GS model, GS memory, the recording and the pictures are the same.
- Consecutive payload ops now join in the ring (same function, no arguments), so `w_native_dir` runs many payloads an
  op.
- `natgsdirect=0`: every mark its own op, as before.

The Vita's watchdog adds a line after `snapoff=` (`host/vita/keys/keys_gs.c` case 20); the host prints it at the end:

    kh1-vita: natgsdirect=1: M PATH1 marks held, P of them handed over in a payload's op, C in a map chain's; O ops of
    marks alone

### Measured (host, 2026-11-25)

ARM `kh1-arm-gxm` under qemu, `KH1_HOST_GSQ=1 GPUQ=1 RECQ=1 VITALIKE=1`, Traverse Town (`tt_vita.txt`, `goto=3,0,0`,
7,000 frames), GS digests every 50 frames, `KH1_HOST_SUBHASH=1`, `KH1_HOST_NDTIME=1`; `KH1_HOST_NATGSDIRECT=0`
against `1`, the same binary. The op counts are the worker's ops over frames 4,000-6,000 (a temporary op split, not
committed). Run scripts and logs: `runtime/autopilot/runs/issue-324-1/`.

| | natgsdirect=0 | natgsdirect=1 |
| --- | --- | --- |
| `w_path1` ops | 980,968 | 53,836 |
| `w_native_dir` ops | 121,805 | 20,225 |
| `w_nmap` ops | 783,235 | 615,919 |
| map chain ops over the run (`natmapop=` line) | 1,467,165 | 1,169,708 |
| PATH1 marks held / in a payload's op / in a map chain's op / ops of marks alone | - | 1,829,205 / 205,990 / 1,469,810 / 129,009 |
| GS digests (140) | | 140 of 140 identical (`hashsum.sh`: all `173ca06a`, memreg `1818a6ba`) |
| submitted frames (`subhash`: every pass, command, vertex, uniform and texel) | `70c33cf6` | `70c33cf6` |

Pictures: a second pair on the same route without `subhash` (which takes the frame hook from the GPU stand-in), picture
hashes every 501 frames from 3,001 (`KH1_HOST_GXM_HASH=1`: display, 3D and slot targets): **24 of 24 identical**, GS
digests 140 of 140 identical (all `8b527a0c`, memreg `87525c1c`).

Most marks were the map chains' own set-up marks: each put a `w_path1` op and so ended the held map chain op, so
`natmapop` put almost one op per record before. Now they are records of the chain's op.

The host's times are not comparable between the two runs (the VM's load moved every op's time by up to 3x, `w_qwords`'
included, whose ops are the same), so the gain is for the console's op split. The ops left are the payloads' own
work. `ndtime` (1 payload in 4, natgsdirect=1, host): of the payloads' worker time, the state ops and texture lookups
(`prim_state`) 56 %, the GS model's bookkeeping (the PRIM write, the draw record lookup, GS memory's targets) 23 %,
ending the open op 4 % and the recording put 5 %. So dropping the GS model for these payloads would take at most
about a quarter of their time, and it would change the GS digests (the draw counts, the target marks a later texture
lookup reads); the state ops and the texture lookups are the recorder's and go with the texture work (emulation-map
row 1e). That part is not done here.

### Vita3K (2026-11-25)

The relinked VPK (`relink.py` against batch 76's build), Traverse Town (`tt_vita.txt`, `goto=3,0,0`, 7,000 frames,
`realtime=0`), `natgsdirect=0` against `1`; the `gs worker ops` line averaged over frames 3,000-7,000 (34 windows),
ms a window (ops a window). Vita3K's timing is not the console's; the op counts are the point.

| op | natgsdirect=0 | natgsdirect=1 |
| --- | --- | --- |
| `w_path1` + `w_path1n` | 21.6 (27,329) | 3.0 (2,378) |
| `w_native_dir` | 64.6 (3,513) | 63.4 (3,405) |
| `w_nmap` | 79.3 (116) | 69.5 (115) |
| the three | 165.5 | 135.9 |

The `natgsdirect=1:` line there: ~20,000 marks a window, ~17,000 of them handed over in a payload's op, ~200 in a map
chain's, ~2,500 ops of marks alone. In this route the payload ops do not join each other (another op, renderer B's
texture slot or a send, comes between), so `w_native_dir` keeps its op count; the marks' own ops are what goes.

## Renderer B's texture sends in the payload ops (`natgsdirect=2`, #356, on by default)

### Why

With `natgsdirect=1` the payload ops still did not join on the console routes: each renderer B part is a texture send
(func_0015ff78's state 2, taken at the call by `rbtex`: `kh1_dma_ot_take`) and then its natobj payload, and the send
put a `w_send` op and a `w_objtex` op (whose arguments are never the same twice) and published the queue
(`gs_send_done`). A publish ends the ring's join (gsqueue.c `q_put`: a published op is the worker's), so each part's
payload op stood alone. Vita3K's Traverse Town route above: `w_native_dir` ~3,400 ops and ~63 ms a window.

### What changed

`host/null/dmawalk.c` (`kh1_dma_ot_take`, `w_native_dir`), config.txt `natgsdirect=2` (host `KH1_HOST_NATGSDIRECT=2`),
the default; `natgsdirect=1` is #324's order (the fold off), `0` every mark its own op:

- The texture send goes on the queue as a record of the payload ops' own: `w_native_dir`'s data is a run of
  two-qword payload records (the reference's first word is a pool pointer, never 0); a record whose first word is 0
  is `{0, nq, the sender, the PATH1 marks held before the send}` and the send's `nq` qwords of `ot_build` words.
  `ot_w` keeps a qword in front of it (`ot_hw`) for the header, so nothing is copied twice.
- The worker runs that record as the send's ops ran: the marks (`kh1_gs_path1` / `_n`), `w_send`, `w_objtex`; then
  the payload records as before (their marks, `nat_one`). The same calls in the same order, so the GS model, GS
  memory, the recording and the pictures are the same.
- No publish at the send: the part's payload op joins the texture record, and the next part's records join that, so
  a run of parts is one `w_native_dir` op (up to gsqueue.c's `PUBLISH`, 16 KiB, or the next op of another kind).
- `rbop=1` (off by default, docs/native-rb.md step 2) keeps its own way and takes precedence.
- `objtex`'s guard (`ot_guard`) lets `w_native_dir`, `w_send` and `w_objtex` through alike, so a waiting texture
  upload is done at the same op boundary as before.

The Vita's `natgsdirect=` watchdog line (`host/vita/keys/keys_gs.c`) and the host's exit line end with `N renderer B
texture sends folded into the payload ops`.

What could move: only when the worker sees the ops. docs/native-rb.md natrb-5 saw `rbop`'s dropped publish (once a
part) raise the GPU thread's joins of the map's runs at the island's horizon (28 -> 24 fps on 0.0.246) through the
worker's idles. This fold drops the same publish. The console A/B (`natgsdirect=1` against `2` at the horizon and on
the tt route, the `[RB] gs worker idle` and `natvbjoin` lines) decides whether the default stays; `natgsdirect=1` is
the off switch.

### Vita3K (2026-12-14)

The VPK relinked against batch 90's build (`relink.py`, `kh1-vita-batch/build/work`), Traverse Town (`tt_vita.txt`,
`goto=3,0,0`, 7,000 frames, `realtime=0`), `natgsdirect=1` against `2`; the `gs worker ops` line averaged over frames
3,000-7,000 (45 windows), ms a window (ops a window), named against the relinked `kh1.elf`. Vita3K's timing is not
the console's; the op counts are the point.

| op | natgsdirect=1 | natgsdirect=2 |
| --- | --- | --- |
| `w_native_dir` | 29.9 (2,603) | 39.6 (863) |
| `w_objtex` | 12.4 (1,868) | - (folded) |
| `w_send` | 3.1 (3,823) | 1.5 (1,924) |
| `w_path1` + `w_path1n` | 1.2 (1,727) | 0.0 (26) |
| the five | 46.6 (10,021) | 41.1 (2,813) |
| every op | 276 (16,057) | 231 (8,783) |

`w_native_dir`'s ops fell by two thirds (2,603 -> 863). The `natgsdirect=2:` line: ~1,150-2,200 texture sends folded
a window. Pictures: a second pair with `hold=1501,3001,4501,6001` and Vita3K window captures at the holds: **4 of 4
byte-identical** (`shots_cmp.py`: 4 same).

### Host (2026-12-14)

ARM `kh1-arm-gxm` under qemu (the kh1fast VM), `KH1_HOST_GSQ=1 GPUQ=1 RECQ=1 VITALIKE=1 TRACE=2`, Traverse Town
(`tt_vita.txt`, `goto=3,0,0`, 7,000 frames), GS digests every 50 frames; `KH1_HOST_NATGSDIRECT=1` against `2`, the
same binary. Run script and logs: `runtime/autopilot/runs/issue-356-1/` (`hostrun.sh`, `run-g1/g2/p1/p2.log`).

| | natgsdirect=1 | natgsdirect=2 |
| --- | --- | --- |
| GS digests (140) | | 140 of 140 identical |
| submitted frames (`KH1_HOST_SUBHASH=1`) | `ced58948` | `ced58948` |
| picture hashes every 501 frames from 3,001 (`KH1_HOST_GXM_HASH=1`, display / 3D / slot targets, a second pair) | | 24 of 24 identical (digests 140 of 140 too) |
| texture sends folded over the run | 0 | 87,299 |
| ops of marks alone over the run | 120,777 | 33,478 |
| worker ops, frames 4,000-6,000 (`KH1_HOST_OPSPLIT`): `w_native_dir` | 20,467 | 66,605 |
| `w_objtex` | 46,138 | - |
| `w_send` | 138,687 | 92,549 |
| `w_path1` | 52,114 | 5,976 |
| every op | 478,591 | 386,316 |

On the host's route renderer B's parts mostly draw through `w_bdraw` (natone's mesh chains, 38,131 ops), not a
natobj payload op, so a folded texture record has no payload op to join and is a `w_native_dir` op of its own (the
`w_objtex` ops become `w_native_dir` ops one for one); what goes is each part's `w_send` op and the marks' ops. On
Vita3K (and so the console's route) the parts are natobj payloads and the records join them (above). Folding the
texture record into `w_bdraw`'s op too would be a step of its own.

## Renderer B's texture sends in the payload ops (`rbop=`, #356, #409; `rbop=2` the default since 0.4.31)

A renderer B part's texture send (`w_send` + `w_objtex`) is held on the game thread and joined into the op that draws
the part (dmawalk.c `rbo_*`, docs/native-rb.md "Step 2"): `rbop=1` into natobj's payload op (`w_rbpart`), `rbop=2`
(#409) also into a walked mesh chain's op (`w_rbbd` with natone's `w_bdraw`, `w_rbpw` with a packet-by-packet chain's
first payload), the mesh send's `w_send` and marks inside. The worker makes the same calls in the same order. On the
host's tt route (frames 4,000-6,000) `rbop=2` takes the worker's ops from 423,482 to 295,747 (`w_objtex` 45,233 -> 0),
with GS digests and the submitted-frames hash identical to `rbop=1`. #356's `natgsdirect=2` (the autopilot's develop)
is not in this tree; `rbop` is this tree's form of the same fold.

In develop (after merging main's #409, 2026-12-17) both are in the tree: `kh1_dma_ot_take` tries `rbop` first, so with
`rbop=2` the default every renderer B texture send is held by `rbo_*` and #356's `natgsdirect=2` fold (above) no longer
runs by default; `rbop=0` brings it back. The autopilot's next batch measures the pair.

