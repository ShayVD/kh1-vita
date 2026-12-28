/* A software stand-in for the Vita's sceGxm, vitaShaRK and the bits of vita2d host/vita/gxm.c calls, so the Vita's GPU
 * renderer runs inside the host runner (out/host/kh1-host) and its picture can be compared with the GS model's
 * (tools/vita/gxmcheck.sh, docs/vita-build.md "GPU").  Compiled for the host (-m32) against vitasdk's own headers,
 * so gxm.c's calls are checked against the real prototypes and struct layouts.
 *
 *   - a "compiled program" is the Cg text itself (shark_compile_shader_extended copies it): parameters are read
 *     from main()'s list, and a draw runs the vertex and fragment text by shadergen.c's statement forms (its
 *     interpreter, kh1_shader_run, or the same statements decoded once: KH1_HOST_GXM_TEXT below), so the shaders
 *     gxm.c binds are the ones that run;
 *   - the rasteriser: GXM's viewport, pixel centres, a top-left rule, attributes interpolated linearly (w is 1),
 *     the region clip (per pixel), depth (24 bits) and stencil in the depth-stencil memory, the fragment
 *     program's blend and write mask, UCHAR4 output; textures RGBA8 / U1U5U5U5 / P8 / P4, point or bilinear,
 *     repeat or clamp, from the SceGxmTexture words this file packs;
 *   - a depth-stencil surface without force-load starts each scene at depth 1.0 and stencil 0, and without
 *     force-store is scrambled at the scene's end (what a tiled GPU leaves); colour is loaded and stored.
 *
 * KH1_HOST_GXM=N turns it on: gxm.c takes every frame's commands (uploads always), the rasteriser draws the two
 * frames before each Nth and the display target is compared with the GS model's display buffer (RGB) at each
 * Nth, or at the next frame that draws when it has no draws (#493);
 * KH1_HOST_GXM_POINT=1 samples point (the model's sprites are point-sampled), KH1_HOST_GXM_PPM=DIR writes
 * both pictures, KH1_HOST_GXM_FROM=F checks every frame from F,
 * KH1_HOST_GXM_START=F draws no picture before F.  Run with KH1_HOST_SHOT so the model draws its pixels.
 * 2026-11-14 (docs/gpu-fill-2.md): with KH1_HOST_GXM_CALLS=1 each rasterised draw prints the pixels
 * it covered, the ones its shader discarded, the ones that failed depth, the ones it wrote unchanged, the call it comes
 * from and the blended or alpha-tested writes it covered opaquely (tools/host/filltable.py makes the fill table of a
 * picture from them), and the calls' dump gives each GS path draw's box, alpha range and first colour;
 * KH1_HOST_GXM_NORASTER=1 that dump alone, no picture; KH1_HOST_GXM_SPARSE=S every S-th pixel each way and the edges
 * (two runs' hashes compared in minutes).  bgkeep's keep scene is rasterised in any frame.
 * #519 (docs/autopilot-routes.md "Picture hashes on the item menu"): a shader's text is decoded once and a pixel runs the
 * decoded statements; KH1_HOST_GXM_TEXT=1 reads the text again for every pixel, as before, 2 runs both, compares every
 * variable and counts the runs that differ.  Not part of the PS2 build. */
#include <psp2/gxm.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <stdarg.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vita2d.h>
#include <vitashark.h>
#include "common.h"
#include "gsmem.h"
#include "platform/cmdbuf.h"
#include "platform/gxmrec.h"
#include "platform/shadergen.h"
#include "platform/target.h"
#include "platform/natdraw.h" /* (KH1_NAT_MATS: u_m's size) */

int kh1_vita_gxm_init(void);
void kh1_vita_gxm_frame(const KH1CmdRec *r);
const void *kh1_vita_gxm_target(u32 rt, u32 *w, u32 *h, u32 *stride);
extern void (*kh1_pipes_frame_hook)(const KH1CmdRec *r);

int kh1_vita_shaderlog; /* main.c's, for gxm.c */

void kh1_vita_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

/* ---- the system ---- */
static void *blocks[64];
static int nblocks;
SceUID sceKernelAllocMemBlock(const char *name, SceKernelMemBlockType type, SceSize size, SceKernelAllocMemBlockOpt *opt) {
    (void)name; (void)type; (void)opt;
    if (nblocks == 64 || !(blocks[nblocks] = aligned_alloc(4096, (size + 4095) & ~4095u))) return -1;
    memset(blocks[nblocks], 0, size);
    return 0x100 + nblocks++;
}
int sceKernelGetMemBlockBase(SceUID uid, void **base) {
    *base = uid >= 0x100 && uid < 0x100 + nblocks ? blocks[uid - 0x100] : 0;
    return *base ? 0 : -1;
}
int sceKernelFreeMemBlock(SceUID uid) { (void)uid; return 0; }
SceUInt64 sceKernelGetProcessTimeWide(void) { return 0; }
int sceKernelDelayThread(SceUInt delay) { (void)delay; return 0; } /* gxm.c's gputime poll (never started here) */
SceUID sceIoOpen(const char *f, int fl, SceMode m) { (void)f; (void)fl; (void)m; return -1; } /* no shader cache */
int sceIoClose(SceUID fd) { (void)fd; return 0; }
int sceIoRead(SceUID fd, void *d, SceSize n) { (void)fd; (void)d; (void)n; return -1; }
int sceIoWrite(SceUID fd, const void *d, SceSize n) { (void)fd; (void)d; return (int)n; }
SceOff sceIoLseek(SceUID fd, SceOff o, int w) { (void)fd; (void)o; (void)w; return -1; }
int sceIoMkdir(const char *d, SceMode m) { (void)d; (void)m; return 0; }

/* ---- programs: the Cg text and its parameters ---- */
enum { P_IN, P_UNIFORM, P_SAMPLER, P_OUT };
struct SceGxmProgramParameter { char name[16]; int kind, index; };
typedef struct {
    char magic[4];
    int frag, kh1;            /* kh1: shadergen's text (the interpreter runs it) */
    int nparam;
    struct SceGxmProgramParameter param[24]; /* 2026-11-07: 16 -> 24 (the four-bone skinned shaders' 11 inputs) */
    struct Code *code;        /* #519: the text decoded, at its first run */
    char text[];
} MockProg;

static void parse_params(MockProg *p) {
    const char *s = strstr(p->text, "main("), *e;
    int nin = 0, nu = 0, ns = 0, no = 0;
    if (!s) return;
    s += 5;
    e = strchr(s, ')');
    while (s && s < e && p->nparam < 24) {
        const char *c = memchr(s, ',', (size_t)(e - s)), *end = c ? c : e, *colon, *q;
        char buf[128];
        struct SceGxmProgramParameter *pp = &p->param[p->nparam];
        size_t n = (size_t)(end - s) < sizeof buf - 1 ? (size_t)(end - s) : sizeof buf - 1;
        memcpy(buf, s, n);
        buf[n] = 0;
        colon = strchr(buf, ':');
        if (colon) buf[colon - buf] = 0;
        for (n = strlen(buf); n && (buf[n - 1] == ' ' || buf[n - 1] == '\n'); n--) buf[n - 1] = 0;
        q = strrchr(buf, ' ');
        snprintf(pp->name, sizeof pp->name, "%s", q ? q + 1 : buf);
        if (strchr(pp->name, '[')) *strchr(pp->name, '[') = 0; /* an array (a native shader's u_m[128]) */
        if (strstr(buf, "sampler2D")) pp->kind = P_SAMPLER, pp->index = ns++;
        else if (strstr(buf, "uniform")) pp->kind = P_UNIFORM, pp->index = nu++;
        else if (!strncmp(buf + strspn(buf, " \n"), "out ", 4)) pp->kind = P_OUT, pp->index = no++;
        else pp->kind = P_IN, pp->index = nin++;
        p->nparam++;
        s = c ? c + 1 : 0;
    }
}

static SceShaccCgCompileOutput no_output;
int shark_init_simple(const char *path) { (void)path; return 0; }
int shark_init(const char *path) { (void)path; return 0; }
void shark_clear_output(void) {}
void shark_end(void) {}
const SceShaccCgCompileOutput *shark_get_internal_compile_output(void) { return &no_output; }
SceGxmProgram *shark_compile_shader_extended(const char *src, uint32_t *size, shark_type type, shark_opt opt,
                                             int32_t fm, int32_t fp, int32_t fi) {
    u32 n = *size + 1; /* vitaShaRK takes *size as the source's length */
    MockProg *p;
    (void)opt; (void)fm; (void)fp; (void)fi;
    if (!*size || *size != strlen(src)) { printf("kh1-gxm-mock: a compile with size %u for %u bytes of source\n", *size, (u32)strlen(src)); return 0; }
    p = (MockProg *)calloc(1, sizeof *p + n);
    memcpy(p->magic, "KHMP", 4);
    p->frag = type == SHARK_FRAGMENT_SHADER;
    p->kh1 = strstr(src, "// kh1-decomp") == src;
    memcpy(p->text, src, n - 1);
    parse_params(p);
    *size = (uint32_t)(sizeof *p + n);
    return (SceGxmProgram *)p;
}
int sceGxmProgramCheck(const SceGxmProgram *p) { return memcmp(p, "KHMP", 4) ? -1 : 0; }
const SceGxmProgramParameter *sceGxmProgramFindParameterByName(const SceGxmProgram *prog, const char *name) {
    MockProg *p = (MockProg *)prog;
    int i;
    for (i = 0; i < p->nparam; i++)
        if (!strcmp(p->param[i].name, name)) {
            /* a uniform the code never reads is dropped by a compiler: so here too */
            if (p->param[i].kind == P_UNIFORM) {
                const char *b = strchr(p->text, '{');
                if (!b || !strstr(b, name)) return 0;
            }
            return &p->param[i];
        }
    return 0;
}
unsigned int sceGxmProgramParameterGetResourceIndex(const SceGxmProgramParameter *p) { return (unsigned)p->index; }

typedef struct {
    MockProg *p; int nattr; SceGxmVertexAttribute a[KH1_VTX_ATTRS]; u32 stride; int colclamp;
    int ix16; /* 2026-11-03: SCE_GXM_INDEX_SOURCE_INDEX_16BIT: the Vita fetches an index's low 16 bits only */
    int sv_known, sv[KH1_VTX_ATTRS]; /* #519: each attribute's shader variable (-1 none), looked up by name once */
} MockVP;
typedef struct { MockProg *p; int blend; SceGxmBlendInfo bi; int fetch; } MockFP;

/* 2026-11-03: host/vita/main.c's data folder, which gxm.c's shot= writes into (main.c is not in this link) */
const char kh1_vita_dir[] = "out/gxmcheck";

int sceGxmShaderPatcherRegisterProgram(SceGxmShaderPatcher *sp, const SceGxmProgram *h, SceGxmShaderPatcherId *id) {
    (void)sp;
    *id = (SceGxmShaderPatcherId)h;
    return 0;
}
int sceGxmShaderPatcherCreateVertexProgram(SceGxmShaderPatcher *sp, SceGxmShaderPatcherId id, const SceGxmVertexAttribute *a,
                                           unsigned int n, const SceGxmVertexStream *s, unsigned int ns, SceGxmVertexProgram **out) {
    MockVP *v = (MockVP *)calloc(1, sizeof *v);
    (void)sp; (void)ns;
    v->p = (MockProg *)id;
    v->colclamp = strstr(v->p->text, "ocol : COLOR") != 0; /* 2026-10-31: clamped as on the Vita (vertex() below) */
    v->nattr = (int)n;
    memcpy(v->a, a, n * sizeof *a);
    v->stride = s->stride;
    v->ix16 = s->indexSource == SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
    *out = (SceGxmVertexProgram *)v;
    return 0;
}
int sceGxmShaderPatcherCreateFragmentProgram(SceGxmShaderPatcher *sp, SceGxmShaderPatcherId id, SceGxmOutputRegisterFormat f,
                                             SceGxmMultisampleMode m, const SceGxmBlendInfo *bi, const SceGxmProgram *vp,
                                             SceGxmFragmentProgram **out) {
    MockFP *p = (MockFP *)calloc(1, sizeof *p);
    (void)sp; (void)f; (void)m; (void)vp;
    p->p = (MockProg *)id;
    p->fetch = p->p && p->p->text && strstr(p->p->text, "__nativecolor") != 0; /* a frame read (gxm.c) */
    if (bi) { p->blend = 1; p->bi = *bi; }
    *out = (SceGxmFragmentProgram *)p;
    return 0;
}

