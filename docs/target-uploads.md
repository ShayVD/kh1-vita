# The GPU thread's uploads into targets (`upstamp=`, `pendsame=`, `pendunder=`)

## Readers answered from sources (`gsreadsrc=`, #328, 2026-11-24)

config.txt `gsreadsrc=` (default 1; 0 off; 2 the check mode). Phase 7, road-to-30.md section 5 condition 4: nothing on
the GPU thread should read GS memory, so the frame copy (`kh1_pipes_snap`) and the GS model behind it can go (#329).

**What the GPU thread reads of GS memory** (`host/vita/vitagl.c`, defaults, with the frame copy):

| reader | site | before | with `gsreadsrc=1` |
| --- | --- | --- | --- |
| uploads into targets, whole CT32 blocks noted from a source | `pend_write` -> `pend_src` (`pendsrc=1`) | the source's rows | the same (counted as answered from a source) |
| uploads into targets, any other noted block (a partial mask, T8 / T4 / Z32 notes) | `pend_write` | the note decoded into the copy (`snp_put`), then the copy's words | the note decoded into the reader's own 64 words (`kh1_gsmem_snap_src_block`): the copy is neither read nor written |
| uploads into targets, a block the copy holds itself (a page copied from GS memory) | `pend_write` | the copy's words | the same: **still a GS memory read** |
| loose textures and `loosepart`'s cells, every block noted in the PSM the texture reads (CT32, T8, T4) | `gs_read_rect` (`loose_texture`, `loose_part`) | the notes decoded into the copy, then `rect_in` over it | the texels straight from each block's source rows (`kh1_gsmem_snap_src_rect`) |
| loose textures with any block not so noted | `gs_read_rect` | the copy | the same: **still a GS memory read** |
| texture uploads (`KH1_GXM_TEX_UPLOAD`), palette fills | `kh1_pipes_frame_texels` / `_pal` (`pipes.c`) | the texture and palette caches' converted entries, copied at the frame | the same: not GS memory |
| CLUT readbacks (`KH1_GXM_PAL_READBACK`) | the target's GPU memory | the uploads pending into the target written first (`pend_flush`, the rows above), then the target's pixels | the same: the readback itself reads the GPU's target, not GS memory |

Within a block a pixel's place depends on the PSM alone, so a note (the block's top left pixel in the source, the
source's row stride, the PSM it was bound in) gives the rows of any rectangle read in that PSM whatever the buffer widths;
a rectangle with any block not noted in the reader's PSM (or not starting at a block's corner) reads the copy as before.
`gsreadsrc=0` is the path before exactly: only the counters below are added.

