#ifndef PLATFORM_CMDBUF_H
#define PLATFORM_CMDBUF_H

#include "platform/batch.h"
#include "platform/ring.h"
#include "platform/vertex.h"

/* The draw list as GPU commands (docs/renderer-spec.md 4.13 "Session 126", vita-port-plan 5.1bn): port
 * code, not game code.  A frame's GS primitives, cut by batch.h's batcher, recorded as what a GPU is
 * given: render passes, each a run of draw commands, each command one batch with
 *
 *   its key       batch.h's KH1BatchKey: the pipelines, the texture binding and sampler, the uniforms, the
 *                 scissor (a column group's widened to the union), the pass's target and depth buffer
 *   its vertices  a range of ring.h's per-frame vertex ring (32-byte vertex.h vertices, contiguous: only
 *                 the last command grows, and a replayed column is appended as a new command)
 *   its uniforms  a 64-byte slot of the uniform ring (session 127: shadergen.h's kh1_shader_uniforms, the 16
 *                 floats the generated shaders read); each pass takes one more (the
 *                 vertex shader's pixel-to-clip vec4: 2 / w, 2 / h, -1, -1)
 *   its state     the KH1DrawState that opened it (what a GPU binds; a replayed primitive's is its own)
 *
 * Column groups are held: from the batcher's GROUP event (a group that can still merge) until its END,
 * the group's commands are not ready (kh1_cmd_ready): a later column may widen their scissor
 * (WIDEN), or break part way, in which case the batcher replays the column's primitives and the
 * recorder appends them from the vertices it kept at REC.  A port submits the ready commands as it goes
 * or the whole frame at its end (the Vita: one scene per pass, the commands in order).
 *
 * The passes' load / store needs (4.13 "Session 126", for a tiled GPU's scene begin / end): at the frame
 * end kh1_cmd_frame decides for each pass
 *
 *   load    LOAD when the target's earlier contents can show: it was drawn before (this frame, or a
 *           frame before: targets persist) and the pass does not start by covering it (`cleared`: its
 *           leading draws that read nothing of the target, as sprites under their final scissors, cover
 *           every 8 x 8 cell: the GS has no clear, the game clears in strips); else DONT_CARE
 *   store   STORE when a later pass this frame samples the target (TEX0 is that target) or draws it again
 *           with LOAD, or the next frame does either before covering it, or it is the display (scanned
 *           out); else DISCARD.  The last frame's undecided passes are counted `open`
 *   depth   the same for the pass's depth buffer: LOAD when a draw tests Z against Z written earlier
 *           and the pass has not covered it with ALWAYS writes before its first Z test (`zcleared`);
 *           STORE when a later pass (this frame or the next) does that
 *
 * A scene is batch.h's render pass, except that a change of the depth binding alone (a draw with no Z test
 * or write next to one with the depth buffer) does not end it: the scene binds the depth buffer throughout
 * (`depth_joins` counts those).
 *
 * A command that samples the target it draws into (feedback, batch.c never merges those) is counted:
 * on a tiled GPU it ends the scene (store, then sample).
 *
 * Session 127 (4.13 "Session 127", vita-port-plan 5.1bo): **the transfers are commands too**, so a frame's
 * list is complete.  batch.h's breaks (an upload, a local copy, a CLUT load) are recorded where they
 * fall, between the draws, as
 *
 *   UPLOAD   TRXDIR 0 (BITBLTBUF's destination, TRXPOS, TRXREG): the CPU's copy of GS memory written.
 *            Nothing for the GPU, unless the rectangle lies in a render target's pages (`dst`): then the
 *            texels go into the GPU target too (the target stored before it, loaded after)
 *   COPY     TRXDIR 2: a copy between targets (`src` and / or `dst`: a GPU blit; the source stored
 *            first) or in GS memory only (the CPU's)
 *   CLUT     a CLUT buffer load: the palette cache's slot (include/platform/palcache.h) and whether it
 *            was filled now (one palette upload); `src` when CBP lies in a render target (the texture
 *            animations' CLUT pass at 0x3E00: the palette is read back from the GPU target, which is
 *            stored first)
 *   TEXTURE  the texture cache's decode (include/platform/texcache.h): a GPU texture upload into the
 *            cache's entry `slot`, placed before the first draw that binds it
 *
 * and each draw command names what it binds: `tslot` (the texture cache's entry, -1 a render target's
 * own texture or none) and `pslot` (the palette slot of the last CLUT load, for an indexed texture).
 * Neither cache refills an entry a draw of this frame uses, so an upload or a fill never changes what
 * an earlier command of the same scene samples: they do not end the scene.  A transfer that reads or
 * writes a render target does: the next draw starts a new pass (`splits` when it is the same target),
 * the target's last pass is stored (sampled by a read, redrawn by a write) and its next pass loads.
 * A pass's commands are its range (cmd0, ncmd: the transfers between its draws included, ndraw draws).
 *
 * 2026-10-31 (vita-build.md "The GPU's work in the Dive"): an UPLOAD into another target than the open pass's no
 * longer ends the pass.  The Dive's fog and light particles upload their 128 x 128 textures into the slot capture's
 * pages (0x3600) before each draw, which split the 3D target's scene ~14 times a picture (each a colour and depth
 * load and store on a tiled GPU).  The draws read those texels from GS memory (texcache, cpu_pages), and the GPU
 * target's copy (gxm.c's pend) is written from the frame's end state before the target's next scene anyway, so
 * nothing between the two draws needs the scene to end.  A draw of the pass that sampled that target earlier is
 * safe too: gxm.c writes an upload into a target (pend_flush) only between scenes, after the last scene that used
 * the target is done, so the whole scene sees the target as before the upload.  The pass still ends when a later
 * draw of it samples a target written that way (pwrote: it needs the new texels), as before for a copy, a CLUT
 * read-back, or an upload into the pass's own target (its later draws go over the texels).
 * Not part of the PS2 build. */
#ifndef KH1_PS2
#define KH1_CMD_MAX 4096     /* commands a frame (session 141: 1,024 dropped a third of a Destiny Islands frame) */
#define KH1_CMD_PASSES 256   /* passes a frame */
#define KH1_CMD_TARGETS 32   /* distinct colour targets (rt, fbp) tracked across frames */