/* ---- surfaces, textures ---- */
int sceGxmMapMemory(void *b, SceSize s, SceGxmMemoryAttribFlags a) { (void)b; (void)s; (void)a; return 0; }
int sceGxmCreateRenderTarget(const SceGxmRenderTargetParams *p, SceGxmRenderTarget **rt) {
    (void)p;
    *rt = (SceGxmRenderTarget *)malloc(4);
    return 0;
}
int sceGxmDestroyRenderTarget(SceGxmRenderTarget *rt) {
    free(rt);
    return 0;
}
int sceGxmColorSurfaceInit(SceGxmColorSurface *s, SceGxmColorFormat f, SceGxmColorSurfaceType t, SceGxmColorSurfaceScaleMode sm,
                           SceGxmOutputRegisterSize o, unsigned int w, unsigned int h, unsigned int stride, void *data) {
    (void)f; (void)t; (void)sm; (void)o;
    memset(s, 0, sizeof *s);
    s->pbeEmitWords[0] = (unsigned)(uintptr_t)data;
    s->pbeEmitWords[1] = stride;
    s->pbeEmitWords[2] = w;
    s->pbeEmitWords[3] = h;
    return 0;
}
int sceGxmDepthStencilSurfaceInit(SceGxmDepthStencilSurface *s, SceGxmDepthStencilFormat f, SceGxmDepthStencilSurfaceType t,
                                  unsigned int stride, void *d, void *st) {
    (void)f; (void)t; (void)st;
    memset(s, 0, sizeof *s);
    s->depthData = d;
    s->backgroundControl = stride; /* the mock's: samples a row (its memory is linear here) */
    s->backgroundDepth = 1.0f;
    return 0;
}
void sceGxmDepthStencilSurfaceSetForceLoadMode(SceGxmDepthStencilSurface *s, SceGxmDepthStencilForceLoadMode m) {
    s->zlsControl = (s->zlsControl & ~2u) | (m ? 2u : 0);
}
void sceGxmDepthStencilSurfaceSetForceStoreMode(SceGxmDepthStencilSurface *s, SceGxmDepthStencilForceStoreMode m) {
    s->zlsControl = (s->zlsControl & ~4u) | (m ? 4u : 0);
}

/* SceGxmTexture as the mock packs it: word 0 the data, 1 the format code | byte stride << 4, 2 (w - 1) | (h - 1) << 12 |
 * min << 24 | mag << 25 | u addr << 26 | v addr << 28, 3 the palette */
enum { TF_RGBA8, TF_5551, TF_P8, TF_P4, TF_BAD };
static u32 tf_code(SceGxmTextureFormat f) {
    return f == SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR ? TF_RGBA8 : f == SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ABGR ? TF_5551
           : f == SCE_GXM_TEXTURE_FORMAT_P8_ABGR ? TF_P8 : f == SCE_GXM_TEXTURE_FORMAT_P4_ABGR ? TF_P4 : TF_BAD;
}
static u32 *tw(SceGxmTexture *t) { return (u32 *)t; }
static int tex_init(SceGxmTexture *t, const void *d, SceGxmTextureFormat f, unsigned w, unsigned h, unsigned stride) {
    u32 c = tf_code(f);
    if (c == TF_BAD || !w || !h || w > 4096 || h > 4096) return -1;
    if (!stride) {
        u32 a = (w + 7) & ~7u;
        stride = c == TF_RGBA8 ? a * 4 : c == TF_5551 ? a * 2 : c == TF_P8 ? a : a / 2;
    }
    tw(t)[0] = (u32)(uintptr_t)d;
    tw(t)[1] = c | stride << 4;
    tw(t)[2] = (w - 1) | (h - 1) << 12;
    tw(t)[3] = 0;
    return 0;
}
int sceGxmTextureInitLinear(SceGxmTexture *t, const void *d, SceGxmTextureFormat f, unsigned w, unsigned h, unsigned mips) {
    (void)mips;
    return tex_init(t, d, f, w, h, 0);
}
int sceGxmTextureInitLinearStrided(SceGxmTexture *t, const void *d, SceGxmTextureFormat f, unsigned w, unsigned h, unsigned bs) {
    return tex_init(t, d, f, w, h, bs);
}
int sceGxmTextureSetMinFilter(SceGxmTexture *t, SceGxmTextureFilter f) { tw(t)[2] = (tw(t)[2] & ~(1u << 24)) | (f == SCE_GXM_TEXTURE_FILTER_LINEAR) << 24; return 0; }
int sceGxmTextureSetMagFilter(SceGxmTexture *t, SceGxmTextureFilter f) { tw(t)[2] = (tw(t)[2] & ~(1u << 25)) | (f == SCE_GXM_TEXTURE_FILTER_LINEAR) << 25; return 0; }
int sceGxmTextureSetUAddrMode(SceGxmTexture *t, SceGxmTextureAddrMode m) { tw(t)[2] = (tw(t)[2] & ~(3u << 26)) | (m == SCE_GXM_TEXTURE_ADDR_CLAMP) << 26; return 0; }
int sceGxmTextureSetVAddrMode(SceGxmTexture *t, SceGxmTextureAddrMode m) { tw(t)[2] = (tw(t)[2] & ~(3u << 28)) | (m == SCE_GXM_TEXTURE_ADDR_CLAMP) << 28; return 0; }
int sceGxmTextureSetPalette(SceGxmTexture *t, const void *p) {
    if ((uintptr_t)p & 63) { printf("kh1-gxm-mock: a palette not 64-byte aligned\n"); return -1; }
    tw(t)[3] = (u32)(uintptr_t)p;
    return 0;
}

/* ---- the context ---- */
static struct {
    int raster;               /* draws are rasterised (else only counted) */
    int point;                /* KH1_HOST_GXM_POINT */
    u32 *col, cstride, cw, ch; /* the scene's colour surface */
    SceGxmDepthStencilSurface *ds;
    u32 *z, zstride;          /* depth (24 bits) | stencil << 24, linear */
    u32 *zsave;               /* a scene's depth memory when it is not stored */
    MockVP *vp;
    MockFP *fp;
    SceGxmTexture tex[4];
    const u8 *stream;
    f32 vx[2], vy[2], vz[2];  /* viewport: offset, scale */
    u32 clip_mode, cx0, cy0, cx1, cy1;
    SceGxmDepthFunc zfunc;
    int zwrite;
    SceGxmStencilFunc sfunc;
    SceGxmStencilOp sfail, zfail, zpass;
    u32 smask, swmask, sref;
    f32 vub[64 + KH1_NAT_MATS * 16], fub[64]; /* the vertex buffer has room for a native shader's u_m (natdraw.h) */
    SceGxmCullMode cull;
    u32 draws, tris, pixels, lost;
    u32 n_in, n_disc, n_zfail; /* KH1_HOST_GXM_CALLS: a draw's covered, discarded and depth-failed pixels */
    u32 n_same;               /* 2026-11-14: and the ones it wrote that left colour, depth and stencil as they were */
    u32 call;                 /* the gxmrec call the draw comes from (gxm.c kh1_gxm_cur_call) */
    /* KH1_HOST_GXM_COST: the scene's work, as a tiled GPU spends it (vita-build.md "The GPU's work in the Dive") */
    u32 c_frag, c_fetch, c_blend, c_tex, c_tris, c_draws, c_verts, c_zload, c_zstore;
} g;
static int cost;          /* KH1_HOST_GXM_COST */
/* 2026-11-14: KH1_HOST_GXM_SPARSE=S rasterises only the pixels whose column and row are each S / 2 past a multiple of S,
 * or within two of the target's edge (the shader's interpreter is ~1 us a statement under qemu: a menu's fifteen
 * full-screen layers are minutes a picture).  Each such pixel is computed as before, from the same inputs when every
 * texture it reads is one the CPU wrote; a target sampled at another scale reads pixels that were never drawn (the
 * same ones in two runs), so two runs' hashes still compare.  A check of one path against another, not a picture */
static u32 sparse;
static int dbg_verts = -1, dbg_calls = -1; /* KH1_HOST_GXM_VERTS / _CALLS, asked once (a getenv a pixel before) */
/* 2026-11-14 (KH1_HOST_GXM_CALLS; tools/host/filltable.py): the blended or alpha-tested writes a later opaque write of
 * the same scene covers (work a tile renderer has done by then: it shades a blended fragment when it arrives).  A count
 * a pixel of such writes since the last opaque one; an opaque write adds it to the covering draw's `hidden` */
static u16 *pendw;
static size_t pendw_n;
static u32 n_hidden;
static int draw_costly; /* the draw being rasterised blends or can discard */
/* 2026-11-15 (docs/first-district-gpu.md; KH1_HOST_GXM_CALLS): what a tile-based deferred GPU shades of a scene.  An
 * opaque fragment (no blend, no discard, no frame read, every channel written) is shaded only if it is still the
 * pixel's front one when a fragment that reads the target arrives or the scene ends; a fragment that blends, reads the
 * frame or can discard is shaded when it arrives and passes depth.  popq: a pixel holds an opaque fragment not yet
 * shaded.  t_op: opaque fragments shaded; t_hid: opaque ones never shaded (covered first); t_cost: the others shaded.
 * And each draw's source alpha range among the fragments it wrote (a_lo .. a_hi, the output's alpha byte): a blended
 * draw whose alpha is 255 throughout (0x80 on the GS's scale) writes what an opaque one would */
static u8 *popq;
static size_t popq_n;
static u32 t_op, t_hid, t_cost, a_lo = 255, a_hi;
static int draw_reads; /* the draw being rasterised reads the target (a blend, a frame read, a partial mask) */
/* 2026-11-14 (gxmrec.h bgkeep): the scene being run is the keep scene.  Only pictures' frames are rasterised, and the
 * kept background is drawn once, in whatever frame its draws had stayed the same for long enough: its scene is
 * rasterised in any frame, or a later picture would copy a target that was never drawn */
static int scene_keep;
static u32 keep_px; /* #519: g.pixels at the keep scene's begin */
static u32 frame;
static struct { u32 scenes, px, zl, zs, frag, fetch, blend, draws, verts, tris; } cf; /* the frame's totals */
static u32 cscene;

SceGxmContext *vita2d_get_context(void) { static int c; return (SceGxmContext *)&c; }
SceGxmShaderPatcher *vita2d_get_shader_patcher(void) { static int p; return (SceGxmShaderPatcher *)&p; }
void *vita2d_pool_memalign(unsigned int size, unsigned int align) { static u8 pool[4096] __attribute__((aligned(64))); (void)align; return size <= sizeof pool ? pool : 0; }
/* session 137v: the GPU runs a scene after its end, as late as sceGxmFinish, on the memory as it is then (a
 * texture, palette or vertex the CPU rewrote after the draw was issued is what the GPU reads): the scenes and
 * their draws are queued, each draw with the context's state at its call, and run at sceGxmFinish (and after
 * each frame, where gxm.c's next frame starts with one) */
typedef struct {
    int op;                                /* 0 begin, 1 draw, 2 end */
    SceGxmColorSurface cs;                 /* begin */
    SceGxmDepthStencilSurface ds;          /* as it is at the begin (its load / store modes) */
    SceGxmPrimitiveType t;                 /* draw */
    const void *ix;
    int ix32; /* 2026-11-02: SCE_GXM_INDEX_FORMAT_U32 */
    unsigned n;
    u8 st[sizeof g];                       /* the context at the draw */
    int keep;                              /* begin (2026-11-14): bgkeep's keep scene, rasterised whether or not the frame is a picture's */
    SceGxmNotification fn;                 /* end: written once the scene has run (session 151) */
    int has_fn;
} Queued;
static Queued *queue;
static u32 nqueue, capqueue;
static Queued *enqueue(int op) {
    if (nqueue == capqueue) {
        capqueue = capqueue ? capqueue * 2 : 256;
        queue = realloc(queue, capqueue * sizeof *queue);
    }
    queue[nqueue].op = op;
    return &queue[nqueue++];
}
static void do_begin(const SceGxmColorSurface *cs, const SceGxmDepthStencilSurface *ds);
/* 2026-11-12 (ground-glitch, KH1_HOST_GXM_DF32=1): depth kept as the Vita's DF32M keeps it, a float per pixel (a
 * shadow of each depth surface, outside g, which a draw's state copy overwrites), instead of the 24-bit unorm the
 * mock stores by default (round(z x 0xFFFFFF)); stencil stays in the surface's words */
