/* config.txt's keys of
 * the native object renderer (host/port/natobj.c: the objects' meshes, the parts' programs) and the model
 * draws' count (host/ovr/mdl.c)
 * (#342: host/vita/main.c's config_key hands them to this table, host/vita/keys/keys.h).
 *
 *   ux0:data/kh1/config.txt   optional "key=value" lines:
 *       natobj=2              2026-11-13 (docs/native-objects-renderer.md): 1 (O3) the objects' shadow mode: each
 *                             drawn model part found or read by its chain, natone's chains matched to them; 2 (O4,
 *                             the Vita's default since 0.0.167) also draws the P18 parts (up to 32 bones) from native
 *                             meshes in place of their chains (needs dmaasync=0; [O4] / [O5] lines); 0 off.  2026-11-17
 *                             (issue 155): P11 / P15 / P10 parts too, up to 31 bones, the colour a uniform of the draw
 *       objstat=1             2026-11-13 (diagnostic, docs/native-objects-renderer.md O1): every model draw
 *                             (mdldraw func_001606d0) counted: models, distinct ones, unmoved ones, bones, parts
 *       natobjmb=N            2026-11-17 (issue 155): natobj=2's part meshes, MiB of natvb's arena (default 8 since 2026-11-23, 5 since
 *                             2026-11-19, was 2; at most a third of it (a quarter before 2026-11-23), cut a MiB at a
 *                             time to fit since 2026-11-20; a full reserve is laid out again with natobjevict=0)
 *       natobjevict=0         #312 (2026-11-24, natobj.c): a full natobj reserve refuses parts until the GPU is past
 *                             it, then is laid out again (every mesh rebuilt), as before; 1, the default: the meshes
 *                             least recently drawn (whose last draw the GPU passed) give their room back, one at a
 *                             time, and b3870gpu's meshes are retired at a quarter of it ("[O4] natobjevict" line)
 *       b3870room=0           #344 (2026-11-25, natobj.c / b3870mesh.c): with natobjevict=1, b3870gpu's meshes kept as
 *                             #312's one set, retired at a quarter of the reserve; 1, the default: each mesh in a room of
 *                             its own, given back when b3870 replaces the mesh (once the GPU is past its last draw) and
 *                             evicted by least recent draw as natobj's ("[O4] b3870room" line: the reserve's peak)
 *       natobjpack=0          2026-11-19 (docs/dma-vif-native.md step 2): natobj's parts with two matrices a bone, at
 *                             most 31 bones (as before); 1, the default: one matrix a bone, up to 4 bone groups a part
 *       natobjf=0             2026-11-19 (docs/dma-vif-native.md step 4, fourth): a part's fog F baked in its mesh, a
 *                             part seen under another F back on its chain (as before); 1, the default: F by draw
 *       natobjprog=N          2026-11-18 (issue 155): the programs natobj=2 draws natively, a bit each (bit 18 P18, 11
 *                             P11, 15 P15, 10 P10, 13 P13; default all five, 0x4ac00); a part noted or run as another falls back
 *       natobj12=0            #404: P12 lit rigid parts back on their chains
 *       natobj13=0            2026-11-20 (docs/dma-vif-native.md step 4, fifth): P13's skinned parts back on their chains
 *                             (natvb13's runs, as before); 1 natobj=2 draws each from a GPU-skinned mesh of the whole
 *                             part, its colour and F by draw (natobj.c kh1_natobj_skmesh); 2 (the default, #311) also
 *                             parts with vertices of more than five bones, through a merged slot
 *                             (2026-11-24 diagnostics, each as 2 otherwise: 12 a part of more than one bone group on its
 *                             chain, 13 one of five bones a vertex, 14 one of more than two; 15 the meshes built, the
 *                             parts on their chains; 16 drawn, the VU's registers left as they were; 17 as 2; 18 the I
 *                             register set after too, as before 0.0.218: Sora's legs gone in the Guard Armor fight.
 *                             They were 2-8 on 0.0.214-0.0.218); the "[O4] natobj=2" line's "p13 bones" counts the
 *                             parts still refused for bones (#335)
 *       natobjsk=1            2026-11-25 (#353, a diagnostic): the "[O4] natobj13 parts" line, the skinned parts drawn
 *                             natively, a row a mesh, each draw's bone matrices checked (natobj.c no_sk_seen); 0, the
 *                             default: no table, no line
 *       natobjvu=0            2026-11-23 (docs/dma-vif-native.md "Step 2, the rest"): a part natobj has no program noted
 *                             for (no walked chain matched it) goes on its chain, as before; 1 (the default) it takes
 *                             the program the VU is at when the part is drawn
 *       vifmodel=1            #323 (2026-12-16, docs/dma-vif-native.md "vifmodel"): the VIF1 / VU1 model written at
 *                             each send, as before (the default); 0 rasmall's writes put in an ordered log the model
 *                             pays before anything else comes into it; 2 the check (written and logged, each pay
 *                             compared)
 *       vmstep=2              #323 (0.4.29): with vifmodel=0, step 2's writers in the log too (natobj, the P1 / P4
 *                             draws' swaps); 1 step 1's only (rasmall's programs and P1 set-ups)
 *       obmax=0               #323 (2026-12-16): natobj's parts of more than 64 packets go on their chain (VU model, P13 run
 *                             on it), as before; 1 (the default) up to 128 (vu1.c OB_MAX; Agrabah's go to 81)
 *       natobjvs=0            #314 (docs/dma-vif-native.md "Step 2: the VU state written once"): the VU state natone's
 *                             runs would leave for a native part (the double buffer's swaps, TOP / ITOP, the PATH1
 *                             marks) replayed packet by packet, as before, each part and pay counted in vu1.replayed;
 *                             1 (the default) written once (host/port/vu1.c ob_swaps)
 *       rbprof=0              2026-12-02 (docs/native-rb.md step 1): no [RB] lines; 1, the default: renderer B's cost on
 *                             the game thread (the part task by state, the model draws), the GS worker (natobj's
 *                             payloads, w_objtex) and the GPU thread (natobj's ops recorded, its submit), 1 in 8 timed
 *       rbtex=0               2026-12-02 (docs/native-rb.md step 1): renderer B's texture send (func_0015ff78's state 2)
 *                             walked as before; 1, the default: taken at the game's call, the chain read in place, the
 *                             same ops put with no DMA walk (dmawalk.c kh1_dma_ot_take); 2 also the walk's tag list made
 *                             and compared
 *       rbop=0                2026-12-02 (docs/native-rb.md step 2): a part's texture send and its native draw as the
 *                             three GS queue ops of before (w_send, w_objtex, w_native_dir); 1: as one op (dmawalk.c
 *                             w_rbpart), the same calls in the same order on the GS worker; 2, the default since
 *                             0.4.31 (#409): also a part whose mesh chain is walked (natone's w_bdraw or packet by
 *                             packet): its texture send's ops, the mesh send's start and the chain as one op
 *                             (dmawalk.c w_rbbd / w_rbpw)
 *       ikpf=0                natrb-8 (docs/native-rb.md step 5): the skeleton's pass without asking for the next
 *                             bones' rows ahead (host/ovr/ik.c); 1, the default: asked for; 2 the A/B (neonprof=1's
 *                             timed passes alternate, the [RB] skeleton line gives us a plain bone with and without)
 *       aimfix=0              #569 (docs/missing-limbs.md): the fourth word of an aim bone's translation, which no code
 *                             writes, left as the game's heap has it, as before: one that reads as an infinity or a NaN
 *                             loses the arm, leg or waist from that bone down; 1, the default: such a word put to 0
 *                             before the skeleton's pass (host/ovr/ik.c) and counted (the "aimfix=" line, only in a
 *                             window that had one; the bone, the model and the word for the first 16 of a run)
 *       aimbad=1              #569, a TEST KEY that changes the game: fffffffe put into the fourth word of every bone's
 *                             translation of each new character (the word aimfix= is about): with aimfix=0 its limbs are
 *                             missing, with aimfix=1 it is whole; N > 1 bone N's word only; 0, the default: nothing
 *       rbmat=0               natrb-11 (docs/native-rb.md): natobj's draws through matdedup's compare and copy of their
 *                             matrices as before; 1, the default: set without them (vitagl.c); 2 the check (the compare
 *                             made and counted: the [RB] matrices line's "kept under rbmat=0")
 *       opsample=1            natrb-11: every op of the GPU thread's submit timed (two clock reads each) as before; 8,
 *                             the default: one in 8 (pseudo-random), its us x8 in the gpu ops / gpu parts / [RB] sums;
 *                             0 none (those lines' ms 0); subtime=1 times every op
 *       rbpay=0               natrb-12 (docs/native-rb.md): natobj's payload built in no_pay and copied into the GS
 *                             queue's pool as before; 1, the default: written in the pool's room (natobj.c / vu1.c);
 *                             2 the check (both built, compared: the [RB] payload line)
 *       rbcms=0               natrb-12: natobj's ops' matrices copied into the GPU thread's op as before; 1, the
 *                             default: read where the payload holds them (pipes.c); 2 the check (copied, compared)
 *       atfobj=0              #470 (cmdbuf.c atf_obj_frame), the default: the lit object draws (skin 3) keep the alpha
 *                             test's discard, as before; 1: drawn with none when no fragment can fail the test and
 *                             that adds no program or pipeline change to the frame (needs atfree=1 or 2); 3: whenever none
 *                             can fail it, whatever it adds (a measure); 2, or atfree=2, checks and changes nothing (the
 *                             "atfobj=" line)
 *       atfstat=1             #470 (cmdbuf.c atfstat; a diagnostic, it reads every native vertex): the native draws atfree
 *                             does not ask about, by vertex kind: how many have the alpha test's discard, how many of
 *                             them could never fail it and what stops the others, and their area on the screen (the
 *                             "atfstat" lines); 0, the default: no count, no line
 *       mopf=0                natrb-9: the same for the motion's own loops (host/ovr/motion.c: the curves' keys and rows,
 *                             the joints); 1, the default; 2 the A/B (the [RB] motion line: us a curve with and without)
 *
 * Not part of the PS2 build. */