enum { KH1_LOAD_DONT_CARE, KH1_LOAD_LOAD };
/* a command's kind (KH1Cmd.kind) */
enum { KH1_CMD_DRAW, KH1_CMD_UPLOAD, KH1_CMD_COPY, KH1_CMD_CLUT, KH1_CMD_TEXTURE };
enum { KH1_STORE_DISCARD, KH1_STORE_STORE, KH1_STORE_OPEN };
/* why a pass stores (KH1CmdPass.why bits) */
enum { KH1_WHY_SAMPLED = 1, KH1_WHY_REDRAWN = 2, KH1_WHY_NEXT = 4, KH1_WHY_DISPLAY = 8 };

/* session 127: a transfer command's fields */
typedef struct {
    u32 bb_lo, bb_hi;  /* UPLOAD / COPY: BITBLTBUF (the source in lo, the destination in hi) */
    u16 sx, sy, dx, dy, w, h; /* TRXPOS's source / destination corners, TRXREG */
    u32 tex0_lo, tex0_hi; /* CLUT: the TEX0 that loaded; TEXTURE: the binding */
    s16 slot;          /* CLUT: the palette cache's slot; TEXTURE: the texture cache's entry; -1 uncached */
    u8 fill;           /* CLUT: the slot filled now (a palette upload); TEXTURE: always 1 (a texture upload) */
    u8 src, dst;       /* 1 + the KH1CmdRec.tgt index the transfer reads (COPY, CLUT) / writes (UPLOAD, COPY) */
    u32 texels;        /* TEXTURE: texels uploaded */
} KH1CmdXfer;

typedef struct {
    /* 2026-11-16 (cmdptr, road-to-30 step 7): the command's batch key and draw state are pointers into the frame's kept
     * records (KH1CmdRec.st, KH1CmdState below), not copies of its own: a draw command's point at the record it was made
     * with, a transfer's at kh1_cmd_nostate (all zero, as a transfer's copies were).  Read them as before, through the
     * pointer; only cmdbuf.c writes a record (a column group's widened scissor, copy on write) */
    const KH1BatchKey *k;
    const KH1DrawState *d;
    u32 pass;          /* its pass */
    u32 v0, nv;        /* first vertex in the frame's vertex slot, count */
    u32 prims;
    u32 uoff;          /* its uniform slot (bytes into the frame's uniform slot) */
    u8 lost;           /* a vertex or uniform allocation did not fit */
    u8 samples;        /* 1 + the KH1CmdRec.tgt index it samples, 0 none */
    u8 wtex;           /* wide screen: the target it samples has the view's margin, so it is sampled its whole width
                        * (its s taken over that width, KH1CmdRec.tsw) */
    u8 sreg;           /* 2026-12-15 (shatlas, cmdbuf.c): 1 + the region of the target it samples (an atlas of the slot's
                        * copies, regions rh tall one under another), 0 the whole target */
    f32 sk;            /* wide screen (2026-11-11): the factor its vertices' s (and the shader's region on u) are taken
                        * by, 0 none: 2^TW / tsw with wtex; with a full-screen packet's u stretch (KH1CmdRec.ustr) over
                        * a texture that is not a target with the margin (the held frame loaded back from main memory,
                        * 512 wide), 8192 / ustr: the stretch undone, so the texture's own width spans the view */
    u8 hasv;           /* its vertices were given (not a count-only primitive) */
    u8 kind;           /* session 127: KH1_CMD_* (the fields above are a draw's) */
    s16 tslot, pslot;  /* a draw's texture cache entry and palette slot (-1 none) */
    KH1CmdXfer x;      /* a transfer's */
    u8 nmat;           /* the native renderer (natdraw.h): the draw's matrices (0 an ordinary draw), at moff in the
                        * frame's uniform slot (4 rows of 4 floats each, the native vertex shader's u_m) */
    u8 cull;           /* and its cull mode (natdraw.h's KH1_NAT_CULL_*) */
    u8 skin;           /* 2026-11-01: its vertices are KH1GpuVertSk (KH1_VTX_SKIN_STRIDE), from v0 x 32 bytes; 2026-11-07: 2
                        * KH1GpuVertSk4 (KH1_VTX_SKIN4_STRIDE: natvb's four-bone P13 entries) */
    u8 mlo;            /* 2026-11-02 (natvbjoin): the first matrix it reads: moff holds u_m[mlo .. nmat - 1] (0 but for
                        * a cached draw whose entry's home is past 0) */
    u8 xi32;           /* 2026-11-02 (natvbjoin): cached runs joined: nv 32-bit indices in the frame's vertex slot from
                        * v0 x 32 bytes, into the vertices from xv (the first run's entry; natvbrel=0: natvb's start) */
    u8 xkeep;          /* 0.0.100: KH1_KEEP_* producer when xi32 == 2 (uses existing structure padding) */
    u8 atlo, athi;     /* natra-10 (cmdbuf.c atfree, the GS path): the texel alpha's range when it was made, lo > hi
                        * not known (existing padding) */
    u32 moff;
    /* 2026-11-02 (natdraw.h natvb): a cached native draw's vertices and nv 16-bit indices in natvb's GPU memory (xv 0:
     * the ring's, from v0); with xi32, xi is 0 and the indices are in the ring */
    const KH1GpuVert *xv;
    const u16 *xi;
    u32 xoff;          /* 0.0.55 (xi32 2, cmdbuf.c natjc): the nv 32-bit indices at this byte offset in kh1_natjc_mem */
    u32 xspan;         /* 2026-11-20 (#214, natvbreb): a cached draw's indices are all below this (counted from xv, an
                        * upper bound: each run's entry start plus KH1_CMD_VB_ENTRY_V); 0 unknown (no base moved back) */
    f32 sof;           /* 2026-12-08 (grabcanvas, cmdbuf.c): with sk, s (and the shader's region on u) taken as (s + sof) sk:
                        * the view's margin over 2^TW, so a canvas u reads the canvas's texels of a wide target */
} KH1Cmd;

enum { KH1_KEEP_NONE, KH1_KEEP_BJK, KH1_KEEP_JC, KH1_KEEP_JCB };

