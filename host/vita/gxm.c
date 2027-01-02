/* The Vita's GPU renderer (docs/vita-build.md "GPU"): each frame's GS draws, as the port's command recorder
 * gives them (include/platform/cmdbuf.h, fed by host/null/pipes.c from the GIF's kicks) and as
 * include/platform/gxmrec.h turns them into GXM calls, run on the SGX543 with sceGxm.  This replaces the
 * software GS model's pixels (host/null/gsmem.c's flat sprites, the present's read back) when it can start:
 *
 *   - the shaders are shadergen.h's Cg (vertex.h's 7 vertex variants, one fragment shader per KH1ShaderKey),
 *     compiled on the device by the system's SceShaccCg through vitaShaRK (ur0:data/libshacccg.suprx, which the
 *     user dumps from their own Vita; vitasdk has no offline compiler) and kept in ux0:data/kh1/shaders/
 *     (<FNV-1a 64 of the text>.gxp), so a later run, or a device without the module, reads them back.  When the
 *     vertex shaders and the present's pair cannot be had, kh1_vita_gxm_init fails and the software picture
 *     stays (host/vita/display.c);
 *   - each render target the recorder tracks (cmdbuf.h's tgt index) is an RGBA8 linear colour surface in CDRAM,
 *     its alpha on the GS's 0x80 scale (blend.h), sampled in place as a texture; the depth buffers (main,
 *     shadow, and one for passes with none, for DATE's stencil) are S8D24;
 *   - the texture cache's entries (texcache.h) are converted by texfmt.h into their own GPU textures, the
 *     palette cache's slots (palcache.h) into 256-entry palettes; the frame's vertex ring is copied into a
 *     GPU buffer and drawn with a static 0, 1, 2 ... index buffer (vertex.h);
 *   - transfers that touch a target (an upload into it, a copy, the CLUT pass's palette) wait for the GPU
 *     (sceGxmFinish) and use the CPU on the target's memory.  So does the start of each frame, before the
 *     rings and caches are written again: one frame in flight, simple before fast.
 *
 * The display target (KH1_RT_DISPLAY) is shown by display.c through kh1_vita_gxm_present: one opaque quad of
 * it, bilinear, inside vita2d's scene, so vita2d's status strip draws over it as before.
 *
 * Not checked on hardware when written (session 136): the colour surfaces' load (GXM is taken to load them, so
 * DONT_CARE passes cost a load), the region clip's granularity (the GS scissor), fetch shaders (`__nativecolor`),
 * points.  (A target sampled as CT32 read its 0x80-scale alpha back doubled until 2026-12-29: gxmrec.h tgtalpha.)  Not part of the PS2 build. */
#include <psp2/gxm.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/processmgr.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <vita2d.h>
#include <vitashark.h>
#include "common.h"
#include "gsmem.h"
#include "platform/blend.h"
#include "platform/cmdbuf.h"
#include "platform/depth.h"
#include "platform/gxmrec.h"
#include "platform/natdraw.h"
#include "platform/palcache.h"
#include "platform/primasm.h"
#include "platform/shadergen.h"
#include "platform/target.h"
#include "platform/texcache.h"
#include "platform/texfmt.h"
#include "platform/vertex.h"
#include "vita.h"

/* vertex.h's SDK values, recalled without the SDK (session 130): checked here against psp2/gxm.h */
_Static_assert(KH1_GXM_ATTR_U8N == SCE_GXM_ATTRIBUTE_FORMAT_U8N, "U8N");
_Static_assert(KH1_GXM_ATTR_F32 == SCE_GXM_ATTRIBUTE_FORMAT_F32, "F32");
_Static_assert(KH1_GXM_INDEX_16BIT == SCE_GXM_INDEX_SOURCE_INDEX_16BIT, "INDEX_16BIT");
_Static_assert(sizeof(KH1GxmVtxAttr) == sizeof(SceGxmVertexAttribute), "SceGxmVertexAttribute");
_Static_assert(sizeof(KH1GxmVtxStream) == sizeof(SceGxmVertexStream), "SceGxmVertexStream");

/* host/null/pipes.c: the texels / palette a frame's upload reads (session 142: from the frame's copy when the
 * frame runs on its own thread, kh1_pipes_snap) */
const u32 *kh1_pipes_frame_texels(s32 slot);
const u32 *kh1_pipes_frame_pal(s32 slot);
extern int kh1_pipes_snap;
/* session 142: GS memory as the frame left it: the live model's, or with kh1_pipes_snap its copy (gsmem.h) */
static void gs_read_block(u32 b, u32 *out) {
    if (kh1_pipes_snap) kh1_gsmem_snap_read_block(b, out);
    else kh1_gsmem_read_block(b, out);
}
static int gs_read_rect(u32 psm, u32 bp, u32 bw, u32 x0, u32 y0, u32 w, u32 h, u32 *out, u32 stride) {
    return kh1_pipes_snap ? kh1_gsmem_snap_read_rect(psm, bp, bw, x0, y0, w, h, out, stride)
                          : kh1_gsmem_read_rect(psm, bp, bw, x0, y0, w, h, out, stride);
}
/* a loose texture's key check.  Session 146: from the copy, the take that last changed its pages' bytes, not
 * their stamp: the title's full-screen CT24 layer lies in the depth buffer's pages, which the frame's Z target
 * marks drawn (a new stamp) every frame though the copy's bytes stay, so it was read back and converted each
 * frame (the Vita's GPU thread ~1.7 s of every 2 s in the draws, the title at ~13 fps) */
/* 2026-11-11 (stage 7, gsworker=0): with the GS queue's ops on this thread the frame reads the live model, keyed by its
 * pages' content version (kh1_gsmem_tex_ver: moves only when a store reaches them), as the copy's take version is */
extern int kh1_gsq_gq;
static u32 gs_tex_stamp(u32 lo, u32 hi) {
    return kh1_pipes_snap ? kh1_gsmem_snap_tex_ver(lo, hi) : kh1_gsq_gq ? kh1_gsmem_tex_ver(lo, hi) : kh1_gsmem_tex_stamp(lo, hi);
}
/* #203 (as vitagl.c's #195, docs/gs-frame-op.md "Back to the copies"): which count gs_tex_stamp's number is from (1 the
 * copy's takes, 2 the live pages' content versions, 3 their write stamps).  The three are unrelated counts, so a loose
 * texture stamped from one is never taken as current by a number from another: pipes.c gives the copies up
 * (kh1_pipes_snap 0) when one cannot be had and takes them up again later */
static u32 gs_tex_src(void) {
    return kh1_pipes_snap ? 1 : kh1_gsq_gq ? 2 : 3;
}
void kh1_vita_log(const char *fmt, ...);     /* main.c */
extern int kh1_cmd_natvbcheck; /* cmdbuf.c, 2026-11-03 */
extern u32 kh1_cmd_natvb_gxmbad;

#define SHADER_DIR "ux0:data/kh1/shaders"
#define MAX_INDEX 63999u                     /* SCE_GXM_INDEX_SOURCE_INDEX_16BIT: below 64000 */

/* ---- GPU memory: blocks mapped for the GPU, and a first-fit heap over one of them ---- */
static void *gpu_block(SceKernelMemBlockType type, u32 size, u32 align) {
    SceUID uid;
    void *base = 0;
    size = (size + align - 1) & ~(align - 1);
    uid = sceKernelAllocMemBlock("kh1_gxm", type, size, 0);
    if (uid < 0) return 0;
    if (sceKernelGetMemBlockBase(uid, &base) < 0 || sceGxmMapMemory(base, size, SCE_GXM_MEMORY_ATTRIB_RW) < 0) {
        sceKernelFreeMemBlock(uid);
        return 0;
    }
    return base;
}

#define HEAP_SPANS 1024
typedef struct {
    u8 *base;
    u32 size;
    u32 nfree;
    struct { u32 off, len; } free[HEAP_SPANS]; /* sorted by offset, coalesced */
} Heap;

static int heap_init(Heap *h, SceKernelMemBlockType type, u32 size) {
    h->base = (u8 *)gpu_block(type, size, type == SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW ? 256 * 1024 : 4096);
    if (!h->base) return -1;
    h->size = size;
    h->nfree = 1;
    h->free[0].off = 0;
    h->free[0].len = size;
    return 0;
}

static void *heap_alloc(Heap *h, u32 len) {
    u32 i;
    len = (len + 255) & ~255u; /* textures, surfaces and palettes all take 256-byte alignment */
    for (i = 0; i < h->nfree; i++)
        if (h->free[i].len >= len) {
            u32 off = h->free[i].off;
            h->free[i].off += len;
            h->free[i].len -= len;
            if (!h->free[i].len) {
                memmove(&h->free[i], &h->free[i + 1], (h->nfree - i - 1) * sizeof h->free[0]);
                h->nfree--;
            }
            return h->base + off;
        }
    return 0;
}

static u32 heap_largest(const Heap *h) {
    u32 i, n = 0;
    for (i = 0; i < h->nfree; i++)
        if (h->free[i].len > n) n = h->free[i].len;
    return n;
}

static u32 heap_free_bytes(const Heap *h) {
    u32 i, n = 0;
    for (i = 0; i < h->nfree; i++) n += h->free[i].len;
    return n;
}

static void heap_free(Heap *h, void *p, u32 len) {
    u32 off, i;
    if (!p) return;
    len = (len + 255) & ~255u;
    off = (u32)((u8 *)p - h->base);
    for (i = 0; i < h->nfree && h->free[i].off < off; i++) ;
    if (i > 0 && h->free[i - 1].off + h->free[i - 1].len == off) { /* joins the span before */
        h->free[i - 1].len += len;
        if (i < h->nfree && off + len == h->free[i].off) {
            h->free[i - 1].len += h->free[i].len;
            memmove(&h->free[i], &h->free[i + 1], (h->nfree - i - 1) * sizeof h->free[0]);
            h->nfree--;
        }
        return;
    }
    if (i < h->nfree && off + len == h->free[i].off) { /* joins the span after */
        h->free[i].off = off;
        h->free[i].len += len;
        return;
    }
    if (h->nfree == HEAP_SPANS) return; /* lost: too fragmented to track */
    memmove(&h->free[i + 1], &h->free[i], (h->nfree - i) * sizeof h->free[0]);
    h->free[i].off = off;
    h->free[i].len = len;
    h->nfree++;
}

static Heap vram;  /* CDRAM: targets, depth buffers */
static Heap tram;  /* LPDDR uncached: textures, palettes, vertices, indices */

/* ---- shaders: shadergen's Cg, compiled by SceShaccCg or read back from the cache ---- */
static int shark_ok;
extern int kh1_vita_shacc_restart;
static char tex_why[160], pipe_why[200]; /* the last texture binding's / pipeline's failure (the skip log's) */
static u32 compiled, cached, failed; /* shaders compiled on the device, read from the cache, refused */
extern int kh1_vita_shaderlog; /* main.c (tests/host/gxm_mock.c on the host): config.txt's shaderlog= */

static u64 fnv64(const char *s, u32 n) {
    u64 h = 14695981039346656037ull;
    u32 i;
    for (i = 0; i < n; i++) h = (h ^ (u8)s[i]) * 1099511628211ull;
    return h;
}

/* the program for the text: from the cache, else compiled and kept there; malloc'd, 0 when neither */
static SceGxmProgram *program_of(const char *text, u32 len, int frag) {
    char path[96];
    SceUInt64 started = sceKernelGetProcessTimeWide();
    SceUID fd;
    SceGxmProgram *p = 0;
    u32 size = 0;
    u64 h = fnv64(text, len) ^ (frag ? 0x9E3779B97F4A7C15ull : 0);
    snprintf(path, sizeof path, "%s/%08x%08x.gxp", SHADER_DIR, (u32)(h >> 32), (u32)h);
    fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd >= 0) {
        SceOff n = sceIoLseek(fd, 0, SCE_SEEK_END);
        sceIoLseek(fd, 0, SCE_SEEK_SET);
        if (n > 0 && n < (1 << 20) && (p = (SceGxmProgram *)malloc((size_t)n)) != 0 &&
            (sceIoRead(fd, p, (SceSize)n) != n || sceGxmProgramCheck(p) < 0)) {
            free(p);
            p = 0;
        }
        sceIoClose(fd);
        if (p) {
            cached++;
            if (kh1_vita_shaderlog)
                kh1_vita_log("kh1-shader: cache %s %08x%08x in %llu us\n", frag ? "fragment" : "vertex",
                             (u32)(h >> 32), (u32)h, (unsigned long long)(sceKernelGetProcessTimeWide() - started));
            return p;
        }
    }
    if (!shark_ok) { failed++; return 0; }
    if (kh1_vita_shaderlog)
        kh1_vita_log("kh1-shader: compile begin %s %08x%08x\n", frag ? "fragment" : "vertex", (u32)(h >> 32), (u32)h);
    {
        SceGxmProgram *c;
        static const int opts[4] = { SHARK_OPT_DEFAULT, SHARK_OPT_DEFAULT, SHARK_OPT_SAFE, SHARK_OPT_SLOW };
        int o;
        /* session 137v: after some hundred compiles SceShaccCg answered shaders it compiles at start (shadertest=1)
         * with "fatal internal error" (a heap the English disc's stale frees had corrupted, PR #153, is the
         * suspect).  Lower optimisation levels are tried; config.txt's shacc_restart=1 first restarts the
         * compiler (in Vita3K the restarted module reads NULL and the game hangs) */
        for (o = 0, c = 0; o < 4 && !(c && size); o++) {
            if (o == 1 && !kh1_vita_shacc_restart) continue;
            if (o) {
                shark_clear_output();
                if (o == 1) {
                    kh1_vita_log("kh1-gxm: a %s shader failed: restarting the compiler\n", frag ? "fragment" : "vertex");
                    shark_end();
                    shark_ok = shark_ok == 2 ? (shark_init(0) >= 0 ? 2 : 0) : shark_init_simple(0) >= 0;
                    if (!shark_ok) break;
                } else {
                    kh1_vita_log("kh1-gxm: trying optimisation level %d\n", 3 - o);
                }
            }
            size = len; /* in: the source's length (vitaShaRK passes it on as the source's size); out: the program's */
            c = shark_compile_shader_extended(text, &size, frag ? SHARK_FRAGMENT_SHADER : SHARK_VERTEX_SHADER,
                                              opts[o], SHARK_DISABLE, SHARK_DISABLE, SHARK_DISABLE);
        }
        if (!c || !size) {
            const SceShaccCgCompileOutput *o = shark_ok ? shark_get_internal_compile_output() : 0;
            int i;
            kh1_vita_log("kh1-gxm: a %s shader did not compile:\n%s", frag ? "fragment" : "vertex", text);
            for (i = 0; o && i < o->diagnosticCount; i++)
                kh1_vita_log("kh1-gxm:   line %d: %s\n", o->diagnostics[i].location ? o->diagnostics[i].location->lineNumber : 0,
                             o->diagnostics[i].message);
            if (shark_ok) shark_clear_output();
            failed++;
            return 0;
        }
        p = (SceGxmProgram *)malloc(size);
        if (p) memcpy(p, c, size);
        shark_clear_output();
    }
    if (!p) return 0;
    compiled++;
    fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    if (fd >= 0) {
        int written = sceIoWrite(fd, p, size);
        if (written != (int)size)
            kh1_vita_log("kh1-shader: cache write incomplete %s (%d / %u)\n", path, written, size);
        sceIoClose(fd);
    } else if (kh1_vita_shaderlog)
        kh1_vita_log("kh1-shader: cannot save cache %s (%08x)\n", path, fd);
    if (kh1_vita_shaderlog)
        kh1_vita_log("kh1-shader: compile end %s %08x%08x, %u bytes in %llu us; totals %u compiled %u cached %u failed\n",
                     frag ? "fragment" : "vertex", (u32)(h >> 32), (u32)h, size,
                     (unsigned long long)(sceKernelGetProcessTimeWide() - started), compiled, cached, failed);
    return p;
}

static SceGxmShaderPatcher *patcher;
static SceGxmContext *ctx;
static char text[KH1_SHADER_TEXT];

typedef struct {
    SceGxmProgram *prog;
    SceGxmShaderPatcherId id;
    SceGxmVertexProgram *vp;
    /* 2026-11-03: a native variant's program with 32-bit index fetching, for natvbjoin's joined cached draws, whose
     * indices run over all of natvb's memory: vp fetches 16 bits (SCE_GXM_INDEX_SOURCE_INDEX_16BIT, "below 64000"), so
     * an index past 65535 read another entry's vertex and matrix slot (Sora's triangles across the screen) */
    SceGxmVertexProgram *vp32;
    const SceGxmProgramParameter *u_xf;
    const SceGxmProgramParameter *u_m; /* a native variant's matrices (natdraw.h) */
} VertProg;
static VertProg vert[KH1_VERT_VARIANTS];
/* the native renderer (docs/native-renderer.md): 1 once its vertex variants compiled (host/vita/main.c turns
 * renderer=native off without them) */
int kh1_vita_gxm_native_ok;
int kh1_vita_gxm_skin_ok; /* 2026-11-01: and its skinned variants (KH1_VERT_SKIN) */
int kh1_vita_gxm_lit_ok; /* 0.0.42: and its lit variants (KH1_VERT_LIT) */
int kh1_vita_gxm_map_ok; /* 0.0.45: and its map variants (KH1_VERT_MAP; #428: loaded here too) */
int kh1_vita_gxm_sk5_ok; /* 2026-11-12: and its five-bone skinned variants (KH1_VERT_SKIN5) */
/* 2026-11-02 (natdraw.h natvb): the MiB of GPU memory natvb's entries get (config.txt natvbmb=), and its draws so far */
u32 kh1_vita_natvb_mb = 24, kh1_vita_natvb_draws; /* (2026-11-19: 24, was 16: natobj's 5 MiB reserve fits under its quarter) */

static s32 reg_of(void *prog, const char *name) {
    const SceGxmProgramParameter *p = sceGxmProgramFindParameterByName((const SceGxmProgram *)prog, name);
    return p ? (s32)sceGxmProgramParameterGetResourceIndex(p) : -1;
}

static int vert_load(u32 i) {
    VertProg *v = &vert[i];
    KH1GxmVtxAttr a[KH1_VTX_ATTRS];
    KH1GxmVtxStream s;
    u32 n, len = kh1_shader_vert_cg(i, text, sizeof text);
    if (!len || !(v->prog = program_of(text, len, 0))) return -1;
    if (sceGxmShaderPatcherRegisterProgram(patcher, v->prog, &v->id) < 0) return -1;
    n = kh1_vertex_gxm_attrs(i, reg_of, v->prog, a, &s);
    if (!n || sceGxmShaderPatcherCreateVertexProgram(patcher, v->id, (const SceGxmVertexAttribute *)a, n,
                                                     (const SceGxmVertexStream *)&s, 1, &v->vp) < 0)
        return -1;
    if (i >= KH1_VERT_NAT) { /* (2026-11-07: the skinned ones too: natvb13=2's joined GPU-skinned entries) */
        s.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_32BIT;
        if (sceGxmShaderPatcherCreateVertexProgram(patcher, v->id, (const SceGxmVertexAttribute *)a, n,
                                                   (const SceGxmVertexStream *)&s, 1, &v->vp32) < 0)
            v->vp32 = 0; /* no joined draws then (draw_join) */
    }
    v->u_xf = sceGxmProgramFindParameterByName(v->prog, "u_xf");
    v->u_m = sceGxmProgramFindParameterByName(v->prog, "u_m");
    return i >= KH1_VERT_NAT && !v->u_m ? -1 : 0;
}

