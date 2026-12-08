#ifndef PLATFORM_ATFREE_H
#define PLATFORM_ATFREE_H

/* 2026-12-07 (natra-9, docs/native-renderer-a.md "The alpha test that cannot fail"; config atfree=, host
 * KH1_HOST_ATFREE): an alpha-tested draw (atest.h: one draw, KEEP, the shader's discard where the test fails) whose
 * fragments' alpha can never fail the test is drawn with no discard: every fragment passed anyway, so the same pixels are
 * written, and the SGX keeps its hidden-surface removal for it (0.0.261's gpuprobe: the map's discard was the GPU's
 * largest cost at Deep Jungle 5:5).  The fragment's alpha is the texture function's (shadergen.c, texfunc.h) of the
 * texel's alpha T and the vertex's V, both integers 0-255 on the 0x80 scale; each is bounded:
 *   T  over the texels the draw can sample: an indexed texture's palette entries at the indices its texels use, a CT32
 *      one's alpha bytes, CT24 / CT16's TEXA (TA0, TA1, 0 for a black texel with AEM); a filtered sample lies between
 *      the texels' alphas;
 *   V  over the vertices' alphas (an interpolated colour lies between them).
 * The texture function is monotonic in T and V, so its range is f(Tmin, Vmin) .. f(Tmax, Vmax); the test must pass over
 * that range widened by 1 on each side (a margin for the GPU's filtering and interpolation).  Not part of the PS2
 * build. */
#ifndef KH1_PS2
#include "platform/drawstate.h"
#include "platform/texcache.h"

/* 1 when an alpha of [amin, amax] (0-255, 0x80 = 1.0) widened by 1 always passes ATST against AREF */
int kh1_atfree_test(u32 atst, u32 aref, u32 amin, u32 amax);
/* the fragment alpha's range for the shader key k (tex, tcc, tfx) given the texel range [tmin, tmax] (ignored with no
 * texture) and the vertex range [vmin, vmax] */
void kh1_atfree_frag(const KH1ShaderKey *k, u32 tmin, u32 tmax, u32 vmin, u32 vmax, u32 *amin, u32 *amax);
/* the texel alpha's range of texture cache entry s (n texels of PSM psm, 2^tw wide) as the draw's shader key k samples
 * it, with palette pal (npal RGBA8 entries, alpha in bits 24-31; indexed only) and TEXA u (ta0, ta1, aem; CT24 / CT16
 * only): 1 and the range, 0 when not known.  The summary of the entry's texels (the indices used, the alpha bytes, or
 * which TEXA cases occur) is kept by its slot index and hash (kh1_atfree_tex's memo, 256 slots) */
int kh1_atfree_tex(s32 slot, const KH1TexSlot *s, u32 psm, u32 tw, const KH1ShaderKey *k, const u32 *pal, u32 npal,
                   const KH1DrawUniforms *u, u32 *tmin, u32 *tmax);
/* the same with no memo (check mode) */
int kh1_atfree_tex_fresh(const KH1TexSlot *s, u32 psm, u32 tw, const KH1ShaderKey *k, const u32 *pal, u32 npal,
                         const KH1DrawUniforms *u, u32 *tmin, u32 *tmax);
/* the memo emptied (a test's or a cache's new start) */
void kh1_atfree_reset(void);
#endif

#endif
