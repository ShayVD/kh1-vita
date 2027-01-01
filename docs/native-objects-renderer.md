# Native objects renderer (renderer B): where it stands and what is left

2026-11-13, after natmap step 2, the `drawsplit` measurements and item B /
`dmaasync` (`destiny-islands-live-views-0.0.107.md`, `native-plan.md`).

A character without an arm, a leg or the waist while every counter here is
clean: `missing-limbs.md` (#569). The bones' matrices were already no numbers
before renderer B read them. `natobjpack=1` then loses the piece on the bone
before the dead one in the pack as well.

## Why renderer B

At the Destiny Islands horizon (0.0.118 A/B, 2 s windows) `skipobj=1` gave
**19.5 pictures a second** against 15 (`skipmap=1`: 18). It is the largest
single part of the scene's work. Even removed whole, the picture stays under
20: the four cores do ~188 ms of CPU a picture and 30 pictures need ~110–133.

## What a renderer B object costs today (0.0.122, per 2 s window, ~30 pictures)

~2,800 mesh chains a window (~94 a picture; a chain is an object part, ~7.4
VIF packets), ~20,800 packets, all natvb hits (`natvb=2`: 90 misses).

| thread | stage | ms a window | per chain |
| --- | --- | --- | --- |
| game | the B sends' walk: header 36, program 36, mesh 275 (VU1 hand-off 283 of it) | ~350 | ~125 µs |
| game | of it, natone: staleness 46, runs 160, hand-off 29 | 235 | |
| GS worker | `w_bdraw` (one op a chain) | ~110 | ~39 µs |
| graphics | renderer B ops (`r_nat_chain` → `bj_draw`: each part's matrices folded, natbjoin's draw) | 256 | ~91 µs |
| graphics | their draws' submission (6,102 draws × ~17.5 µs) | ~107 | ~38 µs |
| **all** | | **~820** | **~290 µs ≈ 27 ms a picture** |

Already done (`native-plan.md` stages 5–6): natcall, natone (a chain handed
over as one op), natbsend, natonepin, natbjoin / natbjk (a chain's packets
joined into ~2 draws from kept index lists), natvb (vertices on the GPU).
What is left is per packet and per chain bookkeeping on three threads: each
packet's hit path on the game thread (key, sampled hash, stubs, matrices
copied into the pool), the worker's op, and on the graphics thread each part's
matrices folded and its draw recorded, then submitted.

## The remaining lever

The objects' cost is now the PS2 path's shape itself: the game builds each
object's DMA packets (model builder, `mdlgs`), the port walks them, recognises
the cached packets, and re-derives on three threads what the game knew at the
start: which model, which parts, which bone matrices. A native objects
renderer would take the object at the game's draw call instead (as natmap took
the map at the grid chain), keep each model's parts on the GPU once, and per
frame hand only the bone matrices to one draw per part and material: no packet
building, no walk, no hit path, no worker op, one fold of the bones.

Expected: most of the ~27 ms a picture above, and part of the game's model
builder time (0.0.75's scope: `func_001b3870` 17 ms a picture inclusive, then).

## Milestones (proposed)

| # | deliverable | check |
| --- | --- | --- |
| O1 | diagnostic: the game's object draw entry points at the horizon (which builders, how many models / parts / bones a picture, what changes frame to frame), counted on the Vita | the counts against natone's chains |
| O2 | reader: a model's parts and their vertices / indices from the game's model data, equal to what natvb caches for the same chains | host test on the extracted models |
| O3 | shadow mode: the native draw list built beside the PS2 path, counters only | Vita log |
| O4 | drawing: one draw per part and material from the GPU copies, bones folded once; the PS2 path skipped for those objects | host image check, Vita visual check |
| O5 | measurement at the horizon and in a fight | pictures a second, per-thread ms |

## O1 (0.0.124): the model draws counted

`objstat=1` (off by default) counts every call of the game's per-model draw,
mdldraw's `func_001606d0` (its override in `host/ovr/mdl.c`, outside the
copied text, so `ovrcopy.py` still passes): model draws, of them skinned (the
branch with `p->x4`), distinct models a window (objects, up to 256), draws
whose first camera-space bone matrix equals the model's last (an unmoved
model), bones, parts and parts the mask leaves drawn. Watchdog:
`objstat=1: D model draws (S skinned), M distinct models (X more past the
table), U draws unmoved since their model's last; B bones, P parts, Q of them
drawn`. Run with `neonprof=1` for the override's own ms (`neon:` line).

Read against natone's chains (~94 a picture): parts drawn a picture against
chains says how the game's parts map onto the packets; distinct and unmoved
models say how much a cache keyed by the model could keep from frame to
frame.

### O1 on the Vita (0.0.124, horizon, standing still, per 2 s window, ~29 pictures)

| counter | a window | a picture |
| --- | --- | --- |
| model draws (`func_001606d0`) | 1,120–1,160 | **~40** |
| of them the `p->x4` branch | 0 | 0 |
| distinct objects | 33 | |
| draws unmoved since the object's last (first bone matrix equal) | 250–613 | ~50 % standing still |
| bones | 82,000–85,000 | **~2,940** (~73 a model draw) |
| parts / parts drawn | 3,132 / 3,016 | **~104** drawn (~2.6 a model) |
| natone's chains (for comparison) | 2,759 | ~95 |

Reading: a drawn part is about one renderer B chain (104 against 95), so the
native renderer would take ~40 model draws a picture in place of ~95 chains
of ~7 packets each. The bone count is high (~73 a model draw): the fold and
the matrices' copy per bone are the per-frame work that stays; the parts'
meshes are what a GPU cache keyed by the model keeps.

**Crash note.** 0.0.124 crashed twice while Destiny Islands loaded with
`objstat=1 neonprof=1` (game thread, data aborts in mapdata.c `func_00104eb0`
and mdlpkt.c `func_00108be8`: memory corrupted somewhere), reached the horizon
with both off and with `objstat=1` alone. So `neonprof=1` on this build is the
trigger; the cause inside it is not found yet. Keep `neonprof=0`.

## O2 done: the part reader (2026-11-13)

`host/include/platform/natobj.h`, `host/port/natobj.c`: `kh1_natobj_part(chain,
g, out)` reads a model part's mesh chain once (no VIF, no VU1), the walk of
`tools/vu/rb_stream.py` in C: the packets by their DMA tags (CNT, the last
END; `STCYCL 1,1` + `UNPACK V4-32 +TOPS`), then the records across them by
func_0015fd20's rule (op 0 matrix slots, 1 + 4 or 1 + 7 qwords; op 1 vertex
groups, their GIF NLOOP and length checked against the layout g; op 2 bone
indices; op 0x8000 ends, each the packet's last unpacked qword, jumping to the
next packet's records). Per packet it gives where the records are and how
many qwords the UNPACK leaves in VU memory, so they can go to the native
builders straight from the model's memory.

`tests/host/natobj_test.c` (in `port_selftest.sh`, run empty there):
`natobj_test build/natobj-models/*.mdls` scans every MOBJ / MENV chunk of the
user's extracted models (file-relative, as `rb_stream.py --scan`), reads every
part of both part tables, and builds each packet of the 3-qword layout
(g & 3 == 0, P18 / P11's stream) with the native renderer's own builder
(`vu1_draw.h nd_18_build`, which reads a stream from memory): its payload's
vertex groups and vertices against the reader's.

Destiny Islands' 11 models (`xa_di_1000`–`1041`, `xa_ex_*`, extracted with
`extract_kingdom.py` into `build/natobj-models/`, ignored by git):

| | natobj_test | rb_stream.py --scan |
| --- | --- | --- |
| parts (skinned / xyz-only) | 113 (45 / 14) | 113 (45 / 14) |
| packets | 1,280 | 1,280 |
| records op0 / op1 / op2 | 5,517 / 16,552 / 599 | the same |
| vertices | 74,870 | 74,870 |

P18-layout packets built natively: 558 (7,233 vertex groups, 31,967 vertices),
none handed back, every payload equal to the reader's counts (1,116 checks).
Compiles for the Vita (not called there yet).

Left for O3: which program each part's chain runs (P18 / P11 / P10 for the
plain layouts, P13 / P14 / P17 skinned: the header and program sends before
the mesh chain), the skinned and xyz-only layouts' builders (natvb13's for
skinned), and the per-model GPU copy keyed by the model, built from these
packets with natvb's conversion.

## O3: the shadow mode (0.0.125, `natobj=1`, off by default)

