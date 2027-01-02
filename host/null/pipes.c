/* KH1_HOST_TRACE=5 (session 123, docs/renderer-spec.md 4.13 "Session 123"): every draw state a send drew
 * in (host/null/gsregs.c's KH1GsDraw, as the trace's draw lines give them) turned into the port's whole
 * draw state (include/platform/drawstate.h) and counted: how many GPU pipelines, fragment shaders and
 * sampler objects the run needed.  kh1_pipes_report prints the totals and one line per pipeline at the
 * run's end (main.c's summary), then each render target host/null/gsmem.c saw with the port target it is
 * (include/platform/target.h: KH1_RT_*, or a depth buffer).  Reads the register file only.
 *
 * Session 124 (renderer-spec 4.13 "Session 124"): kh1_pipes_prim, at each drawing kick (gsregs.c's
 * kh1_gs_prim_hook), cuts the run's primitives into GPU batches (include/platform/batch.h) with the
 * registers in force, and kh1_pipes_frame ends a frame (main.c's vblank): the report's `batches:` lines give
 * the draw calls a frame takes; session 125: with each primitive's vertex signature, so a column copy's repeats
 * merge (batch.h's column groups).  Session 126 (renderer-spec 4.13 "Session 126"): the batcher is a command
 * recorder's (include/platform/cmdbuf.h): each kick's GPU vertices (primasm.h, vertex.h) go into the per-frame
 * rings, and each frame's render passes get their load / store needs; the report adds `commands:` and `passes:`
 * lines and each distinct frame's pass list.  Session 127 (renderer-spec 4.13 "Session 127"): the transfers
 * are commands too: gsmem.c's hooks give each upload, copy and CLUT load (the CLUT through a palette cache of
 * the recorder's own, include/platform/palcache.h), and each textured kick whose binding may have moved looks
 * its TEX0 up in a texture cache of its own (include/platform/texcache.h): a decode is a TEXTURE command; the
 * report adds a `transfers:` line.  Not part of the PS2 build. */
#include "common.h"
#include "gsregs.h"
#include "gsmem.h"
#include "bytesame.h"
#include "platform/drawstate.h"
#include "platform/target.h"
#include "platform/batch.h"
#include "platform/vertex.h"
#include "platform/canvas.h"
#include "platform/ring.h"
#include "../port/ppp_batch.h"
#include "platform/natmap.h" /* (natmap T1: KH1PipesT1) */
#include "platform/cmdbuf.h"
#include "platform/gxmrec.h"
#include "platform/primasm.h"
#include "platform/primprep.h"
#include "platform/palcache.h"
#include "platform/texcache.h"
#include "platform/texfunc.h" /* (#209: KH1_TFX_*) */
#include "platform/shadergen.h"
#include "platform/natdraw.h"
#include "platform/deep_profile.h"
#include "gsqueue.h"

int printf(const char *, ...);
int snprintf(char *,__SIZE_TYPE__,const char *,...);
int kh1_pipes_primprep=1;
u32 kh1_pipes_prep_stats[KH1_PREP_COUNT];
int kh1_primprep_line(char *buf,int n) {
    static u32 previous[KH1_PREP_COUNT];
    u32 delta[KH1_PREP_COUNT],i;
    for(i=0;i<KH1_PREP_COUNT;i++) {
        u32 now=kh1_pipes_prep_stats[i];delta[i]=now-previous[i];previous[i]=now;
    }
    return snprintf(buf,n,"primitive preparation (primprep=%d): %u ops, %u primitives, %u direct lists, "
                    "%u vertex contexts and %u batch keys reused; %u strip triangles",
                    kh1_pipes_primprep,delta[KH1_PREP_OPS],delta[KH1_PREP_PRIMS],delta[KH1_PREP_LISTS],
                    delta[KH1_PREP_CTX_SAVED],delta[KH1_PREP_KEYS_SAVED],delta[KH1_PREP_STRIP_TRIS]);
}
void *memset(void *, int, __SIZE_TYPE__);

static KH1PipeSet set;
static u32 draws_seen;
static KH1CmdRec *rec;
static KH1GxmRec *gxm; /* session 128: each frame's commands as GXM calls (gxmrec.h) */
static u32 gxm_max_calls, gxm_max_scenes;
#define batcher (rec->b)
void *malloc(__SIZE_TYPE__);
void *calloc(__SIZE_TYPE__, __SIZE_TYPE__);
void *realloc(void *, __SIZE_TYPE__);
char *getenv(const char *);
void free(void *);
void *memcpy(void *, const void *, __SIZE_TYPE__);
char *getenv(const char *);
unsigned long strtoul(const char *, char **, int);
char *strchr(const char *, int);

static void nat_flush(void); /* the native renderer's open op (below) */
/* #329 (gsmem.c snapoff; docs/gs-frame-op.md "The frame copy only where it is read"): the pages the GPU thread's
 * readers of GS memory's frame copy can read, marked as the GS worker hands the recorder what makes them read */
extern int kh1_gsmem_snapoff;
void kh1_gsmem_snap_want_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h);
void kh1_gsmem_snap_want_tex(u32 lo, u32 hi);
void kh1_gsmem_snap_flush(void);
int kh1_gsmem_snap_need(int k);
void kh1_gsmem_snap_skip(void);
int kh1_gsmem_snap_changed(void);
extern u32 kh1_gsmem_snap_left, kh1_gsmem_snap_skips, kh1_gsmem_snap_nwant;
extern volatile u32 kh1_gsmem_snap_reads, kh1_gsmem_snap_stale;
static void snap_want_xfer(u32 dir, u32 bb_lo, u32 bb_hi, u32 pos_lo, u32 pos_hi, u32 reg_lo, u32 reg_hi);
static void pg_flush(void); /* issue 215 (pppgpu, below): the effects' open run */
static void ot_new(void); /* 2026-11-14 (objtex, below) */
/* 2026-10-31 (the frame op on the GPU thread, kh1_pipes_frame below): the texture cache entries this frame decoded
 * and the palette slots it filled, marked on the GS worker as it hands them to the recorder: the copies the frame's
 * GPU work reads (snap_frame's set, without reading the recorder's commands) */
static u8 fr_tex[KH1_TEXCACHE_SLOTS], fr_pal[KH1_PALCACHE_SLOTS];
static int fr_marks;
static u32 rq_n;                       /* (frame ops put to the recording side, below) */
static u32 th_rq[KH1_TEXCACHE_SLOTS]; /* (#517: rq_n when the slot was last filled: the frame op that uploads it) */
static void mark_tex(s32 slot) {
    if (slot >= 0 && slot < KH1_TEXCACHE_SLOTS) fr_tex[slot] = 1, fr_marks = 1, th_rq[slot] = rq_n;
}
static void mark_pal(s32 slot, int fill) {
    if (fill && slot >= 0 && slot < KH1_PALCACHE_SLOTS) fr_pal[slot] = 1, fr_marks = 1;
}

/* session 127: the recorder's caches (what a port's renderer would hold) */
static KH1PalCache *pal;
static KH1TexCache *tex;
static int tex_ok, tex_look = 1; /* tex_look: a transfer since the last lookup */
/* 2026-11-25 (docs/gs-worker-ops.md "What arms the HUD's lookups"; 0.0.226): what armed tex_look last (TL_*), and the
 * lookups by it: [0] all, [1] / [2] those inside gsregs.c's HUD quad loops (kh1_pipes_hq_in: 1 a quad's first
 * loop, 2 a loop with the same A+D as the one before) */
enum { TL_START, TL_XFER, TL_CLUT, TL_OBJTEX, TL_STATE, TL_FRAME, TL_N };
static int tl_why;
int kh1_pipes_hq_in;
u32 kh1_pipes_tl_why[3][TL_N];
/* and in those loops, the CLUT loads by why rp_same did not take them as repeats (RW_*: the first test that failed) */
enum { RW_REP, RW_NOMEMO, RW_T1, RW_TEX0, RW_TEXA, RW_OC, RW_SLOT, RW_USE, RW_FRAME, RW_KEY0, RW_N = RW_KEY0 + 6 };
u32 kh1_pipes_hq_clut[2][RW_N]; /* ([0] first loops, [1] repeats of the loop before) */
/* 0.0.227 (docs/gs-worker-ops.md "The palette cycle"; config palcycle=, host KH1_HOST_PALCYCLE; 1 the default): the HUD's
 * quads load their CLUT again each triangle, and each time the lookup after the load (tex_lookup's tail, session 136)
 * binds the draw's own palette instead (its entries at the draw's CSA are not the loaded slot's), clearing oc_ok, so the
 * next identical load is put again: a CLUT load, a lookup and two palette binds a triangle that leave what was there.
 * The cycle is kept (pc_*) when a lookup armed by a CLUT load put (tl_why) rebinds: the load's TEX0 / TEXA, and once its
 * primitive is put (kh1_pipes_prim), the ring's position, the palette cache's use and frame, the slot bound and
 * gsmem.c's repeat key.  The same load again with all of them unchanged (nothing put, no palette used, the CLUT buffer,
 * stores and draw marks as they were) would end in the same slot and texture: it is left out, tex_look not armed.
 * 0 the off switch; 2 the check mode: the load done in full, and the lookup after it compared (the slot it binds, the
 * texture it finds).  The counts: [0] left out, [1] checked, [2] checked and not the same; misses by the first test that
 * failed: TEXA, ring position, palette use, palette frame, slot, oc_ok, key */
int kh1_pipes_palcycle = 1;
u32 kh1_pipes_pc_n[3], kh1_pipes_pc_miss[7];
/* (a sample of the rebinds inside the HUD's loops, for the log: TEX0 lo / hi, the loaded slot's entries, the draw's, the
 * loaded slot's pal_known answer, and whether the colours were the same; [6] 0 asks for the next) */
u32 kh1_pipes_pc_smp[7];
static int pc_c, pc_fin, pc_ok, pc_chk, pc_ref;
static int pg_kind; /* pppgpu's open run (pg_flush below): 0 none, 1 primitives (r_prim_c), 2 strips (r_strip_c) */
extern u32 kh1_pipes_hr_clut_close; /* (hudrun's breaks: below) */
static u32 pc_lo, pc_hi, pc_ta, pc_tb, pc_pos, pc_use, pc_frame, pc_key[6];
static s16 pc_slot;
static const void *pc_tex;
/* 2026-11-02 (docs/native-plan.md "Texture lookups by page lists"): the last lookup's TEX0, stamp and target and
 * its answer (lt_ok: one since the frame op), and pal_look: a CLUT load since the palette's last check */
static int lt_ok, pal_look = 1;
static u32 lt_lo, lt_hi, lt_stamp, lt_tgt;
/* 0.0.14: config.txt rscale=, the view's targets' (3D, display, Z as colour) resolution scale; 1 the PS2's size */
f32 kh1_render_scale = 1.0f;
int kh1_pipes_texskip = 1; /* config.txt texskip=, host KH1_HOST_TEXSKIP: 0 looks every time as before */
int kh1_pipes_texver = 2; /* 2026-11-03: config.txt texver=, host KH1_HOST_TEXVER: 0 checks a stamp miss's words as before,
                           * 1 adds the content versions, 2 the blocks' content hashes */
u32 kh1_pipes_tex_same; /* the lookups that found the last one's texture (the watchdog's) */
/* 2026-11-07 (docs/native-plan.md "Kept blocks copied when read"): config.txt texcheck=1, host KH1_HOST_TEXCHECK=1:
 * every texture a lookup hands the GPU (the cache's answer, or the last one's again) compared with gsmem's decode of
 * the same TEX0 (tex_read, which copies any waiting kept block in first): textures checked, texels that differ */
int kh1_pipes_texcheck;
u32 kh1_pipes_tc_n, kh1_pipes_tc_bad, kh1_pipes_tc_texels;
static const u32 *lt_tex;
static void tex_read(u32 lo, u32 hi, u32 *out, void *ctx);
static void tex_check(u32 lo, u32 hi, const u32 *t) {
    static u32 *buf;
    u32 n = 1u << (lo >> 26 & 15) << ((lo >> 30 | hi << 2) & 15), i, bad = 0;
    if (!t || (lo >> 26 & 15) > 10 || ((lo >> 30 | hi << 2) & 15) > 10) return;
    if (!buf && !(buf = (u32 *)malloc((1u << 20) * 4))) return;
    tex_read(lo, hi, buf, 0);
    for (i = 0; i < n; i++) bad += buf[i] != t[i];
    kh1_pipes_tc_n++;
    kh1_pipes_tc_texels += n;
    if (bad) {
        if (kh1_pipes_tc_bad < 16)
            printf("kh1-host: texcheck: TEX0 %08x %08x: %u of %u texels differ from GS memory's\n", lo, hi, bad, n);
        kh1_pipes_tc_bad++;
    }
}
/* #406 (gsmem.c texbig, docs/emulation-map.md "The lookups with no source key"): texbig=2's check, each texture a
 * lookup got while gsmem.c keyed a texture over 128 blocks by its bindings compared with GS memory's decode, as
 * tex_check does: [0] lookups keyed so, [1] checked, [2] differing, [3] texels checked.  Weak: gsmem.c without texbig
 * leaves it 0 */
extern int kh1_gsmem_texbig __attribute__((weak));
extern u32 kh1_gsmem_src_big __attribute__((weak));
u32 kh1_pipes_tb_n[4];
static u32 tb_big0;
static void tb_note(u32 lo, u32 hi, const u32 *t) {
    static u32 *buf;
    u32 n = 1u << (lo >> 26 & 15) << ((lo >> 30 | hi << 2) & 15), i, bad = 0;
    if (!&kh1_gsmem_src_big || kh1_gsmem_src_big == tb_big0) return;
    tb_big0 = kh1_gsmem_src_big;
    kh1_pipes_tb_n[0]++;
    if (kh1_gsmem_texbig != 2 || !t || (lo >> 26 & 15) > 10 || ((lo >> 30 | hi << 2) & 15) > 10) return;
    if (!buf && !(buf = (u32 *)malloc((1u << 20) * 4))) return;
    tex_read(lo, hi, buf, 0);
    for (i = 0; i < n; i++) bad += buf[i] != t[i];
    kh1_pipes_tb_n[1]++;
    kh1_pipes_tb_n[3] += n;
    if (bad) {
        if (kh1_pipes_tb_n[2] < 16)
            printf("kh1-host: texbig check: TEX0 %08x %08x: %u of %u texels differ from GS memory's\n", lo, hi, bad, n);
        kh1_pipes_tb_n[2]++;
    }
}
/* 2026-11-10 (stage 4, gsmem.c texsrc=2): each texture a lookup finds that a source binding is, decoded from the
 * source and compared with gsmem's decode (the upload was stored as before): textures checked, texels, differing */
u32 kh1_pipes_tsc_n, kh1_pipes_tsc_texels, kh1_pipes_tsc_bad;
static void src_check(u32 lo, u32 hi) {
    static u32 *a, *b;
    u32 key[3], n = 1u << (lo >> 26 & 15) << ((lo >> 30 | hi << 2) & 15), i, bad = 0;
    if (!kh1_gsmem_tex_src(lo, hi, key)) return;
    if (!a && !(a = (u32 *)malloc((1u << 20) * 4))) return;
    if (!b && !(b = (u32 *)malloc((1u << 20) * 4))) return;
    if (kh1_gsmem_tex_src_read(lo, hi, a)) return;
    tex_read(lo, hi, b, 0); /* (the binding's blocks stop waiting: it is checked once) */
    for (i = 0; i < n; i++) bad += a[i] != b[i];
    kh1_pipes_tsc_n++;
    kh1_pipes_tsc_texels += n;
    if (bad) {
        if (kh1_pipes_tsc_bad < 16)
            printf("kh1-host: texsrc check: TEX0 %08x %08x: %u of %u texels from the source differ from GS memory's\n", lo,
                   hi, bad, n);
        kh1_pipes_tsc_bad++;
    }
}
static int oc_ok; /* the last clut op's TEX0, TEXA, id and slot (on_clut's oc_*) are what the recorder holds */
/* 2026-11-02: the GS worker's CLUT loads and texture lookups on kh1_vu1_clock (the Vita's watchdog prints them): calls,
 * microseconds, and the lookups that decoded the texture */
extern u32 (*kh1_vu1_clock)(void);
u32 kh1_pipes_clut_us, kh1_pipes_tex_n, kh1_pipes_tex_us, kh1_pipes_tex_dec;
static u32 pal_buf[256];

/* Session 146 (docs/vita-build.md "The recording on the third core"): the recorder's own work (the draw state's
 * port form, the primitive's GPU vertices, the batches, commands and rings) is a queue's ops (gsqueue.h's
 * kh1_recq), run in order on the GPU frame's thread while the GS worker goes on with the GIF decode and GS memory;
 * off, each op runs at once here.  An op reads only its arguments and the recorder: what it needs of the register
 * file is copied into it, and what reads GS memory (the texture and palette caches' lookups) stays here and hands
 * the op its answer.  The recorder is the worker's again at the frame op, once the queue is done (kh1_recq_sync) */
static s16 a_pslot = -1; /* the recorder's bound palette slot (cmdbuf.c's clut_cmd sets rec->pslot), kept here */
/* 2026-12-02 (dmawalk.c nmcensus): the bound palette slot and its generation, for the map's census */
u32 kh1_pipes_nm_bound(void) {
    return (u32)(u16)a_pslot | (pal && a_pslot >= 0 ? pal->slot[a_pslot].gen << 16 : 0);
}
static KH1DrawRegs rec_r; /* the registers of the last state op (the recorder's side) */
static void nt_mark(int part); /* 2026-11-03: the native ops' parts (below) */
extern int kh1_pipes_gsconv; /* 2026-11-16 (gsconv, below) */
static int gc_on;
static KH1DrawState last_d;
static KH1RenderPass last_p;

static void r_upload(const u32 *a, const u32 *d, u32 n) {
    (void)d;
    (void)n;
    kh1_cmd_upload(rec, a[0], a[1], a[2], a[3], a[4], a[5], a[6]);
}

/* #471 (config atfsafe=, cmdbuf.c "atfsafe"): the recorder's atfree asks for the alphas of the bound texture and palette
 * while this worker may be a frame ahead, refilling or freeing the entries.  So what atfree reads of an entry goes with
 * the op that uploads it (a texture's set of values, a palette's alpha bytes: atf_tex_data / atf_pal_data, the op's
 * data) and the recorder keeps it by slot, in the ops' order: an entry refilled later changes nothing for the draws
 * recorded before that op, and no entry is read there.  Fills only: none in most frames.  kh1_pipes_atf_n: [0]
 * textures sent, [1] their texels, [2] the microseconds of the textures', [3] palettes sent */
extern int kh1_cmd_atfree, kh1_cmd_atfsafe;
void kh1_cmd_atf_tex(s32 slot, u32 tex0_lo, const u32 *set);
void kh1_cmd_atf_pal(s32 slot, u32 n, const u32 *a);
u32 kh1_texcache_alpha_set(const KH1TexSlot *s, u32 *set);
u32 kh1_pipes_atf_n[4];
static u32 atf_buf[64];
static u32 atf_tex_data(s32 slot) { /* the op's data for a texture decoded into slot: its qwords */
    u32 t0, n;
    if (!kh1_cmd_atfree || !kh1_cmd_atfsafe || slot < 0) return 0;
    t0 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
    n = kh1_texcache_alpha_set(&tex->slot[slot], atf_buf);
    if (kh1_vu1_clock) kh1_pipes_atf_n[2] += kh1_vu1_clock() - t0;
    if (!n) return 0;
    kh1_pipes_atf_n[0]++;
    kh1_pipes_atf_n[1] += n;
    return 2;
}
static u32 atf_pal_data(s32 slot) { /* the same for a palette filled: 1 qword for 16 entries, 16 for 256 */
    const KH1PalSlot *p;
    u32 i;
    if (!kh1_cmd_atfree || !kh1_cmd_atfsafe || slot < 0) return 0;
    p = &pal->slot[slot];
    if (p->n != 16 && p->n != 256) return 0;
    for (i = 0; i < p->n; i += 4)
        atf_buf[i >> 2] = p->col[i] >> 24 | p->col[i + 1] >> 24 << 8 | p->col[i + 2] >> 24 << 16 | p->col[i + 3] >> 24 << 24;
    kh1_pipes_atf_n[3]++;
    return p->n / 16;
}
/* the recorder's side: with no data (or a length no fill has) the slot's alphas are not known */
static void r_atf_pal(const u32 *a, const u32 *d, u32 n) {
    if (a[3]) kh1_cmd_atf_pal((s32)a[2], n * 16, n == 1 || n == 16 ? d : 0);
}

static void r_clut(const u32 *a, const u32 *d, u32 n) {
    kh1_cmd_clut(rec, a[0], a[1], (s32)a[2], (int)a[3]);
    r_atf_pal(a, d, n);
}

static void r_palette(const u32 *a, const u32 *d, u32 n) {
    kh1_cmd_palette(rec, a[0], a[1], (s32)a[2], (int)a[3]);
    r_atf_pal(a, d, n);
}

static void r_texture(const u32 *a, const u32 *d, u32 n) {
    kh1_cmd_texture(rec, a[0], a[1], (s32)a[2], (int)a[3], a[4]);
    if (a[3]) kh1_cmd_atf_tex((s32)a[2], a[0], n == 2 ? d : 0); /* #471 */
}

/* 2026-11-14 (objtex, docs/native-plan.md "Object textures from the model's file"): the worker's texture work by where
 * in GS memory it is: 0 the map's pages (blocks 0x2600-0x35FF and the room's CLUTs from 0x3E00), 1 renderer B's slot
 * (TBP 0x3600 with CBP 0x3700; an upload to either), 2 the rest.  [0] CLUT loads, [1] texture lookups, [2] uploads:
 * counts, and the first two's microseconds on kh1_vu1_clock */
u32 kh1_pipes_cls_n[3][3], kh1_pipes_cls_us[2][3];
static u32 cls_tex(u32 lo, u32 hi) {
    u32 tbp = lo & 0x3FFF, cbp = hi >> 5 & 0x3FFF;
    if (tbp == 0x3600 && cbp == 0x3700) return 1;
    return tbp >= 0x2600 && tbp < 0x3600 ? 0 : 2;
}
static u32 cls_clut(u32 lo, u32 hi) {
    u32 tbp = lo & 0x3FFF, cbp = hi >> 5 & 0x3FFF;
    if (cbp == 0x3700 && tbp == 0x3600) return 1;
    return (cbp >= 0x3E00 && cbp < 0x3FF4) || (tbp >= 0x2600 && tbp < 0x3600) ? 0 : 2;
}
static void on_xfer(u32 dir, u32 bb_lo, u32 bb_hi, u32 pos_lo, u32 pos_hi, u32 reg_lo, u32 reg_hi) {
    u32 a[7];
    if (dir == 0) {
        u32 dbp = bb_hi & 0x3FFF;
        kh1_pipes_cls_n[2][dbp == 0x3600 || dbp == 0x3700 ? 1 : (dbp >= 0x2600 && dbp < 0x3600) || (dbp >= 0x3E00 && dbp < 0x3FF4) ? 0 : 2]++;
    }
    kh1_gsmem_ot_chk = 0; /* (objtex=2: the slot may hold something else now) */
    snap_want_xfer(dir, bb_lo, bb_hi, pos_lo, pos_hi, reg_lo, reg_hi); /* #329 */
    a[0] = dir;
    a[1] = bb_lo;
    a[2] = bb_hi;
    a[3] = pos_lo;
    a[4] = pos_hi;
    a[5] = reg_lo;
    a[6] = reg_hi;
    nat_flush(); /* a joined native op first (2026-10-31) */
    kh1_recq_put(r_upload, a, 7, 0, 0);
    tex_look = 1;
    tl_why = TL_XFER;
    pc_ok = 0;
    oc_ok = 0;
}

/* Session 147d (the title's New Game pages: ~200 glyph CLUT loads a frame over more palettes than the palette
 * cache's recent four): the palette slot each of kh1_gsmem_clut's kept answers (kh1_gsmem_clut_id) was got for,
 * with the slot's gen.  While the gen holds, the slot holds those entries, so the lookup is the hit
 * kh1_palcache_get would answer, without its hash and scan or a compare */
/* 2026-11-13 (gs-ops, gsmem.c cluthash): with cluthash on every kept palette keeps its conversion's id, and Traverse
 * Town has more than 64 alive: ids 64 apart took each other's place here and each paid kh1_palcache_get's hash and
 * its scan of the 256 slots again.  Now the table is by the kept slot the conversion lies in (kh1_gsmem_clut_at: one
 * id a slot); with cluthash off, by the id's low 6 bits as before.  The gets past this table are counted */
static struct { u32 id, gen; s16 slot; } pal_ids[512];
#define PAL_ID(id) (kh1_gsmem_cluthash ? kh1_gsmem_clut_at() & 511u : (id) & 63u)
u32 kh1_pipes_pal_gets, kh1_pipes_pal_noid;
static int pal_known(u32 id, u32 n) {
    const KH1PalSlot *p;
    if (!id || pal_ids[PAL_ID(id)].id != id) return -1;
    p = &pal->slot[pal_ids[PAL_ID(id)].slot];
    return p->gen == pal_ids[PAL_ID(id)].gen && p->n == n ? pal_ids[PAL_ID(id)].slot : -1;
}
static int pal_get(const u32 *col, u32 n, int *fill) {
    u32 id = kh1_gsmem_clut_id();
    int slot = pal_known(id, n);
    *fill = 0;
    if (slot >= 0) {
        kh1_palcache_hit(pal, slot);
        return slot;
    }
    kh1_pipes_pal_gets++;
    kh1_pipes_pal_noid += !id;
    slot = kh1_palcache_get(pal, col, n, fill);
    if (id && slot >= 0) {
        pal_ids[PAL_ID(id)].id = id;
        pal_ids[PAL_ID(id)].gen = pal->slot[slot].gen;
        pal_ids[PAL_ID(id)].slot = (s16)slot;
    }
    return slot;
}

/* 2026-11-02 (docs/native-plan.md "Repeated CLUT loads"; config.txt clutskip=, host KH1_HOST_CLUTSKIP): the fights'
 * HUD and effects load the same CLUT before each of their sprites (~half the loads repeat the one before).  A load
 * with the last load's TEX0 and TEXA whose entries are the same conversion (gsmem.c's id: the CLUT's words unchanged)
 * into the palette slot the recorder still has bound, its source not in pages a draw marked (the GPU's, which the
 * model does not hold), with no palette, upload or frame op since, binds nothing new: the clut op, the native op's
 * end before it and the texture lookup after it are left out.  0 sends every load as before */
int kh1_pipes_clutskip = 1;
u32 kh1_pipes_clut_n, kh1_pipes_clut_skipped; /* the loads, and those left out (the watchdog's) */
/* 2026-11-13 (natmap T1, docs/native-map-renderer.md "The map's textures natively", config natmapt1=1): the CLUT loads
 * and texture lookups that natmap's texture packets cause, counted apart on the worker.  dmawalk.c puts a mark op before
 * (1) and after (0) each natmap DIRECT; at the 0 mark the context 2 TEX0 is the map's, and a later lookup of that TEX0
 * is the map's.  Each map TEX0 the room shows is kept in a table (reset when natgrid's generation moves): its lookups,
 * how many decoded (its pages changed), and whether one texsrc binding is exactly that texture (its source address) */
int kh1_natmapt1;
KH1PipesT1 kh1_pipes_t1;
static int t1_in;
static u32 t1_lo, t1_hi, t1_set, t1_gen = ~0u;
extern u32 kh1_natgrid_gen;
static KH1PipesT1Tex *t1_tex(u32 lo, u32 hi) {
    KH1PipesT1 *t = &kh1_pipes_t1;
    u32 i;
    if (t1_gen != kh1_natgrid_gen) {
        t1_gen = kh1_natgrid_gen;
        t->ntex = 0;
        t->rooms++;
    }
    for (i = 0; i < t->ntex; i++)
        if (t->tex[i].lo == lo && t->tex[i].hi == hi) return &t->tex[i];
    if (t->ntex == KH1_PIPES_T1_TEX) return 0;
    memset(&t->tex[t->ntex], 0, sizeof t->tex[0]);
    t->tex[t->ntex].lo = lo;
    t->tex[t->ntex].hi = hi;
    {
        u32 key[3];
        if (kh1_gsmem_tex_src_direct(lo, hi, key)) { /* (texsrc: one binding is the texture) */
            t->tex[t->ntex].src = key[0];
            t->tex[t->ntex].bytes = key[1];
        }
    }
    return &t->tex[t->ntex++];
}
void kh1_pipes_t1_mark(u32 on) {
    if (!on && t1_in) {
        const KH1GsState *s = kh1_gs_state();
        t1_lo = s->ctx[1].tex0.lo;
        t1_hi = s->ctx[1].tex0.hi;
        t1_set = 1;
    }
    t1_in = (int)on;
}
static u32 oc_lo, oc_hi, oc_ta, oc_tb, oc_id;
/* issue 223 (docs/ppp-native.md "Repeated state"; gsmem.c kh1_gsmem_pppskip, set while dmawalk.c's w_ppp runs): a load
 * left out here (clutskip, below) is kept (rp_*) with what that answer read: the TEX0 and TEXA, the bound slot, the
 * palette cache's use count and frame (any get, hit or use moves the count) and gsmem.c's stamps (its blocks' stores
 * and waiting copies, the CLUT buffer's version, its converted answers, the pages' draw marks: kh1_gsmem_rep_key).  The
 * same load again with all of them unchanged would find the same conversion in the same slot (a hit on the slot already
 * the newest: the cache's order stays) and be left out again: it is counted as left out, with no lookup.  The check
 * mode (2) does the load in full and counts one that is not left out (kh1_pipes_rep_bad) */
void kh1_gsmem_rep_key(u32 *k);
extern int kh1_gsmem_pppskip;
u32 kh1_pipes_rep_n, kh1_pipes_rep_chk, kh1_pipes_rep_bad;
/* issue 229 (gsmem.c kh1_gsmem_pppskip1, config pppskip1=): a load that was put is kept too when the same load next would
 * be left out (end of on_clut); rep1: the repeats taken from such a memo (rep1_chk: those pppskip=2 did in full) */
extern int kh1_gsmem_pppskip1;
u32 kh1_pipes_rep1_n, kh1_pipes_rep1_chk;
static u32 rp_first;
static int pal_known(u32 id, u32 n);
static u32 rp_ok, rp_lo, rp_hi, rp_ta, rp_tb, rp_use, rp_frame, rp_cls, rp_key[6];
static s16 rp_slot;
/* #405 (docs/emulation-map.md "Source-keyed lookups", step 3; config rpsrc=, host KH1_HOST_RPSRC; 1 the default): the
 * memo above keyed its load's outcome by gsmem.c's stamps, which every store, binding, waiting copy or draw mark
 * anywhere in GS memory moves.  What the outcome reads of GS memory is the CLUT's entries alone, and gsmem.c found
 * them by a key that is not GS memory's state: the CLUT's blocks' bindings and places with CBP, CPSM and the 8 / 4-bit
 * read (clutsrc's source key), or their content hashes (cluthash's); with TEX0 (CSA, CLD) and TEXA here, the kept
 * answers' generation (the conversions) and the CLUT's pages not drawn into (clutskip's test, made again only when a
 * draw mark moved), that key is the memo's (kh1_gsmem_clut_srckey).  A load read by its address alone keeps the
 * stamps.  The palette cache's state (bound slot, use, frame) stays in the memo as before.  0 the off switch (the
 * stamps, as before); 2 the check mode: the stamps decide, the source key is asked beside them on every load and
 * compared (kh1_pipes_rs_n), and a load only the source key would have left out is done in full and must go the left
 * out way (clutskip, the memo's slot); pppskip=2 with rpsrc=1 checks every repeat the source key takes the same way.
 * kh1_pipes_rs_n: [0] repeats taken by the source key that the stamps would have missed; check mode: [1] both took,
 * [2] the source key only, [3] the stamps only, [4] of [2] those whose full load was not left out (a stale answer) */
int kh1_pipes_rpsrc = 1;
u32 kh1_pipes_rs_n[5];
int kh1_gsmem_clut_srckey(u32 lo, u32 hi, u32 *k);
static u32 rp_sk[6];
static int rp_skok, rs_chk;
static void rp_keep(u32 lo, u32 hi) { /* (the memo's keys: the stamps and the source key) */
    kh1_gsmem_rep_key(rp_key);
    rp_skok = kh1_gsmem_clut_srckey(lo, hi, rp_sk);
}
/* (#401 / #405, lkop: the loads that reached the memo by op and by its first test that failed, LKR_*: taken, memo off
 * (outside w_ppp / w_grec / hudskip), none kept, inside natmap T1, another TEX0, TEXA, the bound CLUT moved, the slot,
 * the palette cache's use, its frame, the source key (or a CLUT page drawn), the stamps (no source key)) */
enum { LKR_HIT, LKR_OFF, LKR_NOMEMO, LKR_T1, LKR_TEX0, LKR_TEXA, LKR_OC, LKR_SLOT, LKR_USE, LKR_FRAME, LKR_SRC,
       LKR_STAMPS, LKR_N };
u32 kh1_pipes_lk_rw[4][LKR_N];
static void rp_why(u32 lo, u32 hi, const KH1GsState *s) { /* (0.0.226: rp_same's tests one by one, for the count) */
    u32 k[6], i, w;
    if (!rp_ok) w = RW_NOMEMO;
    else if (t1_in) w = RW_T1;
    else if (lo != rp_lo || hi != rp_hi) w = RW_TEX0;
    else if (s->texa.lo != rp_ta || s->texa.hi != rp_tb) w = RW_TEXA;
    else if (!oc_ok) w = RW_OC;
    else if (a_pslot != rp_slot) w = RW_SLOT;
    else if (pal->use != rp_use) w = RW_USE;
    else if (pal->frame != rp_frame) w = RW_FRAME;
    else {
        kh1_gsmem_rep_key(k);
        for (i = 0; i < 6 && k[i] == rp_key[i]; i++)
            ;
        w = i < 6 ? RW_KEY0 + i : RW_REP;
    }
    kh1_pipes_hq_clut[kh1_pipes_hq_in - 1][w]++;
}
/* the memo's tests of the recorder's own state (rp_same's first part): LKR_HIT when they all hold */
static int rp_pre(u32 lo, u32 hi, const KH1GsState *s) {
    if (!rp_ok) return LKR_NOMEMO;
    if (t1_in) return LKR_T1;
    if (lo != rp_lo || hi != rp_hi) return LKR_TEX0;
    if (s->texa.lo != rp_ta || s->texa.hi != rp_tb) return LKR_TEXA;
    if (!oc_ok) return LKR_OC;
    if (a_pslot != rp_slot) return LKR_SLOT;
    if (pal->use != rp_use) return LKR_USE;
    if (pal->frame != rp_frame) return LKR_FRAME;
    return LKR_HIT;
}
static int rp_old(void) { /* (the stamps unchanged) */
    u32 k[6];
    kh1_gsmem_rep_key(k);
    return !memcmp(k, rp_key, sizeof k);
}
/* #405: the source key unchanged (1), changed (0), or no source key now or then (-1: the stamps decide) */
static int rp_new(u32 lo, u32 hi) {
    u32 k[6];
    if (!rp_skok || !kh1_gsmem_clut_srckey(lo, hi, k)) return -1;
    if (memcmp(k, rp_sk, 5 * sizeof k[0])) return 0;
    if (k[5] != rp_sk[5]) { /* (a draw mark moved: the CLUT's pages tested again, as clutskip does) */
        u32 cpsm = hi >> 19 & 15, cbp = hi >> 5 & 0x3FFF, b8 = (lo >> 20 & 7) == 3;
        if (cpsm == 1) cpsm = 0;
        if (kh1_gsmem_drawn(cpsm, cbp, 1, 0, 0) || kh1_gsmem_drawn(cpsm, cbp, 1, b8 ? 15 : 7, b8 ? 15 : 1)) return 0;
        rp_sk[5] = k[5];
    }
    return 1;
}
/* the memo's answer for a load whose recorder tests held (rp_pre), by rpsrc's mode, counted */
static int rp_key_same(u32 lo, u32 hi) {
    int o, n;
    if (kh1_pipes_rpsrc == 1) {
        n = rp_new(lo, hi);
        if (n < 0) return rp_old();
        if (n && !rp_old()) kh1_pipes_rs_n[0]++;
        return n;
    }
    o = rp_old();
    if (kh1_pipes_rpsrc == 2) { /* (check mode: the stamps decide; the source key's answer beside them) */
        n = rp_new(lo, hi);
        if (n < 0) n = o;
        if (n && o) kh1_pipes_rs_n[1]++;
        else if (n) kh1_pipes_rs_n[2]++, rs_chk = 1;
        else if (o) kh1_pipes_rs_n[3]++;
    }
    return o;
}
static int rp_same(u32 lo, u32 hi, const KH1GsState *s) {
    return rp_pre(lo, hi, s) == LKR_HIT && rp_key_same(lo, hi);
}
/* (lkop: the first test that failed, read only but for rp_new's kept draw-mark count) */
static int rp_whyk(u32 lo, u32 hi, const KH1GsState *s) {
    int w, n;
    if (!kh1_gsmem_pppskip) return LKR_OFF;
    if ((w = rp_pre(lo, hi, s)) != LKR_HIT) return w;
    n = kh1_pipes_rpsrc == 1 ? rp_new(lo, hi) : -1;
    if (n >= 0) return n ? LKR_HIT : LKR_SRC;
    return rp_old() ? LKR_HIT : LKR_STAMPS;
}
/* 2026-11-27 (docs/gs-worker-ops.md "The CLUT loads"): the GS worker's CLUT loads by the op that made them (dmawalk.c
 * kh1_dma_opk: 0 other, 1 w_grec, 2 w_ppp, 3 w_block): [0] loads, [1] left out (palcycle, pppskip, clutskip), and of
 * those put: [2] the palette already bound (pal_get's slot the bound one, no fill), [3] another kept palette, [4] a
 * palette filled, [5] no palette; [6] puts that came right after the last CLUT put (no op put between them: the load
 * before drew nothing), [7] the put loads' us */
extern u32 kh1_dma_opk __attribute__((weak));
extern u32 kh1_recq_puts;
u32 kh1_pipes_clop[4][8];
/* 2026-11-27 (docs/gs-worker-ops.md "The CLUT loads"; config.txt clutbound=, host KH1_HOST_CLUTBOUND; 1 the default):
 * a CLUT load whose palette is the one bound already (pal_get's slot a_pslot, nothing filled) and whose entries are in
 * no drawn page (no readback: clutskip's rule) is not put: the GPU's CLUT command would only break the batch and bind
 * the same slot.  Everything else the load does stays (the palette's mark, oc_*, the lookup armed, the cycle's and the
 * repeat's keys).  0 the off switch; 2 the check mode: put as before, counted.  kh1_pipes_cb_n: [0] loads not put,
 * [1] check mode's candidates */
int kh1_pipes_clutbound = 1;
u32 kh1_pipes_cb_n[2];
static int cb_put; /* (a CLUT or palette command put this frame: the bound slot is this frame's; kh1_pipes_frame clears it) */
static int pk_col; /* (#459, palhold: the bound slot is drawn with its own colours, no GPU readback in its place) */
static u32 cl_after;
static int cl_valid;
static u32 cl_opk(void) { return &kh1_dma_opk ? kh1_dma_opk & 3 : 0; }
/* 2026-12-02 (docs/gs-worker-ops.md "The worker's clock reads"; config.txt tmsmp=, host KH1_HOST_TMSMP; 1 the default):
 * the CLUT loads' and texture lookups' timers (kh1_pipes_clut_us, kh1_pipes_tex_us, their parts by GS address, the
 * lookups' parts and texcache.c's time by path) read the clock for 1 load or lookup in 8 and count it x8.  A clock read
 * is ~0.68 us on the Vita (docs/gpu-thread-0.0.140.md) and a lookup took ~8 of them, a load ~3: on the island ~60 ms a
 * window of the worker.  The counts stay exact.  0: every one timed, as before */
int kh1_pipes_tmsmp = 1;
/* 2026-12-02 (docs/gs-worker-ops.md "w_nmap: the palettes known"; natmap T3's first part; config.txt clutpeek=, host
 * KH1_HOST_CLUTPEEK; 1 the default): a CLUT load, and a lookup's check of the bound palette (tex_lookup's tail), first
 * ask gsmem.c for a kept answer without its copy (kh1_gsmem_clut_peek); when its conversion's id names the palette slot
 * (pal_known: the slot still holds it), the 1 KiB copy and the colours are not needed: the slot is the answer, as
 * pal_get / the bound check would give it.  The map's groups load the room's few palettes again at each texture
 * change (nmcensus: every DIRECT a key seen before, the same outcome).  0 the off switch; 2 the check mode: the copy
 * made too and the two answers compared (kh1_pipes_cpk_n[2]).  kh1_pipes_cpk_n: [0] loads, [1] lookups' checks taken
 * so, [2] differing in check mode, [3] check mode's compares */
int kh1_pipes_clutpeek = 1;
u32 kh1_pipes_cpk_n[4];
/* #401 (docs/emulation-map.md "Source-keyed lookups"; a profile, 0 the default; the Vita's lkop=, host KH1_HOST_LKOP):
 * the recorder's texture lookups and CLUT loads by the op that made them (kh1_dma_opk, as kh1_pipes_clop) and by what
 * answered them, to say how many a recorder off the GS worker could answer from source keys alone.  Texture lookups
 * (kh1_pipes_lk_tex[op][LKT_*]): every lookup; the last one's again (texskip: TEX0 and the pages' stamp); else the
 * texture cache's path (the pages' stamp; a source key; the source read and found held; GS memory's contents: version,
 * signature, words or hash; decoded from a source; decoded from GS memory; no entry: a target or a loose texture).
 * Each lookup is also asked what could key it (kh1_gsmem_tex_src, read only but for its view / multi counters): one
 * binding exactly, a view or several bindings, a render target (the pages' draw marks), nothing but GS memory.  The
 * palette half of a lookup: the bound slot known with no copy (clutpeek, natra), the CLUT buffer read (pal_of), a
 * palette put.  CLUT loads (kh1_pipes_lk_clut[op][LKC_*]): every load; left out by a memo (pppskip, palcycle: keyed by
 * gsmem.c's stamps); natra's answer; keyed by its blocks' sources (clutsrc); by their content hashes (cluthash); else
 * read from GS memory; and, of all of them, those clutpeek answered with no copy.  0: none of it (not one test) */
enum { LKT_ALL, LKT_SAME, LKT_STAMP, LKT_SRCHIT, LKT_SRCREAD, LKT_GSHIT, LKT_SRCDEC, LKT_GSDEC, LKT_NONE, LKT_KEY1,
       LKT_KEY2, LKT_TGT, LKT_NOKEY, LKT_PKNOWN, LKT_PREAD, LKT_PPUT, LKT_N };
enum { LKC_ALL, LKC_MEMO, LKC_RA, LKC_SRC, LKC_HASH, LKC_GS, LKC_PEEK, LKC_N };
int kh1_pipes_lkop;
u32 kh1_pipes_lk_tex[4][LKT_N], kh1_pipes_lk_clut[4][LKC_N];
static int lk_pal; /* (the lookup's palette half: 0 none, LKT_PKNOWN, LKT_PREAD; put: lk_put) */
static int lk_put;
static u32 tm_seq;
static u32 tm_w(void) { /* (the weight of this load's or lookup's times: 0 not timed) */
    if (!kh1_vu1_clock) return 0;
    if (!kh1_pipes_tmsmp) return 1;
    return ++tm_seq & 7 ? 0 : 8;
}
static u32 tm_now(u32 w) { return w ? kh1_vu1_clock() : 0; }
/* 2026-12-02 (natra step 1, docs/native-renderer-a.md; dmawalk.c raclut): a map DIRECT whose CLUT answer dmawalk.c
 * knows (its material: the conversion's id, count and palette slot, checked still held) is given here with no GS
 * model load: on_clut takes it (ra_on) in place of clutpeek / kh1_gsmem_clut / pal_get, and the lookups of that
 * TEX0 until the next DIRECT take it for the bound palette's check.  kh1_pipes_ra_cap: the last answer on_clut
 * computed itself (valid, TEX0 lo / hi, id, count, slot, the slot's gen), for dmawalk.c to learn */
static int ra_on;
static u32 ra_lo, ra_hi, ra_id, ra_n;
static s32 ra_slot;
u32 kh1_pipes_ra_cap[7];
static void on_clut(u32 lo, u32 hi);
static KH1CmdRec *recorder(void);
void kh1_pipes_ra_clut(u32 lo, u32 hi, u32 id, u32 n, s32 slot) {
    recorder();
    ra_on = 1;
    ra_lo = lo;
    ra_hi = hi;
    ra_id = id;
    ra_n = n;
    ra_slot = slot;
    on_clut(lo, hi);
}
void kh1_pipes_ra_off(void) { ra_on = 0; }
/* the slot still holds the conversion learned (its gen and count as then) */
int kh1_pipes_ra_pal_ok(s32 slot, u32 gen, u32 n) {
    recorder();
    return slot >= 0 && slot < KH1_PALCACHE_SLOTS && pal->slot[slot].gen == gen && pal->slot[slot].n == n && n;
}
static void ra_cap_set(u32 lo, u32 hi, u32 id, u32 n, s32 slot) {
    kh1_pipes_ra_cap[0] = slot >= 0 && n;
    kh1_pipes_ra_cap[1] = lo;
    kh1_pipes_ra_cap[2] = hi;
    kh1_pipes_ra_cap[3] = id;
    kh1_pipes_ra_cap[4] = n;
    kh1_pipes_ra_cap[5] = (u32)slot;
    kh1_pipes_ra_cap[6] = slot >= 0 ? pal->slot[slot].gen : 0;
}
/* #415 (docs/emulation-map.md "The CLUT memo by source key"; config clutmm=, host KH1_HOST_CLUTMM; 1 the default): the
 * memo above (rp_same) keeps one load, and only while the palette cache's use count stands: the effects alternate
 * TEX0s (A, B, A) and a lookup between two loads hits a palette, so most of what it misses is a load seen a few loads
 * before.  This one keeps clutmmn= loads (16; at most MM_MAX), in the memo's mode (pppskip) outside natmap T1, each by
 * its TEX0, TEXA and the CLUT's source key (kh1_gsmem_clut_srckey's k[0..3]: clutsrc's key, the blocks' bindings and
 * places with CBP, CPSM and the 8 / 4-bit read, or cluthash's, their contents; and its kind), with its answer: the
 * conversion's id, its count and the palette slot with that slot's gen.  A load that rp_same did not leave out and
 * that finds its entry with the slot still holding it (kh1_pipes_ra_pal_ok, as natra asks) takes the answer as
 * natra's is taken: no kh1_gsmem_clut_peek / _clut, no pal_get, a hit on the slot as pal_get gives it, and the rest
 * of the load (clutskip, the put) as before.  What the slot holds is the conversion of the entries the source key
 * names, with CSA (TEX0) and TEXA: the key's, and the slot's gen says it was not refilled since.  The kept
 * conversions' generation (k[4], which any new conversion anywhere moves: in tt 95 % of the misses of a key with it)
 * is not in the key: when it moved, gsmem.c may have converted this CLUT again under a new id (the same colours) and
 * the answer's id is the older one.  An id is one conversion's, so two loads with one id still have one palette
 * (clutskip's test stays exact); only a skip between this load and a neighbour given the newer id is lost.  0: off,
 * every such load asks gsmem.c as before; 2: the check mode, a hit is done in full too and its slot, count and fill
 * compared (kh1_pipes_mm_n[4], must stay 0), its id apart ([9]).  kh1_pipes_mm_n: [0] taken, [1] no entry, [2] an
 * entry whose slot no longer held it, [3] check mode's compares, [4] those whose slot, count or fill differed,
 * [5] answers kept, [6] loads with no source key, [7] of [1]: an entry of the same TEX0 and TEXA kept by another
 * source key, [8] of [0]: taken with the generation moved since kept, [9] of [3]: the id differed */
#define MM_MAX 64
int kh1_pipes_clutmm = 1;
int kh1_pipes_clutmmn = 16; /* (config clutmmn=, host KH1_HOST_CLUTMMN: the entries, 1 to MM_MAX) */
#define MM_N (kh1_pipes_clutmmn < 1 ? 1 : kh1_pipes_clutmmn > MM_MAX ? MM_MAX : kh1_pipes_clutmmn)
u32 kh1_pipes_mm_n[10];
static struct { u32 lo, hi, ta, tb, k[4], cg, id, n, gen; s32 slot; } mm_e[MM_MAX];
static u32 mm_at, mm_k[6];
static int mm_kok;
/* the entry of this load (its key in mm_k), -1 none */
static int mm_find(u32 lo, u32 hi, u32 ta, u32 tb) {
    int i;
    for (i = 0; i < MM_N; i++)
        if (mm_e[i].n && mm_e[i].lo == lo && mm_e[i].hi == hi && mm_e[i].ta == ta && mm_e[i].tb == tb &&
            !memcmp(mm_e[i].k, mm_k, sizeof mm_e[i].k))
            return i;
    return -1;
}
static void mm_why(u32 lo, u32 hi, u32 ta, u32 tb) { /* (a load with no entry: another key of its TEX0 kept?) */
    int i;
    kh1_pipes_mm_n[1]++;
    for (i = 0; i < MM_N; i++)
        if (mm_e[i].n && mm_e[i].lo == lo && mm_e[i].hi == hi && mm_e[i].ta == ta && mm_e[i].tb == tb) {
            kh1_pipes_mm_n[7]++;
            return;
        }
}
static void mm_keep(u32 lo, u32 hi, u32 ta, u32 tb, u32 id, u32 n, s32 slot) {
    int i;
    if (!mm_kok || !id || !n || slot < 0 || slot >= KH1_PALCACHE_SLOTS) return;
    if ((i = mm_find(lo, hi, ta, tb)) < 0) i = (int)(mm_at++ % (u32)MM_N);
    mm_e[i].lo = lo;
    mm_e[i].hi = hi;
    mm_e[i].ta = ta;
    mm_e[i].tb = tb;
    memcpy(mm_e[i].k, mm_k, sizeof mm_e[i].k);
    mm_e[i].cg = mm_k[4];
    mm_e[i].id = id;
    mm_e[i].n = n;
    mm_e[i].slot = slot;
    mm_e[i].gen = pal->slot[slot].gen;
    kh1_pipes_mm_n[5]++;
}
/* #424 (docs/emulation-map.md "Step 4a: the palette ops by source key"; config srcop=, srcopn=, host KH1_HOST_SRCOP,
 * KH1_HOST_SRCOPN; 1 the default): a w_ppp CLUT load whose entries a source key names (kh1_gsmem_clut_srckey:
 * clutsrc's or cluthash's) and whose CLUT pages no draw has marked is answered by that key, with no palette cache and
 * no CLUT buffer on the GS worker.  The worker keeps a table of keys (SO_KIDS, direct-mapped: the key, how the load
 * reads the entries, CPSM / 8 or 4 bits / CSA, and TEXA as kh1_gsmem_clut masks it); a key's index is its kid.  The
 * load puts an r_kclut op with TEX0 and the kid, and the first time the kid names this key, the palette
 * (kh1_gsmem_clut_keyed: the kept entries the load's key found, converted as the CLUT buffer would read them back).
 * The recording queue's consumer owns a palette cache of its own (kpal: the last srcopn= slots of the GPU's palette
 * numbering, the worker's cache keeps the others), keeps each kid's palette and the slot it was given, and binds it
 * (kh1_cmd_clut); a fill's 256 words go to a copy of the frame's (SO_FR frames deep), which kh1_pipes_frame_pal hands
 * to the frame's hook.  The worker's memos for such loads are keyed by the kid: the same kid again, bound, with the
 * same TEX0 in the same frame, puts nothing (clutskip's rule; its CLUT pages tested as before), and a lookup that reads
 * the bound kid's palette (the same CPSM, size, CSA and TEXA) needs no palette check (in a new frame it puts the kid
 * again, as a palette op, so the consumer's cache marks it used).  Everything else (another op's loads, no source key,
 * drawn CLUT pages, another lookup) goes as before.  0: off, as before (one test); 2: the check mode, every such load
 * goes as before and is also keyed: the consumer compares the kid's kept palette with the palette the old path bound
 * (kh1_pipes_so_n[10], must stay 0), and the worker the keyed conversion now with it ([11]).
 * kh1_pipes_so_n: [0] loads put by key, [1] left out (the bound kid), [2] first sightings (the palette sent), [3] no
 * source key, [4] CLUT pages drawn, [5] lookups that found the bound kid's palette, [6] of them put again in a new
 * frame, [7] the consumer's fills, [8] the consumer's loads with no slot (its cache full), [9] check mode's compares,
 * [10] of them the kept palette differed, [11] the conversion now differed, [12] check mode's loads with no palette
 * bound to compare, [13] kids taken over by another key.
 * #466: srcopn= is 32 by default, not 96.  The two caches split one slot numbering, so every slot the consumer keeps is
 * one the worker's cache (every load srcop does not take: no source key, drawn CLUT pages, another op's) cannot fill.
 * With 96 the worker had 160, and a busy frame binds more: Traverse Town's hotel with a speech window open and its
 * second district ran the worker's cache full ("palette caches full: worker N" in the srcop= line), and a load with no
 * slot is drawn with no palette: the speech bubble and the HP gauge were not seen.  The consumer's cache holds the kids'
 * palettes, a few a frame (at most 8 filled in a watchdog window on batch 110's routes, 14 in a whole tt2 run with 16
 * slots), so 32 leaves the worker 224 (cmdbuf_test palroom: a frame's 200 palettes) */
int kh1_pipes_srcop = 1;
int kh1_pipes_srcopn = 32; /* (the consumer's slots, 16 to 128) */
u32 kh1_pipes_so_n[14];
int kh1_gsmem_clut_keyed(u32 lo, u32 hi, u32 texa_lo, u32 texa_hi, u32 *out);
#define SO_SLOT (-7) /* (a_pslot: the bound palette is the keyed one, so_bkid; the consumer knows its slot) */
#define SO_KIDS 512
#define SO_FR 3
static int so_on;           /* (srcop as the recorder was made) */
static u32 so_base, so_cnt; /* (the consumer's slots) */
static struct { u32 how, ta, tb, k[4]; } so_w[SO_KIDS];
static u32 so_seq, so_bkid, so_bhow, so_bta, so_btb, so_blo, so_bhi, so_bframe;
static KH1PalCache *kpal;
typedef struct { u32 n, gen; s32 slot; u32 col[256]; } SoPal;
static SoPal *so_c;            /* (the consumer's: a kid's palette and its slot) */
static u32 (*so_fr)[256];      /* (the consumer's fills by frame copy and slot, SO_FR x so_cnt) */
static u8 *so_frh;
static u32 so_fw, so_last;     /* (the copy the frame being recorded fills; the one the last frame op ended) */
static volatile u32 so_rd;     /* (the copy the hook running now reads) */
static u32 so_buf[256], so_cbuf[512];
static int so_ck_on;
static u32 so_ck_kid, so_ck_n;
/* how a TEX0 reads the CLUT buffer (CPSM, entries, CSA; 0: not indexed) and TEXA as the conversion reads it */
static u32 so_how(u32 lo, u32 hi, u32 *ta, u32 *tb) {
    u32 psm = lo >> 20 & 63, cpsm = hi >> 19 & 15, csa = hi >> 24 & 31, b8 = psm == 0x13 || psm == 0x1B;
    if (!(b8 || psm == 0x14 || psm == 0x24 || psm == 0x2C) || hi >> 23 & 1) return 0;
    if (cpsm == 1) cpsm = 0;
    if (cpsm) *ta &= 0x80FF, *tb &= 0xFF;
    else *ta = *tb = 0;
    return 1u << 31 | cpsm | (b8 ? 256u : 16u) << 4 | csa << 16;
}
static u32 so_idx(u32 how, u32 ta, u32 tb, const u32 *k) {
    u32 h = k[0] ^ k[1] * 3 ^ k[2] * 5 ^ k[3] * 7 ^ how * 9 ^ ta * 11 ^ tb * 13;
    h ^= h >> 16;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    return h & (SO_KIDS - 1);
}
static void r_kclut(const u32 *a, const u32 *d, u32 nqw) {
    SoPal *e = &so_c[a[2] & (SO_KIDS - 1)];
    s32 slot = -1;
    int fill = 0;
    (void)nqw;
    if (a[3]) {
        memcpy(e->col, d, a[3] * 4);
        e->n = a[3];
        e->slot = -1;
    }
    if (e->n) {
        if (e->slot >= 0 && kpal->slot[e->slot].gen == e->gen && kpal->slot[e->slot].n == e->n) {
            slot = e->slot;
            kh1_palcache_hit(kpal, slot);
        } else {
            slot = kh1_palcache_get(kpal, e->col, e->n, &fill);
            e->slot = slot;
            e->gen = slot >= 0 ? kpal->slot[slot].gen : 0;
        }
    }
    if (fill) {
        u32 j = so_fw * so_cnt + (u32)slot - so_base;
        memcpy(so_fr[j], kpal->slot[slot].col, 1024);
        so_frh[j] = 1;
        kh1_pipes_so_n[7]++;
    }
    if (slot < 0) kh1_pipes_so_n[8]++;
    if (a[5] & 1) kh1_cmd_palette(rec, a[0], a[1], slot, fill);
    else kh1_cmd_clut(rec, a[0], a[1], slot, fill);
}
static void r_kchk(const u32 *a, const u32 *d, u32 nqw) {
    SoPal *e = &so_c[a[0] & (SO_KIDS - 1)];
    (void)nqw;
    if (a[1]) {
        memcpy(e->col, d, a[1] * 4);
        e->n = a[1];
        d += a[1];
    }
    kh1_pipes_so_n[9]++;
    kh1_pipes_so_n[10] += e->n != a[2] || memcmp(e->col, d, a[2] * 4) != 0;
}
/* the consumer's frame ends (frame_begin, in order with its ops): its cache's frame, and the next copy for fills
 * (#432: srctex's texture cache and its fills' copy too) */
static void st_frame(int rotate);
static void so_frame(void) {
    st_frame(so_on == 1);
    if (so_on != 1) return;
    so_last = so_fw;
    kh1_palcache_frame(kpal);
    so_fw = (so_fw + 1) % SO_FR;
    memset(so_frh + so_fw * so_cnt, 0, so_cnt);
}
static void so_init(void) {
    const char *e;
#ifndef __vita__
    if ((e = getenv("KH1_HOST_SRCOP")) != 0) kh1_pipes_srcop = (int)strtoul(e, 0, 0);
    if ((e = getenv("KH1_HOST_SRCOPN")) != 0) kh1_pipes_srcopn = (int)strtoul(e, 0, 0);
#else
    (void)e;
#endif
    so_on = kh1_pipes_srcop == 1 || kh1_pipes_srcop == 2 ? kh1_pipes_srcop : 0;
    if (!so_on) return;
    so_cnt = (u32)(kh1_pipes_srcopn < 16 ? 16 : kh1_pipes_srcopn > 128 ? 128 : kh1_pipes_srcopn);
    so_base = KH1_PALCACHE_SLOTS - so_cnt;
    so_c = (SoPal *)calloc(SO_KIDS, sizeof *so_c);
    if (so_on == 1) {
        kpal = (KH1PalCache *)calloc(1, sizeof *kpal);
        so_fr = (u32 (*)[256])malloc(SO_FR * so_cnt * 1024);
        so_frh = (u8 *)calloc(SO_FR * so_cnt, 1);
    }
    if (!so_c || (so_on == 1 && (!kpal || !so_fr || !so_frh))) {
        so_on = 0;
        return;
    }
    if (so_on == 1) {
        kh1_palcache_init(kpal);
        kh1_palcache_range(kpal, so_base, so_cnt);
        kh1_palcache_range(pal, 0, so_base);
    }
}
/* the load by its key (1: taken; 0: it goes as before).  chk: the check mode's half, the key found and kept only */
static int so_take(u32 lo, u32 hi, int chk) {
    const KH1GsState *s = kh1_gs_state();
    u32 k[6], ta = s->texa.lo, tb = s->texa.hi, how, i, n = 0, a[6], cpsm, cbp, b8, *co;
    if (ra_on || !kh1_gsmem_pppskip || t1_in || cl_opk() != 2 || !(how = so_how(lo, hi, &ta, &tb))) return 0;
    if (!kh1_gsmem_clut_srckey(lo, hi, k)) {
        kh1_pipes_so_n[3]++;
        return 0;
    }
    cpsm = hi >> 19 & 15;
    cbp = hi >> 5 & 0x3FFF;
    b8 = (lo >> 20 & 7) == 3;
    if (cpsm == 1) cpsm = 0;
    if (kh1_gsmem_drawn(cpsm, cbp, 1, 0, 0) || kh1_gsmem_drawn(cpsm, cbp, 1, b8 ? 15 : 7, b8 ? 15 : 1)) {
        kh1_pipes_so_n[4]++;
        return 0;
    }
    i = so_idx(how, ta, tb, k);
    if (so_w[i].how != how || so_w[i].ta != ta || so_w[i].tb != tb || memcmp(so_w[i].k, k, sizeof so_w[i].k)) {
        if (!(n = (u32)kh1_gsmem_clut_keyed(lo, hi, s->texa.lo, s->texa.hi, so_cbuf))) {
            kh1_pipes_so_n[3]++;
            return 0;
        }
        kh1_pipes_so_n[13] += so_w[i].how != 0;
        if (a_pslot == SO_SLOT && so_bkid == i) a_pslot = -1; /* (its palette changes: bound by the old path next) */
        so_w[i].how = how;
        so_w[i].ta = ta;
        so_w[i].tb = tb;
        memcpy(so_w[i].k, k, sizeof so_w[i].k);
        kh1_pipes_so_n[2]++;
    }
    if (chk) {
        so_ck_on = 1;
        so_ck_kid = i;
        so_ck_n = n;
        return 0;
    }
    co = kh1_pipes_clop[2];
    co[0]++;
    kh1_pipes_ra_cap[0] = 0;
    kh1_pipes_clut_n++;
    kh1_pipes_cls_n[0][cls_clut(lo, hi)]++;
    if (!n && a_pslot == SO_SLOT && so_bkid == i && lo == so_blo && hi == so_bhi && pal->frame == so_bframe) {
        kh1_pipes_clut_skipped++;
        co[1]++;
        kh1_pipes_so_n[1]++;
        return 1;
    }
    nat_flush(); /* a joined native op first (2026-10-31) */
    if (cl_valid && kh1_recq_puts == cl_after) co[6]++;
    co[3]++;
    a[0] = lo;
    a[1] = hi;
    a[2] = i;
    a[3] = n;
    a[4] = ++so_seq; /* (never joined with the op before) */
    a[5] = 0;
    kh1_recq_put(r_kclut, a, 6, n ? so_cbuf : 0, n / 4);
    cl_after = kh1_recq_puts;
    cl_valid = 1;
    cb_put = 1;
    a_pslot = SO_SLOT;
    pk_col = 0; /* (#459) */
    so_bkid = i;
    so_bhow = how;
    so_bta = ta;
    so_btb = tb;
    so_blo = lo;
    so_bhi = hi;
    so_bframe = pal->frame;
    oc_ok = 0;
    rp_ok = 0;
    rp_first = 0;
    pc_ok = 0;
    pc_c = 0;
    tex_look = pal_look = 1;
    tl_why = TL_CLUT;
    kh1_pipes_so_n[0]++;
    return 1;
}
/* the check mode's other half, the old path done: the palette it bound against the kid's */
static void so_post(u32 lo, u32 hi) {
    u32 a[4], n, i;
    if (!so_ck_on) return;
    so_ck_on = 0;
    if (a_pslot < 0 || !(n = pal->slot[a_pslot].n)) {
        kh1_pipes_so_n[12]++;
        return;
    }
    {
        const KH1GsState *s = kh1_gs_state();
        u32 m = (u32)kh1_gsmem_clut_keyed(lo, hi, s->texa.lo, s->texa.hi, so_buf);
        kh1_pipes_so_n[11] += m != n || memcmp(so_buf, pal->slot[a_pslot].col, n * 4) != 0;
    }
    for (i = 0; i < n; i++) so_cbuf[so_ck_n + i] = pal->slot[a_pslot].col[i];
    a[0] = so_ck_kid;
    a[1] = so_ck_n;
    a[2] = n;
    a[3] = ++so_seq;
    kh1_recq_put(r_kchk, a, 4, so_cbuf, (so_ck_n + n) / 4);
}
/* #424: the srcop= line (the Vita's watchdog by window, from its own copy of the counts; the host's at the end) */
const char *kh1_pipes_so_line(void) {
    static char t[640];
    static u32 l[14], lf[2];
    u32 n[14], f[2], i;
    for (i = 0; i < 14; i++) n[i] = kh1_pipes_so_n[i] - l[i], l[i] = kh1_pipes_so_n[i];
    f[0] = pal ? pal->full : 0;
    f[1] = kpal ? kpal->full : 0;
    snprintf(t, sizeof t, "srcop=%d (%u slots of its own): %u w_ppp CLUT loads put by their source key, %u left out (the bound "
        "key), %u keys sent; not taken: %u no source key, %u CLUT pages drawn; lookups: %u found the bound key's "
        "palette, %u of them put again in a new frame; the consumer: %u palettes filled, %u loads with no slot; "
        "palette caches full: worker %u, consumer %u; %u keys taken over; check: %u compared, %u differ, %u "
        "conversions differ, %u with no palette bound", so_on, so_on == 1 ? so_cnt : 0, n[0], n[1], n[2], n[3],
        n[4], n[5], n[6], n[7], n[8], f[0] - lf[0], f[1] - lf[1], n[13], n[9], n[10], n[11], n[12]);
    lf[0] = f[0];
    lf[1] = f[1];
    return t;
}
/* #432 (docs/emulation-map.md "Step 4b: the texture ops by source key"; config srctex=, srctexn=, host KH1_HOST_SRCTEX,
 * KH1_HOST_SRCTEXN; 1 the default): a w_ppp texture lookup whose texels a source key names (kh1_gsmem_tex_src) and
 * that the sources can give whole is answered on the recording queue's consumer, with no texture cache and no GS
 * memory read on the GS worker.  The worker asks for the key and for where each texel lies in the sources: one
 * binding that is exactly the texture is one rectangle (its source address is the key's first word); a texture over
 * several bindings, or with never written blocks, is a list of its block-sized cells, each the source address of the
 * cell's top left texel and the source's row length (kh1_gsmem_tex_src_cells, weak: a gsmem.c without it leaves those
 * lookups to the worker).  A cell's binding must read its bytes in the texture's own PSM (CT32, T8 or T4); a view in
 * another PSM, a block stored since (#419's kept blocks: their source may be freed) and a target are left to the
 * worker.  The lookup puts an r_ktex op with TEX0, the key and the cells.  The consumer owns a texture cache of its
 * own (ktex: the last srctexn= slots of the GPU's texture numbering, the worker's cache the others, and a budget of
 * its own taken from the worker's), resolves the key with kh1_texcache_get_key and fills a new entry from the cells
 * (st_fill, objtex's ot_fill pattern), and binds it (kh1_cmd_texture); a fill's texels go to a copy of the frame's
 * (SO_FR frames deep, srcop's rotation), which kh1_pipes_frame_texels hands to the frame's hook.  A kept copy that may
 * be a cell's source (gsimage.c's w_big_drop) gives its bindings up on the worker as before, and is freed only after
 * the consumer has run every op put before the drop (r_kdrop hands it back; st_drain frees it as gsmem.c's rule
 * says).  Every other lookup goes as before.  0: off, as before; 2: the check mode: every lookup goes as before, and
 * those srctex=1 would put are also put with the hash of the worker's answer: the consumer fills from the cells and
 * compares (kh1_pipes_st_n[10]), and compares its cache's entry for the key ([11]).
 * kh1_pipes_st_n: [0] lookups put by key, [1] of them one binding, [2] cells, [3] not taken: no source key, [4] not
 * taken: no cells (a view, a kept block, no kh1_gsmem_tex_src_cells), [5] not taken: too large, [6] the consumer's
 * answers by its cache, [7] its fills, [8] its lookups with no slot (cache full), [9] check mode's compares, [10] of
 * them the fill differed, [11] the entry differed, [12] check mode's lookups the worker kept no texture for, [13] kept
 * copies given up through the consumer, [14] of them freed after it, [15] left unfreed (the hand back full) */
int kh1_pipes_srctex = 1;
int kh1_pipes_srctexn = 32; /* (the consumer's slots, 8 to 128) */
/* #492 (docs/emulation-map.md "Step 4b", "A repeated lookup"; config srckeep=, host KH1_HOST_SRCKEEP; 1 the default): what
 * st_take found is remembered in two tables.  sk_t, by TEX0: the stamp of the texture's pages and the answer, so a repeat
 * makes no key and walks no cells.  sk_p, by TEX0 and source key: the cells, so a texture bound again (another stamp, the
 * same key: slots shared by textures in turn) walks none.  An answer dies with what made it true: another stamp (every
 * upload, copy, store of other bytes and draw into the pages moves it), another layout (TEX0's TBP, TBW, PSM, TW, TH;
 * TEXA and the CLUT change no texel of CT32, T8 or T4), a kept copy given up that one of its cells lies in (sk_drop: the
 * buffer is freed after the consumer has run the ops put before).  A block stored from its source, or left by it, moves no
 * stamp and no key but its cell is gone (the source may change after): then (sk_epoch) the cells are walked again.  While
 * no block was, a key names the same cells: it is made of each block's source address, row length, PSM and place, and no
 * block can have become a stored one's kept identity.  A lookup that could not be put is remembered too, until a block is
 * put back to wait in its source (srcwait): a stale one only leaves the lookup to the worker, as before.  0: the key and
 * the cells at every lookup.  With srctex=2 each remembered answer is also found afresh and compared.
 * kh1_pipes_sk_n: [0] put with the remembered key and cells, [1] with a new key and the cells remembered for it, [2] not
 * put, as remembered, [3] the cells walked (or one binding), [4] put but too many cells to remember, [5] cells given up
 * with a kept copy, [6] srctex=2's compares, [7] of them different (must stay 0), [8] remembered as not put, afresh it
 * would be */
int kh1_pipes_srckeep = 1;
u32 kh1_pipes_sk_n[9];
u32 kh1_pipes_st_n[16];
int kh1_gsmem_tex_src_cells(u32 lo, u32 hi, u32 *cells, u32 max) __attribute__((weak));
#define ST_CELLS 1024u           /* (cells an op carries at most) */
#define ST_TEXELS (256u << 10)   /* (a texture's texels at most: the consumer's scratch) */
#define ST_BUDGET (1u << 20)     /* (the consumer's budget, texels, at most a quarter of the worker's) */
#define ST_SLOT (-9)             /* (lt_tex: the consumer's answer) */
static int st_on;
static u32 st_base, st_cnt, st_cut; /* (st_cut: the texels the consumer's budget takes off the worker's) */
/* #511: srctex=2's check of the worker's share: [0] frames, [1] their own textures past its texels, [2] past its slots
 * (both must stay 0), [3] the most texels of a frame, [4] the most entries */
u32 kh1_pipes_sh_n[5];
static KH1TexCache *ktex;
static u32 st_cells[ST_CELLS * 2 + 4];
static u32 *st_fb[SO_FR], st_fcap[SO_FR], st_fused[SO_FR]; /* (the consumer's fills by frame copy: texels, offsets) */
static u32 st_foff[SO_FR][128];                           /* (1 + the slot's texels' offset in st_fb; 0 none) */
static u32 *st_ckbuf;
#define ST_RING 4096u
static struct { u32 lo, hi, bytes; } st_ring[ST_RING]; /* (kept copies the consumer is done with, back to the worker) */
static u32 st_rh, st_rt;
typedef struct { u32 lo, hi, mode, n; const u32 *c; } StFill;
static u32 st_bw(u32 psm) { return psm == KH1_PSMT4 ? 32 : psm == KH1_PSMT8 ? 16 : 8; }
static u32 st_bh(u32 psm) { return psm == KH1_PSMCT32 ? 8 : 16; }
/* the texels from the cells (texcache.h's KH1TexFill: as KH1TexRead gives them, CT32's word, T8 / T4's index) */
static int st_fill(u32 *out, void *ctx) {
    const StFill *f = (const StFill *)ctx;
    u32 psm = f->lo >> 20 & 63, W = 1u << (f->lo >> 26 & 15), H = 1u << ((f->lo >> 30 | f->hi << 2) & 15);
    u32 bw = W, bh = H, cx, cy, k = 0, x, y;
    if (f->mode) {
        bw = st_bw(psm) < W ? st_bw(psm) : W;
        bh = st_bh(psm) < H ? st_bh(psm) : H;
    }
    for (cy = 0; cy < H; cy += bh)
        for (cx = 0; cx < W; cx += bw, k++) {
            u32 *o = out + cy * W + cx, s = f->c[2 * k + 1];
            const u8 *p = (const u8 *)(unsigned long)f->c[2 * k];
            if (k >= f->n) return -1;
            for (y = 0; y < bh; y++, o += W) {
                if (!p) { /* (a never written block: zeros) */
                    memset(o, 0, bw * 4);
                    continue;
                }
                switch (psm) {
                case KH1_PSMT8:
                    for (x = 0; x < bw; x++) o[x] = p[x];
                    break;
                case KH1_PSMT4:
                    for (x = 0; x < bw; x++) o[x] = p[x >> 1] >> (x & 1) * 4 & 15;
                    break;
                default: memcpy(o, p, bw * 4); break;
                }
                p += s;
            }
        }
    return 0;
}
/* #517 (docs/emulation-map.md "A frame past the budget"; config texthin=, host KH1_HOST_TEXTHIN; 1 the default): a
 * texture the cache refuses is a loose one, whose texels the GPU's side reads from GS memory as the frame leaves it, so
 * it shows what was uploaded over it later in the frame.  1: a frame that draws more textures than the budget holds is
 * not refused any: the cache gives back the texels of entries the GPU has already (texcache.c thin), and nothing is
 * allocated beyond the budget.  And a texture past the consumer's slots (srctex=1) is not put to it but answered by the
 * worker's cache (st_admit): the consumer's refusal was a loose one too, read from pages the frame copy may have left
 * out.  What is still refused is a frame that decodes more than the budget, one that draws every slot of the worker's,
 * no memory even so, and a TEX0 over 1024 texels: those are counted, each compared at the frame's end with its pages'
 * content version at the lookup (th_loose).  0: refused, as before (counted too).  2: check mode: 1, and every lookup
 * an entry without texels answers has GS memory's texels hashed against the entry's, and the hash of what the GPU's side
 * was given for its slot against it; and the refused textures' texels are compared at the frame's end.
 * kh1_pipes_th_n: [0] lookups an entry without its texels answered, [1] the consumer's, [2] lookups not put to the
 * consumer, [3] refused textures (each once a frame), [4] of them stored to after the lookup, [5] past the table;
 * check: [6] lookups compared with GS memory, [7] differ, [8] compared with what the GPU's side was given, [9] differ,
 * [10] the consumer's compared with its cells, [11] differ, [12] refused textures compared at the frame's end, [13]
 * differ; of [3] and [4], [14] and [15] TEX0s over 1024 texels (the renderer reads 1024 of them, whatever the draw samples:
 * 32768 x 4096 is every page of GS memory, which any upload stores to); [16] of [3], TEX0s of a format the GS has not
 * (nothing to read, so nothing to follow or compare) */
int kh1_pipes_texthin = 1;
u32 kh1_pipes_th_n[17];
/* the consumer: the key resolved in its own cache (srctex=1, bound) or compared (srctex=2) */
static void r_ktex(const u32 *a, const u32 *d, u32 nqw) {
    StFill f;
    const u32 *t;
    s32 slot = -1;
    int decoded = 0;
    (void)nqw;
    f.lo = a[0];
    f.hi = a[1];
    f.mode = a[5] >> 16;
    f.n = a[5] & 0xFFFF;
    f.c = d;
    t = kh1_texcache_get_key(ktex, a[0], a[1], a + 2, st_fill, &f, &decoded);
    slot = ktex->last; /* (-1: refused) */
    if (!t && slot >= 0) { /* #517: an entry without its texels */
        kh1_pipes_th_n[1]++;
        if (kh1_pipes_texthin == 2 && !st_fill(ktex->scratch, &f)) {
            kh1_pipes_th_n[10]++;
            kh1_pipes_th_n[11] += kh1_texcache_hash(ktex->scratch, ktex->slot[slot].n) != ktex->slot[slot].hash;
        }
    }
    if (st_on == 2) { /* (check mode: a fill now, and the cache's entry, against the worker's answer) */
        u32 n = 1u << (a[0] >> 26 & 15) << ((a[0] >> 30 | a[1] << 2) & 15);
        if (a[8] == ~0u) {
            kh1_pipes_st_n[12]++;
            return;
        }
        kh1_pipes_st_n[9]++;
        if (!st_ckbuf || st_fill(st_ckbuf, &f) || n != a[8] || kh1_texcache_hash(st_ckbuf, n) != a[7])
            kh1_pipes_st_n[10]++;
        if (slot < 0 || ktex->slot[slot].n != a[8] || ktex->slot[slot].hash != a[7]) kh1_pipes_st_n[11]++;
        return;
    }
    if (slot < 0) kh1_pipes_st_n[8]++;
    else if (decoded) kh1_pipes_st_n[7]++;
    else kh1_pipes_st_n[6]++;
    if (decoded && slot >= 0 && (u32)slot >= st_base && (u32)slot - st_base < st_cnt) {
        u32 n = ktex->slot[slot].n, w = so_fw, need = st_fused[w] + n;
        if (need > st_fcap[w]) { /* (the copy the hook reads is another: this one grows in place) */
            u32 cap = need + (need >> 1) + (64u << 10);
            u32 *nb = (u32 *)realloc(st_fb[w], cap * 4);
            if (!nb) {
                kh1_pipes_st_n[8]++;
                slot = -1;
                goto bind;
            }
            st_fb[w] = nb;
            st_fcap[w] = cap;
        }
        memcpy(st_fb[w] + st_fused[w], t, n * 4);
        st_foff[w][(u32)slot - st_base] = 1 + st_fused[w];
        st_fused[w] = need;
    }
bind:
    kh1_cmd_texture(rec, a[0], a[1], slot, decoded && slot >= 0, decoded && slot >= 0 ? ktex->slot[slot].n : 0);
}
/* the consumer: a kept copy no op it has still to run reads, handed back to the worker (st_drain) */
static void r_kdrop(const u32 *a, const u32 *d, u32 nqw) {
    u32 h = st_rh;
    (void)d;
    (void)nqw;
    if (h - __atomic_load_n(&st_rt, __ATOMIC_ACQUIRE) >= ST_RING) {
        kh1_pipes_st_n[15]++; /* (never freed: no op can read it after this, but the worker cannot be told) */
        return;
    }
    st_ring[h % ST_RING].lo = a[0];
    st_ring[h % ST_RING].hi = a[1];
    st_ring[h % ST_RING].bytes = a[2];
    __atomic_store_n(&st_rh, h + 1, __ATOMIC_RELEASE);
}
/* the worker: the kept copies the consumer is done with, freed as gsmem.c frees a copy given up (after the frame copy
 * whose notes may point into it) */
static void st_drain(void) {
    u32 t = st_rt, h = __atomic_load_n(&st_rh, __ATOMIC_ACQUIRE);
    for (; t != h; t++) {
        unsigned long long p = (unsigned long long)st_ring[t % ST_RING].hi << 32 | st_ring[t % ST_RING].lo;
        kh1_gsmem_src_forget((const void *)(unsigned long)p, st_ring[t % ST_RING].bytes, 1);
        kh1_pipes_st_n[14]++;
    }
    __atomic_store_n(&st_rt, t, __ATOMIC_RELEASE);
}
/* #492 (srckeep, above) */
#define SK_N 64u
#define SK_P 32u
#define SK_CELLS 256u /* (cells an entry holds at most: 256 x 256 T8) */
typedef struct {
    u32 lo, hi, epoch, key[3], id, m, mode; /* (id 0: free) */
    u32 c[SK_CELLS * 2 + 4];
} StCells;
static struct {
    u32 lo, hi, stamp, id, wait; /* id: its sk_p entry's, when put */
    u8 ok, why, p;               /* why: 0 it was put, else kh1_pipes_st_n's index of the reason */
} sk_t[SK_N];
static StCells *sk_p;
static u32 sk_id, sk_next;
static u32 sk_at(u32 lo, u32 hi) { return ((lo ^ hi << 13) * 0x9E3779B1u) >> 26; }
/* moves when a block a binding held was stored from it or left it (a cell that was there may be gone) */
static u32 sk_epoch(void) { return kh1_gsmem_src_stored + kh1_gsmem_srchash_skip; }
static void sk_drop(const void *p, u32 bytes) {
    u32 i, j, a = (u32)(unsigned long)p;
    for (i = 0; i < SK_P; i++)
        for (j = 0; sk_p[i].id && j < sk_p[i].m; j++)
            if (sk_p[i].c[2 * j] - a < bytes) {
                sk_p[i].id = 0;
                kh1_pipes_sk_n[5]++;
            }
}
/* gsimage.c's w_big_drop (weak there): with srctex on, the copy's bindings given up now, the buffer after the consumer */
int kh1_pipes_st_drop(const void *p, u32 bytes) {
    u32 a[4];
    unsigned long long q = (unsigned long)p;
    if (!st_on || !rec) return 0;
    kh1_gsmem_src_forget(p, bytes, 0);
    if (sk_p) sk_drop(p, bytes); /* (#492) */
    a[0] = (u32)q;
    a[1] = (u32)(q >> 32);
    a[2] = bytes;
    a[3] = ++so_seq; /* (never joined) */
    nat_flush();
    kh1_recq_put(r_kdrop, a, 4, 0, 0);
    kh1_pipes_st_n[13]++;
    st_drain();
    return 1;
}
static void st_init(void) {
    const char *e;
#ifndef __vita__
    if ((e = getenv("KH1_HOST_SRCTEX")) != 0) kh1_pipes_srctex = (int)strtoul(e, 0, 0);
    if ((e = getenv("KH1_HOST_SRCTEXN")) != 0) kh1_pipes_srctexn = (int)strtoul(e, 0, 0);
    if ((e = getenv("KH1_HOST_SRCKEEP")) != 0) kh1_pipes_srckeep = (int)strtoul(e, 0, 0);
    if ((e = getenv("KH1_HOST_TEXLEND")) != 0) kh1_texcache_lend = (int)strtoul(e, 0, 0); /* (#511) */
#else
    (void)e;
#endif
    st_on = kh1_pipes_srctex == 1 || kh1_pipes_srctex == 2 ? kh1_pipes_srctex : 0;
    if (!st_on || !tex_ok || sizeof(void *) != 4) { /* (the cells carry 32-bit addresses) */
        st_on = 0;
        return;
    }
    st_cnt = (u32)(kh1_pipes_srctexn < 8 ? 8 : kh1_pipes_srctexn > 128 ? 128 : kh1_pipes_srctexn);
    if (st_cnt > tex->capacity / 2) st_cnt = tex->capacity / 2;
    st_base = tex->capacity - st_cnt;
    ktex = (KH1TexCache *)calloc(1, sizeof *ktex);
    if (st_on == 2) st_ckbuf = (u32 *)malloc(ST_TEXELS * 4);
    if (!ktex || kh1_texcache_init_scratch(ktex, ST_TEXELS) || (st_on == 2 && !st_ckbuf)) {
        st_on = 0;
        return;
    }
    {
        u32 b = kh1_texcache_budget / 4 < ST_BUDGET ? kh1_texcache_budget / 4 : ST_BUDGET;
        if (st_on == 1) {
            kh1_texcache_range(ktex, st_base, st_cnt, b, 0);
            kh1_texcache_range(tex, 0, st_base, 0, b); /* (the worker's: the other slots, its budget less the consumer's) */
        } else
            kh1_texcache_range(ktex, st_base, st_cnt, b, 0); /* (check mode: binds nothing; #511: srctex=1's room) */
        st_cut = b;
        tex->own_on = st_on == 2;
    }
    ktex->thin = tex->thin ? 2 : 0; /* #517 (r_ktex copies a fill's texels at once) */
    if (kh1_pipes_srckeep) sk_p = (StCells *)calloc(SK_P, sizeof *sk_p); /* (#492; none: as srckeep=0) */
}
/* TEX0's source key and how its texels lie: *w 1 one binding, 2 cells; 0, else kh1_pipes_st_n's index of why it cannot
 * be put */
static u32 st_key(u32 lo, u32 hi, u32 *key, int *w) {
    u32 psm = lo >> 20 & 63, tw = lo >> 26 & 15, th = (lo >> 30 | hi << 2) & 15;
    if (!(*w = kh1_gsmem_tex_src(lo, hi, key))) return 3;
    if (tw > 10 || th > 10 || 1u << tw << th > ST_TEXELS) return 5;
    if (psm != KH1_PSMCT32 && psm != KH1_PSMT8 && psm != KH1_PSMT4) return 4;
    return 0;
}
/* its cells into c, *m of them; 0 or why not */
static u32 st_walk(u32 lo, u32 hi, const u32 *key, int w, u32 *c, u32 *m) {
    int n;
    if (w == 1) { /* (one binding is the texture, in its PSM, from its first byte: key[0]) */
        u32 psm = lo >> 20 & 63, W = 1u << (lo >> 26 & 15);
        c[0] = key[0];
        c[1] = psm == KH1_PSMT4 ? W / 2 : psm == KH1_PSMT8 ? W : W * 4;
        *m = 1;
        return 0;
    }
    if (!kh1_gsmem_tex_src_cells) return 4;
    n = kh1_gsmem_tex_src_cells(lo, hi, c, ST_CELLS);
    *m = n > 0 ? (u32)n : 0;
    return n > 0 ? 0 : n == -2 ? 5 : 4;
}
/* (srctex=2) a remembered answer (p; 0: not put) against one found afresh: put or not, the key and the cells */
static void sk_check(u32 lo, u32 hi, const StCells *p) {
    static u32 c[ST_CELLS * 2 + 4];
    u32 key[3], m = 0, why;
    int w;
    if (!(why = st_key(lo, hi, key, &w))) why = st_walk(lo, hi, key, w, c, &m);
    kh1_pipes_sk_n[6]++;
    if (!p) kh1_pipes_sk_n[8] += !why;
    else kh1_pipes_sk_n[7] += why || p->mode != (w != 1) || m != p->m || memcmp(key, p->key, sizeof key) || memcmp(c, p->c, 8 * m);
}
/* #517 (texthin, above) */
#define SA_N 256u /* (over the 128 slots the consumer has at most) */
static struct { u32 lo, hi, key[3], frame; } sa_t[SA_N]; /* the textures put to the consumer in the worker's frame */
static u32 sa_frame, sa_cnt;
/* 1 when the consumer has a slot for it: each texture put this frame has one of its own at most */
static int st_admit(u32 lo, u32 hi, const u32 *key) {
    u32 f = tex->frame, i;
    if (!kh1_pipes_texthin) return 1;
    if (sa_frame != f) {
        sa_frame = f;
        sa_cnt = 0;
    }
    for (i = (lo ^ hi << 13 ^ key[0] >> 4 ^ key[1]) * 0x9E3779B1u >> 24; sa_t[i].frame == f; i = (i + 1) & (SA_N - 1))
        if (sa_t[i].lo == lo && sa_t[i].hi == hi && sa_t[i].key[0] == key[0] && sa_t[i].key[1] == key[1] &&
            sa_t[i].key[2] == key[2])
            return 1;
    if (sa_cnt >= st_cnt) {
        kh1_pipes_th_n[2]++;
        return 0;
    }
    sa_t[i].lo = lo;
    sa_t[i].hi = hi;
    memcpy(sa_t[i].key, key, sizeof sa_t[i].key);
    sa_t[i].frame = f;
    sa_cnt++;
    return 1;
}
/* the lookup by its key (1: put; 0: it goes as before); stamp: its pages'.  wslot: the check mode's half, put with the
 * worker's answer */
static int st_take(u32 lo, u32 hi, u32 stamp, s32 wslot) {
    u32 keyb[3], *key = keyb, *c = st_cells, a[9], m = 0, why, i = 0, j, h2 = hi & 3, known = 0;
    StCells *p = 0;
    int w = 2;
    if (ra_on || !kh1_gsmem_pppskip || t1_in || cl_opk() != 2) return 0;
    if (sk_p) { /* #492 (srckeep) */
        i = sk_at(lo, h2);
        if (sk_t[i].ok && sk_t[i].lo == lo && sk_t[i].hi == h2 && sk_t[i].stamp == stamp) {
            if (sk_t[i].why) {
                if (sk_t[i].wait == kh1_gsmem_src_wait[2]) {
                    if (st_on == 2) sk_check(lo, hi, 0);
                    kh1_pipes_sk_n[2]++;
                    kh1_pipes_st_n[sk_t[i].why]++;
                    return 0;
                }
            } else if (sk_p[sk_t[i].p].id == sk_t[i].id) {
                p = &sk_p[sk_t[i].p];
                if (!p->mode || p->epoch == sk_epoch()) {
                    kh1_pipes_sk_n[0]++;
                    goto kept;
                }
                memcpy(key, p->key, sizeof keyb); /* (the same key; its cells again) */
                known = 1;
            }
        }
    }
    why = known ? 0 : st_key(lo, hi, key, &w);
    if (!why && sk_p) {
        if (!p)
            for (j = 0; j < SK_P; j++)
                if (sk_p[j].id && sk_p[j].key[0] == key[0] && sk_p[j].key[1] == key[1] && sk_p[j].key[2] == key[2] &&
                    sk_p[j].lo == lo && sk_p[j].hi == h2 && sk_p[j].mode == (w != 1)) {
                    p = &sk_p[j];
                    break;
                }
        if (p && (w == 1 || p->epoch == sk_epoch())) { /* (the same key, no block stored since: the same cells) */
            kh1_pipes_sk_n[1]++;
            sk_t[i].lo = lo;
            sk_t[i].hi = h2;
            sk_t[i].stamp = stamp;
            sk_t[i].id = p->id;
            sk_t[i].p = (u8)(p - sk_p);
            sk_t[i].why = 0;
            sk_t[i].ok = 1;
            goto kept;
        }
    }
    if (!why) why = st_walk(lo, hi, key, w, st_cells, &m);
    if (sk_p) {
        kh1_pipes_sk_n[3]++;
        sk_t[i].lo = lo;
        sk_t[i].hi = h2;
        sk_t[i].stamp = stamp;
        sk_t[i].wait = kh1_gsmem_src_wait[2];
        sk_t[i].why = (u8)why;
        sk_t[i].ok = why || m <= SK_CELLS;
        if (!sk_t[i].ok) kh1_pipes_sk_n[4]++;
        else if (!why) {
            if (!p) p = &sk_p[sk_next++ % SK_P];
            p->lo = lo;
            p->hi = h2;
            memcpy(p->key, key, sizeof p->key);
            p->epoch = sk_epoch();
            p->mode = w != 1;
            p->m = m;
            memcpy(p->c, st_cells, 8 * m);
            if (!++sk_id) sk_id = 1;
            p->id = sk_t[i].id = sk_id;
            sk_t[i].p = (u8)(p - sk_p);
        }
    }
    if (why) {
        kh1_pipes_st_n[why]++;
        return 0;
    }
    goto put;
kept:
    if (st_on == 2) sk_check(lo, hi, p);
    key = p->key;
    c = p->c;
    m = p->m;
    w = p->mode ? 2 : 1;
put:
    if (!st_admit(lo, h2, key)) return 0; /* #517 */
    a[0] = lo;
    a[1] = hi;
    a[2] = key[0];
    a[3] = key[1];
    a[4] = key[2];
    a[5] = (w != 1 ? 1u << 16 : 0) | m;
    a[6] = ++so_seq; /* (never joined) */
    a[7] = wslot >= 0 ? tex->slot[wslot].hash : 0;
    a[8] = wslot >= 0 ? tex->slot[wslot].n : ~0u;
    c[2 * m] = c[2 * m + 1] = c[2 * m + 2] = c[2 * m + 3] = 0;
    nat_flush(); /* a joined native op first (2026-10-31) */
    kh1_recq_put(r_ktex, a, 9, c, (2 * m + 3) / 4);
    kh1_pipes_st_n[0]++;
    kh1_pipes_st_n[w != 1 ? 2 : 1]++;
    return 1;
}
/* the consumer's frame ends (so_frame): its cache's frame, and (srctex=1) the next copy for fills; rotate: srcop moves
 * the copies itself */
static void st_frame(int rotate) {
    if (st_on) kh1_texcache_frame(ktex);
    if (st_on != 1) return;
    if (!rotate) {
        so_last = so_fw;
        so_fw = (so_fw + 1) % SO_FR;
    }
    memset(st_foff[(so_fw + (rotate ? 1 : 0)) % SO_FR], 0, sizeof st_foff[0]);
    st_fused[(so_fw + (rotate ? 1 : 0)) % SO_FR] = 0;
}
/* #511: srctex=2, at the worker's frame's end: the entries its own lookups drew (those srctex=1 leaves to it) against
 * the room and the slots srctex=1 leaves its cache.  Past either, srctex=1 refuses a texture that srctex=0 keeps */
static void st_share(void) {
    u32 n, t;
    if (st_on != 2) return;
    t = kh1_texcache_own(tex, &n);
    if (!n) return;
    kh1_pipes_sh_n[0]++;
    kh1_pipes_sh_n[1] += t > kh1_texcache_frame_room(st_cut);
    kh1_pipes_sh_n[2] += n > st_base;
    if (t > kh1_pipes_sh_n[3]) kh1_pipes_sh_n[3] = t;
    if (n > kh1_pipes_sh_n[4]) kh1_pipes_sh_n[4] = n;
}
/* #432: the srctex= line (the Vita's watchdog by window; the host's at the end) */
const char *kh1_pipes_st_line(void) {
    static char t[1280];
    static u32 l[16], lf[2], lk[9], ls[4];
    u32 n[16], f[2], k[9], h[4], i;
    for (i = 0; i < 3; i++) h[i] = kh1_pipes_sh_n[i] - ls[i], ls[i] = kh1_pipes_sh_n[i];
    h[3] = (tex ? tex->lent : 0) - ls[3], ls[3] += h[3];
    for (i = 0; i < 9; i++) k[i] = kh1_pipes_sk_n[i] - lk[i], lk[i] = kh1_pipes_sk_n[i];
    for (i = 0; i < 16; i++) n[i] = kh1_pipes_st_n[i] - l[i], l[i] = kh1_pipes_st_n[i];
    f[0] = tex ? tex->full : 0;
    f[1] = ktex ? ktex->full : 0;
    snprintf(t, sizeof t, "srctex=%d (%u slots of its own): %u w_ppp texture lookups put by their source key (%u one binding, "
        "%u by cells); not taken: %u no source key, %u no cells, %u too large; the consumer: %u answered by its cache, "
        "%u filled, %u with no slot; texture caches full: worker %u, consumer %u; check: %u compared, %u fills differ, "
        "%u entries differ, %u with no worker texture; kept copies: %u given up through the consumer, %u freed after it, "
        "%u left; srckeep=%d: %u put as remembered, %u by a new key's cells, %u not put as remembered, %u found "
        "afresh, %u not remembered (cells), %u given up with a kept copy; check: %u compared, %u differ, %u could be put; "
        "the worker's share: %u textures past it kept (texlend=%d); check: %u frames, %u past its texels, %u past its "
        "slots, at most %uK texels in %u",
        st_on, st_on == 1 ? st_cnt : 0, n[0], n[1], n[2], n[3], n[4], n[5], n[6], n[7], n[8], f[0] - lf[0],
        f[1] - lf[1], n[9], n[10], n[11], n[12], n[13], n[14], n[15], sk_p != 0, k[0], k[1], k[2], k[3], k[4], k[5],
        k[6], k[7], k[8], h[3], kh1_texcache_lend, h[0], h[1], h[2], kh1_pipes_sh_n[3] >> 10, kh1_pipes_sh_n[4]);
    lf[0] = f[0];
    lf[1] = f[1];
    return t;
}
/* #459 (docs/emulation-map.md "The lookups' palettes by source key"; config palsrc=, host KH1_HOST_PALSRC; 1 the
 * default): a lookup whose palette is not the last load's own answer (clutpeek has none) read the CLUT buffer.  Those are
 * w_grec's HUD: a T8 load leaves 256 entries in the buffer and T4 draws with CLD 0 read 16 of them each by CSA, so no
 * kept conversion answered.  The buffer changes by loads alone, each a copy of its source as it was then: a store or a
 * draw into the CLUT's memory after the load does not change what a lookup reads (the GS's rule, and the read's).  So
 * the source keys of the loads the buffer holds (kh1_gsmem_clut_srckey, taken as each load is made) name the entries.
 * pk_track keeps them by row (16 halfwords, 32 rows): the last 8-bit load's (pk_base) and the 4-bit loads' since
 * (pk_row, their rows in pk_over); pk_val the rows whose load had a key.  It follows the buffer's version
 * (kh1_gsmem_rep_key's clut_ver, moved by every load that stores and by a reset): a version it did not see (dmawalk.c's
 * rac_sync replays loads with no hook) drops every row but those the next load writes, and a lookup at another version
 * than the tracked one is not keyed.  A lookup whose rows are all one load's, read in the CPSM it was loaded in, is keyed
 * by that load (source key, 8 / 4 bits, CPSM, CSA) and by how it reads (so_how: CPSM, count, CSA, TEXA); the table gives
 * the palette slot the read got for that key, while the slot's gen says it still holds it.  The slot is then bound, or
 * found bound, as the read's would be (the cache never holds one palette in two slots).  0: the buffer read, as before;
 * 2: the check mode: read as before, the keyed slot and its colours compared (kh1_pipes_pk_n[6], must stay 0).
 * kh1_pipes_ps_n: [0] answered by key, [1] by the last load's kept conversion, its slot not the bound one, [2] of both,
 * the slot bound already, [3] no key (rows of several loads, no source key, a version not seen), [4] no entry or its slot
 * gone, [5] check mode's compares, [6] of them different.
 * palhold= (host KH1_HOST_PALHOLD; 1 the default): that T8 load was put before each such draw, bound its 256 entries, and
 * the lookup bound the draw's 16 again: no draw read the first.  Now a w_grec load whose slot is known (nothing filled)
 * and whose pages no draw marked (clutbound's rule: no readback) is not put when another palette is bound by its colours
 * (pk_col: a palette op, or a load of undrawn pages): the bound slot stays, the lookup is armed as before and binds what the
 * draw reads if that is another.  2: the check mode: put as before; [8] counts the loads, [9] the lookups after one that
 * put a palette the slot held before the load already was.  [7] loads not put */
int kh1_pipes_palsrc = 1, kh1_pipes_palhold = 1;
u32 kh1_pipes_pk_n[10];
#define PK_TAB 512
typedef struct { u32 k[4], how; } PkLoad;
static PkLoad pk_base, pk_row[32];
static u32 pk_over, pk_val, pk_ver;
static struct { PkLoad l; u32 how, ta, tb, n, gen; s32 slot; } pk_t[PK_TAB];
static int pk_held;      /* (a load since the last lookup was not put) */
static s32 pk_vs = -1;   /* (palhold=2: the slot bound before the load) */
static u32 pk_kta, pk_ktb, pk_khow;
static const PkLoad *pk_kl;
static void pk_track(u32 lo, u32 hi) { /* (a load just made: TEX0 as kh1_gsmem_tex0 took it) */
    u32 g[6], k[6], cpsm = hi >> 19 & 15, csa = hi >> 24 & 31, b8 = (lo >> 20 & 7) == 3, m;
    PkLoad l;
    int got;
    kh1_gsmem_rep_key(g);
    if (g[2] == pk_ver) return; /* (nothing stored: the buffer is as tracked) */
    if (g[2] != pk_ver + 1) pk_val = 0;
    pk_ver = g[2];
    if (cpsm == 1) cpsm = 0;
    got = kh1_gsmem_clut_srckey(lo, hi, k);
    if (got) {
        memcpy(l.k, k, sizeof l.k);
        l.how = 1u << 31 | cpsm | b8 << 8 | (b8 ? 0 : csa) << 16;
    }
    if (b8) { /* (CT32: the whole buffer; CT16: its low half, the high rows not followed) */
        pk_over = 0;
        pk_val = !got ? 0 : cpsm ? 0xFFFFu : ~0u;
        if (got) pk_base = l;
        return;
    }
    m = cpsm ? 1u << csa : 0x10001u << (csa & 15);
    pk_over |= m;
    pk_val = got ? pk_val | m : pk_val & ~m;
    if (!got) return;
    if (cpsm) pk_row[csa] = l;
    else pk_row[csa & 15] = pk_row[(csa & 15) + 16] = l;
}
/* the load whose entries a lookup of TEX0 (lo, hi) reads, into pk_kl / pk_k*; the lookup's table index, -1 no key */
static int pk_key(u32 lo, u32 hi) {
    const KH1GsState *s = kh1_gs_state();
    u32 g[6], cpsm = hi >> 19 & 15, csa = hi >> 24 & 31, b8 = (lo >> 20 & 7) == 3, m, h;
    pk_kta = s->texa.lo;
    pk_ktb = s->texa.hi;
    if (!(pk_khow = so_how(lo, hi, &pk_kta, &pk_ktb)) || (b8 && csa)) return -1;
    kh1_gsmem_rep_key(g);
    if (g[2] != pk_ver) return -1;
    if (cpsm == 1) cpsm = 0;
    m = b8 ? (cpsm ? 0xFFFFu : ~0u) : cpsm ? 1u << csa : 0x10001u << (csa & 15);
    if ((pk_val & m) != m) return -1;
    if (!(pk_over & m)) pk_kl = &pk_base;
    else if (b8 || (pk_over & m) != m) return -1;
    else {
        pk_kl = &pk_row[cpsm ? csa : csa & 15];
        if (!cpsm && memcmp(pk_kl, pk_kl + 16, sizeof *pk_kl)) return -1;
    }
    if ((pk_kl->how & 15) != cpsm) return -1;
    h = so_idx(pk_khow ^ pk_kl->how * 17, pk_kta, pk_ktb, pk_kl->k);
    return (int)(h & (PK_TAB - 1));
}
/* the slot kept for the key pk_key just made, held still; -1 none */
static s32 pk_find(int i) {
    if (i < 0 || !pk_t[i].n || pk_t[i].how != pk_khow || pk_t[i].ta != pk_kta || pk_t[i].tb != pk_ktb ||
        memcmp(&pk_t[i].l, pk_kl, sizeof *pk_kl) || !kh1_pipes_ra_pal_ok(pk_t[i].slot, pk_t[i].gen, pk_t[i].n))
        return -1;
    return pk_t[i].slot;
}
static void pk_keep(int i, s32 slot, u32 n) { /* (the read's answer for that key) */
    if (i < 0 || slot < 0 || slot >= KH1_PALCACHE_SLOTS || pal->slot[slot].n != n || !n) return;
    pk_t[i].l = *pk_kl;
    pk_t[i].how = pk_khow;
    pk_t[i].ta = pk_kta;
    pk_t[i].tb = pk_ktb;
    pk_t[i].n = n;
    pk_t[i].slot = slot;
    pk_t[i].gen = pal->slot[slot].gen;
}
/* the palsrc= line (the Vita's watchdog by window; the host's at the end) */
const char *kh1_pipes_pk_line(void) {
    static char t[420];
    static u32 l[10];
    u32 n[10], i;
    for (i = 0; i < 10; i++) n[i] = kh1_pipes_pk_n[i] - l[i], l[i] = kh1_pipes_pk_n[i];
    snprintf(t, sizeof t, "palsrc=%d: %u lookups' palettes by their load's source key, %u by its kept conversion (%u of both "
             "bound already), read: %u no key, %u no entry; check: %u compared, %u differ; palhold=%d: %u loads not put; "
             "check: %u loads, %u rebinds after them needless", kh1_pipes_palsrc, n[0], n[1], n[2], n[3], n[4], n[5], n[6],
             kh1_pipes_palhold, n[7], n[8], n[9]);
    return t;
}
static void on_clut_do(u32 lo, u32 hi);
static void on_clut_lk(u32 lo, u32 hi);
/* #433: clut_kept has already updated its counters before the hook runs.  The last
 * load's key distinguishes block sources (1) from content hashes (2), even for srcop. */
static int lk_clut_kind(u32 lo, u32 hi) {
    u32 sk[6];
    if (!kh1_gsmem_clut_srckey(lo, hi, sk)) return LKC_GS;
    return sk[3] == 1 ? LKC_SRC : LKC_HASH;
}
static void on_clut(u32 lo, u32 hi) {
    if (!ra_on && kh1_pipes_palsrc) pk_track(lo, hi);
    if (so_on == 1 && so_take(lo, hi, 0)) {
        if (kh1_pipes_lkop) {
            u32 *k = kh1_pipes_lk_clut[cl_opk()];
            k[LKC_ALL]++;
            k[lk_clut_kind(lo, hi)]++;
        }
        return;
    }
    if (so_on == 2) so_take(lo, hi, 1);
    on_clut_lk(lo, hi);
    if (so_on == 2) so_post(lo, hi);
}
static void on_clut_lk(u32 lo, u32 hi) {
    u32 m0, r0, p0, *k;
    if (!kh1_pipes_lkop) {
        on_clut_do(lo, hi);
        return;
    }
    k = kh1_pipes_lk_clut[cl_opk()]; /* (#401: lkop, what answered it) */
    m0 = kh1_pipes_rep_n + kh1_pipes_pc_n[0] + kh1_pipes_mm_n[0]; /* (#415: clutmm's answers are the memo's too) */
    r0 = (u32)ra_on;
    p0 = kh1_pipes_cpk_n[0];
    on_clut_do(lo, hi);
    k[LKC_ALL]++;
    if (kh1_pipes_rep_n + kh1_pipes_pc_n[0] + kh1_pipes_mm_n[0] != m0) k[LKC_MEMO]++;
    else if (r0) k[LKC_RA]++;
    else k[lk_clut_kind(lo, hi)]++;
    k[LKC_PEEK] += kh1_pipes_cpk_n[0] != p0;
}
static void on_clut_do(u32 lo, u32 hi) {
    const KH1GsState *s = kh1_gs_state();
    u32 t0, n, a[4], id, *co = kh1_pipes_clop[cl_opk()], tw;
    int fill = 0, slot, chk = 0, mm = -1, mchk = 0;
    co[0]++;
    kh1_pipes_ra_cap[0] = 0;
    if (kh1_pipes_hq_in && !ra_on) rp_why(lo, hi, s);
    if (!ra_on && kh1_pipes_palcycle && pc_ok && !t1_in && lo == pc_lo && hi == pc_hi) { /* (0.0.227: the palette cycle) */
        u32 k[6], w = 7;
        if (s->texa.lo != pc_ta || s->texa.hi != pc_tb) w = 0;
        else if (kh1_recq_pos() != pc_pos) w = 1;
        else if (pal->use != pc_use) w = 2;
        else if (pal->frame != pc_frame) w = 3;
        else if (a_pslot != pc_slot) w = 4;
        else if (oc_ok) w = 5;
        else {
            kh1_gsmem_rep_key(k);
            if (memcmp(k, pc_key, sizeof k)) w = 6;
        }
        if (w < 7) {
            kh1_pipes_pc_miss[w]++;
            pc_ok = 0;
        } else if (kh1_pipes_palcycle == 1) {
            kh1_pipes_clut_n++;
            kh1_pipes_cls_n[0][cls_clut(lo, hi)]++;
            kh1_pipes_clut_skipped++;
            co[1]++;
            kh1_pipes_pc_n[0]++;
            pc_ref = 1; /* (pc_ok stays; its primitive moves the ring's position on: kh1_pipes_prim) */
            return;
        } else {
            pc_chk = 1; /* (the check mode: done in full, the lookup after it compared) */
            kh1_pipes_pc_n[1]++;
        }
    }
    rs_chk = 0;
    if (kh1_pipes_lkop && !ra_on) kh1_pipes_lk_rw[cl_opk()][rp_whyk(lo, hi, s)]++; /* (#405) */
    if (!ra_on && kh1_gsmem_pppskip && rp_same(lo, hi, s)) {
        if (kh1_gsmem_pppskip == 1) {
            kh1_pipes_clut_n++;
            kh1_pipes_cls_n[0][rp_cls]++;
            kh1_pipes_clut_skipped++;
            co[1]++;
            kh1_pipes_rep_n++;
            kh1_pipes_rep1_n += rp_first; /* (issue 229: kept from a load that was put) */
            rp_first = 0;
            return; /* (not timed: two clock reads were most of it) */
        }
        chk = 1;
        kh1_pipes_rep_chk++;
        kh1_pipes_rep1_chk += rp_first;
    }
    rp_ok = 0;
    rp_first = 0;
    tw = tm_w();
    t0 = tm_now(tw);
    slot = -2;
    mm_kok = 0;
    if (!ra_on && kh1_pipes_clutmm && kh1_gsmem_pppskip && !t1_in) { /* #415 (clutmm: a kept answer, its slot held) */
        if (!(mm_kok = kh1_gsmem_clut_srckey(lo, hi, mm_k))) kh1_pipes_mm_n[6]++;
        else if ((mm = mm_find(lo, hi, s->texa.lo, s->texa.hi)) < 0) mm_why(lo, hi, s->texa.lo, s->texa.hi);
        else if (!kh1_pipes_ra_pal_ok(mm_e[mm].slot, mm_e[mm].gen, mm_e[mm].n)) kh1_pipes_mm_n[2]++, mm = -1;
        else if (kh1_pipes_clutmm == 2) kh1_pipes_mm_n[3]++, mchk = 1; /* (check mode: done in full, compared) */
        else {
            n = mm_e[mm].n;
            id = mm_e[mm].id;
            slot = mm_e[mm].slot;
            kh1_palcache_hit(pal, slot);
            kh1_pipes_mm_n[0]++;
            kh1_pipes_mm_n[8] += mm_e[mm].cg != mm_k[4];
        }
    }
    if (ra_on) { /* (natra: the material's answer, its slot checked held) */
        n = ra_n;
        id = ra_id;
        slot = ra_slot;
        kh1_palcache_hit(pal, slot);
    } else if (slot == -2 && kh1_pipes_clutpeek) { /* (clutpeek: a kept answer whose palette slot is known needs no copy) */
        int pn = kh1_gsmem_clut_peek(lo, hi, s->texa.lo, s->texa.hi);
        if (pn == 0) n = 0, slot = -1, id = kh1_gsmem_clut_id();
        else if (pn > 0 && (slot = pal_known(id = kh1_gsmem_clut_id(), (u32)pn)) >= 0) {
            n = (u32)pn;
            kh1_palcache_hit(pal, slot);
            kh1_pipes_cpk_n[0]++;
            if (kh1_pipes_clutpeek == 2) { /* (check mode: the copy and pal_get, compared) */
                int f2 = 0, s2;
                u32 n2 = (u32)kh1_gsmem_clut(lo, hi, s->texa.lo, s->texa.hi, pal_buf), id2 = kh1_gsmem_clut_id();
                s2 = n2 ? pal_get(pal_buf, n2, &f2) : -1;
                kh1_pipes_cpk_n[3]++;
                kh1_pipes_cpk_n[2] += n2 != n || id2 != id || s2 != slot || f2;
            }
        } else
            slot = -2;
    }
    if (slot == -2) {
        n = (u32)kh1_gsmem_clut(lo, hi, s->texa.lo, s->texa.hi, pal_buf);
        id = kh1_gsmem_clut_id();
        slot = n ? pal_get(pal_buf, n, &fill) : -1;
    }
    if (mchk) { /* #415 (clutmm=2's compare) */
        kh1_pipes_mm_n[4] += n != mm_e[mm].n || slot != mm_e[mm].slot || fill;
        kh1_pipes_mm_n[9] += id != mm_e[mm].id;
    }
    if (mm_kok && (mm < 0 || mchk)) mm_keep(lo, hi, s->texa.lo, s->texa.hi, id, n, slot);
    if (!ra_on) ra_cap_set(lo, hi, id, n, slot);
    kh1_pipes_clut_n++;
    if (t1_in) kh1_pipes_t1.clut_n++; /* (natmap T1: inside a natmap DIRECT; its time below) */
    kh1_pipes_cls_n[0][cls_clut(lo, hi)]++;
    if (kh1_pipes_clutskip && oc_ok && id && id == oc_id && lo == oc_lo && hi == oc_hi && s->texa.lo == oc_ta &&
        s->texa.hi == oc_tb && slot >= 0 && slot == a_pslot && !fill) {
        u32 cpsm = hi >> 19 & 15, cbp = hi >> 5 & 0x3FFF, b8 = (lo >> 20 & 7) == 3; /* PSMT8 / T8H: 16 x 16, else 8 x 2 */
        if (cpsm == 1) cpsm = 0; /* CT24 read as CT32 (gsmem.c cpsm_of) */
        if (!kh1_gsmem_drawn(cpsm, cbp, 1, 0, 0) && !kh1_gsmem_drawn(cpsm, cbp, 1, b8 ? 15 : 7, b8 ? 15 : 1)) {
            kh1_pipes_clut_skipped++;
            co[1]++;
            if (!t1_in && pal->slot[slot].use == pal->use) { /* issue 223: kept (rp_same) */
                rp_ok = 1;
                rp_first = 0;
                rp_lo = lo;
                rp_hi = hi;
                rp_ta = s->texa.lo;
                rp_tb = s->texa.hi;
                rp_slot = a_pslot;
                rp_use = pal->use;
                rp_frame = pal->frame;
                rp_cls = (u32)cls_clut(lo, hi);
                rp_keep(lo, hi);
            }
            if (tw) {
                u32 dt = (kh1_vu1_clock() - t0) * tw;
                kh1_pipes_clut_us += dt;
                kh1_pipes_cls_us[0][cls_clut(lo, hi)] += dt;
                if (t1_in) kh1_pipes_t1.clut_us += dt;
            }
            if (t1_in) kh1_pipes_t1.clut_skipped++;
            return;
        }
    }
    kh1_pipes_rep_bad += chk; /* (issue 223's check: a repeat taken that was not left out) */
    kh1_pipes_rs_n[4] += (u32)rs_chk; /* (#405's check: only the source key took it, and it was not left out) */
    oc_ok = slot >= 0;
    oc_lo = lo;
    oc_hi = hi;
    oc_ta = s->texa.lo;
    oc_tb = s->texa.hi;
    oc_id = id;
    a[0] = lo;
    a[1] = hi;
    a[2] = (u32)slot;
    a[3] = (u32)fill;
    mark_pal(slot, fill);
    if (kh1_pipes_hq_in && pg_kind) kh1_pipes_hr_clut_close++; /* (0.0.230: hudrun's line) */
    pk_held = 0;
    pk_vs = -1;
    if (kh1_pipes_palhold && pk_col && cb_put && !ra_on && !t1_in && slot >= 0 && !fill && a_pslot >= 0 && slot != a_pslot &&
        cl_opk() == 1) { /* #459 (palhold: the bound palette stays, the lookup after binds the draw's) */
        u32 cpsm = hi >> 19 & 15, cbp = hi >> 5 & 0x3FFF, b8 = (lo >> 20 & 7) == 3;
        if (cpsm == 1) cpsm = 0;
        if (!kh1_gsmem_drawn(cpsm, cbp, 1, 0, 0) && !kh1_gsmem_drawn(cpsm, cbp, 1, b8 ? 15 : 7, b8 ? 15 : 1)) {
            if (kh1_pipes_palhold == 2) {
                kh1_pipes_pk_n[8]++;
                pk_vs = a_pslot;
            } else {
                kh1_pipes_pk_n[7]++;
                kh1_pipes_clut_skipped++;
                co[1]++;
                if (tw) {
                    u32 dt = (kh1_vu1_clock() - t0) * tw;
                    kh1_pipes_clut_us += dt;
                    kh1_pipes_cls_us[0][cls_clut(lo, hi)] += dt;
                }
                oc_ok = 0; /* (the recorder does not hold this load's) */
                pk_held = 1;
                goto armed;
            }
        }
    }
    co[slot < 0 ? 5 : fill ? 4 : slot == a_pslot ? 2 : 3]++;
    {
        int bound = 0;
        if (kh1_pipes_clutbound && cb_put && !t1_in && slot >= 0 && !fill && slot == a_pslot) {
            u32 cpsm = hi >> 19 & 15, cbp = hi >> 5 & 0x3FFF, b8 = (lo >> 20 & 7) == 3;
            if (cpsm == 1) cpsm = 0;
            bound = !kh1_gsmem_drawn(cpsm, cbp, 1, 0, 0) && !kh1_gsmem_drawn(cpsm, cbp, 1, b8 ? 15 : 7, b8 ? 15 : 1);
            if (bound && kh1_pipes_clutbound == 2) {
                kh1_pipes_cb_n[1]++;
                bound = 0;
            }
        }
        if (bound) {
            kh1_pipes_cb_n[0]++;
            if (tw) co[7] += (kh1_vu1_clock() - t0) * tw;
        } else {
            nat_flush(); /* a joined native op first (2026-10-31) */
            if (cl_valid && kh1_recq_puts == cl_after) co[6]++;
            if (tw) co[7] += (kh1_vu1_clock() - t0) * tw;
            kh1_recq_put(r_clut, a, 4, atf_buf, fill ? atf_pal_data(slot) : 0);
            cl_after = kh1_recq_puts;
            cl_valid = 1;
            cb_put = 1;
            pk_col = 0; /* (#459: its entries may be the GPU's own, read back) */
            if (kh1_pipes_palhold && slot >= 0 && cl_opk() == 1) {
                u32 cpsm = hi >> 19 & 15, cbp = hi >> 5 & 0x3FFF, b8 = (lo >> 20 & 7) == 3;
                if (cpsm == 1) cpsm = 0;
                pk_col = !kh1_gsmem_drawn(cpsm, cbp, 1, 0, 0) && !kh1_gsmem_drawn(cpsm, cbp, 1, b8 ? 15 : 7, b8 ? 15 : 1);
            }
        }
    }
    a_pslot = (s16)slot;
armed:
    tex_look = pal_look = 1;
    tl_why = TL_CLUT;
    pc_ok = 0; /* (0.0.227: a new cycle's load, kept by the lookup after it) */
    pc_c = 1;
    pc_lo = lo;
    pc_hi = hi;
    pc_ta = s->texa.lo;
    pc_tb = s->texa.hi;
    if (pk_held) return; /* (#459: timed above; no repeat to keep: oc_ok is 0) */
    /* issue 229 (kh1_gsmem_pppskip1): the same load next, with nothing read above changed, would be left out by clutskip:
     * the same id and TEX0 / TEXA as oc_*, pal_get's answer the slot just bound (pal_known, a hit on the newest slot,
     * no fill), its source in no drawn page.  Kept here, so a run of identical loads is left out from its second */
    if (!ra_on && kh1_gsmem_pppskip && kh1_gsmem_pppskip1 && kh1_pipes_clutskip && !t1_in && slot >= 0 && id && n &&
        pal_known(id, n) == slot && pal->slot[slot].use == pal->use) {
        u32 cpsm = hi >> 19 & 15, cbp = hi >> 5 & 0x3FFF, b8 = (lo >> 20 & 7) == 3;
        if (cpsm == 1) cpsm = 0;
        if (!kh1_gsmem_drawn(cpsm, cbp, 1, 0, 0) && !kh1_gsmem_drawn(cpsm, cbp, 1, b8 ? 15 : 7, b8 ? 15 : 1)) {
            rp_ok = 1;
            rp_first = 1;
            rp_lo = lo;
            rp_hi = hi;
            rp_ta = s->texa.lo;
            rp_tb = s->texa.hi;
            rp_slot = a_pslot;
            rp_use = pal->use;
            rp_frame = pal->frame;
            rp_cls = (u32)cls_clut(lo, hi);
            rp_keep(lo, hi);
        }
    }
    if (tw) {
        u32 dt = (kh1_vu1_clock() - t0) * tw;
        kh1_pipes_clut_us += dt;
        kh1_pipes_cls_us[0][cls_clut(lo, hi)] += dt;
        if (t1_in) kh1_pipes_t1.clut_us += dt;
    }
}

/* the CLUT buffer's entries a draw of TEX0 (lo, hi) reads: 0 for a texture that is not indexed */
static u32 pal_draw[256], pal_n;
static int pal_of(u32 lo, u32 hi) {
    const KH1GsState *s = kh1_gs_state();
    pal_n = (u32)kh1_gsmem_clut(lo, hi, s->texa.lo, s->texa.hi, pal_draw);
    return pal_n != 0;
}

static void tex_read(u32 lo, u32 hi, u32 *out, void *ctx) {
    u32 w = 1u << (lo >> 26 & 15), h = 1u << ((lo >> 30 | hi << 2) & 15), x, y;
    (void)ctx;
    /* session 136: the rectangle through gsmem.c's address tables (the Vita's GPU renderer decodes with this) */
    if (!kh1_gsmem_read_rect_src(lo >> 20 & 63, lo & 0x3FFF, lo >> 14 & 63, 0, 0, w, h, out, w)) return;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) out[y * w + x] = kh1_gsmem_read_pixel(lo >> 20 & 63, lo & 0x3FFF, lo >> 14 & 63, x, y);
}

/* the draw's texture: its entry in the recorder's texture cache (-1: a render target's, or not kept).
 * 2026-11-02 (docs/native-plan.md "Texture lookups by page lists"): with the TEX0, stamp and target of the last
 * lookup this frame, the cache would hit that entry again and the texture op would bind the slot the recorder has
 * (cmdbuf.c kh1_cmd_texture: no decode, no break): neither is done, nor the palette's check without a CLUT load or
 * a state change since (the CLUT buffer and the bound slot are as it left them) */
/* 0.0.37: the lookups' time in parts (the pages' stamp and target, the texture cache's get; the rest is the palette
 * and the ops put), for the log */
u32 kh1_pipes_tex_part_us[2];
static u32 tl_t0, tl_w; /* (tl_w: the lookup's timing weight, prim_state's tm_w) */
#include "texrefuse.h" /* #179 / #188: texrefuse=, the refusals kept (kh1_pipes_texrefuse, tr_refused, tr_note) */
#include "nmapmat.h" /* 2026-12-07 (natra-nmap): nmat=, the map materials' kept page answers (nm_stamp) */
static u32 lk_tgt; /* (#401: the lookup's target, for lkop's probe) */
/* #406 (docs/emulation-map.md "The lookups with no source key"; lkop=2, a profile: lkop=1's counts and this): w_ppp's
 * texture lookups that nothing but GS memory could key (no binding, view or target: lkop's `GS memory only`), by
 * texture (TEX0's TBP0, TBW, PSM, TW, TH), each with its blocks' last writers as gsmem.c's gsprov keeps them (gsprov=1
 * beside it: the worker op that stored the block, the game code that sent it, the store's kind; 0 writer not known).
 * A table of NK_N textures (the rest counted), printed every NK_EVERY GS frames (the Vita's log) and at the host's
 * exit.  Read only: nothing the lookup does changes */
#define NK_N 64
#define NK_W 4
#define NK_EVERY 1000
typedef struct {
    u32 lo, hi, n, nblk, f0, f1;
    u32 wslot[NK_W], wblk[NK_W], wrest; /* (the last census's writers: gsprov slot, its blocks; blocks of the others) */
} NkTex;
static NkTex nk_t[NK_N];
static u32 nk_n, nk_all, nk_lost;
extern volatile u32 kh1_gsmem_frames;
static int nk_b16(u32 psm) {
    return psm == KH1_PSMCT16 || psm == KH1_PSMCT16S || psm == KH1_PSMZ16 || psm == KH1_PSMZ16S;
}
static void nk_note(u32 lo, u32 hi) {
    u32 psm = lo >> 20 & 63, tbp = lo & 0x3FFF, tbw = lo >> 14 & 63, tw = lo >> 26 & 15, th = (lo >> 30 | hi << 2) & 15;
    u32 bwid, bhgt, x, y, i, j, v, a, nb = 0;
    NkTex *t = 0;
    nk_all++;
    for (i = 0; i < nk_n; i++)
        if (nk_t[i].lo == lo && (nk_t[i].hi & 3) == (hi & 3)) {
            t = &nk_t[i];
            break;
        }
    if (!t) {
        if (nk_n == NK_N) {
            nk_lost++;
            return;
        }
        t = &nk_t[nk_n++];
        t->lo = lo;
        t->hi = hi;
        t->f0 = kh1_gsmem_frames;
    }
    t->n++;
    t->f1 = kh1_gsmem_frames;
    if (t->n > 1 && (t->n & 15)) return; /* (its writers again one lookup in 16) */
    for (i = 0; i < NK_W; i++) t->wslot[i] = t->wblk[i] = 0;
    t->wrest = t->nblk = 0;
    if (tw > 10 || th > 10) return;
    bwid = psm == KH1_PSMT4 ? 32 : psm == KH1_PSMT8 || nk_b16(psm) ? 16 : 8;
    bhgt = psm == KH1_PSMT4 || psm == KH1_PSMT8 ? 16 : 8;
    for (y = 0; y < 1u << th; y += bhgt)
        for (x = 0; x < 1u << tw; x += bwid) {
            if ((a = kh1_gsmem_addr(psm, tbp, tbw, x, y)) == ~0u) continue;
            a = nk_b16(psm) ? a >> 7 : psm == KH1_PSMT8 ? a >> 8 : psm == KH1_PSMT4 ? a >> 9 : a >> 6;
            v = kh1_gsmem_prov_block(a & 16383);
            nb++;
            for (j = 0; j < NK_W && t->wblk[j] && t->wslot[j] != v; j++) ;
            if (j == NK_W) {
                t->wrest++;
                continue;
            }
            t->wslot[j] = v;
            t->wblk[j]++;
        }
    t->nblk = nb;
}
static void nk_report(const char *when) {
    u32 i, j, k, best;
    static u8 done[NK_N];
    printf("kh1-host: lkop=2 w_ppp no-key lookups (%s, GS frame %u): %u in %u textures (%u past the table); gsprov=%d\n",
           when, (u32)kh1_gsmem_frames, nk_all, nk_n, nk_lost, kh1_gsmem_gsprov);
    printf("kh1-host: texbig=%d: %u lookups keyed over several bindings past 128 blocks; check: %u compared, %u differ "
           "(%u texels)\n", &kh1_gsmem_texbig ? kh1_gsmem_texbig : -1, kh1_pipes_tb_n[0], kh1_pipes_tb_n[1],
           kh1_pipes_tb_n[2], kh1_pipes_tb_n[3]);
    for (i = 0; i < nk_n; i++) done[i] = 0;
    for (k = 0; k < nk_n && k < 24; k++) {
        const NkTex *t;
        char b[320];
        int o;
        for (best = nk_n, i = 0; i < nk_n; i++)
            if (!done[i] && (best == nk_n || nk_t[i].n > nk_t[best].n)) best = i;
        done[best] = 1;
        t = &nk_t[best];
        o = snprintf(b, sizeof b, "TEX0 %08x %08x TBP %04x TBW %u PSM %02x %ux%u: %u lookups (GS frames %u-%u), %u blocks:",
                     t->lo, t->hi, t->lo & 0x3FFF, t->lo >> 14 & 63, t->lo >> 20 & 63, 1u << (t->lo >> 26 & 15),
                     1u << ((t->lo >> 30 | t->hi << 2) & 15), t->n, t->f0, t->f1, t->nblk);
        for (j = 0; j < NK_W && t->wblk[j] && o < (int)sizeof b; j++) {
            u32 s = t->wslot[j];
            if (s && s <= KH1_GSPROV_N)
                o += snprintf(b + o, sizeof b - (u32)o, " [%u: op %08x sender %08x store %u]", t->wblk[j],
                              kh1_gsmem_prov_key[s - 1][0], kh1_gsmem_prov_key[s - 1][1], kh1_gsmem_prov_key[s - 1][2]);
            else
                o += snprintf(b + o, sizeof b - (u32)o, " [%u: writer not known]", t->wblk[j]);
        }
        if (t->wrest && o < (int)sizeof b) snprintf(b + o, sizeof b - (u32)o, " [%u: others]", t->wrest);
        printf("kh1-host: lkop=2 w_ppp no-key %s\n", b);
    }
}
static void tex_lookup_do(u32 lo, u32 hi);
/* #517 (texthin=2): per slot, the hash of the texels the GPU's side was last given for it (kh1_pipes_frame_texels, 0:
 * none) */
static volatile u32 th_up[KH1_TEXCACHE_SLOTS];
static u32 *th_buf; /* (texthin=2: GS memory's texels) */
static int th_submitted(u32 op);
static u32 th_gs_hash(u32 lo, u32 hi) {
    if (!th_buf && !(th_buf = (u32 *)malloc((1u << 20) * 4))) return 0;
    tex_read(lo, hi, th_buf, 0);
    return kh1_texcache_hash(th_buf, 1u << (lo >> 26 & 15) << ((lo >> 30 | hi << 2) & 15));
}
/* a lookup answered by an entry without its texels */
static void th_hit(u32 lo, u32 hi, s32 slot) {
    kh1_pipes_th_n[0]++;
    if (kh1_pipes_texthin != 2) return;
    kh1_pipes_th_n[6]++;
    kh1_pipes_th_n[7] += th_gs_hash(lo, hi) != tex->slot[slot].hash;
    if (!th_submitted(th_rq[slot])) return;
    kh1_pipes_th_n[8]++;
    kh1_pipes_th_n[9] += th_up[slot] != tex->slot[slot].hash;
}
/* the frame's refused textures: their pages' content version at the first lookup, asked again at the frame's end (th_end):
 * the same, and the texels the GPU's side reads then are the lookup's */
#define TH_LOOSE 64
static struct { u32 lo, hi, ver, hash; u8 large, none; } th_t[TH_LOOSE];
static u32 th_tn;
static void th_loose(u32 lo, u32 hi) {
    u32 tw = lo >> 26 & 15, th = (lo >> 30 | hi << 2) & 15, i, large = tw > 10 || th > 10;
    if (large) { /* (as the renderer takes it: vitagl.c tex0_clamp) */
        if (tw > 10) tw = 10;
        if (th > 10) th = 10;
        lo = (lo & 0x03FFFFFFu) | tw << 26 | th << 30;
        hi = th >> 2;
    }
    hi &= 3;
    for (i = 0; i < th_tn; i++)
        if (th_t[i].lo == lo && th_t[i].hi == hi) return;
    kh1_pipes_th_n[3]++;
    kh1_pipes_th_n[14] += large;
    if (th_tn == TH_LOOSE) {
        kh1_pipes_th_n[5]++;
        return;
    }
    th_t[i].lo = lo;
    th_t[i].hi = hi;
    th_t[i].large = (u8)large;
    th_t[i].none = kh1_gsmem_addr(lo >> 20 & 63, 0, 1, 0, 0) == ~0u;
    th_tn++;
    if (th_t[i].none) {
        kh1_pipes_th_n[16]++;
        return;
    }
    th_t[i].ver = kh1_gsmem_tex_ver(lo, hi);
    th_t[i].hash = kh1_pipes_texthin == 2 ? th_gs_hash(lo, hi) : 0;
}
static void th_end(void) {
    u32 i;
    for (i = 0; i < th_tn; i++) {
        if (th_t[i].none) continue;
        if (kh1_gsmem_tex_ver(th_t[i].lo, th_t[i].hi) != th_t[i].ver)
            kh1_pipes_th_n[4]++, kh1_pipes_th_n[15] += th_t[i].large;
        if (kh1_pipes_texthin != 2) continue;
        kh1_pipes_th_n[12]++;
        kh1_pipes_th_n[13] += th_gs_hash(th_t[i].lo, th_t[i].hi) != th_t[i].hash;
    }
    th_tn = 0;
}
/* the texthin= line (the Vita's watchdog by window; the host's at the end) */
const char *kh1_pipes_th_line(void) {
    static char t[1024];
    static u32 l[17], lt[2], lr[2];
    u32 n[17], g[2], r[2], i;
    for (i = 0; i < 17; i++) n[i] = kh1_pipes_th_n[i] - l[i], l[i] += n[i];
    g[0] = tex ? tex->thins : 0;
    g[1] = ktex ? ktex->thins : 0;
    r[0] = kh1_pipes_tr_why[0];
    r[1] = kh1_pipes_tr_share;
    snprintf(t, sizeof t, "texthin=%d: %u textures' texels given back so that a frame past the budget keeps its others "
        "(%u of the consumer's), %u entries without theirs now; %u lookups answered by one, %u of the consumer's; %u not put to "
        "the consumer, its slots all drawn this frame; %u refusals for the budget, %u of them at the worker's share; %u "
        "refused textures read as the frame left GS memory, %u of them stored to after their lookup (of them %u and %u over 1024 "
        "texels), %u of a format the GS has not, %u not followed; check: "
        "%u lookups compared with GS memory, %u differ, %u with what the GPU was given, %u differ; the consumer's %u "
        "compared, %u differ; %u refused textures compared at the frame's end, %u differ",
        tex && tex->thin ? kh1_pipes_texthin : 0, g[0] + g[1] - lt[0] - lt[1], g[1] - lt[1],
        (tex ? tex->nthin : 0) + (ktex ? ktex->nthin : 0), n[0], n[1], n[2], r[0] - lr[0], r[1] - lr[1], n[3], n[4], n[14], n[15], n[16], n[5],
        n[6], n[7], n[8], n[9], n[10], n[11], n[12], n[13]);
    memcpy(lt, g, sizeof lt);
    memcpy(lr, r, sizeof lr);
    return t;
}
/* 2026-12-18 (palparts, 0.4.40; docs/native-renderer-a.md "The GS worker's map lookups"): a timed lookup's palette
 * part (after the texture's answer, to palette_done; us x the lookup's weight) and count, by the way it was answered:
 * [0] the map DIRECT's known answer (raclut's ra_on), [1] a kid's palette (srcop), [2] the bound slot peeked
 * (clutpeek), [3] the CLUT buffer read and the bound slot the same, [4] read and a palette got (pal_get) and put, [5]
 * no palette (not indexed) */
u32 kh1_pipes_pal_part[6][2];
/* 0.4.44 (the "read, palette got" lookups in parts, sampled as pal_part): [0] the CLUT buffer read (pal_of), [1] the
 * bound slot's check, [2] pal_get (the palette cache), [3] the op put (mark_pal, nat_flush, the recording queue);
 * [4] those lookups, [5] of them a slot filled (an upload) */
u32 kh1_pipes_pg_us[6];
/* 2026-12-18 (nmlparts, 0.4.41): the map materials' lookups (nm_cur set: a map DIRECT's material) by what answered
 * them, [0] all, [1] the last one's texture (lt), [2] the cache's hinted stamp hit, [3] another stamp hit (the scan),
 * [4] a version hit, [5] another hashed hit, [6] a decode, [7] none; and their timed parts (us x weight): [0] the
 * pages' stamp (nm_stamp), [1] the cache's get (srctex, texrefuse and kh1_texcache_get), [2] the slot's scan, [3] the
 * open native op's flush, [4] the texture op's put, [5] the palette part */
u32 kh1_pipes_nml_n[8], kh1_pipes_nml_us[6], kh1_pipes_nml_gus[8]; /* (gus: the get's part by the answer) */
static u32 nml_t, nml_get;
/* 2026-12-18 (lkraw, 0.4.41): a lookup's whole time with two clock reads only: 1 in 8 of the lookups the sampled
 * timing leaves out (none of their parts timed), [0] the map materials', [1] the others'; [k][0] count, [k][1] us.
 * The sampled parts read the clock ~9 times a lookup (~0.7 us each on the Vita), which these leave out */
u32 kh1_pipes_lk_raw[2][2];
static u32 lk_raw_seq;
/* 2026-12-18 (lkop2, 0.4.42): lkraw's other lookups (not a map material's) by the GS op that made them (gsqueue.c
 * kh1_gsq_cur_fn; the addresses are out/vita/kh1.elf's, as the gs worker ops line): {fn, lookups, us, lookups that
 * got and put a palette, their us}; and by what answered them, [k][0] lookups, [k][1] us: [0] the last one's texture,
 * [1] the hinted stamp hit, [2] another stamp hit, [3] a version hit, [4] another hashed hit (source, signature, raw,
 * content), [5] a decode, [6] none of those (a target, srctex, a refusal, no cache); and by the palette's way
 * (kh1_pipes_pal_part's order, [6] none looked at) */
#define LK_OPS 16
u32 kh1_pipes_lk_ops[LK_OPS][5], kh1_pipes_lk_ans[7][2], kh1_pipes_lk_pal[7][2];
extern u32 kh1_gsq_cur_fn __attribute__((weak));
static int lk_last_pk;
static int nml_on;
static void nml_mark(int k) {
    if (nml_on) {
        u32 t = kh1_vu1_clock(), d = (t - nml_t) * tl_w;
        kh1_pipes_nml_us[k] += d;
        if (k == 1) nml_get = d;
        nml_t = t;
    }
}
static void tex_lookup(u32 lo, u32 hi) {
    u32 *k, q0, sh0, sk0, ss0, hh0, dd0, key[3];
    int w;
    if (!kh1_pipes_lkop) {
        tex_lookup_do(lo, hi);
        return;
    }
    k = kh1_pipes_lk_tex[cl_opk()]; /* (#401: lkop, what answered it and what could key it) */
    q0 = kh1_pipes_tex_same;
    sh0 = tex->stamp_hits;
    sk0 = tex->src_hits;
    ss0 = tex->src_decodes;
    hh0 = tex->hash_hits;
    dd0 = tex->decodes;
    lk_pal = lk_put = 0;
    lk_tgt = 0;
    tex_lookup_do(lo, hi);
    k[LKT_ALL]++;
    if (kh1_pipes_tex_same != q0) k[LKT_SAME]++;
    else if (tex->stamp_hits != sh0) k[LKT_STAMP]++;
    else if (tex->src_hits != sk0) k[LKT_SRCHIT]++;
    else if (tex->src_decodes != ss0) k[tex->decodes != dd0 ? LKT_SRCDEC : LKT_SRCREAD]++;
    else if (tex->hash_hits != hh0) k[LKT_GSHIT]++;
    else if (tex->decodes != dd0) k[LKT_GSDEC]++;
    else k[LKT_NONE]++;
    w = lk_tgt ? 0 : kh1_gsmem_tex_src(lo, hi, key);
    k[lk_tgt ? LKT_TGT : w == 1 ? LKT_KEY1 : w ? LKT_KEY2 : LKT_NOKEY]++;
    if (kh1_pipes_lkop >= 2 && !lk_tgt && !w && cl_opk() == 2) nk_note(lo, hi); /* #406 */
    if (lk_pal) k[lk_pal]++;
    k[LKT_PPUT] += lk_put;
}
static void tex_lookup_do(u32 lo, u32 hi) {
    const u32 *t = 0;
    int decoded = 0, pk = 5;
    u32 pt0;
    s32 slot = -1, i;
    u32 a[5], stamp, target;
    int nmq = nm_cur >= 0 && kh1_pipes_nmat && tex;
    u32 nh0 = 0, ns0 = 0, nv0 = 0, nx0 = 0, nd0 = 0, nml_same0 = kh1_pipes_tex_same;
    tl_t0 = tm_now(tl_w);
    if (nmq) {
        nml_on = tl_w != 0;
        nml_t = tl_t0;
        nml_get = 0;
        nh0 = tex->hint_hits;
        ns0 = tex->stamp_hits;
        nv0 = tex->ver_hits;
        nx0 = tex->hash_hits;
        nd0 = tex->decodes;
    } else
        nml_on = 0;
    if (&kh1_gsmem_src_big) tb_big0 = kh1_gsmem_src_big; /* #406 (texbig: this lookup's keys only) */
    nm_stamp(lo, hi, &stamp, &target); /* (natra-nmap: a map material's kept answer, else the scan) */
    nml_mark(0);
    lk_tgt = target;
    if (kh1_gsmem_texsrc == 2 && !target) src_check(lo, hi); /* 2026-11-10 */
    if (lt_ok && lo == lt_lo && hi == lt_hi && stamp == lt_stamp && target == lt_tgt) {
        kh1_pipes_tex_same++;
        if (kh1_pipes_texcheck) tex_check(lo, hi, lt_tex);
        if (!pal_look) {
            lk_last_pk = 6;
            if (nmq) {
                nml_on = 0;
                kh1_pipes_nml_n[0]++;
                kh1_pipes_nml_n[1]++;
            }
            return;
        }
        a[0] = lo;
        a[1] = hi;
    } else {
        u32 c1 = tm_now(tl_w);
        if (tl_w) kh1_pipes_tex_part_us[0] += (c1 - tl_t0) * tl_w;
        if (st_on == 1 && !target && st_take(lo, hi, stamp, -1)) { /* #432 (srctex): answered by its key on the consumer */
            lt_tex = 0;
            lt_ok = kh1_pipes_texskip;
            lt_lo = lo;
            lt_hi = hi;
            lt_stamp = stamp;
            lt_tgt = target;
            a[0] = lo;
            a[1] = hi;
            if (tl_w) kh1_pipes_tex_part_us[1] += (kh1_vu1_clock() - c1) * tl_w;
            goto texture_done;
        }
        if (tex_ok && !(kh1_pipes_texrefuse && !target && tr_refused(lo, hi, stamp))) {
            u32 full0 = tex->full;
            kh1_texcache_clock = tl_w ? kh1_vu1_clock : 0; /* (tmsmp: texcache.c's paths timed with the lookup) */
            kh1_texcache_w = tl_w;
            t = kh1_texcache_get(tex, lo, hi, stamp, target, tex_read, 0, &decoded);
            kh1_texcache_clock = kh1_vu1_clock;
            kh1_texcache_w = 1;
            if (!t && tex->last >= 0) slot = tex->last; /* #517: an entry without its texels */
            else if (!t && !target && kh1_pipes_texrefuse) tr_note(lo, hi, stamp, full0);
        }
        if (tl_w) kh1_pipes_tex_part_us[1] += (kh1_vu1_clock() - c1) * tl_w;
        nml_mark(1);
        if (kh1_pipes_texcheck) tex_check(lo, hi, t);
        if (&kh1_gsmem_src_big && kh1_gsmem_src_big != tb_big0) tb_note(lo, hi, t); /* #406 (texbig) */
        lt_tex = t;
        if (slot >= 0) th_hit(lo, hi, slot); /* #517 */
        else if (t && tex->last >= 0 && tex->slot[tex->last].tex == t) slot = tex->last; /* 0.0.37: no scan */
        else
            for (i = 0; t && i < KH1_TEXCACHE_SLOTS; i++)
                if (tex->slot[i].tex == t) {
                    slot = i;
                    break;
                }
        a[0] = lo;
        a[1] = hi;
        a[2] = (u32)slot;
        a[3] = (u32)decoded;
        a[4] = decoded && slot >= 0 ? tex->slot[slot].n : 0;
        if (decoded) mark_tex(slot), kh1_pipes_tex_dec++;
        if (slot < 0) kh1_gsmem_snap_want_tex(lo, hi); /* #329: a loose texture: the GPU thread reads its pages */
        if (slot < 0 && !target && tex_ok) th_loose(lo, hi); /* #517 */
        nml_mark(2);
        nat_flush(); /* a joined native op first (2026-10-31) */
        nml_mark(3);
        kh1_recq_put(r_texture, a, 5, atf_buf, decoded ? atf_tex_data(slot) : 0);
        nml_mark(4);
        if (st_on == 2 && !target && st_take(lo, hi, stamp, slot) && slot >= 0)
            tex->own[slot] = tex->own_prev; /* #432 (srctex=2: the check's op); #511: not an entry the worker would hold */
        lt_ok = kh1_pipes_texskip;
        lt_lo = lo;
        lt_hi = hi;
        lt_stamp = stamp;
        lt_tgt = target;
    }
texture_done:
    pal_look = 0;
    pt0 = tm_now(tl_w);
    if (ra_on && lo == ra_lo && hi == ra_hi) { /* (natra: the map DIRECT's answer, as the check below would find it) */
        pk = 0;
        pal_n = ra_n;
        lk_pal = LKT_PKNOWN;
        if (a_pslot >= 0 && a_pslot == ra_slot) {
            kh1_palcache_use(pal, a_pslot);
            goto palette_done;
        }
        a[2] = (u32)ra_slot;
        a[3] = 0;
        mark_pal(ra_slot, 0);
        nat_flush();
        kh1_recq_put(r_palette, a, 4, 0, 0);
        lk_put = 1;
        cb_put = 1;
        a_pslot = (s16)ra_slot;
        pk_col = ra_slot >= 0;
        oc_ok = 0;
        if (pc_c && tl_why == TL_CLUT && !t1_in) {
            if (pc_chk) {
                kh1_pipes_pc_n[2] += a_pslot != pc_slot || lt_tex != pc_tex;
                pc_chk = 0;
            }
            pc_fin = 1;
            pc_slot = a_pslot;
            pc_tex = lt_tex;
        }
        goto palette_done;
    }
    if (a_pslot == SO_SLOT) { /* #424 (srcop): the bound palette is a kid's; the same reading of the buffer needs no check */
        const KH1GsState *s = kh1_gs_state();
        u32 ta = s->texa.lo, tb = s->texa.hi, how = so_how(lo, hi, &ta, &tb);
        if (how && how == so_bhow && ta == so_bta && tb == so_btb) {
            pk = 1;
            lk_pal = LKT_PKNOWN;
            if (pal->frame != so_bframe) { /* (a new frame: the consumer's cache marks the slot this frame's) */
                u32 b[6];
                b[0] = lo;
                b[1] = hi;
                b[2] = so_bkid;
                b[3] = 0;
                b[4] = ++so_seq;
                b[5] = 1;
                nat_flush();
                kh1_recq_put(r_kclut, b, 6, 0, 0);
                lk_put = 1;
                cb_put = 1;
                so_bframe = pal->frame;
                kh1_pipes_so_n[6]++;
            }
            kh1_pipes_so_n[5]++;
            goto palette_done;
        }
    }
    /* 2026-12-02 (clutpeek): the bound slot known to hold the draw's kept entries, with no copy of them */
    s32 ks = -1; /* (#459: the slot palsrc knows; ki its key's place) */
    int ki = -1;
    if (kh1_pipes_clutpeek && (a_pslot >= 0 || kh1_pipes_palsrc)) {
        const KH1GsState *s = kh1_gs_state();
        int pn = kh1_gsmem_clut_peek(lo, hi, s->texa.lo, s->texa.hi);
        if (pn > 0 && kh1_pipes_palsrc) ks = pal_known(kh1_gsmem_clut_id(), (u32)pn);
        if (a_pslot >= 0 && pn > 0 && pal->slot[a_pslot].n == (u32)pn && pal_known(kh1_gsmem_clut_id(), (u32)pn) == a_pslot) {
            kh1_pipes_cpk_n[1]++;
            if (kh1_pipes_clutpeek == 2) { /* (check mode: the bound check made whole, compared) */
                kh1_pipes_cpk_n[3]++;
                kh1_pipes_cpk_n[2] += !pal_of(lo, hi) || pal_n != (u32)pn ||
                                      !(pal_known(kh1_gsmem_clut_id(), pal_n) == a_pslot ||
                                        kh1_bytes_same(pal->slot[a_pslot].col, pal_draw, pal_n * 4));
            }
            pal_n = (u32)pn;
            kh1_palcache_use(pal, a_pslot);
            lk_pal = LKT_PKNOWN;
            pk = 2;
            goto palette_same;
        }
    }
    if (kh1_pipes_palsrc) { /* #459: the entries' source key, or the last load's conversion in a slot not bound */
        int conv = ks >= 0;
        if (!conv && (ki = pk_key(lo, hi)) >= 0) ks = pk_find(ki);
        if (ks >= 0 && kh1_pipes_palsrc != 2) {
            pal_n = pal->slot[ks].n;
            kh1_pipes_pk_n[conv]++;
            lk_pal = LKT_PKNOWN;
            pk = 2;
            if (ks == a_pslot) {
                kh1_palcache_use(pal, ks);
                kh1_pipes_pk_n[2]++;
                goto palette_same;
            }
            kh1_palcache_hit(pal, ks);
            a[2] = (u32)ks;
            a[3] = 0;
            nat_flush();
            kh1_recq_put(r_palette, a, 4, 0, 0);
            lk_put = 1;
            cb_put = 1;
            a_pslot = (s16)ks;
            pk_col = 1;
            oc_ok = 0;
            if (pc_c && tl_why == TL_CLUT && !t1_in) {
                if (pc_chk) {
                    kh1_pipes_pc_n[2] += a_pslot != pc_slot || lt_tex != pc_tex;
                    pc_chk = 0;
                }
                pc_fin = 1;
                pc_slot = a_pslot;
                pc_tex = lt_tex;
            }
            goto palette_done;
        }
    }
    /* session 136: an indexed draw reads the CLUT buffer at its own CSA, loaded or not (the GS's rule, and
     * present.c's pal_for): when its entries are not the bound slot's, bind theirs */
    lk_pal = LKT_PREAD; /* (#401: the CLUT buffer read, indexed or not) */
    u32 pg0 = tl_w ? kh1_vu1_clock() : 0, pg1 = 0, pg2 = 0;
    if (pal_of(lo, hi)) {
        pk = 3;
        if (kh1_pipes_palsrc == 1) kh1_pipes_pk_n[ki < 0 ? 3 : 4]++;
        const KH1PalSlot *p = a_pslot >= 0 ? &pal->slot[a_pslot] : 0;
        if (tl_w) pg1 = kh1_vu1_clock();
        if (p && p->n == pal_n &&
            (pal_known(kh1_gsmem_clut_id(), pal_n) == a_pslot || kh1_bytes_same(p->col, pal_draw, pal_n * 4))) {
            kh1_palcache_use(pal, a_pslot); /* session 141: bound from an earlier frame's load (CLD 0) */
        } else {
            int fill = 0;
            if (kh1_pipes_hq_in && !kh1_pipes_pc_smp[6]) { /* (0.0.227: a sample for the log) */
                kh1_pipes_pc_smp[0] = lo;
                kh1_pipes_pc_smp[1] = hi;
                kh1_pipes_pc_smp[2] = p ? p->n : 0xFFFF;
                kh1_pipes_pc_smp[3] = pal_n;
                kh1_pipes_pc_smp[4] = (u32)pal_known(kh1_gsmem_clut_id(), pal_n) & 0xFFFF;
                kh1_pipes_pc_smp[5] = p && p->n == pal_n ? (u32)kh1_bytes_same(p->col, pal_draw, pal_n * 4) : 2;
                kh1_pipes_pc_smp[6] = 1;
            }
            pk = 4;
            if (tl_w) pg2 = kh1_vu1_clock();
            slot = pal_get(pal_draw, pal_n, &fill);
            if (tl_w) {
                u32 pg3 = kh1_vu1_clock();
                kh1_pipes_pg_us[0] += (pg1 - pg0) * tl_w;
                kh1_pipes_pg_us[1] += (pg2 - pg1) * tl_w;
                kh1_pipes_pg_us[2] += (pg3 - pg2) * tl_w;
                kh1_pipes_pg_us[4] += tl_w;
                kh1_pipes_pg_us[5] += fill ? tl_w : 0;
                pg2 = pg3;
            }
            a[2] = (u32)slot;
            a[3] = (u32)fill;
            mark_pal(slot, fill);
            nat_flush(); /* a joined native op first (2026-10-31) */
            kh1_recq_put(r_palette, a, 4, atf_buf, fill ? atf_pal_data(slot) : 0);
            lk_put = 1;
            cb_put = 1;
            a_pslot = (s16)slot;
            pk_col = slot >= 0;
            oc_ok = 0;
            if (tl_w) kh1_pipes_pg_us[3] += (kh1_vu1_clock() - pg2) * tl_w;
            if (pc_c && tl_why == TL_CLUT && !t1_in && slot >= 0) { /* (0.0.227: the cycle, kept once its prim is put) */
                if (pc_chk) {
                    kh1_pipes_pc_n[2] += a_pslot != pc_slot || lt_tex != pc_tex;
                    pc_chk = 0;
                }
                pc_fin = 1;
                pc_slot = a_pslot;
                pc_tex = lt_tex;
            }
        }
        if (kh1_pipes_palsrc == 2 && ks >= 0) { /* #459 (check mode: the slot known against the read's, and its colours) */
            kh1_pipes_pk_n[5]++;
            kh1_pipes_pk_n[6] += ks != a_pslot || pal->slot[ks].n != pal_n ||
                                 memcmp(pal->slot[ks].col, pal_draw, pal_n * 4) != 0;
        }
        if (kh1_pipes_palsrc) pk_keep(ki, a_pslot, pal_n);
    }
palette_same:
    /* #459 (palhold): the load not put and this lookup putting nothing leave what was there, as a cycle's rebind does: the
     * same load again would too (palcycle's memo, its tests as they are); pc_fin 2: the primitive may still join its run */
    if (pk_held && pc_c && tl_why == TL_CLUT && !t1_in && a_pslot >= 0 && !oc_ok && !pc_fin) {
        if (pc_chk) {
            kh1_pipes_pc_n[2] += a_pslot != pc_slot || lt_tex != pc_tex;
            pc_chk = 0;
        }
        pc_fin = 2;
        pc_slot = a_pslot;
        pc_tex = lt_tex;
    }
palette_done:
    if (pk_vs >= 0) kh1_pipes_pk_n[9] += a_pslot == pk_vs;
    pk_vs = -1;
    pk_held = 0;
    lk_last_pk = pk;
    if (tl_w) {
        kh1_pipes_pal_part[pk][0] += tl_w;
        kh1_pipes_pal_part[pk][1] += (kh1_vu1_clock() - pt0) * tl_w;
    }
    if (nmq) {
        nml_mark(5);
        nml_on = 0;
        kh1_pipes_nml_n[0]++;
        i = kh1_pipes_tex_same != nml_same0 ? 1 : tex->hint_hits != nh0 ? 2 : tex->stamp_hits != ns0 ? 3
            : tex->ver_hits != nv0 ? 4 : tex->hash_hits != nx0 ? 5 : tex->decodes != nd0 ? 6 : 7;
        kh1_pipes_nml_n[i]++;
        kh1_pipes_nml_gus[i] += nml_get;
    }
    if (pc_chk) { /* (the check mode's load came to no rebind: not the same) */
        kh1_pipes_pc_n[2]++;
        pc_chk = 0;
    }
    pc_c = 0;
}

/* session 126: the recorder and its two rings, made at the first use (only KH1_HOST_TRACE=5 runs use them);
 * session 127: with its caches, and gsmem.c's transfer hooks set */
static void nat_hook(u32 what, u32 prim, const u32 *a, const u32 *b);
static void nat_idle(void);
static void nat_done(u32 free);
static int nat_direct(u32 prim, u32 prog, const u32 *p, u32 nqw, u32 free);
static void nat_rows(const u32 *rows, u32 nq);
static int nat_chain(int what, u32 prim, u32 prog, const u32 *refs, u32 n, u32 slot, u32 id);
static KH1CmdRec *recorder(void) {
    if (!rec) {
        /* calloc: kh1_texcache_init frees what a used cache holds, so a block that is not zeroed
         * (the Vita's heap after lang.c freed the disc's ELF) had it free that memory's old words */
        rec = (KH1CmdRec *)calloc(1, sizeof *rec);
        kh1_cmd_mark = nt_mark;
        gc_on = kh1_pipes_gsconv != 0; /* 2026-11-16 (gsconv, below): fixed for the run */
        kh1_cmd_init(rec, malloc(KH1_RING_FRAMES * KH1_RING_VERTEX_BYTES), KH1_RING_VERTEX_BYTES,
                     malloc(KH1_RING_FRAMES * KH1_RING_UNIFORM_BYTES), KH1_RING_UNIFORM_BYTES);
        pal = (KH1PalCache *)calloc(1, sizeof *pal);
        kh1_palcache_init(pal);
        so_init(); /* #424 (srcop) */
        gxm = (KH1GxmRec *)calloc(1, sizeof *gxm);
        kh1_gxm_clear(gxm);
        tex = (KH1TexCache *)calloc(1, sizeof *tex);
        tex_ok = kh1_texcache_init(tex) == 0;
        tex->raw = kh1_gsmem_tex_raw; /* session 142: a stamp miss on the same pages' words reads no texel */
        tex->ver = kh1_pipes_texver ? kh1_gsmem_tex_ver : 0; /* 2026-11-03: nor one on the same pages' version */
        tex->same = kh1_pipes_texver ? kh1_gsmem_tex_raw_same : 0; /* and the words compared where they lie */
        tex->sig = kh1_pipes_texver >= 2 ? kh1_gsmem_tex_sig : 0; /* and texver=2: the blocks' content hashes */
        tex->src = kh1_gsmem_tex_src; /* 2026-11-10 (stage 4): a texture bound to its source (texsrc=1 only) */
        tex->srcread = kh1_gsmem_texsrc == 1 ? kh1_gsmem_tex_src_read : 0;
        tex->srcdirect = kh1_gsmem_texsrc == 1 ? kh1_gsmem_tex_src_direct : 0; /* 2026-11-12 (texkey) */
        kh1_texcache_clock = kh1_vu1_clock; /* 0.0.46: the lookups' time by path (the watchdog's) */
        tex->ver_check = getenv("KH1_HOST_TEXVERCHECK") != 0; /* the host's check of each version hit */
#ifndef __vita__
        if (getenv("KH1_HOST_TEXTHIN")) kh1_pipes_texthin = (int)strtoul(getenv("KH1_HOST_TEXTHIN"), 0, 0); /* #517 */
#endif
        /* (atfsafe=0 and 2 read the entries' texels on the recording side while the frame draws them: none given back) */
        tex->thin = kh1_pipes_texthin && (!kh1_cmd_atfree || kh1_cmd_atfsafe == 1);
        st_init(); /* #432 (srctex) */
        kh1_gsmem_xfer_hook = on_xfer;
        kh1_gsmem_clut_hook = on_clut;
        kh1_gsmem_ot_new = ot_new; /* 2026-11-14 (objtex) */
        kh1_gs_native_hook = nat_hook;
        kh1_gsq_idle_hook = nat_idle;
        kh1_gs_nat_done = nat_done;
        kh1_gs_nat_direct = nat_direct;
        kh1_gs_nat_rows = nat_rows;
        kh1_gs_nat_chain = nat_chain;
    }
    return rec;
}

/* session 127: made before the run's first transfer (host/null/main.c) */
void kh1_pipes_start(void) { recorder(); }

const KH1PalCache *kh1_pipes_palcache(void) { recorder(); return pal; }
const KH1TexCache *kh1_pipes_texcache(void) { recorder(); return tex_ok ? tex : 0; }
/* 2026-11-03: the same, 0 when no recorder was made (the end-of-run counts) */
const KH1TexCache *kh1_pipes_texcache_if(void) { return rec && tex_ok ? tex : 0; }
const KH1PalCache *kh1_pipes_palcache_if(void) { return rec ? pal : 0; } /* (natra-9: cmdbuf.c atfree) */

int memcmp(const void *, const void *, __SIZE_TYPE__);

/* session 146: the recorder's own state is read once its queue is done */
const KH1Batcher *kh1_pipes_batcher(void) {
    nat_flush();
    kh1_recq_sync();
    return &recorder()->b;
}
const KH1CmdRec *kh1_pipes_recorder(void) {
    nat_flush();
    kh1_recq_sync();
    return recorder();
}

/* the registers of the last kick's state (most kicks repeat the last one's); the draw state and pass made from
 * them are the recorder's (last_d, last_p above) */
static KH1DrawRegs last_r;
static u32 last_scissor[2];
static s32 last_ustr; /* 2026-11-11: the full-screen u stretch the last state op carried (kh1_gs_ustretch_of) */
static int have_last;
/* session 150: kh1_gs_gen and PRIM at the last compare: unchanged, the registers are last_r's again (most kicks) */
static u32 last_gen, last_prim;

/* session 125: the primitive's vertex signature for batch.h's column groups (FNV-1a over the type and the
 * queued vertices; never 0).  Session 143: a word a step, not a byte (KH1GsVert is all u32; the A9 paid
 * a multiply a byte, ~7% of the GS worker); only equal signatures matter, so any good hash does */
static u32 prim_sig(u32 prim, const KH1GsVert *v, u32 n) {
    const u32 *q = (const u32 *)v;
    u32 h = 2166136261u ^ (prim & 7), i;
    h *= 16777619u;
    for (i = 0; i < n * (sizeof *v / 4); i++) {
        h = (h ^ q[i]) * 16777619u;
        h ^= h >> 15;
    }
    return h | 1;
}

/* wide screen: the view's margin in canvas sixteenths (kh1_view_side16), set with the HUD's anchors (plat_null.c
 * kh1_null_hud_wide); 0 keeps the PS2's 512-wide targets */
static s32 view_side16;
void kh1_pipes_view(s32 side16) { view_side16 = side16; }

/* session 146: the recorder's side of a kick.  The state op: data the draw's registers (KH1DrawRegs), then SCISSOR's
 * and XYOFFSET's lo / hi words (the pass reads them; as before, only a change of the registers or SCISSOR makes a
 * new state), 6 qwords an op (ops put one after another join, the last one then holds) */
#define STATE_QW 6
/* 2026-11-14 (statememo; docs/native-plan.md "The GPU thread's recording in Traverse Town"; config.txt statememo=, host
 * KH1_HOST_STATEMEMO).  A frame's state ops are nearly all the frame before's again (Traverse Town on the Vita: ~7,000 a
 * 2 s window, a few hundred different ones), and each derived its draw state (blend, alpha test, depth, sampler, shader
 * and pipeline keys) and its pass (target, size, scissor) from the registers again.  Both are functions of the op's
 * words, the view's margin and the resolution scale only, so they are kept by those (a direct-mapped table; a state
 * that takes another's place is derived again) and copied back.  0: derived every time, as before; 2: check mode, each
 * kept answer compared with one derived fresh (kh1_pipes_sm_bad) */
int kh1_pipes_statememo = 1;
u32 kh1_pipes_sm_ops, kh1_pipes_sm_hits, kh1_pipes_sm_bad;
#define SM_SLOTS 512u
typedef struct {
    u32 w[STATE_QW * 4];
    s32 side;
    f32 scale;
    u8 used;
    KH1DrawState d;
    KH1RenderPass p;
} SmEnt;
static SmEnt *sm_tab;
static void state_of(const u32 *d, KH1DrawState *od, KH1RenderPass *op) {
    /* the targets at the PS2's scale; under a wide view (kh1_view_init: the Vita's wide=1, the host's KH1_HOST_WIDE)
     * the 3D, display and Z-colour targets take the view's width, canvas x -side .. 512 + side */
    KH1Canvas c43 = { 1.0f, 0.0f, 0.0f, 0, 8192 };
    const u32 *w = d + sizeof rec_r / 4;
    KH1DrawRegs r;
    c43.vx0 = -view_side16;
    c43.vw = 8192 + 2 * view_side16;
    memcpy(&r, d, sizeof r);
    /* 2026-11-15: a full-screen packet's u stretch scales the draw's s and the shader's region with it (cmdbuf.c
     * sk_region): its state keeps the shader's step.  2026-11-16: remap passed, not written (gsconv runs this on the
     * GS worker while the GPU thread reads kh1_sampler_remap) */
    kh1_drawstate_of_rm(&r, od, w[4] ? 0 : kh1_sampler_remap);
    kh1_target_of(r.frame_lo, r.frame_hi, r.zbuf_lo, r.zbuf_hi, r.test_lo, w[0], w[1], w[2], w[3], &c43, kh1_render_scale, op);
}

/* 2026-11-16 (road-to-30.md step 8; docs/gs-conv-worker.md): the GS path's recording ops by part, as nt_mark does for
 * the native ops: only in the recording ops gsqueue.c times (1 in 8, kh1_recq_timed), x8; each mark gives the time
 * since the op's last mark to its part.  0 a state op's draw state and pass (derived, or kept by statememo), 1 the rest
 * of a state op (the recorder's state, the u stretch; with gsconv the copy of the worker's state), 2 a primitive op's
 * vertices (primasm, vertex.h's form and lift, the signature), 3 its recorder (the batcher's tests, the joins, a new
 * command), 4 / 5 the same for a strip op.  With gsconv, 2 and 4 are only the copies into the bulk buffer: the
 * conversion is the worker's (kh1_pipes_gc_us) */
volatile u32 kh1_pipes_gs_us[6];
static u32 gm_t, gm_op;
static void gs_mark(int part) {
    u32 t;
    if (!kh1_recq_timed || !kh1_vu1_clock) return;
    t = kh1_vu1_clock();
    if (part >= 0 && gm_op == kh1_recq_timed) kh1_pipes_gs_us[part] += (t - gm_t) * 8;
    gm_op = kh1_recq_timed;
    gm_t = t;
}

/* statememo's table, or a fresh derivation: the draw state and pass of a state op's words (d: STATE_QW qwords) */
static void state_derive(const u32 *d, KH1DrawState *od, KH1RenderPass *op) {
    kh1_pipes_sm_ops++;
    if (kh1_pipes_statememo && (sm_tab || (sm_tab = (SmEnt *)calloc(SM_SLOTS, sizeof *sm_tab)))) {
        u32 h = 2166136261u, i;
        SmEnt *e;
        for (i = 0; i < STATE_QW * 4; i++) {
            h = (h ^ d[i]) * 16777619u;
            h ^= h >> 15;
        }
        e = &sm_tab[h & (SM_SLOTS - 1)];
        if (e->used && e->side == view_side16 && e->scale == kh1_render_scale && !memcmp(e->w, d, sizeof e->w)) {
            kh1_pipes_sm_hits++;
            if (kh1_pipes_statememo == 2) {
                state_of(d, od, op);
                if (memcmp(od, &e->d, sizeof *od) || memcmp(op, &e->p, sizeof *op)) kh1_pipes_sm_bad++;
                return;
            }
            *od = e->d;
            *op = e->p;
            return;
        }
        state_of(d, od, op);
        memcpy(e->w, d, sizeof e->w);
        e->side = view_side16;
        e->scale = kh1_render_scale;
        e->d = *od;
        e->p = *op;
        e->used = 1;
        return;
    }
    state_of(d, od, op);
}
static void r_state(const u32 *a, const u32 *d, u32 nqw) {
    const u32 *w;
    (void)a;
    if (nqw < STATE_QW) return;
    gs_mark(-1);
    d += (nqw - STATE_QW) * 4;
    w = d + sizeof rec_r / 4;
    memcpy(&rec_r, d, sizeof rec_r);
    kh1_cmd_ustretch(rec, (s32)w[4]); /* 2026-11-11: a full-screen packet's u stretch (cmdbuf.c KH1Cmd.sk) */
    kh1_cmd_state(rec, &last_d, &last_p); /* 2026-11-14 (cmdbuf.c keymemo): the state every draw up to the next op is in */
    gs_mark(1);
    state_derive(d, &last_d, &last_p);
    gs_mark(0);
}

/* 2026-11-16 (gsconv; config.txt gsconv=, host KH1_HOST_GSCONV; road-to-30.md step 8, docs/gs-conv-worker.md).  The
 * GS path's ops carried the GS's vertices, and the GPU thread turned each primitive into GPU vertices (primasm, vertex.h's
 * form and lift, the batcher's signature) before the recorder joined it; a state op's draw state and pass were derived
 * there too.  None of that reads the recorder: it is a function of the op's words, the view's margin and the scale, so
 * the GS worker (which has the room: ~1,000 ms a 2 s window waiting for the GPU thread) does it as it puts the op, and
 * the GPU thread is left the recorder's work.  The ops' forms:
 *   r_state_c  the state op's STATE_QW qwords, then the worker's KH1DrawState and KH1RenderPass (GC_DP_QW qwords)
 *   r_prim_c   arguments PRIM and n as r_prim's; a primitive a chunk: a qword (its signature, the vertex count the
 *              assembler gave), then nper GPU vertices (6 for a sprite, else n)
 *   r_strip_c  arguments PRIM and n as r_strip's; a strip a chunk: a qword (its triangle count t), the t signatures
 *              (t / 4 qwords, rounded up), then the t triangles' 3 GPU vertices each (IIP 0's colour and the lift
 *              applied, as r_strip gives them)
 * The worker keeps the state its ops were converted with (gc_d / gc_p, as the GPU thread's last_d / last_p after
 * the same state op), and the GPU thread's r_state_c keeps rec_r, last_d and last_p as r_state does, so the native ops
 * and the GS ops still sent the old way (a primitive with no room in an op, gsconv 0) read the same state.  0: the
 * ops as before.  Read when the recorder is made */
int kh1_pipes_gsconv = 1;
static KH1DrawState gc_d;
static KH1RenderPass gc_p;
u32 kh1_pipes_gc_prims, kh1_pipes_gc_strips, kh1_pipes_gc_tris, kh1_pipes_gc_short;
volatile u32 kh1_pipes_gc_us; /* the worker's conversions, 1 put in 8 timed, x8 */
static u32 gc_seq;
#define GC_DP_QW ((sizeof(KH1DrawState) + sizeof(KH1RenderPass) + 15) / 16)
#define GC_STRIP_QW (1 + (KH1_GS_STRIP_MAX + 3) / 4 + (KH1_GS_STRIP_MAX - 2) * 3 * (sizeof(KH1GpuVert) / 16))
static u32 gc_buf[GC_STRIP_QW * 4];
static void r_state_c(const u32 *a, const u32 *d, u32 nqw) {
    const u32 *w;
    (void)a;
    if (nqw < STATE_QW + GC_DP_QW) return;
    gs_mark(-1);
    d += (nqw - STATE_QW - GC_DP_QW) * 4;
    w = d + sizeof rec_r / 4;
    memcpy(&rec_r, d, sizeof rec_r);
    kh1_cmd_ustretch(rec, (s32)w[4]);
    kh1_cmd_state(rec, &last_d, &last_p);
    memcpy(&last_d, d + STATE_QW * 4, sizeof last_d);
    memcpy(&last_p, (const u8 *)(d + STATE_QW * 4) + sizeof last_d, sizeof last_p);
    gs_mark(1);
}

/* 0.0.96 (cmdbuf.c primbulk): an op's primitives once the recorder only joins them (kh1_cmd_prims_ok), their GPU
 * vertices gathered here and joined in bulk (kh1_cmd_prims_put); a multiple of 6, 3 and 2 vertices */
#define BULK_V 504
static KH1GpuVert bulk_v[BULK_V];
static u32 bulk_n, bulk_per, bulk_cnt;
static void bulk_flush(void) {
    u32 i;
    if (bulk_cnt && !kh1_cmd_prims_put(rec, &last_d, bulk_v, bulk_per, bulk_cnt))
        for (i = 0; i < bulk_cnt; i++) /* (the ring is full: one at a time, as before; the batcher reads no signature
                                        * in this state, so any nonzero one) */
            kh1_cmd_prim(rec, &last_d, &last_p, bulk_v + i * bulk_per, bulk_per, 1);
    bulk_n = bulk_cnt = 0;
}
/* room for one more primitive of nper vertices (flushing when full), or 0 */
static KH1GpuVert *bulk_slot(u32 nper) {
    KH1GpuVert *o;
    if (bulk_cnt && bulk_per != nper) bulk_flush();
    if (bulk_n + nper > BULK_V) bulk_flush();
    bulk_per = nper;
    o = bulk_v + bulk_n;
    bulk_n += nper;
    bulk_cnt++;
    return o;
}

/* 2026-11-14 (primfirst; config.txt primfirst=, host KH1_HOST_PRIMFIRST): an op's first primitive went to the recorder
 * on its own (its signature hashed, the batcher's group tests, an event, its vertices' own ring copy) and only then was
 * the recorder asked whether the rest could be joined in bulk.  The question's answer does not depend on that primitive
 * when the op before left the recorder in the same state (ops are split by a vertex count, not only by a state), so it
 * is asked first: steady from the op's start, every primitive goes in bulk.  0: asked after the first, as before */
int kh1_pipes_primfirst = 1;
u32 kh1_pipes_pf_ops, kh1_pipes_pf_steady; /* the GS path's primitive ops, and those steady from their first primitive */
static int prim_first(void) {
    kh1_pipes_pf_ops++;
    if (!kh1_pipes_primfirst || !kh1_cmd_prims_ok(rec, &last_d, &last_p)) return 0;
    kh1_pipes_pf_steady++;
    return 1;
}

/* the primitive op: arguments PRIM and the vertex count n, data the n queued vertices (KH1GsVert, 2 qwords each);
 * the ops of the next primitives with the same PRIM and n join it */
static void r_prim_in(const u32 *a, const u32 *d, u32 nqw) {
    u32 prim = a[0], n = a[1], t = prim & 7, step = n * (u32)(sizeof(KH1GsVert) / 16), q = 0, i, nv;
    u32 nper = t == 6 ? 6 : n;
    int steady = 0;
    KH1PrimAsm pa;
    KH1PaVert out[6];
    KH1GpuVert gv[6];
    KH1VertCtx vc;
    KH1BatchKey key;
    int prepared=kh1_pipes_primprep;
    u32 count=0;
    gs_mark(-1);
    kh1_vertex_ctx(&vc, &last_p, rec_r.zbuf_lo, prim, rec_r.tex0_lo, rec_r.tex0_hi);
    kh1_vertex_lift_ctx(&vc, rec_r.zbuf_hi, rec_r.test_lo);
    gs_mark(2);
    if(prepared)kh1_batch_key(&last_d,&last_p,&key);
    steady = prim_first();
    gs_mark(3);
    do {
        const KH1GsVert *v = (const KH1GsVert *)(d + q * 4);
        u32 sig;
        /* session 126: the primitive's GPU vertices: a fresh list of its type (a strip's or fan's kick is one triangle
         * of the vertices the hook gives) through primasm.h and vertex.h */
        if(prepared)nv=kh1_primprep_vertices(prim,(const KH1PaVert *)v,n,out);
        else {
            nv = 0;
            memset(&pa, 0, sizeof pa);
            kh1_pa_prim(&pa, (prim & ~7u) | (t == 2 ? 1 : t == 4 || t == 5 ? 3 : t));
            for (i = 0; i < n; i++) nv = kh1_pa_vertex(&pa, (const KH1PaVert *)&v[i], 1, out);
            kh1_vertex_ctx(&vc, &last_p, rec_r.zbuf_lo, prim, rec_r.tex0_lo, rec_r.tex0_hi);
            kh1_vertex_lift_ctx(&vc, rec_r.zbuf_hi, rec_r.test_lo);
        }
        count++;
        if (steady && nv == nper && nper <= 6) {
            KH1GpuVert *slot = bulk_slot(nper);
            kh1_vertex_of(&vc, out, nv, slot);
            if (vc.lift) kh1_vertex_lift(&vc, slot, nv);
            gs_mark(2);
            continue;
        }
        bulk_flush();
        kh1_vertex_of(&vc, out, nv, gv);
        if (vc.lift) kh1_vertex_lift(&vc, gv, nv);
        sig = prim_sig(prim, v, n);
        gs_mark(2);
        if(prepared)kh1_cmd_prim_key(rec,&last_d,&last_p,gv,nper,sig,&key);
        else kh1_cmd_prim(rec, &last_d, &last_p, gv, nper, sig);
        if (!steady && step && q + step < nqw) steady = kh1_cmd_prims_ok(rec, &last_d, &last_p);
        gs_mark(3);
    } while (step && (q += step) < nqw);
    bulk_flush();
    gs_mark(3);
    kh1_pipes_prep_stats[KH1_PREP_OPS]++;
    kh1_pipes_prep_stats[KH1_PREP_PRIMS]+=count;
    if(prepared) {
        if(kh1_primprep_list(prim,n))kh1_pipes_prep_stats[KH1_PREP_LISTS]+=count;
        if(count>1) {
            kh1_pipes_prep_stats[KH1_PREP_CTX_SAVED]+=count-1;
            if(last_d.n)kh1_pipes_prep_stats[KH1_PREP_KEYS_SAVED]+=count-1;
        }
    }
}
static void r_prim(const u32 *a,const u32 *d,u32 nqw) {
    Kh1ProfileFlow flow=kh1_profile_flow_begin(0);
    r_prim_in(a,d,nqw);
    kh1_profile_flow_end(0,flow);
}

/* session 151: a strip's op (kh1_gs_strip_hook): arguments PRIM, the vertex count n and the queued count nq, data the
 * draw bits and the n vertices.  Each vertex goes to the GPU's form once, and each triangle a bit names goes to the
 * recorder as r_prim gives it (the vertices in the GS's order, IIP 0's colour the last vertex's, the same signature);
 * the ops of the next strips with the same arguments join it */
static void r_strip_in(const u32 *a, const u32 *d, u32 nqw) {
    u32 prim = a[0], n = a[1], step = KH1_GS_STRIP_MASK / 4 + n * (u32)(sizeof(KH1GsVert) / 16), q = 0, j;
    int steady = 0;
    KH1GpuVert gv[KH1_GS_STRIP_MAX], tri[3];
    KH1VertCtx vc;
    KH1BatchKey key;
    int prepared=kh1_pipes_primprep;
    u32 count=0;
    gs_mark(-1);
    if(prepared)kh1_batch_key(&last_d,&last_p,&key);
    gs_mark(5);
    kh1_vertex_ctx(&vc, &last_p, rec_r.zbuf_lo, prim, rec_r.tex0_lo, rec_r.tex0_hi);
    kh1_vertex_lift_ctx(&vc, rec_r.zbuf_hi, rec_r.test_lo); /* 2026-11-12: vertex.h "kh1_vertex_lift" */
    gs_mark(4);
    steady = prim_first();
    gs_mark(5);
    do {
        const u32 *m = d + q * 4;
        const KH1GsVert *v = (const KH1GsVert *)(m + KH1_GS_STRIP_MASK);
        kh1_vertex_of(&vc, (const KH1PaVert *)v, n, gv);
        gs_mark(4);
        for (j = 2; j < n; j++) {
            KH1GpuVert *o;
            u32 sig;
            if (!(m[j >> 5] >> (j & 31) & 1)) continue;
            o = steady ? bulk_slot(3) : tri;
            o[0] = gv[j - 2];
            o[1] = gv[j - 1];
            o[2] = gv[j];
            if (!(prim >> 3 & 1)) { /* IIP 0: the colour of the vertex that drew (primasm.c) */
                memcpy(o[0].rgba, gv[j].rgba, sizeof o[0].rgba);
                memcpy(o[1].rgba, gv[j].rgba, sizeof o[1].rgba);
            }
            count++;
            if (vc.lift) kh1_vertex_lift(&vc, o, 3); /* (each triangle its own plane: the strip's vertices are copies) */
            if (steady) continue;
            sig = prim_sig(prim, v + j - 2, 3);
            gs_mark(4);
            if(prepared)kh1_cmd_prim_key(rec,&last_d,&last_p,tri,3,sig,&key);
            else kh1_cmd_prim(rec, &last_d, &last_p, tri, 3, sig);
            steady = kh1_cmd_prims_ok(rec, &last_d, &last_p);
            gs_mark(5);
        }
        gs_mark(4);
    } while ((q += step) < nqw);
    bulk_flush();
    gs_mark(5);
    kh1_pipes_prep_stats[KH1_PREP_OPS]++;
    kh1_pipes_prep_stats[KH1_PREP_STRIP_TRIS]+=count;
    if(prepared && count>1 && last_d.n)kh1_pipes_prep_stats[KH1_PREP_KEYS_SAVED]+=count-1;
}
static void r_strip(const u32 *a,const u32 *d,u32 nqw) {
    Kh1ProfileFlow flow=kh1_profile_flow_begin(1);
    r_strip_in(a,d,nqw);
    kh1_profile_flow_end(1,flow);
}

/* gsconv's primitive op on the GPU thread: r_prim_in with the vertices the worker made */
static void r_prim_c(const u32 *a, const u32 *d, u32 nqw) {
    u32 prim = a[0], n = a[1], t = prim & 7, nper = t == 6 ? 6 : n, step = 1 + nper * (u32)(sizeof(KH1GpuVert) / 16), q = 0;
    int steady;
    KH1BatchKey key;
    int prepared = kh1_pipes_primprep;
    u32 count = 0;
    Kh1ProfileFlow flow = kh1_profile_flow_begin(0);
    gs_mark(-1);
    if (prepared) kh1_batch_key(&last_d, &last_p, &key);
    steady = prim_first();
    gs_mark(3);
    do {
        const u32 *h = d + q * 4;
        const KH1GpuVert *gv = (const KH1GpuVert *)(h + 4);
        count++;
        if (steady && h[1] == nper) {
            memcpy(bulk_slot(nper), gv, nper * sizeof *gv);
            gs_mark(2);
            continue;
        }
        bulk_flush();
        if (prepared) kh1_cmd_prim_key(rec, &last_d, &last_p, gv, nper, h[0], &key);
        else kh1_cmd_prim(rec, &last_d, &last_p, gv, nper, h[0]);
        if (!steady && q + step < nqw) steady = kh1_cmd_prims_ok(rec, &last_d, &last_p);
        gs_mark(3);
    } while ((q += step) < nqw);
    bulk_flush();
    gs_mark(3);
    kh1_pipes_prep_stats[KH1_PREP_OPS]++;
    kh1_pipes_prep_stats[KH1_PREP_PRIMS] += count;
    if (prepared) {
        if (kh1_primprep_list(prim, n)) kh1_pipes_prep_stats[KH1_PREP_LISTS] += count;
        if (count > 1) {
            kh1_pipes_prep_stats[KH1_PREP_CTX_SAVED] += count - 1;
            if (last_d.n) kh1_pipes_prep_stats[KH1_PREP_KEYS_SAVED] += count - 1;
        }
    }
    kh1_profile_flow_end(0, flow);
}

/* gsconv's strip op on the GPU thread: r_strip_in with the triangles the worker made */
static void r_strip_c(const u32 *a, const u32 *d, u32 nqw) {
    u32 q = 0, k, count = 0;
    int steady;
    KH1BatchKey key;
    int prepared = kh1_pipes_primprep;
    Kh1ProfileFlow flow = kh1_profile_flow_begin(1);
    (void)a;
    gs_mark(-1);
    if (prepared) kh1_batch_key(&last_d, &last_p, &key);
    steady = prim_first();
    gs_mark(5);
    do {
        const u32 *h = d + q * 4, nt = h[0], sq = (nt + 3) / 4;
        const KH1GpuVert *tv = (const KH1GpuVert *)(h + 4 + sq * 4);
        for (k = 0; k < nt; k++, tv += 3) {
            count++;
            if (steady) {
                memcpy(bulk_slot(3), tv, 3 * sizeof *tv);
                continue;
            }
            gs_mark(4);
            if (prepared) kh1_cmd_prim_key(rec, &last_d, &last_p, tv, 3, h[4 + k], &key);
            else kh1_cmd_prim(rec, &last_d, &last_p, tv, 3, h[4 + k]);
            steady = kh1_cmd_prims_ok(rec, &last_d, &last_p);
            gs_mark(5);
        }
        gs_mark(4);
        q += 1 + sq + nt * 3 * (u32)(sizeof(KH1GpuVert) / 16);
    } while (q < nqw);
    bulk_flush();
    gs_mark(5);
    kh1_pipes_prep_stats[KH1_PREP_OPS]++;
    kh1_pipes_prep_stats[KH1_PREP_STRIP_TRIS] += count;
    if (prepared && count > 1 && last_d.n) kh1_pipes_prep_stats[KH1_PREP_KEYS_SAVED] += count - 1;
    kh1_profile_flow_end(1, flow);
}

/* the worker's side of gsconv: a state op's state (gc_d / gc_p), a primitive's and a strip's chunks */
static void gc_state(const u32 *w) {
    u32 b[(STATE_QW + GC_DP_QW) * 4];
    memset(b, 0, sizeof b);
    memcpy(b, w, STATE_QW * 16);
    state_derive(w, &gc_d, &gc_p);
    memcpy(b + STATE_QW * 4, &gc_d, sizeof gc_d);
    memcpy((u8 *)(b + STATE_QW * 4) + sizeof gc_d, &gc_p, sizeof gc_p);
    kh1_recq_put(r_state_c, 0, 0, b, STATE_QW + GC_DP_QW);
}
/* (issue 215: the chunks are made by gc_prim_chunk / gc_strip_chunk, which pppgpu's runs below share with a vertex
 * context made once a run) */
#define GC_GQ ((u32)(sizeof(KH1GpuVert) / 16))
static void gc_ctx(KH1VertCtx *vc, u32 prim) {
    kh1_vertex_ctx(vc, &gc_p, last_r.zbuf_lo, prim, last_r.tex0_lo, last_r.tex0_hi);
    kh1_vertex_lift_ctx(vc, last_r.zbuf_hi, last_r.test_lo);
}
/* a primitive's chunk at o (1 + nper * GC_GQ qwords, returned) */
static u32 gc_prim_chunk(const KH1VertCtx *vc, u32 prim, const KH1GsVert *v, u32 n, u32 *o) {
    u32 t = prim & 7, nper = t == 6 ? 6 : n, nv, i;
    KH1PaVert out[6];
    KH1GpuVert *gv = (KH1GpuVert *)(o + 4);
    if (kh1_pipes_primprep) nv = kh1_primprep_vertices(prim, (const KH1PaVert *)v, n, out);
    else {
        KH1PrimAsm pa;
        nv = 0;
        memset(&pa, 0, sizeof pa);
        kh1_pa_prim(&pa, (prim & ~7u) | (t == 2 ? 1 : t == 4 || t == 5 ? 3 : t));
        for (i = 0; i < n; i++) nv = kh1_pa_vertex(&pa, (const KH1PaVert *)&v[i], 1, out);
    }
    if (nv > nper) nv = nper;
    if (nv < nper) { /* (r_prim recorded the slots past nv as the stack left them; here they are zeros) */
        memset(gv + nv, 0, (nper - nv) * sizeof *gv);
        kh1_pipes_gc_short++;
    }
    kh1_vertex_of(vc, out, nv, gv);
    if (vc->lift) kh1_vertex_lift(vc, gv, nv);
    o[0] = prim_sig(prim, v, n);
    o[1] = nv;
    o[2] = o[3] = 0;
    kh1_pipes_gc_prims++;
    return 1 + nper * GC_GQ;
}
/* issue 229 (docs/ppp-native.md "The sprite's GPU vertices"; config pppsprconv=, host KH1_HOST_PPPSPRCONV; 1 the
 * default): a SPRITE's chunk for pppgpu's runs (pg_prim_hook) with the same bytes as gc_prim_chunk's, with less work.
 * gc_prim_chunk takes it through primasm.c's assembler (a cleared KH1PrimAsm, two kicks: its six corners (x0 y0)
 * (x1 y0) (x0 y1) (x0 y1) (x1 y0) (x1 y1), each the second vertex with the X, U and S of one vertex and the Y, V and
 * T of the other) and converts all six (kh1_vertex_of).  A GPU vertex's x and s come from the corner's X and U or S
 * alone, its y and t from its Y and V or T, the rest from the second vertex: so the two diagonal corners are
 * converted (one kh1_vertex_of call of two vertices) and the other four are those two's fields put together.  0 the
 * off switch (gc_prim_chunk); 2 the check mode: gc_prim_chunk makes the chunk again, which must be the same bytes,
 * and both makers are timed on the same sprites */
int kh1_pipes_pppsprconv = 1;
u32 kh1_pipes_ps_n, kh1_pipes_ps_chk_n, kh1_pipes_ps_chk_bad, kh1_pipes_ps_chk_us[2];
static u32 ps_chunk(const KH1VertCtx *vc, u32 prim, const KH1GsVert *v, u32 *o) {
    KH1PaVert in[2];
    KH1GpuVert d[2], *gv = (KH1GpuVert *)(o + 4);
    const KH1PaVert *v0 = (const KH1PaVert *)&v[0], *v1 = (const KH1PaVert *)&v[1];
    in[0] = *v1; /* corner (x0 y0): the second vertex with the first's X, Y, U, V, S and T */
    in[0].xy = v0->xy;
    in[0].uv = v0->uv;
    in[0].s = v0->s;
    in[0].t = v0->t;
    in[1] = *v1; /* corner (x1 y1) */
    kh1_vertex_of(vc, in, 2, d);
    gv[0] = d[0];
    gv[1] = d[0]; /* (x1 y0) */
    gv[1].x = d[1].x;
    gv[1].s = d[1].s;
    gv[2] = d[0]; /* (x0 y1) */
    gv[2].y = d[1].y;
    gv[2].t = d[1].t;
    gv[3] = gv[2];
    gv[4] = gv[1];
    gv[5] = d[1];
    if (vc->lift) kh1_vertex_lift(vc, gv, 6);
    o[0] = prim_sig(prim, v, 2);
    o[1] = 6;
    o[2] = o[3] = 0;
    kh1_pipes_gc_prims++;
    kh1_pipes_ps_n++;
    return 1 + 6 * GC_GQ;
}
/* a strip's chunk at o (returned: its qwords) */
static u32 gc_strip_chunk(const KH1VertCtx *vc, u32 prim, const u32 *d, u32 n, u32 *o) {
    const u32 *m = d;
    const KH1GsVert *v = (const KH1GsVert *)(d + KH1_GS_STRIP_MASK);
    u32 j, nt = 0, sq;
    KH1GpuVert gv[KH1_GS_STRIP_MAX], *w;
    for (j = 2; j < n; j++) nt += m[j >> 5] >> (j & 31) & 1;
    sq = (nt + 3) / 4;
    kh1_vertex_of(vc, (const KH1PaVert *)v, n, gv);
    w = (KH1GpuVert *)(o + 4 + sq * 4);
    o[0] = nt;
    o[1] = o[2] = o[3] = 0;
    for (j = 2, nt = 0; j < n; j++) {
        if (!(m[j >> 5] >> (j & 31) & 1)) continue;
        w[0] = gv[j - 2];
        w[1] = gv[j - 1];
        w[2] = gv[j];
        if (!(prim >> 3 & 1)) { /* IIP 0: the colour of the vertex that drew (primasm.c) */
            memcpy(w[0].rgba, gv[j].rgba, sizeof w[0].rgba);
            memcpy(w[1].rgba, gv[j].rgba, sizeof w[1].rgba);
        }
        if (vc->lift) kh1_vertex_lift(vc, w, 3);
        o[4 + nt] = prim_sig(prim, v + j - 2, 3);
        w += 3;
        nt++;
    }
    for (j = nt; j < sq * 4; j++) o[4 + j] = 0;
    kh1_pipes_gc_strips++;
    kh1_pipes_gc_tris += nt;
    return 1 + sq + nt * 3 * GC_GQ;
}
/* issue 244 (config pppconv=, host KH1_HOST_PPPCONV; docs/ppp-native.md "The effects' quads"; 1 the default): a
 * strip's chunk for pppgpu's runs (pg_strip_hook) made as gc_strip_chunk makes it, the same bytes, with less work a
 * vertex: the run's constants (the pass's offsets and scale, Z's clamp and scale: kh1_depth_f32's) taken once, each
 * vertex converted here with no call, and a vertex whose eight words are those of the vertex three before it given
 * that vertex's GPU vertex without converting it again: the PPP models' quads (vu0r_native.c func_001b3870's type 6
 * / 7 commands, four [ST, RGBAQ, XYZF] a loop, eight loops a packet, one strip with XYZF3 at each quad's first two
 * vertices) repeat the quad before's second and fourth vertex as their first and third; a lifted draw's triangles
 * (kh1_vertex_lift) lifted here with its constants taken once.  0 the off switch
 * (gc_strip_chunk); 2 the check mode: gc_strip_chunk makes the chunk again, which must be the same bytes */
int kh1_pipes_pppconv = 1;
u32 kh1_pipes_pc_strips, kh1_pipes_pc_verts, kh1_pipes_pc_reused, kh1_pipes_pc_chk_n, kh1_pipes_pc_chk_bad;
u32 kh1_pipes_pc_chk_us[2]; /* (the check mode's: microseconds in this maker, in gc_strip_chunk on the same strips) */
/* (issue 251: its constants, a vertex and a triangle are pc_k / pc_vert / pc_tri, which pq_strip below shares) */
typedef struct {
    s32 ofx, ofy;
    f32 ox, oy, scale, su, sv, zs, ztop, px;
    u32 zmax, fst, lift;
} PcK;
static void pc_k(const KH1VertCtx *vc, PcK *k) {
    const KH1RenderPass *p = vc->pass;
    k->ofx = p->ofx, k->ofy = p->ofy;
    k->ox = p->ox, k->oy = p->oy, k->scale = p->scale, k->su = vc->su, k->sv = vc->sv;
    k->zmax = kh1_depth_clamp(~0u, vc->zpsm), k->fst = vc->fst;
    k->zs = kh1_depth_f32(1, vc->zpsm); /* (kh1_depth_f32: the clamped Z times 2^-bits) */
    k->ztop = kh1_depth_f32(0xFFFFFFFFu, vc->zpsm), k->px = k->scale / 16.0f; /* (kh1_vertex_lift's) */
    k->lift = vc->lift;
}
/* kh1_vertex_of's steps for one vertex */
static __inline__ void pc_vert(const PcK *k, const KH1GsVert *a, KH1GpuVert *g) {
    u32 z;
    g->x = (((s32)(a->xy & 0xFFFF) - k->ofx + 8) / 16.0f + k->ox) * k->scale;
    g->y = (((s32)(a->xy >> 16) - k->ofy + 8) / 16.0f + k->oy) * k->scale;
    z = a->z > k->zmax ? k->zmax : a->z;
    g->z = (f32)z * k->zs;
    if (k->fst) {
        g->s = (f32)(a->uv & 0x3FFF) * k->su;
        g->t = (f32)(a->uv >> 16 & 0x3FFF) * k->sv;
        g->q = 1.0f;
    } else {
        memcpy(&g->s, &a->s, 4);
        memcpy(&g->t, &a->t, 4);
        memcpy(&g->q, &a->q, 4);
    }
    g->rgba[0] = (u8)a->rgba;
    g->rgba[1] = (u8)(a->rgba >> 8);
    g->rgba[2] = (u8)(a->rgba >> 16);
    g->rgba[3] = (u8)(a->rgba >> 24);
    g->f = (u8)a->f;
    g->pad[0] = g->pad[1] = g->pad[2] = 0;
}
/* the eight words of a vertex are those of another */
static __inline__ int pc_same(const KH1GsVert *a, const KH1GsVert *b) {
    const u32 *x = (const u32 *)a, *y = (const u32 *)b;
    return x[0] == y[0] && x[1] == y[1] && x[2] == y[2] && x[3] == y[3] && x[4] == y[4] && x[5] == y[5] &&
           x[6] == y[6] && x[7] == y[7];
}
/* a triangle of GPU vertices a, b, c at w (gc_strip_chunk's), lifted as kh1_vertex_lift lifts one with its constants
 * taken once */
static __inline__ void pc_tri(const PcK *k, u32 prim, const KH1GpuVert *a, const KH1GpuVert *b, const KH1GpuVert *c,
                          KH1GpuVert *w) {
    w[0] = *a;
    w[1] = *b;
    w[2] = *c;
    if (!(prim >> 3 & 1)) { /* IIP 0: the colour of the vertex that drew (primasm.c) */
        memcpy(w[0].rgba, c->rgba, sizeof w[0].rgba);
        memcpy(w[1].rgba, c->rgba, sizeof w[1].rgba);
    }
    if (k->lift) {
        f32 x1 = w[1].x - w[0].x, y1 = w[1].y - w[0].y, z1 = w[1].z - w[0].z;
        f32 x2 = w[2].x - w[0].x, y2 = w[2].y - w[0].y, z2 = w[2].z - w[0].z;
        f32 det = x1 * y2 - x2 * y1, lift = 3.0f * k->zs;
        u32 i;
        if ((det < 0.0f ? -det : det) > 1e-6f) {
            f32 la = (z1 * y2 - z2 * y1) / det, lb = (x1 * z2 - x2 * z1) / det;
            lift += ((la < 0.0f ? -la : la) + (lb < 0.0f ? -lb : lb)) * k->px;
        }
        for (i = 0; i < 3; i++) w[i].z = w[i].z + lift > k->ztop ? k->ztop : w[i].z + lift;
        kh1_vertex_lifted++;
    }
}
static u32 pc_strip_chunk(const KH1VertCtx *vc, u32 prim, const u32 *d, u32 n, u32 *o) {
    const u32 *m = d;
    const KH1GsVert *v = (const KH1GsVert *)(d + KH1_GS_STRIP_MASK);
    PcK k;
    u32 j, nt = 0, sq, reused = 0;
    KH1GpuVert gv[KH1_GS_STRIP_MAX], *w;
    pc_k(vc, &k);
    for (j = 2; j < n; j++) nt += m[j >> 5] >> (j & 31) & 1;
    sq = (nt + 3) / 4;
    for (j = 0; j < n; j++) {
        if (j >= 3 && pc_same(&v[j], &v[j - 3])) {
            gv[j] = gv[j - 3];
            reused++;
            continue;
        }
        pc_vert(&k, &v[j], &gv[j]);
    }
    w = (KH1GpuVert *)(o + 4 + sq * 4);
    o[0] = nt;
    o[1] = o[2] = o[3] = 0;
    for (j = 2, nt = 0; j < n; j++) { /* (gc_strip_chunk's) */
        if (!(m[j >> 5] >> (j & 31) & 1)) continue;
        pc_tri(&k, prim, &gv[j - 2], &gv[j - 1], &gv[j], w);
        o[4 + nt] = prim_sig(prim, v + j - 2, 3);
        w += 3;
        nt++;
    }
    for (j = nt; j < sq * 4; j++) o[4 + j] = 0;
    kh1_pipes_gc_strips++;
    kh1_pipes_gc_tris += nt;
    kh1_pipes_pc_strips++;
    kh1_pipes_pc_verts += n - reused;
    kh1_pipes_pc_reused += reused;
    return 1 + sq + nt * 3 * GC_GQ;
}
static int gc_prim(u32 prim, const KH1GsVert *v, u32 n) {
    u32 nper = (prim & 7) == 6 ? 6 : n, a[2], t0 = 0, timed = kh1_vu1_clock && !(++gc_seq & 7), nq;
    KH1VertCtx vc;
    if (!n || nper > 6) return 0;
    if (timed) t0 = kh1_vu1_clock();
    gc_ctx(&vc, prim);
    nq = gc_prim_chunk(&vc, prim, v, n, gc_buf);
    if (timed) kh1_pipes_gc_us += (kh1_vu1_clock() - t0) * 8;
    a[0] = prim;
    a[1] = n;
    kh1_recq_put(r_prim_c, a, 2, gc_buf, nq);
    return 1;
}
static int gc_strip(u32 prim, const u32 *d, u32 n) {
    u32 a[2], t0 = 0, timed = kh1_vu1_clock && !(++gc_seq & 7), nq;
    KH1VertCtx vc;
    if (n > KH1_GS_STRIP_MAX) return 0;
    if (timed) t0 = kh1_vu1_clock();
    gc_ctx(&vc, prim);
    nq = gc_strip_chunk(&vc, prim, d, n, gc_buf);
    if (timed) kh1_pipes_gc_us += (kh1_vu1_clock() - t0) * 8;
    a[0] = prim;
    a[1] = n;
    kh1_recq_put(r_strip_c, a, 2, gc_buf, nq);
    return 1;
}

/* 2026-11-14 (objtex, docs/native-plan.md "Object textures from the model's file"; gsmem.h kh1_gsmem_ot, dmawalk.c
 * w_objtex): a draw of renderer B's texture while it waits in the model's file binds the recorder's entries for the
 * file's own data, with no GS memory read: the texture cache's entry by a source key (the picture's address, bytes
 * and sample, as texsrc's key for the same upload, so the two paths share an entry; a draw with patches mixes each
 * patch's address, rectangle and bytes' hash in), its texels the picture's bytes with the patches' rows over them;
 * the palette cache's slot for the CLUT's address and its 256 words' hash, the entries those words in the CLUT
 * buffer's order (CSM 1: entries 8-15 and 16-23 of each 32 swapped).  The samples and hashes are taken once a frame
 * a pointer (ot_smp).  0 when an entry cannot be had: the caller has the uploads done and looks the GS way */
u32 kh1_pipes_ot_binds, kh1_pipes_ot_tex_built, kh1_pipes_ot_pal_built, kh1_pipes_ot_pal_ops, kh1_pipes_ot_fail,
    kh1_pipes_ot_us;
u32 kh1_pipes_ot_chk_n, kh1_pipes_ot_chk_tex, kh1_pipes_ot_chk_pal, kh1_pipes_ot_chk_texels;
/* 2026-11-23 (otsmp=1, docs/dma-vif-native.md "w_native_dir's parts, measured"): 1024 slots for the frame's samples
 * (0: 64, as before; the Darkside fight's binds cost ~276 us each, ~17-33 elsewhere).  kh1_pipes_otb: the binds' parts
 * in microseconds (the key, the cache's lookup, the palette, the ops put), the samples asked and hashed, the bytes
 * hashed whole, the patches keyed */
int kh1_pipes_otsmp = 1;
u32 kh1_pipes_otb[KH1_PIPES_OTB_N];
static struct { const void *p; u32 bytes, frame, v; } ot_smp[1024];
static u32 ot_sample(const void *p, u32 bytes, int full) {
    u32 k = (((u32)(unsigned long)p ^ bytes) * 2654435761u) >> (kh1_pipes_otsmp ? 22 : 26), v, i; /* (pictures lie 16 KiB apart, CLUTs 1 KiB) */
    kh1_pipes_otb[KH1_OTB_ASKED]++;
    if (ot_smp[k].p == p && ot_smp[k].bytes == (bytes | (u32)full << 31) && ot_smp[k].frame == tex->frame) return ot_smp[k].v;
    kh1_pipes_otb[KH1_OTB_HASHED]++;
    if (full) kh1_pipes_otb[KH1_OTB_BYTES] += bytes;
    if (full) {
        const u32 *w = (const u32 *)p;
        for (v = 2166136261u ^ bytes, i = 0; i < bytes / 4; i++) {
            v = (v ^ w[i]) * 16777619u;
            v ^= v >> 15;
        }
    } else
        v = kh1_gsmem_trust_sample(p, bytes);
    ot_smp[k].p = p;
    ot_smp[k].bytes = bytes | (u32)full << 31;
    ot_smp[k].frame = tex->frame;
    ot_smp[k].v = v;
    return v;
}
static u32 ot_mix(u32 h) {
    h ^= h >> 16;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    h *= 0xC2B2AE35u;
    return h ^ h >> 16;
}
static void ot_key(const KH1ObjTex *e, u32 *key) {
    u32 i;
    key[0] = (u32)(unsigned long)e->img[1].src;
    key[1] = e->img[1].qwc * 16;
    key[2] = ot_sample(e->img[1].src, key[1], 0) ^ kh1_gsmem_src_tag * 0x9E3779B1u; /* (gsmem.c kh1_gsmem_tex_src's) */
    for (i = 2; i < e->nimg; i++) {
        key[0] = ot_mix(key[0] ^ (u32)(unsigned long)e->img[i].src) + i;
        key[1] = ot_mix(key[1] ^ ((u32)e->img[i].x | (u32)e->img[i].y << 16)) ^ ((u32)e->img[i].w | (u32)e->img[i].h << 16) * 3;
        key[2] = ot_mix(key[2] ^ ot_sample(e->img[i].src, e->img[i].qwc * 16, 1));
    }
}
static int ot_fill(u32 *out, void *ctx) {
    const KH1ObjTex *e = (const KH1ObjTex *)ctx;
    const u8 *s = (const u8 *)e->img[1].src;
    u32 W = e->img[1].w, n = W * e->img[1].h, i, j, x, y;
    for (j = 0; j < n; j++) out[j] = s[j];
    for (i = 2; i < e->nimg; i++) {
        s = (const u8 *)e->img[i].src;
        for (y = 0; y < e->img[i].h; y++)
            for (x = 0; x < e->img[i].w; x++) out[(e->img[i].y + y) * W + e->img[i].x + x] = s[y * e->img[i].w + x];
    }
    return 0;
}
static void ot_cols(const u32 *src, u32 *col) {
    u32 i;
    for (i = 0; i < 256; i++) col[i] = src[(i & 0xE7) | (i & 8) << 1 | (i & 0x10) >> 1];
}
static struct { const u32 *src; u32 hash, gen; s16 slot; } ot_pals[256];
static int ot_palette(const u32 *src, int *fill) {
    u32 h = ot_sample(src, 1024, 1), k = ((u32)(unsigned long)src * 2654435761u) >> 24;
    u32 col[256];
    int slot;
    *fill = 0;
    if (ot_pals[k].src == src && ot_pals[k].hash == h && pal->slot[ot_pals[k].slot].gen == ot_pals[k].gen &&
        pal->slot[ot_pals[k].slot].n == 256) {
        kh1_palcache_hit(pal, ot_pals[k].slot);
        return ot_pals[k].slot;
    }
    ot_cols(src, col);
    slot = kh1_palcache_get(pal, col, 256, fill);
    if (slot >= 0) {
        ot_pals[k].src = src;
        ot_pals[k].hash = h;
        ot_pals[k].gen = pal->slot[slot].gen;
        ot_pals[k].slot = (s16)slot;
        kh1_pipes_ot_pal_built++;
    }
    return slot;
}
/* 2026-11-30 (docs/gs-worker-ops.md "Object textures bound by their source"; config.txt otkeep=, host KH1_HOST_OTKEEP;
 * 1 the default): a renderer B texture bound from the model's file again with the same sources (the CLUT, the picture
 * and the patches where the file has them, the same TEX0) takes its last bind's answer (the texture cache's slot and
 * the palette's) while neither cache dropped them (the slot's sgen, the palette's gen) and a sample of the CLUT and the
 * picture (12 words) is the same, with no key, no lookup and no palette hash; the whole bind is done again every
 * `per` frames (1, doubling to 16 while it finds the same, back to 1 when it differs), so a texture changed in place
 * is seen at the latest then.  The ops put are the same.  0 the off switch; 2 the check mode: every bind done whole,
 * the kept answer compared.  kh1_pipes_ok_n: [0] binds from a kept answer, [1] whole binds that had one (its turn),
 * [2] of them a different answer, [3] check mode's compares, [4] of them different, [5] answers kept */
int kh1_pipes_otkeep = 1;
u32 kh1_pipes_ok_n[6];
#define OK_N 1024
static struct {
    const u32 *src[KH1_OT_IMG];
    u32 qwc[KH1_OT_IMG], nimg, lo, hi, sgen, pgen, frame, smp[12];
    s32 slot;
    s16 ps;
    u8 per, ok;
} ok_tab[OK_N];
static u32 ok_idx(const KH1ObjTex *e, u32 lo) {
    return (((u32)(unsigned long)e->img[1].src >> 4) ^ ((u32)(unsigned long)e->img[0].src >> 6) ^ lo * 2654435761u) &
           (OK_N - 1);
}
static void ok_smp(const KH1ObjTex *e, u32 *v) {
    const u32 *c = e->img[0].src, *t = e->img[1].src;
    u32 n = e->img[1].qwc * 4, i;
    for (i = 0; i < 8; i++) v[i] = c[i * 32 + 7 * i % 32]; /* (eight of the CLUT's 256 words) */
    v[8] = t[0];
    v[9] = n > 1 ? t[n / 3] : 0;
    v[10] = n > 2 ? t[n * 2 / 3] : 0;
    v[11] = n ? t[n - 1] : 0;
}
static int ok_same(u32 k, const KH1ObjTex *e, u32 lo, u32 hi) {
    u32 i;
    if (!ok_tab[k].ok || ok_tab[k].nimg != e->nimg || ok_tab[k].lo != lo || ok_tab[k].hi != hi) return 0;
    for (i = 0; i < e->nimg && i < KH1_OT_IMG; i++)
        if (ok_tab[k].src[i] != e->img[i].src || ok_tab[k].qwc[i] != e->img[i].qwc) return 0;
    return 1;
}
/* the kept answer still holds: neither cache dropped it, the sample the same */
static int ok_holds(u32 k, const KH1ObjTex *e) {
    u32 v[12];
    s32 sl = ok_tab[k].slot;
    if (sl < 0 || sl >= KH1_TEXCACHE_SLOTS || tex->sgen[sl] != ok_tab[k].sgen || !tex->slot[sl].n) return 0;
    if (ok_tab[k].ps < 0 || pal->slot[ok_tab[k].ps].gen != ok_tab[k].pgen || pal->slot[ok_tab[k].ps].n != 256) return 0;
    ok_smp(e, v);
    return !memcmp(v, ok_tab[k].smp, sizeof v);
}
static void ok_keep(u32 k, const KH1ObjTex *e, u32 lo, u32 hi, s32 slot, int ps, int had) {
    u32 i, same = had && ok_tab[k].slot == slot && ok_tab[k].ps == ps;
    if (had) {
        kh1_pipes_ok_n[1]++;
        if (!same) kh1_pipes_ok_n[2]++;
    } else
        kh1_pipes_ok_n[5]++;
    ok_tab[k].per = same ? (ok_tab[k].per < 16 ? ok_tab[k].per * 2 : 16) : 1;
    for (i = 0; i < KH1_OT_IMG; i++) {
        ok_tab[k].src[i] = i < e->nimg ? e->img[i].src : 0;
        ok_tab[k].qwc[i] = i < e->nimg ? e->img[i].qwc : 0;
    }
    ok_tab[k].nimg = e->nimg;
    ok_tab[k].lo = lo;
    ok_tab[k].hi = hi;
    ok_tab[k].slot = slot;
    ok_tab[k].sgen = tex->sgen[slot];
    ok_tab[k].ps = (s16)ps;
    ok_tab[k].pgen = pal->slot[ps].gen;
    ok_tab[k].frame = tex->frame + ok_tab[k].per;
    ok_smp(e, ok_tab[k].smp);
    ok_tab[k].ok = 1;
}
static int ot_bind(u32 lo, u32 hi) {
    const KH1ObjTex *e = kh1_gsmem_ot;
    u32 key[3], a[5], t0 = kh1_vu1_clock ? kh1_vu1_clock() : 0, t1 = 0, t2 = 0, ok = 0;
    int decoded = 0, fill = 0, ps, got, tm = kh1_ndt_on && kh1_vu1_clock; /* (the binds' split timed with ndtime=1 only) */
    int had = 0, kept = 0, okon = kh1_pipes_otkeep && e->nimg >= 2;
    s32 slot;
    if (!tex_ok) return 0;
    if (okon) {
        ok = ok_idx(e, lo);
        had = ok_same(ok, e, lo, hi);
        if (had && ok_holds(ok, e) && (s32)(tex->frame - ok_tab[ok].frame) < 0) {
            if (kh1_pipes_otkeep == 1) { /* the kept answer: the caches' use marks as the lookups would make them */
                KH1TexSlot *ts;
                slot = ok_tab[ok].slot;
                ps = ok_tab[ok].ps;
                ts = &tex->slot[slot];
                tex->draws++;
                tex->use++;
                ts->frame = tex->frame;
                if (tex->own_on) tex->own[slot] = tex->frame; /* (#511: srctex=2's count) */
                ts->use = tex->use;
                tex->hash_hits++;
                tex->key_hits++;
                tex->last = slot;
                kh1_palcache_hit(pal, ps);
                kh1_pipes_ok_n[0]++;
                goto put;
            }
            kept = 1; /* (check mode: done whole below, compared) */
        }
    }
    ot_key(e, key);
    if (e->nimg > 2) kh1_pipes_otb[KH1_OTB_PATCHES] += e->nimg - 2;
    if (tm) {
        t1 = kh1_vu1_clock();
        kh1_pipes_otb[KH1_OTB_KEY] += t1 - t0;
    }
    kh1_texcache_get_key(tex, lo, hi, key, ot_fill, (void *)(unsigned long)e, &decoded);
    got = (slot = tex->last) >= 0;
    lt_tex = 0; /* (#517: texcheck=1's last texels may have been given back) */
    if (got && !tex->slot[slot].tex) kh1_pipes_th_n[0]++;
    if (tm) {
        t2 = kh1_vu1_clock();
        kh1_pipes_otb[KH1_OTB_GET] += t2 - t1;
    }
    if (got) {
        ps = ot_palette(e->img[0].src, &fill);
        if (tm) kh1_pipes_otb[KH1_OTB_PAL] += kh1_vu1_clock() - t2;
    }
    if (!got || ps < 0) {
        kh1_pipes_ot_fail++;
        if (okon) ok_tab[ok].ok = 0;
        return 0;
    }
    if (kept) {
        kh1_pipes_ok_n[3]++;
        if (ok_tab[ok].slot != slot || ok_tab[ok].ps != ps || decoded || fill) kh1_pipes_ok_n[4]++;
    }
    if (okon && !kept && !decoded) ok_keep(ok, e, lo, hi, slot, ps, had);
    else if (okon && decoded) ok_tab[ok].ok = 0;
put:
    if (tm) t2 = kh1_vu1_clock();
    kh1_pipes_ot_binds++;
    a[0] = lo;
    a[1] = hi;
    a[2] = (u32)slot;
    a[3] = (u32)decoded;
    a[4] = decoded ? tex->slot[slot].n : 0;
    if (decoded) mark_tex(slot), kh1_pipes_ot_tex_built++;
    nat_flush();
    kh1_recq_put(r_texture, a, 5, atf_buf, decoded ? atf_tex_data(slot) : 0);
    if (ps != a_pslot || fill) { /* (the palette the recorder has bound is this one otherwise) */
        a[2] = (u32)ps;
        a[3] = (u32)fill;
        mark_pal(ps, fill);
        nat_flush();
        kh1_recq_put(r_palette, a, 4, atf_buf, fill ? atf_pal_data(ps) : 0);
        cb_put = 1;
        a_pslot = (s16)ps;
        pk_col = 1;
        kh1_pipes_ot_pal_ops++;
    }
    lt_ok = 0;
    oc_ok = 0;
    pal_look = 0;
    if (kh1_vu1_clock) {
        t1 = kh1_vu1_clock();
        kh1_pipes_ot_us += t1 - t0;
        if (tm) kh1_pipes_otb[KH1_OTB_PUT] += t1 - t2;
    }
    return 1;
}
/* objtex=2: the texture just uploaded the GS way (kh1_gsmem_ot_chk): the texels and the palette the file gives,
 * compared with GS memory's decode of the TEX0 and the CLUT buffer's entries */
static void ot_check(u32 lo, u32 hi) {
    static u32 *fa, *fb;
    const KH1ObjTex *e = kh1_gsmem_ot_chk;
    const KH1GsState *s = kh1_gs_state();
    u32 n = (u32)e->img[1].w * e->img[1].h, i, bad = 0, col[256], got[256], key[3];
    if (!fa && !(fa = (u32 *)malloc((1u << 20) * 4))) return;
    if (!fb && !(fb = (u32 *)malloc((1u << 20) * 4))) return;
    ot_key(e, key); /* (the samples taken as a bind takes them) */
    ot_fill(fa, (void *)(unsigned long)e);
    tex_read(lo, hi, fb, 0);
    for (i = 0; i < n; i++) bad += fa[i] != fb[i];
    kh1_pipes_ot_chk_n++;
    kh1_pipes_ot_chk_texels += n;
    if (bad) {
        if (kh1_pipes_ot_chk_tex < 16)
            printf("kh1-host: objtex check: TEX0 %08x %08x from %p (%u images): %u of %u texels differ from GS memory's\n",
                   lo, hi, (const void *)e->img[1].src, e->nimg, bad, n);
        kh1_pipes_ot_chk_tex++;
    }
    ot_cols(e->img[0].src, col);
    if (kh1_gsmem_clut(lo, hi, s->texa.lo, s->texa.hi, got) != 256 || memcmp(col, got, sizeof col)) {
        if (kh1_pipes_ot_chk_pal < 16)
            printf("kh1-host: objtex check: TEX0 %08x %08x: the CLUT at %p is not the CLUT buffer's entries\n", lo, hi,
                   (const void *)e->img[0].src);
        kh1_pipes_ot_chk_pal++;
    }
}
static void ot_new(void) { tex_look = pal_look = 1; tl_why = TL_OBJTEX; }

/* the GS worker's side: the registers compared with the last kick's, a new state op when they moved; the texture
 * lookup (it reads GS memory) */
extern const KH1GsContext *kh1_gs_nr_view; /* (gsregs_nmap.h natrec: context 2 while its registers are owed) */
static void prim_state(u32 prim) {
    const KH1GsState *gs = kh1_gs_state();
    const KH1GsContext *c = prim >> 9 & 1 && kh1_gs_nr_view ? kh1_gs_nr_view : &gs->ctx[prim >> 9 & 1];
    KH1DrawRegs r;
    int ot = 0;
    recorder();
    /* 2026-11-14 (objtex): a texture waiting in its file is this draw's when the draw reads context 1's TEX0 as its
     * state left it; before any other draw the waiting uploads are done (the registers are read after that) */
    if (kh1_gsmem_ot) {
        if (prim >> 4 & 1 && !(prim >> 9 & 1) && c->tex0.lo == kh1_gsmem_ot->tex0_lo && c->tex0.hi == kh1_gsmem_ot->tex0_hi)
            ot = 1;
        else {
            u32 t0 = kh1_ndt_cur ? kh1_ndt_clock() : 0;
            kh1_gsmem_ot_sync();
            if (kh1_ndt_cur) {
                kh1_ndt[KH1_NDT_OT] += kh1_ndt_clock() - t0;
                kh1_ndt[KH1_NDT_OTN]++;
            }
        }
    }
    if (have_last && kh1_gs_gen == last_gen && prim == last_prim) goto same;
    last_gen = kh1_gs_gen;
    last_prim = prim;
    memset(&r, 0, sizeof r);
    r.prim = prim;
    r.frame_lo = c->frame.lo;
    r.frame_hi = c->frame.hi;
    r.zbuf_lo = c->zbuf.lo;
    r.zbuf_hi = c->zbuf.hi;
    r.test_lo = c->test.lo;
    r.alpha_lo = c->alpha.lo;
    r.alpha_hi = c->alpha.hi;
    r.tex0_lo = c->tex0.lo;
    r.tex0_hi = c->tex0.hi;
    r.tex1_lo = c->tex1.lo;
    r.tex1_hi = c->tex1.hi;
    r.clamp_lo = c->clamp.lo;
    r.clamp_hi = c->clamp.hi;
    r.fogcol = gs->fogcol.lo;
    r.texa_lo = gs->texa.lo;
    r.texa_hi = gs->texa.hi;
    /* session 127: the transfers break the batch from gsmem.c's hooks (kh1_cmd_upload, kh1_cmd_clut) */
    if (!have_last || memcmp(&r, &last_r, sizeof r) || c->scissor.lo != last_scissor[0] ||
        c->scissor.hi != last_scissor[1] || kh1_gs_ustretch_of() != last_ustr) {
        u32 w[STATE_QW * 4], k = sizeof r / 4, ts = kh1_ndt_cur ? kh1_ndt_clock() : 0;
        memcpy(w, &r, sizeof r);
        w[k] = c->scissor.lo;
        w[k + 1] = c->scissor.hi;
        w[k + 2] = c->xyoffset.lo;
        w[k + 3] = c->xyoffset.hi;
        for (k += 4; k < STATE_QW * 4; k++) w[k] = 0;
        last_ustr = kh1_gs_ustretch_of();
        w[sizeof r / 4 + 4] = (u32)last_ustr; /* (2026-11-11, wide screen: 0 without a full-screen u stretch) */
        nat_flush(); /* a joined native op first (2026-10-31) */
        if (gc_on) gc_state(w); /* 2026-11-16 (gsconv): with the worker's draw state and pass */
        else kh1_recq_put(r_state, 0, 0, w, STATE_QW);
        if (kh1_ndt_cur) {
            kh1_ndt[KH1_NDT_SPUT] += kh1_ndt_clock() - ts;
            kh1_ndt[KH1_NDT_SNEW]++;
        }
        last_r = r;
        last_scissor[0] = c->scissor.lo;
        last_scissor[1] = c->scissor.hi;
        have_last = 1;
        tex_look = pal_look = 1;
        tl_why = TL_STATE;
    }
same:
    if (tex_look && prim >> 4 & 1) { /* session 127: the binding may have moved: the texture cache's answer */
        u32 tw = tm_w(), t0 = tw || kh1_ndt_cur ? kh1_vu1_clock() : 0, k = cls_tex(c->tex0.lo, c->tex0.hi),
            d0 = kh1_pipes_tex_dec;
        tl_w = tw;
        if (ot && ot_bind(c->tex0.lo, c->tex0.hi)) { /* (not a lookup: counted and timed as a bind) */
            tex_look = 0;
            return;
        }
        if (ot) kh1_gsmem_ot_sync(); /* (no entry to be had: the GS way) */
        if (kh1_gsmem_ot_chk && !(prim >> 9 & 1) && c->tex0.lo == kh1_gsmem_ot_chk->tex0_lo &&
            c->tex0.hi == kh1_gsmem_ot_chk->tex0_hi)
            ot_check(c->tex0.lo, c->tex0.hi);
        if (!tw && !kh1_ndt_cur && kh1_vu1_clock && !(++lk_raw_seq & 7)) { /* (lkraw: two clock reads) */
            int map = nm_cur >= 0 && kh1_pipes_nmat;
            u32 *r = kh1_pipes_lk_raw[map ? 0 : 1], r0, d, a0 = kh1_pipes_tex_same, a1 = tex ? tex->hint_hits : 0,
                a2 = tex ? tex->stamp_hits : 0, a3 = tex ? tex->ver_hits : 0, a4 = tex ? tex->hash_hits : 0,
                a5 = tex ? tex->decodes : 0, fn = &kh1_gsq_cur_fn ? kh1_gsq_cur_fn : 0, j;
            lk_last_pk = 6;
            r0 = kh1_vu1_clock();
            tex_lookup(c->tex0.lo, c->tex0.hi);
            d = kh1_vu1_clock() - r0;
            r[1] += d;
            r[0]++;
            if (!map) {
                j = kh1_pipes_tex_same != a0 ? 0 : !tex ? 6 : tex->hint_hits != a1 ? 1 : tex->stamp_hits != a2 ? 2
                    : tex->ver_hits != a3 ? 3 : tex->hash_hits != a4 ? 4 : tex->decodes != a5 ? 5 : 6;
                kh1_pipes_lk_ans[j][0]++;
                kh1_pipes_lk_ans[j][1] += d;
                kh1_pipes_lk_pal[lk_last_pk][0]++;
                kh1_pipes_lk_pal[lk_last_pk][1] += d;
                for (j = 0; j < LK_OPS - 1 && kh1_pipes_lk_ops[j][0] && kh1_pipes_lk_ops[j][0] != fn; j++) ;
                if (!kh1_pipes_lk_ops[j][0]) kh1_pipes_lk_ops[j][0] = fn; /* (full: the last row takes the rest) */
                kh1_pipes_lk_ops[j][1]++;
                kh1_pipes_lk_ops[j][2] += d;
                if (lk_last_pk == 4) {
                    kh1_pipes_lk_ops[j][3]++;
                    kh1_pipes_lk_ops[j][4] += d;
                }
            }
        } else
        tex_lookup(c->tex0.lo, c->tex0.hi);
        tex_look = 0;
        kh1_pipes_tex_n++;
        kh1_pipes_tl_why[0][tl_why]++;
        if (kh1_pipes_hq_in) kh1_pipes_tl_why[kh1_pipes_hq_in][tl_why]++;
        if (kh1_ndt_cur) {
            kh1_ndt[KH1_NDT_TEX] += kh1_vu1_clock ? kh1_vu1_clock() - t0 : 0;
            kh1_ndt[KH1_NDT_TEXN]++;
        }
        kh1_pipes_cls_n[1][k]++;
        if (tw) {
            u32 dt = (kh1_vu1_clock() - t0) * tw;
            kh1_pipes_tex_us += dt;
            kh1_pipes_cls_us[1][k] += dt;
        }
        if (kh1_natmapt1 && t1_set && c == &gs->ctx[1] && c->tex0.lo == t1_lo && c->tex0.hi == t1_hi) { /* (natmap T1) */
            KH1PipesT1Tex *e = t1_tex(t1_lo, t1_hi);
            kh1_pipes_t1.tex_n++;
            kh1_pipes_t1.tex_dec += kh1_pipes_tex_dec != d0;
            if (tw) kh1_pipes_t1.tex_us += (kh1_vu1_clock() - t0) * tw;
            if (e) {
                e->lookups++;
                e->decodes += kh1_pipes_tex_dec != d0;
            }
        }
    }
}

/* issue 215 (pppprof, ppp_batch.h): while the GS worker's w_ppp runs (pp_in), the hooks below time their draw state
 * (prim_state, the texture lookup in it) and the rest (the conversion and the op's put) */
static int pp_in;
static u32 pp_us[2], pp_t0;
void kh1_pipes_pppprof(int in, u32 *out) {
    pp_in = in && kh1_vu1_clock;
    out[0] = pp_us[0];
    out[1] = pp_us[1];
    out[2] = kh1_pipes_tex_us;
    out[3] = kh1_pipes_clut_us;
    out[4] = kh1_pipes_gc_us;
}
static void pp_mark(int part) {
    u32 t = kh1_vu1_clock();
    if (part >= 0) pp_us[part] += t - pp_t0;
    pp_t0 = t;
}

/* then the primitive op */
void kh1_pipes_prim(u32 prim, const KH1GsVert *v, u32 n, u32 state) {
    u32 a[2], p1, tn = kh1_pipes_tex_n;
    int pp = pp_in, ref = pc_ref;
    (void)state;
    if (pp) pp_mark(-1);
    pc_fin = pc_ref = 0;
    prim_state(prim);
    if (pp) pp_mark(0);
    nat_flush(); /* a joined native op first (2026-10-31) */
    p1 = kh1_recq_pos();
    if (!(gc_on && gc_prim(prim, v, n))) { /* 2026-11-16 (gsconv): the GPU vertices made there */
        a[0] = prim;
        a[1] = n;
        kh1_recq_put(r_prim, a, 2, (const u32 *)v, n * (u32)(sizeof *v / 16));
    }
    if (pc_fin) { /* 0.0.227: the palette cycle kept, after its primitive (the ring's position past it) */
        pc_fin = 0;
        pc_ok = 1;
        pc_pos = kh1_recq_pos();
        pc_use = pal->use;
        pc_frame = pal->frame;
        kh1_gsmem_rep_key(pc_key);
    } else if (ref && pc_ok && p1 == pc_pos && kh1_pipes_tex_n == tn && pal->use == pc_use) {
        pc_pos = kh1_recq_pos(); /* (a left-out load's primitive, with no op or lookup before it: the cycle holds) */
    }
    if (pp) pp_mark(1);
}

/* session 151: or a strip's (gsregs.h's kh1_gs_strip_hook) */
void kh1_pipes_strip(u32 prim, const u32 *d, u32 n, u32 nq) {
    u32 a[2];
    int pp = pp_in;
    (void)nq;
    if (pp) pp_mark(-1);
    prim_state(prim);
    if (pp) pp_mark(0);
    nat_flush(); /* a joined native op first (2026-10-31) */
    if (gc_on && gc_strip(prim, d, n)) { /* 2026-11-16 (gsconv): the triangles' GPU vertices made here */
        if (pp) pp_mark(1);
        return;
    }
    a[0] = prim;
    a[1] = n;
    kh1_recq_put(r_strip, a, 2, d, KH1_GS_STRIP_MASK / 4 + n * (u32)(sizeof(KH1GsVert) / 16));
    if (pp) pp_mark(1);
}

/* issue 215 (config.txt pppgpu=, host KH1_HOST_PPPGPU; docs/ppp-native.md "Native draws"): the effects' primitives
 * (dmawalk.c w_ppp) as GPU vertex arrays, one recording op and one vertex context a run.  gsconv made each primitive's
 * GPU vertices on the worker and put them as an op of its own (joined in the ring with the one before), after a
 * prim_state that, between two primitives in the same state, does nothing.  While w_ppp runs (kh1_pipes_ppp_begin /
 * _end) the GS model's hooks are pg_prim_hook / pg_strip_hook: a primitive whose PRIM, n (a primitive op's), GS state
 * generation, texture need and object texture are the run's joins it with no prim_state, its chunk made by
 * gc_prim_chunk / gc_strip_chunk with the run's vertex context; anything else first puts the run (one r_prim_c or
 * r_strip_c op, the chunks as the joined ops would carry them) and opens the next with prim_state as before.  Every
 * other op this file puts goes after the run (nat_flush puts it first), so the recorder sees the same ops in the same
 * order: the effects' blending and draw order are the GS model's, nothing is sorted.  Primitives a chunk cannot hold
 * (more than 6 vertices, a strip past KH1_GS_STRIP_MAX) take the old hooks.  0 the old path (the off switch); 2 the
 * check mode: each primitive that joins a run is also run through prim_state (which must put nothing and look up
 * nothing) and its chunk made again with a vertex context of its own (which must be the same bytes); the counts are
 * the pppgpu line's */
int kh1_pipes_pppgpu = 1;
u32 kh1_pipes_pg_runs, kh1_pipes_pg_prims, kh1_pipes_pg_chk_n, kh1_pipes_pg_chk_state, kh1_pipes_pg_chk_bytes;
/* #325 (dmawalk.c w_grec, config gifrec=): the same run hooks while the GS worker decodes the GS path's blocks with no
 * IMAGE data (kh1_pipes_grec_begin / _end, below).  pg_gr: 0 the hooks are w_ppp's (pppgpu), 1 w_grec's, 2 w_grec's in
 * gifrec's check mode.  In w_grec's runs the chunks are gsconv's own (gc_prim_chunk, gc_strip_chunk: the bytes the
 * primitive ops carried), not PPP's makers (pppsprconv, pppconv); the runs and check counts are gifrec's */
static int pg_gr;
u32 kh1_pipes_gr_runs, kh1_pipes_gr_prims, kh1_pipes_gr_chk[3]; /* check mode: looked at, put or looked up, bytes */
/* 2026-11-27 (docs/gs-worker-ops.md "w_grec's runs across its ops"; config.txt grspan=, host KH1_HOST_GRSPAN; 1 the
 * default): w_grec's open run is not put at its op's end but kept (pg_held) until the next w_grec op's primitives
 * join it or anything is put to the recording queue (gsqueue.c kh1_recq_before: the run first, so the ops' order is
 * the same); a w_grec op was ~1 run (165,241 ops, 141,508 runs on the host's Wonderland route).  The joins' rules are
 * pg_joins' (the same GS state generation, PRIM and size, no lookup waiting, no objtex), and hrstate's join after a
 * state move (prim_state putting and looking up nothing) applies to w_grec's runs too.  0 the off switch (each op's
 * run put at its end, hrstate for the HUD loops only).  kh1_pipes_gr_why: a w_grec primitive's new run (no run open,
 * PRIM / n, generation, lookup, objtex, full); kh1_pipes_gr_span: [0] runs kept past an op, [1] of them joined by the
 * next op, [2] hrstate joins in w_grec, [3] hrstate's prim_state put */
int kh1_pipes_grspan = 1;
u32 kh1_pipes_gr_why[6], kh1_pipes_gr_span[4];
/* 2026-11-27 (config.txt grlook=, host KH1_HOST_GRLOOK; 1 the default): in w_grec's runs, hrstate's look also when a
 * lookup waits (a CLUT load, a transfer, a state op armed it), and its join also when prim_state looked up but put
 * nothing (the run still open after it: every put there puts the run first), the texture and palette bound being
 * the run's.  0: hrstate as 0.0.230 (no lookup).  kh1_pipes_gl_n: [0] such joins, [1] looks that put */
int kh1_pipes_grlook = 1;
u32 kh1_pipes_gl_n[2];
static int pg_held, pg_rungr; /* (a w_grec run kept past its op; the open run's pg_gr) */
extern void (*kh1_recq_before)(void);
#define PG_CHK (pg_gr ? pg_gr == 2 : kh1_pipes_pppgpu == 2)
#define PG_QW 4096
static u32 pg_buf[PG_QW * 4], pg_chk[GC_STRIP_QW * 4];
static int pg_strips; /* (pg_kind, the open run: above) */
static u32 pg_prim, pg_n, pg_gen, pg_qw, pg_cnt;
static KH1VertCtx pg_vc;
u32 kh1_pipes_hr_why[6]; /* 0.0.229: a HUD triangle's new run: no run open, PRIM / n, generation, lookup, objtex, full */
/* 0.0.230: the generation's moves by the register written (gsregs.c kh1_gs_gen_reg; 0x100 the stretch, 0x101 a reset),
 * the last one's values (register, old lo / hi, new lo / hi, the loop's kh1_pipes_hq_in), the no-run opens in a loop with
 * the loop before's A+D (kh1_pipes_hq_in 2), and the runs a HUD CLUT load's put closed */
u32 kh1_pipes_hr_reg[0x102], kh1_pipes_hr_smp[6], kh1_pipes_hr_norun2, kh1_pipes_hr_clut_close;
/* 0.0.230 (config hrstate=, host KH1_HOST_HRSTATE; 1 the default, 0 off): a HUD triangle whose run's GS state moved
 * (kh1_gs_gen) joins it when prim_state puts nothing and looks nothing up; [0] joined so, [1] prim_state put */
int kh1_pipes_hrstate = 1;
u32 kh1_pipes_hr_restate[2];
static void pg_flush(void) {
    u32 a[2], p0;
    if (pg_held) {
        pg_held = 0;
        kh1_recq_before = 0;
    }
    if (!pg_kind) return;
    a[0] = pg_prim;
    a[1] = pg_n;
    p0 = kh1_recq_pos();
    kh1_recq_put(pg_kind == 1 ? r_prim_c : r_strip_c, a, 2, pg_buf, pg_qw);
    /* 0.0.229 (hudrun): a palette cycle kept where this run starts holds past it (the run's ops are draws only, as
     * kh1_pipes_prim moves pc_pos past a primitive's): 0.0.228 put each HUD block's run at its end and so lost the
     * cycle kept by a quad's second triangle before the next quad's same load */
    if (pc_ok && pc_pos == p0) pc_pos = kh1_recq_pos();
    pg_kind = 0;
    if (pg_rungr) {
        kh1_pipes_gr_runs++;
        kh1_pipes_gr_prims += pg_cnt;
    } else {
        kh1_pipes_pg_runs++;
        kh1_pipes_pg_prims += pg_cnt;
    }
    pg_qw = pg_cnt = 0;
}
/* the run goes on: prim_state would do nothing (pipes' last state is this one, no lookup waits) and the chunk fits */
static int pg_joins(int kind, u32 prim, u32 n, u32 need) {
    return pg_kind == kind && pg_rungr == pg_gr && prim == pg_prim && (kind == 2 || n == pg_n) && kh1_gs_gen == pg_gen &&
           !(tex_look && prim >> 4 & 1) && !kh1_gsmem_ot && pg_qw + need <= PG_QW;
}
/* stated: prim_state ran already for this primitive (pg_prim_hook's hrstate; no pp_in), its put closed the run */
u32 kh1_pipes_pg_opens; /* (2026-12-01, dmawalk.c grecrep: runs opened) */
static void pg_open(int kind, u32 prim, u32 n, int stated) {
    int pp = pp_in;
    kh1_pipes_pg_opens++;
    pg_flush();
    if (!stated) {
        if (pp) pp_mark(-1);
        pc_fin = pc_ref = 0;
        prim_state(prim);
        if (pp) pp_mark(0);
    }
    nat_flush();
    if (pc_fin) { /* 0.0.228 (hudrun): the palette cycle kept as kh1_pipes_prim keeps it; the ring's position is the run's
                   * start (the run is put whole later, by the next op's nat_flush: the ring moves then and the cycle ends) */
        pc_fin = 0;
        pc_ok = 1;
        pc_pos = kh1_recq_pos();
        pc_use = pal->use;
        pc_frame = pal->frame;
        kh1_gsmem_rep_key(pc_key);
    }
    pg_kind = kind;
    pg_rungr = pg_gr;
    pg_prim = prim;
    pg_n = n;
    pg_gen = kh1_gs_gen;
    gc_ctx(&pg_vc, prim);
}
/* the check mode's look at a joining primitive: prim_state puts nothing and looks up nothing */
static void pg_check_state(u32 prim) {
    u32 pos = kh1_recq_pos(), tn = kh1_pipes_tex_n;
    prim_state(prim);
    if (pg_gr) {
        kh1_pipes_gr_chk[0]++;
        kh1_pipes_gr_chk[1] += kh1_recq_pos() != pos || kh1_pipes_tex_n != tn;
        return;
    }
    kh1_pipes_pg_chk_n++;
    if (kh1_recq_pos() != pos || kh1_pipes_tex_n != tn) kh1_pipes_pg_chk_state++;
}
static void pg_prim_hook(u32 prim, const KH1GsVert *v, u32 n, u32 state) {
    u32 nper = (prim & 7) == 6 ? 6 : n, need = 1 + nper * GC_GQ, nq, t0 = 0, timed;
    int pp = pp_in, stated, grl, look;
    if (!n || nper > 6) {
        pg_flush();
        kh1_pipes_prim(prim, v, n, state);
        return;
    }
    if (PG_CHK && pg_joins(1, prim, n, need)) pg_check_state(prim); /* (a put there closed the run) */
    stated = 0;
    grl = pg_gr && kh1_pipes_grspan && kh1_pipes_grlook;
    look = tex_look && prim >> 4 & 1;
    if (kh1_pipes_hrstate && (kh1_pipes_hq_in || (pg_gr && kh1_pipes_grspan)) && !pp && pg_kind == 1 && prim == pg_prim && n == pg_n &&
        (kh1_gs_gen != pg_gen || (grl && look)) && (grl || !look) && pg_rungr == pg_gr && !kh1_gsmem_ot &&
        pg_qw + need <= PG_QW) {
        /* 0.0.230 (hrstate): the GS state moved inside a HUD run: prim_state decides; nothing put (the registers it
         * reads are the run's) and nothing looked up, the triangle joins; else its put closed the run first */
        u32 pos = kh1_recq_pos(), tn = kh1_pipes_tex_n;
        pc_fin = pc_ref = 0;
        prim_state(prim);
        if (pg_kind == 1 && kh1_recq_pos() == pos && (grl || kh1_pipes_tex_n == tn) && pc_fin != 1) {
            if (pc_fin) { /* (#459: a held load's cycle kept from the open run's start, as pg_open keeps one) */
                pc_fin = 0;
                pc_ok = 1;
                pc_pos = pos;
                pc_use = pal->use;
                pc_frame = pal->frame;
                kh1_gsmem_rep_key(pc_key);
            }
            pg_gen = kh1_gs_gen;
            kh1_pipes_hr_restate[0]++;
            if (pg_gr) kh1_pipes_gr_span[2]++;
            if (kh1_pipes_tex_n != tn) kh1_pipes_gl_n[0]++;
        } else {
            stated = 1;
            kh1_pipes_hr_restate[1]++;
            if (pg_gr) kh1_pipes_gr_span[3]++;
            if (look && grl) kh1_pipes_gl_n[1]++;
        }
    }
    if (stated || !pg_joins(1, prim, n, need)) {
        if (pg_gr) /* (grspan's line: why a w_grec primitive opened a run) */
            kh1_pipes_gr_why[pg_kind != 1 ? 0 : prim != pg_prim || n != pg_n ? 1 : kh1_gs_gen != pg_gen ? 2 :
                             tex_look && prim >> 4 & 1 ? 3 : kh1_gsmem_ot ? 4 : 5]++;
        if (kh1_pipes_hq_in) { /* (0.0.229: why a HUD triangle opened a run: hudrun line) */
            u32 w = pg_kind != 1 ? 0 : prim != pg_prim || n != pg_n ? 1 : kh1_gs_gen != pg_gen ? 2 :
                    tex_look && prim >> 4 & 1 ? 3 : kh1_gsmem_ot ? 4 : 5;
            kh1_pipes_hr_why[w]++;
            if (w == 0 && kh1_pipes_hq_in == 2) kh1_pipes_hr_norun2++;
            if (w == 2) {
                kh1_pipes_hr_reg[kh1_gs_gen_reg < 0x102 ? kh1_gs_gen_reg : 0x101]++;
                kh1_pipes_hr_smp[0] = kh1_gs_gen_reg;
                kh1_pipes_hr_smp[1] = kh1_gs_gen_old[0];
                kh1_pipes_hr_smp[2] = kh1_gs_gen_old[1];
                kh1_pipes_hr_smp[3] = kh1_gs_gen_new[0];
                kh1_pipes_hr_smp[4] = kh1_gs_gen_new[1];
                kh1_pipes_hr_smp[5] = (u32)kh1_pipes_hq_in;
            }
        }
        pg_open(1, prim, n, stated);
    }
    pc_ref = 0; /* (0.0.228: a left-out load's triangle joined: the ring has not moved, the cycle holds) */
    if (pp) pp_mark(-1);
    timed = kh1_vu1_clock && !(++gc_seq & 7);
    if (timed) t0 = kh1_vu1_clock();
    if (kh1_pipes_pppsprconv && !pg_gr && (prim & 7) == 6 && n == 2) { /* issue 229 */
        nq = ps_chunk(&pg_vc, prim, v, pg_buf + pg_qw * 4);
        if (kh1_pipes_pppsprconv == 2) { /* (check mode: gc_prim_chunk's bytes, both timed on this sprite) */
            u32 p0 = kh1_pipes_gc_prims, s0 = kh1_pipes_gc_short, c0 = 0, c1 = 0, c2 = 0;
            if (kh1_vu1_clock) c0 = kh1_vu1_clock();
            nq = ps_chunk(&pg_vc, prim, v, pg_chk);
            if (kh1_vu1_clock) c1 = kh1_vu1_clock();
            kh1_pipes_ps_chk_bad += gc_prim_chunk(&pg_vc, prim, v, n, pg_chk) != nq ||
                                    memcmp(pg_chk, pg_buf + pg_qw * 4, nq * 16) != 0;
            if (kh1_vu1_clock) c2 = kh1_vu1_clock();
            kh1_pipes_ps_chk_us[0] += c1 - c0;
            kh1_pipes_ps_chk_us[1] += c2 - c1;
            kh1_pipes_ps_chk_n++;
            kh1_pipes_ps_n--;
            kh1_pipes_gc_prims = p0;
            kh1_pipes_gc_short = s0;
        }
    } else
        nq = gc_prim_chunk(&pg_vc, prim, v, n, pg_buf + pg_qw * 4);
    if (timed) kh1_pipes_gc_us += (kh1_vu1_clock() - t0) * 8;
    if (PG_CHK) { /* (check mode: the chunk again, with a context of its own) */
        KH1VertCtx vc;
        u32 p0 = kh1_pipes_gc_prims, s0 = kh1_pipes_gc_short;
        gc_ctx(&vc, prim);
        if (gc_prim_chunk(&vc, prim, v, n, pg_chk) != nq || memcmp(pg_chk, pg_buf + pg_qw * 4, nq * 16)) {
            if (pg_gr) kh1_pipes_gr_chk[2]++;
            else kh1_pipes_pg_chk_bytes++;
        }
        kh1_pipes_gc_prims = p0;
        kh1_pipes_gc_short = s0;
    }
    pg_qw += nq;
    pg_cnt++;
    if (pp) pp_mark(1);
}
static void pg_strip_hook(u32 prim, const u32 *d, u32 n, u32 nq) {
    u32 need = 1 + (n + 3) / 4 + (n > 2 ? n - 2 : 0) * 3 * GC_GQ, k, t0 = 0, timed;
    int pp = pp_in;
    if (n > KH1_GS_STRIP_MAX) {
        pg_flush();
        kh1_pipes_strip(prim, d, n, nq);
        return;
    }
    if (PG_CHK && pg_joins(2, prim, n, need)) pg_check_state(prim); /* (a put there closed the run) */
    if (!pg_joins(2, prim, n, need)) pg_open(2, prim, n, 0);
    if (pp) pp_mark(-1);
    timed = kh1_vu1_clock && !(++gc_seq & 7);
    if (timed) t0 = kh1_vu1_clock();
    if (kh1_pipes_pppconv == 2 && !pg_gr && kh1_vu1_clock) t0 = kh1_vu1_clock(), timed = 2;
    k = kh1_pipes_pppconv && !pg_gr ? pc_strip_chunk(&pg_vc, prim, d, n, pg_buf + pg_qw * 4)
                          : gc_strip_chunk(&pg_vc, prim, d, n, pg_buf + pg_qw * 4);
    if (timed == 1) kh1_pipes_gc_us += (kh1_vu1_clock() - t0) * 8;
    if (kh1_pipes_pppconv == 2 && !pg_gr) { /* (issue 244's check mode: gc_strip_chunk's bytes; both makers timed) */
        u32 s0 = kh1_pipes_gc_strips, t1 = kh1_pipes_gc_tris, t2 = 0, kk;
        kh1_pipes_pc_chk_n++;
        if (timed == 2) {
            t2 = kh1_vu1_clock();
            kh1_pipes_pc_chk_us[0] += t2 - t0;
        }
        kk = gc_strip_chunk(&pg_vc, prim, d, n, pg_chk);
        if (timed == 2) kh1_pipes_pc_chk_us[1] += kh1_vu1_clock() - t2;
        if (kk != k || memcmp(pg_chk, pg_buf + pg_qw * 4, k * 16)) kh1_pipes_pc_chk_bad++;
        kh1_pipes_gc_strips = s0;
        kh1_pipes_gc_tris = t1;
    }
    if (PG_CHK) {
        KH1VertCtx vc;
        u32 s0 = kh1_pipes_gc_strips, t1 = kh1_pipes_gc_tris;
        gc_ctx(&vc, prim);
        if (gc_strip_chunk(&vc, prim, d, n, pg_chk) != k || memcmp(pg_chk, pg_buf + pg_qw * 4, k * 16)) {
            if (pg_gr) kh1_pipes_gr_chk[2]++;
            else kh1_pipes_pg_chk_bytes++;
        }
        kh1_pipes_gc_strips = s0;
        kh1_pipes_gc_tris = t1;
    }
    pg_qw += k;
    pg_cnt++;
    if (pp) pp_mark(1);
}
/* issue 251 (config pppquad=, host KH1_HOST_PPPQUAD; docs/ppp-native.md "The quad packets in one pass"; 1 the
 * default): the PPP models' quad packets (vu0r_native.c func_001b3870's type 6 / 7: a PACKED tag of [ST, RGBAQ, XYZF2]
 * x 4, NLOOP 8, one 32-vertex TRISTRIP with XYZF3 at each quad's first two vertices) went through the GS model's
 * gs_strip, which wrote each vertex out with its draw bit, and then through pg_strip_hook's pc_strip_chunk, which read
 * them back, counted the draw bits, converted each vertex and copied the triangles out.  While pppgpu's run hooks are
 * this file's, gsregs.c's gs_strip hands such a strip (XYZF2, no full-screen stretch, its last vertex drawing) to
 * pq_hook instead: the run is opened as pg_strip_hook opens it (step 0), then one pass over the packed qwords (step 1,
 * pq_strip) makes each vertex's GS model words (gs_strip's), the draw record's extent, the draw bits and the GPU vertex
 * (pc_vert, the vertex three before's when its words repeat: pc_strip_chunk's), and puts each triangle (pc_tri and
 * prim_sig, the same bytes as gc_strip_chunk's chunk) as soon as its vertex draws; the GS model's counts after the
 * loop are gsregs.c's (gs_strip1).  0 the off switch (gs_strip and pg_strip_hook); 2 the check mode: each such strip
 * also goes through gs_strip's loop from the GS model's state before and through pc_strip_chunk (step 2), and the GS
 * model's state, the vertices and draw bits, and the chunk (step 3: against pc_strip_chunk's and gc_strip_chunk's) must
 * be the same; both ways are timed on the same strips.  Taken only with pppconv=1 (pppconv=0 / 2 keep their maker) */
int kh1_pipes_pppquad = 1;
u32 kh1_pipes_pq_strips, kh1_pipes_pq_verts, kh1_pipes_pq_reused, kh1_pipes_pq_tris, kh1_pipes_pq_chk_n,
    kh1_pipes_pq_chk_bad, kh1_pipes_pq_chk_us[2];
extern u32 (*kh1_gs_strip1_hook)(int step, u32 prim, const u32 *q, u32 n, u32 nq, u32 *d, s32 *s);
extern int kh1_gs_strip1_chk;
static u32 pq_at, pq_k, pq_kk; /* the last strip's chunk (pg_buf + pq_at * 4, pq_k qwords); the check's (pq_kk) */
/* q: n vertices' packed qwords (12 words each); d: gs_strip's buffer (the draw bits' words, then the vertices: the nq
 * queued ones there already); s: [0] the X shift, [1] [2] XYOFFSET's X / Y, [3]-[6] the draw record's extent x0, x1,
 * y0, y1 (in / out), [7] UV.  The triangles */
static u32 pq_strip(u32 prim, const u32 *q, u32 n, u32 nq, u32 *d, s32 *s) {
    u32 *m = d, *o = pg_buf + pg_qw * 4, *sig;
    KH1GsVert *v = (KH1GsVert *)(d + KH1_GS_STRIP_MASK);
    const u32 xs = (u32)s[0], uv = (u32)s[7], nn = nq + n;
    u32 j, t, nt = 0, sq, reused = 0, xlo = 0xFFFF, xhi = 0, ylo = 0xFFFF, yhi = 0;
    KH1GpuVert gv[KH1_GS_STRIP_MAX], *w;
    PcK k;
    pc_k(&pg_vc, &k);
    for (j = 0; j < KH1_GS_STRIP_MASK; j++) m[j] = 0;
    for (t = 0; t < nq; t++) pc_vert(&k, &v[t], &gv[t]); /* (nq <= 3: none repeats one three before) */
    for (t = nq; t < nn; t++, q += 12) { /* each vertex's words, draw bit and GPU vertex */
        KH1GsVert *a = &v[t];
        a->xy = ((q[8] + xs) & 0xFFFF) | q[9] << 16; /* (gs_strip's, no stretch) */
        a->z = q[10] >> 4 & 0xFFFFFF;
        a->f = q[11] >> 4 & 0xFF;
        a->uv = uv;
        a->rgba = (q[4] & 0xFF) | (q[5] & 0xFF) << 8 | (q[6] & 0xFF) << 16 | (q[7] & 0xFF) << 24;
        a->s = q[0];
        a->t = q[1];
        a->q = q[2];
        if (t >= 3 && pc_same(a, a - 3)) {
            gv[t] = gv[t - 3];
            reused++;
        } else {
            pc_vert(&k, a, &gv[t]);
        }
        /* XYZF2 with a full queue (from the third vertex on) draws; XYZF3 (ADC) only queues */
        if (t >= 2 && !(q[11] >> 15 & 1)) {
            m[t >> 5] |= 1u << (t & 31);
            nt++;
        }
    }
    for (t = nq; t < nn; t++) { /* the extent of XY itself (XYOFFSET taken off once, below), from the words just made */
        u32 xy = v[t].xy, x = xy & 0xFFFF, y = xy >> 16;
        if (x < xlo) xlo = x;
        if (x > xhi) xhi = x;
        if (y < ylo) ylo = y;
        if (y > yhi) yhi = y;
    }
    sq = (nt + 3) / 4;
    o[0] = nt;
    o[1] = o[2] = o[3] = 0;
    sig = o + 4;
    w = (KH1GpuVert *)(o + 4 + sq * 4);
    for (t = 2; t < nn; t++) { /* the triangles (pc_strip_chunk's) */
        if (!(m[t >> 5] >> (t & 31) & 1)) continue;
        pc_tri(&k, prim, &gv[t - 2], &gv[t - 1], &gv[t], w);
        *sig++ = prim_sig(prim, v + t - 2, 3);
        w += 3;
    }
    for (j = nt; j < sq * 4; j++) o[4 + j] = 0;
    { /* the draw record's extent: XYZ's 12.4 X / Y less XYOFFSET's (gs_strip's) */
        s32 x = (s32)xlo - s[1], X = (s32)xhi - s[1], y = (s32)ylo - s[2], Y = (s32)yhi - s[2];
        if (x < s[3]) s[3] = x;
        if (X > s[4]) s[4] = X;
        if (y < s[5]) s[5] = y;
        if (Y > s[6]) s[6] = Y;
    }
    pq_at = pg_qw;
    pq_k = 1 + sq + nt * 3 * GC_GQ;
    pg_qw += pq_k;
    pg_cnt++;
    kh1_pipes_gc_strips++;
    kh1_pipes_gc_tris += nt;
    kh1_pipes_pq_strips++;
    kh1_pipes_pq_verts += nn - reused;
    kh1_pipes_pq_reused += reused;
    kh1_pipes_pq_tris += nt;
    return nt;
}
/* docs/ppp-natively.md (pppnat, step 2): pq_strip for a native packet's vertices (platform/pppnat.h: two qwords a
 * vertex, [S, T, Q, RGBA] and the XYZF2 words), the same words, GPU vertices and triangles from the same bits */
/* natppp-2 (docs/ppp-natively.md "Step 3"): pc_vert for four vertices at once in GCC's vector types (NEON on the Vita,
 * SSE on the host), the same operations in the same order: X / Y's 12.4 less the pass's offset + 8 as a float, x 1/16
 * (exact, as / 16.0f), + the origin, x the scale; Z clamped, as a float, x the depth scale.  The rest as pc_vert.
 * pppnat=4: each vertex also made by pc_vert and compared (kh1_pipes_pn_conv_bad) */
typedef float pn_v4f __attribute__((vector_size(16)));
typedef s32 pn_v4i __attribute__((vector_size(16)));
typedef u32 pn_v4u __attribute__((vector_size(16)));
u32 kh1_pipes_pn_conv_n, kh1_pipes_pn_conv_bad;
extern int kh1_pppnat;
static void pn_conv(const PcK *k, const KH1GsVert *a, u32 n, KH1GpuVert *g) {
    u32 i, j;
    for (i = 0; i + 4 <= n; i += 4) {
        pn_v4i X, Y;
        pn_v4u Z;
        pn_v4f x, y, z;
        for (j = 0; j < 4; j++) {
            u32 xy = a[i + j].xy, zz = a[i + j].z;
            X[j] = (s32)(xy & 0xFFFF);
            Y[j] = (s32)(xy >> 16);
            Z[j] = zz > k->zmax ? k->zmax : zz;
        }
        x = (__builtin_convertvector(X - k->ofx + 8, pn_v4f) * 0.0625f + k->ox) * k->scale;
        y = (__builtin_convertvector(Y - k->ofy + 8, pn_v4f) * 0.0625f + k->oy) * k->scale;
        z = __builtin_convertvector(Z, pn_v4f) * k->zs;
        for (j = 0; j < 4; j++) {
            const KH1GsVert *v = &a[i + j];
            KH1GpuVert *o = &g[i + j];
            o->x = x[j];
            o->y = y[j];
            o->z = z[j];
            if (k->fst) {
                o->s = (f32)(v->uv & 0x3FFF) * k->su;
                o->t = (f32)(v->uv >> 16 & 0x3FFF) * k->sv;
                o->q = 1.0f;
            } else {
                memcpy(&o->s, &v->s, 4);
                memcpy(&o->t, &v->t, 4);
                memcpy(&o->q, &v->q, 4);
            }
            memcpy(o->rgba, &v->rgba, 4); /* (R the low byte: pc_vert's byte order on a little-endian CPU) */
            o->f = (u8)v->f;
            o->pad[0] = o->pad[1] = o->pad[2] = 0;
        }
    }
    for (; i < n; i++) pc_vert(k, &a[i], &g[i]);
}
u32 kh1_pipes_pn_strips;
static u32 pn_strip(u32 prim, const u32 *q, u32 n, u32 nq, u32 *d, s32 *s) {
    u32 *m = d, *o = pg_buf + pg_qw * 4, *sig;
    KH1GsVert *v = (KH1GsVert *)(d + KH1_GS_STRIP_MASK);
    const u32 xs = (u32)s[0], uv = (u32)s[7], nn = nq + n;
    u32 j, t, nt = 0, sq, reused = 0, xlo = 0xFFFF, xhi = 0, ylo = 0xFFFF, yhi = 0;
    KH1GpuVert gv[KH1_GS_STRIP_MAX], *w;
    PcK k;
    pc_k(&pg_vc, &k);
    for (j = 0; j < KH1_GS_STRIP_MASK; j++) m[j] = 0;
    for (t = nq; t < nn; t++, q += 8) { /* each vertex's words and draw bit */
        KH1GsVert *a = &v[t];
        a->xy = ((q[4] + xs) & 0xFFFF) | q[5] << 16; /* (gs_strip's, no stretch) */
        a->z = q[6] >> 4 & 0xFFFFFF;
        a->f = q[7] >> 4 & 0xFF;
        a->uv = uv;
        a->rgba = q[3];
        a->s = q[0];
        a->t = q[1];
        a->q = q[2];
        /* XYZF2 with a full queue (from the third vertex on) draws; XYZF3 (ADC) only queues */
        if (t >= 2 && !(q[7] >> 15 & 1)) {
            m[t >> 5] |= 1u << (t & 31);
            nt++;
        }
    }
    pn_conv(&k, v, nn, gv); /* (natppp-2: every vertex, the queued ones too, four at a time; a repeat converts the same) */
    if (kh1_pppnat == 4) { /* (the check mode: pc_vert's bytes) */
        KH1GpuVert g1;
        for (t = 0; t < nn; t++) {
            pc_vert(&k, &v[t], &g1);
            kh1_pipes_pn_conv_n++;
            kh1_pipes_pn_conv_bad += memcmp(&g1, &gv[t], sizeof g1) != 0;
        }
    }
    for (t = nq; t < nn; t++) { /* the extent of XY itself (XYOFFSET taken off once, below), from the words just made */
        u32 xy = v[t].xy, x = xy & 0xFFFF, y = xy >> 16;
        if (x < xlo) xlo = x;
        if (x > xhi) xhi = x;
        if (y < ylo) ylo = y;
        if (y > yhi) yhi = y;
    }
    sq = (nt + 3) / 4;
    o[0] = nt;
    o[1] = o[2] = o[3] = 0;
    sig = o + 4;
    w = (KH1GpuVert *)(o + 4 + sq * 4);
    for (t = 2; t < nn; t++) { /* the triangles (pc_strip_chunk's) */
        if (!(m[t >> 5] >> (t & 31) & 1)) continue;
        pc_tri(&k, prim, &gv[t - 2], &gv[t - 1], &gv[t], w);
        *sig++ = prim_sig(prim, v + t - 2, 3);
        w += 3;
    }
    for (j = nt; j < sq * 4; j++) o[4 + j] = 0;
    { /* the draw record's extent: XYZ's 12.4 X / Y less XYOFFSET's (gs_strip's) */
        s32 x = (s32)xlo - s[1], X = (s32)xhi - s[1], y = (s32)ylo - s[2], Y = (s32)yhi - s[2];
        if (x < s[3]) s[3] = x;
        if (X > s[4]) s[4] = X;
        if (y < s[5]) s[5] = y;
        if (Y > s[6]) s[6] = Y;
    }
    pq_at = pg_qw;
    pq_k = 1 + sq + nt * 3 * GC_GQ;
    pg_qw += pq_k;
    pg_cnt++;
    kh1_pipes_gc_strips++;
    kh1_pipes_gc_tris += nt;
    kh1_pipes_pq_strips++;
    kh1_pipes_pn_strips++;
    kh1_pipes_pq_verts += nn - reused;
    kh1_pipes_pq_reused += reused;
    kh1_pipes_pq_tris += nt;
    return nt;
}
/* gsregs.c's kh1_gs_strip1_hook while w_ppp runs: step 0 the run for a strip of n vertices in all (pg_strip_hook's);
 * 1 pq_strip; 2 (the check mode) pc_strip_chunk on gs_strip's buffer d of n vertices; 3 (the check mode) its chunk and
 * gc_strip_chunk's on d (nq vertices) compared with pq_strip's, n the GS model's own differences and s[0] / s[1] the
 * two ways' clock ticks: the check counted.  Steps 0 and 2 return 0, step 3 whether anything differed */
static u32 pq_hook(int step, u32 prim, const u32 *q, u32 n, u32 nq, u32 *d, s32 *s) {
    u32 r = 0, t0 = 0, timed;
    int pp = pp_in;
    switch (step) {
    case 0: {
        u32 need = 1 + (n + 3) / 4 + (n > 2 ? n - 2 : 0) * 3 * GC_GQ;
        if (kh1_pipes_pppgpu == 2 && pg_joins(2, prim, n, need)) pg_check_state(prim); /* (pg_strip_hook's) */
        if (!pg_joins(2, prim, n, need)) pg_open(2, prim, n, 0);
        return 0;
    }
    case 1:
        if (pp) pp_mark(-1);
        timed = kh1_vu1_clock && !kh1_gs_strip1_chk && !(++gc_seq & 7);
        if (timed) t0 = kh1_vu1_clock();
        r = pq_strip(prim, q, n, nq, d, s);
        if (timed) kh1_pipes_gc_us += (kh1_vu1_clock() - t0) * 8;
        if (pp) pp_mark(1);
        return r;
    case 4: /* (pppnat: pn_strip, step 1 for a native packet's vertices) */
        if (pp) pp_mark(-1);
        timed = kh1_vu1_clock && !(++gc_seq & 7);
        if (timed) t0 = kh1_vu1_clock();
        r = pn_strip(prim, q, n, nq, d, s);
        if (timed) kh1_pipes_gc_us += (kh1_vu1_clock() - t0) * 8;
        if (pp) pp_mark(1);
        return r;
    case 2: {
        u32 c[5];
        c[0] = kh1_pipes_gc_strips, c[1] = kh1_pipes_gc_tris, c[2] = kh1_pipes_pc_strips, c[3] = kh1_pipes_pc_verts;
        c[4] = kh1_pipes_pc_reused;
        pq_kk = pc_strip_chunk(&pg_vc, prim, d, n, pg_chk);
        kh1_pipes_gc_strips = c[0], kh1_pipes_gc_tris = c[1], kh1_pipes_pc_strips = c[2], kh1_pipes_pc_verts = c[3];
        kh1_pipes_pc_reused = c[4];
        return 0;
    }
    }
    { /* step 3 */
        u32 s0 = kh1_pipes_gc_strips, t1 = kh1_pipes_gc_tris;
        const u32 *o = pg_buf + pq_at * 4;
        r = n || pq_kk != pq_k || memcmp(pg_chk, o, pq_k * 16);
        if (!r && (gc_strip_chunk(&pg_vc, prim, d, nq, pg_chk) != pq_k || memcmp(pg_chk, o, pq_k * 16))) r = 1;
        kh1_pipes_gc_strips = s0;
        kh1_pipes_gc_tris = t1;
        kh1_pipes_pq_chk_n++;
        kh1_pipes_pq_chk_bad += r;
        if (kh1_vu1_clock) {
            kh1_pipes_pq_chk_us[0] += (u32)s[0];
            kh1_pipes_pq_chk_us[1] += (u32)s[1];
        }
    }
    return r;
}

/* w_ppp's start and end (dmawalk.c, through kh1_dma_pppgpu_begin / _end): 1 when the hooks are pg's for it, only when
 * they were this file's own with gsconv on (a profiling wrapper or a trace keeps the old ones) */
#ifndef __vita__
char *getenv(const char *);
int atoi(const char *);
int atexit(void (*)(void));
static void pc_report(void) {
    printf("kh1-host: pppconv=%d: %u strips of pppgpu's runs made here, %u vertices converted, %u given the "
            "vertex three before's; check mode: %u strips compared, %u not the same bytes (%u us here, %u us in "
            "gc_strip_chunk)\n", kh1_pipes_pppconv, kh1_pipes_pc_strips, kh1_pipes_pc_verts, kh1_pipes_pc_reused,
            kh1_pipes_pc_chk_n, kh1_pipes_pc_chk_bad, kh1_pipes_pc_chk_us[0], kh1_pipes_pc_chk_us[1]);
    printf("kh1-host: pppquad=%d: %u strips made in one pass, %u vertices converted, %u given the vertex three "
           "before's, %u triangles; check mode: %u strips compared, %u with differences (%u us in one pass, %u us in "
           "gs_strip and pc_strip_chunk)\n", kh1_pipes_pppquad, kh1_pipes_pq_strips, kh1_pipes_pq_verts,
           kh1_pipes_pq_reused, kh1_pipes_pq_tris, kh1_pipes_pq_chk_n, kh1_pipes_pq_chk_bad, kh1_pipes_pq_chk_us[0],
           kh1_pipes_pq_chk_us[1]);
    printf("kh1-host: pppnat conversion: %u native strips; check mode (pppnat=4): %u vertices compared with pc_vert, %u "
           "not the same bytes\n", kh1_pipes_pn_strips, kh1_pipes_pn_conv_n, kh1_pipes_pn_conv_bad);
    printf("kh1-host: pppsprconv=%d: %u sprites of pppgpu's runs made from two converted corners; check mode: %u "
           "compared, %u not the same bytes (%u us here, %u us in gc_prim_chunk)\n", kh1_pipes_pppsprconv, kh1_pipes_ps_n,
           kh1_pipes_ps_chk_n, kh1_pipes_ps_chk_bad, kh1_pipes_ps_chk_us[0], kh1_pipes_ps_chk_us[1]);
}
#endif
int kh1_pipes_ppp_begin(void) {
#ifndef __vita__
    static int env;
    if (!env) { /* issue 244: the host's KH1_HOST_PPPCONV (host/null/main.c sets the other switches) */
        const char *e = getenv("KH1_HOST_PPPCONV");
        env = 1;
        if (e) kh1_pipes_pppconv = atoi(e);
        e = getenv("KH1_HOST_PPPQUAD"); /* issue 251 */
        if (e) kh1_pipes_pppquad = atoi(e);
        e = getenv("KH1_HOST_PPPSPRCONV"); /* issue 229 */
        if (e) kh1_pipes_pppsprconv = atoi(e);
        atexit(pc_report);
    }
#endif
    if (pg_held) pg_flush(); /* (grspan: a w_grec run kept past its op ends before the effects' own) */
    if (!kh1_pipes_pppgpu || !rec || !gc_on || kh1_gs_prim_hook != kh1_pipes_prim ||
        (kh1_gs_strip_hook && kh1_gs_strip_hook != kh1_pipes_strip))
        return 0;
    pg_strips = kh1_gs_strip_hook != 0;
    kh1_gs_prim_hook = pg_prim_hook;
    if (pg_strips) kh1_gs_strip_hook = pg_strip_hook;
    if (pg_strips && kh1_pipes_pppquad && kh1_pipes_pppconv == 1) { /* issue 251 */
        kh1_gs_strip1_hook = pq_hook;
        kh1_gs_strip1_chk = kh1_pipes_pppquad == 2;
    }
    return 1;
}
void kh1_pipes_ppp_end(void) {
    pg_flush();
    kh1_gs_prim_hook = kh1_pipes_prim;
    if (pg_strips) kh1_gs_strip_hook = kh1_pipes_strip;
    kh1_gs_strip1_hook = 0;
    kh1_gs_strip1_chk = 0;
}
/* #325 (dmawalk.c w_grec; config gifrec=): w_grec's start and end, 1 when the hooks are the runs' for it.  The same
 * conditions as pppgpu's (a recorder, gsconv, the hooks this file's own), not pppgpu's switch; no quad pass (pppquad is
 * PPP's packets'); check: gifrec=2 */
int kh1_pipes_grec_begin(int check) {
    if (!rec || !gc_on || kh1_gs_prim_hook != kh1_pipes_prim || (kh1_gs_strip_hook && kh1_gs_strip_hook != kh1_pipes_strip))
        return 0;
    pg_strips = kh1_gs_strip_hook != 0;
    if (pg_held) { /* (grspan: the run kept past the op before goes on in this one) */
        pg_held = 0;
        kh1_recq_before = 0;
        kh1_pipes_gr_span[1]++;
    }
    pg_gr = check ? 2 : 1;
    kh1_gs_prim_hook = pg_prim_hook;
    if (pg_strips) kh1_gs_strip_hook = pg_strip_hook;
    return 1;
}
static void pg_release(void) { pg_flush(); } /* (kh1_recq_before: the kept run put before another op's put) */
void kh1_pipes_grec_end(void) {
    if (kh1_pipes_grspan && pg_kind && pg_rungr) { /* grspan: kept for the next w_grec op */
        pg_held = 1;
        kh1_recq_before = pg_release;
        kh1_pipes_gr_span[0]++;
    } else
        pg_flush();
    kh1_gs_prim_hook = kh1_pipes_prim;
    if (pg_strips) kh1_gs_strip_hook = kh1_pipes_strip;
    pg_gr = 0;
}

/* The native renderer (include/platform/natdraw.h, docs/native-renderer.md): a VU1 run's payload (host/port/vu1_draw.h)
 * reaches the GS worker in place of its kicks (host/null/dmawalk.c w_native).  For each record the worker applies the
 * GIF tag's PRE PRIM and counts the strip in the model (gsregs.c kh1_gs_native), then hands it here: the records of a
 * run drawn in one state go to the recorder as one op (the state op before it, as for a kick), whose side lists the
 * triangles, folds the matrices with the pass's mapping and records one draw command (cmdbuf.h kh1_cmd_native).
 * kh1_pipes_nat_cull is the cull mode a back-face-culled run gets (config.txt natcull= / KH1_HOST_NATCULL) */
u32 kh1_pipes_nat_cull = KH1_NAT_CULL_CCW;
u32 kh1_pipes_nat_draws, kh1_pipes_nat_tris; /* the recorder's native commands and triangles so far */
#define NAT_QW 4096
static u32 nat_op[NAT_QW][4];
static const u32 *nat_hdr, *nat_mats;
/* the open op's header (2 qwords) and matrices, kept: 2026-10-31, P0's runs with the same matrix and header join
 * one op (a map object's batches), so the op can stay open past its payload */
static u32 nat_hs[8], nat_ms[KH1_NAT_MATS * 16];
static u32 nat_rq, nat_nrec, nat_prim, nat_gen;
static u32 nat_moff; /* 2026-10-31: the open op's matrix index of the current run's first matrix (a joined P13 run's) */
static int nat_open;
static int nat_cvb; /* 2026-11-06: the GPU thread's open op is a cached P13 run's (r_nat_dir; nat_hook's note) */
static KH1GpuVert nat_v[KH1_NAT_VERTS];
static KH1GpuVertSk nat_vs[KH1_NAT_VERTS]; /* 2026-11-01: P13's skinned draws' (natdraw.h KH1_NAT_SKIN) */
static f32 nat_m[KH1_NAT_MATS * 16];

/* 2026-11-03 (the GPU thread ~86% busy in fights, its recording ~1.95 s a 2.17 s window, gpu parts ~0.6 s of it):
 * the native ops' time by part on kh1_vu1_clock, only in the recording ops gsqueue.c times (1 in 8, kh1_recq_timed),
 * x8.  Each mark gives the time since the op's last mark to its part: 0 the matrices' fold, 1 the triangles' listing
 * (kh1_nat_tris*), 2 the rest of the draw's recording (kh1_cmd_native*), 3 the records' assembly (r_nat_dir, r_nat_rec,
 * r_nat_end), 4 .. 6 cmdbuf.c's native() (kh1_cmd_mark): the join tests and joins, the batcher and a new command (its
 * vertices into the ring), the matrices into the ring */
volatile u32 kh1_pipes_nat_us[7];
volatile u32 kh1_pipes_rbn_us[7]; /* natrb-4 (docs/native-rb.md step 3): the same parts, natobj's ops only */
volatile u32 kh1_pipes_mfn_us[7]; /* 2026-12-03 (natra-3, docs/native-renderer-a.md): the same parts, the map form's ops */
static u32 nt_t, nt_op;
static int nt_rb, nt_mf;
static void nt_mark(int part) {
    u32 t;
    if (!kh1_recq_timed || !kh1_vu1_clock) return;
    t = kh1_vu1_clock();
    if (part >= 0 && nt_op == kh1_recq_timed) {
        kh1_pipes_nat_us[part] += (t - nt_t) * 8;
        if (nt_rb) kh1_pipes_rbn_us[part] += (t - nt_t) * 8;
        if (nt_mf) kh1_pipes_mfn_us[part] += (t - nt_t) * 8;
    }
    nt_op = kh1_recq_timed;
    nt_t = t;
}

/* 2026-11-04 (natinplace): an op's records as runs read where they are: r_nat_dir's in the pool, add (a joined P13
 * run's first matrix in the op, r_nat_rec's rule) put on their vertices' matrix indices as they are listed */
typedef struct {
    const u32 *p;
    u32 nrec, nq, add; /* nq: the records' qwords */
} NatSeg;

static void r_native_op_in(const u32 *a, const u32 *h, const u32 *mats, const NatSeg *sg, u32 nsg);
extern int kh1_cmd_in_gum; /* #197 (cmdbuf.c): the Gummi's cached runs counted apart */

/* #208 (config gumtex=1, host KH1_HOST_GUMTEX=1; profiling, off by default; docs/tt-room10-walks.md "F3b"): the
 * Gummi's native ops by their draw state, a frame at a time.  natvbjoin refuses a Gummi run for "another state" when
 * the op before it drew with another texture or palette, so this counts what the game's order asks for: the ops, the
 * state changes between one Gummi op and the next, the distinct states (and textures) a frame, and what an exact
 * reorder could save: the ops that may be drawn in any order (one GPU draw, no blend, depth tested and written, no
 * stencil, no frame read) in runs of such ops with no other draw and no new pass between them (a segment), whose state
 * changes would fall to the segment's distinct states less one.  kh1_pipes_gt[]:
 *   0 frames with a Gummi op, 1 Gummi ops, 2 their runs (stubs drawn), 3 state changes between Gummi ops, 4 of them
 *   with the same TEX0 (palette slot or the rest of the state), 5 changes with another draw or pass between, 6 the
 *   frames' distinct states summed, 7 the most in a frame, 8 the frames' distinct TEX0 summed, 9 the most in a frame,
 *   10 ops that may be reordered, 11 blended, 12 alpha-tested (they discard), 13 no Z write, 14 segments of two ops or
 *   more, 15 the changes inside those segments, 16 the same after the ideal order (distinct less one), 17 the most
 *   changes in a frame; 18-20 as 14-16 for the ops that would be reordered if their blend and alpha test were left out
 *   (one GPU draw, depth tested and written, no stencil or frame read): the bound on what a reorder could save were the
 *   ops' alpha known to be 1.0 (the Gummi's ops all blend and test alpha).  An untextured op's state leaves the texture
 *   and palette slots out (cmdbuf.c does not compare them for it) */
int kh1_pipes_gumtex;
u32 kh1_pipes_gt[25]; /* (22-24: as 14-16 for the ops ga_op finds exactly opaque, gumtex=2) */
#define GT_STATES 256
#define GT_FRAME 64
typedef struct {
    KH1DrawState d;
    s16 tslot, pslot;
    u32 h, ops, runs, frames, lastf, clamp;
} GtState;
static GtState *gt_st;
static u32 gt_nst, gt_full, gt_frame_n;
static s32 gt_last = -1;   /* the frame's last Gummi op's state, -1 none */
static u32 gt_end, gt_pass; /* rec->ncmd and rec->npass after it */
static u16 gt_fs[GT_FRAME], gt_nfs, gt_ft[GT_FRAME], gt_nft, gt_fch;
typedef struct { /* a segment of ops that may be reordered (0 strictly, 1 with the blend and alpha test left out) */
    u16 st[GT_FRAME], n, ops;
    u8 ok;
} GtSeg;
static GtSeg gt_sg[3]; /* (2: the ops ga_op finds exactly opaque, gumtex=2) */
static void gt_seg_end(u32 k) {
    GtSeg *g = &gt_sg[k];
    if (g->ok && g->ops >= 2) {
        kh1_pipes_gt[14 + k * 4]++;
        kh1_pipes_gt[16 + k * 4] += g->n - 1u;
    }
    g->n = g->ops = 0;
    g->ok = 0;
}
static void ga_frame(void); /* (#209, below) */
/* the frame's end (frame_begin) */
static void gt_frame(void) {
    if (gt_last >= 0 || gt_nfs) {
        gt_seg_end(0);
        gt_seg_end(1);
        gt_seg_end(2);
        ga_frame();
        kh1_pipes_gt[0]++;
        kh1_pipes_gt[6] += gt_nfs;
        kh1_pipes_gt[8] += gt_nft;
        if (gt_nfs > kh1_pipes_gt[7]) kh1_pipes_gt[7] = gt_nfs;
        if (gt_nft > kh1_pipes_gt[9]) kh1_pipes_gt[9] = gt_nft;
        if (gt_fch > kh1_pipes_gt[17]) kh1_pipes_gt[17] = gt_fch;
    }
    gt_frame_n++;
    gt_last = -1;
    gt_nfs = gt_nft = gt_fch = 0;
    gt_end = gt_pass = 0;
}
/* #209 (config gumtex=2, host KH1_HOST_GUMTEX=2; profiling, off by default; docs/tt-room10-walks.md "F3c"): whether
 * each Gummi op's blend is exactly "off".  The op blends Cs x As + Cd x (1 - As) (ALPHA 0x44) and tests alpha; where
 * every fragment it keeps has As = 128, the blend gives Cs, so the op could draw opaque, and in any order but for GEQUAL
 * depth ties.  As is the lit vertex's alpha, its colour block's A.w (shadergen.c: floor(clamp(A.w, 0, 255))) times, for
 * a TCC 1 MODULATE texture, the texel's palette alpha / 128.  An op passes when: every colour block it hands over
 * (mats[2 + b], natdraw.h natgummivb's order) has A.w in [128, 129); its texture's entries in use (the indices the
 * cached texels hold, texcache.h) have alpha 0 or 128; the alpha test keeps 128 and, when an entry of alpha 0 is in
 * use, discards 0; a texture with an alpha 0 entry is not filtered bilinear (a filtered edge mixes 0 and 128); and
 * nothing else makes As (TFX MODULATE or DECAL with TCC 1, or TCC 0; no TEXA; every record cached).  kh1_pipes_ga[]:
 *   0 ops checked, 1 that pass, 2 failing a colour block, 3 passing ops with a block's A.w not exactly 128.0 (only
 *   its floor is), 4 failing a palette alpha, 5 failing the alpha test, 6 failing the filter, 7 failing for another
 *   reason (8-bit blend form, TFX, TEXA, an uncached record, texels or palette not readable), 8 textured ops, 9 of them
 *   with an alpha 0 entry in use, 10 colour blocks checked, 11 failing, 12 frames counted, 13 the most failing ops in a
 *   frame, 14 frames where every op passed.  kh1_pipes_ga_hist[0][a]: failing blocks whose floor(A.w) is a (255: 255
 *   or more); [1][a]: ops using a palette entry of alpha a.  The slots are read on the GPU thread while the worker
 *   may refill one; a slot a draw of this frame uses is not refilled (palcache.h, texcache.h), so at most a stale
 *   frame's op is miscounted */
u32 kh1_pipes_ga[15], kh1_pipes_ga_hist[2][256];
static u32 ga_ffail, ga_fops;
typedef struct { /* a texture slot's indices in use, kept while the slot holds the same texels */
    const u32 *tex;
    u32 lo, hi, hash, n, used[8];
} GaTex;
static GaTex *ga_tx;
static void ga_frame(void) {
    if (!ga_fops) return;
    kh1_pipes_ga[12]++;
    if (!ga_ffail) kh1_pipes_ga[14]++;
    if (ga_ffail > kh1_pipes_ga[13]) kh1_pipes_ga[13] = ga_ffail;
    ga_ffail = ga_fops = 0;
}
static int ga_keeps(u32 a) {
    const KH1AtestState *t = &last_d.atest;
    u32 dk = last_d.pipe[0].shader.discard;
    return dk == KH1_DISCARD_NONE ? 1 : dk == KH1_DISCARD_FAIL ? kh1_atest(t->atst, a, t->aref) != 0
                                                                 : kh1_atest(t->atst, a, t->aref) == 0;
}
/* the op about to draw (r_native_op_in's mats, nmat, sg): 1 when its blend is exactly "off" */
static int ga_op(const u32 *mats, u32 nmat, const NatSeg *sg, u32 nsg) {
    const KH1ShaderKey *k = &last_d.pipe[0].shader;
    u32 b, i, s, cb = 0, inexact = 0, other = 0, tst = 0, flt = 0, pf = 0, has0 = 0, alph[8] = { 0 };
    kh1_pipes_ga[0]++;
    ga_fops++;
    for (b = 2; b < nmat; b++) { /* the colour blocks: row 3's w */
        f32 a;
        memcpy(&a, &mats[b * 16 + 15], 4);
        kh1_pipes_ga[10]++;
        if (a >= 128.0f && a < 129.0f) {
            if (a != 128.0f) inexact = 1;
            continue;
        }
        cb = 1;
        kh1_pipes_ga[11]++;
        kh1_pipes_ga_hist[0][!(a > 0.0f) ? 0 : a >= 255.0f ? 255 : (u32)a]++;
    }
    for (s = 0; s < nsg && !other; s++) {
        const u32 *q = sg[s].p;
        for (i = 0; i < sg[s].nrec; i++, q += KH1_NAT_REC_QW(q) * 4)
            if (!(q[3] & KH1_NAT_VB)) other = 1;
    }
    if (last_d.pipe[0].blend && last_d.blend.abcd != 0x44) other = 1;
    if (k->tex && k->tcc) {
        s16 ts = rec->tslot, ps = rec->pslot;
        const KH1TexSlot *t = tex && ts >= 0 && ts < KH1_TEXCACHE_SLOTS ? &tex->slot[ts] : 0;
        const KH1PalSlot *p = pal && ps >= 0 && ps < KH1_PALCACHE_SLOTS ? &pal->slot[ps] : 0;
        const u32 *tt = t ? t->tex : 0; /* (#517: read once, the worker may give them back meanwhile) */
        kh1_pipes_ga[8]++;
        if (k->texa || (k->tfx != KH1_TFX_MODULATE && k->tfx != KH1_TFX_DECAL) || !t || !tt || !t->n || !p || !p->n)
            other = 1;
        else {
            GaTex *g;
            if (!ga_tx && !(ga_tx = (GaTex *)calloc(KH1_TEXCACHE_SLOTS, sizeof *ga_tx))) return 0;
            g = &ga_tx[ts];
            if (g->tex != tt || g->lo != t->lo || g->hi != t->hi || g->hash != t->hash || g->n != t->n) {
                g->tex = tt;
                g->lo = t->lo;
                g->hi = t->hi;
                g->hash = t->hash;
                g->n = t->n;
                memset(g->used, 0, sizeof g->used);
                for (i = 0; i < t->n; i++) g->used[tt[i] >> 5 & 7] |= 1u << (tt[i] & 31);
            }
            for (i = 0; i < 256; i++)
                if (g->used[i >> 5] >> (i & 31) & 1) {
                    u32 a = i < p->n ? p->col[i] >> 24 : 256;
                    if (a == 256) other = 1;
                    else alph[a >> 5] |= 1u << (a & 31);
                }
            for (i = 0; i < 256; i++)
                if (alph[i >> 5] >> (i & 31) & 1) {
                    kh1_pipes_ga_hist[1][i]++;
                    if (i == 0) has0 = 1;
                    else if (i != 128) pf = 1;
                }
            if (has0) kh1_pipes_ga[9]++;
            if (has0 && last_d.sampler.linear) flt = 1;
        }
    }
    if (!ga_keeps(128) || (has0 && ga_keeps(0))) tst = 1;
    if (cb) kh1_pipes_ga[2]++;
    if (pf) kh1_pipes_ga[4]++;
    if (tst) kh1_pipes_ga[5]++;
    if (flt) kh1_pipes_ga[6]++;
    if (other) kh1_pipes_ga[7]++;
    if (cb || pf || tst || flt || other) {
        ga_ffail++;
        return 0;
    }
    kh1_pipes_ga[1]++;
    if (inexact) kh1_pipes_ga[3]++;
    return 1;
}
static void gt_add(u16 *set, u16 *n, u16 v) {
    u32 i;
    for (i = 0; i < *n && set[i] != v; i++) ;
    if (i == *n && *n < GT_FRAME) set[(*n)++] = v;
}
/* a Gummi op about to draw with last_d, rec's tslot / pslot and rec_r's CLAMP */
static void gt_op(const u32 *mats, u32 nmat, const NatSeg *sg, u32 nsg) {
    const KH1PipeKey *p = &last_d.pipe[0];
    const u8 *b = (const u8 *)&last_d;
    u32 h = 2166136261u, i, s, ok, ok2, ok3 = 0, between = 0, k, nk = kh1_pipes_gumtex & 2 ? 3 : 2;
    s16 ts = p->shader.tex ? rec->tslot : -1, ps = p->shader.tex ? rec->pslot : -1;
    if (!gt_st && !(gt_st = (GtState *)calloc(GT_STATES, sizeof *gt_st))) return;
    for (i = 0; i < sizeof last_d; i++) h = (h ^ b[i]) * 16777619u;
    h = (h ^ (u16)ts ^ (u32)(u16)ps << 16) * 16777619u;
    for (s = 0; s < gt_nst; s++)
        if (gt_st[s].h == h && gt_st[s].tslot == ts && gt_st[s].pslot == ps &&
            !memcmp(&gt_st[s].d, &last_d, sizeof last_d))
            break;
    if (s == gt_nst) {
        if (gt_nst == GT_STATES) {
            gt_full++;
            gt_last = -1;
            return;
        }
        gt_st[s].d = last_d;
        gt_st[s].tslot = ts;
        gt_st[s].pslot = ps;
        gt_st[s].h = h;
        gt_nst++;
    }
    gt_st[s].ops++;
    gt_st[s].clamp |= 1u << (rec_r.clamp_lo & 3) | 16u << (rec_r.clamp_lo >> 2 & 3);
    if (gt_st[s].lastf != gt_frame_n + 1) {
        gt_st[s].lastf = gt_frame_n + 1;
        gt_st[s].frames++;
    }
    kh1_pipes_gt[1]++;
    ok2 = last_d.n == 1 && p->ztest != KH1_ZTST_ALWAYS && p->zwrite && !p->stencil && !p->shader.fetch && !last_d.setup;
    ok = ok2 && !p->blend;
    if (nk == 3) ok3 = ga_op(mats, nmat, sg, nsg) && ok2;
    if (ok) kh1_pipes_gt[10]++;
    if (p->blend) kh1_pipes_gt[11]++;
    if (p->shader.discard) kh1_pipes_gt[12]++;
    if (!p->zwrite) kh1_pipes_gt[13]++;
    if (gt_last >= 0) {
        if (rec->npass != gt_pass || rec->ncmd < gt_end)
            between = 1;
        else
            for (i = gt_end; i < rec->ncmd && !between; i++) between = rec->cmd[i].kind == KH1_CMD_DRAW;
    }
    if (gt_last >= 0 && (u32)gt_last != s) {
        kh1_pipes_gt[3]++;
        gt_fch++;
        if (gt_st[gt_last].d.tex0_lo == last_d.tex0_lo && gt_st[gt_last].d.tex0_hi == last_d.tex0_hi)
            kh1_pipes_gt[4]++;
        if (between) kh1_pipes_gt[5]++;
        else {
            if (ok && gt_sg[0].ok) kh1_pipes_gt[15]++;
            if (ok2 && gt_sg[1].ok) kh1_pipes_gt[19]++;
            if (ok3 && gt_sg[2].ok) kh1_pipes_gt[23]++;
        }
    }
    for (k = 0; k < nk; k++) {
        GtSeg *g = &gt_sg[k];
        u32 o = k == 2 ? ok3 : k ? ok2 : ok;
        if (!o || between || !g->ok) gt_seg_end(k);
        if (o) {
            g->ok = 1;
            g->ops++;
            gt_add(g->st, &g->n, (u16)s);
        }
    }
    gt_add(gt_fs, &gt_nfs, (u16)s);
    for (i = 0; i < gt_nft; i++) {
        const GtState *t = &gt_st[gt_ft[i]];
        if (t->d.tex0_lo == last_d.tex0_lo && t->d.tex0_hi == last_d.tex0_hi) break;
    }
    if (i == gt_nft && gt_nft < GT_FRAME) gt_ft[gt_nft++] = (u16)s;
    gt_last = (s32)s;
}
/* after the op: its runs, and where the next op starts looking for another draw */
static void gt_op_end(u32 runs) {
    if (gt_last >= 0) gt_st[gt_last].runs += runs;
    kh1_pipes_gt[2] += runs;
    gt_end = rec->ncmd;
    gt_pass = rec->npass;
}
/* the states seen, most ops first (the host's end of run, KH1_HOST_GUMTEX=1; host/null/main.c has no line of its own:
 * an atexit hook, below) */
int printf(const char *, ...);
int atexit(void (*)(void));
static void gt_print(void) {
    u32 i, j, n = gt_nst < 48 ? gt_nst : 48;
    static u8 done[GT_STATES];
    printf("kh1-host: gumtex=1: %u frames with a Gummi op: %u ops (%u runs), %u state changes between them (%u with the "
           "same TEX0, %u with another draw or pass between); distinct states a frame %.1f (at most %u), TEX0s %.1f (at "
           "most %u); ops that may be reordered %u, blended %u, alpha-tested %u, no Z write %u; segments %u, changes in "
           "them %u, after the ideal order %u; with the blend and alpha test left out: segments %u, changes in them %u, after "
           "the ideal order %u; most changes in a frame %u; %u states in all%s\n",
           kh1_pipes_gt[0], kh1_pipes_gt[1], kh1_pipes_gt[2], kh1_pipes_gt[3], kh1_pipes_gt[4], kh1_pipes_gt[5],
           kh1_pipes_gt[0] ? (double)kh1_pipes_gt[6] / kh1_pipes_gt[0] : 0.0, kh1_pipes_gt[7],
           kh1_pipes_gt[0] ? (double)kh1_pipes_gt[8] / kh1_pipes_gt[0] : 0.0, kh1_pipes_gt[9], kh1_pipes_gt[10],
           kh1_pipes_gt[11], kh1_pipes_gt[12], kh1_pipes_gt[13], kh1_pipes_gt[14], kh1_pipes_gt[15], kh1_pipes_gt[16],
           kh1_pipes_gt[18], kh1_pipes_gt[19], kh1_pipes_gt[20], kh1_pipes_gt[17], gt_nst, gt_full ? " (table full)" : "");
    if (kh1_pipes_gumtex & 2) {
        printf("kh1-host: gumtex=2: %u frames counted, %u with every op exact; %u ops checked, %u exactly opaque (%u with a "
               "block's A.w not exactly 128.0), failing: colour block %u, palette alpha %u, alpha test %u, bilinear on an "
               "alpha 0 entry %u, other %u; textured %u (%u with an alpha 0 entry in use); colour blocks %u, %u failing; most "
               "failing ops in a frame %u; exact segments %u, changes in them %u, after the ideal order %u\n",
               kh1_pipes_ga[12], kh1_pipes_ga[14], kh1_pipes_ga[0], kh1_pipes_ga[1], kh1_pipes_ga[3], kh1_pipes_ga[2],
               kh1_pipes_ga[4], kh1_pipes_ga[5], kh1_pipes_ga[6], kh1_pipes_ga[7], kh1_pipes_ga[8], kh1_pipes_ga[9],
               kh1_pipes_ga[10], kh1_pipes_ga[11], kh1_pipes_ga[13], kh1_pipes_gt[22], kh1_pipes_gt[23], kh1_pipes_gt[24]);
        for (j = 0; j < 2; j++) {
            printf("kh1-host: gumtex=2 %s:", j ? "ops by palette alpha in use" : "failing colour blocks by floor(A.w)");
            for (i = 0; i < 256; i++)
                if (kh1_pipes_ga_hist[j][i]) printf(" %u:%u", i, kh1_pipes_ga_hist[j][i]);
            printf("\n");
        }
    }
    for (j = 0; j < n; j++) {
        const GtState *t;
        u32 best = GT_STATES, lo, hi;
        for (i = 0; i < gt_nst; i++)
            if (!done[i] && (best == GT_STATES || gt_st[i].ops > gt_st[best].ops)) best = i;
        if (best == GT_STATES) break;
        done[best] = 1;
        t = &gt_st[best];
        lo = t->d.tex0_lo;
        hi = t->d.tex0_hi;
        printf("kh1-host: gumtex state %u: %u ops, %u runs, %u frames; TBP %04x TBW %u PSM %02x %ux%u TCC %u TFX %u "
               "tslot %d pslot %d; CLAMP wms/wmt seen %02x; %s\n",
               best, t->ops, t->runs, t->frames, lo & 0x3FFF, lo >> 14 & 63, lo >> 20 & 63, 1u << (lo >> 26 & 15),
               1u << ((lo >> 30 | hi << 2) & 15), hi >> 2 & 1, hi >> 3 & 3, t->tslot, t->pslot, t->clamp,
               t->d.n ? kh1_pipekey_str(&t->d.pipe[0]) : "nothing");
    }
}
static void gt_on(void) {
    static int once;
    if (once) return;
    once = 1;
    if (getenv("KH1_HOST_GUMTEX")) {
        kh1_pipes_gumtex = (int)strtoul(getenv("KH1_HOST_GUMTEX"), 0, 0);
        if (kh1_pipes_gumtex) atexit(gt_print);
    }
}

/* 2026-11-09 (tt-perf, docs/native-plan.md "Traverse Town"): the native ops drawn on the GPU thread by program kind
 * (0 P0 / P4, the map; 1 renderer B's P10 / P11 / P15 / P18; 2 P13; 3 the rest), counted, and their time in the timed
 * recording ops (1 in 8, x8) */
u32 kh1_pipes_op_n[4], kh1_pipes_op_us[4];
u32 kh1_pipes_nat_fogv[2]; /* 2026-11-14 (natp23lift): P2 / P3's ops recorded: writing Z or not GEQUAL, overlays */
/* 2026-12-02 (docs/native-rb.md step 1, rbprof): natobj's ops among them (its lit forms, KH1_NAT_LITP_PROG /
 * KH1_NAT_LIT_PROG; still in the line's "other" too), counted, and their time in the timed ops (x8) */
u32 kh1_pipes_rbr_n, kh1_pipes_rbr_us;
/* 2026-12-03 (natra, docs/native-renderer-a.md): the map form's ops (KH1_NAT_MAP_PROG: P0 with its colour scale, P2 /
 * P3, natfar's P2 objects; still in the line's "other" too), counted, and their time in the timed ops (x8) */
u32 kh1_pipes_mfr_n, kh1_pipes_mfr_us;
extern int kh1_cmd_in_rb; /* (cmdbuf.c) */
static void r_native_op(const u32 *a, const u32 *h, const u32 *mats, const NatSeg *sg, u32 nsg) {
    u32 p = h[0] & 0xFF, k = p == 0 || p == 4 ? 0 : p == 10 || p == 11 || p == 15 || p == 18 ? 1 : p == 13 ? 2 : 3, t0, dt;
    int rb = p == KH1_NAT_LITP_PROG || p == KH1_NAT_LIT_PROG;
    Kh1ProfileFlow flow=kh1_profile_flow_begin(2);
    kh1_pipes_op_n[k]++;
    kh1_pipes_rbr_n += (u32)rb;
    kh1_pipes_mfr_n += p == KH1_NAT_MAP_PROG;
    kh1_cmd_in_rb = rb; /* (natrb-7: cmdbuf.c's counts of natobj's runs) */
    if (!kh1_recq_timed || !kh1_vu1_clock) {
        r_native_op_in(a, h, mats, sg, nsg);
        kh1_cmd_in_rb = 0;
        kh1_profile_flow_end(2,flow);
        return;
    }
    t0 = kh1_vu1_clock();
    nt_rb = rb;
    nt_mf = p == KH1_NAT_MAP_PROG;
    r_native_op_in(a, h, mats, sg, nsg);
    nt_rb = nt_mf = 0;
    kh1_cmd_in_rb = 0;
    dt = (kh1_vu1_clock() - t0) * 8;
    kh1_pipes_op_us[k] += dt;
    if (rb) kh1_pipes_rbr_us += dt;
    if (p == KH1_NAT_MAP_PROG) kh1_pipes_mfr_us += dt;
    kh1_profile_flow_end(2,flow);
}
/* one op: h its header (2 qwords, h[1] the records), mats its matrices, sg its records */
static void r_native_op_in(const u32 *a, const u32 *h, const u32 *mats, const NatSeg *sg, u32 nsg) {
    u32 nrec, nmat, n, lost, s, w3;
    kh1_nat_fold_ahead(mats, h[2]); /* (rbfold: the matrices' first lines on their way while the records are read) */
    nrec = h[1], nmat = h[2], w3 = nrec && nsg && h[6] != KH1_NAT_SHORT ? sg[0].p[3] : 0;
    nt_mark(3);
    if ((h[0] & 0xFF) == 0 || (h[0] & 0xFF) == KH1_NAT_MAP_PROG || (h[0] & 0xFF) == KH1_NAT_GUM_PROG) {
        /* 2026-10-31: P0 (natdraw.h): the culled triangles, then the double-sided ones; 0.0.45: P2 / P3's cached
         * batches (natdraw.h "P2 / P3 entries"), the map form's, with their fog and scroll rows after the matrix;
         * 2026-11-12: the Gummi's cached batches (natdraw.h natgummivb), lit vertices (form 3), their light rows and
         * colour blocks after the matrix */
        u32 pass, map = (h[0] & 0xFF) == KH1_NAT_MAP_PROG, gum = (h[0] & 0xFF) == KH1_NAT_GUM_PROG, gd0 = 0;
        /* 2026-11-14 (natdraw.h KH1_NAT_FLIFT, natp23lift): the near-plane fans of an overlay (ZTE, ZTST GEQUAL, no Z
         * write: vertex.h's zlift rule) are raised; a draw that writes Z leaves its depth as it is.  2026-11-15: by a
         * second matrix, the op's own with its depth nearer (kh1_nat_lift_mat), after the op's nmat: the fans' vertices
         * read it (lput: one was listed since the last draw, so that draw sends it too) */
        u32 liftok = (rec_r.test_lo >> 16 & 1) && (rec_r.test_lo >> 17 & 3) == KH1_ZTST_GEQUAL && (rec_r.zbuf_hi & 1)
                         ? KH1_NAT_LIFTOK : 0, lput = kh1_nat_lift_put;
        if (h[4] & KH1_NAT_FOGV) kh1_pipes_nat_fogv[liftok != 0]++;
        if (map || gum) kh1_nat_fold_map(&last_p, rec_r.zbuf_lo, (s32)a[0], mats, nmat, nat_m);
        else kh1_nat_fold(&last_p, rec_r.zbuf_lo, (s32)a[0], mats, nmat, nat_m);
        if (liftok && h[4] & KH1_NAT_FOGV && !map && !gum && nmat && nmat < KH1_NAT_MATS &&
            (kh1_nat_lift_top || kh1_nat_lift_k != 0.0f)) {
            kh1_nat_lift_mat(nat_m, nat_m + nmat * 16);
            liftok |= nmat << 16;
        } else
            liftok = 0;
#define NAT_LIFT_NMAT (nmat + (kh1_nat_lift_put != lput && !kh1_nat_lift_top))
        nt_mark(0);
        if (kh1_cmd_natjc && nsg <= 1024 && !gum) { /* 0.0.55 (cmdbuf.c natjc): an op of stubs drawn from its kept joined lists */
            static const u32 *jp[1024];
            static u32 jn[1024];
            u32 dr = 0, tr = 0;
            int ok;
            for (n = 0; n < nsg; n++) {
                jp[n] = sg[n].p;
                jn[n] = sg[n].nrec;
            }
            /* (natra-4: a map form payload's run id and last sequence number, header words 5 and 7: natmap.c / vu1.c) */
            kh1_cmd_jc_rid = map && nsg == 1 && jn[0] == nrec ? h[5] : 0;
            kh1_cmd_jc_rid_last = h[7];
            ok = kh1_cmd_native_jc(rec, &last_d, &last_p, jp, jn, nsg, nat_m, map ? nmat : 1, kh1_pipes_nat_cull | KH1_NAT_LIN,
                                   KH1_NAT_CULL_NONE | KH1_NAT_LIN, map ? 4 : 0, &dr, &tr);
            kh1_cmd_jc_rid = 0;
            if (ok) {
                nt_mark(2);
                kh1_pipes_nat_draws += dr;
                kh1_pipes_nat_tris += tr;
                return;
            }
        }
        kh1_cmd_in_gum = (int)gum;
        if (gum && kh1_pipes_gumtex) { /* (#208: the op's draw state) */
            gt_op(mats, nmat, sg, nsg);
            gd0 = kh1_pipes_nat_draws;
        }
        for (pass = 0; pass < 2; pass++) {
            u32 cull = (!pass ? kh1_pipes_nat_cull : KH1_NAT_CULL_NONE) | KH1_NAT_LIN, i, after = 0;
            /* 2026-11-06 (natdraw.h natvbmap): a cached batch's stub draws its list from GPU memory; the op's batches
             * share its matrix, so a stub joins the draw the one before it made or joined (cmdbuf.c vb_join's same) */
            for (n = s = 0; s < nsg; s++) {
                const u32 *q = sg[s].p;
                for (i = 0; i < sg[s].nrec; i++, q += KH1_NAT_REC_QW(q) * 4) {
                    u32 cnt, w6;
                    if (!(q[3] & KH1_NAT_VB)) {
                        if (!map) n += kh1_nat_tris0(q, 1, h[4] | liftok, !pass, nat_v + n, KH1_NAT_VERTS - n, &lost);
                        continue;
                    }
                    w6 = q[6];
                    cnt = pass ? KH1_NAT_VB0_ND(w6) : KH1_NAT_VB0_NC(w6);
                    if (n) { /* the uncached batches before it */
                        nt_mark(1);
                        kh1_cmd_native(rec, &last_d, &last_p, nat_v, n, nat_m, NAT_LIFT_NMAT, cull);
                        lput = kh1_nat_lift_put;
                        nt_mark(2);
                        kh1_pipes_nat_draws++;
                        kh1_pipes_nat_tris += n / 3;
                        n = 0;
                        after = 0;
                    }
                    if (!cnt) continue;
                    rec->in_same = (u8)(after && rec->ncmd == after);
                    /* (#197: a Gummi stub's home, gumhome's, from its count word) */
                    after = kh1_cmd_native_vbs(rec, &last_d, &last_p, (const KH1GpuVert *)(unsigned long)q[4],
                                               (const u16 *)(unsigned long)q[5] + (pass ? KH1_NAT_VB0_NC(w6) : 0), cnt,
                                               nat_m, map || gum ? nmat : 1, gum ? KH1_NAT_VB_HOME(w6) : 0, cull, q[7],
                                               map ? 4 : gum ? 3 : 0) ? rec->ncmd : 0;
                    rec->in_same = 0;
                    nt_mark(2);
                    kh1_pipes_nat_draws++;
                    kh1_pipes_nat_tris += cnt / 3;
                }
            }
            nt_mark(1);
            if (!n) continue;
            kh1_cmd_native(rec, &last_d, &last_p, nat_v, n, nat_m, NAT_LIFT_NMAT, cull);
            lput = kh1_nat_lift_put;
            nt_mark(2);
            kh1_pipes_nat_draws++;
            kh1_pipes_nat_tris += n / 3;
        }
        kh1_cmd_in_gum = 0;
        if (gum && kh1_pipes_gumtex) gt_op_end(kh1_pipes_nat_draws - gd0);
#undef NAT_LIFT_NMAT
    } else if (!h[6] && (h[0] & 0xFF) == 13 && nrec && w3 & KH1_NAT_SKIN) {
        /* 2026-11-01: P13's skinned records (natdraw.h KH1_NAT_SKIN): the bigger vertex, its own shaders */
        for (n = s = 0; s < nsg; s++)
            n += kh1_nat_tris_skin_at(sg[s].p, sg[s].nrec, nmat, sg[s].add, h[4], h[5], KH1_NAT_LIN, nat_vs + n,
                                      KH1_NAT_VERTS - n, &lost);
        nt_mark(1);
        kh1_nat_fold(&last_p, rec_r.zbuf_lo, (s32)a[0], mats, nmat, nat_m);
        nt_mark(0);
        kh1_cmd_native_skin(rec, &last_d, &last_p, nat_vs, n, nat_m, nmat,
                            (h[7] ? kh1_pipes_nat_cull : KH1_NAT_CULL_NONE) | KH1_NAT_LIN);
        nt_mark(2);
        kh1_pipes_nat_draws++;
        kh1_pipes_nat_tris += n / 3;
    } else if (!h[6] && nrec && w3 & KH1_NAT_VB) {
        /* 2026-11-02 (natdraw.h natvb): a cached run's stubs: each run of them in one entry with contiguous indices one
         * draw from natvb's GPU memory, in the records' order */
        u32 i, cull = h[7] ? kh1_pipes_nat_cull : KH1_NAT_CULL_NONE, stop = 0;
        const KH1GpuVert *xv = 0;
        const u16 *xi = 0;
        u32 ni = 0, seq = 0, home = 0, sk = 0; /* sk: 2026-11-07, the entry's vertex form (natdraw.h KH1_NAT_VB_SK) */
        if ((h[0] & 0xFF) == 11 || (h[0] & 0xFF) == 13 || (h[0] & 0xFF) == KH1_NAT_LIT_PROG ||
            (h[0] & 0xFF) == KH1_NAT_LITP_PROG)
            cull |= KH1_NAT_LIN; /* (2026-11-06: P13's cached runs too; 0.0.42: P12's lit ones) */
        if ((h[0] & 0xFF) == KH1_NAT_PPP_PROG) { /* 2026-11-17 (docs/native-b3870.md G3b): the shader's rows, lin */
            kh1_nat_fold_ppp(&last_p, rec_r.zbuf_lo, (s32)a[0], mats, nmat, nat_m);
            cull = KH1_NAT_CULL_NONE | KH1_NAT_LIN;
        } else if ((h[0] & 0xFF) == KH1_NAT_LIT_PROG) /* 0.0.42 (natdraw.h "P12's lit entries"): lights and colours as they are */
            kh1_nat_fold_lit(&last_p, rec_r.zbuf_lo, (s32)a[0], mats, nmat, nat_m);
        else if ((h[0] & 0xFF) == KH1_NAT_LITP_PROG) /* 2026-11-19 (natobjpack): every bone folded */
            kh1_nat_fold_litp(&last_p, rec_r.zbuf_lo, (s32)a[0], mats, nmat, nat_m);
        else
            kh1_nat_fold(&last_p, rec_r.zbuf_lo, (s32)a[0], mats, nmat, nat_m);
        nt_mark(0);
        for (s = 0; s < nsg && !stop; s++) {
            const u32 *q = sg[s].p;
            for (i = 0; i < sg[s].nrec; i++, q += 8) {
                const KH1GpuVert *v = (const KH1GpuVert *)(unsigned long)q[4];
                const u16 *x = (const u16 *)(unsigned long)q[5];
                if (kh1_nat_rbfold == 1 && i + 4 < sg[s].nrec) __builtin_prefetch(q + 32); /* (rbfold: a record a line) */
                if (!(q[3] & KH1_NAT_VB)) { /* (an op is all stubs or none: the one being joined is dropped) */
                    stop = 1;
                    break;
                }
                if (ni && (v != xv || x != xi + ni)) {
                    kh1_cmd_native_vbs(rec, &last_d, &last_p, xv, xi, ni, nat_m, nmat, home, cull, seq, sk);
                    nt_mark(2);
                    kh1_pipes_nat_draws++;
                    kh1_pipes_nat_tris += ni / 3;
                    ni = 0;
                }
                if (!ni) {
                    xv = v;
                    xi = x;
                    home = KH1_NAT_VB_HOME(q[6]); /* (one entry's records share it, and its form) */
                    sk = KH1_NAT_VB_SK(q[3]);
                }
                ni += KH1_NAT_VB_COUNT(q[6]);
                if ((s32)(q[7] - seq) > 0) seq = q[7];
            }
        }
        if (ni && !stop) {
            kh1_cmd_native_vbs(rec, &last_d, &last_p, xv, xi, ni, nat_m, nmat, home, cull, seq, sk);
            nt_mark(2);
            kh1_pipes_nat_draws++;
            kh1_pipes_nat_tris += ni / 3;
        }
    } else if (!h[6]) { /* not every vertex ADC */
        u32 lin = (h[0] & 0xFF) == 11 || (h[0] & 0xFF) == 13 ? KH1_NAT_LIN : 0, i;
        for (n = s = 0; s < nsg; s++)
            n += kh1_nat_tris_at(sg[s].p, sg[s].nrec, nmat, sg[s].add, h[4], h[5], nat_v + n, KH1_NAT_VERTS - n, &lost);
        /* 2026-10-31: P11 (and P13) with z not clamped, so the GPU clips where P11 dropped what crossed its near plane
         * (P13: what left its guard band) */
        if (lin) for (i = 0; i < n; i++) nat_v[i].pad[0] |= (u8)KH1_NAT_LIN;
        nt_mark(1);
        kh1_nat_fold(&last_p, rec_r.zbuf_lo, (s32)a[0], mats, nmat, nat_m);
        nt_mark(0);
        kh1_cmd_native(rec, &last_d, &last_p, nat_v, n, nat_m, nmat, (h[7] ? kh1_pipes_nat_cull : KH1_NAT_CULL_NONE) | lin);
        nt_mark(2);
        kh1_pipes_nat_draws++;
        kh1_pipes_nat_tris += n / 3;
    }
}

/* the recorder's side: argument the GS's X shift, data one or more payloads (ops put one after another join) */
static void r_native(const u32 *a, const u32 *d, u32 nqw) {
    while (nqw >= 2) {
        u32 nrec = d[1], nmat = d[2], rq = d[3], len = 2 + rq + nmat * 4;
        NatSeg sg;
        if (len > nqw || nmat > KH1_NAT_MATS) break;
        sg.p = d + 8;
        sg.nrec = nrec;
        sg.nq = rq;
        sg.add = 0;
        r_native_op(a, d, d + (2 + rq) * 4, &sg, 1);
        d += len * 4;
        nqw -= len;
    }
}

/* 2026-10-31 (the Vita's renderer=native log: w_native 160-520 ms per 2.4 s on the GS worker): the op is built on
 * the recorder's side.  The worker used to copy each record into nat_op and then nat_op into the queue, two passes
 * over every payload's bytes on a core whose time is the frame rate's limit; now it puts the op's start (header and
 * matrices), each record (joined into one queue op while unpublished) and its end, and the GPU thread assembles
 * nat_op as before, so r_native sees the same ops as before (the same draws).  nat_rq and nat_nrec still count on the
 * worker, so an op ends where it did */
static u32 nat_crq, nat_cnrec; /* the recorder's side: the op being assembled in nat_op, its matrices */
static u32 nat_cms[KH1_NAT_MATS * 16], nat_cmoff;
/* 2026-11-22 (natmapop, dmawalk.c w_nmap): the map chain's rows the worker handed on once (r_map_rows), their
 * generation, and the generation nat_cms holds (0: other matrices).  A payload put with its rows by reference
 * (r_nat_dir's reference word 3) reads its matrices there; one of the generation nat_cms holds joins without the compare */
static u32 gm_rows[KH1_NAT_MATS * 16], gm_gen, cms_gen;
static void r_map_rows(const u32 *a, const u32 *d, u32 nqw) {
    u32 nq = a[0];
    if (!nq || nq > KH1_NAT_MATS * 4) return;
    for (; nqw >= nq; nqw -= nq, d += nq * 4) memcpy(gm_rows, d, nq * 16); /* (joined: the last one's) */
    if (!++gm_gen) gm_gen = 1;
}
static void nat_rows(const u32 *rows, u32 nq) {
    u32 a = nq;
    recorder();
    kh1_recq_put(r_map_rows, &a, 1, rows, nq);
}
/* natrb-12 (docs/native-rb.md, config rbcms=, host KH1_HOST_RBCMS; 1 the default, 0 off, 2 the check): natobj's ops (the
 * lit forms, KH1_NAT_LIT_PROG / _LITP_PROG) read their matrices where the payload holds them in the pool, not from a copy
 * in nat_cms.  Such an op never stays open past its payload (r_nat_dir: only P0's, P13's and the Gummi's do) and the
 * payload's pool room is freed after the op is drawn, so the rows cannot move under it.  rbcms=2 still copies them and,
 * when the op is drawn, compares the pool's rows with the copy.  [0] ops read in place, [1] compared, [2] differing */
int kh1_pipes_rbcms = 1;
u32 kh1_pipes_rbcms_n[3];
static const u32 *cms_at; /* the open op's matrices in the pool (rbcms), else 0: nat_cms */
static void r_nat_open(const u32 *a, const u32 *d, u32 nqw) {
    (void)a;
    cms_at = 0;
    memcpy(nat_op[0], d, 32);
    memcpy(nat_cms, d + 8, d[2] * 64);
    cms_gen = 0;
    nat_crq = 2;
    nat_cnrec = 0;
    nat_cmoff = 0;
    (void)nqw;
}
/* a joined P13 run's matrices (argument their first index in the op), after the op's earlier ones */
static void r_nat_mats(const u32 *a, const u32 *d, u32 nqw) {
    if (a[0] + nqw / 4 > KH1_NAT_MATS) return;
    cms_at = 0; /* (never set for a P13 op; nat_cms holds its rows) */
    memcpy(nat_cms + a[0] * 16, d, nqw * 16);
    cms_gen = 0;
    nat_op[0][2] = a[0] + nqw / 4;
    nat_cmoff = a[0];
}
static void r_nat_rec(const u32 *a, const u32 *d, u32 nqw) {
    (void)a;
    while (nqw) {
        u32 nq = KH1_NAT_REC_QW(d);
        if (nq > nqw || nat_crq + nq > NAT_QW) break;
        memcpy(nat_op[nat_crq], d, nq * 16);
        if (nat_cmoff && !(d[3] & KH1_NAT_VB)) { /* a joined run's vertices: its matrices follow the op's earlier ones (nat_rec's rule); a
                          * skinned vertex's two indices (natdraw.h KH1_NAT_SKIN) both */
            u32 j, vq = d[3] & KH1_NAT_SKIN ? 3 : 2, add = vq == 3 ? nat_cmoff | nat_cmoff << 16 : nat_cmoff;
            for (j = 0; j < d[2]; j++) nat_op[nat_crq + 1 + j * vq][3] += add;
        }
        nat_crq += nq;
        nat_cnrec++;
        d += nq * 4;
        nqw -= nq;
    }
}
static void r_nat_end(const u32 *a, const u32 *d, u32 nqw) {
    u32 nmat = nat_op[0][2];
    (void)d;
    (void)nqw;
    if (!nat_cnrec || nat_crq + nmat * 4 > NAT_QW) return;
    nat_op[0][1] = nat_cnrec;
    nat_op[0][3] = nat_crq - 2;
    memcpy(nat_op[nat_crq], nat_cms, nmat * 64);
    r_native(a, nat_op[0], nat_crq + nmat * 4);
}

/* 2026-11-01 (native-plan.md stage 0: w_native 800 ms per 2.4 s on the Vita's GS worker, ~3x its instruction count's
 * share): a payload's records are contiguous, so the ones nat_rec takes are put to the recording queue as one op at
 * the payload's end (or before any other op of the native path), not one op each: one queue put (its atomic loads
 * and stores, barriers on ARM) a span instead of a record.  r_nat_rec takes any number of records already, so the
 * GPU thread's side is unchanged.  kh1_pipes_nat_span 0 (config.txt natspan=0) puts each record as before */
int kh1_pipes_nat_span = 1;
static const u32 *span_p;
static u32 span_nq;

/* 2026-11-01 (docs/native-plan.md "Native payloads by reference", dmawalk.c's natref): a payload in the pool
 * (gsqueue.h kh1_pool_*) stays where the game thread wrote it until the GPU thread frees it, so a span of its
 * records goes to the recording queue as a reference: a qword (the records' address, their qwords, a pool position to
 * free once they are read, 1 when there is one), which r_nat_ref reads in place.  The free rides on the payload's
 * last span (or, when it has none, the next span put; the worker's idle hook puts it on its own before the worker
 * sleeps, so a game thread waiting for room is never left waiting).  gsregs.h's kh1_gs_nat_pooled is set while a
 * pooled payload runs, kh1_gs_nat_free the position after it */
static int span_ref, nat_pend_on;
static u32 nat_pend;
static void r_nat_ref(const u32 *a, const u32 *d, u32 nqw) {
    for (; nqw; nqw--, d += 4) {
        if (d[1]) r_nat_rec(a, (const u32 *)(unsigned long)d[0], d[1]);
        if (d[3]) kh1_pool_free(d[2]);
    }
}
static void nat_ref_put(const u32 *p, u32 nq) {
    u32 r[4];
    r[0] = (u32)(unsigned long)p;
    r[1] = nq;
    r[2] = nat_pend;
    r[3] = (u32)nat_pend_on;
    nat_pend_on = 0;
    kh1_recq_put(r_nat_ref, 0, 0, r, 1);
}
/* the GS worker idle (gsqueue.c kh1_gsq_idle_hook): a free still held back goes on its own */
u32 kh1_pipes_idle_n[2]; /* natrb-5: the worker's idle calls, and the pool frees they put on the recording queue */
static void nat_idle(void) {
    kh1_pipes_idle_n[0]++;
    kh1_pipes_idle_n[1] += (u32)nat_pend_on;
    if (nat_pend_on) nat_ref_put(0, 0);
}
/* dmawalk.c, after a pooled payload's run (gsregs.h kh1_gs_nat_done): the pool up to free may be freed after the
 * records put so far */
static void nat_done(u32 free) {
    nat_pend = free;
    nat_pend_on = 1;
}

static void span_flush(void) {
    if (!span_nq) return;
    if (span_ref) nat_ref_put(span_p, span_nq);
    else kh1_recq_put(r_nat_rec, 0, 0, span_p, span_nq);
    span_nq = 0;
}

/* 2026-11-02 (docs/native-plan.md "Native payloads straight to the GPU thread", dmawalk.c's natdirect): a payload drawn
 * in one PRIM goes to the GPU thread whole, as one reference op, and the GPU thread does what nat_hook and nat_rec do
 * here for it: the joins with the open op (P0's same header and matrix, P13's same header with its matrices added),
 * an op opened at the first record that fits, ended where one would not fit, and at the payload's end unless it is
 * P0's or P13's (they can stay open).  The worker keeps only what decides a join without the payload's bytes: the PRIM
 * and the GS state's generation the open op was drawn in (dir_prim, dir_gen); when either changed it ends the op
 * first, so the GPU thread joins only when nat_rec would have.  The state op before an open goes as before
 * (prim_state).  nat_flush ends an op the GPU thread may hold (r_nat_dend) before any other recording op, as it ends
 * the worker's own.  The GPU thread frees the pool up to the payload's end once it has read it */
static int dir_open, nat_copen;
static u32 dir_prim, dir_gen;
/* 2026-11-04 (docs/native-plan.md "Records read in place"; config natinplace=0, host KH1_HOST_NATINPLACE=0 for the old
 * way): r_nat_dir copied each record into nat_op (r_nat_rec) and r_native then read it there, 270-450 ms a fight window
 * on the Vita's GPU thread.  Now the op keeps its records as runs where they are in the pool (nat_seg), with a joined
 * P13 run's matrix offset put on as they are listed (natdraw.h kh1_nat_tris_at), and the pool is freed up to a payload
 * only once the op reading it is drawn (dir_hold).  The op's header and matrices are still copied (2 qwords, the
 * matrices the joins compare and add to), and nat_crq still counts the qwords a copy would take, so every op ends
 * where it did: the same ops, the same draws.  A held free never keeps the game thread waiting for long: the open op
 * holds at most NAT_QW qwords of records, and the worker ends it (r_nat_dend) before any other recording op */
int kh1_pipes_nat_inplace = 1;
static NatSeg nat_seg[NAT_QW];
static u32 nat_nseg, dir_hold, dir_held;
/* the GPU thread's op (r_nat_end's), the pool freed up to its last payload */
static void r_nat_dir_end(const u32 *a) {
    u32 nmat = nat_op[0][2];
    if (!kh1_pipes_nat_inplace) {
        r_nat_end(a, 0, 0);
        return;
    }
    if (nat_cnrec && nat_crq + nmat * 4 <= NAT_QW) {
        nat_op[0][1] = nat_cnrec;
        nat_op[0][3] = nat_crq - 2;
        if (cms_at && kh1_pipes_rbcms == 2) {
            kh1_pipes_rbcms_n[1]++;
            if (memcmp(cms_at, nat_cms, nmat * 64)) kh1_pipes_rbcms_n[2]++;
        }
        r_native_op(a, nat_op[0], cms_at ? cms_at : nat_cms, nat_seg, nat_nseg);
    }
    cms_at = 0;
    nat_nseg = 0;
    if (dir_held) kh1_pool_free(dir_hold);
    dir_held = 0;
}
u32 kh1_pipes_nat_dir_ends; /* the GPU thread's ops ended by the worker (r_nat_dend), for the log */
static void r_nat_dend(const u32 *a, const u32 *d, u32 nqw) {
    nt_mark(-1);
    (void)d;
    (void)nqw;
    if (!nat_copen) return;
    nat_copen = 0;
    r_nat_dir_end(a);
}
static void dir_op_open(const u32 *h, const u32 *mats, u32 nmat) {
    u32 prog = h[0] & 0xFF;
    memcpy(nat_op[0], h, 32);
    cms_at = 0;
    if (kh1_pipes_rbcms && kh1_pipes_nat_inplace && (prog == KH1_NAT_LIT_PROG || prog == KH1_NAT_LITP_PROG) &&
        mats != gm_rows) {
        cms_at = mats; /* (natrb-12: read in place) */
        kh1_pipes_rbcms_n[0]++;
    }
    if (!cms_at || kh1_pipes_rbcms == 2) memcpy(nat_cms, mats, nmat * 64);
    cms_gen = mats == gm_rows ? gm_gen : 0;
    nat_crq = 2;
    nat_cnrec = 0;
    nat_cmoff = 0;
    nat_nseg = 0;
    nat_copen = 1;
}
/* r_nat_rec's count, the records (nq qwords) left where they are (joined to the run before when they follow it) */
static void dir_seg(const u32 *rec, u32 nrec, u32 nq, u32 add) {
    NatSeg *g = nat_nseg ? &nat_seg[nat_nseg - 1] : 0;
    if (!g || g->add != add || g->p + g->nq * 4 != rec) {
        g = &nat_seg[nat_nseg++];
        g->p = rec;
        g->nrec = g->nq = 0;
        g->add = add;
    }
    g->nrec += nrec;
    g->nq += nq;
    nat_crq += nq;
    nat_cnrec += nrec;
}
/* 2026-11-04 (docs/native-plan.md "Payloads taken whole"; config natwhole=0, host KH1_HOST_NATWHOLE=0 for the walk;
 * 2 on the host also walks and counts payloads whose header length differs from their records') */
int kh1_pipes_nat_whole = 1;
u32 kh1_pipes_nat_wholes, kh1_pipes_nat_wholebad; /* payloads taken whole, for the log; whole=2's misfits */
/* 2026-12-17 (natshort, 0.4.38; vu1.c map_short, docs/native-renderer-a.md "Rows once, payloads without their stubs"):
 * a map form payload handed over without its records (header word 6 KH1_NAT_SHORT) keeps its header's count and length,
 * so the op is opened and ended as before.  When it will be drawn from its run's kept list by the run's id (taken whole
 * into an op of its own, and cmdbuf.c kh1_cmd_jc_rid_ok), nothing reads its records; otherwise they are rebuilt from
 * natmap's room (natmap.c kh1_natmap_rid_recs: the stubs and sequence numbers the payload would have held) and the
 * payload goes on as one with them.  The check mode's payloads (KH1_NAT_SHORTCHK) carry their records, compared with
 * the rebuilt ones.  Counted (kh1_pipes_short_n): [0] taken by the id, [1] rebuilt, [2] compared, [3] differing, [4]
 * not rebuilt (dropped: never expected) */
int kh1_natmap_rid_recs(u32 rid, u32 n, u32 last, u32 (*out)[4]) __attribute__((weak));
u32 kh1_pipes_short_n[5];
static u32 sr_buf[4096][4];
static const u32 *sr_h; /* (the payload drawn by its run's id, its records unread: cmdbuf.c's plain way rebuilds them) */
static const u32 *sr_recs(void) {
    if (!sr_h || !kh1_natmap_rid_recs(sr_h[5], sr_h[1], sr_h[7], sr_buf)) return 0;
    kh1_pipes_short_n[1]++;
    return sr_buf[0];
}
static const u32 *sr_fix(const u32 *h, const u32 *rec, int whole) {
    u32 n = h[1];
    if (h[6] == KH1_NAT_SHORTCHK) {
        kh1_pipes_short_n[2]++;
        if (n > 2048 || !kh1_natmap_rid_recs || !kh1_natmap_rid_recs(h[5], n, h[7], sr_buf) || memcmp(sr_buf, rec, n * 32))
            kh1_pipes_short_n[3]++;
        return rec;
    }
    if (whole && n <= 2048 && kh1_natmap_rid_recs && kh1_natmap_rid_recs(h[5], n, h[7], 0) &&
        kh1_cmd_jc_rid_ok(h[5], n, h[7])) {
        kh1_pipes_short_n[0]++;
        kh1_cmd_jc_recs = sr_recs;
        sr_h = h;
        return rec;
    }
    if (n > 2048 || !kh1_natmap_rid_recs || !kh1_natmap_rid_recs(h[5], n, h[7], sr_buf)) {
        kh1_pipes_short_n[4]++;
        return 0;
    }
    kh1_pipes_short_n[1]++;
    return sr_buf[0];
}
static void r_nat_dir(const u32 *a, const u32 *d, u32 nqw) {
    nt_mark(-1);
    for (; nqw; nqw--, d += 4) {
        const u32 *h = (const u32 *)(unsigned long)d[0], *rec = h + 8, *mats;
        u32 prog = h[0] & 0xFF, nrec = h[1], nmat = h[2], r;
        int vb, unread = 0;
        if ((h[6] == KH1_NAT_SHORT || h[6] == KH1_NAT_SHORTCHK) && prog == KH1_NAT_MAP_PROG && nrec) { /* (natshort) */
            /* (a map form payload opens an op of its own: none stays open across one, and an open P0 one ends below) */
            int whole = kh1_pipes_nat_whole && kh1_pipes_nat_inplace && nmat <= KH1_NAT_MATS && 2 + h[3] + nmat * 4 <= NAT_QW;
            rec = sr_fix(h, rec, whole);
            if (!rec) {
                kh1_pool_free(d[2]);
                nt_mark(3);
                continue;
            }
            unread = h[6] == KH1_NAT_SHORT && rec == h + 8;
        }
        vb = nrec && (unread || (rec[3] & KH1_NAT_VB));
        mats = d[3] & 1 ? gm_rows : h + (2 + h[3]) * 4; /* (natmapop: the chain's rows, r_map_rows) */
        /* nat_hook's what 0: the joins */
        if (nat_copen && (prog == 0 || prog == KH1_NAT_MAP_PROG || prog == KH1_NAT_GUM_PROG) && (nat_op[0][0] & 0xFF) == prog &&
            nmat == nat_op[0][2] && !memcmp(h + 4, nat_op[0] + 4, 16) &&
            ((mats == gm_rows && cms_gen == gm_gen) || !memcmp(mats, nat_cms, nmat * 64))) { /* (0.0.45: P2 / P3's cached ones) */
        } else if (nat_copen && prog == 13 && h[0] == nat_op[0][0] && !memcmp(h + 4, nat_op[0] + 4, 16) &&
                   nat_op[0][2] + nmat <= KH1_NAT_MATS && !vb && !nat_cvb) {
            memcpy(nat_cms + nat_op[0][2] * 16, mats, nmat * 64);
            cms_gen = 0;
            nat_cmoff = nat_op[0][2];
            nat_op[0][2] += nmat;
        } else if (nat_copen) {
            nat_copen = 0;
            r_nat_dir_end(a);
        }
        if (!nat_copen) nat_cvb = vb; /* (the op this payload opens) */
        /* 2026-11-04 (natwhole): a payload whose records all fit in the op is one run, its length (h[3], the
         * records' qwords) from its header: the loop below reads each record's first qword for its length, a cache
         * miss each on the GPU thread (~185 ms a fight window; the Vita's assembly 275 -> ~130 ms, though ~80 of it
         * reappears in the next reader).  Its ends are the loop's (no record would end or open the op), and a cached
         * record's add is never read (kh1_nat_tris_at and _skin_at skip those) */
        r = 0;
        if (kh1_pipes_nat_whole && kh1_pipes_nat_inplace && nrec && nmat <= KH1_NAT_MATS &&
            (nat_copen ? nat_crq + h[3] + nat_op[0][2] * 4 : 2 + h[3] + nmat * 4) <= NAT_QW) {
            if (!nat_copen) dir_op_open(h, mats, nmat);
            dir_seg(rec, nrec, h[3], nat_cmoff);
            if (kh1_pipes_nat_whole == 2 && !unread) { /* (host check: the walk's length against the header's) */
                u32 q = 0;
                for (r = 0; r < nrec; r++) q += KH1_NAT_REC_QW(rec + q * 4);
                if (q != h[3]) kh1_pipes_nat_wholebad++;
            }
            r = nrec;
            kh1_pipes_nat_wholes++;
        }
        /* nat_rec, a record at a time */
        for (; r < nrec; r++) {
            u32 nq = KH1_NAT_REC_QW(rec);
            if (nat_copen && nat_crq + nq + nat_op[0][2] * 4 > NAT_QW) {
                nat_copen = 0;
                r_nat_dir_end(a);
            }
            if (!nat_copen) {
                if (2 + nq + nmat * 4 > NAT_QW || nmat > KH1_NAT_MATS) { /* cannot fit */
                    rec += nq * 4;
                    continue;
                }
                dir_op_open(h, mats, nmat);
            }
            if (!kh1_pipes_nat_inplace) r_nat_rec(a, rec, nq);
            else dir_seg(rec, 1, nq, rec[3] & KH1_NAT_VB ? 0 : nat_cmoff);
            rec += nq * 4;
        }
        /* nat_hook's what 2: only P0's and P13's ops stay open */
        if (nat_copen && prog != 0 && prog != 13 && prog != KH1_NAT_GUM_PROG) {
            nat_copen = 0;
            r_nat_dir_end(a);
        }
        sr_h = 0; /* (natshort: its op was drawn just above) */
        if (kh1_pipes_nat_inplace && nat_copen) { /* the open op reads it: freed once it is drawn */
            dir_hold = d[2];
            dir_held = 1;
        } else {
            kh1_pool_free(d[2]);
        }
        nt_mark(3);
    }
}
/* the worker's side (gsregs.h kh1_gs_nat_direct, dmawalk.c w_native_dir) */
static int nat_direct(u32 prim, u32 prog, const u32 *p, u32 nqw, u32 free) {
    u32 a, r[4], t0 = kh1_ndt_cur ? kh1_ndt_clock() : 0, t1;
    recorder();
    if (nat_open || !dir_open || prim != dir_prim || kh1_gs_gen != dir_gen) {
        nat_flush();
        if (kh1_ndt_cur) kh1_ndt[KH1_NDT_FLUSHN]++;
    }
    if (kh1_ndt_cur) {
        t1 = kh1_ndt_clock();
        kh1_ndt[KH1_NDT_FLUSH] += t1 - t0;
        t0 = t1;
    }
    nat_pend_on = 0; /* a free held back is before this one, which the GPU thread does after it */
    /* 2026-11-02: prim_state only when it has something to do (its own first test, and a texture lookup pending): most
     * payloads come in the state of the one before */
    if (!have_last || kh1_gs_gen != last_gen || prim != last_prim || (tex_look && prim >> 4 & 1)) prim_state(prim);
    if (kh1_ndt_cur) {
        t1 = kh1_ndt_clock();
        kh1_ndt[KH1_NDT_STATE] += t1 - t0;
        t0 = t1;
    }
    a = (u32)kh1_gs_xshift_of();
    r[0] = (u32)(unsigned long)p;
    r[1] = nqw;
    r[2] = free;
    r[3] = kh1_gs_nat_rowsref != 0; /* (natmapop: its matrices are the chain's rows, r_map_rows) */
    kh1_recq_put(r_nat_dir, &a, 1, r, 1);
    if (kh1_ndt_cur) kh1_ndt[KH1_NDT_PUT] += kh1_ndt_clock() - t0;
    dir_open = prog == 0 || prog == 13 || prog == KH1_NAT_GUM_PROG; /* (2026-11-12: natgummivb's ops join as P0's) */
    dir_prim = prim;
    dir_gen = kh1_gs_gen;
    return 1;
}

/* 2026-11-09 (natbjoin; docs/native-plan.md "Renderer B's chains joined on the GPU thread"; config.txt natbjoin=, host
 * KH1_HOST_NATBJOIN).  natone (host/port/vu1.c kh1_vu1_bdraw) hands a kept renderer B mesh chain over as one GS queue op,
 * but the GPU thread still took its packets one op each (r_nat_dir): per packet a fold, a draw's state copy, vb_join's
 * batch key and tests, and its 16-bit indices read from natvb's memory (uncached on the Vita) and written as 32-bit ones
 * into the ring, ~13,000 packets and ~430 ms a 2 s window in Traverse Town.  Now the worker hands such a chain on as one
 * recording op (dmawalk.c w_bdraw, nat_chain below), and the GPU thread keeps, by the chain's slot in natone's table, its
 * packets' stubs joined ahead of time: the 32-bit indices of every packet's runs counted from the first entry's vertices
 * (natvbrel=1's rule), in CPU memory, split where vb_join would not join (another vertex form, a home before the last
 * packet's matrices' end, an entry before the first or too far after it).  A hit folds each packet's matrices into the
 * chain's u_m at the packet's home and draws each part with one kh1_cmd_native_bj: one batch key, one state copy, one
 * memcpy of the indices into the ring.  The same triangles in the same order with the same matrices, so the same picture.
 *
 * The entry is the chain's while natone's id for it is the same (a new id each time a chain is kept) and every packet's
 * first stub (its entry's vertices, indices, home and count), records and matrices are as when it was made: natvb never
 * changes an entry's words while it is live, and one learned again at the same place from the same words is the same.
 * 0: the old path (the worker puts each packet on its own); 2: check mode, each chain the entry would draw expanded both
 * ways (every index's vertex address, every packet's folded matrices where the draw would read them, the cull mode) and
 * compared, then drawn the old way */
int kh1_pipes_natbjoin = 1;
/* the log's counts: chains drawn joined, their packets and draws; entries made, made again (a packet changed); chains
 * not joined: a packet that is not all stubs of one entry, no room in the arena, no room in the ring, natvbrel=0 or
 * too many packets; arena resets; check mode: chains compared, that differed */
u32 kh1_pipes_bj_chains, kh1_pipes_bj_packets, kh1_pipes_bj_draws, kh1_pipes_bj_made, kh1_pipes_bj_remade,
    kh1_pipes_bj_no[4], kh1_pipes_bj_resets, kh1_pipes_bj_checked, kh1_pipes_bj_bad;
#define BJ_SLOTS 1024u /* (vu1.h KH1_VU1_BD_SLOTS) */
#define BJ_PK 64u      /* (vu1.c BD_MAX) */
#define BJ_WORDS (1u << 20) /* the arena: 4 MiB of entries (their packets, parts and indices) */
#define BJ_SPAN (65536u - 1024u) /* (cmdbuf.c VB_JOIN_SPAN) */
#define BJ_MAX_I (1u << 20)      /* (cmdbuf.c VB_JOIN_MAX_I) */
typedef struct {
    u32 xv, xi, cw, hw; /* the first stub's vertices, indices and count | home, and the header's words (bj_hw) */
    u32 cnt, part;      /* its indices; its part (~0u: none, no indices) */
} BjPk;
typedef struct {
    u32 xv, i0, ni;     /* the part's first entry's vertices, its indices in the entry's */
    u32 lo, hi, sk;     /* the matrices it reads: u_m[lo .. hi - 1]; the vertex form */
} BjPart;
typedef struct {
    u32 id, epoch, n, nparts, bad, cull, ni;
    u32 pk, pt, ix; /* the entry's packets, parts and indices: word offsets in the arena */
    u32 jok, jent, jgen, joff; /* 0.0.68 (natbjk): its indices kept in natjc's GPU memory (cmdbuf.c kh1_cmd_jc_put) */
} BjSlot;
static BjSlot bj_tab[BJ_SLOTS];
static u32 *bj_arena, bj_head, bj_epoch = 1;
static f32 bj_m[KH1_NAT_MATS * 16], bj_m2[KH1_NAT_MATS * 16];
static u32 bj_hw(const u32 *h) {
    return (h[1] & 0xFFFF) | (h[2] & 0x3F) << 16 | (h[0] & 0x1F) << 22 | (h[7] & 1) << 27 | (h[6] & 1) << 28 |
           (u32)(h[3] == h[1] * 2) << 29 | (u32)(h[2] <= KH1_NAT_MATS) << 30 | (u32)(h[1] <= 0xFFFF) << 31;
}
static BjPk *bj_pk(const BjSlot *t) { return (BjPk *)(void *)(bj_arena + t->pk); }
static BjPart *bj_parts(const BjSlot *t) { return (BjPart *)(void *)(bj_arena + t->pt); }
static u32 *bj_ix(const BjSlot *t) { return bj_arena + t->ix; }
static u32 bj_vs(u32 sk) {
    return sk == 2 ? (u32)sizeof(KH1GpuVertSk4) : sk ? (u32)sizeof(KH1GpuVertSk) : (u32)sizeof(KH1GpuVert);
}
/* a cached op's cull mode, as r_native_op_in's */
static u32 bj_cull(const u32 *h) {
    u32 p = h[0] & 0xFF;
    return (h[7] ? kh1_pipes_nat_cull : KH1_NAT_CULL_NONE) | (p == 11 || p == 13 ? KH1_NAT_LIN : 0);
}
/* n 16-bit indices from natvb's memory (bulk: cmdbuf.c vb_index32's reason) as 32-bit ones plus b */
static void bj_index32(u32 *o, const u16 *xi, u32 n, u32 b) {
    u16 t[512];
    u32 i, k, j;
    for (i = 0; i < n; i += k) {
        k = n - i < 512 ? n - i : 512;
        memcpy(t, xi + i, k * 2);
        for (j = 0; j < k; j++) o[i + j] = b + t[j];
    }
}
/* the chain's packets checked (every record a stub of one entry, its indices following on), its entry made; 0 when it
 * cannot be (the slot then says so for this id) */
static BjSlot *bj_make(u32 slot, u32 id, const u32 *refs, u32 n) {
    BjSlot *t = &bj_tab[slot];
    BjPk *pk;
    BjPart *pt = 0;
    u32 i, r, total = 0, nparts = 0, words, *ix, cull = 0;
    t->id = id;
    t->epoch = bj_epoch;
    t->n = n;
    t->bad = 1;
    if (!kh1_cmd_natvbrel || n > BJ_PK || !kh1_natvb_mem) {
        kh1_pipes_bj_no[3]++;
        return 0;
    }
    if (!bj_arena && !(bj_arena = (u32 *)malloc(BJ_WORDS * 4u))) {
        kh1_pipes_bj_no[1]++;
        return 0;
    }
    for (i = 0; i < n; i++) { /* the packets: all stubs, one entry's, its indices one after another */
        const u32 *h = (const u32 *)(unsigned long)refs[i * 8], *q = h + 8;
        u32 nrec = h[1], nmat = h[2], cnt = 0;
        if (h[6] && (h[0] & 0xFFFFFF00u) == KH1_NAT_MAGIC) continue; /* (every vertex ADC: r_native_op_in draws none) */
        if (!nrec || !nmat || nmat > KH1_NAT_MATS || h[3] != nrec * 2 || (h[0] & 0xFFFFFF00u) != KH1_NAT_MAGIC ||
            (cull && bj_cull(h) != (cull & ~0x80000000u)) || (h[0] & 0xFF) != (((const u32 *)(unsigned long)refs[0])[0] & 0xFF)) {
            kh1_pipes_bj_no[0]++;
            return 0;
        }
        cull = bj_cull(h) | 0x80000000u; /* (the bit: a packet drawn seen) */
        for (r = 0; r < nrec; r++, q += 8) {
            if (!(q[3] & KH1_NAT_VB) || q[4] != h[12] || q[5] != h[13] + cnt * 2 || KH1_NAT_VB_SK(q[3]) != KH1_NAT_VB_SK(h[11]) ||
                KH1_NAT_VB_HOME(q[6]) != KH1_NAT_VB_HOME(h[14])) {
                kh1_pipes_bj_no[0]++;
                return 0;
            }
            cnt += KH1_NAT_VB_COUNT(q[6]);
        }
        if (KH1_NAT_VB_HOME(h[14]) + nmat > KH1_NAT_MATS || KH1_NAT_VB_SK(h[11]) > 2) {
            kh1_pipes_bj_no[0]++;
            return 0;
        }
        total += cnt;
    }
    words = n * (u32)(sizeof(BjPk) / 4) + n * (u32)(sizeof(BjPart) / 4) + total;
    if (words > BJ_WORDS / 4) {
        kh1_pipes_bj_no[1]++;
        return 0;
    }
    if (bj_head + words > BJ_WORDS) { /* the arena full: every entry made again as its chain comes */
        bj_epoch++;
        bj_head = 0;
        kh1_pipes_bj_resets++;
        t->epoch = bj_epoch;
    }
    t->pk = bj_head; /* (room for a part a packet, at most) */
    t->pt = t->pk + n * (u32)(sizeof(BjPk) / 4);
    t->ix = t->pt + n * (u32)(sizeof(BjPart) / 4);
    pk = bj_pk(t);
    pt = bj_parts(t);
    ix = bj_ix(t);
    total = 0;
    for (i = 0; i < n; i++) {
        const u32 *h = (const u32 *)(unsigned long)refs[i * 8], *q = h + 8;
        u32 xv = h[12], sk = KH1_NAT_VB_SK(h[11]), home = KH1_NAT_VB_HOME(h[14]), nmat = h[2], cnt = 0, vs = bj_vs(sk);
        BjPart *g = nparts ? &pt[nparts - 1] : 0;
        for (r = 0; r < h[1] && !h[6]; r++, q += 8) cnt += KH1_NAT_VB_COUNT(q[6]);
        pk[i].xv = xv;
        pk[i].xi = h[13];
        pk[i].cw = h[14];
        pk[i].hw = bj_hw(h);
        pk[i].cnt = cnt;
        pk[i].part = ~0u;
        if (!cnt) continue; /* (nothing drawn: no draw reads its matrices) */
        if (!g || g->sk != sk || home < g->hi || xv < g->xv || (xv - g->xv) / vs >= BJ_SPAN || g->ni + cnt > BJ_MAX_I) {
            g = &pt[nparts++];
            g->xv = xv;
            g->i0 = total;
            g->ni = 0;
            g->lo = home;
            g->hi = home;
            g->sk = sk;
        }
        pk[i].part = (u32)(g - pt);
        bj_index32(ix + total, (const u16 *)(unsigned long)h[13], cnt, (xv - g->xv) / vs);
        g->ni += cnt;
        g->hi = home + nmat;
        total += cnt;
    }
    t->nparts = nparts;
    t->ni = total;
    t->cull = cull & ~0x80000000u;
    t->bad = 0;
    t->jok = total && kh1_cmd_jc_put(ix, total, &t->jent, &t->jgen, &t->joff); /* (0.0.68, natbjk) */
    bj_head += words;
    kh1_pipes_bj_made++;
    return t;
}

/* the slot's entry for this chain: the one kept when the id and every packet's words are as when it was made, else made
 * (again); 0 when the chain cannot be joined */
static BjSlot *bj_get(u32 slot, u32 id, const u32 *refs, u32 n) {
    BjSlot *t = &bj_tab[slot];
    const BjPk *pk;
    u32 i;
    for (i = 0; i < n; i++) { /* every packet's header and first stub on their way (each a miss: another core wrote them) */
        const char *h = (const char *)(unsigned long)refs[i * 8];
        __builtin_prefetch(h);
        __builtin_prefetch(h + 32);
    }
    if (!bj_arena || t->epoch != bj_epoch || t->id != id || t->n != n) return bj_make(slot, id, refs, n);
    if (t->bad) return 0;
    pk = bj_pk(t);
    for (i = 0; i < n; i++) {
        const u32 *h = (const u32 *)(unsigned long)refs[i * 8];
        { /* and its matrices, for the fold (bj_mats) */
            const char *m = (const char *)(h + (2 + h[3]) * 4);
            u32 b;
            for (b = 0; b < h[2] * 64u && b < KH1_NAT_MATS * 64u; b += 32) __builtin_prefetch(m + b); /* (the A9's 32-byte lines) */
        }
        if (h[12] != pk[i].xv || h[13] != pk[i].xi || h[14] != pk[i].cw || bj_hw(h) != pk[i].hw) {
            kh1_pipes_bj_remade++;
            return bj_make(slot, id, refs, n);
        }
    }
    return t;
}
/* part s's matrices into m: zero where no packet's are (vb_join's gap), each packet's folded at its home */
static void bj_mats(const u32 *a, const BjSlot *t, const u32 *refs, u32 s, f32 *m) {
    const BjPk *pk = bj_pk(t);
    const BjPart *g = &bj_parts(t)[s];
    u32 i;
    memset(m + g->lo * 16, 0, (g->hi - g->lo) * 64);
    for (i = 0; i < t->n; i++) {
        const u32 *h = (const u32 *)(unsigned long)refs[i * 8];
        if (pk[i].part != s) continue;
        kh1_nat_fold(&last_p, rec_r.zbuf_lo, (s32)a[0], h + (2 + h[3]) * 4, h[2], m + KH1_NAT_VB_HOME(pk[i].cw) * 16);
    }
}
/* the chain drawn from its entry; 0 (nothing drawn) when the ring has no room for its indices */
static int bj_draw(const u32 *a, BjSlot *t, const u32 *refs) {
    const BjPart *pt = bj_parts(t);
    const u32 *ix = bj_ix(t);
    u32 i, s, seq = 0, need = 0;
    int kept;
    /* 0.0.68 (natbjk): the indices from natjc's GPU memory while that copy is still this entry's, else written there
     * again; the ring only when neither */
    kept = t->jok && kh1_cmd_jc_live(t->jent, t->jgen);
    if (!kept && t->ni) kept = t->jok = kh1_cmd_jc_put(ix, t->ni, &t->jent, &t->jgen, &t->joff);
    for (s = 0; s < t->nparts && !kept; s++) need += pt[s].ni * 4 + 32;
    if (!kept && (rec->vring.head > rec->vring.slot || need > rec->vring.slot - rec->vring.head)) {
        kh1_pipes_bj_no[2]++;
        return 0;
    }
    for (i = 0; i < t->n; i++) { /* (the draws' highest hand-over number, as each stub's) */
        u32 q = ((const u32 *)(unsigned long)refs[i * 8])[15];
        if ((s32)(q - seq) > 0) seq = q;
    }
    for (s = 0; s < t->nparts; s++) {
        const BjPart *g = &pt[s];
        bj_mats(a, t, refs, s, bj_m);
        nt_mark(0);
        if (kept)
            kh1_cmd_native_bjk(rec, &last_d, &last_p, (const void *)(unsigned long)g->xv, ix + g->i0, t->joff + g->i0 * 4,
                               g->ni, bj_m + g->lo * 16, g->hi - g->lo, g->lo, t->cull, seq, g->sk);
        else
            kh1_cmd_native_bj(rec, &last_d, &last_p, (const void *)(unsigned long)g->xv, ix + g->i0, g->ni,
                              bj_m + g->lo * 16, g->hi - g->lo, g->lo, t->cull, seq, g->sk);
        nt_mark(2);
        kh1_pipes_nat_draws++;
        kh1_pipes_nat_tris += g->ni / 3;
        kh1_pipes_bj_draws++;
    }
    return 1;
}
/* check mode: what the entry would draw against what the packets drawn one by one would (r_native_op_in's cached
 * branch): every index's vertex address in order, each packet's matrices where its draw reads them, the cull mode */
static void bj_check(const u32 *a, const BjSlot *t, const u32 *refs) {
    const BjPk *pk = bj_pk(t);
    const BjPart *pt = bj_parts(t);
    const u32 *ix = bj_ix(t);
    u32 i, r, k, s, bad = 0, why = 0, at = 0, *pos;
    static u32 said, used[BJ_PK];
    pos = used;
    for (s = 0; s < t->nparts && s < BJ_PK; s++) pos[s] = 0;
    for (i = 0; i < t->n && !bad; i++) {
        const u32 *h = (const u32 *)(unsigned long)refs[i * 8], *q = h + 8;
        const BjPart *g;
        u32 vs, cnt = 0;
        if (h[6]) continue; /* (drawn by neither) */
        for (r = 0; r < h[1]; r++) cnt += KH1_NAT_VB_COUNT(q[r * 8 + 6]);
        if (bj_cull(h) != t->cull) bad = 1, why = 1, at = i;
        if (!cnt) continue;
        if (pk[i].part >= t->nparts) {
            bad = 1, why = 2, at = i;
            break;
        }
        g = &pt[pk[i].part];
        vs = bj_vs(g->sk);
        if (KH1_NAT_VB_SK(q[3]) != g->sk) bad = 1, why = 3, at = i;
        for (r = 0; r < h[1] && !bad; r++, q += 8) { /* each stub's triangles, as its draw lists them */
            const u8 *xv = (const u8 *)(unsigned long)q[4];
            const u16 *xi = (const u16 *)(unsigned long)q[5];
            for (k = 0; k < KH1_NAT_VB_COUNT(q[6]); k++) {
                u32 j = pos[pk[i].part]++;
                if (j >= g->ni || (const u8 *)(unsigned long)g->xv + ix[g->i0 + j] * vs != xv + xi[k] * vs) {
                    bad = 1, why = 4, at = i;
                    break;
                }
            }
        }
    }
    for (s = 0; s < t->nparts && !bad; s++) {
        if (pos[s] != pt[s].ni) bad = 1, why = 5, at = s;
        bj_mats(a, t, refs, s, bj_m);
        for (i = 0; i < t->n && !bad; i++) { /* each packet's matrices as its own draw folds them */
            const u32 *h = (const u32 *)(unsigned long)refs[i * 8];
            if (pk[i].part != s) continue;
            kh1_nat_fold(&last_p, rec_r.zbuf_lo, (s32)a[0], h + (2 + h[3]) * 4, h[2], bj_m2);
            if (memcmp(bj_m2, bj_m + KH1_NAT_VB_HOME(h[14]) * 16, h[2] * 64)) bad = 1, why = 6, at = i;
        }
    }
    kh1_pipes_bj_checked++;
    if (!bad) return;
    kh1_pipes_bj_bad++;
    if (said++ < 12)
        printf("kh1-natbjoin: chain (%u packets, %u parts, %u indices) differs: %s at %u\n", t->n, t->nparts, t->ni,
               why == 1 ? "cull mode" : why == 2 ? "a packet with no part" : why == 3 ? "vertex form" :
               why == 4 ? "an index's vertex" : why == 5 ? "a part's index count" : "a packet's matrices", at);
}
/* the recorder's side: data one or more chains (a qword: the packets, the slot, the id; then two a packet, the first as
 * r_nat_dir's reference) */
static void r_nat_chain(const u32 *a, const u32 *d, u32 nqw) {
    nt_mark(-1);
    while (nqw >= 1) {
        u32 n = d[0], i, t0 = 0, k;
        const u32 *refs = d + 4;
        BjSlot *t;
        if (n > BJ_PK || nqw < 1 + 2 * n) break;
        if (nat_copen) { /* (nat_flush's r_nat_dend, which the worker leaves to this op) */
            nat_copen = 0;
            r_nat_dir_end(a);
        }
        if (kh1_recq_timed && kh1_vu1_clock) t0 = kh1_vu1_clock();
        t = n && kh1_pipes_natbjoin ? bj_get(d[1] & (BJ_SLOTS - 1), d[2], refs, n) : 0;
        if (t && kh1_pipes_natbjoin == 2) {
            bj_check(a, t, refs);
            t = 0;
        }
        if (t && bj_draw(a, t, refs)) {
            for (i = 0; i < n; i++) kh1_pool_free(refs[i * 8 + 2]);
            kh1_pipes_bj_chains++;
            kh1_pipes_bj_packets += n;
            k = (((const u32 *)(unsigned long)refs[0])[0] & 0xFF) == 13 ? 2 : 1;
            kh1_pipes_op_n[k]++;
            if (t0) kh1_pipes_op_us[k] += (kh1_vu1_clock() - t0) * 8;
        } else { /* each packet as the per-packet ops had it, the last op ended (nothing joins a cached op) */
            for (i = 0; i < n; i++) r_nat_dir(a, refs + i * 8, 1);
            if (nat_copen) {
                nat_copen = 0;
                r_nat_dir_end(a);
            }
        }
        nt_mark(3);
        d += (1 + 2 * n) * 4;
        nqw -= 1 + 2 * n;
    }
}
/* the worker's side (gsregs.h kh1_gs_nat_chain, dmawalk.c w_bdraw) */
static int nat_chain(int what, u32 prim, u32 prog, const u32 *refs, u32 n, u32 slot, u32 id) {
    u32 a, i, *r;
    static u32 w[1 + 2 * BJ_PK][4];
    if (what == 0) return kh1_pipes_natbjoin != 0;
    if (what == 1) { /* nat_direct's, for the first packet */
        recorder();
        if (nat_open || !dir_open || prim != dir_prim || kh1_gs_gen != dir_gen) nat_flush();
        nat_pend_on = 0;
        if (!have_last || kh1_gs_gen != last_gen || prim != last_prim || (tex_look && prim >> 4 & 1)) prim_state(prim);
        dir_prim = prim;
        dir_gen = kh1_gs_gen;
        return 1;
    }
    if (n > BJ_PK || prim != dir_prim || kh1_gs_gen != dir_gen) { /* (never: the packets' PRIM is the first's) */
        for (i = 0; i < n; i++)
            if (!nat_direct(prim, prog, (const u32 *)(unsigned long)refs[i * 8], refs[i * 8 + 1], refs[i * 8 + 2]))
                kh1_pool_free(refs[i * 8 + 2]);
        return 1;
    }
    w[0][0] = n;
    w[0][1] = slot;
    w[0][2] = id;
    w[0][3] = 0;
    for (i = 0; i < n; i++) {
        r = w[1 + 2 * i];
        memcpy(r, refs + i * 8, 32);
    }
    a = (u32)kh1_gs_xshift_of();
    kh1_recq_put(r_nat_chain, &a, 1, w[0], 1 + 2 * n);
    dir_open = 0; /* (the GPU thread leaves no op open after a chain) */
    return 1;
}

static void nat_flush(void) {
    u32 a;
    pg_flush(); /* issue 215 (pppgpu): an open run of the effects' primitives first */
    span_flush();
    if (dir_open) {
        dir_open = 0;
        a = (u32)kh1_gs_xshift_of();
        kh1_recq_put(r_nat_dend, &a, 1, 0, 0);
        kh1_pipes_nat_dir_ends++;
    }
    if (!nat_open) return;
    nat_open = 0;
    if (!nat_nrec) return;
    a = (u32)kh1_gs_xshift_of();
    kh1_recq_put(r_nat_end, &a, 1, 0, 0);
}

/* the GS worker's side (gsregs.h's kh1_gs_native_hook): a payload starts (its header, its matrices), each record with
 * the PRIM in force, the end */
static void nat_rec(u32 prim, const u32 *r) {
    u32 nq = KH1_NAT_REC_QW(r);
    if (nat_open && (prim != nat_prim || kh1_gs_gen != nat_gen || nat_rq + nq + nat_hs[2] * 4 > NAT_QW)) nat_flush();
    if (!nat_open && 2 + nq + nat_hdr[2] * 4 > NAT_QW) return; /* cannot fit */
    if (!nat_open) {
        u32 w[2 * 4 + KH1_NAT_MATS * 16];
        memcpy(nat_hs, nat_hdr, 32);
        memcpy(nat_ms, nat_mats, nat_hdr[2] * 64);
        prim_state(prim);
        nat_open = 1;
        nat_prim = prim;
        nat_gen = kh1_gs_gen;
        nat_rq = 2;
        nat_nrec = 0;
        nat_moff = 0;
        memcpy(w, nat_hs, 32);
        memcpy(w + 8, nat_ms, nat_hs[2] * 64);
        kh1_recq_put(r_nat_open, 0, 0, w, 2 + nat_hs[2] * 4);
    }
    /* joins the records before it while the queue holds them unpublished; a joined P13 run's matrix indices are
     * moved on the recorder's side (r_nat_mats, r_nat_rec) */
    if (!kh1_pipes_nat_span && !kh1_gs_nat_pooled) kh1_recq_put(r_nat_rec, 0, 0, r, nq);
    else if (span_nq && span_p + span_nq * 4 == r) span_nq += nq;
    else {
        span_flush();
        span_p = r;
        span_nq = nq;
        span_ref = kh1_gs_nat_pooled;
    }
    nat_rq += nq;
    nat_nrec++;
}

/* 2026-11-06 (vu1_draw.h natvb13): a cached P13 run's payload (stubs, natdraw.h KH1_NAT_VB) never joins a P13 op and
 * no P13 run joins it: a join puts the run's matrices after the op's, and a stub's vertices index from its entry's home */
static int nat_hvb;
static void nat_hook(u32 what, u32 prim, const u32 *a, const u32 *b) {
    if (what == 0) {
        int vb = a[1] && (a[11] & KH1_NAT_VB);
        /* 2026-10-31: a P0 run with the open op's header and matrix joins it (nat_rec still ends it at a new PRIM or
         * state); anything else ends it */
        if (nat_open && ((a[0] & 0xFF) == 0 || (a[0] & 0xFF) == KH1_NAT_MAP_PROG || (a[0] & 0xFF) == KH1_NAT_GUM_PROG) &&
            (nat_hs[0] & 0xFF) == (a[0] & 0xFF) &&
            a[2] == nat_hs[2] && !memcmp(a + 4, nat_hs + 4, 16) && !memcmp(b, nat_ms, a[2] * 64)) { /* (0.0.45: P2 / P3's) */
        } else if (nat_open && (a[0] & 0xFF) == 13 && a[0] == nat_hs[0] && !memcmp(a + 4, nat_hs + 4, 16) &&
                   nat_hs[2] + a[2] <= KH1_NAT_MATS && !vb && !nat_hvb) {
            /* 2026-10-31: a P13 run with the open P13 op's colour, F and cull joins it, its matrices after the op's
             * (its vertices' indices moved by nat_rec); a new PRIM, state or a full op still ends it (P13 is one
             * run a model part, ~200 a Dive picture) */
            memcpy(nat_ms + nat_hs[2] * 16, b, a[2] * 64);
            nat_moff = nat_hs[2];
            nat_hs[2] += a[2];
            span_flush(); /* the earlier runs' records before the matrices that follow them */
            kh1_recq_put(r_nat_mats, &nat_moff, 1, b, a[2] * 4); /* the recorder's side of the join */
        } else {
            nat_flush();
            nat_hvb = vb;
        }
        nat_hdr = a;
        nat_mats = b;
    } else if (what == 1) {
        nat_rec(prim, a);
    } else {
        /* the payload's records are only valid during the worker's op (a pooled one's until its free: put with its
         * last span) */
        if (kh1_gs_nat_pooled) nat_done(kh1_gs_nat_free);
        span_flush();
        if ((nat_hdr[0] & 0xFF) != 0 && (nat_hdr[0] & 0xFF) != 13 && (nat_hdr[0] & 0xFF) != KH1_NAT_MAP_PROG &&
            (nat_hdr[0] & 0xFF) != KH1_NAT_GUM_PROG)
            nat_flush();
    }
}

/* session 126: called with the frame's commands before they are cleared (tests/host/cmdbuf_test.c) */
void (*kh1_pipes_frame_hook)(const KH1CmdRec *r);

/* session 126: each distinct pass list (by targets, loads and stores) printed once, up to 32 */
static u32 seq_sig[32], nseq, seq_frames[32];

/* 2026-10-31: 1 (the default) also records the frame's GXM calls here for the run's report (gxmrec.h); the Vita sets
 * 0: its GPU work (gxm.c) records them again itself, so here they were only counted, not drawn */
int kh1_pipes_gxm_count = 1;

/* the frame's commands ended (kh1_cmd_frame), its pass list logged and counted */
static void gt_on(void);
static void gt_frame(void);
static void snap_targets(void); /* #329 (below) */
static void frame_begin(void) {
    u32 i, h = 2166136261u;
    so_frame(); /* #424 (srcop): the consumer's palette cache and its fills' copy */
    gt_on(); /* (#208, gumtex=1: the frame's Gummi ops) */
    if (kh1_pipes_gumtex) gt_frame();
    recorder();
    kh1_cmd_frame(rec);
    snap_targets(); /* #329: the targets' pages, for the uploads the frame copy keeps */
    for (i = 0; i < rec->npass; i++) {
        const KH1CmdPass *p = &rec->pass[i];
        h = (h ^ (p->rt | p->fbp << 4 | p->depth << 14 | p->load << 16 | p->store << 17 | p->dload << 19 |
                  p->dstore << 20 | p->cleared << 22)) * 16777619u;
    }
    for (i = 0; i < nseq && seq_sig[i] != h; i++) ;
    if (i < nseq) {
        seq_frames[i]++;
    } else if (rec->npass && nseq < 32) {
        seq_sig[nseq] = h;
        seq_frames[nseq++] = 1;
        printf("kh1-host: frame %u: %u render passes, %u commands (pass list %u)\n", rec->b.frames, rec->npass,
               rec->ncmd, nseq);
        for (i = 0; i < rec->npass; i++)
            printf("kh1-host:   pass %u: %s\n", i + 1, kh1_cmd_pass_str(&rec->pass[i]));
    }
    { /* KH1_HOST_CMDDUMP=A[:B]: frames A .. B's commands and passes in full (the GPU cost study, vita-build.md) */
        static int dump_set;
        static u32 dump_a, dump_b;
        if (!dump_set) {
            const char *e = getenv("KH1_HOST_CMDDUMP");
            dump_set = 1;
            if (e) {
                dump_a = (u32)strtoul(e, 0, 0);
                dump_b = strchr(e, ':') ? (u32)strtoul(strchr(e, ':') + 1, 0, 0) : dump_a;
            } else {
                dump_a = 1;
            }
        }
        if (rec->b.frames >= dump_a && rec->b.frames <= dump_b) {
            u32 pi = ~0u;
            printf("kh1-host: frame %u's commands: %u passes, %u commands\n", rec->b.frames, rec->npass, rec->ncmd);
            for (i = 0; i < rec->ncmd; i++) {
                const KH1Cmd *c = &rec->cmd[i];
                if (c->kind == KH1_CMD_DRAW && c->pass != pi && c->pass < rec->npass) {
                    pi = c->pass;
                    printf("kh1-host:  pass %u: %s\n", pi + 1, kh1_cmd_pass_str(&rec->pass[pi]));
                }
                printf("kh1-host:   %u: %s", i, kh1_cmd_str(rec, c));
                if (c->kind == KH1_CMD_DRAW)
                    printf(" tex0 %08x | %s", c->d->tex0_lo, c->d->n ? kh1_pipekey_str(&c->d->pipe[0]) : "nothing");
                printf("\n");
            }
        }
    }
    if (kh1_pipes_gxm_count) {
        kh1_gxm_frame(gxm, rec);
        if (gxm->frame.calls > gxm_max_calls) gxm_max_calls = gxm->frame.calls;
        if (gxm->frame.scenes > gxm_max_scenes) gxm_max_scenes = gxm->frame.scenes;
    }
}

/* 2026-11-02 (natdraw.h natvb): with no GPU renderer of its own fencing them (kh1_natvb_fenced), the frame's commands
 * have been read once its hook has returned: its cached runs' entries are free to go.  r: the frame the hook read.  With
 * a fencing renderer nothing is published here: it takes r->xseq from the frame it is handed and publishes it once the
 * GPU has finished that frame's scenes (vitagl.c frame_seq, gxm.c vb_prev) */
static void vb_frame_done(const KH1CmdRec *r) {
    if (!kh1_natvb_fenced && r->xseq) kh1_natvb_publish(r->xseq);
}

/* the worker's end of a frame.  posted: its hook was posted to the GPU thread, which may not have read the frame yet,
 * so that job publishes the frame's number (w_hook, w_hook_empty; #430), not this */
static void frame_end(int posted) {
    if (!posted) vb_frame_done(rec);
    kh1_cmd_reset_frame(rec);
    kh1_palcache_frame(pal);
    if (tex_ok) {
        st_share(); /* #511 */
        kh1_texcache_frame(tex);
    }
    tex_look = pal_look = 1;
    tl_why = TL_FRAME;
    pc_ok = 0;
    lt_ok = 0; /* the frame's first lookup marks its entry the frame's (kh1_texcache_get) */
}

/* Session 142 (docs/vita-build.md "The GPU frame on the third core"): the frame handed to the hook on another
 * thread (gsqueue.h's kh1_gpuq) while this one records the next.  What the hook reads is copied as the frame
 * left it: the commands, passes and targets (the rings' slots stay: the next frame writes the other one, and
 * the one after waits for the hook), GS memory (gsmem.h's snapshot), and the texture and palette cache
 * entries the frame uploads (kh1_pipes_frame_texels / _pal) */
int kh1_pipes_snap;
u32 kh1_pipes_frame_arg, kh1_pipes_job_arg;
/* the thread's wait and put (gsqueue.h's kh1_gpuq_wait / _put, set with kh1_pipes_snap); 0: the hook runs here */
void (*kh1_pipes_gpu_wait)(void);
void (*kh1_pipes_gpu_put)(KH1GsqFn fn, const u32 *args, u32 nargs);
static KH1CmdRec *snap;
/* 2026-11-14 (snap2, docs/gpu-thread-0.0.140.md): the texel and palette copies twice, as gsmem.c's; snap_c the copy the
 * worker writes (snap_marked), snap_rc the one the frame being submitted reads (kh1_pipes_frame_texels / _pal) */
static u32 *snap_texbufb[2], snap_texcapb[2];
static u32 snap_texoffb[2][KH1_TEXCACHE_SLOTS];
static u8 snap_hastexb[2][KH1_TEXCACHE_SLOTS], snap_haspalb[2][KH1_PALCACHE_SLOTS];
static u32 (*snap_palb[2])[256];
static int snap_c, snap_rc;
#define snap_texbuf snap_texbufb[snap_c]
#define snap_texcap snap_texcapb[snap_c]
#define snap_texoff snap_texoffb[snap_c]
#define snap_hastex snap_hastexb[snap_c]
#define snap_haspal snap_haspalb[snap_c]
#define snap_pal snap_palb[snap_c]

/* #182 (docs/gs-frame-op.md): the texels' copy in chunks.  The copy was one buffer for every texel the frame's uploads
 * read, grown to 1.5 times the largest frame's need by a free and a new allocation.  Build 0.0.170's Traverse Town
 * room load decoded ~2.2 M texels in one frame (~9 MiB, so ~13 MiB asked) on a heap with ~25 MiB free in pieces: the
 * allocation failed, and from then on the frame op ran the GPU frame on the GS worker (kh1_pipes_snap 0: "the frame's
 * copy failed (no memory)"), 30-45 ms a frame in the frame op's "the rest" and the game waiting for the worker.
 * snapchunk=1 (the default; config.txt snapchunk=, host KH1_HOST_SNAPCHUNK) copies into 1 MiB chunks kept from frame
 * to frame, an entry larger than a chunk into a chunk of its own size, so no allocation asks for more than the larger
 * of a chunk and the largest entry; chunks no copy used for KH1_SNAPCK_IDLE copies are freed.  snapchunk=0: the one
 * buffer as before.  snapchunk=2 is the check mode: each entry's texels hashed as copied and again after the submit
 * that read them (kh1_pipes_ck_checked / _bad: a copy changed while a submit could read it) */
int kh1_pipes_snapchunk = 1;
#define KH1_SNAPCK_WORDS (256u * 1024) /* 1 MiB */
#define KH1_SNAPCK_MAX 128
#define KH1_SNAPCK_IDLE 600
/* #499 (docs/vita-gpu-memory-stalls.md "newlib's heap"): a room load's chunks (11-13 MiB) stayed for 600 copies while the
 * texture cache filled the rest of the heap.  With the heap's free room under kh1_heap_reserve (texcache.c, heapres=)
 * they go after KH1_SNAPCK_SHORT; and a chunk that finds no room drops texture cache entries no draw of this frame
 * reads until it has some, before the copy is given up (texoom=0: given up at once, as before) */
#define KH1_SNAPCK_SHORT 16
extern u32 (*kh1_heap_room)(void);
extern u32 kh1_heap_reserve;
int kh1_texcache_shed(KH1TexCache *c, const u8 *keep);
void kh1_texcache_heap_trim(KH1TexCache *c, u32 need);
volatile u32 kh1_pipes_ck_early, kh1_pipes_ck_shed; /* chunks freed early, cache entries dropped for one */
typedef struct { u32 *p, cap, idle; } SnapChunk;
static SnapChunk snap_ckb[2][KH1_SNAPCK_MAX];
static u32 snap_nckb[2];
static const u32 *snap_texpb[2][KH1_TEXCACHE_SLOTS]; /* each copied entry's texels (either way) */
static u32 snap_texnb[2][KH1_TEXCACHE_SLOTS], snap_texhb[2][KH1_TEXCACHE_SLOTS]; /* (snapchunk=2, texthin=2) words, hash */
/* the chunks' bytes held, their allocations and frees; snapchunk=2's entries checked and found changed */
volatile u32 kh1_pipes_ck_bytes, kh1_pipes_ck_allocs, kh1_pipes_ck_frees, kh1_pipes_ck_checked, kh1_pipes_ck_bad;
/* the last copy that failed: what (1 the palettes' copy, 2 GS memory's, 3 the texels'), the bytes asked, the worker's
 * frame (gsmem.c kh1_gsmem_frames) */
volatile u32 kh1_pipes_snap_fail, kh1_pipes_snap_fail_bytes, kh1_pipes_snap_fail_frame;

static u32 tex_hash(const u32 *p, u32 n) {
    u32 h = 2166136261u, i;
    for (i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static void ck_free(SnapChunk *c) {
    if (c->p) {
        free(c->p);
        kh1_pipes_ck_bytes -= c->cap * 4;
        kh1_pipes_ck_frees++;
    }
    c->p = 0;
    c->cap = 0;
}

/* chunk c of the copy being written, at least `words` long (a chunk's size, or the entry's when larger) */
static int ck_get(SnapChunk *c, u32 words) {
    u32 want = words > KH1_SNAPCK_WORDS ? words : KH1_SNAPCK_WORDS;
    if (c->p && c->cap >= words) return 0;
    ck_free(c); /* (too small for this entry: its copy is the one written now, no submit reads it) */
    if (tex_ok) kh1_texcache_heap_trim(tex, want * 4); /* (#499: old entries; none this frame's uploads read) */
    if (!(c->p = (u32 *)malloc(want * 4)) && want > words) c->p = (u32 *)malloc((want = words) * 4);
    while (!c->p && tex_ok && kh1_texcache_shed(tex, snap_hastex)) { /* (#499) */
        kh1_pipes_ck_shed++;
        c->p = (u32 *)malloc(want * 4);
    }
    if (!c->p) {
        kh1_pipes_snap_fail = 3;
        kh1_pipes_snap_fail_bytes = words * 4;
        return -1;
    }
    c->cap = want;
    if (kh1_heap_room) kh1_heap_room(); /* (#499: the least room, noted) */
    kh1_pipes_ck_bytes += want * 4;
    kh1_pipes_ck_allocs++;
    return 0;
}

static int snap_forced(void); /* #195 (below) */
/* the marked entries' (snap_hastex) texels into copy snap_c: their places in snap_texpb; -1 when memory ran out */
static int snap_texels(void) {
    u32 i, n;
    if (snap_forced()) { /* #195's test hook */
        kh1_pipes_snap_fail = 3;
        kh1_pipes_snap_fail_bytes = 0;
        return -1;
    }
    if (kh1_pipes_snapchunk) {
        SnapChunk *ck = snap_ckb[snap_c];
        u32 *nck = &snap_nckb[snap_c], c = 0, used = 0, inuse = 0;
        for (i = 0; i < KH1_TEXCACHE_SLOTS; i++) {
            if (!snap_hastex[i]) continue;
            n = tex->slot[i].n;
            if (inuse && ck[c].cap - used < n) { /* the next chunk */
                c++;
                used = 0;
            }
            if (c >= KH1_SNAPCK_MAX) {
                kh1_pipes_snap_fail = 3;
                kh1_pipes_snap_fail_bytes = n * 4;
                return -1;
            }
            if (c >= *nck) *nck = c + 1;
            if (ck_get(&ck[c], n)) return -1;
            inuse = c + 1;
            snap_texpb[snap_c][i] = ck[c].p + used;
            memcpy(ck[c].p + used, tex->slot[i].tex, n * 4);
            used += n;
        }
        for (i = 0; i < *nck; i++) ck[i].idle = i < inuse ? 0 : ck[i].idle + 1;
        while (*nck > inuse && ck[*nck - 1].idle > KH1_SNAPCK_IDLE) ck_free(&ck[--*nck]);
        if (*nck > inuse && *nck > 1 && ck[*nck - 1].idle > KH1_SNAPCK_SHORT && !(ck[*nck - 1].idle & 7) &&
            kh1_heap_room && kh1_heap_reserve) { /* (#499: the last one kept, so a steady frame allocates nothing) */
            u32 room = kh1_heap_room();
            while (room < kh1_heap_reserve && *nck > inuse && *nck > 1 && ck[*nck - 1].idle > KH1_SNAPCK_SHORT) {
                room += ck[*nck - 1].cap * 4;
                ck_free(&ck[--*nck]);
                kh1_pipes_ck_early++;
            }
        }
    } else {
        u32 need = 0;
        for (i = 0; i < KH1_TEXCACHE_SLOTS; i++)
            if (snap_hastex[i]) {
                snap_texoff[i] = need;
                need += tex->slot[i].n;
            }
        if (need > snap_texcap) {
            free(snap_texbuf);
            snap_texcap = need + (need >> 1);
            if (!(snap_texbuf = (u32 *)malloc(snap_texcap * 4))) {
                kh1_pipes_snap_fail = 3;
                kh1_pipes_snap_fail_bytes = snap_texcap * 4;
                snap_texcap = 0;
                return -1;
            }
        }
        for (i = 0; i < KH1_TEXCACHE_SLOTS; i++)
            if (snap_hastex[i]) {
                snap_texpb[snap_c][i] = snap_texbuf + snap_texoff[i];
                memcpy(snap_texbuf + snap_texoff[i], tex->slot[i].tex, tex->slot[i].n * 4);
            }
    }
    if (kh1_pipes_snapchunk == 2 || kh1_pipes_texthin == 2) /* (#517: the words, for kh1_pipes_frame_texels) */
        for (i = 0; i < KH1_TEXCACHE_SLOTS; i++)
            if (snap_hastex[i]) {
                snap_texnb[snap_c][i] = tex->slot[i].n;
                if (kh1_pipes_snapchunk == 2) snap_texhb[snap_c][i] = tex_hash(snap_texpb[snap_c][i], tex->slot[i].n);
            }
    return 0;
}

/* (snapchunk=2) copy k's entries as copied, after the submit that read them (on the thread that ran it) */
static void ck_check(int k) {
    u32 i;
    if (kh1_pipes_snapchunk != 2 || !kh1_pipes_snap) return;
    for (i = 0; i < KH1_TEXCACHE_SLOTS; i++)
        if (snap_hastexb[k][i]) {
            kh1_pipes_ck_checked++;
            if (tex_hash(snap_texpb[k][i], snap_texnb[k][i]) != snap_texhb[k][i]) kh1_pipes_ck_bad++;
        }
}

static int snap_frame(void) {
    u32 i;
    if (!snap && !(snap = (KH1CmdRec *)calloc(1, sizeof *snap))) return -1;
    if (!snap_pal && !(snap_pal = (u32 (*)[256])malloc(KH1_PALCACHE_SLOTS * 1024))) {
        kh1_pipes_snap_fail = 1;
        kh1_pipes_snap_fail_bytes = KH1_PALCACHE_SLOTS * 1024;
        return -1;
    }
    if (kh1_gsmem_snap_take() < 0) {
        kh1_pipes_snap_fail = 2;
        kh1_pipes_snap_fail_bytes = 0;
        return -1;
    }
    snap->vring = rec->vring;
    snap->uring = rec->uring;
    snap->ncmd = rec->ncmd;
    snap->npass = rec->npass;
    snap->ntgt = rec->ntgt;
    snap->xseq = rec->xseq; /* #430: natvb's number, as sub_take: without it a fencing renderer never publishes */
    kh1_cmd_copy_cmds(snap, rec); /* (the commands and their records, cmdptr) */
    memcpy(snap->pass, rec->pass, rec->npass * sizeof rec->pass[0]);
    memcpy(snap->tgt, rec->tgt, sizeof rec->tgt);
    memset(snap_hastex, 0, sizeof snap_hastex);
    memset(snap_haspal, 0, sizeof snap_haspal);
    for (i = 0; i < rec->ncmd; i++) { /* the texels the frame's texture uploads read */
        const KH1Cmd *c = &rec->cmd[i];
        s32 sl = c->x.slot;
        if (c->kind == KH1_CMD_TEXTURE && tex_ok && sl >= 0 && sl < KH1_TEXCACHE_SLOTS && tex->slot[sl].tex)
            snap_hastex[sl] = 1;
    }
    if (snap_texels()) return -1;
    for (i = 0; i < rec->ncmd; i++) { /* the palettes the frame's palette fills read */
        const KH1Cmd *c = &rec->cmd[i];
        s32 sl = c->x.slot;
        if (c->kind == KH1_CMD_CLUT && c->x.fill && sl >= 0 && sl < KH1_PALCACHE_SLOTS && !snap_haspal[sl]) {
            memcpy(snap_pal[sl], pal->slot[sl].col, 1024);
            snap_haspal[sl] = 1;
        }
    }
    return 0;
}

static void w_hook(const u32 *a, const u32 *d, u32 n) {
    (void)d;
    (void)n;
    kh1_pipes_job_arg = a[0];
    so_rd = a[1]; /* #424 (srcop: the fills' copy of this frame) */
    kh1_pipes_frame_hook(snap);
    vb_frame_done(snap); /* (#430: here, not at the worker's frame_end, which runs beside this job) */
    ck_check(snap_rc);
}

/* Session 145: the game draws every other frame in the Dive, so every other frame op finds nothing recorded,
 * nothing written to the rings and GS memory as the last copy has it.  Such a frame's job reads nothing the
 * worker changes (no commands, so no texels or palettes; the rings' slots it names hold nothing and are kept,
 * ring.c; GS memory is the copy the job before reads too), so it is posted behind that job without waiting for
 * it, from a copy of its own.  The next frame's op waits for both as before. */
static KH1CmdRec *snap_empty;
static int empty_posted; /* the last job posted is an empty frame's (snap_empty is its) */

static int empty_frame(void) {
    return !kh1_pipes_frame_arg && !rec->ncmd && !rec->npass && !rec->vring.head && !rec->uring.head &&
           kh1_gsmem_snap_same();
}

static void w_hook_empty(const u32 *a, const u32 *d, u32 n) {
    (void)d;
    (void)n;
    kh1_pipes_job_arg = a[0];
    kh1_pipes_frame_hook(snap_empty);
    vb_frame_done(snap_empty);
}

static const u32 *frame_texels(s32 slot);
/* the texels of texture cache entry `slot` the frame's upload reads (the copy's when the frame was copied) */
const u32 *kh1_pipes_frame_texels(s32 slot) {
    const u32 *t = frame_texels(slot);
    if (kh1_pipes_texthin == 2 && slot >= 0 && (u32)slot < (st_on == 1 ? st_base : KH1_TEXCACHE_SLOTS)) /* (#517's check) */
        th_up[slot] = t ? tex_hash(t, kh1_pipes_snap ? snap_texnb[snap_rc][slot] : tex->slot[slot].n) : 0;
    return t;
}
static const u32 *frame_texels(s32 slot) {
    if (slot < 0 || slot >= KH1_TEXCACHE_SLOTS) return 0;
    if (st_on == 1 && (u32)slot >= st_base && (u32)slot - st_base < st_cnt) { /* #432 (srctex): the consumer's fills */
        u32 o = st_foff[so_rd][(u32)slot - st_base];
        return o ? st_fb[so_rd] + o - 1 : 0;
    }
    if (kh1_pipes_snap)
        return snap_hastexb[snap_rc][slot] ? snap_texpb[snap_rc][slot] : 0; /* (snap2's copy; #182: its chunk) */
    return tex_ok ? tex->slot[slot].tex : 0;
}

/* palette slot `slot`'s 256 words as the frame's palette fill reads them */
const u32 *kh1_pipes_frame_pal(s32 slot) {
    if (slot < 0 || slot >= KH1_PALCACHE_SLOTS) return 0;
    if (so_on == 1 && (u32)slot >= so_base) { /* #424 (srcop): the consumer's slots, from its copy of the frame's fills */
        u32 j = so_rd * so_cnt + (u32)slot - so_base;
        return so_frh[j] ? so_fr[j] : 0;
    }
    if (kh1_pipes_snap) return snap_haspalb[snap_rc][slot] ? snap_palb[snap_rc][slot] : 0;
    return pal->slot[slot].col;
}

/* 2026-10-31 (the native renderer's Vita run: the GS worker's frame op ~7 ms a frame, the game waiting ~0.7 s per
 * 2.4 s for the worker): the frame op's time by part, on kh1_vu1_clock (the Vita's watchdog prints them): 0 the
 * native op's flush, 1 the wait for the frame's recording, 2 the passes (frame_begin: kh1_cmd_frame and its log),
 * 3 the wait for the GPU thread's last frame, 4 the copies for the GPU thread (snap_frame), 5 the rest; 6 the passes
 * when the frame op runs on the GPU thread (r_frame: that thread's time, not the worker's) */
volatile u32 kh1_pipes_frame_us[7];
extern u32 (*kh1_vu1_clock)(void);
static u32 pf_t;
static void pf_mark(int part) {
    u32 t;
    if (!kh1_vu1_clock) return;
    t = kh1_vu1_clock();
    if (part >= 0) kh1_pipes_frame_us[part] += t - pf_t;
    pf_t = t;
}
/* #182 (docs/gs-frame-op.md): "the rest" (part 5) by part, each also counted in part 5 (the Vita's frameparts=1 line):
 * KH1_REST_WORKER the GPU frame (the recorder's hook) run on the GS worker itself (kh1_pipes_rest_frames of them: no
 * GPU thread, or the copies given up), KH1_REST_POST the posts to the GPU thread (the hook, an empty frame's hook and
 * the wait for its copy), KH1_REST_END the frame's end (frame_end; the caches' frame ends after a recording-side frame
 * op), KH1_REST_RECQ the frame op's put on the recording queue and its flush, KH1_REST_CHECK the check whether GS
 * memory's copy would change (kh1_gsmem_snap_same; part 2 "the passes" before #182); what is left of part 5 is none of
 * these */
enum { KH1_REST_WORKER, KH1_REST_POST, KH1_REST_END, KH1_REST_RECQ, KH1_REST_CHECK, KH1_REST_PARTS };
volatile u32 kh1_pipes_rest_us[KH1_REST_PARTS], kh1_pipes_rest_frames;
static void pr_mark(int part) {
    u32 t, d;
    if (!kh1_vu1_clock) return;
    t = kh1_vu1_clock();
    d = t - pf_t;
    kh1_pipes_frame_us[5] += d;
    kh1_pipes_rest_us[part] += d;
    pf_t = t;
}

/* the frame's copy failed: every frame op from now runs the GPU frame on the GS worker on the live state.  The
 * recording thread's frame ops and the submits they posted end first, so no submit reads a copy while
 * kh1_pipes_snap turns 0 (vitagl.c / gxm.c then read GS memory itself).
 * #195 (docs/gs-frame-op.md "Back to the copies"): the copies are tried again later (snap_try): first after
 * KH1_SNAP_RETRY frame ops, the gap doubled after each try that fails too, up to KH1_SNAP_RETRY_MAX.  Before #195 the
 * GPU frame stayed on the GS worker for the rest of the run (0.0.170: 30-45 ms a frame).  kh1_pipes_snapback 0
 * (#204: config.txt snapback=0, host KH1_HOST_SNAPBACK=0) gives up for good as before; the old form, snapchunk= plus 10
 * (snapchunk=11, KH1_HOST_SNAPCHUNK=11), still does the same.  Test hook (host): KH1_HOST_SNAPFAIL=N[:M]
 * makes the texels' copy fail at the GS worker's frames N to N + M - 1 (M 1 when not given) */
#define KH1_SNAP_RETRY 60
#define KH1_SNAP_RETRY_MAX 3840
extern volatile u32 kh1_gsmem_frames;
int kh1_pipes_snapback = 1;
/* the copies given up, and taken up again (the host's end line; kh1_pipes_snap_fail_frame is 0 again once back) */
volatile u32 kh1_pipes_snap_lost, kh1_pipes_snap_back;
static int snap_lost, snap_trying, snap_kblazy, snap_texsrc, snap_forced_now;
static u32 snap_retry_at, snap_retry_gap, snap_fail_from, snap_fail_to;

/* (KH1_HOST_SNAPFAIL) the texels' copy made to fail at this frame */
static int snap_forced(void) {
    return snap_forced_now = snap_fail_to && kh1_gsmem_frames >= snap_fail_from && kh1_gsmem_frames < snap_fail_to;
}

static void snap_give_up(void) {
    static const char *what[] = { "?", "the palettes' copy", "GS memory's copy", "the texels' copy" };
    kh1_recq_sync();
    if (kh1_pipes_gpu_wait) kh1_pipes_gpu_wait();
    if (!snap_trying) kh1_pipes_snap_fail_frame = kh1_gsmem_frames; /* (the frame they were lost at, while lost) */
    snap_retry_gap = snap_trying && snap_retry_gap ? snap_retry_gap * 2 : KH1_SNAP_RETRY;
    if (snap_retry_gap > KH1_SNAP_RETRY_MAX) snap_retry_gap = KH1_SNAP_RETRY_MAX;
    snap_retry_at = kh1_gsmem_frames + snap_retry_gap;
    printf("kh1-host: pipes: the frame's copy failed (%s: %s, %u KiB asked; snapchunk=%d, %u KiB in chunks) at "
           "the GS worker's frame %u: the GPU frame on the GS worker ", snap_forced_now ? "forced, KH1_HOST_SNAPFAIL" :
           "no memory", what[kh1_pipes_snap_fail & 3],
           kh1_pipes_snap_fail_bytes >> 10, kh1_pipes_snapchunk, kh1_pipes_ck_bytes >> 10, kh1_gsmem_frames);
    if (kh1_pipes_snapback)
        printf("until the copies can be had (the next try at frame %u)%s\n", snap_retry_at, snap_trying ? "; a try failed" : "");
    else
        printf("from now (snapback=0: no tries)\n");
    kh1_pipes_snap = 0;
    kh1_pipes_snap_lost++;
    snap_lost = 1;
    snap_trying = 0;
    snap_kblazy = kh1_gsmem_kblazy; /* (what lz_off turns off, turned on again by a try) */
    snap_texsrc = kh1_gsmem_texsrc;
    snap_forced_now = 0;
    kh1_gsmem_lz_off(); /* 2026-11-07: the GPU frame reads GS memory itself now: every block's bytes there */
}

/* #195: at a frame op's start, the copies tried again once the gap since they were lost has passed.  Nothing runs on
 * the recording or the GPU thread now (each frame op since ran the GPU frame here, after both had ended), so the
 * readers switch to the copies at this frame: GS memory's copy is taken whole of the pages stored since (gsmem.c keeps
 * them marked while no take runs), the texels and palettes are this frame's marks (made either way).  The waiting
 * blocks and the source bindings lz_off turned off come back on.  vitagl.c drops what it keyed on the live model (its
 * loose textures' stamps, upstamp's blocks held) when the readers switch */
static void snap_try(void) {
    if (!snap_lost || !kh1_pipes_snapback || (s32)(kh1_gsmem_frames - snap_retry_at) < 0) return;
    kh1_recq_sync();
    if (kh1_pipes_gpu_wait) kh1_pipes_gpu_wait();
    kh1_gsmem_kblazy = snap_kblazy;
    kh1_gsmem_texsrc = snap_texsrc;
    snap_lost = 0;
    snap_trying = 1;
    kh1_pipes_snap = 1;
}

/* the frame op's end: a try that held (no give-up since snap_try) */
static void snap_tried(void) {
    if (!snap_trying) return;
    snap_trying = 0;
    kh1_pipes_snap_back++;
    printf("kh1-host: pipes: the frame's copies again at the GS worker's frame %u (lost at %u, %u times so far): the GPU "
           "frame on the GPU thread\n", kh1_gsmem_frames, kh1_pipes_snap_fail_frame, kh1_pipes_snap_lost);
    kh1_pipes_snap_fail_frame = 0;
    snap_retry_gap = 0;
}

/* #329 (docs/gs-frame-op.md "The frame copy only where it is read"): config.txt snapoff=, host KH1_HOST_SNAPOFF.
 * 1: GS memory's frame copy takes only the pages the GPU thread's readers can read (gsmem.c kh1_gsmem_snapoff), and a
 * frame op whose take would copy none of them takes none.  The readers' pages: each upload or local copy into a
 * render target's pages (the uploads into targets, vitagl.c / gxm.c pend_add: the recorder's targets as cmdbuf.c
 * tgt_at finds them, their pages taken from the recorder at each frame op, snap_tpg) and each loose texture's (the
 * lookups the texture cache did not keep, tex_lookup).  2: every upload's pages, a target's or not (a wider set, for
 * comparisons).  0: every stored page copied at every frame op that changed one, as before.  -1 (the default): the
 * Vita's main.c sets 1 when gsreadsrc is on, 0 when off; the host takes 1 */
int kh1_pipes_snapoff = -1;
static volatile u8 snap_tpg[512]; /* (pages in a recorder target's range: [FBP, FBP + its pages), as tgt_at reads them) */
/* #513 (docs/gs-worker-ops.md "The upload's pages against the targets'"; config snapbits=, host KH1_HOST_SNAPBITS): 1, the
 * default: an upload's 16 words of pages are tested against snap_tbit, snap_tpg as bits, a word at a time.  0: its 512
 * page bits one by one against snap_tpg, as before.  2: check mode, both, 0's answer taken (kh1_pipes_snapbits_n: [0]
 * compared, [1] not the same, [2] not compared, a frame op was writing the maps).  Both maps have one writer
 * (snap_targets) and only grow, as the recorder's targets do: it drops none, and none gets smaller */
int kh1_pipes_snapbits = 1;
u32 kh1_pipes_snapbits_n[3];
static volatile u32 snap_tbit[16];
static volatile u32 snap_tseq; /* (check mode: odd while snap_targets writes the maps) */
u32 kh1_pipes_snapoff_xfers, kh1_pipes_snapoff_xwant; /* uploads seen, of them wanted (into a target's pages, or all) */
extern int kh1_cmd_tgtpsm; /* #486 (cmdbuf.c) */
void kh1_cmd_rect_pages(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h, u32 *pg);
/* #513: 1 when one of a rectangle's pages (512 bits) is a target's */
static int snap_tbit_any(const u32 *pg) {
    u32 i, any = 0;
    for (i = 0; i < 16; i++) any |= pg[i] & snap_tbit[i];
    return any != 0;
}
static int snap_bits_check(const u32 *pg) { /* (snapbits=2) */
    u32 s = __atomic_load_n(&snap_tseq, __ATOMIC_SEQ_CST);
    int bits = snap_tbit_any(pg), old = 0;
    u32 p;
    for (p = 0; p < 512 && !old; p++) old = (pg[p >> 5] >> (p & 31) & 1) && snap_tpg[p];
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if ((s & 1) || s != snap_tseq) {
        kh1_pipes_snapbits_n[2]++;
        return old;
    }
    kh1_pipes_snapbits_n[0]++;
    if (bits != old) kh1_pipes_snapbits_n[1]++;
    return old;
}
static void snap_want_xfer(u32 dir, u32 bb_lo, u32 bb_hi, u32 pos_lo, u32 pos_hi, u32 reg_lo, u32 reg_hi) {
    u32 bp = bb_hi & 0x3FFF, bw = bb_hi >> 16 & 63, psm = bb_hi >> 24 & 63, dx = pos_hi & 2047, dy = pos_hi >> 16 & 2047;
    u32 w = reg_lo & 0xFFF, h = reg_hi & 0xFFF, p0, p1, p, hit = kh1_pipes_snapoff == 2;
    (void)dir;
    (void)bb_lo;
    (void)pos_lo;
    kh1_pipes_snapoff_xfers++;
    if (!hit && kh1_cmd_tgtpsm) { /* (#486: as cmdbuf.c tgt_at: the pages its own format puts it in) */
        u32 pg[16];
        kh1_cmd_rect_pages(psm, bp, bw, dx, dy, w, h, pg);
        if (kh1_pipes_snapbits == 1) hit = snap_tbit_any(pg); /* #513 */
        else if (kh1_pipes_snapbits) hit = snap_bits_check(pg);
        else for (p = 0; p < 512 && !hit; p++) hit = (pg[p >> 5] >> (p & 31) & 1) && snap_tpg[p];
    } else if (!hit) { /* (tgtpsm=0: CT32 pages of 64 x 32 pixels) */
        u32 bw1 = bw ? bw : 1, w1 = w ? w : 1, h1 = h ? h : 1;
        p0 = bp / 32 + dy / 32 * bw1 + dx / 64;
        p1 = bp / 32 + (dy + h1 - 1) / 32 * bw1 + (dx + w1 - 1) / 64;
        for (p = p0; p <= p1 && p < 512 && !hit; p++) hit = snap_tpg[p];
    }
    if (!hit) return;
    kh1_pipes_snapoff_xwant++;
    kh1_gsmem_snap_want_rect(psm, bp, bw, dx, dy, w, h);
}
/* the recorder's targets' page ranges (the recording side, at its frame op) */
static void snap_targets(void) {
    u32 i, q, f, n, w[16];
    int chk = kh1_pipes_snapbits == 2;
    if (chk) __atomic_store_n(&snap_tseq, snap_tseq + 1, __ATOMIC_SEQ_CST);
    if (chk) __atomic_thread_fence(__ATOMIC_SEQ_CST);
    memset(w, 0, sizeof w);
    for (i = 0; i < rec->ntgt && i < KH1_CMD_TARGETS; i++) {
        f = rec->tgt[i] >> 8 & 0xFFF;
        n = rec->tpages[i];
        n = f + n < 512 ? f + n : 512; /* (its end) */
        for (q = f; q < n; q = (q | 31) + 1) /* #513: the pages of a word at once */
            w[q >> 5] |= ~0u << (q & 31) & (n >= (q | 31) + 1 ? ~0u : (1u << (n & 31)) - 1);
        if (kh1_pipes_snapbits != 1)
            for (q = f; q < n; q++) snap_tpg[q] = 1;
    }
    for (i = 0; i < 16; i++) {
        n = w[i] & ~snap_tbit[i]; /* (new ones: none in most frames) */
        if (!n) continue;
        if (kh1_pipes_snapbits == 1) /* (snap_tpg follows, for tgtpsm=0's look) */
            for (q = 0; q < 32; q++)
                if (n >> q & 1) snap_tpg[i * 32 + q] = 1;
        snap_tbit[i] |= n;
    }
    if (chk) __atomic_store_n(&snap_tseq, snap_tseq + 1, __ATOMIC_SEQ_CST);
}
/* the host's KH1_HOST_SNAPLOG=N: a line every N GS worker frames (#329's counts by route) */
static u32 snap_log_n;
static void snap_log(void) {
    static u32 l[7];
    u32 c[7];
    if (!snap_log_n || kh1_gsmem_frames % snap_log_n) return;
    c[0] = kh1_gsmem_snap_pages;
    c[1] = kh1_gsmem_snap_left;
    c[2] = kh1_gsmem_snap_skips;
    c[3] = kh1_gsmem_snap_reads;
    c[4] = kh1_gsmem_snap_stale;
    c[5] = kh1_pipes_snapoff_xwant;
    c[6] = kh1_pipes_snapoff_xfers;
    printf("kh1-host: snapoff=%d frame %u: %u pages copied, %u left out, %u frame ops without a take; the copy read %u "
           "times, %u on a page left out; %u of %u uploads wanted, %u pages wanted\n", kh1_pipes_snapoff, kh1_gsmem_frames,
           c[0] - l[0], c[1] - l[1], c[2] - l[2], c[3] - l[3], c[4] - l[4], c[5] - l[5], c[6] - l[6], kh1_gsmem_snap_nwant);
    memcpy(l, c, sizeof l);
}

/* 2026-10-31 (docs/vita-build.md "The frame op on the GPU thread"): with the recording on the GPU frame's thread
 * (kh1_recq), the frame op is one more recording op there: the passes (frame_begin), the frame's GPU work (the hook,
 * on the recorder itself: nothing else writes it until the op ends) and the recorder's reset.  The GS worker only
 * copies what the GPU work reads of its own state (GS memory, the texels and palettes the frame's commands name,
 * marked as it handed them on: fr_tex, fr_pal) and goes on; it no longer waits for the frame's recording.  It waits
 * for the last frame op only when it must change those copies.  kh1_pipes_rq_frame 0 (config.txt recframe=0,
 * KH1_HOST_RECFRAME=0) keeps the frame op on the worker */
int kh1_pipes_rq_frame = 1;
static u32 rq_pos;   /* the queue's position after the last frame op put */
static int rq_posted;


/* 2026-11-09 (docs/native-plan.md "Item B", config.txt recthread=1, host KH1_HOST_RECTHREAD=1): with the recording
 * queue on a thread of its own (gsqueue.h kh1_recq_thread) the frame op no longer runs the hook itself.  It copies
 * what the hook reads of the recorder (the commands, passes and targets, the rings' slots and the frame's natvb number:
 * sub) and posts the hook to the GPU frame's thread as a job (w_submit), so the next frame is recorded while this one
 * is submitted; GL is still called on that thread only.  The rings have two slots: the next frame writes the slot the
 * frame before this one was submitted from, so the op first waits for that submit (which also frees sub).  The GS
 * worker's copies (GS memory, texels, palettes) are now read by the submit, so before it changes them the worker waits
 * for the submits of the frame ops put so far (sub_done), not for the ops alone.  Every frame op, its hook run here or
 * posted, counts one submit ended in sub_done. */
/* 2026-11-13 (docs/native-plan.md "Item B again"): the rings have KH1_RING_FRAMES slots (3) and the copy is double
 * (sub[i & 1] for the recording thread's frame op i), so frame op i waits only for the submits up to i - 2 (sub_done
 * at least i - 1): the recording of the next frame and the submit of this one and of the one before may overlap.
 * With two ring slots (KH1_RING_FRAMES 2) it waits for submit i - 1 as before */
static KH1CmdRec *sub_buf[2];
static KH1CmdRec *sub;        /* the copy being filled (sub_take) */
static u32 rf_n;              /* frame ops run by the recording side (r_frame's count) */
static volatile u32 sub_done; /* frame ops whose hook has ended */
static u32 rq_n;              /* frame ops put (the GS worker's count) */
static int th_submitted(u32 op) { return rq_posted && (s32)(__atomic_load_n(&sub_done, __ATOMIC_SEQ_CST) - op) > 0; }
/* the split's times on kh1_vu1_clock (the Vita's watchdog, the host's clock report): the hook (posted or not), the
 * hooks run, the recording thread's waits for the submit before, the worker's waits for the submits before it changes
 * the copies, the recording thread's copies of the frame for the submit (sub_take: ~524 bytes a command) */
volatile u32 kh1_pipes_sub_us, kh1_pipes_sub_n, kh1_pipes_sub_wait_us, kh1_pipes_cp_wait_us, kh1_pipes_sub_copy_us;
static u32 clk(void) { return kh1_vu1_clock ? kh1_vu1_clock() : 0; }

static void sub_ended(u32 t0) {
    kh1_pipes_sub_us += clk() - t0;
    kh1_pipes_sub_n++;
    __atomic_store_n(&sub_done, sub_done + 1, __ATOMIC_SEQ_CST); /* the hook's reads before the count */
}

static int sub_take(u32 i) {
    KH1CmdRec **sp = &sub_buf[KH1_RING_FRAMES > 2 ? i & 1 : 0];
    if (!*sp && !(*sp = (KH1CmdRec *)calloc(1, sizeof **sp))) return -1;
    sub = *sp;
    sub->vring = rec->vring;
    sub->uring = rec->uring;
    sub->ncmd = rec->ncmd;
    sub->npass = rec->npass;
    sub->ntgt = rec->ntgt;
    sub->xseq = rec->xseq;
    sub->b.frames = rec->b.frames;
    sub->frame = rec->frame;
    kh1_cmd_copy_cmds(sub, rec); /* (the commands and their records, cmdptr) */
    memcpy(sub->pass, rec->pass, rec->npass * sizeof rec->pass[0]);
    memcpy(sub->tgt, rec->tgt, sizeof rec->tgt);
    memcpy(sub->tdrawn, rec->tdrawn, sizeof rec->tdrawn);
    memcpy(sub->tpages, rec->tpages, sizeof rec->tpages);
    memcpy(sub->tsw, rec->tsw, sizeof rec->tsw);
    return 0;
}

/* the submit on the GPU frame's thread: the hook on the copy, then (with no GPU renderer fencing them) the frame's
 * cached runs' entries free to go, as vb_frame_done */
static void w_submit(const u32 *a, const u32 *d, u32 n) {
    u32 t0 = clk();
    KH1CmdRec *s = sub_buf[a[1] & 1];
    (void)d;
    (void)n;
    snap_rc = (int)(a[2] & 1); /* (snap2: the frame's copies, GS memory's and the texels' / palettes') */
    kh1_gsmem_snap_select(snap_rc);
    kh1_pipes_job_arg = a[0];
    so_rd = a[3]; /* #424 (srcop) */
    kh1_pipes_frame_hook(s);
    vb_frame_done(s);
    ck_check(snap_rc);
    sub_ended(t0);
}

static void r_frame(const u32 *a, const u32 *d, u32 n) {
    u32 t0 = clk();
    (void)d;
    (void)n;
    frame_begin();
    if (kh1_vu1_clock) kh1_pipes_frame_us[6] += kh1_vu1_clock() - t0;
    if (kh1_recq_thread && kh1_pipes_gpu_put && kh1_pipes_gpu_wait) {
        u32 i = rf_n++, b[4];
        t0 = clk();
        /* the submits done with this copy (sub[i & 1]) and with the ring slot the next frame writes: with three slots
         * every submit up to i - 2, with two every one before (i - 1) */
        if (KH1_RING_FRAMES > 2) {
            if (i >= 1) kh1_q_wait_count(&sub_done, i - 1);
        } else
            kh1_pipes_gpu_wait();
        kh1_pipes_sub_wait_us += clk() - t0;
        t0 = clk();
        if (!sub_take(i)) {
            kh1_pipes_sub_copy_us += clk() - t0;
            b[0] = a[0];
            b[1] = KH1_RING_FRAMES > 2 ? i & 1 : 0;
            b[2] = a[1]; /* (snap2: the copy rq_frame wrote for this frame) */
            b[3] = so_last; /* #424 (srcop: the consumer's fills of this frame) */
            kh1_pipes_gpu_put(w_submit, b, 4);
            kh1_cmd_reset_frame(rec);
            return;
        }
        kh1_pipes_gpu_wait(); /* (no copy: every submit posted ends before the hook runs here) */
    } else if (kh1_recq_thread)
        rf_n++;
    t0 = clk();
    snap_rc = (int)(a[1] & 1);
    kh1_gsmem_snap_select(snap_rc);
    kh1_pipes_job_arg = a[0];
    so_rd = so_last; /* #424 (srcop) */
    kh1_pipes_frame_hook(rec);
    vb_frame_done(rec);
    ck_check(snap_rc);
    sub_ended(t0);
    kh1_cmd_reset_frame(rec);
}

/* the copies of the marked entries (snap_frame's, from the marks) */
static int snap_marked(void) {
    u32 i;
    if (!snap_pal && !(snap_pal = (u32 (*)[256])malloc(KH1_PALCACHE_SLOTS * 1024))) {
        kh1_pipes_snap_fail = 1;
        kh1_pipes_snap_fail_bytes = KH1_PALCACHE_SLOTS * 1024;
        return -1;
    }
    if (kh1_gsmem_snap_take_into(snap_c) < 0) {
        kh1_pipes_snap_fail = 2;
        kh1_pipes_snap_fail_bytes = 0;
        return -1;
    }
    memset(snap_hastex, 0, sizeof snap_hastex);
    memset(snap_haspal, 0, sizeof snap_haspal);
    for (i = 0; i < KH1_TEXCACHE_SLOTS; i++)
        if (fr_tex[i] && tex_ok && tex->slot[i].tex) snap_hastex[i] = 1;
    if (snap_texels()) return -1;
    for (i = 0; i < KH1_PALCACHE_SLOTS; i++)
        if (fr_pal[i]) {
            memcpy(snap_pal[i], pal->slot[i].col, 1024);
            snap_haspal[i] = 1;
        }
    return 0;
}

/* the frame op as a recording op; 0 when put, -1 when a copy failed (the frame op then stays on the worker) */
static s32 snap_use[2] = { -1, -1 }; /* (snap2) the last frame op (rq_n) whose submit reads each copy */
static int rq_frame(void) {
    u32 a[2];
    int two = kh1_gsmem_snap2 && kh1_recq_thread, copy;
    a[0] = kh1_pipes_frame_arg;
    /* the copies change only when the frame wrote GS memory or decoded or filled an entry: else the op reads the
     * copies the last one does (the Dive's every other frame: nothing drawn) and nothing waits */
    if (kh1_gsmem_snapoff) { /* #329: the take's GS memory half now; a take only when a reader can see what it copies */
        if (fr_marks || snap_trying || kh1_gsmem_snap_changed()) kh1_gsmem_snap_flush();
        copy = fr_marks || snap_trying || kh1_gsmem_snap_need(two ? snap_c ^ 1 : 0);
    } else
        copy = fr_marks || !kh1_gsmem_snap_same() || snap_trying; /* (#195: a try's frame takes the copies whatever: the
                                                                    * copy the last op read predates the live frames) */
    pr_mark(KH1_REST_CHECK);
    if (copy) {
        if (two) { /* 2026-11-14 (snap2): the other copy, once the submit that last read it has ended */
            u32 t0 = clk();
            snap_c ^= 1;
            if (snap_use[snap_c] >= 0) kh1_q_wait_count(&sub_done, (u32)snap_use[snap_c] + 1);
            kh1_pipes_cp_wait_us += clk() - t0;
        } else {
            snap_c = 0;
            if (rq_posted) kh1_recq_wait(rq_pos); /* the last frame op is done with the copies */
            if (rq_posted && kh1_recq_thread) { /* item B: and its submit, posted to the GPU thread */
                u32 t0 = clk();
                kh1_q_wait_count(&sub_done, rq_n);
                kh1_pipes_cp_wait_us += clk() - t0;
            }
        }
        pf_mark(3);
        if (snap_marked()) {
            if (two) snap_c ^= 1; /* (2026-11-16: the copy the last frame op reads stays the current one) */
            snap_give_up();
            return -1;
        }
        pf_mark(4);
    } else if (kh1_gsmem_snapoff)
        kh1_gsmem_snap_skip(); /* #329 */
    memset(fr_tex, 0, sizeof fr_tex);
    memset(fr_pal, 0, sizeof fr_pal);
    fr_marks = 0;
    a[1] = (u32)snap_c;
    snap_use[snap_c] = (s32)rq_n; /* (this frame op's submit reads copy snap_c) */
    kh1_recq_put(r_frame, a, 2, 0, 0);
    rq_pos = kh1_recq_pos();
    rq_posted = 1;
    rq_n++;
    kh1_recq_flush(); /* to the thread now (and the next frame op never joins this one) */
    pr_mark(KH1_REST_RECQ);
    /* frame_end's worker side: the caches are the worker's */
    kh1_palcache_frame(pal);
    if (tex_ok) {
        st_share(); /* #511 */
        kh1_texcache_frame(tex);
    }
    tex_look = pal_look = 1;
    tl_why = TL_FRAME;
    pc_ok = 0;
    lt_ok = 0; /* the frame's first lookup marks its entry the frame's (kh1_texcache_get) */
    pr_mark(KH1_REST_END);
    pf_mark(5);
    return 0;
}

static void frame_op(void);
#ifndef __vita__
int atexit(void (*)(void));
static void rs_report(void) { /* (#405: the host's line at the end) */
    static const char *nm[4] = { "other", "w_grec", "w_ppp", "w_block" };
    int k;
    printf("kh1-host: rpsrc=%d: %u CLUT loads left out by their source key that the stamps would have looked up; "
           "check: %u both, %u the source key only (%u of them not left out in full), %u the stamps only\n",
           kh1_pipes_rpsrc, kh1_pipes_rs_n[0], kh1_pipes_rs_n[1], kh1_pipes_rs_n[2], kh1_pipes_rs_n[4], kh1_pipes_rs_n[3]);
    printf("kh1-host: clutmm=%d: %u CLUT loads answered by a kept slot, %u no entry, %u slot not held, %u no source key; "
           "%u answers kept; check: %u compared, %u differ (%u ids); %u taken across a new conversion, %u no entry with "
           "another key kept\n", kh1_pipes_clutmm, kh1_pipes_mm_n[0], kh1_pipes_mm_n[1], kh1_pipes_mm_n[2],
           kh1_pipes_mm_n[6], kh1_pipes_mm_n[5], kh1_pipes_mm_n[3], kh1_pipes_mm_n[4], kh1_pipes_mm_n[9], kh1_pipes_mm_n[8],
           kh1_pipes_mm_n[7]); /* #415 */
    printf("kh1-host: %s\n", kh1_pipes_so_line()); /* #424 */
    printf("kh1-host: %s\n", kh1_pipes_pk_line()); /* #459 */
    printf("kh1-host: %s\n", kh1_pipes_st_line()); /* #432 */
    printf("kh1-host: %s\n", kh1_pipes_th_line()); /* #517 */
    for (k = 0; kh1_pipes_lkop && k < 4; k++) {
        const u32 *r = kh1_pipes_lk_rw[k];
        printf("kh1-host: lkop=%d %s memo: %u taken, %u off, %u none kept, %u T1, %u TEX0, %u TEXA, %u bound moved, "
               "%u slot, %u palette use, %u palette frame, %u source key, %u stamps\n", kh1_pipes_lkop, nm[k], r[0], r[1],
               r[2], r[3], r[4], r[5], r[6], r[7], r[8], r[9], r[10], r[11]);
    }
    if (kh1_pipes_lkop >= 2) nk_report("the end"); /* #406 */
}
#endif
void kh1_pipes_frame(void) {
    static int once;
    kh1_gsmem_frames++; /* 0.0.64 (gsmem.c imgtrust): the GS worker's frames */
    /* #471: the count is out before anything the next frame changes in the caches (cmdbuf.c atf_worker_here reads it after
     * their entries, behind a barrier of its own).  The queue's stores order it too today; this does not lean on them */
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (!once) { /* #195: the old form of snapback=0 (snapchunk= plus 10, #204) and the host's test hook */
        const char *e = getenv("KH1_HOST_SNAPFAIL");
        once = 1;
        if (kh1_pipes_snapchunk >= 10) {
            kh1_pipes_snapback = 0;
            kh1_pipes_snapchunk %= 10;
        }
        if (e) {
            char *t;
            snap_fail_from = (u32)strtoul(e, &t, 0);
            snap_fail_to = snap_fail_from + (*t == ':' ? (u32)strtoul(t + 1, 0, 0) : 1);
        }
        if ((e = getenv("KH1_HOST_SNAPOFF")) != 0) kh1_pipes_snapoff = (int)strtoul(e, 0, 0); /* #329 */
        if (kh1_pipes_snapoff < 0) kh1_pipes_snapoff = 1;
        kh1_gsmem_snapoff = kh1_pipes_snapoff != 0;
        if ((e = getenv("KH1_HOST_SNAPBITS")) != 0) kh1_pipes_snapbits = (int)strtoul(e, 0, 0); /* #513 */
        if ((e = getenv("KH1_HOST_SNAPLOG")) != 0) snap_log_n = (u32)strtoul(e, 0, 0);
        if ((e = getenv("KH1_HOST_RPSRC")) != 0) kh1_pipes_rpsrc = (int)strtoul(e, 0, 0); /* #405 */
        if ((e = getenv("KH1_HOST_CLUTMM")) != 0) kh1_pipes_clutmm = (int)strtoul(e, 0, 0); /* #415 */
        if ((e = getenv("KH1_HOST_CLUTMMN")) != 0) kh1_pipes_clutmmn = (int)strtoul(e, 0, 0);
        if ((e = getenv("KH1_HOST_PALSRC")) != 0) kh1_pipes_palsrc = (int)strtoul(e, 0, 0); /* #459 */
        if ((e = getenv("KH1_HOST_PALHOLD")) != 0) kh1_pipes_palhold = (int)strtoul(e, 0, 0);
#ifndef __vita__
        if (getenv("KH1_HOST_RPSRC") || getenv("KH1_HOST_LKOP") || getenv("KH1_HOST_CLUTMM") || getenv("KH1_HOST_SRCOP") ||
            getenv("KH1_HOST_SRCTEX") || getenv("KH1_HOST_TEXTHIN") || getenv("KH1_HOST_PALSRC") || getenv("KH1_HOST_PALHOLD"))
            atexit(rs_report);
#endif
    }
    if (kh1_pipes_lkop >= 2 && kh1_gsmem_frames % NK_EVERY == 0) nk_report("so far"); /* #406 */
    if (st_on) st_drain(); /* #432 (srctex): the kept copies the consumer is done with */
    oc_ok = 0; /* the next frame's first CLUT load is sent (on_clut) */
    cb_put = 0; /* (clutbound: and its first bound one too) */
    pf_mark(-1);
    nat_flush();
    if (th_tn) th_end(); /* #517: the refused textures' pages, as the frame copy takes them */
    pf_mark(0);
    snap_try();
    frame_op();
    snap_tried();
    snap_log();
}

static void frame_op(void) {
    int posted = 0;
    if (kh1_pipes_rq_frame && kh1_pipes_snap && kh1_recq_on && kh1_pipes_frame_hook && rec && !rq_frame()) return;
    memset(fr_tex, 0, sizeof fr_tex);
    memset(fr_pal, 0, sizeof fr_pal);
    fr_marks = 0;
    kh1_recq_sync(); /* session 146: the frame's recording done */
    if (kh1_recq_thread && kh1_pipes_gpu_wait) kh1_pipes_gpu_wait(); /* item B: and a submit it posted (the hook below) */
    pf_mark(1);
    frame_begin();
    pf_mark(2);
    if (kh1_pipes_frame_hook && kh1_pipes_snap) {
        u32 a = kh1_pipes_frame_arg, wa[2];
        wa[0] = a;
        wa[1] = so_last; /* #424 (srcop: w_hook's fills' copy) */
        if (kh1_pipes_gpu_put && !snap_trying && empty_frame() && (snap_empty || (snap_empty = (KH1CmdRec *)calloc(1, sizeof *snap_empty)))) {
            if (empty_posted && kh1_pipes_gpu_wait) kh1_pipes_gpu_wait(); /* its copy is about to change */
            empty_posted = 1;
            snap_empty->vring = rec->vring;
            snap_empty->uring = rec->uring;
            snap_empty->ncmd = snap_empty->npass = 0;
            snap_empty->ntgt = rec->ntgt;
            snap_empty->xseq = rec->xseq; /* #430: runs whose state draws nothing leave a number and no command */
            memcpy(snap_empty->tgt, rec->tgt, sizeof rec->tgt);
            kh1_pipes_gpu_put(w_hook_empty, &a, 1);
            pr_mark(KH1_REST_POST);
            frame_end(1);
            pr_mark(KH1_REST_END);
            return;
        }
        if (kh1_pipes_gpu_wait) kh1_pipes_gpu_wait(); /* the last frame's hook is done with the copies */
        pf_mark(3);
        empty_posted = 0;
        if (snap_frame()) {
            snap_give_up();
            pf_mark(3);
            kh1_pipes_job_arg = a;
            so_rd = so_last; /* #424 (srcop) */
            kh1_pipes_frame_hook(rec);
            kh1_pipes_rest_frames++;
            pr_mark(KH1_REST_WORKER);
        } else if (kh1_pipes_gpu_put) {
            pf_mark(4);
            kh1_pipes_gpu_put(w_hook, wa, 2);
            posted = 1;
            pr_mark(KH1_REST_POST);
        } else {
            pf_mark(4);
            w_hook(wa, 0, 0);
            kh1_pipes_rest_frames++;
            pr_mark(KH1_REST_WORKER);
        }
    } else if (kh1_pipes_frame_hook) {
        kh1_pipes_job_arg = kh1_pipes_frame_arg;
        so_rd = so_last; /* #424 (srcop) */
        kh1_pipes_frame_hook(rec);
        kh1_pipes_rest_frames++;
        pr_mark(KH1_REST_WORKER);
    }
    frame_end(posted);
    pr_mark(KH1_REST_END);
    pf_mark(5);
}

void kh1_pipes_draw(const KH1GsDraw *g) {
    KH1DrawRegs r;
    KH1DrawState d;
    r.prim = g->prim;
    r.frame_lo = g->ctx.frame.lo;
    r.frame_hi = g->ctx.frame.hi;
    r.zbuf_lo = g->ctx.zbuf.lo;
    r.zbuf_hi = g->ctx.zbuf.hi;
    r.test_lo = g->ctx.test.lo;
    r.alpha_lo = g->ctx.alpha.lo;
    r.alpha_hi = g->ctx.alpha.hi;
    r.tex0_lo = g->ctx.tex0.lo;
    r.tex0_hi = g->ctx.tex0.hi;
    r.tex1_lo = g->ctx.tex1.lo;
    r.tex1_hi = g->ctx.tex1.hi;
    r.clamp_lo = g->ctx.clamp.lo;
    r.clamp_hi = g->ctx.clamp.hi;
    r.fogcol = g->fogcol.lo;
    r.texa_lo = g->texa.lo;
    r.texa_hi = g->texa.hi;
    kh1_drawstate_of(&r, &d);
    kh1_pipeset_add(&set, &d);
    draws_seen += g->draws;
}

/* gsmem.c's render targets as port targets (an "OTHER" or an unknown depth buffer is a new kind) */
static void report_targets(void) {
    static const char *names[] = { "display", "Z area as colour", "movie frame", "3D target", "slot capture",
                                   "off-screen buffer", "CLUT pass", "OTHER" };
    static KH1GsTarget t[32];
    int n = kh1_gsmem_targets(t, 32), i;
    for (i = 0; i < n && i < 32; i++) {
        const char *what;
        if (t[i].psm >= 0x30)
            what = t[i].bp == 0xE00 && t[i].psm == 0x31 ? "the main depth" : t[i].bp == 0x3800 && t[i].psm == 0x3A
                   ? "the shadow depth" : t[i].bp == 0x3000 && t[i].psm == 0x31 ? "the talking heads' depth"
                   : "an UNKNOWN depth buffer";
        else
            what = names[kh1_target_id(t[i].bp / 32, t[i].bw, t[i].psm)];
        printf("kh1-host:   port target %d bp %04x bw %u psm %02x: %s\n", i + 1, t[i].bp, t[i].bw, t[i].psm, what);
    }
}

/* session 126: the recorder's totals (cmdbuf.h): commands, the passes' load / store needs */
static void report_cmds(void) {
    const KH1CmdCount *t = &rec->total;
    u32 i;
    kh1_cmd_finish(rec);
    printf("kh1-host: commands: %u frames, %u render passes, %u commands (a frame at most %u passes, %u commands; %u held "
           "by a column group at once), %u lost; %u passes joined the scene before them (only the depth binding "
           "differed)\n", t->frames, t->passes, t->cmds, t->max_passes, t->max_cmds, t->held_max, t->lost, t->depth_joins);
    printf("kh1-host:   passes: %u load, %u don't care (%u cleared by their leading sprites); %u store (%u sampled later, %u "
           "drawn again, %u read next frame, %u display), %u discard, %u open at the end; %u commands sample their own "
           "target\n", t->loads, t->dont_care, t->cleared, t->stores, t->why[0], t->why[1], t->why[2], t->why[3], t->discards,
           t->open, t->feedback);
    printf("kh1-host:   depth: %u passes with a depth buffer, %u load, %u store, %u discard, %u open at the end\n",
           t->dpasses, t->dloads, t->dstores, t->ddiscards, t->dopen);
    /* session 127: the transfers between the draws */
    printf("kh1-host:   transfers: %u uploads, %u copies, %u CLUT loads (%u palette fills), %u texture decodes (%u texels); "
           "%u read a render target, %u write one; %u scenes split by a transfer on their own target, %u uploads into "
           "another target inside a scene; %u times passes drawn ahead of a scene they split\n", t->uploads, t->copies,
           t->cluts, t->pal_fills, t->textures, t->texels, t->tgt_reads, t->tgt_writes, t->splits, t->xfer_joins, t->hoists);
    {   /* session 128: the GXM calls (include/platform/gxmrec.h) */
        const KH1GxmCount *g = &gxm->total;
        printf("kh1-host:   gxm: %u frames, %u calls (a frame at most %u, %u scenes), %u scenes (%u load, %u store), %u draws, "
               "%u program sets, %u texture sets, %u region sets; %u texture uploads, %u palette fills, %u palette "
               "read-backs, %u target uploads, %u blits; %u lost\n", g->frames, g->calls, gxm_max_calls, gxm_max_scenes,
               g->scenes, g->loads, g->stores, g->draws, g->programs, g->textures, g->regions, g->tex_uploads, g->pal_fills,
               g->pal_readbacks, g->target_uploads, g->blits, g->lost);
    }
    if (kh1_pipes_nat_draws) /* 2026-11-01: the native runs, and those joined into the draw before them (cmdbuf.c nat_join) */
        printf("kh1-host:   native: %u runs drawn, %u triangles; natjoin=%d: %u runs joined into the draw before; not "
               "joined: %u after another command, %u another cull mode or vertex kind, %u another state or texture, %u no "
               "room\n", kh1_pipes_nat_draws, kh1_pipes_nat_tris, kh1_cmd_natjoin, kh1_cmd_nat_joins, kh1_cmd_nat_nojoin[0],
               kh1_cmd_nat_nojoin[1], kh1_cmd_nat_nojoin[2], kh1_cmd_nat_nojoin[3]);
    for (i = 0; i < nseq; i++) printf("kh1-host:   pass list %u: %u frames\n", i + 1, seq_frames[i]);
}

static void report_batches(void) {
    const KH1BatchCount *t = &batcher.total, *m = &batcher.max;
    u32 f = batcher.frames ? batcher.frames : 1;
    if (!batcher.frames) return;
    printf("kh1-host: batches: %u frames, %u batches, %u draw calls, %u primitives, %u GPU vertices (%u KB); a frame "
           "%.1f / %.1f draw calls / %.1f primitives on average, at most %u batches / %u draw calls / %u primitives / %u "
           "vertices\n", batcher.frames, t->batches, t->draws, t->prims, t->verts, (u32)((t->verts * 32ull + 1023) / 1024),
           (double)t->batches / f, (double)t->draws / f, (double)t->prims / f, m->batches, m->draws, m->prims, m->verts);
    printf("kh1-host:   batches opened by: %u render passes, %u pipelines, %u textures, %u uniforms, %u scissors, %u "
           "transfers (a frame at most %u passes, %u pipelines, %u textures)\n", t->passes, t->pipes, t->textures,
           t->uniforms, t->scissors, t->breaks, m->passes, m->pipes, m->textures);
    printf("kh1-host:   column groups: %u columns merged, %u primitives absorbed (a frame at most %u)\n", t->columns,
           t->merged, m->merged);
    /* session 125: the most a frame wrote against include/platform/ring.h's per-frame sizes */
    printf("kh1-host:   ring: a frame at most %u of %u vertex bytes, %u of %u uniform bytes\n",
           kh1_ring_vertex_bytes(m->verts), KH1_RING_VERTEX_BYTES, kh1_ring_uniform_bytes(m->batches, m->passes),
           KH1_RING_UNIFORM_BYTES);
}

/* session 127: the run's shaders as Cg (shadergen.h): counted, and with KH1_HOST_SHADERS=DIR written there as
 * frag_N.cg (the pipe set's fragment shaders in order) and vert_N.cg (vertex.h's variant numbers) */
typedef struct _IO_FILE FILE;
FILE *fopen(const char *, const char *);
int fclose(FILE *);
__SIZE_TYPE__ fwrite(const void *, __SIZE_TYPE__, __SIZE_TYPE__, FILE *);
int sprintf(char *, const char *, ...);

static void put_file(const char *dir, const char *name, u32 n, const char *text, u32 len) {
    char path[512];
    FILE *f;
    sprintf(path, "%.400s/%s_%u.cg", dir, name, n);
    f = fopen(path, "w");
    if (!f) return;
    fwrite(text, 1, len, f);
    fclose(f);
}

static void report_shaders(u32 vmask) {
    static char text[KH1_SHADER_TEXT];
    const char *dir = getenv("KH1_HOST_SHADERS");
    u32 i, gen = 0, not_gen = 0, len, most = 0;
    for (i = 0; i < set.nshader; i++) {
        len = kh1_shader_frag_cg(&set.shader[i], text, sizeof text);
        if (!len) { not_gen++; continue; }
        gen++;
        if (len > most) most = len;
        if (dir && *dir) put_file(dir, "frag", i + 1, text, len);
    }
    for (i = 0; i < 7; i++)
        if (vmask >> i & 1 && dir && *dir && (len = kh1_shader_vert_cg(i, text, sizeof text)) != 0) put_file(dir, "vert", i, text, len);
    printf("kh1-host:   Cg: %u fragment shaders generated (at most %u bytes), %u not (a frame read or the sampler's own "
           "taps)%s\n", gen, most, not_gen, dir && *dir ? ", written with the vertex shaders to KH1_HOST_SHADERS" : "");
}

void kh1_pipes_report(void) {
    u32 i, vmask, nv;
    nat_flush();
    kh1_recq_sync();
    if (rec) {
        if (batcher.frame.prims) {
            kh1_pipes_frame(); /* the last frame's primitives */
            kh1_recq_sync();   /* on the GPU thread with kh1_pipes_rq_frame */
        }
        if (kh1_pipes_ck_allocs || kh1_pipes_snap_fail) /* #182 */
            printf("kh1-host: snapchunk=%d: %u KiB in the texels' chunks, %u allocated, %u freed; %u entries checked, %u "
                   "changed; %u frames' GPU work on the GS worker; the copies %s\n", kh1_pipes_snapchunk,
                   kh1_pipes_ck_bytes >> 10, kh1_pipes_ck_allocs, kh1_pipes_ck_frees, kh1_pipes_ck_checked,
                   kh1_pipes_ck_bad, kh1_pipes_rest_frames, !kh1_pipes_snap_lost ? "kept" : kh1_pipes_snap_fail_frame ? "given up" : "back");
        printf("kh1-host: snapoff=%d: GS memory's frame copy took %u pages, left out %u, %u frame ops without a take; the "
               "copy read %u times, %u on a page left out; %u of %u uploads wanted, %u pages wanted\n", kh1_pipes_snapoff,
               kh1_gsmem_snap_pages, kh1_gsmem_snap_left, kh1_gsmem_snap_skips, kh1_gsmem_snap_reads,
               kh1_gsmem_snap_stale, kh1_pipes_snapoff_xwant, kh1_pipes_snapoff_xfers, kh1_gsmem_snap_nwant); /* #329 */
        printf("kh1-host: snapbits=%d: check: %u uploads' pages compared, %u differ, %u not compared (the targets' pages "
               "were being written)\n", kh1_pipes_snapbits, kh1_pipes_snapbits_n[0], kh1_pipes_snapbits_n[1],
               kh1_pipes_snapbits_n[2]); /* #513 */
        if (kh1_pipes_snap_lost) /* #195 */
            printf("kh1-host: the frame's copies given up %u times, taken up again %u times (snapback %d)\n",
                   kh1_pipes_snap_lost, kh1_pipes_snap_back, kh1_pipes_snapback);
        report_batches();
        if (batcher.frames) report_cmds();
    }
    if (!set.states) return;
    printf("kh1-host: pipelines: %u draw states over the sends (%u primitives, %u draw nothing), %u GPU pipelines, %u fragment "
           "shaders, %u samplers%s\n", set.states, draws_seen, set.empty, set.npipe, set.nshader, set.nsampler,
           set.lost ? " (some past the table)" : "");
    for (i = 0; i < set.npipe; i++)
        printf("kh1-host:   pipe %u: %s (%u states)\n", i + 1, kh1_pipekey_str(&set.pipe[i]), set.pipe_uses[i]);
    /* session 124: the vertex shaders those pipelines use (include/platform/vertex.h) */
    nv = kh1_vertex_variants(&set, &vmask);
    printf("kh1-host:   %u vertex shaders:", nv);
    for (i = 0; i < 7; i++)
        if (vmask >> i & 1) printf(" [%s]", kh1_vertkey_str(i));
    printf("\n");
    report_shaders(vmask);
    report_targets();
}
