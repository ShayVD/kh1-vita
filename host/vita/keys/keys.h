/* The Vita runner's config.txt keys by subsystem (#342).  host/vita/main.c's config_key takes the keys that set
 * main.c's own state (iso=, title=, frames=, gpu=, gsq=, wide=, ...) itself; every other line it hands to each
 * subsystem's table below in turn (main.c key_tables), and a line no table takes goes to the mod menu
 * (menu.c kh1_vita_menu_config).  Each table is a function of host/vita/keys/keys_<subsystem>.c that returns 1
 * when the key is one of its own (and sets it), 0 otherwise; the file's head comment is its keys' usage text.
 *
 * A new key goes in its subsystem's file (docs/DEBUG.md "Where a new config key goes"): its handler in the
 * table, its usage entry in the file's comment.  Only a key that sets a static of main.c stays in main.c.
 * The watchdog's lines of a subsystem's keys are in the same file: kh1_keys_<subsystem>_log_window(PART), which
 * main.c's watchdog calls every 2 s at the place each part had there, so the log keeps its order; a new line of
 * a key goes in its part.
 * tools/vita/keydump.py dumps every key's name, handler, default and usage text from main.c and these files.
 *
 * The headers are main.c's, so a handler reads the same declarations wherever it lives.
 *
 * Not part of the PS2 build. */
#ifndef KH1_VITA_KEYS_H
#define KH1_VITA_KEYS_H

#include <psp2/ctrl.h>
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/display.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include "common.h"
#include "platform/natmap.h"
#include "platform/natobj.h"
#include "platform/target.h"
#include "platform/deep_profile.h"
#include "platform/vu0r_native.h"
#include "platform/primprep.h"
#include "../../port/ppp_batch.h"
#include "platform/ovl.h"
#include "present.h"
#include "gsmem.h"
#include "gsregs.h"
#include "gsqueue.h"
#include "platform/gxmrec.h"
#include "vita.h"
#include "dmawalk.h"
#include "platform/cmdbuf.h"
#include "platform/vu1.h"
#include "platform/natdraw.h"
#include "platform/natgrid.h"
#include "platform/view.h"

#define vlog kh1_vita_log

/* main.c's declarations the handlers and the watchdog lines read (main.c keeps its own copies) */
extern u32 kh1_cmd_natvb_bad, kh1_cmd_natvb_checked, kh1_cmd_natvb_gxmbad, kh1_cmd_natvb_mchecked, kh1_cmd_natvb_mbad;
extern u32 kh1_cmd_natvb_state[4], kh1_cmd_natvb_gstate[4], kh1_cmd_natvb_gjoins, kh1_cmd_natvb_gnojoin[4];
extern int kh1_cmd_natvbcheck;
extern u32 kh1_dma_nat_direct_n, kh1_dma_nat_mixed_n, kh1_pipes_nat_dir_ends, kh1_pipes_nat_wholes;
extern u32 kh1_natgumhome_n[4];
extern u32 kh1_dma_gd_n[8]; /* #319 (dmawalk.c gumcall=3 / 4): records read at the call, the check mode's counts */
extern u32 kh1_vu1_gd_n[3]; /* #319 (vu1_draw.h kh1_vif1_gc_draw): Gummi batches started at the call */
extern int kh1_objstat;
extern u32 kh1_objstat_n[8];
extern u32 kh1_scene_stat[6];
extern int kh1_vita_fxcheap;
extern u32 kh1_vita_fxcheap_progs;
extern volatile u32 kh1_vita_pend_us, kh1_vita_pend_us_start, kh1_vita_pend_rt[8], kh1_vita_pend_full;
extern volatile u32 kh1_vita_pend_in, kh1_vita_pend_out, kh1_vita_pend_nowait;
extern volatile u32 kh1_vita_vcopy_kib, kh1_vita_pend_smp, kh1_vita_pend_smp_read_ns, kh1_vita_pend_smp_write_ns;
extern volatile u32 kh1_vita_scene_waits;
extern int kh1_cmd_jclook;
extern const char *kh1_vita_pad_script;
extern int kh1_vita_perfcount;
extern int kh1_vita_picgaps;
extern int kh1_vita_shaderlog;
extern int kh1_scene_time, kh1_scene_log;
extern int kh1_iop_cb;
extern int kh1_iop_mem_fast;
extern int kh1_spu2_neon;
extern int kh1_vita_snd, kh1_vita_snd_core, kh1_vita_snd_prio;
extern int kh1_vita_snd_rec;
extern int kh1_vita_dmaasync;
extern int kh1_vita_dmacore;
extern u32 kh1_vita_natjc_mb;
extern u32 kh1_vita_natvb_mb, kh1_vita_natvb_draws;
extern int kh1_vita_pendfast;
extern int kh1_vita_pendgpu;
extern int kh1_vita_unidedup;
extern u32 kh1_pipes_nat_cull, kh1_pipes_nat_draws, kh1_pipes_nat_tris;
extern int kh1_pipes_nat_span;
extern int kh1_pipes_rq_frame, kh1_pipes_gxm_count;
extern int kh1_dma_natref, kh1_dma_natbulk;
extern int kh1_dma_natdirect;
extern int kh1_dma_natgsdirect; /* #324 (dmawalk.c pm_*) */
extern u32 kh1_dma_ngd_n[4];
extern int kh1_dma_gifrec; /* #325 (dmawalk.c w_grec) */
extern u32 kh1_dma_grec_n[5];
extern u32 kh1_pipes_gr_runs, kh1_pipes_gr_prims, kh1_pipes_gr_chk[3];
extern int kh1_natgumhome;

