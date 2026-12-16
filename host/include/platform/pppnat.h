#ifndef KH1_PLATFORM_PPPNAT_H
#define KH1_PLATFORM_PPPNAT_H
/* Native PPP packets (docs/ppp-natively.md; config pppnat=, host KH1_HOST_PPPNAT; 1 the default, 0 the off switch, 2
 * the check mode).
 *
 * The effects' builders (host/port/vu0r_native.c: func_001b8198's sprites and quads) wrote GIF packets: PACKED tags,
 * A+D words, [ST, RGBAQ, XYZF2] qwords, which the GS worker read back register by register.  With pppnat on they write
 * a native packet in the same place of the same DMA packet instead, so the chain, the ordering table and the draw order
 * stay as they are.  The packet is wrapped in a GIF tag that the GS would read as NREG 1 NOP writes, so anything that
 * only counts or skips GIF data (the game thread's skim, the DMA chain checks, ppp_batch.c) reads it as before:
 *
 *   qword 0   GIF tag: NLOOP = the qwords after it, EOP 0, PRE 0, PACKED, NREG 1, REGS 0xF (NOP)
 *   qword 1   [KH1_NP_MAGIC, form | PRE << 15 | PRIM << 16, count, npre | npost << 8 | adreg << 16]
 *   npre      state qwords, applied in order before the primitives
 *   count     primitives of the form (below)
 *   npost     state qwords after them
 *
 * A state qword is [x0, x1, x2, kind] (an A+D qword's layout): KH1_NPS_NONE nothing; KH1_NPS_TAG a GIF tag's start (the
 * PACKED Q back to 1.0) and, with x0 = 1, its PRE: PRIM = x1; KH1_NPS_REG the register x2 & 0xFF written with x0 (low
 * word) and x1 (high word), as a PACKED or A+D write gives it to the GS model (gsregs.c kh1_gs_write).  A packet with
 * state starts with a tag's start of its own (the tag that wraps it), and the primitives' tag (qword 1's PRE and PRIM)
 * comes after the npre state qwords.
 *
 * A vertex is two qwords: [S, T, Q, RGBA] (ST's three words as written; RGBAQ's four colour words' low bytes as one word,
 * R low) and the XYZF2 qword's four words as written (X, Y in 12.4 in the low halves, Z << 4, F << 4 with ADC at bit 15),
 * so the GS model reads each field from the same bits as from the PACKED qwords.
 *
 *   KH1_NP_SPRITES   count sprites: [TEX0 lo, TEX0 hi, A+D value lo, A+D value hi], two vertices (5 qwords); the GS
 *                    model reads it as the PACKED loop [TEX0_1, A+D (register adreg), ST, RGBAQ, XYZF2, ST, XYZF2]
 *   KH1_NP_QUADS     count quads: the same first qword, four vertices (9 qwords); the loop [TEX0_1, A+D, (ST, RGBAQ,
 *                    XYZF2) x 4] of a TRISTRIP
 *   KH1_NP_STRIP4    count quads of four vertices (8 qwords), no state of their own: func_001b3870's batch of a
 *                    textured type, the loop [(ST, RGBAQ, XYZF2) x 4] (NREG 12) of one TRISTRIP, all of them one strip
 *   KH1_NP_STATE     state alone (count 0, no primitives' tag): func_001b3870's per-command A+D set-up
 *   KH1_NP_FAN       count vertices of one [UV, XYZ2] loop (1 qword each): [UV's word as the GS holds it (U | V << 16),
 *                    XYZ2's XY word (X | Y << 16), Z, 1 for ADC (XYZ3) else 0]; the PACKED loop [UV, XYZ2] (REGS 0x53)
 *                    of the primitives' tag: the HUD gauges' arcs (host/ovr/hudfan.c, func_0023e160's TRIFAN)
 *
 * adreg is 66 (ALPHA_1), as func_001b8198 writes it. */
#include "common.h"

