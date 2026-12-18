/* The native objects renderer's part reader (docs/native-objects-renderer.md, milestone O2).  A model part (a MOBJ /
 * MENV part table's record: its byte 2 the layout g, its word 3 its mesh chain) is a DMA chain of CNT packets, the
 * last one END, each `STCYCL 1,1; UNPACK V4-32 n +TOPS; ...` whose n unpacked qwords are the records renderer B's
 * programs read (docs/renderer-spec.md 2.3, func_0015fd20; tools/vu/rb_stream.py is the same walk in Python):
 *   op 0       a matrix slot: bone arg, slot z (0-2), the palette mark w (skinned); 1 + 4 qwords when g & 2, else 1 + 7
 *   op 1       a vertex group: arg its bytes, z its vertices, w the strip parity; a GIF tag, then the vertices
 *              (g & 2: 1 qword a vertex; g & 3 == 0: 3 (normal and slot, position, STQ); g & 1: skinned, 1 + k + 1)
 *   op 2       bone indices (skinned): arg its bytes
 *   op 0x8000  the packet's end: arg the bytes to the next packet's first record, 0 the mesh's end
 * kh1_natobj_part reads one part's chain once (no VIF, no VU1) into its packets: where each packet's records are and
 * how many qwords the UNPACK leaves in VU memory, so a packet's records can go straight to the native builders (vu1_draw.h
 * nd_18_build reads a stream from memory) and their GPU form be kept per model.  Not part of the PS2 build. */
#ifndef PLATFORM_NATOBJ_H
#define PLATFORM_NATOBJ_H
#ifndef KH1_PS2

typedef struct {
    const u32 *rec; /* the packet's first record (the qword after its DMA tag) */
    u32 nq;         /* the qwords its UNPACK writes (the records' extent in VU memory) */
    u32 op0, op1, op2, nv; /* its records by kind and its vertices */
} KH1NatObjPacket;

typedef struct {
    KH1NatObjPacket *pk; /* the caller's array and its capacity */
    u32 cap;
    u32 n;               /* packets read */
    u32 g;               /* the part's layout */
    u32 op0, op1, op2, nv; /* the part's records by kind and its vertices */
    u32 lastw;           /* the chain's last word (its last packet's: the MSCNT, or a NOP after it) */
} KH1NatObjPart;

enum {
    KH1_NATOBJ_OK,
    KH1_NATOBJ_TAG,    /* a DMA tag other than CNT / END, or a packet's VIF words not STCYCL 1,1 + UNPACK V4-32 +TOPS */
    KH1_NATOBJ_RECORD, /* an unknown op, a length not a positive qword multiple, a record past its packet's data */
    KH1_NATOBJ_SHAPE,  /* a vertex group whose vertices do not fill its length, or a GIF NLOOP other than its count */
    KH1_NATOBJ_END,    /* an end record not the packet's last qword, a jump elsewhere than the next packet, no end */
    KH1_NATOBJ_ROOM    /* the caller's packet array is full */
};

/* reads the mesh chain at chain (its first DMA tag) of a part of layout g into o (reset first); OK or the reason it
 * stopped (o then holds the packets read before it) */
int kh1_natobj_part(const u8 *chain, u32 g, KH1NatObjPart *o);

/* ---- O3: the shadow mode (config natobj=1; docs/native-objects-renderer.md).  Each model draw (host/ovr/mdl.c, the
 * game's func_001606d0) hands its part table (the model: xc at +0xC, the 16-byte part records from +0x10, a record's
 * byte 1 its mask bit, byte 2 its layout g, word 3 its chain) and the mask of the parts not drawn; each drawn part is
 * found by its chain's address in a table, or read (kh1_natobj_part) and kept.  Each renderer B mesh chain natone takes
 * (host/port/vu1.c kh1_vu1_bdraw: its first packet's tag, its packet count, the program in micro memory) is looked up
 * by the same address: a part found with the same packet count gets the program noted.  Nothing is drawn from it; the
 * counters say how the game's parts map onto the chains and what a native draw would take */
extern int kh1_natobj;
typedef struct {
    u32 models, parts, drawn, hits, built, refused, full;  /* model draws, their parts, of them drawn; table */
    u32 chains, matched, nomatch, npkdiff;                 /* natone's chains: found as a part, not found, other count */
    u32 prog[24];                                          /* matched chains by program */
    u32 native;                                            /* drawn parts whose program and layout a native draw takes */
    u32 us, build_us;                                      /* the shadow's time, of it the reads */
    u32 entries;                                           /* the table now */
} KH1NatObjStats;
extern KH1NatObjStats kh1_natobj_stats;
void kh1_natobj_model(const u8 *mdl, u32 mask);

