/* The draw list as GPU commands (include/platform/cmdbuf.h, docs/renderer-spec.md 4.13 "Session 126"):
 * batch.h's batches recorded with their vertices and uniforms in ring.h's rings, column groups held
 * until they end, and each pass's load / store needs decided at the frame end.  Session 127 (4.13
 * "Session 127"): the transfers, CLUT loads and texture decodes recorded between the draws.  Checked by
 * tests/host/cmdbuf_test.c and run over a host run (host/null/pipes.c, KH1_HOST_TRACE=5) and the ELF's
 * static packets (tools/host/drawpipes.py --passes).  Not part of the PS2 build (it lives outside src/). */
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "platform/cmdbuf.h"
#include "platform/natdraw.h"
#include "platform/shadergen.h"
#include "platform/texfmt.h"
#include "platform/texfunc.h" /* (shcopy's KH1_TFX_DECAL) */
#include "platform/target.h"  /* (shcopy's KH1_RT_SLOT) */
#include "platform/depth.h"
#include "platform/primasm.h"
#include "platform/palcache.h" /* (natra-9 atfree) */
#include "platform/texcache.h"
#include "platform/atest.h"
/* 0.0.63 (natjcb, below): a joined draw's runs followed against a kept list */
static int jb_next(const KH1CmdRec *r, const KH1Cmd *c, const KH1GpuVert *xv, const u16 *xi, u32 n, u32 home, u32 skin);
static int jb_virtual(const KH1CmdRec *r, const KH1Cmd *c);
static void jb_materialize(KH1CmdRec *r, KH1Cmd *c);
static void jb_note(const KH1CmdRec *r, const KH1Cmd *c, const KH1GpuVert *xv, const u16 *xi, u32 n, u32 home, u32 skin);
static void jb_open(KH1CmdRec *r, const KH1Cmd *c, u32 home, u32 skin);
static void jb_close(KH1CmdRec *r);
static void jb_drop(const KH1CmdRec *r);
/* #527 (docs/DEBUG.md "How much of the screen the draws cover"): the fill counters fillstat= (sums a window) and gsfill=
 * (by texture and blend) count the area of the GS path's triangles inside the target they draw into, once a frame
 * (fill_frame, from kh1_cmd_frame).  Until then they added up bounding boxes, also outside the target.
 *
 * kh1_cmd_tri_area: a triangle's area, in pixels, inside the rectangle x0 <= x < x1, y0 <= y < y1 (target pixels, as the
 * scissor): the triangle cut by the four edges in turn, then the shoelace sum.  0 for one outside, one with no area and
 * one with a corner that is no screen position: a NaN, an infinity, or 2^20 and more (the GS's own reach 4,096).  Its
 * bits are looked at, so no float comparison is asked about a NaN */
static int tri_nopos(f32 f) {
    u32 w;
    memcpy(&w, &f, 4);
    return (w & 0x7FFFFFFFu) >= 0x49800000u;
}
f32 kh1_cmd_tri_area(const KH1GpuVert *v, s32 x0, s32 y0, s32 x1, s32 y1) {
    f32 poly[2][16][2], sum = 0.0f; /* (a cut adds one corner to a convex shape; 16 holds any outcome of the rounding) */
    f32 lim[4];
    u32 n = 3, m, i, e, cur = 0;
    if (x1 <= x0 || y1 <= y0) return 0.0f;
    lim[0] = lim[1] = 0.0f;
    lim[2] = (f32)(x1 - x0);
    lim[3] = (f32)(y1 - y0);
    for (i = 0; i < 3; i++) {
        if (tri_nopos(v[i].x) || tri_nopos(v[i].y)) return 0.0f;
        poly[0][i][0] = v[i].x - (f32)x0;
        poly[0][i][1] = v[i].y - (f32)y0;
    }
    for (e = 0; e < 4; e++) { /* left, top, right, bottom */
        const u32 ax = e & 1;
        const f32 side = e < 2 ? 1.0f : -1.0f;
        for (m = 0, i = 0; i < n; i++) {
            const f32 *a = poly[cur][i], *b = poly[cur][i + 1 == n ? 0 : i + 1];
            const f32 da = (a[ax] - lim[e]) * side, db = (b[ax] - lim[e]) * side;
            if (da >= 0.0f) {
                poly[cur ^ 1][m][0] = a[0];
                poly[cur ^ 1][m++][1] = a[1];
            }
            if ((da >= 0.0f) != (db >= 0.0f)) {
                poly[cur ^ 1][m][ax] = lim[e];
                poly[cur ^ 1][m++][ax ^ 1] = a[ax ^ 1] + (b[ax ^ 1] - a[ax ^ 1]) * (da / (da - db));
            }
        }
        cur ^= 1;
        n = m;
        if (n < 3) return 0.0f;
    }
    for (i = 0; i < n; i++) {
        const f32 *a = poly[cur][i], *b = poly[cur][i + 1 == n ? 0 : i + 1];
        sum += a[0] * b[1] - b[0] * a[1];
    }
    return (sum < 0.0f ? -sum : sum) * 0.5f;
}

/* what one draw command of the GS path covers */
typedef struct {
    double px, a0px;       /* its triangles' pixels, and those of the triangles whose three corners have alpha 0 */
    u32 tris, seen, a0; /* its triangles, those with a pixel in the target, and those of alpha 0 among them */
} FillArea;
/* Every triangle once: a sprite is its two, a strip its own, a column group's sprite one (batch.h: its command's scissor
 * is the columns' union by now).  Inside the command's scissor and its pass's target, whatever size that is.  Lines and
 * points have no area.  Not looked at: the depth and alpha tests, so a pixel they reject counts; a second GPU draw of
 * the same triangles (AFAIL, DATE's set-up) does not count again */
static void fill_area(const KH1CmdRec *r, const KH1CmdPass *p, const KH1Cmd *c, FillArea *o) {
    const KH1BatchKey *k = c->k;
    const KH1GpuVert *v;
    const s32 x0 = k->sx0 > 0 ? k->sx0 : 0, y0 = k->sy0 > 0 ? k->sy0 : 0;
    const s32 x1 = k->sx1 < (s32)p->w ? k->sx1 : (s32)p->w, y1 = k->sy1 < (s32)p->h ? k->sy1 : (s32)p->h;
    u32 i;
    memset(o, 0, sizeof *o);
    if (!c->hasv || c->d->pipe[0].cls != KH1_PA_TRIANGLES || ((u64)c->v0 + c->nv) * sizeof(KH1GpuVert) > r->vring.head) return;
    v = kh1_cmd_verts(r, c);
    o->tris = c->nv / 3;
    for (i = 0; i < o->tris; i++, v += 3) {
        const f32 px = kh1_cmd_tri_area(v, x0, y0, x1, y1);
        if (!(px > 0.0f)) continue;
        o->seen++;
        o->px += px;
        if (v[0].rgba[3] | v[1].rgba[3] | v[2].rgba[3]) continue;
        o->a0++;
        o->a0px += px;
    }
}

/* 0.0.68 (config fillstat=, host KH1_HOST_FILLSTAT): the GS path's pixels summed over every target, in K pixels (1,024),
 * the blended ones apart: an estimate of the GPU's fill (the 0.0.67 Dive's effects: the GPU ~1.4 s a window busy).
 * 2026-11-14: opt-in.  2026-11-17 (docs/waterfall-fill.md): also the pixels nothing would miss, and why a shader
 * discards.  #527: triangle areas; kh1_cmd_fill_prims and the other counts are triangles (they were primitives), and the
 * native draws kept in the ring are no longer among them (their vertices are not on the screen yet) */
int kh1_cmd_fillstat = 0;
u32 kh1_cmd_fill_kpx, kh1_cmd_fill_bkpx, kh1_cmd_fill_prims, kh1_cmd_fill_a0kpx, kh1_cmd_fill_a0prims, kh1_cmd_fill_a0wkpx;
u32 kh1_cmd_fill_dkpx[4], kh1_cmd_fill_dn[4], kh1_cmd_fill_adn, kh1_cmd_fill_adk[3], kh1_cmd_fill_adkpx[3];
/* px more pixels for a counter of K pixels; rem keeps what is less than one (small triangles add up) */
static void fill_add(u32 *kpx, f32 *rem, double px) {
    const double t = *rem + px * (1.0 / 1024.0);
    const u32 k = (u32)t;
    *kpx += k;
    *rem = (f32)(t - k);
}
static void fillstat(const KH1DrawState *d, const FillArea *a) {
    static f32 rem[11]; /* all, blended, a0, a0w, dkpx's four, adkpx's three */
    const KH1PipeKey *pk = &d->pipe[0];
    int rk;
    kh1_cmd_fill_prims += a->tris;
    if (!a->seen) return;
    fill_add(&kh1_cmd_fill_kpx, &rem[0], a->px);
    if (pk->blend) {
        /* (C = As, D = Cd, the GS formula: a fragment of alpha 0 leaves the colour as it was) */
        const int keeps = d->blend.csel == 0 && (d->blend.abcd >> 6 & 3) == 1 && d->blend.kind != KH1_BLEND_FETCH &&
                          !pk->shader.fetch;
        fill_add(&kh1_cmd_fill_bkpx, &rem[1], a->px);
        /* the triangles every corner of which has alpha 0, where alpha 0 leaves the colour: a MODULATE texture function
         * (the source alpha the vertex's times the texel's, or the vertex's), no depth write.  a0w: those that write
         * the frame's alpha (the GS writes As there unless FBMSK keeps it: not free to skip without looking further) */
        if (a->a0 && keeps && pk->shader.tfx == 0 && !pk->zwrite && d->n == 1) {
            fill_add(&kh1_cmd_fill_a0kpx, &rem[2], a->a0px);
            kh1_cmd_fill_a0prims += a->a0;
            if (d->blend.mask >> 3 & 1) fill_add(&kh1_cmd_fill_a0wkpx, &rem[3], a->a0px);
        }
        /* the blended draws whose shader discards (the alpha test), by what replacing the discard with an alpha-0 output
         * would change: [0] nothing (the colour kept, no depth or alpha write), [1] only the frame's alpha (it writes
         * it), [2] more (a depth write, a second draw, a blend that does not keep the colour at alpha 0); [3] of [0] +
         * [1] the tests that fail only at alpha 0 (GREATER 0, NOTEQUAL 0, GEQUAL 1: the failing fragments are alpha 0
         * already) */
        if (pk->shader.discard == KH1_DISCARD_FAIL) {
            const u32 w = !keeps || pk->zwrite || d->n != 1 ? 2 : (pk->mask >> 3 & 1) ? 1 : 0;
            fill_add(&kh1_cmd_fill_dkpx[w], &rem[4 + w], a->px);
            kh1_cmd_fill_dn[w] += a->seen;
            if (w < 2 && ((d->atest.atst == KH1_ATST_GREATER && d->atest.aref == 0) ||
                          (d->atest.atst == KH1_ATST_NOTEQUAL && d->atest.aref == 0) ||
                          (d->atest.atst == KH1_ATST_GEQUAL && d->atest.aref == 1))) {
                fill_add(&kh1_cmd_fill_dkpx[3], &rem[7], a->px);
                kh1_cmd_fill_dn[3] += a->seen;
            }
        }
    }
    /* the draws that read the frame's alpha, by kind: [0] a C = Ad blend, [1] a frame read, [2] DATE (its set-up, or in the
     * draw's own shader) */
    rk = d->setup || pk->shader.datm ? 2 : pk->shader.fetch ? 1 : pk->blend && d->blend.csel == 1 ? 0 : -1;
    if (rk >= 0) {
        kh1_cmd_fill_adn += a->seen;
        kh1_cmd_fill_adk[rk] += a->seen;
        fill_add(&kh1_cmd_fill_adkpx[rk], &rem[8 + rk], a->px);
    }
}

/* 2026-12-15 (gsfill; host KH1_HOST_GSFILL=F0,F1, #527: config gsfill=F0,F1,STEP; docs/native-renderer-a.md "The GS
 * path's draws"): the GS path's draws into the 3D target from frame F0 to F1, grouped by texture (TEX0, or the render
 * target sampled), blend formula and state, with their pixels; the 30 largest printed at F1, and with a STEP again
 * every STEP frames.  The native draws kept in the ring (matrices, skinned, joined indices) are groups too, with their
 * vertices only: those are not on the screen yet.  The table (56 KiB) is taken from the heap when the first frame is
 * counted */
u32 kh1_cmd_gsfill_f0, kh1_cmd_gsfill_f1, kh1_cmd_gsfill_step;
unsigned long kh1_host_frame(void) __attribute__((weak));
void *calloc(__SIZE_TYPE__, __SIZE_TYPE__);
#define GF_MAX 1024
typedef struct { u32 tex0, tex1, samples, abcd, fl, cmds, tris, nv; double px; } GfGrp;
static GfGrp *gfg;
static u32 gfn, gf_done, gf_lost, gf_pics, gf_lastf;
static double gf_all, gf_blend;
static void gsfill_report(void) {
    u32 i, j, top[30], nt = 0;
    const double per = gf_pics ? 1.0 / gf_pics : 0.0;
    for (i = 0; i < 30 && i < gfn; i++) {
        u32 b = ~0u;
        for (j = 0; j < gfn; j++) {
            u32 q, taken = 0;
            for (q = 0; q < nt; q++) taken |= top[q] == j;
            /* (a draw weighs as 50 pixels, so that the native groups are listed too) */
            if (!taken && (b == ~0u || gfg[j].px + gfg[j].cmds * 50.0 > gfg[b].px + gfg[b].cmds * 50.0)) b = j;
        }
        top[nt++] = b;
    }
    printf("kh1-host: gsfill frames %u-%u: %u pictures recorded; the GS path's triangles cover %.0f K pixels of the 3D "
           "target a picture, %.0f K of them blended, in %u groups%s\n", kh1_cmd_gsfill_f0, kh1_cmd_gsfill_f1, gf_pics,
           gf_all * per / 1024.0, gf_blend * per / 1024.0, gfn, gf_lost ? " (groups full)" : "");
    for (i = 0; i < nt; i++) {
        const GfGrp *g = &gfg[top[i]];
        static const char *const src[4] = { "GS", "native(mat)", "native(skin)", "native(idx)" };
        const u32 f = g->abcd & 0xCF; /* (C, bits 4-5, is As, Ad or FIX) */
        printf("kh1-host: gsfill %5.1f%% %7.1f Kpx %6.1f draws %7.1f tris %7.0f verts /picture: %s %s tbp %04x psm %02x "
               "%ux%u%s abcd %02x%s%s%s%s\n",
               100.0 * g->px / (gf_all > 0.0 ? gf_all : 1.0), g->px * per / 1024.0, g->cmds * per, g->tris * per,
               g->nv * per, src[g->fl >> 4 & 3], g->samples ? "target" : "texture", g->tex0 & 0x3fff,
               g->tex0 >> 20 & 0x3f, 1u << (g->tex0 >> 26 & 15), 1u << ((g->tex0 >> 30 | g->tex1 << 2) & 15),
               g->fl & 1 ? " blend" : " opaque", g->abcd & 0xff,
               !(g->fl & 1) ? "" : f == 0x44 ? " (over)" : f == 0x48 ? " (adds)" : f == 0x42 ? " (subtracts)" : "",
               g->fl & 2 ? " discard" : "", g->fl & 4 ? " zwrite" : "", g->fl & 8 ? " ztest" : "");
    }
}
void kh1_cmd_gsfill_end(void) { /* (at the host's exit: the report if frame F1 was never reached) */
    printf("kh1-host: gsfill: the last frame recorded %u%s\n", gf_lastf, gf_done ? "" : " (F1 not reached: the report so far)");
    if (gf_done) return;
    kh1_cmd_gsfill_f1 = gf_lastf > kh1_cmd_gsfill_f0 ? gf_lastf : kh1_cmd_gsfill_f0 + 1;
    gsfill_report();
}
/* is this frame counted?  Prints the window that ended before it */
static int gsfill_on(void) {
    u32 f;
    if (!kh1_cmd_gsfill_f1 || gf_done || !kh1_host_frame) return 0;
    gf_lastf = f = (u32)kh1_host_frame();
    if (f < kh1_cmd_gsfill_f0) return 0;
    if (f >= kh1_cmd_gsfill_f1) {
        gsfill_report();
        if (!kh1_cmd_gsfill_step) {
            gf_done = 1;
            return 0;
        }
        kh1_cmd_gsfill_f0 = f - (f - kh1_cmd_gsfill_f1) % kh1_cmd_gsfill_step;
        kh1_cmd_gsfill_f1 = kh1_cmd_gsfill_f0 + kh1_cmd_gsfill_step;
        gfn = gf_lost = gf_pics = 0;
        gf_all = gf_blend = 0.0;
    }
    if (!gfg && !(gfg = (GfGrp *)calloc(GF_MAX, sizeof *gfg))) {
        printf("kh1-host: gsfill: no memory for its table, nothing counted\n");
        gf_done = 1;
        return 0;
    }
    return 1;
}
/* a draw command into the 3D target; src: 0 the GS path's, 1 to 3 a native draw kept in the ring */
static void gsfill(const KH1Cmd *c, u32 src, const FillArea *a) {
    const KH1DrawState *d = c->d;
    const KH1PipeKey *pk = &d->pipe[0];
    const u32 abcd = pk->blend ? d->blend.abcd : 0;
    const u32 fl = (pk->blend ? 1u : 0u) | (pk->shader.discard ? 2u : 0u) | (pk->zwrite ? 4u : 0u) |
                   (pk->ztest != KH1_ZTST_ALWAYS ? 8u : 0u) | src << 4;
    GfGrp *g = gfg;
    u32 j;
    gf_all += a->px;
    if (pk->blend) gf_blend += a->px;
    for (j = 0; j < gfn; j++, g++)
        if (g->tex0 == d->tex0_lo && g->tex1 == d->tex0_hi && g->samples == c->samples && g->abcd == abcd && g->fl == fl) break;
    if (j == gfn) {
        if (gfn == GF_MAX) { gf_lost++; return; }
        gfn++;
        memset(g, 0, sizeof *g);
        g->tex0 = d->tex0_lo;
        g->tex1 = d->tex0_hi;
        g->samples = c->samples;
        g->abcd = abcd;
        g->fl = fl;
    }
    g->cmds++;
    g->tris += a->tris;
    g->nv += c->nv;
    g->px += a->px;
}
/* the frame's draws, as they go to the GPU (after what kh1_cmd_frame drops, joins and moves) */
static void fill_frame(const KH1CmdRec *r) {
    const int by_group = gsfill_on();
    u32 i, main_draws = 0;
    if (!by_group && !kh1_cmd_fillstat) return;
    for (i = 0; i < r->ncmd; i++) {
        const KH1Cmd *c = &r->cmd[i];
        const u32 src = c->xi32 ? 3 : c->skin ? 2 : c->nmat ? 1 : 0;
        const KH1CmdPass *p;
        FillArea a;
        if (c->kind != KH1_CMD_DRAW || c->xv || !c->nv || c->lost || c->pass >= r->npass) continue;
        p = &r->pass[c->pass];
        if (src) memset(&a, 0, sizeof a);
        else fill_area(r, p, c, &a);
        if (!src && kh1_cmd_fillstat) fillstat(c->d, &a);
        if (by_group && p->rt == KH1_RT_MAIN) {
            gsfill(c, src, &a);
            main_draws++;
        }
    }
    if (main_draws) gf_pics++;
}
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

/* (memset, memcpy, memmove, sprintf, strlen: <string.h> and <stdio.h> above) */

static u32 tgt_key(u32 rt, u32 fbp, u32 fbw) { return rt | fbp << 8 | fbw << 20; }

/* a colour target's index, added when add is set; ~0 when unknown */
static u32 tgt_find(KH1CmdRec *r, u32 key, int add) {
    u32 i;
    for (i = 0; i < r->ntgt; i++)
        if (r->tgt[i] == key) return i;
    if (!add || r->ntgt == KH1_CMD_TARGETS) return ~0u;
    r->tgt[r->ntgt] = key;
    r->tdrawn[r->ntgt] = 0;
    r->tpages[r->ntgt] = 0;
    return r->ntgt++;
}

/* #486 (config.txt tgtpsm=, default 1): a transfer's targets by the pages its rectangle really lies in, worked out by
 * the transfer's own format; 0 = as before (tgt_at_ct32: every format taken for CT32, and every page between the first
 * and the last taken for touched); 2 = 1 with its check: the pages found again texel by texel with gsmem.c's
 * addresses, and the transfers whose target is another than tgtpsm=0's counted (kh1_cmd_tp_*) */
int kh1_cmd_tgtpsm = 1;
volatile u32 kh1_cmd_tp_n[4], kh1_cmd_tp_false[4], kh1_cmd_tp_missed[4], kh1_cmd_tp_other[4], kh1_cmd_tp_checked,
    kh1_cmd_tp_bad, kh1_cmd_tp_saved, kh1_cmd_tp_added;
u32 kh1_gsmem_addr(u32 psm, u32 bp, u32 bw, u32 x, u32 y) __attribute__((weak)); /* (not in tools/host/drawpipes.py's link) */

/* session 127: 1 + the target whose pages the rectangle (x, y) w x h of a buffer at block bp, bw wide lies in
 * (page granularity, a CT32 page's 64 x 32 pixels, as host/null/gsmem.c marks them), 0 none */
static u8 tgt_at_ct32(const KH1CmdRec *r, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h) {
    u32 p0, p1, i;
    if (!bw) bw = 1;
    if (!w) w = 1;
    if (!h) h = 1;
    p0 = bp / 32 + y / 32 * bw + x / 64;
    p1 = bp / 32 + (y + h - 1) / 32 * bw + (x + w - 1) / 64;
    for (i = 0; i < r->ntgt; i++) {
        u32 f = r->tgt[i] >> 8 & 0xFFF;
        if (p0 < f + r->tpages[i] && p1 >= f) return (u8)(i + 1);
    }
    return 0;
}

/* the first target with a page of pg (512 bits), 1 + its index, 0 none */
static u8 tp_first(const KH1CmdRec *r, const u32 *pg) {
    u32 i, q;
    for (i = 0; i < r->ntgt; i++) {
        u32 f = r->tgt[i] >> 8 & 0xFFF;
        for (q = f; q < f + r->tpages[i] && q < 512; q++)
            if (pg[q >> 5] >> (q & 31) & 1) return (u8)(i + 1);
    }
    return 0;
}
/* a block's number in its page, from its column and row there: 8 x 4 blocks (CT32, T8), 4 x 8 (CT16, T4), CT16S's */
static u32 tp_blk(u32 kind, u32 x, u32 y) {
    if (kind == 0) return (x & 1) | (y & 1) << 1 | (x & 2) << 1 | (y & 2) << 2 | (x & 4) << 2;
    if (kind == 1) return (y & 1) | (x & 1) << 1 | (y & 2) << 1 | (x & 2) << 2 | (y & 4) << 2;
    return (y & 1) | (x & 1) << 1 | (y & 4) | (y & 2) << 2 | (x & 2) << 3;
}
/* #486: the pages a rectangle of a buffer lies in, by its format, into pg (512 bits).  A page: 64 x 32 (the 32-bit formats, T8H, T4HL and T4HH in their upper
 * bits), 64 x 64 (16-bit), 128 x 64 (T8), 128 x 128 (T4).  A buffer that starts inside a page (BP's low 5 bits) has
 * its page's last blocks in the next one, so there each block of the rectangle is looked at */
void kh1_cmd_rect_pages(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h, u32 *pg) {
    u32 kind = 0, lw = 6, lh = 5, lbw = 3, lbh = 3, row = bw, cx, cy, bx, by, x1, y1, o = bp & 31;
    if ((psm & 0xF) == 2 || (psm & 0xF) == 0xA) kind = psm & 8 ? 2 : 1, lh = 6, lbw = 4;
    else if (psm == 0x13) lw = 7, lh = 6, lbw = 4, lbh = 4, row = bw >> 1;
    else if (psm == 0x14) kind = 1, lw = 7, lh = 7, lbw = 5, lbh = 4, row = bw >> 1;
    if (!w) w = 1;
    if (!h) h = 1;
    x1 = x + w - 1;
    y1 = y + h - 1;
    memset(pg, 0, 16 * sizeof pg[0]);
    for (cy = y >> lh; cy <= y1 >> lh; cy++)
        for (cx = x >> lw; cx <= x1 >> lw; cx++) {
            /* (coordinates wrap at 2048, pages at 512) */
            u32 q = (bp >> 5) + (cy & (2047 >> lh)) * row + (cx & (2047 >> lw)), q1 = (q + 1) & 511;
            u32 bx0, bx1, by0, by1;
            q &= 511;
            if (!o) {
                pg[q >> 5] |= 1u << (q & 31);
                continue;
            }
            bx0 = cx == x >> lw ? (x & ((1u << lw) - 1)) >> lbw : 0;
            bx1 = cx == x1 >> lw ? (x1 & ((1u << lw) - 1)) >> lbw : (1u << (lw - lbw)) - 1;
            by0 = cy == y >> lh ? (y & ((1u << lh) - 1)) >> lbh : 0;
            by1 = cy == y1 >> lh ? (y1 & ((1u << lh) - 1)) >> lbh : (1u << (lh - lbh)) - 1;
            for (by = by0; by <= by1; by++)
                for (bx = bx0; bx <= bx1; bx++)
                    if (o + tp_blk(kind, bx, by) < 32) pg[q >> 5] |= 1u << (q & 31);
                    else pg[q1 >> 5] |= 1u << (q1 & 31);
        }
}
static u8 tgt_at(const KH1CmdRec *r, u32 bp, u32 bw, u32 psm, u32 x, u32 y, u32 w, u32 h) {
    u32 pg[16];
    if (!kh1_cmd_tgtpsm) return tgt_at_ct32(r, bp, bw, x, y, w, h);
    kh1_cmd_rect_pages(psm, bp, bw, x, y, w, h, pg);
    return tp_first(r, pg);
}
/* tgtpsm=2: the answer `got` against the texels' own addresses, and against tgtpsm=0's (kind: 0 an upload, 1 a copy's
 * destination, 2 its source, 3 a CLUT load); returns tgtpsm=0's */
static u8 tp_check(const KH1CmdRec *r, u32 kind, u8 got, u32 bp, u32 bw, u32 psm, u32 x, u32 y, u32 w, u32 h) {
    u8 old = tgt_at_ct32(r, bp, bw, x, y, w, h);
    u32 pg[16], xx, yy;
    kh1_cmd_tp_n[kind]++;
    if (old != got) {
        if (!got) kh1_cmd_tp_false[kind]++;
        else if (!old) kh1_cmd_tp_missed[kind]++;
        else kh1_cmd_tp_other[kind]++;
    }
    if (!kh1_gsmem_addr || kh1_gsmem_addr(psm, 0, 1, 0, 0) == ~0u) return old;
    memset(pg, 0, sizeof pg);
    for (yy = y; yy < y + (h ? h : 1); yy++)
        for (xx = x; xx < x + (w ? w : 1); xx++) {
            u32 a = kh1_gsmem_addr(psm, bp, bw, xx, yy), sh = psm == 0x14 ? 14 : psm == 0x13 ? 13 : (psm & 0xF) == 2 ||
                    (psm & 0xF) == 0xA ? 12 : 11; /* (a page's units) */
            pg[a >> sh >> 5 & 15] |= 1u << (a >> sh & 31);
        }
    kh1_cmd_tp_checked++;
    if (tp_first(r, pg) != got && kh1_cmd_tp_bad++ < 16)
        printf("kh1: tgtpsm check: buffer %04x bw %u psm %02x (%u, %u) %u x %u: target %u, by its texels %u\n", bp, bw,
               psm, x, y, w, h, got, tp_first(r, pg));
    return old;
}
/* tgtpsm=2: the scene ends tgtpsm=0 would have asked for (as r->split and r->pwrote, of one recorder) */
static u8 tp_split;
static u32 tp_pwrote;

/* session 137v: the GS pages of a buffer rectangle marked (mode 1), cleared (0) or tested (2) as the CPU's latest
 * write: an upload into a target's pages after its draws (the characters' textures and CLUTs stream into the slot
 * capture's pages), which the texture and palette caches read from GS memory rather than from the target's pixels.
 * A page's pixels by the PSM's bits: 32 64 x 32, 16 64 x 64, 8 128 x 64, 4 128 x 128. */
static int cpu_pages(KH1CmdRec *r, u32 bp, u32 bw, u32 psm, u32 x, u32 y, u32 w, u32 h, int mode) {
    u32 bits = psm == 0x13 || psm == 0x1B ? 8 : psm == 0x14 || psm == 0x24 || psm == 0x2C ? 4 : psm == 2 || psm == 0xA ||
               psm == 0x32 || psm == 0x3A ? 16 : 32;
    u32 pw = bits <= 8 ? 128 : 64, ph = bits == 32 ? 32 : bits == 4 ? 128 : 64, row, p, yy;
    if (!bw) bw = 1;
    if (!w) w = 1;
    if (!h) h = 1;
    row = (bw * 64 + pw - 1) / pw;
    for (yy = y / ph; yy <= (y + h - 1) / ph; yy++)
        for (p = bp / 32 + yy * row + x / pw; p <= bp / 32 + yy * row + (x + w - 1) / pw && p < 512; p++) {
            if (mode == 2) { if (r->cpu_pages[p >> 5] >> (p & 31) & 1) return 1; }
            else if (mode) r->cpu_pages[p >> 5] |= 1u << (p & 31);
            else r->cpu_pages[p >> 5] &= ~(1u << (p & 31));
        }
    return 0;
}

/* the same scene: the same colour target, and the same depth buffer or none on one side (a draw that neither
 * tests nor writes Z draws the same with the pass's depth buffer bound, so the scene goes on; batch.c's pass
 * count still splits there) */
static int same_pass(const KH1CmdPass *p, const KH1BatchKey *k) {
    return p->rt == k->rt && p->psm == k->psm && p->fbp == k->fbp && p->fbw == k->fbw &&
           (p->depth == k->depth || p->depth == KH1_DS_NONE || k->depth == KH1_DS_NONE);
}

static void new_pass(KH1CmdRec *r, const KH1BatchKey *k, const KH1RenderPass *rp) {
    KH1CmdPass *p;
    f32 *u;
    u32 t;
    if (r->npass == KH1_CMD_PASSES) { r->dropped++; return; }
    p = &r->pass[r->npass++];
    memset(p, 0, sizeof *p);
    p->rt = k->rt;
    p->psm = k->psm;
    p->depth = k->depth;
    p->fbp = k->fbp;
    p->fbw = k->fbw;
    p->w = rp->w;
    p->h = rp->h;
    p->cmd0 = r->ncmd;
    t = tgt_find(r, tgt_key(k->rt, k->fbp, k->fbw), 1);
    p->tgt = t == ~0u ? 0xFF : (u8)t;
    /* (0.0.225: target.c's vm, not ox: a capture has the view's margin with ox 0) */
    if (t != ~0u) r->tsw[t] = rp->vm && rp->scale > 0.0f ? (f32)rp->w / rp->scale : 0.0f;
    if (t != ~0u) { /* the GS pages it spans: FBW by its rows (the pass's height unscaled) */
        u32 rows = (u32)(rp->scale > 0.0f ? rp->h / rp->scale + 0.5f : (f32)rp->h), n = (k->fbw ? k->fbw : 1) * ((rows + 31) / 32);
        if (n > r->tpages[t]) r->tpages[t] = n;
        { /* session 137v: the GPU writes these pages from here on */
            u32 q;
            for (q = k->fbp; q < k->fbp + n && q < 512; q++) r->cpu_pages[q >> 5] &= ~(1u << (q & 31));
        }
    }
    u = (f32 *)kh1_ring_alloc(&r->uring, KH1_RING_UNIFORM_SLOT, KH1_RING_UNIFORM_SLOT);
    if (u) {
        u[0] = rp->w ? 2.0f / rp->w : 0.0f;
        u[1] = rp->h ? 2.0f / rp->h : 0.0f;
        u[2] = u[3] = -1.0f;
        p->uoff = (u32)((u8 *)u - (r->uring.base + r->uring.cur * r->uring.slot));
    } else {
        r->frame.lost++;
    }
}

int kh1_cmd_tgtclamp = 1; /* 2026-11-12: sampled()'s page check to the target's row length (0: as before) */
/* the target a draw samples (1 + its index; 0 none: no texture, or GS memory's texels through the texture cache) */
static u32 sampled(KH1CmdRec *r, const KH1DrawState *d, u8 *wtex) {
    *wtex = 0;
    if (d->pipe[0].shader.tex) {
        u32 tbp = d->tex0_lo & 0x3FFF, tbw = d->tex0_lo >> 14 & 63, psm = d->tex0_lo >> 20 & 63, t;
        /* session 137v: not when an upload wrote its pages since the target's last draw (cpu_pages) */
        if (!(tbp & 31)) {
            t = tgt_find(r, tgt_key(kh1_target_id(tbp / 32, tbw, psm), tbp / 32, tbw), 0);
            /* 0.0.72: the display (CT24) read as a CT32 texture, as the field menu's capture (capture.c func_0010a3e8)
             * shrinks it into the slot: the display's target, not GS memory's stale bytes */
            if (t == ~0u && psm == 0x00) t = tgt_find(r, tgt_key(kh1_target_id(tbp / 32, tbw, 0x01), tbp / 32, tbw), 0);
            if (t != ~0u) { /* the texture's rows inside the target (a 512-row binding of a 384-row target) */
                u32 th = 1u << ((d->tex0_lo >> 30 | d->tex0_hi << 2) & 15), rows = r->tpages[t] / (tbw ? tbw : 1) * 32;
                u32 tw = 1u << (d->tex0_lo >> 26 & 15), cols = (tbw ? tbw : 1) * 64;
                /* 2026-11-12 (stage7-texsrc, config tgtclamp=): and its columns inside the target's row length.  The
                 * Destiny Islands' room 3 events sample the 3D target (1a00, 512 wide) as a 1024 x 1024 texture: the
                 * check's columns past 512 named the next page row's pages, past the target's last row too, where
                 * uploads land each frame, so the draw went to GS memory's bytes (vitagl.c loose_texture: 4 MiB
                 * converted a frame, the 0.3.0 cutscenes at ~7 fps).  The target's texture is bound with its own
                 * width's view (vitagl.c view[]), so only the target's columns are read */
                if (kh1_cmd_tgtclamp && tw > cols) tw = cols;
                if (!cpu_pages(r, tbp, tbw, psm, 0, 0, tw, th < rows || !rows ? th : rows, 2)) {
                    *wtex = r->tsw[t] > 0.0f;
                    return t + 1;
                }
            }
        }
    }
    return 0;
}

/* wide screen (2026-11-11): the shader's region on u (kh1_shader_uniforms' u_r.xy, u_c.z) in the units of s taken by
 * sk.  REGION_CLAMP's bounds are TW's texels over 2^TW: times sk.  A MAXU past TW (sampler.c's past: the lens grid's
 * 676 over the view-wide copy) is the target's edge.  REGION_REPEAT's period and fix the same way */
static void sk_region(const KH1DrawState *d, f32 sk, f32 sof, f32 *fu) {
    const KH1SamplerAxis *a = &d->sampler.u;
    if (a->shader == KH1_SHADER_CLAMP) {
        fu[8] = (fu[8] + sof) * sk;
        fu[9] = a->past ? 1.0f : (fu[9] + sof) * sk;
    } else if (a->shader == KH1_SHADER_TAPS) {
        fu[8] /= sk;
        fu[9] *= sk;
        fu[14] *= sk;
    }
}

/* 2026-11-16 (cmdptr, cmdbuf.h KH1CmdState; docs/cmd-state-ptr.md) */
int kh1_cmd_cmdptr = 1;
u32 kh1_cmd_cmdptr_new, kh1_cmd_cmdptr_kept, kh1_cmd_cmdptr_ukept, kh1_cmd_cmdptr_cow;
const KH1CmdState kh1_cmd_nostate;
static KH1CmdState *st_of(const KH1Cmd *c) { return (KH1CmdState *)(void *)c->k; } /* (k is a record's first field) */
/* the record a new draw command of k / d points at: the last one made when cmdptr is on and it holds the same bytes, else
 * a new one (0: the table is full) */
static KH1CmdState *st_take(KH1CmdRec *r, const KH1BatchKey *k, const KH1DrawState *d) {
    KH1CmdState *s;
    if (kh1_cmd_cmdptr && r->nst) {
        s = &r->st[r->st_last];
        if (!memcmp(&s->k, k, sizeof *k) && !memcmp(&s->d, d, sizeof *d)) {
            if (s->refs < 2) s->refs++;
            kh1_cmd_cmdptr_kept++;
            return s;
        }
    }
    if (r->nst == KH1_CMD_STATES) return 0;
    r->st_last = r->nst;
    s = &r->st[r->nst++];
    s->k = *k;
    s->d = *d;
    s->uok = 0;
    s->refs = 1;
    kh1_cmd_cmdptr_new++;
    return s;
}
/* the record c points at, made its own to be written (on_event's WIDEN): a shared one copied first (0: no room) */
static KH1CmdState *st_own(KH1CmdRec *r, KH1Cmd *c) {
    KH1CmdState *s = st_of(c), *n;
    if (s->refs < 2) return s;
    if (r->nst == KH1_CMD_STATES) return 0;
    n = &r->st[r->nst++];
    *n = *s;
    n->refs = 1;
    c->k = &n->k;
    c->d = &n->d;
    kh1_cmd_cmdptr_cow++;
    return n;
}

void kh1_cmd_copy_cmds(KH1CmdRec *dst, const KH1CmdRec *src) {
    u32 i;
    const u8 *a = (const u8 *)src->st, *e = (const u8 *)(src->st + src->nst);
    memcpy(dst->cmd, src->cmd, src->ncmd * sizeof src->cmd[0]);
    memcpy(dst->st, src->st, src->nst * sizeof src->st[0]);
    dst->nst = src->nst;
    dst->st_last = src->st_last;
    for (i = 0; i < src->ncmd; i++) {
        KH1Cmd *c = &dst->cmd[i];
        const u8 *q = (const u8 *)c->k;
        if (q >= a && q < e) {
            const KH1CmdState *s = &dst->st[((const KH1CmdState *)(const void *)q) - src->st];
            c->k = &s->k;
            c->d = &s->d;
        }
    }
}

/* 2026-12-15 (host KH1_HOST_SPLITS=F0,F1, a census; nothing changed): why a pass's scene is split by a transfer, for
 * frames F0..F1: the cause (1 a draw samples a target this pass wrote, 2 a copy touching a target, 3 an upload into the
 * open pass's own target, 4 a CLUT read from the open pass's own target) and the transfer's key, and whether the pass
 * split is the 3D target's */
u32 kh1_cmd_splits_f0, kh1_cmd_splits_f1;
volatile u32 kh1_cmd_sum_passes, kh1_cmd_sum_main, kh1_cmd_sum_draws, kh1_cmd_sum_frames;
static struct { u32 cause, key, rt, n; } spl_g[128];
static u32 spl_n, spl_frames, spl_passes, spl_main, spl_lastf, spl_hoists, spl_xj;
unsigned long kh1_host_frame(void) __attribute__((weak));
static int spl_on(void) {
    unsigned long f;
    if (!kh1_cmd_splits_f1 || !kh1_host_frame) return 0;
    f = kh1_host_frame();
    return f >= kh1_cmd_splits_f0 && f <= kh1_cmd_splits_f1;
}
static void spl_note(KH1CmdRec *r, u32 cause, u32 key) {
    u32 i, rt;
    if (!spl_on() || !r->npass) return;
    rt = r->pass[r->npass - 1].rt;
    for (i = 0; i < spl_n; i++)
        if (spl_g[i].cause == cause && spl_g[i].key == key && spl_g[i].rt == rt) break;
    if (i == spl_n) {
        if (spl_n == 128) return;
        spl_n++;
        spl_g[i].cause = cause, spl_g[i].key = key, spl_g[i].rt = rt, spl_g[i].n = 0;
    }
    spl_g[i].n++;
}
void kh1_cmd_splits_end(void) {
    static const char *cn[] = { "?", "sampled a target written in the pass", "copy", "upload into its own target",
                                "CLUT from its own target" };
    u32 i, j, f = spl_frames ? spl_frames : 1;
    printf("kh1-host: splits frames %u-%u: %u frames, %.1f passes a frame (%.1f of the 3D target), %.1f transfers "
           "joined, %.1f passes hoisted a frame\n", kh1_cmd_splits_f0, kh1_cmd_splits_f1, spl_frames,
           (double)spl_passes / f, (double)spl_main / f, (double)spl_xj / f, (double)spl_hoists / f);
    for (i = 0; i < spl_n; i++) /* (largest first) */
        for (j = i + 1; j < spl_n; j++)
            if (spl_g[j].n > spl_g[i].n) { u32 t[4]; memcpy(t, &spl_g[i], 16); memcpy(&spl_g[i], &spl_g[j], 16); memcpy(&spl_g[j], t, 16); }
    { extern u32 kh1_cmd_hoist_no[16];
      printf("kh1-host: splits hoist refused:");
      for (i = 0; i < 16; i++) if (kh1_cmd_hoist_no[i]) printf(" [%u] %.2f", i, (double)kh1_cmd_hoist_no[i] / f);
      printf(" /frame\n"); }
    for (i = 0; i < spl_n && i < 24; i++)
        printf("kh1-host: splits %6.2f /frame: rt %u, %s, key %08x\n", (double)spl_g[i].n / f, spl_g[i].rt,
               cn[spl_g[i].cause < 5 ? spl_g[i].cause : 0], spl_g[i].key);
}
static void atf_gs_new(KH1CmdRec *r, KH1Cmd *c, const KH1DrawState *d); /* (natra-10 atfree, below native()) */
extern int kh1_cmd_hazecut;
static void hazecut(KH1CmdRec *r); /* (2026-12-15, below) */
static void new_cmd(KH1CmdRec *r, const KH1BatchKey *k, const KH1DrawState *d, const KH1RenderPass *rp) {
    KH1Cmd *c;
    KH1CmdState *s;
    u8 *u, wtex;
    u32 smp = sampled(r, d, &wtex);
    int same = r->npass && same_pass(&r->pass[r->npass - 1], k), was = 0;
    if (kh1_cmd_tgtpsm >= 2) was = tp_split || (smp && (tp_pwrote >> (smp - 1) & 1));
    if (same && !r->split && smp && (r->pwrote >> (smp - 1) & 1)) r->split = 1, spl_note(r, 1, smp); /* a target written in this pass */
    if (same && r->split) r->frame.splits++;
    if (kh1_cmd_tgtpsm >= 2) {
        if (same && was != (r->split != 0)) ++*(was ? &kh1_cmd_tp_saved : &kh1_cmd_tp_added);
        if (!same || was) tp_pwrote = 0;
        tp_split = 0;
    }
    if (!same || r->split) {
        new_pass(r, k, rp);
        r->pwrote = 0;
        smp = sampled(r, d, &wtex); /* new_pass gave the target's pages back to the GPU (cpu_pages) */
    } else if (r->pass[r->npass - 1].depth != k->depth && k->depth != KH1_DS_NONE) {
        r->pass[r->npass - 1].depth = k->depth; /* the scene binds the depth buffer from its start */
        r->frame.depth_joins++;
    } else if (r->pass[r->npass - 1].depth != k->depth) {
        r->frame.depth_joins++;
    }
    r->split = 0;
    jb_close(r); /* (0.0.63, natjcb: the draw before is done) */
    if (r->ncmd == KH1_CMD_MAX || !r->npass || !(s = st_take(r, k, d))) { r->dropped++; r->cur = -1; return; }
    r->cur = (s32)r->ncmd;
    c = &r->cmd[r->ncmd++];
    memset(c, 0, sizeof *c);
    c->k = &s->k;
    c->d = &s->d;
    c->kind = KH1_CMD_DRAW;
    c->tslot = d->pipe[0].shader.tex ? r->tslot : -1;
    c->pslot = d->pipe[0].shader.tex ? r->pslot : -1;
    c->pass = r->npass - 1;
    r->pass[c->pass].ncmd = r->ncmd - r->pass[c->pass].cmd0;
    r->pass[c->pass].ndraw++;
    atf_gs_new(r, c, d);
    if (smp && wtex) {
        u32 lw = d->tex0_lo >> 26 & 15;
        c->sk = (f32)(1u << (lw > 10 ? 10 : lw)) / r->tsw[smp - 1];
        /* 2026-12-08 (cmdbuf.h grabcanvas): a canvas u under a region inside TW, no full-screen stretch: + the margin */
        if (kh1_cmd_grabcanvas && r->ustr <= 0 && d->pipe[0].shader.fst && d->sampler.u.shader == KH1_SHADER_CLAMP &&
            !d->sampler.u.past && r->tsw[smp - 1] > 512.0f) {
            c->sof = (r->tsw[smp - 1] - 512.0f) * 0.5f / (f32)(1u << (lw > 10 ? 10 : lw));
            kh1_cmd_grabcanvas_n++;
        }
    } else if (r->ustr > 0 && d->pipe[0].shader.tex) {
        c->sk = 8192.0f / (f32)r->ustr;
    }
    if (kh1_cmd_cmdptr && s->uok && s->usk == c->sk && s->usof == c->sof) { /* (cmdptr: the record's uniforms, worked out from the same state
                                                        * and stretch) */
        c->uoff = s->uoff;
        kh1_cmd_cmdptr_ukept++;
        u = 0;
    } else {
        u = (u8 *)kh1_ring_alloc(&r->uring, KH1_RING_UNIFORM_SLOT, KH1_RING_UNIFORM_SLOT);
        if (!u) c->lost = 1;
    }
    if (u) { /* session 127: what the generated shaders read (shadergen.h: u_a, u_b, u_r, u_c) */
        f32 fu[16];
        memset(u, 0, KH1_RING_UNIFORM_SLOT);
        kh1_shader_uniforms(d, fu);
        if (c->sk != 0.0f) sk_region(d, c->sk, c->sof, fu);
        memcpy(u, fu, sizeof fu < KH1_RING_UNIFORM_SLOT ? sizeof fu : KH1_RING_UNIFORM_SLOT);
        c->uoff = (u32)(u - (r->uring.base + r->uring.cur * r->uring.slot));
        s->uoff = c->uoff;
        s->usk = c->sk;
        s->usof = c->sof;
        s->uok = 1;
    }
    if (smp) {
        c->samples = (u8)smp;
        c->wtex = wtex;
    }
}

/* Clears (the GS has none): the pass's leading draws that write every channel without reading the target
 * (no blend, no partial mask, no frame fetch, no DATE), as axis-aligned rectangles (sprites) clipped to their
 * command's final scissor (a column group's union), covering the target: the game clears in 32-pixel strips.
 * Coverage is kept on an 8 x 8 cell grid (a cell counts when every pixel of it inside the target is covered:
 * cell[] holds a bit per column),
 * so a pass of strips counts as cleared.  For depth the same with the draws that write Z under ALWAYS,
 * before the first draw that tests Z. */
#define CELL 8
#define CELLS_W 128 /* targets up to 1024 x 1024 at the cell size */
static u8 cell[CELLS_W][CELLS_W], cmask[CELLS_W];

static int reads_dst(const KH1DrawState *d, u32 psm) {
    const KH1PipeKey *k = &d->pipe[0];
    return d->setup || k->blend || (k->mask & 7) != 7 || (!(k->mask & 8) && psm != 1) || k->shader.fetch ||
           k->stencil;
}

/* marks the cells the command's rectangles cover; 0 when a primitive is not a rectangle */
static int cover_cmd(const KH1CmdRec *r, const KH1CmdPass *p, const KH1Cmd *c) {
    const KH1GpuVert *v = kh1_cmd_verts(r, c);
    u32 i, j;
    if (!c->hasv || c->lost || c->nv % 6) return 0;
    for (i = 0; i < c->nv; i += 6) {
        f32 x0 = v[i].x, x1 = v[i].x, y0 = v[i].y, y1 = v[i].y;
        s32 px0, px1, py0, py1, cx, cy, cx0;
        for (j = 1; j < 6; j++) {
            if (v[i + j].x < x0) x0 = v[i + j].x;
            if (v[i + j].x > x1) x1 = v[i + j].x;
            if (v[i + j].y < y0) y0 = v[i + j].y;
            if (v[i + j].y > y1) y1 = v[i + j].y;
        }
        for (j = 0; j < 6; j++)
            if ((v[i + j].x != x0 && v[i + j].x != x1) || (v[i + j].y != y0 && v[i + j].y != y1)) return 0;
        /* the pixels whose centres the rectangle covers, inside the scissor and the target */
        px0 = (s32)(x0 - 0.5f + 0.999f);
        py0 = (s32)(y0 - 0.5f + 0.999f);
        px1 = (s32)(x1 - 0.5f + 0.999f);
        py1 = (s32)(y1 - 0.5f + 0.999f);
        if (x0 < 0.5f) px0 = 0;
        if (y0 < 0.5f) py0 = 0;
        if (px0 < c->k->sx0) px0 = c->k->sx0;
        if (py0 < c->k->sy0) py0 = c->k->sy0;
        if (px1 > c->k->sx1) px1 = c->k->sx1;
        if (py1 > c->k->sy1) py1 = c->k->sy1;
        if (px1 > (s32)p->w) px1 = (s32)p->w;
        if (py1 > (s32)p->h) py1 = (s32)p->h;
        /* session 142: only the cells the rectangle can cover (a cell's start at or after px0 / py0, its end
         * rising with it), not the whole grid for every rectangle (Dive to the Heart: 133M of the GS worker's
         * 1,978M host instructions over 60 frames, now 6M) */
        /* session 147d: the columns once, the same for every row (a full-screen rectangle was ~60K instructions) */
        /* 2026-10-31: a cell keeps which of its 8 columns are covered (a bit each, the ones past the target's
         * edge set), so strips that do not meet on the cell grid still add up: the wide view scales the game's
         * 32-pixel strips to 42.3 target pixels (the Dive's depth clear, vita-build.md "The GPU's work in the
         * Dive").  Rows still count whole cells only. */
        if (px1 > CELLS_W * CELL) px1 = CELLS_W * CELL;
        if (px0 >= px1) continue;
        cx0 = px0 / CELL;
        for (cx = cx0; cx * CELL < px1; cx++) {
            s32 a = px0 > cx * CELL ? px0 - cx * CELL : 0, b = px1 < cx * CELL + CELL ? px1 - cx * CELL : CELL;
            u32 m = (0xFFu << a) & (0xFFu >> (CELL - b));
            if (cx * CELL + CELL > (s32)p->w) m |= 0xFFu << ((s32)p->w - cx * CELL);
            cmask[cx] = (u8)m;
        }
        for (cy = py0 > 0 ? (py0 + CELL - 1) / CELL : 0; cy * CELL < (s32)p->h && cy < CELLS_W; cy++) {
            s32 ey = cy * CELL + CELL < (s32)p->h ? cy * CELL + CELL : (s32)p->h, i2;
            if (py1 < ey) break;
            for (i2 = cx0; i2 < cx; i2++) cell[cy][i2] |= cmask[i2];
        }
    }
    return 1;
}

static int all_cells(const KH1CmdPass *p) {
    s32 cx, cy;
    if (!p->w || !p->h || p->w > CELL * CELLS_W || p->h > CELL * CELLS_W) return 0;
    for (cy = 0; cy * CELL < (s32)p->h; cy++)
        for (cx = 0; cx * CELL < (s32)p->w; cx++)
            if (cell[cy][cx] != 0xFF) return 0;
    return 1;
}

/* the pass's cleared / zcleared, from its commands as they end (widened scissors included) */
static void clears(const KH1CmdRec *r, KH1CmdPass *p) {
    u32 j, end = p->cmd0 + p->ncmd;
    if (end > r->ncmd) end = r->ncmd;
    memset(cell, 0, sizeof cell);
    for (j = p->cmd0; j < end && !p->cleared; j++) {
        const KH1Cmd *c = &r->cmd[j];
        const KH1PipeKey *k = &c->d->pipe[0];
        if (c->kind != KH1_CMD_DRAW) continue;
        if (reads_dst(c->d, p->psm) || (c->samples && c->samples - 1 == p->tgt)) break;
        if (c->d->n == 1 && !k->shader.discard && k->ztest == KH1_ZTST_ALWAYS && !c->nmat && cover_cmd(r, p, c)) p->cleared = all_cells(p);
    }
    if (p->depth == KH1_DS_NONE) return;
    memset(cell, 0, sizeof cell);
    for (j = p->cmd0; j < end && !p->zcleared; j++) {
        const KH1Cmd *c = &r->cmd[j];
        const KH1PipeKey *k = &c->d->pipe[0];
        if (c->kind != KH1_CMD_DRAW) continue;
        if (k->ztest != KH1_ZTST_ALWAYS) break;
        if (k->zwrite && c->d->n == 1 && !k->shader.discard && !c->d->atest.date && !c->nmat && cover_cmd(r, p, c)) p->zcleared = all_cells(p);
    }
}

/* 2026-11-07: a native draw's vertex size by its kind (KH1Cmd.skin): KH1GpuVert, KH1GpuVertSk, KH1GpuVertSk4 */
static u32 sk_stride(u32 skin) {
    return skin == 6   ? (u32)sizeof(KH1GpuVertPpp) /* (2026-11-17: b3870gpu's PPP quads) */
           : skin == 5 ? (u32)sizeof(KH1GpuVertSk5) /* (2026-11-12: natvb13's five-bone entries) */
           : skin == 4 ? (u32)sizeof(KH1GpuVert) /* (0.0.45: natvb3's map entries) */
           : skin == 3 ? (u32)sizeof(KH1GpuVertLit) /* (0.0.42: natvb12's lit entries) */
           : skin == 2 ? (u32)sizeof(KH1GpuVertSk4)
           : skin      ? (u32)sizeof(KH1GpuVertSk)
                       : (u32)sizeof(KH1GpuVert);
}
/* #274: where the wide view's s (sk) is in a cached run's vertex of form skin, 0 for none.  12 in KH1GpuVert (forms 0
 * and 4) and KH1GpuVertLit (3), 16 in the skinned forms (1, 2, 5: x, y, z, w first).  Form 6 (KH1GpuVertPpp) has its
 * quad's corners first (offset 16 is q1.y) and its s is the ST word before the command's scroll, which is a uniform row
 * (u_m[12]); the shader's s is (S + scroll) / 4096, so scaling S alone would be wrong too: a PPP vertex is copied as
 * it is */
static u32 sk_soff(u32 skin) {
    return skin == 6 ? 0u : skin == 0 || skin == 3 || skin == 4 ? 12u : 16u;
}
/* 2026-11-12 (docs/native-plan.md "Stage 1 again: fewer, bigger draws"; config xjoin=, host KH1_HOST_XJOIN): a GS path
 * primitive whose batch opened only because transfers came between (an upload or copy in GS memory only, a CLUT load, a
 * texture decode: batch.h's break) goes on in the open draw command when it would make the same command: the same batch
 * key, texture entry, palette slot and u stretch, no target sampled, the open command still the last to take vertices
 * (the ring's head right after them), no column group held, the pass not split.  The commands between then come after
 * the draw on the GPU: none of them writes a target or reads one (a CLUT read back), and none fills the texture entry or
 * palette slot the draw reads (the caches never refill what a draw of the frame uses).  The same triangles with the same
 * state in the same order, so the same picture.  xjoin=0: a command each time, as before.  Counted: primitives joined
 * so, and for how many the rule was asked and said no */
int kh1_cmd_xjoin = 1;
u32 kh1_cmd_xjoin_hits, kh1_cmd_xjoin_no;
static int xj_native; /* native() is adding its run (never joined this way) */
static int xjoin_ok(KH1CmdRec *r, const KH1BatchKey *k, const KH1DrawState *d) {
    const KH1Cmd *c;
    u32 i;
    u8 wtex;
    f32 sk;
    if (!kh1_cmd_xjoin || xj_native || r->cur < 0 || r->dropped || r->split || r->held >= 0 || r->in_xi || r->in_xj ||
        (u32)r->cur + 1 >= r->ncmd)
        return 0;
    c = &r->cmd[r->cur];
    if (c->kind != KH1_CMD_DRAW || c->lost || c->nmat || c->xv || c->xi32 || c->samples || !c->nv || !c->hasv ||
        c->pass + 1 != r->npass || k->setup || memcmp(k, c->k, sizeof *k))
        goto no;
    if (d->pipe[0].shader.tex ? c->tslot != r->tslot || (d->pipe[0].shader.tex >= KH1_TEXFMT_P8 && c->pslot != r->pslot)
                              : c->tslot != -1) /* (a palette only matters to an indexed texture: gxmrec.c) */
        goto no;
    if (r->vring.head != (c->v0 + c->nv) * (u32)sizeof(KH1GpuVert)) goto no;
    if (sampled(r, d, &wtex)) goto no;
    sk = r->ustr > 0 && d->pipe[0].shader.tex ? 8192.0f / (f32)r->ustr : 0.0f;
    if (sk != c->sk) goto no;
    for (i = (u32)r->cur + 1; i < r->ncmd; i++) {
        const KH1Cmd *x = &r->cmd[i];
        switch (x->kind) {
        case KH1_CMD_TEXTURE:
            if (c->tslot >= 0 && x->x.slot == c->tslot) goto no;
            break;
        case KH1_CMD_CLUT:
            if (x->x.src || (x->x.fill && c->pslot >= 0 && x->x.slot == c->pslot)) goto no;
            break;
        case KH1_CMD_UPLOAD:
        case KH1_CMD_COPY:
            if (x->x.src || x->x.dst) goto no;
            break;
        default:
            goto no;
        }
    }
    return 1;
no:
    kh1_cmd_xjoin_no++;
    return 0;
}

/* #534 (config tgtedge=; docs/ending-load.md "The fade's shifted columns").  A vertex lies half a pixel right of the GS's
 * place (primasm.h), so a sprite that copies a target a pixel a pixel with whole texels at whole pixels (x 1792 .. 2304,
 * u 0 .. 512: the script's fade, D_002B6490) is sampled exactly on the edge between two texels.  The GS takes the texel
 * that starts there; the GPU's rounding took the one before it in 105 of the 654 columns compared.  1, the default: such
 * a sprite's s is moved half a GS texel on, to the middle of the texel the GS takes.  0: as before.
 * Only a sprite with UV of a sampled target (KH1Cmd.samples), with the nearest filter and no region on u, that is 1:1 in
 * x (u - x the same at both ends) and on the edge, both within 1/32 pixel: a sprite off the edge (u 0.5 .. 512.5, or x
 * 1791.5), a scaled one, a filtered one and every other texture keep their s.  kh1_cmd_tgtedge_n counts those moved */
#define TGTEDGE_TOL (1.0f / 32.0f)
int kh1_cmd_tgtedge = 1;
volatile u32 kh1_cmd_tgtedge_n;
static int edge_draw(const KH1Cmd *c, const KH1DrawState *d) {
    return c->samples && kh1_cmd_tgtedge && d->pipe[0].shader.fst && !d->sampler.linear &&
           d->sampler.u.shader == KH1_SHADER_NONE;
}
/* what to add to the s of a sprite's six vertices (before sk; + sof is the margin prim() adds): half a texel over 2^TW, or 0 */
static f32 edge_shift(const KH1Cmd *c, const KH1DrawState *d, const KH1RenderPass *rp, const KH1GpuVert *v) {
    u32 lw = d->tex0_lo >> 26 & 15, i;
    f32 tw = (f32)(1u << (lw > 10 ? 10 : lw)), o0, o1, e;
    if (rp->scale <= 0.0f || v[1].x == v[0].x) return 0.0f;
    for (i = 2; i < 6; i++) /* (primasm.c's sprite: two ends in x, each with one s) */
        if (!(v[i].x == v[0].x && v[i].s == v[0].s) && !(v[i].x == v[1].x && v[i].s == v[1].s)) return 0.0f;
    o0 = (v[0].s + c->sof) * tw - v[0].x / rp->scale; /* (GS texels, GS pixels from the target's left edge) */
    o1 = (v[1].s + c->sof) * tw - v[1].x / rp->scale;
    e = o1 - o0;
    if (e > TGTEDGE_TOL || e < -TGTEDGE_TOL) return 0.0f;
    e = o0 + 0.5f; /* where the texel starts that a pixel's middle falls in: whole on the edge */
    e -= (f32)(s32)e;
    if (e < 0.0f) e += 1.0f;
    if (e > TGTEDGE_TOL && e < 1.0f - TGTEDGE_TOL) return 0.0f;
    kh1_cmd_tgtedge_n++;
    return 0.5f / tw;
}

static void prim(KH1CmdRec *r, const KH1BatchKey *k, u32 src) {
    const KH1DrawState *d = r->in_d;
    const KH1RenderPass *rp = r->in_p;
    const KH1GpuVert *v = r->in_v;
    u32 n = r->in_n, stride;
    KH1Cmd *c;
    KH1CmdPass *p;
    u8 *at;
    if (src != KH1_BEV_NEW) {
        const KH1CmdGrpPrim *g = &r->grp[src];
        d = &g->d;
        rp = &g->p;
        v = v ? g->v : 0;
        n = g->n;
    }
    if (r->open_pending) {
        r->open_pending = 0;
        if (src == KH1_BEV_NEW && xjoin_ok(r, k, d)) kh1_cmd_xjoin_hits++;
        else new_cmd(r, k, d, rp);
    }
    if (r->cur < 0 || r->dropped) return;
    c = &r->cmd[r->cur];
    p = &r->pass[c->pass];
    if (d->pipe[0].ztest != KH1_ZTST_ALWAYS) {
        p->ztest = 1;
        p->zseen = 1;
    }
    if (d->pipe[0].zwrite) {
        p->zwrite = 1;
        p->zseen = 1;
    }
    if (c->samples && c->samples - 1 == p->tgt) p->feedback = 1;
    /* 2026-11-02: a cached native draw (kh1_cmd_native_vb, a command of its own) reads natvb's memory, unless the wide
     * view's s must be scaled (sk): then its triangles are copied into the ring as an uncached run's */
    if (src == KH1_BEV_NEW && r->in_xj && !c->prims) { /* 2026-11-09 (natbjoin): a chain's joined indices, as vb_join's */
        const u32 vs = sk_stride(r->in_skin);
        if (c->sk == 0.0f && r->in_xoff) { /* 0.0.68 (natbjk): the chain's indices kept in natjc's memory */
            c->xv = v;
            c->xi = 0;
            c->xi32 = 2;
            c->xkeep = KH1_KEEP_BJK;
            c->xoff = r->in_xoff - 1;
            c->hasv = 1;
            c->nv = n;
            c->prims = 1;
            return;
        }
        if (c->sk == 0.0f) {
            u32 *o = (u32 *)kh1_ring_alloc(&r->vring, n * 4u, (u32)sizeof(KH1GpuVert));
            c->xv = v;
            c->xi = 0;
            if (!o) {
                c->lost = 1;
            } else {
                memcpy(o, r->in_xj, n * 4u);
                c->v0 = (u32)((u8 *)o - (r->vring.base + r->vring.cur * r->vring.slot)) / (u32)sizeof(KH1GpuVert);
                c->xi32 = 1;
            }
            c->hasv = 1;
            c->nv = n;
            c->prims = 1;
            return;
        }
        at = (u8 *)kh1_ring_alloc(&r->vring, n * vs, (u32)sizeof(KH1GpuVert));
        if (!at) {
            c->lost = 1;
        } else {
            u32 i;
            f32 kk = c->sk;
            const u32 so = sk_soff(r->in_skin);
            for (i = 0; i < n; i++) {
                u8 *o = at + i * vs;
                memcpy(o, (const u8 *)v + r->in_xj[i] * vs, vs);
                if (so) *(f32 *)(void *)(o + so) = (*(f32 *)(void *)(o + so) + c->sof) * kk;
            }
            c->hasv = 1;
            c->v0 = (u32)(at - (r->vring.base + r->vring.cur * r->vring.slot)) / (u32)sizeof(KH1GpuVert);
        }
        c->nv = n;
        c->prims = 1;
        return;
    }
    if (src == KH1_BEV_NEW && r->in_xi && !c->prims) {
        const u32 vs = sk_stride(r->in_skin); /* (2026-11-07: a GPU-skinned entry's vertices are bigger) */
        if (c->sk == 0.0f) {
            c->xv = v;
            c->xi = r->in_xi;
            c->xspan = KH1_CMD_VB_ENTRY_V; /* (#214, natvbreb: one entry's indices) */
            c->hasv = 1;
            c->nv = n;
            c->prims = 1;
            jb_open(r, c, r->in_home, r->in_skin); /* (0.0.63, natjcb) */
            return;
        }
        at = (u8 *)kh1_ring_alloc(&r->vring, n * vs, (u32)sizeof(KH1GpuVert));
        if (!at) {
            c->lost = 1;
        } else {
            u32 i;
            f32 kk = c->sk;
            const u32 so = sk_soff(r->in_skin); /* (#274: none in a PPP vertex) */
            for (i = 0; i < n; i++) {
                u8 *o = at + i * vs;
                memcpy(o, (const u8 *)v + r->in_xi[i] * vs, vs);
                if (so) *(f32 *)(void *)(o + so) = (*(f32 *)(void *)(o + so) + c->sof) * kk;
            }
            c->hasv = 1;
            c->v0 = (u32)(at - (r->vring.base + r->vring.cur * r->vring.slot)) / (u32)sizeof(KH1GpuVert);
        }
        c->nv = n;
        c->prims = 1;
        return;
    }
    /* 2026-11-01: a skinned native draw's vertices are bigger (KH1GpuVertSk), still from a 32-byte boundary */
    stride = src == KH1_BEV_NEW ? sk_stride(r->in_skin) : (u32)sizeof(KH1GpuVert);
    at = (u8 *)kh1_ring_alloc(&r->vring, n * stride, (u32)sizeof(KH1GpuVert));
    if (!at) {
        c->lost = 1;
    } else {
        if (v) memcpy(at, v, n * stride);
        if (v && n == 6 && !xj_native && edge_draw(c, d) && stride == (u32)sizeof(KH1GpuVert)) {
            f32 e = edge_shift(c, d, rp, v);
            u32 i;
            if (e != 0.0f)
                for (i = 0; i < 6; i++) ((KH1GpuVert *)at)[i].s += e;
        }
        if (v && c->sk != 0.0f && stride == (u32)sizeof(KH1GpuVert)) { /* wide screen: s (over TW's 2^n texels) over the target's whole width, the same texels: a
                             * full-screen pass's u, stretched to the view, runs past 512 (the frame copy's 0 .. 678) */
            u32 i;
            f32 kk = c->sk;
            for (i = 0; i < n; i++) ((KH1GpuVert *)at)[i].s = (((KH1GpuVert *)at)[i].s + c->sof) * kk;
        }
        if (!c->prims) c->hasv = v != 0;
        else if (!v) c->hasv = 0;
        if (!c->nv) c->v0 = (u32)(at - (r->vring.base + r->vring.cur * r->vring.slot)) / (u32)sizeof(KH1GpuVert);
    }
    c->nv += n;
    c->prims++;
}

/* 2026-11-14 (keymemo; docs/native-plan.md "The GPU thread's recording in Traverse Town"; config.txt keymemo=, host
 * KH1_HOST_KEYMEMO).  Every primitive op, native draw and join test built the batch key of its draw state and pass again
 * (kh1_batch_key: a 212-byte key cleared and filled; a native draw two or three times: the join test, the batcher, and
 * first a 220-byte copy of the state for the textured draws' lin bit), though the recorder's caller draws everything
 * between two state ops in one state.  The caller now names that state (kh1_cmd_state: pipes.c r_state, with the
 * addresses it will pass until the next one), and the key of it, its lin variant and that one's key are made once, when
 * first asked for.  A d / p at any other address is keyed as before, so the tests' callers are unchanged.  0: every key
 * built as before; 2: check mode, every kept key and variant compared with one built fresh (kh1_cmd_keymemo_bad) */
int kh1_cmd_keymemo = 1;
u32 kh1_cmd_keymemo_asked, kh1_cmd_keymemo_made, kh1_cmd_keymemo_bad;
static struct {
    const KH1CmdRec *r;
    const KH1DrawState *d;
    const KH1RenderPass *p;
    int have, have_l, have_kl;
    KH1BatchKey k, kl;
    KH1DrawState nd; /* d with pipe[0 .. 1].shader.lin set (native()'s) */
    int have_a, have_ka; /* (natra-9 atfree: d's lin variant with no discard, and its key) */
    KH1BatchKey ka;
    KH1DrawState ad;
} sm;
void kh1_cmd_state(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p) {
    sm.r = r;
    sm.d = d;
    sm.p = p;
    sm.have = sm.have_l = sm.have_kl = sm.have_a = sm.have_ka = 0;
}
/* d's lin variant (native(): a textured draw's): the kept one for the named state, else built in *tmp */
static const KH1DrawState *lin_of(const KH1CmdRec *r, const KH1DrawState *d, KH1DrawState *tmp) {
    u32 i;
    if (kh1_cmd_keymemo && r == sm.r && d == sm.d) {
        if (!sm.have_l) {
            sm.nd = *d;
            for (i = 0; i < 2; i++) sm.nd.pipe[i].shader.lin = 1;
            sm.have_l = 1;
        } else if (kh1_cmd_keymemo == 2) {
            *tmp = *d;
            for (i = 0; i < 2; i++) tmp->pipe[i].shader.lin = 1;
            if (memcmp(tmp, &sm.nd, sizeof *tmp)) kh1_cmd_keymemo_bad++;
        }
        return &sm.nd;
    }
    *tmp = *d;
    for (i = 0; i < 2; i++) tmp->pipe[i].shader.lin = 1;
    return tmp;
}
/* d / p's batch key: the kept one for the named state or its lin variant, else built in *tmp */
static const KH1BatchKey *key_of(const KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, KH1BatchKey *tmp) {
    KH1BatchKey *k = 0;
    int *have = 0;
    kh1_cmd_keymemo_asked++;
    if (kh1_cmd_keymemo && r == sm.r && p == sm.p) {
        if (d == sm.d) {
            k = &sm.k;
            have = &sm.have;
        } else if (d == &sm.nd && sm.have_l) {
            k = &sm.kl;
            have = &sm.have_kl;
        } else if (d == &sm.ad && sm.have_a) {
            k = &sm.ka;
            have = &sm.have_ka;
        }
    }
    if (!k) {
        kh1_cmd_keymemo_made++;
        kh1_batch_key(d, p, tmp);
        return tmp;
    }
    if (!*have) {
        kh1_cmd_keymemo_made++;
        kh1_batch_key(d, p, k);
        *have = 1;
    } else if (kh1_cmd_keymemo == 2) {
        kh1_batch_key(d, p, tmp);
        if (memcmp(tmp, k, sizeof *k)) kh1_cmd_keymemo_bad++;
    }
    return k;
}

/* 0.0.96 (primbulk=1, the default; config primbulk=, host KH1_HOST_PRIMBULK): the GS path's primitives of one op
 * (pipes.c r_prim / r_strip) joined into the open draw command in bulk once the batcher only joins them
 * (kh1_batch_steady): their vertices in one ring copy, the batch's counts once, no key, signature or event a
 * primitive.  The same commands, vertices and counts as kh1_cmd_prim one at a time (prim() for KH1_BEV_NEW below).
 * primbulk=0: one at a time.  primbulk_prims counts the primitives taken in bulk */
#ifndef KH1_PRIMBULK_DEFAULT /* (tests/port_selftest.sh builds the recorder's tests with 0 and 1 and compares) */
#define KH1_PRIMBULK_DEFAULT 1
#endif
int kh1_cmd_primbulk = KH1_PRIMBULK_DEFAULT;
u32 kh1_cmd_primbulk_prims, kh1_cmd_primbulk_puts;
int kh1_cmd_prims_ok(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p) {
    const KH1Cmd *c;
    if (!kh1_cmd_primbulk || r->open_pending || r->cur < 0 || r->dropped || r->in_xi || r->in_xj || r->in_skin) return 0;
    c = &r->cmd[r->cur];
    if (c->kind != KH1_CMD_DRAW || !c->prims || !c->nv || c->xv || c->nmat || c->lost) return 0;
    if (!d->n) return 0;
    if (edge_draw(c, d)) return 0; /* (#534: a sprite at a time, each looked at) */
    {
        KH1BatchKey kt;
        return kh1_batch_steady_key(&r->b, d, p, key_of(r, d, p, &kt));
    }
}
int kh1_cmd_prims_put(KH1CmdRec *r, const KH1DrawState *d, const KH1GpuVert *v, u32 nper, u32 count) {
    KH1Cmd *c = &r->cmd[r->cur];
    KH1CmdPass *p = &r->pass[c->pass];
    u32 n = nper * count, bytes = n * (u32)sizeof(KH1GpuVert), at = (r->vring.head + 31u) & ~31u, i;
    u8 *o;
    if (!count) return 1;
    if (at > r->vring.slot || bytes > r->vring.slot - at) return 0; /* (one at a time then: the ring's own count) */
    o = (u8 *)kh1_ring_alloc(&r->vring, bytes, (u32)sizeof(KH1GpuVert));
    if (d->pipe[0].ztest != KH1_ZTST_ALWAYS) {
        p->ztest = 1;
        p->zseen = 1;
    }
    if (d->pipe[0].zwrite) {
        p->zwrite = 1;
        p->zseen = 1;
    }
    if (c->samples && c->samples - 1 == p->tgt) p->feedback = 1;
    memcpy(o, v, bytes);
    if (c->sk != 0.0f) {
        f32 kk = c->sk;
        for (i = 0; i < n; i++) ((KH1GpuVert *)(void *)o)[i].s = (((KH1GpuVert *)(void *)o)[i].s + c->sof) * kk;
    }
    c->nv += n;
    c->prims += count;
    kh1_batch_steady_add(&r->b, count, n);
    kh1_cmd_primbulk_prims += count;
    kh1_cmd_primbulk_puts++;
    return 1;
}

/* 2026-11-14 (natrecskip; docs/native-plan.md "The GPU thread's recording in Traverse Town"; config.txt natrecskip=, host
 * KH1_HOST_NATRECSKIP).  The batcher records the first primitives of a column group so a repeat of them can be replayed
 * (KH1_BEV_REC: the draw state, the pass and up to six vertices copied into r->grp).  Every native draw went through
 * that too: 220 + 56 bytes of state and 168 bytes of vertices a draw, the vertices read from where the draw's are,
 * which for a cached run is natvb's GPU memory.  0: recorded as before */
int kh1_cmd_natrecskip = 1;
u32 kh1_cmd_natrecskip_n;
static void on_event(void *ctx, u32 what, const KH1BatchKey *k, u32 arg) {
    KH1CmdRec *r = (KH1CmdRec *)ctx;
    s32 i;
    switch (what) {
    case KH1_BEV_OPEN:
        r->open_pending = 1;
        break;
    case KH1_BEV_PRIM:
        prim(r, k, arg);
        break;
    case KH1_BEV_REC:
        /* 2026-11-14 (natrecskip): a native draw is a batch of its own (native() breaks the batch before and after
         * it), so its column group ends with it and the primitive recorded here is never replayed (r->grp is read only
         * by prim() for a group's repeat): the copy is left out */
        if (xj_native && kh1_cmd_natrecskip) {
            kh1_cmd_natrecskip_n++;
            break;
        }
        if (arg < KH1_BATCH_GROUP) {
            KH1CmdGrpPrim *g = &r->grp[arg];
            g->d = *r->in_d;
            g->p = *r->in_p;
            g->n = r->in_n > 6 ? 6 : r->in_n;
            if (r->in_v) memcpy(g->v, r->in_v, g->n * sizeof *g->v);
        }
        break;
    case KH1_BEV_GROUP:
        r->held = arg && r->cur >= 0 ? r->cur : -1;
        break;
    case KH1_BEV_WIDEN:
        if (r->held >= 0)
            for (i = r->held; i < (s32)r->ncmd; i++)
                if (r->cmd[i].kind == KH1_CMD_DRAW && r->cmd[i].k->sx1 != (s32)arg) {
                    KH1CmdState *s = st_own(r, &r->cmd[i]); /* (cmdptr: a shared record is copied first) */
                    if (s) s->k.sx1 = (s32)arg;
                    else r->dropped++;
                }
        break;
    case KH1_BEV_END:
        r->held = -1;
        break;
    }
    if (r->held >= 0 && r->ncmd - (u32)r->held > r->frame.held_max) r->frame.held_max = r->ncmd - (u32)r->held;
}

void kh1_cmd_init(KH1CmdRec *r, void *vmem, u32 vslot, void *umem, u32 uslot) {
    memset(r, 0, sizeof *r);
    kh1_batch_reset(&r->b);
    r->b.ev = on_event;
    r->b.ev_ctx = r;
    kh1_ring_init(&r->vring, vmem, vslot);
    kh1_ring_init(&r->uring, umem, uslot);
    r->held = -1;
    r->cur = -1;
    r->tslot = r->pslot = -1;
}

/* #526 (config tintgpu=; docs/ending-load.md "The filter on the GPU"): the script's tint filter (screen.c func_001e15a0)
 * drawn by one full-screen draw that reads the 3D target's own pixel (a frame read), in place of the store, the CPU's
 * grey loop and the load.  host/ovr/screentint.c sends the filter's sprite with no texture, As blending and
 * kh1_cmd_tint_fix in ALPHA_1's FIX, which that blend does not read: the mark this looks for once kh1_cmd_tint_on is
 * set.  The marked sprite becomes a rectangle over the whole pass (the wide view's margins too) with a shader key of its
 * own (vitagl.c frag_text), by the target it is sent to:
 *   the 3D target     TINT_TFX: the target's green to all three channels, times the sprite's colour, blended by its alpha;
 *   the Z area        TINT_GREY_TFX: the 3D target's green to all three channels, a pixel a pixel: the grey picture the
 *                     game loads there, for the script's fade drawn later in the picture (capture.c func_00109e20).
 * Counts: the first kind drawn, the second; sprites sent to another target or with no 3D target to read (dropped, and the
 * override goes back to the game's way) */
#define TINT_TFX 5 /* KH1ShaderKey.tfx past KH1_TFX_COPY (shadergen.h) */
#define TINT_GREY_TFX 6
int kh1_cmd_tintgpu = 1;
const u32 kh1_cmd_tint_fix = 0x53;
volatile int kh1_cmd_tint_on;    /* a marked sprite was sent (the game thread's) */
volatile int kh1_cmd_tint_ready; /* the backend has both programs (vitagl.c tint_warm; 0 in a build without it) */
volatile u32 kh1_cmd_tint_n, kh1_cmd_tint_grey_n, kh1_cmd_tint_miss;
/* the draw state of either (grey: the second's), as recorded and as vitagl.c builds its program from */
static int tint_state(KH1DrawState *d, int grey) {
    KH1DrawRegs g;
    KH1PipeKey *k = &d->pipe[0];
    if (!grey) {
        memset(d, 0, sizeof *d);
        d->n = 1;
        d->blend.mask = 0xF;
        d->blend.kind = KH1_BLEND_FETCH;
        k->cls = KH1_PA_TRIANGLES;
        k->mask = 0xF;
        k->ztest = KH1_ZTST_ALWAYS;
        k->shader.tfx = TINT_TFX;
        k->shader.pre_a = 2; /* (0 and 1: no pre-scale) */
        k->shader.pre_d = 3;
        k->shader.fetch = 1;
        return 1;
    }
    memset(&g, 0, sizeof g);
    g.prim = 6 | 1u << 4 | 1u << 8;                 /* a sprite, TME, FST */
    g.frame_lo = 0x70 | 8u << 16 | 1u << 24;        /* the Z area, CT24 */
    g.zbuf_hi = 1;                                  /* ZMSK */
    g.test_lo = 1u << 16 | 1u << 17;                /* ZTE, ZTST ALWAYS */
    g.tex0_lo = 0x1A00 | 8u << 14 | 9u << 26 | 1u << 30; /* the 3D target, CT32, 512 x 512 */
    g.tex0_hi = 9u >> 2 | 1u << 2 | 1u << 3;        /* TCC, DECAL */
    g.clamp_lo = 1 | 1 << 2;
    kh1_drawstate_of(&g, d);
    k->shader.tfx = TINT_GREY_TFX;
    k->zwrite = 0;
    return d->n == 1 && !d->setup && !k->blend && k->shader.tex == KH1_TEXFMT_RGBA8 && k->shader.fst && !k->shader.su &&
           !k->shader.sv && !k->shader.fetch && !k->shader.discard;
}
int kh1_cmd_tint_key(int grey, KH1PipeKey *k) {
    KH1DrawState d;
    int ok = tint_state(&d, grey);
    *k = d.pipe[0];
    return ok;
}
static int tint_marked(const KH1DrawState *d, u32 n) {
    return d->blend.fix == kh1_cmd_tint_fix && d->blend.enable && d->blend.abcd == 0x44 && !d->pipe[0].shader.tex && n == 6;
}
static void tint_prim(KH1CmdRec *r, const KH1RenderPass *p, const KH1GpuVert *v) {
    static KH1DrawState d;
    KH1GpuVert q[6];
    KH1BatchKey k;
    u32 i, src = 0;
    f32 s1 = 0.0f;
    u8 wide;
    int grey = p->id == KH1_RT_ZCOLOR;
    if (p->fbw != 8 || (!grey && p->id != KH1_RT_MAIN) || !tint_state(&d, grey) || (grey && !(src = sampled(r, &d, &wide)))) {
        kh1_cmd_tint_miss++;
        return;
    }
    if (grey) {
        kh1_cmd_tint_grey_n++;
        s1 = wide ? r->tsw[src - 1] / 512.0f : 1.0f; /* the whole view (new_cmd's sk: over the target's width) */
    } else {
        kh1_cmd_tint_n++;
        if (!v[0].rgba[3]) return; /* (the filter's alpha test, GREATER 0) */
    }
    for (i = 0; i < 6; i++) { /* (0,0) (w,0) (w,h), (0,0) (w,h) (0,h) */
        int x = i == 1 || i == 2 || i == 4, y = i == 2 || i == 4 || i == 5;
        q[i] = v[0];
        q[i].x = x ? (f32)p->w : 0.0f;
        q[i].y = y ? (f32)p->h : 0.0f;
        q[i].s = x ? s1 : 0.0f;
        q[i].t = y ? 384.0f / 512.0f : 0.0f;
        q[i].q = 1.0f;
    }
    kh1_batch_key(&d, p, &k);
    r->in_d = &d;
    r->in_p = p;
    r->in_v = q;
    r->in_n = 6;
    kh1_batch_prim_key(&r->b, &d, p, &k, 6, 0);
}

void kh1_cmd_prim(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const KH1GpuVert *v, u32 n, u32 sig) {
    KH1BatchKey kt;
    if (kh1_cmd_tint_on && tint_marked(d, n)) { tint_prim(r, p, v); return; }
    r->in_d = d;
    r->in_p = p;
    r->in_v = v;
    r->in_n = n;
    if (!d->n) return; /* (kh1_batch_prim_sig's first test) */
    kh1_batch_prim_key(&r->b, d, p, key_of(r, d, p, &kt), n, sig);
}

void kh1_cmd_prim_key(KH1CmdRec *r,const KH1DrawState *d,const KH1RenderPass *p,
                      const KH1GpuVert *v,u32 n,u32 sig,const KH1BatchKey *prepared) {
    if(kh1_cmd_tint_on&&tint_marked(d,n)){tint_prim(r,p,v);return;}
    r->in_d=d;r->in_p=p;r->in_v=v;r->in_n=n;
    kh1_batch_prim_key_sig(&r->b,d,p,prepared,n,sig);
}

static int native(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const KH1GpuVert *v, u32 n, const f32 *mats,
                   u32 nmat, u32 cull, u32 skin);

/* 2026-11-01 (docs/native-plan.md stage 1, "Batching"): a native run joins the draw command before it when that is the
 * last command of the list and a native draw with the same batch key (pipelines, uniforms, sampler, texture, target,
 * scissor), texture entry and palette slot, cull mode and vertex kind, with room for both runs' matrices in u_m
 * (KH1_NAT_MATS), and both rings' heads still right after its vertices and matrices.  Then the run's vertices and
 * matrices are appended to the command's, its vertices' matrix indices moved past the command's earlier matrices: the
 * same triangles in the same order, in one GPU draw instead of one a run.  Nothing else can have come between them (a
 * transfer, a CLUT load or a texture upload is a command of its own; a texture bind without one changes r->tslot).
 * kh1_cmd_natjoin 0 (config.txt natjoin=0, host KH1_HOST_NATJOIN=0) gives each run its own command as before */
int kh1_cmd_natjoin = 1;
u32 kh1_cmd_nat_joins; /* runs joined so far */
u32 kh1_cmd_nat_nojoin[4]; /* runs not joined: another command (or none) before; another cull mode or vertex kind; another
                            * state, texture or palette; no room (32 matrices, the rings) */
static int nat_join(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const KH1GpuVert *v, u32 n, const f32 *mats,
                    u32 nmat, u32 cull, u32 skin) {
    KH1Cmd *c;
    KH1BatchKey k;
    u32 stride = sk_stride(skin), vend, mend, i, off;
    u8 *at, *u;
    if (r->cur < 0 || r->dropped || (u32)r->cur + 1 != r->ncmd || r->split || r->held >= 0) {
        kh1_cmd_nat_nojoin[0]++;
        return 0;
    }
    c = &r->cmd[r->cur];
    if (c->kind != KH1_CMD_DRAW || !c->nmat || c->lost || !c->hasv || c->xv || c->pass + 1 != r->npass) {
        kh1_cmd_nat_nojoin[0]++;
        return 0;
    }
    if (c->skin != skin || c->cull != (cull & ~KH1_NAT_LIN)) {
        kh1_cmd_nat_nojoin[1]++;
        return 0;
    }
    if (c->nmat + nmat > kh1_nat_mats) {
        kh1_cmd_nat_nojoin[3]++;
        return 0;
    }
    if (d->pipe[0].shader.tex && (c->tslot != r->tslot || c->pslot != r->pslot)) {
        kh1_cmd_nat_nojoin[2]++;
        return 0;
    }
    vend = c->v0 * (u32)sizeof(KH1GpuVert) + c->nv * stride;
    mend = c->moff + (c->nmat - c->mlo) * 64u; /* (moff holds u_m[mlo ..]) */
    if (r->vring.head != vend || r->uring.head != mend || n * stride > r->vring.slot - vend ||
        nmat * 64u > r->uring.slot - mend) {
        kh1_cmd_nat_nojoin[3]++;
        return 0;
    }
    if (memcmp(key_of(r, d, p, &k), c->k, sizeof k)) {
        kh1_cmd_nat_nojoin[2]++;
        return 0;
    }
    at = (u8 *)kh1_ring_alloc(&r->vring, n * stride, 1);
    u = (u8 *)kh1_ring_alloc(&r->uring, nmat * 64u, 1);
    memcpy(at, v, n * stride);
    memcpy(u, mats, nmat * 64u);
    off = c->nmat;
    if (skin) {
        KH1GpuVertSk *o = (KH1GpuVertSk *)(void *)at;
        for (i = 0; i < n; i++) {
            o[i].mi = (u8)(o[i].mi + off);
            o[i].mi2 = (u8)(o[i].mi2 + off);
        }
    } else {
        KH1GpuVert *o = (KH1GpuVert *)(void *)at;
        for (i = 0; i < n; i++) o[i].pad[0] = (u8)(o[i].pad[0] + off);
        if (c->sk != 0.0f) { /* prim()'s wide-screen s, as the command's first run had it */
            f32 kk = c->sk;
            for (i = 0; i < n; i++) o[i].s = (o[i].s + c->sof) * kk;
        }
    }
    c->nv += n;
    c->prims++;
    c->nmat = (u8)(c->nmat + nmat);
    kh1_cmd_nat_joins++;
    return 1;
}
void kh1_cmd_native(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const KH1GpuVert *v, u32 n, const f32 *mats,
                    u32 nmat, u32 cull) {
    native(r, d, p, v, n, mats, nmat, cull, 0);
}
void kh1_cmd_native_skin(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const KH1GpuVertSk *v, u32 n,
                         const f32 *mats, u32 nmat, u32 cull) {
    native(r, d, p, (const KH1GpuVert *)(const void *)v, n, mats, nmat, cull, 1);
}
/* 2026-11-02 (docs/native-plan.md "Cached runs joined"): a cached run joins the cached draw before it on the same
 * conditions as nat_join (the list's last command, the same batch key, texture entry, palette slot and cull mode, both
 * rings' heads still right after its matrices and indices) and one more: the run's home (natdraw.h KH1_NAT_VB_HOME, where
 * its vertices' matrix indices start) at or after the draw's last matrix, so its matrices go after the draw's ones (the
 * slots between left unread).  Its vertices stay in natvb's memory; the draw's indices become 32-bit ones in the ring
 * (the first run's converted when the second joins), counted from the draw's first entry (natvbrel=1, 2026-11-08; from
 * natvb's memory's start before), so one GPU draw reads every run's vertices where they are.  kh1_cmd_natvbjoin 0
 * (config natvbjoin=0, host KH1_HOST_NATVBJOIN=0): a draw a cached run */
int kh1_cmd_natvbjoin = 1;
u32 kh1_cmd_natvb_joins;
u32 kh1_cmd_natvb_nojoin[4];
/* #197: kh1_cmd_natvb_nojoin[1] by its first failing test: the cull mode, the vertex form, the texture or palette slot,
 * the batch key; and the same four, joins and nojoin's four kinds for the Gummi's cached runs alone (host/null/pipes.c
 * sets kh1_cmd_in_gum around them).  Declared where they are read (host/vita/main.c, host/null/main.c) */
u32 kh1_cmd_natvb_state[4], kh1_cmd_natvb_gstate[4];
u32 kh1_cmd_natvb_gjoins, kh1_cmd_natvb_gnojoin[4];
int kh1_cmd_in_gum;
/* #197: a refusal of kind k (nojoin's index), the Gummi's counted apart too */
#define VB_NOJOIN(k) (kh1_cmd_natvb_nojoin[k]++, kh1_cmd_in_gum ? (void)kh1_cmd_natvb_gnojoin[k]++ : (void)0)
/* #207: the Gummi's "no room" refusals (nojoin[3]) by cause: the uniform ring's head not right after the draw's
 * matrices, no room for the matrices in its slot, too many indices, an entry before the draw's first one (the run at
 * home 0, at a home past 0: gumhome's copy), too far after it (home 0, past 0), no room in the index ring (or a lost
 * draw, natjcext's copy).  The host prints them at its end (KH1_HOST_NATVBCHECK or KH1_HOST_GUMHOME set) */
u32 kh1_cmd_natvb_groom[8];
#define VB_GROOM(k) (kh1_cmd_in_gum ? (void)kh1_cmd_natvb_groom[k]++ : (void)0)
/* #197: a Gummi run's key refusals by the key's part that differs (each counted): the pipelines (blend, depth, shader),
 * the uniforms, the sampler, TEX0 (the texture or its palette), the rest (target, scissor) */
u32 kh1_cmd_natvb_gkeyw[5];
static void vb_keyw(const KH1BatchKey *a, const KH1BatchKey *b) {
    if (a->n != b->n || a->setup != b->setup || memcmp(a->pipe, b->pipe, sizeof a->pipe) ||
        memcmp(&a->setup_pipe, &b->setup_pipe, sizeof a->setup_pipe))
        kh1_cmd_natvb_gkeyw[0]++;
    if (memcmp(&a->u, &b->u, sizeof a->u)) kh1_cmd_natvb_gkeyw[1]++;
    if (memcmp(&a->sampler, &b->sampler, sizeof a->sampler)) kh1_cmd_natvb_gkeyw[2]++;
    if (a->tex0_lo != b->tex0_lo || a->tex0_hi != b->tex0_hi) kh1_cmd_natvb_gkeyw[3]++;
    if (a->rt != b->rt || a->psm != b->psm || a->depth != b->depth || a->fbp != b->fbp || a->fbw != b->fbw ||
        a->sx0 != b->sx0 || a->sy0 != b->sy0 || a->sx1 != b->sx1 || a->sy1 != b->sy1)
        kh1_cmd_natvb_gkeyw[4]++;
}
static void vb_state(u32 why) {
    kh1_cmd_natvb_state[why]++;
    if (kh1_cmd_in_gum) kh1_cmd_natvb_gstate[why]++;
    VB_NOJOIN(1);
}
u32 kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_COUNT];
u32 kh1_cmd_natvb_clut[KH1_NATVB_CLUT_COUNT];
u32 kh1_cmd_natvb_keep[KH1_NATVB_KEEP_COUNT];
int kh1_cmd_natjcext = 1;
u32 kh1_cmd_natjcext_lists, kh1_cmd_natjcext_bytes, kh1_cmd_natjcext_joins, kh1_cmd_natjcext_noroom;
/* 0.0.97 (natvboverlap=1): a cached run whose matrix home overlaps the
 * preceding joined draw may still join when every overlapping matrix is
 * byte-identical. One uniform array then represents both runs exactly. */
int kh1_cmd_natvboverlap = 1;
u32 kh1_cmd_natvboverlap_hits, kh1_cmd_natvboverlap_diff;
#define VB_JOIN_MAX_I (1u << 20) /* indices a joined draw holds at most */
/* 2026-11-08: a joined run's entry at most this many vertices (of its size) after the draw's first entry: with an
 * entry's at most 1024 (natdraw.c VB_MAX_V), every index of a joined draw is below 65536 */
#define VB_JOIN_SPAN (65536u - 1024u)
int kh1_cmd_natvbrel = 1; /* config natvbrel, host KH1_HOST_NATVBREL (vb_join) */
u32 kh1_cmd_natvb_far; /* runs not joined for that, or for an entry before the draw's (also in nojoin[3]) */
/* 2026-11-20 (#214, cmdbuf.h; docs/native-map-renderer.md "Joined draws whose base moves back"): a run whose entry is
 * before the draw's first one joins when the draw's indices so far, raised by the distance, stay within VB_JOIN_SPAN +
 * an entry: the draw's base (xv) moves back to the run's entry.  The 100 Acre Wood's mini game (0.8.226, the owner's
 * run): ~8,300 runs a 2 s window refused as far, against ~9,100 joined.  Every entry's vertices start at a multiple of
 * their size in natvb's memory (natdraw.c), so the distance is whole vertices.  Off here (the host's default, the host
 * tests' expectations); host/vita/main.c turns it on */
int kh1_cmd_natvbreb;
u32 kh1_cmd_natvb_reb, kh1_cmd_natvb_reb_idx, kh1_cmd_natvb_far_before, kh1_cmd_natvb_far_after;
u32 kh1_cmd_natvb_far_why[4];
/* #233 (natvbreb's cost): a move-back raises every index the draw has so far, so a draw that moves back again and again
 * costs more each time.  natvbrebmax=N (config; host KH1_HOST_NATVBREBMAX; 0 no cap) refuses a move-back that would raise
 * more than N indices (counted "too far": the run is a draw of its own).  The raises by size: up to 256, 1,024, 4,096,
 * 16,384 indices, more; the largest; the refusals for the cap */
u32 kh1_cmd_natvbrebmax = 16384;
u32 kh1_cmd_natvb_reb_hist[5], kh1_cmd_natvb_reb_top, kh1_cmd_natvb_reb_cap;
/* 2026-12-03 (natra, docs/native-renderer-a.md "The map's joins on the GPU thread"; config natvbjcap=, host
 * KH1_HOST_NATVBJCAP; 512 the default, 0 no cap): a join whose one-time cost is the draw so far is refused when that
 * draw already holds more than N indices: a natjc kept list materialized (copied out of natjc's memory into the ring,
 * its bound read back from the copy) or a move-back (natvbreb: every index so far raised in the ring).  0.0.246 at the
 * island's horizon: 2,438 kept lists materialized a window (3,834 KiB copied) and 1.4 M indices raised to save ~170
 * draws, the joins 392 ms of the GPU thread.  A refused run is a draw of its own, as any run that does not join: the
 * same triangles in the same order with the same state.  Counted: [0] materializations refused, [1] move-backs refused */
u32 kh1_cmd_natvbjcap = 512;
u32 kh1_cmd_natvbjcap_n[2];
#ifndef KH1_VITA
char *getenv(const char *);
int atexit(void (*)(void));
int printf(const char *, ...);
int atoi(const char *);
static void vb_reb_report(void) {
    printf("kh1-host: natvbreb=%d: %u cached runs joined with the draw's base moved back (%u indices raised); far "
           "refusals: %u an entry before the draw's (off %u, a kept list's draw %u, bound not known %u, too far %u), %u "
           "too far after it\n",
           kh1_cmd_natvbreb, kh1_cmd_natvb_reb, kh1_cmd_natvb_reb_idx, kh1_cmd_natvb_far_before, kh1_cmd_natvb_far_why[0],
           kh1_cmd_natvb_far_why[1], kh1_cmd_natvb_far_why[2], kh1_cmd_natvb_far_why[3], kh1_cmd_natvb_far_after);
    printf("kh1-host: natvbrebmax=%u: raises by indices <=256 %u, <=1024 %u, <=4096 %u, <=16384 %u, more %u; the largest "
           "%u; %u move-backs refused for the cap\n", kh1_cmd_natvbrebmax, kh1_cmd_natvb_reb_hist[0],
           kh1_cmd_natvb_reb_hist[1], kh1_cmd_natvb_reb_hist[2], kh1_cmd_natvb_reb_hist[3], kh1_cmd_natvb_reb_hist[4],
           kh1_cmd_natvb_reb_top, kh1_cmd_natvb_reb_cap);
    printf("kh1-host: natvbjcap=%u: joins refused for the draw's size: %u kept lists not materialized, %u move-backs; "
           "natjcext: %u lists materialized (%u KiB), %u runs joined\n", kh1_cmd_natvbjcap, kh1_cmd_natvbjcap_n[0],
           kh1_cmd_natvbjcap_n[1], kh1_cmd_natjcext_lists, kh1_cmd_natjcext_bytes >> 10, kh1_cmd_natjcext_joins);
    printf("kh1-host: natjcspan=%d: %u natjc chunks made, %u of them cut by the span or the size\n", kh1_cmd_natjcspan,
           kh1_cmd_jcspan_n[0], kh1_cmd_jcspan_n[1]);
    printf("kh1-host: natjcown=%d: %u natjc chunks, %u of them drawn the plain way (%u runs)\n", kh1_cmd_natjcown,
           kh1_cmd_jcown_n[0], kh1_cmd_jcown_n[1], kh1_cmd_jcown_n[2]);
    {
        extern int kh1_cmd_atfree;
        extern u32 kh1_cmd_atfree_n[10];
        const u32 *f = kh1_cmd_atfree_n;
        printf("kh1-host: atfree=%d: %u map draws with no discard (%u indices) of %u asked; not: vertex range %u, texture %u, "
               "palette %u, colour scale %u, the test can fail %u; check mode %u compared, %u differing\n", kh1_cmd_atfree,
               f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9]);
        {
            extern u32 kh1_natmap_va_n[3] __attribute__((weak));
            if (kh1_natmap_va_n)
                printf("kh1-host: atfree's vertex alphas (natmap): %u batches noted, %u of them over another offset's slot, "
                       "%u lookups not known\n", kh1_natmap_va_n[0], kh1_natmap_va_n[1], kh1_natmap_va_n[2]);
        }
        {
            extern u32 kh1_cmd_atfree_gs[8];
            const u32 *g = kh1_cmd_atfree_gs;
            printf("kh1-host: atfree's GS path (natra-10): %u draw commands with no discard (%u vertices) of %u asked; not: "
                   "texture %u, the test can fail %u, no record %u; check mode %u texel ranges read again, %u differing\n",
                   g[1], g[2], g[0], g[3], g[4], g[5], g[6], g[7]);
        }
        {
            extern int kh1_cmd_atfsafe;
            extern u32 kh1_cmd_atfsafe_n[6], kh1_pipes_atf_n[4] __attribute__((weak));
            const u32 *s = kh1_cmd_atfsafe_n, *w = kh1_pipes_atf_n;
            printf("kh1-host: atfsafe=%d: %u texel ranges asked, not known: %u no values of the texture's, %u no alphas of the "
                   "palette's; check %u compared, %u differing, %u with the worker a frame ahead", kh1_cmd_atfsafe, s[0],
                   s[1], s[2], s[3], s[4], s[5]);
            if (w) printf("; sent: %u textures (%u texels), %u palettes", w[0], w[1], w[3]);
            printf("\n");
        }
        {
            extern int kh1_cmd_atfobj;
            extern u32 kh1_cmd_atfobj_n[15];
            const u32 *b = kh1_cmd_atfobj_n;
            extern int kh1_cmd_atfstat;
            u32 k;
            printf("kh1-host: atfobj=%d: %u lit object draws with no discard (%u indices) of %u that cannot fail (no record "
                   "%u), program and pipeline changes %u, with every discard %u; runs: %u cannot fail of %u asked; not: "
                   "vertex alpha unknown %u, texture %u, palette %u, the test can fail %u, the worker a frame ahead %u; "
                   "check mode %u compared, %u differing\n", kh1_cmd_atfobj, b[2], b[11], b[10], b[12], b[14], b[13], b[1],
                   b[0], b[3], b[4], b[5], b[6], b[7], b[8], b[9]);
            if (kh1_cmd_atfstat) {
                extern double kh1_cmd_atfstat_o[2];
                printf("kh1-host: atfstat lit draws: screens: cannot fail %.1f, with no discard %.1f\n", kh1_cmd_atfstat_o[0],
                       kh1_cmd_atfstat_o[1]);
            }
            for (k = 0; kh1_cmd_atfstat && k < 6; k++) { /* #470 */
                extern double kh1_cmd_atfstat_a[7][4];
                extern u32 kh1_cmd_atfstat_n[7][9];
                const u32 *a = kh1_cmd_atfstat_n[k];
                const double *w = kh1_cmd_atfstat_a[k];
                printf("kh1-host: atfstat skin %u: %u runs, %u with the discard: %u cannot fail (%u of them blended or no depth "
                       "write); not: vertex alpha unknown %u, texture %u, palette %u, the vertices' alpha %u, the texels' %u; "
                       "screens: all %.1f, discard %.1f, cannot fail %.1f, of it opaque %.1f\n", k, a[0], a[1], a[2], a[8],
                       a[3], a[4], a[5], a[6], a[7], w[0], w[1], w[2], w[3]);
            }
        }
        {
            extern int kh1_cmd_atorder;
            extern u32 kh1_cmd_atorder_n[7];
            const u32 *o = kh1_cmd_atorder_n;
            printf("kh1-host: atorder=%d (natra-11): %u stretches of map draws with no-discard draws moved up, %u moved "
                   "(%u map draws in them, %u with no discard); %u stretches with both kinds and none moved, %u map draws "
                   "ending a stretch, %u held back by a transfer into their slot\n",
                   kh1_cmd_atorder, o[0], o[1], o[2], o[3], o[4], o[5], o[6]);
        }
    }
    {
        extern u32 kh1_natmap_bm_n[4] __attribute__((weak));
        if (kh1_natmap_bm_n)
            printf("kh1-host: natmapbm: %u cells from their kept plane tests, %u outcomes kept; check mode: %u compared, %u "
                   "differ\n", kh1_natmap_bm_n[0], kh1_natmap_bm_n[1], kh1_natmap_bm_n[2], kh1_natmap_bm_n[3]);
    }
    printf("kh1-host: natjcrid=%d: %u map runs found by their id, %u ids kept; check mode: %u compared, %u differ\n",
           kh1_cmd_natjcrid, kh1_cmd_jcrid_n[0], kh1_cmd_jcrid_n[1], kh1_cmd_jcrid_n[2], kh1_cmd_jcrid_n[3]);
    {
        extern u32 kh1_natmap_rid_n[3] __attribute__((weak));
        if (kh1_natmap_rid_n)
            printf("kh1-host: natmap's run ids: %u seen before, %u new, %u not given\n", kh1_natmap_rid_n[0],
                   kh1_natmap_rid_n[1], kh1_natmap_rid_n[2]);
    }
}
#endif
#ifndef KH1_VITA
static void vb_groom_report(void) {
    const u32 *g = kh1_cmd_natvb_groom;
    printf("kh1-host: natvbjoin the Gummi's no room by cause: uniform ring's head %u, its slot %u, indices %u; an entry "
           "before the draw's first (home 0 %u, a home past 0 %u), too far after it (home 0 %u, past 0 %u); index ring %u\n",
           g[0], g[1], g[2], g[3], g[4], g[5], g[6], g[7]);
}
#endif
static void vb_reb_env(void) {
    static int done;
    if (done) return;
    done = 1;
#ifndef KH1_VITA
    if (getenv("KH1_HOST_NATVBREB")) {
        kh1_cmd_natvbreb = atoi(getenv("KH1_HOST_NATVBREB"));
        atexit(vb_reb_report);
    }
    if (getenv("KH1_HOST_NATVBREBMAX")) kh1_cmd_natvbrebmax = (u32)atoi(getenv("KH1_HOST_NATVBREBMAX"));
    if (getenv("KH1_HOST_NATVBJCAP")) kh1_cmd_natvbjcap = (u32)atoi(getenv("KH1_HOST_NATVBJCAP"));
    if (getenv("KH1_HOST_NATJCRID")) kh1_cmd_natjcrid = atoi(getenv("KH1_HOST_NATJCRID"));
    if (getenv("KH1_HOST_NATJCOWN")) kh1_cmd_natjcown = atoi(getenv("KH1_HOST_NATJCOWN"));
    if (getenv("KH1_HOST_NATJCSPAN")) kh1_cmd_natjcspan = atoi(getenv("KH1_HOST_NATJCSPAN"));
    if (getenv("KH1_HOST_ATFREE")) { extern int kh1_cmd_atfree; kh1_cmd_atfree = atoi(getenv("KH1_HOST_ATFREE")); } /* natra-9 */
    if (getenv("KH1_HOST_ATFOBJ")) { extern int kh1_cmd_atfobj; kh1_cmd_atfobj = atoi(getenv("KH1_HOST_ATFOBJ")); }
    if (getenv("KH1_HOST_ATFSTAT")) { extern int kh1_cmd_atfstat; kh1_cmd_atfstat = atoi(getenv("KH1_HOST_ATFSTAT")); } /* #470 */
    if (getenv("KH1_HOST_ATFSAFE")) { extern int kh1_cmd_atfsafe; kh1_cmd_atfsafe = atoi(getenv("KH1_HOST_ATFSAFE")); } /* #471 */
    if (getenv("KH1_HOST_ATORDER")) { extern int kh1_cmd_atorder; kh1_cmd_atorder = atoi(getenv("KH1_HOST_ATORDER")); } /* natra-11 */
    if (getenv("KH1_HOST_NATVBCHECK") || getenv("KH1_HOST_GUMHOME")) atexit(vb_groom_report); /* (#207) */
#endif
}
/* the largest of n 32-bit indices (in the ring: CPU memory) */
static u32 vb_index_max(const u32 *o, u32 n) {
    u32 i = 0, m = 0;
#if defined(__ARM_NEON)
    if (n >= 4) {
        uint32x4_t mv = vld1q_u32(o);
        for (i = 4; i + 4 <= n; i += 4) mv = vmaxq_u32(mv, vld1q_u32(o + i));
        {
            uint32x2_t h = vpmax_u32(vget_low_u32(mv), vget_high_u32(mv));
            h = vpmax_u32(h, h);
            m = vget_lane_u32(h, 0);
        }
    }
#endif
    for (; i < n; i++)
        if (o[i] > m) m = o[i];
    return m;
}
/* the draw's n 32-bit indices raised by d (the base moved back d vertices) */
static void vb_index_raise(u32 *o, u32 n, u32 d) {
    u32 i = 0;
    kh1_cmd_natvb_reb_hist[n <= 256 ? 0 : n <= 1024 ? 1 : n <= 4096 ? 2 : n <= 16384 ? 3 : 4]++;
    if (n > kh1_cmd_natvb_reb_top) kh1_cmd_natvb_reb_top = n;
#if defined(__ARM_NEON)
    uint32x4_t dv = vdupq_n_u32(d);
    for (; i + 4 <= n; i += 4) vst1q_u32(o + i, vaddq_u32(vld1q_u32(o + i), dv));
#endif
    for (; i < n; i++) o[i] += d;
}

/* 2026-11-03 (the Vita's fights: the joins ~0.3 s of the GPU thread's 2.2 s window, 2026-11-03 hw timing run): a cached
 * run's 16-bit indices are in natvb's memory, uncached for the CPU on the Vita (gxm.c), and the joins read every one of
 * them (~2 M a fight window) to write the joined draw's 32-bit ones, each a bus read of its own.  kh1_cmd_natvbbulk 1
 * (the default; config natvbbulk=0, host KH1_HOST_NATVBBULK=0 reads them one by one as before) copies them into a
 * cached buffer VB_BULK at a time first (memcpy's multi-word loads: a bus read per line, not per index), the same
 * indices */
int kh1_cmd_natvbbulk = 1;
#define VB_BULK 512
u32 kh1_cmd_natvb_ixm, kh1_cmd_natvb_ixm_bad; /* 0.0.54: index lists from the cached copy; check mode's differing */
/* #505 (natdraw.h kh1_natvb_ixc): lists with a page piece read from the arena (the pool had no room for it); check mode
 * 2: lists compared with the full copy, differing */
u32 kh1_cmd_natvb_ixc_gpu, kh1_cmd_natvb_ixc_chk, kh1_cmd_natvb_ixc_bad;
/* (weak: the tests that link this file without natdraw.c have no arena) */
extern KH1NatVbIxPage *kh1_natvb_ixc_tab __attribute__((weak));
extern u8 *kh1_natvb_ixc_mem __attribute__((weak));

/* 0.0.98: split the broad "after another command" rejection into its
 * structural causes.  Exactly one counter is incremented whenever
 * kh1_cmd_natvb_nojoin[0] is incremented by vb_join. */
static void vb_boundary_before(KH1CmdRec *r) {
    u32 why;
    if (r->cur < 0)
        why = KH1_NATVB_BOUND_NO_CUR;
    else if (r->dropped)
        why = KH1_NATVB_BOUND_DROPPED;
    else if ((u32)r->cur + 1 != r->ncmd) {
        switch (r->cmd[r->ncmd - 1].kind) {
        case KH1_CMD_UPLOAD:  why = KH1_NATVB_BOUND_UPLOAD; break;
        case KH1_CMD_COPY:    why = KH1_NATVB_BOUND_COPY; break;
        case KH1_CMD_CLUT:    why = KH1_NATVB_BOUND_CLUT; break;
        case KH1_CMD_TEXTURE: why = KH1_NATVB_BOUND_TEXTURE; break;
        default:              why = KH1_NATVB_BOUND_OTHER_CMD; break;
        }
    } else if (r->split)
        why = KH1_NATVB_BOUND_SPLIT;
    else
        why = KH1_NATVB_BOUND_HELD; /* the only remaining first-gate condition */
    kh1_cmd_natvb_boundary[why]++;
    VB_NOJOIN(0);
}

/* 0.0.99: a CLUT command can be a GPU no-op (a palette binding already in
 * the cache), a CPU-backed fill, or a target readback.  Probe the no-op case
 * without changing the command list.  "Redundant" means that the single
 * intervening command emits no GXM operation and does not change the palette
 * observed by the incoming draw; "state compatible" additionally means the
 * draws pass vb_join's state checks, before matrix/span/ring checks. */
static void vb_clut_boundary(const KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, u32 cull, u32 skin,
                             const u8 *all, u32 home) {
    const KH1Cmd *c, *q;
    KH1BatchKey k;
    int same, single, redundant;
    if (r->cur < 0 || r->dropped || (u32)r->cur + 1 >= r->ncmd) return;
    q = &r->cmd[r->ncmd - 1];
    if (q->kind != KH1_CMD_CLUT) return;
    c = &r->cmd[r->cur];
    if (q->x.src)
        kh1_cmd_natvb_clut[KH1_NATVB_CLUT_READBACK]++;
    else if (q->x.fill)
        kh1_cmd_natvb_clut[KH1_NATVB_CLUT_CPU_FILL]++;
    else
        kh1_cmd_natvb_clut[KH1_NATVB_CLUT_NOOP]++;
    same = c->pslot == r->pslot;
    kh1_cmd_natvb_clut[same ? KH1_NATVB_CLUT_SAME_SLOT : KH1_NATVB_CLUT_CHANGED_SLOT]++;
    single = (u32)r->cur + 2 == r->ncmd;
    if (single) kh1_cmd_natvb_clut[KH1_NATVB_CLUT_SINGLE]++;
    /* A non-indexed incoming draw does not observe pslot. */
    redundant = single && !q->x.src && !q->x.fill &&
                (d->pipe[0].shader.tex < KH1_TEXFMT_P8 || same);
    /* 2026-11-29: a palette change that alone keeps the draws apart (a palette chosen in the shader would join them) */
    if (single && !q->x.src && !q->x.fill && !same && d->pipe[0].shader.tex >= KH1_TEXFMT_P8 && !r->split &&
        r->held < 0 && c->kind == KH1_CMD_DRAW && c->nmat && !c->lost && c->xv && c->sk == 0.0f &&
        c->pass + 1 == r->npass && all && c->xi32 != 2 && c->cull == (cull & ~KH1_NAT_LIN) && c->skin == skin &&
        c->tslot == r->tslot && !memcmp(key_of(r, d, p, &k), c->k, sizeof k)) {
        kh1_cmd_natvb_clut[KH1_NATVB_CLUT_PAL_COMPAT]++;
        if (d->pipe[0].shader.tex == KH1_TEXFMT_P4) kh1_cmd_natvb_clut[KH1_NATVB_CLUT_PAL_P4]++;
        if (d->sampler.linear) kh1_cmd_natvb_clut[KH1_NATVB_CLUT_PAL_LINEAR]++;
        if (r->in_same || home < c->nmat) kh1_cmd_natvb_clut[KH1_NATVB_CLUT_PAL_SHARED]++;
    }
    if (!redundant) return;
    kh1_cmd_natvb_clut[KH1_NATVB_CLUT_REDUNDANT]++;
    if (r->dropped || r->split || r->held >= 0 || c->kind != KH1_CMD_DRAW || !c->nmat || c->lost || !c->xv || c->sk != 0.0f ||
        c->pass + 1 != r->npass || !all || c->xi32 == 2 || c->cull != (cull & ~KH1_NAT_LIN) || c->skin != skin ||
        (d->pipe[0].shader.tex && (c->tslot != r->tslot || c->pslot != r->pslot)))
        return;
    if (!memcmp(key_of(r, d, p, &k), c->k, sizeof k)) kh1_cmd_natvb_clut[KH1_NATVB_CLUT_STATE_COMPAT]++;
}

/* 2026-12-18 (B2 census, docs/native-rb.md "B2"): natobj's cached runs that a CLUT command keeps apart from the draw
 * before, by what else differs: [0] such runs, [1] the draw before not a cached native draw, [2] cull mode, [3] vertex
 * kind, [4] the texture entry, [5] the palette slot alone (same texture), [6] the batch key (texture and palette the
 * same), [7] nothing else (the CLUT command alone), [8] of [4]: the key differs only in TEX0, [9] of [4]: the sampler
 * differs too, [10] of [4]: the pipelines or uniforms differ too, [11] the CLUT command a no-op, [12] a CPU fill, [13] a
 * readback, [14] the run's matrices over the draw's (home below its last), [15] of [4]+[5]: the same texture format,
 * [16] of [4]+[5]: both draws opaque (no blend, no frame read), [17] of [4]+[5]: a draw among the 16 commands before the
 * last one has the run's texture, palette and key (a reorder would join them), [18] of [17]: both opaque */
u32 kh1_cmd_rbcut[20];
extern int kh1_cmd_in_rb;
/* config.txt's rbcut=1 runs the census (0, the default: it cost ~3.6 us an op in the recording, 0.4.44) */
int kh1_cmd_rbcut_on;
#ifndef KH1_VITA
static void rbcut_report(void) {
    const u32 *x = kh1_cmd_rbcut;
    printf("kh1-host: rbcut (B2 census): %u natobj runs after a CLUT command; the draw before not cached-native %u; cull %u, "
           "vertex kind %u; texture entry %u (key differs only in TEX0 %u, sampler too %u, pipelines/uniforms too %u; "
           "same texture format %u), palette slot alone %u, key %u, nothing else %u; CLUT no-op %u, CPU fill %u, "
           "readback %u; matrices over the draw's %u; both opaque %u; the same state among the 16 before %u (both opaque %u)\n",
           x[0], x[1], x[2], x[3], x[4], x[8], x[9], x[10], x[15], x[5], x[6], x[7], x[11], x[12], x[13], x[14], x[16],
           x[17], x[18]);
}
#endif
static void rb_cut(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, u32 cull, u32 skin, u32 home) {
    const KH1Cmd *c, *q;
    KH1BatchKey k, a, b;
    const KH1BatchKey *nk;
#ifndef KH1_VITA
    static int reg;
    if (!reg) reg = 1, atexit(rbcut_report);
#endif
    if (!kh1_cmd_in_rb || !kh1_cmd_rbcut_on || r->cur < 0 || r->dropped || (u32)r->cur + 1 >= r->ncmd) return;
    q = &r->cmd[r->ncmd - 1];
    if (q->kind != KH1_CMD_CLUT) return;
    kh1_cmd_rbcut[0]++;
    kh1_cmd_rbcut[q->x.src ? 13 : q->x.fill ? 12 : 11]++;
    c = &r->cmd[r->cur];
    if (c->kind != KH1_CMD_DRAW || !c->nmat || c->lost || !c->xv || c->sk != 0.0f || c->pass + 1 != r->npass ||
        c->xi32 == 2) {
        kh1_cmd_rbcut[1]++;
        return;
    }
    if (c->cull != (cull & ~KH1_NAT_LIN)) { kh1_cmd_rbcut[2]++; return; }
    if (c->skin != skin) { kh1_cmd_rbcut[3]++; return; }
    if (home < c->nmat) kh1_cmd_rbcut[14]++;
    nk = key_of(r, d, p, &k);
    if (d->pipe[0].shader.tex && (c->tslot != r->tslot || c->pslot != r->pslot)) {
        int op = !d->pipe[0].blend && !d->pipe[0].shader.fetch, i;
        if (c->d && c->d->pipe[0].shader.tex == d->pipe[0].shader.tex) kh1_cmd_rbcut[15]++;
        if (op && c->d && !c->d->pipe[0].blend && !c->d->pipe[0].shader.fetch) kh1_cmd_rbcut[16]++;
        for (i = r->cur - 1; i >= 0 && i >= r->cur - 16; i--) {
            const KH1Cmd *x = &r->cmd[i];
            if (x->kind == KH1_CMD_DRAW && x->xv && x->tslot == r->tslot && x->pslot == r->pslot && x->skin == skin &&
                !memcmp(nk, x->k, sizeof k)) {
                kh1_cmd_rbcut[17]++;
                if (op) kh1_cmd_rbcut[18]++;
                break;
            }
        }
        if (c->tslot == r->tslot) { kh1_cmd_rbcut[5]++; return; }
        kh1_cmd_rbcut[4]++;
        a = *nk, b = *c->k;
        a.tex0_lo = b.tex0_lo = 0, a.tex0_hi = b.tex0_hi = 0;
        if (!memcmp(&a, &b, sizeof a)) kh1_cmd_rbcut[8]++;
        else {
            if (memcmp(&a.sampler, &b.sampler, sizeof a.sampler)) kh1_cmd_rbcut[9]++;
            if (memcmp(a.pipe, b.pipe, sizeof a.pipe) || memcmp(&a.u, &b.u, sizeof a.u)) kh1_cmd_rbcut[10]++;
        }
        return;
    }
    if (memcmp(nk, c->k, sizeof k)) { kh1_cmd_rbcut[6]++; return; }
    kh1_cmd_rbcut[7]++;
}

static void vb_boundary_draw(const KH1Cmd *c) {
    u32 why;
    if (c->xi32 == 2)
        why = KH1_NATVB_BOUND_KEPT;
    else if (c->kind != KH1_CMD_DRAW || !c->nmat || !c->xv)
        why = KH1_NATVB_BOUND_NO_NATIVE;
    else
        why = KH1_NATVB_BOUND_INELIGIBLE; /* lost, wide target, pass mismatch, or no arena */
    kh1_cmd_natvb_boundary[why]++;
    VB_NOJOIN(0);
}

/* 0.0.100: identify which cache produced a kept 32-bit index list and
 * whether the incoming run passes every front-door join test except for that
 * immutable list.  Matrix, span and ring-room checks remain deliberately out. */
static void vb_kept_boundary(const KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const KH1Cmd *c,
                             u32 cull, u32 skin, const u8 *all) {
    KH1BatchKey k;
    u32 src = c->xkeep == KH1_KEEP_BJK ? KH1_NATVB_KEEP_BJK
              : c->xkeep == KH1_KEEP_JC ? KH1_NATVB_KEEP_JC
              : c->xkeep == KH1_KEEP_JCB ? KH1_NATVB_KEEP_JCB
                                         : KH1_NATVB_KEEP_UNKNOWN;
    kh1_cmd_natvb_keep[src]++;
    if (c->kind != KH1_CMD_DRAW || !c->nmat || c->lost || !c->xv || c->sk != 0.0f || c->pass + 1 != r->npass || !all ||
        c->cull != (cull & ~KH1_NAT_LIN) || c->skin != skin ||
        (d->pipe[0].shader.tex && (c->tslot != r->tslot || c->pslot != r->pslot)))
        return;
    if (!memcmp(key_of(r, d, p, &k), c->k, sizeof k)) kh1_cmd_natvb_keep[src + 4]++;
}

static void vb_widen(u32 *o, const u16 *m, u32 n, u32 b) { /* (from cached memory) */
    u32 i = 0;
#if defined(__ARM_NEON)
    {
        uint32x4_t bv = vdupq_n_u32(b);
        for (; i + 8 <= n; i += 8) {
            uint16x8_t h = vld1q_u16(m + i);
            vst1q_u32(o + i, vaddw_u16(bv, vget_low_u16(h)));
            vst1q_u32(o + i + 4, vaddw_u16(bv, vget_high_u16(h)));
        }
    }
#endif
    for (; i < n; i++) o[i] = b + m[i];
}
static void vb_widen_gpu(u32 *o, const u16 *xi, u32 n, u32 b) { /* (from the arena, uncached on the Vita) */
    u16 t[VB_BULK];
    u32 i, k;
    if (!kh1_cmd_natvbbulk) {
        for (i = 0; i < n; i++) o[i] = b + xi[i];
        return;
    }
    for (i = 0; i < n; i += k) {
        k = n - i < VB_BULK ? n - i : VB_BULK;
        memcpy(t, xi + i, k * 2);
        vb_widen(o + i, t, k, b); /* (0.0.40: eight a step with NEON) */
    }
}
static void vb_index32(u32 *o, const u16 *xi, u32 n, u32 b) {
    u32 i;
    /* #505: from the pages of the compact copy, a page's piece at a time */
    if (&kh1_natvb_ixc_tab && kh1_natvb_ixc_tab && (const u8 *)xi >= kh1_natvb_mem &&
        (const u8 *)xi < kh1_natvb_mem + kh1_natvb_bytes) {
        u32 off = (u32)((const u8 *)xi - kh1_natvb_mem), left = n * 2, at, k, gpu = 0;
        for (at = 0; left; at += k, left -= k) {
            const u8 *q;
            k = left;
            q = kh1_natvb_ixc_at(off + at, &k);
            if (q) vb_widen(o + at / 2, (const u16 *)(const void *)q, k / 2, b);
            else vb_widen_gpu(o + at / 2, xi + at / 2, k / 2, b), gpu = 1;
        }
        if (gpu) kh1_cmd_natvb_ixc_gpu++;
        else kh1_cmd_natvb_ixm++;
        if (kh1_natvb_ixm) { /* (natvbixc=2: against the full copy) */
            const u16 *m = (const u16 *)(const void *)(kh1_natvb_ixm + off);
            kh1_cmd_natvb_ixc_chk++;
            for (i = 0; i < n; i++)
                if (o[i] != b + m[i]) {
                    kh1_cmd_natvb_ixc_bad++;
                    break;
                }
        }
        if (kh1_natvb_mirror == 2) /* (natvbixm=2: against GPU memory's) */
            for (i = 0; i < n; i++)
                if (o[i] != b + xi[i]) {
                    kh1_cmd_natvb_ixm_bad++;
                    break;
                }
        return;
    }
    /* 0.0.54 (natdraw.c vb_mirror): the indices from their cached copy when there is one, widened where they are */
    if (kh1_natvb_ixm && (const u8 *)xi >= kh1_natvb_mem && (const u8 *)xi < kh1_natvb_mem + kh1_natvb_bytes) {
        const u16 *m = (const u16 *)(const void *)(kh1_natvb_ixm + ((const u8 *)xi - kh1_natvb_mem));
        vb_widen(o, m, n, b);
        kh1_cmd_natvb_ixm++;
        if (kh1_natvb_mirror == 2) /* (check mode: the copy against GPU memory's indices) */
            for (i = 0; i < n; i++)
                if (o[i] != b + xi[i]) {
                    kh1_cmd_natvb_ixm_bad++;
                    break;
                }
        return;
    }
    vb_widen_gpu(o, xi, n, b);
}
/* 2026-12-04 (natra-5, docs/native-renderer-a.md "natjc's chunks drawn whole"; config natjcown=, host KH1_HOST_NATJCOWN;
 * 1 the default, 0 off): a natjc chunk's first run joined the draw before it (most often by natvbreb's move-back: the
 * chunk began where its entry lies before the draw's), and then every other run of the chunk was joined one by one
 * (jc_plain: each run's indices widened into the ring, its matrices put), not drawn from the chunk's kept list.  0.0.256
 * at the island's horizon: ~1,400 such chunks a window, ~25,000 runs joined, the map form's ops' joins 199 ms of the GPU
 * thread.  With natjcown the chunk's first run makes a draw of its own, which the kept list then fills: one draw more,
 * the same triangles in the same order with the same state.  Counted: [0] chunks, [1] of them drawn the plain way (their
 * first run joined or no draw), [2] runs drawn the plain way */
int kh1_cmd_natjcown = 1;
u32 kh1_cmd_jcown_n[3];
static int jc_own_now; /* (set around a chunk's first run: vb_join joins nothing) */
static int vb_join(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const KH1GpuVert *xv, const u16 *xi, u32 n,
                   const f32 *mats, u32 nmat, u32 home, u32 cull, u32 skin) {
    KH1Cmd *c;
    KH1BatchKey k;
    const u8 *all = kh1_natvb_mem;
    if (jc_own_now) return 0;
    u32 mend, gap, b, vs = sk_stride(skin), overlapped = 0, home0 = home, keptjc = 0, back = 0;
    u8 *u;
    u32 *o;
    if (r->cur < 0 || r->dropped || (u32)r->cur + 1 != r->ncmd || r->split || r->held >= 0) {
        vb_clut_boundary(r, d, p, cull, skin, all, home);
        rb_cut(r, d, p, cull, skin, home); /* (2026-12-18, B2 census) */
        vb_boundary_before(r);
        return 0;
    }
    c = &r->cmd[r->cur];
    if (c->xi32 == 2) vb_kept_boundary(r, d, p, c, cull, skin, all);
    keptjc = kh1_cmd_natjcext && c->xi32 == 2 && c->xkeep == KH1_KEEP_JC;
    if (c->kind != KH1_CMD_DRAW || !c->nmat || c->lost || !c->xv || c->sk != 0.0f || c->pass + 1 != r->npass || !all ||
        (c->xi32 == 2 && !keptjc)) { /* 0.0.101: only natjc may be materialized and extended */
        vb_boundary_draw(c);
        return 0;
    }
    if (c->cull != (cull & ~KH1_NAT_LIN)) { /* (#197: each test counted apart) */
        vb_state(0);
        return 0;
    }
    if (c->skin != skin) { /* (2026-11-07: or its vertex size) */
        vb_state(1);
        return 0;
    }
    if (d->pipe[0].shader.tex && (c->tslot != r->tslot || c->pslot != r->pslot)) {
        vb_state(2);
        return 0;
    }
    {
        const KH1BatchKey *nk = key_of(r, d, p, &k);
        if (memcmp(nk, c->k, sizeof k)) {
            if (kh1_cmd_in_gum) vb_keyw(nk, c->k);
            vb_state(3);
            return 0;
        }
    }
    if (r->in_same) { /* (natvbmap) the draw's own matrices, already in the ring */
        if (home + nmat != c->nmat) {
            VB_NOJOIN(2);
            return 0;
        }
        mend = r->uring.head;
        gap = 0;
        nmat = 0;
    } else if (home + nmat > kh1_nat_mats) {
        VB_NOJOIN(2);
        return 0;
    } else {
        mend = c->moff + (c->nmat - c->mlo) * 64u;
        if (home < c->nmat) {
            const u8 *held;
            u32 same;
            if (!kh1_cmd_natvboverlap || home < c->mlo) {
                VB_NOJOIN(2);
                return 0;
            }
            same = nmat < c->nmat - home ? nmat : c->nmat - home;
            held = r->uring.base + r->uring.cur * r->uring.slot + c->moff + (home - c->mlo) * 64u;
            if (memcmp(held, mats, same * 64u)) {
                kh1_cmd_natvboverlap_diff++;
                VB_NOJOIN(2);
                return 0;
            }
            overlapped = same;
            home += same;
            mats += same * 16u;
            nmat -= same;
            gap = 0;
        } else
            gap = (home - c->nmat) * 64u;
    }
    if (r->uring.head != mend || gap + nmat * 64u > r->uring.slot - mend || c->nv + n > VB_JOIN_MAX_I) {
        VB_GROOM(r->uring.head != mend ? 0 : c->nv + n > VB_JOIN_MAX_I ? 2 : 1);
        VB_NOJOIN(3);
        return 0;
    }
    /* 2026-11-08 (natvbrel=1, the default): the indices count from the draw's first run's entry (xv stays it), not
     * from natvb's memory's start (natvbrel=0, as before).  A run whose entry is before the draw's (the arena wrapped),
     * or past what VB_JOIN_SPAN vertices reach, does not join */
    if (kh1_cmd_natvbrel) {
        vb_reb_env();
        if ((const u8 *)xv < (const u8 *)c->xv) {
            /* #214 (natvbreb): the base moves back to this run's entry when the draw's indices, raised by the distance,
             * stay below 65536 (xspan: their bound); not for a kept list's draw (natjc's, natjcb's: their lists count
             * from the first entry) nor a draw whose bound is not known (natbjoin's chains) */
            back = (u32)((const u8 *)c->xv - (const u8 *)xv) / vs;
            if (!kh1_cmd_natvbreb || (c->xi32 == 2 && !keptjc) || (!keptjc && !c->xspan) ||
                back > 65536u - KH1_CMD_VB_ENTRY_V || (!keptjc && c->xspan > 65536u - back)) {
                /* (a natjc kept list's draw, natjcext's: its bound is taken as it is copied into the ring, below) */
                kh1_cmd_natvb_far_why[!kh1_cmd_natvbreb ? 0 : c->xi32 == 2 && !keptjc ? 1 : !keptjc && !c->xspan ? 2 : 3]++;
                VB_GROOM(home0 ? 4 : 3);
                VB_NOJOIN(3);
                kh1_cmd_natvb_far++;
                kh1_cmd_natvb_far_before++;
                return 0;
            }
            if (c->xi32 && kh1_cmd_natvbjcap && c->nv > kh1_cmd_natvbjcap &&
                !(kh1_cmd_natvbrebmax && c->nv > kh1_cmd_natvbrebmax)) { /* (natra: natvbjcap, the raise's cost) */
                kh1_cmd_natvbjcap_n[1]++;
                kh1_cmd_natvb_far_why[3]++;
                VB_GROOM(home0 ? 4 : 3);
                VB_NOJOIN(3);
                kh1_cmd_natvb_far++;
                kh1_cmd_natvb_far_before++;
                return 0;
            }
            if (c->xi32 && kh1_cmd_natvbrebmax && c->nv > kh1_cmd_natvbrebmax) { /* (#233: the raise's cost capped) */
                kh1_cmd_natvb_reb_cap++;
                kh1_cmd_natvb_far_why[3]++;
                VB_GROOM(home0 ? 4 : 3);
                VB_NOJOIN(3);
                kh1_cmd_natvb_far++;
                kh1_cmd_natvb_far_before++;
                return 0;
            }
            b = 0;
        } else {
            b = (u32)((const u8 *)xv - (const u8 *)c->xv) / vs; /* (in vertices of its size: natdraw.c puts a skinned
                                                                  * entry's vertices at a multiple of it, so the gap is
                                                                  * too) */
            if (b >= VB_JOIN_SPAN) {
                VB_GROOM(home0 ? 6 : 5);
                VB_NOJOIN(3);
                kh1_cmd_natvb_far++;
                kh1_cmd_natvb_far_after++;
                return 0;
            }
        }
    } else
        b = (u32)((const u8 *)xv - all) / vs;
    if (keptjc) {
        /* Leave the kept draw untouched unless both the old list and the new
         * run fit.  natjc memory is already CPU-addressable (its check mode
         * compares it directly). */
        u32 bytes = c->nv * 4u;
        if (kh1_cmd_natvbjcap && c->nv > kh1_cmd_natvbjcap) { /* (natra: natvbjcap, the copy's cost) */
            kh1_cmd_natvbjcap_n[0]++;
            VB_GROOM(7);
            VB_NOJOIN(3);
            return 0;
        }
        if (c->xoff > kh1_natjc_bytes || bytes > kh1_natjc_bytes - c->xoff ||
            (c->nv + n) * 4u + 32u > r->vring.slot - r->vring.head) {
            kh1_cmd_natjcext_noroom++;
            VB_GROOM(7);
            VB_NOJOIN(3);
            return 0;
        }
        jb_close(r); /* a natjc map list cannot be a natjcb follow */
        o = (u32 *)kh1_ring_alloc(&r->vring, bytes, (u32)sizeof(KH1GpuVert));
        if (!o) {
            kh1_cmd_natjcext_noroom++;
            VB_GROOM(7);
            VB_NOJOIN(3);
            return 0;
        }
        memcpy(o, kh1_natjc_mem + c->xoff, bytes);
        c->v0 = (u32)((u8 *)o - (r->vring.base + r->vring.cur * r->vring.slot)) / (u32)sizeof(KH1GpuVert);
        c->xi32 = 1;
        c->xkeep = KH1_KEEP_NONE;
        c->xoff = 0;
        /* #214 (natvbreb): the list's bound, read from its copy (the ring is CPU memory); a run before it joins when the
         * list, raised by the distance, stays below 65536 (else the list is drawn from its copy, the run on its own) */
        c->xspan = kh1_cmd_natvbreb ? vb_index_max(o, c->nv) + 1u : 0;
        kh1_cmd_natjcext_lists++;
        kh1_cmd_natjcext_bytes += bytes;
        if (back && c->xspan > 65536u - back) {
            kh1_cmd_natvb_far_why[3]++;
            VB_GROOM(home0 ? 4 : 3);
            VB_NOJOIN(3);
            kh1_cmd_natvb_far++;
            kh1_cmd_natvb_far_before++;
            return 0;
        }
    }
    /* 0.0.63 (natjcb): the run is the next one of the kept list the draw has followed so far: its indices are in that
     * list already, so none is written; else the runs so far go into the ring (the joins' way) and it goes on as before.
     * #214: a run that moves the base back is in no kept list (the draw is followed no further, below) */
    if (!back && jb_next(r, c, xv, xi, n, home0, skin)) {
        if (nmat) {
            u = (u8 *)kh1_ring_alloc(&r->uring, gap + nmat * 64u, 1);
            if (gap) memset(u, 0, gap);
            memcpy(u + gap, mats, nmat * 64u);
            c->nmat = (u8)(home + nmat);
        }
        c->nv += n;
        c->prims++;
        kh1_cmd_natvb_joins++;
    if (kh1_cmd_in_gum) kh1_cmd_natvb_gjoins++;
        if (overlapped) kh1_cmd_natvboverlap_hits++;
        return 1;
    }
    if (jb_virtual(r, c)) jb_materialize(r, c);
    if (c->lost || (c->xi32 ? r->vring.head != c->v0 * 32u + c->nv * 4u || n * 4u > r->vring.slot - r->vring.head
                            : (c->nv + n) * 4u + 32u > r->vring.slot - r->vring.head)) {
        VB_GROOM(7);
        VB_NOJOIN(3);
        return 0;
    }
    if (!c->xi32) { /* the draw's own indices, now 32-bit ones in the ring, at a vertex boundary of it */
        o = (u32 *)kh1_ring_alloc(&r->vring, c->nv * 4u, (u32)sizeof(KH1GpuVert));
        vb_index32(o, c->xi, c->nv, kh1_cmd_natvbrel ? back : (u32)((const u8 *)c->xv - all) / vs);
        c->v0 = (u32)((u8 *)o - (r->vring.base + r->vring.cur * r->vring.slot)) / (u32)sizeof(KH1GpuVert);
        if (!kh1_cmd_natvbrel) c->xv = (const KH1GpuVert *)(const void *)all;
        c->xi = 0;
        c->xi32 = 1;
    } else if (back) { /* #214: the indices so far, raised to count from the run's entry */
        vb_index_raise((u32 *)(void *)(r->vring.base + r->vring.cur * r->vring.slot + c->v0 * 32u), c->nv, back);
        kh1_cmd_natvb_reb_idx += c->nv;
    }
    if (back) {
        c->xv = xv;
        c->xspan += back;
        jb_drop(r); /* (natjcb: the draw's list would count from its first run's entry) */
        kh1_cmd_natvb_reb++;
    }
    if (c->xspan && b + KH1_CMD_VB_ENTRY_V > c->xspan) c->xspan = b + KH1_CMD_VB_ENTRY_V;
    o = (u32 *)kh1_ring_alloc(&r->vring, n * 4u, 1);
    vb_index32(o, xi, n, b);
    if (nmat) {
        u = (u8 *)kh1_ring_alloc(&r->uring, gap + nmat * 64u, 1);
        if (gap) memset(u, 0, gap);
        memcpy(u + gap, mats, nmat * 64u);
        c->nmat = (u8)(home + nmat);
    }
    c->nv += n;
    c->prims++;
    kh1_cmd_natvb_joins++;
    if (kh1_cmd_in_gum) kh1_cmd_natvb_gjoins++;
    if (keptjc) kh1_cmd_natjcext_joins++;
    if (overlapped) kh1_cmd_natvboverlap_hits++;
    jb_note(r, c, xv, xi, n, home0, skin);
    return 1;
}
/* 2026-11-03 (Sora's stray triangles with natvbjoin=1 on the Vita): config natvbcheck=1 / host KH1_HOST_NATVBCHECK=1 checks
 * each cached run's vertices: a matrix index outside home .. home + nmat - 1 reads another run's matrix, or a zeroed gap
 * slot of a joined draw (w 0: a triangle across the screen).  Counted, and the first few printed */
int kh1_cmd_natvbcheck;
u32 kh1_cmd_natvb_bad, kh1_cmd_natvb_checked, kh1_cmd_natvb_gxmbad; /* the last: gxm.c's check of joined draws */
int printf(const char *, ...);
static void vb_check(const KH1GpuVert *xv, const u16 *xi, u32 n, u32 nmat, u32 home, const KH1CmdRec *r) {
    u32 i, bad = 0, lo = 255, hi = 0;
    for (i = 0; i < n; i++) {
        u32 mi = xv[xi[i]].pad[0] & 0x7F;
        if (mi < lo) lo = mi;
        if (mi > hi) hi = mi;
        if (mi < home || mi >= home + nmat) bad++;
    }
    kh1_cmd_natvb_checked += n;
    if (!bad) return;
    kh1_cmd_natvb_bad += bad;
    {
        static u32 said;
        const KH1Cmd *c = r->cur >= 0 ? &r->cmd[r->cur] : 0;
        if (said++ < 12)
            printf("kh1-natvbcheck: %u of %u indices outside home %u + %u matrices (indices %u .. %u); the list's last "
                   "command: cached %d, mlo %u, nmat %u\n", bad, n, home, nmat, lo, hi, c && c->xv, c ? c->mlo : 0,
                   c ? c->nmat : 0);
    }
}
/* #197 (gumhome): the lit form's vertices (vertex.h KH1GpuVertLit: natvb12's and the Gummi's), whose colour block index
 * (pad[1]) must be in the run's matrices too (#198: and a Gummi vertex's scroll row, pad[2] when not 0, u_m's row); and after the draw, the run's matrices where the command keeps them (its
 * home in the draw's matrices), so a joined run reads its own */
u32 kh1_cmd_natvb_mchecked, kh1_cmd_natvb_mbad;
static void vb_check_lit(const u8 *xv, const u16 *xi, u32 n, u32 nmat, u32 home, const KH1CmdRec *r) {
    u32 i, bad = 0;
    for (i = 0; i < n; i++) {
        const KH1GpuVertLit *t = (const KH1GpuVertLit *)(const void *)(xv + xi[i] * KH1_VTX_LIT_STRIDE);
        u32 mi = t->pad[0] & 0x7F, ci = t->pad[1], si = t->pad[2];
        if (mi < home || mi + 1 >= home + nmat || ci < home || ci >= home + nmat) bad++;
        else if (si && (si / 4 < home + 2 || si / 4 >= home + nmat)) bad++; /* (#198: a Gummi vertex's scroll row) */
    }
    kh1_cmd_natvb_checked += n;
    if (!bad) return;
    kh1_cmd_natvb_bad += bad;
    {
        static u32 said;
        const KH1Cmd *c = r->cur >= 0 ? &r->cmd[r->cur] : 0;
        if (said++ < 12)
            printf("kh1-natvbcheck: %u of %u lit indices outside home %u + %u matrices; the list's last command: mlo %u, "
                   "nmat %u\n", bad, n, home, nmat, c ? c->mlo : 0, c ? c->nmat : 0);
    }
}
static void vb_check_mats(const KH1CmdRec *r, const f32 *mats, u32 nmat, u32 home) {
    const KH1Cmd *c = r->cur >= 0 ? &r->cmd[r->cur] : 0;
    const u8 *u;
    kh1_cmd_natvb_mchecked++;
    if (!c || c->lost || home < c->mlo || home + nmat > c->nmat) {
        kh1_cmd_natvb_mbad++;
        return;
    }
    u = r->uring.base + r->uring.cur * r->uring.slot + c->moff + (home - c->mlo) * 64u;
    if (memcmp(u, mats, nmat * 64u)) {
        static u32 said;
        kh1_cmd_natvb_mbad++;
        if (said++ < 12)
            printf("kh1-natvbcheck: a cached run's %u matrices at home %u differ in its draw (mlo %u, nmat %u)\n", nmat,
                   home, c->mlo, c->nmat);
    }
}
int kh1_cmd_native_vb(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const KH1GpuVert *xv, const u16 *xi,
                      u32 n, const f32 *mats, u32 nmat, u32 home, u32 cull, u32 seq) {
    return kh1_cmd_native_vbs(r, d, p, xv, xi, n, mats, nmat, home, cull, seq, 0);
}
/* natrb-7 (docs/native-rb.md): natobj's cached runs (pipes.c sets kh1_cmd_in_rb around its ops): [0] runs, [1] joined into
 * the draw before, [2] a command of their own after a CLUT command, [3] after another command, [4] for another reason
 * (state, matrices' home, room), [5] the index bytes the joins wrote into the vertex ring, [6] the uniform bytes */
int kh1_cmd_in_rb;
u32 kh1_cmd_rbj_n[7];
int kh1_cmd_native_vbs(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const void *xv, const u16 *xi, u32 n,
                       const f32 *mats, u32 nmat, u32 home, u32 cull, u32 seq, u32 skin) {
    int drawn;
    u32 rb_nc = r->ncmd, rb_last = r->cur >= 0 && (u32)r->cur + 1 != r->ncmd ? 1u + r->cmd[r->ncmd - 1].kind : 0,
        rb_vh = r->vring.head, rb_uh = r->uring.head;
    if (!n || !xi || home + nmat > KH1_NAT_MATS || skin > 6) return 0; /* (2026-11-12: 5, the five-bone entries; 6 PPP's) */
    if (kh1_cmd_natvbcheck && (!skin || skin == 4)) vb_check((const KH1GpuVert *)xv, xi, n, nmat, home, r);
    if (kh1_cmd_natvbcheck && skin == 3) vb_check_lit((const u8 *)xv, xi, n, nmat, home, r);
    if ((s32)(seq - r->xseq) > 0) r->xseq = seq;
    r->in_xi = xi;
    r->in_home = home;
    drawn = native(r, d, p, (const KH1GpuVert *)xv, n, mats, nmat, cull, skin);
    if (kh1_cmd_in_rb && drawn) {
        kh1_cmd_rbj_n[0]++;
        if (r->ncmd == rb_nc) { /* (no new command: joined) */
            kh1_cmd_rbj_n[1]++;
            kh1_cmd_rbj_n[5] += r->vring.head - rb_vh;
            kh1_cmd_rbj_n[6] += r->uring.head - rb_uh;
        } else
            kh1_cmd_rbj_n[rb_last == 1u + KH1_CMD_CLUT ? 2 : rb_last ? 3 : 4]++;
    }
    if (drawn && kh1_cmd_natvbcheck && skin == 3) vb_check_mats(r, mats, nmat, home);
    r->in_xi = 0;
    r->in_home = 0;
    return drawn;
}
/* ---- 0.0.55: the map ops' joined lists kept (cmdbuf.h kh1_cmd_native_jc; docs/native-plan.md "Item A, first").
 * An entry: the op's records' words (the stub's flag word, vertices, indices, counts; not the sequence number, new every
 * frame), and per pass the draws the record loop makes of them (its first record, runs, indices, the list's place in
 * kh1_natjc_mem).  Entries and their lists are rings in allocation order, as natvb's: the oldest goes first once
 * JC_KEEP frames have passed since a draw read it (the GPU may still read it before), else it only leaves the lookup */
int kh1_cmd_natjc = 1;
u8 *kh1_natjc_mem;
u32 kh1_natjc_bytes;
u32 kh1_cmd_natjc_ops, kh1_cmd_natjc_hits, kh1_cmd_natjc_made, kh1_cmd_natjc_stale, kh1_cmd_natjc_noroom,
    kh1_cmd_natjc_runs, kh1_cmd_natjc_bad, kh1_cmd_natjc_used, kh1_cmd_natjc_entries;
#define JC_ENTRIES 8192u
static u32 jc_capacity = JC_ENTRIES;
static int jc_started;
static u32 jc_split = 1;
int kh1_cmd_jc_split_set(u32 split) {
    if (jc_started || split > 1) return 0;
    jc_split = split;
    return 1;
}
u32 kh1_cmd_jc_split(void) { return jc_split; }
/* Startup only: changing the ring modulus with live handles is unsafe. */
int kh1_cmd_jc_capacity_set(u32 entries) {
    if (jc_started || (entries != 4096u && entries != JC_ENTRIES)) return 0;
    jc_capacity = entries;
    return 1;
}
u32 kh1_cmd_jc_capacity(void) { return jc_capacity; }
#define JC_BUCKETS 4096u
#define JC_CPU_QW (128u * 1024) /* 2 MiB: records' words and the draws' places */
#define JC_MAX_REC 8192u        /* an op's records at most (more: drawn as before) */
#define JC_KEEP (KH1_RING_FRAMES + 2u) /* (KH1_RING_FRAMES in flight at most, and one more for a pipelined recording) */
typedef struct {
    u32 hash, nrec, nch[2];
    u32 goff, glen, coff, clen; /* (the lengths take a wrapped ring's skipped end too, as natvb's) */
    u64 pages;                  /* natvb's pages its records' memory lies in, */
    u32 psum;                   /* and the sum of their free counts when it was made */
    u32 last;                   /* the frame a draw last read it */
    s32 next;
    u8 live, inmap;
    u8 kind;                    /* 0.0.63: 0 a map op's (natjc), 1 a joined draw's runs (natjcb); 0.0.68: 2 a renderer
                                 * B chain's joined indices (natbjoin's, kh1_cmd_jc_put), out of the lookup */
    u32 gen;                    /* 0.0.68: its allocation's number (never 0) */
} JcEnt;
typedef struct { u32 size, head, tail, used; } JcRing;
static JcEnt jce[JC_ENTRIES];
u32 kh1_cmd_jc_metadata_bytes(void) { return (u32)sizeof(jce); }
static s32 jc_bucket[JC_BUCKETS];
typedef struct {
    u32 base, capacity, head, n, gpu_base, cpu_base;
    JcRing gpu, cpu;
    u32 scout, sg; /* natjcahead: the entries from the head already out of the lookup, and their GPU bytes */
} JcPool;
/* Split mode: pool 0 owns map/replay, pool 1 owns chains. Offsets in
 * entries remain absolute; ring positions are local to each arena. No pool
 * borrows another pool's storage or retires its live references. */
static JcPool jc_pool[2];
static u32 jc_frame = 1, jc_gen;
/* P2a: bounded hints into existing validated map descriptors. A hit still
 * compares every static record word and checks the geometry page generations.
 * Matrices, GS state and lifetime sequence numbers always come from this frame. */
int kh1_cmd_jcplan = 1;
u32 kh1_cmd_jcplan_hits, kh1_cmd_jcplan_misses, kh1_cmd_jcplan_records;
/* 2026-11-15 (road-to-30.md step 10, the walk over the worker's records): natjc's lookup alone (from the op's records to
 * the entry found or not: the hash, the plan hint, the records compared), by kind (0 P0, 1 the map form), sampled one
 * op in 8 and scaled; the records it read */
extern u32 (*kh1_vu1_clock)(void);
u32 kh1_cmd_jclook_us[2], kh1_cmd_jclook_ops[2], kh1_cmd_jclook_recs[2];
int kh1_cmd_jclook; /* 2026-11-16: opt-in (config jclook=1): the clock read and the watchdog's line */
static u32 jclook_smp;
#define JCP_SLOTS 256u
typedef struct { u32 ent, gen; } JcPlanHint;
static JcPlanHint jc_plan[JCP_SLOTS];

static u32 jc_cpu[JC_CPU_QW][4];

static u8 *jc_mem_was;
static u32 jc_bytes_was;
int kh1_cmd_jcdiag;
static Kh1JcDiag jc_diag = { .last_age = ~0u, .last_kind = ~0u };
void kh1_cmd_jcdiag_read(Kh1JcDiag *out) {
    u32 k, i;
#define JC_DIAG_LOAD(field) out->field = __atomic_load_n(&jc_diag.field, __ATOMIC_RELAXED)
    for (k = 0; k < 3; k++) {
        JC_DIAG_LOAD(attempts[k]); JC_DIAG_LOAD(success[k]); JC_DIAG_LOAD(failed[k]);
        JC_DIAG_LOAD(gpu_bytes[k]); JC_DIAG_LOAD(cpu_qwords[k]); JC_DIAG_LOAD(entries[k]);
        for (i = 0; i < KH1_JC_REASONS; i++) { JC_DIAG_LOAD(reason[k][i]); }
        for (i = 0; i < 3; i++) { JC_DIAG_LOAD(blocked_kind[k][i]); }
    }
    JC_DIAG_LOAD(last_age); JC_DIAG_LOAD(last_kind);
    JC_DIAG_LOAD(last_gpu_request); JC_DIAG_LOAD(last_cpu_request);
#undef JC_DIAG_LOAD
}
static void jc_diag_failed(JcPool *pool, u32 kind, u32 glen, u32 clen, u32 g, u32 c) {
    u32 mask = 0, i;
    if (!kh1_cmd_jcdiag) return;
    if (g == ~0u) mask |= 1u << (glen > pool->gpu.size - pool->gpu.used ? KH1_JC_GPU_CAP : KH1_JC_GPU_SPAN);
    if (c == ~0u) mask |= 1u << (clen > pool->cpu.size - pool->cpu.used ? KH1_JC_CPU_CAP : KH1_JC_CPU_SPAN);
    if (pool->n >= pool->capacity) mask |= 1u << KH1_JC_ENTRIES;
    if (glen > pool->gpu.size) mask |= 1u << KH1_JC_GPU_OVERSIZE;
    if (clen > pool->cpu.size) mask |= 1u << KH1_JC_CPU_OVERSIZE;
    __atomic_fetch_add(&jc_diag.failed[kind], 1, __ATOMIC_RELAXED);
    for (i = 0; i < KH1_JC_REASONS; i++)
        if (mask & (1u << i)) __atomic_fetch_add(&jc_diag.reason[kind][i], 1, __ATOMIC_RELAXED);
    __atomic_store_n(&jc_diag.last_gpu_request, glen, __ATOMIC_RELAXED);
    __atomic_store_n(&jc_diag.last_cpu_request, clen, __ATOMIC_RELAXED);
    __atomic_store_n(&jc_diag.last_age, pool->n ? jc_frame - jce[pool->base + pool->head].last : ~0u, __ATOMIC_RELAXED);
    __atomic_store_n(&jc_diag.last_kind, pool->n ? jce[pool->base + pool->head].kind : ~0u, __ATOMIC_RELAXED);
    if (pool->n && jc_frame - jce[pool->base + pool->head].last < JC_KEEP && jce[pool->base + pool->head].kind < 3)
        __atomic_fetch_add(&jc_diag.blocked_kind[kind][jce[pool->base + pool->head].kind], 1, __ATOMIC_RELAXED);
}

/* 2026-12-06 (natra-7, docs/native-renderer-a.md "natjc's map arena"; config natjcmap=, host KH1_HOST_NATJCMAP; 7 the
 * default, 4 the halves as before): with natjcsplit=1 the map's kept lists (pool 0) and renderer B's chains' (natbjoin,
 * natbjk: pool 1) had each half of natjc's GPU bytes and CPU words.  Since natobj draws renderer B's parts, pool 1 is
 * empty (0.0.259 in Deep Jungle: 0 chains, 0 lists a window) while the map's half is full: 150-780 map ops a window
 * drawn the plain way for no room and 500-1,000 lists made again.  Now the map's pool takes N eighths of the GPU bytes
 * and the CPU words (the entries stay halves: ~700-1,300 in use of 4,096), the chains' the rest; the total is the same */
u32 kh1_cmd_natjcmap = 7;
static void jc_reset(void) {
    u32 i, f;
#ifndef KH1_VITA
    if (getenv("KH1_HOST_NATJCMAP")) kh1_cmd_natjcmap = (u32)atoi(getenv("KH1_HOST_NATJCMAP"));
#endif
    f = kh1_cmd_natjcmap >= 1 && kh1_cmd_natjcmap <= 7 ? kh1_cmd_natjcmap : 4;
    jc_started = 1;
    for (i = 0; i < JC_BUCKETS; i++) jc_bucket[i] = -1;
    for (i = 0; i < JC_ENTRIES; i++) jce[i].live = jce[i].inmap = 0;
    memset(jc_pool, 0, sizeof(jc_pool));
    memset(jc_plan, 0, sizeof(jc_plan));
    jc_pool[0].capacity = jc_split ? jc_capacity / 2 : jc_capacity;
    jc_pool[0].gpu.size = jc_split ? (kh1_natjc_bytes / 8 * f) & ~15u : kh1_natjc_bytes & ~15u;
    jc_pool[0].cpu.size = jc_split ? JC_CPU_QW / 8 * f : JC_CPU_QW;
    if (jc_split) {
        jc_pool[1].base = jc_pool[0].capacity;
        jc_pool[1].capacity = jc_capacity - jc_pool[0].capacity;
        jc_pool[1].gpu_base = jc_pool[0].gpu.size;
        jc_pool[1].gpu.size = (kh1_natjc_bytes & ~15u) - jc_pool[0].gpu.size;
        jc_pool[1].cpu_base = jc_pool[0].cpu.size;
        jc_pool[1].cpu.size = JC_CPU_QW - jc_pool[0].cpu.size;
    }
    kh1_cmd_natjc_used = kh1_cmd_natjc_entries = 0;
    jc_mem_was = kh1_natjc_mem;
    jc_bytes_was = kh1_natjc_bytes;
    if (kh1_cmd_jcdiag) for (i = 0; i < 3; i++) {
        __atomic_store_n(&jc_diag.gpu_bytes[i], 0, __ATOMIC_RELAXED);
        __atomic_store_n(&jc_diag.cpu_qwords[i], 0, __ATOMIC_RELAXED);
        __atomic_store_n(&jc_diag.entries[i], 0, __ATOMIC_RELAXED);
    }
}
static void jc_unmap(JcEnt *e) {
    s32 *q;
    if (!e->inmap) return;
    for (q = &jc_bucket[e->hash & (JC_BUCKETS - 1)]; *q >= 0; q = &jce[*q].next)
        if (&jce[*q] == e) {
            *q = e->next;
            break;
        }
    e->inmap = 0;
}
/* 2026-11-16 (cmdbuf.h kh1_cmd_natjcworld): the arenas emptied at a world (or room) change.  The FIFO rings take back
 * an old world's lists only as their heads come round, so a long session keeps them (the 0.8.0 run: End of the World's
 * lists still held when Traverse Town filled the arena).  Read on the recording thread at each frame's end, from
 * host/null/room.c's counters (weak: the self-tests have no room.c) */
int kh1_cmd_natjcworld = 1;
u32 kh1_cmd_natjc_resets, kh1_cmd_natjc_waits;
extern u32 kh1_room_changes __attribute__((weak));
extern s32 kh1_room_last[5] __attribute__((weak));
static u32 jcw_seen, jcw_newest;
static s32 jcw_world = -1, jcw_room = -1;
static int jcw_pending;
static void jc_place_mark(void) {
    u32 i, age = JC_KEEP;
    for (i = 0; i < JC_BUCKETS; i++) jc_bucket[i] = -1;
    for (i = 0; i < JC_ENTRIES; i++) {
        jce[i].inmap = 0;
        if (jce[i].live && jc_frame - jce[i].last < age) age = jc_frame - jce[i].last;
    }
    memset(jc_plan, 0, sizeof(jc_plan));
    jcw_newest = jc_frame - age; /* (the newest read of any entry, or JC_KEEP frames ago) */
    jcw_pending = 1;
}
static void jc_place_poll(void) {
    u32 ch;
    s32 w, rm;
    int moved;
    if (jcw_pending && jc_frame - jcw_newest >= JC_KEEP) {
        jcw_pending = 0;
        jc_reset();
        kh1_cmd_natjc_resets++;
    }
    if (!&kh1_room_changes || !&kh1_room_last) return;
    ch = __atomic_load_n(&kh1_room_changes, __ATOMIC_ACQUIRE);
    if (ch == jcw_seen) return;
    jcw_seen = ch;
    if (kh1_room_last[0] != 3) return; /* (a goto's ask: the change itself, kind 3, follows) */
    w = kh1_room_last[1];
    rm = kh1_room_last[2];
    moved = jcw_world >= 0 && (w != jcw_world || (kh1_cmd_natjcworld == 2 && rm != jcw_room));
    jcw_world = w;
    jcw_room = rm;
    if (moved && kh1_cmd_natjcworld && jc_started && !jcw_pending) jc_place_mark();
}
static u32 jc_ring_at(JcRing *g, u32 len) {
    /* Wrapped padding is charged to its following allocation until retirement.
     * A physical gap alone is not proof that the charged byte budget fits. */
    if (len > g->size - g->used) return ~0u;
    if (!g->used) g->head = g->tail = 0;
    if (g->used && g->head <= g->tail) return g->tail - g->head >= len ? g->head : ~0u;
    if (g->size - g->head >= len) return g->head;
    return g->tail >= len && g->size - g->head <= g->size - g->used - len ? 0 : ~0u;
}
void kh1_cmd_jcworld_state(u32 *frame, s32 *world, u32 *seen, int *pending) {
    *frame = jc_frame;
    *world = jcw_world;
    *seen = jcw_seen;
    *pending = jcw_pending;
}
static int jc_free_oldest(JcPool *pool) {
    JcEnt *e = &jce[pool->base + pool->head];
    jc_unmap(e);
    if (jc_frame - e->last < JC_KEEP) return 0; /* (still read by a frame in flight: out of the lookup only, for now) */
    if (kh1_cmd_jcdiag) {
        __atomic_fetch_sub(&jc_diag.gpu_bytes[e->kind], e->glen, __ATOMIC_RELAXED);
        __atomic_fetch_sub(&jc_diag.cpu_qwords[e->kind], e->clen, __ATOMIC_RELAXED);
        __atomic_fetch_sub(&jc_diag.entries[e->kind], 1, __ATOMIC_RELAXED);
    }
    e->live = 0;
    if (pool->scout) { /* (natjcahead: it was out of the lookup ahead of its turn) */
        pool->scout--;
        pool->sg -= e->glen;
    }
    pool->head = (pool->head + 1) & (pool->capacity - 1);
    pool->n--;
    pool->gpu.used -= e->glen;
    pool->cpu.used -= e->clen;
    if (pool->n) {
        pool->gpu.tail = jce[pool->base + pool->head].goff - pool->gpu_base;
        pool->cpu.tail = jce[pool->base + pool->head].coff - pool->cpu_base;
    }
    return 1;
}
/* 2026-11-17 (cmdbuf.h kh1_cmd_natjcahead, docs/natjc-pool0-ahead.md): when an allocation in pool 0 does not fit, the
 * entries next in line are taken out of the lookup together, a margin of GPU bytes ahead of the head (N / 16 of the
 * pool), so they age in parallel and are freed once JC_KEEP frames old; a hot one is made
 * again at the tail by its op (one rebuild) and the old copy is freed JC_KEEP frames later.  Without it the head alone
 * leaves the lookup when an allocation needs it, every allocation waits JC_KEEP frames for it, and the next head (as
 * hot) blocks again: with the First District's ~1,100 hot entries the ring moved about one entry every JC_KEEP frames */
int kh1_cmd_natjcahead = 4;
u32 kh1_cmd_natjc_ahead, kh1_cmd_natjc_aheadfreed;
static int jc_ahead_on(const JcPool *pool) {
    return pool == &jc_pool[0] && kh1_cmd_natjcahead > 0 && kh1_cmd_natjcahead <= 8;
}
static void jc_ahead_free(JcPool *pool) { /* the entries out of the lookup ahead that aged: freed */
    while (pool->scout && jc_frame - jce[pool->base + pool->head].last >= JC_KEEP) {
        jc_free_oldest(pool);
        kh1_cmd_natjc_aheadfreed++;
    }
}
static void jc_ahead(JcPool *pool) { /* an allocation does not fit: a margin ahead of the head out of the lookup */
    u32 m = (pool->gpu.size >> 4) * (u32)kh1_cmd_natjcahead, k;
    while (pool->sg < m && pool->scout < pool->n) {
        JcEnt *e = &jce[pool->base + ((pool->head + pool->scout) & (pool->capacity - 1))];
        k = e->inmap;
        jc_unmap(e);
        if (k) kh1_cmd_natjc_ahead++;
        pool->sg += e->glen;
        pool->scout++;
    }
}
static JcEnt *jc_alloc(u32 glen, u32 clen, u32 kind) {
    u32 g, c;
    JcPool *pool = &jc_pool[jc_split && kind == 2];
    JcEnt *e;
    if (kh1_cmd_jcdiag) __atomic_fetch_add(&jc_diag.attempts[kind], 1, __ATOMIC_RELAXED);
    if (jc_ahead_on(pool)) jc_ahead_free(pool);
    for (;;) {
        g = jc_ring_at(&pool->gpu, glen);
        c = jc_ring_at(&pool->cpu, clen);
        if (g != ~0u && c != ~0u && pool->n < pool->capacity) break;
        if (jc_ahead_on(pool)) jc_ahead(pool); /* (natjcahead: before the head is waited for) */
        if (!pool->n || !jc_free_oldest(pool)) { jc_diag_failed(pool, kind, glen, clen, g, c); return 0; }
    }
    e = &jce[pool->base + ((pool->head + pool->n) & (pool->capacity - 1))];
    pool->n++;
    e->glen = (g == 0 && pool->gpu.head ? pool->gpu.size - pool->gpu.head : 0) + glen;
    e->clen = (c == 0 && pool->cpu.head ? pool->cpu.size - pool->cpu.head : 0) + clen;
    pool->gpu.used += e->glen;
    pool->cpu.used += e->clen;
    e->goff = pool->gpu_base + g;
    e->coff = pool->cpu_base + c;
    pool->gpu.head = g + glen;
    pool->cpu.head = c + clen;
    if (pool->n == 1) {
        pool->gpu.tail = g;
        pool->cpu.tail = c;
    }
    e->live = 1;
    e->kind = (u8)kind;
    e->inmap = 0;
    if (!++jc_gen) jc_gen = 1;
    e->gen = jc_gen;
    if (kh1_cmd_jcdiag) {
        __atomic_fetch_add(&jc_diag.success[kind], 1, __ATOMIC_RELAXED);
        __atomic_fetch_add(&jc_diag.gpu_bytes[kind], e->glen, __ATOMIC_RELAXED);
        __atomic_fetch_add(&jc_diag.cpu_qwords[kind], e->clen, __ATOMIC_RELAXED);
        __atomic_fetch_add(&jc_diag.entries[kind], 1, __ATOMIC_RELAXED);
    }
    return e;
}
/* #250 (natdraw.c kh1_natvb_page_epoch_rec): the host's threaded runs with its sync on read the counts the game thread
 * handed over in the GS queue's order, the counts as of the records being recorded; the Vita (no hook: _rec() 0) and
 * KH1_HOST_NATEPOCH=0 read the live counts.  Weak: the tests that link cmdbuf.c without natdraw.c read the live ones */
extern u32 kh1_natvb_page_epoch_rec[KH1_NATVB_PAGES] __attribute__((weak));
int kh1_natvb_epoch_rec(void) __attribute__((weak));
static u32 jc_psum(u64 pages) {
    u32 sum = 0;
    if (kh1_natvb_epoch_rec && kh1_natvb_epoch_rec()) {
        while (pages) {
            sum += kh1_natvb_page_epoch_rec[__builtin_ctzll(pages)];
            pages &= pages - 1;
        }
        return sum;
    }
    while (pages) {
        sum += kh1_natvb_page_epoch[__builtin_ctzll(pages)];
        pages &= pages - 1;
    }
    return sum;
}
/* a record's pass list: its count and indices (pass 0 the culled list, 1 the double-sided one after it) */
#define JC_CNT(q, pass) ((pass) ? KH1_NAT_VB0_ND((q)[6]) : KH1_NAT_VB0_NC((q)[6]))
#define JC_XI(q, pass) ((const u16 *)(unsigned long)(q)[5] + ((pass) ? KH1_NAT_VB0_NC((q)[6]) : 0))
/* the op's records as before (pipes.c's loop over stubs): each one's draw joined to the one before while it can */
static void jc_plain(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const u32 *const *rec, u32 from, u32 to,
                     u32 pass, const f32 *mats, u32 nmat, u32 cull, u32 skin, u32 after, u32 *draws, u32 *tris) {
    u32 i;
    for (i = from; i < to; i++) {
        const u32 *q = rec[i];
        u32 cnt = JC_CNT(q, pass);
        if (!cnt) continue;
        r->in_same = (u8)(after && r->ncmd == after);
        after = kh1_cmd_native_vbs(r, d, p, (const void *)(unsigned long)q[4], JC_XI(q, pass), cnt, mats, nmat, 0, cull, q[7],
                                   skin) ? r->ncmd : 0;
        r->in_same = 0;
        ++*draws;
        *tris += cnt / 3;
    }
}
static u32 jc_plan_slot(const u32 *const *rec, u32 n) {
    return ((rec[0][4] >> 4) ^ (n * 2654435761u)) & (JCP_SLOTS - 1);
}
static int jc_records_same(const JcEnt *e, const u32 *const *rec, u32 n) {
    u32 i;
    if (!e->live || !e->inmap || e->kind || e->nrec != n) return 0;
    for (i = 0; i < n; i++) {
        const u32 *w = jc_cpu[e->coff + i];
        if (w[0] != rec[i][3] || w[1] != rec[i][4] || w[2] != rec[i][5] || w[3] != rec[i][6]) return 0;
    }
    return 1;
}
/* 2026-12-03 (natra-4, docs/native-renderer-a.md "natjc by the run's id"; config natjcrid=, host KH1_HOST_NATJCRID; 1 the
 * default, 0 off, 2 the check mode): a map form payload whose header names its run (natmap.c nm_rid: the list of the
 * room's stubs it draws, exact within a room; pipes.c hands it on as kh1_cmd_jc_rid, with the run's last sequence
 * number) finds its kept list by that id: no hash of the records, no compare with the kept copy, and none of the
 * payload's records read (they were written on the game's core: each a cache miss here).  The records' words natjc
 * reads (3-6) are its kept copy's (jc_cpu), the sequence numbers the payload's (consecutive: the last one less the
 * distance).  Taken only while the entry is the one the id was kept for (its gen), live and of n records, and its
 * pages' sum stands (natvb's pages not freed since).  The check mode looks the run up the old way too and compares
 * the entry and every record's words 3-7.  Counted: [0] found by the id, [1] ids kept, [2] compared, [3] differing */
int kh1_cmd_natjcrid = 1;
u32 kh1_cmd_jc_rid, kh1_cmd_jc_rid_last;
u32 kh1_cmd_jcrid_n[4];
#define JCR_SLOTS 16384u
static struct { u32 rid, ent, gen; } jcr_tab[JCR_SLOTS];
static u32 jcr_slot(u32 rid) { return (rid * 2654435761u) >> 18 & (JCR_SLOTS - 1); }
static JcEnt *jcr_find(u32 rid, u32 n) {
    u32 k = jcr_slot(rid);
    JcEnt *e;
    if (jcr_tab[k].rid != rid || jcr_tab[k].ent >= JC_ENTRIES) return 0;
    e = &jce[jcr_tab[k].ent];
    return e->gen == jcr_tab[k].gen && e->live && e->inmap && !e->kind && e->nrec == n ? e : 0;
}
static JcEnt *jc_plan_find(const u32 *const *rec, u32 n) {
    JcPlanHint *h = &jc_plan[jc_plan_slot(rec, n)];
    JcEnt *e = &jce[h->ent];
    return h->gen && e->gen == h->gen && jc_records_same(e, rec, n) ? e : 0;
}
/* 2026-12-06 (natra-6, docs/native-renderer-a.md "natjc's chunks by their span"; config natjcspan=, host KH1_HOST_NATJCSPAN;
 * 1 the default, 0 off): natjc cut an op's runs into chunks (one draw each) wherever a run's entry lay before the
 * chunk's first run's, since the list's indices counted from that first entry.  Now a chunk's indices count from its
 * lowest entry (the base, its run kept in the chunk's word 1's high half: JC_BASE), and a run starts a new chunk only
 * when the chunk's entries would span VB_JOIN_SPAN vertices or more (every index still below 65,536) or its indices
 * VB_JOIN_MAX_I: the same runs in the same order in fewer draws.  0.0.258 in Deep Jungle (5:5): ~18,000 chunks a window
 * for ~11,900 map ops, the fogged mesh A's ~30 texture groups a picture drawn in several draws each.  Counted: [0]
 * chunks made, [1] of them cut by the span or the size (the rest are an op's first) */
int kh1_cmd_natjcspan = 1;
u32 kh1_cmd_jcspan_n[2];
#define JC_NR(c) ((c)[1] & 0xFFFFu)
#define JC_BASE(c) ((c)[1] >> 16)
/* natra-9 atfree (its comment below native()) */
int kh1_cmd_atfree = 1;
u32 kh1_cmd_atfree_n[10];
static int atf_took; /* (native()'s last draw was taken: natjc counts its chunk's indices) */
static int atf_chk;  /* (check mode: native()'s last draw compared, natmap's range atf_vlo .. atf_vhi) */
static u32 atf_vlo, atf_vhi;
int kh1_natmap_valpha(const void *xv, u32 *vmin, u32 *vmax) __attribute__((weak));
static int atf_jc;           /* (natjc: 1 its chunk's runs' vertex range atf_jlo .. atf_jhi, 2 a run's not known) */
static u32 atf_jlo, atf_jhi;
static void atf_check_run(const void *xv, const u16 *xi, u32 n, u32 vlo, u32 vhi);
static u32 atf_frames;         /* (#470: frames recorded, kh1_cmd_reset_frame's count) */
int kh1_cmd_atfstat;           /* (#470, its comment below native()) */
extern double kh1_cmd_atfstat_a[7][4];
static double atfstat_area(const void *xv, const u16 *xi, const u32 *xj, u32 n, const f32 *mats, u32 nmat, u32 home, u32 cull,
                        u32 skin);
/* 2026-12-17 (natshort, 0.4.38; pipes.c sr_fix): 1 when kh1_cmd_native_jc, called next for a map form payload of run
 * rid (n records, its last sequence number last, one segment), takes the run by its id (natra-4's branch below) and so
 * reads none of its records: the same tests, nothing changed */
const u32 *(*kh1_cmd_jc_recs)(void); /* (natshort: set by pipes.c; the records of a payload handed over without them) */
int kh1_cmd_jc_rid_ok(u32 rid, u32 n, u32 last) {
    JcEnt *er;
    if (!kh1_cmd_natjc || !kh1_natjc_mem || !kh1_natjc_bytes || !kh1_cmd_natvbjoin || !kh1_cmd_natvbrel || !kh1_natvb_mem)
        return 0;
    if (jc_mem_was != kh1_natjc_mem || jc_bytes_was != kh1_natjc_bytes || jcw_pending) return 0;
    if (kh1_cmd_natjcrid != 1 || !rid || !n || n > JC_MAX_REC || last < n) return 0;
    er = jcr_find(rid, n);
    return er && jc_psum(er->pages) == er->psum;
}
int kh1_cmd_native_jc(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const u32 *const *sp, const u32 *sn,
                      u32 nsg, const f32 *mats, u32 nmat, u32 cull0, u32 cull1, u32 skin, u32 *draws, u32 *tris) {
    static const u32 *rec[JC_MAX_REC];
    static u32 ch[2][JC_MAX_REC][4], tmp[VB_JOIN_MAX_I / 4];
    static u32 vq[JC_MAX_REC][8]; /* (natra-4: the records' words from the kept copy) */
    JcEnt *er = 0;
    int ridhit = 0;
    u32 n = 0, s, i, k, pass, h = 0x811C9DC5u ^ skin, vs = sk_stride(skin), nch[2], total = 0;
    const u8 *mem = kh1_natvb_mem;
    s32 x;
    JcEnt *e = 0;
    int plan_hit = 0;
    u32 lk = skin ? 1 : 0, lt0 = kh1_cmd_jclook && kh1_vu1_clock && !(++jclook_smp & 7) ? kh1_vu1_clock() : 0;
    if (!kh1_cmd_natjc || !kh1_natjc_mem || !kh1_natjc_bytes || !kh1_cmd_natvbjoin || !kh1_cmd_natvbrel || !mem) return 0;
    if (jc_mem_was != kh1_natjc_mem || jc_bytes_was != kh1_natjc_bytes) jc_reset();
    if (jcw_pending) { /* (the arenas are being emptied: drawn as with natjc off) */
        kh1_cmd_natjc_waits++;
        return 0;
    }
    if (kh1_cmd_natjcrid && kh1_cmd_jc_rid && nsg == 1 && sn[0] && sn[0] <= JC_MAX_REC &&
        kh1_cmd_jc_rid_last >= sn[0] && (er = jcr_find(kh1_cmd_jc_rid, sn[0])) != 0 && kh1_cmd_natjcrid == 1 &&
        jc_psum(er->pages) == er->psum) { /* (natra-4: the run found by its id) */
        n = sn[0];
        for (i = 0; i < n; i++) {
            const u32 *w = jc_cpu[er->coff + i];
            vq[i][3] = w[0];
            vq[i][4] = w[1];
            vq[i][5] = w[2];
            vq[i][6] = w[3];
            vq[i][7] = kh1_cmd_jc_rid_last - (n - 1 - i);
            rec[i] = vq[i];
        }
        e = er;
        h = er->hash;
        ridhit = 1;
        kh1_cmd_natjc_ops++;
        kh1_cmd_jcrid_n[0]++;
        goto rid_hit;
    }
    for (s = 0; s < nsg; s++) {
        const u32 *q = sp[s];
        for (i = 0; i < sn[s]; i++, q += 8) {
            if (!(q[3] & KH1_NAT_VB) || n == JC_MAX_REC) return 0;
            rec[n++] = q;
            if (!kh1_cmd_jcplan || skin) {
                h = (h ^ q[3]) * 0x01000193u;
                h = (h ^ q[4]) * 0x9E3779B1u;
                h = (h ^ q[5]) * 0x85EBCA6Bu;
                h = (h ^ q[6]) * 0xC2B2AE35u;
            }
        }
    }
    if (!n) return 0;
    kh1_cmd_natjc_ops++;
    if (kh1_cmd_jcplan && !skin) e = jc_plan_find(rec, n);
    if (!e) {
        if (kh1_cmd_jcplan && !skin) kh1_cmd_jcplan_misses++;
        if (kh1_cmd_jcplan && !skin) for (i = 0; i < n; i++) {
            const u32 *q = rec[i];
            h = (h ^ q[3]) * 0x01000193u;
            h = (h ^ q[4]) * 0x9E3779B1u;
            h = (h ^ q[5]) * 0x85EBCA6Bu;
            h = (h ^ q[6]) * 0xC2B2AE35u;
        }
        h ^= h >> 15;
        for (x = jc_bucket[h & (JC_BUCKETS - 1)]; x >= 0; x = jce[x].next) {
            JcEnt *c = &jce[x];
            if (c->hash == h && jc_records_same(c, rec, n)) { e = c; break; }
        }
    } else {
        /* Needed if page invalidation below forces rebuilding this descriptor. */
        h = e->hash;
        plan_hit = 1;
    }
    if (kh1_cmd_jclook) {
        kh1_cmd_jclook_ops[lk]++;
        kh1_cmd_jclook_recs[lk] += n;
    }
    if (lt0) kh1_cmd_jclook_us[lk] += (kh1_vu1_clock() - lt0) * 8;
    if (er && kh1_cmd_natjcrid == 2) { /* (natra-4's check mode: the id's entry against the lookup's, the records' words) */
        kh1_cmd_jcrid_n[2]++;
        if (er != e) kh1_cmd_jcrid_n[3]++;
        else
            for (i = 0; i < n; i++) {
                const u32 *w = jc_cpu[er->coff + i];
                if (w[0] != rec[i][3] || w[1] != rec[i][4] || w[2] != rec[i][5] || w[3] != rec[i][6] ||
                    rec[i][7] != kh1_cmd_jc_rid_last - (n - 1 - i)) {
                    kh1_cmd_jcrid_n[3]++;
                    break;
                }
            }
    }
    if (e && jc_psum(e->pages) != e->psum) { /* an entry its records name was freed since: its memory may be another's */
        jc_unmap(e);
        kh1_cmd_natjc_stale++;
        e = 0;
    }
rid_hit:
    if (e) {
        if (plan_hit) {
            kh1_cmd_jcplan_hits++;
            kh1_cmd_jcplan_records += n;
        }
        kh1_cmd_natjc_hits++;
        nch[0] = e->nch[0];
        nch[1] = e->nch[1];
        for (pass = k = 0; pass < 2; pass++)
            for (i = 0; i < nch[pass]; i++, k++) memcpy(ch[pass][i], jc_cpu[e->coff + n + k], 16);
    } else {
        /* the draws the record loop would make: a run joins the draw before unless its entry is before the draw's first
         * or too far after it (cmdbuf.c vb_join's natvbrel rule), or the draw is full */
        u64 pages = 0;
        u32 psz = kh1_natvb_bytes / KH1_NATVB_PAGES, glen, clen, at;
        for (pass = 0; pass < 2; pass++) {
            const u8 *xv0 = 0, *lo = 0, *hi = 0;
            nch[pass] = 0;
            for (i = 0; i < n; i++) {
                const u32 *q = rec[i];
                const u8 *xv = (const u8 *)(unsigned long)q[4];
                u32 cnt = JC_CNT(q, pass), *c;
                int cut;
                if (!cnt) continue;
                c = nch[pass] ? ch[pass][nch[pass] - 1] : 0;
                if (!xv0) cut = 1;
                else if (kh1_cmd_natjcspan) { /* (natra-6: the chunk's entries' span, whichever comes first) */
                    const u8 *l2 = xv < lo ? xv : lo, *h2 = xv > hi ? xv : hi;
                    cut = (u32)(h2 - l2) / vs >= VB_JOIN_SPAN || c[2] + cnt > VB_JOIN_MAX_I || i - c[0] > 0xFFFFu;
                    if (!cut) {
                        if (xv < lo) c[1] = (c[1] & 0xFFFFu) | (i - c[0]) << 16;
                        lo = l2;
                        hi = h2;
                    }
                } else
                    cut = xv < xv0 || (u32)(xv - xv0) / vs >= VB_JOIN_SPAN || c[2] + cnt > VB_JOIN_MAX_I;
                if (cut) {
                    if (xv0) kh1_cmd_jcspan_n[1]++;
                    kh1_cmd_jcspan_n[0]++;
                    c = ch[pass][nch[pass]++];
                    c[0] = i;
                    c[1] = c[2] = 0;
                    xv0 = lo = hi = xv;
                }
                c[1]++;
                c[2] += cnt;
            }
            for (i = 0; i < nch[pass]; i++) {
                ch[pass][i][3] = total * 4;
                total += ch[pass][i][2];
            }
        }
        if (!psz) return 0;
        for (i = 0; i < n; i++) {
            const u32 *q = rec[i];
            u32 lo = (u32)((const u8 *)(unsigned long)q[4] - mem) / psz,
                hi = (u32)((const u8 *)(unsigned long)q[5] + (KH1_NAT_VB0_NC(q[6]) + KH1_NAT_VB0_ND(q[6])) * 2 - 1 - mem) / psz;
            if ((const u8 *)(unsigned long)q[4] < mem || hi >= KH1_NATVB_PAGES) return 0;
            for (; lo <= hi; lo++) pages |= 1ull << lo;
        }
        glen = (total * 4 + 15) & ~15u;
        clen = n + nch[0] + nch[1];
        if (!glen || !(e = jc_alloc(glen, clen, 0))) {
            kh1_cmd_natjc_noroom++;
            return 0;
        }
        e->hash = h;
        e->kind = 0;
        e->nrec = n;
        e->nch[0] = nch[0];
        e->nch[1] = nch[1];
        e->pages = pages;
        e->psum = jc_psum(pages);
        for (i = 0; i < n; i++) {
            jc_cpu[e->coff + i][0] = rec[i][3];
            jc_cpu[e->coff + i][1] = rec[i][4];
            jc_cpu[e->coff + i][2] = rec[i][5];
            jc_cpu[e->coff + i][3] = rec[i][6];
        }
        for (pass = k = 0; pass < 2; pass++)
            for (i = 0; i < nch[pass]; i++, k++) {
                u32 *c = ch[pass][i], j, left = JC_NR(c);
                const u8 *xv0 = (const u8 *)(unsigned long)rec[c[0] + JC_BASE(c)][4]; /* (natra-6: the chunk's base) */
                u32 *o = (u32 *)(void *)(kh1_natjc_mem + e->goff + c[3]);
                c[3] += e->goff;
                memcpy(jc_cpu[e->coff + n + k], c, 16);
                for (j = c[0], at = 0; left; j++) {
                    u32 cnt = JC_CNT(rec[j], pass);
                    if (!cnt) continue;
                    vb_index32(o + at, JC_XI(rec[j], pass), cnt, (u32)((const u8 *)(unsigned long)rec[j][4] - xv0) / vs);
                    at += cnt;
                    left--;
                }
            }
        e->next = jc_bucket[h & (JC_BUCKETS - 1)];
        jc_bucket[h & (JC_BUCKETS - 1)] = (s32)(e - jce);
        e->inmap = 1;
        kh1_cmd_natjc_made++;
    }
    if (kh1_cmd_jcplan && !skin) {
        JcPlanHint *hint = &jc_plan[jc_plan_slot(rec, n)];
        hint->ent = (u32)(e - jce);
        hint->gen = e->gen;
    }
    if (kh1_cmd_natjcrid && kh1_cmd_jc_rid && nsg == 1 && !ridhit) { /* (natra-4: the id kept for the entry) */
        u32 k2 = jcr_slot(kh1_cmd_jc_rid);
        jcr_tab[k2].rid = kh1_cmd_jc_rid;
        jcr_tab[k2].ent = (u32)(e - jce);
        jcr_tab[k2].gen = e->gen;
        kh1_cmd_jcrid_n[1]++;
    }
    if (kh1_cmd_mark) kh1_cmd_mark(1); /* (natra-3: natjc's lookup timed as part 1, the listing's, which this path has none of) */
    e->last = jc_frame;
    kh1_cmd_natjc_used = jc_pool[0].gpu.used + jc_pool[1].gpu.used;
    kh1_cmd_natjc_entries = jc_pool[0].n + jc_pool[1].n;
    for (pass = 0; pass < 2; pass++) {
        u32 cull = pass ? cull1 : cull0;
        for (i = 0; i < nch[pass]; i++) {
            const u32 *c = ch[pass][i], *q = rec[c[0]];
            u32 j, left, seq = 0, cnt = JC_CNT(q, pass), end;
            int ok;
            KH1Cmd *cm;
            for (j = c[0], left = JC_NR(c); left; j++) /* the draw's last sequence number (r->xseq: natvb's entries in use) */
                if (JC_CNT(rec[j], pass)) {
                    if ((s32)(rec[j][7] - seq) > 0 || !seq) seq = rec[j][7];
                    left--;
                }
            end = j;
            r->in_same = 0;
            jc_own_now = kh1_cmd_natjcown; /* (natra-5: the chunk's first run a draw of its own) */
            if (kh1_cmd_atfree && skin == 4 && kh1_natmap_valpha) { /* (natra-9 atfree: the range of all its runs) */
                u32 l2, h2;
                atf_jc = 1;
                atf_jlo = 255;
                atf_jhi = 0;
                for (j = c[0], left = JC_NR(c); left; j++)
                    if (JC_CNT(rec[j], pass)) {
                        if (!kh1_natmap_valpha((const void *)(unsigned long)rec[j][4], &l2, &h2)) {
                            atf_jc = 2;
                            break;
                        }
                        if (l2 < atf_jlo) atf_jlo = l2;
                        if (h2 > atf_jhi) atf_jhi = h2;
                        left--;
                    }
            }
            ok = kh1_cmd_native_vbs(r, d, p, (const void *)(unsigned long)q[4], JC_XI(q, pass), cnt, mats, nmat, 0, cull, seq,
                                    skin);
            jc_own_now = 0;
            atf_jc = 0;
            kh1_cmd_jcown_n[0]++;
            if (!ok || r->cur < 0 || (u32)r->cur + 1 != r->ncmd || (cm = &r->cmd[r->cur])->xi32 || cm->xi != JC_XI(q, pass) ||
                cm->xv != (const KH1GpuVert *)(unsigned long)q[4] || cm->nv != cnt || cm->prims != 1) {
                /* (no command made, or not a cached draw of its own: the wide view's sampled target): as before */
                ++*draws;
                *tris += cnt / 3;
                kh1_cmd_jcown_n[1]++;
                kh1_cmd_jcown_n[2] += JC_NR(c);
                if (ridhit) { /* (natra-4: the payload's own records for the plain way, read as before) */
                    u32 j2;
                    const u32 *b = kh1_cmd_jc_recs ? kh1_cmd_jc_recs() : 0; /* (natshort: rebuilt when it had none) */
                    if (!b) b = sp[0];
                    for (j2 = 0; j2 < n; j2++) rec[j2] = b + j2 * 8;
                    ridhit = 0;
                }
                jc_plain(r, d, p, rec, c[0] + 1, end, pass, mats, nmat, cull, skin, ok ? r->ncmd : 0, draws, tris);
                continue;
            }
            cm->xi32 = 2;
            cm->xkeep = KH1_KEEP_JC;
            cm->xspan = 0; /* (#214) */
            cm->xi = 0;
            cm->xoff = c[3];
            cm->nv = c[2];
            cm->prims = JC_NR(c);
            cm->xv = (const KH1GpuVert *)(unsigned long)rec[c[0] + JC_BASE(c)][4]; /* (natra-6: the list counts from it) */
            if (atf_took) kh1_cmd_atfree_n[1] += c[2] - cnt; /* (natra-9 atfree: the chunk's other runs, in its state) */
            if (kh1_cmd_atfstat) /* (#470: the chunk's other runs' area) */
                for (j = c[0] + 1, left = JC_NR(c) - 1; left; j++)
                    if (JC_CNT(rec[j], pass)) {
                        kh1_cmd_atfstat_a[skin][0] += atfstat_area((const void *)(unsigned long)rec[j][4], JC_XI(rec[j], pass),
                                                                   0, JC_CNT(rec[j], pass), mats, nmat, 0, cull, skin);
                        left--;
                    }
            if (atf_chk)
                for (j = c[0] + 1, left = JC_NR(c) - 1; left; j++)
                    if (JC_CNT(rec[j], pass)) {
                        atf_check_run((const void *)(unsigned long)rec[j][4], JC_XI(rec[j], pass), JC_CNT(rec[j], pass),
                                      atf_vlo, atf_vhi);
                        left--;
                    }
            *draws += JC_NR(c);
            *tris += c[2] / 3;
            kh1_cmd_natjc_runs += JC_NR(c);
            if (kh1_cmd_natjc == 2) { /* check mode: the list the joins would write */
                const u8 *xv0 = (const u8 *)(unsigned long)rec[c[0] + JC_BASE(c)][4];
                u32 at = 0;
                if (c[2] > sizeof tmp / 4) continue;
                for (j = c[0], left = JC_NR(c); left; j++) {
                    u32 n2 = JC_CNT(rec[j], pass);
                    if (!n2) continue;
                    vb_index32(tmp + at, JC_XI(rec[j], pass), n2, (u32)((const u8 *)(unsigned long)rec[j][4] - xv0) / vs);
                    at += n2;
                    left--;
                }
                if (memcmp(tmp, kh1_natjc_mem + c[3], c[2] * 4)) kh1_cmd_natjc_bad++;
            }
        }
    }
    return 1;
}

/* ---- 0.0.63: renderer B's joined draws kept (natjcb; config natjcb=, host KH1_HOST_NATJCB; docs/native-plan.md
 * "Item A, fifth").  0.0.62's landscape: the GPU thread's joins ~250 ms a window, nearly all renderer B's runs now (the
 * map's ops draw from natjc's lists): each joined run's indices widened into the ring, ~25 MB a window written into GPU
 * memory at ~200 MB/s.  A draw that starts with a cached run looks up a kept list of runs that started with it; while
 * the runs that join it are that list's next ones, nothing is written (their matrices go into the uniform ring as
 * before); at the draw's end (the next command, the frame's end) a whole match draws from the list, anything else has
 * its indices written into the ring as the joins would have, and a draw of 2 runs or more not kept is kept for the next
 * frame.  The lists live in natjc's memory and rings, entries of kind 1, and go stale the same way (natvb's pages) */
int kh1_cmd_natjcb = 1;
u32 kh1_cmd_natjcb_hits, kh1_cmd_natjcb_runs, kh1_cmd_natjcb_made, kh1_cmd_natjcb_diverged, kh1_cmd_natjcb_short,
    kh1_cmd_natjcb_bad, kh1_cmd_natjcb_noroom;
#define JB_RUNS 512u
typedef struct {
    const u8 *xv;
    const u16 *xi;
    u32 n, hs; /* hs: home | skin << 8 */
} JbRun;
static struct {
    const KH1CmdRec *r;
    s32 cmd;        /* the draw followed (its index in r->cmd), -1 none */
    u32 nr, full;   /* its runs so far (full: more than JB_RUNS) */
    JbRun run[JB_RUNS];
    JcEnt *cand;    /* the kept list it matches so far, 0 none */
    u32 pos;        /* runs of it matched */
    int virt;       /* 1: runs past the first joined with no indices written (the candidate's) */
} jb = { 0, -1 };
static u32 jb_hash(const JbRun *u) {
    u32 h = 0x9E3779B1u ^ u->hs;
    h = (h ^ (u32)(unsigned long)u->xv) * 0x01000193u;
    h = (h ^ (u32)(unsigned long)u->xi) * 0x85EBCA6Bu;
    h = (h ^ u->n) * 0xC2B2AE35u;
    return (h ^ h >> 15) ^ 0x5A5A0001u;
}
static int jb_same(const u32 *q, const JbRun *u) {
    return q[0] == (u32)(unsigned long)u->xv && q[1] == (u32)(unsigned long)u->xi && q[2] == u->n && q[3] == u->hs;
}
static void jb_drop(const KH1CmdRec *r) {
    if (jb.r == r) jb.cmd = -1;
}
static void jb_open(KH1CmdRec *r, const KH1Cmd *c, u32 home, u32 skin) {
    JbRun *u = &jb.run[0];
    s32 x;
    u32 h;
    jb.cmd = -1;
    if (!kh1_cmd_natjcb || !kh1_natjc_mem || !kh1_natjc_bytes || !kh1_cmd_natvbrel || !kh1_natvb_mem) return;
    if (jc_mem_was != kh1_natjc_mem || jc_bytes_was != kh1_natjc_bytes) jc_reset();
    if (jcw_pending) return; /* (2026-11-16: kh1_cmd_natjcworld) */
    jb.r = r;
    jb.cmd = (s32)(c - r->cmd);
    jb.nr = 1;
    jb.full = 0;
    jb.cand = 0;
    jb.pos = 1;
    jb.virt = 0;
    u->xv = (const u8 *)c->xv;
    u->xi = c->xi;
    u->n = c->nv;
    u->hs = home | skin << 8;
    h = jb_hash(u);
    for (x = jc_bucket[h & (JC_BUCKETS - 1)]; x >= 0; x = jce[x].next) {
        JcEnt *e = &jce[x];
        if (e->hash != h || e->kind != 1 || !jb_same(jc_cpu[e->coff], u)) continue;
        if (jc_psum(e->pages) != e->psum) { /* an entry its runs name was freed since */
            jc_unmap(e);
            kh1_cmd_natjc_stale++;
            break;
        }
        jb.cand = e;
        e->last = jc_frame; /* (not freed while the draw follows it: a list is freed 4 frames after its last use) */
        break;
    }
}
static int jb_next(const KH1CmdRec *r, const KH1Cmd *c, const KH1GpuVert *xv, const u16 *xi, u32 n, u32 home, u32 skin) {
    JbRun u;
    if (jb.cmd < 0 || jb.r != r || &r->cmd[jb.cmd] != c || !jb.cand || jb.pos != jb.nr || jb.pos >= jb.cand->nrec ||
        (c->xi32 && !jb.virt))
        return 0;
    u.xv = (const u8 *)xv;
    u.xi = xi;
    u.n = n;
    u.hs = home | skin << 8;
    if (!jb_same(jc_cpu[jb.cand->coff + jb.pos], &u)) {
        kh1_cmd_natjcb_diverged++;
        jb.cand = 0;
        return 0;
    }
    jb.run[jb.nr++] = u; /* (pos < nrec <= JB_RUNS) */
    jb.pos++;
    jb.virt = 1;
    return 1;
}
static int jb_virtual(const KH1CmdRec *r, const KH1Cmd *c) {
    return jb.cmd >= 0 && jb.r == r && &r->cmd[jb.cmd] == c && jb.virt;
}
/* the runs followed so far written into the ring as the joins write them (contiguous, at a vertex boundary) */
static void jb_materialize(KH1CmdRec *r, KH1Cmd *c) {
    u32 i, at = 0, vs, *o;
    jb.virt = 0;
    jb.cand = 0;
    if (c->nv * 4u + 32u > r->vring.slot - r->vring.head ||
        !(o = (u32 *)kh1_ring_alloc(&r->vring, c->nv * 4u, (u32)sizeof(KH1GpuVert)))) {
        c->lost = 1;
        kh1_cmd_natjcb_noroom++;
        return;
    }
    vs = sk_stride(jb.run[0].hs >> 8);
    for (i = 0; i < jb.nr; i++) {
        vb_index32(o + at, jb.run[i].xi, jb.run[i].n, (u32)(jb.run[i].xv - jb.run[0].xv) / vs);
        at += jb.run[i].n;
    }
    c->v0 = (u32)((u8 *)o - (r->vring.base + r->vring.cur * r->vring.slot)) / (u32)sizeof(KH1GpuVert);
    c->xi = 0;
    c->xi32 = 1;
}
static void jb_note(const KH1CmdRec *r, const KH1Cmd *c, const KH1GpuVert *xv, const u16 *xi, u32 n, u32 home, u32 skin) {
    JbRun *u;
    if (jb.cmd < 0 || jb.r != r || &r->cmd[jb.cmd] != c) return;
    if (jb.nr == JB_RUNS) {
        jb.full = 1;
        return;
    }
    u = &jb.run[jb.nr++];
    u->xv = (const u8 *)xv;
    u->xi = xi;
    u->n = n;
    u->hs = home | skin << 8;
}
/* the followed draw is done: a whole match draws from its list; a partial one is written as the joins would; a joined
 * draw not kept is kept */
static void jb_close(KH1CmdRec *r) {
    KH1Cmd *c;
    JcEnt *e;
    u32 i, total = 0, psz, vs, at, h, *o;
    u64 pages = 0;
    const u8 *mem = kh1_natvb_mem;
    if (jb.cmd < 0 || jb.r != r) return;
    c = &r->cmd[jb.cmd];
    jb.cmd = -1;
    if (c->kind != KH1_CMD_DRAW || c->xi32 == 2) return; /* (natjc's map op took it) */
    if (jb.virt) {
        if (jb.cand && jb.pos == jb.cand->nrec) {
            c->xi32 = 2;
            c->xkeep = KH1_KEEP_JCB;
            c->xspan = 0; /* (#214) */
            c->xi = 0;
            c->xoff = jb.cand->goff;
            jb.cand->last = jc_frame;
            kh1_cmd_natjcb_hits++;
            kh1_cmd_natjcb_runs += jb.nr;
            if (kh1_cmd_natjcb == 2) { /* check mode: the list against the runs' indices widened now */
                static u32 tmp[3072];
                vs = sk_stride(jb.run[0].hs >> 8);
                for (i = at = 0; i < jb.nr; at += jb.run[i++].n) {
                    if (jb.run[i].n > 3072) continue;
                    vb_index32(tmp, jb.run[i].xi, jb.run[i].n, (u32)(jb.run[i].xv - jb.run[0].xv) / vs);
                    if (memcmp(tmp, kh1_natjc_mem + jb.cand->goff + at * 4, jb.run[i].n * 4)) {
                        kh1_cmd_natjcb_bad++;
                        break;
                    }
                }
            }
            return;
        }
        kh1_cmd_natjcb_short++;
        jb_materialize(r, c);
        if (c->lost) return;
    }
    if (c->xi32 != 1 || jb.nr < 2 || jb.full || c->lost || !mem) return;
    /* kept for the next frame */
    psz = kh1_natvb_bytes / KH1_NATVB_PAGES;
    if (!psz) return;
    for (i = 0; i < jb.nr; i++) {
        const JbRun *u = &jb.run[i];
        u32 lo, hi;
        if (u->xv < mem || (const u8 *)u->xi < u->xv) return;
        lo = (u32)(u->xv - mem) / psz;
        hi = (u32)((const u8 *)(u->xi + u->n) - 1 - mem) / psz;
        if (hi >= KH1_NATVB_PAGES) return;
        for (; lo <= hi; lo++) pages |= 1ull << lo;
        total += u->n;
    }
    if (total != c->nv) return;
    if (!(e = jc_alloc((total * 4 + 15) & ~15u, jb.nr, 1))) {
        kh1_cmd_natjc_noroom++;
        return;
    }
    h = jb_hash(&jb.run[0]);
    e->hash = h;
    e->kind = 1;
    e->nrec = jb.nr;
    e->nch[0] = e->nch[1] = 0;
    e->pages = pages;
    e->psum = jc_psum(pages);
    e->last = jc_frame;
    vs = sk_stride(jb.run[0].hs >> 8);
    o = (u32 *)(void *)(kh1_natjc_mem + e->goff);
    for (i = at = 0; i < jb.nr; i++) {
        const JbRun *u = &jb.run[i];
        jc_cpu[e->coff + i][0] = (u32)(unsigned long)u->xv;
        jc_cpu[e->coff + i][1] = (u32)(unsigned long)u->xi;
        jc_cpu[e->coff + i][2] = u->n;
        jc_cpu[e->coff + i][3] = u->hs;
        vb_index32(o + at, u->xi, u->n, (u32)(u->xv - jb.run[0].xv) / vs);
        at += u->n;
    }
    e->next = jc_bucket[h & (JC_BUCKETS - 1)];
    jc_bucket[h & (JC_BUCKETS - 1)] = (s32)(e - jce);
    e->inmap = 1;
    kh1_cmd_natjcb_made++;
    kh1_cmd_natjc_used = jc_pool[0].gpu.used + jc_pool[1].gpu.used;
    kh1_cmd_natjc_entries = jc_pool[0].n + jc_pool[1].n;
}

int kh1_cmd_native_bj(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const void *xv, const u32 *xj, u32 n,
                      const f32 *mats, u32 nmat, u32 home, u32 cull, u32 seq, u32 skin) {
    int drawn;
    if (!n || !xj || home + nmat > KH1_NAT_MATS || skin > 2) return 0;
    if ((s32)(seq - r->xseq) > 0) r->xseq = seq;
    r->in_xj = xj;
    r->in_home = home;
    drawn = native(r, d, p, (const KH1GpuVert *)xv, n, mats, nmat, cull, skin);
    r->in_xj = 0;
    r->in_home = 0;
    return drawn;
}
/* ---- 0.0.68 (natbjk; cmdbuf.h kh1_cmd_jc_put): natbjoin's chain entries' joined indices kept in natjc's GPU memory, so
 * a chain is drawn from them (KH1Cmd.xi32 2) instead of its indices copied into the ring every frame.  An entry of kind
 * 2 is out of the lookup: its owner (pipes.c's chain slot) keeps its number and place; it lives while a draw read it
 * within JC_KEEP frames and the rings did not take it back */
int kh1_cmd_natbjk = 1;
u32 kh1_cmd_natbjk_put, kh1_cmd_natbjk_hits, kh1_cmd_natbjk_gone, kh1_cmd_natbjk_noroom;
int kh1_cmd_jc_put(const u32 *ix, u32 n, u32 *ent, u32 *gen, u32 *goff) {
    JcEnt *e;
    if (!kh1_cmd_natbjk || !kh1_natjc_mem || !kh1_natjc_bytes || !n) return 0;
    if (jc_mem_was != kh1_natjc_mem || jc_bytes_was != kh1_natjc_bytes) jc_reset();
    if (jcw_pending) return 0; /* (2026-11-16: kh1_cmd_natjcworld; the chain's indices go through the ring) */
    if (!(e = jc_alloc((n * 4 + 15) & ~15u, 1, 2))) {
        kh1_cmd_natbjk_noroom++;
        return 0;
    }
    e->hash = 0;
    e->kind = 2;
    e->nrec = 0;
    e->pages = 0;
    e->psum = 0;
    e->last = jc_frame;
    memcpy(kh1_natjc_mem + e->goff, ix, n * 4); /* (once a chain entry: the GPU memory written, never read back) */
    *ent = (u32)(e - jce);
    *gen = e->gen;
    *goff = e->goff;
    kh1_cmd_natbjk_put++;
    kh1_cmd_natjc_used = jc_pool[0].gpu.used + jc_pool[1].gpu.used;
    kh1_cmd_natjc_entries = jc_pool[0].n + jc_pool[1].n;
    return 1;
}
int kh1_cmd_jc_live(u32 ent, u32 gen) {
    JcEnt *e;
    if (!kh1_cmd_natbjk || ent >= jc_capacity || jc_mem_was != kh1_natjc_mem || jcw_pending) return 0;
    e = &jce[ent];
    if (!e->live || e->gen != gen || e->kind != 2) {
        kh1_cmd_natbjk_gone++;
        return 0;
    }
    e->last = jc_frame; /* (read by this frame's draw: not taken back for JC_KEEP frames) */
    return 1;
}
int kh1_cmd_native_bjk(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const void *xv, const u32 *xj, u32 xoff,
                       u32 n, const f32 *mats, u32 nmat, u32 home, u32 cull, u32 seq, u32 skin) {
    int drawn;
    r->in_xoff = xoff + 1;
    drawn = kh1_cmd_native_bj(r, d, p, xv, xj, n, mats, nmat, home, cull, seq, skin);
    r->in_xoff = 0;
    if (drawn) kh1_cmd_natbjk_hits++;
    return drawn;
}

/* 2026-12-07 (natra-9, platform/atfree.h, docs/native-renderer-a.md "The alpha test that cannot fail"; config atfree=,
 * host KH1_HOST_ATFREE; 1 the default): a map form draw (natjc's, skin 4: natmap's reserve) that discards where its
 * alpha test fails, one draw with no DATE, whose alpha cannot fail is drawn with no discard.  Its vertex alphas are
 * natmap's range for its batch (kh1_natmap_valpha, by the vertex pointer; natjc's chunk: the union of its runs'
 * batches), its texels' the texture cache entry's with the bound palette slot
 * (an 8- or 4-bit texture whose CLUT was read from GS memory, not from a target) or TEXA; a payload whose colour scale
 * is on (KH1_NAT_MAP_SC's row) is left as it was.  The state taken is d's lin variant with no discard (kept once a
 * state, keymemo's sm.ad).  0: as before; 2: check mode, nothing changed, each draw that would be taken compared: its
 * texels' range from the entry read again (no memo) and its runs' own vertex alphas against natmap's range
 * (kh1_cmd_atfree_n[9]).  kh1_cmd_atfree_n: [0] draws taken (their first run's), [1] the indices of the draws taken,
 * [2] draws asked (a map form draw with the test's discard); not taken for: [3] no vertex range (not the reserve's, or
 * its batch's slot taken by another), [4] the texture (no entry, not kept, loose or a target's), [5] the palette (none, or a CLUT read
 * from a target), [6] a colour scale, [7] the test can fail; check mode: [8] compared, [9] differing */
const KH1TexCache *kh1_pipes_texcache_if(void) __attribute__((weak));
const KH1PalCache *kh1_pipes_palcache_if(void) __attribute__((weak));
/* (atfree.c's, include/platform/atfree.h; weak: the recorder's tests link cmdbuf.c without it, and atfree is then off) */
int kh1_atfree_test(u32 atst, u32 aref, u32 amin, u32 amax) __attribute__((weak));
void kh1_atfree_frag(const KH1ShaderKey *k, u32 tmin, u32 tmax, u32 vmin, u32 vmax, u32 *amin, u32 *amax)
    __attribute__((weak));
int kh1_atfree_tex(s32 slot, const KH1TexSlot *s, u32 psm, u32 tw, const KH1ShaderKey *k, const u32 *pal, u32 npal,
                   const KH1DrawUniforms *u, u32 *tmin, u32 *tmax) __attribute__((weak));
int kh1_atfree_tex_fresh(const KH1TexSlot *s, u32 psm, u32 tw, const KH1ShaderKey *k, const u32 *pal, u32 npal,
                         const KH1DrawUniforms *u, u32 *tmin, u32 *tmax) __attribute__((weak));
void kh1_atfree_reset(void) __attribute__((weak));
static int atf_clut_src = 1; /* (clut_cmd: the bound palette slot is not what the GPU reads: a CLUT from a target) */
/* #471 (config atfsafe=, host KH1_HOST_ATFSAFE; 1 the default): the texture and palette entries atfree asks about are the
 * GS worker's, which does not wait for the recording (recframe=1): once its frame op is put it may refill or free any
 * entry the next frame does not use, while the draws that name it are still being recorded.  A torn or new entry's
 * answer could drop an alpha test that is needed, and its texels may be freed under the read.  1: no entry is read
 * here: what atfree needs of one (the values its texels take, its palette's alphas) comes with the op that uploads it
 * (pipes.c atf_tex_data / atf_pal_data) and is kept by slot in the ops' order, so a draw finds what it binds whatever
 * the worker has done since.  0: the entries read as before (the map's and the GS path's with no guard, the lit draws'
 * with atf_worker_here's).  2: as 1, and one range in 8 compared with the entries' own while the worker is in the
 * recorder's frame.  kh1_cmd_atfsafe_n: ranges [0] asked, not known for want of [1] the texture's values, [2] the
 * palette's alphas; the check modes: [3] compared, [4] differing, [5] asked with the worker a frame ahead (what a guard
 * that keeps the test would refuse) */
int kh1_cmd_atfsafe = 1;
u32 kh1_cmd_atfsafe_n[6];
static struct { u32 seq, set[8]; u8 psm, tw, ok, primed; } atfs_tex[KH1_TEXCACHE_SLOTS];
static struct { u32 seq, n; u8 a[256]; } atfs_pal[KH1_PALCACHE_SLOTS];
static u32 atfs_seq; /* (one more a fill: what atfree.c's memo knows a slot's values by) */
void kh1_cmd_atf_tex(s32 slot, u32 tex0_lo, const u32 *set) { /* (set 0: not known) */
    if (slot < 0 || slot >= KH1_TEXCACHE_SLOTS) return;
    atfs_tex[slot].ok = set != 0;
    atfs_tex[slot].primed = 0;
    if (!set) return;
    memcpy(atfs_tex[slot].set, set, 32);
    atfs_tex[slot].seq = ++atfs_seq;
    atfs_tex[slot].psm = tex0_lo >> 20 & 63;
    atfs_tex[slot].tw = tex0_lo >> 26 & 15;
}
void kh1_cmd_atf_pal(s32 slot, u32 n, const u32 *a) { /* (n alpha bytes; a 0: not known) */
    if (slot < 0 || slot >= KH1_PALCACHE_SLOTS) return;
    atfs_pal[slot].n = a ? n : 0;
    if (!a) return;
    memcpy(atfs_pal[slot].a, a, n);
    atfs_pal[slot].seq = ++atfs_seq;
}
/* atf_tex's answer from what the ops brought.  atfree.c is asked about a texture of one texel a value: the same answer */
static u32 atfs_range(const KH1CmdRec *r, const KH1DrawState *d, u32 *tmin, u32 *tmax) {
    static u32 t[256], col[256], col_seq;
    const KH1ShaderKey *k = &d->pipe[0].shader;
    u32 np = 0, psm = d->tex0_lo >> 20 & 63, tw = d->tex0_lo >> 26 & 15, i, n = 0, sh;
    KH1TexSlot s;
    kh1_cmd_atfsafe_n[0]++;
    if (k->tex == KH1_TEXFMT_P8 || k->tex == KH1_TEXFMT_P4) {
        if (r->pslot < 0 || r->pslot >= KH1_PALCACHE_SLOTS || atf_clut_src) return 5;
        if (!(np = atfs_pal[r->pslot].n)) {
            kh1_cmd_atfsafe_n[2]++;
            return 5;
        }
        if (col_seq != atfs_pal[r->pslot].seq) {
            for (i = 0; i < np; i++) col[i] = (u32)atfs_pal[r->pslot].a[i] << 24;
            col_seq = atfs_pal[r->pslot].seq;
        }
    }
    if (!atfs_tex[r->tslot].ok || atfs_tex[r->tslot].psm != psm || atfs_tex[r->tslot].tw != tw) {
        kh1_cmd_atfsafe_n[1]++;
        return 4;
    }
    memset(&s, 0, sizeof s);
    s.hash = atfs_tex[r->tslot].seq;
    s.tex = t;
    s.n = 256; /* (one size for all: the memo's test) */
    if (!atfs_tex[r->tslot].primed) { /* (the memo has another's: the values as texels, and it is made from them) */
        sh = psm == 0x00 || psm == 0x30 ? 24 : (psm & 7) == 2 ? 15 : 0;
        for (i = 0; i < 256; i++)
            if (atfs_tex[r->tslot].set[i >> 5] >> (i & 31) & 1) t[n++] = i << sh;
        for (; n < 256; n++) t[n] = n ? t[n - 1] : 0;
        atfs_tex[r->tslot].primed = 1;
    }
    return kh1_atfree_tex(r->tslot, &s, psm, tw, k, np ? col : 0, np, &d->u, tmin, tmax) ? 0 : 4;
}
extern u32 kh1_gsmem_frames __attribute__((weak));
/* 1 while the GS worker is still in the frame being recorded (the lit draws' comment below, #470): its count goes up,
 * and a barrier after it (kh1_pipes_frame), before it changes an entry for the next frame; here a barrier, then the
 * count.  So an entry read before a call that answers 1 was read before any such change.  That makes the answer
 * right, not the read itself safe: the texels of an entry freed meanwhile are read all the same (atfsafe=0) */
static int atf_worker_here(void) {
    u32 f;
    if (!&kh1_gsmem_frames) return 0;
    __atomic_thread_fence(__ATOMIC_ACQUIRE); /* (the entries' reads before the count's) */
    f = __atomic_load_n(&kh1_gsmem_frames, __ATOMIC_ACQUIRE);
    return f == atf_frames;
}
static u32 atf_tex_cache(const KH1CmdRec *r, const KH1DrawState *d, int fresh, u32 *tmin, u32 *tmax);
/* the texel alpha's range of the bound texture (r->tslot / r->pslot) as d samples it: 0, else the count it is refused
 * under (4 the texture, 5 the palette).  fresh (the check modes): from the entry's texels, no memo */
static u32 atf_tex(const KH1CmdRec *r, const KH1DrawState *d, int fresh, u32 *tmin, u32 *tmax) {
    u32 why, w2, lo = 0, hi = 0;
    if (!kh1_cmd_atfsafe) {
        if (r->tslot >= 0 && r->tslot < KH1_TEXCACHE_SLOTS) atfs_tex[r->tslot].primed = 0; /* (it takes the memo's place) */
        return atf_tex_cache(r, d, fresh, tmin, tmax);
    }
    if (r->tslot < 0 || r->tslot >= KH1_TEXCACHE_SLOTS) return 4;
    why = atfs_range(r, d, tmin, tmax);
    if (!fresh && kh1_cmd_atfsafe != 2) return why;
    if (!atf_worker_here()) {
        kh1_cmd_atfsafe_n[5]++;
        return why;
    }
    if (!fresh && kh1_cmd_atfsafe_n[0] & 7) return why;
    w2 = atf_tex_cache(r, d, 1, &lo, &hi);
    if (!atf_worker_here()) return why; /* (the entry may have changed under the read: nothing to compare) */
    kh1_cmd_atfsafe_n[3]++;
    if (w2 != why || (!why && (lo != *tmin || hi != *tmax))) kh1_cmd_atfsafe_n[4]++;
    if (!fresh) return why;
    *tmin = lo; /* (the check modes compare it themselves) */
    *tmax = hi;
    return w2;
}
static u32 atf_tex_cache(const KH1CmdRec *r, const KH1DrawState *d, int fresh, u32 *tmin, u32 *tmax) {
    const KH1ShaderKey *k = &d->pipe[0].shader;
    const KH1TexCache *tc = kh1_pipes_texcache_if ? kh1_pipes_texcache_if() : 0;
    const KH1PalCache *pc = kh1_pipes_palcache_if ? kh1_pipes_palcache_if() : 0;
    const u32 *pal = 0;
    u32 np = 0, psm = d->tex0_lo >> 20 & 63, tw = d->tex0_lo >> 26 & 15;
    int ok;
    if (!tc || r->tslot < 0 || r->tslot >= KH1_TEXCACHE_SLOTS) return 4;
    if (k->tex == KH1_TEXFMT_P8 || k->tex == KH1_TEXFMT_P4) {
        if (!pc || r->pslot < 0 || r->pslot >= KH1_PALCACHE_SLOTS || atf_clut_src) return 5;
        pal = pc->slot[r->pslot].col;
        np = pc->slot[r->pslot].n;
    }
    ok = fresh ? kh1_atfree_tex_fresh(&tc->slot[r->tslot], psm, tw, k, pal, np, &d->u, tmin, tmax)
               : kh1_atfree_tex(r->tslot, &tc->slot[r->tslot], psm, tw, k, pal, np, &d->u, tmin, tmax);
    return ok ? 0 : 4;
}
static int atf_ok(const KH1CmdRec *r, const KH1DrawState *d, const void *xv, const f32 *mats, u32 nmat, int fresh,
                  u32 *vlo, u32 *vhi) {
    const KH1ShaderKey *k = &d->pipe[0].shader;
    u32 vmin, vmax, tmin = 0, tmax = 0, amin, amax, i;
    if (!kh1_atfree_test || !kh1_atfree_frag || !kh1_atfree_tex || !kh1_atfree_tex_fresh || !kh1_natmap_valpha ||
        atf_jc == 2 || (atf_jc ? (vmin = atf_jlo, vmax = atf_jhi, 0) : !kh1_natmap_valpha(xv, &vmin, &vmax))) {
        kh1_cmd_atfree_n[3]++;
        return 0;
    }
    if (nmat < KH1_NAT_MAP_MATS || nmat % KH1_NAT_MAP_MATS) {
        kh1_cmd_atfree_n[6]++;
        return 0;
    }
    for (i = KH1_NAT_MAP_MATS - 1; i < nmat; i += KH1_NAT_MAP_MATS) /* (u_m[4 mi + 23].x: the scale's switch) */
        if (mats[i * 16 + 12] != 0.0f) {
            kh1_cmd_atfree_n[6]++;
            return 0;
        }
    if (k->tex && (i = atf_tex(r, d, fresh, &tmin, &tmax)) != 0) {
        kh1_cmd_atfree_n[i]++;
        return 0;
    }
    kh1_atfree_frag(k, tmin, tmax, vmin, vmax, &amin, &amax);
    if (!kh1_atfree_test(d->atest.atst, d->atest.aref, amin, amax)) {
        kh1_cmd_atfree_n[7]++;
        return 0;
    }
    if (vlo) *vlo = vmin, *vhi = vmax;
    return 1;
}
/* d's lin variant with no discard: the kept one for the named state, else built in *tmp */
static const KH1DrawState *atf_of(const KH1CmdRec *r, const KH1DrawState *d, KH1DrawState *tmp) {
    KH1DrawState *o = kh1_cmd_keymemo && r == sm.r && d == sm.d ? &sm.ad : tmp;
    u32 i;
    if (o == &sm.ad && sm.have_a) return o;
    *o = *d;
    for (i = 0; i < 2; i++)
        if (o->pipe[i].shader.tex) o->pipe[i].shader.lin = 1;
    o->pipe[0].shader.discard = KH1_DISCARD_NONE;
    o->pipe[0].shader.atst = 0;
    o->u.aref = 0;
    if (o == &sm.ad) sm.have_a = 1;
    return o;
}
/* check mode: a run's own vertex alphas (n indices xi into xv) inside natmap's range [vlo, vhi] */
static void atf_check_run(const void *xv, const u16 *xi, u32 n, u32 vlo, u32 vhi) {
    const KH1GpuVert *v = (const KH1GpuVert *)xv;
    u32 j;
    if (!xi) return;
    for (j = 0; j < n; j++) {
        u32 a = v[xi[j]].rgba[3];
        if (a < vlo || a > vhi) {
            kh1_cmd_atfree_n[9]++;
            return;
        }
    }
}

/* #470 (config atfstat=1, host KH1_HOST_ATFSTAT; opt-in, a diagnostic: it reads every vertex of every native draw): what
 * atfree would find for the native draws it does not ask about, by vertex kind (KH1Cmd.skin: 0 plain, 1 / 2 / 5 skinned,
 * 3 lit), nothing changed on screen; the map's (4) only for their area.  kh1_cmd_atfstat_n[skin]: [0] runs, [1] of them
 * with the shader's discard (one draw, no DATE), of those [2] the test cannot fail; not: [3] the vertices' alpha not
 * known, [4] the texture, [5] the palette, [6] the vertices' alpha alone can fail it (an opaque texel would), [7] the
 * texels' can; [8] of [2], blended or with no depth write (no hidden-surface removal to win back).
 * kh1_cmd_atfstat_a[skin]: the area of their triangles on the target in screens (1.0 the whole target; clipped to it,
 * the culled ones left out, hidden ones counted: an upper bound of the pixels shaded): [0] every run, [1] with the
 * discard, [2] cannot fail, [3] cannot fail, not blended, writes depth */
int kh1_cmd_atfstat;
u32 kh1_cmd_atfstat_n[7][9];
double kh1_cmd_atfstat_a[7][4];
/* the vertices' alpha range of a native run that is not the map form's: a lit run's (3) from its colour block, u_m[4 home
 * + 3] = (x, y, z, A), the shader's floor(clamp((x, y, z) . n' + A, 0, 255)): known when x, y and z are 0, or with
 * natobj's fog mark there (its vertices' normals are 0 then: natobj.c no_cb_f, never set on a mesh with normals); the
 * Gummi's blocks are by vertex: not known.  natobj's skinned runs': the block's A (KH1_NAT_MI_BYDRAW).  Others: read
 * from the vertices */
static int atf_valpha(const void *xv, const u16 *xi, const u32 *xj, u32 n, const f32 *mats, u32 skin, int inrb, u32 *lo,
                      u32 *hi) {
    u32 i, l = 255, h = 0;
    if (skin == 3 || (inrb && (skin == 1 || skin == 2 || skin == 5))) {
        f32 a = mats[15];
        if (skin == 3 && (kh1_cmd_in_gum || (mats[13] != -4096.0f && (mats[12] != 0.0f || mats[13] != 0.0f || mats[14] != 0.0f))))
            return 0;
        if (!(a >= 0.0f && a <= 255.0f)) return 0;
        *lo = *hi = (u32)a;
        return 1;
    }
    if (skin > 5 || skin == 4) return 0;
    for (i = 0; i < n; i++) {
        u32 a = ((const u8 *)xv + (xj ? xj[i] : xi ? xi[i] : i) * sk_stride(skin))[skin ? 31 : 27];
        if (a < l) l = a;
        if (a > h) h = a;
    }
    if (l > h) return 0;
    *lo = l;
    *hi = h;
    return 1;
}
/* #470 (docs/emulation-map.md "atfree on the lit object draws"; config atfobj=, host KH1_HOST_ATFOBJ): atfree for the lit
 * native runs (skin 3: natobj's parts, natvb12's), under atfree= (0 neither, 2 the check mode for both).  1: the discard
 * dropped only where that adds no program or pipeline change to the frame (atf_obj_frame); 0: as before; 2: check mode,
 * nothing changed; 3: dropped wherever the test cannot fail, whatever it adds (batch 112: 3-18 % more pipeline sets; for
 * the console A/B of what the discard costs).  The vertices' alpha is the colour block's (atf_valpha), the texels' as
 * the map's.  These draws are blended and write depth, so no hidden-surface removal comes back: what goes is the
 * discard's own cost.
 * A run only notes what it knows: its fragments' alpha range in its command's KH1Cmd.atlo / athi (a native command's
 * use of them; lo > hi not known), the runs that join the command widening it (atf_note).  lo == hi == 0x80 is a draw
 * whose alpha is 0x80 throughout (#480).
 * With atfsafe=0 (else none is read, #471) the texture and palette entries are the GS worker's.  It does not wait for the recording (recframe=1): once its frame
 * op is put it may refill or free any entry the next frame does not use (#471).  While it is in the frame being recorded
 * it cannot: an entry a draw of this frame binds is marked the frame's, and lru() / kh1_palcache_get never take those.
 * So the read counts only when the worker's frame count (kh1_gsmem_frames, raised before the frame op is put) is the
 * recorder's (one kh1_cmd_reset_frame a frame op) before it and still after it; else the test is kept, and what the
 * memo may have kept from a torn read is dropped.
 * kh1_cmd_atfobj_n: runs: [0] asked, [1] that cannot fail; not: [3] the vertices' alpha not known, [4] the texture,
 * [5] the palette, [6] the test can fail, [7] the worker a frame ahead; check mode: [8] compared, [9] differing (or a
 * frame whose choice costs more than none).  Commands: [10] no run of theirs can fail, [2] drawn with no discard (check
 * mode: that would be), [11] their indices, [12] no record left; program and pipeline changes in the frames with one of
 * [10]: [13] as recorded, [14] as chosen */
int kh1_cmd_atfobj = 0; /* off: on the console it costs the recording and gains no GPU time (docs, 2026-12-23) */
u32 kh1_cmd_atfobj_n[15];
/* check mode: what atf_valpha takes for granted of the run's vertices: the colour block is the run's first (pad[1] its
 * home, no scroll or multiplier row in pad[2]), and with a row 3 that is not (0, 0, 0, A) every normal is 0 */
static int atf_check_lit(const void *xv, const u16 *xi, u32 n, const f32 *mats, u32 home) {
    u32 j;
    int nz = mats[12] != 0.0f || mats[13] != 0.0f || mats[14] != 0.0f;
    if (!xi) return 0;
    for (j = 0; j < n; j++) {
        const KH1GpuVertLit *v = (const KH1GpuVertLit *)xv + xi[j];
        if (v->pad[1] != home || v->pad[2] || (nz && (v->nx != 0.0f || v->ny != 0.0f || v->nz != 0.0f))) return 0;
    }
    return 1;
}
/* a lit run's fragments' alpha range, *flo > *fhi when not known */
static void atf_lit(const KH1CmdRec *r, const KH1DrawState *d, const void *v, u32 n, const f32 *mats, u32 *flo, u32 *fhi) {
    const KH1ShaderKey *k = &d->pipe[0].shader;
    u32 vlo, vhi, tlo = 0, thi = 0, lo, hi, why, t2 = 0, h2 = 0;
    int chk = kh1_cmd_atfree == 2 || kh1_cmd_atfobj == 2, fresh = 0;
    /* (atfstat=1 in check mode counts only: reading every vertex keeps the recording behind the worker, and the guard
     * would refuse nine draws in ten) */
    int count = chk && kh1_cmd_atfstat, guard = !count && !kh1_cmd_atfsafe;
    *flo = 255;
    *fhi = 0;
    kh1_cmd_atfobj_n[0]++;
    if (!kh1_atfree_test || !kh1_atfree_frag || !kh1_atfree_tex || !kh1_atfree_tex_fresh || !kh1_atfree_reset ||
        !atf_valpha(v, r->in_xi, r->in_xj, n, mats, 3, 0, &vlo, &vhi)) {
        kh1_cmd_atfobj_n[3]++;
        return;
    }
    /* (the vertices' alpha alone fails it with the most opaque texel: nothing of the worker's read) */
    kh1_atfree_frag(k, 255, 255, vlo, vhi, &lo, &hi);
    if ((d->atest.atst & 7) >= KH1_ATST_GEQUAL && (d->atest.atst & 7) <= KH1_ATST_GREATER &&
        !kh1_atfree_test(d->atest.atst, d->atest.aref, lo, hi)) {
        kh1_cmd_atfobj_n[6]++;
        return;
    }
    if (k->tex) {
        if (guard && !atf_worker_here()) {
            kh1_cmd_atfobj_n[7]++;
            return;
        }
        why = atf_tex(r, d, 0, &tlo, &thi);
        /* (the texture read again for one draw in 8: for all, the recording falls a frame behind the worker and most
         * of the draws are refused, not checked) */
        if (!why && chk && !count && (fresh = !(kh1_cmd_atfobj_n[0] & 7))) why = atf_tex(r, d, 1, &t2, &h2);
        if (guard && !atf_worker_here()) {
            kh1_atfree_reset();
            kh1_cmd_atfobj_n[7]++;
            return;
        }
        if (why) {
            kh1_cmd_atfobj_n[why]++;
            return;
        }
    }
    kh1_atfree_frag(k, tlo, thi, vlo, vhi, &lo, &hi);
    if (!kh1_atfree_test(d->atest.atst, d->atest.aref, lo, hi)) {
        kh1_cmd_atfobj_n[6]++;
        return;
    }
    if (chk) {
        kh1_cmd_atfobj_n[8]++;
        if ((fresh && (t2 != tlo || h2 != thi)) || !atf_check_lit(v, r->in_xi, n, mats, r->in_home)) kh1_cmd_atfobj_n[9]++;
    }
    kh1_cmd_atfobj_n[1]++;
    *flo = lo;
    *fhi = hi;
}
/* a lit run's range noted in its command: a new one's, or widening the one it joined (not known: the whole not known) */
static void atf_note(KH1Cmd *c, int joined, u32 lo, u32 hi) {
    if (!joined) {
        c->atlo = (u8)lo;
        c->athi = (u8)hi;
    } else if (lo > hi || c->atlo > c->athi) {
        c->atlo = 255;
        c->athi = 0;
    } else {
        if (lo < c->atlo) c->atlo = (u8)lo;
        if (hi > c->athi) c->athi = (u8)hi;
    }
}
static double atfstat_area(const void *xv, const u16 *xi, const u32 *xj, u32 n, const f32 *mats, u32 nmat, u32 home, u32 cull,
                        u32 skin) {
    double sum = 0;
    u32 t, k, b, stride = sk_stride(skin);
    for (t = 0; t + 2 < n; t += 3) {
        f32 q[2][12][4], ar = 0;
        u32 m = 3, w = 0, pl, bad = 0;
        for (k = 0; k < 3; k++) {
            const u8 *v = (const u8 *)xv + (xj ? xj[t + k] : xi ? xi[t + k] : t + k) * stride;
            static const u8 po[5] = { 0, 36, 52, 68, 88 };
            u32 mi[5], nb = skin == 1 ? 2 : skin == 2 ? 4 : skin == 5 ? 5 : 1;
            f32 *o = q[0][k];
            o[0] = o[1] = o[2] = o[3] = 0;
            mi[0] = v[nb > 1 ? 33 : 29] & (skin == 3 || skin == 4 ? 0x7F : 0x3F);
            mi[1] = v[34], mi[2] = v[35], mi[3] = nb > 2 ? v[84] : 0, mi[4] = nb > 4 ? v[85] : 0;
            for (b = 0; b < nb; b++) {
                f32 p[4];
                const f32 *mm;
                u32 r2;
                memcpy(p, v + po[b], nb > 1 ? 16 : 12);
                if (nb == 1) p[3] = 1.0f;
                if (mi[b] < home || mi[b] - home >= nmat) { bad = 1; continue; }
                mm = mats + (mi[b] - home) * 16;
                for (r2 = 0; r2 < 4; r2++)
                    o[r2] += mm[r2 * 4] * p[0] + mm[r2 * 4 + 1] * p[1] + mm[r2 * 4 + 2] * p[2] + mm[r2 * 4 + 3] * p[3];
            }
        }
        if (bad) continue;
        for (pl = 0; pl < 5 && m; pl++) { /* w > 0 and the target's four sides */
            u32 no = 0;
            for (k = 0; k < m; k++) {
                const f32 *a = q[w][k], *c = q[w][(k + 1) % m];
#define AT_D(v) (pl == 0 ? (v)[3] - 1e-3f : pl == 1 ? (v)[3] - (v)[0] : pl == 2 ? (v)[3] + (v)[0] : pl == 3 ? (v)[3] - (v)[1] : (v)[3] + (v)[1])
                f32 da = AT_D(a), dc = AT_D(c);
#undef AT_D
                if (da >= 0) memcpy(q[!w][no++], a, 16);
                if ((da >= 0) != (dc >= 0)) {
                    f32 s = da / (da - dc);
                    for (b = 0; b < 4; b++) q[!w][no][b] = a[b] + (c[b] - a[b]) * s;
                    no++;
                }
            }
            m = no;
            w = !w;
        }
        for (k = 1; k + 1 < m; k++) {
            const f32 *a = q[w][0], *c = q[w][k], *e = q[w][k + 1];
            f32 ax = a[0] / a[3], ay = a[1] / a[3];
            ar += (c[0] / c[3] - ax) * (e[1] / e[3] - ay) - (e[0] / e[3] - ax) * (c[1] / c[3] - ay);
        }
        ar *= 0.125f; /* (half the cross product, of a 2 x 2 target) */
        if (!(ar > -2.0f && ar < 2.0f)) continue;
        cull &= ~KH1_NAT_LIN;
        /* the cull modes name the winding on the screen (y down), clip space is y up: CCW culled there is ar < 0 here */
        if (cull == KH1_NAT_CULL_NONE || (cull == KH1_NAT_CULL_CCW) == (ar < 0)) sum += ar < 0 ? -ar : ar;
    }
    return sum;
}
/* (the lit commands' areas by their matrices' place in the uniform ring, one frame's, for atf_obj_frame's count:
 * kh1_cmd_atfstat_o: screens of the commands that cannot fail (every run), of those drawn with no discard) */
double kh1_cmd_atfstat_o[2];
static struct { u32 moff; double a; } atfs[KH1_CMD_MAX];
static u32 atfs_n, atfs_f;
static double atfs_a; /* (the last run's) */
static void atfstat_lit(const KH1Cmd *c, int joined) {
    if (atfs_f != atf_frames) atfs_f = atf_frames, atfs_n = 0;
    if (joined && atfs_n && atfs[atfs_n - 1].moff == c->moff) atfs[atfs_n - 1].a += atfs_a;
    else if (atfs_n < KH1_CMD_MAX) atfs[atfs_n].moff = c->moff, atfs[atfs_n++].a = atfs_a;
}
static void atfstat_pick(const KH1Cmd *c, int taken) {
    u32 i;
    for (i = 0; atfs_f == atf_frames && i < atfs_n; i++)
        if (atfs[i].moff == c->moff) {
            kh1_cmd_atfstat_o[0] += atfs[i].a;
            if (taken) kh1_cmd_atfstat_o[1] += atfs[i].a;
            return;
        }
}
static void atfstat(const KH1CmdRec *r, const KH1DrawState *d, const void *v, u32 n, const f32 *mats, u32 nmat, u32 cull,
                    u32 skin) {
    const KH1ShaderKey *k = &d->pipe[0].shader;
    u32 *c, vlo = 0, vhi = 0, tlo = 0, thi = 0, lo, hi, why, op;
    double a;
    if (skin > 5) return;
    c = kh1_cmd_atfstat_n[skin];
    a = atfs_a = atfstat_area(v, r->in_xi, r->in_xj, n, mats, nmat, r->in_home, cull, skin);
    c[0]++;
    kh1_cmd_atfstat_a[skin][0] += a;
    if (skin == 4 || d->n != 1 || d->setup || d->atest.date || k->discard != KH1_DISCARD_FAIL || !kh1_atfree_test ||
        !kh1_atfree_frag || !kh1_atfree_tex)
        return;
    c[1]++;
    kh1_cmd_atfstat_a[skin][1] += a;
    op = !d->pipe[0].blend && !k->fetch && d->pipe[0].zwrite;
    if (!atf_valpha(v, r->in_xi, r->in_xj, n, mats, skin, kh1_cmd_in_rb, &vlo, &vhi)) why = 3;
    else if (k->tex && (why = atf_tex(r, d, 0, &tlo, &thi)) != 0) ;
    else {
        kh1_atfree_frag(k, tlo, thi, vlo, vhi, &lo, &hi);
        why = 2;
        if (!kh1_atfree_test(d->atest.atst, d->atest.aref, lo, hi)) {
            kh1_atfree_frag(k, 0x80, 0x80, vlo, vhi, &lo, &hi);
            why = kh1_atfree_test(d->atest.atst, d->atest.aref, lo, hi) ? 7 : 6;
        }
    }
    c[why]++;
    if (why == 2) {
        kh1_cmd_atfstat_a[skin][2] += a;
        if (op) kh1_cmd_atfstat_a[skin][3] += a;
        else c[8]++;
    }
}

/* natra-10 (docs/native-renderer-a.md "The alpha test that cannot fail on the GS path"): the GS path's draw commands.
 * Their primitives come one op at a time (pipes.c: bulk, prepared keys, a draw going on across transfers), so the
 * decision is the command's, made when the frame is done (kh1_cmd_frame): the texel range when the command was made
 * (new_cmd: the bound texture and palette then, KH1Cmd.atlo / athi; a later upload into the same slot cannot change it),
 * and the vertex range of the command's own vertices in the frame's vertex slot (every vertex it draws).  A command
 * that cannot fail has its state record changed to no discard (a shared record copied first, st_own; the commands after
 * it with the same record and the same answer take the copy).  kh1_cmd_atfree_gs: [0] commands asked (a GS path draw
 * with the test's discard, one draw, no DATE), [1] taken, [2] their vertices, not taken for: [3] the texture or palette
 * not known, [4] the test can fail, [5] no record left; check mode (atfree=2, nothing changed): [6] commands whose
 * texel range was read again from the texture (no memo), [7] of them differing */
u32 kh1_cmd_atfree_gs[8];
static int atf_ask(const KH1DrawState *d) {
    return d->n == 1 && !d->setup && !d->atest.date && d->pipe[0].shader.discard == KH1_DISCARD_FAIL;
}
static int atf_fns(void) {
    return kh1_atfree_test && kh1_atfree_frag && kh1_atfree_tex && kh1_atfree_tex_fresh;
}
/* 2026-12-15 (config hazecut=, host KH1_HOST_HAZECUT; 0 the default, a test: the picture changes a little;
 * docs/native-renderer-a.md "The GS path's draws, by group"): the island's horizon draws ~42 faint quads of haze a
 * frame (alpha 3-22 %, ~100 x 150 pixels each, about two screens of blended pixels).  A GS path command into the 3D
 * target of such layers (blended over As with 1 - As, no depth write, triangles, every vertex's alpha at most 32 of
 * 128; a layer is a quad, two triangles in a row of one colour, or a triangle) keeps every other layer with its
 * vertices' alpha doubled: two layers of alpha a give
 * 2a - a^2, one of 2a gives 2a, within a^2 (<5 %) of it.  Half the pixels blended.  kh1_cmd_hazecut_n: [0] commands
 * cut, [1] quads kept, [2] quads left out */
int kh1_cmd_hazecut;
u32 kh1_cmd_hazecut_n[3];
void kh1_cmd_hazecut_report(void) {
    printf("kh1-host: hazecut=%d: %u commands of faint layers cut, %u quads kept, %u left out\n", kh1_cmd_hazecut,
           kh1_cmd_hazecut_n[0], kh1_cmd_hazecut_n[1], kh1_cmd_hazecut_n[2]);
}
static void hazecut(KH1CmdRec *r) {
    u32 i;
    for (i = 0; i < r->ncmd; i++) {
        KH1Cmd *c = &r->cmd[i];
        const KH1DrawState *d = c->d;
        KH1GpuVert *v;
        u32 j, q, nq, kept = 0;
        if (c->kind != KH1_CMD_DRAW || c->nmat || c->skin || c->xi32 || c->xv || !c->hasv || c->lost ||
            c->pass >= r->npass || r->pass[c->pass].rt != KH1_RT_MAIN)
            continue;
        if (d->n != 1 || d->setup || !d->pipe[0].blend || d->pipe[0].zwrite || d->pipe[0].cls != KH1_PA_TRIANGLES ||
            d->blend.csel != 0 || d->blend.eq != KH1_BEQ_ADD || d->blend.fd != KH1_BF_ONE_MINUS_SRC_ALPHA || c->nv < 12 || c->nv % 3 ||
            (u64)c->v0 * 32 + (u64)c->nv * 32 > r->vring.head)
            continue;
        v = (KH1GpuVert *)(void *)(r->vring.base + r->vring.cur * r->vring.slot + (u64)c->v0 * 32);
        /* the layers: a quad is two triangles in a row of the same colour (a sprite's halves), else a triangle alone.
         * Of the faint ones (every vertex's alpha at most 32) every other one is kept, its alpha doubled; the others
         * stay as they were */
        nq = 0;
        {
            u32 nf = 0, cut = 0;
            for (q = 0, j = 0; j < c->nv;) {
                u32 len = 3, t, faint = 1;
                if (j + 6 <= c->nv && !memcmp(v[j].rgba, v[j + 3].rgba, 4)) len = 6;
                for (t = 0; t < len; t++)
                    if (v[j + t].rgba[3] > 32) faint = 0;
                nq++;
                if (!faint || !(nf++ & 1)) {
                    if (q != j) memmove(&v[q], &v[j], len * sizeof *v);
                    for (t = 0; faint && t < len; t++) {
                        u32 a = v[q + t].rgba[3] * 2u;
                        v[q + t].rgba[3] = (u8)(a > 0x80 ? 0x80 : a);
                    }
                    q += len;
                    kept++;
                } else {
                    cut++;
                }
                j += len;
            }
            if (!cut) continue; /* (nothing moved: no faint layer left out) */
        }
        kh1_cmd_hazecut_n[0]++;
        kh1_cmd_hazecut_n[1] += kept;
        kh1_cmd_hazecut_n[2] += nq - kept;
        c->nv = q;
        c->prims = q / 3;
    }
}
static void atf_gs_new(KH1CmdRec *r, KH1Cmd *c, const KH1DrawState *d) {
    u32 tl = 0, th = 255, t2, h2;
    c->atlo = 255;
    c->athi = 0;
    vb_reb_env(); /* (the host's KH1_HOST_ATFREE before the first draw) */
    if (!kh1_cmd_atfree || xj_native || !atf_ask(d) || !atf_fns()) return;
    if (d->pipe[0].shader.tex) {
        if (atf_tex(r, d, 0, &tl, &th)) return;
        if (kh1_cmd_atfree == 2) {
            kh1_cmd_atfree_gs[6]++;
            if (atf_tex(r, d, 1, &t2, &h2) || t2 != tl || h2 != th) kh1_cmd_atfree_gs[7]++;
        }
    }
    c->atlo = (u8)tl;
    c->athi = (u8)th;
}
static void atf_gs_frame(KH1CmdRec *r) {
    const KH1CmdState *src = 0;
    KH1CmdState *dst = 0;
    u32 i;
    if (!kh1_cmd_atfree || !atf_fns()) return;
    for (i = 0; i < r->ncmd; i++) {
        KH1Cmd *c = &r->cmd[i];
        const KH1GpuVert *v;
        KH1CmdState *s;
        u32 j, lo = 255, hi = 0, amin, amax;
        if (c->kind != KH1_CMD_DRAW || c->nmat || c->xv || c->xi32 || c->skin || !c->hasv || c->lost || !c->nv ||
            !atf_ask(c->d))
            continue;
        kh1_cmd_atfree_gs[0]++;
        if (c->atlo > c->athi || (u64)c->v0 * 32 + (u64)c->nv * 32 > r->vring.head) {
            kh1_cmd_atfree_gs[3]++;
            continue;
        }
        v = (const KH1GpuVert *)(const void *)(r->vring.base + r->vring.cur * r->vring.slot + (u64)c->v0 * 32);
        for (j = 0; j < c->nv; j++) {
            u32 a = v[j].rgba[3];
            if (a < lo) lo = a;
            if (a > hi) hi = a;
        }
        kh1_atfree_frag(&c->d->pipe[0].shader, c->atlo, c->athi, lo, hi, &amin, &amax);
        if (!kh1_atfree_test(c->d->atest.atst, c->d->atest.aref, amin, amax)) {
            kh1_cmd_atfree_gs[4]++;
            continue;
        }
        if (kh1_cmd_atfree == 2) continue;
        s = st_of(c);
        if (s == src && dst) {
            c->k = &dst->k;
            c->d = &dst->d;
            dst->refs++;
        } else {
            KH1CmdState *n = st_own(r, c);
            if (!n) {
                kh1_cmd_atfree_gs[5]++;
                continue;
            }
            n->d.pipe[0].shader.discard = n->k.pipe[0].shader.discard = KH1_DISCARD_NONE;
            n->d.pipe[0].shader.atst = n->k.pipe[0].shader.atst = 0;
            n->d.u.aref = 0;
            src = s;
            dst = n;
        }
        kh1_cmd_atfree_gs[1]++;
        kh1_cmd_atfree_gs[2] += c->nv;
    }
}

/* #470: which of the lit commands that cannot fail their test lose the discard.  A draw without it needs another program
 * and pipeline than the draws beside it with it, so dropping all of them cost the GPU's thread 3-18 % more changes.
 * Here the frame is done and its order final (after atorder), and the choice is the whole frame's: of all the ways to
 * drop or keep each, the ones with the fewest program and pipeline changes between the draws in a row (so never more
 * than with every discard kept), and of those the one that drops the most indices.  Two rows of numbers a draw, one with
 * its discard and one without; only an eligible draw has the second.  What costs a change is what vitagl.c compares: the
 * program (the shader's key, the vertex form: the skin and the primitive class) and the pipeline (the key, depth bound).
 * The record changed is the command's own (st_own); its uniforms stay as they are (aref is read by the discard only) */
static struct { u16 ci; u8 el, from[2]; } atfo[KH1_CMD_MAX];
static void atf_pipe(const KH1Cmd *c, u32 last, int drop, KH1PipeKey *o) {
    *o = c->d->pipe[last ? c->d->n - 1 : 0];
    if (drop) o->shader.discard = KH1_DISCARD_NONE, o->shader.atst = 0;
}
static u32 atf_change(const KH1CmdRec *r, const KH1Cmd *a, int da, const KH1Cmd *b, int db) {
    KH1PipeKey x, y;
    if (!a || b->d->setup) return 2; /* (the frame's first; a set-up's own programs come between) */
    atf_pipe(a, 1, da, &x);
    atf_pipe(b, 0, db, &y);
    return (memcmp(&x.shader, &y.shader, sizeof x.shader) || a->skin != b->skin || !a->nmat != !b->nmat || x.cls != y.cls) +
           (memcmp(&x, &y, sizeof x) ||
            (r->pass[a->pass].depth != KH1_DS_NONE) != (r->pass[b->pass].depth != KH1_DS_NONE));
}
static void atf_obj_frame(KH1CmdRec *r) {
    const KH1Cmd *pc = 0;
    const KH1CmdState *src = 0;
    KH1CmdState *dst = 0;
    s64 cost[2] = { 0, 0 }; /* (changes << 32, less the indices dropped) */
    u32 i, n = 0, nel = 0, base = 0;
    int pel = 0, w;
    if (!kh1_cmd_atfobj || !kh1_cmd_atfree || !kh1_atfree_test) return;
    for (i = 0; i < r->ncmd; i++) {
        const KH1Cmd *c = &r->cmd[i];
        if (c->kind != KH1_CMD_DRAW || !c->nv || !c->d->n || c->pass >= r->npass) continue;
        atfo[n].ci = (u16)i;
        atfo[n].el = c->skin == 3 && c->nmat && c->atlo <= c->athi && !c->lost && atf_ask(c->d) &&
                     kh1_atfree_test(c->d->atest.atst, c->d->atest.aref, c->atlo, c->athi);
        nel += atfo[n++].el;
    }
    if (!nel) return;
    kh1_cmd_atfobj_n[10] += nel;
    for (i = 0; i < n; i++) {
        const KH1Cmd *c = &r->cmd[atfo[i].ci];
        s64 to[2] = { 0, 0 };
        for (w = 0; w <= atfo[i].el; w++) {
            u32 k = atf_change(r, pc, 0, c, w);
            if (!w) base += k;
            to[w] = cost[0] + ((s64)k << 32);
            atfo[i].from[w] = 0;
            if (pel) {
                s64 t = cost[1] + ((s64)atf_change(r, pc, 1, c, w) << 32);
                if (t < to[w]) to[w] = t, atfo[i].from[w] = 1;
            }
            if (w) to[w] -= c->nv;
        }
        cost[0] = to[0];
        cost[1] = to[1];
        pel = atfo[i].el;
        pc = c;
    }
    w = pel && cost[1] < cost[0];
    for (i = n; i-- > 0;) { /* (from[0]: chosen) */
        int f = atfo[i].from[w];
        atfo[i].from[0] = kh1_cmd_atfobj == 3 ? atfo[i].el : (u8)w;
        w = f;
    }
    kh1_cmd_atfobj_n[13] += base;
    for (i = 0, pc = 0, w = 0, nel = 0; i < n; i++) { /* (the choice's own changes, counted afresh) */
        const KH1Cmd *c = &r->cmd[atfo[i].ci];
        nel += atf_change(r, pc, w, c, atfo[i].from[0]);
        w = atfo[i].from[0];
        pc = c;
    }
    kh1_cmd_atfobj_n[14] += nel;
    if (nel > base && kh1_cmd_atfobj != 3) kh1_cmd_atfobj_n[9]++;
    for (i = 0; i < n; i++) {
        KH1Cmd *c = &r->cmd[atfo[i].ci];
        KH1CmdState *s;
        if (atfo[i].el && kh1_cmd_atfstat) atfstat_pick(c, atfo[i].from[0]);
        if (!atfo[i].from[0]) continue;
        if (kh1_cmd_atfree != 2 && kh1_cmd_atfobj != 2) {
            s = st_of(c);
            if (s == src && dst) {
                c->k = &dst->k;
                c->d = &dst->d;
                if (dst->refs < 2) dst->refs++;
            } else {
                KH1CmdState *o = st_own(r, c);
                if (!o) {
                    kh1_cmd_atfobj_n[12]++;
                    continue;
                }
                o->d.pipe[0].shader.discard = o->k.pipe[0].shader.discard = KH1_DISCARD_NONE;
                o->d.pipe[0].shader.atst = o->k.pipe[0].shader.atst = 0;
                src = s;
                dst = o;
            }
        }
        kh1_cmd_atfobj_n[2]++;
        kh1_cmd_atfobj_n[11] += c->nv;
    }
}

/* 2026-11-03: the native draw's time by part, when the caller times it (host/null/pipes.c nt_mark: 4 the join tests and
 * joins, 5 the batcher and a new command, 6 the matrices); 0, nothing timed */
void (*kh1_cmd_mark)(int part);
#define CMD_MARK(part) (kh1_cmd_mark ? kh1_cmd_mark(part) : (void)0)
static int native(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const KH1GpuVert *v, u32 n, const f32 *mats,
                   u32 nmat, u32 cull, u32 skin) {
    KH1Cmd *c;
    u8 *u;
    u32 bytes = nmat * 64;
    static KH1DrawState nd; /* 2026-10-31: a texture, the shader's lin (drawstate.h): r->in_d here */
    KH1BatchKey kt;
    u32 i, flo = 255, fhi = 0;
    if (!n || !nmat || nmat > 255) return 0;
    /* 2026-10-31: every native textured draw is lin, not only KH1_NAT_LIN's: the native textured vertex shader hands
     * its colour over in a TEXCOORD (shadergen.c; a COLOR varying is clamped on the Vita), which only the lin
     * fragment shader reads.  Without mi's bit 7 its w is 1, so the divide changes nothing */
    atf_took = atf_chk = 0;
    vb_reb_env(); /* (natra-9: the host's KH1_HOST_ATFREE before the first draw) */
    if (kh1_cmd_atfstat) atfstat(r, d, v, n, mats, nmat, cull, skin); /* (#470) */
    if (skin == 4 && kh1_cmd_atfree && d->n == 1 && !d->setup && !d->atest.date &&
        d->pipe[0].shader.discard == KH1_DISCARD_FAIL) { /* (natra-9 atfree, above) */
        u32 vlo, vhi;
        kh1_cmd_atfree_n[2]++;
        if (atf_ok(r, d, v, mats, nmat, kh1_cmd_atfree == 2, &vlo, &vhi)) {
            if (kh1_cmd_atfree == 2) {
                kh1_cmd_atfree_n[8]++;
                atf_check_run(v, r->in_xi, n, vlo, vhi);
                if (atf_ok(r, d, v, mats, nmat, 0, 0, 0) != 1) kh1_cmd_atfree_n[9]++; /* (the memo's answer the same) */
                atf_chk = 1; /* (natjc: its chunk's other runs checked too) */
                atf_vlo = vlo;
                atf_vhi = vhi;
            } else {
                d = atf_of(r, d, &nd);
                atf_took = 1;
                kh1_cmd_atfree_n[0]++;
                kh1_cmd_atfree_n[1] += n;
            }
        }
    }
    if (skin == 3 && kh1_cmd_atfobj && kh1_cmd_atfree && d->n == 1 && !d->setup && !d->atest.date &&
        d->pipe[0].shader.discard == KH1_DISCARD_FAIL) /* (#470, above: noted, chosen in atf_obj_frame) */
        atf_lit(r, d, v, n, mats, &flo, &fhi);
    if (d->pipe[0].shader.tex && !atf_took) d = lin_of(r, d, &nd); /* (2026-11-14, keymemo: once a state) */
    if (r->in_xj ? 0 /* (natbjoin: a chain's draw is a command of its own) */
        : r->in_xi ? kh1_cmd_natvbjoin && skin != 6 && vb_join(r, d, p, v, r->in_xi, n, mats, nmat, r->in_home, cull, skin)
                   : kh1_cmd_natjoin && nat_join(r, d, p, v, n, mats, nmat, cull, skin)) {
        if (skin == 3) atf_note(&r->cmd[r->cur], 1, flo, fhi); /* (#470) */
        if (skin == 3 && kh1_cmd_atfstat) atfstat_lit(&r->cmd[r->cur], 1);
        CMD_MARK(4);
        return 1;
    }
    CMD_MARK(4);
    kh1_batch_break(&r->b); /* nothing before joins it */
    r->in_d = d;
    r->in_p = p;
    r->in_v = v;
    r->in_n = n;
    r->in_skin = skin;
    xj_native = 1;
    i = d->n ? (u32)kh1_batch_prim_key(&r->b, d, p, key_of(r, d, p, &kt), n, 0) : 0;
    xj_native = 0;
    if (!i || r->cur < 0 || r->dropped) { /* a state that draws nothing, or no room */
        r->in_skin = 0;
        kh1_batch_break(&r->b);
        CMD_MARK(5);
        return 0;
    }
    CMD_MARK(5);
    r->in_skin = 0;
    c = &r->cmd[r->cur];
    c->mlo = (u8)r->in_home; /* (0 but for a cached run) */
    c->nmat = (u8)(r->in_home + nmat);
    c->skin = (u8)skin;
    if (skin == 3) atf_note(c, 0, flo, fhi); /* (#470) */
    c->cull = (u8)(cull & ~KH1_NAT_LIN);
    u = (u8 *)kh1_ring_alloc(&r->uring, bytes, KH1_RING_UNIFORM_SLOT);
    if (u) {
        memcpy(u, mats, bytes);
        c->moff = (u32)(u - (r->uring.base + r->uring.cur * r->uring.slot));
    } else {
        c->lost = 1;
    }
    if (skin == 3 && kh1_cmd_atfstat) atfstat_lit(c, 0);
    kh1_batch_break(&r->b); /* nor anything after */
    CMD_MARK(6);
    return !c->lost;
}

void kh1_cmd_break(KH1CmdRec *r) { kh1_batch_break(&r->b); }
void kh1_cmd_ustretch(KH1CmdRec *r, s32 w) {
    if (w == r->ustr) return;
    kh1_batch_break(&r->b);
    r->ustr = w;
}

/* session 127: a transfer command at the end of the list (0 when the table is full) */
static KH1Cmd *xfer_cmd(KH1CmdRec *r, u32 kind) {
    KH1Cmd *c;
    jb_close(r); /* (0.0.63, natjcb) */
    if (r->ncmd == KH1_CMD_MAX) { r->dropped++; return 0; }
    c = &r->cmd[r->ncmd++];
    memset(c, 0, sizeof *c);
    c->k = &kh1_cmd_nostate.k; /* (cmdptr: a transfer's key and state read as zeros) */
    c->d = &kh1_cmd_nostate.d;
    c->kind = (u8)kind;
    c->pass = r->npass ? r->npass - 1 : ~0u;
    c->tslot = c->pslot = -1;
    c->x.slot = -1;
    return c;
}

void kh1_cmd_upload(KH1CmdRec *r, u32 dir, u32 bb_lo, u32 bb_hi, u32 pos_lo, u32 pos_hi, u32 reg_lo, u32 reg_hi) {
    KH1Cmd *c;
    kh1_batch_break(&r->b);
    c = xfer_cmd(r, dir == 2 ? KH1_CMD_COPY : KH1_CMD_UPLOAD);
    if (!c) return;
    c->x.bb_lo = bb_lo;
    c->x.bb_hi = bb_hi;
    c->x.sx = (u16)(pos_lo & 2047);
    c->x.sy = (u16)(pos_lo >> 16 & 2047);
    c->x.dx = (u16)(pos_hi & 2047);
    c->x.dy = (u16)(pos_hi >> 16 & 2047);
    c->x.w = (u16)(reg_lo & 0xFFF);
    c->x.h = (u16)(reg_hi & 0xFFF);
    c->x.dst = tgt_at(r, bb_hi & 0x3FFF, bb_hi >> 16 & 63, bb_hi >> 24 & 63, c->x.dx, c->x.dy, c->x.w, c->x.h);
    if (dir == 2) c->x.src = tgt_at(r, bb_lo & 0x3FFF, bb_lo >> 16 & 63, bb_lo >> 24 & 63, c->x.sx, c->x.sy, c->x.w, c->x.h);
    if (kh1_cmd_tgtpsm >= 2) {
        u8 od = tp_check(r, dir == 2, c->x.dst, bb_hi & 0x3FFF, bb_hi >> 16 & 63, bb_hi >> 24 & 63, c->x.dx, c->x.dy, c->x.w, c->x.h);
        u8 os = dir == 2 ? tp_check(r, 2, c->x.src, bb_lo & 0x3FFF, bb_lo >> 16 & 63, bb_lo >> 24 & 63, c->x.sx, c->x.sy, c->x.w, c->x.h) : 0;
        if (dir == 2) tp_split |= os || od;
        else if (od && (!r->npass || r->pass[r->npass - 1].tgt == od - 1u)) tp_split = 1;
        else if (od) tp_pwrote |= 1u << (od - 1);
    }
    if (c->x.src || dir == 2) {
        if (c->x.src || c->x.dst) r->split = 1, spl_note(r, 2, (bb_hi & 0x3FFF) | (bb_hi >> 24 & 63) << 14 | (u32)(c->x.w >> 4) << 20);
    } else if (c->x.dst) { /* an upload: only into the open pass's own target (cmdbuf.h, 2026-10-31) */
        u32 t = c->x.dst - 1u;
        if (!r->npass || r->pass[r->npass - 1].tgt == t) {
            r->split = 1;
            spl_note(r, 3, (bb_hi & 0x3FFF) | (bb_hi >> 24 & 63) << 14 | (u32)(c->x.w >> 4) << 20);
        } else {
            r->pwrote |= 1u << t;
            r->frame.xfer_joins++;
        }
    }
    if (dir == 0 || dir == 2) cpu_pages(r, bb_hi & 0x3FFF, bb_hi >> 16 & 63, bb_hi >> 24 & 63, c->x.dx, c->x.dy, c->x.w, c->x.h, !c->x.src);
}

static void clut_cmd(KH1CmdRec *r, u32 tex0_lo, u32 tex0_hi, s32 slot, int fill, int load) {
    KH1Cmd *c;
    u32 psm = tex0_lo >> 20 & 63, bits8 = psm == 0x13 || psm == 0x1B;
    kh1_batch_break(&r->b);
    r->pslot = (s16)slot;
    atf_clut_src = 1; /* (natra-9 atfree: the slot's entries are what the GPU reads only when known below) */
    c = xfer_cmd(r, KH1_CMD_CLUT);
    if (!c) return;
    c->x.tex0_lo = tex0_lo;
    c->x.tex0_hi = tex0_hi;
    c->x.slot = (s16)slot;
    c->x.fill = fill != 0;
    /* the entries' rectangle at CBP: 16 x 16 for an 8-bit PSM, 8 x 2 for a 4-bit one (CSM 1) */
    atf_clut_src = 0;
    if (!load) return;
    if (cpu_pages(r, tex0_hi >> 5 & 0x3FFF, 1, 0, 0, 0, bits8 ? 16 : 8, bits8 ? 16 : 2, 2)) return; /* session 137v: GS memory's */
    c->x.src = tgt_at(r, tex0_hi >> 5 & 0x3FFF, 1, tex0_hi >> 19 & 15, 0, 0, bits8 ? 16 : 8, bits8 ? 16 : 2);
    if (kh1_cmd_tgtpsm >= 2) {
        u8 os = tp_check(r, 3, c->x.src, tex0_hi >> 5 & 0x3FFF, 1, tex0_hi >> 19 & 15, 0, 0, bits8 ? 16 : 8, bits8 ? 16 : 2);
        if (os && (!kh1_cmd_rbjoin || !r->npass || r->pass[r->npass - 1].tgt == os - 1u)) tp_split = 1;
    }
    atf_clut_src = c->x.src != 0;
    if (c->x.src) {
        if (!kh1_cmd_rbjoin || !r->npass || r->pass[r->npass - 1].tgt == c->x.src - 1u) r->split = 1, spl_note(r, 4, tex0_hi >> 5 & 0x3FFF);
        else r->frame.xfer_joins++;
    }
}

void kh1_cmd_clut(KH1CmdRec *r, u32 tex0_lo, u32 tex0_hi, s32 slot, int fill) {
    clut_cmd(r, tex0_lo, tex0_hi, slot, fill, 1);
}

void kh1_cmd_palette(KH1CmdRec *r, u32 tex0_lo, u32 tex0_hi, s32 slot, int fill) {
    clut_cmd(r, tex0_lo, tex0_hi, slot, fill, 0);
}

void kh1_cmd_texture(KH1CmdRec *r, u32 tex0_lo, u32 tex0_hi, s32 slot, int decoded, u32 texels) {
    KH1Cmd *c;
    /* the open draw binds the same TEX0 to another entry: the next primitive must open a new command */
    if (r->cur >= 0) {
        const KH1Cmd *o = &r->cmd[r->cur];
        if (o->d->pipe[0].shader.tex && o->tslot != slot && o->d->tex0_lo == tex0_lo && !((o->d->tex0_hi ^ tex0_hi) & 3))
            kh1_batch_break(&r->b);
    }
    r->tslot = (s16)slot;
    if (!decoded) return;
    c = xfer_cmd(r, KH1_CMD_TEXTURE);
    if (!c) return;
    c->x.tex0_lo = tex0_lo;
    c->x.tex0_hi = tex0_hi;
    c->x.slot = (s16)slot;
    c->x.fill = 1;
    c->x.texels = texels;
}

u32 kh1_cmd_ready(const KH1CmdRec *r) {
    if (r->held >= 0) return (u32)r->held;
    return r->cur >= 0 ? (u32)r->cur : r->ncmd;
}

const KH1GpuVert *kh1_cmd_verts(const KH1CmdRec *r, const KH1Cmd *c) {
    return (const KH1GpuVert *)(r->vring.base + r->vring.cur * r->vring.slot) + c->v0;
}

/* the pass that last drew (colour) / wrote (depth) what pass `at` needs: this frame's (index in w), or the
 * previous frame's open one, gets the reason */
static void need(KH1CmdRec *r, const s32 *w, u32 t, u8 why) {
    u32 j;
    if (t >= KH1_CMD_TARGETS) return;
    if (w[t] >= 0) {
        r->pass[w[t]].why |= why;
        return;
    }
    for (j = 0; j < r->nprev; j++)
        if (r->prev[j].tgt == t && r->prev[j].store == KH1_STORE_OPEN) r->prev[j].why |= KH1_WHY_NEXT;
}

static void dneed(KH1CmdRec *r, const s32 *dw, u32 ds) {
    u32 j;
    if (dw[ds] >= 0) {
        r->pass[dw[ds]].dwhy = 1;
        return;
    }
    for (j = 0; j < r->nprev; j++)
        if (r->prev[j].depth == ds && r->prev[j].dstore == KH1_STORE_OPEN) r->prev[j].dwhy = 1;
}

static void count_store(KH1CmdCount *f, const KH1CmdPass *p) {
    u32 b;
    if (p->store == KH1_STORE_OPEN) { f->open++; return; }
    if (p->store == KH1_STORE_STORE) {
        f->stores++;
        for (b = 0; b < 4; b++)
            if (p->why >> b & 1) f->why[b]++;
    } else {
        f->discards++;
    }
}

static void count_dstore(KH1CmdCount *f, const KH1CmdPass *p) {
    if (p->depth == KH1_DS_NONE || !p->zwrite) return;
    if (p->dstore == KH1_STORE_OPEN) f->dopen++;
    else if (p->dstore == KH1_STORE_STORE) f->dstores++;
    else f->ddiscards++;
}

/* the previous frame's open stores, now that this frame has said what it needs */
static void settle_prev(KH1CmdRec *r) {
    u32 j;
    for (j = 0; j < r->nprev; j++) {
        KH1CmdPass *p = &r->prev[j];
        if (p->store == KH1_STORE_OPEN) {
            p->store = p->why ? KH1_STORE_STORE : KH1_STORE_DISCARD;
            count_store(&r->total, p);
        }
        if (p->dstore == KH1_STORE_OPEN && p->zwrite) {
            p->dstore = p->dwhy ? KH1_STORE_STORE : KH1_STORE_DISCARD;
            count_dstore(&r->total, p);
        }
    }
    r->nprev = 0;
}

/* session 127: a transfer command at its place in the frame: a target it reads is stored for it (sampled), one it
 * writes is stored first (redrawn) and counts as drawn for the next pass's load (xw) */
static void xfer_walk(KH1CmdRec *r, const KH1Cmd *c, const s32 *w, u8 *xw) {
    KH1CmdCount *fc = &r->frame;
    switch (c->kind) {
    case KH1_CMD_UPLOAD: fc->uploads++; break;
    case KH1_CMD_COPY: fc->copies++; break;
    case KH1_CMD_CLUT: fc->cluts++; fc->pal_fills += c->x.fill; break;
    case KH1_CMD_TEXTURE: fc->textures++; fc->texels += c->x.texels; break;
    default: return;
    }
    if (c->x.src) {
        need(r, w, c->x.src - 1u, KH1_WHY_SAMPLED);
        fc->tgt_reads++;
    }
    if (c->x.dst) {
        need(r, w, c->x.dst - 1u, KH1_WHY_REDRAWN);
        xw[c->x.dst - 1] = 1;
        fc->tgt_writes++;
    }
}

int kh1_cmd_hoist = 1;
int kh1_cmd_rbjoin; /* 0.0.23 (cmdbuf.h) */

/* 2026-10-31: kh1_cmd_hoist.  A pass on target T, then passes on other targets (the group G), then T again with the
 * same depth buffer: the GPU ends T's scene for G and loads T's colour and depth again after it (the Dive: the
 * shadow's two small passes between the 3D scene and its tail, ~2 MiB of tile loads and stores a picture).  When G
 * and T's first pass do not touch each other's work, G's commands (with the transfers just before them) go ahead of
 * T's first pass and the two T passes become one.  Not touching: G samples, reads or writes neither T nor T's depth
 * buffer; T's first pass samples no target G draws or samples and copies from none; neither side's texture or
 * palette uploads land in a slot the other side's draws use or uploads into (their order would change what a draw
 * sees).  An upload T's first pass made into a target G draws or samples (the Dive: the shadow buffer's base image,
 * sent during the 3D scene since it no longer ends it) is G's: it goes ahead with G, in its order */
static int g_upload(const KH1Cmd *c, u32 g, u8 T) {
    return (c->kind == KH1_CMD_UPLOAD || c->kind == KH1_CMD_COPY) && c->x.dst && c->x.dst - 1u != T &&
           (g >> (c->x.dst - 1u) & 1) && (!c->x.src || c->x.src - 1u != T);
}
static void cmd_swap(KH1Cmd *a, KH1Cmd *b) {
    KH1Cmd t = *a;
    *a = *b;
    *b = t;
}
static void cmd_rev(KH1CmdRec *r, u32 a, u32 b) { /* [a, b) reversed */
    while (a + 1 < b) cmd_swap(&r->cmd[a++], &r->cmd[--b]);
}
/* 2026-11-01 (native-plan.md stage 1: on the Vita the frame op's passes took ~0.55 s of the GPU thread's 2.8 s, and on
 * the host 75 % of their instructions were cmd_swap, hoist's three reversals of whole KH1Cmds): [s, mid) [mid, e) ->
 * [mid, e) [s, mid) through a scratch copy, each command moved once or twice where the reversals swapped it twice
 * (three copies a swap).  The same order of commands.  kh1_cmd_fastrot 0 (config.txt recfast=0) keeps the swaps */
int kh1_cmd_fastrot = 1;
static KH1Cmd rot_tmp[KH1_CMD_MAX];
static void cmd_rot(KH1CmdRec *r, u32 s, u32 mid, u32 e) {
    u32 a = mid - s, b = e - mid;
    if (!a || !b) return;
    if (a <= b) {
        memcpy(rot_tmp, &r->cmd[s], a * sizeof *rot_tmp);
        memmove(&r->cmd[s], &r->cmd[mid], b * sizeof *rot_tmp);
        memcpy(&r->cmd[s + b], rot_tmp, a * sizeof *rot_tmp);
    } else {
        memcpy(rot_tmp, &r->cmd[mid], b * sizeof *rot_tmp);
        memmove(&r->cmd[s + b], &r->cmd[s], a * sizeof *rot_tmp);
        memcpy(&r->cmd[s], rot_tmp, b * sizeof *rot_tmp);
    }
}
static int slot_clash(const KH1Cmd *x, const KH1Cmd *y) { /* x's upload against y's draw or upload */
    if (x->kind == KH1_CMD_TEXTURE && x->x.slot >= 0)
        return (y->kind == KH1_CMD_DRAW && y->tslot == x->x.slot) || (y->kind == KH1_CMD_TEXTURE && y->x.slot == x->x.slot);
    if (x->kind == KH1_CMD_CLUT && x->x.slot >= 0 && x->x.fill)
        return (y->kind == KH1_CMD_DRAW && y->pslot == x->x.slot) ||
               (y->kind == KH1_CMD_CLUT && y->x.fill && y->x.slot == x->x.slot);
    return 0;
}
static u32 hoist_g; /* hoist_ok's G targets (drawn, written or sampled) */
static u32 hoist_why; /* (KH1_HOST_SPLITS: hoist_ok's refusal, 1.. in order) */
u32 kh1_cmd_hoist_no[16];
static int hoist_ok(const KH1CmdRec *r, u32 a, u32 b) {
    const KH1CmdPass *m = &r->pass[a], *t = &r->pass[b];
    u32 s = m->cmd0, mid = m->cmd0 + m->ncmd, e = r->pass[b - 1].cmd0 + r->pass[b - 1].ncmd, i, j, gt = 0, gs = 0;
    u8 T = m->tgt;
    if (T >= KH1_CMD_TARGETS || t->w != m->w || t->h != m->h) return (hoist_why = 1, 0);
    for (i = a + 1; i < b; i++) {
        const KH1CmdPass *g = &r->pass[i];
        if (g->tgt >= KH1_CMD_TARGETS || g->tgt == T) return (hoist_why = 2, 0);
        if (g->depth != KH1_DS_NONE && (g->depth == m->depth || g->depth == t->depth)) return (hoist_why = 3, 0);
        gt |= 1u << g->tgt;
    }
    for (i = mid; i < e; i++) { /* G (and the transfers before it) */
        const KH1Cmd *c = &r->cmd[i];
        if (c->kind == KH1_CMD_DRAW && c->samples) {
            if (c->samples - 1u == T) return (hoist_why = 4, 0);
            gs |= 1u << (c->samples - 1u);
        }
        if (c->kind != KH1_CMD_DRAW && ((c->x.src && c->x.src - 1u == T) || (c->x.dst && c->x.dst - 1u == T))) return (hoist_why = 5, 0);
        if (c->kind != KH1_CMD_DRAW && c->x.dst) gt |= 1u << (c->x.dst - 1u);
    }
    for (i = s; i < mid; i++) { /* T's first pass */
        const KH1Cmd *c = &r->cmd[i];
        if (c->kind == KH1_CMD_DRAW && c->samples && ((gt | gs) >> (c->samples - 1u) & 1)) return (hoist_why = 6, 0);
        if (c->kind != KH1_CMD_DRAW && c->x.src && ((gt | gs) >> (c->x.src - 1u) & 1)) return (hoist_why = 7, 0);
        if (c->kind != KH1_CMD_DRAW && c->x.dst && ((gt | gs) >> (c->x.dst - 1u) & 1) && !g_upload(c, gt | gs, T)) return (hoist_why = 8, 0);
        for (j = mid; j < e; j++)
            if (slot_clash(c, &r->cmd[j]) || slot_clash(&r->cmd[j], c)) return (hoist_why = 9, 0);
    }
    /* the T passes' join: the transfers between them leave T alone */
    for (i = e; i < t->cmd0; i++) {
        const KH1Cmd *c = &r->cmd[i];
        if (c->kind != KH1_CMD_DRAW && ((c->x.src && c->x.src - 1u == T) || (c->x.dst && c->x.dst - 1u == T))) return (hoist_why = 10, 0);
    }
    hoist_g = gt | gs;
    return 1;
}
static void hoist(KH1CmdRec *r) {
    u32 a, b, i, j, k;
    if (r->dropped) return;
    for (a = 0; a + 2 < r->npass; a++) {
        KH1CmdPass *m = &r->pass[a], keep;
        u32 s, mid, e, n;
        for (b = a + 1; b < r->npass && r->pass[b].tgt != m->tgt; b++) ;
        if (b == r->npass || b == a + 1) continue;
        if (r->pass[b].rt != m->rt || r->pass[b].psm != m->psm || r->pass[b].fbp != m->fbp || r->pass[b].fbw != m->fbw) {
            if (spl_on()) kh1_cmd_hoist_no[13]++;
            continue;
        }
        if (m->depth != KH1_DS_NONE && r->pass[b].depth != KH1_DS_NONE && m->depth != r->pass[b].depth) {
            if (spl_on()) kh1_cmd_hoist_no[14]++;
            continue;
        }
        if (m->cmd0 + m->ncmd > r->pass[a + 1].cmd0) { if (spl_on()) kh1_cmd_hoist_no[15]++; continue; }
        if (!hoist_ok(r, a, b)) { if (spl_on()) kh1_cmd_hoist_no[hoist_why < 15 ? hoist_why : 0]++; continue; }
        s = m->cmd0;
        mid = m->cmd0 + m->ncmd;
        e = r->pass[b - 1].cmd0 + r->pass[b - 1].ncmd;
        /* the commands: [s, mid) [mid, e) -> [mid, e) [s, mid) */
        n = e - mid;
        if (kh1_cmd_fastrot) {
            cmd_rot(r, s, mid, e);
            /* G's uploads from T's first pass ahead of G, in their order: [s, s + k), the others after them in
             * theirs (what the swaps below do), each command moved once */
            for (i = s + n, k = 0; i < e; i++)
                if (g_upload(&r->cmd[i], hoist_g, m->tgt)) k++;
            if (k) {
                u32 up = 0, rest = 0;
                for (i = s; i < e; i++) {
                    int g = i >= s + n && g_upload(&r->cmd[i], hoist_g, m->tgt);
                    if (g) rot_tmp[up++] = r->cmd[i];
                    else rot_tmp[k + rest++] = r->cmd[i];
                }
                memcpy(&r->cmd[s], rot_tmp, (e - s) * sizeof *rot_tmp);
            }
        } else {
            cmd_rev(r, s, mid);
            cmd_rev(r, mid, e);
            cmd_rev(r, s, e);
            /* G's uploads from T's first pass ahead of G, in their order: [s, s + k) */
            for (i = s + n, k = 0; i < e; i++)
                if (g_upload(&r->cmd[i], hoist_g, m->tgt)) {
                    for (j = i; j > s + k; j--) cmd_swap(&r->cmd[j], &r->cmd[j - 1]);
                    k++;
                }
        }
        keep = *m;
        for (i = a; i + 1 < b; i++) {
            r->pass[i] = r->pass[i + 1];
            r->pass[i].cmd0 -= mid - s;
            r->pass[i].cmd0 += k;
        }
        /* T's first pass now runs to its tail's end, the tail's draws and the transfers before it included */
        keep.cmd0 += n + k;
        keep.ncmd = r->pass[b].cmd0 + r->pass[b].ncmd - keep.cmd0;
        keep.ndraw += r->pass[b].ndraw;
        if (keep.depth == KH1_DS_NONE) keep.depth = r->pass[b].depth;
        keep.ztest |= r->pass[b].ztest;
        keep.zwrite |= r->pass[b].zwrite;
        keep.zseen |= r->pass[b].zseen;
        keep.feedback |= r->pass[b].feedback;
        r->pass[b - 1] = keep;
        for (i = b; i + 1 < r->npass; i++) r->pass[i] = r->pass[i + 1];
        r->npass--;
        for (i = 0; i < r->npass; i++)
            for (j = r->pass[i].cmd0; j < r->pass[i].cmd0 + r->pass[i].ncmd && j < r->ncmd; j++)
                if (r->cmd[j].kind == KH1_CMD_DRAW) r->cmd[j].pass = i;
        r->frame.hoists++;
        a = b - 2; /* the joined pass again (a++ next): its new tail may follow */
    }
}

/* 2026-11-16 (cmdbuf.h kh1_cmd_shcopy): each slot capture but the last copied into a target of its own, its sprites
 * bound to the copy, so hoist can move every shadow's passes ahead of the 3D scene */
int kh1_cmd_shcopy = 0; /* (0.0.158 on the Vita: no gain where the GPU thread is the limit; docs/shadow-copies.md) */
#define SHCOPY_MAX 15 /* copies a frame (4 until 2026-11-25: the Guard Armor fight's busiest frames capture more than 5
                       * shadows; 8 until 2026-12-13: Agrabah's room 8:19 has 11 shadows a frame, Sora, his party, two
                       * characters and the pots, so check 22 left every frame alone and the 3D scene split 11 times; the
                       * copy targets' keys hold k in bits 26-29, so 15 is the most) */
/* 2026-12-13: config.txt shcopymax= (host KH1_HOST_SHCOPYMAX), the copies a frame may take, 1 .. SHCOPY_MAX: 15 the
 * default, 8 the cap before (for the A/B) */
int kh1_cmd_shcopy_max = SHCOPY_MAX;
/* 2026-12-14 (config shchain=, host KH1_HOST_SHCHAIN; 1 the default, 0 the copies as before; docs/shadow-copies.md
 * "The chain"): each shadow's capture drawn straight into its copy, after a copy of the chain so far (the slot as the
 * frame found it for the first, the copy before for the others; the last shadow's into the slot itself, after a copy
 * of the one before).  The same pixels in every copy and in the slot (the capture blends over what the copy holds,
 * which is what the slot held), and one scene a shadow fewer: off-screen, capture into the copy, against off-screen,
 * capture, copy.  0.4.9's Agrabah 8:19 (15 shadows, 45 scenes a frame, ~0.36 ms of the GPU thread each) the reason.
 * Frames whose stretch reads or writes the slot otherwise keep the copies as before (kh1_cmd_shchain_off) */
int kh1_cmd_shchain = 1;
u32 kh1_cmd_shchain_frames, kh1_cmd_shchain_off;
u32 kh1_cmd_shchain_whyn[4]; /* why a frame was not chained: a capture pass with other than one draw; a draw sampling
                              * the slot; another draw on the slot; a transfer reading or writing it */
static int shcopy_state(const KH1CmdPass *p, KH1DrawState *d) { /* the copy's draw: a sprite, the slot as CT32 */
    KH1DrawRegs rg;
    const KH1PipeKey *q;
    memset(&rg, 0, sizeof rg);
    rg.prim = 6 | 1u << 4 | 1u << 8;                     /* a sprite, TME, FST */
    rg.frame_lo = p->fbp | (u32)p->fbw << 16;            /* CT32, FBMSK 0 */
    rg.zbuf_hi = 1;                                      /* ZMSK */
    rg.test_lo = 1u << 16 | 1u << 17;                    /* ZTE, ZTST ALWAYS; no alpha test, no DATE */
    rg.tex0_lo = (u32)p->fbp * 32 | (u32)p->fbw << 14 | 8u << 26; /* the slot's own pages, CT32, TW 8 */
    rg.tex0_hi = 8u >> 2 | 1u << 2 | 1u << 3;            /* TH 8, TCC 1, TFX DECAL */
    rg.clamp_lo = 1 | 1 << 2;                            /* CLAMP on both axes */
    kh1_drawstate_of(&rg, d);
    q = &d->pipe[0];
    if (!(d->n == 1 && !d->setup && q->cls == KH1_PA_TRIANGLES && !q->blend && q->mask == 0xF && q->ztest == KH1_ZTST_ALWAYS &&
          !q->stencil && q->shader.tex == KH1_TEXFMT_RGBA8 && !q->shader.texa && q->shader.tfx == KH1_TFX_DECAL && q->shader.tcc &&
          q->shader.fst && !q->shader.fog && !q->shader.fetch && !q->shader.discard && !q->shader.su && !q->shader.sv &&
          !q->shader.setup))
        return 0;
    d->pipe[0].shader.tfx = KH1_TFX_COPY; /* the texel as it is: a target's alpha is not a texture's (shadergen.h) */
    d->pipe[0].zwrite = 0;
    return 1;
}
/* 2026-11-16, second form (docs/shadow-copies.md "On the Vita"): the first form inserted each copy where it goes (a
 * memmove of every command after it) and left hoist one rotation of the 3D pass a shadow; with KH1Cmd's 540 bytes that
 * was over 1 MB a frame on the GPU thread with five shadows (the recording 965 against 751 ms a window).  Now the plan
 * is made first and the stretch from the 3D pass M before the first capture to the 3D pass after the last one is
 * rebuilt once: its other commands (the shadows' passes, the copies after their captures, every transfer) in their
 * order, then all its 3D draws in theirs as one pass.  hoist then moves the shadows ahead of M in one rotation, the one
 * it made before for the first shadow alone.  The 3D draws only move later, past commands that write nothing they
 * read (checked: their sampled target, texture entry, palette slot), and nothing else in the stretch touches the 3D
 * target or its depth buffer; otherwise nothing is done */
static KH1CmdPass shc_pass[KH1_CMD_PASSES];
u32 kh1_cmd_shcopy_why; /* the last frame shcopy left alone: which check (cmdbuf.h) */
u32 kh1_cmd_shcopy_whyn[KH1_SHCOPY_WHYS], kh1_cmd_shcopy_n, kh1_cmd_shcopy_frames;
/* 2026-11-24 (config shcopyone=, default 1): frames whose captures go to more than one slot copy the busiest slot's;
 * 0 leaves them alone (check 3, as before) */
int kh1_cmd_shcopy_one = 1;
u32 kh1_cmd_shcopy_slots; /* frames with captures into more than one slot */
u32 kh1_cmd_shcopy_capmax; /* the most captures into one slot in a frame (the watchdog resets it) */
static u32 shc_c0[KH1_CMD_PASSES]; /* a moved pass's new cmd0 (~0u: not seen) */

/* 2026-12-08 (cmdbuf.h kh1_cmd_grabjoin; docs/shadow-copies.md "The cloak's grabs"): Stealth Sneak's cloak (mdlgs.c's
 * D_00351C40 packet, a model drawn with fl & 8) grabs the whole 3D target into the slot before each cloaked part, a
 * sprite shrinking 512 x 384 to 128 x 128, and the part then samples the slot (P19/P20 with s, t from its screen
 * position).  Each grab samples the 3D target, so its scene ends before every one: ~11-14 scenes a frame, the GPU
 * thread the limit (0.0.266: ~21 fps).  A grab identical to the chain's first (the same draw state and vertices, into
 * the same slot, from the same 3D target) with nothing between the two but draws on that 3D target is dropped, and
 * the 3D passes on its two sides joined: every part samples the chain's first grab.  What a later part misses is the
 * earlier cloaked parts drawn over the background (the PS2 shows them through it); the background itself is the same */
int kh1_cmd_grabjoin = 1;
int kh1_cmd_grabcanvas = 1; /* (cmdbuf.h: used where a draw's sk is set, above) */
u32 kh1_cmd_grabcanvas_n;
u32 kh1_cmd_grabjoin_seen, kh1_cmd_grabjoin_n, kh1_cmd_grabjoin_frames, kh1_cmd_grabjoin_max;
static u8 gj_drop[KH1_CMD_PASSES];
/* the 3D target index whose whole screen pass i grabs into the slot (one draw sampling a KH1_RT_MAIN target), else -1 */
static int grab_of(const KH1CmdRec *r, u32 i) {
    const KH1CmdPass *p = &r->pass[i];
    const KH1Cmd *c;
    u32 s, j;
    if (p->rt != KH1_RT_SLOT || p->ncmd != 1 || p->ndraw != 1 || p->copy || p->cmd0 >= r->ncmd) return -1;
    c = &r->cmd[p->cmd0];
    if (c->kind != KH1_CMD_DRAW || !c->samples || !c->hasv || c->nmat || c->lost) return -1;
    s = c->samples - 1u;
    if (s == p->tgt) return -1;
    for (j = 0; j < r->npass; j++)
        if (r->pass[j].tgt == s) return r->pass[j].rt == KH1_RT_MAIN ? (int)s : -1;
    return -1;
}
static int grab_same(const KH1CmdRec *r, const KH1Cmd *a, const KH1Cmd *b) {
    if (a->nv != b->nv || a->prims != b->prims || a->samples != b->samples || a->wtex != b->wtex || a->sk != b->sk ||
        a->skin != b->skin || a->xv || b->xv)
        return 0;
    if (a->d != b->d && memcmp(a->d, b->d, sizeof *a->d)) return 0;
    if (a->k != b->k && memcmp(a->k, b->k, sizeof *a->k)) return 0;
    return a->v0 == b->v0 || !memcmp(kh1_cmd_verts(r, a), kh1_cmd_verts(r, b), a->nv * sizeof(KH1GpuVert));
}
static void grabjoin(KH1CmdRec *r) {
    u32 i, j, a = ~0u, nd = 0, seen = 0, ok, op, rm;
    int ta = -1;
    if (r->dropped || r->npass < 3) return;
    for (i = 0; i + 1 < r->npass; i++)
        if (r->pass[i].cmd0 + r->pass[i].ncmd > r->pass[i + 1].cmd0) return; /* (the passes in command order) */
    memset(gj_drop, 0, r->npass);
    for (i = 0; i < r->npass; i++) {
        int t = grab_of(r, i);
        u32 g;
        if (t < 0) continue;
        seen++;
        g = r->pass[i].cmd0;
        if (a != ~0u && t == ta && i >= 1 && i + 1 < r->npass && r->pass[a].tgt == r->pass[i].tgt &&
            r->pass[i - 1].tgt == (u32)t && r->pass[i + 1].tgt == (u32)t &&
            r->pass[i - 1].cmd0 + r->pass[i - 1].ncmd == g && r->pass[i + 1].cmd0 == g + 1 &&
            grab_same(r, &r->cmd[r->pass[a].cmd0], &r->cmd[g])) {
            /* between the anchor and this grab: draws on the 3D target only (no transfer, no other pass), and the
             * grabs dropped already */
            for (j = r->pass[a].cmd0 + 1; j < g; j++) {
                const KH1Cmd *c = &r->cmd[j];
                if (c->kind != KH1_CMD_DRAW || c->pass >= r->npass) break;
                if (r->pass[c->pass].tgt != (u32)t && !gj_drop[c->pass]) break;
            }
            if (j == g) { gj_drop[i] = 1; nd++; continue; }
        }
        a = i, ta = t;
    }
    kh1_cmd_grabjoin_seen += seen;
    if (!nd) return;
    kh1_cmd_grabjoin_n += nd;
    kh1_cmd_grabjoin_frames++;
    if (nd > kh1_cmd_grabjoin_max) kh1_cmd_grabjoin_max = nd;
    if (kh1_cmd_grabjoin != 1) return; /* (2: counted only) */
    /* the commands without the dropped grabs' (in place: only removed), then the passes, each dropped grab's two
     * sides one pass */
    for (j = ok = rm = 0, i = 0; j < r->ncmd; j++) {
        while (i < r->npass && r->pass[i].cmd0 + r->pass[i].ncmd <= j) i++;
        if (i < r->npass && gj_drop[i] && j == r->pass[i].cmd0) continue;
        if (ok != j) r->cmd[ok] = r->cmd[j];
        ok++;
    }
    for (i = op = 0; i < r->npass; i++) {
        KH1CmdPass p = r->pass[i];
        if (gj_drop[i]) { rm++; continue; }
        p.cmd0 -= rm;
        if (i >= 1 && gj_drop[i - 1] && op) { /* the 3D pass after a dropped grab joins the one before it */
            KH1CmdPass *t = &r->pass[op - 1];
            t->ncmd += p.ncmd;
            t->ndraw += p.ndraw;
            if (t->depth == KH1_DS_NONE) t->depth = p.depth;
            t->ztest |= p.ztest;
            t->zwrite |= p.zwrite;
            t->zseen |= p.zseen;
            t->feedback |= p.feedback;
            continue;
        }
        r->pass[op++] = p;
    }
    r->ncmd = ok;
    r->npass = op;
    for (i = 0; i < r->npass; i++)
        for (j = r->pass[i].cmd0; j < r->pass[i].cmd0 + r->pass[i].ncmd && j < r->ncmd; j++)
            if (r->cmd[j].kind == KH1_CMD_DRAW) r->cmd[j].pass = i;
}
/* 2026-12-15 (config shatlas=, host KH1_HOST_SHATLAS; 1 the default, 0 the chain alone; docs/shadow-copies.md "The atlas"):
 * after a chained frame, each shadow's off-screen pass but the last drawn into a target of its own (the copy target
 * the chain had for it, its picture kept), and every capture taken out of its pass: the slot's copies become regions
 * of one target (the atlas, regions H tall one under another, its memory main RAM on the Vita), all drawn in one
 * scene, region k the slot as the frame found it then captures 0 .. k; the slot's own pass then the frame's N captures
 * over the slot.  The 3D target's sprites that sampled copy k sample the atlas's region k (sreg).  Every region holds
 * what copy k held, the slot what it held; 0.4.15's 8:19 (gputime=1): the captures' scenes ~0.5 ms of the GPU each.
 * Scenes a frame: N off-screen + 2 against 2N.  Off by default since 0.4.20: on the Vita it crashed three builds
 * running (0.4.17-0.4.19, GXM render targets and depth memory) and 0.4.19 made 8:19 slower (18.5-21.5 fps against
 * the chain's 25.5), docs/shadow-copies.md */
int kh1_cmd_shatlas = 0;
u32 kh1_cmd_shatlas_frames, kh1_cmd_shatlas_whyn[8];
static u32 shc_pc[SHCOPY_MAX + 1]; /* (shcopy, chained: each capture's pass index after its rebuild) */
static u32 sha_own[KH1_CMD_MAX];
#define SHA_NO(w) do { kh1_cmd_shatlas_whyn[w]++; return; } while (0)
u32 kh1_cmd_shatlas_sub[8]; /* check 1's parts: a: capture passes out of order, b: off-screen / capture layout, c: draws in
                            * the capture pass, d: capture pass not on its copy, e: stretch too long, f: passes overlap */
char kh1_cmd_shatlas_dump[1024]; /* the first frame refused by check 1: its stretch's passes */
static void sha_dump(const KH1CmdRec *r, u32 n, u32 sub, u32 k) {
    u32 i, o, a, b;
    kh1_cmd_shatlas_sub[sub]++;
    if (kh1_cmd_shatlas_dump[0]) return;
    a = shc_pc[0] ? shc_pc[0] - 1 : 0;
    b = shc_pc[n - 1];
    o = (u32)sprintf(kh1_cmd_shatlas_dump, "check 1%c at capture %u of %u; captures' passes", 'a' + (int)sub, k, n);
    for (i = 0; i < n && o < 300; i++) o += (u32)sprintf(kh1_cmd_shatlas_dump + o, " %u", shc_pc[i]);
    o += (u32)sprintf(kh1_cmd_shatlas_dump + o, "; passes %u..%u (tgt/draws/cmds/copy):", a, b);
    for (i = a; i <= b && i < r->npass && o < 700; i++)
        o += (u32)sprintf(kh1_cmd_shatlas_dump + o, " %u:%u/%u/%u@%u/%u", i, r->pass[i].tgt, r->pass[i].ndraw, r->pass[i].ncmd,
                          r->pass[i].cmd0, r->pass[i].copy);
    if (k < n && shc_pc[k] && shc_pc[k] < r->npass) { /* the capture's pass's commands: kind (d draw, t transfer), samples */
        const KH1CmdPass *P = &r->pass[shc_pc[k]], *O = &r->pass[shc_pc[k] - 1];
        o += (u32)sprintf(kh1_cmd_shatlas_dump + o, "; cmds %u..%u:", O->cmd0, P->cmd0 + P->ncmd);
        for (i = O->cmd0; i < P->cmd0 + P->ncmd && i < r->ncmd && o < 750; i++)
            o += (u32)sprintf(kh1_cmd_shatlas_dump + o, " %c%u", r->cmd[i].kind == KH1_CMD_DRAW ? 'd' : 't',
                              r->cmd[i].kind == KH1_CMD_DRAW ? r->cmd[i].samples : r->cmd[i].x.dst);
    }
}
#define SHA_N1(sub, k) do { sha_dump(r, n, sub, k); SHA_NO(1); } while (0)
static int shcopy_state(const KH1CmdPass *p, KH1DrawState *d);
static void shatlas(KH1CmdRec *r, u32 n, const u32 *ct, u32 x) {
    u32 k, j, i, q, Bt = ~0u, A, H, W, R0, R1, nreg = n - 1, hreg, nadd, ok = 0, np = 0, pa = 0, total;
    u32 cap_c[SHCOPY_MAX + 1], cap_d[SHCOPY_MAX + 1], cpv[SHCOPY_MAX], shv[SHCOPY_MAX][SHCOPY_MAX];
    s32 delta;
    const KH1CmdPass *S;
    KH1CmdPass sp;
    KH1DrawState cd;
    KH1CmdState *ccs[SHCOPY_MAX], *scs[SHCOPY_MAX][SHCOPY_MAX];
    u8 *cu;
    f32 *pu;
    static const s8 cx[6] = { 0, 1, 0, 1, 1, 0 }, cy[6] = { 0, 0, 1, 0, 1, 1 };
    if (!kh1_cmd_shatlas || n < 3 || n > SHCOPY_MAX) return;
    S = &r->pass[shc_pc[n - 1]]; /* the slot's pass: the chain's copy draw, its transfers, the last capture */
    W = S->w;
    H = S->h;
    if (S->tgt != x || S->copy || !W || !H || W > 1024 || H * nreg > 4096) SHA_NO(0);
    for (k = 0; k < n; k++) {
        const KH1CmdPass *P = &r->pass[shc_pc[k]], *O;
        const KH1Cmd *c;
        u32 nd = 0;
        if (!shc_pc[k] || (k && shc_pc[k] <= shc_pc[k - 1] + 1)) SHA_N1(0, k);
        O = &r->pass[shc_pc[k] - 1];
        /* (the off-screen pass, then the capture's; transfers alone may sit between them, outside both: the chain's rebuild
         * keeps a pass's old command count, so a pass that gained transfers ends before them.  They keep their place) */
        if (O->cmd0 + O->ncmd > P->cmd0 || P->ndraw != 2 || O->copy || P->cmd0 + P->ncmd > r->ncmd) SHA_N1(1, k);
        for (j = O->cmd0 + O->ncmd; j < P->cmd0; j++)
            if (r->cmd[j].kind == KH1_CMD_DRAW) SHA_N1(1, k);
        cap_c[k] = cap_d[k] = ~0u;
        for (j = P->cmd0; j < P->cmd0 + P->ncmd; j++)
            if (r->cmd[j].kind == KH1_CMD_DRAW) {
                if (!nd++) cap_c[k] = j;
                else cap_d[k] = j;
            }
        if (nd != 2 || cap_c[k] != P->cmd0 || cap_d[k] + 1 != P->cmd0 + P->ncmd) SHA_N1(2, k);
        c = &r->cmd[cap_d[k]];
        if (!c->samples || c->sreg || !c->hasv || c->xv || c->xi32 || c->nmat || c->lost || !c->nv || c->nv > 64 ||
            c->d->n != 1 || c->d->setup || c->d->pipe[0].shader.tex >= KH1_TEXFMT_P8 || c->sk != 0.0f ||
            (u64)c->v0 * sizeof(KH1GpuVert) + (u64)c->nv * sizeof(KH1GpuVert) > r->vring.head)
            SHA_NO(2);
        if (Bt == ~0u) Bt = c->samples - 1u;
        else if (c->samples - 1u != Bt) SHA_NO(2);
        if (O->tgt != Bt) SHA_NO(3);
        if (k + 1 < n && (P->tgt != ct[k] || ct[k] >= KH1_CMD_TARGETS)) SHA_N1(3, k);
    }
    if (Bt >= KH1_CMD_TARGETS || Bt == x) SHA_NO(3);
    R0 = r->pass[shc_pc[0] - 1].cmd0;
    R1 = S->cmd0 + S->ncmd;
    if (R1 - R0 > KH1_CMD_MAX) SHA_N1(4, 0);
    /* the stretch's commands by pass (~0u: none); passes in order, none overlapping */
    for (j = R0; j < R1; j++) sha_own[j - R0] = ~0u;
    for (i = shc_pc[0] - 1; i <= shc_pc[n - 1]; i++) {
        const KH1CmdPass *p = &r->pass[i];
        int own = 0;
        if (i > shc_pc[0] - 1 && p->cmd0 < r->pass[i - 1].cmd0 + r->pass[i - 1].ncmd) SHA_N1(5, i);
        if (p->cmd0 < R0 || p->cmd0 + p->ncmd > R1) SHA_N1(5, i);
        for (j = p->cmd0; j < p->cmd0 + p->ncmd; j++) sha_own[j - R0] = i;
        for (k = 0; k < n; k++)
            if (i == shc_pc[k] || i + 1 == shc_pc[k]) own = 1;
        if (!own && (p->tgt == Bt || p->tgt == x)) SHA_NO(4);
        for (k = 0; !own && k + 1 < n; k++)
            if (p->tgt == ct[k]) SHA_NO(4);
    }
    /* nothing else in the stretch reads B or a copy: B now holds only the last shadow's picture, copy k only its own */
    for (j = R0; j < R1; j++) {
        const KH1Cmd *c = &r->cmd[j];
        u32 pi = sha_own[j - R0];
        int own = 0;
        for (k = 0; k < n; k++)
            if (pi == shc_pc[k] || pi + 1 == shc_pc[k]) own = 1;
        if (c->kind == KH1_CMD_DRAW) {
            if (c->samples == Bt + 1 && !own) SHA_NO(4);
            for (k = 0; k + 1 < n; k++)
                if (c->samples == ct[k] + 1 && j != cap_c[k + 1]) SHA_NO(4);
        } else {
            if (c->x.src == Bt + 1 || c->x.dst == Bt + 1) SHA_NO(4);
            for (k = 0; k + 1 < n; k++)
                if (c->x.src == ct[k] + 1 || c->x.dst == ct[k] + 1) SHA_NO(4);
        }
    }
    nadd = nreg + nreg * (nreg + 1) / 2; /* the regions' copies, region k's captures 0 .. k */
    delta = (s32)(nadd + n) - (s32)(2 * n);
    if ((s32)r->ncmd + delta > KH1_CMD_MAX || r->npass + 2 > KH1_CMD_PASSES) SHA_NO(5);
    A = tgt_find(r, tgt_key(S->rt, S->fbp, S->fbw) | 1u << 30 | 15u << 26, 1); /* (bits 26-30: the copies' are 0 .. 14) */
    if (A == ~0u || A == x || A == Bt) SHA_NO(5);
    if (!shcopy_state(S, &cd)) SHA_NO(6);
    /* the atlas pass's uniform, the copies' zeroed one, the regions' vertices and records */
    pu = (f32 *)kh1_ring_alloc(&r->uring, KH1_RING_UNIFORM_SLOT, KH1_RING_UNIFORM_SLOT);
    cu = pu ? (u8 *)kh1_ring_alloc(&r->uring, KH1_RING_UNIFORM_SLOT, KH1_RING_UNIFORM_SLOT) : 0;
    if (!cu) SHA_NO(6);
    pu[0] = 2.0f / (f32)W;
    { /* 0.4.17's crash at Agrabah's 8:19: an atlas of nreg regions made the backend allocate a new one (and vitaGL a
       * new GXM render target, freed 4 frames later) each time the number of shadows changed, 102 times, until GXM
       * had no render target left (SCE_GXM_ERROR_OUT_OF_RENDER_TARGETS) for a shadow's buffer.  The atlas only grows:
       * as tall as the most regions it has held at this region height; the regions past nreg are not drawn or read */
        static u32 sha_hh, sha_hreg;
        if (H != sha_hh) sha_hh = H, sha_hreg = 0;
        if (nreg > sha_hreg) sha_hreg = nreg;
        hreg = sha_hreg;
    }
    pu[1] = 2.0f / (f32)(H * hreg);
    pu[2] = pu[3] = -1.0f;
    memset(cu, 0, KH1_RING_UNIFORM_SLOT);
    for (k = 0; k < nreg; k++) {
        KH1GpuVert *v = (KH1GpuVert *)kh1_ring_alloc(&r->vring, 6u * (u32)sizeof(KH1GpuVert), (u32)sizeof(KH1GpuVert));
        KH1BatchKey kk;
        if (!v) SHA_NO(6);
        for (j = 0; j < 6; j++) { /* past the region's edges all round (its scissor keeps it in), s and t over the slot */
            f32 mg = 8.0f;
            memset(&v[j], 0, sizeof v[j]);
            v[j].x = cx[j] ? (f32)W + mg : -mg;
            v[j].y = cy[j] ? (f32)H + mg : -mg;
            v[j].s = v[j].x / (f32)W;
            v[j].t = v[j].y / (f32)H;
            v[j].y += (f32)(k * H);
            v[j].q = 1.0f;
            v[j].rgba[0] = v[j].rgba[1] = v[j].rgba[2] = v[j].rgba[3] = 0x80;
        }
        cpv[k] = (u32)((u8 *)v - (r->vring.base + r->vring.cur * r->vring.slot)) / (u32)sizeof(KH1GpuVert);
        memset(&kk, 0, sizeof kk);
        kk.pipe[0] = cd.pipe[0];
        kk.sampler = cd.sampler;
        kk.rt = S->rt;
        kk.psm = S->psm;
        kk.depth = KH1_DS_NONE;
        kk.fbp = S->fbp;
        kk.fbw = S->fbw;
        kk.sy0 = (s32)(k * H);
        kk.sx1 = (s32)W;
        kk.sy1 = (s32)((k + 1) * H);
        ccs[k] = st_take(r, &kk, &cd);
        if (!ccs[k]) SHA_NO(6);
        for (q = 0; q <= k; q++) { /* capture q in region k: its vertices and scissor moved down k regions */
            const KH1Cmd *c = &r->cmd[cap_d[q]];
            const KH1GpuVert *sv = (const KH1GpuVert *)(const void *)(r->vring.base + r->vring.cur * r->vring.slot + (u64)c->v0 * sizeof(KH1GpuVert));
            KH1GpuVert *w = (KH1GpuVert *)kh1_ring_alloc(&r->vring, c->nv * (u32)sizeof(KH1GpuVert), (u32)sizeof(KH1GpuVert));
            if (!w) SHA_NO(6);
            for (j = 0; j < c->nv; j++) {
                w[j] = sv[j];
                w[j].y += (f32)(k * H);
            }
            shv[k][q] = (u32)((u8 *)w - (r->vring.base + r->vring.cur * r->vring.slot)) / (u32)sizeof(KH1GpuVert);
            kk = *c->k;
            if (kk.sy0 < 0) kk.sy0 = 0;
            if (kk.sy1 > (s32)H) kk.sy1 = (s32)H;
            if (kk.sx0 < 0) kk.sx0 = 0;
            if (kk.sx1 > (s32)W) kk.sx1 = (s32)W;
            kk.sy0 += (s32)(k * H);
            kk.sy1 += (s32)(k * H);
            scs[k][q] = st_take(r, &kk, c->d);
            if (!scs[k][q]) SHA_NO(6);
        }
    }
    /* the stretch rebuilt in rot_tmp and its passes in shc_pass */
    for (i = 0; i < shc_pc[0] - 1; i++) shc_pass[np++] = r->pass[i];
    for (j = R0; j < R1; j++) {
        u32 pi = sha_own[j - R0];
        int kc = -1, ko = -1;
        const KH1Cmd *c = &r->cmd[j];
        for (k = 0; k < n; k++) {
            if (pi == shc_pc[k]) kc = (int)k;
            if (pi + 1 == shc_pc[k]) ko = (int)k;
        }
        if (pi != ~0u && j == r->pass[pi].cmd0 && kc < 0) { /* a pass begins (a capture's commands join the off-screen pass before) */
            KH1CmdPass p = r->pass[pi];
            p.cmd0 = R0 + ok;
            if (ko >= 0 && (u32)ko + 1 < n) {
                p.tgt = (u8)ct[ko];
                p.nolook = 1;
                r->tsw[ct[ko]] = r->tsw[Bt];
            }
            shc_pass[np++] = p;
            pa = np - 1;
        }
        if (kc >= 0 && (j == cap_c[kc] || j == cap_d[kc])) {
            if (j != cap_d[kc] || (u32)kc + 1 < n) continue;
        } else {
            KH1Cmd *o = &rot_tmp[ok++];
            *o = *c;
            if (ko >= 0 && (u32)ko + 1 < n && o->kind == KH1_CMD_DRAW && o->samples == Bt + 1) o->samples = (u8)(ct[ko] + 1);
            if (kc >= 0 && pa < np) shc_pass[pa].ncmd++; /* (a capture's transfer: the off-screen pass before it, which it follows) */
            continue;
        }
        /* the last capture: the atlas's pass, then the slot's */
        {
            KH1CmdPass a;
            memset(&a, 0, sizeof a);
            a.rt = S->rt;
            a.psm = S->psm;
            a.depth = KH1_DS_NONE;
            a.fbp = S->fbp;
            a.fbw = S->fbw;
            a.w = W;
            a.h = H * hreg;
            a.cmd0 = R0 + ok;
            a.ncmd = a.ndraw = nadd;
            a.uoff = (u32)((u8 *)pu - (r->uring.base + r->uring.cur * r->uring.slot));
            a.tgt = (u8)A;
            a.copy = (u8)(x + 1);
            a.atlas = 1;
            a.rh = (u16)H;
            r->tsw[A] = r->tsw[x];
            for (k = 0; k < nreg; k++) {
                KH1Cmd *o = &rot_tmp[ok++];
                memset(o, 0, sizeof *o);
                o->kind = KH1_CMD_DRAW;
                o->k = &ccs[k]->k;
                o->d = &ccs[k]->d;
                o->v0 = cpv[k];
                o->nv = 6;
                o->prims = 2;
                o->hasv = 1;
                o->uoff = (u32)(cu - (r->uring.base + r->uring.cur * r->uring.slot));
                o->samples = (u8)(x + 1);
                o->wtex = 2;
                o->tslot = o->pslot = -1;
                for (q = 0; q <= k; q++) {
                    o = &rot_tmp[ok++];
                    *o = r->cmd[cap_d[q]];
                    o->k = &scs[k][q]->k;
                    o->d = &scs[k][q]->d;
                    o->v0 = shv[k][q];
                    o->samples = (u8)(ct[q] + 1);
                }
            }
            shc_pass[np++] = a;
            sp = *S;
            sp.cmd0 = R0 + ok;
            sp.ncmd = sp.ndraw = n;
            for (q = 0; q < n; q++) {
                KH1Cmd *o = &rot_tmp[ok++];
                *o = r->cmd[cap_d[q]];
                if (q + 1 < n) o->samples = (u8)(ct[q] + 1);
            }
            shc_pass[np++] = sp;
        }
    }
    total = ok;
    if ((s32)total != (s32)(R1 - R0) + delta) SHA_NO(7); /* (cannot happen: nothing written back yet) */
    for (i = shc_pc[n - 1] + 1; i < r->npass; i++) {
        shc_pass[np] = r->pass[i];
        shc_pass[np++].cmd0 = (u32)((s32)r->pass[i].cmd0 + delta);
    }
    if (delta) memmove(&r->cmd[R0 + total], &r->cmd[R1], (r->ncmd - R1) * sizeof *r->cmd);
    memcpy(&r->cmd[R0], rot_tmp, total * sizeof *r->cmd);
    r->ncmd = (u32)((s32)r->ncmd + delta);
    memcpy(r->pass, shc_pass, np * sizeof *r->pass);
    r->npass = np;
    for (j = R0 + total; j < r->ncmd; j++) { /* the sprites that read copy k read its region */
        KH1Cmd *c = &r->cmd[j];
        if (c->kind != KH1_CMD_DRAW || !c->samples) continue;
        for (k = 0; k < nreg; k++)
            if (c->samples == ct[k] + 1) {
                c->samples = (u8)(A + 1);
                c->sreg = (u8)(k + 1);
                break;
            }
    }
    for (i = 0; i < r->npass; i++)
        for (q = r->pass[i].cmd0; q < r->pass[i].cmd0 + r->pass[i].ncmd && q < r->ncmd; q++)
            if (r->cmd[q].kind == KH1_CMD_DRAW) r->cmd[q].pass = i;
    kh1_cmd_shatlas_frames++;
}
static void shcopy(KH1CmdRec *r) {
    u32 cap[KH1_CMD_PASSES], ncap = 0, i, j, k, x, T, m = ~0u, tn = ~0u, r0, r1, nk = 0, ns = 0, ncopy = 0, np, q;
    u32 last[SHCOPY_MAX + 1], ce[SHCOPY_MAX + 1], ct[SHCOPY_MAX + 1], cv[SHCOPY_MAX + 1], cu[SHCOPY_MAX + 1], wt = 0, wtex[8], wpal[8];
    int chain;
    u32 capd[SHCOPY_MAX + 1];
    KH1DrawState cd[SHCOPY_MAX + 1];
    KH1CmdState *cs[SHCOPY_MAX + 1];
    static const s8 cx[6] = { 0, 1, 0, 1, 1, 0 }, cy[6] = { 0, 0, 1, 0, 1, 1 };
    kh1_cmd_shcopy_why = 0;
    if (r->dropped || r->ntgt == 0) { kh1_cmd_shcopy_why = 1; return; }
    /* 2026-11-24: the slot with the most captures (the Guard Armor fight's frames capture into two slots; check 3 left
     * them all alone).  Another slot's passes stay among the stretch's other commands, under the checks below */
    {
        u32 nby[KH1_CMD_TARGETS], best = 0, nsl = 0;
        memset(nby, 0, sizeof nby);
        for (i = 0; i < r->npass; i++)
            if (r->pass[i].rt == KH1_RT_SLOT && r->pass[i].tgt < KH1_CMD_TARGETS && !r->pass[i].copy && (!kh1_cmd_grabjoin || grab_of(r, i) < 0) &&
                !nby[r->pass[i].tgt]++) nsl++;
        x = KH1_CMD_TARGETS;
        for (i = 0; i < KH1_CMD_TARGETS; i++)
            if (nby[i] > best) best = nby[i], x = i;
        if (nsl > 1) kh1_cmd_shcopy_slots++;
        if (!kh1_cmd_shcopy_one && nsl > 1) { kh1_cmd_shcopy_why = 3; return; }
    }
    for (i = 0; i < r->npass; i++)
        if (r->pass[i].rt == KH1_RT_SLOT && r->pass[i].tgt == x && !r->pass[i].copy && (!kh1_cmd_grabjoin || grab_of(r, i) < 0)) cap[ncap++] = i;
    if (ncap > kh1_cmd_shcopy_capmax) kh1_cmd_shcopy_capmax = ncap;
    if (ncap < 2) { kh1_cmd_shcopy_why = 2; return; }
    if (ncap > (u32)(kh1_cmd_shcopy_max < 1 ? 1 : kh1_cmd_shcopy_max > SHCOPY_MAX ? SHCOPY_MAX : kh1_cmd_shcopy_max) + 1) {
        kh1_cmd_shcopy_why = 22; /* (2 before 2026-11-25) */
        return;
    }
    for (i = 0; i + 1 < r->npass; i++) /* the passes in command order, none overlapping */
        if (r->pass[i].cmd0 + r->pass[i].ncmd > r->pass[i + 1].cmd0) { kh1_cmd_shcopy_why = 4; return; }
    /* the 3D target: the pass of the first draw sampling the slot after the first capture */
    T = ~0u;
    for (j = r->pass[cap[0]].cmd0 + r->pass[cap[0]].ncmd; j < r->ncmd && T == ~0u; j++)
        if (r->cmd[j].kind == KH1_CMD_DRAW && r->cmd[j].samples == x + 1 && r->cmd[j].pass < r->npass) T = r->pass[r->cmd[j].pass].tgt;
    if (T >= KH1_CMD_TARGETS || T == x) { kh1_cmd_shcopy_why = 5; return; }
    for (i = 0; i < cap[0]; i++) if (r->pass[i].tgt == T) m = i;          /* M: T's last pass before the first capture */
    for (i = cap[ncap - 1] + 1; i < r->npass && tn == ~0u; i++) if (r->pass[i].tgt == T) tn = i; /* the tail */
    if (m == ~0u || tn == ~0u) { kh1_cmd_shcopy_why = 6; return; }
    r0 = r->pass[m].cmd0 + r->pass[m].ncmd;
    r1 = r->pass[tn].cmd0; /* (the tail stays where it is: the moved 3D draws end just before it, and join it) */
    if (r1 + r->pass[tn].ncmd > r->ncmd) { kh1_cmd_shcopy_why = 7; return; }
    /* the copies: each capture but the last whose sprites come before anything writes the slot again */
    for (k = 0; k + 1 < ncap; k++) {
        u32 e = r->pass[cap[k]].cmd0 + r->pass[cap[k]].ncmd, nx = r->pass[cap[k + 1]].cmd0;
        last[k] = ~0u;
        for (j = e; j < nx; j++) {
            const KH1Cmd *c = &r->cmd[j];
            if (c->kind == KH1_CMD_DRAW && c->samples == x + 1) last[k] = j;
            else if (c->kind != KH1_CMD_DRAW && c->x.dst == x + 1) break;
        }
        if (last[k] == ~0u) { kh1_cmd_shcopy_why = 8; return; } /* (its sprites would read the slot past later captures: the draws could not move) */
        ce[k] = e;
    }
    /* the stretch: what may move */
    memset(wtex, 0, sizeof wtex);
    memset(wpal, 0, sizeof wpal);
    for (j = r1; j-- > r0;) {
        const KH1Cmd *c = &r->cmd[j];
        int isT = c->kind == KH1_CMD_DRAW && c->pass < r->npass && r->pass[c->pass].tgt == T;
        if (isT) {
            u32 s = c->samples;
            for (k = 0; k + 1 < ncap; k++) /* a copied shadow's sprite reads its copy, which nothing later writes */
                if (s == x + 1 && j >= ce[k] && j <= last[k]) s = 0;
            if (s && (wt >> (s - 1) & 1)) { kh1_cmd_shcopy_why = 9; return; }
            if (c->tslot >= 0 && c->tslot < 256 && (wtex[c->tslot >> 5] >> (c->tslot & 31) & 1)) { kh1_cmd_shcopy_why = 10; return; }
            if (c->pslot >= 0 && c->pslot < 256 && (wpal[c->pslot >> 5] >> (c->pslot & 31) & 1)) { kh1_cmd_shcopy_why = 11; return; }
            ns++;
            continue;
        }
        nk++;
        if (c->kind == KH1_CMD_DRAW) {
            const KH1CmdPass *p = c->pass < r->npass ? &r->pass[c->pass] : 0;
            if (!p || c->samples == T + 1 || (p->depth != KH1_DS_NONE && p->depth == r->pass[m].depth)) { kh1_cmd_shcopy_why = 12; return; }
            if (p->tgt < KH1_CMD_TARGETS) wt |= 1u << p->tgt;
        } else {
            if (c->x.src == T + 1 || c->x.dst == T + 1) { kh1_cmd_shcopy_why = 13; return; }
            if (c->x.dst) wt |= 1u << (c->x.dst - 1u);
            if (c->kind == KH1_CMD_TEXTURE && c->x.slot >= 0 && c->x.slot < 256) wtex[c->x.slot >> 5] |= 1u << (c->x.slot & 31);
            /* (a CLUT bound again with the same entries, no fill and no source, leaves the slot as it was: 0.4.7's
             * Agrabah 8:19 frames were left alone by check 11 for those binds alone, as slot_clash already knows) */
            if (c->kind == KH1_CMD_CLUT && c->x.slot >= 0 && c->x.slot < 256 && (c->x.fill || c->x.src))
                wpal[c->x.slot >> 5] |= 1u << (c->x.slot & 31);
        }
    }
    if (!ns) { kh1_cmd_shcopy_why = 14; return; }
    /* shchain: every capture pass one draw; nothing else in the stretch from the first capture on reads or writes the
     * slot but the captures and the 3D target's sprites (the slot keeps the frame's first state until the last
     * capture) */
    chain = kh1_cmd_shchain != 0;
    for (k = 0; chain && k < ncap; k++) { /* (0.4.10: the capture passes hold transfers too, binds before the draw) */
        const KH1CmdPass *p = &r->pass[cap[k]];
        u32 nd = 0;
        capd[k] = ~0u;
        for (j = p->cmd0; j < p->cmd0 + p->ncmd && j < r->ncmd; j++)
            if (r->cmd[j].kind == KH1_CMD_DRAW) capd[k] = j, nd++;
        if (p->ndraw != 1 || nd != 1) { chain = 0; kh1_cmd_shchain_whyn[0]++; }
    }
    for (j = chain ? r->pass[cap[0]].cmd0 : r1; j < r1; j++) {
        const KH1Cmd *c = &r->cmd[j];
        int isT = c->kind == KH1_CMD_DRAW && c->pass < r->npass && r->pass[c->pass].tgt == T;
        if (isT) continue;
        if (c->kind == KH1_CMD_DRAW) {
            if (c->samples == x + 1) { chain = 0; kh1_cmd_shchain_whyn[1]++; }
            else if (c->pass < r->npass && r->pass[c->pass].tgt == x) { /* (on the slot: only the captures) */
                for (k = 0; k < ncap && capd[k] != j; k++) ;
                if (k == ncap) { chain = 0; kh1_cmd_shchain_whyn[2]++; }
            }
        } else if (c->x.src == x + 1 || (c->x.dst == x + 1 && c->kind != KH1_CMD_UPLOAD)) {
            /* (0.4.11's 8:19: the game stages its effect textures and their CLUTs in the slot's GS memory between the
             * shadows, ~66 T8 128 x 128 uploads at 0x3600 and 16 x 16 CLUTs at 0x3700 a frame, every frame refused.
             * They land in the slot's top rows (0-31) and its 16 x 16 corner at (0, 64), outside the captures' centred
             * window but for its first two rows with a 196-wide window: an upload is let through, and stays where it
             * is; the copies then hold the chain without it, so a 196 window's top two rows can differ) */
            chain = 0;
            kh1_cmd_shchain_whyn[3]++;
        }
        if (!chain) break;
    }
    if (kh1_cmd_shchain && !chain) kh1_cmd_shchain_off++;
    /* the copies' targets, vertices and uniforms (shchain: one for every capture, the last one's into the slot) */
    for (k = 0; k + (chain ? 0u : 1u) < ncap; k++) {
        const KH1CmdPass *p = &r->pass[cap[k]];
        KH1GpuVert *v;
        u8 *u;
        if (!p->w || !p->h || p->w > 1024 || p->h > 1024) { kh1_cmd_shcopy_why = 15; return; }
        ct[k] = k + 1 < ncap ? tgt_find(r, tgt_key(p->rt, p->fbp, p->fbw) | 1u << 30 | k << 26, 1) /* (bits 26-30: no game target's) */
                             : x;
        if (ct[k] == ~0u || !shcopy_state(p, &cd[k])) { kh1_cmd_shcopy_why = 16; return; }
        v = (KH1GpuVert *)kh1_ring_alloc(&r->vring, 6u * (u32)sizeof(KH1GpuVert), (u32)sizeof(KH1GpuVert));
        u = v ? (u8 *)kh1_ring_alloc(&r->uring, KH1_RING_UNIFORM_SLOT, KH1_RING_UNIFORM_SLOT) : 0;
        if (!u) { kh1_cmd_shcopy_why = 17; return; } /* (what was taken stays unused in the rings) */
        memset(u, 0, KH1_RING_UNIFORM_SLOT);
        for (j = 0; j < 6; j++) { /* past the target's edges all round; s and t over the whole target (wtex 2) */
            f32 mg = 8.0f;
            memset(&v[j], 0, sizeof v[j]);
            v[j].x = cx[j] ? (f32)p->w + mg : -mg;
            v[j].y = cy[j] ? (f32)p->h + mg : -mg;
            v[j].s = v[j].x / (f32)p->w;
            v[j].t = v[j].y / (f32)p->h;
            v[j].q = 1.0f;
            v[j].rgba[0] = v[j].rgba[1] = v[j].rgba[2] = v[j].rgba[3] = 0x80;
        }
        { /* (cmdptr, 2026-11-16 merge: a command's key and state are a frame record's) */
            KH1BatchKey kk;
            memset(&kk, 0, sizeof kk);
            kk.pipe[0] = cd[k].pipe[0];
            kk.sampler = cd[k].sampler;
            kk.rt = p->rt;
            kk.psm = p->psm;
            kk.depth = KH1_DS_NONE;
            kk.fbp = p->fbp;
            kk.fbw = p->fbw;
            kk.sx1 = (s32)p->w;
            kk.sy1 = (s32)p->h;
            cs[k] = st_take(r, &kk, &cd[k]);
            if (!cs[k]) { kh1_cmd_shcopy_why = 21; return; }
        }
        cv[k] = (u32)((u8 *)v - (r->vring.base + r->vring.cur * r->vring.slot)) / (u32)sizeof(KH1GpuVert);
        cu[k] = (u32)(u - (r->uring.base + r->uring.cur * r->uring.slot));
        ncopy++;
    }
    if (r->ncmd + ncopy > KH1_CMD_MAX || r->npass + ncopy > KH1_CMD_PASSES) { kh1_cmd_shcopy_why = 18; return; }
    /* the stretch rebuilt in rot_tmp: the other commands (a copy after each copied capture), then the 3D draws */
    {
        u32 ok = 0, os = nk + ncopy, kc = 0;
        np = 0;
        for (i = m + 1; i <= tn; i++) shc_c0[i] = ~0u;
        for (j = r0; j < r1; j++) {
            KH1Cmd *c = &r->cmd[j];
            int isT = c->kind == KH1_CMD_DRAW && c->pass < r->npass && r->pass[c->pass].tgt == T;
            for (k = kc; k + (chain ? 0u : 1u) < ncap; k++)
                if (j == (chain ? r->pass[cap[k]].cmd0 : ce[k])) { /* the copy, just after its capture (shchain: just
                                                                     * before it, the pass's first draw) */
                    KH1Cmd *o;
                    const KH1CmdPass *p = &r->pass[cap[k]];
                    if (chain) shc_c0[cap[k]] = r0 + ok;
                    o = &rot_tmp[ok++];
                    memset(o, 0, sizeof *o);
                    o->kind = KH1_CMD_DRAW;
                    o->k = &cs[k]->k; /* (cmdptr: the record made for it above) */
                    o->d = &cs[k]->d;
                    o->v0 = cv[k];
                    o->nv = 6;
                    o->prims = 2;
                    o->hasv = 1;
                    o->uoff = cu[k];
                    o->samples = (u8)(chain && k ? ct[k - 1] + 1 : x + 1); /* (shchain: the chain so far) */
                    o->wtex = 2; /* the whole target, s and t over its own size (gxmrec.h) */
                    o->tslot = o->pslot = -1;
                    kc = k + 1;
                }
            if (isT) {
                KH1Cmd *o = &rot_tmp[os++];
                *o = *c;
                for (k = 0; k + 1 < ncap; k++)
                    if (o->samples == x + 1 && j >= ce[k] && j <= last[k]) o->samples = (u8)(ct[k] + 1);
            } else {
                if (c->kind == KH1_CMD_DRAW && c->pass < r->npass && shc_c0[c->pass] == ~0u) shc_c0[c->pass] = r0 + ok;
                rot_tmp[ok++] = *c;
            }
        }
        if (ok != nk + ncopy || os != nk + ncopy + ns) { kh1_cmd_shcopy_why = 19; return; } /* (cannot happen: the counts above) */
        /* the passes: before M's stretch as they are; the moved ones; the copies after their captures; T's one pass */
        for (i = 0; i <= m; i++) shc_pass[np++] = r->pass[i];
        {
            KH1CmdPass t;
            int tset = 0;
            memset(&t, 0, sizeof t);
            for (i = m + 1; i <= tn; i++) {
                KH1CmdPass p = r->pass[i];
                if (p.tgt == T) {
                    if (!tset) t = p, t.ndraw = 0, tset = 1;
                    t.ndraw += p.ndraw;
                    if (t.depth == KH1_DS_NONE) t.depth = p.depth;
                    t.ztest |= p.ztest;
                    t.zwrite |= p.zwrite;
                    t.zseen |= p.zseen;
                    t.feedback |= p.feedback;
                    continue;
                }
                if (shc_c0[i] == ~0u) { kh1_cmd_shcopy_why = 20; return; } /* (a pass with no draw: not expected; nothing moved yet) */
                p.cmd0 = shc_c0[i];
                if (chain)
                    for (k = 0; k < ncap; k++)
                        if (i == cap[k]) { /* shchain: the copy, then the capture, into the copy's target (the slot's for the last) */
                            shc_pc[k] = np; /* (shatlas: its index once pushed below) */
                            p.ncmd++;
                            p.ndraw++;
                            if (k + 1 < ncap) {
                                p.tgt = (u8)ct[k];
                                p.copy = (u8)(x + 1);
                                r->tsw[ct[k]] = r->tsw[x];
                            }
                        }
                shc_pass[np++] = p;
                for (k = 0; !chain && k + 1 < ncap; k++)
                    if (i == cap[k]) { /* its copy's pass */
                        KH1CmdPass c;
                        memset(&c, 0, sizeof c);
                        c.rt = p.rt;
                        c.psm = p.psm;
                        c.depth = KH1_DS_NONE;
                        c.fbp = p.fbp;
                        c.fbw = p.fbw;
                        c.w = p.w;
                        c.h = p.h;
                        c.cmd0 = p.cmd0 + p.ncmd;
                        c.ncmd = 1;
                        c.ndraw = 1;
                        c.uoff = p.uoff; /* (the same size: the same pixel-to-clip uniform) */
                        c.tgt = (u8)ct[k];
                        c.copy = (u8)(x + 1);
                        shc_pass[np++] = c;
                        r->tsw[ct[k]] = r->tsw[x];
                    }
            }
            t.cmd0 = r0 + nk + ncopy;
            t.ncmd = ns + r->pass[tn].ncmd; /* the moved draws, then the tail's own commands */
            shc_pass[np++] = t;
        }
        for (i = tn + 1; i < r->npass; i++) {
            shc_pass[np] = r->pass[i];
            shc_pass[np++].cmd0 += ncopy;
        }
        /* the commands: the tail after the stretch moved by the copies (once), the stretch written back */
        if (ncopy) memmove(&r->cmd[r1 + ncopy], &r->cmd[r1], (r->ncmd - r1) * sizeof *r->cmd);
        memcpy(&r->cmd[r0], rot_tmp, (nk + ncopy + ns) * sizeof *r->cmd);
        r->ncmd += ncopy;
        memcpy(r->pass, shc_pass, np * sizeof *r->pass);
        r->npass = np;
        r->frame.shcopies += ncopy;
        kh1_cmd_shcopy_n += ncopy;
        if (ncopy) kh1_cmd_shcopy_frames++;
        if (chain) kh1_cmd_shchain_frames++;
    }
    for (i = 0; i < r->npass; i++)
        for (q = r->pass[i].cmd0; q < r->pass[i].cmd0 + r->pass[i].ncmd && q < r->ncmd; q++)
            if (r->cmd[q].kind == KH1_CMD_DRAW) r->cmd[q].pass = i;
    if (chain && ncopy == ncap) shatlas(r, ncap, ct, x);
}

/* 2026-12-08 (natra-11, docs/native-renderer-a.md "The map's no-discard draws first"; config atorder=, host
 * KH1_HOST_ATORDER): in each pass, a stretch of map draws (skin 4) that all test and write depth, with no blend, no
 * stencil, no frame read and the same write mask, drawn with or without the alpha test's discard, with the transfers
 * among them that only fill a texture or palette slot (or bind one, or touch GS memory alone), has each draw with no
 * discard (atfree's) moved up past the discarding draws and transfers before it, up to the stretch's start, the
 * no-discard draw before it or a transfer into its own texture or palette slot (slot_clash: it sees what it saw).
 * The SGX hides hidden surfaces a tile at a time in the order of submission, and a discarding draw must be shaded
 * before the depth it leaves is known; with the opaque ones first their depth is there before any discard.  Exact
 * wherever two of the stretch's draws meet at different depths: a pixel ends up with the nearest fragment that passed,
 * whatever the order (the depth test and write are on for each, and none blends); where two meet at the same depth
 * the depth function picks by order (GEQUAL the later, GREATER the first), so such a pixel can differ.  Any other
 * draw or transfer ends the stretch.  Done when the frame is done, after every analysis (loads, stores, clears) that
 * reads the order.  0: as recorded; 2: check mode, nothing moved, the stretches and the draws that would move
 * counted.  kh1_cmd_atorder_n: [0] stretches where draws move, [1] draws that move, [2] map draws in those stretches,
 * [3] of them with no discard, [4] stretches with both kinds where none moves, [5] map draws that end a stretch
 * (blended, no depth write, ...), [6] no-discard draws held back by a transfer into their slot */
int kh1_cmd_atorder = 1;
u32 kh1_cmd_atorder_n[7];
static int ord_ok(const KH1Cmd *c, u32 tgt) {
    const KH1DrawState *d = c->d;
    const KH1PipeKey *k = &d->pipe[0];
    return d->n == 1 && !d->setup && !d->atest.date && !k->blend && !k->stencil && !k->shader.fetch &&
           k->ztest != KH1_ZTST_ALWAYS && k->zwrite && !c->lost &&
           (k->shader.discard == KH1_DISCARD_NONE || k->shader.discard == KH1_DISCARD_FAIL) &&
           !(c->samples && c->samples - 1u == tgt);
}
static int ord_xfer(const KH1Cmd *c) { /* a transfer a draw may cross unless slot_clash says not */
    const KH1CmdXfer *x = &c->x;
    switch (c->kind) {
    case KH1_CMD_TEXTURE: return x->slot >= 0;
    case KH1_CMD_CLUT: return !x->src && (!x->fill || x->slot >= 0);
    case KH1_CMD_UPLOAD:
    case KH1_CMD_COPY: return !x->src && !x->dst;
    }
    return 0;
}
/* (a draw that moves: no discard, and its texture, if any, in a texture cache entry slot_clash can tell) */
#define ORD_ND(c) ((c)->kind == KH1_CMD_DRAW && (c)->d->pipe[0].shader.discard == KH1_DISCARD_NONE && \
                   (!(c)->d->pipe[0].shader.tex || (c)->tslot >= 0))
static void ord_run(KH1CmdRec *r, u32 s, u32 e) {
    u32 i, j, n = e - s, nd = 0, dd = 0, moved = 0;
    for (i = s; i < e; i++)
        if (r->cmd[i].kind == KH1_CMD_DRAW) { if (ORD_ND(&r->cmd[i])) nd++; else dd++; }
    if (!nd || !dd) return;
    memcpy(rot_tmp, &r->cmd[s], n * sizeof *rot_tmp);
    for (i = 0; i < n; i++) {
        KH1Cmd t;
        if (!ORD_ND(&rot_tmp[i])) continue;
        for (j = i; j > 0 && !ORD_ND(&rot_tmp[j - 1]) && !slot_clash(&rot_tmp[j - 1], &rot_tmp[i]); j--) {}
        if (j > 0 && !ORD_ND(&rot_tmp[j - 1])) { /* (held back by a transfer into its slot, a discarding draw before it) */
            u32 q;
            for (q = 0; q + 1 < j && rot_tmp[q].kind != KH1_CMD_DRAW; q++) {}
            if (q + 1 < j) kh1_cmd_atorder_n[6]++;
        }
        while (j < i && rot_tmp[j].kind != KH1_CMD_DRAW) j++; /* (just ahead of the first discarding draw it passes) */
        if (j == i) continue;
        t = rot_tmp[i];
        memmove(&rot_tmp[j + 1], &rot_tmp[j], (i - j) * sizeof *rot_tmp);
        rot_tmp[j] = t;
        moved++;
    }
    if (!moved) { kh1_cmd_atorder_n[4]++; return; }
    kh1_cmd_atorder_n[0]++;
    kh1_cmd_atorder_n[1] += moved;
    kh1_cmd_atorder_n[2] += nd + dd;
    kh1_cmd_atorder_n[3] += nd;
    if (kh1_cmd_atorder != 2) memcpy(&r->cmd[s], rot_tmp, n * sizeof *r->cmd);
}
static void atorder(KH1CmdRec *r) {
    u32 p, i;
    if (!kh1_cmd_atorder || r->dropped) return;
    for (p = 0; p < r->npass; p++) {
        const KH1CmdPass *ps = &r->pass[p];
        u32 e = ps->cmd0 + ps->ncmd < r->ncmd ? ps->cmd0 + ps->ncmd : r->ncmd, s = ps->cmd0;
        int have = 0; /* the stretch has a map draw, of write mask mask */
        u8 mask = 0;
        for (i = ps->cmd0; i <= e; i++) {
            const KH1Cmd *c = i < e ? &r->cmd[i] : 0;
            int map = c && c->kind == KH1_CMD_DRAW && c->skin == 4 && c->nmat, ok;
            if (c && !map && c->kind != KH1_CMD_DRAW && ord_xfer(c)) continue; /* (a transfer the stretch spans) */
            ok = map && ord_ok(c, ps->tgt);
            if (map && !ok) kh1_cmd_atorder_n[5]++;
            if (ok && (!have || c->d->pipe[0].mask == mask)) {
                have = 1;
                mask = c->d->pipe[0].mask;
                continue;
            }
            if (have) ord_run(r, s, i);
            have = ok;  /* (another write mask: a stretch of its own from this draw) */
            if (ok) mask = c->d->pipe[0].mask;
            s = ok ? i : i + 1;
        }
    }
}

void kh1_cmd_frame(KH1CmdRec *r) {
    s32 w[KH1_CMD_TARGETS], dw[KH1_DS_COUNT];
    u32 i, j, *f, *t, next = 0;
    u8 xw[KH1_CMD_TARGETS];
    KH1CmdCount *fc = &r->frame;
    jb_close(r); /* (0.0.63, natjcb: the frame's last draw) */
    kh1_batch_frame(&r->b); /* a repeat cut short is replayed first */
    r->held = -1;
    if (kh1_cmd_grabjoin) grabjoin(r); /* (2026-12-08: before shcopy, which leaves the grabs out of its captures) */
    if (kh1_cmd_hoist && kh1_cmd_shcopy) {
        shcopy(r);
        if (kh1_cmd_shcopy_why < KH1_SHCOPY_WHYS) kh1_cmd_shcopy_whyn[kh1_cmd_shcopy_why]++;
    }
    if (kh1_cmd_hoist) hoist(r);
    kh1_cmd_drawstats(r); /* (2026-11-12: drawstat.c, opt-in) */
    for (i = 0; i < KH1_CMD_TARGETS; i++) w[i] = -1;
    for (i = 0; i < KH1_DS_COUNT; i++) dw[i] = -1;
    memset(xw, 0, sizeof xw);
    for (i = 0; i < r->npass; i++) {
        KH1CmdPass *p = &r->pass[i];
        u32 tg = p->tgt;
        int earlier;
        /* the transfers before the pass, then those between its draws (none touches its target: that splits) */
        for (; next < p->cmd0 + p->ncmd && next < r->ncmd; next++) xfer_walk(r, &r->cmd[next], w, xw);
        clears(r, p);
        if (p->copy) p->cleared = 1; /* (shcopy: one sprite past every edge, every channel written) */
        earlier =r->assume_drawn || (tg < KH1_CMD_TARGETS && (w[tg] >= 0 || r->tdrawn[tg] || xw[tg]));
        p->load = earlier && !p->cleared ? KH1_LOAD_LOAD : KH1_LOAD_DONT_CARE;
        if (p->load == KH1_LOAD_LOAD) need(r, w, tg, KH1_WHY_REDRAWN);
        for (j = p->cmd0; j < p->cmd0 + p->ncmd && j < r->ncmd; j++) {
            u32 s = r->cmd[j].samples;
            if (!s) continue;
            if (r->cmd[j].kind != KH1_CMD_DRAW) continue;
            if (s - 1 == tg) fc->feedback++;
            else need(r, w, s - 1, KH1_WHY_SAMPLED);
        }
        if (p->depth != KH1_DS_NONE && p->depth < KH1_DS_COUNT) {
            int dearlier = r->assume_drawn || dw[p->depth] >= 0 || r->ddrawn[p->depth];
            p->dload = p->ztest && dearlier && !p->zcleared ? KH1_LOAD_LOAD : KH1_LOAD_DONT_CARE;
            if (p->dload == KH1_LOAD_LOAD) dneed(r, dw, p->depth);
            if (p->zwrite) dw[p->depth] = (s32)i;
            fc->dpasses++;
            if (p->dload == KH1_LOAD_LOAD) fc->dloads++;
        }
        if (tg < KH1_CMD_TARGETS) {
            w[tg] = (s32)i;
            xw[tg] = 0;
        }
        if (p->load == KH1_LOAD_LOAD) fc->loads++;
        else fc->dont_care++;
        if (p->cleared) fc->cleared++;
    }
    for (; next < r->ncmd; next++) xfer_walk(r, &r->cmd[next], w, xw); /* the frame's last transfers */
    settle_prev(r);
    for (i = 0; i < r->npass; i++) {
        KH1CmdPass *p = &r->pass[i];
        int last = p->tgt < KH1_CMD_TARGETS && w[p->tgt] == (s32)i;
        if (last && p->rt == KH1_RT_DISPLAY) p->why |= KH1_WHY_DISPLAY;
        p->store = p->why ? KH1_STORE_STORE : last ? KH1_STORE_OPEN : KH1_STORE_DISCARD;
        /* (the talking heads' never waits for the next frame: each head writes the whole of it before it tests it.  wm.x
         * func_00f21260 is all that draws them, and its whole clear is in the head's own packet; a head without one would
         * load what was discarded here) */
        p->dstore = p->dwhy ? KH1_STORE_STORE : p->depth < KH1_DS_HEAD && p->zwrite && dw[p->depth] == (s32)i ? KH1_STORE_OPEN
                    : KH1_STORE_DISCARD;
        count_store(fc, p);
        count_dstore(fc, p);
        if ((p->store == KH1_STORE_OPEN || p->dstore == KH1_STORE_OPEN) && r->nprev < KH1_CMD_PASSES)
            r->prev[r->nprev++] = *p;
        if (p->tgt < KH1_CMD_TARGETS) r->tdrawn[p->tgt] = 1;
    }
    for (i = 0; i < KH1_DS_COUNT; i++)
        if (dw[i] >= 0) r->ddrawn[i] = 1;
    atf_gs_frame(r); /* (natra-10: the GS path's alpha tests that cannot fail) */
    atorder(r);      /* (natra-11: the map's no-discard draws first) */
    atf_obj_frame(r); /* (#470: the lit draws' alpha tests that cannot fail, where dropping them adds no change) */
    if (kh1_cmd_hazecut) hazecut(r); /* (2026-12-15: half the faint layers, above) */
    if (kh1_cmd_fillstat || kh1_cmd_gsfill_f1) fill_frame(r); /* (#527: the opt-in fill counters) */
    { /* 2026-12-15 (the Vita's "frames:" line): passes, 3D-target passes and draw commands recorded, summed */
        extern volatile u32 kh1_cmd_sum_passes, kh1_cmd_sum_main, kh1_cmd_sum_draws, kh1_cmd_sum_frames;
        u32 m = 0, dr = 0;
        for (i = 0; i < r->npass; i++) {
            if (r->pass[i].rt == KH1_RT_MAIN) m++;
            dr += r->pass[i].ndraw;
        }
        if (r->ncmd) {
            kh1_cmd_sum_frames++;
            kh1_cmd_sum_passes += r->npass;
            kh1_cmd_sum_main += m;
            kh1_cmd_sum_draws += dr;
        }
    }
    if (spl_on() && r->ncmd && !spl_lastf) { /* (KH1_HOST_SPLITS: the first frame's commands, once) */
        spl_lastf = 1;
        for (i = 0; i < r->npass; i++)
            printf("kh1-host: splpass %2u rt %u tgt %u fbp %04x %ux%u depth %u cmds %u-%u draws %u load %u store %u why %u\n", i,
                   r->pass[i].rt, r->pass[i].tgt, r->pass[i].fbp, r->pass[i].w, r->pass[i].h, r->pass[i].depth,
                   r->pass[i].cmd0, r->pass[i].cmd0 + r->pass[i].ncmd, r->pass[i].ndraw, r->pass[i].load,
                   r->pass[i].store, r->pass[i].why);
        for (i = 0; i < r->ncmd; i++) {
            const KH1Cmd *c = &r->cmd[i];
            const KH1CmdPass *p = &r->pass[c->pass];
            if (c->kind == KH1_CMD_DRAW)
                printf("kh1-host: splcmd %3u pass %2u rt %u fbp %04x: draw tex0 %08x prims %u nv %u nmat %u xv %d abe %u "
                       "smp %u scis %u,%u-%u,%u\n", i, c->pass, p->rt, p->fbp, c->d->tex0_lo, c->prims, c->nv, c->nmat,
                       c->xv != 0, c->d->pipe[0].blend, c->samples, 0, 0, 0, 0);
            else
                printf("kh1-host: splcmd %3u pass %2u rt %u fbp %04x: %s bb %08x %08x src %u dst %u %ux%u at %u,%u tex0 "
                       "%08x %08x slot %d fill %u\n", i, c->pass, p->rt, p->fbp,
                       c->kind == KH1_CMD_UPLOAD ? "upload" : c->kind == KH1_CMD_COPY ? "copy" : c->kind == KH1_CMD_CLUT
                       ? "clut" : "texture", c->x.bb_lo, c->x.bb_hi, c->x.src, c->x.dst, c->x.w, c->x.h, c->x.dx, c->x.dy,
                       c->x.tex0_lo, c->x.tex0_hi, c->x.slot, c->x.fill);
        }
    }
    if (spl_on()) { /* (KH1_HOST_SPLITS census) */
        spl_frames++;
        spl_passes += r->npass;
        for (i = 0; i < r->npass; i++)
            if (r->pass[i].rt == KH1_RT_MAIN) spl_main++;
        spl_hoists += fc->hoists;
        spl_xj += fc->xfer_joins;
    }
    fc->frames = 1;
    fc->passes = r->npass;
    fc->cmds = r->ncmd;
    fc->lost += r->dropped;
    for (i = 0; i < r->ncmd; i++) {
        fc->prims += r->cmd[i].prims;
        fc->verts += r->cmd[i].nv;
        if (r->cmd[i].lost) fc->lost++;
    }
    fc->max_passes = r->npass;
    fc->max_cmds = r->ncmd;
    f = (u32 *)fc;
    t = (u32 *)&r->total;
    for (i = 0; i < sizeof *fc / sizeof(u32); i++) {
        if (&f[i] == &fc->max_passes || &f[i] == &fc->max_cmds || &f[i] == &fc->held_max) {
            if (f[i] > t[i]) t[i] = f[i];
        } else {
            t[i] += f[i];
        }
    }
    /* open passes were counted as open this frame; the total counts them once settled */
    r->total.open -= fc->open;
    r->total.dopen -= fc->dopen;
}

void kh1_cmd_reset_frame(KH1CmdRec *r) {
    jb_drop(r); /* (0.0.63: kh1_cmd_frame closed the frame's last draw) */
    r->ncmd = 0;
    r->nst = 0;
    r->npass = 0;
    r->dropped = 0;
    r->held = -1;
    r->cur = -1;
    r->split = tp_split = 0;
    r->pwrote = tp_pwrote = 0;
    r->open_pending = 0;
    r->xseq = 0;
    atf_frames++; /* (#470) */
    if (!++jc_frame) jc_frame = 1; /* (0.0.55: natjc's frames) */
    jc_place_poll();               /* (2026-11-16: kh1_cmd_natjcworld) */
    memset(&r->frame, 0, sizeof r->frame);
    kh1_ring_frame(&r->vring);
    kh1_ring_frame(&r->uring);
}

void kh1_cmd_finish(KH1CmdRec *r) {
    u32 j;
    for (j = 0; j < r->nprev; j++) {
        if (r->prev[j].store == KH1_STORE_OPEN) r->total.open++;
        if (r->prev[j].dstore == KH1_STORE_OPEN && r->prev[j].zwrite) r->total.dopen++;
    }
    r->nprev = 0;
}

const char *kh1_cmd_str(const KH1CmdRec *r, const KH1Cmd *c) {
    static char buf[160];
    char tg[2][48];
    u32 i;
    for (i = 0; i < 2; i++) {
        u32 t = i ? c->x.dst : c->x.src;
        tg[i][0] = 0;
        if (t && t - 1 < r->ntgt) sprintf(tg[i], " (%s target %04x)", i ? "into" : "from", (r->tgt[t - 1] >> 8 & 0xFFF) * 32);
    }
    switch (c->kind) {
    case KH1_CMD_UPLOAD:
        sprintf(buf, "upload %04x bw %u psm %02x %u x %u at (%u, %u)%s", c->x.bb_hi & 0x3FFF, c->x.bb_hi >> 16 & 63,
                c->x.bb_hi >> 24 & 63, c->x.w, c->x.h, c->x.dx, c->x.dy, tg[1]);
        break;
    case KH1_CMD_COPY:
        sprintf(buf, "copy %04x (%u, %u) -> %04x (%u, %u) %u x %u%s%s", c->x.bb_lo & 0x3FFF, c->x.sx, c->x.sy,
                c->x.bb_hi & 0x3FFF, c->x.dx, c->x.dy, c->x.w, c->x.h, tg[0], tg[1]);
        break;
    case KH1_CMD_CLUT:
        sprintf(buf, "clut %04x csa %u slot %d%s%s", c->x.tex0_hi >> 5 & 0x3FFF, c->x.tex0_hi >> 24 & 31, c->x.slot,
                c->x.fill ? " fill" : "", tg[0]);
        break;
    case KH1_CMD_TEXTURE:
        sprintf(buf, "texture %04x psm %02x %u x %u into entry %d (%u texels)", c->x.tex0_lo & 0x3FFF,
                c->x.tex0_lo >> 20 & 63, 1u << (c->x.tex0_lo >> 26 & 15), 1u << ((c->x.tex0_lo >> 30 | c->x.tex0_hi << 2) & 15),
                c->x.slot, c->x.texels);
        break;
    default:
        sprintf(buf, "draw pass %u: %u prims, %u vertices, texture entry %d palette %d%s", c->pass + 1, c->prims, c->nv,
                c->tslot, c->pslot, c->samples ? " (samples a target)" : "");
        break;
    }
    return buf;
}

const char *kh1_cmd_pass_str(const KH1CmdPass *p) {
    static const char *rt[] = { "display", "Z area as colour", "movie frame", "3D target", "slot capture",
                                "off-screen buffer", "CLUT pass", "other" };
    static const char *ds[] = { "", " depth main", " depth shadow", " depth head" };
    static const char *st[] = { "DISCARD", "STORE", "OPEN" };
    static char buf[200];
    char why[64];
    static const char *wn[] = { "sampled", "redrawn", "next frame", "display" };
    u32 b, n = 0;
    why[0] = 0;
    for (b = 0; b < 4; b++)
        if (p->why >> b & 1) n += sprintf(why + n, "%s%s", n ? ", " : " (", wn[b]);
    if (n) sprintf(why + n, ")");
    sprintf(buf, "%s (%04x)%s: %u cmds, load %s%s store %s%s", p->rt < KH1_RT_COUNT ? rt[p->rt] : "?",
            (u32)p->fbp * 32, p->depth < KH1_DS_COUNT ? ds[p->depth] : " depth ?", p->ndraw,
            p->load ? "LOAD" : "DONT_CARE", p->cleared ? " (cleared)" : "", st[p->store], why);
    if (p->depth != KH1_DS_NONE && p->depth < KH1_DS_COUNT)
        sprintf(buf + strlen(buf), ", depth load %s store %s%s", p->dload ? "LOAD" : "DONT_CARE",
                p->zwrite ? st[p->dstore] : "none", p->zcleared ? " (cleared)" : "");
    if (p->feedback) sprintf(buf + strlen(buf), ", samples itself");
    return buf;
}
