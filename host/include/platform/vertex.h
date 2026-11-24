#ifndef PLATFORM_VERTEX_H
#define PLATFORM_VERTEX_H

#include "platform/drawstate.h"
#include "platform/primasm.h"
#include "platform/target.h"

/* The GPU vertex and the vertex shader a port draws the GS's primitives with (docs/renderer-spec.md
 * 4.13 "Session 124", vita-port-plan 5.1bl): port code, not game code.  primasm.h's assembler gives
 * each GPU primitive's vertices as the GIF left them (KH1PaVert); this turns one into the one vertex
 * layout every pipeline reads (32 bytes):
 *
 *   x, y     f32  target pixels: target.h's viewport (((X - OFX) / 16 + ox) x scale) plus half a GS
 *                 pixel (primasm.h: the GS samples a pixel at its corner, a GPU at its centre), so a
 *                 GPU's top-left rule covers the GS's pixels at scale 1 and the same GS area at any
 *                 scale.  The vertex shader maps them to clip space with one per-pass uniform
 *                 (2 / w, 2 / h, -1, -1; a flip for a GPU whose y grows up), w = 1
 *   z        f32  depth.h's kh1_depth_f32 under the pass's Z buffer (Z x 2^-bits, clamped)
 *   s, t, q  f32  the texture coordinate: UV (FST 1) as U / 16 / 2^TW, V / 16 / 2^TH and q 1; ST / Q
 *                 (FST 0) as the GIF sent them (S / Q is already normalised; the shader divides)
 *   rgba     u8x4 RGBAQ's bytes as UNORM8 (x / 255; 0x80 is the GS's 1.0, which texfunc.h's shader
 *                 takes back: the colour is not rescaled here)
 *   f        u8   F as UNORM8 (fog.h's shader takes it back), 3 bytes of padding
 *
 * Every position carries w = 1 (the GS has no w: renderers A / B project on the VU), so every
 * attribute is interpolated linearly in screen space, as the GS does for RGBA, Z, F and S / T / Q,
 * with no noperspective qualifier; ST / Q's perspective is the fragment shader's divide (S / Q,
 * T / Q per pixel, the GS's order).  Nothing is rescaled per draw but UV's 1 / 2^TW, 1 / 2^TH, so a
 * batch's vertices can be written once into one buffer.
 *
 * The vertex shader's variants (KH1VertKey) are what it reads and passes on: the position always;
 * the colour unless the draw is DATE's set-up (which reads only the target); the texture coordinate
 * as UV (2 floats) or ST / Q (3) with a texture; F with fog.  At most 7 (kh1_vertex_variants counts
 * them over a pipeline set).  Not part of the PS2 build. */
#ifndef KH1_PS2
typedef struct {
    f32 x, y, z;
    f32 s, t, q;
    u8 rgba[4];
    u8 f, pad[3];
} KH1GpuVert;

enum { KH1_VTX_NONE, KH1_VTX_UV, KH1_VTX_STQ };
typedef struct {
    u8 setup;  /* 1: position only (DATE's set-up) */
    u8 tex;    /* KH1_VTX_* */
    u8 fog;    /* F passed on */
} KH1VertKey;

/* what a draw's vertices need, from the pass's depth buffer and the texture's size */
typedef struct {
    const KH1RenderPass *pass;
    u32 zpsm;          /* 0x30 | ZBUF.PSM (depth.h's clamp and scale) */
    u32 fst;           /* PRIM FST */
    f32 su, sv;        /* UV's scale: 1 / (16 x 2^TW), 1 / (16 x 2^TH) */
    u32 lift;          /* 2026-11-12 (kh1_vertex_lift): the draw's depth is lifted (GEQUAL, no Z write, zlift on) */
} KH1VertCtx;

/* the context for a pass, ZBUF's low word, PRIM and TEX0's low / high words (TW / TH) */
void kh1_vertex_ctx(KH1VertCtx *c, const KH1RenderPass *pass, u32 zbuf_lo, u32 prim, u32 tex0_lo, u32 tex0_hi);
/* n of primasm.h's vertices to GPU vertices */
void kh1_vertex_of(const KH1VertCtx *c, const KH1PaVert *in, u32 n, KH1GpuVert *out);

