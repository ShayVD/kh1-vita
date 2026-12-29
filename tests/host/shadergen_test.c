/* The shaders as Cg source (host/port/shadergen.c, renderer-spec 4.13 "Session 127", vita-port-plan 5.1bo):
 * every generated shader read back by the CPU interpreter (kh1_shader_run, the same table of statement forms)
 * and run against the models it was written from, with made-up values (no game data): tests/port_selftest.sh
 * builds it with gcc -m32 when that works.
 *
 *   parse     every fragment variant of a sweep over KH1ShaderKey and the 7 vertex variants: each body line
 *             one of the forms, every form used
 *   texfunc   TFX 0-3 x TCC over a grid of texel and vertex colours: the shader's colour before the blend is
 *             kh1_texfunc's (texfunc.h: the GS's integer steps, so kh1_texfunc_shader's exact form)
 *   fog       C, F and FOGCOL grids: kh1_fog_gs
 *   blend     every ALPHA form blend.h does not FETCH, FIX 0x80 / 0x40, As up to 0xFF: the shader's 8-bit output
 *             through the fixed-function blend is kh1_blend_gpu's pixel
 *   atest     ATST x AFAIL x AREF, every alpha: each draw's discard is kh1_atest's compare (atest.h); DATE's
 *             set-up discards where kh1_atest_date_mark is 0
 *   texfmt    CT32, CT24, CT16, CT16S, T8, T4 under three TEXA values: the texel after the format's steps is
 *             kh1_texfmt_sample's, from the GPU's sample of kh1_texfmt_convert's upload
 *   sampler   REGION_CLAMP on U and V, point and bilinear: the shader's clamp, then the GPU's addressing and
 *             filter, is kh1_sampler_port's sample; ST / Q divided
 *   vertex    the 7 vertex shaders map a vertex.h vertex to clip space and pass its attributes on
 *   layout    (session 129) vertex.h's GXM attribute table against each generated vertex shader's inputs:
 *             names and order, components (floatN), offsets and sizes inside the 32-byte KH1GpuVert; two
 *             deliberate breaks of the table caught
 *   gxmattr   (session 130) the SceGxmVertexAttribute arrays and stream a port builds from that table, regIndex
 *             looked up by name in a stand-in for the compiled program (the Cg's input order); a program
 *             missing an input gives no table
 *   fetch     (session 128) the frame read: every FETCH form of the blend sweep on CT32 and CT24 frames is
 *             kh1_blend_gpu's pixel (the GS's formula on what the target holds), Ad read back for every
 *             stored byte, and FBMSK's per-bit merges (the shadow casters' 0x00000001 among them) are the
 *             GS's bits; the mask shapes with no float form are not generated
 *   date      (2026-12-29, #563) DATE in the draw's own shader: every stored alpha under DATM 0 / 1, and again with the
 *             inputs a few ULPs off; every FBMSK byte a state can have has a shader or the set-up
 *   fast      (0.0.97, docs/gpu-fill.md) the fast form (KH1ShaderKey.fast 1 / 2) against the exact one over random
 *             keys, colours, texels, fog and uniforms: the same discards (but for As within a step of AREF), each
 *             output byte within 8 of the exact shader's (under 2 % more than 2: a pre-scale
 *             of 2 x As doubles the colour's own step); ST / Q read by tex2Dproj; A1B5G5R5, TEXA and a frame
 *             read keep the exact form */
#include "common.h"
#include "platform/shadergen.h"
#include "platform/natobj.h" /* (KH1_NATOBJ_FMARK) */
#include "platform/texfunc.h"
#include "platform/fog.h"
#include "platform/blend.h"
#include "platform/atest.h"
#include "platform/texfmt.h"
#include "platform/sampler.h"
#include "platform/vertex.h"
#include "platform/natdraw.h"

int printf(const char *, ...);
void *memset(void *, int, __SIZE_TYPE__);
void *memcpy(void *, const void *, __SIZE_TYPE__);

static int fails, checks;
#define CHECK(name, cond) do { checks++; if (!(cond)) { printf("shadergen_test: %s\n", name); fails++; } } while (0)

static char text[KH1_SHADER_TEXT];
static KH1ShaderRun run;
static u32 nfrag, nnot, maxlen, bad_texts;

static void set4(f32 *v, f32 a, f32 b, f32 c, f32 d) { v[0] = a; v[1] = b; v[2] = c; v[3] = d; }
static void unorm4(f32 *v, u32 c) { set4(v, (c & 0xFF) / 255.0f, (c >> 8 & 0xFF) / 255.0f, (c >> 16 & 0xFF) / 255.0f, (c >> 24) / 255.0f); }
static u32 reg8(const f32 *v) { /* a register in the GS's units as RGBA8 */
    u32 i, o = 0;
    for (i = 0; i < 4; i++) o |= (u32)(v[i] < 0 ? 0 : v[i] > 255 ? 255 : (s32)v[i]) << i * 8;
    return o;
}
static u32 out8(const f32 *v) { /* the colour output as the target's UNORM8 write rounds it */
    u32 i, o = 0;
    for (i = 0; i < 4; i++) o |= (u32)(v[i] <= 0 ? 0 : v[i] >= 1 ? 255 : (s32)(v[i] * 255.0f + 0.5f)) << i * 8;
    return o;
}
static void uniforms(const KH1DrawState *d) {
    f32 u[16];
    kh1_shader_uniforms(d, u);
    memcpy(run.v[KH1_SV_UA], u, sizeof u);
}

/* the shader for a key, generated and counted; 0 when not generated */
static int find_str(const char *h, const char *n) {
    u32 i, j;
    for (i = 0; h[i]; i++) {
        for (j = 0; n[j] && h[i + j] == n[j]; j++) {}
        if (!n[j]) return 1;
    }
    return 0;
}

static const char *frag(const KH1ShaderKey *k) {
    u32 n = kh1_shader_frag_cg(k, text, sizeof text);
    if (!n) return 0;
    if (n > maxlen) maxlen = n;
    return text;
}

static void exec(const char *t) {
    kh1_shader_run(t, &run);
    if (run.bad && !bad_texts++) printf("shadergen_test: line %u not read back:\n%s", run.bad_line, t);
}

/* ---- the texture the GPU samples (tex2D's callback) ---- */
static u32 cur_texel; /* a 1 x 1 texture's texel (texfunc, blend) */
static void tex_one(void *ctx, f32 s, f32 t, f32 out[4]) { (void)ctx; (void)s; (void)t; unorm4(out, cur_texel); }

static KH1ShaderKey key0(void) {
    KH1ShaderKey k;
    memset(&k, 0, sizeof k);
    k.pre_a = 2; /* no pre-scale: Cs */
    k.pre_d = 3;
    return k;
}

/* ---- parse: a sweep of keys ---- */
static void parse(void) {
    static const u8 fmts[] = { KH1_TEXFMT_RGBA8, KH1_TEXFMT_A1B5G5R5, KH1_TEXFMT_P8, KH1_TEXFMT_P4 };
    KH1ShaderKey k;
    u32 i, j, n = 0, ok = 1, f, nf;
    const char **forms;
    const u32 *uses;
    for (j = 0; j < 3 * 4096; j++) { /* 0.0.97: the exact form, then the fast form 1 and 2 */
        i = j & 4095;
        k = key0();
        k.fast = (u8)(j >> 12);
        k.tex = i & 1 ? fmts[i >> 1 & 3] : 0;
        k.texa = k.tex == KH1_TEXFMT_RGBA8 || k.tex == KH1_TEXFMT_A1B5G5R5 ? i >> 3 & 1 : 0;
        k.tfx = i >> 4 & 3;
        k.tcc = i >> 6 & 1;
        k.fst = i >> 7 & 1;
        k.fog = i >> 8 & 1;
        k.discard = (u8)(i >> 9 & 3) % 3;
        k.atst = (u8)((i * 7) & 7);
        if (i >> 11 & 1) { k.pre_a = (u8)(1 + (i >> 1) % 3); k.pre_d = (u8)(1 + (i >> 4) % 4); k.pre_floor = (u8)(i % 3); k.csel = (i >> 5 & 1) ? 2 : 0; }
        k.su = (i >> 2 & 1) ? KH1_SHADER_CLAMP : 0;
        k.sv = (i >> 10 & 1) ? KH1_SHADER_CLAMP : 0;
        if (!frag(&k)) { nnot++; continue; }
        nfrag++;
        memset(&run, 0, sizeof run);
        run.tex = tex_one;
        exec(text);
        if (run.bad) ok = 0;
        n++;
    }
    for (i = 0; i < 2; i++) {
        k = key0();
        k.setup = 1;
        k.datm = (u8)i;
        k.discard = KH1_DISCARD_FAIL;
        if (frag(&k)) { memset(&run, 0, sizeof run); run.tex = tex_one; exec(text); if (run.bad) ok = 0; }
    }
    for (i = 0; i < 2; i++) { /* 2026-12-29: DATE in a frame read's own shader (#563) */
        k = key0();
        k.fetch = 2;
        k.datm = i ? KH1_DATE_ONE : KH1_DATE_ZERO;
        CHECK("parse: DATE in the draw generates (a frame read, a discard)", frag(&k) && find_str(text, "FRAGCOLOR") && find_str(text, "clip"));
        memset(&run, 0, sizeof run);
        exec(text);
        if (run.bad) ok = 0;
    }
    k = key0(); /* session 129: DATE's clear (stencil only) */
    k.setup = 2;
    CHECK("parse: DATE's clear generates (no discard, no sample)", frag(&k) && !find_str(text, "clip") && !find_str(text, "tex2D"));
    memset(&run, 0, sizeof run);
    exec(text);
    if (run.bad) ok = 0;
    k = key0();
    k.fetch = 1;
    k.fpsm = 2;
    CHECK("parse: a FETCH key on a CT16 frame is not generated", !frag(&k));
    k = key0();
    k.tex = KH1_TEXFMT_RGBA8;
    k.su = KH1_SHADER_TAPS;
    CHECK("parse: a TAPS key is generated (session 137v)", frag(&k) && find_str(text, "u_c.z"));
    CHECK("parse: the TAPS key declares u_c (session 137v: Vita3K's compiler refused it undeclared)", find_str(text, "uniform float4 u_c"));
    for (i = 0; i < KH1_VERT_VARIANTS; i++) {
        /* (0.0.42: a lit one reads 12 rows; #153: a map one with a colour 24, KH1_NAT_MAP_SC's) */
        static const f32 um[96] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        u32 len = kh1_shader_vert_cg(i, text, sizeof text);
        if (i == KH1_VERT_PPP) { /* (2026-11-17: written whole, not in the forms; b3870mesh.c's gpu_ref is its C) */
            if (!len) ok = 0;
            continue;
        }
        memset(&run, 0, sizeof run);
        run.um = um;
        run.um_rows = 24;
        exec(text);
        if (!len || run.bad) ok = 0;
    }
    printf("shadergen_test: parse: %u fragment variants generated (%u not), at most %u bytes; %u vertex variants\n", n, nnot,
           maxlen, KH1_VERT_VARIANTS);
    CHECK("parse: every generated line is one of the forms", ok && !bad_texts);
    nf = kh1_shader_forms(&forms, &uses);
    for (f = 0; f < nf; f++)
        if (!uses[f]) { printf("shadergen_test: form \"%s\" unused\n", forms[f]); ok = 0; }
    CHECK("parse: every form is used", ok);
    /* one of each, for the record */
    k = key0();
    k.tex = KH1_TEXFMT_A1B5G5R5;
    k.texa = 1;
    k.fst = 1;
    k.tcc = 1;
    k.fog = 1;
    k.discard = KH1_DISCARD_FAIL;
    k.atst = KH1_ATST_GREATER;
    k.pre_a = 1;
    k.pre_d = 3;
    k.pre_floor = 1;
    printf("%s", frag(&k) ? text : "?\n");
}

/* ---- texfunc ---- */
static const u32 vals[] = { 0x00, 0x01, 0x02, 0x3F, 0x40, 0x7F, 0x80, 0x81, 0xC0, 0xFE, 0xFF };
#define NV (sizeof vals / sizeof vals[0])

static void texfunc(void) {
    KH1ShaderKey k;
    u32 tfx, tcc, i, j, bad = 0, n = 0;
    for (tfx = 0; tfx < 4; tfx++)
        for (tcc = 0; tcc < 2; tcc++) {
            k = key0();
            k.tex = KH1_TEXFMT_RGBA8;
            k.fst = 1;
            k.tfx = (u8)tfx;
            k.tcc = (u8)tcc;
            frag(&k);
            for (i = 0; i < NV * NV; i++)
                for (j = 0; j < NV; j++) {
                    u32 ct = vals[i % NV] | vals[i / NV] << 8 | vals[j] << 16 | vals[(i + j) % NV] << 24;
                    u32 cv = vals[j] | vals[i % NV] << 8 | vals[(i * 3 + j) % NV] << 16 | vals[i / NV] << 24, want, got;
                    memset(&run, 0, sizeof run);
                    run.tex = tex_one;
                    cur_texel = ct;
                    unorm4(run.v[KH1_SV_COL], cv);
                    set4(run.v[KH1_SV_TC], 0.5f, 0.5f, 1.0f, 1.0f);
                    exec(text);
                    want = kh1_texfunc(tfx, tcc, ct, cv);
                    got = reg8(run.v[KH1_SV_R4]);
                    n++;
                    if (got != want || kh1_texfunc_shader(tfx, tcc, ct, cv, 1) != want) {
                        if (!bad++) printf("shadergen_test: texfunc %u/%u ct %08x cv %08x: model %08x, shader %08x\n", tfx, tcc,
                                           ct, cv, want, got);
                    }
                }
        }
    printf("shadergen_test: texfunc: %u cases\n", n);
    CHECK("texfunc: the generated shader is kh1_texfunc's for TFX 0-3 x TCC", !bad);
}

/* 2026-12-29 (#564, drawstate.h KH1_TCC_TGT): the texture is a target, whose alpha keeps the GS's 0x80 as 255 (blend.h): the
 * shader takes At = kh1_blend_load_alpha of it.  Every stored alpha, every TFX, the exact form and both fast ones: As is the
 * texture function's of that At, and the alpha test cuts on it */
