/* The GS register file the port keeps (docs/renderer-spec.md 5.1), the second step of the Vita's
 * GIF parser after host/null/dmawalk.c's packet reader: every A+D, PACKED and REGLIST write and
 * each GIF tag's PRE update the registers 5.1 keeps (per context where the GS has two), and each
 * vertex kick is counted against the draw state in force (the PRIM attributes, the context PRIM's
 * CTXT bit chooses, FOGCOL and TEXA).  The state lives across sends, as on the GS: the text windows
 * send a header and then their sprites, opdma's set-up packet heads the frame's lists.
 *
 * Only the GIF channel's packets and VIF1 DIRECT (PATH2) reach it: VU1's XGKICK output (renderer
 * A / B meshes, PATH1) is not modelled (a VU1 program start only marks context 2's FRAME / ZBUF as
 * drawn, kh1_gs_path1), nor the order the GIF arbitrates its three paths in, so on
 * the host a send's state is what the sends before it left, in send order.  Fed only while
 * KH1_HOST_TRACE >= 2 walks the chains; KH1_HOST_TRACE=5 prints each send's draws.
 * Session 83: a point-sampled textured SPRITE gsmem.c can draw (kh1_gsmem_sprite: the texture
 * animations' CLUT passes, renderer-spec 4.13) is drawn into the model's pixels instead of only
 * marking its FRAME as a render target. */
#include "common.h"
#include "gsregs.h"
#include "gsmem.h"
#include "platform/canvas.h"
#include "platform/fullscreen.h"
#include "platform/natdraw.h"

void *memset(void *, int, __SIZE_TYPE__);
int memcmp(const void *, const void *, __SIZE_TYPE__);
void *memcpy(void *, const void *, __SIZE_TYPE__);

#define DRAWS 256

static KH1GsState gs = { { 0, 0 }, { 1, 0 } };
static u32 gs_q = 0x3F800000; /* the PACKED Q (ST's third word), 1.0 at each GIF tag */
static KH1GsDraw draws[DRAWS];
static u32 ndraws, cur = ~0u; /* cur: the draw state of the last kick, ~0 once the state changes */
/* session 147: a state register written with the value it held (the Dive's VU1 kicks: a GIF tag's PRE PRIM per
 * strip of ~4 vertices) keeps cur; the next kick only redoes what the lookup did beyond the key, the render
 * target check (relook).  A view change since cur was found (view_moved) still makes it look again, as any write
 * did before */
static int relook, view_moved;
/* 2026-12-08 (natra-nmap2, gsregs_nmap.h): the draw records' clear count, and a count of the changes to the registers of
 * gs_find's key other than PRIM and context 2's TEX0 / CLAMP (a map material's kept record holds while both are the same) */
static u32 nm_epoch = 1, nm_base = 1;
/* session 141 (the Vita's speed): the draw states by a hash of their key (the fields before kicks), where
 * every kick after a state write searched the list with memcmp; open addressing, index + 1 (0 empty) */
#define DRAW_SLOTS 512
#define DRAW_KEY ((unsigned long)&((KH1GsDraw *)0)->kicks) /* prim, ctx, fogcol, texa */
static u32 draw_hash[DRAWS];
static u16 draw_slot[DRAW_SLOTS];
static u16 draw_sl[DRAWS]; /* issue 223: each record's slot, so clearing empties those alone (w_send clears every record) */
static KH1GsVert vq[3]; /* the queued vertices (session 83: sprites; session 122: every field, the hook) */
/* session 135: a strip's first four vertices since its PRIM, for the present's quads (gs_quad) */
static KH1GsVert sv[4];
static u32 nsv;
void (*kh1_gs_prim_hook)(u32 prim, const KH1GsVert *v, u32 n, u32 state);
static s32 gs_xshift; /* added to each XYZ's X (session 92: the HUD's anchors, kh1_gs_xshift) */
static s32 gs_sx0, gs_sw; /* session 93: a full-screen packet's stretch (kh1_gs_xstretch), gs_sw 0 = none */
static u32 gs_swhat;
static s32 gs_sxoff, gs_suoff; /* #546: its X's (0 or less) and its u's (0 or more) own offset, not stretched */
static s32 gs_vx0, gs_vw = 8192; /* session 93: the view the scissor rule reads (kh1_gs_view) */

/* the state before any write: 0, except PRMODECONT 1 (PRIM's attributes rule), what every
 * environment the game sends writes (renderer-spec 5.1) */
void kh1_gs_reset(void) {
    memset(&gs, 0, sizeof gs);
    nm_base++;
    kh1_gs_gen++;
    kh1_gs_gen_reg = 0x101;
    gs.prmodecont.lo = 1;
    gs_q = 0x3F800000;
    gs_xshift = 0;
    gs_sw = 0;
    gs_vx0 = 0;
    gs_vw = 8192;
    kh1_gs_clear_draws();
    kh1_gsmem_reset();
}

void kh1_gs_xshift(s32 sixteenths) { gs_xshift = sixteenths; }

void kh1_gs_xstretch(s32 x0, s32 w, u32 what, s32 off) {
    s32 u0 = kh1_gs_ustretch_of();
    gs_sx0 = x0;
    gs_sw = what ? w : 0;
    gs_swhat = what;
    gs_sxoff = off < 0 ? off : 0;
    gs_suoff = off > 0 ? off : 0;
    if (kh1_gs_ustretch_of() != u0) { /* (the recorder's state op carries it: pipes.c prim_state) */
        kh1_gs_gen++;
        kh1_gs_gen_reg = 0x100;
    }
}

s32 kh1_gs_ustretch_of(void) { return gs_sw && gs_swhat & KH1_FS_U ? gs_sw : 0; }

void kh1_gs_view(s32 x0, s32 w) {
    if (x0 != gs_vx0 || w != gs_vw) view_moved = 1;
    gs_vx0 = x0;
    gs_vw = w;
}

/* XYZ's X (bits 0-15, 12.4) stretched by a full-screen packet's stretch (session 93) and moved by the
 * shift in force, Y left */
static u32 gs_xs(u32 xy) {
    u32 x = xy;
    if (gs_sw && gs_swhat & (KH1_FS_X | KH1_FS_XS))
        x = (u32)kh1_canvas_stretch_x_off((s32)(xy & 0xFFFF), gs_swhat & KH1_FS_X ? gs_sx0 : 0, gs_sw, gs_sxoff);
    return (xy & 0xFFFF0000u) | ((x + (u32)gs_xshift) & 0xFFFF);
}

/* a UV word's u (bits 0-13, 10.4) stretched with its X by a full-screen copy's stretch (session 93) */
static u32 gs_us(u32 uv) {
    if (gs_sw && gs_swhat & KH1_FS_U)
        uv = (uv & ~0x3FFFu) | ((u32)kh1_canvas_stretch_u_off((s32)(uv & 0x3FFF), gs_sw, gs_suoff) & 0x3FFF);
    return uv;
}

#ifdef KH1_HOST
/* 2026-12-09 (natrec; host/null/main.c KH1_HOST_GSQDRAWS, opt-in): every send's draw records (their keys, kicks,
 * primitives, extents, targets) hashed as they are cleared, which the GS digest does not hold */
int kh1_gs_dhash_on;
u32 kh1_gs_dhash = 2166136261u, kh1_gs_dhash_n;
static void dhash_take(void) {
    const unsigned char *b = (const unsigned char *)draws;
    u32 n = (ndraws < DRAWS ? ndraws : DRAWS) * (u32)sizeof draws[0], h = kh1_gs_dhash;
    while (n--) h = (h ^ *b++) * 16777619u;
    kh1_gs_dhash = (h ^ ndraws) * 16777619u;
    kh1_gs_dhash_n += ndraws;
}
#endif
void kh1_gs_clear_draws(void) {
    u32 i;
#ifdef KH1_HOST
    if (kh1_gs_dhash_on) dhash_take();
#endif
    for (i = 0; i < ndraws; i++) draw_slot[draw_sl[i]] = 0;
    ndraws = 0;
    cur = ~0u;
    nm_epoch++;
}

static u32 draw_key_hash(const KH1GsDraw *d) {
    const u32 *w = (const u32 *)d;
    u32 h = 2166136261u, i;
    for (i = 0; i < DRAW_KEY / 4; i++) h = (h ^ w[i]) * 16777619u;
    return h;
}

const KH1GsState *kh1_gs_state(void) { return &gs; }

int kh1_gs_draws(KH1GsDraw *out, int max) {
    int i;
    for (i = 0; i < (int)ndraws && i < max; i++) out[i] = draws[i];
    return ndraws;
}

/* POINT 1, LINE / LINESTRIP 2, TRIANGLE / TRISTRIP / TRIFAN 3, SPRITE 2, 7 reserved */
u32 kh1_gs_prim_verts(u32 type) {
    static const u8 n[8] = { 1, 2, 2, 3, 3, 3, 2, 0 };
    return n[type & 7];
}

/* the attributes in force: PRIM's, or PRMODE's when PRMODECONT is 0 (never seen, 5.1) */
static u32 gs_prim(void) {
    u32 p = gs.prim.lo & 0x7FF;
    if (!(gs.prmodecont.lo & 1)) p = (p & 7) | (gs.prmode.lo & 0x7F8);
    return p;
}

/* issue 223 (pppsprite=2, the sprite loop's check mode, kh1_gs_sprite_check): the calls out of this file a vertex
 * kick and a TEX0 make (GS memory's, the recorder's hook) go through these.  ck 1: made and logged with their
 * arguments and answers (the bulk decoder's run); ck 2: compared with the log in turn and answered from it, not made
 * (the register-by-register run, from the same state).  0: made, nothing else */
