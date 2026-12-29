/* The native map renderer's cell reader (docs/native-map-renderer.md, milestone M1).  A map cell's mesh A (P0) or
 * mesh B (P2 / P3) REF is the VIF1 stream the game sends for it: STCYCL, UNPACKs into VU memory, DIRECT packets with
 * the batch group's TEX0_2 / CLAMP_2, MSCNT to run the program on each batch.  kh1_natmap_cell reads that stream once
 * (no VU1, no GS) into its batches: each batch's vertices as the program reads them and its triangles by the native
 * renderer's rule (natdraw.c kh1_nat_tris0: the triangle ending at vertex j exists when the low half of j's flag word is
 * not 0; with 0x20 it is culled, listed with its first two vertices swapped when the flag is positive; else double
 * sided).  Checked against tools/vu/amesh_survey.py on every map file (tests/host/natmap_test.c).  Not part of the PS2
 * build. */
#ifndef PLATFORM_NATMAP_H
#define PLATFORM_NATMAP_H
#ifndef KH1_PS2

/* a vertex as the batch holds it: position (V4-32, w the strip flag word), colour (V4-8, as bytes), ST (V2-16, or V4-16
 * in mesh B whose w low half is the UV scroll index) */
typedef struct {
    u32 x, y, z, flag;    /* the position's words (floats' bits) and the strip flag word */
    u8 rgba[4];           /* the colour's bytes as unpacked (signed unless the UNPACK was USN: kept as bytes) */
    s16 s, t;             /* ST in 1/4096 */
    u16 scroll;           /* mesh B: the ST w's low half (the P3 scroll index), 0 in mesh A */
    u8 usn_col, pad;      /* the colour UNPACK's USN bit */
} KH1NatMapVert;

/* the state a batch draws with: the last DIRECT's TEX0_2 / CLAMP_2 (0 / 0 before any) and its GIF tag's PRIM */
typedef struct {
    u32 tex0_lo, tex0_hi, clamp_lo, clamp_hi;
    u32 prim;   /* the tag's PRIM (TRISTRIP, IIP, TME, FGE, ABE, AA1, CTXT2) */
} KH1NatMapMat;

enum { KH1_NATMAP_CULLED, KH1_NATMAP_DOUBLE }; /* a triangle list's kind */

typedef struct {
    KH1NatMapMat mat;
    u32 tag[4];          /* its GIF tag as VU memory held it (the low words a native record's first qword: natdraw.c;
                          * word 3 the clipped fans' template, what P0 leaves in qw48.y) */
    const u32 *direct;   /* the last DIRECT before its MSCNT: its qwords in the stream (0 none), ndirect of them */
    u32 ndirect;
    u32 v0, nv;          /* its vertices in the output's vertex array */
    u32 t0[2], nt[2];    /* its triangles (3 indices each, relative to v0) by kind, in the output's index array */
    u32 w0, w1;          /* (C4) its own words in the stream: from after the previous MSCNT (or a DIRECT before its
                          * first unpack) to its MSCNT, or to the DIRECT after its unpacks; w0 == w1: none (not
                          * walked on its own) */
    u32 w2, w3;          /* (C4) and from after that DIRECT to after its MSCNT (w2 == w3: no DIRECT inside) */
    u32 clwl, clwl2;     /* (C4) STCYCL as the first word of each run (w0, w2) finds it: cl | wl << 8 */
} KH1NatMapBatch;

typedef struct {
    KH1NatMapVert *vert; /* the caller's arrays and their capacities */
    u16 *idx;
    KH1NatMapBatch *batch;
    u32 vcap, icap, bcap;
    u32 nv, ni, nb;      /* filled */
    u32 directs, tex0s;  /* DIRECT packets read, TEX0_2 writes among their A+D */
    u32 cl, wl;          /* STCYCL as the stream leaves it */
    u32 sphere;          /* mesh B batches with a vertex of scroll index 0x11 (P3's sphere map: nd_23_build hands those to
                          * the program, so the native renderer leaves such a cell to today's path) */
} KH1NatMapCell;

