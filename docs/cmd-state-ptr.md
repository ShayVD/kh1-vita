# Recorded commands that point at their state (road-to-30 step 7, `cmdptr`)

Triage ticket 6 of `docs/vita-run-2026-11-16.md`; `docs/road-to-30.md` step 7. Config `cmdptr=` (Vita `config.txt`),
`KH1_HOST_CMDPTR` (host). **On by default**; `cmdptr=0` is the comparison.

## What it attacks

`docs/native-plan.md` "What the rest is" (NP:5087-5091): a new draw command was ~15 us and there are ~17,000 a window.
`new_cmd` cleared a 544-byte `KH1Cmd` and copied the 212-byte batch key and the 220-byte draw state into it, then worked
the 16 shader uniforms out again into a fresh 64-byte slot of the uniform ring. Every command's copies were read again
by gxmrec.c (the GXM calls, bgkeep's hashes) and by the snapshot copies for the submit (`pipes.c` `snap_frame` /
`sub_take`, ~524 bytes a command). In the 0.8.0 play run the First District's GPU thread was at 1,873 of 2,000 ms
(recording 858 + submit 890) at 22.5 pictures a second: the GPU thread is the limit there.

Not redone: `drawrep` (section 4: the per-draw cost moved elsewhere) and step 3 (precomputed fragment state); this
changes what a command *is*, not which GXM calls a draw makes.

## The change

- `cmdbuf.h`: `KH1Cmd.k` and `.d` are pointers. A draw command points at a **kept record** (`KH1CmdState`: the key,
  the state, and the uniform slot made from them) in the frame's table `KH1CmdRec.st`; a transfer points at
  `kh1_cmd_nostate` (all zeros, what its copies were). `KH1Cmd` shrinks from 552 to ~112 bytes.
- `cmdbuf.c` `st_take`: with `cmdptr=1` a new draw command whose key and state are the same bytes as the last record
  made points at that record, and takes its uniform slot as well when its u stretch (`sk`) is the same (the uniforms are
  `kh1_shader_uniforms(d)` and `sk_region(d, sk)`: nothing else). Equal bytes are the test, so sharing is exact. The
  usual case is a run of native draws in one state with different matrices (each native draw is a command of its own).
- A column group's widened scissor (`on_event` WIDEN) is the only write to a record after it is made: a record shared by
  more than one command is copied first (`st_own`, copy on write).
- `kh1_cmd_copy_cmds`: the snapshot copies for the submit's thread copy the commands and the records and move the
  pointers to the copy's records.