static int ck;
#define CK_MAX 32
static struct {
    u32 kind, a[9];
    s32 r;
    KH1GsVert v[3];
} ck_log[CK_MAX];
static u32 ck_n, ck_i, ck_diff;
static int ck_shadow(u32 kind, const u32 *a, u32 na, const KH1GsVert *v, u32 nv, s32 *r) {
    if (ck != 2) return 0;
    if (ck_i >= ck_n || ck_log[ck_i].kind != kind || memcmp(ck_log[ck_i].a, a, na * 4) ||
        (nv && memcmp(ck_log[ck_i].v, v, nv * sizeof *v)))
        ck_diff = 1;
    *r = ck_i < ck_n ? ck_log[ck_i].r : 0;
    ck_i++;
    return 1;
}
static void ck_put(u32 kind, const u32 *a, u32 na, const KH1GsVert *v, u32 nv, s32 r) {
    u32 i;
    if (ck != 1) return;
    if (ck_n == CK_MAX) {
        ck_diff = 1; /* (more calls than one loop makes: not checked, so counted) */
        return;
    }
    ck_log[ck_n].kind = kind;
    for (i = 0; i < na; i++) ck_log[ck_n].a[i] = a[i];
    for (i = 0; i < nv; i++) ck_log[ck_n].v[i] = v[i];
    ck_log[ck_n++].r = r;
}
extern u32 (*kh1_vu1_clock)(void);
extern u32 kh1_gs_kick_prof;
u32 kh1_gs_tex0_us, kh1_gs_sprm_us; /* (grecprof: TEX0's GS memory side; the sprite models) */
static void g_tex0(u32 lo, u32 hi) {
    u32 a[2];
    s32 r;
    a[0] = lo;
    a[1] = hi;
    if (ck && ck_shadow(1, a, 2, 0, 0, &r)) return;
    if (kh1_gs_kick_prof) { /* (2026-11-26, grecprof: TEX0's GS memory side, the CLUT loads) */
        u32 t = kh1_vu1_clock();
        kh1_gsmem_tex0(lo, hi);
        kh1_gs_tex0_us += (kh1_vu1_clock() - t) * kh1_gs_kick_prof;
    } else
        kh1_gsmem_tex0(lo, hi);
    if (ck) ck_put(1, a, 2, 0, 0, 0);
}
static u32 g_target(u32 lo, u32 hi) {
    u32 a[2], t;
    s32 r;
    a[0] = lo;
    a[1] = hi;
    if (ck && ck_shadow(2, a, 2, 0, 0, &r)) return (u32)r;
    t = kh1_gsmem_tex_target(lo, hi);
    if (ck) ck_put(2, a, 2, 0, 0, (s32)t);
    return t;
}
/* 2026-11-25 (docs/gs-worker-ops.md, dmawalk.c's sender parts): while kh1_gs_kick_prof is not 0 (dmawalk.c sets it to its
 * sample's weight around a sampled w_block), the primitive hook's time (the recorder's op: pipes.c, its state op and
 * texture lookups among it) and GS memory's draw marks (kh1_gsmem_draw) are added up, x the weight */
extern u32 (*kh1_vu1_clock)(void);
u32 kh1_gs_kick_prof, kh1_gs_hook_us, kh1_gs_draw_us;
static void g_draw(const KH1GsContext *c) {
    u32 a[7], t = 0;
    s32 r;
    a[0] = c->frame.lo; a[1] = c->frame.hi; a[2] = c->zbuf.lo; a[3] = c->zbuf.hi;
    a[4] = c->scissor.lo; a[5] = c->scissor.hi; a[6] = c->test.lo;
    if (ck && ck_shadow(3, a, 7, 0, 0, &r)) return;
    if (kh1_gs_kick_prof) t = kh1_vu1_clock();
    kh1_gsmem_draw(a[0], a[1], a[2], a[3], a[4], a[5], a[6]);
    if (kh1_gs_kick_prof) kh1_gs_draw_us += (kh1_vu1_clock() - t) * kh1_gs_kick_prof;
    if (ck) ck_put(3, a, 7, 0, 0, 0);
}
u32 kh1_gs_spr_calls; /* (2026-12-01, dmawalk.c grecrep: the sprite models' calls) */
static int g_spr(KH1GsSprite *s, int flat) {
    u32 a[9];
    s32 r;
    kh1_gs_spr_calls++;
    if (ck) {
        a[0] = s->prim; a[1] = s->xy[0]; a[2] = s->xy[1]; a[3] = s->uv[0]; a[4] = s->uv[1];
        a[5] = s->rgba; a[6] = s->z; a[7] = s->tex0_lo; a[8] = s->tex0_hi;
        if (ck_shadow(4 + (u32)flat, a, 9, 0, 0, &r)) return r;
    }
    if (kh1_gs_kick_prof) {
        u32 t = kh1_vu1_clock();
        r = flat ? kh1_gsmem_flat_sprite(s) : kh1_gsmem_sprite(s);
        kh1_gs_sprm_us += (kh1_vu1_clock() - t) * kh1_gs_kick_prof;
    } else
        r = flat ? kh1_gsmem_flat_sprite(s) : kh1_gsmem_sprite(s);
    if (ck) ck_put(4 + (u32)flat, a, 9, 0, 0, r);
    return r;
}
static void g_hook(u32 p, const KH1GsVert *v, u32 n, u32 state) {
    u32 a[3];
    s32 r;
    if (!kh1_gs_prim_hook) return;
    a[0] = p;
    a[1] = n;
    a[2] = state;
    if (ck && ck_shadow(6, a, 3, v, n, &r)) return;
    if (kh1_gs_kick_prof) {
        u32 t = kh1_vu1_clock();
        kh1_gs_prim_hook(p, v, n, state);
        kh1_gs_hook_us += (kh1_vu1_clock() - t) * kh1_gs_kick_prof;
    } else
        kh1_gs_prim_hook(p, v, n, state);
    if (ck) ck_put(6, a, 3, v, n, 0);
}

/* a SPRITE drawn into the model's pixels when gsmem.c can (kh1_gsmem_sprite), else 0; flat: session
 * 95's fill of an untextured one for the present instead (kh1_gsmem_flat_sprite, after the draw is marked) */
/* issue 229 (docs/ppp-native.md "The sprite path's hooks"; config pppsprfast=, host KH1_HOST_PPPSPRFAST; 1 the
 * default): a sprite whose PRIM alone makes both of gsmem.c's sprite models refuse it (kh1_gsmem_sprite needs TME and
 * FST, kh1_gsmem_flat_sprite FST when textured, neither takes FGE, which gs_sprite gives no fog for) is answered 0 with
 * the wrappers' own steps (kh1_gsmem_sprite_none), without the sprite's description built and read: the effects'
 * sprites (PRIM 0x56, TME without FST) went through it twice each.  0 the off switch; 2 the check mode: the
 * description is built and both models called, which must refuse it (kh1_gs_sprfast_bad otherwise) */
int kh1_gs_sprfast = 1;
u32 kh1_gs_sprfast_n, kh1_gs_sprfast_chk, kh1_gs_sprfast_bad;
void kh1_gsmem_sprite_none(void);
static int gs_sprite_full(u32 p, const KH1GsContext *c, int flat, int direct);
char *getenv(const char *);
int atoi(const char *);
static int gs_sprite(u32 p, const KH1GsContext *c, int flat) {
    static int env;
    if (!env) { /* the host's KH1_HOST_PPPSPRFAST (the Vita's config.txt pppsprfast=, read before any send) */
        const char *e = getenv("KH1_HOST_PPPSPRFAST");
        env = 1;
        if (e) kh1_gs_sprfast = atoi(e);
    }
    if (kh1_gs_sprfast && ((p & 7) != 6 || p >> 5 & 1 || (p & 0x110) == 0x10)) {
        if (kh1_gs_sprfast == 2 && ck != 2) {
            kh1_gs_sprfast_chk++;
            kh1_gs_sprfast_bad += gs_sprite_full(p, c, flat, 1) != 0;
        }
        kh1_gs_sprfast_n++;
        if (ck == 2) return 0; /* (pppsprite=2's second run: answered, not made, as g_spr does) */
        kh1_gsmem_sprite_none();
        return 0;
    }
    return gs_sprite_full(p, c, flat, 0);
}
/* direct: the model called without the pppsprite check's log (pppsprfast=2's look) */
static int gs_sprite_full(u32 p, const KH1GsContext *c, int flat, int direct) {
    KH1GsSprite s;
    s.prim = p;
    s.frame_lo = c->frame.lo; s.frame_hi = c->frame.hi; s.zbuf_hi = c->zbuf.hi; s.test_lo = c->test.lo;
    s.alpha_lo = c->alpha.lo; s.alpha_hi = c->alpha.hi; s.tex0_lo = c->tex0.lo; s.tex0_hi = c->tex0.hi;
    s.tex1_lo = c->tex1.lo; s.clamp_lo = c->clamp.lo;
    s.xyoffset_lo = c->xyoffset.lo; s.xyoffset_hi = c->xyoffset.hi;
    s.scissor_lo = c->scissor.lo; s.scissor_hi = c->scissor.hi;
    s.texa_lo = gs.texa.lo; s.texa_hi = gs.texa.hi;
    s.xy[0] = vq[0].xy; s.xy[1] = vq[1].xy;
    s.uv[0] = vq[0].uv; s.uv[1] = vq[1].uv;
    s.rgba = vq[1].rgba;
    s.tests = 0;
    s.zbuf_lo = c->zbuf.lo; s.z = vq[1].z; s.f = vq[1].f; s.fogcol = gs.fogcol.lo;
    /* session 99: the model's buffers are the PS2's 512 wide with canvas 0 at pixel 0, so a stretched
     * copy of a buffer laid out like the target (u from the view's left edge, the renderer's) is read
     * back by the margin here, and every copy in the model reads the same canvas (renderer-spec 5.4
     * "Session 99"); a capture of its own (KH1_FS_UOWN) starts at its texel 0; the registers and the
     * trace keep the renderer's u */
    s.uorg = gs_sw && (gs_swhat & (KH1_FS_U | KH1_FS_UOWN)) == KH1_FS_U ? gs_sx0 : 0;
    s.quad = 0;
    if (direct) return flat ? kh1_gsmem_flat_sprite(&s) : kh1_gsmem_sprite(&s);
    return g_spr(&s, flat);
}

/* Session 135: a TRISTRIP of four vertices that is an axis-aligned rectangle (v0 top left, v1 top right,
 * v2 bottom left, v3 bottom right, UV), as dktitle.x's menu text draws its lines (func_00f201c8: an
 * alpha fading to the right), filled for the present like a sprite with each pixel's colour
 * interpolated from the four (kh1_gsmem_flat_sprite's quad).  The GS's two Gouraud triangles give the
 * same colours for a gradient along one axis, the only kind the title draws.  0 when the strip is not
 * that shape. */
static int gs_quad(u32 p, const KH1GsContext *c) {
    KH1GsSprite t;
    u32 i;
    if ((sv[0].xy >> 16) != (sv[1].xy >> 16) || (sv[2].xy >> 16) != (sv[3].xy >> 16) ||
        (sv[0].xy & 0xFFFF) != (sv[2].xy & 0xFFFF) || (sv[1].xy & 0xFFFF) != (sv[3].xy & 0xFFFF) ||
        (sv[0].uv >> 16) != (sv[1].uv >> 16) || (sv[2].uv >> 16) != (sv[3].uv >> 16) ||
        (sv[0].uv & 0x3FFF) != (sv[2].uv & 0x3FFF) || (sv[1].uv & 0x3FFF) != (sv[3].uv & 0x3FFF))
        return 0;
    t.prim = (p & ~7u) | 6;
    t.frame_lo = c->frame.lo; t.frame_hi = c->frame.hi; t.zbuf_hi = c->zbuf.hi; t.test_lo = c->test.lo;
    t.alpha_lo = c->alpha.lo; t.alpha_hi = c->alpha.hi; t.tex0_lo = c->tex0.lo; t.tex0_hi = c->tex0.hi;
    t.tex1_lo = c->tex1.lo; t.clamp_lo = c->clamp.lo;
    t.xyoffset_lo = c->xyoffset.lo; t.xyoffset_hi = c->xyoffset.hi;
    t.scissor_lo = c->scissor.lo; t.scissor_hi = c->scissor.hi;
    t.texa_lo = gs.texa.lo; t.texa_hi = gs.texa.hi;
    t.xy[0] = sv[0].xy; t.xy[1] = sv[3].xy;
    t.uv[0] = sv[0].uv; t.uv[1] = sv[3].uv;
    t.rgba = sv[3].rgba;
    t.tests = 0;
    t.zbuf_lo = c->zbuf.lo; t.z = sv[3].z; t.f = sv[3].f; t.fogcol = gs.fogcol.lo;
    t.uorg = gs_sw && (gs_swhat & (KH1_FS_U | KH1_FS_UOWN)) == KH1_FS_U ? gs_sx0 : 0;
    t.quad = 1;
    for (i = 0; i < 4; i++) t.rgbav[i] = sv[i].rgba;
    return g_spr(&t, 1);
}