typedef struct {
    u8 rt, psm, depth;
    u16 fbp, fbw;
    u32 w, h;
    u32 cmd0, ncmd;    /* its commands' range (session 127: the transfers between its draws included) */
    u32 ndraw;         /* its draw commands */
    u32 uoff;          /* the pass's uniform slot */
    u8 tgt;            /* its colour target's index in KH1CmdRec.tgt */
    u8 load, store, why;
    u8 dload, dstore;  /* depth (when depth != KH1_DS_NONE) */
    u8 cleared;        /* its first primitive covers the target opaquely */
    u8 zcleared;       /* its first depth use writes Z with ALWAYS over the whole target */
    u8 ztest, zwrite;  /* a command tests / writes Z */
    u8 feedback;       /* a command samples this pass's own target */
    u8 zseen, dwhy;    /* a draw used Z already; a later pass needs the depth written here */
    u8 copy;           /* 2026-11-16 (shcopy, below): 1 + the target this pass copies whole (its one draw); 0 a game pass */
    u8 atlas;          /* 2026-12-15 (shatlas): the slot copies' atlas, regions rh tall (its target in main memory) */
    u8 nolook;         /* 2026-12-15 (shatlas): a game pass moved to a target of the port's (not one a lookup by kind wants) */
    u16 rh;            /* (atlas) a region's height */
} KH1CmdPass;

typedef struct {
    u32 frames, passes, cmds, prims, verts, held_max;
    u32 loads, dont_care, cleared;
    u32 stores, discards, open, why[4]; /* why: sampled, redrawn, next frame, display */
    u32 dpasses, dloads, dstores, ddiscards, dopen;
    u32 feedback, lost;
    u32 depth_joins;   /* batch.h passes joined into the scene before them: only the depth binding differed */
    /* session 127: the transfers */
    u32 uploads, copies, cluts, textures;  /* commands of each kind */
    u32 pal_fills, texels;                 /* CLUT loads that filled a palette slot; texels the decodes upload */
    u32 tgt_reads, tgt_writes;             /* transfers reading / writing a render target (GPU work) */
    u32 splits;                            /* scenes split by a transfer touching their own target */
    u32 xfer_joins;                        /* uploads into another target that no longer end the scene (below) */
    u32 hoists;                            /* 2026-10-31: passes moved ahead of a scene they interrupted (cmdbuf.c hoist) */
    u32 shcopies;                          /* 2026-11-16: slot captures copied to a target of their own (cmdbuf.c shcopy) */
    u32 max_passes, max_cmds;
} KH1CmdCount;

typedef struct {
    KH1DrawState d;
    KH1RenderPass p;
    KH1GpuVert v[6];
    u32 n;
} KH1CmdGrpPrim;

/* 2026-11-16 (cmdptr; config.txt cmdptr=, host KH1_HOST_CMDPTR; docs/road-to-30.md step 7, docs/cmd-state-ptr.md): a draw
 * command's key and state, kept once a frame.  cmdptr=1 (the default): a new draw command whose key and state are the
 * same bytes as the last record made points at that record, and takes its uniform slot too when its u stretch (sk) is
 * the same (the uniforms are worked out from the state and sk only), so the 432 bytes are neither copied nor the
 * uniforms worked out again.  cmdptr=0: every draw command has a record of its own and a uniform slot of its own, as
 * the copies were.  refs counts the commands pointing at a record (2: shared), so a widened scissor (on_event's WIDEN)
 * writes a record of its own when it is shared */
typedef struct {
    KH1BatchKey k;
    KH1DrawState d;
    u32 uoff;          /* its uniforms' slot (uok), for the stretch usk */
    f32 usk, usof;     /* (usof 2026-12-08: and grabcanvas's offset) */
    u8 uok;
    u8 refs;
} KH1CmdState;
#define KH1_CMD_STATES (KH1_CMD_MAX + KH1_CMD_MAX / 4) /* (a widened shared record takes a second one) */
extern const KH1CmdState kh1_cmd_nostate;
extern int kh1_cmd_cmdptr;
extern u32 kh1_cmd_cmdptr_new, kh1_cmd_cmdptr_kept, kh1_cmd_cmdptr_ukept, kh1_cmd_cmdptr_cow;

typedef struct {
    KH1Batcher b;
    KH1Ring vring, uring;
    KH1Cmd cmd[KH1_CMD_MAX];
    KH1CmdState st[KH1_CMD_STATES]; /* (cmdptr) the frame's records, nst of them; st_last the last one made */
    u32 nst, st_last;
    KH1CmdPass pass[KH1_CMD_PASSES];
    u32 ncmd, npass, dropped;   /* dropped: commands or passes past the tables this frame */
    int open_pending;           /* a batch opened: the next primitive starts its command */
    u8 assume_drawn;            /* every target counts as drawn before (a static send: what came before is unknown) */
    s32 held;                   /* the first held command, -1 none */
    /* the primitive being added */
    const KH1DrawState *in_d;
    const KH1RenderPass *in_p;
    const KH1GpuVert *in_v;
    u32 in_n;
    u32 in_skin;       /* 2026-11-01: in_v is KH1GpuVertSk's (kh1_cmd_native_skin); 2026-11-07: 2 KH1GpuVertSk4's */
    const u16 *in_xi;  /* 2026-11-02: in_v is natvb's, these in_n indices into it (kh1_cmd_native_vb) */
    u32 in_home;       /* 2026-11-02: and its matrices go at u_m[in_home ..] (the entry's home) */
    const u32 *in_xj;  /* 2026-11-09 (natbjoin): in_v is natvb's, these in_n 32-bit indices into it (kh1_cmd_native_bj) */
    u32 in_xoff;       /* 0.0.68 (natbjk): with in_xj, 1 + the same indices' byte offset in kh1_natjc_mem (0: copy them) */
    u8 in_same;        /* 2026-11-06 (natvbmap): the caller's word that this cached run's matrices are those of the draw its
                        * last kh1_cmd_native_vb made or joined, which is still the list's last command: it joins with no
                        * matrices of its own (pipes.c, P0's batches of one op) */
    u32 xseq;          /* 2026-11-02: the highest natvb sequence number of the frame's draws (natdraw.h kh1_natvb_publish) */
    KH1CmdGrpPrim grp[KH1_BATCH_GROUP];
    /* colour targets across frames: (rt, fbp, fbw, psm); drawn: in an earlier frame */
    u32 ntgt;
    u32 tgt[KH1_CMD_TARGETS];
    u8 tdrawn[KH1_CMD_TARGETS];
    u8 ddrawn[3];               /* depth buffers written in an earlier frame (KH1_DS_*) */
    u32 tpages[KH1_CMD_TARGETS]; /* session 127: the pages each target spans (FBW x its rows' page rows) */
    u32 cpu_pages[16];           /* session 137v: GS pages (8 KiB, 512) an upload wrote after the last draw to their target */
    s32 cur;                    /* session 127: the open draw command, -1 none */
    s16 tslot, pslot;           /* the texture entry / palette slot the next draw binds */
    u8 split;                   /* a transfer touched a target: the next draw starts a pass */
    u32 pwrote;                 /* the targets (bit = index) an upload wrote since the open pass began (a later draw
                                 * of it sampling one starts a pass) */
    /* the previous frame's last pass on each target / depth buffer, its store still open */
    KH1CmdPass prev[KH1_CMD_PASSES];
    u32 nprev;
    KH1CmdCount frame, total;
    f32 tsw[KH1_CMD_TARGETS];   /* wide screen: each target's last pass's width (unscaled) when it had the view's margin
                                 * (target.h's ox), else 0 */
    s32 ustr;                   /* wide screen (2026-11-11): a full-screen packet's u stretch in force (the view's width in
                                 * canvas sixteenths, fullscreen.h KH1_FS_U), 0 none (kh1_cmd_ustretch) */
} KH1CmdRec;

