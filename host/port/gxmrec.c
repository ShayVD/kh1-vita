/* The command list as GXM calls, a "null GXM" (include/platform/gxmrec.h, docs/renderer-spec.md 4.13
 * "Session 128"): one frame of cmdbuf.c's recorder walked into the calls a Vita renderer makes, checked by
 * tests/host/cmdbuf_test.c ("gxm": the calls replayed through its rasteriser give the commands' pixels).  Plain C
 * with no libc but memset / memcmp / sprintf / strlen (the Vita build compiles host/port/).  Not part of the PS2 build
 * (it lives outside src/). */
#include "common.h"
#include "platform/gxmrec.h"
#include "platform/primasm.h"
#include "platform/target.h"
#include "platform/texfmt.h"
#include "platform/vertex.h"
#include "platform/depth.h"
#include "platform/texfunc.h"
#include "platform/shadergen.h"

int sprintf(char *, const char *, ...);
void *memset(void *, int, __SIZE_TYPE__);
int memcmp(const void *, const void *, __SIZE_TYPE__);
void *memcpy(void *, const void *, __SIZE_TYPE__);
__SIZE_TYPE__ strlen(const char *);

void kh1_gxm_clear(KH1GxmRec *g) { memset(g, 0, sizeof *g); }

static KH1GxmCall *emit(KH1GxmRec *g, u32 op, u32 cmd) {
    KH1GxmCall *c;
    if (g->n == KH1_GXM_CALLS) { g->frame.lost++; return 0; }
    c = &g->call[g->n++];
    memset(c, 0, sizeof *c);
    c->op = (u8)op;
    c->slot = c->pslot = -1;
    c->cmd = cmd;
    g->frame.calls++;
    return c;
}

static u32 pipe_index(KH1GxmRec *g, const KH1PipeKey *p) {
    u32 i;
    for (i = 0; i < g->npipe; i++)
        if (!memcmp(&g->pipe[i], p, sizeof *p)) return i;
    if (g->npipe == KH1_GXM_PIPES) { g->frame.lost++; return ~0u; }
    g->pipe[g->npipe] = *p;
    return g->npipe++;
}

static u32 frag_index(KH1GxmRec *g, const KH1ShaderKey *k) {
    u32 i;
    for (i = 0; i < g->nfrag; i++)
        if (!memcmp(&g->frag[i], k, sizeof *k)) return i;
    if (g->nfrag == KH1_GXM_FRAGS) { g->frame.lost++; return ~0u; }
    g->frag[g->nfrag] = *k;
    return g->nfrag++;
}

/* what is set in the open scene */
typedef struct {
    int open;            /* a scene is open: the pass index + 1 */
    u32 pipe;            /* ~0u: nothing set */
    u32 vert;            /* the vertex variant set with it (a native draw's differs, natdraw.h) */
    u8 exact;            /* and the exact form asked for with it (fragcut) */
    int tex;             /* SET_TEXTURE given */
    s16 tslot, pslot;
    u8 src, wtex, sreg;
    u32 tex0_lo, tex0_hi;
    u32 tile, tile2;     /* (regtile, regmap) the bound texture's tile form on u and on v: tile_of() of the command that set it */
    int region;
    s16 sx0, sy0, sx1, sy1;
    int uni;             /* (cmdptr) SET_UNIFORMS given in the scene, with uoff */
    u32 uoff;
} Bound;

/* #256 (shring, below): the 3D target's passes joined into one scene this frame: the first of them (pa), the last (the
 * tail), the tail's commands' end, the joined passes' Z write, and the command being walked */
static int shr_live;
static u32 shr_pa, shr_ptail, shr_T, shr_tend, shr_cur;
static u8 shr_zw, shr_src;
/* the pass a draw of pass p is drawn in: a joined pass draws in the first one's scene */
static u32 shr_map(const KH1CmdRec *r, u32 p) {
    return shr_live && p > shr_pa && p <= shr_ptail && r->pass[p].tgt == shr_T ? shr_pa : p;
}

static void end_scene(KH1GxmRec *g, const KH1CmdRec *r, Bound *b) {
    const KH1CmdPass *p;
    KH1GxmCall *c;
    if (!b->open) return;
    p = &r->pass[b->open - 1];
    if (shr_live && (u32)b->open - 1 == shr_pa) { /* the joined scene: the tail's stores, any joined pass's Z write */
        const KH1CmdPass *t = &r->pass[shr_ptail];
        int whole = shr_cur >= shr_tend; /* (ended inside the tail: stored, and the rest of the tail loads it) */
        c = emit(g, KH1_GXM_END_SCENE, t->cmd0 + t->ncmd);
        if (c) {
            c->tgt = p->tgt;
            c->rt = p->rt;
            c->depth = p->depth;
            c->store = whole ? t->store : KH1_STORE_STORE;
            c->dstore = p->depth != KH1_DS_NONE && shr_zw ? (whole ? t->dstore : KH1_STORE_STORE) : KH1_STORE_DISCARD;
            if (c->store != KH1_STORE_DISCARD) g->frame.stores++;
        }
        shr_live = 0; /* (a later draw of the tail is its own pass again) */
        b->open = 0;
        return;
    }
    c = emit(g, KH1_GXM_END_SCENE, p->cmd0 + p->ncmd);
    if (c) {
        c->tgt = p->tgt;
        c->rt = p->rt;
        c->depth = p->depth;
        c->store = p->store;
        c->dstore = p->depth != KH1_DS_NONE && p->zwrite ? p->dstore : KH1_STORE_DISCARD;
        if (p->store != KH1_STORE_DISCARD) g->frame.stores++;
    }
    b->open = 0;
}

static void begin_scene(KH1GxmRec *g, const KH1CmdRec *r, Bound *b, u32 pass) {
    const KH1CmdPass *p = &r->pass[pass];
    KH1GxmCall *c = emit(g, KH1_GXM_BEGIN_SCENE, p->cmd0);
    if (c) {
        c->tgt = p->tgt;
        c->rt = p->rt;
        c->psm = p->psm;
        c->depth = p->depth;
        c->fbp = p->fbp;
        c->fbw = p->fbw;
        c->w = (u16)p->w;
        c->h = (u16)p->h;
        c->load = p->load;
        c->dload = p->depth != KH1_DS_NONE ? p->dload : KH1_LOAD_DONT_CARE;
        c->cleared = p->cleared;
        c->uoff = p->uoff;
        c->alias = p->atlas ? 2 : p->copy || p->nolook; /* (cmdbuf.h shcopy: a copy of the slot, not the slot a lookup by kind wants;
                                                        * shatlas: 2 the copies' atlas, in main memory) */
        if (p->atlas) c->dy = p->rh;
        if (p->load == KH1_LOAD_LOAD) g->frame.loads++;
    }
    if (p->depth == KH1_DS_HEAD) kh1_gxm_head_scenes++;
    g->frame.scenes++;
    memset(b, 0, sizeof *b);
    b->open = (int)pass + 1;
    b->pipe = ~0u;
}

/* ---- 2026-11-14 (gxmrec.h fragcut): the shader a draw can do with ---- */
int kh1_gxm_fragcut = 1;
u32 kh1_gxm_fragcut_draws, kh1_gxm_fragcut_exact;
/* the command's pipeline, or `out` filled with its cheaper equal; *exact: it must run in the exact form */
static const KH1PipeKey *frag_cut(const KH1CmdRec *r, const KH1Cmd *k, KH1PipeKey *out, u8 *exact) {
    const KH1PipeKey *q = &k->d->pipe[0];
    const KH1ShaderKey *s = &q->shader;
    *exact = 0;
    if (!kh1_gxm_fragcut || k->d->n != 1 || k->d->setup || k->nmat || k->xv || k->xi32 || !k->hasv || k->lost || !k->nv || k->nv > 384) return q;
    if (s->tex != KH1_TEXFMT_RGBA8 || !s->texa || s->setup || s->fetch || s->fog || s->discard || s->lin) return q;
    if (q->blend || (q->mask & 8) || q->stencil || q->cls != KH1_PA_TRIANGLES) return q; /* its alpha goes nowhere */
    if ((s->tfx & 3) != KH1_TFX_MODULATE && (s->tfx & 3) != KH1_TFX_DECAL) return q;
    if ((s->tfx & 3) == KH1_TFX_MODULATE) { /* Ct x 0x80 >> 7 is Ct */
        const KH1GpuVert *v = (const KH1GpuVert *)(const void *)(r->vring.base + r->vring.cur * r->vring.slot + k->v0 * 32);
        u32 i;
        if ((u64)k->v0 * 32 + (u64)k->nv * 32 > r->vring.head) return q;
        for (i = 0; i < k->nv; i++)
            if (v[i].rgba[0] != 0x80 || v[i].rgba[1] != 0x80 || v[i].rgba[2] != 0x80) return q;
    }
    *out = *q;
    out->shader.texa = 0;
    out->shader.tfx = KH1_TFX_DECAL;
    out->shader.tcc = 1;
    if (k->d->sampler.linear && kh1_gxm_fragcut != 2) *exact = 1, kh1_gxm_fragcut_exact++;
    kh1_gxm_fragcut_draws++;
    return out;
}