static void tgttexel(void) {
    KH1ShaderKey k;
    u32 tfx, f, a8, i, j, bad = 0, n = 0, twice = 0;
    for (tfx = 0; tfx < 4; tfx++)
        for (f = 0; f < 3; f++) {
            k = key0();
            k.tex = KH1_TEXFMT_RGBA8;
            k.fst = 1;
            k.tfx = (u8)tfx;
            k.tcc = KH1_TCC_TGT;
            k.fast = (u8)f;
            k.discard = KH1_DISCARD_FAIL;
            k.atst = KH1_ATST_GREATER;
            CHECK("target's texel: generated", frag(&k) != 0);
            for (a8 = 0; a8 < 256; a8++)
                for (i = 0; i < NV; i++)
                    for (j = 0; j < 3; j++) {
                        static const u32 aref[3] = { 0, 4, 0x7F };
                        u32 ct = 0x305070u | a8 << 24, cv = 0x808080u | vals[i] << 24, want, as, got;
                        memset(&run, 0, sizeof run);
                        run.tex = tex_one;
                        cur_texel = ct;
                        unorm4(run.v[KH1_SV_COL], cv);
                        set4(run.v[KH1_SV_TC], 0.5f, 0.5f, 1.0f, 1.0f);
                        run.v[KH1_SV_UA][0] = (f32)aref[j];
                        exec(text);
                        want = kh1_texfunc(tfx, 1, (ct & 0xFFFFFF) | kh1_blend_load_alpha(a8) << 24, cv);
                        as = want >> 24;
                        n++;
                        if (run.discarded != !kh1_atest(KH1_ATST_GREATER, as, aref[j])) {
                            if (!bad++) printf("shadergen_test: target's texel tfx %u fast %u a8 %02x cv %08x aref %02x: As %02x, discarded %d\n",
                                               tfx, f, a8, cv, aref[j], as, run.discarded);
                            continue;
                        }
                        if (run.discarded) continue;
                        /* the alpha written: min(As, 0x80) on the 0x80 scale (the fast form floors neither At nor As: at Av up
                         * to 0xFF within two steps of As, four of the byte; without the read back it is up to twice As off) */
                        got = out8(run.v[KH1_SV_OCOLOR]) >> 24;
                        if (f ? got + 4 < kh1_blend_store_alpha(as) || got > kh1_blend_store_alpha(as) + 4 : got != kh1_blend_store_alpha(as)) {
                            if (!bad++) printf("shadergen_test: target's texel tfx %u fast %u a8 %02x cv %08x: As %02x stored %02x, shader %02x\n",
                                               tfx, f, a8, cv, as, kh1_blend_store_alpha(as), got);
                        }
                    }
        }
    printf("shadergen_test: a target's texel: %u cases\n", n);
    CHECK("target's texel: At is the stored alpha read back from the 0x80 scale, in every form", !bad && n);
    /* the Gummi ship's talking heads (wm.x func_00f7c2e8): ALPHA 0x88, Cs x As, an opaque texel under the vertex's 0x80: the
     * colour itself.  With the texel's alpha as it is stored (0xFF) it comes out twice as bright */
    for (i = 0; i < 2; i++) {
        KH1DrawRegs r;
        KH1DrawState ds;
        memset(&r, 0, sizeof r);
        r.prim = 0x156; /* SPRITE | TME | ABE | FST */
        r.alpha_lo = 0x88;
        r.tex0_lo = 0x2E00 | 2 << 14 | 7u << 26 | 3u << 30;
        r.tex0_hi = 1 | 1 << 2; /* TH 7, TCC, MODULATE */
        r.zbuf_hi = 1;
        kh1_drawstate_of(&r, &ds);
        k = ds.pipe[0].shader;
        if (!i) k.tcc = KH1_TCC_TGT;
        frag(&k);
        memset(&run, 0, sizeof run);
        uniforms(&ds);
        run.tex = tex_one;
        cur_texel = 0xFF605040u;
        unorm4(run.v[KH1_SV_COL], 0x80808080u);
        set4(run.v[KH1_SV_TC], 0.5f, 0.5f, 1.0f, 1.0f);
        exec(text);
        if (!i) CHECK("the talking heads: a target's opaque texel is drawn in its own colour", out8(run.v[KH1_SV_OCOLOR]) == 0xFF605040u);
        else twice = out8(run.v[KH1_SV_OCOLOR]);
    }
    CHECK("the talking heads: with the alpha as stored it was twice as bright (the bug)", (twice & 0xFFFFFF) == 0xBF9F7Fu);
}

/* ---- fog ---- */
static void fog(void) {
    KH1ShaderKey k = key0();
    u32 c, f, fc, bad = 0, n = 0;
    k.fog = 1;
    frag(&k);
    for (c = 0; c < NV * NV; c++)
        for (f = 0; f < 256; f += 3)
            for (fc = 0; fc < NV; fc += 2) {
                u32 col = vals[c % NV] | vals[c / NV] << 8 | vals[(c + 3) % NV] << 16 | 0x80u << 24;
                u32 fogcol = vals[fc] | vals[(fc + 5) % NV] << 8 | vals[NV - 1 - fc] << 16, want, got;
                memset(&run, 0, sizeof run);
                unorm4(run.v[KH1_SV_COL], col);
                run.v[KH1_SV_FOG][0] = f / 255.0f;
                set4(run.v[KH1_SV_UB], 0.0f, (f32)(fogcol & 0xFF), (f32)(fogcol >> 8 & 0xFF), (f32)(fogcol >> 16));
                exec(text);
                want = kh1_fog_gs(col, f, fogcol);
                got = reg8(run.v[KH1_SV_R4]);
                n++;
                if (got != want && !bad++)
                    printf("shadergen_test: fog c %08x f %02x fogcol %06x: model %08x, shader %08x\n", col, f, fogcol, want, got);
            }
    printf("shadergen_test: fog: %u cases\n", n);
    CHECK("fog: the generated shader is kh1_fog_gs's", !bad);
}

/* ---- blend: the shader's output through the GPU's fixed-function blend ---- */
static f32 factor(u32 f, u32 sa8, u32 da8) {
    switch (f) {
    case KH1_BF_ZERO: return 0.0f;
    case KH1_BF_ONE: return 1.0f;
    case KH1_BF_SRC_ALPHA: return sa8 / 255.0f;
    case KH1_BF_ONE_MINUS_SRC_ALPHA: return 1.0f - sa8 / 255.0f;
    case KH1_BF_DST_ALPHA: return da8 / 255.0f;
    }
    return 1.0f - da8 / 255.0f;
}

static u32 fixed_function(const KH1BlendState *st, u32 src, u32 dst) {
    u32 i, out = 0, mask = 0;
    f32 f = factor(st->fd, src >> 24, dst >> 24), r;
    for (i = 0; i < 24; i += 8) {
        s32 s = (s32)(src >> i & 0xFF);
        if (!st->enable) { out |= (u32)s << i; continue; }
        r = (f32)(dst >> i & 0xFF) * f;
        r = st->eq == KH1_BEQ_ADD ? s + r : st->eq == KH1_BEQ_SUBTRACT ? s - r : r - s;
        out |= (u32)(r <= 0.0f ? 0 : r >= 255.0f ? 255 : (s32)(r + 0.5f)) << i;
    }
    out |= src & 0xFF000000u;
    for (i = 0; i < 4; i++)
        if (st->mask >> i & 1) mask |= 0xFFu << i * 8;
    return (out & mask) | (dst & ~mask);
}

static void blend(void) {
    static const u32 as[] = { 0x00, 0x01, 0x40, 0x7F, 0x80, 0x81, 0x90, 0xFF };
    static const u32 fix[] = { 0x80, 0x40, 0x00 };
    u32 a, b, c, d, fi, i, j, forms = 0, fetch = 0, bad = 0, n = 0;
    for (a = 0; a < 3; a++)
        for (b = 0; b < 3; b++)
            for (c = 0; c < 3; c++)
                for (d = 0; d < 3; d++)
                    for (fi = 0; fi < 3; fi++) {
                        KH1DrawRegs r;
                        KH1DrawState ds;
                        memset(&r, 0, sizeof r);
                        r.prim = 0x46; /* SPRITE | ABE, flat */
                        r.alpha_lo = a | b << 2 | c << 4 | d << 6;
                        r.alpha_hi = fix[fi];
                        r.zbuf_hi = 1;
                        kh1_drawstate_of(&r, &ds);
                        if (!ds.n) continue;
                        if (ds.pipe[0].shader.fetch) { fetch++; continue; } /* the frame read: fetch() */
                        if (!frag(&ds.pipe[0].shader)) { bad++; continue; }
                        forms++;
                        uniforms(&ds);
                        for (i = 0; i < NV * 8; i++)
                            for (j = 0; j < NV; j++) {
                                u32 cs = vals[i % NV] | vals[j] << 8 | vals[(i / NV + j) % NV] << 16 | as[i / NV] << 24;
                                u32 dst = vals[j] | vals[(i + 2) % NV] << 8 | vals[i % NV] << 16 | kh1_blend_store_alpha(as[(i + j) % 8]) << 24;
                                u32 want = kh1_blend_gpu(&ds.blend, cs, dst), got;
                                memset(run.v[KH1_SV_COL], 0, sizeof run.v[0]);
                                unorm4(run.v[KH1_SV_COL], cs);
                                exec(text);
                                got = fixed_function(&ds.blend, out8(run.v[KH1_SV_OCOLOR]), dst);
                                n++;
                                if (got != want && !bad++)
                                    printf("shadergen_test: blend %u%u%u%u fix %02x cs %08x dst %08x: model %08x, shader %08x\n", a,
                                           b, c, d, fix[fi], cs, dst, want, got);
                            }
                    }
    printf("shadergen_test: blend: %u forms generated, %u FETCH (fetch below), %u cases\n", forms, fetch, n);
    CHECK("blend: the shader's output through the GPU's blend is kh1_blend_gpu's, every form not FETCH generated", !bad && forms);
}

/* ---- fetch: the frame read ---- */
/* FBMSK's merge as the GS writes it: the masked bits kept from the target; alpha kept when its byte is all
 * masked (the 0x80 scale has no bits to merge) */
static u32 fbmsk_merge(u32 out, u32 dst, u32 fbmsk) {
    u32 m = (fbmsk & 0xFFFFFF) | ((fbmsk >> 24) == 0xFF ? 0xFF000000u : 0);
    return (out & ~m) | (dst & m);
}

static f32 fetch_nudge = 1.0f; /* 2026-12-29: the Vita's GPU hands a shader its inputs a few ULPs off (fast_form's `nudge`) */
static u32 fetch_case(const KH1DrawState *ds, u32 cs, u32 dst) {
    u32 i;
    memset(run.v[KH1_SV_COL], 0, sizeof run.v[0]);
    unorm4(run.v[KH1_SV_COL], cs);
    set4(run.v[KH1_SV_DST], (f32)(dst & 0xFF), (f32)(dst >> 8 & 0xFF), (f32)(dst >> 16 & 0xFF), (f32)(dst >> 24));
    for (i = 0; i < 4; i++) run.v[KH1_SV_COL][i] *= fetch_nudge, run.v[KH1_SV_DST][i] *= fetch_nudge;
    exec(text);
    (void)ds;
    return out8(run.v[KH1_SV_OCOLOR]);
}

static void fetch(void) {
    static const u32 as[] = { 0x00, 0x01, 0x40, 0x7F, 0x80, 0x81, 0x90, 0xFF };
    static const u32 fix[] = { 0x80, 0x40, 0x00 };
    static const u32 masks[] = { 0x00000001, 0x00000003, 0x0000007F, 0x000000FE, 0x000000C0, 0x0000FF01,
                                 0x00F00F80, 0xFF000001, 0x00010101, 0xFFFE7F03 };
    static const u32 nogen[] = { 0x00000005, 0x00000081, 0x00004200, 0x80000001, 0x7F000000 };
    u32 a, b, c, d, fi, psm, i, j, mi, forms = 0, other = 0, bad = 0, n = 0, nm = 0, ok = 1;
    KH1DrawRegs r;
    KH1DrawState ds;
    /* every FETCH form of the blend sweep, on CT32 and CT24 frames, no FBMSK */
    for (psm = 0; psm < 2; psm++)
        for (a = 0; a < 3; a++)
            for (b = 0; b < 3; b++)
                for (c = 0; c < 3; c++)
                    for (d = 0; d < 3; d++)
                        for (fi = 0; fi < (c == 2 ? 3u : 1u); fi++) {
                            memset(&r, 0, sizeof r);
                            r.prim = 0x46;
                            r.alpha_lo = a | b << 2 | c << 4 | d << 6;
                            r.alpha_hi = fix[fi];
                            r.frame_lo = psm << 24;
                            r.zbuf_hi = 1;
                            kh1_drawstate_of(&r, &ds);
                            if (!ds.n || ds.pipe[0].shader.fetch != 1) { other++; continue; }
                            if (!frag(&ds.pipe[0].shader) || ds.pipe[0].blend) { bad++; continue; }
                            forms++;
                            uniforms(&ds);
                            for (i = 0; i < NV * 8; i++)
                                for (j = 0; j < NV; j++) {
                                    u32 cs = vals[i % NV] | vals[j] << 8 | vals[(i / NV + j) % NV] << 16 | as[i / NV] << 24;
                                    u32 dst = vals[j] | vals[(i + 2) % NV] << 8 | vals[i % NV] << 16 | ((i * 37 + j * 11) & 0xFF) << 24;
                                    u32 want = kh1_blend_gpu(&ds.blend, cs, dst), got = fetch_case(&ds, cs, dst);
                                    if (psm == 1) { want &= 0xFFFFFF; got &= 0xFFFFFF; } /* no alpha stored */
                                    n++;
                                    if (got != want && !bad++)
                                        printf("shadergen_test: fetch %u%u%u%u fix %02x psm %u cs %08x dst %08x: model %08x, shader %08x\n",
                                               a, b, c, d, fix[fi], psm, cs, dst, want, got);
                                }
                        }
    printf("shadergen_test: fetch: %u FETCH forms generated (%u forms not FETCH), %u cases\n", forms, other, n);
    CHECK("fetch: every FETCH form's shader is kh1_blend_gpu's pixel on CT32 and CT24", !bad && forms);
    /* Ad read back for every stored byte: (Cs - 0) x Ad + 0 with Cs 0xFF (Cs x Ad: a FETCH form) */
    memset(&r, 0, sizeof r);
    r.prim = 0x46;
    r.alpha_lo = 0 | 2 << 2 | 1 << 4 | 2 << 6;
    r.zbuf_hi = 1;
    kh1_drawstate_of(&r, &ds);
    if (ds.n && ds.pipe[0].shader.fetch == 1 && frag(&ds.pipe[0].shader)) {
        for (i = 0; i < 256; i++) {
            u32 dst = 0x102030 | i << 24, want = kh1_blend_gpu(&ds.blend, 0x80FFFFFFu, dst) & 0xFFFFFF;
            if ((fetch_case(&ds, 0x80FFFFFFu, dst) & 0xFFFFFF) != want) ok = 0;
        }
    } else
        ok = 0;
    CHECK("fetch: Ad read back from the 0x80 scale for every stored byte", ok);
    /* FBMSK's per-bit merges, with no blend (fetch 2) and under the normal blend (fetch 1) */
    bad = 0;
    for (mi = 0; mi < sizeof masks / sizeof masks[0]; mi++)
        for (a = 0; a < 2; a++) {
            memset(&r, 0, sizeof r);
            r.prim = a ? 0x46 : 0x06;
            r.alpha_lo = 0x44;
            r.frame_hi = masks[mi];
            r.zbuf_hi = 1;
            kh1_drawstate_of(&r, &ds);
            if (!ds.n || ds.pipe[0].shader.fetch != (a ? 1 : 2) || !frag(&ds.pipe[0].shader)) {
                if (!bad++) printf("shadergen_test: fetch mask %08x abe %u not generated\n", masks[mi], a);
                continue;
            }
            nm++;
            uniforms(&ds);
            for (i = 0; i < NV * 8; i++)
                for (j = 0; j < NV; j++) {
                    u32 cs = vals[i % NV] | vals[j] << 8 | vals[(i / NV + j) % NV] << 16 | as[i / NV] << 24;
                    u32 dst = vals[(j + 4) % NV] | vals[(i + 2) % NV] << 8 | vals[i % NV] << 16 | ((i * 37 + j * 11) & 0xFF) << 24;
                    u32 want = fbmsk_merge(kh1_blend_gpu(&ds.blend, cs, dst), dst, masks[mi]), got = fetch_case(&ds, cs, dst);
                    if (got != want && !bad++)
                        printf("shadergen_test: fetch mask %08x abe %u cs %08x dst %08x: model %08x, shader %08x\n", masks[mi],
                               a, cs, dst, want, got);
                }
        }
    printf("shadergen_test: fetch: %u FBMSK merges generated\n", nm);
    CHECK("fetch: FBMSK's per-bit merges keep the GS's bits (the shadow casters' 0x00000001 among them)", !bad && nm);
    ok = 1;
    for (mi = 0; mi < sizeof nogen / sizeof nogen[0]; mi++) {
        memset(&r, 0, sizeof r);
        r.prim = 0x06;
        r.frame_hi = nogen[mi];
        r.zbuf_hi = 1;
        kh1_drawstate_of(&r, &ds);
        if (!ds.n || ds.pipe[0].shader.fetch != 2 || frag(&ds.pipe[0].shader)) ok = 0;
    }
    CHECK("fetch: a mask with no float form (split bits, a partial alpha byte) is not generated", ok);
    /* the shadow casters' shader, for the record */
    memset(&r, 0, sizeof r);
    r.prim = 0x06;
    r.frame_hi = 0x00000001;
    r.zbuf_hi = 1;
    kh1_drawstate_of(&r, &ds);
    printf("%s", ds.n && frag(&ds.pipe[0].shader) ? text : "?\n");
}

