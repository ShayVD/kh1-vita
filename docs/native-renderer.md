# The native renderer (2026-10-30)

Port code, not game code: nothing here changes kh1.elf or src/. The goal is a steady 30 fps in Dive to the
Heart on a Vita (15.7 on main 9c32dca), by drawing from the game's own records with the GPU's vertex shader
instead of running the VU1 programs on the A9 and decoding their GIF output on the GS worker. renderer-spec.md
section 5 ("Mapping to a modern API") is the plan's outline; this file is how the port gets there in stages,
each behind `renderer=native` in config.txt with the GS path as the fallback and the default.

## Where the time goes today

One draw of renderer B or A, end to end (vita-build.md "The VU1 programs on the Vita, timed" and the later
speed sections):

1. **Game thread**: VIF1 unpacks the chain's records into VU1 memory, then the translated VU1 program (vu1.c /
   vu1_nat.h) transforms every vertex: a 4x4 matrix, 1 / w, STQ x Q, the cross product for the ADC bit, FTOI4,
   and writes a GIF packet. In the Dive this is ~750-1,000 ms of A9 time per 2 s (P0 the map's strips over half,
   P13 skinned characters late in the run, P11 / P18 ~160-260 ms, P4 ~100 ms).
2. **GS worker**: each XGKICK's packet is walked tag by tag (gsregs.c), every vertex through the register file,
   gsmem's draw bookkeeping, and pipes.c's primitive assembly.
3. **GPU thread**: every vertex converted again (vertex.h `kh1_vertex_of`), batched per triangle (batch.c),
   then recorded into GXM calls.

The native path removes 1's arithmetic, 2's per-vertex work and 3's per-vertex conversion for the programs it
knows: the game thread only copies the records it was going to read anyway, and the GPU does the transform.

## Stage 1: P18 (this branch)

P18 is renderer B's rigid, flat-coloured, back-face-culled program (renderer-spec 2.3): Sora and most of the
Dive's B models. Its record stream (renderer-spec 2.3, vu1_nat.h `nat_18`): op 0 loads a matrix into slot 0 / 1
/ 2 (vf05-08 / vf12-15 / vf19-22), op 1 is a GIF tag and n vertices of (normal with the slot in w, position,
STQ), anything else ends the run. A census of the Dive to frame 7000: vi12 always 0x0ff0 (F 255), vi13 0x8000
(the cull on), vi14 1, the tag NREG 3 FLG 0 REGS STQ / RGBA / XYZF2, p.w always 1, t.z always 1; ~4 matrices and
~12 records a run, ~4.4 vertices a record, a slot often reloaded mid-run.

**The flow** (natdraw.h has the payload):

- vu1.c `start_run`: with `kh1_vu1_draw` set and the program P18, `nd_18` (host/port/vu1_draw.h) parses the
  stream instead of running the program. It copies each matrix as loaded (VU column order) and each vertex's
  position, STQ and matrix index (a slot's matrix from before the run is taken from the VF registers), then
  hands one payload to `kh1_vu1_draw`. It writes the last loaded matrices back to the slots (the next run may
  draw with them) and leaves the program at its idle PC. Anything it does not expect (p.w not 1, more than 32
  matrices, a full buffer) returns 0 and the real program runs, so a wrong guess costs speed, not a picture.
  What it does not write: the program's output area, vf26-31, ACC, Q, vi01-07. Nothing in the Dive reads them
  between runs (the next run's set-up writes them), but a program that does would differ: that is the first
  thing to check when a scene draws wrong with native on and right with it off.
- dmawalk.c `path1_draw` queues the payload on the GS worker (`w_native`). gsregs.c `kh1_gs_native_run` does
  per record what the GIF tag would have (PRE writes PRIM, the draw is counted in gsmem with the scissor as
  its extent), so gsmem's targets, the CLUT and texture bookkeeping and the frame's draw counts stay as they
  were, and calls pipes.c's hook.
- pipes.c's recorder takes the run as it takes a strip's primitive state (`prim_state`), then queues one
  `r_native` op for the GPU thread: `kh1_nat_tris` lists the triangles, `kh1_nat_fold` folds the screen
  mapping into each matrix, `kh1_cmd_native` makes one draw command with the matrices in the uniform ring.
  One run is one draw: native commands are never batched with others (yet).
- gxmrec.c picks the native vertex program (KH1_VERT_NAT + the usual variant), gxm.c uploads `u_m` (4 rows a
  matrix, up to 32) and sets the cull mode for the draw.

**The vertex shader** (shadergen.c): `clip = F . (x, y, z, 1)` with F = N x M from `kh1_nat_fold`: N is
vertex.h's mapping of a GS XYZ to the target (XYOFFSET, the half pixel, the margin and scale, 2 / w - 1) and
depth.h's Z scale, as a matrix applied before the divide, so the GPU's divide by w gives the same place as
P18's divide then the GS path's mapping. z is clamped to 0 .. w (the GS clamps Z; a GPU would clip). The
GPU interpolates STQ perspective-correctly and the fragment shader's S / Q divide is unchanged, which is the
GS's per-pixel result for P18's STQ x Q.

**The cull**: P18 drops the triangle ending at vertex j when the cross product of its last two screen edges,
the operands swapped by the parity (h[3] + j) & 1, has a negative z. `kh1_nat_tris` lists the even ones with
their first two vertices swapped, so every triangle drawn is kept when cross(p1 - p0, p2 - p0) >= 0 in window
coordinates with y down, and the GPU's cull mode does the rest. `natcull=` picks it: 1 (CCW, the default), 2
(CW), 0 none. Which of GXM's modes matches is **not checked on hardware**: if Sora shows his inside (or
vanishes), try `natcull=2`; `natcull=0` draws both sides (the safe fallback).

**What differs from the GS path, by design**: positions are not truncated to 12.4 (within 1/16 GS pixel:
tests/host/natdraw_test.c), Z is not truncated (within one Z step), a triangle crossing w = 0 is clipped by the
GPU instead of being drawn by the GS from its wrapped coordinates (P18 has no clipping: such a triangle was
garbage on the PS2 too, and the Dive has none in view).

**Checked**: tests/host/natdraw_test.c (the fold against the GS path's vertex at two scales, Z24 / Z16 and an X
shift; the winding rule against P18's ADC at both parities; the triangle list), shadergen_test (the 7 native
variants read back and run: F x position, the clamp, the attributes passed on; the "mi" input at pad[0]), and
the host GPU stand-in (gxmcheck, tests/host/gxm_mock.c, now with clipping, perspective-correct attributes and
the cull) on the Dive side by side with the GS path (below). **Not checked**: SceShaccCg compiling `u_m[(int)
r1.x]` (if it refuses, the log says `native variants failed` and renderer=native turns itself off), the cull
mode on hardware, the frame rate.

**What stage 1 can gain**: P18 is ~160-260 ms of VU1 time per 2 s in the Dive (with P11), out of ~750-1,000,
plus its share of the GS worker's and the GPU thread's per-vertex work. It is the smallest of the three and was
picked first because its records are the simplest; it proves the path (parse, payload, fold, shader, cull) the
others reuse. Expect a few fps at most from it alone.

**The GPU is now the limit (s151b, 2026-10-30)**: the Vita log at 16.09 fps shows the SGX's work taking close
to the whole ~31 ms frame with every core waiting on it (the start-of-frame wait 7.4 ms), at the top GPU clock.
The native path as it stands moves work from the A9 to the GPU (a heavier vertex shader, one draw command and
one uniform upload a run where the GS path batched many runs' triangles together), so stage 1 alone is not
expected to raise the Dive's frame rate and could lower it. What the GPU spends its frame on (scenes and
render-target switches, overdraw from the full-screen passes, readbacks) has to be measured first; the
native path's own part is to keep its draws few (stage 5's batching, moved ahead of the other programs if
draw count shows up) and its vertex work small.

