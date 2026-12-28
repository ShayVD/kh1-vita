#ifndef PLATFORM_NATDRAW_H
#define PLATFORM_NATDRAW_H

#include "platform/cmdbuf.h"

/* The native renderer (docs/native-renderer.md): port code, not game code.  With it on, a VU1 program the port
 * knows is not run: its run's record stream (the matrices and the untransformed vertices the game's chains
 * unpacked into VU1 memory) is handed to the GS worker and the recorder as one "native run", and the GPU's vertex
 * shader does what the program did per vertex (the matrix, the divide by w, the screen mapping).  So the game
 * thread does no VU1 arithmetic for it, the GS worker no per-vertex GIF decode, and the GPU thread no per-vertex
 * conversion or per-triangle batching: a run is one draw command.
 *
 * Stage 1 is P18 (renderer B's rigid, flat-coloured, back-face-culled program: Sora in Dive to the Heart).  The
 * payload a run hands over (u32 words, whole qwords):
 *
 *   qword 0   KH1_NAT_MAGIC | program, the records, the matrices, the records' length in qwords
 *   qword 1   RGBA (vf01's four bytes), F (vi12 >> 4), 1 when every vertex has ADC (vi12's bit 15: nothing drawn),
 *             1 when a back face is dropped (vi13's bit 15: P18's cull)
 *   records   a qword (the GIF tag's two low words, the vertex count n, the strip's starting parity: P18's
 *             h[3]), then n vertices of 2 qwords: (x, y, z, the matrix's index in this run), (s, t, q, 0)
 *   matrices  4 qwords each: the VU's columns (vf05-08 / vf12-15 / vf19-22 as loaded: c = col0 x + col1 y +
 *             col2 z + col3 w), raw VU floats
 *
 * A record is a TRISTRIP of n vertices.  P18 drops the triangle that ends at vertex j (ADC) when the z of the
 * cross product of its two screen edges, the operands swapped by the parity (h[3] + j) & 1, is negative: in
 * screen space (y down) that keeps the triangle (p[j-2], p[j-1], p[j]) with a signed area >= 0 at odd parity, and
 * its mirror at even.  kh1_nat_tris lists each strip's triangles with the even ones' first two vertices swapped,
 * so every triangle drawn has the same winding rule: kept when cross(p1 - p0, p2 - p0) >= 0 in window
 * coordinates (y down), which the GPU's cull mode does (KH1_NAT_CULL_*).
 *
 * The GPU vertex is vertex.h's KH1GpuVert with x, y, z the position as the game sent it, s, t, q the
 * texture coordinate as sent (P18 multiplies all three by Q; the GPU's perspective-correct interpolation and the
 * fragment shader's S / Q divide give the GS's per-pixel result), rgba and f the run's, and pad[0] the matrix
 * index.  The vertex shader (shadergen.h, the native variants KH1_VERT_NAT + vertex.h's index) reads 4 rows a
 * matrix from the uniform u_m: clip = F x (x, y, z, 1), with F = N x M folded on the CPU per run (kh1_nat_fold),
 * N the screen mapping vertex.h's kh1_vertex_of applies to the GS's XYZ (XYOFFSET, the half pixel, the margin
 * and scale, the pass's 2 / w - 1) as a matrix acting on M's result before the divide, and z's depth.h scale;
 * the shader clamps z to 0 .. w (the GS clamps Z, a GPU would clip).  Not part of the PS2 build. */
#ifndef KH1_PS2
#define KH1_NAT_MAGIC 0x4E415400u /* "NAT" + the program's number */
#define KH1_NAT_MATS 64            /* matrices a native draw command reads (u_m's 256 rows).  2026-11-16: 64, was 32;
                                    * Destiny Islands' heavy view kept 6,402 draws a window apart only for their
                                    * matrices, all within 64 together (drawstat).  64 is the most a vertex's matrix
                                    * index can name: its byte's bit 7 and bit 6 are flags (KH1_NAT_MI_TOP) */
#define KH1_NAT_VERTS 16384        /* GPU vertices a native run lists at most (3 a triangle) */
enum { KH1_NAT_CULL_NONE, KH1_NAT_CULL_CCW, KH1_NAT_CULL_CW };
/* 2026-10-31: or'd into kh1_cmd_native's cull: the vertices carry mi's bit 7 (P0's): colour and fog straight across
 * the screen (drawstate.h lin) and z not clamped */
#define KH1_NAT_LIN 0x80u
/* 0.0.27: a P0 payload's F word (header qword 1, x) when each vertex carries its own F (P2 / P3, vu1_draw.h nd_23):
 * the vertex's q word holds F (0-255) and q is 1 (natdraw.c put0) */
#define KH1_NAT_FOGV 0x100u
/* 2026-12-17 (natshort, 0.4.38; vu1.c map_short, pipes.c sr_fix): a map form payload's header word 6 (qword 1, z) when
 * it was handed over without its records (its run id in word 5 and last sequence number in word 7 name them: natmap.c
 * kh1_natmap_rid_recs), and when it carries them for the check mode's compare */
#define KH1_NAT_SHORT 0x53480001u
#define KH1_NAT_SHORTCHK 0x53480002u
/* 2026-11-12 (natp23far, vu1_draw.h): in such a vertex's F word (above its 8 bits), the program's Z for it is negative
 * (past the far plane), which the GS clamps to its format's largest; natdraw.c put0 sets KH1_NAT_MI_TOP in its mi, and
 * the vertex shader puts its z at that largest depth (shadergen.c: w x (1 - 2^-24), Z24's) */