/* ---- atest ---- */
static void atest(void) {
    static const u32 arefs[] = { 0x00, 0x10, 0x40, 0x7F, 0x80, 0xFF };
    u32 atst, afail, ri, i, a, draws = 0, bad = 0, n = 0;
    for (atst = 0; atst < 8; atst++)
        for (afail = 0; afail < 4; afail++)
            for (ri = 0; ri < 6; ri++) {
                KH1DrawRegs r;
                KH1DrawState ds;
                memset(&r, 0, sizeof r);
                r.prim = 0x06;
                r.test_lo = 1 | atst << 1 | arefs[ri] << 4 | afail << 12;
                kh1_drawstate_of(&r, &ds);
                for (i = 0; i < ds.n; i++) {
                    const KH1ShaderKey *k = &ds.pipe[i].shader;
                    if (!frag(k)) continue;
                    draws++;
                    memset(&run, 0, sizeof run);
                    uniforms(&ds);
                    for (a = 0; a < 256; a++) {
                        int pass = kh1_atest(atst, a, arefs[ri]), want;
                        want = k->discard == KH1_DISCARD_FAIL ? !pass : k->discard == KH1_DISCARD_PASS ? pass : 0;
                        unorm4(run.v[KH1_SV_COL], 0x00404040u | a << 24);
                        exec(text);
                        n++;
                        if (run.discarded != want && !bad++)
                            printf("shadergen_test: atest %u afail %u aref %02x draw %u a %02x: discarded %d, want %d\n", atst,
                                   afail, arefs[ri], i, a, run.discarded, want);
                    }
                }
            }
    printf("shadergen_test: atest: %u draws, %u cases\n", draws, n);
    CHECK("atest: each draw discards where kh1_atest says (its discard mode)", !bad && draws);
    /* DATE's set-up */
    bad = 0;
    for (i = 0; i < 2; i++) {
        KH1AtestState st;
        KH1ShaderKey k = key0();
        kh1_atest_state(1 << 14 | i << 15, 0xF, 1, &st);
        k.setup = 1;
        k.datm = st.datm;
        frag(&k);
        for (a = 0; a < 256; a++) {
            memset(&run, 0, sizeof run);
            run.tex = tex_one;
            cur_texel = 0x123456 | a << 24;
            set4(run.v[KH1_SV_POS], 100.5f, 20.5f, 0.0f, 1.0f);
            set4(run.v[KH1_SV_UXF], 2.0f / 512, 2.0f / 384, -1.0f, -1.0f);
            exec(text);
            if (run.discarded != !kh1_atest_date_mark(&st, a) && !bad++)
                printf("shadergen_test: DATE set-up DATM %u a8 %02x: discarded %d\n", i, a, run.discarded);
            if (run.v[KH1_SV_R1][0] != 100.5f / 512 || run.v[KH1_SV_R1][1] != 20.5f / 384) bad++;
        }
    }
    CHECK("atest: DATE's set-up discards where kh1_atest_date_mark is 0, at the pixel's texel", !bad);
}

/* 2026-12-29 (#563, drawstate.h KH1_DATE_*): DATE in the draw's own shader, which reads the frame: every stored alpha, DATM 0 / 1,
 * with a blend, without one, with a kept channel and with an alpha test: drawn where kh1_atest_date_mark says and the test
 * passes, and then what the GS blends (blend.h's model of a frame read) */
static void datefetch(void) {
    static const struct { u32 abe, alpha, fix, fbmsk, test; } st[] = {
        { 1, 0x88, 0, 0, 0x5C04D },          /* the talking heads: Cs x As, GREATER 4 */
        { 1, 0x44, 0, 0, 0x3C000 },          /* the normal blend */
        { 1, 0x48, 0, 0, 0x3C00D },          /* additive, GREATER 0 */
        { 0, 0x44, 0, 0, 0x3C00F },          /* no blend, NOTEQUAL 0: the shaped wipe's */
        { 0, 0x44, 0, 0xFF000000u, 0x3C000 }, /* the frame's alpha kept */
        { 1, 0x64, 0x40, 0xFFFFFF, 0x3C000 }, /* only the alpha written */
    };
    u32 i, m, a, as, bad = 0, nbad = 0, n = 0, old = 0;
    int was = kh1_drawstate_datefetch;
    kh1_drawstate_datefetch = 1;
    for (i = 0; i < sizeof st / sizeof st[0]; i++)
        for (m = 0; m < 2; m++) {
            KH1DrawRegs r;
            KH1DrawState ds;
            KH1AtestState at;
            memset(&r, 0, sizeof r);
            r.prim = 6 | st[i].abe << 6;
            r.alpha_lo = st[i].alpha;
            r.alpha_hi = st[i].fix;
            r.frame_hi = st[i].fbmsk;
            r.test_lo = (st[i].test & ~(3u << 14)) | 1 << 14 | m << 15;
            r.zbuf_hi = 1;
            kh1_drawstate_of(&r, &ds);
            if (ds.setup || ds.n != 1 || ds.pipe[0].stencil || ds.pipe[0].blend || !ds.pipe[0].shader.fetch || !frag(&ds.pipe[0].shader)) { old++; continue; }
            kh1_atest_state(r.test_lo, 0xF, 1, &at);
            for (a = 0; a < 256; a++)
                for (as = 0; as < NV; as++) {
                    u32 cs = 0x5090C0u | vals[as] << 24, dst = 0x203040u | a << 24, cd = 0x203040u | kh1_blend_load_alpha(a) << 24, want, got, k, keep = 0;
                    int drawn = kh1_atest_date_mark(&at, a) && (!(r.test_lo & 1) || kh1_atest(r.test_lo >> 1 & 7, vals[as], r.test_lo >> 4 & 0xFF));
                    uniforms(&ds);
                    got = fetch_case(&ds, cs, dst);
                    n++;
                    if (run.discarded != !drawn) {
                        if (!bad++) printf("shadergen_test: DATE in the draw %u DATM %u: stored %02x As %02x discarded %d\n", i, m, a, vals[as], run.discarded);
                        continue;
                    }
                    for (k = 0; k < 2; k++) { /* each input a few ULPs off either way: the same pixels drawn */
                        fetch_nudge = k ? 1.0f + 1.0f / 2048.0f : 1.0f - 1.0f / 2048.0f;
                        fetch_case(&ds, cs, dst);
                        if (run.discarded != !drawn && !nbad++)
                            printf("shadergen_test: DATE in the draw %u DATM %u: stored %02x As %02x, inputs x %.6f: discarded %d\n", i, m, a, vals[as],
                                   (double)fetch_nudge, run.discarded);
                    }
                    fetch_nudge = 1.0f;
                    if (!drawn) continue;
                    want = (st[i].abe ? kh1_blend_gs(st[i].alpha, st[i].fix, cs, cd, 0) : cs) & 0xFFFFFF;
                    want |= kh1_blend_store_alpha(vals[as]) << 24;
                    for (k = 0; k < 4; k++) keep |= (st[i].fbmsk >> k * 8 & 0xFF) << k * 8;
                    want = (want & ~keep) | (dst & keep);
                    if (got != want && !bad++)
                        printf("shadergen_test: DATE in the draw %u DATM %u: cs %08x dst %08x: want %08x, shader %08x\n", i, m, cs, dst, want, got);
                }
        }
    printf("shadergen_test: DATE in the draw's shader: %u cases, %u states not drawn so\n", n, old);
    CHECK("DATE in the draw: drawn where the frame's alpha bit is DATM and the test passes, the GS's pixel", !bad && !old && n);
    CHECK("DATE in the draw: the same pixels with each input a few ULPs off (the Vita's GPU)", !nbad);
    kh1_drawstate_datefetch = was;
}

/* drawstate.c (date_in_draw) and shadergen.c hold the frame read's masks each in its own words: a state the first lets through
 * and the second refuses would not be drawn at all, its set-up gone.  Every byte of FBMSK in each channel and in all four,
 * four frame formats, no blend / a fixed-function one / a frame read: each state has its own shader or the set-up */
static void dateshader(void) {
    static const u32 psms[4] = { 0x00, 0x01, 0x02, 0x0A }, forms[3] = { 0, 0x44, 0x46 };
    const int was = kh1_drawstate_datefetch;
    u32 p, ch, m, f, t, own = 0, set = 0, lost = 0, both = 0;
    KH1ShaderKey k;
    kh1_drawstate_datefetch = 1;
    for (p = 0; p < 4; p++)
        for (ch = 0; ch < 5; ch++)
            for (m = 0; m < 256; m++)
                for (f = 0; f < 3; f++)
                    for (t = 0; t < 4; t++) {
                        KH1DrawRegs r;
                        KH1DrawState ds;
                        memset(&r, 0, sizeof r);
                        r.prim = 6 | (f != 0) << 6;
                        r.alpha_lo = forms[f];
                        r.frame_lo = 0xD0 | 8 << 16 | psms[p] << 24;
                        r.frame_hi = ch < 4 ? m << ch * 8 : m * 0x01010101u;
                        r.test_lo = (t & 1 ? 1 | 6 << 1 | 4 << 4 : 0) | 1 << 14 | (t >> 1) << 15 | 1 << 16 | 2 << 17;
                        r.zbuf_hi = 1;
                        kh1_drawstate_of(&r, &ds);
                        if (!ds.n) continue; /* (nothing written) */
                        set += ds.setup;
                        if (!ds.pipe[0].shader.datm) continue;
                        own++;
                        both += ds.setup || ds.n != 1;
                        if (!frag(&ds.pipe[0].shader) && !lost++)
                            printf("shadergen_test: DATE: no shader for frame %02x FBMSK %08x ALPHA %02x TEST %05x\n", psms[p], r.frame_hi, forms[f], r.test_lo);
                    }
    printf("shadergen_test: DATE: %u states tested in the draw's shader, %u by the set-up\n", own, set);
    CHECK("DATE: a state tested in the draw's own shader has one, and no set-up besides", own && set && !lost && !both);
    k = key0();
    k.datm = KH1_DATE_ONE; /* no frame read: nothing to test */
    m = frag(&k) != 0;
    k.fetch = 1;
    k.fabcd = 0x44;
    m |= !frag(&k);
    k.fpsm = 1; /* a CT24 frame has no alpha */
    m |= frag(&k) != 0;
    CHECK("DATE: a key that tests it without reading a CT32 frame is refused", !m);
    kh1_drawstate_datefetch = was;
}

/* ---- texfmt: the texel after the format's steps ---- */
static u8 upbuf[16 * 16 * 4];
static u32 pal[256], tf_psm, tf_w;
static u32 widen5(u32 c) { return c << 3 | c >> 2; }

/* the GPU's sample of the upload: RGBA8 / 255, A1B5G5R5 widened (5 bits to 8), the palette's word */
static void tex_up(void *ctx, f32 s, f32 t, f32 out[4]) {
    u32 x = (u32)(s * tf_w), y = (u32)(t * 16), fmt = kh1_texfmt_of(tf_psm);
    const u8 *p = upbuf + y * kh1_texfmt_stride(tf_psm, tf_w);
    (void)ctx;
    if (fmt == KH1_TEXFMT_RGBA8) unorm4(out, p[x * 4] | p[x * 4 + 1] << 8 | p[x * 4 + 2] << 16 | (u32)p[x * 4 + 3] << 24);
    else if (fmt == KH1_TEXFMT_A1B5G5R5) {
        u32 v = p[x * 2] | p[x * 2 + 1] << 8;
        set4(out, widen5(v & 31) / 255.0f, widen5(v >> 5 & 31) / 255.0f, widen5(v >> 10 & 31) / 255.0f, v >> 15 ? 1.0f : 0.0f);
    } else if (fmt == KH1_TEXFMT_P8) unorm4(out, pal[p[x]]);
    else unorm4(out, pal[p[x / 2] >> (x & 1) * 4 & 15]);
}

static void texfmt(void) {
    static const u32 psms[] = { 0x00, 0x01, 0x02, 0x0A, 0x13, 0x14 };
    static const u32 texa[3][2] = { { 0x80, 0x40 }, { 0x20 | 1 << 15, 0xFF }, { 0x00 | 1 << 15, 0x7F } };
    static u32 texels[256];
    u32 pi, ti, x, y, bad = 0, n = 0;
    for (x = 0; x < 256; x++) pal[x] = (x * 0x01030507u) ^ 0x5A000000u;
    for (pi = 0; pi < 6; pi++)
        for (ti = 0; ti < 3; ti++) {
            u32 psm = psms[pi];
            KH1DrawRegs r;
            KH1DrawState ds;
            tf_psm = psm;
            tf_w = 16;
            for (y = 0; y < 16; y++)
                for (x = 0; x < 16; x++) {
                    u32 v = (x * 0x2F1B3 + y * 0x91D7 + 0x3C) * 2654435761u;
                    if ((x + y * 3) % 5 == 0) v &= 0xFF000000u;
                    if (psm == 0x01) v &= 0xFFFFFF;
                    if (psm == 0x02 || psm == 0x0A) v = ((x + y * 3) % 5 == 0 ? 0 : v >> 8 & 0x7FFF) | ((x + y) % 3 == 0) << 15;
                    if (psm == 0x13) v = (x * 37 + y * 11) & 0xFF;
                    if (psm == 0x14) v = (x * 5 + y * 3) & 15;
                    texels[y * 16 + x] = v;
                }
            kh1_texfmt_convert(psm, texels, 16, 16, upbuf);
            memset(&r, 0, sizeof r);
            r.prim = 0x116; /* SPRITE | TME | FST */
            r.tex0_lo = psm << 20 | 1 << 14 | 4u << 26;
            r.tex0_hi = 1 | 1 << 2 | 1 << 3; /* TH 4, TCC, DECAL */
            r.clamp_lo = 5;
            r.texa_lo = texa[ti][0];
            r.texa_hi = texa[ti][1];
            r.zbuf_hi = 1;
            kh1_drawstate_of(&r, &ds);
            if (!frag(&ds.pipe[0].shader)) { bad++; continue; }
            memset(&run, 0, sizeof run);
            uniforms(&ds);
            run.tex = tex_up;
            for (y = 0; y < 16; y++)
                for (x = 0; x < 16; x++) {
                    u32 want = kh1_texfmt_sample(psm, upbuf, 16, x, y, pal, texa[ti][0], texa[ti][1]), got;
                    unorm4(run.v[KH1_SV_COL], 0x80808080u);
                    set4(run.v[KH1_SV_TC], (x + 0.5f) / 16, (y + 0.5f) / 16, 1.0f, 1.0f);
                    exec(text);
                    got = reg8(run.v[KH1_SV_R2]);
                    n++;
                    if (got != want && !bad++)
                        printf("shadergen_test: texfmt psm %02x texa %u (%u, %u): model %08x, shader %08x\n", psm, ti, x, y, want,
                               got);
                }
        }
    printf("shadergen_test: texfmt: %u texels\n", n);
    CHECK("texfmt: the shader's texel after the format's steps is kh1_texfmt_sample's", !bad);
}

