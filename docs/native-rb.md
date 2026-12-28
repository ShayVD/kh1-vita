# Renderer B, 100% native (the `natrb` track, 2026-12-02)

Renderer B draws the animated 3D characters and objects: Sora, Tidus, enemies, props. Since 0.0.167 `natobj=2` draws
every part from a native mesh (the 0.0.242 / 0.0.243 logs: ~3,250 parts a window on Destiny Islands 1:0, ~2,500 in
Wonderland 4:4, 0 refusals). But a part still passes through the PS2 model on its way to the GPU:

| per part, per frame | where | thread |
| --- | --- | --- |
| state 0 / 1: header and program sends, taken at the call and owed (`bcall`, `bowe=3`) | plat_null.c, dmawalk.c | game |
| state 2: the texture's GIF chain (CLUT and picture uploads by REF, nine A+D registers) built, then **walked** | mdlgs.nostrict.c func_0015f488 / func_0015f8c8, dmawalk.c `ot_try` | game |
| `w_send` + `w_objtex`: the registers written into the GS model, the uploads held back (`ot_q`) | dmawalk.c | GS worker |
| state 4: natobj's payload (header, stub, colour block, the bones copied), the VU1 model's state written | natobj.c, vu1.c `kh1_vu1_obj_draw` | game |
| `w_native_dir`: PRIM write, `gs_find`, GS memory's draw marks, `prim_state` (a state op, objtex's bind) | dmawalk.c `nat_one`, pipes.c `nat_direct` | GS worker |
| `r_state`, `r_texture`, `r_palette`, `r_nat_dir`: the draw state derived from GS registers, the bones folded, the draw recorded | pipes.c (recording) | GPU thread |
| the recorded draw submitted: `glUniform4fv` of every bone, `vglDrawElementsPackedKH1` | vitagl.c | GPU thread |

What the logs say (0.0.243 island 1:0, 136 windows, 58.8 pictures a window; `tools/vita/gsops.py`, the `recording ops`
line resolved with the 0.0.243 ELF):

- Threads: game 1,278 ms a window, GS worker 758, GPU thread 1,324. At the heavy spot (-1450, -470, -2572) the GPU
  thread is the limit (~1,750).
- GS worker: `w_native_dir` 98 ms (3,921 calls, 25 us), `w_objtex` 39 ms (2,592, 15 us). Most of both are renderer B's.
- GPU thread: `r_nat_dir` 343 ms (6,106 calls, 56 us), `r_state_c` 31, `r_texture` 9, `r_palette` 5, plus the draws'
  share of `r_frame`'s submit (672 ms a window for all ~10,000 draws). renderer B is ~3,450 of the `r_nat_dir` ops.
- The skeleton and motion math already run as hand-written native C with NEON (host/ovr ik.c, motion.c; `neon=` bits
  10-12). The 0.0.203 profile put them at 10-22 % of the game thread.

## Done means

Objects and characters drawn with no GS model, VU1 or GIF / DMA packet work for them; their textures and palettes
bound natively; the animation math native (NEON) or proven not worth more with numbers; pictures the same; the Vita
log showing the gain on the island and in Wonderland. Each step: on by default, a config.txt off switch, a check mode
(`=2`) where one can exist, host tests and digests before each VPK.

## The steps

1. **`rbprof` + `rbtex` (VPK 0.0.300).** A census of renderer B's cost on each thread (below), and state 2's GIF chain
   taken at the game's call: the chain the game built is read in place and put as the same `w_objtex` op, with no
   DMA walk (`rbtex=1`).
2. **One op a part on the worker** (`rbop`): state 2's texture and state 4's payload as one op, the GS registers and
   GS memory's marks written once a run of parts, not once a part; no `w_send` / `w_objtex` / `w_native_dir` for a
   part.
3. **The GPU thread** (`rbgpu`, by the census): the draw state and texture of a part resolved once (a material kept
   by the part), the bones folded once a model, not once a part.
4. **The VU1 model left alone** for native parts (its state written only when a walked chain needs it).
5. **The skeleton**: `neonprof=1` numbers, then more NEON or the numbers that say it is not worth it.

## Step 1: `rbprof` and `rbtex`

**`rbprof=1`** (config `rbprof=`, host `KH1_HOST_RBPROF`; 1 the default, 0 no lines). Every call is counted; 1 in 8
is timed (x8), so the cost is two clock reads in eight calls. Two `[RB]` watchdog lines a window:

- game thread (host/null/plat_null.c `kh1_rbp_t0` / `kh1_rbp_add`): the part task `func_0015ff78` whole (every state),
  in it the header / program sends (`kh1_dma_b_call`), the texture sends (`kh1_dma_ot_call`), natobj's draws
  (`kh1_natobj_draw`); and mdldraw's model draws (`func_001606d0`, host/ovr/mdl.c, its natobj shadow included). The
  `rbtex` counts are on the same line.
- GS worker (dmawalk.c `kh1_dma_rbw_*`): `w_native_dir`'s payloads split into natobj's (its lit forms,
  `KH1_NAT_LITP_PROG` / `KH1_NAT_LIT_PROG`) and the rest; `w_objtex`.
- GPU thread: natobj's ops in the recording (pipes.c `r_native_op`, the recording's 1-in-8 timed ops, x8); the submit's
  commands while the vertex form is one of natobj's (the lit variants and the five-bone skinned ones; vitagl.c) by
  kind: draws, uniforms, programs, textures, other. P12's lit entries would count with them; the island and
  Wonderland draw none.

**`rbtex=1`** (config `rbtex=`, host `KH1_HOST_RBTEX`; 1 the default, 0 the walk as before, 2 the check mode). State 2
of a part's task sends its texture chain from `D_00573E40` on the GIF channel (a CALL into `D_00573AC0`'s CNT 6 + REF
pairs for the CLUT, the picture and up to four patches, a RET, an END with the nine registers). `objtex` already
turned that chain into one `w_objtex` op, but only after the DMA walk had collected its tags (a `where()` test on each)
and run its per-send set-up and stats. With `rbtex=1` the game's call (`mdlgs.nostrict.c OT_SEND` ->
`plat_null.c kh1_dma_ot_call` -> `dmawalk.c kh1_dma_ot_take`) reads the chain in place and puts the ops the walk would
put, in the same order: `w_send`, `w_objtex` (the same `ot_build` words), natmapop's held ops if any, the publish
(`gs_send_done`), the after-send hook. PlatDmaSend's own steps (the sender, the GS state pending flushed, ppp's
barrier, the channel's handlers) are kept. Any other shape, a switch or a trace that needs the walk: walked as before,
nothing done first. Check mode: the tags are also collected the walk's way (with `where()`) and compared.

Checks (host, PT-BR build with overrides, the island route: `KH1_HOST_WARP=runtime/di_start.sav`, `di_jump.txt`,
7,000 frames, `KH1_HOST_QUIET=1 VITALIKE=1 NATIVE=1 VU1=1 VU1TR=1 NATP0NEAR=0 NATOBJ=2 NATVB13=2 TRACE=2 GSQ=1
GSQ_CHECK=50 CLOCK=1`):

| `rbtex` | texture sends taken at the call | walked | check mode | GS digests against `rbtex=0` |
| --- | --- | --- | --- | --- |
| 0 | 0 | 45,638 | - | (the reference) |
| 1 | 45,638 | 0 | - | **140 of 140 the same** |
| 2 | 45,638 | 0 | 45,638 tag lists compared, **0 differ** | **140 of 140 the same** |

objtex's own counts are the same in the three runs (45,638 textures, 43,903 left in the file, 80,068 uploads never
done, 43,902 binds from the file); natobj drew 51,133 parts natively.

What the Vita should show: the `[RB]` lines' texture sends falling against `rbtex=0` (the walk's share: the
`walk split` GIF ms and sends fall by ~2,600 sends a window on the island), every other line the same.

## Step 2, first: a part's texture and draw as one GS queue op (`rbop=1`)

With `rbtex` a part's state 2 put `w_send` and `w_objtex` on the GS queue, and its state 4 (natobj) put its PATH1
marks and its payload (`w_native_dir`, the marks held inside it by `natgsdirect`): three ops a part, ~3,250 parts a
window on the island, each with the queue's put on the game thread and its dispatch on the worker.

`rbop=1` (config `rbop=`, host `KH1_HOST_RBOP`; 0 the three ops as before; the default is 2 since 0.4.31, below) holds state 2's two ops on
the game thread with gsqueue.h's held-ops hook (`kh1_gsq_pend = rbo_flush`, the hook natmapop and natgsdirect use):
whatever touches the queue first (another op, a publish, a sync, a position) puts them first, in their place. The
PATH1 marks that come next are kept with them (`path1_put`), and natobj's payload (`nat_put`, its lit forms) takes
them all into one `w_rbpart` op. The worker runs it as `w_send`, `w_objtex`, the marks, the payload: the same calls in
the same order as the three ops, so the GS model, the recording and the pictures are the same by construction. A
payload of another kind, or anything else first, puts the held ops alone (`[RB] rbop` line: parts put as one op,
holds put alone, marks taken in, payloads not natobj's). The publish that ended the texture send's walk is left to
the next put or publish: only when the worker sees the ops moves, never their order.

This is the step's structure: later cuts (the GS registers and marks written once a run of parts, the state op and
bind resolved once a part) work inside `w_rbpart`.