#define KH1_NAT_FTOP 0x100u
#define KH1_NAT_MI_TOP 0x40u
/* 2026-11-14 (natp23lift, vu1_draw.h z23_clip; docs/di-decal-lift.md): in such a vertex's F word, the vertex belongs to
 * a triangle nd_23_build clipped at the near plane (a fan's record: new points, so not the triangle the surface under
 * it is drawn from, and its depth no longer ties with that surface's on a float depth buffer).
 * 2026-11-15 (docs/di-decal-lift.md "The lift as a second matrix"): with KH1_NAT_LIFTOK in kh1_nat_tris0's f (pipes.c:
 * the draw tests GEQUAL and writes no Z, vertex.h's zlift rule) natdraw.c put0 gives such a vertex the matrix index in
 * f's bits 16-20 instead of 0, and pipes.c puts kh1_nat_lift_mat's matrix there: the draw's own with the depth of a
 * point a fraction kh1_nat_lift_k of its distance nearer the eye (the same x, y and w, so the same pixels).  The size
 * is config natp23lift= (kh1_nat_lift_set): 0 off, 1 the default (2^-KH1_NAT_LIFT_DEF), 2 .. 30 2^-n, -1 the check
 * mode (kh1_nat_lift_top: the fans at the largest depth, in front of everything, to tell a depth fault from another).
 * Was (0.6.50, 0.6.51) mi's bit 5 and a raise in the vertex shader that stopped at w: the fan's points on the near
 * plane are at z = w, so they were never raised, and the lift fell to nothing towards the camera */
#define KH1_NAT_FLIFT 0x200u
#define KH1_NAT_LIFTOK 0x200u
#define KH1_NAT_LIFT_DEF 10
extern f32 kh1_nat_lift_k;   /* the fraction (0: no lift) */
extern int kh1_nat_lift_top; /* the check mode */
extern u32 kh1_nat_lift_put; /* vertices put0 gave the lifted matrix or the largest depth (the GPU thread's count) */
extern f32 kh1_nat_lift_ab[2]; /* the last matrix's A and B (depth = A + B / w), for the log */
void kh1_nat_lift_set(int n);
/* out: the folded matrix m (16 floats, kh1_nat_fold's) with its z row moved by kh1_nat_lift_k */
void kh1_nat_lift_mat(const f32 *m, f32 *out);

/* 2026-11-01: GPU skinning (docs/native-renderer.md "P13's two-bone vertices on the GPU", config natskin): a record
 * whose word 3 has KH1_NAT_SKIN (P13's, with natskin on) has 3 qwords a vertex: (x1, y1, z1, mi1 | mi2 << 16),
 * (s, t, q, w1), (x2, y2, z2, w2), the two bones' pre-weighted positions as P13 reads them (w the weight) and their
 * matrices' indices in the run; a one-bone vertex has mi2 = mi1 and the second position 0.  The vertex shader sums
 * u_m[mi1] x p1 + u_m[mi2] x p2, which is P13's sum before its divide.  A record's length in qwords is
 * KH1_NAT_REC_QW (records without the bit: 2 qwords a vertex, as before) */
#define KH1_NAT_SKIN 0x10000u
/* 2026-11-02: a cached record (natvb below): 2 qwords, the record's own first qword (word 3's KH1_NAT_VB set), then the
 * entry's vertices, the record's first index, its index count and the hand-over's sequence number */
#define KH1_NAT_VB 0x20000u
/* 2026-11-02 (natvbjoin): a cached record's index count word (its second qword's word 2) also carries the entry's home:
 * its vertices' matrix indices are the run's own plus home, so the run's matrices go at u_m[home ..], and runs of
 * entries with homes after each other share one draw (cmdbuf.c vb_join) */
#define KH1_NAT_VB_COUNT(w) ((w) & 0xFFFFFFu)
#define KH1_NAT_VB_HOME(w) ((w) >> 24)
#define KH1_NAT_REC_QW(r) ((r)[3] & KH1_NAT_VB ? 2u : 1u + (r)[2] * ((r)[3] & KH1_NAT_SKIN ? 3u : 2u))
/* 2026-11-07 (natvb13=2 / 3, "GPU-skinned P13 entries" below): a cached record's word 3 also says its entry's vertex
 * form: 0 KH1GpuVert, 1 KH1GpuVertSk (two bones), 2 KH1GpuVertSk4 (four), drawn with that kind (cmdbuf.h
 * kh1_cmd_native_vbs) */
#define KH1_NAT_VB_SK_SHIFT 18
/* 2026-11-12: and form 5, KH1GpuVertSk5 (five bones): the form's third bit is word 3's bit 21 (bit 20 is KH1_NAT_VCOL) */
#define KH1_NAT_VB_SK(w3) (((w3) >> KH1_NAT_VB_SK_SHIFT & 3u) | ((w3) >> (KH1_NAT_VB_SK_SHIFT + 1) & 4u))
#define KH1_NAT_VB_SKW(fm) (((fm) & 3u) << KH1_NAT_VB_SK_SHIFT | ((fm) & 4u) << (KH1_NAT_VB_SK_SHIFT + 1))
#define KH1_NAT_SK5 5u
/* 0.0.34 (P12, renderer B's lit program: vu1_draw.h nd_12): a P18-format record whose word 3 has KH1_NAT_VCOL carries
 * each vertex's own colour in its second qword's word 3 (the lit colour the program computes, RGBA bytes as FTOI0
 * leaves them), drawn in place of the header's colour (natdraw.c kh1_nat_tris_at) */
#define KH1_NAT_VCOL 0x100000u

/* the GPU vertices of a run's records (data: the records as above, nrec of them; mats: the run's matrix count, a
 * record's index past it is dropped as ADC), with the run's rgba / f: the number written (at most max), and the
 * triangles dropped in *lost when out was full */
u32 kh1_nat_tris(const u32 *data, u32 nrec, u32 nmat, u32 rgba, u32 f, KH1GpuVert *out, u32 max, u32 *lost);

/* 2026-11-01: kh1_nat_tris for KH1_NAT_SKIN records, into the skinned vertex (vertex.h KH1GpuVertSk); lin or'd into
 * every vertex's mi (KH1_NAT_LIN) */
u32 kh1_nat_tris_skin(const u32 *data, u32 nrec, u32 nmat, u32 rgba, u32 f, u32 lin, KH1GpuVertSk *out, u32 max, u32 *lost);
/* 2026-11-04 (pipes.c natinplace): the two above with add put on every vertex's word 3 (its matrix indices) first, as
 * a joined P13 run's records get it when they are copied into the op (pipes.c r_nat_rec), so they can be read where
 * the game thread wrote them */
u32 kh1_nat_tris_at(const u32 *data, u32 nrec, u32 nmat, u32 add, u32 rgba, u32 f, KH1GpuVert *out, u32 max,
                    u32 *lost);