/* the draw record for the state in force (cur), found or made when a state write moved it */
static void gs_find(u32 p) {
    u32 i;
    KH1GsDraw d;
    if (cur == ~0u) {
        memset(&d, 0, sizeof d);
        d.prim = p;
        d.ctx = gs.ctx[p >> 9 & 1];
        /* only what the draw reads: the texture registers with TME, ALPHA with ABE, FOGCOL with
         * FGE (a renderer's pipeline key) */
        if (p >> 4 & 1) {
            d.texa = gs.texa;
        } else {
            memset(&d.ctx.tex0, 0, sizeof d.ctx.tex0);
            memset(&d.ctx.tex1, 0, sizeof d.ctx.tex1);
            memset(&d.ctx.clamp, 0, sizeof d.ctx.clamp);
        }
        if (!(p >> 6 & 1)) memset(&d.ctx.alpha, 0, sizeof d.ctx.alpha);
        if (p >> 5 & 1) d.fogcol = gs.fogcol;
        {
            u32 h = draw_key_hash(&d), sl = h & (DRAW_SLOTS - 1);
            for (i = ndraws; draw_slot[sl]; sl = (sl + 1) & (DRAW_SLOTS - 1)) {
                u32 j = draw_slot[sl] - 1u;
                if (draw_hash[j] == h && !memcmp(&draws[j], &d, DRAW_KEY)) { i = j; break; }
            }
            if (i == ndraws && ndraws < DRAWS) {
                draw_hash[ndraws] = h;
                draw_sl[ndraws] = (u16)sl;
                draw_slot[sl] = (u16)(ndraws + 1);
            }
        }
        /* session 93: the scissor rule (a full 4:3 SCISSOR or one of the 16 columns is the view's) */
        if (!kh1_canvas_scissor(d.ctx.scissor.lo, d.ctx.scissor.hi, gs_vx0, gs_vw, &d.vx0, &d.vx1) ||
            (gs_vx0 == 0 && gs_vw == 8192))
            d.vx0 = d.vx1 = 0;
        d.x0 = d.y0 = 0x7FFFFFFF;
        d.x1 = d.y1 = -0x7FFFFFFF;
        if (i == ndraws && ndraws < DRAWS) draws[ndraws++] = d;
        cur = i < ndraws ? i : DRAWS;
        view_moved = 0;
        relook = 1;
    }
    if (relook) {
        relook = 0;
        /* a texture in drawn pages (a render target) is not the uploads' (host/null/gsmem.c) */
        if (cur < DRAWS && p >> 4 & 1 && !draws[cur].target)
            draws[cur].target = g_target(draws[cur].ctx.tex0.lo, draws[cur].ctx.tex0.hi);
    }
}

/* issue 413 (docs/gs-clut-readback.md "The palette animations on the CPU"; config clutcpu=, host KH1_HOST_CLUTCPU; 1 the
 * default): the texture animations cross-fade palettes with sprites into FRAME 0x1F0 (texanim.c func_00102118,
 * renderer-spec 4.13; nothing else draws there), the pages the room's CLUTs were uploaded to.  gsmem.c draws those
 * sprites, so GS memory holds every palette and the recorder is not told of them.  Recorded as well (0, as before), a
 * pass gave all its target's pages to the GPU: the CLUTs beside the animated ones were read back from pixels never
 * written (zeros: the first such room after a start was black), each load with a wait for the GPU.  A sprite the model
 * refuses is not recorded either, and counted: one pass would take the pages again, so its palette stands still */
int kh1_gs_clutcpu = 1;
u32 kh1_gs_clutcpu_n[2]; /* the sprites kept from the recorder; those of them the model refused */
static int clut_sprite(u32 p) {
    static int env;
    if ((p & 7) != 6 || (gs.ctx[p >> 9 & 1].frame.lo & 0x3F3F01FF) != (0x1F0 | 1 << 16)) return 0; /* FBW 1, CT32 */
    if (!env) { /* (as KH1_HOST_PPPSPRFAST above) */
        const char *e = getenv("KH1_HOST_CLUTCPU");
        env = 1;
        if (e) kh1_gs_clutcpu = atoi(e);
    }
    return kh1_gs_clutcpu != 0;
}

static void gs_kick(int draw, u32 xy, u32 z, u32 f) {
    u32 p = gs_prim(), need = kh1_gs_prim_verts(p), i;
    int fourth = 0, clut;
    KH1GsDraw *k;
    gs_find(p);
    k = cur < DRAWS ? &draws[cur] : 0;
    if (k) k->kicks++;
    else gs.lost++;
    if (!need) return;
    if (k) { /* the extent (session 91, gsstate.py --extents): XYZ's 12.4 X / Y less XYOFFSET's */
        const KH1GsContext *c = &gs.ctx[p >> 9 & 1];
        s32 x = (s32)(xy & 0xFFFF) - (s32)(c->xyoffset.lo & 0xFFFF);
        s32 y = (s32)(xy >> 16) - (s32)(c->xyoffset.hi & 0xFFFF);
        if (x < k->x0) k->x0 = x;
        if (x > k->x1) k->x1 = x;
        if (y < k->y0) k->y0 = y;
        if (y > k->y1) k->y1 = y;
    }
    if (gs.nvert < need) {
        i = gs.nvert++;
    } else { /* a strip's next vertex: the queue moves up; session 122: a fan keeps its first vertex */
        for (i = (p & 7) == 5 ? 2 : 1; i < need; i++) vq[i - 1] = vq[i];
        i = need - 1;
    }
    vq[i].xy = xy;
    vq[i].z = z;
    vq[i].f = f;
    vq[i].uv = gs.uv.lo;
    vq[i].rgba = gs.rgbaq.lo;
    vq[i].q = gs.rgbaq.hi;
    vq[i].s = gs.st.lo;
    vq[i].t = gs.st.hi;
    if ((p & 7) == 4 && nsv < 4) { /* session 135: a strip's first four (gs_quad) */
        sv[nsv++] = vq[i];
        fourth = nsv == 4;
    }
    if (gs.nvert < need) return;
    clut = draw && clut_sprite(p); /* issue 413: GS memory's alone */
    if (clut) kh1_gs_clutcpu_n[0]++;
    else if (draw) g_hook(p, vq, need, cur);
    /* a full queue: XYZ2 / XYZF2 draw; the lists (POINT, LINE, TRIANGLE, SPRITE) start again,
     * the strips and the fan keep their last vertices */
    if (draw) {
        KH1GsContext *c = &gs.ctx[p >> 9 & 1];
        if (k) k->draws++;
        if ((p & 7) != 6 || !gs_sprite(p, c, 0)) {
            if (clut) kh1_gs_clutcpu_n[1]++;
            g_draw(c);
            if ((p & 7) == 6) gs_sprite(p, c, 1);
            /* session 135: the strip's second triangle completes a rectangle (the title's text) */
            if (fourth) gs_quad(p, c);
        }
    }
    i = p & 7;
    if (i == 0 || i == 1 || i == 3 || i == 6) gs.nvert = 0;
}

u32 kh1_gs_gen;
/* 0.0.230 (hudrun's diagnosis, pipes.c): the register whose write moved kh1_gs_gen last (0x100 the stretch, 0x101 a
 * reset) and its value before and after */
u32 kh1_gs_gen_reg, kh1_gs_gen_old[2], kh1_gs_gen_new[2];
static u32 wreg;

static void set(KH1GsReg *r, u32 lo, u32 hi) {
    if (r->lo == lo && r->hi == hi && cur != ~0u && !view_moved) {
        relook = 1;
        return;
    }
    if (r->lo != lo || r->hi != hi) {
        if (r != &gs.prim && r != &gs.ctx[1].tex0 && r != &gs.ctx[1].clamp) nm_base++;
        kh1_gs_gen++;
        kh1_gs_gen_reg = wreg;
        kh1_gs_gen_old[0] = r->lo;
        kh1_gs_gen_old[1] = r->hi;
        kh1_gs_gen_new[0] = lo;
        kh1_gs_gen_new[1] = hi;
    }
    r->lo = lo;
    r->hi = hi;
    cur = ~0u;
}

/* 2026-12-14 (docs/gs-worker-retire-plan.md, piece 1a's census; host KH1_HOST_REGPROV=1, off by default, needs
 * KH1_HOST_GSPROV=1 for the op): for each register, the queue op and the game's sender (w_block's) that wrote it last;
 * kh1_gs_regprov_note tallies them for every register a native payload's draw state reads, so the builders that
 * would have to set that state natively are named */
int kh1_gs_regprov;
int printf(const char *, ...);
extern u32 kh1_gsmem_prov_fn;
extern u32 kh1_dma_prov_who(void) __attribute__((weak));
static u32 rp_fn[0x64], rp_who[0x64];
#define RP_N 512
static struct { u32 reg, fn, who, n; } rp_t[RP_N];
void kh1_gs_regprov_note(u32 prim) {
    static const u8 r1[] = { 0x00, 0x18, 0x40, 0x47, 0x4C, 0x4E }, rt[] = { 0x06, 0x08, 0x14, 0x3B }, ra = 0x42;
    u8 regs[16];
    u32 n = 0, i, k, ctx = prim >> 9 & 1;
    for (i = 0; i < sizeof r1; i++) regs[n++] = (u8)(r1[i] + (r1[i] ? ctx : 0));
    if (prim >> 4 & 1)
        for (i = 0; i < sizeof rt; i++) regs[n++] = (u8)(rt[i] + (rt[i] != 0x3B ? ctx : 0));
    if (prim >> 6 & 1) regs[n++] = (u8)(ra + ctx);
    if (prim >> 5 & 1) regs[n++] = 0x3D;
    for (i = 0; i < n; i++) {
        u32 r = regs[i], h = (r * 2654435761u ^ rp_fn[r] * 40503u ^ rp_who[r] * 2246822519u) % RP_N;
        for (k = 0; k < RP_N; k++, h = (h + 1) % RP_N) {
            if (!rp_t[h].n) { rp_t[h].reg = r, rp_t[h].fn = rp_fn[r], rp_t[h].who = rp_who[r]; break; }
            if (rp_t[h].reg == r && rp_t[h].fn == rp_fn[r] && rp_t[h].who == rp_who[r]) break;
        }
        if (k < RP_N) rp_t[h].n++;
    }
}
void kh1_gs_regprov_report(void) {
    u32 i;
    for (i = 0; i < RP_N; i++)
        if (rp_t[i].n)
            printf("kh1-host: regprov: register %02x written by op %08x sender %08x: read by %u native draws\n",
                   (unsigned)rp_t[i].reg, (unsigned)rp_t[i].fn, (unsigned)rp_t[i].who, (unsigned)rp_t[i].n);
}

