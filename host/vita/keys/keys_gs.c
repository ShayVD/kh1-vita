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
 *                             default: from a cached copy made as each entry is made (natdraw.c vb_mirror, ~16 MiB of heap)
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
 *       snapchunk=N           #182: 1 (the default) copies the texels a frame's uploads read for the GPU thread into
 *                             1 MiB chunks kept from frame to frame (host/null/pipes.c, docs/gs-frame-op.md), so a
 *                             room load's large copy no longer fails and leaves the GPU frame on the GS worker; 0 one
 *                             buffer grown to 1.5 times a frame's need, as before; 2 the chunks checked (each entry
 *                             hashed as copied and after its submit, on the frameparts=1 line)
 *       snapback=0            #204 (#195): 1, the default: after the frame's copy fails (the GPU frame on the GS
 *                             worker), the copies are tried again later, the gap doubling while tries fail; 0 given up
 *                             for good, as before #195 (docs/gs-frame-op.md "Back to the copies"; the old form,
 *                             snapchunk= plus 10, still works)
 *       fasthalf=0            2026-11-12: the fast fragment form all in float (as before); 1, the default: its colour
 *                             registers half4 (FP16), coordinates, alpha-test steps and divides float (shadergen.c)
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
 *       fxnodiscard=0         2026-11-17 (on by default on the Vita since 0.0.181; docs/waterfall-fill.md): blended draws whose alpha test fails
 *                             only at alpha 0 under a blend that keeps the colour there are drawn with no discard (the
 *                             colour the same; the frame's alpha written 0 where the GS leaves it)
 *
 * Not part of the PS2 build. */
#include "keys.h"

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
    else if (strcmp(line, "otsmp") == 0) kh1_pipes_otsmp = atoi(v); /* 2026-11-23: objtex's frame samples, 1024 slots (0: 64) */
    else if (strcmp(line, "snapchunk") == 0) { extern int kh1_pipes_snapchunk; kh1_pipes_snapchunk = atoi(v); } /* #182 */
    else if (strcmp(line, "snapback") == 0) { extern int kh1_pipes_snapback; kh1_pipes_snapback = atoi(v) != 0; } /* #204 */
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
    else if (strcmp(line, "texoom") == 0) kh1_texcache_oom = atoi(v); /* 2026-11-20 (texcache.c take) */
    else if (strcmp(line, "texrefuse") == 0) { extern int kh1_pipes_texrefuse; kh1_pipes_texrefuse = atoi(v); } /* #179 */
    else if (strcmp(line, "texver") == 0) { extern int kh1_pipes_texver; kh1_pipes_texver = atoi(v); }
    else if (strcmp(line, "hoist") == 0) kh1_cmd_hoist = atoi(v);
    else if (strcmp(line, "shcopy") == 0) kh1_cmd_shcopy = atoi(v); /* 2026-11-16: cmdbuf.h shcopy */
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
    else if (strcmp(line, "ldsrc") == 0) { extern int kh1_gs_ldsrc; kh1_gs_ldsrc = atoi(v); } /* stage 4 part 2 (gsimage.c) */
    else if (strcmp(line, "ldsmall") == 0) { extern int kh1_gs_ldsmall; kh1_gs_ldsmall = atoi(v); } /* stage 4 finish */
    else if (strcmp(line, "texmulti") == 0) { extern int kh1_gsmem_texmulti; kh1_gsmem_texmulti = atoi(v); } /* stage 4 finish */
    else if (strcmp(line, "clutsrc") == 0) { extern int kh1_gsmem_clutsrc; kh1_gsmem_clutsrc = atoi(v); } /* stage 4 finish */
    else if (strcmp(line, "pendsrc") == 0) kh1_gsmem_pendsrc = atoi(v); /* stage 4 finish (gsmem.c, vitagl.c) */
    else if (strcmp(line, "ldgen") == 0) { extern int kh1_gs_ldgen; kh1_gs_ldgen = atoi(v); } /* stage 7 (gsimage.c) */
    else if (strcmp(line, "ldtrust") == 0) { extern int kh1_gs_ldtrust; kh1_gs_ldtrust = atoi(v); } /* stage 4 finish (gsimage.c) */
    else if (strcmp(line, "texcheck") == 0) { extern int kh1_pipes_texcheck; kh1_pipes_texcheck = atoi(v); }
    else if (strcmp(line, "recframe") == 0) kh1_pipes_rq_frame = atoi(v);
    else if (strcmp(line, "rbjoin") == 0) kh1_cmd_rbjoin = atoi(v); /* 0.0.23: cmdbuf.h */
    else return 0;
    return 1;
}
