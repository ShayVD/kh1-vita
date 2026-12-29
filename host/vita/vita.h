/* The Vita platform's own calls between its files (host/vita/).  Not part of the PS2 build. */
#ifndef KH1_VITA_H
#define KH1_VITA_H

/* display.c */
/* native-plan.md stage 0: a thread the watchdog's `threads:` line reports (main.c) */
void kh1_vita_thread_note(int uid, const char *name);
int kh1_vita_display_init(const void *frame_copy_send);
void kh1_vita_present_on(void);
void kh1_vita_status(unsigned long frames, unsigned reads);
void kh1_vita_fill(unsigned int abgr);
void kh1_vita_display_finish(void); /* 2026-11-05: sceGxmFinish and sceGxmDisplayQueueFinish */
extern int kh1_vita_presenttrace;
void kh1_vita_presenttrace_init(void);
void kh1_vita_presenttrace_poll(void); /* watchdog only; export after capture stops */
/* main.c (2026-11-05): the GS worker, the recorder and the GPU frame's thread idle and the GPU finished, then the
 * process ends (code) or, with code < 0, the caller goes on (the menu's Restart, before its sceAppMgrLoadExec) */
void kh1_vita_quit(int code);
/* session 136: the picture drawn by the GPU (gxm.c) instead of the GS model's buffer */
void kh1_vita_present_gpu(void);
void kh1_vita_draw(void);
void kh1_vita_display_mode(int mode, int strip_always); /* config.txt wide= / strip= (display.c) */
int kh1_vita_frame_copied(void); /* display.c: a frame copy was sent since the last call */
void kh1_vita_gxm_latch(void);   /* gxm.c: the display target, whole, kept for the present */

/* gxm.c (session 136): the GPU renderer.  init: 0 when it can run; frame: one frame of the command recorder
 * (host/null/pipes.c's kh1_pipes_frame_hook); present: the display target into vita2d's open scene */
extern int kh1_vita_shacc_ext; /* gxm.c: try SceShaccCgExt's extensions (shark_init) first */
extern int kh1_vita_shacc_restart; /* gxm.c: config.txt's shacc_restart=1 */
extern int kh1_vita_shadertest; /* gxm.c: config.txt's shadertest=1 */
int kh1_vita_gxm_init(void);
int kh1_vita_gxm_ready(void);
int kh1_vita_gxm_present(float x, float y, float w, float h);
void kh1_vita_gxm_stats(unsigned int *frames, unsigned int *draws, unsigned int *skipped, unsigned int *scenes);
/* gxm.c (2026-10-31): config.txt's gputime=1, the scenes' GPU time by target kind (target.h's KH1_RT_*, the last
 * one untracked), polled by its own thread */
#define KH1_GT_KINDS 9
/* gxm.c (2026-10-31): config.txt's present= (1, the default: each picture presented once from the display target;
 * 0 the copy as before), and whether there is a picture to present */
extern int kh1_vita_present_direct;
int kh1_vita_gxm_fresh(void);
extern int kh1_vita_gputime;
extern volatile unsigned int kh1_vita_gt_us[KH1_GT_KINDS], kh1_vita_gt_n[KH1_GT_KINDS], kh1_vita_gt_small_us,
    kh1_vita_gt_small_n, kh1_vita_gt_polls;
int kh1_vita_gputime_thread(unsigned int args, void *argp);
/* vitagl.c (2026-12-07, natra-8): config.txt's gpuprobe=, a class of draws left out a window at a time (vitagl.c) */
enum { KH1_GP_NONE, KH1_GP_MAPOPAQUE, KH1_GP_MAPATEST, KH1_GP_MAPBLEND, KH1_GP_NATIVE, KH1_GP_GS, KH1_GP_TARGETS,
       KH1_GP_NODISCARD, KH1_GP_MAPGEOM, KH1_GP_CLASSES };
extern int kh1_vita_gpuprobe;
extern volatile unsigned int kh1_vita_gp_cls;
extern unsigned int kh1_vita_gp_n[KH1_GP_CLASSES][2], kh1_vita_gp_cut[2], kh1_vita_gp_form[2][4];

/* pad.c: the buttons as sceCtrl read them this frame (for main.c's own screens) */
unsigned int kh1_vita_buttons(void);
/* pad.c: config.txt's rcam= (1 the right stick a free camera, 2 its x as L2 / R2, 0 the stick as it is), rcaminv= (the
 * free camera's up / down the other way) and rcaminvx= (its left / right, rcam=1 and 2) */
extern int kh1_vita_rcam, kh1_vita_rcam_inv, kh1_vita_rcam_invx;

/* menu.c: the port's menu (a tap in the middle of the front touch screen or L + R + START; docs/port-menu.md) and
 * the cutscene pause menu (START in a scene, host/port/sceneskip.c scenepause=) */
void kh1_vita_menu_init(int *wide, int *late_wait, int *strip, int gpu_on);
int kh1_vita_menu_config(const char *key, const char *value); /* config.txt's fps= swapox= reartouch= volume= */
int kh1_vita_menu_poll(void);                     /* each vblank: 1 the port's menu, 2 the cutscene pause menu */
void kh1_vita_menu_run(void (*redraw)(void), int which); /* that menu, the game paused, until it is closed */
void kh1_vita_menu_draw(void);                    /* display.c's draw: the FPS counter and the menu */
int kh1_vita_menu_overlay(void);                  /* the menu is up: draw even with no new picture */
int kh1_vita_menu_swallow(unsigned int held);     /* pad.c: the game sees no buttons while 1 */
extern int kh1_vita_menu_open;                    /* config.txt's menuopen=: 1 the centre tap, 2 L + R + START */
extern volatile int kh1_vita_snd_hold;            /* audio.c: the mixer held (the cutscene pause menu) */
extern int kh1_vita_swap_ox, kh1_vita_rear_touch;  /* config.txt's swapox= / reartouch= (pad.c) */
extern int kh1_vita_volume;                       /* config.txt's volume= (audio.c) */
extern volatile u32 kh1_vita_pictures;            /* whole pictures made (the FPS counter's) */

/* movie.c (track B): the movies, decoded from the disc image.  init: movie.c's back end (host/port/movie.c), after
 * config.txt's movies=; draw: from display.c's draw in the vitaGL scene, 1 when it drew the movie's picture */
extern int kh1_vita_movies;
void kh1_vita_movie_init(void);
int kh1_vita_movie_draw(void);
int kh1_vita_movies_on(void); /* a movie is playing: drawn every vblank */

/* main.c: the data directory, "ux0:data/kh1" */
extern const char kh1_vita_dir[];
/* main.c: a line into kh1.log (session 136: gxm.c's) */
void kh1_vita_log(const char *fmt, ...);

#endif