/* ---- 2026-12-29 (gxmrec.h tgtalpha): a render target's alpha as a texel's ---- */
int kh1_gxm_tgtalpha = 1;
u32 kh1_gxm_tgtalpha_draws;
u32 kh1_gxm_date_draws[2]; /* (#563: DATE by the stencil, and in the draw's shader) */
u32 kh1_gxm_head_scenes;   /* (#563: scenes with the talking heads' own depth buffer, target.h) */
/* the backend's log (none where there is no such function) */
extern void kh1_vita_log(const char *fmt, ...) __attribute__((weak));
/* tgtalpha=2: a line for each kind of draw changed (its pipeline, blend, and the targets' kinds), the first 64 */
static void tgt_say(const KH1CmdRec *r, const KH1Cmd *k, const KH1PipeKey *q, u32 src) {
    static struct { KH1PipeKey q; u32 from, to, abcd; } seen[64];
    static u32 n;
    const KH1GpuVert *v = (const KH1GpuVert *)(const void *)(r->vring.base + r->vring.cur * r->vring.slot + k->v0 * 32);
    u32 i, from = src - 1 < r->ntgt ? r->tgt[src - 1] : ~0u, to = r->pass[k->pass].rt, flat;
    for (i = 0; i < n; i++)
        if (seen[i].from == from && seen[i].to == to && seen[i].abcd == k->d->blend.abcd && !memcmp(&seen[i].q, q, sizeof *q)) return;
    if (n == 64 || !kh1_vita_log) return;
    seen[n].q = *q;
    seen[n].from = from;
    seen[n].to = to;
    seen[n++].abcd = k->d->blend.abcd;
    flat = k->hasv && !k->nmat && !k->xv && !k->xi32 && !k->lost && k->nv && (u64)k->v0 * 32 + 32 <= r->vring.head;
    kh1_vita_log("kh1-tgtalpha: frame %u: target kind %u (FBP %03x) sampled into kind %u: ALPHA %02x, TEST %u against %02x, %u vertices, "
                 "the first's alpha %02x%s: %s\n", r->total.frames, from & 0xFF, from >> 8 & 0xFFF, to, k->d->blend.abcd, k->d->atest.atst,
                 k->d->atest.aref, k->nv, flat ? v[0].rgba[3] : 0, flat ? "" : " (not known)", kh1_pipekey_str(q));
}
/* the pipeline q of a draw that samples a target: q itself, or `out` with the shader that reads the target's alpha back */
static const KH1PipeKey *tgt_alpha(const KH1CmdRec *r, const KH1Cmd *k, const KH1PipeKey *q, KH1PipeKey *out, u32 src) {
    const KH1ShaderKey *s = &q->shader;
    if (s->tex != KH1_TEXFMT_RGBA8 || s->texa || s->tcc != 1 || s->tfx > KH1_TFX_HIGHLIGHT2 || s->setup) return q;
    if (!s->discard && !s->fetch && !(q->mask & 8) && !(q->blend && k->d->blend.csel == 0)) return q; /* its alpha goes nowhere */
    if (kh1_gxm_tgtalpha == 2) tgt_say(r, k, q, src);
    if (out != q) *out = *q;
    out->shader.tcc = KH1_TCC_TGT;
    kh1_gxm_tgtalpha_draws++;
    return out;
}

/* 2026-11-15 (sampler.h kh1_sampler_tile, the Vita's regtile): the backend binds a tile texture or the cache's entry
 * by the sampler of the command that sets the texture, so two draws of one TEX0 whose REGION_REPEAT tiles differ (or
 * one tiled, one not) are two bindings: the tile bits and masks, 0 with no tile (always, where kh1_sampler_tile is 0) */
static u32 tile_of(const KH1SamplerAxis *a) { /* (2026-11-15, regmap: an axis a word, the kind and both bounds) */
    return a->tile ? (u32)a->tile << 20 | (u32)a->lo << 10 | (u32)a->hi : 0;
}

static void draw(KH1GxmRec *g, const KH1CmdRec *r, Bound *b, u32 ci) {
    const KH1Cmd *k = &r->cmd[ci];
    const KH1DrawState *d = k->d;
    const KH1PipeKey *ps[4];
    KH1PipeKey clear, cut, ta[2];
    KH1GxmCall *c;
    u32 n = 0, i;
    u8 exact = 0, src = shr_src ? shr_src : k->samples; /* (#256 shring: a moved shadow sprite samples its chain's copy) */
    u32 pass = shr_map(r, k->pass);
    if (b->open != (int)pass + 1) { /* (the keep scene's Bound says its draws' pass is open: bgkeep below) */
        end_scene(g, r, b);
        begin_scene(g, r, b, pass);
    }
    if (d->setup) { /* the clear, then the set-up (drawstate.h kh1_date_clear_pipe) */
        kh1_date_clear_pipe(&d->setup_pipe, &clear);
        ps[n++] = &clear;
        ps[n++] = &d->setup_pipe;
    }
    for (i = 0; i < d->n; i++) ps[n++] = &d->pipe[i];
    if (!n || !k->nv) return;
    if (d->atest.date) kh1_gxm_date_draws[!d->setup]++;
    if (n == 1) ps[0] = frag_cut(r, k, &cut, &exact);
    if (src && kh1_gxm_tgtalpha)
        for (i = 0; i < d->n; i++) ps[n - d->n + i] = tgt_alpha(r, k, ps[n - d->n + i], &ta[i], src);
    /* the texture: the cache's entry or a target's own (the same for every GPU draw of the command) */
    if (d->pipe[0].shader.tex &&
        (!b->tex || b->tslot != k->tslot || b->pslot != k->pslot || b->src != src || b->sreg != k->sreg || b->wtex != k->wtex || b->tex0_lo != d->tex0_lo ||
         b->tex0_hi != d->tex0_hi || b->tile != tile_of(&d->sampler.u) || b->tile2 != tile_of(&d->sampler.v))) {
        c = emit(g, KH1_GXM_SET_TEXTURE, ci);
        if (c) {
            c->slot = src ? -1 : k->tslot;
            c->pslot = d->pipe[0].shader.tex >= KH1_TEXFMT_P8 ? k->pslot : -1; /* an indexed texture's palette */
            c->src = src;
            c->sreg = shr_src ? 0 : k->sreg;
            c->wtex = k->wtex;
            c->tex0_lo = d->tex0_lo;
            c->tex0_hi = d->tex0_hi;
        }
        b->tex = 1;
        b->tslot = k->tslot;
        b->pslot = k->pslot;
        b->src = src;
        b->sreg = k->sreg;
        b->wtex = k->wtex;
        b->tex0_lo = d->tex0_lo;
        b->tex0_hi = d->tex0_hi;
        b->tile = tile_of(&d->sampler.u);
        b->tile2 = tile_of(&d->sampler.v);
        g->frame.textures++;
    }
    if (!b->region || b->sx0 != k->k->sx0 || b->sy0 != k->k->sy0 || b->sx1 != k->k->sx1 || b->sy1 != k->k->sy1) {
        c = emit(g, KH1_GXM_SET_REGION, ci);
        if (c) {
            c->sx0 = (s16)k->k->sx0;
            c->sy0 = (s16)k->k->sy0;
            c->sx1 = (s16)k->k->sx1;
            c->sy1 = (s16)k->k->sy1;
        }
        b->region = 1;
        b->sx0 = (s16)k->k->sx0;
        b->sy0 = (s16)k->k->sy0;
        b->sx1 = (s16)k->k->sx1;
        b->sy1 = (s16)k->k->sy1;
        g->frame.regions++;
    }
    /* (every command had its own slot; 2026-11-16, cmdptr: commands of one kept record share it, and the slot already
     * given in the scene is not given again) */
    if (!kh1_cmd_cmdptr || !b->uni || b->uoff != k->uoff) {
        c = emit(g, KH1_GXM_SET_UNIFORMS, ci);
        if (c) c->uoff = k->uoff;
        b->uni = 1;
        b->uoff = k->uoff;
        g->frame.uniforms++;
    }
    for (i = 0; i < n; i++) {
        u32 pi = pipe_index(g, ps[i]), vi;
        KH1VertKey vk;
        kh1_vertkey_of(ps[i], &vk);
        vi = k->nmat && k->skin == 6 ? KH1_VERT_PPP : kh1_vertkey_index(&vk) + (k->nmat ? k->skin == 5 ? KH1_VERT_SKIN5 : k->skin == 4 ? KH1_VERT_MAP : k->skin == 3 ? KH1_VERT_LIT : k->skin == 2 ? KH1_VERT_SKIN4
                                              : k->skin ? KH1_VERT_SKIN : KH1_VERT_NAT : 0);
        /* (2026-11-01: skin; 2026-11-07: skin 2, natvb13's four-bone entries; 0.0.42: 3, natvb12's lit entries;
         * 2026-11-12: 5, natvb13's five-bone ones) */
        if (pi != b->pipe || vi != b->vert || exact != b->exact) {
            c = emit(g, KH1_GXM_SET_PROGRAMS, ci);
            if (c) {
                c->pipe = pi;
                c->frag = frag_index(g, &ps[i]->shader);
                c->vert = vi;
                c->exact = exact;
            }
            b->pipe = pi;
            b->vert = vi;
            b->exact = exact;
            g->frame.programs++;
        }
        c = emit(g, KH1_GXM_DRAW, ci);
        if (c) {
            c->cls = ps[i]->cls;
            c->stencil = ps[i]->stencil;
            c->v0 = k->v0;
            c->nv = k->nv;
            c->nmat = k->nmat;
            c->cull = k->cull;
            c->moff = k->moff;
        }
        g->frame.draws++;
    }
}

