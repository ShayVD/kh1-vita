/* The GS worker's retirement, step 3 (docs/gs-worker-retire-plan.md "HUD sprites native in the packet"; config
 * hudnat=, 1 the default, 0 off; host KH1_HOST_HUDNAT).  An override of gauge.nostrict.c's func_0023e160, which writes
 * one arc of the HP / MP gauges into their GS packet: a GIF tag with the colour (NREG 1, RGBAQ), then a TRIFAN's tag
 * (PRE PRIM, PACKED [UV, XYZ2]) and its vertices, two qwords each.  The GS worker read those qword by qword (dmawalk.c
 * gif_qword: the register list, the PACKED decode, a model call each); the gauges' packets were its largest HUD sender
 * (func_00241260, 32-39 ms a 2 s window on 0.4.12).
 *
 * With hudnat=1 the arc is written as a native packet (platform/pppnat.h, form KH1_NP_FAN): the colour as one state
 * qword and each vertex as one qword holding the UV and XYZ2 words as the GS model keeps them.  The worker hands it to
 * gsregs.c kh1_gs_np_draw, which makes the same register writes in the same order as the GIF form's decode (the tag
 * start, RGBAQ with Q 1.0, the PRE PRIM, then UV and XYZ2 a vertex), so the model, the recorder and GS memory see the
 * same calls.  The packet is wrapped in a GIF tag of NOP writes, as PPP's are, so the game's own walk over the packet
 * and the DMA checks read it as before.  The arc's values are the game's: the original function writes its GIF form
 * into the caller's buffer and that form is packed in place (the native form is never larger, and each native qword
 * is written after the GIF qwords it comes from are read).  Not part of the PS2 build. */
#include "common.h"
#include "platform/pppnat.h"

/* the original (tools/vita/build.py gives the game's code this name; host/ovr/overrides.tsv) */
u32 *kh1c_func_0023e160(s32 *c, s32 *r, void *col, u32 *dq, f32 a0, f32 a1, f32 al);

int kh1_hud_nat = 1;
/* the counts (watchdog's hudnat line): arcs written native, their vertices; arcs left in their GIF form (a tag not as
 * expected) */
u32 kh1_hud_nat_arcs, kh1_hud_nat_verts, kh1_hud_nat_kept;

#define COL_TAG0 0x00008001u /* func_0023e160's colour tag: NLOOP 1, EOP, NREG 1, REGS RGBAQ */
#define COL_TAG1 0x10000000u

u32 *func_0023e160(s32 *c, s32 *r, void *col, u32 *dq, f32 a0, f32 a1, f32 al) {
    u32 *end = kh1c_func_0023e160(c, r, col, dq, a0, a1, al), *t, *o;
    u32 nq, nl, rgba, hi, i;
    if (!kh1_hud_nat) return end;
    nq = (u32)(end - dq) / 4;
    t = dq + 8; /* the fan's tag */
    nl = t[0] & 0x7FFF;
    /* the shape func_0023e160 writes: the colour tag and qword, the fan's tag (PACKED, NREG 2, REGS UV XYZ2), its loops */
    if (nq < 3 || dq[0] != COL_TAG0 || dq[1] != COL_TAG1 || dq[2] != 1 || dq[3] || (t[1] >> 26 & 3) ||
        (t[1] >> 28) != 2 || t[2] != 0x53 || t[3] || nq != 3 + nl * 2 || !nl) {
        kh1_hud_nat_kept++;
        return end;
    }
    rgba = (dq[4] & 0xFF) | (dq[5] & 0xFF) << 8 | (dq[6] & 0xFF) << 16 | (dq[7] & 0xFF) << 24;
    hi = t[1];
    o = dq + 4;
    o[0] = KH1_NP_MAGIC; /* the header */
    o[1] = KH1_NP_FAN | (hi >> 14 & 1) << 15 | (hi >> 15 & 0x7FF) << 16;
    o[2] = nl;
    o[3] = 1; /* one state qword before, none after, no A+D register */
    o[4] = rgba; /* RGBAQ as the PACKED write leaves it: Q 1.0 after the tag's start */
    o[5] = 0x3F800000u;
    o[6] = 0x01;
    o[7] = KH1_NPS_REG;
    for (i = 0; i < nl; i++) { /* vertex i's GIF qwords are 3 + 2i and 4 + 2i, its native one 3 + i: read, then written */
        const u32 *uv = dq + (3 + 2 * i) * 4, *xyz = uv + 4;
        u32 w0 = (uv[0] & 0x3FFF) | (uv[1] & 0x3FFF) << 16, w1 = (xyz[0] & 0xFFFF) | (xyz[1] & 0xFFFF) << 16,
            w2 = xyz[2], w3 = xyz[3] >> 15 & 1;
        u32 *v = dq + (3 + i) * 4;
        v[0] = w0, v[1] = w1, v[2] = w2, v[3] = w3;
    }
    dq[0] = KH1_NP_TAG0(2 + nl); /* the wrapping tag: the header, the state, the vertices */
    dq[1] = KH1_NP_TAG1;
    dq[2] = KH1_NP_TAG2;
    dq[3] = KH1_NP_TAG3;
    kh1_hud_nat_arcs++;
    kh1_hud_nat_verts += nl;
    return dq + (3 + nl) * 4;
}
