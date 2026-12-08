# natfar without the VU model's set-up (`rafar=1`, natra-far, 2026-12-07)

Part of the renderer A track (docs/native-renderer-a.md). Kept in its own file so the four natra patches of
2026-12-07 merge without touching each other's sections.

## What it was (0.0.245's table: "far meshes / P2 objects (natfar, 292 blocks) 38 ms, of it the VU1 model 10")

A far mesh / P2 object send is renderer A's 6-tag chain: REF program (an MPG), REF 9 qw and REF 42 qw (VU qw 0-47,
MSCAL 0, BASE, OFFSET), REF 2 qw (the header: the GIF tag at TOPS and an MSCNT), the block (512 qw or more in the map
file) and END. Since raset=4 (#316, docs/dma-vif-native.md "Step 4, ninth") `dmawalk.c ra_send` wrote that set-up into
the VU model at the send (`ra_write`: the MPG into micro memory, the 48 qwords into VU memory, the set-up's MSCAL 0 and
the header's MSCNT run as C, BASE / OFFSET, the GIF tag at TOPS), then natfar (`natmap.c kh1_natfar_block`) drew the
block from natmap's room.

natfar's draws did not read that state: P4's matrix, colour scale and F come from `vu1.c kh1_vu1_ra_set` (the game's
qw 0-15), P2's from C2's slot (`kh1_vu1_grid_game` with `kh1_vu1_map_lazy`: P, W, the colour scale qw 6, the fog's A / B
qw 4.w / 5.w). The write was only there for whatever might read the VU after.

## The change (`rafar=1`, the default; config `rafar=`, host `KH1_HOST_RAFAR`)

`host/null/rafar.c`, `host/include/platform/rafar.h`; the hook in `dmawalk.c ra_send`. With raset=4, a 6-tag send of
P2 or P4 whose set-up would be written is not written at all: no MPG, no VU memory, no set-up program run, no VIF1
register write for it. What stays:
- its PATH1 marks (the set-up's MSCAL, the header's MSCNT), put where they were: the GS worker's order is what the
  digests see (the same lesson as natmapcall=2's hunt, docs/dma-vif-native.md);
- `kh1_vu1_ra_set` (the draws' state from the game's data) and natfar's draw, as before;
- when natfar refuses the block, the set-up is written then (`ra_write`; nothing touched VIF1 / VU1 since the send)
  and the block walked as before (counted: "written for a refused block").

Set-ups with no block (5 tags: the shadows' P1 set-ups, set-up-only sends) are untouched here.

`rafar=0` is raset=4's path. `rafar=2` is the check mode: raset=4's path, and after each such set-up is written, VU1's
registers are compared with the state the draws take from the game's data, field by field (`kh1_rafar_check`, through
`kh1_vu1_ra_check` and `kh1_vu1_c1_regs`): P4 the matrix (nd0_mat from vf1-4 / vf13-16), the colour scale vf31, F = I's
low byte; P2 the matrix, the colour scale vf27, the fog's A / B (vf12.w, vf31.w). Differences are counted with their
fields' bits.

## Host (the island route, `di_jump.txt`, 7,000 frames, a GS digest every 50 frames, `KH1_HOST_CLOCK=1`)

| | rafar=0 | rafar=1 | rafar=2 (check) |
| --- | --- | --- | --- |
| far / P2 object sends | 4,732 | 4,732 | 4,732 |
| set-ups left out of VU1 | 0 | **4,732** (P2 933) | 0 |
| written for a refused block | 0 | 0 | 0 |
| check: compared / differ | - | - | 4,732 (P2 933) / **0** |
| the far mesh shape's sends: ms (VU1 ms in it) | 1,068 (310) | **539 (0)** | 1,325 (250) |
| `gsq digest` lines identical to rafar=0 | 140 | **140 / 140** | **140 / 140** |

natfar's counts are the same in all three (4,734 drawn, 934 P2; 23,193 batches; 28,065 DIRECTs; 0 refused).
`tests/port_selftest.sh`: PASS. dmawalk.c's calls into rafar.c are weak, so the unit tests that link dmawalk.c
without rafar.c (dmawalk_test, gsmem_test, ...) build unchanged, with rafar off.

## On the Vita

The watchdog prints after the `raset=` line:

    kh1-vita: rafar=1: far / P2 object sends N; set-ups left out of VU1 N (P2 N), written for a refused block N; check: compared N (P2 N), differ N (fields X)

and the `other VIF1 by shape` line's "far mesh" entry (ms / VU1 ms) is the cost to compare with 0.0.262 (expected: its
VU1 ms ~0, about half its ms, from the host's ratio). `rafar=2` for a console check (differ 0 expected), `rafar=0` the
old path.

## Left (not done here)

- **The blocks' textures.** The far blocks' DIRECTs (inline IMAGE uploads: ~244 MB over the host route, 28,065
  DIRECTs) still go to the GS worker by reference (p2ref) and through the GS memory model (`w_qwords_p2ref` ->
  `gsimage.c` / `gsmem.c`, texsrc's source binding). Taking them to the texture cache without the GS model needs
  GS memory itself to stay exact (all of GS memory is in the digest): an upload may be left out only when the
  destination's pages hold the same bytes from the same block's last upload with nothing written there since — a
  page-stamp test in `gsmem.c` that does not exist yet for IMAGE destinations. Not built: no worker-side measure of
  these DIRECTs' cost exists yet (0.0.245's table: "not split"); a `gsops` split of `w_qwords_p2ref` by sender on the
  Vita is the first step.
- natfar's hand-over still goes through vu1.c's payload builder (`kh1_vu1_far_draw` / `kh1_vu1_map23_draw`: the
  payload into nd_out / nd_give, with the MSCNTs' TOPS swaps and the idle PC kept in the VU model's registers). No
  VU program runs there; the swaps keep VIF1's double buffer as the PS2 leaves it for the sends after.

## natfar's textures on the GS worker (natra-far2, 2026-12-08: measured, not taken further)

The ask: natfar's inline IMAGE uploads from the game's data to the Vita's texture cache with no GS memory model,
where that is exact. What the uploads are and what they cost first.

**What they are.** Every renderer A object block (natfar's P2 objects and far meshes, and the walked objects of the same
draw list) uploads its texture and its CLUT into one shared slot (host `KH1_HOST_IMGLOG=1`, the island: T8 / T4 at bp
0x3600 bw 2-4, 64 x 128 to 256 x 256; the 16 x 16 CT32 CLUT at 0x3700 / 0x3a00; the far meshes' own at 0x3d7c / 0x3dfc),
then draws with it; the next object uploads over it. The p2ref path hands the pixels to the worker by reference and
texsrc (stage 4) already **binds** each whole upload to its source in the map file: no byte goes into GS memory until
something reads the blocks (a CLUT load, the frame copy, a decode), and the texture cache answers by the source's key.
What the GS memory model still does for them is the binding: each block's owner, version, page stamp (`gsmem.c
sb_bind`), and for the draw the stamp scan, `sb_valid` and the cache's source-key index.

**Why the binding stays.** Each upload is read right after it by its own draw (the texture lookup and, through TEX0's
CLD, the CLUT load), and the slot's last content is read by whoever comes next (other senders' partial uploads over
it, the frame copy, the digest's GS memory). An upload could be left out of GS memory only if it were overwritten whole
before any read; with a draw after every DIRECT none is. The only exact form left is to owe the slot: the draw's
lookup answered from the plan's source with no binding, and the binding made only when another reader comes, or not
at all when a later upload covers it whole. On the island's log 667 of the slot's 3,163 uploads (21 %, 10 % of its
qwords) are covered whole by the next upload to the slot, and that is before counting the other senders' ops in
between, which would make the owed slot settle. Every reader of GS memory (gsmem.c's reads, stores, CLUT loads, page
marks, the frame copy, pipes.c's lookup and its stamp memo) would have to settle it first.

**The cost (natra-far2's counts).** dmawalk.c tags natfar's own `w_qwords_p2ref` ops (`nf_direct_cb`) and the worker
counts their IMAGE pieces in `img_piece` (`kh1_rafar_img`, rafar.c). Host island route, 7,000 frames: 11,226 pieces,
243 MB, **all bound to their source** (none stored), **143 ms of the worker's 16,883 ms** (0.85 %; all image pieces
216 ms). On the Vita (0.0.263, Deep Jungle, the 60 windows with 150 or more far sends): the worker busy ~650 ms a
window, texsrc's binds (every sender) ~38 ms, natfar's ~360 uploads (texture and CLUT a send) about a third of them by
count, ~13 ms; its ~250 draws' lookups a few ms of the ~90 ms of lookups.

So the most an owed slot could save is ~20 % of ~13 ms a window on the worker, for a change in every reader of GS
memory. Not built. The rafar line now prints natfar's worker share, so the Vita says how much is there:

    kh1-vita: rafar=1: ...; textures on the gs worker: N IMAGE pieces (N KiB), N bound to their source, N ms

(the ms is img_piece's 1-in-8 sample, x8). If a room shows a large share there, the owed slot above is the design; the
lookups (`texture lookups' parts`: the cache's get ~40-70 ms a window, the palette and ops the rest) are the larger
texture cost on the worker, and most of them are not natfar's.

Host checks: the island route's 140 digests identical to 0.0.263's (rafar=1); `tests/port_selftest.sh` PASS.
