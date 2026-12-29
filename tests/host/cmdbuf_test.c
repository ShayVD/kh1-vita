/* The command recorder (host/port/cmdbuf.c, renderer-spec 4.13 "Session 126", vita-port-plan 5.1bn), fed GS
 * writes through host/null/gsregs.c and host/null/pipes.c's kick hook the way a KH1_HOST_TRACE=5 run is, with
 * made-up packets and texels (no game data): tests/port_selftest.sh builds it with gcc -m32 when that works.  A
 * frame's commands are replayed through a GPU-style software rasteriser (pixel centres, the top-left rule,
 * the nearest texel, blend.h's GPU blend) and the pixels compared:
 *
 *   columns   8 columns of 16 pixels, each an opaque copy and an additive one (DECAL, texel alpha 0x40 ..
 *             0x80) of a 64 x 64 texture over the 128 x 32 corner of the 3D target: 2 commands with the
 *             union scissor and 12 vertices; the same RGB as host/null/gsmem.c's sprites under each
 *             column's SCISSOR.  While the group is open its commands are held (kh1_cmd_ready).
 *   partial   column 4's additive copy moved: the recorder appends the replayed column; still the same
 *             pixels as gsmem.c's.
 *   bevel     a flat TRISTRIP drawn twice over one band with ALPHA_1 written between pairs of kicks
 *             (additive / subtractive, As 0x90): 16 triangles in 6 commands; the commands replayed in order give the same RGB as
 *             each primitive drawn in the GS's order with the GS's blend (blend.h kh1_blend_gs).
 *   passes    a recorder fed directly over three frames: a 3D target cleared by an opaque full sprite
 *             (DONT_CARE, Z cleared), a slot capture sampling it (STORE: sampled), the display sampling the
 *             capture (STORE: display), the 3D target again (LOAD: the first pass STORE: redrawn; its Z
 *             tested: depth STORE).  Frame 2 clears the 3D target first: frame 1's last 3D pass DISCARD.
 *             Frame 3 samples the 3D target before drawing it: frame 2's last pass STORE (next frame).
 *             Frame 4: 16 full-screen sprites under 32-pixel column scissors clear the target (the game's
 *             strips; one command after the column group), 15 of them do not.
 *   gxm       (session 128) columns, partial and transfers again, each frame walked by host/port/gxmrec.c into
 *             GXM calls and only the calls replayed (programs from the frame's pipeline table, uniforms read
 *             from the ring at SET_UNIFORMS, textures and palettes by slot, target uploads and the CLUT
 *             read-back): the same pixels; a DONT_CARE scene that is cleared starts from garbage, a DISCARD
 *             scene ends in garbage, and that still gives the same pixels.
 *   date      (session 129) DATE (DATM 1, brightfade's form) on two overlapping flat sprites over a target whose
 *             alpha bit 7 is striped: the first writes alpha 0, so the second must skip the overlap's marked
 *             pixels.  Replayed from the GXM calls with a stencil buffer that starts as garbage (all 1): each
 *             sprite a command of its own, its clear and set-up over its own vertices, then the draw; the same
 *             RGB and alpha bit 7 as the GS's DATE (gsmem.c's copy, then the rule applied sprite by sprite in the
 *             GS's order).  Without the clear the replay differs (the check sees it).
 *   tgtstates (#563, #564) draws that sample a target, each through its own generated shader (kh1_shader_run) and
 *             blend, against the GS's steps: the states the recorder tells apart, the Gummi ship's talking heads
 *             among them, then 4,000 made-up ones.  An ordinary texture's alpha is left as it is.
 *   datepass  (#563) a DATE sprite over the whole target, first in its frame, is no clear: what it leaves where DATE
 *             fails (colour, depth) is loaded.
 *   clutanim  (issue 413) a room's palettes in the pages the texture animations draw into, still ones beside
 *             cross-faded ones: every palette a draw binds is the GS's, with no pass on the GPU and none read back
 *             (clutcpu=1; transfers and gxm keep the pass and its read-back, clutcpu=0). */
#include "common.h"
#include "../../host/null/gsregs.h"
#include "../../host/null/gsmem.h"
#include "platform/cmdbuf.h"
#include "platform/canvas.h"
#include "platform/palcache.h"
#include "platform/texcache.h"
#include "platform/gxmrec.h"
#include "platform/natdraw.h"
#include "platform/shadergen.h"
#include "platform/texfunc.h"
#include "platform/atest.h"

int printf(const char *, ...);
void *memset(void *, int, __SIZE_TYPE__);
void *memcpy(void *, const void *, __SIZE_TYPE__);

void kh1_pipes_prim(u32 prim, const KH1GsVert *v, u32 n, u32 state);
void kh1_pipes_frame(void);
extern void (*kh1_pipes_frame_hook)(const KH1CmdRec *r);
const KH1CmdRec *kh1_pipes_recorder(void);
const KH1PalCache *kh1_pipes_palcache(void);
const KH1TexCache *kh1_pipes_texcache(void);
extern int kh1_gs_clutcpu; /* issue 413 (gsregs.c) */
extern u32 kh1_gs_clutcpu_n[2];

static int fails, checks;
extern int kh1_cmd_tgtedge;          /* #534: cmdbuf.c */
extern volatile u32 kh1_cmd_tgtedge_n;
#define CHECK(name, cond) do { checks++; if (!(cond)) { printf("cmdbuf_test: %s\n", name); fails++; } } while (0)

static u32 x16(s32 px) { return (u32)(0x7000 + px * 16) & 0xFFFF; }
#define W kh1_gs_write
#define IW 128
#define IH 32
#define TBP 0x2000

/* ---- a GPU's rasteriser over a frame's commands ---- */
static u32 img[IH][IW]; /* RGBA8, alpha on the 0x80 scale (blend.h) */

static int edge_in(f32 ax, f32 ay, f32 bx, f32 by, f32 px, f32 py, int ccw, f32 *e) {
    f32 v;
    if (!ccw) { f32 t = ax; ax = bx; bx = t; t = ay; ay = by; by = t; }
    v = (bx - ax) * (py - ay) - (by - ay) * (px - ax);
    *e = ccw ? v : -v;
    if (v > 0) return 1;
    if (v < 0) return 0;
    return (by - ay) < 0 || ((by - ay) == 0 && (bx - ax) > 0); /* top-left edges keep their pixels */
}

/* session 127: the image a replayed draw writes and its texture fetch (by default img and texel) */
static u32 *rt_img = &img[0][0];
static s32 rt_w = IW, rt_h = IH;
static u32 texel(f32 s, f32 t);
static u32 (*fetch)(f32 s, f32 t) = texel;
#define PX(x, y) rt_img[(y) * rt_w + (x)]

static u32 texel(f32 s, f32 t) {
    s32 tx = (s32)(s * 64 + 0x10000) - 0x10000, ty = (s32)(t * 64 + 0x10000) - 0x10000;
    if (tx < 0) tx = 0;
    if (tx > 63) tx = 63;
    if (ty < 0) ty = 0;
    if (ty > 63) ty = 63;
    return kh1_gsmem_read_pixel(KH1_PSMCT32, TBP, 1, (u32)tx, (u32)ty);
}

/* session 129: the stencil a replayed GXM draw tests or writes (img only): tri_stencil 0 none, 1 draw where it is 1,
 * 2 the DATE set-up (1 where the target's alpha is DATM: tri_datm), 3 the clear (0) */
static u8 stn[IH][IW];
static int tri_stencil, tri_datm;
static u32 tri_date;        /* 2026-12-29 (#563): the pipeline's shader tests DATE itself (drawstate.h KH1_DATE_*), 0 none */
/* 2026-12-29 (#563): the depth buffer of a scene that binds the talking heads' (0: the scene has none), the pipeline's compare
 * and write */
#define HW 128
static f32 zimg[HW][HW], *rt_z;
static u32 tri_ztest, tri_zwrite;

/* one triangle into img under the scissor; blend: 0 the GPU's blend.h state st, 1 the GS's formula (alpha) */
static void tri(const KH1GpuVert *a, const KH1GpuVert *b, const KH1GpuVert *c, s32 sx0, s32 sy0, s32 sx1, s32 sy1,
                int tex, const KH1BlendState *st, int gs, u32 alpha_lo) {
    f32 area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
    int ccw = area > 0;
    s32 x, y;
    if (area == 0) return;
    if (area < 0) area = -area;
    if (sx0 < 0) sx0 = 0;
    if (sy0 < 0) sy0 = 0;
    if (sx1 > rt_w) sx1 = rt_w;
    if (sy1 > rt_h) sy1 = rt_h;
    for (y = sy0; y < sy1; y++)
        for (x = sx0; x < sx1; x++) {
            f32 px = x + 0.5f, py = y + 0.5f, e0, e1, e2, l0, l1, l2;
            u32 cs, d = PX(x, y);
            if (!edge_in(b->x, b->y, c->x, c->y, px, py, ccw, &e0) || !edge_in(c->x, c->y, a->x, a->y, px, py, ccw, &e1) ||
                !edge_in(a->x, a->y, b->x, b->y, px, py, ccw, &e2))
                continue;
            if (tri_stencil == 3) { stn[y][x] = 0; continue; }
            if (tri_stencil == 2) {
                KH1AtestState as;
                memset(&as, 0, sizeof as);
                as.date = 1;
                as.datm = (u8)tri_datm;
                if (kh1_atest_date_mark(&as, d >> 24)) stn[y][x] = 1;
                continue;
            }
            if (tri_stencil == 1 && stn[y][x] != 1) continue;
            if (tri_date) { /* the pixel as it is now: the draws, and the primitives of one, in order */
                KH1AtestState as;
                memset(&as, 0, sizeof as);
                as.date = 1;
                as.datm = tri_date == KH1_DATE_ONE;
                if (!kh1_atest_date_mark(&as, d >> 24)) continue;
            }
            l0 = e0 / area;
            l1 = e1 / area;
            l2 = e2 / area;
            if (rt_z) {
                f32 z = a->z == b->z && b->z == c->z ? a->z : l0 * a->z + l1 * b->z + l2 * c->z, *zb = &rt_z[y * rt_w + x];
                if (tri_ztest == KH1_ZTST_NEVER || (tri_ztest == KH1_ZTST_GEQUAL && !(z >= *zb)) ||
                    (tri_ztest == KH1_ZTST_GREATER && !(z > *zb)))
                    continue;
                if (tri_zwrite) *zb = z;
            }
            if (tex)
                cs = fetch(l0 * a->s + l1 * b->s + l2 * c->s, l0 * a->t + l1 * b->t + l2 * c->t); /* DECAL, TCC */
            else
                cs = (u32)c->rgba[0] | (u32)c->rgba[1] << 8 | (u32)c->rgba[2] << 16 | (u32)c->rgba[3] << 24; /* flat */
            if (gs) {
                PX(x, y) = kh1_blend_gs(alpha_lo, 0, cs, d & 0xFFFFFF, KH1_PSMCT32) & 0xFFFFFF;
            } else if (st->enable) {
                PX(x, y) = kh1_blend_gpu(st, cs, d);
            } else {
                PX(x, y) = (cs & 0xFFFFFF) | kh1_blend_store_alpha(cs >> 24) << 24;
            }
        }
}

static void replay_x(const KH1CmdRec *r);
static void replay_gxm(const KH1CmdRec *r);
static void replay_anim(const KH1CmdRec *r);
static int do_replay;       /* 1 the frame's draws replayed into img; 2 session 127's transfer frame (replay_x); 3 issue
                             * 413's palettes (replay_anim) */
static int use_gxm;         /* session 128: replay the frame's GXM calls instead (replay_gxm) */
static void replay(const KH1CmdRec *r) {
    u32 i, j;
    if (do_replay == 3) { replay_anim(r); return; }
    if (use_gxm) { replay_gxm(r); return; }
    if (do_replay == 2) { replay_x(r); return; }
    for (i = 0; i < r->ncmd; i++) {
        const KH1Cmd *c = &r->cmd[i];
        const KH1GpuVert *v = kh1_cmd_verts(r, c);
        for (j = 0; j + 2 < c->nv; j += 3)
            tri(&v[j], &v[j + 1], &v[j + 2], c->k->sx0, c->k->sy0, c->k->sx1, c->k->sy1, c->d->pipe[0].shader.tex != 0,
                &c->d->blend, 0, 0);
    }
}

/* ---- the frames ---- */
static KH1CmdRec snap_hdr;  /* the last frame's counts */
static u32 snap_ncmd, snap_nv, snap_sx0, snap_sx1;

static void hook(const KH1CmdRec *r) {
    u32 i;
    s32 first = -1, last = -1;
    snap_ncmd = snap_nv = 0;
    for (i = 0; i < r->ncmd; i++) /* the draw commands (session 127: the texture decodes are commands too) */
        if (r->cmd[i].kind == KH1_CMD_DRAW) {
            snap_ncmd++;
            snap_nv += r->cmd[i].nv;
            if (first < 0) first = (s32)i;
            last = (s32)i;
        }
    snap_sx0 = first >= 0 ? (u32)r->cmd[first].k->sx0 : 0;
    snap_sx1 = last >= 0 ? (u32)r->cmd[last].k->sx1 : 0;
    snap_hdr.frame = r->frame;
    if (do_replay) replay(r);
}

static void env(void) {
    W(0x4C, 0xD0 | 8 << 16, 0);           /* FRAME_1: 0x1A00 (the 3D target) */
    W(0x4E, 0x31000070, 1);               /* ZBUF_1 Z24, ZMSK */
    W(0x47, 0, 0);                        /* TEST_1: ZTE 0 */
    W(0x18, 0x7000, 0x7000);              /* XYOFFSET_1 */
    W(0x40, 511u << 16, 383u << 16);      /* SCISSOR_1 */
    W(0x06, TBP | 1 << 14 | 6 << 26 | 2u << 30, 1 | 1 << 2 | 1 << 3); /* TEX0_1: 64 x 64 CT32, TCC, DECAL */
    W(0x14, 0, 0);                        /* TEX1_1: point sampling */
    W(0x08, 5, 0);                        /* CLAMP_1 */
    W(0x42, 0x48, 0);                     /* ALPHA_1: Cs x As + Cd */
}

static void texels(void) {
    u32 x, y;
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++)
            kh1_gsmem_write_pixel(KH1_PSMCT32, TBP, 1, x, y, (0x40 + (x * 7 + y) % 0x41) << 24 | (y * 4) << 16 |
                                  (x * 3 + 17) << 8 | (x * 5 + y * 3) % 200);
}

/* the 128 x 32 copy, offset by d pixels: 64 texels stretched over 128, 32 rows 1:1 */
static void copy(s32 d) {
    W(0x03, 0, 0);
    W(0x05, x16(d) | x16(d) << 16, 0);
    W(0x03, 64 * 16 | (32u * 16) << 16, 0);
    W(0x05, x16(IW + d) | x16(IH + d) << 16, 0);
}

static void column(u32 k) { W(0x40, 16 * k | (16 * k + 15) << 16, (u32)(IH - 1) << 16); }

/* img against gsmem.c's 3D target, RGB */
static int same_as_gs(const char *what) {
    u32 x, y, bad = 0;
    for (y = 0; y < IH; y++)
        for (x = 0; x < IW; x++) {
            u32 g = kh1_gsmem_read_pixel(KH1_PSMCT32, 0x1A00, 8, x, y) & 0xFFFFFF, c = img[y][x] & 0xFFFFFF;
            if (g != c) {
                if (!bad) printf("cmdbuf_test: %s: pixel (%u, %u) GS %06x, commands %06x\n", what, x, y, g, c);
                bad++;
            }
        }
    return !bad;
}

static void columns(int partial) {
    u32 k;
    kh1_gsmem_reset();
    texels();
    memset(img, 0, sizeof img);
    env();
    for (k = 0; k < 8; k++) {
        column(k);
        W(0x00, 0x116, 0); /* SPRITE | TME | FST, no blend */
        copy(0);
        W(0x00, 0x156, 0); /* + ABE */
        copy(partial && k == 4 ? -3 : -2);
    }
    do_replay = 1;
    kh1_pipes_frame();
    do_replay = 0;
    if (!partial) {
        CHECK("columns: 2 commands with the union scissor and 12 vertices", snap_ncmd == 2 && snap_nv == 12 &&
              snap_sx0 == 0 && snap_sx1 == IW);
        CHECK("columns: 7 columns merged", snap_hdr.frame.cmds == 2 + snap_hdr.frame.textures);
        CHECK("columns: the same pixels as gsmem.c's sprites", same_as_gs("columns"));
    } else {
        printf("cmdbuf_test: partial: %u commands, %u vertices\n", snap_ncmd, snap_nv);
        CHECK("partial: the replayed column is appended (more commands, every vertex kept)", snap_ncmd > 2 &&
              snap_nv > 12);
        CHECK("partial: the same pixels as gsmem.c's sprites", same_as_gs("partial"));
    }
}

/* held: the group's commands are not ready until it ends */
static void held(void) {
    static u8 vm[KH1_RING_FRAMES][64 << 10] __attribute__((aligned(64))), um[KH1_RING_FRAMES][16 << 10] __attribute__((aligned(64)));
    static KH1CmdRec r;
    KH1DrawRegs g;
    KH1DrawState d;
    KH1RenderPass p;
    static const KH1Canvas c43 = { 1.0f, 0.0f, 0.0f, 0, 8192 };
    KH1GpuVert v[6];
    u32 k, ok = 1;
    kh1_cmd_init(&r, vm, sizeof vm[0], um, sizeof um[0]);
    memset(&g, 0, sizeof g);
    memset(v, 0, sizeof v);
    g.prim = 0x116;
    g.frame_lo = 0xD0 | 8 << 16;
    g.zbuf_lo = 0x31000070;
    g.zbuf_hi = 1;
    g.tex0_lo = TBP | 1 << 14 | 6 << 26 | 2u << 30;
    g.tex0_hi = 1 | 1 << 2;
    g.clamp_lo = 5;
    kh1_drawstate_of(&g, &d);
    kh1_target_of(g.frame_lo, 0, g.zbuf_lo, g.zbuf_hi, 0, 0 | 31u << 16, 383u << 16, 0x7000, 0x7000, &c43, 1.0f, &p);
    kh1_cmd_prim(&r, &d, &p, v, 6, 0x111);
    CHECK("held: a group's first command is held", kh1_cmd_ready(&r) == 0 && r.held == 0);
    for (k = 1; k < 4; k++) {
        kh1_target_of(g.frame_lo, 0, g.zbuf_lo, g.zbuf_hi, 0, 32 * k | (32 * k + 31) << 16, 383u << 16, 0x7000, 0x7000,
                      &c43, 1.0f, &p);
        kh1_cmd_prim(&r, &d, &p, v, 6, 0x111);
        if (kh1_cmd_ready(&r) != 0 || r.ncmd != 1 || r.cmd[0].k->sx1 != 32 * (s32)(k + 1)) ok = 0;
    }
    CHECK("held: each column widens the held command", ok);
    kh1_cmd_break(&r);
    CHECK("held: a transfer ends the group (the open command alone is not ready)", r.held == -1 && kh1_cmd_ready(&r) == 0);
    kh1_cmd_prim(&r, &d, &p, v, 6, 0x222);
    CHECK("held: then the first command is ready", kh1_cmd_ready(&r) == 1 && r.ncmd == 2);
}

/* 2026-11-12 (cmdbuf.c xjoin): a GS path primitive after transfers that touch nothing the open draw reads goes on in it */
static void xjoin(void) {
    static u8 vm[2][64 << 10] __attribute__((aligned(64))), um[2][16 << 10] __attribute__((aligned(64)));
    static KH1CmdRec r;
    KH1DrawRegs g;
    KH1DrawState d;
    KH1RenderPass p;
    static const KH1Canvas c43 = { 1.0f, 0.0f, 0.0f, 0, 8192 };
    KH1GpuVert v[6];
    int save = kh1_cmd_xjoin, pass;
    for (pass = 0; pass < 3; pass++) {
        u32 tex0_lo, i, draws = 0;
        kh1_cmd_init(&r, vm, sizeof vm[0], um, sizeof um[0]);
        memset(&g, 0, sizeof g);
        memset(v, 0, sizeof v);
        g.prim = 0x116;
        g.frame_lo = 0xD0 | 8 << 16;
        g.zbuf_lo = 0x31000070;
        g.zbuf_hi = 1;
        g.tex0_lo = TBP | 1 << 14 | 6 << 26 | 2u << 30;
        g.tex0_hi = 1 | 1 << 2;
        g.clamp_lo = 5;
        tex0_lo = g.tex0_lo;
        kh1_drawstate_of(&g, &d);
        kh1_target_of(g.frame_lo, 0, g.zbuf_lo, g.zbuf_hi, 0, 0 | 511u << 16, 383u << 16, 0x7000, 0x7000, &c43, 1.0f, &p);
        kh1_cmd_xjoin = pass != 1;
        kh1_cmd_texture(&r, tex0_lo, g.tex0_hi, 1, 1, 64);
        kh1_cmd_prim(&r, &d, &p, v, 6, 0x111);
        kh1_cmd_clut(&r, 0x13u << 20, 0x400u << 5, 3, 0);       /* a CLUT bound (another texture's) */
        kh1_cmd_texture(&r, tex0_lo + 0x100, g.tex0_hi, 5, pass == 2 ? 0 : 1, 64); /* another entry decoded */
        if (pass == 2) kh1_cmd_texture(&r, tex0_lo, g.tex0_hi, 1, 1, 64); /* the open draw's entry filled again */
        kh1_cmd_texture(&r, tex0_lo, g.tex0_hi, 1, 0, 0);       /* back to the open draw's texture */
        kh1_cmd_prim(&r, &d, &p, v, 6, 0x222);
        for (i = 0; i < r.ncmd; i++) draws += r.cmd[i].kind == KH1_CMD_DRAW;
        if (pass == 0)
            CHECK("xjoin: the primitive after a CLUT binding and another entry's decode goes on in the open draw",
                  draws == 1 && r.cmd[r.cur].prims == 2 && r.cmd[r.cur].nv == 12 && r.cur == 1);
        else if (pass == 1)
            CHECK("xjoin=0: a draw of its own", draws == 2);
        else
            CHECK("xjoin: not when the open draw's texture entry is filled between", draws == 2);
    }
    kh1_cmd_xjoin = save;
}

/* the bevel: a flat strip with ALPHA_1 changes, twice over one band, against the GS's order */
static struct { KH1GpuVert v[3]; u32 alpha; } ref[64];
static u32 nref;
static void cap(u32 prim, const KH1GsVert *v, u32 n, u32 state) {
    KH1PrimAsm pa;
    KH1PaVert out[6];
    KH1RenderPass p;
    KH1VertCtx c;
    u32 i, nv = 0;
    memset(&pa, 0, sizeof pa);
    memset(&p, 0, sizeof p);
    p.ofx = p.ofy = 0x7000;
    p.scale = 1.0f;
    kh1_pa_prim(&pa, (prim & ~7u) | 3);
    for (i = 0; i < n; i++) nv = kh1_pa_vertex(&pa, (const KH1PaVert *)&v[i], 1, out);
    kh1_vertex_ctx(&c, &p, 0, prim, 0, 0);
    if (nv == 3 && nref < 64) {
        kh1_vertex_of(&c, out, 3, ref[nref].v);
        ref[nref++].alpha = kh1_gs_state()->ctx[0].alpha.lo;
    }
    kh1_pipes_prim(prim, v, n, state);
}

static void bevel(void) {
    static const u32 alpha[5] = { 0x48, 0x42, 0x48, 0x42, 0x48 };
    static u32 start[IH][IW], gsimg[IH][IW];
    u32 x, y, g, k, n, pass, bad = 0;
    for (y = 0; y < IH; y++)
        for (x = 0; x < IW; x++) start[y][x] = 0x80000000u | (x * 3) << 16 | (y * 5 + 40) << 8 | 0x60;
    nref = 0;
    kh1_gs_prim_hook = cap;
    W(0x40, 511u << 16, 383u << 16);
    W(0x00, 4 | 1 << 6, 0); /* TRISTRIP | ABE, flat */
    for (pass = 0; pass < 2; pass++) {
        W(0x00, 4 | 1 << 6, 0);
        for (g = 0; g < 5; g++) {
            W(0x42, alpha[(g + pass) % 5], 0);
            for (k = 0; k < 2; k++) {
                n = g * 2 + k;
                W(0x01, 0x90000000u | (n * 37 + pass * 50) << 16 | (n * 11) << 8 | (0x30 + n * 9), 0);
                W(0x04, x16((s32)((n >> 1) * 24 + pass * 5)) | x16((s32)((n & 1) * 28 + 2)) << 16, 0);
            }
        }
    }
    kh1_gs_prim_hook = kh1_pipes_prim;
    /* the GS's order */
    memcpy(img, start, sizeof img);
    for (n = 0; n < nref; n++) tri(&ref[n].v[0], &ref[n].v[1], &ref[n].v[2], 0, 0, IW, IH, 0, 0, 1, ref[n].alpha);
    memcpy(gsimg, img, sizeof img);
    /* the commands */
    memcpy(img, start, sizeof img);
    for (y = 0; y < IH; y++)
        for (x = 0; x < IW; x++) img[y][x] = (img[y][x] & 0xFFFFFF) | 0xFFu << 24;
    do_replay = 1;
    kh1_pipes_frame();
    do_replay = 0;
    printf("cmdbuf_test: bevel: %u primitives, %u commands\n", nref, snap_ncmd);
    for (y = 0; y < IH; y++)
        for (x = 0; x < IW; x++)
            if ((img[y][x] & 0xFFFFFF) != (gsimg[y][x] & 0xFFFFFF)) {
                if (!bad) printf("cmdbuf_test: bevel pixel (%u, %u): GS order %06x, commands %06x\n", x, y,
                                 gsimg[y][x] & 0xFFFFFF, img[y][x] & 0xFFFFFF);
                bad++;
            }
    CHECK("bevel: 16 triangles in 6 commands (a command per ALPHA_1 run)", nref == 16 && snap_ncmd == 6);
    CHECK("bevel: the commands in order give the GS's pixels", !bad);
}

/* ---- the passes' load / store needs ---- */
static KH1CmdRec pr;
static u8 pvm[KH1_RING_FRAMES][64 << 10] __attribute__((aligned(64))), pum[KH1_RING_FRAMES][16 << 10] __attribute__((aligned(64)));

/* a sprite x0 .. x1, y0 .. y1 (window pixels) in a state, under the full scissor of the frame */
static void psprite(u32 frame_lo, u32 test_lo, u32 zmsk, u32 prim, u32 tex0_lo, u32 sc_lo, u32 sc_hi, s32 x0, s32 y0,
                    s32 x1, s32 y1) {
    static const KH1Canvas c43 = { 1.0f, 0.0f, 0.0f, 0, 8192 };
    KH1DrawRegs g;
    KH1DrawState d;
    KH1RenderPass p;
    KH1PrimAsm pa;
    KH1PaVert v, out[6];
    KH1VertCtx vc;
    KH1GpuVert gv[6];
    memset(&g, 0, sizeof g);
    g.prim = prim;
    g.frame_lo = frame_lo;
    g.zbuf_lo = 0x31000070;
    g.zbuf_hi = zmsk;
    g.test_lo = test_lo;
    g.alpha_lo = 0x44;
    g.tex0_lo = tex0_lo;
    g.tex0_hi = 1 << 2;
    g.clamp_lo = 5;
    kh1_drawstate_of(&g, &d);
    kh1_target_of(frame_lo, 0, g.zbuf_lo, g.zbuf_hi, test_lo, sc_lo, sc_hi, 0x7000, 0x7000, &c43, 1.0f, &p);
    memset(&pa, 0, sizeof pa);
    memset(&v, 0, sizeof v);
    kh1_pa_prim(&pa, prim);
    v.rgba = 0x80808080u;
    v.xy = x16(x0) | x16(y0) << 16;
    kh1_pa_vertex(&pa, &v, 1, out);
    v.xy = x16(x1) | x16(y1) << 16;
    v.uv = 64 * 16 | (64u * 16) << 16;
    kh1_pa_vertex(&pa, &v, 1, out);
    kh1_vertex_ctx(&vc, &p, g.zbuf_lo, prim, tex0_lo, g.tex0_hi);
    kh1_vertex_of(&vc, out, 6, gv);
    kh1_cmd_prim(&pr, &d, &p, gv, 6, ((u32)x0 * 31 + (u32)y0 * 977 + (u32)x1 * 7919 + (u32)y1 * 104729 + prim) | 1);
}

