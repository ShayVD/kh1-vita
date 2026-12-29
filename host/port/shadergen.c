/* The shaders as Cg source and a CPU interpreter of what is generated (include/platform/shadergen.h,
 * docs/renderer-spec.md 4.13 "Session 127"), both from the table `forms`: the generator writes each
 * statement as one of them, the interpreter matches each line back against them.  Checked by
 * tests/host/shadergen_test.c against texfunc.c, fog.c, blend.c, atest.c, texfmt.c and sampler.c.  Plain C
 * with no libc but memset / memcpy (the Vita build compiles host/port/).  Not part of the PS2 build (it lives
 * outside src/). */
#include "common.h"
#include "platform/shadergen.h"
#include "platform/vertex.h"
#include "platform/natdraw.h"
#include "platform/texfmt.h"
#include "platform/texfunc.h"

void *memset(void *, int, __SIZE_TYPE__);

/* ---- the table: each statement's right-hand side ('%' an operand), or a statement of its own ---- */
enum {
    F_MOV, F_ADD, F_SUB, F_MUL, F_MAD, F_DIV, F_FLOORMUL, F_FLOORMUL3, F_CEILMUL, F_ROUND, F_MIN, F_CLAMP,
    F_STEP, F_LERP, F_TEX, F_TEXP, F_DOTM, F_CLIP, F_COUNT
};
static const char *forms[F_COUNT] = {
    "%",                    /* F_MOV */
    "% + %",                /* F_ADD */
    "% - %",                /* F_SUB */
    "% * %",                /* F_MUL */
    "% * % + %",            /* F_MAD */
    "% / %",                /* F_DIV */
    "floor(% * %)",         /* F_FLOORMUL: the GS's >> as a floored product by a power of 2 */
    "floor(% * % * %)",     /* F_FLOORMUL3 */
    "ceil(% * %)",          /* F_CEILMUL: a negated floored product */
    "floor(% * % + %)",     /* F_ROUND: a UNORM back to its 8 bits (x 255 + 0.5) */
    "min(%, %)",            /* F_MIN */
    "clamp(%, %, %)",       /* F_CLAMP */
    "step(%, %)",           /* F_STEP: 1 where the second >= the first */
    "lerp(%, %, %)",        /* F_LERP: a select by a 0 / 1 weight */
    "tex2D(tex, %)",        /* F_TEX */
    "tex2Dproj(tex, %)",    /* F_TEXP: (x / z, y / z), the fast form's read straight from an ST / Q coordinate */
    "dot(u_m[(int)%], %)",  /* F_DOTM: a row of the native renderer's matrices (natdraw.h) times a vector */
    "clip(%)"               /* F_CLIP: a statement: discard where a component < 0 */
};
static u32 form_uses[F_COUNT];

u32 kh1_shader_forms(const char ***f, const u32 **uses) {
    *f = forms;
    *uses = form_uses;
    return F_COUNT;
}

static const char *names[KH1_SV_COUNT] = { "col", "tc", "fog", "pos", "dst", "u_a", "u_b", "u_r", "u_c", "u_xf", "r0", "r1", "r2",
                                           "r3", "r4", "r5", "r6", "r7", "ocolor", "opos", "ocol", "otc", "ofog", "mi", "mi2", "pos2",
                                           "mi3", "pos3", "mi4", "pos4", "nrm", "ci", "si", "mi45", "pos5" };
static int scalar_var(u32 i) {
    return i == KH1_SV_FOG || i == KH1_SV_OFOG || i == KH1_SV_MI || i == KH1_SV_MI2 || i == KH1_SV_MI3 || i == KH1_SV_MI4 ||
           i == KH1_SV_SI; /* (#198: ci is two lanes, the colour block and the scroll row) */
}

/* ---- the writer ---- */
typedef struct {
    char *buf;
    u32 cap, n, over;
} Gen;

static void put(Gen *g, const char *s) {
    while (*s) {
        if (g->n + 1 < g->cap) g->buf[g->n++] = *s;
        else g->over = 1;
        s++;
    }
    if (g->cap) g->buf[g->n < g->cap ? g->n : g->cap - 1] = 0;
}

/* "    dst = <form with a, b, c>;" (F_CLIP: "    clip(a);") */
static void st(Gen *g, const char *dst, u32 f, const char *a, const char *b, const char *c) {
    const char *op[3], *p;
    u32 i = 0;
    op[0] = a;
    op[1] = b;
    op[2] = c;
    put(g, "    ");
    if (f != F_CLIP) {
        put(g, dst);
        put(g, " = ");
    }
    for (p = forms[f]; *p; p++) {
        char ch[2];
        if (*p == '%') { put(g, i < 3 && op[i] ? op[i] : "?"); i++; continue; }
        ch[0] = *p;
        ch[1] = 0;
        put(g, ch);
    }
    put(g, ";\n");
}

static void regs(Gen *g) {
    u32 i;
    for (i = 0; i < 8; i++) {
        put(g, "    float4 ");
        put(g, names[KH1_SV_R0 + i]);
        put(g, " = float4(0.0, 0.0, 0.0, 0.0);\n");
    }
}

/* 2026-11-12 (docs/destiny-islands-live-views-0.0.107.md, Vita config fasthalf=; host KH1_HOST_FASTHALF): the fast form's
 * colour registers (r0, r2, r4, r6, r7: the vertex colour after its divide, the texel, the texture function, fog
 * colour, the output) declared half4, which the SGX runs at FP16; r1 (the texel coordinate), r3 and r5 (the alpha
 * test's byte steps, which pass 2048 where FP16 is no longer exact, and fog's divide) stay float4, as do the inputs, so
 * every divide by w and every coordinate is still computed in float.  The fast form already keeps colours within about
 * a step in 255 of the exact one; FP16's 11-bit mantissa holds that.  0 (the default) every register float4 */
int kh1_shader_half;
static void regs_fast(Gen *g) {
    u32 i;
    for (i = 0; i < 8; i++) {
        int h = kh1_shader_half && i != 1 && i != 3 && i != 5;
        put(g, h ? "    half4 " : "    float4 ");
        put(g, names[KH1_SV_R0 + i]);
        put(g, h ? " = half4(0.0, 0.0, 0.0, 0.0);\n" : " = float4(0.0, 0.0, 0.0, 0.0);\n");
    }
}

/* 2026-12-29 (drawstate.h KH1_TCC_TGT): a target's stored alpha to the GS's, a8 x 128 / 255 to the nearest: blend.h's
 * kh1_blend_load_alpha for every byte (a8 x 128 / 255 is never a half) */
#define TGT_ALPHA "0.50196078431"

static const char *lit(s32 v) {
    switch (v) {
    case -2: return "-2.0";
    case -1: return "-1.0";
    case 0: return "0.0";
    case 1: return "1.0";
    case 2: return "2.0";
    }
    return "3.0";
}

/* 0.0.97 (the fast form, below): the keys it takes, and those whose texel it reads straight from the interpolated
 * coordinate */
static int fast_ok(const KH1ShaderKey *k) {
    return k->fast && !k->fetch && !k->setup && !k->texa && k->tex != KH1_TEXFMT_A1B5G5R5;
}
static int fast_direct(const KH1ShaderKey *k) {
    return k->fast == 2 && k->tex && k->su != KH1_SHADER_CLAMP && k->sv != KH1_SHADER_CLAMP && k->su != KH1_SHADER_TAPS &&
           k->sv != KH1_SHADER_TAPS;
}

static void key_str(Gen *g, const KH1ShaderKey *k) {
    static const char *fmt[] = { "none", "rgba8", "a1b5g5r5", "p8", "p4" };
    static const char *tfx[] = { "modulate", "decal", "highlight", "highlight2" };
    static const char *at[] = { "never", "always", "less", "lequal", "equal", "gequal", "greater", "notequal" };
    char n[4];
    if (k->setup == 2) { put(g, "DATE clear"); return; }
    if (k->setup) { put(g, k->datm ? "DATE set-up (DATM 1)" : "DATE set-up (DATM 0)"); return; }
    if (k->tex) {
        put(g, "tex ");
        put(g, k->tex < 5 ? fmt[k->tex] : "?");
        if (k->texa) put(g, "+texa");
        put(g, " ");
        put(g, k->tfx == KH1_TFX_COPY ? "copy" : tfx[k->tfx & 3]);
        put(g, k->tcc == KH1_TCC_TGT ? " tcc-target" : k->tcc ? " tcc" : "");
        put(g, k->fst ? " uv" : " stq");
        if (k->su == KH1_SHADER_CLAMP) put(g, " clamp-u");
        if (k->sv == KH1_SHADER_CLAMP) put(g, " clamp-v");
        if (k->su == KH1_SHADER_TAPS) put(g, " region-u");
        if (k->sv == KH1_SHADER_TAPS) put(g, " region-v");
    } else {
        put(g, "flat");
    }
    if (k->fog) put(g, " fog");
    if (k->lin) put(g, " lin");
    if (fast_ok(k)) put(g, fast_direct(k) ? " fast direct" : " fast");
    if (k->discard) {
        put(g, k->discard == KH1_DISCARD_FAIL ? " discard-fail " : " discard-pass ");
        put(g, at[k->atst & 7]);
    }
    if (k->datm) put(g, k->datm == KH1_DATE_ONE ? " date 1" : " date 0");
    if (k->fetch) {
        static const char hex[] = "0123456789abcdef";
        char h[10];
        u32 i;
        put(g, k->fetch == 1 ? " fetch " : " fetch-mask");
        if (k->fetch == 1) { h[0] = hex[k->fabcd >> 4]; h[1] = hex[k->fabcd & 15]; h[2] = 0; put(g, h); }
        if (k->fpsm == 1) put(g, " ct24");
        if (k->fbm[0] | k->fbm[1] | k->fbm[2] | k->fbm[3]) {
            for (i = 0; i < 4; i++) { h[i * 2] = hex[k->fbm[3 - i] >> 4]; h[i * 2 + 1] = hex[k->fbm[3 - i] & 15]; }
            h[8] = 0;
            put(g, " fbmsk ");
            put(g, h);
        }
    }
    if (k->fetch != 1 && (k->pre_a != 2 || k->pre_d != 3)) {
        put(g, " pre ");
        n[0] = (char)('0' + k->pre_a);
        n[1] = (char)('0' + k->pre_d);
        n[2] = (char)('0' + k->pre_floor);
        n[3] = 0;
        put(g, n);
        if (k->pre_a != 2) put(g, k->csel == 2 ? " fix" : " as");
    }
}

/* a colour byte's FBMSK as a float merge: 0 written, 8 kept, 1 .. 7 the low k bits kept (*hi 0) or the
 * low k bits written and the rest kept (*hi 1); -1 another shape */
static s32 mask_shape(u32 m, u32 *hi) {
    s32 k;
    *hi = 0;
    if (!m) return 0;
    if (m == 0xFF) return 8;
    for (k = 1; k < 8; k++) {
        if (m == (1u << k) - 1) return k;
        if (m == (0xFFu & ~((1u << k) - 1))) { *hi = 1; return k; }
    }
    return -1;
}

/* the GS's blend on Cs (r4) and the target (dst): r4.xyz = clamp(((A - B) x C >> 7) + D) (blend.h kh1_blend_gs) */
static void fetch_blend(Gen *g, const KH1ShaderKey *k) {
    static const char *cs = "r4.xyz", *cd = "r3.xyz";
    u32 A = k->fabcd & 3, B = k->fabcd >> 2 & 3, C = k->fabcd >> 4 & 3, D = k->fabcd >> 6 & 3;
    const char *a = A == 0 ? cs : A == 1 ? cd : 0, *b = B == 0 ? cs : B == 1 ? cd : 0, *d = D == 0 ? cs : D == 1 ? cd : 0;
    st(g, "r3", F_MOV, "dst", 0, 0); /* Cd, and Ad read back from the 0x80 scale: (a8 x 128 + 127) / 255 */
    if (k->fpsm == 1) st(g, "r3.w", F_MOV, "128.0", 0, 0);
    else {
        st(g, "r3.w", F_MAD, "r3.w", "128.0", "127.5");
        st(g, "r3.w", F_FLOORMUL, "r3.w", "0.00392156862745098", 0);
    }
    if (A == B || (!a && !b)) st(g, "r6.xyz", F_MOV, "0.0", 0, 0);
    else if (!b) st(g, "r6.xyz", F_MOV, a, 0, 0);
    else st(g, "r6.xyz", F_SUB, a ? a : "0.0", b, 0);
    st(g, "r6.xyz", F_FLOORMUL3, "r6.xyz", C == 0 ? "r4.www" : C == 1 ? "r3.www" : "u_a.yyy", "0.0078125");
    if (d) st(g, "r6.xyz", F_ADD, "r6.xyz", d, 0);
    st(g, "r4.xyz", F_CLAMP, "r6.xyz", "0.0", "255.0");
}