/* ---- O4 step 1: a P18 part's matrix plan (docs/native-objects-renderer.md "O4").  The P18 payload of each packet
 * (vu1_draw.h nd_18_build) lists its matrices in the order the records first use them: an op 0 record's matrix (the
 * bone func_0015fd20 copied there: its arg, plus the model's base), or, for a vertex whose slot has no op 0 in its
 * packet yet, the slot's register (the matrix the slot last got, in an earlier packet of the part).  The plan names
 * each payload matrix's bone, so the matrices can be taken from the model's bone buffer instead of the packets.
 * KH1_NATOBJ_PRIOR: a slot used before any op 0 of the part loads it (its matrix is from before the part) */
enum { KH1_NATOBJ_PLAN_OK, KH1_NATOBJ_PLAN_LAYOUT, KH1_NATOBJ_PLAN_PRIOR, KH1_NATOBJ_PLAN_ROOM, KH1_NATOBJ_PLAN_W };
typedef struct {
    s16 *bone;  /* the caller's array (cap of them): every packet's payload matrices' bones, packet after packet */
    u16 *nmat;  /* the caller's array: each packet's payload matrix count (part.n of them) */
    u32 cap, n; /* bones written */
    s16 last[3]; /* each slot's bone as the part leaves the registers (-1 not loaded) */
} KH1NatObjPlan;
int kh1_natobj_plan(const KH1NatObjPart *pt, KH1NatObjPlan *o);

/* ---- O4 step 2a: a P18 part's mesh, one draw's worth: every packet's vertices once (natdraw.c put, the payload's
 * colour and F) with the matrix index renumbered to the part's own bones (the plan's, in their first appearance's
 * order, at most KH1_NAT_MATS), and its triangles by natvb's strip rule (vb_learn: the winding by the record's parity
 * and the vertex, none ending at or within two of an ADC vertex) as 16-bit indices from the part's first vertex */
#include "platform/vertex.h"
#define KH1_NATOBJ_GROUPS 4
#define KH1_NATOBJ_LIT_STRIPS 512
typedef struct {
    u16 group[KH1_NATOBJ_GROUPS + 1]; /* strip ranges for each matrix group */
    u16 counts[][2]; /* input vertices and output indices for each strip */
} KH1NatObjLitStrips;
enum { KH1_NATOBJ_MESH_OK, KH1_NATOBJ_MESH_BONES, KH1_NATOBJ_MESH_ROOM, KH1_NATOBJ_MESH_BUILD, KH1_NATOBJ_MESH_PRIM };
typedef struct {
    KH1GpuVert *v; /* the caller's arrays and capacities (form 1: v is KH1GpuVertLit's, vcap of them) */
    u16 *ix;
    u32 vcap, icap;
    u32 nv, ni;   /* filled */
    u32 nb;        /* the part's bones (with natobjpack: its groups' in turn, a bone again in each group it is in) */
    s16 bone[256]; /* each the bone (the plan's) its matrix index means */
    /* 2026-11-19 (natobjpack, docs/dma-vif-native.md step 2): the part in up to KH1_NATOBJ_GROUPS groups of whole records
     * in their order, each with at most kh1_nat_mats - 2 bones (bone[g_b0[g] ..]), its vertices from g_v0[g] and its
     * indices g_i0[g] .. + g_ni[g] (contiguous); the lit form's index is 1 + the bone's place in its group; form 0's its
     * place in bone[].  Without natobjpack one group of at most 31 */
    u32 ng, g_b0[5], g_v0[4], g_i0[4], g_ni[4];
    u32 tag[2];   /* 2026-11-17: the first record's GIF tag words (its PRE and PRIM; MESH_PRIM when it has no PRE or
                   * another record's PRE writes another PRIM): the stub carries them, so the draw is in the part's
                   * PRIM, not the last */
    u32 form;     /* 2 KH1GpuVertLit with P12 normals.
                   * 2026-11-17 (issue 155): 0 KH1GpuVert, the matrix index the part's bone; 1 KH1GpuVertLit, natvb12's lit
                   * form (natdraw.h "P12's lit entries"), the matrix index 1 + 2 x the bone (the colour block at 0, each
                   * bone's matrix and its light rows after it), the normal 0, so the vertex shader's colour is the colour
                   * block's ambient row: the header's colour a uniform of the draw, one mesh for every colour */
    u32 lin;      /* or'd into each vertex's matrix index (KH1_NAT_LIN for P11 / P15: z not clamped, the GPU clips) */
    KH1NatObjLitStrips *lit_strips; /* form 2, storage for pt->op1 strips */
} KH1NatObjMesh;
int kh1_natobj_mesh(const KH1NatObjPart *pt, const KH1NatObjPlan *pl, u32 rgba, u32 f, KH1NatObjMesh *m);
/* ---- 2026-11-20 (docs/dma-vif-native.md step 4, fifth; config natobj13=): a skinned part's mesh (g & 1, P13's stream),
 * read from its records as P13 reads them (vu1_draw.h nd13_core): each vertex's bones (k of them, 1-5) from the op 2
 * index stream, an index 0-2 the slot's last op 0 (w 0) bone, 0x100 + n the op 0 record n qwords after the packet's
 * palette base (w 1), which also loads slot 2; each bone's pre-weighted position as it is (a lone bone of weight w != 1
 * divided by it, nd13_core's all-bones form).  The vertices in natvb13's GPU-skinned forms (1: KH1GpuVertSk, at most 2
 * bones; 2: KH1GpuVertSk4, 4; KH1_NAT_SK5: 5), the matrix indices 1 + the bone's place in its group (the colour block at
 * 0, as natobjpack's lit form), the first index with KH1_NAT_LIN and KH1_NAT_MI_BYDRAW: the vertex shader then takes the
 * colour and F from the colour block (shadergen.c), so one mesh draws under any colour and F.  Every triangle of each
 * strip (P13 has no ADC vertex), natvb13's winding.  Refused (the part keeps its chain): a vertex of more than 5 bones,
 * a slot used before the part loads it, an index stream or a palette base from an earlier packet, a lone weight not
 * above 0.  x13: what the part's last run leaves in vi06 (the base's packet and qword in it, -1 none), vi08 (the index
 * stream's packet and qword) and vi09's lane, for the hand-over (vu1.c kh1_vu1_obj_x13) */
