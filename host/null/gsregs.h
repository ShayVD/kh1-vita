/* The null platform's GS register file (docs/renderer-spec.md 5.1, host/null/gsregs.c). */
#ifndef KH1_HOST_GSREGS_H
#define KH1_HOST_GSREGS_H

void kh1_gs_packed_stq_xyz2(const u32 *q, u32 n);

typedef struct {
    u32 lo, hi;
} KH1GsReg;

/* one context's registers (FRAME_n, ZBUF_n, TEST_n, ALPHA_n, TEX0_n, TEX1_n, CLAMP_n, XYOFFSET_n,
 * SCISSOR_n) */
typedef struct {
    KH1GsReg frame, zbuf, test, alpha, tex0, tex1, clamp, xyoffset, scissor;
} KH1GsContext;

/* what renderer-spec 5.1 keeps; the dropped registers are counted, not kept */
typedef struct {
    KH1GsReg prim;               /* the last PRIM written (11 bits) */
    KH1GsReg prmodecont, prmode; /* kept so a PRMODECONT 0 can be noticed (never seen) */
    KH1GsContext ctx[2];
    KH1GsReg fogcol, texa;
    KH1GsReg bitbltbuf, trxpos, trxreg, trxdir;
    /* the vertex being built */
    KH1GsReg rgbaq, st, uv, fog;
    u32 nvert;                   /* vertices queued since the last PRIM or drawing kick */
    u32 dropped;                 /* writes to a register 5.1 drops (DTHE, COLCLAMP, TEXFLUSH, ...) */
    u32 unknown;                 /* writes to an address that is no GS register */
    u32 lost;                    /* vertex kicks in draw states past the 256 kh1_gs_draws keeps */
    u32 path1;                   /* VU1 program starts on VIF1 (kh1_gs_path1) */
} KH1GsState;

/* a distinct draw state and how often it was drawn: the PRIM attributes in force (type, IIP,
 * TME, FGE, ABE, AA1, FST, CTXT, FIX) and the chosen context's registers, FOGCOL and TEXA, with
 * what the draw does not read left 0 (TEX0 / TEX1 / CLAMP / TEXA without TME, ALPHA without ABE,
 * FOGCOL without FGE) */
typedef struct {
    u32 prim;
    KH1GsContext ctx;
    KH1GsReg fogcol, texa;
    u32 kicks; /* vertex kicks (XYZ2 / XYZF2 / XYZ3 / XYZF3) in this state */
    u32 draws; /* drawing kicks: primitives drawn */
    u32 target; /* with TME: 1 + the render target the texture lies in when a kick in this state
                 * first found it there (kh1_gsmem_tex_target, session 81), else 0 */
    s32 x0, y0, x1, y1; /* session 91: the kicked vertices' extent in 1/16 pixels of the context's
                         * XYOFFSET (min, max; x1 < x0 when nothing was kicked) */
    s32 vx0, vx1; /* session 93: under a wide view (kh1_gs_view), a SCISSOR the rule reads as the view's
                   * (the full 4:3 canvas or a 32-pixel column, include/platform/canvas.h): its x range
                   * in canvas sixteenths, half-open; 0 0 otherwise */
} KH1GsDraw;

/* back to the state before any write (all registers 0 but PRMODECONT 1) and no draws counted */
void kh1_gs_reset(void);
/* reg (a GS register address) written with a 64-bit value, as A+D or REGLIST write it */
void kh1_gs_write(u32 reg, u32 lo, u32 hi);
/* one PACKED qword for register descriptor desc (0-0xF; 0xE is A+D) */
void kh1_gs_packed(u32 desc, const u32 *q);
/* session 147: n vertices of a PACKED [ST, RGBAQ, XYZF2] packet (the VU1 programs' kicks), 3 qwords each: the
 * same as kh1_gs_packed(2), (1), (4) on each in turn */
void kh1_gs_packed_stq_xyzf(const u32 *q, u32 n);
/* a GIF tag starts: the PACKED Q goes back to 1.0, and with PRE, PRIM is written from the tag */
void kh1_gs_giftag(int pre, u32 prim);
const KH1GsState *kh1_gs_state(void);
/* session 150: moves on every write that changes a state register's value (set()) and on kh1_gs_reset: equal
 * values twice, nothing in the state changed in between */
extern u32 kh1_gs_gen;
extern u32 kh1_gs_gen_reg, kh1_gs_gen_old[2], kh1_gs_gen_new[2]; /* (0.0.230: the last write that moved it) */
/* the distinct draw states since the last kh1_gs_reset / kh1_gs_clear_draws, in the order first
 * drawn (at most 256 kept; the kicks of a state past them go to KH1GsState.lost).  Fills up to
 * max and returns the count. */