/* FBMSK's bits kept from the target, on r7 (the 8-bit colour and the stored alpha) */
static void fetch_mask(Gen *g, const KH1ShaderKey *k) {
    static const char *p[8] = { 0, "0.5", "0.25", "0.125", "0.0625", "0.03125", "0.015625", "0.0078125" };
    static const char *q[8] = { 0, "2.0", "4.0", "8.0", "16.0", "32.0", "64.0", "128.0" };
    static const char *r7c[3] = { "r7.x", "r7.y", "r7.z" }, *dc[3] = { "dst.x", "dst.y", "dst.z" };
    static const char *r5c[3] = { "r5.x", "r5.y", "r5.z" }, *r6c[3] = { "r6.x", "r6.y", "r6.z" };
    u32 i, hi;
    for (i = 0; i < 3; i++) {
        s32 n = mask_shape(k->fbm[i], &hi);
        const char *x = hi ? dc[i] : r7c[i], *y = hi ? r7c[i] : dc[i];
        if (!n) continue;
        if (n == 8) { st(g, r7c[i], F_MOV, dc[i], 0, 0); continue; }
        /* x's high bits and y's low k: floor(x / 2^k) x 2^k + y - floor(y / 2^k) x 2^k */
        st(g, r5c[i], F_FLOORMUL, x, p[n], 0);
        st(g, r6c[i], F_FLOORMUL, y, p[n], 0);
        st(g, r5c[i], F_SUB, r5c[i], r6c[i], 0);
        st(g, r7c[i], F_MAD, r5c[i], q[n], y);
    }
    if (k->fbm[3] == 0xFF) st(g, "r7.w", F_MOV, "dst.w", 0, 0);
}

/* ---- 0.0.97 (plan item 6, docs/gpu-fill.md): the fast form.  The exact shader above runs the GS's integer steps in
 * floats (each UNORM back to its byte, floored products, rounded pre-scale): ~20 vector statements, half of them
 * floors (two GPU instructions each), and the texel read from a coordinate the shader computes (a dependent read,
 * which the SGX cannot start before the shader runs).  The fast form keeps the formulas and drops the steps: the
 * colours stay on the 0..1 scale (0x80 = 128 / 255), products are not floored, so a colour differs from the exact
 * one by about one step in 255 (the same for the blend's pre-scale and fog); the alpha test compares As floored once.
 * With fast 2 the texel is read from the interpolated coordinate itself (tex2D on tc.xy for UV, tex2Dproj on tc.xyz
 * for ST / Q): no clamp, no region, and the backend's view scale (u_gltex) 1.  Not for a frame read, DATE, A1B5G5R5
 * (its 5-bit steps) or TEXA (the shader's own alpha); those keep the exact form. */
u32 kh1_shader_fast(const KH1ShaderKey *k) {
    return !fast_ok(k) ? 0 : fast_direct(k) ? 2 : 1;
}
static u32 frag_fast(const KH1ShaderKey *k, Gen *g) {
    s32 pa = (s32)k->pre_a - 2, pd = (s32)k->pre_d - 2;
    int direct = fast_direct(k);
    const char *K = "1.9921875"; /* 255 / 128: a product of two 0..1 values on the GS's 0x80 = 1.0 scale */
    put(g, "// kh1-decomp fragment shader: ");
    key_str(g, k);
    put(g, "\n// generated by host/port/shadergen.c (the fast form: docs/gpu-fill.md)\nvoid main(\n");
    put(g, k->lin && k->tex ? "    float4 col : TEXCOORD3,\n" : "    float4 col : COLOR0,\n");
    if (k->tex) put(g, "    float4 tc : TEXCOORD0,\n");
    if (k->fog) put(g, "    float fog : TEXCOORD1,\n");
    if (k->tex) put(g, "    uniform sampler2D tex,\n");
    put(g, "    uniform float4 u_a,\n    uniform float4 u_b,\n    uniform float4 u_r,\n");
    if (k->tex && (k->su == KH1_SHADER_TAPS || k->sv == KH1_SHADER_TAPS)) put(g, "    uniform float4 u_c,\n");
    put(g, "    out float4 ocolor : COLOR)\n{\n");
    regs_fast(g);
    if (k->lin && k->tex) st(g, "r0", F_DIV, "col", "tc.wwww", 0);
    else st(g, "r0", F_MOV, "col", 0, 0);
    if (k->tex) {
        if (direct) {
            if (k->fst) st(g, "r2", F_TEX, "tc.xy", 0, 0);
            else st(g, "r2", F_TEXP, "tc.xyz", 0, 0);
        } else {
            if (k->fst) st(g, "r1.xy", F_MOV, "tc.xy", 0, 0);
            else st(g, "r1.xy", F_DIV, "tc.xy", "tc.zz", 0);
            if (k->su == KH1_SHADER_CLAMP) st(g, "r1.x", F_CLAMP, "r1.x", "u_r.x", "u_r.y");
            if (k->sv == KH1_SHADER_CLAMP) st(g, "r1.y", F_CLAMP, "r1.y", "u_r.z", "u_r.w");
            if (k->su == KH1_SHADER_TAPS) {
                st(g, "r5.x", F_FLOORMUL, "r1.x", "u_r.x", 0);
                st(g, "r1.x", F_MAD, "r5.x", "u_r.y", "r1.x");
                st(g, "r1.x", F_ADD, "r1.x", "u_c.z", 0);
            }
            if (k->sv == KH1_SHADER_TAPS) {
                st(g, "r5.y", F_FLOORMUL, "r1.y", "u_r.z", 0);
                st(g, "r1.y", F_MAD, "r5.y", "u_r.w", "r1.y");
                st(g, "r1.y", F_ADD, "r1.y", "u_c.w", 0);
            }
            st(g, "r2", F_TEX, "r1.xy", 0, 0);
        }
        if (k->tcc == KH1_TCC_TGT) st(g, "r2.w", F_MUL, "r2.w", TGT_ALPHA, 0);
        if ((k->tfx & 3) == KH1_TFX_DECAL) st(g, "r4.xyz", F_MOV, "r2.xyz", 0, 0);
        else {
            st(g, "r4.xyz", F_MUL, "r2.xyz", "r0.xyz", 0);
            if ((k->tfx & 3) == KH1_TFX_MODULATE) st(g, "r4.xyz", F_MUL, "r4.xyz", K, 0);
            else st(g, "r4.xyz", F_MAD, "r4.xyz", K, "r0.www");
            st(g, "r4.xyz", F_MIN, "r4.xyz", "1.0", 0);
        }
        if (!k->tcc) st(g, "r4.w", F_MOV, "r0.w", 0, 0);
        else if ((k->tfx & 3) == KH1_TFX_MODULATE) {
            st(g, "r4.w", F_MUL, "r2.w", "r0.w", 0);
            st(g, "r4.w", F_MUL, "r4.w", K, 0);
            st(g, "r4.w", F_MIN, "r4.w", "1.0", 0);
        } else if ((k->tfx & 3) == KH1_TFX_HIGHLIGHT) {
            st(g, "r4.w", F_ADD, "r2.w", "r0.w", 0);
            st(g, "r4.w", F_MIN, "r4.w", "1.0", 0);
        } else st(g, "r4.w", F_MOV, "r2.w", 0, 0);
    } else st(g, "r4", F_MOV, "r0", 0, 0);
    if (k->fog) { /* C x F + FOGCOL x (1 - F), FOGCOL's bytes in u_b.yzw */
        if (k->lin && k->tex) st(g, "r5.x", F_DIV, "fog", "tc.w", 0);
        else st(g, "r5.x", F_MOV, "fog", 0, 0);
        st(g, "r6.xyz", F_MUL, "u_b.yzw", "0.00392156862745098", 0);
        st(g, "r4.xyz", F_LERP, "r6.xyz", "r4.xyz", "r5.xxx");
    }
    if (k->discard) {
        /* 0.1.1: As exactly as the GS makes it, from At and Av each rounded to its byte (the exact form's steps, on
         * .w alone).  0.0.97 floored the unrounded product with 0.001 of a step to spare: the models' usual test is
         * As against an AREF equal to it (0x80 against 0x80), and the Vita's GPU hands the shader its colour and
         * texel a few ULPs off, so As came out 0x7F there for whole triangles, and which ones changed with the camera
         * from one picture to the next (the Dive's pedestals, Destiny Islands' boats; docs/native-plan.md "Triangles
         * flickering on the Vita").  The rounding takes errors up to half a step */
        const char *a = "r5.w";
        st(g, "r3.x", F_ROUND, "r0.w", "255.0", "0.5"); /* Av */
        if (!k->tex || !k->tcc) st(g, a, F_MOV, "r3.x", 0, 0);
        else {
            st(g, "r3.y", F_ROUND, "r2.w", "255.0", "0.5"); /* At */
            if ((k->tfx & 3) == KH1_TFX_MODULATE) {
                st(g, a, F_FLOORMUL3, "r3.y", "r3.x", "0.0078125");
                st(g, a, F_MIN, a, "255.0", 0);
            } else if ((k->tfx & 3) == KH1_TFX_HIGHLIGHT) {
                st(g, a, F_ADD, "r3.y", "r3.x", 0);
                st(g, a, F_MIN, a, "255.0", 0);
            } else st(g, a, F_MOV, "r3.y", 0, 0);
        }
        switch (k->atst & 7) {
        case KH1_ATST_NEVER: st(g, "r5.z", F_MOV, "0.0", 0, 0); break;
        case KH1_ATST_ALWAYS: st(g, "r5.z", F_MOV, "1.0", 0, 0); break;
        case KH1_ATST_LESS:
            st(g, "r5.z", F_STEP, "u_a.x", a, 0);
            st(g, "r5.z", F_SUB, "1.0", "r5.z", 0);
            break;
        case KH1_ATST_LEQUAL: st(g, "r5.z", F_STEP, a, "u_a.x", 0); break;
        case KH1_ATST_GEQUAL: st(g, "r5.z", F_STEP, "u_a.x", a, 0); break;
        case KH1_ATST_GREATER:
            st(g, "r5.z", F_STEP, a, "u_a.x", 0);
            st(g, "r5.z", F_SUB, "1.0", "r5.z", 0);
            break;
        default:
            st(g, "r5.z", F_STEP, "u_a.x", a, 0);
            st(g, "r5.y", F_STEP, a, "u_a.x", 0);
            st(g, "r5.z", F_MUL, "r5.z", "r5.y", 0);
            if ((k->atst & 7) == KH1_ATST_NOTEQUAL) st(g, "r5.z", F_SUB, "1.0", "r5.z", 0);
            break;
        }
        if (k->discard == KH1_DISCARD_FAIL) st(g, "r5.z", F_SUB, "r5.z", "0.5", 0);
        else st(g, "r5.z", F_SUB, "0.5", "r5.z", 0);
        st(g, 0, F_CLIP, "r5.z", 0, 0);
    }
    /* the pre-scale: Cs x (pre_a x C / 0x80 + pre_d), C As or FIX */
    if (pa) {
        if (k->csel == 2) st(g, "r6.w", F_MUL, "u_a.y", "0.0078125", 0);
        else st(g, "r6.w", F_MUL, "r4.w", K, 0);
        st(g, "r6.w", F_MAD, "r6.w", lit(pa), lit(pd));
        st(g, "r4.xyz", F_MUL, "r4.xyz", "r6.www", 0);
        st(g, "r4.xyz", F_CLAMP, "r4.xyz", "0.0", "1.0");
    } else if (pd != 1) {
        st(g, "r4.xyz", F_MUL, "r4.xyz", lit(pd), 0);
        st(g, "r4.xyz", F_CLAMP, "r4.xyz", "0.0", "1.0");
    }
    /* the alpha written: min(As, 0x80) on the 0x80 scale */
    st(g, "r7.xyz", F_MOV, "r4.xyz", 0, 0);
    st(g, "r7.w", F_MUL, "r4.w", K, 0);
    st(g, "r7.w", F_MIN, "r7.w", "1.0", 0);
    st(g, "ocolor", F_MOV, "r7", 0, 0);
    put(g, "}\n");
    return g->over ? 0 : g->n;
}