#define KH1_NAT_MI_BYDRAW 0x40u
enum {
    KH1_NATOBJ_SK_OK, KH1_NATOBJ_SK_BONES, KH1_NATOBJ_SK_PRIOR, KH1_NATOBJ_SK_INDEX, KH1_NATOBJ_SK_PALETTE,
    KH1_NATOBJ_SK_WEIGHT, KH1_NATOBJ_SK_ROOM, KH1_NATOBJ_SK_PRIM, KH1_NATOBJ_SK_RECORD
};
typedef struct {
    u8 *v;        /* the caller's arrays: vcap vertices of the form's size, icap indices */
    u16 *ix;
    u32 vcap, icap;
    u32 nv, ni, nb, fm, vs, maxb; /* filled: the form (1, 2, KH1_NAT_SK5) and its vertex size, the most bones a vertex */
    s16 bone[256];
    u32 ng, g_b0[5], g_v0[4], g_i0[4], g_ni[4]; /* (as KH1NatObjMesh's, at most kh1_nat_mats - 2 bones a group) */
    u32 tag[2];
    s16 last[3];  /* each slot's bone as the part leaves it (-1 not loaded) */
    s32 x13[5];   /* vi06's packet (-1 none) and qword, vi08's packet (-1 none) and qword, vi09's lane */
    u32 recs;     /* vertex groups */
} KH1NatObjSkMesh;
/* fm 0: the smallest form for the part's most bones; else that form (natobj_test).  OK or the reason */
int kh1_natobj_skmesh(const KH1NatObjPart *pt, u32 rgba, u32 f, u32 fm, KH1NatObjSkMesh *m);
u32 kh1_natobj_skbones(const KH1NatObjPart *pt); /* the most bones a vertex of the part has */
extern u32 kh1_natobj_no0[5], kh1_natobj_no0p[32], kh1_natobj_vuprog_n, kh1_natobj_vpchk[2], kh1_natobj_vuadd_n;
extern int kh1_natobj_vuprog; /* (config natobjvu=, host KH1_HOST_NATOBJVU; 1 the default) */ /* (natobj.c: "not a P18 / P11 / P15 part" by why) */
extern int kh1_natobj_p12; /* #404: default on, config natobj12= */
extern int kh1_natobj_p13; /* (config natobj13=, host KH1_HOST_NATOBJ13; 2 the default, #311) */
/* 2026-11-24 (natobj.c no_sk_seen): the skinned parts drawn natively, a row a mesh (natobjsk=1); natobj13=12 / 13 / 14 refusals */
#define KH1_NATOBJ_SKSEEN 48
typedef struct { u32 chain, n, nv, ni, nb, ng, fm, maxb, npk, rgba, f, fl, bad; } KH1NatObjSkSeen;
extern KH1NatObjSkSeen kh1_natobj_skseen[KH1_NATOBJ_SKSEEN];
extern u32 kh1_natobj_skseen_n, kh1_natobj_p13mode_no;
extern int kh1_natobj_skseen_on; /* (config natobjsk=, host KH1_HOST_NATOBJSK; 0 the default) */
int kh1_natobj_sk_line(char *b, int n, int clear); /* the table as one line (clear 1: the Vita's window) */
/* the registers a P13 part's last run leaves, after kh1_vu1_obj_draw handed it over (x13 as KH1NatObjSkMesh's) */
void kh1_vu1_obj_x13(const s32 *x13, int recs);
u32 kh1_vu1_p18_build(const u32 *rec, u32 nq, u32 (*ob)[4]);
u32 kh1_vu1_p10_build(const u32 *rec, u32 nq, u32 (*ob)[4]); /* (2026-11-17: g & 2, P10's) */
void kh1_nat_put(KH1GpuVert *o, const u32 *v, u32 rgba, u32 f);

