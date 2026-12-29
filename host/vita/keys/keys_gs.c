/* config.txt's keys of
 * the GS model and its worker (gsmem.c, gsregs.c, gsimage.c, gsqueue.c), the texture cache (texcache.c), the
 * command recorder (cmdbuf.c, natvb) and the pipes to the GPU thread (pipes.c, gxmrec.c, drawstate.c)
 * (#342: host/vita/main.c's config_key hands them to this table, host/vita/keys/keys.h).
 *
 *   ux0:data/kh1/config.txt   optional "key=value" lines:
 *       recframe=N            2026-10-31: 1 (the default, with recq=1) runs the frame op's passes and the frame's GPU
 *                             work as one more recording op on the GPU frame's thread; the GS worker only copies GS
 *                             memory and the frame's texels for it (host/null/pipes.c kh1_pipes_rq_frame); 0 keeps
 *                             the passes on the worker, as before
 *       natcull=N             with renderer=native, the cull mode of P18's back-face-culled runs: 1 (the default)
 *                             CCW in the window, 2 CW, 0 none (if Sora shows his inside, try 2)
 *       natvbahead=N          2026-11-17 (#154, docs/natvb-ahead.md): an allocation in natvb's ring that does not fit
 *                             takes a margin of N / 16 of the ring's GPU bytes ahead of the FIFO head out of the lookup
 *                             together, freed once the GPU is done with them (default 4, 1-8); 0 off, only the head
 *                             leaves the lookup (as before)
 *       natvbhot=P            2026-11-17 (#154): natvbahead's guard: no margin while the ring's findable entries in flight
 *                             are more than P % of its bytes (it would thrash); the head alone then (default 50; 100 off)
 *       natvbixm=0            0.0.54: the GPU thread's joins read each run's indices from natvb's (uncached) memory; 1, the
 *                             default: from a cached copy made as each entry is made (natdraw.c vb_mirror)
 *       natvbixc=0            2026-12-25 (#505, docs/vita-gpu-memory-stalls.md): that copy is as large as natvb's arena (24
 *                             MiB of heap, as before); 1, the default: only the arena's 512-byte pages that hold indices, in a
 *                             pool of natvbixckb KiB (a list with no room there is read from GPU memory); 2: both, every
 *                             joined list compared (the natvbixc line)
 *       natvbixckb=N          the pool's KiB (default 4096)
 *       natjc=0               0.0.55: the map ops' joined index lists made again every frame (as before); 1, the default:
 *                             kept across frames in GPU memory of their own and drawn from there while the op's records
 *                             are the same (cmdbuf.c natjc); 2 also checks each kept list against the joins' (counted)
 *       natbjk=0              0.0.68: natbjoin's chains copy their joined indices into the ring every frame (as 0.0.67);
 *                             1, the default: drawn from a copy kept in natjc's GPU memory (cmdbuf.c natbjk)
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
 *       imgtrust=N            0.0.64: the GS worker's same-bytes check of an upload from the source last found the
 *                             same: a sampled check, the whole one 1 frame in N (default 8; whole for 60 frames after a
 *                             room change, a disc read or a GS store); 1 the whole check every time (gsmem.c)
 *       natjcb=0              0.0.63: renderer B's joined draws' indices written into the ring every frame (as before);
 *                             1, the default: kept in natjc's memory and drawn from there while the same runs join
 *                             (cmdbuf.c natjcb); 2 also checks each kept list against the runs' indices (counted)
 *       natjcsplit=0|1      P1: independent map/replay and chain cache arenas (default 1)
 *       natjcentries=N        P1: startup entry cap, 4096 reference or 8192 default; byte budgets unchanged
 *       natjcworld=0|1|2      2026-11-16 (docs/natjc-world-reset.md): natjc's memory emptied at a world change (1, the
 *                             default), at every room change (2), or never (0, as before); the natjc line counts the resets
 *       natjcahead=N          2026-11-17 (docs/natjc-pool0-ahead.md): an allocation in pool 0 that does not fit takes a
 *                             margin of N / 16 of its GPU bytes ahead of the FIFO head out of the lookup together, freed
 *                             once JC_KEEP frames old (default 4, 1-8); 0 off, only the head leaves the lookup (as before)
 *       texcachemb=N          0.0.53: the decoded-texture cache's budget in MiB, 4 to 96 (default 48 since 0.0.54): the
 *                             Destiny Islands landscape decoded 22-31 textures a window again (texcache.c's counts)
 *       heapres=N             #499 (docs/vita-gpu-memory-stalls.md "newlib's heap"): MiB of newlib's heap the texture
 *                             cache and the frame's texel chunks leave free (default 6, 0-32; 0: they fill it, as before)
 *                             by giving up entries no frame drew for 120 frames and chunks idle for 16 copies
 *       heapown=1             #499 (docs/vita-gpu-memory-stalls.md "newlib's heap"): a diagnostic, off by default: who
 *                             holds newlib's heap, by the code address that asked (main.c's malloc; the `heap owners`
 *                             lines every 2 s).  A `heapown` before the other keys sees the most blocks
 *       bigmem=0              #530 (docs/vita-main-memory.md): the GS worker's address table (6 MiB) comes from newlib's
 *                             heap; 1, the default: from the physically contiguous memory nothing else uses
 *       eatmem=N              #530, a test switch: N MiB of the app's main memory taken at the start and kept (0: off)
 *       rtfail=N              #530, a test switch: from GPU frame N on no new target gets a render target, as when the
 *                             main memory is used up (-N: only one made for one scene a frame); 0, the default: off
 *       texoom=0              2026-11-20 (docs/native-map-renderer.md "The new area's collapse"): a texture the cache
 *                             cannot allocate (the heap full) is refused (a loose texture converted on every use), as
 *                             before; 1, the default: the oldest entries not drawn this frame are dropped and it is kept
 *       texrefuse=0           2026-11-18 (#179, docs/di-texture-lookup-stall.md): every texture lookup asks the cache, a
 *                             texture it refused (at its budget) read and hashed again each time (as before); 1, the
 *                             default: a refusal is kept by TEX0 and page stamp and not asked again until the stamp
 *                             moves, the cache drops an entry or 600 frames pass (N > 1: N frames)
 *       natjcplan=0           P2a: disable validated P0 recording descriptor hints (default 1)
 *       natspan=0             with renderer=native, the GS worker puts each native record to the recording queue as
 *                             its own op (as before 2026-11-01; 1, the default: a payload's records as one op)
 *       recfast=0             the GPU thread's recording as before 2026-11-01 (1, the default: each native strip
 *                             vertex converted once, natdraw.c; the frame op's pass hoist moving commands in blocks,
 *                             cmdbuf.c; the same draws either way)
 *       natjoin=0             with renderer=native, each native run its own GPU draw (as before 2026-11-01; 1, the
 *                             default: a run joins the native draw before it when nothing differs but its matrices,
 *                             cmdbuf.c nat_join; the same triangles in the same order)
 *       clutskip=0            every CLUT load goes to the recorder (1, the default since 2026-11-02: a load that repeats
 *                             the one before into the same bound palette is left out; pipes.c on_clut)
 *       natvb=0               with renderer=native and natchain=1, renderer B's runs (P18, P11, P10) parsed and
 *                             converted every frame (as before 2026-11-02); 1: cached by their records' address, a run
 *                             whose words hash the same hands over only its matrices and is drawn from GPU memory with
 *                             indices (natdraw.h natvb), every word hashed; 2, the default: the same, one qword in 8
 *                             hashed (on the Vita, 1's hash costs as much as the parse it saves; a rewrite that misses
 *                             those qwords would go unseen, none seen in the logs)
 *       natvbmap=0            with natvb on, renderer A's map batches (P0, P4) parsed and converted every frame (as
 *                             before 2026-11-06); 1, the default: cached by their four unpacks' addresses as natvb's,
 *                             drawn from GPU memory, an op's batches joined into one draw a list (natdraw.h natvbmap)
 *       otalias=0             2026-11-23 (docs/dma-vif-native.md "w_native_dir's parts, measured"): a texture entry holds
 *                             one source key, as before; 1 (the default) further keys that matched its bytes are kept
 *                             (texcache.c kalias), so two sources of the same texels do not hash it in turn
 *       otsmp=0               2026-11-23 (docs/dma-vif-native.md "w_native_dir's parts, measured"): objtex's frame samples
 *                             in 64 slots, as before; 1 (the default) 1024.  The `otsmp=` line (with ndtime=1) splits
 *                             the binds' time
 *       natvb12=0             0.0.42: P12's runs parsed every frame, each vertex's colour lit on the CPU (as before); 1, the
 *                             default: with natvb on, P12's runs cached with their normals and lit by the vertex shader
 *                             (natdraw.h "P12's lit entries"): a hit hands over the stubs, the matrices, the light rows and
 *                             colours.  A draw with a negative light colour is parsed as before
 *       natvb3=0              0.0.45: P2 / P3's batches (the fogged map, the cells' translucent layer) parsed every frame,
 *                             their fog and UV scroll on the CPU (as before); 1, the default: with natvb and natvbmap on,
 *                             cached as P0's and drawn by the map vertex shader, which makes F from w and adds the scroll
 *                             row (natdraw.h "P2 / P3 entries"); a batch not wholly inside the z planes is parsed as before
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
 *       atfree=0              2026-12-07 (natra-9, docs/native-renderer-a.md "The alpha test that cannot fail"): a map
 *                             form draw that discards where its alpha test fails is drawn with no discard when its texels'
 *                             and vertices' alphas cannot fail the test (the same pixels; the GPU keeps its hidden-surface
 *                             removal); 1 the default, 0 as before, 2 check mode (nothing changed, each such draw's ranges
 *                             compared: texels read again, each run's vertices against natmap's range; the `natra-9:` line);
 *                             natra-10: the GS path's draw commands too, decided when the frame is done from the texels
 *                             bound when each was made and its own vertices (the `natra-10:` line)
 *       atfsafe=0             #471 (cmdbuf.c "atfsafe"): atfree (and atfobj) read the GS worker's texture and palette
 *                             entries while they record, as before; 1, the default: what they need of an entry comes
 *                             with its upload, so an entry the worker refills or frees meanwhile cannot give a wrong
 *                             answer; 2 also compares one range in 8 with the entries (the `atfsafe=` line)
 *       atorder=0             2026-12-08 (natra-11, docs/native-renderer-a.md "The map's no-discard draws first"): in a
 *                             stretch of consecutive opaque depth-writing map draws, those with no discard (atfree's) are
 *                             drawn before the discarding ones; exact but where two meet at the same depth; 1 the
 *                             default, 0 as recorded, 2 check mode (nothing moved, counted; the `natra-11:` line)
 *       natjcmap=N            2026-12-06 (natra-7, docs/native-renderer-a.md): with natjcsplit=1, the map's kept lists
 *                             get N eighths of natjc's GPU bytes and CPU words, renderer B's chains the rest (7 the
 *                             default; 4 the halves as before; read before rendering)
 *       natjcspan=0           2026-12-06 (natra-6, docs/native-renderer-a.md): a natjc chunk ends where a run's entry lies
 *                             before its first (as before); 1, the default: only where the chunk's entries would span
 *                             too many vertices, the list counting from its lowest entry (cmdbuf.c; the `natra-6:` line)
 *       natjcown=0            2026-12-04 (natra-5, docs/native-renderer-a.md): a natjc chunk's first run may join the
 *                             draw before (then the chunk is joined run by run) as before; 1, the default: it starts a
 *                             draw of its own, filled from the kept list (cmdbuf.c; the `natra-5:` line)
 *       natmapbm=0            2026-12-04 (natra-5): a P2 / P3 cell's plane tests made every time; 1, the default: their
 *                             outcome kept by the cell while the matrices they read stand; 2 the check mode (natmap.c)
 *       natjcrid=0            2026-12-03 (natra-4, docs/native-renderer-a.md): natjc finds a map run's kept list by
 *                             hashing and comparing its records as before; 1, the default: by the run's id from
 *                             natmap.c, no record read; 2 the check mode (cmdbuf.c; the `natjcrid=` line)
 *       natvbjcap=N           2026-12-03 (natra, docs/native-renderer-a.md): a join that would copy a natjc kept list or
 *                             raise a draw's indices is refused when the draw already holds more than N indices (512
 *                             the default; 0 no cap; cmdbuf.c; the `natvbjcap=` line)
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
 *       natvbhome=0           every natvb entry's matrices at u_m[0], so cached runs never join (1, the default: each
 *                             new entry's after the last one's, natdraw.c)
 *       hoist=0               keep the game's pass order (2026-10-31; 1, the default: passes that split a scene and
 *                             do not touch it, the Dive's shadow, are drawn ahead of it and its two parts joined)
 *       t4band=0              T4 uploads stored a pixel at a time (as before 2026-11-04); 1, the default: whole 32 x 16
 *                             blocks at once (host/null/gsmem.c band_t4: the world map's streamed T4 textures)
 *       texblk=0              no stored-block cache (as before 2026-11-04); 1, the default: a whole-block upload's
 *                             blocks kept by a hash of its bytes and copied in when those bytes come again
 *                             (host/null/gsmem.c kb_*: Select World's textures streamed through one slot)
 *       lzcopy=0              stage 7 (docs/native-plan.md "Stage 7, second"): a local->local copy in GS memory copies in
 *                             every block still waiting (kblazy's kept blocks, texsrc's bound ones) first, as before;
 *                             1, the default: only the blocks its two rectangles touch
 *       kblazy=0              an upload from kept blocks copies them at once (as before 2026-11-07); 1, the default:
 *                             their bytes are copied only when something reads or stores them (gsmem.c lz_*)
 *       natvbpld=0            natvb's sampled hash without prefetches (as before 2026-11-09); 1, the default: its
 *                             words and natone's entries fetched ahead (natdraw.c kh1_natvb_pld)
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
 *                             decodes (as 0.5.32-0.8.0); 1: the GS worker stores it there and then, as srchash=0 did
 *                             (0.8.210-0.8.261); 2, the default (#291): the block is noted, and the GS worker stores
 *                             it at the frame copy if it is still waiting (gsmem.c kh1_gsmem_tex_sig, sig_flush,
 *                             docs/gs-ops-wait.md)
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
 *       snapchunk=N           #182: 1 (the default) copies the texels a frame's uploads read for the GPU thread into
 *                             1 MiB chunks kept from frame to frame (host/null/pipes.c, docs/gs-frame-op.md), so a
 *                             room load's large copy no longer fails and leaves the GPU frame on the GS worker; 0 one
 *                             buffer grown to 1.5 times a frame's need, as before; 2 the chunks checked (each entry
 *                             hashed as copied and after its submit, on the frameparts=1 line)
 *       snapback=0            #204 (#195): 1, the default: after the frame's copy fails (the GPU frame on the GS
 *                             worker), the copies are tried again later, the gap doubling while tries fail; 0 given up
 *                             for good, as before #195 (docs/gs-frame-op.md "Back to the copies"; the old form,
 *                             snapchunk= plus 10, still works)
 *       snapoff=0             #329: GS memory's frame copy for the GPU thread takes every page stored to at every frame
 *                             op that stored one (as before); 1, the default when gsreadsrc is on (0 when it is off):
 *                             only the pages the GPU thread's readers can read (the uploads into the targets' pages,
 *                             the loose textures'), and no copy at all in a frame op that changed none of them
 *                             (host/null/gsmem.c, pipes.c; docs/gs-frame-op.md); 2: every upload's pages kept too
 *       snapbits=0            #513 (docs/gs-worker-ops.md "The upload's pages against the targets'"): snapoff=1 looks at an
 *                             upload's 512 page bits one by one, as before; 1, the default: 16 words against a bit map
 *                             of the targets' pages; 2: check mode, both compared (the `snapbits=` line)
 *       natgsdirect=0         #324: every PATH1 mark (a VU1 program start on VIF1) a GS queue op of its own (as before);
 *                             1: the marks held on the game thread and handed to the GS worker inside the op that
 *                             follows them (a natdirect payload's, a map chain's, or one op of n marks), the same calls
 *                             in the same order (host/null/dmawalk.c pm_*; docs/gs-frame-op.md "The native ops' GS
 *                             side"); 2, the default (#356): that, and renderer B's texture send (rbtex) put as a record
 *                             of the payload ops' own instead of its w_send and w_objtex ops and a publish, so a run
 *                             of parts is one w_native_dir op (docs/gs-frame-op.md "Renderer B's texture sends in the
 *                             payload ops")
 *       gifrec=0              #325: every GIF channel block a w_block op on the GS worker and every primitive it kicks
 *                             a recording op of its own (as before); 1, the default: the blocks with no IMAGE data
 *                             (the 2D, the HUD, the menus, the text) one w_grec op a run of a sender's blocks, their
 *                             primitives put to the recorder as runs in one draw state (pipes.c's run hooks, as
 *                             pppgpu's), the same GS model writes; 2 the check mode (each joined primitive's state and
 *                             chunk made again and compared) (host/null/dmawalk.c w_grec; docs/gs-conv-worker.md)
 *       grspan=0              2026-11-27: each w_grec op's open run put at its op's end (as before); 1, the default:
 *                             kept until the next w_grec op's primitives join it or anything else is put (gsqueue.c
 *                             kh1_recq_before), and hrstate's join after a state move in w_grec's runs too (pipes.c;
 *                             the `grspan=` line; docs/gs-worker-ops.md "w_grec's runs across its ops")
 *       clutbound=0           2026-11-27: every CLUT load that is not left out put to the recorder (as before); 1, the
 *                             default: a load whose palette is the one bound already, nothing filled, its entries in
 *                             no drawn page, not put (it only broke the batch); 2 the check mode (put, counted)
 *       lkop=1                #401: a profile (0, the default, off): the recorder's texture lookups and CLUT loads by
 *                             the GS worker's op and by what answered them, each lookup asked what could key it
 *                             (pipes.c kh1_pipes_lk_tex / _clut; the `lkop=` lines; docs/emulation-map.md
 *                             "Source-keyed lookups"), and the loads that reached the CLUT memo by its first test that
 *                             failed (the `lkop=` memo lines)
 *       rpsrc=0               #405: the memo that leaves out a repeated CLUT load (pppskip, hudskip) keyed by gsmem.c's
 *                             stamps, which any store, binding or draw mark moves (as before); 1, the default: by the
 *                             CLUT's source key (its blocks' bindings, or their content hashes, with CBP / CPSM) and
 *                             TEXA, the palette cache's state as before; 2 the check mode: the stamps decide, the source
 *                             key compared on every load, a load only it would leave out done in full and checked
 *                             (pipes.c kh1_pipes_rpsrc; the `rpsrc=` line; docs/emulation-map.md "Source-keyed lookups")
 *       clutmm=0              #415: a CLUT load the pppskip memo did not leave out asks gsmem.c for its palette (as
 *                             before); 1, the default: 16 loads kept by TEX0, TEXA and the CLUT's source key, a load
 *                             found there with its palette slot still holding the conversion takes that slot with no
 *                             GS model read; 2 the check mode: done in full too and compared (pipes.c kh1_pipes_clutmm; the
 *                             `clutmm=` line; docs/emulation-map.md "The CLUT memo by source key")
 *       clutmmn=16            #415: clutmm's entries (1 to 64)
 *       palsrc=0              #459: a lookup that reads other entries than the last CLUT load's own (the HUD's T4 draws of
 *                             a T8 load's 256 entries, by CSA) reads the CLUT buffer (as before); 1, the default: the
 *                             source key of the load that wrote those entries names the palette slot, nothing read; 2
 *                             the check mode: read as before, the keyed slot compared (pipes.c kh1_pipes_palsrc; the
 *                             `palsrc=` line; docs/emulation-map.md "The lookups' palettes by source key")
 *       palhold=0             #459: a w_grec CLUT load binds its palette (as before); 1, the default: with another palette
 *                             bound and its own known it is not put, and the lookup after it binds what the draw reads;
 *                             2 the check mode (put, counted)
 *       srcop=0               #424: a w_ppp CLUT load is answered on the GS worker as before (memos, clutpeek /
 *                             kh1_gsmem_clut, the palette cache); 1, the default: a load with a source key and undrawn
 *                             CLUT pages puts its key (the palette the first time) and the recording queue's consumer
 *                             converts nothing, keeps the palette by key in a cache of its own and binds it; 2 the check
 *                             mode: as before, the key's palette compared (pipes.c kh1_pipes_srcop; the `srcop=` line;
 *                             docs/emulation-map.md "Step 4a")
 *       srcopn=32             #424: srcop=1's palette slots of its own (16 to 128; the worker's cache keeps the rest
 *                             of the 256).  #466: 96 until then left the worker 160, which a busy frame ran full (the
 *                             speech bubble and the HP gauge in Traverse Town's hotel not drawn)
 *       srctex=0              #432: a w_ppp texture lookup is answered on the GS worker as before (the texture cache,
 *                             GS memory); 1, the default: a lookup with a source key that the sources give whole (one
 *                             binding, or cells of bindings in the texture's PSM) puts its key and the cells, and the
 *                             recording queue's consumer resolves it in a texture cache of its own, filling a new entry
 *                             from the sources; 2 the check mode: as before, the consumer's fill and entry compared with
 *                             the worker's answer (pipes.c kh1_pipes_srctex; the `srctex=` line; docs/emulation-map.md
 *                             "Step 4b")
 *       srckeep=0             #492: srctex's key and cells are made at every lookup; 1, the default: a texture's are
 *                             remembered while its pages' stamp and the kept copies its cells lie in stand (pipes.c
 *                             kh1_pipes_srckeep; in the `srctex=` line; srctex=2 compares each with a fresh one)
 *       srctexn=32            #432: srctex=1's texture slots of its own (8 to 128; the worker's cache keeps the rest)
 *       texlend=0             #511: a texture past the worker's share of the texture budget is refused (a loose one) when
 *                             srctex=1's cache has the rest; 1, the default: kept, up to all of texcachemb= (texcache.c
 *                             kh1_texcache_lend; in the `srctex=` line)
 *       texthin=0             #517 (docs/emulation-map.md "A frame past the budget"): a texture that finds the budget held by
 *                             textures this frame draws is refused, a loose one, which shows what is uploaded over it
 *                             later in the frame, as before; 1, the default: the cache gives back the texels of
 *                             textures the GPU has instead, and a texture past srctexn= slots is answered by the
 *                             worker's cache; 2: check mode, those entries compared with GS memory and with what the GPU
 *                             was given, the textures still refused with GS memory at the frame's end (the `texthin=` line)
 *       grlook=0              2026-11-27: hrstate in w_grec's runs only with no lookup waiting (as 0.0.233); 1, the
 *                             default: also after a lookup that put nothing (the run's texture and palette unchanged)
 *       otkeep=0              2026-11-30: every renderer B bind from the model's file keyed, looked up and its palette
 *                             hashed (as before); 1, the default: the same sources bound again take the last answer
 *                             while the caches hold it and a 12-word sample is the same, the whole bind redone every
 *                             1-16 frames; 2 the check mode (pipes.c ot_bind; the `otkeep=` line)
 *       grecprof=1            2026-11-26, measuring: w_grec's parts timed (as pppprof=1's for w_ppp) and its ops'
 *                             words hashed to count the ops seen before; a `grecprof=1:` line a window (0 the default;
 *                             docs/gs-worker-ops.md "w_grec's parts")
 *       clutpeek=0            2026-12-02 (natmap T3's first part): a CLUT load and a lookup's bound-palette check
 *                             copy the kept conversion's 1 KiB as before; 1, the default: when its id names the palette
 *                             slot, the slot is the answer with no copy; 2 the check mode (pipes.c; the `clutpeek=` line)
 *       palidx=1              0.4.44 (port/palcache.c): a palette cache get searches its slots' hashes kept beside
 *                             them, not each ~1 KiB slot (a cache miss a slot); 0 the slots' scan as before; 2 the
 *                             check mode (both, compared: the `palidx=` line)
 *       raclut=0              2026-12-02 (natra step 1, docs/native-renderer-a.md): the map's texture DIRECTs through the
 *                             GS model's CLUT load as before; 1, the default: a known material's answer given with no
 *                             load; 2 the check mode (dmawalk.c; the `raclut=` line)
 *       clutcpu=0             2026-12-28 (#413, docs/gs-clut-readback.md): the texture animations' palette cross-fades
 *                             also drawn on the GPU and their pages' CLUTs read back from it (as before: the first
 *                             room with them after a start is black); 1, the default: in GS memory alone (gsregs.c
 *                             gs_kick; the `clutcpu=` line)
 *       nmat=0                2026-12-07 (natra-nmap, docs/native-renderer-a.md): the map's lookups and CLUT checks scan
 *                             the pages as before; 1, the default: a material's kept page answers while its pages' groups
 *                             are unchanged; 2 the check mode (pipes.c nmapmat.h, dmawalk.c; the `nmat=` line)
 *       natrec=0              2026-12-09 (docs/gs-worker-ops.md "The map's ops straight to the recorder"): w_nmap's
 *                             material groups write the GS model's registers and marks per draw again, as before; 1
 *                             (the default) owes them and settles them once per op, the recorder reading the shadows;
 *                             2 the check mode (dmawalk.c, gsregs_nmap.h; the `natrec=` line)
 *       sigct32=0             2026-12-11 (docs/gs-worker-ops.md "The signatures' CT32 blocks left in their source"):
 *                             a texture signature's waiting CT32 blocks stored at the frame copy (srcsig=2), as
 *                             before; 1 (the default) left waiting, the take notes them and their readers read the
 *                             source; 2 stored, the ones 1 leaves counted (gsmem.c; the `sigct32=` line)
 *       sigany=0              2026-12-11 (docs/gs-worker-ops.md "The signatures' blocks left in their source, any
 *                             PSM"): a texture signature's waiting T8 / T4 blocks stored at the frame copy, as before
 *                             (sigct32 still leaves the CT32 ones); 1 (the default) left waiting, the GPU thread
 *                             decoding them from their source; 2 stored, the ones 1 leaves counted (gsmem.c; the
 *                             `sigct32=` line)
 *       snapver=0             2026-12-11 (docs/gs-worker-ops.md "A page's version moves only with its bytes"): a
 *                             page the frame copy takes moves its version (the loose textures' stamp) though none of
 *                             its blocks changed, as before; 1 (the default) only when a block changed; 2 the check
 *                             mode (each page taken unchanged compared with GS memory; gsmem.c; the `snapver=` line)
 *       snapage=0             2026-12-11 (docs/gs-worker-ops.md "The frame copy's wanted pages by frame"): a page
 *                             any reader was handed once is wanted by every take from then on, as before; 1 (the
 *                             default) wants it for the frame it was handed in (a page a reader reached left out stays
 *                             wanted); 2 the check mode (wanted for good, the reads the frame's own set would have
 *                             left out counted; gsmem.c; the `snapage=` line)
 *       smlsrc=0              2026-12-10 (docs/gs-worker-ops.md "The small loads bound to their own copies"): the
 *                             small loads' kept copies are written again in place and the loads stored, as before; 1
 *                             (the default) gives each new bytes a buffer of their own and binds the load to it (the
 *                             PPP effects' CLUT and texture reloads), so the frame copy notes the blocks; 2 the check
 *                             mode (each own copy's hash compared when found the same and when given up; gsimage.c;
 *                             the `smlsrc=` line)
 *       srcany=0              2026-12-10 (docs/gs-worker-ops.md "Reads answered from notes in any PSM"): a loose
 *                             texture whose blocks are noted in another PSM (the field text's font: CT32 uploaded, T4
 *                             read), or not at a block's corner, is read from the frame copy, as before; 1 (the
 *                             default) answers it from the notes' bytes; the check mode is gsreadsrc=2 (gsmem.c
 *                             src_rect_any; the `srcany=` line)
 *       gsprov=1              2026-12-09 (docs/gs-worker-ops.md "Who writes the blocks still read"; profiling, 0 the
 *                             default): each GS memory block's last writer (worker op, sender, store kind) is kept, and
 *                             the GPU thread's blocks still read from the frame copy are counted by it (gsmem.c blk_pv,
 *                             vitagl.c; the `gsprov=1:` lines under the `gsreadsrc=` line)
 *       tmsmp=0               2026-12-02: the GS worker's CLUT loads and texture lookups each timed (as before); 1, the
 *                             default: 1 in 8 timed and counted x8, the counts exact (pipes.c; ~60 ms a window of
 *                             clock reads on the island)
 *       nmcensus=1            2026-12-02, measuring: the map's texture DIRECTs on the GS worker counted (repeats, a
 *                             memo's hits, the registers they write); an `nmcensus=1:` line a window (0 the default;
 *                             dmawalk.c w_nmap, docs/gs-worker-ops.md "w_nmap's census")
 *       fasthalf=0            2026-11-12: the fast fragment form all in float (as before); 1, the default: its colour
 *                             registers half4 (FP16), coordinates, alpha-test steps and divides float (shadergen.c)
 *       snapsrc=0            stage 4 part 2: the frame copy for the GPU thread stores every block still waiting in its
 *                             source first (as before 0.0.98); 1, the default: such blocks (bound this frame or the
 *                             one before) stay waiting, the copy notes their source and its readers decode them when
 *                             they reach them (gsmem.c kh1_gsmem_snap_take); 2: check mode, stored as before, each
 *                             first decoded as a reader would and compared (the watchdog's snapsrc line); 3: as 1
 *                             but the large uploads' blocks noted too (0.0.983; 1 stores those at the take, since
 *                             the GPU thread's target uploads read them every frame)
 *       kbnote=0              2026-12-01: the take copies every kept block still waiting (kblazy) into GS memory (as
 *                             before); 1, the default: the frame copy notes their kept bytes and its readers copy
 *                             them in when they reach them; 2: check mode, the bytes hashed when noted and compared
 *                             when read (the watchdog's kbnote line; docs/gs-worker-ops.md)
 *       snapblk=0             2026-12-02: the frame copy's take copies every page it takes whole (as before); 1, the
 *                             default: only the blocks whose id (upstamp's) moved since that copy got them; 2: check
 *                             mode, the blocks left compared with GS memory (the watchdog's snapblk line)
 *       ldsrc=0               stage 4 part 2: large and small uploads (gsimage.c load_kept) stored into GS memory from
 *                             their kept copy (the default 0.0.985-#327); 1, the default again since #327: with
 *                             texsrc=1 bound to the kept copy as renderer B's uploads are to theirs, ldgen's small
 *                             loads too, a copy replaced by a new buffer, not overwritten, nothing stored until read
 *                             back (docs/target-uploads.md "Image loads and CLUT loads by source")
 *       ldsmall=0             stage 4 finish: a small upload (below 64 KiB, its bytes copied into the GS worker's ring) is
 *                             compared whole with what the rectangle held (as before); 1, the default: its op names the
 *                             game's buffer and the worker's imgtrust takes an unchanged one from the same buffer by a
 *                             dense sample (compared whole one frame in imgtrust=); 2: check mode, compared anyway
 *       texmulti=0            stage 4 finish: a texture whose blocks all wait in sources but over more than one binding
 *                             is found by its blocks' signature, which stores and hashes them (as before); 1, the
 *                             default: it is keyed by its blocks' bindings and places, as a view of one binding is
 *       texbig=0              #406: texmulti's key only for textures of up to 128 blocks (as before); 1, the default:
 *                             larger ones too (PPP's 256 x 256 slot at 0x3600); 2: check mode, pipes.c compares each
 *                             texture keyed so with GS memory's decode (the `texbig=` line under the lkop lines)
 *       texkept=0             #419: only blocks still waiting in a source key a texture (as before); 1, the default: a
 *                             block stored from its source keeps that binding's identity until a store changes its
 *                             bytes, and a block never written since the reset has a constant one, so PPP's slots at
 *                             0x3600-0x3C00 are keyed after their blocks were stored; 2: check mode, each lookup keyed
 *                             so decodes the texture from GS memory and a key seen again with other texels is counted
 *                             (the `texkept=` line)
 *       smap=1                #423: the game thread keeps each GS block's binding identity at the uploads' sends
 *                             (gsimage.c), as the worker's texkept identities are, for a recorder off the worker
 *                             (#326); 0, the default: no map (the GIF path's own bound uploads, which it cannot see,
 *                             still meet PPP's slots: emulation-map.md); 2: check mode, the map mirrored into the
 *                             GS queue's order and compared with the worker's identities at each w_ppp texture
 *                             lookup (the `smap=` line)
 *       smapskip=0            #427: smap's map written by every upload (as before); 1, the default: an upload whose very
 *                             write the map still holds in every block leaves it as it is (smap=2 compares each one
 *                             left out, and every 512 uploads the whole map with one written every time)
 *       clutsrc=0             stage 4 finish: a CLUT load stores the blocks it reads that still wait in a source (as
 *                             before); 1, the default: it compares its kept entries' words with those blocks decoded
 *                             from the source, storing nothing when they are the same; 2: check mode
 *       clutnostore=0         #327: a CLUT load clutsrc keys by its blocks' sources but does not find kept reads its
 *                             entries after storing those blocks into GS memory (as before); 1, the default: from the
 *                             blocks decoded from their sources, nothing stored; 2: check mode, read both ways and
 *                             compared (kh1-host's clutnostore line)
 *       srcrect=0             #327: an upload bound to its source is a repeat (nothing bound, its pages' versions kept)
 *                             only when it is the newest binding at its base (as before); 1, the default: or its own
 *                             rectangle's newest binding (ldsrc's small loads fill several rectangles of one base in
 *                             turn: Traverse Town's event texture read back whole from the frame copy every few frames)
 *       srcback=0             #448 (docs/gs-worker-ops.md "The effects' uploads taken back"): an upload whose rectangle
 *                             another source reached since is bound anew, its source sampled, and a given-up copy's
 *                             bindings found by a walk of all, as before; 1, the default: it takes its source's
 *                             earlier binding back; 2: check mode (the `srcback=` line)
 *       srcwait=0             #448: a repeated binding's blocks stored since stay stored, read by the GPU thread from the
 *                             frame copy from then on; 1, the default: they wait in their source again and the copy
 *                             notes them (only with srcback; the `srcwait=` line)
 *       lzfmt=0               #489: a rectangle read in a pixel format the GS model has not (a draw's leftover TEX0) stores
 *                             every block waiting in a source, as before; 1, the default: none, it reaches no block; 2:
 *                             check mode, the bytes left waiting compared at each frame copy and their store (the `lzfmt=` line)
 *       ldprof=1              #448: profiling, 0 the default: w_load_gen's and w_big_drop's time by part, and why a
 *                             small load is no repeat (the `ldprof=` line; every load timed); #477: the transfer's address
 *                             table's look-ups found and not (the `ldprof=1: address table` lines)
 *       attab=0               #477: the transfer's address table holds 1 Mi pixels and is scanned, as before; 1, the default:
 *                             1.5 Mi, looked up by a hash first; 2: check mode, each entry found compared (the `attab=` line)
 *       atrows=0              #547: a rectangle the address table does not hold is addressed a pixel at a time, a division
 *                             each, and its pages and whole blocks found the same way, as before; 1, the default: each row in
 *                             runs of a block, one look a block for the rest; 2: check mode, both ways and compared (the
 *                             `atrows=` line)
 *       freeclean=0           #327: a kept copy given up (ldsrc) marks page 0 dirty so a take comes to free it (as
 *                             before; the take moves page 0's version, so textures over page 0 are read again from the
 *                             frame copy); 1, the default: the take comes by the buffers waiting (snap_same), page 0
 *                             left alone (Traverse Town's event: a T8H 256 x 256 at TBP 0 read back every frame)
 *       ldsrcsmall=0          #400: the old name of smlsrc= (above; one switch, the last line of either name wins)
 *       ldown=0               #501 (gsimage.c): a kept load copied while texsrc was off (after a failed frame copy)
 *                             stored for as long as its bytes come again, as before; 1, the default: bound to its copy
 *                             the first time they come with texsrc on (the `ldsrclarge=` line's last counts)
 *       ldsrclarge=0          #327: with ldsrc=1, the large loads stored as in 0.0.985-#327; 1, the default: bound
 *       pendsrc=0             stage 4 finish: the GPU thread's uploads into targets read every block from the frame copy
 *                             (a block it only noted decoded into it first; the large uploads' blocks stored at the take
 *                             as before); 1, the default: a whole CT32 block noted from its source goes in from the
 *                             source's rows, and the take notes the large uploads' blocks (ldsrc) too; 2: check mode
 *                             (each such block compared with its decode; the watchdog's pendsrc line)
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
 *       ldtrust=0             stage 4 finish: every large upload compared whole with its kept copy on the game thread
 *                             (as before); 1, the default: a source found the same is taken as the same again by
 *                             imgtrust's sample (same address, no GS store into it, no room change or disc read for 60
 *                             frames; compared whole one frame in imgtrust=); 2: check mode, compared whole every time
 *                             and the sample's mistakes counted (the watchdog's ldtrust line)
 *       biggen=0              large uploads matched by their generation store the pages stored to since pixel by pixel
 *                             (as before 2026-11-06); 1, the default: those copy their kept blocks in (gsmem.c, the
 *                             Dive's unchanged large uploads into the slot capture's pages)
 *       ldunder=0             #516 (docs/gs-worker-ops.md "Two images in one slot"): an unchanged upload over blocks that
 *                             only wait in another source is stored over them pixel by pixel, its blocks hashed again, as
 *                             before; 1, the default: the blocks GS memory still holds its bytes in are left as they are, their
 *                             hashes kept, only the others stored (the item menu's stored frame under the font's sheet);
 *                             2: check mode, each block left compared with the upload and its hash (the `ldunder=` line)
 *       fxnodiscard=0         2026-11-17 (on by default on the Vita since 0.0.181; docs/waterfall-fill.md): blended draws whose alpha test fails
 *                             only at alpha 0 under a blend that keeps the colour there are drawn with no discard (the
 *                             colour the same; the frame's alpha written 0 where the GS leaves it)
 *       shcopyone=0           2026-11-24 (docs/shadow-copies.md "Guard Armor fight"): with shcopy=1, a frame capturing
 *                             into more than one slot left alone (check 3, as before); 1, the default: the slot with the
 *                             most captures copied
 *       shatlas=0             2026-12-15 (docs/shadow-copies.md "The atlas"): 0, the default since 0.4.20: a chained
 *                             frame's shadows as the chain makes them (two scenes a shadow); 1: the off-screen passes
 *                             into targets of their own and every slot copy one region of an atlas in main RAM, drawn
 *                             in one scene (N + 2 scenes for N shadows).  Crashed 0.4.17-0.4.19 at 8:19 and was slower
 *       grabjoin=0            2026-12-08 (docs/shadow-copies.md "The cloak's grabs"): Stealth Sneak's cloak grabs the
 *                             3D target into the slot once per cloaked part, each ending the 3D scene (as before); 1,
 *                             the default: a grab identical to the one before it with only 3D draws between is dropped
 *                             and the 3D passes on its sides joined (every part sees the first grab); 2 counts them only
 *       grabcanvas=0          2026-12-08 (same section): under the wide view the cloak's grab takes the view's left 512
 *                             columns (as before: the boss shows the scene 83 pixels to its left); 1, the default: a
 *                             UV draw under a REGION_CLAMP sampling a wide target with no full-screen stretch reads the
 *                             canvas's columns (u + the margin), as the PS2's 512
 *       hudskip=0             2026-11-25 (docs/gs-worker-ops.md): the GIF blocks' CLUT loads (the HUD's: each quad
 *                             writes its TEX0 twice) all looked up (as before); 1, the default: pppskip's repeat memo
 *                             also while w_block runs (dmawalk.h); 2 the check mode: each repeat done in full and
 *                             compared (the `hudskip` line's counts)
 *       hudquad=0             2026-11-25 (docs/gs-worker-ops.md "The HUD's quads in one pass"): the HUD's quad loops
 *                             read qword by qword (as before); 1, the default: a loop at a time (gsregs.c
 *                             kh1_gs_packed_quad); 2 the check mode: each loop also read qword by qword and compared
 *                             (the `hudquad` line's counts)
 *       palcycle=0            0.0.227 (docs/gs-worker-ops.md "The palette cycle"): every CLUT load put (as before); 1,
 *                             the default: a load that would repeat the HUD's load-then-rebind cycle with nothing
 *                             changed is left out (pipes.c); 2 the check mode: done in full and the lookup after it
 *                             compared (the `palcycle` line's counts)
 *       hudrun=0              0.0.228 (docs/gs-worker-ops.md "The HUD's triangles in runs"): a recording op for each
 *                             of the HUD quads' triangles (as before); 1, the default: the triangles drawn in one state
 *                             one op (pppgpu's runs, dmawalk.c); 2 the check mode: each joining triangle also through
 *                             prim_state and its chunk made again (the `hudrun` line's counts)
 *       hrstate=0             0.0.230 (docs/gs-worker-ops.md "0.0.230: the GS state inside a HUD run"): a HUD
 *                             triangle whose run's GS state moved opens a new run (as before); 1, the default: it joins
 *                             the run when prim_state puts nothing and looks nothing up (pipes.c; the `hudrun's breaks`
 *                             line's counts)
 *
 * Not part of the PS2 build. */