/* ---- sampler: the shader's clamp, then the GPU's addressing and filter ---- */
static KH1Sampler gpu_s; /* the sampler without the shader's steps */
static u32 sm_n;
static u32 grid(u32 x, u32 y, void *ctx) {
    (void)ctx;
    return ((x * 29 + y * 7) & 0xFF) | ((x * 3 + y * 41) & 0xFF) << 8 | ((x ^ y) * 13 & 0xFF) << 16 | (0x40 + (x + y) % 0x41) << 24;
}
static void tex_gpu(void *ctx, f32 s, f32 t, f32 out[4]) {
    s32 u = (s32)(s * sm_n * 16 + (s < 0 ? -0.5f : 0.5f)), v = (s32)(t * sm_n * 16 + (t < 0 ? -0.5f : 0.5f));
    (void)ctx;
    unorm4(out, kh1_sampler_port(&gpu_s, grid, 0, u, v));
}

static void sampler(void) {
    static const u32 rc[][2] = { { 1, 14 }, { 0, 9 }, { 3, 3 }, { 5, 15 } };
    u32 ci, lin, bad = 0, n = 0;
    s32 u, v;
    sm_n = 16;
    for (ci = 0; ci < 4; ci++)
        for (lin = 0; lin < 2; lin++) {
            KH1DrawRegs r;
            KH1DrawState ds;
            memset(&r, 0, sizeof r);
            r.prim = 0x116;
            r.tex0_lo = 1 << 14 | 4u << 26;
            r.tex0_hi = 1 | 1 << 2 | 1 << 3;
            /* WMS / WMT REGION_CLAMP, MINU / MAXU, MINV / MAXV */
            r.clamp_lo = 2 | 2 << 2 | rc[ci][0] << 4 | rc[ci][1] << 14 | rc[3 - ci][0] << 24;
            r.clamp_hi = rc[3 - ci][0] >> 8 | rc[3 - ci][1] << 2;
            r.tex1_lo = lin ? 0x60 : 0; /* MMAG, MMIN linear */
            r.zbuf_hi = 1;
            kh1_drawstate_of(&r, &ds);
            gpu_s = ds.sampler;
            gpu_s.u.shader = gpu_s.v.shader = KH1_SHADER_NONE;
            if (!frag(&ds.pipe[0].shader)) { bad++; continue; }
            memset(&run, 0, sizeof run);
            uniforms(&ds);
            run.tex = tex_gpu;
            for (u = -40; u < 16 * 16 + 40; u += 3)
                for (v = -24; v < 16 * 16 + 24; v += 37) {
                    u32 want = kh1_sampler_port(&ds.sampler, grid, 0, u, v), got;
                    unorm4(run.v[KH1_SV_COL], 0x80808080u);
                    set4(run.v[KH1_SV_TC], u / 256.0f, v / 256.0f, 1.0f, 1.0f);
                    exec(text);
                    got = reg8(run.v[KH1_SV_R2]);
                    n++;
                    if (got != want && !bad++)
                        printf("shadergen_test: sampler case %u linear %u (%d, %d)/16: model %08x, shader %08x\n", ci, lin, u, v,
                               want, got);
                }
        }
    printf("shadergen_test: sampler: %u samples\n", n);
    CHECK("sampler: the shader's REGION_CLAMP clamp and the GPU's sample are kh1_sampler_port's", !bad);
    { /* session 137v: REGION_REPEAT point sampled, the shader's one wrapped tap against the GS's rule */
        static const u32 rr[][2] = { { 7, 8 }, { 3, 0 }, { 1, 12 }, { 15, 0 }, { 0, 5 }, { 7, 0 } };
        u32 rbad = 0, rn = 0;
        for (ci = 0; ci < 6; ci++) {
            KH1DrawRegs r;
            KH1DrawState ds;
            memset(&r, 0, sizeof r);
            r.prim = 0x116;
            r.tex0_lo = 1 << 14 | 4u << 26;
            r.tex0_hi = 1 | 1 << 2 | 1 << 3;
            /* WMS / WMT REGION_REPEAT, MINU (mask) / MAXU (fix), MINV / MAXV */
            r.clamp_lo = 3 | 3 << 2 | rr[ci][0] << 4 | rr[ci][1] << 14 | rr[5 - ci][0] << 24;
            r.clamp_hi = rr[5 - ci][0] >> 8 | rr[5 - ci][1] << 2;
            r.zbuf_hi = 1;
            kh1_drawstate_of(&r, &ds);
            gpu_s = ds.sampler;
            gpu_s.u.shader = gpu_s.v.shader = KH1_SHADER_NONE;
            if (!frag(&ds.pipe[0].shader)) { rbad++; continue; }
            memset(&run, 0, sizeof run);
            uniforms(&ds);
            run.tex = tex_gpu;
            for (u = -40; u < 16 * 16 + 40; u += 3)
                for (v = -24; v < 16 * 16 + 24; v += 37) {
                    u32 want, got;
                    /* a texel's middle: the GPU's float coordinate lands in the same texel as the GS's fixed point */
                    s32 uc = (u & ~15) + 8, vc = (v & ~15) + 8;
                    want = kh1_sampler_gs(&ds.sampler, grid, 0, uc, vc);
                    unorm4(run.v[KH1_SV_COL], 0x80808080u);
                    set4(run.v[KH1_SV_TC], uc / 256.0f, vc / 256.0f, 1.0f, 1.0f);
                    exec(text);
                    got = reg8(run.v[KH1_SV_R2]);
                    rn++;
                    if (got != want && !rbad++)
                        printf("shadergen_test: region repeat case %u (%d, %d)/16: GS %08x, shader %08x\n", ci, uc, vc, want, got);
                }
        }
        printf("shadergen_test: region repeat: %u samples\n", rn);
        CHECK("sampler: REGION_REPEAT's wrapped tap is the GS's texel (point)", !rbad);
    }
    { /* ST / Q: the shader divides */
        KH1ShaderKey k = key0();
        k.tex = KH1_TEXFMT_RGBA8;
        k.tfx = KH1_TFX_DECAL;
        k.tcc = 1;
        frag(&k);
        memset(&run, 0, sizeof run);
        run.tex = tex_one;
        set4(run.v[KH1_SV_TC], 0.75f * 4.0f, 0.25f * 4.0f, 4.0f, 1.0f);
        exec(text);
        CHECK("sampler: ST / Q divided per pixel", run.v[KH1_SV_R1][0] == 0.75f && run.v[KH1_SV_R1][1] == 0.25f);
    }
}


/* 0.0.42 (natdraw.h "P12's lit entries"): a lit variant (KH1_VERT_LIT) transforms as a native one and colours the vertex
 * as P12 does (vu1_draw.h nd12_colour): n' = max(L x n, 0), c = C x n' + A, RGBA = FTOI0(min(c, 255)), from u_m's matrix
 * triple at 4 mi (the matrix, the light rows transposed, the colours and ambient transposed), the colour handed on as the
 * colour input would be (byte / 255; times w with mi's bit 7 and a texture) */
static u32 sg_rs = 77;
static f32 sg_rf(void) {
    sg_rs = sg_rs * 1103515245u + 12345u;
    return (f32)((s32)(sg_rs >> 8 & 0xFFFF) - 32768) / 32768.0f;
}

/* 2026-11-20 (natobj13, natobj.h KH1_NAT_MI_BYDRAW): a skinned variant with mi's bit 6 takes its colour from the colour
 * block (u_m[0 .. 3]: row k's w channel k, 0 .. 255) and its F from row 3's x; without the bit, the vertex's (natvb13's
 * entries).  The position as before, the bit taken off the index */
static void skinbd(void) {
    static f32 um[12 * 4];
    u32 i, c, k, bad = 0, cases = 0, bycases = 0;
    for (c = 0; c < 200; c++) {
        u32 by = c & 1, vc = 0x10203040u * (c + 1), cbc[4];
        f32 p1[4] = { 3.0f + c * 0.01f, -2.0f, 0.5f, 1.0f };
        memset(um, 0, sizeof um);
        for (k = 0; k < 4; k++) cbc[k] = (c * 37 + k * 61) & 0xFF;
        for (k = 0; k < 4; k++) um[k * 4 + 3] = (f32)cbc[k];
        um[12] = (f32)(c % 256) / 255.0f;
        um[13] = 1.0f;
        for (k = 0; k < 16; k++) um[16 + k] = sg_rf() * 2.0f; /* matrix 1 */
        um[16 + 15] = 2.0f + sg_rf();
        for (i = KH1_VERT_SKIN + 1; i < KH1_VERT_PPP; i++) {
            u32 b, tex, skin5 = i >= KH1_VERT_SKIN5;
            f32 w = 1.0f, e[4];
            if (i >= KH1_VERT_LIT && i < KH1_VERT_SKIN5) continue;
            if (i == KH1_VERT_SKIN4 || i == KH1_VERT_SKIN5) continue; /* (no colour) */
            b = skin5 ? i - KH1_VERT_SKIN5 : i >= KH1_VERT_SKIN4 ? i - KH1_VERT_SKIN4 : i - KH1_VERT_SKIN;
            tex = b >= 3;
            kh1_shader_vert_cg(i, text, sizeof text);
            memset(&run, 0, sizeof run);
            set4(run.v[KH1_SV_POS], p1[0], p1[1], p1[2], p1[3]);
            unorm4(run.v[KH1_SV_COL], vc);
            set4(run.v[KH1_SV_TC], 0.25f, 0.5f, 1.0f, 0.0f);
            run.v[KH1_SV_FOG][0] = 0.3f;
            run.v[KH1_SV_MI][0] = (f32)(1 | 0x80 | (by ? 0x40 : 0)) / 255.0f;
            run.v[KH1_SV_MI2][0] = run.v[KH1_SV_MI3][0] = run.v[KH1_SV_MI4][0] = 1.0f / 255.0f;
            set4(run.v[KH1_SV_MI45], 1.0f / 255.0f, 1.0f / 255.0f, 0.0f, 0.0f);
            run.um = um;
            run.um_rows = 12;
            exec(text);
            for (k = 0; k < 4; k++)
                e[k] = um[16 + k * 4] * p1[0] + um[16 + k * 4 + 1] * p1[1] + um[16 + k * 4 + 2] * p1[2] + um[16 + k * 4 + 3] * p1[3];
            for (k = 0; k < 4; k++)
                if (run.v[KH1_SV_OPOS][k] - e[k] < -1e-3f || run.v[KH1_SV_OPOS][k] - e[k] > 1e-3f) bad++;
            if (tex) w = e[3]; /* (mi's bit 7: colour and F times w) */
            for (k = 0; k < 4; k++) {
                f32 want = by ? (f32)cbc[k] / 255.0f : (f32)(vc >> (8 * k) & 0xFF) / 255.0f, got = run.v[KH1_SV_OCOL][k] / w;
                if (got - want > 1e-5f || want - got > 1e-5f) bad++;
            }
            if (!(b & 1)) {
                f32 want = by ? um[12] : 0.3f, got = run.v[KH1_SV_OFOG][0] / w;
                if (got - want > 1e-5f || want - got > 1e-5f) bad++;
            }
            if (run.bad) bad++;
            cases++;
            bycases += by;
        }
    }
    printf("shadergen_test: skinned, colour and F by draw: %u cases (%u with mi's bit 6)\n", cases, bycases);
    CHECK("vertex: a skinned shader with mi's bit 6 takes its colour and F from the colour block, else the vertex's",
          !bad && bycases);
}

static void lit(void) {
    static f32 um[24 * 4];
    u32 i, c, k, j, bad = 0, cases = 0, off = 0, fcases = 0;
    for (c = 0; c < 400; c++) {
        f32 L[3][4], C[4][4], n[3], ref[4];
        u32 lin = c & 1, wantb[4], fsel;
        memset(um, 0, sizeof um);
        for (k = 0; k < 16; k++) um[16 + k] = sg_rf() * 2.0f; /* matrix 1 (already folded) */
        um[16 + 15] = 2.0f + sg_rf();                          /* (w > 0) */
        for (k = 0; k < 3; k++)
            for (j = 0; j < 3; j++) L[k][j] = sg_rf(); /* L[k]: the VU's k-th light row */
        for (k = 0; k < 4; k++)
            for (j = 0; j < 4; j++) C[k][j] = (sg_rf() + 1.0f) * (k == 3 ? 40.0f : 150.0f); /* C0-2, A */
        if (c % 7 == 0) C[3][3] = -5.0f; /* a negative ambient alpha: max(A.w, 0) */
        for (k = 0; k < 3; k++) { /* u_m[8 ..]: the light rows transposed; u_m[12 ..]: the colours and ambient */
            for (j = 0; j < 3; j++) um[32 + k * 4 + j] = L[j][k];
            for (j = 0; j < 4; j++) um[48 + k * 4 + j] = C[j][k];
        }
        um[48 + 15] = C[3][3] > 0.0f ? C[3][3] : 0.0f;
        for (k = 0; k < 3; k++) n[k] = sg_rf();
        fsel = c % 3 == 2; /* (2026-11-19 natobjf: natobj's form, normals 0, F by draw in row 3's x with y the mark) */
        if (fsel) {
            n[0] = n[1] = n[2] = 0.0f;
            um[48 + 12] = (f32)(c % 256) / 255.0f;
            um[48 + 13] = KH1_NATOBJ_FMARK;
        } else if (c % 3 == 1) { /* (2026-11-20: a Gummi colour block's row 3, its light colours' alpha, 1.0 among them:
                                  * the alpha takes them, the vertex keeps its F) */
            um[48 + 12] = (c & 4) ? 1.0f : (sg_rf() + 1.0f) * 40.0f;
            um[48 + 13] = (c & 8) ? 1.0f : (sg_rf() + 1.0f) * 40.0f;
        }
        { /* the reference: nd12_colour's arithmetic */
            f32 m[3];
            for (k = 0; k < 3; k++) {
                f32 v = (L[0][k] * n[0] + L[1][k] * n[1]) + L[2][k] * n[2];
                m[k] = v > 0.0f ? v : 0.0f;
            }
            for (k = 0; k < 3; k++) ref[k] = ((C[0][k] * m[0] + C[1][k] * m[1]) + C[2][k] * m[2]) + C[3][k];
            ref[3] = (um[48 + 12] * m[0] + um[48 + 13] * m[1]) + um[48 + 15]; /* (row 3: 0, 0 unless set above) */
            if (fsel) ref[3] = um[48 + 15];                                   /* (natobj: normals 0) */
            if (ref[3] < 0.0f) ref[3] = 0.0f;
            for (k = 0; k < 4; k++) wantb[k] = (u32)(s32)(ref[k] < 255.0f ? ref[k] : 255.0f);
        }
        for (i = KH1_VERT_LIT + 1; i < KH1_VERT_MAP; i++) {
            u32 b = i - KH1_VERT_LIT, tex = b >= 3;
            f32 w = 1.0f, e[4];
            kh1_shader_vert_cg(i, text, sizeof text);
            memset(&run, 0, sizeof run);
            set4(run.v[KH1_SV_POS], 3.0f, -2.0f, 0.5f, 0.0f);
            set4(run.v[KH1_SV_NRM], n[0], n[1], n[2], 0.0f);
            set4(run.v[KH1_SV_TC], 0.25f, 0.5f, 1.0f, 0.0f);
            run.v[KH1_SV_MI][0] = (lin ? 129.0f : 1.0f) / 255.0f;
            run.v[KH1_SV_CI][0] = 3.0f / 255.0f; /* (0.0.43: the colour block at u_m[12 ..]) */
            run.v[KH1_SV_FOG][0] = 0.3f;
            run.um = um;
            run.um_rows = 24;
            exec(text);
            for (k = 0; k < 4; k++) e[k] = um[16 + k * 4] * 3.0f + um[16 + k * 4 + 1] * -2.0f + um[16 + k * 4 + 2] * 0.5f + um[16 + k * 4 + 3];
            if (lin && tex) w = e[3];
            for (k = 0; k < 4; k++) {
                f32 got = run.v[KH1_SV_OCOL][k] / w * 255.0f;
                s32 d = (s32)(got + 0.5f) - (s32)wantb[k];
                if (d < -1 || d > 1) bad++;
                else if (d) off++;
            }
            if (run.bad || strstr(text, "float4 col : COLOR0") || !strstr(text, "float3 nrm : TEXCOORD4")) bad++;
            if (b && !(b & 1)) { /* (a fog variant: the vertex's F, or with row 3's y 1 its x) */
                f32 want = fsel ? um[48 + 12] : 0.3f, got = run.v[KH1_SV_OFOG][0] / w;
                if (got - want > 1e-5f || want - got > 1e-5f) bad++;
                fcases += fsel;
            }
            cases++;
        }
    }
    printf("shadergen_test: lit: %u cases (%u with F by draw), %u channels one level off\n", cases, fcases, off);
    if (!fcases) bad++;
    CHECK("vertex: a lit shader colours its vertex as P12 does (light rows, colours and ambient from u_m), no colour input",
          !bad && cases);
}