/* 2026-11-12 (docs/native-plan.md "Ground layers flashing on the Vita"; config zlift=, host KH1_HOST_ZLIFT, default 1).
 * The GS path's vertices carry the GS's integers: XY in 1/16 pixel and Z, each truncated, while the native renderer's
 * draws keep their exact clip-space depth, and the Vita's depth buffer (vitaGL's DF32M) stores it as it is.  An overlay
 * the GS path draws on a surface the native renderer drew (a P3 decal handed back to its program, a shadow) then lies
 * up to a Z step plus 1/16 pixel of its slope behind the surface it tests GEQUAL against, and fails where the PS2's
 * equal integers passed.  kh1_vertex_lift_ctx sets c->lift for a draw with ZTE, ZTST GEQUAL and ZMSK (no Z write);
 * kh1_vertex_lift then raises each of n / 3 triangles' depth by what the truncation can have taken: its depth slope
 * (|dz/dx| + |dz/dy| in the GPU vertex's pixels) times 1/16 GS pixel, plus three Z steps (the truncated Z, the f32
 * rounding of the lifted z, the GPU's f32 interpolation of two different triangles), clamped to the buffer's range (a
 * line or a point: the three steps).  A draw that writes Z, or tests anything else, is left as it
 * is, so what such overlays leave in the depth buffer is unchanged */
extern int kh1_vertex_zlift;
void kh1_vertex_lift_ctx(KH1VertCtx *c, u32 zbuf_hi, u32 test_lo);
void kh1_vertex_lift(const KH1VertCtx *c, KH1GpuVert *v, u32 n);
extern u32 kh1_vertex_lifted; /* triangles lifted (the log's zlift= line) */
/* the native renderer's variants (natdraw.h): KH1_VERT_NAT + the index, the same inputs and outputs plus the matrix
 * index (pad[0] as UNORM8, "mi"), the position through the matrix u_m[mi] instead of u_xf */
#define KH1_VERT_NAT 7
/* 2026-11-01: the native skinned variants (natdraw.h "GPU skinning", P13 with natskin): KH1_VERT_SKIN + the index, the
 * native variant's inputs from KH1GpuVertSk plus a second matrix index (mi2) and pre-weighted position (pos2), pos a
 * float4 (its w the first bone's weight): clip = u_m[mi] x pos + u_m[mi2] x pos2 */
#define KH1_VERT_SKIN 14
/* 2026-11-07 (natdraw.h "GPU-skinned P13 entries", config natvb13=2 / 3): the four-bone skinned variants, KH1_VERT_SKIN4 +
 * the index: the skinned variant's inputs from KH1GpuVertSk4 plus mi3 / pos3 and mi4 / pos4, clip = the four bones'
 * u_m[mi_k] x pos_k summed */
#define KH1_VERT_SKIN4 21
/* 0.0.42 (natdraw.h "P12's lit entries", config natvb12): the lit native variants, KH1_VERT_LIT + the index: the native
 * variant's inputs from KH1GpuVertLit without the colour, plus the vertex's normal (nrm) and two lanes ci: its colour
 * block's index (ci.x, pad[1]) and (#198, Gummi) its UV scroll row (ci.y, pad[2]; 0 none); the colour is P12's lighting
 * computed from u_m: the vertex's matrix at u_m[4 mi], its slot's light rows (transposed) at u_m[4 mi + 4 ..], the light
 * colours and ambient (transposed) at u_m[4 ci.x ..] (0.0.43); a textured variant's ST plus u_m[ci.y].xy (shadergen.c
 * "ci.y") */
#define KH1_VERT_LIT 28
/* 0.0.45 (natdraw.h "P2 / P3 entries", config natvb3): the map variants, KH1_VERT_MAP + the index: the native variant's
 * inputs from KH1GpuVert without its F, plus the scroll index (si, pad[1]); F = floor(clamp(A + B / w, 0, 255)) from
 * u_m[4 mi + 4] = (A, B, 0, 0) and the clip w, and ST plus u_m[4 mi + 5 + si].xy (natdraw.h KH1_NAT_MAP_PROG) */
#define KH1_VERT_MAP 35
/* 2026-11-12 (natdraw.h "GPU-skinned P13 entries", form 5, config natvb13b5): the five-bone skinned variants,
 * KH1_VERT_SKIN5 + the index: the four-bone variant's inputs from KH1GpuVertSk5 with mi4 and mi5 as one float2 (mi45)
 * and the fifth bone's pre-weighted position (pos5), clip = the five bones' u_m[mi_k] x pos_k summed */
#define KH1_VERT_SKIN5 42
/* 2026-11-17 (docs/native-b3870.md G3b): the PPP flag-4 models' variant (b3870's), one: KH1GpuVertPpp's inputs, the
 * quad's four corners projected by u_m's rows, the builder's tests on them, colour and ST from the row's constants
 * (shadergen.c kh1_shader_vert_cg) */