extern int kh1_nat_prefetch; /* 1 (the default): natdraw.c's listing prefetches the records ahead of it */
u32 kh1_nat_tris_skin_at(const u32 *data, u32 nrec, u32 nmat, u32 add, u32 rgba, u32 f, u32 lin, KH1GpuVertSk *out,
                         u32 max, u32 *lost);

/* 2026-10-31: P0's payload (program 0, docs/native-renderer.md stage 3): one record a run (its batch), one matrix (the
 * screen matrix times the clip one, the VU's columns), qword 1's word 0 the F all vertices get (P0's I register);
 * a vertex is (x, y, z, the strip flag word), (s, t, 1.0, RGBA: ST already / 4096 and the colour already scaled as
 * P0 scales it).  kh1_nat_tris0 lists the triangles P0 back-face culls (culled 1, for a draw with the cull mode) or
 * those it does not (culled 0, a draw with none), in the winding kh1_nat_tris uses.  P0's clipper (a triangle
 * across the guard box, split into a fan on the VU) is not reproduced: the GPU clips at its own frustum, with z
 * clamped as for P18, so a triangle across the guard box's near or far plane is drawn whole (z clamped) where the
 * VU drew its inside part */
u32 kh1_nat_tris0(const u32 *data, u32 nrec, u32 f, int culled, KH1GpuVert *out, u32 max, u32 *lost);
/* 2026-11-01: 1 (the default) each record vertex converted once, its triangles copies (config.txt recfast=) */
extern int kh1_nat_once;

/* F = N x M for each of nmat matrices (VU column order, raw floats) into out (4 rows of 4 floats a matrix, the
 * vertex shader's u_m), for a pass and the draw's ZBUF (its PSM picks depth.h's scale) and the GS's X shift in
 * sixteenths (gsregs.c kh1_gs_xshift) */
void kh1_nat_fold(const KH1RenderPass *p, u32 zbuf_lo, s32 xshift16, const u32 *mats, u32 nmat, f32 *out);
/* 2026-12-18 (rbfold, natdraw.c): kh1_nat_fold's coefficients kept by mapping, its rows fetched ahead (1 the default, 0
 * off, 2 the check mode; [0] kept, [1] made, [2] compared, [3] differing); an op's first matrices fetched as it starts */
extern int kh1_nat_rbfold;
extern u32 kh1_nat_rbfold_n[4];
void kh1_nat_fold_ahead(const u32 *mats, u32 nmat);

/* 2026-11-02 (docs/native-plan.md "Vertex buffers cached by the records' address"; config.txt natvb=, host
 * KH1_HOST_NATVB): renderer B's runs (P18, P11, P10) whose records natchain reads from the chain are cached by the
 * records' EE address and length (the program, the run's colour, F and flags too).  An entry keeps the run's GPU
 * vertices once each (a strip vertex once, not once a triangle) and its triangles as 16-bit indices in kh1_natvb_mem
 * (GPU memory on the Vita), and the stream's shape: where its matrices are (the game rewrites those in place every
 * frame) and which slot registers the run reads.  A run that finds its entry, with the stream's other words hashing as
 * they did, hands over a payload of the run's matrices and one 2-qword KH1_NAT_VB record a strip (no vertices): no
 * parse, a few qwords into the pool, and the GPU thread draws the entry's indices from GPU memory (cmdbuf.h
 * kh1_cmd_native_vb).  kh1_natvb: 0 off, 1 every word but the matrices hashed on each hit, 2 one qword in 8 hashed, 3
 * (host) as 1 and each hit also parsed and its triangles compared */
typedef struct KH1NatVb KH1NatVb;
/* 2026-11-09 (tt-perf): prefetches in the sampled hash and before natone's tests (natdraw.c); 0 none */
extern int kh1_natvb_pld;
void kh1_natvb_pld_entry(const KH1NatVb *e, const u32 *src);
void kh1_natvb_pld_pay1(const KH1NatVb *e);
void kh1_natvb_pld_pay2(const KH1NatVb *e, const u32 *src);
extern int kh1_natvb;
extern u8 *kh1_natvb_mem;           /* the entries' vertices and indices: GPU-visible memory (the platform's) */
extern u32 kh1_natvb_bytes;
extern volatile u32 kh1_natvb_done; /* every KH1_NAT_VB record with a sequence number up to this one read for good */
extern int kh1_natvb_fenced;        /* the GPU renderer publishes done itself (host/vita/gxm.c, after the GPU's finish) */
extern u32 kh1_natvb_seq;           /* the game thread's last sequence number */
/* the log's counts: hits, runs with no entry, entries made, entries whose words changed, entries dropped for room,
 * entries that found no room, check mode's differences, runs not cacheable (too big) */
extern u32 kh1_natvb_hits, kh1_natvb_miss, kh1_natvb_made, kh1_natvb_stale, kh1_natvb_evict, kh1_natvb_noroom,
    kh1_natvb_bad, kh1_natvb_big;
/* the GPU side: commands of a frame with KH1_NAT_VB records up to seq read by the GPU for good */
void kh1_natvb_publish(u32 seq);
/* the game thread: the entry of a run (src: the held unpack's words, lim qwords) or 0 (a miss, its key remembered) */
KH1NatVb *kh1_natvb_find(const u32 *src, u32 lim, u32 prog, u32 rgba, u32 f, u32 flags);
/* 2026-11-02: 1 (the default) each new entry gets a home after the last one's matrices (wrapping at KH1_NAT_MATS), so
 * the GPU thread can join cached runs into one draw; 0 every home 0 (host KH1_HOST_NATVBHOME, config natvbhome) */
extern int kh1_natvb_home;
/* 2026-11-16 (config natmats=, host KH1_HOST_NATMATS; 4 to KH1_NAT_MATS, the default KH1_NAT_MATS): the matrices a native
 * draw is let gather, for an A/B of the 64-matrix joins in one build.  It bounds the joins (cmdbuf.c), natvb's homes'
 * wrap and P12's lit entries (natdraw.c); the shaders keep u_m's KH1_NAT_MATS x 4 rows either way.  32 behaves as the
 * builds before 0.0.163 */
