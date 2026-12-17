/* Issue 168: per-frame work counters for the port autopilot (the kit's vpk_perfcount, docs/perfcount.md).  Every 300
 * game frames one line goes to kh1.log:
 *   vpk-perfcount: w FIRST LAST FRAMES draws=N verts=N ...
 * which the kit's vita/tools/perf_report.py reads.  The counts are work, not time: a Vita3K run and a Vita run of the
 * same route give the same numbers, so a change's effect shows in Vita3K.
 *
 * No counter is added to on a hot path here: each one is a running total the port already keeps (an increment where
 * the work happens: vitagl.c's PC(x) and kh1_vita_op_n on the GPU thread, dmawalk.c's image pieces, vu1.c's program
 * runs, XGKICKs and interpreter runs, host/ovr/pppstep.c's effect steps and skip-run fast-forwards, the disc reads), and once a game frame (main.c vblank_tick, the game thread) the
 * change since the last frame goes to vpk_pc_add.  The totals are u32s the other threads write: a read sees a whole value, and a count made while
 * the sample runs lands in the next frame's.  config.txt perfcount=0 turns the lines off (1, the default).
 *
 * Issue 310 appended the emulated work's counters (docs/emulation-map.md section 3 (d)): the walk's sends, the VU runs
 * paid for the model's state, natobj, natfar, the Gummi walks, the GS worker's ops by kind, the frame copy, the
 * translated VU0 builders and three VU1 programs.  The GS worker's (IS_W below) are counted in the frame that
 * submitted them (packs/ps2/docs/ps2-ports.md section 1): main.c's put_frame puts a mark op after the frame's op on the
 * GS queue (kh1_vita_perfcount_gs_put), the worker reaching it snapshots the worker's totals tagged with the frame
 * (kh1_vita_perfcount_gs_mark), and a frame waits for its mark before it goes to vpk_pc_frame (at most PEND_LAG
 * frames).  Without marks (no GS queue, the walker) a frame is counted at once as before.  The counters registered
 * before #310 are sampled on the game thread at the frame as they always were. */
#include "common.h"
#include "platform/gxmrec.h"
#include "platform/vu1.h"
#include "platform/natmap.h"
#include "platform/natobj.h"
#include "vgl_pc.h"
#include "../../third_party/vita-port-kit/vita/runtime/perfcount/vpk_perfcount.h"

int kh1_vita_perfcount = 1; /* config.txt perfcount= */

extern volatile u32 kh1_vita_pc[KH1_PC_PASSES][PC_N];                 /* vitagl.c: the GL work by pass */
extern volatile u32 kh1_vita_op_n[KH1_GXM_OPS];                       /* vitagl.c: the recorder's operations */
extern volatile u32 kh1_vita_vcopy_kib, kh1_vita_tex_kib;             /* vitagl.c: vertex ring copy, textures */
extern u32 kh1_dma_img_n, kh1_dma_img_qw;                             /* host/null/dmawalk.c: GS image stores */
extern unsigned int kh1_host_cd_reads, kh1_host_cd_sectors;           /* main.c: the disc */
extern u32 kh1_vu1_kicks_total, kh1_vu1_interp_total;                /* host/port/vu1.c: XGKICKs, interpreter runs */
extern u32 kh1_ppp_steps_total, kh1_ppp_effects_total, kh1_ppp_parts_total; /* host/port/ppp.c: effect (PPP) steps */
extern u32 kh1_ppp_ffwd_total, kh1_ppp_ffwd_steps;                    /* host/port/ppp.c: pppffwd=, skip runs' effects */
extern volatile u32 kh1_vita_gsreads;                                 /* vitagl.c: GS memory blocks the GPU thread read (#328) */
/* #310: the emulated work (docs/emulation-map.md section 3 (d)) */
extern u32 kh1_dma_ch_sends[3];      /* dmawalk.c: sends by channel (VIF0, VIF1, GIF) into kh1_dma_walk or bcall */
extern u32 kh1_dma_skip_n[2];        /* dmawalk.c: skipmap= / skipobj= sends cut (diagnostics) */
extern u32 kh1_dma_bo_n[8];          /* dmawalk.c bowe: headers / programs owed, P10 packets, pays, programs replayed, ... */
extern u32 kh1_dma_bs_n[2];          /* dmawalk.c natbsend / bowe: B header / program sends handed over */
extern u32 kh1_dma_ra_n[8];          /* dmawalk.c raset: taken, dropped, paid, ...; [5] natp1call's END blocks native */
extern u32 kh1_dma_nmc_n[5];         /* dmawalk.c natmapcall: [0] map chains taken at their send */
extern u32 kh1_dma_gc_n[10];         /* dmawalk.c gumcall: [1] recorded, [2] not recordable (both walked) */
extern u32 kh1_dma_blk_n;            /* dmawalk.c: the GS worker's GIF blocks (w_block, w_block_ref, w_ppp) */
extern u32 kh1_ppp_ref_batches, kh1_ppp_ref_busy; /* host/port/ppp.c: PPP batches put by reference / copied */
extern u32 kh1_gs_loads, kh1_gs_load_bytes; /* host/null/gsimage.c: the large image loads */
extern u32 kh1_gs_small_n[4], kh1_gs_small_bytes[4]; /* gsimage.c: the small loads (ldgen's on the game thread) */
extern u32 kh1_pipes_clut_n;         /* host/null/pipes.c: the GS worker's CLUT loads */
extern u32 kh1_gsmem_cp_n;           /* host/null/gsmem.c: local -> local copies in GS memory */
extern u32 kh1_gsmem_snap_pages;     /* gsmem.c: the frame copy's pages */
extern u32 kh1_vu0r_calls[7];        /* host/port/vu0r.c: each builder's calls */
extern int kh1_vu0r_on, kh1_vu0r_nat; /* vu0r.c: vu0r= (builders on), vu0rnat= (native C, bit i builder i) */
void kh1_vita_log(const char *fmt, ...);                              /* main.c */