enum {
    KH1_NATMAP_OK,
    KH1_NATMAP_CODE,     /* a VIF code the map streams do not use */
    KH1_NATMAP_LAYOUT,   /* an UNPACK other than the two layouts, a masked one, or a filling write cycle */
    KH1_NATMAP_SHAPE,    /* a batch whose vertex count is not its UNPACKs', or a vertex not written */
    KH1_NATMAP_ROOM,     /* the caller's arrays are full */
    KH1_NATMAP_END,      /* the stream runs past its qwc, or UNPACKs after the last MSCNT */
    KH1_NATMAP_GIF       /* a DIRECT's GIF packet it does not read (REGLIST, IMAGE) */
};

/* reads the qwc qwords at data (a cell's mesh REF; mesh_b 1 for a mesh B one) into o, which it resets first; returns
 * KH1_NATMAP_OK or the reason it stopped (o then holds what was read before it) */
int kh1_natmap_cell(const u32 *data, u32 qwc, int mesh_b, KH1NatMapCell *o);

/* ---- M2: a room's static geometry (docs/native-map-renderer.md).  Vertices in the map form the native renderer's map
 * shaders read (natdraw.c put3: position, ST before the UV scroll, q 1, the colour as P0 / P2 / P3 scale it, F 0 (the
 * shader's A + B / w; P0's constant F is A = the I register, B = 0), matrix 0 with the lin bit, the scroll index), and
 * per cell its runs: one per batch and triangle list, in the cell's order, each a material and an index range of
 * absolute 32-bit indices into the room's vertices */
#include "platform/vertex.h"
typedef struct {
    u32 tex0_lo, tex0_hi, clamp_lo, clamp_hi, prim;
    u8 mesh_b, list, pad[2]; /* list: KH1_NATMAP_CULLED / KH1_NATMAP_DOUBLE */
} KH1NatMapMatKey;
typedef struct {
    u32 mat, i0, ni; /* material number, first index, indices */
} KH1NatMapRun;
typedef struct {
    KH1GpuVert *vert;
    u32 *idx;
    KH1NatMapMatKey *mat;
    KH1NatMapRun *run;
    u32 vcap, icap, mcap, rcap;
    u32 nv, ni, nm, nr;
} KH1NatMapRoom;
void kh1_natmap_room_reset(KH1NatMapRoom *r);
/* one vertex in the map form, its colour scaled by sc (P0: vf31, P2 / P3: vf27) as nd0_vert does */
void kh1_natmap_vert(const KH1NatMapVert *v, const f32 *sc, KH1GpuVert *o);
/* cell c (read by kh1_natmap_cell) appended: its vertices converted with sc, its runs from *run0 (count *nrun); 0 when
 * the room's arrays are full (nothing appended) */
int kh1_natmap_room_cell(KH1NatMapRoom *r, const KH1NatMapCell *c, int mesh_b, const f32 *sc, u32 *run0, u32 *nrun);

/* ---- M3a: the shadow mode (config natmap=1; docs/native-map-renderer.md).  Each grid chain the walk is about to walk
 * (dmawalk.c: kind 0 P0's, 1 P2's, 2 P3's; tags as the walk read them, its three set-up tags first, then a REF a visible
 * cell) has its cells found in the room (built at their first sighting, the room started again when natgrid's generation
 * moves) and its runs gathered as the native draw would gather them: by material for P0 / P2, in the game's order with
 * the same material joined for P3.  Nothing is drawn from it: the chain is walked as before.  The counters say what the
 * native path would do and what that preparation costs */