Checks (host, the same island route): `rbop=0` and `rbop=1` (with `rbtex=1`) give 140 of 140 identical digests;
45,594 parts put as one op, 44 holds put alone, 489,567 PATH1 marks taken in, 0 payloads not natobj's.

Against the build before it (step 1's), with every new switch off (`rbtex=0 rbop=0`), 2 of the 140 digests differ:
GS memory only, frames 4,900 and 4,950 (state, commands and registers the same; three 8 KiB pages near blocks
0x3800-0x3D00). A log of every transfer into blocks 0x3000-0x3FFF over frames 4,700-4,950 (the host's temporary
`KH1_HOST_TRXLOG`) shows the same 6,111 transfers in the same order in both builds; only the game frame they fall in
moves by one or two around a load. Each build is repeatable (two runs of one build: 0 differ). So it is the host
route's timing sensitivity around a load (the code's speed or layout), not a change in what is sent. (Found
with a page hash of the digest's 4 MiB; the main tree's `KH1_HOST_GSQDUMP=FRAME` dumps it for the same purpose.)

### natrb-3: `rbop` on the Vita (0.0.245's logs)

0.0.245's logs (the island, 94 windows; Wonderland, 87) showed `rbtex` taking every texture send (258,056 on the island,
0 not taken, 0 check differences) but `rbop` holding none: `0 parts put as one GS queue op, 0 holds put alone` in every
window. Its gate asked for no after-send hook (`!kh1_dma_after_send`), and the Vita always has one: host/vita/display.c
`count_send`, which only counts the sends and their address (`kh1_dma_after_send_reads = 0`). The host has none without
`KH1_HOST_SHOT`, so the host runs never met it.

The fix: `rbop` takes the same gate as `rbtex` (a hook that reads the GS model sends the chain to the walk before
either), and calls the hook at the hold, as the send's last step, where the put path calls it after its ops. A hook
that reads nothing sees the same address in the same order of sends.

`KH1_HOST_SENDHOOK=1` (host/null/main.c) installs a hook like the Vita's (counts only, `after_send_reads = 0`), so the
host runs the Vita's gates. Checks, the island route: `rbop` 0 and 1, with and without the hook, give 140 of 140 identical
digests in every pair; with the hook, 45,594 parts put as one op, 44 holds put alone, 489,567 marks taken in, the same
as without it.

What 0.0.245 measured for the next steps (per window, the island; Wonderland close to it): renderer B's part tasks 128
ms of the game thread (header / program sends 22, texture sends 25, natobj's draws 64; mdldraw's model draws 51); the
worker's natobj payloads 68 ms (3,320) and `w_objtex` 42 (2,745); the GPU thread's recording of natobj's ops 80 ms and
its submit in natobj's forms 230 (draws 94, textures 16, other commands 118). `neonprof`: ik 268 ms, motion 376, clip8
129, aabb 65, nodes 58 a window (game thread 1,415 ms; to check for nesting before step 5).

### natrb-4: where steps 3 and 5 spend their time (census lines)

0.0.245's lines left two questions the logs could not answer.

- **The GPU thread.** The submit's "other" ops in natobj's forms (118 ms, 2,937 a window on the island) are every op but
  draws, uniforms, programs and textures while natobj's vertex form is set: a scene's begin and end (a begin waits for
  the GPU), the uploads into a target, the palette fills. The `gpu ops` line suggests target uploads (~3,000 a window)
  and begins (108-215 ms over ~340), but it cannot split them. The recording's native parts are kept for all native
  ops together (the `recording's native draws` line: joins 123 ms, the batcher 111, the assembly 70, the fold 33 a
  window, the map's ops with natobj's).