#define F_MAIN (0xD0 | 8 << 16)
#define F_SLOT (0x1B0 | 4 << 16)
#define F_DISP (0 | 8 << 16 | 1 << 24)
#define T_MAIN (0x1A00 | 8 << 14 | 9u << 26 | 1u << 30)  /* CT32 512 x 512 */
#define T_SLOT (0x3600 | 4 << 14 | 8u << 26 | 0u << 30)
#define S_MAIN 511u << 16, 383u << 16
#define S_SLOT 255u << 16, 191u << 16
#define S_DISP 511u << 16, 447u << 16
#define Z_ALWAYS_W (1 << 16 | 1 << 17)   /* TEST: ZTE, ZTST ALWAYS */
#define Z_GEQUAL (1 << 16 | 2 << 17)

static KH1GxmRec gxp; /* session 128: frame 1's GXM calls */
extern int kh1_gxm_shring_on; /* gxmrec.c, #256: a backend that draws the shadow chains' copies */

/* the scenes of a frame's GXM calls against its passes: one BEGIN / END pair a pass, in order, each with its loads
 * and stores */
static int gxm_scenes_match(const KH1CmdRec *r, const KH1GxmRec *g) {
    u32 i, n = 0, open = 0;
    for (i = 0; i < g->n; i++) {
        const KH1GxmCall *c = &g->call[i];
        const KH1CmdPass *p = &r->pass[n < r->npass ? n : 0];
        if (c->op == KH1_GXM_BEGIN_SCENE) {
            if (open || n >= r->npass || c->rt != p->rt || c->load != p->load || (p->depth && c->dload != p->dload)) return 0;
            open = 1;
        } else if (c->op == KH1_GXM_END_SCENE) {
            if (!open || c->store != p->store || (p->depth && p->zwrite && c->dstore != p->dstore)) return 0;
            open = 0;
            n++;
        } else if (c->op == KH1_GXM_DRAW && !open) {
            return 0;
        }
    }
    return !open && n == r->npass;
}

static void passes(void) {
    const KH1CmdPass *a, *b, *c, *d;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    /* frame 1 */
    psprite(F_MAIN, Z_ALWAYS_W, 0, 0x6, 0, S_MAIN, 0, 0, 512, 384);          /* the clear: opaque, Z written */
    psprite(F_MAIN, Z_GEQUAL, 0, 0x46, 0, S_MAIN, 10, 10, 100, 100);         /* a blended draw, Z tested */
    psprite(F_SLOT, 0, 1, 0x116, T_MAIN, S_SLOT, 0, 0, 256, 192);            /* the capture samples it */
    psprite(F_DISP, 0, 1, 0x156, T_SLOT, S_DISP, 0, 0, 100, 100);            /* the display samples the capture */
    psprite(F_MAIN, Z_GEQUAL, 0, 0x46, 0, S_MAIN, 20, 20, 60, 60);           /* the 3D target again */
    kh1_cmd_frame(&pr);
    CHECK("passes: frame 1 has 4 passes", pr.npass == 4);
    a = &pr.pass[0];
    b = &pr.pass[1];
    c = &pr.pass[2];
    d = &pr.pass[3];
    printf("cmdbuf_test: frame 1 pass 1: %s\n", kh1_cmd_pass_str(a));
    printf("cmdbuf_test: frame 1 pass 4: %s\n", kh1_cmd_pass_str(d));
    CHECK("passes: the cleared 3D target needs no load, its colour and depth are stored (sampled, redrawn, Z tested)",
          a->cleared && a->zcleared && a->load == KH1_LOAD_DONT_CARE && a->dload == KH1_LOAD_DONT_CARE &&
          a->store == KH1_STORE_STORE && a->why == (KH1_WHY_SAMPLED | KH1_WHY_REDRAWN) && a->dstore == KH1_STORE_STORE);
    CHECK("passes: the capture is stored for the display", b->rt == KH1_RT_SLOT && b->store == KH1_STORE_STORE &&
          b->why == KH1_WHY_SAMPLED && b->load == KH1_LOAD_DONT_CARE);
    CHECK("passes: the display is stored (scanned out)", c->rt == KH1_RT_DISPLAY && c->store == KH1_STORE_STORE &&
          c->why == KH1_WHY_DISPLAY);
    CHECK("passes: the 3D target drawn again loads colour and depth; its store waits for the next frame",
          d->load == KH1_LOAD_LOAD && d->dload == KH1_LOAD_LOAD && d->store == KH1_STORE_OPEN &&
          d->dstore == KH1_STORE_OPEN);
    kh1_gxm_clear(&gxp);
    kh1_gxm_frame(&gxp, &pr);
    CHECK("passes: frame 1's GXM calls: a scene a pass with its loads and stores, 5 draws",
          gxm_scenes_match(&pr, &gxp) && gxp.frame.scenes == 4 && gxp.frame.draws == 5 &&
          gxp.call[0].op == KH1_GXM_BEGIN_SCENE && gxp.call[0].cleared && gxp.call[0].load == KH1_LOAD_DONT_CARE &&
          gxp.call[0].dload == KH1_LOAD_DONT_CARE);
    kh1_cmd_reset_frame(&pr);
    /* frame 2: cleared first, so frame 1's last 3D pass is discarded */
    psprite(F_MAIN, Z_ALWAYS_W, 0, 0x6, 0, S_MAIN, 0, 0, 512, 384);
    psprite(F_MAIN, Z_GEQUAL, 0, 0x46, 0, S_MAIN, 10, 10, 100, 100);
    kh1_cmd_frame(&pr);
    CHECK("passes: frame 2's clear discards frame 1's last 3D pass (colour and depth)", pr.total.discards >= 1 &&
          pr.total.ddiscards >= 1 && pr.total.why[2] == 0 && pr.pass[0].load == KH1_LOAD_DONT_CARE);
    kh1_gxm_frame(&gxp, &pr);
    CHECK("passes: frame 2's GXM calls match its passes", gxm_scenes_match(&pr, &gxp) && gxp.total.frames == 2);
    kh1_cmd_reset_frame(&pr);
    /* frame 3: the 3D target sampled before it is drawn: frame 2's last pass is stored */
    psprite(F_SLOT, 0, 1, 0x116, T_MAIN, S_SLOT, 0, 0, 256, 192);
    kh1_cmd_frame(&pr);
    CHECK("passes: frame 3 samples the 3D target first: frame 2's pass is stored for the next frame",
          pr.total.why[2] == 1);
    kh1_cmd_reset_frame(&pr);
    {
        /* frame 4: the 3D target cleared in 16 strips of 32 pixels, each a full-screen sprite under its column
         * SCISSOR (merged into one command), then the same with column 9 missing; then 12 strips of 42 or 43
         * pixels, off the 8-pixel cells (2026-10-31: the wide view's strips) */
        u32 k, miss;
        for (miss = 0; miss < 3; miss++) {
            for (k = 0; k < 16; k++)
                if (miss == 2) {
                    if (k < 12) psprite(F_MAIN, 0, 1, 0x6, 0, 512 * k / 12 | (512 * (k + 1) / 12 - 1) << 16, 383u << 16, 0, 0, 512, 384);
                } else if (!miss || k != 9) psprite(F_MAIN, 0, 1, 0x6, 0, 32 * k | (32 * k + 31) << 16, 383u << 16, 0, 0, 512, 384);
            psprite(F_MAIN, 0, 1, 0x46, 0, S_MAIN, 10, 10, 50, 50);
            kh1_cmd_frame(&pr);
            printf("cmdbuf_test: strips%s: %u passes %u commands, cmd 1 scissor %d..%d, %s\n",
                   miss == 2 ? " (off the cells)" : miss ? " (one missing)" : "",
                   pr.npass, pr.ncmd, pr.cmd[0].k->sx0, pr.cmd[0].k->sx1, kh1_cmd_pass_str(&pr.pass[0]));
            if (!miss)
                CHECK("passes: 16 strips under column scissors clear the 3D target (one command)", pr.npass == 1 &&
                      pr.ncmd == 2 && pr.pass[0].cleared && pr.pass[0].load == KH1_LOAD_DONT_CARE);
            else if (miss == 2)
                CHECK("passes: 12 strips off the 8-pixel cells clear it too", pr.npass == 1 && pr.ncmd == 2 &&
                      pr.pass[0].cleared && pr.pass[0].load == KH1_LOAD_DONT_CARE);
            else
                CHECK("passes: 15 strips do not", pr.npass == 1 && !pr.pass[0].cleared && pr.pass[0].load == KH1_LOAD_LOAD);
            kh1_cmd_reset_frame(&pr);
        }
    }
    {
        /* frame 5 (2026-10-31, the hoist): the 3D target, then a small target drawn without reading the 3D one,
         * then the 3D target again, sampling the small one: the small pass is drawn first and the 3D target is one
         * pass, never stored and reloaded in between; with kh1_cmd_hoist off it stays 3 passes */
        int on;
        for (on = 1; on >= 0; on--) {
            kh1_cmd_hoist = on;
            psprite(F_MAIN, Z_ALWAYS_W, 0, 0x6, 0, S_MAIN, 0, 0, 512, 384);
            psprite(F_MAIN, Z_GEQUAL, 0, 0x46, 0, S_MAIN, 10, 10, 100, 100);
            psprite(F_SLOT, 0, 1, 0x6, 0, S_SLOT, 0, 0, 64, 64);
            psprite(F_MAIN, Z_GEQUAL, 0, 0x156, T_SLOT, S_MAIN, 20, 20, 60, 60);
            kh1_cmd_frame(&pr);
            printf("cmdbuf_test: hoist %d: %u passes, %u hoisted; pass 1 %s\n", on, pr.npass, pr.frame.hoists,
                   kh1_cmd_pass_str(&pr.pass[0]));
            if (on)
                CHECK("passes: a small pass between two 3D passes is drawn first, the 3D target one cleared pass",
                      pr.npass == 2 && pr.frame.hoists == 1 && pr.pass[0].rt == KH1_RT_SLOT &&
                      pr.pass[0].ncmd == 1 && pr.pass[1].ncmd == 3 && pr.pass[1].cleared &&
                      pr.pass[1].load == KH1_LOAD_DONT_CARE && pr.cmd[0].pass == 0 && pr.cmd[1].pass == 1 &&
                      pr.cmd[3].pass == 1);
            else
                CHECK("passes: with the hoist off it is 3 passes, the 3D target reloaded",
                      pr.npass == 3 && pr.frame.hoists == 0 && pr.pass[2].load == KH1_LOAD_LOAD);
            kh1_gxm_frame(&gxp, &pr);
            CHECK("passes: and its GXM calls match its passes", gxm_scenes_match(&pr, &gxp));
            kh1_cmd_reset_frame(&pr);
        }
        kh1_cmd_hoist = 1;
        /* frame 6: the small pass samples the 3D target: not moved */
        psprite(F_MAIN, Z_ALWAYS_W, 0, 0x6, 0, S_MAIN, 0, 0, 512, 384);
        psprite(F_SLOT, 0, 1, 0x116, T_MAIN, S_SLOT, 0, 0, 64, 64);
        psprite(F_MAIN, Z_GEQUAL, 0, 0x46, 0, S_MAIN, 20, 20, 60, 60);
        kh1_cmd_frame(&pr);
        CHECK("passes: a small pass that samples the 3D target is not moved", pr.npass == 3 && pr.frame.hoists == 0);
        kh1_cmd_reset_frame(&pr);
    }
    {
        /* frame 7 (2026-11-16, shcopy): two shadows, each its off-screen pass, its capture into the slot (blended over
         * it, sampling the off-screen buffer) and its sprite on the 3D target sampling the slot.  With shcopy the first
         * capture is copied into a target of its own, its sprite reads the copy, and hoist moves both shadows ahead:
         * the 3D target is one cleared pass.  Without it the second shadow still splits the 3D target */
        int on, s;
        kh1_cmd_shchain = 0; /* (the copies' first form; the chain is frame 7d's) */
        kh1_cmd_shatlas = 0; /* (the chain's frames; the atlas is frame 7e's) */
        for (on = 1; on >= 0; on--) {
            u32 i, mains = 0, smp[2] = { 0, 0 }, ns = 0, slot = ~0u, copies = 0;
            kh1_cmd_shcopy = on;
            psprite(F_MAIN, Z_ALWAYS_W, 0, 0x6, 0, S_MAIN, 0, 0, 512, 384);
            psprite(F_MAIN, Z_GEQUAL, 0, 0x46, 0, S_MAIN, 10, 10, 100, 100);
            for (s = 0; s < 2; s++) {
                psprite(0x1D0 | 4 << 16, 0, 1, 0x6, 0, 255u << 16, 255u << 16, 0, 0, 64, 64);
                psprite(F_SLOT, 0, 1, 0x156, 0x3A00 | 4 << 14 | 8u << 26, S_SLOT, 0, 0, 64, 64);
                psprite(F_MAIN, Z_GEQUAL, 0, 0x156, T_SLOT, S_MAIN, 20 + s * 50, 20, 60 + s * 50, 60);
            }
            kh1_cmd_frame(&pr);
            for (i = 0; i < pr.npass; i++) {
                if (pr.pass[i].rt == KH1_RT_MAIN) mains++;
                if (pr.pass[i].rt == KH1_RT_SLOT && !pr.pass[i].copy) slot = pr.pass[i].tgt;
                if (pr.pass[i].copy) copies++;
            }
            for (i = 0; i < pr.ncmd; i++)
                if (pr.cmd[i].kind == KH1_CMD_DRAW && pr.pass[pr.cmd[i].pass].rt == KH1_RT_MAIN && pr.cmd[i].samples && ns < 2)
                    smp[ns++] = pr.cmd[i].samples - 1u;
            printf("cmdbuf_test: shcopy %d (why %u): %u passes, %u of the 3D target, %u copies, %u hoisted; sprites sample %u, %u (slot %u)\n",
                   on, kh1_cmd_shcopy_why, pr.npass, mains, copies, pr.frame.hoists, smp[0], smp[1], slot);
            if (on)
                CHECK("passes: shcopy: the first capture copied, both shadows ahead in one rotation, the 3D target one cleared pass",
                      mains == 1 && copies == 1 && pr.frame.shcopies == 1 && pr.frame.hoists == 1 && pr.npass == 6 &&
                      pr.pass[5].rt == KH1_RT_MAIN && pr.pass[5].cleared && pr.pass[5].load == KH1_LOAD_DONT_CARE &&
                      pr.pass[2].copy && pr.pass[2].cleared && pr.pass[2].store == KH1_STORE_STORE &&
                      pr.pass[1].store == KH1_STORE_STORE && ns == 2 && smp[0] == pr.pass[2].tgt && smp[1] == slot &&
                      smp[0] != slot);
            else
                CHECK("passes: without shcopy the second shadow splits the 3D target", mains == 2 && copies == 0 &&
                      pr.frame.hoists == 1 && ns == 2 && smp[0] == slot && smp[1] == slot);
            kh1_gxm_frame(&gxp, &pr);
            CHECK("passes: shcopy: and its GXM calls match its passes", gxm_scenes_match(&pr, &gxp));
            kh1_cmd_reset_frame(&pr);
        }
        kh1_cmd_shcopy = 0; /* (the default) */
        kh1_cmd_shchain = 1;
    }
    {
        /* frame 7d (2026-12-14, shchain): three shadows.  Each capture is drawn into its copy after a copy of the chain
         * so far (the slot for the first, the copy before for the others), the last into the slot after a copy of the
         * one before: off-screen, copy, off-screen, copy, off-screen, slot, then the 3D target, 7 passes against 9
         * with shchain=0.  Each copy pass is the copy then the capture; the sprites read copy 1, copy 2, the slot */
        int c, s;
        for (c = 1; c >= 0; c--) {
            u32 i, mains = 0, copies = 0, smp[3] = { 0, 0, 0 }, ns = 0, slot = ~0u, okc = 1, cp[2] = { ~0u, ~0u }, nc = 0;
            kh1_cmd_shcopy = 1;
            kh1_cmd_shchain = c;
            psprite(F_MAIN, Z_ALWAYS_W, 0, 0x6, 0, S_MAIN, 0, 0, 512, 384);
            psprite(F_MAIN, Z_GEQUAL, 0, 0x46, 0, S_MAIN, 10, 10, 100, 100);
            for (s = 0; s < 3; s++) {
                psprite(0x1D0 | 4 << 16, 0, 1, 0x6, 0, 255u << 16, 255u << 16, 0, 0, 64, 64);
                psprite(F_SLOT, 0, 1, 0x156, 0x3A00 | 4 << 14 | 8u << 26, S_SLOT, 0, 0, 64, 64);
                psprite(F_MAIN, Z_GEQUAL, 0, 0x156, T_SLOT, S_MAIN, 20 + s * 50, 20, 60 + s * 50, 60);
            }
            kh1_cmd_frame(&pr);
            for (i = 0; i < pr.npass; i++) {
                if (pr.pass[i].rt == KH1_RT_MAIN) mains++;
                if (pr.pass[i].rt == KH1_RT_SLOT && !pr.pass[i].copy) slot = pr.pass[i].tgt;
                if (pr.pass[i].copy) {
                    if (nc < 2) cp[nc] = pr.pass[i].tgt;
                    nc++;
                    copies++;
                }
            }
            for (i = 0; i < pr.ncmd; i++)
                if (pr.cmd[i].kind == KH1_CMD_DRAW && pr.pass[pr.cmd[i].pass].rt == KH1_RT_MAIN && pr.cmd[i].samples && ns < 3)
                    smp[ns++] = pr.cmd[i].samples - 1u;
            if (c) { /* the copy passes and the slot's: the copy draw first (whole target, wtex 2), then the capture */
                u32 seen = 0;
                for (i = 0; i < pr.npass; i++) {
                    const KH1CmdPass *p = &pr.pass[i];
                    if (p->rt != KH1_RT_SLOT) continue;
                    if (p->ndraw != 2 || pr.cmd[p->cmd0].wtex != 2) okc = 0;
                    else if (seen == 0 && pr.cmd[p->cmd0].samples - 1u != slot) okc = 0;
                    else if (seen > 0 && seen <= 2 && pr.cmd[p->cmd0].samples - 1u != cp[seen - 1]) okc = 0;
                    seen++;
                }
                if (seen != 3) okc = 0;
            }
            printf("cmdbuf_test: 3 shadows, shchain %d (why %u): %u passes, %u of the 3D target, %u copies; sprites sample %u, %u, %u (slot %u)\n",
                   c, kh1_cmd_shcopy_why, pr.npass, mains, copies, smp[0], smp[1], smp[2], slot);
            if (c)
                CHECK("passes: shchain: 7 passes, each capture into its copy after the chain so far, the 3D target one pass",
                      pr.npass == 7 && mains == 1 && copies == 2 && okc && ns == 3 && smp[0] == cp[0] && smp[1] == cp[1] &&
                      smp[2] == slot && pr.pass[6].rt == KH1_RT_MAIN && pr.pass[6].cleared);
            else
                CHECK("passes: shchain=0: the copies as before, 9 passes", pr.npass == 9 && mains == 1 && copies == 2);
            kh1_gxm_frame(&gxp, &pr);
            CHECK("passes: shchain: and its GXM calls match its passes", gxm_scenes_match(&pr, &gxp));
            kh1_cmd_reset_frame(&pr);
        }
        kh1_cmd_shcopy = 0;
        kh1_cmd_shchain = 1;
    }
    {
        /* frame 7b (2026-12-13, Agrabah's room 8:19): eleven shadows a frame.  shcopymax=15 (the default) copies ten
         * captures and the 3D target is one pass; shcopymax=8 (the cap before) leaves the frame alone (check 22) */
        int m, s;
        static const int maxes[2] = { 15, 8 };
        for (m = 0; m < 2; m++) {
            u32 i, mains = 0, copies = 0;
            kh1_cmd_shcopy = 1;
            kh1_cmd_shcopy_max = maxes[m];
            psprite(F_MAIN, Z_ALWAYS_W, 0, 0x6, 0, S_MAIN, 0, 0, 512, 384);
            psprite(F_MAIN, Z_GEQUAL, 0, 0x46, 0, S_MAIN, 10, 10, 100, 100);
            for (s = 0; s < 11; s++) {
                psprite(0x1D0 | 4 << 16, 0, 1, 0x6, 0, 255u << 16, 255u << 16, 0, 0, 64, 64);
                psprite(F_SLOT, 0, 1, 0x156, 0x3A00 | 4 << 14 | 8u << 26, S_SLOT, 0, 0, 64, 64);
                psprite(F_MAIN, Z_GEQUAL, 0, 0x156, T_SLOT, S_MAIN, 20 + s * 30, 20, 40 + s * 30, 60);
            }
            kh1_cmd_frame(&pr);
            for (i = 0; i < pr.npass; i++) {
                if (pr.pass[i].rt == KH1_RT_MAIN) mains++;
                if (pr.pass[i].copy) copies++;
            }
            printf("cmdbuf_test: 11 shadows, shcopymax=%d (why %u): %u passes, %u of the 3D target, %u copies\n", maxes[m],
                   kh1_cmd_shcopy_why, pr.npass, mains, copies);
            if (maxes[m] == 15)
                CHECK("passes: shcopymax=15: eleven shadows, ten copies, the 3D target one pass", mains == 1 && copies == 10);
            else
                CHECK("passes: shcopymax=8: eleven shadows left alone (check 22)", kh1_cmd_shcopy_why == 22 && copies == 0 && mains > 1);
            kh1_gxm_frame(&gxp, &pr);
            CHECK("passes: 11 shadows: and its GXM calls match its passes", gxm_scenes_match(&pr, &gxp));
            kh1_cmd_reset_frame(&pr);
        }
        kh1_cmd_shcopy = 0;
        kh1_cmd_shcopy_max = 15;
    }
    {
        /* frame 7c (2026-12-13, 0.4.7 at Agrabah's 8:19): the shadows' sprites read palette slot 5, and between two
         * shadows the game binds that CLUT again (no fill, the same entries).  A bind leaves the slot as it was: the
         * shadows are copied.  A fill there (other entries in the slot) still leaves the frame alone (check 11) */
        int f, s;
        for (f = 0; f < 2; f++) {
            u32 i, mains = 0, copies = 0;
            kh1_cmd_shcopy = 1;
            kh1_cmd_palette(&pr, 0x13u << 20, 0x400u << 5, 5, 1);
            psprite(F_MAIN, Z_ALWAYS_W, 0, 0x6, 0, S_MAIN, 0, 0, 512, 384);
            psprite(F_MAIN, Z_GEQUAL, 0, 0x46, 0, S_MAIN, 10, 10, 100, 100);
            for (s = 0; s < 3; s++) {
                if (s == 1) kh1_cmd_palette(&pr, 0x13u << 20, 0x400u << 5, 5, f);
                psprite(0x1D0 | 4 << 16, 0, 1, 0x6, 0, 255u << 16, 255u << 16, 0, 0, 64, 64);
                psprite(F_SLOT, 0, 1, 0x156, 0x3A00 | 4 << 14 | 8u << 26, S_SLOT, 0, 0, 64, 64);
                psprite(F_MAIN, Z_GEQUAL, 0, 0x156, T_SLOT, S_MAIN, 20 + s * 50, 20, 60 + s * 50, 60);
            }
            kh1_cmd_frame(&pr);
            for (i = 0; i < pr.npass; i++) {
                if (pr.pass[i].rt == KH1_RT_MAIN) mains++;
                if (pr.pass[i].copy) copies++;
            }
            printf("cmdbuf_test: 3 shadows, palette slot 5 %s between them (why %u): %u of the 3D target, %u copies\n",
                   f ? "filled" : "bound again", kh1_cmd_shcopy_why, mains, copies);
            if (!f)
                CHECK("passes: a CLUT bound again between shadows: they are copied", mains == 1 && copies == 2);
            else
                CHECK("passes: a CLUT filled between shadows: left alone (check 11)", kh1_cmd_shcopy_why == 11 && copies == 0);
            kh1_gxm_frame(&gxp, &pr);
            CHECK("passes: palette between shadows: and its GXM calls match its passes", gxm_scenes_match(&pr, &gxp));
            kh1_cmd_reset_frame(&pr);
        }
        kh1_cmd_shcopy = 0;
    }
    {
        /* frame 7e (2026-12-15, shatlas): the chained frames again with the atlas.  Three shadows: off-screen 1 and 2
         * into the copies' targets, off-screen 3 into the buffer, the atlas (region 1: the slot then capture 1;
         * region 2: the slot then captures 1 and 2), the slot (captures 1, 2, 3), the 3D target: 6 passes against the
         * chain's 7.  The sprites read the atlas's regions 1 and 2, then the slot.  Eleven shadows: 14 against 23 */
        int n, s, k;
        static const int shadows[3] = { 3, 11, 3 }; /* (the third: fewer shadows keep the atlas as tall, 0.4.17) */
        u32 ah[3] = { 0, 0, 0 }, arh = 0;
        kh1_cmd_shatlas = 1;
        for (n = 0; n < 3; n++) {
            u32 i, mains = 0, atl = ~0u, slot = ~0u, smp[11], sreg[11], ns = 0, nof = 0, ok = 1, of[11];
            kh1_cmd_shcopy = 1;
            psprite(F_MAIN, Z_ALWAYS_W, 0, 0x6, 0, S_MAIN, 0, 0, 512, 384);
            psprite(F_MAIN, Z_GEQUAL, 0, 0x46, 0, S_MAIN, 10, 10, 100, 100);
            for (s = 0; s < shadows[n]; s++) {
                psprite(0x1D0 | 4 << 16, 0, 1, 0x6, 0, 255u << 16, 255u << 16, 0, 0, 64, 64);
                psprite(F_SLOT, 0, 1, 0x156, 0x3A00 | 4 << 14 | 8u << 26, S_SLOT, 0, 0, 64, 64);
                psprite(F_MAIN, Z_GEQUAL, 0, 0x156, T_SLOT, S_MAIN, 20 + s * 30, 20, 40 + s * 30, 60);
            }
            kh1_cmd_frame(&pr);
            for (i = 0; i < pr.npass; i++) {
                const KH1CmdPass *p = &pr.pass[i];
                if (p->rt == KH1_RT_MAIN) mains++;
                else if (p->atlas) atl = i;
                else if (p->rt == KH1_RT_SLOT) slot = i;
                else if (nof < 11) of[nof++] = i;
            }
            for (i = 0; i < pr.ncmd; i++)
                if (pr.cmd[i].kind == KH1_CMD_DRAW && pr.pass[pr.cmd[i].pass].rt == KH1_RT_MAIN && pr.cmd[i].samples && ns < 11) {
                    smp[ns] = pr.cmd[i].samples - 1u;
                    sreg[ns++] = pr.cmd[i].sreg;
                }
            if (atl == ~0u || slot == ~0u || nof != (u32)shadows[n] || ns != (u32)shadows[n]) ok = 0;
            else {
                const KH1CmdPass *a = &pr.pass[atl], *sl = &pr.pass[slot];
                u32 nreg = (u32)shadows[n] - 1u, c = a->cmd0;
                if (a->h < nreg * a->rh || a->h % a->rh || a->ndraw != nreg + nreg * (nreg + 1) / 2 || sl->ndraw != (u32)shadows[n] || !a->cleared)
                    ok = 0;
                ah[n] = a->h;
                arh = a->rh;
                for (k = 0; ok && k < (int)nreg; k++) { /* region k: the slot's copy, then captures 0 .. k, each moved down k regions */
                    u32 q;
                    if (pr.cmd[c].samples - 1u != sl->tgt || pr.cmd[c].wtex != 2 || pr.cmd[c].k->sy0 != (s32)(k * a->rh) ||
                        pr.cmd[c].k->sy1 != (s32)((k + 1) * a->rh)) ok = 0;
                    c++;
                    for (q = 0; ok && q <= (u32)k; q++, c++)
                        if (pr.cmd[c].samples - 1u != pr.pass[of[q]].tgt || pr.cmd[c].k->sy0 < (s32)(k * a->rh) ||
                            kh1_cmd_verts(&pr, &pr.cmd[c])[0].y < (f32)(k * a->rh)) ok = 0;
                }
                for (k = 0; ok && k < shadows[n]; k++) { /* the slot: every capture, each from its own off-screen picture */
                    if (pr.cmd[sl->cmd0 + k].samples - 1u != pr.pass[of[k]].tgt) ok = 0;
                    if (k + 1 < shadows[n] && (!pr.pass[of[k]].nolook || pr.pass[of[k]].tgt == pr.pass[of[shadows[n] - 1]].tgt)) ok = 0;
                    if (k + 1 < shadows[n] ? smp[k] != a->tgt || sreg[k] != (u32)k + 1u : smp[k] != sl->tgt || sreg[k]) ok = 0;
                }
                if (atl + 1 != slot || slot + 1 >= pr.npass || pr.pass[slot + 1].rt != KH1_RT_MAIN) ok = 0;
            }
            printf("cmdbuf_test: %d shadows, shatlas 1: %u passes, %u of the 3D target, atlas %d; %u atlas frames so far\n",
                   shadows[n], pr.npass, mains, atl != ~0u, kh1_cmd_shatlas_frames);
            CHECK("passes: shatlas: N off-screen passes, the atlas, the slot, the 3D target one pass",
                  ok && mains == 1 && pr.npass == (u32)shadows[n] + 3u);
            kh1_gxm_frame(&gxp, &pr);
            CHECK("passes: shatlas: and its GXM calls match its passes", gxm_scenes_match(&pr, &gxp));
            {
                u32 sc = 0, sr = 0;
                for (i = 0; i < gxp.n; i++) {
                    if (gxp.call[i].op == KH1_GXM_BEGIN_SCENE && gxp.call[i].alias == 2 && gxp.call[i].dy) sc++;
                    if (gxp.call[i].op == KH1_GXM_SET_TEXTURE && gxp.call[i].sreg) sr++;
                }
                CHECK("passes: shatlas: one atlas scene (alias 2, its region height), the sprites' region bindings",
                      sc == 1 && sr == (u32)shadows[n] - 1u);
            }
            kh1_cmd_reset_frame(&pr);
        }
        CHECK("passes: shatlas: the atlas grows to the most regions and stays (no new atlas for fewer shadows)",
              arh && ah[0] == 2u * arh && ah[1] == 10u * arh && ah[2] == ah[1]);
        kh1_cmd_shcopy = 0;
    }
    {
        /* frame 7f (2026-12-29, #564): shring (gxmrec.c) moves the shadows' sprites into the last one's scene, each sampling its
         * chain's copy of the slot, a target that is none of the recorder's.  The shader reads the alpha back all the same: of the 6
         * draws of a target (3 captures, 3 sprites) all with shring off and on, and the copies themselves keep the byte */
        int on, s;
        for (on = 0; on < 2; on++) {
            const KH1PipeKey *k = 0;
            u32 i, src = 0, back = 0, raw = 0, moved = 0, copies = 0;
            kh1_gxm_shring_on = on;
            psprite(F_MAIN, Z_ALWAYS_W, 0, 0x6, 0, S_MAIN, 0, 0, 512, 384);
            for (s = 0; s < 3; s++) {
                psprite(0x1D0 | 4 << 16, 0, 1, 0x6, 0, 255u << 16, 255u << 16, 0, 0, 64, 64);
                psprite(F_SLOT, 0, 1, 0x156, 0x3A00 | 4 << 14 | 8u << 26, S_SLOT, 0, 0, 64, 64);
                psprite(F_MAIN, Z_GEQUAL, 0, 0x156, T_SLOT, S_MAIN, 20 + s * 50, 20, 60 + s * 50, 60);
            }
            kh1_cmd_frame(&pr);
            kh1_gxm_frame(&gxp, &pr);
            for (i = 0; i < gxp.n; i++) {
                const KH1GxmCall *c = &gxp.call[i];
                if (c->op == KH1_GXM_SET_TEXTURE) src = c->src;
                else if (c->op == KH1_GXM_SET_PROGRAMS) k = &gxp.pipe[c->pipe];
                else if (c->op == KH1_GXM_DRAW && k && k->shader.tex && src) {
                    if (c->keep == 2) copies += k->shader.tfx == KH1_TFX_COPY && k->shader.tcc != KH1_TCC_TGT;
                    else if (k->shader.tcc != KH1_TCC_TGT) raw++;
                    else back++, moved += src > pr.ntgt;
                }
            }
            printf("cmdbuf_test: 3 shadows, shring %s: %u draws read a target's alpha back (%u from a chain's copy), %u do not; %u copies\n",
                   on ? "on" : "off", back, moved, raw, copies);
            CHECK("passes: shring: a shadow's sprite reads its copy's alpha back as it does the slot's",
                  back == 6 && !raw && moved == (on ? 2u : 0) && copies == (on ? 2u : 0));
            kh1_cmd_reset_frame(&pr);
        }
        kh1_gxm_shring_on = 0;
    }
    kh1_cmd_finish(&pr);
    printf("cmdbuf_test: passes: %u passes, %u load, %u don't care, %u store, %u discard, %u open; depth %u load, %u "
           "store, %u discard\n", pr.total.passes, pr.total.loads, pr.total.dont_care, pr.total.stores,
           pr.total.discards, pr.total.open, pr.total.dloads, pr.total.dstores, pr.total.ddiscards);
    CHECK("passes: every pass counted once", pr.total.stores + pr.total.discards + pr.total.open == pr.total.passes);
}