- `natobj.c`: `kh1_natobj_model(mdl, mask)` takes a model draw's part table
  (the game's `Mdl25`: xc at +0xC, the part records from +0x10, a record's byte
  1 its mask bit, byte 2 its layout, word 3 its chain) and the mask of the
  parts not drawn; each drawn part is found by its chain's address in a
  4,096-entry table (the chain's first tag word kept too, so a model loaded at
  an address another used is read again) or read with `kh1_natobj_part` and
  kept. `kh1_natobj_chain(first_tag, n, prog)` looks up a renderer B mesh
  chain by its first packet's address: found with the same packet count, its
  program is noted on the part.
- Hooks: `host/ovr/mdl.c` (after the game's `func_001606d0`, outside the
  copied text: `ovrcopy.py` passes) and `host/port/vu1.c kh1_vu1_bdraw` (each
  chain natone takes, after its program is known). Both weak, so tests and
  builds without natobj.c link.
- Watchdog: `natobj=1 (shadow): model draws, parts, drawn (found, read,
  refused, table full); natvb-ready parts a native draw takes; table entries;
  ms (reading)` and `natobj=1 chains: natone's N, found as a part (by program
  P10 / P11 / P13 / P15 / P18), no part at that address, another packet count`.
- Host: `natobj_test` also relocates each part table as the game leaves it,
  hands it to the shadow twice (read, then found) and reports each part's
  chain as natone would (its count, P18; and once with another count):
  113 parts, 113 chains matched, 0 refused, 1,196 checks.

What the Vita run should say: whether natone's chains are the parts' chains
(the matched share), which programs the objects run at the horizon, and the
shadow's cost a window.

