# The road to 30 pictures/s, and to a port with no emulated PS2 left (2026-11-15)

The ordered plan. It replaces the unordered candidate list that closed "0.6.0 on the Vita" in
[native-plan.md](native-plan.md). Main is at `a20cfe50` (PRs through #93). Nothing was built or run for this
document: every figure is copied from a section of the docs and carries its file and lines.

**How to read the figures.**

- References: NP = `docs/native-plan.md`, S89 = `docs/native-plan-stages-8-9.md`, GF = `docs/gpu-fill-2.md`,
  TU = `docs/target-uploads.md`, GT = `docs/game-time.md`, DL = `docs/di-decal-lift.md`; `NP:5154-5162` is lines
  5,154 to 5,162 of that file as of this commit.
- "ms a window" is of the watchdog's 2 s window. "ms a picture" is that divided by the pictures in the window.
- **(arith.)** marks a figure worked out here from the cited ones (a division or a difference). It is not a new
  measurement and not an estimate of a gain.
- "not measured" means no Vita figure exists in the docs. No gain is estimated here; where a step has only a
  ceiling (the whole cost of the thing it attacks), it is called a ceiling.
- 30 pictures/s is 33.3 ms a picture. A stretch reaches it only when **every** thread's work a picture, its waits
  and its preempted time included, is under 33.3 ms (NP:4166-4167).
- Runs repeat to 0.1 pictures/s; a difference of 0.3 in both runs of a pair is real (NP:5128-5129).

## 1. Where each stretch stands

Latest Vita rate per stretch. Traverse Town is `tt_vita.txt frames=7000`, Destiny Islands `distart=1`, both with
`renderer=native fps=1 wide=1` and a pad script, so `gametime` is off (GT:85-89). The rate column is the newest
build that measured the stretch; the per-thread split was last published for 0.6.0 (NP:5168-5177) and is not
published for 0.6.83, so the "must come off" columns are 0.6.0's threads against 33.3 ms.

**Which place (2026-11-16, game-thread-tables.md):** on the owner's card `tt_vita.txt` without `goto=` loads a
Destiny Islands save (the Seaside Shack, then the island from frame ~4,284), so the "TT" rows below from such runs,
the "busier view" among them, are Destiny Islands' island; Traverse Town's First District is the same pad with
`goto=3,0,0` (pr99-review-fixes.md's `pr99-ttg*` runs, 27.8-29.0 pictures/s on 0.7.112).

| stretch (frames) | latest pictures/s (build; source) | ms a picture (arith.) | limiting thread | game thread: work a picture, to come off | GPU thread: CPU + wait for the GPU a picture, to come off | GS worker a picture |
| --- | --- | --- | --- | --- | --- | --- |
| TT: the save's room (3,030-4,070) | 29.5 / 29.6 (0.6.83; GF:231) | 33.8 | none: the 30 cap, the game waits 624 ms a window for the vblank (NP:5173, NP:5181-5182) | 0 | 0 | 0 |
| TT: First District, walking (4,450-5,700) | 26.2 / 26.1 (0.6.83; GF:232) | 38.2 | the GPU thread together with the GPU (NP:5183-5189) | 36.0 (arith.: walks 559 + code 1,246 over 50.2 pictures; NP:5170-5171): **-2.7** | 31.7 + 8.1 = 39.8 on 0.6.0 (NP:5186): **-6.5**; on 0.6.83 the wait is 268-275 ms a window (GF:232), 5.1-5.2 ms a picture (arith.), and the picture is 38.2: **-4.9** | 17.3 (arith.: run clock 869; NP:5157): 0 |
| TT: the pause menu (5,745-6,030) | 43.2 / 43.2, not capped (0.6.83; GF:233, GF:240-246) | 23.1 | none below 30; above it the game thread and the GPU thread (GF:245-246) | 0 | 0 | 0 |
| TT: First District, the busier view (6,560-6,950) | 19.1 / 19.1 (0.6.83; GF:234) | 52.4 | the game thread, the GPU thread level with it (NP:5192-5195) | 51.3 (NP:5194): **-18.0** | 49.7 + 3.7 = 53.4 (arith.: 1,859 of CPU work and 140 of wait over 37.4 pictures; NP:5194-5195): **-16.4** of CPU work with the wait at 0 | 24.6 (arith.: run clock 921; NP:5159): 0 |
| TT: frames 3,000-7,000 (the four above and the walks between) | 24.5 / 24.5 (0.6.76, `pendsame=0 pendunder=0`; TU:18) | 40.8 | mixed | | | |
| DI: frames 6,000-12,000 | 30.0 (0.6.83; GF:261-262) | 33.3 | none: the cap, vblank wait 623 ms a window (NP:5173) | 0 | 0 | 0 |
| DI: frames 4,000-6,000 (the room's load in it) | 27.5 (0.6.0; NP:5164) | 36.4 | not measured (no split is published for this stretch) | not measured | not measured; with `pendlazy=0` the submit there is 1,020 ms a window against 603 and the wait for the GPU 516 against 142 (NP:5220-5221) | not measured |
| DI: the horizon view (the beach, standing; the port branch's runs, 2026-11-15 / 16) | 17.5 (0.0.152), **18.5 with target uploads by id** (0.0.155; TU "pendid") | 54.1 at 18.5 | the GPU thread (1,959-1,962 of 2,000), the game thread close behind (1,741-1,790) | game 1,790 ms a window: walks 810 + code ~1,150 (0.0.152 split): **-15** a picture (arith.) | recording 905 + submit 1,093-1,113 a window (0.0.152/155; gpu-thread-0.0.140.md "The graphics thread at the horizon, whole"): **-20** a picture (arith.) | 976-1,091 ms a window, waiting ~1,060 for the GPU thread |
| DI: frames 4,500-5,000, the slowest stretch | 22.0 (0.6.0), 22.2 (0.6.61), 24.0 with `gametime=2` (GT:149) | 45.0 at 22.2 | **not measured**; it has stalls longer than `gametime`'s cap of 5 vblanks (GT:163-164) | not measured: -11.7 ms a picture in all (arith.), split by thread unknown | not measured | not measured |
| Fights (the Second District, the Dive's), the Gummi ship, other worlds | not measured on 0.6.x; the Second District's fight read 24.1-24.2 on 0.5.50 (S89:676-677) | | not measured; the Dive's finishers were GPU-limited at ~1 s a window of GPU waits (NP:3999-4001) | | | |

Three things the table says:

1. **The First District needs both threads cut.** The GPU thread and the GPU are 4.9 ms a picture over, and the
   game thread's own work (36.0) is 2.7 over on its own. A cut on one side alone turns into waiting on the other:
   #83 took 91 ms a window off the recording and the wait for the GPU rose by 85 at the same rate (NP:5187-5189).
2. **The busier view needs about a third off two threads at once**: 18 ms a picture off the game thread and 16 off
   the GPU thread. They are level (53.5 and 53.4 ms a picture), which is why the one switch that moved this stretch
   is the one that gives time back to both (`sndcore=1`, NP:5240-5244).
3. **Destiny Islands' slow stretch has no thread table at all.** Until it has one, no step can be aimed at it.

A player does not see the scripted rate in the First District: with `gametime` on (the default without a pad
script) it reads 24.5 against 25.2, 0.7 lower in both runs, cause not looked for (GT:143, GT:156-161).
2026-11-16: that 0.7 is the reading (the frame range holds the load's tail with the count on); read from the load's
end the two are within 0.1 (step 12).

## 2. What still runs through emulated PS2 paths in the default build

"Emulated" here means the port keeps a model of a PS2 component and feeds it the game's original packets or
instructions, instead of the game's data reaching the Vita's API directly. Costs are Vita ms of a 2 s window in
Traverse Town unless said; First District / busier view.

| piece | what is emulated | thread | measured cost | what replaces it |
| --- | --- | --- | --- | --- |
| **The GS worker** (`gsworker=1`) | the GS's registers and memory: every GIF packet, image load, CLUT load and local copy is run against a model of GS memory (gsregs.c, gsmem.c, pipes.c) | its own, core 1 | run clock 869 / 921; 853 in the save's room, 1,063 in the pause menu, 707 on Destiny Islands (NP:5156-5162). By op, last split on 0.5.0 (TT 3,000-7,000): `w_block` 358, `w_ppp` 145, `w_load_big` 109, `w_native_dir` 103, `w_load_gen` 77, by-reference blocks 147, the frame op 472 of which 358 is waiting; 1,098 without the wait (NP:2516-2526). Not split by op on 0.6.x. | stage 7 (section 5) |
| the frame's copy of GS memory for the GPU thread (`kh1_pipes_snap`, in the worker's frame op) | GS memory handed to another thread once a frame, because the GPU thread reads targets' words from it | GS worker | 74 ms a window on 0.5.0 (NP:2518); not measured since | goes when nothing on the GPU thread reads GS memory (NP:2489-2493) |
| **The DMA walks** | the game's DMA chains and VIF packets are walked tag by tag (dmawalk.c) and their payloads handed to the native renderers or the GS worker | game | 559 / 863; 634 in the save's room, 179 in the pause menu, 590 on Destiny Islands (NP:5170). By kind only for the First District on 0.5.0 (540 in all): the map's grid 129 + 133, renderer B's chains 14 + 24 + 132 (99 of the mesh's 132 booked to the VU1 hand-over), the frame's packet pool 40, the shadows 17, GIF sends 43.5 (NP:4366-4375). **By kind in the busier view: not measured.** | native calls from the game's own draw code, per sender (stage 6's pattern); step 4 |
| **CPU-written uploads into render targets** | every word the game uploads into a page a render target also covers (the texture stream through the slot at 0x3600, CLUTs staged at 0x3A00) is written into the target from the GS memory copy, in case something reads it as a target (TU:87-93) | GPU thread (submit) | 257 / 230; 0 in the pause menu, 179 over 3,000-7,000, 162 on Destiny Islands from frame 6,000 (TU:25, TU:47-49). 4.1-4.2 us a block, written or tested (TU:34-38). | a per-block stamp set by the GS ops that write the block (TU:56-59); step 2 |
| **The GS path's draws** (HUD, 2D, text, effects, particles) | primitives decoded from GIF packets through the GS register model, then converted from GS integers a vertex | GS worker, then GPU thread (recording) | recording: 246 / 247 on 0.5.0 for ~6,100 / ~5,600 ops (NP:4972-4974; rows `r_strip` 179 / 190 and `r_prim` 67 / 57, NP:4950-4953). On the worker: `w_ppp` 145 and the 2D GIF 86 of `w_block` (NP:2519-2520). Not measured on 0.6.x. | recording ops made from the builders' records (NP:2489-2491); step 8 |
| **The IOP sound driver** | the disc's driver, translated to C at build time, still runs as IOP instructions against the port's IOP memory and SPU2 model (550 M instructions in 139 s of Destiny Islands; S89:253-255); the SPU2 mix is the port's own C and NEON | sound tick thread; mix thread | tick 101-118 and mix 229-283 on 0.4.70 by stretch; the three sound threads 415-482 (S89:205-211). In Traverse Town on 0.6.0 the sound threads are ~445 (NP:5241); tick alone there: not measured. | none planned: the driver stays the disc's (S89:262-268); `sndcore=1` moves its cost off the two full threads (step 1) |
| **Renderer fallbacks** | | | | |
| - VU1 interpreter | none in the default build: every VU1 program has a native or translated form and none runs on VU1 (NP:5328-5330) | | 0 | |
| - P2 / P3 batches behind the eye, if `natp23eye=0` is taken as the decal fix | those batches back through the VU program and the GS path | game, GS worker | **not measured** (DL:114-115) | `natp23lift` made to work (step 6) |
| - translated (not hand-written) VU0 builders `func_001ab0e0`, `func_001b6910` | VU0 code run as translated C with flag emulation | game | Vita: not measured. Host profile: 21 % and 24 % of the game's rows in the two Dive fight stretches that use them (NP:3919-3922) | hand-written forms, a session each, only if a fight stretch needs it (NP:3928-3930) |
| - the Gummi overlays' five VU1 programs (wm.x / gb.x) | translated VU1 programs | game | not measured | track A of "Beyond speed" (NP:5366-5367) |

Not on this list because nothing is emulated: the main ELF's game code (6,982 of 6,988 functions byte-matched, the
other six checked; NP:5325-5327, NP:3781-3792), the map and object renderers' native draws, the SPU2 mix.

## 3. The steps, in order

Order: the measured, cheap gain first; then the two stretches under 30 in Traverse Town, GPU side and game side in
step with each other; then the stretch with no thread table. Steps 1-6 are the six pieces of work already under
way; 7-12 follow from what they leave. Every Vita test is two runs a side, alternated, read per stretch as "0.6.0
on the Vita" does (NP:5119-5120).

| # | step (branch) | serves | expected gain and its evidence | done when | depends on |
| --- | --- | --- | --- | --- | --- |
| 1 | `sndcore=1` as the default when the system core is not granted (`feat/sndcore-default`) | First District, busier view | **+0.7 / +1.0 pictures/s, measured**: 25.8 / 25.7 and 19.7 / 19.6 against 25.1 and 18.7 on 0.6.0 (NP:5209, NP:5240-5244); the same on 0.5.13, one run (NP:4147-4151). It is the only measured gain for the busier view. | the new default against `sndcore=3` in Traverse Town repeats the gain; one fight and one Destiny Islands run show 0 short buffers and no loss; the title and the Dive, where the worker is the busy side, do not lose (the reservation of NP:4150-4151) | nothing |
| 2 | **done (2026-11-16): main's upstamp (#101), on by default; the port branch's `pendid` (the same cut) measured it at the Destiny Islands horizon: uploads into targets 207 -> 150 ms a window, 17.5 -> 18.5 pictures/s, 0 differed (TU "pendid")**. Original row: target uploads by block stamp (`feat/upload-stamps`) | First District and busier view, GPU thread | **Ceiling 257 / 230 ms a window**, about 5 and 6 ms a picture (arith.), if no block is read or written (TU:24-25, TU:56-59). Gain not measured. A test that reads the block saves nothing: `pendsame` cost what the write did (TU:34-41). In the First District the saved CPU time becomes waiting for the GPU unless step 3 lands too (NP:5187-5189). | Vita pair: the "uploads into targets written by the CPU" line and the GPU thread's run clock fall, pictures/s is not lower in either run; the check mode reads 0 differed **on the Vita** (Vita3K cannot see a draw in a target's memory; TU:166-173); host picture hashes identical | nothing to build; step 3 to show as pictures in the First District |
| 3 | the First District's GPU time, with a GPU-thread cut (`feat/first-district-gpu`) | First District | Gain not measured. What is known: the frame-start wait for the GPU is 268-275 ms a window on 0.6.83 (GF:232); the picture is 4.9 ms over; a picture has 2.3 3D scenes because each shadow after the first ends and begins the 3D target, a store and load of 260,352 pixels of colour and of depth each time (1.39 M pixels loaded against 1.81 M shaded in a busier-view picture; GF:73-81), and ~210 us of CPU a scene for begin and end (NP:4564-4567). Depth load / store alone was tried and is not it (section 4, `dls`). | Vita pair: the `gpu waits` line at the frame's start **and** pictures/s both move, in both runs; host stand-in hashes identical on and off | pairs with step 2 or 7 (a CPU cut that does not become a wait) |
| 4 | **table in (2026-11-16, game-thread-tables.md): the busier view of frames 6,560-6,950 is Destiny Islands' island (world 1 room 0), not Traverse Town; its walks are grid P3 193 and renderer B's meshes 200 ms a window (4.7 and 4.9 ms a picture, 0.7.112); the First District's (`goto=3,0,0`) are B's meshes 302-389 (5.3-8.4); steps 13 and 14.** Original row: the DMA walks in the busier view (`feat/dma-walks-2`) | busier view, game thread | **Ceiling 863 ms a window, 23.1 ms a picture (arith.; NP:5170)**; the game thread needs -18.0. Gain not measured, and the walk by kind is not measured in this stretch: that table is the step's first product. The GPU thread is level with the game thread here (53.4 ms a picture), so walks alone show as pictures only up to the GPU thread's limit; they pay with steps 2, 7 and 8. | the `walk by kind` table for frames 6,560-6,950 is in the docs; Vita pair: the split's DMA walks and the game thread's work a picture fall; host digests and picture hashes identical | nothing to build; steps 2 / 7 / 8 to show as pictures |
| 5 | a profile of Destiny Islands' slow stretch (`feat/di-slow-stretch`) | DI 4,500-5,000 | No gain: a measurement. The stretch is 22.0-22.2 pictures/s with no thread split published and stalls over 5 vblanks (GT:149, GT:163-164); the room's load lies in 4,000-6,000 (NP:5164). | the stretch has its row of section 1 filled in (split, `rec/submit`, `gpu waits`, and what the stalls are), and a step for it is added below | nothing |
| 6 | the decals cut near the camera (`feat/di-decal-fix`) | Destiny Islands, correctness; keeps P2 / P3 behind the eye native | No rate gain. `natp23lift` clears one of four faulty pictures on the Vita; `natp23eye=0` clears all but sends the batches back to the GS path at a cost not measured (DL:91-104, DL:114-117). | the Vita's pictures at the four places of DL:91-96 are whole with `natp23eye=1`; if instead `natp23eye=0` becomes the default, its Destiny Islands rate and game-thread ms are measured first and entered in section 2 | nothing |
| 7 | a recorded command that points at its state instead of copying it. **Built (2026-11-16, `cmdptr`, on by default, `cmdptr=0` off; `feat/rec-state-ptr`, VPK 0.8.160; cmd-state-ptr.md): host picture hashes identical (52 of 52, TT); 56 % (host) / 63-64 % (Vita3K, First District and busier view) of draw commands point at the record before and keep its uniform slot, GXM calls -17 %; Vita pair (0.8.160, 2 a side): GPU thread -38 ms a window in the First District (submit -17), -16 in the busier view; recording unchanged; pictures/s +0.07 / +0.13, within the noise: the ~255 ms ranked here is not there** | busier view and First District, GPU thread (recording) | Gain not measured. Cost attacked: a new command is ~15 us and there are ~17,000 a window, ~255 ms (arith.), of a recording of 797 / 964 ms a window on 0.6.0 (NP:5087-5091, NP:5176). The busier view's GPU thread needs -16.4 ms a picture, 613 ms a window (arith.). | Vita pair: the `rec/submit` line's recording falls in both stretches; busier-view pictures/s rises together with step 4; host hashes identical | touches gxmrec and vitagl.c's submit (`c->k`, `c->d`): after steps 2 and 3 have merged, which edit the same files |
| 8 | **done (2026-11-16, `feat/gs-conv-worker`; [gs-conv-worker.md](gs-conv-worker.md)). Vita pair 2026-11-17 (0.8.220, 2 a side, First District): the GS ops on the GPU thread 160 -> 101 ms a window, the recording 618 -> 570 (-49 in both runs), the GPU thread -27 (the submit +22, of it +16 waits for the GPU); the GS worker +63 busy while still waiting ~355 for the GPU thread, the game's waits for it unchanged; pictures/s 26.0 on and off; the 3D target identical pixel for pixel. `gsconv=1` stays the default.** Original row: the GS path's state derivation and vertex conversion done by the GS worker as it puts the ops (`gsconv=1`, default; `gsconv=0` the old ops) | busier view and First District, GPU thread | **The split (the step's first product)**: of the GS ops' time on the GPU thread ~30 % was the conversion and ~70 % is the recorder (Vita3K, First District: 163 -> 116 ms a window, recording 362 -> 314; host qemu, the whole TT run: -31 %). On the console the GS path was 187 ms a window in the First District and 317 in End of the World r28 (0.8.0 play run, mapped by function), so **~55 / ~95 ms a window** are expected to move. Section 6's "`nt_mark` 99" is very likely a mis-mapped native op, not the GS path (gs-conv-worker.md). The recorder's 70 % is step 7's. | Vita pair: the `rec/submit` line's recording falls, the new `recording's GS ops` line's vertex parts go to ~0 and `the worker made` rises by less than the worker's wait; host picture hashes identical (**done**: TT 36 / 36, DI 22 / 22 hash lines and every GS digest identical on and off) | nothing |
| 9 | **ranked on the Vita (2026-11-16, game-thread-tables.md; 0.8.171 `fnprof`, 0.8.170 `vu0rtime=1`): at the island the skeleton ~6 and the model builder `b3870` 3.2-5.1 ms a picture, `func_0015fd20` ~3; in the First District the skeleton ~4 and `func_0015fd20` ~2 (steps 15 and 16).** Original row: the game thread's own code in the busier view | busier view, game thread | Gain not measured. "The rest" is 1,056 ms a window, 28.2 ms a picture (arith.; NP:5171), and has never been ranked in this stretch. Known rows from the First District on 0.5.0: the native effect builders (profile 10.1 %), the kept image loads 61 + 28 ms (NP:4376-4379). Stage 9 found no NEON conversion left (S89:614). | an `fnprof` ranking of frames 6,560-6,950 is in the docs with `vu0rtime=1`'s ms for the builders (never run in Traverse Town; NP:4394-4395); a step is added for any row over 2 ms a picture | step 4's table (so the walk and the code are separated the same way) |
| 10 | **measured, not worth it (section 4)**. Original row: the walk over the worker's records on the GPU thread (natjc's stub hashes) | busier view, GPU thread | Gain not measured. Cost attacked: ~110 / ~170 ms a window on 0.5.0, 43,000-47,000 stubs hashed a window to find a list found the frame before (NP:5097-5099). | Vita pair: the recording's "joins" part falls | natgrid's knowledge of unchanged cells: ggdrn's code, to be agreed first |
| 11 | **named and fixed (2026-11-16, `feat/gs-ops-srcsig`, VPK 0.8.210): `srchash` left ~2,400 blocks a window waiting for a texture's signature, and the GPU thread decoded them from the frame copy's notes (uploads into targets and the off-screen pass ~24 ms a window each dearer); `srcsig=1`, on by default, stores them on the GS worker (gs-ops-wait.md). Measured on the Vita 2026-11-17 (gs-ops-wait.md section 4): on 0.8.210 the cost has shrunk to ~530 decodes a window on the island and ~0 in Traverse Town; `srcsig` removes them, but no setting moves pictures/s (island 29.4 both ways, Traverse Town 25.4, five off 25.2). Done: cuts and `srcsig` stay on.** Original row: #77's five GS-ops cuts one at a time with `waitprof=1` | First District, busier view | **+0.3 / +0.35 pictures/s measured with all five off** (25.4 and 19.0-19.1 against 25.1 and 18.7; NP:5208, NP:5234-5239); which of the five makes the game wait is not known. | the one cut is named and fixed or turned off by default; pair repeats +0.3 with the worker's run clock still below 1,177 (NP:5208) | nothing; a Vita turn of 12 runs (gs-ops-wait.md section 3) |
| 12 | **cause named (2026-11-16, `feat/gametime-first-district`): the 0.7 is how the stretch was read, not a cost of the count.** With the count on a load's stalls are game time, so the route after the First District's load is 75-110 game frames later and frames 4,450-5,700 hold the load's tail. Read from the load's last disc read (`tools/vita/stretch.py`), the walk is 25.31-25.43 with `gametime=2` against 25.39-25.45 off; the 0.8.0 run's 133 dropped vblanks are its load and the stalls after it, 1 in 19 windows of play. The `gametime` line now counts the dropped vblanks that were in a load. **Vita pair 2026-11-17 (0.8.201, alternated): in the steady walk `gametime=2` reads 29.59 / 29.59 against the default's 29.68 / 29.61, no vblanks dropped; over the route after the load 25.36-25.43 against 25.03-25.17 (94 % of the game's speed against 84 %). Its drops are the loads, two stalls just before disc reads and the route's heavy stretch, where the default is at 65 % speed** (GT "The First District's 0.7 with the count on"). Original row: `gametime`'s 0.7 pictures/s in the First District | First District as a player sees it | 0.7 pictures/s lost with the count on, both runs; cause not looked for (GT:156-161, GT:172) | the cause is named; `gametime=2` reads within 0.1 of the scripted default in the First District | nothing |
| 13 | renderer B's meshes in the walk, by the objects renderer (`natobj=2`, native-objects-renderer.md O4 / O5) | First District (and the island), game thread | Gain not measured. Cost attacked: B's meshes are 302-389 ms a window in the First District, 5.3-8.4 ms a picture, 70-80 % of it the VU1 programs' native forms in natone's hand-over; 129-200 at the island (game-thread-tables.md) | a first Vita run of `natobj=2` in the First District (that note's `PART=natobj`) draws whole pictures; then a Vita pair shows the walk's B mesh row and the game thread's ms a picture lower, host picture hashes identical | the objects renderer's track; its first Vita run |
| 14 | a kept list for the map's translucent layer (grid P3) | the island (busier view and walk), game thread | Gain not measured. Cost attacked: grid P3 192-193 ms a window at the island, 3.3-4.7 ms a picture (0.7.112; 288 on 0.7.21), of which the checks and hand-offs ~176 (dma-walks-2.md "Not done") | Vita pair at the island: the walk's P3 row falls, pictures/s not lower; host digests and picture hashes identical | nothing |
| 15 | the model builder `b3870` at the island | the island (busier view and walk), game thread | Gain not measured. Cost attacked: `vu0rtime=1` on 0.8.170 times it at 187-221 ms a window, 3.2-5.1 ms a picture, its GIF sends 44-53 of it; 33-44 (0.6-0.9) in the First District (game-thread-tables.md) | first a profile inside the native form (`kh1_vu0rn_func_001b3870`) names its part; then a Vita pair at the island shows `vu0rtime`'s b3870 and the game thread's ms a picture lower, host digests identical | nothing |
| 16 | the skeleton's pass (motion: `func_001636d0`'s IK, `func_00164768`, their products) | both stretches, game thread | Gain not measured. Cost attacked: ~14-18 % of the game thread's running samples on 0.8.171 (`fnprof`), ~4.2 ms a picture in the First District and ~5.7-6.1 at the island (est.); the 4x4 products in it are already NEON overrides (stage 9), the passes around them are C | a ranking inside the pass (which bones, how many skeletons a picture) is in the docs; then a Vita pair shows the game thread lower, host digests identical | nothing |

Housekeeping that the steps' measurements need (no rate gain): the per-pass `subtime=1` lines read the wrong rows
because `host/vita/main.c:1713` declares `kh1_vita_stp_us[9][40]` and `host/vita/vitagl.c:120` defines it
`[9][ST_N]` (NP:5271-5277), still so at `a20cfe50`; and `hw_run.sh` polls a fixed 360 s after launch, which leaves a
short run's console idle (NP:5298-5306). Runs still owed from earlier PRs and not needed by any step above:
`objtex=0` under `gsworker=2` (NP:5228-5229), #86's switches one at a time (NP:5233), the fights' `vu0inl` /
`vu0rflags` / `vu0rclip` pair (NP:3994-3997).

**What the steps add up to, and what they do not.** First District: steps 1-3 address the GPU side's 4.9 ms a
picture; nothing above is aimed at the game thread's 2.7 ms there except what step 1 gives back from the sound
(its share on the game thread: 82 ms a window of preempted time against 219 without it, on 0.5.13; NP:4136, NP:4149).
Busier view: steps 1, 4 and 9 are the game thread's 18 ms, steps 2, 7, 8 and 10 the GPU thread's 16; the ceilings
of 2, 7 and 8 together are 230 + ~255 + 247 = ~730 ms a window (arith.) against the 613 needed, so those three must
deliver most of their ceilings or the busier view stays under 30 on the GPU thread. That is stated so it is not a
surprise later; it is not a forecast.

## 4. Tried and measured as no help (do not retry as they were)

| what | result on the Vita | why | source |
| --- | --- | --- | --- |
| `pendsame` / `pendunder` (target blocks not written when the target still holds the words, or under the shadow's sprite) | **0.7 pictures/s slower** in the First District (25.0 against 25.7), 0.5-0.6 slower in the busier view; exact (0 differed). Off by default. | a block tested costs what a block written did (4.1 against 4.2 us); the GPU thread does 40-50 ms a window more | TU:15-43 |
| `pendstamp` (a block compared once a GPU frame) | 0 blocks took it in either stretch (Vita3K); removed from the tree | a block is pending at most once in a GPU frame | TU:151-153 |
| `fragcut` (a shorter shader for the frame copy) | no gain: First District and busier view within noise; the pause menu 0.4-0.5 **higher** with it off, unexplained. On by default by judgement. | the stretches it could help are not limited by that shader | GF:249-254 |
| `dls` (no depth load / store where no pass needs it) | no gain: pictures/s, GPU thread and the wait for the GPU the same within the runs' spread; 194 of 516 scenes a window take it. On, exact. | the depth load and store of these small targets is not what the frame's start waits for | NP:4632-4635 |
| #77's GS-ops cuts (`cluthash clutlazy cpblk srchash kbpages`) as 0.5.32-0.8.0 had them | the worker's run clock 308 ms a window lower, **0.3 pictures/s lower** | `srchash` left blocks waiting that the GPU thread then decoded from the frame copy (~2,400 a window); the game's longer wait for the worker was the same chain. Fixed by `srcsig=1` (on by default); the cuts stay on | NP:5208, NP:5234-5239, gs-ops-wait.md |
| `gsworker=2` (the GS ops on the game thread, no worker) | 20.3 against 25.1 in the First District, 14.2 against 18.7 in the busier view | the game thread fills (1,939 and 1,949 of 2,000) | NP:5210, NP:5246-5249 |
| #83 (`statememo keymemo natfold natrecskip primfirst`) in the First District | recording 91 ms a window cheaper, pictures/s the same to 0.1 | the saved time became the wait for the GPU (407 against 322) | NP:5203, NP:5214-5217 |
| #85 (`objtex`) in the First District | GS worker 60 ms a window cheaper, pictures/s the same | the worker waits ~1,000 ms a window for the GPU thread | NP:5206, NP:5225-5229 |
| #86 (`pppref ldback qwake`) in the First District | game thread 46 ms a window cheaper, pictures/s 25.1 against 25.0 / 25.2 | the game thread is not the limit there | NP:5207, NP:5230-5233 |
| step 10, natjc's stub hashes (measured, not built) | the lookups cost 39 ms a window at the Destiny Islands horizon (P0 26, the map form 13; `jcplan` already skips 39,060 hashes), 2 % of the graphics thread; 25-40 ms on 0.0.146 | the ceiling is too small for a key carried through the worker's ops into the recording (step 7's code) | gpu-thread-0.0.140.md, main-merge-2026-11-15.md |
| precomputed draws, step 3 (a `SceGxmPrecomputedFragmentState` per texture) | not built: the textures' rebind on the short path is 0.8-0.95 us a draw, ~1 ms a window | nothing to save | gpu-thread-0.0.140.md "Step 3's measure" |
| `drawrep` (precomputed draws steps 1-2: a draw keeping the state before) | +3 pictures/s at the DI horizon on 0.0.147 (before main #96-#104); no change on 0.7.110 with main in. Off by default since 2026-11-16; its palette fix (a texture id with another palette rebinds) is in | the per-draw cost moved elsewhere (step 7's ground) | gpu-thread-0.0.140.md, pr99-review-fixes.md |
| `bgkeep` outside the pause menu | nothing: nothing is kept there | | GF:247-248 |
| cheaper renderer B hand-over (`natonekey` / `natonetpl`) | +0.2 pictures/s over 3,000-7,000 for ~12 ms a window | the GPU thread limited | NP:4235-4237 |
| a skipped draw (frame skip) | not built: an undrawn step would still cost ~24 / ~30 ms (estimate in the source) | the walk is a third of the step; `gametime` keeps the speed with every step drawn | GT:55-64 |

#83, #85 and #86 stay on: each does what it said to its thread (NP:5130-5132). They are listed so that the next cut
of the same kind is not expected to show as pictures in the First District by itself.

## 5. Stage 7 (retiring the GS worker): when it is worth it

It is not a step toward 30. Twice measured, moving the GS ops onto another thread costs pictures: 18.2 against 21.8
in Traverse Town on 0.4.30 (NP:2436), 20.3 against 25.1 in the First District on 0.6.0 (NP:5210). The worker is
today the cheapest use of the second core (NP:2500). What retiring it would return is small: the game's waits for
it are 192 / 79 ms a window (NP:5172) and the frame copies 74 (0.5.0; NP:2518). Its reason is the other goal: the
GS model is the largest emulated piece left (section 2).

It becomes worthwhile when **all** of these hold:

1. **Every stretch of section 1 is at 30 with the worker**, so the A/B can only tie, and a tie is a pass.
2. **The game thread has room for the GS ops.** With `gsworker=2` the game thread does 47.8 ms a picture in the
   First District (arith.: 1,939 ms a window at 20.3 pictures/s; NP:5210) against 32.7 with the worker (arith.:
   run clock 1,642 at 25.1; NP:5157), so the ops are ~15 ms a picture there today. The game's own work plus the ops
   must be under 33.3 with margin in the busiest stretch: about 14.5 ms a picture has to go from the two together
   in the First District (arith.), more in the busier view. Steps 4 and 9 cut the game's side; the ops' side is
   item 3.
3. **The ops that remain are small**, by the list of NP:2486-2494: the GS path's draws recorded from the builders'
   records and not from GIF packets through the register model (`w_ppp` 145 and the 2D GIF 86 ms a window on 0.5.0;
   step 8 is the first half of this); texanim's local copies (80); renderer B's uploads' bookkeeping (116, less
   since `objtex`); the image loads (`w_load_big` 109, `w_load_gen` 77) (NP:2519-2523). The ops must be split by op
   again on the current build first: no 0.6.x table exists.
4. **Nothing on the GPU thread reads GS memory**, so the frame copies can go: the uploads into targets come from
   stamps or sources (step 2), and targets read as textures come from their sources (NP:2491-2493).
5. **The measurement**: `gsworker=2` against `gsworker=1`, two runs each, on Traverse Town, Destiny Islands and the
   Dive ties or wins in every stretch (the switch is kept for exactly this; NP:2500-2502), with `objtex=0` under
   `gsworker=2` run once to show the worker-side cuts count there (NP:5228-5229).

Until 1 and 2 hold, work under the name of stage 7 should be item 3's pieces only where they also cut a thread that
is over 33.3 ms (step 8 does; the image loads and texanim do not, the worker has ~1,000 ms a window to spare).

## 6. The Destiny Islands horizon, 2026-11-16: where the 54 ms a picture go

From the port branch's 0.0.152 run (`subtime=1`, one 2 s window, 35 pictures; gpu-thread-0.0.140.md "The graphics
thread at the horizon, whole"), with 0.0.155's target uploads by id. 30 pictures/s needs both threads at ~1,000 ms a
window.

**Graphics thread (1,960 ms): recording 905 + submit ~1,095.** By size, the candidates:

| what | ms a window | step |
| --- | --- | --- |
| the draws' per-draw cost: ~17,000 draws, the port ~20 us each (matrices 7.2, texture + uniforms 4.2, program / pipeline / stencil / cull 3.3, checks 2.9, attributes 2.7) + vitaGL's call ~9.5 | ~500 | 7 (commands pointing at state) |
| the native chains' recording, `r_nat_chain` 238 + `r_nat_dir` 176 (inside: the matrices' fold 131, the batcher 140, the joins 101, the records' assembly 65) | ~414 | 7 / 8 |
| the GS path's recording, `r_strip` 130 + `nt_mark` 99 + `r_prim` 54 + `r_state` 53 | ~336 | 8 |
| uploads into targets after upstamp / pendid | ~150 + 24 block lists | 2 (done) |
| the call list 89, `end: flush` 61, texture bind and palette 69, a scene's first draw 37, the frame-start wait 35, vertex copy 33 | ~320 | not attributed to a step |

**Game thread (1,750-1,790 ms):** the DMA walks 810 and the game's own code ~1,150 (0.0.152's split). Step 4's and
9's "busier view" is this room (the island): its walk by kind is in game-thread-tables.md (grid P3 and B's meshes
first), and the current build's `fnprof` ranking is that note's Vita batch. Even with the
graphics thread at half, the game thread holds this view near 20 pictures/s.

**Order proposed from here** (to agree with main): (a) step 9 / step 4's tables for the DI horizon (a measurement,
no build); (b) step 7 on the per-draw cost, the largest single block of the graphics thread; (c) step 8 for the GS
path's recording; C4 back on with main's fix (a6f301c) to be checked at the horizon (its cut batches were the broken
picture of 0.0.148-0.0.151).

## Keeping this current

When a step's Vita pair is in, update its row and section 1 with the new figures and their source, move a step
that measured as no help to section 4 with its reason, and add steps at the end with the same five columns. The
long write-ups stay in their own files; this one holds only the order and the references.