/* a fragment shader variant: compiled once per KH1ShaderKey */
#define FRAGS 256
typedef struct {
    KH1ShaderKey k;
    int state;    /* 0 not tried, 1 ready, -1 not generated or not compiled */
    SceGxmProgram *prog;
    SceGxmShaderPatcherId id;
    const SceGxmProgramParameter *u[5]; /* u_a, u_b, u_r, u_c, u_xf */
    s32 tex;      /* the sampler's texture unit, -1 none */
} FragShader;
static FragShader frag[FRAGS];
static u32 nfrag;

static FragShader *frag_of(const KH1ShaderKey *k) {
    static const char *names[5] = { "u_a", "u_b", "u_r", "u_c", "u_xf" };
    FragShader *f;
    u32 i, len;
    for (i = 0; i < nfrag; i++)
        if (!memcmp(&frag[i].k, k, sizeof *k)) return frag[i].state > 0 ? &frag[i] : 0;
    if (nfrag == FRAGS) return 0;
    f = &frag[nfrag++];
    if (!(nfrag & 31)) kh1_vita_log("kh1-gxm: %u fragment shader variants of %u\n", nfrag, FRAGS);
    memset(f, 0, sizeof *f);
    f->k = *k;
    f->state = -1;
    len = kh1_shader_frag_cg(k, text, sizeof text);
    if (len && !(f->prog = program_of(text, len, 1)) && (k->su == KH1_SHADER_TAPS || k->sv == KH1_SHADER_TAPS)) {
        /* session 137v: a REGION_REPEAT shader SceShaccCg refuses (shadertest=1) is drawn with the plain
         * wrap instead, the region's texels then read from the whole texture: close, against nothing */
        KH1ShaderKey w = *k;
        if (w.su == KH1_SHADER_TAPS) w.su = KH1_SHADER_NONE;
        if (w.sv == KH1_SHADER_TAPS) w.sv = KH1_SHADER_NONE;
        len = kh1_shader_frag_cg(&w, text, sizeof text);
        if (len) {
            kh1_vita_log("kh1-gxm: drawing that shader's draws without the region repeat\n");
            f->prog = program_of(text, len, 1);
        }
    }
    if (!len || !f->prog) return 0;
    if (sceGxmShaderPatcherRegisterProgram(patcher, f->prog, &f->id) < 0) return 0;
    for (i = 0; i < 5; i++) f->u[i] = sceGxmProgramFindParameterByName(f->prog, names[i]);
    f->tex = reg_of(f->prog, "tex");
    f->state = 1;
    return f;
}

/* a fragment program: the shader, the pipeline's blend and write mask (GXM bakes them in), the vertex program */
#define PROGS 512
typedef struct {
    KH1ShaderKey k;
    u8 blend, eq, fs, fd, mask, vert;
    SceGxmFragmentProgram *fp;
} FragProg;
static FragProg prog[PROGS];
static u32 nprog;

static u8 factor(u8 f) {
    static const u8 m[] = { SCE_GXM_BLEND_FACTOR_ZERO, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_SRC_ALPHA,
                            SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, SCE_GXM_BLEND_FACTOR_DST_ALPHA,
                            SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA };
    return f < 6 ? m[f] : SCE_GXM_BLEND_FACTOR_ONE;
}

/* a frame read's stand-in when its shader cannot be had (session 136): Vita3K takes no __nativecolor (that
 * needs SceShaccCgExt's patches, shark_init).  FBMSK's bits are written whole and the blend is the fixed
 * function's when blend.h has one without the mask (FIX taken as 0x80); 0: none (the draw is skipped) */
static int unfetch(const KH1PipeKey *p, KH1PipeKey *o) {
    KH1BlendState b;
    *o = *p;
    if (p->shader.datm) return 0; /* (DATE in the draw's shader: no stand-in without the frame's alpha) */
    o->shader.fetch = o->shader.fabcd = o->shader.fpsm = 0;
    memset(o->shader.fbm, 0, sizeof o->shader.fbm);
    if (p->shader.fetch == 2) return 1;
    kh1_blend_state(p->shader.fabcd, 0x80, 1, p->shader.fpsm == 1 ? 0x01 : 0x00, 0, &b);
    if (b.kind == KH1_BLEND_FETCH) return 0;
    o->shader.pre_a = (u8)(b.pre_a + 2);
    o->shader.pre_d = (u8)(b.pre_d + 2);
    o->shader.pre_floor = b.pre_floor;
    o->shader.csel = b.pre_a ? b.csel : 0;
    o->blend = b.enable;
    o->eq = b.eq;
    o->fs = b.fs;
    o->fd = b.fd;
    return 1;
}

static SceGxmFragmentProgram *prog_of(const KH1PipeKey *p, u32 vi, FragShader **fs) {
    FragProg *e;
    SceGxmBlendInfo bi;
    KH1PipeKey alt;
    u32 i;
    *fs = frag_of(&p->shader);
    if (!*fs && p->shader.fetch && unfetch(p, &alt)) {
        p = &alt;
        *fs = frag_of(&p->shader);
    }
    if (!*fs || !vert[vi].vp) {
        snprintf(pipe_why, sizeof pipe_why, "%s: %s", kh1_pipekey_str(p), !*fs ? "its fragment shader" : "its vertex variant");
        return 0;
    }
    for (i = 0; i < nprog; i++) {
        e = &prog[i];
        if (e->blend == p->blend && e->eq == p->eq && e->fs == p->fs && e->fd == p->fd && e->mask == p->mask &&
            e->vert == vi && !memcmp(&e->k, &p->shader, sizeof e->k))
            return e->fp;
    }
    if (nprog == PROGS) {
        snprintf(pipe_why, sizeof pipe_why, "%s: the program table is full", kh1_pipekey_str(p));
        return 0;
    }
    e = &prog[nprog];
    memset(e, 0, sizeof *e);
    e->k = p->shader;
    e->blend = p->blend; e->eq = p->eq; e->fs = p->fs; e->fd = p->fd; e->mask = p->mask; e->vert = (u8)vi;
    /* blend.h: the colour blends src x ONE (the shader pre-scaled it) against dst x Fd; alpha is the source's */
    memset(&bi, 0, sizeof bi);
    bi.colorMask = (p->mask & 1 ? SCE_GXM_COLOR_MASK_R : 0) | (p->mask & 2 ? SCE_GXM_COLOR_MASK_G : 0) |
                   (p->mask & 4 ? SCE_GXM_COLOR_MASK_B : 0) | (p->mask & 8 ? SCE_GXM_COLOR_MASK_A : 0);
    bi.colorFunc = p->blend ? (p->eq == KH1_BEQ_SUBTRACT ? SCE_GXM_BLEND_FUNC_SUBTRACT
                              : p->eq == KH1_BEQ_REVERSE_SUBTRACT ? SCE_GXM_BLEND_FUNC_REVERSE_SUBTRACT
                              : SCE_GXM_BLEND_FUNC_ADD) : SCE_GXM_BLEND_FUNC_NONE;
    bi.alphaFunc = p->blend ? SCE_GXM_BLEND_FUNC_ADD : SCE_GXM_BLEND_FUNC_NONE;
    bi.colorSrc = p->blend ? factor(p->fs) : SCE_GXM_BLEND_FACTOR_ONE;
    bi.colorDst = p->blend ? factor(p->fd) : SCE_GXM_BLEND_FACTOR_ZERO;
    bi.alphaSrc = SCE_GXM_BLEND_FACTOR_ONE;
    bi.alphaDst = SCE_GXM_BLEND_FACTOR_ZERO;
    {
        int err = sceGxmShaderPatcherCreateFragmentProgram(patcher, (*fs)->id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                           SCE_GXM_MULTISAMPLE_NONE, p->blend || p->mask != 15 ? &bi : 0,
                                                           vert[vi].prog, &e->fp);
        if (err < 0) {
            snprintf(pipe_why, sizeof pipe_why, "%s: sceGxmShaderPatcherCreateFragmentProgram 0x%08x", kh1_pipekey_str(p),
                     (u32)err);
            return 0;
        }
    }
    nprog++;
    if (!(nprog & 63)) kh1_vita_log("kh1-gxm: %u fragment programs of %u\n", nprog, PROGS);
    return e->fp;
}

/* ---- the present's own pair: the display target as an opaque bilinear quad ---- */
static const char present_v[] =
    "void main(float2 pos : POSITION, float2 tc : TEXCOORD0, out float4 opos : POSITION, out float2 otc : TEXCOORD0)\n"
    "{\n    opos = float4(pos, 0.5, 1.0);\n    otc = tc;\n}\n";
static const char present_f[] =
    "void main(float2 tc : TEXCOORD0, uniform sampler2D tex, out float4 ocolor : COLOR)\n"
    "{\n    ocolor = float4(tex2D(tex, tc).rgb, 1.0);\n}\n";
static SceGxmVertexProgram *pv;
static SceGxmFragmentProgram *pf;

static int present_load(void) {
    SceGxmProgram *v = program_of(present_v, sizeof present_v - 1, 0), *f = program_of(present_f, sizeof present_f - 1, 1);
    SceGxmShaderPatcherId vid, fid;
    SceGxmVertexAttribute a[2];
    SceGxmVertexStream s;
    if (!v || !f || reg_of(v, "pos") < 0 || reg_of(v, "tc") < 0) return -1;
    if (sceGxmShaderPatcherRegisterProgram(patcher, v, &vid) < 0 || sceGxmShaderPatcherRegisterProgram(patcher, f, &fid) < 0)
        return -1;
    a[0].streamIndex = 0; a[0].offset = 0; a[0].format = SCE_GXM_ATTRIBUTE_FORMAT_F32; a[0].componentCount = 2;
    a[0].regIndex = (u16)reg_of(v, "pos");
    a[1].streamIndex = 0; a[1].offset = 8; a[1].format = SCE_GXM_ATTRIBUTE_FORMAT_F32; a[1].componentCount = 2;
    a[1].regIndex = (u16)reg_of(v, "tc");
    s.stride = 16;
    s.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
    if (sceGxmShaderPatcherCreateVertexProgram(patcher, vid, a, 2, &s, 1, &pv) < 0) return -1;
    if (sceGxmShaderPatcherCreateFragmentProgram(patcher, fid, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE,
                                                 0, v, &pf) < 0)
        return -1;
    return 0;
}

/* ---- 2026-11-01: the pending uploads' copy (pend_gpu): a point-sampled texel copied as it is, alpha too.  Written
 * in shadergen's statement forms so the host's stand-in (tests/host/gxm_mock.c) runs it like the generated ones ---- */
static const char put_v[] =
    "// kh1-decomp vertex shader: the pending uploads' copy (gxm.c pend_gpu)\n"
    "void main(float4 pos : POSITION, float4 tc : TEXCOORD0, out float4 opos : POSITION, out float4 otc : TEXCOORD0)\n"
    "{\n    opos = pos;\n    otc = tc;\n}\n";
static const char put_f[] =
    "// kh1-decomp fragment shader: the pending uploads' copy (gxm.c pend_gpu)\n"
    "void main(float4 tc : TEXCOORD0, uniform sampler2D tex, out float4 ocolor : COLOR)\n"
    "{\n    ocolor = tex2D(tex, tc.xy);\n}\n";
static SceGxmVertexProgram *put_vp;
static SceGxmFragmentProgram *put_fp;

static int put_load(void) {
    SceGxmProgram *v = program_of(put_v, sizeof put_v - 1, 0), *f = program_of(put_f, sizeof put_f - 1, 1);
    SceGxmShaderPatcherId vid, fid;
    SceGxmVertexAttribute a[2];
    SceGxmVertexStream s;
    if (!v || !f || reg_of(v, "pos") < 0 || reg_of(v, "tc") < 0) return -1;
    if (sceGxmShaderPatcherRegisterProgram(patcher, v, &vid) < 0 || sceGxmShaderPatcherRegisterProgram(patcher, f, &fid) < 0)
        return -1;
    a[0].streamIndex = 0; a[0].offset = 0; a[0].format = SCE_GXM_ATTRIBUTE_FORMAT_F32; a[0].componentCount = 4;
    a[0].regIndex = (u16)reg_of(v, "pos");
    a[1].streamIndex = 0; a[1].offset = 16; a[1].format = SCE_GXM_ATTRIBUTE_FORMAT_F32; a[1].componentCount = 4;
    a[1].regIndex = (u16)reg_of(v, "tc");
    s.stride = 32;
    s.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
    if (sceGxmShaderPatcherCreateVertexProgram(patcher, vid, a, 2, &s, 1, &put_vp) < 0) return -1;
    if (sceGxmShaderPatcherCreateFragmentProgram(patcher, fid, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE,
                                                 0, v, &put_fp) < 0)
        return -1;
    return 0;
}

/* session 150 (the watchdog's): blocks of uploads into targets kept for a target's pixels, and left as outside them;
 * flushes of them that needed no wait for the GPU */
volatile u32 kh1_vita_pend_in, kh1_vita_pend_out, kh1_vita_pend_nowait;
/* 2026-11-02 (the fight's ~400 ms of the GPU frame outside its parts): the CPU's writes of them, microseconds in
 * pend_write (waits left out) and of it the frame start's flush, the blocks written by the kind of target (target.h
 * KH1_RT_*) and how many of them had all 64 words */
volatile u32 kh1_vita_pend_us, kh1_vita_pend_us_start, kh1_vita_pend_rt[8], kh1_vita_pend_full;

/* ---- render targets and depth buffers ---- */
typedef struct {
    u32 w, h;      /* the pass's size */
    u32 stride;    /* pixels a row */
    u32 bytes;
    u8 *mem;
    u8 rt;         /* KH1_RT_* */
    u8 drawn;      /* a scene drew it (since the run started) */
    Heap *heap;    /* CDRAM, or LPDDR when CDRAM had no room (session 136) */
    SceGxmColorSurface surf;
    SceGxmRenderTarget *gxrt;
    /* session 137v: uploads into it not yet written: GS memory is read as the frame left it, so each upload of a
     * frame writes the same bytes, and they are written once, before the target's next use (pend_flush).
     * Session 141: kept as the GS words they wrote (pend_block), placed by the target's own FBP / FBW */
    u8 pend;
    u32 fbp, fbw;
    /* session 150: the last scene (scene_no) that drew it or sampled it; once finish_seen has passed it the GPU is
     * done with its pixels, and pend_flush writes them with no wait */
    u32 used;
} Target;
static Target tgt[KH1_CMD_TARGETS];
static u32 scene_no, finish_seen; /* scenes begun, and the count when sceGxmFinish last returned */

/* GXM's render target objects, one a size; when the table is full the one used longest ago (never one of
 * this frame: sceGxmFinish at the frame's start covers the older) is destroyed for the new size */
#define RTOBJS 32
typedef struct {
    u32 w, h, used; /* used: the frame it last began a scene */
    SceGxmRenderTarget *rt;
} RtObj;
static RtObj rtobj[RTOBJS];
static u32 nrtobj, gxm_frame_no;
static char rt_why[96]; /* the last failure (the skip log's) */

static SceGxmRenderTarget *rt_of(u32 w, u32 h) {
    SceGxmRenderTargetParams p;
    RtObj *e;
    u32 i;
    int err;
    for (i = 0; i < nrtobj; i++)
        if (rtobj[i].w == w && rtobj[i].h == h) {
            rtobj[i].used = gxm_frame_no;
            return rtobj[i].rt;
        }
    if (nrtobj < RTOBJS) e = &rtobj[nrtobj];
    else {
        e = 0;
        for (i = 0; i < RTOBJS; i++)
            if (rtobj[i].used != gxm_frame_no && (!e || rtobj[i].used < e->used)) e = &rtobj[i];
        if (!e) {
            snprintf(rt_why, sizeof rt_why, "%u render target sizes in one frame", RTOBJS);
            return 0;
        }
        sceGxmDestroyRenderTarget(e->rt);
        e->rt = 0;
        e->w = e->h = 0;
    }
    memset(&p, 0, sizeof p);
    p.width = (u16)w;
    p.height = (u16)h;
    p.scenesPerFrame = 8;
    p.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
    p.driverMemBlock = -1;
    err = sceGxmCreateRenderTarget(&p, &e->rt);
    if (err < 0) {
        snprintf(rt_why, sizeof rt_why, "sceGxmCreateRenderTarget %u x %u: 0x%08x", w, h, (u32)err);
        e->rt = 0;
        return 0;
    }
    e->w = w;
    e->h = h;
    e->used = gxm_frame_no;
    if (e == &rtobj[nrtobj]) nrtobj++;
    return e->rt;
}

/* a GPU surface: CDRAM first, LPDDR (uncached) when CDRAM has no span that large */
static void *surface_alloc(u32 len, Heap **from) {
    void *p = heap_alloc(&vram, len);
    *from = &vram;
    if (!p) {
        p = heap_alloc(&tram, len);
        *from = &tram;
    }
    return p;
}

static u32 pow2_up(u32 v) {
    u32 p = 1;
    while (p < v) p <<= 1;
    return p;
}

/* the target for the recorder's index, made (or grown) to w x h */
static Target *target(u32 i, u32 rt, u32 w, u32 h) {
    Target *t;
    if (i >= KH1_CMD_TARGETS || !w || !h) return 0;
    t = &tgt[i];
    if (t->mem && t->w == w && t->h == h) return (t->gxrt = rt_of(w, h)) ? t : 0;
    if (t->mem) heap_free(t->heap, t->mem, t->bytes);
    memset(t, 0, sizeof *t);
    t->used = scene_no; /* its memory may have been another's that a scene in flight uses */
    t->w = w;
    t->h = h;
    t->rt = (u8)rt;
    t->stride = (w + 31) & ~31u;
    /* room below for a texture of the pass's power-of-two height (TEX0's TH) read in place, and a row past it */
    t->bytes = t->stride * 4 * (pow2_up(h) + 1);
    t->mem = (u8 *)surface_alloc(t->bytes, &t->heap);
    if (!t->mem) {
        snprintf(rt_why, sizeof rt_why, "%u KiB for its pixels", t->bytes >> 10);
        return 0;
    }
    memset(t->mem, 0, t->bytes);
    if (sceGxmColorSurfaceInit(&t->surf, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                               SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, w, h, t->stride,
                               t->mem) < 0 || !(t->gxrt = rt_of(w, h))) {
        heap_free(t->heap, t->mem, t->bytes);
        t->mem = 0;
        return 0;
    }
    return t;
}

typedef struct {
    u32 w, h, bytes;
    void *mem;
    SceGxmDepthStencilSurface surf;
    Heap *heap;
} Depth;
static Depth depth[3]; /* KH1_DS_NONE (DATE's stencil only), MAIN, SHADOW */

static Depth *depth_of(u32 d, u32 w, u32 h) {
    Depth *z = &depth[d < KH1_DS_HEAD ? d : KH1_DS_SHADOW]; /* (vitagl.c's groups: #563) */
    u32 sw, sh;
    if (z->mem && z->w >= w && z->h >= h) return z;
    if (z->mem) heap_free(z->heap, z->mem, z->bytes);
    z->w = w > z->w ? w : z->w;
    z->h = h > z->h ? h : z->h;
    sw = (z->w + 31) & ~31u;
    sh = (z->h + 31) & ~31u;
    z->bytes = sw * sh * 4;
    z->mem = surface_alloc(z->bytes, &z->heap);
    if (!z->mem) return 0;
    sceGxmDepthStencilSurfaceInit(&z->surf, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, sw,
                                  z->mem, 0);
    return z;
}

/* 2026-11-15 (sampler.h kh1_sampler_remap / kh1_sampler_tile; vitagl.c's tile textures): the host's stand-in for them, so
 * that the pictures with mapped copies can be compared with the shader's steps.  A copy a (texture, rule) a frame, in an
 * arena the frame's start empties (the stand-in draws the frame's calls before the next frame begins); no room: the
 * source itself, counted */