/* (cmdptr) the frame's commands and their records copied into dst for another thread's submit (pipes.c), the
 * commands' pointers moved to dst's records */
void kh1_cmd_copy_cmds(KH1CmdRec *dst, const KH1CmdRec *src);
/* a recorder over two rings' memory (KH1_RING_FRAMES x vslot / uslot bytes, 32-byte aligned) */
/* 2026-10-31: 1 (the default): passes that split a scene on one target are drawn ahead of it when they do not touch
 * it, and its two parts joined (cmdbuf.c hoist); config.txt hoist=0 / KH1_HOST_HOIST=0 keeps the game's order */
extern int kh1_cmd_hoist;
/* 2026-11-16 (docs/first-district-gpu.md "Left", the 3D scene's splits; config.txt shcopy=, host KH1_HOST_SHCOPY): the
 * shadows share the slot capture (FBP 0x1B0): each one's off-screen pass, its capture into the slot, then its sprites on
 * the 3D target sampling the slot, so only the first shadow's passes can go ahead of the 3D scene (hoist: the 3D pass
 * samples what the next group draws).  With shcopy 1 (off by default since the Vita's 0.0.158 pair: docs/shadow-copies.md) every capture but the frame's last is followed by a
 * copy of the slot, whole, into a target of its own (the recorder's index for (slot, k): a pass with one draw, the
 * KH1_TFX_COPY shader at one texel a pixel, every channel as stored), and that shadow's sprites sample the copy; the
 * slot itself is drawn as before, so what it holds at any point is unchanged.  Then hoist moves every shadow's passes
 * ahead and the 3D target is one scene.  A capture is copied only when nothing between it and its last sprite writes
 * the slot (an upload or copy into it) and the tables have room; 0 keeps the game's passes as they are */
extern int kh1_cmd_shcopy;
extern u32 kh1_cmd_shcopy_why; /* the last frame's: 0 copied (or nothing to do), else which check stopped it (cmdbuf.c) */
#define KH1_SHCOPY_WHYS 24
extern u32 kh1_cmd_shcopy_whyn[KH1_SHCOPY_WHYS]; /* frames stopped by each check (2: fewer than two captures, the usual; 22: more than SHCOPY_MAX + 1) */
extern u32 kh1_cmd_shcopy_n, kh1_cmd_shcopy_frames; /* captures copied, frames with a copy */
extern int kh1_cmd_shcopy_max; /* 2026-12-13: config shcopymax=, the copies a frame (15, the most; 8 before) */
extern int kh1_cmd_shcopy_one; /* 2026-11-24: 1 (the default) frames capturing into several slots copy the busiest one's */
extern int kh1_cmd_shchain; /* 2026-12-14: config shchain=, 1 (the default) each capture drawn into its copy (one scene a shadow fewer) */
extern u32 kh1_cmd_shchain_frames, kh1_cmd_shchain_off, kh1_cmd_shchain_whyn[4]; /* frames chained; frames shcopy copied the old way instead */
extern int kh1_cmd_shatlas; /* 2026-12-15: config shatlas=, 1 (the default) a chained frame's copies one atlas scene (cmdbuf.c) */
extern u32 kh1_cmd_shatlas_frames, kh1_cmd_shatlas_whyn[8]; /* frames made so; why a chained frame was not */
extern u32 kh1_cmd_shatlas_sub[8]; extern char kh1_cmd_shatlas_dump[1024]; /* check 1 split; the first refused frame */
extern u32 kh1_cmd_shcopy_slots; /* frames with captures into more than one slot */
extern u32 kh1_cmd_shcopy_capmax; /* 2026-11-25: the most captures into one slot in a frame (22: more than 9, left alone) */
/* 2026-12-08 (cmdbuf.c grabjoin; docs/shadow-copies.md "The cloak's grabs"; config grabjoin=, host KH1_HOST_GRABJOIN):
 * Stealth Sneak's cloak grabs the whole 3D target into the slot before each cloaked part, which ends the 3D scene each
 * time (~11-14 scenes a frame).  1 (the default): a grab the same as the one before it (draw state, vertices, slot, 3D
 * target) with only draws on that 3D target between is dropped, and the 3D passes on its two sides joined, so every
 * part samples the first grab; shcopy leaves grabs out of its captures.  2: counted only.  0: the game's passes */
extern int kh1_cmd_grabjoin;
/* 2026-12-08 (cmdbuf.c; docs/shadow-copies.md "The cloak's grabs"; config grabcanvas=, host KH1_HOST_GRABCANVAS): 1 (the
 * default) a draw sampling a target with the view's margin (wtex) with no full-screen u stretch in force, its u a
 * texel coordinate (UV) under a REGION_CLAMP inside TW, reads the canvas's texels: s + the margin.  The cloak's grab
 * (u 0 .. 512 of the 3D target into the slot, its parts' S from the canvas) took the view's left 512 columns, canvas
 * -82.8 .. 429: the boss showed the scene 83 pixels to its left.  0: as before (texel 0 the view's left edge) */