/* ---- 2026-11-14 (gxmrec.h bgkeep): the 3D target's unchanged leading draws kept in a target of their own ---- */
int kh1_gxm_bgkeep = 1;
/* bgkeep=3: as 1, with a line a change of plan (the backend's log; none where there is no such function) */
#define KEEP_SAY(...) do { if (kh1_gxm_bgkeep == 3 && kh1_vita_log) kh1_vita_log(__VA_ARGS__); } while (0)

typedef struct {
    u32 n;                        /* eligible leading draws */
    u32 ci[KH1_GXM_KEEP_MAX];     /* their commands */
    u32 h1[KH1_GXM_KEEP_MAX], h2[KH1_GXM_KEEP_MAX]; /* running hashes */
    u32 big;                      /* 1 + the last one whose triangles cover at least seven eighths of the target */
    u32 kpx[KH1_GXM_KEEP_MAX];    /* running sum of the pixels their triangles cover, K pixels */
    u8 zw[KH1_GXM_KEEP_MAX];      /* after draw i: a constant depth over the whole target */
    f32 z[KH1_GXM_KEEP_MAX];
    u32 pass;
} KeepScan;

static void kh_mix(u32 *h1, u32 *h2, const void *p, u32 n) {
    const u8 *b = (const u8 *)p;
    u32 a = *h1, c = *h2, i;
    for (i = 0; i < n; i++) {
        a = (a ^ b[i]) * 16777619u;
        c = (c + b[i]) * 2654435761u;
        c ^= c >> 15;
    }
    *h1 = a;
    *h2 = c;
}

/* a GS path draw of sprites (two triangles a rectangle) that covers every pixel of a w x h target: each six vertices an
 * axis-aligned rectangle, all of them the target's whole height (then their columns must join across its width) or its
 * whole width (their rows).  A pixel is covered when its centre is in [lo, hi) (the top-left rule) */
static int keep_covers(const KH1GpuVert *v, u32 nv, f32 w, f32 h) {
    f32 lo[16], hi[16], t, reach;
    u32 n = 0, i, j, q, cols = 1, rows = 1;
    if (!nv || nv % 6 || nv > 96) return 0;
    for (q = 0; q < nv; q += 6) {
        f32 x0 = v[q].x, x1 = v[q].x, y0 = v[q].y, y1 = v[q].y;
        for (i = 1; i < 6; i++) {
            if (v[q + i].x < x0) x0 = v[q + i].x;
            if (v[q + i].x > x1) x1 = v[q + i].x;
            if (v[q + i].y < y0) y0 = v[q + i].y;
            if (v[q + i].y > y1) y1 = v[q + i].y;
        }
        for (i = 0; i < 6; i++) { /* a rectangle's two triangles: every vertex a corner, each triangle three of them */
            if ((v[q + i].x != x0 && v[q + i].x != x1) || (v[q + i].y != y0 && v[q + i].y != y1)) return 0;
        }
        { /* each triangle three different corners, the corner each lacks opposite the other's: the two halves of one diagonal */
            u32 m0 = 0, m1 = 0, c0 = 4, c1 = 4;
            for (i = 0; i < 3; i++) m0 |= 1u << ((v[q + i].x == x1) | (v[q + i].y == y1) << 1);
            for (i = 3; i < 6; i++) m1 |= 1u << ((v[q + i].x == x1) | (v[q + i].y == y1) << 1);
            for (i = 0; i < 4; i++) {
                if ((m0 ^ 15) == 1u << i) c0 = i;
                if ((m1 ^ 15) == 1u << i) c1 = i;
            }
            if (c0 > 3 || c1 > 3 || (c0 ^ c1) != 3 || !(x1 > x0) || !(y1 > y0)) return 0;
        }
        if (!(y0 <= 0.5f && y1 > h - 0.5f)) cols = 0;
        if (!(x0 <= 0.5f && x1 > w - 0.5f)) rows = 0;
        lo[n] = x0; hi[n] = x1;      /* (columns; the rows' ends are taken again below when it is rows) */
        n++;
    }
    if (!cols && !rows) return 0;
    if (!cols) {
        for (q = 0, n = 0; q < nv; q += 6, n++) {
            f32 y0 = v[q].y, y1 = v[q].y;
            for (i = 1; i < 6; i++) {
                if (v[q + i].y < y0) y0 = v[q + i].y;
                if (v[q + i].y > y1) y1 = v[q + i].y;
            }
            lo[n] = y0; hi[n] = y1;
        }
    }
    for (i = 1; i < n; i++) /* by their start */
        for (j = i; j > 0 && lo[j] < lo[j - 1]; j--) {
            t = lo[j]; lo[j] = lo[j - 1]; lo[j - 1] = t;
            t = hi[j]; hi[j] = hi[j - 1]; hi[j - 1] = t;
        }
    if (lo[0] > 0.5f) return 0;
    reach = hi[0];
    for (i = 1; i < n; i++) {
        if (lo[i] > reach) return 0;
        if (hi[i] > reach) reach = hi[i];
    }
    return reach > (cols ? w : h) - 0.5f;
}