#define TCOPY_BYTES (48u << 20)
static u8 *tcopy_mem;
static u32 tcopy_used, tcopy_n;
u32 kh1_gxm_tcopy_made, kh1_gxm_tcopy_noroom;
static struct { const void *src; u32 ku, kv; const void *px; } tcopy[512];
static const void *tcopy_of(const void *src, u32 psm, u32 w, u32 h, const KH1Sampler *sm) {
    u32 ku = sm->u.tile ? (u32)sm->u.tile << 20 | (u32)sm->u.lo << 10 | sm->u.hi : 0,
        kv = sm->v.tile ? (u32)sm->v.tile << 20 | (u32)sm->v.lo << 10 | sm->v.hi : 0, i, bytes = kh1_texfmt_stride(psm, w) * h;
    static u16 mx[1024], my[1024];
    for (i = 0; i < tcopy_n; i++)
        if (tcopy[i].src == src && tcopy[i].ku == ku && tcopy[i].kv == kv) return tcopy[i].px;
    if (!tcopy_mem) tcopy_mem = (u8 *)malloc(TCOPY_BYTES);
    if (!tcopy_mem || tcopy_n == 512 || tcopy_used + bytes > TCOPY_BYTES || w > 1024 || h > 1024) {
        kh1_gxm_tcopy_noroom++;
        return src;
    }
    kh1_sampler_axis_map(&sm->u, w, mx);
    kh1_sampler_axis_map(&sm->v, h, my);
    kh1_texfmt_remap(psm, src, 0, w, h, mx, my, tcopy_mem + tcopy_used);
    tcopy[tcopy_n].src = src;
    tcopy[tcopy_n].ku = ku;
    tcopy[tcopy_n].kv = kv;
    tcopy[tcopy_n].px = tcopy_mem + tcopy_used;
    tcopy_used += (bytes + 15) & ~15u;
    kh1_gxm_tcopy_made++;
    return tcopy[tcopy_n++].px;
}

/* ---- textures and palettes ---- */
typedef struct {
    u32 lo, hi;     /* the TEX0 uploaded (texcache.h's key) */
    u32 bytes;
    void *mem;
    u32 w, h, psm;
} TexMem;
static TexMem tex[KH1_TEXCACHE_SLOTS];
static void *pal[KH1_PALCACHE_SLOTS]; /* 256 ABGR words each */
static void *pal_rb;                   /* the CLUT pass's read-back palette (one a frame is the game's use) */

static void tex_upload(s32 slot, u32 lo, u32 hi) {
    TexMem *m;
    u32 w = 1u << (lo >> 26 & 15), h = 1u << ((lo >> 30 | hi << 2) & 15), psm = lo >> 20 & 63, n;
    const u32 *texels = kh1_pipes_frame_texels(slot);
    if (!texels) return;
    m = &tex[slot];
    n = kh1_texfmt_stride(psm, w) * h;
    if (!n) return;
    if (!m->mem || m->bytes < n) {
        heap_free(&tram, m->mem, m->bytes);
        m->mem = heap_alloc(&tram, n);
        m->bytes = m->mem ? n : 0;
        if (!m->mem) return;
    }
    kh1_texfmt_convert(psm, texels, w, h, m->mem);
    m->lo = lo;
    m->hi = hi;
    m->w = w;
    m->h = h;
    m->psm = psm;
}

/* A texture neither cache keeps nor the recorder maps to a colour target (on the title: a full-screen CT24 layer at
 * 0x0E00, in the depth buffer's pages, which the game uploads into each frame): read from GS memory as the frame
 * left it, kept while its page stamp holds, never refilled in a frame that drew it (the GPU reads it later) */
#define LOOSE 32 /* session 137v: 8 ran out in Dive to the Heart on the English disc */
typedef struct {
    u32 lo, hi, stamp, frame, bytes;
    u32 src; /* #203: gs_tex_src of its stamp */
    void *mem;
} Loose;
static Loose loose[LOOSE];
static u32 loose_frame, loose_reads;
static const char *loose_why; /* why tex_loose gave none */

#include "looselog.h"
static const TexMem *tex_loose(u32 lo, u32 hi) {
    static TexMem m;
    static u32 buf[1024 * 1024];
    u32 w = 1u << (lo >> 26 & 15), h = 1u << ((lo >> 30 | hi << 2) & 15), psm = lo >> 20 & 63, stamp, src, i, n;
    Loose *e = 0;
    loose_why = "too big or no format";
    if (w > 1024 || h > 1024 || !(n = kh1_texfmt_stride(psm, w) * h)) return 0;
    stamp = gs_tex_stamp(lo, hi);
    src = gs_tex_src();
    for (i = 0; i < LOOSE; i++)
        if (loose[i].mem && loose[i].lo == lo && loose[i].hi == hi) { e = &loose[i]; break; }
    loose_why = "drawn this frame with other bytes";
    if (e && (e->stamp != stamp || e->src != src) && e->frame == loose_frame) return 0; /* drawn this frame with other bytes */
    if (!e)
        for (i = 0; i < LOOSE; i++)
            if (loose[i].frame != loose_frame && (!e || loose[i].frame < e->frame)) e = &loose[i];
    loose_why = "every loose entry drawn this frame";
    if (!e) return 0;
    if (!e->mem || e->lo != lo || e->hi != hi || e->stamp != stamp || e->src != src) {
        if (e->bytes < n) {
            heap_free(&tram, e->mem, e->bytes);
            e->mem = heap_alloc(&tram, n);
            e->bytes = e->mem ? n : 0;
            loose_why = "no texture memory";
            if (!e->mem) return 0;
        }
        loose_why = "GS memory read refused";
        if (gs_read_rect(psm, lo & 0x3FFF, lo >> 14 & 63, 0, 0, w, h, buf, w)) return 0;
        kh1_texfmt_convert(psm, buf, w, h, e->mem);
        e->lo = lo;
        e->hi = hi;
        kh1_loose_note(lo, hi, w * h, e->stamp, stamp, loose_frame);
        e->stamp = stamp;
        e->src = src;
        loose_reads++;
    }
    e->frame = loose_frame;
    m.mem = e->mem;
    m.lo = lo;
    m.hi = hi;
    m.w = w;
    m.h = h;
    m.psm = psm;
    return &m;
}

static SceGxmTextureFormat tex_format(u32 fmt) {
    switch (fmt) {
    case KH1_TEXFMT_A1B5G5R5: return SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ABGR;
    case KH1_TEXFMT_P8: return SCE_GXM_TEXTURE_FORMAT_P8_ABGR;
    case KH1_TEXFMT_P4: return SCE_GXM_TEXTURE_FORMAT_P4_ABGR;
    }
    return SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR;
}

/* ---- the frame ---- */
static KH1GxmRec rec;
static u16 *index_buf;
static u8 *vbuf;          /* the frame's vertices (a copy of the recorder's ring slot) */
static u32 vbuf_bytes;
static int ready;
static s32 display = -1;  /* the display target's index, once drawn */
static u32 frames, draws, skipped, scenes; /* the watchdog's */

/* session 136: why a draw (or a scene, or a frame) is skipped, each reason's first case logged with what was
 * asked, and the counts every 600 frames while they grow */
enum { W_RING, W_TARGET, W_DEPTH, W_SCENE, W_NOSCENE, W_PIPE, W_TEX, W_RANGE, W_STATE, W_N };
static const char *const why_s[W_N] = { "the frame's vertices overflow the ring", "no render target", "no depth buffer",
                                        "sceGxmBeginScene refused", "in a scene that did not begin",
                                        "no pipeline", "no texture", "vertices out of range",
                                        "no uniforms or primitive class" };
static u32 why[W_N];
/* the texture skips by their reason (tex_why's text after its last ": "), with the first one's whole text */
static struct { char r[48], ex[160]; u32 n; } texskip[8];
static void skip(u32 w, const char *detail) {
    skipped++;
    if (w == W_TEX && detail) {
        const char *r = detail, *p;
        u32 i;
        for (p = detail; (p = strstr(p, ": ")) != 0; p += 2) r = p + 2;
        for (i = 0; i < 8 && texskip[i].n && strncmp(texskip[i].r, r, sizeof texskip[i].r - 1); i++) {}
        if (i < 8) {
            if (!texskip[i].n++) {
                snprintf(texskip[i].r, sizeof texskip[i].r, "%s", r);
                snprintf(texskip[i].ex, sizeof texskip[i].ex, "%s", detail);
            }
        }
    }
    if (!why[w]++) kh1_vita_log("kh1-gxm: first skip, %s: %s\n", why_s[w], detail ? detail : "");
}

volatile u32 kh1_vita_us_gpu; /* microseconds in kh1_vita_gxm_frame (the watchdog's) */
u32 kh1_gxm_cur_call; /* 2026-11-14: the index of the call being issued (tests/host/gxm_mock.c reads it at sceGxmDraw) */
int kh1_gxm_in_keep;   /* 2026-11-14: the scene being begun is bgkeep's keep scene (the stand-in rasterises it in every frame) */
/* session 137v: of it, by part: 0 turning the commands into calls (gxmrec), 1 the vertex copy, 2 the scenes'
 * begin / end, 3 the draws (programs, textures, sceGxmDraw), 4 the transfers (texture, palette, target uploads) */
volatile u32 kh1_vita_us_part[5];
volatile u32 kh1_vita_us_finish, kh1_vita_finishes; /* of it, waiting in sceGxmFinish, and how many */
/* session 147d: by where (the title's New Game pages wait ~1.3 s per 2 s in ~2 finishes a frame): 0 the frame's start,
 * 1 the uploads into targets, 2 a CLUT pass's readback, 3 a blit */
volatile u32 kh1_vita_us_finish_at[4], kh1_vita_finishes_at[4];
static void finish_at(int at) {
    SceUInt64 t0 = sceKernelGetProcessTimeWide();
    u32 us;
    sceGxmFinish(ctx);
    finish_seen = scene_no;
    us = (u32)(sceKernelGetProcessTimeWide() - t0);
    kh1_vita_us_finish += us;
    kh1_vita_finishes++;
    kh1_vita_us_finish_at[at] += us;
    kh1_vita_finishes_at[at]++;
}

/* session 151: each of the frame's scenes, at its end, has the GPU write its number (scene_no) into a word of
 * GXM's notification region once its fragments are done (stored).  The scenes run in order, so a target whose
 * last scene (used) has written is free for the CPU, and the wait is for that scene, not for every scene sent
 * so far: the Dive's CLUT readbacks read a target the frame's second scene drew, and sceGxmFinish there waited
 * for all its 3D scenes (~7 ms a frame on main 9c32dca) */
#define NOTE_SLOT 400 /* vita2d uses none of the region */
static volatile u32 *note;
static SceGxmNotification scene_note(void) {
    SceGxmNotification n;
    if (!note) note = sceGxmGetNotificationRegion() + NOTE_SLOT;
    n.address = note;
    n.value = scene_no;
    return n;
}
static int scene_done(u32 n) { return n <= finish_seen || (note && (int)(*note - n) >= 0); }

/* 2026-10-31 (vita-build.md "The GPU's work in the Dive"): config.txt's gputime=1, each scene's time on the GPU.  GXM
 * has no timer queries, so a thread polls the scene notifications above: a scene's time runs from the later of the
 * previous scene's end and its own submit (sceGxmEndScene) to the poll that sees it done, so it is good to the poll's
 * period (~0.1 ms) and counts the GPU's idle gaps only up to its submit.  By the scene's target kind (target.h's
 * KH1_RT_*), and the scenes with at most 2 draws apart (their time is mostly the tile loads and stores).  The poll
 * costs CPU, so a run with it is for the split, not the frame rate.  The vita2d scene (the present) and the frame
 * copy's are not tracked: their time lands on the next tracked scene. */
int kh1_vita_gputime;
#define GT_RING 1024
static struct { SceUInt64 sub; u8 kind, small; } gt_ring[GT_RING];
volatile u32 kh1_vita_gt_us[KH1_GT_KINDS], kh1_vita_gt_n[KH1_GT_KINDS], kh1_vita_gt_small_us, kh1_vita_gt_small_n,
    kh1_vita_gt_polls;
static void gt_submit(u32 n, u32 kind, u32 ndraw) {
    if (!kh1_vita_gputime) return;
    gt_ring[n % GT_RING].kind = (u8)(kind < KH1_GT_KINDS ? kind : KH1_GT_KINDS - 1);
    gt_ring[n % GT_RING].small = ndraw <= 2;
    gt_ring[n % GT_RING].sub = sceKernelGetProcessTimeWide();
}
int kh1_vita_gputime_thread(SceSize args, void *argp) {
    volatile u32 *nt = sceGxmGetNotificationRegion() + NOTE_SLOT;
    u32 last = *nt;
    SceUInt64 prev = sceKernelGetProcessTimeWide();
    (void)args; (void)argp;
    for (;;) {
        u32 cur = *nt;
        kh1_vita_gt_polls++;
        if ((int)(cur - last) > 0) {
            SceUInt64 now = sceKernelGetProcessTimeWide(), start;
            u32 n = cur - last, i, each;
            if (n > GT_RING / 2) { last = cur; prev = now; continue; }
            start = gt_ring[(last + 1) % GT_RING].sub;
            if (start < prev) start = prev;
            each = now > start ? (u32)(now - start) / n : 0;
            for (i = last + 1; i != cur + 1; i++) {
                u32 k = gt_ring[i % GT_RING].kind;
                kh1_vita_gt_us[k] += each;
                kh1_vita_gt_n[k]++;
                if (gt_ring[i % GT_RING].small) {
                    kh1_vita_gt_small_us += each;
                    kh1_vita_gt_small_n++;
                }
            }
            last = cur;
            prev = now;
        }
        sceKernelDelayThread(100);
    }
    return 0;
}
volatile u32 kh1_vita_scene_waits; /* the watchdog's: waits that were for one scene, not a sceGxmFinish */
/* the GPU done with scene n (and so with those before it); `at` as finish_at's */
static void wait_scene(u32 n, int at) {
    SceUInt64 t0;
    if (scene_done(n)) return;
#ifndef KH1_HOST /* the host's mock runs scenes at sceGxmFinish only */
    t0 = sceKernelGetProcessTimeWide();
    while (!scene_done(n))
        if (sceKernelGetProcessTimeWide() - t0 > 100000) { /* a scene with no end: as before */
            finish_at(at);
            return;
        }
    {
        u32 us = (u32)(sceKernelGetProcessTimeWide() - t0);
        kh1_vita_us_finish += us;
        kh1_vita_us_finish_at[at] += us;
        kh1_vita_finishes_at[at]++;
        kh1_vita_scene_waits++;
    }
#else
    (void)t0;
    finish_at(at);
#endif
}

static void stencil(u32 mode) {
    switch (mode) {
    case 1: sceGxmSetFrontStencilFunc(ctx, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                                      SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0); sceGxmSetFrontStencilRef(ctx, 1); break;
    case 2: case 3:
        sceGxmSetFrontStencilFunc(ctx, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_REPLACE,
                                  SCE_GXM_STENCIL_OP_REPLACE, 0xFF, 0xFF);
        sceGxmSetFrontStencilRef(ctx, mode == 2 ? 1 : 0);
        break;
    default: sceGxmSetFrontStencilFunc(ctx, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                                       SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF); break;
    }
}

/* Session 141: the words of GS memory uploads (and copies from GS memory) wrote into a target's pages, not yet
 * in its pixels: a block (0-0x3FFF) each, its 64 words' mask, its target, and whether CT24 wrote it (the alpha
 * then 0x80).  Before, a pending upload was a rectangle at BITBLTBUF's (DSAX, DSAY) read from GS memory in the
 * upload's own layout and written at the same (x, y) of the target: right only for an upload at the target's
 * own FBP in CT32 / CT24.  Dive to the Heart streams T8 textures and CT32 CLUTs at 0x3700-0x3980 into the
 * pages of targets at lower FBPs, ~40 a frame, each one's rectangle then written at the target's top left
 * (and read as CT32 from the upload's bp).  Now each word the upload wrote goes to the target pixel that
 * holds it (the target's CT32 layout from FBP / FBW), and only those: whole blocks from a table, the
 * rectangle's edge blocks pixel by pixel.  GS memory is still read as the frame left it, when written. */
/* 2026-11-01: the waits of the flushes above, by the kind (target.h KH1_RT_*) of the target whose scene was waited
 * for (the watchdog's `uploads into targets` line); KH1_HOST_PENDLOG=1 prints each one on the host */
volatile u32 kh1_vita_pend_waits[KH1_RT_COUNT], kh1_vita_pend_wait_us[KH1_RT_COUNT];
static u32 pend_scene_tgt = ~0u; /* the target of the scene whose begin is flushing (pend_wait_note's) */
static void pend_wait_note(u32 why, int at) {
    kh1_vita_pend_waits[tgt[why].rt < KH1_RT_COUNT ? tgt[why].rt : KH1_RT_OTHER]++;
#ifdef KH1_HOST
    {
        static int on = -1;
        if (on < 0) on = getenv("KH1_HOST_PENDLOG") != 0;
        if (on) {
            u32 i;
            printf("kh1-gxm-pend: frame %u at %d: wait for scene %u (target %u, rt %u%s); scene's target %d; pending:",
                   gxm_frame_no, at, tgt[why].used, why, tgt[why].rt, why == pend_scene_tgt ? ", its own" : "",
                   (int)pend_scene_tgt);
            for (i = 0; i < KH1_CMD_TARGETS; i++)
                if (tgt[i].pend) printf(" %u (rt %u, used %u)", i, tgt[i].rt, tgt[i].used);
            printf("; done to %u\n", finish_seen);
        }
    }
#else
    (void)at;
#endif
}
static u64 pend_mask[0x4000];
static u32 pend_own[0x4000];  /* the targets (bit i: tgt[i]) it is pending for */
static u8 pend_24[0x4000];    /* CT24 wrote it */
static u16 pend_list[0x4000];
static u32 pend_n;
static u8 inv_x[2048], inv_y[2048]; /* a CT32 page's word (kh1_gsmem_addr at bp 0) -> its pixel */

/* a block's words m written for target t (its index); a block two overlapping targets wait for is written to
 * both (the words lie in both one's pages) */
static void pend_block(u32 t, u32 b, u64 m, int ct24) {
    b &= 0x3FFF;
    if (!pend_own[b]) {
        pend_mask[b] = 0;
        pend_list[pend_n++] = (u16)b;
    }
    pend_own[b] |= 1u << t;
    pend_mask[b] |= m;
    pend_24[b] = (u8)ct24;
}

/* GS memory's words in the pending blocks into the targets' pixels, the alpha on the 0x80 scale */
static u8 a8[256];
static int a8_made;
static void pend_blk_table(void); /* pend_write's whole-block table, made with the others */
static void pend_tables(void) {
    u32 c;
    if (!a8_made) {
        u32 x, y;
        for (c = 0; c < 256; c++) a8[c] = (u8)kh1_blend_store_alpha(c);
        for (y = 0; y < 32; y++)
            for (x = 0; x < 64; x++) {
                u32 a = kh1_gsmem_addr(KH1_PSMCT32, 0, 1, x, y);
                inv_x[a] = (u8)x;
                inv_y[a] = (u8)y;
            }
        pend_blk_table();
        a8_made = 1;
    }
}
/* the value a target pixel holds for GS word v */
static u32 pend_px(u32 v, int ct24) { return ct24 ? (v & 0xFFFFFF) | 0x80000000u : (v & 0xFFFFFF) | (u32)a8[v >> 24] << 24; }
/* 2026-11-02 (pendfast=1, the default; 0 the word-by-word writes below for every block): a block with all 64 words
 * written and wholly inside the target goes in as 8 rows of 8 pixels, each row put together first and stored as one
 * 32-byte run (the fight's frame-start flush: ~620 such blocks a frame into the slot capture and the off-screen buffer,
 * ~0.5 s a 2.2 s window on the Vita's GPU thread as 64 scattered word stores each).  The same pixels and values */