/* 2026-11-14 (shadergen.h KH1_TFX_COPY): the texel as it is */
static u32 frag_copy(const KH1ShaderKey *k, Gen *g) {
    put(g, "// kh1-decomp fragment shader: ");
    key_str(g, k);
    put(g, "\n// generated by host/port/shadergen.c (a copy, texel for pixel: gxmrec.h bgkeep)\nvoid main(\n");
    put(g, "    float4 col : COLOR0,\n    float4 tc : TEXCOORD0,\n    uniform sampler2D tex,\n");
    put(g, "    uniform float4 u_a,\n    uniform float4 u_b,\n    uniform float4 u_r,\n");
    put(g, "    out float4 ocolor : COLOR)\n{\n");
    regs(g);
    st(g, "r2", F_TEX, "tc.xy", 0, 0);
    st(g, "ocolor", F_MOV, "r2", 0, 0);
    put(g, "}\n");
    return g->over ? 0 : g->n;
}

u32 kh1_shader_frag_cg(const KH1ShaderKey *k, char *buf, u32 cap) {
    Gen g;
    s32 pa = (s32)k->pre_a - 2, pd = (s32)k->pre_d - 2;
    u32 i, hi;
    int nat = k->fetch && !k->setup; /* the frame read's declarations (below) */
    g.buf = buf;
    g.cap = cap;
    g.n = g.over = 0;
    if (cap) buf[0] = 0;
    if (k->tfx == KH1_TFX_COPY) return k->tex == KH1_TEXFMT_RGBA8 && k->fst && !k->setup && !k->fetch ? frag_copy(k, &g) : 0;
    if (k->datm && !k->setup && (!k->fetch || k->fpsm)) return 0; /* DATE in the draw: only with the frame read, on CT32 */
    if (k->fetch) { /* a frame read: a CT16 target, or a mask with no float form */
        if (k->fpsm == 2) return 0;
        for (i = 0; i < 3; i++)
            if (mask_shape(k->fbm[i], &hi) < 0) return 0;
        if (k->fbm[3] && k->fbm[3] != 0xFF) return 0;
    }
    if (k->fetch == 1) pa = 0, pd = 1;                                /* the shader blends itself */
    if (pa && k->csel == 1) return 0;                                 /* Cs x Ad: blend.h makes that a FETCH */
    if (fast_ok(k)) return frag_fast(k, &g);
    put(&g, "// kh1-decomp fragment shader: ");
    key_str(&g, k);
    /* a frame read is the Vita's programmable blending (session 136, from SceShaccCg's own diagnostics): the
     * entry is __nativecolor, the target's pixel a __regformat FRAGCOLOR input, and the COLOR output a
     * __regformat one of the same size, so it is written as bytes (0..255), not / 255 */
    put(&g, "\n// generated by host/port/shadergen.c (docs/renderer-spec.md 4.13 \"Session 127\")\n");
    put(&g, nat ? "__nativecolor void main(\n" : "void main(\n");
    if (k->setup == 2) {} /* the clear: stencil only (its colour mask is 0) */
    else if (k->setup) put(&g, "    float4 pos : WPOS,\n    uniform sampler2D tex,\n    uniform float4 u_xf,\n");
    else {
        /* 2026-10-31: a lin draw's colour is col x w (the native vertex shader's, below), far past 1.0: a TEXCOORD,
         * as a COLOR varying is clamped to 0 .. 1 on the Vita's GPU (P0's floor and P11's Keyblade drew black) */
        put(&g, k->lin && k->tex ? "    float4 col : TEXCOORD3,\n" : "    float4 col : COLOR0,\n");
        if (k->tex) put(&g, "    float4 tc : TEXCOORD0,\n");
        if (k->fog) put(&g, "    float fog : TEXCOORD1,\n");
        if (k->tex) put(&g, "    uniform sampler2D tex,\n");
        put(&g, "    uniform float4 u_a,\n    uniform float4 u_b,\n    uniform float4 u_r,\n");
        if (k->tex && (k->su == KH1_SHADER_TAPS || k->sv == KH1_SHADER_TAPS)) put(&g, "    uniform float4 u_c,\n"); /* the region offset */
        if (nat) put(&g, "    __regformat unsigned char4 dst : FRAGCOLOR,\n"); /* the target's pixel */
    }
    put(&g, nat ? "    out __regformat unsigned char4 ocolor : COLOR)\n{\n" : "    out float4 ocolor : COLOR)\n{\n");
    regs(&g);
    if (k->setup == 2) {
        st(&g, "ocolor", F_MOV, "r0", 0, 0);
        put(&g, "}\n");
        return g.over ? 0 : g.n;
    }
    if (k->setup) { /* the target's alpha at this pixel: 1.0 (255) is the GS's bit 7 */
        st(&g, "r1.xy", F_MUL, "pos.xy", "u_xf.xy", 0);
        st(&g, "r1.xy", F_MUL, "r1.xy", "0.5", 0);
        st(&g, "r2", F_TEX, "r1.xy", 0, 0);
        st(&g, "r2.w", F_ROUND, "r2.w", "255.0", "0.5");
        st(&g, "r5.z", F_STEP, "255.0", "r2.w", 0);
        st(&g, "r5.z", F_SUB, k->datm ? "r5.z" : "0.5", k->datm ? "0.5" : "r5.z", 0);
        st(&g, 0, F_CLIP, "r5.z", 0, 0);
        st(&g, "ocolor", F_MOV, "r0", 0, 0);
        put(&g, "}\n");
        return g.over ? 0 : g.n;
    }
    if (k->lin && k->tex) { /* 2026-10-31 (drawstate.h): col x w / w, straight across the screen */
        st(&g, "r0", F_DIV, "col", "tc.wwww", 0);
        st(&g, "r0", F_ROUND, "r0", "255.0", "0.5");
    } else {
        st(&g, "r0", F_ROUND, "col", "255.0", "0.5"); /* Cv, 0x80 = 1.0 */
    }
    if (k->tex) {
        if (k->fst) st(&g, "r1.xy", F_MOV, "tc.xy", 0, 0);
        else st(&g, "r1.xy", F_DIV, "tc.xy", "tc.zz", 0);
        if (k->su == KH1_SHADER_CLAMP) st(&g, "r1.x", F_CLAMP, "r1.x", "u_r.x", "u_r.y");
        if (k->sv == KH1_SHADER_CLAMP) st(&g, "r1.y", F_CLAMP, "r1.y", "u_r.z", "u_r.w");
        /* session 137v: REGION_REPEAT, (c & MASK) | FIX, with MASK's low run of ones as a period P and FIX's bits
         * above it added: the coordinate wrapped into [0, P / n) then moved by FIX / n (kh1_shader_uniforms).  One
         * tap: exact for point sampling (the textured points' sampler); bilinear blends across the region's
         * seam where the GS would wrap each tap */
        if (k->su == KH1_SHADER_TAPS) {
            st(&g, "r5.x", F_FLOORMUL, "r1.x", "u_r.x", 0);
            st(&g, "r1.x", F_MAD, "r5.x", "u_r.y", "r1.x");
            st(&g, "r1.x", F_ADD, "r1.x", "u_c.z", 0);
        }
        if (k->sv == KH1_SHADER_TAPS) {
            st(&g, "r5.y", F_FLOORMUL, "r1.y", "u_r.z", 0);
            st(&g, "r1.y", F_MAD, "r5.y", "u_r.w", "r1.y");
            st(&g, "r1.y", F_ADD, "r1.y", "u_c.w", 0);
        }
        st(&g, "r2", F_TEX, "r1.xy", 0, 0);
        if (k->tex == KH1_TEXFMT_A1B5G5R5) { /* the GS's 5 bits shifted up 3; the STP bit */
            st(&g, "r2.xyz", F_ROUND, "r2.xyz", "31.0", "0.5");
            st(&g, "r2.xyz", F_MUL, "r2.xyz", "8.0", 0);
            st(&g, "r2.w", F_ROUND, "r2.w", "1.0", "0.5");
        } else {
            st(&g, "r2", F_ROUND, "r2", "255.0", "0.5");
            if (k->tcc == KH1_TCC_TGT) st(&g, "r2.w", F_ROUND, "r2.w", TGT_ALPHA, "0.5");
        }
        if (k->texa) { /* A: TA1 with the bit (16-bit), else TA0, or 0 for black with AEM */
            st(&g, "r3.x", F_ADD, "r2.x", "r2.y", 0);
            st(&g, "r3.x", F_ADD, "r3.x", "r2.z", 0);
            st(&g, "r3.x", F_STEP, "r3.x", "0.0", 0);
            st(&g, "r3.x", F_MUL, "r3.x", "u_b.x", 0);
            st(&g, "r3.y", F_LERP, "u_a.z", "0.0", "r3.x");
            if (k->tex == KH1_TEXFMT_A1B5G5R5) st(&g, "r2.w", F_LERP, "r3.y", "u_a.w", "r2.w");
            else st(&g, "r2.w", F_MOV, "r3.y", 0, 0);
        }
        /* the texture function (texfunc.h), each result at most 0xFF */
        if ((k->tfx & 3) == KH1_TFX_DECAL) {
            st(&g, "r4.xyz", F_MOV, "r2.xyz", 0, 0);
        } else {
            st(&g, "r4.xyz", F_FLOORMUL3, "r2.xyz", "r0.xyz", "0.0078125");
            if ((k->tfx & 3) != KH1_TFX_MODULATE) st(&g, "r4.xyz", F_ADD, "r4.xyz", "r0.www", 0);
            st(&g, "r4.xyz", F_MIN, "r4.xyz", "255.0", 0);
        }
        if (!k->tcc) {
            st(&g, "r4.w", F_MOV, "r0.w", 0, 0);
        } else if ((k->tfx & 3) == KH1_TFX_MODULATE) {
            st(&g, "r4.w", F_FLOORMUL3, "r2.w", "r0.w", "0.0078125");
            st(&g, "r4.w", F_MIN, "r4.w", "255.0", 0);
        } else if ((k->tfx & 3) == KH1_TFX_HIGHLIGHT) {
            st(&g, "r4.w", F_ADD, "r2.w", "r0.w", 0);
            st(&g, "r4.w", F_MIN, "r4.w", "255.0", 0);
        } else {
            st(&g, "r4.w", F_MOV, "r2.w", 0, 0);
        }
    } else {
        st(&g, "r4", F_MOV, "r0", 0, 0);
    }
    if (k->fog) { /* (F x C + (0xFF - F) x FOGCOL) >> 8 (fog.h) */
        if (k->lin && k->tex) {
            st(&g, "r5.x", F_DIV, "fog", "tc.w", 0);
            st(&g, "r5.x", F_ROUND, "r5.x", "255.0", "0.5");
        } else {
            st(&g, "r5.x", F_ROUND, "fog", "255.0", "0.5");
        }
        st(&g, "r5.y", F_SUB, "255.0", "r5.x", 0);
        st(&g, "r6.xyz", F_MUL, "r4.xyz", "r5.xxx", 0);
        st(&g, "r6.xyz", F_MAD, "u_b.yzw", "r5.yyy", "r6.xyz");
        st(&g, "r4.xyz", F_FLOORMUL, "r6.xyz", "0.00390625", 0);
    }
    if (k->discard) { /* the alpha test on As against AREF (atest.h): r5.z 1 where it passes */
        switch (k->atst & 7) {
        case KH1_ATST_NEVER: st(&g, "r5.z", F_MOV, "0.0", 0, 0); break;
        case KH1_ATST_ALWAYS: st(&g, "r5.z", F_MOV, "1.0", 0, 0); break;
        case KH1_ATST_LESS:
            st(&g, "r5.z", F_STEP, "u_a.x", "r4.w", 0);
            st(&g, "r5.z", F_SUB, "1.0", "r5.z", 0);
            break;
        case KH1_ATST_LEQUAL: st(&g, "r5.z", F_STEP, "r4.w", "u_a.x", 0); break;
        case KH1_ATST_GEQUAL: st(&g, "r5.z", F_STEP, "u_a.x", "r4.w", 0); break;
        case KH1_ATST_GREATER:
            st(&g, "r5.z", F_STEP, "r4.w", "u_a.x", 0);
            st(&g, "r5.z", F_SUB, "1.0", "r5.z", 0);
            break;
        default: /* EQUAL, NOTEQUAL */
            st(&g, "r5.z", F_STEP, "u_a.x", "r4.w", 0);
            st(&g, "r5.w", F_STEP, "r4.w", "u_a.x", 0);
            st(&g, "r5.z", F_MUL, "r5.z", "r5.w", 0);
            if ((k->atst & 7) == KH1_ATST_NOTEQUAL) st(&g, "r5.z", F_SUB, "1.0", "r5.z", 0);
            break;
        }
        if (k->discard == KH1_DISCARD_FAIL) st(&g, "r5.z", F_SUB, "r5.z", "0.5", 0);
        else st(&g, "r5.z", F_SUB, "0.5", "r5.z", 0);
        st(&g, 0, F_CLIP, "r5.z", 0, 0);
    }
    if (k->datm) { /* DATE (drawstate.h KH1_DATE_*): the frame's alpha bit 7 is its stored 1.0, the byte 255; half a step of
                    * margin, as the Vita's GPU may hand a shader its inputs a few ULPs off (the alpha test's roundings) */
        st(&g, "r5.z", F_STEP, "254.5", "dst.w", 0);
        st(&g, "r5.z", F_SUB, k->datm == KH1_DATE_ONE ? "r5.z" : "0.5", k->datm == KH1_DATE_ONE ? "0.5" : "r5.z", 0);
        st(&g, 0, F_CLIP, "r5.z", 0, 0);
    }
    if (k->fetch == 1) fetch_blend(&g, k);
    /* the blend's pre-scale (blend.h): pre_a x (Cs x C / 0x80, floored or ceiled) + pre_d x Cs, clamped */
    if (pa) {
        st(&g, "r6.xyz", F_MUL, "r4.xyz", k->csel == 2 ? "u_a.yyy" : "r4.www", 0);
        if (pa != 1) st(&g, "r6.xyz", F_MUL, "r6.xyz", lit(pa), 0);
        if (k->pre_floor == 1) st(&g, "r6.xyz", F_FLOORMUL, "r6.xyz", "0.0078125", 0);
        else if (k->pre_floor == 2) st(&g, "r6.xyz", F_CEILMUL, "r6.xyz", "0.0078125", 0);
        else st(&g, "r6.xyz", F_MUL, "r6.xyz", "0.0078125", 0);
        st(&g, "r6.xyz", F_MAD, "r4.xyz", lit(pd), "r6.xyz");
        if (!k->pre_floor) st(&g, "r6.xyz", F_ROUND, "r6.xyz", "1.0", "0.5");
        st(&g, "r4.xyz", F_CLAMP, "r6.xyz", "0.0", "255.0");
    } else if (pd != 1) {
        st(&g, "r4.xyz", F_MUL, "r4.xyz", lit(pd), 0);
        st(&g, "r4.xyz", F_CLAMP, "r4.xyz", "0.0", "255.0");
    }
    /* the alpha written: min(As, 0x80) on the 0x80 scale, (As x 255 + 64) / 128 (r4 keeps the GS's colour) */
    st(&g, "r7.xyz", F_MOV, "r4.xyz", 0, 0);
    st(&g, "r7.w", F_ROUND, "r4.w", "1.9921875", "0.5");
    st(&g, "r7.w", F_MIN, "r7.w", "255.0", 0);
    if (k->fetch) fetch_mask(&g, k);
    if (nat) st(&g, "ocolor", F_MOV, "r7", 0, 0);
    else st(&g, "ocolor", F_DIV, "r7", "255.0", 0);
    put(&g, "}\n");
    return g.over ? 0 : g.n;
}

