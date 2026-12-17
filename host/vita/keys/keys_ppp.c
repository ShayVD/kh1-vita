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
 *       pppnat=0              docs/ppp-natively.md: the effects' builders write GIF packets the GS worker reads back
 *                             register by register (as before); 1, the default: they write native packets (the same
 *                             values, no GIF tags or A+D words) drawn natively, a quad's vertices in one pass; 2: check
 *                             mode, the native packets drawn through the GIF form they stand for; 3: drawn natively
 *                             with each quad's vertices made into PACKED qwords first (step 1, for an A / B); 4: as 1,
 *                             each native vertex's GPU form also made the old way and compared (the pppnat line)
 *       pppheap=N             2026-11-23 (docs/ppp-heap.md): the effects' heap in KiB, 1024 the default (at most 1024);
 *                             512 or less the game's own 512 KiB buffer (0.0.212's crash in the Second District)
 *
 * Not part of the PS2 build. */
#include "keys.h"

int kh1_keys_ppp(char *line, char *v) {
    if (strcmp(line, "pppnative") == 0) kh1_pppnative = atoi(v) != 0;
    else if (strcmp(line, "pppref") == 0) kh1_pppref = atoi(v); /* 2026-11-14 (ppp.c) */
    else if (strcmp(line, "pppffwd") == 0) kh1_ppp_ffwd = atoi(v) != 0; /* issue 186 (host/ovr/pppstep.c) */
    else if (strcmp(line, "pppffwdchk") == 0) kh1_ppp_ffwd_chk = atoi(v) != 0; /* 2026-12-02 (pppstep.c) */
    else if (strcmp(line, "pppheap") == 0) { extern u32 kh1_ppp_heap_kib; kh1_ppp_heap_kib = (u32)atoi(v); } /* 2026-11-23, KiB */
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
    else if (strcmp(line, "pppnat") == 0) { extern int kh1_pppnat; kh1_pppnat = atoi(v); } /* docs/ppp-natively.md */
    else if (strcmp(line, "pppstrip") == 0) { extern int kh1_gs_pppstrip; kh1_gs_pppstrip = atoi(v); } /* ppp-native (b) */
    else if (strcmp(line, "skipppp") == 0) { extern int kh1_ppp_skip; kh1_ppp_skip = atoi(v) ? 1 : 0; } /* 2026-11-12, diagnostic */
    else return 0;
    return 1;
}

/* The watchdog's lines of these keys (#342): host/vita/main.c's watchdog calls kh1_keys_ppp_log_window(PART)
 * every 2 s at the place each part had there, so the log keeps its order; a new line goes in its part */