extern int kh1_cmd_grabcanvas;
extern u32 kh1_cmd_grabcanvas_n;
extern u32 kh1_cmd_grabjoin_seen, kh1_cmd_grabjoin_n, kh1_cmd_grabjoin_frames, kh1_cmd_grabjoin_max;
/* 0.0.23: 1 a CLUT load from another target than the open pass's (the Dive's CLUTs at the display's pages, read back
 * ~14 times a picture) neither splits the pass (cmdbuf.c clut_cmd) nor ends its scene (gxmrec.c): the readback reads
 * a target none of the pass's draws write, and the next textured draw binds its palette again.  0 (the default, the
 * host's and gxm.c's) every such load splits as before.  config.txt rbjoin= (vitagl.c gives each readback its own
 * palette buffer, so the scene's earlier draws keep theirs) */
extern int kh1_cmd_rbjoin;
extern int kh1_cmd_fastrot;
extern int kh1_cmd_natvbbulk; /* 2026-11-03: 1 (the default) vb_join reads natvb's indices in bulk (cmdbuf.c) */
/* 2026-12-03 (natra-4, cmdbuf.c natjcrid): a map form payload's run id (0 none) and last sequence number, set by
 * pipes.c around kh1_cmd_native_jc; config natjcrid= (1 the default, 0 off, 2 the check mode) and its counts */
extern int kh1_cmd_natjcrid;
int kh1_cmd_jc_rid_ok(u32 rid, u32 n, u32 last); /* (natshort, 0.4.38: the next map payload taken by its id) */
extern const u32 *(*kh1_cmd_jc_recs)(void);       /* (natshort: that payload's records rebuilt, for the plain way) */
extern u32 kh1_cmd_jc_rid, kh1_cmd_jc_rid_last, kh1_cmd_jcrid_n[4];
extern int kh1_cmd_natjcown; /* (natra-5, cmdbuf.c: a natjc chunk's first run a draw of its own) */
extern u32 kh1_cmd_jcown_n[3];
extern int kh1_cmd_natjcspan; /* (natra-6, cmdbuf.c: natjc's chunks cut by their entries' span) */
extern u32 kh1_cmd_jcspan_n[2];
extern void (*kh1_cmd_mark)(int part); /* 2026-11-03: native()'s parts timed by the caller (cmdbuf.c), 0 none */
extern int kh1_cmd_tgtclamp;   /* 2026-11-12: a target's texture checked for uploads over the target's columns only (1) */
extern int kh1_cmd_natjoin;    /* 2026-11-01: 1 (the default) a native run joins the native draw before it (cmdbuf.c
                                * nat_join; config.txt natjoin=) */
extern u32 kh1_cmd_nat_joins;  /* runs joined so far */
extern u32 kh1_cmd_nat_nojoin[4]; /* runs not joined: no native draw just before; its cull mode or vertex kind; its state,
                                   * texture or palette; no room */ /* 2026-11-01: hoist moves commands by blocks, not swaps (config.txt recfast=) */
void kh1_cmd_init(KH1CmdRec *r, void *vmem, u32 vslot, void *umem, u32 uslot);
/* a primitive drawn in d / p: its n GPU vertices (v 0: counted, not written), sig as batch.h's */
void kh1_cmd_prim(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const KH1GpuVert *v, u32 n, u32 sig);
void kh1_cmd_prim_key(KH1CmdRec *r,const KH1DrawState *d,const KH1RenderPass *p,
                      const KH1GpuVert *v,u32 n,u32 sig,const KH1BatchKey *prepared);
/* 0.0.96 (cmdbuf.c primbulk; config primbulk=, host KH1_HOST_PRIMBULK): kh1_cmd_prims_ok says whether a primitive of
 * d / p would only join the open draw command (the batcher's kh1_batch_steady, the command a GS path draw); then
 * kh1_cmd_prims_put joins count primitives of nper vertices each (v, one after another) as kh1_cmd_prim would one at a
 * time.  0 when the ring has no room for them all (nothing done: draw them one at a time) */
extern int kh1_cmd_primbulk;
extern u32 kh1_cmd_primbulk_prims, kh1_cmd_primbulk_puts;
int kh1_cmd_prims_ok(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p);
/* 2026-11-14 (cmdbuf.c keymemo; config keymemo=, host KH1_HOST_KEYMEMO): the caller's draws up to the next call are all
 * in the state at d / p (the addresses it will pass): the batch key, the textured native draws' lin variant and its key
 * are then made once.  A caller that never calls it gets every key built as before */
extern int kh1_cmd_keymemo;
extern u32 kh1_cmd_keymemo_asked, kh1_cmd_keymemo_made, kh1_cmd_keymemo_bad;
void kh1_cmd_state(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p);
/* 2026-11-14 (cmdbuf.c natrecskip; config natrecskip=, host KH1_HOST_NATRECSKIP): 1 (the default) a native draw's first
 * primitive is not copied into the column group's record (never replayed); 0 as before */
extern int kh1_cmd_natrecskip;
extern u32 kh1_cmd_natrecskip_n;
/* 2026-11-12 (cmdbuf.c xjoin; config xjoin=, host KH1_HOST_XJOIN): 1 (the default) a GS path primitive whose batch opened
 * only for transfers between goes on in the open draw command when nothing between writes or reads a target or fills the
 * texture entry or palette slot it reads; 0 a command of its own, as before */
extern int kh1_cmd_xjoin;
extern u32 kh1_cmd_xjoin_hits, kh1_cmd_xjoin_no;
int kh1_cmd_prims_put(KH1CmdRec *r, const KH1DrawState *d, const KH1GpuVert *v, u32 nper, u32 count);
/* the native renderer (natdraw.h): a run's n GPU vertices (triangles; position, the matrix index in pad[0]) and its
 * nmat matrices (4 x 4 floats each, already folded with the screen mapping) as one draw command of its own (nothing
 * batched with it), culled by `cull` (KH1_NAT_CULL_*, with natdraw.h's KH1_NAT_LIN for P0's: the shader's lin) */
void kh1_cmd_native(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const KH1GpuVert *v, u32 n, const f32 *mats,
                    u32 nmat, u32 cull);
/* 2026-11-01: the same with the skinned vertex (vertex.h KH1GpuVertSk, natdraw.h KH1_NAT_SKIN): the command's skin set,
 * so gxmrec.h picks the KH1_VERT_SKIN variants */