/* #294 diagnostic (Vita, b3870dbg bit 2^30 or 2^29; docs/native-b3870.md "The diagnostic quad"): a PPP vertex
 * shader that ignores what its inputs hold.  Each corner goes to a fixed corner of a square over the screen's middle
 * half (clip x, y -0.5 .. 0.5, z 0.99, w 1), corner 0 (0, 0), 1 (1, 0), 2 (0, 1), 3 (1, 1): any three distinct
 * corners make a triangle, whatever the index order.  mode 1 takes the corner from cn, mode 2 from the vertex index
 * (INDEX, mod 4).  The colour is flat white (the pass's 255) and the ST spans the texture once (0 .. 1), so a
 * modulated, additive pass still shows.  Every input and u_m stay read (a test no real value passes halves the
 * green), so the vertex layout, the stream and the uniforms are the real shader's: if this quad shows, the corners'
 * inputs are what goes wrong; if not, the draw itself is dropped.
 * Modes 3 and 4 (the corner from cn, the same quad) colour it by tests, each channel 1 (passed) or 0: mode 3 the
 * corner's own inputs as the real shader uses them (r: its position q has |x| + |y| + |z| in 1e-6 .. 1e7; g: its
 * projected w > 0; b: the real shader's drop is 0), mode 4 the uniform rows (r: rows 0-3, the projection, sum of
 * |.| in 1e-6 .. 1e7; g: row 13.x, the pass's x scale, |.| in 1e-6 .. 10; b: row 9.w, the z scale, > 0).  Mode 5 is
 * the real shader with its clip position's z and w replaced (z 0.99, w 1: the screen x, y and the drop its own).
 * Modes 6 and 7 split mode 3's drop into its terms (1: the term drops the quad): mode 6 r the cull (row 9.z x the
 * winding test), g the inner guard band (a28), b the outer (a29); mode 7 r the z band (a27), g any corner's s.z not
 * below 1e30 in size (inf or NaN included), b the same for s.x, s.y.  Mode 8: r the corner's P.x, P.y below 1e30
 * in size, g its w select g exactly 1 (P.w > 0), b P.xy / P.w divided directly below 1e30 in size.  Mode 9 is the
 * real shader with its w selects g0 .. g3 as saturate(P.w x 1e30) instead of P.w > 0 ? 1 : 0 (no comparison: a w
 * at most 1e-30 above 0 is the only one that differs) */
u32 kh1_shader_vert_ppp_dbg(u32 mode, char *buf, u32 cap);
u32 kh1_shader_vert_ppp_dbg(u32 mode, char *buf, u32 cap) {
    Gen g;
    g.buf = buf;
    g.cap = cap;
    g.n = g.over = 0;
    if (cap) buf[0] = 0;
    if (mode == 5 || mode == 9) { /* the real text with one line changed */
        static const char f5[] = " z, 1.0) * w;\n", t5[] = " 0.99, 1.0);\n",
            f9[] = "    float g0 = P0.w > 0.0 ? 1.0 : 0.0, g1 = P1.w > 0.0 ? 1.0 : 0.0, g2 = P2.w > 0.0 ? 1.0 : 0.0, g3 = P3.w > 0.0 ? 1.0 : 0.0;\n",
            t9[] = "    float g0 = saturate(P0.w * 1e30), g1 = saturate(P1.w * 1e30), g2 = saturate(P2.w * 1e30), g3 = saturate(P3.w * 1e30);\n";
        const char *from = mode == 5 ? f5 : f9, *to = mode == 5 ? t5 : t9;
        u32 n = kh1_shader_vert_cg(KH1_VERT_PPP, buf, cap), lf = mode == 5 ? sizeof f5 - 1 : sizeof f9 - 1,
            lt = mode == 5 ? sizeof t5 - 1 : sizeof t9 - 1, i, j;
        if (!n || n + lt + 1 > cap + lf) return 0;
        for (i = 0; i + lf <= n; i++) {
            for (j = 0; j < lf && buf[i + j] == from[j]; j++)
                ;
            if (j < lf) continue;
            if (lt <= lf) for (j = i + lf; j <= n; j++) buf[j - (lf - lt)] = buf[j]; /* (the rest and its 0 moved) */
            else for (j = n + 1; j-- > i + lf;) buf[j + (lt - lf)] = buf[j];
            for (j = 0; j < lt; j++) buf[i + j] = to[j];
            return n - lf + lt;
        }
        return 0;
    }
    if (mode < 1 || mode > 8) return 0;
    put(&g, "// kh1-decomp vertex shader: ");
    put(&g, kh1_vertkey_str(KH1_VERT_PPP));
    put(&g, mode == 1   ? " (#294 diagnostic quad, corner from cn)"
            : mode == 2 ? " (#294 diagnostic quad, corner from INDEX)"
            : mode == 3 ? " (#294 diagnostic quad, corner from cn, the corner's input tests)"
            : mode == 4 ? " (#294 diagnostic quad, corner from cn, the uniform tests)"
            : mode == 6 ? " (#294 diagnostic quad, corner from cn, the drop's cull and guard band terms)"
            : mode == 7 ? " (#294 diagnostic quad, corner from cn, the drop's z term and non-finite s)"
                        : " (#294 diagnostic quad, corner from cn, P.xy, the w select and the divide)");
    put(&g, "\n// generated by host/port/shadergen.c (docs/native-b3870.md)\nvoid main(\n"
            "    float3 q0 : POSITION,\n    float3 q1 : TEXCOORD4,\n    float3 q2 : TEXCOORD5,\n    float3 q3 : TEXCOORD6,\n"
            "    float4 col : COLOR0,\n    float2 st : TEXCOORD0,\n    float cn : TEXCOORD2,\n");
    if (mode == 2) put(&g, "    unsigned int vid : INDEX,\n");
    put(&g, "    uniform float4 u_m[256],\n"
            "    out float4 opos : POSITION,\n    out float4 ocol : TEXCOORD3,\n    out float4 otc : TEXCOORD0)\n{\n");
    put(&g, mode != 2 ? "    float c = floor(cn * 255.0 + 0.5);\n"
                      : "    float fv = (float)vid;\n    float c = fv - 4.0 * floor(fv * 0.25);\n");
    put(&g, "    float e1 = abs(c - 1.0) < 0.5 ? 1.0 : 0.0, e2 = abs(c - 2.0) < 0.5 ? 1.0 : 0.0, e3 = c > 2.5 ? 1.0 : 0.0;\n"
            "    float2 k = float2(e1 + e3, e2 + e3);\n"
            "    float3 one = float3(1.0, 1.0, 1.0);\n"
            "    float use = dot(abs(q0), one) + dot(abs(q1), one) + dot(abs(q2), one) + dot(abs(q3), one) +\n"
            "                dot(col, float4(1.0, 1.0, 1.0, 1.0)) + abs(st.x) + abs(st.y) + cn +\n"
            "                dot(abs(u_m[13]), float4(1.0, 1.0, 1.0, 1.0));\n"
            "    float keep = use > 1e37 ? 0.5 : 0.0;\n"
            "    opos = float4(k.x - 0.5, k.y - 0.5, 0.99, 1.0);\n"
            "    otc = float4(k.x, k.y, 1.0, 1.0);\n");
    if (mode == 3 || mode >= 6) /* (the real shader's lines for P, s and drop) */
        put(&g, "    float e0 = c < 0.5 ? 1.0 : 0.0;\n"
                "    float4 p0 = float4(q0, 1.0), p1 = float4(q1, 1.0), p2 = float4(q2, 1.0), p3 = float4(q3, 1.0);\n"
                "    float4 P0 = float4(dot(u_m[0], p0), dot(u_m[1], p0), dot(u_m[2], p0), dot(u_m[3], p0));\n"
                "    float4 P1 = float4(dot(u_m[0], p1), dot(u_m[1], p1), dot(u_m[2], p1), dot(u_m[3], p1));\n"
                "    float4 P2 = float4(dot(u_m[0], p2), dot(u_m[1], p2), dot(u_m[2], p2), dot(u_m[3], p2));\n"
                "    float4 P3 = float4(dot(u_m[0], p3), dot(u_m[1], p3), dot(u_m[2], p3), dot(u_m[3], p3));\n"
                "    float g0 = P0.w > 0.0 ? 1.0 : 0.0, g1 = P1.w > 0.0 ? 1.0 : 0.0, g2 = P2.w > 0.0 ? 1.0 : 0.0, g3 = P3.w > 0.0 ? 1.0 : 0.0;\n"
                "    float3 s0 = g0 * float3(P0.xy / (P0.w + 1.0 - g0), dot(u_m[6], p0) / dot(u_m[7], p0));\n"
                "    float3 s1 = g1 * float3(P1.xy / (P1.w + 1.0 - g1), dot(u_m[6], p1) / dot(u_m[7], p1));\n"
                "    float3 s2 = g2 * float3(P2.xy / (P2.w + 1.0 - g2), dot(u_m[6], p2) / dot(u_m[7], p2));\n"
                "    float3 s3 = g3 * float3(P3.xy / (P3.w + 1.0 - g3), dot(u_m[6], p3) / dot(u_m[7], p3));\n"
                "    float cr = (s0.x - s1.x) * (s2.y - s1.y) - (s2.x - s1.x) * (s0.y - s1.y);\n"
                "    float drop = u_m[9].z * (cr * 16.0 > -1.0 ? 1.0 : 0.0);\n"
                "    float3 d0 = s0 - u_m[8].xyz, d1 = s1 - u_m[8].xyz, d2 = s2 - u_m[8].xyz, d3 = s3 - u_m[8].xyz;\n"
                "    float3 mx = max(max(d0, d1), max(d2, d3)), mn = min(min(d0, d1), min(d2, d3));\n"
                "    float a28 = u_m[9].x, a29 = u_m[9].y, a27 = u_m[8].w;\n"
                "    drop = max(drop, (mx.x < -a28 || mx.y < -a28 || mn.x > a28 || mn.y > a28) ? 1.0 : 0.0);\n"
                "    drop = max(drop, (mx.x > a29 || mx.y > a29 || mn.x < -a29 || mn.y < -a29) ? 1.0 : 0.0);\n"
                "    drop = max(drop, (mx.z < -a27 || mn.z > a27) ? 1.0 : 0.0);\n");
    if (mode == 6)
        put(&g, "    float dc = u_m[9].z * (cr * 16.0 > -1.0 ? 1.0 : 0.0);\n"
                "    float d28 = (mx.x < -a28 || mx.y < -a28 || mn.x > a28 || mn.y > a28) ? 1.0 : 0.0;\n"
                "    float d29 = (mx.x > a29 || mx.y > a29 || mn.x < -a29 || mn.y < -a29) ? 1.0 : 0.0;\n"
                "    ocol = float4(dc, d28, d29, 1.0 - keep);\n");
    else if (mode == 7)
        put(&g, "    float dz = (mx.z < -a27 || mn.z > a27) ? 1.0 : 0.0;\n"
                "    float az = abs(s0.z) + abs(s1.z) + abs(s2.z) + abs(s3.z);\n"
                "    float axy = dot(abs(s0.xy), float2(1.0, 1.0)) + dot(abs(s1.xy), float2(1.0, 1.0)) + dot(abs(s2.xy), float2(1.0, 1.0)) +\n"
                "                dot(abs(s3.xy), float2(1.0, 1.0));\n"
                "    ocol = float4(dz, az < 1e30 ? 0.0 : 1.0, axy < 1e30 ? 0.0 : 1.0, 1.0 - keep);\n");
    else if (mode == 8)
        put(&g, "    float4 Pv = e0 * P0 + e1 * P1 + e2 * P2 + e3 * P3;\n"
                "    float gs = e0 * g0 + e1 * g1 + e2 * g2 + e3 * g3;\n"
                "    float2 dv = Pv.xy / Pv.w;\n"
                "    ocol = float4(abs(Pv.x) + abs(Pv.y) < 1e30 ? 1.0 : 0.0, abs(gs - 1.0) < 0.001 ? 1.0 : 0.0,\n"
                "                  abs(dv.x) + abs(dv.y) < 1e30 ? 1.0 : 0.0, 1.0 - keep);\n");
    else if (mode == 3)
        put(&g, "    float3 qv = e0 * q0 + e1 * q1 + e2 * q2 + e3 * q3;\n"
                "    float qa = dot(abs(qv), one);\n"
                "    float wv = e0 * P0.w + e1 * P1.w + e2 * P2.w + e3 * P3.w;\n"
                "    ocol = float4(qa > 1e-6 && qa < 1e7 ? 1.0 : 0.0, wv > 0.0 ? 1.0 : 0.0, drop < 0.5 ? 1.0 : 0.0, 1.0 - keep);\n");
    else if (mode == 4)
        put(&g, "    float4 one4 = float4(1.0, 1.0, 1.0, 1.0);\n"
                "    float ra = dot(abs(u_m[0]), one4) + dot(abs(u_m[1]), one4) + dot(abs(u_m[2]), one4) + dot(abs(u_m[3]), one4);\n"
                "    float sx = abs(u_m[13].x);\n"
                "    ocol = float4(ra > 1e-6 && ra < 1e7 ? 1.0 : 0.0, sx > 1e-6 && sx < 10.0 ? 1.0 : 0.0, u_m[9].w > 0.0 ? 1.0 : 0.0, 1.0 - keep);\n");
    else
        put(&g, "    ocol = float4(1.0, 1.0 - keep, 1.0, 1.0);\n");
    put(&g, "}\n");
    return g.over ? 0 : g.n;
}