/* ---- O4 step 2b (natobj=2): the draw.  The meshes go into the top kh1_natobj_reserve_mb MiB of natvb's arena below
 * natmap's reserve (natdraw.c leaves both out of its ring), the indices copied into natvb's CPU mirror; a part's mesh is
 * built at its first draw with the F its header leaves and its program's z rule (the key: another one falls back; since
 * 2026-11-17, issue 155, the colour is the draw's, natvb12's lit form: kh1_natobj_mesh form 1) and dropped when the
 * shadow reads its chain again.  Since #312 (natobjevict=1) the reserve is an allocator: each mesh has a room of its own,
 * and a room is given back (least recently drawn first, dead ones before) once the GPU is past its last draw, only when
 * another mesh wants the room; natobjevict=0 is the old stack, refused when full and laid out again once the GPU passed
 * every stub drawn from it.
 * kh1_natobj_draw is the draw task's state 4 (mdlgs.nostrict.c func_0015ff78): 1 when the part was handed over
 * natively (the caller does not send its chain), 0 to send it.  bones / f1 / f2 / base are func_0015fd20's arguments
 * (the bone buffer, its 128-byte entries when f1 & 1, else 64, from bone i + base) */
extern u32 kh1_natobj_reserve_mb;
u32 kh1_natobj_reserve(u32 arena_bytes);
int kh1_natobj_draw(u32 chain, u32 bones, s32 f1, s32 f2, s32 base);
/* 2026-11-16: the window's parts that alternated between the native draw and the chain, as a log line (counts reset) */
int kh1_natobj_flip_line(char *b, int n);
typedef struct {
    u32 drawn, packets, built, mesh_us;    /* parts drawn natively, the packets they stood for, meshes built */
    u32 no[8];                             /* fallbacks: 0 not a P18 / P11 / P15 part in the table, 1 its plan, 2 over
                                            * 31 bones (32 before the lit form), 3 reserve full, 4 another F or program
                                            * (2026-11-17, issue 155: the colour is the draw's now), 5 the VU not at the
                                            * program's entry (natone's gate), 6 the walker not synchronous, 7 a mesh
                                            * build failed */
    u32 reserve_used, reserve_bytes, resets;
    u32 groups; /* (2026-11-19, natobjpack) the bone groups past each drawn part's first: draws more than parts */
    u32 p12; /* rigid lit parts drawn natively */
    u32 p13, p13no[9]; /* (2026-11-20, natobj13) skinned parts drawn natively; their meshes refused by reason (KH1_NATOBJ_SK_*) */
} KH1NatObjDraw;
extern KH1NatObjDraw kh1_natobj_drawn;
int kh1_vu1_obj_prog(void);
void kh1_vu1_obj_key(u32 num, u32 *rgba, u32 *f, u32 *fl);
/* 2026-11-19 (docs/dma-vif-native.md step 3): renderer B's header / program owed (dmawalk.c bo_*); vu1.c */
void kh1_vu1_b_owe(u32 num, u32 rgba, u32 f, u32 fl, const u32 *lights);
int kh1_vu1_obj_light_colours(u32 (*cb)[4]);
int kh1_vu1_b_owed(void);
void kh1_vu1_b_paid(void);
int kh1_vu1_obj_draw(u32 want, u32 (*pay)[4], u32 nqw, u32 nstub, u32 npk, const u32 *const *slotm, u32 lastw);
/* (2026-11-19, natobjpack) a part's next bone group: its payload handed over as obj_draw's is, the VU state left alone */
void kh1_vu1_obj_more(u32 (*pay)[4], u32 nqw, u32 nstub);
/* natrb-12 (natobj.c rbpay): the room the next obj_draw / obj_more payload goes in; built there, it is not copied */
u32 (*kh1_vu1_obj_room(void))[4];
/* 2026-11-20 (natobjf, natobj.c no_cb_f): the colour block's row 3 y that makes shadergen.c's lit variant take its F
 * from row 3 x: no colour block of the game's holds it (a colour is a byte's scale; a negative light colour is small) */