static int df32;
static struct { const u32 *base; f32 *f; size_t n; } zsh[16];
static f32 *zf_cur, *zf_save;
static f32 *zf_of(const u32 *base, size_t n) {
    u32 i;
    for (i = 0; i < 16 && zsh[i].base; i++)
        if (zsh[i].base == base) break;
    if (i == 16) i = 15;
    if (zsh[i].base != base || zsh[i].n < n) {
        zsh[i].f = realloc(zsh[i].f, n * sizeof(f32));
        if (zsh[i].base != base) { size_t k; for (k = 0; k < n; k++) zsh[i].f[k] = 1.0f; }
        zsh[i].base = base;
        zsh[i].n = n;
    }
    return zsh[i].f;
}
static void do_end(void);
static void do_draw(SceGxmPrimitiveType t, const void *ix, int ix32, unsigned int n);
static void flush(void) {
    u32 i;
    for (i = 0; i < nqueue; i++) {
        Queued *q = &queue[i];
        if (q->op == 0) { scene_keep = q->keep; do_begin(&q->cs, &q->ds); }
        else if (q->op == 2) {
            do_end();
            if (q->has_fn) *q->fn.address = q->fn.value;
        }
        else {
            /* the draw's state, keeping the scene's surfaces and the counters */
            u32 *col = g.col, cs = g.cstride, cw = g.cw, ch = g.ch, *z = g.z, zs = g.zstride, *zsave = g.zsave;
            SceGxmDepthStencilSurface *dsf = g.ds;
            u32 draws = g.draws, tris = g.tris, pixels = g.pixels, lost = g.lost, a = g.n_in, b = g.n_disc, c = g.n_zfail;
            u32 same = g.n_same;
            int raster = g.raster;
            u32 cc[9] = { g.c_frag, g.c_fetch, g.c_blend, g.c_tex, g.c_tris, g.c_draws, g.c_verts, g.c_zload, g.c_zstore };
            memcpy(&g, q->st, sizeof g);
            g.c_frag = cc[0]; g.c_fetch = cc[1]; g.c_blend = cc[2]; g.c_tex = cc[3]; g.c_tris = cc[4]; g.c_draws = cc[5];
            g.c_verts = cc[6]; g.c_zload = cc[7]; g.c_zstore = cc[8];
            g.col = col; g.cstride = cs; g.cw = cw; g.ch = ch; g.z = z; g.zstride = zs; g.zsave = zsave; g.ds = dsf;
            g.draws = draws; g.tris = tris; g.pixels = pixels; g.lost = lost; g.n_in = a; g.n_disc = b; g.n_zfail = c; g.n_same = same;
            g.raster = raster;
            do_draw(q->t, q->ix, q->ix32, q->n);
        }
    }
    nqueue = 0;
}
void sceGxmFinish(SceGxmContext *c) { (void)c; flush(); }

int sceGxmBeginScene(SceGxmContext *c, unsigned int flags, const SceGxmRenderTarget *rt, const SceGxmValidRegion *vr,
                     SceGxmSyncObject *vs, SceGxmSyncObject *fs, const SceGxmColorSurface *cs, const SceGxmDepthStencilSurface *ds) {
    Queued *q = enqueue(0);
    (void)c; (void)flags; (void)rt; (void)vr; (void)vs; (void)fs;
    q->cs = *cs;
    q->ds = *ds;
    { extern int kh1_gxm_in_keep; q->keep = kh1_gxm_in_keep; }
    g.clip_mode = SCE_GXM_REGION_CLIP_NONE;
    return 0;
}
static void do_begin(const SceGxmColorSurface *cs, const SceGxmDepthStencilSurface *ds) {
    g.col = (u32 *)(uintptr_t)cs->pbeEmitWords[0];
    g.cstride = cs->pbeEmitWords[1];
    g.cw = cs->pbeEmitWords[2];
    g.ch = cs->pbeEmitWords[3];
    g.ds = (SceGxmDepthStencilSurface *)ds;
    g.z = (u32 *)ds->depthData;
    g.zstride = ds->backgroundControl;
    g.c_frag = g.c_fetch = g.c_blend = g.c_tex = g.c_tris = g.c_draws = g.c_verts = 0;
    if (pendw_n < (size_t)g.ch * g.cstride) {
        pendw_n = (size_t)g.ch * g.cstride;
        pendw = realloc(pendw, pendw_n * sizeof *pendw);
    }
    if (pendw) memset(pendw, 0, (size_t)g.ch * g.cstride * sizeof *pendw);
    if (popq_n < (size_t)g.ch * g.cstride) {
        popq_n = (size_t)g.ch * g.cstride;
        popq = realloc(popq, popq_n);
    }
    if (popq) memset(popq, 0, (size_t)g.ch * g.cstride);
    t_op = t_hid = t_cost = 0;
    keep_px = g.pixels;
    g.c_zload = (ds->zlsControl & 2) != 0;
    g.c_zstore = (ds->zlsControl & 4) != 0;
    if (!(ds->zlsControl & 4)) { /* not to be stored: the memory as it is, put back at the end */
        g.zsave = realloc(g.zsave, (size_t)g.ch * g.zstride * 4);
        memcpy(g.zsave, g.z, (size_t)g.ch * g.zstride * 4);
    }
    if (!(ds->zlsControl & 2)) { /* not loaded: the background depth 1.0, stencil 0 */
        u32 y, x;
        for (y = 0; y < g.ch; y++)
            for (x = 0; x < g.cw; x++) g.z[y * g.zstride + x] = 0xFFFFFF;
    }
    if (df32) {
        size_t n = (size_t)g.ch * g.zstride;
        zf_cur = zf_of(g.z, n);
        if (!(ds->zlsControl & 4)) {
            zf_save = realloc(zf_save, n * sizeof(f32));
            memcpy(zf_save, zf_cur, n * sizeof(f32));
        }
        if (!(ds->zlsControl & 2)) {
            u32 y, x;
            for (y = 0; y < g.ch; y++)
                for (x = 0; x < g.cw; x++) zf_cur[y * g.zstride + x] = 1.0f;
        }
    }
}
int sceGxmEndScene(SceGxmContext *c, const SceGxmNotification *vn, const SceGxmNotification *fn) {
    Queued *q = enqueue(2);
    (void)c; (void)vn;
    q->has_fn = fn != 0;
    if (fn) q->fn = *fn;
    return 0;
}
volatile unsigned int *sceGxmGetNotificationRegion(void) { static volatile unsigned int r[512]; return r; }
static void do_end(void) {
    /* not stored: the scene's depth stays on chip and the surface's memory keeps what an earlier scene stored
     * (session 137v: the mock used to scribble it, which a later scene's load of that earlier store, past a scene
     * that only tests depth, does not see on the GPU) */
    if (g.ds && !(g.ds->zlsControl & 4)) memcpy(g.z, g.zsave, (size_t)g.ch * g.zstride * 4);
    if (df32 && g.ds && !(g.ds->zlsControl & 4) && zf_cur && zf_save) memcpy(zf_cur, zf_save, (size_t)g.ch * g.zstride * sizeof(f32));
    if (dbg_calls > 0 && g.raster && g.col && popq) { /* (the opaque fragments still waiting are shaded at the scene's end) */
        size_t q, n = (size_t)g.ch * g.cstride;
        for (q = 0; q < n; q++) t_op += popq[q];
        printf("kh1-gxm-tbdr: frame %u scene %u: %u x %u: a deferred GPU shades %u opaque fragments (%u more never, covered first) and %u "
               "that blend, read the frame or can discard\n", frame, cscene, g.cw, g.ch, t_op, t_hid, t_cost);
    }
    if (cost && g.raster && g.col) {
        printf("kh1-gxm-cost: frame %u scene %u: %u x %u at %p, depth load %u store %u; %u draws, %u vertices, %u triangles; "
               "%u fragments (%.2f screens), %u blended, %u textured, %u reading the frame\n", frame, cscene, g.cw, g.ch,
               (void *)g.col, g.c_zload, g.c_zstore, g.c_draws, g.c_verts, g.c_tris, g.c_frag,
               (double)g.c_frag / ((double)g.cw * g.ch), g.c_blend, g.c_tex, g.c_fetch);
        cf.scenes++;
        cf.px += g.cw * g.ch;
        cf.zl += g.c_zload ? g.cw * g.ch : 0;
        cf.zs += g.c_zstore ? g.cw * g.ch : 0;
        cf.frag += g.c_frag;
        cf.fetch += g.c_fetch;
        cf.blend += g.c_blend;
        cf.draws += g.c_draws;
        cf.verts += g.c_verts;
        cf.tris += g.c_tris;
    }
    if (scene_keep && g.col) /* #519: seconds of work in a frame that is no picture's: said, so a slow frame is not taken for a hang */
        printf("kh1-gxm-mock: a kept background rasterised in frame %u: %u pixels\n", frame, g.pixels - keep_px);
    cscene++;
    g.col = 0;
}
void sceGxmSetViewport(SceGxmContext *c, float xo, float xs, float yo, float ys, float zo, float zs) {
    (void)c;
    g.vx[0] = xo; g.vx[1] = xs; g.vy[0] = yo; g.vy[1] = ys; g.vz[0] = zo; g.vz[1] = zs;
}
/* natdraw.h's reading: window coordinates are y down, and a triangle is clockwise when cross(b - a, c - a) > 0 there */
void sceGxmSetCullMode(SceGxmContext *c, SceGxmCullMode m) { (void)c; g.cull = m; }
void sceGxmSetTwoSidedEnable(SceGxmContext *c, SceGxmTwoSidedMode m) { (void)c; (void)m; }
void sceGxmSetFrontPointLineWidth(SceGxmContext *c, unsigned int w) { (void)c; (void)w; }
void sceGxmSetRegionClip(SceGxmContext *c, SceGxmRegionClipMode m, unsigned x0, unsigned y0, unsigned x1, unsigned y1) {
    (void)c;
    g.clip_mode = m; g.cx0 = x0; g.cy0 = y0; g.cx1 = x1; g.cy1 = y1;
}
void sceGxmSetVertexProgram(SceGxmContext *c, const SceGxmVertexProgram *p) { (void)c; g.vp = (MockVP *)p; }
void sceGxmSetFragmentProgram(SceGxmContext *c, const SceGxmFragmentProgram *p) { (void)c; g.fp = (MockFP *)p; }
void sceGxmSetFrontDepthFunc(SceGxmContext *c, SceGxmDepthFunc f) { (void)c; g.zfunc = f; }
void sceGxmSetFrontDepthWriteEnable(SceGxmContext *c, SceGxmDepthWriteMode m) { (void)c; g.zwrite = m == SCE_GXM_DEPTH_WRITE_ENABLED; }
void sceGxmSetFrontStencilFunc(SceGxmContext *c, SceGxmStencilFunc f, SceGxmStencilOp sf, SceGxmStencilOp zf, SceGxmStencilOp zp,
                               unsigned char cm, unsigned char wm) {
    (void)c;
    g.sfunc = f; g.sfail = sf; g.zfail = zf; g.zpass = zp; g.smask = cm; g.swmask = wm;
}
void sceGxmSetFrontStencilRef(SceGxmContext *c, unsigned int r) { (void)c; g.sref = r; }
int sceGxmReserveVertexDefaultUniformBuffer(SceGxmContext *c, void **b) { (void)c; memset(g.vub, 0, sizeof g.vub); *b = g.vub; return 0; }
int sceGxmReserveFragmentDefaultUniformBuffer(SceGxmContext *c, void **b) { (void)c; memset(g.fub, 0, sizeof g.fub); *b = g.fub; return 0; }
int sceGxmSetUniformDataF(void *b, const SceGxmProgramParameter *p, unsigned int off, unsigned int n, const float *d) {
    if (p->kind != P_UNIFORM || p->index * 4 + off + n > ((f32 *)b == g.vub ? 64u + 512u : 64u)) return -1;
    memcpy((f32 *)b + p->index * 4 + off, d, n * sizeof *d);
    return 0;
}
int sceGxmSetVertexStream(SceGxmContext *c, unsigned int i, const void *d) { (void)c; if (!i) g.stream = (const u8 *)d; return 0; }
int sceGxmSetFragmentTexture(SceGxmContext *c, unsigned int i, const SceGxmTexture *t) { (void)c; if (i < 4) g.tex[i] = *t; return 0; }