extern int kh1_natmap;
typedef struct {
    u32 chains[3], cells, hits, built, refused, sphere, full, resets;
    u32 draws, indices;      /* what the native draws would be: one per material (P0 / P2) or joined run (P3) */
    u32 us, build_us;        /* the shadow work's time (resolving and gathering), of it the builds' */
    u32 room_v, room_i, room_m, room_cells; /* the room now */
    /* M3b step 2 (natmap=2): P0 chains drawn natively; their cells drawn natively / left to the walk (across or behind the
     * near plane, refused, not laid out); groups (DIRECT states) and payloads handed over; chains left to the walk because
     * the VU was not ready, the room's key (vf31, F) differed, or the GPU had not passed the last room's draws yet */
    u32 drawn, ncells, wcells, groups, ops, notready, keymiss, pending;
    /* M4 (natmap=3): P2 / P3 cells offered (by kind - 1), drawn here, left to natgrid / the walk, payloads handed over */
    u32 c23[2], n23[2], w23[2], ops23;
    u32 bybatch23; /* of the cells drawn, those whose whole bounds crossed a plane but every batch's did not */
    /* natp2sort (#156): P2's batches held and handed over grouped by DIRECT; flushes, the DIRECT groups they sent, the
     * batches drawn from the room and the cut ones (C4) walked in their group */
    u32 p2flush, p2groups, p2batches, p2cut;
    /* (#153, natmapsc=1) P0 chains / P2 / P3 cells drawn with a colour scale not 1 (the shader's); cells walked
     * because a signed colour byte >= 0x80 under such a scale is not the shader's; chains walked because the scale
     * is not one the shader gives (a lane negative, not finite, 65536 or more) */
    u32 scdraw, scsign, scbad;
} KH1NatMapStats;
extern KH1NatMapStats kh1_natmap_stats;
/* (#153, config natmapkey=1, diagnostic, off by default): the room's key (P0: vf31 and F; P2 / P3: vf27) watched chain by
 * chain.  By kind (0 P0, 1 P2, 2 P3): chains whose key was read, of them those whose key was not the room's, not the
 * previous chain's of the kind, the room's again right after one that was not (a flip back); the differing chains by part
 * (colour scale x, y, z, w; F); a few samples (the room's key and the chain's: 4 lanes' bits, then F) a window */
extern int kh1_natmap_keydiag;
#define KH1_NATMAP_KEY_SAMP 6
typedef struct {
    u32 chains[3], differ[3], step[3], back[3], part[3][5];
    u32 nsamp;
    struct { u32 kind, frame, room[5], now[5]; } samp[KH1_NATMAP_KEY_SAMP];
} KH1NatMapKeyDiag;
extern KH1NatMapKeyDiag kh1_natmap_keyd;
/* (#153, config natmapsc=1, the default; 0 as before: the scale built into the room, which a new scale starts again)
 * the room built with colour scale 1; the chain's scale (P0's vf31, P2 / P3's vf27) and P0's F handed over with each
 * draw (vu1.h kh1_vu1_map_sc), the map shader applying them (shadergen.c, natdraw.h KH1_NAT_MAP_SC) */
extern int kh1_natmap_sc;
extern int kh1_natmap_sctest; /* (#153, config natmapsctest, a test) the scale natmap reads tinted (1) or pulsed (2) */
void kh1_natmap_shadow(int kind, const u32 (*tags)[2], u32 ntags, u32 gen);
/* ---- C2 (docs/native-map-renderer.md): a grid chain's set-up as the game wrote it.  Its tags 0 / 1 (REFs into
 * grideff.c func_00107ec0's buffer: STCYCL 1,1 then UNPACK V4-32 8 to qw 0, and 40 to qw 8) read in place: q gets the 48
 * qwords the VU would hold after them.  0 when the chain is not of that shape */
int kh1_natmap_setup(const u32 (*tags)[2], u32 ntags, u32 (*q)[4], u32 *codes);

/* ---- T1 (docs/native-map-renderer.md "The map's textures natively", config natmapt1=1, diagnostic): on the GS worker
 * (host/null/pipes.c), the CLUT loads inside natmap's DIRECTs and the lookups of the TEX0 they leave, counted apart, and
 * the room's map textures (each TEX0: its lookups, those that decoded, the texsrc binding that is exactly it, if any:
 * its source address and bytes).  dmawalk.c marks natmap's DIRECTs on the GS queue (kh1_pipes_t1_mark) */
#define KH1_PIPES_T1_TEX 256
typedef struct { u32 lo, hi, lookups, decodes, src, bytes; } KH1PipesT1Tex;
typedef struct {
    u32 clut_n, clut_skipped, clut_us, tex_n, tex_dec, tex_us;
    u32 rooms, ntex;
    KH1PipesT1Tex tex[KH1_PIPES_T1_TEX];
} KH1PipesT1;
extern int kh1_natmapt1;
extern KH1PipesT1 kh1_pipes_t1;
void kh1_pipes_t1_mark(u32 on);
/* (the room's cell data range, natmap.c: the lowest and highest cell address seen, for T1's source addresses) */
extern u32 kh1_natmap_cells_lo, kh1_natmap_cells_hi;