extern u32 kh1_nat_mats;
void kh1_nat_mats_set(int n); /* (config / host switch: n held to 4 .. KH1_NAT_MATS) */
/* 1 when the stream's words other than the matrices hash as when the entry was made (else the entry is dropped) */
int kh1_natvb_same(KH1NatVb *e, const u32 *src);
void kh1_natvb12_colours(u32 (*cb)[4], const u32 (*col)[4]);
void kh1_natvb12_matrix(u32 (*dst)[4], const u32 *src);
/* a hit's payload into ob: header, the stub records, the matrices (from the stream, or mats_reg[slot] for those the run
 * read from the slot registers; also into mats unless it is 0); its matrix count in *nmat, the slots' last loads
 * (payload indices, -1 none) in last; returns the payload's qwords */
u32 kh1_natvb_payload(KH1NatVb *e, const u32 *src, const u32 *const *mats_reg, u32 (*ob)[4], u32 (*mats)[4][4], u32 *nmat,
                      s32 *last);
/* after a miss whose run read its records from src: an entry made from its payload (pay, natdraw.h's format: P18's
 * records), msrc[i] the stream qword of payload matrix i's first row (-1 - slot: from the slot's registers), mbody the
 * qwords a matrix record skips after its first (7 P18 / P11, 4 P10), last the slots' last loads, lin or'd into mi */
void kh1_natvb_learn(const u32 *src, u32 lim, u32 prog, u32 flags, const u32 *pay, const s16 *msrc, u32 mbody,
                     const s32 *last, u32 lin);
/* 2026-11-06 (docs/native-plan.md stage 1, "P13's skinned meshes cached"): a P13 run whose vertices each have one bone
 * (pay: its natskin=0 payload, P18's records), learned as P18's with the program 13, KH1_NAT_LIN in every vertex, the
 * hash skipping every matrix record's body (skip: their first qwords, rising, nskip of them; P13's palette entries are
 * matrix records the run may not read but the game rewrites), and x13 (KH1_NATVB_X13 words) what the run leaves in
 * the VU's registers, for a hit to set them (vu1_draw.h nd_13) */
#define KH1_NATVB_X13 6
void kh1_natvb_learn13(const u32 *src, u32 lim, u32 flags, const u32 *pay, const s16 *msrc, const s16 *skip, u32 nskip,
                       const s32 *x13);
const s32 *kh1_natvb_x13(const KH1NatVb *e);
/* 2026-11-08 (natone=1, docs/native-plan.md "Stage 5, one hand-off a draw"): 1 when e is the entry kh1_natvb_find would
 * return for this key and its words hash as kh1_natvb_same's would pass, with no side effect either way (a stale entry is
 * left for the per-packet path to drop); and a hit's payload qwords */
int kh1_natvb_still(const KH1NatVb *e, const u32 *src, u32 lim, u32 prog, u32 rgba, u32 f, u32 flags);
int kh1_natvb_still_key(const KH1NatVb *e, const u32 *src, u32 lim, u32 prog, u32 rgba, u32 f, u32 flags);
int kh1_natvb_still_words(const KH1NatVb *e, const u32 *src);
u32 kh1_natvb_tpl_plan(const KH1NatVb *e, s16 *plan, s32 *last, u32 *gen); /* 2026-11-13 (natonetpl, natdraw.c) */
u32 kh1_natvb_tpl_img(const KH1NatVb *e, u32 (*ob)[4]);
void kh1_natvb_tpl_seq(KH1NatVb *e, u32 seq);
/* 2026-11-13 (rbtime): why kh1_natvb_still_key says no: 0 it does not; 1 the cache was reset, 2 the entry freed, 3 dropped
 * from the lookup, 4 another source address, 5 length, 6 program, 7 colour, 8 F, 9 flags */
int kh1_natvb_still_why(const KH1NatVb *e, const u32 *src, u32 lim, u32 prog, u32 rgba, u32 f, u32 flags);
u32 kh1_natvb_qw(const KH1NatVb *e);
/* 2026-11-07 (docs/native-plan.md "P13's skinned runs on the GPU", config natvb13=2 / 3): GPU-skinned P13 entries.  A
 * P13 run whose vertices have at most 4 bones keeps, for each strip vertex, every bone's pre-weighted position (w its
 * weight; a lone bone of weight w != 1 divided by it, w 1, as nd_13 hands it over) and matrix index, in a KH1GpuVertSk
 * (form 1: the run's vertices have at most 2 bones) or a KH1GpuVertSk4 (form 2), and the vertex shader sums the bones
 * (vertex.h KH1_VERT_SKIN / KH1_VERT_SKIN4).  2026-11-12 (config natvb13b5): a run with a vertex of 5 bones (the
 * Destiny Islands beach's models: 5 distinct matrices, none negligible) in a KH1GpuVertSk5, form KH1_NAT_SK5 (5, the
 * draw kind cmdbuf.h's skin; 3 and 4 are P12's lit and P2 / P3's map entries), vertex.h KH1_VERT_SKIN5.  So a hit hands over the stubs and the run's matrices, as P18's: no bone is
 * summed on the CPU.  The vertices start at a multiple of their size from kh1_natvb_mem, so joined draws index them.
 *
 * The parse gives the bones in its "all bones" payload (vu1_draw.h nd13_core's skin 4): P18's header, records of a
 * qword (the GIF tag's low words, the vertex count, the parity) and 6 qwords a vertex: (s, t, q, the bones' matrix
 * indices 6 bits each from bit 0, 0x3F unused: KH1_NAT_ALLB_MI), then the 5 bones' (x, y, z, w) (0 unused).  (2026-11-12:
 * was 5 qwords, 4 bones, a byte each) */
#define KH1_NAT_ALLB_VQ 6
#define KH1_NAT_ALLB_BONES 5
#define KH1_NAT_ALLB_MI(w3, b) ((w3) >> (b) * 6 & 0x3Fu)
#define KH1_NAT_ALLB_NONE 0x3Fu
/* 1 when this run (its key as kh1_natvb_find's, the hash skipping the qwords skip lists, 7 after each) is seen the second
 * time running with the same words, so an entry is to be made now (kh1_natvb_learn13sk); 0 the first time */
int kh1_natvb_cand13(const u32 *src, u32 lim, u32 rgba, u32 f, u32 flags, const s16 *skip, u32 nskip);
/* the entry made from the run's "all bones" payload (all; pay: its normal payload's header for the colour, F and flags,
 * nrec / nmat) in form 1, 2 or KH1_NAT_SK5, msrc / skip / x13 as kh1_natvb_learn13's */
