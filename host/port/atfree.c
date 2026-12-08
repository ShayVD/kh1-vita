/* 2026-12-07 (natra-9): the alpha test that cannot fail (include/platform/atfree.h).  Not part of the PS2 build. */
#include "common.h"
#include "platform/atfree.h"
#include "platform/atest.h"
#include "platform/texfmt.h"
#include "platform/texfunc.h"

void *memset(void *, int, __SIZE_TYPE__);

int kh1_atfree_test(u32 atst, u32 aref, u32 amin, u32 amax) {
    u32 lo = amin ? amin - 1 : 0, hi = amax < 255 ? amax + 1 : 255;
    if (amin > amax) return 0;
    switch (atst & 7) {
    case KH1_ATST_ALWAYS: return 1;
    case KH1_ATST_NEVER: return 0;
    case KH1_ATST_LESS: return hi < aref;
    case KH1_ATST_LEQUAL: return hi <= aref;
    case KH1_ATST_EQUAL: return 0; /* (a range wider than one value fails somewhere) */
    case KH1_ATST_GEQUAL: return lo >= aref;
    case KH1_ATST_GREATER: return lo > aref;
    default: return aref < lo || aref > hi; /* NOTEQUAL */
    }
}

static u32 tf(const KH1ShaderKey *k, u32 t, u32 v) {
    u32 a;
    if (!k->tex || !k->tcc) return v;
    switch (k->tfx & 3) {
    case KH1_TFX_MODULATE: a = t * v >> 7; break;
    case KH1_TFX_HIGHLIGHT: a = t + v; break;
    default: a = t; break; /* DECAL, HIGHLIGHT2 */
    }
    return a > 255 ? 255 : a;
}

void kh1_atfree_frag(const KH1ShaderKey *k, u32 tmin, u32 tmax, u32 vmin, u32 vmax, u32 *amin, u32 *amax) {
    *amin = tf(k, tmin, vmin);
    *amax = tf(k, tmax, vmax);
}

/* a texture's summary: kind 1 indexed (mask: the indices its texels use), 2 alpha bytes (CT32: lo .. hi), 3 TEXA's cases
 * (bit 0 an STP 0 texel, bit 1 an STP 1 texel; CT24's are all STP 0) */
typedef struct {
    u32 hash, n, psm, tw, kind, lo, hi, mask[8];
} AtSum;
static AtSum at_memo[KH1_TEXCACHE_SLOTS];

static int summary(const KH1TexSlot *s, u32 psm, u32 tw, AtSum *o) {
    u32 fmt = kh1_texfmt_of(psm), i, n = s->n, pad = tw < 3; /* (rows padded to 8 texels with 0: a filter may reach them) */
    const u32 *t = s->tex;
    memset(o, 0, sizeof *o);
    if (!n || !t) return 0;
    o->hash = s->hash;
    o->n = n;
    o->psm = psm;
    o->tw = tw;
    switch (fmt) {
    case KH1_TEXFMT_P8:
    case KH1_TEXFMT_P4: {
        u32 m = fmt == KH1_TEXFMT_P8 ? 255 : 15;
        o->kind = 1;
        for (i = 0; i < n; i++) o->mask[(t[i] & m) >> 5] |= 1u << (t[i] & 31);
        if (pad) o->mask[0] |= 1;
        return 1;
    }
    case KH1_TEXFMT_RGBA8:
        if (psm == 0x01 || psm == 0x31) { /* CT24 / Z24: TEXA's A, no STP */
            o->kind = 3;
            o->lo = 1;
            return 1;
        }
        o->kind = 2;
        o->lo = pad ? 0 : 255;
        o->hi = 0;
        for (i = 0; i < n; i++) {
            u32 a = t[i] >> 24;
            if (a < o->lo) o->lo = a;
            if (a > o->hi) o->hi = a;
        }
        return 1;
    case KH1_TEXFMT_A1B5G5R5:
        o->kind = 3;
        o->lo = pad;
        for (i = 0; i < n && o->lo != 3; i++) o->lo |= t[i] & 0x8000 ? 2 : 1;
        return 1;
    }
    return 0;
}

static int range_of(const AtSum *m, const KH1ShaderKey *k, const u32 *pal, u32 npal, const KH1DrawUniforms *u, u32 *tmin,
                    u32 *tmax) {
    u32 i, lo = 255, hi = 0;
    if (m->kind == 1) {
        if (!pal || k->texa) return 0;
        for (i = 0; i < 256; i++)
            if (m->mask[i >> 5] >> (i & 31) & 1) {
                u32 a;
                if (i >= npal) return 0;
                a = pal[i] >> 24;
                if (a < lo) lo = a;
                if (a > hi) hi = a;
            }
    } else if (m->kind == 2) {
        if (k->texa) return 0;
        lo = m->lo;
        hi = m->hi;
    } else if (m->kind == 3) {
        if (!k->texa || !u) return 0;
        if (m->lo & 1) { /* STP 0 (and CT24): TA0, or 0 for black with AEM (a filtered texel may round to black) */
            if (u->ta0 < lo) lo = u->ta0;
            if (u->ta0 > hi) hi = u->ta0;
            if (u->aem) lo = 0;
        }
        if (m->lo & 2) {
            if (u->ta1 < lo) lo = u->ta1;
            if (u->ta1 > hi) hi = u->ta1;
            if (u->aem) lo = 0;
        }
    } else
        return 0;
    if (lo > hi) return 0;
    *tmin = lo;
    *tmax = hi;
    return 1;
}

int kh1_atfree_tex_fresh(const KH1TexSlot *s, u32 psm, u32 tw, const KH1ShaderKey *k, const u32 *pal, u32 npal,
                         const KH1DrawUniforms *u, u32 *tmin, u32 *tmax) {
    AtSum m;
    if (!s || !summary(s, psm, tw, &m)) return 0;
    return range_of(&m, k, pal, npal, u, tmin, tmax);
}

int kh1_atfree_tex(s32 slot, const KH1TexSlot *s, u32 psm, u32 tw, const KH1ShaderKey *k, const u32 *pal, u32 npal,
                   const KH1DrawUniforms *u, u32 *tmin, u32 *tmax) {
    AtSum *m;
    if (!s || slot < 0 || slot >= KH1_TEXCACHE_SLOTS || !s->n) return 0;
    m = &at_memo[slot];
    if (!m->kind || m->hash != s->hash || m->n != s->n || m->psm != psm || m->tw != tw)
        if (!summary(s, psm, tw, m)) return 0;
    return range_of(m, k, pal, npal, u, tmin, tmax);
}

void kh1_atfree_reset(void) { memset(at_memo, 0, sizeof at_memo); }