void kh1_gs_write(u32 reg, u32 lo, u32 hi) {
    KH1GsContext *c = &gs.ctx[reg & 1];
    wreg = reg;
    if (kh1_gs_regprov && reg < 0x64) {
        rp_fn[reg] = kh1_gsmem_prov_fn;
        rp_who[reg] = &kh1_dma_prov_who ? kh1_dma_prov_who() : 0;
    }
    switch (reg) {
    case 0x00: set(&gs.prim, lo & 0x7FF, 0); gs.nvert = 0; nsv = 0; return;
    case 0x01: gs.rgbaq.lo = lo; gs.rgbaq.hi = hi; return;
    case 0x02: gs.st.lo = lo; gs.st.hi = hi; return;
    case 0x03: gs.uv.lo = gs_us(lo); gs.uv.hi = hi; return;
    case 0x0A: gs.fog.lo = lo; gs.fog.hi = hi; return;
    /* XYZF2 / XYZ2, XYZF3 / XYZ3 (a vertex, no drawing): XYZF's Z is 24 bits and its F the top byte,
     * XYZ's Z 32 bits with the FOG register's F */
    case 0x04: gs_kick(1, gs_xs(lo), hi & 0xFFFFFF, hi >> 24); return;
    case 0x05: gs_kick(1, gs_xs(lo), hi, gs.fog.hi >> 24); return;
    case 0x0C: gs_kick(0, gs_xs(lo), hi & 0xFFFFFF, hi >> 24); return;
    case 0x0D: gs_kick(0, gs_xs(lo), hi, gs.fog.hi >> 24); return;
    case 0x06: case 0x07: set(&gs.ctx[reg - 6].tex0, lo, hi); g_tex0(lo, hi); return;
    case 0x08: case 0x09: /* session 94: the lens grid's REGION over a copy of the view's width */
        if (gs_sw && gs_swhat & KH1_FS_CLAMP) lo = kh1_canvas_stretch_clamp(lo, gs_sw);
        set(&gs.ctx[reg - 8].clamp, lo, hi);
        return;
    case 0x14: case 0x15: set(&c->tex1, lo, hi); return;
    case 0x16: case 0x17: /* TEX2: PSM and the CLUT fields (CBP, CPSM, CSM, CSA, CLD) of TEX0 */
        c = &gs.ctx[reg - 0x16];
        set(&c->tex0, (c->tex0.lo & ~0x03F00000u) | (lo & 0x03F00000u),
            (c->tex0.hi & 0x1Fu) | (hi & ~0x1Fu));
        g_tex0(c->tex0.lo, c->tex0.hi);
        return;
    case 0x18: case 0x19: set(&gs.ctx[reg - 0x18].xyoffset, lo, hi); return;
    case 0x1A: set(&gs.prmodecont, lo, hi); return;
    case 0x1B: set(&gs.prmode, lo, hi); return;
    case 0x3B: set(&gs.texa, lo, hi); return;
    case 0x3D: set(&gs.fogcol, lo, hi); return;
    case 0x40: case 0x41: set(&gs.ctx[reg - 0x40].scissor, lo, hi); return;
    case 0x42: case 0x43: set(&gs.ctx[reg - 0x42].alpha, lo, hi); return;
    case 0x47: case 0x48: set(&gs.ctx[reg - 0x47].test, lo, hi); return;
    case 0x4C: case 0x4D: set(&gs.ctx[reg - 0x4C].frame, lo, hi); return;
    case 0x4E: case 0x4F: set(&gs.ctx[reg - 0x4E].zbuf, lo, hi); return;
    case 0x50: gs.bitbltbuf.lo = lo; gs.bitbltbuf.hi = hi; return;
    case 0x51: gs.trxpos.lo = lo; gs.trxpos.hi = hi; return;
    case 0x52: gs.trxreg.lo = lo; gs.trxreg.hi = hi; return;
    case 0x53: /* starts the transfer (host/null/gsmem.c, session 80) */
        gs.trxdir.lo = lo;
        gs.trxdir.hi = hi;
        kh1_gsmem_trxdir(lo & 3, gs.bitbltbuf.lo, gs.bitbltbuf.hi, gs.trxpos.lo, gs.trxpos.hi, gs.trxreg.lo,
                         gs.trxreg.hi);
        return;
    case 0x54: { /* HWREG: 64 bits of the upload's data (never seen) */
        u32 w[2];
        w[0] = lo;
        w[1] = hi;
        kh1_gsmem_image(w, 2);
        gs.dropped++;
        return;
    }
    /* dropped (5.1): TEXCLUT, SCANMSK, MIPTBP1/2, TEXFLUSH, DIMX, DTHE, COLCLAMP, PABE, FBA,
     * SIGNAL, FINISH, LABEL */
    case 0x1C: case 0x22: case 0x34: case 0x35: case 0x36: case 0x37: case 0x3F: case 0x44:
    case 0x45: case 0x46: case 0x49: case 0x4A: case 0x4B: case 0x60: case 0x61: case 0x62:
        gs.dropped++;
        return;
    }
    gs.unknown++;
}

void kh1_gs_packed(u32 desc, const u32 *q) {
    switch (desc & 15) {
    case 0x0: kh1_gs_write(0x00, q[0] & 0x7FF, 0); return;
    case 0x1: /* RGBA in four words' low bytes, the Q the last ST left */
        kh1_gs_write(0x01, (q[0] & 0xFF) | (q[1] & 0xFF) << 8 | (q[2] & 0xFF) << 16 | (q[3] & 0xFF) << 24, gs_q);
        return;
    case 0x2: gs_q = q[2]; kh1_gs_write(0x02, q[0], q[1]); return;
    case 0x3: kh1_gs_write(0x03, (q[0] & 0x3FFF) | (q[1] & 0x3FFF) << 16, 0); return;
    case 0x4: case 0xC: /* XYZF: Z 24 bits and F 8 bits from bits 4 up; ADC (bit 111) = XYZF3 */
        kh1_gs_write(desc == 0xC || q[3] >> 15 & 1 ? 0x0C : 0x04, (q[0] & 0xFFFF) | (q[1] & 0xFFFF) << 16,
                     (q[2] >> 4 & 0xFFFFFF) | (q[3] >> 4 & 0xFF) << 24);
        return;
    case 0x5: case 0xD: /* XYZ: Z 32 bits; ADC = XYZ3 */
        kh1_gs_write(desc == 0xD || q[3] >> 15 & 1 ? 0x0D : 0x05, (q[0] & 0xFFFF) | (q[1] & 0xFFFF) << 16, q[2]);
        return;
    case 0x6: case 0x7: case 0x8: case 0x9: kh1_gs_write(desc, q[0], q[1]); return;
    case 0xA: kh1_gs_write(0x0A, 0, (q[3] >> 4 & 0xFF) << 24); return;
    case 0xE: kh1_gs_write(q[2] & 0xFF, q[0], q[1]); return;
    case 0xF: return;
    }
    gs.unknown++; /* 0xB: reserved */
}

/* session 151: a TRISTRIP's vertices with the draw state found (each packet's first too) as one strip (kh1_gs_strip_hook): the same register
 * file, queue, extent, counts and GS memory marks as gs_kick a vertex, and the strip's triangles handed on at once.
 * Takes up to n vertices, returns how many */
void (*kh1_gs_strip_hook)(u32 prim, const u32 *d, u32 n, u32 nq);
static u32 strip_buf[KH1_GS_STRIP_MASK + KH1_GS_STRIP_MAX * 8];

/* (issue 251: gs_strip's loop, which makes strip_buf, the GS model's state and the draw bits and returns the triangles
 * and the fourth vertex's index when it drew (quad); and its draws after the hook) */
static u32 gs_strip_loop(const u32 *q, u32 n, u32 p, int xyz2, u32 *quad_out) {
    KH1GsDraw *k = &draws[cur];
    KH1GsContext *c = &gs.ctx[p >> 9 & 1];
    KH1GsVert *v = (KH1GsVert *)(strip_buf + KH1_GS_STRIP_MASK);
    u32 *mask = strip_buf, nq = gs.nvert, nv = gs.nvert, m, i, t, nd = 0, quad = 0, rgba = 0;
    s32 ox = (s32)(c->xyoffset.lo & 0xFFFF), oy = (s32)(c->xyoffset.hi & 0xFFFF), x, y;
    s32 x0 = k->x0, x1 = k->x1, y0 = k->y0, y1 = k->y1;
    int stretch = gs_sw && gs_swhat & (KH1_FS_X | KH1_FS_XS); /* gs_xs's test, once */
    for (i = 0; i < KH1_GS_STRIP_MASK; i++) mask[i] = 0;
    for (i = 0; i < nq; i++) v[i] = vq[i];
    for (m = 0; m < n; m++, q += 12) {
        KH1GsVert *o = &v[t = nq + m];
        u32 xy = (q[8] & 0xFFFF) | (q[9] & 0xFFFF) << 16;
        xy = stretch ? gs_xs(xy) : (xy & 0xFFFF0000u) | ((xy + (u32)gs_xshift) & 0xFFFF);
        x = (s32)(xy & 0xFFFF) - ox;
        y = (s32)(xy >> 16) - oy;
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
        rgba = (q[4] & 0xFF) | (q[5] & 0xFF) << 8 | (q[6] & 0xFF) << 16 | (q[7] & 0xFF) << 24;
        o->xy = xy;
        if (xyz2) { /* 2026-11-10 (pppstrip): PACKED XYZ2, kh1_gs_write's 0x05: the full 32-bit Z, FOG's */
            o->z = q[10];
            o->f = gs.fog.hi >> 24;
        } else {
            o->z = q[10] >> 4 & 0xFFFFFF;
            o->f = q[11] >> 4 & 0xFF;
        }
        o->uv = gs.uv.lo;
        o->rgba = rgba;
        o->s = q[0];
        o->t = q[1];
        o->q = q[2];
        if (nv < 3) nv++;
        if (nsv < 4) {
            sv[nsv++] = *o;
            if (nsv == 4 && nv == 3 && !(q[11] >> 15 & 1)) quad = t;
        }
        if (nv == 3 && !(q[11] >> 15 & 1)) { /* XYZF2 with a full queue draws; XYZF3 (ADC) only queues */
            mask[t >> 5] |= 1u << (t & 31);
            nd++;
        }
    }
    q -= 12;
    k->x0 = x0, k->x1 = x1, k->y0 = y0, k->y1 = y1;
    k->kicks += n;
    gs_q = q[2];
    gs.st.lo = q[0];
    gs.st.hi = q[1];
    gs.rgbaq.lo = rgba;
    gs.rgbaq.hi = q[2];
    for (i = 0; i < nv; i++) vq[i] = v[nq + n - nv + i];
    gs.nvert = nv;
    *quad_out = quad;
    return nd;
}
static void gs_strip_draws(u32 p, u32 nd, u32 quad) {
    KH1GsDraw *k = &draws[cur];
    KH1GsContext *c = &gs.ctx[p >> 9 & 1];
    u32 *mask = strip_buf, i, t;
    k->draws += nd;
    if (quad) { /* the strip's fourth vertex drew: gs_kick's gs_quad after that draw */
        for (i = t = 0; i <= quad; i++) t += mask[i >> 5] >> (i & 31) & 1;
        kh1_gsmem_draw_n(c->frame.lo, c->frame.hi, c->zbuf.lo, c->zbuf.hi, c->scissor.lo, c->scissor.hi, c->test.lo, t);
        gs_quad(p, c);
        nd -= t;
    }
    kh1_gsmem_draw_n(c->frame.lo, c->frame.hi, c->zbuf.lo, c->zbuf.hi, c->scissor.lo, c->scissor.hi, c->test.lo, nd);
}