int kh1_gs_draws(KH1GsDraw *out, int max);
void kh1_gs_clear_draws(void);
/* a VU1 program started on VIF1 (MSCAL / MSCALF / MSCNT): its XGKICK output (PATH1) is not
 * modelled, but renderer A's meshes draw through context 2 (renderer-spec 4.11), so its FRAME_2 /
 * ZBUF_2 are told to host/null/gsmem.c as drawn (an inference: the program's own GIF tags choose the
 * context; session 81) */
void kh1_gs_path1(void);
void kh1_gs_path1_n(u32 n); /* 0.0.31: n of them with nothing between (natgrid=2) */
/* session 92: every XYZ's X written from now on is moved by sixteenths (1/16 pixels, the GS's 12.4;
 * 0 = none, kh1_gs_reset's), the way the port's GIF path moves an anchored HUD part under a wide
 * view (include/platform/hudanchor.h, host/null/dmawalk.c kh1_dma_hud_anchors) */
void kh1_gs_xshift(s32 sixteenths);
/* session 93: every XYZ's X written from now on is stretched as a static full-screen packet's
 * (include/platform/fullscreen.h: KH1_FS_X canvas 0 .. 512 to x0 .. x0 + w, KH1_FS_XS 0 .. w only),
 * and with KH1_FS_U each UV u 0 .. 512 texels to 0 .. w / 16 (sixteenths of canvas pixels; what = 0 is
 * none, kh1_gs_reset's).  off (#546) is what the packet keeps between its X and u, not stretched: X's below 0, u's
 * above (KH1FullScreen.off) */
void kh1_gs_xstretch(s32 x0, s32 w, u32 what, s32 off);
/* 2026-11-11: the u stretch in force (KH1_FS_U's w, sixteenths), 0 none: the GPU recorder undoes it for a texture that
 * is not a target with the view's margin (host/null/pipes.c, cmdbuf.c KH1Cmd.sk); a change moves kh1_gs_gen */
s32 kh1_gs_ustretch_of(void);
/* session 93: the view the scissor rule reads (KH1GsDraw.vx0 / vx1), in canvas sixteenths: x0 0,
 * w 8192 (kh1_gs_reset's) is the PS2's 4:3 and turns the rule off */
void kh1_gs_view(s32 x0, s32 w);
/* the vertices a primitive type (PRIM bits 0-2) needs for its first drawing kick, 0 for 7 */
u32 kh1_gs_prim_verts(u32 type);

/* session 122: a queued vertex as the kick left it: XYZ's X / Y (12.4, X after the shift and stretch
 * in force), its Z (XYZF's 24 bits, XYZ's 32) and F (XYZF's, or the FOG register's), UV, RGBAQ's RGBA
 * and Q, ST */
typedef struct {
    u32 xy, z, f, uv, rgba, s, t, q;
} KH1GsVert;
/* session 122 (renderer-spec 4.13 "Session 122"): when set, called at each drawing kick with the
 * attributes in force, the primitive's n vertices in the GS's order (POINT 1, LINE / LINESTRIP /
 * SPRITE 2, a triangle 3: a strip's last three, a fan's first and last two) and the draw state's index
 * in kh1_gs_draws (256 past them).  tests/host/primasm_test.c checks a port's primitive assembly
 * (include/platform/primasm.h) against it; a run never sets it */
extern void (*kh1_gs_prim_hook)(u32 prim, const KH1GsVert *v, u32 n, u32 state);
/* session 151 (docs/vita-build.md "The VU1 strips in one piece"): when set too, a TRISTRIP's [ST, RGBAQ, XYZF2]
 * vertices past its first with the draw state found (the VU1 programs' kicks) are handed on as one strip in
 * place of a prim hook call a triangle: d is KH1_GS_STRIP_MASK words of draw bits (bit j: the kick of vertex j
 * drew the triangle of vertices j - 2, j - 1, j) and then the n vertices, the first nq of them those the queue
 * held before (the hook would have seen the same triangles in the same order) */
#define KH1_GS_STRIP_MAX 128
#define KH1_GS_STRIP_MASK (KH1_GS_STRIP_MAX / 32)
extern void (*kh1_gs_strip_hook)(u32 prim, const u32 *d, u32 n, u32 nq);
/* the native renderer (include/platform/natdraw.h): a strip of nv vertices drawn by the GPU's transform, counted in
 * the draw record of the state in force with the scissor as its extent, GS memory's pages marked; the PRIM in force */