void kh1_cmd_native_skin(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const KH1GpuVertSk *v, u32 n,
                         const f32 *mats, u32 nmat, u32 cull);
/* 2026-11-02 (natdraw.h natvb): a cached run's draw: n indices xi into the vertices xv (both in natvb's GPU memory,
 * read by the GPU, not copied into the ring), its nmat matrices at u_m[home ..] (the entry's home), seq its hand-over's
 * number (r->xseq).  It joins the cached draw before it when that one's matrices end at or before home
 * (kh1_cmd_natvbjoin): the indices of both then go into the ring as 32-bit ones into natvb's whole memory */
/* 2026-11-06: 1 when the run was drawn (joined, or a command of its own made), 0 when nothing was recorded */
int kh1_cmd_native_vb(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const KH1GpuVert *xv, const u16 *xi,
                      u32 n, const f32 *mats, u32 nmat, u32 home, u32 cull, u32 seq);
/* 2026-11-07 (natdraw.h "GPU-skinned P13 entries"): the same for an entry whose vertices are skin 1 KH1GpuVertSk or 2
 * KH1GpuVertSk4 (0 KH1GpuVert, kh1_cmd_native_vb): the draw's KH1Cmd.skin, so gxmrec.c picks the skinned variants.  It
 * joins only a cached draw of the same vertex size, its 32-bit indices counting vertices of that size from natvb's memory
 * (natdraw.c puts such an entry's vertices at a multiple of it) */
int kh1_cmd_native_vbs(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const void *xv, const u16 *xi, u32 n,
                       const f32 *mats, u32 nmat, u32 home, u32 cull, u32 seq, u32 skin);
/* 0.0.55 (docs/native-plan.md "Item A, first: the map's joined lists kept"; config natjc=, host KH1_HOST_NATJC): a map op
 * (P0's or the map form's, KH1_NAT_MAP_PROG) whose records are all cached batches' stubs is drawn as the record loop of
 * host/null/pipes.c r_native_op draws it (its culled lists, then its double-sided ones, each pass's stubs joined into
 * one draw while their entries are close enough), but the joined 32-bit index lists are kept across frames in GPU memory
 * of their own (kh1_natjc_mem, the vitaGL backend's), keyed by the records' words.  The next frame the same records (and
 * none of natvb's memory they name freed since: natdraw.h kh1_natvb_page_epoch) draw from the kept lists, with no join
 * a run.  The records are the op's segments (sp[i] the first record's words, sn[i] the records, 2 qwords each).
 * 1 when drawn so (*draws / *tris counted), 0 when the caller must draw it as before (nothing recorded then).
 * 2: check mode, each kept list compared with the one the joins write (kh1_cmd_natjc_bad) */
extern int kh1_cmd_natjc;
/* P2a: P0 descriptor hints; full record/page validation, current dynamic state. */
extern int kh1_cmd_jcplan;
extern u32 kh1_cmd_jcplan_hits, kh1_cmd_jcplan_misses, kh1_cmd_jcplan_records;
extern u8 *kh1_natjc_mem;   /* the kept lists' memory (0: natjc off), read by the GPU as an index buffer */
extern u32 kh1_natjc_bytes;
/* P1: startup-only capacity (4096 reference, 8192 default). Returns 0 on
 * unsupported values or after first cache initialization; never resets live data. */
int kh1_cmd_jc_capacity_set(u32 entries);
u32 kh1_cmd_jc_capacity(void);
/* Startup-only independent map/replay and chain arenas, default on. */
int kh1_cmd_jc_split_set(u32 split);
u32 kh1_cmd_jc_split(void);
u32 kh1_cmd_jc_metadata_bytes(void);
#include "jcdiag.h"
extern u32 kh1_cmd_natjc_ops, kh1_cmd_natjc_hits, kh1_cmd_natjc_made, kh1_cmd_natjc_stale, kh1_cmd_natjc_noroom,
    kh1_cmd_natjc_runs, kh1_cmd_natjc_bad, kh1_cmd_natjc_used, kh1_cmd_natjc_entries;
/* 2026-11-16 (docs/natjc-world-reset.md; config natjcworld=, host KH1_HOST_NATJCWORLD): natjc's memory (its map lists,
 * natjcb's and natbjk's) emptied when the game changes world (1, the default) or room (2); 0 keeps every list as before.
 * At the change every entry leaves the lookup and natbjk's entries stop being live; the arenas are emptied once
 * JC_KEEP frames have passed since a draw last read any of them (no frame in flight reads them then).  Until then no
 * list is looked up or made (the ops draw as with natjc off; kh1_cmd_natjc_waits counts them).  Resets done */
extern int kh1_cmd_natjcworld;
extern u32 kh1_cmd_natjc_resets, kh1_cmd_natjc_waits;
/* 2026-11-17 (docs/natjc-pool0-ahead.md; config natjcahead=, host KH1_HOST_NATJCAHEAD): when an allocation in pool 0
 * (map ops' and natjcb's lists) does not fit, the entries next in line leave the lookup together, a margin of N / 16 of
 * the pool's GPU bytes ahead of the head (default 4, 1-8), and are freed once JC_KEEP frames old; a hot one is made
 * again by its op.  0 off: only the head leaves the lookup, when an allocation needs it (as before).  Counts: entries taken
 * out of the lookup ahead, and freed ahead */
extern int kh1_cmd_natjcahead;
extern u32 kh1_cmd_natjc_ahead, kh1_cmd_natjc_aheadfreed;
/* natjc's frame count, the world it last saw (-1 none), the room-change count it read and whether a reset waits */
void kh1_cmd_jcworld_state(u32 *frame, s32 *world, u32 *seen, int *pending);
/* 0.0.63 (cmdbuf.c natjcb; config natjcb=, host KH1_HOST_NATJCB): renderer B's joined draws kept the same way: a draw
 * of cached runs that are a kept list's runs draws from the list with no index written; 2 checks each list used against
 * the runs' indices.  Draws from kept lists (their runs), lists kept, follows that diverged or stopped short, check
 * mode's differences, draws lost for ring room */
extern int kh1_cmd_natjcb;
extern u32 kh1_cmd_natjcb_hits, kh1_cmd_natjcb_runs, kh1_cmd_natjcb_made, kh1_cmd_natjcb_diverged, kh1_cmd_natjcb_short,
    kh1_cmd_natjcb_bad, kh1_cmd_natjcb_noroom;