void kh1_natvb_learn13sk(const u32 *src, u32 lim, u32 flags, const u32 *all, const s16 *msrc, const s16 *skip, u32 nskip,
                         const s32 *x13, u32 form);
/* the entry's vertex form (0 KH1GpuVert, 1, 2, KH1_NAT_SK5) */
u32 kh1_natvb_sk(const KH1NatVb *e);
/* check mode: 1 when the entry's vertices and triangles are those of the "all bones" payload all */
int kh1_natvb_check13sk(const KH1NatVb *e, const u32 *all);
extern u32 kh1_natvb_sk_made[6]; /* entries made by form */
/* check mode: 1 when the entry's triangles, expanded, are kh1_nat_tris's of the payload pay (lin or'd in) */
int kh1_natvb_check(const KH1NatVb *e, const u32 *pay, u32 lin);
/* 2026-11-06 (docs/native-plan.md "Renderer A's map batches cached"; config natvbmap=, host KH1_HOST_NATVBMAP): P0 / P4
 * batches (renderer A's map) whose four unpacks natchain reads from the chain, cached in the same arena.  Key: the four
 * unpacks' addresses (w[0] the tag, w[1] the positions, w[2] the colours, w[3] ST), the vertex count, the program (0 or 4),
 * vf31's four words (the colour scale), F and fmt (the colour and ST unpacks' USN bits and ST's V4-16: bits 0, 1, 2).  An
 * entry keeps the batch's GPU vertices (put0's, each strip vertex once) and both of kh1_nat_tris0's lists as 16-bit
 * indices into them, the culled ones first.  A hit's payload is P0's header, one stub record (natdraw.h KH1_NAT_VB: its
 * second qword the vertices, the indices, the culled count | the double-sided count << 12, the sequence number) and the
 * run's matrix: the GPU thread draws both lists from GPU memory, the stubs of one op joined into one draw a list */
extern int kh1_natvb_map;
extern u32 kh1_natvb0_hits, kh1_natvb0_miss, kh1_natvb0_made, kh1_natvb0_stale, kh1_natvb0_bad;
#define KH1_NAT_VB0_NC(w) ((w) & 0xFFFu)
#define KH1_NAT_VB0_ND(w) ((w) >> 12 & 0xFFFu)
KH1NatVb *kh1_natvb0_find(const u32 *const *w, u32 nv, u32 prog, const u32 *sc, u32 f, u32 fmt);
/* 1 when the four unpacks' words hash as when the entry was made (natvb 2: one qword in 8; else every word) */
int kh1_natvb0_same(KH1NatVb *e);
/* a hit's payload into ob (8 qwords): header, the stub, mat (the folded matrix, the VU's columns as nd_0 makes it) */
u32 kh1_natvb0_payload(KH1NatVb *e, u32 (*ob)[4], const u32 *mat);
/* after a miss: an entry from the batch's payload pay (nd_0's, natdraw.h P0's format) */
void kh1_natvb0_learn(const u32 *const *w, u32 nv, u32 prog, const u32 *sc, u32 f, u32 fmt, const u32 *pay);
/* check mode: 1 when the entry's two lists, expanded, are kh1_nat_tris0's of pay */
int kh1_natvb0_check(const KH1NatVb *e, const u32 *pay);
/* 0.0.51: an entry's allocation number; 1 while a pointer kept with that number is still the findable entry */
u32 kh1_natvb0_gen(const KH1NatVb *e);
int kh1_natvb0_pinned(const KH1NatVb *e, u32 gen);
void kh1_natvb0_prefetch(const KH1NatVb *e); /* 0.0.61: a prefetch hint for the pinned check's and P3's fields */
/* a hit's stub alone (2 qwords, its own sequence number), as kh1_natvb0_payload's ob[2..3] */
void kh1_natvb0_stub(KH1NatVb *e, u32 (*dst)[4]);
/* 0.0.42 (docs/native-renderer.md "P12's lit entries", config natvb12): P12's runs cached with the lighting on the GPU.
 * P12 colours each vertex from its normal, its slot's 3 light rows (which the slot's load brings with the matrix) and the
 * draw's light colours and ambient (vf01-04), all of which the game rewrites every frame, so P12's parsed payload
 * (KH1_NAT_VCOL) changes every frame.  An entry keeps instead each strip vertex's position, ST, matrix index and normal
 * (vertex.h KH1GpuVertLit, form 3: KH1_NAT_VB_SK 3), and a hit's payload, program KH1_NAT_LIT_PROG, holds the run's
 * colour block first (the light colours and ambient transposed: row k C0[k], C1[k], C2[k], A[k]; row 3 0, 0, 0,
 * max(A.w, 0)), then two matrices for each of the run's: the slot's matrix (VU columns, folded as any) and its light
 * rows transposed (row k: the k-th components of L0, L1, L2, then 0).  Only the odd ones are folded (kh1_nat_fold_lit).
 * A vertex's matrix index is its matrix's (1 + 2 i, plus the home) and its pad[1] the colour block's (the home), so the
 * vertex shader (KH1_VERT_LIT) reads u_m[4 mi ..], u_m[4 mi + 4 ..] and u_m[4 ci ..].  0.0.43: was three matrices a
 * load (the colours repeated), so runs of more than 10 loads did not fit u_m (~16% of P12's runs in the 0.0.42 log);
 * now up to 15.  Key: the records' address and length, program 12, F and the flags (not the colours) */
#define KH1_NAT_LIT_PROG 12
extern int kh1_natvb12;
/* hits, entries made, draws with a negative light colour, runs too big to cache (and the most loads among them) */
extern u32 kh1_natvb12_hits, kh1_natvb12_made, kh1_natvb12_neg, kh1_natvb12_big, kh1_natvb12_bigm;
/* the entry of a P12 run or 0 (kh1_natvb_find with program 12 and no colour) */
KH1NatVb *kh1_natvb12_find(const u32 *src, u32 lim, u32 f, u32 flags);
/* after a miss: an entry from P12's parsed payload pay (P11's records with KH1_NAT_VCOL), nrm each payload vertex's
 * normal (3 words, in the records' order), msrc / last as kh1_natvb_learn's (mbody 7) */