/* ---- sampling ---- */
static u32 texel(const SceGxmTexture *t, s32 x, s32 y) {
    const u32 *w = (const u32 *)t;
    s32 tw_ = (s32)(w[2] & 0xFFF) + 1, th = (s32)(w[2] >> 12 & 0xFFF) + 1;
    u32 code = w[1] & 15, stride = w[1] >> 4;
    const u8 *row;
    if (w[2] >> 26 & 3) x = x < 0 ? 0 : x >= tw_ ? tw_ - 1 : x;
    else x = ((x % tw_) + tw_) % tw_;
    if (w[2] >> 28 & 3) y = y < 0 ? 0 : y >= th ? th - 1 : y;
    else y = ((y % th) + th) % th;
    row = (const u8 *)(uintptr_t)w[0] + (u32)y * stride;
    switch (code) {
    case TF_RGBA8: { u32 v; memcpy(&v, row + x * 4, 4); return v; }
    case TF_5551: {
        u32 h = row[x * 2] | row[x * 2 + 1] << 8, r = h & 31, gg = h >> 5 & 31, b = h >> 10 & 31;
        /* the GPU widens 5 bits by repeating the top ones (31 is 0xFF) */
        return (r << 3 | r >> 2) | (gg << 3 | gg >> 2) << 8 | (b << 3 | b >> 2) << 16 | (h >> 15 ? 0xFFu : 0) << 24;
    }
    case TF_P8: return ((const u32 *)(uintptr_t)w[3])[row[x]];
    case TF_P4: return ((const u32 *)(uintptr_t)w[3])[row[x >> 1] >> (x & 1) * 4 & 15];
    }
    return 0;
}

static void sample(void *ctx, f32 s, f32 t, f32 out[4]) {
    const SceGxmTexture *tx = (const SceGxmTexture *)ctx;
    const u32 *w = (const u32 *)tx;
    f32 tw_ = (f32)((w[2] & 0xFFF) + 1), th = (f32)((w[2] >> 12 & 0xFFF) + 1), u = s * tw_ - 0.5f, v = t * th - 0.5f;
    u32 i;
    if (!w[0]) { memset(out, 0, 16); return; }
    if (g.point || !(w[2] >> 24 & 1)) {
        u32 c = texel(tx, (s32)(s * tw_ + 4096.0f) - 4096, (s32)(t * th + 4096.0f) - 4096);
        for (i = 0; i < 4; i++) out[i] = (f32)(c >> i * 8 & 0xFF) / 255.0f;
    } else {
        s32 x0 = (s32)(u + 4096.0f) - 4096, y0 = (s32)(v + 4096.0f) - 4096;
        f32 fx = u - (f32)x0, fy = v - (f32)y0;
        u32 a = texel(tx, x0, y0), b = texel(tx, x0 + 1, y0), c = texel(tx, x0, y0 + 1), d = texel(tx, x0 + 1, y0 + 1);
        for (i = 0; i < 4; i++) {
            f32 top = (f32)(a >> i * 8 & 0xFF) * (1 - fx) + (f32)(b >> i * 8 & 0xFF) * fx;
            f32 bot = (f32)(c >> i * 8 & 0xFF) * (1 - fx) + (f32)(d >> i * 8 & 0xFF) * fx;
            out[i] = (top * (1 - fy) + bot * fy) / 255.0f;
        }
    }
}

/* ---- the rasteriser ---- */
typedef struct {
    f32 x, y, z; f32 col[4], tc[4], fog;
    f32 c[4];   /* the clip-space position as the shader wrote it */
    f32 iw;     /* 1 / w for perspective-correct attributes (0: w was 1 for the whole triangle: linear, as before) */
} Vary;

static int sv_of(const char *name) {
    return !strcmp(name, "pos") ? KH1_SV_POS : !strcmp(name, "col") ? KH1_SV_COL : !strcmp(name, "tc") ? KH1_SV_TC
           : !strcmp(name, "fog") ? KH1_SV_FOG : !strcmp(name, "mi") ? KH1_SV_MI
           : !strcmp(name, "mi2") ? KH1_SV_MI2 : !strcmp(name, "pos2") ? KH1_SV_POS2
           : !strcmp(name, "mi3") ? KH1_SV_MI3 : !strcmp(name, "pos3") ? KH1_SV_POS3 /* 2026-11-07: the four-bone shaders' */
           : !strcmp(name, "mi4") ? KH1_SV_MI4 : !strcmp(name, "pos4") ? KH1_SV_POS4
           : !strcmp(name, "mi45") ? KH1_SV_MI45 : !strcmp(name, "pos5") ? KH1_SV_POS5 : -1; /* (2026-11-12: five bones) */
}

static const struct SceGxmProgramParameter *param(const MockProg *p, int kind, int index) {
    int i;
    for (i = 0; i < p->nparam; i++)
        if (p->param[i].kind == kind && p->param[i].index == index) return &p->param[i];
    return 0;
}

/* ---- #519: a shader's text decoded once ----
 * kh1_shader_run reads the text again for every pixel: under qemu ~0.1-0.3 ms each, so the 2.5-4 M pixels of a menu's kept
 * background (bgkeep's scene, rasterised in any frame) took many minutes, in which no frame was drawn and the game, whose
 * frames the queue holds, stood still.  Here each body line becomes an Op (its form by kh1_shader_forms' own text, its
 * operands as indices into KH1ShaderRun.v), by the same rules in the same order.  A program with a line this does not know
 * runs by its text, as before */
enum { OP_MOV, OP_ADD, OP_SUB, OP_MUL, OP_MAD, OP_DIV, OP_FLOORMUL, OP_FLOORMUL3, OP_CEILMUL, OP_ROUND, OP_MIN, OP_CLAMP,
       OP_STEP, OP_LERP, OP_TEX, OP_TEXP, OP_DOTM, OP_CLIP, OP_NONE };
static const struct { const char *form; u8 op, no; } op_forms[] = {
    { "%", OP_MOV, 1 }, { "% + %", OP_ADD, 2 }, { "% - %", OP_SUB, 2 }, { "% * %", OP_MUL, 2 }, { "% * % + %", OP_MAD, 3 },
    { "% / %", OP_DIV, 2 }, { "floor(% * %)", OP_FLOORMUL, 2 }, { "floor(% * % * %)", OP_FLOORMUL3, 3 },
    { "ceil(% * %)", OP_CEILMUL, 2 }, { "floor(% * % + %)", OP_ROUND, 3 }, { "min(%, %)", OP_MIN, 2 },
    { "clamp(%, %, %)", OP_CLAMP, 3 }, { "step(%, %)", OP_STEP, 2 }, { "lerp(%, %, %)", OP_LERP, 3 },
    { "tex2D(tex, %)", OP_TEX, 1 }, { "tex2Dproj(tex, %)", OP_TEXP, 1 }, { "dot(u_m[(int)%], %)", OP_DOTM, 2 },
    { "clip(%)", OP_CLIP, 1 },
};
typedef struct { u8 n, lit, ix[4]; f32 c; } Opnd;    /* n components, each v[0][ix[i]], or the literal c */
typedef struct { u8 op, w, nd, vn, dst[4]; Opnd o[3]; } Op; /* w components computed; nd written, from a value of vn */
struct Code {
    int text;                 /* a line not decoded: run the text */
    int nat;                  /* "__nativecolor": the output holds bytes */
    u32 n;
    const struct SceGxmProgramParameter *samp;
    int um;                   /* u_m's first word in the uniform buffer, or -1 */
    int nu;
    struct { u8 sv; u16 at; } u[24]; /* the uniforms: variable, first word */
    Op op[];
};
static int text_mode;         /* KH1_HOST_GXM_TEXT: 1 the text for every run, 2 both and compare */
static u32 text_runs, text_bad, text_undecoded;