/* the counters, in the order of the line; the names stay the same across builds so runs compare (docs/perfcount.md) */
enum {
    C_DRAWS, C_VERTS, C_SCENES, C_VTX_KIB, C_ATTR_SETS, C_UNI_UPLOADS, C_TEX_UPLOADS, C_TEX_KIB, C_PROG_BINDS,
    C_PIPE_SETS, C_TGT_UPLOADS, C_CLUT_READBACKS, C_GS_STORES, C_GS_STORE_QW, C_VU1_RUNS, C_VU1_NATIVE, C_CD_READS,
    C_CD_SECTORS, C_VU1_KICKS, C_VU1_INTERP, C_PPP_STEPS, C_PPP_EFFECTS, C_PPP_PARTS, C_PPP_FFWD,
    C_PPP_FFWD_STEPS, C_GPU_GSREADS,
    /* #310 */
    C_DMA_V1_WALKED, C_DMA_V1_NATIVE, C_DMA_GIF_SENDS, C_VU1_PAID, C_VU1_REPLAYED, C_NATOBJ_NATIVE, C_NATOBJ_CHAIN,
    C_NATOBJ_BUILT, C_NATOBJ_RESETS, C_NATFAR_WALKED, C_GUM_WALKED, C_GS_BLOCKS, C_GS_PPP, C_GS_LOADS, C_GS_LOAD_KIB,
    C_GS_CLUTS, C_GS_COPIES, C_GS_SNAP_PAGES, C_VU0_TRANSLATED, C_VU1_P17, C_VU1_P19, C_VU1_P20, C_N
};
static const char *const names[C_N] = {
    "draws", "verts", "scenes", "vtx.kib", "attr.sets", "uni.uploads", "tex.uploads", "tex.kib", "prog.binds",
    "pipe.sets", "tgt.uploads", "clut.readbacks", "gs.stores", "gs.store.qw", "vu1.runs", "vu1.native", "cd.reads",
    "cd.sectors", "vu1.kicks", "vu1.interp", "ppp.steps", "ppp.effects", "ppp.parts",
    "ppp.ffwd", "ppp.ffwd.steps", "gpu.gsreads",
    "dma.v1.walked", "dma.v1.native", "dma.gif.sends", "vu1.paid", "vu1.replayed", "natobj.native", "natobj.chain",
    "natobj.built", "natobj.resets", "natfar.walked", "gum.walked", "gs.blocks", "gs.ppp", "gs.loads", "gs.load.kib",
    "gs.cluts", "gs.copies", "gs.snap.pages", "vu0.translated", "vu1.p17", "vu1.p19", "vu1.p20"
};
/* the GS worker's totals: read at the frame's mark on the worker */
#define IS_W(c) ((c) == C_GS_BLOCKS || (c) == C_GS_CLUTS || (c) == C_GS_COPIES || (c) == C_GS_SNAP_PAGES)
#define IS_KIB(c) ((c) == C_GS_LOAD_KIB) /* a byte total, counted in KiB (the remainder kept) */