/* the pass's leading draws that can be kept, from command c0 (its first draw) */
static void keep_scan(KH1GxmKeep *kp, const KH1CmdRec *r, u32 c0, KeepScan *o) {
    const KH1CmdPass *p = &r->pass[r->cmd[c0].pass];
    const u8 *vb = r->vring.base + r->vring.cur * r->vring.slot, *ub = r->uring.base + r->uring.cur * r->uring.slot;
    u32 i, h1 = 2166136261u, h2 = 0x9E3779B9u, kpx = 0, px = 0;
    u8 zw = 0;
    f32 z = 0.0f;
    o->n = o->big = 0;
    o->pass = r->cmd[c0].pass;
    kh_mix(&h1, &h2, &p->w, sizeof p->w);
    kh_mix(&h1, &h2, &p->h, sizeof p->h);
    for (i = c0; i < r->ncmd && o->n < KH1_GXM_KEEP_MAX; i++) {
        const KH1Cmd *k = &r->cmd[i];
        const KH1PipeKey *q = &k->d->pipe[0];
        const KH1GpuVert *v;
        f32 x0, x1, y0, y1, area;
        u32 j, box;
        int cover;
        if (k->kind == KH1_CMD_TEXTURE) continue;                       /* a texture entry filled: not a draw of this frame's */
        if (k->kind == KH1_CMD_CLUT) { if (k->x.src) break; continue; } /* a palette read back from a target ends the scene */
        if (k->kind == KH1_CMD_UPLOAD) { if (k->x.src || k->x.dst == p->tgt + 1u) break; continue; }
        if (k->kind != KH1_CMD_DRAW || k->pass != o->pass) break;
        if (k->nmat || k->xv || k->xi32 || !k->hasv || k->lost || !k->nv || k->samples || k->d->n != 1 || k->d->setup) break;
        if ((u64)k->v0 * 32 + (u64)k->nv * 32 > r->vring.head || k->uoff + 64 > r->uring.head) break;
        if (q->cls != KH1_PA_TRIANGLES || q->ztest != KH1_ZTST_ALWAYS || q->stencil || q->shader.fetch || q->shader.setup) break;
        if (q->shader.tex) {
            if (k->tslot < 0 || k->tslot >= 256) break;
            if (q->shader.tex >= KH1_TEXFMT_P8 && (k->pslot < 0 || k->pslot >= 256 || kp->pal_rb[k->pslot] == kp->frame)) break;
        }
        v = (const KH1GpuVert *)(const void *)(vb + k->v0 * 32);
        cover = k->k->sx0 <= 0 && k->k->sy0 <= 0 && k->k->sx1 >= (s32)p->w && k->k->sy1 >= (s32)p->h &&
                keep_covers(v, k->nv, (f32)p->w, (f32)p->h);
        /* the first one defines every pixel and channel of the target */
        if (!o->n && (!cover || q->blend || q->mask != 0xF || q->shader.discard)) break;
        if (q->zwrite) { /* depth only as one value over the whole target */
            if (!cover || q->shader.discard) break;
            for (j = 1; j < k->nv; j++)
                if (memcmp(&v[j].z, &v[0].z, sizeof v[0].z)) break;
            if (j < k->nv) break;
            zw = 1;
            z = v[0].z;
        }
        kh_mix(&h1, &h2, k->k, sizeof *k->k);
        kh_mix(&h1, &h2, k->d, sizeof *k->d);
        kh_mix(&h1, &h2, ub + k->uoff, 64);
        kh_mix(&h1, &h2, &k->nv, sizeof k->nv);
        kh_mix(&h1, &h2, &k->sk, sizeof k->sk);
        kh_mix(&h1, &h2, &k->wtex, 1);
        x0 = x1 = v[0].x;
        y0 = y1 = v[0].y;
        area = 0.0f;
        for (j = 0; j < k->nv; j++) {
            kh_mix(&h1, &h2, &v[j], 29); /* (to f: the three bytes after it are padding) */
            if (v[j].x < x0) x0 = v[j].x;
            if (v[j].x > x1) x1 = v[j].x;
            if (v[j].y < y0) y0 = v[j].y;
            if (v[j].y > y1) y1 = v[j].y;
            if (j % 3 == 2) { /* the pixels it shades: the triangle's area, by the share of its box inside the scissor */
                const KH1GpuVert *t = &v[j - 2];
                f32 ax0 = t[0].x, ax1 = t[0].x, ay0 = t[0].y, ay1 = t[0].y, bw, bh, cw2, ch2,
                    ar = (t[1].x - t[0].x) * (t[2].y - t[0].y) - (t[1].y - t[0].y) * (t[2].x - t[0].x);
                u32 e;
                for (e = 1; e < 3; e++) {
                    if (t[e].x < ax0) ax0 = t[e].x;
                    if (t[e].x > ax1) ax1 = t[e].x;
                    if (t[e].y < ay0) ay0 = t[e].y;
                    if (t[e].y > ay1) ay1 = t[e].y;
                }
                bw = ax1 - ax0;
                bh = ay1 - ay0;
                if (ax0 < (f32)k->k->sx0) ax0 = (f32)k->k->sx0;
                if (ay0 < (f32)k->k->sy0) ay0 = (f32)k->k->sy0;
                if (ax1 > (f32)k->k->sx1) ax1 = (f32)k->k->sx1;
                if (ay1 > (f32)k->k->sy1) ay1 = (f32)k->k->sy1;
                cw2 = ax1 - ax0;
                ch2 = ay1 - ay0;
                if (ar < 0) ar = -ar;
                if (bw > 0 && bh > 0 && cw2 > 0 && ch2 > 0) area += 0.5f * ar * (cw2 / bw) * (ch2 / bh);
            }
        }
        if (q->shader.tex) {
            kh_mix(&h1, &h2, &k->tslot, sizeof k->tslot);
            kh_mix(&h1, &h2, &kp->tex_fill[k->tslot], 4);
            if (q->shader.tex >= KH1_TEXFMT_P8) {
                kh_mix(&h1, &h2, &k->pslot, sizeof k->pslot);
                kh_mix(&h1, &h2, &kp->pal_fill[k->pslot], 4);
            }
        }
        if (x0 < (f32)k->k->sx0) x0 = (f32)k->k->sx0;
        if (y0 < (f32)k->k->sy0) y0 = (f32)k->k->sy0;
        if (x1 > (f32)k->k->sx1) x1 = (f32)k->k->sx1;
        if (y1 > (f32)k->k->sy1) y1 = (f32)k->k->sy1;
        box = x1 > x0 && y1 > y0 ? (u32)((x1 - x0) * (y1 - y0)) : 0;
        px += area < 4.0e9f ? (u32)area : 0;
        kpx = px >> 10;
        if (kh1_gxm_bgkeep == 3 && kp->frame % 64 == 0)
            KEEP_SAY("kh1-gxm: bgkeep: frame %u draw %u: command %u, %u vertices, %u pixels (box %u), %s%s%s\n", kp->frame, o->n, i, k->nv,
                     (u32)area, box, q->blend ? "blended" : "opaque", q->shader.tex ? ", textured" : "", cover ? ", covers the target" : "");
        o->ci[o->n] = i;
        o->h1[o->n] = h1;
        o->h2[o->n] = h2;
        o->kpx[o->n] = kpx;
        o->zw[o->n] = zw;
        o->z[o->n] = z;
        o->n++;
        if (area >= (f32)(p->w * p->h) * 0.875f) o->big = o->n;
    }
}

/* the copy's pipeline: an opaque sprite of the target's own texels (the DECAL state's pipeline with shadergen.h's copy
 * shader), UV, nearest, every channel written, no test; depth written or not */
static int keep_pipe(KH1GxmKeep *kp, const KH1CmdPass *p) {
    KH1DrawRegs rg;
    KH1DrawState d;
    const KH1PipeKey *q;
    memset(&rg, 0, sizeof rg);
    rg.prim = 6 | 1u << 4 | 1u << 8;                     /* a sprite, TME, FST */
    rg.frame_lo = p->fbp | (u32)p->fbw << 16;            /* CT32, FBMSK 0 */
    rg.zbuf_hi = kp->zw ? 0 : 1;                         /* ZMSK */
    rg.test_lo = 1u << 16 | 1u << 17;                    /* ZTE, ZTST ALWAYS; no alpha test, no DATE */
    rg.tex0_lo = 10u << 26;                              /* CT32, TW 10 */
    rg.tex0_hi = 9u >> 2 | 1u << 2 | 1u << 3;            /* TH 9, TCC 1, TFX DECAL */
    rg.tex0_lo |= (9u & 3) << 30;
    rg.clamp_lo = 1 | 1 << 2;                            /* CLAMP on both axes */
    kh1_drawstate_of(&rg, &d);
    q = &d.pipe[0];
    kp->pipe_ok = d.n == 1 && !d.setup && q->cls == KH1_PA_TRIANGLES && !q->blend && q->mask == 0xF && q->ztest == KH1_ZTST_ALWAYS &&
                  !q->stencil && q->shader.tex == KH1_TEXFMT_RGBA8 && !q->shader.texa && q->shader.tfx == KH1_TFX_DECAL &&
                  q->shader.tcc && q->shader.fst && !q->shader.fog && !q->shader.fetch && !q->shader.discard && !q->shader.su &&
                  !q->shader.sv && !q->shader.setup;
    kp->pipe = *q;
    kp->pipe.shader.tfx = KH1_TFX_COPY; /* the texel as it is: the target's alpha is not a texture's (shadergen.h) */
    kp->pipe.shader.tcc = 1;
    if (p->depth == KH1_DS_NONE) kp->pipe.zwrite = 0;
    if (kp->pipe_ok && kp->zw && p->depth != KH1_DS_NONE && !kp->pipe.zwrite) kp->pipe_ok = 0;
    return kp->pipe_ok;
}

/* the kept background copied into the open scene of pass p: one draw in place of the kept ones */
static void keep_copy(KH1GxmRec *g, const KH1CmdRec *r, Bound *b, const KeepScan *ks) {
    KH1GxmKeep *kp = &g->keep;
    const KH1CmdPass *p = &r->pass[ks->pass];
    KH1GxmCall *c;
    KH1VertKey vk;
    u32 pi, vi;
    if (b->open != (int)ks->pass + 1) {
        end_scene(g, r, b);
        begin_scene(g, r, b, ks->pass);
    }
    if ((c = emit(g, KH1_GXM_SET_TEXTURE, ~0u)) != 0) {
        c->src = KH1_GXM_KEEP_TGT + 1;
        c->wtex = 2;
    }
    b->tex = 0; /* the next textured draw binds its own */
    g->frame.textures++;
    if ((c = emit(g, KH1_GXM_SET_REGION, ~0u)) != 0) {
        c->sx1 = (s16)p->w;
        c->sy1 = (s16)p->h;
    }
    b->region = 1;
    b->sx0 = b->sy0 = 0;
    b->sx1 = (s16)p->w;
    b->sy1 = (s16)p->h;
    g->frame.regions++;
    if ((c = emit(g, KH1_GXM_SET_UNIFORMS, ~0u)) != 0) c->uoff = r->cmd[ks->ci[0]].uoff; /* (the shader reads none of them) */
    g->frame.uniforms++;
    b->uni = 0; /* (cmdptr: the next draw gives its own) */
    pi = pipe_index(g, &kp->pipe);
    kh1_vertkey_of(&kp->pipe, &vk);
    vi = kh1_vertkey_index(&vk);
    if ((c = emit(g, KH1_GXM_SET_PROGRAMS, ~0u)) != 0) {
        c->pipe = pi;
        c->frag = frag_index(g, &kp->pipe.shader);
        c->vert = vi;
    }
    b->pipe = pi;
    b->vert = vi;
    b->exact = 0;
    g->frame.programs++;
    if ((c = emit(g, KH1_GXM_DRAW, ~0u)) != 0) {
        c->cls = KH1_PA_TRIANGLES;
        c->v0 = kp->v0;
        c->nv = 6;
        c->keep = 1;
    }
    g->frame.draws++;
}

/* the keep scene: the kept draws once more, into their own target (after the frame's last scene: every texture entry
 * and palette they bind is as their draws found it, cmdbuf.h: neither cache refills an entry a draw of the frame uses) */