/* ---- session 127: the transfers as commands ----
 * One frame through gsregs.c and pipes.c with every kind of transfer between the draws, replayed the way a GPU
 * would run the list (replay_x): the textures from the recorder's texture cache entries the draws name, an
 * upload into a render target written into that target's image, the CLUT read back from the CLUT pass's
 * image, a target's texture from its image; the 3D target's pixels against gsmem.c's. */
#define XW 128
#define XH 16
static u32 offimg[64][64], clutimg[16][16];
static KH1Cmd xc[64];
static KH1CmdPass xp[16];
static u32 nxc, nxp, xpal[256], xpal_ok, xpal_bad;
static const u32 *x_tex, *x_pal;
static u32 x_tw, x_th, x_psm;
static u32 (*x_img)[64];
static int x_raw;           /* 2026-12-29 (#564): the pipeline's shader takes a target's alpha as the byte stored (no KH1_TCC_TGT) */

static u32 fetch_tex(f32 s, f32 t) {
    s32 tx = (s32)(s * x_tw + 0x10000) - 0x10000, ty = (s32)(t * x_th + 0x10000) - 0x10000;
    u32 v;
    if (tx < 0) tx = 0;
    if (ty < 0) ty = 0;
    if (tx >= (s32)x_tw) tx = (s32)x_tw - 1;
    if (ty >= (s32)x_th) ty = (s32)x_th - 1;
    if (x_img) { /* a render target's own texture: the stored alpha back on the GS's scale */
        v = x_img[ty][tx];
        return x_raw ? v : (v & 0xFFFFFF) | kh1_blend_load_alpha(v >> 24) << 24;
    }
    v = x_tex[ty * x_tw + (u32)tx];
    return x_psm == KH1_PSMT8 ? x_pal[v & 0xFF] : v;
}

static void replay_x(const KH1CmdRec *r) {
    const KH1TexCache *tc = kh1_pipes_texcache();
    const KH1PalCache *pc = kh1_pipes_palcache();
    u32 i, j, e;
    nxc = r->ncmd < 64 ? r->ncmd : 64;
    nxp = r->npass < 16 ? r->npass : 16;
    memcpy(xc, r->cmd, nxc * sizeof *xc);
    memcpy(xp, r->pass, nxp * sizeof *xp);
    x_pal = 0;
    for (i = 0; i < r->ncmd; i++) {
        const KH1Cmd *c = &r->cmd[i];
        const KH1GpuVert *v;
        if (c->kind == KH1_CMD_UPLOAD && c->x.dst) { /* into the off-screen buffer's image */
            for (j = 0; j < c->x.h; j++)
                for (e = 0; e < c->x.w; e++) {
                    u32 g = kh1_gsmem_read_pixel(KH1_PSMCT32, c->x.bb_hi & 0x3FFF, c->x.bb_hi >> 16 & 63, c->x.dx + e, c->x.dy + j);
                    offimg[c->x.dy + j][c->x.dx + e] = (g & 0xFFFFFF) | kh1_blend_store_alpha(g >> 24) << 24;
                }
            continue;
        }
        if (c->kind == KH1_CMD_CLUT) {
            if (c->x.src) { /* read back from the CLUT pass's image: entries 8-15 / 16-23 of each 32 swapped */
                for (e = 0; e < 256; e++) {
                    u32 p = (e & 0xE7) | (e & 8) << 1 | (e & 0x10) >> 1, g = clutimg[p >> 4][p & 15];
                    xpal[e] = (g & 0xFFFFFF) | kh1_blend_load_alpha(g >> 24) << 24;
                }
                x_pal = xpal;
                xpal_ok = c->x.slot >= 0;
                xpal_bad = 0;
                for (e = 0; xpal_ok && e < 256; e++)
                    if (xpal[e] != pc->slot[c->x.slot].col[e]) xpal_bad++;
            } else if (c->x.slot >= 0) {
                x_pal = pc->slot[c->x.slot].col;
            }
            continue;
        }
        if (c->kind != KH1_CMD_DRAW) continue;
        /* the target's image */
        if (c->k->rt == KH1_RT_OFFSCREEN) { rt_img = &offimg[0][0]; rt_w = rt_h = 64; }
        else if (c->k->rt == KH1_RT_CLUT) { rt_img = &clutimg[0][0]; rt_w = rt_h = 16; }
        else { rt_img = &img[0][0]; rt_w = IW; rt_h = IH; }
        x_tw = 1u << (c->d->tex0_lo >> 26 & 15);
        x_th = 1u << ((c->d->tex0_lo >> 30 | c->d->tex0_hi << 2) & 15);
        x_psm = c->d->tex0_lo >> 20 & 63;
        x_img = c->samples ? offimg : 0;
        x_tex = !c->samples && c->tslot >= 0 ? tc->slot[c->tslot].tex : 0;
        if (!x_img && !x_tex) continue;
        fetch = fetch_tex;
        v = kh1_cmd_verts(r, c);
        for (j = 0; j + 2 < c->nv; j += 3)
            tri(&v[j], &v[j + 1], &v[j + 2], c->k->sx0, c->k->sy0, c->k->sx1, c->k->sy1, 1, &c->d->blend, 0, 0);
    }
    fetch = texel;
    rt_img = &img[0][0];
    rt_w = IW;
    rt_h = IH;
}

/* ---- session 128: the frame's GXM calls replayed (host/port/gxmrec.c) ---- */
static KH1GxmRec gx;
static u32 gx_scrambled, gx_draws;
static int gx_no_clear;     /* session 129's deliberate break: DATE's stencil clears skipped */
static u32 gx_clears, gx_setups, gx_dates, gx_tgt; /* (2026-12-29: draws testing DATE in their shader, draws reading a target's alpha back) */

static void scramble(u32 *p, u32 n) {
    u32 i;
    for (i = 0; i < n; i++) p[i] = 0xA5A5A5A5u ^ i * 0x9E3779B1u;
    gx_scrambled++;
}

static u32 headimg[HW][HW]; /* (#563) a talking head's 128 x 128 target (KH1_RT_OTHER) */
static void target_image(u32 rt, u32 **pix, s32 *w, s32 *h) {
    if (rt == KH1_RT_OFFSCREEN) { *pix = &offimg[0][0]; *w = *h = 64; }
    else if (rt == KH1_RT_OTHER) { *pix = &headimg[0][0]; *w = *h = HW; }
    else if (rt == KH1_RT_CLUT) { *pix = &clutimg[0][0]; *w = *h = 16; }
    else { *pix = &img[0][0]; *w = IW; *h = IH; }
}

/* 2026-11-14 (gxmrec.h bgkeep): the kept background's own target, the list walked (gx, or the keep test's two), and the
 * copy's texel: the kept target's pixel under the pixel drawn (s, t over the 3D target's 512 x 384) */
static u32 keepimg[IH][IW];
static KH1GxmRec *gxq = &gx;
static int x_keep;
static u32 fetch_keep(f32 s, f32 t) {
    s32 tx = (s32)(s * 512.0f + 0x10000) - 0x10000, ty = (s32)(t * 384.0f + 0x10000) - 0x10000;
    u32 v;
    if (tx < 0) tx = 0;
    if (ty < 0) ty = 0;
    if (tx >= IW) tx = IW - 1;
    if (ty >= IH) ty = IH - 1;
    v = keepimg[ty][tx]; /* (the copy's shader writes the stored alpha as it is, shadergen.h KH1_TFX_COPY: read back on the
                          * GS's scale here, the draw below stores it again) */
    return (v & 0xFFFFFF) | kh1_blend_load_alpha(v >> 24) << 24;
}

static void replay_gxm(const KH1CmdRec *r) {
    const KH1TexCache *tc = kh1_pipes_texcache();
    const KH1PalCache *pc = kh1_pipes_palcache();
    const KH1GpuVert *vb = (const KH1GpuVert *)(r->vring.base + r->vring.cur * r->vring.slot);
    const u8 *ub = r->uring.base + r->uring.cur * r->uring.slot;
    const KH1PipeKey *pk = 0;
    const f32 *u = 0;
    u8 tgt_rt[KH1_CMD_TARGETS];
    s32 readback = -1, sx0 = 0, sy0 = 0, sx1 = 0, sy1 = 0, w, h;
    u32 i, j, e, *pix;
    if (do_replay == 2) { /* the transfer frame's checks read the commands */
        nxc = r->ncmd < 64 ? r->ncmd : 64;
        nxp = r->npass < 16 ? r->npass : 16;
        memcpy(xc, r->cmd, nxc * sizeof *xc);
        memcpy(xp, r->pass, nxp * sizeof *xp);
    }
    memset(tgt_rt, KH1_RT_COUNT, sizeof tgt_rt);
    kh1_gxm_frame(gxq, r);
    x_tex = x_pal = 0;
    x_img = 0;
    for (i = 0; i < gxq->n; i++) {
        const KH1GxmCall *c = &gxq->call[i];
        switch (c->op) {
        case KH1_GXM_BEGIN_SCENE:
            if (c->tgt < KH1_CMD_TARGETS && !c->keep) tgt_rt[c->tgt] = c->rt;
            target_image(c->rt, &rt_img, &rt_w, &rt_h);
            if (c->keep) { /* the kept background's scene: its own pixels, and the backend's word that it drew it */
                rt_img = &keepimg[0][0];
                gxq->keep.made = 1;
            }
            if (c->load == KH1_LOAD_DONT_CARE && c->cleared) scramble(rt_img, (u32)(rt_w * rt_h));
            if (rt_img == &img[0][0]) memset(stn, 1, sizeof stn); /* the depth-stencil's garbage: every pixel marked */
            rt_z = c->depth == KH1_DS_HEAD ? &zimg[0][0] : 0;
            if (rt_z && c->dload != KH1_LOAD_LOAD) /* not loaded: GXM's background depth, the nearest there is */
                for (j = 0; j < HW * HW; j++) rt_z[j] = 1.0f;
            pk = 0;
            break;
        case KH1_GXM_END_SCENE:
            if (rt_z && c->dstore == KH1_STORE_DISCARD) scramble((u32 *)rt_z, HW * HW);
            rt_z = 0;
            if (c->store == KH1_STORE_DISCARD) { target_image(c->rt, &pix, &w, &h); scramble(pix, (u32)(w * h)); }
            break;
        case KH1_GXM_TARGET_UPLOAD: { /* the CPU's texels (GS memory at the upload's BITBLTBUF) */
            const KH1CmdXfer *x = &r->cmd[c->cmd].x;
            if (!c->tgt || c->tgt > KH1_CMD_TARGETS) break;
            target_image(tgt_rt[c->tgt - 1], &pix, &w, &h);
            for (j = 0; j < c->h; j++)
                for (e = 0; e < c->w; e++) {
                    u32 g = kh1_gsmem_read_pixel(KH1_PSMCT32, x->bb_hi & 0x3FFF, x->bb_hi >> 16 & 63, c->dx + e, c->dy + j);
                    if ((s32)(c->dx + e) < w && (s32)(c->dy + j) < h)
                        pix[(c->dy + j) * w + c->dx + e] = (g & 0xFFFFFF) | kh1_blend_store_alpha(g >> 24) << 24;
                }
            break;
        }
        case KH1_GXM_PAL_READBACK: /* the CLUT pass's pixels as a palette: entries 8-15 / 16-23 of each 32 swapped */
            for (e = 0; e < 256; e++) {
                u32 p = (e & 0xE7) | (e & 8) << 1 | (e & 0x10) >> 1, g = clutimg[p >> 4][p & 15];
                xpal[e] = (g & 0xFFFFFF) | kh1_blend_load_alpha(g >> 24) << 24;
            }
            readback = c->slot;
            break;
        case KH1_GXM_SET_PROGRAMS:
            pk = c->pipe < gxq->npipe ? &gxq->pipe[c->pipe] : 0;
            break;
        case KH1_GXM_SET_TEXTURE:
            x_tw = 1u << (c->tex0_lo >> 26 & 15);
            x_th = 1u << ((c->tex0_lo >> 30 | c->tex0_hi << 2) & 15);
            x_psm = c->tex0_lo >> 20 & 63;
            x_img = c->src ? offimg : 0;
            x_keep = c->src == KH1_GXM_KEEP_TGT + 1 && c->wtex == 2;
            if (x_keep) x_img = 0;
            x_tex = !c->src && c->slot >= 0 ? tc->slot[c->slot].tex : 0;
            x_pal = c->pslot < 0 ? 0 : c->pslot == readback ? xpal : pc->slot[c->pslot].col;
            break;
        case KH1_GXM_SET_REGION:
            sx0 = c->sx0; sy0 = c->sy0; sx1 = c->sx1; sy1 = c->sy1;
            break;
        case KH1_GXM_SET_UNIFORMS:
            u = (const f32 *)(ub + c->uoff);
            break;
        case KH1_GXM_DRAW: { /* the pipeline's blend and the shader's pre-scale, FIX from the uniforms */
            KH1BlendState st;
            const KH1GpuVert *v = c->keep ? gxq->keep.v : vb + c->v0; /* (the copy's vertices are the list's own) */
            if (!pk || !u || c->cls != KH1_PA_TRIANGLES) break;
            if (c->stencil == 3) gx_clears++;
            if (c->stencil == 2) gx_setups++;
            if (c->stencil == 3 && gx_no_clear) break;
            if (pk->shader.tex && !x_img && !x_tex && !x_keep) break;
            memset(&st, 0, sizeof st);
            st.enable = pk->blend;
            st.eq = pk->eq;
            st.fs = pk->fs;
            st.fd = pk->fd;
            st.pre_a = (s8)(pk->shader.pre_a - 2);
            st.pre_d = (s8)(pk->shader.pre_d - 2);
            st.pre_floor = pk->shader.pre_floor;
            st.csel = pk->shader.csel;
            st.fix = (u8)u[1];
            st.mask = pk->mask;
            st.kind = KH1_BLEND_EXACT;
            fetch = pk->shader.tex ? x_keep ? fetch_keep : fetch_tex : texel;
            tri_stencil = rt_img == &img[0][0] ? c->stencil : 0;
            tri_datm = pk->shader.datm;
            tri_date = pk->shader.setup ? 0 : pk->shader.datm;
            gx_dates += tri_date != 0;
            tri_ztest = pk->ztest;
            tri_zwrite = pk->zwrite;
            x_raw = pk->shader.tcc != KH1_TCC_TGT;
            if (x_img && pk->shader.tcc == KH1_TCC_TGT) gx_tgt++;
            for (j = 0; j + 2 < c->nv; j += 3) tri(&v[j], &v[j + 1], &v[j + 2], sx0, sy0, sx1, sy1, pk->shader.tex != 0, &st, 0, 0);
            tri_stencil = tri_date = x_raw = 0;
            gx_draws++;
            break;
        }
        }
    }
    fetch = texel;
    rt_img = &img[0][0];
    rt_w = IW;
    rt_h = IH;
}

static void columns(int partial);
static void transfers(void);
static void gxm(void) {
    u32 i;
    gx_scrambled = gx_draws = 0;
    kh1_gxm_clear(&gx);
    use_gxm = 1;
    columns(0);
    columns(1);
    transfers();
    use_gxm = 0;
    for (i = 0; i < gx.n; i++) printf("cmdbuf_test: gxm: %2u %s\n", i + 1, kh1_gxm_call_str(&gx.call[i]));
    printf("cmdbuf_test: gxm: %u frames, %u calls, %u scenes, %u draws, %u program sets, %u scenes scrambled\n",
           gx.total.frames, gx.total.calls, gx.total.scenes, gx.total.draws, gx.total.programs, gx_scrambled);
    CHECK("gxm: columns, partial and transfers replayed from the GXM calls alone (same checks, same pixels)",
          gx.total.frames >= 3 && gx_draws && !gx.total.lost);
    CHECK("gxm: the transfer frame's calls: a target upload and a palette read-back, each after its scene ended",
          gx.frame.target_uploads == 1 && gx.frame.pal_readbacks == 1);
}

/* ---- session 129: DATE's set-up from the GXM calls ---- */
static void flat_sprite(u32 rgba, s32 x0, s32 y0, s32 x1, s32 y1) {
    W(0x00, 0x6, 0);                 /* SPRITE, flat, no blend */
    W(0x01, rgba, 0x3F800000);       /* RGBAQ */
    W(0x05, x16(x0) | x16(y0) << 16, 0);
    W(0x05, x16(x1) | x16(y1) << 16, 0);
}

/* the GS's DATE in its order: the copy's pixels (gsmem.c's sprite), then each flat sprite writes where Ad's bit 7
 * is DATM (1) at the moment it draws (gsmem.c's model draws no flat sprite, so the test applies the rule) */
static const struct { u32 rgba; s32 x0, y0, x1, y1; } date_spr[2] = {
    { 0x00309020, 10, 4, 70, 20 },   /* alpha 0: the second sprite fails where this one drew */
    { 0x807010C0, 40, 10, 110, 30 }, /* alpha 0x80, overlapping it */
};
static u32 gs_date[IH][IW];

/* img against the GS's pixels: RGB, and alpha bit 7 (what DATE reads) against "stored 1.0" */
static u32 date_diff(void) {
    u32 x, y, bad = 0, i;
    for (y = 0; y < IH; y++)
        for (x = 0; x < IW; x++) gs_date[y][x] = kh1_gsmem_read_pixel(KH1_PSMCT32, 0x1A00, 8, x, y);
    for (i = 0; i < 2; i++)
        for (y = (u32)date_spr[i].y0; y < (u32)date_spr[i].y1 && y < IH; y++)
            for (x = (u32)date_spr[i].x0; x < (u32)date_spr[i].x1 && x < IW; x++)
                if (gs_date[y][x] >> 31 == 1) gs_date[y][x] = date_spr[i].rgba;
    for (y = 0; y < IH; y++)
        for (x = 0; x < IW; x++) {
            u32 g = gs_date[y][x], c = img[y][x];
            if ((g & 0xFFFFFF) != (c & 0xFFFFFF) || (g >> 31) != ((c >> 24) == 255)) {
                if (bad < 6 && !gx_no_clear) printf("cmdbuf_test: date: pixel (%u, %u) GS %08x, GXM %08x\n", x, y, g, c);
                bad++;
            }
        }
    return bad;
}

static u32 date_frame(int no_clear) {
    u32 x, y;
    kh1_gsmem_reset();
    for (y = 0; y < 64; y++) /* the stripes: alpha 0x80 (bit 7) or 0x30 */
        for (x = 0; x < 64; x++)
            kh1_gsmem_write_pixel(KH1_PSMCT32, TBP, 1, x, y, ((x / 3 + y / 2) & 1 ? 0x80u : 0x30u) << 24 | (x * 4) << 8 | y * 8);
    /* (the GS's flat sprites are applied by date_diff: gsmem.c draws the copy only) */
    memset(img, 0, sizeof img);
    env();
    W(0x00, 0x116, 0); /* the striped copy over the whole target */
    copy(0);
    /* TEST_1: DATE, DATM 1 (AREF, which nothing reads with ATE 0, by datefetch: pipes.c keeps a register set's state) */
    W(0x47, 1 << 14 | 1 << 15 | (u32)kh1_drawstate_datefetch << 4, 0);
    for (x = 0; x < 2; x++) flat_sprite(date_spr[x].rgba, date_spr[x].x0, date_spr[x].y0, date_spr[x].x1, date_spr[x].y1);
    W(0x47, 0, 0);
    gx_no_clear = no_clear;
    use_gxm = do_replay = 1;
    kh1_pipes_frame();
    use_gxm = do_replay = 0;
    x = date_diff();
    gx_no_clear = 0;
    return x;
}

static void date(void) {
    u32 bad, broken, s0, ncmd, scenes;
    const int was = kh1_drawstate_datefetch;
    u32 d0 = kh1_gxm_date_draws[0], d1 = kh1_gxm_date_draws[1];
    CHECK("date: in the draw's own shader unless told otherwise", was == 1);
    kh1_drawstate_datefetch = 0; /* the stencil's way */
    gx_clears = gx_setups = gx_dates = 0;
    bad = date_frame(0);
    ncmd = snap_ncmd;
    s0 = gx_clears;
    d0 = kh1_gxm_date_draws[0] - d0; /* (each frame is listed twice: pipes.c's count and the replay) */
    CHECK("date: counted as two draws tested by the stencil", d0 == 2 * 2 && kh1_gxm_date_draws[1] == d1);
    printf("cmdbuf_test: date: %u commands, %u stencil clears, %u set-ups, %u pixels differ\n", ncmd, gx_clears,
           gx_setups, bad);
    CHECK("date: each DATE sprite a command of its own, its clear and set-up before its draw", ncmd == 3 &&
          gx_clears == 2 && gx_setups == 2 && !gx_dates);
    CHECK("date: the GXM calls with the stencil give gsmem.c's DATE pixels (RGB and alpha bit 7)", bad == 0);
    broken = date_frame(1);
    CHECK("date: without the clear the replay differs (the stencil's garbage and the first sprite's marks)",
          broken != 0 && gx_clears == s0 + 2);
    /* 2026-12-29 (#563): in the draw's own shader, which reads the pixel: the two sprites, of one state now, are one command
     * drawn in order; no clear, no set-up, so nothing that reads a copy of the target */
    scenes = gx.total.scenes;
    d0 = kh1_gxm_date_draws[0];
    kh1_drawstate_datefetch = 1;
    gx_clears = gx_setups = gx_dates = 0;
    bad = date_frame(0);
    scenes = gx.total.scenes - scenes;
    CHECK("date in the shader: counted as one draw that tests it itself", kh1_gxm_date_draws[0] == d0 && kh1_gxm_date_draws[1] == d1 + 2 * 1);
    printf("cmdbuf_test: date in the shader: %u commands, %u clears, %u set-ups, %u draws test the frame's alpha, %u scenes, "
           "%u pixels differ\n", snap_ncmd, gx_clears, gx_setups, gx_dates, scenes, bad);
    CHECK("date in the shader: one command for both sprites, no clear and no set-up", snap_ncmd == 2 && !gx_clears && !gx_setups &&
          gx_dates == 1 && scenes == 1);
    CHECK("date in the shader: gsmem.c's DATE pixels (RGB and alpha bit 7)", bad == 0);
    kh1_drawstate_datefetch = was;
}

/* ---- 2026-12-29 (#564, gxmrec.h tgtalpha): a target's alpha as a texel's ----
 * A picture drawn off screen and then into the 3D target with ALPHA 0x88 (Cs x As), as the Gummi ship's talking heads are: the
 * off-screen target keeps alpha 0x80 as 255, and the draw takes At back as 0x80.  Against the GS's own arithmetic; with
 * tgtalpha=0 the replay takes the byte, and is up to twice as bright */