static u32 pc_sum(int k) {
    u32 s = 0;
    int i;
    for (i = 0; i < KH1_PC_PASSES; i++) s += kh1_vita_pc[i][k];
    return s;
}

static u32 vu1_runs(int prog) { /* the VU1 programs started (vu1.c tr_runs), all of them (-1) or program prog's */
    u32 s = 0, us, runs, pairs;
    int i, num;
    for (i = 0; i < KH1_VU1_PROGS; i++)
        if (kh1_vu1_prog_stats(i, &num, &us, &runs, &pairs) && (prog < 0 || num == prog)) s += runs;
    return s;
}

/* natobj's counts live in kh1_natobj_drawn, which the watchdog's [O4] line zeroes each window (main.c): the line adds
 * them here first (kh1_vita_perfcount_natobj_window), so base + the struct's is a running total.  resets is never
 * zeroed */
static u32 no_base[3]; /* drawn, sent as before, built */
static u32 no_chain(const KH1NatObjDraw *w) {
    u32 s = 0;
    int i;
    for (i = 0; i < 8; i++) s += w->no[i];
    return s;
}
void kh1_vita_perfcount_natobj_window(void) {
    const KH1NatObjDraw *w = &kh1_natobj_drawn;
    no_base[0] += w->drawn;
    no_base[1] += no_chain(w);
    no_base[2] += w->built;
}

/* the VU0 builders' calls that ran the translation: on in vu0r= and not native C in vu0rnat= (by the masks at each
 * frame's sample; vu0rnatab flips the mask once a log window) */
static u32 v0_last[7], v0_sum;
static int v0_init;
static u32 vu0_translated(void) {
    int i;
    for (i = 0; i < 7; i++) {
        u32 c = kh1_vu0r_calls[i];
        if (v0_init && (kh1_vu0r_on >> i & 1) && !(kh1_vu0r_nat >> i & 1)) v0_sum += c - v0_last[i];
        v0_last[i] = c;
    }
    v0_init = 1;
    return v0_sum;
}

/* VIF1 sends taken at their send without the walk: renderer B's header / program owed (bowe) or handed over
 * (natbsend; bcall's are among them), renderer A's set-ups (raset), the shadows' END blocks (natp1call), the map's
 * chains (natmapcall).  kh1_dma_ch_sends[1] counts every send that reached kh1_dma_walk or bcall */
static u32 v1_native(void) { /* (#323, 2026-12-16: + rasmall's programs alone, rs_n[0], taken at their send but
                               * counted as walked until 0.4.22: ~250 a window, as many as the line's dma.v1.walked) */
    extern u32 kh1_dma_rs_n[8] __attribute__((weak)); /* (weak: perfcount_host links this file without dmawalk.c) */
    return kh1_dma_bo_n[0] + kh1_dma_bo_n[1] + kh1_dma_bs_n[0] + kh1_dma_bs_n[1] + kh1_dma_ra_n[0] + kh1_dma_ra_n[5] +
           kh1_dma_nmc_n[0] + (kh1_dma_rs_n ? kh1_dma_rs_n[0] : 0);
}