static int op_scalar(u32 i) {
    return i == KH1_SV_FOG || i == KH1_SV_OFOG || i == KH1_SV_MI || i == KH1_SV_MI2 || i == KH1_SV_MI3 || i == KH1_SV_MI4 || i == KH1_SV_SI;
}
static int op_var(const char *s, u32 n, u8 ix[4], u32 *cnt, u32 *var) {
    static const struct { const char *name; int sv; } vars[] = {
        { "col", KH1_SV_COL }, { "tc", KH1_SV_TC }, { "fog", KH1_SV_FOG }, { "pos", KH1_SV_POS }, { "dst", KH1_SV_DST },
        { "u_a", KH1_SV_UA }, { "u_b", KH1_SV_UB }, { "u_r", KH1_SV_UR }, { "u_c", KH1_SV_UC }, { "u_xf", KH1_SV_UXF },
        { "r0", KH1_SV_R0 }, { "r1", KH1_SV_R1 }, { "r2", KH1_SV_R2 }, { "r3", KH1_SV_R3 }, { "r4", KH1_SV_R4 }, { "r5", KH1_SV_R5 },
        { "r6", KH1_SV_R6 }, { "r7", KH1_SV_R7 }, { "ocolor", KH1_SV_OCOLOR }, { "opos", KH1_SV_OPOS }, { "ocol", KH1_SV_OCOL },
        { "otc", KH1_SV_OTC }, { "ofog", KH1_SV_OFOG }, { "mi", KH1_SV_MI }, { "mi2", KH1_SV_MI2 }, { "pos2", KH1_SV_POS2 },
        { "mi3", KH1_SV_MI3 }, { "pos3", KH1_SV_POS3 }, { "mi4", KH1_SV_MI4 }, { "pos4", KH1_SV_POS4 }, { "nrm", KH1_SV_NRM },
        { "ci", KH1_SV_CI }, { "si", KH1_SV_SI }, { "mi45", KH1_SV_MI45 }, { "pos5", KH1_SV_POS5 } };
    u32 l, i, j;
    for (l = 0; l < n && s[l] != '.'; l++) ;
    for (i = 0; i < sizeof vars / sizeof vars[0]; i++)
        if (strlen(vars[i].name) == l && !memcmp(vars[i].name, s, l)) break;
    if (i == sizeof vars / sizeof vars[0]) return 0;
    *var = i = (u32)vars[i].sv;
    if (l == n) {
        *cnt = op_scalar(i) ? 1 : 4;
        for (j = 0; j < 4; j++) ix[j] = (u8)(i * 4 + (*cnt == 1 ? 0 : j));
        return 1;
    }
    *cnt = n - l - 1;
    if (*cnt < 1 || *cnt > 4) return 0;
    for (j = 0; j < *cnt; j++) {
        const char *c = memchr("xyzw", s[l + 1 + j], 4);
        if (!c || (op_scalar(i) && *c != 'x')) return 0;
        ix[j] = (u8)(i * 4 + (u32)(*c == 'w' ? 3 : *c - 'x'));
    }
    if (*cnt == 1) ix[1] = ix[2] = ix[3] = ix[0]; /* (a scalar widens) */
    return 1;
}
static int op_literal(const char *s, u32 n, f32 *out) { /* shadergen.c's literal(), step for step: the same value */
    u32 i = 0;
    int neg = 0, dot = 0;
    double v = 0.0, scale = 1.0;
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
static int op_match(const char *s, u32 n, const char *p, Opnd *o) {
    u32 i = 0, no = 0, var, cnt;
    for (; *p; p++) {
        if (*p == '%') {
            u32 t = i;
            while (i < n && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '_' ||
                             s[i] == '.' || s[i] == '-')) i++;
            if (i == t || no == 3) return 0;
            memset(&o[no], 0, sizeof o[no]);
            if (op_literal(s + t, i - t, &o[no].c)) { o[no].lit = 1; o[no].n = 1; }
            else if (op_var(s + t, i - t, o[no].ix, &cnt, &var)) o[no].n = (u8)cnt;
            else return 0;
            no++;
            continue;
        }
        if (i == n || s[i] != *p) return 0;
        i++;
    }
    return i == n;
}
/* one body line into q: 0 when the interpreter would call it bad (or this cannot tell) */
static int op_line(const char *s, u32 n, Op *q) {
    const char **forms;
    const u32 *uses;
    u32 nf = kh1_shader_forms(&forms, &uses), f, k = 0, e = 0, var, cnt, i, w;
    int clip;
    memset(q, 0, sizeof *q);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\r')) n--;
    if (!n || s[n - 1] != ';') return 0;
    n--;
    clip = n >= 5 && !memcmp(s, "clip(", 5);
    if (!clip) {
        for (; e + 2 < n && !(s[e] == ' ' && s[e + 1] == '=' && s[e + 2] == ' '); e++) ;
        if (e + 2 >= n || !op_var(s, e, q->dst, &cnt, &var) || var < KH1_SV_R0) return 0;
        q->nd = (u8)cnt;
        s += e + 3;
        n -= e + 3;
    }
    for (f = 0; f < nf; f++) { /* the forms in the table's order, the first that matches; clip() is a statement of its own */
        if ((strncmp(forms[f], "clip(", 5) == 0) != clip) continue;
        if (op_match(s, n, forms[f], q->o)) break;
    }
    if (f == nf) return 0;
    for (k = 0; k < sizeof op_forms / sizeof op_forms[0]; k++)
        if (!strcmp(op_forms[k].form, forms[f])) break;
    if (k == sizeof op_forms / sizeof op_forms[0]) return 0; /* a form added to shadergen.c only */
    q->op = op_forms[k].op;
    if (q->op == OP_DOTM) {
        if (q->o[0].n != 1 || q->o[1].n != 4) return 0;
        q->vn = 1;
    } else if (q->op == OP_TEX || q->op == OP_TEXP) {
        if (q->o[0].n < (q->op == OP_TEXP ? 3 : 2)) return 0;
        q->vn = 4;
    } else {
        for (w = q->o[0].n, i = 1; i < op_forms[k].no; i++) { /* a scalar widens, other sizes must agree */
            if (w == 1 || w == q->o[i].n) w = q->o[i].n;
            else if (q->o[i].n != 1) return 0;
        }
        q->vn = q->w = (u8)w;
    }
    return clip || q->vn == 1 || q->vn == q->nd;
}
static struct Code *decode(MockProg *p) {
    static const struct { const char *name; int sv; } un[] = { { "u_a", KH1_SV_UA }, { "u_b", KH1_SV_UB }, { "u_r", KH1_SV_UR },
                                                               { "u_c", KH1_SV_UC }, { "u_xf", KH1_SV_UXF } };
    struct Code *c;
    const char *t = p->text, *e, *s;
    u32 lines = 1;
    int body = 0, i, j;
    for (e = t; *e; e++) lines += *e == '\n';
    c = (struct Code *)calloc(1, sizeof *c + lines * sizeof(Op));
    c->um = -1;
    c->samp = param(p, P_SAMPLER, 0);
    for (i = 0; i < 5; i++)
        for (j = 0; j < p->nparam; j++)
            if (p->param[j].kind == P_UNIFORM && !strcmp(p->param[j].name, un[i].name)) {
                c->u[c->nu].sv = (u8)un[i].sv;
                c->u[c->nu++].at = (u16)(p->param[j].index * 4);
            }
    for (j = 0; j < p->nparam; j++)
        if (p->param[j].kind == P_UNIFORM && !strcmp(p->param[j].name, "u_m")) c->um = p->param[j].index * 4;
    for (; *t; t = *e ? e + 1 : e) { /* kh1_shader_run's walk */
        for (e = t; *e && *e != '\n'; e++) ;
        for (s = t; s < e && *s == ' '; s++) ;
        if (!body && e - s > 14 && !memcmp(s, "__nativecolor ", 14)) c->nat = 1;
        if (s < e && *s == '{') body = 1;
        else if (s < e && *s == '}') body = 0;
        else if (body && s < e && !(s + 1 < e && s[0] == '/' && s[1] == '/') && !(e - s > 7 && !memcmp(s, "float4 ", 7))) {
            if (op_line(s, (u32)(e - s), &c->op[c->n])) c->n++;
            else if (!c->text) {
                c->text = 1;
                text_undecoded++;
                printf("kh1-gxm-mock: a shader line not decoded, its text is run instead: %.*s\n", (int)(e - s), s);
            }
        }
    }
    p->code = c;
    return c;
}
static f32 op_floor(f32 x) { /* shadergen.c's flo() */
    s32 i = (s32)x;
    return (f32)(x < (f32)i ? i - 1 : i);
}
static void code_run(const struct Code *c, KH1ShaderRun *r) {
    f32 *v = r->v[0];
    const Op *q = c->op, *end = q + c->n;
    u32 i;
    r->discarded = 0;
    r->lines = r->bad = r->bad_line = 0;
    memset(r->v[KH1_SV_R0], 0, 8 * sizeof r->v[0]);
    for (; q < end; q++) {
        const f32 *pa = q->o[0].lit ? &q->o[0].c : v, *pb = q->o[1].lit ? &q->o[1].c : v, *pc = q->o[2].lit ? &q->o[2].c : v;
        const u8 *ia = q->o[0].ix, *ib = q->o[1].ix, *ic = q->o[2].ix; /* (a literal's are all 0) */
        f32 t[4];
#define EACH(x) for (i = 0; i < q->w; i++) { f32 a = pa[ia[i]]; t[i] = (x); } break
#define EACH2(x) for (i = 0; i < q->w; i++) { f32 a = pa[ia[i]], b = pb[ib[i]]; t[i] = (x); } break
#define EACH3(x) for (i = 0; i < q->w; i++) { f32 a = pa[ia[i]], b = pb[ib[i]], d = pc[ic[i]]; t[i] = (x); } break
        switch (q->op) {
        case OP_MOV: EACH(a);
        case OP_ADD: EACH2(a + b);
        case OP_SUB: EACH2(a - b);
        case OP_MUL: EACH2(a * b);
        case OP_MAD: EACH3(a * b + d);
        case OP_DIV: EACH2(a / b);
        case OP_FLOORMUL: EACH2(op_floor(a * b));
        case OP_FLOORMUL3: EACH3(op_floor(a * b * d));
        case OP_CEILMUL: EACH2(-op_floor(-(a * b)));
        case OP_ROUND: EACH3(op_floor(a * b + d));
        case OP_MIN: EACH2(a < b ? a : b);
        case OP_CLAMP: EACH3(a < b ? b : a > d ? d : a);
        case OP_STEP: EACH2(b >= a ? 1.0f : 0.0f);
        case OP_LERP: EACH3(a + (b - a) * d);
        case OP_TEX:
            if (!r->tex) { r->bad++; continue; }
            r->tex(r->ctx, pa[ia[0]], pa[ia[1]], t);
            break;
        case OP_TEXP:
            if (!r->tex) { r->bad++; continue; }
            r->tex(r->ctx, pa[ia[0]] / pa[ia[2]], pa[ia[1]] / pa[ia[2]], t);
            break;
        case OP_DOTM: {
            s32 row = (s32)pa[ia[0]];
            if (!r->um || row < 0 || (u32)row >= r->um_rows) { r->bad++; continue; }
            t[0] = r->um[row * 4] * pb[ib[0]] + r->um[row * 4 + 1] * pb[ib[1]] + r->um[row * 4 + 2] * pb[ib[2]] + r->um[row * 4 + 3] * pb[ib[3]];
            break;
        }
        case OP_CLIP:
            for (i = 0; i < q->w; i++)
                if (pa[ia[i]] < 0.0f) r->discarded = 1;
            r->lines++;
            continue;
        }
        r->lines++;
        for (i = 0; i < q->nd; i++) v[q->dst[i]] = t[q->vn == 1 ? 0 : i];
    }
    if (c->nat)
        for (i = 0; i < 4; i++) r->v[KH1_SV_OCOLOR][i] /= 255.0f;
}
static void run_shader(const MockProg *p, KH1ShaderRun *r) {
    const struct Code *c = p->code;
    if (text_mode == 1 || c->text) { kh1_shader_run(p->text, r); return; }
    if (text_mode == 2) {
        KH1ShaderRun x = *r;
        kh1_shader_run(p->text, &x);
        code_run(c, r);
        text_runs++;
        if (memcmp(x.v, r->v, sizeof x.v) || x.discarded != r->discarded || x.bad != r->bad || x.lines != r->lines) {
            if (text_bad++ < 8)
                printf("kh1-gxm-mock: a decoded shader differs from its text: output %g %g %g %g for %g %g %g %g, discarded %d for %d, "
                       "%u lines for %u: '%.60s'\n", r->v[KH1_SV_OCOLOR][0], r->v[KH1_SV_OCOLOR][1], r->v[KH1_SV_OCOLOR][2], r->v[KH1_SV_OCOLOR][3],
                       x.v[KH1_SV_OCOLOR][0], x.v[KH1_SV_OCOLOR][1], x.v[KH1_SV_OCOLOR][2], x.v[KH1_SV_OCOLOR][3], r->discarded, x.discarded,
                       r->lines, x.lines, p->text);
            *r = x;
        }
        return;
    }
    code_run(c, r);
}

static void uniforms(const struct Code *c, const f32 *buf, KH1ShaderRun *r) {
    int i;
    for (i = 0; i < c->nu; i++) memcpy(r->v[c->u[i].sv], buf + c->u[i].at, 16);
}

static void vertex(u32 idx, Vary *o) {
    KH1ShaderRun r;
    const struct Code *code = g.vp->p->code;
    int i;
    memset(&r, 0, sizeof r);
    for (i = 0; i < g.vp->nattr; i++) {
        const SceGxmVertexAttribute *a = &g.vp->a[i];
        const u8 *src = g.stream + idx * g.vp->stride + a->offset;
        int sv = g.vp->sv[i], c;
        if (sv < 0) { g.lost++; continue; }
        r.v[sv][3] = 1.0f;
        for (c = 0; c < a->componentCount && c < 4; c++) {
            if (a->format == SCE_GXM_ATTRIBUTE_FORMAT_F32) memcpy(&r.v[sv][c], src + c * 4, 4);
            else r.v[sv][c] = (f32)src[c] / 255.0f;
        }
    }
    uniforms(code, g.vub, &r);
    if (code->um >= 0) { /* a native shader's matrices (natdraw.h) */
        r.um = g.vub + code->um;
        r.um_rows = KH1_NAT_MATS * 4;
    }
    run_shader(g.vp->p, &r);
    if (r.bad) g.lost++;
    memcpy(o->c, r.v[KH1_SV_OPOS], 16);
    o->iw = 0;
    /* window coordinates snapped to a sub-pixel grid (1/256 here), as a rasteriser's fixed point does */
    o->x = (f32)(s32)((r.v[KH1_SV_OPOS][0] * g.vx[1] + g.vx[0]) * 256.0f + 0.5f + 65536.0f * 256.0f) / 256.0f - 65536.0f;
    o->y = (f32)(s32)((r.v[KH1_SV_OPOS][1] * g.vy[1] + g.vy[0]) * 256.0f + 0.5f + 65536.0f * 256.0f) / 256.0f - 65536.0f;
    o->z = r.v[KH1_SV_OPOS][2] * g.vz[1] + g.vz[0];
    memcpy(o->col, r.v[KH1_SV_OCOL], 16);
    if (g.vp->colclamp) /* 2026-10-31: a COLOR varying is clamped to 0 .. 1 on the Vita's GPU (a native draw's col x w
                         * there drew P0's floor and P11's Keyblade black, shadergen.c) */
        for (i = 0; i < 4; i++) o->col[i] = o->col[i] < 0.0f ? 0.0f : o->col[i] > 1.0f ? 1.0f : o->col[i];
    memcpy(o->tc, r.v[KH1_SV_OTC], 16);
    o->fog = r.v[KH1_SV_OFOG][0];
}