#define KH1_NATOBJ_FMARK (-4096.0f)
void kh1_natobj_chain(u32 first_tag, u32 n, u32 prog);

/* ---- #344 (config b3870room=, natobj.c; 1 the default with natobjevict=1, 0 #312's one set): the reserve's rooms for
 * b3870mesh.c's meshes, one a mesh.  _on: 1 when b3870 takes these (else kh1_natobj_res_alloc's set).  _alloc: a room
 * of bytes at *off and its id (0 none: the reserve has nothing the GPU is past); _live: 1 while the id's room is still
 * its (natobj evicts a room least recently drawn when another mesh wants it); _drawn: a draw from it, after the payload's
 * hand-over (its kh1_natvb_seq: the room is kept until the GPU is past it); _free: the mesh replaced, its room given back
 * once the GPU is past its last draw.  _res_peak: the reserve's most bytes held since the last call (the watchdog's) */
extern int kh1_b3870_room;
extern u32 kh1_natobj_fx_n[5]; /* rooms made, replaced, replaced ones given back, evicted while in use, refused */
int kh1_natobj_fx_on(void);
int kh1_natobj_fx_alloc(u32 bytes, u32 *off, u32 *id);
int kh1_natobj_fx_live(u32 id);
void kh1_natobj_fx_drawn(u32 id);
void kh1_natobj_fx_free(u32 id);
u32 kh1_natobj_res_peak(void);
/* 2026-12-01 (docs/trickmaster-0.0.238.md): the meshes natobjevict evicted, the first 8 since the watchdog's last line
 * (kh1_natobj_evlog_n, which the line sets back to 0): the part's chain, how many draws ago its mesh was last drawn
 * (natobj's turn counter), its room's KiB and its z rule (1 P11 / P15's) */
typedef struct {
    u32 chain, age, kib;
    u8 lin;
} KH1NatObjEvicted;
extern KH1NatObjEvicted kh1_natobj_evlog[8];
extern u32 kh1_natobj_evlog_n;
/* 2026-12-02 (docs/native-rb.md step 1, rbprof): renderer B's cost on the game thread (host/null/plat_null.c; weak, so
 * the unit tests link without it): each call counted, 1 in 8 timed (x8) */
enum { KH1_RBP_HDR, KH1_RBP_TEX, KH1_RBP_DRAW, KH1_RBP_MDL, KH1_RBP_TASK, KH1_RBP_N };
extern int kh1_rbprof;
extern u32 kh1_rbp_us[KH1_RBP_N], kh1_rbp_n[KH1_RBP_N];
#ifdef KH1_RBP_DEF /* (plat_null.c, which defines them: a weak declaration there would make its definitions weak, and
                    * the Vita build refuses weak code in the link, tools/vita/build.py) */
u32 kh1_rbp_t0(void);
void kh1_rbp_add(int k, u32 t0);
#else
u32 kh1_rbp_t0(void) __attribute__((weak));
void kh1_rbp_add(int k, u32 t0) __attribute__((weak));
#endif
#define KH1_RBP_T0() (kh1_rbp_t0 ? kh1_rbp_t0() : 0u)
#define KH1_RBP_ADD(k, t) do { if (kh1_rbp_add) kh1_rbp_add((k), (t)); } while (0)

#endif
#endif
