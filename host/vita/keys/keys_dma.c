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
 *       rasmall=1             2026-12-07 (natra-small, dmawalk.c rasmall.h): renderer A's programs alone and P1 set-ups
 *                             taken at their send without the walk or VU1 starts; 0 off (as before); 2 the check mode
 *       rablk=1               #320 (dmawalk.c ra_shape): renderer A's far-mesh chains whose block is under 512 qw taken
 *                             by raset / natfar as the larger ones; 0 off (walked tag by tag, as before)
 *       rafar=0               2026-12-07 (natra-far, platform/rafar.h): with raset=4, the far meshes' / P2 objects' set-ups
 *                             natfar draws written into VU1 at their send (as before); 1, the default: not written (a
 *                             block natfar refuses writes it then); 2 the check mode: written, and VU1's registers
 *                             compared with the state the draws take from the game's data (the log's rafar= line)
 *       gumcall=0             #280: every Gummi batch's CALLed chain walked code by code (as before; the A/B switch); 1,
 *                             the default before #319: a CALLed chain seen before, while a Gummi program is in micro
 *                             memory, has its tag and code words compared with its record and the recorded calls made
 *                             into VIF1 directly, without the walk's VIF code reader; 2 the check mode (replayed dry
 *                             first, then walked: the walk's calls into VIF1 compared with the record's, and the VIF1 /
 *                             VU1 state after each; dmawalk.c kh1_dma_gumcall); 3, the default since #319: a chain
 *                             with no record (or a changed one) read at the call instead of walked, and every replay's
 *                             Gummi batches drawn at the call (each batch's MSCNT straight to nd_gum, no VIF1 code
 *                             switch or VU1 run; vu1_draw.h kh1_vif1_gc_draw); 4 its check mode (a chain read at the
 *                             call walked too and the two records compared; each replay made dry both ways, drawn at
 *                             the call and through VIF1's codes, the hand-overs and the VIF1 / VU1 state after them
 *                             compared; dmawalk.c kh1_dma_gd_n).  Any other non-zero value reads as 1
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
 *                             lookups made too, compared and used; vu1_draw.h kh1_vu1_gm_n); + 32 (#402, gumfast=56;
 *                             off by default since #431, gumfast=24 the path before it): while a Gummi program is in micro
 *                             memory the walk's absolute V4-32 unpacks are owed instead of written (vu1.c nc_go) and
 *                             the programs' set-up run (MSCAL 000) is made natively from the owed words (vu1_draw.h
 *                             ndg_setup), so a later object's unpack at the same start drops the last one unwritten;
 *                             + 128 that one's check mode (gumfast=184: each flush of owed unpacks, each Gummi hit
 *                             with owed unpacks and each native set-up compared with the old path); + 256 with 128
 *                             the set-up check's mutant (gumfast=440: every set-up compare should differ).  The log's
 *                             gumgo line counts them (vu1.c kh1_vu1_go_n; docs/gummi-flight-profile.md "#402")
 *       gumsend=N             #421 (dmawalk.c gw_send): the Gummi overlays' VIF1 chains taken at their send, without the
 *                             tag loop, the models in them through gumcall's records: 1 the chains with no object (the
 *                             view and the GS registers alone), 2 the chains with objects, 3, the default, both; 0 off
 *                             (walked tag by tag, as before); + 4 the check mode (one such chain in two walked code by
 *                             code and its calls into VIF1 compared with the taking's); + 8 with 4 the check's mutant
 *                             (every chain compared should differ).  Off with gumcall=0.  A chain taken is not counted
 *                             in dma.v1.walked
 *       gumfeed=N             #473 (dmawalk.c gp_have): in those chains, an object's program block whose program micro
 *                             memory already holds is handed on without its MPGs: 1, the default; 0 every block whole (as
 *                             before); 2 the check mode (each such block made both ways, the VIF1 / VU1 states
 *                             compared, the whole way's kept); 6 the check's mutant (every compare should differ)
 *       p2same=0              PATH2's image qwords stored as they come (as before 2026-11-06); 1, the default: a whole
 *                             IMAGE packet there skipped when it brings the same bytes again (dmawalk.c img_piece)
 *       p2join=0              PATH2's IMAGE packets reach the GS worker in 1,024-qword pieces (as before 2026-11-07); 1,
 *                             the default: whole (gsqueue.h kh1_gsq_hold), so p2same and the kept blocks apply to them
 *       gifref=0              the GIF channel's texture pixels copied into the GS worker's ring (as before 2026-11-09);
 *                             1, the default: a block of only IMAGE pixels from the game's image handed over by where
 *                             it is (dmawalk.c gs_block_ref); 2: check mode, hashed when put and when read
 *       gspktrec=0            #321: a GIF send of one END tag and its data (gfx/gspkt func_00237018's: the HUD, the
 *                             damage numbers, the markers) walked as every GIF send (as before); 1, the default: taken
 *                             before the walk, the same GS queue ops put directly and not counted in dma.gif.sends
 *                             (dmawalk.c gpk_take)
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
    else if (strcmp(line, "rafar") == 0) { extern int kh1_rafar; kh1_rafar = atoi(v); } /* 2026-12-07 (natra-far, platform/rafar.h) */
    else if (strcmp(line, "natp1call") == 0) { extern int kh1_dma_natp1call; kh1_dma_natp1call = atoi(v); } /* 2026-11-18: the shadows' END blocks */
    else if (strcmp(line, "gumcall") == 0) { /* #280: Gummi batches' CALLed chains replayed (0 walked, 2 check);
                                                * #319 / #349: 3 read and drawn at the call, 4 its check; else 1 */
        extern int kh1_dma_gumcall;
        int g = atoi(v);
        kh1_dma_gumcall = g >= 0 && g <= 4 ? g : 1;
    }
    else if (strcmp(line, "gumfast") == 0) { /* #295: gumcall stage 2, code words 1 frame in N (low 4 bits: 0 off, 1 every
                                                * frame, 2 check), + 16 the batches' slots on the record, + 64 its check;
                                                * #402: + 32 the set-up native from owed unpacks, + 128 its check,
                                                * + 256 (with 128) the check's mutant */
        extern int kh1_dma_gumfast;
        kh1_dma_gumfast = atoi(v) < 0 ? 0 : atoi(v);
    }
    else if (strcmp(line, "gumsend") == 0) { extern int kh1_dma_gumsend; kh1_dma_gumsend = atoi(v) & 15; } /* #421: 0 off, + 4 check */
    else if (strcmp(line, "gumfeed") == 0) { extern int kh1_dma_gumfeed; kh1_dma_gumfeed = atoi(v) & 7; } /* #473: 0 off, 2 check */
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
    else if (strcmp(line, "gspktrec") == 0) { extern int kh1_dma_gspktrec; kh1_dma_gspktrec = atoi(v) ? 1 : 0; } /* #321 */
    else if (strcmp(line, "p2ref") == 0) { extern int kh1_dma_p2ref; kh1_dma_p2ref = atoi(v); }
    else if (strcmp(line, "rasmall") == 0) { extern int kh1_dma_rasmall; kh1_dma_rasmall = atoi(v); } /* 2026-12-07 natra-small: 0 off, 2 check */
    else if (strcmp(line, "rablk") == 0) { extern int kh1_dma_rablk; kh1_dma_rablk = atoi(v) ? 1 : 0; } /* #320: 0 off */
    else return 0;
    return 1;
}