**On a Vita (native1, 2026-10-30)**: the native variants compiled (SceShaccCg took the indexed `u_m`), the log said
`renderer: native`, and ~3,700 P18 runs per 2 s were drawn by the GPU's transform in the Dive. P18's CPU time per 2 s
fell from ~216 ms (GS path, an earlier log) to ~59 ms (the parse, still counted as P18's runs). The Dive's steady
stretch (frames ~5,100-6,550) ran at 31.4 frames/s (~15.7 pictures/s, against 16.09 for s151b on the GS path): no
gain, as expected while the GPU is the limit (the start-of-frame wait ~540 ms per 2 s, the same as before). The GS
worker was busy ~2.27 s of 2.4 s there and waited 627 ms on the recording (the GPU thread). The picture looked right
(Shay, by eye: the default natcull=1 is GXM's matching cull mode).

**The GPU's frame cut (2026-10-31, host-measured only)**: vita-build.md "The GPU's work in the Dive". The ~31 ms
was mostly the SGX's tile loads and stores: 21 scenes a picture on the 3D target, one for each particle draw
(their texture uploads split the scene), ~70 MB of tile traffic. On the host's stand-in that is now 6 scenes and
~13 MB with the same pictures, and the present no longer copies or clears. With the GPU off the critical path the
Dive should become CPU-bound at ~18-20 pictures/s (the game thread's ~51 ms of work a picture in native1's log),
so the stages below, P0 first, are what is left between that and 30. The native path's own draw count matters
less now that scenes, not draws, were the cost.

## Stage 3 first: P0, the map's strips (2026-10-31, host only)

Moved ahead of P13: P0 is the game thread's biggest program in the Dive (~570-700 ms per 2.4 s on a Vita, native1's
log), and with the GPU's frame cut (vita-build.md "The GPU's work in the Dive") the game thread is expected to be
the limit. On with `renderer=native` (config.txt), `natp0=0` keeps P0 (and P4) on the VU1 programs with P18 still native;
host `KH1_HOST_NATIVE=1`, `KH1_HOST_NATP0=0`. P4 (below) goes with it.

**The flow** is P18's (above) with a payload of its own (natdraw.h, program 0):

- vu1_draw.h `nd_0`, at P0's batch entry (00c or its idle 04e): one batch is one record: the GIF tag (NLOOP n, PRE
  PRIM), then per vertex the position and its strip flag word, ST already divided by 4096, and RGBA already
  scaled by vf31 and truncated as P0's ITOF0 / MUL / FTOI0 do (a few operations a vertex, where P0 runs its whole
  transform, clip test, divide and cross product). One matrix: the screen matrix (vf01-04) times the clip one
  (vf13-16), so x / w, y / w and z / w are the VU's after its divide. F is the I register (P0's MULI.w). The run
  leaves qw48.y (the clipped fans' PRIM, from the tag's w) and the idle PC, as P0 would.
- pipes.c: consecutive P0 runs with the same matrix and header join one recorder op (a map object's batches;
  any other recorder op, a new PRIM or a state change ends it), so the Dive's frame has ~57 draws instead of 253
  (the GS path batches to 41).