- **The skeleton.** `neonprof`'s ik is 268 ms a window on the island (1,561 passes, 172 us each, ~76 bones a pass:
  ~2.3 us a bone) and motion 376 ms with ik inside it (motion.c runs the skeleton's pass). ik's plain bones (72 %)
  already run as one NEON piece; the rest run the draft's code. The x86 host's profile (`KH1_HOST_PCPROF`, frames
  2,000-6,500 of the island route) puts `ik_form` first (19 % of the game thread, self), but its hot lines are the
  scalar C forms the Vita runs in NEON, and the first read of the parent bone (memory latency). forms.h's cos / sin
  memo misses 40 % of its calls on the host route (842,346 of 2,102,991): ~120 libm pairs a frame, a few ms a window,
  not ik's cost.

So natrb-4 adds census lines only (no change to what is drawn or computed):

- `[RB] the other ops in natobj's forms: begin, end, tex upload, pal fill, pal readback, target upload, blit, region`
  (vitagl.c's counts now by gxmrec.h's op; the `[RB] ... submit` line's "other" is their sum, as before).
- `[RB] recording of natobj's ops: the records' assembly, the matrices' fold, the draws' joins, the batcher and new
  commands, the matrices into the ring, the rest` (pipes.c `kh1_pipes_rbn_us`: the `recording's native draws` parts,
  natobj's ops only).
- `[RB] skeleton: ik passes; bones plain, to a target (case 1), two-bone IK (cases 2 / 3) with their ground rays, other;
  func_00163150's calls; est. ms (neonprof=1) in runs of plain bones, the other bones, func_00163150; the cos / sin
  memo's calls and misses` (ik.c `kh1_ovr_ik_n`, forms.h `kh1_ovr_cs_n`). The counts are always kept; the times only in
  the passes neonprof already times (1 in 16), with a clock read where a pass changes between plain and other bones
  and around func_00163150, so the timed passes run a little slower than the rest.

Checks (host, the island route): 140 of 140 digests the same as natrb-3's build, with and without `KH1_HOST_NEONPROF=1`;
`KH1_HOST_IKCHECK=1`: 23,864 passes compared, 0 differ. Host route make-up: 2,287,801 bones, 1,687,482 plain.

### natrb-5: rbop's publish a part (0.0.246: the horizon 28 -> 24 fps)

0.0.246 (natrb-3: rbop on the Vita, 4,821 parts a window as one op) dropped the island's heavy spot (the horizon,
(-1550, -472, -2540)) from ~28 fps to ~24, the GPU thread its limit (~29.5 -> ~36 ms a picture). Against a 0.0.245 run at
the same spot, per window: the recording's joins 153 -> 434 ms, the vertex copy 21 -> 63 ms, the native-draw recording
op 42 -> 67 us a call, and `natvbjoin`'s natobj runs joined into the draw before **7,564 -> 17,363** (the other
refusals about the same: 11,297 / 11,227 after another command). So rbop did not break the GPU thread's joins: it made
~2.3 times as many, and each join (natvboverlap's matrix compare, the index list written into the ring, the base moved
back) cost more than the draws it saved.

What changed: the worker runs the same calls in the same order (w_rbpart is w_send, w_objtex, the marks, w_native_dir),
so the recording's ops are the same but for what depends on timing. The texture send's walk ended with `gs_send_done`,
whose `kh1_gsq_flush` publishes the GS queue; rbop's hold left that publish to the next put or publish, so the queue
was published about once a part less. With fewer publishes the worker runs dry less often, and each time it does
(gsqueue.c) it puts natref's pool free still held (pipes.c `nat_idle`, an `r_nat_ref` op) and publishes the recording
queue: those are the ops that come between natobj's draws on the GPU thread and end a join. (The likely mechanism: the
Vita's log has no count of the worker's idles, and the host's route cannot show it, see below.)

The fix: rbop publishes where the send did, once a part: `rbo_part` after its `w_rbpart`, `rbo_flush` after `w_objtex`
(before the marks, as the walk's end came before them). `kh1_dma_rbop_pub` (host `KH1_HOST_RBOPPUB=0`) leaves it out, to
measure.

On the host the effect cannot be seen: the island route's natobj runs almost never join (136 in the whole route; 94,754
refused after a CLUT command, which the Vita's scenes seldom have between parts), and the host's pool puts no free from
the worker's idle (`kh1-host: natrb-5:` line: 1,223 / 1,133 / 1,118 idles for rbop 0 / rbop 1 without the publish /
rbop 1 with it, 0 frees each). So the host checks exactness (140 of 140 digests the same as natrb-4's build, with and
without the Vita's recording queue: `KH1_HOST_GPUQ=1 KH1_HOST_RECQ=1 KH1_HOST_SENDHOOK=1`), and the Vita checks the
speed: at the horizon, `rbop=1` against `rbop=0`, the `natvbjoin` joined count and the `recording's native draws` joins
and vertex copy should be back near rbop=0's.

If the joins are still the cost with rbop=0 too (153 ms a window at the horizon), that is natvbjoin's own policy (a cap
on a natobj draw's joins, or joins only where no index needs writing), a change to what both settings record: a step of
its own, measured on its own.

natrb-6 adds the Vita's line for it: `[RB] gs worker idle N times, M of them putting a pool free on the recording queue
(rbop=, publish a part)` (pipes.c `kh1_pipes_idle_n`), so the A/B at the horizon (rbop 0 against 1, with natrb-5) shows
whether the idles and the frees between natobj's draws follow the joins.

### natrb-7: natobj's runs do not join (the joins are the map's)

To cap natobj's joins, natrb-7 first counts them on their own: cmdbuf.c `kh1_cmd_rbj_n` (pipes.c sets `kh1_cmd_in_rb`
around natobj's recording ops): runs drawn, joined into the draw before (and the index and matrix bytes the joins
wrote), and for the runs that took a command of their own, why: after a CLUT command, after another command, another
reason. Host exit line `kh1-host: natobj's runs: ...`; Vita line `[RB] natobj's runs: ...`.

What they show:

- the island route: 58,711 natobj runs, **136** joined; 39,741 after a CLUT command (the part's palette bind), 18,541
  another reason;
- the card route (`summon_fight_vita.txt` with a copy of `runtime/vita-mc0`; its extra saves take it to Traverse Town):
  119,266 natobj runs, **0** joined; 87,423 after a CLUT command. natvbjoin's own line in the same run: 8,173 cached
  runs joined (the map's);
- the Vita, from the logs already there: natobj's draws in the submit equal its recorded ops (0.0.245 at the horizon
  3,149 ops / 3,145 draws a window; 0.0.246 2,403 / 2,400), so natobj's runs did not join there either.

So the joins of 0.0.246 (natvbjoin 7,564 -> 17,363 a window) and the 153 ms of joins at the horizon with rbop=0 are
the map's runs (natvbmap's P2 / P3 entries, P13's), which rbop's timing reached through the worker's idles (natrb-5).
A cap on natobj's joins would change nothing; a cut in the joins' cost belongs to the map's recording (cmdbuf.c
vb_join on map runs: the overlap compare, the base moved back, the index list written), a step of its own.

## Step 2, second: a walked part's texture send in its mesh's op (`rbop=2`, #409)

`rbop=1` joins a part's texture send into the op of natobj's payload. A part whose mesh chain is walked instead (natobj
off or refused: natone hands the chain over as one `w_bdraw`, or draws it packet by packet) had nothing to join: the
held `w_send` + `w_objtex` went alone, then the mesh send's own `w_send`, then its chain. On the host's routes
(natobj off, the host's default) every part goes this way, and it is the console's way for any part natobj refuses.

`rbop=2` (config `rbop=2`, host `KH1_HOST_RBOP=2`; 1 stays the off switch of this step, 0 of the whole hold) also holds
the `w_send` of the next walked VIF1 send that is not a map chain's (`rbo_walk_send`, `rbo_mw`), with the PATH1 marks
after it counted apart (`rbo_marks2`). Then:

- natone hands the chain over as one (`bd_hand`): one `w_rbbd` op, run as `w_send`, `w_objtex`, the marks, `w_send`,
  the marks after it, `w_bdraw` (`rbo_bd`);
- the chain is drawn packet by packet: its first payload takes them in one `w_rbpw` op (`rbo_part`): `w_send`,
  `w_objtex`, the marks, `w_send`, then the payload with the marks after the `w_send` in its reference;
- anything else first: `rbo_flush` puts the held ops as before, the mesh send's `w_send` and its marks after them.

The worker makes the same calls in the same order, so the GS model, its digests and the pictures are the same by
construction. The publish moves from after `w_objtex` to after the joined op, as `rbo_part`'s already did (natrb-5).
The `[RB] rbop` line (and the host's exit line) adds two counts: parts put as one op with their walked mesh send, and
mesh sends held and put alone. `nmo_room` now puts a held texture send first if one is ever still held when a map
chain's records start (never seen: a map chain's walk puts its own `w_send` first).

Checks (host, one binary, `KH1_HOST_RBOP=1` against `2`; `GSQ=1 GPUQ=1 RECQ=1 SUBHASH=1 SENDHOOK=1`, GS digests every
50 frames, `KH1_HOST_OPSPLIT=4000:6000`):

| | tt (`tt_vita.txt`, `goto=3,0,0`, 6,500 frames) rbop=1 | rbop=2 | island (`di_jump`, 7,000) rbop=1 | rbop=2 |
| --- | --- | --- | --- | --- |
| GS digests | 130 | 130 of 130 identical | 140 | 140 of 140 identical |
| submitted frames (`subhash`) | `01e69d2c` | `01e69d2c` | `90468ab4` | `90468ab4` |
| parts joined / holds alone (whole run) | 0 / 84,202 | 84,200 / 2 | 0 / 45,638 | 45,636 / 2 |
| `w_objtex` ops (4,000-6,000) | 45,233 | 0 | 20,906 | 0 |
| `w_send` ops | 134,571 | 44,105 | 84,248 | 42,436 |
| `w_bdraw` + `w_rbbd` | 37,060 | 37,060 | 22,807 | 22,807 |
| `w_native_dir` + `w_rbpw` | 19,736 | 27,700 | 6,056 | 6,752 |
| `w_path1` | 46,876 | 46,876 | 23,515 | 23,515 |
| all the worker's ops | 423,482 | 295,747 (-30 %) | 251,841 | 189,819 (-25 %) |

A chain drawn packet by packet keeps its first payload in `w_rbpw` and the rest in a `w_native_dir` op (they joined
into one before), so that pair rises while each such part drops its `w_objtex` and two `w_send` ops. The host's op
times are not comparable between runs (the VM's load); the op counts are the point. The island's digests against
the build before this change differ in 2 of 140 (both rbop=1), the route's timing sensitivity around a load noted in
step 2, first; each pair from one binary is identical.

What the console should show with `rbop=2`: the `[RB] rbop` line's "with their walked mesh send" count near the parts
natobj does not draw, "held and put alone" near 0, and `w_objtex` gone from the `gs worker ops` line; pictures the
same. rbop's default stays 0 (natrb-5's GPU-thread question is the console's to answer), so the A/B is `rbop=1`
against `rbop=2` in config.txt.

### 0.4.30 on the console: rbop on (2) against 0.4.29 (rbop=0)

The same session's rooms in both logs (world 8 rooms 18, 5, 19), `tools/vita/gsops.py` with each build's ELF; per
2 s window, medians of the room's windows:

| room | build (rbop) | pictures | worker busy ms | game waited for it ms | `w_objtex` + `w_native_dir` | `w_rbpart` + `w_native_dir` | recording joins ms |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 8:19 | 0.4.29 (0) | 50.6 | 1,499 | 412 | 3,161 + 4,348 ops, 160 ms | | 174 |
| 8:19 | 0.4.30 (2) | 52.4 | 1,295 | 292 | | 2,895 + 1,139 ops, 143 ms | 127 |
| 8:5 | 0.4.29 (0) | 55.2 | 1,176 | 261 | 2,450 + 3,289 ops, 111 ms | | 171 |
| 8:5 | 0.4.30 (2) | 57.4 | 1,011 | 151 | | 2,184 + 674 ops, 103 ms | 153 |

natobj draws every part there, so all the joins are `rbop=1`'s (`w_rbpart`, ~2,300-2,900 parts a window, 0 holds
alone); the walked-mesh joins of `rbop=2` count 0 (no part natobj refuses), as expected. natrb-5's fear did not come
back: the GPU thread's joins fell instead of rising (0.0.246's 153 -> 434 ms was before natrb-5's publish a part).
`rbprof=1` was on in 0.4.30 only (its 1-in-8 timing costs a little), so the gain is if anything understated. The open
check before rbop's default changes: the island's horizon, where 0.0.246 lost 28 -> 24 fps.

The horizon, same build (0.4.30), same spot (Sora standing at about (-1507, -471, -2561)), `rbprof=1` in both:

| | rbop=0 | rbop=2 |
| --- | --- | --- |
| horizon windows | 68 | 24 |
| pictures a second (median, min-max) | 28.9 (27.4-29.9) | 27.4 (25.4-27.9) |
| recording joins / batcher, ms a window (median) | 298 / 402 | 333 / 425 |
| room 1:0, pictures a window | 58.2 | 55.4 |
| room 1:0: the game waited for the worker / the worker for the GPU thread, ms | 85 / 182 | 164 / 307 |
| room 1:0: `w_objtex` + `w_native_dir` / `w_rbpart` + `w_native_dir`, ms (ops) | 73 + 164 (5,063 + 7,304) | 152 + 44 (4,207 + 1,896) |

So at the island's horizon rbop still costs ~1.5 pictures a second, though far less than 0.0.246's 4. The worker's
own work falls, but the three threads wait more on each other: a part's texture op now reaches the worker only with its
draw (the hold publishes after `w_rbpart`), so the worker idles while the game thread builds natobj's payload and the
GPU thread gets the part's ops later, in bigger steps. World 8 (rooms 5 and 19, against 0.4.29) went the other way
(+2 pictures a window), so rbop's effect depends on the scene. rbop's default stayed 0 then (see the waits below, which changed that). #409's own part (`rbop=2`'s walked-mesh joins) does nothing on the
console while natobj draws every part; it is kept for the host and for parts natobj refuses.

**The waits, measured (`waitprof=1`, both runs, same build 0.4.30, the horizon again).** The callers of the threads'
waits (`tools/vita/waitprof.py` with the 0.4.30 ELF), per 2 s window, room 1:0:

| | rbop=2 | rbop=0 |
| --- | --- | --- |
| horizon pictures a second (median) | 27.4 | 26.9 |
| room 1:0 pictures a window | 56.5 | 55.6 |
| threads run, game / worker / GPU thread, ms | 1,562 / 946 / 1,037 | 1,561 / 949 / 1,050 |
| the threads' run time a picture, ms | 62.7 | 64.0 |
| the game's GS queue waits: `put_frame` (main.c:428) | 128 ms (2.5) | 138 ms (2.5) |
| the game's GS queue waits: `zstore_fast` (gsimage.c:648) | 12 ms (0.5) | 36 ms (1.1) |
| the worker's recording queue waits: `rq_frame` (pipes.c:4755) | 122 ms (2.2) | 168 ms (2.8) |

Almost every wait is the pipeline's depth: `put_frame` waits for the worker to finish the frame before the last
(the game one frame ahead at most), `rq_frame` the same between the worker and the GPU thread. No sync drains the
queue for nothing (`zstore_fast`, a Z read, is the only other caller). With waitprof on in both runs rbop=2 is not
slower: the earlier A/B's 28.9 against 27.4 was within the horizon's run-to-run spread (rbop=0 gave 26.9 here). So
rbop=2 saves ~2 % of the threads' run time a picture at the horizon (~7 % in the first A/B's room numbers) for no
loss of pictures. From 0.4.31 `rbop=2` is the default (dmawalk.c `kh1_dma_rbop`); `rbop=0` in config.txt turns the
hold off, `rbop=1` leaves out #409's walked-mesh joins.

## Step 5, first: the skeleton's rows asked for ahead (natrb-8, `ikpf`)

0.0.247's census (natrb-4's `[RB] skeleton` line, neonprof=1), per window:

| | Destiny Islands 1:0 (horizon included) | Wonderland 4:3 / 4:4 |
| --- | --- | --- |
| ik passes | 887 | 457 |
| bones: plain / to a target / two-bone IK (ground rays) / other | 48,890 / 799 / 730 (62) / 2,987 | 34,984 / 287 / 690 (183) / 2,838 |
| est. ms: plain bones / other bones | 126 / 41 | 84 / 34 |
| cos / sin memo: calls / misses | 69,868 / 29,094 | 33,209 / 14,757 |
| neon= line: motion (ik inside) / ik / clip8 / aabb / nodes | 368 / 273 / 116 / 66 / 59 | 278 / 205 / 115 / 81 / 71 |

So the skeleton's pass is the game thread's largest piece (ik ~190-260 us a pass, motion's own ~70-90 us more), and in
it the plain bones: ~2.6 us each on the Vita (~1,150 cycles at 444 MHz), where their NEON arithmetic (the fused
apply / P21 / product / scale of host/ovr/ik.c `ik_plain`) is ~150-300 cycles and the libm misses (~0.6 a plain bone,
two calls each) a few ms a window. A plain bone reads and writes ten 32-byte lines in five arrays (the bone's 48-byte
record, its x150 transform, its x158 local matrix, its x154 world matrix, its D_00351E10 row), sequential by bone and
cold each frame: ~10 misses at the Vita's memory latency is the cost. (The x86 host has the caches and qemu-arm models
none of it: on both the NEON block's own cost is what shows.)

`ikpf=1` (config `ikpf=`, host `KH1_HOST_IKPF`; 1 the default, 0 off, 2 the A/B): `ik_form` asks for bone i + 3's ten
lines (PLD) as it starts bone i, and for the first three bones' before the loop. A prefetch reads nothing the code
reads and writes nothing: every value is the same by construction. `ikpf=2` alternates it by neonprof's timed passes
(odd / even, the passes between them as the last timed one), and the `[RB] skeleton ikpf=2 A/B` line gives a timed
pass's plain bone in ns with and without it, at the same spots.

Checks (host, the island route): 140 of 140 digests the same as the build before, for ikpf 0, 1 and 2;
`KH1_HOST_IKCHECK=1` 23,864 passes compared, 0 differ; the selftest. The host's A/B (x86, large caches, its clock read a
system call) gives 4.69 against 4.85 us a plain bone: it shows the A/B's working, not the Vita's gain.

On the Vita: run `ikpf=2 neonprof=1` on the island (the horizon) and in Wonderland, read the A/B line; then `ikpf=1`
against `ikpf=0` for the `neon=` line's ik and motion ms. If the plain bone falls well below 2.6 us, the same is next
for motion's own loops (the curves' keys, the joints) and clip8 / aabb / nodes.

### natrb-9: the same for motion's own loops (`mopf`)

motion's own part (the pose builder without the skeleton's pass inside it) is ~70-90 us a pass on the Vita (0.0.247:
368 - 273 ms a window on the island, 278 - 205 in Wonderland): ~48 key curves a pass (each a channel record, its first
and last keys, a binary search in its keys, one row written: o->p150's pose or b->p30's joint), then the joints (each a
40-byte record and a 64-byte row of D_00573F10, its parent's row). `mopf=1` (config `mopf=`, host `KH1_HOST_MOPF`; 1 the
default, 0 off, 2 the A/B) asks for curve i + 3's channel, first and last keys and row as curve i starts, and joint
j + 3's record and row as joint j starts (the first three's before each loop). Only loads hinted; no value changes.
`mopf=2` alternates it by neonprof's timed passes and times each such pass from its start to the skeleton's pass:
`[RB] motion mopf=2 A/B (timed passes, the curves and joints): N ns a curve with the prefetch, M ns without`.

Checks (host, the island route): 140 of 140 digests the same for mopf 0, 1 and 2; `KH1_HOST_MOTIONCHECK=1`: 23,864
passes compared, 0 differ; the selftest. The host's A/B (x86, 470 against 419 ns a curve) shows the A/B's working, and
that on a host whose caches hold all of it the hints are a small cost: the Vita's line decides (with `ikpf=2`'s, in one
run: `ikpf=2 mopf=2 neonprof=1`).

## Step 3, again: what limits now (0.0.248-0.0.250) and natrb-10's census

The skeleton's A/B (natrb-8 / 9) is in 0.0.253. The logs since (0.0.248 Destiny Islands with the horizon, 0.0.249
Wonderland, 0.0.250 Traverse Town) put the GPU thread first on every scene: busy 1,231 / 1,280 / 1,470 ms a window on
average against the game thread's ~1,000, 1,517-1,853 in the heaviest windows. clip8 / aabb / nodes (~200-250 ms a
window on the game thread) are the map's grid and collision (grideff, mapcoll), not renderer B's.

Renderer B's share of the GPU thread a window (0.0.248, the island): its ops recorded 64 ms (2,664: the batcher and new
commands 31, the records' assembly 18, the matrices' fold 15, the matrices into the ring 8, the joins 8), and in the
submit in its forms: draws 74 ms (2,579, ~29 us each), texture sets **42 ms (2,168, ~19 us each)**, programs 3, other 67
(a scene's begin 37 and end 22, which wait for the GPU, and target uploads 10).

A texture set's own GL calls (glBindTexture, vitaGL's palette pointer, the parameters when they change) are cheap; ~19 us
says most sets take the loose way (loose_texture: the texture's GS memory read and compared with the kept texels) or wait
on something. natrb-10 counts it: vitagl.c `kh1_vita_rbt_*`, the texture sets in natobj's forms by their way (a cache
slot's, loose, a target's picture, nothing bound), with their us, and how many set a palette pointer and how many set
the parameters. Vita line: `[RB] natobj's texture sets: N ms (n) a cache slot's, N ms (n) loose (GS memory read), N ms
(n) a target's, N ms (n) nothing bound; n with a palette, n with the parameters set`. With `drawsplit=1` (a packed draw
in ~8 timed by phase) and `subtime=1` (the submit by step and the texture bind by part) in the same run, the draws' ~29 us
and the sets' ~19 us split, and the next cut follows.

## natrb-11: the horizon in 0.0.255, and two cuts on the GPU thread

0.0.255 at the island's horizon (config `ikpf=2 mopf=2 drawsplit=1 subtime=1 neonprof=1`): 47-52 pictures a window, the
GPU thread 1,709-1,848 ms busy; 0.0.247 at the same spot: 56-58 pictures, 1,725-1,791 ms. The GPU thread is as busy, so
its work a picture grew: 30.5 -> 36 ms. Of that:

- **the profiling**: subtime reads the clock at each submit step, ~150,000 reads a window at the horizon at 678 ns each,
  **~100-110 ms a window** (~2.1 ms a picture); drawsplit's samples a few ms more; neonprof's are on the game thread;
- **renderer B's ops per picture are the same** (107 / 111 natobj ops; 5,200-5,600 a window, against ~2,600 on the
  island's average), and its GPU-thread work a picture (~7.8 ms with the profiling's share in it, 6.1 before) moved by
  about that share; the other ~3 ms a picture are outside renderer B's lines (the same builds also carry natra-1..3 and
  the command menu's triangle).