/* The watchdog's lines of these keys (#342): host/vita/main.c's watchdog calls kh1_keys_dma_log_window(PART)
 * every 2 s at the place each part had there, so the log keeps its order; a new line goes in its part */
void kh1_keys_dma_log_window(int part) {
    switch (part) {
    case 1:
        {
            extern u32 kh1_dma_bo_by[8], kh1_dma_bo_light;
            static u32 by0[8], l0;
            u32 j;
            vlog("kh1-vita: bowe pays by sender: grid %u, B mesh %u, B other %u, far mesh %u, program "
                 "alone %u, set-up %u, END block %u, other %u; without replay %u\n",
                 kh1_dma_bo_by[0] - by0[0], kh1_dma_bo_by[1] - by0[1], kh1_dma_bo_by[2] - by0[2],
                 kh1_dma_bo_by[3] - by0[3], kh1_dma_bo_by[4] - by0[4], kh1_dma_bo_by[5] - by0[5],
                 kh1_dma_bo_by[6] - by0[6], kh1_dma_bo_by[7] - by0[7], kh1_dma_bo_light - l0);
            for (j = 0; j < 8; j++) by0[j] = kh1_dma_bo_by[j];
            l0 = kh1_dma_bo_light;
        }
        break;
    case 2:
        if (kh1_pool_on && kh1_dma_natref && kh1_dma_natdirect) { /* 2026-11-02 */
            static u32 dn0, mn0, de0, wh0;
            vlog("kh1-vita: natdirect=1: %u payloads straight to the GPU thread, %u read by the GS worker (a PRIM "
                 "change among their records); %u native ops ended by the worker; %u taken whole (natwhole)\n",
                 kh1_dma_nat_direct_n - dn0, kh1_dma_nat_mixed_n - mn0, kh1_pipes_nat_dir_ends - de0,
                 kh1_pipes_nat_wholes - wh0);
            wh0 = kh1_pipes_nat_wholes;
            dn0 = kh1_dma_nat_direct_n;
            mn0 = kh1_dma_nat_mixed_n;
            de0 = kh1_pipes_nat_dir_ends;
        }
        break;
    case 3:
        { /* native-plan.md stage 0: the walks by channel, VIF1's data into VU memory, the ring's copies */
            extern u32 kh1_dma_ch_us[3], kh1_dma_ch_sends[3], kh1_dma_feed_us, kh1_dma_feed_words, kh1_gsq_puts,
                kh1_gsq_put_bytes_n;
            static u32 cu0[3], cs0[3], fu0, fw0, gp0, gb0;
            vlog("kh1-vita: walk split (ring waits included): VIF0 %u ms (%u sends), VIF1 %u ms (%u sends; VU1 programs and their hand-off "
                 "in the vu1 lines, %u ms feeding %u K words into VU memory), GIF %u ms (%u sends); %u ops, %u KiB "
                 "into the GS worker's ring\n", (kh1_dma_ch_us[0] - cu0[0]) / 1000, kh1_dma_ch_sends[0] - cs0[0],
                 (kh1_dma_ch_us[1] - cu0[1]) / 1000, kh1_dma_ch_sends[1] - cs0[1], (kh1_dma_feed_us - fu0) / 1000,
                 (kh1_dma_feed_words - fw0) >> 10, (kh1_dma_ch_us[2] - cu0[2]) / 1000, kh1_dma_ch_sends[2] - cs0[2],
                 kh1_gsq_puts - gp0, (kh1_gsq_put_bytes_n - gb0) >> 10);
            memcpy(cu0, kh1_dma_ch_us, sizeof cu0);
            memcpy(cs0, kh1_dma_ch_sends, sizeof cs0);
            fu0 = kh1_dma_feed_us;
            fw0 = kh1_dma_feed_words;
            gp0 = kh1_gsq_puts;
            gb0 = kh1_gsq_put_bytes_n;
        }
        { /* #321: the one-END GIF sends taken before the walk (dmawalk.c gpk_take) */
            extern int kh1_dma_gspktrec;
            extern u32 kh1_dma_gpk_n[4], kh1_dma_gpk_us;
            static u32 n0[4], u0;
            vlog("kh1-vita: gspktrec=%d: %u one-END GIF sends taken before the walk (%u ms; %u the GS packet builder's, "
                 "%u ending inside a packet, %u K qwords)\n", kh1_dma_gspktrec, kh1_dma_gpk_n[0] - n0[0],
                 (kh1_dma_gpk_us - u0) / 1000, kh1_dma_gpk_n[1] - n0[1], kh1_dma_gpk_n[2] - n0[2],
                 (kh1_dma_gpk_n[3] - n0[3]) / 1000);
            memcpy(n0, kh1_dma_gpk_n, sizeof n0);
            u0 = kh1_dma_gpk_us;
        }
        { /* #349: gumcall=3's counters (#319, dmawalk.c kh1_dma_gd_n, vu1_draw.h kh1_vu1_gd_n), and gum.walked
           * (perfcount.c: kh1_dma_gc_n[1] + [2], the chains still walked) beside them */
            extern int kh1_dma_gumcall;
            extern u32 kh1_dma_gc_n[10];
            static u32 d0[8], b0[3], w0;
            u32 d[8], b[3], w = kh1_dma_gc_n[1] + kh1_dma_gc_n[2], j;
            for (j = 0; j < 8; j++) d[j] = kh1_dma_gd_n[j] - d0[j];
            for (j = 0; j < 3; j++) b[j] = kh1_vu1_gd_n[j] - b0[j];
            if (kh1_dma_gumcall >= 3 || d[0] + d[1] + d[7] + b[0] + (w - w0))
                vlog("kh1-vita: gumcall=%d (#319): %u records read at the call (not walked), %u chains not readable "
                     "(walked), gum.walked %u; %u replays with the batches drawn at the call (%u Gummi batches started at "
                     "the call, %u of them handed to their program, %u MSCNTs through VIF1's code switch); check mode: "
                     "%u records read and walked, %u differ; %u replays made both ways, %u hand-overs differ, %u states "
                     "after them differ\n", kh1_dma_gumcall, d[0], d[1], w - w0, d[7], b[0], b[1], b[2], d[2], d[3], d[4],
                     d[5], d[6]);
            memcpy(d0, kh1_dma_gd_n, sizeof d0);
            memcpy(b0, kh1_vu1_gd_n, sizeof b0);
            w0 = w;
        }
        { /* #421: the Gummi chains taken at their send (dmawalk.c gw_send), when there were any */
            extern int kh1_dma_gumsend;
            extern u32 kh1_dma_gw_n[11];
            static u32 g0[11];
            u32 g[11], j, any = 0;
            for (j = 0; j < 11; j++) {
                g[j] = kh1_dma_gw_n[j] - g0[j];
                any |= g[j];
            }
            if (any)
                vlog("kh1-vita: gumsend=%d (#421): Gummi chains taken at their send: %u with no object, %u with objects (%u "
                     "CALLs; %u models straight from their record, %u through gumcall), %u of them tag by tag from some "
                     "step; %u left to the walk; check mode: %u compared (%u calls into VIF1), %u differ, %u not "
                     "comparable\n", kh1_dma_gumsend, g[0], g[1], g[2], g[3], g[4], g[5], g[6], g[7], g[10], g[8], g[9]);
            memcpy(g0, kh1_dma_gw_n, sizeof g0);
        }
        { /* #473: what those chains fed, and their program blocks' MPGs left out (dmawalk.c gp_have) */
            extern int kh1_dma_gumfeed;
            extern u32 kh1_dma_gp_n[9];
            static u32 g0[9];
            u32 g[9], j;
            for (j = 0; j < 9; j++) g[j] = kh1_dma_gp_n[j] - g0[j];
            if (g[0] | g[4])
                vlog("kh1-vita: gumfeed=%d (#473): %u Gummi program blocks, %u with their MPGs left out; fed %u KiB of MPGs "
                     "(%u KiB left out), %u KiB of other data, %u KiB of models handed on; %u blocks' words had changed; "
                     "check mode: %u compared, %u differ\n", kh1_dma_gumfeed, g[0], g[1], g[2] >> 8, g[3] >> 8, g[4] >> 8,
                     g[5] >> 8, g[8], g[6], g[7]);
            memcpy(g0, kh1_dma_gp_n, sizeof g0);
        }
        { /* #418: #402's owed absolute Gummi unpacks (gumfast bit 32; vu1.c nc_go, vu1_draw.h ndg_setup: kh1_vu1_go_n
           * [0] owed, [1] never written, [2] qwords not written, [3]-[6] check flushes / hits, [7] refused, [8] native
           * set-ups, [9] of them with owed unpacks, [10]-[11] check set-ups); the host's exit line in dmawalk.c */
            extern int kh1_dma_gumfast;
            extern u32 kh1_vu1_go_n[12];
            static u32 g0[12];
            u32 g[12], j, any = 0;
            for (j = 0; j < 12; j++) {
                g[j] = kh1_vu1_go_n[j] - g0[j];
                any |= g[j];
            }
            if (any)
                vlog("kh1-vita: gumgo (gumfast=%d, #402): %u absolute Gummi unpacks owed, %u of them never written, %u K "
                     "qwords not written, %u refused; %u set-up runs made natively (%u of them read owed unpacks); check "
                     "mode: %u flushes compared, %u differ, %u hits compared, %u differ, %u set-ups compared, %u differ\n",
                     kh1_dma_gumfast, g[0], g[1], g[2] >> 10, g[7], g[8], g[9], g[3], g[4], g[5], g[6], g[10], g[11]);
            memcpy(g0, kh1_vu1_go_n, sizeof g0);
        }
        break;
    case 4:
        { /* 2026-11-09 (tt-perf): the sends' phases, 1 in 8 timed (dmawalk.c ph_mark) */
            extern u32 kh1_dma_ph_us[5];
            static u32 p0[5];
            vlog("kh1-vita: walk phases (1 send in 8 timed): %u ms set-up and tags, %u ms the data, %u ms VIF1's end, %u ms "
                 "the publish, %u ms the line and hook\n", (kh1_dma_ph_us[0] - p0[0]) / 1000, (kh1_dma_ph_us[1] - p0[1]) / 1000,
                 (kh1_dma_ph_us[2] - p0[2]) / 1000, (kh1_dma_ph_us[3] - p0[3]) / 1000, (kh1_dma_ph_us[4] - p0[4]) / 1000);
            memcpy(p0, kh1_dma_ph_us, sizeof p0);
        }
        break;
    case 5:
        { /* stage 4 finish: PATH2's pixels still copied into the worker's ring, by their block's kind (dmawalk.h) */
            static u32 c0[KH1_P2_KINDS], a0;
            u32 j, d[KH1_P2_KINDS];
            for (j = 0; j < KH1_P2_KINDS; j++) {
                d[j] = (kh1_dma_p2cp_qw[j] - c0[j]) >> 6;
                c0[j] = kh1_dma_p2cp_qw[j];
            }
            vlog("kh1-vita: path2 pixels: %u KiB, copied: ref-tag image %u KiB, ref-tag elsewhere %u, cnt-tag image %u, "
                 "cnt-tag elsewhere %u, natgrid's recording %u, short runs %u\n", (kh1_dma_p2px_qw - a0) >> 6, d[0], d[1],
                 d[2], d[3], d[4], d[5]);
            a0 = kh1_dma_p2px_qw;
        }
        { /* 2026-12-07 (natra-small, dmawalk.c rasmall.h): renderer A's small sends at their send */
            extern int kh1_dma_rasmall;
            extern u32 kh1_dma_rs_n[8], kh1_vu1_rs_n[4];
            extern const char *kh1_dma_rs_what;
            static u32 r0[8], v0[4];
            u32 j, d[8], e[4];
            for (j = 0; j < 8; j++) { d[j] = kh1_dma_rs_n[j] - r0[j]; r0[j] = kh1_dma_rs_n[j]; }
            for (j = 0; j < 4; j++) { e[j] = kh1_vu1_rs_n[j] - v0[j]; v0[j] = kh1_vu1_rs_n[j]; }
            vlog("kh1-vita: rasmall=%d: programs alone taken %u (shapes learned %u, changed %u); P1 set-ups taken %u (written "
                 "directly %u, by ra_write %u); check: %u compared, %u differ (first: %s)\n", kh1_dma_rasmall, d[0], d[3], d[4],
                 d[1], e[0], d[2], d[5], d[6], kh1_dma_rs_what ? kh1_dma_rs_what : "none");
        }
        { /* #320 (dmawalk.c ra_shape): renderer A's chains with a block under 512 qw taken at their send */
            extern int kh1_dma_rablk;
            extern u32 kh1_dma_rablk_n;
            static u32 b0;
            vlog("kh1-vita: rablk=%d: renderer A chains taken with a block under 512 qw %u\n", kh1_dma_rablk,
                 kh1_dma_rablk_n - b0);
            b0 = kh1_dma_rablk_n;
        }
        break;
    }
}
