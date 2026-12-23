/* What host/null/dmawalk.c takes from host/port/vu1.c (session 137v), for the host tests that link
 * the chain walk without the VU1 path: kh1_dma_vu1 stays 0 in them, so VIF1's codes never reach
 * these, and with no clock the walk is not timed.  A call means a test turned the VU1 path on
 * without linking vu1.c: it stops the test. */
#include <stdio.h>
#include <stdlib.h>
#include "common.h"
#include "platform/vu1.h" /* (KH1_RB_T / KH1_RB_N, KH1Vu1C2Stats) */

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
int (*kh1_vu1_map_rowsref)(const u32 (*rows)[4], u32 nq); /* (2026-11-22, natmapop) */
/* 2026-12-22: v0.4.5's rowsonce / natshort callbacks (vu1.h), which dmawalk.c sets and only vu1.c calls */
int (*kh1_vu1_map_rowssame)(u32 gen);
u32 (*kh1_vu1_map_rowsgen)(void);
int (*kh1_vu1_map_shortput)(const u32 *s);
int (*kh1_vu1_map_sumlast)(const u32 *p, u32 *s);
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

/* DMA timing state normally supplied by the VU1 implementation. */
__attribute__((weak)) int kh1_clocksmp = 1;
__attribute__((weak)) int kh1_dma_cur_kind = 8; /* (weak: zstore_test defines both) */

/* 2026-11-13 (natmap.h, docs/native-map-renderer.md M3b): what host/port/natmap.c takes from vu1.c and natdraw.c.  The
 * tests that link the walk with natmap.c but not those leave kh1_natmap 0 (and kh1_dma_vu1 0), so these are never
 * reached; the arena is empty, so natmap's GPU room has no reserve */