static void keep_scene(KH1GxmRec *g, const KH1CmdRec *r, const KeepScan *ks, u32 n) {
    const KH1CmdPass *p = &r->pass[ks->pass];
    KH1GxmCall *c;
    Bound b;
    u32 i;
    if ((c = emit(g, KH1_GXM_BEGIN_SCENE, ks->ci[0])) != 0) {
        c->tgt = KH1_GXM_KEEP_TGT;
        c->rt = p->rt;
        c->psm = p->psm;
        c->depth = KH1_DS_NONE;
        c->fbp = p->fbp;
        c->fbw = p->fbw;
        c->w = (u16)p->w;
        c->h = (u16)p->h;
        c->load = KH1_LOAD_DONT_CARE;
        c->dload = KH1_LOAD_DONT_CARE;
        c->cleared = 1;
        c->uoff = p->uoff;
        c->keep = 1;
    }
    g->frame.scenes++;
    memset(&b, 0, sizeof b);
    b.open = (int)ks->pass + 1; /* draw() then opens no scene of its own */
    b.pipe = ~0u;
    for (i = 0; i < n; i++) draw(g, r, &b, ks->ci[i]);
    if ((c = emit(g, KH1_GXM_END_SCENE, ks->ci[n - 1] + 1)) != 0) {
        c->tgt = KH1_GXM_KEEP_TGT;
        c->rt = p->rt;
        c->depth = KH1_DS_NONE;
        c->store = KH1_STORE_STORE;
        c->dstore = KH1_STORE_DISCARD;
        c->keep = 1;
        g->frame.stores++;
    }
}

/* the frame's plan: *use the kept draws to leave out (their commands in ks), *build the draws to keep at the frame's end */
static void keep_plan(KH1GxmRec *g, const KH1CmdRec *r, KeepScan *ks, u32 *use, u32 *build) {
    KH1GxmKeep *kp = &g->keep;
    const KH1CmdPass *p;
    u32 i, c0 = ~0u, common, want;
    *use = *build = 0;
    ks->n = 0;
    kp->frame++;
    for (i = 0; i < r->ncmd; i++) { /* what this frame fills (an entry a draw uses is not filled after it) */
        const KH1Cmd *k = &r->cmd[i];
        if (k->kind == KH1_CMD_TEXTURE && k->x.slot >= 0 && k->x.slot < 256) kp->tex_fill[k->x.slot] = kp->frame;
        else if (k->kind == KH1_CMD_CLUT && k->x.slot >= 0 && k->x.slot < 256) {
            if (k->x.src) kp->pal_rb[k->x.slot] = kp->pal_fill[k->x.slot] = kp->frame;
            else if (k->x.fill) kp->pal_fill[k->x.slot] = kp->frame;
        } else if (k->kind == KH1_CMD_DRAW && c0 == ~0u && k->pass < r->npass && r->pass[k->pass].rt == KH1_RT_MAIN) c0 = i;
    }
    if (kp->building) { /* the frame before ended with the keep scene: the backend says whether it drew it */
        kp->building = 0;
        kp->valid = kp->made;
        if (kp->valid) {
            kp->built++;
            kp->age = 0;
            kp->zw = kp->bzw;
            kp->z = kp->bz;
        } else
            kp->wait = 600; /* (no target for it: not every frame) */
    }
    /* A list that does not begin the 3D target afresh (no draw into it: a repeated or empty frame; or its first scene
     * loads what is there: the rest of a frame a store split) says nothing about the background: the kept one and the
     * frame before's run stay as they are, and are compared again with the next list that does */
    if (c0 == ~0u || r->ntgt > KH1_GXM_KEEP_TGT || r->dropped) return;
    p = &r->pass[r->cmd[c0].pass];
    if (p->load != KH1_LOAD_DONT_CARE || !p->w || !p->h || p->w > 2048 || p->h > 2048 ||
        (u64)r->vring.head + 32 + sizeof kp->v > KH1_RING_VERTEX_BYTES)
        return;
    keep_scan(kp, r, c0, ks);
    /* the kept background still holds this frame's leading draws: one copy for them */
    if (kp->valid && ks->n >= kp->n && ks->h1[kp->n - 1] == kp->h1 && ks->h2[kp->n - 1] == kp->h2) {
        p = &r->pass[ks->pass];
        if (kp->w == p->w && kp->h == p->h && keep_pipe(kp, p)) {
            static const s8 cx[6] = { 0, 1, 0, 1, 1, 0 }, cy[6] = { 0, 0, 1, 0, 1, 1 };
            f32 m = 8.0f;
            for (i = 0; i < 6; i++) { /* past the target's edges all round; s and t over the whole target (wtex 2) */
                KH1GpuVert *v = &kp->v[i];
                memset(v, 0, sizeof *v);
                v->x = cx[i] ? (f32)p->w + m : -m;
                v->y = cy[i] ? (f32)p->h + m : -m;
                v->z = kp->z;
                v->s = v->x / (f32)p->w;
                v->t = v->y / (f32)p->h;
                v->q = 1.0f;
                v->rgba[0] = v->rgba[1] = v->rgba[2] = v->rgba[3] = 0x80;
            }
            kp->v0 = (u32)((r->vring.head + 31) / 32);
            *use = kp->n;
            if (!kp->age) KEEP_SAY("kh1-gxm: bgkeep: frame %u: the kept background (%u draws, ~%u K pixels) copied from here on\n", kp->frame, kp->n, ks->kpx[kp->n - 1]);
            kp->used++;
            kp->age++;
            kp->draws_cut += kp->n - 1;
            kp->kpx_cut += ks->kpx[kp->n - 1] - ((p->w * p->h) >> 10);
            if (kp->age == 30) kp->backoff = 0; /* it lasted */
        }
    }
    if (!*use && kp->valid) { /* it did not last: wait longer before the next */
        kp->valid = 0;
        kp->dropped++;
        KEEP_SAY("kh1-gxm: bgkeep: frame %u: dropped after %u frames (%u leading draws now, kept %u)\n", kp->frame, kp->age, ks->n, kp->n);
        if (kp->age < 30) {
            kp->backoff = kp->backoff ? (kp->backoff < 64 ? kp->backoff * 2 : 128) : 4;
            kp->wait = kp->backoff;
        }
    }
    /* what this frame shares with the one before, to its last big draw */
    common = 0;
    while (common < ks->n && common < kp->pn && ks->h1[common] == kp->p1[common] && ks->h2[common] == kp->p2[common]) common++;
    want = common < ks->big ? common : ks->big;
    if (want < 2 || ks->kpx[want - 1] < KH1_GXM_KEEP_SCREENS * ((r->pass[ks->pass].w * r->pass[ks->pass].h) >> 10)) want = 0;
    if (want && want == kp->want) kp->stable++;
    else kp->stable = 0;
    kp->want = want;
    kp->pn = ks->n;
    for (i = 0; i < ks->n; i++) {
        kp->p1[i] = ks->h1[i];
        kp->p2[i] = ks->h2[i];
    }
    if (kp->wait) kp->wait--;
    /* the same for four frames, and nothing kept or fewer draws kept than have settled: keep them at this frame's end
     * (the copy in use, if any, is this frame's all the same: its pipeline and depth are put back) */
    if (want && kp->stable >= 2 && !kp->wait && (!*use || want > kp->n)) {
        KH1PipeKey pipe0 = kp->pipe;
        u8 zw0 = kp->zw, ok0 = kp->pipe_ok;
        f32 z0 = kp->z;
        int ok;
        kp->zw = ks->zw[want - 1];
        kp->z = ks->z[want - 1];
        ok = keep_pipe(kp, &r->pass[ks->pass]);
        kp->bzw = kp->zw;
        kp->bz = kp->z;
        kp->pipe = pipe0;
        kp->zw = zw0;
        kp->z = z0;
        kp->pipe_ok = ok0;
        if (ok) {
            *build = want;
            KEEP_SAY("kh1-gxm: bgkeep: frame %u: keeping %u of %u leading draws (~%u K pixels, depth %s%s)\n", kp->frame, want, ks->n,
                     ks->kpx[want - 1], kp->bzw ? "written" : "left", *use ? "; the shorter run copied meanwhile" : "");
        } else
            kp->wait = 600;
    }
}

/* ---- #256 (shring; docs/disney-castle-gpu.md "One 3D scene for the shadows"): every shadow chain's sprites drawn in
 * one scene of the 3D target ----
 * A shadow is a chain of three passes: the off-screen buffer, the slot capture (one sprite that blends the off-screen
 * buffer over what the slot holds) and the sprites on the 3D target that sample the slot.  The chains share the
 * off-screen buffer and the slot, so with hoist (cmdbuf.c) the list reads: chain 1's two passes, the 3D target's pass
 * (its main draws and shadow 1's sprites), chain 2's passes, the 3D target again for shadow 2's sprites, and so on:
 * one 3D scene a chain, each a full load and store of the 678 x 384 colour and depth for a draw or two.  Here, at the
 * call level, each capture but the last is followed by a copy of the slot, whole, into a target of its own (the chain's
 * slot surface: target SHR_TGT(k), not one of the recorder's), and the 3D target's draws between the first and the
 * last capture are held back and drawn just before the last capture's own 3D pass (the tail), all in one scene, each
 * moved sprite sampling its chain's copy.  The captures themselves still draw into the slot in the game's order (each
 * blends over what the one before left, so a chain cannot begin a slot surface of its own without a copy), and the
 * slot holds what it held before at every point.  Nothing moves when a held-back draw would read something a command
 * it passes writes (its sampled target, texture entry or palette slot; a sprite's copy when the slot is written between
 * its capture and it), when a command it passes touches the 3D target or its depth buffer, or when the passes differ
 * in size, kind or depth.  The commands are walked in a different order; none is moved in memory (cmdbuf.c's shcopy,
 * the same idea, rebuilt the command list and cost the GPU thread ~3 ms a picture: docs/shadow-copies.md).
 * config.txt shring= (vitagl.c reads it): 1 the default, 0 off, 2 a check form: the copies made and sampled, but each
 * draw where the game put it (the scenes split as with 0), to tell the copies' effect from the join's.  Only for a backend that sets kh1_gxm_shring_on (it
 * draws a DRAW with keep 2 from kh1_gxm_shring_v[slot]) */