u32 kh1_shader_vert_cg(u32 index, char *buf, u32 cap) {
    Gen g;
    u32 skin5 = index >= KH1_VERT_SKIN5 && index < KH1_VERT_PPP, map = index >= KH1_VERT_MAP && !skin5, nat = index >= KH1_VERT_NAT,
        lit = index >= KH1_VERT_LIT && index < KH1_VERT_MAP, skin = (index >= KH1_VERT_SKIN && index < KH1_VERT_LIT) || skin5,
        skin4 = (index >= KH1_VERT_SKIN4 && index < KH1_VERT_LIT) || skin5, tex, fog, b,
        ztop = nat && index < KH1_VERT_SKIN; /* (P0's form: P2 / P3's payloads) */
    const char *col = "col", *fogv = "fog", *tcv = "tc.xy";
    g.buf = buf;
    g.cap = cap;
    g.n = g.over = 0;
    if (cap) buf[0] = 0;
    if (index >= KH1_VERT_VARIANTS) return 0;
    put(&g, "// kh1-decomp vertex shader: ");
    put(&g, kh1_vertkey_str(index));
    if (index == KH1_VERT_PPP) {
        /* 2026-11-17 (docs/native-b3870.md G3b; b3870mesh.c kh1_b3870_gpu_ref is this in C): PPP's flag-4 quads.  u_m
         * rows: 0-3 the projection (row i: the matrix at prm +32's i-th components, so P_i = row i . (p, 1)), 4-7 z's
         * (prm +68's, or the same), 8 the guard band's centre and a27, 9 (a28, a29, the cull flag, Z x 2^-bits x 16),
         * 10 the colour scale (/ 128), 11 its offset, 12 the scroll (o0, o1), 13 the pass's mapping (ax, ay, bx, by:
         * clip = (ax sx + bx, ay sy + by) x w).  Each corner projected (w <= 0: the builder's (0, 0, 0, 1)), the quad
         * dropped on the builder's tests (all four vertices outside the clip volume), this corner's clip position,
         * colour (x w: lin, the GS's screen-space colour) and ST (/ 4096, the GPU's perspective) */
        put(&g, "\n// generated by host/port/shadergen.c (docs/native-b3870.md)\nvoid main(\n"
                "    float3 q0 : POSITION,\n    float3 q1 : TEXCOORD4,\n    float3 q2 : TEXCOORD5,\n    float3 q3 : TEXCOORD6,\n"
                "    float4 col : COLOR0,\n    float2 st : TEXCOORD0,\n    float cn : TEXCOORD2,\n    uniform float4 u_m[256],\n"
                "    out float4 opos : POSITION,\n    out float4 ocol : TEXCOORD3,\n    out float4 otc : TEXCOORD0)\n{\n"
                "    float4 p0 = float4(q0, 1.0), p1 = float4(q1, 1.0), p2 = float4(q2, 1.0), p3 = float4(q3, 1.0);\n"
                "    float4 P0 = float4(dot(u_m[0], p0), dot(u_m[1], p0), dot(u_m[2], p0), dot(u_m[3], p0));\n"
                "    float4 P1 = float4(dot(u_m[0], p1), dot(u_m[1], p1), dot(u_m[2], p1), dot(u_m[3], p1));\n"
                "    float4 P2 = float4(dot(u_m[0], p2), dot(u_m[1], p2), dot(u_m[2], p2), dot(u_m[3], p2));\n"
                "    float4 P3 = float4(dot(u_m[0], p3), dot(u_m[1], p3), dot(u_m[2], p3), dot(u_m[3], p3));\n"
                "    float g0 = P0.w > 0.0 ? 1.0 : 0.0, g1 = P1.w > 0.0 ? 1.0 : 0.0, g2 = P2.w > 0.0 ? 1.0 : 0.0, g3 = P3.w > 0.0 ? 1.0 : 0.0;\n"
                "    float3 s0 = g0 * float3(P0.xy / (P0.w + 1.0 - g0), dot(u_m[6], p0) / dot(u_m[7], p0));\n"
                "    float3 s1 = g1 * float3(P1.xy / (P1.w + 1.0 - g1), dot(u_m[6], p1) / dot(u_m[7], p1));\n"
                "    float3 s2 = g2 * float3(P2.xy / (P2.w + 1.0 - g2), dot(u_m[6], p2) / dot(u_m[7], p2));\n"
                "    float3 s3 = g3 * float3(P3.xy / (P3.w + 1.0 - g3), dot(u_m[6], p3) / dot(u_m[7], p3));\n"
                "    float cr = (s0.x - s1.x) * (s2.y - s1.y) - (s2.x - s1.x) * (s0.y - s1.y);\n"
                "    float drop = u_m[9].z * (cr * 16.0 > -1.0 ? 1.0 : 0.0);\n"
                "    float3 d0 = s0 - u_m[8].xyz, d1 = s1 - u_m[8].xyz, d2 = s2 - u_m[8].xyz, d3 = s3 - u_m[8].xyz;\n"
                "    float3 mx = max(max(d0, d1), max(d2, d3)), mn = min(min(d0, d1), min(d2, d3));\n"
                "    float a28 = u_m[9].x, a29 = u_m[9].y, a27 = u_m[8].w;\n"
                "    drop = max(drop, (mx.x < -a28 || mx.y < -a28 || mn.x > a28 || mn.y > a28) ? 1.0 : 0.0);\n"
                "    drop = max(drop, (mx.x > a29 || mx.y > a29 || mn.x < -a29 || mn.y < -a29) ? 1.0 : 0.0);\n"
                "    drop = max(drop, (mx.z < -a27 || mn.z > a27) ? 1.0 : 0.0);\n"
                "    float c = floor(cn * 255.0 + 0.5);\n"
                "    float e0 = c < 0.5 ? 1.0 : 0.0, e1 = abs(c - 1.0) < 0.5 ? 1.0 : 0.0, e2 = abs(c - 2.0) < 0.5 ? 1.0 : 0.0, e3 = c > 2.5 ? 1.0 : 0.0;\n"
                "    float3 sv = e0 * s0 + e1 * s1 + e2 * s2 + e3 * s3;\n"
                "    float gv = e0 * g0 + e1 * g1 + e2 * g2 + e3 * g3;\n"
                "    float w = gv * (e0 * P0.w + e1 * P1.w + e2 * P2.w + e3 * P3.w) + 1.0 - gv;\n"
                "    float z = clamp(sv.z * u_m[9].w, 0.0, 1.0);\n"
                "    opos = float4(u_m[13].x * sv.x + u_m[13].z, u_m[13].y * sv.y + u_m[13].w, z, 1.0) * w;\n"
                "    opos = drop > 0.5 ? float4(4.0, 4.0, 4.0, 1.0) : opos;\n"
                "    float4 cc = floor(clamp(floor(col * 255.0 + 0.5) * u_m[10] + u_m[11], float4(0.0, 0.0, 0.0, 1.0), float4(255.0, 255.0, 255.0, 255.0)));\n"
                "    ocol = cc * (1.0 / 255.0) * w;\n"
                "    otc = float4((st + u_m[12].xy) * (1.0 / 4096.0), 1.0, w);\n"
                "}\n");
        return g.over ? 0 : g.n;
    }
    if (skin5) index -= KH1_VERT_SKIN5;
    else if (map) index -= KH1_VERT_MAP;
    else if (lit) index -= KH1_VERT_LIT;
    else if (skin4) index -= KH1_VERT_SKIN4;
    else if (skin) index -= KH1_VERT_SKIN;
    else if (nat) index -= KH1_VERT_NAT;
    tex = index >= 5 ? KH1_VTX_STQ : index >= 3 ? KH1_VTX_UV : KH1_VTX_NONE;
    fog = index && !(index & 1) ? 1 : 0;
    put(&g, "\n// generated by host/port/shadergen.c (docs/renderer-spec.md 4.13 \"Session 127\")\nvoid main(\n");
    put(&g, skin ? "    float4 pos : POSITION,\n" : "    float3 pos : POSITION,\n");
    if (index && !lit) put(&g, "    float4 col : COLOR0,\n"); /* (0.0.42: a lit variant computes its colour) */
    if (tex) put(&g, tex == KH1_VTX_STQ ? "    float3 tc : TEXCOORD0,\n" : "    float2 tc : TEXCOORD0,\n"); /* vertex.h kh1_vertex_attrs */
    if (fog && !map) put(&g, "    float fog : TEXCOORD1,\n"); /* (0.0.45: a map variant computes its F) */
    if (nat) put(&g, "    float mi : TEXCOORD2,\n");
    if (map) put(&g, "    float si : TEXCOORD4,\n");
    if (lit) put(&g, "    float3 nrm : TEXCOORD4,\n    float2 ci : TEXCOORD5,\n"); /* (#198: ci.y the scroll row) */
    if (skin) put(&g, "    float mi2 : TEXCOORD4,\n    float4 pos2 : TEXCOORD5,\n");
    if (skin5) /* 2026-11-12: mi4 and mi5 one float2 (KH1GpuVertSk5's two bytes), pos5 the one TEXCOORD left (3) */
        put(&g, "    float mi3 : TEXCOORD6,\n    float4 pos3 : TEXCOORD7,\n    float2 mi45 : TEXCOORD8,\n    float4 pos4 : TEXCOORD9,\n"
                "    float4 pos5 : TEXCOORD3,\n");
    else if (skin4)
        put(&g, "    float mi3 : TEXCOORD6,\n    float4 pos3 : TEXCOORD7,\n    float mi4 : TEXCOORD8,\n    float4 pos4 : TEXCOORD9,\n");
    if (nat) put(&g, "    uniform float4 u_m[256],\n    out float4 opos : POSITION"); /* (KH1_NAT_MATS x 4 rows) */
    else put(&g, "    uniform float4 u_xf,\n    out float4 opos : POSITION");
    /* 2026-10-31: a native textured variant's colour is col x w (with mi's bit 7), and its fragment shader is always
     * lin (cmdbuf.c kh1_cmd_native): a TEXCOORD, never clamped; the lin fragment shader's col matches it */
    if (index) put(&g, nat && tex ? ",\n    out float4 ocol : TEXCOORD3" : ",\n    out float4 ocol : COLOR0");
    if (tex) put(&g, ",\n    out float4 otc : TEXCOORD0");
    if (fog) put(&g, ",\n    out float ofog : TEXCOORD1");
    put(&g, ")\n{\n");
    if (nat) {
        /* natdraw.h: clip = F x (pos, 1), F the 4 rows at u_m[4 mi]; z clamped to 0 .. w (the GS clamps Z) but with
         * mi's bit 7 */
        regs(&g);
        if (skin) st(&g, "r0", F_MOV, "pos", 0, 0);
        else {
            st(&g, "r0.xyz", F_MOV, "pos.xyz", 0, 0);
            st(&g, "r0.w", F_MOV, "1.0", 0, 0);
        }
        st(&g, "r1.x", F_ROUND, "mi", "255.0", "0.5");
        /* 2026-10-31: mi's bit 7 (natdraw.h, P0's vertices) leaves z as it is, for the GPU to clip at 0 and w as
         * the VU's own clipper would at its near and far planes */
        st(&g, "r3.y", F_STEP, "128.0", "r1.x", 0);
        st(&g, "r1.x", F_MAD, "r3.y", "-128.0", "r1.x");
        if (skin) { /* 2026-11-20 (natobj13, natobj.h KH1_NAT_MI_BYDRAW): mi's bit 6 (r6.w), the colour and F the draw's */
            st(&g, "r6.w", F_STEP, "64.0", "r1.x", 0);
            st(&g, "r1.x", F_MAD, "r6.w", "-64.0", "r1.x");
        }
        if (ztop) { /* 2026-11-12 (natdraw.h KH1_NAT_MI_TOP, natp23far): mi's bit 6, z at the largest depth (r3.w) */
            st(&g, "r3.w", F_STEP, "64.0", "r1.x", 0);
            st(&g, "r1.x", F_MAD, "r3.w", "-64.0", "r1.x");
        }
        st(&g, "r1.x", F_MUL, "r1.x", "4.0", 0);
        st(&g, "r1.y", F_ADD, "r1.x", "1.0", 0);
        st(&g, "r1.z", F_ADD, "r1.x", "2.0", 0);
        st(&g, "r1.w", F_ADD, "r1.x", "3.0", 0);
        st(&g, "r2.x", F_DOTM, "r1.x", "r0", 0);
        st(&g, "r2.y", F_DOTM, "r1.y", "r0", 0);
        st(&g, "r2.z", F_DOTM, "r1.z", "r0", 0);
        st(&g, "r2.w", F_DOTM, "r1.w", "r0", 0);
        /* 2026-11-01 (natdraw.h "GPU skinning"): the second bone's matrix times its pre-weighted position, added: the
         * sum P13 forms before its divide (0 for a one-bone vertex: pos2 is 0); 2026-11-07: the four-bone variants the
         * third's and fourth's too (KH1GpuVertSk4: an unused bone's position 0) */
        for (b = 0; skin && b < (skin5 ? 4u : skin4 ? 3u : 1u); b++) {
            static const char *mis[4] = { "mi2", "mi3", "mi4", "mi45.y" }, *ps[4] = { "pos2", "pos3", "pos4", "pos5" };
            st(&g, "r4.x", F_ROUND, skin5 && b == 2 ? "mi45.x" : mis[b], "255.0", "0.5");
            st(&g, "r4.x", F_MUL, "r4.x", "4.0", 0);
            st(&g, "r4.y", F_ADD, "r4.x", "1.0", 0);
            st(&g, "r4.z", F_ADD, "r4.x", "2.0", 0);
            st(&g, "r4.w", F_ADD, "r4.x", "3.0", 0);
            st(&g, "r5.x", F_DOTM, "r4.x", ps[b], 0);
            st(&g, "r5.y", F_DOTM, "r4.y", ps[b], 0);
            st(&g, "r5.z", F_DOTM, "r4.z", ps[b], 0);
            st(&g, "r5.w", F_DOTM, "r4.w", ps[b], 0);
            st(&g, "r2", F_ADD, "r2", "r5", 0);
        }
        if (skin && index) {
            /* 2026-11-20 (natobj13): with mi's bit 6 the colour block's (natobj.c, as the lit form's: u_m[0 .. 3], row k's
             * w channel k, 0 .. 255) and its row 3's x the F; without it the vertex's (lerp by 0: as it is) */
            st(&g, "r4.x", F_MOV, "0.0", 0, 0);
            st(&g, "r4.y", F_MOV, "1.0", 0, 0);
            st(&g, "r4.z", F_MOV, "2.0", 0, 0);
            st(&g, "r4.w", F_MOV, "3.0", 0, 0);
            st(&g, "r5.x", F_MOV, "0.0", 0, 0);
            st(&g, "r5.y", F_MOV, "0.0", 0, 0);
            st(&g, "r5.z", F_MOV, "0.0", 0, 0);
            st(&g, "r5.w", F_MOV, "1.0", 0, 0);
            st(&g, "r7.x", F_DOTM, "r4.x", "r5", 0);
            st(&g, "r7.y", F_DOTM, "r4.y", "r5", 0);
            st(&g, "r7.z", F_DOTM, "r4.z", "r5", 0);
            st(&g, "r7.w", F_DOTM, "r4.w", "r5", 0);
            st(&g, "r7", F_DIV, "r7", "255.0", 0);
            st(&g, "r7", F_LERP, "col", "r7", "r6.w");
            col = "r7";
            if (fog) {
                st(&g, "r5.x", F_MOV, "1.0", 0, 0);
                st(&g, "r5.w", F_MOV, "0.0", 0, 0);
                st(&g, "r6.x", F_DOTM, "r4.w", "r5", 0);
                st(&g, "r6.z", F_LERP, "fog", "r6.x", "r6.w");
                fogv = "r6.z";
            }
        }
        if (lit && index) {
            /* 0.0.42 (natdraw.h "P12's lit entries"): P12's colour (vu1_draw.h nd12_colour).  The vertex's slot lights at
             * u_m[4 mi + 4 ..] (row k: the k-th components of its 3 light rows), so n' = max(L x n, 0); the light colours
             * and ambient at u_m[4 ci ..] (0.0.43: the run's colour block; row k: the 3 colours' k-th components and the
             * ambient's; row 3 (0, 0, 0, max(A.w, 0))), so c = C x (n', 1); RGBA = FTOI0(min(c, 255)) as bytes, here
             * UNORM as the colour input */
            st(&g, "r5.xyz", F_MOV, "nrm.xyz", 0, 0);
            st(&g, "r5.w", F_MOV, "0.0", 0, 0);
            st(&g, "r4.x", F_ADD, "r1.x", "4.0", 0);
            st(&g, "r4.y", F_ADD, "r1.x", "5.0", 0);
            st(&g, "r4.z", F_ADD, "r1.x", "6.0", 0);
            st(&g, "r6.x", F_DOTM, "r4.x", "r5", 0);
            st(&g, "r6.y", F_DOTM, "r4.y", "r5", 0);
            st(&g, "r6.z", F_DOTM, "r4.z", "r5", 0);
            st(&g, "r6.xyz", F_CLAMP, "r6.xyz", "0.0", "1000000.0");
            st(&g, "r6.w", F_MOV, "1.0", 0, 0);
            /* #279 (natdraw.c kh1_natvbgum_cb, gumcb=1): a Gummi vertex of the compact form, ci.x (X) >= floor(ci.y / 4)
             * with ci.y (Y) not 0, colours as (L x (n', 1)) times its multiplier row u_m[Y], L the 4 rows at
             * u_m[4 mi + 8] (nd_gum's order: the lit normal, then the multiplier).  Every other lit vertex (natvb12's,
             * natobj's, gumcb=0's Gummi: Y 0, or a scroll row past X's matrix) reads its colour block at u_m[4 X] and
             * a multiplier of 1 (the lerps by 0 leave it as it was).  r3.x the form (1 compact), r3.z X, r3.w Y */
            st(&g, "r3.z", F_ROUND, "ci.x", "255.0", "0.5");
            st(&g, "r3.w", F_ROUND, "ci.y", "255.0", "0.5");
            st(&g, "r4.x", F_FLOORMUL, "r3.w", "0.25", 0);
            st(&g, "r3.x", F_STEP, "r4.x", "r3.z", 0);
            st(&g, "r4.y", F_STEP, "1.0", "r3.w", 0);
            st(&g, "r3.x", F_MUL, "r3.x", "r4.y", 0);
            st(&g, "r4.y", F_ADD, "r1.x", "8.0", 0);
            st(&g, "r4.x", F_MUL, "r3.z", "4.0", 0);
            st(&g, "r4.x", F_LERP, "r4.x", "r4.y", "r3.x");
            st(&g, "r4.y", F_ADD, "r4.x", "1.0", 0);
            st(&g, "r4.z", F_ADD, "r4.x", "2.0", 0);
            st(&g, "r4.w", F_ADD, "r4.x", "3.0", 0);
            st(&g, "r7.x", F_DOTM, "r4.x", "r6", 0);
            st(&g, "r7.y", F_DOTM, "r4.y", "r6", 0);
            st(&g, "r7.z", F_DOTM, "r4.z", "r6", 0);
            st(&g, "r7.w", F_DOTM, "r4.w", "r6", 0);
            st(&g, "r0.x", F_MOV, "1.0", 0, 0);
            st(&g, "r0.y", F_MOV, "0.0", 0, 0);
            st(&g, "r0.z", F_MOV, "0.0", 0, 0);
            st(&g, "r0.w", F_MOV, "0.0", 0, 0);
            st(&g, "r5.x", F_DOTM, "r3.w", "r0", 0);
            st(&g, "r0.x", F_MOV, "0.0", 0, 0);
            st(&g, "r0.y", F_MOV, "1.0", 0, 0);
            st(&g, "r5.y", F_DOTM, "r3.w", "r0", 0);
            st(&g, "r0.y", F_MOV, "0.0", 0, 0);
            st(&g, "r0.z", F_MOV, "1.0", 0, 0);
            st(&g, "r5.z", F_DOTM, "r3.w", "r0", 0);
            st(&g, "r0.z", F_MOV, "0.0", 0, 0);
            st(&g, "r0.w", F_MOV, "1.0", 0, 0);
            st(&g, "r5.w", F_DOTM, "r3.w", "r0", 0);
            st(&g, "r0.x", F_MOV, "1.0", 0, 0);
            st(&g, "r0.y", F_MOV, "1.0", 0, 0);
            st(&g, "r0.z", F_MOV, "1.0", 0, 0);
            st(&g, "r5", F_LERP, "r0", "r5", "r3.x");
            st(&g, "r7", F_MUL, "r7", "r5", 0);
            st(&g, "r7", F_CLAMP, "r7", "0.0", "255.0");
            st(&g, "r7", F_FLOORMUL, "r7", "1.0", 0);
            st(&g, "r7", F_DIV, "r7", "255.0", 0);
            col = "r7";
            if (fog) { /* 2026-11-19 (natobjf, natobj.c no_cb_f): F from the colour block's row 3 x when its y is the
                        * mark KH1_NATOBJ_FMARK (-4096).  2026-11-20: the mark, not 1: the Gummi's lit entries (natdraw.c
                        * natvbgum) carry the game's colour block, whose row 3 x / y (its light colours' alpha) may be
                        * anything a colour is; a weight of y would have bent their fog */
                st(&g, "r5.x", F_MOV, "1.0", 0, 0);
                st(&g, "r5.y", F_MOV, "0.0", 0, 0);
                st(&g, "r5.z", F_MOV, "0.0", 0, 0);
                st(&g, "r5.w", F_MOV, "0.0", 0, 0);
                st(&g, "r6.x", F_DOTM, "r4.w", "r5", 0);
                st(&g, "r5.x", F_MOV, "0.0", 0, 0);
                st(&g, "r5.y", F_MOV, "1.0", 0, 0);
                st(&g, "r6.y", F_DOTM, "r4.w", "r5", 0);
                st(&g, "r6.z", F_STEP, "r6.y", "-4096.0", 0); /* (y <= mark) */
                st(&g, "r6.w", F_STEP, "-4096.0", "r6.y", 0); /* (y >= mark) */
                st(&g, "r6.z", F_MUL, "r6.z", "r6.w", 0);
                st(&g, "r6.z", F_LERP, "fog", "r6.x", "r6.z");
                fogv = "r6.z";
            }
        }
        if (lit && tex) {
            /* #198 (natdraw.c natvbgum, docs/tt-room10-walks.md "#198"): a Gummi vertex's UV scroll, ST plus u_m[ci.y].xy
             * where ci.y (pad[2]) is not 0 (a scroll row after the entry's colour blocks); 0, every other lit vertex's
             * (natvb12's, natobj's), adds nothing (the row read is weighted by 0) */
            /* #279: the compact form's scroll slot (X past floor(Y / 4): its matrix's row 0, u_m[4 X]); the old form's
             * row Y (the lerps by r3.x 0 leave it as it was) */
            st(&g, "r1.y", F_MUL, "r3.z", "4.0", 0);
            st(&g, "r1.y", F_LERP, "r3.w", "r1.y", "r3.x");
            st(&g, "r5.x", F_FLOORMUL, "r3.w", "0.25", 0);
            st(&g, "r5.x", F_ADD, "r5.x", "1.0", 0);
            st(&g, "r5.x", F_STEP, "r5.x", "r3.z", 0);
            st(&g, "r5.y", F_MOV, "1.0", 0, 0);
            st(&g, "r5.x", F_LERP, "r5.y", "r5.x", "r3.x");
            st(&g, "r5.y", F_STEP, "1.0", "r3.w", 0);
            st(&g, "r5.x", F_MUL, "r5.x", "r5.y", 0);
            st(&g, "r0.x", F_MOV, "1.0", 0, 0);
            st(&g, "r0.y", F_MOV, "0.0", 0, 0);
            st(&g, "r0.z", F_MOV, "0.0", 0, 0);
            st(&g, "r0.w", F_MOV, "0.0", 0, 0);
            st(&g, "r1.z", F_DOTM, "r1.y", "r0", 0);
            st(&g, "r0.x", F_MOV, "0.0", 0, 0);
            st(&g, "r0.y", F_MOV, "1.0", 0, 0);
            st(&g, "r1.w", F_DOTM, "r1.y", "r0", 0);
            st(&g, "r1.zw", F_MUL, "r1.zw", "r5.x", 0);
            st(&g, "r1.zw", F_ADD, "tc.xy", "r1.zw", 0);
            tcv = "r1.zw";
        }
        if (map && fog) {
            /* 0.0.45 (natdraw.h "P2 / P3 entries"): P2 / P3's F as nd_23_build makes it, A + B / w clamped to 0 .. 255
             * and its integer part (FTOI4, the GS's 8 bits), from u_m[4 mi + 4] = (A, B, 0, 0): (A, B) . (1, 1 / w) */
            /* 2026-11-18 (natmapc5, docs/dma-vif-native.md 1c): w taken into 10^-6 .. 10^8 first.  A vertex of a batch the
             * GPU clips whole may lie behind the eye (w <= 0), where A + B / w would flip to the other clamp and the clip
             * would blend that into the near side; with the floor it takes the near side's limit.  Every vertex drawn
             * before C5 had w > 0 (nd3_box_in / nd3_verts_in): inside the range 1 / w is unchanged to the bit, and past
             * 10^8 B / w is far under one step of F */
            st(&g, "r5.x", F_MOV, "1.0", 0, 0);
            st(&g, "r5.y", F_CLAMP, "r2.w", "0.000001", "100000000.0");
            st(&g, "r5.y", F_DIV, "1.0", "r5.y", 0);
            st(&g, "r4.x", F_ADD, "r1.x", "4.0", 0);
            st(&g, "r6.x", F_DOTM, "r4.x", "r5", 0);
            st(&g, "r6.x", F_CLAMP, "r6.x", "0.0", "255.0");
            st(&g, "r6.x", F_FLOORMUL, "r6.x", "1.0", 0);
            st(&g, "r6.x", F_DIV, "r6.x", "255.0", 0);
            fogv = "r6.x";
        }
        if (map && tex) {
            /* 0.0.45: P3's UV scroll, ST plus u_m[4 mi + 5 + si].xy (u_m[4 mi + 5] is 0: si 0, none) */
            st(&g, "r4.y", F_ROUND, "si", "255.0", "0.5");
            st(&g, "r4.y", F_ADD, "r4.y", "r1.x", 0);
            st(&g, "r4.y", F_ADD, "r4.y", "5.0", 0);
            st(&g, "r7.x", F_MOV, "1.0", 0, 0);
            st(&g, "r6.z", F_DOTM, "r4.y", "r7", 0);
            st(&g, "r7.x", F_MOV, "0.0", 0, 0);
            st(&g, "r7.y", F_MOV, "1.0", 0, 0);
            st(&g, "r6.w", F_DOTM, "r4.y", "r7", 0);
            st(&g, "r6.zw", F_ADD, "tc.xy", "r6.zw", 0);
            tcv = "r6.zw";
        }
        if (map && index) {
            /* #153 (natdraw.h KH1_NAT_MAP_SC): the colour scale u_m[4 mi + 22] when u_m[4 mi + 23].x is 1, as nd0_vert_c
             * scales an unsigned colour: the low byte of floor(byte x scale); else (0) the input as it is (lerp by 0) */
            st(&g, "r5.x", F_MOV, "1.0", 0, 0);
            st(&g, "r5.y", F_MOV, "0.0", 0, 0);
            st(&g, "r5.z", F_MOV, "0.0", 0, 0);
            st(&g, "r5.w", F_MOV, "0.0", 0, 0);
            st(&g, "r4.x", F_ADD, "r1.x", "23.0", 0);
            st(&g, "r4.w", F_DOTM, "r4.x", "r5", 0);
            st(&g, "r4.x", F_ADD, "r1.x", "22.0", 0);
            st(&g, "r7.x", F_DOTM, "r4.x", "r5", 0);
            st(&g, "r5.x", F_MOV, "0.0", 0, 0);
            st(&g, "r5.y", F_MOV, "1.0", 0, 0);
            st(&g, "r7.y", F_DOTM, "r4.x", "r5", 0);
            st(&g, "r5.y", F_MOV, "0.0", 0, 0);
            st(&g, "r5.z", F_MOV, "1.0", 0, 0);
            st(&g, "r7.z", F_DOTM, "r4.x", "r5", 0);
            st(&g, "r5.z", F_MOV, "0.0", 0, 0);
            st(&g, "r5.w", F_MOV, "1.0", 0, 0);
            st(&g, "r7.w", F_DOTM, "r4.x", "r5", 0);
            st(&g, "r5", F_ROUND, "col", "255.0", "0.5");
            st(&g, "r7", F_FLOORMUL, "r5", "r7", 0);
            st(&g, "r5", F_FLOORMUL, "r7", "0.00390625", 0);
            st(&g, "r7", F_MAD, "r5", "-256.0", "r7");
            st(&g, "r7", F_DIV, "r7", "255.0", 0);
            st(&g, "r7", F_LERP, "col", "r7", "r4.w");
            col = "r7";
        }
        st(&g, "opos.xy", F_MOV, "r2.xy", 0, 0);
        st(&g, "r3.x", F_CLAMP, "r2.z", "0.0", "r2.w");
        st(&g, "r3.z", F_SUB, "r2.z", "r3.x", 0);
        if (ztop) { /* the vertex's z (as below), or with mi's bit 6 w x the largest depth, 1 - 2^-24 (Z24's largest Z,
                     * depth.h's Z x 2^-24): the Z the GS clamps a negative one to */
            st(&g, "r3.x", F_MAD, "r3.y", "r3.z", "r3.x");
            st(&g, "r3.z", F_MUL, "r2.w", "0.99999994", 0);
            st(&g, "r3.z", F_SUB, "r3.z", "r3.x", 0);
            st(&g, "opos.z", F_MAD, "r3.w", "r3.z", "r3.x");
        } else
            st(&g, "opos.z", F_MAD, "r3.y", "r3.z", "r3.x");
        st(&g, "opos.w", F_MOV, "r2.w", 0, 0);
    } else {
        /* target pixels to clip space (vertex.h): x x 2 / w - 1, y x 2 / h - 1, w 1 */
        st(&g, "opos.xy", F_MAD, "pos.xy", "u_xf.xy", "u_xf.zw");
        st(&g, "opos.z", F_MOV, "pos.z", 0, 0);
        st(&g, "opos.w", F_MOV, "1.0", 0, 0);
    }
    if (nat && tex) { /* 2026-10-31: with mi's bit 7, colour and fog times w and w in otc.w (the fragment's lin
                       * divides them back); else times 1 and 1 */
        st(&g, "r3.w", F_SUB, "r2.w", "1.0", 0);
        st(&g, "r3.w", F_MAD, "r3.y", "r3.w", "1.0");
        if (index) st(&g, "ocol", F_MUL, col, "r3.wwww", 0);
        st(&g, "otc.xy", F_MOV, tcv, 0, 0);
        st(&g, "otc.z", F_MOV, tex == KH1_VTX_STQ ? "tc.z" : "1.0", 0, 0);
        st(&g, "otc.w", F_MOV, "r3.w", 0, 0);
        if (fog) st(&g, "ofog", F_MUL, fogv, "r3.w", 0);
    } else {
        if (index) st(&g, "ocol", F_MOV, col, 0, 0);
        if (tex) {
            st(&g, "otc.xy", F_MOV, tcv, 0, 0);
            st(&g, "otc.z", F_MOV, tex == KH1_VTX_STQ ? "tc.z" : "1.0", 0, 0);
            st(&g, "otc.w", F_MOV, "1.0", 0, 0);
        }
        if (fog) st(&g, "ofog", F_MOV, fogv, 0, 0);
    }
    put(&g, "}\n");
    return g.over ? 0 : g.n;
}

