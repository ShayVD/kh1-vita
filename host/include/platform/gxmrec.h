#ifndef PLATFORM_GXMREC_H
#define PLATFORM_GXMREC_H

#include "platform/cmdbuf.h"

/* The command list as GXM calls (docs/renderer-spec.md 4.13 "Session 128", vita-port-plan 5.1bp): port code,
 * not game code.  A "null GXM": it walks one frame of cmdbuf.h's recorder and writes down the calls a Vita
 * renderer makes for it, in order, without a GPU, so the Vita build (host/vita/, PR #131) has one sequence to
 * turn into sceGxm* calls and the host tests can replay that sequence through a software rasteriser
 * (tests/host/cmdbuf_test.c "gxm"): the same pixels as the commands themselves.
 *
 *   BEGIN_SCENE     sceGxmBeginScene on a pass's colour target (`tgt`: cmdbuf.h's target index; rt / fbp /
 *                   fbw / psm / w / h) and depth buffer, with the pass's colour and depth load (a LOAD is the
 *                   scene's background / depth-stencil surface loaded, DONT_CARE not)
 *   END_SCENE       sceGxmEndScene, with the pass's colour and depth store (DISCARD: no store; OPEN: the last
 *                   frame's pass whose store the next frame decides: a port stores it)
 *   TEX_UPLOAD      the texture cache's entry `slot` written (the CPU's copy into its GXM texture memory; the
 *                   cache never refills an entry a draw of this frame uses, so it may happen inside a scene)
 *   PAL_FILL        the palette cache's slot `slot` written (a 256 x 1 palette texture)
 *   PAL_READBACK    the palette slot `slot` read back from target `src` (the CLUT pass: the scene ended and
 *                   stored before it; a GPU-written palette, then used as a palette texture)
 *   TARGET_UPLOAD   CPU texels into target `dst` at (dx, dy, w, h) (the target's scene ended before, the next
 *                   scene loads it)
 *   BLIT            sceGxmTransferCopy from target `src` (or GS memory: 0) to target `dst` (or 0)
 *   SET_PROGRAMS    sceGxmSetVertexProgram / sceGxmSetFragmentProgram: pipeline `pipe` of the frame's table
 *                   (its fixed-function state: blend, mask, depth, stencil), fragment program `frag` (the
 *                   frame's shader table, shadergen.h's text) and vertex program `vert` (vertex.h's index)
 *   SET_TEXTURE     sceGxmSetFragmentTexture 0: the texture cache's entry `slot` (TEX0 in tex0_lo / hi gives
 *                   its size and format), or target `src`'s own texture, and the palette slot `pslot` (an
 *                   indexed texture's palette texture, -1 none)
 *   SET_REGION      sceGxmSetRegionClip: the command's scissor (sx0, sy0) .. (sx1, sy1) in target pixels
 *   SET_UNIFORMS    the fragment program's 16 floats at `uoff` in the frame's uniform ring slot (and the
 *                   pass's vertex uniform at the scene's uoff)
 *   DRAW            sceGxmDraw: triangles / lines / points (`cls`) of nv vertices from v0 of the frame's vertex
 *                   ring slot (32-byte vertex.h vertices, no index buffer: 0 .. nv - 1); a native draw (natdraw.h)
 *                   also sets its nmat matrices (the vertex uniform u_m) and its cull mode
 *
 * A draw command with DATE tests it in its own shader (2026-12-29, #563: drawstate.h kh1_drawstate_datefetch); one that
 * cannot, or with datefetch=0, first draws its clear (stencil 0 over its primitives: `stencil` 3) and its set-up
 * pipeline (stencil 1 where the target's alpha is DATM: 2), both with the command's own vertices, then each of
 * its one or two GPU draws (atest.h: the pass draw and AFAIL's fail draw: 1) with its own SET_PROGRAMS.  The
 * GS tests only the pixels a draw writes, so the draw's own primitives are the exact set-up area; the clear
 * makes it independent of what an earlier DATE command or the scene's depth-stencil load left (session 129,
 * renderer-spec 4.13 "Session 129").  Only state that changes
 * is set again (a scene starts with nothing set).  A transfer that reads or writes a GPU target ends the open
 * scene first (cmdbuf.h starts a new pass after it).  UPLOADs and COPYs in GS memory only are the CPU's and
 * give no call.  Plain C with no libc but memset / memcmp / sprintf / strlen (the Vita build compiles host/port/).
 * Not part of the PS2 build. */