/* ---- C4 (docs/native-map-renderer.md, natmapc4=1): a P2 / P3 cell with a batch a z plane cuts is no longer left whole
 * to the walk: its inside batches are drawn from the room and each cut batch's own words (kh1_natmap_batch_words) are
 * walked through dmawalk.c's hook, in the cell's order, so nd_23 (main's clipping) draws it as before.  Counts: cells
 * drawn that way, batches walked in them */
extern int kh1_natmap_c4;
extern u32 kh1_natmap_c4_cells, kh1_natmap_c4_walked;
extern void (*kh1_natmap_walk_words)(void *ctx, const u32 *w, u32 n, u32 clwl);
/* ---- C5 (docs/dma-vif-native.md 1c, natmapc5=1, the default): a P2 / P3 batch a z plane cuts is drawn from the room
 * whole, the GPU clipping it as it clips P0's, when no point of it is past the far plane (kh1_vu1_map23_far_ok); only
 * those past the far plane go to C4.  No walk of its words, no nd_23.  Counts: cells across a plane drawn whole by their
 * box alone, batches drawn whole after their own test */
/* ---- natfar (docs/dma-vif-native.md step 4a, config natfar=, host KH1_HOST_NATFAR; 1 the default): the map's two far
 * meshes (P4: renderer A's chain REF program, matrix, projection, header, then a REF of 512 qwords or more into the map
 * file, END) drawn from natmap's room.  The block (its texture uploads inline: DIRECT with IMAGE packets) is read once into
 * a plan: its DIRECTs in order, each batch a stub in natmap's GPU reserve with P4's rule (every triangle double-sided),
 * its F and colour scale (P0's: I and vf31, from the VU the chain's set-up just left) baked in.  Each send after: the
 * DIRECTs handed on (direct) and the batches between them as one P4 payload each run (vu1.c kh1_vu1_far_draw), the PATH1
 * marks their MSCNTs put (path1).  0: not taken (the walk does the block); 1 drawn, with the STCYCL it leaves.
 * natfar=2 (the default): also the chains of that shape whose program is P2 (renderer A's fogged objects): the map
 * form from the room, P2's state from the VU (kh1_vu1_map23_ready, kind 1), drawn only when every batch is inside the
 * planes (else walked: nd_23's clipper), the colour scale baked in; p2 counts them, planes the ones walked for it */
extern int kh1_natfar;
typedef struct {
    u32 drawn, built, refused, notready, key, stale, batches, directs, runs, p2, planes;
    u32 r_full, r_read, r_gpu, r_changed; /* #290: refused for the 8-plan table full, a block the reader cannot read,
                                           * natmap's reserve full, a block whose words changed (or failed natfarclip's
                                           * check) */
    u32 evicted;                          /* #290: plans idle for 512 calls replaced by a new block (the table full) */
    u32 r_marked; /* #323 (2026-12-16): refused because an earlier call marked the block the walk's (state 2) */
} KH1NatFarStats;
extern KH1NatFarStats kh1_natfar_stats;
/* ---- natfarclip (#290; 1 the default): natfar=2's P2 blocks with a batch the z
 * planes cut were all walked (planes above: the final boss's arena, 122-170 a 2 s window, ~1.2-1.3 s of P2 VU1 on the
 * game thread).  Now such a batch is drawn whole from the room, the GPU clipping it at the near plane as natmapc5 draws
 * the map's cut batches, when none of it is past the far plane (kh1_vu1_map23_far_ok on its box, then on its vertices,
 * kept on the CPU for P2 blocks: NF_VERTS, through vu1.c kh1_vu1_map23_far_ok_xyz); a block with a batch past the far
 * plane is still walked (planes).  natfar's plan table holds 16 blocks (8 before: the arena's ~10 a frame), a plan idle
 * for 512 calls giving its place to a new block when it is full (before: refused until the room's reset).
 * kh1_natfar_clip: 0 as before; 1 on; 2 check mode: on, and each block drawn that way is read again from its words
 * (its DIRECTs, batches, positions and bounds the plan's; each cut batch free of the far plane by its own vertices),
 * a difference sending the block to the walk from then on (counted in bad and in refused).  Host KH1_HOST_NATFARCLIP;
 * the Vita's config natfarclip= (#298), or natfar=, which wins (3: natfar=2 with natfarclip 0; 4: with 2), its log's
 * "P2 across a plane" counting only the blocks walked for the far plane.  The host prints a natfarclip= line at exit */