static u32 total(int c) {
    switch (c) {
        case C_DRAWS: return pc_sum(PC_DRAWS);
        case C_VERTS: return pc_sum(PC_VERTS);
        case C_SCENES: return pc_sum(PC_SCENES);
        case C_VTX_KIB: return kh1_vita_vcopy_kib;
        case C_ATTR_SETS: return pc_sum(PC_ATTR_SET);
        case C_UNI_UPLOADS: return pc_sum(PC_UNI_UP);
        case C_TEX_UPLOADS: return kh1_vita_op_n[KH1_GXM_TEX_UPLOAD];
        case C_TEX_KIB: return kh1_vita_tex_kib;
        case C_PROG_BINDS: return pc_sum(PC_PROG);
        case C_PIPE_SETS: return pc_sum(PC_PIPE);
        case C_TGT_UPLOADS: return pc_sum(PC_TU);
        case C_CLUT_READBACKS: return pc_sum(PC_RB);
        case C_GS_STORES: return kh1_dma_img_n;
        case C_GS_STORE_QW: return kh1_dma_img_qw;
        case C_VU1_RUNS: return vu1_runs(-1);
        case C_VU1_NATIVE: return kh1_vu1_drawn;
        case C_CD_READS: return kh1_host_cd_reads;
        case C_CD_SECTORS: return kh1_host_cd_sectors;
        case C_VU1_KICKS: return kh1_vu1_kicks_total;
        case C_VU1_INTERP: return kh1_vu1_interp_total;
        case C_PPP_STEPS: return kh1_ppp_steps_total;
        case C_PPP_EFFECTS: return kh1_ppp_effects_total;
        case C_PPP_PARTS: return kh1_ppp_parts_total;
        case C_PPP_FFWD: return kh1_ppp_ffwd_total;
        case C_PPP_FFWD_STEPS: return kh1_ppp_ffwd_steps;
        case C_GPU_GSREADS: return kh1_vita_gsreads;
        case C_DMA_V1_WALKED: return kh1_dma_ch_sends[1] - v1_native() - kh1_dma_skip_n[0] - kh1_dma_skip_n[1];
        case C_DMA_V1_NATIVE: return v1_native();
        case C_DMA_GIF_SENDS: return kh1_dma_ch_sends[2];
        case C_VU1_PAID: return kh1_dma_ra_n[2] + kh1_dma_bo_n[3];
        case C_VU1_REPLAYED: return kh1_dma_bo_n[4];
        case C_NATOBJ_NATIVE: return no_base[0] + kh1_natobj_drawn.drawn;
        case C_NATOBJ_CHAIN: return no_base[1] + no_chain(&kh1_natobj_drawn);
        case C_NATOBJ_BUILT: return no_base[2] + kh1_natobj_drawn.built;
        case C_NATOBJ_RESETS: return kh1_natobj_drawn.resets;
        case C_NATFAR_WALKED: {
            const KH1NatFarStats *f = &kh1_natfar_stats;
            return f->notready + f->refused + f->key + f->stale + f->planes;
        }
        case C_GUM_WALKED: return kh1_dma_gc_n[1] + kh1_dma_gc_n[2];
        case C_GS_BLOCKS: return kh1_dma_blk_n;
        case C_GS_PPP: return kh1_ppp_ref_batches + kh1_ppp_ref_busy;
        case C_GS_LOADS: return kh1_gs_loads + kh1_gs_small_n[0] + kh1_gs_small_n[1] + kh1_gs_small_n[2] + kh1_gs_small_n[3];
        case C_GS_LOAD_KIB:
            return kh1_gs_load_bytes + kh1_gs_small_bytes[0] + kh1_gs_small_bytes[1] + kh1_gs_small_bytes[2] +
                   kh1_gs_small_bytes[3];
        case C_GS_CLUTS: return kh1_pipes_clut_n;
        case C_GS_COPIES: return kh1_gsmem_cp_n;
        case C_GS_SNAP_PAGES: return kh1_gsmem_snap_pages;
        case C_VU0_TRANSLATED: return vu0_translated();
        case C_VU1_P17: return vu1_runs(17);
        case C_VU1_P19: return vu1_runs(19);
        case C_VU1_P20: return vu1_runs(20);
    }
    return 0;
}

static int ids[C_N];
static u32 last[C_N], kib_rem[C_N];
static int started; /* 1 counting, -1 off */

/* a total's change since last[c], last[c] moved on (the game thread only).  A total read lower than before (a
 * thread's two counts read between them, natobj's window line between its add and its zeroing) adds nothing and keeps
 * last: the count comes back once the total passes it, so a run's sum stays exact.  A byte total is given in KiB, the
 * remainder kept */
static u32 step(int c, u32 v) {
    u32 d = v - last[c];
    if ((s32)d < 0) return 0;
    last[c] = v;
    if (IS_KIB(c)) {
        d += kib_rem[c];
        kib_rem[c] = d & 1023;
        d >>= 10;
    }
    return d;
}

/* ---- the frames waiting for their GS worker's mark ----
 * pend_d[]: each frame's change of the game thread's counters, kept until the worker has passed the frame's mark (or
 * PEND_LAG frames have gone by, or the stop: then the worker's totals as they are).  wsnap[]: the worker's totals at
 * each mark, wtag[] its frame, wdone the last mark passed */
