/* The map's cells replayed (0.0.30, docs/native-plan.md "Stage 6, phase 1: the map's cells replayed"; host/port/natgrid.c).
 *
 * A room's grid (renderer-spec 4.14) reaches VIF1 every frame as chains of REFs, one a visible cell, into the map file's
 * section 1: static words, each cell a run of batches (UNPACKs, MSCNT) with texture packets (DIRECT) between them.  The
 * DMA walk (host/null/dmawalk.c) records a cell of the unfogged chain (P0) while it walks it: every DIRECT's qwords and,
 * for every MSCNT, what nd_0's natvbmap hit read (vu1.h kh1_vu1_grid_*).  A cell walked with every batch a hit is kept,
 * by its address and length, with a hash of one qword in eight.  The next time its REF comes with the same hash, it is
 * replayed: the same DIRECT qwords handed on, and for each batch the same PATH1 mark and the payload nd_0's hit makes,
 * from the same natvbmap entry, with the same VU state left (vu1.h kh1_vu1_grid_draw) and the VIF's STCYCL as the
 * cell's words leave it.  The VIF words and the VU's dispatch are not read.  Anything else walks the cell as before.
 * Not part of the PS2 build. */
#ifndef KH1_PLATFORM_NATGRID_H
#define KH1_PLATFORM_NATGRID_H

#include "common.h"

#ifndef KH1_PS2
/* config natgrid= (host KH1_HOST_NATGRID): 0 walks every cell; 1 replays the cells it can, a payload a batch, as the walk
 * hands them on; 2 (the default since 0.0.31) as 1 with each run of batches between two DIRECTs handed on as one payload
 * (their stubs as its records, the chain's matrix once) and one PATH1 mark counting them: what the GS worker's model and
 * the GPU thread's ops get is the same (consecutive P0 payloads with one header and matrix join one op there), with one
 * payload a run to read instead of one a batch (natgrid.h's notes, docs/native-plan.md "Stage 6, phase 2") */
extern int kh1_natgrid;
/* the watchdog's: cells replayed and their batches; cells walked, of them recorded (kept), not kept (a batch that was not
 * a natvbmap hit, a VIF code a replay does not make, the cell too long), and why a kept cell was walked (its words
 * changed, an entry gone, P0 not ready); the cache's resets */
extern u32 kh1_natgrid_runs; /* natgrid=2: the payloads its replays handed on */
extern u32 kh1_natgrid_replayed, kh1_natgrid_rbatches, kh1_natgrid_walked, kh1_natgrid_recorded, kh1_natgrid_unkept,
    kh1_natgrid_changed, kh1_natgrid_gone, kh1_natgrid_notready, kh1_natgrid_resets;

/* what a replay hands on: a DIRECT's qwords, as the walk would (its PATH2 stream), and the PATH1 marks n MSCNTs put */
typedef struct {
    void *ctx;
    void (*direct)(void *ctx, const u32 *q, u32 nqw);
    void (*path1)(void *ctx, u32 n);
} KH1NatGridOut;

/* the cell at data (qwc qwords) replayed through o: 1 with *cl / *wl the STCYCL its words leave (the VU's set too) and
 * *nb / *nd its batches and DIRECTs; 0 when it must be walked */
int kh1_natgrid_replay(const u32 *data, u32 qwc, const KH1NatGridOut *o, u32 *cl, u32 *wl, u32 *nb, u32 *nd);
/* recording: begin (1 when this cell is being recorded), each VIF code before the VU sees it, each MSCNT after its
 * run, each DIRECT's qwords as handed on, and the end (clean: the walk ended between codes; cl / wl its STCYCL) */
