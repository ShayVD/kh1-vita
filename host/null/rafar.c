/* 2026-12-07 (natra-far): natfar's sends without the VU model's set-up (include/platform/rafar.h).  Not part of the PS2
 * build. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common.h"
#include "platform/rafar.h"
#include "platform/vu1.h"

int kh1_rafar = 1;
u32 kh1_rafar_n[8];
u32 kh1_rafar_what;
u32 kh1_rafar_w[4];
/* (the GS worker, dmawalk.c img_piece) one of natfar's IMAGE pieces */
void kh1_rafar_img(u32 qw, int bound, u32 us) {
    kh1_rafar_w[0]++;
    kh1_rafar_w[1] += qw;
    kh1_rafar_w[2] += bound != 0;
    kh1_rafar_w[3] += us;
}

int atexit(void (*)(void));
#ifndef __vita__
static void rafar_report(void) {
    const u32 *n = kh1_rafar_n;
    printf("kh1-host: rafar=%d: far / P2 object sends %u; set-ups left out %u (P2 %u), written late for a refused block "
           "%u; check: compared %u (P2 %u), differ %u (fields %x)\n",
           kh1_rafar, n[6], n[0], n[1], n[2], n[3], n[5], n[4], kh1_rafar_what);
    { /* (with KH1_HOST_CLOCK=1: dmawalk.c's other VIF1 sends of the far mesh shape, the game thread's cost) */
        extern u32 kh1_dma_ovs[5][4];
        printf("kh1-host: rafar=%d: far mesh shape sends %u, %u ms (VU1 %u ms)\n", kh1_rafar, kh1_dma_ovs[0][0],
               kh1_dma_ovs[0][1] / 1000, kh1_dma_ovs[0][2] / 1000);
        { /* 2026-12-18 (ovparts, 0.4.40): the other VIF1 sends' time by part, ms */
            extern u32 kh1_dma_ovp[5][6];
            static const char *const on[4] = { "far mesh", "program alone", "set-up only", "END block" };
            int i;
            for (i = 0; i < 4; i++)
                printf("kh1-host: ovparts %s: %u sends; ms entry %u, recognising %u, tags and set-up read %u, state and "
                       "hand-on %u, natfar's draw %u, after %u\n", on[i], kh1_dma_ovs[i][0], kh1_dma_ovp[i][0] / 1000,
                       kh1_dma_ovp[i][1] / 1000, kh1_dma_ovp[i][2] / 1000, kh1_dma_ovp[i][3] / 1000,
                       kh1_dma_ovp[i][4] / 1000, kh1_dma_ovp[i][5] / 1000);
        }
        { /* 2026-12-18 (nmlparts, 0.4.41; pipes.c kh1_pipes_nml_*): the map materials' lookups */
            extern u32 kh1_pipes_nml_n[8], kh1_pipes_nml_us[6], kh1_pipes_pal_part[6][2], kh1_pipes_nml_gus[8];
            const u32 *c = kh1_pipes_nml_n, *u = kh1_pipes_nml_us;
            printf("kh1-host: nmlparts: map lookups %u: last texture %u, hinted stamp hit %u, other stamp hit %u, "
                   "version %u, other hashed %u, decode %u, none %u; ms stamp %u, get %u, slot scan %u, flush %u, "
                   "texture op %u, palette %u\n", c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], u[0] / 1000,
                   u[1] / 1000, u[2] / 1000, u[3] / 1000, u[4] / 1000, u[5] / 1000);
            printf("kh1-host: nmlparts: the get's ms by answer: hinted %u, other stamp %u, version %u, hashed %u, decode "
                   "%u, none %u\n", kh1_pipes_nml_gus[2] / 1000, kh1_pipes_nml_gus[3] / 1000, kh1_pipes_nml_gus[4] / 1000,
                   kh1_pipes_nml_gus[5] / 1000, kh1_pipes_nml_gus[6] / 1000, kh1_pipes_nml_gus[7] / 1000);
            {
                extern u32 kh1_pipes_lk_raw[2][2];
                printf("kh1-host: lkraw: map %u lookups %u us, others %u lookups %u us\n", kh1_pipes_lk_raw[0][0],
                       kh1_pipes_lk_raw[0][1], kh1_pipes_lk_raw[1][0], kh1_pipes_lk_raw[1][1]);
                {
                    extern u32 kh1_pipes_lk_ops[16][5], kh1_pipes_lk_ans[7][2], kh1_pipes_lk_pal[7][2];
                    int i;
                    printf("kh1-host: lkop2 by op (fn lookups us, palette got lookups us):");
                    for (i = 0; i < 16 && kh1_pipes_lk_ops[i][0]; i++)
                        printf(" %08x %u %u, %u %u;", kh1_pipes_lk_ops[i][0], kh1_pipes_lk_ops[i][1], kh1_pipes_lk_ops[i][2],
                               kh1_pipes_lk_ops[i][3], kh1_pipes_lk_ops[i][4]);
                    printf("\nkh1-host: lkop2 by answer (lookups us):");
                    for (i = 0; i < 7; i++) printf(" %u %u;", kh1_pipes_lk_ans[i][0], kh1_pipes_lk_ans[i][1]);
                    printf(" by palette:");
                    for (i = 0; i < 7; i++) printf(" %u %u;", kh1_pipes_lk_pal[i][0], kh1_pipes_lk_pal[i][1]);
                    printf("\n");
                }
            }
            printf("kh1-host: palparts (lookups / ms): map DIRECT's %u / %u, srcop %u / %u, clutpeek %u / %u, read same "
                   "%u / %u, read got %u / %u, none %u / %u\n", kh1_pipes_pal_part[0][0], kh1_pipes_pal_part[0][1] / 1000,
                   kh1_pipes_pal_part[1][0], kh1_pipes_pal_part[1][1] / 1000, kh1_pipes_pal_part[2][0],
                   kh1_pipes_pal_part[2][1] / 1000, kh1_pipes_pal_part[3][0], kh1_pipes_pal_part[3][1] / 1000,
                   kh1_pipes_pal_part[4][0], kh1_pipes_pal_part[4][1] / 1000, kh1_pipes_pal_part[5][0],
                   kh1_pipes_pal_part[5][1] / 1000);
        }
        printf("kh1-host: rafar: natfar's IMAGE pieces on the GS worker %u (%u KiB), %u bound to their source, %u ms\n",
               kh1_rafar_w[0], kh1_rafar_w[1] >> 6, kh1_rafar_w[2], kh1_rafar_w[3] / 1000);
    }
}
#endif
int kh1_rafar_mode(void) {
    static int init;
    if (!init) {
        init = 1;
#ifndef __vita__
        if (getenv("KH1_HOST_RAFAR")) kh1_rafar = atoi(getenv("KH1_HOST_RAFAR"));
        atexit(rafar_report);
#endif
    }
    return kh1_rafar;
}
/* the VU's registers as the written set-up left them, against the game's data q: what natfar's draws take from q
 * (vu1.c kh1_vu1_ra_set for P4, kh1_vu1_grid_game's C2 slot for P2) */