u32 kh1_gs_native(u32 nv);
/* kh1_gs_xshift's value */
s32 kh1_gs_xshift_of(void);
/* a native run's payload (natdraw.h; host/null/dmawalk.c's op): each record's GIF tag (PRE PRIM) applied and its strip
 * counted (kh1_gs_native), handed to the hook (host/null/pipes.c's recorder side): what 0 the payload starts (a its
 * header, b its matrices), 1 a record (prim the PRIM in force, a the record), 2 it ends.  Its record count.  bulk
 * (2026-11-01, natref's path): the records between PRIM changes counted with one call, the same counts and marks */
extern void (*kh1_gs_native_hook)(u32 what, u32 prim, const u32 *a, const u32 *b);
u32 kh1_gs_native_run(const u32 *d, int bulk);
/* 2026-11-02 (natdirect): a payload drawn in one PRIM from its summary: the PRIM written when pre, then the counts
 * of nrec records with kicks vertices and nd triangles in all; returns the PRIM in force */
u32 kh1_gs_native_sum(int pre, u32 prim, u32 kicks, u32 nd, u32 nrec);
extern int kh1_gs_regprov; /* (piece 1a's census, docs/gs-worker-retire-plan.md; host KH1_HOST_REGPROV) */
void kh1_gs_regprov_note(u32 prim);
void kh1_gs_regprov_report(void);
/* 2026-11-22 (ndtime=1, a measuring build for the Darkside room, docs/dma-vif-native.md "w_native_dir's parts"): the GS
 * worker's time in w_native_dir's payloads, 1 payload in 4 timed (kh1_ndt_cur set while one is), in microseconds:
 * KH1_NDT_* below; kh1_ndt_clock is kh1_vu1_clock or 0 */
enum {
    KH1_NDT_ALL, KH1_NDT_PRIM, KH1_NDT_FIND, KH1_NDT_GSMEM, KH1_NDT_FLUSH, KH1_NDT_STATE, KH1_NDT_OT, KH1_NDT_SPUT,
    KH1_NDT_TEX, KH1_NDT_PUT, KH1_NDT_PAYLOADS, KH1_NDT_SNEW, KH1_NDT_TEXN, KH1_NDT_OTN, KH1_NDT_DMISS, KH1_NDT_FLUSHN,
    KH1_NDT_N
};
enum { KH1_OTB_KEY, KH1_OTB_GET, KH1_OTB_PAL, KH1_OTB_PUT, KH1_OTB_ASKED, KH1_OTB_HASHED, KH1_OTB_BYTES, KH1_OTB_PATCHES,
       KH1_PIPES_OTB_N }; /* (pipes.c kh1_pipes_otb: objtex's binds, otsmp) */
extern int kh1_pipes_otsmp;
extern u32 kh1_pipes_otb[KH1_PIPES_OTB_N];
extern int kh1_ndt_on, kh1_ndt_cur;
extern u32 kh1_ndt[KH1_NDT_N], kh1_ndt_smp;
u32 kh1_ndt_clock(void);
/* and the recorder's side of it (pipes.c): the payload of program prog at p (nqw qwords, the pool freed to free once it is read),
 * drawn in prim; 0 when there is no recorder (the caller frees the pool) */
extern int (*kh1_gs_nat_direct)(u32 prim, u32 prog, const u32 *p, u32 nqw, u32 free);
/* 2026-11-22 (natmapop, dmawalk.c w_nmap): a map chain's constant rows (its matrices, nq qwords) handed to the recorder
 * once; while kh1_gs_nat_rowsref is set, the payload kh1_gs_nat_direct takes reads its matrices there, not after its
 * records (it has room for them, not written) */
extern void (*kh1_gs_nat_rows)(const u32 *rows, u32 nq);
extern int kh1_gs_nat_rowsref;
/* 2026-11-09 (natbjoin, pipes.c nat_chain): a renderer B chain handed over whole (dmawalk.c w_bdraw).  what 0: 1 when
 * the recorder takes chains whole; 1, after the first packet's GS bookkeeping: its state op, as kh1_gs_nat_direct's;
 * 2, after every packet's: the chain's n payloads (refs: 2 qwords each, the first as w_native_dir's reference) of
 * program prog drawn in prim, its slot and id (vu1.h kh1_vu1_bd_hand) put as one recording op, 0 when not (the caller
 * frees the pool) */
extern int (*kh1_gs_nat_chain)(int what, u32 prim, u32 prog, const u32 *refs, u32 n, u32 slot, u32 id);
/* 2026-11-01 (natref, host/null/dmawalk.c w_native_ref): set while a payload in the pool runs (its records stay where
 * they are until the pool is freed to kh1_gs_nat_free), and the recorder's hook told after it (pipes.c: the free goes
 * on the recording queue after the records' last reader) */
extern int kh1_gs_nat_pooled;
extern u32 kh1_gs_nat_free;
extern void (*kh1_gs_nat_done)(u32 free);

#endif