- `gxmrec.c`: a scene gives `SET_UNIFORMS` once for a run of draws that share a slot (it was once a draw).
- `vitagl.c` (submit): a draw whose uniform slot is the one its program's `u[0..3]` were last set from in this frame
  compares nothing (`uni4`'s four 16-byte compares and their counters are left out); any other `uni4` of those four
  forgets the slot.
- `cmdptr=0`: every draw command has a record and a uniform slot of its own, as the copies were (the command itself is
  still the small one, so the A/B slightly understates the gain against 0.8.x builds before this change).

Log (each watchdog window): `cmdptr=N: A draw commands with a record of their own, B pointing at the one before,
C its uniform slot too, D widened copies; E draws' uniforms kept by slot`.

## Exactness

The GXM calls are the same but for the `SET_UNIFORMS` left out and the uniform offsets (fewer slots are taken); the
uniform bytes each draw reads are the same. The host's command-list digest (`host/null/main.c` `sh_mix`) mixes uniform
*offsets*, so it differs between `cmdptr=0` and `1`; the picture hashes must not.

## Evidence

Host (x86 `kh1-gxmcheck` in kh1-host-tc, tree as committed): Traverse Town, `tt2_en.txt` with `KH1_HOST_GOTO=3,0,0`,
5,600 frames, `KH1_HOST_GXM=100 KH1_HOST_GXM_HASH=1 KH1_HOST_GXM_START=3001`, the default against `KH1_HOST_CMDPTR=0`:

- **Picture hashes identical**: 52 of 52 (the display and 3D targets at the 26 frames 3,099-5,599; 52 distinct hashes).
- Draw commands: 702,907 in both. `cmdptr=1`: 312,241 with a record of their own, **390,666 (56 %) pointing at the one
  before**, all of them its uniform slot too, 0 widened copies. `cmdptr=0`: 702,907 records.
- GXM calls: 2,260,188 -> 1,869,522 (-390,666, the `SET_UNIFORMS` left out); scenes, draws, program, texture and
  region sets, uploads the same; 0 lost.

Unit tests (32-bit, as `tests/port_selftest.sh` builds them): `batch_test`, `ring_test`, `cmdbuf_test` (137 checks,
with the new `cmdptr` test: equal bytes in both modes, the sharing, the transfer's empty state, the snapshot copy's
pointers), `primbulk_test` (17 checks; the same hashes with primbulk 0 / 1, the cuts at 0 / 2 and `cmdptr` 0 / 1) pass.

Vita3K (0.8.160, `tt_vita.txt` with `goto=3,0,0`, `frames=7000`, `renderer=native fps=1 wide=1`; runs on2/on3 against
off/off2/off3, the room load at 2,837-2,840 in all):

| stretch | windows | `cmdptr=1` a window: own / pointing at the one before / uniforms kept by slot | share |
| --- | --- | --- | --- |
| First District, walking (4,450-5,700) | 12 | 4,228 / 7,594 / 7,516 | 64 % |
| the busier view (6,560-6,950) | 3 | 6,094 / 10,380 / 10,320 | 63 % |

The `rec/submit` line (ms a window, averages over the stretch; Vita3K's clock):

| run | First District recording / submit | busier view recording / submit |
| --- | --- | --- |
| off (`cmdptr=0`) | 365 / 611 | 377 / 512 |
| off2 | 240 / 301 | 359 / 333 |
| off3 | 242 / 320 | 315 / 310 |
| on2 (default) | 235 / 268 | 329 / 298 |
| on3 | 286 / 344 | 405 / 489 |

Vita3K's times spread more than any effect here (the three `cmdptr=0` runs alone: 541-977 ms of GPU thread a window
in the First District).

### The Vita pair (2026-11-16)

0.8.160 installed by `tools/vita/hw_run.sh` (the owner's go-ahead in this session), Vita at 192.168.1.4, the same config
as above (+ hw.game's `skipscenes=1`), four runs alternated: default, `cmdptr=0`, default, `cmdptr=0`; the room load at
frame 2,837-2,838 in all, 131 windows and `7000 frames: stop` in all. Logs: `build/st7/hw/{on1,off1,on2,off2}`;
`build/st7/agg.py LOG LO HI` makes the rows (pictures/s from the watchdog's shown count; ms a 2 s window).

| stretch | run | pictures/s | recording | submit | GPU thread | game thread |
| --- | --- | --- | --- | --- | --- | --- |
| First District (4,450-5,700, 13 windows) | default | 22.87 / 22.91 | 581 / 582 | 1,275 / 1,273 | 1,458 / 1,460 | 1,418 / 1,416 |
| | `cmdptr=0` | 22.83 / 22.80 | 581 / 579 | 1,290 / 1,292 | 1,499 / 1,495 | 1,421 / 1,415 |
| busier view (6,560-6,950, 4 windows) | default | 29.43 / 29.44 | 470 / 470 | 574 / 573 | 1,205 / 1,201 | 1,201 / 1,204 |
| | `cmdptr=0` | 29.18 / 29.43 | 464 / 463 | 595 / 601 | 1,216 / 1,221 | 1,197 / 1,204 |

Sharing on the Vita (on2): First District 9,118 of 14,282 draw commands a window point at the one before (64 %), busier
view 5,658 of 10,305 (55 %); 0 widened copies.

What it shows:
- **The GPU thread: -38 ms a window in the First District** (1,459 against 1,497; the pairs do not overlap) and -16 in the
  busier view. It is the submit: -17 / -25 ms a window (the `uni4` compares and the `SET_UNIFORMS` left out).
- **The recording does not change** (581 against 580; +7 in the busier view, inside the runs' spread). The record's
  memcmp of the key and state (436 bytes) costs about what the copies it replaces did; the 544-byte clear and the
  uniform setup it leaves out are not visible at this resolution.
- **Pictures/s: +0.07 in the First District, +0.13 in the busier view**: within the noise. The ~255 ms a window
  (arith., NP:5087-5091) this step was ranked by is not there: the per-command cost was not mostly the copies.
- The First District's GPU thread is at 1,459 of 2,000 ms on 0.8.160 (the 0.8.0 figure of 1,873 is from before main's
  later cuts); the game thread, at 1,417, is level with it.

On by default (it is exact and costs nothing measurable); `cmdptr=0` stays as the off switch.