/* #198 / #253 (natdraw.c natvbgum, gummore bit 0; docs/tt-room10-walks.md "#198"): a Gummi vertex with a UV scroll keeps
 * its ST before the scroll and the scroll row's u_m index in pad[2], the lit form's ci.y: a textured lit variant hands on
 * ST plus u_m[ci.y].xy (the CPU's fin(st) + sx, the same float adds), ci.y 0 none; the row's z / w are not read, and the
 * position and colour are those of ci.y 0.  An untextured lit variant ignores ci.y */
static void litscroll(void) {
    static f32 um[48 * 4];
    u32 i, c, k, bad = 0, cases = 0, scrolled = 0;
    static f32 ref[KH1_VERT_MAP][2][4];
    for (c = 0; c < 200; c++) {
        u32 lin = c & 1, row = c % 5 == 0 ? 0 : 16 + (c * 7) % 32; /* (rows 16 .. 47: after the colour block, gumhome's copies' too) */
        f32 want_s, want_t;
        memset(um, 0, sizeof um);
        for (k = 0; k < 16; k++) um[16 + k] = sg_rf() * 2.0f; /* matrix 1 (already folded) */
        um[16 + 15] = 2.0f + sg_rf();
        for (k = 0; k < 12; k++) um[32 + k] = sg_rf();               /* the light rows */
        for (k = 0; k < 16; k++) um[48 + k] = (sg_rf() + 1.0f) * 90.0f; /* the colours and ambient */
        for (k = 16; k < 48; k++) { /* the scroll rows: (sx, sy, junk, junk) */
            um[k * 4] = sg_rf() * 0.5f;
            um[k * 4 + 1] = sg_rf() * 0.5f;
            um[k * 4 + 2] = 7.0f;
            um[k * 4 + 3] = -3.0f;
        }
        want_s = row ? 0.25f + um[row * 4] : 0.25f;
        want_t = row ? 0.5f + um[row * 4 + 1] : 0.5f;
        for (i = KH1_VERT_LIT + 1; i < KH1_VERT_MAP; i++) {
            u32 b = i - KH1_VERT_LIT, tex = b >= 3, pass;
            kh1_shader_vert_cg(i, text, sizeof text);
            for (pass = 0; pass < 2; pass++) { /* (pass 0: ci.y 0, the reference; pass 1: ci.y the row) */
                memset(&run, 0, sizeof run);
                set4(run.v[KH1_SV_POS], 3.0f, -2.0f, 0.5f, 0.0f);
                set4(run.v[KH1_SV_NRM], 0.3f, -0.5f, 0.8f, 0.0f);
                set4(run.v[KH1_SV_TC], 0.25f, 0.5f, 1.0f, 0.0f);
                run.v[KH1_SV_MI][0] = (lin ? 129.0f : 1.0f) / 255.0f;
                run.v[KH1_SV_CI][0] = 3.0f / 255.0f;
                run.v[KH1_SV_CI][1] = (f32)(pass ? row : 0) / 255.0f;
                run.v[KH1_SV_FOG][0] = 0.3f;
                run.um = um;
                run.um_rows = 48;
                exec(text);
                if (run.bad) bad++;
                if (!pass) {
                    memcpy(ref[i][0], run.v[KH1_SV_OPOS], sizeof ref[i][0]);
                    memcpy(ref[i][1], run.v[KH1_SV_OCOL], sizeof ref[i][1]);
                    continue;
                }
                if (memcmp(ref[i][0], run.v[KH1_SV_OPOS], sizeof ref[i][0]) ||
                    memcmp(ref[i][1], run.v[KH1_SV_OCOL], sizeof ref[i][1]))
                    bad++;
                if (tex && (run.v[KH1_SV_OTC][0] != want_s || run.v[KH1_SV_OTC][1] != want_t)) bad++;
                scrolled += tex && row;
                cases++;
            }
        }
    }
    printf("shadergen_test: lit scroll: %u cases (%u textured with a scroll row)\n", cases, scrolled);
    CHECK("vertex: a textured lit shader adds u_m[ci.y].xy to ST (ci.y 0: none), position and colour unchanged",
          !bad && scrolled);
}

/* 0.0.45 (natdraw.h "P2 / P3 entries"): a map variant (KH1_VERT_MAP) transforms as a native one, its F is
 * floor(clamp(A + B / w, 0, 255)) from u_m[4 mi + 4] = (A, B, 0, 0) (no fog input) and its ST is the input's plus
 * u_m[4 mi + 5 + si].xy, handed on as a native variant's (F / 255 and colour times w with mi's bit 7 and a texture) */
static void map(void) {
    static f32 um[24 * 4];
    u32 i, c, k, bad = 0, cases = 0;
    for (c = 0; c < 300; c++) {
        u32 lin = c & 1, si = c % 17;
        f32 e[4], A = 50.0f + (c % 200), B = -400.0f - c * 7.0f, F, want_s, want_t;
        memset(um, 0, sizeof um);
        for (k = 0; k < 16; k++) um[k] = sg_rf() * 2.0f;  /* matrix 0 (already folded) */
        um[15] = 3.0f + sg_rf();                             /* (w > 0) */
        um[16] = A, um[17] = B, um[18] = sg_rf(), um[19] = sg_rf(); /* (A, B, junk the shader must not read) */
        for (k = 1; k <= 16; k++) um[20 + k * 4] = sg_rf(), um[20 + k * 4 + 1] = sg_rf(), um[20 + k * 4 + 2] = 9.0f;
        for (k = 0; k < 4; k++) e[k] = um[k * 4] * 3.0f + um[k * 4 + 1] * -2.0f + um[k * 4 + 2] * 0.5f + um[k * 4 + 3];
        /* (2026-11-18, natmapc5: w taken into 10^-6 .. 10^8 first; these made-up w can be negative, which C5's batches
         * behind the eye now are too) */
        F = A + B * (1.0f / (e[3] < 0.000001f ? 0.000001f : e[3] > 100000000.0f ? 100000000.0f : e[3]));
        F = F < 0.0f ? 0.0f : F > 255.0f ? 255.0f : F;
        F = (f32)(s32)F;
        want_s = 0.25f + um[20 + si * 4];
        want_t = 0.5f + um[20 + si * 4 + 1];
        if (!si) want_s = 0.25f, want_t = 0.5f;
        for (i = KH1_VERT_MAP + 1; i < KH1_VERT_SKIN5; i++) {
            u32 b = i - KH1_VERT_MAP, tex = b >= 3, fog = !(b & 1);
            f32 w = lin && tex ? e[3] : 1.0f;
            kh1_shader_vert_cg(i, text, sizeof text);
            memset(&run, 0, sizeof run);
            set4(run.v[KH1_SV_POS], 3.0f, -2.0f, 0.5f, 0.0f);
            set4(run.v[KH1_SV_COL], 0.5f, 0.25f, 1.0f, 0.75f);
            set4(run.v[KH1_SV_TC], 0.25f, 0.5f, 1.0f, 0.0f);
            run.v[KH1_SV_FOG][0] = 0.5f; /* (no fog input: not read) */
            run.v[KH1_SV_MI][0] = (lin ? 128.0f : 0.0f) / 255.0f;
            run.v[KH1_SV_SI][0] = (f32)si / 255.0f;
            run.um = um;
            run.um_rows = 24;
            exec(text);
            for (k = 0; k < 4; k++) { /* (z clamped to 0 .. w without mi's bit 7, as every native variant's) */
                f32 ek = k == 2 && !lin ? e[2] < 0.0f ? 0.0f : e[2] > e[3] ? e[3] : e[2] : e[k];
                if (run.v[KH1_SV_OPOS][k] - ek < -1e-3f || run.v[KH1_SV_OPOS][k] - ek > 1e-3f) bad++;
            }
            if (fog && run.v[KH1_SV_OFOG][0] / w * 255.0f - F < -0.01f) bad++;
            if (fog && run.v[KH1_SV_OFOG][0] / w * 255.0f - F > 0.01f) bad++;
            if (tex && (run.v[KH1_SV_OTC][0] != want_s || run.v[KH1_SV_OTC][1] != want_t)) bad++;
            if (run.v[KH1_SV_OCOL][0] / w != 0.5f) bad++;
            if (run.bad || strstr(text, "float fog : TEXCOORD1") || !strstr(text, "float si : TEXCOORD4")) bad++;
            cases++;
        }
    }
    printf("shadergen_test: map: %u cases\n", cases);
    CHECK("vertex: a map shader makes P2 / P3's F from w and u_m (no fog input) and adds the scroll row to ST", !bad && cases);
}

/* #153 (natdraw.h KH1_NAT_MAP_SC): a map variant with a colour scales it by u_m[22] when u_m[23].x is 1, as nd0_vert_c
 * scales an unsigned colour (the low byte of the floored product: (f32)c x sc, FTOI0, & 0xFF), and leaves it exactly as
 * it is when u_m[23].x is 0, whatever u_m[22] holds */
static void mapsc(void) {
    static f32 um[24 * 4];
    u32 i, c, k, bad = 0, cases = 0;
    for (c = 0; c < 400; c++) {
        u32 on = c % 3 != 0, b[4];
        f32 sc[4], want[4];
        memset(um, 0, sizeof um);
        for (k = 0; k < 16; k++) um[k] = k % 5 == 0 ? 1.0f : 0.0f; /* matrix 0: the identity */
        for (k = 0; k < 4; k++) {
            b[k] = (c * 37u + k * 91u) & 0xFF;
            sc[k] = c % 7 == 0 ? 1.0f : c % 11 == 0 ? 2.5f + (f32)k : (f32)((c * 13u + k * 7u) % 300) / 128.0f;
            um[22 * 4 + k] = on ? sc[k] : 7.0f; /* (off: junk the switch must keep out) */
            {
                volatile f32 prod = (f32)b[k] * sc[k]; /* (nd0_vert_c's float product, stored: no x87 excess) */
                want[k] = on ? (f32)((u32)(s32)prod & 0xFF) : (f32)b[k];
            }
        }
        um[23 * 4] = on ? 1.0f : 0.0f;
        for (i = KH1_VERT_MAP + 1; i < KH1_VERT_SKIN5; i++) {
            kh1_shader_vert_cg(i, text, sizeof text);
            memset(&run, 0, sizeof run);
            set4(run.v[KH1_SV_POS], 3.0f, -2.0f, 0.5f, 0.0f);
            set4(run.v[KH1_SV_COL], (f32)b[0] / 255.0f, (f32)b[1] / 255.0f, (f32)b[2] / 255.0f, (f32)b[3] / 255.0f);
            set4(run.v[KH1_SV_TC], 0.25f, 0.5f, 1.0f, 0.0f);
            run.v[KH1_SV_MI][0] = 0.0f; /* (no lin: the colour not times w) */
            run.um = um;
            run.um_rows = 24;
            exec(text);
            for (k = 0; k < 4; k++) {
                volatile f32 got = run.v[KH1_SV_OCOL][k], as_is = (f32)b[k] / 255.0f; /* (stored: no x87 excess) */
                if (on ? got * 255.0f - want[k] < -1e-3f || got * 255.0f - want[k] > 1e-3f : got != as_is) bad++;
            }
            if (run.bad) bad++;
            cases++;
        }
    }
    printf("shadergen_test: mapsc: %u cases\n", cases);
    CHECK("vertex: a map shader scales its colour by u_m[22] as nd0_vert_c (low byte) when u_m[23].x is 1, else leaves it",
          !bad && cases);
}

