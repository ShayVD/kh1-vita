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
 *       natmapcall=0          2026-11-18 (docs/dma-vif-native.md 1a / 1b): the map's grid chains through the DMA walk (as
 *                             before); 1: taken at their send, the set-up run first; 2, the default: the set-up run only
 *                             when a cell is walked
 *       natmapc5=0            2026-11-18 (docs/dma-vif-native.md 1c): cut P2 / P3 batches to C4 (as before); 1, the
 *                             default: a cell or batch across the near plane only drawn whole, the GPU clipping it
 *       natfar=0              2026-11-18 (docs/dma-vif-native.md 4a): renderer A's far meshes walked (as before); 1: the
 *                             P4 far meshes drawn from the room's data; 2, the default: P2's room objects too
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
 *       natmapsc=1            #153, the default: natmap's room keeps its colours with scale 1 and each draw hands the
 *                             chain's colour scale and P0's F to the map shader, so the game's colour pulse no longer
 *                             starts the room again (0: the scale in the room, a new one walks the chain, as before)
 *
 * Not part of the PS2 build. */
#include "keys.h"

int kh1_keys_natmap(char *line, char *v) {
    if (strcmp(line, "natmap") == 0) { extern int kh1_natmap; kh1_natmap = atoi(v); } /* 2026-11-13, natmap.h */
    else if (strcmp(line, "natmapc1") == 0) { extern int kh1_natmap_c1; kh1_natmap_c1 = atoi(v); } /* 2026-11-13, C1 diagnostic */
    else if (strcmp(line, "natmapc2") == 0) { extern int kh1_vu1_c2; kh1_vu1_c2 = atoi(v); } /* 2026-11-13, C2: 1 check, 2 use, 3 / 4 step 2 */
    else if (strcmp(line, "natsetup") == 0) { extern int kh1_vu1_natsetup; kh1_vu1_natsetup = atoi(v); } /* 2026-11-13, C2 step 2 */
    else if (strcmp(line, "natmapt1") == 0) kh1_natmapt1 = atoi(v); /* 2026-11-13, the map's textures: T1 diagnostic */
    else if (strcmp(line, "natmapc4") == 0) kh1_natmap_c4 = atoi(v); /* 2026-11-14, cut cells drawn batch by batch */
    else if (strcmp(line, "natmapc5") == 0) kh1_natmap_c5 = atoi(v); /* 2026-11-18 (docs/dma-vif-native.md 1c): cut P2 / P3 batches drawn whole, the GPU clipping */
    else if (strcmp(line, "natfar") == 0) kh1_natfar = atoi(v); /* 2026-11-18 (docs/dma-vif-native.md 4a): the far meshes from natmap's room */
    else if (strcmp(line, "natmapmemo") == 0) { extern int kh1_natmap_memo; kh1_natmap_memo = atoi(v); } /* 2026-11-20: P0's chain as the frame before handed it on (natmap.c) */
    else if (strcmp(line, "natmapop") == 0) { extern int kh1_dma_natmapop; kh1_dma_natmapop = atoi(v); } /* 2026-11-22: a map chain's hand-over as one GS queue op (dmawalk.c nmo_*) */
    else if (strcmp(line, "natmapcall") == 0) { extern int kh1_dma_natmapcall; kh1_dma_natmapcall = atoi(v); } /* 2026-11-18 (docs/dma-vif-native.md 1a / 1b): the map's chains at their send; 2 the default (1a + 1b), 1 1a alone, 0 the walk */
    else if (strcmp(line, "natp2sort") == 0) kh1_natmap_p2sort = atoi(v); /* 2026-11-17 (#156), P2 grouped by texture */
    else if (strcmp(line, "natp3sort") == 0) { extern int kh1_natmap_p3sort; kh1_natmap_p3sort = atoi(v); } /* #233 */
    else if (strcmp(line, "natmapsc") == 0) kh1_natmap_sc = atoi(v); /* #153: the colour scale per draw (0: in the room) */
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