#define KH1_GXM_SHRING_MAX 4   /* copies a frame (the game has three shadow windows; Disney Castle's rooms show up to three chains) */
#define KH1_GXM_SHRING_WHYS 20 /* (kept equal in vitagl.c's line) */
int kh1_gxm_shring = 1;
int kh1_gxm_shring_on;
u32 kh1_gxm_shring_frames, kh1_gxm_shring_copies, kh1_gxm_shring_cut, kh1_gxm_shring_whyn[KH1_GXM_SHRING_WHYS];
KH1GpuVert kh1_gxm_shring_v[KH1_GXM_SHRING_MAX][6];
typedef struct {
    u32 n;                                /* the captures */
    u32 cap[KH1_GXM_SHRING_MAX + 1];      /* their passes */
    u32 cend[KH1_GXM_SHRING_MAX + 1];     /* each one's last command */
    u32 fx[KH1_GXM_SHRING_MAX + 1];       /* the first command after it that writes the slot */
    u32 x, T, pa, ptail, a, t0, tend;     /* the slot, the 3D target, its first pass after capture 0, the tail; a: pa's
                                           * first command, t0 / tend the tail's first command and its end */
    u32 cut;                              /* the 3D target's scenes this leaves out */
    u8 zw;
    KH1PipeKey pipe;                      /* the copy's pipeline */
    u32 v0;
} ShrPlan;
static int shr_pipe(const KH1CmdPass *p, KH1PipeKey *out) { /* the copy's draw: a sprite, the slot as CT32 (cmdbuf.c shcopy_state) */
    KH1DrawRegs rg;
    KH1DrawState d;
    const KH1PipeKey *q;
    memset(&rg, 0, sizeof rg);
    rg.prim = 6 | 1u << 4 | 1u << 8;                     /* a sprite, TME, FST */
    rg.frame_lo = p->fbp | (u32)p->fbw << 16;            /* CT32, FBMSK 0 */
    rg.zbuf_hi = 1;                                      /* ZMSK */
    rg.test_lo = 1u << 16 | 1u << 17;                    /* ZTE, ZTST ALWAYS; no alpha test, no DATE */
    rg.tex0_lo = (u32)p->fbp * 32 | (u32)p->fbw << 14 | 8u << 26; /* the slot's own pages, CT32, TW 8 */
    rg.tex0_hi = 8u >> 2 | 1u << 2 | 1u << 3;            /* TH 8, TCC 1, TFX DECAL */
    rg.clamp_lo = 1 | 1 << 2;                            /* CLAMP on both axes */
    kh1_drawstate_of(&rg, &d);
    q = &d.pipe[0];
    if (!(d.n == 1 && !d.setup && q->cls == KH1_PA_TRIANGLES && !q->blend && q->mask == 0xF && q->ztest == KH1_ZTST_ALWAYS &&
          !q->stencil && q->shader.tex == KH1_TEXFMT_RGBA8 && !q->shader.texa && q->shader.tfx == KH1_TFX_DECAL && q->shader.tcc &&
          q->shader.fst && !q->shader.fog && !q->shader.fetch && !q->shader.discard && !q->shader.su && !q->shader.sv &&
          !q->shader.setup))
        return 0;
    *out = *q;
    out->shader.tfx = KH1_TFX_COPY; /* the texel as it is: a target's alpha is not a texture's (shadergen.h) */
    out->zwrite = 0;
    return 1;
}
#define SHR_TGT(k) (KH1_GXM_KEEP_TGT - 1u - (u32)(k))
#define SHR_NO(w) do { kh1_gxm_shring_whyn[w]++; return 0; } while (0)
static int shr_is_T(const KH1CmdRec *r, const KH1Cmd *c, u32 T) {
    return c->kind == KH1_CMD_DRAW && c->pass < r->npass && r->pass[c->pass].tgt == T;
}
static int shr_plan(const KH1CmdRec *r, ShrPlan *pl) {
    u32 i, j, k, ns = 0, wt = 0, wtex[8], wpal[8];
    const KH1CmdPass *pa;
    if (r->dropped || !r->npass) SHR_NO(1);
    pl->n = 0;
    pl->x = ~0u;
    for (i = 0; i < r->npass; i++) {
        const KH1CmdPass *p = &r->pass[i];
        if (p->rt != KH1_RT_SLOT || p->copy || p->tgt >= KH1_CMD_TARGETS || !p->ncmd) continue;
        if (pl->x == ~0u) pl->x = p->tgt;
        if (p->tgt != pl->x) continue; /* (another capture into the slot's pages at another width: not a shadow's) */
        if (pl->n == KH1_GXM_SHRING_MAX + 1) SHR_NO(3);
        pl->cap[pl->n++] = i;
    }
    if (pl->n < 2) SHR_NO(2); /* (one shadow or none: nothing to join; the usual) */
    for (i = 0; i + 1 < r->npass; i++) /* the passes in command order, none overlapping */
        if (r->pass[i].cmd0 + r->pass[i].ncmd > r->pass[i + 1].cmd0) SHR_NO(4);
    for (k = 0; k < pl->n; k++) pl->cend[k] = r->pass[pl->cap[k]].cmd0 + r->pass[pl->cap[k]].ncmd - 1;
    /* the 3D target: the target of the first draw after capture 0 that samples the slot */
    pl->T = ~0u;
    for (j = pl->cend[0] + 1; j < r->ncmd && pl->T == ~0u; j++)
        if (r->cmd[j].kind == KH1_CMD_DRAW && r->cmd[j].samples == pl->x + 1 && r->cmd[j].pass < r->npass) pl->T = r->pass[r->cmd[j].pass].tgt;
    if (pl->T >= KH1_CMD_TARGETS || pl->T == pl->x) SHR_NO(5);
    pl->pa = pl->ptail = ~0u;
    for (i = pl->cap[0] + 1; i < r->npass && pl->pa == ~0u; i++) if (r->pass[i].tgt == pl->T) pl->pa = i;
    for (i = pl->cap[pl->n - 1] + 1; i < r->npass && pl->ptail == ~0u; i++) if (r->pass[i].tgt == pl->T) pl->ptail = i;
    if (pl->pa == ~0u || pl->ptail == ~0u || pl->pa > pl->cap[1]) SHR_NO(6);
    pa = &r->pass[pl->pa];
    pl->cut = 0;
    pl->zw = 0;
    for (i = pl->pa; i <= pl->ptail; i++) { /* the joined passes: one scene's worth (size, kind, depth) */
        const KH1CmdPass *p = &r->pass[i];
        if (p->tgt != pl->T) continue;
        if (p->w != pa->w || p->h != pa->h || p->rt != pa->rt || p->psm != pa->psm || p->depth != pa->depth || p->fbp != pa->fbp ||
            p->fbw != pa->fbw)
            SHR_NO(7);
        pl->zw |= p->zwrite;
        if (i != pl->pa) pl->cut++;
    }
    pl->a = pa->cmd0;
    pl->t0 = r->pass[pl->ptail].cmd0;
    pl->tend = pl->t0 + r->pass[pl->ptail].ncmd;
    if (pl->tend > r->ncmd) SHR_NO(4);
    for (k = 0; k + 1 < pl->n; k++) { /* where the slot is written next after each capture */
        pl->fx[k] = r->ncmd;
        for (j = pl->cend[k] + 1; j < r->ncmd; j++) {
            const KH1Cmd *c = &r->cmd[j];
            if (c->kind == KH1_CMD_DRAW ? c->pass < r->npass && r->pass[c->pass].tgt == pl->x : c->x.dst == pl->x + 1) {
                pl->fx[k] = j;
                break;
            }
        }
    }
    /* the stretch [a, t0): the 3D target's draws are held back past everything after them in it */
    memset(wtex, 0, sizeof wtex);
    memset(wpal, 0, sizeof wpal);
    for (j = pl->t0; j-- > pl->a;) {
        const KH1Cmd *c = &r->cmd[j];
        if (shr_is_T(r, c, pl->T)) {
            u32 s = c->samples;
            if (s == pl->x + 1) { /* a shadow's sprite: it samples the copy of the capture before it */
                for (k = pl->n - 1; k > 0 && pl->cend[k - 1] > j; k--)
                    ;
                if (!k || j >= pl->fx[k - 1]) SHR_NO(8); /* (before capture 0, or the slot written since its capture) */
                s = 0;
            }
            if (s && (wt >> (s - 1) & 1)) SHR_NO(9);
            if (c->tslot >= 0 && c->tslot < 256 && (wtex[c->tslot >> 5] >> (c->tslot & 31) & 1)) SHR_NO(10);
            if (c->pslot >= 0 && c->pslot < 256 && (wpal[c->pslot >> 5] >> (c->pslot & 31) & 1)) SHR_NO(11);
            ns++;
            continue;
        }
        if (c->kind == KH1_CMD_DRAW) {
            const KH1CmdPass *p = c->pass < r->npass ? &r->pass[c->pass] : 0;
            if (!p || c->samples == pl->T + 1 || p->tgt == pl->T || (p->depth != KH1_DS_NONE && p->depth == pa->depth)) SHR_NO(12);
            if (p->tgt < KH1_CMD_TARGETS) wt |= 1u << p->tgt;
        } else {
            if (c->x.src == pl->T + 1 || c->x.dst == pl->T + 1) SHR_NO(13);
            if (c->x.dst && c->x.dst <= KH1_CMD_TARGETS) wt |= 1u << (c->x.dst - 1u);
            if (c->kind == KH1_CMD_TEXTURE && c->x.slot >= 0 && c->x.slot < 256) wtex[c->x.slot >> 5] |= 1u << (c->x.slot & 31);
            if (c->kind == KH1_CMD_CLUT && (c->x.src || c->x.fill) && c->x.slot >= 0 && c->x.slot < 256) /* (a load that finds
                                                                                                          * its slot filled writes nothing) */
                wpal[c->x.slot >> 5] |= 1u << (c->x.slot & 31);
        }
    }
    if (!ns || !pl->cut) SHR_NO(14);
    /* the copies' targets (past the recorder's), vertices (past the frame's in the ring) and pipeline */
    if (r->ntgt > SHR_TGT(pl->n - 2)) SHR_NO(15);
    pl->v0 = (u32)((r->vring.head + 31) / 32);
    if ((u64)(pl->v0 + 6u * (pl->n - 1)) * 32 > KH1_RING_VERTEX_BYTES) SHR_NO(16);
    {
        const KH1CmdPass *p = &r->pass[pl->cap[0]];
        if (!p->w || !p->h || p->w > 1024 || p->h > 1024 || !shr_pipe(p, &pl->pipe)) SHR_NO(17);
        for (k = 1; k < pl->n; k++)
            if (r->pass[pl->cap[k]].w != p->w || r->pass[pl->cap[k]].h != p->h) SHR_NO(17);
    }
    return 1;
}