#define KH1_VERT_PPP 49
#define KH1_VERT_VARIANTS 50
#define KH1_VTX_ATTRS 12
/* the vertex shader a pipeline's draws use */
void kh1_vertkey_of(const KH1PipeKey *p, KH1VertKey *out);
/* the variant's number, 0 .. 6 (0 the set-up's), and its name ("pos", "pos col uv fog", ..., "native pos ...") */
u32 kh1_vertkey_index(const KH1VertKey *k);
const char *kh1_vertkey_str(u32 index);
/* the distinct vertex shaders a pipeline set's pipelines use: the count, and a bit per index in *mask */
u32 kh1_vertex_variants(const KH1PipeSet *s, u32 *mask);

/* The vertex stream as GXM reads it (renderer-spec 4.13 "Session 129", vita-port-plan 5.1bq): one stream
 * (SceGxmVertexStream: stride KH1_VTX_STRIDE, streamIndex 0 for every attribute) and, per variant, the
 * attributes its vertex shader declares, in the shader's order (SceGxmVertexAttribute: offset, format,
 * componentCount; regIndex is the program's, found by `name` with sceGxmProgramFindParameterByName and
 * sceGxmProgramParameterGetResourceIndex).  The formats are SceGxmAttributeFormat's without the SDK:
 * KH1_VFMT_F32 is SCE_GXM_ATTRIBUTE_FORMAT_F32, KH1_VFMT_U8N SCE_GXM_ATTRIBUTE_FORMAT_U8N (x / 255, which
 * the shaders expect: texfunc.h and fog.h take 0x80 and F back from it).  UV reads 2 floats (q is 1 and the
 * shader writes 1), ST / Q 3.  sceGxmDraw always takes indices: gxmrec.h's draws are 0 .. nv - 1, so a port
 * keeps one static U16 index buffer 0, 1, 2 ... (SCE_GXM_INDEX_SOURCE_INDEX_16BIT; at most 65536 vertices a
 * draw) and passes the ring's vertex address + v0 x 32 as the stream (sceGxmSetVertexStream).  The test
 * (tests/host/shadergen_test.c "layout") reads each generated vertex shader's inputs back and checks names,
 * component counts and offsets against KH1GpuVert. */
#define KH1_VTX_STRIDE 32
/* 2026-11-01: the native skinned variants' vertex (KH1_VERT_SKIN, natdraw.h "GPU skinning"), 52 bytes: x, y, z, w the
 * first bone's pre-weighted position (w its weight, 1 for a one-bone vertex), s, t, q, rgba, f, the matrix indices mi
 * (with natdraw.h's KH1_NAT_LIN bit) and mi2, a pad byte, and the second bone's pre-weighted position (all 0 for a
 * one-bone vertex).  Its draws start at a 32-byte boundary in the vertex ring (v0 counts 32-byte units as for
 * KH1GpuVert), with this stride */
#define KH1_VTX_SKIN_STRIDE 52
typedef struct {
    f32 x, y, z, w;
    f32 s, t, q;
    u8 rgba[4];
    u8 f, mi, mi2, pad;
    f32 x2, y2, z2, w2;
} KH1GpuVertSk;
/* 2026-11-07: the four-bone skinned variants' vertex (KH1_VERT_SKIN4), 88 bytes: KH1GpuVertSk's first 52 bytes (its pad
 * byte the third bone's matrix index mi3), then the third and fourth bones' pre-weighted positions and the fourth's index
 * mi4 (an unused bone: its position 0, its index the first's).  Only natvb's GPU-skinned P13 entries use it (natdraw.c) */
#define KH1_VTX_SKIN4_STRIDE 88
typedef struct {
    f32 x, y, z, w;
    f32 s, t, q;
    u8 rgba[4];
    u8 f, mi, mi2, mi3;
    f32 x2, y2, z2, w2;
    f32 x3, y3, z3, w3;
    f32 x4, y4, z4, w4;
    u8 mi4, pad[3];
} KH1GpuVertSk4;
/* 2026-11-12: the five-bone skinned variants' vertex (KH1_VERT_SKIN5), 104 bytes: KH1GpuVertSk4's first 85 bytes, the
 * fifth bone's matrix index mi5 in its first pad byte, then the fifth bone's pre-weighted position (an unused bone: its
 * position 0, its index the first's).  Only natvb's five-bone P13 entries use it (natdraw.c) */