/* issue 251 (pipes.c pq_hook, config pppquad=; docs/ppp-native.md "The quad packets in one pass"): set by pipes.c while
 * w_ppp's pppgpu run hooks are its own.  A strip gs_strip takes (XYZF2, no full-screen stretch, at least three vertices
 * with the queued ones and its last one drawing, so at least one triangle) goes to it in one pass: step 0 opens the run
 * (what the strip hook did first), step 1 makes strip_buf's vertices and draw bits, the draw record's extent, the GPU
 * vertices and the chunk from the packed qwords at once, then gs_strip1 sets what gs_strip_loop sets after its loop and
 * gs_strip_draws draws.  kh1_gs_strip1_chk (pppquad=2): the strip also goes through gs_strip_loop from the state before
 * and the hook's step 2 / 3 compare (ck_save / ck_same: the whole GS model; strip_buf; the triangles and quad) */
u32 (*kh1_gs_strip1_hook)(int step, u32 prim, const u32 *q, u32 n, u32 nq, u32 *d, s32 *s);
int kh1_gs_strip1_chk;
extern u32 (*kh1_vu1_clock)(void) __attribute__((weak));
struct CkState { /* (issue 223: the GS model's whole state, for the check modes) */
    KH1GsState gs;
    u32 gs_q, ndraws, cur, gen, nsv;
    int relook, view_moved;
    KH1GsVert vq[3], sv[4];
    u16 draw_slot[DRAW_SLOTS];
    u32 draw_hash[DRAWS];
    u16 draw_sl[DRAWS];
    KH1GsDraw draws[DRAWS];
};
static struct CkState ck_st[3];
static void ck_save(struct CkState *t);
static void ck_load(const struct CkState *t);
static int ck_same(const struct CkState *a, const struct CkState *b);
static u32 strip_chk[KH1_GS_STRIP_MASK + KH1_GS_STRIP_MAX * 8], chk_seq;
static u32 gs_strip1_pass(const u32 *q, u32 n, u32 p, u32 *quad_out) {
    KH1GsDraw *k = &draws[cur];
    KH1GsContext *c = &gs.ctx[p >> 9 & 1];
    KH1GsVert *v = (KH1GsVert *)(strip_buf + KH1_GS_STRIP_MASK);
    const u32 *l = q + (n - 1) * 12;
    u32 nq = gs.nvert, i, t, nd, quad = 0;
    s32 s[8];
    for (i = 0; i < nq; i++) v[i] = vq[i];
    s[0] = gs_xshift;
    s[1] = (s32)(c->xyoffset.lo & 0xFFFF);
    s[2] = (s32)(c->xyoffset.hi & 0xFFFF);
    s[3] = k->x0, s[4] = k->x1, s[5] = k->y0, s[6] = k->y1;
    s[7] = (s32)gs.uv.lo;
    nd = kh1_gs_strip1_hook(1, p, q, n, nq, strip_buf, s);
    k->x0 = s[3], k->x1 = s[4], k->y0 = s[5], k->y1 = s[6];
    k->kicks += n;
    for (t = nq; t < nq + n && nsv < 4; t++) { /* the strip's first four (gs_strip_loop's sv and quad) */
        sv[nsv++] = v[t];
        if (nsv == 4 && t >= 2 && !(q[(t - nq) * 12 + 11] >> 15 & 1)) quad = t;
    }
    gs_q = l[2];
    gs.st.lo = l[0];
    gs.st.hi = l[1];
    gs.rgbaq.lo = (l[4] & 0xFF) | (l[5] & 0xFF) << 8 | (l[6] & 0xFF) << 16 | (l[7] & 0xFF) << 24;
    gs.rgbaq.hi = l[2];
    for (i = 0; i < 3; i++) vq[i] = v[nq + n - 3 + i]; /* (nq + n >= 3: the queue full) */
    gs.nvert = 3;
    *quad_out = quad;
    return nd;
}
static u32 gs_strip1(const u32 *q, u32 n, u32 p) {
    u32 nq = gs.nvert, nd, quad, t0, t1, t2, t3, nd2, quad2, bad;
    s32 s[2];
    kh1_gs_strip1_hook(0, p, 0, nq + n, nq, 0, 0);
    if (!kh1_gs_strip1_chk) {
        nd = gs_strip1_pass(q, n, p, &quad);
        gs_strip_draws(p, nd, quad);
        return n;
    }
    /* (the check mode: the two ways from the same state, in turn first, so neither is always timed second) */
    ck_save(&ck_st[0]);
    if (++chk_seq & 1) {
        t0 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
        nd = gs_strip1_pass(q, n, p, &quad);
        t1 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
        ck_save(&ck_st[1]);
        memcpy(strip_chk, strip_buf, (KH1_GS_STRIP_MASK + (nq + n) * 8) * 4);
        ck_load(&ck_st[0]);
        t2 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
        nd2 = gs_strip_loop(q, n, p, 0, &quad2);
        kh1_gs_strip1_hook(2, p, 0, nq + n, nq, strip_buf, 0);
        t3 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
        ck_save(&ck_st[2]);
    } else {
        t2 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
        nd2 = gs_strip_loop(q, n, p, 0, &quad2);
        kh1_gs_strip1_hook(2, p, 0, nq + n, nq, strip_buf, 0);
        t3 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
        ck_save(&ck_st[2]);
        memcpy(strip_chk, strip_buf, (KH1_GS_STRIP_MASK + (nq + n) * 8) * 4);
        ck_load(&ck_st[0]);
        t0 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
        nd = gs_strip1_pass(q, n, p, &quad);
        t1 = kh1_vu1_clock ? kh1_vu1_clock() : 0;
        ck_save(&ck_st[1]);
    }
    bad = nd != nd2 || quad != quad2 || !ck_same(&ck_st[1], &ck_st[2]) ||
          memcmp(strip_chk, strip_buf, (KH1_GS_STRIP_MASK + (nq + n) * 8) * 4);
    s[0] = (s32)(t1 - t0);
    s[1] = (s32)(t3 - t2);
    kh1_gs_strip1_hook(3, p, 0, bad, nq + n, strip_buf, s);
    gs_strip_draws(p, nd2, quad2); /* (the state and strip_buf the second way left: the same when nothing differed) */
    return n;
}

static u32 gs_strip(const u32 *q, u32 n, u32 p, int xyz2) {
    KH1GsDraw *k = &draws[cur];
    u32 nq = gs.nvert, nd, quad;
    if (n > KH1_GS_STRIP_MAX - nq) n = KH1_GS_STRIP_MAX - nq;
    if (relook) { /* gs_kick's: a state write of the value it held (each packet's PRE PRIM) */
        relook = 0;
        if (p >> 4 & 1 && !k->target) k->target = kh1_gsmem_tex_target(k->ctx.tex0.lo, k->ctx.tex0.hi);
    }
    if (kh1_gs_strip1_hook && !xyz2 && !(gs_sw && gs_swhat & (KH1_FS_X | KH1_FS_XS)) && nq + n >= 3 &&
        !(q[(n - 1) * 12 + 11] >> 15 & 1))
        return gs_strip1(q, n, p); /* issue 251 */
    nd = gs_strip_loop(q, n, p, xyz2, &quad);
    if (nd) {
        kh1_gs_strip_hook(p, strip_buf, nq + n, nq);
        gs_strip_draws(p, nd, quad);
    }
    return n;
}

/* the native renderer (include/platform/natdraw.h): a strip of nv vertices the GPU transforms, so the model sees no
 * vertex.  The draw record is found as gs_kick finds it, counted, and given the scissor as its extent; GS memory marks
 * the target's (and Z's) pages drawn (kh1_gsmem_draw_n, as gs_strip does for its triangles); the vertex queue is left
 * empty (the next packet's PRE PRIM starts a new strip).  The PRIM in force, for the recorder */
/* 2026-11-01: nrec strips of kicks vertices and nd triangles in all, drawn in one state (kh1_gs_native_run's bulk:
 * the counts and extents add, and GS memory's marks repeat their registers with nothing between, so one call is
 * the nrec calls') */
int kh1_ndt_on = 0, kh1_ndt_cur; /* (ndtime=: opt-in, intrusive timing) */
u32 kh1_ndt[KH1_NDT_N], kh1_ndt_smp;
extern u32 (*kh1_vu1_clock)(void) __attribute__((weak));
u32 kh1_ndt_clock(void) { return &kh1_vu1_clock && kh1_vu1_clock ? kh1_vu1_clock() : 0; }
static u32 gs_native_n(u32 kicks, u32 nd, u32 nrec) {
    u32 p = gs_prim(), t0 = kh1_ndt_cur ? kh1_ndt_clock() : 0;
    KH1GsContext *c = &gs.ctx[p >> 9 & 1];
    KH1GsDraw *k;
    gs_find(p);
    if (kh1_ndt_cur) {
        u32 t1 = kh1_ndt_clock();
        kh1_ndt[KH1_NDT_FIND] += t1 - t0;
        t0 = t1;
    }
    k = cur < DRAWS ? &draws[cur] : 0;
    if (k) {
        s32 x0 = (s32)(c->scissor.lo & 0x7FF) * 16, x1 = (s32)(c->scissor.lo >> 16 & 0x7FF) * 16 + 15;
        s32 y0 = (s32)(c->scissor.hi & 0x7FF) * 16, y1 = (s32)(c->scissor.hi >> 16 & 0x7FF) * 16 + 15;
        k->kicks += kicks;
        k->draws += nd;
        if (x0 < k->x0) k->x0 = x0;
        if (x1 > k->x1) k->x1 = x1;
        if (y0 < k->y0) k->y0 = y0;
        if (y1 > k->y1) k->y1 = y1;
    } else {
        gs.lost += nrec;
    }
    gs.nvert = 0;
    nsv = 0;
    if (nd) kh1_gsmem_draw_n(c->frame.lo, c->frame.hi, c->zbuf.lo, c->zbuf.hi, c->scissor.lo, c->scissor.hi, c->test.lo, nd);
    if (kh1_ndt_cur) kh1_ndt[KH1_NDT_GSMEM] += kh1_ndt_clock() - t0;
    return p;
}
u32 kh1_gs_native(u32 nv) { return gs_native_n(nv, nv > 2 ? nv - 2 : 0, 1); }

s32 kh1_gs_xshift_of(void) { return gs_xshift; }