The ikpf / mopf A/B (timed passes, all windows, weighted by bones / curves): ik's plain bone **2,210 against 2,406 ns**
(island, -8.1 %) and 2,239 against 2,333 (world 11, -4.0 %); motion's curve **1,046 against 1,107 ns** (-5.5 %) and 1,058
against 1,243 (-14.9 %). Both stay on (the defaults 1).

Renderer B's GPU-thread work at the horizon, a window: its ops recorded ~136 ms (5,600), in the submit its draws ~189 ms,
its texture sets ~42 (4,500, all a cache slot's with a palette pointer, none setting parameters). drawsplit: a natobj draw
~27 us in the port's part (matrices the largest step) and ~13 us in vitaGL's call.

natrb-11's two changes (host/vita/vitagl.c, both leaving every GL call's arguments as they were):

- **`opsample=8`** (config `opsample=`; 1 every op as before, 0 none, a power of two otherwise): the submit timed every
  op with two clock reads for the `gpu ops`, `gpu parts` and `[RB]` lines' sums, ~51,000 ops a window at the horizon,
  **~69 ms a window**, profiling or not. Now one op in 8 is timed (a pseudo-random pick, as drawsplit's) and its us x8;
  the counts stay exact. subtime=1 still times every op.
- **`rbmat=1`** (config `rbmat=`; 0 as before, 2 the check): natobj's draws (its vertex forms) set their matrices without
  matdedup's compare and its copy into the program's kept matrices (~768 bytes each way a draw, ~5,200 draws a window at
  the horizon): a part's bones are its own, so the compare finds them the same almost never. The rows set are marked not
  kept, so no later draw takes stale ones. `rbmat=2` makes the compare (and keeps the copy) and counts what rbmat=0 would
  have kept: `[RB] rbmat=N: n natobj draws' matrices set without matdedup's compare and copy; check: n compared, n kept
  under rbmat=0`. If that count is not ~0, rbmat=0.

Checks: both are Vita code (host/vita, not built on the host): arm-vita-eabi-gcc with -Wall, no warnings in the new code;
the per-op sums are read only by the log lines (main.c's gpu ops / gpu parts lines and keys_natobj.c's [RB] lines).
On the Vita: the next run without the profiling keys gives the clean count; `rbmat=2` once (any scene with characters)
for the check line.

## natrb-12: the horizon in 0.0.256, and a copy left out on each thread

0.0.256 at the island's horizon, with no profiling keys: 56-60 pictures a window (0.0.247's level again). The game thread
is busy 1,697-1,785 ms and the GPU thread 1,700-1,786 ms a window, so both now limit. The GS worker waits ~880 ms a window
for the GPU thread, and the game waits ~100 ms for the GS worker.