**The counter.** `kh1_vita_gsreads`: 256-byte blocks of GS memory the GPU thread still read (the frame copy's bytes, or
the live model's when there is no copy), with `kh1_vita_gsreads_k[0]` the uploads into targets and `[1]` the loose
textures; `kh1_vita_gsreads_src` the blocks answered from sources instead (`pendsrc`'s included). The watchdog's
`gsreadsrc=` line prints them a window, and perfcount registers the total as `gpu.gsreads` (both in `host/vita/main.c`
and `host/vita/perfcount.c`, left as patches by #328: outside its files).

**The check mode** (`gsreadsrc=2`): each loose rectangle answered from the notes is read from the copy too (its notes
then decoded into it) and compared (`checked`, `differ`, the first eight logged). A block's decode is not compared: it
is the copy's own `snp_decode` on the same note, so the two cannot differ. The host test `tests/host/gsfast_test.c`
(its texsrc random stream, `snapsrc=1`) compares both against the copy at every frame copy it takes.

**What it cannot answer, and why the count is not 0 yet.** Most blocks the uploads into targets write are not notes:
the pendid runs above (0.0.153) found ~1,500 of ~31,700 held blocks a window with a source note and the rest GS
memory's own bytes, either uploads `texsrc` does not bind (small loads through the GS queue's ring, uploads in pieces
or over part of a block) or bound blocks some reader stored before the take. Those have no source left once the take
has run. Taking them to 0 is #327's work (image loads keyed by source, stored to GS memory only when read back), after
which the same readers answer them here with no further change.

**Measured.** Host only (no Vita or Vita3K run in #328: the coordinator's batch builds the VPK). `gsfast_test`'s texsrc
stream (with #328's test patch): 50 rectangles and 7 blocks answered from notes in each `snapsrc=1` pass, 0 differing
from the copy; with T4's nibble order broken in `kh1_gsmem_snap_src_rect` the same test finds 14 of 50 differing and
fails. Host pictures cannot move: the host's renderer is `gxm.c`, which #328 does not touch, and the gsmem.c functions
added are read only by `vitagl.c`. The gate's figure is `gpu.gsreads` on the console routes against `gsreadsrc=0`.

## Image loads and CLUT loads by source (`ldsrc=`, `clutnostore=`, #327, 2026-12-11)

Phase 7 (emulation-map.md section 3c, rows 1d and 1e): an upload or a CLUT load should not write GS memory unless
something reads that memory back. Two switches, both on by default, both one config line from the path before.

**`ldsrc=1` (default again; `0` off; host `KH1_HOST_LDSRC`).** `host/null/gsimage.c`. The game thread keeps every
upload's bytes in a kept copy (`load_kept`: the large loads in `big[]`, ldgen's small loads in `sml[]`). With
`ldsrc=1` and `texsrc=1` the GS worker binds the upload to that copy (`kh1_gsmem_image_src`, tagged with the copy's
generation) instead of storing it: the blocks wait in the copy, the texture cache answers from it (`texsrc`), and GS
memory gets the bytes only when a reader needs them there (a texture the source cannot answer, the frame copy's
notes, a store over part of a block). A copy a binding may wait in is never overwritten or freed by the game thread:
new bytes go into a new buffer and the old one goes to the worker (`kept_drop` -> `w_big_drop` ->
`kh1_gsmem_src_forget`), which gives up its bindings and frees it once no frame copy's note points into it.

- 0.0.98-0.0.984 had `ldsrc=1` for the large loads only, and it was slower on the Vita: the frame copy stored every
  waiting block at each take, because the GPU thread's uploads into targets read them. The frame copy now notes
  waiting blocks (`snapsrc`, `pendsrc`), its readers answer notes from the source (`gsreadsrc`, above), and #329 takes
  only the pages its readers read, so the trade is tried again.
- **New: the small loads.** `sml[]` copies were overwritten in place and freed under the 8 MiB budget; with
  `ldsrc=1` both go through `kept_drop` (the budget given back at once, the buffer freed by the worker later). PPP's
  per-draw texture reloads (`w_load_gen`, #326's report) are these loads.
- **The free list.** The worker frees given-up copies at the next frame copy. Small loads give up many more of them,
  and #329's frame ops may go without a take, so the list (`snp_free`, 64 -> 256) is cleaned when full: a buffer no
  note of the copy points into is freed at once (`snp_free_unref`; the reader clears a note with a release store after
  its decode). One still noted when the list is full is kept, not freed (`kh1_gsmem_src_kept_late`, expected 0).
- Uploads through the GS queue's ring (`ldgen=0`), uploads in pieces and uploads over part of a block are not bound
  (no source that outlives the call, or `sb_ok` refuses them): those still store.
- Counter: `kh1_gs_ld_stores` / `kh1_gs_ld_store_bytes`, the uploads (any path) whose bytes were stored into GS memory.

**`clutnostore=1` (default; `0` off; `2` check mode; host `KH1_HOST_CLUTNOSTORE`).** `host/null/gsmem.c`. A CLUT
load whose blocks all wait in sources is keyed by those sources (`clutsrc`). When the key is not found (a new palette,
or its slot taken), the load read its entries through `kh1_gsmem_read_rect` / `_read_pixel`, which first stored every
one of its blocks from its source into GS memory. Now `clut_from_src` decodes each block from its source into a
scratch block (`snp_decode`: the bytes a store would leave) and reads the entries at the places CBP names in the
CLUT's layout (each entry's word from `kh1_gsmem_addr`, its block by `blk_of`: kb
`gs-clut-readback-honours-cbp-block-offset`), so the blocks keep waiting. `2` reads the entries both ways and counts
the loads that differ (`kh1_gsmem_clutnostore_bad`). Counter: `kh1_gsmem_clut_stores`, blocks stored from a source by
CLUT loads (the source-keyed miss and the blocks a content-hash load stores first).

Not changed: CLUT loads whose blocks do not all wait in sources (kept blocks, GS memory's own bytes) go by their
content hashes (`cluthash`) as before, and texture lookups stay `texsrc` / `texmulti` / `srcsig`'s.

The lookups' half (texture lookups and the palettes they bind, keyed by source and owned by the thread that records)
is #401's design note: emulation-map.md section 3c, "Source-keyed lookups owned by the recording thread", with the
`lkop=1` profile (pipes.c) that counts the lookups and CLUT loads by op and by what could key them.

**What reads these counters.** Host: the `clutnostore=` line at exit (`host/null/main.c`). Vita: the watchdog's
`clutnostore=` line every 2 s (`host/vita/keys/keys_gs.c`, part 1). Both, and the config key `clutnostore=`, come
with #327's patch outside its files (see the issue's report).

**Checked.** Host only; numbers in the issue's report. `tests/host/gsfast_test.c`'s texsrc stream hashes the
palettes of CLUT loads over waiting blocks into its state and compares texsrc=1 against texsrc=0: this caught a
stride read before it was set (an argument-order bug that only x86 gcc showed, as stage 4 part 2's did). Its new
clutnostore block (in the patch) checks the check mode finds 0 differences and that fewer blocks are stored than
with the switch off. `tests/host/gsimage_test.c` runs its ldgen and ldsrc sections with the new default.

### Attempt 2: a given-up buffer no longer dirties page 0 (`freeclean=`, `srcrect=`, 2026-12-12)

Batch 86 measured attempt 1 on Vita3K's tt route: `gs.snap.pages` fell 12.5 -> 1.0 a frame, but `gpu.gsreads` rose
27 -> 131 a frame in the first district event (frames 3600-5700). `ldsrc=0` alone puts it back and loses the
`snap.pages` gain, which is ldsrc's (clutnostore alone changes neither). The watchdog's `gsreadsrc=` line showed the
reads were the GPU thread's loose textures (~61,000 blocks a window, 0 before), and the `loose textures:` line that
~60 a window were read back equal to their GPU copy (`loosesame`), 256 KiB each: a 256 x 256 texture whose stamp in
the frame copy (`kh1_gsmem_snap_tex_ver`, the take that last changed each of its pages, `snap_ver`) moved every frame
while its texels did not.

A temporary log of the stamp's moves (the texture, the page whose version moved, and which branch of the take moved
it) named the texture and the cause: TEX0 `21b10000 00000006`, a T8H 256 x 256 at TBP 0 (pages 0-31), and page 0
moved by the take's "stored to" branch every frame. `kh1_gsmem_src_forget` (a kept copy given up: `w_big_drop`,
`kept_drop` in gsimage.c) set `dirty_pg[0]` so that `kh1_gsmem_snap_same` would let a take come and free the buffer.
The take then copied page 0 and gave it a new version. With ldsrc's small loads a kept copy is given up several times
a frame (240 a window in the event), so every texture over page 0 was read again from the copy every frame.

- **`freeclean=1`** (default; `0` off; host `KH1_HOST_FREECLEAN`). `kh1_gsmem_src_forget` no longer marks page 0;
  `kh1_gsmem_snap_same` says no while buffers wait to be freed (`snp_nfree`), so the take still comes. With #329's
  frame ops a take may still be skipped; `snp_free_unref` (attempt 1) frees unreferenced buffers when the list fills.
- **`srcrect=1`** (default; `0` off; host `KH1_HOST_SRCRECT`). Found by the same logs: uploads into several rectangles
  of one base in turn never found their own binding again (the repeat test looked only at the base's newest binding,
  `sb_h`), so each was bound anew. The repeat test now also tries the rectangle's own newest binding (`sb_hr`, by the
  whole rectangle) while every block of it still waits (a binding whose blocks were stored is bound again as before,
  which texmulti's keys need). Counter: `kh1_gsmem_srcrect_repeats` (the watchdog's and kh1-host's `srcrect=` line).
- **`ldsrclarge=1`** (default; host `KH1_HOST_LDSRCLARGE`): with `ldsrc=1`, 0 stores the large loads as before #327.
  The small loads' half is `smlsrc=` (docs/gs-worker-ops.md); #327's `ldsrcsmall=` is its old name (#400, below).
- Tried and dropped, both measured on tt: storing kept-copy uploads that overlap another kept copy's rectangle
  (`gpu.gsreads` 132, `gs.snap.pages` back to 12.4: the stores dirtied the pages), and keeping a page's version when
  only bindings had moved its `page_seq` (with freeclean, 10.3 without it against 10.6 with it: no gain).
- `tests/host/gsfast_test.c`: `srcrect_test` (two halves of one base in turn: the second round binds nothing and the
  texture's version stays; 0 binds both again) and `freeclean_test` (a buffer given up: the take still comes, and
  page 0's version in the copy stays with 1 and moves with 0). `gsfast_test rect` runs just these two.

The measurements are in the issue's report.

### `freeclean` against `snapver`, and `ldsrcsmall` folded into `smlsrc` (#400, 2026-12-23)

**`freeclean` and `snapver` each remove the same reads.** With `snapver=1` (gs-worker-ops.md, "A page's version moves
only with its bytes") a take of page 0 that copies none of its blocks keeps the page's version, so `freeclean=0` no longer
sends the textures over page 0 back to the copy. Vita3K, develop dbbee9c5, totals over the benchmark frames, two runs a
side (`gpu.gsreads` differs between runs of one side too):

| frames | counter | both 1 | `freeclean=0` | `snapver=0` | both 0 |
| --- | --- | --- | --- | --- | --- |
| tt 3600-5700 | `gpu.gsreads` | 14,210 / 14,702 | 14,174 / 14,210 | 14,218 / 14,210 | 151,900 / 267,156 |
| tt 3600-5700 | `gs.snap.pages` | 958 / 1,058 | 1,182 / 1,205 | 939 / 958 | 1,205 / 1,205 |
| tt 6000-6900 | `gpu.gsreads` | 459 / 578 | 462 / 586 | 479 / 595 | 18,902 / 19,014 |
| tt 6000-6900 | `gs.snap.pages` | 60 / 60 | 86 / 78 | 68 / 68 | 86 / 86 |
| dj 3300-3900 | `gpu.gsreads` | 24 / 24 | 24 / 24 | 24 / 24 | 24 / 24 |
| dj 3300-3900 | `gs.snap.pages` | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |

Over `snapver=1`, `freeclean=1` saves no reads, only the takes of page 0 (about 0.1 page a frame in the tt event). It stays
on: it costs one test a take, and it keeps the reads away when `snapver` is off. The pictures of `freeclean` 0 and 1 are
the same bytes (14 held frames on tt and dj).

**One switch for the small loads.** `ldsrcsmall` was read in one place, `own = smlsrc && ldsrcsmall`, so 0 in either
was the same thing. On tt and dj the two gave the same counters (tt event: `gpu.gsreads` 57,884 and `gs.snap.pages`
26,222 with either at 0). The config key `ldsrcsmall=` now sets `smlsrc` itself: `ldsrcsmall=0` still turns the small
loads' binding off, and the last line of either name wins. The watchdog's `smlsrc=` line shows it; `ldsrcsmall=` is gone
from the `ldsrclarge=` line. On the host `KH1_HOST_LDSRCSMALL` is the old name of `KH1_HOST_SMLSRC`, which wins when both are set.
Vita3K, the port relinked before and after the fold: the 14 held frames of tt and dj are the same bytes.

## Stamps: the cut without reading the block (`upstamp=`, 2026-11-15, `feat/upload-stamps`, VPK 0.7.70-0.7.71)

config.txt `upstamp=` (default 1; 0 off; 2 with its checks; 3 the checks' own test); host `KH1_HOST_UPSTAMP`. The
sections below this one are PR #93's `pendsame` / `pendunder` as written; this one is the approach their Vita
runs named as left: know from the GS side that a block did not change, and never read it.

**What is compared.** The frame copy of GS memory now carries three words a block that name its 256 bytes without
reading them (`host/null/gsmem.c` `blk_id`, `kh1_gsmem_snap_id`), set at each frame copy for every block of a page
the copy takes and every block it notes in a source:

| kind | the three words | when | equal words mean |
| --- | --- | --- | --- |
| 1, content hash | `blk_h0`, `blk_h1`, 1 | the block's hash is known (`blk_hok`): the whole-block uploads set it as they store (`band_*`), the kept blocks and a source's remembered hashes bring it, a texture signature computes it | the same bytes, by the 64-bit hash the texture cache's signatures already rest on |
| 2, source key | the binding's memo id, the block's place in its rectangle, 2 | the block waits in a source (texsrc) and no store has hashed it yet | the same source address, size, sample, generation, PSM and row length: texsrc's own trust (the texture cache's key for the same texture) |
| 3, store number | `blk_wst`, 0, 3 | else | no store changed a byte of the block since (a counter never given twice) |

The same three words for the same block at two frame copies are the same bytes. The converse does not hold (a
block stored with other bytes and back gets a new store number until something hashes it): that only costs a write.

**Every writer of GS memory, and what it does to the id.** `vm` is static in `gsmem.c`; every store into it goes
through one of three places that clear the block's hash, and each of them now gives the block a new store number,
or it sets the hash of what it stored:

| writer | path | id after |
| --- | --- | --- |
| host-to-local uploads, whole blocks (CT32 / Z32, T8, T4) | `trx_bulk` -> `band_c32` / `band_t8` / `band_t4` -> `band_mark` | hash of the stored bytes (`bh_keep`), changed or not |
| host-to-local uploads, rows, runs and single pixels (all PSMs, CT24's `trx_bulk24`, `trx_pixel`) | `st32` / `st32_was`, `put_at`, `STORED` | new store number when a byte changed; untouched when the bytes were the same |
| the same upload again (`kh1_gsmem_image_same`), its kept blocks (`kb_apply`, lazy or not) | `STORED` when the block changes, then the kept hash | the kept block's hash |
| an upload bound to its source (`sb_bind`) | hash cleared, or taken from the source's memo | new store number, then kind 2 (or the remembered hash) while it waits |
| a waiting block stored when read (`sb_put`, `lz_block`) | `band_*` + `bh_keep`; a kept block's bytes copied in | the hash (the id it was given when bound or applied still names those bytes) |
| a waiting block overwritten whole (`sb_unwait`) | `STORED` | new store number |
| local-to-local copies: whole blocks (`cp_blocks`) | `STORED` when the bytes differ, then the source block's hash if known | the source's hash, or a new store number |
| local-to-local copies: by address tables or pixel by pixel (`cp_fast`, the loop) | `wr32` / `put_at` | new store number when a byte changed |
| the software ops left in the GS worker: sprites into the model's pixels, flat sprites for the present, pixel writes (`kh1_gsmem_sprite`, `kh1_gsmem_flat_sprite`, `kh1_gsmem_write_pixel`) | `wr32` / `put_at` | new store number when a byte changed |
| `kh1_gsmem_reset` | all blocks | one new store number for all |
| the frame copy itself: the take's page copies; a noted block decoded by its reader (`snp_put`) | not GS memory; the copy's bytes become what the id already names | unchanged |

A draw the model does not rasterise (`kh1_gsmem_draw`) writes no byte of `vm` (it marks pages as a render's output);
what it does to a target's pixels is the backend's business (the forgetting below). The CLUT buffer is not GS
memory.

**Which ids a frame copy refreshes.** A store that changes a byte dirties its page (`TOUCHED`), and the take
copies dirty pages; a binding does not dirty its page but puts its blocks on `lz_list`, which the take walks to
note them. Those two sets are every block whose bytes can differ from the copy before, so ids are set there and
nowhere else (a hash computed later for unchanged bytes leaves an older, still true id in the copy).

**The backend** (`host/vita/vitagl.c`, and `host/vita/gxm.c` for the host's picture checks). `pendsame`'s machine
is kept whole: per target and block, whether the target's pixels still are what was last written (forgotten under
a draw's scissor rectangle, a blit, a partial write, a target made again), and `pendunder`'s blocks held under a
covering draw that keeps FBMSK's bits. Only the test changes: the three words the block was last written with are
kept (512 bytes a page of the target) and compared with the copy's three words. No word of the block is read: not
from the frame copy, not from the kept words. `pendunder` is on by default again (it does nothing with
`upstamp=0 pendsame=0`, which is the code path of 0.6.77).

**The checks** (`upstamp=2`; slow, it waits for the GPU at every block left out):
1. *By contents.* The 64 words are kept as `pendsame` keeps them; every block the stamp leaves out is compared
   with them (a difference is counted, logged with the block and its id, and the block written).
2. *What the stamp misses.* A block written though its words equal the kept ones is counted.
3. *The pixels.* `pendsame=2`'s check: the target's pixels of each block left out against its words (real on the
   Vita and in the host's rasteriser; blind to draws in Vita3K, see below).
4. *Every block of GS memory, not only the pended ones* (`kh1_gsmem_idchk`): at each frame copy the bytes of
   every block the copy takes or notes are kept, and a block with the same id as at the copy before and other
   bytes is counted. This is the check that would catch a writer of GS memory that moves no stamp, wherever it
   writes.
`upstamp=3` leaves the draws' forgetting out, so check 3 must report differences (the checks' own test).


**Measured on the Vita (2026-11-16, VPK 0.7.71, `build/hw/stamps-tt-*` in the main checkout; three runs through
`tools/vita/hw_run.sh`, the owner's config plus `frames=7000 renderer=native fps=1 wide=1`, Traverse Town
`tt_vita.txt`; one pair, not two: the hardware batch was trimmed to 25 minutes). The cut is exact on the hardware
and a small gain: +0.5 pictures/s in the First District.**

Means of the watchdog's 2 s windows lying wholly inside a stretch (`hwagg.py`, as PR #93's table); ms and blocks
are of a 2 s window:

| Traverse Town | save's room | First District (4,450-5,700) | pause menu | busier view (6,560-6,950) | 3,000-7,000 |
| --- | --- | --- | --- | --- | --- |
| pictures/s, defaults (`upstamp=1`) | 29.6 | **26.4** | 42.4 | **19.0** | **27.1** |
| pictures/s, `upstamp=0` | 29.4 | 25.9 | 42.6 | 18.8 | 26.6 |
| GPU thread ms, on / off | 1,498 / 1,546 | 1,508 / 1,525 | 1,157 / 1,165 | 1,694 / 1,714 | 1,410 / 1,440 |
| submit ms, on / off | 860 / 956 | 1,108 / 1,151 | 381 / 386 | 978 / 1,006 | 876 / 927 |
| flushes of pending blocks, ms in all, on / off | | **213 / 294** | 0 / 0 | **199 / 261** | |
| CPU's target-upload ms (the writes), on / off | 140 / 225 | 157 / 265 | 0 / 0 | 162 / 237 | 123 / 200 |
| blocks written (capture + off-screen), on | 3,919 + 3,967 | 9,153 + 3,963 | 0 | 7,448 + 7,378 | 5,880 + 3,723 |
| blocks written, off | 45,312 + 7,192 | 53,432 + 7,597 | 0 | 38,807 + 13,426 | 39,373 + 6,783 |
| blocks left out by their id, on | | 49,008 | 0 | 36,980 | |

- **On is 0.5 pictures/s faster in the First District and over frames 3,000-7,000, 0.2 in the busier view and the
  save's room; the pause menu is the same within noise (it flushes nothing).** One pair only: PR #93's pairs on
  this route repeated to 0.1, so 0.5 is a real difference and 0.2 is at the edge of one. PR #93's compare lost 0.7
  on the same stretch; the stamp turns the same cut into a gain.
- **The flushes fall by 81 ms a window in the First District (294 -> 213) and 62 ms in the busier view**, about
  half of the 150-180 ms expected below: 78 % of the blocks are left out, but the 13,100 still written and the
  three flushes a picture keep 213 ms (their waits for the GPU and the GPU's copy scenes are in that figure and
  were not split from the writes). The GPU thread gets 17-48 ms of it back; the submit 28-96 ms.
- **Check mode, `upstamp=2 pendunder=2`** (slow by design: 12.2 pictures/s): **1,671,559 blocks left out and
  compared with their kept words, 0 differed; 0 written whose words were the kept ones; 2,245,740 blocks compared
  at frame copies, 0 with the same id and other bytes; 796,806 kept blocks' pixels compared with the target, 0
  differed; 874,752 blocks' held bits compared, 0 differed; 874,752 marked blocks read after their scene, 0 with a
  marker pixel left.** On the Vita the target's memory is the GPU's surface, so these are the real pixel checks.
  Every block left out carried a content hash.
- Every run: `7000 frames: stop`; the owner's files restored after the batch (config.txt 147 bytes).
- **Not run on the hardware:** Destiny Islands and the second pair (the trimmed batch). `FULL=1
  build/tu/vita_batch.sh 0.7.71` is the whole of it.

**Before the Vita runs (Vita3K and the host).**

*Blocks left out, Vita3K 0.7.71, Traverse Town (`tt_vita.txt`, `goto=3,0,0`), a picture* (runs tt-on1 and tt-off5,
whose pictures are identical; First District frames 4,450-5,700 / busier view 6,560-6,950):

| a picture | First District, `upstamp=0` | `upstamp=1` | busier view, `upstamp=0` | `upstamp=1` |
| --- | --- | --- | --- | --- |
| uploads into targets (slot capture + off-screen) | 35 + 36 | 35 + 36 | 38 + 39 | 38 + 39 |
| blocks pended | 3,293 | 3,330 | 4,202 | 4,202 |
| blocks written | 897 (768 + 129) | **240** (176 + 65) | 896 (768 + 128) | **130** (66 + 64) |
| blocks left out by their id | 0 | **659** (-73 %) | 0 | **766** (-85 %) |
| of them: the target still holds them / under a covering draw | | 287 / 371 | | 286 / 480 |
| by kind of id: content hash / source key / store number | | 659 / 0 / 0 | | 766 / 0 / 0 |

These are `pendsame` + `pendunder`'s counts of PR #93 (225 / 130 written a picture): the stamp finds every block
the compare of contents found. The check mode counts it: **0 blocks were written whose words equalled the kept
ones** in every check run below. In the pause menu nothing is written either way (2,452 blocks pended a picture,
none flushed). A Vita window of 2 s holds ~52 pictures in the First District, so about 34,000 blocks a window
would be left out there (PR #93's Vita runs wrote 60,400 blocks a window with the cuts off and counted 47,800 left
out by `pendsame` + `pendunder`).

*The checks.*

| run | blocks left out, compared with their kept words | differed | written though the words were the kept ones | blocks compared at frame copies (`idchk`) | same id, other bytes |
| --- | --- | --- | --- | --- | --- |
| Vita3K 0.7.71, Traverse Town, `upstamp=2 pendunder=2`, 7,000 frames | 1,225,885 | **0** | 0 | 2,024,484 | **0** |
| Vita3K 0.7.71, Destiny Islands (`goto=1,3,10`: the pier at sunset, then the island), 7,000 frames | 1,058,360 | **0** | 0 | 1,261,940 | **0** |
| Vita3K 0.7.70, Traverse Town, `upstamp=2`, 7,000 frames | 1,212,863 | **0** | 0 | 2,010,584 | **0** |
| host, Traverse Town (`tt2_en.txt`, `KH1_HOST_GOTO=3,0,0`), `KH1_HOST_UPSTAMP=2`, to frame 4,500 | 478,148 | **0** | 0 | 818,268 | **0** |
| host, Destiny Islands (`shop_en.txt`, `KH1_HOST_GOTO=1,3,10`), `KH1_HOST_UPSTAMP=2`, to frame 4,500 | 630,600 | **0** | 0 | 752,060 | **0** |

All these blocks carried a content hash. The pixel checks in the same Vita3K runs (544,801 + 681,084 and
353,720 + 704,640 blocks' pixels against their words, 0 differed) say only that the CPU's own writes are
consistent: Vita3K does not bring a draw back into a target's memory (the marker of `pendunder=2` is still there
after every scene, as PR #93 found). On the host's rasteriser they are real (below); on the Vita they are run 9 of
the batch.

*The unit test* (`tests/host/gsfast_test.c id`, run by `tests/port_selftest.sh`): 6,000 random ops (uploads of 24
buffers' bytes in five PSMs, whole blocks and not, plain, through `kh1_gsmem_image_same` and bound to their source;
local copies; pixel writes of the same and of other bits; resets), a frame copy after a third of them, every
block read from each copy: over 2,008 copies a written block kept its id 187,442 times by hash, 2,873 by source key
and 732,233 by store number, 202,876 ids moved, and **no block kept its id with other bytes**; a second pass with
`srchash=0` (bound blocks named by their binding's store number) the same. Taking the stamp out of any one of the
three sites (`STORED`, `st32_was`, `sb_bind`) fails it (369,721 / 199,412 / 8,270 blocks with the same id and other
bytes; the take's own check counts 33,095 / 20,519 / 5,104 of them).

*Pictures, Vita3K 0.7.71* (window captures inside `hold=4600,5200,5760,6400,6900`, compared pixel by pixel, the
fps counter left out; eight runs with the defaults and eight with `upstamp=0`). The room jump lands on frame 2,837
to 2,841 from run to run, so only runs with the same jump frame are compared: 33 pairs. Runs with the same jump
frame fall into classes of mutually identical pictures, and the classes do not follow the switch:
- jump 2,840 (eight runs): {on1, on8, off5, off6, off7, off8} are identical at all five holds, {on7, off2} are
  identical to each other, and the two classes differ at two holds (2,112 pixels, none by more than 8 of 255; 408
  pixels in a 28 x 22 box: Donald's face in another frame of its blink);
- jump 2,837: on6 and off4 are identical at all five; on2 differs from both by the same 6,516 and 604 pixels;
- jump 2,839: on3 and off1 are identical at all five; jump 2,838: on4 and on5 differ at two holds (748, 732).
**Of 18 on / off pairs 11 are identical at all five holds, and every difference between an on and an off run is
also the difference between two runs of the same setting** (off2 / off5, on1 / on7, on2 / on6): run-to-run
variation of the emulator's timing, not the switch. Every run: `7000 frames:
stop`, 0 skipped draws. Destiny Islands by `goto=1,3,10` is a cutscene whose animation phase differs from run to run
(the one same-jump pair differs in Sora's blink and the sea), so its captures decide nothing; `distart=1` in
Vita3K (0.7.70, three holds, 0 pixels) reaches no frame copy and no upload into a target in 9,000 frames, so it
decides nothing either. The host's hashes below are the picture check for that room.

*The host's software rasteriser* (`tests/host/gxm_mock.c` under `host/vita/gxm.c`, which carries the same change:
`KH1_HOST_UPSTAMP`; x86 under qemu-i386 in the `kh1fast` VM; `KH1_HOST_PENDLAZY=1 KH1_HOST_VITALIKE=1`, Traverse
Town's First District by `tt2_en.txt` + `KH1_HOST_GOTO=3,0,0` and Destiny Islands by `shop_en.txt` +
`KH1_HOST_GOTO=1,3,10`, 4,600 frames, a picture every 301st frame from 3,000: the display and the 3D target
hashed).
- *A fault of the stand-in found on the way, fixed in `gxm.c` (host only).* The first runs (a picture every 151st
  frame) gave the 3D target another hash at frame 3,019 with the cut on (`8fb676cd`, the check mode the same)
  than off (`03c0f6f7`), the display's the same. Cause: on a frame the stand-in does not rasterise, the GPU's copy
  of pending blocks (`put_fill` / `put_draw`: quads, drawn when the target's scene is still in flight) never
  reaches the target's memory, yet the blocks stop being pending and, with any of these cuts, count as held; a
  later upload of the same words is then left out where the run without the cut writes it by the CPU. On the Vita
  and in Vita3K the quads are drawn. `gxm.c` now lets the CPU write on unrasterised frames
  (`kh1_gxm_mock_raster`); PR #93's host runs carried the same hazard and reported identical hashes; why they did not meet it was not looked into.
  With that, the same point (frame 3,009 of the new runs) hashes the same on, off and in check mode in both rooms.
- *Pictures on and off* (`KH1_HOST_UPSTAMP=0` / `1` / `2`): **every display and 3D target hash is identical in the three
  modes: Traverse Town 6 pictures (frames 3,009, 3,310, 3,611, 3,912, 4,213, 4,514), Destiny Islands 6 (the same
  frames)**; every other one is a real frame of the 30 fps room (278 and 185 draws at 3,310), the rest its repeat
  frames. All six runs: `RUN-DONE rc=0`.
- *The check on the host* (`KH1_HOST_UPSTAMP=2`: kept words, the target's pixels, every block at each frame copy):
  to frame 4,500 of Traverse Town 478,148 blocks left out and compared with their kept words, 0 differed; 0 written
  whose words were the kept ones; 478,148 blocks' pixels compared with their words (in the bits held), 0 differed;
  818,268 blocks compared at frame copies, 0 with the same id and other bytes. Destiny Islands: 630,600 / 0 / 0 /
  630,600 / 0 / 752,060 / 0. No check line printed in any run. (The first Destiny Islands check run failed to load
  its save, the known fault of this route in a loaded VM: no `world 8 room 7` at frame 2,530; it was run again.)
- *Time of the flushes on the host* (the GPU thread's CPU time inside `pend_flush_sel`: tests, waits and writes;
  x86 under qemu, so only the ratio means anything): to frame 4,500, Traverse Town 17,966 flushes: 4,482 ms with
  `upstamp=0` (859,484 blocks written) against 3,249 ms with the defaults (381,336 written, 478,148 left out), -28 %;
  Destiny Islands 16,473 flushes: 3,975 ms (746,676 written) against 1,983 ms (116,076 written, 630,600 left out),
  -50 %. The check mode is slower than either (5,712 / 6,301 ms: it reads and keeps every block). On this emulated
  x86 a block left out still costs a good part of a written one's time (the loop over the pending list, the test,
  the counters), where the Vita's written block pays for 256 bytes into uncached GPU memory; the ratio on the Vita is
  the batch's to measure.


**What is not covered.** Destiny Islands on the Vita; a second Vita pair. The source-key kind (2) and
the store-number kind (3) left no block out in these routes (every pended block had a hash by its frame copy; the
ids are taken at every frame copy whether the switch is on or not: ~800-1,300 a picture in the First District,
the blocks of the 25-40 pages a copy takes);
they are exercised by the unit test and by `idchk` (the frame copies took ~6,100 ids by source key and ~34,700 by
store number in 3,000 host frames), not by a target. Fights with particle textures through the slot, the other
worlds, the Dive's put path.

**The Vita batch as planned** (runs 1 (one pair) and 3 were made, above: `build/tu/vita_batch.sh 0.7.71` in the worktree, logs to `build/hw/stamps-*` of the
main checkout; trimmed at the coordinating session's request to runs 1 (one pair) and 3, ~25 min; `FULL=1` runs
all of it, ~75 min; `hw_run.sh --restore` and the 147-byte config check at its end):
1. Traverse Town, `tt_vita.txt`, `frames=7000 renderer=native fps=1 wide=1`: defaults against `upstamp=0`, twice,
   alternating. Read pictures/s, the GPU thread's ms and the submit's ms in the First District (4,450-5,700) and
   the busier view (6,560-6,950) with `hwagg.py`; the new `upstamp` line's "flushes of pending blocks took N ms in
   all" (tests, waits and writes together) and its blocks left out; "uploads into targets written by the CPU".
2. Destiny Islands, `distart=1 frames=12000 renderer=native fps=1 wide=1`: the same two pairs (frames 4,500-5,000
   are the stretch below the cap).
3. `upstamp=2 pendunder=2` once on the Traverse Town route: "left out compared with their kept words ... differed",
   "with the same id and other bytes", the `pendsame` line's "compared with the target ... differed" and the
   `pendunder` line's "held bits ... differed" and "marker pixel left" must all be 0 (slow by design).
Expectation, not a measurement (PR #93's estimate for the compare was wrong, so this is stated with its basis
only): its Vita runs priced a block at 4.1-4.2 us whether written or compared, 62,300 blocks a First District
window in 259 ms. With ~73 % of them now two 16-byte reads, the flushes there should fall by roughly 150-180 ms
a window of a GPU thread at ~1,500 ms.


## `pendsame` and `pendunder` by contents (PR #93)

Kept out of `docs/native-plan.md`, which is at the repository's 512 KiB limit for one file
(`tools/check_no_assets.sh`). 2026-11-15, `feat/target-uploads`, VPK 0.6.70-0.6.77; config.txt `pendsame=`,
`pendunder=`; host `KH1_HOST_PENDSAME`, `KH1_HOST_PENDUNDER`, `KH1_HOST_PENDLAZY`.

**Measured on the Vita (2026-11-15, VPK 0.6.76 = this branch with main through #91; `build/hw/pr93-*` in the main
checkout; nine runs through `tools/vita/hw_run.sh`, the owner's config plus `renderer=native fps=1 wide=1
skipscenes=0`). Both changes are correct on the hardware and make it slower, so both are now off by default
(`pendsame=0`, `pendunder=0`; `=1` turns each on).**

Means of the watchdog's 2 s windows lying wholly inside a stretch (the method gives PR #90's 0.6.0 figures 25.1 /
24.0 / 18.7 from its logs). Two runs each, alternating; ms are of a 2 s window:

| Traverse Town | First District (4,450-5,700) | pause menu (5,745-6,095) | busier view (6,560-6,950) | 3,000-7,000 |
| --- | --- | --- | --- | --- |
| pictures/s, both on | 25.0 / 25.0 | 24.0 / 24.0 | 18.2 / 18.1 | 24.1 / 24.0 |
| pictures/s, `pendsame=0 pendunder=0` | **25.7 / 25.7** | 24.0 / 24.0 | **18.8 / 18.7** | 24.5 / 24.5 |
| pictures/s, `pendunder=0` alone (one run) | 25.0 | 24.0 | 18.3 | 24.1 |
| GPU thread ms, on | 1,549 / 1,545 | 450 / 449 | 1,757 / 1,756 | 1,314 / 1,311 |
| GPU thread ms, off | 1,506 / 1,507 | 448 / 450 | 1,707 / 1,722 | 1,274 / 1,273 |
| submit ms, on | 1,186 / 1,191 | 1,684 / 1,682 | 1,030 / 1,025 | 1,172 / 1,173 |
| submit ms, off | 1,147 / 1,141 | 1,681 / 1,682 | 988 / 980 | 1,115 / 1,116 |
| CPU's target-upload ms, on | 259 / 260 | 0 | 256 / 262 | 202 / 204 |
| CPU's target-upload ms, off | 257 / 256 | 0 | 230 / 229 | 179 / 179 |
| slot-capture blocks written, on | 8,568 / 8,584 | 0 | 7,154 / 7,105 | 5,232 / 5,222 |
| slot-capture blocks written, off | 52,919 / 52,989 | 0 | 38,894 / 38,358 | 36,236 / 36,177 |
| off-screen blocks written, on / off | 3,741 / 7,510 | 0 | 7,396 / 13,348 | 3,347 / 6,230 |

- **On is 0.7 pictures/s slower in the First District and 0.5-0.6 in the busier view, in both pairs** (runs repeat
  to 0.1, so this is real, not noise); 0.4-0.5 over frames 3,000-7,000. The pause menu and the save's room (29.6 on,
  29.6 / 29.7 off) do not change: within noise. Against PR #90's 0.6.0 baseline (25.1 / 24.0 / 18.7) the off runs
  of this build read 25.7 / 24.0 / 18.8, the on runs 25.0 / 24.0 / 18.2.
- **Why.** The blocks are left out as counted on Vita3K (the capture writes a sixth of its blocks), but a block left
  out costs what a written one did. One First District window: off, 62,328 blocks flushed in 259 ms (4.2 us a
  block); on, 11,962 written and 47,771 not written in 247 ms (4.1 us a block looked at). The test reads the block
  from the frame copy (0.9-1.2 us) and compares it with the kept words, where the write converted and stored it
  (2.0-2.5 us), and the two come out the same a block (where the compare's time goes was not split further). On
  top come the kept copy's own store for each block written, the draws' forgetting and
  `pendunder`'s look at each scene: the GPU thread does 40-50 ms more a window, not less. The estimate below
  (45-70 ms saved) was wrong: it priced a block left out at nothing.
- **`pendunder` adds nothing to `pendsame` in time**: with it off the capture writes 29,264 blocks a window
  where both on write 8,568, at the same 25.0 pictures/s and the same GPU thread (1,545 ms).
- **`subtime=1`, defaults (on), First District**: "begin: target uploads" 367 ms a window (359 scenes), "target
  upload: block list" 27 ms, frame-start wait 277 ms. PR #90's 0.6.0 table has the same step at 240 ms with the
  cuts absent, so the step grew under `subtime`'s own timing as well.
- **Destiny Islands** (`distart=1 frames=9000`, frames 6,000-9,000, one pair): 30.0 pictures/s both ways (the cap);
  GPU thread 1,327 ms on against 1,287 off, the CPU's target uploads 226 ms against 162, capture blocks written
  3,963 against 46,144. The same loss, hidden by the cap.
- **Check modes, `pendsame=2 pendunder=2`, Traverse Town** (the run is slow by design: 12.6 pictures/s): **793,012
  kept blocks compared with the target's pixels, 0 differed; 869,568 blocks' held bits compared, 0 differed;
  869,568 marked blocks read after their scene, 0 with a marker pixel left; 0 written after all.** This is the
  check Vita3K could not make (it does not show a draw in a target's memory): both changes are exact on the
  hardware.
- Every run: `frames: stop` reached, the owner's files restored after the batch (config.txt 147 bytes).
- **What it leaves.** The uploads are still 257 ms a window of the GPU thread in the First District. A cut has to
  avoid reading the block at all: know from the GS side that a block's words did not change since the target last
  got them (a stamp per block set by the GS ops that write it), which `pendstamp` tried at the wrong place (below).
  Not done here: done as `upstamp=`, the section above.

The rest of this file is the work as written before the Vita runs; its estimate and its "default 1" are superseded
by the above.

Continues the two sections on the submit. **No run on the Vita in this round** (another session owns it): times are
read from the Vita logs of PR #81 / #84 (0.5.21, `subtime=1`) and main's 0.5.0 run (build/hw/main-0.5.0-tt), counts
and pictures are from Vita3K, and the checks that need a target's real pixels are from the host's software
rasteriser. The Vita A/B this needs is listed at the end. Scratch: the worktree's build/tu/ (out of Git): `run.sh` /
`run_ng.sh` (one Vita3K run, with / without `goto=3,0,0`), `agg3.py LOG LO HI` (the new lines per picture),
`hrun.sh` (one host run), `cmp.py`.

**What is left of the uploads into targets after `pendskip`, `pendlazy` and `pendmemo`, ranked** (Traverse Town,
`tt_vita.txt`; Vita ms of a 2 s window from PR #84's step table, First District / busier view; counts a picture from
Vita3K, 0.6.70, frames 4,450-5,700 / 6,560-6,950):

| | Vita ms a window (0.5.21) | a picture (Vita3K) | why it happens | what was done |
|---|---|---|---|---|
| 1. block writes (`pend_write`), all at a scene's begin for its own target since `pendlazy` | 215 / 183 as frame-start flush + scene begin; ~180 / ~150 with `pendlazy` (PR #81: -36) | 894 / 903 blocks: slot capture 767 / 774, off-screen 127 / 129 | below | `pendsame`, `pendunder`: 225 / 130 left |
| 2. block lists (`pend_add`) | 92 / 140 before `pendmemo` (the lists now replayed; not measured on the Vita since) | 69 / 73 uploads, 3,160 / 3,682 blocks pended (256 more outside the target) | every upload into a target's pages pends its blocks | left: a replayed block is five stores |
| 3. frame-start flush | 122 / 108 before `pendlazy` | 0 blocks (`pendlazy` moved them into row 1) | | nothing left |
| (the CLUT readback's walk) | 120 / 112 before `pendskip` | 843 / 517 flushes a window return at once | | nothing left |

Where the writes are asked for, a picture: scene begin for its own target 894 / 903; scene begin for a target it
samples, a texture bind inside a scene, a CLUT readback, the frame's start, blits and the present: 0. In the pause
menu (5,745-6,095) 36 uploads a picture pend 2,452 blocks and **none is written** (nothing draws into or samples
those targets while the menu is up; its shrunk field is the one 256 x 192 upload PR #84 found).

**Why the uploads happen** (`fdump=5000`, one field frame: 67 uploads):
- *Slot capture (0x3600, 256 x 192), 35 uploads a picture.* The game's texture stream: each object's texture is
  loaded at the slot's origin just before its draws (128 x 128: 9, 128 x 64: 7, 64 x 64: 9, 16 x 16 CLUTs: 3, one
  256 x 256, one 256 x 192, ...). None is meant for the target: the texture cache reads them from GS memory. The
  slot's pages are also where each shadow's sprite is drawn (the capture), so the port owes the target those words.
- *Off-screen buffer (0x3A00, 256 x 256), 35 uploads a picture.* CLUTs (16 x 16: 30 in the frame; 48 x 48: 2;
  192 x 64: 1) staged in the pages the shadow casters are drawn into.
- Avoided, merged, smaller, deferred, drawn direct: *deferred* they already are (`pendlazy`); *merged* they are too
  (a block pended by five uploads is written once); *drawing the source directly* does not apply (no draw wants
  them in the target); *smaller* and *avoided* are the two changes below, at the grain of a GS block (8 x 8
  pixels).

**The fact both changes rest on.** A pending block is written with the words the frame copy of GS memory holds,
the frame's last state, whatever point of the frame its upload came at (the GPU thread never sees GS memory as it
was mid-frame). So the same block is written with the same 64 words each time it is pending in a frame, and with
the words of the picture before whenever the same texture was the last through the slot.

**New: `pendsame`** (default 1; 0 = as before; 2 = with its check; 3 = the check with the draws' forgetting left
out). Per target and block the backend keeps the words last written whole (8 KiB a page of the target, allocated
when first written) and whether the target's pixels still are those words. A pending whole block whose words
compare equal is not written. A block is forgotten where a draw could have changed it: every block the draw's
scissor rectangle touches (vitaGL's scissor is exact: the mask bit, not the tile-grained region clip alone); a blit
into the target or a target made again forgets all; a partly written block is forgotten. The GPU's own copy of
pending blocks (`pendgpu`) leaves the same blocks out, and a flush whose every block is held makes no copy scene
and no wait. Vita3K, a picture: **284 / 288 blocks not written (capture 222 / 224, off-screen 62 / 64), 609 / 615
written**: every block written is then drawn over (forgotten 610 / 615), the ones under the shadow's sprite.

**New: `pendunder`** (default 1; 0 = off; 2 = with its check). The capture's sprite (128 x 128 or 196 x 162 of the
256 x 192, scissored to that) is drawn with FBMSK 0x00000001 through the frame read (fetch 2): it keeps red's
lowest bit of the target and replaces every other bit. A held block that a draw with kept bits M goes over is no
longer forgotten but held *under M*: its pixels still are its words in the bits M (a draw that keeps nothing, or
not all of M, forgets it). A pending block held under M, with the same words, is not written when the scene about
to begin on its target starts with a draw that
(a) covers every pixel of the block: six vertices that are two triangles making a rectangle (each has three of its
corners, the two lack opposite ones), the block inside it by a pixel or more and inside the scissor rectangle; no
depth buffer, no stencil, no blend, no alpha test or discard, the whole colour mask, depth within 0 .. 1, target
scale 1;
(b) keeps no bit outside M;
(c) has nothing read the target between the scene's begin and the draw (only programs, uniforms, the region,
texture uploads and textures other than the target itself).
With the write the pixel becomes the word and then (sprite & ~M) | (word & M); without it, it becomes
(sprite & ~M) | (pixel & M), and the pixel's bits M are the word's: the same. If that first draw is not made after
all (one of the backend's skipped draws) the blocks left out are written at that point (`paid` on the log line: 0
in every run). Vita3K, a picture: **385 / 480 more blocks not written; 225 / 130 written** (capture 161 / 66: the
ring of blocks on the sprite's edge and a texture's first time; off-screen 64 / 64).

| a picture (Vita3K) | First District | busier view |
|---|---|---|
| blocks written, 0.6.0's defaults | 894 | 903 |
| with `pendsame` | 609 | 615 |
| with `pendsame` and `pendunder` | 225 (-75 %) | 130 (-86 %) |

**Estimate of the Vita time saved, and its basis.** Main's 0.5.0 Vita log in Traverse Town samples the write of a
whole block: 1.3 us reading it from the frame copy, 2.4 us converting and storing it into GPU memory, 3.3-3.5 us
a block over the whole flush. PR #84's windows have 43.9 / 30.2 pictures, so 39.2 K / 27.3 K blocks were written a
window (PR #81 counted 39 K) and 29.4 K / 23.3 K of them are now kept. A kept block still costs a compare of its
256 bytes with the kept words (the read from the frame copy stays, a second read of cached memory is added), so
what a kept block saves lies between the store alone less the compare (~1.5 us) and the store (2.4 us): **about
45-70 ms a window in the First District, 35-55 ms in the busier view**, of a submit of ~1,000 ms there and of the
~180 / ~150 ms these writes cost. Each block still written pays one 256-byte copy more (9.9 K / 3.9 K a window,
~3 ms). Where the GPU thread is the limit (the busier view: ~60 of 62 ms a picture) that is 2-3 % of the picture
time. Not measured: this is arithmetic on an older build's sample, and the frame copy's reads have changed since
(kept blocks copied when read, notes); the Vita A/B below is what settles it.

**Tried and removed: a compare once a GPU frame** (0.6.72, `pendstamp`: a block compared with the frame copy
earlier in the same GPU frame taken as the same without a second compare). Vita3K: **0 blocks** in either stretch
took it: a block is pending at most once in a GPU frame here. Not in the tree.

**Looked at and left.**
- *The off-screen buffer's 64 blocks a picture*: CLUTs under the shadow casters, which are drawn with the same
  FBMSK (they are held under it) but as native meshes with a depth buffer: no covering draw to prove.
- *The capture's edge ring*: the blocks the sprite's rectangle covers only in part (a 128 x 128 sprite at
  (64, 64): 60 of its 256 blocks; more for 196 x 162, whose rectangle starts at pixel 30). Skipping them needs
  the write of only the uncovered pixels: a partial write, the slow path.
- *The pended blocks' bookkeeping* (3,160 / 3,682 `pend_block` calls a picture, replayed from `pendmemo`'s
  lists): not timed on the Vita since `pendmemo`; `subtime=1`'s "target upload: block list" step in the A/B below
  says whether it is worth a per-upload shortcut.

**Evidence, and what it does not cover.**
- *Vita3K cannot see a draw in a target's memory.* The read-back checks (`pendsame=2`: every kept block's pixels
  against its words; `pendunder=2`: the kept bits, then a marker in the other bits that the covering draw must
  replace) read the target's memory, and in Vita3K a target the GPU drew into does not come back to guest memory:
  `pendsame=3` (no forgetting at all, which must leave stale blocks) reported 0 of 1,196,249 kept blocks different, and
  `pendunder=2` found its marker still in every one of 669,908 blocks after their scene. So in Vita3K those two
  counts say nothing about draws (0 of 538,948 and 0 of 669,908 kept blocks differed in the bits compared, which
  only shows the CPU's own writes are consistent). **On the Vita the target's memory is the GPU's surface, and
  the same check modes are real there** (run 4 below).
- *Vita3K pictures* (what it does show: the picture the GPU makes from CPU writes and draws together). Window
  captures inside `hold=4600,5200,5760,6400,6900`, defaults against `pendsame=0 pendunder=0`, compared pixel by pixel (the fps
  counter left out), between runs whose room jump landed on the same frame (it lands on 2,836 to 2,844 from run
  to run, as PR #84 found). **First District: 0 pixels differ at all five holds (the field with its shadow passes,
  and the pause menu at 5,760)**, with 0.6.73 (the clean build of this tree; jump at 2,837: one default run against
  two off runs) and with 0.6.71 (the same vitagl.c; jump at 2,836); 0.6.73's second default run jumped at 2,836
  and equals 0.6.71's default and off runs of that frame at 5,760 and 6,400. **The save's own room (no `goto`;
  End of the World, 0.6.71): 0 pixels at all five.** Every run: `7000 frames: stop`, 0 skipped draws, `pendunder`
  paid 0.
- *After main was merged in (#80, #88, #90; VPK 0.6.74, vitaGL `8284ffd`)* both were run again. Vita3K: the default
  run and a `pendsame=0 pendunder=0` run with the same jump frame (2,837) differ by 0 pixels at all five holds; seven
  runs, each `7000 frames: stop`. Host, a full rebuild: Traverse Town 74 hash lines and Destiny Islands 60, identical
  on and off (444,524 / 214,632 blocks kept, 303,884 / 415,968 kept under a covering draw, 0 paid).
- *The host's software rasteriser* (tests/host/gxm_mock.c under host/vita/gxm.c, where a target's memory is what
  the draws left). gxm.c carries the same two changes (`KH1_HOST_PENDSAME`, `KH1_HOST_PENDUNDER`), and for these
  runs `pendlazy` as vitagl.c has it (`KH1_HOST_PENDLAZY=1`: no frame-start flush, and a scene's begin writes only
  its own targets' blocks; default 0, gxm.c as it was), without which no block is still pending at a capture's
  begin. Routes: Traverse Town's First District (`tt2_en.txt`, `KH1_HOST_GOTO=3,0,0`, 5,600 frames) and Destiny
  Islands (`shop_en.txt`, `KH1_HOST_GOTO=1,3,10`, world 1 room 3, 4,600 frames), `KH1_HOST_VITALIKE=1`, a picture
  every 151st frame from 3,000 (`KH1_HOST_GXM_HASH=1`: the display and the 3D target hashed).
  - *Pictures on and off* (`KH1_HOST_PENDSAME=2` with `pendunder` on, against `KH1_HOST_PENDSAME=0
    KH1_HOST_PENDUNDER=0`): **Traverse Town 18 pictures (frames 3,019-5,586), Destiny Islands 11 (3,019-4,529):
    every display and 3D target hash identical** (half of them are a 30 fps room's repeat frames, whose hash is
    the targets as the frame before left them). In the "on" runs 444,524 / 214,632 blocks were kept by `pendsame`
    and 303,884 / 415,968 under a covering draw; the check compared **748,408 / 630,600 kept blocks with their
    target's pixels (in the bits held): 0 differed**; 0 paid.
  - *The covering draw* (`KH1_HOST_PENDUNDER=2` with every frame rasterised over a stretch: the marker): over
    frames 3,985-4,000 of Traverse Town and 3,485-3,500 of Destiny Islands **1,372 / 3,360 blocks were marked and
    read after their scene: 0 with a marker pixel left**; two longer stretches (4,000-4,030, 3,600-3,630) printed
    no failure either (their counts fall after the last counter line).
  - An earlier pair with gxm.c's own flush order (every pending block at a scene's begin, so only `pendsame` is
    reached): 5 and 4 pictures identical, 110,394 / 95,640 kept blocks compared, 0 differed.
- Not covered: fights with particle textures streamed through the slot (the Dive's put path, `pendgpu`'s copy
  scene: the code path is the same test, exercised in Vita3K only when a target's scene is still in flight), the
  other worlds, and anything on the real GPU.

**The Vita runs this needs** (VPK 0.6.73 is this branch; each pair alternating, twice):
1. Traverse Town, `tt_vita.txt`, `frames=7000 renderer=native fps=1 wide=1`: defaults against `pendsame=0
   pendunder=0`. Read the GPU thread's ms, the submit's ms and pictures/s in the First District (4,450-5,700) and
   the busier view (6,560-6,950), and the "uploads into targets written by the CPU" line (ms and blocks).
2. The same pair once with `subtime=1` (the "begin: target uploads" and "target upload: block list" steps).
3. One switch at a time: `pendunder=0` against the defaults (what `pendsame` alone gives).
4. **`pendsame=2 pendunder=2` once on the same route**: the `pendsame` line's "kept blocks compared ... differed"
   and the `pendunder` line's "held bits ... differed" and "marker pixel left" must all be 0 (the marker run draws
   garbage if the covering test is wrong, so it is its own picture check; it waits for the GPU at every kept
   block, so its speed says nothing).
5. Destiny Islands, `distart=1 frames=12000`, frames 6,000 on: defaults against `pendsame=0 pendunder=0`.
6. By eye with the defaults: shadows under the party in the First District and on the beach, a fight with magic,
   the pause menu opened and closed.

## pendid: a held block known by its source's identity, with no read (2026-11-15, port branch `feat/precomputed-draws`, VPK 0.0.153, config `pendid=`)

**Superseded (2026-11-16):** main's upstamp (above, PR 101) is the same cut, made at the same time on another branch,
with host tests (gsfast_test id) and Vita checks; it is kept and `pendid` was dropped when this branch took main in. The
section stays for its Vita measurements: at the Destiny Islands horizon the cut took uploads into targets 207 -> 150 ms a
2 s window and the pictures 35 -> 37 (17.5 -> 18.5 a second), every held block covered by an id, 0 differed.

The cut the section above names ("know from the GS side that a block's words did not change ... without reading
it"). At the horizon (0.0.152, `pendsame=0`) the CPU's target uploads are `begin: target uploads` 209 ms + block lists
27 ms a window (slot capture 35,842 blocks, off-screen 5,236), ~12 % of the graphics thread.

- **gsmem.c:** each frame-copy note (`snapsrc`: a block whose bytes wait in a source, renderer B's model data by
  `texsrc`) gets an identity, `snp_key[b]`: the source address, row and format with the binding's sample and tag (a
  model loaded again at the same address is bound again with another sample). It survives a reader decoding the note
  (the copy's words are then the source's) and goes when the page is copied from GS memory again.
  `kh1_gsmem_snap_src_key(b)`, 0 for a block whose words are the copy's own. Every format, not only CT32 (renderer B's
  textures are mostly T8 / T4, which `pendsrc`'s `kh1_gsmem_snap_src32` does not give).
- **vitagl.c (`pendid=1`, with `pendsame=1`):** `ps_store` keeps a written block's identity (`ps_kp`) instead of its
  256 bytes (`ps_ok | 16`), and `ps_test` holds such a block when the copy's block has the same identity: no frame-copy
  read, no decode, no compare. A block with no identity keeps its words as before. `pendid=2` is the check: the words
  kept and compared as before, every matching identity counted (`pendid_bad`: it said the same, the words differed).
- Log: `pendid=N: written kept by identity, held by it, identity moved; check mode: matched compared, differed; the same
  words with no identity`.

Vita runs: first the check (`pendsame=1 pendunder=1 pendid=2`), then the A/B against 0.0.152's `pendsame=0`.

**0.0.153 at the horizon, the check (`pendsame=1 pendunder=1 pendid=2`):** exact: **42,237 identities that matched
compared with the words, 0 differed** (the picture right, the user). But they cover too little: a window holds ~31,700
blocks (pendsame 14,867, slot capture 12,320 / off-screen 2,547; pendunder 16,800) and only **~1,500 a window have an
identity**; **30,170 a window are the same words with none**. Their words are GS memory's own: the source blocks
were stored into GS memory before the take (a reader, the texture cache, read them), or came from uploads not bound to
a source (texsrc binds 1,238 uploads a window). As it is, pendid saves ~5 % of the compares: not worth turning on.

**What would cover them:** gsmem.c already keeps a version a block (`blk_ver`, set by `STORED` with every store of
whole words); an unchanged upload taken by its sample stores nothing and leaves it. The frame copy could keep each
copied block's version, and the identity of a block with no source be its version: the same version, the same words.
The pixel-level stores (`TOUCHED` alone: lines 276-367, 754) would have to bump the block's version too. Not done.

**pendid, second step (0.0.154): the copied block's content version.** gsmem.c's `blk_ver` already is a content
version: a store that changes bytes takes `ver_now` (`STORED`, `st32_was`, the band uploads, local copies, kept and
source blocks), one that puts the same bytes back keeps it. The frame copy now keeps each copied page's 32 versions
(`snap_bv`) and moves `ver_now` on at each take, so any store after the copy leaves a newer version.
`kh1_gsmem_snap_src_key` answers a source note's key as before, else the copied version's: the same key, the same
words. The Vita check again (`pendsame=1 pendunder=1 pendid=2`): the matched identities should now be most of the held
blocks, 0 differing; then the speed A/B with `pendid=1` against `pendsame=0`.

**0.0.154, the check:** exact again (217,103 identities compared with the words so far, **0 differed**), but only
~4,000 a window matched, ~26,000 the same words with none. The slot's blocks pass several textures a frame (A, B, ...)
and end it on the same bytes as the frame before, so their version moves each frame. **0.0.155:** the copy also keeps
each block's content hash where gsmem.c has it (`blk_h0 / blk_h1` while `blk_hok`: the whole-block uploads hash as
they store; any store that changes a byte clears it), and the identity is the source note's key, else the content
hash, else the version.

**0.0.155, the check:** **~31,300 identities matched a window (951,237 so far), 0 differed; 0 the same words with no
identity**: every block pendsame / pendunder hold is now known by its identity. Next the speed run (`pendid=1`).

**0.0.155, the speed run at the horizon (`pendsame=1 pendunder=1 pendid=1`, `subtime=1`) against 0.0.152
(`pendsame=0`), the last windows of each:**

| | 0.0.152 | 0.0.155 pendid=1 |
| --- | --- | --- |
| pictures a 2 s window | 35 (17.5 a second) | **37 (18.5 a second)** |
| `begin: target uploads` | 207 ms (578 scenes) | **150 ms** (610) |
| `target upload: block list` | 27 ms | 24 ms |
| submit a frame | 31.8 ms | 29.5 ms |
| threads: game / gs worker / gpu | 1,741 / 976 / 1,961 ms | 1,790 / 1,091 / 1,959 ms |

pendid: ~10,000 blocks a window written (their identity kept), ~33,000 held by identity with no read, 0 whose identity
moved. **+1 picture a second**, the picture right (the check run before it: 0 differed). Less than the 150 ms
estimated: what is left (~150 ms for ~43,000 blocks looked at) is the written blocks (~10,000) and the per-block
bookkeeping of the held ones; not split further yet.

**Defaults:** main's (upstamp=1, pendunder=1, pendsame=0); `pendid` is not in the tree.