void kh1_keys_ppp_log_window(int part) {
    switch (part) {
    case 1:
        { /* 2026-11-14 (ppp.c pppref) */
            static u32 r0[5];
            vlog("kh1-vita: pppref=%d: %u batches (%u KiB) handed over by reference, %u copied into the ring (every "
                 "segment still waited for); check mode: %u compared, %u changed before the worker read them\n",
                 kh1_pppref,kh1_ppp_ref_batches-r0[0],(kh1_ppp_ref_qwords-r0[1])>>6,kh1_ppp_ref_busy-r0[2],
                 kh1_ppp_ref_checked-r0[3],kh1_ppp_ref_bad-r0[4]);
            r0[0]=kh1_ppp_ref_batches;r0[1]=kh1_ppp_ref_qwords;r0[2]=kh1_ppp_ref_busy;r0[3]=kh1_ppp_ref_checked;
            r0[4]=kh1_ppp_ref_bad;
        }
        { /* docs/ppp-natively.md (pppnat, platform/pppnat.h): the builders' native packets and how they were drawn */
            extern int kh1_pppnat;
            extern u32 kh1_np_built, kh1_np_built_prims, kh1_np_drawn, kh1_np_drawn_prims, kh1_np_gifn, kh1_np_bad;
            extern u32 kh1_np_fast, kh1_np_slow, kh1_pipes_pn_conv_n, kh1_pipes_pn_conv_bad;
            static u32 n0[10];
            vlog("kh1-vita: pppnat=%d: %u native packets built (%u primitives); %u drawn natively (%u primitives), %u "
                 "through their GIF form (check mode), %u refused; quads %u in one pass, %u through PACKED qwords; "
                 "check (pppnat=4) %u vertices, %u not pc_vert's bytes\n",
                 kh1_pppnat, kh1_np_built - n0[0], kh1_np_built_prims - n0[1], kh1_np_drawn - n0[2],
                 kh1_np_drawn_prims - n0[3], kh1_np_gifn - n0[4], kh1_np_bad - n0[5], kh1_np_fast - n0[6],
                 kh1_np_slow - n0[7], kh1_pipes_pn_conv_n - n0[8], kh1_pipes_pn_conv_bad - n0[9]);
            n0[8] = kh1_pipes_pn_conv_n; n0[9] = kh1_pipes_pn_conv_bad;
            n0[0] = kh1_np_built; n0[1] = kh1_np_built_prims; n0[2] = kh1_np_drawn; n0[3] = kh1_np_drawn_prims;
            n0[4] = kh1_np_gifn; n0[5] = kh1_np_bad; n0[6] = kh1_np_fast; n0[7] = kh1_np_slow;
        }
        { /* docs/gs-worker-retire-plan.md (hudnat, host/ovr/hudfan.c): the gauges' arcs written as native packets */
            extern int kh1_hud_nat;
            extern u32 kh1_hud_nat_arcs, kh1_hud_nat_verts, kh1_hud_nat_kept;
            static u32 h0[3];
            vlog("kh1-vita: hudnat=%d: %u gauge arcs written native (%u vertices), %u left in their GIF form\n",
                 kh1_hud_nat, kh1_hud_nat_arcs - h0[0], kh1_hud_nat_verts - h0[1], kh1_hud_nat_kept - h0[2]);
            h0[0] = kh1_hud_nat_arcs; h0[1] = kh1_hud_nat_verts; h0[2] = kh1_hud_nat_kept;
        }
        { /* docs/ppp-natively.md: the PPP draw's time on the game thread (host/port/ppp.c) */
            extern u32 kh1_ppp_draw_us, kh1_ppp_draw_n, kh1_ppp_cap_us;
            static u32 g0[3];
            vlog("kh1-vita: pppgame: %u ms in the PPP draw (%u calls), of it %u ms capturing its sends (sampled)\n",
                 (kh1_ppp_draw_us - g0[0]) / 1000, kh1_ppp_draw_n - g0[1], (kh1_ppp_cap_us - g0[2]) / 1000);
            g0[0] = kh1_ppp_draw_us; g0[1] = kh1_ppp_draw_n; g0[2] = kh1_ppp_cap_us;
        }
        { /* issue 186 (host/ovr/pppstep.c): the skip runs' effects stepped once a step, not 64 times */
            static u32 f0[2];
            vlog("kh1-vita: pppffwd=%d pppffwdchk=%d: %u effects fast-forwarded in skip runs (stepped once a step), %u "
                 "steps left out\n", kh1_ppp_ffwd, kh1_ppp_ffwd_chk, kh1_ppp_ffwd_total - f0[0], kh1_ppp_ffwd_steps - f0[1]);
            f0[0] = kh1_ppp_ffwd_total; f0[1] = kh1_ppp_ffwd_steps;
        }
        { /* 2026-11-23 (docs/ppp-heap.md): the effects' heap (src/ppp/pppsys.c func_00183a00 / 183a48 / 183b20, 512 KiB at
           * D_00595E40, its manager D_00615E40: +4 the first block, +8 the last, +0xC the bytes in use).  0.0.212 crashed
           * in the Second District when func_00183a48 found no room (func_00182588 writes through its NULL); this line
           * shows whether the heap fills up over the run or only at a peak */
            extern u8 D_00615E40[] __asm__("D_00615E40");
            static u32 peak, low_big = ~0u;
            const u32 *h = (const u32 *)(void *)D_00615E40;
            /* (#353's review: the game thread changes the list while this thread walks it, so a block is followed only
             * when it lies inside the heap, past the one before and word-aligned: a half-made link ends the walk) */
            u32 used = h[3], lo = h[1], hi = h[2], blocks = 0, nfree = 0, big = 0, k = 0, at = lo, nx;
            int torn = 0;
            for (; at && k < 200000; k++) { /* (each block: next, prev, used) */
                const u32 *b;
                if (at < lo || at > hi || (at & 3)) { torn = 1; break; }
                b = (const u32 *)(unsigned long)at;
                nx = b[0];
                if (!nx) break;
                if (nx <= at || nx > hi) { torn = 1; break; } /* (func_00183a00: the last block at +8, its next 0) */
                if (b[2]) blocks++;
                else {
                    nfree++;
                    if (nx - at > big) big = nx - at;
                }
                at = nx;
            }
            if (used > peak) peak = used;
            if (h[1] && big < low_big) low_big = big;
            vlog("kh1-vita: ppp heap: %u KiB of %u in use (the most so far %u), %u blocks used, %u free, the largest free "
                 "%u KiB (the least so far %u)%s\n", used >> 10, h[1] ? (h[2] + 16 - h[1]) >> 10 : 0, peak >> 10, blocks,
                 nfree, big >> 10,
                 low_big == ~0u ? 0 : low_big >> 10, k >= 200000 || torn ? "; the walk stopped" : "");
        }
        { /* issue 215 (pipes.c pppgpu) */
            static u32 g0[5];
            vlog("kh1-vita: pppgpu=%d: %u runs of the effects' primitives put as one op each (%u primitives); check "
                 "mode: %u joins looked at, %u of them with a state op or lookup, %u chunks not the same bytes\n",
                 kh1_pipes_pppgpu, kh1_pipes_pg_runs - g0[0], kh1_pipes_pg_prims - g0[1], kh1_pipes_pg_chk_n - g0[2],
                 kh1_pipes_pg_chk_state - g0[3], kh1_pipes_pg_chk_bytes - g0[4]);
            g0[0] = kh1_pipes_pg_runs; g0[1] = kh1_pipes_pg_prims; g0[2] = kh1_pipes_pg_chk_n;
            g0[3] = kh1_pipes_pg_chk_state; g0[4] = kh1_pipes_pg_chk_bytes;
        }
        break;
    case 2:
        if (kh1_dma_pppprof) { /* issue 215 (dmawalk.c w_ppp): its parts on the GS worker */
            static u32 u0[KH1_PPPPROF_N], c0[5];
            u32 u[KH1_PPPPROF_N], c[5], i;
            for (i = 0; i < KH1_PPPPROF_N; i++) { u[i] = (kh1_dma_pppprof_us[i] - u0[i]) / 1000; u0[i] = kh1_dma_pppprof_us[i]; }
            for (i = 0; i < 5; i++) { c[i] = kh1_dma_pppprof_n[i] - c0[i]; c0[i] = kh1_dma_pppprof_n[i]; }
            vlog("kh1-vita: pppprof=1: w_ppp %u ms (%u calls, %u records, %u of them in the state of the one before, "
                 "%u KiB): records %u, registers %u, bulk vertices %u (%u vertices), uploads %u; in the recorder's hooks: "
                 "draw state %u, conversion and put %u; of all: texture lookups %u, CLUT loads %u, gsconv %u\n",
                 u[KH1_PPPPROF_ALL], c[0], c[1], c[4], c[2] / 64,
                 u[KH1_PPPPROF_REC], u[KH1_PPPPROF_REGS], u[KH1_PPPPROF_VERTS], c[3], u[KH1_PPPPROF_IMAGE],
                 u[KH1_PPPPROF_STATE], u[KH1_PPPPROF_EMIT], u[KH1_PPPPROF_TEX], u[KH1_PPPPROF_CLUT],
                 u[KH1_PPPPROF_CONV]);
            if (kh1_dma_pppprof == 1) { /* issue 229 (dmawalk.c): the sprite loops' share of the registers */
                extern u32 kh1_dma_spr_us, kh1_dma_spr_calls, kh1_gs_spr_us[4];
                static u32 su0, sc0, sp0[4];
                vlog("kh1-vita: pppprof=1: sprite loops %u ms (%u blocks, inside the registers): writes %u, state and "
                     "vertices %u, primitive hook %u, GS memory %u\n", (kh1_dma_spr_us - su0) / 1000,
                     kh1_dma_spr_calls - sc0, (kh1_gs_spr_us[0] - sp0[0]) / 1000, (kh1_gs_spr_us[1] - sp0[1]) / 1000,
                     (kh1_gs_spr_us[2] - sp0[2]) / 1000, (kh1_gs_spr_us[3] - sp0[3]) / 1000);
                su0 = kh1_dma_spr_us;
                sc0 = kh1_dma_spr_calls;
                for (i = 0; i < 4; i++) sp0[i] = kh1_gs_spr_us[i];
            }
        }
        break;
    }
}