Renderer B's share at the horizon, a window:

| Thread | Work | ms | Count | Each |
| --- | --- | --- | --- | --- |
| Game | part tasks (all states) | 215 | 22,347 | |
| Game | natobj's draws (state 4) | 109 | 5,658 | ~19 us |
| Game | model draws (mdldraw) | 104 | 1,893 | |
| Game | skeleton: ik's plain bones (0.0.255, profiled) | 215 | 77,789 bones | ~2.4 us |
| Game | motion without ik (0.0.255) | ~125 | 68,834 curves | |
| GPU | natobj ops recorded | 164 | 5,978 | ~27 us |
| GPU | natobj draws in the submit | 144 | 6,080 | ~24 us |

The host's island route (x86, KH1_HOST_CLOCK, temporary timers, the clock's own ~230 ns a read taken out) splits a natobj
draw on the game thread, ~5 us there:

- kh1_vu1_obj_draw ~1.8 us (the payload copied into the pool, the hand-over);
- the part's lookup and checks ~1.3 us;
- the payload's build ~0.9 us;
- the later bone groups ~0.45 us.

The GPU thread's recording of a natobj op splits the same way: no single step leads.

- The batcher and the new command take ~2.6 us on the host, spread over the target lookup, the state record, the key
  and the open.
- The fold is the largest step on the host (its C form; on the Vita it is NEON).

None of these is one hot spot: the time is in many touches of memory a part. natobj's runs cannot be joined either.
Each part's matrices sit at home 0, so a run joins only when its bones are the draw before's, and a CLUT command comes
before 4,765 of 5,978 runs.

natrb-12 takes out one copy of the part's matrices on each thread. Every byte drawn is the same.

- **`rbpay=1`** (config `rbpay=`, host `KH1_HOST_RBPAY`; 0 as before, 2 the check): natobj's payload is written where
  it is handed over from, the GS queue pool's room (vu1.c `kh1_vu1_obj_room`). Before, it was built in `no_pay` and
  copied there, ~0.8-2 KiB a part each way.
  - The first bone group's GS flush (`kh1_dma_send_skipped` phase 0, which may run the DMAC's handlers) now comes
    before the room is taken.
  - A part with no program (num < 0) still builds in `no_pay`, where natobj_test reads it.
  - `rbpay=2` builds both and compares them.
- **`rbcms=1`** (config `rbcms=`, host `KH1_HOST_RBCMS`; 0 as before, 2 the check): the GPU thread's natobj ops (the
  lit forms) read their matrices where the payload holds them in the pool (pipes.c `cms_at`). Before, they were copied
  into `nat_cms` first.
  - Such an op never stays open past its payload, and the payload's room is freed only after the op is drawn.
  - `rbcms=2` still copies the matrices and compares them when the op is drawn.

Vita line: `[RB] rbpay=N: n natobj payloads written in the pool's room (no copy); check: n compared, n differ; rbcms=N: n
natobj ops' matrices read in place; check: n compared, n differ`.

Checks on the host:

- **Island route** (140 GS digests): the same with both off, on and in the check mode.
- **Check mode**: 58,505 payloads and 58,711 ops compared, 0 differing.
- **Timing**, two runs of each with KH1_HOST_CLOCK (the `natrb-12: natobj draws` exit line):
  - natobj's draws on the game thread: 216 / 218 ms off, 200 / 207 ms on (~-6 %);
  - the recording's assembly of natobj's ops: 76 / 78 ms off, 55 / 57 ms on (~-27 %);
  - the rest of the recording: unchanged within noise.
- **Vita**: both files checked with arm-vita-eabi-gcc -Wall, no warnings in the new code.

Expected on the Vita at the horizon: a few ms to ~10 ms a window on each thread. That is a small cut. The larger costs
(the ~19 us a natobj draw on the game thread, ik's plain bone, the vitaGL draw) are memory-bound spread work that a copy
less does not remove.

## The matrices' fold once a mapping, its rows fetched ahead (`rbfold`, 2026-12-18)

The action plan's B1 ([vita-native-pipeline-action-plan.md](vita-native-pipeline-action-plan.md) §5) asked for the
fold's coefficients computed once per mapping. Before writing it, the console's own logs were read again: every saved
window with the `[RB] recording of natobj's ops` line, 0.4.0 to 0.4.41 (KH-Vita/logs and ../logs, `rbprof=1`).

### What the logs say

Median of each log's windows, the recording of natobj's ops by part (ms a 2 s window, sampled 1 op in 8, x8):

| builds | recording | ops | fold | batcher and new commands | fold a op | batcher a op |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 0.4.3 - 0.4.11 (`recthread=0`, core 2) | 64 - 113 | 2,300 - 3,800 | 18 - 37 | 23 - 40 | 8.0 - 10.5 us | 8.8 - 10.6 us |
| 0.4.13 - 0.4.41 (`recthread=1`, core 3) | 150 - 440 | 2,600 - 6,500 | 45 - 152 | 55 - 144 | 13.6 - 25.4 us | 16 - 26 us |

- Every part of an op doubled at 0.4.13, together: the work did not change, the thread did. `recthread=1` put the
  recording on core 3, shared with the sound's mix and ticks (priority 9c, above the recording's a0) and the system.