static u32 tgta_diff(void) {
    u32 x, y, bad = 0;
    for (y = 0; y < 32; y++)
        for (x = 0; x < 64; x++) {
            u32 t = kh1_gsmem_read_pixel(KH1_PSMCT32, TBP, 1, x, y), want;
            want = kh1_blend_gs(0x88, 0, t, 0, KH1_PSMCT32) & 0xFFFFFF; /* DECAL: the texel, its alpha As */
            if ((img[y][x] & 0xFFFFFF) != want) {
                if (!bad++ && kh1_gxm_tgtalpha) printf("cmdbuf_test: tgtalpha: pixel (%u, %u) texel %08x GS %06x, GXM %08x\n", x, y, t, want, img[y][x]);
            }
        }
    return bad;
}
static u32 tgta_frame(void) {
    kh1_gsmem_reset();
    texels(); /* alpha 0x40 .. 0x80 */
    memset(img, 0, sizeof img);
    memset(offimg, 0, sizeof offimg);
    env();
    W(0x4C, 0x1D0 | 4 << 16, 0);          /* FRAME_1: 0x3A00, the off-screen buffer */
    W(0x18, 0, 0);                        /* XYOFFSET_1 */
    W(0x40, 63u << 16, 63u << 16);        /* SCISSOR_1 */
    W(0x00, 0x116, 0);                    /* SPRITE | TME | FST: the texels as they are */
    W(0x03, 0, 0);
    W(0x05, 0, 0);
    W(0x03, 64 * 16 | (64u * 16) << 16, 0);
    W(0x05, 64 * 16 | (64u * 16) << 16, 0);
    env();
    W(0x06, 0x3A00 | 4 << 14 | 6 << 26 | 2u << 30, 1 | 1 << 2 | 1 << 3); /* TEX0_1: that target, 64 x 64 CT32, TCC, DECAL */
    W(0x42, 0x88, 0);                     /* ALPHA_1: Cs x As */
    W(0x00, 0x156, 0);                    /* + ABE */
    W(0x03, 0, 0);
    W(0x05, x16(0) | x16(0) << 16, 0);
    W(0x03, 64 * 16 | (32u * 16) << 16, 0);
    W(0x05, x16(64) | x16(32) << 16, 0);
    use_gxm = do_replay = 1;
    kh1_pipes_frame();
    use_gxm = do_replay = 0;
    return tgta_diff();
}
static void tgtalpha(void) {
    const int was = kh1_gxm_tgtalpha;
    u32 on, off, x, y, bright = 0;
    CHECK("tgtalpha: on unless told otherwise", was == 1);
    kh1_gxm_tgtalpha = 1;
    gx_tgt = 0;
    on = tgta_frame();
    CHECK("tgtalpha: a target's picture drawn with Cs x As is the GS's", on == 0 && gx_tgt == 1);
    kh1_gxm_tgtalpha = 0;
    off = tgta_frame();
    for (y = 0; y < 32; y++)
        for (x = 0; x < 64; x++) {
            u32 t = kh1_gsmem_read_pixel(KH1_PSMCT32, TBP, 1, x, y), want = kh1_blend_gs(0x88, 0, t, 0, KH1_PSMCT32);
            bright += (img[y][x] >> 8 & 0xFF) > (want >> 8 & 0xFF);
        }
    printf("cmdbuf_test: tgtalpha: 1: %u pixels differ, 0: %u of 2048 (%u brighter)\n", on, off, bright);
    CHECK("tgtalpha=0: brighter than the GS (what the talking heads showed)", off > 1024 && bright > 1024 && gx_tgt == 1);
    kh1_gxm_tgtalpha = was;
}

/* ---- 2026-12-29 (#563, #564): draws that sample a target, each through its own generated shader ----
 * replay_gxm models the shader's part; here its text runs (shadergen.h kh1_shader_run): one texel of a target drawn over one
 * pixel by the pipelines the recorder lists for the draw, with their stencil, mask and fixed-function blend, against the GS's
 * steps (texfunc.h, atest.h, blend.h).  First the states gxmrec.c's tgt_alpha and drawstate.c's date_in_draw tell apart, with
 * the talking heads' own registers among them, then made-up ones */
enum { TS_STENCIL = 1 /* datefetch=0 */, TS_NATIVE = 2 /* a native draw */, TS_CT24 = 4 /* the texture's TEX0 is CT24: TEXA's alpha */ };
typedef struct {
    const char *name;
    u32 prim, alpha, fbmsk, test, tex_hi, rgba, frame;
    u32 texel, dst; /* the target's texel and the frame's pixel as stored (the GS's alpha 0x80 is 255) */
    u32 opt;        /* TS_* */
    u32 taken;      /* the GPU draws that take the texel's alpha back (gxmrec.c tgt_alpha) */
} TgtSt;
#define TS_AT(atst, aref, afail) (1 | (atst) << 1 | (aref) << 4 | (afail) << 12)
#define TS_HEAD (Z_ALWAYS_W | TS_AT(6, 4, 0) | 1 << 14 | 1 << 15) /* the heads' TEST: GREATER 4, DATE, DATM 1 */
#define TS_TCC (1 << 2)
#define TS_FIX 0x40u
static const TgtSt tgt_states[] = {
    { "Cs x As", 0x156, 0x88, 0, Z_ALWAYS_W, TS_TCC | 1 << 3, 0x80808080u, F_MAIN, 0xFF605040u, 0xFF203040u, 0, 1 },
    { "the frame's alpha kept", 0x156, 0x44, 0xFF000000u, Z_ALWAYS_W, TS_TCC, 0x40808080u, F_MAIN, 0xFF605040u, 0xFF203040u, 0, 1 },
    { "a CT24 frame", 0x156, 0x44, 0, Z_ALWAYS_W, TS_TCC, 0x40808080u, F_DISP, 0xFF605040u, 0xFF203040u, 0, 1 },
    { "no blend, the alpha written", 0x116, 0x44, 0, Z_ALWAYS_W, TS_TCC, 0x40808080u, F_MAIN, 0xFF605040u, 0xFF203040u, 0, 1 },
    { "the alpha test alone", 0x116, 0x44, 0xFF000000u, Z_ALWAYS_W | TS_AT(5, 0x81, 0), TS_TCC, 0x80808080u, F_MAIN, 0xFF605040u, 0xFF203040u, 0, 1 },
    { "a frame read (FBMSK FF000001)", 0x156, 0x44, 0xFF000001u, Z_ALWAYS_W, TS_TCC, 0x40808080u, F_MAIN, 0xFF605040u, 0xFF203040u, 0, 1 },
    { "a frame read whose alpha goes nowhere but the blend's own", 0x156, 0x41, 0xFF000000u, Z_ALWAYS_W, TS_TCC, 0x40808080u, F_MAIN, 0xFF605040u, 0xFF203040u, 0, 1 },
    { "the talking heads", 0x156, 0x88, 0, TS_HEAD, TS_TCC, 0x80808080u, F_MAIN, 0xFF605040u, 0xFF203040u, 0, 1 },
    { "the talking heads, the frame's bit 7 clear", 0x156, 0x88, 0, TS_HEAD, TS_TCC, 0x80808080u, F_MAIN, 0xFF605040u, 0x80203040u, 0, 1 },
    { "the talking heads by the stencil", 0x156, 0x88, 0, TS_HEAD, TS_TCC, 0x80808080u, F_MAIN, 0xFF605040u, 0xFF203040u, TS_STENCIL, 1 },
    { "the talking heads by the stencil, bit 7 clear", 0x156, 0x88, 0, TS_HEAD, TS_TCC, 0x80808080u, F_MAIN, 0xFF605040u, 0x80203040u, TS_STENCIL, 1 },
    { "a blend by FIX, the frame's alpha kept: the texel's alpha is not read", 0x156, 0x68, 0xFF000000u, Z_ALWAYS_W, TS_TCC, 0x80808080u, F_MAIN, 0xFF605040u, 0xFF203040u, 0, 0 },
    { "AFAIL FB_ONLY, the test passes", 0x156, 0x44, 0, Z_GEQUAL | TS_AT(5, 0x60, 1), TS_TCC, 0x60808080u, F_MAIN, 0xFF605040u, 0xFF203040u, 0, 2 },
    { "AFAIL FB_ONLY, the test fails", 0x156, 0x44, 0, Z_GEQUAL | TS_AT(5, 0x60, 1), TS_TCC, 0x40808080u, F_MAIN, 0xFF605040u, 0xFF203040u, 0, 2 },
    { "HIGHLIGHT", 0x156, 0x48, 0xFF000000u, Z_ALWAYS_W, TS_TCC | 2 << 3, 0x10404040u, F_MAIN, 0xFF605040u, 0xFF203040u, 0, 1 },
    { "TCC 0: the vertex's alpha", 0x156, 0x44, 0, Z_ALWAYS_W, 0, 0x40808080u, F_MAIN, 0x80605040u, 0xFF203040u, 0, 0 },
    { "a texel of alpha 0x40", 0x156, 0x44, 0, Z_ALWAYS_W, TS_TCC, 0x80808080u, F_MAIN, 0x80605040u, 0xFF203040u, 0, 1 },
    { "a native draw (the Stealth Sneak's cloak)", 0x156, 0x44, 0, Z_ALWAYS_W, TS_TCC, 0x40808080u, F_MAIN, 0xFF605040u, 0xFF203040u, TS_NATIVE, 1 },
    { "a CT24 binding: TEXA's alpha", 0x156, 0x44, 0, Z_ALWAYS_W, TS_TCC | 1 << 3, 0x80808080u, F_MAIN, 0xFF605040u, 0xFF203040u, TS_CT24, 0 },
};

static u32 ts_texel, ts_sten, ts_lost; /* the texel sampled, the pixel's stencil, shaders not generated */
static void ts_tex(void *ctx, f32 s, f32 t, f32 out[4]) {
    u32 i;
    (void)ctx, (void)s, (void)t;
    for (i = 0; i < 4; i++) out[i] = (ts_texel >> i * 8 & 0xFF) / 255.0f;
}
static u32 ts_u8(f32 v) { return v <= 0.0f ? 0 : v >= 1.0f ? 255 : (u32)(v * 255.0f + 0.5f); }

/* the pixel dst after one GPU draw of the state with pipeline k: its shader, its blend, its mask */
static u32 ts_gpu(const KH1PipeKey *k, const f32 *u, const TgtSt *s, u32 dst) {
    static char text[KH1_SHADER_TEXT];
    static KH1ShaderRun run;
    u32 i, o = 0, keep = 0;
    if (k->stencil == 1 && ts_sten != 1) return dst;
    if (!kh1_shader_frag_cg(&k->shader, text, sizeof text)) { ts_lost++; return dst; }
    memset(&run, 0, sizeof run);
    run.tex = ts_tex;
    ts_texel = k->stencil == 2 ? dst : s->texel; /* (DATE's set-up samples the target's own copy) */
    memcpy(run.v[KH1_SV_UA], u, 64);
    for (i = 0; i < 4; i++) {
        run.v[KH1_SV_COL][i] = (s->rgba >> i * 8 & 0xFF) / 255.0f;
        run.v[KH1_SV_DST][i] = (f32)(dst >> i * 8 & 0xFF);
        run.v[KH1_SV_TC][i] = i < 2 ? 0.5f : 1.0f;
    }
    kh1_shader_run(text, &run);
    if (run.bad) ts_lost++;
    if (run.discarded) return dst;
    if (k->stencil >= 2) { ts_sten = k->stencil == 2; return dst; }
    for (i = 0; i < 4; i++) {
        const f32 c = run.v[KH1_SV_OCOLOR][i], a = run.v[KH1_SV_OCOLOR][3], d = (dst >> i * 8 & 0xFF) / 255.0f, da = (dst >> 24) / 255.0f;
        const f32 sa = a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a;
        f32 v = ts_u8(c) / 255.0f;
        if (k->blend && i < 3) {
            const f32 f = k->fd == KH1_BF_ZERO ? 0.0f : k->fd == KH1_BF_ONE ? 1.0f : k->fd == KH1_BF_SRC_ALPHA ? sa :
                          k->fd == KH1_BF_ONE_MINUS_SRC_ALPHA ? 1.0f - sa : k->fd == KH1_BF_DST_ALPHA ? da : 1.0f - da;
            const f32 src = k->fs == KH1_BF_ZERO ? 0.0f : v;
            v = k->eq == KH1_BEQ_ADD ? src + d * f : k->eq == KH1_BEQ_SUBTRACT ? src - d * f : d * f - src;
        }
        o |= ts_u8(v) << i * 8;
        if (!(k->mask >> i & 1)) keep |= 0xFFu << i * 8;
    }
    return (o & ~keep) | (dst & keep);
}

/* the GS's pixel, as the port stores it */
static u32 ts_gs(const TgtSt *s) {
    const u32 psm = s->frame >> 24 & 63, tex = (s->texel & 0xFFFFFF) | (s->opt & TS_CT24 ? 0x40u : kh1_blend_load_alpha(s->texel >> 24)) << 24;
    const u32 cd = (s->dst & 0xFFFFFF) | kh1_blend_load_alpha(s->dst >> 24) << 24, cs = kh1_texfunc(s->tex_hi >> 3 & 3, s->tex_hi >> 2 & 1, tex, s->rgba);
    u32 keep = s->fbmsk, c = s->prim >> 6 & 1 ? (kh1_blend_gs(s->alpha, TS_FIX, cs, cd, psm) & 0xFFFFFF) | (cs & 0xFF000000u) : cs;
    if (psm) keep |= 0xFF000000u; /* (CT24: no alpha; what the port's target holds there is not read) */
    if ((s->test & 1) && !kh1_atest(s->test >> 1 & 7, cs >> 24, s->test >> 4 & 0xFF)) /* AFAIL: KEEP, FB_ONLY, ZB_ONLY, RGB_ONLY */
        keep |= (s->test >> 12 & 3) == 1 ? 0 : (s->test >> 12 & 3) == 3 ? 0xFF000000u : ~0u;
    if ((s->test >> 14 & 1) && !psm && cd >> 31 != (s->test >> 15 & 1)) keep = ~0u; /* DATE */
    c = (c & 0xFFFFFF) | kh1_blend_store_alpha(c >> 24) << 24;
    return (c & ~keep) | (s->dst & keep);
}