int kh1_natgrid_rec_begin(const u32 *data, u32 qwc);
void kh1_natgrid_rec_code(u32 cmd);
void kh1_natgrid_rec_mscnt(void);
void kh1_natgrid_rec_direct(const u32 *q, u32 nqw);
/* 0.0.32: a DIRECT's n data words at src in the cell, before its qwords (a replay compares them exactly) */
void kh1_natgrid_rec_direct_src(const u32 *src, u32 n);
void kh1_natgrid_rec_end(int clean, u32 cl, u32 wl);
/* forget every cell (a switch changed, or the tests) */
void kh1_natgrid_reset(void);
/* 0.0.44 (docs/native-plan.md "Stage 6, phase 4"; config natgridsort=, host KH1_HOST_NATGRIDSORT): with natgrid=2, the
 * replayed cells of the opaque chain are not handed on as they come but held, each batch with the texture packet
 * (DIRECT: TEX0_2 + CLAMP_2 in the map's cells, no image) whose state it is drawn in, and handed on by
 * kh1_natgrid_flush grouped by that state: each distinct DIRECT once, then all its batches as one run (by their
 * entries' addresses, so the GPU thread's joins can take them as one draw).  Mesh A is opaque, depth-tested GEQUAL with
 * Z writes: only coplanar overlaps can show the new order.  What the chain leaves is as before: the last DIRECT is
 * handed on again last, the VU's qw48.y is the last batch's, the TOPS parity is the batches' count's.  The walk calls
 * kh1_natgrid_flush before it walks anything of the chain (a cell not replayed) and at the chain's end.  0 hands each
 * cell on as it is replayed (0.0.43) */
extern int kh1_natgrid_sort;
/* P2a: persistent opaque material identities and batch-order plans; default 1,
 * 0 uses the original grouping path. No matrices or live GS state are cached. */
extern int kh1_natgrid_plan;
extern u32 kh1_natgrid_plan_hits, kh1_natgrid_plan_made, kh1_natgrid_plan_batches;
extern u32 kh1_natgrid_material_hits, kh1_natgrid_material_made;
/* the watchdog's: flushes, texture states (groups) handed on, batches handed on sorted, DIRECTs the cells had */
extern u32 kh1_natgrid_sflush, kh1_natgrid_sgroups, kh1_natgrid_sbatches, kh1_natgrid_sdirects;
void kh1_natgrid_flush(void);
/* 0.0.51 (natgrid.c "a cell checked once"; config natgridpin=, host KH1_HOST_NATGRIDPIN): 1 a replayed cell keeps its
 * batches' entries by pointer and the next replays check them with no lookup or hash; 2 also looks them up and counts the
 * pinned answers that differ; 0 as before.  Cells replayed from the pins, cells pinned, check mode's differences */
extern int kh1_natgrid_pin;
extern u32 kh1_natgrid_pinhits, kh1_natgrid_pinmade, kh1_natgrid_pinbad;
/* 0.0.52: P2 / P3 cells walked for a batch outside the z planes this frame (natgrid.c, kh1_vu1_grid_visible) */
extern u32 kh1_natgrid_hidden;
/* 0.0.59 (docs/native-plan.md "Item A, second: P2 / P3 cells in one run"; config natgridmerge=, host
 * KH1_HOST_NATGRIDMERGE): 1 (the default) a replayed P2 / P3 cell whose texture packets are the words the run before it
 * was drawn with joins that run: its DIRECTs are not handed on again and its batches go in the same payload, in the
 * game's order (P3 is translucent: the order stays).  The run is handed on at the next other DIRECT, at kh1_natgrid_flush
 * (the walk calls it before anything it walks and at the chain's end) or when it is full.  0 a cell's DIRECTs and runs
 * as before.  Cells joined to the run before, DIRECTs not handed again, runs handed */
extern int kh1_natgrid_merge;
extern u32 kh1_natgrid_mcells, kh1_natgrid_mdirects, kh1_natgrid_mruns;
/* 0.0.59: the replay's time by part, kh1_vu1_clock's microseconds: 0 a cell's checks (1 cell in 4 timed), 1 its
 * hand-offs (P0: held; P2 / P3: DIRECTs and runs; 1 in 4), 2 P0's flushes and the P2 / P3 runs' (all) */