- At the island's horizon (windows of over 4,500 natobj ops: 0.4.30 - 0.4.41, 0.4.34's three rap3fast runs) the
  recording thread is busy the whole window (1,946 - 2,010 ms of 2,000), with 880 - 950 ms of CPU and ~900 - 1,080
  preemptions; the GS worker waits for it 56 - 334 ms a window. There the recording is on the critical path, and a
  natobj op's time counts.
- Before `recthread` the fold was ~0.6 us a matrix, ~260 cycles of the A9 for a NEON fold of ~30 instructions, and the
  five coefficients (two divides and kh1_depth_f32) once a call. The rest is waiting for the matrices' lines: the game
  thread writes them on core 0 into the pool's room (`rbpay`), the recording reads them in place (`rbcms`).

So B1 alone (the coefficients) saves little, ~0.1 - 0.3 us an op. The larger part is memory, which fetching the rows
ahead can hide: a matrix is two 32-byte lines, and the A9 keeps several line fills in flight.

### rbfold

`host/port/natdraw.c` `kh1_nat_fold`, config `rbfold=` (keys_natobj.c), host `KH1_HOST_RBFOLD`:

| value | what |
| --- | --- |
| 1 (default) | the coefficients kept for the last mapping (`FoldCtx`: w, h, scale, ox, oy by their bits, OFX, OFY, the X shift, the Z format), computed again only when one changes; the NEON fold fetches matrix i + 3's two lines while folding matrix i; `pipes.c` `r_native_op_in` fetches an op's first three matrices as it starts, and natvb's record loop four records ahead |
| 0 | as before |
| 2 | check mode: on a kept key the coefficients are computed again and compared by their bits (counted), the call's own used; no fetching ahead |

- The coefficients are the old expressions in the old order, so the same bits on the Vita (VFP, no excess precision)
  and on the host's SSE build. x87 would round the old path's `ax` differently before `bx`: `natdraw_test` is now built
  with `-msse2 -mfpmath=sse -ffp-contract=off`, as census builds the host.
- Only the recording thread folds (`kh1_nat_fold*` are called from pipes.c alone), so one kept mapping needs no lock.
  P12's lit form (`kh1_nat_fold_lit`) folds one matrix a call: it gains the most from the kept coefficients.
- Nothing is read that was not read before; a fetch ahead past an op's last matrix is never issued.

Vita line: `[RB] rbfold=N: n folds on kept coefficients, n coefficients made (n matrices folded); check: n compared,
n differ`. Host exit line: `kh1-host: rbfold=N: ...`.

Tests: `natdraw_test` `rbfold()` (x86 SSE and ARM NEON under qemu-arm): 6,000 calls changing one input of the mapping
at a time (zero sizes, negative zero scale / ox / oy, Z16 / Z24 / Z32, X shifts), each folded with rbfold 0, 1 and 2,
and the lit / packed forms: the same bytes; the check mode finds no kept coefficients differing.

Host, the island's 7,000-frame replay (di_jump, the census build of this tree with rbfold 0, 1 and 2): the same
submission hash (aece6c76) and every frame's digests the same in the three; rbfold=1 folded 110,291 times on kept
coefficients and made them 9,235 times (92 % kept); rbfold=2 compared 110,291, 0 differing. The host cannot time the
A9's line fills: the gain is the console's to measure.

Console test: `rbfold=1` (the default) at the island's horizon, against 0.4.41's log at the same spot. Read the `[RB]
recording of natobj's ops` fold part per op, the recording thread's CPU (`threads:` rec) and the GS worker's wait for
it (`recording: ... the GS worker waited`).

### Console result of rbfold (0.4.42)

0.4.42 (`rbfold=1`, `rbprof=1`) at the island's horizon (eye -1766 -629 -2809), against 0.4.41 and 0.4.40 at the same
spot (eye -1721 -618 -2849). Windows of over 4,500 natobj ops, medians (IQR in brackets):

| | 0.4.40 | 0.4.41 | 0.4.42 rbfold=1 |
| --- | ---: | ---: | ---: |
| windows | 79 | 57 | 54 |
| natobj ops a window | 6,420 | 6,372 | 6,368 |
| the fold, a op | 21.9 us | 22.0 us (18.1 - 28.0) | **14.6 us** (10.1 - 19.5) |
| natobj's recording, a op | 61.5 us | 67.3 us | 58.9 us |
| the batcher and new commands, a op | 22.4 us | 25.0 us | 24.1 us |
| the recording thread's CPU, a picture | 16.15 ms | 16.02 ms (15.90 - 16.08) | **15.77 ms** (15.68 - 15.86) |
| the recording thread busy | 1,992 ms | 1,993 ms | 1,990 ms |
| the GS worker's wait for it | 117 ms | 56 ms | 102 ms |
| pictures (p50) | 59 (34.1 ms) | 59 (33.7 ms) | 60 (33.7 ms) |

- Folds on kept coefficients 14,475 a window, coefficients made 600 (96 % kept).
- The fold's part fell ~34 % a op. Those parts are timed on the clock, preemptions included; the thread's own CPU fell
  ~0.25 ms a picture (~1.5 %), the IQRs apart.
- The recording thread is still busy the whole window and the GS worker still waits for it (noisy, 56 - 117 ms across
  builds): the fold was ~1/4 of natobj's recording, and core 3's sharing with the sound is the larger limit.
- Kept (the user's consumption goal: less CPU a picture). Next on this thread: the batcher and new commands (~24 us
  an op, plan B2 step 1, measured first) and the recording's place on core 3.

## The recording thread's priority (`recprio`, 2026-12-18)

With `recthread=1` (the default since 0.4.13) the recording runs on core 3 at the game threads' priority (0xa0
in the `threads:` line), below the sound's tick and mix threads (0x9c, `sndprio=-4`), the sound's output (0x90) and
the log (0x98). 0.4.42 at the island's horizon (54 windows of over 4,500 natobj ops), core 3's CPU a 2 s window:
recording 937 ms (916 preemptions), sound mix 374, sound ticks 148, sound out 48, log 7: ~1,514 ms of the app's, the
rest the system's. The recording thread is busy the whole window and the GS worker waits for it 56 - 117 ms.

`recprio=N` (config.txt, gsqueue.c `kh1_recq_prio`) adds N to the recording thread's priority when it is made: 0 (the
default) as before; -5 puts it above the sound's tick and mix threads on core 3 (still below the sound's output and the
log). Priority moves time between threads, it does not cut work: judge it by the GS worker's wait for the recording
(`recording: ... the GS worker waited`), the pictures and their p95 in the heavy windows, and the sound's short
buffers (`sound: ... buffers played (N short)`), which a recording above the mixer could starve. The 0.4.42 run was
at the 30 pictures/s cap at that spot (59 - 60 pictures a window); the windows below the cap show more.

The startup line says it: `kh1-vita: recthread=1: the recording on its own thread (reccore=3, recprio=-5: priority
0x100000fb), ...`.

### Console result of recprio=-5 (0.4.43, with the parent session's ncblock)

0.4.43 at the island's horizon, windows of over 4,500 natobj ops (0.4.42: 54, 0.4.43: 69), medians:

| | 0.4.42 (recprio 0) | 0.4.43 (recprio -5) |
| --- | ---: | ---: |
| the recording thread busy / CPU / preemptions | 1,990 / 937 / 916 | 1,311 / 1,034 / 737 |
| natobj's recording a op (clock) | 58.9 us | 32.9 us |
| the GS worker's wait for the recording | 102 ms | **0 ms** |
| pictures a window (most windows) | 58 | 60 |
| frame interval p95 / longest | 41.1 / 45.3 ms | 38.6 / 41.7 ms |
| sound mix / ticks CPU | 374 / 148 ms | 291 / 111 ms |
| sound buffers short (whole run) | 13 in 86 windows | **7,714 in 99 windows** (77 with some) |

- The recording's CPU a op did not change (~0.15 ms); its clock time halved: the doubling seen since 0.4.13 was the
  waits behind the sound and the system on core 3, as read above.
- The worker no longer waits and the horizon held 30 pictures/s (the owner: the first time there), but core 3 is over
  full: recording ~1,030 + sound ~520 + the system's share do not fit in 2,000 ms, and with the recording above the
  mixer the sound lost ~120 ms a window and played short (the owner heard it freeze and hiss).
- The game thread's change in the same VPK (ncblock, the natch builders) lost on its own lines (builders ~122 -> ~142
  ms a window) and is off by default since: the smoother frames are recprio's.