/* ---- vertex shaders ---- */
static void vertex(void) {
    u32 i, bad = 0;
    /* the native variants' u_m: matrix 0 junk, matrix 1 a perspective-ish F (natdraw.h) */
    static const f32 um[32] = {9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9,
                               0.5f, 0.25f, 0.0f, -0.125f, 0.0f, -0.75f, 0.125f, 0.5f,
                               0.0f, 0.0f, 2.0f, 0.25f, 0.0f, 0.0f, 0.5f, 1.5f};
    for (i = 0; i < KH1_VERT_LIT; i++) { /* (0.0.42: the lit variants below) */
        KH1GpuVert g;
        f32 w = 512.0f, h = 384.0f;
        u32 b = i % KH1_VERT_NAT, nat = i >= KH1_VERT_NAT, skin = i >= KH1_VERT_SKIN;
        u32 tex = b >= 5 ? 2 : b >= 3 ? 1 : 0, fog = b && !(b & 1);
        memset(&g, 0, sizeof g);
        g.x = 100.5f;
        g.y = 300.25f;
        g.z = 0.375f;
        g.s = 0.125f;
        g.t = 0.625f;
        g.q = 2.0f;
        g.rgba[0] = 0x80;
        g.rgba[1] = 0x10;
        g.rgba[2] = 0xFF;
        g.rgba[3] = 0x40;
        g.f = 0x77;
        kh1_shader_vert_cg(i, text, sizeof text);
        memset(&run, 0, sizeof run);
        set4(run.v[KH1_SV_POS], g.x, g.y, g.z, skin ? 1.0f : 0.0f); /* a skinned one's w: the first bone's weight */
        run.v[KH1_SV_MI2][0] = 0.0f; /* 2026-11-01: a one-bone skinned vertex: pos2 0 (the junk matrix 0 adds nothing) */
        set4(run.v[KH1_SV_COL], g.rgba[0] / 255.0f, g.rgba[1] / 255.0f, g.rgba[2] / 255.0f, g.rgba[3] / 255.0f);
        set4(run.v[KH1_SV_TC], g.s, g.t, g.q, 0.0f);
        run.v[KH1_SV_FOG][0] = g.f / 255.0f;
        set4(run.v[KH1_SV_UXF], 2.0f / w, 2.0f / h, -1.0f, -1.0f); /* cmdbuf.c's per-pass slot */
        run.v[KH1_SV_MI][0] = 1.0f / 255.0f; /* pad[0] = 1 as U8N */
        run.um = um;
        run.um_rows = 8;
        exec(text);
        if (nat) { /* clip = F x (x, y, z, 1), z clamped to 0 .. w */
            const f32 *o = run.v[KH1_SV_OPOS], *m = um + 16;
            f32 e[4];
            u32 k;
            for (k = 0; k < 4; k++) e[k] = m[k * 4] * g.x + m[k * 4 + 1] * g.y + m[k * 4 + 2] * g.z + m[k * 4 + 3];
            e[2] = e[2] < 0.0f ? 0.0f : e[2] > e[3] ? e[3] : e[2];
            for (k = 0; k < 4; k++)
                if (o[k] - e[k] < -1e-3f || o[k] - e[k] > 1e-3f) bad++;
        } else {
            const f32 *o = run.v[KH1_SV_OPOS];
            f32 px = (o[0] + 1.0f) * 0.5f * w, py = (o[1] + 1.0f) * 0.5f * h, dx = px - g.x, dy = py - g.y;
            if (dx < -1e-3f || dx > 1e-3f || dy < -1e-3f || dy > 1e-3f || o[2] != g.z || o[3] != 1.0f) bad++;
        }
        {
            /* 2026-10-31: colour and fog times 1, 1 in otc.w (without mi's bit 7: below) */
            f32 wv = 1.0f, d;
            d = b ? run.v[KH1_SV_OCOL][3] - g.rgba[3] / 255.0f * wv : 0.0f;
            if (d < -1e-5f || d > 1e-5f) bad++;
            if (tex && (run.v[KH1_SV_OTC][0] != g.s || run.v[KH1_SV_OTC][1] != g.t ||
                        run.v[KH1_SV_OTC][2] != (tex == 2 ? g.q : 1.0f) || run.v[KH1_SV_OTC][3] != wv))
                bad++;
            d = fog ? run.v[KH1_SV_OFOG][0] - g.f / 255.0f * wv : 0.0f;
            if (d < -1e-5f || d > 1e-5f) bad++;
            if (run.bad) bad++;
        }
    }
    { /* 2026-10-31: mi's bit 7 (P0's vertices): z not clamped, and with a texture colour and fog times w, w in tc.w */
        u32 lb = 0;
        for (i = KH1_VERT_NAT; i < KH1_VERT_LIT; i++) {
            u32 b = (i - KH1_VERT_NAT) % KH1_VERT_NAT, tex = b >= 5 ? 2 : b >= 3 ? 1 : 0, fog = b && !(b & 1);
            const f32 *m = um + 16;
            f32 e[4], w, d;
            u32 k;
            kh1_shader_vert_cg(i, text, sizeof text);
            memset(&run, 0, sizeof run);
            set4(run.v[KH1_SV_POS], 100.5f, 300.25f, -40.0f, i >= KH1_VERT_SKIN ? 1.0f : 0.0f); /* z far below 0: clamped without the bit */
            set4(run.v[KH1_SV_COL], 0.5f, 0.25f, 0.125f, 0.75f);
            set4(run.v[KH1_SV_TC], 0.125f, 0.625f, 1.0f, 0.0f);
            run.v[KH1_SV_FOG][0] = 0.5f;
            run.v[KH1_SV_MI][0] = 129.0f / 255.0f; /* matrix 1, the bit */
            run.um = um;
            run.um_rows = 8;
            exec(text);
            for (k = 0; k < 4; k++) e[k] = m[k * 4] * 100.5f + m[k * 4 + 1] * 300.25f + m[k * 4 + 2] * -40.0f + m[k * 4 + 3];
            for (k = 0; k < 4; k++)
                if (run.v[KH1_SV_OPOS][k] - e[k] < -1e-3f || run.v[KH1_SV_OPOS][k] - e[k] > 1e-3f) lb++;
            w = tex ? e[3] : 1.0f;
            d = b ? run.v[KH1_SV_OCOL][3] - 0.75f * w : 0.0f;
            if (d < -1e-3f || d > 1e-3f) lb++;
            if (tex && (run.v[KH1_SV_OTC][3] - w < -1e-3f || run.v[KH1_SV_OTC][3] - w > 1e-3f)) lb++;
            d = fog ? run.v[KH1_SV_OFOG][0] - 0.5f * w : 0.0f;
            if (d < -1e-3f || d > 1e-3f) lb++;
            if (run.bad) lb++;
            /* 2026-10-31: col x w goes past 1.0, so never in a COLOR varying (clamped on the Vita) */
            if (b && tex && (!strstr(text, "out float4 ocol : TEXCOORD3") || strstr(text, "ocol : COLOR"))) lb++;
        }
        CHECK("vertex: native with mi's bit 7: z as computed, colour / fog times w and w in tc.w with a texture", !lb);
        { /* 2026-11-12 (natp23far, natdraw.h KH1_NAT_MI_TOP): mi's bits 7 and 6 (a P2 / P3 vertex the GS puts at its
           * largest Z): z = w x (1 - 2^-24) whatever the position's z, the matrix index 1 read past both bits, colour and
           * fog as with bit 7 alone; bit 6 clear: z as computed (below the far plane, past it, inside) */
            static const f32 zs[3] = { -40.0f, 0.375f, 900.0f };
            u32 tb = 0, zi, top;
            for (i = KH1_VERT_NAT; i < KH1_VERT_SKIN; i++)
                for (zi = 0; zi < 3; zi++)
                    for (top = 0; top < 2; top++) {
                        u32 b = (i - KH1_VERT_NAT) % KH1_VERT_NAT, tex = b >= 5 ? 2 : b >= 3 ? 1 : 0, fog = b && !(b & 1);
                        const f32 *m = um + 16;
                        f32 e[4], w, d;
                        u32 k;
                        kh1_shader_vert_cg(i, text, sizeof text);
                        memset(&run, 0, sizeof run);
                        set4(run.v[KH1_SV_POS], 100.5f, 300.25f, zs[zi], 0.0f);
                        set4(run.v[KH1_SV_COL], 0.5f, 0.25f, 0.125f, 0.75f);
                        set4(run.v[KH1_SV_TC], 0.125f, 0.625f, 1.0f, 0.0f);
                        run.v[KH1_SV_FOG][0] = 0.5f;
                        run.v[KH1_SV_MI][0] = (top ? 193.0f : 129.0f) / 255.0f;
                        run.um = um;
                        run.um_rows = 8;
                        exec(text);
                        for (k = 0; k < 4; k++)
                            e[k] = m[k * 4] * 100.5f + m[k * 4 + 1] * 300.25f + m[k * 4 + 2] * zs[zi] + m[k * 4 + 3];
                        if (top) e[2] = e[3] * 0.99999994f;
                        for (k = 0; k < 4; k++)
                            if (run.v[KH1_SV_OPOS][k] - e[k] < -1e-3f || run.v[KH1_SV_OPOS][k] - e[k] > 1e-3f) tb++;
                        if (top && run.v[KH1_SV_OPOS][2] > run.v[KH1_SV_OPOS][3]) tb++; /* (never past the GPU's plane) */
                        w = tex ? e[3] : 1.0f;
                        d = b ? run.v[KH1_SV_OCOL][3] - 0.75f * w : 0.0f;
                        if (d < -1e-3f || d > 1e-3f) tb++;
                        d = fog ? run.v[KH1_SV_OFOG][0] - 0.5f * w : 0.0f;
                        if (d < -1e-3f || d > 1e-3f) tb++;
                        if (run.bad) tb++;
                    }
            for (i = KH1_VERT_SKIN; i < KH1_VERT_PPP; i++) { /* (the other variants never read the bit) */
                kh1_shader_vert_cg(i, text, sizeof text);
                if (strstr(text, "0.99999994")) tb++;
            }
            CHECK("vertex: native with mi's bits 7 and 6: z at w x (1 - 2^-24), matrix 1, colour / fog as with bit 7", !tb);
        }
        {
            KH1ShaderKey k;
            memset(&k, 0, sizeof k);
            k.tex = 1;
            k.lin = 1;
            kh1_shader_frag_cg(&k, text, sizeof text);
            CHECK("fragment: a lin shader reads its colour from TEXCOORD3 (the native vertex shader's)",
                  strstr(text, "float4 col : TEXCOORD3") && !strstr(text, "COLOR0"));
        }
    }
    CHECK("vertex: the 21 vertex shaders (7 native, 7 skinned: F x position, z clamped) map to clip space and pass the "
          "attributes on (native, mi's bit 7 clear: as before)", !bad);
    { /* 2026-11-01: a skinned variant with two bones: u_m[mi] x pos + u_m[mi2] x pos2, the weights in the w's */
        static const f32 um2[48] = {9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9,
                                    0.5f, 0.25f, 0.0f, -0.125f, 0.0f, -0.75f, 0.125f, 0.5f,
                                    0.0f, 0.0f, 2.0f, 0.25f, 0.0f, 0.0f, 0.5f, 1.5f,
                                    -0.25f, 0.5f, 0.125f, 2.0f, 0.75f, 0.0f, -0.5f, 1.0f,
                                    0.25f, 0.125f, 1.0f, -3.0f, 0.0f, 0.0f, 0.25f, 0.5f};
        const f32 p1[4] = { 30.0f, -12.5f, 7.25f, 0.375f }, p2[4] = { -4.0f, 40.0f, 2.0f, 0.625f };
        u32 sb = 0, k;
        for (i = KH1_VERT_SKIN; i < KH1_VERT_LIT; i++) {
            f32 e[4];
            kh1_shader_vert_cg(i, text, sizeof text);
            memset(&run, 0, sizeof run);
            set4(run.v[KH1_SV_POS], p1[0], p1[1], p1[2], p1[3]);
            set4(run.v[KH1_SV_POS2], p2[0], p2[1], p2[2], p2[3]);
            run.v[KH1_SV_MI][0] = 129.0f / 255.0f; /* matrix 1, z not clamped */
            run.v[KH1_SV_MI2][0] = 2.0f / 255.0f;
            run.um = um2;
            run.um_rows = 12;
            exec(text);
            for (k = 0; k < 4; k++)
                e[k] = um2[16 + k * 4] * p1[0] + um2[16 + k * 4 + 1] * p1[1] + um2[16 + k * 4 + 2] * p1[2] + um2[16 + k * 4 + 3] * p1[3] +
                       um2[32 + k * 4] * p2[0] + um2[32 + k * 4 + 1] * p2[1] + um2[32 + k * 4 + 2] * p2[2] + um2[32 + k * 4 + 3] * p2[3];
            for (k = 0; k < 4; k++)
                if (run.v[KH1_SV_OPOS][k] - e[k] < -1e-3f || run.v[KH1_SV_OPOS][k] - e[k] > 1e-3f) sb++;
            if (run.bad) sb++;
        }
        CHECK("vertex: a skinned shader sums its two bones' matrices times their pre-weighted positions", !sb);
        /* 2026-11-07: a four-bone variant (natvb13's KH1GpuVertSk4) sums all four */
        {
            const f32 p3[4] = { 11.0f, 0.5f, -6.0f, 0.25f }, p4[4] = { -2.5f, -9.0f, 3.0f, 0.125f };
            sb = 0;
            for (i = KH1_VERT_SKIN4; i < KH1_VERT_LIT; i++) {
                f32 e[4];
                kh1_shader_vert_cg(i, text, sizeof text);
                memset(&run, 0, sizeof run);
                set4(run.v[KH1_SV_POS], p1[0], p1[1], p1[2], p1[3]);
                set4(run.v[KH1_SV_POS2], p2[0], p2[1], p2[2], p2[3]);
                set4(run.v[KH1_SV_POS3], p3[0], p3[1], p3[2], p3[3]);
                set4(run.v[KH1_SV_POS4], p4[0], p4[1], p4[2], p4[3]);
                run.v[KH1_SV_MI][0] = 129.0f / 255.0f;
                run.v[KH1_SV_MI2][0] = 2.0f / 255.0f;
                run.v[KH1_SV_MI3][0] = 1.0f / 255.0f;
                run.v[KH1_SV_MI4][0] = 2.0f / 255.0f;
                run.um = um2;
                run.um_rows = 12;
                exec(text);
                for (k = 0; k < 4; k++) {
                    const f32 *r1 = um2 + 16 + k * 4, *r2 = um2 + 32 + k * 4;
                    e[k] = r1[0] * p1[0] + r1[1] * p1[1] + r1[2] * p1[2] + r1[3] * p1[3] + r2[0] * p2[0] + r2[1] * p2[1] +
                           r2[2] * p2[2] + r2[3] * p2[3] + r1[0] * p3[0] + r1[1] * p3[1] + r1[2] * p3[2] + r1[3] * p3[3] +
                           r2[0] * p4[0] + r2[1] * p4[1] + r2[2] * p4[2] + r2[3] * p4[3];
                }
                for (k = 0; k < 4; k++)
                    if (run.v[KH1_SV_OPOS][k] - e[k] < -1e-3f || run.v[KH1_SV_OPOS][k] - e[k] > 1e-3f) sb++;
                if (run.bad) sb++;
            }
            CHECK("vertex: a four-bone skinned shader sums its four bones' matrices times their positions", !sb);
            /* 2026-11-12: a five-bone one (KH1_VERT_SKIN5): the fifth bone's index from mi45.y, its position pos5 */
            sb = 0;
            for (i = KH1_VERT_SKIN5; i < KH1_VERT_PPP; i++) {
                static const f32 p5[4] = { -0.75f, 2.5f, 0.125f, 0.0625f };
                f32 e[4];
                kh1_shader_vert_cg(i, text, sizeof text);
                memset(&run, 0, sizeof run);
                set4(run.v[KH1_SV_POS], p1[0], p1[1], p1[2], p1[3]);
                set4(run.v[KH1_SV_POS2], p2[0], p2[1], p2[2], p2[3]);
                set4(run.v[KH1_SV_POS3], p3[0], p3[1], p3[2], p3[3]);
                set4(run.v[KH1_SV_POS4], p4[0], p4[1], p4[2], p4[3]);
                set4(run.v[KH1_SV_POS5], p5[0], p5[1], p5[2], p5[3]);
                run.v[KH1_SV_MI][0] = 129.0f / 255.0f;
                run.v[KH1_SV_MI2][0] = 2.0f / 255.0f;
                run.v[KH1_SV_MI3][0] = 1.0f / 255.0f;
                set4(run.v[KH1_SV_MI45], 2.0f / 255.0f, 1.0f / 255.0f, 0.0f, 0.0f);
                run.um = um2;
                run.um_rows = 12;
                exec(text);
                for (k = 0; k < 4; k++) {
                    const f32 *r1 = um2 + 16 + k * 4, *r2 = um2 + 32 + k * 4;
                    e[k] = r1[0] * p1[0] + r1[1] * p1[1] + r1[2] * p1[2] + r1[3] * p1[3] + r2[0] * p2[0] + r2[1] * p2[1] +
                           r2[2] * p2[2] + r2[3] * p2[3] + r1[0] * p3[0] + r1[1] * p3[1] + r1[2] * p3[2] + r1[3] * p3[3] +
                           r2[0] * p4[0] + r2[1] * p4[1] + r2[2] * p4[2] + r2[3] * p4[3] + r1[0] * p5[0] + r1[1] * p5[1] +
                           r1[2] * p5[2] + r1[3] * p5[3];
                }
                for (k = 0; k < 4; k++)
                    if (run.v[KH1_SV_OPOS][k] - e[k] < -1e-3f || run.v[KH1_SV_OPOS][k] - e[k] > 1e-3f) sb++;
                if (run.bad) sb++;
            }
            CHECK("vertex: a five-bone skinned shader sums its five bones' matrices times their positions", !sb);
        }
    }
    lit();
    litscroll();
    skinbd();
    map();
    mapsc();
}