int kh1_vita_pendfast = 1;
static u8 blk_word[64]; /* a CT32 block's pixel (y * 8 + x) -> its word; 0xFF until made (pend_tables) */
static int blk_ok;      /* every block of a page holds its words the same way (else no fast path) */
static void pend_blk_table(void) {
    u32 k, c;
    memset(blk_word, 0xFF, sizeof blk_word);
    blk_ok = 1;
    for (k = 0; k < 32 && blk_ok; k++) {
        u32 bx = inv_x[k * 64], by = inv_y[k * 64];
        for (c = 0; c < 64; c++) {
            u32 a = k * 64 + c, lx = inv_x[a] - bx, ly = inv_y[a] - by;
            if (lx >= 8 || ly >= 8 || (k ? blk_word[ly * 8 + lx] != c : blk_word[ly * 8 + lx] != 0xFF)) {
                blk_ok = 0;
                break;
            }
            if (!k) blk_word[ly * 8 + lx] = (u8)c;
        }
    }
}
/* stage 4 finish (gsmem.h kh1_gsmem_pendsrc, config pendsrc=): a whole CT32 block the frame copy only noted goes into the
 * target straight from its source's rows (vitagl.c's pend_src, the Vita's); 2 checks it against the block decoded */
volatile u32 kh1_vita_pendsrc_n, kh1_vita_pendsrc_checked, kh1_vita_pendsrc_bad;
static int pend_src(Target *t, u32 b, u32 rel, u32 x0, u32 y0, int ct24) {
    u32 sw, a = (rel & 31) * 64, bx = x0 + inv_x[a], by = y0 + inv_y[a], y, c;
    const u32 *s = kh1_gsmem_snap_src32(b, &sw), *r;
    if (!s || bx + 8 > t->w || by + 8 > t->h) return 0;
    for (y = 0, r = s; y < 8; y++, r += sw)
        for (c = 0; c < 8; c++) ((u32 *)t->mem)[(by + y) * t->stride + bx + c] = pend_px(r[c], ct24);
    kh1_vita_pendsrc_n++;
    if (kh1_gsmem_pendsrc == 2) {
        const u32 *w = kh1_gsmem_snap_block(b);
        u32 bad = 0;
        for (y = 0; y < 8; y++)
            for (c = 0; c < 8; c++)
                bad |= ((u32 *)t->mem)[(by + y) * t->stride + bx + c] != pend_px(w[blk_word[y * 8 + c]], ct24);
        kh1_vita_pendsrc_checked++;
        kh1_vita_pendsrc_bad += bad;
    }
    return 1;
}
static void pend_write(Target *t, u32 b, u64 m, int ct24) {
    u32 words[64], rel, pg, x0, y0, c;
    pend_tables();
    if (!t->mem || !t->fbw) return;
    rel = (b - t->fbp * 32) & 0x3FFF;
    pg = rel >> 5;
    x0 = pg % t->fbw * 64;
    y0 = pg / t->fbw * 32;
    if (x0 >= t->w || y0 >= t->h) return;
    if (m == ~0ull && kh1_pipes_snap && kh1_gsmem_pendsrc && kh1_vita_pendfast && blk_ok &&
        pend_src(t, b, rel, x0, y0, ct24))
        return; /* stage 4 finish: from the source */
    gs_read_block(b, words);
    if (m == ~0ull && kh1_vita_pendfast && blk_ok) {
        u32 a = (rel & 31) * 64, bx = x0 + inv_x[a], by = y0 + inv_y[a], y, row[8];
        if (bx + 8 <= t->w && by + 8 <= t->h) {
            const u8 *wi = blk_word;
            for (y = 0; y < 8; y++, wi += 8) {
                for (c = 0; c < 8; c++) row[c] = pend_px(words[wi[c]], ct24);
                memcpy((u32 *)t->mem + (by + y) * t->stride + bx, row, sizeof row);
            }
#ifdef KH1_HOST
            { /* KH1_HOST_PENDCHECK=1: each word's pixel as the word-by-word path places it, compared */
                static int chk = -1;
                static u32 nblk, nbad;
                if (chk < 0) chk = getenv("KH1_HOST_PENDCHECK") != 0;
                if (chk) {
                    for (c = 0; c < 64; c++) {
                        u32 aa = (rel & 31) * 64 + c, xx = x0 + inv_x[aa], yy = y0 + inv_y[aa];
                        if (((u32 *)t->mem)[yy * t->stride + xx] != pend_px(words[c], ct24)) nbad++;
                    }
                    if (++nblk % 50000 == 0 || (nbad && nbad < 65))
                        printf("kh1-gxm-pendcheck: %u whole blocks written, %u pixels differ\n", nblk, nbad);
                }
            }
#endif
            return;
        }
    }
    for (c = 0; c < 64; c++) {
        u32 a = (rel & 31) * 64 + c, x = x0 + inv_x[a], y = y0 + inv_y[a], v = words[c];
        if (!(m >> c & 1) || x >= t->w || y >= t->h) continue;
        ((u32 *)t->mem)[y * t->stride + x] = pend_px(v, ct24);
    }
}

/* 2026-11-14 (vitagl.c's pendsame, here for the host's picture checks; KH1_HOST_PENDSAME, default 1; 0 = every pending
 * block written; 2 = each kept block compared with the target's pixels; 3 = that check with the draws' forgetting left
 * out): a pending whole block is not written when the target still holds the same words (the frame copy's, kept per
 * target and block when written); a draw forgets the blocks its region clip touches, a blit all of its target's */
int kh1_vita_pendsame = 0; /* off since the Vita runs of 0.6.76: the compare costs what the write did (docs/target-uploads.md) */
/* 2026-11-15 (vitagl.c's upstamp, here for the host's picture checks; KH1_HOST_UPSTAMP, default 1; 0 off; 2 with its
 * checks; 3 the checks with the draws' forgetting left out): pendsame's test by the block's id in the frame copy
 * (gsmem.c kh1_gsmem_snap_id) against the id it was last written with, no word read */
int kh1_vita_upstamp = 1;
volatile u32 kh1_vita_upstamp_hit[4], kh1_vita_upstamp_miss[4], kh1_vita_upstamp_checked, kh1_vita_upstamp_bad,
    kh1_vita_upstamp_missed;
volatile u32 kh1_vita_pend_all_us, kh1_vita_pend_all_n; /* the flushes with something pending: their whole time (tests, waits, writes) */
#define PS_ON (kh1_vita_upstamp || kh1_vita_pendsame)
static u32 (*ps_ip[KH1_CMD_TARGETS][512])[4];
volatile u32 kh1_vita_pendsame_kept, kh1_vita_pendsame_new, kh1_vita_pendsame_forgot, kh1_vita_pendsame_checked,
    kh1_vita_pendsame_bad, kh1_vita_pendsame_bad_px;
static u32 *ps_pg[KH1_CMD_TARGETS][512];
static u8 ps_ok[KH1_CMD_TARGETS][0x4000]; /* 1 held, | 4 written as CT24 */
static u32 ps_nok[KH1_CMD_TARGETS];
static struct { const u8 *mem; u32 fbp, fbw, w, h; } ps_id[KH1_CMD_TARGETS];
static u8 ps_cell[4][8], ps_cell_made;
static u8 ps_res[0x4000];
static u32 ps_nu[KH1_CMD_TARGETS];
static void ps_reset(u32 ti) {
    if (ps_nok[ti]) {
        kh1_vita_pendsame_forgot += ps_nok[ti];
        memset(ps_ok[ti], 0, sizeof ps_ok[ti]);
        ps_nok[ti] = 0;
    }
    ps_nu[ti] = 0;
}
static void ps_sync(u32 ti, const Target *t) {
    if (ps_id[ti].mem != t->mem || ps_id[ti].fbp != t->fbp || ps_id[ti].fbw != t->fbw || ps_id[ti].w != t->w ||
        ps_id[ti].h != t->h) {
        ps_reset(ti);
        ps_id[ti].mem = t->mem;
        ps_id[ti].fbp = t->fbp;
        ps_id[ti].fbw = t->fbw;
        ps_id[ti].w = t->w;
        ps_id[ti].h = t->h;
    }
    if (!ps_cell_made) {
        u32 c;
        pend_tables();
        for (c = 0; c < 32; c++) ps_cell[inv_y[c * 64] >> 3 & 3][inv_x[c * 64] >> 3 & 7] = (u8)c;
        ps_cell_made = 1;
    }
}
/* 2026-11-14 (vitagl.c's pendunder; KH1_HOST_PENDUNDER, default 1): a held block under a draw that keeps FBMSK's bits of
 * the target stays held in those bits, and is not written before a scene whose first draw covers it and keeps no other
 * bit (the conditions and the reasoning are at vitagl.c's kh1_vita_pendunder) */
int kh1_vita_pendunder = 1; /* (2026-11-15: on again with upstamp; nothing with upstamp=0 pendsame=0) */
volatile u32 kh1_vita_pendunder_kept, kh1_vita_pendunder_put, kh1_vita_pendunder_paid;
int kh1_vita_pendlazy;
static u32 ps_um[KH1_CMD_TARGETS], ps_nu[KH1_CMD_TARGETS];
static struct { int on, x0, y0, x1, y1; u32 ti, keep; } ps_la;
static u16 ps_owed[0x4000];
static u32 ps_owed_n, ps_owed_ti;
/* KH1_HOST_PENDUNDER=2, on frames the stand-in rasterises: a block left out has its other bits set to a marker, and
 * at its scene's end none of its pixels may still be the marker (the first draw covered them all) */
#ifdef KH1_HOST
extern int kh1_gxm_mock_raster;
#else
#define kh1_gxm_mock_raster 1
#endif
#define PS_MARKER 0x5AC3A53Cu
static u16 ps_mark[0x4000];
static u32 ps_mark_n, ps_mark_ti;
volatile u32 kh1_vita_pendunder_marked, kh1_vita_pendunder_left;
static void ps_drop(u32 ti, u32 rel) {
    if (ps_ok[ti][rel]) {
        if (ps_ok[ti][rel] & 8) ps_nu[ti]--;
        ps_ok[ti][rel] = 0;
        ps_nok[ti]--;
        kh1_vita_pendsame_forgot++;
    }
}
static void ps_forget_rect(u32 ti, const Target *t, int x0, int y0, int x1, int y1, u32 keep) {
    u32 cx, cy;
    if (!ps_nok[ti]) return;
    ps_sync(ti, t);
    if (!ps_nok[ti] || !t->fbw) return;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)t->w) x1 = (int)t->w;
    if (y1 > (int)t->h) y1 = (int)t->h;
    if (x0 >= x1 || y0 >= y1) return;
    if (!kh1_vita_pendunder) keep = 0;
    for (cy = (u32)y0 >> 3; cy <= (u32)(y1 - 1) >> 3; cy++)
        for (cx = (u32)x0 >> 3; cx <= (u32)(x1 - 1) >> 3; cx++) {
            u32 px = cx >> 3, rel;
            u8 f;
            if (px >= t->fbw) continue;
            rel = ((cy >> 2) * t->fbw + px) * 32 + ps_cell[cy & 3][cx & 7];
            if (rel >= 0x4000 || !(f = ps_ok[ti][rel])) continue;
            if (!keep) ps_drop(ti, rel);
            else if (f & 8) {
                if (ps_um[ti] & ~keep) ps_drop(ti, rel);
            } else {
                if (!ps_nu[ti]) ps_um[ti] = keep;
                if (ps_um[ti] != keep) ps_drop(ti, rel);
                else {
                    ps_ok[ti][rel] = f | 8;
                    ps_nu[ti]++;
                    kh1_vita_pendunder_put++;
                }
            }
        }
}
static void ps_forget_block(u32 ti, const Target *t, u32 b) {
    if (ps_nok[ti]) ps_drop(ti, (b - t->fbp * 32) & 0x3FFF);
}
static void wait_scene(u32 n, int at);
static int ps_test(u32 ti, Target *t, u32 b, int ct24) {
    u32 rel, pg, w[64], f, keep = ~0u, a, bx, by, kind = 0;
    int st = kh1_vita_upstamp, words = !st || st >= 2, eq = 1, same = 1;
    if (!PS_ON || !kh1_pipes_snap || !kh1_vita_pendfast || !t->mem || !t->fbw) return 0;
    ps_sync(ti, t);
    if (!blk_ok) return 0;
    rel = (b - t->fbp * 32) & 0x3FFF;
    pg = rel >> 5;
    if (!(f = ps_ok[ti][rel]) || (words && !ps_pg[ti][pg]) || (st && !ps_ip[ti][pg])) return 0;
    a = (rel & 31) * 64;
    bx = pg % t->fbw * 64 + inv_x[a];
    by = pg / t->fbw * 32 + inv_y[a];
    if (f & 8) {
        if (!ps_la.on || ps_la.ti != ti || (ps_la.keep & ~ps_um[ti]) || (int)bx < ps_la.x0 || (int)by < ps_la.y0 ||
            (int)bx + 8 > ps_la.x1 || (int)by + 8 > ps_la.y1 || ps_owed_n >= 0x4000)
            return 0;
        keep = ps_um[ti];
    }
    if (st) { /* upstamp: the id, no word read */
        const u32 *id = kh1_gsmem_snap_id[b & 0x3FFF], *hid = ps_ip[ti][pg][rel & 31];
        kind = id[2] & 3;
        eq = (f & 7) == (ct24 ? 5u : 1u) && kind && id[0] == hid[0] && id[1] == hid[1] && id[2] == hid[2];
        if (!eq && !words) {
            kh1_vita_upstamp_miss[kind]++;
            return 0;
        }
    }
    if (words || (kh1_vita_pendunder == 2 && (f & 8))) gs_read_block(b, w);
    if (words) {
        same = (f & 7) == (ct24 ? 5u : 1u) && !memcmp(ps_pg[ti][pg] + (rel & 31) * 64, w, 256);
        if (st) {
            if (eq) {
                kh1_vita_upstamp_checked++;
                if (!same) {
                    if (kh1_vita_upstamp_bad++ < 16)
                        printf("kh1-gxm: upstamp check: block %04x (target rt %u, fbp %03x) has the id it was written with "
                               "(kind %u, %08x %08x) and other words\n", b & 0x3FFF, t->rt, t->fbp, kind,
                               kh1_gsmem_snap_id[b & 0x3FFF][0], kh1_gsmem_snap_id[b & 0x3FFF][1]);
                    return 0;
                }
            } else {
                kh1_vita_upstamp_miss[kind]++;
                kh1_vita_upstamp_missed += (u32)same;
                return 0;
            }
        } else if (!same) return 0;
    }
    if (st) kh1_vita_upstamp_hit[kind]++;
    if (f & 8) {
        kh1_vita_pendunder_kept++;
        ps_owed[ps_owed_n++] = (u16)((b & 0x3FFF) | (ct24 ? 0x8000 : 0));
        ps_owed_ti = ti;
        if (kh1_vita_pendunder == 2 && kh1_gxm_mock_raster && ps_mark_n < 0x4000) {
            u32 y, c;
            wait_scene(t->used, 1);
            for (y = 0; y < 8; y++)
                for (c = 0; c < 8; c++) {
                    u32 *q = (u32 *)t->mem + (by + y) * t->stride + bx + c;
                    *q = (PS_MARKER & ~keep) | (pend_px(w[blk_word[y * 8 + c]], ct24) & keep);
                }
            ps_mark[ps_mark_n++] = (u16)rel;
            ps_mark_ti = ti;
        }
    } else kh1_vita_pendsame_kept++;
    if ((f & 8) && kh1_vita_pendunder == 2 && kh1_gxm_mock_raster) return 1; /* (marked: the held bits are the words') */
    if (kh1_vita_pendsame >= 2 || st >= 2) {
        u32 y, c, d = 0;
        wait_scene(t->used, 1);
        for (y = 0; y < 8; y++)
            for (c = 0; c < 8; c++)
                d += ((((u32 *)t->mem)[(by + y) * t->stride + bx + c] ^ pend_px(w[blk_word[y * 8 + c]], ct24)) & keep) != 0;
        kh1_vita_pendsame_checked++;
        if (d) {
            kh1_vita_pendsame_bad_px += d;
            if (kh1_vita_pendsame_bad++ < 16)
                printf("kh1-gxm: pendsame check: block %04x kept in a target (rt %u, fbp %03x, at %u, %u) whose pixels differ "
                       "from its words in %u places (bits %08x)\n", b & 0x3FFF, t->rt, t->fbp, bx, by, d, keep);
        }
    }
    return 1;
}
static void ps_store(u32 ti, Target *t, u32 b, int ct24) {
    u32 rel, pg, a;
    int st = kh1_vita_upstamp, words = !st || st >= 2;
    if (!PS_ON || !kh1_pipes_snap || !kh1_vita_pendfast || !t->mem || !t->fbw) return;
    ps_sync(ti, t);
    if (!blk_ok) return;
    rel = (b - t->fbp * 32) & 0x3FFF;
    pg = rel >> 5;
    a = (rel & 31) * 64;
    if (pg % t->fbw * 64 + inv_x[a] + 8 > t->w || pg / t->fbw * 32 + inv_y[a] + 8 > t->h ||
        (words && !ps_pg[ti][pg] && !(ps_pg[ti][pg] = malloc(32 * 256))) ||
        (st && !ps_ip[ti][pg] && !(ps_ip[ti][pg] = malloc(32 * sizeof **ps_ip[0]))) ||
        (st && !kh1_gsmem_snap_id[b & 0x3FFF][2])) {
        ps_forget_block(ti, t, b);
        return;
    }
    if (st) memcpy(ps_ip[ti][pg][rel & 31], kh1_gsmem_snap_id[b & 0x3FFF], 12);
    if (words) gs_read_block(b, ps_pg[ti][pg] + (rel & 31) * 64);
    if (!ps_ok[ti][rel]) ps_nok[ti]++;
    else if (ps_ok[ti][rel] & 8) ps_nu[ti]--;
    ps_ok[ti][rel] = ct24 ? 5 : 1;
    kh1_vita_pendsame_new++;
}
static void ps_mark_check(void) {
    u32 i, y, c;
    Target *t = &tgt[ps_mark_ti];
    if (!ps_mark_n || !t->mem || !t->fbw) return;
    wait_scene(t->used, 1);
    for (i = 0; i < ps_mark_n; i++) {
        u32 rel = ps_mark[i], pg = rel >> 5, a = (rel & 31) * 64, bx = pg % t->fbw * 64 + inv_x[a],
            by = pg / t->fbw * 32 + inv_y[a], d = 0;
        for (y = 0; y < 8; y++)
            for (c = 0; c < 8; c++) d += ((((u32 *)t->mem)[(by + y) * t->stride + bx + c] ^ PS_MARKER) & ~ps_um[ps_mark_ti]) == 0;
        kh1_vita_pendunder_marked++;
        if (d && kh1_vita_pendunder_left++ < 16)
            printf("kh1-gxm: pendunder check: block at (%u, %u) of a target (rt %u, fbp %03x) left out for the scene's first "
                   "draw still has %u marker pixels after the scene\n", bx, by, t->rt, t->fbp, d);
    }
    ps_mark_n = 0;
}
static void ps_pay(void) {
    u32 i;
    Target *t = &tgt[ps_owed_ti];
    if (ps_owed_n) wait_scene(t->used, 1);
    for (i = 0; i < ps_owed_n; i++) {
        ps_store(ps_owed_ti, t, ps_owed[i] & 0x3FFF, ps_owed[i] >> 15);
        pend_write(t, ps_owed[i] & 0x3FFF, ~0ull, ps_owed[i] >> 15);
        kh1_vita_pendunder_paid++;
    }
    ps_owed_n = 0;
}

