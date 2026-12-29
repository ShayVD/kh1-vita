/* config.txt's keys of
 * the native map renderer (host/port/natmap.c: the map's cells, chains and colour scale) and the native
 * grid (natgrid.h)
 * (#342: host/vita/main.c's config_key hands them to this table, host/vita/keys/keys.h).
 *
 *   ux0:data/kh1/config.txt   optional "key=value" lines:
 *       natgridref=0          0.0.37: a replayed map cell's texture packets copied into the GS worker's ring as the
 *                             walk's; 1 (the default) hands them over where natgrid keeps them, the worker knowing
 *                             their uploads as the same bytes by that (dmawalk.c ng_direct)
 *       natgrid3=0            0.0.52: only P0's map cells replayed (as before); 1, the default: P2's and P3's too (the
 *                             fogged map and the translucent layer, natvb3's entries; a cell with a batch outside the z
 *                             planes this frame walked)
 *       natgridmerge=0        0.0.59: each replayed P2 / P3 map cell hands its texture packets and its run on (as before);
 *                             1, the default: a cell whose texture packets are the run before's joins that run (natgrid.c)
 *       natgridplan=0         P2a: disable persistent opaque material/order plans (default 1)
 *       natgridmemo=0         2026-11-15: P0's map chain replayed a cell at a time every picture (0.6.x); 1, the default:
 *                             handed on from the list kept for the same run of cells (natgrid.h); 2: check mode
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
 *       natmapcall=2          3, the default since #318 (docs/native-map-renderer.md "C2 at the call"): the map's grid
 *                             chains taken at grideff.c's draw task, not sent; 2, the fallback (docs/dma-vif-native.md
 *                             1b): taken at their send, the set-up run only when a cell is walked (3 does this too for a
 *                             chain the draw task has to send); 1 (1a): at their send, the set-up run first; 0: through
 *                             the DMA walk.  The log's `natmapcall=` line counts the chains taken, and those of the
 *                             draw task (#371) in a window that had one
 *       natmapc5=0            2026-11-18 (docs/dma-vif-native.md 1c): cut P2 / P3 batches to C4 (as before); 1, the
 *                             default: a cell or batch across the near plane only drawn whole, the GPU clipping it; 2
 *                             (#399, #411): as 1 with natmapc5back on: a cut batch C5 would draw whole but the walk
 *                             would give to the program (a vertex behind the eye, w <= 0) goes to C4, and a cell with
 *                             one is not drawn whole by its box.  The registers digest then matches natmapc5=0's, but
 *                             on tt 4,624 of C5's 4,631 batches go back to the GS path, so the default stays 1 (owner
 *                             decision #411; Vita3K, 2026-12-23: 2 draws as 0 does, with one-pixel specks where the map
 *                             changes path (po7's tree trunks; 1 has none, #483, docs/emulation-map.md), and costs po7
 *                             3.5 pipeline sets and 8.5 VU1 kicks a frame)
 *       natfar=0              2026-11-18 (docs/dma-vif-native.md 4a): renderer A's far meshes walked (as before); 1: the
 *                             P4 far meshes drawn from the room's data; 2, the default: P2's room objects too; 3
 *                             (#290): as 2 with natfarclip 0, a P2 block with a batch the planes cut walked; 4 (#290):
 *                             as 2 with natfarclip 2, the cut batches drawn whole as by default and each block read
 *                             again to check them; 5 (#362): as 2 with natfarback off, so a P2 block with a cut batch
 *                             the walk would give to the program (a vertex behind the eye) is drawn natively, not
 *                             walked: the off switch for a digest comparison (the GS model's ST then differs from the
 *                             walk's in those blocks, 2 of tt's ~6,800)
 *       natfarclip=1          #290 / #298, the default: natfar=2's (and 5's) P2 blocks with a batch the near plane cuts
 *                             drawn whole, the GPU clipping it; 0: such a block walked (as before); 2: the check mode,
 *                             as 1 and each such block read again from its words, a differing one the walk's from then
 *                             on.  natfar=3 and natfar=4 still mean natfarclip 0 and 2 and win over this key, whatever
 *                             the order of the lines; with natfar=0 or 1 no P2 block is natfar's and it does nothing.
 *                             The log's `natfarclip=` line names the mode in force
 *       natfarkey=0           #317: a planned far block whose key (its F and colour scale) changed walked (as before);
 *                             1, the default: planned again at the call (P2's scale handed to the map shader, any
 *                             other block's batches laid out again with the new key); 2: the re-plan alone
 *       natmap=1              2026-11-13: the native map renderer's shadow mode (natmap.c): each grid chain's cells
 *                             found in / built into the room and gathered as its draws would be; drawn as before; the
 *                             `natmap=` line counts it (docs/native-map-renderer.md M3a); 2: P0's chain drawn from the
 *                             room (M3b); 3, the default since 2026-11-15: also P2's and P3's cells, a REF at a time in
 *                             the game's order (M4: the `natmap=3 M4` line); 0: every grid chain walked as before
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
 *       rap3memo=1           reuse uncut P3 order on exact matches (0 recompute, 2 compare and use reference)
 *       rap3prof=0           1 times P3 order, DIRECTs and handoff, including the reference path
 *       rap3fast=1           P3 order's look-back on integer rectangles, same order (0 the float sorter,
 *                             2 both compared and the float one's order sent)
 *       rap3layer=1           #548, the default: P3's held batches also put in layers (each one above those its screen
 *                             box overlaps, the batches of a layer by texture state) and the order with fewer runs, a
 *                             run a DIRECT and a draw, sent; 0 natp3sort's order alone, as before.  natp3sort=2 checks
 *                             this order's pairs too.  The log's `rap3layer=` line has the runs without and with it
 *       natp3list=1          a chain's P2 / P3 cells under the checks of its first cell (again after a walked one)
 *                             and one clock read (0 each cell its own, 2 each its own and compared with the kept)
 *       natmapph=0           1 samples the P2 / P3 phases (natmap phases line) inside a list too (natp3list)
 *       natp0fast=1          P0's cell hash and stubs read ahead, its payloads' run ids kept with natmapmemo's order
 *                             (0 off, 2 the ids worked out and compared with the kept ones)
 *       rowsonce=1           a map payload's rows (matrix, chain rows, scale) built and compared only when the chain's
 *                             state or the scale changed, by reference otherwise (0 every payload, 2 built and compared
 *                             with the kept copy)
 *       natshort=1           a map payload whose run has an id and a kept summary handed over without its stubs (the
 *                             recorder takes the run by its id or rebuilds them; 0 always with them, 2 with them and the
 *                             rebuilt records and kept summaries compared)
 *       natmapsc=1            #153, the default: natmap's room keeps its colours with scale 1 and each draw hands the
 *                             chain's colour scale and P0's F to the map shader, so the game's colour pulse no longer
 *                             starts the room again (0: the scale in the room, a new one walks the chain, as before)
 *       natmapmb=6            #323 (2026-12-16): natmap's room reserve in the natvb arena, MiB (was 4; it filled in
 *                             Agrabah 8:19 and natfar's far blocks went back to the walk); 4 as before
 *       natch=1               natra-chains, the default: the map grid's P0 and P3 lists kept as pointers into the map
 *                             file's cell table and drawn from it, no REF chain written or walked (host/ovr/natch.c);
 *                             0 the chains as before; 2 the check mode (both, each list compared with its chain)
 *       ncblock=0             2026-12-18 (0.4.43, host/ovr/natch.c): 1 has P0's builder test a tree of boxes over the
 *                             grid's cells first: a box outside the view takes its cells' "outside" with no clip test;
 *                             0, the default since the 0.4.43 console run (a loss at the DI horizon), every cell
 *                             tested as before; 2 the check mode (both, counted)
 *       ncpld=1               0.4.44 (host/ovr/natch.c): P0's cell loop reads the cells 3 ahead (prefetch) and tests
 *                             the visible set in place; 0 as before; 2 the check mode (the visible set both ways)
 *
 * Not part of the PS2 build. */