**0.0.125's log, one line per milestone** (`objstat=1 natobj=1 neonprof=0`):
`[O1] objstat=1: ...` (the model draws), `[O2] natobj reader on the Vita: R
parts read, X refused` (the reader on the device's own memory), `[O3]
natobj=1 (shadow): ...` and `[O3] natobj=1 chains: ...`. O4 (drawing) waits
for this run: which chains are parts and which programs they run decide what
it draws first. Host suite: `port_selftest.sh` passes whole (natobj_test in it).

### O1–O3 on the Vita (0.0.125, horizon, per 2 s window, ~29 pictures)

- **[O1]** 1,150–1,190 model draws, 34 distinct models, ~55 % unmoved
  (standing still), ~86,000 bones, ~3,100 parts drawn.
- **[O2]** the reader on the device's memory: every part read the first time
  it was drawn (the run's total in the line below), **0 refused**.
- **[O3]** shadow: every drawn part found in the table after its first read
  (86 parts in all), **2 ms a window**. natone's chains: **2,968 of 2,968
  found as a part with the same packet count** (0 at no part, 0 with another
  count): a renderer B chain at the horizon *is* a model part. By program:
  **P18 2,856 (96 %)**, P10 112, none P11 / P13 / P15. Parts a native draw
  could take now (P18 / P11 program, 3-qword layout): ~2,930 of ~3,100 drawn
  (94 %).

So O4 starts with P18 parts in the 3-qword layout (the layout natobj_test
already builds natively), then P10 (xyz-only).

## O4: design bound to the code (2026-11-13)

**Where a part is drawn today.** The game's per-part draw task
(`mdlgs.nostrict.c func_0015ff78`, a state machine a draw-list entry steps
through): state 1–2 send the part's GS state (`func_0015f798` /
`func_0015fc00` / `func_0015f488`: TEX0, CLUT, the header on the GIF channel)
and `CALLFD` = `func_0015fd20` copies the model's bone matrices into the
part's own packets (each op 0 record's slot, from bone `i + base`, 4 or 7
qwords, into uncached memory); **state 4 sends the part's mesh chain on VIF1**
(`PlatDmaSend(D_0055C640, part record +0x18)`, TTE on). That send is what the
walk takes and natone hands over (O3: 100 % of natone's chains are these
sends).

**What already exists.** Each packet of a part already has its GPU mesh: a
natvb entry (vertices once, strip triangles as indices, the stubs), made by
natvb on the second sighting; natbjoin joins a chain's packets into ~2 draws
from kept index lists. So the part's GPU mesh is not the missing piece. What
is paid every frame is the packet shape around it:

| per frame, per part | thread |
| --- | --- |
| bones copied into the packets (`CALLFD`, uncached) | game |
| the mesh chain walked, natone's per-packet key / staleness / hash, a payload a packet (stubs + matrices copied again) | game (~235 ms a window) |
| one queue op, each packet's PATH1 mark and payload | GS worker (~110 ms) |
| each packet's matrices folded, natbjoin's draws recorded | graphics (~256 ms) |

**O4's op.** At state 4, for a part whose natobj entry is ready (P18, the
3-qword layout, every packet a live natvb entry): no VIF1 send. One native op
instead, put where the send would have been walked (with `dmaasync=0` the
walk is synchronous, so the order with the part's GS state is kept): the
part's id and its matrices taken once from the bone buffer (`bones[i + base]`
for each op 0 record, the order natone's payloads would have), handed to the
GPU thread, which folds them once and draws the part's joined lists. `CALLFD`
is skipped for such parts (no packet reads the copy).

**What must stay exact** (natone's rules, vu1owe_test): the VU1 / VIF1 state
the chain would leave (the three matrix slots' last matrices, TOPS / ITOP,
CYCLE, the program's idle PC, the code registers), and the header's colour /
fog (natvb keys its entries on them: a part drawn with another colour falls
back to today's path).

**Steps.**
1. **Part plan** (game thread, host-tested): per natobj part, its packets'
   natvb entries, the op 0 records' bone indices in order, the joined index
   list, the VU state the chain leaves; built once, checked against natone's
   payloads for the same chain (the same stubs, matrices and last slots).
2. **The op** (`natobj=2`): state 4's send replaced for ready parts; the GPU
   thread's draw from the plan; fallbacks counted (`[O4]` log line).
3. Vita: image check, then O5's measurement (`[O5]`: per-thread ms and
   pictures against `natobj=0`).

### O4 step 1 done: the part's matrix plan (2026-11-13)

`natobj.h kh1_natobj_plan(part, plan)`: for a P18 part (3-qword layout) read
by `kh1_natobj_part`, each packet's payload matrices in nd_18_build's order,
each named by its bone: an op 0 record's matrix is the bone in its arg (what
`func_0015fd20` copies there, plus the model's base); a vertex whose slot has
no matrix in its packet yet takes the slot's register, the bone the slot last
got in an earlier packet; a slot used before any op 0 of the part loads it is
`KH1_NATOBJ_PLAN_PRIOR` (its matrix is from before the part). Also each
packet's matrix count and the three slots' bones as the part leaves them.

`natobj_test` checks it the hard way: every op 0 slot of the part's packets
filled as `func_0015fd20` does (7 qwords from bone `arg`'s 128-byte entry,
each bone's words unique), each packet built by `nd_18_build` with the slot
registers carried from packet to packet as natone sets them (`nb_slots`), and
every payload matrix compared with the bone the plan names. Destiny Islands'
models: **54 P18 parts planned, 2,790 payload matrices equal to their bones,
0 needing a slot from before the part**, 4,544 checks. So a P18 part's
matrices can be taken straight from the model's bone buffer, and no part at
the horizon depends on the VU state another part left.

Step 2 uses it: at the draw task's state 4, the part's matrices from the
bones (`bones[plan + base]`), natvb's entries for its packets and natbjoin's
joined lists for the draw, the slots left as `plan.last` says.

### O4 step 2 split: why one draw per part (measured on the host)

Step 1's plans give the part's matrices by bone: the 54 P18 parts' **2,790
payload matrices are 884 distinct bones** (3.2× fewer; at most 63 in one part,
9 parts over 32). Today the graphics thread folds and uploads all 2,790 (each
packet's own), and natbjoin draws ~2.2 a chain. A native part draw folds and
uploads each bone once and draws the part in one call when its bones fit
`u_m` (32 matrices): the graphics thread's object work, not only the game
thread's, goes down. So step 2 is split:

- **2a (done):** `kh1_natobj_mesh(part, plan, rgba, f, mesh)`: every packet's
  payload (`kh1_vu1_p18_build`, vu1.c's wrapper of `nd_18_build`) put once
  (`kh1_nat_put`, natdraw.c's `put`), the matrix index renumbered to the
  part's bones (first-appearance order, ≤ 32; `KH1_NATOBJ_MESH_BONES` above),
  the triangles by natvb's strip rule as 16-bit indices from the part's first
  vertex. `natobj_test`: **45 parts in one draw each, 11,824 triangles, every
  vertex equal to its packet's `kh1_nat_tris` output and every matrix index
  meaning the same bone**; 9 parts over 32 bones (left to today's path until a
  split by bone groups). Compiles for the Vita.
- **2b (next):** the meshes in a natobj reserve of natvb's arena (as natmap's),
  built at a part's first ready sighting with the header's colour / F (a part
  seen with another colour falls back); at the draw task's state 4 one P18
  payload (the part's bones from the bone buffer, one `KH1_NAT_VB` stub) in
  place of the VIF1 send, `CALLFD` skipped, the VU's slots left as `plan.last`
  says; `natobj=2`; `[O4]` counts (drawn, fallbacks by reason).

### O4 step 2b: the draw (0.0.126, `natobj=2`, off by default)

- **Hook:** `mdlgs.nostrict.c func_0015ff78` state 4 (port-only, `#ifndef
  KH1_PS2`): `kh1_natobj_draw(part chain, bones, f1, f2, base)` — the same
  arguments `CALLFD` gives `func_0015fd20`; 1 = drawn natively, the VIF1 send
  skipped (the task goes on to state 5). `CALLFD` still runs (the packets keep
  their matrices: a fallback part is drawn exactly as before).
- **natobj.c `kh1_natobj_draw`:** a part the shadow table knows as P18 in the
  3-qword layout (`f2 & 2` clear); its mesh built at its first native draw
  (`kh1_natobj_part` → `kh1_natobj_plan` → `kh1_natobj_mesh`) into a 2 MiB
  reserve of natvb's arena under natmap's (natdraw.c's ring leaves both out),
  the indices into natvb's CPU mirror, keyed by the header's colour / F
  (`kh1_vu1_obj_key`: nd_18_build's header words); the payload: P18's header,
  one `KH1_NAT_VB` stub (the mesh: drawn by r_native_op's cached-stub branch,
  like natvb's), the part's bones from the bone buffer (`bones + (bone +
  base) × (f1 & 1 ? 128 : 64)`, first 64 bytes each). A full reserve is laid
  out again once `kh1_natvb_done` passed its last stub (natjc's page epochs
  moved, natmap's rule); a part read again by the shadow drops its mesh.
- **vu1.c `kh1_vu1_obj_draw`:** natone's gate (`bd_gate`, P18 at its entry in
  micro memory), then what natone's loop leaves for the part's packets:
  STCYCL 1,1, a PATH1 mark and a TOPS swap a packet, the three slots from the
  plan's last bones, one payload (`nd_give`, its stub numbered), tpc at P18's
  end, the code registers from the chain's last word.
- **Falls back** (the chain sent as before), counted in `[O4]`: not a P18 part
  in the table, its plan, over 32 bones, reserve full, another colour / F, the
  VU not at P18's entry, the walker asynchronous (`dmaasync` on), a mesh build.
- **Log:** `[O4] natobj=2: parts drawn natively (packets not sent), meshes
  built (ms); fallbacks by reason; reserve KiB, resets` and `[O5] natobj=2:
  pictures this window; native share of the drawn parts`.
- **Host:** `natobj_test` also runs `kh1_natobj_draw` on Destiny Islands'
  parts with a 16 MiB arena: 45 meshes built in the reserve, all 45 stopped at
  natone's gate (no VU1 program on the host), the 9 over 32 bones counted as
  such. The hand-over itself is first exercised on the Vita.

**Risk:** this is the first step that changes what is drawn. If the objects
look wrong or the game crashes, `natobj=1` (shadow) or `0` restores today's
path; the `[O4]` line says how many parts took the native path.

### O4 on the Vita, first run (0.0.160, 2026-11-16): exit 3 at the first models, and the fix (0.0.161)

`natobj=2` with the owner's config, from the title through the save's load. The game ended at Destiny Islands'
load (frame 1,380, `xw_di_5000.wpn` just read), with no crash dump. The log's last line is the port's own stop,
`kh1-host: the draw list is still pending at the frame-end wait, no DMAC handler due` (host/null/plat_null.c
`PlatGsListWait`, `exit(3)`). The windows before it read `[O4] 0 parts drawn natively`: no model had been drawn yet.

**Why.** On the port `PlatDmaSend` does more than hand the chain to the walk: it flushes the pending GS state before,
and after it sets the channel's interrupt status and runs the handlers the game added (`null_dmac_done`). The O4 hook
(mdlgs.nostrict.c `func_0015ff78` state 4) skips the VIF1 send of a part drawn natively, so the game's VIF1 handler
never ran for it. The frame-end wait then found the draw list pending with no handler due. The host's `natobj_test`
never reached this: every part stops at natone's gate there (no VU1 program on the host), so the hand-over was first
exercised on the Vita, as this section said.

**Fix** (0.0.161): `kh1_dma_send_skipped(ch, phase)` in plat_null.c does PlatDmaSend's two side effects without the
walk. natobj.c calls it around `kh1_vu1_obj_draw`: phase 0 (the GS flush) before, phase 1 (the channel done, its
handlers) after a successful hand-over. Not yet run on the Vita; the pair `natobj=2` / `natobj=0` is still owed.

### O4/O5 on the Vita: the pair (0.0.161, 2026-11-16, one run each)

The same build, the owner's config with only `natobj` changed, the save loaded to Destiny Islands, the beach watched,
a walk. With `natobj=2` the game ran the whole session (to frame 22,740) with no stop. Over the session 52% of the
drawn parts went native (62-65% in the still windows). The fallbacks: another colour / F 101 K, not a P18 part 65 K,
over 32 bones 38 K, the rest near 0. There were no build failures and the reserve was never full (920 of 2,048 KiB).

**The picture is wrong with `natobj=2`**: the owner saw the characters' colours flicker (Tidus' and Wakka's hair and
faces) and the palm tree's colour flicker. With `natobj=0` everything is normal. Not traced. The parts' TEX0 / CLUT
go on the GIF channel in states 1-2, which O4 does not skip, so the candidates are `objtex` (an object texture's
upload left waiting until a later op, which the skipped chain may have been) and the order between that state and the
native payload on the GS worker. A `natobj=2 objtex=0` run would tell the first from the second.

Per stretch (shadows a picture, as the slot captures count them; ms of a 2 s window; `natobj=2` / `natobj=0`):

| shadows | windows | pictures/s | game thread | GS worker | GPU thread | its recording | its submit | DMA walks |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | 4 / 5 | 26.7 / 27.9 | 1,163 / 1,256 | 760 / 793 | 1,344 / 1,303 | 416 / 435 | 768 / 590 | 447 / 540 |
| 2 | 16 / 30 | 29.3 / 29.5 | 1,559 / 1,530 | 823 / 822 | 1,559 / 1,307 | 514 / 508 | 974 / 661 | 718 / 755 |
| 5 | 59 / 12 | **18.7 / 18.7** | 1,775 / 1,789 | 1,150 / 1,017 | **1,963 / 1,764** | 826 / 786 | **1,098 / 850** | **816 / 953** |

- **No picture-rate gain.** In the five-shadow stretch both read 18.7 pictures/s.
- **The cost moves from the game thread to the GPU thread.** The DMA walks fall by 137 ms a window (the chains not
  walked), but the game thread's total is the same. The GPU thread's submit rises by ~250 ms a window, and the GS
  worker by ~130. The native parts are drawn one draw a part with their bones as uniforms, where natbjoin had joined
  a chain's packets into ~2 draws from kept lists. The GPU thread, already the limit there, pays more than the game
  thread saves.

**Decision: `natobj=0` stays the default.** O4 needs two things before it can pay:
1. The flicker traced and fixed (the `objtex=0` run first).
2. Its draws as cheap on the GPU thread as natbjoin's: parts of a model joined into one draw, or GXM precomputed
   state per part (the "precomputed draws for native object draws" issue).
Then the pair again.

### The flicker: the native draw had no PRIM of its own (traced 2026-11-17, fixed for 0.0.167)

Run 1 (0.0.166, `natobj=2`) and run 2 (`natobj=2 objtex=0`) on the Vita, with the flip diagnostic
(`[O4] flips`) on the watchdog:

- **Not memory.** CDRAM never went below ~9 MiB free in either run; the reserve topped at 920 of 2,048 KiB, never
  full; no mesh build failed. The 16 `texture skip: no cache entry` lines at the fight's event start are in every
  `natobj=0` log too.
- **Few flips.** Parts stay native or stay on the chain; the wrong ones are native ones. One part (`840c6520`) is
  drawn with two header colours (`807d7d7d` / `31000000`) and goes native on one and to the chain on the other, as
  designed.
- **objtex's counter named it.** With `natobj=2` objtex's waits "ended by a draw with another texture" 174-360 times
  per window; with `natobj=0` always 0. A held texture is bound only when a draw reads context 1's TEX0 with TME on
  (pipes.c `prim_state`), so the native draws were reaching the worker in some other PRIM.

The cause: O4's stub record had zeros for its first qword (`no_pay[2][0..1]`). natvb's stubs copy the record's own
GIF tag there, and the walker's summary (dmawalk.c `nat_sum`) writes the PRIM from it when PRE is set. With zeros,
no PRE, so the part was drawn in whatever PRIM the GS had from the draw before. That could be another context, no
texture, or another blend: the wrong colours, objtex's held texture left for a later draw, and, with `objtex=0`, a
character with parts missing in the fight.

The fix: `kh1_natobj_mesh` keeps the first record's GIF tag (`KH1NatObjMesh.tag`), and the stub carries it. A part
whose records write more than one PRIM is refused (`KH1_NATOBJ_MESH_PRIM`, counted as "its plan"). `natobj_test`: all
45 P18 parts of Destiny Islands' models have PRE in their first record, and each mesh's tag is that record's.

### Run 3 on the Vita (0.0.167, `natobj=2`, objtex on): the picture right, O4 on by default

The owner saw no flicker and no missing parts. objtex's waits ended by a draw with another texture: 0 in all 177
windows, against 174-360 a window in 0.0.166. Its binds equal its textures left in the file, as with `natobj=0`. No
mesh build failed, the reserve topped at 913 of 2,048 KiB, CDRAM never below ~8.6 MiB free, and 51% of the drawn
parts went native.

Windows grouped by scenes per frame (more shadows, more scenes), against the `natobj=0` logs of 0.0.164 / 0.0.165.
These are not one route played twice, so the numbers are a trend, not a pair (ms of a 2 s window):

| scenes / frame | windows (167 / 164) | pictures/s 167 / 164 / 165 | GPU thread 167 / 164 / 165 | game thread 167 / 164 |
| --- | --- | --- | --- | --- |
| 10 | 12 / 12 | 26.2 / 25.6 / 25.4 | 1,437 / 1,592 / 1,537 | 1,694 / 1,711 |
| 13 | 23 / 24 | 26.0 / 23.9 / 23.6 | 1,450 / 1,575 / 1,574 | 1,708 / 1,707 |
| 16 | 10 / 13 | 24.1 / 21.7 / 23.1 | 1,535 / 1,677 / 1,559 | 1,682 / 1,672 |
| 19-20 | 44 / 7 | 20.0 / 18.9 / 19.7 | ~1,570 / ~1,810 / ~1,700 | ~1,770 / ~1,760 |

In the heavy windows, `natobj=2` costs the GPU thread ~100-200 ms less a window and gives +1 to +2 pictures/s. That
is the opposite of 0.0.161's +250 ms, which was measured while the parts were drawn in the wrong PRIM. **Decision:
`natobj=2` is the Vita's default from 0.0.167** (host/vita/main.c `config`; `natobj=0` turns it off; the host stays at
0). The plan's step 1 is done. Steps 2 and 3 (one draw a model and material, the fallbacks) remain.

### Review fixes and the 0.0.168 check (2026-11-17)

PR 150's review changed four things. A part whose first record has no PRE now stays on its chain
(`KH1_NATOBJ_MESH_PRIM`), because its stub would otherwise draw in the PRIM of the draw before. None of Destiny
Islands' 56 P18 meshes is affected (`natobj_test`: 56 with PRE). The `[O4] flips` line's appends are clamped to its
buffer. `PlatCdRead` claims the drive with a compare-and-swap before `kh1_walk_sync`, so two game threads can't both
start a read. `vu1p12vb_test` runs again at `natmats` 32, because the default 64 never reaches the too-big path.

0.0.168 on the Vita (`beach_vita.txt`, `frames=4420`, defaults) reached its stop at 60 pictures a 2 s window on the
beach, with 540 of 1,320 drawn parts native (40%). It had 0 build failures and 0 parts refused for their PRIM.
`cdasync=1` made its read thread, and 0 reads were asked while one was busy.

### Coverage: the colour as a uniform, P11 / P15 / P10 parts (issue 155, 2026-11-17)

The owner's 0.0.169 run drew 73-78% of the parts natively in the First District, but mostly under 15% in the Second
District's fights and 0% in the 100 Acre Wood. Two fallbacks made most of the gap: "not a P18 part" (the enemies',
Pooh's and the shop's parts run P11 / P15 / P10) and "another colour". The `[O4] flips` lines show what the second one
is. A part's header colour drifts with where the character stands, for example `805c5f5f`, `805a6464` and `805a6363` for
one part in one fight. These are not a few hit-flash colours. A mesh with the colour in its vertices could never keep
up, so the colour had to become a uniform of the draw.

**The colour.** The native renderer already has a draw whose colour comes from uniforms: natvb12's lit form for P12
(natdraw.h "P12's lit entries"). Its vertex is `KH1GpuVertLit` (44 bytes: the position, ST, Q, F, the matrix index,
the colour block's index and a normal). Its payload is program 12 (`KH1_NAT_LIT_PROG`): a colour block in `u_m[0..3]`
(the light colours and the ambient, transposed), then two matrices for each bone (the folded matrix, then the bone's
light rows). The vertex shader computes `c = C x (max(L x n, 0), 1)`, clamped to 0-255 and floored. An O4 mesh is now
built in that form, with every normal 0 and every light colour and light row 0. That leaves `c` equal to the colour
block's ambient row. natobj.c puts the header's colour there (byte k of vf01 as a float, the alpha in row 3), so each
draw gets the colour P18 / P11 would have put in each vertex. The result is the same UNORM8 the vertex carried. The
mesh is keyed only on F and on the program's z rule. No shader, pipeline or GPU-thread code changed: pipes.c's
cached-stub branch already draws program 12 (`kh1_nat_fold_lit` folds the odd matrices and copies the colour block and
light rows as they are).

**P11 / P15.** These run P18's stream: the same records, the same payload. The difference is z: their payload is not
clamped, and the GPU clips (pipes.c sets `KH1_NAT_LIN` for program 11). P15 is P11 with the back-face cull forced
(`vi13 = 0x8000`). So their meshes are P18's with `KH1_NAT_LIN` in each vertex's matrix index. Which program a part
runs comes from the VU at the draw (`kh1_vu1_obj_prog`, natone's `bd_prog`). The mesh is built for the program the
shadow noted, and a part seen under the other z rule falls back ("another F / program"). `kh1_vu1_obj_draw` hands
over for 18, 11, 15 and 10, and leaves `vi13` as P15 does.

**P10.** The shadows' untextured strips, in the xyz-only layout (g & 2: 5-qword matrix records, 1-qword vertices).
`kh1_natobj_plan` reads that layout too, and `kh1_vu1_p10_build` (vu1_draw.h `nd_10_build`) builds its packets. The
colour is `nd_10_setup`'s and F is 0. Most P10 parts have more bones than fit (up to 115 on Traverse Town's models), so
P10 adds little until parts can be split by bone groups.

**Costs.** Two matrices a bone in `u_m`'s 64, so a part now takes at most 31 bones (32 before). The vertices are 44
bytes (32 before). natvb's ring is already full at 10 MiB (issue 154), so the reserve stays at 2 MiB. `natobjmb=N`
sets it for a measurement, and a full reserve is laid out again as before.

**The table's identity.** natobj_test on Traverse Town's and the enemies' models (extracted into
`build/natobj-models-tt/`, kept apart so the Destiny Islands numbers above stay as they are) found a stale entry. A
model loaded at a freed model's address, whose first packet has the same tag word, kept the old part's entry, and so
its packet count and mesh. In fights, where enemies come and go, O4 would have drawn the old model's mesh. Each entry
now also keeps a hash of every packet's tag and UNPACK words (`no_sig`: one read a packet, words the game never
rewrites). The test now also counts a chain that a table names twice only once.

**Host** (`natobj_test`): Destiny Islands' 9 models: 79 parts planned (66 before: the 13 xyz-only parts), 62 meshes,
each equal to its packets' triangles and, in the lit form, to the plain mesh (positions, ST, Q, F, index `1 + 2 b`
with LIN, normal 0), 6,881 checks. Traverse Town's and the enemies' 18 models (`xa_tw_*`, `xa_ex_*`, `xa_po_*`): 143
parts planned, 114 meshes, 12,199 checks, 0 failed.

### The Second District fight on the Vita (0.1.1550, 2026-11-17, one run each)

`tt2_vita.txt` with `goto=3,1,0` and `frames=10000`, the same VPK, only `natobj` changed (the card's own config
otherwise). The fight's windows (frames 4,000-9,650, before the shots' stalls), per 2 s window:

| natobj | windows | drawn parts native | pictures/s | game thread | GS worker | GPU thread | its submit |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 2 | 47 | **61%** (34,921 of 57,293) | 30.0 | 1,049 | 1,116 | 1,555 | 589 |
| 0 | 47 | - | 30.0 | 1,036 | 1,092 | 1,494 | 565 |

- **Coverage:** mostly 60-69% of the drawn parts a window go native in the fight (0.0.169: mostly under 15%). The
  fallbacks a window: "another F / program" ~540 (about 18 parts every frame, never alternating), "over 31 bones" ~120,
  "not a part" ~60 (natone's chains at no part's address). The reserve held 266 of 2,048 KiB, no reset, no build
  failure.
- **Cost:** both runs are at the 30 pictures/s cap. With `natobj=2` the threads are slightly heavier (game +13 ms,
  GS worker +24, GPU thread +61 a window). The lit vertex shader does more per vertex, and each bone uploads two
  matrices. Making the native draws cheaper on the GPU thread is the plan's step 2 (one draw per model and material).
- **Pictures:** the `natobj=0` run's shots (frames 9,701-9,901) show the street with the camera turned away from the
  characters, and the `natobj=2` run's were gone from the shared folder before they were fetched. So the picture check is
  left to Vita3K and the next Vita run, with shots in the middle of the fight.

**0.1.1551 / 0.1.1552:** the parts that always fell back for "another F / program" run both z rules. 0.1.1551 rebuilt
a mismatched mesh (at most 4 times a part). In Vita3K that showed the parts alternate between P18 and P11 within a
frame, and the rebuilds filled the 2 MiB reserve (2,045 KiB, "reserve full" 720 a window). It also showed the reserve
was never laid out again: every native draw moved the sequence number the reset waits for, so the GPU never passed it.
0.1.1552 keeps two meshes a part, one per z rule (`no_mesh[part][lin]`), with no rebuild. A full reserve now draws
nothing more from itself until the GPU has passed its last stub, then it is laid out again.

**0.1.1553: P10's bones.** In Vita3K, 0.1.1552's `natobj=2` pictures had large dark, untextured polygons across the
screen, and the party was hidden behind them. `func_0015fd20` reads 64-byte bone entries for the xyz-only layout
(`f2 & 2`) whatever `f1` says, but natobj.c used 128-byte ones whenever `f1 & 1`. So P10 (shadow) parts took other
bones' matrices. natobj_test had modelled the same wrong copy. It now follows the decomp, and builds each part's
payload even with no VU program, so every payload matrix is checked against its bone entry: 62 payloads on Destiny
Islands' models and 113 on Traverse Town's, 0 wrong.

**Vita3K, 0.1.1553 against `natobj=0`** (`tt2_vita.txt`, `goto=3,1,0`, `frames=9000`, window captures at `hold=5001,
6501,8001`): the pictures match at all three frames (the street, Sora, Donald and Goofy whole, the same colours). No
Heartless are in view at those frames, so the enemies' models are left to the Vita run. In the fight, the O4 line counts
77,329 parts drawn natively and 42,254 fallbacks (**65%**): "not a P18 / P11 / P15 part" 36,180 and "over 31 bones"
6,074. "Another F / program" is now 0. The same count over the 0.1.1550 Vita run gives 49% (31,169 of its fallbacks
were "another F / program"). The reserve topped at 1,453 of 2,048 KiB with no reset.

For comparison, main's 0.0.169 with `natobj=2` in Vita3K on the same route shows stretched dark wedges across the map
too (not in this branch's captures, and not reported from the Vita). That is left as a Vita3K observation.

**The Vita, 0.1.1553 on / off** (2026-11-17; `tt2_vita.txt`, `goto=3,1,0`, `frames=10000`, `shot=9700,100,3` with
`natobj=2` and `shot=9701,100,3` with `natobj=0`; a shot file is named by the GPU thread's frame, so the `natobj=2` ones
are `vgl-shot-9702/9802/9902`). Fight windows 4000-9650, 47 each:

| | `natobj=2` | `natobj=0` |
|---|---|---|
| pictures / s | 30.0 | 30.0 |
| game thread, ms a window | 1,023 | 995 |
| GS worker | 1,112 | 1,001 |
| GPU thread | 1,555 | 1,396 |
| of it submitting | 587 | 459 |

The O4 line counts 59,666 parts drawn natively and 8,893 fallbacks (**87%**): "not a P18 / P11 / P15 part" 3,038,
"over 31 bones" 5,855, every other reason 0; the reserve topped at 424 KiB with no reset. (The O5 line's own percentage
reads over 100% now: its denominator, the shadow's drawn parts, does not count every part O4 now takes.)

**At first the pictures did not seem to match, but the route had diverged.** With `natobj=0` the frame-9701 shots show Sora
in an alley against its stone walls. With `natobj=2` the frame-9702 shots show Sora over a dark street, the district far
off. The cause is not O4. In Vita3K (0.1.1554, which adds `natobjprog=`: the programs O4 draws natively, a bit each),
two runs with no part drawn natively (`natobjprog=0`, one with the reserve and one with `natobjmb=0`) show different
game states at frame 8700. One has the party in the open street. The other has the camera against a wall with nobody in
view. The same settings gave a purple screen at 9300 in one run and a wall close-up in the next. So late in
`tt2_vita.txt` the game does not replay the same from run to run (timing reaches the game), and pictures past about
frame 8000 do not compare. Every Vita3K comparison at 5001-8001 matched.

**The Vita, 0.1.1554 on / off at earlier frames** (2026-11-18; `frames=8100`, `shot=5010,1500,3` with `natobj=2`
(files 5011 / 6511 / 8011) and `shot=5020,1500,3` with `natobj=0` (5020 / 6520 / 8020)). The pictures match at all
three: the same street, Sora in the same attack (9 frames apart, so the swing differs). The dark navy street floor is
in both. No Heartless are in view. Fight windows 4000-8000, 38 each:

| | `natobj=2` | `natobj=0` |
|---|---|---|
| pictures / s | 26.4 | 26.6 |
| game thread, ms a window | 987 | 1,032 |
| GS worker | 1,098 | 1,110 |
| GPU thread | 1,540 | 1,543 |
| of it submitting | 831 | 824 |

The O4 line counts 45,967 parts native and 6,036 fallbacks (**88%**): "not a P18 / P11 / P15 part" 2,015 and "over 31
bones" 4,021. With these windows the threads are level. The 0.1.1553 pair's heavier `natobj=2` threads (to 9650)
were partly a different stretch of a diverged fight.

## The plan to make O4 / O5 pay (agreed 2026-11-16)

Where it stands: O4 (`natobj=2`) runs with no stop since 0.0.161 (`kh1_dma_send_skipped`). 52% of the drawn parts go
native. Three problems keep it off:

1. The characters' and the palm tree's colours flicker.
2. The GPU thread pays more (~+250 ms a window of submit) than the game thread saves (~137 ms of walks).
3. 48% of the parts fall back: another colour / F, not a P18 part, over 32 bones.

Why it can pay now: road-to-30 steps 4 and 9 (game-thread-tables.md) rank renderer B's meshes and the skeleton at the
top of the game thread, which is level with the GPU thread at the limit. O4 is the one change aimed at that side.
Each step below is measured before the next.

| step | what | done when |
| --- | --- | --- |
| 1 | **The flicker.** Try the host runner with the VU1 programs translated (`KH1_HOST_VU1TR`) so natone's gate passes and the hand-over runs on the host; then the stand-in's pictures, `natobj=2` against `natobj=0`, frame by frame, find the draw whose colour moves. If the host cannot reach the hand-over, a Vita run with `natobj=2 objtex=0` tells objtex's deferred uploads from the payload's order on the GS worker. | the cause named and fixed; host pictures identical, or a Vita run with no flicker |
| 2 | **The GPU thread's cost.** First where the +250 ms goes (`drawsplit=1`, `subtime=1` on a `natobj=2` run). Likely fix: a model's parts share one bone buffer, so its parts with one texture state become one draw per model and material, up to 64 bones together (`KH1_NAT_MATS` since 0.0.163). | the GPU thread no heavier with `natobj=2` than with 0 |
| 3 | **Coverage**, by the fallbacks' size: "another colour" (more than one mesh a part, or the colour as a uniform instead of in the mesh), "over 32 bones" (most fit 64 now; the rest split by bone group), then P10 parts if they still weigh. | native share well past 52% |
| 4 | **O5.** The pair `natobj=2` / `natobj=0`, one build, one route (heavy beach, a fight, a walk). | default on if the picture is the same and pictures/s rise or both threads fall; else off with the reason recorded |

Renderer B is the collaborator's area: tell him before changing natobj.c, the hook or natbjoin.

## Six-bone vertices: the last "over 31 bones" (#311, 2026-11-24)

**What the count was.** In the 0.8.282 console runs the `[O4]` line's "over 31 bones" was 0 everywhere but Traverse
Town's arrival event (5-61 a 2 s window, most often ~55: one part about every frame) and two windows of dc2skip. It
rose and fell with the `[O4] natobj13` line's skinned parts, and that line's "meshes refused: bones" read 1 in the
windows where it started. So the parts were not P18 parts over the bone groups' limit (natobj_test builds every P18
part of Traverse Town's 18 models with `natobjpack=1`), but P13 skinned parts: `no_mesh_build` counts a skinned part
refused for its bones as reason 2, the line's "over 31 bones".

**The cause.** natobj_test on the disc's models (`xa_tw_*`, `xa_pc_*`, `xa_po_*`, `xa_ex_*`, 309 files extracted with
`extract_kingdom.py` into the run folder, never committed; names found by hashing `xa_??_NNNN.mdls` against
KINGDOM.IDX) found 352 skinned parts. 346 were built. The 6 refused are in the event characters' models
`xa_ex_7050`, `7070`, `7080`, `7090` and `7230` (xa_ex_7050 has two). Each has a few vertices of **six bones**, 28
vertices in all. The skinned forms hold at most five (`KH1_NAT_ALLB_BONES`, `KH1GpuVertSk5`), so
`kh1_natobj_skmesh` refused the part. The six bones are distinct, and none has weight 0. The smallest weights are
about 0.0006, so no bone can be dropped.

**The fix: a merged slot (`natobj13=2`, the new default).** A vertex of more than five bones (at most 8, nd13_core's
limit) keeps its first four bones. Its fifth slot is a merged one: a matrix whose first three columns are 0 and whose
fourth column is `sum M_b p_b` over the vertex's remaining bones (each bone's matrix from the bone buffer, times its
pre-weighted position as the record has it), with the slot's position `(0, 0, 0, 1)`. The fold (`kh1_nat_fold_litp`
and `kh1_nat_fold`) is linear in the matrix, and the vertex shader sums each slot's folded matrix times its position.
So the draw gives `A x sum M_b p_b` over all six bones, the sum P13 forms before its divide, up to float rounding. The
part keeps the five-bone form, its shader, its stride and its GPU-thread path. No shader, vertex format or pipes.c
code changed.

- The mesh: `kh1_natobj_skmesh` notes each distinct merge (its bones and positions) in `no_sk_mg` (64 a part at most)
  and puts the slot in the bone groups as id `NO_SK_MERGE` (1024) + its index. `no_mesh_build` copies a part's merges
  to the pool `no_mg` (512), which is laid out again with the reserve. A full pool counts as "reserve full".
- The draw: `no_draw_groups` makes the merged slot's matrix (`no_sk_mergemat`) from the bone buffer, with the same
  base and stride as the other bones. That is two matrix-vector products a merged slot a draw: 16 slots in the 6
  parts.
- `natobj13=1` is the old path, with such parts on their chains. `natobj13=0` keeps every skinned part on its chain,
  as before. The host's switch is `KH1_HOST_NATOBJ13`.

**Checks (host, `natobj_test`).**
- On the 309 extracted files: 352 skinned parts built, **0 refused for bones** (6 before). natobj_test's new walk
  reads every skinned vertex's bones from its records by P13's rule (the index stream, slots, palette entries) and
  checks the mesh against it. For each of the first four (or five) slots it checks the bone and the position. For a
  merged slot it checks the bones and positions it carries and its `(0, 0, 0, 1)`. **202,264 vertices, 0 differ.**
  On the 346 parts of up to five bones the same vertices are also checked against `nd13_core`, so the walk is checked
  too. For the 28 six-bone vertices, the sum the shader forms (4 slots plus the merged one, with well-conditioned
  random matrices) is compared with the sum over all six bones: largest difference 9.5e-7. With `natobj13=1` the
  same 6 parts are refused, as before.
- Payloads: the 6 parts' draws put the merged slot's matrix in the payload (columns 0-2 zero, column 3 the sum of
  its bones' matrices times their positions; 16 such slots checked).
- **Everything else is unchanged, byte for byte.** This was checked with the old and the new natobj.c on the same
  models, hashing each mesh and each payload (without its two arena addresses). All 3,215 P18 / P10 meshes, the 346
  other skinned meshes and the 3,555 payloads are identical. Only the 6 new meshes and their 6 payloads are new.
- Not run: the host route with `KH1_HOST_NATOBJ=2` (census `--ovr`, hours under qemu), and the GXM stand-in's pictures
  of the event. The per-vertex sums above are the picture check here. The console pair (the `tt` route with
  `natobj13=2` against `natobj13=1`, shots in the arrival event) is still to come, and so is a look in Vita3K at the
  event's characters.

**Expected on the console:** the `[O4]` line's "over 31 bones" reads 0 on the tt route. The `natobj13` line's
"skinned parts drawn natively" rises by about one part a frame in the event, and its "refused: bones" reads 0.

### The event models in the selftest (#336, 2026-11-26)

Destiny Islands' `build/natobj-models/` holds no six-bone vertices, so the selftest never reached the merged slot. The
five event models that have them can be extracted from your own disc image with the decomp's `extract_kingdom.py`.
The tool hashes each name and looks it up in KINGDOM.IDX, as the game's loader does. The folder is under `build/`, which
git ignores. Never commit the extracted files.

```sh
python3 -I tools/shift/extract_kingdom.py out/en.iso --out build/natobj-models-ev \
    xa_ex_7050.mdls xa_ex_7070.mdls xa_ex_7080.mdls xa_ex_7090.mdls xa_ex_7230.mdls
```

Any Kingdom Hearts Final Mix image (SLPS-25198, or an English patch of it) works as the first argument. The command
reads the image and writes only those five files (4.2 MiB in all), in under a second.

`tests/port_selftest.sh` runs `natobj_test` on `build/natobj-models-ev/*.mdls` (or on `KH1_NATOBJ_EV=DIR`) when the
folder holds models, right after the empty natobj_test run. It fails unless:

- the `natobj13` line has every skinned part equal to P13's parse and all eight "refused" counts at 0;
- the walk line says `0 differ`, with at least one part drawn through a merged slot and at least one merged slot
  in a payload;
- natobj_test itself passes.

Without the folder it prints `selftest: no .../natobj-models-ev/*.mdls, natobj_test on the event models skipped`. The
test needs `gcc -m32`, so on macOS it is skipped with the other 32-bit host tests. Run it in the Linux container
(`make test-linux`, or `tools/host/docker/run.sh`).

With the five models (`natobj13=2`, the default): 75 parts, 70 of them skinned. All 70 are equal to P13's parse, with
0 refused (38,864 vertices). The walk finds 0 vertices that differ. 6 parts are drawn through a merged slot (28
vertices, 16 slots). natobj_test's own `natobj13=1` pass refuses all 6. The 28 sums differ by at most 9.5e-7. The payloads hold
16 merged slots. natobj_test makes 1,700 checks, and none fails.

## Eviction: no reserve-full refusals or resets (#312, 2026-11-24)

**What the counts were.** The 0.8.282 console runs had the `[O4]` line's "reserve full" at 8 a window in Traverse
Town's event, 7 on dj and 1 on dc2skip. The batch-72 Vita3K logs (`runs/vita/batch-72/{tt,dj,dc2skip}/run.log`) show
the same pattern. The 8 MiB reserve fills, about 18-69 parts are sent on their chains while the GPU catches up, and
the reserve is then laid out again. tt had 3 resets in 7,000 frames, dj 2 and dc2skip 1, and each reset made every mesh
drawn in the room again (16-46 builds, up to 37 ms in the window). Nothing a room has left behind is given back
before the reset, so the reserve fills:

- **b3870gpu's meshes.** b3870mesh.c makes a mesh again whenever its key's hash moves, and leaves the old one where it
  is. In tt, the window before the first reset went from 1,544 to 5,572 KiB with no natobj mesh built.
- **Dropped parts.** A part the shadow reads again (`no_mesh_drop`), or a table entry taken by another chain, left its
  mesh's bytes behind.
- **Earlier rooms' meshes.** tt's reserve grew 3.9 → 8.1 MiB across the district with ~3,000 parts drawn a window.

**The change: `natobjevict=1` (the new default).** The reserve is an allocator now, not a stack:

- Each mesh has its own room (`no_ext`, sorted by offset, a room's bytes from its vertices to its indices' end). A new
  mesh takes the first gap that holds it, with the same alignment as before (vertices at a multiple of the form's size
  from the arena's start, indices at 32). With nothing given back yet, this is the old layout byte for byte.
- When no gap fits, rooms are given back by least recent draw. Dead rooms come first: a dropped part's mesh, or
  b3870's retired set. A room is given back only once the GPU is past its last draw (`kh1_natvb_done_for(seq)`, each
  mesh's `seq` set at its draw, as the reset's `no_res_seq` was). Rooms are given back one at a time until the mesh
  fits. The given-back pages' epochs move (natjc's rule, as the reset did), and `kh1_natvb_mirror_ready` hands them
  over before the room is written.
- **b3870gpu's rooms** are kept as one set, because b3870mesh.c says nothing about which of its meshes a draw used.
  The set is retired (`kh1_natobj_res_gen` moved, so b3870 makes what it still draws again) once it holds a quarter of
  the reserve, or when the eviction search reaches it. Its rooms are dead from then on and are given back once the GPU
  is past b3870's last draw (`kh1_natobj_res_seq`). `kh1_natobj_res_full` always reads 0.
- The merged-slot pool `no_mg` (#311) gives each skinned mesh a run of its own, freed with the mesh. The pool is read
  only by the CPU at a draw, so it needs no GPU wait. A full pool evicts the least recently drawn mesh with merged
  slots.
- A search that finds nothing the GPU is past refuses the mesh ("reserve full", as before). The next search waits until
  the GPU is past what was drawn then, so a full reserve does not sort every room on every part's draw.
- `natobjmb` still sizes the reserve. Nothing is laid out again, so "resets" stays 0.
- Counted in a new `[O4] natobjevict=N` line, a window each: meshes evicted, dead rooms given back, b3870gpu sets
  retired, room searches with nothing the GPU is past, and meshes evicted for merged slots. The `[O4]` line's "reserve
  X of Y KiB" is the bytes the rooms hold, dead ones included.
- **Switches:** `natobjevict=0` (config.txt) is the old path: the stack, refused when full, laid out again once the GPU
  is past it. On the host the switch is `KH1_HOST_NATOBJEVICT`. Renderer B's own switches are unchanged.

**The config key is outside this issue's files.** `host/vita/main.c` parses `natobjevict=` and prints the new line,
and `host/null/main.c` reads `KH1_HOST_NATOBJEVICT`. Both are in the checked patch
`runs/issue-312-1/natobjevict-config.patch`. Without it the default (on) applies and there is no off switch, so the
patch has to land with this change.

**Checks (host, the run folder's harness around `natobj_test`, never committed).**
- **Byte for byte with no pressure.** Old and new natobj.c run on Destiny Islands' 9 models and Traverse Town's 18.
  Both give the same natobj_test output and the same mesh layout (each mesh's offsets, index count, bones and tag). A
  hash of the reserve's bytes and of its index mirror is the same: 57 meshes `5ae7824d97ce2296`, and 142 meshes
  `7031dd220418179a`.
- **The disc's 309 models** (`xa_tw_*`, `xa_pc_*`, `xa_po_*`, `xa_ex_*`, #311's run folder). One natobj_test pass over
  all of them fills the 8 MiB reserve. The old path refuses 5 parts ("reserve full") and lays the reserve out again
  (1,730 meshes built). The new path refuses 0 and builds 1,649 meshes, with every payload check passing (245,201
  checks, 0 failed).
- **Stress with 1, 2 and 4 MiB reserves.** Hundreds of passes, each over a random, moving subset of the parts. A pass
  stands for a frame, with the GPU one pass behind. b3870-like rooms are taken and drawn, and parts are dropped at
  random. After each pass the harness checks four things:
  - the rooms are sorted, apart and inside the reserve;
  - every live mesh lies in its own room;
  - every live mesh's bytes are as built;
  - every room drawn in the pass, natobj's or b3870's, is unchanged until the GPU passes it.

  The runs evicted 15,267 / 16,499 / 41,711 meshes, gave back ~1,000-2,000 dead rooms and retired 296-387 b3870 sets,
  with **0 bad**. The refusals in these runs are passes whose own working set is larger than the reserve (the
  harness's choice). Resets were 0.
- Vita compiles: `arm-vita-eabi-gcc` of `host/port/natobj.c` and of `host/vita/main.c` with the patch, both exit 0.
- Not run here: Vita3K (the batch's build) and the console pair.

**Expected in Vita3K and on the console (tt / dj / dc2skip):** the `[O4]` line's "reserve full" and "resets" read 0.
The `natobjevict` line counts b3870 sets retired (a few a window where b3870gpu makes meshes) and meshes evicted when the
district changes. Meshes built a window should fall where the resets used to rebuild everything. GPU memory is the same
(the same reserve inside natvb's arena), so `heapinfo` and "creations failed" should not move. Vita3K counts show work
removed, never speed. The console pair (`natobjevict=1` against `0`) is the owner's.

## P17 / P19 / P20: counted, not reached (#315, 2026-12-01)

Renderer B's last three programs with no native form are P17 (skinned, flat colour, full clipping) and P19 / P20
(three models' object scripts). `vu1.c`'s dispatch has no `nd_*` case for them, so wherever they run they run as the
translated microcode (`out/gen/vu1_tr.c`). Phase 7's rule is to give a program a native form only once a route reaches
it, so the first step is to count them.

**The counters.** Already there since #310: the perfcount line's `vu1.p17`, `vu1.p19` and `vu1.p20`
(host/vita/perfcount.c `vu1_runs(prog)`). Each reads `kh1_vu1_prog_stats`, the per-program runs that `vu1.c`'s
`start_run` adds to whenever the Vita's clock is set, which it always is on the Vita. They count every run of the
translated program, whichever path asked for it, and are not sampled. Nothing new was added for this issue.

**Could a native path hide one?** No. natobj (the only native path that takes renderer B's parts without a VU run)
takes P10, P11, P13, P15 and P18 parts only (natobj.c, the program test before "sent as before"). A P17 part would be
refused, counted in `natobj.chain` and in the `[O4]` line's "by program" list, and sent to the VU, where `vu1.p17`
counts it. On every batch-82 route the `[O4]` line reads "by program: none" in every window.

**Batch 82 (Vita3K, the gate's ten routes, commit 57022d96).** Sums of the perfcount lines (one line every 300 frames):

| Route | Rooms (world / room: file) | Frames | vu1.runs | vu1.p17 | vu1.p19 | vu1.p20 |
| --- | --- | --- | --- | --- | --- | --- |
| di | the Dive (0 / 0-1) | 17,000 | 1,197,778 | 0 | 0 | 0 |
| dc2skip | Disney Castle (2 / 1, 2 / 4) | 4,500 | 253,367 | 0 | 0 | 0 |
| dcscene | Disney Castle (2 / 0, 2 / 3) | 12,500 | 2,478,832 | 0 | 0 | 0 |
| di3skip | Destiny Islands (1 / 1, 1 / 3), then 2 / 0 | 5,000 | 566,573 | 0 | 0 | 0 |
| di3scene | Destiny Islands (1 / 1, 1 / 3) | 7,500 | 1,347,223 | 0 | 0 | 0 |
| tt | Traverse Town (3 / 0: tw01) | 7,000 | 1,591,256 | 0 | 0 | 0 |
| tt2 | Traverse Town (3 / 1: tw02) | 5,000 | 960,309 | 0 | 0 | 0 |
| dj | Deep Jungle (5 / 2: tz03) | 4,500 | 233,948 | 0 | 0 | 0 |
| po7 | 100 Acre Wood (6 / 7: po08) | 7,000 | 3,332,770 | 0 | 0 | 0 |
| gummi | Agrabah (8 / 7: al08), the Gummi flight | 9,000 | 1,362,003 | 0 | 0 | 0 |

That is 79,000 frames and 13.3 M VU1 program runs, and none of them was P17, P19 or P20.
The two host censuses (docs/native-plan-stages-0-5.md, "Stages 2 and 3" and "Stage 2: P14": 16 routes, ~276,000 frames,
every program on the VU) found none either.

**Which rooms reach them** (renderer-spec 2.3.1, the game's C; a room's file number is its room index + 1, so
`goto=W,R,E` reaches room R + 1 of world W, as `goto=5,2,6` reaches tz03 and `goto=6,7,9` po08):
- **P19 / P20**: the object scripts of two models. xa_tz_3020 is in Deep Jungle's tz12 (world 5, room 11) and
  Olympus' he03 and he07. xa_ex_2430 is in pc05 / pc15. The script has to set the part bit that selects the program:
  he_en.txt's he03 (the arena) never did. No gate route enters world 5 past tz03, Olympus or the pc rooms.
- **P17**: no room is known. The game picks it for a skinned part (`g & 1`) of an unlit draw whose spawn record has
  bit 4 of `x4` (full clipping). With a light the same part goes to P14 instead, and lit full-clipping parts in the
  lit Dive went to P14, not P17. No route on the host or in Vita3K has run it.

**Decision: no native form, no switch.** `natp17=` / `natp19=` are not added and there is no `KH1_HOST_NATPCHECK`
case for them, because nothing they would replace runs on any route we test. A form written blind could not be checked
against the program (NATPCHECK needs runs to compare) or with pictures at fixed frames (the kb trap "a GPU path for a
CPU model builder can drop effects while counters look like a trade"). The translated programs stay the path. The
trigger to come back is a perfcount line with `vu1.p17`, `vu1.p19` or `vu1.p20` above 0 on any route. Then the room
gets a route, and the program gets a native form behind its own switch, NATPCHECK on the host and a picture pair at
fixed frames. P17's stream is P13's with the index pointer, the lane's return address and the palette base in
vi06 / vi07 / vi08 instead of P13's vi08 / vi09 / vi06, so its form is nd_13's parse with those registers remapped.
P19 / P20 need their listings read first (`tools/vu/find_vu1.py --disasm 19`).

**What would settle the rooms.** A host or Vita3K route that loads a save past Deep Jungle's tz12 and Olympus' he07
(or pc05) and reaches them with `goto=` (5,11,E; he07 and pc05 need their world numbers from a room-change line),
with the census on (`KH1_HOST_VU1CENSUS=100`) or the perfcount line read. No route has such a save yet; whether a
`goto=` from an earlier save loads those rooms' object scripts is not tested.

### The rooms measured (#369, 2026-12-01)

Vita3K runs of the integration head's artifact (`artifacts/vita/4a65f61b.vpk`, batch 83; no VPK of our own) through
`ap_gate run` with `mc=ux0:data/kh1/mc-autopilot skipscenes=1 cdasync=0 snd=0 frames=6000`. Two new pads:
`tests/host/pads/p1920_rooms_vita.txt` loads save 06 (Agrabah: Storage, world 8 room 7) as dj_fight_vita.txt does,
`p1920_rooms_eotw_vita.txt` save 05 (End of the World, world 16 room 0: ew01). `goto=W,R,0` jumps at frame 2,836;
then the stick walks forward and back with CIRCLE every 200 frames up to frame 6,000 (about 3,160 frames after the request).

**World numbers**, from the runs' `loaded XX.ard` lines: Olympus (he) is world 11 (`goto=11,6,E` loads he07.ard), the
pc rooms are world 15 (`goto=15,4,E` loads pc05.ard). World 14 is not pc: `goto=14,4,0` asks for `xx05.ard`, which is
not in the index (183,386 invalid accesses from save 06, a timeout from save 05; folders `pc05` and `pc05-eotw`).

Sums of the perfcount lines from the jump on (the windows starting after frame 2,836). Every run below ended `stop`
with 0 invalid accesses. Folders under `runtime/autopilot/runs/vita/issue-369-1/`.

| Room (goto) | Save | Folder | vu1.runs | vu1.p17 | vu1.p19 | vu1.p20 | xa_tz_3020 / 3040 / xa_ex_2430 loaded |
| --- | --- | --- | --- | --- | --- | --- | --- |
| tz12 (5,11,0) | 06 Agrabah | `tz12` | 17,656 | 0 | 0 | 0 | no |
| tz12 (5,11,0) | 05 End of the World | `tz12-eotw` | 205,650 | 0 | 0 | 0 | no |
| he07 (11,6,0) | 06 Agrabah | `he07` | 519,485 | 0 | 0 | 0 | no |
| he07 (11,6,0) | 05 End of the World | `he07-eotw` | 519,501 | 0 | 0 | 0 | no |
| pc05 (15,4,0) | 06 Agrabah | `pc05-w15` | 8,796 | 0 | 0 | 0 | no |
| pc05 (15,4,0) | 05 End of the World | `pc05-w15-eotw` | 246,402 | 0 | 0 | 0 | no |

**Correction (#373).** All six requests used entrance 0. In each world's `.wdt` it belongs to room 0 on map 0.
The target maps are 6 (tz12), 4 (he07) and 4 (pc05). A matching `.ard` line confirms the room load alone.
For example, he07's old player sample (0, -20, -400) even matches a floor in he07 despite using another room's door.

Comparing the six logs after the target `.ard`, save 05 adds no `.mdls` file over 06. Only 06 reloads
`xa_ex_0050.mdls` in tz12 and pc05 (05 already loaded it before the jump). The following `xa_ex_` models
appear from both saves, grouped by room.

| Room | Shared model numbers after entry |
| --- | --- |
| tz12 | 2030, 2140, 2320 |
| he07 | 0040, 0050, 2020, 2110, 2120, 2130, 2150, 2280, 2290, 2330 |
| pc05 | 2050, 2120, 2150, 2160, 2340 |

These logs do not establish which story flags select the models. See the [door measurements](#room-doors-373)
and the fight below for separate evidence.

### P19 / P20 reached: the Stealth Sneak fight (0.0.265, 2026-12-08)

The trigger above came: the user's 0.0.265 log of Deep Jungle's Stealth Sneak fight (tz12, xa_tz_3020 loaded mid-room)
has `vu1` P20 at ~2,970 runs and ~393 ms a window, translated, on the game thread (14-19 pictures a second). P19 and
P20 now have native forms in `vu1_draw_rest.h` (natp-rest), `natp19=` / `natp20=` (default 1), checked with
`KH1_HOST_NATPCHECK=1` on a host proxy (the player's parts forced to the two programs with the pad line `fx parts`):
0 differences in position, ST, colour and F over 80,655 runs each, and no triangle the program draws left out. Details
and the readback half of the fight's cost: docs/gs-clut-readback.md, "Stealth Sneak". P17 is still not reached.

### Room doors (#373)

On 2027-01-01 all nine Vita3K runs of KH-Vita 0.8.331 recorded **zero P17, P19 and P20 runs**.
Use #369's save 06 pad and settings above with one `goto` per row. Two additional runs used the
save 05 pad to check differences in model loads. Logs are under
`runtime/autopilot/runs/issue-373-1/coordinator/<run>/`. All eleven stopped at frame 6,000 with zero
gate-reported invalid accesses. The emulator also logged 1,287 `EXC_BAD_ACCESS` lines across these runs.

The entrance table in each world's `.wdt` gives exactly these rows for the requested room
(`src/game/roomload.c`, `func_001124f8`). Each log confirms the request at frame 2,836 and the target
`.ard` load. XYZ is the first `view: player` sample during that visit whose Y agrees within one unit
with a floor at X,Z in the map's first collision mesh (`tools/host/collmap.py`, normal Y > 0.6).
This checks placement geometrically. The log does not report ground contact. For tz32 and tz33 the
first samples were higher, at (-194, -757, -552) and (633, -1154, -1190).

| Run | Room | goto W,R,E | Player X Y Z | Floor Y | vu1.runs | P17 | P19 | P20 |
| --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: |
| tz30 | tz12 | 5,11,30 | -1479 -106 -1096 | -106.58 | 368,135 | 0 | 0 | 0 |
| tz31 | tz12 | 5,11,31 | -683 -320 2002 | -320 | 761,788 | 0 | 0 | 0 |
| tz32 | tz12 | 5,11,32 | -329 0 -539 | 0 | 1,100,909 | 0 | 0 | 0 |
| tz33 | tz12 | 5,11,33 | 555 -495 -1188 | -495.31 | 1,230,894 | 0 | 0 | 0 |
| he12 | he07 | 11,6,12 | 0 -20 -400 | -20 | 513,485 | 0 | 0 | 0 |
| pc16 | pc05 | 15,4,16 | -1 0 -1547 | 0 | 209,138 | 0 | 0 | 0 |
| pc17 | pc05 | 15,4,17 | -1552 -400 17 | -400 | 500,767 | 0 | 0 | 0 |
| pc18 | pc05 | 15,4,18 | -1403 -1000 557 | -1000 | 407,418 | 0 | 0 | 0 |
| pc19 | pc05 | 15,4,19 | -4 -400 2495 | -400 | 479,444 | 0 | 0 | 0 |

Counts sum the ten complete 300-frame perfcount windows from 3,001 through 6,000 per route.
All 20 windows per run contain all three counters, also zero across the jump. Totals include excursions.
tz30 went to tz03 and back, pc17 went to pc06 and back twice, and pc18 went to pc06 and back once.

Initial model loads matched #369's save 06 in every room. Neither `xa_tz_3020` nor `xa_tz_3040` loaded.
**pc18 loaded `xa_ex_2430.mdls` on returning to pc05** (disc read at frame 3,842, motion set at 3,846).
Even the seven full windows from 3,901 through 6,000 recorded no P19 or P20. Loading the model alone
does not demonstrate that its effect ran. This return is a useful starting point for investigating the trigger.

**Save 05 comparisons.** The same first player samples and floor heights recurred at both doors.
The ten full windows per replay recorded 464,860 VU1 runs in `tz30-eotw` and 432,111 in `pc18-eotw`.
P17, P19 and P20 stayed at zero in all 40 windows, including the load and jump. The tz30 replay stayed
in tz12 and never loaded the extra `xa_ex_2460` seen on save 06. The pc18 replay returned from pc06
twice. The first return at frame 5,580 again led to a load of `xa_ex_2430`. The paths differed between
saves, so the comparison cannot isolate the effect of story progress.

For a repeatable fight measurement, the next input is an owner-provided save immediately before Stealth Sneak
or a suspected he07 or pc05 event. The fight log above already establishes P20 use. P17 still lacks a known trigger.