/* session 137v: a REGION_REPEAT axis's (n / P, -P / n) and FIX / n: P is 2 to the run of ones at MASK's bottom (the
 * period), FIX's bits under P are dropped (the rare mask with a hole in it reads as its low run) */
static void taps(const KH1SamplerAxis *a, f32 *pq, f32 *fix) {
    u32 p = 1;
    if (a->shader != KH1_SHADER_TAPS || !a->n) return;
    while (p < a->n && a->lo & p) p <<= 1;
    pq[0] = (f32)a->n / (f32)p;
    pq[1] = -(f32)p / (f32)a->n;
    *fix = (f32)(a->hi & (a->n - 1) & ~(p - 1)) / (f32)a->n;
}

void kh1_shader_uniforms(const KH1DrawState *d, f32 o[16]) {
    const KH1SamplerAxis *u = &d->sampler.u, *v = &d->sampler.v;
    memset(o, 0, 16 * sizeof *o);
    o[0] = (f32)d->u.aref;
    o[1] = (f32)d->u.fix;
    o[2] = (f32)d->u.ta0;
    o[3] = (f32)d->u.ta1;
    o[4] = (f32)d->u.aem;
    o[5] = (f32)(d->u.fogcol & 0xFF);
    o[6] = (f32)(d->u.fogcol >> 8 & 0xFF);
    o[7] = (f32)(d->u.fogcol >> 16 & 0xFF);
    o[8] = u->shader == KH1_SHADER_CLAMP && u->n ? (u->lo + 0.5f) / u->n : 0.0f; /* exact: n is a power of 2 */
    o[9] = u->shader == KH1_SHADER_CLAMP && u->n ? (u->hi + 0.5f) / u->n : 1.0f;
    o[10] = v->shader == KH1_SHADER_CLAMP && v->n ? (v->lo + 0.5f) / v->n : 0.0f;
    o[11] = v->shader == KH1_SHADER_CLAMP && v->n ? (v->hi + 0.5f) / v->n : 1.0f;
    o[12] = (f32)d->u.abcd;
    o[13] = (f32)d->u.psm;
    taps(u, &o[8], &o[14]);
    taps(v, &o[10], &o[15]);
}