void kh1_natvb12_learn(const u32 *src, u32 lim, u32 flags, const u32 *pay, const u32 (*nrm)[3], const s16 *msrc,
                       const s32 *last);
/* a hit's payload into ob: the stubs, the colour block and 2 matrices for each of the entry's (mats_reg[slot]: the slot's
 * matrix and light rows, vf05-11 ...; col: vf01-04, the light colours and ambient); the qwords; the slots' last loads in
 * last */
u32 kh1_natvb12_payload(KH1NatVb *e, const u32 *src, const u32 *const *mats_reg, const u32 (*col)[4], u32 (*ob)[4],
                        s32 *last);
/* the entry's matrix sources (msrc: a stream qword, or -1 - slot), for the slots a hit leaves */
const s16 *kh1_natvb12_msrc(const KH1NatVb *e, u32 *nmat);
/* check mode: 1 when the entry's vertices and triangles are those of the parsed payload pay with normals nrm */
int kh1_natvb12_check(const KH1NatVb *e, const u32 *pay, const u32 (*nrm)[3]);
/* kh1_nat_fold for a KH1_NAT_LIT_PROG payload: the odd matrices folded, the others (colours, light rows) copied */
void kh1_nat_fold_lit(const KH1RenderPass *p, u32 zbuf_lo, s32 xshift16, const u32 *mats, u32 nmat, f32 *out);
/* 0.0.45 (docs/native-plan.md "Stage 6, phase 3"; config natvb3): P2 / P3's batches (the fogged map, the cells'
 * translucent layer) cached as P0's are (natvbmap), their fog and UV scroll done by the vertex shader (vertex.h
 * KH1_VERT_MAP).  Both change every frame on the CPU's path (vu1_draw.h nd_23_build): F = A + B / w a vertex (A vf12.w
 * for P2, vf30.w for P3; B vf31.w; w the clip w), and P3's ST plus the scroll table's row (qw 15 + the vertex's flag,
 * ST's fourth half-word).  An entry keeps each strip vertex's position and flag word, its colour (vf27's scale, in the
 * key), ST before the scroll and the scroll index in pad[1] (KH1GpuVert, the map form: cmdbuf.c skin 4), and the bounds
 * of its positions.  A hit's payload is program KH1_NAT_MAP_PROG with KH1_NAT_MAP_MATS matrices: u_m[0 .. 3] the batch's
 * matrix (P0's, folded), u_m[4] (A, B, 0, 0), u_m[5] 0, u_m[5 + k] P3's row k (qw 15 + k; P2: 0); kh1_nat_fold_map folds
 * the first only.  The CPU's path still draws a batch whose bounds are not wholly inside the program's z planes and w > 0
 * this frame (nd_23's own clipping and hand-back), and a batch with a flag past KH1_NAT_MAP_SCROLLS is never kept.  Key:
 * the four unpacks' addresses, the vertex count, the program (2 / 3), vf27 and the unpacks' formats */
#define KH1_NAT_MAP_PROG 3
/* (#153) a map payload's u_m[4 mi + 22]: a colour scale, applied when u_m[4 mi + 23].x is 1 (0: the vertex's colour as
 * it is): RGBA = the low byte of floor(byte x scale), nd0_vert_c's FTOI0 of an unsigned colour.  natmap's room keeps
 * its colours with scale 1 and hands the chain's here (natmap.h kh1_natmap_sc); natvb3's entries leave both rows 0 */
#define KH1_NAT_MAP_SC 22
#define KH1_NAT_MAP_MATS 6
#define KH1_NAT_MAP_SCROLLS 16
extern int kh1_natvb3;
/* hits, entries made, entries found but drawn by the CPU (bounds outside the z planes), runs never kept (a scroll flag
 * too big), check mode's differences */
extern u32 kh1_natvb3_hits, kh1_natvb3_made, kh1_natvb3_box, kh1_natvb3_not, kh1_natvb3_bad;
extern u32 kh1_natvb3_vert; /* 0.0.46 (vu1_draw.h): hits whose box failed but whose every vertex passed */
KH1NatVb *kh1_natvb3_find(const u32 *const *w, u32 nv, u32 prog, const u32 *sc, u32 fmt);
/* after a miss: an entry from nd_23's payload pay (one record, P0's format), st each vertex's ST before the scroll, fl
 * its scroll index (0 none) */
void kh1_natvb3_learn(const u32 *const *w, u32 nv, u32 prog, const u32 *sc, u32 fmt, const u32 *pay, const u32 (*st)[2],
                      const u8 *fl);
/* a hit's payload into ob (28 qwords): mat P0's matrix (VU columns), fog (A, B, 0, 0), scroll qw 16 .. 31 (0: P2) */
u32 kh1_natvb3_payload(KH1NatVb *e, u32 (*ob)[4], const u32 *mat, const u32 *fog, const u32 (*scroll)[4]);
/* the entry's bounds (min x, y, z, max x, y, z); 2026-11-10: P0 / P4 entries (kh1_natvb0_learn) have them too */
const f32 *kh1_natvb3_box_of(const KH1NatVb *e);
int kh1_natvb3_check(const KH1NatVb *e, const u32 *pay, const u32 (*st)[2], const u8 *fl);
/* kh1_nat_fold for a KH1_NAT_MAP_PROG payload: the first matrix folded, the rest (fog, scroll) copied */
void kh1_nat_fold_map(const KH1RenderPass *p, u32 zbuf_lo, s32 xshift16, const u32 *mats, u32 nmat, f32 *out);
/* 2026-11-12 (docs/native-renderer.md "The Gummi batches on the GPU"; config natgummivb=, host KH1_HOST_NATGUMMIVB): the
 * Gummi programs' batches (C0 / C1 / C3, vu1_draw.h nd_gum) cached in the same arena, their lighting done by the vertex
 * shader (vertex.h KH1_VERT_LIT, as natvb12's).  An entry keeps each payload vertex nd_gum hands over (position, ST, q,
 * flag word) with its normal (the batch's, as nd_gum reads it) and its colour block's index (pad[1]), the culled and the
 * double-sided triangles of each record as natvb0's stubs keep them (kh1_nat_tris0's two lists, culled first), and the
 * batch's order of payloads and texture kicks.  A hit's payloads are program KH1_NAT_GUM_PROG: the stubs, then 2 + ncb
 * matrices: u_m[0 .. 3] vf01-04 (folded, as P0's matrix), u_m[4 .. 7] the light rows (row k: vf05[k], vf06[k],
 * vf07[k], 0), u_m[8 + 4 b ..] colour block b (row k < 3: the multiplier's k-th lane times vf09-12's k-th row, the last
 * times max(vf08.w, 0); row 3: 0, 0, 0, vf12.w times the multiplier's w).  Every vertex's matrix index is 0 (KH1_NAT_LIN
 * or'd in, as P0's).  kh1_nat_fold_map folds the first matrix only.  Key: the masked V3-32 unpack's EE words (the
 * batch's positions, normals and ST: the model's prebuilt chain), its length and the program; a hit's batch must hash
 * as the entry's over its header and leading qwords, that unpack and its command list (VU memory) */
