/* The GPU vertex and the vertex shader's variants (include/platform/vertex.h, docs/renderer-spec.md
 * 4.13 "Session 124"), checked by tests/host/vertex_test.c against host/null/gsmem.c's sprite.  Not part
 * of the PS2 build (it lives outside src/). */
#include "common.h"
#include "platform/vertex.h"
#include "platform/depth.h"

void kh1_vertex_ctx(KH1VertCtx *c, const KH1RenderPass *pass, u32 zbuf_lo, u32 prim, u32 tex0_lo, u32 tex0_hi) {
    u32 tw = tex0_lo >> 26 & 15, th = (tex0_lo >> 30 | tex0_hi << 2) & 15;
    if (tw > 10) tw = 10;
    if (th > 10) th = 10;
    c->pass = pass;
    c->zpsm = 0x30 | (zbuf_lo >> 24 & 15);
    c->fst = prim >> 8 & 1;
    c->su = 1.0f / (f32)(16u << tw);
    c->sv = 1.0f / (f32)(16u << th);
    c->lift = 0;
}

static f32 bits_f32(u32 v) {
    union { u32 u; f32 f; } x;
    x.u = v;
    return x.f;
}

void kh1_vertex_of(const KH1VertCtx *c, const KH1PaVert *in, u32 n, KH1GpuVert *out) {
    const KH1RenderPass *p = c->pass;
    u32 i;
    for (i = 0; i < n; i++) {
        const KH1PaVert *v = &in[i];
        KH1GpuVert *o = &out[i];
        /* half a GS pixel on: the GS's corner sample at the GPU's pixel centre */
        o->x = (((s32)(v->xy & 0xFFFF) - p->ofx + 8) / 16.0f + p->ox) * p->scale;
        o->y = (((s32)(v->xy >> 16) - p->ofy + 8) / 16.0f + p->oy) * p->scale;
        o->z = kh1_depth_f32(v->z, c->zpsm);
        if (c->fst) {
            o->s = (f32)(v->uv & 0x3FFF) * c->su;
            o->t = (f32)(v->uv >> 16 & 0x3FFF) * c->sv;
            o->q = 1.0f;
        } else {
            o->s = bits_f32(v->s);
            o->t = bits_f32(v->t);
            o->q = bits_f32(v->q);
        }
        o->rgba[0] = (u8)v->rgba;
        o->rgba[1] = (u8)(v->rgba >> 8);
        o->rgba[2] = (u8)(v->rgba >> 16);
        o->rgba[3] = (u8)(v->rgba >> 24);
        o->f = (u8)v->f;
        o->pad[0] = o->pad[1] = o->pad[2] = 0;
    }
}

/* 2026-11-12 (vertex.h "kh1_vertex_lift"): the GS path's overlays lifted by what the GS's truncation took */
int kh1_vertex_zlift = 1;
u32 kh1_vertex_lifted;

void kh1_vertex_lift_ctx(KH1VertCtx *c, u32 zbuf_hi, u32 test_lo) {
    u32 zte = test_lo >> 16 & 1, ztst = test_lo >> 17 & 3, zmsk = zbuf_hi & 1;
    c->lift = kh1_vertex_zlift && zte && ztst == KH1_ZTST_GEQUAL && zmsk;
}

static f32 fabs_(f32 v) { return v < 0.0f ? -v : v; }

void kh1_vertex_lift(const KH1VertCtx *c, KH1GpuVert *v, u32 n) {
    /* one Z step and the largest depth the buffer holds (depth.h: Z x 2^-bits, clamped to 2^bits - 1) */
    f32 step = kh1_depth_f32(1, c->zpsm), top = kh1_depth_f32(0xFFFFFFFFu, c->zpsm), px = c->pass->scale / 16.0f;
    u32 i, k;
    if (!c->lift) return;
    if (n % 3) { /* a line or a point: no plane, the Z steps only */
        for (i = 0; i < n; i++) v[i].z = v[i].z + 3.0f * step > top ? top : v[i].z + 3.0f * step;
        return;
    }
    for (i = 0; i < n; i += 3) {
        KH1GpuVert *t = v + i;
        /* the plane z = a x + b y + c through the three vertices (the GPU interpolates the GS path's z linearly in
         * screen space: its w is 1); three Z steps: the truncated Z's, the f32 rounding of the lifted z and one for
         * the GPU's f32 interpolation of two different triangles (an f32 ULP above 0.5 is a Z24 step); a degenerate triangle draws nothing */
        f32 x1 = t[1].x - t[0].x, y1 = t[1].y - t[0].y, z1 = t[1].z - t[0].z;
        f32 x2 = t[2].x - t[0].x, y2 = t[2].y - t[0].y, z2 = t[2].z - t[0].z;
        f32 det = x1 * y2 - x2 * y1, lift = 3.0f * step;
        if (fabs_(det) > 1e-6f) {
            f32 a = (z1 * y2 - z2 * y1) / det, b = (x1 * z2 - x2 * z1) / det;
            lift += (fabs_(a) + fabs_(b)) * px;
        }
        for (k = 0; k < 3; k++) t[k].z = t[k].z + lift > top ? top : t[k].z + lift;
        kh1_vertex_lifted++;
    }
}

