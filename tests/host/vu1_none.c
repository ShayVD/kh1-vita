/* What host/null/dmawalk.c takes from host/port/vu1.c (session 137v), for the host tests that link
 * the chain walk without the VU1 path: kh1_dma_vu1 stays 0 in them, so VIF1's codes never reach
 * these, and with no clock the walk is not timed.  A call means a test turned the VU1 path on
 * without linking vu1.c: it stops the test. */
#include <stdio.h>
#include <stdlib.h>
#include "common.h"
#include "platform/vu1.h" /* (2026-11-14: KH1_RB_T / KH1_RB_N, used below since rb-handover; the tests did not build) */

void (*kh1_vu1_kick)(const u32 *q, u32 nqw);
void (*kh1_vu1_draw)(const u32 *q, u32 nqw);
u32 (*kh1_vu1_clock)(void);
u32 *(*kh1_vu1_draw_room)(u32 maxqw);
void (*kh1_vu1_draw_take)(u32 nqw);
int kh1_vu1_natchain;

static void none(const char *what) {
    printf("vu1_none: %s called with the VU1 path off (link host/port/vu1.c)\n", what);
    exit(1);
}

void kh1_vif1_code(u32 w) { none("kh1_vif1_code"); }
void kh1_vif1_data(u32 w) { none("kh1_vif1_data"); }
void kh1_vif1_data_n(const u32 *w, u32 n) { none("kh1_vif1_data_n"); }
void kh1_vif1_end(void) { none("kh1_vif1_end"); }
/* 2026-11-07 (natcall, dmawalk.c): never reached with the VU1 path off */
int kh1_vu1_natcall;
u32 kh1_vu1_us;
/* (weak: the tests that link natdraw.c too take its own) */
int kh1_natvb_dry __attribute__((weak));
u32 kh1_natvb_seq __attribute__((weak));
void kh1_vif1_keep(int slot) { none("kh1_vif1_keep"); }
void kh1_vif1_back(int slot) { none("kh1_vif1_back"); }
const char *kh1_vif1_differs(int slot) { none("kh1_vif1_differs"); return 0; }
/* 2026-11-08 (natone, dmawalk.c): never reached with the VU1 path off */
int kh1_vu1_natone;
u32 *(*kh1_vu1_bd_room)(u32 maxqw);
void (*kh1_vu1_bd_hand)(const u32 *nqw, u32 n, u32 slot, u32 id);
void (*kh1_vu1_bd_mark)(void);
int kh1_vu1_bdraw(u32 (*tags)[2], u32 n, int dry) { none("kh1_vu1_bdraw"); return 0; }
void kh1_vu1_bdraw_rec_begin(u32 (*tags)[2], u32 n) { none("kh1_vu1_bdraw_rec_begin"); }
void kh1_vu1_bdraw_rec_end(void) { none("kh1_vu1_bdraw_rec_end"); }
/* 2026-11-13 (rb-handover: rbtime, natonetpl; dmawalk.c): never reached with the VU1 path off */
int kh1_rbtime, kh1_vu1_bd_why, kh1_vu1_bd_tpl, kh1_vu1_bd_sum_ok;
u32 *kh1_vu1_bd_sum;
u32 kh1_rb_us[KH1_RB_T], kh1_rb_n[KH1_RB_N], kh1_vu1_bd_tpl_n[6];
int kh1_vu1_bdraw_trusted(u32 (*tags)[2], u32 n) { none("kh1_vu1_bdraw_trusted"); return 0; }
int kh1_vu1_bd_would(u32 (*tags)[2], u32 n) { none("kh1_vu1_bd_would"); return 0; }
/* (dmawalk.c's other references, missing here since natp13w and p2same: the tests link no host main or P13 worker) */
u32 *(*kh1_vu1_p13_get)(u32 nqw, u32 *end);
void (*kh1_vu1_p13_put)(u32 *p, u32 outqw, u32 end);
int kh1_vu1_p13_build(u32 *p, u32 outqw) { none("kh1_vu1_p13_build"); return 0; }
__attribute__((weak)) unsigned long kh1_host_frame(void) { return 0; } /* (weak: present_test has its own) */
/* (natgrid's, since 0.0.30: only reached with the VU1 path on) */
#include "platform/natgrid.h"
u32 kh1_natgrid_gen = 1;
int kh1_vu1_grid_kind; /* (0.0.52: the chain dmawalk.c replays or records, vu1.c's) */
void (*kh1_natgrid_before_reset)(void);
int kh1_natgrid_replay(const u32 *data, u32 qwc, const KH1NatGridOut *o, u32 *cl, u32 *wl, u32 *nb, u32 *nd) {
    none("kh1_natgrid_replay");
    return 0;
}
int kh1_natgrid_rec_begin(const u32 *data, u32 qwc) { none("kh1_natgrid_rec_begin"); return 0; }
void kh1_natgrid_rec_code(u32 cmd) { none("kh1_natgrid_rec_code"); }
void kh1_natgrid_rec_mscnt(void) { none("kh1_natgrid_rec_mscnt"); }
void kh1_natgrid_rec_direct(const u32 *q, u32 nqw) { none("kh1_natgrid_rec_direct"); }
void kh1_natgrid_rec_direct_src(const u32 *src, u32 n) { none("kh1_natgrid_rec_direct_src"); }
void kh1_natgrid_rec_end(int clean, u32 cl, u32 wl) { none("kh1_natgrid_rec_end"); }
void kh1_natgrid_flush(void) {} /* (0.0.44: nothing held without the VU1 path) */
/* (gsimage.c's wait for the walker, host/null/plat_null.c's since 0.0.19: no walker in the tests) */
__attribute__((weak)) void kh1_walk_sync(int why) { (void)why; }
/* Standalone GS tests have no PPP producer/scope. */
int kh1_pppnative;
void kh1_ppp_barrier(void) { }
/* 2026-11-14: dmawalk.c's references since dma-walk (vu1.c's own): the tests linking the walk did not link unless
 * they defined these themselves (zstore_test.c does: weak here) */
int kh1_clocksmp __attribute__((weak));
int kh1_dma_cur_kind __attribute__((weak));