#define KH1_NP_MAGIC 0x3150504Eu /* "NPP1" */
#define KH1_NP_SPRITES 1u
#define KH1_NP_QUADS 2u
#define KH1_NP_STRIP4 3u
#define KH1_NP_STATE 4u
#define KH1_NP_FAN 5u
#define KH1_NPS_NONE 0u
#define KH1_NPS_TAG 1u
#define KH1_NPS_REG 2u
/* the GIF tag's words (lo64 then hi64) of a native packet of n qwords after the tag */
#define KH1_NP_TAG0(n) ((u32)(n))
#define KH1_NP_TAG1 0x10000000u
#define KH1_NP_TAG2 0xFu
#define KH1_NP_TAG3 0u
/* a native packet at q (its GIF tag), with at least `have` qwords there: its qwords after the tag, else 0 */
static __inline__ u32 kh1_np_at(const u32 *q, u32 have) {
    u32 n = q[0] & 0x7FFF;
    if (have < 2 || q[1] != KH1_NP_TAG1 || q[2] != KH1_NP_TAG2 || q[3] || (q[0] & ~0x7FFFu) || !n || n + 1 > have ||
        q[4] != KH1_NP_MAGIC)
        return 0;
    return n;
}
/* the qwords a form's primitive takes */
static __inline__ u32 kh1_np_prim_qw(u32 form) {
    return form == KH1_NP_SPRITES ? 5 : form == KH1_NP_QUADS ? 9 : form == KH1_NP_STRIP4 ? 8 : form == KH1_NP_FAN ? 1 : 0;
}

/* a vertex's three PACKED qwords [ST, RGBAQ, XYZF2] at o from its native two */
static __inline__ void kh1_np_packed(const u32 *v, u32 *o) {
    o[0] = v[0], o[1] = v[1], o[2] = v[2], o[3] = 0;
    o[4] = v[3] & 0xFF, o[5] = v[3] >> 8 & 0xFF, o[6] = v[3] >> 16 & 0xFF, o[7] = v[3] >> 24;
    o[8] = v[4], o[9] = v[5], o[10] = v[6], o[11] = v[7];
}
/* a packet's qwords after its tag (p: qword 1) add up to n */
static __inline__ int kh1_np_ok(const u32 *p, u32 n) {
    u32 form = p[1] & 0x7FFF, pq = kh1_np_prim_qw(form);
    if (form == KH1_NP_STATE) return !p[2] && (p[3] & 0xFF) && 1 + (p[3] & 0xFF) + (p[3] >> 8 & 0xFF) == n;
    return pq && 1 + (p[3] & 0xFF) + p[2] * pq + (p[3] >> 8 & 0xFF) == n;
}

/* host/port/ppp.c: the switch (pppnat=), and whether the builders write native packets now (pppnat on, inside the
 * PPP draw func_00181b30 on its own thread, PPP's batches on) */
extern int kh1_pppnat;
extern int kh1_pppnat_emit;
/* the counts (watchdog's pppnat= line): packets written by the builders, their primitives; packets drawn natively,
 * their primitives; packets drawn through the GIF path (the check mode's, or a packet outside PPP's batches) */
extern u32 kh1_np_built, kh1_np_built_prims, kh1_np_drawn, kh1_np_drawn_prims, kh1_np_gifn;

/* gsregs.c: a native packet's state qwords and primitives into the GS model, as the GIF stream it stands for (the
 * qwords after the tag, n of them).  Returns the primitives drawn */
u32 kh1_gs_np_draw(const u32 *p, u32 n);
/* host/port/pppnat.c: the GIF stream a native packet stands for, written at out (room for KH1_NP_GIF_QW(n) qwords): its
 * qwords.  The check mode draws a packet through this and the GIF path */
#define KH1_NP_GIF_QW(n) (2u * (n) + 8u)
u32 kh1_np_gif(const u32 *p, u32 n, u32 *out);
#endif
