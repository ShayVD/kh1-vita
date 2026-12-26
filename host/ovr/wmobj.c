/* #307 (docs/gummi-flight-profile.md, candidate 4's rest): wm.x's Gummi object loop, neon= bit 14 ("wmobj").
 * host/ovr/overrides.tsv names the two functions as tools/host/ovlnative.py does; neon= without bit 14 (0x3fff) runs
 * the game's code (kh1c_wm_...).  The third part of the bit is in wmpose.c (wb_form2, a block's four products).
 *
 * wm_00f3be50 (ovl/wm/hand/func_00f3be50.c), once a picture over every object of the course (936 on the gummi route):
 * the ones in range get a matrix and an entry in the frame's list (func_00f3b118).  Here:
 *
 *   - the walk over the objects reads each record in place; the game makes four calls for each.
 *   - an object's own matrix is unit x RotX x RotY x RotZ, then a translation: wmpose.c's wp_rot derivation gives its
 *     rows from the three cos / sin pairs.  (Flying backwards, a RotY(pi) comes first: that one makes the game's calls.)
 *   - row 3 of the object's camera matrix is made first.  Its z alone decides whether the object is seen, and an unseen
 *     one (kinds 2 and 3, but for h2 == 2) uses nothing else: no rotation and no other row is made for it.
 *   - func_00f3b118 is inline: its products follow on in registers.  Every product is the game's own four-term sum.
 *   - func_00f3b0b0 finds an object's entry of the last frame by a scan from the list's start (52 entries a call on
 *     the route, 272 bytes apart).  Here one pass over that list notes each id's first entry.  Nothing writes the last
 *     frame's list while the loop runs (func_00f3b118 writes the other buffer).
 *
 * wm_00f29dc0 (nonmatchings/session141/wm/func_00f29dc0.c), an object's draw: row 3 of its two matrices first, which is
 * all its cull reads, the other rows only for an object that is drawn.  The rest is the draft's code.
 *
 * #512 (neon= bit 15, "wmcurve"; 0x7fff turns it off):
 *
 *   - the loop needs the course curve's point (func_00f62ea0) and unit tangent (func_00f62c98) at each object's key.
 *     Both search the keys for the same segment and build the same matrix from it, and differ in the four Hermite
 *     weights alone: here one search and one matrix serve both (wo_seg, wo_point, wo_tangent).
 *   - wm_00f37028 (ovl/wm/hand/func_00f37028.c), an effect's matrix on the course: the curve's point is a translation,
 *     so only row 3 of its product by the camera's matrix is made; the rotation is wo_rot's; RotY(pi) on the unit
 *     matrix is a constant.  The last product is the game's own.
 *   Bits: the curve's weights and the tangent's length are the game's VFP operations in its order.  The scaled
 *   tangents are NEON here and VFP in the game, but go into a NEON product either way: only a denormal key tangent
 *   that its scale makes normal could differ.  Lane 3 of a key's vectors is whatever the disc holds there, where the
 *   game's matrix has an unset lane; both are replaced before use (the point's by 1, the tangent's by 0).
 *
 * One difference is not a result: for a kind 1 object the game copies a vector whose w it never set (v0[3], whatever
 * was on the stack); here it is 0.  Denormals: the rotation is VFP where the game's is NEON (forms.h's tolerance).
 *
 * Check mode (host KH1_HOST_WMCHECK=1): for each pass the game's code runs first, on the same state; what it wrote (the
 * list's entries, the table of effects' places, the counters and flags) is kept, the state put back, this form run and
 * all of it compared by bytes.  A pass in which the game started a new effect task (func_00f3bc48) is not run twice and
 * is counted as skipped.  For wm_00f29dc0 the matrices, the cull and the level of detail are compared with the draft's
 * statements on libvu0's calls.  With bit 15 each curve point and tangent, and each wm_00f37028 matrix, is compared with
 * the game's functions on the same inputs too.  KH1_HOST_WMCHECK=2 is the mutant: one lane's last bit is changed in each, so every
 * call that makes a matrix must differ. */
#include "common.h"
#include "ovr.h"
#include "wv.h"