#ifndef KH1_PS2
#define KH1_GXM_CALLS 16384 /* session 141: with cmdbuf.h's 4,096 commands (a draw is 3 to 4 calls) */
#define KH1_GXM_PIPES 128
#define KH1_GXM_FRAGS 128

enum {
    KH1_GXM_BEGIN_SCENE, KH1_GXM_END_SCENE, KH1_GXM_TEX_UPLOAD, KH1_GXM_PAL_FILL, KH1_GXM_PAL_READBACK,
    KH1_GXM_TARGET_UPLOAD, KH1_GXM_BLIT, KH1_GXM_SET_PROGRAMS, KH1_GXM_SET_TEXTURE, KH1_GXM_SET_REGION,
    KH1_GXM_SET_UNIFORMS, KH1_GXM_DRAW, KH1_GXM_OPS
};

typedef struct {
    u8 op;
    u8 tgt;           /* BEGIN / END_SCENE: the target index; TARGET_UPLOAD, BLIT: the destination (1 + index, 0 none) */
    u8 src;           /* PAL_READBACK, BLIT, SET_TEXTURE: the source target (1 + index, 0 none) */
    u8 rt, depth;     /* BEGIN_SCENE: target.h's KH1_RT_* and KH1_DS_* */
    u8 load, store, dload, dstore; /* BEGIN_SCENE: loads; END_SCENE: stores (cmdbuf.h's KH1_LOAD_* / KH1_STORE_*) */
    u8 cleared;       /* BEGIN_SCENE: the pass's leading draws cover the target (why its load is DONT_CARE) */
    u8 cls;           /* DRAW: primasm.h's KH1_PA_* */
    u8 stencil;       /* DRAW: 0, 1 tests DATE's stencil, 2 the set-up writes it, 3 the clear zeroes it */
    u8 psm;           /* BEGIN_SCENE: the target's PSM */
    u8 wtex;          /* SET_TEXTURE: sample the target src its whole width (cmdbuf.h's KH1Cmd.wtex); 2 (bgkeep's copy):
                       * the whole target, its s and t normalised over its own width and height */
    u8 keep;          /* 2026-11-14 (bgkeep, below): BEGIN / END_SCENE: the kept background's scene (target KH1_GXM_KEEP_TGT,
                       * made like the 3D target but not one of the game's); DRAW: its 6 vertices are KH1GxmRec.keep.v,
                       * which the backend puts at v0 of its copy of the vertex ring */
    u8 alias;         /* 2026-11-16 (cmdbuf.h shcopy): BEGIN_SCENE: the target is a copy of a game target (its kind's, but
                       * not the one a lookup by kind finds: kh1_vita_gxm_target, the shots) */
    u8 sreg;          /* 2026-12-15 (cmdbuf.c shatlas): SET_TEXTURE: 1 + the region of target src it samples (regions dy
                       * tall, as its BEGIN_SCENE gave), 0 the whole target; BEGIN_SCENE with alias 2: the atlas, dy its
                       * regions' height, its memory main RAM */
    s16 slot, pslot;  /* TEX_UPLOAD / PAL_*: the slot; SET_TEXTURE: the texture entry (-1 none) and palette slot */
    s16 sx0, sy0, sx1, sy1; /* SET_REGION */
    u16 fbp, fbw;     /* BEGIN_SCENE */
    u16 dx, dy, w, h; /* TARGET_UPLOAD, BLIT: the rectangle (BEGIN_SCENE: w, h the target's size) */
    u32 pipe, frag, vert; /* SET_PROGRAMS */
    u8 exact;         /* SET_PROGRAMS (2026-11-14, fragcut below): the fragment program's exact form, whatever fast form the
                       * backend would pick for the key (the draw's texture is filtered: the exact form rounds the
                       * filtered texel to a byte itself) */
    u32 tex0_lo, tex0_hi; /* SET_TEXTURE: the binding (TEX_UPLOAD: the entry's) */
    u32 v0, nv;       /* DRAW */
    u32 uoff;         /* SET_UNIFORMS, BEGIN_SCENE (the pass's vertex uniform) */
    u32 cmd;          /* the command it comes from */
    u8 nmat, cull;    /* DRAW: a native draw's matrices and cull mode (cmdbuf.h, natdraw.h; SET_PROGRAMS gives its native
                       * vertex variant), the matrices at moff in the frame's uniform slot */
    u32 moff;
} KH1GxmCall;