void kh1_vertkey_of(const KH1PipeKey *p, KH1VertKey *out) {
    out->setup = p->shader.setup;
    out->tex = p->shader.setup || !p->shader.tex ? KH1_VTX_NONE : p->shader.fst ? KH1_VTX_UV : KH1_VTX_STQ;
    out->fog = !p->shader.setup && p->shader.fog;
}

u32 kh1_vertkey_index(const KH1VertKey *k) { return k->setup ? 0 : 1 + k->tex * 2 + k->fog; }

const char *kh1_vertkey_str(u32 index) {
    static const char *names[] = { "pos", "pos col", "pos col fog", "pos col uv", "pos col uv fog", "pos col stq",
                                   "pos col stq fog", "native pos", "native pos col", "native pos col fog", "native pos col uv",
                                   "native pos col uv fog", "native pos col stq", "native pos col stq fog",
                                   "skin pos", "skin pos col", "skin pos col fog", "skin pos col uv", "skin pos col uv fog",
                                   "skin pos col stq", "skin pos col stq fog", "skin4 pos", "skin4 pos col",
                                   "skin4 pos col fog", "skin4 pos col uv", "skin4 pos col uv fog", "skin4 pos col stq",
                                   "skin4 pos col stq fog", "lit pos", "lit pos col", "lit pos col fog", "lit pos col uv",
                                   "lit pos col uv fog", "lit pos col stq", "lit pos col stq fog", "map pos", "map pos col",
                                   "map pos col fog", "map pos col uv", "map pos col uv fog", "map pos col stq",
                                   "map pos col stq fog", "skin5 pos", "skin5 pos col", "skin5 pos col fog",
                                   "skin5 pos col uv", "skin5 pos col uv fog", "skin5 pos col stq", "skin5 pos col stq fog", "ppp quad col stq" };
    return index < KH1_VERT_VARIANTS ? names[index] : "?";
}

u32 kh1_vertex_variants(const KH1PipeSet *s, u32 *mask) {
    u32 i, m = 0, n = 0;
    KH1VertKey k;
    for (i = 0; i < s->npipe; i++) {
        kh1_vertkey_of(&s->pipe[i], &k);
        m |= 1u << kh1_vertkey_index(&k);
    }
    for (i = 0; i < 7; i++) n += m >> i & 1;
    if (mask) *mask = m;
    return n;
}

u32 kh1_vertex_stride(u32 index) {
    return index == KH1_VERT_PPP    ? KH1_VTX_PPP_STRIDE /* (2026-11-17) */
           : index >= KH1_VERT_SKIN5  ? KH1_VTX_SKIN5_STRIDE /* (2026-11-12) */
           : index >= KH1_VERT_MAP  ? KH1_VTX_STRIDE /* (0.0.45: KH1GpuVert) */
           : index >= KH1_VERT_LIT  ? KH1_VTX_LIT_STRIDE
           : index >= KH1_VERT_SKIN4 ? KH1_VTX_SKIN4_STRIDE
           : index >= KH1_VERT_SKIN  ? KH1_VTX_SKIN_STRIDE
                                     : KH1_VTX_STRIDE;
}

