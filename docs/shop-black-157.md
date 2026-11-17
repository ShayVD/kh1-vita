# The Accessory Shop's black walls (issue #157)

Date: 2026-11-17. Build seen: 0.0.169 (main 8131f447, vitaGL 0ea872a). Fix: 0.0.1574 (checked on the Vita).

## What the owner saw

In Traverse Town's Accessory Shop (world 3, room 10, map `tw00_07`), loaded from save 07 on the Vita's card, the map
draws pure black. That covers the back walls, the area behind and under the counter, and the floor's far side.
Characters, the Moogle, the fire and the map's translucent layer (P3) draw normally.

## Bisect

Route: `tests/host/pads/shop_still_vita.txt`. It loads save 07 (six DOWNs on the load list) and stands still in the
shop. Pictures were taken with `shot=` near frame 3,800 on the Vita, and as window captures in Vita3K.

| Run (0.0.169) | Vita | Vita3K |
| --- | --- | --- |
| defaults | black | black |
| `natmap=0` | right | right |
| `natmap=1` (shadow only) | right | |
| `natmap=2` (P0 native, P2 / P3 walked) | black | |
| `regmap=0`, `regtile=0`, `fragcut=0`, `natobj=0` | black | |
| `natmapc2=0`, `natjc=0` | black | |
| `natp0near=7` (near-plane cells walked) | | black |
| `natvbixm=0` (no CPU copy of the arena's indices) | | **right** |
| `natvbixm=2` (the copy, check mode) | | black |
| save 06 (Agrabah), then `goto=3,10,51` into the shop | | **right** |
| save 07, then `goto=3,0,0` (First District) | | right |

Diagnostic builds 0.0.1571 and 0.0.1572 (`natmapdbg=`, not merged) ruled out the rest:
- Leaving natmap's P0 draws out gives the same black picture. So the draws are lost, not drawn black.
- Drawing in the chain's order, or with no back-face cull, changes nothing.
- natmap's first laid-out vertices, F and matrix match the walk's natvbmap entries.
- `natvbcheck=1` finds no index outside its vertices and no bad matrix.

The fault does not depend on the room's data. It appears only when the shop is the first room the native map lays out
after the game starts, as it is when the save loads straight into it.

## Cause

`kh1_natvb_ixm` is a cached CPU copy of the natvb arena's index bytes (natvbixm, 0.0.54). The GPU thread's joins
(`cmdbuf.c` vb_widen) read the indices from it. natjc then keeps the joined lists across frames.

The copy was made only by natvb's first `kh1_natvb_reset`. natmap (`gpu_cell`, the room at the arena's top) and natobj
(its meshes, below that) copy their indices into it only `if (kh1_natvb_ixm)`.

In the first room after a load, natmap laid out every P0 cell before the reset that made the copy. Those cells'
indices were therefore never written into it. Every joined P0 draw took its indices from bytes no one wrote, and the
whole room's unfogged map drew nothing. The clear colour (black) showed through.

From any later room the copy already exists, so the shop draws right when entered through a door or a `goto`. P3 is
not joined that way, which is why the translucent layer and the fire still showed.

## Fix

`natdraw.c kh1_natvb_mirror_ready` makes the copy when it is on and not made yet. `kh1_natvb_reset` and every writer
call it: natmap's `gpu_cell` and natobj's mesh build, before they write their indices. The arena's size does not
change, so the copy is made once and later resets keep it. `natvbixm=0` still turns the copy off.

Test: `natdraw_test`'s `mirror` checks. The copy is made on request before the first reset, that reset keeps it and
its bytes, and `natvbixm=0` makes none.

## Checks

- Vita3K, 0.0.1574, the same route with default settings: the shop draws with its textures. It matches the Vita's
  `natmap=0` picture of 0.0.169.
- `tests/port_selftest.sh` in the kh1fast VM passes, apart from `ps2mc_test`, which fails there on main too. It was run
  with a `shasum` shim for `hw_game_test` and with the `ps2mc_test` line made non-fatal.
- The Vita, 0.0.1574, the same route (frame 4,202): the shop draws with its textures, with natmap on. The P0 chains
  were drawn from the room (7,050 cells native, 0 walked in the last window).

| | |
| --- | --- |
| 0.0.169, the Vita (frame 3,801) | ![](img/shop-black-0.0.169-vita.jpg) |
| 0.0.169, the Vita, `natmap=0` (reference) | ![](img/shop-black-0.0.169-vita-natmap0.jpg) |
| 0.0.169, Vita3K | ![](img/shop-black-0.0.169-vita3k.jpg) |
| 0.0.1574, Vita3K (the fix) | ![](img/shop-black-0.0.1574-vita3k.jpg) |
| 0.0.1574, the Vita (the fix, frame 4,202) | ![](img/shop-black-0.0.1574-vita.jpg) |

Issue #149 (the Second District's floor) is not this:
- Its report shows the same fault with `natmap=0`.
- The Second District is not the first room after a load on its route.
- Vita3K cannot judge it: on `tt2_vita.txt` with `goto=3,1,0`, 0.0.169 and 0.0.1574 both draw that room as folded
  triangles there, with `natp0near=7` too.