extern int kh1_natfar_clip;
typedef struct {
    int mode;                    /* the mode last in force */
    u32 blocks, batches, far;    /* P2 blocks drawn with cut batches, those batches; blocks walked for the far plane */
    u32 checked, bad, chk_b;     /* (check mode) blocks read again, differing, batches compared */
    u32 nocopy;                  /* P2 batches without a CPU copy (the pool full: their box alone decides) */
} KH1NatFarClipStats;
extern KH1NatFarClipStats kh1_natfar_clip_stats;
int kh1_natfar_block(const u32 *data, u32 qwc, u32 gen, void *ctx, void (*direct)(void *ctx, const u32 *q, u32 n),
                     void (*path1)(void *ctx, u32 n), u32 *cl, u32 *wl);
extern int kh1_natmap_c5;
extern u32 kh1_natmap_c5_cells, kh1_natmap_c5_batches;
/* (codes, C2 step 2: when not 0 (14 words), also tag 0's last two words NOPs and tag 1's last six words codes that take
 * no data (MSCAL, BASE, OFFSET, NOP), which it gets in codes[0..5]; C3: tag 2's eight words in codes[6..13] when they are
 * STCYCL 1,1; UNPACK V4-32 1 +TOPS; the GIF tag; MSCNT; NOP, else codes[6] = 0) */

/* ---- M3b step 1 (natmap=2; docs/native-map-renderer.md): the room in GPU memory.  The top kh1_natmap_reserve_mb MiB of
 * natvb's arena (kh1_natvb_mem, natdraw.c, which leaves it out of its own ring) hold, per built mesh A batch, a block as
 * natdraw.c kh1_natvb0_learn lays an entry out: the batch's vertices in put0's form (F the room's) then its indices as
 * u16 relative to them, the culled list then the double-sided one, the block 32-byte aligned, the indices copied into
 * natvb's CPU mirror (kh1_natvb_ixm); and the batch's 2-qword KH1_NAT_VB stub as kh1_natvb0_learn writes it (word 3 of
 * the second qword left for the hand-over's sequence number).  The room's GPU part is laid out again (its pages' natjc
 * epochs moved) when the room is */
extern u32 kh1_natmap_reserve_mb;
/* the bytes natvb's ring leaves at its arena's top: the reserve when natmap is 2 or more and the arena is more than twice
 * it, else 0 */
u32 kh1_natmap_reserve(u32 arena_bytes);
typedef struct {
    u32 gpu_used, gpu_bytes, stubs, gpu_full; /* the reserve's bytes laid out, its size, batches with a stub, refusals */
} KH1NatMapGpu;
extern KH1NatMapGpu kh1_natmap_gpu;
/* a built cell's stubs (2 qwords each, one per batch), 0 / 0 when it has none (not natmap 2, or the reserve full) */
const u32 (*kh1_natmap_cell_stubs(const u32 *data, u32 qwc, int kind, u32 *n))[4];

/* ---- M3b step 2 (natmap=2): P0's chain drawn from the room.  dmawalk.c calls kh1_natmap_draw at the chain's first REF
 * (its three set-up tags walked: the VU holds the chain's matrix, F and vf31).  Each REF a visible cell: found or built
 * (vertices with this vf31 and F, the room's key), and drawn natively when every batch has a stub and its bounds are wholly
 * in front of P0's near plane; handled[i] is then 1 and the walk leaves tag i out.  The natively drawn batches are grouped
 * by their DIRECT packet's content (as natgrid's sort groups them), each group handed over as natgrid's sorted flush does:
 * the DIRECT by reference (direct()), the PATH1 count (path1()), one P0 payload of the group's stubs (vu1.c
 * kh1_vu1_map_draw); the group of the chain's last REF goes last, its last batch last.  Returns 1 when it drew, 0 when the
 * chain is left whole to the walk.  *tail: when the chain's last REF was drawn here, what the walk must leave after the
 * cells it walks (the last DIRECT again, qw48.y, STCYCL), as walking the chain would have left them */