u32 kh1_vertex_attrs(u32 index, KH1VtxAttr out[KH1_VTX_ATTRS]) {
    u32 skin5 = index >= KH1_VERT_SKIN5 && index < KH1_VERT_PPP, map = index >= KH1_VERT_MAP && !skin5, nat = index >= KH1_VERT_NAT,
        lit = index >= KH1_VERT_LIT && index < KH1_VERT_MAP, skin = (index >= KH1_VERT_SKIN && index < KH1_VERT_LIT) || skin5,
        skin4 = (index >= KH1_VERT_SKIN4 && index < KH1_VERT_LIT) || skin5, tex, fog, n = 0;
    if (index >= KH1_VERT_VARIANTS) return 0;
    if (index == KH1_VERT_PPP) { /* 2026-11-17 (G3b): KH1GpuVertPpp, in shadergen.c's input order */
        static const char *qn[4] = { "q0", "q1", "q2", "q3" };
        for (; n < 4; n++) out[n].name = qn[n], out[n].offset = (u8)(12 * n), out[n].format = KH1_VFMT_F32, out[n].count = 3;
        out[n].name = "col", out[n].offset = 56, out[n].format = KH1_VFMT_U8N, out[n++].count = 4;
        out[n].name = "st", out[n].offset = 48, out[n].format = KH1_VFMT_F32, out[n++].count = 2;
        out[n].name = "cn", out[n].offset = 60, out[n].format = KH1_VFMT_U8N, out[n++].count = 1;
        return n;
    }
    if (skin5) index -= KH1_VERT_SKIN5;
    else if (map) index -= KH1_VERT_MAP;
    else if (lit) index -= KH1_VERT_LIT;
    else if (skin4) index -= KH1_VERT_SKIN4;
    else if (skin) index -= KH1_VERT_SKIN;
    else if (nat) index -= KH1_VERT_NAT;
    tex = index >= 5 ? KH1_VTX_STQ : index >= 3 ? KH1_VTX_UV : KH1_VTX_NONE;
    fog = index && !(index & 1);
    /* the order is shadergen.c's kh1_shader_vert_cg: pos, col, tc, fog (and a native variant's matrix index) */
    out[n].name = "pos", out[n].offset = 0, out[n].format = KH1_VFMT_F32, out[n++].count = 3;
    if (index && !lit) out[n].name = "col", out[n].offset = 24, out[n].format = KH1_VFMT_U8N, out[n++].count = 4;
    if (tex) out[n].name = "tc", out[n].offset = 12, out[n].format = KH1_VFMT_F32, out[n++].count = tex == KH1_VTX_STQ ? 3 : 2;
    if (fog && !map) out[n].name = "fog", out[n].offset = 28, out[n].format = KH1_VFMT_U8N, out[n++].count = 1;
    if (skin) { /* 2026-11-01: KH1GpuVertSk's offsets */
        u32 i;
        out[0].count = 4;
        for (i = 1; i < n; i++) out[i].offset = out[i].name[0] == 'c' ? 28 : out[i].name[0] == 't' ? 16 : 32;
        out[n].name = "mi", out[n].offset = 33, out[n].format = KH1_VFMT_U8N, out[n++].count = 1;
        out[n].name = "mi2", out[n].offset = 34, out[n].format = KH1_VFMT_U8N, out[n++].count = 1;
        out[n].name = "pos2", out[n].offset = 36, out[n].format = KH1_VFMT_F32, out[n++].count = 4;
        if (skin4) { /* 2026-11-07: KH1GpuVertSk4's third and fourth bones */
            out[n].name = "mi3", out[n].offset = 35, out[n].format = KH1_VFMT_U8N, out[n++].count = 1;
            out[n].name = "pos3", out[n].offset = 52, out[n].format = KH1_VFMT_F32, out[n++].count = 4;
            if (skin5) /* 2026-11-12: KH1GpuVertSk5's fourth and fifth indices as one input, and its fifth bone */
                out[n].name = "mi45", out[n].offset = 84, out[n].format = KH1_VFMT_U8N, out[n++].count = 2;
            else
                out[n].name = "mi4", out[n].offset = 84, out[n].format = KH1_VFMT_U8N, out[n++].count = 1;
            out[n].name = "pos4", out[n].offset = 68, out[n].format = KH1_VFMT_F32, out[n++].count = 4;
            if (skin5) out[n].name = "pos5", out[n].offset = 88, out[n].format = KH1_VFMT_F32, out[n++].count = 4;
        }
    } else if (nat) {
        out[n].name = "mi", out[n].offset = 29, out[n].format = KH1_VFMT_U8N, out[n++].count = 1;
        if (lit) { /* 0.0.42: KH1GpuVertLit's normal (no colour input: the shader lights the vertex); 0.0.43: ci */
            out[n].name = "nrm", out[n].offset = 32, out[n].format = KH1_VFMT_F32, out[n++].count = 3;
            out[n].name = "ci", out[n].offset = 30, out[n].format = KH1_VFMT_U8N, out[n++].count = 2; /* (#198: pad[2] too) */
        }
        if (map) /* 0.0.45: the scroll index (the shader computes F) */
            out[n].name = "si", out[n].offset = 30, out[n].format = KH1_VFMT_U8N, out[n++].count = 1;
    }
    return n;
}

const char *kh1_vfmt_str(u32 format) { return format == KH1_VFMT_F32 ? "F32" : format == KH1_VFMT_U8N ? "U8N" : "?"; }

u32 kh1_vertex_gxm_attrs(u32 index, KH1GxmRegOf reg_of, void *prog, KH1GxmVtxAttr out[KH1_VTX_ATTRS], KH1GxmVtxStream *stream) {
    KH1VtxAttr a[KH1_VTX_ATTRS];
    u32 i, n = kh1_vertex_attrs(index, a);
    for (i = 0; i < n; i++) {
        s32 reg = reg_of(prog, a[i].name);
        if (reg < 0) return 0;
        out[i].streamIndex = 0;
        out[i].offset = a[i].offset;
        out[i].format = a[i].format == KH1_VFMT_F32 ? KH1_GXM_ATTR_F32 : KH1_GXM_ATTR_U8N;
        out[i].componentCount = a[i].count;
        out[i].regIndex = (u16)reg;
    }
    stream->stride = (u16)kh1_vertex_stride(index);
    stream->indexSource = KH1_GXM_INDEX_16BIT;
    return n;
}