/* ---- the interpreter ---- */
typedef struct {
    f32 c[4];
    u32 n;
} Val;

static f32 flo(f32 x) {
    s32 i = (s32)x;
    return (f32)(x < (f32)i ? i - 1 : i);
}

static int is_tok(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
}

/* a decimal literal ("255.0", "-0.5", "0.0078125"): exact for the generator's (a short decimal of a dyadic) */
static int literal(const char *s, u32 n, f32 *out) {
    u32 i = 0;
    int neg = 0;
    double v = 0.0, scale = 1.0;
    int dot = 0;
    if (i < n && s[i] == '-') { neg = 1; i++; }
    if (i == n) return 0;
    for (; i < n; i++) {
        if (s[i] == '.') { if (dot) return 0; dot = 1; continue; }
        if (s[i] < '0' || s[i] > '9') return 0;
        if (dot) { scale /= 10.0; v += (s[i] - '0') * scale; }
        else v = v * 10.0 + (s[i] - '0');
    }
    *out = (f32)(neg ? -v : v);
    return 1;
}

/* a variable's index and its swizzle (component indices, count) */
static int var(const char *s, u32 n, u32 *idx, u32 sw[4], u32 *nsw) {
    u32 i, l, j;
    for (l = 0; l < n && s[l] != '.'; l++) ;
    for (i = 0; i < KH1_SV_COUNT; i++) {
        const char *m = names[i];
        for (j = 0; j < l && m[j] && m[j] == s[j]; j++) ;
        if (j == l && !m[l]) break;
    }
    if (i == KH1_SV_COUNT) return 0;
    *idx = i;
    if (l == n) {
        *nsw = scalar_var(i) ? 1 : 4;
        for (j = 0; j < 4; j++) sw[j] = j;
        return 1;
    }
    if (n - l - 1 < 1 || n - l - 1 > 4) return 0;
    *nsw = n - l - 1;
    for (j = 0; j < *nsw; j++) {
        char c = s[l + 1 + j];
        sw[j] = c == 'x' ? 0 : c == 'y' ? 1 : c == 'z' ? 2 : c == 'w' ? 3 : 4;
        if (sw[j] > 3 || (scalar_var(i) && sw[j])) return 0;
    }
    return 1;
}