#include "keys.h"

int kh1_keys_natmap(char *line, char *v) {
    if (strcmp(line, "natmap") == 0) { extern int kh1_natmap; kh1_natmap = atoi(v); } /* 2026-11-13, natmap.h */
    else if (strcmp(line, "natmapmb") == 0) { extern u32 kh1_natmap_reserve_mb; kh1_natmap_reserve_mb = (u32)atoi(v); } /* #323 */
    else if (strcmp(line, "natmapc1") == 0) { extern int kh1_natmap_c1; kh1_natmap_c1 = atoi(v); } /* 2026-11-13, C1 diagnostic */
    else if (strcmp(line, "natmapc2") == 0) { extern int kh1_vu1_c2; kh1_vu1_c2 = atoi(v); } /* 2026-11-13, C2: 1 check, 2 use, 3 / 4 step 2 */
    else if (strcmp(line, "natsetup") == 0) { extern int kh1_vu1_natsetup; kh1_vu1_natsetup = atoi(v); } /* 2026-11-13, C2 step 2 */
    else if (strcmp(line, "natmapt1") == 0) kh1_natmapt1 = atoi(v); /* 2026-11-13, the map's textures: T1 diagnostic */
    else if (strcmp(line, "natmapc4") == 0) kh1_natmap_c4 = atoi(v); /* 2026-11-14, cut cells drawn batch by batch */
    else if (strcmp(line, "natmapbm") == 0) { extern int kh1_natmap_bm; kh1_natmap_bm = atoi(v); } /* natra-5 */
    else if (strcmp(line, "natmapc5") == 0) kh1_natmap_c5 = atoi(v); /* 2026-11-18 (docs/dma-vif-native.md 1c): cut P2 / P3 batches drawn whole, the GPU clipping */
    else if (strcmp(line, "natfar") == 0) kh1_natfar = atoi(v); /* 2026-11-18 (docs/dma-vif-native.md 4a): the far meshes from natmap's room */
    else if (strcmp(line, "natfarclip") == 0) kh1_natfar_clip = atoi(v); /* #298: cut P2 far blocks drawn whole (natfar=3 / 4 win, natmap.c nf_clip_mode) */
    else if (strcmp(line, "natfarkey") == 0) { extern int kh1_natfar_key; kh1_natfar_key = atoi(v); } /* #317: key-changed far blocks planned again (natmap.c) */
    else if (strcmp(line, "natmapmemo") == 0) { extern int kh1_natmap_memo; kh1_natmap_memo = atoi(v); } /* 2026-11-20: P0's chain as the frame before handed it on (natmap.c) */
    else if (strcmp(line, "natmapop") == 0) { extern int kh1_dma_natmapop; kh1_dma_natmapop = atoi(v); } /* 2026-11-22: a map chain's hand-over as one GS queue op (dmawalk.c nmo_*) */
    else if (strcmp(line, "natmapcall") == 0) { extern int kh1_dma_natmapcall; kh1_dma_natmapcall = atoi(v); } /* the map's chains: 3 the default (#318), at grideff.c's draw task; 2 the fallback, at their send (docs/dma-vif-native.md 1a + 1b), 1 1a alone, 0 the walk */
    else if (strcmp(line, "natp2sort") == 0) kh1_natmap_p2sort = atoi(v); /* 2026-11-17 (#156), P2 grouped by texture */
    else if (strcmp(line, "rap3memo") == 0) kh1_natmap_p3memo = atoi(v);
    else if (strcmp(line, "rap3prof") == 0) kh1_natmap_p3prof = atoi(v);
    else if (strcmp(line, "rap3fast") == 0) kh1_natmap_p3fast = atoi(v);
    else if (strcmp(line, "rap3layer") == 0) kh1_natmap_p3layer = atoi(v); /* #548 */
    else if (strcmp(line, "natp3list") == 0) kh1_natmap_p3list = atoi(v);
    else if (strcmp(line, "natmapph") == 0) kh1_natmap_ph23 = atoi(v);
    else if (strcmp(line, "natp0fast") == 0) kh1_natmap_p0fast = atoi(v);
    else if (strcmp(line, "rowsonce") == 0) { extern int kh1_vu1_rowsonce; kh1_vu1_rowsonce = atoi(v); } /* 0.4.38, vu1.c */
    else if (strcmp(line, "natshort") == 0) { extern int kh1_vu1_short; kh1_vu1_short = atoi(v); }       /* 0.4.38, vu1.c */
    else if (strcmp(line, "natp3sort") == 0) { extern int kh1_natmap_p3sort; kh1_natmap_p3sort = atoi(v); } /* #233 */
    else if (strcmp(line, "natmapsc") == 0) kh1_natmap_sc = atoi(v); /* #153: the colour scale per draw (0: in the room) */
    else if (strcmp(line, "ncblock") == 0) { extern int kh1_natch_block; kh1_natch_block = atoi(v); } /* 0.4.43 */
    else if (strcmp(line, "ncpld") == 0) { extern int kh1_natch_pld; kh1_natch_pld = atoi(v); } /* 0.4.44 */
    else if (strcmp(line, "natch") == 0) { extern int kh1_natch; kh1_natch = atoi(v); } /* natra-chains: P0 / P3 lists from the cell table (host/ovr/natch.c) */
    else if (strcmp(line, "natgrid") == 0) { extern int kh1_natgrid; kh1_natgrid = atoi(v); } /* 0.0.30, natgrid.h */
    else if (strcmp(line, "natgridsort") == 0) kh1_natgrid_sort = atoi(v); /* 0.0.44, natgrid.h */
    else if (strcmp(line, "natgridplan") == 0) kh1_natgrid_plan = atoi(v) != 0;
    else if (strcmp(line, "natgridmemo") == 0) kh1_natgrid_memo = atoi(v); /* 2026-11-15, natgrid.h */
    else if (strcmp(line, "natgridpin") == 0) kh1_natgrid_pin = atoi(v);   /* 0.0.51, natgrid.h */
    else if (strcmp(line, "natgridmerge") == 0) kh1_natgrid_merge = atoi(v); /* 0.0.59, natgrid.h */
    else if (strcmp(line, "natgridpld") == 0) kh1_natgrid_pld = atoi(v);     /* 0.0.61, natgrid.h */
    else if (strcmp(line, "natgridhash") == 0) kh1_natgrid_hashn = atoi(v);  /* 0.0.62, natgrid.h */
    else if (strcmp(line, "natgridchain") == 0) kh1_natgrid_chain = kh1_vu1_grid_once = atoi(v); /* 0.0.63 */
    else if (strcmp(line, "natgrid3") == 0) { extern int kh1_dma_natgrid3; kh1_dma_natgrid3 = atoi(v); } /* 0.0.52 */
    else if (strcmp(line, "natgridref") == 0) { extern int kh1_dma_natgridref; kh1_dma_natgridref = atoi(v); } /* 0.0.37 */
    else return 0;
    return 1;
}