static int stest(u32 f, u32 ref, u32 v) {
    switch (f) {
    case SCE_GXM_STENCIL_FUNC_NEVER: return 0;
    case SCE_GXM_STENCIL_FUNC_EQUAL: return ref == v;
    case SCE_GXM_STENCIL_FUNC_NOT_EQUAL: return ref != v;
    case SCE_GXM_STENCIL_FUNC_ALWAYS: return 1;
    }
    g.lost++;
    return 1;
}
static u32 sop(u32 op, u32 v) { return op == SCE_GXM_STENCIL_OP_REPLACE ? g.sref : op == SCE_GXM_STENCIL_OP_KEEP ? v : (g.lost++, v); }
static int ztest(u32 f, u32 z, u32 d) {
    switch (f) {
    case SCE_GXM_DEPTH_FUNC_NEVER: return 0;
    case SCE_GXM_DEPTH_FUNC_ALWAYS: return 1;
    case SCE_GXM_DEPTH_FUNC_GREATER: return z > d;
    case SCE_GXM_DEPTH_FUNC_GREATER_EQUAL: return z >= d;
    case SCE_GXM_DEPTH_FUNC_LESS: return z < d;
    case SCE_GXM_DEPTH_FUNC_LESS_EQUAL: return z <= d;
    case SCE_GXM_DEPTH_FUNC_EQUAL: return z == d;
    }
    return 1;
}
static f32 factor(u32 f, f32 sa, f32 da) {
    switch (f) {
    case SCE_GXM_BLEND_FACTOR_ZERO: return 0;
    case SCE_GXM_BLEND_FACTOR_ONE: return 1;
    case SCE_GXM_BLEND_FACTOR_SRC_ALPHA: return sa;
    case SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA: return 1 - sa;
    case SCE_GXM_BLEND_FACTOR_DST_ALPHA: return da;
    case SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA: return 1 - da;
    }
    g.lost++;
    return 1;
}

static void pixel(s32 x, s32 y, const Vary *v) {
    KH1ShaderRun r;
    const MockProg *fp = g.fp->p;
    const struct SceGxmProgramParameter *sp = fp->code->samp;
    u32 *z = &g.z[y * g.zstride + x], *c = &g.col[y * g.cstride + x], st = *z >> 24, zv, out = 0, i;
    int zsame = 0;
    f32 o[4];
    memset(&r, 0, sizeof r);
    memcpy(r.v[KH1_SV_COL], v->col, 16);
    memcpy(r.v[KH1_SV_TC], v->tc, 16);
    r.v[KH1_SV_FOG][0] = v->fog;
    r.v[KH1_SV_POS][0] = (f32)x + 0.5f;
    r.v[KH1_SV_POS][1] = (f32)y + 0.5f;
    r.v[KH1_SV_POS][3] = 1.0f;
    for (i = 0; i < 4; i++) r.v[KH1_SV_DST][i] = (f32)(*c >> i * 8 & 0xFF);
    uniforms(fp->code, g.fub, &r);
    r.tex = sample;
    r.ctx = sp ? &g.tex[sp->index] : 0;
    run_shader(fp, &r);
    if (r.bad) g.lost++;
    g.n_in++;
    g.c_frag++;
    if (g.fp->fetch) g.c_fetch++;
    if (sp) g.c_tex++;
    if (g.fp->blend && g.fp->bi.colorFunc != SCE_GXM_BLEND_FUNC_NONE) g.c_blend++;
    if (r.discarded) { g.n_disc++; t_cost++; return; }
    if (!stest(g.sfunc, g.sref & g.smask, st & g.smask)) {
        *z = (*z & 0xFFFFFF) | (((st & ~g.swmask) | (sop(g.sfail, st) & g.swmask)) & 0xFF) << 24;
        return;
    }
    {
        f32 zf = v->z < 0 ? 0 : v->z > 1 ? 1 : v->z;
        zv = (u32)(zf * 16777215.0f + 0.5f);
        if (df32) { /* the float itself, compared and written as the Vita's DF32M does */
            f32 *d = &zf_cur[z - g.z];
            int pass = g.zfunc == SCE_GXM_DEPTH_FUNC_ALWAYS ? 1 : g.zfunc == SCE_GXM_DEPTH_FUNC_NEVER ? 0
                       : g.zfunc == SCE_GXM_DEPTH_FUNC_GREATER ? zf > *d : g.zfunc == SCE_GXM_DEPTH_FUNC_GREATER_EQUAL ? zf >= *d
                       : g.zfunc == SCE_GXM_DEPTH_FUNC_LESS ? zf < *d : g.zfunc == SCE_GXM_DEPTH_FUNC_LESS_EQUAL ? zf <= *d
                       : zf == *d;
            if (pass && g.zwrite) *d = zf;
            zv = pass ? (g.zwrite ? zv : *z & 0xFFFFFF) : 0;
            if (!pass) {
                g.n_zfail++;
                *z = (*z & 0xFFFFFF) | (((st & ~g.swmask) | (sop(g.zfail, st) & g.swmask)) & 0xFF) << 24;
                return;
            }
            goto df32_pass;
        }
    }
    if (!ztest(g.zfunc, zv, *z & 0xFFFFFF)) {
        g.n_zfail++;
        *z = (*z & 0xFFFFFF) | (((st & ~g.swmask) | (sop(g.zfail, st) & g.swmask)) & 0xFF) << 24;
        return;
    }
df32_pass:
    {
        u32 znew = (g.zwrite ? zv : *z & 0xFFFFFF) | (((st & ~g.swmask) | (sop(g.zpass, st) & g.swmask)) & 0xFF) << 24;
        zsame = znew == *z;
        *z = znew;
    }
    for (i = 0; i < 4; i++) {
        f32 q = r.v[KH1_SV_OCOLOR][i];
        o[i] = (f32)(u32)((q < 0 ? 0 : q > 1 ? 1 : q) * 255.0f + 0.5f); /* UCHAR4 */
    }
    if (g.fp->blend && g.fp->bi.colorFunc != SCE_GXM_BLEND_FUNC_NONE) {
        f32 sa = o[3] / 255.0f, da = (f32)(*c >> 24) / 255.0f;
        for (i = 0; i < 3; i++) {
            f32 s = o[i] * factor(g.fp->bi.colorSrc, sa, da), d = (f32)(*c >> i * 8 & 0xFF) * factor(g.fp->bi.colorDst, sa, da), b;
            b = g.fp->bi.colorFunc == SCE_GXM_BLEND_FUNC_ADD ? s + d : g.fp->bi.colorFunc == SCE_GXM_BLEND_FUNC_SUBTRACT ? s - d : d - s;
            o[i] = (f32)(u32)((b < 0 ? 0 : b > 255 ? 255 : b) + 0.5f);
        }
        if (g.fp->bi.alphaFunc != SCE_GXM_BLEND_FUNC_ADD || g.fp->bi.alphaSrc != SCE_GXM_BLEND_FACTOR_ONE ||
            g.fp->bi.alphaDst != SCE_GXM_BLEND_FACTOR_ZERO)
            g.lost++;
    }
    {
        u32 mask = g.fp->blend ? g.fp->bi.colorMask : SCE_GXM_COLOR_MASK_ALL;
        static const u32 bit[4] = { SCE_GXM_COLOR_MASK_R, SCE_GXM_COLOR_MASK_G, SCE_GXM_COLOR_MASK_B, SCE_GXM_COLOR_MASK_A };
        for (i = 0; i < 4; i++) out |= (mask & bit[i] ? (u32)o[i] : *c >> i * 8 & 0xFF) << i * 8;
    }
    if (dbg_verts && x == 5 && y == 0) printf("kh1-gxm-mock:   pixel (5, 0) = %08x\n", out);
    if (out == *c && zsame) g.n_same++;
    if ((u32)o[3] < a_lo) a_lo = (u32)o[3];
    if ((u32)o[3] > a_hi) a_hi = (u32)o[3];
    if (popq) {
        u8 *pq = &popq[y * g.cstride + x];
        if (!draw_costly) { t_hid += *pq; *pq = 1; }
        else {
            t_cost++;
            if (draw_reads) t_op += *pq; else t_hid += *pq;
            *pq = 0;
        }
    }
    if (pendw) {
        u16 *pw = &pendw[y * g.cstride + x];
        if (draw_costly) { if (*pw != 0xFFFF) ++*pw; }
        else { n_hidden += *pw; *pw = 0; }
    }
    *c = out;
    g.pixels++;
}

static f32 edge(const Vary *a, const Vary *b, f32 x, f32 y) { return (b->x - a->x) * (y - a->y) - (b->y - a->y) * (x - a->x); }

static void triangle(const Vary *a, const Vary *b, const Vary *c) {
    f32 area = edge(a, b, c->x, c->y);
    s32 x0, y0, x1, y1, x, y;
    const Vary *p[3] = { a, b, c };
    if (area == 0) return;
    if ((g.cull == SCE_GXM_CULL_CCW && area < 0) || (g.cull == SCE_GXM_CULL_CW && area > 0)) return;
    if (area < 0) { p[1] = c; p[2] = b; area = -area; }
    x0 = (s32)(a->x < b->x ? (a->x < c->x ? a->x : c->x) : (b->x < c->x ? b->x : c->x)) - 1;
    x1 = (s32)(a->x > b->x ? (a->x > c->x ? a->x : c->x) : (b->x > c->x ? b->x : c->x)) + 1;
    y0 = (s32)(a->y < b->y ? (a->y < c->y ? a->y : c->y) : (b->y < c->y ? b->y : c->y)) - 1;
    y1 = (s32)(a->y > b->y ? (a->y > c->y ? a->y : c->y) : (b->y > c->y ? b->y : c->y)) + 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (s32)g.cw - 1) x1 = (s32)g.cw - 1;
    if (y1 > (s32)g.ch - 1) y1 = (s32)g.ch - 1;
    if (g.clip_mode == SCE_GXM_REGION_CLIP_OUTSIDE) {
        if (x0 < (s32)g.cx0) x0 = (s32)g.cx0;
        if (y0 < (s32)g.cy0) y0 = (s32)g.cy0;
        if (x1 > (s32)g.cx1) x1 = (s32)g.cx1;
        if (y1 > (s32)g.cy1) y1 = (s32)g.cy1;
    }
    g.tris++;
    g.c_tris++;
    for (y = y0; y <= y1; y++) {
        if (sparse && (u32)y % sparse != sparse / 2 && y >= 2 && y < (s32)g.ch - 2) continue;
        for (x = x0; x <= x1; x++) {
            f32 px = (f32)x + 0.5f, py = (f32)y + 0.5f, w[3];
            Vary v;
            int i, k, in = 1;
            if (sparse && (u32)x % sparse != sparse / 2 && x >= 2 && x < (s32)g.cw - 2) continue;
            for (i = 0; i < 3; i++) {
                const Vary *e0 = p[(i + 1) % 3], *e1 = p[(i + 2) % 3], *o = p[i];
                f32 e = edge(e0, e1, px, py);
                /* top-left: an edge exactly through the centre counts when it is a top edge (the triangle below it,
                 * y down) or a left edge (the triangle to its right) */
                if (e == 0) {
                    int top = e0->y == e1->y && o->y > e0->y;
                    int left = e0->y != e1->y && o->x > e0->x + (o->y - e0->y) * (e1->x - e0->x) / (e1->y - e0->y);
                    if (!top && !left) { in = 0; break; }
                } else if (e < 0) { in = 0; break; }
                w[i] = e / area;
            }
            if (dbg_verts && g.raster && x == 5 && y == 0) printf("kh1-gxm-mock:   pixel (5, 0) in %d\n", in);
            if (!in) continue;
            v.x = px; v.y = py;
            v.z = w[0] * p[0]->z + w[1] * p[1]->z + w[2] * p[2]->z;
            if (p[0]->iw != 0) { /* perspective-correct: the screen weights by 1 / w, normalised (z stays linear) */
                f32 s0 = w[0] * p[0]->iw, s1 = w[1] * p[1]->iw, s2 = w[2] * p[2]->iw, t = s0 + s1 + s2;
                w[0] = s0 / t; w[1] = s1 / t; w[2] = s2 / t;
            }
            for (k = 0; k < 4; k++) {
                v.col[k] = w[0] * p[0]->col[k] + w[1] * p[1]->col[k] + w[2] * p[2]->col[k];
                v.tc[k] = w[0] * p[0]->tc[k] + w[1] * p[1]->tc[k] + w[2] * p[2]->tc[k];
            }
            v.fog = w[0] * p[0]->fog + w[1] * p[1]->fog + w[2] * p[2]->fog;
            pixel(x, y, &v);
        }
    }
}