- recprio=-5 alone is not kept: the next run moved the sound off core 3.

### recprio=-5 with sndcore=12 (0.4.43, config only), made the default

The same build with `sndcore=12` (the sound's tick and mix on cores 1-2; its output on cores 0-2) and `recprio=-5`,
65 windows of over 4,500 natobj ops at the horizon, then a fight on the beach:

| | 0.4.42 | 0.4.43 recprio -5 | 0.4.43 recprio -5, sndcore 12 |
| --- | ---: | ---: | ---: |
| sound buffers short (whole run) | 13 in 86 windows | 7,714 in 99 | **1 in 128** |
| the GS worker's wait for the recording | 102 ms | 0 | **0** |
| pictures a window | 58 | 60 | **60** |
| frame interval p95 (median) | 41.1 ms | 38.6 | 39.7 |
| the recording thread busy / CPU | 1,990 / 937 | 1,311 / 1,034 | 1,217 / 1,030 |
| the sound's tick + mix + output CPU, its core | 570, core 3 | 448, core 3 | 610, core 1 |
| the GS worker CPU / preemptions | 1,186 / 432 | 1,143 / 186 | 1,169 / 497 |

The owner: the horizon steady at 30 pictures/s, the sound clean, the fight steady, the GPU ~5 % from full. The sound on
core 1 preempts the GS worker more often but the worker had the room (no wait, no lost pictures).

The default since (main.c, at the recording thread's start): with the recording thread on core 3 (`recthread=-1` on a
console whose fourth core takes a thread) and no `sndcore=` line, the sound goes to cores 1-2 (`sndcore=12`); with no
`recprio=` line the recording gets -5 when the sound is off its core and 0 when an explicit `sndcore=` puts the sound
there. A recording thread that its core refused (any core) keeps the game threads' priority. The startup line:
`kh1-vita: recprio (default)=-5, the sound's tick and mix off the recording's core (sndcore=12, moved off core 3 by
default)`. Off switches: `sndcore=3` (as before: recprio then 0) or `recprio=0`.

## B2: the draws' cuts at the CLUT commands (census, 2026-12-18)

0.4.43 at the island's horizon: of ~6,400 natobj runs a window none joins the draw before; 5,163 are a command of their
own after a CLUT command, 1,253 for another reason. Each is a draw on the GPU thread (~26 us of submit each, the
`draws` part of the submit line) and on the GPU, which had ~5 % to spare there. The old `paljoin census` line reads 0
at the horizon: no run is kept apart by its palette alone, so the texture changes too.

`rbcut` (cmdbuf.c `rb_cut`, from vb_join's first refusal; counted with `rbprof=1`) says, for each run a CLUT command
keeps apart, what else differs from the draw before: the draw before not a cached native draw, cull mode, vertex kind,
the texture entry (and of those: the key differs only in TEX0; the sampler too; the pipelines or uniforms too; the same
texture format), the palette slot alone, the key, nothing else; the CLUT command's kind (no-op, CPU fill, readback); the
run's matrices over the draw's; both draws opaque; and whether a draw among the 16 commands before has the run's
texture, palette and key (a reorder would join them). The Vita prints it a window:

`kh1-vita: [RB] rbcut (B2 census): N runs after a CLUT command; ...`

What it decides: runs that differ in the texture alone call for a draw that reads several textures (per-run texture
index, GXM's up to 16 texture units) or an atlas; runs with the same state a few commands back call for a reorder
(opaque draws only); runs whose key differs beyond TEX0 cannot join without more shader variants. The host's replay
cannot answer it: natvb (the cached runs) lives in the Vita's GPU memory.

### The census on the console (0.4.44), and what it rules out

0.4.44 at the island's horizon (37 windows of over 4,500 natobj ops), a window: 6,556 natobj runs drawn, none joined;
5,282 cut after a CLUT command, 1,274 for another reason. Of the 5,282:

| what else differs from the draw before | runs |
| --- | ---: |
| the draw before not a cached native draw | 178 |
| the texture entry | 5,103 |
| of those: the key differs only in TEX0 | 2,769 |
| of those: the sampler differs too | 2,320 |
| of those: the pipelines or uniforms differ too | 14 |
| of those: the same texture format | 5,103 |
| the palette alone, the key alone, nothing else | 0, 0, 0 |
| the CLUT command a no-op (no fill, no readback) | 5,281 |
| the run's matrices over the draw's (the same home) | 5,103 |
| both draws opaque | 0 |
| the same texture, palette and key among the 16 commands before | 598 (none opaque) |

- Every cut is a texture of its own (the same format), half of them with another sampler (wrap or filter), every
  draw blended or reading the frame, and every run's matrices at the same home as the draw before's.
- Joining them would take, at once: a draw that samples several textures (each with its palette) and picks one a
  run, the samplers' differences in the shader, and the runs' matrix indices moved (their vertices are in natvb's
  memory, read in place: a copy and a rewrite of every vertex, the cost the cached runs exist to avoid). The picking
  is fragment work on a GPU that had 5-10 % to spare there.
- A reorder cannot help: no draw is opaque, and only 598 a window have their state a few commands back.
- So B2's joins are not taken. The CLUT commands are no-ops (no GPU operation), so the cost is the draws themselves:
  ~28 us of submit each on the GPU thread (`draws` 185 ms for 6,662 at the horizon). The next measure is where that
  goes (`drawsplit=1`: the port's part against the fork's call), before any change to it.
- `rbcut=1` (config.txt) runs the census; 0 since (it cost ~3.6 us an op in the recording: the joins part 2.8 -> 6.4).

## Transfers over two targets, and the T8H / T4H formats (#496, a census)

`tgt_at()` (host/port/cmdbuf.c) names only the first target a transfer covers, and `cpu_pages()` gives T8H, T4HL and T4HH
the page sizes of T8 and T4, where gsmem.c has 64 x 32. Both came from reading the code. Both cases occur on the
five benchmark routes; no visible effect was found, so nothing was changed. (Pictures were held and compared in the storm
only; the other routes' evidence is the counts below. No comparison with the host's software picture was made.) Whole runs on Vita3K with a temporary count:

| route | uploads | over two targets | T8H / T4HL / T4HH uploads | copies, CLUT loads over two targets |
| --- | --- | --- | --- | --- |
| tt | 208,127 | 100,246 | 4 / 5 / 5 | 0, 0 |
| storm (room 5) | 246,516 | 1 | 4 / 5 / 5 | 0, 45,456 |
| di3scene | 185,802 | 0 | 3 / 5 / 5 | 0, 0 |
| dj | 101,713 | 0 | 4 / 5 / 5 | 0, 0 |
| gummi | 289,779 | 0 | 2 / 5 / 5 | 0, 0 |

**tt.** The slot capture is two targets from page 0x1b0, 256 wide (24 pages) and 512 wide (48 pages). The second gets
none of the uploads into the pages they share. It was opened 333 times after such an upload, and each time its pass
covered it whole and loaded nothing. Its 333 samples after that read the GPU's new pixels; the other 2,364 samples of a
missed page went to GS memory by `cpu_pages`.

**The storm.** A pass with FRAME = 0 (page 0, FBW 0) makes a second target over the display, 0 pixels wide, so it holds
nothing. 469 draws with a TEX0 of buffer 0, width 0 sample it. The 60 looked at are sprites less than a pixel across. With all of them
dropped, or read from GS memory, 8 held pictures of frames 7108-7632 are byte-identical. The CLUT loads name the display,
which is the right one.

**T8H.** `cpu_pages` marked other pages than the format's (buffers that start inside a page included) for 3,790 to 14,860
uploads a route, and none of its 1,984,758 tests came out differently. The one such upload into a target is the font's
at block 0, into the display's upper bytes. In the storm each display pass after it covers the display whole
(#497, below: the picture of the upload's own frame was replaced all the same).

**When this would matter:** a pass on the wider slot capture that does not cover it whole, after an upload into the shared
pages. Naming every covered target would then be right, but in tt it hands 100,246 more uploads to the GPU side.

## Uploads into a target's upper bits (config `pendhi=`, default 1, #497)

A T8H upload owns the top byte of a CT32 word, T4HL and T4HH one half of it each (gsmem.c `put_at`). `pend_write` had a
case for CT24 only, so such an upload's blocks went into a render target as whole words of GS memory: the pixels' colour
was replaced by whatever GS memory held there, which is not what the GPU drew.

What one upload changes, by vitagl.c's own `pend_write` on the host (random target over other random GS memory;
whole and partial blocks alike):

| format | bits changed in GS memory | in the target, `pendhi=0` | `pendhi=1` |
| --- | --- | --- | --- |
| T8H | ff000000 | ffffffff | ff000000 |
| T4HL | 0f000000 | ffffffff | alpha only |
| T4HH | f0000000 | ffffffff | alpha only |

A target's alpha is on the 0x80 scale (0x80 is stored as 255), so a nibble's change moves other bits of the stored byte; read
back on the GS's scale, it is the format's nibble alone. CT32 and CT24 uploads are written as before.

- **Into the display nothing is written** and nothing is pended: its pixels are CT24, with no upper bits.
- **Other targets** get the alpha bits by the CPU after a wait for the target's last scene, as partial blocks do. The GPU's
  copies (`pendgpu`, `pendkeep`) and the held-block stamps are not used for such a block.
- **Not exact:** an alpha above 0x80 is stored as 255, so the nibble a T4HL / T4HH upload keeps is then taken from 0x80. And one
  format serves a pending block: when a colour upload and an upper-bits one pend different words of one block, all are
  written whole, as before. The log counts those ("mixed"): none on the five routes.
- `pendhi=0`: as before. `pendhi=2`: 1, the display's blocks pended too, and the pixels whose colour 0 would have changed counted.
- Log: `kh1-vita: pendhi=N so far: ...` each window, and a line for each of the first 8 uploads.

**Which routes reach it** (Vita3K): only the font's T8H upload (BP 0, 256 x 1024) into the display, while loading. No T8H or
T4H upload reached another target, so the alpha path has only been run by the host test.

| route | game frames of the uploads (they move by 1 or 2 between runs) |
| --- | --- |
| tt, dj | 2540, 2854 |
| di3scene | 2540, 2848 |
| gummi | 2540 |
| storm (room 5) | 3054, 3389 |

**What the display showed.** On all five routes the upload comes after the frame's display pass, and the display's pending
blocks were written at that frame's end, before the present. So `pendhi=0` replaced that one picture, all 512 x 448 pixels, with
GS memory's words, which were black at each of these uploads. The 12 display passes logged after each upload covered the display
whole with no load, so later pictures were not touched. Whether the replaced picture was black anyway (it is in a load)
is not known: Vita3K does not let the CPU read the GPU's pixels (its control fails, with `disable-surface-sync: false` too),
and the window grabs there came back empty. Held pictures in play (4 a route) are byte-identical with 0 and 1.

### Copies of a target's upper bits (#543)

**The report.** On the console (0.8.324) Monstro's chambers showed a box at the top left, x 0 to 64 and y 0 to 256 of the
display: the picture's own columns 64 to 128 once more, to the bit. It came and went about ten times a second; the 3D
target was right and the HUD lay over the box.

**The cause.** Every room's texture sheet is a T8H image at block 0 (`roombg.c`, 256 x 1024): it lies in the upper byte of the
display's CT24 words, and from its row 896 on in the Z area's. A map can animate a texture by copying a cell of the sheet onto
another (`texanim.c` `func_00101a18`, a GS local copy). Monstro's map (pi00_04, rooms 12:5 to 12:10) does so with a cell of
64 x 256: the only one of the disc's 52 texture animations (127 room maps read) that is in an upper-bits format. The recorder
names a copy's targets by its pages, so this one went from the display to the display, and `KH1_GXM_BLIT` moved the *pixels* at
the transfer's numbers. #481's `blit_map` saw a target on both sides and let it pass.

The copies are as old as the blit. Until #413 those rooms' walls were black, and a copy of black over black does not show.

**The rule** (`vitagl.c` `bm_apart`, `blit_map`), for a T8H, T4HL or T4HH rectangle:

- In the pages of the display, the Z area as colour or the movie frame (CT24 pixels) it touches no target. GS memory's
  model makes every local copy itself, and the texture cache reads the sheet there.
- In a CT32 target's pages the copy's bits are pended from GS memory, as an upload's are: alpha alone, no colour. Not exact: a
  source whose alpha the GPU drew is not in GS memory. No route has such a copy.
- `pendhi=0` moves whole pixels, as before. The `pendhi=` line ends with the number of such copies, and they are among the
  `blitmap=` line's copies "in no target's blocks".

**Host test.** `pendhi_test` runs `blit_map` on 12 kinds of copies, Monstro's first; on the code before, 7 are wrong. The colour
copies (#454's path) and Destiny Islands' T4 one (#481) are as they were.

**On the console** (0.8.325, 2026-12-28): 36 pictures of rooms 12:5, 12:7 and 12:8 in wide screen and 12:10 at 4:3, none with the
box; with `pendhi=0` 5 of 14 in 12:5. No `blits:` line has a copy from the display to the display any more (26 of 70 with `pendhi=0`).

## rbgjoin: the HUD's two palettes in one GPU scene (config `rbgjoin=`, default 1, #491)

Every picture from the first room on (events too, not only with the HUD on screen) reads two CLUTs from the display
target, CBP 0x0000 and 0x0002. `rbgpu` (docs/gs-clut-readback.md) has the GPU draw each into a palette buffer, and each
was a GPU scene of its own for 256 texels. With `rbgjoin=1` a palette target is 32 x 17 instead of 16 x 17 and holds two
palettes, one after the other in memory. A palette made while the scene of the one before is still open goes into that scene, as
the target's second (`vitagl.c rbg_make`). `rbgjoin=0`: a scene and a 16 x 17 target each, as before.

- **Still open** means: no scene was numbered, fenced or ended since the first palette's draw (`scene_no`, `fenced_to`,
  `vglGetSceneFence`). A draw that samples the first palette is in another target's scene, which has its own number, so
  the second is never added after such a draw. A flush, a wait or another target's scene between the two gives the
  second its own scene and target.
- **One palette wanted:** it has the first half; the second half's old entry is dropped when its target is drawn again, and
  the draws that bound either half are waited for first (as before, normally long done).
- 8 targets are still taken in turn, at most 4 a scene, so a palette lives at least as long as before.
- Log, each window: `kh1-vita: rbgjoin=N: J CLUTs drawn in the scene of the one before`; J is half of the `rbgpu=` line's
  drawn count when every pair is joined.

**The layout.** The first draft (#485's) put the palettes in a 16 x 33 target. On Vita3K the last row stayed black, so the
second palette lost its last 4, 8 or 12 entries, by where the target's memory starts (why is not known, nor whether the
console does the same). The held pictures were still identical. 32 x 17 needs no second tile and has no such row.

**Measured on Vita3K** (one VPK, `rbgjoin=0` and 1, `gputime=1`; "?" scenes for each 60 pictures, frames 2,700 on):

| route | 0 | 1 |
| --- | ---: | ---: |
| tt (Traverse Town) | 195 | 135 |
| dj (Deep Jungle fight) | 377 | 325 |
| room 5's storm | 180 | 120 |

Every pair was joined. The time saved is not measured; #485 estimated ~0.3 ms of the console's GPU a picture.

**Batch 121's `gs.snap.pages` was not the join's work** (di3scene, frames 3,300-7,200: 1,798 pages with 0, 4,225 with 1).
In the runs that read high, and in none that read low, the log has `pipes: the frame's copy failed (no memory: the
texels' copy, 256 KiB asked ...)` at the GS worker's frame 2,909, in the scene's loads, with newlib's 160 MiB heap all
but full. The GPU frame then runs on the GS worker for 60 frames (docs/gs-frame-op.md) with `texsrc` 0, and a load
copy that `gsimage.c load_kept` makes in that time is marked not `own`. It keeps that mark for as long as its bytes come
again, long after the copies are back: its upload is stored from the kept blocks (`biggen=`), not bound to its source,
and the frame copy takes its pages again every picture (here 2 loads of 20 blocks, ~120 pages a 2 s window).

| di3scene, frames 3,300-7,200 (Vita3K) | the copy failed | `gs.snap.pages` | `gpu.gsreads` |
| --- | --- | ---: | ---: |
| `rbgjoin=0` | no | 1,798 | 12,061 |
| `rbgjoin=1`, two runs of the same VPK | no | 1,723 and 1,611 | 12,061 |
| `rbgjoin=1`, batch 121 and its repeat | yes | 4,187 and 4,225 | 12,762 and 12,763 |
| `rbgjoin=0 texcachemb=56`: a larger texture cache, so the heap ran out with the join off | yes | 4,114 | 12,763 |

Of 9 di3 runs with 1 the copy failed in 2; of 13 with 0 or from before the join, at the default cache, in none. That is too few to
say whether the join moves the chance. The heap ends this load with under 600 KiB to spare either way.

To tell the two apart in a log: look for the "frame's copy failed" line and a `biggen=` count that stays above 0.

**`rbgpu=2` says nothing on Vita3K:** the CPU does not see the GPU's pixels there, and develop without this change
"differs" in as many (13,938 of 17,318 on dj; the drawn side reads back as 0). It is owed on the console. In its place a
diagnostic build drew each new palette a second time the old way, a scene and a 16 x 17 target of its own, and showed
both on the screen. Held pictures alone are a weak check here: with the second palette's rows deliberately mixed up, all
8 of dj's stayed identical.