/* the state drawn through the recorder over a pixel; the pipelines of its GPU draws in ps (*np) */
static u32 ts_draw(const TgtSt *s, const KH1PipeKey **ps, u32 *np) {
    static const KH1Canvas c43 = { 1.0f, 0.0f, 0.0f, 0, 8192 };
    static f32 one[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    const u32 tex0 = 0x3A00 | 4 << 14 | 8u << 26 | (s->opt & TS_CT24 ? 1u << 20 : 0);
    const KH1PipeKey *k = 0;
    const KH1Cmd *c;
    KH1DrawRegs g;
    KH1DrawState d;
    KH1RenderPass p;
    KH1PrimAsm pa;
    KH1PaVert v, out[6];
    KH1VertCtx vc;
    KH1GpuVert gv[6];
    f32 u[16];
    u32 i, dst = s->dst;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    psprite(0x1D0 | 4 << 16, 0, 1, 0x6, 0, 255u << 16, 255u << 16, 0, 0, 256, 256); /* the target at 0x3A00 */
    memset(&g, 0, sizeof g);
    g.prim = s->prim;
    g.frame_lo = s->frame;
    g.frame_hi = s->fbmsk;
    g.zbuf_lo = 0x31000070;
    g.zbuf_hi = !(s->test >> 12 & 3);
    g.test_lo = s->test;
    g.alpha_lo = s->alpha;
    g.alpha_hi = TS_FIX;
    g.tex0_lo = tex0;
    g.tex0_hi = s->tex_hi;
    g.clamp_lo = 5;
    g.texa_lo = 0x40;
    g.texa_hi = 0x80;
    kh1_drawstate_datefetch = !(s->opt & TS_STENCIL);
    kh1_drawstate_of(&g, &d);
    kh1_target_of(s->frame, 0, g.zbuf_lo, g.zbuf_hi, s->test, S_MAIN, 0x7000, 0x7000, &c43, 1.0f, &p);
    memset(&pa, 0, sizeof pa);
    memset(&v, 0, sizeof v);
    kh1_pa_prim(&pa, s->prim);
    v.rgba = s->rgba;
    v.xy = x16(0) | x16(0) << 16;
    kh1_pa_vertex(&pa, &v, 1, out);
    v.xy = x16(64) | x16(64) << 16;
    v.uv = 64 * 16 | (64u * 16) << 16;
    kh1_pa_vertex(&pa, &v, 1, out);
    kh1_vertex_ctx(&vc, &p, g.zbuf_lo, s->prim, tex0, g.tex0_hi);
    kh1_vertex_of(&vc, out, 6, gv);
    if (s->opt & TS_NATIVE) kh1_cmd_native(&pr, &d, &p, gv, 6, one, 1, 0);
    else kh1_cmd_prim(&pr, &d, &p, gv, 6, 0x1235);
    kh1_cmd_frame(&pr);
    kh1_gxm_clear(&gxp);
    kh1_gxm_frame(&gxp, &pr);
    *np = 0;
    ts_sten = 7; /* garbage */
    if (pr.ncmd == 2) {
        c = &pr.cmd[1];
        memcpy(u, pr.uring.base + pr.uring.cur * pr.uring.slot + c->uoff, sizeof u);
        for (i = 0; i < gxp.n; i++) {
            if (gxp.call[i].op == KH1_GXM_SET_PROGRAMS) k = &gxp.pipe[gxp.call[i].pipe];
            if (gxp.call[i].op != KH1_GXM_DRAW || gxp.call[i].cmd != 1 || !k || *np == 4) continue;
            ps[(*np)++] = k;
            dst = ts_gpu(k, u, s, dst);
        }
        if (!c->samples) ts_lost++; /* (the target is what it samples) */
    }
    kh1_cmd_reset_frame(&pr);
    return dst;
}
static u32 ts_off(const TgtSt *s, u32 a, u32 b) { /* the most any channel the frame has differs */
    u32 i, worst = 0;
    for (i = 0; i < (s->frame >> 24 & 63 ? 24u : 32u); i += 8) {
        s32 q = (s32)(a >> i & 0xFF) - (s32)(b >> i & 0xFF);
        if (q < 0) q = -q;
        if ((u32)q > worst) worst = (u32)q;
    }
    return worst;
}
static u32 ts_rs = 0x2F3u * 2654435761u;
static u32 ts_rnd(u32 n) { ts_rs ^= ts_rs << 13; ts_rs ^= ts_rs >> 17; ts_rs ^= ts_rs << 5; return (ts_rs >> 3) % n; }

static void tgtstates(void) {
    static const u32 masks[] = { 0, 0, 0, 0, 0xFF000000u, 0xFF000000u, 0xFFFFFF, 0xFF, 0xFF00, 1, 0xFF000001u, 0x7F0000 };
    static const u32 as[] = { 0, 1, 2, 3, 4, 5, 0x20, 0x3F, 0x40, 0x41, 0x60, 0x7F, 0x80, 0x80, 0x80, 0x80 };
    static const u8 forms[] = { 0x44, 0x48, 0x88, 0x64, 0x68, 0x41, 0x42 };
    const int was = kh1_drawstate_datefetch, wast = kh1_gxm_tgtalpha;
    const KH1PipeKey *ps[4];
    u32 i, np, n0, got, want, bad = 0, count = 0, left = 0, inshader = 0, setup = 0;
    kh1_gxm_tgtalpha = 1;
    ts_lost = 0;
    for (i = 0; i < sizeof tgt_states / sizeof tgt_states[0]; i++) {
        const TgtSt *s = &tgt_states[i];
        n0 = kh1_gxm_tgtalpha_draws;
        got = ts_draw(s, ps, &np);
        want = ts_gs(s);
        n0 = kh1_gxm_tgtalpha_draws - n0;
        if (ts_off(s, got, want) > 1 || !np) {
            bad++;
            printf("cmdbuf_test: tgtstates: %s: GS %08x, drawn %08x by %u draws [%s]\n", s->name, want, got, np, np ? kh1_pipekey_str(ps[np - 1]) : "-");
        }
        if (n0 != s->taken) {
            count++;
            printf("cmdbuf_test: tgtstates: %s: %u draws read the target's alpha back, not %u\n", s->name, n0, s->taken);
        }
    }
    CHECK("tgtstates: each state's pixel is the GS's", !bad && !ts_lost);
    CHECK("tgtstates: a target's alpha is read back where it counts, and only there", !count);
    for (i = bad = 0; i < 4000; i++) {
        TgtSt s;
        u32 cs, C;
        memset(&s, 0, sizeof s);
        s.prim = 0x116 | (ts_rnd(4) ? 0x40 : 0);
        s.alpha = ts_rnd(2) ? forms[ts_rnd(7)] : ts_rnd(3) | ts_rnd(3) << 2 | ts_rnd(3) << 4 | ts_rnd(3) << 6;
        s.fbmsk = masks[ts_rnd(12)];
        s.frame = ts_rnd(8) ? F_MAIN : F_DISP;
        s.test = Z_ALWAYS_W | (ts_rnd(2) ? TS_AT(ts_rnd(8), as[ts_rnd(16)], ts_rnd(4)) : 0);
        if (ts_rnd(2) && s.frame == F_MAIN) s.test |= 1 << 14 | ts_rnd(2) << 15;
        s.tex_hi = (ts_rnd(4) ? TS_TCC : 0) | ts_rnd(4) << 3;
        s.rgba = ts_rnd(1 << 24) | (ts_rnd(2) ? 0x80 : as[ts_rnd(16)]) << 24;
        s.texel = ts_rnd(1 << 24) | (ts_rnd(2) ? 255 : ts_rnd(256)) << 24;
        s.dst = ts_rnd(1 << 24) | (ts_rnd(2) ? 255 : ts_rnd(256)) << 24;
        if (!ts_rnd(8)) s.opt |= TS_STENCIL;
        got = ts_draw(&s, ps, &np);
        want = ts_gs(&s);
        if (np && ps[np - 1]->blend) { /* blend.h's one limit: a fixed-function factor stops at 1.0, C = 0x80 */
            cs = kh1_texfunc(s.tex_hi >> 3 & 3, s.tex_hi >> 2 & 1, (s.texel & 0xFFFFFF) | kh1_blend_load_alpha(s.texel >> 24) << 24, s.rgba);
            C = (s.alpha >> 4 & 3) == 0 ? cs >> 24 : 0;
            if (C > 0x80) { left++; continue; }
        }
        if (s.test >> 14 & 1 && np) ps[np - 1]->stencil ? setup++ : inshader++;
        if (ts_off(&s, got, want) > 2 && bad++ < 8)
            printf("cmdbuf_test: tgtstates: PRIM %03x ALPHA %02x FBMSK %08x TEST %05x TEX0 hi %02x FRAME %08x opt %u: texel %08x colour %08x over %08x: GS %08x, "
                   "drawn %08x [%s]\n", s.prim, s.alpha, s.fbmsk, s.test, s.tex_hi, s.frame, s.opt, s.texel, s.rgba, s.dst, want, got, np ? kh1_pipekey_str(ps[np - 1]) : "-");
    }
    printf("cmdbuf_test: tgtstates: 4000 made-up states: %u differ, %u left out (As over 0x80), DATE %u in the shader, %u by the stencil\n", bad, left, inshader, setup);
    CHECK("tgtstates: made-up states: the GS's pixel, and no draw without a shader", !bad && !ts_lost && left < 800 && inshader > 800 && setup > 100);
    /* a texture that is no target: its alpha is the GS's already */
    n0 = kh1_gxm_tgtalpha_draws;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    psprite(F_MAIN, 0, 1, 0x156, 0x2000 | 1 << 14 | 6 << 26 | 2u << 30, S_MAIN, 0, 0, 64, 64);
    kh1_cmd_frame(&pr);
    kh1_gxm_clear(&gxp);
    kh1_gxm_frame(&gxp, &pr);
    for (i = np = 0; i < gxp.npipe; i++) np += gxp.pipe[i].shader.tcc == KH1_TCC_TGT;
    CHECK("tgtstates: an ordinary texture's alpha is left as it is", pr.ncmd == 1 && !pr.cmd[0].samples && gxp.npipe && !np && kh1_gxm_tgtalpha_draws == n0);
    kh1_cmd_reset_frame(&pr);
    kh1_drawstate_datefetch = was;
    kh1_gxm_tgtalpha = wast;
}

/* 2026-12-29 (#563): a DATE sprite over the whole target draws only where DATE passes: it clears neither the colour nor, with
 * its Z written under ALWAYS, the depth, however DATE is done */
extern int kh1_cmd_fillstat; /* (cmdbuf.c's opt-in fill counters: no header) */
extern u32 kh1_cmd_fill_adk[3];
static void datepass(void) {
    const int was = kh1_drawstate_datefetch, fill = kh1_cmd_fillstat;
    const u32 date = Z_ALWAYS_W | 1 << 14 | 1 << 15;
    u32 f, colour = 0, depth = 0, kinds = 0, k0;
    for (f = 0; f < 2; f++) {
        kh1_drawstate_datefetch = f;
        kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
        psprite(F_MAIN, Z_ALWAYS_W, 0, 0x6, 0, S_MAIN, 0, 0, 512, 384); /* a frame that leaves a picture and its depth */
        psprite(F_MAIN, Z_GEQUAL, 0, 0x46, 0, S_MAIN, 10, 10, 100, 100);
        kh1_cmd_frame(&pr);
        kh1_cmd_reset_frame(&pr);
        psprite(F_MAIN, date, 0, 0x6, 0, S_MAIN, 0, 0, 512, 384);
        psprite(F_MAIN, Z_GEQUAL, 0, 0x46, 0, S_MAIN, 10, 10, 100, 100);
        kh1_cmd_fillstat = 1;
        k0 = kh1_cmd_fill_adk[2];
        kh1_cmd_frame(&pr);
        kh1_cmd_fillstat = fill;
        kinds += kh1_cmd_fill_adk[2] != k0;
        printf("cmdbuf_test: datepass: datefetch=%u: %s\n", f, kh1_cmd_pass_str(&pr.pass[0]));
        depth += !pr.pass[0].zcleared && pr.pass[0].dload == KH1_LOAD_LOAD;
        kh1_cmd_reset_frame(&pr);
        kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
        psprite(F_MAIN, 0, 1, 0x6, 0, S_MAIN, 0, 0, 512, 384);
        kh1_cmd_frame(&pr);
        kh1_cmd_reset_frame(&pr);
        psprite(F_MAIN, date, 1, 0x6, 0, S_MAIN, 0, 0, 512, 384);
        kh1_cmd_frame(&pr);
        colour += !pr.pass[0].cleared && pr.pass[0].load == KH1_LOAD_LOAD;
        kh1_cmd_reset_frame(&pr);
    }
    CHECK("datepass: a full DATE sprite with its Z written: the depth is loaded, not taken as cleared", depth == 2);
    CHECK("datepass: a full DATE sprite: the picture is loaded, not taken as cleared", colour == 2);
    CHECK("datepass: fillstat counts it among the DATE draws, by the stencil or in the shader", kinds == 2);
    kh1_drawstate_datefetch = was;
}

/* ---- 2026-12-29 (#563): the Gummi ship's talking heads' own depth buffer ----
 * wm.x func_00f21260's registers: FBP 0x170 FBW 2 with ZBUF 0x1000180 (Z24, the Z written), a "clear" sprite that blends (its
 * colour stays) and writes Z 0 under ALWAYS, then the head's triangles in list order under GEQUAL.  Two flat sprites, the near
 * one first: without a depth buffer the far one covers it (Goofy's glasses over his hat) */
static const struct { u32 rgba, z; s32 x0, y0, x1, y1; } head_spr[3] = {
    { 0x80203040, 9000000, 20, 10, 80, 60 },
    { 0x80C08010, 4000000, 40, 30, 120, 100 }, /* behind it */
    { 0x8010F0A0, 9000000, 70, 50, 90, 120 },  /* the first one's Z: GEQUAL passes */
};
static u32 h16(s32 px) { return (u32)(0x7C00 + px * 16) & 0xFFFF; }
static u32 head_frame(void) {
    static u32 want[HW][HW];
    u32 i, x, y, bad = 0;
    kh1_gsmem_reset();
    memset(headimg, 0, sizeof headimg);
    memset(want, 0, sizeof want);
    env();
    W(0x4C, 0x20170, 0);              /* FRAME_1: 0x2E00, 128 wide, CT32 */
    W(0x4E, 0x01000180, 0);           /* ZBUF_1: 0x3000 Z24, written */
    W(0x40, 127u << 16, 127u << 16);  /* SCISSOR_1 */
    W(0x18, 0x7C00, 0x7C00);          /* XYOFFSET_1 */
    W(0x42, 0x44, 0);                 /* ALPHA_1: over */
    W(0x47, 0x30003, 0);              /* TEST_1: ALWAYS */
    W(0x00, 0x46, 0);                 /* SPRITE, ABE */
    W(0x01, 0, 0x3F800000);
    W(0x05, h16(0) | h16(0) << 16, 0);
    W(0x05, h16(128) | h16(128) << 16, 0);
    W(0x47, 0x5000D, 0);              /* TEST_1: alpha GREATER 0, Z GEQUAL */
    W(0x00, 0x6, 0);
    for (i = 0; i < 3; i++) {
        W(0x01, head_spr[i].rgba, 0x3F800000);
        W(0x05, h16(head_spr[i].x0) | h16(head_spr[i].y0) << 16, head_spr[i].z);
        W(0x05, h16(head_spr[i].x1) | h16(head_spr[i].y1) << 16, head_spr[i].z);
    }
    use_gxm = do_replay = 1;
    kh1_pipes_frame();
    use_gxm = do_replay = 0;
    for (y = 0; y < HW; y++)
        for (x = 0; x < HW; x++) {
            u32 z = 0;
            for (i = 0; i < 3; i++)
                if ((s32)x >= head_spr[i].x0 && (s32)x < head_spr[i].x1 && (s32)y >= head_spr[i].y0 && (s32)y < head_spr[i].y1 &&
                    head_spr[i].z >= z) {
                    z = head_spr[i].z;
                    want[y][x] = head_spr[i].rgba & 0xFFFFFF;
                }
            bad += (headimg[y][x] & 0xFFFFFF) != want[y][x];
        }
    return bad;
}
static void heads(void) {
    const KH1GxmCall *b = 0, *e = 0;
    u32 bad = head_frame(), i;
    for (i = 0; i < gx.n; i++) {
        if (gx.call[i].op == KH1_GXM_BEGIN_SCENE && gx.call[i].rt == KH1_RT_OTHER) b = &gx.call[i];
        if (gx.call[i].op == KH1_GXM_END_SCENE && b && !e) e = &gx.call[i];
    }
    printf("cmdbuf_test: heads: %s; %u pixels differ\n", b ? kh1_gxm_call_str(b) : "no scene", bad);
    CHECK("heads: the scene binds the talking heads' depth buffer, cleared by its first sprite: neither loaded nor kept",
          b && e && b->depth == KH1_DS_HEAD && b->dload == KH1_LOAD_DONT_CARE && e->dstore == KH1_STORE_DISCARD);
    CHECK("heads: what is behind stays behind, whatever the order it is drawn in", bad == 0);
}

/* ---- 2026-11-14: gxmrec.h bgkeep: a menu's background kept ----
 * Each frame: a clear of the whole 3D target, four blended sprites over all of it, a small textured sprite, then a
 * small flat sprite that moves every frame.  The frame's commands are walked twice, by a list with the kept background
 * on and by one without, and each replayed from its calls alone: the same pixels every frame, while the first has drawn
 * the two background commands once into the kept target (which starts as garbage) and copies them from then on.  A
 * background sprite's colour changed: the kept one is dropped that frame (same pixels), and made again later.  A texture
 * the background binds changed: dropped too */
static KH1GxmRec gx_keep, gx_plain;
static u32 keep_ref[IH][IW];
static u32 keep_bg, keep_tex, keep_tint, keep_frames, keep_bad, keep_first_bad;
static void blend_sprite(u32 rgba, s32 x0, s32 y0, s32 x1, s32 y1) {
    W(0x00, 0x46, 0);                /* SPRITE, flat, ABE (ALPHA_1: Cs x As + Cd) */
    W(0x01, rgba, 0x3F800000);
    W(0x05, x16(x0) | x16(y0) << 16, 0);
    W(0x05, x16(x1) | x16(y1) << 16, 0);
}
static void keep_replay(const KH1CmdRec *r) {
    u32 x, y;
    gxq = &gx_plain;
    replay_gxm(r);
    memcpy(keep_ref, img, sizeof img);
    if (r->ncmd) memset(img, 0x5A, sizeof img); /* (a list with no command draws nothing: the picture stays) */
    gxq = &gx_keep;
    replay_gxm(r);
    gxq = &gx;
    for (y = 0; y < IH; y++)
        for (x = 0; x < IW; x++)
            if (img[y][x] != keep_ref[y][x]) {
                if (!keep_bad++) keep_first_bad = keep_frames << 16 | y << 8 | x;
            }
    keep_frames++;
}
static void keep_frame(u32 f) {
    u32 i;
    env();
    flat_sprite(0x80201008, 0, 0, 512, 384);
    for (i = 0; i < 4; i++) blend_sprite((0x30u + i * 8) << 24 | (0x101820 * (i + 1) + keep_bg), -2 - (s32)i, -3, 514, 386 + (s32)i);
    W(0x42, 0x44, 0);                /* ALPHA_1: (Cs - Cd) x As + Cd: a tint over everything, a command of its own */
    blend_sprite(0x40000000u | (keep_tint ? keep_tint : 0x203040 + f * 0x010101), 0, 0, 512, 384);
    W(0x42, 0x48, 0);
    if (keep_tex) kh1_gsmem_write_pixel(KH1_PSMCT32, TBP, 1, 5, 5, 0x80000000u | keep_tex * 0x010203);
    W(0x00, 0x116, 0);
    copy(20);
    flat_sprite(0x80FFFFFF ^ f * 0x030507, 3 + (s32)f * 5, 4, 30 + (s32)f * 5, 20);
    kh1_pipes_frame();
}
static void bgkeep(void) {
    void (*h0)(const KH1CmdRec *) = kh1_pipes_frame_hook;
    u32 f, used0, built0;
    kh1_gsmem_reset();
    texels();
    kh1_gxm_clear(&gx_keep);
    kh1_gxm_clear(&gx_plain);
    gx_keep.keep.on = 1;
    kh1_pipes_frame_hook = keep_replay;
    keep_bg = keep_tex = keep_frames = keep_bad = 0;
    keep_tint = 0; /* the tint changes every frame at first (a menu fading in): the two commands before it are kept */
    for (f = 0; f < 12; f++) keep_frame(f);
    printf("cmdbuf_test: bgkeep: 12 frames: %u copied, %u kept backgrounds made, %u dropped, %u draws left out; %u pixels "
           "differ (first %06x)\n", gx_keep.keep.used, gx_keep.keep.built, gx_keep.keep.dropped, gx_keep.keep.draws_cut, keep_bad,
           keep_first_bad);
    CHECK("bgkeep: the same background for four frames is kept once and copied from the next frame on",
          gx_keep.keep.built == 1 && gx_keep.keep.used >= 6 && gx_keep.keep.dropped == 0 && gx_keep.keep.n == 2 &&
          gx_keep.keep.draws_cut == gx_keep.keep.used);
    CHECK("bgkeep: every frame's pixels are those of the list without it (the kept target started as garbage)", keep_bad == 0);
    CHECK("bgkeep: a list whose backend did not ask for it keeps nothing", gx_plain.keep.built == 0 && gx_plain.keep.used == 0);
    keep_tint = 0x302010; /* the tint settles: the three commands are kept in the two's place, the copy never missed */
    used0 = gx_keep.keep.used;
    for (f = 12; f < 20; f++) keep_frame(f);
    CHECK("bgkeep: more leading draws settled than are kept: the longer run kept in its turn, a copy in every frame",
          gx_keep.keep.built == 2 && gx_keep.keep.n == 3 && gx_keep.keep.dropped == 0 && gx_keep.keep.used == used0 + 8 &&
          keep_bad == 0);
    used0 = gx_keep.keep.used;
    keep_bg = 0x040201; /* a background sprite's colour changes: dropped in that frame, made again once it lasts */
    for (f = 20; f < 38; f++) keep_frame(f);
    CHECK("bgkeep: a changed background drops the kept one, then is kept in its turn", gx_keep.keep.dropped == 1 &&
          gx_keep.keep.built == 3 && gx_keep.keep.used > used0 && keep_bad == 0);
    built0 = gx_keep.keep.built;
    used0 = gx_keep.keep.used;
    kh1_gxm_bgkeep = 0; /* the switch off: the plain list, and nothing kept from before used after */
    for (f = 38; f < 41; f++) keep_frame(f);
    CHECK("bgkeep: bgkeep=0 draws every frame whole", gx_keep.keep.used == used0 && !gx_keep.keep.valid && keep_bad == 0);
    kh1_gxm_bgkeep = 1;
    for (f = 41; f < 53; f++) keep_frame(f);
    CHECK("bgkeep: switched on again it keeps the background anew", gx_keep.keep.built == built0 + 1 && gx_keep.keep.used > used0 &&
          keep_bad == 0);
    built0 = gx_keep.keep.built;
    used0 = gx_keep.keep.used;
    for (f = 53; f < 63; f++) { /* a frame with no draw between each two (a 30 pictures/s screen's repeats): kept all the same */
        u32 d0 = gx_keep.keep.dropped;
        kh1_pipes_frame();
        keep_frame(f);
        if (gx_keep.keep.dropped != d0) keep_bad++;
    }
    CHECK("bgkeep: lists that draw nothing into the 3D target neither drop the kept background nor stop its use",
          gx_keep.keep.built == built0 && gx_keep.keep.used == used0 + 10 && keep_bad == 0);
    printf("cmdbuf_test: bgkeep: the frames: %u copied, %u made, %u dropped; %u pixels differ\n", gx_keep.keep.used,
           gx_keep.keep.built, gx_keep.keep.dropped, keep_bad);
    kh1_pipes_frame_hook = h0;
}

/* an upload of w x h pixels in psm at block bp, width bw, to (x, y): n words of IMAGE data */
static void xupload(u32 bp, u32 bw, u32 psm, u32 x, u32 y, u32 w, u32 h, const u32 *data, u32 n) {
    W(0x50, 0, bp | bw << 16 | psm << 24);
    W(0x51, 0, x | y << 16);
    W(0x52, w, h);
    W(0x53, 0, 0);
    kh1_gsmem_image(data, n);
}

static void xsprite(s32 x0, s32 x1) {
    W(0x00, 0x116, 0); /* SPRITE | TME | FST */
    W(0x03, 0, 0);
    W(0x05, x16(x0) | x16(0) << 16, 0);
    W(0x03, 16 * 16 | (16u * 16) << 16, 0);
    W(0x05, x16(x1) | x16(16) << 16, 0);
}

#define TEX16(bp, bw, psm) ((bp) | (bw) << 14 | (psm) << 20 | 4u << 26 | 0u << 30)
#define TEX16_HI (1 | 1 << 2 | 1 << 3) /* TH 4, TCC, DECAL */

static void transfers(void) {
    static u32 a[256], b[256], cc[64], pal_t[256], idx[64];
    u32 i, x, y, bad = 0, ntex = 0, ndraw = 0, ups = 0;
    s32 d1 = -1, d2 = -1, d8 = -1, clut = -1, off_pass = -1, clut_pass = -1;
    u32 salt = use_gxm ? 0x030201 : 0; /* the gxm run's texels differ: the caches decode and fill again */
    for (i = 0; i < 256; i++) {
        a[i] = ((0x20 + i % 0x61) << 24 | (i * 3) << 16 | (255 - i) << 8 | (i * 7 & 0xFF)) ^ salt;
        b[i] = ((0x80 - i % 0x50) << 24 | (i * 5 & 0xFF) << 16 | (i * 11 & 0xFF) << 8 | (200 - i % 200)) ^ salt;
        pal_t[i] = ((i % 0x81) << 24 | (i * 13 & 0xFF) << 16 | (i ^ 0x5A) << 8 | (i * 29 & 0xFF)) ^ salt;
    }
    for (i = 0; i < 64; i++) cc[i] = (0x7F000000u | (i * 4) << 16 | 0x40 << 8 | (i * 3)) ^ salt;
    for (i = 0; i < 64; i++) /* 256 indices, bytes */
        idx[i] = ((i * 4 + 0) * 37 & 0xFF) | ((i * 4 + 1) * 37 & 0xFF) << 8 | ((i * 4 + 2) * 37 & 0xFF) << 16 |
                 (u32)((i * 4 + 3) * 37 & 0xFF) << 24;
    kh1_gsmem_reset();
    memset(img, 0, sizeof img);
    memset(offimg, 0, sizeof offimg);
    memset(clutimg, 0, sizeof clutimg);
    kh1_gs_clutcpu = 0; /* (issue 413: the CLUT pass on the GPU, as before; clutanim has the default) */
    env();
    W(0x08, 5, 0); /* CLAMP_1: CLAMP */
    xupload(0x2800, 1, KH1_PSMCT32, 0, 0, 16, 16, a, 256);       /* texture A */
    W(0x06, TEX16(0x2800, 1, KH1_PSMCT32), TEX16_HI);
    xsprite(0, 16);                                                /* the 3D target from A */
    xupload(0x2800, 1, KH1_PSMCT32, 0, 0, 16, 16, b, 256);       /* the same place: B */
    xsprite(16, 32);                                               /* from B */
    W(0x4C, 0x1D0 | 4 << 16, 0);                                   /* the off-screen buffer 0x3A00 */
    W(0x40, 255u << 16, 255u << 16);
    xsprite(0, 16);                                                /* B into it */
    W(0x4C, 0xD0 | 8 << 16, 0);
    W(0x40, 511u << 16, 383u << 16);
    W(0x06, TEX16(0x3A00, 4, KH1_PSMCT32), TEX16_HI);
    xsprite(32, 48);                                               /* the 3D target samples it */
    xupload(0x3A00, 4, KH1_PSMCT32, 4, 4, 8, 8, cc, 64);         /* an upload into the off-screen buffer */
    xsprite(48, 64);                                               /* sampled again */
    xupload(0x2900, 1, KH1_PSMCT32, 0, 0, 16, 16, pal_t, 256);   /* the CLUT pass's source */
    W(0x4C, 0x1F0 | 1 << 16, 0);                                   /* the CLUT pass 0x3E00 */
    W(0x40, 15u << 16, 15u << 16);
    W(0x06, TEX16(0x2900, 1, KH1_PSMCT32), TEX16_HI);
    xsprite(0, 16);
    xupload(0x2A00, 2, KH1_PSMT8, 0, 0, 16, 16, idx, 64);        /* an 8-bit texture */
    W(0x4C, 0xD0 | 8 << 16, 0);
    W(0x40, 511u << 16, 383u << 16);
    W(0x06, TEX16(0x2A00, 2, KH1_PSMT8), TEX16_HI | 0x3E00u << 5 | 1u << 29); /* CBP 0x3E00, CT32, CLD 1: a load */
    xsprite(64, 80);
    do_replay = 2;
    kh1_pipes_frame();
    do_replay = 0;
    kh1_gs_clutcpu = 1;
    for (i = 0; i < nxc; i++) {
        const KH1Cmd *c = &xc[i];
        printf("cmdbuf_test: transfers: %2u %s\n", i + 1, kh1_cmd_str(kh1_pipes_recorder(), c));
        if (c->kind == KH1_CMD_TEXTURE) ntex++;
        if (c->kind == KH1_CMD_UPLOAD) ups++;
        if (c->kind == KH1_CMD_CLUT) clut = (s32)i;
        if (c->kind != KH1_CMD_DRAW) continue;
        ndraw++;
        if (c->k->rt == KH1_RT_MAIN && d1 < 0) d1 = (s32)i;
        else if (c->k->rt == KH1_RT_MAIN && d2 < 0) d2 = (s32)i;
        if (c->k->rt == KH1_RT_MAIN) d8 = (s32)i;
        if (c->k->rt == KH1_RT_OFFSCREEN) off_pass = (s32)c->pass;
        if (c->k->rt == KH1_RT_CLUT) clut_pass = (s32)c->pass;
    }
    for (i = 0; i < nxp; i++) printf("cmdbuf_test: transfers: pass %u: %s\n", i + 1, kh1_cmd_pass_str(&xp[i]));
    CHECK("transfers: 7 draws, 5 uploads, one CLUT load", ndraw == 7 && ups == 5 && clut >= 0);
    CHECK("transfers: A and B are two texture entries, each decoded by a TEXTURE command before its draw",
          d1 >= 1 && d2 > d1 && xc[d1].tslot >= 0 && xc[d2].tslot >= 0 && xc[d1].tslot != xc[d2].tslot &&
          xc[d1 - 1].kind == KH1_CMD_TEXTURE && xc[d1 - 1].x.slot == xc[d1].tslot && xc[d2 - 1].kind == KH1_CMD_TEXTURE &&
          xc[d2 - 1].x.slot == xc[d2].tslot);
    CHECK("transfers: the off-screen buffer is stored (sampled, then written by an upload)", off_pass >= 0 &&
          xp[off_pass].store == KH1_STORE_STORE && xp[off_pass].why == (KH1_WHY_SAMPLED | KH1_WHY_REDRAWN));
    CHECK("transfers: the CLUT load reads the CLUT pass back (stored for it), filling a palette slot",
          clut >= 0 && xc[clut].x.src && xc[clut].x.fill && xc[clut].x.slot >= 0 && clut_pass >= 0 &&
          xp[clut_pass].store == KH1_STORE_STORE && xp[clut_pass].why == KH1_WHY_SAMPLED);
    CHECK("transfers: the indexed draw binds the loaded palette", d8 > clut && xc[d8].pslot == xc[clut].x.slot);
    CHECK("transfers: the palette read back from the CLUT pass is the palette cache's (gsmem.c's CLUT)", xpal_ok &&
          !xpal_bad);
    /* 2026-10-31: the upload into the off-screen buffer no longer splits the 3D target's scene (upload_join) */
    CHECK("transfers: counted (5 uploads, 1 CLUT load and fill, 1 target read, 1 target write, inside the scene)",
          snap_hdr.frame.uploads == 5 && snap_hdr.frame.cluts == 1 && snap_hdr.frame.pal_fills == 1 &&
          snap_hdr.frame.tgt_reads == 1 && snap_hdr.frame.tgt_writes == 1 && snap_hdr.frame.splits == 0 &&
          snap_hdr.frame.xfer_joins == 1 &&
          snap_hdr.frame.textures == ntex);
    for (y = 0; y < XH; y++)
        for (x = 0; x < 80; x++) {
            u32 g = kh1_gsmem_read_pixel(KH1_PSMCT32, 0x1A00, 8, x, y), c = img[y][x];
            g = (g & 0xFFFFFF) | kh1_blend_store_alpha(g >> 24) << 24;
            if (g != c) {
                if (!bad) printf("cmdbuf_test: transfers: pixel (%u, %u) GS %08x, commands %08x\n", x, y, g, c);
                bad++;
            }
        }
    CHECK("transfers: the list replayed gives gsmem.c's pixels (A, B, the target before and after the upload, the "
          "CLUT pass's palette)", !bad);
}

/* ---- issue 413: the palettes the texture animations cross-fade, and the ones beside them ----
 * A room's CLUTs lie in the pages the animations draw into (FRAME 0x1F0: texanim.c func_00102118, renderer-spec 4.13).
 * This is the first such room after a start: no pass has drawn there when the room uploads them.  Each frame the 3D
 * target draws a square with each of five CLUTs, then the passes blend three of them, as the game does (the next
 * frame's squares read the blend); then another room's CLUTs come into the same blocks.  The list is replayed as a GPU
 * runs it: a render target starts as zeros (vitagl.c target_make), a CLUT load with a source target takes that target's
 * pixels, any other fills its slot from the palette cache.  Every palette a square binds must be the GS's: the two that
 * nothing animates as their room uploaded them, the others A + ((B - A) x As >> 7) with the room's own alphas.  The
 * passes recorded for the GPU (clutcpu=0, all there was before) give the still ones as zeros and the others no alpha */
#define AN_N 5
#define AN_FRAMES 6
static const struct { u16 v; u8 big, anim; } an_pal[AN_N] = { /* the block past 0x3E00; 256 colours; cross-faded */
    { 8, 0, 0 }, { 4, 0, 1 }, { 5, 0, 1 }, { 32, 1, 0 }, { 36, 1, 1 }
};
static u32 an_img[64][64];                  /* the CLUT target's pixels: blocks 0x3E00 - 0x3E3F */
static u32 an_gpu[KH1_PALCACHE_SLOTS][256]; /* the GPU's palettes, by slot */
static u32 an_want[AN_N][256], an_next[AN_N][256]; /* the GS's entries for this frame's squares, and the next one's */
static u32 an_a[AN_N][256], an_b[AN_N][256];       /* the two palettes a cross-fade goes between, as uploaded */
static u32 an_draws, an_srcs, an_passes, an_wrong[AN_N], an_av;

/* block v's corner in the 64-wide frame at 0x3E00 (the game's tables D_002A45D0 / D_002A4650) */
static u32 an_x(u32 v) { return ((v & 1) | (v >> 1 & 2) | (v >> 2 & 4)) * 8; }
static u32 an_y(u32 v) { return ((v >> 1 & 1) | (v >> 2 & 2)) * 8 + v / 32 * 32; }
/* entry e's pixel in its CLUT's rectangle (CSM1: a 256-colour one has entries 8-15 and 16-23 of each 32 swapped) */
static u32 an_at(u32 e, u32 big) { return big ? (e & 0xE7) | (e & 8) << 1 | (e & 0x10) >> 1 : e; }

static u32 fetch_mod(f32 s, f32 t) { /* MODULATE with the vertex colour 0x80 and the vertex alpha an_av */
    u32 v = fetch_tex(s, t), a = (v >> 24) * an_av >> 7;
    return (v & 0xFFFFFF) | (a > 255 ? 255 : a) << 24;
}

static void replay_anim(const KH1CmdRec *r) {
    static u32 old[64][64];
    const KH1TexCache *tc = kh1_pipes_texcache();
    const KH1PalCache *pc = kh1_pipes_palcache();
    u32 i, j, e, k, x, y;
    for (i = 0; i < r->npass; i++) an_passes += r->pass[i].rt == KH1_RT_CLUT;
    for (i = 0; i < r->ncmd; i++) {
        const KH1Cmd *c = &r->cmd[i];
        const KH1GpuVert *v;
        if (c->kind == KH1_CMD_UPLOAD && c->x.dst && (r->tgt[c->x.dst - 1] & 0xFF) == KH1_RT_CLUT) {
            u32 b = (c->x.bb_hi & 0x3FFF) - 0x3E00; /* the target is there already: it takes the upload too */
            for (y = 0; y < c->x.h; y++)
                for (x = 0; x < c->x.w; x++) {
                    u32 g = kh1_gsmem_read_pixel(KH1_PSMCT32, 0x3E00 + b, 1, x, y);
                    an_img[an_y(b) + y][an_x(b) + x] = (g & 0xFFFFFF) | kh1_blend_store_alpha(g >> 24) << 24;
                }
        }
        if (c->kind == KH1_CMD_CLUT && c->x.slot >= 0) {
            u32 *p = an_gpu[c->x.slot], n = pc->slot[c->x.slot].n, b = (c->x.tex0_hi >> 5 & 0x3FFF) - 0x3E00;
            if (c->x.src) {
                an_srcs++;
                for (e = 0; e < n; e++) {
                    u32 q = an_at(e, n == 256), w = n == 256 ? 16 : 8, g = an_img[an_y(b) + q / w][an_x(b) + q % w];
                    p[e] = (g & 0xFFFFFF) | kh1_blend_load_alpha(g >> 24) << 24;
                }
            } else if (c->x.fill) {
                memcpy(p, pc->slot[c->x.slot].col, n * 4);
            }
        }
        if (c->kind != KH1_CMD_DRAW) continue;
        if (c->k->rt == KH1_RT_CLUT) { /* a pass's sprite */
            memcpy(old, an_img, sizeof old);
            rt_img = &an_img[0][0];
            rt_w = rt_h = 64;
            x_tw = 1u << (c->d->tex0_lo >> 26 & 15);
            x_th = 1u << ((c->d->tex0_lo >> 30 | c->d->tex0_hi << 2) & 15);
            x_psm = KH1_PSMCT32;
            x_img = 0;
            x_tex = c->tslot >= 0 ? tc->slot[c->tslot].tex : 0;
            fetch = fetch_mod;
            v = kh1_cmd_verts(r, c);
            for (j = 0; x_tex && j + 2 < c->nv; j += 3) {
                an_av = v[j].rgba[3];
                tri(&v[j], &v[j + 1], &v[j + 2], c->k->sx0, c->k->sy0, c->k->sx1, c->k->sy1, 1, &c->d->blend, 0, 0);
            }
            if (!(c->d->blend.mask & 8)) /* FBMSK: the target's alpha stays */
                for (y = 0; y < 64; y++)
                    for (x = 0; x < 64; x++) an_img[y][x] = (an_img[y][x] & 0xFFFFFF) | (old[y][x] & 0xFF000000u);
            fetch = texel;
            rt_img = &img[0][0];
            rt_w = IW;
            rt_h = IH;
        } else if (c->pslot >= 0) { /* a square: which one by its place, its CLUT's entries by its slot */
            v = kh1_cmd_verts(r, c);
            for (k = AN_N, j = 0; j < 3; j++) k = v[j].x / 16 < k ? (u32)(v[j].x / 16) : k;
            if (k >= AN_N) continue;
            an_draws++;
            for (e = x = 0; e < (an_pal[k].big ? 256u : 16u); e++) x += an_gpu[c->pslot][e] != an_want[k][e];
            an_wrong[k] += x != 0;
        }
    }
}

/* a room's CLUTs uploaded, and the colours its animations go between (made up) */
static void an_room(u32 room) {
    static u32 w[256];
    u32 k, e;
    for (k = 0; k < AN_N; k++) {
        u32 big = an_pal[k].big, n = big ? 256 : 16;
        for (e = 0; e < n; e++) {
            u32 s = (e + 1) * 2654435761u ^ (k + 8 * room + 1) * 40503u;
            an_want[k][e] = (s >> 7 & 0xFFFFFF) | (0x20 + (e * 5 + k * 9) % 0x61) << 24;
            an_a[k][e] = (s >> 3 & 0xFFFFFF) | 0x80000000u;
            an_b[k][e] = ((s ^ s << 9) >> 5 & 0xFFFFFF) | 0x80000000u;
            w[an_at(e, big)] = an_want[k][e];
        }
        xupload(0x3E00 + an_pal[k].v, 1, KH1_PSMCT32, 0, 0, big ? 16 : 8, big ? 16 : 2, w, n);
    }
    memcpy(an_next, an_want, sizeof an_next);
}

/* animation k's seven nodes (renderer-spec 4.13's table): A copied over the CLUT, B blended over that by `as` */
static void an_pass(u32 k, u32 as) {
    u32 big = an_pal[k].big, w = big ? 16 : 8, h = big ? 16 : 2, x = an_x(an_pal[k].v), y = an_y(an_pal[k].v), pass, e, i;
    for (pass = 0; pass < 2; pass++) {
        u32 tbp = pass ? 0x3A00 : 0x3600;
        xupload(tbp, 1, KH1_PSMCT32, 0, 0, w, h, pass ? an_b[k] : an_a[k], w * h);
        W(0x4C, 0x1F0 | 1 << 16, 0xFF000000u); /* FRAME_1: the CLUTs' pages, the alpha kept */
        W(0x4E, 0x31000070, 1);
        W(0x47, 0x30000, 0);                   /* ZTST ALWAYS */
        W(0x14, 0, 0);
        W(0x3F, 0, 0);
        W(0x06, tbp | 1 << 14 | (big ? 4u << 26 : 3u << 26 | 1u << 30), (big ? 1 : 0) | 1 << 2); /* TCC, MODULATE */
        W(0x42, 0x44, 0);                      /* (Cs - Cd) x As >> 7 + Cd */
        W(0x00, 0x116 | pass << 6, 0);
        W(0x01, 0x808080 | (pass ? as : 0x80u) << 24, 0x3F800000);
        W(0x03, 0, 0);
        W(0x05, x16((s32)x) | x16((s32)y) << 16, 0);
        W(0x03, w * 16 | h * 16 << 16, 0);
        W(0x05, x16((s32)(x + w)) | x16((s32)(y + h)) << 16, 0);
    }
    for (e = 0; e < w * h; e++) {
        u32 q = an_at(e, big), v = an_want[k][e] & 0xFF000000u;
        for (i = 0; i < 24; i += 8) {
            s32 ca = an_a[k][q] >> i & 0xFF, cb = an_b[k][q] >> i & 0xFF, m = (cb - ca) * (s32)as;
            s32 c = ca + (m >= 0 ? m >> 7 : -((-m + 127) >> 7));
            v |= (u32)(c < 0 ? 0 : c > 255 ? 255 : c) << i;
        }
        an_next[k][e] = v;
    }
}

static void an_run(int cpu) {
    static const u8 as[AN_FRAMES] = { 1, 65, 129, 90, 33, 110 }; /* f10 + 1 */
    static u32 idx[64];
    u32 f, k, moved = 0, still, anim, n0 = kh1_gs_clutcpu_n[0], n1 = kh1_gs_clutcpu_n[1];
    kh1_gs_clutcpu = cpu;
    kh1_gsmem_reset(); /* (the GPU's side stays: an_img, an_gpu) */
    memset(an_wrong, 0, sizeof an_wrong);
    an_draws = an_srcs = an_passes = 0;
    for (k = 0; k < 64; k++) idx[k] = 0x76543210u ^ k * 0x11111111u;
    env();
    xupload(0x2A00, 2, KH1_PSMT4, 0, 0, 16, 16, idx, 32);
    xupload(0x2B00, 2, KH1_PSMT8, 0, 0, 16, 16, idx, 64);
    for (f = 0; f < AN_FRAMES; f++) {
        if (f == 0 || f == 4) an_room(f / 4);
        env();
        W(0x08, 5, 0);
        for (k = 0; k < AN_N; k++) {
            W(0x06, an_pal[k].big ? TEX16(0x2B00, 2, KH1_PSMT8) : TEX16(0x2A00, 2, KH1_PSMT4),
              TEX16_HI | (0x3E00u + an_pal[k].v) << 5 | 1u << 29);
            xsprite((s32)k * 16, (s32)k * 16 + 16);
        }
        for (k = 0; k < AN_N; k++)
            if (an_pal[k].anim) an_pass(k, as[f]);
        env();
        do_replay = 3;
        kh1_pipes_frame();
        do_replay = 0;
        for (k = 0; k < AN_N; k++) moved += an_next[k][3] != an_want[k][3];
        memcpy(an_want, an_next, sizeof an_want);
    }
    kh1_gs_clutcpu = 1;
    still = an_wrong[0] + an_wrong[3];
    anim = an_wrong[1] + an_wrong[2] + an_wrong[4];
    printf("cmdbuf_test: clutanim clutcpu=%d: %u squares: %u with a wrong still palette, %u with a wrong animated one; %u CLUT "
           "passes, %u palettes read back; %u sprites kept from the recorder, %u refused by the model\n", cpu, an_draws,
           still, anim, an_passes, an_srcs, kh1_gs_clutcpu_n[0] - n0, kh1_gs_clutcpu_n[1] - n1);
    if (cpu) {
        CHECK("clutanim: a palette nothing animates is the room's, beside animated ones in its page", an_draws == AN_N * AN_FRAMES &&
              !still);
        CHECK("clutanim: an animated one is the GS's cross-fade with the room's alphas, another each frame", !anim &&
              moved == 3 * AN_FRAMES);
        CHECK("clutanim: no CLUT pass and no palette read back from a target", !an_passes && !an_srcs);
        CHECK("clutanim: every sprite drawn by the GS memory model", kh1_gs_clutcpu_n[0] - n0 == 2 * 3 * AN_FRAMES &&
              kh1_gs_clutcpu_n[1] == n1);
    } else {
        CHECK("clutanim: clutcpu=0: the passes on the GPU and the palettes read back from them, as before", an_passes &&
              an_srcs && kh1_gs_clutcpu_n[0] == n0);
    }
}
static void clutanim(void) {
    an_run(1); /* (first: the recorder has no CLUT target yet, as after a start) */
    an_run(0);
}

/* 2026-10-31 (cmdbuf.h): an upload into another target between draws on the 3D target leaves one pass (the Dive's
 * particle textures in the slot capture's pages); a draw that then samples that target reads GS memory's texels
 * (the upload marked its pages the CPU's, cpu_pages), so it stays in the pass too */
static void upload_join(void) {
    static u32 a[256], cc[64];
    u32 i, x, y, bad = 0, main_passes = 0, ndraw = 0;
    for (i = 0; i < 256; i++) a[i] = 0x80000000u | (i * 3) << 16 | (255 - i) << 8 | (i * 7 & 0xFF);
    for (i = 0; i < 64; i++) cc[i] = 0x7F000000u | (i * 4) << 16 | 0x40 << 8 | (i * 3);
    kh1_gsmem_reset();
    memset(img, 0, sizeof img);
    memset(offimg, 0, sizeof offimg);
    env();
    W(0x08, 5, 0);
    xupload(0x2800, 1, KH1_PSMCT32, 0, 0, 16, 16, a, 256);       /* texture A */
    W(0x06, TEX16(0x2800, 1, KH1_PSMCT32), TEX16_HI);
    W(0x4C, 0x1D0 | 4 << 16, 0);                                   /* the off-screen buffer: a target this frame */
    W(0x40, 255u << 16, 255u << 16);
    xsprite(0, 16);
    W(0x4C, 0xD0 | 8 << 16, 0);                                    /* the 3D target */
    W(0x40, 511u << 16, 383u << 16);
    xsprite(0, 16);
    xupload(0x3A00, 4, KH1_PSMCT32, 4, 4, 8, 8, cc, 64);         /* into the off-screen buffer */
    xsprite(16, 32);                                               /* the same scene */
    xupload(0x3A00, 4, KH1_PSMCT32, 0, 0, 8, 8, cc, 64);
    W(0x06, TEX16(0x3A00, 4, KH1_PSMCT32), TEX16_HI);
    xsprite(32, 48);                                               /* samples what the upload wrote (GS memory's) */
    do_replay = 2;
    kh1_pipes_frame();
    do_replay = 0;
    for (i = 0; i < nxp; i++) {
        printf("cmdbuf_test: upload join: pass %u: %s\n", i + 1, kh1_cmd_pass_str(&xp[i]));
        if (xp[i].rt == KH1_RT_MAIN) main_passes++;
    }
    for (i = 0; i < nxc; i++)
        if (xc[i].kind == KH1_CMD_DRAW && xc[i].k->rt == KH1_RT_MAIN) ndraw++;
    CHECK("upload join: 3 draws on the 3D target in one pass, the last reading the uploaded texels from GS memory",
          ndraw == 3 && main_passes == 1 && nxp == 2 && xp[1].ndraw == 3 && !xc[nxc - 1].samples);
    CHECK("upload join: counted (two uploads inside the scene, no split)", snap_hdr.frame.xfer_joins == 2 &&
          snap_hdr.frame.splits == 0);
    for (y = 0; y < XH; y++)
        for (x = 0; x < 48; x++) {
            u32 g = kh1_gsmem_read_pixel(KH1_PSMCT32, 0x1A00, 8, x, y), c = img[y][x];
            g = (g & 0xFFFFFF) | kh1_blend_store_alpha(g >> 24) << 24;
            if (g != c) {
                if (!bad) printf("cmdbuf_test: upload join: pixel (%u, %u) GS %08x, commands %08x\n", x, y, g, c);
                bad++;
            }
        }
    CHECK("upload join: the list replayed gives gsmem.c's pixels", !bad);
}

/* ---- 2026-11-01: native runs joined into one draw (cmdbuf.c nat_join) ---- */
static void nstate(KH1DrawState *d, KH1RenderPass *p) {
    static const KH1Canvas c43 = { 1.0f, 0.0f, 0.0f, 0, 8192 };
    KH1DrawRegs g;
    memset(&g, 0, sizeof g);
    g.prim = 0x3; /* a flat TRIANGLE */
    g.frame_lo = F_MAIN;
    g.zbuf_lo = 0x31000070;
    g.test_lo = Z_GEQUAL;
    g.alpha_lo = 0x44;
    kh1_drawstate_of(&g, d);
    kh1_target_of(F_MAIN, 0, g.zbuf_lo, g.zbuf_hi, Z_GEQUAL, S_MAIN, 0x7000, 0x7000, &c43, 1.0f, p);
}

static void nrun(const KH1DrawState *d, const KH1RenderPass *p, u32 nv, u32 nmat, u32 seed, u32 cull) {
    KH1GpuVert v[12];
    f32 m[8 * 16];
    u32 i;
    memset(v, 0, sizeof v);
    for (i = 0; i < nv; i++) {
        v[i].x = (f32)(seed + i);
        v[i].pad[0] = (u8)(i % nmat);
    }
    for (i = 0; i < nmat * 16; i++) m[i] = (f32)(seed * 100 + i);
    kh1_cmd_native(&pr, d, p, v, nv, m, nmat, cull);
}

/* ---- 2026-11-16 (cmdptr, docs/cmd-state-ptr.md): draw commands of one state point at one kept record and one uniform
 * slot (cmdptr=1), or each at its own (0); the same bytes either way, and a copy for the submit (kh1_cmd_copy_cmds)
 * points at its own records ---- */
static KH1CmdRec cp_rec;
static void cmdptr(void) {
    KH1DrawState d;
    KH1RenderPass p;
    u32 save = kh1_cmd_natjoin, mode, i, same, ok = 1;
    int sc = kh1_cmd_cmdptr;
    const u8 *ub;
    nstate(&d, &p);
    for (mode = 0; mode < 2; mode++) {
        kh1_cmd_natjoin = 0; /* (each run a draw of its own) */
        kh1_cmd_cmdptr = (int)mode;
        kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
        nrun(&d, &p, 3, 1, 1, KH1_NAT_CULL_CCW);
        nrun(&d, &p, 3, 1, 2, KH1_NAT_CULL_CCW);
        nrun(&d, &p, 3, 2, 3, KH1_NAT_CULL_CCW);
        ub = pr.uring.base + pr.uring.cur * pr.uring.slot;
        same = pr.ncmd == 3;
        for (i = 1; same && i < 3; i++)
            same = !memcmp(pr.cmd[i].k, pr.cmd[0].k, sizeof *pr.cmd[0].k) &&
                   !memcmp(pr.cmd[i].d, pr.cmd[0].d, sizeof *pr.cmd[0].d) &&
                   !memcmp(ub + pr.cmd[i].uoff, ub + pr.cmd[0].uoff, 64) && !pr.cmd[i].lost;
        CHECK(mode ? "cmdptr=1: three draws of one state, the same key, state and uniform bytes"
                   : "cmdptr=0: three draws of one state, the same key, state and uniform bytes", same);
        if (mode)
            CHECK("cmdptr=1: the three point at one record and one uniform slot", pr.nst == 1 &&
                  pr.cmd[1].k == pr.cmd[0].k && pr.cmd[2].d == pr.cmd[0].d && pr.cmd[1].uoff == pr.cmd[0].uoff &&
                  pr.cmd[2].uoff == pr.cmd[0].uoff && pr.cmd[0].moff != pr.cmd[1].moff);
        else
            CHECK("cmdptr=0: each its own record and uniform slot", pr.nst == 3 && pr.cmd[1].k != pr.cmd[0].k &&
                  pr.cmd[1].uoff != pr.cmd[0].uoff && pr.cmd[2].uoff != pr.cmd[1].uoff);
    }
    kh1_cmd_upload(&pr, 0, 0, 0x2000 | 1 << 16, 0, 0, 8, 8); /* (a transfer: its key and state read as zeros) */
    CHECK("cmdptr: a transfer's key and state are zeros", pr.ncmd == 4 && pr.cmd[3].k == &kh1_cmd_nostate.k &&
          !pr.cmd[3].d->n && !pr.cmd[3].k->rt);
    kh1_cmd_copy_cmds(&cp_rec, &pr);
    for (i = 0; i < 3; i++)
        if ((const u8 *)cp_rec.cmd[i].k < (const u8 *)cp_rec.st || (const u8 *)cp_rec.cmd[i].k >= (const u8 *)(cp_rec.st + cp_rec.nst) ||
            cp_rec.cmd[i].d != &((const KH1CmdState *)(const void *)cp_rec.cmd[i].k)->d ||
            memcmp(cp_rec.cmd[i].k, pr.cmd[i].k, sizeof *pr.cmd[i].k))
            ok = 0;
    CHECK("cmdptr: the copy's commands point at its own records, the same bytes", ok && cp_rec.nst == pr.nst &&
          cp_rec.cmd[3].k == &kh1_cmd_nostate.k);
    printf("cmdbuf_test: cmdptr: %u records made, %u kept, %u uniform slots kept, %u widened copies\n", kh1_cmd_cmdptr_new,
           kh1_cmd_cmdptr_kept, kh1_cmd_cmdptr_ukept, kh1_cmd_cmdptr_cow);
    kh1_cmd_natjoin = save;
    kh1_cmd_cmdptr = sc;
}

extern int kh1_cmd_tgtpsm;
extern volatile u32 kh1_cmd_tp_checked, kh1_cmd_tp_bad;
/* ---- #486 (tgtpsm): a transfer's targets by the pages its own format puts its rectangle in.  The 3D target is pages
 * 0xD0-0x12F here; psm, page of the buffer (8 wide), rectangle, and whether it lies in the target, by gsmem.c's layout ---- */
static void tgtpsm(void) {
    static const struct { const char *what; u32 psm, bp, x, y, w, h, in; } c[] = {
        { "CT32 in the target", KH1_PSMCT32, 0xD0 * 32, 0, 0, 8, 8, 1 },
        { "CT32 just below the target", KH1_PSMCT32, 0xC8 * 32, 0, 0, 512, 32, 0 },
        { "T8 below the target (CT32 pages: in it)", KH1_PSMT8, 0xC0 * 32, 0, 64, 128, 64, 0 },
        { "T8 in the target (CT32 pages: past it)", KH1_PSMT8, 0x128 * 32, 0, 32, 16, 16, 1 },
        { "T4 below the target (room 5's copies; CT32 pages: in it)", KH1_PSMT4, 0xC8 * 32, 0, 64, 128, 64, 0 },
        { "T4 in the target (CT32 pages: past it)", KH1_PSMT4, 0x128 * 32, 0, 64, 32, 16, 1 },
    };
    KH1DrawState d;
    KH1RenderPass p;
    u32 i, dir, seed = 1, bad0;
    int save = kh1_cmd_tgtpsm, sj = kh1_cmd_natjoin, sr = kh1_cmd_rbjoin;
    char what[160];
    nstate(&d, &p);
    kh1_cmd_natjoin = 0;
    for (i = 0; i < sizeof c / sizeof c[0]; i++)
        for (dir = 0; dir < 3; dir += 2) { /* an upload, a copy within the buffer */
            u32 bb = c[i].bp | 8 << 16 | c[i].psm << 24, pos = c[i].x | c[i].y << 16;
            kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
            nrun(&d, &p, 3, 1, 1, KH1_NAT_CULL_CCW);
            kh1_cmd_upload(&pr, dir, dir ? bb : 0, bb, dir ? pos : 0, pos, c[i].w, c[i].h);
            nrun(&d, &p, 3, 1, 2, KH1_NAT_CULL_CCW);
            sprintf(what, "tgtpsm: %s, %s: %s", dir ? "a copy" : "an upload", c[i].what,
                    c[i].in ? "named, the scene ends" : "none named, the scene goes on");
            CHECK(what, pr.ncmd == 3 && pr.cmd[1].x.dst == c[i].in && pr.cmd[1].x.src == (dir ? c[i].in : 0) &&
                  pr.npass == 1 + c[i].in && pr.frame.splits == c[i].in);
        }
    /* a CLUT load: 16 x 16 CT32 is 4 blocks; from block 30 of the page before the target its last two are the target's */
    kh1_cmd_rbjoin = 1;
    for (i = 0; i < 2; i++) {
        kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
        nrun(&d, &p, 3, 1, 1, KH1_NAT_CULL_CCW);
        kh1_cmd_clut(&pr, (u32)KH1_PSMT8 << 20, (0xCF * 32 + (i ? 30 : 28)) << 5, 0, 1);
        CHECK(i ? "tgtpsm: a CLUT whose last blocks are the target's: read from it" :
                  "tgtpsm: a CLUT that ends right below the target: GS memory's", pr.cmd[1].x.src == i);
    }
    /* any rectangle of any format against gsmem.c's addresses (tgtpsm=2) */
    kh1_cmd_tgtpsm = 2;
    bad0 = kh1_cmd_tp_bad;
    for (i = 0; i < 20000; i++) {
        static const u8 fm[] = { 0x00, 0x01, 0x02, 0x0A, 0x13, 0x14, 0x1B, 0x24, 0x2C, 0x30, 0x31, 0x32, 0x3A };
        u32 q[6], k;
        for (k = 0; k < 6; k++) q[k] = (seed = seed * 1103515245u + 12345u) >> 12;
        if (!(i & 63)) {
            kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
            nrun(&d, &p, 3, 1, 1, KH1_NAT_CULL_CCW);
        }
        kh1_cmd_upload(&pr, 0, 0, (q[0] & 0x3FFF & (i & 1 ? ~31u : ~0u)) | (q[1] % 17) << 16 | (u32)fm[q[2] % sizeof fm] << 24, 0,
                       (q[3] & 511) | (q[4] & 511) << 16, 1 + q[5] % 160, 1 + (q[5] >> 8) % 160);
    }
    CHECK("tgtpsm=2: 20000 rectangles of 13 formats, the pages as gsmem.c's addresses give them",
          kh1_cmd_tp_checked >= 20000 && kh1_cmd_tp_bad == bad0);
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    kh1_cmd_tgtpsm = save;
    kh1_cmd_natjoin = sj;
    kh1_cmd_rbjoin = sr;
}

static void natjoin(void) {
    KH1DrawState d;
    KH1RenderPass p;
    const KH1Cmd *c;
    const KH1GpuVert *v;
    const f32 *m;
    u32 i, ok = 1, save = kh1_cmd_natjoin;
    nstate(&d, &p);
    kh1_cmd_natjoin = 1;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    nrun(&d, &p, 6, 2, 1, KH1_NAT_CULL_CCW);
    nrun(&d, &p, 3, 3, 2, KH1_NAT_CULL_CCW);
    nrun(&d, &p, 3, 1, 3, KH1_NAT_CULL_NONE); /* another cull mode: a draw of its own */
    CHECK("natjoin: two runs of one state in one draw, another cull mode in its own", pr.ncmd == 2 &&
          pr.cmd[0].nv == 9 && pr.cmd[0].nmat == 5 && pr.cmd[0].prims == 2 && pr.cmd[1].nv == 3 && pr.cmd[1].nmat == 1);
    c = &pr.cmd[0];
    v = kh1_cmd_verts(&pr, c);
    m = (const f32 *)(pr.uring.base + pr.uring.cur * pr.uring.slot + c->moff);
    for (i = 0; i < 9; i++) ok &= v[i].x == (f32)(i < 6 ? 1 + i : 2 + i - 6) && v[i].pad[0] == (i < 6 ? i % 2 : 2 + (i - 6) % 3);
    for (i = 0; i < 5 * 16; i++) ok &= m[i] == (f32)(i < 32 ? 100 + i : 200 + i - 32);
    CHECK("natjoin: the vertices and matrices in order, the second run's indices past the first's matrices", ok);
    kh1_cmd_upload(&pr, 0, 0, 0x3A00 | 4 << 16, 0, 0, 8, 8);
    nrun(&d, &p, 3, 1, 4, KH1_NAT_CULL_NONE); /* after a transfer: its own */
    CHECK("natjoin: not across a transfer", pr.ncmd == 4 && pr.cmd[3].nv == 3);
    /* 1 + 4 k matrices while they fit KH1_NAT_MATS, then 4 more: past it (32: 1 + 28; 64: 1 + 60) */
    for (i = 0; i < (KH1_NAT_MATS - 1) / 4 + 1; i++) nrun(&d, &p, 3, 4, 5 + i, KH1_NAT_CULL_NONE);
    CHECK("natjoin: at most KH1_NAT_MATS matrices a draw", pr.ncmd == 5 && pr.cmd[3].nmat == 1 + (KH1_NAT_MATS - 1) / 4 * 4 &&
          pr.cmd[4].nmat == 4);
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    kh1_cmd_natjoin = 0;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    nrun(&d, &p, 6, 2, 1, KH1_NAT_CULL_CCW);
    nrun(&d, &p, 3, 3, 2, KH1_NAT_CULL_CCW);
    CHECK("natjoin=0: a draw a run", pr.ncmd == 2 && pr.cmd[1].nmat == 3 && kh1_cmd_verts(&pr, &pr.cmd[1])[0].pad[0] == 0);
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    kh1_cmd_natjoin = (int)save;
}

/* ---- 2026-11-02: cached runs joined into one draw (cmdbuf.c vb_join) ---- */
static KH1GpuVert vb_arena[64];
static u32 kept_ix[6] = { 0, 1, 2, 2, 1, 3 };

static void vbrun(const KH1DrawState *d, const KH1RenderPass *p, u32 at, const u16 *xi, u32 n, u32 nmat, u32 home, u32 seed) {
    f32 m[4 * 16];
    u32 i;
    for (i = 0; i < nmat * 16; i++) m[i] = (f32)(seed * 100 + i);
    kh1_cmd_native_vb(&pr, d, p, &vb_arena[at], xi, n, m, nmat, home, KH1_NAT_CULL_CCW, seed);
}

static void natvbjoin(void) {
    static const u16 xa[6] = { 0, 1, 2, 2, 1, 3 }, xb[3] = { 0, 2, 1 };
    static const u32 want[12] = { 0, 1, 2, 2, 1, 3, 10, 12, 11, 20, 22, 21 }; /* (2026-11-08: from the first run's entry) */
    KH1DrawState d;
    KH1RenderPass p;
    const KH1Cmd *c;
    const u32 *ix;
    const f32 *m;
    u32 i, ok = 1, save = kh1_cmd_natvbjoin, overlap_save = kh1_cmd_natvboverlap;
    u32 bound0[KH1_NATVB_BOUND_COUNT], clut0[KH1_NATVB_CLUT_COUNT], keep0[KH1_NATVB_KEEP_COUNT], nojoin0;
    u8 *mem_save = kh1_natvb_mem;
    u8 *jc_mem_save = kh1_natjc_mem;
    u32 jc_bytes_save = kh1_natjc_bytes, ext_save = (u32)kh1_cmd_natjcext;
    nstate(&d, &p);
    kh1_natvb_mem = (u8 *)vb_arena;
    kh1_cmd_natvbjoin = 1;
    memcpy(bound0, kh1_cmd_natvb_boundary, sizeof bound0);
    memcpy(clut0, kh1_cmd_natvb_clut, sizeof clut0);
    memcpy(keep0, kh1_cmd_natvb_keep, sizeof keep0);
    nojoin0 = kh1_cmd_natvb_nojoin[0];
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    vbrun(&d, &p, 10, xa, 6, 2, 0, 1);
    CHECK("natvbjoin: one cached run reads its entry's 16-bit indices", pr.ncmd == 1 && pr.cmd[0].xi == xa &&
          pr.cmd[0].xv == &vb_arena[10] && !pr.cmd[0].xi32 && pr.cmd[0].nmat == 2 && pr.cmd[0].mlo == 0);
    vbrun(&d, &p, 20, xb, 3, 1, 2, 2);  /* home 2: right after the draw's matrices */
    vbrun(&d, &p, 30, xb, 3, 2, 5, 3);  /* home 5: slots 3 and 4 left unread */
    vbrun(&d, &p, 40, xb, 3, 1, 0, 4);  /* home 0: before the draw's end, a draw of its own */
    c = &pr.cmd[0];
    CHECK("natvbjoin: runs whose homes follow in one draw, an earlier home in its own", pr.ncmd == 2 && c->xi32 &&
          !c->xi && c->xv == &vb_arena[10] && c->nv == 12 && c->nmat == 7 && c->mlo == 0 && c->prims == 3 &&
          pr.cmd[1].nmat == 1 && pr.cmd[1].xv == &vb_arena[40]);
    ix = (const u32 *)(const void *)kh1_cmd_verts(&pr, c);
    m = (const f32 *)(pr.uring.base + pr.uring.cur * pr.uring.slot + c->moff);
    for (i = 0; i < 12; i++) ok &= ix[i] == want[i];
    for (i = 0; i < 7 * 16; i++)
        ok &= m[i] == (i < 32 ? (f32)(100 + i) : i < 48 ? (f32)(200 + i - 32) : i < 80 ? 0.0f : (f32)(300 + i - 80));
    CHECK("natvbjoin: 32-bit indices from the first run's entry, each run's matrices at its home", ok);
    kh1_cmd_upload(&pr, 0, 0, 0x3A00 | 4 << 16, 0, 0, 8, 8);
    vbrun(&d, &p, 50, xb, 3, 2, 30, 5);
    c = &pr.cmd[3];
    m = (const f32 *)(pr.uring.base + pr.uring.cur * pr.uring.slot + c->moff);
    CHECK("natvbjoin: a run alone after a transfer, its matrices from its home", pr.ncmd == 4 && c->mlo == 30 &&
          c->nmat == 32 && c->xi == xb && m[0] == 500.0f && m[31] == 531.0f);
    CHECK("natvb boundary: first run and upload are classified exactly",
          kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_NO_CUR] == bound0[KH1_NATVB_BOUND_NO_CUR] + 1 &&
          kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_UPLOAD] == bound0[KH1_NATVB_BOUND_UPLOAD] + 1);
    vbrun(&d, &p, 60, xb, 3, 1, 31, 6); /* past 32 matrices: its own */
    CHECK("natvbjoin: at most KH1_NAT_MATS matrices a draw", pr.ncmd == 5 && pr.cmd[4].mlo == 31);
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    vbrun(&d, &p, 10, xa, 6, 2, 0, 9);
    pr.cmd[0].xi32 = 2; /* the public representation of a kept index-list draw */
    pr.cmd[0].xkeep = KH1_KEEP_BJK;
    vbrun(&d, &p, 20, xb, 3, 1, 2, 10);
    CHECK("natvb boundary: a kept index-list draw is classified separately",
          kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_KEPT] == bound0[KH1_NATVB_BOUND_KEPT] + 1 &&
          kh1_cmd_natvb_keep[KH1_NATVB_KEEP_BJK] == keep0[KH1_NATVB_KEEP_BJK] + 1 &&
          kh1_cmd_natvb_keep[KH1_NATVB_KEEP_BJK_COMPAT] == keep0[KH1_NATVB_KEEP_BJK_COMPAT] + 1);
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    kh1_natjc_mem = (u8 *)(void *)kept_ix;
    kh1_natjc_bytes = sizeof kept_ix;
    kh1_cmd_natjcext = 1;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    {
        u32 l0 = kh1_cmd_natjcext_lists, b0 = kh1_cmd_natjcext_bytes, j0 = kh1_cmd_natjcext_joins;
        static const u32 want_ext[9] = { 0, 1, 2, 2, 1, 3, 10, 12, 11 };
        vbrun(&d, &p, 10, xa, 6, 2, 0, 17);
        pr.cmd[0].xi = 0;
        pr.cmd[0].xi32 = 2;
        pr.cmd[0].xkeep = KH1_KEEP_JC;
        pr.cmd[0].xoff = 0;
        vbrun(&d, &p, 20, xb, 3, 1, 2, 18);
        ix = (const u32 *)(const void *)kh1_cmd_verts(&pr, &pr.cmd[0]);
        ok = pr.ncmd == 1 && pr.cmd[0].xi32 == 1 && pr.cmd[0].nv == 9 && pr.cmd[0].prims == 2;
        for (i = 0; i < 9; i++) ok &= ix[i] == want_ext[i];
        CHECK("natjcext: a compatible natjc list is copied once and the following run joins it",
              ok && kh1_cmd_natjcext_lists == l0 + 1 && kh1_cmd_natjcext_bytes == b0 + sizeof kept_ix &&
              kh1_cmd_natjcext_joins == j0 + 1);
    }
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    kh1_cmd_natjcext = 0;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    vbrun(&d, &p, 10, xa, 6, 2, 0, 19);
    pr.cmd[0].xi = 0;
    pr.cmd[0].xi32 = 2;
    pr.cmd[0].xkeep = KH1_KEEP_JC;
    pr.cmd[0].xoff = 0;
    vbrun(&d, &p, 20, xb, 3, 1, 2, 20);
    CHECK("natjcext=0: the kept draw and following cached run remain separate", pr.ncmd == 2 && pr.cmd[0].xi32 == 2);
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    kh1_cmd_natjcext = 1;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    {
        u32 n0 = kh1_cmd_natjcext_noroom;
        vbrun(&d, &p, 10, xa, 6, 2, 0, 21);
        pr.cmd[0].xi = 0;
        pr.cmd[0].xi32 = 2;
        pr.cmd[0].xkeep = KH1_KEEP_JC;
        pr.cmd[0].xoff = sizeof kept_ix; /* deliberately outside the list arena */
        vbrun(&d, &p, 20, xb, 3, 1, 2, 22);
        CHECK("natjcext: an unavailable kept list remains unchanged and falls back",
              pr.ncmd == 2 && pr.cmd[0].xi32 == 2 && pr.cmd[0].xkeep == KH1_KEEP_JC &&
              kh1_cmd_natjcext_noroom == n0 + 1);
        pr.cmd[0].xoff = 0; /* keep the synthetic command valid for frame analysis */
    }
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    /* Main's explicit UV scale also excludes kept-list extension, even
     * when the older wide-target flag is clear. Preserve both producers. */
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    vbrun(&d, &p, 10, xa, 6, 2, 0, 23);
    pr.cmd[0].xi = 0;
    pr.cmd[0].xi32 = 2;
    pr.cmd[0].xkeep = KH1_KEEP_JC;
    pr.cmd[0].xoff = 0;
    pr.cmd[0].wtex = 0;
    pr.cmd[0].sk = 2.0f;
    vbrun(&d, &p, 20, xb, 3, 1, 2, 24);
    CHECK("natjcext: UV-scaled kept geometry cannot join an unscaled run",
          pr.ncmd == 2 && pr.cmd[0].xi32 == 2 && pr.cmd[0].nv == 6);
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    kh1_cmd_natjcext = (int)ext_save;
    kh1_natjc_mem = jc_mem_save;
    kh1_natjc_bytes = jc_bytes_save;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    vbrun(&d, &p, 10, xa, 6, 2, 0, 11);
    kh1_cmd_palette(&pr, 0, 0, 3, 0); /* emits no GXM operation; this draw is untextured */
    vbrun(&d, &p, 20, xb, 3, 1, 2, 12);
    CHECK("natvb CLUT boundary: a single no-op irrelevant to an untextured draw is a state-compatible candidate",
          kh1_cmd_natvb_clut[KH1_NATVB_CLUT_NOOP] == clut0[KH1_NATVB_CLUT_NOOP] + 1 &&
          kh1_cmd_natvb_clut[KH1_NATVB_CLUT_SINGLE] == clut0[KH1_NATVB_CLUT_SINGLE] + 1 &&
          kh1_cmd_natvb_clut[KH1_NATVB_CLUT_REDUNDANT] == clut0[KH1_NATVB_CLUT_REDUNDANT] + 1 &&
          kh1_cmd_natvb_clut[KH1_NATVB_CLUT_STATE_COMPAT] == clut0[KH1_NATVB_CLUT_STATE_COMPAT] + 1);
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    vbrun(&d, &p, 10, xa, 6, 2, 0, 13);
    kh1_cmd_palette(&pr, 0, 0, 4, 1);
    vbrun(&d, &p, 20, xb, 3, 1, 2, 14);
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    vbrun(&d, &p, 10, xa, 6, 2, 0, 15);
    kh1_cmd_palette(&pr, 0, 0, 5, 0);
    pr.cmd[pr.ncmd - 1].x.src = 1; /* a CLUT target readback's public command form */
    vbrun(&d, &p, 20, xb, 3, 1, 2, 16);
    CHECK("natvb CLUT boundary: CPU fills and target readbacks are distinct",
          kh1_cmd_natvb_clut[KH1_NATVB_CLUT_CPU_FILL] == clut0[KH1_NATVB_CLUT_CPU_FILL] + 1 &&
          kh1_cmd_natvb_clut[KH1_NATVB_CLUT_READBACK] == clut0[KH1_NATVB_CLUT_READBACK] + 1);
    pr.cmd[1].x.src = 0; /* keep the synthetic command out of frame dependency analysis */
    {
        u32 sum = 0;
        for (i = 0; i < KH1_NATVB_BOUND_COUNT; i++) sum += kh1_cmd_natvb_boundary[i] - bound0[i];
        CHECK("natvb boundary: detailed reasons sum to broad boundary rejections",
              sum == kh1_cmd_natvb_nojoin[0] - nojoin0);
    }
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    kh1_cmd_natvboverlap = 1;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    {
        u32 oh = kh1_cmd_natvboverlap_hits, od = kh1_cmd_natvboverlap_diff;
        vbrun(&d, &p, 10, xa, 6, 2, 0, 7);
        vbrun(&d, &p, 20, xb, 3, 2, 0, 7); /* identical matrices at the same home: joins */
        vbrun(&d, &p, 30, xb, 3, 2, 0, 8); /* different matrices there: remains separate */
        CHECK("natvboverlap: identical overlapping matrices join, differing ones do not",
              pr.ncmd == 2 && pr.cmd[0].prims == 2 && pr.cmd[0].nmat == 2 && pr.cmd[0].nv == 9 &&
              pr.cmd[1].prims == 1 && kh1_cmd_natvboverlap_hits == oh + 1 && kh1_cmd_natvboverlap_diff == od + 1);
    }
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    kh1_cmd_natvboverlap = 0;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    vbrun(&d, &p, 10, xa, 6, 2, 0, 7);
    vbrun(&d, &p, 20, xb, 3, 2, 0, 7);
    CHECK("natvboverlap=0: identical overlapping matrices remain separate draws", pr.ncmd == 2);
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    kh1_cmd_natvbjoin = 0;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    vbrun(&d, &p, 10, xa, 6, 2, 0, 1);
    vbrun(&d, &p, 20, xb, 3, 1, 2, 2);
    CHECK("natvbjoin=0: a draw a cached run", pr.ncmd == 2 && !pr.cmd[0].xi32 && pr.cmd[1].mlo == 2 && pr.cmd[1].nmat == 3);
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    kh1_cmd_natvbjoin = (int)save;
    kh1_cmd_natvboverlap = (int)overlap_save;
    kh1_natvb_mem = mem_save;
}