/* ---- the GXM vertex stream (vertex.h kh1_vertex_attrs) ---- */
static int same(const char *a, const char *b, u32 n) {
    u32 i;
    for (i = 0; i < n; i++)
        if (a[i] != b[i]) return 0;
    return b[n] == 0;
}
static u32 field_off_sk(const char *name) { /* 2026-11-01: the same in KH1GpuVertSk (2026-11-07: and KH1GpuVertSk4) */
    if (!strcmp(name, "pos5")) return (u32)(__SIZE_TYPE__)&((KH1GpuVertSk5 *)0)->x5; /* 2026-11-12: KH1GpuVertSk5 */
    if (!strcmp(name, "mi45")) return (u32)(__SIZE_TYPE__)&((KH1GpuVertSk5 *)0)->mi4;
    if (!strcmp(name, "pos3")) return (u32)(__SIZE_TYPE__)&((KH1GpuVertSk4 *)0)->x3;
    if (!strcmp(name, "pos4")) return (u32)(__SIZE_TYPE__)&((KH1GpuVertSk4 *)0)->x4;
    if (!strcmp(name, "mi3")) return (u32)(__SIZE_TYPE__)&((KH1GpuVertSk4 *)0)->mi3;
    if (!strcmp(name, "mi4")) return (u32)(__SIZE_TYPE__)&((KH1GpuVertSk4 *)0)->mi4;
    if (!strcmp(name, "pos2")) return (u32)(__SIZE_TYPE__)&((KH1GpuVertSk *)0)->x2;
    if (!strcmp(name, "mi2")) return (u32)(__SIZE_TYPE__)&((KH1GpuVertSk *)0)->mi2;
    if (name[0] == 'p') return (u32)(__SIZE_TYPE__)&((KH1GpuVertSk *)0)->x;
    if (name[0] == 'c') return (u32)(__SIZE_TYPE__)&((KH1GpuVertSk *)0)->rgba;
    if (name[0] == 't') return (u32)(__SIZE_TYPE__)&((KH1GpuVertSk *)0)->s;
    if (name[0] == 'm') return (u32)(__SIZE_TYPE__)&((KH1GpuVertSk *)0)->mi;
    return (u32)(__SIZE_TYPE__)&((KH1GpuVertSk *)0)->f;
}
static int lay_skin; /* layout_diff reads KH1GpuVertSk's offsets and stride */
static u32 lay_stride = KH1_VTX_STRIDE; /* 2026-11-07: the variant's (vertex.c kh1_vertex_stride) */
static int lay_ppp; /* 2026-11-17: layout_diff reads KH1GpuVertPpp's offsets (vertex.h KH1_VERT_PPP) */
static u32 field_off(const char *name) { /* where vertex.h's comment puts each input, by offsetof */
    if (lay_skin) return field_off_sk(name);
    if (lay_ppp) {
        if (name[0] == 'q') return (u32)(__SIZE_TYPE__)&((KH1GpuVertPpp *)0)->q0 + 12u * (u32)(name[1] - '0');
        if (!strcmp(name, "st")) return (u32)(__SIZE_TYPE__)&((KH1GpuVertPpp *)0)->s;
        if (!strcmp(name, "col")) return (u32)(__SIZE_TYPE__)&((KH1GpuVertPpp *)0)->rgba;
        return (u32)(__SIZE_TYPE__)&((KH1GpuVertPpp *)0)->corner;
    }
    if (!strcmp(name, "ci")) return (u32)(__SIZE_TYPE__)&((KH1GpuVertLit *)0)->pad[1]; /* 0.0.43: its colour block */
    if (!strcmp(name, "si")) return (u32)(__SIZE_TYPE__)&((KH1GpuVert *)0)->pad[1];    /* 0.0.45: a map one's scroll */
    if (name[0] == 'p') return (u32)(__SIZE_TYPE__)&((KH1GpuVert *)0)->x;
    if (name[0] == 'c') return (u32)(__SIZE_TYPE__)&((KH1GpuVert *)0)->rgba;
    if (name[0] == 't') return (u32)(__SIZE_TYPE__)&((KH1GpuVert *)0)->s;
    if (name[0] == 'm') return (u32)(__SIZE_TYPE__)&((KH1GpuVert *)0)->pad;
    if (name[0] == 'n') return (u32)(__SIZE_TYPE__)&((KH1GpuVertLit *)0)->nx; /* 0.0.42: a lit one's normal */
    return (u32)(__SIZE_TYPE__)&((KH1GpuVert *)0)->f;
}
/* the shader text's inputs (the lines "    floatN name : SEMANTIC," before the uniforms) against a table:
 * 0 when they agree */
static u32 layout_diff(const char *cg, const KH1VtxAttr *a, u32 na) {
    const char *p = cg;
    u32 n = 0, bad = 0;
    while (*p && !(p[0] == '(' && p[1] == '\n')) p++;
    if (!*p) return 1;
    p += 2;
    for (;;) {
        const char *nm;
        u32 comps = 1, len = 0, size;
        while (*p == ' ') p++;
        if (p[0] != 'f' || p[1] != 'l') break; /* "uniform ...": the inputs end */
        p += 5;                                  /* "float" */
        if (*p >= '1' && *p <= '4') comps = (u32)(*p++ - '0');
        nm = ++p;
        while (nm[len] && nm[len] != ' ') len++;
        p = nm + len;
        while (*p && *p++ != '\n') {}
        if (n >= na) { bad++; break; }
        size = a[n].format == KH1_VFMT_F32 ? 4 : 1;
        if (!same(nm, a[n].name, len) || comps != a[n].count || a[n].offset != field_off(a[n].name) ||
            a[n].offset + comps * size > lay_stride)
            bad++;
        /* the formats vertex.h gives: position and texcoords F32, colour and F U8N */
        if ((a[n].name[0] == 'p' || a[n].name[0] == 't' || a[n].name[0] == 'n' ||
             (lay_ppp && (a[n].name[0] == 'q' || a[n].name[0] == 's'))) != (a[n].format == KH1_VFMT_F32))
            bad++;
        n++;
    }
    return bad + (n != na);
}
static void layout(void) {
    u32 i, bad = 0, caught = 0;
    KH1VtxAttr a[KH1_VTX_ATTRS];
    CHECK("layout: KH1GpuVert is the stream's 32-byte stride", sizeof(KH1GpuVert) == KH1_VTX_STRIDE);
    CHECK("layout: KH1GpuVertSk is the skinned stream's 52-byte stride", sizeof(KH1GpuVertSk) == KH1_VTX_SKIN_STRIDE);
    CHECK("layout: KH1GpuVertSk4 is the four-bone stream's 88-byte stride, KH1GpuVertSk's fields where they are there",
          sizeof(KH1GpuVertSk4) == KH1_VTX_SKIN4_STRIDE && kh1_vertex_stride(KH1_VERT_SKIN4) == 88 &&
              kh1_vertex_stride(KH1_VERT_SKIN) == 52 && kh1_vertex_stride(KH1_VERT_NAT) == 32 &&
              (u32)(__SIZE_TYPE__)&((KH1GpuVertSk4 *)0)->x2 == (u32)(__SIZE_TYPE__)&((KH1GpuVertSk *)0)->x2 &&
              (u32)(__SIZE_TYPE__)&((KH1GpuVertSk4 *)0)->mi2 == (u32)(__SIZE_TYPE__)&((KH1GpuVertSk *)0)->mi2);
    CHECK("layout: KH1GpuVertSk5 is the five-bone stream's 104-byte stride, KH1GpuVertSk4's fields where they are there, "
          "mi5 after mi4", sizeof(KH1GpuVertSk5) == KH1_VTX_SKIN5_STRIDE && kh1_vertex_stride(KH1_VERT_SKIN5) == 104 &&
              kh1_vertex_stride(KH1_VERT_PPP - 1) == 104 && kh1_vertex_stride(KH1_VERT_PPP) == 64 && kh1_vertex_stride(KH1_VERT_MAP) == 32 &&
              (u32)(__SIZE_TYPE__)&((KH1GpuVertSk5 *)0)->x4 == (u32)(__SIZE_TYPE__)&((KH1GpuVertSk4 *)0)->x4 &&
              (u32)(__SIZE_TYPE__)&((KH1GpuVertSk5 *)0)->mi3 == (u32)(__SIZE_TYPE__)&((KH1GpuVertSk4 *)0)->mi3 &&
              (u32)(__SIZE_TYPE__)&((KH1GpuVertSk5 *)0)->mi4 == (u32)(__SIZE_TYPE__)&((KH1GpuVertSk4 *)0)->mi4 &&
              (u32)(__SIZE_TYPE__)&((KH1GpuVertSk5 *)0)->mi5 == 85 && (u32)(__SIZE_TYPE__)&((KH1GpuVertSk5 *)0)->x5 == 88);
    CHECK("layout: KH1GpuVertLit is the lit stream's 44-byte stride, KH1GpuVert then the normal",
          sizeof(KH1GpuVertLit) == KH1_VTX_LIT_STRIDE && kh1_vertex_stride(KH1_VERT_LIT) == 44 &&
              (u32)(__SIZE_TYPE__)&((KH1GpuVertLit *)0)->nx == 32 && (u32)(__SIZE_TYPE__)&((KH1GpuVertLit *)0)->f == 28);
    for (i = 0; i < KH1_VERT_VARIANTS; i++) {
        u32 n = kh1_vertex_attrs(i, a);
        kh1_shader_vert_cg(i, text, sizeof text);
        lay_skin = (i >= KH1_VERT_SKIN && i < KH1_VERT_LIT) || (i >= KH1_VERT_SKIN5 && i < KH1_VERT_PPP);
        lay_ppp = i == KH1_VERT_PPP;
        lay_stride = kh1_vertex_stride(i);
        if (!n || layout_diff(text, a, n)) bad++, printf("shadergen_test: layout: variant %u (%s)\n", i, kh1_vertkey_str(i));
        lay_skin = lay_ppp = 0;
        lay_stride = KH1_VTX_STRIDE;
    }
    CHECK("layout: each vertex shader's inputs are vertex.h's attributes (names, components, offsets)", !bad);
    /* the comparison sees a wrong offset and a wrong component count */
    kh1_vertex_attrs(6, a);
    kh1_shader_vert_cg(6, text, sizeof text);
    a[2].offset += 4;
    caught += layout_diff(text, a, 4) != 0;
    a[2].offset -= 4;
    a[2].count = 2;
    caught += layout_diff(text, a, 4) != 0;
    CHECK("layout: two deliberate table breaks caught", caught == 2);
    CHECK("layout: no variant past 20", kh1_vertex_attrs(KH1_VERT_VARIANTS, a) == 0);
}

/* ---- the GXM attribute arrays a port builds (vertex.h kh1_vertex_gxm_attrs) ---- */
/* A stand-in for a compiled vertex program: its inputs in the generated Cg's order, each given the next free
 * 4-register slot (the real resource indices come from psp2cgc's output; only the lookup by name matters). */
typedef struct {
    const char *name[KH1_VTX_ATTRS];
    u32 len[KH1_VTX_ATTRS], n;
} FakeProg;
static void fake_prog(FakeProg *f, const char *cg) {
    const char *p = cg;
    f->n = 0;
    while (*p && !(p[0] == '(' && p[1] == '\n')) p++;
    if (!*p) return;
    p += 2;
    for (;;) {
        while (*p == ' ') p++;
        if (p[0] != 'f' || p[1] != 'l' || f->n == KH1_VTX_ATTRS) break;
        p += 5;
        if (*p >= '1' && *p <= '4') p++;
        f->name[f->n] = ++p;
        f->len[f->n] = 0;
        while (p[f->len[f->n]] && p[f->len[f->n]] != ' ') f->len[f->n]++;
        f->n++;
        while (*p && *p++ != '\n') {}
    }
}
static s32 fake_reg_of(void *prog, const char *name) {
    FakeProg *f = (FakeProg *)prog;
    u32 i;
    for (i = 0; i < f->n; i++)
        if (same(f->name[i], name, f->len[i])) return (s32)(i * 4);
    return -1;
}
static void gxmattr(void) {
    u32 i, j, bad = 0;
    KH1VtxAttr a[KH1_VTX_ATTRS];
    KH1GxmVtxAttr g[KH1_VTX_ATTRS];
    KH1GxmVtxStream st;
    FakeProg f;
    CHECK("gxmattr: SceGxmVertexAttribute is 8 bytes, SceGxmVertexStream 4", sizeof(KH1GxmVtxAttr) == 8 && sizeof(KH1GxmVtxStream) == 4);
    for (i = 0; i < KH1_VERT_VARIANTS; i++) {
        u32 n = kh1_vertex_attrs(i, a), stride = kh1_vertex_stride(i);
        u8 used[128];
        memset(used, 0, sizeof used);
        kh1_shader_vert_cg(i, text, sizeof text);
        fake_prog(&f, text);
        memset(&st, 0, sizeof st);
        if (kh1_vertex_gxm_attrs(i, fake_reg_of, &f, g, &st) != n || n != f.n) { bad++; continue; }
        if (st.stride != stride || st.indexSource != KH1_GXM_INDEX_16BIT) bad++;
        for (j = 0; j < n; j++) {
            u32 size = g[j].format == KH1_GXM_ATTR_F32 ? 4 : 1, k;
            if (g[j].streamIndex || g[j].offset != a[j].offset || g[j].componentCount != a[j].count ||
                g[j].format != (a[j].format == KH1_VFMT_F32 ? KH1_GXM_ATTR_F32 : KH1_GXM_ATTR_U8N) ||
                g[j].regIndex != fake_reg_of(&f, a[j].name))
                bad++;
            /* the attributes' bytes inside the stride never overlap */
            if (g[j].offset + g[j].componentCount * size > stride) bad++;
            else
                for (k = 0; k < g[j].componentCount * size; k++) bad += used[g[j].offset + k]++ != 0;
        }
    }
    CHECK("gxmattr: each variant's attribute array and stream, regIndex looked up by name", !bad);
    /* a program without one of the inputs gives no table */
    kh1_shader_vert_cg(6, text, sizeof text);
    fake_prog(&f, text);
    f.n--; /* drop "fog" */
    CHECK("gxmattr: a program missing an input gives 0", kh1_vertex_gxm_attrs(6, fake_reg_of, &f, g, &st) == 0);
    CHECK("gxmattr: no variant past 20", kh1_vertex_gxm_attrs(KH1_VERT_VARIANTS, fake_reg_of, &f, g, &st) == 0);
}

/* ---- fast: the fast form against the exact one ---- */
static u32 rng = 12345;
static u32 rnd(void) { rng = rng * 1103515245u + 12345u; return rng >> 8; }
static f32 tex_s, tex_t;
static void tex_rec(void *ctx, f32 s, f32 t, f32 out[4]) { (void)ctx; tex_s = s; tex_t = t; unorm4(out, cur_texel); }
/* 0.1.1 (docs/native-plan.md "Triangles flickering on the Vita"): the Vita's GPU hands a shader its varyings and
 * texels a few ULPs off (fp16-sized errors); a fast shader must take the same alpha test there.  These nudge every
 * input of a run by a factor near 1 */