void (*kh1_gs_native_hook)(u32 what, u32 prim, const u32 *a, const u32 *b);
int kh1_gs_nat_pooled;
u32 kh1_gs_nat_free;
void (*kh1_gs_nat_done)(u32 free);
int (*kh1_gs_nat_direct)(u32 prim, u32 prog, const u32 *p, u32 nqw, u32 free);
void (*kh1_gs_nat_rows)(const u32 *rows, u32 nq);
int kh1_gs_nat_rowsref;
int (*kh1_gs_nat_chain)(int what, u32 prim, u32 prog, const u32 *refs, u32 n, u32 slot, u32 id);

u32 kh1_gs_native_run(const u32 *d, int bulk) {
    u32 nrec = d[1], r;
    const u32 *rec = d + 8;
    if (kh1_gs_native_hook) kh1_gs_native_hook(0, 0, d, d + (2 + d[3]) * 4);
    if (bulk) {
        /* 2026-11-01 (natref): the records up to a PRE with another PRIM counted as one (gs_native_n): a PRE that
         * writes the PRIM in force changes nothing a strip's count reads (set() keeps the draw state; the vertex
         * queue is left empty either way).  The hook still sees each record, with the PRIM its run is drawn in */
        u32 kicks = 0, nd = 0, n = 0, p = 0;
        const u32 *first = rec;
        for (r = 0; r < nrec; r++) {
            if (rec[1] >> 14 & 1 && (!n || (rec[1] >> 15 & 0x7FF) != (gs.prim.lo & 0x7FF) || gs.prim.hi)) {
                if (n) {
                    p = gs_native_n(kicks, nd, n);
                    if (kh1_gs_native_hook)
                        for (; first != rec; first += KH1_NAT_REC_QW(first) * 4) kh1_gs_native_hook(1, p, first, 0);
                    kicks = nd = n = 0;
                }
                kh1_gs_write(0x00, rec[1] >> 15 & 0x7FF, 0);
            }
            if (!n) first = rec;
            kicks += rec[2];
            nd += rec[2] > 2 ? rec[2] - 2 : 0;
            n++;
            rec += KH1_NAT_REC_QW(rec) * 4;
        }
        if (n) {
            p = gs_native_n(kicks, nd, n);
            if (kh1_gs_native_hook)
                for (; first != rec; first += KH1_NAT_REC_QW(first) * 4) kh1_gs_native_hook(1, p, first, 0);
        }
        if (kh1_gs_native_hook) kh1_gs_native_hook(2, 0, 0, 0);
        return nrec;
    }
    for (r = 0; r < nrec; r++) {
        u32 p;
        if (rec[1] >> 14 & 1) kh1_gs_write(0x00, rec[1] >> 15 & 0x7FF, 0); /* the GIF tag's PRE */
        p = kh1_gs_native(rec[2]);
        if (kh1_gs_native_hook) kh1_gs_native_hook(1, p, rec, 0);
        rec += KH1_NAT_REC_QW(rec) * 4;
    }
    if (kh1_gs_native_hook) kh1_gs_native_hook(2, 0, 0, 0);
    return nrec;
}

/* 2026-11-02 (docs/native-plan.md "Native payloads straight to the GPU thread", config.txt natdirect=): a pooled
 * payload whose records are all drawn in one PRIM, counted from the summary the game thread made when it wrote them
 * (dmawalk.c nat_sum: the vertices, the triangles, the PRIM the first record's PRE writes), so the GS worker reads
 * none of the payload.  The same writes and counts as kh1_gs_native_run's bulk for such a payload: one PRIM write
 * when the first record has a PRE, then one gs_native_n.  The PRIM the records are drawn in */
u32 kh1_gs_native_sum(int pre, u32 prim, u32 kicks, u32 nd, u32 nrec) {
    if (pre) {
        u32 t0 = kh1_ndt_cur ? kh1_ndt_clock() : 0;
        kh1_gs_write(0x00, prim, 0);
        if (kh1_ndt_cur) kh1_ndt[KH1_NDT_PRIM] += kh1_ndt_clock() - t0;
    }
    return gs_native_n(kicks, nd, nrec);
}

void kh1_gs_packed_stq_xyzf(const u32 *q, u32 n) {
    u32 xy, p;
    int draw;
    while (n) {
        p = gs_prim();
        /* issue 251 (pppquad): a strip's first vertex after its PRIM (each quad packet's) found the draw record in
         * gs_kick and went there alone, the rest to gs_strip; with the one pass on the record is found here (gs_kick's
         * gs_find) and the whole strip goes to gs_strip: the same model, strip_buf and chunk (that vertex never draws) */
        if (kh1_gs_strip1_hook && cur == ~0u && !gs.nvert && kh1_gs_strip_hook && (p & 7) == 4) gs_find(p);
        if (kh1_gs_strip_hook && cur < DRAWS && (p & 7) == 4) {
            u32 m = gs_strip(q, n, p, 0);
            n -= m;
            q += m * 12;
            continue;
        }
        n--;
        gs_q = q[2];
        gs.st.lo = q[0];
        gs.st.hi = q[1];
        gs.rgbaq.lo = (q[4] & 0xFF) | (q[5] & 0xFF) << 8 | (q[6] & 0xFF) << 16 | (q[7] & 0xFF) << 24;
        gs.rgbaq.hi = gs_q;
        /* XYZF2, or XYZF3 with ADC (no drawing): kh1_gs_write's 0x04 / 0x0C */
        draw = !(q[11] >> 15 & 1);
        xy = gs_xs((q[8] & 0xFFFF) | (q[9] & 0xFFFF) << 16);
        if (cur < DRAWS && !relook && gs.nvert == 3 && (p & 7) == 4 && nsv == 4) {
            /* session 150: a TRISTRIP's vertex past its first four with the state found (most of the VU1 kicks):
             * gs_kick's steps for that case only */
            KH1GsDraw *k = &draws[cur];
            KH1GsContext *c = &gs.ctx[p >> 9 & 1];
            s32 x = (s32)(xy & 0xFFFF) - (s32)(c->xyoffset.lo & 0xFFFF);
            s32 y = (s32)(xy >> 16) - (s32)(c->xyoffset.hi & 0xFFFF);
            k->kicks++;
            if (x < k->x0) k->x0 = x;
            if (x > k->x1) k->x1 = x;
            if (y < k->y0) k->y0 = y;
            if (y > k->y1) k->y1 = y;
            vq[0] = vq[1];
            vq[1] = vq[2];
            vq[2].xy = xy;
            vq[2].z = q[10] >> 4 & 0xFFFFFF;
            vq[2].f = q[11] >> 4 & 0xFF;
            vq[2].uv = gs.uv.lo;
            vq[2].rgba = gs.rgbaq.lo;
            vq[2].q = gs.rgbaq.hi;
            vq[2].s = gs.st.lo;
            vq[2].t = gs.st.hi;
            if (draw) {
                if (kh1_gs_prim_hook) kh1_gs_prim_hook(p, vq, 3, cur);
                k->draws++;
                kh1_gsmem_draw(c->frame.lo, c->frame.hi, c->zbuf.lo, c->zbuf.hi, c->scissor.lo, c->scissor.hi, c->test.lo);
            }
            q += 12;
            continue;
        }
        gs_kick(draw, xy, q[10] >> 4 & 0xFFFFFF, q[11] >> 4 & 0xFF);
        q += 12;
    }
}

/* PPP PACKED [ST, RGBAQ, XYZ2]: native vertex decode, with the same full
 * 32-bit Z, current FOG, ADC and kick semantics as three packed writes. */
/* 2026-11-10 (config pppstrip=, host KH1_HOST_PPPSTRIP; default 1): a TRISTRIP's vertices with the draw state found go
 * through gs_strip as the VU1 kicks' XYZF2 do (session 151), one strip op to the GPU thread instead of gs_kick and a
 * primitive op a vertex */
int kh1_gs_pppstrip = 1;
u32 kh1_gs_pppstrip_v, kh1_gs_pppkick_v;
void kh1_gs_packed_stq_xyz2(const u32 *q, u32 n) {
    while(n) {
        u32 xy, p = gs_prim();
        if (kh1_gs_pppstrip && kh1_gs_strip_hook && cur < DRAWS && (p & 7) == 4) {
            u32 m = gs_strip(q, n, p, 1);
            kh1_gs_pppstrip_v += m;
            n -= m;
            q += m * 12;
            continue;
        }
        n--;
        kh1_gs_pppkick_v++;
        gs_q=q[2];gs.st.lo=q[0];gs.st.hi=q[1];
        gs.rgbaq.lo=(q[4]&255)|(q[5]&255)<<8|(q[6]&255)<<16|(q[7]&255)<<24;
        gs.rgbaq.hi=gs_q;
        xy=gs_xs((q[8]&0xffff)|(q[9]&0xffff)<<16);
        gs_kick(!(q[11]>>15&1),xy,q[10],gs.fog.hi>>24);
        q+=12;
    }
}

void kh1_gs_path1(void) {
    KH1GsContext *c = &gs.ctx[1];
    gs.path1++;
    kh1_gsmem_draw(c->frame.lo, c->frame.hi, c->zbuf.lo, c->zbuf.hi, c->scissor.lo, c->scissor.hi, c->test.lo);
}
/* 0.0.31 (natgrid.h natgrid=2): n PATH1 kicks with nothing between, as n calls of kh1_gs_path1 leave the model */
void kh1_gs_path1_n(u32 n) {
    KH1GsContext *c = &gs.ctx[1];
    if (!n) return;
    gs.path1 += n;
    kh1_gsmem_draw_n(c->frame.lo, c->frame.hi, c->zbuf.lo, c->zbuf.hi, c->scissor.lo, c->scissor.hi, c->test.lo, n);
}

void kh1_gs_giftag(int pre, u32 prim) {
    gs_q = 0x3F800000;
    if (pre) kh1_gs_write(0x00, prim, 0);
}

/* issue 223 (docs/ppp-native.md "The sprite loop"; dmawalk.c's kh1_dma_pppsprite, config pppsprite=): the effects' sprites (PRIM SPRITE, PACKED loops of [TEX0, A+D, ST, RGBAQ, XYZF2, ST,
 * XYZF2]) a loop at a time, as the seven qwords' kh1_gs_packed calls leave the model: the TEX0 and A+D writes as they
 * are, then the two vertices' ST, RGBAQ and XYZF2 with the draw state found once for both (the second kick's lookup
 * finds the state the first left) and the sprite drawn as gs_kick draws one.  A loop is taken only when its A+D writes
 * a register kh1_gs_write only keeps (spr_ad_ok) and neither XYZF has ADC; its vertices go through kh1_gs_packed when the
 * PRIM in force is no SPRITE, a vertex is queued already or the state has no record (kh1_gs_spr_slow).  Returns the loops
 * taken (dmawalk.c reads the rest qword by qword) */