/* ---- 2026-11-08: a joined draw's indices count from its first run's entry, so entries high in natvb's 16 MiB arena
 * (P13's, made after the map's) still give indices below 65536: from the arena's start they were over 65535 and the
 * joined P13 draws drew screen-wide triangles under vitaGL.  A run whose entry is before the draw's (the arena wrapped),
 * or more than VB_JOIN_SPAN vertices after it, makes a draw of its own ---- */
static KH1GpuVert vb_big[140000]; /* (only the addresses are used: no vertex is read) */
static void farrun(const KH1DrawState *d, const KH1RenderPass *p, u32 at, const u16 *xi, u32 n, u32 home, u32 seed) {
    f32 m[16];
    u32 i;
    for (i = 0; i < 16; i++) m[i] = (f32)(seed * 100 + i);
    kh1_cmd_native_vb(&pr, d, p, &vb_big[at], xi, n, m, 1, home, KH1_NAT_CULL_CCW, seed);
}
static void natvbfar(void) {
    static const u16 xa[6] = { 0, 1, 2, 2, 1, 3 }, xb[3] = { 0, 2, 1 };
    static const u32 want[9] = { 0, 1, 2, 2, 1, 3, 40, 42, 41 };
    KH1DrawState d;
    KH1RenderPass p;
    const KH1Cmd *c;
    const u32 *ix;
    u32 i, ok = 1, mx = 0, save = kh1_cmd_natvbjoin, far0 = kh1_cmd_natvb_far;
    u8 *mem_save = kh1_natvb_mem;
    nstate(&d, &p);
    kh1_natvb_mem = (u8 *)vb_big;
    kh1_cmd_natvbjoin = 1;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    farrun(&d, &p, 70000, xa, 6, 0, 1);  /* past 65535 vertices into the arena */
    farrun(&d, &p, 70040, xb, 3, 1, 2);  /* joins it */
    c = &pr.cmd[0];
    ix = (const u32 *)(const void *)kh1_cmd_verts(&pr, c);
    for (i = 0; i < 9; i++) {
        ok &= ix[i] == want[i];
        if (ix[i] > mx) mx = ix[i];
    }
    CHECK("natvbfar: runs high in the arena joined, their indices from the first entry, below 65536",
          pr.ncmd == 1 && c->xi32 && c->nv == 9 && c->xv == &vb_big[70000] && ok && mx < 65536);
    farrun(&d, &p, 69000, xb, 3, 2, 3);  /* an entry before the draw's: its own draw */
    CHECK("natvbfar: an entry before the draw's first one is a draw of its own",
          pr.ncmd == 2 && pr.cmd[1].xv == &vb_big[69000] && !pr.cmd[1].xi32 && kh1_cmd_natvb_far == far0 + 1);
    farrun(&d, &p, 69000 + 65000, xb, 3, 3, 4); /* 65000 vertices on: past VB_JOIN_SPAN */
    CHECK("natvbfar: an entry too far after the draw's is a draw of its own",
          pr.ncmd == 3 && pr.cmd[2].xv == &vb_big[69000 + 65000] && kh1_cmd_natvb_far == far0 + 2);
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    kh1_cmd_natvbjoin = (int)save;
    kh1_natvb_mem = mem_save;
}

