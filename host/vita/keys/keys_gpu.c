/* config.txt's keys of
 * the Vita's GPU renderer (host/vita/vitagl.c, gxm.c: uploads, pending blocks, programs, the present) and
 * the Vita threads beside it (the DMA thread, movies, the camera)
 * (#342: host/vita/main.c's config_key hands them to this table, host/vita/keys/keys.h).
 *
 *   ux0:data/kh1/config.txt   optional "key=value" lines:
 *       shacc_restart=1       session 137v: restart the shader compiler when a shader fails (off: hangs Vita3K)
 *       vgldirect=0           0.0.66: the native draws through glDrawElements, their attributes set a draw (as before);
 *                             1, the default: through the vitaGL fork's vglDrawElementsPackedKH1 (one stream, the
 *                             attributes set once, the entry's place passed with the draw)
 *       drawsplit=1           2026-11-13 (diagnostic, off by default): one packed draw in ~8 timed by phase (the port's
 *                             part, the fork's scene/fragment program, textures, vertex program, uniforms, sceGxmDraw)
 *                             and the draws counted by kind; the watchdog's `drawsplit=1` line
 *       pendskip=0            2026-11-13: a flush asked for targets with nothing pending walks the pending list (as
 *                             before); 1, the default: returns at once
 *       pendlazy=0            2026-11-13: every pending upload into a target is written at the frame's start (as
 *                             before); 1, the default from 2026-11-14: when its target is next drawn into, sampled or
 *                             read, or (#482) at the end of the first whole frame that did not use it; 2 as 1 and
 *                             checks that no block held on is written with other words than the frame-start flush would
 *                             have written (the pendskip line's counts); 3 the check with blocks held for any length, as
 *                             1 was before #482 (it must report blocks in Traverse Town: the check's own test)
 *       blitsel=0             #454 (docs/destiny-islands-profile.md): a copy between two targets first writes every
 *                             target's pending uploads (as before; in Destiny Islands' storm it waited for the slot
 *                             capture's scene); 1, the default: only its own source's and destination's; 2 as 1 with
 *                             its check (the blocks held over a blit compared when written, and every use of a target
 *                             looked at for one not written: the blitsel line's counts)
 *       blitgpu=0             #454 (docs/destiny-islands-profile.md): a copy between two targets waits for their last
 *                             scenes and is made by the CPU (as before); 1, the default: with such a scene in flight,
 *                             the two targets' pending uploads and the copy go by scenes of the GPU's, no wait; 2: every
 *                             copy so, both targets compared with the CPU's result (the blitgpu line; on Vita3K only
 *                             with disable-surface-sync: false)
 *       blitmap=0             #481: a copy the recorder names two targets for moves that many of their pixels at the
 *                             transfer's numbers, whatever its format (as #454); 1, the default: the GS blocks it reads
 *                             and writes worked out by its format first, and with none of a target's on either side no
 *                             flush, wait or copy (GS memory has it; a destination in a target is pended from there as
 *                             an upload is); 2 as 1 with its check: the blocks found again texel by texel, and the copy
 *                             in GS memory compared with its source (the blitmap line's counts)
 *       pendhi=0              #497 (docs/native-rb.md): a T8H, T4HL or T4HH upload into a target writes whole words, its
 *                             colour too (as before); 1, the default: only the alpha bits the format owns, and nothing
 *                             into the display (CT24); 2 as 1, and the pixels whose colour 0 would have changed counted
 *                             (the pendhi line; on Vita3K only with disable-surface-sync: false).  #543: the same for a
 *                             copy between such rectangles: 0 moves the targets' whole pixels (with blitmap=1)
 *       tgtpsm=0              #486 (cmdbuf.c tgt_at): the recorder names the targets of an upload, a copy or a CLUT load
 *                             as if its buffer were CT32 (as before); 1, the default: by the pages its own format puts
 *                             the rectangle in; 2 as 1 with its check: the pages found again texel by texel, and the
 *                             transfers tgtpsm=0 names otherwise counted (the tgtpsm line's counts)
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
 *       texpcache=0           0.0.96: a texture's filter and wrap modes set at every bind (as before); 1, the default:
 *                             only when they differ from the ones last set on it (vitagl.c texp)
 *       unirows=0             0.0.96: vitaGL copies a native program's whole default uniform buffer (u_m[128], 2 KiB) at
 *                             each draw after a glUniform (as before); 1, the default: only the u_m rows the draw reads
 *                             (the fork's vglVertexUniformRowsKH1)
 *       natjcmb=N             0.0.55: that memory in MiB (default 8 since 0.0.61; 4 before)
 *       vglunsafe=0           2026-11-22 (docs/vita-gpu-memory-stalls.md): a GPU allocation vitaGL cannot make fails at
 *                             once (vgl_ui.c, the fork's vglSetUnsafeAllocator; global, vitaGL's own fallbacks too);
 *                             1, the default since 2026-11-24: vitaGL's "unsafe" retries, which wait for its garbage
 *                             collector since the fork's PR #8 (four 1 s sleeps before)
 *       gpushed=0             2026-11-22 (same doc): tile copies kept until tileage after a failed GPU allocation, as
 *                             before; 1, the default: every copy no draw of the frame bound is given back at once
 *       natvbmb=N             natvb's GPU memory in MiB (default 24 since 2026-11-19, was 16; the oldest entries make room)
 *       present=0             copy each picture into a surface of its own and present it every frame (as before
 *                             2026-10-31); 1, the default: each new picture presented once, from the display target
 *       pendgpu=0             uploads into a target its last scene still uses are written by the CPU after waiting
 *                             for that scene (as before 2026-11-01); 1, the default: the GPU writes them at the start
 *                             of the target's next scene, with no wait (gxm.c put_fill / put_draw; vitagl.c since
 *                             0.0.15: a staging copy drawn into the target, pend_gpu_target)
 *       pendkeep=0            2026-11-27 (docs/gs-clut-readback.md "pendkeep"): a scene's own target's pending blocks
 *                             written by the CPU (or pendgpu's copy scene) as before; 1, the default: drawn by the GPU
 *                             as the scene's first draws from kept copies that hold them by id (no CPU write when a
 *                             copy holds the block already); 2: on, each block drawn from a copy compared first
 *       pkmemo=0              2026-11-27 (docs/gs-clut-readback.md "pkmemo"): pendkeep's flushes test and place each
 *                             block every time (as 0.0.234); 1, the default: a flush whose pending blocks and ids are the
 *                             last one's for that target, with its copies unchanged, replays the last one's quads with no
 *                             per-block work (and pendkeep's flushes skip upstamp / pendunder's tests); 2: on, each
 *                             replayed block checked against its copy first
 *       pkpart=0              #520 (docs/gs-clut-readback.md "pkpart"): one pending block uploaded in part, or not inside
 *                             the target, sends the target's whole flush to the CPU, with its wait (as before); 1, the
 *                             default: a block uploaded in part is pendkeep's too, its uploaded pixels alone, and only
 *                             what cannot go so is the CPU's; 2: 1, with every pixel of the flush compared with the CPU's
 *                             writes; 3: 2 with a fault it must report (a part drawn as a whole block)
 *       rbgpu=0               2026-11-30 (docs/gs-clut-readback.md "rbgpu"): a CLUT readback from the display target
 *                             waits for its scene and is read by the CPU (as 0.0.236); 1, the default: the GPU draws it
 *                             into a palette buffer of its own at the scene's begin, no wait; 2: on, each such palette
 *                             compared with the CPU's wait and read
 *       rbgall=0              2026-12-08 (docs/gs-clut-readback.md "Stealth Sneak"): rbgpu for the display target's
 *                             CLUTs only (as 0.0.265); 1, the default: for a readback from any target (the slot
 *                             capture's 0x3700 in Deep Jungle's Stealth Sneak fight)
 *       rbgjoin=0             #491 (docs/native-rb.md "rbgjoin"): each palette rbgpu draws in a GPU scene of its own (as
 *                             before); 1, the default: the second of two drawn one after the other goes into the first's
 *                             scene while that is still open (the rbgjoin line)
 *       rbgsrc=0              #498 (docs/gs-clut-readback.md "rbgsrc"): the target a palette is drawn from is not marked
 *                             as used by the palette's scene (as before); 1, the default: it is, so an upload into it
 *                             waits until the GPU has drawn the palette (the rbgsrc line)
 *       tintgpu=0             #526 (docs/ending-load.md "The filter on the GPU"): the script's tint filter (the ending's
 *                             room 31) stores the 3D target, greys it on the CPU and loads it back, once a picture, as
 *                             the game does; 1, the default: one draw on the 3D target (the tintgpu line)
 *       tgtedge=0             #534 (docs/ending-load.md "The fade's shifted columns"): a sprite that copies a target a pixel
 *                             a pixel with whole texels at whole pixels (the script's fade) samples on the edge between two
 *                             texels, and some columns show the one to their left (as before); 1, the default: its s half a
 *                             texel on, the texels the GS takes (the tgtedge line)
 *       widecopy=0            #546 (docs/vita-build.md "Wide screen"): with wide=1 a full-screen copy's own half texel is
 *                             stretched with the picture, so the copy to the display reads 0.16 texel too far right and
 *                             mixes ~15 % of each pixel's right neighbour in: every picture is soft (as before); 1, the
 *                             default: only the distance is stretched, a pixel shows its own texel as with wide=0 (the
 *                             widecopy line)
 *       presuse=0             #510 (docs/gs-clut-readback.md "presuse"): a CPU write into the display target does not wait
 *                             for the present that still reads it (as before); 1, the default: it does, or goes by the
 *                             GPU's copy (the presuse line)
 *       pendfast=0            uploads into targets written by the CPU a word at a time (as before 2026-11-02); 1, the
 *                             default: a whole block inside the target as 8 rows of 8 pixels (gxm.c pend_write)
 *       regmap=0              2026-11-15: an indexed texture's region windows through the shader's clamp or taps (as
 *                             before); 1, the default: REGION_CLAMP and every REGION_REPEAT axis of a P4 / P8 texture
 *                             drawn from a copy whose texels are mapped by the GS's rule, read direct with the GPU's
 *                             clamp or repeat (vitagl.c kh1_vita_regmap, sampler.h kh1_sampler_remap;
 *                             docs/first-district-gpu.md); tilemb=N: the copies' room in MiB (8)
 *       tileage=N             2026-11-16: a regtile / regmap copy no draw bound for N frames is given back to vitaGL
 *                             (default 150; 0 keeps every copy until its room is wanted, as before; docs/cdram-skips.md)
 *       texarena=N            #435 (docs/emulation-map.md "CDRAM in pieces"): the port's textures up to 256 KiB (cache
 *                             slots, the consumer's, tile copies, loose textures) in chunks of 1 MiB taken from vitaGL's
 *                             CDRAM heap as they are wanted (a buddy allocator each; an empty chunk given back), N MiB
 *                             of chunks at most (32 at most; 16 the trial value); 0, the default: in vitaGL's heap, as before
 *       texmove=N             #460 (needs texarena): the textures of a sparse chunk moved to the others and the chunk
 *                             given back, up to N KiB a frame (one texture at least; 64 the trial value); 0, the
 *                             default: left where they were made (vitagl.c ta_move)
 *       cdramprof=1           #435 (a diagnostic, 0 the default): at each room change, 300 frames into a room and at a
 *                             failed creation, CDRAM's used blocks by owner, the largest free block if each owner's
 *                             were free, the free blocks by size, and the port's creations by size and lifetime
 *                             (vitagl.c cdram_prof; `kh1-vgl: cdramprof` lines); N over 1: every N pictures too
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
 *       gsreadsrc=0           #328: the GPU thread's frame-copy readers as before (pendsrc's whole CT32 blocks from their
 *                             source, every other block read from the copy, a note decoded into it first); 1, the
 *                             default: an upload into a target's block of any noted PSM and mask, and a loose texture
 *                             whose blocks are all noted in the PSM it reads, from the notes' sources, the copy untouched;
 *                             2: check mode (each loose rectangle so read compared with the copy's; the gsreads line)
 *       hazecut=0             2026-12-15 (a test, 0 the default; cmdbuf.c hazecut, docs/native-renderer-a.md): 1 draws
 *                             every other quad of the faint blended layers (the island's horizon haze) with its alpha
 *                             doubled: half their pixels, the picture a little different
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
 *       rcam=N                1 (the default) a free camera on the right stick, left / right and up / down (host/vita/
 *                             pad.c, fieldcam.c); 2 the stick's x only, sent as R2 / L2 (the game's own turn); 0 sends
 *                             the right stick as it is (the PS2's: the command menu's cursor).  rcaminv=1 flips up /
 *                             down (1), rcaminvx=1 left / right (1 and 2); -1, the older spelling: 1 with rcaminvx=1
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
 *       datefetch=0           2026-12-29 (#563): a draw that tests DATE (the frame's alpha bit: the Gummi ship's talking heads,
 *                             the shaped wipe) marks its pixels in the stencil first, from a copy of the target made
 *                             between two scenes (~20 ms each on the Vita, four a picture in a talk); 1, the default: its
 *                             shader reads the frame's alpha itself, no copy (drawstate.h)
 *       headz=0               2026-12-29 (#563): the Gummi ship's talking heads are drawn with no depth buffer, each part over
 *                             the last whatever is in front (Goofy's glasses over his hat); 1, the default: with their
 *                             own, as on the PS2 (target.h)
 *       tgtalpha=0            2026-12-29 (#564): a target sampled with its alpha gives the byte as stored, twice the PS2's (the
 *                             talking heads too bright; the cloak's own patch, cloakalpha, then does its part); 1, the
 *                             default: read back on the PS2's scale; 2: 1 with a log line for each kind of draw
 *                             it changes (gxmrec.h)
 *       snapsize=0            2026-12-06: one snapshot for every sampled target, made again at each size change (a GPU
 *                             finish and a new render target each time); 1 (the default) keeps one per source size, up
 *                             to 4 (docs/target-snapshots.md: Sonic Blade's ~10 fps in world 5)
 *       matdedup=N            0.0.26: 1 (the default) leaves out a native draw's matrices when its program already holds
 *                             them (vitaGL then copies no uniform buffer for that draw); 0 sets them every draw
 *       unirows=N             0.0.96: 1 (the default) copies only the vertex-uniform rows a draw reads into vitaGL's
 *                             GPU buffer; 0 restores full-buffer copies after a changed uniform
 *       rtscenes=N            0.0.23: scenes (1-8, default 8) a framebuffer's render target takes in a frame before the
 *                             CPU waits for the GPU (vglSetupRenderTargetScenesNum); 1 is vitaGL's default
 *       dmacore=N             the walker's core: 3 (the default; the fourth, with CapUnlocker, and the sound then on
 *                             core 0 unless sndcore= is set) or 0-2; refused, the sends stay on the game thread
 *       rbstale=0             2026-11-23 (docs/gs-clut-readback.md): every CLUT readback waits for its scene (as
 *                             before); 1, the default: a CLUT read the same 4 times taken from its buffer with no wait,
 *                             checked after, a forced read every 8th
 *       rbdisp=1              2026-11-24 (docs/gs-clut-readback.md, a diagnostic: textures go wrong): CLUTs read from
 *                             the display target with no wait; 0, the default, waits
 *       passinfo=1            #434 (a diagnostic, 0 the default; docs/emulation-map.md "GPU time by pass"): each
 *                             window, what each pass drew: scenes, target size and whether vitaGL put its colour in
 *                             main memory, draws (by the GPU's transform, blended, frame reads, discards, sampling a
 *                             target, near full-screen), textured draws by their texture's memory (CDRAM / main), and
 *                             the screen-space draws' covered pixels a scene; with gputime=1 (keys_debug.c) the gpu
 *                             time line also names each kind's longest scene
 *
 * Not part of the PS2 build. */