u32 kh1_gs_spr_loops, kh1_gs_spr_slow;
static int spr_ad_ok(u32 r) {
    switch (r) {
    case 0x08: case 0x09: case 0x14: case 0x15: case 0x18: case 0x19: case 0x3B: case 0x3D: case 0x40: case 0x41:
    case 0x42: case 0x43: case 0x47: case 0x48: case 0x4C: case 0x4D: case 0x4E: case 0x4F:
        return 1;
    }
    return 0;
}
static void spr_vert(KH1GsDraw *k, const KH1GsContext *c, KH1GsVert *o, const u32 *x) {
    u32 xy = gs_xs((x[0] & 0xFFFF) | (x[1] & 0xFFFF) << 16);
    s32 vx = (s32)(xy & 0xFFFF) - (s32)(c->xyoffset.lo & 0xFFFF), vy = (s32)(xy >> 16) - (s32)(c->xyoffset.hi & 0xFFFF);
    k->kicks++;
    if (vx < k->x0) k->x0 = vx;
    if (vx > k->x1) k->x1 = vx;
    if (vy < k->y0) k->y0 = vy;
    if (vy > k->y1) k->y1 = vy;
    o->xy = xy;
    o->z = x[2] >> 4 & 0xFFFFFF;
    o->f = x[3] >> 4 & 0xFF;
    o->uv = gs.uv.lo;
    o->rgba = gs.rgbaq.lo;
    o->q = gs.rgbaq.hi;
    o->s = gs.st.lo;
    o->t = gs.st.hi;
}
/* issue 229 (pppprof=1, set by dmawalk.c while w_ppp's parts are timed): the loops' own split, a clock read between
 * parts: 0 the TEX0 and A+D writes (the CLUT load and its hooks among them), 1 the draw state found and the vertices,
 * 2 the recorder's primitive hook, 3 GS memory's sprite models and draw */
extern u32 (*kh1_vu1_clock)(void);
int kh1_gs_spr_prof;
u32 kh1_gs_spr_us[4];
#define SP_T(part) do { if (sp) { u32 t_ = kh1_vu1_clock(); kh1_gs_spr_us[part] += t_ - sp_t; sp_t = t_; } } while (0)
u32 kh1_gs_packed_sprite(const u32 *q, u32 nloop, u32 desc0) {
    u32 m, p, sp_t = 0;
    int sp = kh1_gs_spr_prof && kh1_vu1_clock;
    if (sp) sp_t = kh1_vu1_clock();
    for (m = 0; m < nloop; m++, q += 28) {
        KH1GsDraw *k;
        KH1GsContext *c;
        if (!spr_ad_ok(q[6] & 0xFF) || q[19] >> 15 & 1 || q[27] >> 15 & 1) break;
        kh1_gs_write(desc0, q[0], q[1]); /* kh1_gs_packed(6 / 7) */
        kh1_gs_write(q[6] & 0xFF, q[4], q[5]); /* (0xE) */
        SP_T(0);
        p = gs_prim();
        if ((p & 7) == 6 && !gs.nvert) gs_find(p);
        if ((p & 7) != 6 || gs.nvert || cur >= DRAWS) {
            kh1_gs_spr_slow++;
            kh1_gs_packed(2, q + 8);
            kh1_gs_packed(1, q + 12);
            kh1_gs_packed(4, q + 16);
            kh1_gs_packed(2, q + 20);
            kh1_gs_packed(4, q + 24);
            continue;
        }
        k = &draws[cur];
        c = &gs.ctx[p >> 9 & 1];
        gs_q = q[10];
        gs.st.lo = q[8];
        gs.st.hi = q[9];
        gs.rgbaq.lo = (q[12] & 0xFF) | (q[13] & 0xFF) << 8 | (q[14] & 0xFF) << 16 | (q[15] & 0xFF) << 24;
        gs.rgbaq.hi = gs_q;
        spr_vert(k, c, &vq[0], q + 16);
        gs_q = q[22];
        gs.st.lo = q[20];
        gs.st.hi = q[21];
        spr_vert(k, c, &vq[1], q + 24);
        gs.nvert = 2;
        SP_T(1);
        g_hook(p, vq, 2, cur);
        SP_T(2);
        k->draws++;
        if (!gs_sprite(p, c, 0)) {
            g_draw(c);
            gs_sprite(p, c, 1);
        }
        gs.nvert = 0;
        SP_T(3);
    }
    kh1_gs_spr_loops += m;
    return m;
}

/* 2026-11-25 (docs/gs-worker-ops.md "The HUD's quads in one pass"; dmawalk.c's kh1_dma_hudquad, config hudquad=, host
 * KH1_HOST_HUDQUAD; 1 the default): the HUD's textured quads (gfx/prim.nostrict_nofill.c func_002388b8: PACKED loops of
 * [A+D, A+D, A+D, UV, RGBAQ, XYZF2, UV, RGBAQ, XYZF2, UV, RGBAQ, XYZF2], a triangle a loop, two a quad) a loop at a time,
 * as the twelve qwords' kh1_gs_packed calls leave the model: the three A+D writes as they are (the TEXFLUSH, the TEX0 and
 * its CLUT load among them), then the draw state found once for the three vertices (the second and third kicks'
 * lookups find the state the first left: UV and RGBAQ move no state) and the triangle hooked and marked as gs_kick does
 * it.  A loop is taken only when its A+D registers are ones kh1_gs_write only keeps (spr_ad_ok, TEX0, TEXFLUSH) and no
 * XYZF has ADC; its vertices go through kh1_gs_packed when the PRIM in force is no TRIANGLE, a vertex is queued already
 * or the state has no record (kh1_gs_hq_slow).  hq_look: the texture lookups (pipes.c) in each loop's hook, the quad's
 * first triangle and its second (a loop whose three A+D are the loop before's: hq_same).  Returns the loops taken (dmawalk.c reads the rest qword by qword) */
u32 kh1_gs_hq_loops, kh1_gs_hq_slow, kh1_gs_hq_look[2], kh1_gs_hq_same;
extern u32 kh1_pipes_tex_n __attribute__((weak));
extern int kh1_pipes_hq_in __attribute__((weak)); /* (0.0.226: pipes.c counts what arms the lookups inside the loops) */
static int hq_ad_ok(u32 r) { return r == 0x06 || r == 0x07 || r == 0x3F || spr_ad_ok(r); }
static u32 hq_prev[12];
u32 kh1_gs_packed_quad(const u32 *q, u32 nloop) {
    u32 m, p, j;
    for (m = 0; m < nloop; m++, q += 48) {
        KH1GsDraw *k;
        KH1GsContext *c;
        u32 t0, second;
        if (!hq_ad_ok(q[2] & 0xFF) || !hq_ad_ok(q[6] & 0xFF) || !hq_ad_ok(q[10] & 0xFF) || q[23] >> 15 & 1 ||
            q[35] >> 15 & 1 || q[47] >> 15 & 1)
            break;
        second = !memcmp(hq_prev, q, sizeof hq_prev);
        memcpy(hq_prev, q, sizeof hq_prev);
        if (&kh1_pipes_hq_in) kh1_pipes_hq_in = 1 + second;
        kh1_gs_write(q[2] & 0xFF, q[0], q[1]); /* kh1_gs_packed(0xE) x 3 */
        kh1_gs_write(q[6] & 0xFF, q[4], q[5]);
        kh1_gs_write(q[10] & 0xFF, q[8], q[9]);
        p = gs_prim();
        if ((p & 7) == 3 && !gs.nvert) gs_find(p);
        if ((p & 7) != 3 || gs.nvert || cur >= DRAWS) {
            kh1_gs_hq_slow++;
            for (j = 0; j < 3; j++) {
                kh1_gs_packed(3, q + 12 + j * 12);
                kh1_gs_packed(1, q + 16 + j * 12);
                kh1_gs_packed(4, q + 20 + j * 12);
            }
            continue;
        }
        k = &draws[cur];
        c = &gs.ctx[p >> 9 & 1];
        for (j = 0; j < 3; j++) {
            const u32 *b = q + 12 + j * 12;
            gs.uv.lo = gs_us((b[0] & 0x3FFF) | (b[1] & 0x3FFF) << 16); /* (kh1_gs_write's 0x03) */
            gs.uv.hi = 0;
            gs.rgbaq.lo = (b[4] & 0xFF) | (b[5] & 0xFF) << 8 | (b[6] & 0xFF) << 16 | (b[7] & 0xFF) << 24;
            gs.rgbaq.hi = gs_q;
            spr_vert(k, c, &vq[j], b + 8);
        }
        gs.nvert = 3;
        t0 = &kh1_pipes_tex_n ? kh1_pipes_tex_n : 0;
        g_hook(p, vq, 3, cur);
        if (&kh1_pipes_tex_n) kh1_gs_hq_look[second] += kh1_pipes_tex_n - t0;
        kh1_gs_hq_same += second;
        k->draws++;
        g_draw(c);
        gs.nvert = 0;
        if (&kh1_pipes_hq_in) kh1_pipes_hq_in = 0;
    }
    if (&kh1_pipes_hq_in) kh1_pipes_hq_in = 0;
    kh1_gs_hq_loops += m;
    return m;
}

/* the check mode's steps (dmawalk.c, a loop at a time): 1 before the decoder (the state kept, its calls logged), 2
 * after it (its state kept, the state before back, the register-by-register run's calls compared), 3 after that run
 * (its state compared with the decoder's, the decoder's back; bad: dmawalk.c's own differences), 0 no loop taken */
u32 kh1_gs_spr_chk_n, kh1_gs_spr_chk_bad;
static void ck_save(struct CkState *t) {
    u32 i;
    t->gs = gs;
    t->gs_q = gs_q;
    t->ndraws = ndraws;
    t->cur = cur;
    t->gen = kh1_gs_gen;
    t->nsv = nsv;
    t->relook = relook;
    t->view_moved = view_moved;
    for (i = 0; i < 3; i++) t->vq[i] = vq[i];
    for (i = 0; i < 4; i++) t->sv[i] = sv[i];
    for (i = 0; i < DRAW_SLOTS; i++) t->draw_slot[i] = draw_slot[i];
    for (i = 0; i < ndraws; i++) {
        t->draw_hash[i] = draw_hash[i];
        t->draw_sl[i] = draw_sl[i];
        t->draws[i] = draws[i];
    }
}
static void ck_load(const struct CkState *t) {
    u32 i;
    gs = t->gs;
    gs_q = t->gs_q;
    nm_base++;
    nm_epoch++;
    ndraws = t->ndraws;
    cur = t->cur;
    kh1_gs_gen = t->gen;
    nsv = t->nsv;
    relook = t->relook;
    view_moved = t->view_moved;
    for (i = 0; i < 3; i++) vq[i] = t->vq[i];
    for (i = 0; i < 4; i++) sv[i] = t->sv[i];
    for (i = 0; i < DRAW_SLOTS; i++) draw_slot[i] = t->draw_slot[i];
    for (i = 0; i < ndraws; i++) {
        draw_hash[i] = t->draw_hash[i];
        draw_sl[i] = t->draw_sl[i];
        draws[i] = t->draws[i];
    }
}
static int ck_same(const struct CkState *a, const struct CkState *b) {
    return !memcmp(&a->gs, &b->gs, sizeof a->gs) && a->gs_q == b->gs_q && a->ndraws == b->ndraws && a->cur == b->cur &&
           a->gen == b->gen && a->nsv == b->nsv && a->relook == b->relook && a->view_moved == b->view_moved &&
           !memcmp(a->vq, b->vq, sizeof a->vq) && !memcmp(a->sv, b->sv, sizeof a->sv) &&
           !memcmp(a->draw_slot, b->draw_slot, sizeof a->draw_slot) &&
           !memcmp(a->draw_hash, b->draw_hash, a->ndraws * sizeof a->draw_hash[0]) &&
           !memcmp(a->draw_sl, b->draw_sl, a->ndraws * sizeof a->draw_sl[0]) &&
           !memcmp(a->draws, b->draws, a->ndraws * sizeof a->draws[0]);
}
static void ck_step(int step, int bad, u32 *chk_n, u32 *chk_bad) {
    switch (step) {
    case 0:
        ck = 0;
        return;
    case 1:
        ck_save(&ck_st[0]);
        ck_n = 0;
        ck_diff = 0;
        ck = 1;
        return;
    case 2:
        ck = 0;
        ck_save(&ck_st[1]);
        ck_load(&ck_st[0]);
        ck_i = 0;
        ck = 2;
        return;
    }
    ck = 0;
    ck_save(&ck_st[2]);
    if (ck_i != ck_n || !ck_same(&ck_st[1], &ck_st[2])) ck_diff = 1;
    ck_load(&ck_st[1]);
    ++*chk_n;
    *chk_bad += ck_diff || bad;
}
void kh1_gs_sprite_check(int step, int bad) { ck_step(step, bad, &kh1_gs_spr_chk_n, &kh1_gs_spr_chk_bad); }
/* (hudquad=2: the same steps for the HUD's quad loops, counted apart) */
u32 kh1_gs_hq_chk_n, kh1_gs_hq_chk_bad;
void kh1_gs_quad_check(int step, int bad) { ck_step(step, bad, &kh1_gs_hq_chk_n, &kh1_gs_hq_chk_bad); }