/* ---- 2026-11-06 (natvbmap): an op's P0 batches, each a cached run with home 0 and the op's one matrix (pipes.c's P0
 * branch): the second joins the first's draw with no matrices of its own when the caller says they are the same ---- */
static void natvbmap(void) {
    static const u16 xa[6] = { 0, 1, 2, 2, 1, 3 }, xb[3] = { 0, 2, 1 };
    static const u32 want[9] = { 0, 1, 2, 2, 1, 3, 10, 12, 11 };
    KH1DrawState d;
    KH1RenderPass p;
    const KH1Cmd *c;
    const u32 *ix;
    u32 i, ok = 1, uh, save = kh1_cmd_natvbjoin;
    int drawn;
    u8 *mem_save = kh1_natvb_mem;
    nstate(&d, &p);
    kh1_natvb_mem = (u8 *)vb_arena;
    kh1_cmd_natvbjoin = 1;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    vbrun(&d, &p, 10, xa, 6, 1, 0, 1);
    uh = pr.uring.head;
    pr.in_same = 1;
    drawn = kh1_cmd_native_vb(&pr, &d, &p, &vb_arena[20], xb, 3, (const f32 *)vb_arena, 1, 0, KH1_NAT_CULL_CCW, 2);
    pr.in_same = 0;
    c = &pr.cmd[0];
    ix = (const u32 *)(const void *)kh1_cmd_verts(&pr, c);
    for (i = 0; i < 9; i++) ok &= ix[i] == want[i];
    CHECK("natvbmap: a batch with the draw's matrix joins it, no matrices of its own", drawn && pr.ncmd == 1 &&
          c->xi32 && c->nv == 9 && c->nmat == 1 && c->prims == 2 && pr.uring.head == uh && ok);
    vbrun(&d, &p, 30, xb, 3, 1, 0, 3); /* not the same: home 0 is before the draw's end, a draw of its own */
    CHECK("natvbmap: without the caller's word, a draw of its own", pr.ncmd == 2 && pr.cmd[1].xv == &vb_arena[30]);
    kh1_cmd_upload(&pr, 0, 0, 0x3A00 | 4 << 16, 0, 0, 8, 8);
    pr.in_same = 1;
    drawn = kh1_cmd_native_vb(&pr, &d, &p, &vb_arena[40], xb, 3, (const f32 *)vb_arena, 1, 0, KH1_NAT_CULL_CCW, 4);
    pr.in_same = 0;
    CHECK("natvbmap: after another command, a draw of its own with its matrix", drawn && pr.ncmd == 4 &&
          pr.cmd[3].nmat == 1 && pr.cmd[3].xv == &vb_arena[40]);
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    kh1_cmd_natvbjoin = (int)save;
    kh1_natvb_mem = mem_save;
}


/* ---- 2026-11-07 (natvb13=2 / 3): GPU-skinned cached runs (kh1_cmd_native_vbs): a draw's vertex kind from the entry's
 * form, joins only within one vertex size, the joined draw's 32-bit indices counting vertices of that size ---- */
static u8 sk_arena[64 * 88];
static void skrun(const KH1DrawState *d, const KH1RenderPass *p, u32 vs, u32 at, const u16 *xi, u32 n, u32 nmat, u32 home,
                  u32 seed, u32 skin) {
    f32 m[4 * 16];
    u32 i;
    for (i = 0; i < nmat * 16; i++) m[i] = (f32)(seed * 100 + i);
    kh1_cmd_native_vbs(&pr, d, p, sk_arena + at * vs, xi, n, m, nmat, home, KH1_NAT_CULL_CCW, seed, skin);
}
static void natvbsk(void) {
    static const u16 xa[6] = { 0, 1, 2, 2, 1, 3 }, xb[3] = { 0, 2, 1 };
    static const u32 want[9] = { 0, 1, 2, 2, 1, 3, 10, 12, 11 }, want4[6] = { 0, 2, 1, 10, 12, 11 };
    KH1DrawState d;
    KH1RenderPass p;
    const KH1Cmd *c;
    const u32 *ix;
    u32 i, ok = 1, save = kh1_cmd_natvbjoin;
    u8 *mem_save = kh1_natvb_mem;
    nstate(&d, &p);
    kh1_natvb_mem = sk_arena;
    kh1_cmd_natvbjoin = 1;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    skrun(&d, &p, 52, 10, xa, 6, 2, 0, 1, 1);
    CHECK("natvbsk: a two-bone entry's run is a cached draw of skin 1", pr.ncmd == 1 && pr.cmd[0].skin == 1 &&
          pr.cmd[0].xv == (const KH1GpuVert *)(const void *)(sk_arena + 10 * 52) && pr.cmd[0].xi == xa);
    skrun(&d, &p, 52, 20, xb, 3, 1, 2, 2, 1); /* the same form, home after: joined */
    skrun(&d, &p, 88, 30, xb, 3, 1, 3, 3, 2); /* the four-bone form: a draw of its own */
    skrun(&d, &p, 88, 40, xb, 3, 1, 4, 4, 2); /* joins that one */
    vbrun(&d, &p, 50, xb, 3, 1, 5, 5);        /* a KH1GpuVert entry: its own again */
    c = &pr.cmd[0];
    ix = (const u32 *)(const void *)kh1_cmd_verts(&pr, c);
    for (i = 0; i < 9; i++) ok &= ix[i] == want[i];
    CHECK("natvbsk: two-bone runs joined, indices in 52-byte vertices from the first entry", pr.ncmd == 3 && c->xi32 &&
          c->skin == 1 && c->nv == 9 && c->nmat == 3 && (const u8 *)c->xv == sk_arena + 10 * 52 && ok);
    c = &pr.cmd[1];
    ix = (const u32 *)(const void *)kh1_cmd_verts(&pr, c);
    for (ok = 1, i = 0; i < 6; i++) ok &= ix[i] == want4[i];
    CHECK("natvbsk: four-bone runs joined apart, indices in 88-byte vertices", c->xi32 && c->skin == 2 && c->nv == 6 &&
          c->mlo == 3 && c->nmat == 5 && ok);
    CHECK("natvbsk: a plain cached run after them joins neither", pr.cmd[2].skin == 0 && !pr.cmd[2].xi32 &&
          pr.cmd[2].xv == &vb_arena[50]);
    kh1_cmd_frame(&pr);
    kh1_gxm_clear(&gxp);
    kh1_gxm_frame(&gxp, &pr);
    {
        u32 v[3] = { 99, 99, 99 }, nd = 0;
        for (i = 0; i < gxp.n; i++)
            if (gxp.call[i].op == KH1_GXM_SET_PROGRAMS && nd < 3) v[nd++] = gxp.call[i].vert;
        CHECK("natvbsk: the recorder picks the skinned, four-bone and native vertex shaders", nd == 3 &&
              v[0] >= KH1_VERT_SKIN && v[0] < KH1_VERT_SKIN4 && v[1] >= KH1_VERT_SKIN4 && v[1] < KH1_VERT_LIT &&
              v[2] >= KH1_VERT_NAT && v[2] < KH1_VERT_SKIN);
    }
    kh1_cmd_reset_frame(&pr);
    kh1_cmd_natvbjoin = (int)save;
    kh1_natvb_mem = mem_save;
}

/* ---- #274: the wide view's copy of a cached run (c->sk, kh1_cmd_ustretch) scales s where each vertex form has it: 12 in
 * KH1GpuVert, 16 in a skinned vertex, and nothing in a PPP (form 6) vertex, whose offset 16 is q1.y and whose s is the ST
 * word before the uniform scroll.  Every other byte is copied as it is ---- */
static void natvbwide(void) {
    static const u16 xi[3] = { 2, 0, 1 };
    KH1DrawState d;
    KH1RenderPass p;
    const KH1Cmd *c;
    const u8 *o;
    u32 i, j, ok, save = kh1_cmd_natvbjoin;
    u8 *mem_save = kh1_natvb_mem;
    nstate(&d, &p);
    d.pipe[0].shader.tex = 1; /* (texfmt.h KH1_TEXFMT_RGBA8: a textured draw: the u stretch gives it sk) */
    kh1_natvb_mem = sk_arena;
    kh1_cmd_natvbjoin = 0;
    {
        static const struct { u32 skin, vs, so; const char *what; } form[3] = {
            { 6, 64, 0, "natvbwide: a PPP (form 6) vertex is copied unchanged, q1.y and s included" },
            { 0, 32, 12, "natvbwide: a KH1GpuVert entry's copy scales s (12) and nothing else" },
            { 1, 52, 16, "natvbwide: a skinned entry's copy scales s (16) and nothing else" },
        };
        u32 f;
        for (f = 0; f < 3; f++) {
            const u32 vs = form[f].vs, so = form[f].so;
            for (i = 0; i < vs; i++) ((f32 *)(void *)sk_arena)[i] = (f32)(i + 1) * 0.5f; /* (four vertices) */
            if (form[f].skin == 6) {
                KH1GpuVertPpp *q = (KH1GpuVertPpp *)(void *)sk_arena;
                for (i = 0; i < 4; i++) {
                    memset(q[i].rgba, 0x40 + (int)i, sizeof q[i].rgba);
                    q[i].corner = (u8)i;
                    memset(q[i].pad, 0, sizeof q[i].pad);
                }
            }
            kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
            kh1_cmd_ustretch(&pr, 4096); /* sk = 8192 / 4096 */
            skrun(&d, &p, vs, 0, xi, 3, 1, 0, 30 + f, form[f].skin);
            c = &pr.cmd[0];
            o = (const u8 *)(const void *)kh1_cmd_verts(&pr, c);
            ok = pr.ncmd == 1 && c->sk == 2.0f && c->skin == form[f].skin && !c->xv && c->hasv && c->nv == 3 && !c->lost;
            for (i = 0; ok && i < 3; i++) {
                const u8 *src = sk_arena + xi[i] * vs, *dst = o + i * vs;
                for (j = 0; j < vs; j += 4) {
                    f32 a, b;
                    memcpy(&a, src + j, 4);
                    memcpy(&b, dst + j, 4);
                    if (so && j == so) ok &= b == a * 2.0f;
                    else ok &= !memcmp(src + j, dst + j, 4);
                }
            }
            CHECK(form[f].what, ok);
            kh1_cmd_frame(&pr);
            kh1_cmd_reset_frame(&pr);
        }
    }
    kh1_cmd_ustretch(&pr, 0);
    kh1_cmd_natvbjoin = (int)save;
    kh1_natvb_mem = mem_save;
}

/* P0 descriptors: identical command/index stream with current matrices and
 * sequence numbers, including page invalidation after a successful hint. */
static void mapplan(void) {
    static u8 arena[65536] __attribute__((aligned(64))), indices[65536] __attribute__((aligned(64)));
    u8 *vb_save = kh1_natvb_mem, *jc_save = kh1_natjc_mem;
    u32 vb_size = kh1_natvb_bytes, jc_size = kh1_natjc_bytes;
    u32 q[2][8], counts[1] = {2}, i, round, mode, hits, stale, draws, tris;
    const u32 *segments[1] = {q[0]};
    const u32 want[6] = {0,1,2,4,5,6};
    f32 mat[16];
    KH1Cmd expected;
    KH1DrawState d;
    KH1RenderPass p;
    int plan_save = kh1_cmd_jcplan, jc_mode = kh1_cmd_natjc;
    kh1_natvb_mem = arena; kh1_natvb_bytes = sizeof arena;
    kh1_natjc_mem = indices; kh1_natjc_bytes = sizeof indices;
    kh1_cmd_natjc = 2; /* independently reconstruct and compare the joined indices */
    memset(q, 0, sizeof q);
    for (i = 0; i < 2; i++) {
        u16 *ix = (u16 *)(void *)(arena + 512 + i * 16);
        ix[0] = 0; ix[1] = 1; ix[2] = 2;
        q[i][3] = KH1_NAT_VB;
        q[i][4] = (u32)(unsigned long)(arena + i * 128);
        q[i][5] = (u32)(unsigned long)ix;
        q[i][6] = 3;
        q[i][7] = 10 + i;
    }
    nstate(&d, &p);
    for (round = 0; round < 3; round++) {
        d.u.fogcol = 0x123456u + round;
        for (i = 0; i < 16; i++) mat[i] = (f32)(round * 100 + i);
        q[0][7] += 2; q[1][7] += 2;
        for (mode = 0; mode < 3; mode++) {
            kh1_cmd_jcplan = mode != 0;
            kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
            draws = tris = 0; hits = kh1_cmd_jcplan_hits;
            CHECK("mapplan: P0 descriptor records a joined draw",
                  kh1_cmd_native_jc(&pr, &d, &p, segments, counts, 1, mat, 1,
                                    KH1_NAT_CULL_CCW, KH1_NAT_CULL_NONE, 0, &draws, &tris) &&
                  pr.ncmd == 1 && draws == 2 && tris == 2);
            if (pr.ncmd != 1) continue;
            if (!mode) expected = pr.cmd[0];
            else CHECK("mapplan: enabled command equals reference", !memcmp(&expected, &pr.cmd[0], sizeof expected));
            CHECK("mapplan: indices and current camera matrix preserved",
                  pr.cmd[0].xi32 == 2 && pr.xseq == q[1][7] && pr.cmd[0].d->u.fogcol == d.u.fogcol &&
                  !memcmp(indices + pr.cmd[0].xoff, want, sizeof want) &&
                  !memcmp(pr.uring.base + pr.uring.cur * pr.uring.slot + pr.cmd[0].moff, mat, sizeof mat));
            if (mode == 2) CHECK("mapplan: warm descriptor avoids record hashing", kh1_cmd_jcplan_hits == hits + 1);
        }
    }
    kh1_natvb_page_epoch[0]++;
    stale = kh1_cmd_natjc_stale; hits = kh1_cmd_jcplan_hits;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]); draws = tris = 0;
    CHECK("mapplan: changed geometry page rebuilds instead of replaying hint",
          kh1_cmd_native_jc(&pr, &d, &p, segments, counts, 1, mat, 1, KH1_NAT_CULL_CCW, KH1_NAT_CULL_NONE, 0, &draws, &tris) &&
          kh1_cmd_natjc_stale == stale + 1 && kh1_cmd_jcplan_hits == hits);
    CHECK("mapplan: independent index reconstruction agrees", kh1_cmd_natjc_bad == 0);
    kh1_cmd_jcplan = plan_save; kh1_cmd_natjc = jc_mode;
    kh1_natvb_mem = vb_save; kh1_natvb_bytes = vb_size;
    kh1_natjc_mem = jc_save; kh1_natjc_bytes = jc_size;
}

/* natvbreb (#214): a run whose entry is before the draw's joins with the base moved back */
static void natvbreb(void) {
    static const u16 xa[6] = { 0, 1, 2, 2, 1, 3 }, xb[3] = { 0, 2, 1 };
    KH1DrawState d;
    KH1RenderPass p;
    const KH1Cmd *c;
    const u32 *ix;
    u32 i, ok, save = kh1_cmd_natvbjoin, reb0;
    u8 *mem_save = kh1_natvb_mem;
    nstate(&d, &p);
    kh1_natvb_mem = (u8 *)vb_big;
    kh1_cmd_natvbjoin = 1;
    kh1_cmd_natvbreb = 1;
    reb0 = kh1_cmd_natvb_reb;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    /* a draw at 70000, then a run at 69000 (before): joins, base 69000; indices 1000+.. then 0.. */
    farrun(&d, &p, 70000, xa, 6, 0, 1);
    farrun(&d, &p, 69000, xb, 3, 1, 2);
    c = &pr.cmd[0];
    ix = (const u32 *)(const void *)kh1_cmd_verts(&pr, c);
    {
        static const u32 want[9] = { 1000, 1001, 1002, 1002, 1001, 1003, 0, 2, 1 };
        for (ok = 1, i = 0; i < 9; i++) ok &= ix[i] == want[i];
    }
    CHECK("natvbreb: an entry before the draw's joins, the base moved back, the first run's indices raised",
          pr.ncmd == 1 && c->xi32 == 1 && c->nv == 9 && c->xv == &vb_big[69000] && ok && kh1_cmd_natvb_reb == reb0 + 1);
    /* a third run after both: joins from the new base */
    farrun(&d, &p, 69500, xb, 3, 2, 3);
    c = &pr.cmd[0];
    ix = (const u32 *)(const void *)kh1_cmd_verts(&pr, c);
    {
        static const u32 want[12] = { 1000, 1001, 1002, 1002, 1001, 1003, 0, 2, 1, 500, 502, 501 };
        for (ok = 1, i = 0; i < 12; i++) ok &= ix[i] == want[i];
    }
    CHECK("natvbreb: a later run after it joins from the new base", pr.ncmd == 1 && c->nv == 12 && ok);
    /* a run before by a second time with xi32 already: raised again */
    farrun(&d, &p, 68000, xb, 3, 3, 4);
    c = &pr.cmd[0];
    ix = (const u32 *)(const void *)kh1_cmd_verts(&pr, c);
    {
        static const u32 want[15] = { 2000, 2001, 2002, 2002, 2001, 2003, 1000, 1002, 1001, 1500, 1502, 1501, 0, 2, 1 };
        for (ok = 1, i = 0; i < 15; i++) ok &= ix[i] == want[i];
    }
    CHECK("natvbreb: a second move back raises every index so far", pr.ncmd == 1 && c->nv == 15 && c->xv == &vb_big[68000] && ok &&
          kh1_cmd_natvb_reb == reb0 + 2);
    /* far before: 68000 - 64000 = 4000 -> span 68000+4096-4000 > 65536: own draw */
    farrun(&d, &p, 4000, xb, 3, 4, 5);
    CHECK("natvbreb: an entry too far before is a draw of its own", pr.ncmd == 2 && pr.cmd[1].xv == &vb_big[4000]);
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    /* off: as before */
    kh1_cmd_natvbreb = 0;
    kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
    farrun(&d, &p, 70000, xa, 6, 0, 1);
    farrun(&d, &p, 69000, xb, 3, 1, 2);
    CHECK("natvbreb=0: an entry before the draw's is a draw of its own", pr.ncmd == 2);
    kh1_cmd_frame(&pr);
    kh1_cmd_reset_frame(&pr);
    kh1_cmd_natvbjoin = (int)save;
    kh1_natvb_mem = mem_save;
}


/* 0.0.227 (pipes.c palcycle): the HUD's quads, each triangle a loop of [TEXFLUSH, TEX0 with a CLUT load, CLAMP] and three
 * vertices, through the recorder with palcycle off, on and in its check mode: the same draws, each binding the same
 * texture entry and palette entries (the slot's colours), and never more CLUT loads.  (These loads bind the draw's own
 * palette, so no cycle forms and nothing is left out: the memo must leave such a run as it was; the HUD's rebinding
 * draws are checked on the Vita by palcycle=2.)  psm / csa: the texture's (PSMT4 at CSA 2, the
 * draw's palette 16 entries inside the loaded buffer) */