#include "keys.h"
#include <psp2/kernel/sysmem.h>

int kh1_keys_gs(char *line, char *v) {
    if (strcmp(line, "qwake") == 0) kh1_gsq_qwake = atoi(v); /* 2026-11-14 (gsqueue.c) */
    else if (strcmp(line, "ldback") == 0) { extern int kh1_gs_ldback; kh1_gs_ldback = atoi(v); } /* 2026-11-14 (gsimage.c) */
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
    else if (strcmp(line, "otalias") == 0) kh1_texcache_kalias_on = atoi(v); /* 2026-11-23: texcache.c's key aliases */
    else if (strcmp(line, "otkeep") == 0) { extern int kh1_pipes_otkeep; kh1_pipes_otkeep = atoi(v); } /* 2026-11-30 (pipes.c) */
    else if (strcmp(line, "otsmp") == 0) kh1_pipes_otsmp = atoi(v); /* 2026-11-23: objtex's frame samples, 1024 slots (0: 64) */
    else if (strcmp(line, "snapchunk") == 0) { extern int kh1_pipes_snapchunk; kh1_pipes_snapchunk = atoi(v); } /* #182 */
    else if (strcmp(line, "snapback") == 0) { extern int kh1_pipes_snapback; kh1_pipes_snapback = atoi(v) != 0; } /* #204 */
    else if (strcmp(line, "snapoff") == 0) { extern int kh1_pipes_snapoff; kh1_pipes_snapoff = atoi(v); } /* #329 */
    else if (strcmp(line, "snapbits") == 0) { extern int kh1_pipes_snapbits; kh1_pipes_snapbits = atoi(v); } /* #513 (pipes.c) */
    else if (strcmp(line, "natgsdirect") == 0) kh1_dma_natgsdirect = atoi(v); /* #324 (dmawalk.c pm_*) */
    else if (strcmp(line, "gifrec") == 0) kh1_dma_gifrec = atoi(v); /* #325 (dmawalk.c w_grec) */
    else if (strcmp(line, "grecprof") == 0) { /* 2026-11-26 (dmawalk.c w_grec's parts) */
        extern int kh1_dma_grecprof;
        extern void (*kh1_dma_grecprof_pipes)(int in, u32 *out);
        kh1_dma_grecprof = atoi(v) != 0;
        kh1_dma_grecprof_pipes = kh1_dma_grecprof ? kh1_pipes_pppprof : 0;
    }
    else if (strcmp(line, "raclut") == 0) { extern int kh1_dma_raclut; kh1_dma_raclut = atoi(v); } /* 2026-12-02 natra */
    else if (strcmp(line, "clutcpu") == 0) { extern int kh1_gs_clutcpu; kh1_gs_clutcpu = atoi(v) != 0; } /* #413 (gsregs.c) */
    else if (strcmp(line, "nmat") == 0) { extern int kh1_pipes_nmat; kh1_pipes_nmat = atoi(v); } /* 2026-12-07 natra-nmap */
    else if (strcmp(line, "sigct32") == 0) { extern int kh1_gsmem_sigct32; kh1_gsmem_sigct32 = atoi(v); } /* 2026-12-11 */
    else if (strcmp(line, "sigany") == 0) { extern int kh1_gsmem_sigany; kh1_gsmem_sigany = atoi(v); } /* natrec-8 */
    else if (strcmp(line, "snapver") == 0) { extern int kh1_gsmem_snapver; kh1_gsmem_snapver = atoi(v); } /* 2026-12-11 */
    else if (strcmp(line, "snapage") == 0) { extern int kh1_gsmem_snapage; kh1_gsmem_snapage = atoi(v); } /* 2026-12-11 */
    else if (strcmp(line, "smlsrc") == 0) { extern int kh1_gs_smlsrc; kh1_gs_smlsrc = atoi(v); } /* 2026-12-10 */
    else if (strcmp(line, "srcany") == 0) { extern int kh1_gsmem_srcany; kh1_gsmem_srcany = atoi(v); } /* 2026-12-10 */
    else if (strcmp(line, "gsprov") == 0) { extern int kh1_gsmem_gsprov; kh1_gsmem_gsprov = atoi(v); } /* 2026-12-09 */
    else if (strcmp(line, "natrec") == 0) { extern int kh1_dma_natrec; kh1_dma_natrec = atoi(v); } /* 2026-12-09 natrec */
    else if (strcmp(line, "palidx") == 0) { kh1_palcache_idx = atoi(v); } /* 0.4.44 */
    else if (strcmp(line, "clutpeek") == 0) { extern int kh1_pipes_clutpeek; kh1_pipes_clutpeek = atoi(v); } /* 2026-12-02 */
    else if (strcmp(line, "tmsmp") == 0) { extern int kh1_pipes_tmsmp; kh1_pipes_tmsmp = atoi(v) != 0; } /* 2026-12-02 */
    else if (strcmp(line, "nmcensus") == 0) { extern int kh1_dma_nmcensus; kh1_dma_nmcensus = atoi(v) != 0; } /* 2026-12-02 */
    else if (strcmp(line, "snap2") == 0) { extern int kh1_gsmem_snap2; kh1_gsmem_snap2 = atoi(v); } /* 2026-11-14, item B: two frame copies */
    else if (strcmp(line, "fasthalf") == 0) { extern int kh1_shader_half; kh1_shader_half = atoi(v) ? 1 : 0; } /* 2026-11-12, shadergen.c */
    else if (strcmp(line, "natcull") == 0) kh1_pipes_nat_cull = (u32)atoi(v);
    else if (strcmp(line, "natjcplan") == 0) kh1_cmd_jcplan = atoi(v) != 0;
    else if (strcmp(line, "texcachemb") == 0) { /* 0.0.53: the texture cache's budget, MiB (4 bytes a texel) */
        int mb = atoi(v);
        if (mb >= 4 && mb <= 96) kh1_texcache_budget = (u32)mb << 18;
    }
    else if (strcmp(line, "natspan") == 0) kh1_pipes_nat_span = atoi(v);
    else if (strcmp(line, "natinplace") == 0) { extern int kh1_pipes_nat_inplace; kh1_pipes_nat_inplace = atoi(v); }
    else if (strcmp(line, "natwhole") == 0) { extern int kh1_pipes_nat_whole; kh1_pipes_nat_whole = atoi(v); }
    else if (strcmp(line, "clutskip") == 0) { extern int kh1_pipes_clutskip; kh1_pipes_clutskip = atoi(v); }
    else if (strcmp(line, "texskip") == 0) { extern int kh1_pipes_texskip; kh1_pipes_texskip = atoi(v); }
    else if (strcmp(line, "heapres") == 0) { /* #499 (texcache.c heap_trim, pipes.c) */
        extern u32 kh1_heap_reserve;
        int mb = atoi(v);
        if (mb >= 0 && mb <= 32) kh1_heap_reserve = (u32)mb << 20;
    }
    else if (strcmp(line, "bigmem") == 0) { extern int kh1_vita_bigmem; kh1_vita_bigmem = atoi(v); } /* #530 (main.c) */
    else if (strcmp(line, "eatmem") == 0) { extern void kh1_vita_eatmem(int); kh1_vita_eatmem(atoi(v)); } /* #530, a test (main.c) */
    else if (strcmp(line, "rtfail") == 0) { extern int kh1_vita_rtfail; kh1_vita_rtfail = atoi(v); } /* #530, a test (vitagl.c) */
    else if (strcmp(line, "heapown") == 0) { extern void kh1_vita_heapown_start(void); if (atoi(v)) kh1_vita_heapown_start(); } /* #499 */
    else if (strcmp(line, "texoom") == 0) kh1_texcache_oom = atoi(v); /* 2026-11-20 (texcache.c take) */
    else if (strcmp(line, "texrefuse") == 0) { extern int kh1_pipes_texrefuse; kh1_pipes_texrefuse = atoi(v); } /* #179 */
    else if (strcmp(line, "texver") == 0) { extern int kh1_pipes_texver; kh1_pipes_texver = atoi(v); }
    else if (strcmp(line, "hoist") == 0) kh1_cmd_hoist = atoi(v);
    else if (strcmp(line, "shcopy") == 0) kh1_cmd_shcopy = atoi(v); /* 2026-11-16: cmdbuf.h shcopy */
    else if (strcmp(line, "shcopymax") == 0) kh1_cmd_shcopy_max = atoi(v); /* 2026-12-13: cmdbuf.c SHCOPY_MAX */
    else if (strcmp(line, "shcopyone") == 0) kh1_cmd_shcopy_one = atoi(v); /* 2026-11-24: cmdbuf.h shcopy */
    else if (strcmp(line, "shchain") == 0) kh1_cmd_shchain = atoi(v); /* 2026-12-14: cmdbuf.c shchain */
    else if (strcmp(line, "shatlas") == 0) kh1_cmd_shatlas = atoi(v); /* 2026-12-15: cmdbuf.c shatlas */
    else if (strcmp(line, "grabjoin") == 0) kh1_cmd_grabjoin = atoi(v); /* 2026-12-08: cmdbuf.h grabjoin */
    else if (strcmp(line, "grabcanvas") == 0) kh1_cmd_grabcanvas = atoi(v); /* 2026-12-08: cmdbuf.h grabcanvas */
    else if (strcmp(line, "hudskip") == 0) { extern int kh1_dma_hudskip; kh1_dma_hudskip = atoi(v); } /* 2026-11-25 */
    else if (strcmp(line, "hudquad") == 0) { extern int kh1_dma_hudquad; kh1_dma_hudquad = atoi(v); } /* 2026-11-25 */
    else if (strcmp(line, "hudrun") == 0) { extern int kh1_dma_hudrun; kh1_dma_hudrun = atoi(v); } /* 0.0.228 */
    else if (strcmp(line, "hudadd") == 0) { extern int kh1_vita_hudadd; kh1_vita_hudadd = atoi(v) != 0; } /* 2026-12-12, diagnostic */
    else if (strcmp(line, "hrstate") == 0) { extern int kh1_pipes_hrstate; kh1_pipes_hrstate = atoi(v); } /* 0.0.230 */
    else if (strcmp(line, "grspan") == 0) { extern int kh1_pipes_grspan; kh1_pipes_grspan = atoi(v); } /* 2026-11-27 */
    else if (strcmp(line, "clutbound") == 0) { extern int kh1_pipes_clutbound; kh1_pipes_clutbound = atoi(v); } /* 2026-11-27 */
    else if (strcmp(line, "lkop") == 0) { extern int kh1_pipes_lkop; kh1_pipes_lkop = atoi(v); } /* #401 */
    else if (strcmp(line, "rpsrc") == 0) { extern int kh1_pipes_rpsrc; kh1_pipes_rpsrc = atoi(v); } /* #405 */
    else if (strcmp(line, "clutmm") == 0) { extern int kh1_pipes_clutmm; kh1_pipes_clutmm = atoi(v); } /* #415 */
    else if (strcmp(line, "clutmmn") == 0) { extern int kh1_pipes_clutmmn; kh1_pipes_clutmmn = atoi(v); } /* #415 */
    else if (strcmp(line, "palsrc") == 0) { extern int kh1_pipes_palsrc; kh1_pipes_palsrc = atoi(v); } /* #459 */
    else if (strcmp(line, "palhold") == 0) { extern int kh1_pipes_palhold; kh1_pipes_palhold = atoi(v); } /* #459 */
    else if (strcmp(line, "srcop") == 0) { extern int kh1_pipes_srcop; kh1_pipes_srcop = atoi(v); } /* #424 */
    else if (strcmp(line, "srcopn") == 0) { extern int kh1_pipes_srcopn; kh1_pipes_srcopn = atoi(v); } /* #424 */
    else if (strcmp(line, "srctex") == 0) { extern int kh1_pipes_srctex; kh1_pipes_srctex = atoi(v); } /* #432 */
    else if (strcmp(line, "srckeep") == 0) { extern int kh1_pipes_srckeep; kh1_pipes_srckeep = atoi(v); } /* #492 */
    else if (strcmp(line, "srctexn") == 0) { extern int kh1_pipes_srctexn; kh1_pipes_srctexn = atoi(v); } /* #432 */
    else if (strcmp(line, "texlend") == 0) kh1_texcache_lend = atoi(v) != 0; /* #511 (texcache.c) */
    else if (strcmp(line, "texthin") == 0) { extern int kh1_pipes_texthin; kh1_pipes_texthin = atoi(v); } /* #517 (pipes.c) */
    else if (strcmp(line, "grlook") == 0) { extern int kh1_pipes_grlook; kh1_pipes_grlook = atoi(v); } /* 2026-11-27 */
    else if (strcmp(line, "palcycle") == 0) { extern int kh1_pipes_palcycle; kh1_pipes_palcycle = atoi(v); } /* 0.0.227 */
    else if (strcmp(line, "natjoin") == 0) kh1_cmd_natjoin = atoi(v);
    else if (strcmp(line, "natvb") == 0) kh1_natvb = atoi(v);
    else if (strcmp(line, "natvb12") == 0) kh1_natvb12 = atoi(v); /* 0.0.42 */
    else if (strcmp(line, "natvb3") == 0) kh1_natvb3 = atoi(v);   /* 0.0.45: natdraw.h "P2 / P3 entries" */
    else if (strcmp(line, "natvbmap") == 0) kh1_natvb_map = atoi(v);
    else if (strcmp(line, "natvbahead") == 0) kh1_natvb_ahead = atoi(v); /* 2026-11-17 (#154): natdraw.c vb_ahead */
    else if (strcmp(line, "natvbhot") == 0) kh1_natvb_ahead_hot = atoi(v); /* 2026-11-17 (#154): vb_ahead's guard */
    else if (strcmp(line, "natvbjoin") == 0) kh1_cmd_natvbjoin = atoi(v);
    else if (strcmp(line, "natvboverlap") == 0) kh1_cmd_natvboverlap = atoi(v); /* 0.0.97 */
    else if (strcmp(line, "natjcext") == 0) kh1_cmd_natjcext = atoi(v);           /* 0.0.101 */
    else if (strcmp(line, "natvbixm") == 0) kh1_natvb_mirror = atoi(v); /* 0.0.54: natdraw.c vb_mirror */
    else if (strcmp(line, "natvbixc") == 0) kh1_natvb_ixc = atoi(v);    /* #505: natdraw.h kh1_natvb_ixc */
    else if (strcmp(line, "natvbixckb") == 0) kh1_natvb_ixc_kb = (u32)atoi(v);
    else if (strcmp(line, "natjc") == 0) kh1_cmd_natjc = atoi(v);                 /* 0.0.55: cmdbuf.c natjc */
    else if (strcmp(line, "natjcb") == 0) kh1_cmd_natjcb = atoi(v);               /* 0.0.63: cmdbuf.c natjcb */
    else if (strcmp(line, "natjcentries") == 0) {
        if ((strcmp(v, "4096") && strcmp(v, "8192")) ||
            !kh1_cmd_jc_capacity_set((u32)atoi(v)))
            vlog("kh1-vita: invalid or late natjcentries; use 4096 or 8192 before rendering\n");
    }
    else if (strcmp(line, "natjcsplit") == 0) {
        if ((strcmp(v, "0") && strcmp(v, "1")) || !kh1_cmd_jc_split_set((u32)atoi(v)))
            vlog("kh1-vita: invalid or late natjcsplit; use 0 or 1 before rendering\n");
    }
    else if (strcmp(line, "natjcworld") == 0) kh1_cmd_natjcworld = atoi(v); /* 2026-11-16: cmdbuf.c */
    else if (strcmp(line, "natjcahead") == 0) kh1_cmd_natjcahead = atoi(v); /* 2026-11-17: cmdbuf.c jc_ahead */
    else if (strcmp(line, "zstore") == 0) { extern int kh1_gs_zstore; kh1_gs_zstore = atoi(v); } /* 2026-11-13 (gsimage.c) */
    else if (strcmp(line, "natvbrel") == 0) kh1_cmd_natvbrel = atoi(v); /* 2026-11-08, cmdbuf.c vb_join */
    else if (strcmp(line, "natvbreb") == 0) kh1_cmd_natvbreb = atoi(v); /* 2026-11-20 (#214), cmdbuf.c vb_join */
    else if (strcmp(line, "atfsafe") == 0) { extern int kh1_cmd_atfsafe; kh1_cmd_atfsafe = atoi(v); } /* #471 */
    else if (strcmp(line, "atfree") == 0) { extern int kh1_cmd_atfree; kh1_cmd_atfree = atoi(v); } /* natra-9 */
    else if (strcmp(line, "atorder") == 0) { extern int kh1_cmd_atorder; kh1_cmd_atorder = atoi(v); } /* natra-11 */
    else if (strcmp(line, "natjcmap") == 0) { extern u32 kh1_cmd_natjcmap; kh1_cmd_natjcmap = (u32)atoi(v); } /* natra-7 */
    else if (strcmp(line, "natjcspan") == 0) { extern int kh1_cmd_natjcspan; kh1_cmd_natjcspan = atoi(v); } /* natra-6 */
    else if (strcmp(line, "natjcown") == 0) { extern int kh1_cmd_natjcown; kh1_cmd_natjcown = atoi(v); } /* natra-5 */
    else if (strcmp(line, "natjcrid") == 0) { extern int kh1_cmd_natjcrid; kh1_cmd_natjcrid = atoi(v); } /* natra-4 */
    else if (strcmp(line, "natvbjcap") == 0) { extern u32 kh1_cmd_natvbjcap; kh1_cmd_natvbjcap = (u32)strtoul(v, 0, 0); } /* natra */
    else if (strcmp(line, "natvbrebmax") == 0) { extern u32 kh1_cmd_natvbrebmax; kh1_cmd_natvbrebmax = (u32)strtoul(v, 0, 0); } /* #233 */
    else if (strcmp(line, "natvbbulk") == 0) kh1_cmd_natvbbulk = atoi(v);
    else if (strcmp(line, "natvbcheck") == 0) { extern int kh1_cmd_natvbcheck; kh1_cmd_natvbcheck = atoi(v); }
    else if (strcmp(line, "natvbhome") == 0) kh1_natvb_home = atoi(v);
    else if (strcmp(line, "recfast") == 0) kh1_cmd_fastrot = kh1_nat_once = atoi(v);
    else if (strcmp(line, "t4band") == 0) kh1_gsmem_t4band = atoi(v);
    else if (strcmp(line, "texblk") == 0) kh1_gsmem_texblk = atoi(v);
    else if (strcmp(line, "imgtrust") == 0) { /* 0.0.64: gsmem.c's uploads taken as the same by a sample */
        extern int kh1_gsmem_imgtrust;
        kh1_gsmem_imgtrust = atoi(v);
    }
    else if (strcmp(line, "biggen") == 0) kh1_gsmem_biggen = atoi(v);
    else if (strcmp(line, "natvbpld") == 0) kh1_natvb_pld = atoi(v);
    else if (strcmp(line, "primprep") == 0) kh1_pipes_primprep=atoi(v)!=0;
    else if (strcmp(line, "natbjk") == 0) kh1_cmd_natbjk = atoi(v); /* 0.0.68: cmdbuf.c natbjk */
    else if (strcmp(line, "primbulk") == 0) kh1_cmd_primbulk = atoi(v); /* 0.0.96: cmdbuf.c primbulk */
    else if (strcmp(line, "xjoin") == 0) kh1_cmd_xjoin = atoi(v); /* 2026-11-12: cmdbuf.c xjoin */
    else if (strcmp(line, "statememo") == 0) { extern int kh1_pipes_statememo; kh1_pipes_statememo = atoi(v); } /* 2026-11-14 (pipes.c r_state) */
    else if (strcmp(line, "primfirst") == 0) { extern int kh1_pipes_primfirst; kh1_pipes_primfirst = atoi(v); } /* 2026-11-14 (pipes.c prim_first) */
    else if (strcmp(line, "cmdptr") == 0) kh1_cmd_cmdptr = atoi(v); /* 2026-11-16 (cmdbuf.c st_take, docs/cmd-state-ptr.md) */
    else if (strcmp(line, "gsconv") == 0) { extern int kh1_pipes_gsconv; kh1_pipes_gsconv = atoi(v); } /* 2026-11-16 (pipes.c gsconv) */
    else if (strcmp(line, "keymemo") == 0) { extern int kh1_cmd_keymemo; kh1_cmd_keymemo = atoi(v); } /* 2026-11-14 (cmdbuf.c key_of) */
    else if (strcmp(line, "natrecskip") == 0) kh1_cmd_natrecskip = atoi(v); /* 2026-11-14 (cmdbuf.c on_event) */
    else if (strcmp(line, "fxnodiscard") == 0) { extern int kh1_drawstate_nodiscard; kh1_drawstate_nodiscard = atoi(v); } /* 2026-11-17 (drawstate.c) */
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
    else if (strcmp(line, "kbnote") == 0) kh1_gsmem_kbnote = atoi(v); /* 2026-12-01 (gsmem.c) */
    else if (strcmp(line, "snapblk") == 0) kh1_gsmem_snapblk = atoi(v); /* 2026-12-02 (gsmem.c) */
    else if (strcmp(line, "rawsrc") == 0) { extern int kh1_gsmem_rawsrc; kh1_gsmem_rawsrc = atoi(v); } /* 2026-12-14 (gsmem.c) */
    else if (strcmp(line, "clutread") == 0) { extern int kh1_gsmem_clutread; kh1_gsmem_clutread = atoi(v); } /* 2026-12-14 (gsmem.c) */
    else if (strcmp(line, "clutcont") == 0) { extern int kh1_gsmem_clutcont; kh1_gsmem_clutcont = atoi(v) != 0; } /* 2026-12-14 (gsmem.c) */
    else if (strcmp(line, "ldsrc") == 0) { extern int kh1_gs_ldsrc; kh1_gs_ldsrc = atoi(v); } /* stage 4 part 2 (gsimage.c) */
    else if (strcmp(line, "ldsmall") == 0) { extern int kh1_gs_ldsmall; kh1_gs_ldsmall = atoi(v); } /* stage 4 finish */
    else if (strcmp(line, "texmulti") == 0) { extern int kh1_gsmem_texmulti; kh1_gsmem_texmulti = atoi(v); } /* stage 4 finish */
    else if (strcmp(line, "texbig") == 0) { extern int kh1_gsmem_texbig; kh1_gsmem_texbig = atoi(v); } /* #406 */
    else if (strcmp(line, "texkept") == 0) { extern int kh1_gsmem_texkept; kh1_gsmem_texkept = atoi(v); } /* #419 */
    else if (strcmp(line, "smap") == 0) { extern int kh1_gs_smap; kh1_gs_smap = atoi(v); } /* #423 (gsimage.c) */
    else if (strcmp(line, "smapskip") == 0) { extern int kh1_gs_smapskip; kh1_gs_smapskip = atoi(v); } /* #427 (gsimage.c) */
    else if (strcmp(line, "clutsrc") == 0) { extern int kh1_gsmem_clutsrc; kh1_gsmem_clutsrc = atoi(v); } /* stage 4 finish */
    else if (strcmp(line, "ldsrcsmall") == 0) { extern int kh1_gs_smlsrc; kh1_gs_smlsrc = atoi(v); } /* #400: smlsrc's old name */
    else if (strcmp(line, "ldown") == 0) { extern int kh1_gs_ldown; kh1_gs_ldown = atoi(v); } /* #501 (gsimage.c) */
    else if (strcmp(line, "ldsrclarge") == 0) { extern int kh1_gs_ldsrc_large; kh1_gs_ldsrc_large = atoi(v); } /* #327 (gsimage.c) */
    else if (strcmp(line, "freeclean") == 0) { extern int kh1_gsmem_freeclean; kh1_gsmem_freeclean = atoi(v); } /* #327 (gsmem.c) */
    else if (strcmp(line, "srcrect") == 0) { extern int kh1_gsmem_srcrect; kh1_gsmem_srcrect = atoi(v); } /* #327 (gsmem.c) */
    else if (strcmp(line, "srcback") == 0) kh1_gsmem_srcback = atoi(v); /* #448 (gsmem.c) */
    else if (strcmp(line, "srcwait") == 0) kh1_gsmem_srcwait = atoi(v); /* #448 (gsmem.c) */
    else if (strcmp(line, "lzfmt") == 0) kh1_gsmem_lzfmt = atoi(v); /* #489 (gsmem.c) */
    else if (strcmp(line, "ldprof") == 0) { extern int kh1_gs_ldprof, kh1_gsmem_atprof; kh1_gs_ldprof = kh1_gsmem_atprof = atoi(v); } /* #448 (gsimage.c), #477 (gsmem.c) */
    else if (strcmp(line, "attab") == 0) { extern int kh1_gsmem_attab; kh1_gsmem_attab = atoi(v); } /* #477 (gsmem.c) */
    else if (strcmp(line, "atrows") == 0) { extern int kh1_gsmem_atrows; kh1_gsmem_atrows = atoi(v); } /* #547 (gsmem.c) */
    else if (strcmp(line, "ldunder") == 0) { extern int kh1_gsmem_ldunder; kh1_gsmem_ldunder = atoi(v); } /* #516 (gsmem.c) */
    else if (strcmp(line, "clutnostore") == 0) { extern int kh1_gsmem_clutnostore; kh1_gsmem_clutnostore = atoi(v); } /* #327 (gsmem.c) */
    else if (strcmp(line, "pendsrc") == 0) kh1_gsmem_pendsrc = atoi(v); /* stage 4 finish (gsmem.c, vitagl.c) */
    else if (strcmp(line, "ldgen") == 0) { extern int kh1_gs_ldgen; kh1_gs_ldgen = atoi(v); } /* stage 7 (gsimage.c) */
    else if (strcmp(line, "ldtrust") == 0) { extern int kh1_gs_ldtrust; kh1_gs_ldtrust = atoi(v); } /* stage 4 finish (gsimage.c) */
    else if (strcmp(line, "texcheck") == 0) { extern int kh1_pipes_texcheck; kh1_pipes_texcheck = atoi(v); }
    else if (strcmp(line, "recframe") == 0) kh1_pipes_rq_frame = atoi(v);
    else if (strcmp(line, "rbjoin") == 0) kh1_cmd_rbjoin = atoi(v); /* 0.0.23: cmdbuf.h */
    else return 0;
    return 1;
}