#include "keys.h"
#include "../../ovr/ovr.h" /* (natrb-4: the skeleton line) */

int kh1_keys_natobj(char *line, char *v) {
    if (strcmp(line, "natobjpack") == 0) { extern int kh1_natobj_pack; kh1_natobj_pack = atoi(v); } /* 2026-11-19: one matrix a bone, 62 bones a part */
    else if (strcmp(line, "natobjf") == 0) { extern int kh1_natobj_fdraw; kh1_natobj_fdraw = atoi(v); } /* 2026-11-19: a part's F by draw (natobj.c no_cb_f) */
    else if (strcmp(line, "natobjvu") == 0) kh1_natobj_vuprog = atoi(v); /* 2026-11-23: a part with no noted program takes the VU's */
    else if (strcmp(line, "vifmodel") == 0) { extern int kh1_vu1_vifmodel; kh1_vu1_vifmodel = atoi(v); } /* #323 */
    else if (strcmp(line, "vmstep") == 0) { extern int kh1_vu1_vmstep; kh1_vu1_vmstep = atoi(v); } /* #323 bisect */
    else if (strcmp(line, "obmax") == 0) { extern int kh1_vu1_obmax; kh1_vu1_obmax = atoi(v); } /* #323 */
    else if (strcmp(line, "natobjvs") == 0) { extern int kh1_vu1_natobjvs; kh1_vu1_natobjvs = atoi(v); } /* #314: 0 a part's VU state replayed per packet */
    else if (strcmp(line, "natobjfd") == 0) { extern int kh1_natobj_fdlate; kh1_natobj_fdlate = atoi(v); } /* 2026-11-22: func_0015fd20's copy only for a part that goes on its chain */
    else if (strcmp(line, "natobj12") == 0) kh1_natobj_p12 = atoi(v) != 0;
    else if (strcmp(line, "natobj13") == 0) { extern int kh1_natobj_p13; kh1_natobj_p13 = atoi(v); } /* 2026-11-20: P13's skinned parts native (natobj.c kh1_natobj_skmesh) */
    else if (strcmp(line, "rbprof") == 0) kh1_rbprof = atoi(v); /* 2026-12-02 (docs/native-rb.md): the [RB] lines */
    else if (strcmp(line, "rbcut") == 0) { extern int kh1_cmd_rbcut_on; kh1_cmd_rbcut_on = atoi(v); } /* 2026-12-18 (B2 census) */
    else if (strcmp(line, "rbop") == 0) { extern int kh1_dma_rbop; kh1_dma_rbop = atoi(v); } /* 2026-12-02: one op a part */
    else if (strcmp(line, "ikpf") == 0) { extern int kh1_ovr_ikpf; kh1_ovr_ikpf = atoi(v); } /* natrb-8: ik's prefetch */
    else if (strcmp(line, "aimfix") == 0) { extern int kh1_ovr_aimfix; kh1_ovr_aimfix = atoi(v); } /* #569: 0 an aim bone's word left as it is */
    else if (strcmp(line, "aimbad") == 0) { extern int kh1_ovr_aimbad; kh1_ovr_aimbad = atoi(v); } /* #569: the test key */
    else if (strcmp(line, "mopf") == 0) { extern int kh1_ovr_mopf; kh1_ovr_mopf = atoi(v); } /* natrb-9: motion's */
    else if (strcmp(line, "rbmat") == 0) { extern int kh1_vita_rbmat; kh1_vita_rbmat = atoi(v); } /* natrb-11 */
    else if (strcmp(line, "rbpay") == 0) { extern int kh1_natobj_rbpay; kh1_natobj_rbpay = atoi(v); } /* natrb-12 */
    else if (strcmp(line, "rbcms") == 0) { extern int kh1_pipes_rbcms; kh1_pipes_rbcms = atoi(v); } /* natrb-12 */
    else if (strcmp(line, "rbfold") == 0) { extern int kh1_nat_rbfold; kh1_nat_rbfold = atoi(v); } /* 2026-12-18 (natdraw.c kh1_nat_fold) */
    else if (strcmp(line, "opsample") == 0) { /* natrb-11: 0, 1 or a power of two */
        extern int kh1_vita_opsample;
        int n = atoi(v);
        kh1_vita_opsample = n <= 1 ? n : n & (n - 1) ? 8 : n;
    }
    else if (strcmp(line, "rbtex") == 0) { extern int kh1_dma_rbtex; kh1_dma_rbtex = atoi(v); } /* 2026-12-02: state 2 at the call */
    else if (strcmp(line, "natobjsk") == 0) kh1_natobj_skseen_on = atoi(v); /* 2026-11-25 (#353): the [O4] natobj13 parts table */
    else if (strcmp(line, "natobj") == 0) { /* 2026-11-13: host/port/natobj.c, the objects' shadow mode (O3) */
        extern int kh1_natobj;
        kh1_natobj = atoi(v);
    }
    else if (strcmp(line, "natobjmb") == 0) { /* 2026-11-17 (issue 155): O4's mesh reserve in natvb's arena, MiB */
        extern u32 kh1_natobj_reserve_mb;
        kh1_natobj_reserve_mb = (u32)atoi(v);
    }
    else if (strcmp(line, "natobjevict") == 0) { extern int kh1_natobj_evict; kh1_natobj_evict = atoi(v); } /* #312: 0 the reserve laid out again when full */
    else if (strcmp(line, "b3870room") == 0) kh1_b3870_room = atoi(v); /* #344: 0 b3870gpu's meshes as one set (#312's) */
    else if (strcmp(line, "natobjprog") == 0) { /* 2026-11-18 (issue 155): the programs O4 draws natively */
        extern u32 kh1_natobj_progs;
        kh1_natobj_progs = (u32)strtoul(v, 0, 0);
    }
    else if (strcmp(line, "atfobj") == 0) { extern int kh1_cmd_atfobj; kh1_cmd_atfobj = atoi(v); } /* #470 */
    else if (strcmp(line, "atfstat") == 0) { extern int kh1_cmd_atfstat; kh1_cmd_atfstat = atoi(v); } /* #470 */
    else if (strcmp(line, "objstat") == 0) { /* 2026-11-13: host/ovr/mdl.c, the model draws counted */
        extern int kh1_objstat;
        kh1_objstat = atoi(v);
    }
    else return 0;
    return 1;
}