#define KH1_NAT_GUM_PROG 100
/* 2026-11-17 (docs/native-b3870.md G3b): PPP's flag-4 quads (b3870gpu, b3870mesh.c): one stub, form 6 (vertex.h
 * KH1GpuVertPpp, KH1_VERT_PPP) from natobj's reserve, then 4 "matrices", the shader's u_m rows 0-15 (shadergen.c); the
 * GPU thread's kh1_nat_fold_ppp copies them and writes the pass's part (row 9's w, row 13) */
#define KH1_NAT_PPP_PROG 101
/* 2026-11-19 (natobjpack, natobj.c no_draw_groups): the lit form with one matrix a bone (the colour block at 0, then the
 * bones back to back, a zero matrix after the last): every matrix past the colour block folded (kh1_nat_fold_litp),
 * where KH1_NAT_LIT_PROG folds only the odd ones (the even ones its light rows).  0.0.193 sent the packed layout as
 * KH1_NAT_LIT_PROG: half the bones went to the shader unfolded, the characters' triangles across the screen */
#define KH1_NAT_LITP_PROG 102
void kh1_nat_fold_litp(const KH1RenderPass *p, u32 zbuf_lo, s32 xshift16, const u32 *mats, u32 nmat, f32 *out);
void kh1_nat_fold_ppp(const KH1RenderPass *p, u32 zbuf_lo, s32 xshift16, const u32 *mats, u32 nmat, f32 *out);
/* colour blocks an entry has at most with gummore bit 1 off (u_m's first 32 matrices); #198: with bit 1, up to natmats - 2
 * matrices of colour blocks and scroll rows (vu1_draw.h ndg_blim) */
#define KH1_GUM_BLKS 30
extern int kh1_natvbgum;
/* hits, entries made, batches not cacheable (a UV scroll slot, an index outside the hashed qwords, a negative
 * multiplier, too big), parsed for this frame's lights (a light row's w or vf08.xyz not 0, a negative colour), stale
 * entries, check mode's compares / differences / colour channels one level off */
extern u32 kh1_natvbgum_hits, kh1_natvbgum_made, kh1_natvbgum_not, kh1_natvbgum_light, kh1_natvbgum_stale,
    kh1_natvbgum_chk, kh1_natvbgum_bad, kh1_natvbgum_off1;
/* the not cacheable ones by why: a UV scroll slot, no key (the masked unpack's words gathered first, or not this batch's),
 * an index outside the hashed qwords or a negative multiplier, more multipliers than colour blocks, too many vertices,
 * records or items, a record's triangle list too long */
extern u32 kh1_natvbgum_notw[6];
/* what nd_gum's parse of a batch gave, for an entry: v per payload vertex (x, y, z, flag word, s, t, q, the normal's index
 * | the colour block's << 16); rec per record (the GIF tag's two words as handed over, the vertex count, its first
 * vertex); item per payload or kick in order (bit 31: kick k, its two qwords kq[2k], kq[2k + 1]; else a payload of
 * that many records, the next ones); nrm the batch's normals as read (fin), blk per colour block (C0 / C3: the
 * multiplier's qword offset in the batch; C1: the material), then (#198) per scroll slot (blk[ncb + j]: slot j); ncb
 * the colour blocks in its low byte and (#198) the scroll slots ns in the next, ncb | ns << 8 */
typedef struct {
    u32 kind, nv, nrec, nitem, ncb, nnorm;
    const u32 (*v)[8];
    const u32 (*rec)[4];
    const u32 *item;
    const u32 (*kq)[4];
    const u32 (*nrm)[4];
    const u32 *blk;
} KH1GumLearn;
/* the entry of a batch (src / lim: the masked unpack's words, kind 0 / 1 / 3) whose hash is h, or 0; an entry under the
 * key whose hash differs is dropped (stale) */
KH1NatVb *kh1_natvbgum_find(const u32 *src, u32 lim, u32 kind, const u32 *h);
/* after a miss (seen twice first, as natvb's): an entry from the parse */
void kh1_natvbgum_learn(const u32 *src, u32 lim, const u32 *h, const KH1GumLearn *l);
/* the entry's shape: colour blocks (blk: their sources), items (item, kicks' qwords kq), records */
u32 kh1_natvbgum_shape(const KH1NatVb *e, const u32 **blk, const u32 **item, const u32 (**kq)[4]);
/* item i's payload (its records r0 .. r0 + n - 1) into ob with the hit's matrices (nmat of them, raw words): its qwords */
u32 kh1_natvbgum_payload(KH1NatVb *e, u32 r0, u32 n, u32 (*ob)[4], const u32 (*mats)[4], u32 nmat);
/* check mode: the entry's records r0 .. r0 + n - 1 expanded against a parsed P0 payload's records (pay: its records,
 * nrec), the colours from the shader's arithmetic with mats against each vertex's RGBA; 0 when they differ (beyond one
 * colour level), the channels one level off added to *off1 */
int kh1_natvbgum_check(const KH1NatVb *e, u32 r0, u32 n, const u32 *pay, u32 nrec, const u32 (*mats)[4], u32 *off1);

/* 0.0.54 (natdraw.c vb_mirror; config natvbixm=): a cached copy of the arena's index bytes at the same offsets (0 when
 * off or not had), which the GPU thread's joins read instead of natvb's uncached memory */