/* the copy of the slot after capture k, into chain k's own target: its own scene of one draw */
static void shr_copy(KH1GxmRec *g, const KH1CmdRec *r, Bound *b, const ShrPlan *pl, u32 k) {
    static const s8 cx[6] = { 0, 1, 0, 1, 1, 0 }, cy[6] = { 0, 0, 1, 0, 1, 1 };
    const KH1CmdPass *p = &r->pass[pl->cap[k]];
    KH1GxmCall *c;
    KH1VertKey vk;
    u32 j, uoff = p->uoff;
    end_scene(g, r, b);
    for (j = p->cmd0; j < p->cmd0 + p->ncmd; j++) /* (a uniform slot for SET_UNIFORMS: the copy's shader reads none) */
        if (r->cmd[j].kind == KH1_CMD_DRAW) { uoff = r->cmd[j].uoff; break; }
    for (j = 0; j < 6; j++) { /* past the target's edges all round; s and t over the whole target (wtex 2) */
        KH1GpuVert *v = &kh1_gxm_shring_v[k][j];
        f32 mg = 8.0f;
        memset(v, 0, sizeof *v);
        v->x = cx[j] ? (f32)p->w + mg : -mg;
        v->y = cy[j] ? (f32)p->h + mg : -mg;
        v->s = v->x / (f32)p->w;
        v->t = v->y / (f32)p->h;
        v->q = 1.0f;
        v->rgba[0] = v->rgba[1] = v->rgba[2] = v->rgba[3] = 0x80;
    }
    if ((c = emit(g, KH1_GXM_BEGIN_SCENE, pl->cend[k])) != 0) {
        c->tgt = (u8)SHR_TGT(k);
        c->rt = p->rt;
        c->psm = p->psm;
        c->depth = KH1_DS_NONE;
        c->fbp = p->fbp;
        c->fbw = p->fbw;
        c->w = (u16)p->w;
        c->h = (u16)p->h;
        c->load = KH1_LOAD_DONT_CARE;
        c->dload = KH1_LOAD_DONT_CARE;
        c->cleared = 1;
        c->uoff = p->uoff;
        c->alias = 1; /* (the slot's kind, but not the slot a lookup by kind finds) */
    }
    g->frame.scenes++;
    if ((c = emit(g, KH1_GXM_SET_TEXTURE, ~0u)) != 0) {
        c->src = (u8)(pl->x + 1);
        c->wtex = 2;
    }
    g->frame.textures++;
    if ((c = emit(g, KH1_GXM_SET_REGION, ~0u)) != 0) {
        c->sx1 = (s16)p->w;
        c->sy1 = (s16)p->h;
    }
    g->frame.regions++;
    if ((c = emit(g, KH1_GXM_SET_UNIFORMS, ~0u)) != 0) c->uoff = uoff;
    g->frame.uniforms++;
    kh1_vertkey_of(&pl->pipe, &vk);
    if ((c = emit(g, KH1_GXM_SET_PROGRAMS, ~0u)) != 0) {
        c->pipe = pipe_index(g, &pl->pipe);
        c->frag = frag_index(g, &pl->pipe.shader);
        c->vert = kh1_vertkey_index(&vk);
    }
    g->frame.programs++;
    if ((c = emit(g, KH1_GXM_DRAW, ~0u)) != 0) {
        c->cls = KH1_PA_TRIANGLES;
        c->v0 = pl->v0 + 6u * k;
        c->nv = 6;
        c->keep = 2; /* (its vertices are kh1_gxm_shring_v[slot]) */
        c->slot = (s16)k;
    }
    g->frame.draws++;
    if ((c = emit(g, KH1_GXM_END_SCENE, pl->cend[k] + 1)) != 0) {
        c->tgt = (u8)SHR_TGT(k);
        c->rt = p->rt;
        c->depth = KH1_DS_NONE;
        c->store = KH1_STORE_STORE;
        c->dstore = KH1_STORE_DISCARD;
    }
    g->frame.stores++;
    memset(b, 0, sizeof *b); /* (nothing open, nothing set) */
}

/* the next draw after command i is in pass p (the recorder did not end the pass at i) */
static int same_pass_next(const KH1CmdRec *r, u32 i, u32 p) {
    for (i++; i < r->ncmd; i++)
        if (r->cmd[i].kind == KH1_CMD_DRAW) return shr_map(r, r->cmd[i].pass) == p;
    return 0;
}