/* The watchdog's lines of these keys (#342): host/vita/main.c's watchdog calls kh1_keys_natobj_log_window(PART)
 * every 2 s at the place each part had there, so the log keeps its order; a new line goes in its part */
void kh1_keys_natobj_log_window(int part) {
    switch (part) {
    case 1:
        {
            extern int kh1_cmd_atfobj, kh1_cmd_atfstat;
            extern u32 kh1_cmd_atfobj_n[15];
            static u32 b0[15];
            u32 b[15];
            extern u32 kh1_cmd_atfstat_n[7][9];
            extern double kh1_cmd_atfstat_a[7][4], kh1_cmd_atfstat_o[2];
            u32 k;
            for (k = 0; k < 15; k++) b[k] = kh1_cmd_atfobj_n[k] - b0[k], b0[k] += b[k];
            vlog("kh1-vita: atfobj=%d: %u lit object draws with no discard (%u indices) of %u that cannot fail (no record %u), "
                 "program and pipeline changes %u, with every discard %u; runs: %u cannot fail of %u asked; not: vertex alpha "
                 "unknown %u, texture %u, palette %u, the test can fail %u, the worker a frame ahead %u; check mode %u "
                 "compared, %u differing\n", kh1_cmd_atfobj, b[2], b[11], b[10], b[12], b[14], b[13], b[1], b[0], b[3], b[4],
                 b[5], b[6], b[7], b[8], b[9]);
            if (kh1_cmd_atfstat) /* (the run's totals) */
                vlog("kh1-vita: atfstat lit draws (so far): screens: cannot fail %u, with no discard %u\n",
                     (u32)kh1_cmd_atfstat_o[0], (u32)kh1_cmd_atfstat_o[1]);
            for (k = 0; kh1_cmd_atfstat && k < 6; k++) { /* #470: totals of the run, not the window's */
                const u32 *a = kh1_cmd_atfstat_n[k];
                const double *w = kh1_cmd_atfstat_a[k];
                vlog("kh1-vita: atfstat skin %u (so far): %u runs, %u with the discard: %u cannot fail (%u of them blended or "
                     "no depth write); not: vertex alpha unknown %u, texture %u, palette %u, the vertices' alpha %u, the "
                     "texels' %u; screens: all %u, discard %u, cannot fail %u, of it opaque %u\n", k, a[0], a[1], a[2], a[8],
                     a[3], a[4], a[5], a[6], a[7], (u32)w[0], (u32)w[1], (u32)w[2], (u32)w[3]);
            }
        }
        { /* #569 (host/ovr/ik.c, docs/missing-limbs.md): the aim bones' words put to 0; no line in a window with none */
            extern int kh1_ovr_aimfix, kh1_ovr_aimbad;
            extern u32 kh1_ovr_aimfix_n, kh1_ovr_aimbad_n[2];
            const char *kh1_ovr_aim_rec(u32 k, u32 *r);
            const char *name;
            static u32 a0, c0;
            u32 a = kh1_ovr_aimfix_n, c = kh1_ovr_aimbad_n[0], r[3];
            if (c != c0)
                vlog("kh1-vita: aimbad=%d is ON (a test key that changes the game), aimfix=%d: fffffffe put into the fourth "
                     "words of %u new characters (%u this run, %u words)\n", kh1_ovr_aimbad, kh1_ovr_aimfix, c - c0, c,
                     kh1_ovr_aimbad_n[1]);
            if (a != a0)
                vlog("kh1-vita: aimfix=%d: %u aim bones' fourth words read as an infinity or a NaN, put to 0 (%u this run)\n",
                     kh1_ovr_aimfix, a - a0, a);
            for (; a0 < a && (name = kh1_ovr_aim_rec(a0, r)); a0++)
                vlog("kh1-vita: aimfix: %08x in bone %u of %u of %s\n", r[2], r[0], r[1],
                     *name ? name : "a model with no actor");
            a0 = a;
            c0 = c;
        }
        if (kh1_rbprof) { /* 2026-12-02 (docs/native-rb.md step 1): renderer B's cost by thread, this window */
            extern int kh1_dma_rbtex;
            extern int kh1_dma_rbop, kh1_dma_rbop_pub;
            extern u32 kh1_dma_rbo_n[6];
            static u32 o0[6];
            u32 o[6];
            extern u32 kh1_dma_rbt_n[5], kh1_dma_rbw_us[3], kh1_dma_rbw_n[3], kh1_pipes_rbr_n, kh1_pipes_rbr_us;
            extern volatile u32 kh1_vita_rbs_us[KH1_GXM_OPS], kh1_vita_rbs_n[KH1_GXM_OPS];
            static u32 g0[2][KH1_RBP_N], t0[5], w0[2][3], r0[2], s0[2][KH1_GXM_OPS];
            u32 g[2][KH1_RBP_N], t[5], w[2][3], r[2], sb[2][KH1_GXM_OPS], ot[2] = { 0, 0 }, j;
            for (j = 0; j < KH1_RBP_N; j++) {
                g[0][j] = kh1_rbp_us[j] - g0[0][j], g0[0][j] = kh1_rbp_us[j];
                g[1][j] = kh1_rbp_n[j] - g0[1][j], g0[1][j] = kh1_rbp_n[j];
            }
            for (j = 0; j < 5; j++) t[j] = kh1_dma_rbt_n[j] - t0[j], t0[j] = kh1_dma_rbt_n[j];
            for (j = 0; j < 3; j++) {
                w[0][j] = kh1_dma_rbw_us[j] - w0[0][j], w0[0][j] = kh1_dma_rbw_us[j];
                w[1][j] = kh1_dma_rbw_n[j] - w0[1][j], w0[1][j] = kh1_dma_rbw_n[j];
            }
            for (j = 0; j < 6; j++) o[j] = kh1_dma_rbo_n[j] - o0[j], o0[j] = kh1_dma_rbo_n[j];
            r[0] = kh1_pipes_rbr_us - r0[0], r0[0] = kh1_pipes_rbr_us;
            r[1] = kh1_pipes_rbr_n - r0[1], r0[1] = kh1_pipes_rbr_n;
            for (j = 0; j < KH1_GXM_OPS; j++) {
                u32 us = kh1_vita_rbs_us[j], n = kh1_vita_rbs_n[j];
                sb[0][j] = us - s0[0][j], s0[0][j] = us;
                sb[1][j] = n - s0[1][j], s0[1][j] = n;
                if (j != KH1_GXM_DRAW && j != KH1_GXM_SET_UNIFORMS && j != KH1_GXM_SET_PROGRAMS && j != KH1_GXM_SET_TEXTURE)
                    ot[0] += sb[0][j], ot[1] += sb[1][j];
            }
            vlog("kh1-vita: [RB] rbprof=1 game thread (1 in 8 timed): part tasks %u ms (%u calls); in them header / program "
                 "sends %u ms (%u), texture sends %u ms (%u), natobj draws %u ms (%u); model draws %u ms (%u); rbtex=%d: %u "
                 "texture sends taken at the call, not taken %u (shape) %u (switch); check %u compared, %u differ\n",
                 g[0][KH1_RBP_TASK] / 1000, g[1][KH1_RBP_TASK], g[0][KH1_RBP_HDR] / 1000, g[1][KH1_RBP_HDR],
                 g[0][KH1_RBP_TEX] / 1000, g[1][KH1_RBP_TEX], g[0][KH1_RBP_DRAW] / 1000, g[1][KH1_RBP_DRAW],
                 g[0][KH1_RBP_MDL] / 1000, g[1][KH1_RBP_MDL], kh1_dma_rbtex, t[0], t[1], t[2], t[3], t[4]);
            vlog("kh1-vita: [RB] rbprof=1 gs worker (1 in 8 timed): natobj payloads %u ms (%u), the other native payloads "
                 "%u ms (%u), w_objtex %u ms (%u); gpu thread: natobj ops recorded %u ms (%u, 1 in 8 timed); submit in "
                 "natobj's forms: draws %u ms (%u), uniforms %u ms (%u), programs %u ms (%u), textures %u ms (%u), "
                 "other %u ms (%u)\n",
                 w[0][0] / 1000, w[1][0], w[0][1] / 1000, w[1][1], w[0][2] / 1000, w[1][2], r[0] / 1000, r[1],
                 sb[0][KH1_GXM_DRAW] / 1000, sb[1][KH1_GXM_DRAW], sb[0][KH1_GXM_SET_UNIFORMS] / 1000,
                 sb[1][KH1_GXM_SET_UNIFORMS], sb[0][KH1_GXM_SET_PROGRAMS] / 1000, sb[1][KH1_GXM_SET_PROGRAMS],
                 sb[0][KH1_GXM_SET_TEXTURE] / 1000, sb[1][KH1_GXM_SET_TEXTURE], ot[0] / 1000, ot[1]);
            /* (natrb-4: the other ops while natobj's form is set, by kind; a scene's begin waits for the GPU) */
            vlog("kh1-vita: [RB] the other ops in natobj's forms: begin %u ms (%u), end %u ms (%u), tex upload %u ms (%u), "
                 "pal fill %u ms (%u), pal readback %u ms (%u), target upload %u ms (%u), blit %u ms (%u), region %u ms "
                 "(%u)\n", sb[0][KH1_GXM_BEGIN_SCENE] / 1000, sb[1][KH1_GXM_BEGIN_SCENE], sb[0][KH1_GXM_END_SCENE] / 1000,
                 sb[1][KH1_GXM_END_SCENE], sb[0][KH1_GXM_TEX_UPLOAD] / 1000, sb[1][KH1_GXM_TEX_UPLOAD],
                 sb[0][KH1_GXM_PAL_FILL] / 1000, sb[1][KH1_GXM_PAL_FILL], sb[0][KH1_GXM_PAL_READBACK] / 1000,
                 sb[1][KH1_GXM_PAL_READBACK], sb[0][KH1_GXM_TARGET_UPLOAD] / 1000, sb[1][KH1_GXM_TARGET_UPLOAD],
                 sb[0][KH1_GXM_BLIT] / 1000, sb[1][KH1_GXM_BLIT], sb[0][KH1_GXM_SET_REGION] / 1000,
                 sb[1][KH1_GXM_SET_REGION]);
            vlog("kh1-vita: [RB] rbop=%d: %u parts put as one GS queue op, %u holds put alone (another op first), %u PATH1 "
                 "marks taken in, %u payloads not natobj's; %u parts put as one op with their walked mesh send (rbop=2), %u "
                 "mesh sends held and put alone\n", kh1_dma_rbop, o[0], o[1], o[2], o[3], o[4], o[5]);
            { /* natrb-11 (docs/native-rb.md): natobj's matrices set without matdedup (vitagl.c kh1_vita_rbm_n) */
                extern int kh1_vita_rbmat, kh1_vita_opsample;
                extern volatile u32 kh1_vita_rbm_n[3];
                static u32 z0[3];
                u32 z[3];
                for (j = 0; j < 3; j++) z[j] = kh1_vita_rbm_n[j] - z0[j], z0[j] = kh1_vita_rbm_n[j];
                vlog("kh1-vita: [RB] rbmat=%d: %u natobj draws' matrices set without matdedup's compare and copy; check: "
                     "%u compared, %u kept under rbmat=0 (opsample=%d: the submit's ops timed one in %d)\n", kh1_vita_rbmat,
                     z[0], z[1], z[2], kh1_vita_opsample, kh1_vita_opsample > 1 ? kh1_vita_opsample : 1);
            }
            { /* natrb-12 (docs/native-rb.md): natobj's payloads built in the pool's room, its ops' matrices read in place */
                extern int kh1_natobj_rbpay, kh1_pipes_rbcms;
                extern u32 kh1_natobj_rbpay_n[3], kh1_pipes_rbcms_n[3];
                static u32 a0[3], b0[3];
                u32 a[3], b[3];
                for (j = 0; j < 3; j++) {
                    a[j] = kh1_natobj_rbpay_n[j] - a0[j], a0[j] = kh1_natobj_rbpay_n[j];
                    b[j] = kh1_pipes_rbcms_n[j] - b0[j], b0[j] = kh1_pipes_rbcms_n[j];
                }
                vlog("kh1-vita: [RB] rbpay=%d: %u natobj payloads written in the pool's room (no copy); check: %u compared, "
                     "%u differ; rbcms=%d: %u natobj ops' matrices read in place; check: %u compared, %u differ\n",
                     kh1_natobj_rbpay, a[0], a[1], a[2], kh1_pipes_rbcms, b[0], b[1], b[2]);
            }
            { /* natrb-10 (docs/native-rb.md step 3): natobj's texture sets by their way (vitagl.c kh1_vita_rbt_*) */
                extern volatile u32 kh1_vita_rbt_n[6], kh1_vita_rbt_us[4];
                static u32 x0[6], y0[4];
                u32 x[6], y[4];
                for (j = 0; j < 6; j++) x[j] = kh1_vita_rbt_n[j] - x0[j], x0[j] = kh1_vita_rbt_n[j];
                for (j = 0; j < 4; j++) y[j] = kh1_vita_rbt_us[j] - y0[j], y0[j] = kh1_vita_rbt_us[j];
                vlog("kh1-vita: [RB] natobj's texture sets: %u ms (%u) a cache slot's, %u ms (%u) loose (GS memory read), "
                     "%u ms (%u) a target's, %u ms (%u) nothing bound; %u with a palette, %u with the parameters set\n",
                     y[2] / 1000, x[2], y[3] / 1000, x[3], y[1] / 1000, x[1], y[0] / 1000, x[0], x[4], x[5]);
            }
            { /* natrb-7 (docs/native-rb.md): natobj's cached runs in the recording (cmdbuf.c kh1_cmd_rbj_n), apart from
               * natvbjoin's line, which counts the map's runs too */
                extern u32 kh1_cmd_rbj_n[7];
                static u32 b0[7];
                u32 b[7];
                for (j = 0; j < 7; j++) b[j] = kh1_cmd_rbj_n[j] - b0[j], b0[j] = kh1_cmd_rbj_n[j];
                vlog("kh1-vita: [RB] natobj's runs: %u drawn, %u joined into the draw before (%u KiB of indices, %u KiB of "
                     "matrices written); a command of their own: %u after a CLUT command, %u after another command, %u "
                     "another reason\n", b[0], b[1], b[5] >> 10, b[6] >> 10, b[2], b[3], b[4]);
            }
            { /* 2026-12-18 (B2 census, cmdbuf.c rb_cut; docs/native-rb.md "B2"): natobj's runs a CLUT command keeps
               * apart from the draw before, by what else differs */
                extern u32 kh1_cmd_rbcut[20];
                extern int kh1_cmd_rbcut_on;
                static u32 c0[20];
                u32 x[20];
                for (j = 0; j < 20; j++) x[j] = kh1_cmd_rbcut[j] - c0[j], c0[j] = kh1_cmd_rbcut[j];
                if (kh1_cmd_rbcut_on) vlog("kh1-vita: [RB] rbcut (B2 census): %u runs after a CLUT command; draw before not cached-native %u, cull "
                     "%u, vertex kind %u; texture entry %u (key differs only in TEX0 %u, sampler too %u, pipelines/uniforms "
                     "too %u; same texture format %u), palette slot alone %u, key %u, nothing else %u; CLUT no-op %u, CPU "
                     "fill %u, readback %u; matrices over the draw's %u; both opaque %u; same state among the 16 before %u "
                     "(both opaque %u)\n", x[0], x[1], x[2], x[3], x[4], x[8], x[9], x[10], x[15], x[5], x[6], x[7], x[11],
                     x[12], x[13], x[14], x[16], x[17], x[18]);
            }
            { /* natrb-6 (docs/native-rb.md natrb-5): the GS worker's idles and the pool frees they put on the recording
               * queue (pipes.c nat_idle), the ops that end the GPU thread's joins of natobj's draws */
                extern u32 kh1_pipes_idle_n[2];
                static u32 i0[2];
                u32 id[2];
                for (j = 0; j < 2; j++) id[j] = kh1_pipes_idle_n[j] - i0[j], i0[j] = kh1_pipes_idle_n[j];
                vlog("kh1-vita: [RB] gs worker idle %u times, %u of them putting a pool free on the recording queue "
                     "(rbop=%d, publish a part %d)\n", id[0], id[1], kh1_dma_rbop, kh1_dma_rbop_pub);
            }
            { /* natrb-4 (docs/native-rb.md step 3): the recording of natobj's ops by part (pipes.c kh1_pipes_rbn_us, as
               * the "recording's native draws" line) */
                extern volatile u32 kh1_pipes_rbn_us[7];
                static u32 n0[7];
                u32 d[7];
                for (j = 0; j < 7; j++) d[j] = kh1_pipes_rbn_us[j] - n0[j], n0[j] = kh1_pipes_rbn_us[j];
                vlog("kh1-vita: [RB] recording of natobj's ops: %u ms the records' assembly, %u the matrices' fold, %u the "
                     "draws' joins, %u the batcher and new commands, %u the matrices into the ring, %u the rest\n",
                     d[3] / 1000, d[0] / 1000, d[4] / 1000, d[5] / 1000, d[6] / 1000, (d[1] + d[2]) / 1000);
            }
            { /* 2026-12-18 (rbfold, natdraw.c kh1_nat_fold): the fold's coefficients kept by mapping, its rows fetched ahead */
                extern int kh1_nat_rbfold;
                extern u32 kh1_nat_rbfold_n[4], kh1_nat_fold_n;
                static u32 f0[4], m0;
                u32 f[4], m = kh1_nat_fold_n - m0;
                for (j = 0; j < 4; j++) f[j] = kh1_nat_rbfold_n[j] - f0[j], f0[j] = kh1_nat_rbfold_n[j];
                m0 = kh1_nat_fold_n;
                vlog("kh1-vita: [RB] rbfold=%d: %u folds on kept coefficients, %u coefficients made (%u matrices folded); "
                     "check: %u compared, %u differ\n", kh1_nat_rbfold, f[0], f[1], m, f[2], f[3]);
            }
            { /* natrb-4 (docs/native-rb.md step 5): the skeleton's pass (host/ovr/ik.c) and forms.h's cos / sin memo */
                extern u32 kh1_ovr_ik_n[16], kh1_ovr_cs_n[2];
                static u32 k0[10], c0[2], ic0;
                u32 k[10], c[2], ic = kh1_ovr_calls[OVR_IK] - ic0;
                for (j = 0; j < 10; j++) k[j] = kh1_ovr_ik_n[j] - k0[j], k0[j] = kh1_ovr_ik_n[j];
                for (j = 0; j < 2; j++) c[j] = kh1_ovr_cs_n[j] - c0[j], c0[j] = kh1_ovr_cs_n[j];
                ic0 = kh1_ovr_calls[OVR_IK];
                if (k[9]) /* (neonprof=1: the timed passes' us scaled to every pass) */
                    for (j = 6; j < 9; j++) k[j] = (u32)((unsigned long long)k[j] * ic / k[9] / 1000);
                vlog("kh1-vita: [RB] skeleton: %u ik passes; bones %u plain, %u to a target, %u two-bone IK (%u ground "
                     "rays), %u other; %u func_00163150; est. ms (neonprof=1, %u passes timed): plain %u, other bones %u, "
                     "func_00163150 %u; cos / sin memo %u calls, %u misses\n", ic, k[0], k[1], k[2], k[3], k[4], k[5],
                     k[9], k[6], k[7], k[8], c[0], c[1]);
                { /* natrb-8: ikpf=2's A/B, the timed passes' plain bones with and without the prefetch */
                    extern int kh1_ovr_ikpf;
                    static u32 a0[6];
                    u32 a[6];
                    for (j = 0; j < 6; j++) a[j] = kh1_ovr_ik_n[10 + j] - a0[j], a0[j] = kh1_ovr_ik_n[10 + j];
                    {
                        extern int kh1_ovr_mopf;
                        extern u32 kh1_ovr_mo_ab[6];
                        static u32 m0[6];
                        u32 mm[6], q;
                        for (q = 0; q < 6; q++) mm[q] = kh1_ovr_mo_ab[q] - m0[q], m0[q] = kh1_ovr_mo_ab[q];
                        if (kh1_ovr_mopf == 2)
                            vlog("kh1-vita: [RB] motion mopf=2 A/B (timed passes, the curves and joints): %u ns a curve "
                                 "with the prefetch (%u curves, %u passes), %u ns without (%u curves, %u passes)\n",
                                 mm[2] ? (u32)((unsigned long long)mm[0] * 1000 / mm[2]) : 0, mm[2], mm[4],
                                 mm[3] ? (u32)((unsigned long long)mm[1] * 1000 / mm[3]) : 0, mm[3], mm[5]);
                    }
                    if (kh1_ovr_ikpf == 2)
                        vlog("kh1-vita: [RB] skeleton ikpf=2 A/B (timed passes): a plain bone %u ns with the prefetch (%u "
                             "bones, %u passes), %u ns without (%u bones, %u passes)\n",
                             a[2] ? (u32)((unsigned long long)a[0] * 1000 / a[2]) : 0, a[2], a[4],
                             a[3] ? (u32)((unsigned long long)a[1] * 1000 / a[3]) : 0, a[3], a[5]);
                }
            }
        }
        if (kh1_objstat)
            vlog("kh1-vita: [O1] objstat=1: %u model draws (%u skinned), %u distinct models (%u more past the "
                 "table), %u draws unmoved since their model's last; %u bones, %u parts, %u of them drawn\n",
                 kh1_objstat_n[0], kh1_objstat_n[4], kh1_objstat_n[5], kh1_objstat_n[6], kh1_objstat_n[7],
                 kh1_objstat_n[1], kh1_objstat_n[2], kh1_objstat_n[3]);
        { /* #344 (natobj.c b3870room): the reserve's peak this window, b3870gpu's rooms */
            extern KH1NatObjDraw kh1_natobj_drawn;
            extern int kh1_natobj_evict;
            static u32 f0[5];
            u32 d[5], j, pk = kh1_natobj_res_peak();
            for (j = 0; j < 5; j++) d[j] = kh1_natobj_fx_n[j] - f0[j], f0[j] = kh1_natobj_fx_n[j];
            if (kh1_natobj_drawn.reserve_bytes && kh1_natobj_evict)
                vlog("kh1-vita: [O4] b3870room=%d: reserve peak %u KiB (now %u of %u); b3870gpu rooms made %u, replaced %u, "
                     "given back %u, evicted in use %u, refused %u\n", kh1_b3870_room, pk >> 10,
                     kh1_natobj_drawn.reserve_used >> 10, kh1_natobj_drawn.reserve_bytes >> 10, d[0], d[1], d[2], d[3], d[4]);
        }
        if (kh1_natobj_evlog_n) { /* 2026-12-01 (docs/trickmaster-0.0.238.md): the parts whose meshes were evicted, so
                                   * a part missing on screen after an eviction can be told from a model no longer drawn */
            char b[512];
            u32 j, n = 0, k = kh1_natobj_evlog_n < 8 ? kh1_natobj_evlog_n : 8;
            for (j = 0; j < k && n < sizeof b - 48; j++) {
                const KH1NatObjEvicted *v = &kh1_natobj_evlog[j];
                n += (u32)snprintf(b + n, sizeof b - n, " %08x%s (%u draws ago, %u KiB)", (unsigned)v->chain,
                                   v->lin ? "/z" : "", (unsigned)v->age, (unsigned)v->kib);
            }
            vlog("kh1-vita: [O4] natobjevict parts (first %u):%s\n", (unsigned)k, b);
            kh1_natobj_evlog_n = 0;
        }
        break;
    case 2:
        if (kh1_natobj_skseen_on) { /* 2026-11-24 (Sora's legs in the Guard Armor fight; natobjsk=1): the skinned parts
                                     * drawn natively (natobj.c no_sk_seen), the table cleared each window */
            static char skb[1600];
            kh1_natobj_sk_line(skb, sizeof skb, 1);
            vlog("kh1-vita: [O4] natobj13 parts:%s\n", skb);
        }
        break;
    }
}