#define KH1_VTX_SKIN5_STRIDE 104
typedef struct {
    f32 x, y, z, w;
    f32 s, t, q;
    u8 rgba[4];
    u8 f, mi, mi2, mi3;
    f32 x2, y2, z2, w2;
    f32 x3, y3, z3, w3;
    f32 x4, y4, z4, w4;
    u8 mi4, mi5, pad[2];
    f32 x5, y5, z5, w5;
} KH1GpuVertSk5;
/* 0.0.42: the lit variants' vertex (KH1_VERT_LIT), 44 bytes: KH1GpuVert (its rgba unused: the shader lights the vertex),
 * then the normal as P12 reads it.  Only natvb's P12 entries use it (natdraw.c) */
#define KH1_VTX_LIT_STRIDE 44
typedef struct {
    f32 x, y, z;
    f32 s, t, q;
    u8 rgba[4];
    u8 f, pad[3];
    f32 nx, ny, nz;
} KH1GpuVertLit;
/* 2026-11-17 (docs/native-b3870.md G3b): the PPP variant's vertex (KH1_VERT_PPP), 64 bytes: its quad's four corners
 * (the model's s16 positions as floats), the record's ST words (S, T as floats, before the command's scroll), its
 * colour bytes, and which corner it is */
#define KH1_VTX_PPP_STRIDE 64
typedef struct {
    f32 q0[3], q1[3], q2[3], q3[3];
    f32 s, t;
    u8 rgba[4];
    u8 corner, pad[3];
} KH1GpuVertPpp;
/* 2026-11-07: a variant's vertex stride in bytes (KH1_VTX_STRIDE, KH1_VTX_SKIN_STRIDE, KH1_VTX_SKIN4_STRIDE; 0.0.42:
 * KH1_VTX_LIT_STRIDE; 2026-11-12: KH1_VTX_SKIN5_STRIDE) */
u32 kh1_vertex_stride(u32 index);
enum { KH1_VFMT_U8N, KH1_VFMT_F32 };
typedef struct {
    const char *name; /* the vertex shader's input */
    u8 offset;        /* in KH1GpuVert */
    u8 format;        /* KH1_VFMT_* */
    u8 count;         /* components */
} KH1VtxAttr;

/* variant `index`'s attributes into out[0 ..] (at most KH1_VTX_ATTRS): the count, 0 for an unknown index */
u32 kh1_vertex_attrs(u32 index, KH1VtxAttr out[KH1_VTX_ATTRS]);
const char *kh1_vfmt_str(u32 format);

/* The same table as a port hands it to sceGxmShaderPatcherCreateVertexProgram (vita-port-plan 5.1br, session 130):
 * SceGxmVertexAttribute's and SceGxmVertexStream's layouts and the SDK's enum values, without the SDK
 * (vitasdk's psp2/gxm.h: SCE_GXM_ATTRIBUTE_FORMAT_U8N 4, _F32 9, SCE_GXM_INDEX_SOURCE_INDEX_16BIT 0; recalled,
 * not compiled against it yet: the Vita build checks them with static asserts once host/vita/ uses this).
 * `reg_of` is the program's lookup of an input by name (on the Vita sceGxmProgramFindParameterByName, then
 * sceGxmProgramParameterGetResourceIndex; < 0 when the program has no such input), so regIndex is the
 * compiled program's, never assumed.  The test (tests/host/shadergen_test.c "gxmattr") stands a lookup built
 * from the generated Cg's input order in for the compiled program. */
#define KH1_GXM_ATTR_U8N 4
#define KH1_GXM_ATTR_F32 9
#define KH1_GXM_INDEX_16BIT 0
typedef struct {
    u16 streamIndex, offset;
    u8 format, componentCount;
    u16 regIndex;
} KH1GxmVtxAttr; /* SceGxmVertexAttribute, 8 bytes */
typedef struct {
    u16 stride, indexSource;
} KH1GxmVtxStream; /* SceGxmVertexStream, 4 bytes */
typedef s32 (*KH1GxmRegOf)(void *prog, const char *name);
/* variant `index`'s attributes and its one stream: the attribute count, 0 for an unknown index or an input
 * the program lacks (a port must not create a vertex program from a partial table) */
u32 kh1_vertex_gxm_attrs(u32 index, KH1GxmRegOf reg_of, void *prog, KH1GxmVtxAttr out[KH1_VTX_ATTRS], KH1GxmVtxStream *stream);
#endif

#endif