typedef struct { s32 id; s32 a; s32 b; f32 val; f32 v2; s32 dir; } WoSub;
typedef struct { f32 m0[4][4]; f32 m1[4][4]; f32 m2[4][4]; f32 m3[16][4][4]; f32 m4[2][4][4]; WoSub s; } WoW;
typedef struct {
    f32 f0; u8 kind; u8 pad5; u16 flag; f32 f8, f12, f16, f20, f24, f28; u16 h32; u16 pad34; f32 pad36;
    f32 f40, f44, f48, f52, f56, f60;
} WoK;
typedef struct { u16 h0, h2, h4, h6; u8 pad8[12]; } WoQ;
typedef struct { u8 pad0[16]; s32 n; WoK *k; u8 pad18[4]; WoQ *q; } WoCourse;
typedef struct {
    s32 a, id, zone, pad0C, pad10, a14; WoK *obj; u8 *info;
    f32 m0[4][4], m1[4][4], m2[4][4], v0[4], v1[4]; f32 dist; u8 *mdl; u8 pad[8];
} WoS;
typedef struct { u8 pad[0x40]; f32 m[4][4]; f32 v80[4], v90[4]; s32 flags; u32 mask; s32 id; void *conds; s32 cnt; u8 pad2[12]; } WoE;
typedef char wo_size_k[sizeof(WoK) == 64 ? 1 : -1];
typedef char wo_size_s[sizeof(WoS) == 0x110 ? 1 : -1];
typedef char wo_size_w[__builtin_offsetof(WoW, s) == 0x540 ? 1 : -1];

extern WoW *wm_D_00F864C0;
extern s32 wm_D_00F9B2D4, wm_D_00F9B2D8, wm_D_00F85098, wm_D_00F8C23C, wm_D_00F9B2B8;
extern s32 wm_D_00F9A530, wm_D_00F9A534, wm_D_00F9A538, wm_D_00F87020;
extern f32 wm_D_00F9A540[4][4], wm_D_00F9A580[4][4], wm_D_00F85180[4][4], wm_D_00F85200[4][4];
extern f32 wm_D_00F87280[4][4], wm_D_00F872C0[4][4];
extern u8 wm_D_00FDF7D8[0x800];
extern WoS wm_D_00FDFFE0[2][0x400];
extern WoS *wm_D_00FDFFD8;

s32 wm_00f43d88(s32);
s32 wm_00f3b370(void);
f32 (*wm_00f3bc48(s32))[4];
void wm_00f62ea0(f32, f32 *, s32);
void wm_00f62c98(f32 *, s32, s32, f32);
void func_001becb8(f32 (*)[4], f32 *, s32);
void wm_00f35398(void);
void wm_00f41410(s32, s32);
void wm_00f3bde8(void);
void sceVu0MulMatrix(f32 (*)[4], f32 (*)[4], f32 (*)[4]);
void sceVu0UnitMatrix(f32 (*)[4]);
void sceVu0RotMatrixX(f32 (*)[4], f32 (*)[4], f32);
void sceVu0RotMatrixY(f32 (*)[4], f32 (*)[4], f32);
void sceVu0RotMatrixZ(f32 (*)[4], f32 (*)[4], f32);
void kh1c_wm_00f3be50(void);
void kh1c_wm_00f37028(f32 (*)[4], const WoK *);

/* over the run (neonprof=1's coverage line): objects walked, given a matrix's row 3, unseen by it, entries made,
 * turned by RotY(pi); draws, draws culled */
u32 kh1_ovr_wo_n[8];
static int wo_mut; /* the check mode's mutant */

/* the last frame's list: each id's first entry, made at a pass's first entry */
#define WO_IDS 2048
static u16 wo_at[WO_IDS], wo_gen[WO_IDS];
static u16 wo_g;
static int wo_have;
static void wo_index(void) {
    WoS *p = wm_D_00FDFFE0[wm_D_00F9A530 ^ 1];
    s32 i, n = wm_D_00F9A538;
    if (++wo_g == 0) {
        __builtin_memset(wo_gen, 0, sizeof wo_gen);
        wo_g = 1;
    }
    for (i = 0; i < n; i++, p++) {
        u32 id = (u32)p->id;
        __builtin_prefetch(p + 4);
        if (id < WO_IDS && wo_gen[id] != wo_g) {
            wo_gen[id] = wo_g;
            wo_at[id] = (u16)i;
        }
    }
    wo_have = 1;
}
static __inline__ WoS *wo_last(s32 id) {
    if ((u32)id >= WO_IDS) { /* (func_00f3b0b0's scan) */
        WoS *p = wm_D_00FDFFE0[wm_D_00F9A530 ^ 1];
        s32 i;
        for (i = 0; i < wm_D_00F9A538; i++, p++)
            if (p->id == id) return p;
        return 0;
    }
    if (!wo_have) wo_index();
    return wo_gen[id] == wo_g ? &wm_D_00FDFFE0[wm_D_00F9A530 ^ 1][wo_at[id]] : 0;
}

/* func_00f3c4d8 */
static __inline__ s32 wo_zone(f32 z) {
    if (z < -10000.0f || z > 48000.0f) return -1;
    return ((z - -10000.0f) * 10000.0f) / 58000.0f;
}

