/* config.txt's keys of
 * the DMA / VIF1 walk (host/null/dmawalk.c): the native hand-overs of its chains, GIF and the HUD
 * (#342: host/vita/main.c's config_key hands them to this table, host/vita/keys/keys.h).
 *
 *   ux0:data/kh1/config.txt   optional "key=value" lines:
 *       natref=0              with renderer=native, a native payload is copied into the GS worker's queue and its
 *                             records again into the recording queue (as before 2026-11-01); 1, the default: the
 *                             payload is written once into a 4 MiB pool and both queues carry only a reference to it
 *       natbulk=0             with natref=1, the GS worker counts each native record in the GS model on its own (1, the
 *                             default: the records between PRIM changes in one count); natref=0 is always per record
 *       natdirect=0           with natref=1, the GS worker reads every pooled payload and hands its records on itself (1,
 *                             the default since 2026-11-02: a payload drawn in one PRIM is counted from the game thread's
 *                             summary and passed to the GPU thread whole, which joins and opens its ops; dmawalk.c)
 *       natbsend=0            renderer B's header and program sends walked as every other VIF1 send (as before
 *                             2026-11-11); 1, the default: handed to VIF1 / VU1 without the walk, no op or publish on
 *                             the GS queue of their own (docs/native-plan.md "Stage 6: renderer B's header and program
 *                             sends natively"); 2: the check mode, each run natively as a dry pass, then walked, the
 *                             kicks and the VU1 state compared (the log's natbsend= line counts the sends that differ)
 *       bowe=3                the default (#313): as 2, and P13's (skinned parts') program chains owed too when natobj
 *                             draws them (natobj=2, natobj13); 2 the fallback: P13's programs run on the VU at their send
 *       bowe=2                renderer B's header and program sends owed (docs/dma-vif-native.md step
 *                             3): not run on VIF1 / VU1, their PATH1 mark (and P10's one kick) put in place, natobj's
 *                             key taken from the header's data; replayed only before a B mesh chain that is walked,
 *                             other VIF1 sends get only the parts' VU effects back (host GS digests 0 of 140 against
 *                             bowe=0); 1: replayed before any other VIF1 send; 0: run as natbsend runs them
 *       bcall=1               the default: with bowe, renderer B's header and program sends taken at the game's call
 *                             (func_0015f798 / func_0015fc00), not through the DMA walk; 0: at the send
 *       hudmemo=0             with wide=1, every send puts its HUD x shift and full-screen stretch ops on the GS queue
 *                             (as before 2026-11-12); 1, the default: an op equal to the last one put is left out
 *                             (docs/native-plan.md "The walk's own cost")
 *       raset=0               2026-11-18 (docs/dma-vif-native.md step 4): renderer A's set-ups run on VIF1 / VU1 (as
 *                             before); 1, the default since 2026-11-19: owed, paid before anything that runs on them
 *       natp1call=0           2026-11-18: the shadows' END blocks walked (as before); 1, the default: drawn natively
 *       gumcall=0             #280: every Gummi batch's CALLed chain walked code by code (as before; the A/B switch); 1,
 *                             the default: a CALLed chain seen before, while a Gummi program is in micro memory, has its
 *                             tag and code words compared with its record and the recorded calls made into VIF1 directly,
 *                             without the walk's VIF code reader; 2 the check mode (replayed dry first, then walked:
 *                             the walk's calls into VIF1 compared with the record's, and the VIF1 / VU1 state after
 *                             each; dmawalk.c kh1_dma_gumcall)
 *       gumfast=N             #295: gumcall stage 2: a replayed chain's calls into VIF1 made in one call (each held
 *                             unpack handed over without its run of calls) and its code words compared one frame in N
 *                             (default 8; gumhash's rule: every time on a chain's first sightings, for 60 frames after a
 *                             room change or a disc read, and for a chain once recorded again); 1 the one call with
 *                             every code word compared; 0 off (#280's replay call by call; the A/B switch); 2 the check
 *                             mode (every code word compared, and the comparisons the rule would have left out counted;
 *                             with gumcall=2 the one call's replay is checked against the walk; dmawalk.c
 *                             kh1_dma_gumfast).  N is the low 4 bits; + 16 (the default is gumfast=24): each replayed
 *                             batch keeps its gumhash key slot and gumknown verdict slot on the chain's record, so its
 *                             run goes from its key straight to them and reads the routine slots no held unpack writes
 *                             from VU memory directly (gumfast=8 the path before it); + 64 that one's check mode (the
 *                             lookups made too, compared and used; vu1_draw.h kh1_vu1_gm_n)
 *       p2same=0              PATH2's image qwords stored as they come (as before 2026-11-06); 1, the default: a whole
 *                             IMAGE packet there skipped when it brings the same bytes again (dmawalk.c img_piece)
 *       p2join=0              PATH2's IMAGE packets reach the GS worker in 1,024-qword pieces (as before 2026-11-07); 1,
 *                             the default: whole (gsqueue.h kh1_gsq_hold), so p2same and the kept blocks apply to them
 *       gifref=0              the GIF channel's texture pixels copied into the GS worker's ring (as before 2026-11-09);
 *                             1, the default: a block of only IMAGE pixels from the game's image handed over by where
 *                             it is (dmawalk.c gs_block_ref); 2: check mode, hashed when put and when read
 *       p2ref=0               a DIRECT's texture pixels copied into the GS worker's ring (as before stage 6); 1, the
 *                             default: IMAGE pixels from the game's image under a REF tag handed over by where they
 *                             are (dmawalk.c direct_run); 2: check mode, hashed when put and when read
 *       gifbulk=0             the GS worker's bulk vertex decoders take PACKED tags of one [ST, RGBAQ, XYZF2] a loop only
 *                             (as 0.0.73); 1, the default: of any number a loop (the particles' 3 and 4: dmawalk.c)
 *
 * Not part of the PS2 build. */
