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
 *       natobjvs=0            #314 (docs/dma-vif-native.md "Step 2: the VU state written once"): the VU state natone's
 *                             runs would leave for a native part (the double buffer's swaps, TOP / ITOP, the PATH1
 *                             marks) replayed packet by packet, as before, each part and pay counted in vu1.replayed;
 *                             1 (the default) written once (host/port/vu1.c ob_swaps)
 *
 * Not part of the PS2 build. */
#include "keys.h"

int kh1_keys_natobj(char *line, char *v) {
    if (strcmp(line, "natobjpack") == 0) { extern int kh1_natobj_pack; kh1_natobj_pack = atoi(v); } /* 2026-11-19: one matrix a bone, 62 bones a part */
    else if (strcmp(line, "natobjf") == 0) { extern int kh1_natobj_fdraw; kh1_natobj_fdraw = atoi(v); } /* 2026-11-19: a part's F by draw (natobj.c no_cb_f) */
    else if (strcmp(line, "natobjvu") == 0) kh1_natobj_vuprog = atoi(v); /* 2026-11-23: a part with no noted program takes the VU's */
    else if (strcmp(line, "natobjvs") == 0) { extern int kh1_vu1_natobjvs; kh1_vu1_natobjvs = atoi(v); } /* #314: 0 a part's VU state replayed per packet */
    else if (strcmp(line, "natobjfd") == 0) { extern int kh1_natobj_fdlate; kh1_natobj_fdlate = atoi(v); } /* 2026-11-22: func_0015fd20's copy only for a part that goes on its chain */
    else if (strcmp(line, "natobj13") == 0) { extern int kh1_natobj_p13; kh1_natobj_p13 = atoi(v); } /* 2026-11-20: P13's skinned parts native (natobj.c kh1_natobj_skmesh) */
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