#include "keys.h"

int kh1_keys_gpu(char *line, char *v) {
    if (strcmp(line, "regtile") == 0) { extern int kh1_vita_regtile; kh1_vita_regtile = atoi(v) ? 1 : 0; } /* 2026-11-12, vitagl.c */
    else if (strcmp(line, "regmap") == 0) { extern int kh1_vita_regmap; kh1_vita_regmap = atoi(v) ? 1 : 0; } /* 2026-11-15, vitagl.c */
    else if (strcmp(line, "tilemb") == 0) { extern u32 kh1_vita_tile_mb; kh1_vita_tile_mb = (u32)atoi(v); } /* 2026-11-15 */
    else if (strcmp(line, "gpushed") == 0) { extern int kh1_vita_gpushed; kh1_vita_gpushed = atoi(v); } /* 2026-11-22, vitagl.c */
    else if (strcmp(line, "texarena") == 0) { extern u32 kh1_vita_texarena; kh1_vita_texarena = (u32)atoi(v); } /* #435, vitagl.c */
    else if (strcmp(line, "texmove") == 0) { extern u32 kh1_vita_texmove; kh1_vita_texmove = (u32)atoi(v); } /* #460, vitagl.c */
    else if (strcmp(line, "cdramprof") == 0) { extern int kh1_vita_cdramprof; kh1_vita_cdramprof = atoi(v); } /* #435, vitagl.c */
    else if (strcmp(line, "tileage") == 0) { extern u32 kh1_vita_tileage; kh1_vita_tileage = (u32)atoi(v); } /* 2026-11-16, vitagl.c */
    else if (strcmp(line, "texclamp") == 0) { extern int kh1_vita_texclamp; kh1_vita_texclamp = atoi(v); } /* 2026-11-16, vitagl.c */
    else if (strcmp(line, "texswz") == 0) { extern int kh1_vita_texswz; kh1_vita_texswz = atoi(v) ? 1 : 0; } /* 2026-11-12, vitagl.c */
    else if (strcmp(line, "loosesame") == 0) { extern int kh1_vita_loosesame; kh1_vita_loosesame = atoi(v) ? 1 : 0; } /* 2026-11-12, vitagl.c loose_texture */
    else if (strcmp(line, "loosepart") == 0) { extern int kh1_vita_loosepart; kh1_vita_loosepart = atoi(v); } /* #289, vitagl.c loose_part */
    else if (strcmp(line, "loosefit") == 0) { extern int kh1_vita_loosefit; kh1_vita_loosefit = atoi(v) ? 1 : 0; } /* #289, vitagl.c */
    else if (strcmp(line, "looseage") == 0) { extern u32 kh1_vita_looseage; kh1_vita_looseage = (u32)atoi(v); } /* #289, vitagl.c loose_age */
    else if (strcmp(line, "natvbmb") == 0) kh1_vita_natvb_mb = (u32)atoi(v);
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
    else if (strcmp(line, "blitsel") == 0) { /* #454: vitagl.c, a blit's flush */
        extern int kh1_vita_blitsel;
        kh1_vita_blitsel = atoi(v);
    }
    else if (strcmp(line, "blitgpu") == 0) { /* #454: vitagl.c, a blit as a scene */
        extern int kh1_vita_blitgpu;
        kh1_vita_blitgpu = atoi(v);
    }
    else if (strcmp(line, "blitmap") == 0) { /* #481: vitagl.c, a blit's blocks by its own format */
        extern int kh1_vita_blitmap;
        kh1_vita_blitmap = atoi(v);
    }
    else if (strcmp(line, "pendhi") == 0) { /* #497: vitagl.c, an upload into a target's upper bits */
        extern int kh1_vita_pendhi;
        kh1_vita_pendhi = atoi(v);
    }
    else if (strcmp(line, "rbgjoin") == 0) { /* #491: vitagl.c rbg_make, two palettes in one scene */
        extern int kh1_vita_rbgjoin;
        kh1_vita_rbgjoin = atoi(v) != 0;
    }
    else if (strcmp(line, "rbgsrc") == 0) { /* #498: vitagl.c rbg_make, the palette's source marked as used */
        extern int kh1_vita_rbgsrc;
        kh1_vita_rbgsrc = atoi(v) != 0;
    }
    else if (strcmp(line, "tintgpu") == 0) { /* #526: cmdbuf.c, host/ovr/screentint.c, vitagl.c tint_warm */
        extern int kh1_cmd_tintgpu;
        kh1_cmd_tintgpu = atoi(v) != 0;
    }
    else if (strcmp(line, "tgtedge") == 0) { /* #534: cmdbuf.c edge_shift */
        extern int kh1_cmd_tgtedge;
        kh1_cmd_tgtedge = atoi(v) != 0;
    }
    else if (strcmp(line, "widecopy") == 0) { /* #546: dmawalk.c hud_send, the rows of host/port/fullscreen.c */
        extern int kh1_dma_widecopy;
        kh1_dma_widecopy = atoi(v) != 0;
    }
    else if (strcmp(line, "presuse") == 0) { /* #510: vitagl.c pres_wait, the present's draw waited for */
        extern int kh1_vita_presuse;
        kh1_vita_presuse = atoi(v) != 0;
    }
    else if (strcmp(line, "tgtpsm") == 0) { /* #486: cmdbuf.c, a transfer's targets by its own format's pages */
        extern int kh1_cmd_tgtpsm;
        kh1_cmd_tgtpsm = atoi(v);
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
    }
    else if (strcmp(line, "gsstorechk") == 0) { /* 2026-11-16: vitagl.c, 1 = each GS store checked by the old loop */
        extern int kh1_vita_gsstorechk;
        kh1_vita_gsstorechk = atoi(v);
    }
    else if (strcmp(line, "gsstoredma") == 0) { /* 2026-11-18 (#140): vitagl.c, 0 = the rows copied by the CPU */
        extern int kh1_vita_gsstoredma;
        kh1_vita_gsstoredma = atoi(v);
    }
    else if (strcmp(line, "gsstoresplit") == 0) { /* 2026-11-18 (#140): vitagl.c, 1 = copy / average timed apart */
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
    else if (strcmp(line, "texpcache") == 0) { /* 0.0.96: vitagl.c texp */
        extern int kh1_vita_texpcache;
        kh1_vita_texpcache = atoi(v);
    }
    else if (strcmp(line, "unirows") == 0) { /* 0.0.96: vitagl.c, the fork's vglVertexUniformRowsKH1 */
        extern int kh1_vita_unirows;
        kh1_vita_unirows = atoi(v);
    }
    else if (strcmp(line, "natjcmb") == 0) kh1_vita_natjc_mb = (u32)atoi(v);
    else if (strcmp(line, "rscale") == 0) { /* 0.0.14 */
        extern f32 kh1_render_scale;
        f32 s = (f32)atof(v);
        kh1_render_scale = s < 0.25f ? 0.25f : s > 2.0f ? 2.0f : s;
    }
    else if (strcmp(line, "present") == 0) kh1_vita_present_direct = atoi(v);
    else if (strcmp(line, "pendgpu") == 0) kh1_vita_pendgpu = atoi(v);
    else if (strcmp(line, "pendkeep") == 0) { extern int kh1_vita_pendkeep; kh1_vita_pendkeep = atoi(v); } /* 2026-11-27 (vitagl.c) */
    else if (strcmp(line, "pkmemo") == 0) { extern int kh1_vita_pkmemo; kh1_vita_pkmemo = atoi(v); } /* 2026-11-27 (vitagl.c) */
    else if (strcmp(line, "pkpart") == 0) { extern int kh1_vita_pkpart; kh1_vita_pkpart = atoi(v); } /* #520 (vitagl.c) */
    else if (strcmp(line, "rbgpu") == 0) { extern int kh1_vita_rbgpu; kh1_vita_rbgpu = atoi(v); } /* 2026-11-30 (vitagl.c) */
    else if (strcmp(line, "rbgall") == 0) { extern int kh1_vita_rbgall; kh1_vita_rbgall = atoi(v); } /* 2026-12-08 (vitagl.c) */
    else if (strcmp(line, "pendfast") == 0) kh1_vita_pendfast = atoi(v);
    else if (strcmp(line, "fastfs") == 0) { extern int kh1_vita_fastfs; kh1_vita_fastfs = atoi(v); } /* 0.0.97 (vitagl.c) */
    else if (strcmp(line, "hazecut") == 0) { extern int kh1_cmd_hazecut; kh1_cmd_hazecut = atoi(v); } /* 2026-12-15 (cmdbuf.c hazecut, a test) */
    else if (strcmp(line, "fxcheap") == 0) { extern int kh1_vita_fxcheap; kh1_vita_fxcheap = atoi(v); } /* 2026-11-17 (vitagl.c, diagnostic) */
    else if (strcmp(line, "progwarm") == 0) { extern int kh1_vita_progwarm; kh1_vita_progwarm = atoi(v); } /* #152 (vitagl.c) */
    else if (strcmp(line, "progasync") == 0) { extern int kh1_vita_progasync; kh1_vita_progasync = atoi(v); } /* #164 (vitagl.c) */
    else if (strcmp(line, "progfresh") == 0) { extern int kh1_vita_progfresh; kh1_vita_progfresh = atoi(v); } /* #164 (vitagl.c, a test) */
    else if (strcmp(line, "gsreadsrc") == 0) { extern int kh1_vita_gsreadsrc; kh1_vita_gsreadsrc = atoi(v); } /* #328, vitagl.c */
    else if (strcmp(line, "shacc_ext") == 0) kh1_vita_shacc_ext = atoi(v);
    else if (strcmp(line, "shacc_restart") == 0) kh1_vita_shacc_restart = atoi(v);
    else if (strcmp(line, "rcam") == 0) kh1_vita_rcam = atoi(v);
    else if (strcmp(line, "movies") == 0) kh1_vita_movies = atoi(v); /* movie.c: the movies from the disc image, 0 the stub */
    else if (strcmp(line, "dmaasync") == 0) kh1_vita_dmaasync = atoi(v);
    else if (strcmp(line, "unidedup") == 0) kh1_vita_unidedup = atoi(v);
    else if (strcmp(line, "gxmrings") == 0 || strcmp(line, "parambuf") == 0 || strcmp(line, "rtscenes") == 0 ||
             strcmp(line, "vglunsafe") == 0) {} /* 0.0.23: read by vgl_ui.c before vitaGL starts */
    else if (strcmp(line, "attrcache") == 0) { extern int kh1_vita_attrcache; kh1_vita_attrcache = atoi(v); } /* 0.0.23 */
    else if (strcmp(line, "attrfast") == 0) { extern int kh1_vita_attrfast; kh1_vita_attrfast = atoi(v); } /* 0.0.46 */
    else if (strcmp(line, "matdedup") == 0) { extern int kh1_vita_matdedup; kh1_vita_matdedup = atoi(v); } /* 0.0.26, vitagl.c */
    else if (strcmp(line, "snapreuse") == 0) { extern int kh1_vita_snapreuse; kh1_vita_snapreuse = atoi(v); } /* 0.0.32 */
    else if (strcmp(line, "datefetch") == 0) { extern int kh1_drawstate_datefetch; kh1_drawstate_datefetch = atoi(v); } /* #563, drawstate.c */
    else if (strcmp(line, "headz") == 0) { extern int kh1_target_headz; kh1_target_headz = atoi(v); } /* #563, target.c */
    else if (strcmp(line, "tgtalpha") == 0) { extern int kh1_gxm_tgtalpha; kh1_gxm_tgtalpha = atoi(v); } /* #564, gxmrec.c */
    else if (strcmp(line, "snapgpu") == 0) { extern int kh1_vita_snapgpu; kh1_vita_snapgpu = atoi(v); } /* 0.0.33 */
    else if (strcmp(line, "snapsize") == 0) { extern int kh1_vita_snapsize; kh1_vita_snapsize = atoi(v); } /* 2026-12-06 */
    else if (strcmp(line, "rbcache") == 0) { extern int kh1_vita_rbcache; kh1_vita_rbcache = atoi(v); } /* 0.0.23, vitagl.c */
    else if (strcmp(line, "rbstale") == 0) { extern int kh1_vita_rbstale; kh1_vita_rbstale = atoi(v); } /* 2026-11-23, vitagl.c */
    else if (strcmp(line, "rbdisp") == 0) { extern int kh1_vita_rbdisp; kh1_vita_rbdisp = atoi(v); } /* 2026-11-24, vitagl.c */
    else if (strcmp(line, "dmacore") == 0) kh1_vita_dmacore = atoi(v);
    else if (strcmp(line, "passinfo") == 0) { extern int kh1_vita_passinfo; kh1_vita_passinfo = atoi(v); } /* #434, vitagl.c */
    else return 0;
    return 1;
}

/* 2026-11-12 (shaderstat=1): vitagl.c's lines into the log (#348: from main.c, with its watchdog line) */
static void shaderstat_out(const char *line) { vlog("%s", line); }

/* The watchdog's lines of these keys (#342): host/vita/main.c's watchdog calls kh1_keys_gpu_log_window(PART)
 * every 2 s at the place each part had there, so the log keeps its order; a new line goes in its part */
void kh1_keys_gpu_log_window(int part) {
    switch (part) {
    case 1:
        if (kh1_vita_picgaps) { /* 2026-11-14 (the user's stutters): the gaps between pictures since the last line
                                 * (display.c); 2026-11-16: picgaps=1 */
            extern volatile u32 kh1_vita_gap_n[4], kh1_vita_gap_max_us;
            vlog("kh1-vita: picture gaps: %u over 50 ms, %u over 83, %u over 133, %u over 250; the longest %u ms\n",
                 kh1_vita_gap_n[0], kh1_vita_gap_n[1], kh1_vita_gap_n[2], kh1_vita_gap_n[3], kh1_vita_gap_max_us / 1000);
            kh1_vita_gap_n[0] = kh1_vita_gap_n[1] = kh1_vita_gap_n[2] = kh1_vita_gap_n[3] = 0;
            kh1_vita_gap_max_us = 0;
        }
        break;
    case 2:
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
        break;
    case 3:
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
        { /* 2026-12-29 (#563, #564): the draws that test the frame's alpha, and those that sample a target's */
            extern int kh1_drawstate_datefetch, kh1_gxm_tgtalpha, kh1_target_headz;
            extern u32 kh1_gxm_date_draws[2], kh1_gxm_tgtalpha_draws, kh1_gxm_head_scenes;
            static u32 d0[2], t0, h0;
            const u32 a = kh1_gxm_date_draws[0] - d0[0], b = kh1_gxm_date_draws[1] - d0[1], t = kh1_gxm_tgtalpha_draws - t0,
                      h = kh1_gxm_head_scenes - h0;
            if (a | b | t | h)
                vlog("kh1-vita: datefetch=%d: %u draws tested DATE by the stencil (a copy of the target each), %u in their own "
                     "shader; tgtalpha=%d: %u draws read a sampled target's alpha on the PS2's scale; headz=%d: %u talking heads "
                     "drawn with their depth buffer\n", kh1_drawstate_datefetch, a, b, kh1_gxm_tgtalpha, t, kh1_target_headz, h);
            d0[0] += a; d0[1] += b; t0 += t; h0 += h;
        }
        break;
    case 4:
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
        break;
    case 5:
        {
            extern int kh1_cmd_hazecut;
            extern u32 kh1_cmd_hazecut_n[3];
            if (kh1_cmd_hazecut)
                vlog("kh1-vita: hazecut=%d (a test): %u commands of faint layers cut so far, %u quads kept, %u left "
                     "out\n", kh1_cmd_hazecut, kh1_cmd_hazecut_n[0], kh1_cmd_hazecut_n[1], kh1_cmd_hazecut_n[2]);
        }
        if (kh1_vita_fxcheap)
            vlog("kh1-vita: fxcheap=%d (diagnostic, the picture may be wrong): the GS path's "
                 "blended draws without%s%s%s%s; %u such programs so far\n", kh1_vita_fxcheap,
                 kh1_vita_fxcheap & 1 ? " alpha test" : "", kh1_vita_fxcheap & 2 ? " fog" : "",
                 kh1_vita_fxcheap & 4 ? " TEXA" : "", kh1_vita_fxcheap & 8 ? " region clamp" : "",
                 kh1_vita_fxcheap_progs);
        break;
    case 6:
        { /* 2026-11-23 (vitagl.c rbstale=): steady CLUTs taken without the readback's wait */
            extern int kh1_vita_rbstale;
            extern volatile u32 kh1_vita_rbst_taken, kh1_vita_rbst_checked, kh1_vita_rbst_bad, kh1_vita_rbst_forced;
            static u32 t0, c0, b0, f0;
            extern int kh1_vita_rbdisp;
            extern volatile u32 kh1_vita_rbdisp_n;
            static u32 d0;
            vlog("kh1-vita: rbstale=%d: %u CLUT readbacks taken from a steady CLUT's buffer with no wait, %u of them "
                 "checked after (%u differed: the next one read), %u forced reads; rbdisp=%d: %u read from the display "
                 "with no wait\n", kh1_vita_rbstale,
                 kh1_vita_rbst_taken - t0, kh1_vita_rbst_checked - c0, kh1_vita_rbst_bad - b0,
                 kh1_vita_rbst_forced - f0, kh1_vita_rbdisp, kh1_vita_rbdisp_n - d0);
            d0 = kh1_vita_rbdisp_n;
            t0 = kh1_vita_rbst_taken;
            c0 = kh1_vita_rbst_checked;
            b0 = kh1_vita_rbst_bad;
            f0 = kh1_vita_rbst_forced;
        }
        break;
    case 7:
        {
            u32 f, d, sk, sc;
            kh1_vita_gxm_stats(&f, &d, &sk, &sc);
            vlog("kh1-vita: gpu: %u ms submitting (%u ms of it in %u waits for the GPU); %u frames, %u scenes, %u draws, "
                 "%u skipped\n", (kh1_vita_us_gpu - kh1_vita_wd0(KH1_WD_GPU)) / 1000,
                 (kh1_vita_us_finish - kh1_vita_wd0(KH1_WD_FIN)) / 1000,
                 kh1_vita_finishes - kh1_vita_wd0(KH1_WD_NFIN), f, sc, d, sk);
            { /* 0.0.9: the vertex copy's bytes (vitagl.c) */
                static u32 kib0;
                u32 kib = kh1_vita_vcopy_kib, cms = (kh1_vita_us_part[1] - kh1_vita_wd0(KH1_WD_PART + 1)) / 1000;
                vlog("kh1-vita: vertex copy: %u KiB, %u MB/s\n", kib - kib0, cms ? (kib - kib0) / cms * 1000 / 1024 : 0);
                kib0 = kib;
            }
            vlog("kh1-vita: gpu parts: %u ms the calls from the commands, %u the vertex copy, %u scenes, %u draws, "
                 "%u transfers\n", (kh1_vita_us_part[0] - kh1_vita_wd0(KH1_WD_PART + 0)) / 1000,
                 (kh1_vita_us_part[1] - kh1_vita_wd0(KH1_WD_PART + 1)) / 1000,
                 (kh1_vita_us_part[2] - kh1_vita_wd0(KH1_WD_PART + 2)) / 1000,
                 (kh1_vita_us_part[3] - kh1_vita_wd0(KH1_WD_PART + 3)) / 1000,
                 (kh1_vita_us_part[4] - kh1_vita_wd0(KH1_WD_PART + 4)) / 1000);
        }
        break;
    case 8:
        {
            extern int kh1_vita_shaderstat;
            void kh1_vita_shaderstat_lines(void (*out)(const char *line));
            if (kh1_vita_shaderstat)
                kh1_vita_shaderstat_lines(shaderstat_out);
        }
        break;
    case 9:
        vlog("kh1-vita: gpu waits: %u ms at the frame's start (%u), %u for uploads into targets (%u), %u for CLUT "
             "readbacks (%u), %u for blits (%u)\n", (kh1_vita_us_finish_at[0] - kh1_vita_wd0(KH1_WD_FAT + 0)) / 1000,
             kh1_vita_finishes_at[0] - kh1_vita_wd0(KH1_WD_NFAT + 0),
             (kh1_vita_us_finish_at[1] - kh1_vita_wd0(KH1_WD_FAT + 1)) / 1000,
             kh1_vita_finishes_at[1] - kh1_vita_wd0(KH1_WD_NFAT + 1),
             (kh1_vita_us_finish_at[2] - kh1_vita_wd0(KH1_WD_FAT + 2)) / 1000,
             kh1_vita_finishes_at[2] - kh1_vita_wd0(KH1_WD_NFAT + 2),
             (kh1_vita_us_finish_at[3] - kh1_vita_wd0(KH1_WD_FAT + 3)) / 1000,
             kh1_vita_finishes_at[3] - kh1_vita_wd0(KH1_WD_NFAT + 3));
        { /* #454 (vitagl.c, KH1_GXM_BLIT): the blits by source and destination, and where their time goes */
            extern volatile u32 kh1_vita_blit_k[8][8][6], kh1_vita_blit_others, kh1_vita_blit_gs, kh1_vita_blit_whose[3][2];
            static const char *const kn[8] = { "display", "Z as colour", "movie", "3D", "slot capture", "off-screen",
                                               "CLUT pass", "other" };
            static u32 z[8][8][6], o0, g0, h0[3][2];
            u32 h[3][2];
            char line[900];
            u32 a, b, q, any = 0, n[6], o = kh1_vita_blit_others, g = kh1_vita_blit_gs;
            int len = snprintf(line, sizeof line, "kh1-vita: blits:");
            for (a = 0; a < 8; a++)
                for (b = 0; b < 8; b++) {
                    for (q = 0; q < 6; q++) {
                        u32 x = kh1_vita_blit_k[a][b][q];
                        n[q] = x - z[a][b][q];
                        z[a][b][q] = x;
                    }
                    if (n[0] && len < (int)sizeof line - 1)
                        len += snprintf(line + len, sizeof line - len, "%s %s to %s %u (%u K pixels; flush %u us, %u waits "
                                        "for their own scenes %u us, copy %u us)", any++ ? "," : "", kn[a], kn[b], n[0],
                                        n[1] / 1000, n[3], n[2], n[4], n[5]);
                }
            for (a = 0; a < 3; a++)
                for (b = 0; b < 2; b++) {
                    u32 x = kh1_vita_blit_whose[a][b];
                    h[a][b] = x - h0[a][b];
                    h0[a][b] = x;
                }
            vlog("%s%s; %u with another target's uploads pending; %u from GS memory; the flush waited for the destination's "
                 "scene %u times (%u us), the source's %u (%u us), another target's %u (%u us)\n", line, any ? "" : " none",
                 o - o0, g - g0, h[0][0], h[0][1], h[1][0], h[1][1], h[2][0], h[2][1]);
            o0 = o;
            g0 = g;
        }
        {
            extern int kh1_vita_blitsel;
            extern volatile u32 kh1_vita_bl_left, kh1_vita_bl_split, kh1_vita_bl_drop, kh1_vita_bl_moved, kh1_vita_bl_looks,
                kh1_vita_bl_miss, kh1_vita_bl_checked, kh1_vita_bl_bad;
            static u32 l0;
            u32 l = kh1_vita_bl_left;
            vlog("kh1-vita: blitsel=%d: %u blocks left pending past a blit (summed); so far: %u written early for an upload "
                 "over them, %u dropped with their target, %u targets moved; check mode (blitsel=2) so far: %u uses of a "
                 "target looked at, %u missed a held block; %u held blocks compared, %u differed\n", kh1_vita_blitsel, l - l0,
                 kh1_vita_bl_split, kh1_vita_bl_drop, kh1_vita_bl_moved, kh1_vita_bl_looks, kh1_vita_bl_miss,
                 kh1_vita_bl_checked, kh1_vita_bl_bad);
            l0 = l;
        }
        {
            extern int kh1_vita_blitgpu;
            extern volatile u32 kh1_vita_bg_n, kh1_vita_bg_cpu, kh1_vita_bg_no, kh1_vita_bg_checked, kh1_vita_bg_bad;
            static u32 n0, c0, f0;
            u32 n = kh1_vita_bg_n, c = kh1_vita_bg_cpu, x = kh1_vita_bg_no;
            vlog("kh1-vita: blitgpu=%d: %u blits made by the GPU, %u by the CPU with no scene in flight, %u left to the CPU "
                 "all the same; check mode (blitgpu=2) so far: %u compared, %u differed\n", kh1_vita_blitgpu, n - n0, c - c0,
                 x - f0, kh1_vita_bg_checked, kh1_vita_bg_bad);
            n0 = n;
            c0 = c;
            f0 = x;
        }
        { /* #497 (vitagl.c pend_fmt): the uploads into a target's upper bits */
            extern int kh1_vita_pendhi;
            extern volatile u32 kh1_vita_ph_up[3], kh1_vita_ph_none, kh1_vita_ph_blk, kh1_vita_ph_mixed, kh1_vita_ph_px,
                kh1_vita_ph_old, kh1_vita_ph_copies;
            vlog("kh1-vita: pendhi=%d so far: %u T4HL, %u T4HH and %u T8H uploads into targets, %u of them into the display (no "
                 "bits there); %u blocks written, %u mixed with a colour upload; check mode (pendhi=2): %u pixels, %u whose "
                 "colour pendhi=0 would have changed; %u copies of upper bits with a target on both sides (#543)\n",
                 kh1_vita_pendhi, kh1_vita_ph_up[0], kh1_vita_ph_up[1], kh1_vita_ph_up[2], kh1_vita_ph_none, kh1_vita_ph_blk,
                 kh1_vita_ph_mixed, kh1_vita_ph_px, kh1_vita_ph_old, kh1_vita_ph_copies);
        }
        { /* #481 (vitagl.c blit_map): the copies between targets by where their blocks really lie */
            extern int kh1_vita_blitmap;
            extern volatile u32 kh1_vita_bm_none, kh1_vita_bm_lost, kh1_vita_bm_gs, kh1_vita_bm_gpu, kh1_vita_bm_checked,
                kh1_vita_bm_bad, kh1_vita_bm_blk, kh1_vita_bm_blkbad, kh1_vita_bm_blkold;
            static u32 a0, b0, c0, d0;
            u32 a = kh1_vita_bm_none, b = kh1_vita_bm_lost, c = kh1_vita_bm_gs, d = kh1_vita_bm_gpu;
            vlog("kh1-vita: blitmap=%d: %u copies in no target's blocks (GS memory's alone), %u from a target to none, %u into "
                 "a target from GS memory, %u between targets (blitsel, blitgpu); check mode (blitmap=2) so far: %u compared, "
                 "%u differed; %u samples (16 x 16 texels apart) of the copies in GS memory compared, %u differed, %u in pages "
                 "the frame copy left out\n", kh1_vita_blitmap, a - a0, b - b0, c - c0, d - d0, kh1_vita_bm_checked,
                 kh1_vita_bm_bad, kh1_vita_bm_blk, kh1_vita_bm_blkbad, kh1_vita_bm_blkold);
            a0 = a;
            b0 = b;
            c0 = c;
            d0 = d;
        }
        { /* #491 (vitagl.c rbg_make) */
            extern int kh1_vita_rbgjoin;
            extern volatile u32 kh1_vita_rbg_joined;
            static u32 j0;
            u32 j = kh1_vita_rbg_joined;
            vlog("kh1-vita: rbgjoin=%d: %u CLUTs drawn in the scene of the one before\n", kh1_vita_rbgjoin, j - j0);
            j0 = j;
        }
        { /* #498 (vitagl.c pal_after) */
            extern int kh1_vita_rbgsrc;
            extern volatile u32 kh1_vita_rbgsrc_n[2], kh1_vita_rbgsrc_gpu, kh1_vita_rbgsrc_us;
            static u32 a0, b0, c0, u0;
            u32 a = kh1_vita_rbgsrc_n[0], b = kh1_vita_rbgsrc_n[1], c = kh1_vita_rbgsrc_gpu, us = kh1_vita_rbgsrc_us;
            vlog("kh1-vita: rbgsrc=%d: %u CPU writes into a target last used by a palette's scene, %u of them before the GPU had "
                 "drawn it (1: waited, %u us; 0: the race), %u uploads by the GPU's copy instead\n", kh1_vita_rbgsrc, a - a0,
                 b - b0, us - u0, c - c0);
            a0 = a;
            b0 = b;
            c0 = c;
            u0 = us;
        }
        { /* #510 (vitagl.c pres_wait) */
            extern int kh1_vita_presuse;
            extern volatile u32 kh1_vita_presuse_n[2], kh1_vita_presuse_gpu, kh1_vita_presuse_us;
            static u32 a0, b0, c0, u0;
            u32 a = kh1_vita_presuse_n[0], b = kh1_vita_presuse_n[1], c = kh1_vita_presuse_gpu, us = kh1_vita_presuse_us;
            vlog("kh1-vita: presuse=%d: %u CPU writes into a target last used by the present, %u of them before the GPU had "
                 "drawn it (1: waited, %u us; 0: the race), %u by the GPU's copy instead\n", kh1_vita_presuse, a - a0, b - b0,
                 us - u0, c - c0);
            a0 = a;
            b0 = b;
            c0 = c;
            u0 = us;
        }
        { /* #520 (vitagl.c pk_takes, pkp_after) */
            extern int kh1_vita_pkpart;
            extern volatile u32 kh1_vita_pkp_fl, kh1_vita_pkp_part, kh1_vita_pkp_left, kh1_vita_pkp_checked,
                kh1_vita_pkp_bad, kh1_vita_pkp_bad_px, kh1_vita_pend_cpu_rt[8];
            static u32 f0, p0, l0, r0[8];
            u32 f = kh1_vita_pkp_fl, p = kh1_vita_pkp_part, l = kh1_vita_pkp_left, r[8], k;
            for (k = 0; k < 8; k++) {
                r[k] = kh1_vita_pend_cpu_rt[k] - r0[k];
                r0[k] += r[k];
            }
            vlog("kh1-vita: pkpart=%d: %u pendkeep flushes with blocks uploaded in part: %u of those from kept copies, %u "
                 "blocks left to the CPU; blocks the CPU wrote into targets: display %u, 3D %u, slot capture %u, off-screen %u, "
                 "others %u; check mode (pkpart=2) so far: %u flushes compared, %u differed (%u pixels)\n", kh1_vita_pkpart,
                 f - f0, p - p0, l - l0, r[0], r[3], r[4], r[5], r[1] + r[2] + r[6] + r[7], kh1_vita_pkp_checked,
                 kh1_vita_pkp_bad, kh1_vita_pkp_bad_px);
            f0 = f;
            p0 = p;
            l0 = l;
        }
        { /* #486 (cmdbuf.c tgt_at, tgtpsm=2) */
            extern int kh1_cmd_tgtpsm;
            extern volatile u32 kh1_cmd_tp_n[4], kh1_cmd_tp_false[4], kh1_cmd_tp_missed[4], kh1_cmd_tp_other[4],
                kh1_cmd_tp_checked, kh1_cmd_tp_bad, kh1_cmd_tp_saved, kh1_cmd_tp_added;
            static const char *const kn[4] = { "uploads", "copies' destinations", "copies' sources", "CLUT loads" };
            u32 i;
            if (kh1_cmd_tgtpsm >= 2) {
                for (i = 0; i < 4; i++)
                    vlog("kh1-vita: tgtpsm=%d so far: %u %s: %u that tgtpsm=0 puts in a target and lie in none, %u in a "
                         "target it misses, %u in another target\n", kh1_cmd_tgtpsm, kh1_cmd_tp_n[i], kn[i],
                         kh1_cmd_tp_false[i], kh1_cmd_tp_missed[i], kh1_cmd_tp_other[i]);
                vlog("kh1-vita: tgtpsm=%d so far: %u scenes no longer ended, %u ended that were not; %u compared, %u "
                     "differed\n", kh1_cmd_tgtpsm, kh1_cmd_tp_saved, kh1_cmd_tp_added, kh1_cmd_tp_checked, kh1_cmd_tp_bad);
            }
        }
        { /* #526 (host/ovr/screentint.c, cmdbuf.c tint_prim): only once the filter has run */
            extern int kh1_cmd_tintgpu;
            extern u32 kh1_tint_stat[6];
            extern volatile u32 kh1_cmd_tint_n, kh1_cmd_tint_grey_n, kh1_cmd_tint_miss;
            static u32 s0[6];
            u32 n[6], k, any = 0;
            for (k = 0; k < 6; k++) {
                n[k] = kh1_tint_stat[k] - s0[k];
                s0[k] += n[k];
                any |= kh1_tint_stat[k];
            }
            if (any)
                vlog("kh1-vita: tintgpu=%d: the tint filter's pictures: %u by the GPU, %u of them with a fade's grey picture; "
                     "%u by the game's store and load (%u with a task that needs the stored picture, %u the filter's last, "
                     "%u no GPU way); %u stores at an end; so far %u by the GPU, %u + %u draws, %u not made\n",
                     kh1_cmd_tintgpu, n[0], n[1], n[2] + n[3] + n[4], n[2], n[3], n[4], n[5], kh1_tint_stat[0],
                     kh1_cmd_tint_n, kh1_cmd_tint_grey_n, kh1_cmd_tint_miss);
        }
        { /* #534 (cmdbuf.c edge_shift): only in a window with such a sprite */
            extern int kh1_cmd_tgtedge;
            extern volatile u32 kh1_cmd_tgtedge_n;
            static u32 s0;
            u32 n = kh1_cmd_tgtedge_n - s0;
            s0 += n;
            if (n) vlog("kh1-vita: tgtedge=%d: %u sprites of a target sampled half a texel on\n", kh1_cmd_tgtedge, n);
        }
        { /* #546 (dmawalk.c hud_send): under the wide view, or after it (the menu leaves the table there with nothing to stretch) */
            extern int kh1_dma_widecopy;
            extern u32 kh1_dma_widecopy_n;
            static u32 s0;
            u32 n = kh1_dma_widecopy_n - s0;
            s0 += n;
            if (n) vlog("kh1-vita: widecopy=%d: %u full-screen copies, their own half texel %s\n", kh1_dma_widecopy, n,
                        kh1_dma_widecopy ? "kept" : "stretched with the picture, as before");
        }
        { /* #434 (passinfo=1, vitagl.c): what each pass drew this window */
            extern int kh1_vita_passinfo;
            extern volatile u32 kh1_vita_pi_n[8][14];
            extern volatile unsigned long long kh1_vita_pi_px[8][3];
            extern u32 kh1_vita_tgt_main;
            static const char *const rn[8] = { "display", "Z as colour", "movie", "3D", "slot capture", "off-screen",
                                               "CLUT pass", "other" };
            static u32 n0[8][14];
            static unsigned long long p0[8][3];
            u32 k, j, n[14];
            unsigned long long px[3];
            if (!kh1_vita_passinfo)
                break;
            vlog("kh1-vita: passinfo=1: by pass (targets made in main memory so far: %u)\n", kh1_vita_tgt_main);
            for (k = 0; k < 8; k++) {
                for (j = 0; j < 14; j++) {
                    u32 x = kh1_vita_pi_n[k][j];
                    n[j] = j >= 12 ? x : x - n0[k][j]; /* (12, 13: the target's size, not counts) */
                    n0[k][j] = x;
                }
                for (j = 0; j < 3; j++) {
                    unsigned long long x = kh1_vita_pi_px[k][j];
                    px[j] = x - p0[k][j];
                    p0[k][j] = x;
                }
                if (!n[0] && !n[2])
                    continue;
                vlog("kh1-vita:   %s: %u scenes on %u x %u (%u with the colour in main memory); %u draws: %u by the "
                     "GPU's transform, %u blended, %u frame reads, %u with a discard, %u sampling a target, %u near "
                     "full-screen; textures: %u draws from CDRAM, %u from main memory, %u not known; screen-space draws "
                     "cover %u K pixels a scene (%u K blended, %u K textured from main memory)\n",
                     rn[k], n[0], n[12], n[13], n[1], n[2], n[3], n[4], n[9], n[10], n[11], n[5], n[6], n[7], n[8],
                     (u32)(px[0] / (n[0] ? n[0] : 1) / 1000), (u32)(px[1] / (n[0] ? n[0] : 1) / 1000),
                     (u32)(px[2] / (n[0] ? n[0] : 1) / 1000));
            }
        }
        break;
    }
}