extern int kh1_natvb_mirror;
extern u8 *kh1_natvb_ixm;
/* 2026-11-17 (issue #157): the copy made now if it is on and not made yet; natmap / natobj call it before they write
 * indices into the arena (natdraw.c) */
void kh1_natvb_mirror_ready(void);
/* 2026-12-25 (#505, docs/vita-gpu-memory-stalls.md "natvb's index copy, compact"; config natvbixc=, host
 * KH1_HOST_NATVBIXC): the copy above as pages.  1, the default: only the 512-byte pages of the arena that hold indices
 * have bytes, from a pool of kh1_natvb_ixc_kb KiB, and no full copy is made (kh1_natvb_ixm stays 0); 0: the full copy;
 * 2: both, and the joins compare them (cmdbuf.c kh1_cmd_natvb_ixc_chk / _bad).  Only with natvbixm not 0.
 *
 * A page's mask has a bit for each 32 bytes whose indices the pool holds; an allocation in the arena starts and ends at
 * a multiple of 32, so no two share a bit.  A page takes a slot of the pool at its first bit and gives it back with its
 * last.  A writer puts a list's bytes after it wrote them into the arena, and whoever frees arena memory (the GPU past
 * it) drops its range before the memory is given out again.  So while a record that names a list is in flight, the
 * list's bits and its pages' slots do not change, and the GPU thread reads them with no lock.  With the pool full a
 * list has no bits and is read from the arena, which always holds it: slower, the same indices */
#define KH1_NATVB_IXP 512u
typedef struct {
    volatile u16 mask;
    u16 slot; /* (0xFFFF: none) */
} KH1NatVbIxPage;
extern int kh1_natvb_ixc;
extern u32 kh1_natvb_ixc_kb;
extern KH1NatVbIxPage *kh1_natvb_ixc_tab; /* (0: no compact copy) */
extern u8 *kh1_natvb_ixc_mem;
/* pages held now, the most so far, page pieces put with no room, pages in the pool (KH1_NATVB_IXP bytes each) */
extern u32 kh1_natvb_ixc_n[4];
extern int kh1_natvb_ixc_mut; /* (host, KH1_HOST_NATVBIXCMUT: the check's mutants, natdraw.c) */
void kh1_natvb_ix_put(u32 off, const void *src, u32 bytes);
void kh1_natvb_ix_drop(u32 off, u32 bytes);
#define KH1_NATVB_IXBITS(a, n) ((0xFFFFu >> (15 - (((a) + (n) - 1) / 32 - (a) / 32))) << ((a) / 32))
/* the first *n bytes (cut at the page's end) of the indices at off: their place in the pool, or 0 (read the arena) */
static inline const u8 *kh1_natvb_ixc_at(u32 off, u32 *n) {
    const KH1NatVbIxPage *p = &kh1_natvb_ixc_tab[off / KH1_NATVB_IXP];
    u32 a = off % KH1_NATVB_IXP, m;
    if (*n > KH1_NATVB_IXP - a) *n = KH1_NATVB_IXP - a;
    m = KH1_NATVB_IXBITS(a, *n);
    return (p->mask & m) == m ? kh1_natvb_ixc_mem + p->slot * KH1_NATVB_IXP + a : 0;
}
/* 0.0.55 (cmdbuf.c natjc): the arena in 64 pages, each with a count of the frees of memory in it (natdraw.c) */
#define KH1_NATVB_PAGES 64
extern volatile u32 kh1_natvb_page_epoch[KH1_NATVB_PAGES];
/* 0.0.63 (natgrid.c natgridchain): map entries taken out of the lookup so far (and every reset) */
extern volatile u32 kh1_natvb_map_drops;
/* the GPU memory the entries hold now, bytes */
u32 kh1_natvb_used(void);
/* 0.0.36: the CPU ring's bytes in use, the live entries, and why allocations found no room (GPU room, CPU room, the
 * entries, the oldest in flight) */
u32 kh1_natvb_cpu_used(void);
u32 kh1_natvb_entries(void);
u32 kh1_natvb_cpu_cap(void);
u32 kh1_natvb_entries_cap(void);
extern u32 kh1_natvb_noroom_why[4];
/* 2026-11-17 (issue #154): the GPU ring's own size, bytes (the arena less natmap's and natobj's reserves) */
u32 kh1_natvb_ring_bytes(void);
/* 2026-11-17 (issue #154, docs/natvb-ahead.md; config natvbahead=, host KH1_HOST_NATVBAHEAD): when an allocation does not
 * fit, the entries next in line (N / 16 of the ring's GPU bytes from the head, default 4, 1-8) leave the lookup together
 * and are freed once the GPU is done with them; 0 off, only the head leaves the lookup (as before).  Counts: entries
 * taken out of the lookup ahead, and freed ahead */
extern int kh1_natvb_ahead;
extern u32 kh1_natvb_ahead_out, kh1_natvb_ahead_freed;
/* (config natvbhot=P, host KH1_HOST_NATVBHOT, default 50): no margin is taken while the ring's findable entries in flight
 * are more than P % of its bytes (the ring full of runs drawn every frame: a margin would thrash); held counts the
 * allocations that waited on the head alone for it; 100 no guard */
extern int kh1_natvb_ahead_hot;
extern u32 kh1_natvb_ahead_held;
/* 2026-11-17 (issue #154; config natvbdiag=1, host KH1_HOST_NATVBDIAG=1; opt-in): failed allocations' sums: failures, the
 * bytes asked, the GPU ring's largest free run (and its largest); one failure in 8 walked: the bytes in flight (seq past
 * kh1_natvb_done) and their entries, those of them already out of the lookup, the in-flight run from the head */
typedef struct {
    u32 fails, walks, flight_n, freerun_max;
    u64 ask, freerun, flight, flight_out, headrun; /* (bytes, summed) */
} KH1NatVbDiag;
extern int kh1_natvb_diag;
extern KH1NatVbDiag kh1_natvb_dg;
/* forget every entry (the arena's memory gone or the switch changed): only when no record is in flight */
void kh1_natvb_reset(void);

/* the reference: P18's screen position of one vertex (GS units, before 12.4: x, y, and z, from M's column-order
 * matrix and the position), for the tests: what the VU computes, in plain float */
void kh1_nat_ref_xyz(const u32 *m, const f32 *pos, f32 out[3]);
#endif

#endif
