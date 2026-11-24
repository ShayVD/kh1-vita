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
 * the sample runs lands in the next frame's.  config.txt perfcount=0 turns the lines off (1, the default). */
#include "common.h"
#include "platform/gxmrec.h"
#include "platform/vu1.h"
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
void kh1_vita_log(const char *fmt, ...);                              /* main.c */

/* the counters, in the order of the line; the names stay the same across builds so runs compare (docs/perfcount.md) */
enum {
    C_DRAWS, C_VERTS, C_SCENES, C_VTX_KIB, C_ATTR_SETS, C_UNI_UPLOADS, C_TEX_UPLOADS, C_TEX_KIB, C_PROG_BINDS,
    C_PIPE_SETS, C_TGT_UPLOADS, C_CLUT_READBACKS, C_GS_STORES, C_GS_STORE_QW, C_VU1_RUNS, C_VU1_NATIVE, C_CD_READS,
    C_CD_SECTORS, C_VU1_KICKS, C_VU1_INTERP, C_PPP_STEPS, C_PPP_EFFECTS, C_PPP_PARTS, C_PPP_FFWD,
    C_PPP_FFWD_STEPS, C_GPU_GSREADS, C_N
};
static const char *const names[C_N] = {
    "draws", "verts", "scenes", "vtx.kib", "attr.sets", "uni.uploads", "tex.uploads", "tex.kib", "prog.binds",
    "pipe.sets", "tgt.uploads", "clut.readbacks", "gs.stores", "gs.store.qw", "vu1.runs", "vu1.native", "cd.reads",
    "cd.sectors", "vu1.kicks", "vu1.interp", "ppp.steps", "ppp.effects", "ppp.parts",
    "ppp.ffwd", "ppp.ffwd.steps", "gpu.gsreads"
};

static u32 pc_sum(int k) {
    u32 s = 0;
    int i;
    for (i = 0; i < KH1_PC_PASSES; i++) s += kh1_vita_pc[i][k];
    return s;
}

static u32 vu1_runs(void) { /* the VU1 programs started, each program's runs summed (vu1.c tr_runs) */
    u32 s = 0, us, runs, pairs;
    int i, num;
    for (i = 0; i < KH1_VU1_PROGS; i++)
        if (kh1_vu1_prog_stats(i, &num, &us, &runs, &pairs)) s += runs;
    return s;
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
        case C_VU1_RUNS: return vu1_runs();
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
    }
    return 0;
}

static int ids[C_N];
static u32 last[C_N];
static int started; /* 1 counting, -1 off */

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

/* once a game frame, on the game thread (main.c vblank_tick): the work since the last frame, then the frame */
void kh1_vita_perfcount_frame(unsigned long frame) {
    int c;
    if (started <= 0) {
        if (started < 0) return;
        kh1_vita_perfcount_start();
        if (started < 0) return;
    }
    for (c = 0; c < C_N; c++) {
        u32 v = total(c);
        vpk_pc_add(ids[c], v - last[c]);
        last[c] = v;
    }
    vpk_pc_frame((unsigned)frame);
}

/* the run's stop (main.c, before its `frames: stop` line): the frames counted since the last line */
void kh1_vita_perfcount_flush(void) {
    if (started > 0) vpk_pc_flush();
}