- natdraw.c `kh1_nat_tris0` lists each batch's triangles twice over: those P0 back-face culls (flag bit 0x20),
  for a draw with the cull mode, in the one winding rule P18's use (P0's product is -cross(p1 - p0, p2 - p0) x the
  flag's sign), and the double-sided ones (0x02 only) for a draw with none. A flag word whose low half is 0 draws
  nothing (the strip's restart).

**Two shader changes**, both only for native draws:

- **Colour straight across the screen** (drawstate.h `lin`): the GS interpolates colour and fog linearly in
  screen space; a GPU with a real w interpolates every varying with perspective, which brightened P0's lit floor
  by up to ~13 levels. With a texture, the native vertex shader passes colour and fog times w and w in tc.w, and
  the fragment shader divides them back (a perspective-correct interpolation of a x w, over one of w, is the
  screen-linear a). P18's flat colour is unchanged by it.
- **No z clamp for P0** (the matrix index's bit 7, `pad[0] = 0x80`): P18's z is clamped to 0 .. w (the GS clamps
  Z). P0 clips at its near plane instead, and a clamp at a vertex behind the camera (w < 0) made z negative along
  the clipped edge, which then lost the floor in front of the camera (a black wedge in the picture). Unclamped,
  the GPU clips at 0 <= z <= w, the nearest P0's Z can be. The GPU's frustum clipping stands in for P0's clipper
  (Sutherland-Hodgman over its guard box, as fans): the triangles P0 drops or clips are drawn whole and clipped by
  the GPU. 2026-11-10 (native-plan.md "tw01 after gb.x: P0 / P4 and the near plane"): not at z = w, which is P0's
  near plane (its GS Z is 2^23 (w - z) / w): Vita3K clamps depth there instead of clipping, so a batch across that
  plane is clipped on the CPU and one wholly behind it dropped (`natp0near=7`, the host's default).
  The Vita's own GPU draws tw01's view right without it (the same picture pixel for pixel), so the Vita build's
  default is 0; Vita3K runs that build, so it needs `natp0near=7` in config.txt for the right picture.

**P4** (renderer A without the back-face test: the double-sided map meshes and the sky, ~120-160 ms per 2.4 s)
takes the same path (`nd_0(pc, 1)`: entered at 00c or its idle 045, every drawing flag word to the double-sided
list, the clipped fans' template left alone as P4 leaves it). `natp0=0` turns both off. KH1_HOST_NATCHECK covers it:
to Dive frame 7000, 22,876 P4 runs, no triangle drawn by P4 alone, colours / ST / F equal.

**Checked on the host**:

- `KH1_HOST_NATCHECK=1` (vu1_draw.h `nd_0_check`): P0 runs as the program and each batch's output is compared
  with the payload. Over the Dive to frame 5200 (180,000 runs): every vertex's colour, ST and F equal; of 7.8 M
  triangles, 1.97 M drawn by both, 5.15 M by neither, 625 by the program alone (each a sliver under 0.1 pixel
  whose sign the 12.4 positions round the other way), 0.67 M by the native lists alone (those P0 drops or clips
  at its guard box; the GPU clips them).
- natdraw_test `tris0` (the rule on 2,000 random triangles with each flag), shadergen_test (the native variants'
  w products), make test.
- Pictures (gxmcheck, the GPU stand-in, which now also clips at z <= w and a guard band): frames 5101 / 5103 of
  the Dive against the GS path's GPU picture: ~29 % of pixels differ, by ~6 levels on average, 306-355 pixels by
  more than 32 (texel picks where the positions are not truncated to 12.4, and the floor's near edge where P0's
  clipper interpolated colour in clip space). Frame counts the same: 5,652 triangles drawn against 5,294, the
  fragments 1,450,868 against 1,450,846.
- Host instructions, callgrind over frames 5000-5060 (one thread, trace 5): 3.69 G with the GS path, 2.09 G
  native. P0's translated program was 1.74 G of it; nd_0 and the hand-off ~0.14 G. The GS worker's kick decode
  (w_kick) 636 M to 310 M.

**Not checked**: anything on a Vita. SceShaccCg compiling the new forms (`col / tc.wwww`, `step`), whether the SGX
clips at z <= w as the stand-in does (if it clamps instead, geometry right at the camera would show where P0 clipped
it), the frame rate. If the map looks wrong with renderer=native, `natp0=0` is the first switch to try.

**First Vita runs (2026-10-31): the floor (P0) and the Keyblade (P11) did not show; fixed.** Their draws are the
lin ones (mi's bit 7 with a texture): the vertex shader hands over colour x w for the fragment shader to divide by
w, and that went through a COLOR0 varying, which the Vita's GPU clamps to 0 .. 1, so the divided colour came out
near black. The logs refused no shader and skipped no draw; P18 (w 1) and P10 (untextured) drew right, P0 and P11
did not, in the runs with each on. Now (shadergen.c) a native textured vertex shader writes its colour to TEXCOORD3
and every native textured draw is lin (cmdbuf.c `kh1_cmd_native`; P18's w is 1, so its divide changes nothing).
The stand-in (gxm_mock.c) now clamps a COLOR varying the same way: with that, the build before the fix draws the
Dive's 3D target at frame 4999 without the floor, and the fixed build draws it identical to the unclamped picture,
as are all 84 renderer=native pictures of the Dive (7,000 frames). shadergen_test checks that neither a native
textured vertex shader nor a lin fragment shader uses a COLOR varying for it.

The x86 stand-in had missed it, and so had an ARM build of it (`python3 -I tools/vita/build.py --linux-arm --gxm`,
out/armlinux/kh1-arm-gxm under qemu-arm: 48 of 84 pictures differ from x86's by float rounding, frame 4999's 3D
target in 4,121 pixels, 11 by more than 32 levels), as neither clamped.

### P11 too (2026-10-31, host only)

P11 (renderer B's unlit models with a near-plane cull and a guard band: the Keyblade and other held or field
objects in the Dive) has P18's record stream and output word for word, so `nd_18(pc, 11)` hands its runs over in
P18's payload with program number 11. The recorder (pipes.c r_native) draws it as P18 but with mi's bit 7 and
KH1_NAT_LIN, so z is not clamped and the GPU clips where P11 dropped every triangle with a vertex in front of its
near plane (w < 1) or off the guard band. The run's colour and F are constant, so the screen-linear colour of
KH1_NAT_LIN changes nothing there. `natp11=0` / `KH1_HOST_NATP11=0` keeps P11 on the VU (with the rest native).

Checked on the host (gxmcheck, renderer=native, dive_en.txt, a picture every 500 frames to 6999): 12 of the 14
pictures are identical to the P0 / P4 native build's; 6499 and 6999 differ in 201 and 276 pixels, along the
Keyblade's edges (the GPU's own rasterisation of the triangles the GS path drew). Not checked on a Vita. In the
qemu-arm timing of the Dive (vita-build.md "P12 as hand-written C") P11 was 4.2 s of ~75 s of VU1 run time.

### P10 too (2026-10-31, host only)

P10 (the shadow pass's untextured strips under the characters) goes over in the same payload as program 10
(vu1_draw.h `nd_10`): matrix records of 4 qwords, a position a qword (w the slot), no back-face test or ADC, so
every triangle is drawn with no cull, ST 0 (the PRIM has no TME). The colour is not in the run's VU memory (TOPS is
at 0 every other run, over qw0-1): it is the RGBAQ P10's set-up run (from 000, still run by the program) kicks from
qw1, so start_run keeps qw1 then (`nd_10_setup`). The first try read qw1 at the strip run and drew Sora's shadow in
the floor's colour. Runs of fewer than 3 positions are left to the program. `natp10=0` / `KH1_HOST_NATP10=0` keeps
P10 on the VU.

Checked on the host (as for P11): 11 of 14 Dive pictures identical to the P11 build's; 4999, 5499 and 6999 differ in
46, 72 and 98 pixels along the shadows' edges. In the qemu-arm timing P10 was 6.6 s of ~75 s of VU1 run time.
Not checked on a Vita.

Host instructions with everything above native (P0, P4, P10, P11, P18; callgrind over frames 5000-5060, one thread,
trace 5, as for P0): 1.75 G, against 2.09 G with P0 alone native and 3.69 G on the GS path.

### P13 too: the skinned models (2026-10-31, host only)

P13 (renderer B's skinned, flat-coloured, back-face-culled program, and the
biggest VU1 program on the Vita's game thread in the Dive: 542 ms per 2.4 s in the floor-fix log; in dive_en.txt's
pictures it draws Sora in the stretches around frames 3000-4000 and 6700-7500) goes over in P18's
payload as program 13 (vu1_draw.h `nd_13`, from 006). `natp13=0` / `KH1_HOST_NATP13=0` keeps it on the VU.

- **The stream** is P18's plus the skinning records (renderer-spec 2.3 "g & 1"): op 0 with w 1 sets the palette's base
  (vi06), w 2 or more loads nothing, op 2 starts the index stream (vi08 / vi09: the word to read next, which carries
  across groups and runs). A vertex is (-, -, -, k), k pre-weighted positions and STQ; each position's matrix is the
  next index (0 / 1 / 2 a slot, 0x100 + j the palette's entry j, which the program loads into slot 2, so a later
  index 2 means that entry). nd_13 walks it the way nat_13 does, on copies of the slots, and writes back what the
  run leaves: the slots, vi06 / vi08 / vi09, I (2046) and the idle PC.
- **One bone** (69 % of the Dive's P13 vertices): the position (xyz / weight) and its matrix go to the GPU, as P18's.
- **More than one bone** (31 %): summed on the CPU in plain float (c = sum M_i x p_i, the clip-space point the
  program divides), then handed over in a bone's space: v = M_a^-1 x c, position v.xyz / v.w with matrix a (since
  the first Vita log, a = one reference a run: below). The GPU's M_a x (v / v.w, 1) is c / v.w, the same screen
  place; v.w is the weights' sum (1) because every bone matrix of a model shares its projection, so the GPU's w and
  the perspective-correct STQ are the program's too.
- **One reference a run (2026-10-31, after the first Vita log)**: the summed vertices of a run are all handed over in
  one matrix's space, the first summed vertex's first bone (M_r), through Q_i = M_r^-1 x M_i made once per matrix a
  run (in double, kept as floats): a vertex is then k float matrix products and one reciprocal, with no double
  arithmetic (it was M_a^-1 x c in double, three double divides, per vertex). In the Dive a run has ~6 matrices,
  ~3.4 of them used by summed vertices, and ~0.5 new references (KH1_HOST_NATCHECK: the same counts and positions as
  before, worst 1.01 sixteenths).
- **The ADC**: P13's back-face rule is P18's (the parity from the record's w), so `kh1_nat_tris` lists it and the
  GPU's cull mode does the rest. Its guard band (a vertex off x / y 0..4092 or z / 4096 off 0..4092 drops the
  triangles that end at it) is the GPU's clipping instead: pipes.c draws program 13 as P11 (mi's bit 7, KH1_NAT_LIN, z
  not clamped).
- **Joined draws** (pipes.c `nat_hook`): a P13 run whose colour, F and cull match the open P13 op's joins it, its
  matrices appended (up to 32 in all) and its vertices' indices moved past the op's; a new PRIM, any state change or
  a full op still ends it. Without this each run was its own draw: the Dive's pictures went from 52 / 139 draws (GS
  path) to 264 / 350; joined, 94 / 180, with identical pictures.
- **Falls back to the program** for an influence count of 0 or over 8, more than 32 matrices, a matrix with no
  inverse, v.w not positive or a full buffer (none seen in the Dive).

Checked on the host:

- `KH1_HOST_NATCHECK=1` now covers P13 (`nd_13_check`): the program runs, and each vertex's screen position from the
  payload (its matrix x its position, divided) is compared with the program's XYZF2, and each triangle's ADC with the
  cull rule on the program's own 12.4 positions. To Dive frame 8000 (dive_en.txt, en.iso): 196,000 runs, 8,685,473
  vertices (2,760,075 summed on the CPU); every drawn vertex within 1.01 sixteenths of a pixel of the program's
  (the FTOI4 truncation), Z within one step; triangles drawn by both 2,541,733, by neither 2,207,319, by the program
  only 5,314 (slivers: cross products of 1-27 in 12.4 units, whose sign the rounding decides), by the native lists only
  6,743 (off the guard band: the GPU clips them). The ARM build under qemu-arm prints the same counts.
- Pictures (gxmcheck, renderer=native, a picture every 250 frames to 7499): the 22 without P13 are identical with
  natp13 on and off; the 8 with it (frames 3249-3999 and 6749-7499, Sora) differ in 721-8,489 pixels, 17-125 of them
  by more than 32 levels, scattered along edges (positions no longer truncated to 12.4). By eye the same.
- Host instructions (callgrind over frames 7000-7060, one thread, trace 5, renderer=native, Sora on P13): 2.35 G with
  natp13=0, 1.04 G with it on. P13's translated program was 0.49 G of that and its share of fin / fo ~0.4 G; nd_13
  costs 0.10 G. On the Vita P13 already runs as hand-written NEON (vu1_nat.h nat_13, ~40 % fewer instructions than
  the translation), so its saving there is smaller than the host's; the GS worker's kick decode for it goes too.

**On a Vita (2026-10-31, Shay's logs, renderer=native, latewait=0)**: Sora looked right. Where P13 draws (Dive frames
~4,900-5,450) the GS worker was busy ~1,650-1,900 ms per 2.4 s with nothing else changed (2,200 before) and the game
no longer waited for it; but P13's own time on the game thread was still ~470-740 ms per 2.4 s (the program's, NEON,
was ~740), ~60 us a run where the qemu-arm timing gives ~20 (P0 ~37 on the Vita, ~21 in qemu). So the parse costs far
more on the A9 than qemu suggests; the change above takes the double arithmetic out of the vertex loop, and the
`native renderer:` line now gives the time spent handing payloads to the GS worker (`handing them to the GS worker N
ms (P13's M ms)`), the rest of P13's time in `vu1 programs:` being the parse. Under qemu-arm (frames 0-7300, one
thread, KH1_HOST_CLOCK=1) P13 native was 6.2 s in all (2.5 s of it the hand-off, which on the host runs the GS worker's
side inline) against 19.8 s for the NEON program with its kicks.

**The hand-off line on a Vita (2026-10-31, PR #200's build, Dive frames ~3,700-7,700)**: P13 ~600-720 ms per 2.6 s
window, of it only ~40-60 ms handing payloads over: the parse is ~640 ms (~55 us a run of ~42 vertices, ~1.3 us a
vertex, ~580 A9 cycles), the one-reference-matrix change no faster there. Not the sound threads taking the game's
core: with `sndcore=2` (sound pinned to the third core) P13 was the same 600-680 ms, and the frame recording on that
core then made the GS worker wait 0.9-1.8 s a window (10-14 pictures a second): leave sndcore unset. Then (same date):
the summed vertices' products in NEON (`vmlaq_lane_f32`, not fused: the scalar sum's roundings in another order; NATCHECK
to frame 8000 gives the counts above unchanged on the host's scalar path and on qemu-arm's NEON one), a palette entry
loaded into slot 2 not copied again when it is the one there already, and the `native renderer:` line's `N P13 runs
handed back to the program (M ms)`: the runs nd_13 gave up on, and their time (the parse that gave up, then the
program's), so the parse's own share of `vu1 programs:` P13 is that line's P13 time less the hand-off and this.

**latewait (2026-10-31)**: two of those runs had `latewait=1` in config.txt (the mod menu's "Frame catch-up: Off",
saved there before the first of them; the menu writes only the values it shows, so it was set from the menu at some
point, not by a bug): the game thread then waits for a vblank every frame, ~700-800 ms per 2.4 s in the Dive, ~13
pictures a second where latewait=0 gives ~15-16. Keep it at 0.

Not checked on a Vita: the GPU's cost of one draw a P13 run (each with up to 32 matrices) where
the GS path batched them; the Vita log's `native renderer:` line now also counts P13's vertices and the summed ones.
If Sora looks wrong with renderer=native, `natp13=0` is the switch to try first.

### P13's two-bone vertices on the GPU (2026-11-01, `natskin`)

What was still CPU skinning after "P13 too": every P13 vertex with more than one bone was summed in nd_13 (Q_i =
M_ref^-1 x M_i per matrix in double, then k NEON products and a reciprocal a vertex), and every matrix of a run was
converted from VU floats (fin) as it was listed. Shay's 2026-11-01 Vita log had P13 at ~940 ms per ~8.8 s window
(~255 ms per 2.4 s, ~1.1 us a vertex, 32 % of the vertices summed).

With `natskin=1` in config.txt (`KH1_HOST_NATSKIN=1`; **off by default** after the Vita A/B below, natskin=0 being the
old path):

- **The payload** (natdraw.h `KH1_NAT_SKIN`): P13's records carry bit 16 in word 3 and 3 qwords a vertex:
  (x1, y1, z1, mi1 | mi2 << 16), (s, t, q, w1), (x2, y2, z2, w2): both bones' pre-weighted positions exactly as the
  program reads them (w the weight) and their matrices' indices in the run. A one-bone vertex has its raw position
  (w its weight: no divide on the CPU now) and a zero second position; a vertex with 3 or more bones is still summed
  on the CPU into the run's reference matrix as before (w1 1, no second). `KH1_NAT_REC_QW(r)` is a record's length
  (the other native programs' records stay 2 qwords a vertex); pipes.c's join adds the op's matrix offset to both
  indices.
- **The vertex** (vertex.h `KH1GpuVertSk`, 52 bytes: pos xyzw, stq, rgba, f, mi, mi2, pad, pos2 xyzw) and seven more
  vertex shaders (`KH1_VERT_SKIN` + the variant, "skin pos ..."): clip = u_m[mi] x pos + u_m[mi2] x pos2 with the
  folded matrices, then everything as the native variant (mi's lin bit, z, colour x w). Since the fold is linear,
  F_1 p_1 + F_2 p_2 = N (M_1 p_1 + M_2 p_2): P13's own sum before its divide. pipes.c's r_native lists a skinned P13
  op with `kh1_nat_tris_skin` and records it with `kh1_cmd_native_skin` (the command's `skin`; its vertices from a
  32-byte boundary in the ring, v0 in 32-byte units as before, gxm.c's stream advancing 52 bytes a vertex).
- **Matrices** are converted to floats only when a 3+-bone vertex (or the reference) needs them (nd13_f_of).
- **On the Vita** the skinned shaders compile with the others; if they do not, the log says `skinned vertex shader
  N unavailable: natskin is off` and the old path runs. The log prints `kh1-vita: natskin=1 (...)` at start, and the
  `native renderer:` line counts `N two-bone ones by the GPU` beside those summed on the CPU.

Checked on the host (en.iso, dive_en.txt):

- `KH1_HOST_NATCHECK=1` to frame 8000 with natskin=1 (nd_13_check now sums the payload's two bones as the shader
  does): 196,000 runs and 8,685,473 vertices as before; of the 2,760,075 with more
  than one bone, 2,198,115 (80 %) now go to the GPU and 561,960 (3+ bones) are still summed here. Every drawn vertex
  within 1.01 sixteenths of the program's (as before), Z within a step, and the triangle counts unchanged (both
  2,541,733, neither 2,207,319, the program only 5,314, native only 6,743).
- GPU pictures (gxmcheck, renderer=native, KH1_HOST_GXM=250 to 7499, natskin 0 against 1): 52 of the 60 display / 3D target hashes identical;
  the 8 that differ are the 4 frames where Sora is on P13 in each stretch (3249-3999, 6749-7499), with the same
  draw and triangle counts and 1-17 pixels different, none by more than 32 levels (the sums' roundings in another
  order).
- make test (shadergen_test: a two-bone skinned shader against the sum, the 52-byte layout and GXM attributes;
  natdraw_test: kh1_nat_tris_skin and KH1_NAT_REC_QW).
- Not measured on the host: the instruction cost either way (the Vita log decides).

Expected on a Vita: the game thread loses most of P13's summing (80 % of its summed vertices are two-bone), the GPU
thread copies 52 bytes instead of 32 for each P13 vertex (it lists 3 a triangle), and the GPU's vertex shader does one
more matrix product for P13. Which way the frame rate goes depends on whether the game thread or the GPU thread is the
limit in the window: compare `natskin=0` and `natskin=1` runs' `vu1 programs:` P13 time, the `gpu parts:` vertex copy
and the `threads:` line.

**On a Vita (2026-11-01, Shay's A/B, PR #207's VPK with native sound, dive_en.txt)**: the 7 skinned shaders compiled
and Sora looked right. Outside the P13 stretch both runs are the same (~20 pictures/s). Where Sora is on P13 (Dive
frames ~6,700-7,400) natskin=1 was **slower**: 19.1 pictures/s against 20.2 (game frames 6916-7306 in 10.2 s against
6854-7354 in 12.4 s). Per P13 vertex the game thread's P13 time fell ~1.1 -> ~0.9 us (the sums gone), but its hand-off
to the GS worker rose (P13's ~0.10 -> ~0.14 us a vertex: 3 payload qwords instead of 2), the GPU thread's vertex copy
rose (~0.26 -> ~0.33 us a P13 vertex), and the game waited for the GS worker about twice as long (~730 against ~340
ms a ~3.3 s window): the GS worker and the GPU thread, which copy every payload byte, are the limit there, and the
bigger payload and vertex cost them more than the game thread saved. So natskin is 0 by default. Worth trying again
once native payloads reach the GPU thread by reference (the GS worker no longer copying them) and the native draws are
indexed (one vertex a strip vertex, not three a triangle), when the bigger vertex costs a third as much.

## The stages after

2. **P13 (skinned, flat, cull)**: done (above, "P13 too"). Not as planned here (the palette in `u_m` and the bone
   indices and weights in the vertex): one-bone vertices go to the GPU as P18's, the rest are summed on the CPU and
   handed over in their first bone's space, so the vertex format and shaders are unchanged.
3. **P0 (map strips)**: renderer A's flags in the vertex w (strip restart, winding) become the triangle list, and
   its clipping becomes the GPU's. Over half of the Dive's VU1 time. The map's chains do not change between
   frames; once the CPU side parses a chain the triangle list can be cached by the chain's address and the
   matrices' change alone uploaded, which removes most of the game thread's work for it.
4. **P12**: done in 0.0.34 (below, "P12"), with the lighting computed on the CPU per vertex; moving it into the
   shader (3 lights and ambient with the same clamps) would let these runs be cached.
5. **Batching and threads**: native runs of one pipeline and texture joined into one draw (the matrices
   indexed per vertex already allow it), and `nd_*`'s parse moved off the game thread to the GS worker (the
   payload would then be the VU memory image).

Each stage lands behind the same switch, with a host side-by-side against the GS path before it goes to a Vita.

## Running it

- Vita: `renderer=native` in ux0:data/kh1/config.txt (`natcull=0/1/2` for the cull). The log says
  `kh1-vita: renderer: native ...` at start and every 2 s `kh1-vita: native renderer: N runs drawn by the GPU's
  transform, D draws, T triangles`.
- Host: `KH1_HOST_NATIVE=1` (needs `KH1_HOST_TRACE=5`, the recorder) with `KH1_HOST_CD=go KH1_HOST_VU1=1`;
  `KH1_HOST_NATCULL=` as natcull. The gxmcheck build (vita-build.md "The GPU renderer") draws it through the
  GXM stand-in and writes PPMs with `KH1_HOST_GXM_PPM=dir`.

## The Gummi engine: C0 / C1 as native draws (2026-11-04)

The flight was VU1-bound even with C0 / C1 as hand-written C (vita-build.md "C0 / C1 as hand-written C"). With
`renderer=native` (and `natgummi=1`, the default; host `KH1_HOST_NATGUMMI`), vu1_draw.h `nd_gum` hands each C0 / C1
batch run over as **P0 payloads** instead of running it, so everything after the parse (the GS worker's counts, the
recorder, `kh1_nat_tris0`, the culled and double-sided draws, the GPU's clipping) is P0's:

- one matrix, vf01-04 (local to the VU's clip space, which the program divides by w); the batch's positions as they
  are (w 1 from the unpack's STROW);
- per vertex the colour the program's routines would give it: the batch's normals lit once each on the CPU (vf05-08,
  MAX 0, the colour matrix vf09-12), times the multiplier (C0 the vertex's, C1 the material's qw 992 + m), MINI 255,
  FTOI0; ST plus the group's UV scroll (C0), 1.0 as q (the GPU's perspective-correct interpolation is the GS's S / Q);
- each run one record, PRE PRIM from its GIF tag with the type made TRISTRIP; a fan of 3 as it is, a quad v0..v3 as
  the strip v1, v2, v0, v3, the first two vertices of each fan flagged 0 (no triangle ends there), the others 0x21 (the
  cull) or 1 (a double-sided group); the program keeps a fan when its first triangle's screen cross product is
  negative, which is P0's positive flag (natdraw.c's notes), and the quad's second triangle, the strip's reversed one,
  gets the negative flag;
- a group with a texture: the payload so far is handed over, then its GIF tag (EOP set) and TEX0_1 go to the GS as a
  kick of their own, in order on the same queue.

Not reproduced: the program's own clipping (the w plane at qw 1020 and the guard box: the GPU clips at its frustum,
z not clamped, P0's KH1_NAT_LIN), the cull of a batch wholly outside one plane (the GPU clips it), the facing tested
per triangle instead of once a fan (the same for planar quads). A batch with routine addresses, fan sizes or counts the
program was not written for is given back before anything is handed over. What the run leaves: the idle PC only.

**Hardware** (the user's hand-played runs, 2026-11-04, their config with `renderer=native`; the pictures looked right
to them on Select World and in the flight to Traverse Town; every C0 / C1 batch run native, none given back):

| | C0 / C1 as hand-written C | Native draws |
| --- | --- | --- |
| The flight | 7-11 pictures/s, VU1 1.1-1.3 s a window | **11-15 pictures/s**, the parse ~0.8-1.0 s for ~12,000-15,000 runs |
| Select World | ~11 pictures/s (GS worker 2.1 s) | ~11 (unchanged: the GS worker's images) |

The game thread is still full in the flight: the parse costs ~65 us a run (scalar C, fin() per field, the lighting
per run). Making it NEON and lighter is the next step; the GPU thread (~1.1 s) and the GS worker (~1 s) have room.
**Not checked**: the host side by side (gxmcheck) against the GS path; the user's eye on the Vita is the only check of
the pictures so far.

## The Gummi parse, lighter (2026-11-04)

vu1_draw.h `nd_gum` hands over the same bytes as before, with less work a batch:

- C1's colours are one table a group (the multiplier is the material's, so a normal gives one colour); C0's still a
  vertex's (its own multiplier);
- on NEON (`KH1_VU1_SCALAR` unset) the normals are lit four lanes at once, in the scalar form's order of sums, and a
  vertex's colour (VMUL, VMIN 255, VCVT, two narrowings), ST plus the UV scroll and both of its qwords are vector
  operations. VMIN keeps a NaN and VCVT takes it to 0 as VFP's conversion does; VCVT saturates at -2^31 as the
  scalar test.

**Checked**: tests/host/vu1nat_replay.c `-g` (a line per P100 / P101 run with a hash of every payload and kick
nd_gum hands over) on 822 runs dumped from a host run of wm_en.txt (642 drawn natively): the NEON build and the
`-DKH1_VU1_SCALAR` build give the old code's 822 hashes. Dumped batches average ~55 vertices and 32 normals.

**Hardware** (the user's hand-played flight to Traverse Town, renderer=native, 8 windows against the earlier run's 10):

| | Native draws (PR #236) | Lighter parse |
| --- | --- | --- |
| C0 a run | ~56 us | ~31 us |
| C1 a run | ~34 us | ~19 us |
| VU1 programs a window | 890 ms | 617 ms |
| The flight | 13.1 pictures/s | **16.6 pictures/s** |

The game thread is still full in the flight (~1.9 s of 2). The largest part left is the walk writing the batches'
unpacks into VU memory (`walk split`: ~1,000 ms feeding ~14 M words a window); nd_gum reads VU memory at random
(indices into positions, normals, ST, colours), so reading the held unpacks in place (natchain, as P0 does) needs a
map from a VU address to its unpack. That is the next step for the flight.

**Host A/B** (KH1_HOST_FORK_NATGUMMI, KH1_HOST_GXM_START): one gxmcheck run to frame 6,300 of wm_en.txt, forked into
a natgummi=1 and a natgummi=0 child, the GPU's pictures every 25 frames from 6,400 (Select World, the flight). 61 of
the 84 pictures are identical (Select World and the take-off); the 23 in the flight (7,124-7,399) differ in 10-25% of
their pixels, ~98% of those by 1-3 levels (the GPU's interpolation and clipping against the GS's), ~1% by more than 32
(edges); side by side the pictures look the same.

## C3 as native draws (2026-11-09, `natgummi3`)

C3 (P103, wm.x's program 3) is C0 without the clipper: the same batch layout, lighting and facing test on a fan's first
triangle, with every position projected on the CPU (no guard box) and the batch kicked once with its textures' qwords
inline. `nd_gum(pc, 3)` (host/port/vu1_draw.h) hands it over as C0's P0 payloads: routines a2 / 105 (untextured) and
b8 / 10d (textured, q the ST's z), the run's GIF tag giving a fan, strip or list (natdraw.h's flags); runs from 02c or
the idle PC 0a0, the set-up from 000 stays translated. config `natgummi3=0` (host `KH1_HOST_NATGUMMI3=0`) runs the
program. `KH1_HOST_NATCHECK=1` compares each run's payload triangles with the program's own kick (`nd_gum3_check`).
Numbers, the check's and the Vita's: native-plan.md "The Gummi flight on the Vita".

## The Gummi batches on the GPU (2026-11-12, `natgummivb`)

Before this, `nd_gum` parsed every C0 / C1 / C3 batch run on the game thread each frame: it lit each normal on the CPU,
coloured each vertex and wrote a P0 payload with every vertex in it (~35 us a run, ~17,000 C3 runs a 2 s window in the
flight). The batches are the models' prebuilt chains (renderer-spec 2.5.1), so the geometry is the same every frame:
only the matrix, the lights and C1's material colour change. With `natgummivb=1` (the default; host
`KH1_HOST_NATGUMMIVB`) a batch is cached in natvb's arena like the rooms' batches, and the vertex shader lights it.

**The key.** The batch's positions, normals and ST come in one masked V3-32 unpack (code 0x78). vu1.c's `unpack()`
remembers that unpack's source words (the walk's EE words, `gk_w`), its VU address and length. At the run, the key is
those words, their length and the program. The entry also keeps a hash of the batch as it is in VU memory: the header
and leading qwords, that unpack's qwords and the command list (`ndg_hash`). A batch under the key with another hash
drops the entry (stale) and is learned again.

**The entry** (natdraw.c `kh1_natvbgum_learn`, made at the second sighting from `nd_gum`'s own parse):
- each payload vertex `nd_gum` hands over, as a `KH1GpuVertLit`: the position, S, T and Q words as handed over, the
  normal as the parse reads it (fin), matrix index 0 with `KH1_NAT_LIN` (P0's), and in pad[1] its colour block's index;
- each record's triangles as natvb0 keeps them: the culled list in `kh1_nat_tris0`'s order, then the double-sided one,
  16-bit indices, one stub a record;
- the batch's order of payloads and texture kicks (a group with a texture splits the batch there, as `nd_gum` does),
  with each kick's two qwords;
- the colour blocks' sources: C0 / C3, each distinct multiplier qword the vertices index; C1, each material used.

**A hit** (`ndg_hit`) hands over, for each payload of the batch, program `KH1_NAT_GUM_PROG` (100): the stubs, then
2 + ncb matrices (`ndg_mats`):
- u_m[0 .. 3]: vf01-04 as the parse hands it over (folded like P0's matrix: `kh1_nat_fold_map` folds the first only);
- u_m[4 .. 7]: the light rows (row k: vf05[k], vf06[k], vf07[k], 0);
- u_m[8 + 4b ..]: colour block b. Row k < 3 is the multiplier's k-th lane times vf09-12's k-th components, the last of
  them also times max(vf08.w, 0). Row 3 is (0, 0, 0, vf12.w times the multiplier's w).

The texture kicks go between them as before. The lit shader (`KH1_VERT_LIT`, P12's) then computes
`n' = max(L x n, 0)`, `c = C x (n', 1)` and `floor(clamp(c, 0, 255))`. That is the parse's
`FTOI0(min(M x max(vf05-08 x (n, 1), 0) x mul, 255))`, with the multiplier moved into the block. So the sums' order
moves and a channel can be one level off. On the GPU thread a `KH1_NAT_GUM_PROG` op is drawn like P0's cached
batches (pipes.c): the culled lists, then the double-sided ones, form 3 (lit vertices), all the op's matrices. Its
payloads join one op as P0's do when their header and matrices are the same.

**What is still parsed:**
- A C0 / C3 group with a UV scroll slot. The scroll changes every frame and the lit shader adds none.
- A multiplier with a negative lane, an index outside the hashed qwords, or more than 30 multipliers (u_m's 32
  matrices).
- A frame whose lights are not the shader's form: a light row's w or vf08.xyz not 0. The shader's n' has no fourth
  lane.
- A frame with a negative colour (vf09-12's xyz or a block's alpha). FTOI0 keeps a negative value's low byte, and the
  shader clamps it.
- Without the lit shaders (vitagl.c `kh1_vita_gxm_lit_ok`), natgummivb is off.

**Check mode** (host, `KH1_HOST_NATGUMMIVB=2`): a hit is parsed and drawn as before, and each payload the parse hands
over is compared with the entry's (`kh1_natvbgum_check`):
- the same records, GIF tags and vertex counts;
- the same triangles in the same order;
- each vertex's position, S, T and Q bit for bit;
- its colour, from the shader's arithmetic on the hit's matrices, within one level of the parse's RGBA.

Logs: the host's `natgummivb=` line and the `vu1 frame` lines' `natgummivb` counts; the Vita watchdog's
`natgummivb=` line (hits, entries made, not cacheable by why, parsed for their lights, stale). Numbers:
native-plan-stages-0-5.md "The Gummi batches on the GPU".

## P2 / P3: the fogged map and its translucent layer (0.0.27, `natp23`)

P2 is P0 with the GS's fog per vertex, and P3 is P2 for mesh B: the translucent second layer of the map's cells
(water, glass, scrolling overlays; renderer-spec 2.2.1, 4.14). P3's ST qword is V4-16, and its w is a flag:
- 0: the ST as it is;
- 1 .. 0x10: the ST plus the UV scroll at qw(15 + flag).xy;
- 0x11: the sphere map from the normal, through qw36-39.

The 0.0.25 / 0.0.26 Vita logs had P3 at 200-405 ms of the game thread a 2 s window in Destiny Islands
(`xa_di_1030_E`, 3-7 k runs, 61-83 ns a VU instruction pair), plus its kicks on the GS worker (`w_kick` ~270 ms) and its
strips on the GPU thread (`r_strip` ~170 ms). P2 reached 100-136 ms.

What the microcode does, read from the user's disc (`tools/vu/find_vu1.py --disasm 2 / 3`, never committed):
- **The same set-up as P0.** vf13-16 are qw8-11 x qw0-3 and vf01-04 are qw12-15.
- **The same loop as P0, with three changes:**
  - **Fog:** `F = clamp(A + B x Q, 0, 255)`, with `Q = 1 / w`.
    - A is qw4.w and B is qw5.w, as the MSCAL 0 set-up loaded them: P2's vf12 / vf31, P3's vf30 / vf31.
    - `ftoi4` then puts F in the GS's bits 4-11, so the GS sees floor(F).
  - **Colour:** the colour scale is qw6 (vf27).
  - **ST (P3 only):** the flag's ST mode, above.
- **The same strip flags, back-face test and clipper structure.** The clipper computes F and ST again at each clipped
  vertex. The idle PCs are 0x51 (P2) and 0x83 (P3), entered at 0x0d.
- **One side effect kept.** P2 keeps P0's qw48.y (the tag's w); P3 leaves qw48 alone.

`nd_23` (host/port/vu1_draw.h) builds P0's payload from the VU memory or natchain's four held unpacks (`nc_reader` takes
2 and 3):
- **Per vertex:** it sums w as the VU does (vf19 = vf13 x + vf14 y + vf15 z + vf16, then vf01-04's w row) and computes F
  from it. On P3 it adds the scroll to ST.
- **The payload:** the header's F word is `KH1_NAT_FOGV` (0x100), and each vertex's q word holds its F.
  natdraw.c `put0` then gives each GPU vertex its own F with q 1. These ops join only each other, since the header
  differs from P0's.
- **Hand-backs to the program:**
  - A batch with a vertex outside the VU's z planes (w <= 0 or |z| > w). Here the GPU's clipper would interpolate F to
    a point the VU computes from its own w, and a vertex behind the camera has a meaningless 1 / w.
  - A P3 batch with the sphere map.
  - The watchdog line `natp23=` counts batches drawn and handed back.

**Checked (host, scratch test against `tr_2` / `tr_3` from the same VU state, never committed: the translated programs
are the user's).** 6,000 synthetic batches of 3-42 vertices (random strip flags, colours, ST, UV-scroll flags, fog
coefficients; 1 in 7 past the guard band, 1 in 11 with a vertex behind the camera, 1 in 13 P3 with a sphere-map
vertex):
- **Per vertex, against the program's own kick, over 118,802 vertices:**
  - every screen position is within 1/8 pixel;
  - **F is identical**;
  - colour and ST (S / Q, T / Q against the payload's ST) are identical.
- **The other paths:**
  - the held unpacks' payload is byte-identical to the VU memory's;
  - every hand-back is the expected one;
  - the idle PC is right;
  - the listing gives each of 243,024 listed vertices its F with q 1.
- **Triangles:** 45,840 drawn by both, 54,194 by neither, 8,126 natively only (the guard-band clips the GPU does
  itself), and 2 by the program only.
  - **The 2 program-only triangles** follow a triangle the program clipped.
  - **P0 does the same.** It shows the same thing on the same batches (1), so it is the accepted P0 behaviour, not
    P3's.
- **Other tests:** natdraw_test and vu1p13w_test pass.

Not checked on the Vita yet. The P3 layer (water) is the place to look for differences:
- fog that looks different near the camera;
- scrolling UVs;
- seams where batches go back to the program.

`natp23=0` puts both programs back on the VU.

## P12: the lit rigid models (0.0.34, `natp12`)

P12 is renderer B's lit program for rigid models (renderer-spec 2.3): objects, enemies, and the Dive's first Shadow. It
was the last of renderer B's common programs still run on the VU (up to ~640 ms of the game thread in a 2 s window
when the Shadow first appears). Read from the user's disc (`find_vu1.py --disasm 12`), it is P18 with two additions.

- **Slot loads.** An op-0 record loads slot z with its matrix and also the slot's three light rows (`vf09-11`,
  `vf16-18`, `vf23-25`): an 8-qword record, which P18 also skips by 8.
- **Lit colour per vertex.**
  - `n' = max((L0 n.x + L1 n.y) + L2 n.z, 0)`, with `n'.w = max(vf04.w, 0)`.
  - `c = ((C0 n'.x + C1 n'.y) + C2 n'.z) + A`, where `vf01-03` are the light colours and `vf04` the ambient.
  - `RGBA = FTOI0(min(c, 255))`.
- **CLIPW against a 2048 guard band, as P11 and P13.** A triangle with a vertex outside it gets the ADC.

`nd_12` hands a run over as **P11's payload**: the GPU clips, and z is not clamped, as for P11, P13 and P15. Each record
has `KH1_NAT_VCOL` (natdraw.h). Each vertex's computed colour is in its second qword's w, and `kh1_nat_tris_at` draws it
in place of the header's colour. The colour comes from the slot's lights, which change every frame, so these runs get
no natvb entry; they are parsed every frame.

The run leaves:
- the slots' matrices and light rows as its loads leave them;
- the idle PC, 007.

**Checked against `tr_12`** (the translated program of the user's disc; a local test, not committed). The test covered
8,000 random runs and 352,976 vertices, with up to six records, zero to two slot loads each (slot 3 counts as 2), a
denormal normal in one vertex in 16, and an ambient alpha past 255. The paths were VU memory and the held unpack, with
VU memory poisoned:
- every colour is bit for bit the kick's RGBAQ low bytes;
- the GIF tags are the same;
- the slot registers `vf05-25` are the same;
- the PC is 007.

The geometry is P11's path, already checked.

## P12's lit entries: the lighting in the vertex shader (0.0.42, `natvb12`)

Before this, P12 was parsed every frame. Its colour comes from the slot's light rows and the draw's light colours, which
the game rewrites every frame, so a payload carrying finished colours could not be cached. With `natvb12=1` (the
default; host `KH1_HOST_NATVB12`) the colour is computed by the GPU. That lets P12's runs be cached in natvb like
P18's, P11's and P10's.

**The entry** (natdraw.c `kh1_natvb12_learn`) is made at a run's second sighting, from nd_12's parse:
- each strip vertex is a `KH1GpuVertLit` (44 bytes): `KH1GpuVert` followed by the vertex's normal;
- the vertex's matrix index is 1 + 2 x the run's index (+ the home), with `KH1_NAT_LIN`; its pad[1] is the colour
  block's index (the home);
- the triangles are 16-bit indices, as P18's are;
- the key is the records' address and length, program 12, F and the flags (not the colours);
- the hash skips the 7-qword bodies of the matrix records (matrix + light rows), as it does for P18.

**A hit** (`kh1_natvb12_payload`) hands over program 12's payload: the stubs (`KH1_NAT_VB_SK` 3), the run's colour
block, then two matrices for each of the run's:
- the colour block: the light colours and ambient transposed (row k: C0[k], C1[k], C2[k], A[k]; row 3: 0, 0, 0,
  max(A.w, 0));
- the slot's matrix (VU columns, folded as any);
- its light rows transposed (row k: L0[k], L1[k], L2[k], 0).

The GPU thread folds only the odd matrices (`kh1_nat_fold_lit`). The slots that the run's loads leave are set from
the stream, as the parse sets them.

**The shader** (`KH1_VERT_LIT`, shadergen.c) does what `nd12_colour` does: `n' = max(L x n, 0)`,
`c = C x (n', 1)`, `floor(clamp(c, 0, 255)) / 255` as the colour. The variant has no colour input; it reads the
colour block at `u_m[4 ci]`.

**What stays on the CPU:**
- A draw with a negative or non-finite light colour is parsed as before (the `neg` count). FTOI0 would wrap a negative
  value into its low byte, which the shader does not reproduce.
- A run whose matrices would not fit u_m (more than 15 loads) is parsed as before (the log's `too big` count and the
  most loads seen).
- If the lit shaders do not compile on the Vita, natvb12 turns off (vitagl.c logs which variant) and the renderer keeps
  going.

**Checked** (host):
- tests/host/vu1p12vb_test.c: 3,000 random runs (slot loads, slots read from the registers, colours that change between
  passes).
  - Every run with colours that are none negative hit on its third pass: 2,207 of 2,207.
  - The hits' positions, ST and slots are the reference's.
  - The shader's arithmetic, applied to the hit's matrices, gives the CPU's colour with the third pass's colours. All
    channels were exact; the test allows 1 level.
  - Check mode found nothing.
  - 567 flipped entry bits were caught.
- tests/host/shadergen_test.c: the generated lit variants against `nd12_colour`'s arithmetic in the interpreter, 2,400
  cases, all exact.

**0.0.42 on the Vita** (the user's log against 0.0.41's, the same scenes): the lit shaders compiled; 80-84% of
P12's runs came from entries, none with a negative colour, none given back; P12's time a window 285 / 500 / 210 ms ->
165 / 170 / 48 ms; no picture fault seen. The runs not cached were all natvb's `too big`: in 0.0.42 a load took three
matrices (the colours repeated in each), so runs of more than 10 loads did not fit u_m. **0.0.43**: the colour block once
a run (each vertex's pad[1] its index), two matrices a load, up to 15 loads (vu1p12vb_test now has runs of 10-17 loads:
those up to 15 hit, the others are counted too big).

**Not checked yet:** 0.0.43 on the Vita. The GPU may sum in another order, so a channel can be 1 level off. The `natp12=` line
of the log now counts runs drawn from lit entries, entries made and draws with a negative colour. `natvb12=0` in
config.txt returns to the CPU's colours.