#include "keys.h"

int kh1_keys_dma(char *line, char *v) {
    if (strcmp(line, "gifbulk") == 0) { extern int kh1_dma_gifbulk; kh1_dma_gifbulk = atoi(v); } /* ppp-native (b) */
    else if (strcmp(line, "raset") == 0) { extern int kh1_dma_raset; kh1_dma_raset = atoi(v); } /* 2026-11-18 (docs/dma-vif-native.md step 4 second) */
    else if (strcmp(line, "natp1call") == 0) { extern int kh1_dma_natp1call; kh1_dma_natp1call = atoi(v); } /* 2026-11-18: the shadows' END blocks */
    else if (strcmp(line, "gumcall") == 0) { /* #280: Gummi batches' CALLed chains replayed (0 walked, 2 check) */
        extern int kh1_dma_gumcall;
        kh1_dma_gumcall = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0;
    }
    else if (strcmp(line, "gumfast") == 0) { /* #295: gumcall stage 2, code words 1 frame in N (low 4 bits: 0 off, 1 every
                                                * frame, 2 check), + 16 the batches' slots on the record, + 64 its check */
        extern int kh1_dma_gumfast;
        kh1_dma_gumfast = atoi(v) < 0 ? 0 : atoi(v);
    }
    else if (strcmp(line, "hudmemo") == 0) { extern int kh1_dma_hudmemo; kh1_dma_hudmemo = atoi(v) ? 1 : 0; } /* 2026-11-12, dma-walk */
    else if (strcmp(line, "bcall") == 0) { extern int kh1_dma_bcall; kh1_dma_bcall = atoi(v) ? 1 : 0; } /* 2026-11-19, step 3 */
    else if (strcmp(line, "bowe") == 0) { extern int kh1_dma_bowe; kh1_dma_bowe = atoi(v) >= 3 ? 3 : atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0; } /* 2026-11-19, step 3; 3: #313 */
    else if (strcmp(line, "natbsend") == 0) { extern int kh1_dma_natbsend; kh1_dma_natbsend = atoi(v) == 2 ? 2 : atoi(v) ? 1 : 0; } /* 2026-11-11, stage 6 */
    else if (strcmp(line, "natref") == 0) kh1_dma_natref = atoi(v);
    else if (strcmp(line, "natbulk") == 0) kh1_dma_natbulk = atoi(v);
    else if (strcmp(line, "natdirect") == 0) kh1_dma_natdirect = atoi(v);
    else if (strcmp(line, "p2same") == 0) kh1_dma_p2same = atoi(v);
    else if (strcmp(line, "p2join") == 0) kh1_dma_p2join = atoi(v);
    else if (strcmp(line, "gifref") == 0) { extern int kh1_dma_gifref; kh1_dma_gifref = atoi(v); }
    else if (strcmp(line, "objtex") == 0) { extern int kh1_dma_objtex; kh1_dma_objtex = atoi(v); } /* 2026-11-14 */
    else if (strcmp(line, "p2ref") == 0) { extern int kh1_dma_p2ref; kh1_dma_p2ref = atoi(v); }
    else return 0;
    return 1;
}