int kh1_cmd_native_jc(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const u32 *const *sp, const u32 *sn,
                      u32 nsg, const f32 *mats, u32 nmat, u32 cull0, u32 cull1, u32 skin, u32 *draws, u32 *tris);
/* 2026-11-09 (natbjoin, host/null/pipes.c r_nat_chain): a renderer B chain's cached runs joined ahead of time: n 32-bit
 * indices xj (CPU memory, counting vertices of the entry's size from xv, as a joined draw's with natvbrel=1) copied into
 * the ring as one joined draw's (KH1Cmd.xi32), the chain's matrices at u_m[home ..] (nmat of them, unread slots zero).
 * It never joins the draw before it, and later cached runs may join it as they join a joined draw.  1 when drawn */
int kh1_cmd_native_bj(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const void *xv, const u32 *xj, u32 n,
                      const f32 *mats, u32 nmat, u32 home, u32 cull, u32 seq, u32 skin);
/* 0.0.68 (cmdbuf.c natbjk; config natbjk=, host KH1_HOST_NATBJK): natbjoin's joined indices kept in natjc's GPU memory.
 * kh1_cmd_jc_put writes n indices there once and gives the entry's number, its allocation number and its byte offset
 * (0 when off or no room); kh1_cmd_jc_live says whether that entry is still the one written (and keeps it for this
 * frame's draw); kh1_cmd_native_bjk draws as kh1_cmd_native_bj with the indices read from there (xj, the same indices in
 * CPU memory, for a draw that must copy its vertices: the wide view's sampled target) */
extern int kh1_cmd_natbjk;
extern u32 kh1_cmd_natbjk_put, kh1_cmd_natbjk_hits, kh1_cmd_natbjk_gone, kh1_cmd_natbjk_noroom;
int kh1_cmd_jc_put(const u32 *ix, u32 n, u32 *ent, u32 *gen, u32 *goff);
int kh1_cmd_jc_live(u32 ent, u32 gen);
int kh1_cmd_native_bjk(KH1CmdRec *r, const KH1DrawState *d, const KH1RenderPass *p, const void *xv, const u32 *xj, u32 xoff,
                       u32 n, const f32 *mats, u32 nmat, u32 home, u32 cull, u32 seq, u32 skin);
extern int kh1_cmd_natvbjoin;   /* 2026-11-02: 1 (the default) cached runs join as above; 0 a draw each */
extern u32 kh1_cmd_natvb_joins; /* cached runs joined so far */
extern u32 kh1_cmd_natvb_nojoin[4]; /* cached runs not joined: no cached draw just before; another cull mode, state,
                                      * texture or palette; a home before the draw's matrices' end; no room */
/* 0.0.98: exact reasons for kh1_cmd_natvb_nojoin[0].  These counters only
 * classify the existing early return; they do not change command ordering. */
enum {
    KH1_NATVB_BOUND_NO_CUR,
    KH1_NATVB_BOUND_DROPPED,
    KH1_NATVB_BOUND_UPLOAD,
    KH1_NATVB_BOUND_COPY,
    KH1_NATVB_BOUND_CLUT,
    KH1_NATVB_BOUND_TEXTURE,
    KH1_NATVB_BOUND_OTHER_CMD,
    KH1_NATVB_BOUND_SPLIT,
    KH1_NATVB_BOUND_HELD,
    KH1_NATVB_BOUND_KEPT,
    KH1_NATVB_BOUND_NO_NATIVE,
    KH1_NATVB_BOUND_INELIGIBLE,
    KH1_NATVB_BOUND_COUNT
};
extern u32 kh1_cmd_natvb_boundary[KH1_NATVB_BOUND_COUNT];
/* 0.0.99: sub-classification of KH1_NATVB_BOUND_CLUT.  The first three
 * entries are mutually exclusive and sum to every CLUT boundary. */
enum {
    KH1_NATVB_CLUT_NOOP,
    KH1_NATVB_CLUT_CPU_FILL,
    KH1_NATVB_CLUT_READBACK,
    KH1_NATVB_CLUT_SAME_SLOT,
    KH1_NATVB_CLUT_CHANGED_SLOT,
    KH1_NATVB_CLUT_SINGLE,
    KH1_NATVB_CLUT_REDUNDANT,
    KH1_NATVB_CLUT_STATE_COMPAT,
    /* 2026-11-29 (docs/gs-clut-readback.md "Joins across palette changes"): a changed slot after a single no-op CLUT
     * command whose draws pass every vb_join state check but the palette's; of them, a 4-bit texture, bilinear, and
     * sharing matrix slots with the draw before (home below its matrices' end) */
    KH1_NATVB_CLUT_PAL_COMPAT,
    KH1_NATVB_CLUT_PAL_P4,
    KH1_NATVB_CLUT_PAL_LINEAR,
    KH1_NATVB_CLUT_PAL_SHARED,
    KH1_NATVB_CLUT_COUNT
};
extern u32 kh1_cmd_natvb_clut[KH1_NATVB_CLUT_COUNT];
/* 0.0.100: producer of a kept-list boundary, followed by the same four
 * producers that pass every vb_join state check except xi32 == 2. */
enum {
    KH1_NATVB_KEEP_BJK,
    KH1_NATVB_KEEP_JC,
    KH1_NATVB_KEEP_JCB,
    KH1_NATVB_KEEP_UNKNOWN,
    KH1_NATVB_KEEP_BJK_COMPAT,
    KH1_NATVB_KEEP_JC_COMPAT,
    KH1_NATVB_KEEP_JCB_COMPAT,
    KH1_NATVB_KEEP_UNKNOWN_COMPAT,
    KH1_NATVB_KEEP_COUNT
};
extern u32 kh1_cmd_natvb_keep[KH1_NATVB_KEEP_COUNT];
/* 0.0.101: materialize an otherwise-compatible natjc kept list into the
 * frame ring and let vb_join append the incoming run. */