/* 2026-11-15: the flush's clock: on the host the thread's CPU time (the stand-in's sceKernelGetProcessTimeWide is 0) */
#ifdef KH1_HOST
extern int kh1_host_cgt(int, void *) __asm__("clock_gettime"); /* (the C library's own: the headers here are the Vita SDK's) */
static SceUInt64 pend_clock(void) {
    long ts[2] = { 0, 0 };
    kh1_host_cgt(3 /* Linux CLOCK_THREAD_CPUTIME_ID */, ts);
    return (SceUInt64)ts[0] * 1000000u + (SceUInt64)(ts[1] / 1000);
}
#else
#define pend_clock sceKernelGetProcessTimeWide
#endif
/* the pending uploads written for the targets in `sel` (bit i: tgt[i]), the others left pending.  Session 150: a
 * wait for the GPU (one for them all) only when a scene not yet finished drew or sampled one of those targets (the
 * Dive's mid-frame flush is for two targets no scene of the frame had used yet, ~5 ms a frame of waiting) */
static void pend_flush_sel(u32 sel, int at) {
    u32 i, k = 0, wait = 0, why = 0;
    int any = 0;
    SceUInt64 t1 = 0, ta = pend_clock();
    for (i = 0; i < KH1_CMD_TARGETS; i++)
        if (sel >> i & 1 && tgt[i].pend && tgt[i].used > wait) {
            wait = tgt[i].used;
            why = i;
        }
    for (i = 0; i < pend_n; i++) {
        u32 b = pend_list[i], own = pend_own[b] & sel, j;
        if (own && pend_mask[b] == ~0ull)
            for (j = 0; j < KH1_CMD_TARGETS; j++)
                if (own >> j & 1 && ps_test(j, &tgt[j], b, pend_24[b])) {
                    own &= ~(1u << j);
                    pend_own[b] &= ~(1u << j);
                }
        if (own) {
            if (!any) {
                if (!scene_done(wait)) {
                    SceUInt64 t0 = sceKernelGetProcessTimeWide();
                    pend_wait_note(why, at);
                    wait_scene(wait, at);
                    kh1_vita_pend_wait_us[tgt[why].rt < KH1_RT_COUNT ? tgt[why].rt : KH1_RT_OTHER] +=
                        (u32)(sceKernelGetProcessTimeWide() - t0);
                } else kh1_vita_pend_nowait++;
                t1 = pend_clock(); /* 2026-11-04: the writes timed once a flush, not each block's */
            }
            any = 1;
            for (j = 0; j < KH1_CMD_TARGETS; j++)
                if (own >> j & 1) {
                    if (pend_mask[b] == ~0ull) ps_store(j, &tgt[j], b, pend_24[b]);
                    else ps_forget_block(j, &tgt[j], b);
                    pend_write(&tgt[j], b, pend_mask[b], pend_24[b]);
                    kh1_vita_pend_rt[tgt[j].rt < 8 ? tgt[j].rt : 7]++;
                    if (pend_mask[b] == ~0ull) kh1_vita_pend_full++;
                }
            pend_own[b] &= ~own;
        }
        if (pend_own[b]) pend_list[k++] = (u16)b;
    }
    if (any) kh1_vita_pend_us += (u32)(pend_clock() - t1);
    pend_n = k;
    for (i = 0; i < KH1_CMD_TARGETS; i++)
        if (sel >> i & 1) tgt[i].pend = 0;
    kh1_vita_pend_all_us += (u32)(pend_clock() - ta);
    kh1_vita_pend_all_n++;
}
static void pend_flush(Target *only) { pend_flush_sel(only ? 1u << (u32)(only - tgt) : ~0u, 1); }

/* 2026-11-01 (pendgpu=1, the default): a scene that draws a target with pending uploads, while the target's last
 * scene is still on the GPU, has the GPU write them instead of waiting for that scene and writing them with the CPU.
 * Fights in the Dive upload particle textures into the slot capture's pages between its two one-draw passes a frame:
 * each second pass waited for the first (427 waits, ~1 s a window on 26b3b0b's Vita log; the host's replay of the
 * fights: every wait the slot capture's own).  put_fill copies the target's pending words (pend_write's values) into
 * a staging atlas of 8 x 8 blocks, 64 to a 512-texel row, and lays out a quad for each whole block inside the target
 * and a one-row quad for each run of words in the others; put_draw draws them first thing in the new scene,
 * point-sampled and unblended, after its colour load: the same pixels the CPU would have written before it.  The
 * staging and the vertices are rings rewound at each frame's start (after its sceGxmFinish); when one is full, or
 * the GPU is already done with the target, the CPU path as before. */
int kh1_vita_pendgpu = 1;
volatile u32 kh1_vita_put_n, kh1_vita_put_blocks; /* the watchdog's: flushes the GPU wrote, and their blocks */
#define PUT_TEX_BYTES (1u << 20)
#define PUT_VTX_BYTES (1u << 20)
#define PUT_W 512
static u8 *put_tex;
static u8 *put_vtx;
static u32 put_tex_at, put_vtx_at;
static struct { u32 tex, rows, vtx, nv; } put; /* the prepared copy */

static void put_quad(f32 *v, const Target *t, u32 x, u32 y, u32 w, u32 h, u32 ax, u32 ay, u32 th) {
    f32 x0 = 2.0f * (f32)x / (f32)t->w - 1.0f, x1 = 2.0f * (f32)(x + w) / (f32)t->w - 1.0f;
    f32 y0 = 2.0f * (f32)y / (f32)t->h - 1.0f, y1 = 2.0f * (f32)(y + h) / (f32)t->h - 1.0f;
    f32 u0 = (f32)ax / PUT_W, u1 = (f32)(ax + w) / PUT_W, v0 = (f32)ay / (f32)th, v1 = (f32)(ay + h) / (f32)th;
    f32 q[6][8] = { { x0, y0, 0.5f, 1, u0, v0, 0, 1 }, { x1, y0, 0.5f, 1, u1, v0, 0, 1 }, { x0, y1, 0.5f, 1, u0, v1, 0, 1 },
                    { x1, y0, 0.5f, 1, u1, v0, 0, 1 }, { x1, y1, 0.5f, 1, u1, v1, 0, 1 }, { x0, y1, 0.5f, 1, u0, v1, 0, 1 } };
    memcpy(v, q, sizeof q);
}

/* the target's pending words into the staging atlas and its quads; 0 when there is no room (nothing changed) */
static int put_fill(Target *t) {
    u32 ti = (u32)(t - tgt), bit = 1u << ti, i, k = 0, nb = 0, j = 0, rows, th, nv = 0, vcap, words[64];
    u32 *tx;
    f32 *vx;
    if (!put_fp || !put_tex || !t->mem || !t->fbw) return 0;
    for (i = 0; i < pend_n; i++)
        if (pend_own[pend_list[i]] & bit) {
            /* pendsame: a block the target still holds takes no place in the copy */
            ps_res[i] = (u8)(pend_mask[pend_list[i]] == ~0ull && ps_test(ti, t, pend_list[i], pend_24[pend_list[i]]));
            nb += !ps_res[i];
        }
    if (!nb) { /* (all of them held: nothing to copy, nothing pending) */
        for (i = 0; i < pend_n; i++) {
            pend_own[pend_list[i]] &= ~bit;
            if (pend_own[pend_list[i]]) pend_list[k++] = pend_list[i];
        }
        pend_n = k;
        t->pend = 0;
        return 1;
    }
    rows = (nb + PUT_W / 8 - 1) / (PUT_W / 8);
    th = rows * 8;
    if (!nb || put_tex_at + th * PUT_W * 4 > PUT_TEX_BYTES) return 0;
    tx = (u32 *)(put_tex + put_tex_at);
    vx = (f32 *)(put_vtx + put_vtx_at);
    vcap = (PUT_VTX_BYTES - put_vtx_at) / 32;
    pend_tables();
    for (i = 0; i < pend_n; i++) { /* the vertices first: a ring with no room leaves everything as it was */
        u32 b = pend_list[i], rel, pg, x0, y0, bx, by, ax, ay, c, ly;
        u64 m = pend_mask[b];
        u8 row[8];
        if (!(pend_own[b] & bit) || ps_res[i]) continue;
        rel = (b - t->fbp * 32) & 0x3FFF;
        pg = rel >> 5;
        x0 = pg % t->fbw * 64;
        y0 = pg / t->fbw * 32;
        bx = x0 + (inv_x[(rel & 31) * 64] & ~7u);
        by = y0 + (inv_y[(rel & 31) * 64] & ~7u);
        ax = j % (PUT_W / 8) * 8;
        ay = j / (PUT_W / 8) * 8;
        j++;
        if (m == ~0ull && bx + 8 <= t->w && by + 8 <= t->h) {
            if (nv + 6 > vcap) return 0;
            put_quad(vx + nv * 8, t, bx, by, 8, 8, ax, ay, th);
            nv += 6;
            continue;
        }
        for (ly = 0; ly < 8; ly++) { /* the block's words a row, then each run of them in the target */
            u32 lx, run;
            memset(row, 0, sizeof row);
            for (c = 0; c < 64; c++) {
                u32 a = (rel & 31) * 64 + c;
                if (m >> c & 1 && (inv_y[a] & 7u) == ly && x0 + inv_x[a] < t->w && y0 + inv_y[a] < t->h) row[inv_x[a] & 7] = 1;
            }
            for (lx = 0; lx < 8; lx = run) {
                for (; lx < 8 && !row[lx]; lx++) ;
                for (run = lx; run < 8 && row[run]; run++) ;
                if (run == lx) break;
                if (nv + 6 > vcap) return 0;
                put_quad(vx + nv * 8, t, bx + lx, by + ly, run - lx, 1, ax + lx, ay + ly, th);
                nv += 6;
            }
        }
    }
    for (i = 0, j = 0; i < pend_n; i++) { /* then the words, and the blocks no longer pending for t */
        u32 b = pend_list[i], rel, c, ax, ay;
        if (pend_own[b] & bit && ps_res[i]) pend_own[b] &= ~bit;
        else if (pend_own[b] & bit) {
            if (pend_mask[b] == ~0ull) ps_store(ti, t, b, pend_24[b]);
            else ps_forget_block(ti, t, b);
            rel = (b - t->fbp * 32) & 0x3FFF;
            ax = j % (PUT_W / 8) * 8;
            ay = j / (PUT_W / 8) * 8;
            j++;
            gs_read_block(b, words);
            for (c = 0; c < 64; c++) {
                u32 a = (rel & 31) * 64 + c;
                tx[(ay + (inv_y[a] & 7u)) * PUT_W + ax + (inv_x[a] & 7u)] = pend_px(words[c], pend_24[b]);
            }
            pend_own[b] &= ~bit;
        }
        if (pend_own[b]) pend_list[k++] = (u16)b;
    }
    pend_n = k;
    t->pend = 0;
    put.tex = put_tex_at;
    put.rows = th;
    put.vtx = put_vtx_at;
    put.nv = nv;
    put_tex_at += th * PUT_W * 4;
    put_vtx_at += nv * 32;
    kh1_vita_put_n++;
    kh1_vita_put_blocks += nb;
    return 1;
}

/* the prepared copy into the open scene, before its own draws (which set their programs, depth and stencil again) */
static void put_draw(void) {
    SceGxmTexture tx;
    u32 at = 0;
    if (!put.nv) return;
    sceGxmTextureInitLinearStrided(&tx, put_tex + put.tex, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, PUT_W, put.rows, PUT_W * 4);
    sceGxmTextureSetMinFilter(&tx, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&tx, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetUAddrMode(&tx, SCE_GXM_TEXTURE_ADDR_CLAMP);
    sceGxmTextureSetVAddrMode(&tx, SCE_GXM_TEXTURE_ADDR_CLAMP);
    sceGxmSetVertexProgram(ctx, put_vp);
    sceGxmSetFragmentProgram(ctx, put_fp);
    sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_DISABLED);
    stencil(0);
    sceGxmSetFragmentTexture(ctx, 0, &tx);
    while (at < put.nv) {
        u32 n = put.nv - at > MAX_INDEX / 6 * 6 ? MAX_INDEX / 6 * 6 : put.nv - at;
        sceGxmSetVertexStream(ctx, 0, put_vtx + put.vtx + at * 32);
        sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, index_buf, n);
        at += n;
    }
    put.nv = 0;
}

/* session 150: a block whose page lies outside the target's pixels (pend_write would write none of it) */
static int pend_outside(const Target *t, u32 b) {
    u32 pg = ((b & 0x3FFF) - t->fbp * 32) >> 5 & 511;
    return !t->fbw || pg % t->fbw * 64 >= t->w || pg / t->fbw * 32 >= t->h;
}

/* an upload's (BITBLTBUF's destination) w x h at (dx, dy), or a copy's from GS memory: the words it wrote.
 * Session 150: only the blocks that land in the target's pixels, and the target pending only when one does:
 * a wait for the GPU for words pend_write would drop was the Dive's ~7 ms a frame there */
static void pend_add(Target *t, u32 key, const KH1CmdXfer *x, u32 dx, u32 dy, u32 w, u32 h) {
    u32 psm = x->bb_hi >> 24 & 63, bp = x->bb_hi & 0x3FFF, bw = x->bb_hi >> 16 & 63, ti = (u32)(t - tgt);
    u32 bwid, bhgt, sh, bx, by, xx, yy;
    int ct24 = psm == KH1_PSMCT24;
    if (kh1_gsmem_addr(psm, 0, 1, 0, 0) == ~0u || !w || !h) return;
    t->fbp = key >> 8 & 0xFFF;
    t->fbw = key >> 20 & 63;
    bwid = psm == KH1_PSMT4 ? 32 : psm == KH1_PSMT8 || (psm & 0xF) == 2 || (psm & 0xF) == 0xA ? 16 : 8;
    bhgt = psm == KH1_PSMT8 || psm == KH1_PSMT4 ? 16 : 8;
    sh = psm == KH1_PSMT4 ? 3 : psm == KH1_PSMT8 ? 2 : bwid == 16 ? 1 : 0; /* kh1_gsmem_addr's units to words */
    for (by = dy / bhgt; by <= (dy + h - 1) / bhgt; by++)
        for (bx = dx / bwid; bx <= (dx + w - 1) / bwid; bx++) {
            u32 x0 = bx * bwid, y0 = by * bhgt, b = kh1_gsmem_addr(psm, bp, bw, x0, y0) >> sh >> 6;
            u64 m = 0;
            if (pend_outside(t, b)) {
                kh1_vita_pend_out++;
                continue;
            }
            kh1_vita_pend_in++;
            t->pend = 1;
            if (x0 >= dx && y0 >= dy && x0 + bwid <= dx + w && y0 + bhgt <= dy + h) { /* a whole block */
                pend_block(ti, b, ~0ull, ct24);
                continue;
            }
            for (yy = y0 < dy ? dy : y0; yy < y0 + bhgt && yy < dy + h; yy++)
                for (xx = x0 < dx ? dx : x0; xx < x0 + bwid && xx < dx + w; xx++)
                    m |= 1ull << (kh1_gsmem_addr(psm, bp, bw, xx, yy) >> sh & 63);
            pend_block(ti, b, m, ct24);
        }
}

/* 2026-11-02 config.txt's shot=FIRST[,STEP[,COUNT]]: the display and 3D targets as PPMs (ux0:data/kh1/shot-N-K.ppm,
 * N the picture, K the KH1_RT_* kind), read once the GPU is done with them, to see a Vita's picture over FTP */
u32 kh1_vita_shot_first, kh1_vita_shot_step = 250, kh1_vita_shot_count = 1;
extern const char kh1_vita_dir[];
static void shot(void) {
    static const u8 kinds[2] = { KH1_RT_DISPLAY, KH1_RT_MAIN };
    static u32 taken;
    u32 k, y, x;
    /* the first picture at or after each due one (the Dive's every other picture draws nothing and skips this) */
    if (!kh1_vita_shot_first || taken >= kh1_vita_shot_count ||
        frames < kh1_vita_shot_first + taken * kh1_vita_shot_step)
        return;
    while (taken < kh1_vita_shot_count && frames >= kh1_vita_shot_first + taken * kh1_vita_shot_step) taken++;
    for (k = 0; k < 2; k++) {
        s32 i;
        for (i = KH1_CMD_TARGETS - 1; i >= 0; i--) {
            const Target *g = &tgt[i];
            char path[128], head[32];
            u8 *row;
            SceUID fd;
            if (!g->mem || !g->drawn || g->rt != kinds[k]) continue;
            snprintf(path, sizeof path, "%s/shot-%05u-%u.ppm", kh1_vita_dir, (unsigned)frames, (unsigned)kinds[k]);
            fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
            if (fd < 0) break;
            sceIoWrite(fd, head, (SceSize)snprintf(head, sizeof head, "P6\n%u %u\n255\n", (unsigned)g->w, (unsigned)g->h));
            row = (u8 *)malloc(g->w * 3);
            for (y = 0; row && y < g->h; y++) {
                const u8 *s = g->mem + y * g->stride * 4;
                for (x = 0; x < g->w; x++) row[x * 3] = s[x * 4], row[x * 3 + 1] = s[x * 4 + 1], row[x * 3 + 2] = s[x * 4 + 2];
                sceIoWrite(fd, row, g->w * 3);
            }
            free(row);
            sceIoClose(fd);
            kh1_vita_log("kh1-gxm: shot of picture %u: %s (target %d, %u x %u)\n", (unsigned)frames, path, (int)i,
                         (unsigned)g->w, (unsigned)g->h);
            break;
        }
    }
}