/* The watchdog's lines of these keys (#342): host/vita/main.c's watchdog calls kh1_keys_natmap_log_window(PART)
 * every 2 s at the place each part had there, so the log keeps its order; a new line goes in its part */
void kh1_keys_natmap_log_window(int part) {
    switch (part) {
    case 1:
        if (kh1_natmap >= 3 && (kh1_natmap_p3memo || kh1_natmap_p3prof || kh1_natmap_p3fast)) {
            char line[512];
            kh1_natmap_p3_summary(line, sizeof line);
            vlog("kh1-vita: %s\n", line);
        }
        if (kh1_natmap >= 3) { /* #548 */
            char line[512];
            kh1_natmap_p3layer_summary(line, sizeof line);
            vlog("kh1-vita: %s\n", line);
        }
        {
            static u32 l0[4];
            vlog("kh1-vita: natp3list=%d: %u P2 / P3 lists, %u cells on their list's checks; check mode %u compared, %u "
                 "differ\n", kh1_natmap_p3list, kh1_natmap_l23[0] - l0[0], kh1_natmap_l23[1] - l0[1],
                 kh1_natmap_l23[2] - l0[2], kh1_natmap_l23[3] - l0[3]);
            memcpy(l0, kh1_natmap_l23, sizeof l0);
        }
        {
            static u32 q0[5];
            vlog("kh1-vita: natp0fast=%d: P0 payloads' run ids kept %u, taken from the memo %u; check mode %u compared, %u "
                 "differ; cells' qwords hashed %u\n", kh1_natmap_p0fast, kh1_natmap_p0n[0] - q0[0], kh1_natmap_p0n[1] - q0[1],
                 kh1_natmap_p0n[2] - q0[2], kh1_natmap_p0n[3] - q0[3], kh1_natmap_p0n[4] - q0[4]);
            memcpy(q0, kh1_natmap_p0n, sizeof q0);
        }
        { /* 0.4.38 (vu1.c map_rows_put / map_short, pipes.c sr_fix) */
            extern int kh1_vu1_rowsonce, kh1_vu1_short;
            extern u32 kh1_vu1_rows_n[4], kh1_vu1_short_n[6], kh1_pipes_short_n[5];
            static u32 r0[4], s0[6], g0[5];
            vlog("kh1-vita: rowsonce=%d: map payloads' rows by reference unbuilt %u, built %u; check mode %u compared, %u "
                 "differ\n", kh1_vu1_rowsonce, kh1_vu1_rows_n[0] - r0[0], kh1_vu1_rows_n[1] - r0[1],
                 kh1_vu1_rows_n[2] - r0[2], kh1_vu1_rows_n[3] - r0[3]);
            vlog("kh1-vita: natshort=%d: map payloads without their stubs %u, with an id but with them %u, summaries kept %u; "
                 "check mode %u compared, %u differ; GPU thread: by the id %u, rebuilt %u, records compared %u, %u differ, "
                 "not rebuilt %u\n", kh1_vu1_short, kh1_vu1_short_n[0] - s0[0], kh1_vu1_short_n[1] - s0[1],
                 kh1_vu1_short_n[2] - s0[2], kh1_vu1_short_n[3] - s0[3], kh1_vu1_short_n[4] - s0[4],
                 kh1_pipes_short_n[0] - g0[0], kh1_pipes_short_n[1] - g0[1], kh1_pipes_short_n[2] - g0[2],
                 kh1_pipes_short_n[3] - g0[3], kh1_pipes_short_n[4] - g0[4]);
            memcpy(r0, kh1_vu1_rows_n, sizeof r0);
            memcpy(s0, kh1_vu1_short_n, sizeof s0);
            memcpy(g0, kh1_pipes_short_n, sizeof g0);
        }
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
        break;
    case 2:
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
        { /* natra-chains (host/ovr/natch.c) */
            extern void kh1_natch_log_window(void (*vl)(const char *fmt, ...));
            kh1_natch_log_window(kh1_vita_log);
        }
        break;
    case 3:
        { /* #298 (natfarclip, #290, natmap.c): the P2 blocks with a batch across a plane, natfar's refusals by reason and
           * its plans replaced.  The game thread alone writes these counters (kh1_natfar_block, at the DMA send) and they
           * only grow; this thread reads them without a lock, so a block sent during the read can have one number in this
           * window and another in the next.  All are this window's, but the last two: the plans replaced since natmap's room
           * was last laid out, whose stubs (and P2 position copies) stay in the reserve until it is again, and the reserve
           * now.  A window with a reset in it counts all its replaced plans for the new room: at most that many */
            extern u32 kh1_natfar_back_n; /* (#362) */
            static KH1NatFarStats f0;
            static KH1NatFarClipStats c0;
            static u32 b0, rs0, ev0;
            KH1NatFarStats f = kh1_natfar_stats;
            KH1NatFarClipStats c = kh1_natfar_clip_stats;
            u32 b = kh1_natfar_back_n, rs = kh1_natmap_stats.resets;
            if (rs != rs0) ev0 = f0.evicted;
            vlog("kh1-vita: natfarclip=%d: P2 blocks drawn with batches across a plane %u (%u batches), walked for one past "
                 "the far plane %u, for one the program draws %u; check: %u blocks, %u differing (%u batches looked at); "
                 "batches without a copy %u; natfar refused: table full %u, not read %u, reserve full %u, words changed %u, "
                 "marked earlier %u; plans replaced %u; since the room's reset: plans replaced %u (stubs kept), reserve %u of "
                 "%u KiB\n",
                 kh1_natfar == 3 ? 0 : kh1_natfar == 4 ? 2 : kh1_natfar_clip, c.blocks - c0.blocks, c.batches - c0.batches,
                 c.far - c0.far, b - b0, c.checked - c0.checked, c.bad - c0.bad, c.chk_b - c0.chk_b, c.nocopy - c0.nocopy,
                 f.r_full - f0.r_full, f.r_read - f0.r_read, f.r_gpu - f0.r_gpu, f.r_changed - f0.r_changed,
                 f.r_marked - f0.r_marked, f.evicted - f0.evicted, f.evicted - ev0, kh1_natmap_gpu.gpu_used >> 10,
                 kh1_natmap_gpu.gpu_bytes >> 10);
            f0 = f;
            c0 = c;
            b0 = b;
            rs0 = rs;
        }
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
        break;
    }
}
