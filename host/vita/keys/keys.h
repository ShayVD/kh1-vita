/* The Vita runner's config.txt keys by subsystem (#342).  host/vita/main.c's config_key takes the keys that set
 * main.c's own state (iso=, title=, frames=, gpu=, gsq=, wide=, ...) itself; every other line it hands to each
 * subsystem's table below in turn (main.c key_tables), and a line no table takes goes to the mod menu
 * (menu.c kh1_vita_menu_config).  Each table is a function of host/vita/keys/keys_<subsystem>.c that returns 1
 * when the key is one of its own (and sets it), 0 otherwise; the file's head comment is its keys' usage text.
 *
 * A new key goes in its subsystem's file (docs/DEBUG.md "Where a new config key goes"): its handler in the
 * table, its usage entry in the file's comment.  Only a key that sets a static of main.c stays in main.c.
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

/* main.c's file-scope declarations the handlers read (main.c keeps its own copies) */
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
extern int kh1_natgumhome;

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

#endif
