#ifndef PLATFORM_B3870MESH_H
#define PLATFORM_B3870MESH_H
/* docs/native-b3870.md G2 (2026-11-17): a PPP flag-4 model's mesh, kept once, and the CPU reference that draws it as
 * func_001b3870 (vu0r_native.c's kh1_vu0rn_func_001b3870) does, bit for bit, for the one form the waterfall uses
 * (G1): s16 vertices (no prm flag 0x400), no light vectors (0x40), no lit normals (a model with none, or prm 0x20),
 * every command of type 6 (textured quads, unlit).  The mesh holds what never changes from one call to the next (the
 * positions, each quad's vertex indices, colour words and ST words, each command's TEX0 words); the reference takes
 * the rest from prm and the globals each call (the matrices at +32 / +68, the scroll +16 / +20, the colour scale and
 * offset +24 / +28, TEX0's +12 / +14, D_003730A0's guard band, D_003728C0's widths).  G3's vertex shader is the
 * reference's math; the host test (tests/host/vu0r_native_test.c) holds the reference to the builder.  Port code. */
#include "common.h"

typedef struct {
    u16 nq, pad;      /* its quads */
    u32 q0;           /* its first quad in the mesh */
    u32 tex_lo, tex_hi; /* the command's TEX0 words (+8, +12), before prm +12 / +14 */
} KH1B3870Cmd;
typedef struct {
    u16 idx[4];       /* the vertices */
    u32 col[4];       /* the colour words (RGBA bytes) */
    u32 st[4];        /* the ST words (S low, T high, 16 bits each) */
} KH1B3870Quad;
typedef struct {
    u32 model, verts;   /* the key: the model and its vertex list (PS2 addresses) */
    u32 nv, ncmd, nq;
    s16 *pos;           /* nv x 3 (caller's array, capacity vcap) */
    KH1B3870Cmd *cmd;   /* ccap */
    KH1B3870Quad *quad; /* qcap */
    u32 vcap, ccap, qcap;
} KH1B3870Mesh;

enum { KH1_B3870_MESH_OK, KH1_B3870_MESH_FORM, KH1_B3870_MESH_ROOM };
/* the mesh of a call's model (s2) with its prm (both PS2 addresses): KH1_B3870_MESH_FORM when the call is not the
 * form above */
int kh1_b3870_mesh(u32 s2, u32 prm, KH1B3870Mesh *m);

/* what the reference writes: each command's TEX0 (as the call's header sends it) and the batches its channel-2
 * sends carry (a GIF tag and NLOOP quads of 4 x (STQ, RGBA, XYZ), as the builder leaves them in the scratchpad) */
typedef struct {
    u32 (*qw)[4];
    u32 nqw, qwcap;
    u32 tex0[64][2];
    u32 ntex0;
    u32 drawn, culled, guard, z; /* quads */
} KH1B3870Out;
/* the reference: the mesh drawn with the call's prm (PS2 address) and the globals as b3870 reads them now */
void kh1_b3870_ref(const KH1B3870Mesh *m, u32 prm, KH1B3870Out *o);

/* G3a (docs/native-b3870.md): the float form the vertex shader computes, per quad from its own four corners (each vertex
 * carries them), for the test to hold against the reference.  A quad: dropped (0) or drawn (1) with its four
 * vertices' GS screen x, y (pixels), Z (z' x 16, the integer the GS gets), RGBA bytes, S, T (texels / size, before
 * the GPU's perspective) and the projection's w */
typedef struct {
    u8 drawn, why; /* why: 1 culled, 2 the guard band, 3 z */
    f32 x[4], y[4], z[4], s[4], t[4], w[4];
    u8 rgba[4][4];
} KH1B3870GpuQuad;
/* every quad of the mesh in command order (out has room for m->nq) */
void kh1_b3870_gpu_ref(const KH1B3870Mesh *m, u32 prm, KH1B3870GpuQuad *out);
/* G3b: the mesh's vertices for the GPU (vertex.h KH1GpuVertPpp: each quad's four vertices carry its four corners) and
 * their indices, two triangles a quad in the GS strip's order (0 1 2, 1 2 3: the winding is the shader's own test);
 * returns the vertices written (4 x m->nq; 0 when the arrays are too small) */
#include "platform/vertex.h"
u32 kh1_b3870_gpu_verts(const KH1B3870Mesh *m, KH1GpuVertPpp *v, u32 vcap, u16 *ix, u32 icap);

/* G3b (config b3870gpu=1): a call drawn on the GPU.  kh1_b3870_gpu_begin keeps the call's mesh in natobj's reserve (once;
 * again after the reserve is laid out again or the model's words change) and returns it, or 0 when the call is drawn as
 * before (not the waterfall's form, no room, no PPP shader, no native path).  kh1_b3870_gpu_cmd hands command c's
 * payload (KH1_NAT_PPP_PROG) to the GS worker, after the builder sent the command's header (its GS state) */
extern int kh1_b3870_gpu;
extern u32 kh1_b3870_gpu_n[6]; /* calls taken, refused (form), refused (room), payloads, meshes made, refused (no path) */
typedef struct KH1B3870GpuMesh KH1B3870GpuMesh;
const KH1B3870GpuMesh *kh1_b3870_gpu_begin(u32 s2, u32 prm);
void kh1_b3870_gpu_cmd(const KH1B3870GpuMesh *g, u32 prm, u32 c);
#endif