/* func_00f3b118 with its first argument unused, a matrix always given, and the object's record known */
static __inline__ void wo_add(s32 kind, s32 id, WoK *k, WoQ *q, WM m, const f32 *u) {
    WoS *s = &wm_D_00FDFFD8[wm_D_00F9A534], *o;
    u8 *info = (u8 *)q, *c;
    WM v, r;
    s->a = kind;
    s->id = id;
    s->obj = k;
    s->info = info;
    s->a14 = 0;
    wm_st(s->m0, m);
    v = wm_mul(wm_ld(wm_D_00F85200), m);
    wm_st(s->m2, wm_mul(wm_ld(wm_D_00F85180), v));
    { /* func_001bf048: the matrix's 3x3 alone */
        static const f32 e3[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        r.r[0] = wv_w0(m.r[0]);
        r.r[1] = wv_w0(m.r[1]);
        r.r[2] = wv_w0(m.r[2]);
        r.r[3] = wv_ld(e3);
        wm_st(s->m1, wm_mul(wm_ld(wm_D_00F864C0->m1), r));
    }
    if (wo_mut) ((u32 *)s->m1)[5] ^= 1;
    s->zone = wo_zone(s->m0[3][2]);
    o = wo_last(id);
    if (o != 0) {
        s->v1[0] = s->m0[3][0] - o->m0[3][0];
        s->v1[1] = s->m0[3][1] - o->m0[3][1];
        s->v1[2] = s->m0[3][2] - o->m0[3][2];
    } else {
        s->v1[0] = 0.0f;
        s->v1[1] = 0.0f;
        s->v1[2] = 0.0f;
    }
    s->v1[3] = 1.0f;
    if (u != 0) __builtin_memcpy(s->v0, u, 16);
    c = &wm_D_00FDF7D8[id & 0x7FF];
    if (*c < 4) (*c)++;
    if (info != 0 && *info != 0xFF) { /* func_00f64c38 */
        u8 *md = *(u8 **)(*(u8 **)((u8 *)wm_D_00F87020 + 0x14) + *info * 8);
        s->mdl = md;
        s->dist = *(f32 *)(md + 0xC8);
    } else {
        s->mdl = 0;
        s->dist = 0;
    }
    wm_D_00F9A534++;
    kh1_ovr_wo_n[3]++;
}

/* rows 0-2 of unit x RotX x RotY x RotZ (wmpose.c, wp_rot: the derivation and why the + 0.0f) */
static __inline__ void wo_rot(f32 (*t)[4], f32 rx, f32 ry, f32 rz) {
    f32 cx, sx, cy, sy, cz, sz, nsz, sx1, b[3][3];
    s32 i;
    ovr_cossin(rx, &cx, &sx);
    ovr_cossin(ry, &cy, &sy);
    ovr_cossin(rz, &cz, &sz);
    nsz = -sz;
    sx1 = sx + 0.0f;
    b[0][0] = cy;
    b[0][1] = 0.0f;
    b[0][2] = -sy + 0.0f;
    b[1][0] = sx1 * sy + 0.0f;
    b[1][1] = cx;
    b[1][2] = sx1 * cy + 0.0f;
    b[2][0] = cx * sy + 0.0f;
    b[2][1] = -sx + 0.0f;
    b[2][2] = cx * cy + 0.0f;
    for (i = 0; i < 3; i++) {
        t[i][0] = b[i][0] * cz + b[i][1] * nsz + 0.0f;
        t[i][1] = b[i][0] * sz + b[i][1] * cz + 0.0f;
        t[i][2] = b[i][2];
        t[i][3] = 0.0f;
    }
}

/* the course curve (func_00f62ea0 / func_00f62c98): the segment of t, or the key at exactly t */
typedef struct { f32 t, s, pad[2], tan[4], pos[4]; } WoKey;
typedef struct { u8 pad[8]; s32 n; WoKey *k; } WoCurve;
typedef char wo_size_key[sizeof(WoKey) == 48 ? 1 : -1];
typedef struct { const WoKey *at; WM m; f32 u; } WoSeg;
static __inline__ void wo_seg(WoSeg *g, const WoCurve *c, f32 t) {
    const WoKey *k = c->k, *a, *b;
    s32 i, n = c->n;
    g->at = 0;
    for (i = 0; i < n; i++) {
        if (t == k[i].t) {
            g->at = &k[i];
            return;
        }
        if (t < k[i].t) break;
    }
    if (i >= n) i = n - 1;
    if (i <= 0) i = 1;
    a = &k[i - 1];
    b = &k[i];
    g->m.r[0] = wv_ld(a->pos);
    g->m.r[1] = wv_ld(b->pos);
    g->m.r[2] = wv_scale(wv_ld(a->tan), a->s);
    g->m.r[3] = wv_scale(wv_ld(b->tan), b->s);
    g->u = (t - a->t) / (b->t - a->t);
}
static __inline__ WV wo_point(const WoSeg *g) {
    f32 h[4] __attribute__((aligned(16))), u = g->u, u2, u3;
    if (g->at) return wv_w1(wv_ld(g->at->pos));
    u2 = u * u;
    u3 = u2 * u;
    h[0] = 2 * u3 - 3 * u2 + 1.0f;
    h[1] = -2 * u3 + 3 * u2;
    h[2] = u3 - 2 * u2 + u;
    h[3] = u3 - u2;
    return wv_w1(wm_row(g->m, wv_ld(h)));
}
static __inline__ void wo_tangent(const WoSeg *g, f32 *out) {
    f32 h[4] __attribute__((aligned(16))), u = g->u, uu;
    if (g->at)
        __builtin_memcpy(out, g->at->tan, 12);
    else {
        uu = u * u;
        h[0] = uu * 6.0f - u * 6.0f;
        h[1] = uu * -6.0f + u * 6.0f;
        h[2] = uu * 3.0f - u * 4.0f + 1.0f;
        h[3] = uu * 3.0f - (u + u);
        wv_st(out, wm_row(g->m, wv_ld(h)));
    }
    PlatVu0Normalize3(out, out);
}
#ifndef KH1_VITA
static void wo_curve_check(const WoCurve *c, f32 t, WV *p, f32 *w);
#endif
/* the point (w 1) and the unit tangent (w 0) at t */
static __inline__ WV wo_curve(const WoCurve *c, f32 t, f32 *w) {
    WoSeg g;
    WV p;
    wo_seg(&g, c, t);
    p = wo_point(&g);
    wo_tangent(&g, w);
    if (wo_mut) ((u32 *)w)[0] ^= 1;
#ifndef KH1_VITA
    wo_curve_check(c, t, &p, w);
#endif
    return p;
}

/* func_00f37028 */
static void wo_effect(f32 (*d)[4], const WoK *k) {
    static f32 ry[4][4] __attribute__((aligned(16)));
    static int ry_ok;
    f32 r[4][4] __attribute__((aligned(16))), v[4] __attribute__((aligned(16)));
    static const f32 z[4] __attribute__((aligned(16))) = { 0.0f, 0.0f, 0.0f, 0.0f };
    WoSeg g;
    if (!ry_ok) { /* unit x RotY(3.141592503): (c, 0, p(-s), 0) (0, 1, 0, 0) (p(s), 0, c, 0) (0, 0, 0, 1) */
        f32 c, s;
        ovr_cossin(3.141592503f, &c, &s);
        ry[0][0] = c;
        ry[0][2] = -s + 0.0f;
        ry[1][1] = 1.0f;
        ry[2][0] = s + 0.0f;
        ry[2][2] = c;
        ry[3][3] = 1.0f;
        ry_ok = 1;
    }
    wo_seg(&g, (const WoCurve *)wm_D_00F864C0->s.id, k->f0);
    wv_st(v, wm_row(wm_ld(wm_D_00F864C0->m0), wv_w1(wv_add(wo_point(&g), wv_ld(z)))));
    wo_rot(r, -k->f20, -k->f24, k->f28);
    r[3][0] = (k->f8 + v[0]) + 0.0f;
    r[3][1] = (v[1] - k->f12) + 0.0f;
    r[3][2] = (v[2] - k->f16) + 0.0f;
    r[3][3] = 1.0f;
    wm_st(d, wm_mul(wm_ld(r), wm_ld(ry)));
    if (wo_mut) ((u32 *)d)[5] ^= 1;
}

static void wo_pass(void) {
    f32 v[4] __attribute__((aligned(16))), w[4] __attribute__((aligned(16)));
    f32 u[4] __attribute__((aligned(16)));
    f32 b[4][4] __attribute__((aligned(16))), t[4][4] __attribute__((aligned(16)));
    WoCourse *cr = (WoCourse *)wm_D_00F864C0->s.id;
    s32 i, n = wm_00f43d88(wm_D_00F864C0->s.id);
    /* nothing below changes these (func_00f35398 / func_00f41410 set flags of their own) */
    f32 lo = (f32)wm_D_00F9B2D4, hi = (f32)wm_D_00F9B2D8;
    s32 dir = wm_D_00F864C0->s.dir;
    f32 val = wm_D_00F864C0->s.val;
    static const f32 zero[4] __attribute__((aligned(16))) = { 0.0f, 0.0f, 0.0f, 0.0f };
    const int curve = OVR_ON(OVR_WMCURVE);
    wo_have = 0;
    if (wm_D_00F9B2B8 >= 2) n = 0; /* (func_00f3f260 gives no object then) */
    for (i = 0; i < n; i++) {
        WoK *k = &cr->k[i];
        WoQ *q = 0;
        s32 kind, h2 = 0, vis;
        f32 d, z;
        WM bm, cm, tm, m;
        WV r3;
        __builtin_prefetch(k + 6);
        if (k->f0 < lo) continue;
        if (hi < k->f0) continue;
        kind = k->kind;
        if ((kind == 2 || kind == 3) && k->h32 != 0xFFFF && cr->q[k->h32].h2 == 0) continue; /* func_00f37170 */
        if (k->flag & 1) continue;
        if (kind == 2 || kind == 3) {
            q = &cr->q[k->h32];
            h2 = q->h2;
        }
        if (q && h2 == 2 && wm_00f3b370() == 1) {
            wo_add(kind, i, k, q, wm_ld(wm_D_00F9A540), 0);
            continue;
        }
        d = k->f0 - val;
        if (dir) d = -d;
        if (kind == 1 && -1000.0f < d && d < 1000.0f) d = 0.0f;
        if (!(-200.0f < d)) continue;
        if (!(d < 1000.0f)) continue;
        if (kind > 3) continue; /* (the game makes a matrix and uses it for nothing) */
        if (q) {
            if (k->h32 == 0xFFFF) continue;
            t[3][0] = k->f8 + 0.0f;
            t[3][1] = k->f12 + 0.0f;
            t[3][2] = k->f16 + 0.0f;
        } else {
            t[3][0] = k->f40 + 0.0f;
            t[3][1] = k->f44 + 0.0f;
            t[3][2] = k->f48 + 0.0f;
        }
        t[3][3] = 1.0f;
        if (curve) {
            WV p = wo_curve((const WoCurve *)cr, k->f0, w);
            func_001becb8(b, w, 1);
            bm = wm_ld(b);
            bm.r[3] = wv_w1(wv_add(p, wv_ld(zero)));
        } else {
            wm_00f62ea0(k->f0, v, wm_D_00F864C0->s.id);
            wm_00f62c98(w, 1, wm_D_00F864C0->s.id, k->f0);
            func_001becb8(b, w, 1);
            b[3][0] = v[0] + 0.0f;
            b[3][1] = v[1] + 0.0f;
            b[3][2] = v[2] + 0.0f;
            bm = wm_ld(b);
        }
        cm = wm_ld(wm_D_00F864C0->m0);
        r3 = wm_row(cm, wm_row(bm, wv_ld(t[3])));
        wv_st(v, r3);
        z = v[2];
        vis = wo_zone(z) >= 0;
        kh1_ovr_wo_n[1]++;
        if (q) {
            if ((u16)(h2 - 3) < 2 && wm_D_00F85098 != 0) continue;
            if (h2 == 2) {
                if (wm_00f3b370()) continue;
            } else if (!vis) {
                kh1_ovr_wo_n[2]++;
                continue;
            }
            if (dir != 0 && h2 != 0) {
                f32 y[4][4] __attribute__((aligned(16)));
                sceVu0UnitMatrix(y);
                sceVu0RotMatrixY(y, y, 3.1415927f);
                sceVu0RotMatrixX(y, y, k->f20);
                sceVu0RotMatrixY(y, y, k->f24);
                sceVu0RotMatrixZ(y, y, k->f28);
                __builtin_memcpy(t, y, 48);
                kh1_ovr_wo_n[4]++;
            } else
                wo_rot(t, k->f20, k->f24, k->f28);
        } else {
            __builtin_memset(t, 0, 48);
            t[0][0] = t[1][1] = t[2][2] = 1.0f;
        }
        tm = wm_ld(t);
        m.r[0] = wm_row(cm, wm_row(bm, tm.r[0]));
        m.r[1] = wm_row(cm, wm_row(bm, tm.r[1]));
        m.r[2] = wm_row(cm, wm_row(bm, tm.r[2]));
        m.r[3] = r3;
        if (kind == 0)
            wo_add(0, i, k, 0, m, 0);
        else if (kind == 1) {
            u[0] = k->f52;
            u[1] = k->f56;
            u[2] = k->f60;
            u[3] = 0.0f;
            wo_add(1, i, k, 0, m, u);
        } else {
            f32 (*o)[4];
            if (h2 == 2) {
                m = wm_mul(m, wm_ld(wm_D_00F9A580));
                wv_st(v, m.r[3]);
                if (wm_D_00F8C23C == 0 && 0.0f < v[2]) {
                    if (v[2] < 16000.0f) wm_00f35398();
                    if (v[2] < 8000.0f) wm_00f41410(q->h6, i);
                }
                if (!vis) continue;
            }
            if (h2 == 1 && (o = wm_00f3bc48(i)) != 0) {
                m = wm_mul(m, wm_ld(&o[4]));
                wm_st(o, m);
            }
            wo_add(kind, i, k, q, m, 0);
        }
    }
    kh1_ovr_wo_n[0] += n > 0 ? (u32)n : 0;
    wm_00f3bde8();
}

/* ---- wm_00f29dc0 */
typedef struct { s32 x0; u8 *x4; s32 x8, xC, x10; } WoCtx;
extern WoCtx *wm_D_00F85160;
void wm_00f5df38(s32, s32, s32 *);
void wm_00f5de50(s32 *, s32);
void wm_00f5e6e0(s32 *);
u8 *wm_00f29698(s32 *, u8 *, u8 *, s32);
u8 *wm_00f29658(s32 *, u8 *, u8 *, s32);
u8 *wm_00f296d8(s32 *, u8 *, u8 *, s32);
u64 *wm_00f66b78(u64 *);
void wm_00f66b90(u64 *);
u64 *wm_00f66b20(s32);
s32 wm_00f66b38(u64 *);
s32 wm_00f667b8(s32, s32, s32);
void kh1c_wm_00f29dc0(s32, f32 (*)[4], f32 (*)[4], u8 *, f32, f32, s32);

/* the draft's cull and level of detail, from the view's z and the screen row; -1 for not drawn */
static __inline__ s32 wo_lod(f32 z, const f32 *m3, const u8 *obj, s32 flags) {
    f32 rad, d, rx, ry, sx, sy;
    if (flags & 1) return 2;
    if (wm_D_00F8C23C != 0) return 1;
    rad = *(const f32 *)(obj + 200);
    if (z < ((-rad) * 0.2f)) return -1;
    d = z - rad;
    if (1.0f < d) {
        d = 1.0f / d;
        rx = ((wm_D_00F85180[0][0] * rad) * d) + 260.0f;
        ry = ((wm_D_00F85180[1][1] * rad) * d) + 200.0f;
        d = 1.0f / z;
        sx = (m3[0] * d) - 2048.0f;
        sy = (m3[1] * d) - 2048.0f;
        if (sx < (-rx)) return -1;
        if (rx < sx) return -1;
        if (sy < (-ry)) return -1;
        if (ry < sy) return -1;
    }
    return z < (rad * 1.5f) ? 1 : 0;
}

/* the screen matrix (rows 0-2 only for a drawn object) and the level of detail */
static __inline__ s32 wo_view(f32 (*w)[4], const u8 *obj, s32 flags, f32 (*m)[4]) {
    WM vw = wm_ld(wm_D_00F85200), pj = wm_ld(wm_D_00F85180);
    f32 t3[4] __attribute__((aligned(16)));
    WV r = wm_row(vw, wv_ld(w[3]));
    s32 lod;
    wv_st(t3, r);
    wv_st(m[3], wm_row(pj, r));
    lod = wo_lod(t3[2], m[3], obj, flags);
    if (lod < 0) return lod;
    wv_st(m[0], wm_row(pj, wm_row(vw, wv_ld(w[0]))));
    wv_st(m[1], wm_row(pj, wm_row(vw, wv_ld(w[1]))));
    wv_st(m[2], wm_row(pj, wm_row(vw, wv_ld(w[2]))));
    if (wo_mut) ((u32 *)m)[0] ^= 1;
    return lod;
}

#ifndef KH1_VITA
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int wo_check = -1;
static u32 wo_checked, wo_differ, wo_skipped, wo_entries, wd_checked, wd_differ, wc_checked, wc_differ, wf_checked, wf_differ;
static void wo_report(void) {
    if (wo_check)
        printf("kh1-host: wmcheck: %u object passes compared (%u entries), %u differ, %u skipped (a new effect task); %u "
               "object draws compared, %u differ; %u curve points and tangents compared, %u differ; %u effect matrices "
               "compared, %u differ\n", wo_checked, wo_entries, wo_differ, wo_skipped, wd_checked, wd_differ, wc_checked,
               wc_differ, wf_checked, wf_differ);
    printf("kh1-host: wmobj (neon bit 14%s): %u objects walked, %u placed, %u of them unseen, %u entries, %u turned; "
           "%u draws, %u culled\n", OVR_ON(OVR_WMOBJ) ? "" : ", off", kh1_ovr_wo_n[0], kh1_ovr_wo_n[1],
           kh1_ovr_wo_n[2], kh1_ovr_wo_n[3], kh1_ovr_wo_n[4], kh1_ovr_wo_n[5], kh1_ovr_wo_n[6]);
}
static void wo_init(void) {
    if (wo_check < 0) {
        const char *e = getenv("KH1_HOST_WMCHECK");
        wo_check = e ? atoi(e) : 0;
        wo_mut = wo_check == 2;
        atexit(wo_report);
    }
}

/* everything a pass writes */
extern WoE wm_D_01067FE0[256];
extern s32 wm_D_00FBB5C0, wm_D_00F9B2C0, wm_D_00F9B2C4, wm_D_00F9B2C8;
typedef struct { WoS s[0x400]; WoE e[256]; u8 near[0x800]; s32 n, x[4]; } WoState;
static WoState wo_a, wo_b;
static void wo_keep(WoState *k) {
    memcpy(k->s, wm_D_00FDFFD8, sizeof k->s);
    memcpy(k->e, wm_D_01067FE0, sizeof k->e);
    memcpy(k->near, wm_D_00FDF7D8, sizeof k->near);
    k->n = wm_D_00F9A534;
    k->x[0] = wm_D_00FBB5C0, k->x[1] = wm_D_00F9B2C0, k->x[2] = wm_D_00F9B2C4, k->x[3] = wm_D_00F9B2C8;
}
static void wo_put(const WoState *k) {
    memcpy(wm_D_00FDFFD8, k->s, sizeof k->s);
    memcpy(wm_D_01067FE0, k->e, sizeof k->e);
    memcpy(wm_D_00FDF7D8, k->near, sizeof k->near);
    wm_D_00F9A534 = k->n;
    wm_D_00FBB5C0 = k->x[0], wm_D_00F9B2C0 = k->x[1], wm_D_00F9B2C4 = k->x[2], wm_D_00F9B2C8 = k->x[3];
}
static void wo_pass_check(void) {
    static WoState mine;
    s32 i, n0;
    const char *what = 0;
    wo_keep(&wo_a);
    n0 = wo_a.n;
    kh1c_wm_00f3be50();
    wo_keep(&wo_b);
    for (i = 0; i < 256; i++)
        if (wo_b.e[i].flags && (!wo_a.e[i].flags || (wo_a.e[i].flags & 4) || wo_a.e[i].id != wo_b.e[i].id)) {
            wo_skipped++;
            return;
        }
    wo_put(&wo_a);
    wo_pass();
    for (i = n0; i < wo_b.n && i < 0x400; i++)
        if (wo_b.s[i].a == 1) wm_D_00FDFFD8[i].v0[3] = wo_b.s[i].v0[3]; /* (never set by the game) */
    wo_keep(&mine);
    wo_checked++;
    wo_entries += wo_b.n - n0;
    if (mine.n != wo_b.n) what = "the entries' count";
    else if (memcmp(mine.e, wo_b.e, sizeof mine.e)) what = "the effects' places";
    else if (memcmp(mine.near, wo_b.near, sizeof mine.near)) what = "the near counts";
    else if (memcmp(mine.x, wo_b.x, sizeof mine.x)) what = "a flag";
    else if (memcmp(mine.s, wo_b.s, sizeof mine.s)) what = "an entry";
    if (what) {
        if (wo_differ++ < 4) {
            printf("kh1-host: wmcheck: an object pass differs: %s\n", what);
            for (i = 0; i < 0x400 * (s32)sizeof(WoS) / 4; i++)
                if (((u32 *)mine.s)[i] != ((u32 *)wo_b.s)[i]) {
                    printf("kh1-host: wmcheck: entry %d of %d, kind %d, word %d: %08x / game %08x\n", i / 68, wo_b.n,
                           wo_b.s[i / 68].a, i % 68, ((u32 *)mine.s)[i], ((u32 *)wo_b.s)[i]);
                    break;
                }
        }
        wo_put(&wo_b);
    }
}
static void wo_curve_check(const WoCurve *c, f32 t, WV *p, f32 *w) {
    f32 gp[4] __attribute__((aligned(16))), gw[4] __attribute__((aligned(16))), mp[4] __attribute__((aligned(16)));
    if (wo_check <= 0) return;
    wm_00f62ea0(t, gp, (s32)c);
    wm_00f62c98(gw, 1, (s32)c, t);
    wv_st(mp, *p);
    wc_checked++;
    if (memcmp(gp, mp, 16) || memcmp(gw, w, 16)) {
        if (wc_differ++ < 4)
            printf("kh1-host: wmcheck: a curve point differs at %g: %08x %08x %08x / game %08x %08x %08x, tangent %08x %08x "
                   "%08x / game %08x %08x %08x\n", t, ((u32 *)mp)[0], ((u32 *)mp)[1], ((u32 *)mp)[2], ((u32 *)gp)[0],
                   ((u32 *)gp)[1], ((u32 *)gp)[2], ((u32 *)w)[0], ((u32 *)w)[1], ((u32 *)w)[2], ((u32 *)gw)[0],
                   ((u32 *)gw)[1], ((u32 *)gw)[2]);
        *p = wv_ld(gp);
        memcpy(w, gw, 16);
    }
}
static void wo_effect_check(f32 (*d)[4], const WoK *k) {
    f32 g[4][4] __attribute__((aligned(16)));
    s32 i;
    kh1c_wm_00f37028(d, k);
    memcpy(g, d, 64);
    wo_effect(d, k);
    wf_checked++;
    if (memcmp(g, d, 64)) {
        if (wf_differ++ < 4) {
            printf("kh1-host: wmcheck: an effect's matrix differs:");
            for (i = 0; i < 16; i++)
                if (((u32 *)g)[i] != ((u32 *)d)[i]) printf(" [%d] %08x / game %08x", i, ((u32 *)d)[i], ((u32 *)g)[i]);
            printf("\n");
        }
        memcpy(d, g, 64);
    }
}
static void wo_view_check(f32 (*w)[4], const u8 *obj, s32 flags, f32 (*m)[4], s32 lod) {
    f32 t[4][4] __attribute__((aligned(16))), g[4][4] __attribute__((aligned(16)));
    s32 l;
    sceVu0MulMatrix(t, wm_D_00F85200, w);
    sceVu0MulMatrix(g, wm_D_00F85180, t);
    l = wo_lod(t[3][2], g[3], obj, flags);
    wd_checked++;
    if (l != lod || memcmp(g[3], m[3], 16) || (l >= 0 && memcmp(g, m, 64))) {
        if (wd_differ++ < 4) printf("kh1-host: wmcheck: an object draw differs (lod %d / game %d)\n", lod, l);
        if (l >= 0) memcpy(m, g, 64);
    }
}
#endif

static void wo_draw(s32 id, f32 (*w)[4], f32 (*b)[4], u8 *obj, f32 al, f32 sc, s32 flags) {
    f32 m[4][4] __attribute__((aligned(16)));
    WoCtx *cx;
    f32 *f;
    u64 *p;
    s32 q, s, lod = wo_view(w, obj, flags, m);
#ifndef KH1_VITA
    if (wo_check > 0) wo_view_check(w, obj, flags, m, lod);
#endif
    kh1_ovr_wo_n[5]++;
    if (lod < 0) {
        kh1_ovr_wo_n[6]++;
        return;
    }
    cx = wm_D_00F85160;
    wm_00f5df38(id, id + 1, &cx->x8);
    wm_00f5de50(&cx->x8, 0);
    __builtin_memcpy(cx->x4 + 144, m, 64);
    f = (f32 *)(cx->x4 + 16);
    if (flags & 2) {
        __builtin_memset(f, 0, 48);
        f[12] = 1.0f;
        f[13] = 1.0f;
        f[14] = 1.0f;
        f[15] = al;
    } else
        __builtin_memcpy(f, wm_D_00F872C0, 64);
    f[12] *= sc;
    f[13] *= sc;
    f[14] *= sc;
    ovr_mtxmul((f32 (*)[4])(cx->x4 + 80), wm_D_00F87280, b);
    f[15] = al;
    switch (lod) {
    case 0:
        cx->x4 = wm_00f29698(&cx->x8, cx->x4, obj, 0);
        break;
    default:
        cx->x4 = wm_00f29658(&cx->x8, cx->x4, obj, 0);
        break;
    case 2:
        p = (u64 *)wm_D_00F85160->x0;
        q = (s32)p;
        p = wm_00f66b78(wm_00f66b20(q));
        p[0] = 68;
        p[1] = 66;
        p[2] = 0x5010D;
        p[3] = 71;
        p[4] = 96;
        p[5] = 20;
        p[6] = 0;
        p[7] = 8;
        p += 8;
        wm_00f66b90(p);
        s = wm_00f66b38(p);
        wm_D_00F85160->x0 = (s32)p;
        cx->x8 = wm_00f667b8(cx->x8, q, s);
        cx->xC = wm_00f667b8(cx->xC, q, s);
        cx->x10 = wm_00f667b8(cx->x10, q, s);
        cx->x4 = wm_00f296d8(&cx->x8, cx->x4, obj, 0);
        break;
    }
    wm_00f5e6e0(&cx->x8);
}

void wm_00f3be50(void) {
#ifndef KH1_VITA
    wo_init();
    if (OVR_ON(OVR_WMOBJ)) kh1_ovr_cs_thread();
    if (wo_check > 0 && OVR_ON(OVR_WMOBJ)) {
        wo_pass_check();
        return;
    }
#endif
    OVR_DISPATCH(OVR_WMOBJ, wo_pass(), kh1c_wm_00f3be50());
}

void wm_00f29dc0(s32 id, f32 (*w)[4], f32 (*b)[4], u8 *obj, f32 al, f32 sc, s32 flags) {
#ifndef KH1_VITA
    wo_init();
#endif
    OVR_DISPATCH(OVR_WMOBJ, wo_draw(id, w, b, obj, al, sc, flags), kh1c_wm_00f29dc0(id, w, b, obj, al, sc, flags));
}

void wm_00f37028(f32 (*d)[4], const WoK *k) {
#ifndef KH1_VITA
    wo_init();
    if (OVR_ON(OVR_WMCURVE)) kh1_ovr_cs_thread();
    if (wo_check > 0 && OVR_ON(OVR_WMCURVE)) {
        wo_effect_check(d, k);
        return;
    }
#endif
    OVR_DISPATCH(OVR_WMCURVE, wo_effect(d, k), kh1c_wm_00f37028(d, k));
}