typedef struct {
    u32 frames, calls, scenes, draws, programs, textures, regions, uniforms;
    u32 tex_uploads, pal_fills, pal_readbacks, target_uploads, blits;
    u32 loads, stores;   /* scenes that load colour, store colour */
    u32 lost;            /* calls, pipelines or shaders past the tables */
} KH1GxmCount;

/* 2026-11-14 (docs/gpu-fill-2.md; config.txt bgkeep=, host
 * KH1_HOST_BGKEEP; 1 the default, 0 off).  A menu over the field draws the same background every picture: the pause
 * menu's is a clear, the shrunk field, eight blur layers, four flat tints and a pattern, ~15 full-screen layers of which
 * 13 blend, 68 draws later the same 3D target is shown.  When the leading draws of the 3D target's first scene are the
 * same as the frame before (their state, uniforms, vertices and the texture and palette entries they bind, by hash),
 * depend on nothing but themselves (the first covers the target opaquely, none tests depth or stencil, reads the frame
 * or samples a target) and cover at least KH1_GXM_KEEP_SCREENS targets, they are drawn once more into a target of
 * their own (the kept background: the 3D target's size, no depth) at the end of that frame's list, and from the next
 * frame on one opaque copy of it (a sprite at one texel a pixel, shadergen.h's KH1_TFX_COPY shader: every channel as
 * stored) replaces them, for as long as their hash stays the same.  The run kept ends at its last draw that covers
 * seven eighths of the target (a menu's bars, text and cursors after it are the frame's own: a cursor moved does not
 * drop the background), and when more leading draws have settled than are kept (a menu fading in: its tints stop
 * changing after the blur has) the longer run is kept in its turn, the shorter one still copied in that frame.  Depth:
 * a kept draw may write Z only as a constant over the whole target (the clear), which the copy writes too.  The
 * picture is the same; kh1_gxm_frame does this only for a KH1GxmRec whose backend set keep.on */
#define KH1_GXM_KEEP_TGT (KH1_CMD_TARGETS - 1) /* the kept background's target index (used while the recorder has not 32 targets) */
#define KH1_GXM_KEEP_MAX 48      /* leading draws looked at */
#define KH1_GXM_KEEP_SCREENS 3   /* the least their boxes cover, in targets, to be worth a scene and a copy */
typedef struct {
    u8 on;        /* the backend's: it implements the keep scene, the copy's vertices and wtex 2 */
    u8 made;      /* the backend's: set when it has begun a keep scene on its target */
    u8 valid;     /* the target holds the draws below */
    u8 building;  /* the last frame's list ended with the keep scene */
    u8 zw;        /* the kept draws leave a constant depth (z) over the whole target */
    u32 n;        /* the kept draws */
    u32 h1, h2;   /* their hash */
    u32 w, h;     /* the target's size */
    f32 z;
    u8 bzw;       /* the keep scene just listed: its zw and z (the ones above are the copy's in use until it is made) */
    f32 bz;
    u32 pn;       /* the frame before: its leading draws' running hashes */
    u32 p1[KH1_GXM_KEEP_MAX], p2[KH1_GXM_KEEP_MAX];
    u32 stable;   /* frames in a row whose leading draws matched the frame before's up to the kept length wanted */
    u32 want;
    u32 wait;     /* frames to let pass before the next build (doubled when a kept background did not last) */
    u32 backoff, age;
    u32 frame;
    u32 tex_fill[256], pal_fill[256], pal_rb[256]; /* the frame each texture entry / palette slot was last filled (read back) in */
    KH1GpuVert v[6]; /* the copy's vertices */
    u32 v0;
    KH1PipeKey pipe; /* the copy's pipeline (z write as zw) */
    u8 pipe_ok;
    /* counts (the watchdog's line) */
    u32 used, built, dropped, draws_cut, kpx_cut;
} KH1GxmKeep;
extern int kh1_gxm_bgkeep;
/* 2026-11-14 (docs/gpu-fill-2.md; config.txt fragcut=, host KH1_HOST_FRAGCUT; 1 the default, 0 off,
 * 2 below).  A GS path draw whose fragment shader does work that cannot show gets the shader that leaves it out: a
 * textured draw that writes no alpha (FBMSK / a CT24 frame), does not blend, test alpha or read the frame, and whose
 * shader takes its alpha from TEXA (a CT24 texture: the frame copy to the display, 678 x 448 pixels every picture, and
 * the captures) has no use for that alpha; MODULATE by a vertex colour of 0x80 in every vertex is the texel itself.  Such
 * a draw is given the DECAL shader with no TEXA step: the same bytes, and a key vitagl.c's fast form takes (TEXA keeps
 * a shader in the exact form's ~20 statements).  A filtered texture's texel is not a whole byte: the exact form rounds
 * it itself (floor(t x 255 + 0.5)), the fast form leaves that to the GPU's store, which may round a tie the other way.
 * So 1 gives a filtered draw the simplified key in its exact form (KH1GxmCall.exact), the same bytes on any GPU; 2 lets
 * the backend pick the fast form for it too (at most one step of 255 apart where a filtered value is exactly half way) */
