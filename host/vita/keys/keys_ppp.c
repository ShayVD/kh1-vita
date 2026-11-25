/* config.txt's keys of
 * the particle effects (ppp: host/port/ppp.c, ppp_batch.c, host/ovr/pppstep.c) and their path through the DMA
 * walk, the GS model and the GS worker's pipes
 * (#342: host/vita/main.c's config_key hands them to this table, host/vita/keys/keys.h).
 *
 *   ux0:data/kh1/config.txt   optional "key=value" lines:
 *       pppstrip=0            PPP's PACKED XYZ2 vertices a gs_kick each (as 0.0.73); 1, the default: a TRISTRIP's
 *                             through the GS worker's strip path, one op a strip (host/null/gsregs.c)
 *       pppref=0              2026-11-14: the effects' batched sends copied chain -> scratch -> batch -> the GS worker's
 *                             ring (as before); 1, the default: copied once into the batch, which the worker reads
 *                             where it is; 2: check mode, each batch hashed when put and when read (the pppref line)
 *       pppffwd=0             issue 186 (host/ovr/pppstep.c, docs/di-room3-game-stall.md): in a cutscene's skip run (128
 *                             vblanks a step) every live effect stepped 64 times a step, as the game has it; 1, the
 *                             default: once, its time still run through the 128 vblanks so effects end when they did
 *                             (the pppffwd line: effects fast-forwarded, steps left out)
 *       pppgpu=0              issue 215 (docs/ppp-native.md "Native draws"): the effects' primitives each their own
 *                             recording op and prim_state on the GS worker (as before); 1, the default: a run in one
 *                             state as GPU vertex arrays in one op with one vertex context; 2: check mode, each joining
 *                             primitive's state and vertices also made the old way and compared (the pppgpu line)
 *       pppsprite=0           issue 223 (docs/ppp-native.md "The sprite loop"): the effects' sprite loops ([TEX0, A+D, ST,
 *                             RGBAQ, XYZF2, ST, XYZF2]) read register by register; 1, the default: a loop at a time in
 *                             bulk; 2: check mode, each loop also read register by register and compared (the pppsprite
 *                             line)
 *       pppskip=0             issue 223 (docs/ppp-native.md "Repeated state"): every CLUT load in the effects' records
 *                             looked up; 1, the default: a load that repeats the one before, with nothing in GS memory
 *                             or the palette cache changed since, answered as before with no lookup; 2: check mode, such
 *                             a load also done in full and compared (the pppsprite line)
 *       pppskip1=0            issue 229 (docs/ppp-native.md "The first repeat"): with pppskip on, only a load that stored
 *                             nothing is kept for the next; 1, the default: a load that stored or was put is kept too,
 *                             so a run of identical loads is answered from its second (pppskip=2 checks these too)
 *       pppsprfast=0          issue 229 (docs/ppp-native.md "The sprite path's hooks"): every sprite's description built
 *                             for GS memory's two sprite models; 1, the default: a sprite both refuse on its PRIM alone
 *                             (the effects' TME without FST) answered without it; 2: check mode, both models called and
 *                             must refuse (the pppsprite line)
 *       pppsprconv=0          issue 229 (docs/ppp-native.md "The sprite's GPU vertices"): pppgpu's sprites converted by
 *                             gsconv's gc_prim_chunk (six corners through the assembler); 1, the default: the same bytes
 *                             from the two diagonal corners converted; 2: check mode, both made and compared (the
 *                             pppsprfast line)
 *       pppprof=1             issue 215 (docs/ppp-native.md "Where w_ppp's time goes"): the GS worker's w_ppp timed by
 *                             part (records, register writes, bulk vertices, uploads; the recorder's draw state, texture
 *                             lookups, CLUT loads and conversions in them), the pppprof line; 0, the default: not timed;
 *                             2 (issue 244): w_ppp's whole time and counts only, two clock reads a call (the parts' own
 *                             reads cost more than what they time where the clock is slow)
 *       pppconv=0             issue 244 (docs/ppp-native.md "The effects' quads"): pppgpu's strips converted by gsconv's
 *                             gc_strip_chunk (as before); 1, the default: the same bytes made with the run's constants
 *                             once and a vertex that repeats the one three before not converted again; 2: check mode,
 *                             each strip also made by gc_strip_chunk and compared (the pppconv line)
 *       pppquad=0             issue 251 (docs/ppp-native.md "The quad packets in one pass"): pppgpu's XYZF2 strips (the PPP
 *                             models' quad packets) through the GS model's gs_strip and then pc_strip_chunk (as before);
 *                             1, the default (with pppconv=1): the GS model's vertices, counts and draw bits and the
 *                             chunk's GPU vertices and triangles made in one pass from the packed qwords; 2: check mode,
 *                             each such strip also made the old way from the same state and compared, both timed (the
 *                             pppquad line)
 *
 * Not part of the PS2 build. */
#include "keys.h"

int kh1_keys_ppp(char *line, char *v) {
    if (strcmp(line, "pppnative") == 0) kh1_pppnative = atoi(v) != 0;
    else if (strcmp(line, "pppref") == 0) kh1_pppref = atoi(v); /* 2026-11-14 (ppp.c) */
    else if (strcmp(line, "pppffwd") == 0) kh1_ppp_ffwd = atoi(v) != 0; /* issue 186 (host/ovr/pppstep.c) */
    else if (strcmp(line, "pppgpu") == 0) kh1_pipes_pppgpu = atoi(v); /* issue 215 (pipes.c pg_*) */
    else if (strcmp(line, "pppconv") == 0) { extern int kh1_pipes_pppconv; kh1_pipes_pppconv = atoi(v); } /* issue 244 */
    else if (strcmp(line, "pppquad") == 0) { extern int kh1_pipes_pppquad; kh1_pipes_pppquad = atoi(v); } /* issue 251 */
    else if (strcmp(line, "pppsprite") == 0) { extern int kh1_dma_pppsprite; kh1_dma_pppsprite = atoi(v); } /* issue 223 */
    else if (strcmp(line, "pppskip") == 0) { extern int kh1_dma_pppskip; kh1_dma_pppskip = atoi(v); } /* issue 223 */
    else if (strcmp(line, "pppskip1") == 0) { extern int kh1_dma_pppskip1; kh1_dma_pppskip1 = atoi(v); } /* issue 229 */
    else if (strcmp(line, "pppsprfast") == 0) { extern int kh1_gs_sprfast; kh1_gs_sprfast = atoi(v); } /* issue 229 */
    else if (strcmp(line, "pppsprconv") == 0) { extern int kh1_pipes_pppsprconv; kh1_pipes_pppsprconv = atoi(v); } /* issue 229 */
    else if (strcmp(line, "pppprof") == 0) { /* issue 215 (dmawalk.c w_ppp, ppp_batch.h) */
        kh1_dma_pppprof = atoi(v) == 2 ? 2 : atoi(v) != 0; /* (issue 244: 2 the whole time only) */
        kh1_dma_pppprof_pipes = kh1_dma_pppprof == 1 ? kh1_pipes_pppprof : 0;
    }
    else if (strcmp(line, "pppstrip") == 0) { extern int kh1_gs_pppstrip; kh1_gs_pppstrip = atoi(v); } /* ppp-native (b) */
    else if (strcmp(line, "skipppp") == 0) { extern int kh1_ppp_skip; kh1_ppp_skip = atoi(v) ? 1 : 0; } /* 2026-11-12, diagnostic */
    else return 0;
    return 1;
}