void kh1_rafar_check(int num, const u32 (*q)[4]) {
    static u32 vf[32][4];
    u16 vi[16];
    u32 io, d, p = (u32)num & 7, chk[8], bad[8], what[8];
    memcpy(chk, kh1_vu1_ra_chk, sizeof chk); /* (raset=2's counts, which ra_check moves, kept as they were) */
    memcpy(bad, kh1_vu1_ra_bad, sizeof bad);
    memcpy(what, kh1_vu1_ra_what, sizeof what);
    kh1_vu1_ra_what[p] = 0;
    kh1_vu1_ra_check(num, q); /* (the matrix nd0_mat makes from the VU against q's; vf31; I; P2's fog A / B) */
    d = kh1_vu1_ra_what[p];   /* (this set-up's differing fields alone) */
    memcpy(kh1_vu1_ra_chk, chk, sizeof chk);
    memcpy(kh1_vu1_ra_bad, bad, sizeof bad);
    memcpy(kh1_vu1_ra_what, what, sizeof what);
    kh1_vu1_c1_regs(vf, vi, &io, 0, 0, 0);
    if (num == 2) {
        d &= 1 | 8; /* (P2's colour scale is vf27, not vf31; its F is not I) */
        if (memcmp(vf[27], q[6], 16)) d |= 2;
        kh1_rafar_n[5]++;
    } else
        d &= 1 | 2 | 4;
    kh1_rafar_n[3]++;
    if (!d) return;
    kh1_rafar_n[4]++;
    kh1_rafar_what |= d;
}
/* (dmawalk.c ra_send) k 0: a far / P2 object send seen; 1: its set-up left out, natfar drew the block; 2: written for
 * a refused block */
void kh1_rafar_note(int k, int num) {
    if (k == 0) kh1_rafar_n[6]++;
    else if (k == 1) {
        kh1_rafar_n[0]++;
        if (num == 2) kh1_rafar_n[1]++;
    } else
        kh1_rafar_n[2]++;
}
/* the Vita's window line (host/vita/main.c, after the raset= line): this window's counts */
void kh1_rafar_window(void (*log)(const char *fmt, ...)) {
    static u32 n0[8], w0[4];
    u32 d[8], w[4], k;
    for (k = 0; k < 8; k++) d[k] = kh1_rafar_n[k] - n0[k];
    for (k = 0; k < 4; k++) w[k] = kh1_rafar_w[k] - w0[k];
    memcpy(n0, kh1_rafar_n, sizeof n0);
    memcpy(w0, kh1_rafar_w, sizeof w0);
    log("kh1-vita: rafar=%d: far / P2 object sends %u; set-ups left out of VU1 %u (P2 %u), written for a refused block %u; "
        "check: compared %u (P2 %u), differ %u (fields %x); textures on the gs worker: %u IMAGE pieces (%u KiB), %u bound "
        "to their source, %u ms\n",
        kh1_rafar, d[6], d[0], d[1], d[2], d[3], d[5], d[4], kh1_rafar_what, w[0], w[1] >> 6, w[2], w[3] / 1000);
}