static int operand(const KH1ShaderRun *r, const char *s, u32 n, Val *v) {
    u32 idx, sw[4], ns, j;
    if (literal(s, n, &v->c[0])) {
        v->n = 1;
        return 1;
    }
    if (!var(s, n, &idx, sw, &ns)) return 0;
    v->n = ns;
    for (j = 0; j < ns; j++) v->c[j] = r->v[idx][sw[j]];
    return 1;
}

/* the components of a result from operands of sizes a and b: a scalar widens, other sizes must agree */
static int width(u32 a, u32 b, u32 *w) {
    if (a == 1 || a == b) { *w = b; return 1; }
    if (b == 1) { *w = a; return 1; }
    return 0;
}
static f32 at(const Val *v, u32 i) { return v->c[v->n == 1 ? 0 : i]; }

/* matches text s (n chars, no trailing ';') against form f; the operands into o */
static int match(const KH1ShaderRun *r, const char *s, u32 n, u32 f, Val *o, u32 *no) {
    const char *p = forms[f];
    u32 i = 0;
    *no = 0;
    for (; *p; p++) {
        if (*p == '%') {
            u32 t = i;
            while (i < n && is_tok(s[i])) i++;
            if (i == t || *no == 3 || !operand(r, s + t, i - t, &o[*no])) return 0;
            (*no)++;
            continue;
        }
        if (i == n || s[i] != *p) return 0;
        i++;
    }
    return i == n;
}

static int eval(KH1ShaderRun *r, u32 f, const Val *o, Val *out) {
    u32 i, w = o[0].n;
    if (f == F_DOTM) { /* (int) truncates, as Cg's cast does */
        s32 row = (s32)o[0].c[0];
        if (o[0].n != 1 || o[1].n != 4 || !r->um || row < 0 || (u32)row >= r->um_rows) return 0;
        out->c[0] = r->um[row * 4] * o[1].c[0] + r->um[row * 4 + 1] * o[1].c[1] + r->um[row * 4 + 2] * o[1].c[2] +
                    r->um[row * 4 + 3] * o[1].c[3];
        out->n = 1;
        return 1;
    }
    if (f == F_TEX || f == F_TEXP) {
        if (o[0].n < (f == F_TEXP ? 3u : 2u) || !r->tex) return 0;
        if (f == F_TEXP) r->tex(r->ctx, o[0].c[0] / o[0].c[2], o[0].c[1] / o[0].c[2], out->c);
        else r->tex(r->ctx, o[0].c[0], o[0].c[1], out->c);
        out->n = 4;
        return 1;
    }
    if (f != F_MOV && f != F_CLIP && !width(w, o[1].n, &w)) return 0;
    if ((f == F_MAD || f == F_FLOORMUL3 || f == F_ROUND || f == F_CLAMP || f == F_LERP) && !width(w, o[2].n, &w))
        return 0;
    out->n = w;
    for (i = 0; i < w; i++) {
        f32 a = at(&o[0], i), b = f == F_MOV || f == F_CLIP ? 0.0f : at(&o[1], i), c, v;
        c = f == F_MAD || f == F_FLOORMUL3 || f == F_ROUND || f == F_CLAMP || f == F_LERP ? at(&o[2], i) : 0.0f;
        switch (f) {
        case F_MOV: case F_CLIP: v = a; break;
        case F_ADD: v = a + b; break;
        case F_SUB: v = a - b; break;
        case F_MUL: v = a * b; break;
        case F_MAD: v = a * b + c; break;
        case F_DIV: v = a / b; break;
        case F_FLOORMUL: v = flo(a * b); break;
        case F_FLOORMUL3: v = flo(a * b * c); break;
        case F_CEILMUL: v = -flo(-(a * b)); break;
        case F_ROUND: v = flo(a * b + c); break;
        case F_MIN: v = a < b ? a : b; break;
        case F_CLAMP: v = a < b ? b : a > c ? c : a; break;
        case F_STEP: v = b >= a ? 1.0f : 0.0f; break;
        default: v = a + (b - a) * c; break; /* F_LERP */
        }
        out->c[i] = v;
    }
    return 1;
}

static int line(KH1ShaderRun *r, const char *s, u32 n) {
    Val o[3], v;
    u32 f, no, e, idx, sw[4], ns, j;
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\r')) n--;
    if (!n || s[n - 1] != ';') return 0;
    n--;
    if (n >= 5 && s[0] == 'c' && s[1] == 'l' && s[2] == 'i' && s[3] == 'p' && s[4] == '(') {
        if (!match(r, s, n, F_CLIP, o, &no) || !eval(r, F_CLIP, o, &v)) return 0;
        form_uses[F_CLIP]++;
        for (j = 0; j < v.n; j++)
            if (v.c[j] < 0.0f) r->discarded = 1;
        return 1;
    }
    for (e = 0; e + 2 < n && !(s[e] == ' ' && s[e + 1] == '=' && s[e + 2] == ' '); e++) ;
    if (e + 2 >= n || !var(s, e, &idx, sw, &ns) || idx < KH1_SV_R0) return 0; /* only registers and outputs are written */
    for (f = 0; f < F_CLIP; f++)
        if (match(r, s + e + 3, n - e - 3, f, o, &no)) break;
    if (f == F_CLIP || !eval(r, f, o, &v) || (v.n != 1 && v.n != ns)) return 0;
    form_uses[f]++;
    for (j = 0; j < ns; j++) r->v[idx][sw[j]] = v.c[v.n == 1 ? 0 : j];
    return 1;
}

void kh1_shader_run(const char *text, KH1ShaderRun *r) {
    const char *p = text;
    u32 no = 0, i;
    int body = 0, nat = 0;
    r->discarded = 0;
    r->lines = r->bad = r->bad_line = 0;
    memset(r->v[KH1_SV_R0], 0, 8 * sizeof r->v[0]); /* the registers' declarations: float4(0.0, ...) */
    while (*p) {
        const char *e = p, *s;
        while (*e && *e != '\n') e++;
        no++;
        for (s = p; s < e && *s == ' '; s++) ;
        if (!body && e - s > 14) { /* the frame read's entry: "__nativecolor void main(" */
            const char *m = "__nativecolor ";
            for (i = 0; m[i] && s[i] == m[i]; i++) ;
            if (!m[i]) nat = 1;
        }
        if (s < e && *s == '{') body = 1;
        else if (s < e && *s == '}') body = 0;
        else if (body && s < e && !(s + 1 < e && s[0] == '/' && s[1] == '/') &&
                 !(e - s > 7 && s[0] == 'f' && s[1] == 'l' && s[2] == 'o' && s[3] == 'a' && s[4] == 't' && s[5] == '4' && s[6] == ' ')) {
            if (line(r, s, (u32)(e - s))) r->lines++;
            else if (!r->bad++) r->bad_line = no;
        }
        p = *e ? e + 1 : e;
    }
    if (nat) /* a __regformat output holds the bytes: the run gives every shader's output on the 0..1 scale */
        for (i = 0; i < 4; i++) r->v[KH1_SV_OCOLOR][i] /= 255.0f;
}