#define PEND_N 64u
#define PEND_LAG 32u
static u32 pend_d[PEND_N][C_N];
static u32 pend_lo, pend_hi; /* frames pend_lo .. pend_hi - 1 wait (frame numbers) */
static int marks;            /* a mark has been put: frames wait for theirs */
static volatile u32 wsnap[PEND_N][C_N], wtag[PEND_N], wdone;
static volatile int wdone_any;
u32 kh1_vita_perfcount_forced; /* frames counted with the worker's totals as they were (PEND_LAG, the stop) */

static void emit(u32 k, int live) {
    u32 s = k % PEND_N;
    int c, have;
    __sync_synchronize();
    have = !live && wtag[s] == k;
    for (c = 0; c < C_N; c++) {
        u32 d = pend_d[s][c];
        if (IS_W(c)) d = live ? step(c, total(c)) : have ? step(c, wsnap[s][c]) : 0;
        vpk_pc_add(ids[c], d);
    }
    vpk_pc_frame(k);
}

/* the frames whose marks the worker has passed, in order (a frame of several vblanks has its mark on its last one: the
 * others count no worker work); force: every frame left (the stop) */
static void drain(int force) {
    while (pend_lo != pend_hi) {
        u32 k = pend_lo;
        int done = wdone_any && (s32)(wdone - k) >= 0;
        if (!marks || done) emit(k, !marks);
        else if (force || pend_hi - k > PEND_LAG) {
            emit(k, 1);
            kh1_vita_perfcount_forced++;
        } else
            break;
        pend_lo++;
    }
}

/* after config.txt, before the worker threads (main.c main): the counters registered, the totals so far the baseline
 * (the boot's work before the first frame lands in frame 1).  The first frame starts it if main did not. */
void kh1_vita_perfcount_start(void) {
    VpkPerfcountConfig cfg = { 300, 0, kh1_vita_log };
    int c;
    if (started) return;
    if (!kh1_vita_perfcount) {
        started = -1;
        return;
    }
    vpk_pc_init(&cfg);
    for (c = 0; c < C_N; c++) {
        ids[c] = vpk_pc_register(names[c]);
        last[c] = total(c);
    }
    started = 1;
    kh1_vita_log("kh1-vita: perfcount=1: %d work counters, a vpk-perfcount line every 300 frames (docs/perfcount.md; "
                 "perfcount=0 turns them off)\n", C_N);
}

/* once a game frame, on the game thread (main.c vblank_tick): the work since the last frame, then the frame (now, or
 * once the GS worker has passed its mark) */
void kh1_vita_perfcount_frame(unsigned long frame) {
    u32 s;
    int c;
    if (started <= 0) {
        if (started < 0) return;
        kh1_vita_perfcount_start();
        if (started < 0) return;
    }
    if (pend_lo != pend_hi && (u32)frame != pend_hi) drain(1); /* (frames out of step: not expected) */
    if (pend_lo == pend_hi) pend_lo = pend_hi = (u32)frame;
    s = (u32)frame % PEND_N;
    for (c = 0; c < C_N; c++) pend_d[s][c] = IS_W(c) ? 0 : step(c, total(c));
    pend_hi = (u32)frame + 1;
    drain(0);
}

/* main.c put_frame, on the GS queue's producer (the game thread) after the frame's op: 1 to put the frame's mark */
int kh1_vita_perfcount_gs_put(void) {
    if (started <= 0) return 0;
    marks = 1;
    return 1;
}

/* the mark, on the GS worker once the frame's ops (its frame copy among them) are done: the worker's totals */
void kh1_vita_perfcount_gs_mark(unsigned long frame) {
    u32 s = (u32)frame % PEND_N;
    int c;
    for (c = 0; c < C_N; c++)
        if (IS_W(c)) wsnap[s][c] = total(c);
    wtag[s] = (u32)frame;
    __sync_synchronize();
    wdone = (u32)frame;
    wdone_any = 1;
}

/* the run's stop (main.c, before its `frames: stop` line, after the GS queue's sync): the frames counted since the
 * last line */
void kh1_vita_perfcount_flush(void) {
    if (started <= 0) return;
    drain(1);
    vpk_pc_flush();
}