/* #348: main.c's watchdog window's starting counts (the watchdog's own copies, kept between windows), which the
 * subsystems' lines take their window's share from: kh1_vita_wd0(KH1_WD_GPU) is the watchdog's gpu0,
 * kh1_vita_wd0(KH1_WD_PART + 1) its part0[1] */
enum {
    KH1_WD_GPU, KH1_WD_FIN, KH1_WD_NFIN, KH1_WD_VU, KH1_WD_KICK, KH1_WD_GBUSY, KH1_WD_GWAIT, KH1_WD_GWAITS,
    KH1_WD_QBUSY, KH1_WD_QWAIT, KH1_WD_QWAITS, KH1_WD_QPAGES, KH1_WD_RBUSY, KH1_WD_RWAIT, KH1_WD_RWAITS,
    KH1_WD_PART, KH1_WD_FAT = KH1_WD_PART + 5, KH1_WD_NFAT = KH1_WD_FAT + 4, KH1_WD_LD = KH1_WD_NFAT + 4
};
u32 kh1_vita_wd0(int which);
int kh1_vita_frameparts_on(void); /* main.c's frameparts= */
extern u32 kh1_gs_load_us, kh1_gs_loads, kh1_gs_loads_same, kh1_gs_load_bytes; /* host/null/gsimage.c */
extern volatile u32 kh1_vita_us_gpu, kh1_vita_us_finish, kh1_vita_finishes, kh1_vita_us_part[5]; /* host/vita/gxm.c */
extern volatile u32 kh1_vita_us_finish_at[4], kh1_vita_finishes_at[4]; /* host/vita/gxm.c */

/* the subsystems' tables, in the order main.c's key_tables asks them */
int kh1_keys_natobj(char *line, char *v);
int kh1_keys_natmap(char *line, char *v);
int kh1_keys_vu(char *line, char *v);
int kh1_keys_dma(char *line, char *v);
int kh1_keys_ppp(char *line, char *v);
int kh1_keys_gs(char *line, char *v);
int kh1_keys_gpu(char *line, char *v);
int kh1_keys_audio(char *line, char *v);
int kh1_keys_game(char *line, char *v);
int kh1_keys_debug(char *line, char *v);

/* the subsystems' watchdog lines, a part a place in main.c's watchdog */
void kh1_keys_natobj_log_window(int part);
void kh1_keys_natmap_log_window(int part);
void kh1_keys_vu_log_window(int part);
void kh1_keys_dma_log_window(int part);
void kh1_keys_ppp_log_window(int part);
void kh1_keys_gs_log_window(int part);
void kh1_keys_gpu_log_window(int part);
void kh1_keys_game_log_window(int part);
void kh1_keys_game_frame(u32 frame); /* 2026-11-30: nanwatch= (keys_game.c), every game frame */

#endif