int sceGxmDraw(SceGxmContext *c, SceGxmPrimitiveType t, SceGxmIndexFormat f, const void *ix, unsigned int n) {
    Queued *q = enqueue(1);
    { extern u32 kh1_gxm_cur_call; g.call = kh1_gxm_cur_call; }
    (void)c;
    q->t = t;
    q->ix = ix;
    q->ix32 = f == SCE_GXM_INDEX_FORMAT_U32;
    q->n = n;
    memcpy(q->st, &g, sizeof g);
    return 0;
}
/* a vertex at clip position c to the window (vertex()'s snap), with 1 / w */
static void window(Vary *o) {
    f32 iw = 1.0f / o->c[3], x = o->c[0] * iw, y = o->c[1] * iw;
    o->x = (f32)(s32)((x * g.vx[1] + g.vx[0]) * 256.0f + 0.5f + 65536.0f * 256.0f) / 256.0f - 65536.0f;
    o->y = (f32)(s32)((y * g.vy[1] + g.vy[0]) * 256.0f + 0.5f + 65536.0f * 256.0f) / 256.0f - 65536.0f;
    o->z = o->c[2] * iw * g.vz[1] + g.vz[0];
    o->iw = iw;
}
static void lerp_vary(const Vary *a, const Vary *b, f32 t, Vary *o) {
    int k;
    for (k = 0; k < 4; k++) {
        o->c[k] = a->c[k] + (b->c[k] - a->c[k]) * t;
        o->col[k] = a->col[k] + (b->col[k] - a->col[k]) * t;
        o->tc[k] = a->tc[k] + (b->tc[k] - a->tc[k]) * t;
    }
    o->fog = a->fog + (b->fog - a->fog) * t;
}
/* a triangle whose w is not 1: clipped to w >= a small epsilon and 0 <= z <= w (GXM's near and far planes), divided, drawn as a
 * fan with perspective-correct attributes */
static void persp(const Vary *v) {
    Vary a[12], b[12], *in = a, *out = b, *t;
    int n = 3, m, i, pl;
    memcpy(a, v, 3 * sizeof *v);
    /* 2026-10-31: and to z <= w and a guard band of 4 x the viewport in x and y (a GPU's own; window()'s fixed point would
     * overflow on a vertex just past w = 0: native P0's floor in front of the camera) */
    static const f32 gb = 4.0f;
    for (pl = 0; pl < 7; pl++) {
        m = 0;
        for (i = 0; i < n; i++) {
            const Vary *p = &in[i], *q = &in[(i + 1) % n];
            f32 dp, dq;
            switch (pl) {
            case 0: dp = p->c[3] - 1e-5f; dq = q->c[3] - 1e-5f; break;
            case 1: dp = p->c[2]; dq = q->c[2]; break;
            case 2: dp = gb * p->c[3] - p->c[0]; dq = gb * q->c[3] - q->c[0]; break;
            case 3: dp = gb * p->c[3] + p->c[0]; dq = gb * q->c[3] + q->c[0]; break;
            case 4: dp = gb * p->c[3] - p->c[1]; dq = gb * q->c[3] - q->c[1]; break;
            case 5: dp = gb * p->c[3] + p->c[1]; dq = gb * q->c[3] + q->c[1]; break;
            default: dp = p->c[3] - p->c[2]; dq = q->c[3] - q->c[2]; break; /* z <= w: the far plane */
            }
            if (dp >= 0) out[m++] = *p;
            if ((dp >= 0) != (dq >= 0) && m < 12) lerp_vary(p, q, dp / (dp - dq), &out[m++]);
        }
        n = m;
        t = in; in = out; out = t;
        if (n < 3) return;
    }
    for (i = 0; i < n; i++) window(&in[i]);
    for (i = 1; i + 1 < n; i++) triangle(&in[0], &in[i], &in[i + 1]);
}

static void do_draw(SceGxmPrimitiveType t, const void *ix, int ix32, unsigned int n) {
    const u16 *idx = (const u16 *)ix;
    const u32 *idx32 = (const u32 *)ix;
    unsigned i;
    u32 msk;
    g.draws++;
    if (!(g.raster || scene_keep) || !g.col || !g.vp || !g.fp) return;
    if (!g.vp->p->kh1 || !g.fp->p->kh1) return; /* the present's own pair: not interpreted */
    if (t != SCE_GXM_PRIMITIVE_TRIANGLES) { g.lost++; return; }
    if (!g.vp->p->code) decode(g.vp->p);
    if (!g.fp->p->code) decode(g.fp->p);
    if (!g.vp->sv_known) {
        int k;
        for (k = 0; k < g.vp->nattr; k++) {
            const struct SceGxmProgramParameter *pp = param(g.vp->p, P_IN, g.vp->a[k].regIndex);
            g.vp->sv[k] = pp ? sv_of(pp->name) : -1;
        }
        g.vp->sv_known = 1;
    }
    msk = g.vp->ix16 ? 0xFFFFu : ~0u;
    { /* 2026-11-11: the draw's first and last vertex probed (a byte each, through a pipe: EFAULT, not a fault, when
       * unmapped), so a draw indexing past its stream is a line and a skipped draw instead of a SIGSEGV in vertex();
       * KH1_HOST_GXM_DIAG=1 prints every rasterised draw's reach (indices, stride, stream / indices vs natvb's memory) */
        extern u8 *kh1_natvb_mem;
        extern u32 kh1_natvb_bytes;
        static int pfd[2] = { -1, -1 };
        u32 mx = 0, mn = ~0u, q, v;
        const u8 *lo, *hi;
        char b;
        int ok1, ok2;
        for (q = 0; q < n; q++) {
            v = ix32 ? idx32[q] & msk : idx[q];
            if (v > mx) mx = v;
            if (v < mn) mn = v;
        }
        if (pfd[0] < 0) pipe(pfd);
        lo = g.stream + (size_t)mn * g.vp->stride;
        hi = g.stream + (size_t)mx * g.vp->stride + g.vp->stride - 1;
        ok1 = write(pfd[1], lo, 1) == 1; if (ok1) read(pfd[0], &b, 1);
        ok2 = write(pfd[1], hi, 1) == 1; if (ok2) read(pfd[0], &b, 1);
        if (!ok1 || !ok2 || getenv("KH1_HOST_GXM_DIAG")) {
            printf("kh1-gxm-diag: frame %u draw %u: %s n %u ix32 %d ix16 %d idx %u..%u stride %u stream %p (natvb +%ld of %u) ix %p "
                   "(natvb +%ld) ok %d %d vp '%.48s'\n", frame, g.draws, ok1 && ok2 ? "ok" : "OUT", n, ix32, g.vp->ix16, mn, mx,
                   g.vp->stride, (const void *)g.stream, kh1_natvb_mem ? (long)(g.stream - kh1_natvb_mem) : -1L, kh1_natvb_bytes,
                   ix, kh1_natvb_mem ? (long)((const u8 *)ix - kh1_natvb_mem) : -1L, ok1, ok2, g.vp->p->text);
            fflush(NULL);
            if (!ok1 || !ok2) { g.lost++; return; }
        }
    }
    g.c_draws++;
    g.c_verts += n;
    draw_costly = (g.fp->blend && g.fp->bi.colorFunc != SCE_GXM_BLEND_FUNC_NONE) || g.fp->fetch || strstr(g.fp->p->text, "discard") != 0 ||
                  (g.fp->blend && g.fp->bi.colorMask != SCE_GXM_COLOR_MASK_ALL);
    draw_reads = (g.fp->blend && g.fp->bi.colorFunc != SCE_GXM_BLEND_FUNC_NONE) || g.fp->fetch ||
                 (g.fp->blend && g.fp->bi.colorMask != SCE_GXM_COLOR_MASK_ALL);
    for (i = 0; i + 2 < n; i += 3) {
        Vary v[3];
        vertex(ix32 ? idx32[i] & msk : idx[i], &v[0]);
        vertex(ix32 ? idx32[i + 1] & msk : idx[i + 1], &v[1]);
        vertex(ix32 ? idx32[i + 2] & msk : idx[i + 2], &v[2]);
        if (dbg_verts && g.raster && i < 6)
            printf("kh1-gxm-mock:   tri (%.2f, %.2f, %.4f) (%.2f, %.2f) (%.2f, %.2f) col %.3f %.3f %.3f %.3f clip %u %u..%u %u\n", v[0].x, v[0].y,
                   v[0].z, v[1].x, v[1].y, v[2].x, v[2].y, v[0].col[0], v[0].col[1], v[0].col[2], v[0].col[3], g.cx0, g.cy0, g.cx1, g.cy1);
        if (v[0].c[3] != 1.0f || v[1].c[3] != 1.0f || v[2].c[3] != 1.0f) persp(v);
        else triangle(&v[0], &v[1], &v[2]);
    }
    if (g.raster && dbg_calls) {
        printf("kh1-gxm-mock:     %u pixels covered, %u discarded, %u failed depth, %u unchanged, call %u, hides %u, alpha %u..%u\n", g.n_in, g.n_disc,
               g.n_zfail, g.n_same, g.call, n_hidden, a_lo, a_hi);
        g.n_in = g.n_disc = g.n_zfail = g.n_same = 0;
        n_hidden = 0;
        a_lo = 255;
        a_hi = 0;
    }
}

/* ---- the check ---- */
static int every;
static const char *ppm;
static u32 checks, bad_frames;
/* #493: a comparison due on a frame that draws nothing (at 30 pictures a second every other one) waits for the next
 * frame that draws; the frames until then are rasterised too.  owed: 1 + the frame it was due at; late: the comparisons
 * made on a later frame */
static u32 owed, late;

static void write_ppm(const char *name, const u32 *pix, u32 w, u32 h, u32 stride) {
    char path[512];
    FILE *f;
    u32 x, y;
    snprintf(path, sizeof path, "%s/%s_%05u.ppm", getenv("KH1_HOST_GXM_PPM"), name, frame); /* (a fork child's own) */
    f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%u %u\n255\n", w, h);
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            u32 v = pix[y * stride + x];
            fputc(v & 0xFF, f); fputc(v >> 8 & 0xFF, f); fputc(v >> 16 & 0xFF, f);
        }
    fclose(f);
}

/* the GPU's target of kind rt against the GS model's buffer at bp (FBW 8, RGB): nonzero when they differ */
static int compare(const char *what, u32 rt, u32 bp, u32 rows) {
    static u32 gs[512 * 512];
    u32 w, h, stride, x, y, diff = 0, most = 0, i, x0 = 512, y0 = 512, x1 = 0, y1 = 0;
    const u32 *gpu = (const u32 *)kh1_vita_gxm_target(rt, &w, &h, &stride);
    if (!gpu) {
        printf("kh1-gxm-mock: frame %u: no %s target drawn (%u draws)\n", frame, what, g.draws);
        return 1;
    }
    if (ppm && w > 512) { /* a wide view's target (KH1_HOST_WIDE) whole; the comparison takes the model's 512 */
        char name[32];
        snprintf(name, sizeof name, "gpu_wide_%s", what);
        write_ppm(name, gpu, w, h > rows ? rows : h, stride);
    }
    if (w > 512) w = 512;
    if (h > rows) h = rows;
    kh1_gsmem_read_rect(KH1_PSMCT32, bp, 8, 0, 0, w, h, gs, w);
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            u32 a = gpu[y * stride + x], b = gs[y * w + x], d = 0;
            for (i = 0; i < 3; i++) {
                s32 e = (s32)(a >> i * 8 & 0xFF) - (s32)(b >> i * 8 & 0xFF);
                if (e < 0) e = -e;
                if ((u32)e > d) d = (u32)e;
            }
            if (d > most) most = d;
            if (d > 2) {
                diff++;
                if (x < x0) x0 = x;
                if (y < y0) y0 = y;
                if (x > x1) x1 = x;
                if (y > y1) y1 = y;
            }
        }
    printf("kh1-gxm-mock: frame %u: %s %u x %u, %u draws, %u triangles, %u pixels drawn; %u pixels differ from the GS model by "
           "more than 2 (at most %u", frame, what, w, h, g.draws, g.tris, g.pixels, diff, most);
    if (diff) printf(", in (%u, %u) .. (%u, %u)", x0, y0, x1, y1);
    printf("); %u lost\n", g.lost);
    if (ppm) {
        char name[32];
        snprintf(name, sizeof name, "gpu_%s", what);
        write_ppm(name, gpu, w, h, stride);
        snprintf(name, sizeof name, "gs_%s", what);
        write_ppm(name, gs, w, h, w);
    }
    return diff != 0;
}