typedef struct {
    int last_native;     /* the chain's last REF drawn here */
    const u32 *direct;   /* its last batch's DIRECT (qwords, n of them) */
    u32 ndirect, tw, cl, wl;
} KH1NatMapTail;
int kh1_natmap_draw(const u32 (*tags)[2], u32 ntags, u32 gen, u8 *handled, void *ctx,
                    void (*direct)(void *ctx, const u32 *q, u32 n), void (*path1)(void *ctx, u32 n), KH1NatMapTail *tail);

/* ---- M4 (natmap=3; docs/native-map-renderer.md "M4"): P2's and P3's cells from the room, one REF at a time where natgrid
 * replays them (dmawalk.c), so the translucent layer keeps the game's order.  A cell found or built (the map form,
 * vf27 the key), wholly inside the chain's z planes (the VU's box test), is drawn here: its batches joined to the run
 * held so far while their DIRECT is the same (natgrid's merge), a new DIRECT ending the run and handed on; 1, with the
 * cell's STCYCL. 0: natgrid or the walk takes the cell (the run held so far handed over first, the GS state theirs
 * after). kh1_natmap23_flush hands the held run over (natgrid.c's flush calls it before its own) */
int kh1_natmap23_cell(const u32 *data, u32 qwc, int kind, u32 gen, int first, void *ctx,
                      void (*direct)(void *ctx, const u32 *q, u32 n), void (*path1)(void *ctx, u32 n), u32 *cl, u32 *wl,
                      u32 *nb, u32 *nd);
void kh1_natmap23_flush(void);
/* Render A, P3 order only. 0 reference, 1 reuse, 2 compare and submit reference. */
extern int kh1_natmap_p3memo, kh1_natmap_p3prof;
/* Render A, P3 sorter cost only. 0 reference, 1 integer look-back, 2 both compared. */
extern int kh1_natmap_p3fast;
/* rap3layer (#548), P3 in layers: 1 the order with fewer runs of it and natp3sort's, 0 natp3sort's alone (natmap.c). */
extern int kh1_natmap_p3layer;
void kh1_natmap_p3layer_summary(char *line, u32 bytes);
/* natp3list: a chain's P2 / P3 cells under one set of checks and one clock read (natmap.c). 0 off, 1 on, 2 check. */
extern int kh1_natmap_p3list, kh1_natmap_ph23;
extern u32 kh1_natmap_l23[4];
void kh1_natmap23_list_begin(void);
void kh1_natmap23_list_end(void);
/* natp0fast: P0's hash and stubs read ahead, its payloads' run ids kept by natmapmemo (natmap.c). 0 off, 1 on, 2 check. */
extern int kh1_natmap_p0fast;
extern u32 kh1_natmap_p0n[5];
void kh1_natmap_p3_summary(char *line, u32 bytes);

/* ---- natp2sort (#156, config natp2sort=1 the default; host KH1_HOST_NATP2SORT): P2 is mesh A with fog, opaque (its
 * PRIM has no ABE on every map of the disc), so its order does not matter to the picture, as P0's does not.  With it on,
 * kh1_natmap23_cell holds a P2 cell's batches instead of handing them over in the game's order, and kh1_natmap23_flush
 * (the chain's end, or before anything natgrid or the walk does in it) hands them over grouped by their DIRECT: each
 * distinct DIRECT once, then all its batches as runs, the group of the last batch held last and that batch last, so the
 * GS state left is the walk's.  A batch a plane cuts (C4) is walked in its group, in its place there.  The 100 Acre
 * Wood's P2 changes texture at almost every batch (~800 a picture); grouped, a chain has one DIRECT per texture state.
 * 0: in the game's order, a DIRECT at each change, as before */
extern int kh1_natmap_p2sort;

#endif
#endif