extern int kh1_pipes_palcycle;
extern u32 kh1_pipes_pc_n[3];
static void pc_run(int mode, u32 psm, u32 csa, u32 *ndraw, u32 *nclut, u32 *pal_sig, u32 *ntex) {
    static u32 pal_t[256], idx[64];
    u32 i, l;
    kh1_pipes_palcycle = mode;
    for (i = 0; i < 256; i++) pal_t[i] = 0x80000000u | (i * 13 & 0xFF) << 16 | (i ^ 0x5A) << 8 | (i * 29 & 0xFF);
    for (i = 0; i < 64; i++) idx[i] = 0x76543210u ^ i * 0x11111111u;
    kh1_gsmem_reset();
    memset(img, 0, sizeof img);
    env();
    xupload(0x2900, 1, KH1_PSMCT32, 0, 0, 16, 16, pal_t, 256);   /* the CLUT */
    xupload(0x2A00, 2, psm, 0, 0, 16, 16, idx, 64);              /* the indices */
    for (l = 0; l < 6; l++) { /* three quads of one icon: six loops, the same three A+D each */
        W(0x00, 0x15B, 0); /* (the tag's PRE: TRIANGLE, IIP, TME, ABE, FST) */
        W(0x3F, 0, 0);
        W(0x06, TEX16(0x2A00, 2, psm), TEX16_HI | 0x2900u << 5 | csa << 24 | 1u << 29); /* CBP 0x2900, CT32, CLD 1 */
        W(0x08, 5, 0);
        for (i = 0; i < 3; i++) {
            W(0x03, (i & 1) * 256 | (i >> 1) * 256u << 16, 0);
            W(0x01, 0x80808080, 0x3F800000);
            W(0x04, x16((s32)(l * 32 + (i & 1) * 16)) | x16((s32)((i >> 1) * 16)) << 16, 0x10);
        }
    }
    do_replay = 2;
    kh1_pipes_frame();
    do_replay = 0;
    *ndraw = *nclut = *ntex = 0;
    *pal_sig = 2166136261u;
    for (i = 0; i < nxc; i++) {
        const KH1Cmd *c = &xc[i];
        if (c->kind == KH1_CMD_CLUT) ++*nclut;
        if (c->kind == KH1_CMD_TEXTURE) ++*ntex;
        if (c->kind != KH1_CMD_DRAW) continue;
        ++*ndraw;
        if (c->pslot >= 0) { /* the colours the draw's palette slot holds */
            const KH1PalSlot *p = &kh1_pipes_palcache()->slot[c->pslot];
            u32 k;
            for (k = 0; k < p->n; k++) *pal_sig = (*pal_sig ^ p->col[k]) * 16777619u;
        }
        *pal_sig = (*pal_sig ^ (u32)(c->tslot + 1)) * 16777619u;
    }
    kh1_pipes_palcycle = 1;
}
static void palcycle(void) {
    static const u32 psm[2] = { KH1_PSMT4, KH1_PSMT8 }, csa[2] = { 2, 0 };
    u32 k;
    for (k = 0; k < 2; k++) {
        u32 d[3], c[3], sig[3], t[3], n0 = kh1_pipes_pc_n[0], n2;
        pc_run(0, psm[k], csa[k], &d[0], &c[0], &sig[0], &t[0]);
        pc_run(1, psm[k], csa[k], &d[1], &c[1], &sig[1], &t[1]);
        n2 = kh1_pipes_pc_n[2];
        pc_run(2, psm[k], csa[k], &d[2], &c[2], &sig[2], &t[2]);
        printf("cmdbuf_test: palcycle psm %02x: off %u draws %u CLUT loads %u textures; on %u / %u / %u (%u left out); "
               "check %u / %u / %u, %u not the same\n", psm[k], d[0], c[0], t[0], d[1], c[1], t[1], kh1_pipes_pc_n[0] - n0,
               d[2], c[2], t[2], kh1_pipes_pc_n[2] - n2);
        CHECK("palcycle: the same draws, textures and palettes' colours as with it off",
              d[1] == d[0] && sig[1] == sig[0] && d[0] >= 1 && c[1] <= c[0]); /* (TEXTURE commands: the cache keeps the entry from the run before) */
        CHECK("palcycle: the check mode finds nothing different", kh1_pipes_pc_n[2] == n2 && sig[2] == sig[0]);
    }
}

/* 0.0.228 (dmawalk.c hudrun): the same HUD quads with their triangles in pppgpu's runs (kh1_pipes_ppp_begin / _end
 * around them, as dmawalk.c's hq_loops puts them): the same draws' vertices (count), textures and palettes' colours, in
 * the same order, as a triangle an op, with fewer ops than triangles.  alt: the quads take two palettes in turn (each
 * quad's first load a new one: the run put before it); 2 (0.0.230, hrstate) context 2's TEX0 written with another value
 * each loop, inside a HUD loop (kh1_pipes_hq_in) */
extern int kh1_pipes_ppp_begin(void);
extern void kh1_pipes_ppp_end(void);
extern u32 kh1_pipes_pg_runs, kh1_pipes_pg_prims, kh1_pipes_hr_restate[2];
extern int kh1_pipes_hq_in, kh1_pipes_hrstate;
static void hr_run(int run, int alt, u32 psm, u32 *ndraw, u32 *nv, u32 *pal_sig, u32 *nrun, u32 *ntri) {
    static u32 pal_t[512], idx[64];
    u32 i, l, r0 = kh1_pipes_pg_runs, t0 = kh1_pipes_pg_prims;
    int on = 0;
    for (i = 0; i < 512; i++) pal_t[i] = 0x80000000u | (i * 13 & 0xFF) << 16 | (i ^ 0x5A) << 8 | (i * 29 & 0xFF);
    for (i = 0; i < 64; i++) idx[i] = 0x76543210u ^ i * 0x11111111u;
    kh1_gsmem_reset();
    memset(img, 0, sizeof img);
    env();
    xupload(0x2900, 1, KH1_PSMCT32, 0, 0, 16, 16, pal_t, 256);       /* the CLUTs */
    xupload(0x2980, 1, KH1_PSMCT32, 0, 0, 16, 16, pal_t + 256, 256);
    xupload(0x2A00, 2, psm, 0, 0, 16, 16, idx, 64);                  /* the indices */
    if (run) on = kh1_pipes_ppp_begin();
    for (l = 0; l < 8; l++) { /* four quads: eight loops, a quad's two the same three A+D */
        u32 cbp = alt == 1 && (l >> 1 & 1) ? 0x2980u : 0x2900u;
        W(0x00, 0x15B, 0);
        W(0x3F, 0, 0);
        W(0x06, TEX16(0x2A00, 2, psm), TEX16_HI | cbp << 5 | 1u << 29);
        W(0x08, 5, 0);
        if (alt == 2) { /* (0.0.230, hrstate: context 2's TEX0, which the draw does not read, moves kh1_gs_gen) */
            W(0x07, 0x100u * l, 0);
            kh1_pipes_hq_in = 1;
        }
        for (i = 0; i < 3; i++) {
            W(0x03, (i & 1) * 256 | (i >> 1) * 256u << 16, 0);
            W(0x01, 0x80808080, 0x3F800000);
            W(0x04, x16((s32)((l >> 1) * 32 + (i & 1) * 16 + (l & 1) * 4)) | x16((s32)((i >> 1) * 16)) << 16, 0x10);
        }
        kh1_pipes_hq_in = 0;
    }
    if (on) kh1_pipes_ppp_end();
    *nrun = kh1_pipes_pg_runs - r0;
    *ntri = kh1_pipes_pg_prims - t0;
    do_replay = 2;
    kh1_pipes_frame();
    do_replay = 0;
    *ndraw = *nv = 0;
    *pal_sig = 2166136261u;
    for (i = 0; i < nxc; i++) {
        const KH1Cmd *c = &xc[i];
        if (c->kind != KH1_CMD_DRAW) continue;
        ++*ndraw;
        *nv += c->nv;
        if (c->pslot >= 0) {
            const KH1PalSlot *p = &kh1_pipes_palcache()->slot[c->pslot];
            u32 k;
            for (k = 0; k < p->n; k++) *pal_sig = (*pal_sig ^ p->col[k]) * 16777619u;
        }
        *pal_sig = (*pal_sig ^ (u32)(c->tslot + 1)) * 16777619u;
    }
}
static void hudrun(void) {
    static const u32 psm[2] = { KH1_PSMT4, KH1_PSMT8 };
    u32 k, alt;
    for (k = 0; k < 2; k++)
        for (alt = 0; alt < 2; alt++) {
            u32 d[2], nv[2], sig[2], nr[2], nt[2];
            hr_run(0, (int)alt, psm[k], &d[0], &nv[0], &sig[0], &nr[0], &nt[0]);
            hr_run(1, (int)alt, psm[k], &d[1], &nv[1], &sig[1], &nr[1], &nt[1]);
            printf("cmdbuf_test: hudrun psm %02x alt %u: a triangle an op %u draws %u vertices; runs %u draws %u "
                   "vertices, %u triangles in %u runs\n", psm[k], alt, d[0], nv[0], d[1], nv[1], nt[1], nr[1]);
            CHECK("hudrun: the same draws' vertices, textures and palettes' colours as a triangle an op",
                  nv[1] == nv[0] && sig[1] == sig[0] && d[1] == d[0] && nv[0] == 24 && nr[0] == 0);
            CHECK("hudrun: the triangles in runs, fewer runs than triangles", nt[1] == 8 && nr[1] >= 1 && nr[1] < 8);
        }
    for (k = 0; k < 2; k++) { /* 0.0.230 (hrstate): the GS state moved by a register the draws do not read */
        u32 d[3], nv[3], sig[3], nr[3], nt[3], j0 = kh1_pipes_hr_restate[0];
        hr_run(0, 2, psm[k], &d[0], &nv[0], &sig[0], &nr[0], &nt[0]);
        kh1_pipes_hrstate = 0;
        hr_run(1, 2, psm[k], &d[1], &nv[1], &sig[1], &nr[1], &nt[1]);
        kh1_pipes_hrstate = 1;
        hr_run(1, 2, psm[k], &d[2], &nv[2], &sig[2], &nr[2], &nt[2]);
        printf("cmdbuf_test: hrstate psm %02x: a triangle an op %u draws; hrstate=0 %u triangles in %u runs; hrstate=1 "
               "%u in %u runs (%u joined after the state moved), %u draws\n", psm[k], d[0], nt[1], nr[1], nt[2], nr[2],
               kh1_pipes_hr_restate[0] - j0, d[2]);
        CHECK("hrstate: the same draws' vertices, textures and palettes' colours",
              nv[2] == nv[0] && sig[2] == sig[0] && d[2] == d[0] && nv[1] == nv[0] && sig[1] == sig[0] && nv[0] == 24);
        CHECK("hrstate: off, a run a triangle; on, the triangles joined", nr[1] == 8 && nt[2] == 8 && nr[2] < 8 &&
              kh1_pipes_hr_restate[0] - j0 > 0);
    }
}

/* 2026-11-27 (pipes.c grspan): the same quads, each loop a w_grec op of its own (kh1_pipes_grec_begin / _end around
 * it, as dmawalk.c's w_grec): with grspan=1 a run is kept past its op and the next op's triangles join it; mid puts an
 * untextured triangle outside the ops after the fourth loop (kh1_pipes_prim: a put that must come after the kept run).
 * grec 0: no op (a triangle a recording op, the reference) */
extern int kh1_pipes_grec_begin(int check);
extern void kh1_pipes_grec_end(void);
extern int kh1_pipes_grspan;
extern u32 kh1_pipes_gr_runs, kh1_pipes_gr_prims, kh1_pipes_gr_span[4];
static void gr_run2(int grec, int mid, int tex2, u32 psm, u32 *ndraw, u32 *nv, u32 *sig, u32 *nrun);
static void gr_run(int grec, int mid, u32 psm, u32 *ndraw, u32 *nv, u32 *sig, u32 *nrun) {
    gr_run2(grec, mid, 0, psm, ndraw, nv, sig, nrun);
}
static void gr_run2(int grec, int mid, int tex2, u32 psm, u32 *ndraw, u32 *nv, u32 *sig, u32 *nrun) {
    static u32 pal_t[512], idx[64];
    u32 i, l, r0 = kh1_pipes_gr_runs;
    for (i = 0; i < 512; i++) pal_t[i] = 0x80000000u | (i * 13 & 0xFF) << 16 | (i ^ 0x5A) << 8 | (i * 29 & 0xFF);
    for (i = 0; i < 64; i++) idx[i] = 0x76543210u ^ i * 0x11111111u;
    kh1_gsmem_reset();
    memset(img, 0, sizeof img);
    env();
    xupload(0x2900, 1, KH1_PSMCT32, 0, 0, 16, 16, pal_t, 256);
    xupload(0x2A00, 2, psm, 0, 0, 16, 16, idx, 64);
    xupload(0x2A40, 2, psm, 0, 0, 16, 16, idx, 64);
    for (l = 0; l < 8; l++) {
        int on = grec ? kh1_pipes_grec_begin(0) : 0;
        if (l == 0) { /* (the state once: the loops after it draw in it) */
            W(0x00, 0x15B, 0);
            W(0x06, TEX16(0x2A00, 2, psm), TEX16_HI | 0x2900u << 5 | 1u << 29);
            W(0x08, 5, 0);
        } else {
            W(0x00, 0x15B, 0);
            if (tex2) /* (each loop another texture with the same CLUT loaded again: a glyph's TEX0) */
                W(0x06, TEX16(l & 1 ? 0x2A40 : 0x2A00, 2, psm), TEX16_HI | 0x2900u << 5 | 1u << 29);
        }
        for (i = 0; i < 3; i++) {
            W(0x03, (i & 1) * 256 | (i >> 1) * 256u << 16, 0);
            W(0x01, 0x80808080, 0x3F800000);
            W(0x04, x16((s32)((l >> 1) * 32 + (i & 1) * 16 + (l & 1) * 4)) | x16((s32)((i >> 1) * 16)) << 16, 0x10);
        }
        if (on) kh1_pipes_grec_end();
        if (mid && l == 3) { /* an untextured triangle outside w_grec, then context 1's state again */
            W(0x00, 0x003, 0);
            for (i = 0; i < 3; i++) {
                W(0x01, 0x40404040u + i, 0x3F800000);
                W(0x04, x16((s32)(100 + i * 8)) | x16((s32)(100 + (i >> 1) * 8)) << 16, 0x10);
            }
        }
    }
    *nrun = kh1_pipes_gr_runs - r0;
    do_replay = 2;
    kh1_pipes_frame();
    do_replay = 0;
    *ndraw = *nv = 0;
    *sig = 2166136261u;
    for (i = 0; i < nxc; i++) {
        const KH1Cmd *c = &xc[i];
        if (c->kind != KH1_CMD_DRAW) continue;
        ++*ndraw;
        *nv += c->nv;
        *sig = (*sig ^ (u32)(c->tslot + 1) ^ c->nv << 8) * 16777619u;
        if (c->pslot >= 0) {
            const KH1PalSlot *p = &kh1_pipes_palcache()->slot[c->pslot];
            u32 k;
            for (k = 0; k < p->n; k++) *sig = (*sig ^ p->col[k]) * 16777619u;
        }
    }
}
static void grspan(void) {
    static const u32 psm[2] = { KH1_PSMT4, KH1_PSMT8 };
    u32 k, mid;
    for (k = 0; k < 2; k++)
        for (mid = 0; mid < 2; mid++) {
            u32 d[3], nv[3], sig[3], nr[3], j0;
            gr_run(0, (int)mid, psm[k], &d[0], &nv[0], &sig[0], &nr[0]);
            kh1_pipes_grspan = 0;
            gr_run(1, (int)mid, psm[k], &d[1], &nv[1], &sig[1], &nr[1]);
            kh1_pipes_grspan = 1;
            j0 = kh1_pipes_gr_span[1];
            gr_run(1, (int)mid, psm[k], &d[2], &nv[2], &sig[2], &nr[2]);
            printf("cmdbuf_test: grspan psm %02x mid %u: no op %u draws %u vertices; grspan=0 %u runs, %u draws; "
                   "grspan=1 %u runs (%u kept runs joined), %u draws\n", psm[k], mid, d[0], nv[0], nr[1], d[1], nr[2],
                   kh1_pipes_gr_span[1] - j0, d[2]);
            CHECK("grspan: the same draws' vertices, textures and palettes' colours, in the same order",
                  nv[1] == nv[0] && sig[1] == sig[0] && nv[2] == nv[0] && sig[2] == sig[0] &&
                  nv[0] == 24 + (mid ? 3 : 0));
            CHECK("grspan: off, a run an op at least; on, the ops' triangles joined", nr[1] >= 8 && nr[2] < nr[1] &&
                  kh1_pipes_gr_span[1] - j0 > 0);
        }
    for (k = 0; k < 2; k++) { /* 2026-11-27 (clutbound, grlook): two textures, one CLUT loaded again each loop */
        extern int kh1_pipes_clutbound, kh1_pipes_grlook;
        extern u32 kh1_pipes_cb_n[2], kh1_pipes_gl_n[2];
        u32 d[3], nv[3], sig[3], nr[3], b0, g0;
        gr_run2(0, 0, 1, psm[k], &d[0], &nv[0], &sig[0], &nr[0]);
        kh1_pipes_clutbound = 0;
        kh1_pipes_grlook = 0;
        gr_run2(1, 0, 1, psm[k], &d[1], &nv[1], &sig[1], &nr[1]);
        kh1_pipes_clutbound = 1;
        kh1_pipes_grlook = 1;
        b0 = kh1_pipes_cb_n[0];
        g0 = kh1_pipes_gl_n[0];
        gr_run2(1, 0, 1, psm[k], &d[2], &nv[2], &sig[2], &nr[2]);
        printf("cmdbuf_test: clutbound psm %02x: no op %u draws %u vertices; off %u runs %u draws; on %u runs %u draws "
               "(%u loads not put, %u joins after a lookup)\n", psm[k], d[0], nv[0], nr[1], d[1], nr[2], d[2],
               kh1_pipes_cb_n[0] - b0, kh1_pipes_gl_n[0] - g0);
        CHECK("clutbound / grlook: the same draws' vertices, textures and palettes' colours, in the same order",
              nv[1] == nv[0] && sig[1] == sig[0] && nv[2] == nv[0] && sig[2] == sig[0] && nv[0] == 24);
        CHECK("clutbound: the bound palette's loads not put", kh1_pipes_cb_n[0] - b0 > 0 && d[2] <= d[1]);
    }
}

/* #466 (pipes.c srcop's slots): a busy room's frame binds ~200 palettes (Traverse Town's hotel with a speech window
 * open, its second district).  srcop keeps srcopn of the 256 palette slots for its consumer's cache and the worker's
 * cache fills the rest; with srcopn 96 the worker had 160 and ran full there (loads with no slot: the speech bubble
 * and the HP gauge not drawn).  200 distinct 16-entry CLUTs loaded in one frame must each get a slot */
static void palroom(void) {
    static u32 pal_t[16], idx[64];
    const KH1PalCache *pc = kh1_pipes_palcache();
    u32 i, l, f0 = pc->full, m0 = pc->misses;
    for (i = 0; i < 64; i++) idx[i] = 0x76543210u ^ i * 0x11111111u;
    kh1_gsmem_reset();
    memset(img, 0, sizeof img);
    env();
    xupload(0x2A00, 2, KH1_PSMT4, 0, 0, 16, 16, idx, 64);
    for (l = 0; l < 200; l++) {
        for (i = 0; i < 16; i++) pal_t[i] = 0x80000000u | l << 8 | i * 16;
        xupload(0x2900, 1, KH1_PSMCT32, 0, 0, 8, 2, pal_t, 16);
        W(0x00, 0x15B, 0);
        W(0x06, TEX16(0x2A00, 2, KH1_PSMT4), TEX16_HI | 0x2900u << 5 | 1u << 29); /* CBP 0x2900, CT32, CLD 1 */
        for (i = 0; i < 3; i++) {
            W(0x03, (i & 1) * 256 | (i >> 1) * 256u << 16, 0);
            W(0x01, 0x80808080, 0x3F800000);
            W(0x04, x16((s32)(l % 16 * 8 + (i & 1) * 8)) | x16((s32)((i >> 1) * 8)) << 16, 0x10);
        }
    }
    kh1_pipes_frame();
    printf("cmdbuf_test: palroom: 200 palettes in a frame, %u filled, %u loads with every slot used (slots %u to %u)\n",
           pc->misses - m0, pc->full - f0, pc->first, pc->first + pc->count);
    CHECK("palroom: every one of a frame's 200 palettes gets a slot", pc->full == f0 && pc->misses - m0 == 200);
}
/* ---- #534 (cmdbuf.c edge_shift, config tgtedge=): a sprite that copies a target a pixel a pixel with whole texels at whole
 * pixels.  The GS shows the source's column k at column k (gsmem.c: the texel at the pixel's left edge); a GPU samples it on the
 * edge between two texels.  Each sprite goes through the packets' stretch (canvas.c), primasm.c, vertex.c and the
 * recorder, at the 4:3 size and in the wide view; then every pixel's texel is worked out from the recorded vertices */
static const KH1Cmd *edge_sprite(const KH1Canvas *cv, u32 tex0_lo, u32 tex1_lo, s32 x0, s32 x1, s32 u0, s32 u1, KH1RenderPass *p) {
    KH1DrawRegs g;
    KH1DrawState d;
    KH1PrimAsm pa;
    KH1PaVert v, out[6];
    KH1VertCtx vc;
    KH1GpuVert gv[6];
    int src;
    for (src = 1; src >= 0; src--) { /* the target it samples drawn first */
        memset(&g, 0, sizeof g);
        g.prim = src ? 6 : 0x116;
        g.frame_lo = src ? 0x70 | 8 << 16 | 1 << 24 : F_MAIN; /* the Z area, the 3D target */
        g.zbuf_lo = 0x31000070;
        g.zbuf_hi = 1;
        g.tex0_lo = src ? 0 : tex0_lo;
        g.tex1_lo = tex1_lo;
        kh1_drawstate_of(&g, &d);
        kh1_target_of(g.frame_lo, 0, g.zbuf_lo, 1, 0, S_MAIN, 0x7000, 0x7400, cv, 1.0f, p);
        memset(&pa, 0, sizeof pa);
        memset(&v, 0, sizeof v);
        kh1_pa_prim(&pa, g.prim);
        v.rgba = 0x80808080u;
        v.xy = (u32)kh1_canvas_stretch_x(0x7000 + (src ? 0 : x0), cv->vx0, cv->vw) | 0x73F8u << 16;
        v.uv = (u32)kh1_canvas_stretch_u(u0, cv->vw);
        kh1_pa_vertex(&pa, &v, 1, out);
        v.xy = (u32)kh1_canvas_stretch_x(0x7000 + (src ? 8192 : x1), cv->vx0, cv->vw) | 0x8BF8u << 16;
        v.uv = (u32)kh1_canvas_stretch_u(u1, cv->vw) | 0x1800u << 16;
        kh1_pa_vertex(&pa, &v, 1, out);
        kh1_vertex_ctx(&vc, p, g.zbuf_lo, g.prim, g.tex0_lo, g.tex0_hi);
        kh1_vertex_of(&vc, out, 6, gv);
        kh1_cmd_prim(&pr, &d, p, gv, 6, 0);
    }
    kh1_cmd_frame(&pr);
    return &pr.cmd[pr.ncmd - 1];
}
/* the source texel (its place in it as *f, 0 .. 1) that pixel k of a w-wide target shows, from the recorded sprite */
static s32 edge_texel(const KH1GpuVert *v, u32 w, u32 k, double *f) {
    double a = ((double)k + 0.5 - v[0].x) / ((double)v[1].x - v[0].x), t = (v[0].s + a * ((double)v[1].s - v[0].s)) * w;
    s32 i = (s32)t;
    *f = t - i;
    return i;
}
static void tgtedge(void) {
#define T_ZAREA (0x0E00 | 8 << 14 | 1 << 20 | 9u << 26 | 1u << 30) /* CT24 512 x 512 */
    static const struct { u32 tex0, tex1; s32 x0, x1, u0, u1; const char *what; } keep[] = {
        { T_ZAREA, 0, 0, 8192, 8, 8200, "u 0.5 .. 512.5 (the frame copy) keeps its s" },
        { T_ZAREA, 0, -8, 8184, 0, 8192, "x 1791.5 .. 2303.5 (the stored frame back) keeps its s" },
        { T_ZAREA, 0, 0, 4096, 0, 8192, "a copy at half size keeps its s" },
        { T_ZAREA, 1 << 5, 0, 8192, 0, 8192, "a filtered copy keeps its s" },
        { 0x2000 | 8 << 14 | 9u << 26 | 1u << 30, 0, 0, 8192, 0, 8192, "a texture that is no target keeps its s" },
    };
    KH1Canvas cv[2] = { { 1.0f, 0.0f, 0.0f, 0, 8192 } };
    KH1RenderPass p;
    u32 wide, on, i, k;
    kh1_canvas_fit(&cv[1], 960.0f, 544.0f);
    for (wide = 0; wide < 2; wide++) {
        f32 s0[6];
        for (on = 0; on < 2; on++) {
            const KH1Cmd *c;
            const KH1GpuVert *v;
            u32 n0 = kh1_cmd_tgtedge_n, edge = 0, mid = 0, same = 0;
            kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
            kh1_cmd_tgtedge = (int)on;
            c = edge_sprite(&cv[wide], T_ZAREA, 0, 0, 8192, 0, 8192, &p);
            v = kh1_cmd_verts(&pr, c);
            for (k = 0; k < p.w; k++) {
                double f;
                s32 t = edge_texel(v, p.w, k, &f);
                if (f < 1.0 / 1024 || f > 1023.0 / 1024) edge++;
                if (t == (s32)k && f > 0.25 && f < 0.75) mid++;
            }
            if (on) CHECK("tgtedge: the fade's sprite samples the middle of the GS's texel in every column",
                          c->samples && p.w == (wide ? 678u : 512u) && mid == p.w && kh1_cmd_tgtedge_n == n0 + 1);
            else CHECK("tgtedge=0: the fade's sprite samples on the edge of two texels in every column",
                       c->samples && edge == p.w && kh1_cmd_tgtedge_n == n0);
            kh1_cmd_reset_frame(&pr);
        }
        for (i = 0; i < sizeof keep / sizeof keep[0]; i++) {
            u32 ok = 1;
            for (on = 0; on < 2; on++) {
                const KH1Cmd *c;
                const KH1GpuVert *v;
                kh1_cmd_init(&pr, pvm, sizeof pvm[0], pum, sizeof pum[0]);
                kh1_cmd_tgtedge = (int)on;
                c = edge_sprite(&cv[wide], keep[i].tex0, keep[i].tex1, keep[i].x0, keep[i].x1, keep[i].u0, keep[i].u1, &p);
                v = kh1_cmd_verts(&pr, c);
                if ((c->samples != 0) != (keep[i].tex0 == T_ZAREA)) ok = 0;
                for (k = 0; k < 6; k++)
                    if (!on) s0[k] = v[k].s;
                    else if (v[k].s != s0[k]) ok = 0;
                kh1_cmd_reset_frame(&pr);
            }
            printf("cmdbuf_test: tgtedge %s: %s\n", wide ? "wide" : "4:3", keep[i].what);
            CHECK("tgtedge: ... (the line above)", ok);
        }
    }
    kh1_cmd_tgtedge = 1;
}

int main(void) {
    kh1_gs_reset();
    kh1_gsmem_reset();
    kh1_gs_prim_hook = kh1_pipes_prim;
    kh1_pipes_frame_hook = hook;
    clutanim(); /* (before transfers: its CLUT pass makes the target) */
    columns(0);
    columns(1);
    held();
    xjoin();
    bevel();
    passes();
    transfers();
    palcycle();
    palroom();
    hudrun();
    grspan();
    upload_join();
    gxm();
    date();
    tgtalpha();
    tgtstates();
    datepass();
    heads();
    bgkeep();
    natjoin();
    tgtpsm();
    cmdptr();
    natvbjoin();
    natvbfar();
    natvbreb();
    natvbmap();
    natvbsk();
    natvbwide();
    tgtedge();
    mapplan();
    printf("cmdbuf_test: %s (%d checks)\n", fails ? "FAIL" : "PASS", checks);
    return fails != 0;
}