static u32 from; /* KH1_HOST_GXM_FROM=F: rasterise and compare every frame from F */
static u32 gxm_start; /* 2026-11-04: KH1_HOST_GXM_START=F: no picture before F (the GPU's commands still run) */
/* session 142: KH1_HOST_GXM_HASH=1, a hash of the GPU's display and 3D targets at each Nth frame in place of the
 * comparison (which reads the GS model: with the frame on its own thread the model is a frame ahead) */
static int hash_only;
int kh1_gxm_mock_raster; /* 2026-11-14: this frame's draws are rasterised (gxm.c's pendunder check marks only then) */
static void hook(const KH1CmdRec *r) {
    u32 n = frame % (u32)every;
    if (from && frame >= from) n = (u32)every - 1; /* KH1_HOST_GXM_FROM: every frame from there */
    if (frame < gxm_start) n = 0;
    g.raster = n >= (u32)every - 2 || owed;
    if (getenv("KH1_HOST_GXM_NORASTER")) g.raster = 0; /* 2026-11-14: the calls' dump alone (no picture, no hash worth reading) */
    kh1_gxm_mock_raster = g.raster;
    g.draws = g.tris = g.pixels = 0;
    memset(&cf, 0, sizeof cf);
    cscene = 0;
    if (g.raster && getenv("KH1_HOST_GXM_CALLS")) printf("kh1-gxm-mock: raster frame %u\n", frame); /* (tools/host/filltable.py) */
    g.n_in = g.n_disc = g.n_zfail = g.n_same = 0; /* (a keep scene's draws in a frame that prints no line) */
    n_hidden = 0;
    kh1_vita_gxm_frame(r);
    flush(); /* the GPU done (gxm.c's next frame waits for it) */
    if (cost && g.raster && cf.scenes)
        printf("kh1-gxm-cost: frame %u: %u scenes, %u KiB colour loaded and as much stored, %u KiB depth loaded, %u stored; "
               "%u draws, %u vertices, %u triangles; %u fragments, %u blended, %u reading the frame\n", frame, cf.scenes,
               cf.px * 4 / 1024, cf.zl * 4 / 1024, cf.zs * 4 / 1024, cf.draws, cf.verts, cf.tris, cf.frag, cf.blend, cf.fetch);
    if (n == (u32)every - 1 && getenv("KH1_HOST_GXM_CALLS")) { /* the frame's calls and pipelines */
        extern const KH1GxmRec *kh1_vita_gxm_rec(void); /* 2026-11-14: gxm.c's own list (its bgkeep state is the backend's) */
        const KH1GxmRec *grp = kh1_vita_gxm_rec();
#define gr (*grp)
        u32 i;
        for (i = 0; i < gr.n; i++) {
            const KH1GxmCall *q = &gr.call[i];
            const KH1Cmd *k = q->cmd < r->ncmd ? &r->cmd[q->cmd] : 0;
            printf("kh1-gxm-mock:   %s", kh1_gxm_call_str(q));
            if (q->op == KH1_GXM_SET_TEXTURE && k) { /* (2026-11-15: and each axis's rule, for the region windows' count) */
                const KH1Sampler *sm = &k->d->sampler;
                printf(" %s; u wm %u sh %u %u..%u of %u tile %u; v wm %u sh %u %u..%u of %u tile %u; psm %02x", sm->linear ? "linear" : "point",
                       sm->u.wm, sm->u.shader, sm->u.lo, sm->u.hi, sm->u.n, sm->u.tile, sm->v.wm, sm->v.shader, sm->v.lo, sm->v.hi, sm->v.n,
                       sm->v.tile, k->d->tex0_lo >> 20 & 63);
            }
            /* 2026-11-14: a GS path draw's box, alpha range and first colour (its vertices are in the ring) */
            if (q->op == KH1_GXM_DRAW && !q->nmat && k && !k->xv && (u64)q->v0 * 32 + (u64)q->nv * 32 <= r->vring.head) {
                const KH1GpuVert *gv = (const KH1GpuVert *)(const void *)(r->vring.base + r->vring.cur * r->vring.slot + q->v0 * 32);
                f32 x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
                u32 v, a0 = 255, a1 = 0;
                for (v = 0; v < q->nv; v++) {
                    if (gv[v].x < x0) x0 = gv[v].x;
                    if (gv[v].x > x1) x1 = gv[v].x;
                    if (gv[v].y < y0) y0 = gv[v].y;
                    if (gv[v].y > y1) y1 = gv[v].y;
                    if (gv[v].z < z0) z0 = gv[v].z;
                    if (gv[v].z > z1) z1 = gv[v].z;
                    if (gv[v].rgba[3] < a0) a0 = gv[v].rgba[3];
                    if (gv[v].rgba[3] > a1) a1 = gv[v].rgba[3];
                }
                printf("; x %.1f..%.1f y %.1f..%.1f z %g..%g alpha %u..%u rgb %02x%02x%02x", (double)x0, (double)x1, (double)y0, (double)y1,
                       (double)z0, (double)z1, a0, a1, gv[0].rgba[0], gv[0].rgba[1], gv[0].rgba[2]);
            }
            printf("\n");
        }
        for (i = 0; i < gr.npipe; i++) printf("kh1-gxm-mock:   pipe %u: %s\n", i, kh1_pipekey_str(&gr.pipe[i]));
        for (i = 0; i < r->ntgt; i++)
            printf("kh1-gxm-mock:   target %u: rt %u bp %04x bw %u\n", i, r->tgt[i] & 0xFF, (r->tgt[i] >> 8 & 0xFFF) * 32, r->tgt[i] >> 20);
#undef gr
    }
    if (n == (u32)every - 1 && hash_only) { /* session 142: the GPU's pictures alone (the model may run ahead) */
        static const u32 rts[3] = { KH1_RT_DISPLAY, KH1_RT_MAIN, KH1_RT_SLOT }; /* (2026-11-16: the slot too, for shcopy) */
        static const char *nm[3] = { "display", "3d", "slot" };
        u32 k, w, h, stride, y, x, hh;
        for (k = 0; k < 3; k++) {
            const u32 *gpu = (const u32 *)kh1_vita_gxm_target(rts[k], &w, &h, &stride);
            hh = 2166136261u;
            for (y = 0; gpu && y < h; y++)
                for (x = 0; x < w; x++) hh = (hh ^ gpu[y * stride + x]) * 16777619u;
            printf("kh1-gxm-mock: frame %u: %s target %08x (%u x %u), %u draws, %u triangles, %u pixels drawn%s\n", frame,
                   nm[k], gpu ? hh : 0, gpu ? w : 0, gpu ? h : 0, g.draws, g.tris, g.pixels,
                   g.draws ? "" : "; no draws in this frame: an earlier frame's picture"); /* (#493) */
            /* 2026-11-07: with KH1_HOST_GXM_PPM too, the GPU's picture itself (to count the pixels two runs differ by) */
            if (ppm && gpu && k < 2) write_ppm(k ? "gpu3d" : "gpudisplay", gpu, w, h, stride);
        }
    } else if ((n == (u32)every - 1 || owed) && !g.draws) { /* #493 */
        if (!owed) printf("kh1-gxm-mock: frame %u: no draws in this frame, not compared: the next frame that draws is\n", frame);
        if (!owed) owed = frame + 1;
    } else if (n == (u32)every - 1 || owed) {
        if (owed) {
            printf("kh1-gxm-mock: frame %u: compared for frame %u, which had no draws\n", frame, owed - 1);
            late++;
        }
        owed = 0;
        if (!checks && !getenv("KH1_HOST_SHOT")) /* #493 */
            printf("kh1-gxm-mock: KH1_HOST_SHOT is not set: the GS model draws no pixels, so these comparisons say nothing "
                   "about the picture (KH1_HOST_GXM_HASH=1 compares two runs' pictures)\n");
        checks++;
        if (compare("display", KH1_RT_DISPLAY, 0, 448) + compare("3d", KH1_RT_MAIN, 0x1A00, 384)) bad_frames++;
    }
    frame++;
}

static void report(void) {
    extern int kh1_gxm_bgkeep;
    void kh1_vita_gxm_keep(u32 *used, u32 *built, u32 *dropped, u32 *draws, u32 *kpx);
    u32 bu, bb, bd, bn, bk;
    kh1_vita_gxm_keep(&bu, &bb, &bd, &bn, &bk);
    printf("kh1-gxm-mock: %u checks, %u with differences\n", checks, bad_frames);
    if (text_mode == 2) printf("kh1-gxm-mock: %u shader runs decoded and by their text, %u differ\n", text_runs, text_bad); /* #519 */
    if (text_undecoded) printf("kh1-gxm-mock: %u shaders with a line not decoded, run by their text\n", text_undecoded);
    if (late || owed) { /* #493 */
        printf("kh1-gxm-mock: %u of the checks on a later frame than was due (no draws in it)", late);
        if (owed) printf("; the one due at frame %u not made: no frame drew after it", owed - 1);
        printf("\n");
    }
    printf("kh1-gxm-mock: bgkeep=%d: %u frames drew their leading background draws as one copy of the kept target (%u draws and "
           "~%u K pixels of boxes left out), %u kept backgrounds made, %u dropped\n", kh1_gxm_bgkeep, bu, bn, bk, bb, bd);
    {
        extern int kh1_gxm_fragcut;
        extern u32 kh1_gxm_fragcut_draws, kh1_gxm_fragcut_exact;
        printf("kh1-gxm-mock: fragcut=%d: %u draws given the DECAL shader with no TEXA step, %u of them in its exact form\n",
               kh1_gxm_fragcut, kh1_gxm_fragcut_draws, kh1_gxm_fragcut_exact);
    }
}

__attribute__((constructor)) static void start(void) {
    const char *e = getenv("KH1_HOST_GXM");
    if (!e || (every = atoi(e)) < 2) return;
    g.point = getenv("KH1_HOST_GXM_POINT") != 0;
    hash_only = getenv("KH1_HOST_GXM_HASH") != 0;
    from = getenv("KH1_HOST_GXM_FROM") ? (u32)atoi(getenv("KH1_HOST_GXM_FROM")) : 0;
    gxm_start = getenv("KH1_HOST_GXM_START") ? (u32)atoi(getenv("KH1_HOST_GXM_START")) : 0;
    ppm = getenv("KH1_HOST_GXM_PPM");
    df32 = getenv("KH1_HOST_GXM_DF32") != 0; /* 2026-11-12: depth as the Vita keeps it (above) */
    cost = getenv("KH1_HOST_GXM_COST") != 0;
    sparse = getenv("KH1_HOST_GXM_SPARSE") ? (u32)atoi(getenv("KH1_HOST_GXM_SPARSE")) : 0;
    text_mode = getenv("KH1_HOST_GXM_TEXT") ? atoi(getenv("KH1_HOST_GXM_TEXT")) : 0; /* #519 */
    dbg_verts = getenv("KH1_HOST_GXM_VERTS") != 0;
    dbg_calls = getenv("KH1_HOST_GXM_CALLS") != 0;
    if (kh1_vita_gxm_init()) {
        printf("kh1-gxm-mock: gxm.c did not start\n");
        exit(1);
    }
    kh1_pipes_frame_hook = hook;
    atexit(report);
}