/* The watchdog's lines of these keys (#342): host/vita/main.c's watchdog calls kh1_keys_gs_log_window(PART)
 * every 2 s at the place each part had there, so the log keeps its order; a new line goes in its part */
void kh1_keys_gs_log_window(int part) {
    switch (part) {
    case 1:
        { /* #327 (gsmem.c clutnostore, gsimage.c ldsrc): the GS memory stores the CLUT loads and the uploads still make */
            extern int kh1_gsmem_clutnostore, kh1_gs_ldsrc;
            extern u32 kh1_gsmem_clutnostore_n, kh1_gsmem_clutnostore_bad, kh1_gsmem_clut_stores, kh1_gs_ld_stores,
                kh1_gs_ld_store_bytes, kh1_gs_ld_src, kh1_gsmem_src_kept_late;
            static u32 c0[7];
            vlog("kh1-vita: clutnostore=%d: %u CLUT loads read from their blocks' sources, %u blocks stored from a source by "
                 "CLUT loads, check: %u differ; ldsrc=%d: %u uploads bound to their kept copy, %u stored into GS memory (%u "
                 "KiB); %u given-up copies kept past a full list\n", kh1_gsmem_clutnostore, kh1_gsmem_clutnostore_n - c0[0],
                 kh1_gsmem_clut_stores - c0[1], kh1_gsmem_clutnostore_bad - c0[2], kh1_gs_ldsrc, kh1_gs_ld_src - c0[3],
                 kh1_gs_ld_stores - c0[4], (kh1_gs_ld_store_bytes - c0[5]) >> 10, kh1_gsmem_src_kept_late - c0[6]);
            c0[0] = kh1_gsmem_clutnostore_n;
            c0[1] = kh1_gsmem_clut_stores;
            c0[2] = kh1_gsmem_clutnostore_bad;
            c0[3] = kh1_gs_ld_src;
            c0[4] = kh1_gs_ld_stores;
            c0[5] = kh1_gs_ld_store_bytes;
            c0[6] = kh1_gsmem_src_kept_late;
        }
        { /* #327 (gsmem.c srcrect) */
            extern int kh1_gsmem_srcrect;
            extern u32 kh1_gsmem_srcrect_repeats;
            static u32 r0;
            vlog("kh1-vita: srcrect=%d: %u uploads found their rectangle's binding again (not the base's newest), nothing "
                 "bound\n", kh1_gsmem_srcrect, kh1_gsmem_srcrect_repeats - r0);
            r0 = kh1_gsmem_srcrect_repeats;
        }
        { /* #448 (gsmem.c srcback, gsimage.c ldprof) */
            extern int kh1_gs_ldprof;
            static u32 s0[6], u0[8], n0[8], w0[6];
            u32 u[8], n[8], w[6], j;
            vlog("kh1-vita: srcback=%d: %u uploads bound anew, %u the same binding again, %u taken back (%u blocks); check: "
                 "%u compared, %u differ\n", kh1_gsmem_srcback, kh1_gsmem_src_binds - s0[4], kh1_gsmem_src_repeats - s0[5],
                 kh1_gsmem_src_back[0] - s0[0], kh1_gsmem_src_back[1] - s0[1], kh1_gsmem_src_back[2] - s0[2],
                 kh1_gsmem_src_back[3] - s0[3]);
            memcpy(s0, kh1_gsmem_src_back, sizeof kh1_gsmem_src_back);
            {
                static u32 q0[4];
                vlog("kh1-vita: srcwait=%d: %u repeats with %u blocks stored since, %u put back to wait, %u differ\n",
                     kh1_gsmem_srcwait, kh1_gsmem_src_wait[0] - q0[0], kh1_gsmem_src_wait[1] - q0[1],
                     kh1_gsmem_src_wait[2] - q0[2], kh1_gsmem_src_wait[3] - q0[3]);
                memcpy(q0, kh1_gsmem_src_wait, sizeof q0);
            }
            { /* #489 (gsmem.c lzfmt) */
                static u32 q0[4];
                const u32 *q = kh1_gsmem_lzfmt_n;
                vlog("kh1-vita: lzfmt=%d: %u rectangles in a format not known while blocks waited (their lists %u long); check: %u blocks "
                     "compared, %u differ\n", kh1_gsmem_lzfmt, q[0] - q0[0], q[1] - q0[1], q[2] - q0[2], q[3] - q0[3]);
                memcpy(q0, q, sizeof q0);
            }
            { /* #477 (gsmem.c attab) */
                extern int kh1_gsmem_attab;
                extern u32 kh1_gsmem_attab_n[3];
                static u32 q0[3];
                const u32 *q = kh1_gsmem_attab_n;
                vlog("kh1-vita: attab=%d: %u entries found by their hash; check: %u compared, %u differ\n", kh1_gsmem_attab,
                     q[0] - q0[0], q[1] - q0[1], q[2] - q0[2]);
                memcpy(q0, q, sizeof q0);
            }
            { /* #547 (gsmem.c atrows) */
                extern int kh1_gsmem_atrows;
                extern u32 kh1_gsmem_atrows_n[10];
                static u32 q0[10];
                u32 q[10];
                for (j = 0; j < 10; j++) q[j] = kh1_gsmem_atrows_n[j] - q0[j];
                vlog("kh1-vita: atrows=%d: %u rectangles given a new address table (%u pixels), %u asked for whole blocks (%u "
                     "pixels walked); check: %u addresses compared, %u differ; %u rectangles' pages, %u differ; %u whole-block "
                     "answers, %u differ\n", kh1_gsmem_atrows, q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7], q[8], q[9]);
                for (j = 0; j < 10; j++) q0[j] += q[j];
            }
            s0[4] = kh1_gsmem_src_binds;
            s0[5] = kh1_gsmem_src_repeats;
            if (kh1_gs_ldprof) {
                for (j = 0; j < 8; j++) {
                    u[j] = kh1_gsmem_ldp_us[j] - u0[j];
                    n[j] = kh1_gsmem_ldp_n[j] - n0[j];
                    if (j < 6) w[j] = kh1_gsmem_ldp_why[j] - w0[j];
                }
                vlog("kh1-vita: ldprof=1: w_load_gen %u us (%u): registers %u, repeat tests %u, samples %u (%u), bound anew "
                     "%u (%u), taken back %u (%u), not bound %u (%u); w_big_drop %u (%u); no repeat: %u no binding known, "
                     "%u bound over, %u stored over, %u stored from the source, %u sample moved, %u other\n", u[7], n[7],
                     u[0], u[1], u[2], n[2], u[3], n[3], u[4], n[4], u[5], n[5], u[6], n[6], w[0], w[1], w[2], w[3], w[4],
                     w[5]);
                memcpy(u0, kh1_gsmem_ldp_us, sizeof u0);
                memcpy(n0, kh1_gsmem_ldp_n, sizeof n0);
                memcpy(w0, kh1_gsmem_ldp_why, sizeof w0);
                { /* #477 (gsmem.c kh1_gsmem_atprof): the transfer's address table */
                    extern u32 kh1_gsmem_at_n[2][8], kh1_gsmem_at_us[2][3];
                    static u32 a0[2][8], t0[2][3];
                    for (j = 0; j < 2; j++) {
                        const u32 *a = kh1_gsmem_at_n[j], *b = a0[j], *t = kh1_gsmem_at_us[j], *c = t0[j];
                        vlog("kh1-vita: ldprof=1: address table, %s: %u found (%u entries compared), %u not (%u compared, %u "
                             "pixels), started again %u no entry, %u no room, most held %u; us look-up %u, new %u, hook %u\n",
                             j ? "others" : "small loads", a[0] - b[0], a[1] - b[1], a[2] - b[2], a[3] - b[3], a[4] - b[4],
                             a[5] - b[5], a[6] - b[6], a[7], t[0] - c[0], t[1] - c[1], t[2] - c[2]);
                    }
                    memcpy(a0, kh1_gsmem_at_n, sizeof a0);
                    memcpy(t0, kh1_gsmem_at_us, sizeof t0);
                }
            }
        }
        { /* #327 (gsimage.c ldsrclarge, gsmem.c freeclean; the small loads: main.c's smlsrc= line) */
            extern int kh1_gs_ldsrc_large, kh1_gsmem_freeclean;
            extern int kh1_gs_ldown;
            extern u32 kh1_gs_ld_owned[2];
            vlog("kh1-vita: ldsrclarge=%d freeclean=%d ldown=%d: %u large and %u small copies made own so far\n",
                 kh1_gs_ldsrc_large, kh1_gsmem_freeclean, kh1_gs_ldown, kh1_gs_ld_owned[0], kh1_gs_ld_owned[1]);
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
        break;
    case 2:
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
        break;
    case 3:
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
        break;
    case 4:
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
        break;
    case 5:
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
        break;
    case 6:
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
            { /* 2026-12-03 (natra: natvbjcap, cmdbuf.c) */
                extern u32 kh1_cmd_natvbjcap, kh1_cmd_natvbjcap_n[2];
                static u32 j0[2];
                vlog("kh1-vita: natvbjcap=%u: joins refused for the draw's size: %u kept lists not materialized, %u "
                     "move-backs\n", kh1_cmd_natvbjcap, kh1_cmd_natvbjcap_n[0] - j0[0], kh1_cmd_natvbjcap_n[1] - j0[1]);
                memcpy(j0, kh1_cmd_natvbjcap_n, sizeof j0);
            }
            { /* natra-9 (atfree, cmdbuf.c; natmap.c's vertex alphas) */
                extern int kh1_cmd_atfree;
                extern u32 kh1_cmd_atfree_n[10], kh1_natmap_va_n[3];
                static u32 f0[10], v0[3];
                const u32 *f = kh1_cmd_atfree_n;
                vlog("kh1-vita: natra-9: atfree=%d: %u map draws with no discard (%u indices) of %u asked; not: vertex range "
                     "%u, texture %u, palette %u, colour scale %u, the test can fail %u; check mode %u compared, %u "
                     "differing; natmap's vertex alphas: %u batches noted, %u over another's slot, %u lookups not "
                     "known\n", kh1_cmd_atfree,
                     f[0] - f0[0], f[1] - f0[1], f[2] - f0[2], f[3] - f0[3], f[4] - f0[4], f[5] - f0[5], f[6] - f0[6],
                     f[7] - f0[7], f[8] - f0[8], f[9] - f0[9], kh1_natmap_va_n[0] - v0[0], kh1_natmap_va_n[1] - v0[1],
                     kh1_natmap_va_n[2] - v0[2]);
                memcpy(f0, kh1_cmd_atfree_n, sizeof f0);
                memcpy(v0, kh1_natmap_va_n, sizeof v0);
            }
            { /* #471 (cmdbuf.c "atfsafe"; what the GS worker sends: pipes.c atf_tex_data) */
                extern int kh1_cmd_atfsafe;
                extern u32 kh1_cmd_atfsafe_n[6], kh1_pipes_atf_n[4];
                static u32 s0[6], w0[4];
                const u32 *s = kh1_cmd_atfsafe_n, *w = kh1_pipes_atf_n;
                vlog("kh1-vita: atfsafe=%d: %u texel ranges asked, not known: %u no values of the texture's, %u no alphas of "
                     "the palette's; check %u compared, %u differing, %u with the worker a frame ahead; sent: %u textures "
                     "(%u texels, %u us), %u palettes\n", kh1_cmd_atfsafe, s[0] - s0[0], s[1] - s0[1], s[2] - s0[2],
                     s[3] - s0[3], s[4] - s0[4], s[5] - s0[5], w[0] - w0[0], w[1] - w0[1], w[2] - w0[2], w[3] - w0[3]);
                memcpy(s0, kh1_cmd_atfsafe_n, sizeof s0);
                memcpy(w0, kh1_pipes_atf_n, sizeof w0);
            }
            { /* natra-10 (atfree on the GS path, cmdbuf.c atf_gs_frame) */
                extern u32 kh1_cmd_atfree_gs[8];
                static u32 g0[8];
                const u32 *g = kh1_cmd_atfree_gs;
                vlog("kh1-vita: natra-10: atfree's GS path: %u draw commands with no discard (%u vertices) of %u asked; "
                     "not: texture %u, the test can fail %u, no record %u; check mode %u texel ranges read again, %u "
                     "differing\n", g[1] - g0[1], g[2] - g0[2], g[0] - g0[0], g[3] - g0[3], g[4] - g0[4], g[5] - g0[5],
                     g[6] - g0[6], g[7] - g0[7]);
                memcpy(g0, kh1_cmd_atfree_gs, sizeof g0);
            }
            { /* natra-11 (atorder, cmdbuf.c) */
                extern int kh1_cmd_atorder;
                extern u32 kh1_cmd_atorder_n[7];
                static u32 o0[7];
                const u32 *o = kh1_cmd_atorder_n;
                vlog("kh1-vita: natra-11: atorder=%d: %u stretches of map draws with no-discard draws moved up, %u moved "
                     "(%u map draws in them, %u with no discard); %u stretches with both kinds and none moved, %u map "
                     "draws ending a stretch, %u held back by a transfer into their slot\n", kh1_cmd_atorder,
                     o[0] - o0[0], o[1] - o0[1], o[2] - o0[2], o[3] - o0[3], o[4] - o0[4], o[5] - o0[5], o[6] - o0[6]);
                memcpy(o0, kh1_cmd_atorder_n, sizeof o0);
            }
            { /* natra-6 (natjcspan, cmdbuf.c) */
                extern int kh1_cmd_natjcspan;
                extern u32 kh1_cmd_jcspan_n[2];
                static u32 s0[2];
                vlog("kh1-vita: natra-6: natjcspan=%d: %u natjc chunks made, %u of them cut by the span or the size\n",
                     kh1_cmd_natjcspan, kh1_cmd_jcspan_n[0] - s0[0], kh1_cmd_jcspan_n[1] - s0[1]);
                memcpy(s0, kh1_cmd_jcspan_n, sizeof s0);
            }
            { /* natra-5 (natjcown, cmdbuf.c; natmapbm, natmap.c) */
                extern int kh1_cmd_natjcown, kh1_natmap_bm;
                extern u32 kh1_cmd_jcown_n[3], kh1_natmap_bm_n[4];
                static u32 o0[3], b0[4];
                vlog("kh1-vita: natra-5: natjcown=%d: %u natjc chunks, %u drawn the plain way (%u runs); natmapbm=%d: %u "
                     "cells from their kept plane tests, %u outcomes kept; check mode: %u compared, %u differ\n",
                     kh1_cmd_natjcown, kh1_cmd_jcown_n[0] - o0[0], kh1_cmd_jcown_n[1] - o0[1], kh1_cmd_jcown_n[2] - o0[2],
                     kh1_natmap_bm, kh1_natmap_bm_n[0] - b0[0], kh1_natmap_bm_n[1] - b0[1], kh1_natmap_bm_n[2] - b0[2],
                     kh1_natmap_bm_n[3] - b0[3]);
                memcpy(o0, kh1_cmd_jcown_n, sizeof o0);
                memcpy(b0, kh1_natmap_bm_n, sizeof b0);
            }
            { /* natra-4 (natjcrid, cmdbuf.c; natmap.c's run ids) */
                extern int kh1_cmd_natjcrid;
                extern u32 kh1_cmd_jcrid_n[4], kh1_natmap_rid_n[3];
                static u32 q0[4], m0[3];
                vlog("kh1-vita: natjcrid=%d: %u map runs found by their id, %u ids kept; check mode: %u compared, %u "
                     "differ; natmap's run ids: %u seen before, %u new, %u not given (table full)\n", kh1_cmd_natjcrid,
                     kh1_cmd_jcrid_n[0] - q0[0], kh1_cmd_jcrid_n[1] - q0[1], kh1_cmd_jcrid_n[2] - q0[2],
                     kh1_cmd_jcrid_n[3] - q0[3], kh1_natmap_rid_n[0] - m0[0], kh1_natmap_rid_n[1] - m0[1],
                     kh1_natmap_rid_n[2] - m0[2]);
                memcpy(q0, kh1_cmd_jcrid_n, sizeof q0);
                memcpy(m0, kh1_natmap_rid_n, sizeof m0);
            }
            rb0 = kh1_cmd_natvb_reb;
            ri0 = kh1_cmd_natvb_reb_idx;
            fb0 = kh1_cmd_natvb_far_before;
            fa0 = kh1_cmd_natvb_far_after;
            memcpy(fw0, kh1_cmd_natvb_far_why, sizeof fw0);
        }
        break;
    case 7:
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
        break;
    case 8:
        { /* 0.0.54 (natdraw.c vb_mirror): the joins' index lists read from the cached copy */
            extern u32 kh1_cmd_natvb_ixm;
            static u32 x0;
            vlog("kh1-vita: natvbixm=%d: %u index lists widened from the cached copy (%s)\n", kh1_natvb_mirror,
                 kh1_cmd_natvb_ixm - x0, kh1_natvb_ixm ? "allocated" : kh1_natvb_ixc_tab ? "its pages" : "not allocated: from GPU memory");
            x0 = kh1_cmd_natvb_ixm;
            if (kh1_natvb_ixc_tab) { /* #505 (natdraw.h kh1_natvb_ixc) */
                extern u32 kh1_cmd_natvb_ixc_gpu, kh1_cmd_natvb_ixc_chk, kh1_cmd_natvb_ixc_bad;
                static u32 g0, f0;
                vlog("kh1-vita: natvbixc=%d: %u KiB of %u hold indices, the most so far %u; no room for %u page pieces "
                     "(%u in all), %u index lists read from GPU memory; check: %u compared with the full copy, %u "
                     "differing in all\n", kh1_natvb_ixc, kh1_natvb_ixc_n[0] / (1024 / KH1_NATVB_IXP),
                     kh1_natvb_ixc_n[3] / (1024 / KH1_NATVB_IXP), kh1_natvb_ixc_n[1] / (1024 / KH1_NATVB_IXP),
                     kh1_natvb_ixc_n[2] - f0, kh1_natvb_ixc_n[2], kh1_cmd_natvb_ixc_gpu - g0, kh1_cmd_natvb_ixc_chk,
                     kh1_cmd_natvb_ixc_bad);
                g0 = kh1_cmd_natvb_ixc_gpu;
                f0 = kh1_natvb_ixc_n[2];
            }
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
        break;
    case 9:
        if (kh1_cmd_natvbcheck)
            vlog("kh1-vita: natvbcheck=1: %u indices checked so far, %u outside their run's matrices; %u bad "
                 "in joined draws as drawn; %u lit runs' matrices checked in their draws, %u differ\n",
                 kh1_cmd_natvb_checked, kh1_cmd_natvb_bad, kh1_cmd_natvb_gxmbad, kh1_cmd_natvb_mchecked,
                 kh1_cmd_natvb_mbad);
        break;
    case 10:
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
        break;
    case 11:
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
        break;
    case 12:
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
            static u32 ss0;
            vlog("kh1-vita: shcopy=%d: %u captures copied in %u frames; frames left alone by check:%s; shcopyone=%d: "
                 "%u frames capturing into more than one slot; at most %u captures into one slot in a frame (22: more than 9)\n",
                 kh1_cmd_shcopy, kh1_cmd_shcopy_n - sc0, kh1_cmd_shcopy_frames - sf0, n ? wl : " none",
                 kh1_cmd_shcopy_one, kh1_cmd_shcopy_slots - ss0, kh1_cmd_shcopy_capmax);
            kh1_cmd_shcopy_capmax = 0;
            { /* 2026-12-14 (cmdbuf.c shchain): frames whose captures went straight into their copies, and those copied the
               * old way instead (the slot read or written in the stretch) */
                static u32 hf0, ho0;
                vlog("kh1-vita: shchain=%d: %u frames chained, %u copied the old way (so far: capture pass %u, slot "
                     "sampled %u, other slot draw %u, slot transfer %u)\n", kh1_cmd_shchain,
                     kh1_cmd_shchain_frames - hf0, kh1_cmd_shchain_off - ho0, kh1_cmd_shchain_whyn[0],
                     kh1_cmd_shchain_whyn[1], kh1_cmd_shchain_whyn[2], kh1_cmd_shchain_whyn[3]);
                hf0 = kh1_cmd_shchain_frames;
                ho0 = kh1_cmd_shchain_off;
            }
            { /* 2026-12-15 (cmdbuf.c shatlas): chained frames whose copies were one atlas scene, and why the others were not */
                static u32 af0;
                vlog("kh1-vita: shatlas=%d: %u frames with the copies in one atlas scene (so far not: slot pass %u, "
                     "capture pass %u, capture draw %u, off-screen buffer %u, other reader %u, room %u, records %u)\n",
                     kh1_cmd_shatlas, kh1_cmd_shatlas_frames - af0, kh1_cmd_shatlas_whyn[0], kh1_cmd_shatlas_whyn[1],
                     kh1_cmd_shatlas_whyn[2], kh1_cmd_shatlas_whyn[3], kh1_cmd_shatlas_whyn[4], kh1_cmd_shatlas_whyn[5],
                     kh1_cmd_shatlas_whyn[6]);
                af0 = kh1_cmd_shatlas_frames;
                if (kh1_cmd_shatlas_whyn[1]) {
                    static int dumped;
                    vlog("kh1-vita: shatlas check 1 (capture pass): order %u, layout %u, draws %u, copy %u, length %u, overlap %u\n",
                         kh1_cmd_shatlas_sub[0], kh1_cmd_shatlas_sub[1], kh1_cmd_shatlas_sub[2], kh1_cmd_shatlas_sub[3],
                         kh1_cmd_shatlas_sub[4], kh1_cmd_shatlas_sub[5]);
                    if (!dumped && kh1_cmd_shatlas_dump[0]) {
                        dumped = 1;
                        vlog("kh1-vita: shatlas first refused frame: %s\n", kh1_cmd_shatlas_dump);
                    }
                }
            }
            { /* 2026-12-08 (cmdbuf.h grabjoin): the cloak's grabs seen, dropped (2: would be), frames, most in a frame */
                static u32 gs0, gn0, gf0;
                static u32 gc0;
                vlog("kh1-vita: grabjoin=%d: %u screen grabs into the slot, %u joined (%s) in %u frames, at most %u in a frame; "
                     "grabcanvas=%d: %u draws read the canvas's columns\n",
                     kh1_cmd_grabjoin, kh1_cmd_grabjoin_seen - gs0, kh1_cmd_grabjoin_n - gn0,
                     kh1_cmd_grabjoin == 1 ? "dropped" : "counted only", kh1_cmd_grabjoin_frames - gf0, kh1_cmd_grabjoin_max,
                     kh1_cmd_grabcanvas, kh1_cmd_grabcanvas_n - gc0);
                gc0 = kh1_cmd_grabcanvas_n;
                kh1_cmd_grabjoin_max = 0;
                gs0 = kh1_cmd_grabjoin_seen;
                gn0 = kh1_cmd_grabjoin_n;
                gf0 = kh1_cmd_grabjoin_frames;
            }
            sc0 = kh1_cmd_shcopy_n;
            sf0 = kh1_cmd_shcopy_frames;
            ss0 = kh1_cmd_shcopy_slots;
        }
        break;
    case 13:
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
        { /* #419 (gsmem.c texkept): lookups keyed with blocks stored from a source or never written, check mode */
            extern int kh1_gsmem_texkept;
            extern u32 kh1_gsmem_tk_n, kh1_gsmem_tk_cmp, kh1_gsmem_tk_bad;
            static u32 t0[3];
            vlog("kh1-vita: texkept=%d: %u texture lookups keyed with blocks stored from a source or never written; "
                 "check: %u compared, %u differ\n", kh1_gsmem_texkept, kh1_gsmem_tk_n - t0[0], kh1_gsmem_tk_cmp - t0[1],
                 kh1_gsmem_tk_bad - t0[2]);
            t0[0] = kh1_gsmem_tk_n;
            t0[1] = kh1_gsmem_tk_cmp;
            t0[2] = kh1_gsmem_tk_bad;
        }
        { /* #423 (gsimage.c smap): the game thread's block map, its time there, and the check mode's compare */
            extern int kh1_gs_smap, kh1_gs_smapskip;
            extern u32 kh1_gs_smap_n[8], kh1_gs_smap_thr[2], kh1_gsmem_smc[9], kh1_gsmem_smc_last[6];
            static u32 n0[8], c0[9];
            u32 j, dn[8], dc[9];
            for (j = 0; j < 8; j++) dn[j] = kh1_gs_smap_n[j] - n0[j], n0[j] = kh1_gs_smap_n[j];
            for (j = 0; j < 9; j++) dc[j] = kh1_gsmem_smc[j] - c0[j], c0[j] = kh1_gsmem_smc[j];
            vlog("kh1-vita: smap=%d: %u uploads mapped (%u bound, %u held already, %u of them not), %u blocks, %u us "
                 "on the game thread; check: %u w_ppp lookups, %u the same, %u differ (%u keyed otherwise, %u keyed by the map only), %u missed by the map, "
                 "%u keyed by neither, %u targets; blocks %u compared, %u differ; last TEX0 %08x block %u worker %u "
                 "%08x map %u %08x; smapskip=%d: %u whole maps compared, %u blocks differ; loads from %u threads, "
                 "the map written by %u\n", kh1_gs_smap, dn[0], dn[1], dn[4], dn[5], dn[2], dn[3], dc[0], dc[1], dc[2] + dc[3], dc[2], dc[3],
                 dc[4], dc[5], dc[6], dc[7], dc[8], kh1_gsmem_smc_last[0], kh1_gsmem_smc_last[1], kh1_gsmem_smc_last[2],
                 kh1_gsmem_smc_last[4], kh1_gsmem_smc_last[3], kh1_gsmem_smc_last[5], kh1_gs_smapskip, dn[6], dn[7],
                 kh1_gs_smap_thr[0], kh1_gs_smap_thr[1]);
        }
        break;
    case 14:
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
            {
                static u32 x0[5], q0[6];
                extern u32 kh1_pipes_pg_us[6];
                u32 q[6], j;
                for (j = 0; j < 6; j++) q[j] = kh1_pipes_pg_us[j] - q0[j];
                vlog("kh1-vita: palidx=%d: palette cache gets answered by the recent four %u; searches by the kept "
                     "hashes %u; slots filled %u; check mode %u compared, %u differ; the \"read, palette got\" lookups "
                     "(sampled) %u, %u of them filling, ms: CLUT read %u, bound check %u, palette cache %u, op put %u\n",
                     kh1_palcache_idx, kh1_palcache_idx_n[3] - x0[3], kh1_palcache_idx_n[0] - x0[0],
                     kh1_palcache_idx_n[4] - x0[4], kh1_palcache_idx_n[1] - x0[1], kh1_palcache_idx_n[2] - x0[2], q[4],
                     q[5], q[0] / 1000, q[1] / 1000, q[2] / 1000, q[3] / 1000);
                memcpy(x0, kh1_palcache_idx_n, sizeof x0);
                memcpy(q0, kh1_pipes_pg_us, sizeof q0);
            }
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
        break;
    case 15:
        { /* 2026-11-25 (dmawalk.h hudskip): the GIF blocks' repeated CLUT loads */
            extern int kh1_dma_hudskip;
            extern u32 kh1_dma_hudskip_n[4];
            static u32 h0[3];
            vlog("kh1-vita: hudskip=%d: %u CLUT loads and palette answers in GIF blocks repeated with no lookup; check "
                 "mode: %u done in full, %u of them not the same\n", kh1_dma_hudskip, kh1_dma_hudskip_n[0] - h0[0],
                 kh1_dma_hudskip_n[1] - h0[1], kh1_dma_hudskip_n[2] - h0[2]);
            h0[0] = kh1_dma_hudskip_n[0];
            h0[1] = kh1_dma_hudskip_n[1];
            h0[2] = kh1_dma_hudskip_n[2];
        }
        { /* 0.0.228 (dmawalk.c hudrun): the HUD quads' triangles in pppgpu's runs */
            extern int kh1_dma_hudrun;
            extern u32 kh1_dma_hr_blocks, kh1_dma_hr_loops, kh1_dma_hr_refused, kh1_dma_hr_runs, kh1_dma_hr_tris,
                kh1_dma_hr_chk[3];
            extern u32 kh1_pipes_hr_why[6];
            static u32 r0[8], w0[6];
            vlog("kh1-vita: hudrun=%d: %u HUD triangles in %u recording ops (%u blocks, %u loops; %u blocks refused a "
                 "run); check mode: %u triangles joined compared, %u put or looked up, %u not the same bytes; a run "
                 "opened by: no run %u, PRIM %u, GS state %u, lookup %u, objtex %u, full %u\n",
                 kh1_dma_hudrun, kh1_dma_hr_tris - r0[0], kh1_dma_hr_runs - r0[1], kh1_dma_hr_blocks - r0[2],
                 kh1_dma_hr_loops - r0[3], kh1_dma_hr_refused - r0[4], kh1_dma_hr_chk[0] - r0[5],
                 kh1_dma_hr_chk[1] - r0[6], kh1_dma_hr_chk[2] - r0[7], kh1_pipes_hr_why[0] - w0[0],
                 kh1_pipes_hr_why[1] - w0[1], kh1_pipes_hr_why[2] - w0[2], kh1_pipes_hr_why[3] - w0[3],
                 kh1_pipes_hr_why[4] - w0[4], kh1_pipes_hr_why[5] - w0[5]);
            memcpy(w0, kh1_pipes_hr_why, sizeof w0);
            { /* 0.0.230: which register's write moved the GS state between a run's triangles, the no-run opens in a loop
               * with the loop before's A+D, the runs closed by a HUD CLUT load's put */
                extern u32 kh1_pipes_hr_reg[0x102], kh1_pipes_hr_smp[6], kh1_pipes_hr_norun2, kh1_pipes_hr_clut_close,
                    kh1_pipes_hr_restate[2];
                extern int kh1_pipes_hrstate;
                static u32 g0[0x102], n0[4];
                char b[160];
                u32 i, k = 0;
                b[0] = 0;
                for (i = 0; i < 0x102 && k < 140; i++)
                    if (kh1_pipes_hr_reg[i] != g0[i])
                        k += (u32)snprintf(b + k, sizeof b - k, " %02x:%u", i, kh1_pipes_hr_reg[i] - g0[i]);
                vlog("kh1-vita: hudrun's breaks: GS state moved by register (hex:count)%s; the last: register %02x "
                     "%08x %08x -> %08x %08x (loop kind %u); no run in a loop with the loop before's A+D %u; runs a HUD "
                     "CLUT load closed %u; hrstate=%d: %u joined after the state moved, %u where prim_state put\n",
                     k ? b : " none", kh1_pipes_hr_smp[0], kh1_pipes_hr_smp[1], kh1_pipes_hr_smp[2],
                     kh1_pipes_hr_smp[3], kh1_pipes_hr_smp[4], kh1_pipes_hr_smp[5], kh1_pipes_hr_norun2 - n0[0],
                     kh1_pipes_hr_clut_close - n0[1], kh1_pipes_hrstate, kh1_pipes_hr_restate[0] - n0[2],
                     kh1_pipes_hr_restate[1] - n0[3]);
                memcpy(g0, kh1_pipes_hr_reg, sizeof g0);
                n0[0] = kh1_pipes_hr_norun2;
                n0[1] = kh1_pipes_hr_clut_close;
                n0[2] = kh1_pipes_hr_restate[0];
                n0[3] = kh1_pipes_hr_restate[1];
            }
            r0[0] = kh1_dma_hr_tris;
            r0[1] = kh1_dma_hr_runs;
            r0[2] = kh1_dma_hr_blocks;
            r0[3] = kh1_dma_hr_loops;
            r0[4] = kh1_dma_hr_refused;
            r0[5] = kh1_dma_hr_chk[0];
            r0[6] = kh1_dma_hr_chk[1];
            r0[7] = kh1_dma_hr_chk[2];
        }
        { /* 2026-11-25 (dmawalk.c hudquad, gsregs.c kh1_gs_packed_quad): the HUD's quad loops a loop at a time */
            extern int kh1_dma_hudquad;
            extern u32 kh1_gs_hq_loops, kh1_gs_hq_slow, kh1_gs_hq_look[2], kh1_gs_hq_same, kh1_gs_hq_chk_n, kh1_gs_hq_chk_bad;
            static u32 q0[7];
            vlog("kh1-vita: hudquad=%d: %u HUD quad loops a loop at a time (%u with their vertices one by one); texture "
                 "lookups in their hooks: %u in %u first triangles, %u in %u second; check mode: %u loops compared, %u "
                 "with differences\n", kh1_dma_hudquad, kh1_gs_hq_loops - q0[0], kh1_gs_hq_slow - q0[1],
                 kh1_gs_hq_look[0] - q0[2], (kh1_gs_hq_loops - q0[0]) - (kh1_gs_hq_same - q0[4]), kh1_gs_hq_look[1] - q0[3],
                 kh1_gs_hq_same - q0[4], kh1_gs_hq_chk_n - q0[5], kh1_gs_hq_chk_bad - q0[6]);
            q0[0] = kh1_gs_hq_loops;
            q0[1] = kh1_gs_hq_slow;
            q0[2] = kh1_gs_hq_look[0];
            q0[3] = kh1_gs_hq_look[1];
            q0[4] = kh1_gs_hq_same;
            q0[5] = kh1_gs_hq_chk_n;
            q0[6] = kh1_gs_hq_chk_bad;
        }
        { /* 0.0.227 (pipes.c palcycle): the palette cycle's loads left out */
            extern int kh1_pipes_palcycle;
            extern u32 kh1_pipes_pc_n[3], kh1_pipes_pc_miss[7];
            static u32 n0[3], m0[7];
            u32 n[3], m[7], i;
            for (i = 0; i < 3; i++) n[i] = kh1_pipes_pc_n[i] - n0[i], n0[i] = kh1_pipes_pc_n[i];
            for (i = 0; i < 7; i++) m[i] = kh1_pipes_pc_miss[i] - m0[i], m0[i] = kh1_pipes_pc_miss[i];
            vlog("kh1-vita: palcycle=%d: %u CLUT loads left out (a load-then-rebind cycle again, nothing changed); check "
                 "mode: %u done in full, %u of them not the same; missed by TEXA %u, ring %u, palette use %u, palette "
                 "frame %u, slot %u, oc_ok %u, key %u\n", kh1_pipes_palcycle, n[0], n[1], n[2], m[0], m[1], m[2], m[3],
                 m[4], m[5], m[6]);
            { /* (a sample of the HUD's rebinds: what the loaded slot and the draw's palette were) */
                extern u32 kh1_pipes_pc_smp[7];
                if (kh1_pipes_pc_smp[6]) {
                    vlog("kh1-vita: palcycle sample: a HUD draw's palette rebound: TEX0 %08x %08x, the loaded slot %u "
                         "entries, the draw's %u, pal_known %d, same colours %u\n", kh1_pipes_pc_smp[0],
                         kh1_pipes_pc_smp[1], kh1_pipes_pc_smp[2], kh1_pipes_pc_smp[3], (int)(s16)kh1_pipes_pc_smp[4],
                         kh1_pipes_pc_smp[5]);
                    kh1_pipes_pc_smp[6] = 0;
                }
            }
        }
        { /* 0.0.226 (pipes.c tl_why, rp_why): what armed the lookups in the HUD's quad loops, and why their CLUT loads were
           * not repeats; [0] a quad's first loops, [1] loops with the same A+D as the one before */
            extern u32 kh1_pipes_tl_why[3][6], kh1_pipes_hq_clut[2][15];
            static u32 w0[3][6], c0[2][15];
            u32 w[3][6], c[2][15], i, j;
            for (i = 0; i < 3; i++)
                for (j = 0; j < 6; j++) w[i][j] = kh1_pipes_tl_why[i][j] - w0[i][j], w0[i][j] = kh1_pipes_tl_why[i][j];
            for (i = 0; i < 2; i++)
                for (j = 0; j < 15; j++) c[i][j] = kh1_pipes_hq_clut[i][j] - c0[i][j], c0[i][j] = kh1_pipes_hq_clut[i][j];
            vlog("kh1-vita: hud lookups armed by (start, transfer, CLUT load, objtex, state op, frame): first loops "
                 "%u %u %u %u %u %u, repeated loops %u %u %u %u %u %u; all lookups %u %u %u %u %u %u\n", w[1][0], w[1][1],
                 w[1][2], w[1][3], w[1][4], w[1][5], w[2][0], w[2][1], w[2][2], w[2][3], w[2][4], w[2][5], w[0][0], w[0][1],
                 w[0][2], w[0][3], w[0][4], w[0][5]);
            for (i = 0; i < 2; i++)
                vlog("kh1-vita: hud CLUT loads, %s loops: %u repeats; not: no memo %u, natmap T1 %u, TEX0 %u, TEXA %u, no "
                     "bound palette %u, slot %u, palette use %u, palette frame %u, key: wst_now %u, lz_n %u, clut_ver %u, "
                     "clut_cgen %u, seq %u, marks %u\n", i ? "repeated" : "first", c[i][0], c[i][1], c[i][2], c[i][3],
                     c[i][4], c[i][5], c[i][6], c[i][7], c[i][8], c[i][9], c[i][10], c[i][11], c[i][12], c[i][13],
                     c[i][14]);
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
        { /* 2026-12-18 (palparts, 0.4.40; pipes.c kh1_pipes_pal_part): the lookups' palette part by how it was answered */
            extern u32 kh1_pipes_pal_part[6][2];
            static u32 q0[6][2];
            static const char *const pn[6] = { "map DIRECT's known", "srcop kid's", "clutpeek / palsrc", "read, bound the same",
                                               "read, palette got", "none" };
            char line[600];
            int len = snprintf(line, sizeof line, "kh1-vita: texture lookups' palette part (lookups, ms):"), i;
            for (i = 0; i < 6; i++) {
                len += snprintf(line + len, sizeof line - len, " %s %u / %u;", pn[i], kh1_pipes_pal_part[i][0] - q0[i][0],
                                (kh1_pipes_pal_part[i][1] - q0[i][1]) / 1000);
                if (len >= (int)sizeof line) len = (int)sizeof line - 1;
            }
            memcpy(q0, kh1_pipes_pal_part, sizeof q0);
            vlog("%s\n", line);
        }
        { /* 2026-12-18 (lkraw, 0.4.41; pipes.c kh1_pipes_lk_raw): lookups timed whole with two clock reads */
            extern u32 kh1_pipes_lk_raw[2][2];
            static u32 r0[2][2];
            u32 d[2][2], i, j;
            for (i = 0; i < 2; i++)
                for (j = 0; j < 2; j++) d[i][j] = kh1_pipes_lk_raw[i][j] - r0[i][j];
            memcpy(r0, kh1_pipes_lk_raw, sizeof r0);
            vlog("kh1-vita: lookups timed whole (lkraw, 1 in 8 of the untimed): map materials' %u, %u us each (x10); "
                 "the others' %u, %u us each (x10)\n", d[0][0], d[0][0] ? d[0][1] * 10 / d[0][0] : 0, d[1][0],
                 d[1][0] ? d[1][1] * 10 / d[1][0] : 0);
        }
        { /* 2026-12-18 (lkop2, 0.4.42; pipes.c kh1_pipes_lk_ops / _ans / _pal): lkraw's other lookups by op (us x8:
           * the sample is 1 in 8), by answer and by the palette's way */
            extern u32 kh1_pipes_lk_ops[16][5], kh1_pipes_lk_ans[7][2], kh1_pipes_lk_pal[7][2];
            static u32 o0[16][5], a0[7][2], p0[7][2];
            static const char *const an[7] = { "last texture", "hinted", "other stamp", "version", "hashed", "decode",
                                               "none" };
            static const char *const pn[7] = { "map DIRECT's", "srcop", "clutpeek", "read same", "read got", "none",
                                               "not looked" };
            char line[1400];
            int len = snprintf(line, sizeof line, "kh1-vita: other lookups by op (lkraw x8: op lookups ms, of them "
                               "palette got lookups ms):"), i;
            for (i = 0; i < 16 && kh1_pipes_lk_ops[i][0] && len < (int)sizeof line - 80; i++) {
                u32 n = kh1_pipes_lk_ops[i][1] - o0[i][1], u = kh1_pipes_lk_ops[i][2] - o0[i][2],
                    n4 = kh1_pipes_lk_ops[i][3] - o0[i][3], u4 = kh1_pipes_lk_ops[i][4] - o0[i][4];
                if (n) len += snprintf(line + len, sizeof line - len, " %08x %u %u, %u %u;", kh1_pipes_lk_ops[i][0], n * 8,
                                       u * 8 / 1000, n4 * 8, u4 * 8 / 1000);
            }
            memcpy(o0, kh1_pipes_lk_ops, sizeof o0);
            vlog("%s\n", line);
            len = snprintf(line, sizeof line, "kh1-vita: other lookups by answer (lkraw x8: lookups ms):");
            for (i = 0; i < 7; i++)
                len += snprintf(line + len, sizeof line - len, " %s %u %u;", an[i], (kh1_pipes_lk_ans[i][0] - a0[i][0]) * 8,
                                (kh1_pipes_lk_ans[i][1] - a0[i][1]) * 8 / 1000);
            len += snprintf(line + len, sizeof line - len, " by palette:");
            for (i = 0; i < 7; i++)
                len += snprintf(line + len, sizeof line - len, " %s %u %u;", pn[i], (kh1_pipes_lk_pal[i][0] - p0[i][0]) * 8,
                                (kh1_pipes_lk_pal[i][1] - p0[i][1]) * 8 / 1000);
            memcpy(a0, kh1_pipes_lk_ans, sizeof a0);
            memcpy(p0, kh1_pipes_lk_pal, sizeof p0);
            vlog("%s\n", line);
        }
        { /* 2026-12-18 (nmlparts, 0.4.41; pipes.c kh1_pipes_nml_*): the map materials' lookups by answer and part */
            extern u32 kh1_pipes_nml_n[8], kh1_pipes_nml_us[6], kh1_pipes_nml_gus[8];
            static u32 c0[8], u0[6], g0[8];
            u32 c[8], u[6], g[8], i;
            for (i = 0; i < 8; i++) c[i] = kh1_pipes_nml_n[i] - c0[i];
            for (i = 0; i < 8; i++) g[i] = (kh1_pipes_nml_gus[i] - g0[i]) / 1000;
            memcpy(g0, kh1_pipes_nml_gus, sizeof g0);
            for (i = 0; i < 6; i++) u[i] = (kh1_pipes_nml_us[i] - u0[i]) / 1000;
            memcpy(c0, kh1_pipes_nml_n, sizeof c0);
            memcpy(u0, kh1_pipes_nml_us, sizeof u0);
            vlog("kh1-vita: map lookups' parts: %u lookups (the last texture %u, hinted stamp hit %u, other stamp hit "
                 "%u, version %u, other hashed %u, decode %u, none %u); ms the stamp %u, the get %u, the slot's scan %u, "
                 "the flush %u, the texture op %u, the palette %u; the get's ms by answer: hinted %u, other stamp %u, "
                 "version %u, hashed %u, decode %u, none %u\n", c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7],
                 u[0], u[1], u[2], u[3], u[4], u[5], g[2], g[3], g[4], g[5], g[6], g[7]);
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
        break;
    case 16:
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
                { /* #499 (main.c's malloc): the heap's free room, its failures by the address that asked, its owners */
                    extern int _newlib_heap_size_user; /* (VPK_PROCESS_PARAMS) */
                    extern volatile u32 kh1_vita_heap_fails, kh1_vita_heap_lost;
                    extern u32 kh1_vita_heap_own[256][3], kh1_vita_heap_fail[24][4];
                    extern int kh1_vita_heapown;
                    extern u32 kh1_vita_heap_least; /* (also looked at beside each texture's and chunk's allocation) */
                    static u32 hf0;
                    u32 room = (_newlib_heap_size_user - (u32)mi.uordblks) >> 10, i, j, n;
                    char line[1000];
                    int len;
                    SceKernelFreeMemorySizeInfo fm;
                    memset(&fm, 0, sizeof fm);
                    fm.size = sizeof fm;
                    sceKernelGetFreeMemorySize(&fm);
                    if (room << 10 < kh1_vita_heap_least) kh1_vita_heap_least = room << 10;
                    len = snprintf(line, sizeof line, "kh1-vita: heap: %u KiB free of %u (%u never asked for), the least "
                                   "so far %u; the app's memory no block has taken: %d KiB (CDRAM %u, physically "
                                   "contiguous %u); %u allocations failed (%u in all)", room, _newlib_heap_size_user >> 10,
                                   (_newlib_heap_size_user - (u32)mi.arena) >> 10, kh1_vita_heap_least >> 10, fm.size_user / 1024,
                                   (u32)fm.size_cdram >> 10, (u32)fm.size_phycont >> 10, kh1_vita_heap_fails - hf0,
                                   kh1_vita_heap_fails);
                    hf0 = kh1_vita_heap_fails;
                    for (i = 0; i < 24 && kh1_vita_heap_fail[i][0] && len < (int)sizeof line - 80; i++)
                        len += snprintf(line + len, sizeof line - len, "%s %08x %u (last %u bytes, most %u)", i ? "," : ":",
                                        kh1_vita_heap_fail[i][0], kh1_vita_heap_fail[i][1], kh1_vita_heap_fail[i][2],
                                        kh1_vita_heap_fail[i][3]);
                    vlog("%s\n", line);
                    {
                        extern u32 kh1_heap_reserve, kh1_heap_trims, kh1_heap_trim_bytes, kh1_heap_short;
                        extern volatile u32 kh1_pipes_ck_early, kh1_pipes_ck_shed;
                        vlog("kh1-vita: heapres=%u: so far %u old textures given up for the reserve (%u KiB), %u times too "
                             "few were old; %u texel chunks freed early, %u textures dropped for a chunk\n",
                             kh1_heap_reserve >> 20, kh1_heap_trims, kh1_heap_trim_bytes >> 10, kh1_heap_short,
                             kh1_pipes_ck_early, kh1_pipes_ck_shed);
                    }
                    if (kh1_vita_heapown) {
                        static u8 done[256];
                        u32 all = 0;
                        for (i = 0; i < 256; i++) done[i] = 0, all += kh1_vita_heap_own[i][1];
                        len = snprintf(line, sizeof line, "kh1-vita: heap owners (KiB, blocks): %u KiB known, %u before "
                                       "heapown= was read, %u blocks not kept;", all >> 10,
                                       ((u32)mi.uordblks - all) >> 10, kh1_vita_heap_lost);
                        if (kh1_natvb_ixm) { /* (natvbixm's copy of the whole arena holds only the indices) */
                            u32 w = kh1_natvb_bytes / 4, k, any, p1 = 0, p4 = 0, a4 = 0;
                            const u32 *m = (const u32 *)(const void *)kh1_natvb_ixm;
                            for (i = 0; i < w; i += 256) {
                                for (k = 0, any = 0; k < 256; k++) any |= m[i + k];
                                p1 += any != 0;
                                a4 |= any;
                                if ((i & 1023) == 768) p4 += a4 != 0, a4 = 0;
                            }
                            vlog("kh1-vita: natvb's index copy: %u of %u KiB hold a byte not 0 (by 1 KiB pieces; by 4 KiB "
                                 "%u)\n", p1, kh1_natvb_bytes >> 10, p4 * 4);
                        }
                        for (n = 0; n < 64; n++) {
                            for (i = 0, j = 256; i < 256; i++)
                                if (!done[i] && (j == 256 || kh1_vita_heap_own[i][1] > kh1_vita_heap_own[j][1])) j = i;
                            if (j == 256 || kh1_vita_heap_own[j][1] < 32768) break;
                            done[j] = 1;
                            if (len > (int)sizeof line - 60) {
                                vlog("%s\n", line);
                                len = snprintf(line, sizeof line, "kh1-vita: heap owners, more:");
                            }
                            len += snprintf(line + len, sizeof line - len, " %08x %u %u,", kh1_vita_heap_own[j][0],
                                            kh1_vita_heap_own[j][1] >> 10, kh1_vita_heap_own[j][2]);
                        }
                        vlog("%s\n", line);
                    }
                }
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
        break;
    case 17:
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
        break;
    case 18:
        { /* 2026-11-09 (tt-perf, pipes.c kh1_pipes_op_*): the native ops by program kind */
            extern u32 kh1_pipes_op_n[4], kh1_pipes_op_us[4];
            static u32 n0[4], u0[4];
            vlog("kh1-vita: native ops on the gpu thread (1 in 8 timed): P0 / P4 %u (%u ms), renderer B %u (%u ms), P13 %u "
                 "(%u ms), other %u (%u ms)\n", kh1_pipes_op_n[0] - n0[0], (kh1_pipes_op_us[0] - u0[0]) / 1000,
                 kh1_pipes_op_n[1] - n0[1], (kh1_pipes_op_us[1] - u0[1]) / 1000, kh1_pipes_op_n[2] - n0[2],
                 (kh1_pipes_op_us[2] - u0[2]) / 1000, kh1_pipes_op_n[3] - n0[3], (kh1_pipes_op_us[3] - u0[3]) / 1000);
            memcpy(n0, kh1_pipes_op_n, sizeof n0);
            memcpy(u0, kh1_pipes_op_us, sizeof u0);
            { /* 2026-12-03 (natra): the map form's ops among "other" */
                extern u32 kh1_pipes_mfr_n, kh1_pipes_mfr_us;
                static u32 mn0, mu0;
                vlog("kh1-vita: natra: the map form's ops on the gpu thread (in \"other\" above): %u (%u ms)\n",
                     kh1_pipes_mfr_n - mn0, (kh1_pipes_mfr_us - mu0) / 1000);
                mn0 = kh1_pipes_mfr_n;
                mu0 = kh1_pipes_mfr_us;
            }
            { /* natra-3: their recording by part (pipes.c kh1_pipes_mfn_us, as the "recording's native draws" line) */
                extern volatile u32 kh1_pipes_mfn_us[7];
                static u32 f0[7];
                u32 d[7], j;
                for (j = 0; j < 7; j++) d[j] = kh1_pipes_mfn_us[j] - f0[j], f0[j] = kh1_pipes_mfn_us[j];
                vlog("kh1-vita: natra: the map form's ops by part: %u ms the matrices' fold, %u natjc's lookup (the listing in other ops), %u "
                     "the draws' joins, %u the batcher and new commands, %u the matrices into the ring, %u the rest\n", d[0] / 1000, d[1] / 1000, d[4] / 1000, d[5] / 1000, d[6] / 1000,
                     (d[2] + d[3]) / 1000);
            }
        }
        break;
    case 20:
        { /* #329 (snapoff=, gsmem.c / pipes.c): GS memory's frame copy, the pages it left out and its readers */
            extern int kh1_pipes_snapoff;
            extern u32 kh1_gsmem_snap_pages, kh1_gsmem_snap_left, kh1_gsmem_snap_skips, kh1_gsmem_snap_nwant,
                kh1_pipes_snapoff_xfers, kh1_pipes_snapoff_xwant;
            extern volatile u32 kh1_gsmem_snap_reads, kh1_gsmem_snap_stale, kh1_gsmem_frames;
            static u32 s0[8];
            u32 s1[8];
            s1[0] = kh1_gsmem_snap_pages;
            s1[1] = kh1_gsmem_snap_left;
            s1[2] = kh1_gsmem_snap_skips;
            s1[3] = kh1_gsmem_frames;
            s1[4] = kh1_gsmem_snap_reads;
            s1[5] = kh1_gsmem_snap_stale;
            s1[6] = kh1_pipes_snapoff_xwant;
            s1[7] = kh1_pipes_snapoff_xfers;
            vlog("kh1-vita: snapoff=%d: the frame copy took %u pages and left out %u; %u of %u frame ops without a take; "
                 "the copy read %u times, %u on a page left out; %u of %u uploads into targets' pages, %u pages wanted\n",
                 kh1_pipes_snapoff, s1[0] - s0[0], s1[1] - s0[1], s1[2] - s0[2], s1[3] - s0[3], s1[4] - s0[4],
                 s1[5] - s0[5], s1[6] - s0[6], s1[7] - s0[7], kh1_gsmem_snap_nwant);
            memcpy(s0, s1, sizeof s0);
            { /* #513 (pipes.c snapbits) */
                extern int kh1_pipes_snapbits;
                extern u32 kh1_pipes_snapbits_n[3];
                static u32 q0[3];
                const u32 *q = kh1_pipes_snapbits_n;
                vlog("kh1-vita: snapbits=%d: check: %u uploads' pages compared, %u differ, %u not compared (the targets' "
                     "pages were being written)\n", kh1_pipes_snapbits, q[0] - q0[0], q[1] - q0[1], q[2] - q0[2]);
                memcpy(q0, q, sizeof q0);
            }
        }
        { /* #324 (natgsdirect=, dmawalk.c pm_*): the PATH1 marks and the ops that carried them; #356: the texture
           * sends folded into the payload ops */
            extern u32 kh1_dma_ngd_fold;
            static u32 m0[4], f0;
            vlog("kh1-vita: natgsdirect=%d: %u PATH1 marks held, %u of them handed over in a payload's op, %u in a map "
                 "chain's; %u ops of marks alone; %u renderer B texture sends folded into the payload ops\n",
                 kh1_dma_natgsdirect, kh1_dma_ngd_n[0] - m0[0], kh1_dma_ngd_n[1] - m0[1], kh1_dma_ngd_n[2] - m0[2],
                 kh1_dma_ngd_n[3] - m0[3], kh1_dma_ngd_fold - f0);
            memcpy(m0, kh1_dma_ngd_n, sizeof m0);
            f0 = kh1_dma_ngd_fold;
        }
        { /* #325 (gifrec=, dmawalk.c w_grec / pipes.c's run hooks): the GS path's blocks with no IMAGE data */
            static u32 r0[5], p0[2], c0[3];
            vlog("kh1-vita: gifrec=%d: %u GIF blocks with no IMAGE data in %u ops (%u K qwords), %u left to w_block; %u "
                 "primitives in %u recording runs, %u CLUT loads repeated; check mode: %u looked at, %u put or looked up, "
                 "%u not the same bytes\n",
                 kh1_dma_gifrec, kh1_dma_grec_n[0] - r0[0], kh1_dma_grec_n[2] - r0[2], (kh1_dma_grec_n[1] - r0[1]) / 1000,
                 kh1_dma_grec_n[3] - r0[3], kh1_pipes_gr_prims - p0[0], kh1_pipes_gr_runs - p0[1],
                 kh1_dma_grec_n[4] - r0[4],
                 kh1_pipes_gr_chk[0] - c0[0], kh1_pipes_gr_chk[1] - c0[1], kh1_pipes_gr_chk[2] - c0[2]);
            memcpy(r0, kh1_dma_grec_n, sizeof r0);
            p0[0] = kh1_pipes_gr_prims;
            p0[1] = kh1_pipes_gr_runs;
            memcpy(c0, kh1_pipes_gr_chk, sizeof c0);
        }
        { /* 2026-11-30 (otkeep=, pipes.c ot_bind): renderer B's binds from a kept answer */
            extern int kh1_pipes_otkeep;
            extern u32 kh1_pipes_ok_n[6];
            static u32 k0[6];
            vlog("kh1-vita: otkeep=%d: %u objtex binds from a kept answer; %u done whole on their turn (%u of them another "
                 "answer); %u answers kept; check mode: %u compared, %u different\n", kh1_pipes_otkeep,
                 kh1_pipes_ok_n[0] - k0[0], kh1_pipes_ok_n[1] - k0[1], kh1_pipes_ok_n[2] - k0[2], kh1_pipes_ok_n[5] - k0[5],
                 kh1_pipes_ok_n[3] - k0[3], kh1_pipes_ok_n[4] - k0[4]);
            memcpy(k0, kh1_pipes_ok_n, sizeof k0);
        }
        { /* 2026-12-02 (clutpeek=, pipes.c): palettes answered by their known slot with no copy */
            extern int kh1_pipes_clutpeek, kh1_pipes_tmsmp;
            extern u32 kh1_pipes_cpk_n[4];
            static u32 p0[4];
            vlog("kh1-vita: clutpeek=%d: %u CLUT loads and %u lookups' palette checks answered by the known slot with no "
                 "copy; check mode: %u compared, %u different; tmsmp=%d\n", kh1_pipes_clutpeek,
                 kh1_pipes_cpk_n[0] - p0[0], kh1_pipes_cpk_n[1] - p0[1], kh1_pipes_cpk_n[3] - p0[3],
                 kh1_pipes_cpk_n[2] - p0[2], kh1_pipes_tmsmp);
            memcpy(p0, kh1_pipes_cpk_n, sizeof p0);
        }
        { /* #413 (clutcpu=, gsregs.c gs_kick): the texture animations' palette sprites, drawn in GS memory alone */
            extern int kh1_gs_clutcpu;
            extern u32 kh1_gs_clutcpu_n[2];
            static u32 a0[2];
            u32 a[2] = { kh1_gs_clutcpu_n[0] - a0[0], kh1_gs_clutcpu_n[1] - a0[1] };
            vlog("kh1-vita: clutcpu=%d: %u palette cross-fade sprites kept from the GPU, %u of them refused by the GS "
                 "memory model (their palettes stood still)\n", kh1_gs_clutcpu, a[0], a[1]);
            a0[0] += a[0];
            a0[1] += a[1];
        }
        { /* 2026-12-02 (natra step 1, raclut=, dmawalk.c): the map's DIRECTs with no CLUT load */
            extern int kh1_dma_raclut;
            extern u32 kh1_dma_rac_n[14];
            static u32 r0[14];
            u32 r[14], i;
            for (i = 0; i < 14; i++) r[i] = kh1_dma_rac_n[i] - r0[i];
            vlog("kh1-vita: raclut=%d: %u map DIRECTs given their material's answer, %u materials learned; the GS way: no "
                 "material %u, words %u, load held %u, TEXA %u, CLUT pages %u, slot gone %u, not learnable %u; CLUT loads "
                 "replayed %u, left out %u; check mode: %u compared, %u differ (%u by the id alone), %u with no answer\n",
                 kh1_dma_raclut, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8], r[9], r[10], r[12], r[13],
                 r[11] >> 16, r[11] & 0xFFFF);
            memcpy(r0, kh1_dma_rac_n, sizeof r0);
        }
        { /* 2026-12-07 (natra-nmap, nmat=, pipes.c nmapmat.h / dmawalk.c): the map materials' kept page answers */
            extern int kh1_pipes_nmat;
            extern u32 kh1_pipes_nm_n[8], kh1_dma_nmat_n[4];
            static u32 t0[8], c0[4];
            u32 t[8], c[4], i;
            for (i = 0; i < 8; i++) t[i] = kh1_pipes_nm_n[i] - t0[i];
            for (i = 0; i < 4; i++) c[i] = kh1_dma_nmat_n[i] - c0[i];
            vlog("kh1-vita: nmat=%d: map lookups given their material's page answer %u, answers kept %u, scanned again "
                 "(pages moved) %u, another TEX0 %u, not keepable %u; CLUT pages checked by their groups %u, in full %u; "
                 "check mode: %u + %u compared, %u + %u differ\n", kh1_pipes_nmat, t[0], t[1], t[3], t[2], t[4], c[0],
                 c[1], t[5], c[2], t[6], c[3]);
            { /* 2026-12-08 (natra-nmap2, gsregs_nmap.h): the GS model's side of the map's groups */
                extern u32 kh1_gs_nm_n[9];
                static u32 g0[9];
                u32 g[9];
                for (i = 0; i < 9; i++) g[i] = kh1_gs_nm_n[i] - g0[i];
                vlog("kh1-vita: nmat=%d (GS side): rescans with the same answer %u; TEX0_2 / CLAMP_2 set with no dispatch "
                     "%u (%u the GS way); draw records given by the material %u, found or made from its key %u, with a "
                     "key built %u; render-target scans left out %u, made %u; check mode: %u compared, %u differ\n",
                     kh1_pipes_nmat, t[7], g[0], g[1], g[2], g[3], g[8], g[4], g[5], g[6], g[7]);
                memcpy(g0, kh1_gs_nm_n, sizeof g0);
            }
            { /* 2026-12-09 (natrec, gsregs_nmap.h / dmawalk.c): the map's ops straight to the recorder, and what still
               * goes through the GS model */
                extern int kh1_dma_natrec;
                extern u32 kh1_gs_nr_n[10], kh1_dma_nr_n[4];
                static u32 n0[10], d0[4];
                u32 n[10], d[4];
                for (i = 0; i < 10; i++) n[i] = kh1_gs_nr_n[i] - n0[i];
                for (i = 0; i < 4; i++) d[i] = kh1_dma_nr_n[i] - d0[i];
                vlog("kh1-vita: natrec=%d: straight to the recorder: map groups %u, payloads %u, PATH1 marks %u (settles "
                     "%u; draws counted %u, marked %u); through the GS model: map DIRECTs %u, map payloads %u, map PATH1 "
                     "marks %u, other payloads %u; check mode: %u compared, %u differ\n", kh1_dma_natrec, n[0], n[1], n[2],
                     n[3], n[4], n[5], d[0], d[1], d[2], d[3], n[6], n[7]);
                memcpy(n0, kh1_gs_nr_n, sizeof n0);
                memcpy(d0, kh1_dma_nr_n, sizeof d0);
            }
            memcpy(t0, kh1_pipes_nm_n, sizeof t0);
            memcpy(c0, kh1_dma_nmat_n, sizeof c0);
        }
        { /* 2026-11-27 (dmawalk.c w_nmap): its records' time by kind, 1 op in 8 timed */
            extern u32 kh1_dma_nm_us[3][4];
            static u32 m0[3][4];
            u32 m[3][4], k, i;
            for (k = 0; k < 3; k++)
                for (i = 0; i < 4; i++) { m[k][i] = kh1_dma_nm_us[k][i] - m0[k][i]; m0[k][i] = kh1_dma_nm_us[k][i]; }
            vlog("kh1-vita: w_nmap's parts (1 op in 8, x8): the map's DIRECT words %u ms (%u records sampled; CLUT loads %u, "
                 "lookups %u), payloads %u ms (%u; CLUT loads %u, lookups %u), rows %u ms (%u)\n", m[0][0] / 1000, m[0][1],
                 m[0][2] / 1000, m[0][3] / 1000, m[1][0] / 1000, m[1][1], m[1][2] / 1000, m[1][3] / 1000, m[2][0] / 1000,
                 m[2][1]);
        }
        { /* 2026-12-02 (nmcensus=1, dmawalk.c w_nmap): the map's texture DIRECTs counted */
            extern int kh1_dma_nmcensus;
            extern u32 kh1_dma_nmc[7], kh1_dma_nmc_reg[0x81], kh1_dma_nmc_us[3];
            static u32 n0[7], r0[0x81], u0[3];
            if (kh1_dma_nmcensus) {
                char b[512];
                int o = 0;
                u32 i;
                for (i = 0; i < 0x81 && o < 400; i++)
                    if (kh1_dma_nmc_reg[i] != r0[i]) o += snprintf(b + o, sizeof b - o, " %02x:%u", i, kh1_dma_nmc_reg[i] - r0[i]);
                b[o] = 0;
                vlog("kh1-vita: nmcensus=1: %u map DIRECTs (%u qwords); %u repeat the one before changing nothing, %u the same "
                     "words; key seen before %u, of them the same outcome %u; %u stored a CLUT; registers:%s; %u ms the "
                     "DIRECTs, %u of it the TEX0's CLUT load, %u of that the recorder's CLUT hook\n",
                     kh1_dma_nmc[0] - n0[0], kh1_dma_nmc[6] - n0[6], kh1_dma_nmc[1] - n0[1], kh1_dma_nmc[2] - n0[2],
                     kh1_dma_nmc[3] - n0[3], kh1_dma_nmc[4] - n0[4], kh1_dma_nmc[5] - n0[5], b,
                     (kh1_dma_nmc_us[0] - u0[0]) / 1000, (kh1_dma_nmc_us[1] - u0[1]) / 1000,
                     (kh1_dma_nmc_us[2] - u0[2]) / 1000);
            }
            memcpy(n0, kh1_dma_nmc, sizeof n0);
            memcpy(r0, kh1_dma_nmc_reg, sizeof r0);
            memcpy(u0, kh1_dma_nmc_us, sizeof u0);
        }
        { /* 2026-11-27 (pipes.c kh1_pipes_clop): the CLUT loads by op, what the put ones bound, and the dead puts */
            extern u32 kh1_pipes_clop[4][8];
            static u32 c0[4][8];
            static const char *nm[4] = { "other", "w_grec", "w_ppp", "w_block" };
            char b[1024];
            int o = 0, k, i;
            for (k = 0; k < 4; k++) {
                u32 c[8];
                for (i = 0; i < 8; i++) { c[i] = kh1_pipes_clop[k][i] - c0[k][i]; c0[k][i] = kh1_pipes_clop[k][i]; }
                o += snprintf(b + o, sizeof b - (u32)o, "%s %s %u loads, %u left out, put: %u bound already, %u another "
                              "kept, %u filled, %u none; %u right after a CLUT put; %u ms", k ? ";" : "", nm[k], c[0],
                              c[1], c[2], c[3], c[4], c[5], c[6], c[7] / 1000);
                if (o >= (int)sizeof b) o = (int)sizeof b - 1;
            }
            vlog("kh1-vita: CLUT loads by op:%s\n", b);
        }
        { /* #401 (lkop=, pipes.c kh1_pipes_lk_tex / _clut): lookups and CLUT loads by op and by what answered them */
            extern int kh1_pipes_lkop;
            extern u32 kh1_pipes_lk_tex[4][16], kh1_pipes_lk_clut[4][7];
            static u32 t0[4][16], c0[4][7];
            static const char *nm[4] = { "other", "w_grec", "w_ppp", "w_block" };
            int k, i;
            for (k = 0; kh1_pipes_lkop && k < 4; k++) {
                u32 t[16], c[7];
                for (i = 0; i < 16; i++) { t[i] = kh1_pipes_lk_tex[k][i] - t0[k][i]; t0[k][i] = kh1_pipes_lk_tex[k][i]; }
                for (i = 0; i < 7; i++) { c[i] = kh1_pipes_lk_clut[k][i] - c0[k][i]; c0[k][i] = kh1_pipes_lk_clut[k][i]; }
                vlog("kh1-vita: lkop=%d %s: %u lookups: %u the last one's, cache: %u stamp, %u source key, %u source read, "
                     "%u GS contents, %u decoded from a source, %u from GS memory, %u no entry; keyed by: %u one binding, "
                     "%u a view or bindings, %u a target, %u GS memory only; palette: %u known, %u buffer read, %u put; "
                     "%u CLUT loads: %u memo, %u natra, %u by source, %u by hash, %u GS memory; %u peeked\n",
                     kh1_pipes_lkop, nm[k], t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7], t[8], t[9], t[10], t[11], t[12],
                     t[13], t[14], t[15], c[0], c[1], c[2], c[3], c[4], c[5], c[6]);
            }
        }
        { /* #405 (rpsrc=, pipes.c kh1_pipes_rs_n; lkop's memo lines, kh1_pipes_lk_rw) */
            extern int kh1_pipes_rpsrc, kh1_pipes_lkop;
            extern u32 kh1_pipes_rs_n[5], kh1_pipes_lk_rw[4][12];
            static u32 s0[5], w0[4][12];
            static const char *nm[4] = { "other", "w_grec", "w_ppp", "w_block" };
            u32 r[5], w[12];
            int k, i;
            for (i = 0; i < 5; i++) r[i] = kh1_pipes_rs_n[i] - s0[i], s0[i] = kh1_pipes_rs_n[i];
            vlog("kh1-vita: rpsrc=%d: %u CLUT loads left out by their source key that the stamps would have looked up; "
                 "check: %u both, %u the source key only (%u of them not left out in full), %u the stamps only\n",
                 kh1_pipes_rpsrc, r[0], r[1], r[2], r[4], r[3]);
            { /* #415 (clutmm=, pipes.c kh1_pipes_mm_n) */
                extern int kh1_pipes_clutmm;
                extern u32 kh1_pipes_mm_n[10];
                static u32 m0[10];
                u32 m[10];
                for (i = 0; i < 10; i++) m[i] = kh1_pipes_mm_n[i] - m0[i], m0[i] = kh1_pipes_mm_n[i];
                vlog("kh1-vita: clutmm=%d: %u CLUT loads answered by a kept slot, %u no entry, %u slot not held, %u no "
                     "source key; %u answers kept; check: %u compared, %u differ (%u ids); %u taken across a new "
                     "conversion, %u no entry with another key kept\n", kh1_pipes_clutmm, m[0], m[1], m[2], m[6], m[5],
                     m[3], m[4], m[9], m[8], m[7]);
            }
            { /* #424 (srcop=, pipes.c kh1_pipes_so_n) */
                extern const char *kh1_pipes_so_line(void);
                vlog("kh1-vita: %s\n", kh1_pipes_so_line());
            }
            { /* #459 (palsrc=, palhold=, pipes.c kh1_pipes_pk_n) */
                extern const char *kh1_pipes_pk_line(void);
                vlog("kh1-vita: %s\n", kh1_pipes_pk_line());
            }
            { /* #432 (srctex=, pipes.c kh1_pipes_st_n) */
                extern const char *kh1_pipes_st_line(void);
                vlog("kh1-vita: %s\n", kh1_pipes_st_line());
            }
            { /* #517 (texthin=, pipes.c kh1_pipes_th_n) */
                extern const char *kh1_pipes_th_line(void);
                vlog("kh1-vita: %s\n", kh1_pipes_th_line());
            }
            for (k = 1; kh1_pipes_lkop && k < 4; k++) {
                for (i = 0; i < 12; i++) w[i] = kh1_pipes_lk_rw[k][i] - w0[k][i], w0[k][i] = kh1_pipes_lk_rw[k][i];
                vlog("kh1-vita: lkop=%d %s memo: %u taken, %u off, %u none kept, %u T1, %u TEX0, %u TEXA, %u bound "
                     "moved, %u slot, %u palette use, %u palette frame, %u source key, %u stamps\n", kh1_pipes_lkop,
                     nm[k], w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9], w[10], w[11]);
            }
        }
        { /* 2026-11-27 (clutbound=, grlook=, pipes.c) */
            extern int kh1_pipes_clutbound, kh1_pipes_grlook;
            extern u32 kh1_pipes_cb_n[2], kh1_pipes_gl_n[2];
            static u32 b0[2], l0[2];
            vlog("kh1-vita: clutbound=%d: %u CLUT loads of the palette bound already not put (check mode: %u); grlook=%d: "
                 "%u w_grec primitives joined after a lookup that put nothing, %u looks that put\n", kh1_pipes_clutbound,
                 kh1_pipes_cb_n[0] - b0[0], kh1_pipes_cb_n[1] - b0[1], kh1_pipes_grlook, kh1_pipes_gl_n[0] - l0[0],
                 kh1_pipes_gl_n[1] - l0[1]);
            memcpy(b0, kh1_pipes_cb_n, sizeof b0);
            memcpy(l0, kh1_pipes_gl_n, sizeof l0);
        }
        { /* 2026-11-27 (grspan=, pipes.c): w_grec's runs kept past their op, and why its primitives opened runs */
            extern int kh1_pipes_grspan;
            extern u32 kh1_pipes_gr_why[6], kh1_pipes_gr_span[4];
            static u32 w0[6], s0[4];
            vlog("kh1-vita: grspan=%d: %u runs kept past their op, %u of them joined by the next op; hrstate in w_grec: "
                 "%u joined after the state moved, %u where prim_state put; a w_grec primitive's new run by (no run, "
                 "PRIM / n, generation, lookup, objtex, full) %u %u %u %u %u %u\n", kh1_pipes_grspan,
                 kh1_pipes_gr_span[0] - s0[0], kh1_pipes_gr_span[1] - s0[1], kh1_pipes_gr_span[2] - s0[2],
                 kh1_pipes_gr_span[3] - s0[3], kh1_pipes_gr_why[0] - w0[0], kh1_pipes_gr_why[1] - w0[1],
                 kh1_pipes_gr_why[2] - w0[2], kh1_pipes_gr_why[3] - w0[3], kh1_pipes_gr_why[4] - w0[4],
                 kh1_pipes_gr_why[5] - w0[5]);
            memcpy(w0, kh1_pipes_gr_why, sizeof w0);
            memcpy(s0, kh1_pipes_gr_span, sizeof s0);
        }
        { /* 2026-11-26 (grecprof=1, dmawalk.c w_grec): its parts, and the ops whose words came before */
            extern int kh1_dma_grecprof;
            extern u32 kh1_dma_grecprof_us[KH1_PPPPROF_N], kh1_dma_grecprof_n[6];
            static u32 u0[KH1_PPPPROF_N], n0[6];
            u32 u[KH1_PPPPROF_N], c[6], i;
            for (i = 0; i < KH1_PPPPROF_N; i++) { u[i] = (kh1_dma_grecprof_us[i] - u0[i]) / 1000; u0[i] = kh1_dma_grecprof_us[i]; }
            for (i = 0; i < 6; i++) { c[i] = kh1_dma_grecprof_n[i] - n0[i]; n0[i] = kh1_dma_grecprof_n[i]; }
            if (kh1_dma_grecprof)
                vlog("kh1-vita: grecprof=1: w_grec %u ms (%u ops, %u K qwords; %u ops seen before, %u K qwords; %u the "
                     "same sender's last): start %u, registers %u, bulk vertices %u (%u vertices), uploads %u; in the "
                     "recorder's hooks: draw state %u, conversion and put %u; of all: texture lookups %u, CLUT loads %u, "
                     "gsconv %u\n", u[KH1_PPPPROF_ALL], c[0], c[1] / 1000, c[3], c[4] / 1000, c[5],
                     u[KH1_PPPPROF_REC], u[KH1_PPPPROF_REGS], u[KH1_PPPPROF_VERTS], c[2], u[KH1_PPPPROF_IMAGE],
                     u[KH1_PPPPROF_STATE], u[KH1_PPPPROF_EMIT], u[KH1_PPPPROF_TEX], u[KH1_PPPPROF_CLUT],
                     u[KH1_PPPPROF_CONV]);
            {
                extern u32 kh1_dma_grecprof_gs[4];
                static u32 q0[4];
                u32 q[4];
                for (i = 0; i < 4; i++) { q[i] = (kh1_dma_grecprof_gs[i] - q0[i]) / 1000; q0[i] = kh1_dma_grecprof_gs[i]; }
                if (kh1_dma_grecprof)
                    vlog("kh1-vita: grecprof=1: the GS model's parts in w_grec: primitive hook %u ms, GS memory's draw "
                         "marks %u, sprite models %u, TEX0's GS memory side %u\n", q[0], q[1], q[2], q[3]);
            }
        }
        break;
    case 19:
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
        { /* #516 (gsmem.c ldunder) */
            extern int kh1_gsmem_ldunder;
            extern u32 kh1_gsmem_und_n[8];
            static u32 q0[8];
            const u32 *q = kh1_gsmem_und_n;
            vlog("kh1-vita: ldunder=%d: %u unchanged uploads over pages stored to (%u with no pixel stored), %u blocks left as "
                 "GS memory held them (%u taken back from a source with their hash), %u stored; %u uploads stored as before; "
                 "check: %u blocks compared, %u differ\n", kh1_gsmem_ldunder, q[0] - q0[0], q[1] - q0[1], q[2] - q0[2],
                 q[3] - q0[3], q[4] - q0[4], q[5] - q0[5], q[6] - q0[6], q[7] - q0[7]);
            memcpy(q0, q, sizeof q0);
        }
        break;
    case 21:
        {
            static u32 pw0, pn0; /* 2026-11-01: natref's pool, its room waited for */
            vlog("kh1-vita: gs worker%s: %u ms busy; the game waited %u ms for it (%u waits); native payloads %s, "
                 "%u ms waiting for pool room (%u waits)\n", kh1_gsq_gq ? " (gsworker=0: its ops on the gpu thread)" : kh1_gsq_inline ? " (gsworker=2: its ops on the game thread)" : "",
                 (kh1_gsq_us_busy - kh1_vita_wd0(KH1_WD_GBUSY)) / 1000,
                 (kh1_gsq_us_wait - kh1_vita_wd0(KH1_WD_GWAIT)) / 1000, kh1_gsq_waits - kh1_vita_wd0(KH1_WD_GWAITS),
                 kh1_pool_on && kh1_dma_natref ? kh1_dma_natbulk ? "by reference, counted in bulk (natref=1)"
                                                                 : "by reference (natref=1 natbulk=0)"
                                               : "copied (natref=0)",
                 (kh1_pool_us_wait - pw0) / 1000, kh1_pool_waits - pn0);
            pw0 = kh1_pool_us_wait;
            pn0 = kh1_pool_waits;
        }
        break;
    case 22:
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
        break;
    case 23:
        if (kh1_gpuq_on) /* session 142: the frame's GPU work on the third core (the commands and present above) */
            vlog("kh1-vita: gpu thread: %u ms busy; the GS worker waited %u ms for it (%u waits); %u GS memory pages "
                 "copied\n", (kh1_gpuq_us_busy - kh1_vita_wd0(KH1_WD_QBUSY)) / 1000,
                 (kh1_gpuq_us_wait - kh1_vita_wd0(KH1_WD_QWAIT)) / 1000,
                 kh1_gpuq_waits - kh1_vita_wd0(KH1_WD_QWAITS), kh1_gsmem_snap_pages - kh1_vita_wd0(KH1_WD_QPAGES));
        break;
    case 24:
        if (kh1_recq_on) /* session 146: the recording on the GPU frame's thread (the `cpu:` line's is then 0) */
            vlog("kh1-vita: recording: %u ms on the %s thread; the GS worker waited %u ms for it (%u waits)\n",
                 (kh1_recq_us_busy - kh1_vita_wd0(KH1_WD_RBUSY)) / 1000, kh1_recq_thread ? "rec" : "gpu",
                 (kh1_recq_us_wait - kh1_vita_wd0(KH1_WD_RWAIT)) / 1000, kh1_recq_waits - kh1_vita_wd0(KH1_WD_RWAITS));
        if (kh1_recq_on) { /* 2026-11-09 (item B): the GPU frame's two stages, recording and submit, a window */
            extern volatile u32 kh1_pipes_sub_us, kh1_pipes_sub_n, kh1_pipes_sub_wait_us, kh1_pipes_cp_wait_us,
                kh1_pipes_sub_copy_us;
            static u32 s0[5];
            u32 su = kh1_pipes_sub_us - s0[0], sn = kh1_pipes_sub_n - s0[1], sw = kh1_pipes_sub_wait_us - s0[2],
                cw = kh1_pipes_cp_wait_us - s0[3], sc = kh1_pipes_sub_copy_us - s0[4],
                rb = kh1_recq_us_busy - kh1_vita_wd0(KH1_WD_RBUSY);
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
        break;
    case 25:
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
            if (kh1_vita_frameparts_on()) { /* #182 (docs/gs-frame-op.md): "the rest" by part (pipes.c pr_mark) */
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
                { /* 2026-12-01: the copy check by part (gsmem.c kh1_gsmem_tf_us) */
                    extern u32 kh1_gsmem_tf_us[5], kh1_gsmem_tf_n[5];
                    static u32 tu0[5], tn0[5];
                    u32 tu[5], tn[5];
                    for (j = 0; j < 5; j++) {
                        tu[j] = kh1_gsmem_tf_us[j] - tu0[j];
                        tu0[j] += tu[j];
                        tn[j] = kh1_gsmem_tf_n[j] - tn0[j];
                        tn0[j] += tn[j];
                    }
                    vlog("kh1-vita: the copy check's parts (frameparts=1): %u ms the signatures' stores (%u blocks), "
                         "%u the waiting blocks (%u looked at), %u the take's need (in %u flushes); the take's "
                         "copy: %u ms its pages (%u copied), %u its waiting blocks (%u kept ones walked)\n",
                         tu[0] / 1000, tn[0], tu[1] / 1000, tn[1], tu[2] / 1000, tn[2], tu[3] / 1000, tn[3],
                         tu[4] / 1000, tn[4]);
                }
                rf0 = kh1_pipes_rest_frames;
                ca0 = kh1_pipes_ck_allocs;
                cc0 = kh1_pipes_ck_checked;
                cb0 = kh1_pipes_ck_bad;
            }
        }
        break;
    case 26:
        /* session 147: of the rest, the large LoadImages the game thread stores itself (gsimage.c LOAD_HERE) */
        vlog("kh1-vita: large uploads: %u ms on the game thread, %u of them (%u unchanged), %u KiB\n",
             (kh1_gs_load_us - kh1_vita_wd0(KH1_WD_LD + 0)) / 1000, kh1_gs_loads - kh1_vita_wd0(KH1_WD_LD + 1),
             kh1_gs_loads_same - kh1_vita_wd0(KH1_WD_LD + 2),
             (kh1_gs_load_bytes - kh1_vita_wd0(KH1_WD_LD + 3)) >> 10);
        break;
    }
}