static u32 held[KH1_CMD_MAX]; /* (shring: the 3D target's held-back draws and what each samples) */
static u8 held_src[KH1_CMD_MAX];
void kh1_gxm_frame(KH1GxmRec *g, const KH1CmdRec *r) {
    Bound b;
    u32 i, kuse = 0, kbuild = 0, kat = 0, nheld = 0, ncopy = 0;
    int shr;
    ShrPlan pl;
    KeepScan ks;
    KH1GxmCall *c;
    ks.n = ks.pass = 0;
    g->n = g->npipe = g->nfrag = 0;
    memset(&g->frame, 0, sizeof g->frame);
    memset(&b, 0, sizeof b);
    if (g->keep.on && kh1_gxm_bgkeep) keep_plan(g, r, &ks, &kuse, &kbuild);
    else if (g->keep.valid || g->keep.building) g->keep.valid = g->keep.building = 0, g->keep.pn = 0;
    shr_live = shr_src = 0;
    shr = 0;
    if (kh1_gxm_shring && kh1_gxm_shring_on && !kh1_cmd_shcopy) {
        if (kuse || kbuild) kh1_gxm_shring_whyn[18]++; /* (a kept background this frame: its own walk of the 3D pass) */
        else shr = shr_plan(r, &pl);
    }
    if (shr && kh1_gxm_shring != 2) {
        shr_live = 1;
        shr_pa = pl.pa;
        shr_ptail = pl.ptail;
        shr_T = pl.T;
        shr_tend = pl.tend;
        shr_zw = pl.zw;
    }
    for (i = 0; i < r->ncmd; i++) {
        const KH1Cmd *k = &r->cmd[i];
        const KH1CmdXfer *x = &k->x;
        shr_cur = i;
        if (shr) {
            if (i == pl.t0) { /* the held-back draws of the 3D target, in their order, then the tail in the same scene */
                u32 q;
                for (q = 0; q < nheld; q++) {
                    shr_src = held_src[q];
                    draw(g, r, &b, held[q]);
                }
                shr_src = 0;
            } else if (i >= pl.a && i < pl.t0 && shr_is_T(r, k, pl.T)) {
                u32 kc = pl.n - 1;
                while (kc > 0 && pl.cend[kc - 1] > i) kc--;
                held_src[nheld] = k->samples == pl.x + 1 ? (u8)(SHR_TGT(kc - 1) + 1) : 0; /* (shr_plan: kc > 0 here) */
                if (kh1_gxm_shring == 2) { /* (the check form: the copies sampled where the draws are, no scene joined) */
                    shr_src = held_src[nheld];
                    draw(g, r, &b, i);
                    shr_src = 0;
                    continue;
                }
                held[nheld++] = i;
                continue;
            }
        }
        switch (k->kind) {
        case KH1_CMD_DRAW:
            if (kat < kuse && ks.ci[kat] == i) { /* a kept draw: the first is the copy, the rest are in it */
                if (!kat) keep_copy(g, r, &b, &ks);
                kat++;
                break;
            }
            draw(g, r, &b, i);
            break;
        case KH1_CMD_TEXTURE:
            if ((c = emit(g, KH1_GXM_TEX_UPLOAD, i)) != 0) {
                c->slot = x->slot;
                c->tex0_lo = x->tex0_lo;
                c->tex0_hi = x->tex0_hi;
            }
            g->frame.tex_uploads++;
            break;
        case KH1_CMD_CLUT:
            if (x->src) {
                /* 0.0.23 (cmdbuf.h kh1_cmd_rbjoin): a readback from another target leaves the scene open; the next
                 * textured draw binds its texture and palette again */
                if (kh1_cmd_rbjoin && b.open && r->pass[b.open - 1].tgt != x->src - 1u) b.tex = 0;
                else end_scene(g, r, &b);
                if ((c = emit(g, KH1_GXM_PAL_READBACK, i)) != 0) {
                    c->src = x->src;
                    c->slot = x->slot;
                    c->tex0_lo = x->tex0_lo;
                    c->tex0_hi = x->tex0_hi;
                }
                g->frame.pal_readbacks++;
            } else if (x->fill) {
                if ((c = emit(g, KH1_GXM_PAL_FILL, i)) != 0) {
                    c->slot = x->slot;
                    c->tex0_lo = x->tex0_lo;
                    c->tex0_hi = x->tex0_hi;
                }
                g->frame.pal_fills++;
            }
            break;
        case KH1_CMD_UPLOAD:
        case KH1_CMD_COPY:
            if (!x->src && !x->dst) break; /* GS memory only: the CPU's */
            if (k->kind == KH1_CMD_COPY || x->src || !b.open || !same_pass_next(r, i, (u32)b.open - 1))
                end_scene(g, r, &b); /* cmdbuf.h 2026-10-31: an upload into another target leaves the scene open */
            c = emit(g, k->kind == KH1_CMD_UPLOAD ? KH1_GXM_TARGET_UPLOAD : KH1_GXM_BLIT, i);
            if (c) {
                c->tgt = x->dst;
                c->src = k->kind == KH1_CMD_COPY ? x->src : 0;
                c->dx = x->dx;
                c->dy = x->dy;
                c->w = x->w;
                c->h = x->h;
            }
            if (k->kind == KH1_CMD_UPLOAD) g->frame.target_uploads++;
            else g->frame.blits++;
            break;
        }
        if (shr && ncopy + 1 < pl.n && i == pl.cend[ncopy]) shr_copy(g, r, &b, &pl, ncopy++); /* (the capture's scene ends) */
    }
    shr_cur = r->ncmd;
    end_scene(g, r, &b);
    shr_live = 0;
    if (shr) {
        kh1_gxm_shring_frames++;
        kh1_gxm_shring_copies += ncopy;
        kh1_gxm_shring_cut += pl.cut;
    }
    if (kbuild) { /* (kept as the frame's last scene; the next frame's plan asks the backend's `made`) */
        KH1GxmKeep *kp = &g->keep;
        u32 n0 = g->n;
        keep_scene(g, r, &ks, kbuild);
        if (g->frame.lost) g->n = n0; /* no room for it whole: not this frame */
        else {
            kp->n = kbuild;
            kp->h1 = ks.h1[kbuild - 1];
            kp->h2 = ks.h2[kbuild - 1];
            kp->w = r->pass[ks.pass].w;
            kp->h = r->pass[ks.pass].h;
            kp->made = 0;
            kp->building = 1;
        }
    }
    g->frame.frames = 1;
    g->total.frames++;
    g->total.calls += g->frame.calls;
    g->total.scenes += g->frame.scenes;
    g->total.draws += g->frame.draws;
    g->total.programs += g->frame.programs;
    g->total.textures += g->frame.textures;
    g->total.regions += g->frame.regions;
    g->total.uniforms += g->frame.uniforms;
    g->total.tex_uploads += g->frame.tex_uploads;
    g->total.pal_fills += g->frame.pal_fills;
    g->total.pal_readbacks += g->frame.pal_readbacks;
    g->total.target_uploads += g->frame.target_uploads;
    g->total.blits += g->frame.blits;
    g->total.loads += g->frame.loads;
    g->total.stores += g->frame.stores;
    g->total.lost += g->frame.lost;
}

const char *kh1_gxm_call_str(const KH1GxmCall *c) {
    static const char *op[] = { "begin_scene", "end_scene", "tex_upload", "pal_fill", "pal_readback", "target_upload",
                                "blit", "set_programs", "set_texture", "set_region", "set_uniforms", "draw" };
    static const char *rt[] = { "display", "Z area as colour", "movie frame", "3D target", "slot capture",
                                "off-screen buffer", "CLUT pass", "other" };
    static const char *ds[] = { "", " depth main", " depth shadow", " depth head" };
    static const char *st[] = { "DISCARD", "STORE", "OPEN" };
    static const char *cls[] = { "none", "points", "lines", "tri" };
    static char b[224];
    char *p = b;
    p += sprintf(p, "%s", c->op < KH1_GXM_OPS ? op[c->op] : "?");
    switch (c->op) {
    case KH1_GXM_BEGIN_SCENE:
        sprintf(p, " %s (%04x)%s %u x %u load %s%s", c->rt < KH1_RT_COUNT ? rt[c->rt] : "?", (u32)c->fbp * 32,
                c->depth < KH1_DS_COUNT ? ds[c->depth] : "", c->w, c->h, c->load ? "LOAD" : "DONT_CARE", c->cleared ? " (cleared)" : "");
        if (c->depth != KH1_DS_NONE) sprintf(b + strlen(b), " depth %s", c->dload ? "LOAD" : "DONT_CARE");
        if (c->keep) sprintf(b + strlen(b), " [the kept background, target %u]", c->tgt);
        break;
    case KH1_GXM_END_SCENE:
        sprintf(p, " %s store %s", c->rt < KH1_RT_COUNT ? rt[c->rt] : "?", c->store < 3 ? st[c->store] : "?");
        if (c->depth != KH1_DS_NONE) sprintf(b + strlen(b), " depth %s", c->dstore < 3 ? st[c->dstore] : "?");
        break;
    case KH1_GXM_TEX_UPLOAD: case KH1_GXM_PAL_FILL:
        sprintf(p, " slot %d (%04x)", c->slot, c->op == KH1_GXM_PAL_FILL ? c->tex0_hi >> 5 & 0x3FFF : c->tex0_lo & 0x3FFF);
        break;
    case KH1_GXM_PAL_READBACK:
        sprintf(p, " slot %d from target %u", c->slot, c->src - 1u);
        break;
    case KH1_GXM_TARGET_UPLOAD: case KH1_GXM_BLIT:
        sprintf(p, " %u x %u at (%u, %u) into %s%u", c->w, c->h, c->dx, c->dy, c->tgt ? "target " : "GS memory", c->tgt ? c->tgt - 1u : 0u);
        if (c->op == KH1_GXM_BLIT && c->src) sprintf(b + strlen(b), " from target %u", c->src - 1u);
        break;
    case KH1_GXM_SET_PROGRAMS:
        sprintf(p, " pipe %u frag %u vert %u%s", c->pipe, c->frag, c->vert, c->exact ? " (exact form)" : "");
        break;
    case KH1_GXM_SET_TEXTURE:
        if (c->src) sprintf(p, " target %u%s", c->src - 1u, c->wtex != 2 ? "" : c->src - 1u == KH1_GXM_KEEP_TGT ? " (the kept background, whole)" : " (whole)");
        else sprintf(p, " entry %d (%04x)", c->slot, c->tex0_lo & 0x3FFF);
        if (c->pslot >= 0) sprintf(b + strlen(b), " palette %d", c->pslot);
        break;
    case KH1_GXM_SET_REGION:
        sprintf(p, " (%d, %d) .. (%d, %d)", c->sx0, c->sy0, c->sx1, c->sy1);
        break;
    case KH1_GXM_SET_UNIFORMS:
        sprintf(p, " at %u", c->uoff);
        break;
    case KH1_GXM_DRAW:
        sprintf(p, " %s %u from %u%s", cls[c->cls & 3], c->nv, c->v0, c->stencil == 3 ? " (stencil clear)" : c->stencil == 2 ? " (stencil set-up)" :
                c->stencil ? " (stencil test)" : "");
        if (c->nmat) sprintf(b + strlen(b), " native %u matrices at %u cull %u", c->nmat, c->moff, c->cull);
        if (c->keep) sprintf(b + strlen(b), c->keep == 2 ? " (shadow chain %d's slot copy)" : " (the kept background's copy)", c->slot);
        break;
    }
    return b;
}