extern u32 kh1_natgrid_us[3];
/* 0.0.61 (natgrid.c; config natgridpld=, host KH1_HOST_NATGRIDPLD): 1 (the default) prefetch hints in a cell's checks */
extern int kh1_natgrid_pld;
/* 0.0.62 (natgrid.c; config natgridhash=N, host KH1_HOST_NATGRIDHASH): a replayed cell's sampled hash one frame in N
 * (8 by default; every frame for 60 frames after a room change or a disc read, and until a cell has been hashed once);
 * 1 every frame.  Hashes taken, hashes left out */
extern int kh1_natgrid_hashn;
extern u32 kh1_natgrid_hashdone, kh1_natgrid_hashskip;
/* 0.0.63 (natgrid.c; config natgridchain=, host KH1_HOST_NATGRIDCHAIN): 1 (the default) a pinned cell found whole
 * once is trusted while natdraw.c's count of map entries dropped holds (no entry check a batch), and ready's work
 * (vu1.c) is done once a chain; 0 as 0.0.62.  Cells replayed so */
extern int kh1_natgrid_chain;
extern u32 kh1_natgrid_pinskip;
/* 0.0.37 (dmawalk.c natgridref): the recorded DIRECT qwords a replay hands on stay where they are, unchanged, while
 * kh1_natgrid_gen holds (a reset changes it); kh1_natgrid_before_reset, when set, runs before a reset lets them be
 * written over (the GS worker, which reads them by reference, done with them) */
extern u32 kh1_natgrid_gen;
extern void (*kh1_natgrid_before_reset)(void);
/* 2026-11-15 (natgrid.c; config natgridmemo=, host KH1_HOST_NATGRIDMEMO; docs/dma-walks-2.md): 1 (the default) P0's
 * chain is handed on from the list kept the last time the same cells came, with no replay a cell.  While the camera
 * shows the same cells in the same order, each picture's replays found every cell, walked its items, held its batches
 * and texture packets, grouped them and checked the plan, to hand on the same DIRECTs and the same entries in the same
 * order as the picture before.  A kept list (four are kept, by the run of cells) is that order; it is handed on after
 * the checks a replay makes of what can change under it: each cell's sampled hash on natgridhash's frames, every
 * texture packet's words every time, the chain's key, natgrid's generation, natdraw.c's count of dropped map entries
 * (the pins' trust) and a count of cells recorded, pinned again or found changed.  Any of them not so, another run of
 * cells, a cell not replayed from trusted pins, natp0near's bit 4, natmap: the replays as before, which keep the list
 * again.  kh1_natgrid_memo_chain is called by the walk at the chain's first cell (tags[from], after the set-up tags,
 * with kh1_vu1_grid_kind 0 and nothing held): the tags it handed on (the run of REFs with words from there), 0 none.
 * 2: check mode, nothing handed on from a list; each chain that would have been is replayed and its flush compared
 * with the list (kh1_natgrid_memo_bad).  0: 0.6.x's path.  Counters: chains handed on, their cells and batches, lists
 * kept; not handed on: no list for these cells, a list stale (generation, drops, key, a cell recorded or pinned),
 * a cell's or texture packet's words changed, P0 not ready; check mode's compares and differences */
extern int kh1_natgrid_memo;
extern u32 kh1_natgrid_memo_hits, kh1_natgrid_memo_cells, kh1_natgrid_memo_batches, kh1_natgrid_memo_made,
    kh1_natgrid_memo_miss[4], kh1_natgrid_memo_chk, kh1_natgrid_memo_bad;
u32 kh1_natgrid_memo_chain(const u32 (*tags)[2], u32 from, u32 ntags, const KH1NatGridOut *o, u32 *cl, u32 *wl, u32 *nb,
                           u32 *nd);
#endif

#endif
