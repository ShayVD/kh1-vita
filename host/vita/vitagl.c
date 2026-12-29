/* vitaGL implementation of the existing command stream. KH1Gxm* names are
 * recorder ABI names; this file submits graphics only through vitaGL APIs. */
#include <psp2/io/fcntl.h>
#include <psp2/kernel/dmac.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vitaGL.h>
#if defined(__ARM_NEON__) || defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include "common.h"
#include "gsmem.h"
#include "platform/blend.h"
#include "platform/deep_profile.h"
#include "platform/gxmrec.h"
#include "platform/natdraw.h"
#include "platform/palcache.h"
#include "platform/shadergen.h"
#include "platform/texcache.h"
#include "platform/texfmt.h"
#include "progkeys.h"
#include "vgl_pc.h"
#include "vgl_shader.h"
#include "vgl_ui.h"
#include "vita.h"
#include "gsqueue.h" /* waitprof */
#include "gsstore.h"

const u32 *kh1_pipes_frame_texels(s32 slot);
const u32 *kh1_pipes_frame_pal(s32 slot);
extern int kh1_pipes_snap;
/* #328 (config gsreadsrc=, default 1; 0 off, the readers as before; 2 the check mode; docs/target-uploads.md "Readers
 * answered from sources"): what this thread reads of GS memory is answered from the sources the frame copy's notes
 * name wherever every block it needs is noted, the copy neither read nor decoded into: an upload into a target's block
 * of any noted PSM and any mask (pendsrc took only whole CT32 ones), and a loose texture's rectangle noted in the PSM it
 * is read in (gsmem.c kh1_gsmem_snap_src_block / _src_rect).  2: each rectangle answered so is read from the copy as
 * well and compared (a block's decode is the copy's own snp_put, the same function on the same note: not compared).
 * kh1_vita_gsreads: 256-byte blocks of GS memory (the frame copy's bytes, or the live model's with no copy) this thread
 * still read, the perfcount counter gpu.gsreads; [k] by reader (0 uploads into targets, 1 loose textures); _src the
 * blocks answered from sources instead (pendsrc's among them) */
int kh1_vita_gsreadsrc = 1;
volatile u32 kh1_vita_gsreads, kh1_vita_gsreads_k[2], kh1_vita_gsreads_src, kh1_vita_gsreadsrc_checked,
    kh1_vita_gsreadsrc_bad;
int kh1_gsmem_snap_src_block(u32 b, u32 *out);
int kh1_gsmem_snap_src_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h, u32 *out, u32 stride);
/* 2026-12-09 (gsmem.h gsprov, config gsprov=, 0 the default): the blocks counted in kh1_vita_gsreads_k, each by its last
 * writer at the take (kh1_gsmem_snap_id[b][3]: 1 + its slot in kh1_gsmem_prov_key, 0 not known); the watchdog's gsprov
 * line names the largest */
volatile u32 kh1_vita_gsprov_n[2][KH1_GSPROV_N + 1];
#define GSPROV_BLK(k, b) \
    (kh1_gsmem_gsprov ? (void)kh1_vita_gsprov_n[k][kh1_gsmem_snap_id[(b) & 0x3FFF][3] % (KH1_GSPROV_N + 1)]++ : (void)0)
static void gs_read_block(u32 b, u32 *out) {
    kh1_vita_gsreads++;
    kh1_vita_gsreads_k[0]++;
    GSPROV_BLK(0, b);
    if (kh1_pipes_snap)
        kh1_gsmem_snap_read_block(b, out);
    else
        kh1_gsmem_read_block(b, out);
}
/* the blocks a rectangle of psm lies in (kh1_gsmem_addr's block sizes) */
static u32 gs_rect_blocks(u32 psm, u32 x, u32 y, u32 w, u32 h) {
    u32 bw = psm == KH1_PSMT4 ? 32 : psm == KH1_PSMT8 || (psm & 0xF) == 2 || (psm & 0xF) == 0xA ? 16 : 8,
        bh = psm == KH1_PSMT8 || psm == KH1_PSMT4 ? 16 : 8;
    return w && h ? ((x + w - 1) / bw - x / bw + 1) * ((y + h - 1) / bh - y / bh + 1) : 0;
}
/* 0.0.9: the vertex ring's copy into GPU memory (uncached LPDDR, ~860 MB/s in
 * 32-byte runs per native-plan.md) in 64-byte NEON runs, and its bytes for the
 * log's MB/s; pend_write's cost split, sampled 1 whole block in 32 (a timer
 * read costs ~0.68 us) */
volatile u32 kh1_vita_vcopy_kib, kh1_vita_pend_smp, kh1_vita_pend_smp_read_ns,
    kh1_vita_pend_smp_write_ns;
/* (0.0.9's 64-byte NEON copy measured ~124 MB/s against memcpy's ~210 on the
 * Vita: reverted in 0.0.11) */
/* (its callers are the loose textures': reader 1 of kh1_vita_gsreads) */
static int gs_read_rect(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h,
                        u32 *out, u32 stride) {
    u32 nb = gs_rect_blocks(psm, x, y, w, h);
    int r;
    kh1_gsmem_prov_cnt = kh1_gsmem_gsprov ? kh1_vita_gsprov_n[1] : 0; /* (srcany's blocks from the copy, by writer) */
    r = kh1_pipes_snap && kh1_vita_gsreadsrc ? kh1_gsmem_snap_src_rect(psm, bp, bw, x, y, w, h, out, stride) : 1;
    kh1_gsmem_prov_cnt = 0;
    if (!r) {
        u32 nc = kh1_gsmem_srcany_copied; /* (srcany: blocks of it read from the copy, not noted) */
        kh1_vita_gsreads_src += nb > nc ? nb - nc : 0;
        kh1_vita_gsreads += nc;
        kh1_vita_gsreads_k[1] += nc;
        if (kh1_vita_gsreadsrc == 2) { /* (check: the copy's answer, the notes decoded into it) */
            static u32 *chk;
            u32 r;
            if (!chk)
                chk = (u32 *)malloc(1024u * 1024u * 4u);
            if (chk && w <= 1024 && w * h <= 1024u * 1024u &&
                !kh1_gsmem_snap_read_rect(psm, bp, bw, x, y, w, h, chk, w)) {
                for (r = 0; r < h && !memcmp(out + r * stride, chk + r * w, w * 4); r++)
                    ;
                kh1_vita_gsreadsrc_checked++;
                if (r < h && kh1_vita_gsreadsrc_bad++ < 8)
                    kh1_vita_log("kh1-vgl: gsreadsrc check: rectangle psm %02x bp %04x bw %u at %u,%u %ux%u differs "
                                 "from the frame copy in row %u\n", psm, bp, bw, x, y, w, h, r);
            }
        }
        return 0;
    }
    kh1_vita_gsreads += nb;
    kh1_vita_gsreads_k[1] += nb;
    if (kh1_gsmem_gsprov && kh1_pipes_snap) kh1_gsmem_prov_rect(psm, bp, bw, x, y, w, h, kh1_vita_gsprov_n[1]);
    return kh1_pipes_snap
               ? kh1_gsmem_snap_read_rect(psm, bp, bw, x, y, w, h, out, stride)
               : kh1_gsmem_read_rect(psm, bp, bw, x, y, w, h, out, stride);
}
extern int kh1_gsq_gq; /* 2026-11-11 (stage 7, gsworker=0): the live model keyed by
                          its pages' content version, as gxm.c */
static u32 gs_tex_stamp(u32 lo, u32 hi) {
    return kh1_pipes_snap ? kh1_gsmem_snap_tex_ver(lo, hi)
           : kh1_gsq_gq   ? kh1_gsmem_tex_ver(lo, hi)
                          : kh1_gsmem_tex_stamp(lo, hi);
}
/* #195 (docs/gs-frame-op.md "Back to the copies"): which count gs_tex_stamp's number is from (1 the copy's takes, 2
 * the live pages' content versions, 3 their write stamps).  The three are unrelated counts, so a loose texture stamped
 * from one is never taken as current by a number from another: pipes.c gives the copies up (kh1_pipes_snap 0) when one
 * cannot be had and, since #195, takes them up again later */
static u32 gs_tex_src(void) {
    return kh1_pipes_snap ? 1 : kh1_gsq_gq ? 2 : 3;
}
static KH1GxmRec rec;
static u32 frames, draws, skipped, scenes, scene_no, finish_seen, gxm_frame_no;
static int ready, display = -1, fresh;
int kh1_vita_gxm_native_ok, kh1_vita_gxm_skin_ok;
int kh1_vita_gxm_lit_ok; /* 0.0.42: the lit variants (vertex.h KH1_VERT_LIT) compiled: natvb12 is off without them */
int kh1_vita_gxm_map_ok; /* 0.0.45: the map variants (vertex.h KH1_VERT_MAP): natvb3 is off without them */
extern int kh1_b3870_dbg; /* (#270 diagnostic: b3870mesh.c, config b3870dbg=; the PPP draws below logged with 32) */
/* #294 diagnostic bits, read once at kh1_vita_gxm_init (they overlap the W / model field 2048 and 32768 read from
 * b3870dbg >> 16: not with those) */
#define KH1_B3870_DBG_QUAD_CN 0x40000000u /* b3870dbg=1073741824: the PPP draws a fixed quad, corner from cn */
#define KH1_B3870_DBG_QUAD_IX 0x20000000u /* b3870dbg=536870912: the same, corner from the vertex index */
#define KH1_B3870_DBG_QUAD_IN 0x10000000u /* b3870dbg=268435456: the cn quad coloured by the corner's input tests */
#define KH1_B3870_DBG_QUAD_UM 0x08000000u /* b3870dbg=134217728: the cn quad coloured by the uniform row tests */
#define KH1_B3870_DBG_PPP_ZW1 0x04000000u /* b3870dbg=67108864: the real PPP shader with clip z 0.99 and w 1 */
#define KH1_B3870_DBG_QUAD_D1 0x02000000u /* b3870dbg=33554432: the cn quad coloured by the drop's cull / guard terms */
#define KH1_B3870_DBG_QUAD_D2 0x01000000u /* b3870dbg=16777216: the cn quad coloured by the z term / non-finite s */
#define KH1_B3870_DBG_QUAD_D3 0x00800000u /* b3870dbg=8388608: the cn quad coloured by P.xy, the w select, the divide */
#define KH1_B3870_DBG_PPP_GSAT 0x00400000u /* b3870dbg=4194304: the real PPP shader, its w selects without a comparison */
u32 kh1_vita_ppp_n[4];
char kh1_vita_ppp_s[3][640]; /* #270 diagnostic: PPP draws seen, from natvb, from the ring, their vertices */
/* #272 diagnostic (b3870dbg=32): the sampler the last SET_TEXTURE bound (its GL wrap and filter mode and the draw
 * state's KH1Sampler), and [2] above: the last GS path draw of the Dive's pedestal type-2 TEX0s, with its texcoords */
static KH1Sampler tm_smp;
u32 kh1_vita_ppp_h[2][2]; /* #272: PPP draws whose indices and vertices hash as at the payload (type 6, type 2: same, differ) */
u32 kh1_b3870_dbg_hash(const u8 *v, const u16 *ix, u32 n);
void *kh1_vita_dbg_palp;
static u32 tm_mode;
static int smp_str(char *o, int n, u32 mode, const KH1Sampler *s) {
    extern void *kh1_vita_dbg_palp;
    const u8 *pp = (const u8 *)kh1_vita_dbg_palp;
    u32 sum = 0, amax = 0, nz = 0, i, l = 0;
    if (pp) { /* (the bound palette's 256 entries: sum of RGB, the largest alpha, the entries not 0) */
        for (i = 0; i < 256; i++) {
            sum += pp[4 * i] + pp[4 * i + 1] + pp[4 * i + 2];
            amax = pp[4 * i + 3] > amax ? pp[4 * i + 3] : amax;
            nz += (pp[4 * i] | pp[4 * i + 1] | pp[4 * i + 2] | pp[4 * i + 3]) != 0;
        }
        l = (u32)snprintf(o, n, " palp %p rgbsum %u amax %u nz %u ", (void *)pp, sum, amax, nz);
        if ((int)l >= n) return n;
        o += l, n -= (int)l;
    }
    return (int)l + snprintf(o, n, "wrap %s/%s %s u wm%u a%u sh%u t%u %u..%u n%u v wm%u a%u sh%u t%u %u..%u n%u",
                    mode & 2 ? "rep" : "clamp", mode & 4 ? "rep" : "clamp", mode & 1 ? "lin" : "near", s->u.wm, s->u.addr,
                    s->u.shader, s->u.tile, s->u.lo, s->u.hi, s->u.n, s->v.wm, s->v.addr, s->v.shader, s->v.tile, s->v.lo,
                    s->v.hi, s->v.n);
}
int kh1_vita_gxm_ppp_ok; /* 2026-11-17: the PPP flag-4 variant (vertex.h KH1_VERT_PPP): b3870gpu is off without it */
int kh1_vita_gxm_sk5_ok; /* 2026-11-12: the five-bone variants (vertex.h KH1_VERT_SKIN5): natvb13b5 is off without them */
/* config.txt's shadertest / shacc_ext / shacc_restart are gxm.c's (SceShaccCg);
 * vitaGL ignores them */
int kh1_vita_shadertest, kh1_vita_shacc_ext = 1, kh1_vita_shacc_restart;
extern int kh1_vita_shaderlog; /* main.c */
int kh1_vita_present_direct = 1, kh1_vita_pendgpu = 1;
u32 kh1_vita_natvb_mb = 24, kh1_vita_natvb_draws; /* (2026-11-20: 24, was 16, as gxm.c: natobj's 5 MiB reserve
                                                  * (natobjmb) needs an arena over 4 times its size, natobj.c
                                                  * kh1_natobj_reserve; with 16 natobj=2 had no reserve at all) */
u32 kh1_vita_shot_first, kh1_vita_shot_step = 250, kh1_vita_shot_count = 1;
volatile u32 kh1_vita_us_gpu, kh1_vita_us_part[5], kh1_vita_us_finish,
    kh1_vita_finishes;
/* 0.0.22: the frame's commands by recorder operation (time, count), the scenes
 * by target kind (from their begin to their end on this thread: the submission
 * of that pass), the texture bytes converted */
volatile u32 kh1_vita_op_us[KH1_GXM_OPS], kh1_vita_op_n[KH1_GXM_OPS],
    kh1_vita_rt_us[8], kh1_vita_rt_n[8], kh1_vita_rt_draws[8], kh1_vita_tex_kib;
volatile u32 kh1_vita_us_finish_at[4], kh1_vita_finishes_at[4],
    kh1_vita_scene_waits;
volatile u32 kh1_vita_pend_in, kh1_vita_pend_out, kh1_vita_pend_nowait;
volatile u32 kh1_vita_pend_us, kh1_vita_pend_us_start, kh1_vita_pend_rt[8],
    kh1_vita_pend_full;
volatile u32 kh1_vita_put_n, kh1_vita_put_blocks;
int kh1_vita_gputime;
/* #434 (config passinfo=1, a diagnostic, 0 the default; docs/emulation-map.md "GPU time by pass"): what each pass draws,
 * for the watchdog's `passinfo` line (keys_gpu.c), so a window whose GPU takes ~50 ms a picture with few draws (Destiny
 * Islands' rooms 7 and 8 on 0.8.303) names the pass and the kind of work.  By target kind (KH1_RT_*, 7 the rest):
 * [PI_SCENES] scenes, [PI_RTMAIN] of them on a target whose colour vitaGL placed in main memory, not CDRAM;
 * [PI_DRAWS] draws, [PI_NAT] of them by the GPU's transform (no screen box known), [PI_BLEND] blended, [PI_FULL] the
 * screen-space ones whose box covers 90% of the target or more; [PI_TEXV] / [PI_TEXM] / [PI_TEXT] textured draws
 * whose texture is in CDRAM / main memory / not known; [PI_FETCH] draws whose shader reads the target (a frame read),
 * [PI_DISCARD] with a discard (the GPU's hidden-surface removal cannot drop what they cover), [PI_TGTTEX] sampling a
 * target or its snapshot; [PI_W] x [PI_H] the last target's size (pixels).
 * kh1_vita_pi_px: the screen-space draws' boxes (cut to the scissor) in pixels: [0] all, [1] blended, [2] textured
 * from main memory.  Each draw reads the bound texture's address (vglGetTexDataPointer, vitaGL's
 * vgl_mem_get_type_by_addr) and each screen-space draw its vertices: a little GPU-thread time, so opt-in */
int kh1_vita_passinfo;
enum { PI_SCENES, PI_RTMAIN, PI_DRAWS, PI_NAT, PI_BLEND, PI_FULL, PI_TEXV, PI_TEXM, PI_TEXT, PI_FETCH, PI_DISCARD, PI_TGTTEX,
       PI_W, PI_H, PI_N };
volatile u32 kh1_vita_pi_n[8][PI_N];
typedef char kh1_pi_n_is_14[PI_N == 14 ? 1 : -1]; /* (keys_gpu.c's passinfo line reads 14) */
volatile unsigned long long kh1_vita_pi_px[8][3];
u32 kh1_vita_tgt_main; /* (always counted) targets made whose colour vitaGL placed in main memory: the first 16 logged */
extern vglMemType vgl_mem_get_type_by_addr(void *addr); /* (vitaGL's utils/mem_utils.c) */
static int pi_main(const void *p) { /* 1 in main memory, 0 in CDRAM */
    return p && vgl_mem_get_type_by_addr((void *)p) != VGL_MEM_VRAM;
}
/* 2026-11-13 (config subtime=1, opt-in: a timer read at each step's end, ~0.7 us each, so the draws' steps cost more
 * than they do unmeasured): the submit's time by step, for the watchdog's `submit steps` line.  st(b) charges the time
 * since the last mark to step b */
enum {
    ST_REC, ST_FINISH, ST_PUBLISH, ST_PEND0, ST_VCOPY,
    ST_BEGIN_PEND, ST_BEGIN_FB, ST_BEGIN_DEPTH, ST_BEGIN_STATE, ST_END_FLUSH,
    ST_RB_PEND, ST_RB_WAIT, ST_RB_READ, ST_TU,
    ST_TEX_PEND, ST_TEX_SNAP, ST_TEX_BIND, ST_TEX_PARAM,
    ST_DRAW_CHECK, ST_DRAW_PROG, ST_DRAW_PIPE, ST_DRAW_TEXBIND, ST_DRAW_UNI, ST_DRAW_MAT, ST_DRAW_ATTR,
    ST_DRAW_FIRST, ST_DRAW_NAT, ST_DRAW_RING, ST_PROGRAMS, ST_OTHER, ST_TAIL, ST_N
};
const char *const kh1_vita_st_name[ST_N] = {
    "the call list", "frame-start wait", "natvb publish", "frame-start target uploads", "vertex copy",
    "begin: target uploads", "begin: bind framebuffer", "begin: bind depth", "begin: state", "end: flush",
    "CLUT readback: target uploads", "CLUT readback: wait", "CLUT readback: read", "target upload: block list",
    "texture: target uploads", "texture: snapshot", "texture: bind and palette", "texture: modes",
    "draw: checks", "draw: program", "draw: pipeline state", "draw: texture bind", "draw: uniforms", "draw: matrices",
    "draw: attributes", "draw: a scene's first GL draw", "draw: native GL draw", "draw: ring GL draw",
    "programs op", "other ops", "frame end"
};
const u32 kh1_vita_st_count = ST_N;
/* 2026-11-14: the submit by pass.  kh1_vita_pc: each pass kind's GL work in counts (row 8: outside any scene), always
 * counted (an increment each); kh1_vita_stp_us: subtime=1's steps charged to the pass they ran in.  The watchdog prints
 * both with subtime=1 (`pass` lines) */
/* (the PC_* columns: vgl_pc.h, read by perfcount.c too) */
const char *const kh1_vita_pc_name[PC_N] = {
    "scenes", "draws", "vertices", "program switches", "pipeline sets", "stencil sets", "cull sets", "texture ops",
    "texture mode sets", "uniforms set", "kept", "matrix sets", "kept", "draws with a uniform upload", "attribute sets",
    "upload blocks written", "CLUT readbacks", "target uploads", "no depth load", "no depth store", "flushes inside"
};
const u32 kh1_vita_pc_count = PC_N;
volatile u32 kh1_vita_pc[KH1_PC_PASSES][PC_N], kh1_vita_stp_us[9][ST_N];
static u32 st_pass = 8;
#define PC(x) (kh1_vita_pc[st_pass][x]++)
int kh1_vita_subtime;
volatile u32 kh1_vita_rbs_us[KH1_GXM_OPS], kh1_vita_rbs_n[KH1_GXM_OPS];
/* natrb-10 (docs/native-rb.md step 3): the texture sets in natobj's forms by their way: [0] nothing bound, [1] a target's
 * picture, [2] a cache slot's texture, [3] a loose texture (loose_texture: GS memory read and compared), [4] of them with a
 * palette pointer set, [5] with the parameters set (texp missed); kh1_vita_rbt_us: the same ways' us */
volatile u32 kh1_vita_rbt_n[6], kh1_vita_rbt_us[4];
static u8 rbt_way, rbt_pal, rbt_par; /* 2026-12-02 (docs/native-rb.md, rbprof): natobj's submit by op */
volatile u32 kh1_vita_st_us[ST_N], kh1_vita_st_n[ST_N];
static SceUInt64 st_t;
static inline void st_mark(void) {
    if (kh1_vita_subtime) st_t = sceKernelGetProcessTimeWide();
}
static inline void st(int b) {
    if (kh1_vita_subtime) {
        SceUInt64 n = sceKernelGetProcessTimeWide();
        kh1_vita_st_us[b] += (u32)(n - st_t);
        kh1_vita_stp_us[st_pass][b] += (u32)(n - st_t);
        kh1_vita_st_n[b]++;
        st_t = n;
    }
}
volatile u32 kh1_vita_gt_us[KH1_GT_KINDS], kh1_vita_gt_n[KH1_GT_KINDS],
    kh1_vita_gt_small_us, kh1_vita_gt_small_n, kh1_vita_gt_polls;
/* 0.0.14 (gputime=1): the GPU's busy time, polled every 0.5 ms: busy while the
 * last scene submitted has not written its fence (vitaGL's query_fence), so the
 * time the GPU had work queued.  Into the "?" kind of the gpu time line */
volatile u32 kh1_vita_gpu_busy_us;
/* 2026-11-12 (gputime=1 on vitaGL, docs/destiny-islands-live-views-0.0.107.md): each scene the recorder ends
 * (KH1_GXM_END_SCENE's glFlush) is tagged by the scene fence it got (vglGetSceneFence) with its target kind and
 * submit time; the poll below sees the fences complete and charges each the time from max(the previous completion,
 * its submit) to the poll that saw it done, into kh1_vita_gt_us[kind] (the `gpu time:` line).  Scenes vitaGL ends on
 * its own (a framebuffer change) have no tag: the "?" kind.  Several fences done in one poll get the interval split
 * evenly (gt_lumped counts them): the split is approximate below the poll period */
#define GT_RING 1024
static volatile u32 gt_fence[GT_RING], gt_kind[GT_RING], gt_draws[GT_RING];
static volatile SceUInt64 gt_submit[GT_RING];
volatile u32 kh1_vita_gt_lumped;
/* #434: each kind's longest scene since the watchdog's last gpu time line (which clears them), and its draws */
volatile u32 kh1_vita_gt_max_us[KH1_GT_KINDS], kh1_vita_gt_max_draws[KH1_GT_KINDS];
static void gt_tag(u32 kind, u32 draws, SceUInt64 t) {
    u32 f = vglGetSceneFence(), k = f & (GT_RING - 1);
    gt_kind[k] = kind < KH1_GT_KINDS - 1 ? kind : KH1_GT_KINDS - 2;
    gt_draws[k] = draws;
    gt_submit[k] = t;
    gt_fence[k] = f; /* (last: the poll matches the fence before reading the rest) */
}
int kh1_vita_gputime_thread(unsigned int a, void *p) {
    SceUInt64 last = sceKernelGetProcessTimeWide(), prev_done = last;
    u32 done = 0, started = 0;
    (void)a;
    (void)p;
    for (;;) {
        SceUInt64 now;
        u32 n, f, cur;
        sceKernelDelayThread(100);
        now = sceKernelGetProcessTimeWide();
        if (!ready) {
            last = now;
            continue;
        }
        cur = vglGetSceneFence();
        if (!started) {
            done = cur;
            prev_done = now;
            started = 1;
        }
        if (!vglSceneFenceDone(cur))
            kh1_vita_gpu_busy_us += (u32)(now - last);
        for (n = 0; (s32)(cur - (done + n)) > 0 && vglSceneFenceDone(done + n + 1) && n < GT_RING; n++)
            ;
        if (n) {
            SceUInt64 start = prev_done, span;
            u32 k0 = (done + 1) & (GT_RING - 1);
            if (gt_fence[k0] == done + 1 && gt_submit[k0] > start)
                start = gt_submit[k0];
            span = now > start ? now - start : 0;
            if (n > 1)
                kh1_vita_gt_lumped += n;
            for (f = done + 1; f != done + n + 1; f++) {
                u32 k = f & (GT_RING - 1), kind = gt_fence[k] == f ? gt_kind[k] : KH1_GT_KINDS - 1;
                u32 us = (u32)(span / n);
                kh1_vita_gt_us[kind] += us;
                kh1_vita_gt_n[kind]++;
                if (us > kh1_vita_gt_max_us[kind] && n == 1) { /* #434: the window's longest scene of the kind (one
                                                                * seen done alone: a lumped split is no scene's own) */
                    kh1_vita_gt_max_us[kind] = us;
                    kh1_vita_gt_max_draws[kind] = gt_fence[k] == f ? gt_draws[k] : 0;
                }
                if (gt_fence[k] == f && gt_draws[k] <= 2) {
                    kh1_vita_gt_small_us += us;
                    kh1_vita_gt_small_n++;
                }
            }
            done += n;
            prev_done = now;
        }
        kh1_vita_gt_polls++;
        last = now;
    }
    return 0;
}

/* sc (0.0.14): the target's resolution scale (rscale= for the view's targets,
 * else 1; 0 read as 1) */
typedef struct {
    u32 w, h, stride, rt, fbp, fbw, used;
    u8 *mem;
    u8 pend, drawn;
    GLuint texture, fbo;
    f32 sc;
    u32 wver; /* 0.0.23: bumped by every write into its pixels (a scene, an
                 upload, a blit): rbcache's key */
    u32 wused; /* 0.0.23: the last scene that drew into it (used also counts the
                  scenes that sampled it) */
    u32 ndraw; /* 0.0.32: the draws into it (snapshot reuse: with wver, nothing
                  wrote it since) */
    u8 ram;    /* 2026-12-15 (cmdbuf.c shatlas): the shadow copies' atlas, its texels in main RAM (vglAlloc) */
    u32 rh;    /* (the atlas) its regions' height */
    u32 palu;  /* #498: the last scene that drew a palette from its pixels (rbg_make) */
    u32 pres, pres_at; /* #510: vitaGL's fence of the last present that sampled it (0: none), and scene_no then */
} Target;
extern f32 kh1_render_scale;
static Target tgt[KH1_CMD_TARGETS], shown;
/* 2026-12-06 (snapsize=, docs/target-snapshots.md): the snapshot a sampled target is copied into, one of SNAP_N kept
 * by the source's size (snap_pick); `snapshot' names the one picked last */
#define SNAP_N 4
static struct SnapEnt {
    Target t;
    const Target *src; /* snapreuse: the source the copy holds, as it was (mem, wver, ndraw, w, h) */
    const void *mem;
    u32 wver, ndraw, w, h, last;
} snaps[SNAP_N];
static struct SnapEnt *snap_cur = &snaps[0];
#define snapshot (snap_cur->t)
/* 2026-11-14 (config dls=, default 1; 0 = every scene loads and stores its depth and stencil, as vitaGL's
 * STORE_DEPTH_STENCIL build does): a scene's depth load and store chosen from the recorder's dload / dstore, as the
 * GXM backend chose them (gxm.c), through the fork's vglSharedDepthLoadStoreKH1.  A scene on the spare buffer (no depth,
 * or depth it neither loads nor stores) loads nothing and stores nothing; a scene on a GS depth buffer that the
 * recorder says no later pass reads stores nothing.  A scene that stores still loads (the recorder's DONT_CARE covers a
 * pass that writes depth without testing it, and its store would then write the background over the rest).  A scene
 * that may be ended and continued before its END_SCENE (a CLUT readback, a target sampled, DATE's set-up: each may
 * flush) keeps its store, and vitaGL loads for the continuation.  dls_broken counts scenes begun with no store that
 * were flushed before their end all the same (never, if the scan at the scene's begin is complete) */
#ifndef VGL_KH1_DEPTH_LOADSTORE /* a vitaGL without the function (the fork before its kh1-depth-loadstore): as dls=0 */
#define vglSharedDepthLoadStoreKH1(group, load, store) ((void)0)
#define KH1_DLS_HAVE 0
#else
#define KH1_DLS_HAVE 1
#endif
const int kh1_vita_dls_have = KH1_DLS_HAVE;
int kh1_vita_dls = KH1_DLS_HAVE;
volatile u32 kh1_vita_dls_scenes, kh1_vita_dls_noload, kh1_vita_dls_nostore, kh1_vita_dls_broken;
/* #222 (config dlsro=, default 1; 0 = as dls alone; docs/disney-castle-gpu.md): a scene that loads its depth and
 * stencil (the recorder's LOAD) and none of whose draws writes them (no pipeline with its Z write on, no DATE clear or
 * set-up: stencil modes 2 / 3) stores nothing either, even when a later pass reads that depth: the buffer in memory
 * still holds what the scene loaded.  Disney Castle's shadow chains end the 3D target's scene up to five times a
 * picture for one shadow draw each (off-screen -> slot capture -> 1 draw on the 3D target), and each such scene loaded
 * and stored the 678 x 384 depth buffer.  A scene that ends past the frame's list (OPEN) keeps its store.  dls_ro
 * counts the scenes whose store this left out */
int kh1_vita_dlsro = 1;
volatile u32 kh1_vita_dls_ro;
/* #256 (gxmrec.c shring; config.txt shring=, read here: 1 the default, 0 off; docs/disney-castle-gpu.md): the shadow
 * chains' sprites drawn in one scene of the 3D target, each sampling a copy of its chain's slot capture.  This backend
 * draws the copies (a DRAW with keep 2: its six vertices are kh1_gxm_shring_v[slot]) */
#define SHR_MAX 4   /* gxmrec.c KH1_GXM_SHRING_MAX */
#define SHR_WHYS 20 /* gxmrec.c KH1_GXM_SHRING_WHYS */
extern int kh1_gxm_shring, kh1_gxm_shring_on;
extern u32 kh1_gxm_shring_frames, kh1_gxm_shring_copies, kh1_gxm_shring_cut, kh1_gxm_shring_whyn[SHR_WHYS];
extern KH1GpuVert kh1_gxm_shring_v[SHR_MAX][6];
static void shring_config(void) { /* (main.c's parser hands the key to the menu's, which ignores it) */
    FILE *f = fopen("ux0:data/kh1/config.txt", "r");
    char line[160];
    if (!f) return;
    while (fgets(line, sizeof line, f))
        if (!strncmp(line, "shring=", 7)) kh1_gxm_shring = atoi(line + 7);
    fclose(f);
}
/* one line every 600 GPU frames while shring is on: frames joined, copies drawn, 3D scenes left out, and the frames
 * left alone by each check (gxmrec.c shr_plan: 2 is the usual, fewer than two captures) */
static void shring_line(void) {
    static u32 n, f0, c0, s0, w0[SHR_WHYS];
    char wl[160];
    u32 w, m = 0;
    if (!kh1_gxm_shring || ++n % 600) return;
    wl[0] = 0;
    for (w = 0; w < SHR_WHYS; w++) {
        if (kh1_gxm_shring_whyn[w] != w0[w] && m < 8) {
            snprintf(wl + strlen(wl), sizeof wl - strlen(wl), " %u x%u", w, kh1_gxm_shring_whyn[w] - w0[w]);
            m++;
        }
        w0[w] = kh1_gxm_shring_whyn[w];
    }
    kh1_vita_log("kh1-vgl: shring=%d: %u frames with the shadow chains' sprites in one 3D scene, %u slot copies, %u 3D "
                 "scenes left out (last 600 GPU frames); frames left alone by check:%s\n",
                 kh1_gxm_shring, kh1_gxm_shring_frames - f0, kh1_gxm_shring_copies - c0, kh1_gxm_shring_cut - s0, m ? wl : " none");
    f0 = kh1_gxm_shring_frames;
    c0 = kh1_gxm_shring_copies;
    s0 = kh1_gxm_shring_cut;
}
static int scene_nostore;
static void scene_break(void) { /* the open scene (if one) is about to be flushed before its END_SCENE */
    if (scene_nostore)
        kh1_vita_dls_broken++, scene_nostore = 0;
    if (st_pass != 8)
        PC(PC_FLUSH);
}
static int scene_done(u32 n);
/* #498 (config rbgsrc=, default 1; 0: not marked, as before; docs/gs-clut-readback.md "rbgsrc"): rbg_make's scene samples
 * its source target, so the target is marked as used by it (Target.used) like any target a draw samples.  Unmarked, a
 * CPU write into the target waited for the target's own last scene alone and could land before the GPU drew the palette.
 * pal_after is called before such a write, with rbgsrc=0 too: [0] the writes with no scene of the target's own since the
 * palette's, [1] those whose palette was not drawn yet (rbgsrc=1: they wait; 0: the race) */
int kh1_vita_rbgsrc = 1;
volatile u32 kh1_vita_rbgsrc_n[2], kh1_vita_rbgsrc_gpu, kh1_vita_rbgsrc_us; /* (gpu: pendgpu's copy scene in place of a wait) */
extern volatile u32 kh1_vita_game_frame; /* main.c */
static int pal_after(const Target *t, const char *how) {
    static u32 said;
    if (!t->palu || t->palu < t->used)
        return 0;
    kh1_vita_rbgsrc_n[0]++;
    if (scene_done(t->palu))
        return 0;
    kh1_vita_rbgsrc_n[1]++;
    if (said++ < 8)
        kh1_vita_log("kh1-vgl: rbgsrc=%d: game frame %u: %s writes into a target (rt %u, fbp %03x) whose palette the GPU has "
                     "not drawn yet\n", kh1_vita_rbgsrc, kh1_vita_game_frame, how, t->rt, t->fbp);
    return 1;
}
/* #510 (config presuse=, default 1; 0: not waited for, as before; docs/gs-clut-readback.md "presuse"): the present
 * (kh1_vita_gxm_present) samples the display target in the screen's own scene, submitted after the target's last scene
 * and without a scene number, so a CPU write into the target in the next frame waited for the target's own scene alone
 * and could land before the GPU had drawn the present.  pres_wait is called before such a write, with 0 too: [0] the
 * writes with no scene of the target's own since the present, [1] those whose present was not drawn yet (1: they wait
 * for its fence; 0: the race).  No scene number is taken: a reader of the target, or a frame's start, waits no longer
 * than before */
int kh1_vita_presuse = 1;
volatile u32 kh1_vita_presuse_n[2], kh1_vita_presuse_gpu, kh1_vita_presuse_us; /* (gpu: pendgpu's copy scene, no wait) */
static Target *pres_new; /* presented, its scene's fence not known yet (display.c's swap ends the scene) */
static void pres_fence(void) { /* the first thing a frame does, before any scene of its own */
    if (!pres_new)
        return;
    pres_new->pres = vglGetSceneFence();
    pres_new->pres_at = scene_no;
    pres_new = 0;
}
static int pres_last(const Target *t) { /* the present is the target's last use */
    return t->pres && (int)(t->used - t->pres_at) <= 0;
}
static int pres_pending(const Target *t) { return pres_last(t) && !vglSceneFenceDone(t->pres); }
static void pres_wait(const Target *t, const char *how) {
    static u32 said;
    SceUInt64 t0;
    u32 us;
    if (!pres_last(t))
        return;
    kh1_vita_presuse_n[0]++;
    if (!pres_pending(t))
        return;
    kh1_vita_presuse_n[1]++;
    if (said++ < 8)
        kh1_vita_log("kh1-vgl: presuse=%d: game frame %u: %s writes into a target (rt %u, fbp %03x) whose present the GPU has "
                     "not drawn yet\n", kh1_vita_presuse, kh1_vita_game_frame, how, t->rt, t->fbp);
    if (!kh1_vita_presuse)
        return;
    t0 = sceKernelGetProcessTimeWide();
    vglWaitSceneFence(t->pres);
    us = (u32)(sceKernelGetProcessTimeWide() - t0);
    kh1_vita_presuse_us += us;
    kh1_vita_scene_waits++;
    kh1_vita_us_finish += us;
    kh1_vita_finishes++;
    kh1_vita_us_finish_at[1] += us;
    kh1_vita_finishes_at[1]++;
    if (kh1_wp_on)
        kh1_wp_wait(-1, KH1_WP_GPUHW + 1, 0, (u32)t0, (u32)t0 + us, us);
}
static void finish_at(int at) {
    SceUInt64 t = sceKernelGetProcessTimeWide();
    scene_break();
    glFinish();
    finish_seen = scene_no;
    u32 us = (u32)(sceKernelGetProcessTimeWide() - t);
    kh1_vita_us_finish += us;
    kh1_vita_finishes++;
    kh1_vita_us_finish_at[at] += us;
    kh1_vita_finishes_at[at]++;
    if (kh1_wp_on)
        kh1_wp_wait(-1, KH1_WP_GPUHW + at, 0, (u32)t, (u32)t + us, us);
}
/* Per-scene fences (the legacy backend's session 151 notifications): each
 * backend scene number maps to the vitaGL scene fence that covers it, so a CLUT
 * readback, blit or upload waits for the scene that drew its target, not for
 * every 3D scene in flight. */
#define FENCE_RING 4096u
static u32 scene_fence[FENCE_RING], fenced_to;
static void fence_scenes(void) {
    u32 f = vglGetSceneFence(), n;
    if (scene_no - fenced_to >= FENCE_RING)
        fenced_to = scene_no - FENCE_RING + 1;
    for (n = fenced_to + 1; (int)(scene_no - n) >= 0; n++)
        scene_fence[n % FENCE_RING] = f;
    fenced_to = scene_no;
}
static int scene_done(u32 n) {
    if (n <= finish_seen)
        return 1;
    if (n > fenced_to || fenced_to - n >= FENCE_RING)
        return 0;
    if (!vglSceneFenceDone(scene_fence[n % FENCE_RING]))
        return 0;
    return 1;
}
static void wait_scene(u32 n, int at) {
    SceUInt64 t;
    u32 us;
    if (scene_done(n))
        return;
    kh1_vita_scene_waits++;
    if (n > fenced_to) {
        scene_break();
        glFlush();
        fence_scenes();
    }
    if (fenced_to - n >= FENCE_RING) {
        finish_at(at);
        return;
    }
    t = sceKernelGetProcessTimeWide();
    vglWaitSceneFence(scene_fence[n % FENCE_RING]);
    us = (u32)(sceKernelGetProcessTimeWide() - t);
    kh1_vita_us_finish += us;
    kh1_vita_finishes++;
    kh1_vita_us_finish_at[at] += us;
    kh1_vita_finishes_at[at]++;
    if (kh1_wp_on)
        kh1_wp_wait(-1, KH1_WP_GPUHW + at, 0, (u32)t, (u32)t + us, us);
}
/* 2026-11-15 (config framewait=, default 0; 1 = a glFinish at each frame's start, as before; docs/first-district-gpu.md).
 * The frame op began with a wait for every scene of the frame before, so that it could write the vertex ring, the
 * palettes, the textures and the targets again.  In Traverse Town's First District that wait is 6-8 ms of each picture
 * (0.6.0: 407 ms of a 2 s window): the GPU needs ~29 ms from the 3D scene's hand-over to the display copy's end, the
 * GPU thread hands the 3D scene over ~10 ms into a submit of ~17 and records the next frame in ~16, so it stood still
 * until the GPU was through while the GPU had stood still for the first 10 ms of the submit.  A CPU cut on the GPU
 * thread only made the wait longer (PRs #83, #85, #86).
 * With 0 the frame before may still be drawing while this one is submitted (never the one before that: its last scene
 * is waited for, which is normally long done).  What the wait protected is protected piece by piece:
 *   - the vertex ring: two buffers, taken in turn (the one this frame fills was last read by the frame before last);
 *   - natvb's hand-over number (kh1_natvb_publish: the GPU is done with that frame's entries) is the frame's whose
 *     scenes are known done: the frame before when it is, else the one before that;
 *   - a palette slot filled: a wait for the last scene whose draws bound it, when that scene is the frame before's
 *     (pal_used; neither cache refills an entry a draw of the same frame uses, cmdbuf.h);
 *   - a texture stored or a tile texture made (TEX_UPLOAD, a loose texture, regtile): need_idle, a wait for the frame
 *     before's last scene (what the frame-start wait gave);
 *   - a target's pixels written by the CPU: the wait pend_flush_sel always made for the target's last scene, or, at a
 *     scene's begin, the GPU's own copy from a staging target (pendgpu: no wait); the staging targets are a ring of 8 a
 *     target (3 before: two flushes a picture came back to one the frame before still read);
 *   - CLUT readbacks, blits, snapshots, stores, the shots and a target made again wait for their own scenes, as before.
 * The counters: the waits left at the frame's start (the gpu waits line's first figure), and need_idle's by reason */
int kh1_vita_framewait = 0;
volatile u32 kh1_vita_fw_waits[4], kh1_vita_fw_us[4], kh1_vita_fw_inflight, kh1_vita_fw_frames;
static u32 frame_last[2]; /* the last scene of the frame before, and of the one before that */
static u32 frame_seq[2];  /* and natvb's hand-over number each of those two frames carried (KH1CmdRec.xseq) */
static int prev_idle;     /* the frame before's scenes are known done */
static void need_idle(int why) { /* why: 0 a palette, 1 a texture, 2 a tile texture, 3 other */
    SceUInt64 t;
    if (prev_idle)
        return;
    if (!scene_done(frame_last[0])) {
        t = sceKernelGetProcessTimeWide();
        wait_scene(frame_last[0], 0);
        kh1_vita_fw_us[why] += (u32)(sceKernelGetProcessTimeWide() - t);
        kh1_vita_fw_waits[why]++;
    }
    prev_idle = 1;
}
/* 0.0.96 (config texpcache=, default 1): the filter and wrap modes last set on each of the port's GL textures, so a
 * texture bound again with the same ones skips SET_TEXTURE's four glTexParameteri.  vitaGL resets a texture's modes
 * only when it is made (vglInitLinearTexture), and the port binds only textures it made here, so an entry is cleared
 * at each glGenTextures below.  texpcache=0 sets them at every bind, as before */
int kh1_vita_texpcache = 1;
u32 kh1_vita_texp_set, kh1_vita_texp_kept;
#define TEXP_N 4096
static struct {
    GLuint id;
    u8 mode; /* 1 linear, 2 wrap s, 4 wrap t; 0x80 known */
} texp[TEXP_N];
static void texp_forget(GLuint id) {
    if (texp[id & (TEXP_N - 1)].id == id) texp[id & (TEXP_N - 1)].mode = 0;
}
/* 2026-11-22 (docs/vita-gpu-memory-stalls.md): a GPU allocation the port did not get gives back what it can (gpu_shed,
 * gpushed=) */
static void gpu_shed(void);
/* #435 (cdramprof, texarena; below): the owners of CDRAM's blocks, a creation and free counted */
enum { CK_CACHE, CK_KTEX, CK_TILE, CK_LOOSE, CK_TARGET, CK_PORT, CK_ARENA, CK_VGL, CK_N };
static void cp_alloc(const void *p, int kind, u32 bytes);
static void cp_free(const void *p);
extern int kh1_vita_rtscenes(void); /* vgl_ui.c: rtscenes= */
/* the scenes a frame the next new FBO's render target is made for, as vitaGL was last told (0: not yet by this file) */
static int rts_now;
static void rts_set(int n) {
    if (n == rts_now) return;
    vglSetupRenderTargetScenesNum(1, (uint8_t)n);
    rts_now = n;
}
/* #530 (docs/vita-main-memory.md): can GXM make the render target of a new w x h target?  vitaGL makes it at the target's
 * first scene and looks at no error: with no main memory left it went on without a scene, and the next draw's uniforms
 * were written to address 0 (the crash at a save point, 0.8.317).  So one is made here, as vitaGL will make it, and given
 * back; when there is no memory for rtscenes scenes a frame, one scene a frame is tried (slower: GXM then waits between
 * the target's scenes).  0: neither, and the caller makes no target, as when its pixels found no memory.  rtfail=N, a test
 * switch: from GPU frame N on every try fails, but a one-scene one with rtfail=-N */
int kh1_vita_rtfail;
u32 kh1_vita_rt_fewer, kh1_vita_rt_none;
static int rt_fits(u32 w, u32 h) {
    SceGxmRenderTargetParams p;
    SceGxmRenderTarget *rt = 0;
    int n, r;
    if (!rts_now) rts_set(kh1_vita_rtscenes());
    for (n = rts_now;; n = 1) {
        memset(&p, 0, sizeof p);
        p.width = (uint16_t)w;
        p.height = (uint16_t)h;
        p.scenesPerFrame = (uint16_t)n;
        p.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
        p.driverMemBlock = -1;
        if (kh1_vita_rtfail && gxm_frame_no >= (u32)(kh1_vita_rtfail < 0 ? -kh1_vita_rtfail : kh1_vita_rtfail) &&
            (kh1_vita_rtfail > 0 || n > 1))
            r = -1;
        else if ((r = sceGxmCreateRenderTarget(&p, &rt)) >= 0) {
            sceGxmDestroyRenderTarget(rt);
            if (n != rts_now) {
                if (kh1_vita_rt_fewer++ < 16)
                    kh1_vita_log("kh1-vgl: main memory is short: the render target of a %u x %u target is made for one "
                                 "scene a frame, not %d\n", w, h, rts_now);
                rts_set(n);
            }
            return 1;
        }
        if (n <= 1) break;
    }
    if (kh1_vita_rt_none++ < 16)
        kh1_vita_log("kh1-vgl: no main memory for the render target of a %u x %u target (%08x): the target is left out\n",
                     w, h, (u32)r);
    return 0;
}
static Target *target_make(Target *t, u32 kind, u32 w, u32 h) {
    if (!w || !h || w > 2048 || h > 2048)
        return 0;
    if (t->mem && t->fbo && t->w == w && t->h == h)
        return t;
    finish_at(1);
    if (t->fbo)
        glDeleteFramebuffers(1, &t->fbo);
    if (t->texture) {
        cp_free(t->mem); /* #435 (cdramprof) */
        glDeleteTextures(1, &t->texture);
    }
    {
        u32 v = t->wver + 1;
        memset(t, 0, sizeof *t);
        t->wver = v;
    }
    t->w = w;
    t->h = h;
    t->rt = kind;
    glGenTextures(1, &t->texture);
    texp_forget(t->texture);
    glBindTexture(GL_TEXTURE_2D, t->texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    t->mem = vglGetTexDataPointer(GL_TEXTURE_2D);
    t->stride = vglGetTextureStride(GL_TEXTURE_2D) / 4;
    if (t->mem)
        memset(t->mem, 0, t->stride * 4 * h);
    glGenFramebuffers(1, &t->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           t->texture, 0);
    if (!t->mem || !rt_fits(w, h) ||
        glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        kh1_vita_log("kh1-vgl: target allocation failed (%u x %u, kind %u); vitaGL free %u KiB of CDRAM, %u KiB of main\n", w,
                     h, kind, (u32)(vglMemFree(VGL_MEM_VRAM) >> 10), (u32)(vglMemFree(VGL_MEM_RAM) >> 10));
        t->mem = 0;
        gpu_shed();
        return 0;
    }
    cp_alloc(t->mem, CK_TARGET, t->stride * 4 * h); /* #435 (cdramprof) */
    if (pi_main(t->mem) && kh1_vita_tgt_main++ < 16) /* #434: a target the GPU then draws into in main memory */
        kh1_vita_log("kh1-vgl: target made in main memory, not CDRAM: %u x %u, kind %u, frame %u; vitaGL free %u KiB of "
                     "CDRAM, %u KiB of main\n", w, h, kind, gxm_frame_no, (u32)(vglMemFree(VGL_MEM_VRAM) >> 10),
                     (u32)(vglMemFree(VGL_MEM_RAM) >> 10));
    return t;
}
static void bl_forget(u32 ti);
static Target *target(u32 slot, u32 rt, u32 w, u32 h) {
    Target *t = &tgt[slot < KH1_CMD_TARGETS ? slot : 0];
    if (slot >= KH1_CMD_TARGETS)
        return 0;
    if (t->pend && (t->w != w || t->h != h)) /* (#454, blitsel: made again below) */
        bl_forget(slot);
    return target_make(t, rt, w, h);
}
/* 2026-12-15 (cmdbuf.c shatlas; gxmrec.h alias 2): the shadow copies' atlas, regions rh tall one under another, up to
 * 4096 tall: its texels in main RAM (CDRAM had ~5.8 MiB free at Agrabah's 8:19), a linear texture vitaGL frees as any */
u32 kh1_vita_atlas_made, kh1_vita_atlas_fail;
static Target *target_atlas(u32 slot, u32 kind, u32 w, u32 h, u32 rh) {
    Target *t;
    void *mem;
    u32 stride;
    if (slot >= KH1_CMD_TARGETS || !w || !h || !rh || w > 1024 || h > 4096 || h % rh)
        return 0;
    t = &tgt[slot];
    if (t->mem && t->fbo && t->ram && t->w == w && t->h == h) {
        t->rh = rh;
        return t;
    }
    finish_at(1);
    if (t->fbo)
        glDeleteFramebuffers(1, &t->fbo);
    if (t->texture)
        glDeleteTextures(1, &t->texture);
    {
        u32 v = t->wver + 1;
        memset(t, 0, sizeof *t);
        t->wver = v;
    }
    stride = (w + 7u) & ~7u;
    mem = vglAlloc(stride * 4u * h, VGL_MEM_RAM);
    if (!mem) {
        if (kh1_vita_atlas_fail++ < 8)
            kh1_vita_log("kh1-vgl: shatlas: no main RAM for the atlas (%u x %u); vitaGL free %u KiB of main\n", w, h,
                         (u32)(vglMemFree(VGL_MEM_RAM) >> 10));
        return 0;
    }
    memset(mem, 0, stride * 4u * h);
    t->w = w;
    t->h = h;
    t->rt = kind;
    t->ram = 1;
    t->rh = rh;
    glGenTextures(1, &t->texture);
    texp_forget(t->texture);
    glBindTexture(GL_TEXTURE_2D, t->texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    vglSetupTexture(GL_TEXTURE_2D, mem, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SCE_GXM_TEXTURE_LINEAR, (GLsizei)w, (GLsizei)h, 1);
    t->mem = vglGetTexDataPointer(GL_TEXTURE_2D);
    t->stride = (u32)vglGetTextureStride(GL_TEXTURE_2D) / 4;
    glGenFramebuffers(1, &t->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->texture, 0);
    if (!t->mem || t->stride != stride || !rt_fits(w, h) || glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        if (kh1_vita_atlas_fail++ < 8)
            kh1_vita_log("kh1-vgl: shatlas: the atlas's framebuffer failed (%u x %u, stride %u)\n", w, h, t->stride);
        t->mem = 0;
        return 0;
    }
    kh1_vita_atlas_made++;
    kh1_vita_log("kh1-vgl: shatlas: atlas %u x %u (regions %u tall) in main RAM at %p\n", w, h, rh, mem);
    return t;
}
/* region k of the atlas as a texture of its own (gxmrec.h sreg): a linear texture over the region's rows */
static Target atv[16];
static Target *atlas_view(const Target *a, u32 k) {
    Target *v;
    u8 *p;
    if (!a->ram || !a->mem || !a->rh || k >= 16 || (k + 1) * a->rh > a->h)
        return 0;
    v = &atv[k];
    p = a->mem + (size_t)k * a->rh * a->stride * 4u;
    if (!v->texture) {
        glGenTextures(1, &v->texture);
        texp_forget(v->texture);
        glBindTexture(GL_TEXTURE_2D, v->texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    if (v->mem != p || v->w != a->w || v->h != a->rh) {
        glBindTexture(GL_TEXTURE_2D, v->texture);
        vglOverloadTexDataPointer(GL_TEXTURE_2D, NULL); /* (the atlas's memory: vitaGL must not free it) */
        vglSetupTexture(GL_TEXTURE_2D, p, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SCE_GXM_TEXTURE_LINEAR, (GLsizei)a->w,
                        (GLsizei)a->rh, 1);
        v->mem = p;
        v->w = a->w;
        v->h = a->rh;
    }
    v->stride = a->stride;
    v->rt = a->rt;
    v->sc = 1.0f;
    v->fbo = 0;
    v->pend = 0;
    v->wver = a->wver;
    v->used = a->used;
    v->wused = a->wused;
    return v;
}
/* 2026-12-12 (docs/reddit-report-2026-12.md "EXP and munny"; config hudadd=, 1 the default, 0 off; diagnostic): the
 * munny counter and the EXP labels have never shown on the Vita, while the host's recorder makes their draws with the
 * same textures and palettes as HUD parts that do show; their one difference is the GS blend Cs x As + Cd (ALPHA
 * 0x48: GL ONE / ONE, the colour pre-scaled by As) and Z always.  Such draws are counted (seen, drawn, left out) and
 * the first HUDADD_LOG logged with where they went: the target, the scissor, the texture, the program's form and,
 * when one was left out, why */
#define HUDADD_LOG 24
int kh1_vita_hudadd = 1;
u32 kh1_vita_hudadd_n[3]; /* seen, drawn, left out (main.c's window line) */
static const char *skip_why;
static u32 ha_logged, ha_other;
/* 2026-12-13 (0.4.4's log: the munny digits drawn, their texture found, yet unseen): after a counter start, the first
 * HUDADD_DUMPS different textures the additive draws read, once each, to ux0:data/kh1/hudadd_N.bin: a header (magic
 * 'HADD', TEX0 hi and lo, the slot, width, height, PSM, the palette's bytes, the texels' bytes), the palette as the
 * GPU reads it (256 RGBA words, or none), then the texels as vitaGL holds them (tools: docs/reddit-report-2026-12.md) */
#define HUDADD_DUMPS 4
static GLuint ha_dumped[HUDADD_DUMPS];
static int ha_dumps;
static u32 tm_why, tm_lo, tm_hi, tm_slot;
static void hudadd_dump(GLuint tex, const void *palp) {
    char path[48];
    u32 hdr[9], w = 1u << (tm_lo >> 26 & 15), h = 1u << ((tm_lo >> 30 | tm_hi << 2) & 15), psm = tm_lo >> 20 & 0x3F, n;
    const void *texels;
    SceUID f;
    int i;
    if (ha_dumps >= HUDADD_DUMPS) return;
    for (i = 0; i < ha_dumps; i++)
        if (ha_dumped[i] == tex) return;
    ha_dumped[ha_dumps] = tex;
    texels = vglGetTexDataPointer(GL_TEXTURE_2D);
    n = psm == 0x14 || psm == 0x24 || psm == 0x2C ? w * h / 2 : psm == 0x13 || psm == 0x1B ? w * h : w * h * 4;
    if (n > 0x100000) n = 0x100000;
    hdr[0] = 0x44444148; /* "HADD" */
    hdr[1] = tm_hi;
    hdr[2] = tm_lo;
    hdr[3] = tm_slot;
    hdr[4] = w;
    hdr[5] = h;
    hdr[6] = psm;
    hdr[7] = palp ? 1024u : 0u;
    hdr[8] = texels ? n : 0u;
    snprintf(path, sizeof path, "ux0:data/kh1/hudadd_%d.bin", ha_dumps);
    f = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    if (f >= 0) {
        sceIoWrite(f, hdr, sizeof hdr);
        if (palp) sceIoWrite(f, palp, 1024);
        if (texels) sceIoWrite(f, texels, n);
        sceIoClose(f);
    }
    kh1_vita_log("kh1-vgl: hudadd: dumped texture %u (tex0 %08x%08x, %u x %u, psm %02x, palette %s) to %s (%s)\n", (u32)tex,
                 tm_hi, tm_lo, w, h, psm, palp ? "yes" : "none", path, f >= 0 ? "written" : "not opened");
    ha_dumps++;
}
static GLuint ha_tex0;  /* the first such draw's texture (a title-screen glow drawn every frame): the log then wants others */
static u8 ha_col[4];    /* the draw's first vertex colour (GS 0x80 scale), its alpha the As the colour is scaled by */
static f32 ha_pos[2];
static f32 ha_uv[2];
/* 2026-12-13: hudicons.c counts the munny counter's starts; each of the first HUDADD_ARMS starts logs the next
 * HUDADD_LOG additive draws whatever their texture, with the texture's TEX0, slot, palette and texmiss reason */
extern volatile u32 kh1_hud_counter_starts;
static u32 ha_arm_seen, ha_arms, ha_armed;
#define HUDADD_ARMS 3
static void skip(const char *reason) {
    skip_why = reason;
    if (skipped++ < 16)
        kh1_vita_log("kh1-vgl: skipped draw: %s\n", reason);
}
/* 2026-11-16 (docs/cdram-skips.md): why a textured draw found no texture (skip("texture")), set by SET_TEXTURE when it
 * leaves nothing bound; counted by reason, each reason's first TEXMISS_LOG cases logged with the texture's TEX0 */
enum {
    TM_NONE, TM_TARGET, TM_SNAPSHOT, TM_SLOT_EMPTY, TM_SLOT_OTHER, TM_LOOSE_BIG, TM_LOOSE_CHANGED, TM_LOOSE_BUSY,
    TM_LOOSE_READ, TM_LOOSE_STORE, TM_TILE, TM_PALETTE, TM_N
};
static const char *const tm_name[TM_N] = {
    "none bound since the scene began", "source target has no memory", "snapshot of the target failed", "cache slot empty (never stored, or its store failed)",
    "cache slot holds another texture", "loose texture over 1024 texels", "loose texture changed in the frame", "every loose entry used this frame",
    "loose texture's GS read failed", "loose texture's store failed", "tile copy failed", "palette missing"};
#define TEXMISS_LOG 4
u32 kh1_vita_texmiss[TM_N];
/* (tm_why, tm_lo, tm_hi, tm_slot: declared above, with hudadd_dump) */
static void texmiss_skip(void) {
    u32 w = tm_why < TM_N ? tm_why : TM_NONE;
    skip("texture");
    if (kh1_vita_texmiss[w]++ < TEXMISS_LOG)
        kh1_vita_log("kh1-vgl: draw with no texture (%s): slot %d, %u x %u psm %02x tbp %04x, frame %u\n", tm_name[w],
                     (int)(s32)tm_slot, 1u << (tm_lo >> 26 & 15), 1u << ((tm_lo >> 30 | tm_hi << 2) & 15),
                     tm_lo >> 20 & 63, tm_lo & 0x3fff, gxm_frame_no);
}
/* a GPU allocation the port asked for and did not get: the kind, size and vitaGL's free memory then (first 32 logged) */
u32 kh1_vita_gpufail, kh1_vita_gpufail_kib;
static void heap_log(const char *why);
static void gpu_fail(const char *kind, u32 w, u32 h, u32 psm, u32 bytes) {
    kh1_vita_gpufail_kib += (bytes + 1023) >> 10;
    if (kh1_vita_gpufail++ < 32)
        kh1_vita_log("kh1-vgl: texture creation failed: %s %u x %u psm %02x, %u bytes; vitaGL free %u KiB of CDRAM, %u KiB of "
                     "main, frame %u\n", kind, w, h, psm, bytes, (u32)(vglMemFree(VGL_MEM_VRAM) >> 10),
                     (u32)(vglMemFree(VGL_MEM_RAM) >> 10), gxm_frame_no);
    if (kh1_vita_gpufail <= 8) /* #302 (heapinfo): the heaps' largest free blocks then */
        heap_log("failed creation");
    gpu_shed();
}
/* Texture data stays in its compact native format. vitaGL owns each allocation.
 */
typedef struct {
    GLuint id;
    u32 w, h, psm, lo, hi, stamp, frame;
    u32 swz; /* 2026-11-12 (texswz): stored SCE_GXM_TEXTURE_SWIZZLED */
    u32 ver; /* 2026-11-12 (regtile): bumped by every store, so a tile texture made from it is made again */
    u32 src; /* #195 (loose): gs_tex_src of its stamp */
    void *mem;
} Texture;
static Texture tex[KH1_TEXCACHE_SLOTS], loose[32];
static u32 tex_ver; /* (regtile) the stores so far, over every slot: Texture.ver */
static u32 *pal[KH1_PALCACHE_SLOTS], *pal_rb;
static u32 pal_used[KH1_PALCACHE_SLOTS]; /* (framewait=0) the last scene whose draws bound the slot */
/* 0.0.23 (rbjoin=1): CLUT readbacks into a ring of palette buffers, each kept
 * until the last scene whose draws used it is done (a readback no longer ends
 * the scene, so its earlier draws still read the buffer they bound) */
#define RB_RING 8
#define RBG_T 8 /* (rbgpu: the targets the GPU draws palettes into, taken in turn) */
#define RBG_N (RBG_T * 2) /* (their palette buffers, after the ring's: pal_rbs[RB_RING + x]; #491: x < RBG_T target x's
                           * first, x + RBG_T its second, which only rbgjoin fills) */
static u32 *pal_rbs[RB_RING + RBG_N], rb_used_g[RB_RING + RBG_N], rb_idx;
static u32 loose_frame;
static u32 format(u32 psm) {
    switch (kh1_texfmt_of(psm)) {
        case KH1_TEXFMT_RGBA8:
            return SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR;
        case KH1_TEXFMT_A1B5G5R5:
            return SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ABGR;
        case KH1_TEXFMT_P8:
            return SCE_GXM_TEXTURE_FORMAT_P8_ABGR;
        case KH1_TEXFMT_P4:
            return SCE_GXM_TEXTURE_FORMAT_P4_ABGR;
        default:
            return ~0u;
    }
}
/* 2026-11-12 (docs/destiny-islands-live-views-0.0.107.md, config texswz=): the cache's textures stored
 * SCE_GXM_TEXTURE_SWIZZLED (Morton blocks, texfmt.c kh1_texfmt_swizzle) instead of LINEAR: the same texels in an order
 * the SGX's texture cache reads with 2D locality.  Facing the islands' sea, the P2 / P3 layers' ~2.7 M translucent
 * pixels a picture sample their textures minified toward the horizon with no mipmaps, where a linear layout reads a
 * new cache line for most texels.  RGBA8, A1B5G5R5 and P8 up to 256 x 256 texels and at least 8 x 8 (P4 and larger
 * ones stay linear: no 4-bit swizzle here, and the reorder buffer's size); 0 every texture linear as before */
int kh1_vita_texswz = 1;
u32 kh1_vita_texswz_n, kh1_vita_texswz_us;
static u32 swz_bpp(u32 psm, u32 w, u32 h) {
    u32 f = kh1_texfmt_of(psm), b = f == KH1_TEXFMT_RGBA8 ? 4 : f == KH1_TEXFMT_A1B5G5R5 ? 2 : f == KH1_TEXFMT_P8 ? 1 : 0;
    if (!kh1_vita_texswz || !b || w < 8 || h < 8 || w * h > 256u * 256u || kh1_texfmt_stride(psm, w) != w * b)
        return 0;
    return b;
}
static int big_room(u32 bytes, const Texture *keep);
static void *ta_alloc(u32 bytes);
static int tex_kind(const Texture *m);
static void tex_placed(const void *p, int kind, u32 bytes);
static void *bigpool_alloc(u32 bytes);
static void tex_delete(Texture *m);
static int texture_store(Texture *m, u32 lo, u32 hi, const u32 *pixels) {
    u32 w = 1u << (lo >> 26 & 15), h = 1u << ((lo >> 30 | hi << 2) & 15),
        psm = lo >> 20 & 63;
    u32 bytes = kh1_texfmt_stride(psm, w) * h, fmt = format(psm), sb = swz_bpp(psm, w, h);
    if (!pixels || !bytes || fmt == ~0u)
        return 0;
    need_idle(1); /* (framewait=0: the frame before may still sample this entry's memory) */
    if (!m->id || m->w != w || m->h != h || m->psm != psm || m->swz != (sb != 0)) {
        if (m->id)
            tex_delete(m);
        memset(m, 0, sizeof *m);
        m->mem = ta_alloc(bytes); /* #435 (texarena) */
        if (!m->mem && big_room(bytes, m)) /* #302 (bigroom; bigpool: no block of vitaGL's holds it) */
            m->mem = bigpool_alloc(bytes);
        if (!m->mem)
            m->mem = vglForceAllocAligned(16, bytes, GL_TRUE);
        if (!m->mem)
            m->mem = bigpool_alloc(bytes); /* #302 (bigpool: after a failed creation) */
        tex_placed(m->mem, tex_kind(m), bytes);
        if (!m->mem) {
            gpu_fail(m >= loose && m < loose + 32 ? "loose texture" : "cache texture", w, h, psm, bytes);
            return 0;
        }
        glGenTextures(1, &m->id);
        texp_forget(m->id);
        glBindTexture(GL_TEXTURE_2D, m->id);
        vglSetupTexture(GL_TEXTURE_2D, m->mem, fmt, sb ? SCE_GXM_TEXTURE_SWIZZLED : SCE_GXM_TEXTURE_LINEAR, w,
                        h, 1);
        m->w = w;
        m->h = h;
        m->psm = psm;
        m->swz = sb != 0;
    }
    {
        static u32 tb;
        tb += bytes;
        kh1_vita_tex_kib += tb >> 10;
        tb &= 1023;
    }
    /* 0.0.24: converted a band of rows at a time into cached RAM, each band then copied whole: the converter's
     * memset, byte stores and P4's read-modify-write straight into GPU memory (the CPU's uncached view of it) took
     * ~150 ms for a 128 KiB texture on the Vita (the 0.0.23 log's 0.5-1.1 s windows of tex upload) */
    if (sb) { /* the whole texture converted in cached RAM, reordered there, then copied once */
        static u8 lin[256 * 256 * 4] __attribute__((aligned(16))), swz[256 * 256 * 4] __attribute__((aligned(16)));
        SceUInt64 t0 = sceKernelGetProcessTimeWide();
        kh1_texfmt_convert(psm, pixels, w, h, lin);
        kh1_texfmt_swizzle(lin, swz, w, h, sb);
        memcpy(m->mem, swz, w * h * sb);
        kh1_vita_texswz_n++;
        kh1_vita_texswz_us += (u32)(sceKernelGetProcessTimeWide() - t0);
    } else {
        static u8 stage[64 * 1024] __attribute__((aligned(16)));
        u32 stride = kh1_texfmt_stride(psm, w), band = stride ? sizeof stage / stride : 0, y, n;
        if (!band) {
            kh1_texfmt_convert(psm, pixels, w, h, m->mem);
        } else
            for (y = 0; y < h; y += n) {
                n = h - y < band ? h - y : band;
                kh1_texfmt_convert(psm, pixels + y * w, w, n, stage);
                memcpy((u8 *)m->mem + y * stride, stage, n * stride);
            }
    }
    m->lo = lo;
    m->hi = hi;
    m->ver = ++tex_ver; /* (2026-11-15: one count for every slot: the memset above started a slot's own again at 1,
                         * and a tile made from the slot's earlier texture then matched) */
    return 1;
}
/* 2026-11-12 (docs/destiny-islands-live-views-0.0.107.md, config regtile=; sampler.h kh1_sampler_tile): the texture a
 * draw whose REGION_REPEAT axes are tiles at the origin samples with the GPU's repeat: the source's size and format,
 * texel (x, y) the source's (x & mask u, y & mask v) (texfmt.c kh1_texfmt_tile), LINEAR.  The waterfall by the
 * Seaside Shack draws its P2 / P3 layers from 512 x 256 P4 atlases with REGION_REPEAT MINU 127: the shader's taps (a
 * computed, dependent texel read) become a direct read.  Kept per (source, its store, masks) in TILE_N entries */
int kh1_vita_regtile = 1;
/* 2026-11-15 (docs/first-district-gpu.md, config regmap=, default 1; 0 = the shader's steps as before; sampler.h
 * kh1_sampler_remap): the same for every region axis of an indexed texture: REGION_REPEAT with any mask and fix, and
 * REGION_CLAMP (the map's atlas windows: in Traverse Town's First District 448,000 of a picture's 454,000 alpha-tested
 * map pixels ran a shader with a clamp of the coordinate and a dependent read, or with four computed taps).  The copy's
 * texel (x, y) is the source's (mu[x], mv[y]) (kh1_sampler_axis_map, kh1_texfmt_remap), read with the GPU's repeat or
 * clamp: each tap gets the texel the GS's rule names, and the draw runs the direct-read shader of a plain texture.
 * Kept per (source, its store, both axes' rules) in TILE_N entries within tilemb= MiB; an entry a draw of the
 * frame used is not given up, and a draw that finds no room binds the source itself (its texels outside the window
 * are then the atlas's, not the window's edge: counted, `regmap ... no room`) */
int kh1_vita_regmap = 1;
u32 kh1_vita_tile_mb = 8; /* (Vita3K, 0.7.32: 13.8 MiB of CDRAM free with 5.7 MiB of copies held) */
u32 kh1_vita_tile_made, kh1_vita_tile_kept, kh1_vita_tile_us, kh1_vita_tile_target, kh1_vita_tile_noroom, kh1_vita_tile_peak,
    kh1_vita_tile_bytes, kh1_vita_tile_binds[4];
#define TILE_N 192
static struct {
    const Texture *src;
    u32 ver, ku, kv, use, bytes, frame, w, h, psm; /* (w, h, psm: what the GL texture was set up as) */
    GLuint id;
    void *mem;
} tile[TILE_N];
static u32 tile_use, tile_n;
static u8 tile_hint[256];
/* 2026-11-15: vitaGL's free memory in KiB, the GPU's (CDRAM) and main (the watchdog's framewait line: the second vertex
 * ring and the mapped copies come out of it) */
void kh1_vita_gxm_memfree(u32 *vram, u32 *ram) {
    *vram = (u32)(vglMemFree(VGL_MEM_VRAM) >> 10);
    *ram = (u32)(vglMemFree(VGL_MEM_RAM) >> 10);
}
/* 2026-11-16 (docs/cdram-skips.md, config tileage=, default 150; 0 = kept until their room is wanted, as before): a
 * tile copy no draw has bound for tileage frames is given back to vitaGL.  The 0.8.0 run's copies filled regmap's
 * 8 MiB in Traverse Town and kept it in every room after (the First District's map windows held in room 11), while the
 * texture cache's slots grew there too.  A copy is the source's texels in another order: one given back is made again
 * at its next bind, the same texels.  Run every 16 frames; vitaGL keeps a texture a draw of its last frames used until
 * those frames are done (gpu_free_texture_data), and a copy this old was last drawn far earlier */
u32 kh1_vita_tileage = 150;
u32 kh1_vita_tile_aged, kh1_vita_tile_aged_kib;
static void tile_free(u32 i);
static void tile_age(void) {
    u32 i;
    if (!kh1_vita_tileage || (gxm_frame_no & 15))
        return;
    for (i = 0; i < tile_n; i++)
        if (tile[i].id && gxm_frame_no - tile[i].frame > kh1_vita_tileage) {
            kh1_vita_tile_aged++;
            kh1_vita_tile_aged_kib += tile[i].bytes >> 10;
            tile_free(i);
        }
    while (tile_n && !tile[tile_n - 1].id)
        tile_n--;
}
/* #302 (heapinfo, compile-time default 1; 0 off): vitaGL's two heaps the port's textures come from (CDRAM, then main;
 * the pools' phycont and dialog sizes are 0) walked by address, so a failed creation says whether the memory vitaGL
 * counts as free was in one piece.  vitaGL is built with HAVE_CUSTOM_HEAP (scripts/prepare_vitagl.py): each block,
 * used or free, starts with a pointer to its header (malloc'd, in the newlib heap) and ends with the same pointer;
 * the header holds the block's base, size, heap and whether it is used (mem_utils.c tm_block_t, laid out below for
 * the pinned fork commit).  The heaps' bases are found from a pointer the port holds in each, by vitaGL's own address
 * test (vgl_mem_get_type_by_addr compares addresses only).  Nothing is allocated or freed by the walk, so the heaps'
 * free lists keep their order; a header that does not match its block (another thread freeing, or a changed layout)
 * stops the walk ("not walked").  Logged at the first 8 failed creations, at a room change and 300 frames into a room */
int kh1_vita_heapinfo = 1;
typedef struct VglTmBlock {
    struct VglTmBlock *next, *prev;
    uintptr_t base;
    uint32_t size;
    vglMemType type;
    GLboolean used;
} VglTmBlock;
vglMemType vgl_mem_get_type_by_addr(void *addr);
static uintptr_t heap_base[2];
typedef struct {
    u32 free, largest, nfree, nused; /* the walk */
    u32 room;                        /* the largest run of free blocks and blocks the port could give back (big_rel) */
    uintptr_t lo, hi;                /* (bigroom) the run of at least `need` bytes with the fewest such bytes */
    u32 lo_rel;
} HeapStat;
static void heap_find(const void *p) {
    int t;
    uintptr_t a, lo, hi, n;
    if (!p)
        return;
    t = (int)vgl_mem_get_type_by_addr((void *)p);
    if ((t != VGL_MEM_VRAM && t != VGL_MEM_RAM) || heap_base[t])
        return;
    n = vglMemTotal((vglMemType)t);
    a = (uintptr_t)p;
    lo = a >= n ? a - n + 1 : 0;
    hi = a; /* (the lowest address of the heap's type: its base) */
    while (lo < hi) {
        uintptr_t mid = lo + (hi - lo) / 2;
        if ((int)vgl_mem_get_type_by_addr((void *)mid) == t)
            hi = mid;
        else
            lo = mid + 1;
    }
    heap_base[t] = hi;
}
static const void *heap_extra[4]; /* (the vertex rings and natvb's arena, set at the start) */
static void heap_anchors(void) {
    u32 i;
    for (i = 0; i < 4 && !(heap_base[0] && heap_base[1]); i++)
        heap_find(heap_extra[i]);
    for (i = 0; i < KH1_PALCACHE_SLOTS && !(heap_base[0] && heap_base[1]); i++)
        heap_find(pal[i]);
    for (i = 0; i < KH1_TEXCACHE_SLOTS && !(heap_base[0] && heap_base[1]); i++)
        heap_find(tex[i].mem);
    for (i = 0; i < 32 && !(heap_base[0] && heap_base[1]); i++)
        heap_find(loose[i].mem);
    for (i = 0; i < tile_n && !(heap_base[0] && heap_base[1]); i++)
        heap_find(tile[i].mem);
    for (i = 0; i < KH1_CMD_TARGETS && !(heap_base[0] && heap_base[1]); i++)
        heap_find(tgt[i].mem);
}
/* (bigroom) a block whose memory the port could give back now: a tile copy (made again from its source at its next
 * bind) or a loose texture (read again from GS memory at its next draw) no draw of the last BIG_IDLE frames bound, so
 * that vitaGL frees it at once (it defers the free of a texture drawn in its last 4 frames) */
#define BIG_IDLE 8
static const Texture *big_keep;
static int big_rel(uintptr_t user) {
    u32 i;
    for (i = 0; i < tile_n; i++)
        if (tile[i].id && (uintptr_t)tile[i].mem == user)
            return gxm_frame_no - tile[i].frame > BIG_IDLE;
    for (i = 0; i < 32; i++)
        if (loose[i].id && (uintptr_t)loose[i].mem == user)
            return &loose[i] != big_keep && loose_frame - loose[i].frame > BIG_IDLE;
    return 0;
}
/* 1 when walked; with need, also the run of free and releasable blocks of at least need bytes with the fewest
 * releasable bytes in it (s->lo, s->hi; 0 when none) */
static int heap_walk(int t, HeapStat *s, u32 need) {
    uintptr_t a = heap_base[t], end, r0 = 0;
    u32 run = 0, rel = 0, n = 0;
    memset(s, 0, sizeof *s);
    if (!a)
        return 0;
    end = a + vglMemTotal((vglMemType)t);
    while (a < end) {
        VglTmBlock *h = *(VglTmBlock *const volatile *)a;
        int r = 0;
        if (((uintptr_t)h & 3) || vgl_mem_get_type_by_addr(h) != VGL_MEM_EXTERNAL || h->base != a || h->size < 8 ||
            h->size > end - a || (int)h->type != t || ++n > (1u << 20) ||
            *(VglTmBlock *const volatile *)(a + h->size - 4) != h)
            return 0;
        if (!h->used) {
            s->free += h->size;
            s->nfree++;
            if (h->size > s->largest)
                s->largest = h->size;
        } else {
            s->nused++;
            r = big_rel(a + 4);
        }
        if (!h->used || r) {
            if (!run)
                r0 = a;
            run += h->size;
            rel += r ? h->size : 0;
        } else
            run = rel = 0;
        if (run > s->room)
            s->room = run;
        if (need && run >= need && rel && (!s->lo || rel < s->lo_rel || (rel == s->lo_rel && r0 == s->lo))) {
            s->lo = r0;
            s->hi = a + h->size;
            s->lo_rel = rel;
        }
        a += h->size;
    }
    return 1;
}
static void cdram_prof(const char *why);
extern u32 kh1_vita_texarena;
extern volatile u32 kh1_vita_ta_used, kh1_vita_ta_nchunks;
static void heap_log(const char *why) {
    HeapStat v, r;
    int ov, orr;
    cdram_prof(why); /* #435 (cdramprof=1) */
    if (!kh1_vita_heapinfo)
        return;
    heap_anchors();
    big_keep = 0;
    ov = heap_walk(VGL_MEM_VRAM, &v, 0);
    orr = heap_walk(VGL_MEM_RAM, &r, 0);
    kh1_vita_log("kh1-vgl: heapinfo (%s, frame %u): CDRAM %s%u KiB free in %u blocks, the largest %u KiB (%u KiB with "
                 "the port's idle copies next to it), %u blocks used; main %s%u KiB free in %u blocks, the largest %u "
                 "KiB, %u blocks used; texarena=%u: %u KiB used in %u chunks of 1 MiB\n",
                 why, gxm_frame_no, ov ? "" : "not walked: ", v.free >> 10, v.nfree, v.largest >> 10, v.room >> 10,
                 v.nused, orr ? "" : "not walked: ", r.free >> 10, r.nfree, r.largest >> 10, r.nused, kh1_vita_texarena,
                 kh1_vita_ta_used >> 10, kh1_vita_ta_nchunks);
}
/* #302 (bigroom, compile-time default 1; 0 as before): before a large texture (BIG_MIN and up) is made, when no free
 * block of either heap holds it but a run of free blocks and the port's idle copies (big_rel) in CDRAM does, the
 * copies in the run with the fewest of their bytes are given back first, so that the blocks join and the creation
 * finds them.  vitaGL's own way out of a failed creation is sceGxmFinish and up to 4 collection cycles of 1 s each
 * (the final boss's 4 s per failed creation on the console), and it still fails when the free memory is in pieces */
int kh1_vita_bigroom = 1;
u32 kh1_vita_big_runs, kh1_vita_big_none, kh1_vita_big_tiles, kh1_vita_big_loose, kh1_vita_big_kib, kh1_vita_big_bad;
#define BIG_MIN (1u << 20)
static void loose_drop(Texture *t);
static u32 loose_bytes(const Texture *t);
/* 1 when the heaps were walked and no free block of either holds the texture (after the copies given back) */
extern u32 kh1_vita_bigpool;
static int big_room(u32 bytes, const Texture *keep) {
    HeapStat v, r;
    u32 i, need = bytes + 64; /* (the block's header and footer words and the alignment's skip) */
    uintptr_t lo, hi;
    if ((!kh1_vita_bigroom && !kh1_vita_bigpool) || bytes < BIG_MIN)
        return 0;
    heap_anchors();
    big_keep = keep;
    if (!heap_walk(VGL_MEM_VRAM, &v, need) || v.largest >= need || !heap_walk(VGL_MEM_RAM, &r, 0) ||
        r.largest >= need)
        return 0;
    if (!kh1_vita_bigroom)
        return 1;
    if (!v.lo) {
        kh1_vita_big_none++;
        return 1;
    }
    kh1_vita_big_runs++;
    lo = v.lo;
    hi = v.hi;
    for (i = 0; i < tile_n; i++)
        if (tile[i].id && (uintptr_t)tile[i].mem > lo && (uintptr_t)tile[i].mem < hi &&
            gxm_frame_no - tile[i].frame > BIG_IDLE) {
            kh1_vita_big_tiles++;
            kh1_vita_big_kib += tile[i].bytes >> 10;
            tile_free(i);
        }
    while (tile_n && !tile[tile_n - 1].id)
        tile_n--;
    for (i = 0; i < 32; i++)
        if (loose[i].id && &loose[i] != keep && (uintptr_t)loose[i].mem > lo && (uintptr_t)loose[i].mem < hi &&
            loose_frame - loose[i].frame > BIG_IDLE) {
            kh1_vita_big_loose++;
            kh1_vita_big_kib += loose_bytes(&loose[i]) >> 10;
            loose_drop(&loose[i]);
        }
    big_keep = 0;
    if (heap_walk(VGL_MEM_VRAM, &v, 0) && v.largest >= need)
        return 0;
    kh1_vita_big_bad++; /* (still in pieces: a free vitaGL deferred, or another thread's block) */
    return 1;
}
/* #302 (bigpool, compile-time default 4 MiB; 0 as before): a memory block of the port's own, outside vitaGL's pools,
 * for the large textures (BIG_MIN and up) no free block of vitaGL's heaps holds.  On Vita3K's dc2skip a 2 MiB loose
 * texture found CDRAM's 8,458 KiB free in 536 blocks (the largest 1,371 KiB) and main's 6,285 KiB in 37 (the largest
 * 1,856 KiB), and the final boss's 4 MiB ones failed with 6 MiB of CDRAM free: the cache's small textures and tile
 * copies leave the heaps in pieces.  Made at the first such texture (CDRAM, else uncached main memory, mapped for the
 * GPU) and kept; textures in it are bound to vitaGL with their data pointer taken back before they are deleted
 * (vglOverloadTexDataPointer), so vitaGL never frees the port's memory.  A texture there is placed when the heap walk
 * shows no block for it (no vitaGL collection cycles of 1 s each), and after a failed vitaGL creation */
u32 kh1_vita_bigpool = 4;
u32 kh1_vita_bigpool_made, kh1_vita_bigpool_full, kh1_vita_bigpool_kib, kh1_vita_bigpool_peak;
static u8 *bigpool_mem;
static u32 bigpool_size, bigpool_tried, bigpool_cdram;
#define BIGPOOL_N 8
static struct {
    u32 off, len;
} bp[BIGPOOL_N];
static u32 bp_n;
static int bigpool_owns(const void *p) {
    return bigpool_mem && (const u8 *)p >= bigpool_mem && (const u8 *)p < bigpool_mem + bigpool_size;
}
static void bigpool_make(void) {
    SceUID uid;
    void *base = 0;
    u32 size = kh1_vita_bigpool << 20;
    bigpool_tried = 1;
    uid = sceKernelAllocMemBlock("kh1_bigpool", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, size, 0);
    bigpool_cdram = uid >= 0;
    if (uid < 0)
        uid = sceKernelAllocMemBlock("kh1_bigpool", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size, 0);
    if (uid < 0 || sceKernelGetMemBlockBase(uid, &base) < 0 || !base ||
        sceGxmMapMemory(base, size, SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE) < 0) {
        if (uid >= 0)
            sceKernelFreeMemBlock(uid);
        kh1_vita_log("kh1-vgl: bigpool=%u: no memory block of %u MiB for the large textures (0x%08x)\n",
                     kh1_vita_bigpool, kh1_vita_bigpool, (u32)uid);
        return;
    }
    bigpool_mem = (u8 *)base;
    bigpool_size = size;
    kh1_vita_log("kh1-vgl: bigpool=%u: a %u MiB block of %s for the large textures no free block of vitaGL's heaps "
                 "holds, frame %u\n", kh1_vita_bigpool, kh1_vita_bigpool, bigpool_cdram ? "CDRAM" : "main memory",
                 gxm_frame_no);
}
static void *bigpool_alloc(u32 bytes) {
    u32 i, off = 0, len = (bytes + 4095) & ~4095u, used = 0;
    if (!kh1_vita_bigpool || bytes < BIG_MIN)
        return 0;
    if (!bigpool_tried)
        bigpool_make();
    if (!bigpool_mem)
        return 0;
    for (i = 0; i < bp_n && off + len > bp[i].off; i++) /* (first fit; bp kept in address order) */
        off = bp[i].off + bp[i].len;
    if (bp_n == BIGPOOL_N || off + len > bigpool_size) {
        kh1_vita_bigpool_full++;
        return 0;
    }
    memmove(&bp[i + 1], &bp[i], (bp_n - i) * sizeof bp[0]);
    bp[i].off = off;
    bp[i].len = len;
    bp_n++;
    for (i = 0; i < bp_n; i++)
        used += bp[i].len;
    if (used >> 10 > kh1_vita_bigpool_peak)
        kh1_vita_bigpool_peak = used >> 10;
    kh1_vita_bigpool_made++;
    kh1_vita_bigpool_kib += bytes >> 10;
    return bigpool_mem + off;
}
static void bigpool_free(const void *p) {
    u32 i, off = (u32)((const u8 *)p - bigpool_mem);
    for (i = 0; i < bp_n; i++)
        if (bp[i].off == off) {
            memmove(&bp[i], &bp[i + 1], (bp_n - i - 1) * sizeof bp[0]);
            bp_n--;
            return;
        }
}
/* #435 (texarena=N, default 0 = as before, 16 the trial value; docs/emulation-map.md "CDRAM in pieces"): the port's small textures (up to
 * TA_SMALL: cache slots, the consumer's, tile copies, loose textures) placed in chunks of 1 MiB taken from vitaGL's CDRAM
 * heap as they are wanted, N MiB of chunks at most.  vitaGL's heap is first fit over a free list that puts each freed
 * block at its head, so a small texture made after a large block was freed is cut from that block: over a session the
 * cache's long-lived small blocks sit spread through every hole (Vita3K's di route: 433 free blocks, 420 of them under
 * 4 KiB), and the 0.8.303 play log's 4 MiB loose textures failed with 4-9 MiB free, the largest block 110-450 KiB.  A
 * chunk is a buddy allocator (blocks of 2^k bytes from 256; the port's textures are powers of two), the smallest free
 * block that holds the texture taken, in the earliest chunk.  A freed block is reused only when the scene recorded at
 * the free is done (the draws before it may still sample it; vitaGL's own frees wait for the frames likewise), and a
 * chunk left empty goes back to vitaGL (one empty chunk kept).  Larger textures, a texture no chunk holds when no chunk
 * can be made, the targets and vitaGL's own blocks stay in vitaGL's heap, which then holds few and large blocks.  A
 * fixed arena of 16 MiB taken at the start (this change's first form) left vitaGL's heap 1.3 MiB free at the route's
 * room change while the arena held 4.8 MiB: what the port's textures need changes by room.  Off by default: on Vita3K's
 * tt route the chunks' own free space (4.5 MiB in pieces) left vitaGL's heap 2.6 MiB free 300 frames into the First
 * District against 6.4 MiB off (docs/emulation-map.md "CDRAM in pieces") */
u32 kh1_vita_texarena = 0;
u32 kh1_vita_ta_made, kh1_vita_ta_kib, kh1_vita_ta_over, kh1_vita_ta_over_kib, kh1_vita_ta_peak, kh1_vita_ta_waits,
    kh1_vita_ta_chunks_made, kh1_vita_ta_chunks_freed, kh1_vita_ta_room_tiles, kh1_vita_ta_room_kib;
volatile u32 kh1_vita_ta_used, kh1_vita_ta_nchunks;
#define TA_LO 8                /* the smallest block: 256 bytes */
#define TA_HI 20               /* a chunk: 1 MiB */
#define TA_SMALL (256u << 10)  /* the largest texture placed in a chunk */
#define TA_CHUNKS 32
#define TA_PEND 1024
static const u16 ta_woff[TA_HI + 1 - TA_LO] = {0, 128, 192, 224, 240, 248, 252, 254, 255, 256, 257, 258, 259};
#define TA_WORDS 260
typedef struct {
    u8 *mem;                        /* 0: no chunk */
    u32 bits[TA_WORDS];             /* the free blocks of each order (ta_woff), a bit a block */
    u16 nfree[TA_HI + 1 - TA_LO];
    u8 ord[1u << (TA_HI - TA_LO)];  /* the order of the block in use at each 256-byte leaf, else 0 */
    u32 used;
} TaChunk;
static TaChunk ta_c[TA_CHUNKS];
static struct {
    const u8 *p;
    u32 scene;
} ta_pend[TA_PEND];
static u32 ta_pend_head, ta_pend_n;
static u32 ta_safe; /* (the frame before last's last scene, waited for at this frame's start: done) */
/* #460 (texmove=N, default 0 = off; needs texarena): the textures of a sparse chunk moved to the others, up to N KiB a
 * frame (ta_move, below) */
u32 kh1_vita_texmove = 0;
u32 kh1_vita_tm_n, kh1_vita_tm_kib, kh1_vita_tm_frames, kh1_vita_tm_max_kib, kh1_vita_tm_chunks, kh1_vita_tm_stopped,
    kh1_vita_tm_us, kh1_vita_tm_max_us;
#define TA_SLACK (512u << 10) /* what stays free in the other chunks when one is emptied or given back */
static TaChunk *ta_victim;    /* the chunk being emptied: nothing new is placed in it */
static TaChunk *ta_chunk_of(const void *p) {
    u32 i;
    for (i = 0; i < TA_CHUNKS; i++)
        if (ta_c[i].mem && (const u8 *)p >= ta_c[i].mem && (const u8 *)p < ta_c[i].mem + (1u << TA_HI))
            return &ta_c[i];
    return 0;
}
static int ta_owns(const void *p) { return kh1_vita_ta_nchunks && ta_chunk_of(p) != 0; }
static void ta_set(TaChunk *c, u32 k, u32 i) {
    c->bits[ta_woff[k - TA_LO] + (i >> 5)] |= 1u << (i & 31);
    c->nfree[k - TA_LO]++;
}
static void ta_clr(TaChunk *c, u32 k, u32 i) {
    c->bits[ta_woff[k - TA_LO] + (i >> 5)] &= ~(1u << (i & 31));
    c->nfree[k - TA_LO]--;
}
static int ta_isfree(const TaChunk *c, u32 k, u32 i) { return c->bits[ta_woff[k - TA_LO] + (i >> 5)] >> (i & 31) & 1; }
/* the lowest free block of order k in the chunk, or -1 */
static int ta_find(const TaChunk *c, u32 k) {
    u32 w = (((1u << TA_HI) >> k) + 31) >> 5, i, b;
    if (!c->nfree[k - TA_LO])
        return -1;
    for (i = 0; i < w; i++)
        if ((b = c->bits[ta_woff[k - TA_LO] + i]) != 0)
            return (int)(i * 32 + (u32)__builtin_ctz(b));
    return -1;
}
static TaChunk *ta_chunk_new(void) {
    u32 i;
    void *p;
    for (i = 0; i < TA_CHUNKS && ta_c[i].mem; i++)
        ;
    if (i == TA_CHUNKS || (kh1_vita_ta_nchunks + 1) << TA_HI > (kh1_vita_texarena << 20))
        return 0;
    p = vglForceAllocAligned(256, 1u << TA_HI, GL_TRUE);
    if (!p || pi_main(p)) { /* (no CDRAM block of 1 MiB: the textures go to vitaGL's heap, as before) */
        if (p)
            vglFree(p);
        return 0;
    }
    memset(&ta_c[i], 0, sizeof ta_c[i]);
    ta_c[i].mem = (u8 *)p;
    ta_set(&ta_c[i], TA_HI, 0);
    kh1_vita_ta_nchunks++;
    kh1_vita_ta_chunks_made++;
    if (kh1_vita_ta_chunks_made == 1)
        kh1_vita_log("kh1-vgl: texarena=%u: the port's textures up to %u KiB in chunks of %u KiB of vitaGL's CDRAM, "
                     "frame %u\n", kh1_vita_texarena, TA_SMALL >> 10, (1u << TA_HI) >> 10, gxm_frame_no);
    return &ta_c[i];
}
static void ta_release(const u8 *p) {
    TaChunk *c = ta_chunk_of(p), *e;
    u32 off, k, i, n = 0;
    if (!c)
        return;
    off = (u32)(p - c->mem);
    k = c->ord[off >> TA_LO];
    if (!k)
        return;
    c->ord[off >> TA_LO] = 0;
    c->used -= 1u << k;
    kh1_vita_ta_used -= 1u << k;
    for (i = off >> k; k < TA_HI && ta_isfree(c, k, i ^ 1); i >>= 1, k++)
        ta_clr(c, k, i ^ 1);
    ta_set(c, k, i);
    if (c->used)
        return;
    if (c == ta_victim) {
        ta_victim = 0;
        kh1_vita_tm_chunks++;
    }
    for (i = 0; i < TA_CHUNKS; i++) /* (an empty chunk: back to vitaGL when another is empty too) */
        if (ta_c[i].mem && !ta_c[i].used && &ta_c[i] != c)
            n++;
    if (!n && !(kh1_vita_texmove && ((kh1_vita_ta_nchunks - 1) << TA_HI) - kh1_vita_ta_used >= TA_SLACK))
        return; /* (#460: with texmove none is kept while the others have room) */
    e = c;
    vglFree(e->mem); /* (its blocks' scenes are done: nothing samples it) */
    e->mem = 0;
    kh1_vita_ta_nchunks--;
    kh1_vita_ta_chunks_freed++;
}
static void ta_reclaim(void) {
    while (ta_pend_n && ((int)(ta_safe - ta_pend[ta_pend_head].scene) >= 0 || scene_done(ta_pend[ta_pend_head].scene))) {
        ta_release(ta_pend[ta_pend_head].p);
        ta_pend_head = (ta_pend_head + 1) % TA_PEND;
        ta_pend_n--;
    }
}
/* grow 0 (#460): only from the chunks there are, else 0 */
static void *ta_take(u32 bytes, int grow) {
    u32 k = TA_LO, j, n;
    int i = -1;
    TaChunk *c = 0;
    if (!kh1_vita_texarena || !bytes || bytes > TA_SMALL)
        return 0;
    ta_reclaim();
    while ((1u << k) < bytes)
        k++;
again:
    for (j = k; j <= TA_HI && !c; j++) /* (the smallest free block that holds it, in the fullest chunk that has one) */
        for (n = 0; n < TA_CHUNKS; n++)
            if (ta_c[n].mem && &ta_c[n] != ta_victim && ta_c[n].nfree[j - TA_LO] && (!c || ta_c[n].used > c->used))
                c = &ta_c[n];
    if (!c && !grow)
        return 0;
    if (!c && ta_victim) { /* (#460: the room is wanted: the chunk being emptied is used again) */
        ta_victim = 0;
        kh1_vita_tm_stopped++;
        goto again;
    }
    if (c) {
        j--;
        i = ta_find(c, j);
    } else if ((c = ta_chunk_new()) != 0) {
        j = TA_HI;
        i = 0;
    } else {
        kh1_vita_ta_over++;
        kh1_vita_ta_over_kib += (bytes + 1023) >> 10;
        return 0;
    }
    ta_clr(c, j, (u32)i);
    while (j > k) { /* (split: the lower half kept, the upper freed) */
        j--;
        i *= 2;
        ta_set(c, j, (u32)i + 1);
    }
    c->ord[((u32)i << k) >> TA_LO] = (u8)k;
    c->used += 1u << k;
    kh1_vita_ta_used += 1u << k;
    if (kh1_vita_ta_used >> 10 > kh1_vita_ta_peak)
        kh1_vita_ta_peak = kh1_vita_ta_used >> 10;
    kh1_vita_ta_made++;
    kh1_vita_ta_kib += (bytes + 1023) >> 10;
    return c->mem + ((u32)i << k);
}
static void *ta_alloc(u32 bytes) { return ta_take(bytes, 1); }
static void ta_free(const void *p) {
    if (ta_pend_n == TA_PEND) {
        ta_reclaim();
        if (ta_pend_n == TA_PEND) { /* (rare: a thousand frees in scenes not yet done) */
            kh1_vita_ta_waits++;
            wait_scene(ta_pend[ta_pend_head].scene, 3);
            ta_reclaim();
        }
    }
    if (ta_pend_n == TA_PEND)
        return; /* (not reached: the wait made the oldest done; else the block stays used) */
    ta_pend[(ta_pend_head + ta_pend_n) % TA_PEND].p = (const u8 *)p;
    ta_pend[(ta_pend_head + ta_pend_n) % TA_PEND].scene = scene_no;
    ta_pend_n++;
}
/* #435 (always counted): the port's textures and tile copies vitaGL placed in main memory (its CDRAM had no block for
 * them), for the watchdog's GPU memory line, by window and now */
u32 kh1_vita_texmain_n, kh1_vita_texmain_kib;
static int tex_main(const void *p) {
    if (ta_owns(p))
        return 0;
    if (bigpool_owns(p))
        return !bigpool_cdram;
    return pi_main(p);
}
/* #435 (cdramprof=1, opt-in): what holds CDRAM in pieces.  At each room change, 300 frames into a room and at the first
 * failed creations (with heapinfo's line), vitaGL's CDRAM heap walked with each used block put to its owner: the
 * worker's cache textures, the recording-queue consumer's (srctex, its slots at the end), the tile copies, the loose
 * textures, the targets and snapshots, the port's fixed blocks (palettes, vertex rings, natvb), the arena (texarena),
 * else vitaGL's own; for each owner its blocks and KiB and the largest free block if its blocks were free; the free
 * blocks by size.  Since the start, each owner's creations by size and, at their free, their lifetimes in frames.  A
 * walk against the port's ~800 entries at those points, a table lookup a creation and free */
int kh1_vita_cdramprof;
static const char *const ck_name[CK_N] = {"cache", "consumer cache", "tile copies", "loose", "targets", "port's fixed",
                                          "arena", "vitaGL's"};
#define CP_LIVE 2048
static struct {
    const void *p;
    u32 frame, bytes;
    u8 kind;
} cp_live[CP_LIVE];
static u32 cp_made[CK_N], cp_made_kib[CK_N], cp_sz[CK_N][8], cp_life[CK_N][5], cp_lost;
extern u32 kh1_texcache_capacity;
extern int kh1_pipes_srctex, kh1_pipes_srctexn;
static int tex_kind(const Texture *m) {
    u32 cap = kh1_texcache_capacity == 128 ? 128 : 256, n, i;
    if (m >= loose && m < loose + 32)
        return CK_LOOSE;
    i = (u32)(m - tex);
    n = kh1_pipes_srctexn < 8 ? 8 : kh1_pipes_srctexn > 128 ? 128 : (u32)kh1_pipes_srctexn;
    if (n > cap / 2)
        n = cap / 2;
    return kh1_pipes_srctex == 1 && i >= cap - n && i < cap ? CK_KTEX : CK_CACHE;
}
static void cp_alloc(const void *p, int kind, u32 bytes) {
    u32 i, b = 0;
    if (!kh1_vita_cdramprof || !p)
        return;
    cp_made[kind]++;
    cp_made_kib[kind] += (bytes + 1023) >> 10;
    while (b < 7 && bytes > (1024u << (2 * b)))
        b++; /* (1, 4, 16, 64, 256 KiB, 1, 4 MiB, more) */
    cp_sz[kind][b]++;
    for (i = 0; i < CP_LIVE; i++)
        if (!cp_live[i].p) {
            cp_live[i].p = p;
            cp_live[i].frame = gxm_frame_no;
            cp_live[i].bytes = bytes;
            cp_live[i].kind = (u8)kind;
            return;
        }
    cp_lost++;
}
static void cp_free(const void *p) {
    u32 i, age, b;
    if (!kh1_vita_cdramprof || !p)
        return;
    for (i = 0; i < CP_LIVE; i++)
        if (cp_live[i].p == p) {
            age = gxm_frame_no - cp_live[i].frame;
            b = age < 16 ? 0 : age < 150 ? 1 : age < 1000 ? 2 : age < 10000 ? 3 : 4;
            cp_life[cp_live[i].kind][b]++;
            cp_live[i].p = 0;
            return;
        }
}
static void cp_moved(const void *p, const void *q) { /* (#460: a texture moved: neither made nor freed) */
    u32 i;
    if (!kh1_vita_cdramprof)
        return;
    for (i = 0; i < CP_LIVE; i++)
        if (cp_live[i].p == p) {
            cp_live[i].p = q;
            return;
        }
}
static int ck_of(uintptr_t u) {
    const void *p = (const void *)u;
    u32 i;
    for (i = 0; i < TA_CHUNKS; i++) /* (first: a chunk's first texture has the chunk's address) */
        if ((const void *)ta_c[i].mem == p)
            return CK_ARENA;
    for (i = 0; i < KH1_TEXCACHE_SLOTS; i++)
        if (tex[i].mem == p)
            return tex_kind(&tex[i]);
    for (i = 0; i < 32; i++)
        if (loose[i].mem == p)
            return CK_LOOSE;
    for (i = 0; i < tile_n; i++)
        if (tile[i].mem == p)
            return CK_TILE;
    for (i = 0; i < KH1_CMD_TARGETS; i++)
        if (tgt[i].mem == p)
            return CK_TARGET;
    for (i = 0; i < SNAP_N; i++)
        if (snaps[i].t.mem == p)
            return CK_TARGET;
    for (i = 0; i < KH1_PALCACHE_SLOTS; i++)
        if ((const void *)pal[i] == p)
            return CK_PORT;
    for (i = 0; i < RB_RING + RBG_N; i++)
        if ((const void *)pal_rbs[i] == p)
            return CK_PORT;
    for (i = 0; i < 4; i++)
        if (heap_extra[i] == p)
            return CK_PORT;
    return CK_VGL;
}
#define CP_BLK 4096
static u8 cp_bk[CP_BLK];
static u32 cp_bs[CP_BLK];
static void cdram_prof(const char *why) {
    uintptr_t a = heap_base[VGL_MEM_VRAM], end;
    u32 n = 0, i, k, used[CK_N] = {0}, kib[CK_N] = {0}, run[CK_N] = {0}, big[CK_N] = {0}, fsz[6] = {0}, f = 0, fr = 0;
    char b[640];
    int o = 0;
    if (!kh1_vita_cdramprof)
        return;
    heap_anchors();
    if (!a)
        return;
    end = a + vglMemTotal(VGL_MEM_VRAM);
    while (a < end && n < CP_BLK) {
        VglTmBlock *h = *(VglTmBlock *const volatile *)a;
        if (((uintptr_t)h & 3) || vgl_mem_get_type_by_addr(h) != VGL_MEM_EXTERNAL || h->base != a || h->size < 8 ||
            h->size > end - a || (int)h->type != VGL_MEM_VRAM || *(VglTmBlock *const volatile *)(a + h->size - 4) != h) {
            kh1_vita_log("kh1-vgl: cdramprof (%s, frame %u): the heap's walk stopped at block %u\n", why, gxm_frame_no, n);
            return;
        }
        cp_bk[n] = h->used ? (u8)ck_of(a + 4) : 0xff;
        cp_bs[n++] = h->size;
        a += h->size;
    }
    for (i = 0; i < n; i++) {
        k = cp_bk[i];
        if (k == 0xff) {
            u32 s = cp_bs[i] >> 10;
            fsz[s < 4 ? 0 : s < 64 ? 1 : s < 256 ? 2 : s < 1024 ? 3 : s < 4096 ? 4 : 5]++;
            f += cp_bs[i];
            fr = f > fr ? f : fr;
        } else {
            used[k]++;
            kib[k] += cp_bs[i] >> 10;
            f = 0;
        }
        for (k = 0; k < CK_N; k++) { /* (the run of free blocks and this owner's) */
            if (cp_bk[i] == 0xff || cp_bk[i] == k)
                run[k] += cp_bs[i];
            else
                run[k] = 0;
            if (run[k] > big[k])
                big[k] = run[k];
        }
    }
    for (k = 0; k < CK_N; k++)
        o += snprintf(b + o, sizeof b - o, "%s%s %u (%u KiB; %u KiB)", k ? ", " : "", ck_name[k], used[k], kib[k],
                      big[k] >> 10);
    kh1_vita_log("kh1-vgl: cdramprof (%s, frame %u): CDRAM's used blocks by owner (count, KiB; the largest free block if "
                 "the owner's were free): %s; the largest free %u KiB; free blocks under 4 KiB %u, 4-64 %u, 64-256 %u, "
                 "256 KiB-1 MiB %u, 1-4 MiB %u, more %u; texarena: %u KiB used in %u chunks, %u frees pending\n", why,
                 gxm_frame_no, b, fr >> 10, fsz[0], fsz[1], fsz[2], fsz[3], fsz[4], fsz[5], kh1_vita_ta_used >> 10,
                 kh1_vita_ta_nchunks, ta_pend_n);
    for (k = 0; k < CK_N; k++)
        if (cp_made[k])
            kh1_vita_log("kh1-vgl: cdramprof: %s: %u made (%u KiB), by size up to 1/4/16/64/256 KiB/1/4 MiB/more "
                         "%u/%u/%u/%u/%u/%u/%u/%u; freed after under 16/150/1000/10000/more frames %u/%u/%u/%u/%u%s\n",
                         ck_name[k], cp_made[k], cp_made_kib[k], cp_sz[k][0], cp_sz[k][1], cp_sz[k][2], cp_sz[k][3],
                         cp_sz[k][4], cp_sz[k][5], cp_sz[k][6], cp_sz[k][7], cp_life[k][0], cp_life[k][1],
                         cp_life[k][2], cp_life[k][3], cp_life[k][4], cp_lost ? " (the live table overflowed)" : "");
}
/* a texture's GPU memory: the arena (texarena), else vitaGL's heap; the placement counted (texarena, cdramprof, main) */
static void *tex_alloc(u32 bytes) {
    void *p = ta_alloc(bytes);
    if (!p)
        p = vglForceAllocAligned(16, bytes, GL_TRUE);
    return p;
}
static void tex_placed(const void *p, int kind, u32 bytes) {
    if (!p)
        return;
    if (tex_main(p)) {
        kh1_vita_texmain_n++;
        kh1_vita_texmain_kib += (bytes + 1023) >> 10;
    }
    cp_alloc(p, kind, bytes);
}
/* a texture of the port's deleted: one whose memory is the port's (bigpool, the arena) has its data pointer taken back
 * from vitaGL first, so vitaGL frees nothing of it (the frame before may still sample it: its next store waits,
 * need_idle; the arena reuses it when the scene now recorded is done) */
static void tex_mem_delete(GLuint *id, void *mem) {
    cp_free(mem);
    if (bigpool_owns(mem) || ta_owns(mem)) {
        glBindTexture(GL_TEXTURE_2D, *id);
        vglOverloadTexDataPointer(GL_TEXTURE_2D, NULL);
        if (ta_owns(mem))
            ta_free(mem);
        else
            bigpool_free(mem);
    }
    glDeleteTextures(1, id);
}
/* a cache slot's or loose entry's texture deleted (tex_mem_delete) */
static void tex_delete(Texture *m) { tex_mem_delete(&m->id, m->mem); }
static void tile_free(u32 i) {
    texp_forget(tile[i].id);
    tex_mem_delete(&tile[i].id, tile[i].mem);
    kh1_vita_tile_bytes -= tile[i].bytes;
    memset(&tile[i], 0, sizeof tile[i]);
}
/* #302: once per room (heapinfo): at its change and 300 frames into it */
extern u32 kh1_room_changes;
extern int kh1_vita_cdramprof;
static void heap_room(void) {
    static u32 rc, at, last;
    if (!kh1_vita_heapinfo && !kh1_vita_cdramprof)
        return;
    if (kh1_room_changes != rc) {
        rc = kh1_room_changes;
        if (!last || gxm_frame_no - last > 30) /* (a change of kind 2 and its kind 3 two frames later: one line) */
            heap_log("room change");
        last = gxm_frame_no;
        at = gxm_frame_no + 300;
    } else if (at && gxm_frame_no == at) {
        heap_log("300 frames into the room");
        at = 0;
    } else if (kh1_vita_cdramprof > 1 && gxm_frame_no % (u32)kh1_vita_cdramprof == 0) /* #460 */
        heap_log("cdramprof=N");
}
/* #435 (texarena): at a room change the tile copies in chunks no draw bound for BIG_IDLE frames are given back (made
 * again from their source at their next bind, the same texels), so that the chunks the last room filled can empty and
 * go back to vitaGL (Vita3K's tt route: 14 chunks held 9.8 MiB, 4.5 MiB of them free in pieces, the tile copies 102
 * made and 60 freed within 150-1000 frames) */
static void ta_room(void) {
    static u32 rc;
    u32 i;
    if (kh1_room_changes == rc)
        return;
    rc = kh1_room_changes;
    if (!kh1_vita_texarena || !kh1_vita_ta_nchunks)
        return;
    for (i = 0; i < tile_n; i++)
        if (tile[i].id && ta_owns(tile[i].mem) && gxm_frame_no - tile[i].frame > BIG_IDLE) {
            kh1_vita_ta_room_tiles++;
            kh1_vita_ta_room_kib += tile[i].bytes >> 10;
            tile_free(i);
        }
    while (tile_n && !tile[tile_n - 1].id)
        tile_n--;
}
/* #460 (texmove=N KiB a frame, default 0 = off): when the chunks' free space would hold a whole chunk and TA_SLACK
 * more, the emptiest chunk whose textures all fit in the free blocks of the others is emptied: each texture's bytes
 * copied to a block there, the GL texture (the same name, size, format and ver) set up on it, the chunk given back to
 * vitaGL when its last block is free.  Not only at a room change: on Vita3K's tt route the chunks are 91 % full at the
 * change and come in pieces in the 300 frames after it, as the tile copies age.
 * What the GPU still reads is neither moved nor freed under it.  The old block is only read here, and goes through
 * ta_free as a deleted texture's does: it is used again, and its chunk given back, only when the last scene begun is
 * done, which covers every draw that could name it.  The new block comes from ta_take, whose free blocks have had the
 * same wait, so no scene reads it while it is written.  Run at a frame's start on the GPU thread, before any draw of
 * the frame: vitaGL reads the texture's descriptor at each draw, so the draws after the move name the new block.
 * The bound: at most N KiB a frame, but at least one texture (TA_SMALL, 256 KiB, at most) */
static struct {
    GLuint id;
    void **mem;
    u32 bytes, fmt, w, h;
    int swz;
} tm_e[KH1_TEXCACHE_SLOTS + 32 + TILE_N];
static u32 tm_list(const TaChunk *c) { /* the chunk's textures, the largest first */
    u32 i, j, n = 0;
    for (i = 0; i < KH1_TEXCACHE_SLOTS + 32; i++) {
        Texture *m = i < KH1_TEXCACHE_SLOTS ? &tex[i] : &loose[i - KH1_TEXCACHE_SLOTS];
        if (!m->id || !m->mem || ta_chunk_of(m->mem) != c)
            continue;
        tm_e[n].id = m->id;
        tm_e[n].mem = (void **)&m->mem;
        tm_e[n].bytes = kh1_texfmt_stride(m->psm, m->w) * m->h;
        tm_e[n].fmt = format(m->psm);
        tm_e[n].w = m->w;
        tm_e[n].h = m->h;
        tm_e[n++].swz = m->swz;
    }
    for (i = 0; i < tile_n; i++) {
        const Texture *m = tile[i].src;
        if (!tile[i].id || !tile[i].mem || ta_chunk_of(tile[i].mem) != c)
            continue;
        if (!m || tile[i].ver != m->ver) { /* (its source was stored again: nothing binds it, and its size is unknown) */
            tile_free(i);
            continue;
        }
        tm_e[n].id = tile[i].id;
        tm_e[n].mem = &tile[i].mem;
        tm_e[n].bytes = tile[i].bytes;
        tm_e[n].fmt = format(m->psm);
        tm_e[n].w = m->w;
        tm_e[n].h = m->h;
        tm_e[n++].swz = 0;
    }
    for (i = 1; i < n; i++)
        for (j = i; j && tm_e[j].bytes > tm_e[j - 1].bytes; j--) {
            __typeof__(tm_e[0]) t = tm_e[j];
            tm_e[j] = tm_e[j - 1];
            tm_e[j - 1] = t;
        }
    return n;
}
/* do the n textures listed fit in the free blocks of the chunks in use other than c? */
static int tm_fits(const TaChunk *c, u32 n) {
    u32 f[TA_HI + 1 - TA_LO] = {0}, i, k, j;
    for (i = 0; i < TA_CHUNKS; i++)
        if (ta_c[i].mem && ta_c[i].used && &ta_c[i] != c)
            for (k = 0; k <= TA_HI - TA_LO; k++)
                f[k] += ta_c[i].nfree[k];
    for (i = 0; i < n; i++) {
        for (k = 0; (1u << (k + TA_LO)) < tm_e[i].bytes; k++)
            ;
        for (j = k; j <= TA_HI - TA_LO && !f[j]; j++)
            ;
        if (j > TA_HI - TA_LO)
            return 0;
        for (f[j]--; j > k; j--) /* (the split: one block of each order below left) */
            f[j - 1]++;
    }
    return 1;
}
static void ta_move(void) {
    static u32 next;
    u32 i, n, did = 0, us;
    SceUInt64 t0;
    if (!kh1_vita_texmove || !kh1_vita_texarena)
        return;
    if (!ta_victim) {
        u32 tried = 0, a;
        if ((int)(gxm_frame_no - next) < 0 || kh1_vita_ta_nchunks < 2 ||
            (kh1_vita_ta_nchunks << TA_HI) - kh1_vita_ta_used < (1u << TA_HI) + TA_SLACK)
            return;
        next = gxm_frame_no + 16;
        for (a = 0; a < 3 && !ta_victim; a++) { /* (the three emptiest) */
            TaChunk *c = 0;
            for (i = 0; i < TA_CHUNKS; i++)
                if (ta_c[i].mem && ta_c[i].used && !(tried >> i & 1) && (!c || ta_c[i].used < c->used))
                    c = &ta_c[i];
            if (!c)
                break;
            tried |= 1u << (c - ta_c);
            if (tm_fits(c, tm_list(c)))
                ta_victim = c;
        }
        if (!ta_victim)
            return;
    }
    t0 = sceKernelGetProcessTimeWide();
    n = tm_list(ta_victim);
    for (i = 0; i < n; i++) {
        void *old = *tm_e[i].mem, *p;
        if (did && did + tm_e[i].bytes > kh1_vita_texmove << 10)
            break;
        p = ta_take(tm_e[i].bytes, 0);
        if (!p) { /* (the room went to other textures since: tried again later) */
            ta_victim = 0;
            kh1_vita_tm_stopped++;
            next = gxm_frame_no + 150;
            break;
        }
        memcpy(p, old, tm_e[i].bytes);
        glBindTexture(GL_TEXTURE_2D, tm_e[i].id);
        vglOverloadTexDataPointer(GL_TEXTURE_2D, NULL); /* (the arena's memory: vitaGL must not free it) */
        vglSetupTexture(GL_TEXTURE_2D, p, tm_e[i].fmt, tm_e[i].swz ? SCE_GXM_TEXTURE_SWIZZLED : SCE_GXM_TEXTURE_LINEAR,
                        tm_e[i].w, tm_e[i].h, 1);
        texp_forget(tm_e[i].id);
        *tm_e[i].mem = p;
        cp_moved(old, p);
        ta_free(old);
        did += tm_e[i].bytes;
        kh1_vita_tm_n++;
    }
    if (!did)
        return;
    us = (u32)(sceKernelGetProcessTimeWide() - t0);
    kh1_vita_tm_us += us;
    if (us > kh1_vita_tm_max_us)
        kh1_vita_tm_max_us = us;
    kh1_vita_tm_frames++;
    kh1_vita_tm_kib += did >> 10;
    if (did >> 10 > kh1_vita_tm_max_kib)
        kh1_vita_tm_max_kib = did >> 10;
}
/* 2026-11-22 (docs/vita-gpu-memory-stalls.md, config gpushed=, default 1): when a GPU allocation of the port fails (a
 * texture, a tile copy, a target), every tile copy no draw of this frame bound is given back at once, as tile_age gives
 * back old ones (vitaGL frees each when the frames that drew it are done): up to regmap's 8 MiB, so the next try, a few
 * frames on, finds the room.  The 0.0.201 log's freezes were a target or a 1024 x 1024 loose texture not fitting with
 * the copies at 8 MiB.  0: kept until tileage, as before */
int kh1_vita_gpushed = 1;
extern int kh1_vita_vglunsafe; /* (vgl_ui.c) */
u32 kh1_vita_gpushed_n, kh1_vita_gpushed_kib;
static void gpu_shed(void) {
    u32 i;
    if (!kh1_vita_gpushed)
        return;
    for (i = 0; i < tile_n; i++)
        if (tile[i].id && tile[i].frame != gxm_frame_no) {
            kh1_vita_gpushed_n++;
            kh1_vita_gpushed_kib += tile[i].bytes >> 10;
            tile_free(i);
        }
    while (tile_n && !tile[tile_n - 1].id)
        tile_n--;
}
/* 2026-11-16 (docs/cdram-skips.md): the port's own GPU memory by kind, next to vitaGL's free line: the texture cache's
 * slots, the loose textures, the tile copies (regtile / regmap) and the targets' colour buffers (vitaGL's depth buffers
 * and render targets for them not counted); then the draws skipped for no texture, by reason, and the failed creations */
void kh1_vita_gxm_meminfo(void) {
    static u32 last_fail, last_main, last_main_kib, last_over;
    u32 i, ts = 0, tn = 0, ls = 0, ln = 0, gs = 0, gn = 0, n = 0, mn = 0, mk = 0, wf, wm, wmk, wo;
    char b[512];
    for (i = 0; i < KH1_TEXCACHE_SLOTS; i++)
        if (tex[i].id) {
            ts += kh1_texfmt_stride(tex[i].psm, tex[i].w) * tex[i].h;
            tn++;
        }
    for (i = 0; i < 32; i++)
        if (loose[i].id) {
            ls += kh1_texfmt_stride(loose[i].psm, loose[i].w) * loose[i].h;
            ln++;
        }
    for (i = 0; i < KH1_CMD_TARGETS; i++)
        if (tgt[i].mem) {
            gs += tgt[i].stride * 4 * tgt[i].h;
            gn++;
        }
    for (i = 0; i < KH1_TEXCACHE_SLOTS + 32 + TILE_N; i++) { /* #435: the port's textures vitaGL placed in main memory */
        const void *p = i < KH1_TEXCACHE_SLOTS ? tex[i].mem : i < KH1_TEXCACHE_SLOTS + 32 ? loose[i - KH1_TEXCACHE_SLOTS].mem
                                                                                         : tile[i - KH1_TEXCACHE_SLOTS - 32].mem;
        if (p && tex_main(p)) {
            const Texture *m = i < KH1_TEXCACHE_SLOTS ? &tex[i] : i < KH1_TEXCACHE_SLOTS + 32 ? &loose[i - KH1_TEXCACHE_SLOTS] : 0;
            mn++;
            mk += m ? kh1_texfmt_stride(m->psm, m->w) * m->h : tile[i - KH1_TEXCACHE_SLOTS - 32].bytes;
        }
    }
    wf = kh1_vita_gpufail - last_fail;
    wm = kh1_vita_texmain_n - last_main;
    wmk = kh1_vita_texmain_kib - last_main_kib;
    wo = kh1_vita_ta_over - last_over;
    last_fail += wf;
    last_main += wm;
    last_main_kib += wmk;
    last_over += wo;
    for (i = 0; i < SNAP_N; i++)
        if (snaps[i].t.mem)
            gs += snaps[i].t.stride * 4 * snaps[i].t.h;
    kh1_vita_log("kh1-vita: port's GPU memory: cache textures %u KiB (%u slots), loose %u KiB (%u), tile copies %u KiB (%u; "
                 "tileage=%u: %u given back so far, %u KiB), targets %u KiB (%u and the snapshot); %u creations failed "
                 "(%u KiB; %u this window); textures placed in main memory %u this window (%u KiB), %u held now (%u "
                 "KiB); gpushed=%d: %u tile copies given back after one (%u KiB); vglunsafe=%d\n",
                 ts >> 10, tn, ls >> 10, ln, kh1_vita_tile_bytes >> 10, tile_n, kh1_vita_tileage, kh1_vita_tile_aged,
                 kh1_vita_tile_aged_kib, gs >> 10, gn, kh1_vita_gpufail, kh1_vita_gpufail_kib, wf, wm, wmk, mn, mk >> 10,
                 kh1_vita_gpushed, kh1_vita_gpushed_n, kh1_vita_gpushed_kib, kh1_vita_vglunsafe);
    if (kh1_vita_texarena) /* #435 */
        kh1_vita_log("kh1-vita: texarena=%u: %u KiB used in %u chunks of 1 MiB (the most %u KiB; %u chunks made, %u "
                     "given back), %u frees waiting for their scene; %u textures made in them (%u KiB), %u went to "
                     "vitaGL's heap with no chunk to hold them (%u KiB; %u this window), %u waits for a full list of "
                     "frees; %u idle tile copies given back at room changes (%u KiB)\n", kh1_vita_texarena,
                     kh1_vita_ta_used >> 10, kh1_vita_ta_nchunks, kh1_vita_ta_peak, kh1_vita_ta_chunks_made,
                     kh1_vita_ta_chunks_freed, ta_pend_n, kh1_vita_ta_made, kh1_vita_ta_kib, kh1_vita_ta_over,
                     kh1_vita_ta_over_kib, wo, kh1_vita_ta_waits, kh1_vita_ta_room_tiles, kh1_vita_ta_room_kib);
    if (kh1_vita_texarena && kh1_vita_texmove) /* #460 */
        kh1_vita_log("kh1-vita: texmove=%u: %u textures moved (%u KiB) in %u frames (the most %u KiB and %u us in one; "
                     "%u us in all), %u chunks emptied, %u stopped for want of room\n", kh1_vita_texmove, kh1_vita_tm_n,
                     kh1_vita_tm_kib, kh1_vita_tm_frames, kh1_vita_tm_max_kib, kh1_vita_tm_max_us, kh1_vita_tm_us,
                     kh1_vita_tm_chunks, kh1_vita_tm_stopped);
    b[0] = 0;
    for (i = 0; i < TM_N; i++)
        if (kh1_vita_texmiss[i])
            n += (u32)snprintf(b + n, n < sizeof b ? sizeof b - n : 0, "%s %s %u", n ? "," : "", tm_name[i],
                               kh1_vita_texmiss[i]);
    if (b[0])
        kh1_vita_log("kh1-vita: draws skipped for no texture, by reason:%s\n", b);
    if (bigpool_tried)
        kh1_vita_log("kh1-vita: bigpool=%u: %u large textures placed in the port's %u KiB block of %s (%u KiB; the "
                     "most held %u KiB, %u textures now), %u found it full\n", kh1_vita_bigpool, kh1_vita_bigpool_made,
                     bigpool_size >> 10, bigpool_cdram ? "CDRAM" : "main memory", kh1_vita_bigpool_kib,
                     kh1_vita_bigpool_peak, bp_n, kh1_vita_bigpool_full);
    if (kh1_vita_big_runs || kh1_vita_big_none)
        kh1_vita_log("kh1-vita: bigroom=%d: %u large creations with no free block to hold them made room by giving back "
                     "the idle copies next to free blocks (%u tile copies, %u loose textures, %u KiB; %u still in "
                     "pieces after), %u with no such run\n",
                     kh1_vita_bigroom, kh1_vita_big_runs, kh1_vita_big_tiles, kh1_vita_big_loose, kh1_vita_big_kib,
                     kh1_vita_big_bad, kh1_vita_big_none);
}
static u32 tile_key(const KH1SamplerAxis *a) { return a->tile ? (u32)a->tile << 20 | (u32)a->lo << 10 | (u32)a->hi : 0; }
static GLuint tile_texture(const Texture *m, const KH1Sampler *sm) {
    u32 ku = tile_key(&sm->u), kv = tile_key(&sm->v), i, k = TILE_N, bytes = kh1_texfmt_stride(m->psm, m->w) * m->h,
        hh = (u32)(((uintptr_t)m >> 4) * 2654435761u ^ ku * 40503u ^ kv * 2246822519u) >> 24;
    static u16 mx[1024], my[1024];
    SceUInt64 t0;
    u8 *tmp;
    kh1_vita_tile_binds[sm->u.tile > sm->v.tile ? sm->u.tile : sm->v.tile]++;
    i = tile_hint[hh];
    if (i < tile_n && tile[i].id && tile[i].src == m && tile[i].ver == m->ver && tile[i].ku == ku && tile[i].kv == kv)
        goto found;
    for (i = 0; i < tile_n; i++)
        if (tile[i].id && tile[i].src == m && tile[i].ver == m->ver && tile[i].ku == ku && tile[i].kv == kv)
            goto found;
    if (m->w > 1024 || m->h > 1024)
        goto noroom;
    /* an entry of this source and rule whose store is older (the texture was uploaded again), else a free one, else
     * the one used longest ago, never one a draw of this frame bound (its scenes may not have been drawn yet) */
    for (i = 0; i < tile_n; i++)
        if (tile[i].id && tile[i].src == m && tile[i].ku == ku && tile[i].kv == kv && tile[i].frame != gxm_frame_no) {
            k = i;
            break;
        }
    if (k == TILE_N && tile_n < TILE_N &&
        kh1_vita_tile_bytes + bytes <= (kh1_vita_tile_mb << 20))
        k = tile_n;
    if (k == TILE_N)
        for (i = 0; i < tile_n; i++)
            if (tile[i].frame != gxm_frame_no && (k == TILE_N || tile[i].use < tile[k].use) &&
                (tile[i].bytes == bytes || kh1_vita_tile_bytes - tile[i].bytes + bytes <= (kh1_vita_tile_mb << 20)))
                k = i;
    if (k == TILE_N)
        goto noroom;
    need_idle(2); /* (framewait=0: the frame before may still read the entry given up) */
    t0 = sceKernelGetProcessTimeWide();
    /* (a new GPU block: the size, the source or the format changed; 256 x 256 P8 and 512 x 256 P4 have the same bytes) */
    if (k == tile_n || tile[k].bytes != bytes || tile[k].src != m || tile[k].w != m->w || tile[k].h != m->h ||
        tile[k].psm != m->psm) {
        void *mem = tex_alloc(bytes); /* #435 (texarena) */
        if (!mem) {
            gpu_fail("tile copy", m->w, m->h, m->psm, bytes);
            goto noroom;
        }
        tex_placed(mem, CK_TILE, bytes);
        if (k < tile_n && tile[k].id)
            tile_free(k);
        memset(&tile[k], 0, sizeof tile[k]);
        tile[k].mem = mem;
        glGenTextures(1, &tile[k].id);
        texp_forget(tile[k].id);
        glBindTexture(GL_TEXTURE_2D, tile[k].id);
        vglSetupTexture(GL_TEXTURE_2D, tile[k].mem, format(m->psm), SCE_GXM_TEXTURE_LINEAR, m->w, m->h, 1);
        tile[k].bytes = bytes;
        tile[k].w = m->w;
        tile[k].h = m->h;
        tile[k].psm = m->psm;
        kh1_vita_tile_bytes += bytes;
        if (k == tile_n)
            tile_n++;
        if (tile_n > kh1_vita_tile_peak)
            kh1_vita_tile_peak = tile_n;
    }
    tmp = (u8 *)malloc(bytes * 2);
    if (!tmp) {
        tile[k].src = 0; /* (the block stays the entry's; nothing matches it) */
        goto noroom;
    }
    memcpy(tmp, m->mem, bytes); /* (one read of the GPU block into cached RAM) */
    kh1_sampler_axis_map(&sm->u, m->w, mx);
    kh1_sampler_axis_map(&sm->v, m->h, my);
    kh1_texfmt_remap(m->psm, tmp, (int)m->swz, m->w, m->h, mx, my, tmp + bytes);
    memcpy(tile[k].mem, tmp + bytes, bytes);
    free(tmp);
    tile[k].src = m;
    tile[k].ver = m->ver;
    tile[k].ku = ku;
    tile[k].kv = kv;
    kh1_vita_tile_made++;
    kh1_vita_tile_us += (u32)(sceKernelGetProcessTimeWide() - t0);
    i = k;
    kh1_vita_tile_kept--; /* (counted below) */
found:
    tile_hint[hh] = (u8)i;
    tile[i].use = ++tile_use;
    tile[i].frame = gxm_frame_no;
    kh1_vita_tile_kept++;
    return tile[i].id;
noroom:
    kh1_vita_tile_noroom++;
    return m->id;
}
#include "looselog.h"
/* 2026-11-12 (docs/destiny-islands-live-views-0.0.107.md, config loosesame=): a loose texture whose pages moved but
 * whose texels read back equal to its last conversion keeps its GPU copy.  Destiny Islands' sky / turned views sample
 * TBP 0x3600 (the slot capture's pages) as a 256 x 256 CT24 texture; the game uploads the same 256 x 256 CT32 there
 * every drawn frame after Sora's streamed textures overwrote it (vita-build.md "What the Dive uploads"), so the stamp
 * moves each frame and 256 KiB were converted and written into GPU memory each picture (~245 ms a 2 s window on the
 * GPU thread).  The check is a full compare with a CPU copy of the last conversion's texels (no hash), kept for
 * textures up to LOOSE_KEEP_TEXELS within LOOSE_KEEP_BYTES in all; 0 converts on every stamp change as before */
int kh1_vita_loosesame = 1;
volatile u32 kh1_loose_same_n, kh1_loose_same_kib;
#define LOOSE_KEEP_TEXELS (256u * 256u)
#define LOOSE_KEEP_BYTES (2u << 20)
static u32 *loose_keep[32], loose_keep_n[32], loose_keep_cap[32], loose_keep_bytes;
static void loose_keep_put(u32 i, const u32 *px, u32 n) {
    loose_keep_n[i] = 0;
    if (n > LOOSE_KEEP_TEXELS)
        return;
    if (loose_keep_cap[i] < n) {
        u32 *p;
        if (loose_keep_bytes - loose_keep_cap[i] * 4u + n * 4u > LOOSE_KEEP_BYTES)
            return;
        p = (u32 *)realloc(loose_keep[i], n * 4u);
        if (!p)
            return;
        loose_keep_bytes += (n - loose_keep_cap[i]) * 4u;
        loose_keep[i] = p;
        loose_keep_cap[i] = n;
    }
    memcpy(loose_keep[i], px, n * 4u);
    loose_keep_n[i] = n;
}
/* (subtime=1, 0.0.149) texture: bind and palette, split: [0] loose_texture whole, [1] its GS memory reads, [2] its
 * compares with the kept texels, [3] its stores, [4] tile_texture, [5] the palette pointer, [6] the bind; counts likewise */
volatile u32 kh1_vita_tb_us[7], kh1_vita_tb_n[7];
#define TB_T() (kh1_vita_subtime ? sceKernelGetProcessTimeWide() : 0)
#define TB_ADD(i, t0) ((void)(kh1_vita_subtime ? (kh1_vita_tb_us[i] += (u32)(sceKernelGetProcessTimeWide() - (t0)), kh1_vita_tb_n[i]++) : 0))
/* 2026-11-16 (docs/cdram-skips.md): a TEX0 whose TW or TH is over 10 (the GS's limit; KH1 sends TH=13, 2 x 8192,
 * in the field and its menus) is read as 1024 texels on that axis, as the sampler and the vertex scale already take
 * it (drawstate.c, vertex.c).  The loose path refused it, and those draws were skipped.  texclamp=0: refused, as before */
int kh1_vita_texclamp = 1;
static void tex0_clamp(u32 *lo, u32 *hi) {
    u32 tw = *lo >> 26 & 15, th = (*lo >> 30 | *hi << 2) & 15;
    if (!kh1_vita_texclamp || (tw <= 10 && th <= 10))
        return;
    tw = tw > 10 ? 10 : tw;
    th = th > 10 ? 10 : th;
    *lo = (*lo & 0x03ffffffu) | tw << 26 | (th & 3) << 30;
    *hi = (*hi & ~3u) | th >> 2;
}
/* #289 (config loosepart=): a large loose texture whose stamp moved is converted again only
 * in the cells (one block each) whose page in the frame copy moved since its last conversion; the rest of its GPU copy
 * holds those texels already.  The final boss's arena (and Destiny Islands, the Dive's scenes) draws with TEX0s whose
 * TW / TH are over 10 (32768 x 4096), which texclamp reads as 1024 x 1024: 4 MiB, every page of GS memory, whose stamp
 * moves with any upload, so the whole of it was read and converted every picture (~200 ms each on the Vita).  Only for
 * the frame copy's stamps (gs_tex_src 1), linear entries over LOOSE_KEEP_TEXELS (loosesame keeps the smaller ones);
 * 0: converted whole, as before; 2: the check mode, each update in part compared with a whole conversion */
int kh1_vita_loosepart = 1;
volatile u32 kh1_loose_part_n, kh1_loose_part_kib, kh1_loose_part_left_kib, kh1_loose_part_chk, kh1_loose_part_bad;
const u32 *kh1_gsmem_snap_page_vers(void);
u32 kh1_gsmem_tex_cells(u32 lo, u32 hi, u16 *page, u32 max, u32 *cw, u32 *ch);
static u32 loose_pv[32][512]; /* the frame copy's page versions at each entry's last conversion */
static u8 loose_pv_ok[32];
static void loose_pv_keep(u32 k, u32 src) {
    const u32 *v = kh1_vita_loosepart && src == 1 ? kh1_gsmem_snap_page_vers() : 0;
    loose_pv_ok[k] = v != 0;
    if (v)
        memcpy(loose_pv[k], v, sizeof loose_pv[k]);
}
/* the texel bytes x 2 of a format (P4's half byte as 1) */
static u32 fmt_b2(u32 psm) {
    switch (kh1_texfmt_of(psm)) {
        case KH1_TEXFMT_RGBA8:
            return 8;
        case KH1_TEXFMT_A1B5G5R5:
            return 4;
        case KH1_TEXFMT_P8:
            return 2;
        case KH1_TEXFMT_P4:
            return 1;
        default:
            return 0;
    }
}
/* (check mode) the entry's whole texels converted from the copy and compared with its GPU copy: 1 the same */
static int loose_part_check(const Texture *m, u32 lo, u32 w, u32 h, u32 *pixels) {
    static u8 *full;
    u32 psm = lo >> 20 & 63, bytes = kh1_texfmt_stride(psm, w) * h;
    if (!full && !(full = (u8 *)malloc(1024u * 1024u * 4u)))
        return 1;
    if (gs_read_rect(psm, lo & 0x3fff, lo >> 14 & 63, 0, 0, w, h, pixels, w))
        return 1;
    kh1_texfmt_convert(psm, pixels, w, h, full);
    kh1_loose_part_chk++;
    if (!memcmp(full, m->mem, bytes))
        return 1;
    if (kh1_loose_part_bad++ < 8)
        kh1_vita_log("kh1-vgl: loosepart check: TEX0 %08x %ux%u psm %02x differs from a whole conversion, frame %u\n", lo, w,
                     h, psm, gxm_frame_no);
    return 0;
}
/* entry k (TEX0 lo, hi as it holds, src 1) brought up to the copy's texels by its moved cells: 1 done, 0 not done (the
 * caller converts it whole) */
static int loose_part(Texture *m, u32 k, u32 lo, u32 hi, u32 w, u32 h, u32 *pixels) {
    static u16 cp[16384];
    static u8 stage[1024 * 4] __attribute__((aligned(16)));
    const u32 *v = kh1_gsmem_snap_page_vers();
    u32 psm = lo >> 20 & 63, tbp = lo & 0x3fff, tbw = lo >> 14 & 63, b2 = fmt_b2(psm), stride, cw, ch, cols, rows, n,
        r, c, c0, y, moved[16], done = 0;
    if (!v || !loose_pv_ok[k] || m->swz || !b2)
        return 0;
    n = kh1_gsmem_tex_cells(lo, hi, cp, 16384, &cw, &ch);
    if (!n)
        return 0;
    for (r = 0; r < 16; r++)
        moved[r] = 0;
    for (r = 0; r < 512; r++)
        if (v[r] != loose_pv[k][r])
            moved[r >> 5] |= 1u << (r & 31);
    stride = kh1_texfmt_stride(psm, w);
    cols = w / cw;
    rows = h / ch;
#define LP_MOVED(i) (moved[cp[i] >> 5] >> (cp[i] & 31) & 1)
    for (r = 0; r < rows; r++)
        for (c = 0; c < cols;) {
            u32 run;
            if (!LP_MOVED(r * cols + c)) {
                c++;
                continue;
            }
            for (c0 = c; c < cols && LP_MOVED(r * cols + c); c++)
                ;
            run = (c - c0) * cw;
            if (!done)
                need_idle(1); /* (framewait=0: the frame before may still sample this entry's memory) */
            if (gs_read_rect(psm, tbp, tbw, c0 * cw, r * ch, run, ch, pixels + r * ch * w + c0 * cw, w)) {
                loose_pv_ok[k] = 0;
                m->stamp = ~0u; /* (half written: converted whole at its next use) */
                return 0;
            }
            for (y = r * ch; y < r * ch + ch; y++) {
                kh1_texfmt_convert(psm, pixels + y * w + c0 * cw, run, 1, stage);
                memcpy((u8 *)m->mem + y * stride + c0 * cw * b2 / 2, stage, run * b2 / 2);
            }
            done += run * ch;
        }
#undef LP_MOVED
    memcpy(loose_pv[k], v, sizeof loose_pv[k]);
    if (done) {
        static u32 tb;
        tb += done * b2 / 2;
        kh1_vita_tex_kib += tb >> 10;
        tb &= 1023;
        m->ver = ++tex_ver; /* (regtile: a tile texture made from the entry is made again) */
    }
    kh1_loose_part_n++;
    kh1_loose_part_kib += done >> 8;
    kh1_loose_part_left_kib += (w * h - done) >> 8;
    if (kh1_vita_loosepart == 2)
        loose_part_check(m, lo, w, h, pixels);
    return 1;
}
/* #289 (config loosefit=, default 1; 0 as before): a large loose texture's GPU memory.  The final boss's arena failed
 * to make 4 MiB ones ("4 creations failed", their draws skipped) with 5-7 MiB of CDRAM free, none of it in one piece,
 * while earlier 4 MiB entries no draw had bound for frames were still held: the slot for a new large one is first an
 * entry of its own size and format left unused (its memory reused, no allocation), a failed creation gives the large
 * entries no draw of this frame bound back to vitaGL and tries again, and a large entry no draw bound for looseage=
 * frames (default 60; 0 never) is given back */
int kh1_vita_loosefit = 1;
u32 kh1_vita_looseage = 60;
u32 kh1_loose_fit_reused, kh1_loose_fit_freed, kh1_loose_fit_freed_kib, kh1_loose_fit_retry_ok, kh1_loose_fit_retry_bad,
    kh1_loose_aged, kh1_loose_aged_kib;
#define LOOSE_BIG (1u << 20)
#define LOOSE_FIT_IDLE 8
static u32 loose_bytes(const Texture *t) { return t->id ? kh1_texfmt_stride(t->psm, t->w) * t->h : 0; }
static void loose_drop(Texture *t) {
    u32 k = (u32)(t - loose);
    texp_forget(t->id);
    tex_delete(t);
    memset(t, 0, sizeof *t);
    loose_keep_n[k] = 0;
    loose_pv_ok[k] = 0;
}
static void loose_age(void) {
    u32 i, b;
    if (!kh1_vita_loosefit || !kh1_vita_looseage || (gxm_frame_no & 15))
        return;
    for (i = 0; i < 32; i++)
        if ((b = loose_bytes(&loose[i])) >= LOOSE_BIG && loose_frame - loose[i].frame > kh1_vita_looseage) {
            kh1_loose_aged++;
            kh1_loose_aged_kib += b >> 10;
            loose_drop(&loose[i]);
        }
}
/* after a failed creation: the large entries no draw of this frame bound given back (1 when any was) */
static int loose_free_big(const Texture *keep) {
    u32 i, b, n = 0;
    for (i = 0; i < 32; i++)
        if (&loose[i] != keep && loose[i].frame != loose_frame && (b = loose_bytes(&loose[i])) >= LOOSE_BIG) {
            kh1_loose_fit_freed++;
            kh1_loose_fit_freed_kib += b >> 10;
            loose_drop(&loose[i]);
            n++;
        }
    return n != 0;
}
static Texture *loose_texture(u32 lo, u32 hi) {
    static u32 pixels[1024 * 1024];
    u32 i, stamp = gs_tex_stamp(lo, hi), src = gs_tex_src(), w = 1u << (lo >> 26 & 15),
           h = 1u << ((lo >> 30 | hi << 2) & 15);
    Texture *m = 0;
    if (w > 1024 || h > 1024) {
        tm_why = TM_LOOSE_BIG;
        return 0;
    }
    for (i = 0; i < 32; i++)
        if (loose[i].id && loose[i].lo == lo && loose[i].hi == hi) {
            m = &loose[i];
            break;
        }
    if (m && (m->stamp != stamp || m->src != src) && m->frame == loose_frame) {
        tm_why = TM_LOOSE_CHANGED;
        return 0;
    }
    if (!m && kh1_vita_loosefit && kh1_texfmt_stride(lo >> 20 & 63, w) * h >= LOOSE_BIG)
        for (i = 0; i < 32; i++) /* (loosefit: an entry of this size and format no draw bound for LOOSE_FIT_IDLE frames
                                  * first, its memory kept; one bound more lately may be another TEX0 drawn in turn) */
            if (loose[i].id && loose_frame - loose[i].frame > LOOSE_FIT_IDLE && loose[i].w == w && loose[i].h == h &&
                loose[i].psm == (lo >> 20 & 63) && !loose[i].swz && (!m || loose[i].frame < m->frame))
                m = &loose[i];
    if (m && m->lo != lo)
        kh1_loose_fit_reused++;
    if (!m)
        for (i = 0; i < 32; i++)
            if (loose[i].frame != loose_frame &&
                (!m || loose[i].frame < m->frame))
                m = &loose[i];
    if (!m) {
        tm_why = TM_LOOSE_BUSY;
        return 0;
    }
    if (!m->id || m->lo != lo || m->hi != hi || m->stamp != stamp || m->src != src) {
        u32 k = (u32)(m - loose), n = w * h;
        SceUInt64 tb = TB_T();
        int rr;
        if (kh1_vita_loosepart && n > LOOSE_KEEP_TEXELS && src == 1 && m->src == 1 && m->id && m->lo == lo &&
            m->hi == hi && m->w == w && m->h == h && loose_part(m, k, lo, hi, w, h, pixels)) {
            TB_ADD(3, tb);
            m->stamp = stamp;
            m->frame = loose_frame;
            return m;
        }
        rr = gs_read_rect(lo >> 20 & 63, lo & 0x3fff, lo >> 14 & 63, 0, 0, w, h, pixels, w);
        TB_ADD(1, tb);
        if (rr) {
            tm_why = TM_LOOSE_READ;
            return 0;
        }
        rr = 0;
        if (kh1_vita_loosesame && m->id && m->lo == lo && m->hi == hi && m->w == w && m->h == h &&
            loose_keep_n[k] == n) {
            tb = TB_T();
            rr = !memcmp(loose_keep[k], pixels, n * 4u);
            TB_ADD(2, tb);
        }
        if (rr) {
            kh1_loose_same_n++;
            kh1_loose_same_kib += n >> 8;
            m->stamp = stamp;
            m->src = src;
            m->frame = loose_frame;
            return m;
        }
        loose_keep_n[k] = 0; /* (the GPU copy is rewritten: the kept texels no longer match it) */
        tb = TB_T();
        loose_pv_ok[k] = 0;
        if (!texture_store(m, lo, hi, pixels)) {
            if (!kh1_vita_loosefit || m->id || !loose_free_big(m)) {
                tm_why = TM_LOOSE_STORE;
                return 0;
            }
            if (!texture_store(m, lo, hi, pixels)) { /* (loosefit: again, with the large unused entries given back) */
                kh1_loose_fit_retry_bad++;
                tm_why = TM_LOOSE_STORE;
                return 0;
            }
            kh1_loose_fit_retry_ok++;
        }
        TB_ADD(3, tb);
        loose_pv_keep(k, src);
        if (kh1_vita_loosesame)
            loose_keep_put(k, pixels, n);
        kh1_loose_note(lo, hi, w * h, m->stamp, stamp, loose_frame);
        m->stamp = stamp;
        m->src = src;
    }
    m->frame = loose_frame;
    return m;
}

volatile u32 kh1_vita_pend_waits[KH1_RT_COUNT],
    kh1_vita_pend_wait_us[KH1_RT_COUNT];
static u32 pend_scene_tgt = ~0u; /* the target of the scene whose begin is
                                    flushing (pend_wait_note's) */
static void pend_wait_note(u32 why, int at) {
    kh1_vita_pend_waits[tgt[why].rt < KH1_RT_COUNT ? tgt[why].rt
                                                   : KH1_RT_OTHER]++;
#ifdef KH1_HOST
    {
        static int on = -1;
        if (on < 0)
            on = getenv("KH1_HOST_PENDLOG") != 0;
        if (on) {
            u32 i;
            printf("kh1-gxm-pend: frame %u at %d: wait for scene %u (target "
                   "%u, rt %u%s); scene's target %d; pending:",
                   gxm_frame_no, at, tgt[why].used, why, tgt[why].rt,
                   why == pend_scene_tgt ? ", its own" : "",
                   (int)pend_scene_tgt);
            for (i = 0; i < KH1_CMD_TARGETS; i++)
                if (tgt[i].pend)
                    printf(" %u (rt %u, used %u)", i, tgt[i].rt, tgt[i].used);
            printf("; done to %u\n", finish_seen);
        }
    }
#else
    (void)at;
#endif
}
extern int kh1_vita_pendlazy;
extern volatile u32 kh1_vita_game_frame;
/* pendlazy=2's check (below): the words each held block had at the frame start the frame-start flush would have written
 * it at, and the blocks whose words changed since with no upload */
static u32 (*lz_old)[64];
static u8 lz_suspect[0x4000];
static u8 lz_cmp[0x4000];    /* lz_old has the words of the frame start after the block was pended */
static u64 lz_fresh[0x4000]; /* and the words uploaded again since */
volatile u32 kh1_vita_pend_lazy_checked, kh1_vita_pend_lazy_changed, kh1_vita_pend_lazy_bad, kh1_vita_pend_lazy_bad_px,
    kh1_vita_pend_lazy_written;
static u64 pend_mask[0x4000];
static u32 pend_own[0x4000]; /* the targets (bit i: tgt[i]) it is pending for */
static u8 pend_24[0x4000];   /* what wrote it: 0 whole words, 1 CT24, 2 / 4 / 6 T4HL / T4HH / T8H (PH_*) */
static u16 pend_list[0x4000];
static u32 pend_n;
static u8 pend_renew[0x4000]; /* pended (again) since the last frame start (pendlazy=2's check) */
static u8 pend_age[0x4000]; /* #482: 1 when the end of a frame has passed since all its words were last uploaded */
static u8 inv_x[2048],
    inv_y[2048]; /* a CT32 page's word (kh1_gsmem_addr at bp 0) -> its pixel */

/* #454 (config blitsel=, default 1; 0 = a blit writes every target's pending uploads first, as before; 2 = 1 with its
 * check; docs/destiny-islands-profile.md "Blits flush only their own targets (#454)"): a blit is a CPU copy between two
 * targets, so only those two targets' pending uploads must be in place.  In Destiny Islands' storm event the others
 * were the slot capture's, and writing them waited for its newest scene.  They now stay pending until their own target
 * is next drawn into, sampled, read back, blitted, stored or presented (pendlazy's rule; each of those flushes it).
 * Three cases where a block held over a blit would end otherwise than the flush at the blit had left it are brought
 * back to that: an upload that would share the block's one mask and format with an older owner (bl_split: the older
 * one written first), a target made again (target(): what was held went to the old memory, so it is dropped), and a
 * target index given to another buffer (pend_add: written at the old place first).
 * The check (2): the words each block had at the blit are compared with the ones it is written with, and every use of
 * a target (a draw into it or with it, a readback, a blit, a store, a read, the present) looks for held blocks that
 * are still not written (a miss: the use saw the target without them) */
int kh1_vita_blitsel = 1;
/* #454 (config blitgpu=, default 1; 0 = as before; 2 = 1 with its check): the storm's blits all go into the slot
 * capture, whose own pending blocks (the whole target) then waited for the scene that last drew or sampled it, so
 * blitsel alone leaves that wait.  While the GPU still has a scene of either target, the blit's flush goes by a copy
 * scene (pendgpu's, no CPU wait) and the blit itself is one more scene, both ordered after the scenes before them; a
 * blit inside one target goes over a third (blit_tmp).  With both targets' scenes done, the CPU copies as before.
 * The check (2) takes the GPU's way for every blit and compares both targets, whole, with what the CPU's way gives
 * (worked out beside them first).  It needs the CPU to see what the GPU drew: on Vita3K, disable-surface-sync: false */
int kh1_vita_blitgpu = 1;
volatile u32 kh1_vita_bg_n, kh1_vita_bg_cpu, kh1_vita_bg_no, kh1_vita_bg_checked, kh1_vita_bg_bad;
static int bg_flush; /* a blit's flush runs: pend_gpu_target takes a staging target already made; 2: also with no scene
                      * in flight (the check) */
volatile u32 kh1_vita_bl_left, kh1_vita_bl_split, kh1_vita_bl_drop, kh1_vita_bl_moved, kh1_vita_bl_looks, kh1_vita_bl_miss,
    kh1_vita_bl_checked, kh1_vita_bl_bad;
static u32 blit_no, pend_bn[0x4000]; /* the blits so far, and the count when a block was pended */
typedef struct {
    u32 own, on, w[64]; /* the targets it was held for, and its words at the first blit since each was uploaded */
    u64 m, fresh;       /* the words held, and those uploaded again since */
} BlRec;
static u32 pend_px(u32 v, int ct24);
/* #497 (config pendhi=, default 1; 0 = as before; 2 = 1 with its count; docs/native-rb.md "Uploads into a target's upper
 * bits"): a T8H, T4HL or T4HH upload owns the top byte of a CT32 word, or one half of it (gsmem.c put_at).  Such a block
 * was written into a target as whole words of GS memory, whose low 24 bits are not what the GPU drew there.  Now only
 * the target's alpha gets the upload's bits; the display (CT24: a pixel has no upper bits) gets nothing, and nothing is
 * pended for it.  These blocks take the CPU's way of partial blocks, not the GPU's copies or the held-block stamps.
 * One format serves a pending block: of a block that a colour upload and an upper-bits one share with different words,
 * all the words are written whole, as before (counted: ph_mixed).
 * 2: the display's are pended too, and each block's pixels that the old way would have changed the colour of are counted
 * when it is flushed (the CPU must see what the GPU drew: on Vita3K only with disable-surface-sync: false) */
int kh1_vita_pendhi = 1;
volatile u32 kh1_vita_ph_up[3], kh1_vita_ph_none, kh1_vita_ph_blk, kh1_vita_ph_mixed, kh1_vita_ph_px, kh1_vita_ph_old;
/* PENDHI-TEST-BEGIN (tests/host/pendhi_test.c builds the lines to PENDHI-TEST-END, and pend_write) */
enum { PH_4HL = 2, PH_4HH = 4, PH_8H = PH_4HL | PH_4HH };
static int pend_fmt(u32 psm) {
    if (psm == KH1_PSMCT24)
        return 1;
    if (!kh1_vita_pendhi)
        return 0;
    return psm == KH1_PSMT8H ? PH_8H : psm == KH1_PSMT4HL ? PH_4HL : psm == KH1_PSMT4HH ? PH_4HH : 0;
}
/* the format of a block with words `had` pending as `old`, when `m` more come as `now` */
static int pend_mix(int old, u64 had, int now, u64 m) {
    if (!had || (old < 2 && now < 2))
        return now;
    if (now < 2) { /* colour over upper bits */
        kh1_vita_ph_mixed += (had & ~m) != 0;
        return now;
    }
    if (old < 2) { /* upper bits over colour: whole words, the two uploads' bits */
        kh1_vita_ph_mixed += (m & ~had) != 0;
        return 0;
    }
    kh1_vita_ph_mixed += old != now && had != m;
    return old | now;
}
/* a target's alpha byte after an upload whose word is v: the upload's bits, the others kept (a8: the 0x80 scale) */
static u8 pend_high_a(u8 a, u32 v, int fmt, const u8 *scale) {
    u32 g = v >> 24, keep = (a + 1u) >> 1; /* (the scale's inverse: exact up to 0x80) */
    if (fmt == PH_4HL)
        g = (keep & 0xF0) | (g & 0x0F);
    else if (fmt == PH_4HH)
        g = (keep & 0x0F) | (g & 0xF0);
    return scale[g];
}
/* PENDHI-TEST-END */
/* every word pending and written whole: the block may go by the GPU's copies, the stamps and the kept words */
static int pend_whole(u32 b) { return pend_mask[b] == ~0ull && pend_24[b] < 2; }
/* two words, as a block of format fmt writes them, for the checks */
static int pend_differ(u32 v, u32 w, int fmt) {
    if (fmt >= 2)
        return ((v ^ w) >> 24 & (fmt == PH_8H ? 0xFFu : fmt == PH_4HL ? 0x0Fu : 0xF0u)) != 0;
    return pend_px(v, fmt) != pend_px(w, fmt);
}
static BlRec *bl_rec;
static u32 bl_key_n, bl_key = ~0u; /* the last draw's targets looked at (nothing pended or flushed since) */
static int bl_held(u32 b) { return kh1_vita_blitsel && pend_own[b] && pend_bn[b] != blit_no; }
static void bl_words(u32 b, u32 *w) {
    if (kh1_pipes_snap)
        memcpy(w, kh1_gsmem_snap_block(b), 256);
    else
        gs_read_block(b, w);
}
/* the check's memory (4.6 MiB), taken at the first frame: in a loaded room there was once none left, and the check
 * then ran on nothing without a word */
static void bl_start(void) {
    static int done;
    if (kh1_vita_blitsel < 2 || done++)
        return;
    bl_rec = calloc(0x4000, sizeof *bl_rec);
    kh1_vita_log(bl_rec ? "kh1-vgl: blitsel check: on\n" : "kh1-vgl: blitsel check: no memory, nothing is checked\n");
}
/* after a blit's flush: the blocks left pending, with the words the flush of them all would have written now */
static void bl_note(void) {
    u32 i, c, w[64];
    if (!bl_rec)
        return;
    for (i = 0; i < pend_n; i++) {
        u32 b = pend_list[i];
        BlRec *e = &bl_rec[b];
        bl_words(b, w);
        for (c = 0; c < 64; c++)
            if (!e->on || (e->fresh >> c & 1))
                e->w[c] = w[c];
        e->own = pend_own[b];
        e->m = pend_mask[b];
        e->fresh = 0;
        e->on = 1;
    }
    bl_key = ~0u;
}
/* block b is about to be written for the targets own: the words it was held with? */
static void bl_check(u32 b, u32 own) {
    BlRec *e = bl_rec ? &bl_rec[b] : 0;
    u32 c, d = 0, w[64];
    if (!e || !e->on || !(own & e->own & pend_own[b]))
        return;
    bl_words(b, w);
    for (c = 0; c < 64; c++)
        if ((e->m & ~e->fresh) >> c & 1)
            d += pend_differ(w[c], e->w[c], pend_24[b]);
    kh1_vita_bl_checked++;
    if (d && kh1_vita_bl_bad++ < 16)
        kh1_vita_log("kh1-vgl: blitsel check: game frame %u: block %04x written with %u pixels other than at the blit it was "
                     "held over (targets %08x)\n", kh1_vita_game_frame, b, d, own & pend_own[b]);
    if (!(e->own &= ~own))
        e->on = 0;
}
/* target t is used now (a draw, a read, a copy): no block held for it over a blit may still be pending */
static void bl_look(const Target *t, const char *how) {
    u32 i, ti = (u32)(t - tgt), n = 0;
    if (kh1_vita_blitsel < 2 || !bl_rec || t < tgt || t >= tgt + KH1_CMD_TARGETS)
        return;
    kh1_vita_bl_looks++;
    for (i = 0; i < pend_n; i++)
        n += pend_own[pend_list[i]] >> ti & 1 && bl_rec[pend_list[i]].on;
    if (n && kh1_vita_bl_miss++ < 16)
        kh1_vita_log("kh1-vgl: blitsel check: game frame %u: target %u (rt %u, fbp %03x) used by a %s with %u blocks held over "
                     "a blit not written\n", kh1_vita_game_frame, ti, t->rt, t->fbp, how, n);
}
static void pend_write(Target *t, u32 b, u64 m, int ct24);
static void ps_store(u32 ti, Target *t, u32 b, int ct24);
static void ps_forget_block(u32 ti, const Target *t, u32 b);
static void wait_scene(u32 n, int at);
/* an upload of words m for target t meets block b held over a blit: one mask and one format serve all its owners, so
 * unless the two uploads give each owner what the flush at the blit had, the older one is written first */
static void bl_split(u32 t, u32 b, u64 m, int ct24) {
    u32 own = pend_own[b], j, same = (own & ~(1u << t)) == 0;
    u64 old = pend_mask[b];
    if (same ? !(old & ~m) || pend_24[b] == ct24 : old == m && pend_24[b] == ct24)
        return;
    if (kh1_vita_blitsel >= 2)
        bl_check(b, own);
    for (j = 0; j < KH1_CMD_TARGETS; j++)
        if (own >> j & 1 && tgt[j].mem) {
            pal_after(&tgt[j], "a split upload");
            wait_scene(tgt[j].used, 1);
            pres_wait(&tgt[j], "a split upload"); /* #510 */
            if (pend_whole(b))
                ps_store(j, &tgt[j], b, pend_24[b]);
            else
                ps_forget_block(j, &tgt[j], b);
            pend_write(&tgt[j], b, old, pend_24[b]);
        }
    pend_own[b] = 0; /* (its place in the list kept: pend_block names the new owner) */
    pend_mask[b] = 0;
    kh1_vita_bl_split++;
}
/* a block's words m written for target t (its index); a block two overlapping
 * targets wait for is written to both (the words lie in both one's pages) */
static void pend_block(u32 t, u32 b, u64 m, int ct24) {
    b &= 0x3FFF;
    if (bl_held(b)) {
        bl_split(t, b, m, ct24);
        if (!(pend_own[b] & ~(1u << t)))
            pend_bn[b] = blit_no; /* (else still held for another target) */
        if (bl_rec)
            bl_rec[b].fresh |= m;
        if (!pend_own[b]) {
            pend_own[b] = 1u << t;
            if (bl_rec)
                bl_rec[b].on = 0;
        }
    } else if (!pend_own[b])
        pend_bn[b] = blit_no;
    else if (bl_rec)
        bl_rec[b].fresh |= m;
    if (!pend_own[b]) {
        pend_mask[b] = 0;
        pend_list[pend_n++] = (u16)b;
        lz_cmp[b] = 0;
    }
    if (!(pend_mask[b] & ~m)) /* (every word held uploaded again) */
        pend_age[b] = 0;
    lz_fresh[b] |= m;
    pend_renew[b] = 1;
    if (m == ~0ull)
        lz_suspect[b] = 0; /* (every word uploaded again: the frame-start flush would write the new ones too) */
    pend_own[b] |= 1u << t;
    pend_24[b] = (u8)pend_mix(pend_24[b], pend_mask[b], ct24, m);
    pend_mask[b] |= m;
}

/* GS memory's words in the pending blocks into the targets' pixels, the alpha
 * on the 0x80 scale */
static u8 a8[256];
static int a8_made;
static void
pend_blk_table(void); /* pend_write's whole-block table, made with the others */
static int blk_neon;  /* 0.0.13, below */
static int blk_ok;
static const u8 pend_col[2][8];
static u8 blk_word[64];
static u8 ps_cell[4][8];
static void pend_tables(void) {
    u32 c;
    if (!a8_made) {
        u32 x, y;
        for (c = 0; c < 256; c++)
            a8[c] = (u8)kh1_blend_store_alpha(c);
        for (y = 0; y < 32; y++)
            for (x = 0; x < 64; x++) {
                u32 a = kh1_gsmem_addr(KH1_PSMCT32, 0, 1, x, y);
                inv_x[a] = (u8)x;
                inv_y[a] = (u8)y;
            }
        pend_blk_table();
        for (c = 0; c < 32; c++)
            ps_cell[inv_y[c * 64] >> 3 & 3][inv_x[c * 64] >> 3 & 7] = (u8)c;
#if defined(__ARM_NEON__) || defined(__ARM_NEON)
        blk_neon = blk_ok;
        for (y = 0; y < 8 && blk_neon; y++)
            for (x = 0; x < 8; x++)
                if (blk_word[y * 8 + x] != (y >> 1) * 16 + pend_col[y & 1][x]) {
                    blk_neon = 0;
                    break;
                }
        for (c = 0; c < 256 && blk_neon; c++)
            if (a8[c] != (c >= 128 ? 255 : c > 64 ? 2 * c - 1 : 2 * c))
                blk_neon = 0;
#endif
        kh1_vita_log("kh1-vgl: target uploads: %s\n",
                     blk_neon ? "NEON rows (CT32 column order)"
                              : "scalar rows");
        a8_made = 1;
    }
}
/* the value a target pixel holds for GS word v */
static u32 pend_px(u32 v, int ct24) {
    return ct24 ? (v & 0xFFFFFF) | 0x80000000u
                : (v & 0xFFFFFF) | (u32)a8[v >> 24] << 24;
}
/* 2026-11-02 (pendfast=1, the default; 0 the word-by-word writes below for
 * every block): a block with all 64 words written and wholly inside the target
 * goes in as 8 rows of 8 pixels, each row put together first and stored as one
 * 32-byte run (the fight's frame-start flush: ~620 such blocks a frame into the
 * slot capture and the off-screen buffer, ~0.5 s a 2.2 s window on the Vita's
 * GPU thread as 64 scattered word stores each).  The same pixels and values */
int kh1_vita_pendfast = 1;
static u8 blk_word[64]
    __attribute__((unused)); /* (declared above) a CT32 block's pixel (y * 8 +
                                x) -> its word; 0xFF until made (pend_tables) */
static int blk_ok; /* every block of a page holds its words the same way (else
                      no fast path) */
/* 0.0.13: CT32's column order (each pair of rows is 16 words: even row
 * 0,1,4,5,8,9,12,13, odd 2,3,6,7,...) and kh1_blend_store_alpha as 2a (a <=
 * 64), 2a - 1 (a < 128), 255: then a block's rows convert 4 pixels at a time */
static const u8 pend_col[2][8] = { { 0, 1, 4, 5, 8, 9, 12, 13 },
                                   { 2, 3, 6, 7, 10, 11, 14, 15 } };
#if defined(__ARM_NEON__) || defined(__ARM_NEON)
static inline uint32x4_t pend_px4(uint32x4_t v, int ct24) {
    uint32x4_t rgb = vandq_u32(v, vdupq_n_u32(0xFFFFFF)), a, t;
    if (ct24)
        return vorrq_u32(rgb, vdupq_n_u32(0x80000000u));
    a = vshrq_n_u32(v, 24);
    t = vaddq_u32(vshlq_n_u32(a, 1),
                  vcgtq_u32(a, vdupq_n_u32(64))); /* 2a, minus 1 above 64 */
    t = vbslq_u32(vcgeq_u32(a, vdupq_n_u32(128)), vdupq_n_u32(255), t);
    return vorrq_u32(rgb, vshlq_n_u32(t, 24));
}
#endif
static void pend_blk_table(void) {
    u32 k, c;
    memset(blk_word, 0xFF, sizeof blk_word);
    blk_ok = 1;
    for (k = 0; k < 32 && blk_ok; k++) {
        u32 bx = inv_x[k * 64], by = inv_y[k * 64];
        for (c = 0; c < 64; c++) {
            u32 a = k * 64 + c, lx = inv_x[a] - bx, ly = inv_y[a] - by;
            if (lx >= 8 || ly >= 8 ||
                (k ? blk_word[ly * 8 + lx] != c
                   : blk_word[ly * 8 + lx] != 0xFF)) {
                blk_ok = 0;
                break;
            }
            if (!k)
                blk_word[ly * 8 + lx] = (u8)c;
        }
    }
}
/* stage 4 finish (gsmem.h kh1_gsmem_pendsrc, config pendsrc=): a whole CT32 block the frame copy only noted (its bytes
 * still in their source: the large uploads with ldsrc, renderer B's bound uploads) goes into the target straight from
 * the source's rows, not decoded into the copy first and read back.  1 when written so; 2 also checks it against the
 * block decoded into the copy (the watchdog's pendsrc line) */
volatile u32 kh1_vita_pendsrc_n, kh1_vita_pendsrc_checked, kh1_vita_pendsrc_bad;
static int pend_src(Target *t, u32 b, u32 rel, u32 x0, u32 y0, int ct24) {
    u32 sw, a = (rel & 31) * 64, bx = x0 + inv_x[a], by = y0 + inv_y[a], y, c;
    const u32 *s = kh1_gsmem_snap_src32(b, &sw), *r;
    if (!s || bx + 8 > t->w || by + 8 > t->h)
        return 0;
    for (y = 0, r = s; y < 8; y++, r += sw) {
        u32 *d = (u32 *)t->mem + (by + y) * t->stride + bx;
#if defined(__ARM_NEON__) || defined(__ARM_NEON)
        if (blk_neon) {
            vst1q_u32(d, pend_px4(vld1q_u32(r), ct24));
            vst1q_u32(d + 4, pend_px4(vld1q_u32(r + 4), ct24));
            continue;
        }
#endif
        for (c = 0; c < 8; c++)
            d[c] = pend_px(r[c], ct24);
    }
    kh1_vita_pendsrc_n++;
    if (kh1_gsmem_pendsrc == 2) { /* (the copy's block: the note decoded) */
        const u32 *w = kh1_gsmem_snap_block(b);
        u32 bad = 0;
        for (y = 0; y < 8; y++)
            for (c = 0; c < 8; c++)
                bad |= ((u32 *)t->mem)[(by + y) * t->stride + bx + c] != pend_px(w[blk_word[y * 8 + c]], ct24);
        kh1_vita_pendsrc_checked++;
        kh1_vita_pendsrc_bad += bad;
    }
    return 1;
}
static void pend_write(Target *t, u32 b, u64 m, int ct24) {
    u32 words[64], rel, pg, x0, y0, c;
    pend_tables();
    if (!t->mem || !t->fbw)
        return;
    rel = (b - t->fbp * 32) & 0x3FFF;
    pg = rel >> 5;
    x0 = pg % t->fbw * 64;
    y0 = pg / t->fbw * 32;
    if (x0 >= t->w || y0 >= t->h)
        return;
    t->wver++;
    PC(PC_PEND_BLK);
    if (lz_cmp[b & 0x3FFF] && lz_old) { /* pendlazy=2: written with other words than the frame-start flush's? */
        const u32 *w = kh1_gsmem_snap_block(b);
        u64 held = m & ~lz_fresh[b & 0x3FFF];
        u32 d = 0;
        for (c = 0; c < 64; c++)
            if ((held >> c & 1) && pend_differ(w[c], lz_old[b & 0x3FFF][c], ct24))
                d++;
        lz_suspect[b & 0x3FFF] = 0;
        kh1_vita_pend_lazy_written += held != 0;
        if (d) {
            kh1_vita_pend_lazy_bad_px += d;
            if (kh1_vita_pend_lazy_bad++ < 16)
                kh1_vita_log("kh1-vgl: pendlazy check: game frame %u: block %04x written into a target (rt %u, fbp %03x) with %u "
                             "pixels other than the frame-start flush would have written\n", kh1_vita_game_frame, b & 0x3FFF,
                             t->rt, t->fbp, d);
        }
    }
    static u32 smp;
    SceUInt64 st0 = 0, st1 = 0;
    int whole = m == ~0ull && ct24 < 2, sample = whole && !(++smp & 31);
    const u32 *src = words;
    if (sample)
        st0 = sceKernelGetProcessTimeWide();
    if (whole && kh1_pipes_snap && kh1_gsmem_pendsrc && kh1_vita_pendfast && blk_ok &&
        pend_src(t, b, rel, x0, y0, ct24)) {
        kh1_vita_gsreads_src++;
        return; /* stage 4 finish: from the source */
    }
    if (kh1_pipes_snap && kh1_vita_gsreadsrc && kh1_gsmem_snap_src_block(b, words))
        kh1_vita_gsreads_src++; /* #328: the note's source decoded here, the copy untouched */
    else if (kh1_pipes_snap) {
        src = kh1_gsmem_snap_block(
            b); /* 0.0.11: in place, not copied out (~2 us a block of misses) */
        kh1_vita_gsreads++;
        kh1_vita_gsreads_k[0]++;
        GSPROV_BLK(0, b);
    } else
        gs_read_block(b, words);
    if (sample)
        st1 = sceKernelGetProcessTimeWide();
    if (whole && kh1_vita_pendfast && blk_ok) {
        u32 a = (rel & 31) * 64, bx = x0 + inv_x[a], by = y0 + inv_y[a], y,
            row[8];
        if (bx + 8 <= t->w && by + 8 <= t->h) {
            const u8 *wi = blk_word;
#if defined(__ARM_NEON__) || defined(__ARM_NEON)
            if (blk_neon) {
                u32 cl;
                for (cl = 0; cl < 4; cl++) {
                    const u32 *q = src + cl * 16;
                    uint32x4_t q0 = vld1q_u32(q), q1 = vld1q_u32(q + 4),
                               q2 = vld1q_u32(q + 8), q3 = vld1q_u32(q + 12);
                    u32 *d = (u32 *)t->mem + (by + cl * 2) * t->stride + bx;
                    vst1q_u32(d, pend_px4(vcombine_u32(vget_low_u32(q0),
                                                       vget_low_u32(q1)),
                                          ct24));
                    vst1q_u32(d + 4, pend_px4(vcombine_u32(vget_low_u32(q2),
                                                           vget_low_u32(q3)),
                                              ct24));
                    d += t->stride;
                    vst1q_u32(d, pend_px4(vcombine_u32(vget_high_u32(q0),
                                                       vget_high_u32(q1)),
                                          ct24));
                    vst1q_u32(d + 4, pend_px4(vcombine_u32(vget_high_u32(q2),
                                                           vget_high_u32(q3)),
                                              ct24));
                }
                y = 8;
            }
#endif
            for (y = blk_neon ? 8 : 0; y < 8; y++, wi += 8) {
                u32 *dst = (u32 *)t->mem + (by + y) * t->stride + bx;
                for (c = 0; c < 8; c++)
                    row[c] = pend_px(src[wi[c]], ct24);
#if defined(__ARM_NEON__) || defined(__ARM_NEON)
                vst1q_u32(dst, vld1q_u32(row)); /* 0.0.11: two 16-byte stores,
                                                   not a 32-byte memcpy call */
                vst1q_u32(dst + 4, vld1q_u32(row + 4));
#else
                memcpy(dst, row, sizeof row);
#endif
            }
            if (sample) {
                kh1_vita_pend_smp++;
                kh1_vita_pend_smp_read_ns += (u32)(st1 - st0) * 1000;
                kh1_vita_pend_smp_write_ns +=
                    (u32)(sceKernelGetProcessTimeWide() - st1) * 1000;
            }
#ifdef KH1_HOST
            { /* KH1_HOST_PENDCHECK=1: each word's pixel as the word-by-word
                 path places it, compared */
                static int chk = -1;
                static u32 nblk, nbad;
                if (chk < 0)
                    chk = getenv("KH1_HOST_PENDCHECK") != 0;
                if (chk) {
                    for (c = 0; c < 64; c++) {
                        u32 aa = (rel & 31) * 64 + c, xx = x0 + inv_x[aa],
                            yy = y0 + inv_y[aa];
                        if (((u32 *)t->mem)[yy * t->stride + xx] !=
                            pend_px(src[c], ct24))
                            nbad++;
                    }
                    if (++nblk % 50000 == 0 || (nbad && nbad < 65))
                        printf("kh1-gxm-pendcheck: %u whole blocks written, %u "
                               "pixels differ\n",
                               nblk, nbad);
                }
            }
#endif
            return;
        }
    }
    kh1_vita_ph_blk += ct24 >= 2;
    for (c = 0; c < 64; c++) {
        u32 a = (rel & 31) * 64 + c, x = x0 + inv_x[a], y = y0 + inv_y[a],
            v = src[c];
        if (!(m >> c & 1) || x >= t->w || y >= t->h)
            continue;
        if (ct24 >= 2) { /* #497: the alpha alone (the target's last scene is done: the partial blocks' way) */
            u8 *p = t->mem + (y * t->stride + x) * 4;
            if (kh1_vita_pendhi >= 2) {
                kh1_vita_ph_px++;
                kh1_vita_ph_old += ((*(u32 *)p ^ v) & 0xFFFFFF) != 0;
            }
            if (t->rt != KH1_RT_DISPLAY)
                p[3] = pend_high_a(p[3], v, ct24, a8);
            continue;
        }
        ((u32 *)t->mem)[y * t->stride + x] = pend_px(v, ct24);
    }
}

/* 2026-11-14 (config pendsame=, default 1; 0 = every pending block is written, as before; 2 = on, with its check; 3 = the
 * check with the draws' forgetting left out, which must then report stale blocks: the check's own test).
 * A pending whole block is not written when its target still holds the same words.  The words a pending block is written
 * with come from the frame copy of GS memory, the frame's last state, whatever point of the frame its upload came at: a
 * block the game streams through the slot three times a picture is written three times with the same 64 words, and
 * mostly with the words it had the picture before.  Kept per target and block: the words last written whole (8 KiB a
 * page of the target, taken when first written) and whether the target's pixels still are those words.  They stop
 * being so (the block is forgotten) where a draw into the target could have changed them: every block the draw's
 * scissor rectangle touches (SET_REGION's, the whole target until the first); a blit into the target and a target made
 * again forget all its blocks; a partly written block is forgotten.  The GPU's own copy of pending blocks (pendgpu)
 * skips the same blocks.  The check reads the target's pixels of every block it keeps (after a wait for the target's
 * last scene) and compares them with what the write would have put there. */
int kh1_vita_pendsame = 0; /* off since the Vita runs of 0.6.76: the compare costs what the write did (docs/target-uploads.md) */
/* 2026-11-15 (config upstamp=, default 1; 0 = off; 2 = on, with its checks; 3 = the checks with the draws' forgetting
 * left out, the checks' own test; docs/target-uploads.md "Stamps"): pendsame's test without reading the block.  The
 * frame copy of GS memory carries three words a block that name its bytes (gsmem.c blk_id, kh1_gsmem_snap_id: the
 * content hash the uploads leave, a waiting source's key and place, or the number of the last store that changed it),
 * and the same three for the same block mean the same 256 bytes.  Per target and block the three words it was last
 * written whole with are kept (512 bytes a page of the target) in place of pendsame's 64 words; a pending whole block
 * whose three words are the ones kept, in a target that still holds it (pendsame's forgetting by the draws, and
 * pendunder's blocks held under a covering draw: both as they were), is not written: one 16-byte line read from each
 * table against the block's 256 bytes read from the copy and 256 from the kept words.
 * The checks (2): the 64 words are kept as well, as pendsame keeps them; a block the stamp leaves out is compared with
 * them (a difference is counted, logged and the block written) and its pixels in the target with its words (pendsame=2's
 * check); a block written though its words are the kept ones is counted (what the stamp misses); and gsmem.c compares
 * every block a frame copy takes with the same id as the copy before with its bytes then (kh1_gsmem_idchk) */
int kh1_vita_upstamp = 1;
volatile u32 kh1_vita_upstamp_hit[4], kh1_vita_upstamp_miss[4], kh1_vita_upstamp_checked, kh1_vita_upstamp_bad,
    kh1_vita_upstamp_missed;
volatile u32 kh1_vita_pend_all_us, kh1_vita_pend_all_n; /* the flushes with something pending: their whole time (the
                                                           tests, the waits for the GPU, the writes, the GPU's copies) */
#define PS_ON (kh1_vita_upstamp || kh1_vita_pendsame)
static u32 (*ps_ip[KH1_CMD_TARGETS][512])[4]; /* upstamp: a page's 32 blocks' ids as last written */
volatile u32 kh1_vita_pendsame_kept, kh1_vita_pendsame_new, kh1_vita_pendsame_forgot, kh1_vita_pendsame_checked,
    kh1_vita_pendsame_bad, kh1_vita_pendsame_bad_px, kh1_vita_pendsame_kept_rt[8], kh1_vita_pend_site_w[10],
    kh1_vita_pend_site_k[10], kh1_vita_pend_up_rt[8];
static u32 pend_site = 5; /* who asked for the flush: 0 the frame's start, 1 a scene's begin for its own target, 2 for a
                           * target it samples, 3 a texture bind in a scene, 4 a CLUT readback, 5 not named, 6 a blit, 7 a
                           * store, 8 a target read (kh1_vita_gxm_target), 9 the frame's end (the display's present).  Set
                           * right before the flush; pend_flush_sel leaves it at 5 on every way out (#454: its pendskip
                           * return did not, and the next blit's flush was counted under the caller before it) */
/* #454: the CPU's waits in pend_flush_sel by caller (above) and by the kind of target waited for: count, us */
volatile u32 kh1_vita_pend_wait_by[10][8][2];
/* #454: the blits (KH1_GXM_BLIT) by the kinds of source and destination: count, pixels, waits for the two targets' own
 * scenes, us in the pending uploads' flush, in that wait, in the copy; the last two: blits with another target's
 * uploads pending, the blits whose source is not a target (GS memory's words: an upload) */
volatile u32 kh1_vita_blit_k[8][8][6], kh1_vita_blit_others, kh1_vita_blit_gs;
/* #454: the waits in the blits' flush by whose scene it was: the blit's destination, its source, another target */
volatile u32 kh1_vita_blit_whose[3][2];
static const Target *blit_s, *blit_d; /* the blit whose flush runs */
static u32 *ps_pg[KH1_CMD_TARGETS][512]; /* a page's 32 blocks' words as last written (block or row order: ps_ok) */
static u8 ps_ok[KH1_CMD_TARGETS][0x4000]; /* by the block's place in the target: 0 not held; 1 held, words in block
                                             order; 2 held, in pixel rows (written from the source); | 4 written as CT24 */
static u32 ps_nok[KH1_CMD_TARGETS];       /* the blocks held */
static struct {
    const u8 *mem;
    u32 fbp, fbw, w, h;
} ps_id[KH1_CMD_TARGETS];
static u8 ps_cell[4][8]; /* a page's 8 x 8 pixel cell (y / 8, x / 8) -> its block */
static void wait_scene(u32 n, int at);
static u32 ps_nu[KH1_CMD_TARGETS];
static void ps_reset(u32 ti) {
    if (ps_nok[ti]) {
        kh1_vita_pendsame_forgot += ps_nok[ti];
        memset(ps_ok[ti], 0, sizeof ps_ok[ti]);
        ps_nok[ti] = 0;
    }
    ps_nu[ti] = 0;
}
static void ps_sync(u32 ti, const Target *t) {
    if (ps_id[ti].mem != t->mem || ps_id[ti].fbp != t->fbp || ps_id[ti].fbw != t->fbw || ps_id[ti].w != t->w ||
        ps_id[ti].h != t->h) {
        ps_reset(ti);
        ps_id[ti].mem = t->mem;
        ps_id[ti].fbp = t->fbp;
        ps_id[ti].fbw = t->fbw;
        ps_id[ti].w = t->w;
        ps_id[ti].h = t->h;
    }
}
/* 2026-11-14 (config pendunder=, default 1; 0 = off; 2 = on, with its check): the blocks under the shadow's sprite.
 * pendsame alone keeps a third of the slot capture's blocks: the others lie under the sprite each shadow draws into the
 * capture (128 x 128 or 196 x 162 of its 256 x 192), are forgotten by that draw and written again before the next one,
 * which overwrites them at once.  That sprite's shader keeps FBMSK's bits of the target (0x00000001: red's lowest bit,
 * fetch 2) and replaces every other bit, so of a block written under it only those bits are ever seen.
 * A held block a draw with kept bits M goes over is not forgotten but held "under M": the target's pixels still are its
 * words in the bits M (a draw that keeps none forgets it, as before; a draw that does not keep all of M forgets it).
 * A pending block held under M whose words are still the same is not written when the scene about to begin on its
 * target starts with a draw that (a) covers every pixel of the block: two triangles that make a rectangle, the block
 * inside it by at least half a pixel and inside the draw's scissor rectangle, no depth buffer, no stencil, no blend, no
 * alpha test or discard, the whole colour mask, depth in range, (b) keeps no bit outside M, and (c) nothing reads the
 * target between the scene's begin and that draw (only programs, uniforms, the region and textures other than the
 * target itself are set).  With the write the pixel is the block's word and then (sprite & ~Mk) | (word & Mk); without
 * it, it is (sprite & ~Mk) | (pixel & Mk), and the pixel's bits Mk are the word's.  If that first draw is not made
 * after all (a skipped draw), the blocks left out are written then.
 * The check (2): each block left out has its pixels' bits M compared with its words' (after a wait), then its other
 * bits set to a marker value; at the scene's end no pixel of those blocks may still be the marker (the draw covered
 * them all).  Counted on the pendunder line. */
int kh1_vita_pendunder = 1; /* (2026-11-15: on again with upstamp, which makes a block left out cost next to nothing; it does
                              * nothing with upstamp=0 pendsame=0) */
volatile u32 kh1_vita_pendunder_kept, kh1_vita_pendunder_put, kh1_vita_pendunder_paid, kh1_vita_pendunder_checked,
    kh1_vita_pendunder_bad, kh1_vita_pendunder_bad_px, kh1_vita_pendunder_marked, kh1_vita_pendunder_left,
    kh1_vita_pendunder_looks, kh1_vita_pendunder_look_ok;
static u32 ps_um[KH1_CMD_TARGETS]; /* the bits the blocks held "under" (ps_ok & 8) still hold */
static u32 ps_nu[KH1_CMD_TARGETS]; /* how many are */
static struct {
    int on, x0, y0, x1, y1; /* the pixels the first draw of the scene about to begin is sure to write */
    u32 ti, keep;           /* its target and the bits it keeps */
} ps_la;
static u16 ps_owed[0x4000]; /* the blocks left out for that draw (| 0x8000: written as CT24), until it is made */
static u32 ps_owed_n, ps_owed_ti;
static u16 ps_mark[0x4000]; /* check mode: the blocks marked, by their place in the target */
static u32 ps_mark_n, ps_mark_ti;
#define PS_MARKER 0x5AC3A53Cu
static void ps_drop(u32 ti, u32 rel) {
    if (ps_ok[ti][rel]) {
        if (ps_ok[ti][rel] & 8)
            ps_nu[ti]--;
        ps_ok[ti][rel] = 0;
        ps_nok[ti]--;
        kh1_vita_pendsame_forgot++;
    }
}
/* the blocks of target ti a draw scissored to (x0, y0) .. (x1, y1) may have changed: forgotten, or with `keep` (the
 * bits of the target the draw keeps) held under those bits */
static void ps_forget_rect(u32 ti, const Target *t, int x0, int y0, int x1, int y1, u32 keep) {
    u32 cx, cy;
    if (!ps_nok[ti])
        return;
    ps_sync(ti, t);
    if (!ps_nok[ti] || !t->fbw)
        return;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)t->w) x1 = (int)t->w;
    if (y1 > (int)t->h) y1 = (int)t->h;
    if (x0 >= x1 || y0 >= y1)
        return;
    if (!kh1_vita_pendunder)
        keep = 0;
    if (!keep && !x0 && !y0 && x1 == (int)t->w && y1 == (int)t->h) {
        ps_reset(ti);
        return;
    }
    pend_tables();
    for (cy = (u32)y0 >> 3; cy <= (u32)(y1 - 1) >> 3; cy++)
        for (cx = (u32)x0 >> 3; cx <= (u32)(x1 - 1) >> 3; cx++) {
            u32 px = cx >> 3, rel;
            u8 f;
            if (px >= t->fbw)
                continue;
            rel = ((cy >> 2) * t->fbw + px) * 32 + ps_cell[cy & 3][cx & 7];
            if (rel >= 0x4000 || !(f = ps_ok[ti][rel]))
                continue;
            if (!keep)
                ps_drop(ti, rel);
            else if (f & 8) {
                if (ps_um[ti] & ~keep) /* (the draw does not keep all the bits it was held under) */
                    ps_drop(ti, rel);
            } else {
                if (!ps_nu[ti])
                    ps_um[ti] = keep;
                if (ps_um[ti] != keep)
                    ps_drop(ti, rel);
                else {
                    ps_ok[ti][rel] = f | 8;
                    ps_nu[ti]++;
                    kh1_vita_pendunder_put++;
                }
            }
        }
}
static void ps_forget_block(u32 ti, const Target *t, u32 b) {
    if (ps_nok[ti])
        ps_drop(ti, (b - t->fbp * 32) & 0x3FFF);
}
/* 1: target ti still holds pending block b's words (b whole), or holds them in the bits the draw about to go over it
 * keeps: no write.  0: to be written (ps_store then) */
static int ps_test(u32 ti, Target *t, u32 b, int ct24) {
    u32 rel, pg, a, bx, by, sw = 0, y, c, want, f, keep = ~0u, kind = 0;
    const u32 *s = 0, *w = 0, *h;
    int st = kh1_vita_upstamp, words = !st || st >= 2, eq = 1, same = 1;
    if (!PS_ON || !kh1_pipes_snap || !kh1_vita_pendfast || !t->mem || !t->fbw)
        return 0;
    pend_tables();
    if (!blk_ok || lz_suspect[b & 0x3FFF])
        return 0;
    ps_sync(ti, t);
    rel = (b - t->fbp * 32) & 0x3FFF;
    pg = rel >> 5;
    if (!(f = ps_ok[ti][rel]) || (words && !ps_pg[ti][pg]) || (st && !ps_ip[ti][pg]))
        return 0;
    a = (rel & 31) * 64;
    bx = pg % t->fbw * 64 + inv_x[a];
    by = pg / t->fbw * 32 + inv_y[a];
    if (f & 8) { /* held under ps_um: only for the covering draw that keeps no other bit */
        if (!ps_la.on || ps_la.ti != ti || (ps_la.keep & ~ps_um[ti]) || (int)bx < ps_la.x0 || (int)by < ps_la.y0 ||
            (int)bx + 8 > ps_la.x1 || (int)by + 8 > ps_la.y1 || ps_owed_n >= 0x4000)
            return 0;
        keep = ps_um[ti];
    }
    want = ct24 ? 4 : 0;
    if (st) { /* upstamp: the block's id in the frame copy against the one it was written with */
        const u32 *id = kh1_gsmem_snap_id[b & 0x3FFF], *hid = ps_ip[ti][pg][rel & 31];
        kind = id[2] & 3;
        eq = (f & 4) == want && kind && id[0] == hid[0] && id[1] == hid[1] && id[2] == hid[2];
        if (!eq && !words) {
            kh1_vita_upstamp_miss[kind]++;
            return 0;
        }
    }
    if (words) { /* pendsame, and upstamp's check: the words themselves */
        h = ps_pg[ti][pg] + (rel & 31) * 64;
        s = kh1_gsmem_pendsrc ? kh1_gsmem_snap_src32(b, &sw) : 0;
        if (s) {
            same = (f & 7) == (want | 2);
            for (y = 0; y < 8 && same; y++)
                same = !memcmp(h + y * 8, s + y * sw, 32);
        } else {
            w = kh1_gsmem_snap_block(b);
            same = (f & 7) == (want | 1) && !memcmp(h, w, 256);
        }
        if (st && !same && (f & 4) == want && (f & 3) != (s ? 2u : 1u)) {
            /* (upstamp's check: kept in rows and read as a block now, or the other way: pendsame calls that another
             * block; the check compares the words) */
            same = 1;
            for (y = 0; y < 8 && same; y++)
                for (c = 0; c < 8; c++)
                    if (s ? h[blk_word[y * 8 + c]] != s[y * sw + c] : h[y * 8 + c] != w[blk_word[y * 8 + c]]) {
                        same = 0;
                        break;
                    }
        }
        if (st) {
            if (eq) {
                kh1_vita_upstamp_checked++;
                if (!same) {
                    if (kh1_vita_upstamp_bad++ < 16)
                        kh1_vita_log("kh1-vgl: upstamp check: game frame %u: block %04x (target rt %u, fbp %03x) has the id it "
                                     "was written with (kind %u, %08x %08x) and other words\n", kh1_vita_game_frame, b & 0x3FFF,
                                     t->rt, t->fbp, kind, kh1_gsmem_snap_id[b & 0x3FFF][0], kh1_gsmem_snap_id[b & 0x3FFF][1]);
                    return 0;
                }
            } else {
                kh1_vita_upstamp_miss[kind]++;
                kh1_vita_upstamp_missed += (u32)same;
                return 0;
            }
        } else if (!same)
            return 0;
    }
    if (st)
        kh1_vita_upstamp_hit[kind]++;
    kh1_vita_pend_site_k[pend_site]++;
    if (f & 8) {
        kh1_vita_pendunder_kept++;
        ps_owed[ps_owed_n++] = (u16)((b & 0x3FFF) | (ct24 ? 0x8000 : 0));
        ps_owed_ti = ti;
    } else {
        kh1_vita_pendsame_kept++;
        kh1_vita_pendsame_kept_rt[t->rt < 8 ? t->rt : 7]++;
    }
    if ((f & 8 ? kh1_vita_pendunder == 2 : kh1_vita_pendsame >= 2) || st >= 2) {
        u32 d = 0;
        int mk = (f & 8) && kh1_vita_pendunder == 2;
        if (!words) { /* (pendunder=2 with upstamp=1: the words for the marker) */
            s = kh1_gsmem_pendsrc ? kh1_gsmem_snap_src32(b, &sw) : 0;
            if (!s)
                w = kh1_gsmem_snap_block(b);
        }
        wait_scene(t->used, 1);
        if (mk)
            pres_wait(t, "pendunder's marker"); /* #510 */
        for (y = 0; y < 8; y++)
            for (c = 0; c < 8; c++) {
                u32 *q = (u32 *)t->mem + (by + y) * t->stride + bx + c, v = pend_px(s ? s[y * sw + c] : w[blk_word[y * 8 + c]], ct24);
                d += ((*q ^ v) & keep) != 0;
                if (mk) /* (the marker: the draw must replace it) */
                    *q = (PS_MARKER & ~keep) | (v & keep);
            }
        if (f & 8) {
            kh1_vita_pendunder_checked++;
            if (mk) {
                t->wver++;
                if (ps_mark_n < 0x4000) {
                    ps_mark[ps_mark_n++] = (u16)rel;
                    ps_mark_ti = ti;
                }
            }
        } else
            kh1_vita_pendsame_checked++;
        if (d) {
            if (f & 8)
                kh1_vita_pendunder_bad_px += d, kh1_vita_pendunder_bad++;
            else
                kh1_vita_pendsame_bad_px += d, kh1_vita_pendsame_bad++;
            if (kh1_vita_pendsame_bad + kh1_vita_pendunder_bad <= 16)
                kh1_vita_log("kh1-vgl: %s check: game frame %u: block %04x kept in a target (rt %u, fbp %03x, at %u, %u) "
                             "whose pixels differ from its words in %u places (bits %08x)\n", f & 8 ? "pendunder" : "pendsame",
                             kh1_vita_game_frame, b & 0x3FFF, t->rt, t->fbp, bx, by, d, keep);
        }
    }
    return 1;
}
/* whole block b is about to be written into target ti: its words kept */
static void ps_store(u32 ti, Target *t, u32 b, int ct24) {
    u32 rel, pg, a, sw = 0, y, want = ct24 ? 4 : 0;
    const u32 *s;
    u32 *h;
    int st = kh1_vita_upstamp, words = !st || st >= 2;
    if (!PS_ON || !kh1_pipes_snap || !kh1_vita_pendfast || !t->mem || !t->fbw)
        return;
    pend_tables();
    if (!blk_ok)
        return;
    ps_sync(ti, t);
    rel = (b - t->fbp * 32) & 0x3FFF;
    pg = rel >> 5;
    a = (rel & 31) * 64;
    /* (a block over the target's edge is written in part: never held) */
    if (pg % t->fbw * 64 + inv_x[a] + 8 > t->w || pg / t->fbw * 32 + inv_y[a] + 8 > t->h ||
        (words && !ps_pg[ti][pg] && !(ps_pg[ti][pg] = malloc(32 * 256))) ||
        (st && !ps_ip[ti][pg] && !(ps_ip[ti][pg] = malloc(32 * sizeof **ps_ip[0]))) ||
        (st && !kh1_gsmem_snap_id[b & 0x3FFF][2])) {
        ps_forget_block(ti, t, b);
        return;
    }
    if (st)
        memcpy(ps_ip[ti][pg][rel & 31], kh1_gsmem_snap_id[b & 0x3FFF], 12);
    if (words) {
        h = ps_pg[ti][pg] + (rel & 31) * 64;
        s = kh1_gsmem_pendsrc ? kh1_gsmem_snap_src32(b, &sw) : 0;
        if (s) {
            for (y = 0; y < 8; y++)
                memcpy(h + y * 8, s + y * sw, 32);
            want |= 2;
        } else {
            memcpy(h, kh1_gsmem_snap_block(b), 256);
            want |= 1;
        }
    } else
        want |= 1;
    if (!ps_ok[ti][rel])
        ps_nok[ti]++;
    else if (ps_ok[ti][rel] & 8)
        ps_nu[ti]--;
    ps_ok[ti][rel] = (u8)want;
    kh1_vita_pendsame_new++;
}
static void pend_write(Target *t, u32 b, u64 m, int ct24);
/* the draw the blocks in ps_owed were left out for was not made: they are written now */
static void ps_pay(void) {
    u32 i;
    Target *t = &tgt[ps_owed_ti];
    if (ps_owed_n)
        wait_scene(t->used, 1);
    for (i = 0; i < ps_owed_n; i++) {
        ps_store(ps_owed_ti, t, ps_owed[i] & 0x3FFF, ps_owed[i] >> 15);
        pend_write(t, ps_owed[i] & 0x3FFF, ~0ull, ps_owed[i] >> 15);
        kh1_vita_pendunder_paid++;
    }
    ps_owed_n = 0;
}
/* check mode, at the end of the scene whose first draw the marked blocks were left out for: none of their pixels may
 * still be the marker */
static void ps_mark_check(void) {
    u32 i, y, c;
    Target *t = &tgt[ps_mark_ti];
    if (!ps_mark_n || !t->mem || !t->fbw)
        return;
    wait_scene(t->used, 1);
    for (i = 0; i < ps_mark_n; i++) {
        u32 rel = ps_mark[i], pg = rel >> 5, a = (rel & 31) * 64, bx = pg % t->fbw * 64 + inv_x[a],
            by = pg / t->fbw * 32 + inv_y[a], d = 0;
        for (y = 0; y < 8; y++)
            for (c = 0; c < 8; c++)
                d += ((((u32 *)t->mem)[(by + y) * t->stride + bx + c] ^ PS_MARKER) & ~ps_um[ps_mark_ti]) == 0;
        kh1_vita_pendunder_marked++;
        if (d) {
            if (kh1_vita_pendunder_left++ < 16)
                kh1_vita_log("kh1-vgl: pendunder check: game frame %u: block at (%u, %u) of a target (rt %u, fbp %03x) left out "
                             "for the scene's first draw still has %u marker pixels after the scene\n", kh1_vita_game_frame, bx, by,
                             t->rt, t->fbp, d);
        }
    }
    ps_mark_n = 0;
}

/* 0.0.15 (pendgpu=1, the default): a target whose last scene is still on the
 * GPU gets its pending whole blocks written by the GPU, not by the CPU after a
 * wait.  The blocks are converted as before but into a staging copy of the
 * target (three a target, each reused once the scene that read it is done), and
 * a copy scene draws them into the target, ordered after that scene in the
 * GPU's queue.  The 0.0.14 logs: the slot capture's waits were 39 a window of
 * ~11.5 ms each where the game ran at 18-21 fps, the GPU thread's wait passing
 * to the GS worker and to the game.  Only from the frame's start and a scene's
 * begin (no scene open); partial blocks keep the CPU's path. */
#define PGS_RING 8 /* (2026-11-15, framewait=0: 3 before) */
static Target pgs[KH1_CMD_TARGETS][PGS_RING];
static u8 pgs_next[KH1_CMD_TARGETS];
static u16 pgq[512][4];
static float pgv[512 * 24];
static int pend_gpu_allow;
static u8 ps_res[0x4000]; /* pend_gpu_target: ps_test's answer by the block's place in the pending list */
static void state_reset(void);
static void pend_gpu_draw(const Target *t, const Target *s, const u16 (*qd)[4], u32 q) {
    f32 fw = 2.0f / t->w, fh = 2.0f / t->h, uw = 1.0f / t->w, vh = 1.0f / t->h;
    u32 i, k;
    for (i = 0; i < q; i++) {
        static const u8 cx[6] = { 0, 2, 0, 2, 2, 0 },
                        cy[6] = { 1, 1, 3, 1, 3, 3 };
        f32 *v = pgv + i * 24;
        for (k = 0; k < 6; k++) {
            f32 x = qd[i][cx[k]], y = qd[i][cy[k]];
            v[k * 4 + 0] = x * fw - 1.0f;
            v[k * 4 + 1] = y * fh - 1.0f;
            v[k * 4 + 2] = x * uw;
            v[k * 4 + 3] = y * vh;
        }
    }
    kh1_vgl_copy_tris(s->texture, pgv, q * 6);
}
static int pend_gpu_target(u32 j) {
    Target *t = &tgt[j], *s, fake;
    u32 i, k, n = 0, q = 0;
    SceUInt64 t0;
    pend_tables();
    if (!kh1_vita_pendgpu || !kh1_vita_pendfast || !blk_ok || !t->mem ||
        !t->fbo || !t->fbw)
        return 0;
    if (t->sc > 0.0f && t->sc != 1.0f)
        return 0;
    for (i = 0; i < pend_n; i++) {
        u32 b = pend_list[i];
        if (pend_own[b] >> j & 1) {
            if (!pend_whole(b))
                return 0;
            n++;
        }
    }
    if (!n)
        return 0;
    if (PS_ON) { /* (the blocks the target still holds: no quad; all of them: no copy scene at all) */
        for (i = n = 0; i < pend_n; i++) {
            u32 b = pend_list[i];
            if (pend_own[b] >> j & 1)
                n += !(ps_res[i] = (u8)ps_test(j, t, b, pend_24[b]));
        }
        if (!n) {
            for (i = k = 0; i < pend_n; i++) {
                u32 b = pend_list[i];
                pend_own[b] &= ~(1u << j);
                if (pend_own[b])
                    pend_list[k++] = (u16)b;
            }
            pend_n = k;
            t->pend = 0;
            return 1;
        }
    }
    if (bg_flush) /* (#454: a target of the ring already made and free, before a new one) */
        for (i = 0; i < PGS_RING; i++)
            if (pgs[j][i].mem && pgs[j][i].w == t->w && pgs[j][i].h == t->h && scene_done(pgs[j][i].used)) {
                pgs_next[j] = (u8)i;
                break;
            }
    s = &pgs[j][pgs_next[j]];
    if (!target_make(s, t->rt, t->w, t->h))
        return 0;
    pgs_next[j] = (u8)((pgs_next[j] + 1) % PGS_RING);
    if (s->used && !scene_done(s->used))
        wait_scene(s->used, 1);
    glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
    if (!vglBindSharedDepthBuffer(t->fbo, KH1_DS_NONE, t->w, t->h))
        return 0;
    if (kh1_vita_dls && KH1_DLS_HAVE)
        vglSharedDepthLoadStoreKH1(KH1_DS_NONE, GL_FALSE, GL_FALSE); /* (the copy's scene: no depth, never continued) */
    t0 = sceKernelGetProcessTimeWide();
    glViewport(0, 0, t->w, t->h);
    fake = *t;
    fake.mem = s->mem;
    fake.stride = s->stride;
    for (i = k = 0; i < pend_n; i++) {
        u32 b = pend_list[i], rel, pg, x0, y0, a, bx, by, x1, y1;
        if (pend_own[b] >> j & 1 && PS_ON && ps_res[i])
            pend_own[b] &= ~(1u << j);
        else if (pend_own[b] >> j & 1) {
            ps_store(j, t, b, pend_24[b]);
            pend_write(&fake, b, ~0ull, pend_24[b]);
            kh1_vita_pend_rt[t->rt < 8 ? t->rt : 7]++;
            kh1_vita_pend_site_w[pend_site]++;
            kh1_vita_pend_full++;
            pend_own[b] &= ~(1u << j);
            rel = (b - t->fbp * 32) & 0x3FFF;
            pg = rel >> 5;
            x0 = pg % t->fbw * 64;
            y0 = pg / t->fbw * 32;
            if (x0 < t->w && y0 < t->h) {
                a = (rel & 31) * 64;
                bx = x0 + inv_x[a];
                by = y0 + inv_y[a];
                x1 = bx + 8 < t->w ? bx + 8 : t->w;
                y1 = by + 8 < t->h ? by + 8 : t->h;
                if (bx < x1 && by < y1) {
                    if (q && pgq[q - 1][1] == by && pgq[q - 1][3] == y1 &&
                        pgq[q - 1][2] == bx)
                        pgq[q - 1][2] = (u16)x1;
                    else {
                        if (q == 512) {
                            pend_gpu_draw(t, s, (const u16 (*)[4])pgq, q);
                            q = 0;
                        }
                        pgq[q][0] = (u16)bx;
                        pgq[q][1] = (u16)by;
                        pgq[q][2] = (u16)x1;
                        pgq[q][3] = (u16)y1;
                        q++;
                    }
                }
            }
        }
        if (pend_own[b])
            pend_list[k++] = (u16)b;
    }
    pend_n = k;
    if (q)
        pend_gpu_draw(t, s, (const u16 (*)[4])pgq, q);
    state_reset();
    t->used = s->used = ++scene_no;
    t->wused = t->used;
    t->wver++;
    t->pend = 0;
    kh1_vita_put_n++;
    kh1_vita_put_blocks += n;
    kh1_vita_pend_us += (u32)(sceKernelGetProcessTimeWide() - t0);
    return 1;
}

/* 2026-11-27 (config pendkeep=, default 1; 0 off, the path before; 2 on with its check; docs/gs-clut-readback.md
 * "pendkeep"): a scene's own target's pending whole blocks (#520: and the ones uploaded in part, pkpart below) drawn by
 * the GPU inside that scene from kept copies, not written by the CPU.  The Second District's fight writes ~20,000 blocks a window into the slot capture and the
 * off-screen buffer at their scenes' begins (~6.6 us a block, 133 ms of the GPU thread a window): the game uploads the
 * same small images into them before each shadow (`small uploads on the gs worker`: all unchanged), and each shadow's
 * draws go over them, so upstamp cannot leave them out.  Per target, up to PK_N kept copies (targets of the same size,
 * never drawn into) hold blocks as the CPU converted them once, each with the id it was written with
 * (kh1_gsmem_snap_id, upstamp's three words, and ct24).  A pending block whose id one copy holds at its place costs no
 * write: a quad from that copy.  A block no copy holds is written into a copy whose last scene is done (the least
 * recently used one), then drawn from it; with no such copy the flush goes the way before (pendgpu, or the CPU).
 * The quads are drawn as the scene's first draws (no blend, no depth, no scissor), so no extra GXM scene as pendgpu's
 * copies have (vglBindSharedDepthBuffer marks the framebuffer dirty).  Only for a scene that does not sample its own
 * target, read a CLUT or blit, or upload into a target (those could see the target before the copies).  pendkeep=2:
 * every block drawn from a copy is compared with the words it stands for first (a difference is counted, logged, and
 * the block written into a copy again) */
int kh1_vita_pendkeep = 1;
volatile u32 kh1_vita_pk_kept, kh1_vita_pk_put, kh1_vita_pk_flushes, kh1_vita_pk_quads, kh1_vita_pk_busy,
    kh1_vita_pk_not, kh1_vita_pk_scenes_off, kh1_vita_pk_checked, kh1_vita_pk_bad, kh1_vita_pk_paid, kh1_vita_pk_us,
    kh1_vita_pk_made;
#define PK_N 4
#define PK_Q 1024
typedef struct {
    Target t;
    u32 (*id)[4]; /* by the block's place in the target: the id it holds ([3]: 1 held, | 2 written as CT24) */
    u32 nb, fbp, fbw, w, h, lru;
    u32 gen; /* (pkmemo) bumped whenever an id it holds changes */
} PkCopy;
static PkCopy pkc[KH1_CMD_TARGETS][PK_N];
static u16 pkq[PK_N][PK_Q][4];
static u32 pkq_n[PK_N];
static u16 pk_owed[0x4000]; /* the blocks the copies' quads stand for (| 0x8000: CT24, | 0x4000: only the words of the next
                             * pk_owed_m), owed if the scene is not begun */
#define PK_PART 64
static u64 pk_owed_m[PK_PART];
static u32 pk_owed_np;
static u32 pk_owed_n, pk_owed_t = ~0u, pk_scene = ~0u, pk_tick;
/* the place of block b in target t, its top left pixel; 0 when not wholly inside */
static int pk_place(const Target *t, u32 b, u32 *rel, u32 *bx, u32 *by) {
    u32 r = (b - t->fbp * 32) & 0x3FFF, pg = r >> 5, a = (r & 31) * 64, x0 = pg % t->fbw * 64, y0 = pg / t->fbw * 32;
    *rel = r;
    *bx = x0 + inv_x[a];
    *by = y0 + inv_y[a];
    return x0 < t->w && y0 < t->h && *bx + 8 <= t->w && *by + 8 <= t->h;
}
/* the copy's own place for its ids: the target's buffer as it is now (a target made again or moved forgets them) */
static int pk_ready(PkCopy *k, const Target *t) {
    u32 nb = t->fbw * ((t->h + 31) / 32) * 32;
    if (nb > 0x4000)
        return 0;
    if (k->id && k->nb == nb && k->fbp == t->fbp && k->fbw == t->fbw && k->w == t->w && k->h == t->h)
        return 1;
    if (k->nb < nb || !k->id) {
        u32 (*n)[4] = realloc(k->id, nb * sizeof *n);
        if (!n)
            return 0;
        k->id = n;
    }
    memset(k->id, 0, nb * sizeof *k->id);
    k->gen++;
    k->nb = nb;
    k->fbp = t->fbp;
    k->fbw = t->fbw;
    k->w = t->w;
    k->h = t->h;
    return 1;
}
static int pk_has(const PkCopy *k, u32 rel, const u32 *id, u32 want) {
    return k->id && k->t.mem && rel < k->nb && k->id[rel][3] == want && k->id[rel][0] == id[0] &&
           k->id[rel][1] == id[1] && k->id[rel][2] == id[2];
}
/* pendkeep=2: the copy's pixels of block b against the words they stand for */
static int pk_check(const PkCopy *k, u32 b, u32 bx, u32 by, int ct24) {
    u32 sw = 0, y, c, d = 0;
    const u32 *s = kh1_gsmem_pendsrc ? kh1_gsmem_snap_src32(b, &sw) : 0, *w = s ? 0 : kh1_gsmem_snap_block(b);
    for (y = 0; y < 8; y++)
        for (c = 0; c < 8; c++)
            d += (pend_mask[b & 0x3FFF] >> blk_word[y * 8 + c] & 1) &&
                 ((const u32 *)k->t.mem)[(by + y) * k->t.stride + bx + c] !=
                     pend_px(s ? s[y * sw + c] : w[blk_word[y * 8 + c]], ct24);
    kh1_vita_pk_checked++;
    if (d && kh1_vita_pk_bad++ < 16)
        kh1_vita_log("kh1-vgl: pendkeep check: game frame %u: block %04x kept (at %u, %u) with id %08x %08x %u has %u pixels "
                     "other than its words\n", kh1_vita_game_frame, b & 0x3FFF, bx, by, kh1_gsmem_snap_id[b & 0x3FFF][0],
                     kh1_gsmem_snap_id[b & 0x3FFF][1], kh1_gsmem_snap_id[b & 0x3FFF][2], d);
    return !d;
}
static void pk_quad(u32 ci, u32 x0, u32 y0, u32 x1, u32 y1) {
    u32 q = pkq_n[ci];
    if (q && pkq[ci][q - 1][1] == y0 && pkq[ci][q - 1][3] == y1 && pkq[ci][q - 1][2] == x0)
        pkq[ci][q - 1][2] = (u16)x1;
    else {
        pkq[ci][q][0] = (u16)x0;
        pkq[ci][q][1] = (u16)y0;
        pkq[ci][q][2] = (u16)x1;
        pkq[ci][q][3] = (u16)y1;
        pkq_n[ci] = q + 1;
    }
}
/* #520 (config pkpart=, default 1; 0 = as before; 2 = 1 with its check; 3 = the check's own test, a block uploaded in
 * part drawn as if whole, which it must report; docs/gs-clut-readback.md "pkpart"): one pending block that was not
 * whole (a 16-colour CLUT is 8 x 2 texels, a quarter of a block), or not inside the target, sent the target's whole
 * flush to the CPU, with a wait for the target's last scene when the GPU still had it.  Now a block uploaded in part
 * goes by the kept copies as well: its uploaded words are written into one, and the quads cover those pixels alone.
 * Its id is a hash of those words and of which they are (blk_id's names the whole block, and a new store number for the
 * same words is common there).  What stays the CPU's: the upper-bits formats (pendhi: they change part of a pixel), a
 * shape of more than PK_RECTS rectangles, more than PK_PART such blocks, a block over the target's edge.  Those are left
 * pending for the rest of pend_flush_sel, whose wait and writes come before the scene, the others still from the copies.
 * The order of all these does not matter: a block is in the pending list once, with one mask, and two blocks of a
 * target never share a pixel; the words are the frame copy's, whatever upload of the frame they came by.
 * The check (2): the target's pixels as the CPU would write all its pending blocks, against the ones the flush gives
 * (the blocks it left, then the quads from the copies), both over a marker, every pixel compared */
int kh1_vita_pkpart = 1;
volatile u32 kh1_vita_pkp_fl, kh1_vita_pkp_part, kh1_vita_pkp_left, kh1_vita_pkp_checked, kh1_vita_pkp_bad,
    kh1_vita_pkp_bad_px;
volatile u32 kh1_vita_pend_cpu_rt[8]; /* the blocks the CPU wrote into targets' pixels itself, by the target's kind */
#define PK_RECTS 8
#define PK_LEFT 0xFF
/* the rectangles (x0, y0, x1, y1 in its 8 x 8 pixels) of the words m of a block; more than PK_RECTS: PK_RECTS + 1 */
static u32 pk_rects(u64 m, u8 (*r)[4]) {
    u32 n = 0, i, x, y, x1;
    if (m == ~0ull || kh1_vita_pkpart == 3) {
        r[0][0] = r[0][1] = 0;
        r[0][2] = r[0][3] = 8;
        return 1;
    }
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x = x1 + 1) {
            for (; x < 8 && !(m >> blk_word[y * 8 + x] & 1); x++)
                ;
            for (x1 = x; x1 < 8 && m >> blk_word[y * 8 + x1] & 1; x1++)
                ;
            if (x == x1)
                break;
            for (i = 0; i < n && !(r[i][0] == x && r[i][2] == x1 && r[i][3] == y); i++) /* (one of the row above goes on) */
                ;
            if (i == n) {
                if (n == PK_RECTS)
                    return n + 1;
                r[n][0] = (u8)x;
                r[n][1] = (u8)y;
                r[n++][2] = (u8)x1;
            }
            r[i][3] = (u8)(y + 1);
        }
    return n;
}
/* pending block b of target t is one for the kept copies */
static int pk_takes(const Target *t, u32 b) {
    u32 rel, bx, by;
    u8 r[PK_RECTS][4];
    return pk_place(t, b, &rel, &bx, &by) &&
           (pend_whole(b) || (kh1_vita_pkpart && pend_24[b] < 2 && pk_rects(pend_mask[b], r) <= PK_RECTS));
}
/* what names the words of pending block b in a copy: three words, and their kind (PkCopy.id[3]: 1, | 2 written as CT24,
 * | 4 a part of the block); 0: nothing does */
static u32 pk_ident(u32 b, u32 *id) {
    u32 c, h = 0x811C9DC5u, g = 0;
    const u32 *w;
    u64 m = pend_mask[b];
    if (lz_suspect[b & 0x3FFF])
        return 0;
    if (m == ~0ull) {
        memcpy(id, kh1_gsmem_snap_id[b & 0x3FFF], 12);
        return id[2] & 3 ? 1u | (pend_24[b] ? 2 : 0) : 0;
    }
    w = kh1_gsmem_snap_block(b);
    for (c = 0; c < 64; c++)
        if (m >> c & 1) {
            h = (h ^ w[c]) * 0x01000193u;
            h ^= h >> 15;
            g = (g << 7 | g >> 25) + w[c] * 0x9E3779B1u;
        }
    id[0] = h;
    id[1] = g;
    id[2] = (u32)m * 0x85EBCA6Bu ^ (u32)(m >> 32) * 0xC2B2AE35u;
    return 5u | (pend_24[b] ? 2 : 0);
}
/* block b's words are owed (pk_pay) */
static void pk_owe(u32 b) {
    int part = pend_mask[b] != ~0ull;
    if (part)
        pk_owed_m[pk_owed_np++] = pend_mask[b];
    pk_owed[pk_owed_n++] = (u16)((b & 0x3FFF) | (pend_24[b] ? 0x8000 : 0) | (part ? 0x4000 : 0));
}
static void pkp_count(u32 left, u32 part) {
    kh1_vita_pkp_fl += left || part;
    kh1_vita_pkp_part += part;
    kh1_vita_pkp_left += left;
}
static void pkp_say(u32 j, u32 b);
/* 2026-11-27 (config pkmemo=, default 1; 0 = as pendkeep was; 2 = with its check): pendkeep's flush replayed.  On the
 * Vita (0.0.234, the Guard Armor fight) pendkeep took the CPU writes out (133 -> 20 ms a window) but its own pass over
 * the blocks cost 95 ms: ~500 blocks a frame into the slot capture and the off-screen buffer, each placed, tested by
 * upstamp / pendunder (ps_test) and stored (ps_store), and every frame the same blocks with the same ids, drawn from
 * the same copies.  With pkmemo, a target's flush that went the whole way is kept: its pending blocks in order, the id
 * each had, the copy each was drawn from and the quads.  The next flush of that target whose pending blocks are the same
 * ones in the same order with the same ids (and whole, not suspect), while none of those copies has had an id changed
 * since (PkCopy.gen) and the target has the same place and size, takes the kept quads with no per-block work but
 * clearing its pending bit.  The blocks a copy holds are the words they stand for (pendkeep=2 checks the pixels), so
 * the quads are the ones the whole way would draw.
 * pkmemo also leaves ps_test / ps_store out of pendkeep's flushes (every block is drawn from a copy, the ones pendunder
 * or upstamp would have left out too: a few more quads, the same pixels; the target's held blocks are forgotten as
 * they are drawn over).  pkmemo=2: each replayed block is checked against its copy's id first (a copy not holding it
 * is counted and the flush goes the whole way) */
int kh1_vita_pkmemo = 1;
volatile u32 kh1_vita_pkm_hits, kh1_vita_pkm_blocks, kh1_vita_pkm_kept, kh1_vita_pkm_diff, kh1_vita_pkm_gen,
    kh1_vita_pkm_checked, kh1_vita_pkm_bad, kh1_vita_pk_draw_us;
typedef struct {
    u32 ok, n, cap, fbp, fbw, w, h, gen[PK_N], qn[PK_N];
    u16 *b;
    u32 (*id)[4];
    u8 *ci;
    u16 (*q)[PK_Q][4];
} PkMemo;
static PkMemo pkm[KH1_CMD_TARGETS];
static int pkm_room; /* (pk_memo_note: the memo has room for this flush's blocks) */
static void pk_memo_begin(u32 j) {
    pkm[j].ok = 0;
    pkm[j].n = 0;
    pkm_room = 1;
}
static void pk_memo_note(u32 j, u32 b, u32 ci, const u32 *id, u32 kind) {
    PkMemo *m = &pkm[j];
    if (!pkm_room)
        return;
    if (m->n == m->cap) {
        u32 c = m->cap ? m->cap * 2 : 512;
        u16 *nb = c <= 0x4000 ? realloc(m->b, c * sizeof *nb) : 0;
        u32 (*ni)[4] = nb ? realloc(m->id, c * sizeof *ni) : 0;
        u8 *nc;
        if (nb)
            m->b = nb;
        if (ni)
            m->id = ni;
        nc = ni ? realloc(m->ci, c) : 0;
        if (nc)
            m->ci = nc;
        if (!nc) {
            pkm_room = 0;
            return;
        }
        m->cap = c;
    }
    m->b[m->n] = (u16)b;
    m->id[m->n][0] = id[0];
    m->id[m->n][1] = id[1];
    m->id[m->n][2] = id[2];
    m->id[m->n][3] = kind;
    m->ci[m->n] = (u8)ci;
    m->n++;
}
/* the whole way's flush of target t (j) just ended with every block drawn from a copy: kept for the next one */
static void pk_memo_keep(u32 j, const Target *t) {
    PkMemo *m = &pkm[j];
    u32 ci, i;
    if (!pkm_room || !m->n || pk_owed_n != m->n)
        return;
    for (i = 0; i < m->n; i++) /* (a block whose id the copy does not keep, a suspect one or no id: not replayable) */
        if (!m->id[i][3] || !pkc[j][m->ci[i]].id)
            return;
    if (!m->q && !(m->q = malloc(PK_N * sizeof *m->q)))
        return;
    for (ci = 0; ci < PK_N; ci++) {
        m->qn[ci] = pkq_n[ci];
        m->gen[ci] = pkc[j][ci].gen;
        if (pkq_n[ci])
            memcpy(m->q[ci], pkq[ci], pkq_n[ci] * sizeof pkq[ci][0]);
    }
    m->fbp = t->fbp;
    m->fbw = t->fbw;
    m->w = t->w;
    m->h = t->h;
    m->ok = 1;
    kh1_vita_pkm_kept++;
}
/* 1: target j's pending blocks are the kept flush's: its quads owed for the scene about to begin */
static int pk_replay(u32 j, Target *t) {
    PkMemo *m = &pkm[j];
    u32 i, k, n = 0, ci, rel, bx, by, left = 0;
    if (!m->ok)
        return 0;
    if (m->fbp != t->fbp || m->fbw != t->fbw || m->w != t->w || m->h != t->h) {
        m->ok = 0;
        kh1_vita_pkm_gen++;
        return 0;
    }
    for (ci = 0; ci < PK_N; ci++)
        if (m->qn[ci] && (!pkc[j][ci].t.mem || pkc[j][ci].gen != m->gen[ci])) {
            m->ok = 0;
            kh1_vita_pkm_gen++;
            return 0;
        }
    for (i = 0; i < pend_n; i++) {
        u32 b = pend_list[i];
        const u32 *id;
        u32 pid[3], kind;
        if (!(pend_own[b] >> j & 1))
            continue;
        if (kh1_vita_pkpart && (n >= m->n || m->b[n] != b || pend_24[b] >= 2) && !pk_takes(t, b))
            continue; /* #520: the CPU's */
        if (pend_mask[b] == ~0ull || !kh1_vita_pkpart) {
            id = kh1_gsmem_snap_id[b & 0x3FFF];
            kind = pend_whole(b) && !lz_suspect[b & 0x3FFF] ? 1 | (pend_24[b] ? 2u : 0u) : 0;
        } else { /* (a shape of too many rectangles is not the kept one: its mask is in the id) */
            id = pid;
            kind = pk_ident(b, pid);
        }
        if (n >= m->n || m->b[n] != b || m->id[n][3] != kind || m->id[n][0] != id[0] || m->id[n][1] != id[1] ||
            m->id[n][2] != id[2]) {
            kh1_vita_pkm_diff++;
            return 0;
        }
        if (kh1_vita_pkmemo >= 2) { /* (check: the copy holds that id at that place, and with pendkeep=2 those words) */
            const PkCopy *c = &pkc[j][m->ci[n]];
            int good = pk_place(t, b, &rel, &bx, &by) && pk_has(c, rel, id, m->id[n][3]) &&
                       (kh1_vita_pendkeep < 2 || pk_check(c, b, bx, by, pend_24[b]));
            kh1_vita_pkm_checked++;
            if (!good) {
                if (kh1_vita_pkm_bad++ < 16)
                    kh1_vita_log("kh1-vgl: pkmemo check: game frame %u: block %04x of target %u not held by copy %u as "
                                 "kept\n", kh1_vita_game_frame, b & 0x3FFF, j, m->ci[n]);
                m->ok = 0;
                return 0;
            }
        }
        n++;
    }
    if (n != m->n) {
        kh1_vita_pkm_diff++;
        return 0;
    }
    if (PS_ON)
        ps_sync(j, t);
    for (i = k = n = 0; i < pend_n; i++) {
        u32 b = pend_list[i];
        if (pend_own[b] >> j & 1 && (n == m->n || m->b[n] != b)) { /* #520: left (the walk above took m->b's alone) */
            left++;
        } else if (pend_own[b] >> j & 1) {
            n++;
            if (PS_ON)
                ps_forget_block(j, t, b);
            pk_owe(b);
            pend_own[b] &= ~(1u << j);
        }
        if (pend_own[b])
            pend_list[k++] = (u16)b;
    }
    pend_n = k;
    kh1_vita_pend_rt[t->rt < 8 ? t->rt : 7] += n;
    kh1_vita_pend_site_w[pend_site] += n;
    kh1_vita_pend_full += n - pk_owed_np;
    pk_tick++;
    for (ci = k = 0; ci < PK_N; ci++) {
        pkq_n[ci] = m->qn[ci];
        if (m->qn[ci]) {
            memcpy(pkq[ci], m->q[ci], m->qn[ci] * sizeof pkq[ci][0]);
            pkc[j][ci].lru = pk_tick;
            k += m->qn[ci];
        }
    }
    pk_owed_t = j;
    t->wver++;
    t->pend = left != 0;
    kh1_vita_pk_flushes++;
    kh1_vita_pk_quads += k;
    kh1_vita_pk_kept += n;
    kh1_vita_pkm_hits++;
    kh1_vita_pkm_blocks += n;
    pkp_count(left, pk_owed_np);
    return left ? 2 : 1;
}
/* 1: target j's pending blocks taken (held already, or owed as quads for the scene about to begin); 2: (pkpart) all but
 * those only the CPU can write, still pending; 0: nothing done */
static int pend_keep_target(u32 j) {
    Target *t = &tgt[j];
    u32 i, k, n = 0, miss = 0, ci, wc = ~0u, rel, bx, by, q, wgen = 0, left = 0;
    u32 part = 0, id[3], want, nr;
    u8 rc[PK_RECTS][4];
    int memo = kh1_vita_pkmemo != 0, r;
    static u8 hit[0x4000]; /* by the block's place in the pending list: 1 + the copy that holds it, 0 a miss, PK_LEFT */
    SceUInt64 t0;
    pend_tables();
    if (!kh1_vita_pendkeep || !kh1_vita_pendfast || !blk_ok || !kh1_pipes_snap || !t->mem || !t->fbo || !t->fbw ||
        pk_owed_n)
        return 0;
    if (t->sc > 0.0f && t->sc != 1.0f)
        return 0;
    t0 = sceKernelGetProcessTimeWide();
    if (memo && (r = pk_replay(j, t))) {
        kh1_vita_pk_us += (u32)(sceKernelGetProcessTimeWide() - t0);
        return r;
    }
    for (i = 0; i < pend_n; i++) {
        u32 b = pend_list[i];
        if (pend_own[b] >> j & 1) {
            hit[i] = 0;
            if (!pend_whole(b))
                pkp_say(j, b);
            if (pk_takes(t, b) && (pend_whole(b) || part++ < PK_PART))
                n++;
            else {
                hit[i] = PK_LEFT;
                if (!left++ && !kh1_vita_pkpart)
                    break; /* (the whole target the way before) */
            }
        }
    }
    if (memo && (n || !kh1_vita_pkpart)) /* (a flush with none for the copies keeps the memo) */
        pk_memo_begin(j);
    if (left && (!n || !kh1_vita_pkpart)) {
        kh1_vita_pk_not++;
        return 0;
    }
    if (!n)
        return 0;
    for (ci = 0; ci < PK_N; ci++)
        if (pkc[j][ci].t.mem && !pk_ready(&pkc[j][ci], t))
            return 0;
    /* held by a copy, or a miss (before ps_test, which counts and owes what it leaves out: a flush given back to the
     * path before must not have run it) */
    for (i = 0; i < pend_n; i++) {
        u32 b = pend_list[i];
        if (!(pend_own[b] >> j & 1) || hit[i] == PK_LEFT)
            continue;
        pk_place(t, b, &rel, &bx, &by);
        if ((want = pk_ident(b, id)))
            for (ci = 0; ci < PK_N; ci++)
                if (pk_has(&pkc[j][ci], rel, id, want)) {
                    if (kh1_vita_pendkeep >= 2 && !pk_check(&pkc[j][ci], b, bx, by, pend_24[b])) {
                        pkc[j][ci].id[rel][3] = 0;
                        pkc[j][ci].gen++;
                        continue;
                    }
                    hit[i] = (u8)(1 + ci);
                    break;
                }
        miss += !hit[i];
    }
    if (miss) { /* a copy the GPU is done with, the least recently used; else one not made yet */
        for (ci = 0; ci < PK_N; ci++) {
            PkCopy *c = &pkc[j][ci];
            if (c->t.mem && (!c->t.used || scene_done(c->t.used)) && (wc == ~0u || c->lru < pkc[j][wc].lru))
                wc = ci;
        }
        for (ci = 0; ci < PK_N && wc == ~0u; ci++)
            if (!pkc[j][ci].t.mem)
                wc = ci;
        if (wc == ~0u) {
            kh1_vita_pk_busy++;
            goto before;
        }
        {
            PkCopy *c = &pkc[j][wc];
            GLuint was = c->t.texture;
            if (!target_make(&c->t, t->rt, t->w, t->h))
                goto before;
            if (c->t.texture != was) {
                kh1_vita_pk_made++;
                c->nb = 0; /* (made again: its ids forgotten) */
            }
            if (!pk_ready(c, t))
                goto before;
            wgen = c->gen; /* (the first write of this flush bumps it once) */
        }
    }
    /* the writes into the copy, and the quads */
    for (ci = 0; ci < PK_N; ci++)
        pkq_n[ci] = 0;
    if (memo && PS_ON)
        ps_sync(j, t);
    for (i = k = 0; i < pend_n; i++) {
        u32 b = pend_list[i];
        if (pend_own[b] >> j & 1 && hit[i] != PK_LEFT) {
            if (!memo && PS_ON && pend_whole(b) && ps_test(j, t, b, pend_24[b]))
                ;
            else {
                pk_place(t, b, &rel, &bx, &by);
                want = pk_ident(b, id);
                nr = pk_rects(pend_mask[b], rc);
                if (!memo && pend_whole(b))
                    ps_store(j, t, b, pend_24[b]);
                else if (PS_ON)
                    ps_forget_block(j, t, b); /* (pkmemo: no test, so nothing held is kept either) */
                if (hit[i]) {
                    ci = hit[i] - 1u;
                    kh1_vita_pk_kept++;
                } else {
                    PkCopy *c = &pkc[j][wc];
                    Target fake = *t;
                    fake.mem = c->t.mem;
                    fake.stride = c->t.stride;
                    pend_write(&fake, b, pend_mask[b], pend_24[b]);
                    memcpy(c->id[rel], id, 12);
                    c->gen += c->gen == wgen; /* (once a flush) */
                    c->id[rel][3] = want;
                    ci = wc;
                    kh1_vita_pk_put++;
                }
                if (pkq_n[ci] + nr > PK_Q) { /* (never with a 2048-wide target's rows merged; the CPU then) */
                    wait_scene(t->used, 1);
                    pres_wait(t, "pendkeep's overflow"); /* #510 */
                    pend_write(t, b, pend_mask[b], pend_24[b]);
                    kh1_vita_pk_not++;
                    memo = 0;
                } else {
                    for (q = 0; q < nr; q++)
                        pk_quad(ci, bx + rc[q][0], by + rc[q][1], bx + rc[q][2], by + rc[q][3]);
                    pk_owe(b);
                    if (memo)
                        pk_memo_note(j, b, ci, id, want);
                }
                kh1_vita_pend_rt[t->rt < 8 ? t->rt : 7]++;
                kh1_vita_pend_site_w[pend_site]++;
                kh1_vita_pend_full += pend_whole(b);
            }
            pend_own[b] &= ~(1u << j);
        }
        if (pend_own[b])
            pend_list[k++] = (u16)b;
    }
    pend_n = k;
    if (memo)
        pk_memo_keep(j, t);
    pk_tick++;
    for (ci = q = 0; ci < PK_N; ci++)
        if (pkq_n[ci]) {
            pkc[j][ci].lru = pk_tick;
            q += pkq_n[ci];
        }
    pk_owed_t = pk_owed_n ? j : ~0u;
    t->wver++;
    t->pend = left != 0;
    kh1_vita_pk_flushes++;
    kh1_vita_pk_quads += q;
    pkp_count(left, pk_owed_np);
    kh1_vita_pk_us += (u32)(sceKernelGetProcessTimeWide() - t0);
    return left ? 2 : 1;
before:
    kh1_vita_pk_us += (u32)(sceKernelGetProcessTimeWide() - t0);
    return 0;
}
/* the copies' quads, as the first draws of the scene just begun on target cur (pend_keep_target's) */
static void pk_draw(Target *cur) {
    u32 ci, j = pk_owed_t;
    SceUInt64 t0;
    if (!pk_owed_n || j >= KH1_CMD_TARGETS || cur != &tgt[j])
        return;
    t0 = sceKernelGetProcessTimeWide();
    for (ci = 0; ci < PK_N; ci++) {
        u32 q = pkq_n[ci], o;
        for (o = 0; o < q; o += 512)
            pend_gpu_draw(cur, &pkc[j][ci].t, (const u16 (*)[4])pkq[ci] + o, q - o < 512 ? q - o : 512);
        if (q)
            pkc[j][ci].t.used = cur->used;
        pkq_n[ci] = 0;
    }
    state_reset();
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, cur->w, cur->h);
    pk_owed_n = pk_owed_np = 0;
    pk_owed_t = ~0u;
    kh1_vita_pk_draw_us += (u32)(sceKernelGetProcessTimeWide() - t0);
}
/* the scene the quads were for did not begin: the blocks written by the CPU (after the target's last scene) */
static void pk_pay(void) {
    u32 i, k = 0, j = pk_owed_t;
    if (pk_owed_n && j < KH1_CMD_TARGETS && tgt[j].mem) {
        pal_after(&tgt[j], "pendkeep's payment");
        wait_scene(tgt[j].used, 1);
        pres_wait(&tgt[j], "pendkeep's payment"); /* #510 */
        for (i = 0; i < pk_owed_n; i++)
            pend_write(&tgt[j], pk_owed[i] & 0x3FFF, pk_owed[i] & 0x4000 ? pk_owed_m[k++] : ~0ull, pk_owed[i] >> 15);
        kh1_vita_pk_paid += pk_owed_n;
    }
    for (i = 0; i < PK_N; i++)
        pkq_n[i] = 0;
    pk_owed_n = pk_owed_np = 0;
    pk_owed_t = ~0u;
}

/* pkpart's check: the two images of the target ([0] all its pending blocks by the CPU, [1] as the flush does) */
static u32 *pkp_px[2], pkp_cap;
static void pkp_write(u32 j, u32 k) {
    Target f = tgt[j];
    u32 i, (*lz)[64] = lz_old;
    f.mem = (u8 *)pkp_px[k];
    f.stride = f.w;
    lz_old = 0; /* (pendlazy=2's check: not a write into the target) */
    for (i = 0; i < pend_n; i++)
        if (pend_own[pend_list[i]] >> j & 1)
            pend_write(&f, pend_list[i], pend_mask[pend_list[i]], pend_24[pend_list[i]]);
    lz_old = lz;
}
static int pkp_before(u32 j) {
    u32 n = tgt[j].w * tgt[j].h, i;
    if (!tgt[j].mem || !tgt[j].fbw || !n)
        return 0;
    if (n > pkp_cap) {
        free(pkp_px[0]);
        pkp_px[0] = malloc(n * 8);
        pkp_cap = pkp_px[0] ? n : 0;
        if (!pkp_cap) {
            static int said;
            if (!said++)
                kh1_vita_log("kh1-vgl: pkpart check: no memory, nothing is checked\n");
            return 0;
        }
    }
    pkp_px[1] = pkp_px[0] + n;
    for (i = 0; i < n * 2; i++)
        pkp_px[0][i] = PS_MARKER;
    pkp_write(j, 0);
    return 1;
}
static void pkp_after(u32 j) {
    const Target *t = &tgt[j];
    u32 ci, q, y, i, n = t->w * t->h, d = 0, at = 0;
    pkp_write(j, 1);
    for (ci = 0; ci < PK_N; ci++)
        for (q = 0; q < pkq_n[ci]; q++) {
            const u16 *r = pkq[ci][q];
            const Target *c = &pkc[j][ci].t;
            for (y = r[1]; y < r[3]; y++)
                memcpy(pkp_px[1] + y * t->w + r[0], (const u32 *)c->mem + y * c->stride + r[0], (r[2] - r[0]) * 4u);
        }
    for (i = 0; i < n; i++)
        if (pkp_px[0][i] != pkp_px[1][i] && !d++)
            at = i;
    kh1_vita_pkp_checked++;
    if (d) {
        kh1_vita_pkp_bad_px += d;
        if (kh1_vita_pkp_bad++ < 16)
            kh1_vita_log("kh1-vgl: pkpart check: game frame %u: a flush into target %u (rt %u, fbp %03x) gives %u pixels other "
                         "than the CPU's writes, the first at (%u, %u): %08x for %08x\n", kh1_vita_game_frame, j, t->rt,
                         t->fbp, d, at % t->w, at / t->w, pkp_px[1][at], pkp_px[0][at]);
    }
}

int kh1_vita_pendskip = 1;
volatile u32 kh1_vita_pend_skips;
/* the pending uploads written for the targets in `sel` (bit i: tgt[i]), the
 * others left pending.  Session 150: a wait for the GPU (one for them all) only
 * when a scene not yet finished drew or sampled one of those targets (the
 * Dive's mid-frame flush is for two targets no scene of the frame had used yet,
 * ~5 ms a frame of waiting) */
static void pend_flush_sel(u32 sel, int at) {
    u32 i, k = 0, wait = 0, why = 0, site = pend_site;
    int any = 0;
    SceUInt64 t1 = 0, ta;
    /* 2026-11-13 (config pendskip=, default 1): nothing pending for the targets asked: no walk of the list (a CLUT
     * readback and a bind of a target as a texture each asked for one target and walked every pending block, most
     * of them another target's: ~580 readbacks a Traverse Town window over ~1,300 blocks) */
    if (kh1_vita_pendskip) {
        for (i = 0; i < KH1_CMD_TARGETS; i++)
            if (sel >> i & 1 && tgt[i].pend)
                break;
        if (i == KH1_CMD_TARGETS) {
            kh1_vita_pend_skips++;
            pend_site = 5;
            return;
        }
    }
    ta = sceKernelGetProcessTimeWide();
    if (kh1_vita_blitsel >= 2) {
        for (i = 0; i < pend_n; i++)
            if (pend_own[pend_list[i]] & sel)
                bl_check(pend_list[i], sel);
        bl_key = ~0u;
    }
    if (pk_scene < KH1_CMD_TARGETS && sel >> pk_scene & 1 && tgt[pk_scene].pend) { /* pendkeep: the scene's own target */
        u32 no = kh1_vita_pk_not; /* (a flush of more than PK_Q quads writes the rest itself: not compared) */
        int chk = kh1_vita_pkpart >= 2 && kh1_vita_pendkeep && kh1_vita_pkmemo && !pk_owed_n && pkp_before(pk_scene), r;
        pend_site = 1;
        if ((r = pend_keep_target(pk_scene)) == 1)
            sel &= ~(1u << pk_scene);
        if (r && chk && no == kh1_vita_pk_not)
            pkp_after(pk_scene);
        pend_site = site;
    }
    pk_scene = ~0u;
    if (pend_gpu_allow)
        for (i = 0; i < KH1_CMD_TARGETS; i++) {
            pend_site = site == 1 && i != pend_scene_tgt ? 2 : site;
            int pres = 0; /* #510: only the present still reads it */
            if (sel >> i & 1 && tgt[i].pend && (!scene_done(tgt[i].used) || bg_flush == 2 ||
                                                (pres = kh1_vita_presuse && pres_pending(&tgt[i])))) {
                int pal = kh1_vita_rbgsrc && tgt[i].palu && tgt[i].palu == tgt[i].used; /* #498 */
                if (pend_gpu_target(i)) {
                    sel &= ~(1u << i);
                    kh1_vita_rbgsrc_gpu += pal;
                    kh1_vita_presuse_gpu += pres;
                }
            }
        }
    for (i = 0; i < KH1_CMD_TARGETS; i++)
        if (sel >> i & 1 && tgt[i].pend && tgt[i].used > wait) {
            wait = tgt[i].used;
            why = i;
        }
    for (i = 0; i < pend_n; i++) {
        u32 b = pend_list[i], own = pend_own[b] & sel, j;
        if (kh1_pipes_snap && i + 2 < pend_n)
            kh1_gsmem_snap_prefetch(pend_list[i + 2]); /* 0.0.11 */
        if (own && pend_whole(b)) { /* 2026-11-14 (pendsame): the targets that still hold its words */
            for (j = 0; j < KH1_CMD_TARGETS; j++)
                if (own >> j & 1) {
                    pend_site = site == 1 && j != pend_scene_tgt ? 2 : site;
                    if (ps_test(j, &tgt[j], b, pend_24[b])) {
                        own &= ~(1u << j);
                        pend_own[b] &= ~(1u << j);
                    }
                }
        }
        if (own) {
            if (!any) {
                int pal = 0;
                for (j = 0; j < KH1_CMD_TARGETS; j++) /* #498 */
                    if (sel >> j & 1 && tgt[j].pend)
                        pal |= pal_after(&tgt[j], "an upload");
                if (!scene_done(wait)) {
                    SceUInt64 t0 = sceKernelGetProcessTimeWide();
                    pend_wait_note(why, at);
                    wait_scene(wait, at);
                    t0 = sceKernelGetProcessTimeWide() - t0;
                    kh1_vita_pend_wait_us[tgt[why].rt < KH1_RT_COUNT
                                              ? tgt[why].rt
                                              : KH1_RT_OTHER] += (u32)t0;
                    if (pal && kh1_vita_rbgsrc)
                        kh1_vita_rbgsrc_us += (u32)t0;
                    {
                        volatile u32 *by = kh1_vita_pend_wait_by[site == 1 && why != pend_scene_tgt ? 2 : site]
                                                                [tgt[why].rt < 8 ? tgt[why].rt : 7];
                        by[0]++;
                        by[1] += (u32)t0;
                        if (site == 6) {
                            volatile u32 *wh = kh1_vita_blit_whose[&tgt[why] == blit_d ? 0 : &tgt[why] == blit_s ? 1 : 2];
                            wh[0]++;
                            wh[1] += (u32)t0;
                        }
                    }
                } else
                    kh1_vita_pend_nowait++;
                for (j = 0; j < KH1_CMD_TARGETS; j++) /* #510 */
                    if (sel >> j & 1 && tgt[j].pend)
                        pres_wait(&tgt[j], "an upload");
                t1 = sceKernelGetProcessTimeWide(); /* 2026-11-04: the writes
                                                       timed once a flush, not
                                                       each block's */
            }
            any = 1;
            for (j = 0; j < KH1_CMD_TARGETS; j++)
                if (own >> j & 1) {
                    if (pend_whole(b))
                        ps_store(j, &tgt[j], b, pend_24[b]);
                    else
                        ps_forget_block(j, &tgt[j], b);
                    pend_write(&tgt[j], b, pend_mask[b], pend_24[b]);
                    kh1_vita_pend_cpu_rt[tgt[j].rt < 8 ? tgt[j].rt : 7]++;
                    kh1_vita_pend_site_w[site == 1 && j != pend_scene_tgt ? 2 : site]++;
                    kh1_vita_pend_rt[tgt[j].rt < 8 ? tgt[j].rt : 7]++;
                    if (pend_whole(b))
                        kh1_vita_pend_full++;
                }
            pend_own[b] &= ~own;
        }
        if (pend_own[b])
            pend_list[k++] = (u16)b;
    }
    if (any)
        kh1_vita_pend_us += (u32)(sceKernelGetProcessTimeWide() - t1);
    pend_n = k;
    for (i = 0; i < KH1_CMD_TARGETS; i++)
        if (sel >> i & 1)
            tgt[i].pend = 0;
    pend_site = 5;
    kh1_vita_pend_all_us += (u32)(sceKernelGetProcessTimeWide() - ta);
    kh1_vita_pend_all_n++;
}
/* 2026-11-13 (config pendlazy=; 2026-11-14: default 1; 0 = every pending block written at the frame's start, as before;
 * 2 = on with the check): the frame's start does not write every pending block into its target; a block waits until a
 * scene draws into or samples its target, a CLUT readback, blit, store or the display's present reads it (each of those
 * already writes its target's pending blocks first).  The blocks' words are read from the frame copy when written, as
 * the frame-start flush read them from the next frame's.
 * The two differ only for a block held over a whole frame whose words change in GS memory with no upload pending it
 * again before it is written: then the late write puts the new words where the frame-start flush had put the old.
 * pendlazy=2 checks exactly that: at each frame's start every held block's words are hashed (order-free: a block the
 * copy noted may be decoded between) and, when it was not pended again since the start before, compared with that
 * start's hash; a changed block is suspect until an upload covers it whole again (the frame-start flush would then
 * write the new words as well), and a suspect block that is written is compared, pixel by pixel under its mask,
 * with the words it had when the frame-start flush would have written it (kept for the check only, 4 MiB).  The
 * 2026-11-13 check counted the change itself (756 blocks when Traverse Town's pause menu opens: the menu loads its
 * shrunk field over the slot's pages in the same frame, before anything reads the capture target), not whether it
 * ever reaches a target.
 * #482: it does.  Traverse Town's rooms leave a texture's upload pending for the off-screen target, which nothing there
 * draws into for ~20 frames; then one frame draws the shadow into it and, later in its list, uploads another texture
 * over the same blocks.  The frame copy the draw's flush reads holds the frame's last words, so the target got the
 * later upload's words before the draw, where GS memory still had the older ones.  So a block is held no longer than
 * the frame-start flush's words last: one that a whole frame neither used nor uploaded again is written at that frame's
 * end (pend_flush_old), from the copy the flush at that frame's start would have read, before the next take replaces it.
 * 1: so (the default); 2: 1 with the check, which now compares every held block written with its words at the frame
 * start after its upload; 3: the check with blocks held for any length, as 1 was before #482 (the check's own test: it
 * must report blocks).  An upload into a block in the very next frame, after a draw there, still shows early, with 0 as
 * well: one copy a frame has only the frame's last words */
int kh1_vita_pendlazy = 1;
volatile u32 kh1_vita_pend_held, kh1_vita_pend_old_n, kh1_vita_pend_old_waits;
/* #482: the frame's end: the blocks held since before the frame began, with nothing in it that used them or uploaded
 * them whole again, are written; the frame's own stay pending */
static void pend_flush_old(void) {
    u32 i, k = 0, j, wait = 0, sel = 0, left = 0, any = 0;
    for (i = 0; i < pend_n; i++)
        if (pend_age[pend_list[i]])
            sel |= pend_own[pend_list[i]];
    if (!sel) {
        for (i = 0; i < pend_n; i++)
            pend_age[pend_list[i]] = 1;
        return;
    }
    pend_site = 0; /* (counted as the frame-start flush's, whose place this takes) */
    for (j = 0; j < KH1_CMD_TARGETS; j++)
        if (sel >> j & 1 && tgt[j].used > wait)
            wait = tgt[j].used;
    for (i = 0; i < pend_n; i++) {
        u32 b = pend_list[i], own = pend_own[b];
        int whole = pend_whole(b);
        if (!pend_age[b]) {
            pend_age[b] = 1;
            left |= own;
            pend_list[k++] = (u16)b;
            continue;
        }
        if (kh1_vita_blitsel >= 2)
            bl_check(b, own);
        for (j = 0; j < KH1_CMD_TARGETS; j++) {
            if (!(own >> j & 1) || (whole && ps_test(j, &tgt[j], b, pend_24[b])))
                continue;
            if (!any++) {
                u32 q;
                for (q = 0; q < KH1_CMD_TARGETS; q++) /* #498 */
                    if (sel >> q & 1)
                        pal_after(&tgt[q], "an upload held a frame");
                if (!scene_done(wait)) {
                    kh1_vita_pend_old_waits++;
                    wait_scene(wait, 1);
                }
                for (q = 0; q < KH1_CMD_TARGETS; q++) /* #510 */
                    if (sel >> q & 1)
                        pres_wait(&tgt[q], "an upload held a frame");
            }
            if (whole)
                ps_store(j, &tgt[j], b, pend_24[b]);
            else
                ps_forget_block(j, &tgt[j], b);
            pend_write(&tgt[j], b, pend_mask[b], pend_24[b]);
            kh1_vita_pend_cpu_rt[tgt[j].rt < 8 ? tgt[j].rt : 7]++;
            kh1_vita_pend_site_w[0]++;
            kh1_vita_pend_rt[tgt[j].rt < 8 ? tgt[j].rt : 7]++;
            kh1_vita_pend_full += whole;
        }
        pend_own[b] = 0;
        kh1_vita_pend_old_n++;
    }
    pend_n = k;
    for (j = 0; j < KH1_CMD_TARGETS; j++)
        if (sel >> j & 1 && !(left >> j & 1))
            tgt[j].pend = 0;
    pend_site = 5;
    bl_key = ~0u;
}
static void pend_lazy_check(void) {
    static u32 chk[0x4000], gen[0x4000], g;
    u32 i, c, n = 0;
    if (!lz_old)
        lz_old = malloc(0x4000 * 256);
    if (!lz_old)
        return;
    g++;
    for (i = 0; i < pend_n; i++) {
        u32 b = pend_list[i], sum = 0, x = 0, sq = 0, h;
        const u32 *w = kh1_pipes_snap ? kh1_gsmem_snap_block(b) : 0;
        if (!w)
            continue;
        for (c = 0; c < 64; c++) {
            sum += w[c];
            x ^= w[c] * 0x9E3779B1u;
            sq += (w[c] >> 7) * (w[c] | 1u);
        }
        h = sum ^ (x << 7 | x >> 25) ^ sq * 0x85EBCA6Bu;
        if (gen[b] == g - 1 && !pend_renew[b]) {
            kh1_vita_pend_lazy_checked++;
            if (h != chk[b]) {
                kh1_vita_pend_lazy_changed++;
                lz_suspect[b] = 1;
                n++;
            }
        } else if (!lz_suspect[b]) {
            memcpy(lz_old[b], w, 256); /* (what the frame-start flush would write now) */
            lz_cmp[b] = 1;
            lz_fresh[b] = 0;
        }
        chk[b] = h;
        gen[b] = g;
        pend_renew[b] = 0;
    }
    if (n) {
        static u32 said;
        if (said++ < 16)
            kh1_vita_log("kh1-vgl: pendlazy check: game frame %u: %u held blocks' words changed with no new upload (suspect until "
                         "uploaded whole again or written)\n", kh1_vita_game_frame, n);
    }
}
static void pend_flush(Target *only) {
    pend_flush_sel(only ? 1u << (u32)(only - tgt) : ~0u, 1);
}

/* blitsel: target ti is made again: the blocks held for it over a blit were to go into the old memory */
static void bl_forget(u32 ti) {
    u32 i, k = 0;
    for (i = 0; i < pend_n; i++) {
        u32 b = pend_list[i];
        if (bl_held(b) && pend_own[b] >> ti & 1) {
            pend_own[b] &= ~(1u << ti);
            kh1_vita_bl_drop++;
        }
        if (pend_own[b])
            pend_list[k++] = (u16)b;
        else if (bl_rec)
            bl_rec[b].on = 0;
    }
    pend_n = k;
}
/* blitsel: target t's index now names another buffer: what was held for the old one over a blit is written there */
static void bl_move(Target *t, u32 key) {
    u32 i, ti = (u32)(t - tgt);
    if (!kh1_vita_blitsel || !t->pend || (t->fbp == (key >> 8 & 0xFFF) && t->fbw == (key >> 20 & 63)))
        return;
    for (i = 0; i < pend_n; i++)
        if (pend_own[pend_list[i]] >> ti & 1 && bl_held(pend_list[i])) {
            kh1_vita_bl_moved++;
            pend_flush(t);
            return;
        }
}

/* blitgpu: w x h texels of s at (sx, sy) drawn into d at (dx, dy) as a scene of its own; 0 when it could not begin */
static Target blit_tmp;
static int blit_draw(Target *d, Target *s, u32 sx, u32 sy, u32 dx, u32 dy, u32 w, u32 h) {
    static const u8 cx[6] = { 0, 1, 0, 1, 1, 0 }, cy[6] = { 0, 0, 1, 0, 1, 1 };
    static f32 v[24];
    u32 k;
    glBindFramebuffer(GL_FRAMEBUFFER, d->fbo);
    if (!vglBindSharedDepthBuffer(d->fbo, KH1_DS_NONE, d->w, d->h))
        return 0;
    if (kh1_vita_dls && KH1_DLS_HAVE)
        vglSharedDepthLoadStoreKH1(KH1_DS_NONE, GL_FALSE, GL_FALSE);
    glViewport(0, 0, d->w, d->h);
    glBindTexture(GL_TEXTURE_2D, s->texture); /* (texel centres, nearest: the texels as they are) */
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    texp_forget(s->texture);
    for (k = 0; k < 6; k++) {
        v[k * 4 + 0] = (f32)(dx + cx[k] * w) * 2.0f / d->w - 1.0f;
        v[k * 4 + 1] = (f32)(dy + cy[k] * h) * 2.0f / d->h - 1.0f;
        v[k * 4 + 2] = (f32)(sx + cx[k] * w) / s->w;
        v[k * 4 + 3] = (f32)(sy + cy[k] * h) / s->h;
    }
    kh1_vgl_copy_tris(s->texture, v, 6);
    state_reset();
    d->used = s->used = ++scene_no;
    d->wused = d->used;
    d->wver++;
    return 1;
}
/* the blit by the GPU: 1 done, 0 left to the CPU */
static int blit_gpu(Target *s, Target *d, u32 sx, u32 sy, u32 dx, u32 dy, u32 w, u32 h) {
    if (sx >= s->w || sy >= s->h || dx >= d->w || dy >= d->h || !w || !h)
        return 1; /* (nothing of it lands) */
    w = w < s->w - sx ? w : s->w - sx;
    w = w < d->w - dx ? w : d->w - dx;
    h = h < s->h - sy ? h : s->h - sy;
    h = h < d->h - dy ? h : d->h - dy;
    if (!s->fbo || !d->fbo || !s->texture || (s == d && sx < dx + w && dx < sx + w && sy < dy + h && dy < sy + h))
        return 0; /* (a copy over itself: the CPU's row order) */
    if (s != d)
        return blit_draw(d, s, sx, sy, dx, dy, w, h);
    return target_make(&blit_tmp, s->rt, s->w, s->h) && blit_draw(&blit_tmp, s, sx, sy, sx, sy, w, h) &&
           blit_draw(d, &blit_tmp, sx, sy, dx, dy, w, h);
}
/* blitgpu=2: the two targets as the CPU's flush and copy would leave them (e: [0] d, [1] s), then compared */
static u32 *bg_e[2], bg_cap[2];
static int bg_expect(Target *s, Target *d, u32 sx, u32 sy, u32 dx, u32 dy, u32 w, u32 h) {
    Target *t[2], f;
    u32 q, i, y, n = s == d ? 1 : 2, *es;
    t[0] = d;
    t[1] = s;
    wait_scene(s->used > d->used ? s->used : d->used, 3);
    for (q = 0; q < n; q++) {
        u32 size = t[q]->stride * t[q]->h;
        if (size > bg_cap[q]) {
            free(bg_e[q]);
            bg_e[q] = malloc(size * 4);
            bg_cap[q] = bg_e[q] ? size : 0;
        }
        if (!bg_e[q])
            return 0;
        memcpy(bg_e[q], t[q]->mem, size * 4);
        f = *t[q];
        f.mem = (u8 *)bg_e[q];
        for (i = 0; i < pend_n; i++)
            if (pend_own[pend_list[i]] >> (t[q] - tgt) & 1)
                pend_write(&f, pend_list[i], pend_mask[pend_list[i]], pend_24[pend_list[i]]);
    }
    es = bg_e[n - 1];
    for (y = 0; y < h && sy + y < s->h && dy + y < d->h; y++) {
        u32 c = w;
        if (sx >= s->w || dx >= d->w)
            break;
        c = c < s->w - sx ? c : s->w - sx;
        c = c < d->w - dx ? c : d->w - dx;
        memmove(bg_e[0] + (dy + y) * d->stride + dx, es + (sy + y) * s->stride + sx, c * 4);
    }
    return 1;
}
/* does the CPU see what the GPU drew?  Once: a pattern drawn into a second target, and from there into a third */
static void bg_control(void) {
    static Target a, b, c;
    static int done;
    u32 x, y, nb = 0, nc = 0;
    if (done++ || !target_make(&a, KH1_RT_COUNT, 64, 64) || !target_make(&b, KH1_RT_COUNT, 64, 64) ||
        !target_make(&c, KH1_RT_COUNT, 64, 64))
        return;
#define BG_PAT(x, y) (((x) * 0x01030507u) ^ ((y) * 0x05000B01u) ^ 0x40302010u)
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++)
            ((u32 *)a.mem)[y * a.stride + x] = BG_PAT(x, y);
    blit_draw(&b, &a, 0, 0, 0, 0, 64, 64);
    blit_draw(&c, &b, 0, 0, 32, 16, 32, 48);
    finish_at(3);
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++) {
            nb += ((u32 *)b.mem)[y * b.stride + x] != BG_PAT(x, y);
            nc += ((u32 *)c.mem)[y * c.stride + x] != (x >= 32 && y >= 16 ? BG_PAT(x - 32, y - 16) : 0);
        }
#undef BG_PAT
    kh1_vita_log("kh1-vgl: blitgpu check: control: a pattern drawn by the GPU and read by the CPU: %u of 4096 pixels differ, "
                 "drawn on from there: %u%s\n", nb, nc, nb ? " (the CPU does not see the GPU's pixels: the check says nothing)"
                                                          : "");
}
static void bg_compare(Target *s, Target *d) {
    Target *t[2];
    u32 q, x, y, bad = 0, fx = 0, fy = 0;
    bg_control();
    t[0] = d;
    t[1] = s;
    wait_scene(s->used > d->used ? s->used : d->used, 3);
    for (q = 0; q < (s == d ? 1u : 2u); q++)
        for (y = 0; y < t[q]->h; y++)
            for (x = 0; x < t[q]->w; x++)
                if (((u32 *)t[q]->mem)[y * t[q]->stride + x] != bg_e[q][y * t[q]->stride + x] && !bad++)
                    fx = x, fy = y | q << 31;
    kh1_vita_bg_checked++;
    if (bad && kh1_vita_bg_bad++ < 16)
        kh1_vita_log("kh1-vgl: blitgpu check: game frame %u: %u pixels of a blit's targets (%u to %u) other than the CPU's "
                     "copy gives, the first in its %s at (%u, %u): %08x, not %08x\n", kh1_vita_game_frame, bad, (u32)(s - tgt),
                     (u32)(d - tgt), fy >> 31 ? "source" : "destination", fx, fy & 0xFFFF,
                     ((u32 *)t[fy >> 31]->mem)[(fy & 0xFFFF) * t[fy >> 31]->stride + fx],
                     bg_e[fy >> 31][(fy & 0xFFFF) * t[fy >> 31]->stride + fx]);
}

/* #481 (config blitmap=, default 1; 0 = as #454: every blit copies w x h pixels at the transfer's numbers; 2 = 1 with
 * its check): cmdbuf.c names a transfer's targets (tgt_at) as if its buffers were CT32, 64 x 32 a page.  A PSMT4 page
 * is 128 x 128: Destiny Islands room 5's texture animation (texanim.c func_00101a18, a 128 x 64 texel cell of an atlas
 * over the texture's place) was so taken for a copy between the slot capture and the off-screen target.  Here the GS
 * blocks the two rectangles lie in are worked out by their own format's layout, against the pages of every target:
 *   - the destination in no target: no target's pixel changes, and GS memory's model has made the copy already (the
 *     texture cache reads it there): nothing to flush, wait for or draw;
 *   - the destination in targets, the source in none: GS memory has the source's bytes, so the destination's blocks are
 *     pended from it, as an upload's are;
 *   - both in targets: the pixels may be the GPU's alone: #454's path, as before.
 * #543 (pendhi=1, docs/native-rb.md "Copies of a target's upper bits"): a T8H, T4HL or T4HH rectangle in the pages of a
 * target of CT24 pixels (the display, the Z area as colour, the movie) touches none of them: a room's texture sheet
 * lies in the display's upper byte, and Monstro's chambers copy a cell of it onto another ten times a second, which moved
 * 64 x 256 of the picture itself.  Into a CT32 target such a copy pends its bits from GS memory, as an upload does, and
 * never moves a colour
 * The check (2) finds both sets again texel by texel, by the blocks' numbers as an upload's list has them, and counts the
 * transfers whose sets differ; and for a copy of whole blocks it compares the destination's blocks in the frame copy of
 * GS memory with the source's (the model made the copy; a block loaded again later in the same frame also differs) */
/* PENDHI-TEST-BEGIN (tests/host/pendhi_test.c: the copies, #543) */
int kh1_vita_blitmap = 1;
volatile u32 kh1_vita_bm_none, kh1_vita_bm_lost, kh1_vita_bm_gs, kh1_vita_bm_gpu, kh1_vita_bm_checked, kh1_vita_bm_bad,
    kh1_vita_bm_blk, kh1_vita_bm_blkbad, kh1_vita_bm_blkold;
extern volatile u32 kh1_gsmem_snap_stale;
volatile u32 kh1_vita_ph_copies; /* #543: the copies of upper bits so far */
/* a target (tgt_key) of CT24 pixels, for a rectangle in an upper-bits format: none of its bits are there */
static int bm_apart(u32 key, u32 psm) {
    u32 rt = key & 0xFF;
    return pend_fmt(psm) >= 2 && (rt == KH1_RT_DISPLAY || rt == KH1_RT_ZCOLOR || rt == KH1_RT_MOVIE);
}
/* the targets (bit i: r->tgt[i]) with pixels in the pages of a w x h rectangle at (x, y) of the buffer bb (BITBLTBUF's
 * half: BP, BW, PSM), one address every 8 x 8 texels (a block's smallest side: every block is met); ~0u for a format the
 * model does not have */
static u32 bm_targets(const KH1CmdRec *r, u32 bb, u32 x, u32 y, u32 w, u32 h) {
    u32 psm = bb >> 24 & 63, bp = bb & 0x3FFF, bw = bb >> 16 & 63, pg[16] = { 0 }, i, q, m = 0, xx, yy, sh;
    if (kh1_gsmem_addr(psm, 0, 1, 0, 0) == ~0u)
        return ~0u;
    sh = psm == KH1_PSMT4 ? 14 : psm == KH1_PSMT8 ? 13 : (psm & 0xF) == 2 || (psm & 0xF) == 0xA ? 12 : 11; /* a page's units */
    for (yy = y & ~7u; yy < y + h; yy += 8)
        for (xx = x & ~7u; xx < x + w; xx += 8) {
            q = kh1_gsmem_addr(psm, bp, bw, xx & 2047, yy & 2047) >> sh & 511;
            pg[q >> 5] |= 1u << (q & 31);
        }
    for (i = 0; i < r->ntgt && i < KH1_CMD_TARGETS; i++) {
        u32 f = r->tgt[i] >> 8 & 0xFFF;
        if (bm_apart(r->tgt[i], psm))
            continue;
        for (q = f; q < f + r->tpages[i] && q < 512; q++)
            if (pg[q >> 5] >> (q & 31) & 1) {
                m |= 1u << i;
                break;
            }
    }
    return m;
}
static void pend_add(Target *t, u32 key, const KH1CmdXfer *x, u32 dx, u32 dy, u32 w, u32 h);
/* the check: a texel's block, by pend_add_calc's units */
static u32 bm_block(u32 bb, u32 x, u32 y) {
    u32 psm = bb >> 24 & 63, a = kh1_gsmem_addr(psm, bb & 0x3FFF, bb >> 16 & 63, x & 2047, y & 2047);
    a >>= psm == KH1_PSMT4 ? 3 : psm == KH1_PSMT8 ? 2 : (psm & 0xF) == 2 || (psm & 0xF) == 0xA ? 1 : 0;
    return a >> 6 & 0x3FFF;
}
static u32 bm_check_targets(const KH1CmdRec *r, u32 bb, u32 x, u32 y, u32 w, u32 h) {
    u32 i, xx, yy, m = 0;
    if (kh1_gsmem_addr(bb >> 24 & 63, 0, 1, 0, 0) == ~0u)
        return ~0u;
    for (yy = y; yy < y + h; yy++)
        for (xx = x; xx < x + w; xx++) {
            u32 b = bm_block(bb, xx, yy);
            for (i = 0; i < r->ntgt && i < KH1_CMD_TARGETS; i++) {
                u32 b0 = (r->tgt[i] >> 8 & 0xFFF) * 32;
                if (b >= b0 && b < b0 + r->tpages[i] * 32 && !bm_apart(r->tgt[i], bb >> 24 & 63))
                    m |= 1u << i;
            }
        }
    return m;
}
static void bm_check(const KH1CmdRec *r, const KH1CmdXfer *x, u32 src, u32 dst) {
    u32 s1 = bm_check_targets(r, x->bb_lo, x->sx, x->sy, x->w, x->h), xx, yy,
        d1 = bm_check_targets(r, x->bb_hi, x->dx, x->dy, x->w, x->h);
    kh1_vita_bm_checked++;
    if ((s1 != src || d1 != dst) && kh1_vita_bm_bad++ < 16)
        kh1_vita_log("kh1-vgl: blitmap check: game frame %u: BITBLTBUF %08x %08x (%u, %u) to (%u, %u) %u x %u: targets %08x to "
                     "%08x, by its texels %08x to %08x\n", kh1_vita_game_frame, x->bb_lo, x->bb_hi, x->sx, x->sy, x->dx, x->dy,
                     x->w, x->h, src, dst, s1, d1);
    if (!kh1_pipes_snap || src == ~0u || dst || (x->bb_lo ^ x->bb_hi) >> 24 & 63 || (x->sx | x->sy | x->dx | x->dy | x->w | x->h) & 15 ||
        ((x->bb_lo >> 24 & 63) == KH1_PSMT4 && (x->sx | x->dx | x->w) & 31))
        return;
    for (yy = 0; yy < x->h; yy += 16) /* (every PSMT8 / PSMT4 block; of the smaller blocks a part) */
        for (xx = 0; xx < x->w; xx += 16) {
            u32 w[64], left = kh1_gsmem_snap_stale;
            int differ;
            memcpy(w, kh1_gsmem_snap_block(bm_block(x->bb_lo, x->sx + xx, x->sy + yy)), 256);
            differ = memcmp(w, kh1_gsmem_snap_block(bm_block(x->bb_hi, x->dx + xx, x->dy + yy)), 256) != 0;
            if (kh1_gsmem_snap_stale != left) { /* (a page this take left out, #329: older bytes, wanted from now on) */
                kh1_vita_bm_blkold++;
                continue;
            }
            kh1_vita_bm_blk++;
            kh1_vita_bm_blkbad += differ;
        }
}
/* the transfer x by its real blocks: 1 done (no target's pixels move), 0 #454's path */
static int blit_map(const KH1CmdRec *r, const KH1CmdXfer *x) {
    u32 src = bm_targets(r, x->bb_lo, x->sx, x->sy, x->w, x->h), dst = bm_targets(r, x->bb_hi, x->dx, x->dy, x->w, x->h), i;
    int hi = pend_fmt(x->bb_hi >> 24 & 63) >= 2; /* #543 */
    if (kh1_vita_blitmap >= 2)
        bm_check(r, x, src, dst);
    kh1_vita_ph_copies += hi;
    if (src == ~0u || dst == ~0u || (src && dst && !hi)) {
        kh1_vita_bm_gpu++;
        return 0;
    }
    if (!dst) {
        if (src)
            kh1_vita_bm_lost++; /* (a target's pixels copied to a place no target has: GS memory's bytes only) */
        else
            kh1_vita_bm_none++;
        return 1;
    }
    kh1_vita_bm_gs++;
    i = (u32)__builtin_ctz(dst); /* (the first, as an upload's: tgt_at) */
    if (tgt[i].mem)
        pend_add(&tgt[i], r->tgt[i], x, x->dx, x->dy, x->w, x->h);
    return 1;
}
/* PENDHI-TEST-END */

static int pend_outside(const Target *t, u32 b) {
    u32 pg = ((b & 0x3FFF) - t->fbp * 32) >> 5 & 511;
    return !t->fbw || pg % t->fbw * 64 >= t->w || pg / t->fbw * 32 >= t->h;
}

/* an upload's (BITBLTBUF's destination) w x h at (dx, dy), or a copy's from GS
 * memory: the words it wrote. Session 150: only the blocks that land in the
 * target's pixels, and the target pending only when one does: a wait for the
 * GPU for words pend_write would drop was the Dive's ~7 ms a frame there */
/* 2026-11-14 (config pendmemo=, default 1; 0 = each upload's blocks worked out anew; 2 = on, with its check): the
 * block list of an upload into a target, kept by the upload's BITBLTBUF destination, rectangle and target.  The list is
 * a pure function of those (kh1_gsmem_addr's layout and the target's size), and the game streams the same uploads
 * every frame (~170 a frame in Traverse Town's busier view, ~50 blocks each: ~25 us an upload on the Vita, 133 ms a
 * 2 s window).  A kept list is replayed in the order it was made, so the pending list and its masks come out the
 * same.  The check (2) works each list out as well and compares */
int kh1_vita_pendmemo = 1;
volatile u32 kh1_vita_pendmemo_hit, kh1_vita_pendmemo_made, kh1_vita_pendmemo_checked, kh1_vita_pendmemo_bad;
typedef struct {
    u32 bb_hi, key, pos, size, tsize, n, in, out, seq, frame; /* (seq, frame: its last upload, for pkp_say) */
    u16 *b;
    u64 *m; /* 0: every block whole */
    u8 ok, ti;
} PendMemo;
#define PMEMO_N 1024
#define PMEMO_MAX 0x4000
static PendMemo pmemo[PMEMO_N];
static u32 pend_seq; /* the uploads into targets so far */
static u16 pm_b[PMEMO_MAX];
static u64 pm_m[PMEMO_MAX];
/* the upload's blocks: pended at once (rec 0), or listed in pm_b / pm_m for rec (0 returned when they do not fit) */
static int pend_add_calc(Target *t, const KH1CmdXfer *x, u32 dx, u32 dy, u32 w, u32 h, PendMemo *rec) {
    u32 psm = x->bb_hi >> 24 & 63, bp = x->bb_hi & 0x3FFF,
        bw = x->bb_hi >> 16 & 63, ti = (u32)(t - tgt);
    u32 bwid, bhgt, sh, bx, by, xx, yy;
    int ct24 = pend_fmt(psm), part = 0;
    bwid = psm == KH1_PSMT4                                             ? 32
           : psm == KH1_PSMT8 || (psm & 0xF) == 2 || (psm & 0xF) == 0xA ? 16
                                                                        : 8;
    bhgt = psm == KH1_PSMT8 || psm == KH1_PSMT4 ? 16 : 8;
    sh = psm == KH1_PSMT4   ? 3
         : psm == KH1_PSMT8 ? 2
         : bwid == 16       ? 1
                            : 0; /* kh1_gsmem_addr's units to words */
    for (by = dy / bhgt; by <= (dy + h - 1) / bhgt; by++)
        for (bx = dx / bwid; bx <= (dx + w - 1) / bwid; bx++) {
            u32 x0 = bx * bwid, y0 = by * bhgt,
                b = kh1_gsmem_addr(psm, bp, bw, x0, y0) >> sh >> 6;
            u64 m = 0;
            if (pend_outside(t, b)) {
                if (rec)
                    rec->out++;
                else
                    kh1_vita_pend_out++;
                continue;
            }
            if (rec)
                rec->in++;
            else {
                kh1_vita_pend_in++;
                t->pend = 1;
            }
            if (x0 >= dx && y0 >= dy && x0 + bwid <= dx + w &&
                y0 + bhgt <= dy + h) /* a whole block */
                m = ~0ull;
            else
                for (yy = y0 < dy ? dy : y0; yy < y0 + bhgt && yy < dy + h; yy++)
                    for (xx = x0 < dx ? dx : x0; xx < x0 + bwid && xx < dx + w;
                         xx++)
                        m |= 1ull
                             << (kh1_gsmem_addr(psm, bp, bw, xx, yy) >> sh & 63);
            if (!rec) {
                pend_block(ti, b, m, ct24);
                continue;
            }
            if (rec->n == PMEMO_MAX)
                return 0;
            part |= m != ~0ull;
            pm_b[rec->n] = (u16)(b & 0x3FFF);
            pm_m[rec->n++] = m;
        }
    return rec ? 1 + part : 1;
}
static void pend_add(Target *t, u32 key, const KH1CmdXfer *x, u32 dx, u32 dy,
                     u32 w, u32 h) {
    u32 psm = x->bb_hi >> 24 & 63, ti = (u32)(t - tgt), i;
    int ct24 = pend_fmt(psm);
    if (kh1_gsmem_addr(psm, 0, 1, 0, 0) == ~0u || !w || !h)
        return;
    bl_move(t, key);
    t->fbp = key >> 8 & 0xFFF;
    t->fbw = key >> 20 & 63;
    kh1_vita_pend_up_rt[t->rt < 8 ? t->rt : 7]++;
    if (ct24 >= 2) { /* #497 */
        static u32 said;
        kh1_vita_ph_up[ct24 / 2 - 1]++;
        if (said++ < 8)
            kh1_vita_log("kh1-vgl: pendhi: game frame %u: a PSM %02x upload (BP %04x BW %u, %u x %u at %u, %u) into a target "
                         "(rt %u, fbp %03x, fbw %u)\n", kh1_vita_game_frame, psm, x->bb_hi & 0x3FFF, x->bb_hi >> 16 & 63, w, h,
                         dx, dy, t->rt, t->fbp, t->fbw);
        if (t->rt == KH1_RT_DISPLAY) {
            kh1_vita_ph_none++;
            if (kh1_vita_pendhi < 2)
                return; /* (a CT24 pixel has none of these bits) */
        }
    }
    if (kh1_vita_pendmemo && dx < 0x10000 && dy < 0x10000 && w < 0x10000 && h < 0x10000 && t->w < 0x10000 && t->h < 0x10000) {
        u32 pos = dx | dy << 16, size = w | h << 16, tsize = t->w | t->h << 16,
            hh = (x->bb_hi * 0x9E3779B1u) ^ (pos * 0x85EBCA6Bu) ^ (size * 0xC2B2AE35u) ^ (key * 0x27D4EB2Fu) ^ ti;
        PendMemo *e = &pmemo[(hh ^ hh >> 15) % PMEMO_N], fresh;
        int hit = e->ok && e->bb_hi == x->bb_hi && e->key == key && e->pos == pos && e->size == size && e->tsize == tsize &&
                  e->ti == ti;
        if (!hit || kh1_vita_pendmemo == 2) {
            int r;
            memset(&fresh, 0, sizeof fresh);
            r = pend_add_calc(t, x, dx, dy, w, h, &fresh);
            if (!r) { /* (too many blocks for a list: as before) */
                pend_add_calc(t, x, dx, dy, w, h, 0);
                return;
            }
            if (hit) {
                int bad = fresh.n != e->n || fresh.in != e->in || fresh.out != e->out || (r == 2) != (e->m != 0) ||
                          memcmp(pm_b, e->b, e->n * sizeof *e->b) || (e->m && memcmp(pm_m, e->m, e->n * sizeof *e->m));
                kh1_vita_pendmemo_checked++;
                kh1_vita_pendmemo_bad += bad;
            } else {
                free(e->b);
                free(e->m);
                fresh.b = fresh.n ? malloc(fresh.n * sizeof *fresh.b) : 0;
                fresh.m = fresh.n && r == 2 ? malloc(fresh.n * sizeof *fresh.m) : 0;
                if (fresh.n && (!fresh.b || (r == 2 && !fresh.m))) { /* (no memory: as before) */
                    free(fresh.b);
                    free(fresh.m);
                    e->ok = 0;
                    e->b = 0;
                    e->m = 0;
                    pend_add_calc(t, x, dx, dy, w, h, 0);
                    return;
                }
                if (fresh.n) {
                    memcpy(fresh.b, pm_b, fresh.n * sizeof *fresh.b);
                    if (fresh.m)
                        memcpy(fresh.m, pm_m, fresh.n * sizeof *fresh.m);
                }
                fresh.bb_hi = x->bb_hi;
                fresh.key = key;
                fresh.pos = pos;
                fresh.size = size;
                fresh.tsize = tsize;
                fresh.ti = (u8)ti;
                fresh.ok = 1;
                *e = fresh;
                kh1_vita_pendmemo_made++;
            }
        }
        if (hit)
            kh1_vita_pendmemo_hit++;
        e->seq = ++pend_seq;
        e->frame = kh1_vita_game_frame;
        kh1_vita_pend_in += e->in;
        kh1_vita_pend_out += e->out;
        if (e->in)
            t->pend = 1;
        if (e->m)
            for (i = 0; i < e->n; i++)
                pend_block(ti, e->b[i], e->m[i], ct24);
        else
            for (i = 0; i < e->n; i++)
                pend_block(ti, e->b[i], ~0ull, ct24);
        return;
    }
    pend_add_calc(t, x, dx, dy, w, h, 0);
}

/* pkpart: the uploads that hold block b, pending in part for target j, by the kept lists (their numbers are their
 * order), and with gsprov=1 the game code that sent the block's last one: a block is looked up once in 600 frames, 48
 * lines in all */
static void pkp_say(u32 j, u32 b) {
    static u8 seen[0x4000];
    static u32 said, since;
    const Target *t = &tgt[j];
    u32 k, n, rel, bx, by, pv = kh1_gsmem_snap_id[b & 0x3FFF][3];
    if (said >= 48)
        return;
    if (kh1_vita_game_frame - since >= 600) {
        memset(seen, 0, sizeof seen);
        since = kh1_vita_game_frame;
    }
    if (seen[b & 0x3FFF])
        return;
    seen[b & 0x3FFF] = 1;
    pk_place(t, b, &rel, &bx, &by);
    for (k = 0; k < PMEMO_N && said < 48; k++) {
        const PendMemo *e = &pmemo[k];
        if (!e->ok || e->ti != j || kh1_vita_game_frame - e->frame > 1)
            continue;
        for (n = 0; n < e->n && e->b[n] != b; n++)
            ;
        if (n == e->n)
            continue;
        said++;
        kh1_vita_log("kh1-vgl: pkpart: game frame %u: target %u (rt %u, fbp %03x, %u x %u): block %04x at (%u, %u) is pending "
                     "in part (words %08x%08x, format %u); in upload %u (frame %u): PSM %02x BP %04x BW %u, %u x %u at %u, %u, "
                     "words %08x%08x; sender %08x\n", kh1_vita_game_frame, j, t->rt, t->fbp, t->w, t->h, b, bx, by,
                     (u32)(pend_mask[b] >> 32), (u32)pend_mask[b], pend_24[b], e->seq, e->frame, e->bb_hi >> 24 & 63,
                     e->bb_hi & 0x3FFF, e->bb_hi >> 16 & 63, e->size & 0xFFFF, e->size >> 16, e->pos & 0xFFFF, e->pos >> 16,
                     e->m ? (u32)(e->m[n] >> 32) : ~0u, e->m ? (u32)e->m[n] : ~0u,
                     pv && pv <= KH1_GSPROV_N ? kh1_gsmem_prov_key[pv - 1][1] : 0);
    }
}

/* The shader generator is unchanged; only texture views and duplicate uniform
 * names are adapted for GL's combined vertex/fragment program namespace. */
#define PROGRAMS 768
static GLuint vertex_shader[KH1_VERT_VARIANTS];
static struct {
    KH1ShaderKey key;
    GLuint shader;
} fragment_shader[256];
static u32 fragment_count;
/* um: u_m[lo*4]'s location by lo, looked up once (was snprintf + a name lookup
 * every native draw) */
/* uv/uok (0.0.22): the last values set on the program for view, xf, fxf and
 * u[0..3]; GL keeps a program's uniforms, so the same values again need no
 * glUniform4fv (nor vitaGL's copy of them into the draw's uniform buffer) */
typedef struct {
    KH1ShaderKey key;
    u32 variant;
    GLuint id;
    GLint u[4], xf, fxf, view, sampler;
    GLint um[KH1_NAT_MATS + 1];
    u8 um_ok[KH1_NAT_MATS + 1];
    f32 uv[7][4];
    u32 uok;
    /* 2026-11-16 (cmdptr, docs/cmd-state-ptr.md): the uniform slot (in the frame ufr's copy of the uniform ring) u[0 .. 3]
     * were last set from by the draw path; any other uni4 of those four forgets it */
    const f32 *ulast;
    u32 ufr;
    /* 0.0.26 (matdedup): the native matrices this program holds (u_m by slot), mvalid the slots set */
    f32 (*mlast)[16];
    u32 mvalid;
    u8 samp_set;
    u8 fast; /* 0.0.97: kh1_shader_fast of its key (2: its texel read direct, only for a texture at its own size) */
    u32 sdraws, smap, sverts; /* 2026-11-12 (shaderstat=1): this window's draws, of them P2 / P3 map draws, vertices */
} Program;
int kh1_vita_unidedup = 1;
volatile u32 kh1_vita_uni_set, kh1_vita_uni_kept, kh1_vita_uni_slotkept;
/* 0.0.26 (matdedup=1, the default): a native draw's matrices left out when the program already holds the same ones in
 * those u_m slots (GL keeps a program's uniforms).  vitaGL copies a program's whole default uniform buffer (~2.2 KiB with
 * u_m[128]) into GPU memory at each draw after any glUniform, so a draw that sets nothing copies nothing: the 0.0.25 log's
 * Destiny Islands had ~18,000 draws a window at ~21 us each, a map object's batches drawn one texture at a time with the
 * same matrix.  uni_draws counts the draws that still made vitaGL copy it (a uniform set, or a program switch) */
int kh1_vita_matdedup = 1;
/* 0.0.96 (config unirows=, default 1): a native draw names the u_m rows it reads (vglVertexUniformRowsKH1), so vitaGL
 * copies those into the draw's uniform buffer instead of the whole u_m[128] (2 KiB) at each draw after a glUniform;
 * unirows=0 copies the whole buffer as before.  unirows_named counts the draws that named their rows */
int kh1_vita_unirows = 1;
u32 kh1_vita_unirows_named;
volatile u32 kh1_vita_mat_set, kh1_vita_mat_kept, kh1_vita_uni_draws;
/* 0.0.96 (unirows=1, the default): tell the KH1 vitaGL fork which part of the
 * vertex default-uniform buffer the next draw can read.  Native shaders only
 * read their live u_m range and non-native shaders only read u_xf; fragment
 * uniforms live in a different buffer. */
extern u32 vgl_kh1_vrow_copies, vgl_kh1_vrow_bytes;
static int uni_dirty;
static void uni4(Program *p, u32 slot, GLint loc, const f32 *v) {
    if (kh1_vita_unidedup && p->uok >> slot & 1 &&
        !memcmp(p->uv[slot], v, 16)) {
        kh1_vita_uni_kept++;
        PC(PC_UNI_KEPT);
        return;
    }
    uni_dirty = 1;
    if (slot >= 3) p->ulast = 0; /* (cmdptr) */
    glUniform4fv(loc, 1, v);
    memcpy(p->uv[slot], v, 16);
    p->uok |= 1u << slot;
    kh1_vita_uni_set++;
    PC(PC_UNI_SET);
}
/* GL state the last draw left (reset each frame: the UI and presentation change
 * it between frames) */
static const KH1PipeKey *st_pk;
static int st_z, st_cull;
static u32 st_stencil;
static GLuint st_prog;
/* 0.0.23 (attrcache=1, the default): the vertex attributes last set (variant,
 * buffer, offset) and the index buffer bound; a ring draw's offset passed as
 * glDrawArrays' first vertex, so consecutive ring draws of a variant set their
 * seven pointers once.  attrcache=0: set for every draw, as before */
int kh1_vita_attrcache = 1;
volatile u32 kh1_vita_attr_set, kh1_vita_attr_kept;
static u32 st_avi, st_aoff;
static GLuint st_avbo, st_ebo;
static void state_reset(void) {
    st_avi = ~0u;
    st_aoff = ~0u;
    st_avbo = 0;
    st_ebo = ~0u;
    st_pk = 0;
    st_z = -1;
    st_cull = -1;
    st_stencil = ~0u;
    st_prog = 0;
}
static Program programs[PROGRAMS];
static u32 program_count;
/* 2026-11-12 (config shaderstat=1, off by default; docs/destiny-islands-live-views-0.0.107.md): each window, the
 * fragment programs with the most P2 / P3 map draws (the map's native variants, KH1_VERT_MAP ..) and with the most
 * draws overall, each with its key as shadergen.c writes it (format, texture function, blend, alpha test, frame
 * fetch, fog, fast or exact form), so the shader the waterfall's layers run can be read from the log */
int kh1_vita_shaderstat;
/* 2026-11-12 (config skipblend=, a diagnostic, 0 the default; the picture is wrong with it): translucent draws (a GPU
 * blend, or a shader that blends itself) into the 3D target not sent: 1 every one, 2 only the P2 / P3 map layers (the
 * map's native variants), to bound what drawing them cheaper could give */
int kh1_vita_skipblend;
u32 kh1_vita_skipblend_n;
/* 2026-12-07 (natra-8, config gpuprobe=, a diagnostic, 0 the default; docs/native-renderer-a.md "Where the GPU's time
 * goes"): vitaGL has no per-draw GPU time, so the probe takes one class of draws out a 2 s window at a time and the
 * windows' frame-start waits and pictures show what that class costs the GPU.  The classes (KH1_GP_*): 1 the map form's
 * opaque draws (natjc's kept lists, no blend, no discard), 2 its alpha-tested ones (a discard, no blend), 3 its blended
 * ones, 4 the other native draws (objects, far meshes, shadows, natvb), 5 the GS path's draws, all four kinds into the
 * 3D target; 6 every draw into the slot capture, off-screen, Z-as-colour and other targets; 7 not a cut: the native
 * opaque draws' programs built with no alpha test (no discard), so the GPU's hidden-surface removal takes them; 8 not a
 * cut either: the map form's draws (1-3) sent under a 1 x 1 scissor, so the GPU still runs their vertices and bins their
 * triangles but shades no pixel of them (their geometry's cost; 1 + 2 + 3 less it, their pixels').  1 cycles 0 (none),
 * 1 .. 8, a window each (the watchdog moves kh1_vita_gp_cls); 2 + N holds class N.  Every window the
 * draws and indices of each class are counted (the census) whatever is cut.  The picture is wrong while it runs; the
 * programs class 7 makes are not noted in progkeys.bin */
int kh1_vita_gpuprobe;
volatile u32 kh1_vita_gp_cls;
u32 kh1_vita_gp_n[KH1_GP_CLASSES][2], kh1_vita_gp_cut[2], kh1_vita_gp_form[2][4];
static u32 gp_nonote, gp_sc; /* (gp_sc: class 8's 1 x 1 scissor is set, put back at the next draw) */
static u32 gp_class(const Target *t, const KH1PipeKey *pk, const KH1Cmd *k, u32 vi) {
    u32 map;
    if (t->rt == KH1_RT_SLOT || t->rt == KH1_RT_OFFSCREEN || t->rt == KH1_RT_ZCOLOR || t->rt == KH1_RT_OTHER)
        return KH1_GP_TARGETS;
    if (t->rt != KH1_RT_MAIN)
        return 0;
    if (!(k && k->xv))
        return KH1_GP_GS;
    map = (k->xi32 == 2 && k->xkeep == KH1_KEEP_JC) || (vi >= KH1_VERT_MAP && vi < KH1_VERT_VARIANTS);
    if (!map)
        return KH1_GP_NATIVE;
    return pk->blend || pk->shader.fetch == 1 ? KH1_GP_MAPBLEND : pk->shader.discard ? KH1_GP_MAPATEST : KH1_GP_MAPOPAQUE;
}
void kh1_vita_shaderstat_lines(void (*out)(const char *line)) {
    static char text[16384];
    char line[400];
    u32 pass, n, i, j, shown[PROGRAMS];
    for (pass = 0; pass < 2; pass++) {
        n = 0;
        for (j = 0; j < 6; j++) {
            u32 best = ~0u, bv = 0;
            for (i = 0; i < program_count; i++) {
                u32 v = pass ? programs[i].sdraws : programs[i].smap, k, dup = 0;
                for (k = 0; k < n; k++) dup |= shown[k] == i;
                if (!dup && v > bv) {
                    bv = v;
                    best = i;
                }
            }
            if (best == ~0u)
                break;
            shown[n++] = best;
            {
                Program *p = &programs[best];
                KH1ShaderKey sk = p->key;
                const char *t = text, *e;
                u32 len;
                sk.fast = p->fast;
                text[0] = 0;
                kh1_shader_frag_cg(&sk, text, sizeof text);
                t = strstr(text, "shader: ");
                t = t ? t + 8 : text;
                e = strchr(t, '\n');
                len = e ? (u32)(e - t) : (u32)strlen(t);
                if (len > 260)
                    len = 260;
                snprintf(line, sizeof line, "kh1-vita: shaderstat %s #%u: %u draws (%u P2/P3 map), %u vertices, form %s: %.*s\n",
                         pass ? "all" : "map", j + 1, p->sdraws, p->smap, p->sverts,
                         p->fast == 2 ? "fast, direct read" : p->fast ? "fast" : "exact", (int)len, t);
                out(line);
            }
        }
    }
    for (i = 0; i < program_count; i++)
        programs[i].sdraws = programs[i].smap = programs[i].sverts = 0;
}
static char shader_text[KH1_SHADER_TEXT], adapted_text[KH1_SHADER_TEXT + 512];
static GLuint ring_vbo, native_vbo, join_vbo; /* (0.0.55: join_vbo the kept joined lists, cmdbuf.c natjc) */
/* 2026-11-13 (drawsplit=1, docs/destiny-islands-live-views-0.0.107.md "graphics thread"): sampled packed draws, the
 * port's part before the call and the call; draws by kind (0 the map variants from GPU memory, 1 other native draws from
 * GPU memory, 2 from the vertex ring) */
int kh1_vita_drawsplit;
u32 kh1_vita_ds_n, kh1_vita_ds_prep_us, kh1_vita_ds_call_us, kh1_vita_ds_kind[3];
/* the port's part split: [0] checks and scene marks, [1] program, pipeline, stencil, cull, [2] texture bind and the
 * 4-float uniforms, [3] the matrices and their rows, [4] attributes and index buffer; state changes counted over every
 * draw: [0] glUseProgram, [1] pipeline(), [2] stencil(), [3] cull */
u32 kh1_vita_ds_part[5], kh1_vita_ds_set[4];
static u32 ds_ctr;
/* natrb-11 (docs/native-rb.md, config opsample=): the submit's ops timed one in opsample, pseudo-random (as drawsplit's
 * sample), their us scaled by it for the per-op sums (the gpu ops, gpu parts and [RB] lines): two clock reads an op
 * (~0.68 us each) were ~69 ms a window at the island's horizon (~51,000 ops).  1 every op (as before), 0 none; a power of
 * two otherwise (8 the default); subtime=1 times every op (its steps start at the op's time) */
int kh1_vita_opsample = 8;
static u32 op_ctr;
/* natrb-11 (config rbmat=): natobj's draws (its vertex forms) set their matrices without matdedup's compare and copy:
 * a part's bones are its own, so the compare finds them kept almost never (0.0.255's horizon: ~5,200 natobj draws a
 * window, ~768 bytes compared and copied each).  1 the default, 0 matdedup for them too, 2 the check: the compare made
 * and counted, the matrices set all the same.  kh1_vita_rbm_n: [0] natobj draws set this way, [1] the check's
 * compares, [2] of them the same (kept under rbmat=0) */
int kh1_vita_rbmat = 1;
volatile u32 kh1_vita_rbm_n[3];
/* 2026-11-14 (docs/vita-gpu-draw-submission.md, the precomputed draws' proof of concept): by kind (0 the map: its
 * variants and natjc's kept lists, 1 other native, 2 the vertex ring) the sampled draws' port and call time, and over
 * every draw how many set nothing (program, pipeline, stencil, cull, texture, the 4-float uniforms, the matrices all
 * the draw before's: only its vertices and indices differ) */
u32 kh1_vita_dk_n[3], kh1_vita_dk_smp[3], kh1_vita_dk_port[3], kh1_vita_dk_call[3], kh1_vita_dk_rep[3], kh1_vita_dk_texonly[3];
/* 2026-11-14 (drawrep=, docs/vita-gpu-draw-submission.md, step 1 of the precomputed draws): a draw from GPU memory
 * whose pipeline, program, texture (and its scale), stencil, depth, cull, uniforms and matrices are the packed draw
 * before's, with only SET_UNIFORMS / SET_PROGRAMS / a SET_TEXTURE that kept its parameters between them, is handed to
 * the fork's vglDrawElementsPackedSameKH1: its vertex stream and indices only (the fork checks vitaGL's own state and
 * says no when any of it moved: then the full path).  rep_* the last packed draw's state, copied */
int kh1_vita_drawrep = 0; /* (2026-11-16: off by default: on 0.7.110, main merged in, drawrep=2 against 0 moved neither the
                           * pictures a second nor the graphics thread beyond two equal runs' spread, the picture the
                           * same (docs/pr99-review-fixes.md); 2 was the default on 2026-11-15 after 0.0.145 / 0.0.147; 1
                           * the same state only, 2 also the texture rebound) */
volatile u32 kh1_vita_rep_n, kh1_vita_rep_no, kh1_vita_rep_smp, kh1_vita_rep_us, kh1_vita_rep_tex;
volatile u32 kh1_vita_rep_split[2][3], kh1_vita_rep_split_n[2];
static SceUInt64 rep_tc;
static int rep_ok;
static const KH1PipeKey *rep_pk;
static Program *rep_psel;
static GLuint rep_tex, rep_ebo;
/* (2026-11-15, drawrep's palette fix) the palette the bound texture reads (vglTexturePalettePointer writes it into the
 * texture's GXM state, so a texture of the same id with another palette must be bound again: the Tex path), and the
 * last packed draw's */
static const void *bound_palp, *rep_palp;
static u32 rep_vi, rep_stencil, rep_z, rep_cull, rep_nm, rep_mlo, rep_xi32;
static f32 rep_view[4], rep_u[16], rep_xf[4], rep_m[KH1_NAT_MATS * 16];
static GLuint dk_tex;
static u32 dk_set(void) {
    return kh1_vita_ds_set[0] + kh1_vita_ds_set[1] + kh1_vita_ds_set[2] + kh1_vita_ds_set[3] + kh1_vita_uni_set +
           kh1_vita_mat_set;
}
int kh1_vita_vgldirect = 1;                   /* 0.0.66: config vgldirect= (the native draws by vglDrawElementsPackedKH1) */
u32 kh1_vita_direct_draws, kh1_vita_direct_fall;
u32 kh1_vita_natjc_mb = 8; /* (0.0.61: 4 was full in 0.0.59's landscape, ~130 ops a window found no room) */
static u8 *ring_data;
static GLuint ring_vbos[2]; /* (framewait=0) the two vertex rings, taken in turn */
static u8 *ring_datas[2];
static u32 ring_turn;
static GLuint compile_shader(GLenum type, const char *source) {
    GLuint id = glCreateShader(type);
    GLint ok = 0;
    SceUInt64 start = sceKernelGetProcessTimeWide();
    if (!id)
        return 0;
    glShaderSource(id, 1, &source, 0);
    glCompileShader(id);
    glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char error[1024];
        glGetShaderInfoLog(id, sizeof error, 0, error);
        kh1_vita_log("kh1-vgl: shader compile failed: %s\n%s\n", error, source);
        glDeleteShader(id);
        return 0;
    }
    if (kh1_vita_shaderlog)
        kh1_vita_log(
            "kh1-vgl: shader ready type %x in %llu us (vitaGL "
            "cache/compiler)\n",
            type, (unsigned long long)(sceKernelGetProcessTimeWide() - start));
    return id;
}
/* #164: a shader from the bytes of vitaGL's cache file (the progasync worker's compile; the bytes are freed) */
static GLuint binary_shader(GLenum type, void *bin, GLsizei len) {
    GLuint id = glCreateShader(type);
    GLint ok = 0;
    SceUInt64 start = sceKernelGetProcessTimeWide();
    if (id) {
        glShaderBinary(1, &id, 0, bin, len);
        glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            kh1_vita_log("kh1-vgl: progasync: the worker's shader did not load\n");
            glDeleteShader(id);
            id = 0;
        }
    }
    vglFree(bin);
    if (id && kh1_vita_shaderlog)
        kh1_vita_log("kh1-vgl: shader ready type %x in %llu us (progasync's binary)\n", type,
                     (unsigned long long)(sceKernelGetProcessTimeWide() - start));
    return id;
}
static void pa_free_bin(void *bin) {
    if (bin)
        vglFree(bin);
}
/* 0.0.97 (plan item 6, docs/gpu-fill.md; config.txt fastfs=): the fragment shaders' fast form (shadergen.c): 0 the
 * exact GS steps everywhere (as before); 1 the fast form; 2, the default, also its texel read straight from the
 * interpolated coordinate where the draw's texture is at its own size (a target sampled at another scale keeps form 1) */
int kh1_vita_fastfs = 2;
u32 kh1_vita_fastfs_draws[3], kh1_vita_fastfs_scaled;
/* 2026-11-17 (diagnostic, config fxcheap=N, off by default; docs/waterfall-fill.md): the GS path's blended draws (the
 * effects: PPP particles, mist, the water's shine) get a cheaper fragment shader, the cuts a bit each: 1 no alpha test
 * (discard), 2 no fog, 4 no TEXA, 8 no region clamp / taps (the texel read straight); 15 all of them (0.0.169's
 * fxcheap=1).  The picture may be wrong; the frame rate against fxcheap=0 at the same place is what each cut saves */
int kh1_vita_fxcheap;
u32 kh1_vita_fxcheap_progs;
/* #152 (config progwarm=, docs/shader-prewarm.md): 1, the default, the programs built are kept in
 * ux0:data/kh1/progkeys.bin (host/vita/progkeys.h) and the next start builds them all in kh1_vita_gxm_init, before the
 * game's first frame, instead of on their first draw (a fragment shader's compile and the link cost ~150-200 ms each
 * with a cold vitaGL shader cache, a few ms from a warm one: 0.0.169's 290-466 ms of `programs` in the 2 s windows
 * where a new kind of enemy first appeared); 0 neither reads nor writes the file (programs built on first draw, as
 * before) */
int kh1_vita_progwarm = 1;
u32 kh1_vita_progwarm_n, kh1_vita_progwarm_ms, kh1_vita_progwarm_fail, kh1_vita_progwarm_saves;
volatile u32 kh1_vita_prog_made; /* programs built after the start (on a first draw): the keys the file did not have */
#define PK_PATH "ux0:data/kh1/progkeys.bin"
#define PK_REC ((sizeof(KH1ShaderKey) + 1 + 3) & ~3u)
static u8 pk_recs[PROGRAMS * PK_REC], pk_file[KH1_PROGKEYS_HEADER + PROGRAMS * PK_REC];
static u32 pk_n, pk_dirty, pk_frame;
static volatile u32 pk_saving;
static SceUID pk_sema = -1;
static u32 pf_salt, prog_floor, frag_floor; /* #164 progfresh (below) */
static void pk_note(const KH1ShaderKey *sk, u32 vi) {
    if (!kh1_vita_progwarm || pk_n == PROGRAMS || pf_salt || gp_nonote) /* (#164 progfresh: the same keys again) */
        return;
    kh1_progkeys_set(pk_recs, pk_n++, sk, sizeof *sk, vi);
    pk_dirty = 1;
}
static int pk_saver(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    for (;;) {
        u32 len;
        SceUID f;
        if (sceKernelWaitSema(pk_sema, 1, 0) < 0)
            return 0;
        len = kh1_progkeys_bytes(kh1_progkeys_get16(pk_file + 10), sizeof(KH1ShaderKey));
        f = sceIoOpen(PK_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
        if (f >= 0) {
            sceIoWrite(f, pk_file, len);
            sceIoClose(f);
            kh1_vita_progwarm_saves++;
        }
        pk_saving = 0;
    }
}
/* on the GPU thread after a frame: the list handed to the saver thread when it grew, at most once a second */
static void pk_save_tick(void) {
    if (!pk_dirty || pk_saving || pk_sema < 0 || frames - pk_frame < 60)
        return;
    if (!kh1_progkeys_write(pk_file, sizeof pk_file, pk_recs, pk_n, sizeof(KH1ShaderKey), KH1_VERT_VARIANTS))
        return;
    pk_dirty = 0;
    pk_frame = frames;
    pk_saving = 1;
    sceKernelSignalSema(pk_sema, 1);
}
/* #164 (config progasync=, docs/shader-prewarm.md): 1, the default, a fragment shader the GPU thread meets after the
 * start (a key progkeys.bin did not have) is compiled on a low-priority thread (kh1_progasync) into vitaGL's shader
 * cache (vglCompileShaderCacheKH1, the fork's), and the draws that need it are skipped until it is there; the GPU thread
 * then reads it back from the cache (2-9 ms) and links it, instead of a ~300 ms compile in the middle of a fight.  0
 * compiles on the GPU thread at the first draw, as before.  Needs the fork's VGL_KH1_SHADER_CACHE_COMPILE (without it,
 * 0). */
#if defined(VGL_KH1_SHADER_CACHE_COMPILE) && VGL_KH1_SHADER_CACHE_COMPILE < 2
#undef VGL_KH1_SHADER_CACHE_COMPILE /* (the fork's first form, without the binary out: not used) */
#endif
#ifdef VGL_KH1_SHADER_CACHE_COMPILE
int kh1_vita_progasync = 1;
#else
int kh1_vita_progasync = 0;
#endif
/* #164 (config progfresh=F, a test switch, docs/shader-prewarm.md): at frame F the programs and fragment shaders built
 * so far are left behind (not deleted: their GL objects stay, so pointers kept elsewhere stay valid) and every fragment
 * source gets a comment naming F, so its cache hash is new: each program the game draws after F is a key never built
 * (a compile from the cache's view), as when the owner first reaches a room mid-fight.  0, the default, off. */
int kh1_vita_progfresh;
/* #526 (config tintgpu=, cmdbuf.c kh1_cmd_tint_key's keys): the script's tint filter as one draw over the 3D target.
 * The GS's steps of the packet D_003DB050 (screen.c) on the target's own pixel: its green to the three channels, as
 * func_001e15a0's loop leaves the stored picture; MODULATE by the sprite's colour; (Cs - Cd) x As >> 7 + Cd, floored
 * and clamped; the alpha written as every draw's (min(As, 0x80) on the 0x80 scale).  grey_cg is the grey picture alone,
 * from the 3D target into the Z area's (cmdbuf.c tint_prim) */
#define TINT_TFX 5
#define TINT_GREY_TFX 6
extern int kh1_cmd_tintgpu;
extern volatile int kh1_cmd_tint_ready;
extern int kh1_cmd_tint_key(int grey, KH1PipeKey *k);
static const char tint_cg[] =
    "// kh1-decomp fragment shader: the script's tint filter (vitagl.c)\n"
    "__nativecolor void main(\n"
    "    float4 col : COLOR0,\n"
    "    __regformat unsigned char4 dst : FRAGCOLOR,\n"
    "    out __regformat unsigned char4 ocolor : COLOR)\n{\n"
    "    float4 c = floor(col * 255.0 + 0.5);\n"
    "    float4 d = dst;\n"
    "    float4 r;\n"
    "    r.xyz = min(floor(d.yyy * c.xyz * 0.0078125), 255.0);\n"
    "    r.xyz = clamp(floor((r.xyz - d.xyz) * c.www * 0.0078125) + d.xyz, 0.0, 255.0);\n"
    "    r.w = min(floor(c.w * 1.9921875 + 0.5), 255.0);\n"
    "    ocolor = r;\n"
    "}\n";
static const char grey_cg[] =
    "// kh1-decomp fragment shader: the tint filter's grey picture (vitagl.c)\n"
    "void main(\n"
    "    float4 tc : TEXCOORD0,\n"
    "    uniform sampler2D tex,\n"
    "    out float4 ocolor : COLOR)\n{\n"
    "    float2 c = tc.xy;\n"
    "    float4 t = tex2D(tex, c);\n"
    "    ocolor = float4(t.yyy, 1.0);\n"
    "}\n";
/* a fragment shader's source as vitaGL compiles it (Cg, adapted); 0 on overflow */
static int frag_text(const KH1ShaderKey *sk, char *out, u32 cap) {
    u32 n;
    if (sk->tfx == TINT_TFX || sk->tfx == TINT_GREY_TFX) {
        if (!kh1_vgl_fragment_source(sk->tfx == TINT_TFX ? tint_cg : grey_cg, out, cap))
            return 0;
    } else if (!kh1_shader_frag_cg(sk, shader_text, sizeof shader_text) || !kh1_vgl_fragment_source(shader_text, out, cap))
        return 0;
    if (!pf_salt)
        return 1;
    n = (u32)strlen(out);
    return snprintf(out + n, cap - n, "\n// progfresh %u\n", pf_salt) < (int)(cap - n);
}
u32 kh1_vita_progasync_done, kh1_vita_progasync_fail, kh1_vita_progasync_ms, kh1_vita_progasync_max, kh1_vita_progasync_wait;
/* 2026-12-29 (#564, docs/shader-prewarm.md "A picture that is read back"): 1 while a GS store waits for the frame it reads
 * (main.c gs_store: the field menu's background, the fade's frame).  A draw left out of that frame until its shader is there
 * would be missing from the copy for as long as the game shows it, so the frame's programs are built before their draws */
volatile int kh1_vita_prog_now;
u32 kh1_vita_prog_now_n; /* the fragment shaders built so */
#define PA_NOW_MS 10000  /* the longest wait for the worker's own compile of one of them */
#define PA_SLOTS 16
enum { PA_FREE, PA_QUEUED, PA_BUSY, PA_DONE, PA_FAILED };
static struct {
    KH1ShaderKey key;
    volatile u32 state;
    u32 frame;
    void *bin; /* the shader in the cache file's layout, for glShaderBinary (vglFree'd by the GPU thread) */
    GLsizei bin_len;
    char text[KH1_SHADER_TEXT + 512];
} pa_slot[PA_SLOTS];
static SceUID pa_sema = -1;
#ifdef VGL_KH1_SHADER_CACHE_COMPILE
static int pa_worker(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    for (;;) {
        u32 i;
        if (sceKernelWaitSema(pa_sema, 1, 0) < 0)
            return 0;
        for (i = 0; i < PA_SLOTS; i++)
            if (pa_slot[i].state == PA_QUEUED) {
                SceUInt64 t0 = sceKernelGetProcessTimeWide();
                int r;
                u32 ms;
                pa_slot[i].state = PA_BUSY;
                __sync_synchronize();
                r = vglCompileShaderCacheKH1(GL_CG_FRAGMENT_SHADER_EXT, pa_slot[i].text, -1, &pa_slot[i].bin,
                                             &pa_slot[i].bin_len);
                ms = (u32)((sceKernelGetProcessTimeWide() - t0) / 1000);
                kh1_vita_progasync_ms += ms;
                if (ms > kh1_vita_progasync_max)
                    kh1_vita_progasync_max = ms;
                if (r == 1)
                    kh1_vita_progasync_done++;
                else
                    kh1_vita_progasync_fail++;
                if (kh1_vita_shaderlog)
                    kh1_vita_log("kh1-vgl: progasync: a fragment shader %s in %u ms off the GPU thread (asked at frame %u)\n",
                                 r == 1 ? "into the cache" : "failed", ms, pa_slot[i].frame);
                __sync_synchronize();
                pa_slot[i].state = r == 1 ? PA_DONE : PA_FAILED;
            }
    }
}
#endif
static void pa_start(void) {
#ifdef VGL_KH1_SHADER_CACHE_COMPILE
    SceUID th;
    if (!kh1_vita_progasync)
        return;
    pa_sema = sceKernelCreateSema("kh1_progasync", 0, 0, PA_SLOTS, 0);
    if (pa_sema < 0) {
        kh1_vita_progasync = 0;
        return;
    }
    /* below the game, GPU and sound threads, on any of the three user cores (0.9.1641: left on the creating GPU
     * thread's core, a compile took 0.5-1.2 s mid-fight; the game's core is ~40% idle there): the compile uses their
     * idle time.  A big stack: the compiler's own frames run on it (1 MiB, half the GPU thread's, which compiled them
     * before) */
    th = sceKernelCreateThread("kh1_progasync", pa_worker, 0x10000100 + 20, 0x100000, 0, SCE_KERNEL_CPU_MASK_USER_ALL, 0);
    if (th < 0 || sceKernelStartThread(th, 0, 0) < 0) {
        sceKernelDeleteSema(pa_sema);
        pa_sema = -1;
        kh1_vita_progasync = 0;
    }
#endif
    kh1_vita_log("kh1-vgl: progasync=%d: fragment shaders new after the start compiled %s\n", kh1_vita_progasync,
                 kh1_vita_progasync ? "on a thread of their own (their draws skipped until ready)"
                                    : "on the GPU thread at their first draw");
}
/* on the GPU thread, a fragment shader this run has not built: 1 when the GPU thread may build it now (no worker, or
 * the worker put it in the cache, or failed: then built here as before; or the frame is read back, kh1_vita_prog_now), 0
 * when its draws wait (handed to the worker or still being compiled) */
static int pa_ready(const KH1ShaderKey *sk, void **bin, GLsizei *bin_len) {
    u32 i, free = PA_SLOTS, ms;
    *bin = 0;
    *bin_len = 0;
    if (!kh1_vita_progasync || pa_sema < 0 || !ready)
        return 1;
    for (i = 0; i < PA_SLOTS; i++) {
        if (pa_slot[i].state == PA_FREE) {
            if (free == PA_SLOTS)
                free = i;
            continue;
        }
        if (memcmp(&pa_slot[i].key, sk, sizeof *sk))
            continue;
        if (kh1_vita_prog_now && (pa_slot[i].state == PA_QUEUED || pa_slot[i].state == PA_BUSY)) {
            for (ms = 0; ms < PA_NOW_MS && (pa_slot[i].state == PA_QUEUED || pa_slot[i].state == PA_BUSY); ms++)
                sceKernelDelayThread(1000); /* (the worker has it already: a second compile here would only wait for its lock) */
            kh1_vita_prog_now_n++;
        }
        if (pa_slot[i].state == PA_DONE || pa_slot[i].state == PA_FAILED) {
            __sync_synchronize();
            *bin = pa_slot[i].bin;
            *bin_len = pa_slot[i].bin_len;
            pa_slot[i].bin = 0;
            pa_slot[i].state = PA_FREE;
            return 1;
        }
        kh1_vita_progasync_wait++;
        return 0;
    }
    if (kh1_vita_prog_now) {
        kh1_vita_prog_now_n++;
        return 1;
    }
    if (free == PA_SLOTS) { /* every slot busy: wait for one */
        kh1_vita_progasync_wait++;
        return 0;
    }
    if (!frag_text(sk, pa_slot[free].text, sizeof pa_slot[free].text))
        return 1; /* (built here, where the failure is logged) */
    pa_slot[free].key = *sk;
    pa_slot[free].frame = frames;
    __sync_synchronize();
    pa_slot[free].state = PA_QUEUED;
    sceKernelSignalSema(pa_sema, 1);
    kh1_vita_progasync_wait++;
    return 0;
}
static Program *program_key(const KH1ShaderKey *key, u32 vi);
static Program *program_of(const KH1PipeKey *key, u32 vi, u32 fast) {
    KH1ShaderKey sk = key->shader;
    sk.fast = (u8)fast;
    if (kh1_vita_fxcheap && vi < KH1_VERT_NAT && key->blend && !sk.fetch && !sk.setup) { /* (fxcheap, above) */
        if (kh1_vita_fxcheap & 1) sk.discard = sk.atst = 0;
        if (kh1_vita_fxcheap & 2) sk.fog = 0;
        if (kh1_vita_fxcheap & 4) sk.texa = 0;
        if (kh1_vita_fxcheap & 8) sk.su = sk.sv = KH1_SHADER_NONE;
        sk.fast = 2;
    }
    gp_nonote = 0;
    if (kh1_vita_gpuprobe && kh1_vita_gp_cls == KH1_GP_NODISCARD && vi >= KH1_VERT_NAT && !key->blend &&
        sk.fetch != 1 && sk.discard) { /* (natra-8 gpuprobe, above: not noted in progkeys.bin) */
        sk.discard = sk.atst = 0;
        gp_nonote = 1;
    }
    sk.fast = sk.tfx >= TINT_TFX ? 0 : (u8)kh1_shader_fast(&sk); /* the keys the fast form does not take: the exact program, once
                                                                  * (#526: tint_warm's) */
    return program_key(&sk, vi);
}
/* the program of a fragment shader's key (its fast form chosen) and a vertex variant: found, or built and noted */
static Program *program_key(const KH1ShaderKey *key, u32 vi) {
    u32 i, j;
    GLuint fs = 0;
    Program *p;
    KH1VtxAttr attrs[KH1_VTX_ATTRS];
    GLint ok;
    void *bin = 0; /* #164: the worker's compile, when it made one */
    GLsizei bin_len = 0;
    KH1ShaderKey sk = *key;
    if (vi >= KH1_VERT_VARIANTS || !vertex_shader[vi])
        return 0;
    for (i = prog_floor; i < program_count; i++)
        if (programs[i].variant == vi &&
            !memcmp(&programs[i].key, &sk, sizeof sk))
            return programs[i].id ? &programs[i] : 0;
    if (program_count == PROGRAMS)
        return 0;
    for (i = frag_floor; i < fragment_count; i++)
        if (!memcmp(&fragment_shader[i].key, &sk, sizeof sk))
            break;
    if (i == fragment_count && !pa_ready(&sk, &bin, &bin_len))
        return 0; /* #164: compiled on the worker; this draw skipped (no program slot taken) */
    p = &programs[program_count++];
    memset(p, 0, sizeof *p);
    p->key = sk;
    p->variant = vi;
    p->fast = sk.fast;
    if (kh1_vita_fxcheap && vi < KH1_VERT_NAT) kh1_vita_fxcheap_progs++;
    for (i = frag_floor; i < fragment_count; i++)
        if (!memcmp(&fragment_shader[i].key, &sk,
                    sizeof sk)) {
            fs = fragment_shader[i].shader;
            break;
        }
    if (i == fragment_count) {
        if (fragment_count == 256) {
            pa_free_bin(bin);
            return 0;
        }
        if (bin) /* #164: compiled by the worker: no compile, no file read here */
            fs = binary_shader(GL_CG_FRAGMENT_SHADER_EXT, bin, bin_len);
        else if (!frag_text(&sk, adapted_text, sizeof adapted_text)) {
            kh1_vita_log("kh1-vgl: fragment adapter overflow\n");
            return 0;
        } else
            fs = compile_shader(GL_CG_FRAGMENT_SHADER_EXT, adapted_text);
        fragment_shader[i].key = sk;
        fragment_shader[i].shader = fs;
        fragment_count++;
    }
    if (!fs)
        return 0;
    p->id = glCreateProgram();
    glAttachShader(p->id, vertex_shader[vi]);
    glAttachShader(p->id, fs);
    j = kh1_vertex_attrs(vi, attrs);
    for (i = 0; i < j; i++)
        glBindAttribLocation(p->id, i, attrs[i].name);
    glLinkProgram(p->id);
    glGetProgramiv(p->id, GL_LINK_STATUS, &ok);
    if (!ok) {
        char error[512];
        glGetProgramInfoLog(p->id, sizeof error, 0, error);
        kh1_vita_log("kh1-vgl: link failed: %s\n", error);
        glDeleteProgram(p->id);
        p->id = 0;
        return 0;
    }
    {
        const char *names[] = { "u_a", "u_b", "u_r", "u_c" };
        for (i = 0; i < 4; i++)
            p->u[i] = glGetUniformLocation(p->id, names[i]);
    }
    p->xf = glGetUniformLocation(p->id, "u_xf");
    p->fxf = glGetUniformLocation(p->id, "u_fxf");
    p->view = glGetUniformLocation(p->id, "u_gltex");
    p->sampler = glGetUniformLocation(p->id, "tex");
    pk_note(&sk, vi);
    if (ready)
        kh1_vita_prog_made++;
    return p;
}
/* #526: the tint filter's two programs, built before the first frame whatever progkeys.bin holds (and not noted there: an
 * older build reads the file too): host/ovr/screentint.c takes the GPU's way only when they are there, so no picture goes
 * without the filter while a thread compiles them */
static void tint_warm(void) {
    KH1PipeKey k;
    KH1VertKey vk;
    int i, ok = 1;
    if (!kh1_cmd_tintgpu)
        return;
    gp_nonote = 1;
    for (i = 0; i < 2 && ok; i++) {
        ok = kh1_cmd_tint_key(i, &k);
        k.shader.fast = 0;
        kh1_vertkey_of(&k, &vk);
        ok = ok && program_key(&k.shader, kh1_vertkey_index(&vk)) != 0;
    }
    gp_nonote = 0;
    kh1_cmd_tint_ready = ok;
    kh1_vita_log("kh1-vgl: tintgpu=1: the tint filter's programs %s\n",
                 ok ? "built" : "failed: the filter by the CPU, as before");
}
/* #152: the programs of the last runs (progkeys.bin) built before the game's first frame; a key that no longer builds
 * is left out of the list written next */
static void pk_warm(void) {
    static u8 buf[KH1_PROGKEYS_HEADER + PROGRAMS * PK_REC];
    SceUInt64 t0 = sceKernelGetProcessTimeWide();
    SceUID f;
    int n = -1, len, i;
    u32 had = fragment_count;
    if (!kh1_vita_progwarm)
        return;
    f = sceIoOpen(PK_PATH, SCE_O_RDONLY, 0);
    if (f >= 0) {
        len = sceIoRead(f, buf, sizeof buf);
        sceIoClose(f);
        if (len > 0)
            n = kh1_progkeys_read(buf, (u32)len, sizeof(KH1ShaderKey), KH1_VERT_VARIANTS, buf, PROGRAMS);
    }
    for (i = 0; i < n; i++) {
        KH1ShaderKey sk;
        const u8 *r = kh1_progkeys_at(buf, (u32)i, sizeof sk);
        memcpy(&sk, r, sizeof sk);
        if (program_key(&sk, r[sizeof sk]))
            kh1_vita_progwarm_n++;
        else
            kh1_vita_progwarm_fail++;
    }
    kh1_vita_progwarm_ms = (u32)((sceKernelGetProcessTimeWide() - t0) / 1000);
    kh1_vita_log("kh1-vgl: progwarm=1: %s; %u programs built before the first frame (%u fragment shaders) in %u ms, "
                 "%u that did not build left out\n",
                 f < 0 ? "no " PK_PATH " yet" : n < 0 ? PK_PATH " not this build's (ignored)" : "read " PK_PATH,
                 kh1_vita_progwarm_n, fragment_count - had, kh1_vita_progwarm_ms, kh1_vita_progwarm_fail);
    pk_dirty = kh1_vita_progwarm_fail > 0 || n < 0;
    pk_sema = sceKernelCreateSema("kh1_progkeys", 0, 0, 1, 0);
    if (pk_sema >= 0) {
        SceUID th = sceKernelCreateThread("kh1_progkeys", pk_saver, 0x10000100 + 16, 0x4000, 0, 0, 0);
        if (th < 0 || sceKernelStartThread(th, 0, 0) < 0) {
            sceKernelDeleteSema(pk_sema);
            pk_sema = -1;
        }
    }
}
static GLenum factor(u32 f) {
    const GLenum values[] = { GL_ZERO,      GL_ONE,
                              GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA,
                              GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA };
    return f < 6 ? values[f] : GL_ONE;
}
static void pipeline(const KH1PipeKey *p, int depth) {
    if (p->blend) {
        glEnable(GL_BLEND);
        glBlendEquationSeparate(p->eq == KH1_BEQ_SUBTRACT ? GL_FUNC_SUBTRACT
                                : p->eq == KH1_BEQ_REVERSE_SUBTRACT
                                    ? GL_FUNC_REVERSE_SUBTRACT
                                    : GL_FUNC_ADD,
                                GL_FUNC_ADD);
        glBlendFuncSeparate(factor(p->fs), factor(p->fd), GL_ONE, GL_ZERO);
    } else
        glDisable(GL_BLEND);
    glColorMask(p->mask & 1, p->mask & 2, p->mask & 4, p->mask & 8);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(!depth || p->ztest == KH1_ZTST_ALWAYS ? GL_ALWAYS
                : p->ztest == KH1_ZTST_GEQUAL         ? GL_GEQUAL
                : p->ztest == KH1_ZTST_GREATER        ? GL_GREATER
                                                      : GL_NEVER);
    glDepthMask(depth && p->zwrite);
}
static void stencil(u32 mode) {
    if (mode == 1) {
        glEnable(GL_STENCIL_TEST);
        glStencilFunc(GL_EQUAL, 1, 255);
        glStencilMask(0);
        glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    } else if (mode == 2 || mode == 3) {
        glEnable(GL_STENCIL_TEST);
        glStencilFunc(GL_ALWAYS, mode == 2 ? 1 : 0, 255);
        glStencilMask(255);
        glStencilOp(GL_KEEP, GL_REPLACE, GL_REPLACE);
    } else
        glDisable(GL_STENCIL_TEST);
}
int kh1_vita_attrfast = 0; /* 0.0.46 (config.txt attrfast=1): only the pointers on an offset change; 0.0.47: off by default
                            * until a run on the Vita without it shows whether the 0.0.46 run's freeze was its */
u32 kh1_vita_attr_fast;
static void attributes(u32 vi, u32 offset, GLuint vbo) {
    KH1VtxAttr a[KH1_VTX_ATTRS];
    u32 i, n, stride = kh1_vertex_stride(vi);
    if (kh1_vita_attrcache) {
        if (vi == st_avi && offset == st_aoff && vbo == st_avbo) {
            kh1_vita_attr_kept++;
            return;
        }
        if (vi == st_avi && vbo == st_avbo && kh1_vita_attrfast) {
            /* 0.0.46: only the offset moved (a cached run's entry elsewhere in natvb's memory): the same arrays stay
             * enabled, so only their pointers are set (the 0.0.45 log: ~12,800 sets a Destiny Islands window, each with
             * 11 enables / disables before) */
            st_aoff = offset;
            kh1_vita_attr_set++, PC(PC_ATTR_SET);
            kh1_vita_attr_fast++;
            n = kh1_vertex_attrs(vi, a);
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            for (i = 0; i < n; i++)
                glVertexAttribPointer(i, a[i].count, a[i].format == KH1_VFMT_F32 ? GL_FLOAT : GL_UNSIGNED_BYTE,
                                      a[i].format == KH1_VFMT_U8N, stride, (const void *)(offset + a[i].offset));
            return;
        }
        st_avi = vi;
        st_aoff = offset;
        st_avbo = vbo;
        kh1_vita_attr_set++, PC(PC_ATTR_SET);
    }
    n = kh1_vertex_attrs(vi, a);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    for (i = 0; i < KH1_VTX_ATTRS; i++) {
        if (i < n) {
            glEnableVertexAttribArray(i);
            glVertexAttribPointer(
                i, a[i].count,
                a[i].format == KH1_VFMT_F32 ? GL_FLOAT : GL_UNSIGNED_BYTE,
                a[i].format == KH1_VFMT_U8N, stride,
                (const void *)(offset + a[i].offset));
        } else
            glDisableVertexAttribArray(i);
    }
}
/* 0.0.32: a target sampled while it is drawn (an effect reading the picture behind it: the Dive's door) is copied whole
 * each time (snapshot_of: a wait for its scene, then its rows by the CPU from uncached GPU memory); the copy is kept for
 * the next sample when nothing drew, cleared, uploaded or blitted into that target since (the same pixels: exact).
 * snapreuse=0 copies every time.  The 0.0.31 Vita log had the door's frames at ~820 ms a window in the texture op */
int kh1_vita_snapreuse = 1;
volatile u32 kh1_vita_snap_n, kh1_vita_snap_kept, kh1_vita_snap_us;
/* 0.0.33 (snapgpu=1, the default): no copy at all.  The scene drawing into the target is ended (glFlush: its tiles are
 * stored) and the draws after it (a new scene on the same target, which GXM loads) sample the target itself: the Vita's
 * GPU writes a target's memory only when a scene's tiles are stored, so what they read is the target as the ended scene
 * left it, the copy's pixels, with no wait for the GPU and no CPU copy.  The 0.0.32 log: the door and the Shadow's
 * entrance at 33-41 snapshots a window, none kept (the effect draws between them), ~30 ms each.  snapgpu=0 copies
 * (snapshot_of, with snapreuse).
 * 0.0.35 (snapgpu=2, the default): the same scene break, then the target copied into the snapshot texture by the GPU
 * (vitaGL's glBlitNamedFramebuffer: a scene of one draw, no CPU wait or copy) and the effect samples the copy.  With 1 the
 * effect's draws sample the target their own scene writes: the GPU stores each tile as it finishes, so a draw that
 * reads pixels another tile holds (a shifted or scaled picture, filtering at a tile's edge) can read them already
 * redrawn.  The 0.0.34 log's scene breaks came in bursts of 7-60 a window at the camera cuts and the Shadow's
 * entrance, where thin black lines flashed.  snapreuse keeps the copy as for 0 */
int kh1_vita_snapgpu = 2;
volatile u32 kh1_vita_snap_gpu;
/* 2026-12-06 (config snapsize=, default 1; docs/target-snapshots.md): a snapshot for each source size.  With one
 * snapshot, an effect that samples two targets of different sizes while they are drawn (world 5's Sonic Blade on Sora,
 * ~2 sizes a picture by the counts; most likely the 3D target and the off-screen one) made the snapshot again at every turn: target_make's glFinish (a
 * wait for every scene in flight), a new texture, framebuffer, GXM render target and depth buffer, and the new
 * texture's ~1 MiB cleared in uncached memory.  0.0.257's slow windows: 23-32 of them a window (the "uploads into
 * targets" GPU waits), ~1.8 s of the GPU thread's texture op, 16-27 pictures against 50-59 with as many snapshots of
 * one size.  Now up to SNAP_N snapshots are kept, one per size, the least recently used made again when a fifth size
 * comes; each keeps its own snapreuse state.  The copy and what is sampled are the same pixels either way.
 * snapsize=0 has the one snapshot, as before */
int kh1_vita_snapsize = 1;
volatile u32 kh1_vita_snap_made;
static u32 snap_tick;
static void snap_pick(const Target *source) {
    u32 i, n = kh1_vita_snapsize ? SNAP_N : 1;
    struct SnapEnt *e = 0;
    for (i = 0; i < n && !e; i++)
        if (snaps[i].t.mem && snaps[i].t.w == source->w && snaps[i].t.h == source->h)
            e = &snaps[i];
    for (i = 0; i < n && !e; i++)
        if (!snaps[i].t.mem)
            e = &snaps[i];
    if (!e)
        for (e = &snaps[0], i = 1; i < n; i++)
            if (snaps[i].last < e->last)
                e = &snaps[i];
    if (!(e->t.mem && e->t.w == source->w && e->t.h == source->h)) {
        e->src = 0;
        if (e->t.mem)
            kh1_vita_snap_made++;
    }
    e->last = ++snap_tick;
    snap_cur = e;
}
static int snap_same(const Target *source) {
    const struct SnapEnt *e = snap_cur;
    return kh1_vita_snapreuse && e->src == source && e->mem == source->mem && e->wver == source->wver &&
           e->ndraw == source->ndraw && e->w == source->w && e->h == source->h;
}
static void snap_note(const Target *source) {
    struct SnapEnt *e = snap_cur;
    e->src = source;
    e->mem = source->mem;
    e->wver = source->wver;
    e->ndraw = source->ndraw;
    e->w = source->w;
    e->h = source->h;
}
static int snapshot_of(Target *source) {
    u32 y;
    SceUInt64 t0;
    snap_pick(source);
    if (snap_same(source)) {
        kh1_vita_snap_kept++;
        return 1;
    }
    t0 = sceKernelGetProcessTimeWide();
    snap_cur->src = 0;
    wait_scene(source->used > snapshot.used ? source->used : snapshot.used, 2);
    if (!target_make(&snapshot, source->rt, source->w, source->h))
        return 0;
    snapshot.sc = source->sc;
    for (y = 0; y < source->h; y++)
        memcpy(snapshot.mem + y * snapshot.stride * 4,
               source->mem + y * source->stride * 4, source->w * 4);
    snap_note(source);
    kh1_vita_snap_n++;
    kh1_vita_snap_us += (u32)(sceKernelGetProcessTimeWide() - t0);
    return 1;
}
/* snapgpu=2: the copy by the GPU, in its queue's order (after the scenes that drew the target, before those that sample
 * it); its scene's draw re-sets nothing the port's own draws rely on (vitaGL re-sets programs and textures each draw) */
static int snapshot_gpu(Target *source) {
    snap_pick(source);
    if (snap_same(source)) {
        kh1_vita_snap_kept++;
        return 1;
    }
    snap_cur->src = 0;
    if (!target_make(&snapshot, source->rt, source->w, source->h))
        return 0;
    snapshot.sc = source->sc;
    glBlitNamedFramebuffer(source->fbo, snapshot.fbo, 0, 0, (GLint)source->w, (GLint)source->h, 0, 0, (GLint)source->w,
                           (GLint)source->h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    snapshot.wver++;
    snap_note(source);
    kh1_vita_snap_gpu++;
    return 1;
}
static void shot(void) {
    static u32 taken;
    u32 i, y, x;
    if (!kh1_vita_shot_first || taken >= kh1_vita_shot_count ||
        frames < kh1_vita_shot_first + taken * kh1_vita_shot_step)
        return;
    taken++;
    finish_at(2);
    for (i = 0; i < KH1_CMD_TARGETS; i++)
        if (tgt[i].drawn &&
            (tgt[i].rt == KH1_RT_DISPLAY || tgt[i].rt == KH1_RT_MAIN)) {
            char path[128], header[64];
            u8 *row = malloc(tgt[i].w * 3);
            SceUID fd;
            snprintf(path, sizeof path, "ux0:data/kh1/vgl-shot-%u-%u.ppm",
                     frames, tgt[i].rt);
            fd = sceIoOpen(path, 0x602, 0666);
            if (fd >= 0 && row) {
                int n = snprintf(header, sizeof header, "P6\n%u %u\n255\n",
                                 tgt[i].w, tgt[i].h);
                sceIoWrite(fd, header, n);
                for (y = 0; y < tgt[i].h; y++) {
                    for (x = 0; x < tgt[i].w; x++)
                        memcpy(row + x * 3,
                               tgt[i].mem + (y * tgt[i].stride + x) * 4, 3);
                    sceIoWrite(fd, row, tgt[i].w * 3);
                }
            }
            if (fd >= 0)
                sceIoClose(fd);
            free(row);
        }
}
/* 0.0.23 (rbcache=1, the default): CLUT readbacks from a target read its
 * 16 x 16 entries a row at a time, and are left out when the same target was
 * read last and nothing wrote it since (pal_rb still holds its entries).
 * rbcache=0: each entry read on its own, every time */
int kh1_vita_rbcache = 1;
volatile u32 kh1_vita_rb_read, kh1_vita_rb_kept;
/* #257: what each palette buffer of the ring holds (target, its write version and size, the CLUT's CBP and the
 * target's key): with rbjoin a readback whose entries a ring buffer still holds takes that buffer again, so the two
 * CLUTs Disney Castle reads in turn from the display (CBP 0x0000 and 0x0002) are each read once, as the one CLUT was
 * before #257 told them apart; rbjoin=0 has one buffer and looks at it alone */
static struct {
    const Target *src;
    u32 ver, w, h, cbp, key;
} rb_tag[RB_RING];
/* #257 (docs/disney-castle-gpu.md): a CLUT readback reads its entries where the GS reads them, at its CBP, not at the
 * target's origin.  A 16 x 16 CT32 CLUT (TEX0's CBP, the CLUT's own BW 1) is four 8 x 8 blocks, CBP + 0 .. 3 in
 * host/null/gsmem.c's kh1_gsmem_addr (blk32: + 1 to the right, + 2 below), and a block number is not a pixel offset
 * in the target: block CBP + i lies in the target's page (CBP + i - FBP * 32) / 32 (FBW pages a row of 64 x 32
 * pixels) at that page's block (CBP + i) % 32 (the CT32 page layout, inv_x / inv_y), as pend_write places the same
 * block's upload.  So Disney Castle's CBP 0x0002 in the display (FBP 0) reads blocks 2 .. 5: CLUT rows 0-7 from
 * pixels (0..15, 8..15), rows 8-15 from (16..31, 0..7); CBP 0x0000 reads (0..15, 0..15).  ox / oy: each block's
 * top-left target pixel; returns the blocks (bit i) that lie inside the target */
static u32 rb_blocks(const Target *s, u32 key, u32 cbp, u32 *ox, u32 *oy);
/* 2026-11-23 (config rbstale=, default 1; docs/gs-clut-readback.md): a CLUT read back the same RBST_STABLE times in a
 * row is taken from its palette buffer without waiting for the scene that last drew its target.  In Traverse Town's
 * Second District that wait (one a picture, the GPU a picture behind) was 262-622 ms of the GPU thread a window.  Each
 * such take is checked later with no wait: once the GPU is past the scene the read would have waited for, the four
 * blocks are read and hashed; a different hash (the CLUT changed, or a later scene drew over those pixels since) makes
 * the next readback wait and read, and so is every RBST_FORCE-th take: a read whose entries differ ends the streak.
 * 0: every readback waits and reads (as before) */
int kh1_vita_rbstale = 1;
volatile u32 kh1_vita_rbst_taken, kh1_vita_rbst_checked, kh1_vita_rbst_bad, kh1_vita_rbst_forced;
/* 2026-11-24 (config rbdisp=, default 0; docs/gs-clut-readback.md): a CLUT in the display target read with no wait for
 * the scene that last drew it, from what its memory holds then (the picture before's, or part of it).  In the Guard
 * Armor fight the two CLUTs at CBP 0x0000 / 0x0002 of the display target are its top-left pixels, a new picture's every
 * time; rbstale cannot keep them and each read waited for the GPU's picture before (300-990 ms a window).  Only the
 * wait for the ring's next palette buffer is kept */
int kh1_vita_rbdisp = 0;
volatile u32 kh1_vita_rbdisp_n;
#define RBST_N 16
#define RBST_STABLE 4
#define RBST_FORCE 8
static struct {
    const Target *src;
    u32 cbp, key, w, h, hash, stable, buf, takes, vscene, vpend;
} rbst[RBST_N];
static u32 rb_hash256(const u32 *e) {
    u32 h = 2166136261u, i;
    for (i = 0; i < 256; i++)
        h = (h ^ e[i]) * 16777619u;
    return h;
}
/* the 256 entries of the CLUT at cbp in s, as the readback reads them (rbcache's row copy, without NEON) */
static void rb_entries(const Target *s, u32 key, u32 cbp, u32 *out) {
    u32 bx[4], by[4], bin = rb_blocks(s, key, cbp, bx, by), blk[256], i, y, e;
    for (i = 0; i < 4; i++) {
        u32 *d = blk + (i >> 1) * 128 + (i & 1) * 8;
        for (y = 0; y < 8; y++) {
            if (bin >> i & 1)
                memcpy(d + y * 16, (const u32 *)s->mem + (by[i] + y) * s->stride + bx[i], 32);
            else
                memset(d + y * 16, 0, 32);
        }
    }
    for (e = 0; e < 256; e++) {
        u32 p = (e & 0xe7) | (e & 8) << 1 | (e & 16) >> 1, g = blk[p];
        out[e] = (g & 0xffffff) | kh1_blend_load_alpha(g >> 24) << 24;
    }
}
static int rbst_of(const Target *s, u32 cbp, u32 key, int add) {
    int i, fr = -1;
    for (i = 0; i < RBST_N; i++) {
        if (rbst[i].src == s && rbst[i].cbp == cbp && rbst[i].key == key && rbst[i].w == s->w && rbst[i].h == s->h)
            return i;
        if (fr < 0 && !rbst[i].src)
            fr = i;
    }
    if (!add)
        return -1;
    if (fr < 0)
        fr = (int)(cbp ^ key) & (RBST_N - 1);
    memset(&rbst[fr], 0, sizeof rbst[fr]);
    rbst[fr].src = s;
    rbst[fr].cbp = cbp;
    rbst[fr].key = key;
    rbst[fr].w = s->w;
    rbst[fr].h = s->h;
    rbst[fr].buf = RB_RING;
    return fr;
}
/* the takes' checks whose scene the GPU is past (no wait) */
static void rbst_poll(void) {
    u32 i, ent[256];
    for (i = 0; i < RBST_N; i++) {
        const Target *s = rbst[i].src;
        if (!s || !rbst[i].vpend || !scene_done(rbst[i].vscene))
            continue;
        rbst[i].vpend = 0;
        if (!s->mem || s->w != rbst[i].w || s->h != rbst[i].h) {
            rbst[i].stable = 0;
            continue;
        }
        rb_entries(s, rbst[i].key, rbst[i].cbp, ent);
        kh1_vita_rbst_checked++;
        if (rb_hash256(ent) != rbst[i].hash) { /* (the next readback waits and reads: it decides the streak) */
            rbst[i].takes = RBST_FORCE - 1;
            kh1_vita_rbst_bad++;
        }
    }
}
static u32 rb_blocks(const Target *s, u32 key, u32 cbp, u32 *ox, u32 *oy) {
    u32 fbp = key >> 8 & 0xFFF, fbw = key >> 20 & 63, i, in = 0;
    pend_tables();
    for (i = 0; i < 4; i++) {
        u32 rel = (cbp + i - fbp * 32) & 0x3FFF, pg = rel >> 5, a = (rel & 31) * 64;
        ox[i] = oy[i] = 0;
        if (!fbw || pg >= 512)
            continue;
        ox[i] = pg % fbw * 64 + inv_x[a];
        oy[i] = pg / fbw * 32 + inv_y[a];
        if (ox[i] + 8 <= s->w && oy[i] + 8 <= s->h)
            in |= 1u << i;
    }
    return in;
}
/* 2026-11-30 (config rbgpu=, default 1; 0 off, the path before; 2 on with its check; docs/gs-clut-readback.md
 * "rbgpu"): a CLUT read back from the display target is drawn by the GPU into a palette buffer of its own, not waited
 * for and read by the CPU.  In the Guard Armor fight the two CLUTs at CBP 0x0000 / 0x0002 of the display target are its
 * top-left pixels, a new picture's every time (rbstale cannot keep them), and each read waited for the scene that last
 * drew the display, the picture before (0.0.236: ~98 ms a window in 19 waits).  rbdisp=1 read them with no wait and
 * showed texture faults; here the entries are the ones the wait would have read: the GPU draws them after that scene in
 * its own order.
 * At a scene's begin (before its target is bound, so no scene is broken) each readback in the scene from the display
 * target is looked at: when the display is not the scene's own target, has no uploads pending, and nothing in the
 * scene before the readback blits or uploads into it, its four 8 x 8 blocks are drawn into a 16 x 17 target (256
 * texels from its first 64-byte boundary the palette, entry e at texel off + e, stride 16; 0.0.237: a 16 x 16 one at
 * its own start was never 64-byte aligned, so nothing was drawn) as 64 quads of 4 x 1 texels sampled at texel centres, alpha times
 * 128 / 255 (kh1_blend_load_alpha's rounding: (a * 128 + 127) / 255 is a * 128 / 255 to the nearest, never a half).
 * The readback then takes that buffer (rb_idx RB_RING + x) when the display's write version is still the one drawn.
 * A readback with no scene open is drawn there.  Anything else goes the way before */
int kh1_vita_rbgpu = 1;
volatile u32 kh1_vita_rbg_hoist, kh1_vita_rbg_now, kh1_vita_rbg_used, kh1_vita_rbg_off, kh1_vita_rbg_fail,
    kh1_vita_rbg_chk, kh1_vita_rbg_bad;
/* 2026-12-08 (config rbgall=, default 1; 0: the display alone, as before; docs/gs-clut-readback.md "Stealth Sneak"):
 * rbgpu for a readback from any target, not only the display.  In Deep Jungle's Stealth Sneak fight (tz12) the
 * chameleon's see-through parts (renderer B's P19, the screen-mapped texture) draw with renderer B's default texture
 * state (mdlgs func_0015f388: TEX0 0x3600 PSMT8 with its CLUT loaded from CBP 0x3700), and 0x3700 lies in the slot
 * target (FBP 0x1B0), which the GPU drew: one readback a picture waited for the slot's last scene, ~37 ms each in
 * 0.0.265 (14-19 pictures a second).  The GPU draws those entries the same way as the display's: its texels as they
 * are at the readback, in the GPU's own order, so the palette is the one the wait would have read.
 * Counts by target kind (KH1_RT_*; [KH1_RT_COUNT] anything else): the readbacks the GPU-drawn buffers took, and the
 * ones read by the CPU after the wait */
int kh1_vita_rbgall = 1;
volatile u32 kh1_vita_rbg_usedk[KH1_RT_COUNT + 1], kh1_vita_rb_readk[KH1_RT_COUNT + 1];
static u32 rb_kind(const Target *s) { return s->rt < KH1_RT_COUNT ? s->rt : KH1_RT_COUNT; }
/* #491 (config rbgjoin=, default 1; 0: a scene for each, as before; docs/native-rb.md "rbgjoin"): the HUD's two CLUTs
 * are drawn one after the other, each in a GPU scene of its own for 256 texels.  With 1 a target holds two palettes,
 * one after the other, and a CLUT made while the scene of the one before is still open goes into that scene, as the
 * target's second.  Still open: no scene numbered, ended or fenced since that draw.  So no draw has sampled the first
 * palette yet (a draw that does is in a scene of another target, which has its own number), and a flush, a wait or
 * another target's draw between the two gives the second a scene and a target of its own, as 0 does */
int kh1_vita_rbgjoin = 1;
volatile u32 kh1_vita_rbg_joined;
static u32 rbg_open = ~0u, rbg_fence; /* the target whose scene may be open with one palette; vitaGL's scene count then */
static Target rbg_t[RBG_T];
static struct {
    const Target *src;
    u32 ver, w, h, cbp, key, scene;
} rbg_tag[RBG_N];
static u32 rbg_next;
/* 256 texels a palette in memory order, and a row of slack for the 64-byte alignment: 16 x 17 for one; for two 32 x 17,
 * eight rows each, not 16 x 33 (a second tile, and its row 32 stayed black on Vita3K: entries 244-255 of the second) */
#define RBG_W (kh1_vita_rbgjoin ? 32u : 16u)
#define RBG_H 17
static float rbg_v[64 * 24];
static int rbg_find(const Target *s, u32 cbp, u32 key) {
    u32 x;
    for (x = 0; x < RBG_N; x++)
        if (rbg_tag[x].src == s && rbg_tag[x].ver == s->wver && rbg_tag[x].w == s->w && rbg_tag[x].h == s->h &&
            rbg_tag[x].cbp == cbp && rbg_tag[x].key == key)
            return (int)x;
    return -1;
}
static int rbg_ok(const Target *s, u32 cbp, u32 key) {
    u32 bx[4], by[4];
    return s->mem && s->texture && (s->rt == KH1_RT_DISPLAY || (kh1_vita_rbgall && s->rt < KH1_RT_COUNT)) && !s->pend &&
           rb_blocks(s, key, cbp, bx, by) == 15;
}
/* the CLUT at cbp in s drawn by the GPU into the next buffer; its index, or -1 (nothing drawn) */
static int rbg_make(Target *s, u32 cbp, u32 key) {
    static const u8 cx[6] = { 0, 2, 0, 2, 2, 0 }, cy[6] = { 1, 1, 3, 1, 3, 3 };
    static const float tint[4] = { 1.0f, 1.0f, 1.0f, 128.0f / 255.0f };
    static int said;
    int join = kh1_vita_rbgjoin && rbg_open < RBG_T && rbg_tag[rbg_open].src && rbg_tag[rbg_open].scene == scene_no &&
               (int)(scene_no - fenced_to) > 0 && vglGetSceneFence() == rbg_fence; /* #491 */
    u32 bx[4], by[4], ti = join ? rbg_open : rbg_next, x = join ? ti + RBG_T : ti, wd = RBG_W, y, h, q, k, off;
    f32 sw = 1.0f / s->w, sh = 1.0f / s->h;
    Target *p = &rbg_t[ti];
    rbg_open = ~0u;
    bl_look(s, "CLUT drawn by the GPU");
    rb_blocks(s, key, cbp, bx, by);
    /* 0.0.237: a texture's data is only 16-byte aligned in vitaGL (MEM_ALIGNMENT), a palette must be 64-byte aligned:
     * the target has a row to spare and the palette starts at its first 64-byte boundary, texel off (0, 4, 8 or 12) */
    if (!target_make(p, KH1_RT_COUNT, wd, RBG_H) || ((unsigned long)p->mem & 15) || p->stride != wd) {
        if (!said++)
            kh1_vita_log("kh1-vgl: rbgpu: no palette buffer (mem %p, stride %u)\n", p->mem, p->stride);
        kh1_vita_rbg_fail++;
        return -1;
    }
    off = (u32)((64 - ((unsigned long)p->mem & 63)) & 63) / 4;
    if (!join) /* (draws that bound either palette: normally long done; a join's were waited for at the first) */
        for (k = ti; k < RBG_N; k += RBG_T)
            if (rb_used_g[RB_RING + k] && !scene_done(rb_used_g[RB_RING + k]))
                wait_scene(rb_used_g[RB_RING + k], 2);
    glBindFramebuffer(GL_FRAMEBUFFER, p->fbo);
    if (!join && !vglBindSharedDepthBuffer(p->fbo, KH1_DS_NONE, wd, RBG_H)) { /* (the bind makes the next draw a new scene) */
        if (!said++)
            kh1_vita_log("kh1-vgl: rbgpu: no depth binding for the palette buffer\n");
        kh1_vita_rbg_fail++;
        return -1;
    }
    if (!join) {
        if (kh1_vita_dls && KH1_DLS_HAVE)
            vglSharedDepthLoadStoreKH1(KH1_DS_NONE, GL_FALSE, GL_FALSE);
        rbg_next = (ti + 1) % RBG_T;
        rbg_tag[ti + RBG_T].src = 0; /* (the second palette of the target's last use is not taken again) */
    }
    if (x >= RBG_T)
        off += 256;
    pal_rbs[RB_RING + x] = (u32 *)p->mem + off;
    glViewport(0, 0, wd, RBG_H);
    glBindTexture(GL_TEXTURE_2D, s->texture); /* (texel centres, nearest: the texels as they are) */
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    texp_forget(s->texture);
    for (y = 0; y < 16; y++)
        for (h = 0; h < 2; h++)
            for (q = 0; q < 2; q++) { /* entries y*16 + h*8 + q*4 .. + 3: block i's row r, texels q*4 .. + 3 */
                u32 i = (y & 1) | (y >> 3 & 1) << 1, r = h | (y >> 1 & 3) << 1, l = off + y * 16 + h * 8 + q * 4;
                f32 d[4], t[4], *v = rbg_v + ((y * 2 + h) * 2 + q) * 24;
                d[0] = (f32)(l & (wd - 1)); /* (off and l multiples of 4: a piece never crosses a row) */
                d[1] = (f32)(l / wd);
                d[2] = d[0] + 4.0f;
                d[3] = d[1] + 1.0f;
                t[0] = (f32)(bx[i] + q * 4);
                t[1] = (f32)(by[i] + r);
                t[2] = t[0] + 4.0f;
                t[3] = t[1] + 1.0f;
                for (k = 0; k < 6; k++) {
                    v[k * 4 + 0] = d[cx[k]] * (2.0f / (f32)wd) - 1.0f;
                    v[k * 4 + 1] = d[cy[k]] * (2.0f / (f32)RBG_H) - 1.0f;
                    v[k * 4 + 2] = t[cx[k]] * sw;
                    v[k * 4 + 3] = t[cy[k]] * sh;
                }
            }
    kh1_vgl_copy_tris_tint(s->texture, rbg_v, 64 * 6, tint);
    state_reset();
    if (join)
        kh1_vita_rbg_joined++;
    else {
        p->used = p->wused = ++scene_no;
        rbg_open = ti;
        rbg_fence = vglGetSceneFence(); /* (after the draw, which ended the scene before) */
    }
    p->wver++;
    s->palu = p->used;
    if (kh1_vita_rbgsrc) /* #498: a CPU write into s waits for the palette's draw */
        s->used = p->used;
    rbg_tag[x].src = s;
    rbg_tag[x].ver = s->wver;
    rbg_tag[x].w = s->w;
    rbg_tag[x].h = s->h;
    rbg_tag[x].cbp = cbp;
    rbg_tag[x].key = key;
    rbg_tag[x].scene = p->used;
    return (int)x;
}
/* at the begin of the scene at rec.call[i] (own: its target), before its target is bound */
static void rbg_hoist(const KH1CmdRec *r, u32 i, u32 own) {
    u32 j, wrote = 0, made = 0;
    for (j = i + 1; j < rec.n && rec.call[j].op != KH1_GXM_END_SCENE; j++) {
        const KH1GxmCall *q = &rec.call[j];
        Target *s;
        u32 cbp, key;
        if ((q->op == KH1_GXM_BLIT || q->op == KH1_GXM_TARGET_UPLOAD) && q->tgt && q->tgt <= KH1_CMD_TARGETS)
            wrote |= 1u << (q->tgt - 1);
        if (q->op != KH1_GXM_PAL_READBACK || !q->src || q->src > KH1_CMD_TARGETS)
            continue;
        s = &tgt[q->src - 1];
        cbp = q->tex0_hi >> 5 & 0x3FFF;
        key = r->tgt[q->src - 1];
        if (q->src - 1u == own || wrote >> (q->src - 1) & 1 || !rbg_ok(s, cbp, key) || made >= RBG_T / 2) {
            if (s->rt == KH1_RT_DISPLAY || kh1_vita_rbgall)
                kh1_vita_rbg_off++;
            continue;
        }
        if (rbg_find(s, cbp, key) >= 0)
            continue;
        if (rbg_make(s, cbp, key) >= 0) {
            kh1_vita_rbg_hoist++;
            made++; /* (at most half the targets a scene: none drawn over before the scene's readbacks take it) */
        }
    }
}
/* check mode (rbgpu=2): the entries the CPU's wait and read give, against the buffer the GPU drew */
static void rbg_check(Target *s, u32 cbp, u32 key, u32 x) {
    u32 e[256], n, d = 0, first = 0;
    const u32 *g = pal_rbs[RB_RING + x];
    wait_scene(s->wused, 2);
    rb_entries(s, key, cbp, e);
    wait_scene(rbg_tag[x].scene, 2);
    for (n = 0; n < 256; n++)
        if (e[n] != g[n] && !d++)
            first = n;
    kh1_vita_rbg_chk++;
    if (d && kh1_vita_rbg_bad++ < 16)
        kh1_vita_log("kh1-vgl: rbgpu check: CLUT at CBP %04x of target kind %u (FBP %03x): %u of 256 entries differ, "
                     "the first %u: read %08x, drawn %08x\n", cbp, s->rt, key >> 8 & 0xFFF, d, first, e[first], g[first]);
}
/* #257: set while fdump= prints this GPU frame: each readback's blocks and entries' hash go into the log as it runs */
static int fdump_live;
/* 0.0.23 (config fdump=FIRST[,STEP[,COUNT]]): a GPU frame's structure into the
 * log: each scene's target, size, loads and draws, and the transfers between
 * them (draws, uniforms, textures and regions only counted).  Also the first
 * draw of each scene timed (vitaGL's scene_reset runs there: sceGxmBeginScene
 * and the render target's set-up) */
u32 kh1_vita_fdump_first, kh1_vita_fdump_step = 1, kh1_vita_fdump_count = 1;
volatile u32 kh1_vita_rt_first_us[8];
extern volatile u32 kh1_vita_game_frame; /* main.c */
static int fdump_on(void) {
    static u32 done;
    if (!kh1_vita_fdump_first || done >= kh1_vita_fdump_count ||
        kh1_vita_game_frame < kh1_vita_fdump_first + done * kh1_vita_fdump_step)
        return 0;
    done++;
    return 1;
}
static void fdump_frame(const KH1CmdRec *r) {
    u32 i, nd = 0, ni = 0, small = 0, pipe = ~0u;
    kh1_vita_log("kh1-vgl: frame dump at game frame %u, GPU frame %u (%u "
                 "calls, %u commands):\n",
                 kh1_vita_game_frame, gxm_frame_no, rec.n, r->ncmd);
    for (i = 0; i < rec.n; i++) {
        const KH1GxmCall *c = &rec.call[i];
        if (c->op == KH1_GXM_BEGIN_SCENE) { /* 2026-11-14: a capture's or the display's draws in full */
            u32 j, n = 0;
            for (j = i + 1; j < rec.n && rec.call[j].op != KH1_GXM_END_SCENE; j++)
                n += rec.call[j].op == KH1_GXM_DRAW;
            /* #222: and a scene of a few draws (the shadow chains' scenes on the 3D target), with their Z write */
            small = c->rt == KH1_RT_SLOT || c->rt == KH1_RT_DISPLAY || n <= 4;
        }
        if (c->op == KH1_GXM_SET_PROGRAMS)
            pipe = c->pipe;
        if (small && c->op == KH1_GXM_SET_REGION)
            kh1_vita_log("kh1-vgl:   %s\n", kh1_gxm_call_str(c));
        if (small && c->op == KH1_GXM_DRAW && pipe < rec.npipe) {
            const KH1PipeKey *q = &rec.pipe[pipe];
            f32 x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
            u32 v;
            if (!c->nmat && (u64)c->v0 * 32 + (u64)c->nv * 32 <= r->vring.head)
                for (v = 0; v < c->nv; v++) {
                    const KH1GpuVert *gv = (const KH1GpuVert *)(const void *)(r->vring.base + r->vring.cur * r->vring.slot + (c->v0 + v) * 32);
                    if (gv->x < x0) x0 = gv->x;
                    if (gv->x > x1) x1 = gv->x;
                    if (gv->y < y0) y0 = gv->y;
                    if (gv->y > y1) y1 = gv->y;
                }
            kh1_vita_log("kh1-vgl:   draw %u vertices cls %u nmat %u stencil %u: blend %u eq %u fs %u fd %u mask %x ztest %u zwrite %u; "
                         "shader tex %u tfx %u tcc %u discard %u atst %u fetch %u fabcd %02x fpsm %u fbm %02x %02x %02x %02x setup %u; "
                         "x %.1f..%.1f y %.1f..%.1f\n", c->nv, c->cls, c->nmat, c->stencil, q->blend, q->eq, q->fs, q->fd, q->mask,
                         q->ztest, q->zwrite, q->shader.tex, q->shader.tfx, q->shader.tcc, q->shader.discard, q->shader.atst,
                         q->shader.fetch, q->shader.fabcd, q->shader.fpsm, q->shader.fbm[0], q->shader.fbm[1], q->shader.fbm[2],
                         q->shader.fbm[3], q->shader.setup, (double)x0, (double)x1, (double)y0, (double)y1);
        }
        switch (c->op) {
            case KH1_GXM_DRAW:
                nd++;
                ni += c->nmat ? 1 : 0;
                break;
            case KH1_GXM_SET_PROGRAMS:
            case KH1_GXM_SET_TEXTURE:
            case KH1_GXM_SET_REGION:
            case KH1_GXM_SET_UNIFORMS:
                if (c->op == KH1_GXM_SET_TEXTURE && c->src)
                    kh1_vita_log("kh1-vgl:   %s\n", kh1_gxm_call_str(c));
                break;
            case KH1_GXM_END_SCENE:
                kh1_vita_log("kh1-vgl:   %s (%u draws, %u native)\n",
                             kh1_gxm_call_str(c), nd, ni);
                nd = ni = 0;
                break;
            case KH1_GXM_PAL_READBACK: /* #222: and the CLUT's CBP, the target's FBP and kind */
                kh1_vita_log("kh1-vgl:   %s (CBP %04x; the target's FBP %03x, kind %u)\n", kh1_gxm_call_str(c),
                             c->tex0_hi >> 5 & 0x3fff, c->src && c->src <= KH1_CMD_TARGETS ? r->tgt[c->src - 1] >> 8 & 0xfff : 0,
                             c->src && c->src <= KH1_CMD_TARGETS ? r->tgt[c->src - 1] & 0xff : 0);
                break;
            default:
                kh1_vita_log("kh1-vgl:   %s\n", kh1_gxm_call_str(c));
                break;
        }
    }
}
/* 2026-11-08 (natvbcheck=1): gxm.c's check of a cached draw as drawn, here for every form: each index's vertex, its
 * matrix indices (mi, and the skinned forms' mi2 .. mi4) inside the matrices the draw sets (mlo .. nmat - 1) and none of
 * those matrices all zeros (a joined draw's unread gap).  Bad ones counted (kh1_cmd_natvb_gxmbad) and the first few
 * printed */
extern int kh1_cmd_natvbcheck;
extern u32 kh1_cmd_natvb_gxmbad;
static void vgl_natvbcheck(const KH1Cmd *k, const KH1GxmCall *c, u32 offset, u32 vi, const u8 *ub) {
    static u32 said;
    static const u8 off_nat[1] = { 29 }, off_sk[2] = { 33, 34 }, off_sk4[4] = { 33, 34, 35, 84 }, off_lit[2] = { 29, 30 },
                    off_sk5[5] = { 33, 34, 35, 84, 85 };
    u32 vs = kh1_vertex_stride(vi), sk5 = vi >= KH1_VERT_SKIN5 && vi < KH1_VERT_PPP, map = vi >= KH1_VERT_MAP && !sk5,
        lit = vi >= KH1_VERT_LIT && vi < KH1_VERT_MAP,
        nb = sk5 ? 5 : map ? 1 : lit ? 2 : vi >= KH1_VERT_SKIN4 ? 4 : vi >= KH1_VERT_SKIN ? 2 : 1; /* (0.0.45: a map vertex is KH1GpuVert) */
    /* (0.0.43: a lit vertex's matrix index and its colour block's, vertex.h KH1GpuVertLit) */
    const u8 *mo = lit ? off_lit : nb == 5 ? off_sk5 : nb == 4 ? off_sk4 : nb == 2 ? off_sk : off_nat;
    const u8 *base = (const u8 *)k->xv;
    const f32 *mm = (const f32 *)(const void *)(ub + c->moff);
    u32 q, b, bad = 0, why = 0, at = 0, ix = 0, mi = 0, maxix = 0;
    for (q = 0; q < c->nv; q++) {
        u32 x = k->xi32 == 2 ? ((const u32 *)(const void *)(kh1_natjc_mem + k->xoff))[q]
                : k->xi32 ? ((const u32 *)(const void *)(ring_data + offset))[q] : k->xi[q], w = 0;
        if (x > maxix) maxix = x;
        if ((u64)(base - kh1_natvb_mem) + (u64)(x + 1) * vs > kh1_natvb_bytes)
            w = 1;
        else
            for (b = 0; b < nb && !w; b++) {
                u32 m = base[x * vs + mo[b]] & 0x7F, e;
                if (m < k->mlo || m >= c->nmat)
                    w = 2;
                else {
                    const f32 *f = mm + (m - k->mlo) * 16;
                    for (e = 0; e < 16 && f[e] == 0.0f; e++)
                        ;
                    if (e == 16)
                        w = 3;
                }
                if (w)
                    mi = m;
            }
        if (w && !bad++) {
            why = w;
            at = q;
            ix = x;
        }
    }
    if (!bad)
        return;
    kh1_cmd_natvb_gxmbad += bad;
    if (said++ < 24)
        kh1_vita_log("kh1-natvbcheck: %s draw (vertex kind %u, %u runs), %u of %u indices bad (first at %u: %s, index %u, "
                     "matrix %u; mlo %u, nmat %u, largest index %u)\n",
                     k->xi32 ? "joined" : "cached", vi, k->prims, bad, c->nv, at,
                     why == 1 ? "past natvb's memory" : why == 2 ? "matrix outside the draw's" : "zeroed matrix", ix, mi,
                     k->mlo, c->nmat, maxix);
}
/* pendunder: the scene beginning at call `at` on target t: ps_la set when its first draw is sure to write every pixel
 * of a rectangle, keeping only FBMSK's bits, with nothing reading the target before it (the conditions at pendunder) */
static void ps_look(const KH1CmdRec *r, u32 at, const Target *t) {
    const KH1GxmCall *b = &rec.call[at], *c;
    const KH1PipeKey *q = 0;
    const KH1GpuVert *v;
    int sx0 = 0, sy0 = 0, sx1 = (int)t->w, sy1 = (int)t->h;
    u32 j, k, vert = 0, cn[2] = { 0, 0 };
    f32 x0, y0, x1, y1;
    ps_la.on = 0;
    kh1_vita_pendunder_looks++;
    if (b->depth != KH1_DS_NONE || (t->sc > 0.0f && t->sc != 1.0f))
        return;
    for (j = at + 1; j < rec.n; j++) {
        c = &rec.call[j];
        if (c->op == KH1_GXM_DRAW)
            break;
        if (c->op == KH1_GXM_SET_PROGRAMS) {
            q = c->pipe < rec.npipe ? &rec.pipe[c->pipe] : 0;
            vert = c->vert;
        } else if (c->op == KH1_GXM_SET_REGION) {
            sx0 = c->sx0;
            sy0 = c->sy0;
            sx1 = c->sx1;
            sy1 = c->sy1;
        } else if (c->op == KH1_GXM_SET_TEXTURE) {
            if (c->src && c->src - 1u == b->tgt)
                return;
        } else if (c->op != KH1_GXM_SET_UNIFORMS && c->op != KH1_GXM_TEX_UPLOAD && c->op != KH1_GXM_PAL_FILL)
            return;
    }
    if (j >= rec.n || !q)
        return;
    c = &rec.call[j];
    if (q->blend || q->mask != 0xF || q->stencil || c->stencil || q->shader.fetch != 2 || q->shader.setup || q->shader.datm ||
        q->shader.discard || q->shader.atst || c->nmat || vert >= KH1_VERT_NAT || kh1_vertex_stride(vert) != 32 ||
        c->cls != KH1_PA_TRIANGLES || c->nv != 6 || (u64)c->v0 * 32 + 6 * 32 > r->vring.head)
        return;
    v = (const KH1GpuVert *)(const void *)(r->vring.base + r->vring.cur * r->vring.slot + (u64)c->v0 * 32);
    x0 = x1 = v[0].x;
    y0 = y1 = v[0].y;
    for (k = 0; k < 6; k++) {
        if (v[k].x < x0) x0 = v[k].x;
        if (v[k].x > x1) x1 = v[k].x;
        if (v[k].y < y0) y0 = v[k].y;
        if (v[k].y > y1) y1 = v[k].y;
        if (!(v[k].z >= 0.0f && v[k].z <= 1.0f))
            return;
    }
    if (!(x1 > x0 && y1 > y0))
        return;
    /* two triangles that make the rectangle: each has three of its corners, and the two lack opposite ones */
    for (k = 0; k < 6; k++) {
        u32 corner;
        if ((v[k].x != x0 && v[k].x != x1) || (v[k].y != y0 && v[k].y != y1))
            return;
        corner = (v[k].x == x1) | (u32)(v[k].y == y1) << 1;
        cn[k / 3] |= 1u << corner;
    }
    if ((cn[0] != 0xE && cn[0] != 0xD && cn[0] != 0xB && cn[0] != 0x7) || (cn[0] ^ cn[1]) != ((cn[0] ^ 0xF) | (cn[1] ^ 0xF)) ||
        ((cn[0] ^ 0xF) | (cn[1] ^ 0xF)) != 0x9 && ((cn[0] ^ 0xF) | (cn[1] ^ 0xF)) != 0x6)
        return;
    /* the pixels whose centres are inside by half a pixel or more, and inside the scissor rectangle and the target */
    ps_la.x0 = (int)x0 + 1;
    ps_la.y0 = (int)y0 + 1;
    ps_la.x1 = (int)x1 - 1;
    ps_la.y1 = (int)y1 - 1;
    if (x0 < 0.0f || y0 < 0.0f) {
        if (x0 < 0.0f) ps_la.x0 = 0;
        if (y0 < 0.0f) ps_la.y0 = 0;
    }
    if (ps_la.x0 < sx0) ps_la.x0 = sx0;
    if (ps_la.y0 < sy0) ps_la.y0 = sy0;
    if (ps_la.x1 > sx1) ps_la.x1 = sx1;
    if (ps_la.y1 > sy1) ps_la.y1 = sy1;
    if (ps_la.x1 > (int)t->w) ps_la.x1 = (int)t->w;
    if (ps_la.y1 > (int)t->h) ps_la.y1 = (int)t->h;
    if (ps_la.x0 < 0) ps_la.x0 = 0;
    if (ps_la.y0 < 0) ps_la.y0 = 0;
    ps_la.keep = (u32)q->shader.fbm[0] | (u32)q->shader.fbm[1] << 8 | (u32)q->shader.fbm[2] << 16 | (u32)q->shader.fbm[3] << 24;
    ps_la.ti = b->tgt;
    ps_la.on = ps_la.keep && ps_la.x0 < ps_la.x1 && ps_la.y0 < ps_la.y1;
    kh1_vita_pendunder_look_ok += (u32)ps_la.on;
}
static void kh1_vita_gxm_frame_in(const KH1CmdRec *r) {
    const u8 *ub = r->uring.base + r->uring.cur * r->uring.slot,
             *vsrc = r->vring.base + r->vring.cur * r->vring.slot;
    const f32 *u = 0, *xf = 0;
    const KH1PipeKey *pk = 0;
    Program *prog = 0, *prog_sel = 0;
    Target *cur = 0;
    GLuint bound_texture = 0;
    f32 view[4] = { 1, 1, 0, 0 };
    u32 i, vi = 0, pal_rb_slot = ~0u, pal_rb_used = 0;
    Target *sampled = 0;
    int zbound = 0, using_pal_rb = 0;
    bound_palp = 0;
    u32 bound_rb = 0;
    s32 bound_pal = -1; /* (framewait=0) the palette slot the bound texture reads: pal_used */
    SceUInt64 started, scene_t0 = 0;
    Kh1ProfileFlow expand_flow;
    u32 scene_rt = 7, scene_d0 = 0;
    int first_draw = 0, drew, ha = 0, ps_r[4] = { 0, 0, 0, 0 }, ps_rdone = 0;
    u32 ps_rnew = 0, ps_rkeep = 0;
    if (!ready)
        return;
    kh1_vgl_lock();
    pres_fence(); /* #510 */
    { /* #195: the readers switched between GS memory's frame copy and the live model (pipes.c gave the copies up or
       * took them up again).  upstamp's held blocks were not followed while the live model was read (ps_store and
       * ps_test need the copy's block ids), so the targets may no longer hold what they name: none held now */
        static int ps_snap = -1;
        if (kh1_pipes_snap != ps_snap) {
            if (ps_snap >= 0)
                for (i = 0; i < KH1_CMD_TARGETS; i++)
                    ps_reset(i);
            ps_snap = kh1_pipes_snap;
        }
    }
    expand_flow=kh1_profile_flow_begin(4);
    started = sceKernelGetProcessTimeWide();
    st_mark();
    kh1_gxm_frame(&rec, r);
    shring_line();
    kh1_vita_us_part[0] += (u32)(sceKernelGetProcessTimeWide() - started);
    kh1_profile_flow_end(4,expand_flow);
    st(ST_REC);
    if (!rec.n && kh1_vita_present_direct) {
        frames++;
        kh1_vgl_unlock();
        return;
    }
    if (kh1_vita_framewait) {
        finish_at(0);
        prev_idle = 1;
    } else {
        /* the frame before last is done (its ring, and what need_idle's callers wrote for the frame before, are free);
         * the frame before may still be drawing */
        wait_scene(frame_last[1], 0);
        ta_safe = frame_last[1]; /* #435 (texarena: its frees of that frame and before are done) */
        prev_idle = scene_done(frame_last[0]);
        kh1_vita_fw_frames++;
        kh1_vita_fw_inflight += !prev_idle;
    }
    shot();
    state_reset();
    bl_start();
    st(ST_FINISH);
    /* (the numbers are kept with frame_last, at the frame's end: a frame skipped after this point names no scenes) */
    if (prev_idle ? frame_seq[0] : frame_seq[1])
        kh1_natvb_publish(prev_idle ? frame_seq[0] : frame_seq[1]);
    st(ST_PUBLISH);
    if (kh1_vita_pendlazy) {
        kh1_vita_pend_held += pend_n;
        if (kh1_vita_pendlazy >= 2)
            pend_lazy_check();
    } else {
        pend_gpu_allow = 1;
        pend_site = 0;
        pend_flush(0);
        pend_gpu_allow = 0;
    }
    st(ST_PEND0);
    loose_frame++;
    gxm_frame_no++;
    tile_age();
    loose_age(); /* #289 (loosefit) */
    if (ta_pend_n) /* #435 (texarena) */
        ta_reclaim();
    ta_room();   /* #435 (texarena) */
    ta_move();   /* #460 (texmove) */
    heap_room(); /* #302 (heapinfo) */
    fdump_live = 0;
    if (fdump_on()) {
        fdump_frame(r);
        fdump_live = 1;
    }
    if (r->vring.head > KH1_RING_VERTEX_BYTES) {
        skip("vertex ring overflow");
        kh1_vgl_unlock();
        return;
    }
    if (!kh1_vita_framewait) { /* the other vertex ring: the one the frame before last read (here, past the last point the
                                * frame can be given up at: a ring is taken only by a frame whose scenes frame_last
                                * will name) */
        ring_turn ^= 1;
        ring_vbo = ring_vbos[ring_turn];
        ring_data = ring_datas[ring_turn];
    }
    {
        static u32 vbytes;
        SceUInt64 t = sceKernelGetProcessTimeWide();
        memcpy(ring_data, vsrc, r->vring.head);
        kh1_vita_us_part[1] += (u32)(sceKernelGetProcessTimeWide() - t);
        vbytes += r->vring.head;
        kh1_vita_vcopy_kib += vbytes >> 10;
        vbytes &= 1023;
    }
    st(ST_VCOPY);
    for (i = 0; i < rec.n; i++) {
        const KH1GxmCall *c = &rec.call[i];
        const KH1Cmd *k = c->cmd < r->ncmd ? &r->cmd[c->cmd] : 0;
        unsigned flow_role=c->op==KH1_GXM_BEGIN_SCENE || c->op==KH1_GXM_END_SCENE ? 5
                           : c->op==KH1_GXM_TEX_UPLOAD || c->op==KH1_GXM_PAL_FILL ||
                             c->op==KH1_GXM_PAL_READBACK || c->op==KH1_GXM_TARGET_UPLOAD ||
                             c->op==KH1_GXM_BLIT ? 6
                           : c->op==KH1_GXM_DRAW ? 8 : 7;
        Kh1ProfileFlow command_flow=kh1_profile_flow_begin(flow_role);
        /* (natrb-11: opsample's choice of the ops timed) */
        u32 op_scale = kh1_vita_subtime || kh1_vita_opsample == 1 ? 1u
                       : kh1_vita_opsample > 1 && ((++op_ctr * 2654435761u) >> 16) % (u32)kh1_vita_opsample == 0
                           ? (u32)kh1_vita_opsample : 0u;
        SceUInt64 t = op_scale ? sceKernelGetProcessTimeWide() : 0;
        u32 part = 4;
        drew = 0;
        if (c->op != KH1_GXM_DRAW && c->op != KH1_GXM_SET_UNIFORMS && c->op != KH1_GXM_SET_PROGRAMS &&
            c->op != KH1_GXM_SET_TEXTURE)
            rep_ok = 0; /* (drawrep: anything else may change GL's state) */
        if (kh1_vita_subtime) st_t = t;
        switch (c->op) {
            case KH1_GXM_BEGIN_SCENE: {
                /* (#563: the talking heads' depth lives within its pass, so it is group 0 below; were a head's pass ever
                 * split, its halves would meet in the shadow's group, which every shadow window clears first) */
                u32 j, need = 0,
                       group = c->depth < KH1_DS_HEAD ? c->depth : KH1_DS_SHADOW;
                part = 2;
                st_pass = c->rt < 8 ? c->rt : 7;
                PC(PC_SCENES);
                for (j = i + 1;
                     j < rec.n && rec.call[j].op != KH1_GXM_END_SCENE; j++)
                    ;
                /* Disposable depth passes must not overwrite the persistent GS
                 * group. */
                if (c->depth != KH1_DS_NONE && c->dload != KH1_LOAD_LOAD &&
                    j < rec.n && rec.call[j].dstore == KH1_STORE_DISCARD)
                    group = KH1_DS_NONE;
                { /* 0.4.9 (0.4.8's crash at Agrabah's 8:19): vitaGL makes an FBO's GXM render target at its first scene,
                   * for rtscenes (8) scenes a frame.  A shadow copy (alias) is drawn in one scene a frame, and with
                   * check 11 fixed the room made 15 of them, 256 x 192 each: the 15th render target found no GXM
                   * memory (SCE_GXM_ERROR_OUT_OF_MEMORY) and the scene on it crashed.  Copies get render targets made
                   * for one scene; every other target keeps rtscenes.  #530: so does the menus' kept background, whose
                   * one scene ends the frame (gxmrec.c keep_scene) */
                    rts_set(c->alias || c->keep ? 1 : kh1_vita_rtscenes());
                }
                cur = c->alias == 2 ? target_atlas(c->tgt, c->rt, c->w, c->h, c->dy) : target(c->tgt, c->rt, c->w, c->h);
                if (!cur) {
                    skip("target");
                    break;
                }
                if (c->keep) { /* 2026-11-14 (gxmrec.h bgkeep): the kept background's own target: sized and scaled as the 3D
                                * target, but not one a lookup by kind finds (kh1_vita_gxm_target, the shots) */
                    cur->rt = KH1_RT_COUNT;
                    { /* made only when the copy's own program is there too: a copy that could not draw would leave the
                       * menu with no background, where the plain list draws it whole */
                        KH1VertKey vk;
                        kh1_vertkey_of(&rec.keep.pipe, &vk);
                        rec.keep.made = program_of(&rec.keep.pipe, kh1_vertkey_index(&vk),
                                                   kh1_vita_fastfs > 0 ? (u32)kh1_vita_fastfs : 0u) != 0;
                    }
                }
                if (c->alias) /* 2026-11-16 (cmdbuf.h shcopy): a copy of the slot, not the slot a lookup by kind finds */
                    cur->rt = KH1_RT_COUNT;
                cur->sc = c->rt == KH1_RT_MAIN || c->rt == KH1_RT_DISPLAY ||
                                  c->rt == KH1_RT_ZCOLOR
                              ? kh1_render_scale
                              : 1.0f;
                if (cur->pend)
                    need |= 1u << c->tgt;
                for (j = i + 1;
                     j < rec.n && rec.call[j].op != KH1_GXM_END_SCENE; j++)
                    if (rec.call[j].op == KH1_GXM_SET_TEXTURE &&
                        rec.call[j].src && rec.call[j].src <= KH1_CMD_TARGETS &&
                        tgt[rec.call[j].src - 1].pend)
                        need |= 1u << (rec.call[j].src - 1);
                if (pk_owed_n) /* (a scene the copies' quads were for that never began) */
                    pk_pay();
                if (need >> c->tgt & 1 && kh1_vita_pendkeep) { /* pendkeep: only for a scene that cannot see its target
                                                                 * before the quads are drawn */
                    int ok = 1;
                    for (j = i + 1; j < rec.n && rec.call[j].op != KH1_GXM_END_SCENE && ok; j++) {
                        const KH1GxmCall *q = &rec.call[j];
                        if (q->op == KH1_GXM_PAL_READBACK || q->op == KH1_GXM_BLIT || q->op == KH1_GXM_TARGET_UPLOAD ||
                            (q->op == KH1_GXM_SET_TEXTURE && q->src && q->src - 1u == c->tgt))
                            ok = 0;
                    }
                    if (ok)
                        pk_scene = c->tgt;
                    else
                        kh1_vita_pk_scenes_off++;
                }
                if (need) {
                    pend_scene_tgt = c->tgt;
                    pend_gpu_allow = 1;
                    pend_site = 1;
                    ps_owed_n = 0;
                    if (need >> c->tgt & 1 && PS_ON && kh1_vita_pendunder && ps_nu[c->tgt])
                        ps_look(r, i, cur);
                    pend_flush_sel(need, 1);
                    ps_la.on = 0;
                    pend_gpu_allow = 0;
                    pend_scene_tgt = ~0u;
                }
                pk_scene = ~0u;
                if (kh1_vita_rbgpu) /* rbgpu: the scene's readbacks from the display drawn first */
                    rbg_hoist(r, i, c->tgt);
                st(ST_BEGIN_PEND);
                glBindFramebuffer(GL_FRAMEBUFFER, cur->fbo);
                st(ST_BEGIN_FB);
                if (c->alias == 2) { /* 0.4.18's crash (cmdbuf.c shatlas): the atlas draws no depth, and binding a shared
                                      * group grew that group to the atlas's size (256 x 2304: 6.5 MB of CDRAM, none left).
                                      * Its scenes get no depth surface at all, and no load / store modes (which would be
                                      * left for the group's next scene) */
#ifdef VGL_KH1_NODEPTH
                    if (!vglNoDepthBufferKH1(cur->fbo)) {
#else
                    { /* (a vitaGL without vglNoDepthBufferKH1: the atlas's scene is skipped; shatlas is 0 by default) */
#endif
                        skip("atlas depth");
                        pk_pay();
                        cur = 0;
                        break;
                    }
                } else if (!vglBindSharedDepthBuffer(cur->fbo, group, c->w, c->h)) {
                    skip("shared depth allocation");
                    pk_pay();
                    cur = 0;
                    break;
                }
                if (kh1_vita_dls && KH1_DLS_HAVE && c->alias != 2) {
                    int load = 0, store = 0, brk = 0, ro;
                    u32 upl = 0; /* the targets uploaded into so far in the scene (their binds flush, and may wait) */
                    for (j = i + 1; j < rec.n && rec.call[j].op != KH1_GXM_END_SCENE; j++) {
                        const KH1GxmCall *q = &rec.call[j];
                        if (q->op == KH1_GXM_TARGET_UPLOAD && q->tgt && q->tgt <= KH1_CMD_TARGETS)
                            upl |= 1u << (q->tgt - 1);
                        /* a target sampled breaks the scene only when it is the scene's own (the feedback paths) or
                         * has uploads pending at the bind: the begin above wrote the ones pending before the scene */
                        if (q->op == KH1_GXM_PAL_READBACK || q->op == KH1_GXM_BLIT ||
                            (q->op == KH1_GXM_SET_TEXTURE && q->src &&
                             (q->src > KH1_CMD_TARGETS || q->src - 1u == c->tgt || upl >> (q->src - 1) & 1)) ||
                            (q->op == KH1_GXM_DRAW && q->stencil == 2))
                            brk = 1;
                    }
                    if (group != KH1_DS_NONE) {
                        store = j >= rec.n || rec.call[j].dstore != KH1_STORE_DISCARD;
                        load = store || c->dload == KH1_LOAD_LOAD;
                    }
                    store |= brk;
                    ro = 0;
                    if (store && kh1_vita_dlsro && group != KH1_DS_NONE && c->dload == KH1_LOAD_LOAD && j < rec.n) {
                        /* #222 (dlsro): no draw of the scene writes the depth or stencil it loaded */
                        u32 pp = ~0u, jj;
                        for (jj = i; jj-- > 0;)
                            if (rec.call[jj].op == KH1_GXM_SET_PROGRAMS) {
                                pp = rec.call[jj].pipe;
                                break;
                            }
                        ro = 1;
                        for (jj = i + 1; jj < j && ro; jj++) {
                            const KH1GxmCall *q = &rec.call[jj];
                            if (q->op == KH1_GXM_SET_PROGRAMS)
                                pp = q->pipe;
                            else if (q->op == KH1_GXM_DRAW &&
                                     (q->stencil == 2 || q->stencil == 3 || pp >= rec.npipe || rec.pipe[pp].zwrite))
                                ro = 0;
                        }
                        if (ro) {
                            store = 0;
                            kh1_vita_dls_ro++;
                        }
                    }
                    vglSharedDepthLoadStoreKH1(group, load, store);
                    scene_nostore = !store && !ro; /* (a read-only scene flushed early loses nothing) */
                    kh1_vita_dls_scenes++;
                    kh1_vita_dls_noload += !load;
                    kh1_vita_dls_nostore += !store;
                    if (!load)
                        PC(PC_NOLOAD);
                    if (!store)
                        PC(PC_NOSTORE);
                }
                st(ST_BEGIN_DEPTH);
                glViewport(0, 0, cur->w, cur->h);
                glDepthRangef(-1, 1); /* Native Cg writes GXM's 0..w clip Z. */
                glEnable(GL_SCISSOR_TEST);
                glScissor(0, 0, cur->w, cur->h);
                ps_r[0] = ps_r[1] = 0;
                ps_r[2] = (int)cur->w;
                ps_r[3] = (int)cur->h;
                ps_rdone = 0;
                glDisable(GL_CULL_FACE);
                st_cull = 0;
                xf = (const f32 *)(ub + c->uoff);
                zbound = c->depth != KH1_DS_NONE;
                cur->drawn = 1;
                cur->wver++;
                cur->used = ++scene_no;
                cur->wused = cur->used;
                if (cur->rt == KH1_RT_DISPLAY)
                    display = c->tgt;
                scenes++;
                scene_t0 = t;
                first_draw = 1;
                scene_rt = cur->rt < 8 ? cur->rt : 7;
                scene_d0 = draws;
                if (kh1_vita_passinfo) { /* #434 (passinfo) */
                    kh1_vita_pi_n[scene_rt][PI_SCENES]++;
                    kh1_vita_pi_n[scene_rt][PI_RTMAIN] += pi_main(cur->mem);
                    kh1_vita_pi_n[scene_rt][PI_W] = cur->w;
                    kh1_vita_pi_n[scene_rt][PI_H] = cur->h;
                }
                kh1_vita_rt_n[scene_rt]++;
                pk = 0;
                prog = 0;
                bound_texture = 0;
                tm_why = TM_NONE;
                sampled = 0;
                using_pal_rb = 0;
                bound_pal = -1;
                if (pk_owed_n) /* pendkeep: the kept copies' quads, the scene's first draws */
                    pk_draw(cur);
                st(ST_BEGIN_STATE);
                break;
            }
            case KH1_GXM_END_SCENE:
                part = 2;
                scene_nostore = 0;
                if (ps_owed_n) /* (never: the scan at the begin found the scene's first draw) */
                    ps_pay();
                glFlush();
                if (kh1_vita_gputime)
                    gt_tag(scene_rt, draws - scene_d0, sceKernelGetProcessTimeWide());
                fence_scenes();
                if (ps_mark_n)
                    ps_mark_check();
                st(ST_END_FLUSH);
                st_pass = 8;
                cur = 0;
                if (scene_t0) {
                    kh1_vita_rt_us[scene_rt] +=
                        (u32)(sceKernelGetProcessTimeWide() - scene_t0);
                    scene_t0 = 0;
                }
                break;
            case KH1_GXM_TEX_UPLOAD:
                if (c->slot >= 0 && c->slot < KH1_TEXCACHE_SLOTS)
                    texture_store(&tex[c->slot], c->tex0_lo, c->tex0_hi,
                                  kh1_pipes_frame_texels(c->slot));
                break;
            case KH1_GXM_PAL_FILL:
                if (c->slot >= 0 && c->slot < KH1_PALCACHE_SLOTS &&
                    kh1_pipes_frame_pal(c->slot)) {
                    /* framewait=0: the slot's last draws may be the frame before's, still in flight (a slot a draw of
                     * this frame bound is not filled again: cmdbuf.h) */
                    if (!prev_idle && (s32)(pal_used[c->slot] - frame_last[1]) > 0 &&
                        (s32)(pal_used[c->slot] - frame_last[0]) <= 0 && !scene_done(pal_used[c->slot])) {
                        SceUInt64 t0 = sceKernelGetProcessTimeWide();
                        wait_scene(pal_used[c->slot], 0);
                        kh1_vita_fw_us[0] += (u32)(sceKernelGetProcessTimeWide() - t0);
                        kh1_vita_fw_waits[0]++;
                    }
                    memcpy(pal[c->slot], kh1_pipes_frame_pal(c->slot), 1024);
                }
                break;
            case KH1_GXM_PAL_READBACK: {
                Target *s =
                    c->src && c->src <= KH1_CMD_TARGETS ? &tgt[c->src - 1] : 0;
                u32 e, cbp, key, bin, bx[4], by[4];
                if (!s || !s->mem)
                    break;
                PC(PC_RB);
                pend_site = 4;
                pend_flush(s);
                bl_look(s, "CLUT readback");
                st(ST_RB_PEND);
                pal_rb_slot = c->slot;
                cbp = c->tex0_hi >> 5 & 0x3FFF;
                key = r->tgt[c->src - 1];
                if (kh1_vita_rbgpu) { /* rbgpu: the buffer the GPU drew at the scene's begin, or drawn now (no scene) */
                    int x = rbg_find(s, cbp, key);
                    if (x < 0 && !cur && rbg_ok(s, cbp, key) && (x = rbg_make(s, cbp, key)) >= 0)
                        kh1_vita_rbg_now++;
                    if (x >= 0) {
                        rb_idx = RB_RING + (u32)x;
                        pal_rb = pal_rbs[rb_idx];
                        kh1_vita_rbg_used++;
                        kh1_vita_rbg_usedk[rb_kind(s)]++;
                        if (kh1_vita_rbgpu == 2)
                            rbg_check(s, cbp, key, (u32)x);
                        st(ST_RB_READ);
                        break;
                    }
                }
                /* 0.0.23 (rbcache=1): pal_rb already holds this target's
                 * entries when nothing wrote it since they were read (#257:
                 * and from the same CBP: two CLUTs in one target are two reads) */
                if (kh1_vita_rbcache) {
                    u32 j, k = RB_RING;
                    for (j = 0; j < (kh1_cmd_rbjoin ? RB_RING : 1u); j++) {
                        u32 q = (rb_idx + RB_RING - j) % RB_RING; /* (the newest first) */
                        if (rb_tag[q].src == s && rb_tag[q].ver == s->wver && rb_tag[q].w == s->w &&
                            rb_tag[q].h == s->h && rb_tag[q].cbp == cbp && rb_tag[q].key == key) {
                            k = q;
                            break;
                        }
                    }
                    if (k < RB_RING) {
                        rb_idx = k;
                        pal_rb = pal_rbs[k];
                        kh1_vita_rb_kept++;
                        if (fdump_live)
                            kh1_vita_log("kh1-vgl:   readback slot %d (CBP %04x): kept in palette buffer %u\n", c->slot, cbp, k);
                        break;
                    }
                }
                if (kh1_vita_rbstale && kh1_vita_rbcache && kh1_cmd_rbjoin) { /* rbstale: a steady CLUT, no wait */
                    int i;
                    rbst_poll();
                    i = rbst_of(s, cbp, key, 0);
                    if (i >= 0 && rbst[i].stable >= RBST_STABLE && rbst[i].buf < RB_RING &&
                        rb_tag[rbst[i].buf].src == s && rb_tag[rbst[i].buf].cbp == cbp &&
                        rb_tag[rbst[i].buf].key == key && rb_tag[rbst[i].buf].w == s->w &&
                        rb_tag[rbst[i].buf].h == s->h) {
                        if (++rbst[i].takes % RBST_FORCE) {
                            rb_idx = rbst[i].buf;
                            pal_rb = pal_rbs[rb_idx];
                            rb_tag[rb_idx].ver = s->wver;
                            if (!rbst[i].vpend) { /* (one check at a time: the newest take's scene) */
                                rbst[i].vpend = 1;
                                rbst[i].vscene = s->wused;
                            }
                            kh1_vita_rbst_taken++;
                            kh1_vita_rb_kept++;
                            break;
                        }
                        kh1_vita_rbst_forced++;
                    }
                }
                if (kh1_cmd_rbjoin) {
                    /* the next buffer of the ring, once its draws are done;
                     * the target as its last scene drew it (a scene that
                     * samples it may still be open) */
                    u32 k = (rb_idx + 1) % RB_RING, ws = s->wused;
                    if (kh1_vita_rbdisp && s->rt == KH1_RT_DISPLAY) { /* rbdisp: the display's pixels as they are */
                        ws = 0;
                        kh1_vita_rbdisp_n++;
                    }
                    wait_scene(ws > rb_used_g[k] ? ws : rb_used_g[k], 2);
                    rb_idx = k;
                    pal_rb = pal_rbs[k];
                } else {
                    need_idle(3); /* (framewait=0: the one buffer may still be read by the frame before's draws) */
                    wait_scene(s->used > pal_rb_used ? s->used : pal_rb_used,
                               2);
                }
                st(ST_RB_WAIT);
                bin = rb_blocks(s, key, cbp, bx, by);
                if (kh1_vita_rbcache) {
                    /* the four 8 x 8 blocks' rows copied out whole first (the
                     * target is GPU memory, uncached for the CPU: one bus read
                     * a word in the loop below); a block outside the target reads 0 */
                    u32 blk[256] __attribute__((aligned(16))), y, i;
                    /* 0.0.25 (from 0.0.24): a row as 16-byte NEON loads where the target allows them
                     * (0.0.24 on the Vita: ~0.33 -> ~0.21 ms a readback against 256 single words; #257: two a block row,
                     * every block's x a multiple of 8) */
                    int vec = !(s->stride & 3) && !((unsigned long)s->mem & 15);
                    for (i = 0; i < 4; i++) {
                        u32 *d = blk + (i >> 1) * 128 + (i & 1) * 8;
                        if (!(bin >> i & 1)) {
                            for (y = 0; y < 8; y++)
                                memset(d + y * 16, 0, 32);
                            continue;
                        }
                        for (y = 0; y < 8; y++) {
                            const u32 *rw = (const u32 *)s->mem + (by[i] + y) * s->stride + bx[i];
                            if (vec) {
                                uint32x4_t a0 = vld1q_u32(rw), a1 = vld1q_u32(rw + 4);
                                vst1q_u32(d + y * 16, a0);
                                vst1q_u32(d + y * 16 + 4, a1);
                            } else
                                memcpy(d + y * 16, rw, 32);
                        }
                    }
                    for (e = 0; e < 256; e++) {
                        u32 p = (e & 0xe7) | (e & 8) << 1 | (e & 16) >> 1,
                            g = blk[p];
                        pal_rb[e] = (g & 0xffffff) |
                                    kh1_blend_load_alpha(g >> 24) << 24;
                    }
                } else
                    for (e = 0; e < 256; e++) {
                        u32 p = (e & 0xe7) | (e & 8) << 1 | (e & 16) >> 1,
                            i = (p >> 3 & 1) | (p >> 6 & 2), g = 0;
                        if (bin >> i & 1)
                            g = ((u32 *)s->mem)[(by[i] + (p >> 4 & 7)) * s->stride + bx[i] + (p & 7)];
                        pal_rb[e] = (g & 0xffffff) |
                                    kh1_blend_load_alpha(g >> 24) << 24;
                    }
                if (fdump_live) { /* (and the hash of what the read from the target's origin, before #257, gave) */
                    u32 h = 2166136261u, h0 = 2166136261u, nd = 0;
                    for (e = 0; e < 256; e++) {
                        u32 p = (e & 0xe7) | (e & 8) << 1 | (e & 16) >> 1, g = 0, v;
                        if ((p >> 4) < s->h && (p & 15) < s->w)
                            g = ((u32 *)s->mem)[(p >> 4) * s->stride + (p & 15)];
                        v = (g & 0xffffff) | kh1_blend_load_alpha(g >> 24) << 24;
                        h = (h ^ pal_rb[e]) * 16777619u;
                        h0 = (h0 ^ v) * 16777619u;
                        nd += v != pal_rb[e];
                    }
                    kh1_vita_log("kh1-vgl:   readback slot %d (CBP %04x, target FBP %03x FBW %u): blocks at (%u,%u) (%u,%u) "
                                 "(%u,%u) (%u,%u), inside %x; entries 0 %08x 1 %08x 128 %08x 255 %08x, hash %08x; "
                                 "from the origin hash %08x, %u entries differ\n",
                                 c->slot, cbp, key >> 8 & 0xFFF, key >> 20 & 63, bx[0], by[0], bx[1], by[1], bx[2], by[2],
                                 bx[3], by[3], bin, pal_rb[0], pal_rb[1], pal_rb[128], pal_rb[255], h, h0, nd);
                }
                rb_tag[rb_idx].src = s;
                rb_tag[rb_idx].ver = s->wver;
                rb_tag[rb_idx].cbp = cbp;
                rb_tag[rb_idx].key = key;
                rb_tag[rb_idx].w = s->w;
                rb_tag[rb_idx].h = s->h;
                if (kh1_vita_rbstale) { /* (rbstale: the streak of equal reads) */
                    int i = rbst_of(s, cbp, key, 1);
                    u32 h = rb_hash256(pal_rb);
                    rbst[i].stable = rbst[i].hash == h && rbst[i].buf < RB_RING ? rbst[i].stable + 1 : 0;
                    rbst[i].hash = h;
                    rbst[i].buf = rb_idx;
                    rbst[i].vpend = 0;
                }
                kh1_vita_rb_read++;
                kh1_vita_rb_readk[rb_kind(s)]++;
                if (s->rt != KH1_RT_DISPLAY) { /* (rbgall: which target's CLUTs are still waited for; the first 8) */
                    static u32 said;
                    if (said++ < 8)
                        kh1_vita_log("kh1-vgl: CLUT readback waited and read: CBP %04x in target kind %u (FBP %03x FBW %u, "
                                     "%u x %u, pending %u), rbgpu %d rbgall %d\n", cbp, s->rt, key >> 8 & 0xFFF,
                                     key >> 20 & 63, s->w, s->h, s->pend, kh1_vita_rbgpu, kh1_vita_rbgall);
                }
                st(ST_RB_READ);
                break;
            }
            case KH1_GXM_TARGET_UPLOAD:
                if (c->tgt && c->tgt <= KH1_CMD_TARGETS && k &&
                    tgt[c->tgt - 1].mem)
                    pend_add(&tgt[c->tgt - 1], r->tgt[c->tgt - 1], &k->x, c->dx,
                             c->dy, c->w, c->h);
                PC(PC_TU);
                st(ST_TU);
                break;
            case KH1_GXM_BLIT: {
                Target *s = c->src && c->src <= KH1_CMD_TARGETS
                                ? &tgt[c->src - 1]
                                : 0,
                       *d = c->tgt && c->tgt <= KH1_CMD_TARGETS
                                ? &tgt[c->tgt - 1]
                                : 0;
                u32 y, w, j, px = 0;
                int bgc;
                volatile u32 *bk;
                SceUInt64 b0, b1, b2;
                if (!d || !d->mem || !k)
                    break;
                if (!s || !s->mem) {
                    kh1_vita_blit_gs++;
                    pend_add(d, r->tgt[c->tgt - 1], &k->x, c->dx, c->dy, c->w,
                             c->h);
                    break;
                }
                if (kh1_vita_blitmap && blit_map(r, &k->x)) /* #481: no target's pixels move */
                    break;
                bk = kh1_vita_blit_k[s->rt < 8 ? s->rt : 7][d->rt < 8 ? d->rt : 7]; /* #454 */
                for (j = 0; j < KH1_CMD_TARGETS; j++)
                    if (tgt[j].pend && &tgt[j] != s && &tgt[j] != d) {
                        kh1_vita_blit_others++;
                        break;
                    }
                b0 = sceKernelGetProcessTimeWide();
                pend_site = 6;
                blit_s = s;
                blit_d = d;
                bgc = 0;
                if (kh1_vita_blitgpu && !cur) { /* blitgpu: these two targets' blocks by a copy scene, not a wait */
                    pend_gpu_allow = 1;
                    bg_flush = kh1_vita_blitgpu >= 2 ? 2 : 1;
                    if (kh1_vita_blitgpu >= 2)
                        bgc = bg_expect(s, d, k->x.sx, k->x.sy, c->dx, c->dy, c->w, c->h);
                }
                if (kh1_vita_blitsel) { /* only the two targets the copy touches; the rest at their own next use */
                    pend_flush_sel(1u << (u32)(s - tgt) | 1u << (u32)(d - tgt), 1);
                    blit_no++;
                    kh1_vita_bl_left += pend_n;
                    if (kh1_vita_blitsel >= 2) {
                        bl_note();
                        bl_look(s, "blit's source");
                        bl_look(d, "blit's destination");
                    }
                } else
                    pend_flush(0);
                pend_gpu_allow = bg_flush = 0;
                b1 = sceKernelGetProcessTimeWide();
                int pres = 0; /* #510: only the present still reads the destination */
                if (kh1_vita_blitgpu && !cur && (kh1_vita_blitgpu >= 2 || !scene_done(s->used > d->used ? s->used : d->used) ||
                                                 (pres = kh1_vita_presuse && pres_pending(d)))) {
                    if (blit_gpu(s, d, k->x.sx, k->x.sy, c->dx, c->dy, c->w, c->h)) {
                        kh1_vita_bg_n++;
                        kh1_vita_presuse_gpu += pres;
                        ps_reset((u32)(d - tgt));
                        bk[0]++;
                        bk[1] += (u32)c->w * c->h;
                        bk[3] += (u32)(b1 - b0);
                        bk[5] += (u32)(sceKernelGetProcessTimeWide() - b1);
                        if (bgc)
                            bg_compare(s, d);
                        break;
                    }
                    kh1_vita_bg_no++;
                } else
                    kh1_vita_bg_cpu++;
                pal_after(d, "a blit"); /* #498 */
                bk[2] += !scene_done(s->used > d->used ? s->used : d->used);
                wait_scene(s->used > d->used ? s->used : d->used, 3);
                pres_wait(d, "a blit"); /* #510 */
                b2 = sceKernelGetProcessTimeWide();
                d->wver++;
                ps_reset((u32)(d - tgt)); /* (pendsame: the blit's rows are not followed) */
                for (y = 0; y < c->h; y++) {
                    u32 sx = k->x.sx, sy = k->x.sy + y;
                    if (sy >= s->h || c->dy + y >= d->h || sx >= s->w ||
                        c->dx >= d->w)
                        continue;
                    w = c->w;
                    if (sx + w > s->w)
                        w = s->w - sx;
                    if (c->dx + w > d->w)
                        w = d->w - c->dx;
                    memmove((u32 *)d->mem + (c->dy + y) * d->stride + c->dx,
                            (u32 *)s->mem + sy * s->stride + sx, w * 4);
                    px += w;
                }
                bk[0]++;
                bk[1] += px;
                bk[3] += (u32)(b1 - b0);
                bk[4] += (u32)(b2 - b1);
                bk[5] += (u32)(sceKernelGetProcessTimeWide() - b2);
                break;
            }
            case KH1_GXM_SET_PROGRAMS:
                part = 3;
                pk = c->pipe < rec.npipe ? &rec.pipe[c->pipe] : 0;
                vi = c->vert;
                prog = prog_sel = pk ? program_of(pk, vi, kh1_vita_fastfs > 0 && !c->exact ? (u32)kh1_vita_fastfs : 0u) : 0; /* (exact: gxmrec.h fragcut) */
                st(ST_PROGRAMS);
                break;
            case KH1_GXM_SET_TEXTURE: {
                u32 tlo = c->tex0_lo, thi = c->tex0_hi, w, h;
                const KH1Sampler *sm = k ? &k->d->sampler : 0;
                tex0_clamp(&tlo, &thi);
                w = 1u << (tlo >> 26 & 15);
                h = 1u << ((tlo >> 30 | thi << 2) & 15);
                part = 3;
                PC(PC_TEXOP);
                bound_texture = 0;
                view[0] = view[1] = 1;
                sampled = 0;
                using_pal_rb = 0;
                bound_pal = -1;
                bound_palp = 0;
                tm_why = TM_NONE; /* (texmiss: set below on each way out with nothing bound) */
                tm_lo = c->tex0_lo;
                tm_hi = c->tex0_hi;
                tm_slot = (u32)c->slot;
                rbt_way = c->src ? 1 : c->slot >= 0 && c->slot < KH1_TEXCACHE_SLOTS ? 2 : 3; /* (natrb-10) */
                rbt_pal = rbt_par = 0;
                if (c->src) {
                    Target *s =
                        c->src <= KH1_CMD_TARGETS ? &tgt[c->src - 1] : 0;
                    if (sm && (sm->u.tile || sm->v.tile))
                        kh1_vita_tile_target++; /* (regtile: a target has no tile texture; sampled whole) */
                    if (s && c->sreg) /* (shatlas: a region of the atlas) */
                        s = atlas_view(s, c->sreg - 1u);
                    if (!s || !s->mem) {
                        tm_why = TM_TARGET;
                        break;
                    }
                    pend_site = 3;
                    pend_flush(s);
                    st(ST_TEX_PEND);
                    if (c->wtex)
                        w = s->w;
                    if (s == cur && kh1_vita_snapgpu == 2) {
                        int ok;
                        scene_break();
                        ok = snapshot_gpu(s);
                        glBindFramebuffer(GL_FRAMEBUFFER, cur->fbo);
                        fence_scenes();
                        cur->used = ++scene_no; /* (the copy's scene ended cur's; the draws after it are a new one) */
                        cur->wused = cur->used;
                        if (!ok) {
                            tm_why = TM_SNAPSHOT;
                            break;
                        }
                        s = &snapshot;
                    } else if (s == cur && kh1_vita_snapgpu) {
                        scene_break();
                        glFlush(); /* the scene's draws stored before the next ones read them */
                        fence_scenes();
                        cur->used = ++scene_no;
                        cur->wused = cur->used;
                        kh1_vita_snap_gpu++;
                    } else if (s == cur) {
                        int ok = snapshot_of(s);
                        glBindFramebuffer(GL_FRAMEBUFFER, cur->fbo);
                        if (!ok) {
                            tm_why = TM_SNAPSHOT;
                            break;
                        }
                        s = &snapshot;
                    }
                    st(ST_TEX_SNAP);
                    bound_texture = s->texture;
                    {
                        f32 sc = s->sc > 0.0f ? s->sc : 1.0f;
                        view[0] = c->wtex ? 1.0f : (f32)w * sc / s->w;
                        view[1] = c->wtex == 2 ? 1.0f : (f32)h * sc / s->h; /* (2: bgkeep's copy, t over the target's own height) */
                    }
                    sampled = s;
                } else {
                    SceUInt64 tb = TB_T();
                    Texture *m = c->slot >= 0 && c->slot < KH1_TEXCACHE_SLOTS
                                     ? &tex[c->slot]
                                     : loose_texture(tlo, thi);
                    if (!(c->slot >= 0 && c->slot < KH1_TEXCACHE_SLOTS))
                        TB_ADD(0, tb);
                    if (!m || !m->id || m->lo != tlo || m->w != w ||
                        m->h != h) {
                        if (m && c->slot >= 0 && c->slot < KH1_TEXCACHE_SLOTS)
                            tm_why = !m->id ? TM_SLOT_EMPTY : TM_SLOT_OTHER;
                        break;
                    }
                    if (sm && (sm->u.tile || sm->v.tile)) {
                        tb = TB_T();
                        bound_texture = tile_texture(m, sm);
                        TB_ADD(4, tb);
                    } else
                        bound_texture = m->id;
                    if (!bound_texture) {
                        tm_why = TM_TILE;
                        break;
                    }
                    tb = TB_T();
                    glBindTexture(GL_TEXTURE_2D, bound_texture);
                    TB_ADD(6, tb);
                    if (kh1_texfmt_of(m->psm) >= KH1_TEXFMT_P8) {
                        void *p =
                            c->pslot >= 0 && (u32)c->pslot == pal_rb_slot
                                ? pal_rb
                            : c->pslot >= 0 && c->pslot < KH1_PALCACHE_SLOTS
                                ? pal[c->pslot]
                                : 0;
                        if (!p) {
                            bound_texture = 0;
                            tm_why = TM_PALETTE;
                            break;
                        }
                        using_pal_rb = p == pal_rb;
                        bound_rb = rb_idx;
                        if (!using_pal_rb)
                            bound_pal = c->pslot;
                        tb = TB_T();
                        bound_palp = p;
                        rbt_pal = 1;
                        vglTexturePalettePointer(GL_TEXTURE_2D, p);
                        TB_ADD(5, tb);
                    }
                }
                glBindTexture(GL_TEXTURE_2D, bound_texture);
                st(ST_TEX_BIND);
                {
                    u8 mode = (u8)(0x80 | (sm && sm->linear) | (sm && sm->u.addr != KH1_ADDR_CLAMP) << 1 |
                                   (sm && sm->v.addr != KH1_ADDR_CLAMP) << 2);
                    u32 e = bound_texture & (TEXP_N - 1);
                    if (kh1_b3870_dbg & 32) { /* (#272 diagnostic) */
                        tm_mode = mode;
                        if (sm) tm_smp = *sm;
                        else memset(&tm_smp, 0, sizeof tm_smp);
                    }
                    if (kh1_vita_texpcache && texp[e].id == bound_texture && texp[e].mode == mode) {
                        kh1_vita_texp_kept++;
                        break;
                    }
                    kh1_vita_texp_set++;
                    rbt_par = 1;
                    rep_ok = 0; /* (drawrep: the texture's parameters changed) */
                    PC(PC_TEXMODE);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mode & 1 ? GL_LINEAR : GL_NEAREST);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mode & 1 ? GL_LINEAR : GL_NEAREST);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, mode & 2 ? GL_REPEAT : GL_CLAMP_TO_EDGE);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, mode & 4 ? GL_REPEAT : GL_CLAMP_TO_EDGE);
                    texp[e].id = bound_texture;
                    texp[e].mode = mode;
                }
                st(ST_TEX_PARAM);
                break;
            }
            case KH1_GXM_SET_REGION:
                if (cur)
                    glScissor(c->sx0, c->sy0, c->sx1 - c->sx0, c->sy1 - c->sy0);
                ps_r[0] = c->sx0;
                ps_r[1] = c->sy0;
                ps_r[2] = c->sx1;
                ps_r[3] = c->sy1;
                ps_rdone = 0;
                break;
            case KH1_GXM_SET_UNIFORMS:
                u = (const f32 *)(ub + c->uoff);
                break;
            case KH1_GXM_DRAW: {
                GLuint texture = bound_texture;
                /* hudadd (above): an additive draw with no depth test */
                ha = kh1_vita_hudadd && pk && pk->blend && pk->eq == KH1_BEQ_ADD && pk->fs == KH1_BF_ONE &&
                     pk->fd == KH1_BF_ONE && pk->ztest == KH1_ZTST_ALWAYS;
                skip_why = 0;
                if (kh1_vita_blitsel >= 2 && cur) { /* (once a target and texture, until something is pended or flushed) */
                    u32 key = (u32)(cur - tgt) | (sampled ? (u32)(sampled - tgt) & 0xFFFF : 0xFFFF) << 8;
                    if (key != bl_key || pend_n != bl_key_n) {
                        bl_look(cur, "draw into it");
                        if (sampled)
                            bl_look(sampled, "draw that samples it");
                        bl_key = key;
                        bl_key_n = pend_n;
                    }
                }
                if (vi == KH1_VERT_PPP && kh1_b3870_dbg & 32) kh1_vita_ppp_n[0]++; /* (#270 diagnostic) */
                /* drawsplit: this draw sampled (its port part split at ds_at, kept only if it reaches the packed call) */
                int dsm = kh1_vita_drawsplit && ((++ds_ctr * 2654435761u) >> 29) == 0;
                SceUInt64 ds_t[5];
                u32 dk_s0 = kh1_vita_drawsplit ? dk_set() : 0;
                u32 stride = kh1_vertex_stride(vi),
                    offset = c->v0 * 32, q;
                if (ha) { /* hudadd: the first vertex as sent */
                    ha_col[0] = ha_col[1] = ha_col[2] = ha_col[3] = 0xEE;
                    ha_pos[0] = ha_pos[1] = ha_uv[0] = ha_uv[1] = -1.0f;
                    if (stride == 32 && (u64)offset + 32 <= r->vring.head) {
                        const KH1GpuVert *hv = (const KH1GpuVert *)(ring_data + offset);
                        memcpy(ha_col, hv->rgba, 4);
                        ha_pos[0] = hv->x;
                        ha_pos[1] = hv->y;
                        ha_uv[0] = hv->s;
                        ha_uv[1] = hv->t;
                    }
                }
                f32 texview[4];
                part = 3;
                /* pendsame: the blocks under the draw's scissor rectangle are no longer the words uploaded (once a
                 * rectangle, and again when a block of the target was written since) */
                if (cur && kh1_vita_pendsame != 3 && kh1_vita_upstamp != 3 && ps_nok[cur - tgt]) {
                    /* (pendunder: the bits of the target the draw keeps, a frame read's FBMSK) */
                    u32 keep = pk && !pk->blend && pk->shader.fetch == 2 && !pk->shader.setup && !c->stencil && !pk->stencil
                                   ? (u32)pk->shader.fbm[0] | (u32)pk->shader.fbm[1] << 8 | (u32)pk->shader.fbm[2] << 16 |
                                         (u32)pk->shader.fbm[3] << 24
                                   : 0;
                    if (!ps_rdone || ps_rnew != kh1_vita_pendsame_new || ps_rkeep != keep) {
                        ps_forget_rect((u32)(cur - tgt), cur, ps_r[0], ps_r[1], ps_r[2], ps_r[3], keep);
                        ps_rdone = 1;
                        ps_rnew = kh1_vita_pendsame_new;
                        ps_rkeep = keep;
                    }
                }
                if (!cur || !pk || !prog || !u || !xf) {
                    skip("draw state or shader");
                    break;
                }
                if (!c->nv || c->cls == KH1_PA_NONE)
                    break;
                if (kh1_vita_skipblend && cur->rt == KH1_RT_MAIN && (pk->blend || pk->shader.fetch == 1) &&
                    (kh1_vita_skipblend == 1 || (vi >= KH1_VERT_MAP && vi < KH1_VERT_VARIANTS))) {
                    kh1_vita_skipblend_n++; /* (diagnostic: the translucent draw not sent) */
                    break;
                }
                if (gp_sc) { /* (natra-8 gpuprobe class 8: the region back after the draw before) */
                    glScissor(ps_r[0], ps_r[1], ps_r[2] - ps_r[0], ps_r[3] - ps_r[1]);
                    gp_sc = 0;
                }
                if (kh1_vita_gpuprobe) { /* (natra-8 gpuprobe, above: the census, and the window's class left out) */
                    u32 gc = gp_class(cur, pk, k, vi);
                    kh1_vita_gp_n[gc][0]++;
                    kh1_vita_gp_n[gc][1] += c->nv;
                    if (gc >= KH1_GP_MAPOPAQUE && gc <= KH1_GP_GS) /* ([0] the map's, [1] the others': exact, fast,
                                                                     * direct form; a clamp / taps step on u or v) */
                        kh1_vita_gp_form[gc > KH1_GP_MAPBLEND][prog->key.fast < 3 ? prog->key.fast : 0]++,
                            kh1_vita_gp_form[gc > KH1_GP_MAPBLEND][3] += prog->key.su || prog->key.sv;
                    if (gc && gc == kh1_vita_gp_cls) {
                        kh1_vita_gp_cut[0]++;
                        kh1_vita_gp_cut[1] += c->nv;
                        break;
                    }
                    if (kh1_vita_gp_cls == KH1_GP_NODISCARD && vi >= KH1_VERT_NAT && !pk->blend && pk->shader.fetch != 1 &&
                        pk->shader.discard) {
                        kh1_vita_gp_cut[0]++; /* (class 7: counted as the draws drawn with no discard) */
                        kh1_vita_gp_cut[1] += c->nv;
                    }
                    if (kh1_vita_gp_cls == KH1_GP_MAPGEOM && gc >= KH1_GP_MAPOPAQUE && gc <= KH1_GP_MAPBLEND) {
                        glScissor(0, 0, 1, 1); /* (class 8: the map's geometry, no pixel) */
                        gp_sc = 1;
                        kh1_vita_gp_cut[0]++;
                        kh1_vita_gp_cut[1] += c->nv;
                    }
                }
                if (c->nmat > KH1_NAT_MATS ||
                    (!!c->nmat) != (vi >= KH1_VERT_NAT) ||
                    (k && k->mlo > c->nmat)) {
                    skip("matrix bounds");
                    break;
                }
                memcpy(texview, view, sizeof view);
                if (c->stencil == 2) {
                    int ok = snapshot_of(cur);
                    glBindFramebuffer(GL_FRAMEBUFFER, cur->fbo);
                    if (!ok) {
                        skip("DATE snapshot");
                        break;
                    }
                    texture = snapshot.texture;
                    texview[0] = texview[1] = 1;
                }
                if (pk->shader.tex && !texture) {
                    texmiss_skip();
                    break;
                }
                if (c->keep) { /* bgkeep's copy (keep 1) or a shadow chain's slot copy (keep 2, gxmrec.c shring): its six
                                * vertices go past the frame's own in the ring's copy */
                    const void *kv = c->keep == 2 ? (c->slot >= 0 && c->slot < SHR_MAX ? (const void *)kh1_gxm_shring_v[c->slot] : 0)
                                                  : (const void *)rec.keep.v;
                    if (!kv || c->nv != 6 || stride != 32 || (u64)offset < r->vring.head ||
                        (u64)offset + sizeof rec.keep.v > KH1_RING_VERTEX_BYTES) {
                        skip("vertex bounds");
                        break;
                    }
                    memcpy(ring_data + offset, kv, sizeof rec.keep.v);
                } else
                if (!(k && k->xv) &&
                    (u64)offset + (u64)c->nv * stride > r->vring.head) {
                    skip("vertex bounds");
                    break;
                }
                if (k && k->xi32 == 2 && (u64)k->xoff + (u64)c->nv * 4 > kh1_natjc_bytes) {
                    skip("index bounds");
                    break;
                }
                if (k && k->xi32 == 1 &&
                    (u64)offset + (u64)c->nv * 4 > r->vring.head) {
                    skip("index bounds");
                    break;
                }
                if (kh1_vita_passinfo) { /* #434 (passinfo): the draw by pass, its box and its texture's memory */
                    volatile u32 *pn = kh1_vita_pi_n[scene_rt];
                    u32 tm = 2, area = 0;
                    pn[PI_DRAWS]++;
                    pn[PI_BLEND] += pk->blend != 0;
                    pn[PI_FETCH] += pk->shader.fetch != 0;
                    pn[PI_DISCARD] += pk->shader.discard != 0;
                    pn[PI_TGTTEX] += c->stencil == 2 || (pk->shader.tex && sampled);
                    if (pk->shader.tex && texture) {
                        GLint b = 0;
                        const void *p = 0;
                        if (c->stencil == 2)
                            p = snapshot.mem;
                        else {
                            glGetIntegerv(GL_TEXTURE_BINDING_2D, &b);
                            if ((GLuint)b == texture)
                                p = vglGetTexDataPointer(GL_TEXTURE_2D);
                        }
                        tm = p ? (u32)pi_main(p) : 2;
                        pn[tm == 0 ? PI_TEXV : tm == 1 ? PI_TEXM : PI_TEXT]++;
                    }
                    if (vi >= KH1_VERT_NAT || c->nmat || (k && (k->xv || k->xi32)) || stride != 32)
                        pn[PI_NAT]++;
                    else {
                        const u8 *vb = c->keep ? ring_data + offset : vsrc + offset;
                        f32 x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
                        u32 v;
                        for (v = 0; v < c->nv; v++) {
                            const KH1GpuVert *gv = (const KH1GpuVert *)(const void *)(vb + v * 32);
                            x0 = gv->x < x0 ? gv->x : x0;
                            x1 = gv->x > x1 ? gv->x : x1;
                            y0 = gv->y < y0 ? gv->y : y0;
                            y1 = gv->y > y1 ? gv->y : y1;
                        }
                        x0 = x0 > (f32)ps_r[0] ? x0 : (f32)ps_r[0];
                        y0 = y0 > (f32)ps_r[1] ? y0 : (f32)ps_r[1];
                        x1 = x1 < (f32)ps_r[2] ? x1 : (f32)ps_r[2];
                        y1 = y1 < (f32)ps_r[3] ? y1 : (f32)ps_r[3];
                        if (x1 > x0 && y1 > y0)
                            area = (u32)((x1 - x0) * (y1 - y0));
                        kh1_vita_pi_px[scene_rt][0] += area;
                        if (pk->blend)
                            kh1_vita_pi_px[scene_rt][1] += area;
                        if (tm == 1)
                            kh1_vita_pi_px[scene_rt][2] += area;
                        if ((u64)area * 10 >= (u64)cur->w * cur->h * 9)
                            pn[PI_FULL]++;
                    }
                }
                /* A readback may have ended this pass; subsequent draws need a
                 * new fence epoch. */
                if (scene_done(cur->used))
                    cur->used = ++scene_no;
                cur->wused = cur->used;
                if (c->stencil == 2)
                    snapshot.used = scene_no;
                if (c->stencil != 2 && pk->shader.tex) {
                    if (sampled)
                        sampled->used = scene_no;
                    if (using_pal_rb) {
                        pal_rb_used = scene_no;
                        rb_used_g[bound_rb] = scene_no;
                    }
                    if (bound_pal >= 0)
                        pal_used[bound_pal] = scene_no;
                }
                rep_tc = dsm ? sceKernelGetProcessTimeWide() : 0; /* (the short path's split: its compare starts here) */
                if (kh1_vita_drawrep && rep_ok && k && k->xv && kh1_vita_vgldirect && !kh1_cmd_natvbcheck &&
                    pk == rep_pk && prog_sel == rep_psel && vi == rep_vi &&
                    ((texture == rep_tex && bound_palp == rep_palp) || (kh1_vita_drawrep >= 2 && texture)) &&
                    c->stencil == rep_stencil && c->stencil != 2 && (u32)zbound == rep_z && c->nmat == rep_nm &&
                    k->mlo == rep_mlo && k->xi32 == rep_xi32 && !memcmp(texview, rep_view, sizeof rep_view) &&
                    (u32)(c->nmat && c->cull ? (c->cull == KH1_NAT_CULL_CCW ? 1 : 2) : 0) == rep_cull &&
                    !memcmp(u, rep_u, sizeof rep_u) && !memcmp(xf, rep_xf, sizeof rep_xf) &&
                    (!c->nmat || !memcmp(ub + c->moff, rep_m, (c->nmat - k->mlo) * 64u))) {
                    GLuint ebo = k->xi32 == 2 ? join_vbo : k->xi32 ? ring_vbo : native_vbo;
                    u32 base = (u32)((const u8 *)k->xv - kh1_natvb_mem),
                        ioff = k->xi32 == 2 ? k->xoff : k->xi32 ? offset : (u32)((const u8 *)k->xi - kh1_natvb_mem);
                    SceUInt64 rt0 = dsm ? sceKernelGetProcessTimeWide() : 0;
                    int same = texture == rep_tex && bound_palp == rep_palp;
                    if (ebo == rep_ebo &&
                        (same ? vglDrawElementsPackedSameKH1(GL_TRIANGLES, c->nv, k->xi32 ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT,
                                                             ioff, base)
                              : vglDrawElementsPackedTexKH1(GL_TRIANGLES, c->nv, k->xi32 ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT,
                                                            ioff, base))) {
                        if (dsm) {
                            SceUInt64 te = sceKernelGetProcessTimeWide();
                            kh1_vita_rep_smp++;
                            kh1_vita_rep_us += (u32)(te - t);
                            /* (step 3's measure: [same / texture][0 the draw's bookkeeping before the compare, 1 the
                             * compare, 2 the fork's call], and their samples) */
                            kh1_vita_rep_split[!same][0] += (u32)(rep_tc - t);
                            kh1_vita_rep_split[!same][1] += (u32)(rt0 - rep_tc);
                            kh1_vita_rep_split[!same][2] += (u32)(te - rt0);
                            kh1_vita_rep_split_n[!same]++;
                        }
                        if (!same) { /* (drawrep=2: the texture rebound; the state otherwise the draw before's) */
                            kh1_vita_rep_tex++;
                            rep_tex = texture;
                            rep_palp = bound_palp;
                        }
                        kh1_vita_rep_n++;
                        kh1_vita_direct_draws++;
                        kh1_vita_natvb_draws++;
                        goto drawn;
                    }
                    kh1_vita_rep_no++;
                }
                if (dsm) ds_t[0] = sceKernelGetProcessTimeWide();
                prog = prog_sel;
                if (prog->fast == 2 && (texview[0] != 1.0f || texview[1] != 1.0f)) {
                    /* 0.0.97: a target sampled at another scale: the fast form's dependent read (u_gltex) */
                    Program *q1 = program_of(pk, vi, 1);
                    if (!q1) {
                        skip("draw state or shader");
                        break;
                    }
                    prog = q1;
                    kh1_vita_fastfs_scaled++;
                }
                kh1_vita_fastfs_draws[prog->fast]++;
                if (kh1_vita_shaderstat) {
                    prog->sdraws++;
                    prog->sverts += c->nv;
                    prog->smap += vi >= KH1_VERT_MAP && vi < KH1_VERT_VARIANTS;
                }
                st(ST_DRAW_CHECK);
                if (st_prog != prog->id) {
                    kh1_vita_ds_set[0]++;
                    glUseProgram(prog->id);
                    PC(PC_PROG);
                    if (!prog->samp_set) { /* GL keeps it: once a program */
                        glUniform1i(prog->sampler, 0);
                        prog->samp_set = 1;
                    }
                    st_prog = prog->id;
                    uni_dirty = 1; /* vitaGL copies the new program's uniforms at its first draw */
                }
                st(ST_DRAW_PROG);
                if (st_pk != pk || st_z != zbound) {
                    kh1_vita_ds_set[1]++;
                    pipeline(pk, zbound);
                    PC(PC_PIPE);
                    st_pk = pk;
                    st_z = zbound;
                }
                if (st_stencil != c->stencil) {
                    kh1_vita_ds_set[2]++;
                    stencil(c->stencil);
                    PC(PC_STENCIL);
                    st_stencil = c->stencil;
                }
                {
                    int cull = c->nmat && c->cull
                                   ? (c->cull == KH1_NAT_CULL_CCW ? 1 : 2)
                                   : 0;
                    if (st_cull != cull) {
                        kh1_vita_ds_set[3]++;
                        if (cull) {
                            glEnable(GL_CULL_FACE);
                            glCullFace(GL_BACK);
                            glFrontFace(cull == 1 ? GL_CCW : GL_CW);
                        } else
                            glDisable(GL_CULL_FACE);
                        st_cull = cull;
                        PC(PC_CULL);
                    }
                }
                if (dsm) ds_t[1] = sceKernelGetProcessTimeWide();
                st(ST_DRAW_PIPE);
                if (texture)
                    glBindTexture(GL_TEXTURE_2D, texture);
                st(ST_DRAW_TEXBIND);
                uni4(prog, 0, prog->view, texview);
                uni4(prog, 1, prog->xf, xf);
                uni4(prog, 2, prog->fxf, xf);
                /* (cmdptr: commands of one kept record share their uniform slot, so a draw whose slot is the one the
                 * program's u[0 .. 3] were last set from in this frame holds those values: nothing to compare) */
                if (kh1_cmd_cmdptr && kh1_vita_unidedup && prog->ulast == u && prog->ufr == gxm_frame_no &&
                    (prog->uok >> 3 & 15) == 15) {
                    kh1_vita_uni_kept += 4;
                    kh1_vita_uni_slotkept++;
                } else {
                    for (q = 0; q < 4; q++)
                        uni4(prog, 3 + q, prog->u[q], u + q * 4);
                    prog->ulast = u;
                    prog->ufr = gxm_frame_no;
                }
                if (dsm) ds_t[2] = sceKernelGetProcessTimeWide();
                st(ST_DRAW_UNI);
                if (c->nmat) {
                    u32 lo = k ? k->mlo : 0, nm = c->nmat > lo ? c->nmat - lo : 0,
                        want = nm >= 32 ? ~0u : ((1u << nm) - 1u) << lo;
                    const f32 *src = (const f32 *)(ub + c->moff);
                    int rbm = kh1_vita_rbmat && ((vi >= KH1_VERT_LIT && vi < KH1_VERT_MAP) ||
                                                 (vi >= KH1_VERT_SKIN5 && vi < KH1_VERT_PPP)); /* (natrb-11) */
                    if (rbm == 1 && kh1_vita_rbmat == 2 && kh1_vita_matdedup && prog->mlast && nm &&
                        lo + nm <= KH1_NAT_MATS) { /* (rbmat=2: the compare matdedup would make, counted) */
                        kh1_vita_rbm_n[1]++;
                        kh1_vita_rbm_n[2] += (prog->mvalid & want) == want && !memcmp(prog->mlast[lo], src, nm * 64u);
                    }
                    if (!rbm && kh1_vita_matdedup && prog->mlast && nm && lo + nm <= KH1_NAT_MATS &&
                        (prog->mvalid & want) == want && !memcmp(prog->mlast[lo], src, nm * 64u))
                        kh1_vita_mat_kept++, PC(PC_MAT_KEPT);
                    else {
                        if (!prog->um_ok[lo]) {
                            char name[32];
                            snprintf(name, sizeof name, "u_m[%u]", lo * 4);
                            prog->um[lo] = glGetUniformLocation(prog->id, name);
                            prog->um_ok[lo] = 1;
                        }
                        glUniform4fv(prog->um[lo], nm * 4, src);
                        uni_dirty = 1;
                        kh1_vita_mat_set++;
                        PC(PC_MAT_SET);
                        if (rbm) kh1_vita_rbm_n[0]++;
                        if (rbm && kh1_vita_rbmat == 1) { /* (natrb-11: the rows set without their copy: no longer
                                                           * known as kept; rbmat=2 keeps the copy for its compare) */
                            prog->mvalid &= ~want;
                        } else if (kh1_vita_matdedup && nm && lo + nm <= KH1_NAT_MATS) {
                            if (!prog->mlast)
                                prog->mlast = (f32 (*)[16])malloc(KH1_NAT_MATS * 64u);
                            if (prog->mlast) {
                                memcpy(prog->mlast[lo], src, nm * 64u);
                                prog->mvalid |= want;
                            }
                        }
                    }
                }
                if (uni_dirty) {
                    PC(PC_UNI_UP);
                    kh1_vita_uni_draws++;
                    uni_dirty = 0;
                }
                if (kh1_vita_unirows) {
                    if (c->nmat) {
                        u32 lo = k ? k->mlo : 0, nm = c->nmat > lo ? c->nmat - lo : 0;
                        /* The first upload of a range already resolved this
                         * location above.  Resolve defensively for a retained
                         * program/range as well. */
                        if (!prog->um_ok[lo]) {
                            char name[32];
                            snprintf(name, sizeof name, "u_m[%u]", lo * 4);
                            prog->um[lo] = glGetUniformLocation(prog->id, name);
                            prog->um_ok[lo] = 1;
                        }
                        vglVertexUniformRowsKH1(prog->um[lo], nm * 4);
                        kh1_vita_unirows_named++;
                    } else
                        vglVertexUniformRowsKH1(prog->xf, 1);
                }
                if (dsm) ds_t[3] = sceKernelGetProcessTimeWide();
                if (k && k->xv && kh1_cmd_natvbcheck)
                    vgl_natvbcheck(k, c, offset, vi, ub);
                st(ST_DRAW_MAT);
                if (vi == KH1_VERT_PPP && kh1_b3870_dbg & 32) kh1_vita_ppp_n[k && k->xv ? 1 : 2]++, kh1_vita_ppp_n[3] += c->nv; /* (#270 diagnostic) */
                if (vi == KH1_VERT_PPP && c->nmat >= 4 && kh1_b3870_dbg & 32) { /* (#270 diagnostic: the GL state of a type-2 (row 12.z) and a type-6 draw) */
                    const f32 *mm = (const f32 *)(const void *)(ub + c->moff);
                    int t2 = mm[12 * 4 + 2] != 0.0f;
                    char *o = kh1_vita_ppp_s[t2];
                    if (k && k->xv && k->xi && !k->xi32) { /* (#272: the draw's data against the payload's hash) */
                        u32 h0, h1 = kh1_b3870_dbg_hash((const u8 *)k->xv, k->xi, c->nv);
                        memcpy(&h0, &mm[51], 4);
                        kh1_vita_ppp_h[t2][h0 != h1]++;
                    }
                    snprintf(o, 640, "tex0 %08x%08x slot %d pal %p smp %p %s rt %u fbp %u %ux%u sc %d,%d..%d,%d stencil %u tex %u nv %u cull %u xi32 %u xv %p xi %p kz %g m13 %g %g %g %g",
                             (unsigned)tm_hi, (unsigned)tm_lo, (int)tm_slot, bound_palp, (void *)sampled, kh1_pipekey_str(pk), cur ? cur->rt : 99u, cur ? cur->fbp : 0u, cur ? cur->w : 0u, cur ? cur->h : 0u,
                             ps_r[0], ps_r[1], ps_r[2], ps_r[3], (u32)c->stencil, (u32)texture, c->nv, (u32)c->cull, k ? (u32)k->xi32 : 99u, k ? (const void *)k->xv : 0, k ? (const void *)k->xi : 0, (double)mm[39],
                             (double)mm[52], (double)mm[53], (double)mm[54], (double)mm[55]);
                    { size_t l = strlen(o); kh1_vita_dbg_palp = (void *)bound_palp; if (l < 620) smp_str(o + l, (int)(640 - l), tm_mode, &tm_smp); } /* (#272) */
                }
                if (kh1_b3870_dbg & 32 && vi != KH1_VERT_PPP && !(k && k->xv) && !c->nmat && stride == 32 && (tm_hi == 5 || tm_hi == 6) &&
                    (tm_lo & 0x00fff000u) == 0x00313000u && pk->shader.tex && !pk->shader.fst && (u64)offset + (u64)c->nv * 32 <= r->vring.head) {
                    /* (#272 diagnostic: the GS path's draw of a pedestal type-2 TEX0, its S / Q, T / Q and Q ranges) */
                    const KH1GpuVert *gv = (const KH1GpuVert *)(const void *)(ring_data + offset);
                    f32 b[6] = {1e30f, -1e30f, 1e30f, -1e30f, 1e30f, -1e30f}, xb[6] = {1e30f, -1e30f, 1e30f, -1e30f, 1e30f, -1e30f};
                    u32 j, l;
                    char *o = kh1_vita_ppp_s[2];
                    for (j = 0; j < c->nv; j++) {
                        f32 q = gv[j].q != 0.0f ? gv[j].q : 1e-30f, ss = gv[j].s / q, tt = gv[j].t / q;
                        b[0] = ss < b[0] ? ss : b[0], b[1] = ss > b[1] ? ss : b[1];
                        b[2] = tt < b[2] ? tt : b[2], b[3] = tt > b[3] ? tt : b[3];
                        b[4] = gv[j].q < b[4] ? gv[j].q : b[4], b[5] = gv[j].q > b[5] ? gv[j].q : b[5];
                        xb[0] = gv[j].x < xb[0] ? gv[j].x : xb[0], xb[1] = gv[j].x > xb[1] ? gv[j].x : xb[1];
                        xb[2] = gv[j].y < xb[2] ? gv[j].y : xb[2], xb[3] = gv[j].y > xb[3] ? gv[j].y : xb[3];
                        xb[4] = gv[j].z < xb[4] ? gv[j].z : xb[4], xb[5] = gv[j].z > xb[5] ? gv[j].z : xb[5];
                    }
                    l = (u32)snprintf(o, 640, "tex0 %08x%08x slot %d vi %u %s nv %u s %g..%g t %g..%g q %g..%g v0 s%g t%g q%g rgba %02x%02x%02x%02x view %g %g x %g..%g y %g..%g z %g..%g rt %u fbp %u %ux%u sc %d,%d..%d,%d ",
                                      (unsigned)tm_hi, (unsigned)tm_lo, (int)tm_slot, vi, kh1_pipekey_str(pk), c->nv,
                                      (double)b[0], (double)b[1], (double)b[2], (double)b[3], (double)b[4], (double)b[5],
                                      (double)gv[0].s, (double)gv[0].t, (double)gv[0].q, gv[0].rgba[0], gv[0].rgba[1],
                                      gv[0].rgba[2], gv[0].rgba[3], (double)texview[0], (double)texview[1], (double)xb[0], (double)xb[1],
                                      (double)xb[2], (double)xb[3], (double)xb[4], (double)xb[5], cur ? cur->rt : 99u,
                                      cur ? cur->fbp : 0u, cur ? cur->w : 0u, cur ? cur->h : 0u, ps_r[0], ps_r[1], ps_r[2], ps_r[3]);
                    kh1_vita_dbg_palp = (void *)bound_palp;
                    if (l < 620) smp_str(o + l, (int)(640 - l), tm_mode, &tm_smp);
                }
                if (k && k->xv) {
                    GLuint ebo = k->xi32 == 2 ? join_vbo : k->xi32 ? ring_vbo : native_vbo;
                    u32 base = (u32)((const u8 *)k->xv - kh1_natvb_mem),
                        ioff = k->xi32 == 2 ? k->xoff : k->xi32 ? offset : (u32)((const u8 *)k->xi - kh1_natvb_mem);
                    GLenum itype = k->xi32 ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT;
                    int done = 0;
                    if (kh1_vita_vgldirect) {
                        /* 0.0.66 (the fork's vglDrawElementsPackedKH1): the attributes set once at base 0, the entry's
                         * place passed with the draw: one stream, no attribute call a draw */
                        attributes(vi, 0, native_vbo);
                        if (!kh1_vita_attrcache || st_ebo != ebo) {
                            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
                            st_ebo = ebo;
                        }
                        st(ST_DRAW_ATTR);
                        if (dsm) {
                            /* 2026-11-13 (drawsplit=1): the port's part of the draw (from the command's start), split
                             * at ds_t, then the fork's call (its phases: vgl_kh1_split_us) */
                            SceUInt64 t1 = sceKernelGetProcessTimeWide(), t2;
                            done = vglDrawElementsPackedKH1(GL_TRIANGLES, c->nv, itype, ioff, base);
                            t2 = sceKernelGetProcessTimeWide();
                            kh1_vita_ds_n++;
                            kh1_vita_ds_prep_us += (u32)(t1 - t);
                            kh1_vita_ds_call_us += (u32)(t2 - t1);
                            kh1_vita_ds_part[0] += (u32)(ds_t[0] - t);
                            kh1_vita_ds_part[1] += (u32)(ds_t[1] - ds_t[0]);
                            kh1_vita_ds_part[2] += (u32)(ds_t[2] - ds_t[1]);
                            kh1_vita_ds_part[3] += (u32)(ds_t[3] - ds_t[2]);
                            kh1_vita_ds_part[4] += (u32)(t1 - ds_t[3]);
                            {
                                u32 dk = vi >= KH1_VERT_MAP && vi < KH1_VERT_VARIANTS ? 0
                                         : k->xi32 == 2 && k->xkeep == KH1_KEEP_JC ? 0 : 1;
                                kh1_vita_dk_smp[dk]++;
                                kh1_vita_dk_port[dk] += (u32)(t1 - t);
                                kh1_vita_dk_call[dk] += (u32)(t2 - t1);
                            }
                        } else
                            done = vglDrawElementsPackedKH1(GL_TRIANGLES, c->nv, itype, ioff, base);
                        if (done)
                            kh1_vita_direct_draws++;
                        else
                            kh1_vita_direct_fall++;
                        rep_ok = done && kh1_vita_drawrep && c->stencil != 2;
                        if (rep_ok) { /* (drawrep: this draw's state, for the next) */
                            rep_pk = pk;
                            rep_psel = prog_sel;
                            rep_vi = vi;
                            rep_tex = texture;
                            rep_palp = bound_palp;
                            rep_stencil = c->stencil;
                            rep_z = (u32)zbound;
                            rep_nm = c->nmat;
                            rep_mlo = k->mlo;
                            rep_xi32 = k->xi32;
                            rep_ebo = ebo;
                            memcpy(rep_view, texview, sizeof rep_view);
                            rep_cull = (u32)(c->nmat && c->cull ? (c->cull == KH1_NAT_CULL_CCW ? 1 : 2) : 0);
                            memcpy(rep_u, u, sizeof rep_u);
                            memcpy(rep_xf, xf, sizeof rep_xf);
                            if (c->nmat) memcpy(rep_m, ub + c->moff, (c->nmat - k->mlo) * 64u);
                        }
                    }
                    if (!done) {
                        rep_ok = 0;
                        attributes(vi, base, native_vbo);
                        if (!kh1_vita_attrcache || st_ebo != ebo) {
                            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
                            st_ebo = ebo;
                        }
                        glDrawElements(GL_TRIANGLES, c->nv, itype, (const void *)ioff);
                    }
                    kh1_vita_natvb_draws++;
                    st(first_draw ? ST_DRAW_FIRST : ST_DRAW_NAT);
                } else {
                    /* a 32-byte vertex's ring offset is its first vertex */
                    int first = kh1_vita_attrcache && stride == 32;
                    rep_ok = 0;
                    attributes(vi, first ? 0 : offset, ring_vbo);
                    if (!kh1_vita_attrcache || st_ebo != 0) {
                        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
                        st_ebo = 0;
                    }
                    st(ST_DRAW_ATTR);
                    glDrawArrays(c->cls == KH1_PA_LINES    ? GL_LINES
                                 : c->cls == KH1_PA_POINTS ? GL_POINTS
                                                           : GL_TRIANGLES,
                                 first ? (GLint)c->v0 : 0, c->nv);
                    st(first_draw ? ST_DRAW_FIRST : ST_DRAW_RING);
                }
            drawn:
                if (gp_sc) { /* (natra-8 gpuprobe class 8: the region back) */
                    glScissor(ps_r[0], ps_r[1], ps_r[2] - ps_r[0], ps_r[3] - ps_r[1]);
                    gp_sc = 0;
                }
                draws++;
                kh1_vita_ds_kind[!(k && k->xv) ? 2 : vi >= KH1_VERT_MAP && vi < KH1_VERT_VARIANTS ? 0 : 1]++;
                if (kh1_vita_drawsplit) {
                    u32 dk = !(k && k->xv) ? 2
                             : (vi >= KH1_VERT_MAP && vi < KH1_VERT_VARIANTS) || (k->xi32 == 2 && k->xkeep == KH1_KEEP_JC) ? 0
                                                                                                                      : 1;
                    kh1_vita_dk_n[dk]++;
                    kh1_vita_dk_rep[dk] += dk_set() == dk_s0 && texture == dk_tex;
                    kh1_vita_dk_texonly[dk] += dk_set() == dk_s0 && texture != dk_tex; /* (only the texture changed) */
                    dk_tex = texture;
                }
                PC(PC_DRAWS);
                kh1_vita_pc[st_pass][PC_VERTS] += c->nv;
                drew = 1;
                cur->ndraw++;
                kh1_vita_rt_draws[scene_rt]++;
                break;
            }
            default:
                skip("unknown recorder operation");
                break;
        }
        if (c->op != KH1_GXM_DRAW && c->op != KH1_GXM_SET_UNIFORMS) st(ST_OTHER);
        if (ha && c->op == KH1_GXM_DRAW) { /* hudadd (above) */
            kh1_vita_hudadd_n[0]++;
            kh1_vita_hudadd_n[drew ? 1 : 2]++;
            if (!ha_tex0) ha_tex0 = bound_texture;
            if (kh1_hud_counter_starts != ha_arm_seen) { /* a munny pickup: log what follows */
                ha_arm_seen = kh1_hud_counter_starts;
                if (ha_arms < HUDADD_ARMS) {
                    ha_arms++;
                    ha_armed = HUDADD_LOG;
                    kh1_vita_log("kh1-vgl: hudadd: frame %u: munny counter start %u: the next %u additive draws\n", frames,
                                 ha_arm_seen, HUDADD_LOG);
                }
            }
            /* 2026-12-13: 4 of the first texture's (the title's glow, one a frame), then HUDADD_LOG of any other;
             * after a counter start, HUDADD_LOG of any texture */
            if (ha_armed && drew && bound_texture) hudadd_dump(bound_texture, bound_palp);
            if (ha_armed || (bound_texture == ha_tex0 ? ha_logged < 4 : ha_other < HUDADD_LOG)) {
                if (ha_armed) ha_armed--;
                else if (bound_texture == ha_tex0) ha_logged++;
                else ha_other++;
                kh1_vita_log("kh1-vgl: hudadd:   tex0 %08x%08x slot %d palette %d texmiss %u, first vertex uv %.3f %.3f\n",
                             tm_hi, tm_lo, (s32)tm_slot, (int)bound_pal, tm_why, ha_uv[0], ha_uv[1]);
                kh1_vita_log("kh1-vgl: hudadd: frame %u: %s; %u vertices, class %u, target %s rt %u %u x %u, scissor %d %d "
                             "%d %d, texture %u, program %s, colour mask %x, first vertex %.0f %.0f rgba %02x %02x %02x %02x | "
                             "%s\n",
                             frames, drew ? "drawn" : skip_why ? skip_why : "left out (no vertices, skipblend or a probe)",
                             c->nv, c->cls, cur ? "bound" : "none", cur ? cur->rt : 0u, cur ? cur->w : 0u, cur ? cur->h : 0u,
                             ps_r[0], ps_r[1], ps_r[2], ps_r[3], (u32)bound_texture,
                             !prog ? "none" : prog->fast == 2 ? "fast, direct" : prog->fast ? "fast" : "exact",
                             pk ? (u32)pk->mask : 0u, ha_pos[0], ha_pos[1], ha_col[0], ha_col[1], ha_col[2], ha_col[3],
                             pk ? kh1_pipekey_str(pk) : "no pipeline");
            }
        }
        ha = 0;
        if (ps_owed_n && c->op == KH1_GXM_DRAW) { /* pendunder: the draw the blocks were left out for */
            if (drew)
                ps_owed_n = 0;
            else
                ps_pay();
        }
        if (!op_scale) { /* (natrb-11: an op not timed: only the counts and the first draw's mark) */
            if (drew && first_draw) first_draw = 0;
            if (c->op < KH1_GXM_OPS) kh1_vita_op_n[c->op]++;
            if (((vi >= KH1_VERT_LIT && vi < KH1_VERT_MAP) || (vi >= KH1_VERT_SKIN5 && vi < KH1_VERT_PPP)) &&
                c->op < KH1_GXM_OPS) {
                kh1_vita_rbs_n[c->op]++;
                if (c->op == KH1_GXM_SET_TEXTURE) {
                    kh1_vita_rbt_n[bound_texture ? rbt_way : 0]++;
                    kh1_vita_rbt_n[4] += rbt_pal;
                    kh1_vita_rbt_n[5] += rbt_par;
                }
            }
        } else {
            u32 dt = (u32)(sceKernelGetProcessTimeWide() - t) * op_scale;
            kh1_vita_us_part[part] += dt;
            if (drew && first_draw) {
                kh1_vita_rt_first_us[scene_rt] += dt;
                first_draw = 0;
            }
            if (c->op < KH1_GXM_OPS) {
                kh1_vita_op_us[c->op] += dt;
                kh1_vita_op_n[c->op]++;
            }
            /* 2026-12-02 (docs/native-rb.md step 1, rbprof): the submit's draws, uniforms and program sets in natobj's
             * vertex forms (the lit variants and the five-bone skinned ones; P12's lit entries count here too) */
            if (((vi >= KH1_VERT_LIT && vi < KH1_VERT_MAP) || (vi >= KH1_VERT_SKIN5 && vi < KH1_VERT_PPP)) &&
                c->op < KH1_GXM_OPS) { /* (natrb-4: by gxmrec.h's op) */
                kh1_vita_rbs_us[c->op] += dt;
                kh1_vita_rbs_n[c->op]++;
                if (c->op == KH1_GXM_SET_TEXTURE) { /* (natrb-10: by its way) */
                    u32 w = bound_texture ? rbt_way : 0;
                    kh1_vita_rbt_n[w]++;
                    kh1_vita_rbt_us[w] += dt;
                    kh1_vita_rbt_n[4] += rbt_pal;
                    kh1_vita_rbt_n[5] += rbt_par;
                }
            }
        }
        kh1_profile_flow_end(flow_role,command_flow);
    }
    st_mark();
    st_pass = 8;
    if (display >= 0 && tgt[display].pend) {
        pend_site = 9;
        pend_flush(&tgt[display]);
    }
    if (kh1_vita_pendlazy == 1 || kh1_vita_pendlazy == 2) /* #482 */
        pend_flush_old();
    if (display >= 0)
        bl_look(&tgt[display], "present");
    glFlush();
    fence_scenes();
    frame_last[1] = frame_last[0];
    frame_last[0] = scene_no;
    frame_seq[1] = frame_seq[0];
    frame_seq[0] = r->xseq;
    st(ST_TAIL);
    frames++;
    pk_save_tick();
    if (kh1_vita_progfresh > 0 && !pf_salt && frames >= (u32)kh1_vita_progfresh) {
        pf_salt = (u32)kh1_vita_progfresh;
        prog_floor = program_count;
        frag_floor = fragment_count;
        kh1_vita_log("kh1-vgl: progfresh=%d: frame %u: %u programs and %u fragment shaders left behind; every program "
                     "drawn from here is built again from a new source\n", kh1_vita_progfresh, frames, prog_floor,
                     frag_floor);
    }
    kh1_vita_us_gpu += (u32)(sceKernelGetProcessTimeWide() - started);
    kh1_vgl_unlock();
}
void kh1_vita_gxm_frame(const KH1CmdRec *r) {
    Kh1ProfileFlow flow=kh1_profile_flow_begin(3);
    kh1_vita_gxm_frame_in(r);
    kh1_profile_flow_end(3,flow);
}
void kh1_vita_gxm_latch(void) {
    static unsigned picture;
    Target *d;
    u32 y;
    kh1_vgl_lock();
    d = display >= 0 ? &tgt[display] : 0;
    if (d && d->mem) {
        if (kh1_vgl_should_sample(++picture)) {
            finish_at(0);
            kh1_vgl_sample_rgb("game target", picture, d->mem, d->w, d->h,
                               d->stride);
        }
        if (kh1_vita_present_direct)
            fresh = 1;
        else {
            finish_at(0);
            if (target_make(&shown, d->rt, d->w, d->h)) {
                for (y = 0; y < d->h; y++)
                    memcpy(shown.mem + y * shown.stride * 4,
                           d->mem + y * d->stride * 4, d->w * 4);
                fresh = 1;
            }
        }
    }
    kh1_vgl_unlock();
}
int kh1_vita_gxm_fresh(void) { return fresh || display < 0; }
int kh1_vita_gxm_present(f32 x, f32 y, f32 w, f32 h) {
    Target *d = !kh1_vita_present_direct && shown.mem ? &shown
                : display >= 0                        ? &tgt[display]
                                                      : 0;
    if (!ready || !d || !d->mem)
        return 0;
    kh1_vgl_ui_quad(d->texture, x, y, w, h, 0, 0, 1, 1, 0xffffffffu, 1);
    pres_new = d; /* #510 */
    fresh = 0;
    return 1;
}
int kh1_vita_gxm_ready(void) { return ready; }
const void *kh1_vita_gxm_target(u32 rt, u32 *w, u32 *h, u32 *stride) {
    s32 i;
    for (i = KH1_CMD_TARGETS - 1; i >= 0; i--)
        if (tgt[i].mem && tgt[i].drawn && tgt[i].rt == rt) {
            if (tgt[i].pend) {
                pend_site = 8;
                pend_flush(&tgt[i]);
            }
            bl_look(&tgt[i], "target read");
            finish_at(2);
            *w = tgt[i].w;
            *h = tgt[i].h;
            *stride = tgt[i].stride;
            return tgt[i].mem;
        }
    return 0;
}
/* 0.0.72 (main.c's gs_store, the field menu's background): a GS store's w x h
 * at (x, y) of target ti (the recorder's index; x, y relative to its first
 * page) read back from the target's pixels into dst in the PS2's packed CT32
 * (4 bytes a pixel) or CT24 (3) layout, the GPU done with every scene first.
 * The pixel a GS word lands on is pend_write's (the uploads'), times the
 * target's scale, so a store loaded back puts the same pixels where they were.
 * 1 when read; 0 (dst untouched) when the target holds no drawn pixels.
 * Wide screen (2026-11-11, vita-build.md "Wide screen"): vw is the target's
 * view width in GS pixels when its last pass had the view's margin (cmdbuf.c
 * tsw; 0 none) and gw its GS width (SBW x 64).  Its texel 0 is then the view's
 * left edge, not canvas 0: a store of the whole GS width (the fade's and the
 * room change's held frame, capture.c / screen.c, 512 x 384; the menu's
 * half-size capture, 256 x 192) gets the whole view squeezed into its w
 * columns (each the box average of the texels it covers), which the
 * full-screen packets draw back stretched to the view (cmdbuf.c's KH1Cmd.sk);
 * a narrower store reads the canvas's pixels (texel x + the margin) */
static u32 store_box(const Target *t, u32 ty, f32 a, f32 b) {
    const u32 *row = (const u32 *)t->mem + ty * t->stride;
    f32 acc[4] = { 0.0f, 0.0f, 0.0f, 0.0f }, wsum = 0.0f;
    u32 x = (u32)a, k, g;
    for (; (f32)x < b && x < t->w; x++) {
        f32 lo = (f32)x > a ? (f32)x : a, hi = (f32)(x + 1) < b ? (f32)(x + 1) : b, wt = hi - lo;
        if (wt <= 0.0f) continue;
        g = row[x];
        for (k = 0; k < 4; k++) acc[k] += wt * (f32)(g >> k * 8 & 0xFF);
        wsum += wt;
    }
    if (wsum <= 0.0f) return 0;
    for (g = 0, k = 0; k < 4; k++) g |= (u32)(acc[k] / wsum + 0.5f) << k * 8;
    return g;
}
/* the old loop (config gsstore=0, and gsstorechk=1's reference): every texel read from the target in CDRAM */
static void store_slow(const Target *t, u32 n, u32 x, u32 y, u32 w, u32 h, f32 sc, f32 ox, f32 kx, u8 *dst) {
    u32 i, j;
    for (j = 0; j < h; j++) {
        u32 ty = (u32)((y + j) * sc);
        for (i = 0; i < w; i++) {
            u32 tx = (u32)(((f32)(x + i) + ox) * sc), g = 0, v, k;
            if (kx > 0.0f) {
                if (ty < t->h) g = store_box(t, ty, (f32)i * kx, (f32)(i + 1) * kx);
            } else if (tx < t->w && ty < t->h) {
                g = ((const u32 *)t->mem)[ty * t->stride + tx];
            }
            v = (g & 0xFFFFFF) | kh1_blend_load_alpha(g >> 24) << 24;
            for (k = 0; k < n; k++)
                *dst++ = (u8)(v >> k * 8);
        }
    }
}
/* 2026-11-16 (config gsstore=, default 1; docs/gs-store-readback.md): 1, the store from a cached copy of the rows it
 * reads with the columns' weights planned once (gsstore.h), the same bytes; 0, the old loop.  gsstorechk=1 (off by
 * default) also runs the old loop into a second buffer and counts the stores whose bytes differ.  The last store's
 * times: [0] the wait for the GPU (finish_at), [1] the read, [2] gsstorechk's old loop.
 * 2026-11-18 (#140): gsstoredma=1 (the default) moves the rows out of the target (CDRAM, uncached for the CPU) into
 * cached RAM with the DMA controller (sceDmacMemcpy), a block of rows at a time (gsstore.h kh1_gsst_store_blocks);
 * 0, the CPU's NEON row copy (2026-11-16).  gsstoresplit=1 (off by default) times the copy and the averaging apart:
 * kh1_vita_store_split, the last store's copy us, average us, blocks copied, blocks the CPU copied */
int kh1_vita_gsstore = 1, kh1_vita_gsstorechk, kh1_vita_gsstoredma = 1, kh1_vita_gsstoresplit;
volatile u32 kh1_vita_store_us[3], kh1_vita_store_fast, kh1_vita_store_chk, kh1_vita_store_bad;
volatile u32 kh1_vita_store_split[4], kh1_vita_store_dma;
static KH1GsstPlan *gsst_plan;
static u32 *gsst_buf, gsst_cap;
#define GSST_BLOCK_BYTES (256u * 1024u) /* the DMA's block: ~64 rows of a 1024-texel stride, ~9 copies a store */
static u32 gsst_clock(void) { return (u32)sceKernelGetProcessTimeWide(); }
/* the DMA controller's copy, as vitaGL's vgl_memcpy takes it (mem_utils.h): blocks of 8 KB and more between user
 * addresses below 0x81000000; sceDmacMemcpy keeps the CPU's caches of both ranges in step (gsstorechk=1 checks the
 * bytes on the console) */
static int gsst_dmac(void *dst, const void *src, u32 bytes) {
    if (bytes < 0x2000u || (u32)(unsigned long)src >= 0x81000000u || (u32)(unsigned long)dst >= 0x81000000u)
        return 0;
    return sceDmacMemcpy(dst, src, bytes) >= 0;
}
static int store_fast(const Target *t, u32 n, u32 x, u32 y, u32 w, u32 h, f32 sc, f32 ox, f32 kx, u8 *dst) {
    KH1GsstSplit sp;
    u32 need, span;
    if (!gsst_plan && !(gsst_plan = malloc(sizeof *gsst_plan)))
        return 0;
    if (!kh1_gsst_plan(gsst_plan, t->w, x, w, sc, ox, kx, kh1_blend_load_alpha))
        return 0;
    span = gsst_plan->hi - gsst_plan->lo;
    need = span + 16;
    if (kh1_vita_gsstoredma && need < GSST_BLOCK_BYTES / 4)
        need = GSST_BLOCK_BYTES / 4;
    if (need > gsst_cap) {
        u32 *b = memalign(64, need * 4);
        if (!b)
            return 0;
        free(gsst_buf);
        gsst_buf = b;
        gsst_cap = need;
    }
    memset(&sp, 0, sizeof sp);
    sp.clk = kh1_vita_gsstoresplit ? gsst_clock : 0;
    if (kh1_vita_gsstoredma) {
        kh1_gsst_store_blocks(gsst_plan, (const u32 *)t->mem, t->stride, t->h, sc, y, h, n, dst, gsst_buf, gsst_cap,
                              gsst_dmac, &sp);
        kh1_vita_store_dma++;
    } else {
        kh1_gsst_store(gsst_plan, (const u32 *)t->mem, t->stride, t->h, sc, y, h, n, dst, gsst_buf, &sp);
    }
    kh1_vita_store_split[0] = sp.copy_us;
    kh1_vita_store_split[1] = sp.avg_us;
    kh1_vita_store_split[2] = sp.blocks;
    kh1_vita_store_split[3] = sp.cpu;
    return 1;
}
int kh1_vita_gxm_store(u32 ti, u32 psm, u32 x, u32 y, u32 w, u32 h, f32 vw, u32 gw, u8 *dst) {
    Target *t;
    u32 n = psm == KH1_PSMCT24 ? 3 : 4, t0, t1;
    f32 sc, ox = 0.0f, kx = 0.0f;
    if (ti >= KH1_CMD_TARGETS || (psm != KH1_PSMCT32 && psm != KH1_PSMCT24))
        return 0;
    kh1_vgl_lock();
    t = &tgt[ti];
    if (!t->mem || !t->drawn) {
        kh1_vgl_unlock();
        return 0;
    }
    t0 = (u32)sceKernelGetProcessTimeWide();
    if (t->pend) {
        pend_site = 7;
        pend_flush(t);
    }
    bl_look(t, "store");
    finish_at(2);
    t1 = (u32)sceKernelGetProcessTimeWide();
    kh1_vita_store_us[0] = t1 - t0;
    sc = t->sc > 0.0f ? t->sc : 1.0f;
    if (gw && vw > (f32)gw) {
        if (x == 0 && w == gw) kx = vw / (f32)gw * sc; /* the view squeezed: target texels a column */
        else ox = (vw - (f32)gw) * 0.5f;              /* the canvas's pixels */
    }
    kh1_vita_store_split[0] = kh1_vita_store_split[1] = kh1_vita_store_split[2] = kh1_vita_store_split[3] = 0;
    if (kh1_vita_gsstore && store_fast(t, n, x, y, w, h, sc, ox, kx, dst))
        kh1_vita_store_fast++;
    else
        store_slow(t, n, x, y, w, h, sc, ox, kx, dst);
    t0 = (u32)sceKernelGetProcessTimeWide();
    kh1_vita_store_us[1] = t0 - t1;
    kh1_vita_store_us[2] = 0;
    if (kh1_vita_gsstorechk) {
        u8 *ref = malloc(w * h * n);
        if (ref) {
            store_slow(t, n, x, y, w, h, sc, ox, kx, ref);
            kh1_vita_store_chk++;
            if (memcmp(ref, dst, w * h * n))
                kh1_vita_store_bad++;
            free(ref);
        }
        kh1_vita_store_us[2] = (u32)sceKernelGetProcessTimeWide() - t0;
    }
    kh1_vgl_unlock();
    return 1;
}
void kh1_vita_gxm_stats(u32 *f, u32 *d, u32 *s, u32 *sc) {
    *f = frames;
    *d = draws;
    *s = skipped;
    *sc = scenes;
}
int kh1_vita_gxm_init(void) {
    u32 i;
    kh1_vita_log("kh1-vgl: backend vitaGL, all 12 recorder operations enabled; "
                 "legacy GXM renderer excluded\n");
    if (kh1_vita_shadertest)
        kh1_vita_log("kh1-vgl: shadertest ignored under vitaGL\n");
    if (kh1_vita_shacc_ext != 1)
        kh1_vita_log("kh1-vgl: shacc_ext ignored under vitaGL\n");
    if (kh1_vita_shacc_restart)
        kh1_vita_log("kh1-vgl: shacc_restart ignored under vitaGL\n");
    for (i = 0; i < KH1_VERT_LIT; i++) {
        if (!kh1_shader_vert_cg(i, shader_text, sizeof shader_text))
            return -1;
        vertex_shader[i] = compile_shader(GL_CG_VERTEX_SHADER_EXT, shader_text);
        if (!vertex_shader[i])
            return -1;
    }
    kh1_vita_gxm_native_ok = kh1_vita_gxm_skin_ok = 1;
    /* 0.0.42: the lit variants (natvb12) on their own: one that does not compile turns natvb12 off, not the renderer */
    kh1_vita_gxm_lit_ok = 1;
    for (i = KH1_VERT_LIT; i < KH1_VERT_MAP && kh1_vita_gxm_lit_ok; i++)
        if (!kh1_shader_vert_cg(i, shader_text, sizeof shader_text) ||
            !(vertex_shader[i] = compile_shader(GL_CG_VERTEX_SHADER_EXT, shader_text))) {
            kh1_vita_log("kh1-vgl: lit vertex shader %u (%s) unavailable: natvb12 is off\n", i, kh1_vertkey_str(i));
            kh1_vita_gxm_lit_ok = 0;
        }
    /* 0.0.45: the map variants (natvb3) the same way */
    kh1_vita_gxm_map_ok = 1;
    for (i = KH1_VERT_MAP; i < KH1_VERT_SKIN5 && kh1_vita_gxm_map_ok; i++)
        if (!kh1_shader_vert_cg(i, shader_text, sizeof shader_text) ||
            !(vertex_shader[i] = compile_shader(GL_CG_VERTEX_SHADER_EXT, shader_text))) {
            kh1_vita_log("kh1-vgl: map vertex shader %u (%s) unavailable: natvb3 is off\n", i, kh1_vertkey_str(i));
            kh1_vita_gxm_map_ok = 0;
        }
    /* 2026-11-12: the five-bone skinned variants (natvb13b5) the same way */
    kh1_vita_gxm_sk5_ok = 1;
    for (i = KH1_VERT_SKIN5; i < KH1_VERT_PPP && kh1_vita_gxm_sk5_ok; i++)
        if (!kh1_shader_vert_cg(i, shader_text, sizeof shader_text) ||
            !(vertex_shader[i] = compile_shader(GL_CG_VERTEX_SHADER_EXT, shader_text))) {
            kh1_vita_log("kh1-vgl: five-bone vertex shader %u (%s) unavailable: natvb13b5 is off\n", i, kh1_vertkey_str(i));
            kh1_vita_gxm_sk5_ok = 0;
        }
    /* 2026-11-17 (docs/native-b3870.md G3b): the PPP flag-4 variant (b3870gpu) the same way */
    kh1_vita_gxm_ppp_ok = 0;
    { /* #294 diagnostic (b3870dbg bit 2^30: the corner from cn, else 2^29: from the vertex index, else 2^28 / 2^27:
       * from cn, coloured by the corner's input / the uniform tests, else 2^26: the real shader, clip z 0.99, w 1, else
       * 2^25 / 2^24 / 2^23: from cn, coloured by the drop's terms and their parts, else 2^22: the real shader, its w
       * selects without a comparison; 0 the default):
       * the PPP draws as a fixed flat quad over the screen's middle (shadergen.c kh1_shader_vert_ppp_dbg); one that
       * does not compile leaves the real shader */
        extern u32 kh1_shader_vert_ppp_dbg(u32 mode, char *buf, u32 cap);
        u32 b = (u32)kh1_b3870_dbg, pd = b & KH1_B3870_DBG_QUAD_CN ? 1u : b & KH1_B3870_DBG_QUAD_IX ? 2u
                                        : b & KH1_B3870_DBG_QUAD_IN ? 3u : b & KH1_B3870_DBG_QUAD_UM ? 4u
                                        : b & KH1_B3870_DBG_PPP_ZW1 ? 5u : b & KH1_B3870_DBG_QUAD_D1 ? 6u
                                        : b & KH1_B3870_DBG_QUAD_D2 ? 7u : b & KH1_B3870_DBG_QUAD_D3 ? 8u
                                        : b & KH1_B3870_DBG_PPP_GSAT ? 9u : 0u;
        static const char *pdn[10] = { "", "cn", "the vertex index", "cn, the corner's input tests", "cn, the uniform tests",
                                      "none (the real shader, clip z 0.99 and w 1)", "cn, the drop's cull and guard band terms",
                                      "cn, the drop's z term and non-finite s", "cn, P.xy, the w select and the divide",
                                      "none (the real shader, its w selects as saturate(P.w x 1e30))" };
        if (pd) {
            kh1_vita_gxm_ppp_ok = kh1_shader_vert_ppp_dbg(pd, shader_text, sizeof shader_text) &&
                                  (vertex_shader[KH1_VERT_PPP] = compile_shader(GL_CG_VERTEX_SHADER_EXT, shader_text)) != 0;
            kh1_vita_log("kh1-vgl: b3870dbg: the PPP vertex shader is the diagnostic quad, corner from %s: %s\n",
                         pdn[pd], kh1_vita_gxm_ppp_ok ? "compiled" : "did not compile, the real one used");
        }
    }
    if (!kh1_vita_gxm_ppp_ok)
        kh1_vita_gxm_ppp_ok = kh1_shader_vert_cg(KH1_VERT_PPP, shader_text, sizeof shader_text) &&
                              (vertex_shader[KH1_VERT_PPP] = compile_shader(GL_CG_VERTEX_SHADER_EXT, shader_text)) != 0;
    if (!kh1_vita_gxm_ppp_ok) kh1_vita_log("kh1-vgl: the PPP vertex shader unavailable: b3870gpu is off\n");
    glGenBuffers(1, &ring_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, ring_vbo);
    glBufferData(GL_ARRAY_BUFFER, KH1_RING_VERTEX_BYTES, 0, GL_DYNAMIC_DRAW);
    ring_data = vglGetBufferDataPointer(GL_ARRAY_BUFFER);
    ring_vbos[0] = ring_vbo;
    ring_datas[0] = ring_data;
    if (!kh1_vita_framewait) { /* 2026-11-15: the second ring; without it every frame's start waits as before */
        glGenBuffers(1, &ring_vbos[1]);
        glBindBuffer(GL_ARRAY_BUFFER, ring_vbos[1]);
        glBufferData(GL_ARRAY_BUFFER, KH1_RING_VERTEX_BYTES, 0, GL_DYNAMIC_DRAW);
        ring_datas[1] = vglGetBufferDataPointer(GL_ARRAY_BUFFER);
        if (!ring_datas[1]) {
            kh1_vita_log("kh1-vgl: no GPU memory for the second vertex ring: framewait=1\n");
            kh1_vita_framewait = 1;
        }
    }
    kh1_vita_log("kh1-vgl: framewait=%d: %s\n", kh1_vita_framewait,
                 kh1_vita_framewait ? "each frame's start waits for the GPU to finish the frame before"
                                    : "the frame before may still be drawing while a frame is submitted (two vertex rings)");
    if (kh1_natvb && kh1_vita_natvb_mb) {
        glGenBuffers(1, &native_vbo);
        glBindBuffer(GL_ARRAY_BUFFER, native_vbo);
        glBufferData(GL_ARRAY_BUFFER, kh1_vita_natvb_mb << 20, 0,
                     GL_DYNAMIC_DRAW);
        kh1_natvb_mem = vglGetBufferDataPointer(GL_ARRAY_BUFFER);
        kh1_natvb_bytes = kh1_vita_natvb_mb << 20;
        kh1_natvb_fenced = 1;
        /* 0.0.55 (cmdbuf.c natjc): the map ops' joined index lists, kept across frames */
        if (kh1_natvb_mem && kh1_cmd_natjc && kh1_vita_natjc_mb) {
            glGenBuffers(1, &join_vbo);
            glBindBuffer(GL_ARRAY_BUFFER, join_vbo);
            glBufferData(GL_ARRAY_BUFFER, kh1_vita_natjc_mb << 20, 0, GL_DYNAMIC_DRAW);
            kh1_natjc_mem = vglGetBufferDataPointer(GL_ARRAY_BUFFER);
            kh1_natjc_bytes = kh1_natjc_mem ? kh1_vita_natjc_mb << 20 : 0;
            if (!kh1_natjc_mem)
                kh1_vita_log("kh1-vgl: no GPU memory for natjc's %u MiB: natjc is off\n", kh1_vita_natjc_mb);
        }
    }
    /* as gxm.c: no GPU memory for the arena turns natvb off instead of failing
     * the renderer */
    if (kh1_natvb && kh1_vita_natvb_mb && !kh1_natvb_mem) {
        kh1_vita_log(
            "kh1-vgl: no GPU memory for natvb's %u MiB: natvb is off\n",
            kh1_vita_natvb_mb);
        kh1_natvb = 0;
        kh1_natvb_bytes = 0;
        kh1_natvb_fenced = 0;
    }
    heap_extra[0] = ring_datas[0]; /* #302 (heapinfo) */
    heap_extra[1] = ring_datas[1];
    heap_extra[2] = kh1_natvb_mem;
    heap_extra[3] = kh1_natjc_mem;
    for (i = 0; i < KH1_PALCACHE_SLOTS; i++) {
        pal[i] = vglForceAllocAligned(64, 1024, GL_TRUE);
        if (!pal[i])
            return -1;
    }
    for (i = 0; i < RB_RING; i++) {
        pal_rbs[i] = vglForceAllocAligned(64, 1024, GL_TRUE);
        if (!pal_rbs[i])
            return -1;
    }
    pal_rb = pal_rbs[0];
    if (!pal_rb || !ring_data)
        return -1;
    if (kh1_vita_gputime)
        kh1_vita_log("kh1-vgl: gputime=1: the GPU's busy time from the scene "
                     "fence, polled (no per-scene times through GL)\n");
    kh1_vita_log("kh1-vgl: uploads into targets still in use: %s\n",
                 kh1_vita_pendgpu
                     ? "drawn by the GPU from a staging copy (pendgpu=1)"
                     : "written by the CPU after a wait (pendgpu=0)");
    pk_warm();
    tint_warm();
    pa_start();
    kh1_gxm_clear(&rec);
    rec.keep.on = 1; /* 2026-11-14 (gxmrec.h bgkeep): this backend draws the keep scene and its copy */
    shring_config();
    kh1_gxm_shring_on = 1; /* #256 (gxmrec.c shring): and the shadow chains' slot copies */
    kh1_vita_log("kh1-vgl: shring=%d: the shadow chains' sprites %s\n", kh1_gxm_shring,
                 kh1_gxm_shring ? "in one 3D scene, each sampling its chain's slot copy" : "each in a 3D scene of its own (as before)");
    ready = 1;
    return 0;
}
/* 2026-11-14 (gxmrec.h bgkeep): frames whose leading background draws were one copy of the kept target, kept backgrounds
 * made and dropped (the draws changed), the draws and K pixels of boxes left out so far */
void kh1_vita_gxm_keep(u32 *used, u32 *built, u32 *dropped, u32 *draws, u32 *kpx) {
    *used = rec.keep.used;
    *built = rec.keep.built;
    *dropped = rec.keep.dropped;
    *draws = rec.keep.draws_cut;
    *kpx = rec.keep.kpx_cut;
}