static void ps_look(const KH1CmdRec *r, u32 at, const Target *t) {
    const KH1GxmCall *b = &rec.call[at], *c;
    const KH1PipeKey *q = 0;
    const KH1GpuVert *v;
    int sx0 = 0, sy0 = 0, sx1 = (int)t->w, sy1 = (int)t->h;
    u32 j, k, vert = 0, cn[2] = { 0, 0 };
    f32 x0, y0, x1, y1;
    ps_la.on = 0;
    if (b->depth != KH1_DS_NONE || 0)
        return;
    for (j = at + 1; j < rec.n; j++) {
        c = &rec.call[j];
        if (c->op == KH1_GXM_DRAW)
            break;
        if (c->op == KH1_GXM_SET_PROGRAMS) {
            q = c->pipe < rec.npipe ? &rec.pipe[c->pipe] : 0;
            vert = c->vert;
        } else if (c->op == KH1_GXM_SET_REGION) {
            sx0 = c->sx0;
            sy0 = c->sy0;
            sx1 = c->sx1;
            sy1 = c->sy1;
        } else if (c->op == KH1_GXM_SET_TEXTURE) {
            if (c->src && c->src - 1u == b->tgt)
                return;
        } else if (c->op != KH1_GXM_SET_UNIFORMS && c->op != KH1_GXM_TEX_UPLOAD && c->op != KH1_GXM_PAL_FILL)
            return;
    }
    if (j >= rec.n || !q)
        return;
    c = &rec.call[j];
    if (q->blend || q->mask != 0xF || q->stencil || c->stencil || q->shader.fetch != 2 || q->shader.setup || q->shader.datm ||
        q->shader.discard || q->shader.atst || c->nmat || vert >= KH1_VERT_NAT || kh1_vertex_stride(vert) != 32 ||
        c->cls != KH1_PA_TRIANGLES || c->nv != 6 || (u64)c->v0 * 32 + 6 * 32 > r->vring.head)
        return;
    v = (const KH1GpuVert *)(const void *)(r->vring.base + r->vring.cur * r->vring.slot + (u64)c->v0 * 32);
    x0 = x1 = v[0].x;
    y0 = y1 = v[0].y;
    for (k = 0; k < 6; k++) {
        if (v[k].x < x0) x0 = v[k].x;
        if (v[k].x > x1) x1 = v[k].x;
        if (v[k].y < y0) y0 = v[k].y;
        if (v[k].y > y1) y1 = v[k].y;
        if (!(v[k].z >= 0.0f && v[k].z <= 1.0f))
            return;
    }
    if (!(x1 > x0 && y1 > y0))
        return;
    /* two triangles that make the rectangle: each has three of its corners, and the two lack opposite ones */
    for (k = 0; k < 6; k++) {
        u32 corner;
        if ((v[k].x != x0 && v[k].x != x1) || (v[k].y != y0 && v[k].y != y1))
            return;
        corner = (v[k].x == x1) | (u32)(v[k].y == y1) << 1;
        cn[k / 3] |= 1u << corner;
    }
    if ((cn[0] != 0xE && cn[0] != 0xD && cn[0] != 0xB && cn[0] != 0x7) || (cn[0] ^ cn[1]) != ((cn[0] ^ 0xF) | (cn[1] ^ 0xF)) ||
        ((cn[0] ^ 0xF) | (cn[1] ^ 0xF)) != 0x9 && ((cn[0] ^ 0xF) | (cn[1] ^ 0xF)) != 0x6)
        return;
    /* the pixels whose centres are inside by half a pixel or more, and inside the scissor rectangle and the target */
    ps_la.x0 = (int)x0 + 1;
    ps_la.y0 = (int)y0 + 1;
    ps_la.x1 = (int)x1 - 1;
    ps_la.y1 = (int)y1 - 1;
    if (x0 < 0.0f || y0 < 0.0f) {
        if (x0 < 0.0f) ps_la.x0 = 0;
        if (y0 < 0.0f) ps_la.y0 = 0;
    }
    if (ps_la.x0 < sx0) ps_la.x0 = sx0;
    if (ps_la.y0 < sy0) ps_la.y0 = sy0;
    if (ps_la.x1 > sx1) ps_la.x1 = sx1;
    if (ps_la.y1 > sy1) ps_la.y1 = sy1;
    if (ps_la.x1 > (int)t->w) ps_la.x1 = (int)t->w;
    if (ps_la.y1 > (int)t->h) ps_la.y1 = (int)t->h;
    if (ps_la.x0 < 0) ps_la.x0 = 0;
    if (ps_la.y0 < 0) ps_la.y0 = 0;
    ps_la.keep = (u32)q->shader.fbm[0] | (u32)q->shader.fbm[1] << 8 | (u32)q->shader.fbm[2] << 16 | (u32)q->shader.fbm[3] << 24;
    ps_la.ti = b->tgt;
    ps_la.on = ps_la.keep && ps_la.x0 < ps_la.x1 && ps_la.y0 < ps_la.y1;
}
void kh1_vita_gxm_frame(const KH1CmdRec *r) {
    const u8 *ub = r->uring.base + r->uring.cur * r->uring.slot;
    const u8 *vsrc = r->vring.base + r->vring.cur * r->vring.slot;
    const f32 *u = 0, *xf = 0;
    const KH1PipeKey *pk = 0;
    SceGxmFragmentProgram *fp = 0;
    FragShader *fs = 0;
    Target *cur = 0;
    SceGxmTexture t;
    int have_tex = 0, open = 0, bad_pipe = 0, zbound = 0; /* zbound: the scene's depth buffer is a GS one */
    u32 open_rt = 0, scene_draws = 0;
    u32 i, vi = 0, pal_rb_slot = ~0u;
    SceUInt64 t0;
    int ps_r[4] = { 0, 0, 0, 0 }, ps_rdone = 0;
    u32 ps_rnew = 0, ps_rkeep = 0, ps_skipped0 = 0;
#ifdef KH1_HOST
    {
        static u32 nf;
        if (++nf % 500 == 0)
            printf("kh1-gxm: pendsame=%d: frame %u: %u blocks kept (not written), %u written and held, %u forgotten; pendunder=%d: %u kept under a covering draw, "
                   "%u put under, %u paid, %u marked and read after their scene, %u with a marker pixel left; check: %u compared, %u differed (%u pixels)\n", kh1_vita_pendsame, nf,
                   kh1_vita_pendsame_kept, kh1_vita_pendsame_new, kh1_vita_pendsame_forgot, kh1_vita_pendunder,
                   kh1_vita_pendunder_kept, kh1_vita_pendunder_put, kh1_vita_pendunder_paid, kh1_vita_pendunder_marked,
                   kh1_vita_pendunder_left, kh1_vita_pendsame_checked, kh1_vita_pendsame_bad, kh1_vita_pendsame_bad_px);
        if (nf % 500 == 0)
            printf("kh1-gxm: upstamp=%d: frame %u: blocks left out by their id: hash %u, source key %u, store number %u; written "
                   "with another id: hash %u, source key %u, store number %u, none %u; check: %u left out compared with the kept "
                   "words, %u differed; %u written whose words were the kept ones; frame copies: %u blocks checked, %u with the "
                   "same id and other bytes (last %05x); ids taken: hash %u, source key %u, store number %u; %u flushes took %u us in all, "
                   "%u us of it writing %u blocks\n",
                   kh1_vita_upstamp, nf, kh1_vita_upstamp_hit[1], kh1_vita_upstamp_hit[2], kh1_vita_upstamp_hit[3],
                   kh1_vita_upstamp_miss[1], kh1_vita_upstamp_miss[2], kh1_vita_upstamp_miss[3], kh1_vita_upstamp_miss[0],
                   kh1_vita_upstamp_checked, kh1_vita_upstamp_bad, kh1_vita_upstamp_missed, kh1_gsmem_idchk_n,
                   kh1_gsmem_idchk_bad, kh1_gsmem_idchk_bad_b, kh1_gsmem_id_kind[1], kh1_gsmem_id_kind[2], kh1_gsmem_id_kind[3],
                   kh1_vita_pend_all_n, kh1_vita_pend_all_us, kh1_vita_pend_us, kh1_vita_pend_full);
        if (nf % 500 == 0) fflush(0); /* (every stream: stdout is the Vita SDK header's here) */
    }
#endif
    if (!ready) return;
    { /* #203 (as vitagl.c's #195): the readers switched between GS memory's frame copy and the live model (pipes.c gave
       * the copies up or took them up again).  upstamp's held blocks were not followed while the live model was read
       * (ps_store and ps_test need the copy's block ids), so the targets may no longer hold what they name: none held */
        static int ps_snap = -1;
        if (kh1_pipes_snap != ps_snap) {
            if (ps_snap >= 0)
                for (i = 0; i < KH1_CMD_TARGETS; i++)
                    ps_reset(i);
            ps_snap = kh1_pipes_snap;
        }
    }
    t0 = sceKernelGetProcessTimeWide();
    kh1_gxm_frame(&rec, r);
    kh1_vita_us_part[0] += (u32)(sceKernelGetProcessTimeWide() - t0);
    if (!rec.n && kh1_vita_present_direct) { /* 2026-10-31: a frame with no calls (the Dive's every other one) waits for */
        frames++;                           /* nothing: the next frame's start waits for the GPU before it writes */
        kh1_vita_us_gpu += (u32)(sceKernelGetProcessTimeWide() - t0);
        return;
    }
    finish_at(0); /* the last frame's scenes are done with the rings, the caches' GPU copies and the targets */
    tcopy_used = tcopy_n = 0; /* (2026-11-15, regmap on the host: the frame's mapped copies) */
    shot();
    { /* 2026-11-02 (natdraw.h natvb): and with the cached runs' entries the frames before this one drew */
        static u32 vb_prev;
        if (vb_prev) kh1_natvb_publish(vb_prev);
        if (r->xseq) vb_prev = r->xseq;
    }
    put_tex_at = put_vtx_at = 0; /* 2026-11-01: and with put_fill's staging */
    {
        SceUInt64 t1 = sceKernelGetProcessTimeWide();
        /* 2026-11-14: vitagl.c's pendlazy here too (KH1_HOST_PENDLAZY=1; 0, the default, the flush as before), so the
         * host's picture checks reach pendunder: with the flush no block is still pending at a scene's begin */
        if (!kh1_vita_pendlazy) pend_flush(0); /* the last frame's uploads its scenes did not need (GS memory as this frame left it) */
        kh1_vita_pend_us_start += (u32)(sceKernelGetProcessTimeWide() - t1);
    }
    if (r->vring.head > vbuf_bytes) {
        char d[64];
        snprintf(d, sizeof d, "%u bytes, room for %u", (u32)r->vring.head, (u32)vbuf_bytes);
        skip(W_RING, d);
        return;
    }
    loose_frame++;
    gxm_frame_no++;
    if (frames % 600 == 0 && skipped) {
        static u32 last;
        if (skipped != last) {
            u32 w;
            char b[512];
            u32 n = 0;
            for (w = 0; w < W_N; w++)
                if (why[w] && n < sizeof b - 64) n += (u32)snprintf(b + n, sizeof b - n, " %u %s;", why[w], why_s[w]);
            b[n] = 0;
            kh1_vita_log("kh1-gxm: skipped so far:%s\n", b);
            for (w = 0; w < 8 && texskip[w].n; w++)
                kh1_vita_log("kh1-gxm:   no texture, %u: %s\n", texskip[w].n, texskip[w].ex);
            last = skipped;
        }
    }
    {
        SceUInt64 t1 = sceKernelGetProcessTimeWide();
        memcpy(vbuf, vsrc, r->vring.head);
        kh1_vita_us_part[1] += (u32)(sceKernelGetProcessTimeWide() - t1);
    }
    memset(&t, 0, sizeof t);
    for (i = 0; i < rec.n; i++) {
        const KH1GxmCall *c = &rec.call[i];
        kh1_gxm_cur_call = i; /* 2026-11-14: the call a draw comes from, for the stand-in's per-draw pixel lines */
        const KH1Cmd *k = c->cmd < r->ncmd ? &r->cmd[c->cmd] : 0;
        SceUInt64 t1 = sceKernelGetProcessTimeWide();
        u32 part = c->op == KH1_GXM_BEGIN_SCENE || c->op == KH1_GXM_END_SCENE ? 2
                   : c->op == KH1_GXM_DRAW || c->op == KH1_GXM_SET_PROGRAMS || c->op == KH1_GXM_SET_TEXTURE ? 3 : 4;
        switch (c->op) {
        case KH1_GXM_BEGIN_SCENE: {
            Depth *z;
            u32 j, dstore = 0;
            kh1_gxm_in_keep = c->keep;
            cur = c->tgt < KH1_CMD_TARGETS ? target(c->tgt, c->rt, c->w, c->h) : 0;
            if (cur && c->alias) cur->rt = KH1_RT_COUNT; /* 2026-11-16 (cmdbuf.h shcopy): a copy of the slot, not found by its kind */
            if (cur && c->keep) { /* 2026-11-14 (gxmrec.h bgkeep): the kept background's own target, not found by its kind */
                cur->rt = KH1_RT_COUNT;
                rec.keep.made = 1;
            }
            if (!cur) {
                char d[256];
                snprintf(d, sizeof d, "target %u (rt %u) %u x %u: %s; %u KiB of CDRAM free (largest %u), %u of LPDDR",
                         c->tgt, c->rt, c->w, c->h, rt_why, heap_free_bytes(&vram) >> 10, heap_largest(&vram) >> 10,
                         heap_free_bytes(&tram) >> 10);
                skip(W_TARGET, d);
                break;
            }
            for (j = i + 1; j < rec.n && rec.call[j].op != KH1_GXM_END_SCENE; j++) ;
            if (j < rec.n) dstore = rec.call[j].dstore != KH1_STORE_DISCARD;
            /* session 137v: a scene that neither loads nor stores its depth (its draws do not test it, or only
             * against what they wrote) runs on the spare buffer, so the GS one's memory is not touched at all
             * (Dive's floor, drawn in the scene after one such, flickered in Vita3K) */
            z = depth_of(c->depth != KH1_DS_NONE && c->dload != KH1_LOAD_LOAD && !dstore ? KH1_DS_NONE : c->depth, c->w, c->h);
            if (!z) {
                char d[256];
                snprintf(d, sizeof d, "depth %u %u x %u; %u KiB of CDRAM free (largest %u), %u of LPDDR", c->depth, c->w,
                         c->h, heap_free_bytes(&vram) >> 10, heap_largest(&vram) >> 10, heap_free_bytes(&tram) >> 10);
                skip(W_DEPTH, d);
                cur = 0;
                break;
            }
            {   /* the pending uploads into this target, and into those its draws sample */
                u32 need = cur->pend ? 1u << c->tgt : 0; /* the targets that need theirs written */
                for (j = i + 1; j < rec.n && rec.call[j].op != KH1_GXM_END_SCENE; j++)
                    if (rec.call[j].op == KH1_GXM_SET_TEXTURE && rec.call[j].src && rec.call[j].src <= KH1_CMD_TARGETS &&
                        tgt[rec.call[j].src - 1].pend)
                        need |= 1u << (rec.call[j].src - 1);
                pend_scene_tgt = c->tgt;
                put.nv = 0;
                ps_owed_n = 0;
                if (need >> c->tgt & 1 && PS_ON && kh1_vita_pendunder && ps_nu[c->tgt]) ps_look(r, i, cur);
                /* (2026-11-15: not on a frame the host's stand-in does not rasterise: put_draw's quads would never reach the
                 * target's memory there while the blocks stop being pending and, with upstamp or pendsame, count as held:
                 * the CPU writes them then, as it does when the target's scene is done.  The frame-3019 3D hash of the
                 * first upstamp runs differed on / off by exactly that) */
                if (need >> c->tgt & 1 && kh1_vita_pendgpu && kh1_gxm_mock_raster && !scene_done(cur->used) && put_fill(cur))
                    need &= ~(1u << c->tgt); /* 2026-11-01: the GPU writes them, first in the scene (put_draw) */
                if (need) { /* (with pendlazy only the scene's targets, as vitagl.c: the others' blocks stay pending) */
                    if (kh1_vita_pendlazy) pend_flush_sel(need, 1);
                    else pend_flush(0);
                }
                ps_la.on = 0;
                pend_scene_tgt = ~0u;
            }
            sceGxmDepthStencilSurfaceSetForceLoadMode(&z->surf, c->depth != KH1_DS_NONE && c->dload == KH1_LOAD_LOAD
                                                      ? SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED : SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
            sceGxmDepthStencilSurfaceSetForceStoreMode(&z->surf, c->depth != KH1_DS_NONE && dstore
                                                       ? SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED : SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
            {
                int err = sceGxmBeginScene(ctx, 0, cur->gxrt, 0, 0, 0, &cur->surf, &z->surf);
                if (err < 0) {
                    char d[64];
                    snprintf(d, sizeof d, "0x%08x, target %u %u x %u", (u32)err, c->tgt, c->w, c->h);
                    skip(W_SCENE, d);
                    cur = 0;
                    break;
                }
            }
            open = 1;
            open_rt = c->rt;
            scene_draws = draws;
            zbound = c->depth != KH1_DS_NONE;
            scenes++;
            cur->drawn = 1;
            cur->used = ++scene_no;
            if (c->rt == KH1_RT_DISPLAY) display = c->tgt;
            /* target pixels to the window: the vertex shader's u_xf maps x to 2x / w - 1 (y down), z as is */
            sceGxmSetViewport(ctx, cur->w * 0.5f, cur->w * 0.5f, cur->h * 0.5f, cur->h * 0.5f, 0.0f, 1.0f);
            sceGxmSetCullMode(ctx, SCE_GXM_CULL_NONE);
            sceGxmSetTwoSidedEnable(ctx, SCE_GXM_TWO_SIDED_DISABLED);
            sceGxmSetFrontPointLineWidth(ctx, 1);
            sceGxmSetRegionClip(ctx, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, cur->w - 1, cur->h - 1);
            ps_r[0] = ps_r[1] = 0;
            ps_r[2] = (int)cur->w;
            ps_r[3] = (int)cur->h;
            ps_rdone = 0;
            put_draw(); /* 2026-11-01: the pending uploads put_fill took, before the scene's own draws */
            xf = (const f32 *)(ub + c->uoff);
            pk = 0;
            fp = 0;
            have_tex = 0;
            break;
        }
        case KH1_GXM_END_SCENE:
            if (open) {
                SceGxmNotification fn = scene_note();
                gt_submit(scene_no, cur ? c->rt : KH1_GT_KINDS - 1, draws - scene_draws);
                sceGxmEndScene(ctx, 0, &fn);
            }
            open = 0;
            if (ps_mark_n) ps_mark_check();
            cur = 0;
            break;
        case KH1_GXM_TEX_UPLOAD:
            tex_upload(c->slot, c->tex0_lo, c->tex0_hi);
            break;
        case KH1_GXM_PAL_FILL:
            if (c->slot >= 0 && c->slot < KH1_PALCACHE_SLOTS && kh1_pipes_frame_pal(c->slot))
                memcpy(pal[c->slot], kh1_pipes_frame_pal(c->slot), 1024);
            break;
        case KH1_GXM_PAL_READBACK: { /* the CLUT pass's 16 x 16 pixels as a palette: entries 8-15 / 16-23 of each 32 swapped */
            Target *s = c->src && c->src <= KH1_CMD_TARGETS ? &tgt[c->src - 1] : 0;
            u32 e, *o = (u32 *)pal_rb;
            if (!s || !s->mem) break;
            pend_flush(s);
            wait_scene(s->used, 2); /* session 151: the scene that drew it, not all of the frame's so far */
            for (e = 0; e < 256; e++) {
                u32 p = (e & 0xE7) | (e & 8) << 1 | (e & 0x10) >> 1, g;
                g = (p >> 4) < s->h && (p & 15) < s->w ? ((u32 *)s->mem)[(p >> 4) * s->stride + (p & 15)] : 0;
                o[e] = (g & 0xFFFFFF) | kh1_blend_load_alpha(g >> 24) << 24;
            }
            pal_rb_slot = (u32)c->slot;
            break;
        }
        case KH1_GXM_TARGET_UPLOAD: {
            Target *d = c->tgt && c->tgt <= KH1_CMD_TARGETS ? &tgt[c->tgt - 1] : 0;
            if (!d || !d->mem || !k) break;
            pend_add(d, r->tgt[c->tgt - 1], &k->x, c->dx, c->dy, c->w, c->h);
            break;
        }
        case KH1_GXM_BLIT: { /* target to target (GS memory on either side keeps the CPU model's bytes) */
            Target *s = c->src && c->src <= KH1_CMD_TARGETS ? &tgt[c->src - 1] : 0;
            Target *d = c->tgt && c->tgt <= KH1_CMD_TARGETS ? &tgt[c->tgt - 1] : 0;
            u32 y, w, sx, sy;
            if (!d || !d->mem || !k) break;
            if (!s || !s->mem) { pend_add(d, r->tgt[c->tgt - 1], &k->x, c->dx, c->dy, c->w, c->h); break; }
            pend_flush(0);
            wait_scene(s->used > d->used ? s->used : d->used, 3); /* session 151 */
            ps_reset((u32)(d - tgt));
            sx = k->x.sx;
            sy = k->x.sy;
            for (y = 0; y < c->h; y++) {
                if (sy + y >= s->h || c->dy + y >= d->h || sx >= s->w || c->dx >= d->w) continue;
                w = c->w;
                if (sx + w > s->w) w = s->w - sx;
                if (c->dx + w > d->w) w = d->w - c->dx;
                memmove((u32 *)d->mem + (c->dy + y) * d->stride + c->dx, (u32 *)s->mem + (sy + y) * s->stride + sx, w * 4);
            }
            break;
        }
        case KH1_GXM_SET_PROGRAMS:
            pk = c->pipe < rec.npipe ? &rec.pipe[c->pipe] : 0;
            vi = c->vert;
            fp = pk && vi < KH1_VERT_VARIANTS ? prog_of(pk, vi, &fs) : 0;
            bad_pipe = !fp;
            if (fp) {
                sceGxmSetVertexProgram(ctx, vert[vi].vp);
                sceGxmSetFragmentProgram(ctx, fp);
                sceGxmSetFrontDepthFunc(ctx, !zbound || pk->ztest == KH1_ZTST_ALWAYS ? SCE_GXM_DEPTH_FUNC_ALWAYS
                                        : pk->ztest == KH1_ZTST_GEQUAL ? SCE_GXM_DEPTH_FUNC_GREATER_EQUAL
                                        : pk->ztest == KH1_ZTST_GREATER ? SCE_GXM_DEPTH_FUNC_GREATER : SCE_GXM_DEPTH_FUNC_NEVER);
                sceGxmSetFrontDepthWriteEnable(ctx, zbound && pk->zwrite ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED);
            }
            break;
        case KH1_GXM_SET_TEXTURE: {
            u32 w = 1u << (c->tex0_lo >> 26 & 15), h = 1u << ((c->tex0_lo >> 30 | c->tex0_hi << 2) & 15);
            const KH1Sampler *sm = k ? &k->d->sampler : 0;
            have_tex = 0;
            if (c->src) { /* a target's own pixels, read in place */
                Target *s = c->src <= KH1_CMD_TARGETS ? &tgt[c->src - 1] : 0;
                if (!s || !s->mem || s == cur) { /* feedback: the scene's own target (not sampled) */
                    snprintf(tex_why, sizeof tex_why, "target %u as a texture: %s", c->src,
                             !s || !s->mem ? "not made" : "the scene's own target");
                    break;
                }
                s->used = scene_no;
                if (c->wtex && s->w <= s->stride) w = s->w; /* wide screen: its whole width, as cmdbuf.c took its s */
                if (c->wtex == 2) h = s->h; /* bgkeep's copy: the whole target, t over its own height */
                if (sceGxmTextureInitLinearStrided(&t, s->mem, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, w, h, s->stride * 4) < 0) {
                    snprintf(tex_why, sizeof tex_why, "target %u as a %u x %u texture (stride %u): refused", c->src, w, h,
                             s->stride);
                    break;
                }
            } else {
                const TexMem *m = c->slot >= 0 && c->slot < KH1_TEXCACHE_SLOTS ? &tex[c->slot] : tex_loose(c->tex0_lo, c->tex0_hi);
                u32 fmt;
                if (!m || !m->mem || m->lo != c->tex0_lo || m->w != w || m->h != h) {
                    snprintf(tex_why, sizeof tex_why, "tex0 %08x%08x %u x %u (slot %d): %s", c->tex0_hi, c->tex0_lo, w, h,
                             c->slot, !m ? loose_why : !m->mem ? "not uploaded" : "the slot holds another");
                    break;
                }
                fmt = kh1_texfmt_of(m->psm);
                if (sceGxmTextureInitLinear(&t, sm && (sm->u.tile || sm->v.tile) ? tcopy_of(m->mem, m->psm, w, h, sm) : m->mem,
                                            tex_format(fmt), w, h, 0) < 0) {
                    snprintf(tex_why, sizeof tex_why, "tex0 %08x%08x %u x %u psm %02x: sceGxmTextureInitLinear refused",
                             c->tex0_hi, c->tex0_lo, w, h, m->psm);
                    break;
                }
                if (fmt == KH1_TEXFMT_P8 || fmt == KH1_TEXFMT_P4) {
                    void *pp = c->pslot >= 0 && (u32)c->pslot == pal_rb_slot ? pal_rb
                               : c->pslot >= 0 && c->pslot < KH1_PALCACHE_SLOTS ? pal[c->pslot] : 0;
                    if (!pp) {
                        snprintf(tex_why, sizeof tex_why, "tex0 %08x%08x: no palette (slot %d)", c->tex0_hi, c->tex0_lo,
                                 c->pslot);
                        break;
                    }
                    sceGxmTextureSetPalette(&t, pp);
                }
            }
            if (sm) {
                SceGxmTextureFilter f = sm->linear ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT;
                sceGxmTextureSetMinFilter(&t, f);
                sceGxmTextureSetMagFilter(&t, f);
                sceGxmTextureSetUAddrMode(&t, sm->u.addr == KH1_ADDR_CLAMP ? SCE_GXM_TEXTURE_ADDR_CLAMP : SCE_GXM_TEXTURE_ADDR_REPEAT);
                sceGxmTextureSetVAddrMode(&t, sm->v.addr == KH1_ADDR_CLAMP ? SCE_GXM_TEXTURE_ADDR_CLAMP : SCE_GXM_TEXTURE_ADDR_REPEAT);
            }
            have_tex = 1;
            break;
        }
        case KH1_GXM_SET_REGION:
            if (cur && c->sx1 > c->sx0 && c->sy1 > c->sy0)
                sceGxmSetRegionClip(ctx, SCE_GXM_REGION_CLIP_OUTSIDE, (u32)c->sx0, (u32)c->sy0, (u32)c->sx1 - 1, (u32)c->sy1 - 1);
            if (cur && c->sx1 > c->sx0 && c->sy1 > c->sy0) {
                ps_r[0] = c->sx0;
                ps_r[1] = c->sy0;
                ps_r[2] = c->sx1;
                ps_r[3] = c->sy1;
                ps_rdone = 0;
            }
            break;
        case KH1_GXM_SET_UNIFORMS:
            u = (const f32 *)(ub + c->uoff);
            break;
        case KH1_GXM_DRAW: {
            static const SceGxmPrimitiveType prim[4] = { SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_PRIMITIVE_POINTS,
                                                         SCE_GXM_PRIMITIVE_LINES, SCE_GXM_PRIMITIVE_TRIANGLES };
            u32 per = c->cls == KH1_PA_TRIANGLES ? 3 : c->cls == KH1_PA_LINES ? 2 : 1, left = c->nv;
            /* 2026-11-01: a skinned native draw's (vertex.h KH1GpuVertSk) vertices are bigger, from v0 x 32 bytes */
            u32 vstride = vi < KH1_VERT_VARIANTS ? kh1_vertex_stride(vi) : KH1_VTX_STRIDE; /* (2026-11-07: four-bone, 88) */
            u64 vat = (u64)c->v0 * 32;
            void *vb, *fb;
            ps_skipped0 = skipped;
            if (cur && kh1_vita_pendsame != 3 && kh1_vita_upstamp != 3 && ps_nok[cur - tgt]) { /* pendsame, upstamp, pendunder */
                u32 keep = pk && !pk->blend && pk->shader.fetch == 2 && !pk->shader.setup && !c->stencil && !pk->stencil
                               ? (u32)pk->shader.fbm[0] | (u32)pk->shader.fbm[1] << 8 | (u32)pk->shader.fbm[2] << 16 |
                                     (u32)pk->shader.fbm[3] << 24 : 0;
                if (!ps_rdone || ps_rnew != kh1_vita_pendsame_new || ps_rkeep != keep) {
                    ps_forget_rect((u32)(cur - tgt), cur, ps_r[0], ps_r[1], ps_r[2], ps_r[3], keep);
                    ps_rdone = 1;
                    ps_rnew = kh1_vita_pendsame_new;
                    ps_rkeep = keep;
                }
            }
            if (!cur) { skip(W_NOSCENE, 0); break; }
            if (bad_pipe || !pk || !fp) { skip(W_PIPE, pk ? pipe_why : "no pipeline set"); break; }
            if (pk->shader.tex && pk->shader.setup != 2 && !have_tex) { skip(W_TEX, tex_why); break; }
            if (c->keep) { /* bgkeep's copy: its six vertices go past the frame's own in the ring's copy */
                if (left != 6 || vstride != 32 || vat < r->vring.head || vat + sizeof rec.keep.v > vbuf_bytes) { skip(W_RANGE, 0); break; }
                memcpy(vbuf + vat, rec.keep.v, sizeof rec.keep.v);
            } else
            if (!(k && k->xv) && vat + (u64)left * vstride > r->vring.head) { skip(W_RANGE, 0); break; }
            /* 2026-11-11: a joined draw's 32-bit indices: in the ring from v0 (xi32 1), or kept in natjc's memory at xoff
             * (xi32 2, cmdbuf.c natjc / natbjk; vitagl.c reads them there too) */
            if (k && k->xi32 == 1 && vat + (u64)left * 4 > r->vring.head) { skip(W_RANGE, 0); break; }
            if (k && k->xi32 == 2 && (!kh1_natjc_mem || (u64)k->xoff + (u64)left * 4 > kh1_natjc_bytes)) { skip(W_RANGE, 0); break; }
            if (!u || !xf || c->cls == KH1_PA_NONE) { skip(W_STATE, 0); break; }
            if ((c->nmat != 0) != (vi >= KH1_VERT_NAT) || (c->nmat && !vert[vi].u_m)) { skip(W_STATE, 0); break; }
            if (pk->shader.tex && fs->tex >= 0) sceGxmSetFragmentTexture(ctx, (u32)fs->tex, &t);
            stencil(c->stencil);
            if (c->nmat) /* natdraw.h: the GS's screen is the window's (y down), so CCW in it is CCW here */
                sceGxmSetCullMode(ctx, c->cull == KH1_NAT_CULL_CCW ? SCE_GXM_CULL_CCW : c->cull == KH1_NAT_CULL_CW ? SCE_GXM_CULL_CW
                                       : SCE_GXM_CULL_NONE);
            if (k && k->xv) { /* 2026-11-02 (natvb): a cached run, indexed, from natvb's GPU memory */
                if (k->xi32) { /* 2026-11-03: joined runs' 32-bit indices need 32-bit fetching; bound before the uniform
                                * reserve, which is the bound program's */
                    if (!vert[vi].vp32) { skip(W_STATE, "no 32-bit index program"); break; }
                    sceGxmSetVertexProgram(ctx, vert[vi].vp32);
                }
                sceGxmReserveVertexDefaultUniformBuffer(ctx, &vb);
                if (vert[vi].u_xf) sceGxmSetUniformDataF(vb, vert[vi].u_xf, 0, 4, xf);
                /* 2026-11-02 (natvbjoin): u_m[mlo ..], the entry's home on (cmdbuf.h KH1Cmd.mlo) */
                sceGxmSetUniformDataF(vb, vert[vi].u_m, k->mlo * 16u, (c->nmat - k->mlo) * 16u, (const f32 *)(ub + c->moff));
                sceGxmReserveFragmentDefaultUniformBuffer(ctx, &fb);
                {
                    u32 q;
                    for (q = 0; q < 4; q++)
                        if (fs->u[q]) sceGxmSetUniformDataF(fb, fs->u[q], 0, 4, u + q * 4);
                    if (fs->u[4]) sceGxmSetUniformDataF(fb, fs->u[4], 0, 4, xf);
                }
                sceGxmSetVertexStream(ctx, 0, k->xv);
                if (k->xi32 && kh1_cmd_natvbcheck && !k->skin) { /* (2026-11-07: KH1GpuVert only) */ /* 2026-11-03: each index's vertex against the matrices the draw sets */
                    const u32 *ix = (const u32 *)(const void *)(k->xi32 == 2 ? kh1_natjc_mem + k->xoff : vbuf + vat);
                    const f32 *mm = (const f32 *)(const void *)(ub + c->moff);
                    u32 q, bad = 0, why = 0, at = 0, mi = 0;
                    for (q = 0; q < left; q++) {
                        u32 w = 0, e;
                        if (ix[q] >= kh1_natvb_bytes / 32u) { w = 1; mi = 0; }
                        else {
                            mi = ((const KH1GpuVert *)k->xv)[ix[q]].pad[0] & 0x7F;
                            if (mi < k->mlo || mi >= c->nmat) w = 2;
                            else {
                                const f32 *m = mm + (mi - k->mlo) * 16;
                                for (e = 0; e < 16 && m[e] == 0.0f; e++) ;
                                if (e == 16) w = 3;
                            }
                        }
                        if (w && !bad++) { why = w; at = q; }
                    }
                    if (bad) {
                        static u32 said;
                        kh1_cmd_natvb_gxmbad += bad;
                        if (said++ < 12)
                            kh1_vita_log("kh1-natvbcheck: joined draw, %u of %u indices bad (first at %u: %s, index %u, "
                                         "matrix %u; mlo %u, nmat %u)\n", bad, left, at,
                                         why == 1 ? "past natvb's memory" : why == 2 ? "matrix outside the draw's" : "zeroed matrix",
                                         ix[at], mi, k->mlo, c->nmat);
                    }
                }
                if (k->xi32) { /* 2026-11-02 (natvbjoin): joined cached runs, 32-bit indices into natvb's memory, in the ring */
                    sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U32,
                               k->xi32 == 2 ? (const void *)(kh1_natjc_mem + k->xoff) : (const void *)(vbuf + vat), left);
                    sceGxmSetVertexProgram(ctx, vert[vi].vp);
                } else
                    sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, k->xi, left);
                left = 0;
                kh1_vita_natvb_draws++;
            }
            while (left) {
                u32 n = left > MAX_INDEX ? MAX_INDEX / per * per : left;
                sceGxmReserveVertexDefaultUniformBuffer(ctx, &vb);
                if (vert[vi].u_xf) sceGxmSetUniformDataF(vb, vert[vi].u_xf, 0, 4, xf);
                if (c->nmat) {
                    u32 lo = k ? k->mlo : 0; /* (a cached run copied into the ring for the wide view keeps its home) */
                    sceGxmSetUniformDataF(vb, vert[vi].u_m, lo * 16u, (c->nmat - lo) * 16u, (const f32 *)(ub + c->moff));
                }
                sceGxmReserveFragmentDefaultUniformBuffer(ctx, &fb);
                {
                    u32 q;
                    for (q = 0; q < 4; q++)
                        if (fs->u[q]) sceGxmSetUniformDataF(fb, fs->u[q], 0, 4, u + q * 4);
                    if (fs->u[4]) sceGxmSetUniformDataF(fb, fs->u[4], 0, 4, xf);
                }
                sceGxmSetVertexStream(ctx, 0, vbuf + vat);
                sceGxmDraw(ctx, prim[c->cls & 3], SCE_GXM_INDEX_FORMAT_U16, index_buf, n);
                vat += (u64)n * vstride;
                left -= n;
            }
            if (c->nmat) sceGxmSetCullMode(ctx, SCE_GXM_CULL_NONE);
            draws++;
            break;
        }
        }
        if (ps_owed_n && c->op == KH1_GXM_DRAW) { /* pendunder: the draw the blocks were left out for */
            if (skipped == ps_skipped0) ps_owed_n = 0;
            else ps_pay();
        }
        kh1_vita_us_part[part] += (u32)(sceKernelGetProcessTimeWide() - t1);
    }
    if (open) {
        SceGxmNotification fn = scene_note();
        gt_submit(scene_no, open_rt, draws - scene_draws);
        sceGxmEndScene(ctx, 0, &fn);
    }
    if (display >= 0 && tgt[display].pend) pend_flush(&tgt[display]); /* the present reads it; the rest wait for
                                                                      * the next frame's start */
    frames++;
    kh1_vita_us_gpu += (u32)(sceKernelGetProcessTimeWide() - t0);
}