/* docs/ppp-natively.md (pppnat, platform/pppnat.h): a native packet into the GS model.  Its state qwords are the
 * register writes the GIF form made (kh1_gs_write); its primitives the loops the GIF form's bulk decoders took
 * (dmawalk.c: spr_loops' kh1_gs_packed_sprite for the sprites, gifbulk's kh1_gs_packed_stq_xyzf for the quads' four
 * vertices after their TEX0 and A+D), so the model, GS memory and the recorder see the same calls in the same order */
#include "platform/pppnat.h"
int kh1_pppnat = 1;
u32 kh1_np_drawn, kh1_np_drawn_prims, kh1_np_gifn;
static void np_state(const u32 *e) {
    switch (e[3]) {
    case KH1_NPS_TAG: kh1_gs_giftag(e[0] != 0, e[1] & 0x7FF); return;
    case KH1_NPS_REG: kh1_gs_write(e[2] & 0xFF, e[0], e[1]); return;
    }
}
/* step 2 (docs/ppp-natively.md): a native packet's quad as gs_strip1 takes its PACKED form (kh1_gs_packed_stq_xyzf ->
 * gs_strip -> gs_strip1 -> gs_strip1_pass and pipes.c's pq_strip), with the hook's step 4 (pn_strip) reading the native
 * vertices (two qwords each) in place: the same GS model words, counts, queue, draw bits, chunk and GS memory marks,
 * without the vertices made into PACKED qwords first.  Taken where gs_strip1 would be (gs_strip's conditions); else 0 */
u32 kh1_np_fast, kh1_np_slow;
static int np_strip(const u32 *c, u32 n) {
    u32 p = gs_prim(), nq, i, t, nd, quad = 0;
    const u32 *l = c + (n - 1) * 8;
    KH1GsDraw *k;
    KH1GsContext *ctx;
    KH1GsVert *v = (KH1GsVert *)(strip_buf + KH1_GS_STRIP_MASK);
    s32 sx[8];
    if (!kh1_gs_strip1_hook || !kh1_gs_strip_hook || kh1_gs_strip1_chk || (p & 7) != 4 || l[7] >> 15 & 1 ||
        (gs_sw && gs_swhat & (KH1_FS_X | KH1_FS_XS)))
        return 0;
    if (cur == ~0u && !gs.nvert) gs_find(p); /* (kh1_gs_packed_stq_xyzf's, issue 251) */
    if (cur >= DRAWS || gs.nvert + n < 3 || gs.nvert + n > KH1_GS_STRIP_MAX) return 0;
    k = &draws[cur];
    ctx = &gs.ctx[p >> 9 & 1];
    nq = gs.nvert;
    if (relook) { /* (gs_strip's) */
        relook = 0;
        if (p >> 4 & 1 && !k->target) k->target = kh1_gsmem_tex_target(k->ctx.tex0.lo, k->ctx.tex0.hi);
    }
    kh1_gs_strip1_hook(0, p, 0, nq + n, nq, 0, 0);
    for (i = 0; i < nq; i++) v[i] = vq[i];
    sx[0] = gs_xshift;
    sx[1] = (s32)(ctx->xyoffset.lo & 0xFFFF);
    sx[2] = (s32)(ctx->xyoffset.hi & 0xFFFF);
    sx[3] = k->x0, sx[4] = k->x1, sx[5] = k->y0, sx[6] = k->y1;
    sx[7] = (s32)gs.uv.lo;
    nd = kh1_gs_strip1_hook(4, p, c, n, nq, strip_buf, sx);
    k->x0 = sx[3], k->x1 = sx[4], k->y0 = sx[5], k->y1 = sx[6];
    k->kicks += n;
    for (t = nq; t < nq + n && nsv < 4; t++) { /* (gs_strip1_pass's) */
        sv[nsv++] = v[t];
        if (nsv == 4 && t >= 2 && !(c[(t - nq) * 8 + 7] >> 15 & 1)) quad = t;
    }
    gs_q = l[2];
    gs.st.lo = l[0];
    gs.st.hi = l[1];
    gs.rgbaq.lo = l[3];
    gs.rgbaq.hi = l[2];
    for (i = 0; i < 3; i++) vq[i] = v[nq + n - 3 + i];
    gs.nvert = 3;
    gs_strip_draws(p, nd, quad);
    return 1;
}
#ifndef __vita__
extern u32 kh1_np_built __attribute__((weak)), kh1_np_built_prims __attribute__((weak)), kh1_np_bad __attribute__((weak));
int printf(const char *, ...);
int atexit(void (*)(void));
static void np_report(void) {
    printf("kh1-host: pppnat=%d: %u native packets built (%u primitives); %u drawn natively (%u primitives), %u through "
           "their GIF form (check mode), %u refused; quads %u in one pass, %u through PACKED qwords\n", kh1_pppnat,
           &kh1_np_built ? kh1_np_built : 0, &kh1_np_built_prims ? kh1_np_built_prims : 0, kh1_np_drawn,
           kh1_np_drawn_prims, kh1_np_gifn, &kh1_np_bad ? kh1_np_bad : 0, kh1_np_fast, kh1_np_slow);
}
void kh1_np_report_once(void) {
    static int rep;
    if (!rep) {
        rep = 1;
        atexit(np_report);
    }
}
#else
void kh1_np_report_once(void) {}
#endif
u32 kh1_gs_np_draw(const u32 *p, u32 n) {
    u32 form = p[1] & 0x7FFF, cnt = p[2], npre = p[3] & 0xFF, npost = p[3] >> 8 & 0xFF, ad = p[3] >> 16 & 0xFF, i;
    const u32 *e = p + 4;
    kh1_np_report_once();
    if (!kh1_np_ok(p, n)) return 0;
    if (npre) kh1_gs_giftag(0, 0); /* (the tag that wraps it, its state's: kh1_np_gif's form) */
    for (i = 0; i < npre; i++, e += 4) np_state(e);
    if (form == KH1_NP_STATE) {
        kh1_np_drawn++;
        return 1;
    }
    kh1_gs_giftag(p[1] >> 15 & 1, p[1] >> 16 & 0x7FF);
    if (form == KH1_NP_FAN) { /* (hudfan: the GIF form's kh1_gs_packed(3) and (5) a vertex, so the same writes) */
        for (i = 0; i < cnt; i++, e += 4) {
            kh1_gs_write(0x03, e[0], 0);
            kh1_gs_write(e[3] ? 0x0D : 0x05, e[1], e[2]);
        }
    } else if (form == KH1_NP_SPRITES) {
        u32 l[28];
        for (i = 0; i < cnt; i++, e += 20) {
            const u32 *v0 = e + 4, *v1 = e + 12;
            l[0] = e[0], l[1] = e[1], l[2] = l[3] = 0; /* TEX0_1 (PACKED) */
            l[4] = e[2], l[5] = e[3], l[6] = ad, l[7] = 0; /* A+D */
            kh1_np_packed(v0, l + 8); /* ST, RGBAQ, XYZF2 */
            l[20] = v1[0], l[21] = v1[1], l[22] = v1[2], l[23] = 0; /* ST */
            l[24] = v1[4], l[25] = v1[5], l[26] = v1[6], l[27] = v1[7]; /* XYZF2 */
            if (!kh1_gs_packed_sprite(l, 1, 6)) { /* (an ADC or another A+D: register by register, as gif_qword) */
                kh1_gs_packed(6, l);
                kh1_gs_packed(0xE, l + 4);
                kh1_gs_packed(2, l + 8);
                kh1_gs_packed(1, l + 12);
                kh1_gs_packed(4, l + 16);
                kh1_gs_packed(2, l + 20);
                kh1_gs_packed(4, l + 24);
            }
        }
    } else if (form == KH1_NP_STRIP4) { /* (one strip of all the quads, as gifbulk takes the PACKED loops) */
        u32 nv = cnt * 4;
        if (!(kh1_pppnat != 3 && nv && np_strip(e, nv))) {
            static u32 l[KH1_GS_STRIP_MAX * 12];
            for (i = 0; i < nv && i < KH1_GS_STRIP_MAX; i++) kh1_np_packed(e + i * 8, l + i * 12);
            kh1_np_slow += cnt;
            kh1_gs_packed_stq_xyzf(l, i);
        } else
            kh1_np_fast += cnt;
        e += nv * 8;
    } else {
        u32 l[48];
        for (i = 0; i < cnt; i++, e += 36) {
            kh1_gs_write(6, e[0], e[1]); /* (TEX0_1, PACKED) */
            kh1_gs_write(ad, e[2], e[3]); /* (A+D) */
            if (kh1_pppnat != 3 && np_strip(e + 4, 4)) { /* (step 2; pppnat=3: step 1's way, for the A / B) */
                kh1_np_fast++;
                continue;
            }
            kh1_np_slow++;
            kh1_np_packed(e + 4, l);
            kh1_np_packed(e + 12, l + 12);
            kh1_np_packed(e + 20, l + 24);
            kh1_np_packed(e + 28, l + 36);
            kh1_gs_packed_stq_xyzf(l, 4);
        }
    }
    for (i = 0; i < npost; i++, e += 4) np_state(e);
    kh1_np_drawn++;
    kh1_np_drawn_prims += cnt;
    return cnt;
}

#include "gsnmap.h"
#include "gsregs_nmap.h" /* 2026-12-08 (natra-nmap2): a map material's draw record and TEX0_2 / CLAMP_2 */