#include "platform/natdraw.h"
/* (weak: tests that also link natdraw.c, cmdbuf_test, take its definitions) */
__attribute__((weak)) u8 *kh1_natvb_mem, *kh1_natvb_ixm;
__attribute__((weak)) u32 kh1_natvb_bytes, kh1_natvb_seq;
__attribute__((weak)) volatile u32 kh1_natvb_done;
__attribute__((weak)) volatile u32 kh1_natvb_page_epoch[KH1_NATVB_PAGES];
int kh1_vu1_map_ready(f32 *sc, u32 *f) { (void)sc; (void)f; none("kh1_vu1_map_ready"); return 0; }
int kh1_vu1_map_box_side(const f32 *box) { (void)box; none("kh1_vu1_map_box_side"); return 0; }
u32 kh1_vu1_map_rid; /* (natra-4: natmap.c sets it around its draws) */
void kh1_vu1_map_set_tw(u32 tw) { (void)tw; none("kh1_vu1_map_set_tw"); }
u32 kh1_vu1_map_draw(const u32 (*const *stub)[4], const u32 *tw, u32 n, u32 f) {
    (void)stub; (void)tw; (void)n; (void)f;
    none("kh1_vu1_map_draw");
    return 0;
}
u32 kh1_vu1_map_max(void) { return 1; }
void kh1_vu1_map_sc(const f32 *sc, int k, int on) {
    (void)sc;
    (void)k;
    (void)on;
    none("kh1_vu1_map_sc");
}
int kh1_vu1_map23_ready(int kind, f32 *sc) { (void)kind; (void)sc; none("kh1_vu1_map23_ready"); return 0; }
int kh1_vu1_map23_box_in(const f32 *box) { (void)box; none("kh1_vu1_map23_box_in"); return 0; }
int kh1_vu1_map23_pts_in(const void *v, u32 n) { (void)v; (void)n; none("kh1_vu1_map23_pts_in"); return 0; }
int kh1_vu1_map23_far_ok(const f32 *b, const void *v, u32 n) { (void)b; (void)v; (void)n; none("kh1_vu1_map23_far_ok"); return 0; }
int kh1_vu1_map_lazy; /* (2026-11-18, dmawalk.c nmc_send) */
void kh1_vu1_grid_unready(void) { }
int kh1_vu1_ra_on, kh1_vu1_ra_prog, kh1_vu1_draw_p1;
u32 kh1_vu1_p1_drawn;
void kh1_vu1_ra_set(int prog, const u32 (*q)[4]) { (void)prog; (void)q; }
void kh1_vu1_ra_off(void) { }
void kh1_vu1_ra_check(int prog, const u32 (*q)[4]) { (void)prog; (void)q; }
int kh1_vu1_prog_num(void) { return -1; }
int kh1_vu1_p1_block(const u32 (*q)[4], u32 nqw) { (void)q; (void)nqw; return 0; }
int kh1_vu1_p1_ready(void) { return 0; }
int kh1_vu1_far_ready(f32 *sc, u32 *f) { (void)sc; (void)f; return 0; }
u32 kh1_vu1_far_draw(const u32 (*const *s)[4], u32 n, u32 f) { (void)s; (void)n; (void)f; none("kh1_vu1_far_draw"); return 0; }
u32 kh1_vu1_map23_draw(const u32 (*const *stub)[4], const u32 *tw, u32 n) {
    (void)stub; (void)tw; (void)n;
    none("kh1_vu1_map23_draw");
    return 0;
}
u32 kh1_vu1_map23_max(void) { return 1; }
void kh1_vu1_c1_regs(u32 (*vfo)[4], u16 *vio, u32 *io, u32 (*memo)[4], u32 mem0, u32 nmem) {
    (void)vfo; (void)vio; (void)io; (void)memo; (void)mem0; (void)nmem;
    none("kh1_vu1_c1_regs");
}
/* (natmap C2) */
int kh1_vu1_c2;
KH1Vu1C2Stats kh1_vu1_c2_stats;
void kh1_vu1_grid_game(int kind, const u32 (*q)[4]) { (void)kind; (void)q; }
int kh1_vu1_map_setup(const u32 (*q)[4], const u32 *codes, u32 ncodes) {
    (void)q; (void)codes; (void)ncodes;
    none("kh1_vu1_map_setup");
    return 0;
}
int kh1_vu1_natsetup; /* (natmap C2 step 2) */
u32 kh1_vu1_natsetup_n[3];
u32 kh1_vu1_natsetup_chk[3], kh1_vu1_natsetup_bad[3];
/* (natmap T1: pipes.c's, weak for the tests that link it) */
__attribute__((weak)) int kh1_natmapt1;
__attribute__((weak)) void kh1_pipes_t1_mark(u32 on) { (void)on; }
/* (#229: pipes.c's first-repeat counts, which dmawalk.c's report prints; #262 found the -m32 tests not linking) */
__attribute__((weak)) u32 kh1_pipes_rep1_n, kh1_pipes_rep1_chk;
u32 kh1_vu1_natentry_n[3]; /* (natmap C3) */
int kh1_vu1_map_tag2(const u32 *w, void (*mark)(void)) { (void)w; (void)mark; none("kh1_vu1_map_tag2"); return 0; }
/* (natgrid's kept lists, natgrid.h kh1_natgrid_memo: off here, as the other natgrid calls) */
int kh1_natgrid_memo;
u32 kh1_natgrid_memo_chain(const u32 (*tags)[2], u32 from, u32 ntags, const KH1NatGridOut *o, u32 *cl, u32 *wl, u32 *nb,
                           u32 *nd) {
    (void)tags; (void)from; (void)ntags; (void)o; (void)cl; (void)wl; (void)nb; (void)nd;
    none("kh1_natgrid_memo_chain");
    return 0;
}
/* 2026-11-19 (docs/dma-vif-native.md step 3, dmawalk.c bowe): renderer B's header / program owed */
void kh1_vu1_b_owe(u32 num, u32 rgba, u32 f, u32 fl, const u32 *lights) { (void)num; (void)rgba; (void)f; (void)fl; (void)lights; none("kh1_vu1_b_owe"); }
void kh1_vu1_b_paid(void) {}
int kh1_vu1_obj_prog(void) { return -1; }
void kh1_vu1_obj_key(u32 num, u32 *rgba, u32 *f, u32 *fl) { (void)num; *rgba = *f = *fl = 0; }
/* 2026-11-23 (#280 gumcall, dmawalk.c; #297): never reached with the VU1 path off.  gumlive 0 keeps every CALLed
 * chain walked, so the hand-over digest (vu1.c's, KH1_HOST_HANDDIG) is never read or written */
int kh1_vu1_gumlive(void) { return 0; }
u32 kh1_vu1_hand_dig = 2166136261u, kh1_vu1_hand_n;
/* #325 (gifrec, dmawalk.c grec_report): pipes.c's recording-run counters, which this test does not link
 * (weak: a test that links pipes.c takes its own) */
u32 kh1_pipes_gr_runs __attribute__((weak)), kh1_pipes_gr_prims __attribute__((weak));
u32 kh1_pipes_gr_chk[3] __attribute__((weak));