/* session 136: the display target copied (by the GPU, after the frame's scenes) into its own surface at a
 * frame copy, so the present shows a whole picture; until the first one the display target itself.
 *
 * 2026-10-31 (vita-build.md "The GPU's work in the Dive"): with present=1 (config.txt, the default) there is no
 * copy.  The picture is presented once, right after the frame copy's frame, from the display target itself: the
 * GPU runs the scenes in the order they are sent, so the present reads the display target as that frame left it,
 * before the next frame's scenes draw it again (and a CPU write into it waits for the next frame's start, which
 * waits for the GPU).  The frames between copies present nothing (the screen keeps the last picture), so the
 * Dive's empty frame no longer costs a full-screen clear and present, and a picture no longer costs the copy:
 * ~0.3 M fragments and 2.4 MB of tile traffic for the copy, ~1 M fragments and 4 MB for each skipped present.
 * present=0 is the copy as before. */
int kh1_vita_present_direct = 1;
static int fresh; /* present=1: a picture since the last present */
static Target shown_tgt;
static f32 *latch_v; /* the copy's quad (LPDDR) */
static int latched; /* 1 the copy holds a picture, 2 the display target does (present=1) */
int kh1_vita_gxm_fresh(void) { return !latched || fresh; }
void kh1_vita_gxm_latch(void) {
    Target *d = display >= 0 ? &tgt[display] : 0, *s = &shown_tgt;
    SceGxmTexture t;
    if (!ready || !d || !d->mem) return;
    if (kh1_vita_present_direct) {
        latched = 2;
        fresh = 1;
        return;
    }
    if (!latch_v) return;
    if (!s->mem || s->w != d->w || s->h != d->h) {
        if (s->mem) heap_free(s->heap, s->mem, s->bytes);
        memset(s, 0, sizeof *s);
        s->w = d->w;
        s->h = d->h;
        s->stride = d->stride;
        s->bytes = s->stride * 4 * s->h;
        s->mem = (u8 *)surface_alloc(s->bytes, &s->heap);
        if (!s->mem) return;
        if (sceGxmColorSurfaceInit(&s->surf, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                   SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, s->w, s->h,
                                   s->stride, s->mem) < 0) {
            heap_free(s->heap, s->mem, s->bytes);
            s->mem = 0;
            return;
        }
    }
    if (!(s->gxrt = rt_of(s->w, s->h))) return;
    {   /* clip y -1 is row 0 under the frame's viewport (y down); texel centres line up, point sampled */
        f32 u1 = (f32)d->w / (f32)d->stride;
        f32 q[16] = { -1, -1, 0, 0, 1, -1, u1, 0, -1, 1, 0, 1, 1, 1, u1, 1 };
        memcpy(latch_v, q, sizeof q);
    }
    if (sceGxmBeginScene(ctx, 0, s->gxrt, 0, 0, 0, &s->surf, 0) < 0) return;
    sceGxmTextureInitLinearStrided(&t, d->mem, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, d->stride, d->h, d->stride * 4);
    sceGxmTextureSetMinFilter(&t, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&t, SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmSetViewport(ctx, (f32)s->w * 0.5f, (f32)s->w * 0.5f, (f32)s->h * 0.5f, (f32)s->h * 0.5f, 0.0f, 1.0f);
    sceGxmSetRegionClip(ctx, SCE_GXM_REGION_CLIP_NONE, 0, 0, s->w - 1, s->h - 1);
    sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_DISABLED);
    stencil(0);
    sceGxmSetVertexProgram(ctx, pv);
    sceGxmSetFragmentProgram(ctx, pf);
    sceGxmSetFragmentTexture(ctx, 0, &t);
    sceGxmSetVertexStream(ctx, 0, latch_v);
    sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, index_buf, 4);
    sceGxmEndScene(ctx, 0, 0);
    latched = 1;
}