static f32 nudge = 1.0f;
static void tex_nudged(void *ctx, f32 s, f32 t, f32 out[4]) {
    u32 c;
    tex_rec(ctx, s, t, out);
    for (c = 0; c < 4; c++) out[c] *= nudge;
}
static void fast_form(void) {
    static const u8 fmts[] = { 0, KH1_TEXFMT_RGBA8, KH1_TEXFMT_P8 };
    static const u8 pres[][3] = { { 2, 3, 0 }, { 3, 2, 0 }, { 3, 3, 1 }, { 1, 3, 2 }, { 3, 2, 1 }, { 2, 4, 0 }, { 2, 2, 0 } };
    u32 i, j, cases = 0, maxd = 0, over2 = 0, bytes = 0, dmis = 0, dnear = 0, bad = 0, direct = 0, keep = 0, nudged = 0, nmis = 0, tgts = 0;
    char exact[KH1_SHADER_TEXT];
    for (i = 0; i < 3000; i++) {
        KH1ShaderKey k = key0();
        u32 pi = rnd() % 7, aref = rnd() & 0xFF;
        k.tex = fmts[rnd() % 3];
        k.tfx = rnd() & 3;
        k.tcc = rnd() & 1;
        if (k.tcc && k.tex == KH1_TEXFMT_RGBA8 && i % 3 == 0) k.tcc = KH1_TCC_TGT, tgts++; /* (a target's texel) */
        k.fst = rnd() & 1;
        k.fog = rnd() & 1;
        k.pre_a = pres[pi][0];
        k.pre_d = pres[pi][1];
        k.pre_floor = pres[pi][2];
        k.csel = rnd() % 3 == 0 ? 2 : 0;
        if (rnd() & 1) { k.discard = 1 + (rnd() & 1); k.atst = rnd() & 7; }
        if (!frag(&k)) continue;
        memcpy(exact, text, sizeof exact);
        k.fast = 1 + (rnd() & 1);
        if (!frag(&k) || !find_str(text, "fast")) { bad++; continue; }
        if (k.fast == 2 && k.tex) direct++;
        for (j = 0; j < 40; j++) {
            KH1ShaderRun e, f;
            u32 col = rnd() | rnd() << 16, q = 1 + (rnd() & 7), fg = rnd() & 0xFF, c, d, o1, o2;
            f32 tc[4], u[16];
            cur_texel = rnd() | rnd() << 16;
            if (k.tcc == KH1_TCC_TGT) cur_texel = (cur_texel & 0xFFFFFF) | kh1_blend_store_alpha((cur_texel >> 24) % 0x81) << 24; /* (what a target holds) */
            if (k.fst) q = 1; /* UV: read as it is */
            set4(tc, 0.25f * (f32)q, 0.75f * (f32)q, (f32)q, 1.0f);
            memset(u, 0, sizeof u);
            u[0] = (f32)aref;
            u[1] = (f32)(rnd() & 0xFF);
            u[5] = (f32)(rnd() & 0xFF), u[6] = (f32)(rnd() & 0xFF), u[7] = (f32)(rnd() & 0xFF);
            u[9] = u[11] = 1.0f;
            memset(&run, 0, sizeof run);
            run.tex = tex_rec;
            memcpy(run.v[KH1_SV_UA], u, sizeof u);
            unorm4(run.v[KH1_SV_COL], col);
            memcpy(run.v[KH1_SV_TC], tc, sizeof tc);
            run.v[KH1_SV_FOG][0] = fg / 255.0f;
            f = run;
            exec(exact);
            e = run;
            if (k.discard && (j & 1)) { /* AREF at the exact As: the models' usual alpha test (0x80 against 0x80) */
                run = f;
                run.v[KH1_SV_UA][0] = (f32)(reg8(e.v[KH1_SV_R4]) >> 24);
                f = run;
                exec(exact);
                e = run;
            }
            if (k.discard) { /* each input a few ULPs off either way: the same discard as the exact shader's */
                static const f32 nudges[2] = { 1.0f - 1.0f / 2048.0f, 1.0f + 1.0f / 2048.0f };
                u32 n2;
                for (n2 = 0; n2 < 2; n2++) {
                    run = f;
                    nudge = nudges[n2];
                    run.tex = tex_nudged;
                    for (c = 0; c < 4; c++) run.v[KH1_SV_COL][c] *= nudge;
                    exec(text);
                    nudged++;
                    if (run.discarded != e.discarded && !nmis++)
                        printf("shadergen_test: fast discard differs with inputs x %.6f: %s (As %02x AREF %02x)\n",
                               (double)nudge, text, reg8(e.v[KH1_SV_R4]) >> 24, (u32)e.v[KH1_SV_UA][0]);
                }
                nudge = 1.0f;
            }
            run = f;
            exec(text);
            f = run;
            cases++;
            if (k.tex && (tex_s != 0.25f || tex_t != 0.75f)) bad++; /* ST / Q read where the exact one reads */
            if (e.discarded != f.discarded) {
                /* 0.1.1: none may (0.0.97 let As one step either side of AREF go the other way: on the Vita that
                 * was whole triangles of the models dropped and back from one picture to the next) */
                u32 as = reg8(e.v[KH1_SV_R4]) >> 24, ar = (u32)e.v[KH1_SV_UA][0];
                if (as + 1 >= ar && as <= ar + 1) dnear++;
                if (!dmis++) printf("shadergen_test: fast discard differs: %s (As %02x AREF %02x)\n", text, as, ar);
                continue;
            }
            if (e.discarded) continue;
            o1 = out8(e.v[KH1_SV_OCOLOR]);
            o2 = out8(f.v[KH1_SV_OCOLOR]);
            for (c = 0; c < 4; c++) {
                s32 a = (s32)(o1 >> c * 8 & 0xFF), b = (s32)(o2 >> c * 8 & 0xFF);
                d = (u32)(a > b ? a - b : b - a);
                if (d > maxd) maxd = d;
                bytes++;
                if (d > 2) over2++;
                if (d > 8 && !keep++) printf("shadergen_test: fast byte %u: %02x against %02x\n%s", c, b, a, text);
            }
        }
    }
    { /* the forms it does not take keep the exact shader */
        KH1ShaderKey k = key0();
        k.tex = KH1_TEXFMT_A1B5G5R5;
        k.fast = 2;
        if (!frag(&k) || find_str(text, "fast")) bad++;
        k.tex = KH1_TEXFMT_RGBA8;
        k.texa = 1;
        if (!frag(&k) || find_str(text, "fast")) bad++;
        k.texa = 0;
        k.su = KH1_SHADER_CLAMP;
        if (!frag(&k) || find_str(text, "direct") || !find_str(text, "fast")) bad++;
    }
    printf("shadergen_test: fast: %u cases (%u direct keys), largest byte difference %u (%u of %u bytes more than 2), "
           "%u discards differing (%u of them one step from AREF); %u runs with nudged inputs, %u of them discarding otherwise\n",
           cases, direct, maxd, over2, bytes, dmis, dnear, nudged, nmis);
    CHECK("fast: each byte within 8 of the exact shader's (under 2 % more than 2), the same discards, the same texel",
          cases && !bad && !keep && !dmis && over2 * 50 < bytes);
    CHECK("fast: the same discards with each input a few ULPs off (the Vita's GPU; AREF at As half the time)", nudged && !nmis);
}

/* ---- 2026-11-14 (gxmrec.h fragcut): a draw whose alpha goes nowhere and whose shader takes it from TEXA ----
 * The colour bytes of the shader its key names (RGBA8 with TEXA; MODULATE by a vertex colour of 0x80, or DECAL; either
 * TCC) against those of the DECAL key with no TEXA that gxmrec.c gives it: the exact forms the same for every texel,
 * a filtered one (not a whole byte) included; the fast form the same for a whole byte, and at most one step away for a
 * filtered one (which is why fragcut=1 keeps a filtered draw in the exact form) */
static f32 fc_tex[4];
static void tex_float(void *ctx, f32 s, f32 t, f32 out[4]) { (void)ctx; (void)s; (void)t; memcpy(out, fc_tex, sizeof fc_tex); }
static void fragcut(void) {
    char was[KH1_SHADER_TEXT], cut[KH1_SHADER_TEXT];
    u32 v, j, cases = 0, bad = 0, fbad = 0, fnear = 0, fmax = 0, keys = 0;
    for (v = 0; v < 8; v++) {
        KH1ShaderKey k = key0(), c;
        u32 form;
        k.tex = KH1_TEXFMT_RGBA8;
        k.texa = 1;
        k.tfx = v & 1 ? KH1_TFX_DECAL : KH1_TFX_MODULATE;
        k.tcc = v >> 1 & 1;
        k.fst = v >> 2 & 1;
        if (!frag(&k)) { bad++; continue; }
        memcpy(was, text, sizeof was);
        c = k;
        c.texa = 0;
        c.tfx = KH1_TFX_DECAL;
        c.tcc = 1;
        if (!frag(&c) || find_str(text, "fast")) { bad++; continue; }
        memcpy(cut, text, sizeof cut);
        keys++;
        for (form = 0; form < 3; form++) {
            const char *prog = cut;
            if (form) {
                c.fast = (u8)form;
                if (!frag(&c) || !find_str(text, "fast")) { bad++; continue; }
                prog = text;
            }
            for (j = 0; j < 3000; j++) {
                KH1ShaderRun base, e;
                u32 col = 0x808080 | (rnd() & 0xFF) << 24, o1, o2, ch, q = k.fst ? 1 : 1 + (rnd() & 7);
                int whole = j % 3 != 0; /* a point sample: whole bytes; else a filter's blend of two */
                f32 tc[4], u[16];
                for (ch = 0; ch < 4; ch++) {
                    u32 a = rnd() & 0xFF, b2 = rnd() & 0xFF, w = rnd() & 0xFF;
                    fc_tex[ch] = whole ? a / 255.0f : (j % 3 == 1 ? 0.5f * (a / 255.0f) + 0.5f * (b2 / 255.0f)
                                                         : (a * (w / 255.0f) + b2 * (1.0f - w / 255.0f)) / 255.0f);
                }
                set4(tc, 0.25f * (f32)q, 0.75f * (f32)q, (f32)q, 1.0f);
                memset(u, 0, sizeof u);
                u[2] = (f32)(rnd() & 0xFF), u[3] = (f32)(rnd() & 0xFF), u[4] = (f32)(rnd() & 1); /* TA0, TA1, AEM */
                u[9] = u[11] = 1.0f;
                memset(&run, 0, sizeof run);
                run.tex = tex_float;
                memcpy(run.v[KH1_SV_UA], u, sizeof u);
                unorm4(run.v[KH1_SV_COL], col);
                memcpy(run.v[KH1_SV_TC], tc, sizeof tc);
                base = run;
                exec(was);
                e = run;
                run = base;
                exec(prog);
                if (e.discarded || run.discarded) { bad++; continue; }
                o1 = out8(e.v[KH1_SV_OCOLOR]) & 0xFFFFFF;
                o2 = out8(run.v[KH1_SV_OCOLOR]) & 0xFFFFFF;
                cases++;
                if (!form) {
                    if (o1 != o2 && !bad++) printf("shadergen_test: fragcut: %06x against %06x\n%s%s", o2, o1, was, cut);
                } else if (o1 != o2) {
                    u32 d = 0;
                    for (ch = 0; ch < 3; ch++) {
                        s32 a = (s32)(o1 >> ch * 8 & 0xFF), b2 = (s32)(o2 >> ch * 8 & 0xFF);
                        if ((u32)(a > b2 ? a - b2 : b2 - a) > d) d = (u32)(a > b2 ? a - b2 : b2 - a);
                    }
                    if (d > fmax) fmax = d;
                    if (whole) fbad++;
                    else fnear++;
                }
            }
        }
    }
    { /* shadergen.h KH1_TFX_COPY (gxmrec.h bgkeep): every channel's byte as the texel's, in each form */
        u32 form, cbad = 0, ccases = 0;
        for (form = 0; form < 3; form++) {
            KH1ShaderKey c = key0();
            c.tex = KH1_TEXFMT_RGBA8;
            c.tfx = KH1_TFX_COPY;
            c.tcc = 1;
            c.fst = 1;
            c.fast = (u8)form;
            if (!frag(&c) || !find_str(text, "tex2D(tex, tc.xy)")) { cbad++; continue; }
            for (j = 0; j < 4096; j++) {
                u32 t = j < 256 ? j * 0x01010101u : rnd() | rnd() << 16, o;
                f32 tc[4];
                unorm4(fc_tex, t);
                set4(tc, 0.25f, 0.75f, 1.0f, 1.0f);
                memset(&run, 0, sizeof run);
                run.tex = tex_float;
                unorm4(run.v[KH1_SV_COL], rnd() | rnd() << 16);
                memcpy(run.v[KH1_SV_TC], tc, sizeof tc);
                exec(text);
                o = out8(run.v[KH1_SV_OCOLOR]);
                ccases++;
                if (o != t || run.discarded) cbad++;
            }
        }
        {
            KH1ShaderKey c = key0();
            c.tex = KH1_TEXFMT_P8; /* (only an RGBA8 texture read by UV) */
            c.tfx = KH1_TFX_COPY;
            c.fst = 1;
            if (frag(&c)) cbad++;
        }
        printf("shadergen_test: copy: %u cases, %u differ\n", ccases, cbad);
        CHECK("copy: the copy shader writes the texel's four bytes as they are, in the exact and both fast forms", ccases && !cbad);
    }
    printf("shadergen_test: fragcut: %u keys, %u cases; exact forms: %u colours differ; fast forms: %u differ on whole-byte "
           "texels, %u on filtered ones (largest step %u)\n", keys, cases, bad, fbad, fnear, fmax);
    CHECK("fragcut: the DECAL key with no TEXA gives the colour bytes of the key it replaces (exact forms, any texel)",
          keys == 8 && cases && !bad);
    CHECK("fragcut: its fast forms give them too for a point-sampled texel, and stay within one step for a filtered one",
          !fbad && fmax <= 1);
}

/* 2026-11-12 (fasthalf): with kh1_shader_half the fast form declares its colour registers half4 and keeps r1, r3, r5
 * float4; the exact form keeps every register float4; the interpreter's results are unchanged (it runs the statement
 * table, not the declarations) */
extern int kh1_shader_half;
static void fast_half(void) {
    KH1ShaderKey k = key0();
    char before[KH1_SHADER_TEXT];
    k.tex = KH1_TEXFMT_P8;
    k.tcc = 1;
    k.fog = 1;
    k.discard = 1;
    k.atst = 6; /* GREATER */
    k.fast = 2;
    frag(&k);
    memcpy(before, text, sizeof before);
    CHECK("fasthalf=0: every register float4", find_str(before, "float4 r0 =") && !find_str(before, "half4"));
    kh1_shader_half = 1;
    frag(&k);
    CHECK("fasthalf: r0 r2 r4 r6 r7 half4", find_str(text, "half4 r0 =") && find_str(text, "half4 r2 =") &&
          find_str(text, "half4 r4 =") && find_str(text, "half4 r6 =") && find_str(text, "half4 r7 ="));
    CHECK("fasthalf: r1 r3 r5 float4", find_str(text, "float4 r1 =") && find_str(text, "float4 r3 =") &&
          find_str(text, "float4 r5 ="));
    k.fast = 0;
    frag(&k);
    CHECK("fasthalf: the exact form unchanged", !find_str(text, "half4"));
    kh1_shader_half = 0;
}

int main(void) {
    fast_half();
    parse();
    texfunc();
    tgttexel();
    fog();
    blend();
    atest();
    datefetch();
    dateshader();
    texfmt();
    sampler();
    vertex();
    layout();
    gxmattr();
    fetch();
    fast_form();
    fragcut();
    printf("shadergen_test: %s (%d checks)\n", fails ? "FAIL" : "PASS", checks);
    return fails != 0;
}