extern int kh1_cmd_natjcext;
extern u32 kh1_cmd_natjcext_lists, kh1_cmd_natjcext_bytes, kh1_cmd_natjcext_joins, kh1_cmd_natjcext_noroom;
extern int kh1_cmd_natvbrel;   /* 2026-11-08: 1 (the default) a joined draw's indices from its first entry; 0 natvb's start */
extern u32 kh1_cmd_natvb_far;   /* 2026-11-08: of the last, an entry before the draw's first or too far after it */
/* 2026-11-20 (#214, docs/native-map-renderer.md "Joined draws whose base moves back"): natvbreb=1 (the Vita's default;
 * cmdbuf.c's, the host's, is 0; host KH1_HOST_NATVBREB) joins a cached run whose entry is before the draw's first one
 * when the whole draw still spans fewer than 65536 vertices: the draw's base moves back to the run's entry and its
 * indices so far are raised by the distance.  0: such a run is a draw of its own (as before).  Counted: runs joined so,
 * and the far refusals by side (an entry before the draw's, one too far after it) */
extern int kh1_cmd_natvbreb;
extern u32 kh1_cmd_natvb_reb, kh1_cmd_natvb_reb_idx, kh1_cmd_natvb_far_before, kh1_cmd_natvb_far_after;
/* of the entries before the draw's that did not join: natvbreb off, the draw a kept list's in GPU memory (natjcb's,
 * natbjk's; natjc's map ops are copied into the ring by natjcext and join), its indices' bound not known (a natbjoin
 * chain's part drawn from the ring), too far */
extern u32 kh1_cmd_natvb_far_why[4];
#define KH1_CMD_VB_ENTRY_V 4096u /* the most vertices one natvb entry holds (natdraw.c: VB_MAX_V 1024, GUM_MAX_V 4096) */
/* 0.0.97: join a cached run whose matrix home overlaps the preceding draw only
 * when the overlapping matrices are identical. */
extern int kh1_cmd_natvboverlap;
extern u32 kh1_cmd_natvboverlap_hits, kh1_cmd_natvboverlap_diff;
/* a transfer or CLUT load, not recorded (batch.h's break only) */
void kh1_cmd_break(KH1CmdRec *r);
/* wide screen (2026-11-11): the full-screen u stretch in force for the draws that follow (KH1CmdRec.ustr; the view's
 * width in canvas sixteenths, 0 none); a change breaks the batch */
void kh1_cmd_ustretch(KH1CmdRec *r, s32 w);
/* session 127: TRXDIR dir (0 an upload, 2 a copy) with BITBLTBUF, TRXPOS and TRXREG: an UPLOAD or COPY command
 * (and the break) */
void kh1_cmd_upload(KH1CmdRec *r, u32 dir, u32 bb_lo, u32 bb_hi, u32 pos_lo, u32 pos_hi, u32 reg_lo, u32 reg_hi);
/* a CLUT load by TEX0 (lo, hi) into the palette cache's slot (-1 uncached), filled now or not: a CLUT command
 * (and the break); the next indexed draws bind the slot */
void kh1_cmd_clut(KH1CmdRec *r, u32 tex0_lo, u32 tex0_hi, s32 slot, int fill);
/* session 136: a draw's palette without a load (CLD 0 with another CSA, or a new frame's first indexed draw): the
 * CLUT buffer's entries for TEX0 (lo, hi) in the slot; a CLUT command as kh1_cmd_clut's, never read back */
void kh1_cmd_palette(KH1CmdRec *r, u32 tex0_lo, u32 tex0_hi, s32 slot, int fill);
/* the texture cache's answer for the next draw's TEX0: its entry (-1 not kept: a render target's texture, or
 * full), decoded now (a TEXTURE command of `texels` texels, before the draw) or not */
void kh1_cmd_texture(KH1CmdRec *r, u32 tex0_lo, u32 tex0_hi, s32 slot, int decoded, u32 texels);
/* a command as text: "draw ...", "upload 2000 bw 1 psm 00 16 x 16 at (0, 0)", "clut 3e00 slot 2 fill (from CLUT
 * pass)", ... */
const char *kh1_cmd_str(const KH1CmdRec *r, const KH1Cmd *c);
/* the commands that may be submitted now (those before a held column group, and not the open one) */
u32 kh1_cmd_ready(const KH1CmdRec *r);
/* the frame's vertices of a command */
const KH1GpuVert *kh1_cmd_verts(const KH1CmdRec *r, const KH1Cmd *c);
/* the frame ends: the passes' load / store decided (the previous frame's stores too), counted; then
 * kh1_cmd_reset_frame starts the next (the caller reads ncmd / cmd / npass / pass in between) */
void kh1_cmd_frame(KH1CmdRec *r);
void kh1_cmd_reset_frame(KH1CmdRec *r);
/* the run ends: the last frame's open stores counted */
void kh1_cmd_finish(KH1CmdRec *r);
/* a pass as text: "3D target (1a00) depth main: 4 cmds, load LOAD store STORE (sampled) depth load ..." */
const char *kh1_cmd_pass_str(const KH1CmdPass *p);
/* 2026-11-12 (host/port/drawstat.c; config drawstat=1, host KH1_HOST_DRAWSTAT=1): why a frame's draws are not one draw,
 * counted at its end (kh1_cmd_frame), and what reordering could give.  Opt-in */
enum { KH1_DS_KIND, KH1_DS_PIPE, KH1_DS_TEX, KH1_DS_PAL, KH1_DS_SAMPLER, KH1_DS_UNI, KH1_DS_SCISSOR, KH1_DS_MATS, KH1_DS_KEPT,
       KH1_DS_OTHER, KH1_DS_WHY_N };
enum { KH1_DS_BTW_UPLOAD, KH1_DS_BTW_COPY, KH1_DS_BTW_CLUT_FILL, KH1_DS_BTW_CLUT_RB, KH1_DS_BTW_CLUT_BIND, KH1_DS_BTW_TEXTURE,
       KH1_DS_BTW_N };
extern int kh1_cmd_drawstat;
extern u32 kh1_ds_frames, kh1_ds_draws, kh1_ds_first, kh1_ds_why[KH1_DS_WHY_N], kh1_ds_between[KH1_DS_BTW_N];
extern u32 kh1_ds_free, kh1_ds_sorted, kh1_ds_sorted_m, kh1_ds_nat, kh1_ds_nat_draws;
void kh1_cmd_drawstats(const KH1CmdRec *r);
/* the counts since the last call as one line ("drawstat=1: ..."), into b (at least 2048 bytes) */
void kh1_cmd_drawstat_line(char *b);
#endif

#endif