/* the display target into vita2d's open scene: the 4:3 picture over the canvas's rectangle (screen pixels) */
int kh1_vita_gxm_present(f32 x, f32 y, f32 w, f32 h) {
    Target *d = latched == 1 ? &shown_tgt : display >= 0 ? &tgt[display] : 0;
    SceGxmTexture t;
    f32 *v;
    if (!ready || !d || !d->mem) return 0;
    fresh = 0;
    v = (f32 *)vita2d_pool_memalign(4 * 16, 16);
    if (!v) return 0;
    {   /* screen pixels to clip space under GXM's default viewport (y up), the texture's rows 0 .. h */
        f32 x0 = x / 480.0f - 1.0f, x1 = (x + w) / 480.0f - 1.0f, y0 = 1.0f - y / 272.0f, y1 = 1.0f - (y + h) / 272.0f;
        f32 u1 = (f32)d->w / (f32)d->stride, v1 = 1.0f;
        f32 q[16] = { x0, y0, 0, 0, x1, y0, u1, 0, x0, y1, 0, v1, x1, y1, u1, v1 };
        memcpy(v, q, sizeof q);
    }
    sceGxmTextureInitLinearStrided(&t, d->mem, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, d->stride, d->h, d->stride * 4);
    sceGxmTextureSetMinFilter(&t, SCE_GXM_TEXTURE_FILTER_LINEAR);
    sceGxmTextureSetMagFilter(&t, SCE_GXM_TEXTURE_FILTER_LINEAR);
    sceGxmTextureSetUAddrMode(&t, SCE_GXM_TEXTURE_ADDR_CLAMP);
    sceGxmTextureSetVAddrMode(&t, SCE_GXM_TEXTURE_ADDR_CLAMP);
    sceGxmSetViewport(ctx, 480.0f, 480.0f, 272.0f, -272.0f, 0.5f, 0.5f);
    sceGxmSetRegionClip(ctx, SCE_GXM_REGION_CLIP_NONE, 0, 0, 959, 543);
    sceGxmSetFrontDepthFunc(ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
    sceGxmSetFrontDepthWriteEnable(ctx, SCE_GXM_DEPTH_WRITE_DISABLED);
    stencil(0);
    sceGxmSetVertexProgram(ctx, pv);
    sceGxmSetFragmentProgram(ctx, pf);
    sceGxmSetFragmentTexture(ctx, 0, &t);
    sceGxmSetVertexStream(ctx, 0, v);
    sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, index_buf, 4);
    return 1;
}

int kh1_vita_gxm_ready(void) { return ready; }

/* a target's pixels for a check (tools/vita/gxmcheck.sh): the last one of port kind rt, its size and stride */
const void *kh1_vita_gxm_target(u32 rt, u32 *w, u32 *h, u32 *stride) {
    s32 i;
    for (i = KH1_CMD_TARGETS - 1; i >= 0; i--)
        if (tgt[i].mem && tgt[i].drawn && tgt[i].rt == rt) {
            *w = tgt[i].w;
            *h = tgt[i].h;
            *stride = tgt[i].stride;
            return tgt[i].mem;
        }
    return 0;
}

void kh1_vita_gxm_stats(u32 *f, u32 *d, u32 *s, u32 *sc) {
    *f = frames;
    *d = draws;
    *s = skipped;
    *sc = scenes;
}

/* config.txt's shadertest=1 (session 137v): which part of the REGION_REPEAT shader that stops SceShaccCg
 * ("fatal internal error") does it.  The failing key and its neighbours (each field put back one at a time),
 * then the failing text with each body line left out in turn: a line whose removal compiles is one the
 * failure needs.  Each result goes to the log as "kh1-gxm: shadertest ..." */
int kh1_vita_shadertest;
static int test_compile(const char *t, u32 len) {
    u32 size = len;
    SceGxmProgram *c = shark_compile_shader_extended(t, &size, SHARK_FRAGMENT_SHADER, SHARK_OPT_DEFAULT, SHARK_DISABLE,
                                                     SHARK_DISABLE, SHARK_DISABLE);
    int ok = c && size;
    shark_clear_output();
    return ok;
}
static void shadertest(void) {
    static char base[KH1_SHADER_TEXT], t[KH1_SHADER_TEXT];
    static const char *what[] = { "the failing key", "no fog", "no discard", "u plain", "v plain", "uv (no divide)",
                                  "rgba8", "no tcc", "discard gequal", "discard-pass", "u only (no fog)",
                                  "u only (no discard)", "no fog, no discard" };
    KH1ShaderKey k0, k;
    u32 i, len, n;
    memset(&k0, 0, sizeof k0);
    k0.tex = KH1_TEXFMT_P8;
    k0.tcc = 1;
    k0.fog = 1;
    k0.pre_a = 2;
    k0.pre_d = 3;
    k0.discard = KH1_DISCARD_FAIL;
    k0.atst = KH1_ATST_GREATER;
    k0.su = k0.sv = KH1_SHADER_TAPS;
    for (i = 0; i < sizeof what / sizeof *what; i++) {
        k = k0;
        switch (i) {
        case 1: k.fog = 0; break;
        case 2: k.discard = 0, k.atst = 0; break;
        case 3: k.su = KH1_SHADER_NONE; break;
        case 4: k.sv = KH1_SHADER_NONE; break;
        case 5: k.fst = 1; break;
        case 6: k.tex = KH1_TEXFMT_RGBA8; break;
        case 7: k.tcc = 0; break;
        case 8: k.atst = KH1_ATST_GEQUAL; break;
        case 9: k.discard = KH1_DISCARD_PASS; break;
        case 10: k.sv = KH1_SHADER_NONE, k.fog = 0; break;
        case 11: k.sv = KH1_SHADER_NONE, k.discard = 0, k.atst = 0; break;
        case 12: k.fog = 0, k.discard = 0, k.atst = 0; break;
        }
        len = kh1_shader_frag_cg(&k, t, sizeof t);
        kh1_vita_log("kh1-gxm: shadertest key %u (%s): %s\n", i, what[i], !len ? "not generated" : test_compile(t, len) ? "ok" : "FAIL");
    }
    len = kh1_shader_frag_cg(&k0, base, sizeof base);
    if (!len) return;
    { /* rewrites of the failing text: the region's wrap by frac, the fog and the region apart in registers */
        static const char *rw[][2][3] = {
            { { "    r5.x = floor(r1.x * u_r.x);\n    r1.x = r5.x * u_r.y + r1.x;\n",
                "    r5.y = floor(r1.y * u_r.z);\n    r1.y = r5.y * u_r.w + r1.y;\n", 0 },
              { "    r1.x = frac(r1.x * u_r.x) * -u_r.y;\n", "    r1.y = frac(r1.y * u_r.z) * -u_r.w;\n", 0 } },
            { { "    r5.x = floor(r1.x * u_r.x);\n    r1.x = r5.x * u_r.y + r1.x;\n",
                "    r5.y = floor(r1.y * u_r.z);\n    r1.y = r5.y * u_r.w + r1.y;\n", 0 },
              { "    r3.x = floor(r1.x * u_r.x);\n    r1.x = r3.x * u_r.y + r1.x;\n",
                "    r3.y = floor(r1.y * u_r.z);\n    r1.y = r3.y * u_r.w + r1.y;\n", 0 } },
            { { "    r1.x = r1.x + u_c.z;\n    r5.y", "    r1.y = r1.y + u_c.w;\n", 0 },
              { "    r5.y", "", 0 } },
            { { "    r2 = tex2D(tex, r1.xy);\n", 0, 0 }, { "    r2 = tex2D(tex, r1.xy + float2(0.0, 0.0));\n", 0, 0 } },
        };
        static const char *rwn[] = { "the wrap by frac", "the region in r3", "no FIX offsets", "tex2D on an expression" };
        for (i = 0; i < sizeof rw / sizeof *rw; i++) {
            u32 j, bad = 0;
            memcpy(t, base, len + 1);
            for (j = 0; j < 3 && rw[i][0][j]; j++) {
                char *a = strstr(t, rw[i][0][j]);
                u32 la = (u32)strlen(rw[i][0][j]), lb = (u32)strlen(rw[i][1][j]), lt = (u32)strlen(t);
                if (!a || lt - la + lb + 1 > sizeof t) { bad = 1; break; }
                memmove(a + lb, a + la, lt - (u32)(a - t) - la + 1);
                memcpy(a, rw[i][1][j], lb);
            }
            kh1_vita_log("kh1-gxm: shadertest rewrite %u (%s): %s\n", i, rwn[i], bad ? "did not apply"
                         : test_compile(t, (u32)strlen(t)) ? "ok" : "FAIL");
        }
    }
    {
        const char *body = strstr(base, "{\n"), *p;
        u32 lines = 0;
        if (!body) return;
        body += 2;
        for (p = body; *p; p++) lines += *p == '\n';
        for (n = 0; n + 2 < lines; n++) { /* each body line but the closing brace */
            const char *a = body, *b;
            u32 j, m;
            for (j = 0; j < n; j++) a = strchr(a, '\n') + 1;
            b = strchr(a, '\n') + 1;
            m = (u32)(a - base);
            memcpy(t, base, m);
            memcpy(t + m, b, len - (u32)(b - base) + 1);
            kh1_vita_log("kh1-gxm: shadertest without line %u (%.*s): %s\n", n, (int)(b - a - 1), a,
                         test_compile(t, (u32)strlen(t)) ? "ok" : "FAIL");
        }
    }
}

/* the compiler, the shaders the frame needs before any draw (the vertex variants, the present's pair), the
 * GPU memory.  0 when the GPU path can run */
int kh1_vita_shacc_ext = 1; /* config.txt's shacc_ext= (main.c) */
int kh1_vita_shacc_restart; /* config.txt's shacc_restart= (main.c) */
int kh1_vita_gxm_init(void) {
    u32 i;
    ctx = vita2d_get_context();
    patcher = vita2d_get_shader_patcher();
    if (!ctx || !patcher) return -1;
#ifdef KH1_HOST
    if (getenv("KH1_HOST_PENDGPU")) kh1_vita_pendgpu = atoi(getenv("KH1_HOST_PENDGPU")); /* config.txt's pendgpu= */
    if (getenv("KH1_HOST_PENDFAST")) kh1_vita_pendfast = atoi(getenv("KH1_HOST_PENDFAST")); /* config.txt's pendfast= */
    if (getenv("KH1_HOST_PENDLAZY")) kh1_vita_pendlazy = atoi(getenv("KH1_HOST_PENDLAZY")); /* config.txt's pendlazy= */
    if (getenv("KH1_HOST_PENDUNDER")) kh1_vita_pendunder = atoi(getenv("KH1_HOST_PENDUNDER")); /* config.txt's pendunder= */
    if (getenv("KH1_HOST_PENDSAME")) kh1_vita_pendsame = atoi(getenv("KH1_HOST_PENDSAME")); /* config.txt's pendsame= */
    if (getenv("KH1_HOST_UPSTAMP")) kh1_vita_upstamp = atoi(getenv("KH1_HOST_UPSTAMP")); /* config.txt's upstamp= */
    kh1_gsmem_idchk = kh1_vita_upstamp >= 2;
    if (getenv("KH1_HOST_PENDSRC")) kh1_gsmem_pendsrc = atoi(getenv("KH1_HOST_PENDSRC")); /* stage 4 finish: pendsrc= */
#endif
    sceIoMkdir(SHADER_DIR, 0777);
    /* session 136: SceShaccCgExt's extensions (the Vita's own Cg: __nativecolor, the frame reads) where they
     * load, else the plain compiler (Vita3K's; the frame reads get unfetch's stand-ins) */
    if (kh1_vita_shacc_ext && shark_init(0) >= 0) shark_ok = 2;
    else shark_ok = shark_init_simple(0) >= 0;
    kh1_vita_log("kh1-gxm: shader compiler %s\n", shark_ok == 2 ? "loaded with its extensions (ur0:data/libshacccg.suprx)"
                 : shark_ok ? "loaded without its extensions (ur0:data/libshacccg.suprx; no frame reads)"
                 : "not loaded: only shaders already in " SHADER_DIR " can be used");
    if (kh1_vita_shadertest && shark_ok) shadertest();
    for (i = 1; i < 7; i++)
        if (vert_load(i)) {
            kh1_vita_log("kh1-gxm: vertex shader %u (%s) unavailable: the software picture stays\n", i, kh1_vertkey_str(i));
            return -1;
        }
    vert_load(0); /* DATE's set-up variant: its draws are skipped without it */
    /* the native renderer's variants (natdraw.h): all or none */
    kh1_vita_gxm_native_ok = 1;
    for (i = KH1_VERT_NAT; i < KH1_VERT_SKIN && kh1_vita_gxm_native_ok; i++)
        if (vert_load(i)) {
            kh1_vita_log("kh1-gxm: native vertex shader %u (%s) unavailable: renderer=native is off\n", i, kh1_vertkey_str(i));
            kh1_vita_gxm_native_ok = 0;
        }
    /* 2026-11-01: the skinned ones (natdraw.h KH1_NAT_SKIN): all or none, natskin off without them */
    kh1_vita_gxm_skin_ok = kh1_vita_gxm_native_ok;
    for (i = KH1_VERT_SKIN; i < KH1_VERT_LIT && kh1_vita_gxm_skin_ok; i++)
        if (vert_load(i)) {
            kh1_vita_log("kh1-gxm: skinned vertex shader %u (%s) unavailable: natskin is off\n", i, kh1_vertkey_str(i));
            kh1_vita_gxm_skin_ok = 0;
        }
    /* #428: the lit (natvb12, natobj) and map (natvb3, natmap's colour scale) variants on their own, as vitagl.c loads
     * them: without them their draws were not drawn here at all (no vertex program), so the stand-in's picture lost
     * natmap=3's P0 (the map form) and the bodies' lit draws */
    kh1_vita_gxm_lit_ok = kh1_vita_gxm_skin_ok;
    for (i = KH1_VERT_LIT; i < KH1_VERT_MAP && kh1_vita_gxm_lit_ok; i++)
        if (vert_load(i)) {
            kh1_vita_log("kh1-gxm: lit vertex shader %u (%s) unavailable: natvb12 is off\n", i, kh1_vertkey_str(i));
            kh1_vita_gxm_lit_ok = 0;
        }
    kh1_vita_gxm_map_ok = kh1_vita_gxm_native_ok;
    for (i = KH1_VERT_MAP; i < KH1_VERT_SKIN5 && kh1_vita_gxm_map_ok; i++)
        if (vert_load(i)) {
            kh1_vita_log("kh1-gxm: map vertex shader %u (%s) unavailable: natvb3 is off\n", i, kh1_vertkey_str(i));
            kh1_vita_gxm_map_ok = 0;
        }
    /* 2026-11-12: the five-bone ones (natvb13b5) on their own */
    kh1_vita_gxm_sk5_ok = kh1_vita_gxm_skin_ok;
    for (i = KH1_VERT_SKIN5; i < KH1_VERT_PPP && kh1_vita_gxm_sk5_ok; i++)
        if (vert_load(i)) {
            kh1_vita_log("kh1-gxm: five-bone vertex shader %u (%s) unavailable: natvb13b5 is off\n", i, kh1_vertkey_str(i));
            kh1_vita_gxm_sk5_ok = 0;
        }
    if (present_load()) {
        kh1_vita_log("kh1-gxm: the present's shaders unavailable: the software picture stays\n");
        return -1;
    }
    if (heap_init(&vram, SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 48u << 20) ||
        heap_init(&tram, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 32u << 20)) {
        kh1_vita_log("kh1-gxm: no GPU memory: the software picture stays\n");
        return -1;
    }
    if (kh1_natvb && kh1_vita_natvb_mb) { /* 2026-11-02 (natvb): the entries' vertices and indices, read by the GPU */
        u8 *m = (u8 *)gpu_block(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, kh1_vita_natvb_mb << 20, 4096);
        if (m) {
            kh1_natvb_bytes = kh1_vita_natvb_mb << 20;
            kh1_natvb_mem = m;
        } else {
            kh1_vita_log("kh1-gxm: no GPU memory for natvb's %u MiB: natvb is off\n", kh1_vita_natvb_mb);
            kh1_natvb = 0;
        }
    }
    { /* 2026-11-04: the CPU's stores into each kind of memory, 32-byte runs as pend_write's, in MB/s (the Vita: CDRAM
       * ~640, LPDDR uncached ~860, cached ~890; a whole block's 256 bytes ~0.4 us of pend_write's ~4.5) */
        static const char *const nm[3] = { "CDRAM", "LPDDR uncached", "cached" };
        u32 rate[3], k, n, row[8] = { 0 };
        for (k = 0; k < 3; k++) {
            Heap *h = k == 0 ? &vram : &tram;
            u8 *m = k == 2 ? (u8 *)malloc(64 << 10) : (u8 *)heap_alloc(h, 64 << 10);
            SceUInt64 t0;
            u32 us;
            rate[k] = 0;
            if (!m) continue;
            t0 = sceKernelGetProcessTimeWide();
            for (n = 0; n < 16 * (64 << 10) / 32; n++) {
                row[n & 7] = n;
                memcpy(m + (n * 32 & ((64 << 10) - 1)), row, sizeof row);
            }
            us = (u32)(sceKernelGetProcessTimeWide() - t0);
            rate[k] = us ? (1u << 20) / us : 0; /* 1 MiB in us microseconds: bytes / us = MB/s */
            if (k == 2) free(m);
            else heap_free(h, m, 64 << 10);
        }
        kh1_vita_log("kh1-gxm: CPU stores in 32-byte runs: %s %u MB/s, %s %u, %s %u\n", nm[0], rate[0], nm[1], rate[1],
                     nm[2], rate[2]);
    }
    kh1_natvb_fenced = 1; /* kh1_vita_gxm_frame publishes what the GPU has read */
    vbuf_bytes = KH1_RING_VERTEX_BYTES;
    vbuf = (u8 *)heap_alloc(&tram, vbuf_bytes);
    index_buf = (u16 *)heap_alloc(&tram, 64000 * 2);
    latch_v = (f32 *)heap_alloc(&tram, 16 * sizeof(f32));
    pal_rb = heap_alloc(&tram, 1024);
    for (i = 0; i < KH1_PALCACHE_SLOTS; i++) pal[i] = heap_alloc(&tram, 1024);
    if (!vbuf || !index_buf || !pal_rb || !pal[KH1_PALCACHE_SLOTS - 1]) return -1;
    for (i = 0; i < 64000; i++) index_buf[i] = (u16)i;
    if (put_load()) kh1_vita_log("kh1-gxm: the pending uploads' copy shaders unavailable: pendgpu is off\n");
    else {
        put_tex = (u8 *)heap_alloc(&tram, PUT_TEX_BYTES);
        put_vtx = (u8 *)heap_alloc(&tram, PUT_VTX_BYTES);
        if (!put_tex || !put_vtx) put_fp = 0;
    }
    kh1_gxm_clear(&rec);
    rec.keep.on = 1; /* 2026-11-14 (gxmrec.h bgkeep): this backend draws the keep scene and its copy */
    ready = 1;
    kh1_vita_log("kh1-gxm: ready: %u shaders compiled now, %u from the cache\n", compiled, cached);
    { /* 2026-10-31: which native shaders this build has (a log names its build by them): the colour of a native
       * textured draw in TEXCOORD3 since the floor fix (shadergen.c), and the variant's text hash */
        u32 n = kh1_shader_vert_cg(KH1_VERT_SKIN - 1, text, sizeof text);
        u64 h = fnv64(text, n);
        kh1_vita_log("kh1-gxm: build %s %s: native textured colour in %s (vertex text %08x)\n", __DATE__, __TIME__,
                     strstr(text, "ocol : TEXCOORD3") ? "TEXCOORD3 (the floor fix)" : "COLOR0 (before the floor fix)",
                     (u32)h);
    }
    return 0;
}
/* 2026-11-14 (gxmrec.h bgkeep): frames whose leading background draws were one copy of the kept target, kept backgrounds
 * made and dropped (the draws changed), the draws and K pixels of boxes left out so far */
void kh1_vita_gxm_keep(u32 *used, u32 *built, u32 *dropped, u32 *draws, u32 *kpx) {
    *used = rec.keep.used;
    *built = rec.keep.built;
    *dropped = rec.keep.dropped;
    *draws = rec.keep.draws_cut;
    *kpx = rec.keep.kpx_cut;
}
const KH1GxmRec *kh1_vita_gxm_rec(void) { return &rec; } /* 2026-11-14: the last frame's calls (tests/host/gxm_mock.c's dump) */
