/* The Vita runner (docs/vita-build.md): main() calls the game's own main, func_00100558, on the
 * null platform's GS model and DMA walk (host/null/) with the Vita's own screen, controls and
 * threads (host/vita/).  It reads the user's own disc image from ux0:data/kh1/ (never shipped in the
 * VPK) and writes a log there.
 *
 *   ux0:data/kh1/kh1.iso      the user's disc image (2048-byte .iso, or a raw .bin as kh1.bin)
 *   ux0:data/kh1/config.txt   optional "key=value" lines:
 *       iso=PATH              another image path
 *       title=N               at the title overlay's entry call ask for game state N (2: a new
 *                             game, Dive to the Heart; -1: stay at the title).  Default 2.  The
 *                             title screen itself is dktitle.x: once its C is complete
 *                             (session 132, host/port/ovl.c) the title runs and this is unused;
 *                             until then nothing draws it: see kh1_ovl_entry.
 *       trace=N               the host's KH1_HOST_TRACE levels into the log (default 1: disc reads;
 *                             2 adds the chain walk's line per DMA send, which costs speed)
 *       frames=N              exit after N frames (default 0: never)
 *       gpu=N                 session 136: 1 (the default) draws with the GPU (host/vita/gxm.c) when its
 *                             shaders can be had (ur0:data/libshacccg.suprx, or the cache in
 *                             ux0:data/kh1/shaders/); 0 keeps the GS model's software picture
 *       pad=PATH              session 137v: a host pad script (tests/host/pads/, host/null/pad.c) played instead of
 *                             the Vita's controls, e.g. ux0:data/kh1/dive.txt
 *       padlog=LO-HI          2026-11-03: every 16th frame from LO to HI, the game's pad (reads, held, pressed), the
 *                             player's position and facing, the command menu's top list (the 4th slot's id: 0x36
 *                             Save, 0 "?") and each command object's range test (cmdmenu func_0012cd10)
 *       cdbulk=0              2026-11-15 (docs/di-slow-stretch.md): each disc read asks the file system for one sector
 *                             at a time, a seek and a 2048-byte read each (as before); 1, the default: one seek and
 *                             one read a request (host/port/cd_image.c); 2: as 1, each such read compared with
 *                             the sector-at-a-time one (check mode).  The `disc:` line has the time and the counts
 *       loadprof=LO-HI        2026-11-15 (opt-in): a `loadprof` line for every game frame from LO to HI: the
 *                             microseconds since the frame before and, of them, the vblank wait, the wait for the
 *                             GS worker, the DMA walks and the disc reads (the rest is the game's code), with the
 *                             GPU thread's submit and its waits for the GPU over the same time (docs/di-slow-stretch.md)
 *       vu1=N                 1 (the default) runs VIF1 and the VU1 microprograms (host/port/vu1.c), so the 3D
 *                             (maps, characters) reaches the GS; 0 skips them as before (the 3D stays black)
 *       vu1tr=N               1 (the default) runs the programs out/gen/vu1_tr.c translated as their C; 0 the
 *                             interpreter only; 2 both, compared (slow; differences go to the log)
 *       vu1trovl=N            2026-11-03: 1 (the default) runs the Gummi programs wm.x / gb.x upload (P100-P104)
 *                             as their translation too (built from out/overlays/wm.x, gb.x); 0 the interpreter
 *       vu1nat=N              session 150: 1 (the default) runs the programs written by hand as C
 *                             (host/port/vu1_nat.h: P0, P4, P10-P13, P18) in place of their translation; 0 the
 *                             translation; 2 runs both and compares them (kh1-vu1 lines, vu1 "checked" counts)
 *       shadertest=1          session 137v: at start, which part of the REGION_REPEAT shader SceShaccCg refuses
 *                             ("kh1-gxm: shadertest" lines; gxm.c)
 *       shacc_restart=1       session 137v: restart the shader compiler when a shader fails (off: hangs Vita3K)
 *       gsq=N                 session 141: 1 (the default) runs the GS side (the GIF decode, the GS model, the
 *                             command recorder) on a worker thread on the second core (host/null/gsqueue.h), with
 *                             the GPU renderer only; 0 keeps it on the game's thread
 *       gpuq=N                session 142: 1 (the default, with gsq=1) runs the frame's GPU work (gxm.c's commands,
 *                             the latch, the present) on a thread of its own on the third core, from a copy of the
 *                             frame (host/null/pipes.c), while the worker records the next; 0 keeps it on the worker
 *       latewait=N            session 145: 0 (the default) skips the vblank wait when a vblank has already begun
 *                             since the last one ended (the frame is late: waiting would only lose time; session
 *                             149: and the frames after it, until they have made up up to 4 lost vblanks); 1 always
 *                             waits for the next vblank, as before
 *       gametime=N            2026-11-14 (docs/native-plan.md "Game speed when pictures are late"): 1 (the default)
 *                             gives the game's vblank handler every vblank that really began during a step, as the
 *                             PS2's interrupt did: the game counts them (D_004D90F4) and scales the step by the count
 *                             (D_002BBDFC, display.c func_001104e0), so a step that took three vblanks moves the game
 *                             three vblanks and the game keeps its speed while pictures are lost.  It is off while a
 *                             pad script plays (pad=, distart=1 until its end line: a script is timed in steps); 2
 *                             keeps it on under a script too; 0 is the code before: one vblank a hook, so the game
 *                             slows down with the picture rate (latewait's catch-up then only drops the waits).
 *                             `frames` counts the vblanks given, and so do frames=, hold= and a pad script's lines
 *       scenetime=N           2026-11-15 (docs/game-time.md "Event scenes", host/ovr/scenetime.c): 1 (the default) while
 *                             an event scene runs the script VM steps at the room's own rate (2 vblanks a pass in a
 *                             30 pictures/s room) however many vblanks the step took, so its waits, moves and tweens
 *                             keep the PS2's timing against the voices; and the vblanks over the cap are given to
 *                             the script (a hitch; not a load's stall).  0: the game's drivers as they are.  scenelog=1 prints
 *                             each event's start and end and each voice clip's frame
 *       gametimecap=N         the most vblanks one step is given (5, the default, is where the game itself clamps the
 *                             step: under 12 pictures/s the game slows down; the rest of a load's stall is dropped)
 *       vbpatfrom=N           the pattern only from frame N on (a scene reached in time, then played late)
 *       vbpat=A,B,...         a test pattern in place of the clock: the first hook of each step gives A vblanks, the
 *                             next step's B, ... in turn (0: as many as the game waits for, D_002BBE0C + 1: the same
 *                             game as gametime=0 in fewer hooks).  For Vita3K and the host (KH1_HOST_VBPAT)
 *       recq=N                session 146: 1 (the default, with gpuq=1) runs the command recorder's work (the draw
 *                             states, the primitives' GPU vertices, the batches and commands) on the GPU frame's
 *                             thread, between its frames, while the GS worker goes on (gsqueue.h's kh1_recq); 0
 *                             keeps it on the worker
 *       recframe=N            2026-10-31: 1 (the default, with recq=1) runs the frame op's passes and the frame's GPU
 *                             work as one more recording op on the GPU frame's thread; the GS worker only copies GS
 *                             memory and the frame's texels for it (host/null/pipes.c kh1_pipes_rq_frame); 0 keeps
 *                             the passes on the worker, as before
 *       recthread=N           2026-11-09 (docs/native-plan.md "Item B"; off by default since 0.0.58: 0.0.56 / 0.0.57 ran the
 *                             landscape at ~10 pictures/s against 0.0.55's ~16, "Item B on the Vita"): 1 runs the recording
 *                             queue on a thread of its own on core reccore=, and the frame op posts the frame's submit
 *                             (vitaGL, the GPU frame's work) to the GPU frame's thread on the third core, so the next
 *                             frame is recorded while this one is submitted; 0 both in series on the third core, as
 *                             before.  The watchdog's `rec/submit` line gives each stage's ms a window.  0.0.123 ("Item
 *                             B again"): three ring slots and a double submit copy, so the recording waits for the
 *                             submit two frames back, not the last one
 *       reccore=N             2026-11-09: the recording thread's core, 3 (the default: the fourth core, which the sound
 *                             and the log's threads share at higher priorities; any core when it is refused) or 0-2
 *       gsstrip=N           session 151: 1 (the default, with recq=1) hands the VU1 programs' strips to the recorder
 *                             whole (host/null/gsregs.c's kh1_gs_strip_hook): one op a strip, each vertex turned
 *                             into the GPU's form once; 0 one op a triangle, as before
 *       renderer=native       the native renderer (docs/native-renderer.md): P18's runs (Sora) are not run on the CPU
 *                             but drawn by the GPU's vertex shader from the game's own matrices; anything else (the
 *                             default) keeps the GS path
 *       natcull=N             with renderer=native, the cull mode of P18's back-face-culled runs: 1 (the default)
 *                             CCW in the window, 2 CW, 0 none (if Sora shows his inside, try 2)
 *       natp0=0               with renderer=native, P0 and P4 (the map's strips) on the VU1 programs as before
 *                             (2026-10-31; 1, the default, draws them natively too)
 *       natp11=0              with renderer=native, P11 (renderer B's unlit models with a near-plane cull) on its VU1
 *                             program as before (2026-10-31; 1, the default, draws it natively, the GPU clipping it)
 *       natp15=0              with renderer=native, P15 (P11's records with the VU's polygon clipper: the Darkside and
 *                             other big models crossing the screen's edge) on its VU1 program (0.0.24; 1, the default,
 *                             draws it as P11's payload, the GPU clipping it)
 *       natgridref=0          0.0.37: a replayed map cell's texture packets copied into the GS worker's ring as the
 *                             walk's; 1 (the default) hands them over where natgrid keeps them, the worker knowing
 *                             their uploads as the same bytes by that (dmawalk.c ng_direct)
 *       natvbahead=N          2026-11-17 (#154, docs/natvb-ahead.md): an allocation in natvb's ring that does not fit
 *                             takes a margin of N / 16 of the ring's GPU bytes ahead of the FIFO head out of the lookup
 *                             together, freed once the GPU is done with them (default 4, 1-8); 0 off, only the head
 *                             leaves the lookup (as before)
 *       natvbhot=P            2026-11-17 (#154): natvbahead's guard: no margin while the ring's findable entries in flight
 *                             are more than P % of its bytes (it would thrash); the head alone then (default 50; 100 off)
 *       natvbdiag=1           2026-11-17 (#154): opt-in, a natvbdiag line a window: the failed allocations' largest free
 *                             run, the bytes in flight (and out of the lookup) and the head's in-flight run
 *       natvbixm=0            0.0.54: the GPU thread's joins read each run's indices from natvb's (uncached) memory; 1, the
 *                             default: from a cached copy made as each entry is made (natdraw.c vb_mirror, ~16 MiB of heap)
 *       natjc=0               0.0.55: the map ops' joined index lists made again every frame (as before); 1, the default:
 *                             kept across frames in GPU memory of their own and drawn from there while the op's records
 *                             are the same (cmdbuf.c natjc); 2 also checks each kept list against the joins' (counted)
 *       natbjk=0              0.0.68: natbjoin's chains copy their joined indices into the ring every frame (as 0.0.67);
 *                             1, the default: drawn from a copy kept in natjc's GPU memory (cmdbuf.c natbjk)
 *       vgldirect=0           0.0.66: the native draws through glDrawElements, their attributes set a draw (as before);
 *                             1, the default: through the vitaGL fork's vglDrawElementsPackedKH1 (one stream, the
 *                             attributes set once, the entry's place passed with the draw)
 *       natobj=2              2026-11-13 (docs/native-objects-renderer.md): 1 (O3) the objects' shadow mode: each
 *                             drawn model part found or read by its chain, natone's chains matched to them; 2 (O4,
 *                             the Vita's default since 0.0.167) also draws the P18 parts (up to 32 bones) from native
 *                             meshes in place of their chains (needs dmaasync=0; [O4] / [O5] lines); 0 off.  2026-11-17
 *                             (issue 155): P11 / P15 / P10 parts too, up to 31 bones, the colour a uniform of the draw
 *       objstat=1             2026-11-13 (diagnostic, docs/native-objects-renderer.md O1): every model draw
 *                             (mdldraw func_001606d0) counted: models, distinct ones, unmoved ones, bones, parts
 *       drawsplit=1           2026-11-13 (diagnostic, off by default): one packed draw in ~8 timed by phase (the port's
 *                             part, the fork's scene/fragment program, textures, vertex program, uniforms, sceGxmDraw)
 *                             and the draws counted by kind; the watchdog's `drawsplit=1` line
 *       primbulk=0            0.0.96: the GS path's primitives go to the recorder one at a time (as before); 1, the
 *                             default: once the batcher only joins an op's primitives, the rest join the open draw in
 *                             bulk (cmdbuf.c primbulk: one ring copy, no key, signature or event a primitive)
 *       xjoin=0               2026-11-12: a GS path primitive after a transfer opens a draw of its own (as before); 1, the
 *                             default: it goes on in the open draw when nothing between writes or reads a target or fills
 *                             what the draw reads (cmdbuf.c xjoin)
 *       statememo=0           2026-11-14: every state op derives its draw state and pass from its registers (as
 *                             before); 1, the default: kept by the op's words and copied back (pipes.c r_state); 2 as 1
 *                             and each kept answer compared with one derived fresh (the statememo line's counts)
 *       keymemo=0             2026-11-14: every primitive op, native draw and join test builds its batch key (as
 *                             before); 1, the default: once a state (cmdbuf.c key_of); 2 as 1 and each kept key
 *                             compared with one built fresh
 *       cmdptr=0              2026-11-16 (road-to-30 step 7, docs/cmd-state-ptr.md): every draw command keeps a copy of
 *                             its key, state and uniforms of its own (as before); 1, the default: a draw command points at
 *                             the frame's kept record of them, shared with the command before when the bytes are the same
 *                             (cmdbuf.c st_take), its uniform slot too, and the submit compares nothing for a slot it set
 *       primfirst=0           2026-11-14: a GS path op's first primitive goes to the recorder on its own before the
 *                             rest join in bulk (as before); 1, the default: the whole op in bulk when the recorder
 *                             is already steady in its state (pipes.c prim_first)
 *       natfold=0             2026-11-14: the native draws' matrices folded a float at a time (as before); 1, the
 *                             default: with NEON (natdraw.c kh1_nat_fold); 2 both, compared, the scalar form's kept
 *       natrecskip=0          2026-11-14: a native draw's state and first six vertices are copied into the batcher's
 *                             column group record (as before); 1, the default: not copied (never replayed)
 *       bgkeep=0              2026-11-14: the 3D target's leading background draws drawn every picture (as before); 1,
 *                             the default: while they stay the same (a menu over the field: the pause menu's ~15
 *                             full-screen layers) they are drawn once into a target of their own and one opaque copy of
 *                             it replaces them (gxmrec.h; the `bgkeep` line)
 *       fragcut=0             2026-11-14: every draw runs the fragment shader its GS state names (as before); 1, the
 *                             default: a textured draw whose alpha goes nowhere (no alpha write, blend, test) and
 *                             whose shader takes it from TEXA (the frame copy to the display, every picture) gets the
 *                             DECAL shader without it: the fast form when the texture is point sampled, the exact
 *                             form when filtered (the same bytes); 2: the fast form for a filtered one too (a tie
 *                             in the filter may round one step of 255 the other way).  gxmrec.h; the `fragcut` line
 *       fillstat=1            0.0.68: the GS path's draws' bounding boxes added up a window (the `fillstat` line);
 *                             2026-11-14: 0 by default (a box a primitive on the GPU thread: profiling, opt-in)
 *       pendskip=0            2026-11-13: a flush asked for targets with nothing pending walks the pending list (as
 *                             before); 1, the default: returns at once
 *       pendlazy=0            2026-11-13: every pending upload into a target is written at the frame's start (as
 *                             before); 1, the default from 2026-11-14: when its target is next drawn into, sampled or
 *                             read; 2 as 1 and checks that no block held on is written with other words than the
 *                             frame-start flush would have written (the pendskip line's counts)
 *       pendmemo=0            2026-11-14: an upload into a target works its block list out each time (as before); 1,
 *                             the default: taken from the list kept for the same upload; 2 as 1, each kept list
 *                             compared with the one worked out
 *       pendsame=0            2026-11-14: every pending block of an upload into a target is written (as before, and
 *                             the default since the Vita runs of 0.6.76: 0.6 pictures/s slower when on); 1: not
 *                             when the target still holds the same words (vitagl.c kh1_vita_pendsame); 2
 *                             as 1, every block kept compared with the target's pixels (the pendsame line's counts);
 *                             3 the check with the draws' forgetting left out (it must report stale blocks)
 *       upstamp=0             2026-11-15: every pending block of an upload into a target is written (with pendsame=0);
 *                             1, the default: a pending whole block is left out when its id in the frame copy of GS
 *                             memory (gsmem.c blk_id: content hash, source key or store number) is the one its target was
 *                             last written with and no draw went over it since (vitagl.c kh1_vita_upstamp): pendsame's
 *                             cut with no word read; 2 as 1 with its checks (the upstamp line's counts; slow); 3 the
 *                             checks with the draws' forgetting left out (must report differences)
 *       pendunder=0           2026-11-14: a held block a draw goes over is forgotten and written again; 1 (the default
 *                             again since upstamp, 2026-11-15; it needs upstamp or pendsame on): a block under a draw
 *                             that keeps FBMSK's bits of the target (the shadow's
 *                             sprite) stays held in those bits and is not written before the next such covering draw
 *                             (vitagl.c kh1_vita_pendunder); 2 as 1, with its check (the pendunder line's counts)
 *       framewait=1           2026-11-15: each frame's submit begins with a wait for the GPU to finish the frame before
 *                             (as before); 0, the default: the frame before may still be drawing; the vertex ring is two
 *                             buffers taken in turn, and a palette, texture or target written by the CPU waits only for
 *                             the scenes that read it (vitagl.c kh1_vita_framewait; docs/first-district-gpu.md)
 *       gsstore=0             2026-11-16: a GS store from a GPU target (the fade's and room change's 512 x 384 held
 *                             frame, the menu's capture) read texel by texel from the target in CDRAM (as before,
 *                             316-361 ms on 0.8.0); 1, the default: from a cached copy of the rows it needs, its
 *                             columns' weights planned once, the same bytes (vitagl.c, gsstore.h;
 *                             docs/gs-store-readback.md).  gsstorechk=1 (off by default) also runs the old loop and
 *                             counts the stores that differ (the GS store line's "differ")
 *       gsstoredma=0          2026-11-18 (#140): the GS store's rows copied out of the target by the CPU's NEON loads
 *                             (2026-11-16); 1, the default: by the DMA controller (sceDmacMemcpy) in blocks of rows into
 *                             cached RAM, then averaged from there (gsstore.h kh1_gsst_store_blocks; the same bytes).
 *                             gsstoresplit=1 (off by default) adds the read's copy and averaging times apart to the
 *                             GS store line ("copy C, average A")
 *       dls=0                2026-11-14: every scene loads and stores its depth and stencil (as before); 1, the
 *                             default: from the recorder's depth load / store (vitagl.c kh1_vita_dls; needs the
 *                             fork's vglSharedDepthLoadStoreKH1)
 *       dlsro=0              #222: as dls alone; 1, the default: a scene that loads its depth and writes none (no Z
 *                             write, no DATE stencil) stores none either (vitagl.c kh1_vita_dlsro; Disney Castle's shadow
 *                             chains, docs/disney-castle-gpu.md)
 *       subtime=1             2026-11-13: the GPU thread's submit timed by step (vitagl.c st; a timer read at each
 *                             step's end, so the draws' own steps read higher than they cost): the watchdog's
 *                             `submit steps` line
 *       texpcache=0           0.0.96: a texture's filter and wrap modes set at every bind (as before); 1, the default:
 *                             only when they differ from the ones last set on it (vitagl.c texp)
 *       unirows=0             0.0.96: vitaGL copies a native program's whole default uniform buffer (u_m[128], 2 KiB) at
 *                             each draw after a glUniform (as before); 1, the default: only the u_m rows the draw reads
 *                             (the fork's vglVertexUniformRowsKH1)
 *       imgtrust=N            0.0.64: the GS worker's same-bytes check of an upload from the source last found the
 *                             same: a sampled check, the whole one 1 frame in N (default 8; whole for 60 frames after a
 *                             room change, a disc read or a GS store); 1 the whole check every time (gsmem.c)
 *       natjcb=0              0.0.63: renderer B's joined draws' indices written into the ring every frame (as before);
 *                             1, the default: kept in natjc's memory and drawn from there while the same runs join
 *                             (cmdbuf.c natjcb); 2 also checks each kept list against the runs' indices (counted)
 *       natjcsplit=0|1      P1: independent map/replay and chain cache arenas (default 1)
 *       natjcentries=N        P1: startup entry cap, 4096 reference or 8192 default; byte budgets unchanged
 *       natjcmb=N             0.0.55: that memory in MiB (default 8 since 0.0.61; 4 before)
 *       natjcworld=0|1|2      2026-11-16 (docs/natjc-world-reset.md): natjc's memory emptied at a world change (1, the
 *                             default), at every room change (2), or never (0, as before); the natjc line counts the resets
 *       natjcahead=N          2026-11-17 (docs/natjc-pool0-ahead.md): an allocation in pool 0 that does not fit takes a
 *                             margin of N / 16 of its GPU bytes ahead of the FIFO head out of the lookup together, freed
 *                             once JC_KEEP frames old (default 4, 1-8); 0 off, only the head leaves the lookup (as before)
 *       drawstat=1            2026-11-12 (host/port/drawstat.c): why draws stay apart and what sorting could give, a line
 *                             a window (opt-in; host KH1_HOST_DRAWSTAT=1, or N for a line every N frames)
 *       texcachemb=N          0.0.53: the decoded-texture cache's budget in MiB, 4 to 96 (default 48 since 0.0.54): the
 *                             Destiny Islands landscape decoded 22-31 textures a window again (texcache.c's counts)
 *       vglunsafe=0           2026-11-22 (docs/vita-gpu-memory-stalls.md): a GPU allocation vitaGL cannot make fails at
 *                             once (vgl_ui.c, the fork's vglSetUnsafeAllocator; global, vitaGL's own fallbacks too);
 *                             1, the default since 2026-11-24: vitaGL's "unsafe" retries, which wait for its garbage
 *                             collector since the fork's PR #8 (four 1 s sleeps before)
 *       gpushed=0             2026-11-22 (same doc): tile copies kept until tileage after a failed GPU allocation, as
 *                             before; 1, the default: every copy no draw of the frame bound is given back at once
 *       texoom=0              2026-11-20 (docs/native-map-renderer.md "The new area's collapse"): a texture the cache
 *                             cannot allocate (the heap full) is refused (a loose texture converted on every use), as
 *                             before; 1, the default: the oldest entries not drawn this frame are dropped and it is kept
 *       texrefuse=0           2026-11-18 (#179, docs/di-texture-lookup-stall.md): every texture lookup asks the cache, a
 *                             texture it refused (at its budget) read and hashed again each time (as before); 1, the
 *                             default: a refusal is kept by TEX0 and page stamp and not asked again until the stamp
 *                             moves, the cache drops an entry or 600 frames pass (N > 1: N frames)
 *       natgrid3=0            0.0.52: only P0's map cells replayed (as before); 1, the default: P2's and P3's too (the
 *                             fogged map and the translucent layer, natvb3's entries; a cell with a batch outside the z
 *                             planes this frame walked)
 *       natgridmerge=0        0.0.59: each replayed P2 / P3 map cell hands its texture packets and its run on (as before);
 *                             1, the default: a cell whose texture packets are the run before's joins that run (natgrid.c)
 *       natgridplan=0         P2a: disable persistent opaque material/order plans (default 1)
 *       natgridmemo=0         2026-11-15: P0's map chain replayed a cell at a time every picture (0.6.x); 1, the default:
 *                             handed on from the list kept for the same run of cells (natgrid.h); 2: check mode
 *       natjcplan=0           P2a: disable validated P0 recording descriptor hints (default 1)
 *       natgridchain=0        0.0.63: each replayed map cell's pinned entries checked every frame, ready worked out a
 *                             cell, P0's groups found by a walk over the DIRECTs (0.0.62); 1, the default: a cell found
 *                             whole once is trusted while no map entry is dropped, ready once a chain, the groups by hash
 *       natgridhash=N         0.0.62: a replayed map cell's sampled hash one frame in N (default 8; every frame for 60
 *                             frames after a room change or a disc read); 1 every frame, as before (natgrid.c)
 *       natgridpld=0          0.0.61: no prefetch hints in a replayed map cell's checks (natgrid.c); 1 the default
 *       natgridpin=0          0.0.51: every replayed map cell's batches looked up and hashed each time (as before); 1, the
 *                             default: a cell's entries kept by pointer and checked by their numbers (natgrid.c); 2
 *                             both, the pinned answers counted against the lookups (check mode)
 *       natgridsort=0         0.0.44: the replayed opaque map cells handed on in the game's order (as 0.0.43); 1, the
 *                             default: grouped by texture state, a DIRECT and one run of batches a state (natgrid.h;
 *                             docs/native-plan.md "Stage 6, phase 4").  If a floor or wall decal flickers or vanishes,
 *                             natgridsort=0 is the switch to try
 *       natgrid=0             0.0.30: every map cell walked as before; 1 replays an unfogged cell whose batches were all
 *                             natvbmap hits from what its last walk handed on, a payload a batch; 2 (the default since
 *                             0.0.31) a payload for each run of batches between two texture packets (natgrid.h)
 *       natp23=0              0.0.27: P2 / P3 (the fogged map strips and the cells' translucent layer: water, glass) back on
 *                             their VU1 programs; 1 (the default) hands them over as P0's payload with F per vertex
 *       natp5=0 .. natp16=0   natp-rest: P5, P6, P7, P8 or P16 back on its VU1 program (vu1_draw_rest.h; all on by default)
 *       natp1=0               0.0.38: P1 (renderer A's float-STQ draws: the projected-shadow receivers) back on its
 *                             VU1 program; 1 (the default) hands it over as P0's payload
 *       natp23clip=0          0.0.39: a P2 / P3 batch crossing the VU's z planes back on the program; 1 (the default)
 *                             clips its triangles at the near plane here (F from each new point's own w) and lets the
 *                             far plane be the GPU's, as P0's (vu1_draw.h z23_clip)
 *       natvb13b5=0           2026-11-12: a P13 run with a vertex of 5 bones parsed every time (as before); 1 (the
 *                             default) caches it in a five-bone GPU form (natdraw.h KH1_NAT_SK5) with natvb13=2 / 3
 *       natp23far=0           2026-11-12: a P2 / P3 batch with a vertex past the far plane back on the program (the
 *                             0.2.0 beach: ~880 ms a 2 s window); 1 (the default) draws it natively, each such vertex
 *                             whose Z the program makes negative at the GS's largest Z (vu1_draw.h kh1_vu1_nd23_far)
 *       natp23eye=1           2026-11-13: a P2 / P3 batch with a vertex behind the eye drawn natively, its triangles
 *                             across the near plane clipped here as the program's clipper does (CLIPW's |w|, its t
 *                             and rounding; vu1_draw.h kh1_vu1_nd23_eye), the beach's every z-plane hand-back.
 *                             2026-11-15: 0 is the default again (such a batch back on the program, the near plane's
 *                             clip in plain float, as 0.4.21): on the Vita those triangles of Destiny Islands'
 *                             ground layers are drawn with a smeared texture near the camera (docs/di-decal-lift.md)
 *       natp23xy=1            2026-11-15: with natp23eye=1, the triangles clipped at the near plane clipped at x and y
 *                             against |w| here too, as the program's clipper does (vu1_draw.h kh1_vu1_nd23_xy); 0
 *                             (the default) leaves that to the GPU, as 0.5.0 to 0.7.50.  An experiment: on the Vita
 *                             1 lost the ground layers altogether (docs/di-decal-lift.md)
 *       natp23lift=0          2026-11-14: the triangles P2 / P3's near-plane clip makes drawn at their own depth, as
 *                             0.6.0 (a decal's then lose the depth tie with the ground on the Vita: cut in bands near
 *                             the camera); 1 (the default) draws them nearer the eye when the draw is an overlay
 *                             (GEQUAL, no Z write; vu1_draw.h kh1_vu1_nd23_lift, natdraw.h KH1_NAT_FLIFT).
 *                             2026-11-15: by a second matrix, the fraction of the distance 2^-10 (1), or 2^-n for
 *                             n = 2 .. 30; -1 is a check mode, those triangles at the largest depth (in front of
 *                             everything: shows whether a fault there is the depth's)
 *       natp0near=7           2026-11-10: a P0 / P4 batch across the VU's near plane clipped here, one wholly behind it
 *                             dropped, as the program would (bits: 1 P0, 2 P4, 4 natgrid's P0 cells; vu1_draw.h nd_0);
 *                             0 (the Vita's default) draws every one on the GPU: tw01's view behind Cid's counter is
 *                             wrong that way in Vita3K only (the Vita's picture the same both ways; the walk ~3.5% slower
 *                             with 7)
 *       natp12=0              0.0.34: P12 (renderer B's lit rigid models: objects, the first Shadow) back on its VU1
 *                             program; 1 (the default) hands it over as P11's payload with each vertex's lit colour
 *       natp14=0              2026-11-10: P14 (renderer B's lit skinned models) back on its VU1 program; 1 (the
 *                             default) hands it over as P11's payload with each vertex's lit colour (vu1_draw.h nd_14)
 *       natp10=0              with renderer=native, P10 (the shadow pass's untextured strips) on its VU1 program
 *                             (2026-10-31; 1, the default, draws it natively)
 *       natp13=0              with renderer=native, P13 (renderer B's skinned models) on its VU1 program (2026-10-31;
 *                             1, the default, draws it natively: one-bone vertices transformed by the GPU, the others
 *                             summed on the CPU)
 *       natp13w=0             P13's parse on the game thread (the default: 1 measured worse on the beach, 14.2 -> 12.1
 *                             pictures/s, docs/vita-native-action-plan.md); 1: the game thread walks the
 *                             run for the state it leaves and copies the VU qwords it reads into the pool, and the GS
 *                             worker parses them (host/port/vu1_draw.h kh1_vu1_p13_build)
 *       natskin=1             with renderer=native, P13's two-bone vertices handed to the GPU's vertex shader, which
 *                             sums them (2026-11-01; 0, the default since the first Vita A/B: summed on the CPU, as
 *                             before; docs/native-renderer.md "P13's two-bone vertices on the GPU")
 *       natspan=0             with renderer=native, the GS worker puts each native record to the recording queue as
 *                             its own op (as before 2026-11-01; 1, the default: a payload's records as one op)
 *       recfast=0             the GPU thread's recording as before 2026-11-01 (1, the default: each native strip
 *                             vertex converted once, natdraw.c; the frame op's pass hoist moving commands in blocks,
 *                             cmdbuf.c; the same draws either way)
 *       natjoin=0             with renderer=native, each native run its own GPU draw (as before 2026-11-01; 1, the
 *                             default: a run joins the native draw before it when nothing differs but its matrices,
 *                             cmdbuf.c nat_join; the same triangles in the same order)
 *       natref=0              with renderer=native, a native payload is copied into the GS worker's queue and its
 *                             records again into the recording queue (as before 2026-11-01); 1, the default: the
 *                             payload is written once into a 4 MiB pool and both queues carry only a reference to it
 *       natbulk=0             with natref=1, the GS worker counts each native record in the GS model on its own (1, the
 *                             default: the records between PRIM changes in one count); natref=0 is always per record
 *       natdirect=0           with natref=1, the GS worker reads every pooled payload and hands its records on itself (1,
 *                             the default since 2026-11-02: a payload drawn in one PRIM is counted from the game thread's
 *                             summary and passed to the GPU thread whole, which joins and opens its ops; dmawalk.c)
 *       clutskip=0            every CLUT load goes to the recorder (1, the default since 2026-11-02: a load that repeats
 *                             the one before into the same bound palette is left out; pipes.c on_clut)
 *       natchain=0            with renderer=native, every UNPACK written into VU memory and the native parses of P18,
 *                             P11, P10, P0 and P4 reading it there, their payloads built and then copied into the pool, and
 *                             every feed / hand-off timed (as before 2026-11-01); 1, the default: those parses read the
 *                             records from the DMA chain's own words (the unpack into VU memory skipped) and write the
 *                             payload straight into the pool (docs/native-plan.md "Records straight from the chain")
 *       natcall=0             with renderer=native, renderer B's mesh chains walked as every other VIF1 send, a cached
 *                             P13 run's unpack written into VU memory and its payload copied into the pool (as before
 *                             2026-11-07); 1, the default: those chains handed to VIF1 / VU1 packet by packet without
 *                             the walk, a cached P13 run's unpack written only if something later reads that VU memory,
 *                             the cached runs' payloads written straight into the pool (docs/native-plan.md "Stage 5");
 *                             2: the check mode, each such chain run natively as a dry pass, then walked, the payloads
 *                             and the VU1 state compared (the log's natcall= line counts the chains that differ)
 *       natone=0              with natcall=1, every packet of renderer B's mesh chains handed to VIF1 / VU1 on its own, its
 *                             payload its own pool room and GS queue op, and each program send's MPG compared with micro
 *                             memory (as before 2026-11-08); 1, the default: a chain whose every packet was a cached run
 *                             is kept by its address and next time handed over as one (one lookup, one pool room and
 *                             one GS queue op a draw, VU1 left as the packets leave it), and an MPG already compared
 *                             there not compared again (docs/native-plan.md "Stage 5, one hand-off a draw"); 2: the
 *                             check mode, each kept chain handed over as one in a dry pass, then packet by packet, the
 *                             payloads and the VU1 state compared (the log's natone= line counts the chains that differ)
 *       natonepin=0           natone tests every kept chain's words (each packet's sampled hash) every time it comes;
 *                             1, the default (2026-11-11): a chain whose last N tests passed is hashed one frame in N
 *                             (the chains in turn), every frame for 60 frames after a room change or a disc read, and
 *                             every time once its words were found changed (the entries' keys still tested every time;
 *                             docs/native-plan.md "Stage 6, next: renderer B's kept chains pinned"); 2: the check mode,
 *                             hashed anyway, the log's natonepin= line counting the left-out hashes that differed
 *       natonehash=N          natonepin's N (default 8; 1 = every time)
 *       natonekey=0           natone keeps one chain an address (as before 2026-11-13); 1, the default: by its address,
 *                             length, program and key in sets of four (docs/native-plan.md "Renderer B's mesh
 *                             hand-over"), so a mesh sent with two programs or keys keeps both
 *       natonetpl=0           natone writes a kept chain's payloads from its entries, a packet at a time (as before
 *                             2026-11-13); 1, the default: from a template kept with the chain while its tags and
 *                             entries are the same, and before the walk's shape test on the frames natonepin leaves
 *                             the hash out; 2: the check mode (the old key test and the shape tested anyway, the log's
 *                             natonetpl= line counting the differences; run it with natone=2 to compare the payloads)
 *       rbtime=1              (off by default) every renderer B mesh send timed by part and the chains sent packet by
 *                             packet counted by why: the log's two rbtime lines; rbtime=2 also splits the template's
 *                             writes and (#227) natone's P13 packets: owe, header and stubs, matrices, registers
 *       natp13hit=0           2026-11-19 (#227): renderer B's P13 hits as before; 7, the default, three bits: 1
 *                             natcall's owed unpacks cut to what a later one leaves of them and the owed list not
 *                             copied each time, 2 natone's P13 slots kept as pointers until the chain's end, 4 a kept
 *                             P13 chain's payload summaries kept for the hand-off (vu1.c kh1_vu1_p13hit;
 *                             docs/di-room3-cutscene.md "Stage 5")
 *       natp13tpl=0           2026-11-19 (#230): natone's kept P13 chains tested a packet against the entry's key, as
 *                             before; 1, the default: from a template kept with the chain (each packet's tag, entry
 *                             allocation, image, matrix plan, slot qwords and vi06 / vi08 / vi09), one tag and pinned
 *                             test a packet; 2: the check mode, the key test and the template's parts made again from
 *                             the entries and compared (the log's natp13tpl= line; docs/di-room3-cutscene.md "Stage 6")
 *       natp13pay=0           2026-11-20 (#232): a P13 packet from its template written as #230 wrote it; 1, the
 *                             default (P18 / P11 / P10 templates too): the image and matrices in one pass of
 *                             16-byte copies, the stubs' numbers with them, the entries' numbers noted once a chain;
 *                             2: the check mode, each payload also written the old way and compared
 *                             (docs/di-room3-cutscene.md "Stage 7")
 *       natp13pre=0           2026-11-20 (#232): P13 chains walked for their shape before the hand-over, as before; 1,
 *                             the default: a P13 chain with a standing template handed over before the shape test on
 *                             the frames its hash is left out, as P18's; 2: the check mode, none early, those that
 *                             would have been checked against the shape test
 *       natp18pin=0           2026-11-20 (#232): P18 / P11 / P10 templates test each entry as pinned a packet; 1, the
 *                             default: skipped while no entry left the lookup (as natp13tpl's); 2: the check mode
 *       natbsend=0            renderer B's header and program sends walked as every other VIF1 send (as before
 *                             2026-11-11); 1, the default: handed to VIF1 / VU1 without the walk, no op or publish on
 *                             the GS queue of their own (docs/native-plan.md "Stage 6: renderer B's header and program
 *                             sends natively"); 2: the check mode, each run natively as a dry pass, then walked, the
 *                             kicks and the VU1 state compared (the log's natbsend= line counts the sends that differ)
 *       bowe=3                the default (#313): as 2, and P13's (skinned parts') program chains owed too when natobj
 *                             draws them (natobj=2, natobj13); 2 the fallback: P13's programs run on the VU at their send
 *       bowe=2                renderer B's header and program sends owed (docs/dma-vif-native.md step
 *                             3): not run on VIF1 / VU1, their PATH1 mark (and P10's one kick) put in place, natobj's
 *                             key taken from the header's data; replayed only before a B mesh chain that is walked,
 *                             other VIF1 sends get only the parts' VU effects back (host GS digests 0 of 140 against
 *                             bowe=0); 1: replayed before any other VIF1 send; 0: run as natbsend runs them
 *       bcall=1               the default: with bowe, renderer B's header and program sends taken at the game's call
 *                             (func_0015f798 / func_0015fc00), not through the DMA walk; 0: at the send
 *       natp23diag=1          a diagnostic (0 the default): each P2 / P3 batch the native path gives back re-tested
 *                             outside nd_23 (vu1.c z23diag.h), the log's natp23diag line counting the z-plane rules it
 *                             hits and the room (docs/native-plan.md "P2 / P3 handed back in the Destiny Islands' beach")
 *       goto=W,R,E            2026-11-12 (stage6-p13): once the player has stood 120 frames in the field, the game's
 *                             own room change to world W room R entrance E (a measuring route: goto=1,3,10 is the
 *                             Destiny Islands' room 3 from the card's Seaside Shack save, tt_vita.txt).  2026-11-16:
 *                             goto=W,R,E@F waits for frame F first (a two-world route: goto=3,0,0@6000)
 *       clocksmp=0            every walk, natone chain and GS worker block reads the clock twice (as before
 *                             2026-11-12: ~0.68 us a read on the Vita); 1, the default: 1 in 8 timed and counted x8
 *                             (docs/native-plan.md "The walk's own cost")
 *       zlift=0               2026-11-12: the GS path's overlays (ZTST GEQUAL, no Z write) drawn at the GS's truncated Z
 *                             as before; 1, the default: lifted by what the truncation took (vertex.h kh1_vertex_lift,
 *                             docs/native-plan.md "Ground layers flashing on the Vita")
 *       hudmemo=0             with wide=1, every send puts its HUD x shift and full-screen stretch ops on the GS queue
 *                             (as before 2026-11-12); 1, the default: an op equal to the last one put is left out
 *                             (docs/native-plan.md "The walk's own cost")
 *       natvb=0               with renderer=native and natchain=1, renderer B's runs (P18, P11, P10) parsed and
 *                             converted every frame (as before 2026-11-02); 1: cached by their records' address, a run
 *                             whose words hash the same hands over only its matrices and is drawn from GPU memory with
 *                             indices (natdraw.h natvb), every word hashed; 2, the default: the same, one qword in 8
 *                             hashed (on the Vita, 1's hash costs as much as the parse it saves; a rewrite that misses
 *                             those qwords would go unseen, none seen in the logs)
 *       natvbmap=0            with natvb on, renderer A's map batches (P0, P4) parsed and converted every frame (as
 *                             before 2026-11-06); 1, the default: cached by their four unpacks' addresses as natvb's,
 *                             drawn from GPU memory, an op's batches joined into one draw a list (natdraw.h natvbmap)
 *       natvbmb=N             natvb's GPU memory in MiB (default 24 since 2026-11-19, was 16; the oldest entries make room)
 *       natobjmb=N            2026-11-17 (issue 155): natobj=2's part meshes, MiB of natvb's arena (default 8 since 2026-11-23, 5 since
 *                             2026-11-19, was 2; at most a third of it (a quarter before 2026-11-23), cut a MiB at a
 *                             time to fit since 2026-11-20; a full reserve is laid out again with natobjevict=0)
 *       natobjevict=0         #312 (2026-11-24, natobj.c): a full natobj reserve refuses parts until the GPU is past
 *                             it, then is laid out again (every mesh rebuilt), as before; 1, the default: the meshes
 *                             least recently drawn (whose last draw the GPU passed) give their room back, one at a
 *                             time, and b3870gpu's meshes are retired at a quarter of it ("[O4] natobjevict" line)
 *       natobjpack=0          2026-11-19 (docs/dma-vif-native.md step 2): natobj's parts with two matrices a bone, at
 *                             most 31 bones (as before); 1, the default: one matrix a bone, up to 4 bone groups a part
 *       natobjf=0             2026-11-19 (docs/dma-vif-native.md step 4, fourth): a part's fog F baked in its mesh, a
 *                             part seen under another F back on its chain (as before); 1, the default: F by draw
 *       natmapcall=0          2026-11-18 (docs/dma-vif-native.md 1a / 1b): the map's grid chains through the DMA walk (as
 *                             before); 1: taken at their send, the set-up run first; 2, the default: the set-up run only
 *                             when a cell is walked
 *       natmapc5=0            2026-11-18 (docs/dma-vif-native.md 1c): cut P2 / P3 batches to C4 (as before); 1, the
 *                             default: a cell or batch across the near plane only drawn whole, the GPU clipping it
 *       natfar=0              2026-11-18 (docs/dma-vif-native.md 4a): renderer A's far meshes walked (as before); 1: the
 *                             P4 far meshes drawn from the room's data; 2, the default: P2's room objects too
 *       raset=0               2026-11-18 (docs/dma-vif-native.md step 4): renderer A's set-ups run on VIF1 / VU1 (as
 *                             before); 1, the default since 2026-11-19: owed, paid before anything that runs on them
 *       natp1call=0           2026-11-18: the shadows' END blocks walked (as before); 1, the default: drawn natively
 *       natobjprog=N          2026-11-18 (issue 155): the programs natobj=2 draws natively, a bit each (bit 18 P18, 11
 *                             P11, 15 P15, 10 P10, 13 P13; default all five, 0x4ac00); a part noted or run as another falls back
 *       natobj13=0            2026-11-20 (docs/dma-vif-native.md step 4, fifth): P13's skinned parts back on their chains
 *                             (natvb13's runs, as before); 1 (the default) natobj=2 draws each from a GPU-skinned mesh
 *                             of the whole part, its colour and F by draw (natobj.c kh1_natobj_skmesh)
 *       natobjvu=0            2026-11-23 (docs/dma-vif-native.md "Step 2, the rest"): a part natobj has no program noted
 *                             for (no walked chain matched it) goes on its chain, as before; 1 (the default) it takes
 *                             the program the VU is at when the part is drawn
 *       otalias=0             2026-11-23 (docs/dma-vif-native.md "w_native_dir's parts, measured"): a texture entry holds
 *                             one source key, as before; 1 (the default) further keys that matched its bytes are kept
 *                             (texcache.c kalias), so two sources of the same texels do not hash it in turn
 *       otsmp=0               2026-11-23 (docs/dma-vif-native.md "w_native_dir's parts, measured"): objtex's frame samples
 *                             in 64 slots, as before; 1 (the default) 1024.  The `otsmp=` line (with ndtime=1) splits
 *                             the binds' time
 *       ndtime=1              2026-11-22 (docs/dma-vif-native.md "w_native_dir's parts"; opt-in, off by default since
 *                             2026-11-24): times 1 of 4 natdirect payloads' parts on the GS worker (gsregs.h kh1_ndt) and
 *                             objtex's binds by part, and prints the `ndtime=1:` and `otsmp=` lines
 *       natvb12=0             0.0.42: P12's runs parsed every frame, each vertex's colour lit on the CPU (as before); 1, the
 *                             default: with natvb on, P12's runs cached with their normals and lit by the vertex shader
 *                             (natdraw.h "P12's lit entries"): a hit hands over the stubs, the matrices, the light rows and
 *                             colours.  A draw with a negative light colour is parsed as before
 *       gumparts=1            #183, profiling (off by default): the watchdog's `gumparts=1:` line, the Gummi batch runs'
 *                             time (natgummi / natgummi3) by part: the command list's check, natgummivb's hash and lookup,
 *                             the hits' hand-over, the parses, the runs given back (docs/tt-room10-walks.md); #211: also
 *                             the `gumparts=1 by entry:` line, every translated VU1 run's time by program and entry PC,
 *                             the Gummi runs by path and a hit's finer parts (vu1_draw.h kh1_vu1_gumvpc_line); #241:
 *                             also the `gumskip=1 why:` line, why the window's natgummivb hits with their fills were not
 *                             drawn from their held unpacks (#206's count, vu1.c kh1_vu1_gs_why)
 *       gumknown=0            #211: every Gummi batch's held unpacks walked and checked before natgummivb's lookup (as
 *                             before); 1, the default: a batch whose held unpacks hash as a batch already checked uses the
 *                             verdict kept for them (the routine table read again), without the walk; 2 the check mode
 *                             (walked anyway, the verdicts compared; vu1_draw.h kh1_vu1_gumknown)
 *       gumhash=N             #278: a known Gummi batch's held words hashed in full one frame in N (default 8), the
 *                             kept hash taken in between (every frame on a batch's first sightings, for 60 frames after a
 *                             room change or a disc read, and for a batch once found changed); 0 every frame (the A/B
 *                             switch); 2 the check mode (every frame, and the kept hashes the rule would have used
 *                             compared; vu1_draw.h kh1_vu1_gumhash, docs/tt-room10-walks.md "#278")
 *       gumcall=0             #280: every Gummi batch's CALLed chain walked code by code (as before; the A/B switch); 1,
 *                             the default: a CALLed chain seen before, while a Gummi program is in micro memory, has its
 *                             tag and code words compared with its record and the recorded calls made into VIF1 directly,
 *                             without the walk's VIF code reader; 2 the check mode (replayed dry first, then walked:
 *                             the walk's calls into VIF1 compared with the record's, and the VIF1 / VU1 state after
 *                             each; dmawalk.c kh1_dma_gumcall)
 *       gumfast=N             #295: gumcall stage 2: a replayed chain's calls into VIF1 made in one call (each held
 *                             unpack handed over without its run of calls) and its code words compared one frame in N
 *                             (default 8; gumhash's rule: every time on a chain's first sightings, for 60 frames after a
 *                             room change or a disc read, and for a chain once recorded again); 1 the one call with
 *                             every code word compared; 0 off (#280's replay call by call; the A/B switch); 2 the check
 *                             mode (every code word compared, and the comparisons the rule would have left out counted;
 *                             with gumcall=2 the one call's replay is checked against the walk; dmawalk.c
 *                             kh1_dma_gumfast).  N is the low 4 bits; + 16 (the default is gumfast=24): each replayed
 *                             batch keeps its gumhash key slot and gumknown verdict slot on the chain's record, so its
 *                             run goes from its key straight to them and reads the routine slots no held unpack writes
 *                             from VU memory directly (gumfast=8 the path before it); + 64 that one's check mode (the
 *                             lookups made too, compared and used; vu1_draw.h kh1_vu1_gm_n)
 *       gumhand=0             #249: every natgummivb hit's matrices made whole (as before); 1, the default: a hit's
 *                             matrices 0 and 1 kept from the hit before when vf01-12 did not change, each colour block
 *                             when its multiplier's qword did not either, and gumhome's memcmps skipped for a hit whose
 *                             matrices are the hit before's; 2 the check mode (made whole and compared as well;
 *                             vu1_draw.h kh1_vu1_gumhand, docs/tt-room10-walks.md "#249")
 *       gumhome=0             #197: every natgummivb hit's draw reads its matrices from u_m[0] (as before), so two Gummi
 *                             runs join on the GPU thread only with the same matrices; 8, the default: a hit is drawn at
 *                             a home k x its matrices (k < 8) after the draw before it, from a copy of its entry at that
 *                             home, so runs with other matrices join (natdraw.h kh1_natvbgum_at; docs/tt-room10-walks.md
 *                             "F3 made"); 2-32 the homes an entry may have
 *       gummore=0             #198: Gummi batches with a UV scroll slot or more than 30 colour blocks parsed every frame (as
 *                             before #198, the A/B switch); 3, the default again since #279: both cached (1 the scroll
 *                             rows only, 2 the wide entries only; natdraw.c kh1_natvbgum_more, docs/tt-room10-walks.md "#198")
 *       gumcb=0               #279: a natgummivb hit's colour blocks made as 4 x 4 matrices on the CPU (#198's form, as
 *                             before); 1, the default: a block is its multiplier's row and the lit shader colours a
 *                             vertex (L x (n', 1)) times it, with L and the light rows once a hit (natdraw.c
 *                             kh1_natvbgum_cb, shadergen.c "#279", docs/gummi-flight-profile.md candidate 2); only an
 *                             entry the form gives fewer matrices (3 colour blocks or more), the rest #198's form
 *       gumcbfit=1            #279: a compact hit at gumhome's homes (spaced by #198's form's matrices): 1, the
 *                             default, padded with 0 matrices to the home's size; 0 its own matrices, the rest of its
 *                             home a gap (Vita3K drew the Gummi flight's 7,650 broken); 2 at home 0 always (natdraw.c
 *                             kh1_natvbgum_cbfit)
 *       gumtex=1              #208, profiling (off by default): the watchdog's `gumtex=1:` line, the Gummi's native ops by
 *                             draw state a window: state changes between them, distinct states and textures a frame,
 *                             and what an exact reorder of the opaque ones could save (pipes.c gt_op;
 *                             docs/tt-room10-walks.md "F3b"); 2 (#209) also the `gumtex=2:` line, the ops whose blend
 *                             is exactly "off" (colour block A.w 128, palette alpha 0 / 128 in use), why the others
 *                             fail, and the reorder those could make exact (pipes.c ga_op; "F3c")
 *       gumskip=0             #196: every Gummi batch's unpacks written into VU memory (as before); 1, the default: with
 *                             natgummivb on, a batch's unpacks are held and a natgummivb hit is found from them alone and
 *                             drawn without writing them (vu1.c kh1_vu1_gumskip; docs/tt-room10-walks.md "F1"); 2 the
 *                             check mode (every later run made twice, slow: a host tool, KH1_HOST_GUMSKIP=2)
 *       natgummivb=0          2026-11-12: the Gummi programs' batches (C0 / C1 / C3) parsed every frame and lit on the
 *                             CPU (as before); 1, the default: with natvb on, a batch seen twice is cached in natvb's arena
 *                             with its normals and drawn from GPU memory, lit by the vertex shader (natdraw.h natgummivb):
 *                             a hit hands over the stubs, the matrix, the light rows and a colour block a multiplier
 *       natvb3=0              0.0.45: P2 / P3's batches (the fogged map, the cells' translucent layer) parsed every frame,
 *                             their fog and UV scroll on the CPU (as before); 1, the default: with natvb and natvbmap on,
 *                             cached as P0's and drawn by the map vertex shader, which makes F from w and adds the scroll
 *                             row (natdraw.h "P2 / P3 entries"); a batch not wholly inside the z planes is parsed as before
 *       logasync=0            0.0.45: each log line written by the thread that prints it (as before); 1, the default: a
 *                             thread of its own on core 3 writes them (log_async.c: after the console's sleep a write took
 *                             ~0.4 s and the game thread's lines hitched it)
 *       skipmovies=1          0.0.45 (the menu's Debug tab): every movie ends as it opens (movies=0's stub, live)
 *       distart=1             0.0.46 (the menu's Debug tab): the boot plays di_start.txt into the Destiny Islands room
 *                             (sword kept, shield given up), then hands over the controls (pad.c's end line)
 *       perfcount=0           issue 168: no work counter lines; 1, the default: a `vpk-perfcount: w FIRST LAST FRAMES
 *                             name=total ...` line every 300 frames (perfcount.c, docs/perfcount.md)
 *       natvb13=0             P13's runs parsed every frame (the host's default; the Vita's until 0.0.28)
 *       natvb13=1             with natvb on, P13's runs whose vertices each have one bone cached as P18's (vu1_draw.h;
 *                             no frame-rate gain in the 2026-11-06 Vita A/B, draws a window ~1.8x)
 *       natvb13=2             (2026-11-07; the Vita's default since 0.0.29) with natvb on, P13's runs of at most 4 bones a vertex cached GPU-skinned: each
 *                             bone's pre-weighted position and index in GPU memory, summed by the vertex shader, so a
 *                             hit hands over only the matrices (natdraw.h "GPU-skinned P13 entries"; runs of at most 2
 *                             bones in the 52-byte form, 3-4 in the 88-byte one; cached runs of one form join a draw)
 *       natvb13=3             as 2 with every cached run in the 88-byte four-bone form (all of them can join)
 *       natvbjoin=0           with natvb on, each cached run its own GPU draw (as before 2026-11-02); 1, the default:
 *                             a cached run joins the cached draw before it when its entry's matrices come after that
 *                             draw's (cmdbuf.c vb_join; 32-bit indices into natvb's memory, the same triangles)
 *       natvboverlap=0        0.0.97: do not join a cached run whose matrix home overlaps the preceding draw; 1, the
 *                             default, joins it only when all overlapping matrices are byte-identical
 *       natjcext=0             0.0.101: do not materialize a compatible natjc kept list so a following cached run can
 *                             join it; 1, the default
 *       natvbrel=0            with natvbjoin on, a joined draw's indices from natvb's memory's start (as before 0.0.36:
 *                             natvb13's joined P13 draws wrecked under Vita3K); 1, the default: from its first run's entry
 *       natvbreb=0            2026-11-20 (#214): a cached run whose entry is before the joined draw's first one is a draw
 *                             of its own (as before); 1, the default: it joins when the draw still spans fewer than
 *                             65536 vertices, the draw's base moved back to its entry (cmdbuf.c vb_join)
 *       natvbrebmax=N         #233: a move-back that would raise more than N of the draw's indices is refused (the run a
 *                             draw of its own); 16384 the default, 0 no cap (cmdbuf.c)
 *       natvbbulk=0           with natvbjoin on, a join reads the cached run's indices one by one from natvb's uncached
 *                             memory (as before 2026-11-03); 1, the default: copied out in blocks first (cmdbuf.c)
 *       natinplace=0          with natdirect on, the GPU thread copies each payload's records into its op before
 *                             listing them (as before 2026-11-04); 1, the default: read where they are in the pool
 *                             (pipes.c r_nat_dir, the same ops and draws)
 *       natwhole=0            with natinplace on, the GPU thread walks every payload's records for their length (as
 *                             before 2026-11-04); 1, the default: one that fits in the op whole, its length from its
 *                             header (pipes.c r_nat_dir, the same ops and draws)
 *       natpf=0               the native triangles' listing without its prefetch of the records ahead (natdraw.c;
 *                             1, the default)
 *       neon=MASK             stage 9's port override table (host/ovr/overrides.tsv): the game functions run as hand-written
 *                             NEON where their bit is set (every bit, the default); 0 runs the game's matching C for all
 *                             (#217: bit 10, 0x400, the skeleton's pass func_001636d0, host/ovr/ik.c; neon=0x3ff turns it off)
 *                             (#225: bit 11, 0x800, the motion's pose builder func_001655e0, host/ovr/motion.c;
 *                             neon=0x7ff turns it off)
 *                             (#281: bit 13, 0x2000, wm.x's Gummi bone pass and block matrices wm_00f65480 /
 *                             wm_00f5dd78, host/ovr/wmpose.c; neon=0x1fff turns it off)
 *       fnprof=1              (opt-in, a KH1_FNPROF=1 build) the game thread's functions sampled, `kh1-fnprof:` lines at
 *                             the stop (fnprofstart= / fnprofend= the frames; tools/vita/fnprof.py)
 *       neonprof=1            time 1 call in 16 of each override, either form: a `neon:` watchdog line of est. ms a window
 *       natvbhome=0           every natvb entry's matrices at u_m[0], so cached runs never join (1, the default: each
 *                             new entry's after the last one's, natdraw.c)
 *       hoist=0               keep the game's pass order (2026-10-31; 1, the default: passes that split a scene and
 *                             do not touch it, the Dive's shadow, are drawn ahead of it and its two parts joined)
 *       present=0             copy each picture into a surface of its own and present it every frame (as before
 *                             2026-10-31); 1, the default: each new picture presented once, from the display target
 *       shot=FIRST[,STEP[,COUNT]]  2026-11-02: the display and 3D targets as PPMs, ux0:data/kh1/shot-N-K.ppm (N the
 *                             picture, K the KH1_RT_* kind), at picture FIRST and every STEP after it, COUNT of them
 *                             (default 250, 1), to see a Vita's picture over FTP (docs/vita-build.md); in Vita3K the CPU
 *                             reads no GPU pixels, so they come out black there
 *       pendgpu=0             uploads into a target its last scene still uses are written by the CPU after waiting
 *                             for that scene (as before 2026-11-01); 1, the default: the GPU writes them at the start
 *                             of the target's next scene, with no wait (gxm.c put_fill / put_draw; vitagl.c since
 *                             0.0.15: a staging copy drawn into the target, pend_gpu_target)
 *       pendfast=0            uploads into targets written by the CPU a word at a time (as before 2026-11-02); 1, the
 *                             default: a whole block inside the target as 8 rows of 8 pixels (gxm.c pend_write)
 *       t4band=0              T4 uploads stored a pixel at a time (as before 2026-11-04); 1, the default: whole 32 x 16
 *                             blocks at once (host/null/gsmem.c band_t4: the world map's streamed T4 textures)
 *       texblk=0              no stored-block cache (as before 2026-11-04); 1, the default: a whole-block upload's
 *                             blocks kept by a hash of its bytes and copied in when those bytes come again
 *                             (host/null/gsmem.c kb_*: Select World's textures streamed through one slot)
 *       p2same=0              PATH2's image qwords stored as they come (as before 2026-11-06); 1, the default: a whole
 *                             IMAGE packet there skipped when it brings the same bytes again (dmawalk.c img_piece)
 *       p2join=0              PATH2's IMAGE packets reach the GS worker in 1,024-qword pieces (as before 2026-11-07); 1,
 *                             the default: whole (gsqueue.h kh1_gsq_hold), so p2same and the kept blocks apply to them
 *       lzcopy=0              stage 7 (docs/native-plan.md "Stage 7, second"): a local->local copy in GS memory copies in
 *                             every block still waiting (kblazy's kept blocks, texsrc's bound ones) first, as before;
 *                             1, the default: only the blocks its two rectangles touch
 *       kblazy=0              an upload from kept blocks copies them at once (as before 2026-11-07); 1, the default:
 *                             their bytes are copied only when something reads or stores them (gsmem.c lz_*)
 *       gifref=0              the GIF channel's texture pixels copied into the GS worker's ring (as before 2026-11-09);
 *                             1, the default: a block of only IMAGE pixels from the game's image handed over by where
 *                             it is (dmawalk.c gs_block_ref); 2: check mode, hashed when put and when read
 *       p2ref=0               a DIRECT's texture pixels copied into the GS worker's ring (as before stage 6); 1, the
 *                             default: IMAGE pixels from the game's image under a REF tag handed over by where they
 *                             are (dmawalk.c direct_run); 2: check mode, hashed when put and when read
 *       natvbpld=0            natvb's sampled hash without prefetches (as before 2026-11-09); 1, the default: its
 *                             words and natone's entries fetched ahead (natdraw.c kh1_natvb_pld)
 *       vu0r=0xff             the hand-written VU0 packet builders (magic, particles, trails: host/port/vu0r.c),
 *                             one bit each: 1 ab0e0, 2 ae010, 4 afac0, 8 b1ab8, 0x10 b3870, 0x20 b6910, 0x40 b8198
 *                             (the trails), 0x80 func_001aa1f8 (16 x 16 image loads); a bit off is the old stub,
 *                             nothing drawn (as before 2026-11-09)
 *       gifbulk=0             the GS worker's bulk vertex decoders take PACKED tags of one [ST, RGBAQ, XYZF2] a loop only
 *                             (as 0.0.73); 1, the default: of any number a loop (the particles' 3 and 4: dmawalk.c)
 *       pppstrip=0            PPP's PACKED XYZ2 vertices a gs_kick each (as 0.0.73); 1, the default: a TRISTRIP's
 *                             through the GS worker's strip path, one op a strip (host/null/gsregs.c)
 *       vu0rfast=0            those builders with their VU0 ops as calls (as before 2026-11-10); 1, the default:
 *                             the ops inline and in NEON (host/port/vu0r_fast.c, the same results)
 *       vu0rnat=0x50          the builders written as native C (host/port/vu0r_native.c) by vu0r='s bits: 0x10
 *                             func_001b3870, 0x40 func_001b8198; 0 for the translation (the same output)
 *       vu0rnatab=1           (opt-in) vu0rnat flipped between 0 and its mask each log window: an A/B in one run
 *       b3870gpu=0            2026-11-17 (on by default on the Vita since 0.0.181; docs/native-b3870.md): PPP's flag-4 quads
 *                             of the waterfall's form drawn on the GPU from meshes kept in natobj's reserve (the vu0r
 *                             line's b3870gpu counts)
 *       b3870tri=0            #268 (on by default on the Vita again since #292; #269 had turned it off for effects missing
 *                             in Vita3K, which draws none of the GPU path's draws (#284), while the console draws them,
 *                             0.8.268): b3870gpu takes type 2's commands (textured triangles) too, each kept as a quad
 *                             with its third corner twice; 0 refuses them, the CPU path (docs/native-b3870.md)
 *       b3870why=1            #268 (opt-in): the b3870why line's time by reason (its calls, vertices and quads by why
 *                             the GPU path takes or refuses them are always on the line); docs/native-b3870.md
 *       b3870rep=1            2026-11-17 (opt-in; docs/waterfall-fill.md): whether b3870's calls repeat their model,
 *                             vertices, parameters and matrices from the picture before (the vu0r line's b3870rep)
 *       vu0rtime=1            (opt-in) the builders' milliseconds a window, and their channel-2 sends', in the vu0r line
 *       vu0rflags=0           2026-11-13 (busy-profile): the translated builders' flagged FMACs store the result and
 *                             test each field with a VFP compare (as before); 1, the default: the MAC / status flags
 *                             from the NEON result as integer masks (host/port/vu0r_ops.h vn_flags, the same flags)
 *       vu0rclip=0            2026-11-13 (busy-profile): the translated builders' runs of vclipw one at a time, each
 *                             judgment moved out of NEON on its own (as before); 1, the default: a run of 2-4 judged
 *                             in NEON and moved once (vu0r_translate.py fuse_clips, vu0r_ops.h vu_clipw2-4)
 *       vu0inl=0              2026-11-13 (busy-profile): the VU0 macro ops of the translated ppp code (PlatVu0Fmac, Move,
 *                             Ftoi, Itof, Lq, Sq, Div) as calls into host/port/vu0.c (as before); 1, the default: inlined
 *                             at their call sites (include/platform/vu.h, the same results)
 *       natbjoin=0            the GPU thread takes natone's chains a packet at a time (as before 2026-11-09); 1, the
 *                             default: a chain at a time, its packets' indices joined once and kept (pipes.c
 *                             r_nat_chain); 2: check mode, both ways expanded and compared, drawn the old way
 *       texcheck=1            debug: every texture handed to the GPU compared with GS memory's decode (slow; the
 *                             watchdog's kblazy line counts the textures that differ); 0, the default: none
 *       texsrc=0              2026-11-10 (stage 4): renderer B's texture uploads stored into GS memory and compared
 *                             with what is there (as before 0.0.922); 1, the default: those uploads (whole IMAGE
 *                             packets by reference, gifref) bound to their source in main memory, not stored: GS memory
 *                             gets their bytes only when something reads it, the texture cache decodes them from the
 *                             source (gsmem.c texsrc); 2: check mode, stored as before and every texture a binding
 *                             answers compared with GS memory's decode (slow)
 *       texkey=0              2026-11-12 (stage 7): a texture lookup's stamp hint, then its layout's stamp scan, then
 *                             (texsrc=1) every slot scanned for the source's entry (as before); 1, the default: a
 *                             texture that is exactly one live binding is looked up by its source key after the hint,
 *                             by an index of the keys (texcache.c), no scan
 *       srchash=0             2026-11-13 (gs-ops): a block bound to its source (texsrc) is stored from it whenever its
 *                             content hash is wanted (as before); 1, the default: the hash kept by the source's key,
 *                             so an upload from kept blocks over it, a signature and a CLUT load do not decode it
 *                             (gsmem.c sbm); 2: check mode
 *       srcsig=0              2026-11-16 (road step 11): with srchash, a texture's signature that takes a waiting block's
 *                             hash from the memo leaves the block waiting, a note in the frame copy that the GPU thread
 *                             decodes (as 0.5.32-0.8.0); 1, the default: the GS worker stores it there, as srchash=0
 *                             did (gsmem.c kh1_gsmem_tex_sig, docs/gs-ops-wait.md)
 *       kbpages=0             2026-11-13 (gs-ops): an unchanged upload matched by its generation whose pages were
 *                             stored to since goes through every kept block of its rectangle (as before); 1, the
 *                             default: only the blocks in those pages (gsmem.c kb_apply)
 *       clutlazy=0            2026-11-13 (gs-ops): an 8-bit CLUT load copies its 256 entries into the CLUT buffer at
 *                             once (as before); 1, the default: the copy waits until something reads the buffer
 *                             (gsmem.c clut_flush); 2: check mode
 *       cpblk=0               2026-11-13 (gs-ops): a local->local copy of whole blocks in one format through cpfast's
 *                             address tables, a pixel at a time (as before); 1, the default: a block at a time
 *                             (gsmem.c cp_blocks)
 *       cluthash=0            2026-11-13 (gs-ops): a CLUT load whose blocks are in GS memory kept one palette an
 *                             address and found by comparing the blocks' words (as before); 1, the default: kept by
 *                             the blocks' content hashes, a slot a palette (gsmem.c clut_kept); 2: check mode
 *       clutkept=64           2026-11-12: 64 kept CLUTs, direct-mapped (as before); 512, the default: the source-keyed
 *                             palettes of renderer B (clutsrc) found again instead of overwritten (gsmem.c clut_kept)
 *       tgtclamp=0            2026-11-12: a texture over a render target's base checked for uploads over all of its
 *                             columns (as before: a 1024-wide texture of the 512-wide 3D target, the Destiny Islands'
 *                             room 3 events, went to GS memory's bytes, 4 MiB converted a frame); 1, the default: over
 *                             the target's row length only (cmdbuf.c sampled)
 *       natmap=1              2026-11-13: the native map renderer's shadow mode (natmap.c): each grid chain's cells
 *                             found in / built into the room and gathered as its draws would be; drawn as before; the
 *                             `natmap=` line counts it (docs/native-map-renderer.md M3a); 2: P0's chain drawn from the
 *                             room (M3b); 3, the default since 2026-11-15: also P2's and P3's cells, a REF at a time in
 *                             the game's order (M4: the `natmap=3 M4` line); 0: every grid chain walked as before
 *       drawrep=2             (off by default since 2026-11-16, docs/pr99-review-fixes.md: no gain measured on
 *                             0.7.110; vitagl.c, docs/gpu-thread-0.0.140.md): a draw from GPU memory
 *                             equal to the packed draw before but for its vertices (1) or also its texture (2) goes to
 *                             the vitaGL fork's vglDrawElementsPackedSameKH1 / vglDrawElementsPackedTexKH1 (the stream
 *                             and the draw only; the fork says no when its own state moved); 0, the default: every
 *                             draw the full way
 *       jclook=1              2026-11-16, profiling (off by default): natjc's lookups timed (one in 8, cmdbuf.c) and the
 *                             watchdog's `natjc lookups` line
 *       picgaps=1             2026-11-16, profiling (off by default): the time between two pictures shown measured
 *                             (display.c) and the watchdog's `picture gaps` line
 *       frameparts=1          #182, profiling (off by default): the watchdog's `gs worker's frame op's rest` line, the
 *                             frame op's "the rest" by part (host/null/pipes.c kh1_pipes_rest_us, docs/gs-frame-op.md)
 *       snapchunk=N           #182: 1 (the default) copies the texels a frame's uploads read for the GPU thread into
 *                             1 MiB chunks kept from frame to frame (host/null/pipes.c, docs/gs-frame-op.md), so a
 *                             room load's large copy no longer fails and leaves the GPU frame on the GS worker; 0 one
 *                             buffer grown to 1.5 times a frame's need, as before; 2 the chunks checked (each entry
 *                             hashed as copied and after its submit, on the frameparts=1 line)
 *       snapback=0            #204 (#195): 1, the default: after the frame's copy fails (the GPU frame on the GS
 *                             worker), the copies are tried again later, the gap doubling while tries fail; 0 given up
 *                             for good, as before #195 (docs/gs-frame-op.md "Back to the copies"; the old form,
 *                             snapchunk= plus 10, still works)
 *       natmapc2=5            2026-11-15 the default (C2 / C3): the chain's state from the game's set-up data and its
 *                             tags 0-2 taken without the walk (1 / 2 the check / use of the state only, 3 the set-up's
 *                             check against the walk, 4 tags 0 / 1 only, 0 off); natsetup=1 (the default) the map
 *                             programs' set-up and MSCNT entry as C (2 each run compared with the translation);
 *                             natmapc4=1 (the default) a cell a plane cuts drawn batch by batch (0: walked whole)
 *       natp2sort=1           2026-11-17 the default (#156): P2's map batches (opaque mesh A with fog) handed over
 *                             grouped by texture state for the chain, as P0's (0: the game's order, a DIRECT at each
 *                             change; natmap.h)
 *       natp3sort=1           #233, the default: P3's map batches (translucent mesh B) held for the chain, each joined
 *                             to the latest earlier run of its texture state when its screen box overlaps nothing it
 *                             passes (0: the game's order; 2: as 1, every swapped pair checked; natmap.c)
 *       natmapsc=1            #153, the default: natmap's room keeps its colours with scale 1 and each draw hands the
 *                             chain's colour scale and P0's F to the map shader, so the game's colour pulse no longer
 *                             starts the room again (0: the scale in the room, a new one walks the chain, as before)
 *       natmapsctest=1 / 2    #153, a test (0 the default; the picture is tinted): the colour scale natmap reads times
 *                             (0.75, 0.875, 1.25, 1) (1), or its RGB pulsed over 64 frames (2)
 *       natmapkey=1           #153, diagnostic (off by default): each window, by P0 / P2 / P3, the chains whose room key
 *                             (the colour scale vf31 / vf27, P0's F) was not the room's, by part, and a few samples
 *       skipmap=1             2026-11-12, diagnostic (0 the default; the picture is wrong): the map grid's chains not
 *                             walked (dmawalk.c); skipobj=1 renderer B's sends; skipppp=1 the effect draw (ppp.c)
 *       skipblend=1 / 2       2026-11-12, diagnostic (0 the default; the picture is wrong with it): translucent draws
 *                             into the 3D target not sent, 1 all of them, 2 only the P2 / P3 map layers (vitagl.c)
 *       fasthalf=0            2026-11-12: the fast fragment form all in float (as before); 1, the default: its colour
 *                             registers half4 (FP16), coordinates, alpha-test steps and divides float (shadergen.c)
 *       shaderstat=1          2026-11-12 (diagnostic, 0 the default): each window the fragment programs with the most
 *                             P2 / P3 map draws and the most draws, with their keys (vitagl.c)
 *       regmap=0              2026-11-15: an indexed texture's region windows through the shader's clamp or taps (as
 *                             before); 1, the default: REGION_CLAMP and every REGION_REPEAT axis of a P4 / P8 texture
 *                             drawn from a copy whose texels are mapped by the GS's rule, read direct with the GPU's
 *                             clamp or repeat (vitagl.c kh1_vita_regmap, sampler.h kh1_sampler_remap;
 *                             docs/first-district-gpu.md); tilemb=N: the copies' room in MiB (8)
 *       tileage=N             2026-11-16: a regtile / regmap copy no draw bound for N frames is given back to vitaGL
 *                             (default 150; 0 keeps every copy until its room is wanted, as before; docs/cdram-skips.md)
 *       texclamp=0            2026-11-16: a texture whose TEX0 TW or TH is over 10 is refused and its draws skipped, as
 *                             before; 1, the default: read as 1024 texels on that axis (docs/cdram-skips.md)
 *       regtile=0             2026-11-12: REGION_REPEAT draws through the shader's taps (as before); 1, the default: a
 *                             tile at the origin (fix 0, mask 2^k - 1) drawn from a repeated tile texture with the
 *                             GPU's repeat and a direct texel read (sampler.c, vitagl.c; the shack's waterfall)
 *       texswz=0              2026-11-12: every cached texture stored LINEAR (as before); 1, the default: RGBA8,
 *                             A1B5G5R5 and P8 textures up to 256 x 256 stored SCE_GXM_TEXTURE_SWIZZLED (vitagl.c)
 *       loosepart=0           #289: a large loose texture (over 256 x 256) converted whole whenever its stamp moved, as
 *                             before; 1, the default: only its cells whose pages in the frame copy moved; 2 the check
 *                             mode (each update in part compared with a whole conversion; vitagl.c loose_part)
 *       loosefit=0            #289: a large loose texture's slot and memory as before; 1, the default: an unused entry
 *                             of its size and format first, the unused large entries given back when a creation fails;
 *                             looseage=N: a large entry no draw bound for N frames given back (default 60; 0 never)
 *       loosesame=0           2026-11-12: a loose texture (no cache entry, no target) converted again whenever its pages
 *                             moved; 1, the default: read back and compared whole with a CPU copy of its last conversion,
 *                             and not converted when equal (vitagl.c loose_texture; Destiny Islands' 256 x 256 at 0x3600,
 *                             the same bytes uploaded every frame, docs/destiny-islands-live-views-0.0.107.md)
 *       goto=E@F              2026-11-12 (measurement runs; goto=W,R,E above is another form): once, from frame F with a player on the field, entrance E of
 *                             the current world asked for as a door would (host/null/room.c; host KH1_HOST_GOTO)
 *       snapsrc=0            stage 4 part 2: the frame copy for the GPU thread stores every block still waiting in its
 *                             source first (as before 0.0.98); 1, the default: such blocks (bound this frame or the
 *                             one before) stay waiting, the copy notes their source and its readers decode them when
 *                             they reach them (gsmem.c kh1_gsmem_snap_take); 2: check mode, stored as before, each
 *                             first decoded as a reader would and compared (the watchdog's snapsrc line); 3: as 1
 *                             but the large uploads' blocks noted too (0.0.983; 1 stores those at the take, since
 *                             the GPU thread's target uploads read them every frame)
 *       ldsrc=0               stage 4 part 2: large uploads (gsimage.c load_big) from their kept copy's kept blocks,
 *                             the default (after 0.0.984); 1: with texsrc=1 bound to the kept copy as renderer B's
 *                             uploads are to theirs, a copy replaced by a new buffer, not overwritten (the default
 *                             in 0.0.98-0.0.984; slower on the Vita: the frame copy stores those blocks every frame)
 *       ldsmall=0             stage 4 finish: a small upload (below 64 KiB, its bytes copied into the GS worker's ring) is
 *                             compared whole with what the rectangle held (as before); 1, the default: its op names the
 *                             game's buffer and the worker's imgtrust takes an unchanged one from the same buffer by a
 *                             dense sample (compared whole one frame in imgtrust=); 2: check mode, compared anyway
 *       texmulti=0            stage 4 finish: a texture whose blocks all wait in sources but over more than one binding
 *                             is found by its blocks' signature, which stores and hashes them (as before); 1, the
 *                             default: it is keyed by its blocks' bindings and places, as a view of one binding is
 *       clutsrc=0             stage 4 finish: a CLUT load stores the blocks it reads that still wait in a source (as
 *                             before); 1, the default: it compares its kept entries' words with those blocks decoded
 *                             from the source, storing nothing when they are the same; 2: check mode
 *       pendsrc=0             stage 4 finish: the GPU thread's uploads into targets read every block from the frame copy
 *                             (a block it only noted decoded into it first; the large uploads' blocks stored at the take
 *                             as before); 1, the default: a whole CT32 block noted from its source goes in from the
 *                             source's rows, and the take notes the large uploads' blocks (ldsrc) too; 2: check mode
 *                             (each such block compared with its decode; the watchdog's pendsrc line)
 *       gsreadsrc=0           #328: the GPU thread's frame-copy readers as before (pendsrc's whole CT32 blocks from their
 *                             source, every other block read from the copy, a note decoded into it first); 1, the
 *                             default: an upload into a target's block of any noted PSM and mask, and a loose texture
 *                             whose blocks are all noted in the PSM it reads, from the notes' sources, the copy untouched;
 *                             2: check mode (each loose rectangle so read compared with the copy's; the gsreads line)
 *       ldgen=0               stage 7 (docs/native-plan.md "Stage 7, second"): a small upload's bytes are copied into the
 *                             GS worker's ring and checked there (ldsmall, as before); 1, the default: kept on the game
 *                             thread as the large ones are (ldtrust's rules, ldsmall's dense sample), the same bytes
 *                             again handed to the worker by generation, with no copy; 2: check mode, those taken by
 *                             their sample compared whole too (the watchdog's ldgen line)
 *       ldback=0              2026-11-14 (docs/native-plan.md "The game thread's port work in Traverse Town"): a kept
 *                             load's whole compare every imgtrust's N frames (as before); 64, the default: the period
 *                             doubles each time the compare finds it the same, up to this many frames (the watchdog's
 *                             ldback line; ldgen=2 / ldtrust=2 still check every load whole)
 *       qwake=0               2026-11-14: a thread waiting for a queue position is signalled after every op the
 *                             consumer runs (as before); 1, the default: only once that position is reached (the
 *                             watchdog's qwake line)
 *       pppref=0              2026-11-14: the effects' batched sends copied chain -> scratch -> batch -> the GS worker's
 *                             ring (as before); 1, the default: copied once into the batch, which the worker reads
 *                             where it is; 2: check mode, each batch hashed when put and when read (the pppref line)
 *       pppffwd=0             issue 186 (host/ovr/pppstep.c, docs/di-room3-game-stall.md): in a cutscene's skip run (128
 *                             vblanks a step) every live effect stepped 64 times a step, as the game has it; 1, the
 *                             default: once, its time still run through the 128 vblanks so effects end when they did
 *                             (the pppffwd line: effects fast-forwarded, steps left out)
 *       pppgpu=0              issue 215 (docs/ppp-native.md "Native draws"): the effects' primitives each their own
 *                             recording op and prim_state on the GS worker (as before); 1, the default: a run in one
 *                             state as GPU vertex arrays in one op with one vertex context; 2: check mode, each joining
 *                             primitive's state and vertices also made the old way and compared (the pppgpu line)
 *       pppsprite=0           issue 223 (docs/ppp-native.md "The sprite loop"): the effects' sprite loops ([TEX0, A+D, ST,
 *                             RGBAQ, XYZF2, ST, XYZF2]) read register by register; 1, the default: a loop at a time in
 *                             bulk; 2: check mode, each loop also read register by register and compared (the pppsprite
 *                             line)
 *       pppskip=0             issue 223 (docs/ppp-native.md "Repeated state"): every CLUT load in the effects' records
 *                             looked up; 1, the default: a load that repeats the one before, with nothing in GS memory
 *                             or the palette cache changed since, answered as before with no lookup; 2: check mode, such
 *                             a load also done in full and compared (the pppsprite line)
 *       pppskip1=0            issue 229 (docs/ppp-native.md "The first repeat"): with pppskip on, only a load that stored
 *                             nothing is kept for the next; 1, the default: a load that stored or was put is kept too,
 *                             so a run of identical loads is answered from its second (pppskip=2 checks these too)
 *       pppsprfast=0          issue 229 (docs/ppp-native.md "The sprite path's hooks"): every sprite's description built
 *                             for GS memory's two sprite models; 1, the default: a sprite both refuse on its PRIM alone
 *                             (the effects' TME without FST) answered without it; 2: check mode, both models called and
 *                             must refuse (the pppsprite line)
 *       pppsprconv=0          issue 229 (docs/ppp-native.md "The sprite's GPU vertices"): pppgpu's sprites converted by
 *                             gsconv's gc_prim_chunk (six corners through the assembler); 1, the default: the same bytes
 *                             from the two diagonal corners converted; 2: check mode, both made and compared (the
 *                             pppsprfast line)
 *       pppprof=1             issue 215 (docs/ppp-native.md "Where w_ppp's time goes"): the GS worker's w_ppp timed by
 *                             part (records, register writes, bulk vertices, uploads; the recorder's draw state, texture
 *                             lookups, CLUT loads and conversions in them), the pppprof line; 0, the default: not timed;
 *                             2 (issue 244): w_ppp's whole time and counts only, two clock reads a call (the parts' own
 *                             reads cost more than what they time where the clock is slow)
 *       pppconv=0             issue 244 (docs/ppp-native.md "The effects' quads"): pppgpu's strips converted by gsconv's
 *                             gc_strip_chunk (as before); 1, the default: the same bytes made with the run's constants
 *                             once and a vertex that repeats the one three before not converted again; 2: check mode,
 *                             each strip also made by gc_strip_chunk and compared (the pppconv line)
 *       pppquad=0             issue 251 (docs/ppp-native.md "The quad packets in one pass"): pppgpu's XYZF2 strips (the PPP
 *                             models' quad packets) through the GS model's gs_strip and then pc_strip_chunk (as before);
 *                             1, the default (with pppconv=1): the GS model's vertices, counts and draw bits and the
 *                             chunk's GPU vertices and triangles made in one pass from the packed qwords; 2: check mode,
 *                             each such strip also made the old way from the same state and compared, both timed (the
 *                             pppquad line)
 *       ldtrust=0             stage 4 finish: every large upload compared whole with its kept copy on the game thread
 *                             (as before); 1, the default: a source found the same is taken as the same again by
 *                             imgtrust's sample (same address, no GS store into it, no room change or disc read for 60
 *                             frames; compared whole one frame in imgtrust=); 2: check mode, compared whole every time
 *                             and the sample's mistakes counted (the watchdog's ldtrust line)
 *       biggen=0              large uploads matched by their generation store the pages stored to since pixel by pixel
 *                             (as before 2026-11-06); 1, the default: those copy their kept blocks in (gsmem.c, the
 *                             Dive's unchanged large uploads into the slot capture's pages)
 *       awake=N               2026-11-14: the console kept awake by a power tick a second from a thread of its own
 *                             (sceKernelPowerTick): 1, the default, no dimming, screen-off or auto-suspend; 2 only
 *                             auto-suspend off (the screen may go off); 0 none, the system's idle timers as before
 *       wdprio=N              the watchdog's priority against the game's threads (2026-11-01): -20, the default, above
 *                             them; 0 theirs, as before (it then waits for the GPU thread on the third core)
 *       fxnodiscard=0         2026-11-17 (on by default on the Vita since 0.0.181; docs/waterfall-fill.md): blended draws whose alpha test fails
 *                             only at alpha 0 under a blend that keeps the colour there are drawn with no discard (the
 *                             colour the same; the frame's alpha written 0 where the GS leaves it)
 *       fxcheap=N             2026-11-17 (diagnostic, off by default; docs/waterfall-fill.md): the GS path's blended
 *                             draws (the effects) with a cheaper fragment shader, a bit a cut: 1 no alpha test, 2 no
 *                             fog, 4 no TEXA, 8 no region clamp; 15 all (0.0.169's 1): the picture may be wrong
 *       fastfs=N              0.0.97 (vitagl.c, docs/gpu-fill.md): the fragment shaders' fast form: 2, the default,
 *                             the GS's colour steps on the 0..1 scale without their rounding (a colour within a few
 *                             steps of 255) and the texel read straight from the interpolated coordinate where it can;
 *                             1 the fast form with every texel read as before; 0 the exact GS steps (as before 0.0.97)
 *       progwarm=N            #152 (vitagl.c, docs/shader-prewarm.md): 1, the default, the GPU programs built are kept in
 *                             ux0:data/kh1/progkeys.bin and the next start builds them before the first frame (no
 *                             compile when a new kind of enemy first appears); 0 built on their first draw, as before
 *       progasync=N           #164 (vitagl.c, docs/shader-prewarm.md): 1, the default, a fragment shader first met after
 *                             the start (not in progkeys.bin) compiles on a low-priority thread into vitaGL's cache and
 *                             its draws are skipped until then (no ~300 ms compile on the GPU thread mid-fight); 0
 *                             compiled on the GPU thread at its first draw, as before
 *       progfresh=F           #164 (vitagl.c, a test switch): at frame F every program is built again from a fragment
 *                             source the cache has never seen (new keys mid-fight on demand); 0, the default, off
 *       shadercache=DIR       #152 (vgl_ui.c, a test switch): vitaGL's shader cache folder (ux0:data/kh1/shaders-vitagl
 *                             by default; a new folder is a cold cache)
 *       hold=F1,F2,...        0.0.972: the game thread stops 8 s at each of these frames (up to 8, in order), the
 *                             picture left on the screen: for comparing window captures in Vita3K (docs/gpu-fill.md)
 *       gputime=1             log each 2 s how long the GPU spent on each kind of scene (gxm.c; a polling thread, so
 *                             the frame rate of such a run is a little lower: for the split, not the speed)
 *       rcam=N                1 (the default) a free camera on the right stick, left / right and up / down (host/vita/
 *                             pad.c, fieldcam.c; rcaminv=1 flips up / down); -1 the same with left / right the other
 *                             way; 2 the stick's x only, sent as R2 / L2 (the game's own turn); 0 sends the right
 *                             stick as it is (the PS2's: the command menu's cursor)
 *       snd=N                 1 (the default) plays the game's sound: the disc's own sound driver (LIBSSL.IRX) in
 *                             host/port/iop.c's IOP and spu2.c's SPU2, out through host/vita/audio.c; 0 keeps the
 *                             null server (silence)
 *       sndcore=N             pins the sound's tick thread and mixer to core N (0, 1 or 2); -1 lets them run on any
 *                             of cores 0-2 (at sndprio's priority); 3, the default since 0.0.13, puts all three sound
 *                             threads on the fourth core (shared with the system).  Refused (no CapUnlocker): with
 *                             no sndcore= line the tick thread and the mixer run on any of cores 0-2 (#213; 0.7.10
 *                             to 0.8.x pinned them to core 1, the GS worker's: sndcore=1 is that off switch).
 *                             #218: 12 (or 1-2) puts them on cores 1-2, never the game thread's core 0; -2 follows
 *                             the load, core 1 while the GS worker leaves room, core 2 otherwise (docs/sndcore-default.md)
 *       dmaasync=N            0.0.19, off by default since 0.0.20: 2 walks the DMA sends (VIF1 and its VU1 programs, the GIF) on a
 *                             walker thread up to a frame behind the game, as the PS2's DMA runs beside the EE; 1 waits
 *                             for each frame's walks at its vblank; 0 walks them on the game thread as before.  The game
 *                             waits for the walker at SyncPath(0), image loads and stores, disc reads (gsqueue.h)
 *       snapgpu=0             0.0.33: a target sampled while drawn copied by the CPU (snapreuse below); 1 ends its scene
 *                             and samples the target itself (the GPU stores a scene's tiles at its end); 2 (the default
 *                             since 0.0.35) ends its scene and has the GPU copy it into the snapshot, which is sampled
 *                             (1 let an effect read tiles already redrawn: thin black lines at camera cuts)
 *       snapreuse=0           0.0.32: a target sampled while drawn copied every time; 1 (the default) keeps the copy
 *                             when nothing wrote that target since (vitagl.c snapshot_of)
 *       matdedup=N            0.0.26: 1 (the default) leaves out a native draw's matrices when its program already holds
 *                             them (vitaGL then copies no uniform buffer for that draw); 0 sets them every draw
 *       unirows=N             0.0.96: 1 (the default) copies only the vertex-uniform rows a draw reads into vitaGL's
 *                             GPU buffer; 0 restores full-buffer copies after a changed uniform
 *       rtscenes=N            0.0.23: scenes (1-8, default 8) a framebuffer's render target takes in a frame before the
 *                             CPU waits for the GPU (vglSetupRenderTargetScenesNum); 1 is vitaGL's default
 *       dmacore=N             the walker's core: 3 (the default; the fourth, with CapUnlocker, and the sound then on
 *                             core 0 unless sndcore= is set) or 0-2; refused, the sends stay on the game thread
 *       sndprio=N             the sound's tick thread and mixer's priority against the game's threads (2026-10-31):
 *                             -4, the default, above them; 16 below them, as before (the sound then breaks up
 *                             when the cores are busy)
 *       sndneon=MASK          2026-11-09, spu2.c's mix passes in NEON (native-plan stage 8 step 2): bit 0 the
 *                             interpolation, bit 1 the reverb (both cores in four lanes), bit 2 the master volumes;
 *                             2026-11-11: bit 3 the ADPCM decode in two parts, bit 4 the envelope pass (a shift for
 *                             its division, its runs four at a time), bit 5 the reverb's memory in blocks, bit 6 the
 *                             noise generator's quiet stretches at once; 2026-11-19 (#216): bit 7 skips a silent
 *                             voice's interpolation and sums, bit 8 sums a dry-only or wet-only voice into two sums,
 *                             not four; 511 (the default) all, 127 the mix before #216, 7 0.0.47's, 0 the plain C.
 *                             The same samples either way
 *       iopcb=N               2026-11-09: 1 (the default) the sound driver's callbacks (the ones it calls through
 *                             tables in its data) run as the build's C; 0 leaves them to the IOP interpreter
 *       iopcbab=1             2026-11-09: iopcb 1 and 0 by turns, a watchdog window each (an A/B in one run)
 *       sndneonab=1           2026-11-09: sndneon= and 0 by turns, each for one watchdog window (an A/B in one run;
 *                             the sound line says which one the window had)
 *       sndneonb=MASK         2026-11-11: the mask sndneonab=1 alternates with (0 by default)
 *       iopmem=N              2026-11-11: 1 (the default) the sound driver's fast translation (each access masked into
 *                             the IOP's 2 MiB, narrow register hand-overs between its functions); 0 the checked one
 *                             (reports an access outside the IOP's RAM).  The same results either way
 *       iopmemab=1            2026-11-11: iopmem 1 and 0 by turns, a watchdog window each
 *       sndrec=1              2026-11-11: records everything the sound driver takes from the game into
 *                             ux0:data/kh1/sndrec.bin (tests/host/snd_test.c replays it); off by default
 *       sndprof=1             2026-11-19 (#216): a "sound by pass" line each window, the mix's time split by pass
 *                             and its voices counted (spu2.c); off by default (it reads the clock per pass and block)
 *       wide=N                how the picture fills the 960 x 544 screen (docs/vita-build.md "Wide screen"): 1 (the
 *                             default) a 16:9 view, hor+ (the 3D sees more at the sides, host/port/view.c), the HUD's
 *                             gauges and command menu at the screen's edges, menus and text in the centred 4:3
 *                             canvas; needs the GPU picture (else 2); 2 the 4:3 picture stretched to the whole
 *                             screen; 0 the 4:3 picture in black bars, as before (widescreen=N: the same)
 *       fps=1                 the mod menu's FPS counter (host/vita/menu.c), the pictures a second; 0 (the default)
 *                             off
 *       swapox=1              swaps circle and cross (cross confirms); reartouch=0 turns the rear pad's L2 / R2 /
 *                             L3 / R3 off; volume=N the sound's level, 0-100 (all three: the mod menu's, menu.c)
 *       skipscenes=1          START skips an event scene or a script movie (host/port/sceneskip.c; the mod menu's);
 *                             0 (the default) off
 *       strip=1               keeps the status strip (the alive square, the read / frame bars) over a full-screen
 *                             picture; by default it shows there only while no picture is
 *       logkeep=N             #212: the earlier launches' logs kept: at start, before the log opens, kh1.log becomes
 *                             kh1.log.1, kh1.log.1 kh1.log.2, and so on up to kh1.log.N, the oldest dropped (3, the
 *                             default; 0 overwrites kh1.log as before, the numbered copies left alone; at most 9).
 *                             Read on its own before the log opens (logkeep_read); tools/vita/hw_run.sh passes 0
 *   ux0:data/kh1/kh1.log      stdout and stderr (kh1.log.1 .. kh1.log.N the launches before, logkeep= above)
 *
 * Not part of the PS2 build. */
#include <psp2/ctrl.h>
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/display.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include "common.h"
#include "platform/natmap.h"
#include "platform/natobj.h" /* 2026-11-13 (docs/native-map-renderer.md M3a) */
#include "platform/target.h"
/* vita-port-kit (docs/vita-port-kit.md) */
#include "../../third_party/vita-port-kit/vita/runtime/config/vpk_config.h"
#include "platform/deep_profile.h"
#include "platform/vu0r_native.h"
#include "platform/primprep.h"
#include "../port/ppp_batch.h"
#include "../../third_party/vita-port-kit/vita/runtime/log/vpk_log.h"
#include "../../third_party/vita-port-kit/vita/runtime/clocks/vpk_clocks.h"
#include "../../third_party/vita-port-kit/vita/runtime/watchdog/vpk_watchdog.h"
#include "../../third_party/vita-port-kit/vita/runtime/procparam/vpk_procparam.h"
/* host/vita/audio.c: the sound */
extern int kh1_vita_snd, kh1_vita_snd_core, kh1_vita_snd_prio;
extern u32 kh1_vita_snd_us, kh1_vita_snd_tick_us, kh1_vita_snd_bufs, kh1_vita_snd_under, kh1_vita_snd_queued;
void kh1_vita_audio_init(void);
int kh1_snd_active(void);
extern u32 kh1_snd_ticks, kh1_snd_rpcs, kh1_snd_fifo_full, kh1_iop_insns, kh1_iop_interp;
extern int kh1_spu2_neon; /* spu2.c: config.txt sndneon= (2026-11-09) */
extern u32 kh1_snd_lock_us, kh1_snd_drain_us, kh1_snd_drain_insns; /* snd.c: the tick thread's time, split */
extern int kh1_iop_cb;     /* iop.c: config.txt iopcb= (2026-11-09) */
void kh1_iop_set_callbacks(int on);
static int iop_cb_ab;      /* config.txt iopcbab=1: iopcb 1 and 0 by turns, a 2 s window each (2026-11-09) */
static int snd_neon_ab;    /* config.txt sndneonab=1: sndneon= and 0 by turns, a 2 s window each (2026-11-09) */
static int snd_neon_b;     /* config.txt sndneonb=MASK: sndneonab's other mask (0 by default; 2026-11-11) */
extern int kh1_iop_mem_fast; /* iop.c: config.txt iopmem= (2026-11-11) */
static int iop_mem_ab;     /* config.txt iopmemab=1: iopmem 1 and 0 by turns, a 2 s window each (2026-11-11) */
extern int kh1_vita_snd_rec; /* audio.c: config.txt sndrec=1 (2026-11-11) */
u32 kh1_vita_snd_rec_flush(void);
int kh1_spu2_voices_on(void);
#include "platform/ovl.h"
#include "present.h"
const KH1TexCache *kh1_pipes_texcache_if(void);
#include "gsmem.h"
#include "gsregs.h"
#include "gsqueue.h"
#include "platform/gxmrec.h"
#include "vita.h"
#include "log_batch.h"
#include "log_async.h"
#ifndef KH1_BUILD_VERSION
#define KH1_BUILD_VERSION "unknown"
#endif
#include "dmawalk.h"
#include "platform/cmdbuf.h"
extern int kh1_nat_once; /* natdraw.c: config.txt recfast= (2026-11-01) */
#include "platform/vu1.h"
#include "platform/natdraw.h"
extern int kh1_natgumhome; /* #197 (host/port/natdraw.c) */
extern u32 kh1_natgumhome_n[4];
extern u32 kh1_cmd_natvb_state[4], kh1_cmd_natvb_gstate[4], kh1_cmd_natvb_gjoins, kh1_cmd_natvb_gnojoin[4]; /* (cmdbuf.c) */
#include "platform/natgrid.h"
#include "platform/costack.h"
#include "platform/view.h"
void kh1_null_hud_wide(s32 margin16); /* host/null/plat_null.c: the HUD anchors, full-screen stretch, scissor rule */
void kh1_null_image(int seg, unsigned long lo, u32 size); /* host/null/plat_null.c: the DMA walk's memory check */

/* newlib's heap and the main thread's stack: the game's coroutine stacks (0x40000 each, host/null
 * threads.c, host/port/tasks.c) and the model's buffers come from the heap; the 25 MiB memory map
 * (host/port/memmap.c) is .bss */
/* both are read by the SDK by name (vita-elf-create's process parameters, newlib's sbrk), never by our
 * code: `used` keeps LTO from dropping them (without it the main thread got the default 256 KiB stack
 * and the app stopped at launch, 2026-10-30) */
/* session 137v: 4 MiB for the main thread's own frames, the rest the coroutines' stacks (platform/costack.h:
 * the kernel refuses a system call made on a stack outside the thread's).  Dive to the Heart makes two
 * (0x40000 each); a 52 MiB stack stopped the app at its start on hardware (C1-2681-7, no log).
 * 2026-11-04: 16 MiB (was 8): every thread and task slot keeps a 0x40000 stack, and by gb.x (the Gummi
 * editor) the route from a save had taken 17 (2 threads, wm.x's 10 task contexts, gb.x's 5), past the
 * 4 MiB pool; the next was malloc'd and the kernel stopped the app on hardware ~700 frames into gb.x
 * (stop reason 0x10006, Vita3K ran on).  12 MiB holds 48.  2026-11-09: a Gummi flight runs ~140 task.c tasks
 * at once, so task.c's small slots now take 16 KiB each and sa_task contexts give theirs back (host/port/tasks.c) */
#define MAIN_OWN (4 * 1024 * 1024)
VPK_PROCESS_PARAMS(160 * 1024 * 1024, 16 * 1024 * 1024); /* newlib's heap, the main thread's stack */
static u32 costack_bytes;

const char kh1_vita_dir[] = "ux0:data/kh1";

void func_00100558(int argc, char **argv);
int func_00109558(int state);
int kh1_cd_image_open(const char *path);
extern unsigned char D_002A6890[]; /* brightfade.c's frame copy (renderer-spec 5.4 "Session 93") */

/* what host/null/ and host/port/ expect from the runner (host/null/main.c on the host) */
int kh1_host_stop_at_cdread = 0;
int kh1_host_trace = 1;
unsigned int kh1_host_cd_reads, kh1_host_cd_sectors;
static unsigned long frames, max_frames;
volatile u32 kh1_vita_game_frame; /* 0.0.23: frames for vitagl.c (fdump=, the pass rates) */
static volatile u32 kh1_vita_us_wait; /* session 135: microseconds in the vblank wait (the watchdog's) */
extern volatile u32 kh1_vita_us_present; /* display.c */
static int title_state = 2;
extern const char *kh1_vita_pad_script; /* host/null/pad.c */
static int use_gpu = 1; /* session 136: config.txt's gpu= */
static int gpu_on;      /* the GPU renderer runs (gxm.c) */
static int use_gsq = 1; /* session 141: config.txt's gsq= */
static int use_gpuq = 1; /* session 142: config.txt's gpuq= */
static int late_wait;    /* session 145: config.txt's latewait= */
static unsigned long hold_at[8]; /* 0.0.972: config.txt's hold= */
static unsigned hold_n, hold_i;
#define CATCH_UP 4 /* session 149: the vblanks late frames may still make up (kh1_host_vblank) */
/* 2026-11-14: config.txt's gametime=, gametimecap=, vbpat= (kh1_host_vblank); the watchdog's line: hooks, the vblanks
 * given, the vblanks dropped over the cap, the most given to one hook */
static int game_time = 1, game_time_cap = 5;
/* 2026-11-15: config.txt's scenetime= and scenelog= (host/ovr/scenetime.c, host/port/sceneskip.c): the script VM in
 * passes of the room's own step while an event runs; the vblanks given and dropped are its clock */
extern int kh1_scene_time, kh1_scene_log;
extern volatile u32 kh1_scene_vblanks, kh1_scene_lost;
extern u32 kh1_scene_stat[6];
static u8 vb_pat[16];
static unsigned long vb_pat_from; /* config.txt's vbpatfrom=: the pattern from this frame on */
static u32 vb_pat_n, vb_pat_i;
static volatile u32 gt_hooks, gt_given, gt_dropped, gt_most;
/* 2026-11-16 (docs/game-time.md "The First District's 0.7 with the count on"): of gt_dropped, the vblanks dropped
 * within 120 game frames of a disc read, before or after it (a load's stalls, which the clock drops by design), so the
 * watchdog's line tells a load from slowdown in play */
static volatile u32 gt_dropped_load;
extern volatile s32 D_004D90F4; /* display.c: the vblanks the handler counted since the last step's end */
extern s32 D_002BBE0C;          /* the vblanks a step waits for, less one (1 in a 30 pictures/s room) */
extern s32 D_00495260;          /* util/thread.c: the worker thread's semaphore */
extern volatile s32 D_00495258; /* the main loop's frame semaphore */
int PlatSignalSema(int id);
void kh1_null_threads_run(int sema); /* host/null/threads.c */
static int use_recq = 1; /* session 146: config.txt's recq= */
/* 2026-11-09 (docs/native-plan.md "Item B"): config.txt's recthread=1 (0.0.58: 0, the default) runs the recording queue on a thread
 * of its own, on core reccore= (3, the default: the fourth core's SCE_KERNEL_CPU_MASK_SYSTEM, below the sound threads'
 * and the log's priorities), the GPU frame's thread on the third core left the submits; 0 the recording and the
 * submits on the third core in series, as before */
static int use_recthread = 0, rec_core = 3;
extern int kh1_pipes_rq_frame, kh1_pipes_gxm_count; /* 2026-10-31: config.txt's recframe= (host/null/pipes.c) */
static int use_gsstrip = 1; /* session 151: config.txt's gsstrip= */
/* 2026-11-11 (docs/native-plan.md "Stage 7: the GS worker retired"): config.txt's gsworker=0 runs the GS queue's ops (the
 * GIF decode, the register file, GS memory, the texture lookups) on the GPU frame's thread, in the recording's order:
 * no GS worker thread, no recording queue (its ops run where they are put), no frame copies (the frame's submit reads
 * the live model on the same thread).  2026-11-12 ("Stage 7: the GS ops on the game thread"): gsworker=2 runs them on
 * the thread that puts them (the game thread), at each publish (gsqueue.h kh1_gsq_start_inline): no worker, no syncs;
 * the recording and the submit stay on the GPU frame's thread as with the worker.  Either way the second core is then
 * free: the sound's tick and mix threads go there unless sndcore= says otherwise.  1 keeps the worker on the second
 * core, as before (the default: both others lose, the section's Vita A/B) */
static int use_gsworker = 1;
static int use_native = 1;  /* Use the native GPU transforms unless renderer=gs is requested. */
static int log_batch = 1;   /* Batch only the watchdog; errors from other threads stay immediate. */
static int profile_cpu, profile_gpu, profile_manual, profile_scopes, profile_flows;
static unsigned profile_first_frame = 600;
static int log_async = 1;   /* 0.0.45 (log_async.c): every log write from a thread of its own on core 3 */
extern int kh1_dma_native, kh1_vita_gxm_native_ok, kh1_vita_gxm_skin_ok, kh1_vita_gxm_lit_ok, kh1_vita_gxm_map_ok,
    kh1_vita_gxm_sk5_ok;
extern u32 kh1_vita_natvb_mb, kh1_vita_natvb_draws; /* gxm.c (natdraw.h natvb) */
extern u32 kh1_vita_natjc_mb; /* 0.0.55: vitagl.c (cmdbuf.c natjc) */
extern int kh1_cmd_jclook;    /* 2026-11-16: cmdbuf.c, natjc's lookups timed (jclook=1) */
static int kh1_vita_frameparts; /* #182: the frame op's rest by part (frameparts=1) */
extern int kh1_vita_picgaps;  /* 2026-11-16: display.c, the gaps between pictures counted (picgaps=1) */
extern u32 kh1_pipes_nat_cull, kh1_pipes_nat_draws, kh1_pipes_nat_tris;
extern int kh1_pipes_nat_span; /* pipes.c: config.txt natspan= (2026-11-01) */
extern int kh1_dma_natref, kh1_dma_natbulk; /* dmawalk.c: config.txt natref=, natbulk= (2026-11-01) */
extern int kh1_dma_natdirect;               /* dmawalk.c: config.txt natdirect= (2026-11-02) */
extern u32 kh1_dma_nat_direct_n, kh1_dma_nat_mixed_n, kh1_pipes_nat_dir_ends, kh1_pipes_nat_wholes;
extern u32 kh1_dma_img_n, kh1_dma_img_qw, kh1_dma_img_same, kh1_dma_img_us, kh1_dma_blk_n, kh1_dma_blk_qw; /* dmawalk.c */
static int wide = 1;      /* config.txt's wide= (0 4:3 pillarboxed, 1 the 16:9 hor+ view, 2 4:3 stretched) */
static int strip_always;  /* config.txt's strip= */
/* session 136: where a GPU frame's CPU time goes (the watchdog's): recording the kicks, the frame's
 * commands (gxm.c's submit included), the present, and the slowest frame (vblank to vblank, its wait left
 * out) of each 2 s */
static volatile u32 us_record, us_frame, us_draw, us_worst;
/* the log (the kit's vpk_log: one sceIoWrite a line, stdout / stderr pointed at it; its vpk_log_stdio.c is linked,
 * so the game's and host/null's printf / puts land there too) */
#define vlog kh1_vita_log
void kh1_vita_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    if (!log_batch || !kh1_log_batch_vwrite(sceKernelGetThreadId(), fmt, ap)) vpk_logv(fmt, ap);
    va_end(ap);
}

/* Issue 201: gcc turns printf("\n") and a one-character printf ("-", "\n") into putchar, which the kit's
 * vpk_log_stdio.c does not replace, and newlib's never reached the log: the lines host/null and host/ovr end that
 * way (the pad trace's "kh1-host: pad F BUTTONS", host/null's sound and pipes lists) ran into the next line.  This
 * one writes the character to the log as printf does. */
#undef putchar
int putchar(int c) {
    char ch = (char)c;
    vpk_log_write(&ch, 1);
    return (unsigned char)c;
}

unsigned long kh1_host_frame(void) { return frames; }
static u32 vita_us(void) { return (u32)sceKernelGetProcessTimeWide(); }

extern int kh1_counts_on; /* host/null/counts.c */
void kh1_counts_sample(void);
extern int kh1_vita_perfcount; /* issue 168: config.txt perfcount= (perfcount.c) */
void kh1_vita_perfcount_start(void);
void kh1_vita_perfcount_frame(unsigned long frame);
void kh1_vita_perfcount_flush(void);
int kh1_vita_perfcount_gs_put(void);                   /* #310: the GS worker's counters by the frame that put them */
void kh1_vita_perfcount_gs_mark(unsigned long frame);
void kh1_vita_perfcount_natobj_window(void);
void kh1_null_iop_frame(void);
/* host/null/pipes.c: the command recorder (session 136: the GPU renderer's input) */
void kh1_pipes_start(void);
void kh1_pipes_frame(void);
void kh1_pipes_prim(u32 prim, const KH1GsVert *v, u32 n, u32 state);
void kh1_pipes_strip(u32 prim, const u32 *d, u32 n, u32 nq);
static void timed_prim(u32 prim, const KH1GsVert *v, u32 n, u32 state) {
    SceUInt64 t0 = sceKernelGetProcessTimeWide();
    kh1_pipes_prim(prim, v, n, state);
    us_record += (u32)(sceKernelGetProcessTimeWide() - t0);
}
extern void (*kh1_pipes_frame_hook)(const KH1CmdRec *r);
void kh1_vita_gxm_frame(const KH1CmdRec *r);
extern void *kh1_vsync_cb; /* sceGsSyncVCallback's handler (host/port/sdk_host.c) */

/* the recorder's hook: the frame's commands (gxm.c), the display target latched when the frame copy made it
 * whole, shown.  Session 142: with gpuq on, on the third core from the frame's copy (host/null/pipes.c), the
 * frame copy's flag passed along with it (kh1_pipes_job_arg) */
extern u32 kh1_pipes_frame_arg, kh1_pipes_job_arg;
extern int kh1_pipes_snap;
extern void (*kh1_pipes_gpu_wait)(void);
extern void (*kh1_pipes_gpu_put)(KH1GsqFn fn, const u32 *args, u32 nargs);
static u32 wp_fput, wp_fsub; /* waitprof: the frame ops put (the game's) and submitted (the GPU thread's) */
static void vita_frame(const KH1CmdRec *r) {
    SceUInt64 t0 = sceKernelGetProcessTimeWide(), t1;
    u32 wn = ++wp_fsub | (kh1_pipes_job_arg ? 1u << 31 : 0);
    kh1_vita_gxm_frame(r);
    /* only a whole picture is shown: the display target as the frame copy left it (the software
     * present's rule); between copies the game may be part-way through the next one */
    if (kh1_pipes_job_arg) {
        kh1_vita_gxm_latch();
        kh1_vita_pictures++; /* the FPS counter's (menu.c) */
    }
    t1 = sceKernelGetProcessTimeWide();
    kh1_vita_draw();
    us_frame += (u32)(t1 - t0);
    us_draw += (u32)(sceKernelGetProcessTimeWide() - t1);
    if (kh1_wp_on) {
        extern volatile u32 kh1_vita_shown;
        kh1_wp_mark(-1, KH1_WP_M_SUBMIT, (u32)t0, (u32)t1, wn);
        kh1_wp_mark(-1, KH1_WP_M_PRESENT, (u32)t1, vita_us(), kh1_vita_shown);
    }
}

static void gpu_frame(int copied) {
    kh1_pipes_frame_arg = (u32)copied;
    kh1_pipes_frame();
}

/* session 141: with the GS side on its worker the frame's commands are its last op of the frame, so the game
 * goes on with the next frame while the worker builds, submits and shows this one.  Every GPU call is then the
 * worker's (gxm.c, vita2d).  Session 145: the vblank waits for the frame op before the last one, not the last:
 * the Dive draws every other frame, and waiting for the last op at the empty frame after a drawn one made the
 * game wait for the worker's whole frame, so the game's next frame and the worker never overlapped */
static void w_gpu_frame(const u32 *a, const u32 *d, u32 n) {
    static u32 run;
    u32 t0 = kh1_wp_on ? vita_us() : 0;
    run++;
    gpu_frame((int)a[0]);
    if (kh1_wp_on) kh1_wp_mark(-1, KH1_WP_M_WFRAME, t0, vita_us(), run | (a[0] ? 1u << 31 : 0));
}
/* #310 (perfcount.c): after the frame's op, the worker's work counters for the frame that put it */
static void w_pc_mark(const u32 *a, const u32 *d, u32 n) {
    (void)d;
    (void)n;
    kh1_vita_perfcount_gs_mark(a[0]);
}
static u32 frame_end[2]; /* the queue's position after the last frame's op [0] and the one before [1] */
/* the frame's op put on the GS queue, whose producer that is (the game thread, or the walker with dmaasync) */
static void put_frame(void) {
    u32 copied = (u32)kh1_vita_frame_copied();
    kh1_gsq_wait(frame_end[1]);
    kh1_gsq_put(w_gpu_frame, &copied, 1, 0, 0);
    if (!kh1_walkq_on && kh1_vita_perfcount_gs_put()) { /* #310: the frame's perfcount mark */
        u32 fr = (u32)frames;
        kh1_gsq_put(w_pc_mark, &fr, 1, 0, 0);
    }
    wp_fput++;
    if (kh1_wp_on) {
        u32 t = vita_us();
        kh1_wp_mark(-1, KH1_WP_M_FPUT, t, t, wp_fput | (copied ? 1u << 31 : 0));
    }
    frame_end[1] = frame_end[0];
    frame_end[0] = kh1_gsq_pos();
    kh1_gsq_flush();
}
/* 0.0.72 (native-plan.md "Playthrough status", the field menu's background): a GS store (gsimage.c) from a GPU
 * target's pages read GS memory, which the GPU's draws never write: the menu's shrunk field (capture.c func_0010a3e8,
 * 256 x 192 CT24 at 0x3600, loaded back every menu frame), the fade's frame (func_0010a058, 512 x 384 at 0x1A00) and
 * the menu gradient's two colours (menubg.c func_0020a8f0, the display) were stale bytes.  Such a store now ends the
 * frame's recording so far as a frame op that shows nothing, waits for the GS worker, the recording and the GPU
 * thread, and reads the target's pixels back (vitagl.c kh1_vita_gxm_store).  Only CT32 / CT24 stores whose first
 * page is a target's and whose width is its width: the lens flare's Z reads and the rest keep the model's bytes */
int kh1_vita_gxm_store(u32 ti, u32 psm, u32 x, u32 y, u32 w, u32 h, f32 vw, u32 gw, u8 *dst);
const KH1CmdRec *kh1_pipes_recorder(void);
static u32 store_n, store_us, store_pos, store_split;
static volatile int store_ok;
/* the read as a job on the GPU frame's thread, where the frame's GPU work runs (a: target | psm << 8 | the target's GS
 * width << 16, x | y << 16, w | h << 16, dst); wide screen: the target's view width is the recorder's (cmdbuf.c tsw, 0
 * none), synced before the job is put */
static void w_store(const u32 *a, const u32 *d, u32 n) {
    u32 ti = a[0] & 0xFF;
    f32 vw = ti < KH1_CMD_TARGETS ? kh1_pipes_recorder()->tsw[ti] : 0.0f;
    (void)d;
    (void)n;
    store_ok = kh1_vita_gxm_store(ti, a[0] >> 8 & 0xFF, a[1] & 0xFFFF, a[1] >> 16, a[2] & 0xFFFF, a[2] >> 16, vw,
                                  a[0] >> 16, (u8 *)(unsigned long)a[3]);
}
/* 2026-11-12 (shaderstat=1): vitagl.c's lines into the log */
static void shaderstat_out(const char *line) { vlog("%s", line); }
static void gs_store(u32 psm, u32 sbp, u32 sbw, u32 sx, u32 sy, u32 w, u32 h, void *dst) {
    const KH1CmdRec *r;
    u32 i, zero = 0, page = sbp >> 5, t0, a[4];
    if ((psm != KH1_PSMCT32 && psm != KH1_PSMCT24) || (sbp & 31) || !sbw ||
        kh1_target_id(page, sbw, KH1_PSMCT24) == KH1_RT_OTHER)
        return;
    t0 = vita_us();
    /* nothing put on the GS queue since the last such store (menubg.c's second pixel): the frame op is not needed */
    if (!store_split || !kh1_gsq_on || kh1_gsq_pos() != store_pos) {
        if (kh1_gsq_on) {
            kh1_gsq_put(w_gpu_frame, &zero, 1, 0, 0); /* the frame so far, shown by no picture */
            wp_fput++;
            kh1_gsq_sync();
            store_pos = kh1_gsq_pos();
        } else {
            gpu_frame(0);
        }
        store_split = 1;
        if (kh1_recq_on) kh1_recq_sync();
    }
    if (kh1_gpuq_on) kh1_gpuq_wait();
    r = kh1_pipes_recorder();
    for (i = 0; i < r->ntgt; i++)
        if ((r->tgt[i] >> 8 & 0xFFF) == page && (r->tgt[i] >> 20 & 63) == sbw) break;
    if (i == r->ntgt) return;
    a[0] = i | psm << 8 | sbw * 64 << 16; /* (the GS width: wide screen, vitagl.c) */
    a[1] = sx | sy << 16;
    a[2] = w | h << 16;
    a[3] = (u32)(unsigned long)dst;
    store_ok = 0;
    if (kh1_gpuq_on) {
        kh1_gpuq_put(w_store, a, 4);
        kh1_gpuq_wait();
    } else {
        w_store(a, 0, 0);
    }
    if (!store_ok) return;
    store_us = vita_us() - t0;
    if (store_n++ < 32) {
        /* 2026-11-16 (vitagl.c gsstore=): the GPU's finish and the read inside the whole; gsstorechk=1's stores
         * checked against the old loop and those that differed */
        extern volatile u32 kh1_vita_store_us[3], kh1_vita_store_fast, kh1_vita_store_chk, kh1_vita_store_bad;
        extern volatile u32 kh1_vita_store_split[4];
        extern int kh1_vita_gsstore, kh1_vita_gsstoredma, kh1_vita_gsstoresplit;
        /* 2026-11-18 (#140, gsstoresplit=1): the read's copy out of the target and its averaging, apart */
        char split[48] = "";
        if (kh1_vita_gsstoresplit)
            snprintf(split, sizeof split, "; copy %u, average %u", (unsigned)kh1_vita_store_split[0],
                     (unsigned)kh1_vita_store_split[1]);
        vlog("kh1-vita: GS store %u x %u at (%u, %u) of bp %04x psm %u read from GPU target %u: %u us (GPU finish %u, "
             "read %u, gsstore=%d, %u fast; checked %u, %u differ, %u us; gsstoredma=%d, %u blocks, %u by the CPU%s)\n",
             w, h, sx, sy, sbp, psm, i, store_us, kh1_vita_store_us[0], kh1_vita_store_us[1], kh1_vita_gsstore,
             kh1_vita_store_fast, kh1_vita_store_chk, kh1_vita_store_bad, kh1_vita_store_us[2], kh1_vita_gsstoredma,
             kh1_vita_store_split[2], kh1_vita_store_split[3], split);
    }
}
static void j_frame(const u32 *a, const u32 *d, u32 n) {
    (void)a;
    (void)d;
    (void)n;
    put_frame();
}
/* 0.0.19 (dmaasync=, gsqueue.h kh1_walkq): 2, the default, the walker may still walk a frame's sends while the game
 * thread runs the next one (the vblank waits for the frame before: the model's packet lists are double-buffered,
 * mdlgs.nostrict.c D_00351BD0); 1, the vblank waits for the frame's own (the overlap only inside a frame); 0, the
 * sends walked on the game thread as before.  dmacore=: the walker's core (3, the default, the fourth's with
 * CapUnlocker, the sound then on the first unless sndcore= says otherwise) */
extern int kh1_vita_unidedup; /* vitagl.c, 0.0.22 */
/* config.txt's shaderlog=1: timing of the shader cache and compiles (gxm.c and vitagl.c read it) */
int kh1_vita_shaderlog;
int kh1_vita_dmaasync = 0, kh1_vita_dmacore = 3; /* 0.0.20: 0 by default (the 0.0.19 log below) */
extern int kh1_vita_snd_core_set; /* audio.c: config.txt had a sndcore= line */
#define snd_core_set kh1_vita_snd_core_set
static u32 walk_frame_end;

static volatile int awake_paused; /* awake= (below): the mod menu open, the console may sleep there */
/* the mod menu, the game paused: the GS worker, the recorder and the GPU frame's thread finish their queues
 * first, so the menu's options may change the GS side's parameters and the menu draws the last picture itself */
static void menu_pause(void) {
    kh1_walk_sync(KH1_WALK_SYNC_GS);
    if (gpu_on && kh1_gsq_on) kh1_gsq_sync();
    if (kh1_recq_on) kh1_recq_sync();
    if (kh1_gpuq_on) kh1_gpuq_wait();
    awake_paused = 1; /* awake=: the console may dim and sleep on the menu */
    kh1_vita_menu_run(kh1_vita_draw);
    awake_paused = 0;
}

/* 2026-11-05: the process's end.  sceKernelExitProcess with the GPU frame's thread still in SceGxm (a frame's
 * present: frames= stops at the vblank while the worker and the GPU thread finish the frame before) took a data
 * abort there (SceGxm seg1 +0x93f0) and left a ux0:data/psp2core dump after every frames= run.  So the queues are
 * finished first, as for the menu, then the GPU's work and the display queue; the threads are left asleep on their
 * semaphores, where the process's end takes them safely */
void kh1_vita_quit(int code) {
    kh1_log_async_sync(); /* 0.0.45: the log's queued lines written */
    kh1_walk_sync(KH1_WALK_SYNC_GS);
    if (kh1_gsq_on) kh1_gsq_sync();
    if (kh1_recq_on) kh1_recq_sync();
    if (kh1_gpuq_on) kh1_gpuq_wait();
    kh1_vita_display_finish();
    if (code >= 0) sceKernelExitProcess(code);
}

/* config.txt's padlog=LO-HI (2026-11-03): why the command menu's 4th slot shows what it does.  Every 16th frame from
 * LO to HI: how many pad reads the game made since the last line and its decoded pad (padread.nostrict.c's
 * D_002C5BB0: held, pressed, repeat); the player's position, facing and the object it stands on; each command
 * object (its info's type at 0x5f nonzero: a save point is kind 1, range 50) with cmdmenu func_0012cd10's range test
 * against the player (-1 out of range); and the top list's ids (the 4th: 0x36 Save, 0 "?") with its masks. */
static unsigned long padlog_lo, padlog_hi;
static unsigned long loadprof_lo, loadprof_hi; /* 2026-11-15: config loadprof=LO-HI */
extern volatile u32 kh1_vita_pad_reads; /* pad.c */
extern u32 D_002C5BB0[];
extern u8 *D_002E26A0[];
extern u8 D_002E2FD8[];
void *func_001230a0(void *); /* actor.c: the next object */
s32 func_0012cd10(void *, void *);
static void padlog(void) {
    u8 *pl = D_002E26A0[0], *it = 0;
    vlog("kh1-vita: padlog %lu: %u reads, held %08x pressed %08x repeat %08x; top ids %02x %02x %02x %02x masks %08x\n",
         frames, kh1_vita_pad_reads, D_002C5BB0[1], D_002C5BB0[2], D_002C5BB0[4], D_002E2FD8[0x14], D_002E2FD8[0x15],
         D_002E2FD8[0x16], D_002E2FD8[0x17], *(u32 *)(D_002E2FD8 + 4));
    kh1_vita_pad_reads = 0;
    if (!pl) return;
    {
        const f32 *p = (const f32 *)(pl + 0x10), *d = (const f32 *)(pl + 0x30);
        vlog("kh1-vita: padlog %lu: player at %.1f %.1f %.1f facing %.3f %.3f %.3f, on %08x\n", frames, p[0], p[1], p[2],
             d[0], d[1], d[2], *(u32 *)(pl + 0x98));
    }
    while ((it = func_001230a0(it)) != 0) {
        const u8 *in = *(u8 **)(it + 0x130);
        const f32 *q = (const f32 *)(it + 0x10);
        if (!in || !in[0x5f] || it == pl) continue;
        vlog("kh1-vita: padlog %lu:   object %08x type %d kind %d range %.1f at %.1f %.1f %.1f: test %d\n", frames,
             (u32)(size_t)it, in[0x5f], in[0x5e], *(const f32 *)(in + 0x44), q[0], q[1], q[2], func_0012cd10(it, pl));
    }
}

/* 2026-11-13 (docs/native-plan.md "Traverse Town's waits"): config.txt's waitprof=1, the threads' waits a window
 * (gsqueue.h kh1_wp_*; off by default), and wptl=F1,F2,...: with it, the timeline captured from each of those frames
 * (up to 8; 4,096 events or 2.5 s each), printed as `wptl` lines over the next windows (tools/vita/waitprof.py) */
typedef char wp_ids_check[KH1_WP_VGL == 11 && KH1_WP_SWAP == 12 ? 1 : -1]; /* vgl_ui.c names them by number */
static unsigned long wptl_at[8];
static u32 wptl_n, wptl_i;
static void waitprof_lines(void) {
    static const char *const tn[KH1_WP_THREADS] = { "game", "gs worker", "gpu", "other" };
    static u32 dump_i;
    char line[900];
    int t, r, len;
    for (t = 0; t < KH1_WP_THREADS; t++) {
        u32 us[KH1_WP_REASONS], as[KH1_WP_REASONS], n[KH1_WP_REASONS], all = 0;
        kh1_wp_take(t, us, as, n);
        len = snprintf(line, sizeof line, "kh1-vita: waitprof %s:", tn[t]);
        for (r = 0; r < KH1_WP_REASONS; r++)
            if (n[r] && len < (int)sizeof line - 100) {
                len += snprintf(line + len, sizeof line - len, " %s %u ms (%u asleep, %u);", kh1_wp_names[r], us[r] / 1000,
                                as[r] / 1000, n[r]);
                all += as[r];
            }
        vlog("%s asleep in all %u ms\n", line, all / 1000);
    }
    for (r = KH1_WP_GSQ; r <= KH1_WP_RECQ; r++) {
        u32 site[8], us[8], n[8];
        int k = kh1_wp_sites_take(r, site, us, n, 8), i;
        len = snprintf(line, sizeof line, "kh1-vita: waitprof callers of the %s's waits (1: a put, the ring full):", kh1_wp_names[r]);
        for (i = 0; i < k; i++) len += snprintf(line + len, sizeof line - len, " %08x %u ms (%u);", site[i], us[i] / 1000, n[i]);
        vlog("%s\n", line);
    }
    kh1_wp_tl_stop_after(2500000);
    if (kh1_wp_tl_state() == 2) { /* a capture: 600 events a window (the log's ring is 256 KiB) */
        u32 t0, dur, th, kind, arg, n = kh1_wp_tl_get(~0u, &t0, &dur, &th, &kind, &arg), i;
        if (!dump_i) vlog("kh1-vita: wptl begin %u events (us from the capture's start, thread, kind, us, arg)\n", n);
        for (i = 0; i < 600 && dump_i < n; i++, dump_i++) {
            kh1_wp_tl_get(dump_i, &t0, &dur, &th, &kind, &arg);
            vlog("kh1-vita: wptl %u %u %u %u %x\n", t0, th, kind, dur, arg);
        }
        if (dump_i >= n) {
            vlog("kh1-vita: wptl end\n");
            dump_i = 0;
            kh1_wp_tl_done();
        }
    }
}

/* 2026-11-15 (docs/di-slow-stretch.md): loadprof=LO-HI, one line a game frame: where the game thread's time since
 * the frame before went, and the GPU thread's submit over the same time.  Counters the watchdog's lines read too,
 * nothing new is timed. */
static void loadprof_line(void) {
    extern u32 kh1_dma_walk_us, kh1_cd_us, kh1_cd_io_calls;
    extern volatile u32 kh1_vita_shown, kh1_vita_us_gpu, kh1_vita_us_finish;
    static u32 p[10], have;
    u32 c[10], i;
    c[0] = vita_us();
    c[1] = kh1_vita_us_wait;
    c[2] = kh1_gsq_us_wait;
    c[3] = kh1_dma_walk_us;
    c[4] = kh1_cd_us;
    c[5] = kh1_host_cd_reads;
    c[6] = kh1_host_cd_sectors;
    c[7] = kh1_vita_shown;
    c[8] = kh1_vita_us_gpu;
    c[9] = kh1_vita_us_finish;
    if (have)
        vlog("kh1-vita: loadprof frame %lu: %u us (vblank wait %u, GS worker wait %u, walks %u, disc %u in %u reads of "
             "%u sectors), %u shown; gpu submit %u us (%u waiting for the GPU)\n", frames, c[0] - p[0], c[1] - p[1],
             c[2] - p[2], c[3] - p[3], c[4] - p[4], c[5] - p[5], c[6] - p[6], c[7] - p[7], c[8] - p[8], c[9] - p[9]);
    for (i = 0; i < 10; i++) p[i] = c[i];
    have = 1;
}

/* one vblank given to the game: the frame count, the per-frame lines, the null IOP's frame and the game's handler */
static void vblank_tick(void) {
    frames++;
    kh1_scene_vblanks++;
    kh1_vita_game_frame = (u32)frames;
    kh1_profile_cpu_tick(0);
    if (kh1_wp_on) {
        u32 t = vita_us();
        if (wptl_i < wptl_n && frames >= wptl_at[wptl_i] && !kh1_wp_tl_state()) {
            kh1_wp_tl_start();
            wptl_i++;
        }
        kh1_wp_mark(KH1_WP_GAME, KH1_WP_M_VBL, t, t, (u32)frames);
    }
    if (frames % 60 == 0) vlog("kh1-vita: frame %lu, %u disc reads\n", frames, kh1_host_cd_reads);
    if (loadprof_lo && frames >= loadprof_lo && frames <= loadprof_hi) loadprof_line();
    if (padlog_lo && frames >= padlog_lo && frames <= padlog_hi && (frames & 15) == 0) padlog();
    kh1_counts_sample();
    kh1_vita_perfcount_frame(frames); /* issue 168: the frame's work counters (perfcount.c) */
    kh1_null_iop_frame();
    if (kh1_vsync_cb) ((int (*)(int))kh1_vsync_cb)(2);
}

/* 2026-11-14 (docs/native-plan.md "Game speed when pictures are late"): is the clock's count on?  Not while a pad
 * script plays unless gametime=2: a script's lines are timed in the steps of the run that wrote it */
static int game_time_on(void) { return game_time >= 2 || (game_time == 1 && !kh1_vita_pad_script); }
extern int kh1_pad_step_lines; /* host/null/pad.c: a script's lines one a step after a hook of several vblanks */

/* one frame: the game's vblank handler, paced by the Vita's own vblank.  2026-11-14: the handler runs once for
 * every vblank the hook stands for.  On the PS2 it is the vblank interrupt: it counts the vblanks of a step
 * (D_004D90F4), and the step's end (display.c func_001104e0) scales the next step by the count, so the game keeps its
 * speed when a step is late.  Here it ran once a hook, so a late step was always one vblank of game time (two in a
 * 30 pictures/s room, by waiting twice) and the game slowed down with the picture rate.  Between two vblanks of one
 * hook the worker thread runs as it would have at the main thread's next wait (the disc loader's callbacks, once a
 * vblank), so n vblanks in one hook are the game n hooks made, less the returns to the wait loop */
void kh1_host_vblank(void) {
    static int in_vblank;
    static SceUInt64 woke; /* the end of the last vblank wait */
    static int vcount;     /* the Vita's vblank the frames have used up to */
    static u32 reads;              /* 2026-11-16: the disc reads at the last hook */
    static unsigned long read_at;  /* the frame (plus one) of the last hook that saw a new disc read */
    static struct { unsigned long at; u32 n; } before[16]; /* 2026-11-17: drops outside a load, in case a read follows */
    static u32 before_i;
    int n = 1, timed = !vb_pat_n && game_time_on(), i, load;
    if (in_vblank) return;
    in_vblank = 1;
    /* a load: a disc read in the 120 game frames before or after.  A load's stalls are mostly the steps after its reads
     * (the data set up, first use), not the steps the reads are in: a Vita3K load into Traverse Town dropped 27 vblanks
     * with no read in the same step.  And some come before the reads: on the Vita a 21-vblank stall 10 frames before a
     * group of reads in the First District, 18 before the load into it.  Those are counted when the read comes, so a
     * watchdog window's "in a load" can hold drops from the window before (at most 120 frames back) */
    if (kh1_host_cd_reads != reads) {
        reads = kh1_host_cd_reads;
        read_at = frames + 1;
        for (i = 0; i < 16; i++)
            if (before[i].n && frames - before[i].at <= 120) {
                gt_dropped_load += before[i].n;
                before[i].n = 0;
            }
    }
    load = read_at && frames + 1 - read_at <= 120;
    kh1_pad_step_lines = vb_pat_n || (timed && kh1_vita_pad_script);
    if (vb_pat_n && frames < vb_pat_from) /* vbpatfrom=N: in time (a hook is a vblank, waited for) until frame N */
        ;
    else if (vb_pat_n) { /* the test pattern: a step's first hook */
        if (D_004D90F4 == 0) {
            n = vb_pat[vb_pat_i++ % vb_pat_n];
            if (n == 0) n = D_002BBE0C + 1;
        }
    } else if (timed && woke) {
        /* the vblanks begun since the last one given: all of them now, up to the cap (the rest of a load's stall
         * is dropped, as before); none begun (the step was in time): the next one, waited for below */
        int d = (short)(sceDisplayGetVcount() - vcount);
        if (d >= 1) {
            n = d > game_time_cap ? game_time_cap : d;
            gt_dropped += (u32)(d - n);
            if (load)
                gt_dropped_load += (u32)(d - n);
            else if (d > n) {
                before[before_i % 16].at = frames;
                before[before_i++ % 16].n = (u32)(d - n);
            }
            kh1_scene_lost += (u32)(d - n); /* (scenetime=1 gives them to an event's script while a voice plays) */
            vcount += d;
        } else
            vcount++;
    }
    if (n < 1) n = 1;
    gt_hooks++;
    gt_given += (u32)n;
    if ((u32)n > gt_most) gt_most = (u32)n;
    vblank_tick();
    for (i = 1; i < n; i++) {
        PlatSignalSema(D_00495260);
        kh1_null_threads_run(D_00495258);
        vblank_tick();
    }
    if (gpu_on && kh1_gsq_on && kh1_walkq_on) { /* 0.0.19: the frame's op after its sends' walks, on the walker */
        u32 t0 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
        kh1_walkq_wait(walk_frame_end); /* the frame before walked: the game may now reuse its buffers */
        if (kh1_vu1_clock) kh1_walk_sync_us[KH1_WALK_SYNC_FRAME] += kh1_vu1_clock() - t0;
        kh1_walk_sync_n[KH1_WALK_SYNC_FRAME]++;
        kh1_walkq_put(j_frame, 0, 0, 0, 0);
        walk_frame_end = kh1_walkq_pos();
        if (kh1_vita_dmaasync == 1) kh1_walk_sync(KH1_WALK_SYNC_FRAME);
    } else if (gpu_on && kh1_gsq_on) /* session 141: on the worker after the frame's sends */
        put_frame();
    else if (gpu_on) /* session 136: the frame's GS draws on the GPU */
        gpu_frame(kh1_vita_frame_copied());
    kh1_vita_status(frames, kh1_host_cd_reads);
    if (kh1_vita_menu_poll()) { /* the mod menu (menu.c): the game waits here until it is closed */
        menu_pause();
        woke = 0; /* the paused time is not made up */
    }
    {
        /* session 145: a frame that ends after the next vblank has begun goes on at once.  Session 149: and so do
         * the frames after it until they have caught up with the vblanks they fell behind (at most CATCH_UP of
         * them): the game's frame is one vblank of its time, so a frame that took four vblanks owes three.  Before,
         * one frame a vblank at most: in the Dive a drawn frame takes ~4 vblanks and the empty frame after it then
         * waited for the next one, ~330 ms per 2 s the game stood still (3d-zp's log) */
        SceUInt64 t0 = sceKernelGetProcessTimeWide();
        int vc = sceDisplayGetVcount();
        if (woke && (u32)(t0 - woke) > us_worst) us_worst = (u32)(t0 - woke);
        if (timed) {
            /* 2026-11-14 (gametime=): the vblank this hook gave has not begun (the step was in time), or nothing is
             * counted yet (the first hook, after the mod menu): wait for it; a late step goes on at once, and the
             * vblanks it took are the next hook's.  latewait=1 still always waits (that vblank is counted too) */
            if (late_wait || !woke || (short)(vc - vcount) < 0) {
                int reset = !woke || (short)(vc - vcount) < 0;
                sceDisplayWaitVblankStart();
                if (reset) vcount = sceDisplayGetVcount();
            }
        } else if (late_wait || !woke || vc - vcount <= 0) {
            sceDisplayWaitVblankStart();
            vcount = sceDisplayGetVcount();
        } else if (vc - ++vcount > CATCH_UP) /* the rest of a long stall (a load) is not made up */
            vcount = vc - CATCH_UP;
        woke = sceKernelGetProcessTimeWide();
        kh1_vita_us_wait += (u32)(woke - t0);
        if (kh1_wp_on && (u32)(woke - t0) > 100) /* (a frame that goes on at once: no wait) */
            kh1_wp_wait(KH1_WP_GAME, KH1_WP_VBLANK, 0, (u32)t0, (u32)woke, (u32)(woke - t0));
    }
    in_vblank = 0;
    if (hold_n && hold_i < hold_n && frames >= hold_at[hold_i]) { /* 0.0.972 (config hold=): a still picture to capture */
        vlog("kh1-vita: hold at frame %lu (%u of %u)\n", frames, hold_i + 1, hold_n);
        fflush(stdout);
        hold_i++;
        sceKernelDelayThread(8 * 1000 * 1000);
    }
    { extern void kh1_fnprof_frame(u32 f); kh1_fnprof_frame((u32)frames); } /* 2026-11-22: fnprof's sections by room */
    if (max_frames && frames >= max_frames) {
        { extern void kh1_fnprof_dump(void); kh1_fnprof_dump(); } /* stage 9: the opt-in function profile */
        if (gpu_on && kh1_gsq_on && !kh1_walkq_on) kh1_gsq_sync(); /* #310: the last frames' perfcount marks */
        kh1_vita_perfcount_flush(); /* issue 168: the work counters' last window, before the stop line */
        vlog("kh1-vita: %lu frames: stop\n", frames);
        fflush(stdout);
        kh1_vita_quit(0);
    }
}

/* The overlay entry D_00F20000: the game loads an overlay's MIPS code into the overlay area and
 * calls its first byte.  No overlay is decompiled yet (vita-port-plan 5.2), so tools/vita/build.py
 * compiles the files that call it with -DD_00F20000=kh1_ovl_entry and this answers 0, as the host's
 * KH1_HOST_OVL=stub does.  At the title's first call (0, 0) it asks for config.txt's game state
 * (func_00109558, the request roomload.c and gameover.c make): 2 starts a new game. */
static unsigned long ovl_calls;
int kh1_ovl_entry(int cmd, int arg) {
    int ret;
    if (PlatOvlCall(cmd, arg, &ret)) { /* session 132: a native overlay (dktitle.x, host/port/ovl.c) */
        static unsigned shown;
        if (shown++ < 16) /* session 137v: whether the title's entry runs on the Vita */
            vlog("kh1-vita: frame %lu: %s entry (%d, %d) returned %d\n", frames, PlatOvlCurrent(), cmd, arg, ret);
        return ret;
    }
    ovl_calls++;
    vlog("kh1-vita: frame %lu: overlay entry D_00F20000(%d, %d) answered 0 (no overlay is decompiled)\n", frames,
           cmd, arg);
    if (title_state >= 0 && cmd == 0) {
        vlog("kh1-vita: title: func_00109558(%d)\n", title_state);
        func_00109558(title_state);
        title_state = -1;
    }
    return 0;
}

/* a second thread: every 2 s of wall time, where the game is (a black screen with no status strip
 * means no vblank: this says whether DMA sends still move) */
int kh1_null_threads_state(char *buf, int n);
extern u32 kh1_dma_walk_us; /* host/null/dmawalk.c */
extern u32 kh1_gs_load_us, kh1_gs_loads, kh1_gs_loads_same, kh1_gs_load_bytes; /* host/null/gsimage.c */
extern u8 D_004E4528[], D_002B75A0[];
extern s32 D_00532B80, D_0063F540, D_004E4520;
extern volatile u32 kh1_vita_sends, kh1_vita_last_send, kh1_vita_shown;
extern volatile u32 kh1_vita_us_gpu, kh1_vita_us_finish, kh1_vita_finishes, kh1_vita_us_part[5];
extern volatile u32 kh1_vita_us_finish_at[4], kh1_vita_finishes_at[4]; /* host/vita/gxm.c, session 147d */
extern volatile u32 kh1_vita_pend_in, kh1_vita_pend_out, kh1_vita_pend_nowait; /* host/vita/gxm.c, session 150 */
extern volatile u32 kh1_vita_pend_us, kh1_vita_pend_us_start, kh1_vita_pend_rt[8], kh1_vita_pend_full; /* host/vita/gxm.c, 2026-11-02 */
extern volatile u32 kh1_vita_vcopy_kib, kh1_vita_pend_smp, kh1_vita_pend_smp_read_ns, kh1_vita_pend_smp_write_ns; /* vitagl.c, 0.0.9 */
extern volatile u32 kh1_vita_scene_waits; /* host/vita/gxm.c, session 151 */
/* native-plan.md stage 0: the port's threads, each one's CPU time per window (the kernel's run clock, so time
 * another thread took from it is not counted), the core it last ran on, and how often it was preempted */
extern SceUID kh1_vita_snd_gsw_uid, kh1_vita_snd_gpu_uid; /* audio.c: sndcore=-2 reads their run clocks (#218) */
void kh1_vita_thread_note(int uid, const char *name) { /* the kit's watchdog module */
    if (uid >= 0 && strcmp(name, "gs worker") == 0) kh1_vita_snd_gsw_uid = uid;
    if (uid >= 0 && strcmp(name, "gpu") == 0) kh1_vita_snd_gpu_uid = uid;
    vpk_thread_note(uid, name);
}
/* stage 9: the port override table's mask, and with neonprof=1 each override's calls and est. ms (host/ovr/ovr.h) */
#include "../ovr/ovr.h"
static void neon_line(void) {
    static u32 c0[OVR_COUNT], u0[OVR_COUNT], t0[OVR_COUNT];
    char b[768];
    int i, n = 0;
    if (!kh1_ovr_prof) return;
    for (i = 0; i < OVR_COUNT && n < (int)sizeof b - 64; i++) {
        u32 c = kh1_ovr_calls[i] - c0[i], u = kh1_ovr_us[i] - u0[i], t = kh1_ovr_timed[i] - t0[i];
        /* the timed calls' us scaled to every call */
        u32 est = t ? (u32)((unsigned long long)u * c / t / 1000) : 0;
        n += snprintf(b + n, sizeof b - n, " %s%s %u calls %u ms;", kh1_ovr_names[i], OVR_ON(i) ? "" : "(C)", c, est);
        c0[i] = kh1_ovr_calls[i];
        u0[i] = kh1_ovr_us[i];
        t0[i] = kh1_ovr_timed[i];
    }
    { /* #217: host/ovr/ik.c's coverage, the skeleton's bones done as plain bones */
        extern u32 kh1_ovr_ik_plain, kh1_ovr_ik_bones;
        static u32 p0, b0;
        n += snprintf(b + n, sizeof b - n, " ik plain %u of %u bones;", kh1_ovr_ik_plain - p0, kh1_ovr_ik_bones - b0);
        p0 = kh1_ovr_ik_plain;
        b0 = kh1_ovr_ik_bones;
    }
    { /* #225: host/ovr/motion.c's coverage, the motion's passes and their key curves evaluated inline */
        extern u32 kh1_ovr_mo_passes, kh1_ovr_mo_curves;
        static u32 p0m, c0m;
        n += snprintf(b + n, sizeof b - n, " motion %u passes %u curves;", kh1_ovr_mo_passes - p0m, kh1_ovr_mo_curves - c0m);
        p0m = kh1_ovr_mo_passes;
        c0m = kh1_ovr_mo_curves;
    }
    { /* #281: host/ovr/wmpose.c's coverage, wm.x's Gummi bones posed, their m2 parent products as 3x3, block matrices */
        extern u32 kh1_ovr_wp_bones, kh1_ovr_wp_parents, kh1_ovr_wp_blocks;
        static u32 b0w, p0w, k0w;
        n += snprintf(b + n, sizeof b - n, " wmpose %u bones %u parents %u blocks;", kh1_ovr_wp_bones - b0w,
                      kh1_ovr_wp_parents - p0w, kh1_ovr_wp_blocks - k0w);
        b0w = kh1_ovr_wp_bones;
        p0w = kh1_ovr_wp_parents;
        k0w = kh1_ovr_wp_blocks;
    }
    vlog("kh1-vita: neon=0x%x:%s\n", kh1_ovr_mask, b);
}

static void threads_line(void) {
    char line[640];
    vpk_threads_line(line, sizeof line, "kh1-vita: threads:");
    vlog("%s\n", line);
}

/* 2026-11-14 (docs/native-plan.md "The Vita kept awake"): config.txt's awake= (default 1).  Nothing in the port, the kit
 * or vitaGL told the console the game was in use, so with a pad script (no button pressed) or a long cutscene its idle
 * timers ran out: the screen dimmed, then the console suspended under the run (seen as a disc read that never returned).
 * A thread of its own, not the vblank's and not the watchdog's (which writes the log): it sleeps in a timer only, so it
 * ticks through the loads, the movies and a stalled card alike.  The timers are minutes long; once a second is ample.
 *   0  no ticks (the system's own power saving, as before)
 *   1  every idle timer cancelled: no dimming, no screen-off, no auto-suspend
 *   2  only the auto-suspend timer: the screen may dim and go off, the game runs on (unattended batches)
 * The power button and the PS button's menus still suspend the console; the mod menu's pause does not tick. */
static int awake = 1;
static volatile u32 awake_ticks, awake_errs;
static int awake_thread(SceSize args, void *argp) {
    SceKernelPowerTickType type = awake == 2 ? SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND : SCE_KERNEL_POWER_TICK_DEFAULT;
    (void)args;
    (void)argp;
    for (;;) {
        if (!awake_paused) {
            if (sceKernelPowerTick(type) < 0) awake_errs++;
            awake_ticks++;
        }
        sceKernelDelayThread(1000000);
    }
    return 0;
}
static void awake_start(void) {
    SceUID t = -1;
    int first = 0;
    if (awake) {
        first = sceKernelPowerTick(awake == 2 ? SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND : SCE_KERNEL_POWER_TICK_DEFAULT);
        /* above the game's threads, on any core: it runs ~1 us a second */
        t = sceKernelCreateThread("kh1_awake", awake_thread, 0x10000100 - 24, 0x1000, 0, 0, 0);
        if (t >= 0 && sceKernelStartThread(t, 0, 0) < 0) t = -1;
    }
    vlog("kh1-vita: awake=%d: %s%s (first tick %08x)\n", awake,
         !awake ? "no power ticks, the system's idle timers run"
         : awake == 2 ? "auto-suspend ticked off once a second; the screen may dim and go off"
         : "auto-suspend, screen dimming and screen-off ticked off once a second",
         awake && t < 0 ? "; NO TICK THREAD, only this one tick" : "", (u32)first);
}

static int wd_prio = -20; /* config.txt's wdprio=: the watchdog's priority against the game's threads (0: theirs) */
/* host/vita/gxm.c: the uploads into targets (pendgpu=, 2026-11-01) */
extern int kh1_vita_pendgpu;
extern int kh1_vita_pendfast; /* host/vita/gxm.c, 2026-11-02 */
extern volatile u32 kh1_vita_pend_waits[], kh1_vita_pend_wait_us[], kh1_vita_put_n, kh1_vita_put_blocks;

static void jc_diagnostic_report(void) {
    static Kh1JcDiag previous;
    Kh1JcDiag d;
    u32 k;
    if (!kh1_cmd_jcdiag) return;
    kh1_cmd_jcdiag_read(&d);
    for (k = 0; k < 3; k++) {
        vlog("kh1-vita: jcdiag kind=%u: attempts=%u success=%u failed=%u; reasons gpu-cap=%u gpu-span=%u cpu-cap=%u cpu-span=%u entries=%u gpu-oversize=%u cpu-oversize=%u; blocked-by=%u/%u/%u; resident GPU=%u bytes CPU=%u qwords entries=%u\n",
             k, d.attempts[k]-previous.attempts[k], d.success[k]-previous.success[k], d.failed[k]-previous.failed[k],
             d.reason[k][0]-previous.reason[k][0], d.reason[k][1]-previous.reason[k][1],
             d.reason[k][2]-previous.reason[k][2], d.reason[k][3]-previous.reason[k][3],
             d.reason[k][4]-previous.reason[k][4], d.reason[k][5]-previous.reason[k][5], d.reason[k][6]-previous.reason[k][6],
             d.blocked_kind[k][0]-previous.blocked_kind[k][0], d.blocked_kind[k][1]-previous.blocked_kind[k][1],
             d.blocked_kind[k][2]-previous.blocked_kind[k][2], d.gpu_bytes[k], d.cpu_qwords[k], d.entries[k]);
    }
    vlog("kh1-vita: jcdiag last failure: oldest-age=%u render-frames kind=%u request-GPU=%u bytes request-CPU=%u qwords; reasons overlap, snapshot fields are non-atomic as a group\n",
         d.last_age, d.last_kind, d.last_gpu_request, d.last_cpu_request);
    previous = d;
}
static int watchdog(SceSize args, void *argp) {
    unsigned long last = (unsigned long)-1;
    u32 at0 = (u32)sceKernelGetProcessTimeWide(), walk0 = 0;
    u32 rbusy0 = 0, rwait0 = 0, rwaits0 = 0, ld0[4] = { 0 };
    u32 gbusy0 = 0, gwait0 = 0, gwaits0 = 0, qbusy0 = 0, qwait0 = 0, qwaits0 = 0, qpages0 = 0, log0 = 0, logn0 = 0, bad0 = 0;
    u32 fat0[4] = { 0 }, nfat0[4] = { 0 };
    u32 part0[5] = { 0 }, wait0 = 0, present0 = 0, gpu0 = 0, fin0 = 0, nfin0 = 0, rec0 = 0, frame0 = 0, draw0 = 0, vu0 = 0, kick0 = 0;
    (void)args;
    (void)argp;
    kh1_log_batch_owner(log_batch ? sceKernelGetThreadId() : -1);
    for (;;) {
        sceKernelDelayThread(2000000);
        kh1_vita_presenttrace_poll();
        kh1_profile_report();
        if (awake) { /* 2026-11-14: every 5 minutes, that the power ticks still go out */
            static u32 n;
            if (++n % 150 == 0) vlog("kh1-vita: awake=%d: %u power ticks, %u refused\n", awake, awake_ticks, awake_errs);
        }
        /* session 135: of the 2 s, the ms spent waiting for the Vita's vblank and in the present; the
         * rest is the game and the chain walk (the GS model's drawing).  Issue 252: printed before the window's
         * counter lines (pppnative=, gametime=, ..., pppgpu=, pppprof=), not after them, so that every line the
         * watchdog takes for a window follows that window's header, as the gs worker ops line always did.  Both
         * sides were always taken in the same pass of this loop (the same 2 s); only the header sat between them,
         * which put a window's counters under the header before (a burst's counts a window ahead of its cost to a
         * reader that groups the lines by header).  The kh1-profile lines above stay before the header
         * (tools/vita/analyze_deep_profile.py reads them that way). */
        vlog("kh1-vita: watchdog %llu ms: frame %lu, %u disc reads, %u sends (last 0x%08x), %u shown; "
             "%u ms vblank wait, %u ms present%s\n",
             (unsigned long long)(sceKernelGetProcessTimeWide() / 1000), frames, kh1_host_cd_reads,
             kh1_vita_sends, kh1_vita_last_send, kh1_vita_shown, (kh1_vita_us_wait - wait0) / 1000,
             (kh1_vita_us_present - present0) / 1000, frames == last ? " (no vblank since the last)" : "");
        if(kh1_pppnative) {
            static u32 pn,pb,pq,pf,ps,pk;
            extern int kh1_gs_pppstrip;
            extern u32 kh1_gs_pppstrip_v,kh1_gs_pppkick_v;
            static u32 pg;
            extern int kh1_dma_gifbulk;
            extern u32 kh1_dma_gifbulk_v;
            vlog("kh1-vita: pppnative=1: %u sends in %u batches, %u KiB owned, %u fallbacks; gifbulk=%d: %u vertices of "
                 "several a loop; pppstrip=%d: %u XYZ2 vertices in strips, %u a kick each\n",
                 kh1_ppp_sends-pn,kh1_ppp_batches-pb,(kh1_ppp_qwords-pq)/64,kh1_ppp_fallbacks-pf,kh1_dma_gifbulk,
                 kh1_dma_gifbulk_v-pg,kh1_gs_pppstrip,kh1_gs_pppstrip_v-ps,kh1_gs_pppkick_v-pk);
            pn=kh1_ppp_sends;pb=kh1_ppp_batches;pq=kh1_ppp_qwords;pf=kh1_ppp_fallbacks;
            ps=kh1_gs_pppstrip_v;pk=kh1_gs_pppkick_v;pg=kh1_dma_gifbulk_v;
            { /* 2026-11-14 (kh1_host_vblank): the game's time against the clock's.  A window is 120 vblanks of the
               * clock: the vblanks given / 120 is the game's speed, the hooks the game's steps and waits */
                static u32 g0[4];
                u32 h = gt_hooks - g0[0], g = gt_given - g0[1], d = gt_dropped - g0[2], l = gt_dropped_load - g0[3];
                u32 m = gt_most;
                gt_most = 0;
                g0[0] += h; g0[1] += g; g0[2] += d; g0[3] += l;
                /* 2026-11-16/17: "(N of them in a load)": dropped within 120 game frames of a disc read, before or after
                 * it; the rest is play's */
                vlog("kh1-vita: gametime=%d%s: %u vblanks given to the game in %u hooks (%u.%02u a hook, the most %u), %u "
                     "over the cap of %d dropped (%u of them in a load)\n", game_time,
                     vb_pat_n ? " (vbpat: a pattern, not the clock)" : game_time == 1 && kh1_vita_pad_script ? " (off: a pad script plays)" : "",
                     g, h, h ? g / h : 0, h ? g * 100 / h % 100 : 0, m, d, game_time_cap, l);
            }
            { /* 2026-11-15 (host/ovr/scenetime.c): an event's script against the clock */
                static u32 s0[5];
                u32 s[5], i;
                for (i = 0; i < 5; i++) { s[i] = kh1_scene_stat[i] - s0[i]; s0[i] += s[i]; }
                vlog("kh1-vita: scenetime=%d: %u script passes in %u steps of events (%u.%02u a step, the most %u; %u "
                     "vblanks); over the cap: %u vblanks made up, %u left out (a load)\n", kh1_scene_time, s[1], s[0],
                     s[0] ? s[1] / s[0] : 0, s[0] ? s[1] * 100 / s[0] % 100 : 0, kh1_scene_stat[5], s[4], s[2], s[3]);
                kh1_scene_stat[5] = 0;
            }
            { /* 2026-11-14 (gsqueue.c qwake) */
                static u32 w0[6];
                vlog("kh1-vita: qwake=%d: a waiting producer signalled %u times by the GS worker (%u ops sent none), %u "
                     "by the GPU thread's recording (%u), %u by the walker (%u)\n", kh1_gsq_qwake,
                     kh1_gsq_wake_n[0]-w0[0],kh1_gsq_wake_kept[0]-w0[1],kh1_gsq_wake_n[1]-w0[2],kh1_gsq_wake_kept[1]-w0[3],
                     kh1_gsq_wake_n[2]-w0[4],kh1_gsq_wake_kept[2]-w0[5]);
                w0[0]=kh1_gsq_wake_n[0];w0[1]=kh1_gsq_wake_kept[0];w0[2]=kh1_gsq_wake_n[1];w0[3]=kh1_gsq_wake_kept[1];
                w0[4]=kh1_gsq_wake_n[2];w0[5]=kh1_gsq_wake_kept[2];
            }
            { /* 2026-11-14 (ppp.c pppref) */
                static u32 r0[5];
                vlog("kh1-vita: pppref=%d: %u batches (%u KiB) handed over by reference, %u copied into the ring (every "
                     "segment still waited for); check mode: %u compared, %u changed before the worker read them\n",
                     kh1_pppref,kh1_ppp_ref_batches-r0[0],(kh1_ppp_ref_qwords-r0[1])>>6,kh1_ppp_ref_busy-r0[2],
                     kh1_ppp_ref_checked-r0[3],kh1_ppp_ref_bad-r0[4]);
                r0[0]=kh1_ppp_ref_batches;r0[1]=kh1_ppp_ref_qwords;r0[2]=kh1_ppp_ref_busy;r0[3]=kh1_ppp_ref_checked;
                r0[4]=kh1_ppp_ref_bad;
            }
            { /* issue 186 (host/ovr/pppstep.c): the skip runs' effects stepped once a step, not 64 times */
                static u32 f0[2];
                vlog("kh1-vita: pppffwd=%d: %u effects fast-forwarded in skip runs (stepped once a step), %u steps left "
                     "out\n", kh1_ppp_ffwd, kh1_ppp_ffwd_total - f0[0], kh1_ppp_ffwd_steps - f0[1]);
                f0[0] = kh1_ppp_ffwd_total; f0[1] = kh1_ppp_ffwd_steps;
            }
            { /* issue 215 (pipes.c pppgpu) */
                static u32 g0[5];
                vlog("kh1-vita: pppgpu=%d: %u runs of the effects' primitives put as one op each (%u primitives); check "
                     "mode: %u joins looked at, %u of them with a state op or lookup, %u chunks not the same bytes\n",
                     kh1_pipes_pppgpu, kh1_pipes_pg_runs - g0[0], kh1_pipes_pg_prims - g0[1], kh1_pipes_pg_chk_n - g0[2],
                     kh1_pipes_pg_chk_state - g0[3], kh1_pipes_pg_chk_bytes - g0[4]);
                g0[0] = kh1_pipes_pg_runs; g0[1] = kh1_pipes_pg_prims; g0[2] = kh1_pipes_pg_chk_n;
                g0[3] = kh1_pipes_pg_chk_state; g0[4] = kh1_pipes_pg_chk_bytes;
            }
            { /* issue 244 (pipes.c pc_strip_chunk) */
                extern int kh1_pipes_pppconv;
                extern u32 kh1_pipes_pc_strips, kh1_pipes_pc_verts, kh1_pipes_pc_reused, kh1_pipes_pc_chk_n,
                    kh1_pipes_pc_chk_bad, kh1_pipes_pc_chk_us[2];
                static u32 c0[7];
                vlog("kh1-vita: pppconv=%d: %u strips of pppgpu's runs, %u vertices converted, %u given the vertex three "
                     "before's; check mode: %u strips compared, %u not the same bytes (%u us here, %u us in "
                     "gc_strip_chunk)\n", kh1_pipes_pppconv,
                     kh1_pipes_pc_strips - c0[0], kh1_pipes_pc_verts - c0[1], kh1_pipes_pc_reused - c0[2],
                     kh1_pipes_pc_chk_n - c0[3], kh1_pipes_pc_chk_bad - c0[4], kh1_pipes_pc_chk_us[0] - c0[5],
                     kh1_pipes_pc_chk_us[1] - c0[6]);
                c0[0] = kh1_pipes_pc_strips; c0[1] = kh1_pipes_pc_verts; c0[2] = kh1_pipes_pc_reused;
                c0[3] = kh1_pipes_pc_chk_n; c0[4] = kh1_pipes_pc_chk_bad; c0[5] = kh1_pipes_pc_chk_us[0];
                c0[6] = kh1_pipes_pc_chk_us[1];
            }
            { /* issue 251 (pipes.c pq_strip, gsregs.c gs_strip1) */
                extern int kh1_pipes_pppquad;
                extern u32 kh1_pipes_pq_strips, kh1_pipes_pq_verts, kh1_pipes_pq_reused, kh1_pipes_pq_tris,
                    kh1_pipes_pq_chk_n, kh1_pipes_pq_chk_bad, kh1_pipes_pq_chk_us[2];
                static u32 q0[8];
                vlog("kh1-vita: pppquad=%d: %u strips made in one pass, %u vertices converted, %u given the vertex three "
                     "before's, %u triangles; check mode: %u strips compared, %u with differences (%u us in one pass, %u "
                     "us in gs_strip and pc_strip_chunk)\n", kh1_pipes_pppquad,
                     kh1_pipes_pq_strips - q0[0], kh1_pipes_pq_verts - q0[1], kh1_pipes_pq_reused - q0[2],
                     kh1_pipes_pq_tris - q0[3], kh1_pipes_pq_chk_n - q0[4], kh1_pipes_pq_chk_bad - q0[5],
                     kh1_pipes_pq_chk_us[0] - q0[6], kh1_pipes_pq_chk_us[1] - q0[7]);
                q0[0] = kh1_pipes_pq_strips; q0[1] = kh1_pipes_pq_verts; q0[2] = kh1_pipes_pq_reused;
                q0[3] = kh1_pipes_pq_tris; q0[4] = kh1_pipes_pq_chk_n; q0[5] = kh1_pipes_pq_chk_bad;
                q0[6] = kh1_pipes_pq_chk_us[0]; q0[7] = kh1_pipes_pq_chk_us[1];
            }
            { /* issue 223 (dmawalk.c, gsregs.c, gsmem.c, pipes.c) */
                extern int kh1_dma_pppsprite, kh1_dma_pppskip;
                extern u32 kh1_dma_spr_loops, kh1_gs_spr_slow, kh1_gs_spr_chk_n, kh1_gs_spr_chk_bad;
                extern u32 kh1_gsmem_rep_n, kh1_gsmem_rep_chk, kh1_gsmem_rep_bad, kh1_pipes_rep_n, kh1_pipes_rep_chk,
                    kh1_pipes_rep_bad;
                static u32 s0[10];
                u32 s1[10], i;
                s1[0] = kh1_dma_spr_loops; s1[1] = kh1_gs_spr_slow; s1[2] = kh1_gs_spr_chk_n; s1[3] = kh1_gs_spr_chk_bad;
                s1[4] = kh1_gsmem_rep_n; s1[5] = kh1_pipes_rep_n; s1[6] = kh1_gsmem_rep_chk; s1[7] = kh1_pipes_rep_chk;
                s1[8] = kh1_gsmem_rep_bad; s1[9] = kh1_pipes_rep_bad;
                vlog("kh1-vita: pppsprite=%d: %u sprite loops in bulk (%u vertices one by one), check %u / %u bad; "
                     "pppskip=%d: %u CLUT loads and %u palette answers repeated, check %u / %u done in full, %u / %u bad\n",
                     kh1_dma_pppsprite, s1[0] - s0[0], s1[1] - s0[1], s1[2] - s0[2], s1[3] - s0[3], kh1_dma_pppskip,
                     s1[4] - s0[4], s1[5] - s0[5], s1[6] - s0[6], s1[7] - s0[7], s1[8] - s0[8], s1[9] - s0[9]);
                for (i = 0; i < 10; i++) s0[i] = s1[i];
            }
            { /* issue 229 (gsregs.c gs_sprite, gsmem.c / pipes.c's first repeat) */
                extern int kh1_dma_pppskip1, kh1_gs_sprfast, kh1_pipes_pppsprconv;
                extern u32 kh1_gs_sprfast_n, kh1_gs_sprfast_chk, kh1_gs_sprfast_bad, kh1_gsmem_rep1_n, kh1_gsmem_rep1_chk,
                    kh1_pipes_rep1_n, kh1_pipes_rep1_chk, kh1_pipes_ps_n, kh1_pipes_ps_chk_n, kh1_pipes_ps_chk_bad,
                    kh1_pipes_ps_chk_us[2];
                static u32 f0[12];
                u32 f1[12], i;
                f1[0] = kh1_gs_sprfast_n; f1[1] = kh1_gs_sprfast_chk; f1[2] = kh1_gs_sprfast_bad;
                f1[3] = kh1_gsmem_rep1_n; f1[4] = kh1_pipes_rep1_n; f1[5] = kh1_gsmem_rep1_chk; f1[6] = kh1_pipes_rep1_chk;
                f1[7] = kh1_pipes_ps_n; f1[8] = kh1_pipes_ps_chk_n; f1[9] = kh1_pipes_ps_chk_bad;
                f1[10] = kh1_pipes_ps_chk_us[0]; f1[11] = kh1_pipes_ps_chk_us[1];
                vlog("kh1-vita: pppsprfast=%d: %u sprite models refused by PRIM, check %u / %u bad; pppskip1=%d: %u CLUT "
                     "loads and %u palette answers repeated from a first load, %u / %u checked; pppsprconv=%d: %u sprites "
                     "from two corners, check %u / %u bad (%u us here, %u us in gc_prim_chunk)\n",
                     kh1_gs_sprfast, f1[0] - f0[0], f1[1] - f0[1], f1[2] - f0[2], kh1_dma_pppskip1, f1[3] - f0[3],
                     f1[4] - f0[4], f1[5] - f0[5], f1[6] - f0[6], kh1_pipes_pppsprconv, f1[7] - f0[7], f1[8] - f0[8],
                     f1[9] - f0[9], f1[10] - f0[10], f1[11] - f0[11]);
                for (i = 0; i < 12; i++) f0[i] = f1[i];
            }
            if (kh1_dma_pppprof) { /* issue 215 (dmawalk.c w_ppp): its parts on the GS worker */
                static u32 u0[KH1_PPPPROF_N], c0[5];
                u32 u[KH1_PPPPROF_N], c[5], i;
                for (i = 0; i < KH1_PPPPROF_N; i++) { u[i] = (kh1_dma_pppprof_us[i] - u0[i]) / 1000; u0[i] = kh1_dma_pppprof_us[i]; }
                for (i = 0; i < 5; i++) { c[i] = kh1_dma_pppprof_n[i] - c0[i]; c0[i] = kh1_dma_pppprof_n[i]; }
                vlog("kh1-vita: pppprof=1: w_ppp %u ms (%u calls, %u records, %u of them in the state of the one before, "
                     "%u KiB): records %u, registers %u, bulk vertices %u (%u vertices), uploads %u; in the recorder's hooks: "
                     "draw state %u, conversion and put %u; of all: texture lookups %u, CLUT loads %u, gsconv %u\n",
                     u[KH1_PPPPROF_ALL], c[0], c[1], c[4], c[2] / 64,
                     u[KH1_PPPPROF_REC], u[KH1_PPPPROF_REGS], u[KH1_PPPPROF_VERTS], c[3], u[KH1_PPPPROF_IMAGE],
                     u[KH1_PPPPROF_STATE], u[KH1_PPPPROF_EMIT], u[KH1_PPPPROF_TEX], u[KH1_PPPPROF_CLUT],
                     u[KH1_PPPPROF_CONV]);
                if (kh1_dma_pppprof == 1) { /* issue 229 (dmawalk.c): the sprite loops' share of the registers */
                    extern u32 kh1_dma_spr_us, kh1_dma_spr_calls, kh1_gs_spr_us[4];
                    static u32 su0, sc0, sp0[4];
                    vlog("kh1-vita: pppprof=1: sprite loops %u ms (%u blocks, inside the registers): writes %u, state and "
                         "vertices %u, primitive hook %u, GS memory %u\n", (kh1_dma_spr_us - su0) / 1000,
                         kh1_dma_spr_calls - sc0, (kh1_gs_spr_us[0] - sp0[0]) / 1000, (kh1_gs_spr_us[1] - sp0[1]) / 1000,
                         (kh1_gs_spr_us[2] - sp0[2]) / 1000, (kh1_gs_spr_us[3] - sp0[3]) / 1000);
                    su0 = kh1_dma_spr_us;
                    sc0 = kh1_dma_spr_calls;
                    for (i = 0; i < 4; i++) sp0[i] = kh1_gs_spr_us[i];
                }
            }
        }
        if (kh1_cmd_jclook) { /* 2026-11-15 (road-to-30 step 10): natjc's lookups by kind (cmdbuf.c); 2026-11-16: jclook=1 */
            extern u32 kh1_cmd_jclook_us[2], kh1_cmd_jclook_ops[2], kh1_cmd_jclook_recs[2];
            static u32 u0[2], o0[2], r0[2];
            vlog("kh1-vita: natjc lookups (1 in 8 timed): P0 %u ops, %u records read, %u ms; the map form %u ops, %u records, "
                 "%u ms\n", kh1_cmd_jclook_ops[0] - o0[0], kh1_cmd_jclook_recs[0] - r0[0], (kh1_cmd_jclook_us[0] - u0[0]) / 1000,
                 kh1_cmd_jclook_ops[1] - o0[1], kh1_cmd_jclook_recs[1] - r0[1], (kh1_cmd_jclook_us[1] - u0[1]) / 1000);
            memcpy(u0, kh1_cmd_jclook_us, sizeof u0);
            memcpy(o0, kh1_cmd_jclook_ops, sizeof o0);
            memcpy(r0, kh1_cmd_jclook_recs, sizeof r0);
        }
        if (kh1_vita_picgaps) { /* 2026-11-14 (the user's stutters): the gaps between pictures since the last line
                                 * (display.c); 2026-11-16: picgaps=1 */
            extern volatile u32 kh1_vita_gap_n[4], kh1_vita_gap_max_us;
            vlog("kh1-vita: picture gaps: %u over 50 ms, %u over 83, %u over 133, %u over 250; the longest %u ms\n",
                 kh1_vita_gap_n[0], kh1_vita_gap_n[1], kh1_vita_gap_n[2], kh1_vita_gap_n[3], kh1_vita_gap_max_us / 1000);
            kh1_vita_gap_n[0] = kh1_vita_gap_n[1] = kh1_vita_gap_n[2] = kh1_vita_gap_n[3] = 0;
            kh1_vita_gap_max_us = 0;
        }
        jc_diagnostic_report();
        { /* #218: sndcore=-2 moves the sound between cores 1 and 2 by the last window's load (audio.c) */
            void kh1_vita_snd_follow(void);
            kh1_vita_snd_follow();
        }
        if (kh1_snd_active()) { /* the sound threads (host/vita/audio.c): the mixer's share of the 2 s, the driver's work */
            static u32 snd_us0, snd_tick_us0, snd_bufs0, snd_under0, snd_ticks0, snd_insns0, snd_interp0;
            static u32 snd_lock0, snd_drain0, snd_dins0;
            vlog("kh1-vita: sound: %u ms ticking, %u ms mixing, %u buffers played (%u short), %u frames queued, %u ticks, "
                 "%u IOP instructions (%u interpreted), %d voices on, %u RPCs (%u FIFO full), sndneon=%d; "
                 "ticking: %u ms waiting for the lock, %u ms in the queued sends (%u IOP instructions), iopcb=%d, "
                 "iopmem=%d\n",
                 (kh1_vita_snd_tick_us - snd_tick_us0) / 1000,
                 (kh1_vita_snd_us - snd_us0) / 1000, kh1_vita_snd_bufs - snd_bufs0, kh1_vita_snd_under - snd_under0,
                 kh1_vita_snd_queued, kh1_snd_ticks - snd_ticks0, kh1_iop_insns - snd_insns0, kh1_iop_interp - snd_interp0,
                 kh1_spu2_voices_on(), kh1_snd_rpcs, kh1_snd_fifo_full, kh1_spu2_neon, (kh1_snd_lock_us - snd_lock0) / 1000,
                 (kh1_snd_drain_us - snd_drain0) / 1000, kh1_snd_drain_insns - snd_dins0, kh1_iop_cb, kh1_iop_mem_fast);
            { /* 2026-11-19 (#216): config.txt sndprof=1, the mix by pass (audio.c) */
                extern int kh1_spu2_prof;
                void kh1_vita_snd_prof_report(void);
                if (kh1_spu2_prof) kh1_vita_snd_prof_report();
            }
            snd_interp0 = kh1_iop_interp;
            snd_lock0 = kh1_snd_lock_us;
            snd_drain0 = kh1_snd_drain_us;
            snd_dins0 = kh1_snd_drain_insns;
            if (iop_cb_ab) { /* config.txt iopcbab=1: the driver's callbacks as C and interpreted by turns */
                extern void kh1_snd_lock_driver(int on);
                kh1_snd_lock_driver(1);
                kh1_iop_set_callbacks(!kh1_iop_cb);
                kh1_snd_lock_driver(0);
            }
            if (snd_neon_ab) { /* config.txt sndneonab=1: the next window with the other form (an A/B in one run) */
                static int on_mask = -1;
                if (on_mask < 0) on_mask = kh1_spu2_neon;
                kh1_spu2_neon = kh1_spu2_neon == on_mask ? snd_neon_b : on_mask; /* sndneonb= (0 by default) */
            }
            if (iop_mem_ab) { /* config.txt iopmemab=1: the checked and the fast translated driver by turns */
                extern void kh1_snd_lock_driver(int on);
                kh1_snd_lock_driver(1);
                kh1_iop_mem_fast = !kh1_iop_mem_fast;
                kh1_snd_lock_driver(0);
            }
            if (kh1_vita_snd_rec) {
                extern void kh1_snd_lock_driver(int on);
                u32 n;
                kh1_snd_lock_driver(1);
                n = kh1_vita_snd_rec_flush();
                kh1_snd_lock_driver(0);
                vlog("kh1-vita: sound: %u KiB recorded (sndrec=1)\n", n >> 10);
            }
            snd_us0 = kh1_vita_snd_us;
            snd_tick_us0 = kh1_vita_snd_tick_us;
            snd_bufs0 = kh1_vita_snd_bufs;
            snd_under0 = kh1_vita_snd_under;
            snd_ticks0 = kh1_snd_ticks;
            snd_insns0 = kh1_iop_insns;
        }
        if (frames == last && kh1_gsq_on) { /* session 149: no frame in the window: the queues' state */
            char qb[256];
            kh1_gsq_state(qb, sizeof qb);
            vlog("kh1-vita: stalled: %s\n", qb);
        }
        { /* session 137v: the game's threads (host/null/threads.c): which one a stalled load waits on */
            char tb[192];
            kh1_null_threads_state(tb, sizeof tb);
            vlog("kh1-vita: game threads: %s\n", tb[0] ? tb : "none made");
        }
        { /* session 137v: the disc loader's queue (src/io/discfile.c): each load task's file, its frames to wait
           * and its request's result (-1 until read), the worker's two callback slots, and the gate
           * func_00146878 holds the queue on (the object requests' busy flag, the sound bank transfers left) */
            char lb[512];
            int i, k = 0;
            for (i = 0; i < 16 && k < (int)sizeof lb - 80; i++) {
                const u8 *e = D_004E4528 + i * 0x4C;
                const u8 *r = *(u8 *const *)(e + 72);
                if (!(*(const u16 *)e & 1)) continue;
                k += snprintf(lb + k, sizeof lb - k, " %.24s (wait %d, result %d)", (const char *)e + 16,
                              *(const s32 *)(e + 64), r ? *(const s32 *)(r + 48) : -2);
            }
            vlog("kh1-vita: loads: %d queued so far, object requests busy %d, sound transfers left %d, "
                 "worker slots %s %s;%s\n", D_004E4520, D_00532B80, D_0063F540, *(const u32 *)D_002B75A0 ? "used" : "free",
                 *(const u32 *)(D_002B75A0 + 12) ? "used" : "free", k ? lb : " no load tasks");
        }
        { /* 2026-11-15 (docs/di-slow-stretch.md): the window's disc reads, when it had any: the time inside the file
           * system's calls (the game thread's, blocked) and how many calls they were */
            extern u32 kh1_cd_us, kh1_cd_io_calls, kh1_cd_bulk_failed, kh1_cd_checked, kh1_cd_check_bad;
            extern int kh1_cd_bulk;
            static u32 cd0[4];
            u32 rd = kh1_host_cd_reads - cd0[0], sec = kh1_host_cd_sectors - cd0[1], us = kh1_cd_us - cd0[2];
            if (rd)
                vlog("kh1-vita: disc: %u reads, %u sectors (%u KiB) in %u ms, %u file-system reads (cdbulk=%d), %u KiB/s; "
                     "so far %u whole reads refused (read by sector), check mode (cdbulk=2): %u compared, %u differed\n",
                     rd, sec, sec * 2, us / 1000, kh1_cd_io_calls - cd0[3], kh1_cd_bulk,
                     us ? (u32)((unsigned long long)sec * 2000000 / us) : 0, kh1_cd_bulk_failed, kh1_cd_checked,
                     kh1_cd_check_bad);
            if (rd) { /* 2026-11-16 (cdasync): the reads above on the read thread, the loader's polls while one went on */
                extern int kh1_cd_async;
                extern u32 kh1_cd_async_reads, kh1_cd_async_polls, kh1_cd_async_refused;
                extern int kh1_cd_async_err;
                static u32 ca0[3];
                vlog("kh1-vita: cdasync=%d: %u reads on the read thread (the game thread went on), %u polls while one was "
                     "going, %u reads asked while busy; read thread %s (%08x)\n", kh1_cd_async, kh1_cd_async_reads - ca0[0],
                     kh1_cd_async_polls - ca0[1], kh1_cd_async_refused - ca0[2], kh1_cd_async_err ? "NOT made" : "ok",
                     (u32)kh1_cd_async_err);
                ca0[0] = kh1_cd_async_reads;
                ca0[1] = kh1_cd_async_polls;
                ca0[2] = kh1_cd_async_refused;
            }
            cd0[0] = kh1_host_cd_reads;
            cd0[1] = kh1_host_cd_sectors;
            cd0[2] = kh1_cd_us;
            cd0[3] = kh1_cd_io_calls;
        }
        if (gpu_on) { /* session 136: the GPU frame's CPU time (its waits for the GPU included), its counts */
            u32 f, d, sk, sc;
            kh1_vita_gxm_stats(&f, &d, &sk, &sc);
            vlog("kh1-vita: gpu: %u ms submitting (%u ms of it in %u waits for the GPU); %u frames, %u scenes, %u draws, "
                 "%u skipped\n", (kh1_vita_us_gpu - gpu0) / 1000, (kh1_vita_us_finish - fin0) / 1000,
                 kh1_vita_finishes - nfin0, f, sc, d, sk);
            { /* 0.0.9: the vertex copy's bytes (vitagl.c) */
                static u32 kib0;
                u32 kib = kh1_vita_vcopy_kib, cms = (kh1_vita_us_part[1] - part0[1]) / 1000;
                vlog("kh1-vita: vertex copy: %u KiB, %u MB/s\n", kib - kib0, cms ? (kib - kib0) / cms * 1000 / 1024 : 0);
                kib0 = kib;
            }
            vlog("kh1-vita: gpu parts: %u ms the calls from the commands, %u the vertex copy, %u scenes, %u draws, "
                 "%u transfers\n", (kh1_vita_us_part[0] - part0[0]) / 1000, (kh1_vita_us_part[1] - part0[1]) / 1000,
                 (kh1_vita_us_part[2] - part0[2]) / 1000, (kh1_vita_us_part[3] - part0[3]) / 1000,
                 (kh1_vita_us_part[4] - part0[4]) / 1000);
                { /* 0.0.22: the frame's commands by operation, the scenes by target kind, the uniforms kept */
                    static const char *const on[KH1_GXM_OPS] = { "begin", "end", "tex upload", "pal fill", "pal readback",
                        "target upload", "blit", "programs", "texture", "region", "uniforms", "draw" };
                    static const char *const rn[8] = { "display", "Z as colour", "movie", "3D", "slot capture", "off-screen",
                                                       "CLUT pass", "other" };
                    extern volatile u32 kh1_vita_op_us[KH1_GXM_OPS], kh1_vita_op_n[KH1_GXM_OPS], kh1_vita_rt_us[8], kh1_vita_rt_n[8],
                        kh1_vita_rt_draws[8], kh1_vita_tex_kib, kh1_vita_uni_set, kh1_vita_uni_kept, kh1_vita_rt_first_us[8];
                    static u32 ou0[KH1_GXM_OPS], on0[KH1_GXM_OPS], ru0[8], rn0[8], rd0[8], rf0[8], tk0, us0, uk0;
                    char line[1024];
                    u32 k;
                    int len = snprintf(line, sizeof line, "kh1-vita: gpu ops:");
                    for (k = 0; k < KH1_GXM_OPS; k++) {
                        if (kh1_vita_op_n[k] != on0[k])
                            len += snprintf(line + len, sizeof line - len, " %s %u ms (%u),", on[k], (kh1_vita_op_us[k] - ou0[k]) / 1000,
                                            kh1_vita_op_n[k] - on0[k]);
                        ou0[k] = kh1_vita_op_us[k];
                        on0[k] = kh1_vita_op_n[k];
                    }
                    {
                        extern volatile u32 kh1_vita_rb_read, kh1_vita_rb_kept, kh1_vita_attr_set, kh1_vita_attr_kept,
                            kh1_vita_mat_set, kh1_vita_mat_kept, kh1_vita_uni_draws, kh1_vita_snap_n, kh1_vita_snap_kept,
                            kh1_vita_snap_us, kh1_vita_snap_gpu;
                        extern int kh1_vita_rbcache, kh1_vita_attrcache, kh1_vita_matdedup, kh1_vita_unirows,
                            kh1_vita_snapreuse, kh1_vita_snapgpu;
                        extern u32 vgl_kh1_vrow_copies, vgl_kh1_vrow_bytes;
                        static u32 rr0, rk0, as0, ak0, ms0, mk0, ud0, vc0, vb0, sn0, sk0, su0, sg0, af0;
                        extern u32 kh1_vita_attr_fast; /* 0.0.46: of the sets, only the pointers (attrfast=1) */
                        extern int kh1_vita_attrfast;
                        vlog("%s %u KiB of textures converted; uniforms %u set, %u kept (unidedup=%d); CLUT readbacks %u read, "
                             "%u kept (rbcache=%d); vertex attributes %u set (%u only their pointers, attrfast=%d), %u kept "
                             "(attrcache=%d); native matrices %u set, "
                             "%u kept (matdedup=%d); %u draws with a uniform upload; vertex rows %u partial copies, %u KiB "
                             "(unirows=%d); target snapshots %u copied (%u ms), %u kept "
                             "(snapreuse=%d), %u by a scene break (snapgpu=%d: 2 copied by the GPU)\n", line, kh1_vita_tex_kib - tk0,
                             kh1_vita_uni_set - us0, kh1_vita_uni_kept - uk0, kh1_vita_unidedup, kh1_vita_rb_read - rr0,
                             kh1_vita_rb_kept - rk0, kh1_vita_rbcache, kh1_vita_attr_set - as0, kh1_vita_attr_fast - af0,
                             kh1_vita_attrfast, kh1_vita_attr_kept - ak0,
                             kh1_vita_attrcache, kh1_vita_mat_set - ms0, kh1_vita_mat_kept - mk0, kh1_vita_matdedup,
                             kh1_vita_uni_draws - ud0, vgl_kh1_vrow_copies - vc0,
                             (vgl_kh1_vrow_bytes - vb0) / 1024, kh1_vita_unirows,
                             kh1_vita_snap_n - sn0, (kh1_vita_snap_us - su0) / 1000,
                             kh1_vita_snap_kept - sk0, kh1_vita_snapreuse, kh1_vita_snap_gpu - sg0, kh1_vita_snapgpu);
                        sg0 = kh1_vita_snap_gpu;
                        sn0 = kh1_vita_snap_n;
                        sk0 = kh1_vita_snap_kept;
                        su0 = kh1_vita_snap_us;
                        rr0 = kh1_vita_rb_read;
                        rk0 = kh1_vita_rb_kept;
                        as0 = kh1_vita_attr_set;
                        af0 = kh1_vita_attr_fast;
                        ak0 = kh1_vita_attr_kept;
                        ms0 = kh1_vita_mat_set;
                        mk0 = kh1_vita_mat_kept;
                        ud0 = kh1_vita_uni_draws;
                        vc0 = vgl_kh1_vrow_copies;
                        vb0 = vgl_kh1_vrow_bytes;
                    }
                    tk0 = kh1_vita_tex_kib;
                    { /* 2026-11-12 (stage7-texsrc, looselog.h): of the converted, the loose textures' (no cache entry,
                       * no target: read from GS memory on the GPU thread) */
                        extern volatile u32 kh1_loose_n, kh1_loose_kib, kh1_loose_same_n, kh1_loose_same_kib;
                        extern int kh1_vita_loosesame;
                        static u32 ln0, lk0, ls0, lsk0;
                        if (kh1_loose_n != ln0 || kh1_loose_same_n != ls0)
                            vlog("kh1-vita: loose textures: %u converted from GS memory (%u KiB); loosesame=%d: %u read "
                                 "back equal to their GPU copy, not converted (%u KiB)\n", kh1_loose_n - ln0,
                                 kh1_loose_kib - lk0, kh1_vita_loosesame, kh1_loose_same_n - ls0,
                                 kh1_loose_same_kib - lsk0);
                        { /* #289 (vitagl.c loose_part, loosefit) */
                            extern int kh1_vita_loosepart, kh1_vita_loosefit;
                            extern u32 kh1_vita_looseage, kh1_loose_fit_reused, kh1_loose_fit_freed,
                                kh1_loose_fit_freed_kib, kh1_loose_fit_retry_ok, kh1_loose_fit_retry_bad, kh1_loose_aged,
                                kh1_loose_aged_kib;
                            extern volatile u32 kh1_loose_part_n, kh1_loose_part_kib, kh1_loose_part_left_kib,
                                kh1_loose_part_chk, kh1_loose_part_bad;
                            static u32 q[11];
                            u32 c[11];
                            c[0] = kh1_loose_part_n; c[1] = kh1_loose_part_kib; c[2] = kh1_loose_part_left_kib;
                            c[3] = kh1_loose_part_chk; c[4] = kh1_loose_part_bad; c[5] = kh1_loose_fit_reused;
                            c[6] = kh1_loose_fit_freed; c[7] = kh1_loose_fit_freed_kib; c[8] = kh1_loose_fit_retry_ok;
                            c[9] = kh1_loose_fit_retry_bad; c[10] = kh1_loose_aged_kib;
                            if (memcmp(c, q, sizeof c))
                                vlog("kh1-vita: loosepart=%d: %u large loose textures brought up to date in part (%u KiB "
                                     "converted, %u KiB left as they were); check: %u compared whole, %u differed; "
                                     "loosefit=%d: %u made in an unused entry of their size, %u entries given back after a "
                                     "failed creation (%u KiB; tried again: %u made, %u failed); looseage=%u: %u given "
                                     "back so far (%u KiB)\n", kh1_vita_loosepart, c[0] - q[0], c[1] - q[1], c[2] - q[2],
                                     c[3] - q[3], c[4] - q[4], kh1_vita_loosefit, c[5] - q[5], c[6] - q[6], c[7] - q[7],
                                     c[8] - q[8], c[9] - q[9], kh1_vita_looseage, kh1_loose_aged, kh1_loose_aged_kib);
                            memcpy(q, c, sizeof q);
                        }
                        { /* 2026-11-13 (natmap.h, docs/native-map-renderer.md M3a) */
                            extern int kh1_natmap;
                            static KH1NatMapStats n0;
                            if (kh1_natmap) {
                                KH1NatMapStats n = kh1_natmap_stats;
                                vlog("kh1-vita: natmap=%d (shadow): chains P0 %u P2 %u P3 %u; cells %u (%u found, %u built, %u "
                                     "refused, %u sphere map, %u room full); native draws %u, indices %u; %u ms (%u ms "
                                     "building); room %u cells, %u vertices, %u indices, %u materials, %u resets\n", kh1_natmap,
                                     n.chains[0] - n0.chains[0], n.chains[1] - n0.chains[1], n.chains[2] - n0.chains[2],
                                     n.cells - n0.cells, n.hits - n0.hits, n.built - n0.built, n.refused - n0.refused,
                                     n.sphere - n0.sphere, n.full - n0.full, n.draws - n0.draws, n.indices - n0.indices,
                                     (n.us - n0.us) / 1000, (n.build_us - n0.build_us) / 1000, n.room_cells, n.room_v,
                                     n.room_i, n.room_m, n.resets);
                                n0 = n;
                                if (kh1_natmap >= 2) {
                                    static KH1NatMapStats d0;
                                    vlog("kh1-vita: natmap=%d gpu room: %u KiB of the %u KiB reserve, %u batch stubs, %u cells "
                                         "that did not fit\n", kh1_natmap, kh1_natmap_gpu.gpu_used >> 10,
                                         kh1_natmap_gpu.gpu_bytes >> 10, kh1_natmap_gpu.stubs, kh1_natmap_gpu.gpu_full);
                                    vlog("kh1-vita: natmap=%d draw: P0 chains drawn %u; cells native %u, walked %u; %u DIRECT "
                                         "groups, %u payloads; chains walked whole: VU not ready %u, room key changed %u, "
                                         "waiting for the GPU %u\n", kh1_natmap, n.drawn - d0.drawn, n.ncells - d0.ncells,
                                         n.wcells - d0.wcells, n.groups - d0.groups, n.ops - d0.ops, n.notready - d0.notready,
                                         n.keymiss - d0.keymiss, n.pending - d0.pending);
                                    vlog("kh1-vita: natmapsc=%d: P0 chains / P2 / P3 cells drawn with a colour scale not 1 "
                                         "%u; cells walked for a signed colour under it %u; chains walked for a scale "
                                         "the shader cannot apply %u\n", kh1_natmap_sc, n.scdraw - d0.scdraw,
                                         n.scsign - d0.scsign, n.scbad - d0.scbad);
                                    if (kh1_natmap_keydiag) { /* #153 (natmap.h): what changes in the room's key */
                                        static KH1NatMapKeyDiag k0;
                                        KH1NatMapKeyDiag *kd = &kh1_natmap_keyd;
                                        u32 j;
                                        for (j = 0; j < 3; j++)
                                            vlog("kh1-vita: natmapkey=1 %s: %u chains, %u with a key not the room's, %u not the "
                                                 "last chain's, %u back to the room's; differing in scale x %u y %u z %u w %u, "
                                                 "F %u\n", j == 0 ? "P0" : j == 1 ? "P2" : "P3", kd->chains[j] - k0.chains[j],
                                                 kd->differ[j] - k0.differ[j], kd->step[j] - k0.step[j], kd->back[j] - k0.back[j],
                                                 kd->part[j][0] - k0.part[j][0], kd->part[j][1] - k0.part[j][1],
                                                 kd->part[j][2] - k0.part[j][2], kd->part[j][3] - k0.part[j][3],
                                                 kd->part[j][4] - k0.part[j][4]);
                                        for (j = 0; j < kd->nsamp; j++)
                                            vlog("kh1-vita: natmapkey=1 sample: P%u frame %u room %08x %08x %08x %08x F %x, "
                                                 "chain %08x %08x %08x %08x F %x\n", kd->samp[j].kind ? kd->samp[j].kind + 1 : 0,
                                                 kd->samp[j].frame, kd->samp[j].room[0], kd->samp[j].room[1],
                                                 kd->samp[j].room[2], kd->samp[j].room[3], kd->samp[j].room[4],
                                                 kd->samp[j].now[0], kd->samp[j].now[1], kd->samp[j].now[2],
                                                 kd->samp[j].now[3], kd->samp[j].now[4]);
                                        kd->nsamp = 0;
                                        k0 = *kd;
                                    }
                                    if (kh1_natmap >= 3) /* 2026-11-13 (natmap.h M4): P2 / P3 from the room */
                                        vlog("kh1-vita: natmap=%d M4: P2 cells %u offered, %u drawn from the room, %u left to "
                                             "natgrid / the walk; P3 %u, %u, %u; %u payloads; %u cells drawn by their batches' bounds; "
                                             "natp2sort=%d: P2 %u flushes, %u DIRECT groups, %u batches from the room, %u cut "
                                             "ones walked in their group\n", kh1_natmap,
                                             n.c23[0] - d0.c23[0], n.n23[0] - d0.n23[0], n.w23[0] - d0.w23[0],
                                             n.c23[1] - d0.c23[1], n.n23[1] - d0.n23[1], n.w23[1] - d0.w23[1],
                                             n.ops23 - d0.ops23, n.bybatch23 - d0.bybatch23, kh1_natmap_p2sort,
                                             n.p2flush - d0.p2flush, n.p2groups - d0.p2groups, n.p2batches - d0.p2batches,
                                             n.p2cut - d0.p2cut);
                                    if (kh1_natmap >= 3) { /* #233 (natp3sort): P3 held, joined where the screen allows it */
                                        extern int kh1_natmap_p3sort;
                                        extern u32 kh1_natmap_p3_flush, kh1_natmap_p3_batches, kh1_natmap_p3_runs,
                                            kh1_natmap_p3_game, kh1_natmap_p3_moved, kh1_natmap_p3_nobox,
                                            kh1_natmap_p3_tail, kh1_natmap_p3_checked, kh1_natmap_p3_bad;
                                        static u32 q0[9];
                                        u32 q[9];
                                        q[0] = kh1_natmap_p3_flush;
                                        q[1] = kh1_natmap_p3_batches;
                                        q[2] = kh1_natmap_p3_runs;
                                        q[3] = kh1_natmap_p3_game;
                                        q[4] = kh1_natmap_p3_moved;
                                        q[5] = kh1_natmap_p3_nobox;
                                        q[6] = kh1_natmap_p3_tail;
                                        q[7] = kh1_natmap_p3_checked;
                                        q[8] = kh1_natmap_p3_bad;
                                        vlog("kh1-vita: natp3sort=%d: %u P3 flushes, %u batches in %u runs (the game's "
                                             "order: %u DIRECTs), %u moved to an earlier run, %u with no bound, %u last "
                                             "DIRECTs sent again; check: %u pairs, %u overlapping\n", kh1_natmap_p3sort,
                                             q[0] - q0[0], q[1] - q0[1], q[2] - q0[2], q[3] - q0[3], q[4] - q0[4],
                                             q[5] - q0[5], q[6] - q0[6], q[7] - q0[7], q[8] - q0[8]);
                                        memcpy(q0, q, sizeof q0);
                                    }
                                    { /* 2026-11-20 (natmap.c kh1_natmap_ph): the map chains' phases this window */
                                        extern u32 kh1_natmap_ph[18];
                                        static u32 ph0[18];
                                        u32 *q = kh1_natmap_ph, d[18], j;
                                        for (j = 0; j < 18; j++) d[j] = q[j] - ph0[j], ph0[j] = q[j];
                                        vlog("kh1-vita: natmap phases (ms): P0 cells' lookups and tests %u, grouping %u, hand-over "
                                             "%u (DIRECTs ~%u, payloads ~%u); P2 / P3 cells (1 in 4 timed, %u cells, %u by batch): "
                                             "state and key %u, lookup and check %u, bounds %u, hand-over %u (DIRECTs ~%u, payloads "
                                             "~%u)\n", d[0] / 1000, d[1] / 1000, d[2] / 1000, d[9] / 1000, d[10] / 1000, d[7], d[8],
                                             d[3] / 1000, d[4] / 1000, d[5] / 1000, d[6] / 1000, d[11] / 1000, d[12] / 1000);
                                        vlog("kh1-vita: natmap payloads' parts (ms, sampled): PATH1 marks %u, pool room %u, written %u, "
                                             "handed over %u; P0 chains' state read (map_ready) %u\n", d[13] / 1000, d[14] / 1000,
                                             d[15] / 1000, d[16] / 1000, d[17] / 1000);
                                        {
                                            extern int kh1_natmap_memo;
                                            extern u32 kh1_natmap_memo_n[3];
                                            static u32 mm0[3];
                                            extern u32 kh1_natmap_chk[2];
                                            static u32 ck0[2];
                                            vlog("kh1-vita: natmapmemo=%d: %u P0 chains from the frame before's order, %u memos "
                                                 "made, %u chains that differed; cells' words checked %u, %u of them hashed\n",
                                                 kh1_natmap_memo, kh1_natmap_memo_n[0] - mm0[0], kh1_natmap_memo_n[1] - mm0[1],
                                                 kh1_natmap_memo_n[2] - mm0[2], kh1_natmap_chk[0] - ck0[0], kh1_natmap_chk[1] - ck0[1]);
                                            memcpy(mm0, kh1_natmap_memo_n, sizeof mm0);
                                            memcpy(ck0, kh1_natmap_chk, sizeof ck0);
                                        }
                                        { /* 2026-11-22 (natmapop, dmawalk.c nmo_*) */
                                            extern int kh1_dma_natmapop;
                                            extern u32 kh1_dma_nmo_n[5];
                                            static u32 no0[5];
                                            vlog("kh1-vita: natmapop=%d: %u ops, %u records, %u rows put, %u payloads with "
                                                 "the chain's rows, %u rows copied by the worker\n", kh1_dma_natmapop,
                                                 kh1_dma_nmo_n[0] - no0[0], kh1_dma_nmo_n[1] - no0[1], kh1_dma_nmo_n[2] - no0[2],
                                                 kh1_dma_nmo_n[3] - no0[3], kh1_dma_nmo_n[4] - no0[4]);
                                            memcpy(no0, kh1_dma_nmo_n, sizeof no0);
                                        }
                                    }
                                    if (kh1_vu1_c2) { /* 2026-11-13 (natmap C2): the chain's state from the game's data */
                                        extern u32 kh1_natmap_c2_shape[3];
                                        static KH1Vu1C2Stats c0;
                                        static u32 s0[3];
                                        const KH1Vu1C2Stats *c = &kh1_vu1_c2_stats;
                                        vlog("kh1-vita: natmapc2=%d: P0 / P2 / P3 chains checked %u / %u / %u, differing %u / %u / %u "
                                             "(what so far %x / %x / %x: 1 P, 2 W, 4 I, 8 colour scale, 10 A, 20 B, 40 rows); "
                                             "state from the game %u / %u / %u; no game data %u / %u / %u; set-up not C1's shape "
                                             "%u / %u / %u\n", kh1_vu1_c2,
                                             c->checked[0] - c0.checked[0], c->checked[1] - c0.checked[1],
                                             c->checked[2] - c0.checked[2], c->differ[0] - c0.differ[0],
                                             c->differ[1] - c0.differ[1], c->differ[2] - c0.differ[2], c->what[0],
                                             c->what[1], c->what[2], c->used[0] - c0.used[0], c->used[1] - c0.used[1],
                                             c->used[2] - c0.used[2], c->nogame[0] - c0.nogame[0],
                                             c->nogame[1] - c0.nogame[1], c->nogame[2] - c0.nogame[2],
                                             kh1_natmap_c2_shape[0] - s0[0], kh1_natmap_c2_shape[1] - s0[1],
                                             kh1_natmap_c2_shape[2] - s0[2]);
                                        c0 = *c;
                                        memcpy(s0, kh1_natmap_c2_shape, sizeof s0);
                                        if (kh1_vu1_c2 >= 3) { /* (step 2: tags 0 / 1 without the walk) */
                                            extern u32 kh1_natmap_c2_skip[3], kh1_natmap_c2_fail[3], kh1_natmap_c2_checked[3],
                                                kh1_natmap_c2_differ[3];
                                            extern const char *kh1_natmap_c2_what;
                                            extern u32 kh1_natmap_c3_tag2[3];
                                            static u32 k0[3], f0[3], h0[3], d0c[3], n0[3], q0[3], t20[3], ne0[3], nb0[3];
                                            vlog("kh1-vita: natmapc2=%d step 2: P0 / P2 / P3 set-ups taken natively %u / %u / %u (refused "
                                                 "%u / %u / %u); checked against the walk %u / %u / %u, differing %u / %u / %u (first: %s); "
                                                 "natsetup=%d: set-up programs run as C %u / %u / %u, compared with the translation "
                                                 "%u / %u / %u, differing %u / %u / %u; C3 (natmapc2=5): tag 2 taken natively %u / %u / %u, "
                                                 "MSCNT entries run as C %u / %u / %u\n", kh1_vu1_c2,
                                                 kh1_natmap_c2_skip[0] - k0[0], kh1_natmap_c2_skip[1] - k0[1],
                                                 kh1_natmap_c2_skip[2] - k0[2], kh1_natmap_c2_fail[0] - f0[0],
                                                 kh1_natmap_c2_fail[1] - f0[1], kh1_natmap_c2_fail[2] - f0[2],
                                                 kh1_natmap_c2_checked[0] - h0[0], kh1_natmap_c2_checked[1] - h0[1],
                                                 kh1_natmap_c2_checked[2] - h0[2], kh1_natmap_c2_differ[0] - d0c[0],
                                                 kh1_natmap_c2_differ[1] - d0c[1], kh1_natmap_c2_differ[2] - d0c[2],
                                                 kh1_natmap_c2_what ? kh1_natmap_c2_what : "none", kh1_vu1_natsetup,
                                                 kh1_vu1_natsetup_n[0] - n0[0], kh1_vu1_natsetup_n[1] - n0[1],
                                                 kh1_vu1_natsetup_n[2] - n0[2], kh1_vu1_natsetup_chk[0] - q0[0],
                                                 kh1_vu1_natsetup_chk[1] - q0[1], kh1_vu1_natsetup_chk[2] - q0[2],
                                                 kh1_vu1_natsetup_bad[0] - nb0[0], kh1_vu1_natsetup_bad[1] - nb0[1], kh1_vu1_natsetup_bad[2] - nb0[2],
                                                 kh1_natmap_c3_tag2[0] - t20[0], kh1_natmap_c3_tag2[1] - t20[1],
                                                 kh1_natmap_c3_tag2[2] - t20[2], kh1_vu1_natentry_n[0] - ne0[0],
                                                 kh1_vu1_natentry_n[1] - ne0[1], kh1_vu1_natentry_n[2] - ne0[2]);
                                            { /* (2026-11-14) the cells natmap left, their cost on the game thread */
                                                extern u32 kh1_natmap_left_n[2], kh1_natmap_left_us[2];
                                                static u32 ln0[2], lu0[2];
                                                static u32 c4c0, c4w0, c5c0, c5b0;
                                                vlog("kh1-vita: natmap cells left: replayed by natgrid %u (%u ms), walked %u (%u ms; "
                                                     "nd_23 clips them natively); natmapc4=%d: cells drawn batch by batch %u, "
                                                     "cut batches walked in them %u; natmapc5=%d: cells across a plane drawn whole %u, "
                                                     "batches across the near plane drawn whole %u (the GPU clips them)\n",
                                                     kh1_natmap_left_n[0] - ln0[0],
                                                     (kh1_natmap_left_us[0] - lu0[0]) / 1000, kh1_natmap_left_n[1] - ln0[1],
                                                     (kh1_natmap_left_us[1] - lu0[1]) / 1000, kh1_natmap_c4,
                                                     kh1_natmap_c4_cells - c4c0, kh1_natmap_c4_walked - c4w0, kh1_natmap_c5,
                                                     kh1_natmap_c5_cells - c5c0, kh1_natmap_c5_batches - c5b0);
                                                c4c0 = kh1_natmap_c4_cells;
                                                c4w0 = kh1_natmap_c4_walked;
                                                c5c0 = kh1_natmap_c5_cells;
                                                c5b0 = kh1_natmap_c5_batches;
                                                { /* 2026-11-18 (docs/dma-vif-native.md 1a / 1b) */
                                                    extern int kh1_dma_natmapcall;
                                                    extern u32 kh1_dma_nmc_n[5];
                                                    static u32 m0[5];
                                                    vlog("kh1-vita: natmapcall=%d: map chains taken at their send %u, of them with the "
                                                         "set-up left out %u; cells walked in them %u, set-ups run late %u; chains "
                                                         "not taken (to the walk) %u\n", kh1_dma_natmapcall,
                                                         kh1_dma_nmc_n[0] - m0[0], kh1_dma_nmc_n[1] - m0[1],
                                                         kh1_dma_nmc_n[2] - m0[2], kh1_dma_nmc_n[3] - m0[3],
                                                         kh1_dma_nmc_n[4] - m0[4]);
                                                    memcpy(m0, kh1_dma_nmc_n, sizeof m0);
                                                }
                                                memcpy(ln0, kh1_natmap_left_n, sizeof ln0);
                                                memcpy(lu0, kh1_natmap_left_us, sizeof lu0);
                                            }
                                            memcpy(t20, kh1_natmap_c3_tag2, sizeof t20);
                                            memcpy(nb0, kh1_vu1_natsetup_bad, sizeof nb0);
                                            memcpy(ne0, kh1_vu1_natentry_n, sizeof ne0);
                                            memcpy(q0, kh1_vu1_natsetup_chk, sizeof q0);
                                            memcpy(k0, kh1_natmap_c2_skip, sizeof k0);
                                            memcpy(f0, kh1_natmap_c2_fail, sizeof f0);
                                            memcpy(h0, kh1_natmap_c2_checked, sizeof h0);
                                            memcpy(d0c, kh1_natmap_c2_differ, sizeof d0c);
                                            memcpy(n0, kh1_vu1_natsetup_n, sizeof n0);
                                        }
                                    }
                                    d0 = n;
                                }
                            }
                        }
                        {
                            extern int kh1_dma_skipmap, kh1_dma_skipobj, kh1_ppp_skip;
                            extern u32 kh1_dma_skip_n[2], kh1_ppp_skipped;
                            static u32 sm0, so0, sp0;
                            if (kh1_dma_skipmap || kh1_dma_skipobj || kh1_ppp_skip)
                                vlog("kh1-vita: skipmap=%d skipobj=%d skipppp=%d (diagnostics): %u map grid sends, %u renderer "
                                     "B sends, %u effect draws left out\n", kh1_dma_skipmap, kh1_dma_skipobj, kh1_ppp_skip,
                                     kh1_dma_skip_n[0] - sm0, kh1_dma_skip_n[1] - so0, kh1_ppp_skipped - sp0);
                            sm0 = kh1_dma_skip_n[0];
                            so0 = kh1_dma_skip_n[1];
                            sp0 = kh1_ppp_skipped;
                        }
                        {
                            extern int kh1_vita_skipblend;
                            extern u32 kh1_vita_skipblend_n;
                            static u32 sb0;
                            if (kh1_vita_skipblend)
                                vlog("kh1-vita: skipblend=%d (diagnostic): %u translucent 3D draws not sent\n",
                                     kh1_vita_skipblend, kh1_vita_skipblend_n - sb0);
                            sb0 = kh1_vita_skipblend_n;
                        }
                        {
                            extern int kh1_vita_shaderstat;
                            void kh1_vita_shaderstat_lines(void (*out)(const char *line));
                            if (kh1_vita_shaderstat)
                                kh1_vita_shaderstat_lines(shaderstat_out);
                        }
                        {
                            extern int kh1_vita_regtile, kh1_vita_regmap;
                            extern u32 kh1_vita_tile_made, kh1_vita_tile_kept, kh1_vita_tile_us, kh1_vita_tile_target;
                            extern u32 kh1_vita_tile_noroom, kh1_vita_tile_peak, kh1_vita_tile_bytes, kh1_vita_tile_binds[4], kh1_vita_tile_mb;
                            static u32 tm0, tk0, tu0, tt0, tn0, tb0[4];
                            if (kh1_vita_tile_made != tm0 || kh1_vita_tile_kept != tk0 || kh1_vita_tile_target != tt0 ||
                                kh1_vita_tile_noroom != tn0) {
                                vlog("kh1-vita: regtile=%d: %u tile textures made (%u ms), %u bound again; %u tiled draws "
                                     "over a target (sampled whole)\n", kh1_vita_regtile, kh1_vita_tile_made - tm0,
                                     (kh1_vita_tile_us - tu0) / 1000, kh1_vita_tile_kept - tk0,
                                     kh1_vita_tile_target - tt0);
                                /* 2026-11-15 (vitagl.c regmap): the binds by kind, the copies held, the binds left with
                                 * the source for lack of room */
                                vlog("kh1-vita: regmap=%d: %u binds of a tile at the origin, %u of another repeat window, %u "
                                     "of a clamp window; the most copies held so far %u, %u KiB of %u MiB now; %u binds "
                                     "found no room (the source bound)\n", kh1_vita_regmap, kh1_vita_tile_binds[1] - tb0[1],
                                     kh1_vita_tile_binds[2] - tb0[2], kh1_vita_tile_binds[3] - tb0[3], kh1_vita_tile_peak,
                                     kh1_vita_tile_bytes >> 10, kh1_vita_tile_mb, kh1_vita_tile_noroom - tn0);
                            }
                            tn0 = kh1_vita_tile_noroom;
                            tb0[1] = kh1_vita_tile_binds[1];
                            tb0[2] = kh1_vita_tile_binds[2];
                            tb0[3] = kh1_vita_tile_binds[3];
                            tm0 = kh1_vita_tile_made;
                            tk0 = kh1_vita_tile_kept;
                            tu0 = kh1_vita_tile_us;
                            tt0 = kh1_vita_tile_target;
                        }
                        {
                            extern int kh1_vita_texswz;
                            extern u32 kh1_vita_texswz_n, kh1_vita_texswz_us;
                            static u32 zn0, zu0;
                            if (kh1_vita_texswz_n != zn0)
                                vlog("kh1-vita: texswz=%d: %u textures stored swizzled (%u ms converting and reordering)\n",
                                     kh1_vita_texswz, kh1_vita_texswz_n - zn0, (kh1_vita_texswz_us - zu0) / 1000);
                            zn0 = kh1_vita_texswz_n;
                            zu0 = kh1_vita_texswz_us;
                        }
                        ln0 = kh1_loose_n;
                        lk0 = kh1_loose_kib;
                        ls0 = kh1_loose_same_n;
                        lsk0 = kh1_loose_same_kib;
                    }
                    us0 = kh1_vita_uni_set;
                    uk0 = kh1_vita_uni_kept;
                    len = snprintf(line, sizeof line, "kh1-vita: gpu passes (submission, begin to end):");
                    for (k = 0; k < 8; k++) {
                        if (kh1_vita_rt_n[k] != rn0[k])
                            len += snprintf(line + len, sizeof line - len, " %s %u ms (%u scenes, %u draws, first draws %u ms),", rn[k],
                                            (kh1_vita_rt_us[k] - ru0[k]) / 1000, kh1_vita_rt_n[k] - rn0[k], kh1_vita_rt_draws[k] - rd0[k],
                                            (kh1_vita_rt_first_us[k] - rf0[k]) / 1000);
                        rf0[k] = kh1_vita_rt_first_us[k];
                        ru0[k] = kh1_vita_rt_us[k];
                        rn0[k] = kh1_vita_rt_n[k];
                        rd0[k] = kh1_vita_rt_draws[k];
                    }
                    vlog("%s\n", line);
                }
            { /* 2026-11-13 (subtime=1, vitagl.c st): the submit by step */
                extern int kh1_vita_subtime;
                extern const u32 kh1_vita_st_count;
                extern const char *const kh1_vita_st_name[];
                extern volatile u32 kh1_vita_st_us[], kh1_vita_st_n[];
                static u32 su0[40], sn0[40];
                if (kh1_vita_subtime) {
                    char line[1600];
                    u32 k;
                    int len = snprintf(line, sizeof line, "kh1-vita: submit steps (subtime=1; us, count):");
                    for (k = 0; k < kh1_vita_st_count && k < 40 && len < (int)sizeof line - 80; k++) {
                        if (kh1_vita_st_n[k] != sn0[k])
                            len += snprintf(line + len, sizeof line - len, " %s %u (%u);", kh1_vita_st_name[k],
                                            kh1_vita_st_us[k] - su0[k], kh1_vita_st_n[k] - sn0[k]);
                        su0[k] = kh1_vita_st_us[k];
                        sn0[k] = kh1_vita_st_n[k];
                    }
                    vlog("%s\n", line);
                    { /* (0.0.149) texture: bind and palette, by part (vitagl.c kh1_vita_tb_us) */
                        extern volatile u32 kh1_vita_tb_us[7], kh1_vita_tb_n[7];
                        static const char *const tbn[7] = {"loose_texture whole", "its GS memory reads",
                                                           "its compares with the kept texels", "its stores",
                                                           "tile_texture", "the palette pointer", "the bind"};
                        static u32 tu0[7], tn0[7];
                        char tl[700];
                        int tlen = snprintf(tl, sizeof tl, "kh1-vita: texture bind by part (us, count):");
                        for (k = 0; k < 7; k++) {
                            tlen += snprintf(tl + tlen, sizeof tl - tlen, " %s %u (%u);", tbn[k], kh1_vita_tb_us[k] - tu0[k],
                                             kh1_vita_tb_n[k] - tn0[k]);
                            tu0[k] = kh1_vita_tb_us[k];
                            tn0[k] = kh1_vita_tb_n[k];
                        }
                        vlog("%s\n", tl);
                    }
                    { /* 2026-11-14: the same by pass, and each pass's GL work in counts (vitagl.c kh1_vita_pc) */
                        extern const u32 kh1_vita_pc_count;
                        extern const char *const kh1_vita_pc_name[];
                        /* (2026-11-16: the steps read by vitagl.c's own row length, kh1_vita_st_count: main.c declared
                         * [9][40] against vitagl.c's [9][ST_N], 31, so every pass past the first read the wrong steps;
                         * docs/road-to-30.md "Housekeeping") */
                        extern volatile u32 kh1_vita_pc[9][21], kh1_vita_stp_us[];
                        static u32 pc0[9][21], sp0[9][40];
                        static const char *const pn[9] = { "display", "Z as colour", "movie", "3D", "slot capture", "off-screen",
                                                           "CLUT pass", "other", "outside a scene" };
                        u32 q, any;
                        for (q = 0; q < 9; q++) {
                            len = snprintf(line, sizeof line, "kh1-vita: pass %s:", pn[q]);
                            for (k = 0, any = 0; k < kh1_vita_pc_count && k < 21; k++) {
                                u32 d = kh1_vita_pc[q][k] - pc0[q][k];
                                pc0[q][k] += d;
                                if (d) len += snprintf(line + len, sizeof line - len, " %u %s,", d, kh1_vita_pc_name[k]), any = 1;
                            }
                            len += snprintf(line + len, sizeof line - len, " steps (us):");
                            for (k = 0; k < kh1_vita_st_count && k < 40 && len < (int)sizeof line - 80; k++) {
                                u32 d = kh1_vita_stp_us[q * kh1_vita_st_count + k] - sp0[q][k];
                                sp0[q][k] += d;
                                if (d) len += snprintf(line + len, sizeof line - len, " %s %u;", kh1_vita_st_name[k], d), any = 1;
                            }
                            if (any) vlog("%s\n", line);
                        }
                    }
                }
            }
            vlog("kh1-vita: gpu waits: %u ms at the frame's start (%u), %u for uploads into targets (%u), %u for CLUT "
                 "readbacks (%u), %u for blits (%u)\n", (kh1_vita_us_finish_at[0] - fat0[0]) / 1000,
                 kh1_vita_finishes_at[0] - nfat0[0], (kh1_vita_us_finish_at[1] - fat0[1]) / 1000,
                 kh1_vita_finishes_at[1] - nfat0[1], (kh1_vita_us_finish_at[2] - fat0[2]) / 1000,
                 kh1_vita_finishes_at[2] - nfat0[2], (kh1_vita_us_finish_at[3] - fat0[3]) / 1000,
                 kh1_vita_finishes_at[3] - nfat0[3]);
            { /* 2026-11-15 (vitagl.c framewait=): the frames submitted while the frame before was still drawing, and the
               * waits for it that were left (they are in the frame's start figure above) */
                extern int kh1_vita_framewait;
                extern volatile u32 kh1_vita_fw_waits[4], kh1_vita_fw_us[4], kh1_vita_fw_inflight, kh1_vita_fw_frames;
                static u32 fw_w0[4], fw_u0[4], fw_i0, fw_f0;
                u32 w[4], us[4], q, fi = kh1_vita_fw_inflight, ff = kh1_vita_fw_frames;
                for (q = 0; q < 4; q++) {
                    w[q] = kh1_vita_fw_waits[q] - fw_w0[q];
                    us[q] = kh1_vita_fw_us[q] - fw_u0[q];
                    fw_w0[q] += w[q];
                    fw_u0[q] += us[q];
                }
                vlog("kh1-vita: framewait=%d: %u frames submitted, %u of them with the frame before still drawing; waits for "
                     "it before a palette fill %u (%u ms), a texture store %u (%u ms), a tile texture %u (%u ms), other %u "
                     "(%u ms)\n", kh1_vita_framewait, ff - fw_f0, fi - fw_i0, w[0], us[0] / 1000, w[1], us[1] / 1000, w[2],
                     us[2] / 1000, w[3], us[3] / 1000);
                {
                    void kh1_vita_gxm_memfree(u32 *vram, u32 *ram);
                    u32 mv, mr;
                    kh1_vita_gxm_memfree(&mv, &mr);
                    vlog("kh1-vita: vitaGL memory free: %u KiB of the GPU's (CDRAM), %u KiB of main\n", mv, mr);
                    {
                        void kh1_vita_gxm_meminfo(void);
                        kh1_vita_gxm_meminfo();
                    }
                }
                fw_i0 = fi;
                fw_f0 = ff;
            }
            { /* session 150: the blocks of uploads into targets that land in a target's pixels, and those outside */
                u32 pin = kh1_vita_pend_in, pout = kh1_vita_pend_out, pnw = kh1_vita_pend_nowait, sw = kh1_vita_scene_waits;
                kh1_vita_pend_in -= pin;
                kh1_vita_pend_out -= pout;
                kh1_vita_pend_nowait -= pnw;
                kh1_vita_scene_waits -= sw;
                vlog("kh1-vita: uploads into targets: %u blocks in a target's pixels, %u outside; %u writes with no wait "
                     "for the GPU; %u waits for one scene (in the gpu waits above)\n", pin, pout, pnw, sw);
                { /* 2026-11-02: the CPU's writes of them (gxm.c pend_write) */
                    u32 us = kh1_vita_pend_us, us0 = kh1_vita_pend_us_start, full = kh1_vita_pend_full, k, r[8];
                    kh1_vita_pend_us -= us;
                    kh1_vita_pend_us_start -= us0;
                    kh1_vita_pend_full -= full;
                    for (k = 0; k < 8; k++) {
                        r[k] = kh1_vita_pend_rt[k];
                        kh1_vita_pend_rt[k] -= r[k];
                    }
                    vlog("kh1-vita: uploads into targets written by the CPU (pendfast=%d): %u ms (%u of it the frame's start flush, waits "
                         "left out); blocks by target: display %u, Z as colour %u, movie %u, 3D %u, slot capture %u, "
                         "off-screen %u, CLUT pass %u, other %u; %u whole\n", kh1_vita_pendfast, us / 1000, us0 / 1000, r[0], r[1], r[2],
                         r[3], r[4], r[5], r[6], r[7], full);
                    { /* 0.0.9 (vitagl.c): pend_write's cost split, 1 whole block in 32 sampled */
                        u32 n = kh1_vita_pend_smp, rd = kh1_vita_pend_smp_read_ns, wr = kh1_vita_pend_smp_write_ns, all = 0;
                        kh1_vita_pend_smp -= n; kh1_vita_pend_smp_read_ns -= rd; kh1_vita_pend_smp_write_ns -= wr;
                        for (k = 0; k < 8; k++) all += r[k];
                        if (n && all)
                            vlog("kh1-vita: pend split (%u sampled): read %u ns, convert+store %u ns a block; all of the flush %u ns a block\n",
                                 n, rd / n, wr / n, (u32)((unsigned long long)us * 1000 / all));
                    }
                }
            }
            { /* 2026-11-14 (vitagl.c pendmemo) */
                extern int kh1_vita_pendmemo;
                extern volatile u32 kh1_vita_pendmemo_hit, kh1_vita_pendmemo_made, kh1_vita_pendmemo_checked, kh1_vita_pendmemo_bad;
                static u32 h0, m0;
                u32 h = kh1_vita_pendmemo_hit, m = kh1_vita_pendmemo_made;
                vlog("kh1-vita: pendmemo=%d: %u uploads into targets took their block list from a kept one, %u lists made; check "
                     "mode (pendmemo=2): %u kept lists compared so far, %u differed\n", kh1_vita_pendmemo, h - h0, m - m0,
                     kh1_vita_pendmemo_checked, kh1_vita_pendmemo_bad);
                h0 = h;
                m0 = m;
            }
            { /* 2026-11-14 (vitagl.c pendsame) */
                extern int kh1_vita_pendsame;
                extern volatile u32 kh1_vita_pendsame_kept, kh1_vita_pendsame_new, kh1_vita_pendsame_forgot,
                    kh1_vita_pendsame_checked, kh1_vita_pendsame_bad, kh1_vita_pendsame_bad_px, kh1_vita_pendsame_kept_rt[8],
                    kh1_vita_pend_site_w[6], kh1_vita_pend_site_k[6], kh1_vita_pend_up_rt[8];
                static u32 k0, n0, f0, kr0[8], sw0[6], sk0[6], up0[8];
                u32 k = kh1_vita_pendsame_kept, n = kh1_vita_pendsame_new, f = kh1_vita_pendsame_forgot, kr[8], sw[6], sk[6], up[8], i;
                for (i = 0; i < 8; i++) {
                    kr[i] = kh1_vita_pendsame_kept_rt[i] - kr0[i];
                    kr0[i] += kr[i];
                    up[i] = kh1_vita_pend_up_rt[i] - up0[i];
                    up0[i] += up[i];
                }
                for (i = 0; i < 6; i++) {
                    sw[i] = kh1_vita_pend_site_w[i] - sw0[i];
                    sw0[i] += sw[i];
                    sk[i] = kh1_vita_pend_site_k[i] - sk0[i];
                    sk0[i] += sk[i];
                }
                vlog("kh1-vita: pendsame=%d: %u pending blocks not written (their target still holds the words: slot capture %u, "
                     "off-screen %u, 3D %u, display %u, other %u), %u written and kept, %u forgotten (drawn over); check mode "
                     "(pendsame=2): %u kept blocks compared with the target so far, %u differed (%u pixels)\n", kh1_vita_pendsame,
                     k - k0, kr[4], kr[5], kr[3], kr[0], kr[1] + kr[2] + kr[6] + kr[7], n - n0, f - f0, kh1_vita_pendsame_checked,
                     kh1_vita_pendsame_bad, kh1_vita_pendsame_bad_px);
                vlog("kh1-vita: target uploads by where they were flushed (blocks written / not written): frame start %u / %u, "
                     "scene begin for its own target %u / %u, scene begin for a target it samples %u / %u, texture bind in a "
                     "scene %u / %u, CLUT readback %u / %u, other %u / %u; uploads by target: slot capture %u, off-screen %u, "
                     "3D %u, display %u, other %u\n", sw[0], sk[0], sw[1], sk[1], sw[2], sk[2], sw[3], sk[3], sw[4], sk[4], sw[5],
                     sk[5], up[4], up[5], up[3], up[0], up[1] + up[2] + up[6] + up[7]);
                k0 = k;
                n0 = n;
                f0 = f;
            }
            { /* 2026-11-15 (vitagl.c upstamp, gsmem.c blk_id) */
                extern int kh1_vita_upstamp;
                extern volatile u32 kh1_vita_upstamp_hit[4], kh1_vita_upstamp_miss[4], kh1_vita_upstamp_checked,
                    kh1_vita_upstamp_bad, kh1_vita_upstamp_missed, kh1_vita_pend_all_us, kh1_vita_pend_all_n;
                static u32 h0[4], m0[4], k0[4], au0, an0;
                u32 h[4], m[4], k[4], i, au = kh1_vita_pend_all_us, an = kh1_vita_pend_all_n;
                for (i = 0; i < 4; i++) {
                    h[i] = kh1_vita_upstamp_hit[i] - h0[i];
                    h0[i] += h[i];
                    m[i] = kh1_vita_upstamp_miss[i] - m0[i];
                    m0[i] += m[i];
                    k[i] = kh1_gsmem_id_kind[i] - k0[i];
                    k0[i] += k[i];
                }
                vlog("kh1-vita: upstamp=%d: %u pending blocks left out by their id with no word read (content hash %u, source "
                     "key %u, store number %u), %u held blocks written with another id (hash %u, source key %u, store number "
                     "%u, none %u); %u flushes of pending blocks took %u ms in all (tests, waits, writes); ids taken at frame "
                     "copies: hash %u, source key %u, store number %u; check mode (upstamp=2) "
                     "so far: %u blocks left out compared with their kept words, %u differed; %u written whose words were the "
                     "kept ones; %u blocks compared at frame copies, %u with the same id and other bytes (last %05x)\n",
                     kh1_vita_upstamp, h[1] + h[2] + h[3], h[1], h[2], h[3], m[0] + m[1] + m[2] + m[3], m[1], m[2], m[3], m[0],
                     an - an0, (au - au0) / 1000, k[1], k[2], k[3], kh1_vita_upstamp_checked, kh1_vita_upstamp_bad, kh1_vita_upstamp_missed,
                     kh1_gsmem_idchk_n, kh1_gsmem_idchk_bad, kh1_gsmem_idchk_bad_b);
                au0 = au;
                an0 = an;
            }
            { /* 2026-11-14 (vitagl.c pendunder) */
                extern int kh1_vita_pendunder;
                extern volatile u32 kh1_vita_pendunder_kept, kh1_vita_pendunder_put, kh1_vita_pendunder_paid,
                    kh1_vita_pendunder_checked, kh1_vita_pendunder_bad, kh1_vita_pendunder_bad_px, kh1_vita_pendunder_marked,
                    kh1_vita_pendunder_left, kh1_vita_pendunder_looks, kh1_vita_pendunder_look_ok;
                static u32 k0, p0, l0, o0;
                u32 k = kh1_vita_pendunder_kept, p = kh1_vita_pendunder_put, l = kh1_vita_pendunder_looks,
                    o = kh1_vita_pendunder_look_ok;
                vlog("kh1-vita: pendunder=%d: %u pending blocks not written under a covering draw that keeps their held bits, "
                     "%u blocks put under such a draw, %u scene begins looked at, %u with a covering first draw; %u written "
                     "after all so far (the draw was not made); check mode (pendunder=2): %u blocks' held bits compared so far, "
                     "%u differed (%u pixels); %u marked blocks read after their scene, %u with a marker pixel left\n",
                     kh1_vita_pendunder, k - k0, p - p0, l - l0, o - o0, kh1_vita_pendunder_paid, kh1_vita_pendunder_checked,
                     kh1_vita_pendunder_bad, kh1_vita_pendunder_bad_px, kh1_vita_pendunder_marked, kh1_vita_pendunder_left);
                k0 = k;
                p0 = p;
                l0 = l;
                o0 = o;
            }
            { /* 2026-11-14 (vitagl.c dls) */
                extern int kh1_vita_dls;
                extern const int kh1_vita_dls_have;
                extern volatile u32 kh1_vita_dls_scenes, kh1_vita_dls_noload, kh1_vita_dls_nostore, kh1_vita_dls_broken;
                extern int kh1_vita_dlsro;
                extern volatile u32 kh1_vita_dls_ro;
                static u32 l0, l1, l2, l3;
                u32 a = kh1_vita_dls_scenes, b = kh1_vita_dls_noload, c = kh1_vita_dls_nostore, d = kh1_vita_dls_ro;
                vlog("kh1-vita: dls=%d%s: %u scenes, %u with no depth load, %u with no depth store; %u so far flushed before "
                     "their end with no store asked; dlsro=%d: %u of the no-store scenes load depth and write none\n",
                     kh1_vita_dls, kh1_vita_dls_have ? "" : " (not in this vitaGL: every scene loads and stores)", a - l0,
                     b - l1, c - l2, kh1_vita_dls_broken, kh1_vita_dlsro, d - l3);
                l0 = a;
                l1 = b;
                l2 = c;
                l3 = d;
            }
            { /* 2026-11-13 (vitagl.c pendskip / pendlazy) */
                extern int kh1_vita_pendlazy, kh1_vita_pendskip;
                extern volatile u32 kh1_vita_pend_skips, kh1_vita_pend_held, kh1_vita_pend_lazy_checked, kh1_vita_pend_lazy_bad,
                    kh1_vita_pend_lazy_changed, kh1_vita_pend_lazy_bad_px;
                u32 sk = kh1_vita_pend_skips, h = kh1_vita_pend_held;
                kh1_vita_pend_held -= h;
                kh1_vita_pend_skips -= sk;
                vlog("kh1-vita: pendskip=%d: %u flushes asked for targets with nothing pending (no walk of the list); pendlazy=%d: "
                     "%u blocks left pending at the frames' starts (summed); check mode (pendlazy=2): %u held blocks compared with "
                     "the frame before so far, %u changed with no new upload, %u of those written before an upload covered them "
                     "again (%u pixels other than the frame-start flush's)\n", kh1_vita_pendskip, sk, kh1_vita_pendlazy, h,
                     kh1_vita_pend_lazy_checked, kh1_vita_pend_lazy_changed, kh1_vita_pend_lazy_bad, kh1_vita_pend_lazy_bad_px);
            }
            { /* 2026-11-01: the writes the GPU did (pendgpu=), and the CPU's waits by the kind of target whose last scene
               * they waited for */
                static const char *const kn[KH1_RT_COUNT] = { "display", "Z as colour", "movie", "3D target",
                                                              "slot capture", "off-screen", "CLUT pass", "other" };
                char line[512];
                u32 k, any = 0;
                u32 pn = kh1_vita_put_n, pb = kh1_vita_put_blocks;
                int len;
                kh1_vita_put_n -= pn;
                kh1_vita_put_blocks -= pb;
                len = snprintf(line, sizeof line, "kh1-vita: uploads into targets the GPU wrote (pendgpu=%d): %u (%u blocks); "
                               "the CPU's waits by the target waited for:", kh1_vita_pendgpu, pn, pb);
                for (k = 0; k < KH1_RT_COUNT; k++) {
                    u32 n = kh1_vita_pend_waits[k], us = kh1_vita_pend_wait_us[k];
                    kh1_vita_pend_waits[k] -= n;
                    kh1_vita_pend_wait_us[k] -= us;
                    if (n) len += snprintf(line + len, sizeof line - len, "%s %s %u (%u ms)", any++ ? "," : "", kn[k], n,
                                           us / 1000);
                }
                vlog("%s%s\n", line, any ? "" : " none");
            }
            /* the rest of the 2 s (less the vblank wait) is the game and the GS model's chain walk */
            vlog("kh1-vita: cpu: %u ms recording, %u ms the frame's commands (the submit in it), %u ms present; "
                 "slowest frame %u.%u ms\n", (us_record - rec0) / 1000, (us_frame - frame0) / 1000,
                 (us_draw - draw0) / 1000, us_worst / 1000, us_worst / 100 % 10);
            us_worst = 0;
            /* session 137v: of the rest, the VU1 programs (the kicks they hand on included, then alone) */
            vlog("kh1-vita: vu1: %u ms in programs, %u ms of it passing their kicks on\n", (kh1_vu1_us - vu0) / 1000,
                 (kh1_vu1_kick_us - kick0) / 1000);
            { /* session 147: the programs that took the most of it, and their time per instruction pair */
                /* each program's counts read once, the window's share taken from those same reads and kept as the next
                 * window's start (#242: the counts only grow now, vu1.c's pairs_since, so a difference is the window's,
                 * a u32's own wrap included) */
                static u32 p_us[KH1_VU1_PROGS], p_runs[KH1_VU1_PROGS], p_pairs[KH1_VU1_PROGS];
                u32 d[KH1_VU1_PROGS], dr[KH1_VU1_PROGS], dp[KH1_VU1_PROGS], us, runs, pairs, k;
                int nums[KH1_VU1_PROGS], i, num, best;
                char line[512];
                int len = snprintf(line, sizeof line, "kh1-vita: vu1 programs:");
                for (i = 0; i < KH1_VU1_PROGS; i++) {
                    d[i] = dr[i] = dp[i] = 0;
                    if (!kh1_vu1_prog_stats(i, &num, &us, &runs, &pairs)) continue;
                    nums[i] = num;
                    d[i] = us - p_us[i];
                    dr[i] = runs - p_runs[i];
                    dp[i] = pairs - p_pairs[i];
                    p_us[i] = us;
                    p_runs[i] = runs;
                    p_pairs[i] = pairs;
                }
                for (k = 0; k < KH1_VU1_PROGS; k++) { /* stage 0: every program over 1 ms */
                    best = -1;
                    for (i = 0; i < KH1_VU1_PROGS; i++)
                        if (d[i] && (best < 0 || d[i] > d[best])) best = i;
                    if (best < 0 || d[best] < 1000) break;
                    len += snprintf(line + len, sizeof line - len, "%s P%d %u ms (%u runs, %u K pairs, %u ns a pair)",
                                    k ? "," : "", nums[best], d[best] / 1000, dr[best], dp[best] >> 10,
                                    dp[best] ? (u32)((u64)d[best] * 1000 / dp[best]) : 0);
                    d[best] = 0;
                }
                vlog("%s\n", line);
            }
            { /* 2026-11-11 (vu1-rest): the runs the VU1 interpreter still ran this window, and why */
                KH1Vu1Stats v;
                kh1_vu1_stats(&v);
                if (v.runs)
                    vlog("kh1-vita: vu1 runs: %u, %u as C, %u interpreted (%u pairs; %u no translated program, %u an entry "
                         "with no C, %u after a lost JR; first micro %08x %08x from %03x)\n", v.runs, v.tr_runs, v.in_runs,
                         v.in_pairs, v.in_noprog, v.in_noentry, v.in_lost, v.in_first[0], v.in_first[1], v.in_first[2]);
            }
            { /* 0.0.29 (dmawalk.c grid_of): the map grid's chains, what the native grid would take over */
                extern u32 kh1_grid_sends[3], kh1_grid_cells[3], kh1_grid_qw[3], kh1_grid_batches[3], kh1_grid_tex[3],
                    kh1_grid_us[3];
                static const char *const gn[3] = { "P0 (unfogged mesh A)", "P2 (fogged mesh A)", "P3 (mesh B)" };
                static u32 s0[3], c0[3], q0[3], b0[3], t0[3], u0[3];
                char line[512];
                int len = snprintf(line, sizeof line, "kh1-vita: grid chains (native-plan stage 6):"), g;
                for (g = 0; g < 3; g++) {
                    len += snprintf(line + len, sizeof line - len, "%s %s %u ms, %u sends, %u cells, %u batches, %u textures, "
                                    "%u KiB", g ? ";" : "", gn[g], (kh1_grid_us[g] - u0[g]) / 1000, kh1_grid_sends[g] - s0[g],
                                    kh1_grid_cells[g] - c0[g], kh1_grid_batches[g] - b0[g], kh1_grid_tex[g] - t0[g],
                                    (kh1_grid_qw[g] - q0[g]) >> 6);
                    s0[g] = kh1_grid_sends[g];
                    c0[g] = kh1_grid_cells[g];
                    q0[g] = kh1_grid_qw[g];
                    b0[g] = kh1_grid_batches[g];
                    t0[g] = kh1_grid_tex[g];
                    u0[g] = kh1_grid_us[g];
                }
                vlog("%s\n", line);
            }
            { /* 0.0.30 (natgrid.h): the cells replayed */
                extern int kh1_natgrid;
                extern u32 kh1_natgrid_replayed, kh1_natgrid_rbatches, kh1_natgrid_walked, kh1_natgrid_recorded,
                    kh1_natgrid_unkept, kh1_natgrid_changed, kh1_natgrid_gone, kh1_natgrid_notready, kh1_natgrid_resets;
                static u32 g0[9];
                u32 g[9];
                int q;
                g[0] = kh1_natgrid_replayed;
                g[1] = kh1_natgrid_rbatches;
                g[2] = kh1_natgrid_walked;
                g[3] = kh1_natgrid_recorded;
                g[4] = kh1_natgrid_unkept;
                g[5] = kh1_natgrid_changed;
                g[6] = kh1_natgrid_gone;
                g[7] = kh1_natgrid_notready;
                g[8] = kh1_natgrid_resets;
                extern u32 kh1_natgrid_runs;
                static u32 r0;
                vlog("kh1-vita: natgrid=%d: %u map cells replayed (%u batches, %u payloads); %u walked, %u of them kept, %u not; kept cells "
                     "walked: %u changed, %u an entry gone, %u P0 not ready; %u resets\n", kh1_natgrid, g[0] - g0[0],
                     g[1] - g0[1], kh1_natgrid_runs - r0, g[2] - g0[2], g[3] - g0[3], g[4] - g0[4], g[5] - g0[5], g[6] - g0[6], g[7] - g0[7],
                     g[8] - g0[8]);
                for (q = 0; q < 9; q++) g0[q] = g[q];
                r0 = kh1_natgrid_runs;
                { /* 0.0.44 (natgrid.h kh1_natgrid_sort): the opaque chain's replayed batches grouped by texture state */
                    static u32 f0, gr0, b0, d0;
                    vlog("kh1-vita: natgridsort=%d: %u flushes, %u batches handed on in %u texture states (the cells had %u "
                         "texture packets)\n", kh1_natgrid_sort, kh1_natgrid_sflush - f0, kh1_natgrid_sbatches - b0,
                         kh1_natgrid_sgroups - gr0, kh1_natgrid_sdirects - d0);
                    f0 = kh1_natgrid_sflush;
                    gr0 = kh1_natgrid_sgroups;
                    b0 = kh1_natgrid_sbatches;
                    d0 = kh1_natgrid_sdirects;
                }
                {
                    static u32 ph, pm, pb, mh, mm;
                    u32 a = kh1_natgrid_plan_hits, b = kh1_natgrid_plan_made, c = kh1_natgrid_plan_batches;
                    u32 d = kh1_natgrid_material_hits, e = kh1_natgrid_material_made;
                    vlog("kh1-vita: natgridplan=%d: %u plans reused, %u built, %u batch orders reused; materials %u reused, %u interned\n",
                         kh1_natgrid_plan, a - ph, b - pm, c - pb, d - mh, e - mm);
                    ph = a; pm = b; pb = c; mh = d; mm = e;
                }
                { /* 2026-11-15 (natgrid.h kh1_natgrid_memo): P0's chain from the list kept for the same cells */
                    static u32 p[10];
                    u32 c[10], k;
                    c[0] = kh1_natgrid_memo_hits; c[1] = kh1_natgrid_memo_cells; c[2] = kh1_natgrid_memo_batches;
                    c[3] = kh1_natgrid_memo_made;
                    for (k = 0; k < 4; k++) c[4 + k] = kh1_natgrid_memo_miss[k];
                    c[8] = kh1_natgrid_memo_chk; c[9] = kh1_natgrid_memo_bad;
                    vlog("kh1-vita: natgridmemo=%d: %u P0 chains handed on from a kept list (%u cells, %u batches), %u lists "
                         "kept; replayed instead: %u no list for the cells, %u a stale list, %u a cell's words changed, %u "
                         "P0 not ready; check mode: %u compared, %u differed\n",
                         kh1_natgrid_memo, c[0] - p[0], c[1] - p[1], c[2] - p[2], c[3] - p[3], c[4] - p[4], c[5] - p[5],
                         c[6] - p[6], c[7] - p[7], c[8] - p[8], c[9] - p[9]);
                    for (k = 0; k < 10; k++) p[k] = c[k];
                }
                { /* 0.0.51 (natgrid.c "a cell checked once"): replays from the pinned entries */
                    static u32 ph0, pm0, pb0;
                    extern int kh1_dma_natgrid3;
                    static u32 hd0;
                    vlog("kh1-vita: natgridpin=%d natgrid3=%d: %u cells replayed from their pinned entries (no lookup or hash a "
                         "batch), %u pinned after the lookups, %u differing in check mode; %u P2 / P3 cells walked for a batch "
                         "outside the z planes\n", kh1_natgrid_pin, kh1_dma_natgrid3, kh1_natgrid_pinhits - ph0,
                         kh1_natgrid_pinmade - pm0, kh1_natgrid_pinbad - pb0, kh1_natgrid_hidden - hd0);
                    hd0 = kh1_natgrid_hidden;
                    { /* 0.0.59 (natgrid.c natgridmerge, the replay's parts) */
                        static u32 mc0, md0, mr0, u0[3], hd0, hs0;
                        static u32 ps0;
                        vlog("kh1-vita: natgridhash=%d: %u cell hashes taken, %u left out; natgridchain=%d: %u cells with "
                             "no entry check\n", kh1_natgrid_hashn, kh1_natgrid_hashdone - hd0, kh1_natgrid_hashskip - hs0,
                             kh1_natgrid_chain, kh1_natgrid_pinskip - ps0);
                        ps0 = kh1_natgrid_pinskip;
                        hd0 = kh1_natgrid_hashdone;
                        hs0 = kh1_natgrid_hashskip;
                        vlog("kh1-vita: natgridpld=%d natgridmerge=%d: %u P2 / P3 cells joined to the run before, %u texture packets not "
                             "handed again, %u runs; the replay's parts: checks ~%u ms, hand-offs ~%u ms (1 cell in 4 timed, "
                             "x4), flushes and runs %u ms\n", kh1_natgrid_pld, kh1_natgrid_merge, kh1_natgrid_mcells - mc0,
                             kh1_natgrid_mdirects - md0, kh1_natgrid_mruns - mr0, (kh1_natgrid_us[0] - u0[0]) * 4 / 1000,
                             (kh1_natgrid_us[1] - u0[1]) * 4 / 1000, (kh1_natgrid_us[2] - u0[2]) / 1000);
                        mc0 = kh1_natgrid_mcells;
                        md0 = kh1_natgrid_mdirects;
                        mr0 = kh1_natgrid_mruns;
                        memcpy(u0, kh1_natgrid_us, sizeof u0);
                    }
                    ph0 = kh1_natgrid_pinhits;
                    pm0 = kh1_natgrid_pinmade;
                    pb0 = kh1_natgrid_pinbad;
                }
                { /* 0.0.37 (dmawalk.c natgridref): the replays' DIRECT qwords by reference, and the worker's uploads of them */
                    extern int kh1_dma_natgridref;
                    extern u32 kh1_dma_ngref_ops, kh1_dma_ngref_qw, kh1_gsmem_stable_n, kh1_gsmem_stable_new,
                        kh1_gsmem_stable_hashes;
                    static u32 o0, w0, n0, e0, h0;
                    vlog("kh1-vita: natgridref=%d: %u DIRECTs by reference (%u KiB not copied); their uploads %u, %u of them new "
                         "bytes, %u hashed\n", kh1_dma_natgridref, kh1_dma_ngref_ops - o0, (kh1_dma_ngref_qw - w0) / 64,
                         kh1_gsmem_stable_n - n0, kh1_gsmem_stable_new - e0, kh1_gsmem_stable_hashes - h0);
                    o0 = kh1_dma_ngref_ops;
                    w0 = kh1_dma_ngref_qw;
                    n0 = kh1_gsmem_stable_n;
                    e0 = kh1_gsmem_stable_new;
                    h0 = kh1_gsmem_stable_hashes;
                }
            }
            if (kh1_vita_gputime) { /* 2026-10-31: the scenes' GPU time (gxm.c), by target kind */
                static const char *const kn[KH1_GT_KINDS] = { "display", "Z as colour", "movie", "3D target", "slot capture",
                                                              "off-screen", "CLUT pass", "other", "?" };
                static u32 us0[KH1_GT_KINDS], n0[KH1_GT_KINDS], sus0, sn0, polls0;
                char line[512];
                u32 i, all = 0;
                int len;
                for (i = 0; i < KH1_GT_KINDS; i++) all += kh1_vita_gt_us[i] - us0[i];
                len = snprintf(line, sizeof line, "kh1-vita: gpu time: %u ms busy;", all / 1000);
                for (i = 0; i < KH1_GT_KINDS; i++) {
                    if (kh1_vita_gt_n[i] != n0[i])
                        len += snprintf(line + len, sizeof line - len, " %s %u ms (%u scenes),", kn[i],
                                        (kh1_vita_gt_us[i] - us0[i]) / 1000, kh1_vita_gt_n[i] - n0[i]);
                    us0[i] = kh1_vita_gt_us[i];
                    n0[i] = kh1_vita_gt_n[i];
                }
                vlog("%s of them %u ms in %u scenes of 1-2 draws; %u polls\n", line, (kh1_vita_gt_small_us - sus0) / 1000,
                     kh1_vita_gt_small_n - sn0, kh1_vita_gt_polls - polls0);
                { /* 0.0.14 (vitagl.c): the time the GPU had a scene queued, from its fence */
                    extern volatile u32 kh1_vita_gpu_busy_us;
                    static u32 b0;
                    extern volatile u32 kh1_vita_gt_lumped;
                    static u32 l0;
                    vlog("kh1-vita: gpu busy: %u ms of the window with work queued (fence poll every 0.1 ms); %u scenes "
                         "seen done together with others (their time split evenly)\n",
                         (kh1_vita_gpu_busy_us - b0) / 1000, kh1_vita_gt_lumped - l0);
                    b0 = kh1_vita_gpu_busy_us;
                    l0 = kh1_vita_gt_lumped;
                }
                sus0 = kh1_vita_gt_small_us;
                sn0 = kh1_vita_gt_small_n;
                polls0 = kh1_vita_gt_polls;
            }
            if (kh1_dma_native) { /* the native renderer (docs/native-renderer.md) */
                static u32 n0, d0, t0, v0, m0, h0, h13, f0, fu0, g0, j0;
                vlog("kh1-vita: native renderer: %u runs drawn by the GPU's transform, %u draws, %u triangles; P13 %u vertices "
                     "(%u summed on the CPU, %u two-bone ones by the GPU); handing them to the GS worker %u ms (P13's %u ms; the rest of each program's "
                     "time is its parse); %u P13 runs not parsed (cache hits included: natvb13's line; %u ms); natjoin=%d: %u of the draws joined into the one before\n", kh1_vu1_drawn - n0, kh1_pipes_nat_draws - d0, kh1_pipes_nat_tris - t0,
                     kh1_vu1_nd13_verts - v0, kh1_vu1_nd13_multi - m0, kh1_vu1_nd13_gpu2 - g0, (kh1_vu1_nd_hand_us - h0) / 1000,
                     (kh1_vu1_nd13_hand_us - h13) / 1000, kh1_vu1_nd13_fail - f0, (kh1_vu1_nd13_fail_us - fu0) / 1000,
                     kh1_cmd_natjoin, kh1_cmd_nat_joins - j0);
                j0 = kh1_cmd_nat_joins;
                { /* 0.0.10: P13's time split (vu1.c start_run, sampled runs) */
                    static u32 pf0, pp0, pb0, r0, ma0, i0, q0, wr0, wf0, wq0, wu0, d0, c0;
                    if (kh1_vu1_p13_wruns != wr0)
                        vlog("kh1-vita: P13 on the GS worker (natp13w=1): %u runs parsed there in %u ms, %u failed (draw dropped), "
                             "%u KiB of VU qwords copied for them; the game thread's side %u ms walking, %u ms copying\n",
                             kh1_vu1_p13_wruns - wr0, (kh1_vu1_p13_w_us - wu0) / 1000, kh1_vu1_p13_wfail - wf0,
                             (kh1_vu1_p13_wqw - wq0) / 64, (kh1_vu1_p13_dry_us - d0) / 1000, (kh1_vu1_p13_copy_us - c0) / 1000);
                    d0 = kh1_vu1_p13_dry_us;
                    c0 = kh1_vu1_p13_copy_us;
                    wr0 = kh1_vu1_p13_wruns;
                    wf0 = kh1_vu1_p13_wfail;
                    wq0 = kh1_vu1_p13_wqw;
                    wu0 = kh1_vu1_p13_w_us;
                    if (kh1_vu1_p13_flush_us != pf0 || kh1_vu1_p13_parse_us != pp0)
                        vlog("kh1-vita: P13 split: %u ms writing the held unpacks into VU memory, %u ms nd_13 (its hand-off in it); "
                             "%u runs (parsed in %u ms of it), %u matrices, %u inverses, %u reference products\n",
                             (kh1_vu1_p13_flush_us - pf0) / 1000, (kh1_vu1_p13_parse_us - pp0) / 1000,
                             kh1_vu1_nd13_runs - r0, (kh1_vu1_p13_build_us - pb0) / 1000, kh1_vu1_nd13_mats - ma0, kh1_vu1_nd13_invs - i0, kh1_vu1_nd13_qs - q0);
                    r0 = kh1_vu1_nd13_runs;
                    ma0 = kh1_vu1_nd13_mats;
                    i0 = kh1_vu1_nd13_invs;
                    q0 = kh1_vu1_nd13_qs;
                    pf0 = kh1_vu1_p13_flush_us;
                    pp0 = kh1_vu1_p13_parse_us;
                    pb0 = kh1_vu1_p13_build_us;
                }
                { /* 2026-11-04: the Gummi engine's C0 / C1 runs as native draws (natgummi=) */
                    static u32 gn0, gf0;
                    if (kh1_vu1_nd_gum != gn0 || kh1_vu1_nd_gum_fail != gf0)
                        vlog("kh1-vita: natgummi=%d: %u C0 / C1 runs drawn natively, %u given back to the program\n", kh1_vu1_draw_gum,
                             kh1_vu1_nd_gum - gn0, kh1_vu1_nd_gum_fail - gf0);
                    gn0 = kh1_vu1_nd_gum;
                    gf0 = kh1_vu1_nd_gum_fail;
                }
                { /* 2026-11-09: C3 (P103) as native draws (natgummi3=) */
                    static u32 g3n0, g3b0[4];
                    u32 i, back = 0;
                    for (i = 0; i < 4; i++) back += kh1_vu1_nd_gum3_back[i] - g3b0[i];
                    if (kh1_vu1_nd_gum3 != g3n0 || back)
                        vlog("kh1-vita: natgummi3=%d: %u C3 runs drawn natively, %u given back to the program (routines %u, counts or "
                             "primitive %u, room %u, entry %u)\n", kh1_vu1_draw_gum3, kh1_vu1_nd_gum3 - g3n0, back,
                             kh1_vu1_nd_gum3_back[0] - g3b0[0], kh1_vu1_nd_gum3_back[1] - g3b0[1], kh1_vu1_nd_gum3_back[2] - g3b0[2],
                             kh1_vu1_nd_gum3_back[3] - g3b0[3]);
                    g3n0 = kh1_vu1_nd_gum3;
                    for (i = 0; i < 4; i++) g3b0[i] = kh1_vu1_nd_gum3_back[i];
                }
                { /* 2026-11-12: the Gummi batches drawn from their GPU entries (natgummivb=) */
                    static u32 h0, m0, n0, l0, s0, w0[6];
                    extern int kh1_natvbgum_more, kh1_natvbgum_cb; /* (#198, #279) */
                    u32 i;
                    if (kh1_natvbgum_hits != h0 || kh1_natvbgum_made != m0 || kh1_natvbgum_not != n0)
                        vlog("kh1-vita: natgummivb=%d gummore=%d gumcb=%d: %u Gummi batches from their GPU entries, %u entries made, %u not "
                             "cacheable (scroll %u, key %u, index %u, blocks %u, size %u, lists %u), %u parsed for their lights, %u stale\n",
                             kh1_natvbgum, kh1_natvbgum_more, kh1_natvbgum_cb, kh1_natvbgum_hits - h0, kh1_natvbgum_made - m0, kh1_natvbgum_not - n0,
                             kh1_natvbgum_notw[0] - w0[0], kh1_natvbgum_notw[1] - w0[1], kh1_natvbgum_notw[2] - w0[2],
                             kh1_natvbgum_notw[3] - w0[3], kh1_natvbgum_notw[4] - w0[4], kh1_natvbgum_notw[5] - w0[5],
                             kh1_natvbgum_light - l0, kh1_natvbgum_stale - s0);
                    for (i = 0; i < 6; i++) w0[i] = kh1_natvbgum_notw[i];
                    h0 = kh1_natvbgum_hits;
                    m0 = kh1_natvbgum_made;
                    n0 = kh1_natvbgum_not;
                    l0 = kh1_natvbgum_light;
                    s0 = kh1_natvbgum_stale;
                }
                { /* #183 (docs/tt-room10-walks.md; gumparts=1, opt-in): the Gummi batch runs' time by part */
                    extern int kh1_vu1_gumparts;
                    extern u32 kh1_vu1_gum_us[5], kh1_vu1_gum_n[5], kh1_vu1_gum_hqw;
                    static u32 gu0[5], gn0[5], gq0;
                    if (kh1_vu1_gumparts) {
                        vlog("kh1-vita: gumparts=1: Gummi batch runs (1 in 8 timed): %u ms the command list's check, %u the "
                             "hash and lookup (%u lookups, %u K qwords hashed), %u the hits' hand-over (%u hits), %u the parses "
                             "(%u), %u given back (%u)\n",
                             (kh1_vu1_gum_us[0] - gu0[0]) / 1000, (kh1_vu1_gum_us[1] - gu0[1]) / 1000,
                             kh1_vu1_gum_n[1] - gn0[1], (kh1_vu1_gum_hqw - gq0) >> 10, (kh1_vu1_gum_us[2] - gu0[2]) / 1000,
                             kh1_vu1_gum_n[2] - gn0[2], (kh1_vu1_gum_us[3] - gu0[3]) / 1000, kh1_vu1_gum_n[3] - gn0[3],
                             (kh1_vu1_gum_us[4] - gu0[4]) / 1000, kh1_vu1_gum_n[4] - gn0[4]);
                        memcpy(gu0, kh1_vu1_gum_us, sizeof gu0);
                        memcpy(gn0, kh1_vu1_gum_n, sizeof gn0);
                        gq0 = kh1_vu1_gum_hqw;
                        { /* #211: by program and entry, the Gummi runs by path, a hit's parts */
                            extern void kh1_vu1_gumvpc_line(char *b, u32 cap);
                            static char vb[2048];
                            kh1_vu1_gumvpc_line(vb, sizeof vb);
                            vlog("kh1-vita: gumparts=1 by entry: %s\n", vb);
                        }
                    }
                }
                { /* #211 (docs/tt-room10-walks.md "#211"; gumknown=): the Gummi batches' kept verdicts */
                    extern int kh1_vu1_gumknown;
                    extern u32 kh1_vu1_gk_n[7];
                    static u32 k0[7];
                    if (kh1_vu1_gk_n[0] + kh1_vu1_gk_n[1] != k0[0] + k0[1])
                        vlog("kh1-vita: gumknown=%d: %u Gummi batch runs took a kept verdict (no walk; %u of them a scroll "
                             "slot's), %u walked (%u verdicts kept, %u not: more routine slots); check mode: %u compared, %u "
                             "differ\n", kh1_vu1_gumknown, kh1_vu1_gk_n[0] - k0[0], kh1_vu1_gk_n[6] - k0[6],
                             kh1_vu1_gk_n[1] - k0[1], kh1_vu1_gk_n[2] - k0[2], kh1_vu1_gk_n[3] - k0[3],
                             kh1_vu1_gk_n[4] - k0[4], kh1_vu1_gk_n[5] - k0[5]);
                    memcpy(k0, kh1_vu1_gk_n, sizeof k0);
                }
                { /* #280 (gumcall=): Gummi batches' CALLed chains replayed */
                    extern int kh1_dma_gumcall;
                    extern u32 kh1_dma_gc_n[10];
                    static u32 c0[8];
                    u32 cd[8], q;
                    for (q = 0; q < 8; q++) cd[q] = kh1_dma_gc_n[q] - c0[q];
                    if (cd[0] + cd[1] + cd[2] + cd[4])
                        vlog("kh1-vita: gumcall=%d: %u CALLed chains replayed without the walk (%u codes), %u recorded, %u "
                             "not recordable, %u records found changed; check mode: %u compared, %u walks' calls differ from "
                             "the record, %u states after them differ\n", kh1_dma_gumcall, cd[0], cd[7], cd[1], cd[2], cd[3], cd[4], cd[5],
                             cd[6]);
                    memcpy(c0, kh1_dma_gc_n, sizeof c0);
                }
                { /* #295 (gumfast=): gumcall stage 2 */
                    extern int kh1_dma_gumfast;
                    extern u32 kh1_dma_gf_n[5];
                    static u32 f0[5];
                    u32 fd[5], q;
                    for (q = 0; q < 5; q++) fd[q] = kh1_dma_gf_n[q] - f0[q];
                    if (fd[0] + fd[1] + fd[4])
                        vlog("kh1-vita: gumfast=%d: %u replays in one call; code words compared %u times, %u not (kept); "
                             "check mode: %u kept compared, %u differ\n", kh1_dma_gumfast, fd[4], fd[0], fd[1], fd[2], fd[3]);
                    memcpy(f0, kh1_dma_gf_n, sizeof f0);
                }
                { /* #295 part 2 (gumfast bit 16): the replayed batches' slots on their records */
                    extern u32 kh1_vu1_gm_n[7];
                    static u32 m0[7];
                    u32 md[7], q;
                    for (q = 0; q < 7; q++) md[q] = kh1_vu1_gm_n[q] - m0[q];
                    if (md[0] + md[1])
                        vlog("kh1-vita: gumfast records: %u batches found their key slot on the record (%u keyed anew), "
                             "%u their verdict slot, %u routine slots read straight; check mode: %u compared, %u differ; "
                             "pool full %u\n", md[0], md[1], md[2], md[3], md[4], md[5], md[6]);
                    memcpy(m0, kh1_vu1_gm_n, sizeof m0);
                }
                { /* #278 (docs/tt-room10-walks.md "#278"; gumhash=): a known Gummi batch's hash kept between full ones */
                    extern int kh1_vu1_gumhash;
                    extern u32 kh1_vu1_ghash_n[8];
                    static u32 h0[8];
                    u32 hd[8], q;
                    for (q = 0; q < 8; q++) hd[q] = kh1_vu1_ghash_n[q] - h0[q];
                    if (hd[0] + hd[1] + hd[2])
                        vlog("kh1-vita: gumhash=%d: %u Gummi batch hashes taken (%u first sightings, %u after a load, %u of "
                             "batches seen changed), %u kept; %u batches seen changed; check mode: %u kept compared, %u "
                             "differ\n", kh1_vu1_gumhash, hd[0], hd[5], hd[6], hd[7], hd[1], hd[4], hd[2], hd[3]);
                    memcpy(h0, kh1_vu1_ghash_n, sizeof h0);
                }
                { /* #249 (docs/tt-room10-walks.md "#249"; gumhand=): a Gummi hit's matrices kept from the hit before */
                    extern int kh1_vu1_gumhand;
                    extern u32 kh1_vu1_gh_n[8];
                    extern void kh1_vu1_gumhand_line(char *b, u32 cap, int delta);
                    static u32 g0;
                    static char hb[512];
                    if (kh1_vu1_gh_n[0] != g0) {
                        g0 = kh1_vu1_gh_n[0];
                        kh1_vu1_gumhand_line(hb, sizeof hb, 1);
                        vlog("kh1-vita: gumhand=%d: %s\n", kh1_vu1_gumhand, hb);
                    }
                }
                { /* #196 (docs/tt-room10-walks.md "F1"; gumskip=): the Gummi batch runs drawn without their VU memory fills */
                    extern int kh1_vu1_gumskip;
                    extern u32 kh1_vu1_gs_hits, kh1_vu1_gs_qw, kh1_vu1_gs_nocover, kh1_vu1_gs_held, kh1_vu1_gs_chk,
                        kh1_vu1_gs_bad;
                    static u32 sh0, sq0, sn0, sl0, sc0, sb0;
                    if (kh1_vu1_gs_held != sl0)
                        vlog("kh1-vita: gumskip=%d: %u Gummi batch runs found their unpacks held, %u drawn without their VU "
                             "memory fills (%u K qwords not written), %u not covered by them; check mode: %u runs made both "
                             "ways, %u differ\n", kh1_vu1_gumskip, kh1_vu1_gs_held - sl0, kh1_vu1_gs_hits - sh0,
                             (kh1_vu1_gs_qw - sq0) >> 10, kh1_vu1_gs_nocover - sn0, kh1_vu1_gs_chk - sc0,
                             kh1_vu1_gs_bad - sb0);
                    sh0 = kh1_vu1_gs_hits;
                    sq0 = kh1_vu1_gs_qw;
                    sn0 = kh1_vu1_gs_nocover;
                    sl0 = kh1_vu1_gs_held;
                    sc0 = kh1_vu1_gs_chk;
                    sb0 = kh1_vu1_gs_bad;
                }
                { /* #241 (docs/tt-room10-walks.md "#241"; gumparts=1, opt-in): #206's reason count for the window, why a
                   * natgummivb hit took the old path (its fills written) instead of being drawn from its held unpacks */
                    extern int kh1_vu1_gumparts, kh1_vu1_gumskip;
                    extern u32 kh1_vu1_gs_why[9], kh1_vu1_gs_pieces, kh1_vu1_nc_most, kh1_vu1_gs_held;
                    static u32 y0[9], yp0, yl0;
                    u32 d[9], n = 0, i;
                    for (i = 0; i < 9; i++) n += d[i] = kh1_vu1_gs_why[i] - y0[i];
                    if (kh1_vu1_gumparts && kh1_vu1_gumskip && kh1_vu1_gs_held != yl0)
                        vlog("kh1-vita: gumskip=%d why: %u hits with their fills: masked unpack held but not taken %u; not "
                             "held: in pieces %u, queue full %u, other %u; written before the run: a later unpack and the "
                             "queue full %u, a later unpack not held %u, the send's end %u, natcall's owed %u, other %u; %u "
                             "masked unpacks in pieces; at most %u unpacks held (the run so far)\n", kh1_vu1_gumskip, n, d[0],
                             d[1], d[2], d[3], d[4], d[5], d[6], d[8], d[7], kh1_vu1_gs_pieces - yp0, kh1_vu1_nc_most);
                    memcpy(y0, kh1_vu1_gs_why, sizeof y0);
                    yp0 = kh1_vu1_gs_pieces;
                    yl0 = kh1_vu1_gs_held;
                }
                { /* 2026-11-01: natchain's reads (docs/native-plan.md "Records straight from the chain") */
                    static u32 cr0, cq0, cf0;
                    vlog("kh1-vita: natchain=%d: %u runs read from the chain (%u K qwords not unpacked into VU memory), "
                         "%u held unpacks written late; feeds and hand-offs timed %s\n", kh1_vu1_natchain,
                         kh1_vu1_nc_runs - cr0, (kh1_vu1_nc_qw - cq0) / 1000, kh1_vu1_nc_flushed - cf0,
                         kh1_vu1_natchain ? "1 in 8" : "every one");
                    cr0 = kh1_vu1_nc_runs;
                    cq0 = kh1_vu1_nc_qw;
                    cf0 = kh1_vu1_nc_flushed;
                }
                { /* 2026-11-07: stage 5 (docs/native-plan.md "Stage 5"): the mesh chains without the walk, P13's owed unpacks,
                   * the check mode; and renderer B's VIF1 sends by kind, their walk and the VU1 programs' time in it */
                    extern u32 kh1_dma_nc_chains, kh1_dma_nc_packets, kh1_dma_nc_checked, kh1_dma_nc_bad, kh1_dma_nc_big;
                    extern u32 kh1_dma_b_n[3], kh1_dma_b_us[3], kh1_dma_b_vu[3], kh1_dma_nc_refused[5];
                    static u32 n0, p0, o0, s0, q0, k0, d0, g0, bn0[3], bu0[3], bv0[3], r0[5];
                    vlog("kh1-vita: natcall=%d: %u mesh chains (%u packets) handed to VU1 without the walk (walked: %u / %u / %u / "
                         "%u / %u by reason); %u P13 unpacks owed, %u of them never written (%u K qwords); check mode: %u chains "
                         "compared, %u differed, %u too big\n",
                         kh1_vu1_natcall, kh1_dma_nc_chains - n0, kh1_dma_nc_packets - p0, kh1_dma_nc_refused[0] - r0[0],
                         kh1_dma_nc_refused[1] - r0[1], kh1_dma_nc_refused[2] - r0[2], kh1_dma_nc_refused[3] - r0[3],
                         kh1_dma_nc_refused[4] - r0[4], kh1_vu1_nc_owed - o0,
                         kh1_vu1_nc_saved - s0, (kh1_vu1_nc_saved_qw - q0) / 1000, kh1_dma_nc_checked - k0,
                         kh1_dma_nc_bad - d0, kh1_dma_nc_big - g0);
                    memcpy(r0, kh1_dma_nc_refused, sizeof r0);
                    { /* 2026-11-08: natone (vu1.c kh1_vu1_bdraw) */
                        extern u32 kh1_dma_one_checked, kh1_dma_one_bad, kh1_dma_one_big;
                        static u32 c0, k0, p0, q0[4], m0, mc0, oc0, ob0, og0;
                        vlog("kh1-vita: natone=%d: %u mesh chains (%u packets) handed over as one, %u kept; sent per packet: "
                             "%u none kept, %u an entry gone or changed, %u the VU's state; %u with no pool room; MPG compares "
                             "%u skipped, %u made; check mode: %u chains compared, %u differed, %u too big\n", kh1_vu1_natone,
                             kh1_vu1_bd_chains - c0, kh1_vu1_bd_packets - p0, kh1_vu1_bd_kept - k0,
                             kh1_vu1_bd_no[0] - q0[0], kh1_vu1_bd_no[1] - q0[1], kh1_vu1_bd_no[2] - q0[2],
                             kh1_vu1_bd_no[3] - q0[3], kh1_vu1_bd_mpg_skip - m0, kh1_vu1_bd_mpg_cmp - mc0,
                             kh1_dma_one_checked - oc0, kh1_dma_one_bad - ob0, kh1_dma_one_big - og0);
                        { /* 2026-11-09 (tt-perf) */
                            extern u32 kh1_vu1_bd_us[3];
                            static u32 u0[3];
                            vlog("kh1-vita: natone's time: %u ms the staleness tests, %u ms the runs, %u ms the hand-off\n",
                                 (kh1_vu1_bd_us[0] - u0[0]) / 1000, (kh1_vu1_bd_us[1] - u0[1]) / 1000,
                                 (kh1_vu1_bd_us[2] - u0[2]) / 1000);
                            memcpy(u0, kh1_vu1_bd_us, sizeof u0);
                        }
                        { /* 2026-11-13 (rb-handover: natonekey, natonetpl; vu1.c bd_tpl_make) */
                            static u32 t0[6];
                            vlog("kh1-vita: natonekey=%d natonetpl=%d: %u chains from their template (%u of them before the "
                                 "shape test), %u templates made, %u dropped (a tag or an entry changed), %u arena resets; "
                                 "check mode: %u differed\n", kh1_vu1_bd_keyed, kh1_vu1_bd_tpl, kh1_vu1_bd_tpl_n[0] - t0[0],
                                 kh1_vu1_bd_tpl_n[1] - t0[1], kh1_vu1_bd_tpl_n[2] - t0[2], kh1_vu1_bd_tpl_n[3] - t0[3],
                                 kh1_vu1_bd_tpl_n[4] - t0[4], kh1_vu1_bd_tpl_n[5] - t0[5]);
                            memcpy(t0, kh1_vu1_bd_tpl_n, sizeof t0);
                        }
                        { /* #230 (natp13tpl; vu1.c bd_tpl13_make) */
                            extern int kh1_vu1_bd_tpl13;
                            extern u32 kh1_vu1_bd_tpl13_n[7];
                            static u32 q0[7];
                            vlog("kh1-vita: natp13tpl=%d: %u P13 chains (%u packets) from their template, %u templates "
                                 "made, %u dropped, %u not made; %u with no entry read; check mode: %u differed\n",
                                 kh1_vu1_bd_tpl13, kh1_vu1_bd_tpl13_n[0] - q0[0], kh1_vu1_bd_tpl13_n[1] - q0[1],
                                 kh1_vu1_bd_tpl13_n[2] - q0[2], kh1_vu1_bd_tpl13_n[3] - q0[3], kh1_vu1_bd_tpl13_n[4] - q0[4],
                                 kh1_vu1_bd_tpl13_n[6] - q0[6], kh1_vu1_bd_tpl13_n[5] - q0[5]);
                            memcpy(q0, kh1_vu1_bd_tpl13_n, sizeof q0);
                        }
                        { /* #232 (natp13pay, natp13pre, natp18pin; vu1.c) */
                            extern int kh1_vu1_p13pay, kh1_vu1_p13pre, kh1_vu1_p18pin;
                            extern u32 kh1_vu1_p13pay_n[3], kh1_vu1_p13pre_n[3], kh1_vu1_p18pin_n[2];
                            static u32 a0[3], b0[3], c0[2];
                            vlog("kh1-vita: natp13pay=%d natp13pre=%d natp18pin=%d: %u template packets in one pass, %u P13 "
                                 "chains before the shape test, %u P18 template chains with no entry read; check modes: "
                                 "pay %u of %u, pre %u of %u, pin %u differed\n", kh1_vu1_p13pay, kh1_vu1_p13pre,
                                 kh1_vu1_p18pin, kh1_vu1_p13pay_n[0] - a0[0], kh1_vu1_p13pre_n[0] - b0[0],
                                 kh1_vu1_p18pin_n[0] - c0[0], kh1_vu1_p13pay_n[2] - a0[2], kh1_vu1_p13pay_n[1] - a0[1],
                                 kh1_vu1_p13pre_n[2] - b0[2], kh1_vu1_p13pre_n[1] - b0[1], kh1_vu1_p18pin_n[1] - c0[1]);
                            memcpy(a0, kh1_vu1_p13pay_n, sizeof a0);
                            memcpy(b0, kh1_vu1_p13pre_n, sizeof b0);
                            memcpy(c0, kh1_vu1_p18pin_n, sizeof c0);
                        }
                        if (kh1_rbtime) { /* 2026-11-13 (rb-handover, vu1.h): the mesh sends by part, the refusals by why */
                            static u32 u0[KH1_RB_T], n0[KH1_RB_N];
                            u32 u[KH1_RB_T], n[KH1_RB_N], i;
                            for (i = 0; i < KH1_RB_T; i++) u[i] = kh1_rb_us[i] - u0[i];
                            for (i = 0; i < KH1_RB_N; i++) n[i] = kh1_rb_n[i] - n0[i];
                            memcpy(u0, kh1_rb_us, sizeof u0);
                            memcpy(n0, kh1_rb_n, sizeof n0);
                            vlog("kh1-vita: rbtime (us, every mesh send): all %u, tags %u, shape %u; as one: gate %u, keys %u, hash "
                                 "%u, runs %u, hand-off %u (summaries %u); refused tries %u; per packet by why (none kept / key / "
                                 "state / hash / gate / off): %u / %u / %u / %u / %u / %u; the send's end %u; from templates: %u image qwords, %u "
                                 "matrices; rbtime=2: images %u, matrices %u\n",
                                 u[KH1_RB_WALK], u[KH1_RB_TAGS], u[KH1_RB_SHAPE], u[KH1_RB_GATE], u[KH1_RB_KEY], u[KH1_RB_HASH],
                                 u[KH1_RB_RUNS], u[KH1_RB_HAND], u[KH1_RB_SUM], u[KH1_RB_FAIL], u[KH1_RB_PK], u[KH1_RB_PK + 1],
                                 u[KH1_RB_PK + 2], u[KH1_RB_PK + 3], u[KH1_RB_PK + 4], u[KH1_RB_PK + 5], u[KH1_RB_END], n[KH1_RB_QW],
                                 n[KH1_RB_QW + 1], u[KH1_RB_IMG], u[KH1_RB_MAT]);
                            vlog("kh1-vita: rbtime per packet: chains %u / %u / %u / %u / %u / %u, packets %u / %u / %u / %u / %u / "
                                 "%u; none kept: slot empty %u, another chain's %u, another length %u; key: offset %u, reset %u, "
                                 "freed %u, unmapped %u, source %u, length %u, program %u, colour %u, F %u, flags %u; state: no "
                                 "program at its entry %u, another program %u; the pass: not recorded %u, a run not a hit %u, kept "
                                 "as it was %u, kept anew over nothing %u / itself %u / another chain %u\n",
                                 n[KH1_RB_PKC], n[KH1_RB_PKC + 1], n[KH1_RB_PKC + 2], n[KH1_RB_PKC + 3], n[KH1_RB_PKC + 4],
                                 n[KH1_RB_PKC + 5], n[KH1_RB_PKP], n[KH1_RB_PKP + 1], n[KH1_RB_PKP + 2], n[KH1_RB_PKP + 3],
                                 n[KH1_RB_PKP + 4], n[KH1_RB_PKP + 5], n[KH1_RB_NONE], n[KH1_RB_NONE + 1], n[KH1_RB_NONE + 2],
                                 n[KH1_RB_KEYW], n[KH1_RB_KEYW + 1], n[KH1_RB_KEYW + 2], n[KH1_RB_KEYW + 3], n[KH1_RB_KEYW + 4],
                                 n[KH1_RB_KEYW + 5], n[KH1_RB_KEYW + 6], n[KH1_RB_KEYW + 7], n[KH1_RB_KEYW + 8], n[KH1_RB_KEYW + 9],
                                 n[KH1_RB_ST], n[KH1_RB_ST + 1], n[KH1_RB_REC], n[KH1_RB_REC + 1], n[KH1_RB_REC + 2],
                                 n[KH1_RB_REC + 3], n[KH1_RB_REC + 4], n[KH1_RB_REC + 5]);
                            if (kh1_rbtime == 2) { /* #227 (natp13hit): natone's P13 packets by part */
                                extern u32 kh1_rb13_us[4], kh1_rb13_n;
                                static u32 p0[4], pn0;
                                extern u32 kh1_vu1_s13_n[2];
                                static u32 s0[2];
                                vlog("kh1-vita: rbtime P13 packets (natp13hit bit 2 or natp13tpl): %u, owe %u us, header and stubs %u, "
                                     "matrices %u, registers %u; P13 chains' summaries %u kept, %u made\n", kh1_rb13_n - pn0,
                                     kh1_rb13_us[0] - p0[0], kh1_rb13_us[1] - p0[1], kh1_rb13_us[2] - p0[2],
                                     kh1_rb13_us[3] - p0[3], kh1_vu1_s13_n[0] - s0[0], kh1_vu1_s13_n[1] - s0[1]);
                                memcpy(s0, kh1_vu1_s13_n, sizeof s0);
                                memcpy(p0, kh1_rb13_us, sizeof p0);
                                pn0 = kh1_rb13_n;
                            }
                        }
                        { /* 2026-11-11 (stage 6: natbsend, dmawalk.c bs_send) */
                            extern int kh1_dma_natbsend;
                            extern u32 kh1_dma_bs_n[2], kh1_dma_bs_walked, kh1_dma_bs_checked, kh1_dma_bs_bad, kh1_dma_bs_big;
                            static u32 h0, g0, w0, c0b, b0b, z0b;
                            vlog("kh1-vita: natbsend=%d: %u header and %u program sends handed to VU1 without the walk, %u "
                                 "walked; check mode: %u compared, %u differed, %u too big\n", kh1_dma_natbsend,
                                 kh1_dma_bs_n[0] - h0, kh1_dma_bs_n[1] - g0, kh1_dma_bs_walked - w0,
                                 kh1_dma_bs_checked - c0b, kh1_dma_bs_bad - b0b, kh1_dma_bs_big - z0b);
                            {
                                extern int kh1_dma_bowe;
                                extern u32 kh1_dma_bo_n[8];
                                static u32 o0[8];
                                u32 q;
                                extern int kh1_dma_bcall;
                                extern u32 kh1_dma_bc_n[2];
                                static u32 bc0[2];
                                {
                                    extern u32 kh1_dma_bo_by[8], kh1_dma_bo_light;
                                    static u32 by0[8], l0;
                                    u32 j;
                                    vlog("kh1-vita: bowe pays by sender: grid %u, B mesh %u, B other %u, far mesh %u, program "
                                         "alone %u, set-up %u, END block %u, other %u; without replay %u\n",
                                         kh1_dma_bo_by[0] - by0[0], kh1_dma_bo_by[1] - by0[1], kh1_dma_bo_by[2] - by0[2],
                                         kh1_dma_bo_by[3] - by0[3], kh1_dma_bo_by[4] - by0[4], kh1_dma_bo_by[5] - by0[5],
                                         kh1_dma_bo_by[6] - by0[6], kh1_dma_bo_by[7] - by0[7], kh1_dma_bo_light - l0);
                                    for (j = 0; j < 8; j++) by0[j] = kh1_dma_bo_by[j];
                                    l0 = kh1_dma_bo_light;
                                }
                                vlog("kh1-vita: bcall=%d: %u headers and %u programs taken at the game's call\n", kh1_dma_bcall,
                                     kh1_dma_bc_n[0] - bc0[0], kh1_dma_bc_n[1] - bc0[1]);
                                bc0[0] = kh1_dma_bc_n[0];
                                bc0[1] = kh1_dma_bc_n[1];
                                vlog("kh1-vita: bowe=%d: owed %u headers, %u programs (%u P10 packets put); %u paid (%u "
                                     "programs replayed); %u programs run, %u chains learnt, %u never owed\n", kh1_dma_bowe,
                                     kh1_dma_bo_n[0] - o0[0], kh1_dma_bo_n[1] - o0[1], kh1_dma_bo_n[2] - o0[2],
                                     kh1_dma_bo_n[3] - o0[3], kh1_dma_bo_n[4] - o0[4], kh1_dma_bo_n[5] - o0[5],
                                     kh1_dma_bo_n[6], kh1_dma_bo_n[7]);
                                for (q = 0; q < 8; q++) o0[q] = kh1_dma_bo_n[q];
                            }
                            h0 = kh1_dma_bs_n[0];
                            g0 = kh1_dma_bs_n[1];
                            w0 = kh1_dma_bs_walked;
                            c0b = kh1_dma_bs_checked;
                            b0b = kh1_dma_bs_bad;
                            z0b = kh1_dma_bs_big;
                        }
                        { /* 2026-11-11 (natonepin, vu1.c bd_pin_skip) */
                            static u32 hd0, hs0, pb0;
                            vlog("kh1-vita: natonepin=%d: %u kept chains hashed, %u hashes left out%s; check mode: %u of "
                                 "those differed\n", kh1_vu1_bd_pin, kh1_vu1_bd_hashdone - hd0, kh1_vu1_bd_hashskip - hs0,
                                 kh1_vu1_bd_pin == 2 ? " (would have been)" : "", kh1_vu1_bd_pinbad - pb0);
                            hd0 = kh1_vu1_bd_hashdone;
                            hs0 = kh1_vu1_bd_hashskip;
                            pb0 = kh1_vu1_bd_pinbad;
                        }
                        c0 = kh1_vu1_bd_chains;
                        p0 = kh1_vu1_bd_packets;
                        k0 = kh1_vu1_bd_kept;
                        memcpy(q0, kh1_vu1_bd_no, sizeof q0);
                        m0 = kh1_vu1_bd_mpg_skip;
                        mc0 = kh1_vu1_bd_mpg_cmp;
                        oc0 = kh1_dma_one_checked;
                        ob0 = kh1_dma_one_bad;
                        og0 = kh1_dma_one_big;
                    }
                    vlog("kh1-vita: renderer B's VIF1 sends: header %u (%u ms, %u of it VU1), program %u (%u ms, %u VU1), mesh "
                         "%u (%u ms, %u of it VU1 programs and their hand-off)\n", kh1_dma_b_n[0] - bn0[0],
                         (kh1_dma_b_us[0] - bu0[0]) / 1000, (kh1_dma_b_vu[0] - bv0[0]) / 1000, kh1_dma_b_n[1] - bn0[1],
                         (kh1_dma_b_us[1] - bu0[1]) / 1000, (kh1_dma_b_vu[1] - bv0[1]) / 1000, kh1_dma_b_n[2] - bn0[2],
                         (kh1_dma_b_us[2] - bu0[2]) / 1000, (kh1_dma_b_vu[2] - bv0[2]) / 1000);
                    n0 = kh1_dma_nc_chains;
                    p0 = kh1_dma_nc_packets;
                    o0 = kh1_vu1_nc_owed;
                    s0 = kh1_vu1_nc_saved;
                    q0 = kh1_vu1_nc_saved_qw;
                    k0 = kh1_dma_nc_checked;
                    d0 = kh1_dma_nc_bad;
                    g0 = kh1_dma_nc_big;
                    memcpy(bn0, kh1_dma_b_n, sizeof bn0);
                    memcpy(bu0, kh1_dma_b_us, sizeof bu0);
                    memcpy(bv0, kh1_dma_b_vu, sizeof bv0);
                }
                { /* 2026-11-02: natvb's cache (natdraw.h) */
                    static u32 a0, b0, c0, d0b, e0, f0b, g0b, x0, vj0, vn0[4], nw0[4], vf0;
                    vlog("kh1-vita: natvb=%d: %u cached runs, %u misses, %u entries made, %u whose words changed, %u dropped "
                         "for room, %u found no room (lacking GPU %u, CPU %u, entries %u; oldest in flight %u), %u too big; "
                         "%u draws from GPU memory; %u KiB of %u in use, CPU %u KiB of %u, %u entries of %u\n", kh1_natvb,
                         kh1_natvb_hits - a0, kh1_natvb_miss - b0, kh1_natvb_made - c0, kh1_natvb_stale - d0b,
                         kh1_natvb_evict - e0, kh1_natvb_noroom - f0b, kh1_natvb_noroom_why[0] - nw0[0],
                         kh1_natvb_noroom_why[1] - nw0[1], kh1_natvb_noroom_why[2] - nw0[2], kh1_natvb_noroom_why[3] - nw0[3],
                         kh1_natvb_big - g0b, kh1_vita_natvb_draws - x0, kh1_natvb_used() >> 10, kh1_natvb_bytes >> 10,
                         kh1_natvb_cpu_used() >> 10, kh1_natvb_cpu_cap() >> 10, kh1_natvb_entries(),
                         kh1_natvb_entries_cap());
                    memcpy(nw0, kh1_natvb_noroom_why, sizeof nw0);
                    { /* 2026-11-17 (#154): natvbahead, the ring's own size, and natvbdiag's failures */
                        static u32 ao0, af0, ah0;
                        static KH1NatVbDiag dg0;
                        KH1NatVbDiag d = kh1_natvb_dg;
                        vlog("kh1-vita: natvbahead=%d: %u taken out of the lookup ahead, %u freed ahead; natvbhot=%d: %u "
                             "allocations held (the ring too much in flight); the ring %u KiB (the arena %u KiB less natmap's "
                             "and natobj's reserves)\n", kh1_natvb_ahead, kh1_natvb_ahead_out - ao0,
                             kh1_natvb_ahead_freed - af0, kh1_natvb_ahead_hot, kh1_natvb_ahead_held - ah0,
                             kh1_natvb_ring_bytes() >> 10, kh1_natvb_bytes >> 10);
                        ah0 = kh1_natvb_ahead_held;
                        ao0 = kh1_natvb_ahead_out;
                        af0 = kh1_natvb_ahead_freed;
                        if (kh1_natvb_diag) {
                            u32 nf = d.fails - dg0.fails, nw = d.walks - dg0.walks;
                            vlog("kh1-vita: natvbdiag: %u failures: asked %u B, the largest free run %u KiB (mean; the most "
                                 "ever %u KiB); %u walked: in flight %u KiB in %u entries (%u KiB of it out of the lookup), "
                                 "the head's in-flight run %u KiB (means)\n", nf,
                                 nf ? (u32)((d.ask - dg0.ask) / nf) : 0, nf ? (u32)((d.freerun - dg0.freerun) / nf >> 10) : 0,
                                 d.freerun_max >> 10, nw, nw ? (u32)((d.flight - dg0.flight) / nw >> 10) : 0,
                                 nw ? (d.flight_n - dg0.flight_n) / nw : 0,
                                 nw ? (u32)((d.flight_out - dg0.flight_out) / nw >> 10) : 0,
                                 nw ? (u32)((d.headrun - dg0.headrun) / nw >> 10) : 0);
                        }
                        dg0 = d;
                    }
                    { /* 2026-11-06: P13's cached runs (vu1_draw.h natvb13) */
                        static u32 h13, c13, hs[6];
                        vlog("kh1-vita: natvb13=%d natvb13b5=%d: %u P13 runs from an entry (by form %u / %u / %u / five "
                             "bones %u), %u cacheable; entries by form %u / %u / %u\n", kh1_vu1_natvb13, kh1_vu1_natvb13b5,
                             kh1_vu1_nd13_hits - h13, kh1_vu1_nd13_hits_sk[0] - hs[0], kh1_vu1_nd13_hits_sk[1] - hs[1],
                             kh1_vu1_nd13_hits_sk[2] - hs[2], kh1_vu1_nd13_hits_sk[KH1_NAT_SK5] - hs[KH1_NAT_SK5],
                             kh1_vu1_nd13_cacheable - c13, kh1_natvb_sk_made[1], kh1_natvb_sk_made[2],
                             kh1_natvb_sk_made[KH1_NAT_SK5]);
                        { /* 2026-11-12 (feat/stage6-p13): why the rest were parsed, and what went to the program */
                            static u32 w0[8], mb0[9], bk0[3];
                            vlog("kh1-vita: P13 not cached (bones %u, an index stream from before %u, stream past the held "
                                 "words %u, a matrix outside them %u, a slot's load outside %u, no held words %u, an entry "
                                 "with other words %u, no records %u); parsed by most bones 1-8+: %u %u %u %u %u %u %u %u; "
                                 "to the program: %u not the draw entry, %u the routine, %u the parse gave up\n",
                                 kh1_vu1_nd13_why[0] - w0[0], kh1_vu1_nd13_why[1] - w0[1], kh1_vu1_nd13_why[2] - w0[2],
                                 kh1_vu1_nd13_why[3] - w0[3], kh1_vu1_nd13_why[4] - w0[4], kh1_vu1_nd13_why[5] - w0[5],
                                 kh1_vu1_nd13_why[6] - w0[6], kh1_vu1_nd13_why[7] - w0[7],
                                 kh1_vu1_nd13_maxb[1] - mb0[1], kh1_vu1_nd13_maxb[2] - mb0[2], kh1_vu1_nd13_maxb[3] - mb0[3],
                                 kh1_vu1_nd13_maxb[4] - mb0[4], kh1_vu1_nd13_maxb[5] - mb0[5], kh1_vu1_nd13_maxb[6] - mb0[6],
                                 kh1_vu1_nd13_maxb[7] - mb0[7], kh1_vu1_nd13_maxb[8] - mb0[8],
                                 kh1_vu1_nd13_back[0] - bk0[0], kh1_vu1_nd13_back[1] - bk0[1], kh1_vu1_nd13_back[2] - bk0[2]);
                            memcpy(w0, kh1_vu1_nd13_why, sizeof w0);
                            memcpy(mb0, kh1_vu1_nd13_maxb, sizeof mb0);
                            memcpy(bk0, kh1_vu1_nd13_back, sizeof bk0);
                        }
                        h13 = kh1_vu1_nd13_hits;
                        c13 = kh1_vu1_nd13_cacheable;
                        memcpy(hs, kh1_vu1_nd13_hits_sk, sizeof hs);
                    }
                    /* 2026-11-02: cached runs joined (cmdbuf.c vb_join) and why the rest were not */
                    {
                        static u32 m0, m1, m2, m3;
                        vlog("kh1-vita: natvbmap=%d: %u cached P0 / P4 batches, %u misses, %u entries made, %u whose words "
                             "changed\n", kh1_natvb_map, kh1_natvb0_hits - m0, kh1_natvb0_miss - m1, kh1_natvb0_made - m2,
                             kh1_natvb0_stale - m3);
                        m0 = kh1_natvb0_hits;
                        m1 = kh1_natvb0_miss;
                        m2 = kh1_natvb0_made;
                        m3 = kh1_natvb0_stale;
                    }
                    { /* 2026-11-10: P0 / P4 batches across the near plane handed to the program (vu1_draw.h natp0near) */
                        static u32 nb0[2], nc0[2], nk0[2], nt0[2];
                        u32 q;
                        vlog("kh1-vita: natp0near=%d: batches across the near plane clipped P0 %u (%u triangles) P4 %u (%u), "
                             "wholly behind it dropped P0 %u P4 %u, given to the program P0 %u P4 %u\n", kh1_vu1_nd0_near,
                             kh1_vu1_nd0_clipped[0] - nk0[0], kh1_vu1_nd0_cliptris[0] - nt0[0], kh1_vu1_nd0_clipped[1] - nk0[1],
                             kh1_vu1_nd0_cliptris[1] - nt0[1], kh1_vu1_nd0_cull[0] - nc0[0], kh1_vu1_nd0_cull[1] - nc0[1],
                             kh1_vu1_nd0_back[0] - nb0[0], kh1_vu1_nd0_back[1] - nb0[1]);
                        for (q = 0; q < 2; q++) {
                            nb0[q] = kh1_vu1_nd0_back[q];
                            nc0[q] = kh1_vu1_nd0_cull[q];
                            nk0[q] = kh1_vu1_nd0_clipped[q];
                            nt0[q] = kh1_vu1_nd0_cliptris[q];
                        }
                    }
                    { /* 2026-11-10: the map's fog inputs, walked and replayed (vu1_draw.h kh1_vu1_fogseen; he03's A/B) */
                        const KH1Vu1FogSeen *fs = kh1_vu1_fogseen;
                        vlog("kh1-vita: fog inputs: P0 F walked %g-%g (%u) replayed %g-%g (%u); P2 A %g-%g B %g-%g (%u) replayed "
                             "A %g-%g B %g-%g (%u); P3 A %g-%g B %g-%g (%u) replayed A %g-%g B %g-%g (%u)\n",
                             (double)fs[0].lo, (double)fs[0].hi, fs[0].n, (double)fs[1].lo, (double)fs[1].hi, fs[1].n,
                             (double)fs[2].lo, (double)fs[2].hi, (double)fs[3].lo, (double)fs[3].hi, fs[2].n,
                             (double)fs[6].lo, (double)fs[6].hi, (double)fs[7].lo, (double)fs[7].hi, fs[6].n,
                             (double)fs[4].lo, (double)fs[4].hi, (double)fs[5].lo, (double)fs[5].hi, fs[4].n,
                             (double)fs[8].lo, (double)fs[8].hi, (double)fs[9].lo, (double)fs[9].hi, fs[8].n);
                        memset(kh1_vu1_fogseen, 0, sizeof kh1_vu1_fogseen);
                    }
                    { /* 0.0.27: P2 / P3 as P0's payload (vu1_draw.h nd_23) and the batches handed back to the program */
                        static u32 r0[2], b0[2][2];
                        u32 q;
                        vlog("kh1-vita: natp23=%d: P2 %u batches drawn, %u handed back (a vertex outside the z planes); P3 %u "
                             "drawn, %u handed back (z planes), %u (sphere map)\n", kh1_vu1_draw_p23, kh1_vu1_nd23_runs[0] - r0[0],
                             kh1_vu1_nd23_back[0][0] - b0[0][0], kh1_vu1_nd23_runs[1] - r0[1], kh1_vu1_nd23_back[1][0] - b0[1][0],
                             kh1_vu1_nd23_back[1][1] - b0[1][1]);
                        { /* 0.0.39: the near plane clipped natively (vu1_draw.h z23_clip) */
                            static u32 c0[2], t0[2];
                            vlog("kh1-vita: natp23clip=%d: P2 %u batches clipped at the near plane (%u triangles), P3 %u (%u)\n",
                                 kh1_vu1_nd23_zclip, kh1_vu1_nd23_clipped[0] - c0[0], kh1_vu1_nd23_cliptris[0] - t0[0],
                                 kh1_vu1_nd23_clipped[1] - c0[1], kh1_vu1_nd23_cliptris[1] - t0[1]);
                            for (q = 0; q < 2; q++) {
                                c0[q] = kh1_vu1_nd23_clipped[q];
                                t0[q] = kh1_vu1_nd23_cliptris[q];
                            }
                        }
                        { /* 2026-11-12: past the far plane, drawn natively (vu1_draw.h kh1_vu1_nd23_far) */
                            static u32 f0[2], v0[2];
                            vlog("kh1-vita: natp23far=%d: P2 %u batches drawn with a vertex past the far plane (%u vertices "
                                 "at the largest Z), P3 %u (%u)\n", kh1_vu1_nd23_far, kh1_vu1_nd23_farb[0] - f0[0],
                                 kh1_vu1_nd23_topv[0] - v0[0], kh1_vu1_nd23_farb[1] - f0[1], kh1_vu1_nd23_topv[1] - v0[1]);
                            for (q = 0; q < 2; q++) {
                                f0[q] = kh1_vu1_nd23_farb[q];
                                v0[q] = kh1_vu1_nd23_topv[q];
                            }
                        }
                        { /* 2026-11-13: behind the eye, drawn natively (vu1_draw.h kh1_vu1_nd23_eye) */
                            static u32 e0[2], ev0[2], eb0[2];
                            vlog("kh1-vita: natp23eye=%d: P2 %u batches drawn with a vertex behind the eye (%u vertices), "
                                 "%u handed back; P3 %u (%u), %u\n", kh1_vu1_nd23_eye, kh1_vu1_nd23_eyeb[0] - e0[0],
                                 kh1_vu1_nd23_eyev[0] - ev0[0], kh1_vu1_nd23_eyeback[0] - eb0[0],
                                 kh1_vu1_nd23_eyeb[1] - e0[1], kh1_vu1_nd23_eyev[1] - ev0[1],
                                 kh1_vu1_nd23_eyeback[1] - eb0[1]);
                            for (q = 0; q < 2; q++) {
                                e0[q] = kh1_vu1_nd23_eyeb[q];
                                ev0[q] = kh1_vu1_nd23_eyev[q];
                                eb0[q] = kh1_vu1_nd23_eyeback[q];
                            }
                        }
                        { /* 2026-11-14: the near-plane fans of overlays raised (vu1_draw.h kh1_vu1_nd23_lift) */
                            extern u32 kh1_pipes_nat_fogv[2];
                            static u32 l0[2], f0[2];
                            static u32 p0;
                            vlog("kh1-vita: natp23lift=%d (1 / %u of the distance%s): near-plane fan triangles marked P2 %u, "
                                 "P3 %u; P2 / P3 ops recorded as overlays %u, others %u; vertices raised %u; depth %g + %g / w; "
                                 "natp23xy=%d: %u polygons cut at x / y so far\n",
                                 kh1_vu1_nd23_lift, kh1_nat_lift_k > 0.0f ? (u32)(1.0f / kh1_nat_lift_k + 0.5f) : 0u,
                                 kh1_nat_lift_top ? ", check mode: at the largest depth" : "",
                                 kh1_vu1_nd23_lifted[0] - l0[0], kh1_vu1_nd23_lifted[1] - l0[1], kh1_pipes_nat_fogv[1] - f0[1],
                                 kh1_pipes_nat_fogv[0] - f0[0], kh1_nat_lift_put - p0, (double)kh1_nat_lift_ab[0],
                                 (double)kh1_nat_lift_ab[1], kh1_vu1_nd23_xy, kh1_vu1_nd23_xycut[0] + kh1_vu1_nd23_xycut[1]);
                            for (q = 0; q < 2; q++) {
                                l0[q] = kh1_vu1_nd23_lifted[q];
                                f0[q] = kh1_pipes_nat_fogv[q];
                            }
                            p0 = kh1_nat_lift_put;
                        }
                        for (q = 0; q < 2; q++) {
                            r0[q] = kh1_vu1_nd23_runs[q];
                            b0[q][0] = kh1_vu1_nd23_back[q][0];
                            b0[q][1] = kh1_vu1_nd23_back[q][1];
                        }
                    }
                    { /* 0.0.38: P1 as P0's payload (vu1_draw.h nd_1) */
                        static u32 r1, b1;
                        static u32 pk0[9];
                        u32 pq;
                        vlog("kh1-vita: natp1=%d: P1 %u runs drawn, %u given to the program (a position's w not 1, or not a "
                             "strip); by the tag's primitive: point %u, line %u, line strip %u, triangle %u, strip %u, fan %u, "
                             "sprite %u, no PRE %u\n", kh1_vu1_draw_p1, kh1_vu1_nd1_runs - r1, kh1_vu1_nd1_back - b1,
                             kh1_vu1_nd1_prim[0] - pk0[0], kh1_vu1_nd1_prim[1] - pk0[1], kh1_vu1_nd1_prim[2] - pk0[2],
                             kh1_vu1_nd1_prim[3] - pk0[3], kh1_vu1_nd1_prim[4] - pk0[4], kh1_vu1_nd1_prim[5] - pk0[5],
                             kh1_vu1_nd1_prim[6] - pk0[6], kh1_vu1_nd1_prim[8] - pk0[8]);
                        r1 = kh1_vu1_nd1_runs;
                        b1 = kh1_vu1_nd1_back;
                        for (pq = 0; pq < 9; pq++) pk0[pq] = kh1_vu1_nd1_prim[pq];
                    }
                    { /* 0.0.45 (natdraw.h "P2 / P3 entries"): P2 / P3's batches from the map form's entries */
                        static u32 h3, m3, x3, n3, v3;
                        vlog("kh1-vita: natvb3=%d: %u P2 / P3 batches from entries (fog and scroll on the GPU; %u of them by "
                             "their vertices, the box outside), %u entries made, %u found but drawn by the CPU (a vertex outside "
                             "the z planes), %u never kept (a scroll flag past 16)\n", kh1_natvb3, kh1_natvb3_hits - h3,
                             kh1_natvb3_vert - v3, kh1_natvb3_made - m3, kh1_natvb3_box - x3, kh1_natvb3_not - n3);
                        v3 = kh1_natvb3_vert;
                        h3 = kh1_natvb3_hits;
                        m3 = kh1_natvb3_made;
                        x3 = kh1_natvb3_box;
                        n3 = kh1_natvb3_not;
                    }
                    { /* 0.0.34: P12 as P11's payload (vu1_draw.h nd_12); 0.0.42: natvb12's lit entries */
                        static u32 r12, b12, h12, m12, g12, z12;
                        vlog("kh1-vita: natp12=%d natvb12=%d: P12 %u runs drawn (%u from lit entries, %u entries made, %u "
                             "with a negative light colour parsed, %u too big to cache, at most %u loads so far), %u given to "
                             "the program\n", kh1_vu1_draw_p12, kh1_natvb12, kh1_vu1_nd12_runs - r12, kh1_natvb12_hits - h12,
                             kh1_natvb12_made - m12, kh1_natvb12_neg - g12, kh1_natvb12_big - z12, kh1_natvb12_bigm,
                             kh1_vu1_nd12_back - b12);
                        z12 = kh1_natvb12_big;
                        r12 = kh1_vu1_nd12_runs;
                        b12 = kh1_vu1_nd12_back;
                        h12 = kh1_natvb12_hits;
                        m12 = kh1_natvb12_made;
                        g12 = kh1_natvb12_neg;
                    }
                    { /* 2026-11-10: P14 as P11's payload (vu1_draw.h nd_14), when any ran */
                        static u32 r14, b14, v14;
                        if (kh1_vu1_nd14_runs != r14 || kh1_vu1_nd14_back != b14)
                            vlog("kh1-vita: natp14=%d: P14 %u runs drawn (%u vertices), %u given to the program\n",
                                 kh1_vu1_draw_p14, kh1_vu1_nd14_runs - r14, kh1_vu1_nd14_verts - v14, kh1_vu1_nd14_back - b14);
                        r14 = kh1_vu1_nd14_runs;
                        b14 = kh1_vu1_nd14_back;
                        v14 = kh1_vu1_nd14_verts;
                    }
                    { /* natp-rest (vu1_draw_rest.h): P5-P8, P16 handed over, and given to the program */
                        static const int nums[5] = { 5, 6, 7, 8, 16 };
                        static u32 r0[5], b0[5];
                        u32 k, any = 0;
                        for (k = 0; k < 5; k++) any |= (kh1_vu1_ndr_runs[nums[k]] - r0[k]) | (kh1_vu1_ndr_back[nums[k]] - b0[k]);
                        if (any)
                            vlog("kh1-vita: natp-rest=%x: drawn / given back P5 %u / %u, P6 %u / %u, P7 %u / %u, P8 %u / %u, "
                                 "P16 %u / %u\n", kh1_vu1_draw_rest,
                                 kh1_vu1_ndr_runs[5] - r0[0], kh1_vu1_ndr_back[5] - b0[0], kh1_vu1_ndr_runs[6] - r0[1],
                                 kh1_vu1_ndr_back[6] - b0[1], kh1_vu1_ndr_runs[7] - r0[2], kh1_vu1_ndr_back[7] - b0[2],
                                 kh1_vu1_ndr_runs[8] - r0[3], kh1_vu1_ndr_back[8] - b0[3], kh1_vu1_ndr_runs[16] - r0[4],
                                 kh1_vu1_ndr_back[16] - b0[4]);
                        for (k = 0; k < 5; k++) {
                            r0[k] = kh1_vu1_ndr_runs[nums[k]];
                            b0[k] = kh1_vu1_ndr_back[nums[k]];
                        }
                    }
                    {
                        static u32 vo0, vd0;
                        vlog("kh1-vita: natvbjoin=%d natvbhome=%d natvboverlap=%d natmats=%u: %u cached runs joined into the draw "
                             "before (%u with identical overlapping matrices); not joined: %u after another command, %u "
                             "another state, %u a home before the draw's matrices' end, %u no room (%u of them an entry "
                             "before the draw's or too far after it); %u overlaps differed\n",
                             kh1_cmd_natvbjoin, kh1_natvb_home, kh1_cmd_natvboverlap, kh1_nat_mats, kh1_cmd_natvb_joins - vj0,
                             kh1_cmd_natvboverlap_hits - vo0, kh1_cmd_natvb_nojoin[0] - vn0[0],
                             kh1_cmd_natvb_nojoin[1] - vn0[1], kh1_cmd_natvb_nojoin[2] - vn0[2],
                             kh1_cmd_natvb_nojoin[3] - vn0[3], kh1_cmd_natvb_far - vf0,
                             kh1_cmd_natvboverlap_diff - vd0);
                        { /* #214 (natvbreb): the far refusals by side, and the runs joined by moving the base back */
                            static u32 rb0, ri0, fb0, fa0, fw0[4];
                            vlog("kh1-vita: natvbreb=%d: %u cached runs joined with the draw's base moved back to their "
                                 "entry (%u indices raised); far refusals: %u an entry before the draw's (off %u, a kept "
                                 "list's draw %u, bound not known %u, too far %u), %u too far after it\n",
                                 kh1_cmd_natvbreb, kh1_cmd_natvb_reb - rb0, kh1_cmd_natvb_reb_idx - ri0,
                                 kh1_cmd_natvb_far_before - fb0, kh1_cmd_natvb_far_why[0] - fw0[0],
                                 kh1_cmd_natvb_far_why[1] - fw0[1], kh1_cmd_natvb_far_why[2] - fw0[2],
                                 kh1_cmd_natvb_far_why[3] - fw0[3], kh1_cmd_natvb_far_after - fa0);
                            { /* #233: the raises by size, the largest this window, the cap's refusals */
                                extern u32 kh1_cmd_natvbrebmax, kh1_cmd_natvb_reb_hist[5], kh1_cmd_natvb_reb_top,
                                    kh1_cmd_natvb_reb_cap;
                                static u32 h0[5], cp0;
                                vlog("kh1-vita: natvbrebmax=%u: raises by indices <=256 %u, <=1024 %u, <=4096 %u, "
                                     "<=16384 %u, more %u; the largest %u; %u move-backs refused for the cap\n",
                                     kh1_cmd_natvbrebmax, kh1_cmd_natvb_reb_hist[0] - h0[0],
                                     kh1_cmd_natvb_reb_hist[1] - h0[1], kh1_cmd_natvb_reb_hist[2] - h0[2],
                                     kh1_cmd_natvb_reb_hist[3] - h0[3], kh1_cmd_natvb_reb_hist[4] - h0[4],
                                     kh1_cmd_natvb_reb_top, kh1_cmd_natvb_reb_cap - cp0);
                                memcpy(h0, kh1_cmd_natvb_reb_hist, sizeof h0);
                                cp0 = kh1_cmd_natvb_reb_cap;
                                kh1_cmd_natvb_reb_top = 0;
                            }
                            rb0 = kh1_cmd_natvb_reb;
                            ri0 = kh1_cmd_natvb_reb_idx;
                            fb0 = kh1_cmd_natvb_far_before;
                            fa0 = kh1_cmd_natvb_far_after;
                            memcpy(fw0, kh1_cmd_natvb_far_why, sizeof fw0);
                        }
                        vo0 = kh1_cmd_natvboverlap_hits;
                        vd0 = kh1_cmd_natvboverlap_diff;
                    }
                    { /* 0.0.98: exact causes of natvb_nojoin[0] */
                        static u32 q0[KH1_NATVB_BOUND_COUNT];
                        vlog("kh1-vita: natvb boundary: no-current %u, dropped %u, after upload %u, copy %u, CLUT %u, "
                             "texture %u, other-command %u, split %u, held %u, kept-list %u, no-native-draw %u, "
                             "ineligible-draw %u\n",
                             kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_NO_CUR] - q0[KH1_NATVB_BOUND_NO_CUR],
                             kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_DROPPED] - q0[KH1_NATVB_BOUND_DROPPED],
                             kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_UPLOAD] - q0[KH1_NATVB_BOUND_UPLOAD],
                             kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_COPY] - q0[KH1_NATVB_BOUND_COPY],
                             kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_CLUT] - q0[KH1_NATVB_BOUND_CLUT],
                             kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_TEXTURE] - q0[KH1_NATVB_BOUND_TEXTURE],
                             kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_OTHER_CMD] - q0[KH1_NATVB_BOUND_OTHER_CMD],
                             kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_SPLIT] - q0[KH1_NATVB_BOUND_SPLIT],
                             kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_HELD] - q0[KH1_NATVB_BOUND_HELD],
                             kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_KEPT] - q0[KH1_NATVB_BOUND_KEPT],
                             kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_NO_NATIVE] - q0[KH1_NATVB_BOUND_NO_NATIVE],
                             kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_INELIGIBLE] - q0[KH1_NATVB_BOUND_INELIGIBLE]);
                        memcpy(q0, kh1_cmd_natvb_boundary, sizeof q0);
                    }
                    { /* 0.0.99: classify the dominant CLUT boundary */
                        static u32 q0[KH1_NATVB_CLUT_COUNT];
                        vlog("kh1-vita: natvb CLUT boundary: no-op %u, CPU fill %u, target readback %u; same slot %u, "
                             "changed slot %u; single command %u, redundant no-op %u, otherwise state-compatible %u\n",
                             kh1_cmd_natvb_clut[KH1_NATVB_CLUT_NOOP] - q0[KH1_NATVB_CLUT_NOOP],
                             kh1_cmd_natvb_clut[KH1_NATVB_CLUT_CPU_FILL] - q0[KH1_NATVB_CLUT_CPU_FILL],
                             kh1_cmd_natvb_clut[KH1_NATVB_CLUT_READBACK] - q0[KH1_NATVB_CLUT_READBACK],
                             kh1_cmd_natvb_clut[KH1_NATVB_CLUT_SAME_SLOT] - q0[KH1_NATVB_CLUT_SAME_SLOT],
                             kh1_cmd_natvb_clut[KH1_NATVB_CLUT_CHANGED_SLOT] - q0[KH1_NATVB_CLUT_CHANGED_SLOT],
                             kh1_cmd_natvb_clut[KH1_NATVB_CLUT_SINGLE] - q0[KH1_NATVB_CLUT_SINGLE],
                             kh1_cmd_natvb_clut[KH1_NATVB_CLUT_REDUNDANT] - q0[KH1_NATVB_CLUT_REDUNDANT],
                             kh1_cmd_natvb_clut[KH1_NATVB_CLUT_STATE_COMPAT] - q0[KH1_NATVB_CLUT_STATE_COMPAT]);
                        memcpy(q0, kh1_cmd_natvb_clut, sizeof q0);
                    }
                    { /* 0.0.100: classify kept-list boundaries by producer */
                        static u32 q0[KH1_NATVB_KEEP_COUNT];
                        vlog("kh1-vita: natvb kept boundary: natbjk %u, natjc %u, natjcb %u, unknown %u; "
                             "otherwise state-compatible %u / %u / %u / %u\n",
                             kh1_cmd_natvb_keep[KH1_NATVB_KEEP_BJK] - q0[KH1_NATVB_KEEP_BJK],
                             kh1_cmd_natvb_keep[KH1_NATVB_KEEP_JC] - q0[KH1_NATVB_KEEP_JC],
                             kh1_cmd_natvb_keep[KH1_NATVB_KEEP_JCB] - q0[KH1_NATVB_KEEP_JCB],
                             kh1_cmd_natvb_keep[KH1_NATVB_KEEP_UNKNOWN] - q0[KH1_NATVB_KEEP_UNKNOWN],
                             kh1_cmd_natvb_keep[KH1_NATVB_KEEP_BJK_COMPAT] - q0[KH1_NATVB_KEEP_BJK_COMPAT],
                             kh1_cmd_natvb_keep[KH1_NATVB_KEEP_JC_COMPAT] - q0[KH1_NATVB_KEEP_JC_COMPAT],
                             kh1_cmd_natvb_keep[KH1_NATVB_KEEP_JCB_COMPAT] - q0[KH1_NATVB_KEEP_JCB_COMPAT],
                             kh1_cmd_natvb_keep[KH1_NATVB_KEEP_UNKNOWN_COMPAT] - q0[KH1_NATVB_KEEP_UNKNOWN_COMPAT]);
                        memcpy(q0, kh1_cmd_natvb_keep, sizeof q0);
                    }
                    { /* 0.0.101: compatible natjc kept lists extended through the frame ring */
                        static u32 l0, b0, j0, n0;
                        vlog("kh1-vita: natjcext=%d: %u kept lists materialized (%u KiB copied), %u following runs "
                             "joined, %u left kept for unavailable bytes or ring room\n", kh1_cmd_natjcext,
                             kh1_cmd_natjcext_lists - l0, (kh1_cmd_natjcext_bytes - b0) >> 10,
                             kh1_cmd_natjcext_joins - j0, kh1_cmd_natjcext_noroom - n0);
                        l0 = kh1_cmd_natjcext_lists;
                        b0 = kh1_cmd_natjcext_bytes;
                        j0 = kh1_cmd_natjcext_joins;
                        n0 = kh1_cmd_natjcext_noroom;
                    }
                    vj0 = kh1_cmd_natvb_joins;
                    vf0 = kh1_cmd_natvb_far;
                    { /* 0.0.54 (natdraw.c vb_mirror): the joins' index lists read from the cached copy */
                        extern u32 kh1_cmd_natvb_ixm;
                        static u32 x0;
                        vlog("kh1-vita: natvbixm=%d: %u index lists widened from the cached copy (%s)\n", kh1_natvb_mirror,
                             kh1_cmd_natvb_ixm - x0, kh1_natvb_ixm ? "allocated" : "not allocated: from GPU memory");
                        x0 = kh1_cmd_natvb_ixm;
                    }
                    { /* 0.0.55 (cmdbuf.c natjc): the map ops drawn from their kept joined lists */
                        static u32 o0, h0, m0, s0, n0, r0, b0, ah0, af0;
                        {
                            static u32 h, m, r;
                            u32 a = kh1_cmd_jcplan_hits, b = kh1_cmd_jcplan_misses, c = kh1_cmd_jcplan_records;
                            vlog("kh1-vita: natjcplan=%d: %u descriptor hits, %u lookup misses, %u record hashes avoided\n",
                                 kh1_cmd_jcplan, a - h, b - m, c - r);
                            h = a; m = b; r = c;
                        }
                        if (kh1_cmd_drawstat) { /* 2026-11-12: drawstat.c */
                            char t[2048];
                            kh1_cmd_drawstat_line(t);
                            vlog("kh1-vita: %s\n", t);
                        }
                        vlog("kh1-vita: natjc=%d: %u map ops, %u from kept lists (%u runs with no join), %u lists made, %u "
                             "dropped (an entry they name freed), %u no room; %u KiB of %u in use, %u entries; check mode "
                             "%u differing; natjcworld=%d: %u resets, %u ops waited for one; natjcahead=%d: %u taken out "
                             "of the lookup ahead, %u freed ahead\n", kh1_cmd_natjc,
                             kh1_cmd_natjc_ops - o0, kh1_cmd_natjc_hits - h0,
                             kh1_cmd_natjc_runs - r0, kh1_cmd_natjc_made - m0, kh1_cmd_natjc_stale - s0,
                             kh1_cmd_natjc_noroom - n0, kh1_cmd_natjc_used >> 10, kh1_natjc_bytes >> 10,
                             kh1_cmd_natjc_entries, kh1_cmd_natjc_bad - b0, kh1_cmd_natjcworld, kh1_cmd_natjc_resets,
                             kh1_cmd_natjc_waits, kh1_cmd_natjcahead, kh1_cmd_natjc_ahead - ah0,
                             kh1_cmd_natjc_aheadfreed - af0);
                        ah0 = kh1_cmd_natjc_ahead;
                        af0 = kh1_cmd_natjc_aheadfreed;
                        o0 = kh1_cmd_natjc_ops;
                        { /* 0.0.63 (cmdbuf.c natjcb) */
                            static u32 bh0, br0, bm0, bd0, bs0, bb0, bn0;
                            vlog("kh1-vita: natjcb=%d: %u joined draws from kept lists (%u runs, no index written), %u "
                                 "lists kept, %u diverged, %u stopped short, %u lost for ring room; check mode %u "
                                 "differing\n", kh1_cmd_natjcb, kh1_cmd_natjcb_hits - bh0, kh1_cmd_natjcb_runs - br0,
                                 kh1_cmd_natjcb_made - bm0, kh1_cmd_natjcb_diverged - bd0, kh1_cmd_natjcb_short - bs0,
                                 kh1_cmd_natjcb_noroom - bn0, kh1_cmd_natjcb_bad - bb0);
                            bh0 = kh1_cmd_natjcb_hits;
                            br0 = kh1_cmd_natjcb_runs;
                            bm0 = kh1_cmd_natjcb_made;
                            bd0 = kh1_cmd_natjcb_diverged;
                            bs0 = kh1_cmd_natjcb_short;
                            bb0 = kh1_cmd_natjcb_bad;
                            bn0 = kh1_cmd_natjcb_noroom;
                        }
                        h0 = kh1_cmd_natjc_hits;
                        m0 = kh1_cmd_natjc_made;
                        s0 = kh1_cmd_natjc_stale;
                        n0 = kh1_cmd_natjc_noroom;
                        r0 = kh1_cmd_natjc_runs;
                        b0 = kh1_cmd_natjc_bad;
                    }
                    {
                        extern int kh1_cmd_natvbcheck;
                        extern u32 kh1_cmd_natvb_bad, kh1_cmd_natvb_checked, kh1_cmd_natvb_gxmbad, kh1_cmd_natvb_mchecked,
                            kh1_cmd_natvb_mbad;
                        if (kh1_cmd_natvbcheck)
                            vlog("kh1-vita: natvbcheck=1: %u indices checked so far, %u outside their run's matrices; %u bad "
                                 "in joined draws as drawn; %u lit runs' matrices checked in their draws, %u differ\n",
                                 kh1_cmd_natvb_checked, kh1_cmd_natvb_bad, kh1_cmd_natvb_gxmbad, kh1_cmd_natvb_mchecked,
                                 kh1_cmd_natvb_mbad);
                    }
                    { /* #208 (gumtex=1, opt-in; docs/tt-room10-walks.md "F3b"): the Gummi ops' draw states */
                        extern int kh1_pipes_gumtex;
                        extern u32 kh1_pipes_gt[25], kh1_pipes_ga[15];
                        static u32 g0[25], a0[15];
                        u32 f = kh1_pipes_gt[0] - g0[0];
                        if (kh1_pipes_gumtex && kh1_pipes_gt[1] != g0[1])
                            vlog("kh1-vita: gumtex=1: %u frames with a Gummi op: %u ops (%u runs), %u state changes (%u "
                                 "with the same TEX0, %u with another draw or pass between); distinct states %u, TEX0s %u "
                                 "summed over the frames (at most %u / %u in one so far); ops that may be reordered %u, "
                                 "blended %u, alpha-tested %u, no Z write %u; segments %u, changes in them %u, after the "
                                 "ideal order %u (blend and alpha test left out: %u, %u, %u)\n", f, kh1_pipes_gt[1] - g0[1], kh1_pipes_gt[2] - g0[2],
                                 kh1_pipes_gt[3] - g0[3], kh1_pipes_gt[4] - g0[4], kh1_pipes_gt[5] - g0[5],
                                 kh1_pipes_gt[6] - g0[6], kh1_pipes_gt[8] - g0[8], kh1_pipes_gt[7], kh1_pipes_gt[9],
                                 kh1_pipes_gt[10] - g0[10], kh1_pipes_gt[11] - g0[11], kh1_pipes_gt[12] - g0[12],
                                 kh1_pipes_gt[13] - g0[13], kh1_pipes_gt[14] - g0[14], kh1_pipes_gt[15] - g0[15],
                                 kh1_pipes_gt[16] - g0[16], kh1_pipes_gt[18] - g0[18],
                                 kh1_pipes_gt[19] - g0[19], kh1_pipes_gt[20] - g0[20]);
                        if ((kh1_pipes_gumtex & 2) && kh1_pipes_ga[0] != a0[0]) /* #209 (gumtex=2; "F3c") */
                            vlog("kh1-vita: gumtex=2: %u frames counted, %u with every op exact; %u ops checked, %u exactly "
                                 "opaque (%u with a block's A.w not exactly 128.0), failing: colour block %u, palette alpha %u, "
                                 "alpha test %u, bilinear on an alpha 0 entry %u, other %u; textured %u (%u with an alpha 0 "
                                 "entry); colour blocks %u, %u failing; most failing ops in a frame %u so far; exact segments "
                                 "%u, changes in them %u, after the ideal order %u\n",
                                 kh1_pipes_ga[12] - a0[12], kh1_pipes_ga[14] - a0[14], kh1_pipes_ga[0] - a0[0],
                                 kh1_pipes_ga[1] - a0[1], kh1_pipes_ga[3] - a0[3], kh1_pipes_ga[2] - a0[2],
                                 kh1_pipes_ga[4] - a0[4], kh1_pipes_ga[5] - a0[5], kh1_pipes_ga[6] - a0[6],
                                 kh1_pipes_ga[7] - a0[7], kh1_pipes_ga[8] - a0[8], kh1_pipes_ga[9] - a0[9],
                                 kh1_pipes_ga[10] - a0[10], kh1_pipes_ga[11] - a0[11], kh1_pipes_ga[13],
                                 kh1_pipes_gt[22] - g0[22], kh1_pipes_gt[23] - g0[23], kh1_pipes_gt[24] - g0[24]);
                        memcpy(g0, kh1_pipes_gt, sizeof g0);
                        memcpy(a0, kh1_pipes_ga, sizeof a0);
                    }
                    { /* #197 (docs/tt-room10-walks.md "F3 made"): natvbjoin's "another state" by test, the Gummi's runs */
                        static u32 st0[4], gs0[4], gn0[4], gj0, gh0[4], gk0[5];
                        extern u32 kh1_cmd_natvb_gkeyw[5];
                        if (kh1_cmd_natvb_gjoins != gj0 || kh1_natgumhome_n[0] + kh1_natgumhome_n[1] != gh0[0] + gh0[1])
                            vlog("kh1-vita: natvbjoin the Gummi's key refusals by part: pipelines %u, uniforms %u, sampler %u, "
                                 "TEX0 %u, target or scissor %u\n", kh1_cmd_natvb_gkeyw[0] - gk0[0],
                                 kh1_cmd_natvb_gkeyw[1] - gk0[1], kh1_cmd_natvb_gkeyw[2] - gk0[2],
                                 kh1_cmd_natvb_gkeyw[3] - gk0[3], kh1_cmd_natvb_gkeyw[4] - gk0[4]);
                        memcpy(gk0, kh1_cmd_natvb_gkeyw, sizeof gk0);
                        if (kh1_cmd_natvb_gjoins != gj0 || kh1_natgumhome_n[0] + kh1_natgumhome_n[1] != gh0[0] + gh0[1])
                            vlog("kh1-vita: natvbjoin another state by test: cull %u, vertex form %u, texture or palette slot "
                                 "%u, key %u; of the Gummi's runs: %u joined, not joined %u after another command, %u another "
                                 "state (cull %u, vertex form %u, slot %u, key %u), %u a home before the draw's matrices' "
                                 "end, %u no room; gumhome=%d: hits at home 0 %u, at a home past 0 %u, copies "
                                 "made %u, not made (no room) %u\n",
                                 kh1_cmd_natvb_state[0] - st0[0], kh1_cmd_natvb_state[1] - st0[1],
                                 kh1_cmd_natvb_state[2] - st0[2], kh1_cmd_natvb_state[3] - st0[3], kh1_cmd_natvb_gjoins - gj0,
                                 kh1_cmd_natvb_gnojoin[0] - gn0[0], kh1_cmd_natvb_gnojoin[1] - gn0[1],
                                 kh1_cmd_natvb_gstate[0] - gs0[0], kh1_cmd_natvb_gstate[1] - gs0[1],
                                 kh1_cmd_natvb_gstate[2] - gs0[2], kh1_cmd_natvb_gstate[3] - gs0[3],
                                 kh1_cmd_natvb_gnojoin[2] - gn0[2], kh1_cmd_natvb_gnojoin[3] - gn0[3], kh1_natgumhome,
                                 kh1_natgumhome_n[0] - gh0[0], kh1_natgumhome_n[1] - gh0[1],
                                 kh1_natgumhome_n[2] - gh0[2], kh1_natgumhome_n[3] - gh0[3]);
                        memcpy(st0, kh1_cmd_natvb_state, sizeof st0);
                        memcpy(gs0, kh1_cmd_natvb_gstate, sizeof gs0);
                        memcpy(gn0, kh1_cmd_natvb_gnojoin, sizeof gn0);
                        memcpy(gh0, kh1_natgumhome_n, sizeof gh0);
                        gj0 = kh1_cmd_natvb_gjoins;
                    }
                    memcpy(vn0, kh1_cmd_natvb_nojoin, sizeof vn0);
                    a0 = kh1_natvb_hits;
                    b0 = kh1_natvb_miss;
                    c0 = kh1_natvb_made;
                    d0b = kh1_natvb_stale;
                    e0 = kh1_natvb_evict;
                    f0b = kh1_natvb_noroom;
                    g0b = kh1_natvb_big;
                    x0 = kh1_vita_natvb_draws;
                    { /* 0.0.66 (vitagl.c vgldirect) */
                        extern int kh1_vita_vgldirect;
                        extern u32 kh1_vita_direct_draws, kh1_vita_direct_fall;
                        static u32 d0, f0;
                        vlog("kh1-vita: vgldirect=%d: %u native draws by vglDrawElementsPackedKH1, %u through glDrawElements "
                             "(the state not one stream)\n", kh1_vita_vgldirect, kh1_vita_direct_draws - d0,
                             kh1_vita_direct_fall - f0);
                        d0 = kh1_vita_direct_draws;
                        f0 = kh1_vita_direct_fall;
                    }
                    { /* 2026-11-13 (host/port/natobj.c, docs/native-objects-renderer.md O3): the shadow mode */
                        extern int kh1_natobj;
                        extern KH1NatObjStats kh1_natobj_stats;
                        static KH1NatObjStats z;
                        KH1NatObjStats *s = &kh1_natobj_stats;
                        if (kh1_natobj) {
                            vlog("kh1-vita: [O2] natobj reader on the Vita: %u parts read, %u refused (their chains not as the reader expects)\n",
                                 s->built, s->refused);
                            vlog("kh1-vita: [O3] natobj=1 (shadow): %u model draws, %u parts, %u drawn (%u found, %u read, %u "
                                 "refused, %u table full); %u natvb-ready parts a native draw takes; table %u entries; %u ms "
                                 "(%u reading)\n", s->models, s->parts, s->drawn, s->hits, s->built, s->refused, s->full,
                                 s->native, s->entries, s->us / 1000, s->build_us / 1000);
                            vlog("kh1-vita: [O3] natobj=1 chains: natone's %u, %u found as a part (by program P10 %u P11 %u P13 %u "
                                 "P15 %u P18 %u), %u no part at that address, %u another packet count\n", s->chains,
                                 s->matched, s->prog[10], s->prog[11], s->prog[13], s->prog[15], s->prog[18], s->nomatch,
                                 s->npkdiff);
                        }
                        z.entries = s->entries;
                        if (kh1_natobj >= 2) { /* O4 / O5: the native draws (natobj.c kh1_natobj_draw) */
                            extern KH1NatObjDraw kh1_natobj_drawn;
                            extern int kh1_natobj_pack;
                            extern volatile u32 kh1_vita_pictures;
                            static unsigned pic0;
                            KH1NatObjDraw *w = &kh1_natobj_drawn;
                            vlog("kh1-vita: [O4] natobj=2: %u parts drawn natively (%u packets not sent), %u meshes built (%u "
                                 "ms); sent as before: not a P18 / P11 / P15 part %u, its plan %u, over 31 bones %u, reserve full %u, "
                                 "another F / program %u, VU not at the program's entry %u, walker async %u, build failed %u; "
                                 "reserve %u of %u KiB, "
                                 "%u resets; natobjpack=%d: %u more draws for parts in bone groups\n", w->drawn, w->packets,
                                 w->built, w->mesh_us / 1000, w->no[0], w->no[1], w->no[2],
                                 w->no[3], w->no[4], w->no[5], w->no[6], w->no[7], w->reserve_used >> 10, w->reserve_bytes >> 10,
                                 w->resets, kh1_natobj_pack, w->groups);
                            { /* 2026-11-23 (step 2's leftovers): "not a P18 / P11 / P15 part" by why and program */
                                static u32 a0[5], p0[32];
                                char pb[256];
                                int o = 0, j;
                                u32 a[5];
                                for (j = 0; j < 5; j++) { a[j] = kh1_natobj_no0[j] - a0[j]; a0[j] = kh1_natobj_no0[j]; }
                                pb[0] = 0;
                                for (j = 0; j < 32; j++) {
                                    u32 v = kh1_natobj_no0p[j] - p0[j];
                                    p0[j] = kh1_natobj_no0p[j];
                                    if (v && o < 230) o += snprintf(pb + o, sizeof pb - (unsigned)o, " P%d %u", j, v);
                                }
                                static u32 vn0, va0;
                                vlog("kh1-vita: [O4] not a native part: no table entry %u, plan not ok %u, shadow flag %u, the "
                                     "part's program %u, the VU's program %u; by program:%s; natobjvu=%d: %u parts took the VU's "
                                     "program, %u parts read at the draw\n", a[0], a[1], a[2], a[3], a[4], o ? pb : " none",
                                     kh1_natobj_vuprog, kh1_natobj_vuprog_n - vn0, kh1_natobj_vuadd_n - va0);
                                vn0 = kh1_natobj_vuprog_n;
                                va0 = kh1_natobj_vuadd_n;
                            }
                            { /* 2026-11-20 (natobj13): the skinned parts (P13's) */
                                extern int kh1_natobj_p13;
                                const u32 *q = w->p13no;
                                vlog("kh1-vita: [O4] natobj13=%d: %u skinned parts drawn natively; meshes refused: bones %u, a slot "
                                     "from before the part %u, index stream %u, palette %u, weight %u, room %u, PRIM %u, record %u\n",
                                     kh1_natobj_p13, w->p13, q[1], q[2], q[3], q[4], q[5], q[6], q[7], q[8]);
                                { /* #312 (natobj.c natobjevict): the reserve's rooms given back this window */
                                    extern int kh1_natobj_evict;
                                    extern u32 kh1_natobj_evict_n[5];
                                    static u32 e0[5];
                                    u32 d[5], j;
                                    for (j = 0; j < 5; j++) d[j] = kh1_natobj_evict_n[j] - e0[j], e0[j] = kh1_natobj_evict_n[j];
                                    vlog("kh1-vita: [O4] natobjevict=%d: %u meshes evicted, %u dead rooms given back, %u b3870gpu "
                                         "sets retired, %u room searches with nothing the GPU is past, %u evicted for merged slots\n",
                                         kh1_natobj_evict, d[0], d[1], d[2], d[3], d[4]);
                                }
                                {
                                    extern int kh1_natobj_fdlate;
                                    extern u32 kh1_natobj_fdn[2];
                                    static u32 fd0[2];
                                    vlog("kh1-vita: [O4] natobjfd=%d: bone matrix copies into the packets left out %u, made late "
                                         "(the part on its chain) %u\n", kh1_natobj_fdlate, kh1_natobj_fdn[0] - fd0[0],
                                         kh1_natobj_fdn[1] - fd0[1]);
                                    fd0[0] = kh1_natobj_fdn[0];
                                    fd0[1] = kh1_natobj_fdn[1];
                                }
                            }
                            vlog("kh1-vita: [O5] natobj=2: %u pictures this window; %u of %u drawn parts native (%u%%)\n",
                                 kh1_vita_pictures - pic0, w->drawn, s->drawn, s->drawn ? w->drawn * 100 / s->drawn : 0);
                            pic0 = kh1_vita_pictures;
                            { /* 2026-11-16: the parts that alternate between the native draw and the chain (natobj.c) */
                                int kh1_natobj_flip_line(char *b, int n);
                                static char fb[1024];
                                kh1_natobj_flip_line(fb, sizeof fb);
                                vlog("%s\n", fb);
                            }
                            { u32 ru = w->reserve_used, rb = w->reserve_bytes, rs = w->resets;
                              kh1_vita_perfcount_natobj_window(); /* #310: natobj.* go on as running totals */
                              memset(w, 0, sizeof *w);
                              w->reserve_used = ru; w->reserve_bytes = rb; w->resets = rs; }
                        }
                        *s = z;
                    }
                    { /* 2026-11-13 (host/ovr/mdl.c objstat, docs/native-objects-renderer.md O1): the model draws */
                        extern int kh1_objstat;
                        extern u32 kh1_objstat_n[8];
                        void kh1_objstat_reset(void);
                        if (kh1_objstat)
                            vlog("kh1-vita: [O1] objstat=1: %u model draws (%u skinned), %u distinct models (%u more past the "
                                 "table), %u draws unmoved since their model's last; %u bones, %u parts, %u of them drawn\n",
                                 kh1_objstat_n[0], kh1_objstat_n[4], kh1_objstat_n[5], kh1_objstat_n[6], kh1_objstat_n[7],
                                 kh1_objstat_n[1], kh1_objstat_n[2], kh1_objstat_n[3]);
                        kh1_objstat_reset();
                    }
                    { /* 2026-11-13 (vitagl.c drawsplit): a packed draw's cost by phase, the draws by kind */
                        /* (vgl_kh1_split*: the vitaGL fork's phase timers, weak: a fork without them reads 0) */
                        extern int kh1_vita_drawsplit, vgl_kh1_split __attribute__((weak));
                        extern u32 kh1_vita_ds_n, kh1_vita_ds_prep_us, kh1_vita_ds_call_us, kh1_vita_ds_kind[3];
                        extern u32 vgl_kh1_split_n __attribute__((weak)), vgl_kh1_split_us[5] __attribute__((weak));
                        static u32 n0, p0, c0, k0[3], vn0, vu0[5];
                        u32 vsn = &vgl_kh1_split_n ? vgl_kh1_split_n : 0, vsu[5] = { 0, 0, 0, 0, 0 };
                        u32 n = kh1_vita_ds_n - n0, vn = vsn - vn0, j;
                        u32 vu[5];
                        for (j = 0; vgl_kh1_split_us && j < 5; j++) vsu[j] = vgl_kh1_split_us[j];
                        for (j = 0; j < 5; j++) vu[j] = vsu[j] - vu0[j];
                        if (kh1_vita_drawsplit)
                            vlog("kh1-vita: drawsplit=1: draws map %u, other native %u, ring %u; packed draws sampled %u: "
                                 "port %u.%02u us, call %u.%02u us; in the call (%u sampled): scene+frag %u.%02u, textures "
                                 "%u.%02u, vertex program %u.%02u, uniforms %u.%02u, stream+draw %u.%02u us\n",
                                 kh1_vita_ds_kind[0] - k0[0], kh1_vita_ds_kind[1] - k0[1], kh1_vita_ds_kind[2] - k0[2], n,
                                 n ? (kh1_vita_ds_prep_us - p0) / n : 0, n ? (kh1_vita_ds_prep_us - p0) * 100 / n % 100 : 0,
                                 n ? (kh1_vita_ds_call_us - c0) / n : 0, n ? (kh1_vita_ds_call_us - c0) * 100 / n % 100 : 0,
                                 vn, vn ? vu[0] / vn : 0, vn ? vu[0] * 100 / vn % 100 : 0, vn ? vu[1] / vn : 0,
                                 vn ? vu[1] * 100 / vn % 100 : 0, vn ? vu[2] / vn : 0, vn ? vu[2] * 100 / vn % 100 : 0,
                                 vn ? vu[3] / vn : 0, vn ? vu[3] * 100 / vn % 100 : 0, vn ? vu[4] / vn : 0,
                                 vn ? vu[4] * 100 / vn % 100 : 0);
                        { /* 2026-11-14 (the precomputed draws' proof of concept): by kind, the sampled draws' port and call,
                           * and the draws that set nothing (only their vertices and indices differ from the draw before) */
                            extern u32 kh1_vita_dk_n[3], kh1_vita_dk_smp[3], kh1_vita_dk_port[3], kh1_vita_dk_call[3],
                                kh1_vita_dk_rep[3], kh1_vita_dk_texonly[3];
                            static u32 a0[3], b0[3], c0k[3], d0[3], e0[3], f0k[3];
                            u32 kk, nn[3], ss[3], pp[3], cc[3], rr[3], tt[3];
                            for (kk = 0; kk < 3; kk++) {
                                tt[kk] = kh1_vita_dk_texonly[kk] - f0k[kk];
                                nn[kk] = kh1_vita_dk_n[kk] - a0[kk];
                                ss[kk] = kh1_vita_dk_smp[kk] - b0[kk];
                                pp[kk] = kh1_vita_dk_port[kk] - c0k[kk];
                                cc[kk] = kh1_vita_dk_call[kk] - d0[kk];
                                rr[kk] = kh1_vita_dk_rep[kk] - e0[kk];
                            }
                            { /* (drawrep: the draws handed over with the state before kept) */
                                extern int kh1_vita_drawrep;
                                extern volatile u32 kh1_vita_rep_n, kh1_vita_rep_no, kh1_vita_rep_smp, kh1_vita_rep_us,
                                    kh1_vita_rep_tex;
                                extern u32 vgl_kh1_same_n, vgl_kh1_tex_n;
                                static u32 r0, rn0, rs0, ru0, rt0;
                                u32 rs = kh1_vita_rep_smp - rs0, ru = kh1_vita_rep_us - ru0;
                                if (kh1_vita_drawrep)
                                    vlog("kh1-vita: drawrep=%d: %u draws with the state before kept, %u of them with only the "
                                         "texture bound again (%u.%02u us each, sampled), %u the fork refused (its state had "
                                         "moved); the fork's counts %u / %u\n", kh1_vita_drawrep, kh1_vita_rep_n - r0,
                                         kh1_vita_rep_tex - rt0, rs ? ru / rs : 0, rs ? ru * 100 / rs % 100 : 0,
                                         kh1_vita_rep_no - rn0, vgl_kh1_same_n, vgl_kh1_tex_n);
                                { /* (step 3's measure: the short path's draws split, sampled; each clock read ~0.68 us) */
                                    extern volatile u32 kh1_vita_rep_split[2][3], kh1_vita_rep_split_n[2];
                                    extern u32 vgl_kh1_rep_us[3], vgl_kh1_rep_n, vgl_kh1_rep_same_n;
                                    static u32 sp0[2][3], sn0[2], fu0[3], fn0, fs0;
                                    u32 sp[2][3], sn[2], fu[3], fn = vgl_kh1_rep_n - fn0, fs = vgl_kh1_rep_same_n - fs0;
                                    int i2, j2;
                                    for (i2 = 0; i2 < 2; i2++) {
                                        sn[i2] = kh1_vita_rep_split_n[i2] - sn0[i2];
                                        sn0[i2] = kh1_vita_rep_split_n[i2];
                                        for (j2 = 0; j2 < 3; j2++) {
                                            u32 v = kh1_vita_rep_split[i2][j2] - sp0[i2][j2];
                                            sp0[i2][j2] = kh1_vita_rep_split[i2][j2];
                                            sp[i2][j2] = sn[i2] ? v * 100 / sn[i2] : 0;
                                        }
                                    }
                                    for (j2 = 0; j2 < 3; j2++) {
                                        u32 v = vgl_kh1_rep_us[j2] - fu0[j2], d = j2 < 2 ? fn : fs;
                                        fu0[j2] = vgl_kh1_rep_us[j2];
                                        fu[j2] = d ? v * 100 / d : 0;
                                    }
                                    fn0 = vgl_kh1_rep_n;
                                    fs0 = vgl_kh1_rep_same_n;
                                    if (kh1_vita_drawrep && kh1_vita_drawsplit)
                                        vlog("kh1-vita: drawrep split (us each, sampled): same texture %u draws: bookkeeping "
                                             "%u.%02u, compare %u.%02u, fork call %u.%02u (in it the stream + draw %u.%02u, %u "
                                             "samples); texture rebound %u draws: %u.%02u, %u.%02u, %u.%02u (in it the textures "
                                             "%u.%02u, the stream + draw %u.%02u, %u samples)\n",
                                             sn[0], sp[0][0] / 100, sp[0][0] % 100, sp[0][1] / 100, sp[0][1] % 100,
                                             sp[0][2] / 100, sp[0][2] % 100, fu[2] / 100, fu[2] % 100, fs,
                                             sn[1], sp[1][0] / 100, sp[1][0] % 100, sp[1][1] / 100, sp[1][1] % 100,
                                             sp[1][2] / 100, sp[1][2] % 100, fu[0] / 100, fu[0] % 100, fu[1] / 100,
                                             fu[1] % 100, fn);
                                }
                                rt0 = kh1_vita_rep_tex;
                                r0 = kh1_vita_rep_n;
                                rn0 = kh1_vita_rep_no;
                                rs0 = kh1_vita_rep_smp;
                                ru0 = kh1_vita_rep_us;
                            }
                            if (kh1_vita_drawsplit)
                                vlog("kh1-vita: drawsplit by kind: map %u draws (%u set nothing, %u only the texture), port "
                                     "%u.%02u + call %u.%02u us; other native %u (%u, %u), %u.%02u + %u.%02u us; ring %u (%u)\n",
                                     nn[0], rr[0], tt[0],
                                     ss[0] ? pp[0] / ss[0] : 0, ss[0] ? pp[0] * 100 / ss[0] % 100 : 0, ss[0] ? cc[0] / ss[0] : 0,
                                     ss[0] ? cc[0] * 100 / ss[0] % 100 : 0, nn[1], rr[1], tt[1], ss[1] ? pp[1] / ss[1] : 0,
                                     ss[1] ? pp[1] * 100 / ss[1] % 100 : 0, ss[1] ? cc[1] / ss[1] : 0,
                                     ss[1] ? cc[1] * 100 / ss[1] % 100 : 0, nn[2], rr[2]);
                            memcpy(a0, kh1_vita_dk_n, sizeof a0);
                            memcpy(b0, kh1_vita_dk_smp, sizeof b0);
                            memcpy(c0k, kh1_vita_dk_port, sizeof c0k);
                            memcpy(d0, kh1_vita_dk_call, sizeof d0);
                            memcpy(e0, kh1_vita_dk_rep, sizeof e0);
                            memcpy(f0k, kh1_vita_dk_texonly, sizeof f0k);
                        }
                        { /* the port's part split, and the state changes */
                            extern u32 kh1_vita_ds_part[5], kh1_vita_ds_set[4];
                            static u32 pp0[5], ss0[4];
                            u32 pp[5];
                            for (j = 0; j < 5; j++) pp[j] = kh1_vita_ds_part[j] - pp0[j];
                            if (kh1_vita_drawsplit)
                                vlog("kh1-vita: drawsplit port part: checks %u.%02u, program+pipeline+stencil+cull %u.%02u, "
                                     "texture+uniforms %u.%02u, matrices %u.%02u, attributes %u.%02u us; changes over all "
                                     "draws: program %u, pipeline %u, stencil %u, cull %u\n",
                                     n ? pp[0] / n : 0, n ? pp[0] * 100 / n % 100 : 0, n ? pp[1] / n : 0,
                                     n ? pp[1] * 100 / n % 100 : 0, n ? pp[2] / n : 0, n ? pp[2] * 100 / n % 100 : 0,
                                     n ? pp[3] / n : 0, n ? pp[3] * 100 / n % 100 : 0, n ? pp[4] / n : 0,
                                     n ? pp[4] * 100 / n % 100 : 0, kh1_vita_ds_set[0] - ss0[0], kh1_vita_ds_set[1] - ss0[1],
                                     kh1_vita_ds_set[2] - ss0[2], kh1_vita_ds_set[3] - ss0[3]);
                            for (j = 0; j < 5; j++) pp0[j] = kh1_vita_ds_part[j];
                            for (j = 0; j < 4; j++) ss0[j] = kh1_vita_ds_set[j];
                        }
                        n0 = kh1_vita_ds_n;
                        p0 = kh1_vita_ds_prep_us;
                        c0 = kh1_vita_ds_call_us;
                        vn0 = vsn;
                        for (j = 0; j < 3; j++) k0[j] = kh1_vita_ds_kind[j];
                        for (j = 0; j < 5; j++) vu0[j] = vsu[j];
                        if (&vgl_kh1_split) vgl_kh1_split = kh1_vita_drawsplit;
                    }
                    { /* 0.0.96 (vitagl.c unirows): the vertex uniform uploads that copied only the draw's rows */
                        extern int kh1_vita_unirows;
                        extern u32 kh1_vita_unirows_named, vgl_kh1_vrow_copies, vgl_kh1_vrow_bytes;
                        static u32 n0, c0r, b0r;
                        vlog("kh1-vita: unirows=%d: %u native draws named their rows, %u uploads copied only those "
                             "(%u KiB)\n", kh1_vita_unirows, kh1_vita_unirows_named - n0, vgl_kh1_vrow_copies - c0r,
                             (vgl_kh1_vrow_bytes - b0r) >> 10);
                        { /* 2026-11-14 (pipes.c statememo / primfirst, cmdbuf.c keymemo, natdraw.c natfold): the recording's cuts */
                            extern int kh1_pipes_statememo, kh1_pipes_primfirst, kh1_cmd_keymemo, kh1_nat_foldfast;
                            extern u32 kh1_pipes_sm_ops, kh1_pipes_sm_hits, kh1_pipes_sm_bad, kh1_pipes_pf_ops, kh1_pipes_pf_steady,
                                kh1_cmd_keymemo_asked, kh1_cmd_keymemo_made, kh1_cmd_keymemo_bad, kh1_nat_fold_n, kh1_nat_fold_bad;
                            static u32 so0, sh0, po0, ps0, ka0, km0, fn0, rs0;
                            vlog("kh1-vita: statememo=%d: %u state ops, %u from kept states (check: %u differ); keymemo=%d: %u "
                                 "batch keys asked for, %u built (check: %u differ); primfirst=%d: %u GS path primitive ops, %u "
                                 "steady from their first primitive; natfold=%d: %u matrices folded (check: %u differ); natrecskip=%d: %u native draws not copied into "
                 "a column group's record\n",
                                 kh1_pipes_statememo, kh1_pipes_sm_ops - so0, kh1_pipes_sm_hits - sh0, kh1_pipes_sm_bad,
                                 kh1_cmd_keymemo, kh1_cmd_keymemo_asked - ka0, kh1_cmd_keymemo_made - km0, kh1_cmd_keymemo_bad,
                                 kh1_pipes_primfirst, kh1_pipes_pf_ops - po0, kh1_pipes_pf_steady - ps0, kh1_nat_foldfast,
                                 kh1_nat_fold_n - fn0, kh1_nat_fold_bad, kh1_cmd_natrecskip, kh1_cmd_natrecskip_n - rs0);
                            rs0 = kh1_cmd_natrecskip_n;
                            so0 = kh1_pipes_sm_ops;
                            sh0 = kh1_pipes_sm_hits;
                            po0 = kh1_pipes_pf_ops;
                            ps0 = kh1_pipes_pf_steady;
                            ka0 = kh1_cmd_keymemo_asked;
                            km0 = kh1_cmd_keymemo_made;
                            fn0 = kh1_nat_fold_n;
                        }
                        { /* 2026-11-16 (cmdptr, docs/cmd-state-ptr.md): draw commands pointing at a kept record */
                            extern u32 kh1_vita_uni_slotkept;
                            static u32 cn0, ck0, cu0, cc0, cs0;
                            vlog("kh1-vita: cmdptr=%d: %u draw commands with a record of their own, %u pointing at the one "
                                 "before, %u its uniform slot too, %u widened copies; %u draws' uniforms kept by slot\n",
                                 kh1_cmd_cmdptr, kh1_cmd_cmdptr_new - cn0, kh1_cmd_cmdptr_kept - ck0,
                                 kh1_cmd_cmdptr_ukept - cu0, kh1_cmd_cmdptr_cow - cc0, kh1_vita_uni_slotkept - cs0);
                            cn0 = kh1_cmd_cmdptr_new;
                            ck0 = kh1_cmd_cmdptr_kept;
                            cu0 = kh1_cmd_cmdptr_ukept;
                            cc0 = kh1_cmd_cmdptr_cow;
                            cs0 = kh1_vita_uni_slotkept;
                        }
                        static u32 pb0, pp0;
                        vlog("kh1-vita: primbulk=%d: %u GS path primitives joined in bulk, in %u puts\n", kh1_cmd_primbulk,
                             kh1_cmd_primbulk_prims - pb0, kh1_cmd_primbulk_puts - pp0);
                        pb0 = kh1_cmd_primbulk_prims;
                        pp0 = kh1_cmd_primbulk_puts;
                        {
                            static u32 xh0, xn0;
                            vlog("kh1-vita: xjoin=%d: %u GS path primitives went on in the open draw across transfers, "
                                 "%u asked and not\n", kh1_cmd_xjoin, kh1_cmd_xjoin_hits - xh0, kh1_cmd_xjoin_no - xn0);
                            xh0 = kh1_cmd_xjoin_hits;
                            xn0 = kh1_cmd_xjoin_no;
                        }
                        { /* 2026-11-16 (cmdbuf.h shcopy): captures copied, frames copied in, and why the others were not */
                            static u32 sc0, sf0, sw0[KH1_SHCOPY_WHYS];
                            u32 w, n = 0;
                            char wl[160];
                            wl[0] = 0;
                            for (w = 1; w < KH1_SHCOPY_WHYS; w++) {
                                if (kh1_cmd_shcopy_whyn[w] != sw0[w] && n < 6) {
                                    snprintf(wl + strlen(wl), sizeof wl - strlen(wl), " %u x%u", w, kh1_cmd_shcopy_whyn[w] - sw0[w]);
                                    n++;
                                }
                                sw0[w] = kh1_cmd_shcopy_whyn[w];
                            }
                            vlog("kh1-vita: shcopy=%d: %u captures copied in %u frames; frames left alone by check:%s\n", kh1_cmd_shcopy,
                                 kh1_cmd_shcopy_n - sc0, kh1_cmd_shcopy_frames - sf0, n ? wl : " none");
                            sc0 = kh1_cmd_shcopy_n;
                            sf0 = kh1_cmd_shcopy_frames;
                        }
                        {
                            extern int kh1_vita_texpcache;
                            extern u32 kh1_vita_texp_set, kh1_vita_texp_kept;
                            static u32 ts0, tk0;
                            vlog("kh1-vita: texpcache=%d: texture modes set %u, kept %u\n", kh1_vita_texpcache,
                                 kh1_vita_texp_set - ts0, kh1_vita_texp_kept - tk0);
                            ts0 = kh1_vita_texp_set;
                            tk0 = kh1_vita_texp_kept;
                        }
                        n0 = kh1_vita_unirows_named;
                        c0r = vgl_kh1_vrow_copies;
                        b0r = vgl_kh1_vrow_bytes;
                    }
                }
                f0 = kh1_vu1_nd13_fail;
                fu0 = kh1_vu1_nd13_fail_us;
                h0 = kh1_vu1_nd_hand_us;
                h13 = kh1_vu1_nd13_hand_us;
                v0 = kh1_vu1_nd13_verts;
                m0 = kh1_vu1_nd13_multi;
                g0 = kh1_vu1_nd13_gpu2;
                n0 = kh1_vu1_drawn;
                d0 = kh1_pipes_nat_draws;
                t0 = kh1_pipes_nat_tris;
            }
            if (kh1_walkq_on) { /* 0.0.19: the walker, and the game thread's waits for it by reason */
                static u32 b0, s0[8], u0[8], h0;
                static const char *const why[6] = { "SyncPath(0)", "a chain in SPR or on a stack", "the frame before",
                                                    "the GS side's own work", "disc reads", "overlay DmaSync" };
                char line[512];
                int len = snprintf(line, sizeof line, "kh1-vita: walker (dmaasync=%d): %u ms busy; the game waited for it:",
                                   kh1_vita_dmaasync, (kh1_walkq_us_busy - b0) / 1000);
                u32 k;
                for (k = 0; k < 6; k++) {
                    if (kh1_walk_sync_n[k] != s0[k])
                        len += snprintf(line + len, sizeof line - len, " %s %u (%u ms),", why[k], kh1_walk_sync_n[k] - s0[k],
                                        (kh1_walk_sync_us[k] - u0[k]) / 1000);
                    s0[k] = kh1_walk_sync_n[k];
                    u0[k] = kh1_walk_sync_us[k];
                }
                vlog("%s %u sends walked on the game thread\n", line, kh1_walk_here_n - h0);
                b0 = kh1_walkq_us_busy;
                h0 = kh1_walk_here_n;
            }
            if (kh1_gsq_on) { /* session 141: the GS side's worker (the recording above is its time now) */
                static u32 pw0, pn0; /* 2026-11-01: natref's pool, its room waited for */
                vlog("kh1-vita: gs worker%s: %u ms busy; the game waited %u ms for it (%u waits); native payloads %s, "
                     "%u ms waiting for pool room (%u waits)\n", kh1_gsq_gq ? " (gsworker=0: its ops on the gpu thread)" : kh1_gsq_inline ? " (gsworker=2: its ops on the game thread)" : "",
                     (kh1_gsq_us_busy - gbusy0) / 1000, (kh1_gsq_us_wait - gwait0) / 1000, kh1_gsq_waits - gwaits0,
                     kh1_pool_on && kh1_dma_natref ? kh1_dma_natbulk ? "by reference, counted in bulk (natref=1)"
                                                                     : "by reference (natref=1 natbulk=0)"
                                                   : "copied (natref=0)",
                     (kh1_pool_us_wait - pw0) / 1000, kh1_pool_waits - pn0);
                pw0 = kh1_pool_us_wait;
                pn0 = kh1_pool_waits;
                if (kh1_pool_on && kh1_dma_natref && kh1_dma_natdirect) { /* 2026-11-02 */
                    static u32 dn0, mn0, de0, wh0;
                    vlog("kh1-vita: natdirect=1: %u payloads straight to the GPU thread, %u read by the GS worker (a PRIM "
                         "change among their records); %u native ops ended by the worker; %u taken whole (natwhole)\n",
                         kh1_dma_nat_direct_n - dn0, kh1_dma_nat_mixed_n - mn0, kh1_pipes_nat_dir_ends - de0,
                         kh1_pipes_nat_wholes - wh0);
                    wh0 = kh1_pipes_nat_wholes;
                    dn0 = kh1_dma_nat_direct_n;
                    mn0 = kh1_dma_nat_mixed_n;
                    de0 = kh1_pipes_nat_dir_ends;
                }
                if (kh1_ndt_on) { /* 2026-11-22 (ndtime): w_native_dir's parts, gsregs.h KH1_NDT_* (1 payload in 4, x4) */
                    static u32 n0[KH1_NDT_N];
                    u32 d[KH1_NDT_N], i;
                    for (i = 0; i < KH1_NDT_N; i++) {
                        d[i] = kh1_ndt[i] - n0[i];
                        n0[i] = kh1_ndt[i];
                    }
#define NDT_MS(k) (d[k] * 4 / 1000)
                    vlog("kh1-vita: ndtime=1: w_native_dir's payloads (1 in 4 timed, x4; ms): all %u; PRIM write %u, draw "
                         "lookup %u, GS memory's targets %u (found again %u); open op ended %u (%u), state %u (of it: "
                         "objtex waits done %u (%u), new state ops %u (%u), texture lookups %u (%u)); the GPU thread's op "
                         "put %u; %u payloads\n",
                         NDT_MS(KH1_NDT_ALL), NDT_MS(KH1_NDT_PRIM), NDT_MS(KH1_NDT_FIND), NDT_MS(KH1_NDT_GSMEM),
                         d[KH1_NDT_DMISS] * 4, NDT_MS(KH1_NDT_FLUSH), d[KH1_NDT_FLUSHN] * 4, NDT_MS(KH1_NDT_STATE),
                         NDT_MS(KH1_NDT_OT), d[KH1_NDT_OTN] * 4, NDT_MS(KH1_NDT_SPUT), d[KH1_NDT_SNEW] * 4,
                         NDT_MS(KH1_NDT_TEX), d[KH1_NDT_TEXN] * 4, NDT_MS(KH1_NDT_PUT), d[KH1_NDT_PAYLOADS] * 4);
#undef NDT_MS
                    {
                        static u32 o0[KH1_PIPES_OTB_N];
                        u32 e[KH1_PIPES_OTB_N];
                        for (i = 0; i < KH1_PIPES_OTB_N; i++) {
                            e[i] = kh1_pipes_otb[i] - o0[i];
                            o0[i] = kh1_pipes_otb[i];
                        }
                        static u32 k0[KH1_TCK_N];
                        u32 kp[KH1_TCK_N];
                        for (i = 0; i < KH1_TCK_N; i++) {
                            kp[i] = kh1_texcache_kpath[i] - k0[i];
                            k0[i] = kh1_texcache_kpath[i];
                        }
                        vlog("kh1-vita: otsmp=%d: objtex's binds (ms): the key %u, the cache's lookup %u, the palette %u, "
                             "the ops put %u; samples asked %u, hashed %u (%u KiB of them whole); patches keyed %u; "
                             "otalias=%d: lookups answered by the key's index %u, an alias %u, the slot scan %u, an "
                             "entry's bytes %u (its key another address %u, another sample %u, other %u), a decode %u\n",
                             kh1_pipes_otsmp, e[KH1_OTB_KEY] / 1000, e[KH1_OTB_GET] / 1000, e[KH1_OTB_PAL] / 1000,
                             e[KH1_OTB_PUT] / 1000, e[KH1_OTB_ASKED], e[KH1_OTB_HASHED], e[KH1_OTB_BYTES] / 1024,
                             e[KH1_OTB_PATCHES], kh1_texcache_kalias_on, kp[KH1_TCK_SIDX], kp[KH1_TCK_ALIAS],
                             kp[KH1_TCK_SCAN], kp[KH1_TCK_BYTES_A] + kp[KH1_TCK_BYTES_S] + kp[KH1_TCK_BYTES_O],
                             kp[KH1_TCK_BYTES_A], kp[KH1_TCK_BYTES_S], kp[KH1_TCK_BYTES_O], kp[KH1_TCK_DECODE]);
                    }
                }
                { /* 2026-11-02: what the GS worker's blocks (w_block) carry: the IMAGE pieces' share of their time */
                    static u32 bn0, bq0, in0, iq0, is0, iu0;
                    vlog("kh1-vita: gs blocks: %u blocks, %u K qwords; images in them and the kicks: %u pieces, %u KiB, %u "
                         "skipped as the same bytes, %u ms\n", kh1_dma_blk_n - bn0, (kh1_dma_blk_qw - bq0) / 1000,
                         kh1_dma_img_n - in0, (kh1_dma_img_qw - iq0) / 64, kh1_dma_img_same - is0,
                         (kh1_dma_img_us - iu0) / 1000);
                    { /* 2026-11-04: the stored-block cache (gsmem.c kb_*, texblk=) */
                        extern u32 kh1_dma_img_kb_qw, kh1_dma_img_kb_us, kh1_dma_img_same_qw, kh1_dma_img_same_us;
                        static u32 th0, tbk0, tm0, tk0, tr0, kq0, ku0, sq0, su0, bu0;
                        vlog("kh1-vita: texblk=%d: %u uploads from kept blocks (%u blocks, %u unchanged), %u not found, %u "
                             "kept, %u pool resets; image pieces: from kept blocks %u KiB in %u ms, other same bytes %u KiB "
                             "in %u ms, stored %u KiB in %u ms\n", kh1_gsmem_texblk, kh1_gsmem_kb_hits - th0,
                             kh1_gsmem_kb_blocks - tbk0, kh1_gsmem_kb_same - bu0, kh1_gsmem_kb_misses - tm0,
                             kh1_gsmem_kb_keeps - tk0, kh1_gsmem_kb_resets - tr0, (kh1_dma_img_kb_qw - kq0) / 64,
                             (kh1_dma_img_kb_us - ku0) / 1000, (kh1_dma_img_same_qw - sq0) / 64,
                             (kh1_dma_img_same_us - su0) / 1000,
                             (kh1_dma_img_qw - iq0 - (kh1_dma_img_kb_qw - kq0) - (kh1_dma_img_same_qw - sq0)) / 64,
                             (kh1_dma_img_us - iu0 - (kh1_dma_img_kb_us - ku0) - (kh1_dma_img_same_us - su0)) / 1000);
                        { /* 0.0.64 (gsmem.c imgtrust) */
                            extern int kh1_gsmem_imgtrust;
                            extern u32 kh1_gsmem_trust_hits, kh1_gsmem_trust_full, kh1_gsmem_trust_bad;
                            static u32 h0, f0, b0;
                            vlog("kh1-vita: imgtrust=%d: %u uploads taken as the same by a sample, %u checked whole; %u "
                                 "trusted ones changed when checked whole\n", kh1_gsmem_imgtrust, kh1_gsmem_trust_hits - h0,
                                 kh1_gsmem_trust_full - f0, kh1_gsmem_trust_bad - b0);
                            h0 = kh1_gsmem_trust_hits;
                            f0 = kh1_gsmem_trust_full;
                            b0 = kh1_gsmem_trust_bad;
                        }
                        kq0 = kh1_dma_img_kb_qw;
                        ku0 = kh1_dma_img_kb_us;
                        sq0 = kh1_dma_img_same_qw;
                        su0 = kh1_dma_img_same_us;
                        bu0 = kh1_gsmem_kb_same;
                        th0 = kh1_gsmem_kb_hits;
                        tbk0 = kh1_gsmem_kb_blocks;
                        tm0 = kh1_gsmem_kb_misses;
                        tk0 = kh1_gsmem_kb_keeps;
                        tr0 = kh1_gsmem_kb_resets;
                    }
                    { /* 2026-11-07: kept blocks copied when read (gsmem.c lz_*, kblazy=), PATH2 packets whole (p2join=),
                       * and the texture check (pipes.c tex_check, texcheck=) */
                        extern int kh1_pipes_texcheck;
                        extern u32 kh1_pipes_tc_n, kh1_pipes_tc_bad;
                        static u32 lb0, lc0, lf0, cn0, cb0;
                        vlog("kh1-vita: kblazy=%d p2join=%d: %u kept blocks left to copy, %u copied when read, %u flushes "
                             "of all; texcheck=%d: %u textures checked, %u differ\n", kh1_gsmem_kblazy, kh1_dma_p2join,
                             kh1_gsmem_lz_blocks - lb0, kh1_gsmem_lz_copied - lc0, kh1_gsmem_lz_flushes - lf0,
                             kh1_pipes_texcheck, kh1_pipes_tc_n - cn0, kh1_pipes_tc_bad - cb0);
                        { /* stage 7: local copies with only their own waiting blocks copied in (gsmem.c, lzcopy=) */
                            static u32 lzc0;
                            static u32 cpn0, cpp0, cpf0, cpu0, cpb0;
                            vlog("kh1-vita: lzcopy=%d: %u local copies with only their own blocks copied in; cpfast=%d: %u local "
                                 "copies (%u K pixels), %u by their address tables, %u ms; cpblk=%d: %u by whole blocks\n", kh1_gsmem_lzcopy,
                                 kh1_gsmem_lzcopy_n - lzc0, kh1_gsmem_cpfast, kh1_gsmem_cp_n - cpn0,
                                 (kh1_gsmem_cp_px - cpp0) >> 10, kh1_gsmem_cp_fast - cpf0, (kh1_gsmem_cp_us - cpu0) / 1000,
                                 kh1_gsmem_cpblk, kh1_gsmem_cp_blk - cpb0);
                            cpb0 = kh1_gsmem_cp_blk;
                            lzc0 = kh1_gsmem_lzcopy_n;
                            cpn0 = kh1_gsmem_cp_n;
                            cpp0 = kh1_gsmem_cp_px;
                            cpf0 = kh1_gsmem_cp_fast;
                            cpu0 = kh1_gsmem_cp_us;
                        }
                        { /* 2026-11-10 (stage 4): uploads bound to their source (gsmem.c texsrc), check mode */
                            extern u32 kh1_pipes_tsc_n, kh1_pipes_tsc_bad, kh1_dma_img_src_qw, kh1_dma_img_src_us;
                            extern u32 kh1_gsmem_src_put_us;
                            static u32 sb0, sr0, sk0, ss0, sm0, sd0, sq0, su0, tn0, tb0, sp0;
                            vlog("kh1-vita: texsrc=%d: %u uploads bound to their source (%u KiB in %u ms), %u of them "
                                 "the same binding again; %u blocks stored from a source when read (~%u ms; %u sources "
                                 "changed by then); %u textures decoded from a source; check: %u textures, %u differ\n",
                                 kh1_gsmem_texsrc, kh1_gsmem_src_binds + kh1_gsmem_src_repeats - sb0 - sr0,
                                 (kh1_dma_img_src_qw - sq0) / 64, (kh1_dma_img_src_us - su0) / 1000,
                                 kh1_gsmem_src_repeats - sr0, kh1_gsmem_src_stored - ss0,
                                 (kh1_gsmem_src_put_us - sp0) / 1000, kh1_gsmem_src_moved - sm0,
                                 kh1_gsmem_src_reads - sd0, kh1_pipes_tsc_n - tn0, kh1_pipes_tsc_bad - tb0);
                            sb0 = kh1_gsmem_src_binds;
                            sr0 = kh1_gsmem_src_repeats;
                            sk0 = kh1_gsmem_src_blocks;
                            ss0 = kh1_gsmem_src_stored;
                            sm0 = kh1_gsmem_src_moved;
                            sd0 = kh1_gsmem_src_reads;
                            sq0 = kh1_dma_img_src_qw;
                            su0 = kh1_dma_img_src_us;
                            tn0 = kh1_pipes_tsc_n;
                            tb0 = kh1_pipes_tsc_bad;
                            sp0 = kh1_gsmem_src_put_us;
                            (void)sk0;
                        }
                        { /* stage 4 part 2: the frame copy's notes (gsmem.c snapsrc), large uploads bound (gsimage.c ldsrc) */
                            extern int kh1_gs_ldsrc;
                            extern u32 kh1_gs_ld_src, kh1_gs_ld_drops;
                            extern u32 kh1_gsmem_sig_src, kh1_gsmem_src_undrawn, kh1_gsmem_src_views, kh1_gsmem_src_view_reads, kh1_gsmem_src_dropped;
                            static u32 n0, p0, a0, c0, b0, l0, d0, f0, r0, g0, u0, v0, w0, x0, bg0;
                            vlog("kh1-vita: snapsrc=%d ldsrc=%d: frame copies' notes %u (summed over takes), %u decoded by "
                                 "readers, %u blocks stored at a take for their age, %u large uploads' there; check: %u blocks, %u differ; large "
                                 "uploads bound to their copy %u, copies replaced %u (bindings given up %u, buffers freed "
                                 "%u); %u waiting blocks stored for a texture's signature; %u bindings kept over draw marks; %u lookups by a view of a binding, %u views decoded; %u waiting blocks dropped under a whole upload\n", kh1_gsmem_snapsrc, kh1_gs_ldsrc, kh1_gsmem_snp_left - n0, kh1_gsmem_snp_put - p0,
                                 kh1_gsmem_snp_aged - a0, kh1_gsmem_snp_big - bg0, kh1_gsmem_snp_checked - c0, kh1_gsmem_snp_bad - b0,
                                 kh1_gs_ld_src - l0, kh1_gs_ld_drops - d0, kh1_gsmem_src_forgot - f0,
                                 kh1_gsmem_src_freed - r0, kh1_gsmem_sig_src - g0, kh1_gsmem_src_undrawn - u0,
                                 kh1_gsmem_src_views - v0, kh1_gsmem_src_view_reads - w0,
                                 kh1_gsmem_src_dropped - x0);
                            x0 = kh1_gsmem_src_dropped;
                            v0 = kh1_gsmem_src_views;
                            w0 = kh1_gsmem_src_view_reads;
                            u0 = kh1_gsmem_src_undrawn;
                            g0 = kh1_gsmem_sig_src;
                            n0 = kh1_gsmem_snp_left;
                            p0 = kh1_gsmem_snp_put;
                            a0 = kh1_gsmem_snp_aged;
                            bg0 = kh1_gsmem_snp_big;
                            c0 = kh1_gsmem_snp_checked;
                            b0 = kh1_gsmem_snp_bad;
                            l0 = kh1_gs_ld_src;
                            d0 = kh1_gs_ld_drops;
                            f0 = kh1_gsmem_src_forgot;
                            r0 = kh1_gsmem_src_freed;
                        }
                        { /* stage 4 finish: blocks stored from a source by the reader that wanted them (gsmem.h) */
                            static const char *const wn[] = KH1_SBW_NAMES;
                            static u32 w0[KH1_SBW_KINDS];
                            char wb[640];
                            int o = 0, j;
                            for (j = 0; j < KH1_SBW_KINDS; j++) {
                                o += snprintf(wb + o, sizeof wb - o, " %s %u", wn[j], kh1_gsmem_sb_why[j] - w0[j]);
                                w0[j] = kh1_gsmem_sb_why[j];
                            }
                            vlog("kh1-vita: blocks stored from a source, by reader:%s\n", wb);
                        }
                        { /* stage 4 finish: the GPU thread's target uploads straight from a noted block's source */
                            extern volatile u32 kh1_vita_pendsrc_n, kh1_vita_pendsrc_checked, kh1_vita_pendsrc_bad;
                            static u32 s0, s1, s2;
                            u32 n = kh1_vita_pendsrc_n, c = kh1_vita_pendsrc_checked, b = kh1_vita_pendsrc_bad;
                            vlog("kh1-vita: pendsrc=%d: %u blocks into targets from their source; check: %u blocks, %u differ\n",
                                 kh1_gsmem_pendsrc, n - s0, c - s1, b - s2);
                            { /* #328 (vitagl.c gsreadsrc): GS memory blocks the GPU thread still read, by reader */
                                extern int kh1_vita_gsreadsrc;
                                extern volatile u32 kh1_vita_gsreads, kh1_vita_gsreads_k[2], kh1_vita_gsreads_src,
                                    kh1_vita_gsreadsrc_checked, kh1_vita_gsreadsrc_bad;
                                static u32 r0, r1, r2, r3, r4, r5;
                                u32 g = kh1_vita_gsreads, g0 = kh1_vita_gsreads_k[0], g1 = kh1_vita_gsreads_k[1],
                                    gs = kh1_vita_gsreads_src, gc = kh1_vita_gsreadsrc_checked, gb = kh1_vita_gsreadsrc_bad;
                                vlog("kh1-vita: gsreadsrc=%d: %u GS memory blocks read by the GPU thread (uploads into "
                                     "targets %u, loose textures %u), %u answered from sources; check: %u rectangles, %u "
                                     "differ\n", kh1_vita_gsreadsrc, g - r0, g0 - r1, g1 - r2, gs - r3, gc - r4, gb - r5);
                                r0 = g, r1 = g0, r2 = g1, r3 = gs, r4 = gc, r5 = gb;
                            }
                            {
                                extern int kh1_gsmem_clutsrc;
                                extern u32 kh1_gsmem_clutsrc_n, kh1_gsmem_clutsrc_same, kh1_gsmem_clutsrc_bad;
                                static u32 q0, q1, q2;
                                vlog("kh1-vita: clutsrc=%d: %u CLUT loads compared with their blocks' source, %u of them the "
                                     "same (nothing stored); check: %u blocks differ\n", kh1_gsmem_clutsrc,
                                     kh1_gsmem_clutsrc_n - q0, kh1_gsmem_clutsrc_same - q1, kh1_gsmem_clutsrc_bad - q2);
                                {
                                    extern int kh1_gsmem_texmulti;
                                    extern u32 kh1_gsmem_src_multi;
                                    static u32 m0;
                                    vlog("kh1-vita: texmulti=%d: %u texture lookups by a key over several bindings\n",
                                         kh1_gsmem_texmulti, kh1_gsmem_src_multi - m0);
                                    m0 = kh1_gsmem_src_multi;
                                }
                                {
                                    static u32 h0, h1, h2, h3;
                                    extern u32 kh1_pipes_pal_gets, kh1_pipes_pal_noid;
                                    static u32 g0, g1;
                                    vlog("kh1-vita: cluthash=%d: %u CLUT loads by their blocks' hashes, %u of them found kept, "
                                         "%u blocks hashed for them; check: %u differ; %u palettes looked up in the palette "
                                         "cache (%u with no kept conversion)\n", kh1_gsmem_cluthash,
                                         kh1_gsmem_cluthash_n - h0, kh1_gsmem_cluthash_same - h1,
                                         kh1_gsmem_cluthash_blk - h2, kh1_gsmem_cluthash_bad - h3, kh1_pipes_pal_gets - g0,
                                         kh1_pipes_pal_noid - g1);
                                    g0 = kh1_pipes_pal_gets;
                                    g1 = kh1_pipes_pal_noid;
                                    h0 = kh1_gsmem_cluthash_n;
                                    h1 = kh1_gsmem_cluthash_same;
                                    h2 = kh1_gsmem_cluthash_blk;
                                    h3 = kh1_gsmem_cluthash_bad;
                                }
                                {
                                    static u32 z0, z1, z2;
                                    vlog("kh1-vita: clutlazy=%d: %u 8-bit loads left their buffer copy waiting, %u copies made "
                                         "for a reader; check: %u differ\n", kh1_gsmem_clutlazy, kh1_gsmem_clutlazy_n - z0,
                                         kh1_gsmem_clutlazy_done - z1, kh1_gsmem_clutlazy_bad - z2);
                                    z0 = kh1_gsmem_clutlazy_n;
                                    z1 = kh1_gsmem_clutlazy_done;
                                    z2 = kh1_gsmem_clutlazy_bad;
                                }
                                {
                                    static u32 k0;
                                    vlog("kh1-vita: kbpages=%d: %u kept blocks passed over in pages not stored to since\n",
                                         kh1_gsmem_kbpages, kh1_gsmem_kbpages_left - k0);
                                    k0 = kh1_gsmem_kbpages_left;
                                }
                                {
                                    static u32 s0, s1, s2, s3, s4, s5;
                                    vlog("kh1-vita: srchash=%d: %u bound blocks took their hash from the memo, %u had none; "
                                         "%u not stored under an upload from kept blocks; check: %u differ; the memo "
                                         "started again %u times; srcsig=%d: %u waiting blocks stored for a signature\n",
                                         kh1_gsmem_srchash, kh1_gsmem_srchash_hits - s0, kh1_gsmem_srchash_miss - s1,
                                         kh1_gsmem_srchash_skip - s2, kh1_gsmem_srchash_bad - s3,
                                         kh1_gsmem_srchash_resets - s4, kh1_gsmem_srcsig, kh1_gsmem_srcsig_n - s5);
                                    s5 = kh1_gsmem_srcsig_n;
                                    s4 = kh1_gsmem_srchash_resets;
                                    s0 = kh1_gsmem_srchash_hits;
                                    s1 = kh1_gsmem_srchash_miss;
                                    s2 = kh1_gsmem_srchash_skip;
                                    s3 = kh1_gsmem_srchash_bad;
                                }
                                q0 = kh1_gsmem_clutsrc_n;
                                q1 = kh1_gsmem_clutsrc_same;
                                q2 = kh1_gsmem_clutsrc_bad;
                            }
                            s0 = n;
                            s1 = c;
                            s2 = b;
                        }
                        lb0 = kh1_gsmem_lz_blocks;
                        lc0 = kh1_gsmem_lz_copied;
                        lf0 = kh1_gsmem_lz_flushes;
                        cn0 = kh1_pipes_tc_n;
                        cb0 = kh1_pipes_tc_bad;
                    }
                    bn0 = kh1_dma_blk_n;
                    bq0 = kh1_dma_blk_qw;
                    in0 = kh1_dma_img_n;
                    iq0 = kh1_dma_img_qw;
                    is0 = kh1_dma_img_same;
                    iu0 = kh1_dma_img_us;
                }
                { /* 2026-11-02: w_block by sender (dmawalk.h): the code address that started each send (out/vita/kh1.elf names
                   * it, at the same offset as the gs worker ops' addresses), its time on the worker and its qwords by kind */
                    KH1DmaSender t[KH1_DMA_SENDERS];
                    char b[1024];
                    int n = kh1_dma_senders_take(t, KH1_DMA_SENDERS), i, j, k = 0;
                    for (i = 1; i < n; i++) /* by time, the largest first */
                        for (j = i; j > 0 && t[j].us > t[j - 1].us; j--) {
                            KH1DmaSender x = t[j];
                            t[j] = t[j - 1];
                            t[j - 1] = x;
                        }
                    b[0] = 0;
                    for (i = 0; i < n && i < 8 && k < (int)sizeof b - 160; i++)
                        k += snprintf(b + k, sizeof b - k, "%s%08x %u ms (%u blocks, %u K qw: %u tags, %u K packed, %u K A+D, "
                                      "%u K reglist, %u K image)", i ? ", " : "", t[i].who, t[i].us / 1000, t[i].blocks,
                                      t[i].qw / 1000, t[i].tags, t[i].pk / 1000, t[i].ad / 1000, t[i].rl / 1000,
                                      t[i].img / 1000);
                    vlog("kh1-vita: gs senders (w_block by the send's caller): %s\n", b);
                }
                { /* 2026-11-02: the worker's CLUT loads (pipes.c on_clut, clutskip=) and texture lookups (prim_state's) */
                    extern u32 kh1_pipes_clut_n, kh1_pipes_clut_skipped, kh1_pipes_clut_us, kh1_pipes_tex_n, kh1_pipes_tex_us,
                        kh1_pipes_tex_dec, kh1_pipes_tex_same;
                    extern int kh1_pipes_clutskip, kh1_pipes_texskip;
                    static u32 cn0, cs0, cu0, tn0, tu0, td0, ts0;
                    vlog("kh1-vita: gs worker's CLUT loads (clutskip=%d): %u, %u of them repeats left out, %u ms; texture "
                         "lookups (texskip=%d): %u, %u the last one's texture, %u decoded, %u ms\n", kh1_pipes_clutskip,
                         kh1_pipes_clut_n - cn0, kh1_pipes_clut_skipped - cs0, (kh1_pipes_clut_us - cu0) / 1000,
                         kh1_pipes_texskip, kh1_pipes_tex_n - tn0, kh1_pipes_tex_same - ts0, kh1_pipes_tex_dec - td0,
                         (kh1_pipes_tex_us - tu0) / 1000);
                    ts0 = kh1_pipes_tex_same;
                    if (kh1_natmapt1) { /* 2026-11-13 (natmap T1): the map's share, and the room's map textures */
                        const KH1PipesT1 *t = &kh1_pipes_t1;
                        static u32 a0, b0, c0, d0, e0, f0;
                        u32 i, bound = 0, again = 0, near = 0, nt = t->ntex < KH1_PIPES_T1_TEX ? t->ntex : KH1_PIPES_T1_TEX;
                        for (i = 0; i < nt; i++) {
                            bound += t->tex[i].src != 0;
                            again += t->tex[i].decodes != 0;
                            near += t->tex[i].src && t->tex[i].src + 0x400000u > kh1_natmap_cells_lo &&
                                    t->tex[i].src < kh1_natmap_cells_hi + 0x400000u;
                        }
                        vlog("kh1-vita: natmapt1=1: the map's CLUT loads %u (%u repeats left out), %u ms; its texture lookups %u "
                             "(%u decoded), %u ms; the room's map textures %u: %u exactly one texsrc binding (%u of those within "
                             "4 MiB of the cells %08x-%08x), %u decoded again while shown\n",
                             t->clut_n - a0, t->clut_skipped - b0, (t->clut_us - c0) / 1000, t->tex_n - d0, t->tex_dec - e0,
                             (t->tex_us - f0) / 1000, nt, bound, near, kh1_natmap_cells_lo, kh1_natmap_cells_hi, again);
                        for (i = 0; i < nt && i < 6; i++)
                            vlog("kh1-vita: natmapt1 tex %u: TEX0 %08x %08x, %u lookups, %u decoded, source %08x (%u bytes)\n", i,
                                 t->tex[i].hi, t->tex[i].lo, t->tex[i].lookups, t->tex[i].decodes, t->tex[i].src, t->tex[i].bytes);
                        a0 = t->clut_n;
                        b0 = t->clut_skipped;
                        c0 = t->clut_us;
                        d0 = t->tex_n;
                        e0 = t->tex_dec;
                        f0 = t->tex_us;
                    }
                    { /* 0.0.37: the lookups' parts (pipes.c tex_lookup) and the page / block lists made (gsmem.c) */
                        extern u32 kh1_pipes_tex_part_us[2], kh1_gsmem_tp_built, kh1_gsmem_tb_built;
                        static u32 p0[2], tp0, tb0;
                        vlog("kh1-vita: texture lookups' parts: %u ms the pages' stamp, %u the cache's get, the rest the "
                             "palette and the ops; %u page lists and %u block lists made\n",
                             (kh1_pipes_tex_part_us[0] - p0[0]) / 1000, (kh1_pipes_tex_part_us[1] - p0[1]) / 1000,
                             kh1_gsmem_tp_built - tp0, kh1_gsmem_tb_built - tb0);
                        p0[0] = kh1_pipes_tex_part_us[0];
                        p0[1] = kh1_pipes_tex_part_us[1];
                        tp0 = kh1_gsmem_tp_built;
                        tb0 = kh1_gsmem_tb_built;
                    }
                    { /* 0.0.46: the cache's get by the path that answered (texcache.c kh1_texcache_us) */
                        static u32 tp0[KH1_TEXCACHE_PATHS], dc0, dt0;
                        const KH1TexCache *tc = kh1_pipes_texcache_if();
                        u32 d[KH1_TEXCACHE_PATHS], j, dc = tc ? tc->decodes : 0, dt = tc ? tc->decoded : 0;
                        for (j = 0; j < KH1_TEXCACHE_PATHS; j++) {
                            d[j] = kh1_texcache_us[j] - tp0[j];
                            tp0[j] = kh1_texcache_us[j];
                        }
                        vlog("kh1-vita: texture cache's get by path: %u ms hinted stamp hits, %u the stamp scan, %u content "
                             "versions, %u block signatures, %u raw words, %u decodes (0.0.49: %u of them, %u K texels)\n",
                             d[0] / 1000, d[1] / 1000, d[2] / 1000, d[3] / 1000, d[4] / 1000, d[5] / 1000, dc - dc0,
                             (dt - dt0) >> 10);
                        dc0 = dc;
                        dt0 = dt;
                    }
                    { /* 2026-11-18 (#179, pipes.c texrefuse): the cache's refusals (texcache.c full) and the lookups
                       * answered from a kept one without asking the cache */
                        extern int kh1_pipes_texrefuse;
                        extern u32 kh1_pipes_tr_skips, kh1_pipes_tr_why[3], kh1_pipes_tr_retry[2];
                        const KH1TexCache *tc = kh1_pipes_texcache_if();
                        static u32 f0, k0, w0[3], r0[2];
                        u32 f = tc ? tc->full : 0;
                        vlog("kh1-vita: texrefuse=%d: %u lookups refused by the cache (not kept: the loose texture), %u of "
                             "them kept (%u the budget held by entries drawn this frame, %u every slot, %u no memory for "
                             "the texels); %u lookups answered from a kept refusal (not asked); kept ones asked again: %u "
                             "after the cache dropped an entry, %u after the period\n", kh1_pipes_texrefuse, f - f0,
                             kh1_pipes_tr_why[0] + kh1_pipes_tr_why[1] + kh1_pipes_tr_why[2] - w0[0] - w0[1] - w0[2],
                             kh1_pipes_tr_why[0] - w0[0], kh1_pipes_tr_why[1] - w0[1], kh1_pipes_tr_why[2] - w0[2],
                             kh1_pipes_tr_skips - k0, kh1_pipes_tr_retry[0] - r0[0], kh1_pipes_tr_retry[1] - r0[1]);
                        f0 = f;
                        k0 = kh1_pipes_tr_skips;
                        w0[0] = kh1_pipes_tr_why[0];
                        w0[1] = kh1_pipes_tr_why[1];
                        w0[2] = kh1_pipes_tr_why[2];
                        r0[0] = kh1_pipes_tr_retry[0];
                        r0[1] = kh1_pipes_tr_retry[1];
                    }
                    { /* 0.0.53: the cache's evictions and what its decodes were (texcache.c), and newlib's heap in use */
                        const KH1TexCache *tc = kh1_pipes_texcache_if();
                        static u32 eb0, es0, rd0, ch0, dc0, ix0, iv0, ic0;
                        struct mallinfo mi = mallinfo();
                        if (tc) {
                            vlog("kh1-vita: texture layouts (texslots=%u texindex=%d): %u occupied, %u peak; "
                                 "%u indexed searches, %u bucket visits, %u matching candidates, %u max chain\n",
                                 tc->capacity,kh1_texcache_indexed,tc->entries,tc->peak_entries,
                                 tc->index_searches-ix0,tc->index_visits-iv0,tc->index_candidates-ic0,tc->index_max_chain);
                            ix0=tc->index_searches;iv0=tc->index_visits;ic0=tc->index_candidates;
                            /* #190: the max chain is a maximum (texcache.c layout_find), not a count, so it cannot
                             * be differenced like the others; reset it so each line gives this window's longest
                             * bucket walk rather than the longest since boot. The cache itself is not const (the
                             * accessor only hands out a read-only view); a lookup racing this store loses at most
                             * one window's maximum. */
                            ((KH1TexCache *)tc)->index_max_chain=0;
                            { /* 2026-11-12 (texkey): lookups by the source key; all of the source path's answers */
                                static u32 st0, sh0, sa0;
                                vlog("kh1-vita: texkey=%d: %u lookups of one binding by its source key, %u answered; %u "
                                     "lookups answered by a source's entry in all\n", kh1_texcache_srckey,
                                     tc->srckey_tries - st0, tc->srckey_hits - sh0, tc->src_hits - sa0);
                                st0 = tc->srckey_tries;
                                sh0 = tc->srckey_hits;
                                sa0 = tc->src_hits;
                            }
                            vlog("kh1-vita: texture cache (texcachemb=%u): %u K of %u K texels held; %u entries dropped for the "
                                 "budget, %u for a slot; of %u decodes %u the bytes of an entry dropped before (decoded again), "
                                 "%u a layout held with other bytes (changed), the rest new; heap %u KiB in use of %u\n",
                                 kh1_texcache_budget >> 18, tc->texels >> 10, kh1_texcache_budget >> 10,
                                 tc->evict_budget - eb0, tc->evict_slots - es0, tc->decodes - dc0, tc->redecodes - rd0,
                                 tc->changed - ch0, (u32)mi.uordblks >> 10, (u32)mi.arena >> 10);
                            { /* 2026-11-20 (texoom, texcache.c take) */
                                static u32 em0, af0;
                                vlog("kh1-vita: texoom=%d: %u entries dropped because an allocation failed, %u allocations "
                                     "failed; the entries hold %u KiB\n", kh1_texcache_oom, tc->evict_mem - em0,
                                     tc->alloc_fails - af0, tc->bytes >> 10);
                                em0 = tc->evict_mem;
                                af0 = tc->alloc_fails;
                            }
                            eb0 = tc->evict_budget;
                            es0 = tc->evict_slots;
                            rd0 = tc->redecodes;
                            ch0 = tc->changed;
                            dc0 = tc->decodes;
                        }
                    }
                    { /* 2026-11-03: the cache's lookups by how they hit (texcache.c, texver=) */
                        extern int kh1_pipes_texver;
                        const KH1TexCache *tc = kh1_pipes_texcache_if();
                        static u32 q[8];
                        if (tc) {
                            u32 hh = tc->hash_hits - tc->ver_hits - tc->sig_hits - tc->raw_hits, lz = kh1_gsmem_sig_lazy();
                            static u32 qh;
                            vlog("kh1-vita: texture cache (texver=%d): %u lookups, %u stamp hits (%u by the layout hint), %u "
                                 "version hits, %u signature hits, %u raw hits, %u hashed hits, %u decodes; %u blocks hashed at a "
                                 "lookup\n", kh1_pipes_texver, tc->draws - q[0], tc->stamp_hits - q[1], tc->hint_hits - qh,
                                 tc->ver_hits - q[2], tc->sig_hits - q[6], tc->raw_hits - q[3], hh - q[4], tc->decodes - q[5],
                                 lz - q[7]);
                            qh = tc->hint_hits;
                            q[0] = tc->draws; q[1] = tc->stamp_hits; q[2] = tc->ver_hits; q[3] = tc->raw_hits;
                            q[4] = hh; q[5] = tc->decodes; q[6] = tc->sig_hits; q[7] = lz;
                        }
                    }
                    cn0 = kh1_pipes_clut_n;
                    cs0 = kh1_pipes_clut_skipped;
                    cu0 = kh1_pipes_clut_us;
                    tn0 = kh1_pipes_tex_n;
                    tu0 = kh1_pipes_tex_us;
                    td0 = kh1_pipes_tex_dec;
                }
            }
            if (kh1_gpuq_on) /* session 142: the frame's GPU work on the third core (the commands and present above) */
                vlog("kh1-vita: gpu thread: %u ms busy; the GS worker waited %u ms for it (%u waits); %u GS memory pages "
                     "copied\n", (kh1_gpuq_us_busy - qbusy0) / 1000, (kh1_gpuq_us_wait - qwait0) / 1000,
                     kh1_gpuq_waits - qwaits0, kh1_gsmem_snap_pages - qpages0);
            if (kh1_recq_on) /* session 146: the recording on the GPU frame's thread (the `cpu:` line's is then 0) */
                vlog("kh1-vita: recording: %u ms on the %s thread; the GS worker waited %u ms for it (%u waits)\n",
                     (kh1_recq_us_busy - rbusy0) / 1000, kh1_recq_thread ? "rec" : "gpu", (kh1_recq_us_wait - rwait0) / 1000, kh1_recq_waits - rwaits0);
            if (kh1_recq_on) { /* 2026-11-09 (item B): the GPU frame's two stages, recording and submit, a window */
                extern volatile u32 kh1_pipes_sub_us, kh1_pipes_sub_n, kh1_pipes_sub_wait_us, kh1_pipes_cp_wait_us,
                    kh1_pipes_sub_copy_us;
                static u32 s0[5];
                u32 su = kh1_pipes_sub_us - s0[0], sn = kh1_pipes_sub_n - s0[1], sw = kh1_pipes_sub_wait_us - s0[2],
                    cw = kh1_pipes_cp_wait_us - s0[3], sc = kh1_pipes_sub_copy_us - s0[4], rb = kh1_recq_us_busy - rbusy0;
                /* the recording thread's busy time holds its waits for the submit (recthread=1) or the submits
                 * themselves (recthread=0: the hook runs inside the frame op) */
                u32 rr = kh1_recq_thread ? (rb > sw ? rb - sw : 0) : (rb > su ? rb - su : 0);
                s0[0] += su;
                s0[1] += sn;
                s0[2] += sw;
                s0[3] += cw;
                s0[4] += sc;
                vlog("kh1-vita: rec/submit (recthread=%d): recording %u ms%s (%u of it copying the frame for the submit), "
                     "submit %u ms (%u frames) on the gpu thread; the recording waited %u ms for the submit before, the GS "
                     "worker %u ms for the submits (its frame copies)\n", kh1_recq_thread, rr / 1000,
                     kh1_recq_thread ? " on its own thread" : " on the gpu thread", sc / 1000, su / 1000, sn, sw / 1000,
                     cw / 1000);
            }
            if (kh1_recq_on) { /* 2026-11-03: that recording by op function (1 op in 8 timed, as the gs worker ops) */
                u32 fn[KH1_GSQ_OPS], us[KH1_GSQ_OPS], nn[KH1_GSQ_OPS];
                char ob[1400];
                int i, k = kh1_recq_ops_take(fn, us, nn), o = 0;
                for (i = 0; i < k && o < (int)sizeof ob - 40; i++)
                    if (us[i] >= 1000) o += snprintf(ob + o, sizeof ob - o, " %08x %u ms (%u),", fn[i], us[i] / 1000, nn[i]);
                vlog("kh1-vita: recording ops:%s\n", o ? ob : " none over 1 ms");
                { /* the native ops by part (pipes.c kh1_pipes_nat_us) */
                    extern volatile u32 kh1_pipes_nat_us[7];
                    static u32 nu0[7];
                    u32 d[7], j;
                    for (j = 0; j < 7; j++) {
                        d[j] = kh1_pipes_nat_us[j] - nu0[j];
                        nu0[j] += d[j];
                    }
                    vlog("kh1-vita: recording's native draws: %u ms the matrices' fold, %u the triangles' listing, %u the "
                         "records' assembly; the draws' recording: %u the joins, %u the batcher and new commands, %u the "
                         "matrices, %u the rest\n", d[0] / 1000, d[1] / 1000, d[3] / 1000, d[4] / 1000, d[5] / 1000,
                         d[6] / 1000, d[2] / 1000);
                }
                { /* 2026-11-16 (pipes.c kh1_pipes_gs_us, gsconv; road-to-30.md step 8): the GS path's ops by part */
                    extern volatile u32 kh1_pipes_gs_us[6], kh1_pipes_gc_us;
                    extern u32 kh1_pipes_gc_prims, kh1_pipes_gc_strips, kh1_pipes_gc_tris, kh1_pipes_gc_short;
                    extern int kh1_pipes_gsconv;
                    static u32 gu0[6], gc0[5];
                    u32 d[6], j, c[5];
                    for (j = 0; j < 6; j++) {
                        d[j] = kh1_pipes_gs_us[j] - gu0[j];
                        gu0[j] += d[j];
                    }
                    c[0] = kh1_pipes_gc_us - gc0[0];
                    c[1] = kh1_pipes_gc_prims - gc0[1];
                    c[2] = kh1_pipes_gc_strips - gc0[2];
                    c[3] = kh1_pipes_gc_tris - gc0[3];
                    c[4] = kh1_pipes_gc_short - gc0[4];
                    gc0[0] += c[0];
                    gc0[1] += c[1];
                    gc0[2] += c[2];
                    gc0[3] += c[3];
                    gc0[4] += c[4];
                    vlog("kh1-vita: recording's GS ops: state %u ms derived + %u the rest; primitives %u ms vertices + %u the "
                         "recorder; strips %u ms vertices + %u the recorder; gsconv=%d: the worker made %u ms of them (%u "
                         "primitives, %u strips, %u triangles, %u short)\n", d[0] / 1000, d[1] / 1000, d[2] / 1000, d[3] / 1000,
                         d[4] / 1000, d[5] / 1000, kh1_pipes_gsconv, c[0] / 1000, c[1], c[2], c[3], c[4]);
                }
                { /* 2026-11-09 (tt-perf, pipes.c kh1_pipes_op_*): the native ops by program kind */
                    extern u32 kh1_pipes_op_n[4], kh1_pipes_op_us[4];
                    static u32 n0[4], u0[4];
                    vlog("kh1-vita: native ops on the gpu thread (1 in 8 timed): P0 / P4 %u (%u ms), renderer B %u (%u ms), P13 %u "
                         "(%u ms), other %u (%u ms)\n", kh1_pipes_op_n[0] - n0[0], (kh1_pipes_op_us[0] - u0[0]) / 1000,
                         kh1_pipes_op_n[1] - n0[1], (kh1_pipes_op_us[1] - u0[1]) / 1000, kh1_pipes_op_n[2] - n0[2],
                         (kh1_pipes_op_us[2] - u0[2]) / 1000, kh1_pipes_op_n[3] - n0[3], (kh1_pipes_op_us[3] - u0[3]) / 1000);
                    memcpy(n0, kh1_pipes_op_n, sizeof n0);
                    memcpy(u0, kh1_pipes_op_us, sizeof u0);
                }
                { /* 2026-11-09 (natbjoin, pipes.c r_nat_chain) */
                    extern int kh1_pipes_natbjoin;
                    extern u32 kh1_pipes_bj_chains, kh1_pipes_bj_packets, kh1_pipes_bj_draws, kh1_pipes_bj_made,
                        kh1_pipes_bj_remade, kh1_pipes_bj_no[4], kh1_pipes_bj_resets, kh1_pipes_bj_checked, kh1_pipes_bj_bad;
                    static u32 c0, p0, d0, m0, r0, q0[4], z0, k0, b0;
                    vlog("kh1-vita: natbjoin=%d: %u chains (%u packets) drawn joined in %u draws; entries %u made, %u made "
                         "again; not joined: %u not all stubs, %u no arena room, %u no ring room, %u other; %u arena resets; "
                         "check mode: %u chains compared, %u differed\n", kh1_pipes_natbjoin, kh1_pipes_bj_chains - c0,
                         kh1_pipes_bj_packets - p0, kh1_pipes_bj_draws - d0, kh1_pipes_bj_made - m0,
                         kh1_pipes_bj_remade - r0, kh1_pipes_bj_no[0] - q0[0], kh1_pipes_bj_no[1] - q0[1],
                         kh1_pipes_bj_no[2] - q0[2], kh1_pipes_bj_no[3] - q0[3], kh1_pipes_bj_resets - z0,
                         kh1_pipes_bj_checked - k0, kh1_pipes_bj_bad - b0);
                    { /* 0.0.68 (cmdbuf.c natbjk) */
                        static u32 kp0, kh0, kg0, kn0;
                        vlog("kh1-vita: natbjk=%d: %u chain parts drawn from natjc's memory (no ring copy), %u chain "
                             "lists written there, %u found taken back, %u no room\n", kh1_cmd_natbjk,
                             kh1_cmd_natbjk_hits - kh0, kh1_cmd_natbjk_put - kp0, kh1_cmd_natbjk_gone - kg0,
                             kh1_cmd_natbjk_noroom - kn0);
                        { /* 2026-11-14 (gxmrec.h bgkeep, vitagl.c) */
                            extern int kh1_gxm_bgkeep;
                            void kh1_vita_gxm_keep(u32 *used, u32 *built, u32 *dropped, u32 *draws, u32 *kpx);
                            static u32 bu0, bb0, bd0, bn0, bk0;
                            u32 bu, bb, bd, bn, bk;
                            kh1_vita_gxm_keep(&bu, &bb, &bd, &bn, &bk);
                            vlog("kh1-vita: bgkeep=%d: %u frames drew their leading background draws as one copy of the kept "
                                 "target (%u draws and ~%u M pixels of boxes left out), %u kept backgrounds made, %u dropped "
                                 "(the draws changed)\n", kh1_gxm_bgkeep, bu - bu0, bn - bn0, (bk - bk0) >> 10, bb - bb0, bd - bd0);
                            bu0 = bu; bb0 = bb; bd0 = bd; bn0 = bn; bk0 = bk;
                            {
                                extern int kh1_gxm_fragcut;
                                extern u32 kh1_gxm_fragcut_draws, kh1_gxm_fragcut_exact;
                                static u32 fc0, fe0;
                                vlog("kh1-vita: fragcut=%d: %u draws given the DECAL shader with no TEXA step (their alpha goes "
                                     "nowhere), %u of them in its exact form (a filtered texture)\n", kh1_gxm_fragcut,
                                     kh1_gxm_fragcut_draws - fc0, kh1_gxm_fragcut_exact - fe0);
                                fc0 = kh1_gxm_fragcut_draws; fe0 = kh1_gxm_fragcut_exact;
                            }
                        }
                        { /* 0.0.68 (cmdbuf.c fillstat) */
                            extern int kh1_cmd_fillstat;
                            extern u32 kh1_cmd_fill_kpx, kh1_cmd_fill_bkpx, kh1_cmd_fill_prims, kh1_cmd_fill_a0kpx,
                                kh1_cmd_fill_a0prims, kh1_cmd_fill_a0wkpx;
                            static u32 fk0, fb0, fp0, fa0, fan0, faw0;
                            vlog("kh1-vita: fillstat=%d: the GS path's draws cover ~%u M pixels a window (%u M blended) in %u "
                                 "primitive groups (bounding boxes); invisible (alpha 0, a blend that keeps the colour): %u M "
                                 "pixels in %u groups, %u M of them writing the frame's alpha\n", kh1_cmd_fillstat,
                                 (kh1_cmd_fill_kpx - fk0) >> 10, (kh1_cmd_fill_bkpx - fb0) >> 10, kh1_cmd_fill_prims - fp0,
                                 (kh1_cmd_fill_a0kpx - fa0) >> 10, kh1_cmd_fill_a0prims - fan0, (kh1_cmd_fill_a0wkpx - faw0) >> 10);
                            fa0 = kh1_cmd_fill_a0kpx;
                            fan0 = kh1_cmd_fill_a0prims;
                            faw0 = kh1_cmd_fill_a0wkpx;
                            { /* 2026-11-17 (cmdbuf.c fill_box, docs/waterfall-fill.md): the alpha test's discards */
                                extern u32 kh1_cmd_fill_dkpx[4], kh1_cmd_fill_dn[4], kh1_cmd_fill_adn;
                                static u32 dk0[4], dn0[4], ad0;
                                u32 q;
                                if (kh1_cmd_fillstat)
                                    vlog("kh1-vita: fillstat discards: blended groups whose shader discards, M pixels "
                                         "(groups): alpha 0 in its place would change nothing %u (%u), only the frame's "
                                         "alpha %u (%u), more %u (%u); of the first two, failing only at alpha 0 %u (%u); "
                                         "groups reading the frame's alpha %u\n",
                                         (kh1_cmd_fill_dkpx[0] - dk0[0]) >> 10, kh1_cmd_fill_dn[0] - dn0[0],
                                         (kh1_cmd_fill_dkpx[1] - dk0[1]) >> 10, kh1_cmd_fill_dn[1] - dn0[1],
                                         (kh1_cmd_fill_dkpx[2] - dk0[2]) >> 10, kh1_cmd_fill_dn[2] - dn0[2],
                                         (kh1_cmd_fill_dkpx[3] - dk0[3]) >> 10, kh1_cmd_fill_dn[3] - dn0[3],
                                         kh1_cmd_fill_adn - ad0);
                                {
                                    extern u32 kh1_cmd_fill_adk[3], kh1_cmd_fill_adkpx[3];
                                    extern int kh1_drawstate_nodiscard;
                                    extern u32 kh1_drawstate_nodiscard_n;
                                    static u32 ak0[3], akp0[3], nd0;
                                    if (kh1_cmd_fillstat)
                                        vlog("kh1-vita: fillstat alpha readers (groups, K pixels): C = Ad blends %u (%u), "
                                             "frame reads %u (%u), DATE set-ups %u (%u); fxnodiscard=%d: %u draw states "
                                             "made with no discard\n", kh1_cmd_fill_adk[0] - ak0[0],
                                             kh1_cmd_fill_adkpx[0] - akp0[0], kh1_cmd_fill_adk[1] - ak0[1],
                                             kh1_cmd_fill_adkpx[1] - akp0[1], kh1_cmd_fill_adk[2] - ak0[2],
                                             kh1_cmd_fill_adkpx[2] - akp0[2], kh1_drawstate_nodiscard,
                                             kh1_drawstate_nodiscard_n - nd0);
                                    for (q = 0; q < 3; q++) ak0[q] = kh1_cmd_fill_adk[q], akp0[q] = kh1_cmd_fill_adkpx[q];
                                    nd0 = kh1_drawstate_nodiscard_n;
                                }
                                for (q = 0; q < 4; q++) dk0[q] = kh1_cmd_fill_dkpx[q], dn0[q] = kh1_cmd_fill_dn[q];
                                ad0 = kh1_cmd_fill_adn;
                            }
                            { /* 0.0.97 (vitagl.c fastfs, docs/gpu-fill.md) */
                                extern int kh1_vita_fastfs;
                                extern u32 kh1_vita_fastfs_draws[3], kh1_vita_fastfs_scaled;
                                static u32 fd0[3], fs0;
                                vlog("kh1-vita: fastfs=%d: draws with the exact fragment form %u, the fast form %u, the fast "
                                     "form reading its texel direct %u (%u of a target at another scale read through the "
                                     "view)\n", kh1_vita_fastfs, kh1_vita_fastfs_draws[0] - fd0[0],
                                     kh1_vita_fastfs_draws[1] - fd0[1], kh1_vita_fastfs_draws[2] - fd0[2],
                                     kh1_vita_fastfs_scaled - fs0);
                                { /* 2026-11-17 (vitagl.c fxcheap, diagnostic) */
                                    extern int kh1_vita_fxcheap;
                                    extern u32 kh1_vita_fxcheap_progs;
                                    if (kh1_vita_fxcheap)
                                        vlog("kh1-vita: fxcheap=%d (diagnostic, the picture may be wrong): the GS path's "
                                             "blended draws without%s%s%s%s; %u such programs so far\n", kh1_vita_fxcheap,
                                             kh1_vita_fxcheap & 1 ? " alpha test" : "", kh1_vita_fxcheap & 2 ? " fog" : "",
                                             kh1_vita_fxcheap & 4 ? " TEXA" : "", kh1_vita_fxcheap & 8 ? " region clamp" : "",
                                             kh1_vita_fxcheap_progs);
                                }
                                memcpy(fd0, kh1_vita_fastfs_draws, sizeof fd0);
                                fs0 = kh1_vita_fastfs_scaled;
                                { /* #152 (vitagl.c progwarm): programs built on a draw this window (each a compile from
                                   * a cold shader cache) */
                                    extern int kh1_vita_progwarm;
                                    extern volatile u32 kh1_vita_prog_made;
                                    static u32 pm0;
                                    u32 pm = kh1_vita_prog_made;
                                    if (pm != pm0)
                                        vlog("kh1-vita: progwarm=%d: %u programs built on their first draw this window "
                                             "(%u since the start)\n", kh1_vita_progwarm, pm - pm0, pm);
                                    pm0 = pm;
                                }
                                { /* #164 (vitagl.c progasync): fragment shaders compiled off the GPU thread this window */
                                    extern int kh1_vita_progasync;
                                    extern u32 kh1_vita_progasync_done, kh1_vita_progasync_fail, kh1_vita_progasync_ms,
                                        kh1_vita_progasync_max, kh1_vita_progasync_wait;
                                    static u32 ad0, af0, am0, aw0;
                                    u32 ad = kh1_vita_progasync_done, af = kh1_vita_progasync_fail,
                                        am = kh1_vita_progasync_ms, aw = kh1_vita_progasync_wait;
                                    if (ad != ad0 || af != af0 || aw != aw0)
                                        vlog("kh1-vita: progasync=%d: %u fragment shaders compiled off the GPU thread "
                                             "this window in %u ms (%u failed, slowest %u ms since the start), %u program "
                                             "lookups waited for one (their draws skipped)\n", kh1_vita_progasync, ad - ad0, am - am0,
                                             af - af0, kh1_vita_progasync_max, aw - aw0);
                                    ad0 = ad;
                                    af0 = af;
                                    am0 = am;
                                    aw0 = aw;
                                }
                            }
                            fk0 = kh1_cmd_fill_kpx;
                            fb0 = kh1_cmd_fill_bkpx;
                            fp0 = kh1_cmd_fill_prims;
                        }
                        kp0 = kh1_cmd_natbjk_put;
                        kh0 = kh1_cmd_natbjk_hits;
                        kg0 = kh1_cmd_natbjk_gone;
                        kn0 = kh1_cmd_natbjk_noroom;
                    }
                    c0 = kh1_pipes_bj_chains;
                    p0 = kh1_pipes_bj_packets;
                    d0 = kh1_pipes_bj_draws;
                    m0 = kh1_pipes_bj_made;
                    r0 = kh1_pipes_bj_remade;
                    memcpy(q0, kh1_pipes_bj_no, sizeof q0);
                    z0 = kh1_pipes_bj_resets;
                    k0 = kh1_pipes_bj_checked;
                    b0 = kh1_pipes_bj_bad;
                }
            }
            if (kh1_gsq_on) { /* session 147b: the worker's busy time by op function (addresses: out/vita/kh1.elf) */
                u32 fn[KH1_GSQ_OPS], us[KH1_GSQ_OPS], nn[KH1_GSQ_OPS];
                char ob[1400];
                int i, k = kh1_gsq_ops_take(fn, us, nn), o = 0;
                for (i = 0; i < k && o < (int)sizeof ob - 40; i++)
                    if (us[i] >= 1000) o += snprintf(ob + o, sizeof ob - o, " %08x %u ms (%u),", fn[i], us[i] / 1000, nn[i]);
                vlog("kh1-vita: gs worker ops:%s\n", o ? ob : " none over 1 ms");
                { /* 2026-10-31: the frame op (w_gpu_frame) by part (pipes.c kh1_pipes_frame_us) */
                    extern volatile u32 kh1_pipes_frame_us[7];
                    static u32 pf0[7];
                    u32 d[7], j;
                    for (j = 0; j < 7; j++) {
                        d[j] = kh1_pipes_frame_us[j] - pf0[j];
                        pf0[j] += d[j];
                    }
                    vlog("kh1-vita: gs worker's frame op: %u ms the native flush, %u waiting for the recording, %u the "
                         "passes, %u waiting for the GPU thread, %u the copies for it, %u the rest; %u the passes on the "
                         "GPU thread\n", d[0] / 1000, d[1] / 1000, d[2] / 1000, d[3] / 1000, d[4] / 1000, d[5] / 1000,
                         d[6] / 1000);
                    if (kh1_vita_frameparts) { /* #182 (docs/gs-frame-op.md): "the rest" by part (pipes.c pr_mark) */
                        extern volatile u32 kh1_pipes_rest_us[5], kh1_pipes_rest_frames, kh1_pipes_ck_bytes,
                            kh1_pipes_ck_allocs, kh1_pipes_ck_checked, kh1_pipes_ck_bad, kh1_pipes_snap_fail_frame;
                        extern int kh1_pipes_snapchunk;
                        static u32 r0[5], rf0, ca0, cc0, cb0;
                        u32 r[5], named = 0;
                        char given[48] = "kept";
                        if (kh1_pipes_snap_fail_frame)
                            snprintf(given, sizeof given, "given up at the GS worker's frame %u", kh1_pipes_snap_fail_frame);
                        for (j = 0; j < 5; j++) {
                            r[j] = kh1_pipes_rest_us[j] - r0[j];
                            r0[j] += r[j];
                            named += r[j];
                        }
                        vlog("kh1-vita: gs worker's frame op's rest (frameparts=1): %u ms the GPU frame on the GS worker "
                             "(%u frames), %u the posts to the GPU thread, %u the frame's end, %u the recording queue's "
                             "put, %u the copy check, %u other; snapchunk=%d: %u KiB in chunks, %u allocated, %u checked "
                             "(%u changed); the copies %s\n", r[0] / 1000, kh1_pipes_rest_frames - rf0, r[1] / 1000,
                             r[2] / 1000, r[3] / 1000, r[4] / 1000, d[5] > named ? (d[5] - named) / 1000 : 0,
                             kh1_pipes_snapchunk, kh1_pipes_ck_bytes >> 10, kh1_pipes_ck_allocs - ca0,
                             kh1_pipes_ck_checked - cc0, kh1_pipes_ck_bad - cb0, given);
                        rf0 = kh1_pipes_rest_frames;
                        ca0 = kh1_pipes_ck_allocs;
                        cc0 = kh1_pipes_ck_checked;
                        cb0 = kh1_pipes_ck_bad;
                    }
                }
            }
            /* session 147: of the rest, the large LoadImages the game thread stores itself (gsimage.c LOAD_HERE) */
            vlog("kh1-vita: large uploads: %u ms on the game thread, %u of them (%u unchanged), %u KiB\n",
                 (kh1_gs_load_us - ld0[0]) / 1000, kh1_gs_loads - ld0[1], kh1_gs_loads_same - ld0[2],
                 (kh1_gs_load_bytes - ld0[3]) >> 10);
            { /* stage 4 finish: the small loads on the GS worker by size (gsimage.c w_load) */
                extern u32 kh1_gs_small_n[4], kh1_gs_small_bytes[4], kh1_gs_small_same[4], kh1_gs_small_us;
                static u32 n0[4], b0[4], s0[4], u0;
                u32 j, n[4], b[4], sm[4];
                for (j = 0; j < 4; j++) {
                    n[j] = kh1_gs_small_n[j] - n0[j];
                    b[j] = (kh1_gs_small_bytes[j] - b0[j]) >> 10;
                    sm[j] = kh1_gs_small_same[j] - s0[j];
                    n0[j] = kh1_gs_small_n[j];
                    b0[j] = kh1_gs_small_bytes[j];
                    s0[j] = kh1_gs_small_same[j];
                }
                static u32 t0, t1;
                extern int kh1_gs_ldsmall;
                vlog("kh1-vita: small uploads on the gs worker: %u ms (1 in 8 timed); up to 1 KiB %u (%u KiB, %u unchanged), "
                     "4 KiB %u (%u KiB, %u), 16 KiB %u (%u KiB, %u), 64 KiB %u (%u KiB, %u); ldsmall=%d: %u taken as unchanged "
                     "by a sample, check: %u of them differed\n", (kh1_gs_small_us - u0) / 1000,
                     n[0], b[0], sm[0], n[1], b[1], sm[1], n[2], b[2], sm[2], n[3], b[3], sm[3], kh1_gs_ldsmall,
                     kh1_gsmem_small_trusted - t0, kh1_gsmem_small_bad - t1);
                u0 = kh1_gs_small_us;
                t0 = kh1_gsmem_small_trusted;
                t1 = kh1_gsmem_small_bad;
            }
            { /* stage 7: the small loads kept on the game thread (gsimage.c ldgen) */
                extern int kh1_gs_ldgen;
                extern u32 kh1_gs_lg_n, kh1_gs_lg_same, kh1_gs_lg_trusted, kh1_gs_lg_full, kh1_gs_lg_bad, kh1_gs_lg_new,
                    kh1_gs_lg_evict, kh1_gs_lg_bytes, kh1_gs_lg_us;
                static u32 g0[9];
                vlog("kh1-vita: ldgen=%d: %u small loads kept on the game thread (%u KiB) in %u ms, %u unchanged (%u by a "
                     "sample, %u compared whole), %u new bytes, %u keys evicted; check: %u taken that differed\n", kh1_gs_ldgen,
                     kh1_gs_lg_n - g0[0], (kh1_gs_lg_bytes - g0[1]) >> 10, (kh1_gs_lg_us - g0[2]) / 1000,
                     kh1_gs_lg_same - g0[3], kh1_gs_lg_trusted - g0[4], kh1_gs_lg_full - g0[5], kh1_gs_lg_new - g0[6],
                     kh1_gs_lg_evict - g0[7], kh1_gs_lg_bad - g0[8]);
                g0[0] = kh1_gs_lg_n; g0[1] = kh1_gs_lg_bytes; g0[2] = kh1_gs_lg_us; g0[3] = kh1_gs_lg_same;
                g0[4] = kh1_gs_lg_trusted; g0[5] = kh1_gs_lg_full; g0[6] = kh1_gs_lg_new; g0[7] = kh1_gs_lg_evict;
                g0[8] = kh1_gs_lg_bad;
            }
            { /* stage 4 finish: of them, taken as unchanged by their sample (gsimage.c ldtrust) */
                extern int kh1_gs_ldtrust;
                extern u32 kh1_gs_ld_trusted, kh1_gs_ld_trust_full, kh1_gs_ld_trust_bad, kh1_gs_ld_trust_vol;
                static u32 t0[4];
                vlog("kh1-vita: ldtrust=%d: %u large uploads taken as unchanged by a sample, %u compared whole; check: %u "
                     "taken that differed; %u sources found changed in place\n", kh1_gs_ldtrust, kh1_gs_ld_trusted - t0[0],
                     kh1_gs_ld_trust_full - t0[1], kh1_gs_ld_trust_bad - t0[2], kh1_gs_ld_trust_vol - t0[3]);
                { /* 2026-11-14 (gsimage.c ldback) */
                    extern int kh1_gs_ldback;
                    extern u32 kh1_gs_ld_backed;
                    static u32 b0;
                    vlog("kh1-vita: ldback=%d: %u loads (small and large) taken by their sample on what was their frame "
                         "of the whole compare\n", kh1_gs_ldback, kh1_gs_ld_backed - b0);
                    b0 = kh1_gs_ld_backed;
                }
                t0[0] = kh1_gs_ld_trusted;
                t0[1] = kh1_gs_ld_trust_full;
                t0[2] = kh1_gs_ld_trust_bad;
                t0[3] = kh1_gs_ld_trust_vol;
            }
            { /* 2026-11-06: the unchanged ones whose pages were stored to since (gsmem.c, biggen=) */
                static u32 g0[4];
                vlog("kh1-vita: biggen=%d: %u large uploads from kept blocks (%u blocks), %u part stores (%u of them kept)\n",
                     kh1_gsmem_biggen, kh1_gsmem_bg_hits - g0[0], kh1_gsmem_bg_blocks - g0[1], kh1_gsmem_bg_parts - g0[2],
                     kh1_gsmem_bg_keeps - g0[3]);
                g0[0] = kh1_gsmem_bg_hits;
                g0[1] = kh1_gsmem_bg_blocks;
                g0[2] = kh1_gsmem_bg_parts;
                g0[3] = kh1_gsmem_bg_keeps;
            }
            ld0[0] = kh1_gs_load_us;
            ld0[1] = kh1_gs_loads;
            ld0[2] = kh1_gs_loads_same;
            ld0[3] = kh1_gs_load_bytes;
            { /* session 137v: the whole window split: the DMA walks (the VU1 programs and the recording in
               * them), the frame's commands and present, the vblank wait; the rest is the game's own code */
                u32 now = (u32)sceKernelGetProcessTimeWide(), all = now - at0, walk = kh1_dma_walk_us - walk0;
                /* session 141: and the waits for the GS side's worker (at the vblank, LoadImage / StoreImage) */
                u32 gw = kh1_gsq_us_wait - gwait0;
                /* stage 0: a put that waits for room in the ring waits inside a walk, counted in both: once here */
                extern u32 kh1_dma_walk_ring_us;
                static u32 ring0;
                u32 rw = kh1_dma_walk_ring_us - ring0;
                u32 known;
                ring0 = kh1_dma_walk_ring_us;
                if (rw > walk) rw = walk;
                walk -= rw;
                known = walk + (kh1_gsq_on ? 0 : (us_frame - frame0) + (us_draw - draw0)) + (kh1_vita_us_wait - wait0) + gw;
                vlog("kh1-vita: split: %u ms in all, %u in the DMA walks (VU1 and recording in them; not counting %u ms "
                     "waiting for room in the GS worker's ring, which is in the GS worker wait), %u the frame's commands, %u present (with the GS worker: the worker's), %u the vblank wait, %u waiting for the GS worker, %u the rest "
                     "(the game's code)\n", all / 1000, walk / 1000, rw / 1000, (us_frame - frame0) / 1000, (us_draw - draw0) / 1000,
                     (kh1_vita_us_wait - wait0) / 1000, gw / 1000, all > known ? (all - known) / 1000 : 0);
            }
            { /* native-plan.md stage 0: the walks by channel, VIF1's data into VU memory, the ring's copies */
                extern u32 kh1_dma_ch_us[3], kh1_dma_ch_sends[3], kh1_dma_feed_us, kh1_dma_feed_words, kh1_gsq_puts,
                    kh1_gsq_put_bytes_n;
                static u32 cu0[3], cs0[3], fu0, fw0, gp0, gb0;
                vlog("kh1-vita: walk split (ring waits included): VIF0 %u ms (%u sends), VIF1 %u ms (%u sends; VU1 programs and their hand-off "
                     "in the vu1 lines, %u ms feeding %u K words into VU memory), GIF %u ms (%u sends); %u ops, %u KiB "
                     "into the GS worker's ring\n", (kh1_dma_ch_us[0] - cu0[0]) / 1000, kh1_dma_ch_sends[0] - cs0[0],
                     (kh1_dma_ch_us[1] - cu0[1]) / 1000, kh1_dma_ch_sends[1] - cs0[1], (kh1_dma_feed_us - fu0) / 1000,
                     (kh1_dma_feed_words - fw0) >> 10, (kh1_dma_ch_us[2] - cu0[2]) / 1000, kh1_dma_ch_sends[2] - cs0[2],
                     kh1_gsq_puts - gp0, (kh1_gsq_put_bytes_n - gb0) >> 10);
                memcpy(cu0, kh1_dma_ch_us, sizeof cu0);
                memcpy(cs0, kh1_dma_ch_sends, sizeof cs0);
                fu0 = kh1_dma_feed_us;
                fw0 = kh1_dma_feed_words;
                gp0 = kh1_gsq_puts;
                gb0 = kh1_gsq_put_bytes_n;
            }
            { /* 2026-11-09 (gummi-perf): VIF1's data words by code and path, the five costliest (vu1.c kh1_vu1_upk_*) */
                extern u32 kh1_vu1_upk_words[128][4], kh1_vu1_upk_us[128], kh1_vu1_upk_fl_words, kh1_vu1_upk_fl_us;
                static u32 w0[128][4], u0[128], flw0, flu0;
                char buf[640];
                u32 used = 0, k, j, top[5] = { 0, 0, 0, 0, 0 }, du[128];
                for (k = 0; k < 128; k++) du[k] = kh1_vu1_upk_us[k] - u0[k];
                for (j = 0; j < 5; j++) {
                    u32 best = 0, bk = 0;
                    for (k = 1; k < 128; k++)
                        if (du[k] > best && (j == 0 || (k != top[0] && k != top[1] && k != top[2] && k != top[3]))) {
                            best = du[k];
                            bk = k;
                        }
                    top[j] = bk;
                    if (!best) break;
                    used += snprintf(buf + used, sizeof buf - used, "%s%02x %u ms (held %u K, at once %u K, pieces %u K, word by word %u K words)",
                                     j ? ", " : "", bk, best / 1000, (kh1_vu1_upk_words[bk][0] - w0[bk][0]) >> 10,
                                     (kh1_vu1_upk_words[bk][1] - w0[bk][1]) >> 10, (kh1_vu1_upk_words[bk][2] - w0[bk][2]) >> 10,
                                     (kh1_vu1_upk_words[bk][3] - w0[bk][3]) >> 10);
                    if (used >= sizeof buf) break;
                }
                static u32 mn0;
                if (used)
                    vlog("kh1-vita: VIF1 data by code (1 in 8 timed): %s; held unpacks written late %u ms (%u K words); upkmask=%d: %u "
                         "masked unpacks a qword at a time\n", buf, (kh1_vu1_upk_fl_us - flu0) / 1000, (kh1_vu1_upk_fl_words - flw0) >> 10,
                         kh1_vu1_upkmask, kh1_vu1_upkmask_n - mn0);
                mn0 = kh1_vu1_upkmask_n;
                memcpy(w0, kh1_vu1_upk_words, sizeof w0);
                memcpy(u0, kh1_vu1_upk_us, sizeof u0);
                flw0 = kh1_vu1_upk_fl_words;
                flu0 = kh1_vu1_upk_fl_us;
            }
            { /* 2026-11-09 (tt-perf): the sends' phases, 1 in 8 timed (dmawalk.c ph_mark) */
                extern u32 kh1_dma_ph_us[5];
                static u32 p0[5];
                vlog("kh1-vita: walk phases (1 send in 8 timed): %u ms set-up and tags, %u ms the data, %u ms VIF1's end, %u ms "
                     "the publish, %u ms the line and hook\n", (kh1_dma_ph_us[0] - p0[0]) / 1000, (kh1_dma_ph_us[1] - p0[1]) / 1000,
                     (kh1_dma_ph_us[2] - p0[2]) / 1000, (kh1_dma_ph_us[3] - p0[3]) / 1000, (kh1_dma_ph_us[4] - p0[4]) / 1000);
                memcpy(p0, kh1_dma_ph_us, sizeof p0);
            }
            { /* 2026-11-12 (dma-walk): the phases by the walk's kind (dmawalk.c kh1_dma_phk_us; natbsend's sends are not
               * timed by phase), then the HUD ops left out (hudmemo) */
                extern u32 kh1_dma_phk_us[KH1_WK_KINDS][6];
                extern int kh1_dma_hudmemo;
                extern u32 kh1_dma_hudmemo_put, kh1_dma_hudmemo_kept;
                static const char *const kn[KH1_WK_KINDS] = { "Bh", "Bp", "Bm", "g0", "g2", "g3", "oV", "GIF", "V0" };
                static u32 k0[KH1_WK_KINDS][6], hp0, hk0;
                char line[900];
                int len = snprintf(line, sizeof line, "kh1-vita: walk phases by kind (ms: tags / data / end / publish / line; "
                                   "of the data B's mesh hand-over):"), i, j;
                for (i = 0; i < KH1_WK_KINDS; i++) {
                    u32 d[6], any = 0;
                    for (j = 0; j < 6; j++) any |= d[j] = kh1_dma_phk_us[i][j] - k0[i][j];
                    if (any)
                        len += snprintf(line + len, sizeof line - len, " %s %u / %u / %u / %u / %u / %u;", kn[i], d[0] / 1000,
                                        d[1] / 1000, d[2] / 1000, d[3] / 1000, d[4] / 1000, d[5] / 1000);
                }
                memcpy(k0, kh1_dma_phk_us, sizeof k0);
                vlog("%s\n", line);
                {
                    extern u32 kh1_vu1_feed_kus[16][4];
                    static u32 f0[16][4];
                    len = snprintf(line, sizeof line, "kh1-vita: VIF1 feeds by kind (1 in 8 timed; ms: MPG / UNPACK / other / held "
                                   "unpacks written late):");
                    for (i = 0; i < KH1_WK_KINDS; i++) {
                        u32 d[4], any = 0;
                        for (j = 0; j < 4; j++) any |= d[j] = kh1_vu1_feed_kus[i][j] - f0[i][j];
                        if (any)
                            len += snprintf(line + len, sizeof line - len, " %s %u / %u / %u / %u;", kn[i], d[0] / 1000,
                                            d[1] / 1000, d[2] / 1000, d[3] / 1000);
                    }
                    memcpy(f0, kh1_vu1_feed_kus, sizeof f0);
                    vlog("%s\n", line);
                }
                vlog("kh1-vita: hudmemo=%d: %u HUD shift / stretch ops put, %u left out (the same values)\n", kh1_dma_hudmemo,
                     kh1_dma_hudmemo_put - hp0, kh1_dma_hudmemo_kept - hk0);
                {
                    extern int kh1_vertex_zlift;
                    extern u32 kh1_vertex_lifted;
                    static u32 zl0;
                    vlog("kh1-vita: zlift=%d: %u GS path overlay triangles lifted by their truncation\n", kh1_vertex_zlift,
                         kh1_vertex_lifted - zl0);
                    zl0 = kh1_vertex_lifted;
                }
                hp0 = kh1_dma_hudmemo_put;
                hk0 = kh1_dma_hudmemo_kept;
            }
            { /* 2026-11-12 (dma-walk): natp23diag (vu1.c z23diag.h), off by default */
                extern int kh1_vu1_z23diag;
                extern u32 kh1_z23d_n[2], kh1_z23d_eye[2], kh1_z23d_far[2], kh1_z23d_near[2], kh1_z23d_sw[2], kh1_z23d_big[2],
                    kh1_z23d_faronly[2], kh1_z23d_v[2], kh1_z23d_farv[2], kh1_z23d_hist[2][6], kh1_z23d_none[2];
                extern f32 kh1_z23d_cm[4][4], kh1_z23d_fog[2];
                extern s32 kh1_room_last[5];
                if (kh1_vu1_z23diag) {
                    int p;
                    for (p = 0; p < 2; p++) {
                        const f32 (*m)[4] = kh1_z23d_cm;
                        vlog("kh1-vita: natp23diag P%d (world %d room %d area %d): %u batches given back re-tested: a vertex "
                             "behind the eye %u, past the far plane %u (the far plane their only obstacle %u), past the near "
                             "plane %u, screen w <= 0 %u, too many vertices %u, none outside %u; vertices %u, %u past the far "
                             "plane, by z / w <= 1.001 %u, 1.01 %u, 1.1 %u, 2 %u, 10 %u, more %u; fog %d / %d (x1000); clip "
                             "z / w columns x1000: %d %d %d %d / %d %d %d %d\n", p + 2, (int)kh1_room_last[1],
                             (int)kh1_room_last[2], (int)kh1_room_last[3], kh1_z23d_n[p], kh1_z23d_eye[p], kh1_z23d_far[p],
                             kh1_z23d_faronly[p], kh1_z23d_near[p], kh1_z23d_sw[p], kh1_z23d_big[p], kh1_z23d_none[p],
                             kh1_z23d_v[p], kh1_z23d_farv[p], kh1_z23d_hist[p][0], kh1_z23d_hist[p][1], kh1_z23d_hist[p][2],
                             kh1_z23d_hist[p][3], kh1_z23d_hist[p][4], kh1_z23d_hist[p][5], (int)(kh1_z23d_fog[0] * 1000.0f),
                             (int)(kh1_z23d_fog[1] * 1000.0f), (int)(m[0][2] * 1000.0f), (int)(m[1][2] * 1000.0f),
                             (int)(m[2][2] * 1000.0f), (int)(m[3][2] * 1000.0f), (int)(m[0][3] * 1000.0f),
                             (int)(m[1][3] * 1000.0f), (int)(m[2][3] * 1000.0f), (int)(m[3][3] * 1000.0f));
                        { /* 2026-11-12 (natp23far): the screen matrix's z and w rows (the GS's Z = z . c / w . c) */
                            extern f32 kh1_z23d_sz[2][4];
                            vlog("kh1-vita: natp23diag P%d: screen z row x1000 %d %d %d %d, w row x1000 %d %d %d %d\n", p + 2,
                                 (int)(kh1_z23d_sz[0][0] * 1000.0f), (int)(kh1_z23d_sz[0][1] * 1000.0f),
                                 (int)(kh1_z23d_sz[0][2] * 1000.0f), (int)(kh1_z23d_sz[0][3] * 1000.0f),
                                 (int)(kh1_z23d_sz[1][0] * 1000.0f), (int)(kh1_z23d_sz[1][1] * 1000.0f),
                                 (int)(kh1_z23d_sz[1][2] * 1000.0f), (int)(kh1_z23d_sz[1][3] * 1000.0f));
                        }
                        kh1_z23d_n[p] = kh1_z23d_eye[p] = kh1_z23d_far[p] = kh1_z23d_near[p] = kh1_z23d_sw[p] = 0;
                        kh1_z23d_big[p] = kh1_z23d_faronly[p] = kh1_z23d_v[p] = kh1_z23d_farv[p] = kh1_z23d_none[p] = 0;
                        memset(kh1_z23d_hist[p], 0, sizeof kh1_z23d_hist[p]);
                    }
                }
            }
            { /* 2026-11-09 (vu0-effects): the VU0 packet builders' calls and packet KiB (host/port/vu0r.c) */
                int kh1_vu0r_line(char *buf, int n);
                char b[2048]; /* (2026-11-17: b3870rep and G1 lengthen it) */
                kh1_vu0r_line(b, sizeof b);
                vlog("kh1-vita: %s\n", b);
                { char coverage[768];kh1_vu0r_coverage_line(coverage,sizeof coverage);
                  vlog("kh1-vita: %s\n",coverage); }
                { /* #268 (b3870mesh.c): b3870's calls by why the GPU path takes or refuses them */
                    int kh1_b3870_why_line(char *b, int n, int total);
                    static char wb[4096]; /* (#272: b3870dbg=32's GS part lengthens it) */
                    kh1_b3870_why_line(wb, sizeof wb, 0);
                    vlog("kh1-vita: %s\n", wb);
                }
                { char prep[320];kh1_primprep_line(prep,sizeof prep);
                  vlog("kh1-vita: %s\n",prep); }
            }
            { /* 2026-11-14 (objtex, plat_null.c): renderer B's textures from the model's file, and the split by address */
                int kh1_objtex_lines(char *b, int n);
                char ob[2000], *l, *nl;
                kh1_objtex_lines(ob, sizeof ob);
                for (l = ob; l; l = nl) { /* (three lines) */
                    if ((nl = strchr(l, '\n')) != 0) *nl++ = 0;
                    vlog("kh1-vita: %s\n", l);
                }
            }
            { /* 2026-11-09 (tt-perf): the GIF channel's texture pixels by reference (dmawalk.c gs_block_ref) */
                extern int kh1_dma_gifref;
                extern u32 kh1_dma_gifref_n, kh1_dma_gifref_qw, kh1_dma_gifref_checked, kh1_dma_gifref_bad;
                static u32 r0, q0, c0, b0;
                vlog("kh1-vita: gifref=%d: %u GIF blocks (%u KiB) handed over by reference; check mode: %u compared, %u "
                     "changed before the worker read them\n", kh1_dma_gifref, kh1_dma_gifref_n - r0,
                     (kh1_dma_gifref_qw - q0) >> 6, kh1_dma_gifref_checked - c0, kh1_dma_gifref_bad - b0);
                r0 = kh1_dma_gifref_n;
                q0 = kh1_dma_gifref_qw;
                c0 = kh1_dma_gifref_checked;
                b0 = kh1_dma_gifref_bad;
            }
            { /* stage 6: a DIRECT's texture pixels by reference (dmawalk.c direct_run) */
                extern int kh1_dma_p2ref;
                extern u32 kh1_dma_p2ref_n, kh1_dma_p2ref_qw, kh1_dma_p2ref_checked, kh1_dma_p2ref_bad;
                static u32 r0, q0, c0, b0;
                vlog("kh1-vita: p2ref=%d: %u PATH2 pixel runs (%u KiB) handed over by reference; check mode: %u compared, %u "
                     "changed before the worker read them\n", kh1_dma_p2ref, kh1_dma_p2ref_n - r0,
                     (kh1_dma_p2ref_qw - q0) >> 6, kh1_dma_p2ref_checked - c0, kh1_dma_p2ref_bad - b0);
                r0 = kh1_dma_p2ref_n;
                q0 = kh1_dma_p2ref_qw;
                c0 = kh1_dma_p2ref_checked;
                b0 = kh1_dma_p2ref_bad;
            }
            { /* stage 4 finish: PATH2's pixels still copied into the worker's ring, by their block's kind (dmawalk.h) */
                static u32 c0[KH1_P2_KINDS], a0;
                u32 j, d[KH1_P2_KINDS];
                for (j = 0; j < KH1_P2_KINDS; j++) {
                    d[j] = (kh1_dma_p2cp_qw[j] - c0[j]) >> 6;
                    c0[j] = kh1_dma_p2cp_qw[j];
                }
                vlog("kh1-vita: path2 pixels: %u KiB, copied: ref-tag image %u KiB, ref-tag elsewhere %u, cnt-tag image %u, "
                     "cnt-tag elsewhere %u, natgrid's recording %u, short runs %u\n", (kh1_dma_p2px_qw - a0) >> 6, d[0], d[1],
                     d[2], d[3], d[4], d[5]);
                a0 = kh1_dma_p2px_qw;
            }
            { /* 2026-11-18 (docs/dma-vif-native.md step 4a): the other VIF1 sends by the chain's shape (dmawalk.c ov_shape) */
                extern u32 kh1_dma_ovs[5][4];
                static u32 o0[5][4];
                static const char *const on[5] = { "far mesh", "program alone", "set-up only", "END block", "other" };
                char line[600];
                int len = snprintf(line, sizeof line, "kh1-vita: other VIF1 by shape (ms, VU1 ms, sends, KiB):"), i;
                for (i = 0; i < 5; i++) {
                    len += snprintf(line + len, sizeof line - len, " %s %u / %u / %u / %u;", on[i],
                                    (kh1_dma_ovs[i][1] - o0[i][1]) / 1000, (kh1_dma_ovs[i][2] - o0[i][2]) / 1000,
                                    kh1_dma_ovs[i][0] - o0[i][0], (kh1_dma_ovs[i][3] - o0[i][3]) >> 6);
                    if (len >= (int)sizeof line) len = (int)sizeof line - 1;
                }
                memcpy(o0, kh1_dma_ovs, sizeof o0);
                vlog("%s\n", line);
                { /* 2026-11-18 (natfar, natmap.h) */
                    static KH1NatFarStats f0;
                    KH1NatFarStats f = kh1_natfar_stats;
                    vlog("kh1-vita: natfar=%d: renderer A blocks drawn from the room %u (of them P2 objects %u; %u batches in %u "
                         "payloads, %u DIRECTs), planned %u; walked: not ready %u, refused %u, key changed %u, room pending %u, "
                         "P2 across a plane %u\n", kh1_natfar, f.drawn - f0.drawn, f.p2 - f0.p2, f.batches - f0.batches,
                         f.runs - f0.runs, f.directs - f0.directs, f.built - f0.built, f.notready - f0.notready,
                         f.refused - f0.refused, f.key - f0.key, f.stale - f0.stale, f.planes - f0.planes);
                    f0 = f;
                }
                { /* 2026-11-18 (raset / natp1call, dmawalk.c) */
                    extern int kh1_dma_raset, kh1_dma_natp1call;
                    extern u32 kh1_dma_ra_n[8];
                    static u32 r0[8];
                    u32 d[8], q;
                    for (q = 0; q < 8; q++) d[q] = kh1_dma_ra_n[q] - r0[q];
                    memcpy(r0, kh1_dma_ra_n, sizeof r0);
                    vlog("kh1-vita: raset=%d: renderer A set-ups owed %u (dropped %u, paid %u; blocks by natfar %u, walked %u; "
                         "program unknown %u); natp1call=%d: shadow END blocks native %u, refused after the test %u\n",
                         kh1_dma_raset, d[0], d[1], d[2], d[3], d[4], d[7], kh1_dma_natp1call, d[5], d[6]);
                }
            }
            { /* 2026-11-09 (tt-perf, dmawalk.h KH1_WK_*): the walk by kind, then the other VIF1 and GIF sends by sender */
                static const char *const wn[KH1_WK_KINDS] = { "B header", "B program", "B mesh", "grid P0", "grid P2",
                                                              "grid P3", "other VIF1", "GIF", "VIF0" };
                static KH1WalkKind w0[KH1_WK_KINDS];
                KH1WalkKind t[KH1_WK_SENDERS];
                char line[1400];
                int len = snprintf(line, sizeof line, "kh1-vita: walk by kind (ms, VU1 ms in it, sends, KiB, DIRECT KiB):"), i, j, n;
                for (i = 0; i < KH1_WK_KINDS; i++) {
                    const KH1WalkKind *c = &kh1_dma_wk[i], *o = &w0[i];
                    if (c->n != o->n)
                        len += snprintf(line + len, sizeof line - len, " %s %u / %u / %u / %u / %u;", wn[i], (c->us - o->us) / 1000,
                                        (c->vu - o->vu) / 1000, c->n - o->n, (c->qw - o->qw) >> 6, (c->dqw - o->dqw) >> 6);
                    w0[i] = *c;
                }
                vlog("%s\n", line);
                n = kh1_dma_wk_take(t, KH1_WK_SENDERS);
                for (i = 1; i < n; i++) /* by time, the largest first */
                    for (j = i; j > 0 && t[j].us > t[j - 1].us; j--) {
                        KH1WalkKind x = t[j];
                        t[j] = t[j - 1];
                        t[j - 1] = x;
                    }
                len = snprintf(line, sizeof line, "kh1-vita: walk senders (other VIF1 / GIF; ms, VU1 ms, sends, KiB, DIRECT KiB):");
                for (i = 0; i < n && i < 12 && len < (int)sizeof line - 100; i++)
                    len += snprintf(line + len, sizeof line - len, " %08x %s %u / %u / %u / %u / %u;", t[i].who,
                                    t[i].kind == KH1_WK_GIF ? "GIF" : "VIF1", t[i].us / 1000, t[i].vu / 1000, t[i].n, t[i].qw >> 6,
                                    t[i].dqw >> 6);
                vlog("%s\n", line);
            }
        }
        /* session 143: the log's own cost (each line an sceIoWrite on the thread that prints it) and the sends
         * with a problem, whose tag lists only the first few print (dmawalk.h) */
        threads_line();
        { /* 2026-11-13: the depth stores answered without the sync (gsimage.c zstore_fast) */
            extern int kh1_gs_zstore;
            extern u32 kh1_gs_zstore_fast, kh1_gs_zstore_sync;
            extern volatile u32 kh1_gs_zstore_bad;
            static u32 z0[3];
            if (kh1_gs_zstore_fast != z0[0] || kh1_gs_zstore_sync != z0[1])
                vlog("kh1-vita: zstore=%d: %u depth stores answered with no sync, %u synced, %u answered that an upload "
                     "had changed\n", kh1_gs_zstore, kh1_gs_zstore_fast - z0[0], kh1_gs_zstore_sync - z0[1], kh1_gs_zstore_bad - z0[2]);
            z0[0] = kh1_gs_zstore_fast;
            z0[1] = kh1_gs_zstore_sync;
            z0[2] = kh1_gs_zstore_bad;
        }
        if (kh1_wp_on) waitprof_lines();
        neon_line();
        vlog("kh1-vita: log: %u writes, %u ms in them; %u bad DMA sends (%u so far, the first %d printed)\n",
             vpk_log_writes - logn0, (vpk_log_us - log0) / 1000, kh1_dma_bad_sends - bad0, kh1_dma_bad_sends, KH1_DMA_BAD_SHOWN);
        log0 = vpk_log_us;
        logn0 = vpk_log_writes;
        bad0 = kh1_dma_bad_sends;
        /* This flush's I/O cost is included in the next report's log counters. */
        kh1_log_batch_flush(sceKernelGetThreadId());
        { /* 0.0.47: a writer that wrote nothing in a whole window while lines wait: the watchdog writes them */
            static unsigned prog0;
            unsigned p = kh1_log_async_progress();
            if (kh1_log_async_queued() && p == prog0) {
                vpk_log_write_now("kh1-vita: log: the writer thread made no progress in 2 s: the watchdog writes the lines\n", 88);
                kh1_log_async_drain();
            }
            prog0 = kh1_log_async_progress();
        }
        at0 = (u32)sceKernelGetProcessTimeWide();
        gbusy0 = kh1_gsq_us_busy;
        qbusy0 = kh1_gpuq_us_busy;
        qwait0 = kh1_gpuq_us_wait;
        qwaits0 = kh1_gpuq_waits;
        rbusy0 = kh1_recq_us_busy;
        rwait0 = kh1_recq_us_wait;
        rwaits0 = kh1_recq_waits;
        qpages0 = kh1_gsmem_snap_pages;
        gwait0 = kh1_gsq_us_wait;
        gwaits0 = kh1_gsq_waits;
        walk0 = kh1_dma_walk_us;
        vu0 = kh1_vu1_us;
        kick0 = kh1_vu1_kick_us;
        rec0 = us_record;
        frame0 = us_frame;
        draw0 = us_draw;
        gpu0 = kh1_vita_us_gpu;
        fin0 = kh1_vita_us_finish;
        memcpy(part0, (const u32 *)kh1_vita_us_part, sizeof part0);
        nfin0 = kh1_vita_finishes;
        memcpy(fat0, (const u32 *)kh1_vita_us_finish_at, sizeof fat0);
        memcpy(nfat0, (const u32 *)kh1_vita_finishes_at, sizeof nfat0);
        wait0 = kh1_vita_us_wait;
        present0 = kh1_vita_us_present;
        last = frames;
    }
    return 0;
}

/* session 140: memory card 1 (host/port/mc_dir.c), ux0:data/kh1/mc0 unless config.txt's mc= names
 * another directory; no card when it does not exist */
static char mc_dir[128];
extern const char *kh1_mc_root[2];

/* one key=value line of config.txt (the kit's vpk_config reads the file) */
struct config_out { char *iso; int n; };
static void config_key(char *line, char *v, void *user) {
    struct config_out *o = user;
    char *e;
    if (strcmp(line, "iso") == 0) snprintf(o->iso, o->n, "%s", v);
    else if (strcmp(line, "title") == 0) title_state = atoi(v);
    else if (strcmp(line, "trace") == 0) kh1_host_trace = atoi(v);
    else if (strcmp(line, "logbatch") == 0) log_batch = atoi(v) != 0;
    else if (strcmp(line, "logasync") == 0) log_async = atoi(v) != 0; /* 0.0.45: log_async.c */
    else if (strcmp(line, "pmuprof") == 0) profile_cpu = atoi(v) != 0;
    else if (strcmp(line, "pppnative") == 0) kh1_pppnative = atoi(v) != 0;
    else if (strcmp(line, "pppref") == 0) kh1_pppref = atoi(v); /* 2026-11-14 (ppp.c) */
    else if (strcmp(line, "pppffwd") == 0) kh1_ppp_ffwd = atoi(v) != 0; /* issue 186 (host/ovr/pppstep.c) */
    else if (strcmp(line, "pppgpu") == 0) kh1_pipes_pppgpu = atoi(v); /* issue 215 (pipes.c pg_*) */
    else if (strcmp(line, "pppconv") == 0) { extern int kh1_pipes_pppconv; kh1_pipes_pppconv = atoi(v); } /* issue 244 */
    else if (strcmp(line, "pppquad") == 0) { extern int kh1_pipes_pppquad; kh1_pipes_pppquad = atoi(v); } /* issue 251 */
    else if (strcmp(line, "pppsprite") == 0) { extern int kh1_dma_pppsprite; kh1_dma_pppsprite = atoi(v); } /* issue 223 */
    else if (strcmp(line, "pppskip") == 0) { extern int kh1_dma_pppskip; kh1_dma_pppskip = atoi(v); } /* issue 223 */
    else if (strcmp(line, "pppskip1") == 0) { extern int kh1_dma_pppskip1; kh1_dma_pppskip1 = atoi(v); } /* issue 229 */
    else if (strcmp(line, "pppsprfast") == 0) { extern int kh1_gs_sprfast; kh1_gs_sprfast = atoi(v); } /* issue 229 */
    else if (strcmp(line, "pppsprconv") == 0) { extern int kh1_pipes_pppsprconv; kh1_pipes_pppsprconv = atoi(v); } /* issue 229 */
    else if (strcmp(line, "pppprof") == 0) { /* issue 215 (dmawalk.c w_ppp, ppp_batch.h) */
        kh1_dma_pppprof = atoi(v) == 2 ? 2 : atoi(v) != 0; /* (issue 244: 2 the whole time only) */
        kh1_dma_pppprof_pipes = kh1_dma_pppprof == 1 ? kh1_pipes_pppprof : 0;
    }
    else if (strcmp(line, "qwake") == 0) kh1_gsq_qwake = atoi(v); /* 2026-11-14 (gsqueue.c) */
    else if (strcmp(line, "ldback") == 0) { extern int kh1_gs_ldback; kh1_gs_ldback = atoi(v); } /* 2026-11-14 (gsimage.c) */
    else if (strcmp(line, "gifbulk") == 0) { extern int kh1_dma_gifbulk; kh1_dma_gifbulk = atoi(v); } /* ppp-native (b) */
    else if (strcmp(line, "pppstrip") == 0) { extern int kh1_gs_pppstrip; kh1_gs_pppstrip = atoi(v); } /* ppp-native (b) */
    else if (strcmp(line, "gpuprof") == 0) profile_gpu = atoi(v) != 0;
    else if (strcmp(line, "profmanual") == 0) profile_manual = atoi(v) != 0;
    else if (strcmp(line, "scopeprof") == 0) profile_scopes = atoi(v) != 0;
    else if (strcmp(line, "flowprof") == 0) profile_flows = atoi(v) != 0;
    else if (strcmp(line, "texslots") == 0) {
        u32 count=strtoul(v,0,0);
        if(count==128 || count==256)kh1_texcache_capacity=count;
        else vlog("kh1-vita: texslots=%u ignored (use 128 or 256)\n",count);
    }
    else if (strcmp(line, "texindex") == 0) kh1_texcache_indexed = atoi(v) != 0;
    else if (strcmp(line, "texkey") == 0) kh1_texcache_srckey = atoi(v) != 0; /* 2026-11-12 (stage 7, texcache.c) */
    else if (strcmp(line, "srchash") == 0) kh1_gsmem_srchash = atoi(v); /* 2026-11-13 (gs-ops, gsmem.c) */
    else if (strcmp(line, "srcsig") == 0) kh1_gsmem_srcsig = atoi(v); /* 2026-11-16 (road step 11, gsmem.c tex_sig) */
    else if (strcmp(line, "kbpages") == 0) kh1_gsmem_kbpages = atoi(v); /* 2026-11-13 (gs-ops, gsmem.c kb_apply) */
    else if (strcmp(line, "clutlazy") == 0) kh1_gsmem_clutlazy = atoi(v); /* 2026-11-13 (gs-ops, gsmem.c) */
    else if (strcmp(line, "cluthash") == 0) kh1_gsmem_cluthash = atoi(v); /* 2026-11-13 (gs-ops, gsmem.c) */
    else if (strcmp(line, "clutkept") == 0) kh1_gsmem_clutkept = atoi(v) == 64 ? 64 : 512; /* 2026-11-12 (gsmem.c) */
    else if (strcmp(line, "tgtclamp") == 0) kh1_cmd_tgtclamp = atoi(v); /* 2026-11-12 (cmdbuf.c sampled) */
    else if (strcmp(line, "natmap") == 0) { extern int kh1_natmap; kh1_natmap = atoi(v); } /* 2026-11-13, natmap.h */
    else if (strcmp(line, "natmapc1") == 0) { extern int kh1_natmap_c1; kh1_natmap_c1 = atoi(v); } /* 2026-11-13, C1 diagnostic */
    else if (strcmp(line, "natmapc2") == 0) { extern int kh1_vu1_c2; kh1_vu1_c2 = atoi(v); } /* 2026-11-13, C2: 1 check, 2 use, 3 / 4 step 2 */
    else if (strcmp(line, "natsetup") == 0) { extern int kh1_vu1_natsetup; kh1_vu1_natsetup = atoi(v); } /* 2026-11-13, C2 step 2 */
    else if (strcmp(line, "natmapt1") == 0) kh1_natmapt1 = atoi(v); /* 2026-11-13, the map's textures: T1 diagnostic */
    else if (strcmp(line, "natmapc4") == 0) kh1_natmap_c4 = atoi(v); /* 2026-11-14, cut cells drawn batch by batch */
    else if (strcmp(line, "natmapc5") == 0) kh1_natmap_c5 = atoi(v); /* 2026-11-18 (docs/dma-vif-native.md 1c): cut P2 / P3 batches drawn whole, the GPU clipping */
    else if (strcmp(line, "natfar") == 0) kh1_natfar = atoi(v); /* 2026-11-18 (docs/dma-vif-native.md 4a): the far meshes from natmap's room */
    else if (strcmp(line, "natobjpack") == 0) { extern int kh1_natobj_pack; kh1_natobj_pack = atoi(v); } /* 2026-11-19: one matrix a bone, 62 bones a part */
    else if (strcmp(line, "natobjf") == 0) { extern int kh1_natobj_fdraw; kh1_natobj_fdraw = atoi(v); } /* 2026-11-19: a part's F by draw (natobj.c no_cb_f) */
    else if (strcmp(line, "natmapmemo") == 0) { extern int kh1_natmap_memo; kh1_natmap_memo = atoi(v); } /* 2026-11-20: P0's chain as the frame before handed it on (natmap.c) */
    else if (strcmp(line, "natmapop") == 0) { extern int kh1_dma_natmapop; kh1_dma_natmapop = atoi(v); } /* 2026-11-22: a map chain's hand-over as one GS queue op (dmawalk.c nmo_*) */
    else if (strcmp(line, "natobjvu") == 0) kh1_natobj_vuprog = atoi(v); /* 2026-11-23: a part with no noted program takes the VU's */
    else if (strcmp(line, "otalias") == 0) kh1_texcache_kalias_on = atoi(v); /* 2026-11-23: texcache.c's key aliases */
    else if (strcmp(line, "otsmp") == 0) kh1_pipes_otsmp = atoi(v); /* 2026-11-23: objtex's frame samples, 1024 slots (0: 64) */
    else if (strcmp(line, "ndtime") == 0) kh1_ndt_on = atoi(v); /* 2026-11-22: w_native_dir's parts timed (gsregs.h kh1_ndt) */
    else if (strcmp(line, "natobjfd") == 0) { extern int kh1_natobj_fdlate; kh1_natobj_fdlate = atoi(v); } /* 2026-11-22: func_0015fd20's copy only for a part that goes on its chain */
    else if (strcmp(line, "natobj13") == 0) { extern int kh1_natobj_p13; kh1_natobj_p13 = atoi(v); } /* 2026-11-20: P13's skinned parts native (natobj.c kh1_natobj_skmesh) */
    else if (strcmp(line, "raset") == 0) { extern int kh1_dma_raset; kh1_dma_raset = atoi(v); } /* 2026-11-18 (docs/dma-vif-native.md step 4 second) */
    else if (strcmp(line, "natp1call") == 0) { extern int kh1_dma_natp1call; kh1_dma_natp1call = atoi(v); } /* 2026-11-18: the shadows' END blocks */
    else if (strcmp(line, "natmapcall") == 0) { extern int kh1_dma_natmapcall; kh1_dma_natmapcall = atoi(v); } /* 2026-11-18 (docs/dma-vif-native.md 1a / 1b): the map's chains at their send; 2 the default (1a + 1b), 1 1a alone, 0 the walk */
    else if (strcmp(line, "natp2sort") == 0) kh1_natmap_p2sort = atoi(v); /* 2026-11-17 (#156), P2 grouped by texture */
    else if (strcmp(line, "natp3sort") == 0) { extern int kh1_natmap_p3sort; kh1_natmap_p3sort = atoi(v); } /* #233 */
    else if (strcmp(line, "natmapkey") == 0) kh1_natmap_keydiag = atoi(v); /* #153, diagnostic: the room key's changes */
    else if (strcmp(line, "natmapsctest") == 0) kh1_natmap_sctest = atoi(v); /* #153, a test: the scale tinted / pulsed */
    else if (strcmp(line, "natmapsc") == 0) kh1_natmap_sc = atoi(v); /* #153: the colour scale per draw (0: in the room) */
    else if (strcmp(line, "jclook") == 0) kh1_cmd_jclook = atoi(v) != 0;   /* 2026-11-16: opt-in profiling */
    else if (strcmp(line, "picgaps") == 0) kh1_vita_picgaps = atoi(v) != 0; /* 2026-11-16: opt-in profiling */
    else if (strcmp(line, "frameparts") == 0) kh1_vita_frameparts = atoi(v) != 0; /* #182: opt-in profiling */
    else if (strcmp(line, "snapchunk") == 0) { extern int kh1_pipes_snapchunk; kh1_pipes_snapchunk = atoi(v); } /* #182 */
    else if (strcmp(line, "snapback") == 0) { extern int kh1_pipes_snapback; kh1_pipes_snapback = atoi(v) != 0; } /* #204 */
    else if (strcmp(line, "drawrep") == 0) { extern int kh1_vita_drawrep; kh1_vita_drawrep = atoi(v); } /* 2026-11-14 */
    else if (strcmp(line, "snap2") == 0) { extern int kh1_gsmem_snap2; kh1_gsmem_snap2 = atoi(v); } /* 2026-11-14, item B: two frame copies */
    else if (strcmp(line, "skipmap") == 0) { extern int kh1_dma_skipmap; kh1_dma_skipmap = atoi(v) ? 1 : 0; } /* 2026-11-12, diagnostic */
    else if (strcmp(line, "skipobj") == 0) { extern int kh1_dma_skipobj; kh1_dma_skipobj = atoi(v) ? 1 : 0; } /* 2026-11-12, diagnostic */
    else if (strcmp(line, "skipppp") == 0) { extern int kh1_ppp_skip; kh1_ppp_skip = atoi(v) ? 1 : 0; } /* 2026-11-12, diagnostic */
    else if (strcmp(line, "skipblend") == 0) { extern int kh1_vita_skipblend; kh1_vita_skipblend = atoi(v); } /* 2026-11-12, diagnostic */
    else if (strcmp(line, "fasthalf") == 0) { extern int kh1_shader_half; kh1_shader_half = atoi(v) ? 1 : 0; } /* 2026-11-12, shadergen.c */
    else if (strcmp(line, "shaderstat") == 0) { extern int kh1_vita_shaderstat; kh1_vita_shaderstat = atoi(v) ? 1 : 0; } /* 2026-11-12, vitagl.c */
    else if (strcmp(line, "regtile") == 0) { extern int kh1_vita_regtile; kh1_vita_regtile = atoi(v) ? 1 : 0; } /* 2026-11-12, vitagl.c */
    else if (strcmp(line, "regmap") == 0) { extern int kh1_vita_regmap; kh1_vita_regmap = atoi(v) ? 1 : 0; } /* 2026-11-15, vitagl.c */
    else if (strcmp(line, "tilemb") == 0) { extern u32 kh1_vita_tile_mb; kh1_vita_tile_mb = (u32)atoi(v); } /* 2026-11-15 */
    else if (strcmp(line, "gpushed") == 0) { extern int kh1_vita_gpushed; kh1_vita_gpushed = atoi(v); } /* 2026-11-22, vitagl.c */
    else if (strcmp(line, "tileage") == 0) { extern u32 kh1_vita_tileage; kh1_vita_tileage = (u32)atoi(v); } /* 2026-11-16, vitagl.c */
    else if (strcmp(line, "texclamp") == 0) { extern int kh1_vita_texclamp; kh1_vita_texclamp = atoi(v); } /* 2026-11-16, vitagl.c */
    else if (strcmp(line, "texswz") == 0) { extern int kh1_vita_texswz; kh1_vita_texswz = atoi(v) ? 1 : 0; } /* 2026-11-12, vitagl.c */
    else if (strcmp(line, "loosesame") == 0) { extern int kh1_vita_loosesame; kh1_vita_loosesame = atoi(v) ? 1 : 0; } /* 2026-11-12, vitagl.c loose_texture */
    else if (strcmp(line, "loosepart") == 0) { extern int kh1_vita_loosepart; kh1_vita_loosepart = atoi(v); } /* #289, vitagl.c loose_part */
    else if (strcmp(line, "loosefit") == 0) { extern int kh1_vita_loosefit; kh1_vita_loosefit = atoi(v) ? 1 : 0; } /* #289, vitagl.c */
    else if (strcmp(line, "looseage") == 0) { extern u32 kh1_vita_looseage; kh1_vita_looseage = (u32)atoi(v); } /* #289, vitagl.c loose_age */
    else if (strcmp(line, "goto") == 0) { /* 2026-11-12: ENTRANCE@FRAME or W,R,E, host/null/room.c's room jump
                                            * (measurement runs; the comma tells the forms apart there) */
        extern const char *kh1_room_goto;
        static char g[32];
        snprintf(g, sizeof g, "%s", v);
        kh1_room_goto = g;
    }
    else if (strcmp(line, "profstart") == 0) profile_first_frame = strtoul(v,0,0);
    else if (strcmp(line, "frames") == 0) max_frames = strtoul(v, 0, 0);
    else if (strcmp(line, "perfcount") == 0) kh1_vita_perfcount = atoi(v) != 0; /* issue 168 (perfcount.c) */
    else if (strcmp(line, "cdbulk") == 0) { extern int kh1_cd_bulk; kh1_cd_bulk = atoi(v); } /* cd_image.c */
    else if (strcmp(line, "loadprof") == 0) {
        loadprof_lo = strtoul(v, &e, 0);
        loadprof_hi = *e == '-' ? strtoul(e + 1, 0, 0) : loadprof_lo;
    }
    else if (strcmp(line, "padlog") == 0) {
        padlog_lo = strtoul(v, &e, 0);
        padlog_hi = *e == '-' ? strtoul(e + 1, 0, 0) : padlog_lo;
    }
    else if (strcmp(line, "gpu") == 0) use_gpu = atoi(v);
    else if (strcmp(line, "vu1") == 0) kh1_dma_vu1 = atoi(v);
    else if (strcmp(line, "vu1tr") == 0) kh1_vu1_tr = atoi(v);
    else if (strcmp(line, "vu1nat") == 0) kh1_vu1_native = atoi(v);
    else if (strcmp(line, "vu1trovl") == 0) kh1_vu1_tr_ovl = atoi(v);
    else if (strcmp(line, "gsstrip") == 0) use_gsstrip = atoi(v);
    else if (strcmp(line, "gsworker") == 0) use_gsworker = atoi(v);
    else if (strcmp(line, "renderer") == 0) use_native = strcmp(v, "native") == 0;
    else if (strcmp(line, "natcull") == 0) kh1_pipes_nat_cull = (u32)atoi(v);
    else if (strcmp(line, "natp0") == 0) kh1_vu1_draw_p0 = atoi(v);
    else if (strcmp(line, "natp4") == 0) kh1_vu1_draw_p4 = atoi(v); /* 2026-11-10 */
    else if (strcmp(line, "natgummi") == 0) kh1_vu1_draw_gum = atoi(v);
    else if (strcmp(line, "natgummi3") == 0) kh1_vu1_draw_gum3 = atoi(v); /* 2026-11-09: C3 as native draws */
    else if (strcmp(line, "natgummivb") == 0) kh1_natvbgum = atoi(v) ? 1 : 0; /* 2026-11-12: the Gummi batches cached */
    else if (strcmp(line, "gumparts") == 0) { /* #183: opt-in profiling, nd_gum's time by part */
        extern int kh1_vu1_gumparts;
        kh1_vu1_gumparts = atoi(v) != 0;
    }
    else if (strcmp(line, "gumhome") == 0) kh1_natgumhome = atoi(v); /* #197: natdraw.h */
    else if (strcmp(line, "gummore") == 0) { /* #198: bit 0 scroll rows, bit 1 more than 30 colour blocks (3 the default, #279) */
        extern int kh1_natvbgum_more;
        kh1_natvbgum_more = atoi(v) & 3;
    }
    else if (strcmp(line, "gumcb") == 0) { /* #279: the compact colour blocks, built in the lit shader (0 off) */
        extern int kh1_natvbgum_cb;
        kh1_natvbgum_cb = atoi(v) != 0;
    }
    else if (strcmp(line, "gumcbfit") == 0) { /* #279: a compact hit at gumhome's homes: 1 padded (the default), 0 a gap, 2 home 0 */
        extern int kh1_natvbgum_cbfit;
        kh1_natvbgum_cbfit = atoi(v) & 3;
    }
    else if (strcmp(line, "gumtex") == 0) { /* #208: opt-in profiling, the Gummi ops' draw states (pipes.c) */
        extern int kh1_pipes_gumtex;
        kh1_pipes_gumtex = atoi(v) & 3; /* (#209: 2 / 3 also the exact-alpha count, ga_op) */
    }
    else if (strcmp(line, "gumhand") == 0) { /* #249: a Gummi hit's matrices kept from the hit before (0 off, 2 check) */
        extern int kh1_vu1_gumhand;
        kh1_vu1_gumhand = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0;
    }
    else if (strcmp(line, "gumcall") == 0) { /* #280: Gummi batches' CALLed chains replayed (0 walked, 2 check) */
        extern int kh1_dma_gumcall;
        kh1_dma_gumcall = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0;
    }
    else if (strcmp(line, "gumfast") == 0) { /* #295: gumcall stage 2, code words 1 frame in N (low 4 bits: 0 off, 1 every
                                                * frame, 2 check), + 16 the batches' slots on the record, + 64 its check */
        extern int kh1_dma_gumfast;
        kh1_dma_gumfast = atoi(v) < 0 ? 0 : atoi(v);
    }
    else if (strcmp(line, "gumhash") == 0) { /* #278: a known Gummi batch's hash 1 frame in N (0 every frame, 2 check) */
        extern int kh1_vu1_gumhash;
        kh1_vu1_gumhash = atoi(v) < 0 ? 0 : atoi(v);
    }
    else if (strcmp(line, "gumknown") == 0) { /* #211: the Gummi batches' kept verdicts (0 off, 2 check) */
        extern int kh1_vu1_gumknown;
        kh1_vu1_gumknown = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0;
    }
    else if (strcmp(line, "gumskip") == 0) { /* #196: a natgummivb hit's VU memory fills skipped (0 off, 2 check) */
        extern int kh1_vu1_gumskip;
        kh1_vu1_gumskip = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0;
    }
    else if (strcmp(line, "upkmask") == 0) kh1_vu1_upkmask = atoi(v); /* 2026-11-09: masked 32-bit unpacks fast */
    else if (strcmp(line, "natp11") == 0) kh1_vu1_draw_p11 = atoi(v);
    else if (strcmp(line, "natp15") == 0) kh1_vu1_draw_p15 = atoi(v);
    else if (strcmp(line, "natp23") == 0) kh1_vu1_draw_p23 = atoi(v); /* 0.0.27 */
    else if (strcmp(line, "natp23clip") == 0) kh1_vu1_nd23_zclip = atoi(v); /* 0.0.39 */
    else if (strcmp(line, "natp23far") == 0) kh1_vu1_nd23_far = atoi(v) ? 1 : 0; /* 2026-11-12 */
    else if (strcmp(line, "natp23eye") == 0) kh1_vu1_nd23_eye = atoi(v) ? 1 : 0; /* 2026-11-13 */
    else if (strcmp(line, "natp23xy") == 0) kh1_vu1_nd23_xy = atoi(v) ? 1 : 0; /* 2026-11-15 */
    else if (strcmp(line, "natp23lift") == 0) { /* 2026-11-14; 2026-11-15: the size (natdraw.h KH1_NAT_FLIFT) */
        kh1_vu1_nd23_lift = atoi(v) != 0;
        kh1_nat_lift_set(atoi(v));
    }
    else if (strcmp(line, "natvb13b5") == 0) kh1_vu1_natvb13b5 = atoi(v) ? 1 : 0; /* 2026-11-12 */
    else if (strcmp(line, "natp0near") == 0) kh1_vu1_nd0_near = atoi(v); /* 2026-11-10 */
    else if (strcmp(line, "natp12") == 0) kh1_vu1_draw_p12 = atoi(v); /* 0.0.34 */
    else if (strcmp(line, "natp14") == 0) kh1_vu1_draw_p14 = atoi(v); /* 2026-11-10 */
    else if (strncmp(line, "natp", 4) == 0 && (atoi(line + 4) == 5 || atoi(line + 4) == 6 || atoi(line + 4) == 7 ||
                                               atoi(line + 4) == 8 || atoi(line + 4) == 16)) { /* natp-rest: vu1_draw_rest.h */
        int n = atoi(line + 4);
        kh1_vu1_draw_rest = atoi(v) ? kh1_vu1_draw_rest | 1 << n : kh1_vu1_draw_rest & ~(1 << n);
    }
    else if (strcmp(line, "natp1") == 0) kh1_vu1_draw_p1 = atoi(v); /* 0.0.38 */
    else if (strcmp(line, "natgrid") == 0) { extern int kh1_natgrid; kh1_natgrid = atoi(v); } /* 0.0.30, natgrid.h */
    else if (strcmp(line, "natgridsort") == 0) kh1_natgrid_sort = atoi(v); /* 0.0.44, natgrid.h */
    else if (strcmp(line, "natgridplan") == 0) kh1_natgrid_plan = atoi(v) != 0;
    else if (strcmp(line, "natgridmemo") == 0) kh1_natgrid_memo = atoi(v); /* 2026-11-15, natgrid.h */
    else if (strcmp(line, "natjcplan") == 0) kh1_cmd_jcplan = atoi(v) != 0;
    else if (strcmp(line, "natgridpin") == 0) kh1_natgrid_pin = atoi(v);   /* 0.0.51, natgrid.h */
    else if (strcmp(line, "natgridmerge") == 0) kh1_natgrid_merge = atoi(v); /* 0.0.59, natgrid.h */
    else if (strcmp(line, "natgridpld") == 0) kh1_natgrid_pld = atoi(v);     /* 0.0.61, natgrid.h */
    else if (strcmp(line, "natgridhash") == 0) kh1_natgrid_hashn = atoi(v);  /* 0.0.62, natgrid.h */
    else if (strcmp(line, "natgridchain") == 0) kh1_natgrid_chain = kh1_vu1_grid_once = atoi(v); /* 0.0.63 */
    else if (strcmp(line, "texcachemb") == 0) { /* 0.0.53: the texture cache's budget, MiB (4 bytes a texel) */
        int mb = atoi(v);
        if (mb >= 4 && mb <= 96) kh1_texcache_budget = (u32)mb << 18;
    }
    else if (strcmp(line, "natgrid3") == 0) { extern int kh1_dma_natgrid3; kh1_dma_natgrid3 = atoi(v); } /* 0.0.52 */
    else if (strcmp(line, "natgridref") == 0) { extern int kh1_dma_natgridref; kh1_dma_natgridref = atoi(v); } /* 0.0.37 */
    else if (strcmp(line, "natp10") == 0) kh1_vu1_draw_p10 = atoi(v);
    else if (strcmp(line, "natchain") == 0) kh1_vu1_natchain = atoi(v) ? 1 : 0;
    else if (strcmp(line, "natcall") == 0) kh1_vu1_natcall = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0; /* 2026-11-07, stage 5 */
    else if (strcmp(line, "natone") == 0) kh1_vu1_natone = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0; /* 2026-11-08, stage 5 */
    else if (strcmp(line, "natonetpl") == 0) kh1_vu1_bd_tpl = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0; /* 2026-11-13 (rb-handover, vu1.h) */
    else if (strcmp(line, "natonekey") == 0) kh1_vu1_bd_keyed = atoi(v) ? 1 : 0; /* 2026-11-13 (rb-handover, vu1.h) */
    else if (strcmp(line, "natp13hit") == 0) { /* 2026-11-19 (#227, vu1.c) */
        extern int kh1_vu1_p13hit;
        kh1_vu1_p13hit = atoi(v) & 7;
    } else if (strcmp(line, "natp13tpl") == 0) { /* #230 (vu1.c bd_tpl13_make) */
        extern int kh1_vu1_bd_tpl13;
        kh1_vu1_bd_tpl13 = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0;
    } else if (strcmp(line, "natp13pay") == 0 || strcmp(line, "natp13pre") == 0 || strcmp(line, "natp18pin") == 0) { /* #232 */
        extern int kh1_vu1_p13pay, kh1_vu1_p13pre, kh1_vu1_p18pin;
        int x = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0;
        if (line[5] == '8') kh1_vu1_p18pin = x;
        else if (line[7] == 'a') kh1_vu1_p13pay = x;
        else kh1_vu1_p13pre = x;
    } else if (strcmp(line, "rbtime") == 0) kh1_rbtime = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0; /* 2026-11-13 (rb-handover, vu1.h): opt-in */
    else if (strcmp(line, "natonepin") == 0) kh1_vu1_bd_pin = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0; /* 2026-11-11, vu1.h */
    else if (strcmp(line, "natp23diag") == 0) { extern int kh1_vu1_z23diag; kh1_vu1_z23diag = atoi(v) ? 1 : 0; } /* 2026-11-12, dma-walk */
    else if (strcmp(line, "clocksmp") == 0) { extern int kh1_clocksmp; kh1_clocksmp = atoi(v) ? 1 : 0; } /* 2026-11-12, dma-walk */
    else if (strcmp(line, "zlift") == 0) { extern int kh1_vertex_zlift; kh1_vertex_zlift = atoi(v) ? 1 : 0; } /* 2026-11-12 */
    else if (strcmp(line, "hudmemo") == 0) { extern int kh1_dma_hudmemo; kh1_dma_hudmemo = atoi(v) ? 1 : 0; } /* 2026-11-12, dma-walk */
    else if (strcmp(line, "bcall") == 0) { extern int kh1_dma_bcall; kh1_dma_bcall = atoi(v) ? 1 : 0; } /* 2026-11-19, step 3 */
    else if (strcmp(line, "bowe") == 0) { extern int kh1_dma_bowe; kh1_dma_bowe = atoi(v) >= 3 ? 3 : atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0; } /* 2026-11-19, step 3; 3: #313 */
    else if (strcmp(line, "natbsend") == 0) { extern int kh1_dma_natbsend; kh1_dma_natbsend = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0; } /* 2026-11-11, stage 6 */
    else if (strcmp(line, "natonehash") == 0) kh1_vu1_bd_hashn = atoi(v) > 0 ? atoi(v) : 1;           /* 2026-11-11 */
    else if (strcmp(line, "natp13") == 0) kh1_vu1_draw_p13 = atoi(v);
    else if (strcmp(line, "natp13w") == 0) kh1_vu1_p13_worker = atoi(v);
    else if (strcmp(line, "natskin") == 0) kh1_vu1_nat_skin = atoi(v);
    else if (strcmp(line, "natvb13") == 0) kh1_vu1_natvb13 = atoi(v);
    else if (strcmp(line, "natspan") == 0) kh1_pipes_nat_span = atoi(v);
    else if (strcmp(line, "natinplace") == 0) { extern int kh1_pipes_nat_inplace; kh1_pipes_nat_inplace = atoi(v); }
    else if (strcmp(line, "natwhole") == 0) { extern int kh1_pipes_nat_whole; kh1_pipes_nat_whole = atoi(v); }
    else if (strcmp(line, "natpf") == 0) kh1_nat_prefetch = atoi(v);
    else if (strcmp(line, "natref") == 0) kh1_dma_natref = atoi(v);
    else if (strcmp(line, "natbulk") == 0) kh1_dma_natbulk = atoi(v);
    else if (strcmp(line, "natdirect") == 0) kh1_dma_natdirect = atoi(v);
    else if (strcmp(line, "clutskip") == 0) { extern int kh1_pipes_clutskip; kh1_pipes_clutskip = atoi(v); }
    else if (strcmp(line, "texskip") == 0) { extern int kh1_pipes_texskip; kh1_pipes_texskip = atoi(v); }
    else if (strcmp(line, "texoom") == 0) kh1_texcache_oom = atoi(v); /* 2026-11-20 (texcache.c take) */
    else if (strcmp(line, "texrefuse") == 0) { extern int kh1_pipes_texrefuse; kh1_pipes_texrefuse = atoi(v); } /* #179 */
    else if (strcmp(line, "texver") == 0) { extern int kh1_pipes_texver; kh1_pipes_texver = atoi(v); }
    else if (strcmp(line, "hoist") == 0) kh1_cmd_hoist = atoi(v);
    else if (strcmp(line, "cdasync") == 0) { extern int kh1_cd_async; kh1_cd_async = atoi(v); } /* 2026-11-16: plat_null.c PlatCdRead */
    else if (strcmp(line, "shcopy") == 0) kh1_cmd_shcopy = atoi(v); /* 2026-11-16: cmdbuf.h shcopy */
    else if (strcmp(line, "natjoin") == 0) kh1_cmd_natjoin = atoi(v);
    else if (strcmp(line, "natvb") == 0) kh1_natvb = atoi(v);
    else if (strcmp(line, "natvb12") == 0) kh1_natvb12 = atoi(v); /* 0.0.42 */
    else if (strcmp(line, "natvb3") == 0) kh1_natvb3 = atoi(v);   /* 0.0.45: natdraw.h "P2 / P3 entries" */
    else if (strcmp(line, "natvbmap") == 0) kh1_natvb_map = atoi(v);
    else if (strcmp(line, "natvbmb") == 0) kh1_vita_natvb_mb = (u32)atoi(v);
    else if (strcmp(line, "natvbahead") == 0) kh1_natvb_ahead = atoi(v); /* 2026-11-17 (#154): natdraw.c vb_ahead */
    else if (strcmp(line, "natvbhot") == 0) kh1_natvb_ahead_hot = atoi(v); /* 2026-11-17 (#154): vb_ahead's guard */
    else if (strcmp(line, "natvbdiag") == 0) kh1_natvb_diag = atoi(v);   /* 2026-11-17 (#154): natdraw.c vb_diag_fail */
    else if (strcmp(line, "natvbjoin") == 0) kh1_cmd_natvbjoin = atoi(v);
    else if (strcmp(line, "natvboverlap") == 0) kh1_cmd_natvboverlap = atoi(v); /* 0.0.97 */
    else if (strcmp(line, "natjcext") == 0) kh1_cmd_natjcext = atoi(v);           /* 0.0.101 */
    else if (strcmp(line, "natvbixm") == 0) kh1_natvb_mirror = atoi(v); /* 0.0.54: natdraw.c vb_mirror */
    else if (strcmp(line, "natjc") == 0) kh1_cmd_natjc = atoi(v);                 /* 0.0.55: cmdbuf.c natjc */
    else if (strcmp(line, "natjcb") == 0) kh1_cmd_natjcb = atoi(v);               /* 0.0.63: cmdbuf.c natjcb */
    else if (strcmp(line, "natobj") == 0) { /* 2026-11-13: host/port/natobj.c, the objects' shadow mode (O3) */
        extern int kh1_natobj;
        kh1_natobj = atoi(v);
    }
    else if (strcmp(line, "natobjmb") == 0) { /* 2026-11-17 (issue 155): O4's mesh reserve in natvb's arena, MiB */
        extern u32 kh1_natobj_reserve_mb;
        kh1_natobj_reserve_mb = (u32)atoi(v);
    }
    else if (strcmp(line, "natobjevict") == 0) { extern int kh1_natobj_evict; kh1_natobj_evict = atoi(v); } /* #312: 0 the reserve laid out again when full */
    else if (strcmp(line, "natobjprog") == 0) { /* 2026-11-18 (issue 155): the programs O4 draws natively */
        extern u32 kh1_natobj_progs;
        kh1_natobj_progs = (u32)strtoul(v, 0, 0);
    }
    else if (strcmp(line, "objstat") == 0) { /* 2026-11-13: host/ovr/mdl.c, the model draws counted */
        extern int kh1_objstat;
        kh1_objstat = atoi(v);
    }
    else if (strcmp(line, "drawsplit") == 0) { /* 2026-11-13: vitagl.c drawsplit, the fork's vgl_kh1_split */
        extern int kh1_vita_drawsplit, vgl_kh1_split __attribute__((weak));
        kh1_vita_drawsplit = atoi(v);
        if (&vgl_kh1_split) vgl_kh1_split = kh1_vita_drawsplit;
    }
    else if (strcmp(line, "vgldirect") == 0) { /* 0.0.66: vitagl.c, the fork's vglDrawElementsPackedKH1 */
        extern int kh1_vita_vgldirect;
        kh1_vita_vgldirect = atoi(v);
    }
    else if (strcmp(line, "pendskip") == 0) { /* 2026-11-13: vitagl.c pend_flush_sel's early return */
        extern int kh1_vita_pendskip;
        kh1_vita_pendskip = atoi(v);
    }
    else if (strcmp(line, "pendsame") == 0) { /* 2026-11-14: vitagl.c, a block its target still holds is not written */
        extern int kh1_vita_pendsame;
        kh1_vita_pendsame = atoi(v);
    }
    else if (strcmp(line, "upstamp") == 0) { /* 2026-11-15: vitagl.c, a pending block left out by its id in the frame copy */
        extern int kh1_vita_upstamp;
        kh1_vita_upstamp = atoi(v);
        kh1_gsmem_idchk = kh1_vita_upstamp >= 2;
    }
    else if (strcmp(line, "pendunder") == 0) { /* 2026-11-14: vitagl.c, a block under a covering masked draw not written */
        extern int kh1_vita_pendunder;
        kh1_vita_pendunder = atoi(v);
    }
    else if (strcmp(line, "pendmemo") == 0) { /* 2026-11-14: vitagl.c, an upload's block list kept */
        extern int kh1_vita_pendmemo;
        kh1_vita_pendmemo = atoi(v);
    }
    else if (strcmp(line, "gsstore") == 0) { /* 2026-11-16: vitagl.c, 0 = the GS store's old texel-by-texel loop */
        extern int kh1_vita_gsstore;
        kh1_vita_gsstore = atoi(v);
    } else if (strcmp(line, "gsstorechk") == 0) { /* 2026-11-16: vitagl.c, 1 = each GS store checked by the old loop */
        extern int kh1_vita_gsstorechk;
        kh1_vita_gsstorechk = atoi(v);
    } else if (strcmp(line, "gsstoredma") == 0) { /* 2026-11-18 (#140): vitagl.c, 0 = the rows copied by the CPU */
        extern int kh1_vita_gsstoredma;
        kh1_vita_gsstoredma = atoi(v);
    } else if (strcmp(line, "gsstoresplit") == 0) { /* 2026-11-18 (#140): vitagl.c, 1 = copy / average timed apart */
        extern int kh1_vita_gsstoresplit;
        kh1_vita_gsstoresplit = atoi(v);
    }
    else if (strcmp(line, "framewait") == 0) { /* 2026-11-15: vitagl.c, 1 = each frame's start waits for the GPU */
        extern int kh1_vita_framewait;
        kh1_vita_framewait = atoi(v);
    }
    else if (strcmp(line, "dls") == 0) { /* 2026-11-14: vitagl.c, a scene's depth load / store from the recorder */
        extern int kh1_vita_dls;
        kh1_vita_dls = atoi(v);
    }
    else if (strcmp(line, "dlsro") == 0) { /* #222: vitagl.c, no depth store for a scene that writes no depth */
        extern int kh1_vita_dlsro;
        kh1_vita_dlsro = atoi(v) != 0;
    }
    else if (strcmp(line, "pendlazy") == 0) { /* 2026-11-13: vitagl.c, no frame-start flush */
        extern int kh1_vita_pendlazy;
        kh1_vita_pendlazy = atoi(v);
    }
    else if (strcmp(line, "subtime") == 0) { /* 2026-11-13: vitagl.c st (the submit's steps timed) */
        extern int kh1_vita_subtime;
        kh1_vita_subtime = atoi(v);
    }
    else if (strcmp(line, "texpcache") == 0) { /* 0.0.96: vitagl.c texp */
        extern int kh1_vita_texpcache;
        kh1_vita_texpcache = atoi(v);
    }
    else if (strcmp(line, "unirows") == 0) { /* 0.0.96: vitagl.c, the fork's vglVertexUniformRowsKH1 */
        extern int kh1_vita_unirows;
        kh1_vita_unirows = atoi(v);
    }
    else if (strcmp(line, "natjcentries") == 0) {
        if ((strcmp(v, "4096") && strcmp(v, "8192")) ||
            !kh1_cmd_jc_capacity_set((u32)atoi(v)))
            vlog("kh1-vita: invalid or late natjcentries; use 4096 or 8192 before rendering\n");
    }
    else if (strcmp(line, "natjcsplit") == 0) {
        if ((strcmp(v, "0") && strcmp(v, "1")) || !kh1_cmd_jc_split_set((u32)atoi(v)))
            vlog("kh1-vita: invalid or late natjcsplit; use 0 or 1 before rendering\n");
    }
    else if (strcmp(line, "natjcmb") == 0) kh1_vita_natjc_mb = (u32)atoi(v);
    else if (strcmp(line, "natjcworld") == 0) kh1_cmd_natjcworld = atoi(v); /* 2026-11-16: cmdbuf.c */
    else if (strcmp(line, "natjcahead") == 0) kh1_cmd_natjcahead = atoi(v); /* 2026-11-17: cmdbuf.c jc_ahead */
    else if (strcmp(line, "drawstat") == 0) kh1_cmd_drawstat = atoi(v); /* 2026-11-12: drawstat.c (opt-in) */
    else if (strcmp(line, "zstore") == 0) { extern int kh1_gs_zstore; kh1_gs_zstore = atoi(v); } /* 2026-11-13 (gsimage.c) */
    else if (strcmp(line, "waitprof") == 0) kh1_wp_on = atoi(v) != 0; /* 2026-11-13: the threads' waits (opt-in) */
    else if (strcmp(line, "wptl") == 0) { /* the timeline's captures, from these frames */
        const char *p = v;
        for (wptl_n = 0; wptl_n < 8 && *p; wptl_n++) {
            wptl_at[wptl_n] = strtoul(p, (char **)&p, 0);
            if (*p == ',') p++;
        }
    }
    else if (strcmp(line, "natvbrel") == 0) kh1_cmd_natvbrel = atoi(v); /* 2026-11-08, cmdbuf.c vb_join */
    else if (strcmp(line, "natvbreb") == 0) kh1_cmd_natvbreb = atoi(v); /* 2026-11-20 (#214), cmdbuf.c vb_join */
    else if (strcmp(line, "natvbrebmax") == 0) { extern u32 kh1_cmd_natvbrebmax; kh1_cmd_natvbrebmax = (u32)strtoul(v, 0, 0); } /* #233 */
    else if (strcmp(line, "natvbbulk") == 0) kh1_cmd_natvbbulk = atoi(v);
    else if (strcmp(line, "neon") == 0) { extern u32 kh1_ovr_mask; kh1_ovr_mask = (u32)strtoul(v, 0, 0); } /* stage 9 */
    else if (strcmp(line, "neonprof") == 0) { extern int kh1_ovr_prof; kh1_ovr_prof = atoi(v); }
    else if (strcmp(line, "fnprof") == 0) { extern int kh1_fnprof_on; kh1_fnprof_on = atoi(v); } /* fnprof.c (opt-in) */
    else if (strcmp(line, "fnprofstart") == 0) { extern u32 kh1_fnprof_start; kh1_fnprof_start = (u32)strtoul(v, 0, 0); }
    else if (strcmp(line, "fnprofend") == 0) { extern u32 kh1_fnprof_end; kh1_fnprof_end = (u32)strtoul(v, 0, 0); }
    else if (strcmp(line, "natvbcheck") == 0) { extern int kh1_cmd_natvbcheck; kh1_cmd_natvbcheck = atoi(v); }
    else if (strcmp(line, "natmats") == 0) kh1_nat_mats_set(atoi(v)); /* 2026-11-16: natdraw.h kh1_nat_mats */
    else if (strcmp(line, "natvbhome") == 0) kh1_natvb_home = atoi(v);
    else if (strcmp(line, "recfast") == 0) kh1_cmd_fastrot = kh1_nat_once = atoi(v);
    else if (strcmp(line, "jcdiag") == 0) kh1_cmd_jcdiag = atoi(v) != 0;
    else if (strcmp(line, "presenttrace") == 0) kh1_vita_presenttrace = atoi(v) != 0;
    else if (strcmp(line, "gputime") == 0) kh1_vita_gputime = atoi(v);
    else if (strcmp(line, "rscale") == 0) { /* 0.0.14 */
        extern f32 kh1_render_scale;
        f32 s = (f32)atof(v);
        kh1_render_scale = s < 0.25f ? 0.25f : s > 2.0f ? 2.0f : s;
    }
    else if (strcmp(line, "present") == 0) kh1_vita_present_direct = atoi(v);
    else if (strcmp(line, "pendgpu") == 0) kh1_vita_pendgpu = atoi(v);
    else if (strcmp(line, "shot") == 0) { /* 2026-11-02: FIRST[,STEP[,COUNT]] pictures to PPMs (gxm.c shot) */
        extern u32 kh1_vita_shot_first, kh1_vita_shot_step, kh1_vita_shot_count;
        char *c = 0;
        kh1_vita_shot_first = strtoul(v, &c, 0);
        if (c && *c == ',') kh1_vita_shot_step = strtoul(c + 1, &c, 0);
        if (c && *c == ',') kh1_vita_shot_count = strtoul(c + 1, &c, 0);
    }
    else if (strcmp(line, "fdump") == 0) { /* 0.0.23: FIRST[,STEP[,COUNT]] GPU frames' structure into the log (vitagl.c) */
        extern u32 kh1_vita_fdump_first, kh1_vita_fdump_step, kh1_vita_fdump_count;
        char *c = 0;
        kh1_vita_fdump_first = strtoul(v, &c, 0);
        if (c && *c == ',') kh1_vita_fdump_step = strtoul(c + 1, &c, 0);
        if (c && *c == ',') kh1_vita_fdump_count = strtoul(c + 1, &c, 0);
    }
    else if (strcmp(line, "pendfast") == 0) kh1_vita_pendfast = atoi(v);
    else if (strcmp(line, "t4band") == 0) kh1_gsmem_t4band = atoi(v);
    else if (strcmp(line, "texblk") == 0) kh1_gsmem_texblk = atoi(v);
    else if (strcmp(line, "imgtrust") == 0) { /* 0.0.64: gsmem.c's uploads taken as the same by a sample */
        extern int kh1_gsmem_imgtrust;
        kh1_gsmem_imgtrust = atoi(v);
    }
    else if (strcmp(line, "biggen") == 0) kh1_gsmem_biggen = atoi(v);
    else if (strcmp(line, "p2same") == 0) kh1_dma_p2same = atoi(v);
    else if (strcmp(line, "p2join") == 0) kh1_dma_p2join = atoi(v);
    else if (strcmp(line, "gifref") == 0) { extern int kh1_dma_gifref; kh1_dma_gifref = atoi(v); }
    else if (strcmp(line, "objtex") == 0) { extern int kh1_dma_objtex; kh1_dma_objtex = atoi(v); } /* 2026-11-14 */
    else if (strcmp(line, "p2ref") == 0) { extern int kh1_dma_p2ref; kh1_dma_p2ref = atoi(v); }
    else if (strcmp(line, "natvbpld") == 0) kh1_natvb_pld = atoi(v);
    else if (strcmp(line, "vu0r") == 0) { extern int kh1_vu0r_on; kh1_vu0r_on = (int)strtol(v, 0, 0); }
    else if (strcmp(line, "vu0rmat") == 0) kh1_vu0r_mat=atoi(v)!=0;
    else if (strcmp(line, "vu0rcover") == 0) kh1_vu0r_cover=atoi(v)!=0;
    else if (strcmp(line, "primprep") == 0) kh1_pipes_primprep=atoi(v)!=0;
    else if (strcmp(line, "vu0rfast") == 0) { extern int kh1_vu0r_fast; kh1_vu0r_fast = atoi(v); } /* ppp-native (c) */
    else if (strcmp(line, "vu0rmat") == 0) kh1_vu0r_mat=atoi(v)!=0;
    else if (strcmp(line, "vu0rcover") == 0) kh1_vu0r_cover=atoi(v)!=0;
    else if (strcmp(line, "vu0rnat") == 0) { extern int kh1_vu0r_nat; kh1_vu0r_nat = (int)strtol(v, 0, 0); } /* vu0-native */
    else if (strcmp(line, "vu0rnatab") == 0) { extern int kh1_vu0r_natab; kh1_vu0r_natab = atoi(v); } /* vu0-native */
    else if (strcmp(line, "vu0rtime") == 0) { extern int kh1_vu0r_time; kh1_vu0r_time = atoi(v); } /* vu0-native */
    else if (strcmp(line, "b3870rep") == 0) { extern int kh1_vu0r_rep; kh1_vu0r_rep = atoi(v); } /* 2026-11-17 (vu0r.c) */
    else if (strcmp(line, "b3870gpu") == 0) { extern int kh1_b3870_gpu; kh1_b3870_gpu = atoi(v); } /* 2026-11-17 (b3870mesh.c) */
    else if (strcmp(line, "b3870dbg") == 0) { extern int kh1_b3870_dbg; kh1_b3870_dbg = atoi(v); } /* #270 diagnostic (#272: 128, and 32's sampler / palette / GS / hash logs) */
    else if (strcmp(line, "b3870tri") == 0) { extern int kh1_b3870_tri; kh1_b3870_tri = atoi(v) != 0; } /* #268 (b3870mesh.c) */
    else if (strcmp(line, "b3870why") == 0) { extern int kh1_b3870_why_t; kh1_b3870_why_t = atoi(v) != 0; } /* #268 (b3870mesh.c) */
    else if (strcmp(line, "vu0rclip") == 0) { extern int kh1_vu0r_nclip; kh1_vu0r_nclip = atoi(v) != 0; } /* busy-profile */
    else if (strcmp(line, "vu0rflags") == 0) { extern int kh1_vu0r_nflags; kh1_vu0r_nflags = atoi(v) != 0; } /* busy-profile */
    else if (strcmp(line, "vu0inl") == 0) { extern int kh1_vu0_inl; kh1_vu0_inl = atoi(v) != 0; } /* busy-profile */
    else if (strcmp(line, "natbjk") == 0) kh1_cmd_natbjk = atoi(v); /* 0.0.68: cmdbuf.c natbjk */
    else if (strcmp(line, "primbulk") == 0) kh1_cmd_primbulk = atoi(v); /* 0.0.96: cmdbuf.c primbulk */
    else if (strcmp(line, "xjoin") == 0) kh1_cmd_xjoin = atoi(v); /* 2026-11-12: cmdbuf.c xjoin */
    else if (strcmp(line, "fillstat") == 0) { extern int kh1_cmd_fillstat; kh1_cmd_fillstat = atoi(v); } /* 0.0.68 */
    else if (strcmp(line, "statememo") == 0) { extern int kh1_pipes_statememo; kh1_pipes_statememo = atoi(v); } /* 2026-11-14 (pipes.c r_state) */
    else if (strcmp(line, "primfirst") == 0) { extern int kh1_pipes_primfirst; kh1_pipes_primfirst = atoi(v); } /* 2026-11-14 (pipes.c prim_first) */
    else if (strcmp(line, "cmdptr") == 0) kh1_cmd_cmdptr = atoi(v); /* 2026-11-16 (cmdbuf.c st_take, docs/cmd-state-ptr.md) */
    else if (strcmp(line, "gsconv") == 0) { extern int kh1_pipes_gsconv; kh1_pipes_gsconv = atoi(v); } /* 2026-11-16 (pipes.c gsconv) */
    else if (strcmp(line, "keymemo") == 0) { extern int kh1_cmd_keymemo; kh1_cmd_keymemo = atoi(v); } /* 2026-11-14 (cmdbuf.c key_of) */
    else if (strcmp(line, "natrecskip") == 0) kh1_cmd_natrecskip = atoi(v); /* 2026-11-14 (cmdbuf.c on_event) */
    else if (strcmp(line, "natfold") == 0) { extern int kh1_nat_foldfast; kh1_nat_foldfast = atoi(v); } /* 2026-11-14 (natdraw.c kh1_nat_fold) */
    else if (strcmp(line, "fastfs") == 0) { extern int kh1_vita_fastfs; kh1_vita_fastfs = atoi(v); } /* 0.0.97 (vitagl.c) */
    else if (strcmp(line, "fxcheap") == 0) { extern int kh1_vita_fxcheap; kh1_vita_fxcheap = atoi(v); } /* 2026-11-17 (vitagl.c, diagnostic) */
    else if (strcmp(line, "fxnodiscard") == 0) { extern int kh1_drawstate_nodiscard; kh1_drawstate_nodiscard = atoi(v); } /* 2026-11-17 (drawstate.c) */
    else if (strcmp(line, "progwarm") == 0) { extern int kh1_vita_progwarm; kh1_vita_progwarm = atoi(v); } /* #152 (vitagl.c) */
    else if (strcmp(line, "progasync") == 0) { extern int kh1_vita_progasync; kh1_vita_progasync = atoi(v); } /* #164 (vitagl.c) */
    else if (strcmp(line, "progfresh") == 0) { extern int kh1_vita_progfresh; kh1_vita_progfresh = atoi(v); } /* #164 (vitagl.c, a test) */
    else if (strcmp(line, "natbjoin") == 0) { /* 2026-11-09 (pipes.c r_nat_chain) */
        extern int kh1_pipes_natbjoin;
        kh1_pipes_natbjoin = atoi(v);
    }
    else if (strcmp(line, "bgkeep") == 0) { extern int kh1_gxm_bgkeep; kh1_gxm_bgkeep = atoi(v); } /* 2026-11-14 (gxmrec.c) */
    else if (strcmp(line, "fragcut") == 0) { extern int kh1_gxm_fragcut; kh1_gxm_fragcut = atoi(v); } /* 2026-11-14 (gxmrec.c) */
    else if (strcmp(line, "lzcopy") == 0) kh1_gsmem_lzcopy = atoi(v); /* stage 7 (gsmem.c) */
    else if (strcmp(line, "cpfast") == 0) kh1_gsmem_cpfast = atoi(v); /* gs-native (gsmem.c) */
    else if (strcmp(line, "cpblk") == 0) kh1_gsmem_cpblk = atoi(v); /* 2026-11-13 (gs-ops, gsmem.c cp_blocks) */
    else if (strcmp(line, "kblazy") == 0) kh1_gsmem_kblazy = atoi(v);
    else if (strcmp(line, "texsrc") == 0) kh1_gsmem_texsrc = atoi(v); /* 2026-11-10: stage 4 (gsmem.c) */
    else if (strcmp(line, "snapsrc") == 0) kh1_gsmem_snapsrc = atoi(v); /* stage 4 part 2 (gsmem.c) */
    else if (strcmp(line, "ldsrc") == 0) { extern int kh1_gs_ldsrc; kh1_gs_ldsrc = atoi(v); } /* stage 4 part 2 (gsimage.c) */
    else if (strcmp(line, "ldsmall") == 0) { extern int kh1_gs_ldsmall; kh1_gs_ldsmall = atoi(v); } /* stage 4 finish */
    else if (strcmp(line, "texmulti") == 0) { extern int kh1_gsmem_texmulti; kh1_gsmem_texmulti = atoi(v); } /* stage 4 finish */
    else if (strcmp(line, "clutsrc") == 0) { extern int kh1_gsmem_clutsrc; kh1_gsmem_clutsrc = atoi(v); } /* stage 4 finish */
    else if (strcmp(line, "pendsrc") == 0) kh1_gsmem_pendsrc = atoi(v); /* stage 4 finish (gsmem.c, vitagl.c) */
    else if (strcmp(line, "gsreadsrc") == 0) { extern int kh1_vita_gsreadsrc; kh1_vita_gsreadsrc = atoi(v); } /* #328, vitagl.c */
    else if (strcmp(line, "ldgen") == 0) { extern int kh1_gs_ldgen; kh1_gs_ldgen = atoi(v); } /* stage 7 (gsimage.c) */
    else if (strcmp(line, "ldtrust") == 0) { extern int kh1_gs_ldtrust; kh1_gs_ldtrust = atoi(v); } /* stage 4 finish (gsimage.c) */
    else if (strcmp(line, "texcheck") == 0) { extern int kh1_pipes_texcheck; kh1_pipes_texcheck = atoi(v); }
    else if (strcmp(line, "wdprio") == 0) wd_prio = atoi(v);
    else if (strcmp(line, "awake") == 0) awake = atoi(v); /* 2026-11-14: the power ticks */
    else if (strcmp(line, "pad") == 0) { /* session 137v: a host pad script (host/null/pad.c) */
        static char pad[160];
        snprintf(pad, sizeof pad, "%s", v);
        kh1_vita_pad_script = pad;
    }
    else if (strcmp(line, "shacc_ext") == 0) kh1_vita_shacc_ext = atoi(v);
    else if (strcmp(line, "mc") == 0) snprintf(mc_dir, sizeof mc_dir, "%s", v);
    else if (strcmp(line, "shaderlog") == 0) kh1_vita_shaderlog = atoi(v);
    else if (strcmp(line, "shadertest") == 0) kh1_vita_shadertest = atoi(v);
    else if (strcmp(line, "shacc_restart") == 0) kh1_vita_shacc_restart = atoi(v);
    else if (strcmp(line, "gsq") == 0) use_gsq = atoi(v);
    else if (strcmp(line, "gpuq") == 0) use_gpuq = atoi(v);
    else if (strcmp(line, "latewait") == 0) late_wait = atoi(v);
    else if (strcmp(line, "gametime") == 0) game_time = atoi(v); /* 2026-11-14 (kh1_host_vblank) */
    else if (strcmp(line, "scenetime") == 0) kh1_scene_time = atoi(v) != 0; /* 2026-11-15 (host/ovr/scenetime.c) */
    else if (strcmp(line, "scenelog") == 0) kh1_scene_log = atoi(v) != 0;
    else if (strcmp(line, "gametimecap") == 0) {
        game_time_cap = atoi(v);
        if (game_time_cap < 1) game_time_cap = 1;
        if (game_time_cap > 8) game_time_cap = 8;
    } else if (strcmp(line, "vbpatfrom") == 0) {
        vb_pat_from = strtoul(v, 0, 0);
    } else if (strcmp(line, "vbpat") == 0) { /* vbpat=A,B,...: a step's vblanks from a pattern, not the clock */
        char *q = v;
        vb_pat_n = 0;
        while (*q && vb_pat_n < sizeof vb_pat) {
            long k = strtol(q, &q, 10);
            vb_pat[vb_pat_n++] = (u8)(k < 0 ? 0 : k > 8 ? 8 : k);
            while (*q == ',' || *q == ' ') q++;
        }
    }
    else if (strcmp(line, "hold") == 0) { /* 0.0.972: hold=F1,F2,... */
        char *q = v;
        hold_n = 0;
        while (*q && hold_n < 8) {
            hold_at[hold_n++] = strtoul(q, &q, 10);
            while (*q == ',' || *q == ' ') q++;
        }
    }
    else if (strcmp(line, "recq") == 0) use_recq = atoi(v);
    else if (strcmp(line, "recframe") == 0) kh1_pipes_rq_frame = atoi(v);
    else if (strcmp(line, "recthread") == 0) use_recthread = atoi(v);
    else if (strcmp(line, "reccore") == 0) rec_core = atoi(v);
    else if (strcmp(line, "rcam") == 0) kh1_vita_rcam = atoi(v);
    else if (strcmp(line, "snd") == 0) kh1_vita_snd = atoi(v);
    else if (strcmp(line, "movies") == 0) kh1_vita_movies = atoi(v); /* movie.c: the movies from the disc image, 0 the stub */
    else if (strcmp(line, "sndcore") == 0) /* #218: "1-2" is 12, cores 1-2 (atoi would read core 1) */
        kh1_vita_snd_core = strcmp(v, "1-2") == 0 ? 12 : atoi(v), snd_core_set = 1;
    else if (strcmp(line, "dmaasync") == 0) kh1_vita_dmaasync = atoi(v);
    else if (strcmp(line, "unidedup") == 0) kh1_vita_unidedup = atoi(v);
    else if (strcmp(line, "gxmrings") == 0 || strcmp(line, "parambuf") == 0 || strcmp(line, "rtscenes") == 0 ||
             strcmp(line, "vglunsafe") == 0) {} /* 0.0.23: read by vgl_ui.c before vitaGL starts */
    else if (strcmp(line, "attrcache") == 0) { extern int kh1_vita_attrcache; kh1_vita_attrcache = atoi(v); } /* 0.0.23 */
    else if (strcmp(line, "attrfast") == 0) { extern int kh1_vita_attrfast; kh1_vita_attrfast = atoi(v); } /* 0.0.46 */
    else if (strcmp(line, "matdedup") == 0) { extern int kh1_vita_matdedup; kh1_vita_matdedup = atoi(v); } /* 0.0.26, vitagl.c */
    else if (strcmp(line, "snapreuse") == 0) { extern int kh1_vita_snapreuse; kh1_vita_snapreuse = atoi(v); } /* 0.0.32 */
    else if (strcmp(line, "snapgpu") == 0) { extern int kh1_vita_snapgpu; kh1_vita_snapgpu = atoi(v); } /* 0.0.33 */
    else if (strcmp(line, "rbjoin") == 0) kh1_cmd_rbjoin = atoi(v); /* 0.0.23: cmdbuf.h */
    else if (strcmp(line, "rbcache") == 0) { extern int kh1_vita_rbcache; kh1_vita_rbcache = atoi(v); } /* 0.0.23, vitagl.c */
    else if (strcmp(line, "dmacore") == 0) kh1_vita_dmacore = atoi(v);
    else if (strcmp(line, "sndprio") == 0) kh1_vita_snd_prio = atoi(v);
    else if (strcmp(line, "sndneon") == 0) kh1_spu2_neon = (int)strtol(v, 0, 0); /* 2026-11-09: spu2.c's NEON passes */
    else if (strcmp(line, "sndneonab") == 0) snd_neon_ab = atoi(v);
    else if (strcmp(line, "sndneonb") == 0) snd_neon_b = (int)strtol(v, 0, 0); /* 2026-11-11: sndneonab's other mask */
    else if (strcmp(line, "iopmem") == 0) kh1_iop_mem_fast = atoi(v); /* 2026-11-11: iop.c's fast translated driver */
    else if (strcmp(line, "iopmemab") == 0) iop_mem_ab = atoi(v);
    else if (strcmp(line, "sndrec") == 0) kh1_vita_snd_rec = atoi(v); /* 2026-11-11: audio.c's sound recording */
    else if (strcmp(line, "sndprof") == 0) { extern int kh1_spu2_prof; kh1_spu2_prof = atoi(v); } /* #216: the mix by pass */
    else if (strcmp(line, "iopcb") == 0) kh1_iop_cb = atoi(v); /* 2026-11-09: iop.c, before the driver loads */
    else if (strcmp(line, "iopcbab") == 0) iop_cb_ab = atoi(v);
    else if (strcmp(line, "wide") == 0 || strcmp(line, "widescreen") == 0) wide = atoi(v);
    else if (strcmp(line, "strip") == 0) strip_always = atoi(v);
    else if (strcmp(line, "logkeep") == 0) { } /* #212: read before the log opens (logkeep_read) */
    else kh1_vita_menu_config(line, v); /* the mod menu's own keys (menu.c) */
}

/* 0.0.46 / 0.0.47 (the menu's Debug tab, config.txt distart=1, menu.c kh1_vita_di_start): with no pad= of its own, the
 * boot goes to the Dive's Destiny Islands room (dh00_03) with the sword kept and the shield given up.
 * 0.0.47: with the door's save image (app0:data/di_start.sav, packed from runtime/di_start.sav, or
 * ux0:data/kh1/di_start.sav; made by a host run, host/null/room.c), it plays tests/host/pads/di_jump.txt (the title and
 * New Game only) and host/null/room.c puts the image back in the Dive's first room and asks for the door's entrance:
 * ~2 minutes from the boot.  Without it, di_start.txt plays the whole route (~29,000 frames).  Then the controls are
 * yours (pad.c's end line) */
#include "platform/room.h"
#include "di_start.h"
extern int kh1_vita_di_start; /* menu.c */
static int di_read(const char *path, u8 *buf, u32 n) {
    SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    int r;
    if (fd < 0) return 0;
    r = sceIoRead(fd, buf, n);
    sceIoClose(fd);
    return r == (int)n;
}
static void di_start(void) {
    static char path[160], sav[160];
    static u8 img[KH1_ROOM_SAVE_BYTES];
    const char *script = kh1_di_start_script;
    int len, jump = 0;
    SceUID fd;
    if (!kh1_vita_di_start) return;
    if (kh1_vita_pad_script) {
        vlog("kh1-vita: distart=1: pad=%s given, played instead\n", kh1_vita_pad_script);
        return;
    }
    snprintf(sav, sizeof sav, "%s/di_start.sav", kh1_vita_dir);
    if (di_read("app0:data/di_start.sav", img, sizeof img) || di_read(sav, img, sizeof img)) {
        script = kh1_di_jump_script;
        jump = 1;
    }
    len = (int)strlen(script);
    snprintf(path, sizeof path, "%s/%s", kh1_vita_dir, jump ? "di_jump.txt" : "di_start.txt");
    sceIoRemove(path); /* #176: Vita3K's SCE_O_TRUNC kept an older, longer file's tail (lines out of frame order) */
    fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0 || sceIoWrite(fd, script, len) != len) {
        vlog("kh1-vita: distart=1: cannot write %s (0x%08x): the Vita's controls\n", path, (u32)fd);
        if (fd >= 0) sceIoClose(fd);
        return;
    }
    sceIoClose(fd);
    kh1_vita_pad_script = path;
    if (jump) {
        kh1_room_warp_arm(img);
        vlog("kh1-vita: distart=1: %s (title, New Game), then the door's save image and entrance %d: straight into the "
             "Destiny Islands room (sword kept, shield given up), then your controls\n", path, KH1_ROOM_WARP_ENTRANCE);
    } else
        vlog("kh1-vita: distart=1: no di_start.sav: playing %s, the whole route to the Destiny Islands room (sword kept, "
             "shield given up), then your controls\n", path);
}
/* #212: config.txt's logkeep= (default 3): kh1.log of the launches before kept as kh1.log.1 (the last) to kh1.log.N.  The
 * log opens before config() reads config.txt, so this key alone is read first.  The last logkeep= line wins, as in
 * config(); outside 0-9 it is clamped. */
static int log_keep = 3;
static void logkeep_key(char *line, char *v, void *user) {
    (void)user;
    if (strcmp(line, "logkeep") == 0) log_keep = atoi(v);
}
static void logkeep_read(void) {
    char path[128];
    snprintf(path, sizeof path, "%s/config.txt", kh1_vita_dir);
    vpk_config_read(path, logkeep_key, 0);
    if (log_keep < 0) log_keep = 0;
    if (log_keep > 9) log_keep = 9;
}
/* LOG (kh1.log) to LOG.1, LOG.1 to LOG.2 ... up to LOG.KEEP, the old LOG.KEEP removed; nothing when KEEP is 0 or there is
 * no LOG (hw_run and Vita3K runs move the owner's kh1.log aside first, so their runs shift nothing).  The destination is
 * removed before each rename (the Vita's rename does not replace a file).  Returns the renames that failed. */
static int log_rotate(const char *log, int keep) {
    char from[160], to[160];
    SceIoStat st;
    int i, bad = 0;
    if (keep <= 0 || sceIoGetstat(log, &st) < 0) return 0;
    snprintf(to, sizeof to, "%s.%d", log, keep);
    sceIoRemove(to);
    for (i = keep - 1; i >= 0; i--) {
        if (i) snprintf(from, sizeof from, "%s.%d", log, i);
        else snprintf(from, sizeof from, "%s", log);
        snprintf(to, sizeof to, "%s.%d", log, i + 1);
        if (sceIoGetstat(from, &st) < 0) continue; /* a gap in the copies */
        sceIoRemove(to);
        if (sceIoRename(from, to) < 0) bad++;
    }
    return bad;
}
static void config(char *iso, int n) {
    char path[128];
    struct config_out o;
    o.iso = iso;
    o.n = n;
    snprintf(path, sizeof path, "%s/config.txt", kh1_vita_dir);
    {
        extern int kh1_shader_half;
        kh1_shader_half = 1; /* 2026-11-12: the Vita's default (shadergen.c's, the host's, is 0); fasthalf=0 turns it off */
    }
    {
        extern int kh1_natobj;
        kh1_natobj = 2; /* 2026-11-17 (docs/native-objects-renderer.md, 0.0.167): O4 on by default on the Vita (natobj.c's,
                         * the host's, is 0); natobj=0 turns it off */
    }
    {
        extern int kh1_b3870_gpu;
        kh1_b3870_gpu = 1; /* 2026-11-18 (docs/native-b3870.md, 0.0.181): PPP's flag-4 quads on the GPU by default on the
                            * Vita (b3870mesh.c's, the host's, is 0); b3870gpu=0 turns it off */
    }
    {
        extern int kh1_b3870_tri;
        kh1_b3870_tri = 1; /* #292 (docs/native-b3870.md "Default"): type 2's commands on the GPU path too, by default on
                            * the Vita (b3870mesh.c's, the host's, is off); the console draws their effects (0.8.268);
                            * b3870tri=0 turns it off */
    }
    kh1_cmd_natvbreb = 1; /* 2026-11-20 (#214, docs/native-map-renderer.md "Joined draws whose base moves back"): a cached
                           * run whose entry is before the draw's joins it, by default on the Vita (cmdbuf.c's, the
                           * host's, is 0); natvbreb=0 turns it off */
    {
        extern int kh1_drawstate_nodiscard;
        kh1_drawstate_nodiscard = 1; /* 2026-11-18 (docs/waterfall-fill.md, 0.0.172 / 0.0.180): the alpha test's discard
                                      * left out where it changes nothing on screen, by default on the Vita (drawstate.c's,
                                      * the host's, is 0); fxnodiscard=0 turns it off */
    }
    vpk_config_read(path, config_key, &o);
}

/* no disc image: a red screen until START, then exit */
static void no_disc(const char *iso) {
    vlog("kh1-vita: %s: no disc image (put your own dump at %s/kh1.iso, see docs/vita-build.md)\n", iso,
           kh1_vita_dir);
    fflush(stdout);
    kh1_vita_fill(0xFF0000A0u);
    while (!(kh1_vita_buttons() & 0x0008)) sceDisplayWaitVblankStart();
    sceKernelExitProcess(0);
}

int main(int argc, char **argv) {
    char iso[256], log[128];
    /* the EE's FPU flushes denormals to zero (portability rule 7): the VFP's FZ bit (FPSCR bit 24);
     * the game's coroutines take it with the rest of FPSCR (the kit's vpk_ucontext.S, docs/vita-port-kit.md) */
    {
        unsigned int fpscr;
        __asm__ volatile("vmrs %0, fpscr" : "=r"(fpscr));
        __asm__ volatile("vmsr fpscr, %0" : : "r"(fpscr | (1u << 24)));
    }
    kh1_vita_thread_note(sceKernelGetThreadId(), "game"); /* native-plan.md stage 0: the `threads:` line */
    kh1_wp_thread(KH1_WP_GAME);
    /* the main thread's stack below its own MAIN_OWN: the coroutines' stacks; session 147: the DMA walk owns all of
     * it (3d-zk: a chain's data at 0x846a3c30, the main thread's own part, refused): the kit's procparam module */
    costack_bytes = vpk_main_stack_to_costack(MAIN_OWN);
    sceIoMkdir(kh1_vita_dir, 0777);
    snprintf(log, sizeof log, "%s/kh1.log", kh1_vita_dir);
    logkeep_read(); /* #212: before the log opens; config() reads the rest of config.txt below */
    {
        int bad = log_rotate(log, log_keep);
        vpk_log_open(log, "kh1-vita: log open\n");
        vlog("kh1-vita: logkeep=%d (the launches before kept as kh1.log.1 to kh1.log.%d, default 3; 0 overwrites)%s\n",
             log_keep, log_keep, bad ? ": a rename failed, an older copy may be gone" : "");
    }
    vlog("kh1-vita: build %s, backend vitaGL (local library)\n", KH1_BUILD_VERSION);
    vlog("kh1-vita: %u KiB of the main thread's stack for the game's threads and tasks\n", costack_bytes >> 10);
    { /* 2026-11-03: the image's segments where the loader put them (plat_null.c's kh1_null_image: `end` is not
       * moved with the data segment) */
        static SceKernelModuleInfo mi;
        extern char end[];
        SceUID id = sceKernelGetModuleIdByAddr(&costack_bytes);
        int i;
        mi.size = sizeof mi;
        if (id >= 0 && sceKernelGetModuleInfo(id, &mi) >= 0) {
            for (i = 0; i < 2; i++) kh1_null_image(i, (unsigned long)mi.segments[i].vaddr, mi.segments[i].memsz);
            vlog("kh1-vita: image: code %08x+%x, data %08x+%x (linked end %08x)\n", (u32)mi.segments[0].vaddr,
                 mi.segments[0].memsz, (u32)mi.segments[1].vaddr, mi.segments[1].memsz, (u32)end);
        } else
            vlog("kh1-vita: image: no module info (%08x)\n", (u32)id);
    }
    /* session 137v (the real Vita's speed): an application starts at 333 MHz; the A9s at 444, the bus and
     * the GPU at 222 as other ports set them (Vita3K takes the calls and runs as fast either way) */
    {
        VpkClocks c;
        vpk_clocks_set(VPK_CLOCKS_MAX, &c);
        vlog("kh1-vita: clocks: ARM %d MHz (was %d), bus %d, GPU %d, GPU crossbar %d\n", c.arm, c.arm_was, c.bus, c.gpu,
             c.gpu_xbar);
    }
    if (kh1_vita_display_init(D_002A6890)) {
        vlog("kh1-vita: no framebuffer\n");
        sceKernelExitProcess(1);
    }
    snprintf(iso, sizeof iso, "%s/kh1.iso", kh1_vita_dir);
    snprintf(mc_dir, sizeof mc_dir, "%s/mc0", kh1_vita_dir);
    kh1_dma_vu1 = 1; /* the 3D (config.txt's vu1=) */
    KH1_DMA_GRID_CHAINS(); /* 0.0.29: the map grid's chains, counted (dmawalk.h) */
    kh1_cmd_rbjoin = 1; /* 0.0.23: config.txt rbjoin=0 for the old scene splits (cmdbuf.h) */
    kh1_vu1_natvb13 = 2; /* 0.0.29: P13 GPU-skinned (0.0.27 / 0.0.28 A/B on the Vita: the Dive's P13 stretches ~24 -> ~27.5
                          * fps, P13 -30 to -70 %); config.txt natvb13=0 for the parse every frame */
    kh1_vu1_clock = vita_us;
    kh1_texcache_budget = 12u << 20; /* 0.0.53: 24 MiB of texels; 0.0.54: 48 (the 0.0.53 log: every decode in the
                                      * landscape an entry dropped for the budget, the heap ~80 of its 160 MiB) */
    config(iso, sizeof iso);
    vlog("kh1-vita: natjcentries=%u metadata=%u bytes (8192 reserved in both modes; buckets=4096, CPU records=2097152 bytes, JC_KEEP=5; GPU budget natjcmb=%u)\n",
         kh1_cmd_jc_capacity(), kh1_cmd_jc_metadata_bytes(), kh1_vita_natjc_mb);
    vlog("kh1-vita: natgridplan=%d natjcplan=%d (P2a opaque planning and validated P0 descriptor hints)\n",
         kh1_natgrid_plan, kh1_cmd_jcplan);
    vlog("kh1-vita: natjcsplit=%u (1: independent equal map/replay and chain entry/byte arenas; total budgets unchanged)\n", kh1_cmd_jc_split());
    vlog("kh1-vita: natjcworld=%d (natjc's memory emptied: 1 at a world change, 2 at a room change, 0 never)\n",
         kh1_cmd_natjcworld);
    vlog("kh1-vita: natvbahead=%d natvbhot=%d natvbdiag=%d (an allocation in natvb's ring that does not fit: %d / 16 of its "
         "GPU bytes ahead of the head leave the lookup together, unless more than %d %% of the ring is in flight; 0 the head "
         "alone)\n", kh1_natvb_ahead, kh1_natvb_ahead_hot, kh1_natvb_diag, kh1_natvb_ahead, kh1_natvb_ahead_hot);
    vlog("kh1-vita: natjcahead=%d (an allocation in pool 0 that does not fit: %d / 16 of its GPU bytes ahead of the head "
         "leave the lookup together; 0 the head alone)\n", kh1_cmd_natjcahead, kh1_cmd_natjcahead);
    awake_start(); /* 2026-11-14: before the shader cache and the first loads */
    vlog("kh1-vita: pppnative=%d (ordered PPP batches, default 1)\n",kh1_pppnative);
    kh1_dma_pppgpu_begin = kh1_pipes_ppp_begin; /* issue 215: pppgpu (pipes.c decides) */
    kh1_dma_pppgpu_end = kh1_pipes_ppp_end;
    vlog("kh1-vita: pppgpu=%d (the effects' primitives a run as one op, GPU vertex arrays, default 1; 2 check mode)\n",
         kh1_pipes_pppgpu);
    vlog("kh1-vita: pppprof=%d (w_ppp's time by part on the GS worker, default 0; 2 the whole time only)\n",
         kh1_dma_pppprof); /* issue 215, 244 */
    { /* issue 244 */
        extern int kh1_pipes_pppconv;
        vlog("kh1-vita: pppconv=%d (pppgpu's strips made with the run's constants and repeated vertices kept, default 1; "
             "2 check mode)\n", kh1_pipes_pppconv);
    }
    {
        extern int kh1_pipes_pppquad;
        vlog("kh1-vita: pppquad=%d (pppgpu's XYZF2 strips, the PPP models' quad packets, made in one pass with the GS "
             "model's counts, default 1 with pppconv=1; 2 check mode)\n", kh1_pipes_pppquad);
    }
    { /* issue 223 */
        extern int kh1_dma_pppsprite, kh1_dma_pppskip;
        vlog("kh1-vita: pppsprite=%d pppskip=%d (the effects' sprite loops in bulk, repeated CLUT loads not looked up; "
             "defaults 1, 2 check mode)\n", kh1_dma_pppsprite, kh1_dma_pppskip);
    }
    { /* issue 229 */
        extern int kh1_dma_pppskip1, kh1_gs_sprfast, kh1_pipes_pppsprconv;
        vlog("kh1-vita: pppskip1=%d pppsprfast=%d pppsprconv=%d (a run of CLUT loads skipped from its second, sprites both "
             "GS memory models refuse by PRIM answered at once, pppgpu's sprites from two converted corners; defaults 1, "
             "2 check mode for the last two)\n", kh1_dma_pppskip1, kh1_gs_sprfast, kh1_pipes_pppsprconv);
    }
    vlog("kh1-vita: vu0rmat=%d (b3870 native matrix kernels, default 1)\n",kh1_vu0r_mat);
    vlog("kh1-vita: vu0rcover=%d (b3870 path counters, default 1)\n",kh1_vu0r_cover);
    vlog("kh1-vita: primprep=%d (reuse primitive preparation, default 1)\n",kh1_pipes_primprep);
    { extern int kh1_vu0r_nat; vlog("kh1-vita: vu0rnat=0x%x (native VU0 builders, default 0x50)\n", kh1_vu0r_nat); }
    vlog("kh1-vita: texslots=%u texindex=%d texkey=%d (defaults 256/1/1; texture byte budget unchanged)\n",
         kh1_texcache_capacity,kh1_texcache_indexed,kh1_texcache_srckey);
    vlog("kh1-vita: clutkept=%d (kept CLUTs, default 512)\n", kh1_gsmem_clutkept);
    vlog("kh1-vita: cluthash=%d (CLUT loads kept by their blocks' hashes, default 1)\n", kh1_gsmem_cluthash);
    { extern int kh1_dma_objtex; vlog("kh1-vita: objtex=%d (renderer B's textures bound from the model's file, default 1; 2 checks)\n", kh1_dma_objtex); }
    vlog("kh1-vita: srchash=%d (source-bound blocks' hashes kept by their source key, default 1)\n", kh1_gsmem_srchash);
    vlog("kh1-vita: srcsig=%d (a texture's signature stores a waiting block whose hash the memo gave, on the GS worker, default 1)\n",
         kh1_gsmem_srcsig);
    vlog("kh1-vita: kbpages=%d (an unchanged upload's kept blocks only in the pages stored to since, default 1)\n", kh1_gsmem_kbpages);
    vlog("kh1-vita: clutlazy=%d (an 8-bit CLUT load's buffer copy waits for a reader, default 1)\n", kh1_gsmem_clutlazy);
    vlog("kh1-vita: cpblk=%d (local copies of whole blocks a block at a time, default 1)\n", kh1_gsmem_cpblk);
    vlog("kh1-vita: tgtclamp=%d (a target's texture checked over the target's columns, default 1)\n", kh1_cmd_tgtclamp);
    {
        extern int kh1_vita_loosesame;
        vlog("kh1-vita: loosesame=%d (a loose texture read back equal to its last conversion is not converted again, "
             "default 1)\n", kh1_vita_loosesame);
        {
            extern int kh1_vita_loosepart, kh1_vita_loosefit;
            extern u32 kh1_vita_looseage;
            vlog("kh1-vita: loosepart=%d (a large loose texture converted again only in its cells whose pages moved, "
                 "default 1; 2 checks); loosefit=%d (a large one's GPU memory: an unused entry of its size first, the "
                 "unused large ones given back when a creation fails, default 1); looseage=%u (frames a large unused one "
                 "is kept, default 60)\n", kh1_vita_loosepart, kh1_vita_loosefit, kh1_vita_looseage);
        }
    }
    {
        extern int kh1_shader_half;
        vlog("kh1-vita: fasthalf=%d (the fast fragment form's colour registers in half precision, default 1)\n",
             kh1_shader_half);
    }
    {
        extern int kh1_vita_regtile, kh1_sampler_tile, kh1_vita_regmap, kh1_sampler_remap;
        extern u32 kh1_vita_tile_mb;
        kh1_sampler_tile = kh1_vita_regtile; /* (sampler.h: the recorder's samplers take tiles only with this backend) */
        kh1_sampler_remap = kh1_vita_regmap; /* 2026-11-15 (sampler.h): and every region axis of an indexed texture */
        vlog("kh1-vita: regmap=%d (an indexed texture's region windows, clamped or repeated, drawn from a mapped copy with a "
             "direct read, default 1; up to %u MiB of copies, tilemb=)\n", kh1_vita_regmap, kh1_vita_tile_mb);
        vlog("kh1-vita: regtile=%d (REGION_REPEAT tiles at the origin drawn from a repeated tile texture with the GPU's "
             "repeat, default 1)\n", kh1_vita_regtile);
    }
    {
        extern int kh1_vita_texswz;
        vlog("kh1-vita: texswz=%d (cached textures stored swizzled, RGBA8 / A1B5G5R5 / P8 up to 256 x 256, default 1)\n",
             kh1_vita_texswz);
    }
    /* Initialize PMU process defaults before creating the worker threads. */
    kh1_profile_init(profile_cpu, profile_gpu, profile_first_frame,profile_manual,profile_scopes,profile_flows);
    kh1_vita_presenttrace_init();
    kh1_vita_perfcount_start(); /* issue 168: the work counters (perfcount.c), before the worker threads */
    vlog("kh1-vita: jcdiag=%d presenttrace=%d (opt-in allocator diagnosis and bounded CPU presentation cadence)\n",
         kh1_cmd_jcdiag, kh1_vita_presenttrace);
    di_start(); /* 0.0.46: the menu's Destiny Islands start (distart=1) */
    kh1_mc_root[0] = mc_dir;
    {
        SceIoStat st;
        vlog("kh1-vita: memory card 1: %s (%s)\n", mc_dir, sceIoGetstat(mc_dir, &st) >= 0 ? "found" : "none");
    }
    if (!kh1_cd_image_open(iso)) {
        vlog("kh1-vita: %s: not found or not readable\n", iso);
        snprintf(iso, sizeof iso, "%s/kh1.bin", kh1_vita_dir);
        if (!kh1_cd_image_open(iso)) no_disc(iso);
    }
    { /* session 137v: its size, against the copy on the PC (a short copy stops the loads where it ends) */
        SceIoStat st;
        if (sceIoGetstat(iso, &st) >= 0)
            vlog("kh1-vita: disc image %s, %llu bytes\n", iso, (unsigned long long)st.st_size);
        else
            vlog("kh1-vita: disc image %s\n", iso);
    }
    { /* 2026-11-01: what one read of the clock costs (the VU1 runs, the GS worker's ops and the walks each read it) */
        u32 t0 = vita_us(), i, t1;
        for (i = 0; i < 1000; i++) (void)vita_us();
        t1 = vita_us();
        vlog("kh1-vita: clock: %u ns a read (sceKernelGetProcessTimeWide)\n", t1 - t0);
    }
    vlog("kh1-vita: vu1=%d (the 3D), vu1tr=%d (its programs as C), vu1nat=%d, pad %s\n", kh1_dma_vu1, kh1_vu1_tr, kh1_vu1_native, kh1_vita_pad_script ? kh1_vita_pad_script : "the Vita's controls");
    /* the chain walk feeds the GS memory model (KH1_HOST_TRACE >= 2 on the host); session 135: without
     * its line per send (~7 a frame through the unbuffered log) unless config.txt asks for trace=2 */
    if (kh1_host_trace < 2) {
        kh1_host_trace = 2;
        kh1_dma_quiet = 1;
    }
    /* session 136: the GPU renderer when its shaders can be had: the recorder (host/null/pipes.c) takes each
     * kick and transfer, gxm.c draws each frame's commands, and the model keeps GS memory but draws no
     * pixels for the picture (no flat sprites); else the software picture as before */
    gpu_on = use_gpu && kh1_vita_gxm_init() == 0;
    vlog("kh1-vita: picture: %s\n", gpu_on ? "the GPU through vitaGL" : "the GS model's, by the CPU");
    /* the wide screen: the 16:9 view needs the GPU's targets (the GS model's buffers stay the PS2's 512), so without
     * the GPU it falls back to the stretch; set before the game's first frame and the GS worker */
    if (wide == 1 && !gpu_on) wide = 2;
    if (wide == 1) {
        kh1_view_init(960.0f / 544.0f);
        kh1_null_hud_wide(kh1_view_side16);
    }
    kh1_vita_display_mode(wide == 1 || wide == 2 ? wide : 0, strip_always);
    kh1_vita_menu_init(&wide, &late_wait, &use_native, &strip_always, gpu_on);
    { extern f32 kh1_render_scale; if (kh1_render_scale != 1.0f) vlog("kh1-vita: rscale=%.2f: the 3D, display and Z-as-colour targets at %.0f%% of the PS2's size\n", (double)kh1_render_scale, (double)(kh1_render_scale * 100.0f)); }
    vlog("kh1-vita: screen: %s\n", wide == 1 ? "16:9, the wide view (wide=1)" : wide == 2 ? "4:3 stretched to 16:9 (wide=2)"
                                                                               : "4:3 in black bars (wide=0)");
    if (gpu_on) {
        kh1_pipes_start();
        kh1_gs_prim_hook = timed_prim;
        kh1_pipes_frame_hook = vita_frame;
        {
            extern void (*kh1_gs_store_hook)(u32, u32, u32, u32, u32, u32, u32, void *);
            kh1_gs_store_hook = gs_store; /* 0.0.72: a store from a GPU target reads the target */
        }
        kh1_pipes_gxm_count = 0; /* gxm.c records the frame's GXM calls itself: no second count on the worker */
        kh1_vita_present_gpu();
        /* session 141: the GS side on the second core, the game (and the VIF1 / VU1 programs) on the first */
        if (use_gsq) {
            /* stage 7: gsworker=0 the GS queue's ops on the GPU frame's thread, 2 on the game thread; refused, the worker */
            int r = use_gsworker == 0 && use_gpuq && kh1_gpuq_start() == 0 && kh1_gsq_start_gq(8u << 20) == 0 ? 0
                    : use_gsworker == 2 && use_gpuq && kh1_gsq_start_inline(8u << 20) == 0          ? 0
                                                                                              : kh1_gsq_start(8u << 20);
            if (r == 0) sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_0);
            /* 2026-11-01: the native payloads' pool (natref=1; dmawalk.c path1_draw), made even when renderer=native
             * is off, so the menu's switch finds it */
            if (r == 0 && kh1_dma_natref && kh1_pool_start(4u << 20)) vlog("kh1-vita: natref: no pool (payloads copied)\n");
            vlog("kh1-vita: GS side: %s\n", r ? "the game's thread (no worker)" : kh1_gsq_gq
                 ? "the GPU frame's thread on the third core, in the recording's order (gsworker=0: no GS worker)"
                 : kh1_gsq_inline ? "the game's thread at each publish, through the queue (gsworker=2: no GS worker)"
                 : "a worker thread on the second core");
            if (r == 0 && kh1_gsq_inline && !snd_core_set) kh1_vita_snd_core = 1; /* stage 7: the worker's core, free */
            if (r == 0 && kh1_gsq_gq) {
                /* stage 7: the recording's ops and the frame's submit run where the GS ops do, on the GPU frame's
                 * thread: the hook reads the live model, no copies; the kicks and strips handed on as with recq=1 */
                kh1_pipes_snap = 0;
                kh1_pipes_gpu_wait = 0;
                kh1_pipes_gpu_put = 0;
                kh1_gs_prim_hook = kh1_pipes_prim;
                if (use_gsstrip) kh1_gs_strip_hook = kh1_pipes_strip;
                if (!snd_core_set) kh1_vita_snd_core = 1; /* the worker's core, free now */
                vlog("kh1-vita: gsworker=0: the GS side, the recording and the frame's submit in series on the third core%s; "
                     "sndcore=%d\n", kh1_gs_strip_hook ? ", the VU1 strips whole" : "", kh1_vita_snd_core);
            } else if (r == 0 && use_gpuq) { /* session 142: the frame's GPU work on the third core, from a copy of the frame */
                kh1_pipes_snap = kh1_gpuq_start() == 0;
                if (kh1_pipes_snap) {
                    kh1_pipes_gpu_wait = kh1_gpuq_wait;
                    kh1_pipes_gpu_put = kh1_gpuq_put;
                }
                vlog("kh1-vita: the frame's GPU work: %s\n", kh1_pipes_snap ? "a thread on the third core" : "the GS worker (no thread)");
                /* session 146: the recording on that thread too (a kick's own time is then not timed: two clock
                 * reads a kick, ~3,000 kicks a drawn frame in the Dive, were a share of the worker's time) */
                if (kh1_pipes_snap && use_recq) {
                    static const u32 rmasks[4] = { SCE_KERNEL_CPU_MASK_USER_0, SCE_KERNEL_CPU_MASK_USER_1,
                                                   SCE_KERNEL_CPU_MASK_USER_2, SCE_KERNEL_CPU_MASK_SYSTEM };
                    u32 rm = rmasks[rec_core >= 0 && rec_core <= 3 ? rec_core : 3];
                    if ((use_recthread ? kh1_recq_start_thread(2u << 20, rm) : kh1_recq_start(2u << 20)) == 0) {
                        kh1_gs_prim_hook = kh1_pipes_prim;
                        if (use_gsstrip) kh1_gs_strip_hook = kh1_pipes_strip;
                    }
                }
                vlog("kh1-vita: the recording: %s%s%s\n", kh1_recq_thread ? "a thread of its own" : kh1_recq_on ? "on the GPU frame's thread"
                     : "the GS worker's", kh1_gs_strip_hook ? ", the VU1 strips whole" : "",
                     kh1_recq_on && kh1_pipes_rq_frame ? ", the frame op's passes there too (recframe=1)" : "");
                if (kh1_recq_on && !kh1_recq_thread)
                    vlog("kh1-vita: recthread=%d: the recording and the frame's submit in series on the third core%s\n",
                         use_recthread, use_recthread ? " (no recording thread could be made)" : "");
                else if (kh1_recq_on)
                    vlog("kh1-vita: recthread=1: the recording on its own thread (%s%d), the frame's submit on the third "
                         "core\n", kh1_recq_mask ? "reccore=" : "any core, refused by core ", rec_core);
            }
            if (r == 0 && kh1_vita_dmaasync) { /* 0.0.19: the DMA sends' walks (VIF1, VU1) on a walker thread */
                static const u32 masks[4] = { SCE_KERNEL_CPU_MASK_USER_0, SCE_KERNEL_CPU_MASK_USER_1,
                                              SCE_KERNEL_CPU_MASK_USER_2, SCE_KERNEL_CPU_MASK_SYSTEM };
                u32 c = kh1_vita_dmacore >= 0 && kh1_vita_dmacore <= 3 ? (u32)kh1_vita_dmacore : 3;
                int w = kh1_walkq_start(1u << 20, masks[c]);
                /* the sound never shares the walker's core (0.0.19's log: sndcore=3 kept from an earlier test put the
                 * mixer above the walker on core 3, the walker ~1.8 s busy a window) */
                if (w == 0 && (int)c == kh1_vita_snd_core) kh1_vita_snd_core = c ? 0 : -1;
                /* #218: sndcore=12 / -2 keep off core 0; a walker on core 1 or 2 leaves them the other */
                else if (w == 0 && (c == 1 || c == 2) && (kh1_vita_snd_core == 12 || kh1_vita_snd_core == -2))
                    kh1_vita_snd_core = (int)(3 - c);
                else if (w == 0 && c == 3 && !snd_core_set) kh1_vita_snd_core = 0;
                if (w == 0 && kh1_recq_thread && kh1_recq_mask && (int)c == rec_core) /* item B */
                    vlog("kh1-vita: dmaasync: the walker shares core %u with the recording thread (reccore=%d)\n", c, rec_core);
                if (w == 0)
                    vlog("kh1-vita: dmaasync=%d: the sends walked on a thread on core %u%s; sndcore=%d\n", kh1_vita_dmaasync, c,
                         kh1_vita_dmaasync == 2 ? ", up to a frame behind the game" : ", each frame waited for",
                         kh1_vita_snd_core);
                else
                    vlog("kh1-vita: dmaasync=%d: no walker thread on core %u (0x%08x): the sends walked on the game thread\n",
                         kh1_vita_dmaasync, c, (u32)w);
            }
        }
        /* the native renderer: P18's runs transformed by the GPU (its vertex variants compiled in gxm.c) */
        kh1_dma_native = use_native && kh1_vita_gxm_native_ok;
        if (!kh1_vita_gxm_skin_ok) kh1_vu1_nat_skin = 0; /* 2026-11-01: without the skinned shaders, the CPU's sums */
        if (!kh1_vita_gxm_skin_ok && kh1_vu1_natvb13 >= 2) kh1_vu1_natvb13 = 0; /* 2026-11-07: nor GPU-skinned entries */
        if (!kh1_vita_gxm_lit_ok) kh1_natvb12 = 0; /* 0.0.42: without the lit shaders, P12's colours on the CPU */
        if (!kh1_vita_gxm_lit_ok) kh1_natvbgum = 0; /* 2026-11-12: nor the Gummi batches' */
        if (!kh1_vita_gxm_sk5_ok || !kh1_vita_gxm_skin_ok) kh1_vu1_natvb13b5 = 0; /* 2026-11-12: nor five-bone entries */
        if (!kh1_vita_gxm_map_ok) kh1_natvb3 = 0;  /* 0.0.45: without the map shaders, P2 / P3's fog and scroll on the CPU */
        if (!kh1_vita_gxm_map_ok) kh1_natmap_sc = 0; /* #153: nor natmap's colour scale (the map program) */
        if (kh1_dma_native) {
            vlog("kh1-vita: natchain=%d (native parses %s)\n", kh1_vu1_natchain,
                 kh1_vu1_natchain ? "read from the chain, payloads written into the pool" : "read VU memory, as before");
            vlog("kh1-vita: natcall=%d (renderer B's mesh chains %s)\n", kh1_vu1_natcall,
                 kh1_vu1_natcall == 2 ? "run natively and walked, compared (check mode)"
                 : kh1_vu1_natcall ? "handed to VU1 without the walk" : "walked, as before");
            vlog("kh1-vita: natone=%d (renderer B's cached mesh chains %s)\n", kh1_vu1_natone,
                 kh1_vu1_natone == 2 ? "handed over as one (dry) and per packet, compared (check mode)"
                 : kh1_vu1_natone ? "handed over as one, MPGs compared once" : "per packet, as before");
            vlog("kh1-vita: natonepin=%d natonehash=%d (natone's kept chains %s)\n", kh1_vu1_bd_pin, kh1_vu1_bd_hashn,
                 kh1_vu1_bd_pin == 2 ? "hashed every time, the left-out hashes that differ counted (check mode)"
                 : kh1_vu1_bd_pin ? "hashed one frame in N once trusted" : "hashed every time, as before");
            vlog("kh1-vita: natonekey=%d (natone's kept chains %s); natonetpl=%d (their payloads %s); rbtime=%d\n",
                 kh1_vu1_bd_keyed, kh1_vu1_bd_keyed ? "by address, length, program and key, four a set" : "one an address, as before",
                 kh1_vu1_bd_tpl, kh1_vu1_bd_tpl == 2 ? "from the chain's template, checked against the old tests (check mode)"
                 : kh1_vu1_bd_tpl ? "from the chain's template" : "from their entries, as before", kh1_rbtime);
            {
                extern int kh1_vu1_p13hit;
                vlog("kh1-vita: natp13hit=%d (renderer B's P13 hits: owed unpacks %s, natone's slots %s, chain summaries %s)\n",
                     kh1_vu1_p13hit, kh1_vu1_p13hit & 1 ? "cut" : "as before", kh1_vu1_p13hit & 2 ? "as pointers" : "copied a packet",
                     kh1_vu1_p13hit & 4 ? "kept" : "made each time");
            }
            {
                extern int kh1_vu1_bd_tpl13;
                vlog("kh1-vita: natp13tpl=%d (natone's kept P13 chains %s)\n", kh1_vu1_bd_tpl13,
                     kh1_vu1_bd_tpl13 == 2 ? "from the chain's template, checked against the key test (check mode)"
                     : kh1_vu1_bd_tpl13 ? "from the chain's template" : "with the key test a packet, as before");
            }
            {
                extern int kh1_vu1_p13pay, kh1_vu1_p13pre, kh1_vu1_p18pin;
                vlog("kh1-vita: natp13pay=%d natp13pre=%d natp18pin=%d (#232; 0 off, 2 check mode)\n", kh1_vu1_p13pay,
                     kh1_vu1_p13pre, kh1_vu1_p18pin);
            }
            {
                extern int kh1_clocksmp;
                vlog("kh1-vita: clocksmp=%d (the walks', natone's and the GS worker's blocks' clock reads %s)\n", kh1_clocksmp,
                     kh1_clocksmp ? "1 in 8, counted x8" : "every one, as before");
            }
            {
                extern int kh1_vertex_zlift;
                vlog("kh1-vita: zlift=%d (the GS path's overlays %s)\n", kh1_vertex_zlift,
                     kh1_vertex_zlift ? "lifted by their XY / Z truncation (GEQUAL, no Z write)" : "at the GS's Z, as before");
            }
            {
                extern int kh1_dma_hudmemo;
                vlog("kh1-vita: hudmemo=%d (the HUD's shift / stretch ops %s)\n", kh1_dma_hudmemo,
                     kh1_dma_hudmemo ? "put only when they change" : "put every send, as before");
            }
            {
                extern int kh1_dma_natbsend;
                vlog("kh1-vita: natbsend=%d (renderer B's header and program sends %s)\n", kh1_dma_natbsend,
                     kh1_dma_natbsend == 2 ? "run natively (dry) and walked, compared (check mode)"
                     : kh1_dma_natbsend ? "handed to VU1 without the walk" : "walked, as before");
            }
            {
                extern int kh1_pipes_natbjoin;
                vlog("kh1-vita: natbjoin=%d (natone's chains on the GPU thread %s)\n", kh1_pipes_natbjoin,
                     kh1_pipes_natbjoin == 2 ? "expanded joined and per packet, compared (check mode), drawn per packet"
                     : kh1_pipes_natbjoin ? "a chain at a time, indices joined once" : "a packet at a time, as before");
            }
            vlog("kh1-vita: natvb=%d (renderer B's runs %s), %u KiB of GPU memory\n", kh1_natvb,
                 kh1_natvb == 2 ? "cached by address, 1 qword in 8 hashed" : kh1_natvb ? "cached by address, every word hashed"
                 : "parsed every frame", kh1_natvb_bytes >> 10);
            vlog("kh1-vita: natvb13=%d (P13's runs %s)\n", kh1_vu1_natvb13,
                 kh1_vu1_natvb13 >= 2 && kh1_natvb ? "cached GPU-skinned (at most 4 bones)"
                 : kh1_vu1_natvb13 && kh1_natvb ? "cached as P18's" : "parsed every frame");
            vlog("kh1-vita: natvbmap=%d (renderer A's map batches %s)\n", kh1_natvb_map,
                 kh1_natvb && kh1_natvb_map ? "cached by address too" : "parsed every frame");
            vlog("kh1-vita: natp15=%d (P15, the clipped models, %s)\n", kh1_vu1_draw_p15,
                 kh1_vu1_draw_p15 ? "drawn as P11's payload, the GPU clipping it" : "on its VU1 program");
            vlog("kh1-vita: natp23=%d (P2 / P3, the fogged map and its translucent layer, %s)\n", kh1_vu1_draw_p23,
                 kh1_vu1_draw_p23 ? "drawn as P0's payload with F per vertex" : "on their VU1 programs");
            vlog("kh1-vita: natp1=%d (P1, renderer A's float-STQ draws, %s)\n", kh1_vu1_draw_p1,
                 kh1_vu1_draw_p1 ? "drawn as P0's payload" : "on its VU1 program");
            vlog("kh1-vita: natp12=%d (P12, the lit models, %s)\n", kh1_vu1_draw_p12,
                 kh1_vu1_draw_p12 ? "drawn as P11's payload with each vertex's lit colour" : "on its VU1 program");
            vlog("kh1-vita: natp14=%d (P14, the lit skinned models, %s)\n", kh1_vu1_draw_p14,
                 kh1_vu1_draw_p14 ? "drawn as P11's payload with each vertex's lit colour" : "on its VU1 program");
            vlog("kh1-vita: natp5=%d natp6=%d natp7=%d natp8=%d natp16=%d (vu1_draw_rest.h: the shadow silhouettes, the point "
                 "light, the forced-PRIM fog, the lens grid as P0's payload; the lit clipped models as P11's)\n",
                 kh1_vu1_draw_rest >> 5 & 1, kh1_vu1_draw_rest >> 6 & 1, kh1_vu1_draw_rest >> 7 & 1,
                 kh1_vu1_draw_rest >> 8 & 1, kh1_vu1_draw_rest >> 16 & 1);
            { /* 0.0.23: the GPU thread's pass switches (vitagl.c, cmdbuf.h) */
                extern int kh1_vita_rbcache, kh1_vita_attrcache, kh1_vita_matdedup, kh1_vita_unirows;
                vlog("kh1-vita: CLUT readbacks: rbcache=%d (%s), rbjoin=%d (%s); attrcache=%d; matdedup=%d; unirows=%d\n", kh1_vita_rbcache,
                     kh1_vita_rbcache ? "rows read whole, a repeat left out" : "entry by entry", kh1_cmd_rbjoin,
                     kh1_cmd_rbjoin ? "one from another target leaves the scene open" : "each ends the scene", kh1_vita_attrcache,
                     kh1_vita_matdedup, kh1_vita_unirows);
            }
            vlog("kh1-vita: natskin=%d (P13's two-bone vertices summed %s)\n", kh1_vu1_nat_skin,
                 kh1_vu1_nat_skin ? "by the GPU's vertex shader" : "on the CPU");
            vlog("kh1-vita: natp13w=%d (P13's parse %s)\n", kh1_vu1_p13_worker,
                 kh1_vu1_p13_worker ? "on the GS worker, the game thread only walking the run" : "on the game thread");
        }
        vlog("kh1-vita: renderer: %s\n", kh1_dma_native ? "native (P18 drawn by the GPU's transform)"
                                         : use_native ? "the GS path (renderer=native asked, its vertex shaders unavailable)"
                                         : "the GS path");
    } else {
        kh1_gsmem_flat(1);  /* the clears, fades and letterbox filled into the model */
        kh1_present_pal(1); /* the indexed decodes through the port's palette cache */
        kh1_present_tex(1); /* the textured sprites through the port's texture cache */
        kh1_vita_present_on();
    }
    /* 0.0.45 (log_async.c): the log's writes on core 3 below the sound's priority, so no game thread waits on the
     * card (after the console's sleep each write took ~0.4 s, and the game thread's line every 60 frames hitched) */
    if (log_async) {
        /* (the fourth core is SCE_KERNEL_CPU_MASK_SYSTEM, as audio.c's sound threads; refused, any user core) */
        /* 0.0.46: the priority is relative to the default (0x10000100 is 0xA0, the log's "prio a0"): 0.0.45's + 0xB0
         * (0x150) was out of range and the thread never started (`logasync=1: no writer thread`); + 0x10 is 0xB0,
         * below the game's threads and the sound's */
        /* 0.0.47: above the sound's priority (0x9C) on that core: it sleeps in the card's writes, so it takes little,
         * and below the sound in 0.0.46 a busy core 3 could leave it unrun (the 0.0.46 run's log ended for every thread
         * at once); the watchdog drains it itself when it stops (watchdog below) */
        int ok = kh1_log_async_start(0x10000100 - 8, SCE_KERNEL_CPU_MASK_SYSTEM) ||
                 kh1_log_async_start(0x10000100 - 8, SCE_KERNEL_CPU_MASK_USER_ALL);
        if (kh1_log_async_thread() >= 0) kh1_vita_thread_note(kh1_log_async_thread(), "log");
        vlog("kh1-vita: logasync=1: %s\n", ok ? "the log written by its own thread (core 3)" : "no writer thread, each caller writes");
    }
    {
        /* session 141: on the third core, out of the game's and the GS worker's way.  2026-11-01: above the GPU
         * thread's priority (wdprio=, default -20): at the same priority it ran only when that thread blocked, and its
         * 2 s windows stretched to 10-40 s in the fights; it is busy ~25 ms a window, most of it the log's writes */
        SceUID t = sceKernelCreateThread("kh1_watchdog", watchdog, 0x10000100 + wd_prio, 0x4000, 0, SCE_KERNEL_CPU_MASK_USER_2, 0);
        if (t >= 0) sceKernelStartThread(t, 0, 0);
        kh1_vita_thread_note(t, "watchdog");
    }
    if (gpu_on && kh1_vita_gputime) { /* 2026-10-31: the scenes' GPU time (gxm.c), a poll on any core above the game's */
        SceUID t = sceKernelCreateThread("kh1_gputime", kh1_vita_gputime_thread, 0x10000100 - 8, 0x2000, 0, 0, 0);
        if (t >= 0) sceKernelStartThread(t, 0, 0);
        vlog("kh1-vita: gputime=1: each scene's GPU time polled (the frame rate is lower for it)\n");
    }
    kh1_vita_audio_init();
    kh1_vita_movie_init(); /* track B: the movies from the disc image (movie.c), movies=0 the stub */
    { extern void kh1_fnprof_init(void); kh1_fnprof_init(); } /* stage 9: fnprof=1 in a KH1_FNPROF=1 build */
    vlog("kh1-vita: func_00100558 (the game's main)\n");
    func_00100558(argc, argv);
    vlog("kh1-vita: func_00100558 returned after %lu frames, %u disc reads, %lu overlay calls\n", frames,
           kh1_host_cd_reads, ovl_calls);
    fflush(stdout);
    kh1_vita_quit(0);
    return 0;
}