extern int kh1_gxm_fragcut;
extern u32 kh1_gxm_fragcut_draws, kh1_gxm_fragcut_exact;
/* 2026-12-29 (#564; docs/target-snapshots.md "A target's alpha as a texel's"; config.txt tgtalpha=, host KH1_HOST_TGTALPHA;
 * 1 the default, 0 as before, 2: 1 with a log line for each new kind of draw it changes).  A render target keeps the GS's
 * alpha 0x80 as 255 (blend.h).  A draw that samples one with TCC took that byte for its texel's alpha, so its At was
 * twice the GS's and Cs x As up to twice as bright, clamped: the Gummi ship's talking heads (wm.x func_00f7c2e8, ALPHA
 * 0x88) and the Stealth Sneak's cloak (vu1.h kh1_vu1_cloakalpha, which halved the vertices' alpha for that one effect).
 * Now the recorder, which knows what a draw samples, gives such a draw the shader that reads the alpha back
 * (drawstate.h KH1_TCC_TGT).  A draw whose texel alpha goes nowhere (no alpha test, no blend by As, no alpha written, no
 * frame read) keeps the shader it had, as do the port's own copies (KH1_TFX_COPY: the stored byte as it is) */
extern int kh1_gxm_tgtalpha;
extern u32 kh1_gxm_tgtalpha_draws;
/* 2026-12-29 (#563, drawstate.h kh1_drawstate_datefetch): the draws that test DATE: [0] by the stencil (a set-up that reads a
 * copy of the target), [1] in their own shader */
extern u32 kh1_gxm_date_draws[2];
/* (#563) the scenes with the talking heads' own depth buffer (target.h KH1_DS_HEAD) */
extern u32 kh1_gxm_head_scenes;

typedef struct {
    KH1GxmCall call[KH1_GXM_CALLS];
    u32 n;
    KH1PipeKey pipe[KH1_GXM_PIPES];   /* the frame's pipelines (deduplicated) */
    u32 npipe;
    KH1ShaderKey frag[KH1_GXM_FRAGS]; /* its fragment programs */
    u32 nfrag;
    KH1GxmCount frame, total;
    KH1GxmKeep keep;
} KH1GxmRec;

void kh1_gxm_clear(KH1GxmRec *g);
/* the calls for the recorder's frame (between kh1_cmd_frame and kh1_cmd_reset_frame), replacing the last */
void kh1_gxm_frame(KH1GxmRec *g, const KH1CmdRec *r);
/* a call as text: "begin_scene 3D target (1a00) depth main load DONT_CARE ...", "draw tri 6 from 12" */
const char *kh1_gxm_call_str(const KH1GxmCall *c);
#endif

#endif
