/* The Vita's mod menu (docs/vita-build.md "The mod menu"): a tap in the middle of the front touch screen pauses
 * the game and opens a list of the port's own options, most of them config.txt's keys, changed live where the
 * port can and written back to ux0:data/kh1/config.txt when the menu closes.  The game never reads the front
 * touch screen (the PS2 had none), so the tap takes nothing from it.
 *
 *   Widescreen          wide=: the 16:9 wide view (1), 4:3 stretched (2), 4:3 in black bars (0); live (the view,
 *                       the HUD's anchors and the present are only parameters: host/port/view.c, plat_null.c)
 *   Right stick camera  rcam=: free (1: left / right and up / down), left / right only (2: as L2 / R2), off (0,
 *                       the PS2's right stick); live (pad.c, fieldcam.c)
 *   Camera up / down    rcaminv=1: the free camera's up / down the other way; live
 *   FPS counter         fps=1: the pictures a second, top right; live
 *   Swap circle / cross swapox=1: the Japanese disc's circle-confirms swapped to cross-confirms; live (pad.c)
 *   Rear touch L2/R2/L3/R3 reartouch=0: the rear pad's quarters off (no presses from the hands holding it); live
 *   Volume              volume=0..100: the sound's output level (audio.c); live
 *   Frame catch-up      latewait=: on (0, frames after a late one run without waiting) or off (1); live
 *   Renderer            renderer=native or gs: needs a restart (its shaders and the recorder are set up at start)
 *   Status strip        strip=1; live
 *   Skip cutscenes      skipscenes=1: START skips an event scene (the game's own skip run) or a script movie
 *                       (host/port/sceneskip.c); off (0) by default; live
 *   Restart / Quit      sceAppMgrLoadExec of the app's own eboot / sceKernelExitProcess (unsaved progress is lost)
 *
 * 0.0.45: two tabs, Main (the list above) and Debug, L / R (or a tap on a tab's name) to go from one to the other:
 *   Skip movies         skipmovies=1: every movie (the opening, the title's demo, the endings) ends as it opens, as
 *                       movies=0's stub does, so a new game goes from the title straight to the Dive's first room;
 *                       live, and turned on while a movie plays it ends that one (host/port/movie.c)
 *   Destiny Islands     distart=1 (0.0.46): from the next boot, the game plays itself (main.c di_start) from the title
 *     debug start       through the Dive (sword kept, shield given up) into the Destiny Islands room, then hands over
 *                       the controls; the tab's "Restart game" saves and restarts into it
 *
 * While it is open the game thread waits here, inside its vblank (main.c), after the GS worker and the GPU
 * frame's thread have finished their queues, so the options can change the GS side's parameters and the menu
 * draws the last picture itself.  The sound's threads go on.  Its buttons are kept from the game until all are
 * released.  Touch: a tap on a row changes it (its left third steps back), a tap outside the panel closes it.
 * Not part of the PS2 build. */
#include <psp2/appmgr.h>
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/sysmodule.h>
#include <psp2/touch.h>
#include "../../third_party/vita-port-kit/vita/runtime/touch/vpk_touch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vgl_ui.h"
#include "common.h"
#include "platform/view.h"
#include "platform/movieplay.h"
#include "vita.h"
#include "../../third_party/vita-port-kit/vita/runtime/modmenu/vpk_menu.h"

void kh1_null_hud_wide(s32 margin16); /* host/null/plat_null.c */
void kh1_vita_audio_volume(int percent); /* audio.c */
unsigned long kh1_host_frame(void);     /* main.c */

int kh1_vita_fps_osd;         /* config.txt's fps= */
int kh1_vita_di_start;        /* 0.0.46: config.txt's distart= (main.c di_start) */
static int di_start_at_boot = -1;
/* 0.0.62: the Debug tab's 3D internal resolution, config.txt's rscale= (main.c; pipes.c kh1_render_scale: the 3D, display
 * and Z-as-colour targets' size against the PS2's 448 rows), from the next boot: the targets are made at the boot's.
 * 0 keeps the boot's value; SD the PS2's 448 rows (rscale 1), qHD the Vita screen's 544, HD 720 */
extern f32 kh1_render_scale;
#define RES_N 4
static const char *const res_names[RES_N] = { "Current", "SD 448p (PS2)", "qHD 544p (Vita screen)", "HD 720p" };
static const f32 res_vals[RES_N] = { 0.0f, 1.0f, 544.0f / 448.0f, 720.0f / 448.0f };
static int res_pick;
static f32 res_boot = 1.0f;
static f32 res_scale(void) { return res_pick ? res_vals[res_pick] : res_boot; }
int kh1_vita_swap_ox;         /* config.txt's swapox= (pad.c) */
int kh1_vita_rear_touch = 1;  /* config.txt's reartouch= (pad.c) */
extern int kh1_skip_scenes;   /* config.txt's skipscenes= (host/port/sceneskip.c) */
extern int kh1_skip_guard;    /* config.txt's skipguard= (host/port/sceneskip.c, default 1) */
volatile u32 kh1_vita_pictures; /* whole pictures made (main.c's GPU frame, display.c's software present) */

static int *p_wide, *p_late, *p_native, *p_strip; /* main.c's own (kh1_vita_menu_init) */
static int gpu, native_at_start;
static volatile int open_; /* the menu is up (display.c draws it) */
static int sel, dirty, swallow;
static vita2d_pgf *font;

enum { I_WIDE, I_RCAM, I_RINV, I_FPS, I_SWAP, I_REAR, I_VOL, I_PACE, I_REND, I_STRIP, I_SKIPMOV, I_SKIP, I_DISTART, I_RES,
       I_RESTART, I_QUIT, I_CLOSE, I_N };
static const char *const names[I_N] = { "Widescreen", "Right stick camera", "Camera up / down", "FPS counter", "Swap circle / cross",
                                        "Rear touch as L2 / R2 / L3 / R3", "Volume", "Frame catch-up", "Renderer",
                                        "Status strip", "Skip movies (CGs)", "Skip cutscenes (START)",
                                        "Destiny Islands: debug choice scenario", "3D internal resolution", "Restart game",
                                        "Quit game", "Close" };
/* an item's value changes with left / right (the rest are actions) */
#define I_VALUE(i) ((i) < I_RESTART)

/* 0.0.45: the tabs and their rows, L / R between them */
enum { T_MAIN, T_DEBUG, T_N };
static const char *const tab_names[T_N] = { "Main", "Debug" };
static const signed char tab_rows[T_N][I_N + 1] = {
    { I_WIDE, I_RCAM, I_RINV, I_FPS, I_SWAP, I_REAR, I_VOL, I_PACE, I_REND, I_STRIP, I_RESTART, I_QUIT, I_CLOSE, -1 },
    { I_SKIPMOV, I_SKIP, I_DISTART, I_RES, I_RESTART, I_CLOSE, -1 },
};
static int tab, tab_sel[T_N];
static int rows_of(int t) {
    int n = 0;
    while (tab_rows[t][n] >= 0) n++;
    return n;
}

/* config.txt's keys the menu writes (the menu's own and main.c's it changes); widescreen= is wide='s other name */
static const char *const keys[] = { "wide", "rcam", "rcaminv", "fps", "swapox", "reartouch", "volume", "latewait", "renderer", "strip",
                                    "skipmovies", "distart", "skipscenes", "rscale" };
#define NKEYS (int)(sizeof keys / sizeof keys[0])

void kh1_vita_menu_init(int *wide, int *late_wait, int *native, int *strip, int gpu_on) {
    p_wide = wide;
    p_late = late_wait;
    p_native = native;
    p_strip = strip;
    gpu = gpu_on;
    native_at_start = *native;
    res_boot = kh1_render_scale; /* (0.0.62: main.c read rscale= before this) */
    if (kh1_vita_volume != 100) kh1_vita_audio_volume(kh1_vita_volume);
}

/* main.c's config(): the menu's own keys; 1 when the key was one */
int kh1_vita_menu_config(const char *k, const char *v) {
    if (strcmp(k, "fps") == 0) kh1_vita_fps_osd = atoi(v) != 0;
    else if (strcmp(k, "rcaminv") == 0) kh1_vita_rcam_inv = atoi(v);
    else if (strcmp(k, "swapox") == 0) kh1_vita_swap_ox = atoi(v);
    else if (strcmp(k, "reartouch") == 0) kh1_vita_rear_touch = atoi(v);
    else if (strcmp(k, "skipmovies") == 0) kh1_movie_skipall = atoi(v) != 0;
    else if (strcmp(k, "distart") == 0) kh1_vita_di_start = atoi(v) != 0;
    else if (strcmp(k, "skipscenes") == 0) kh1_skip_scenes = atoi(v) != 0;
    else if (strcmp(k, "skipguard") == 0) kh1_skip_guard = atoi(v) != 0; /* docs/skip-run-stalls.md */
    else if (strcmp(k, "volume") == 0) {
        kh1_vita_volume = atoi(v);
        if (kh1_vita_volume < 0) kh1_vita_volume = 0;
        if (kh1_vita_volume > 100) kh1_vita_volume = 100;
    } else return 0;
    return 1;
}

static void value_of(int k, char *b, int n) {
    switch (k) {
    case 0: snprintf(b, n, "%d", *p_wide); break;
    case 1: snprintf(b, n, "%d", kh1_vita_rcam); break;
    case 2: snprintf(b, n, "%d", kh1_vita_rcam_inv); break;
    case 3: snprintf(b, n, "%d", kh1_vita_fps_osd); break;
    case 4: snprintf(b, n, "%d", kh1_vita_swap_ox); break;
    case 5: snprintf(b, n, "%d", kh1_vita_rear_touch); break;
    case 6: snprintf(b, n, "%d", kh1_vita_volume); break;
    case 7: snprintf(b, n, "%d", *p_late); break;
    case 8: snprintf(b, n, "%s", *p_native ? "native" : "gs"); break;
    case 9: snprintf(b, n, "%d", *p_strip); break;
    case 10: snprintf(b, n, "%d", kh1_movie_skipall); break;
    case 11: snprintf(b, n, "%d", kh1_vita_di_start); break;
    case 12: snprintf(b, n, "%d", kh1_skip_scenes); break;
    default: snprintf(b, n, "%.4f", (double)res_scale()); break;
    }
}

/* config.txt with the menu's keys set: each key's first line rewritten, its later lines dropped, the keys it did
 * not have added at the end; every other line kept as it was (vita-port-kit's vpk_config_rewrite in place,
 * docs/vita-port-kit.md).  Written to a new file, then put in its place */
static void save(void) {
    static const char *const alias[] = { "widescreen", "wide", NULL };
    char path[128], tmp[128], vals[NKEYS][32];
    const char *v[NKEYS];
    static char in[16384], out[16384];
    int len = 0, i;
    FILE *f;
    SceUID fd;
    snprintf(path, sizeof path, "%s/config.txt", kh1_vita_dir);
    snprintf(tmp, sizeof tmp, "%s/config.tmp", kh1_vita_dir);
    for (i = 0; i < NKEYS; i++) {
        value_of(i, vals[i], sizeof vals[i]);
        v[i] = vals[i];
    }
    if ((f = fopen(path, "r"))) {
        len = (int)fread(in, 1, sizeof in - 512, f);
        fclose(f);
    }
    len = (int)vpk_config_rewrite(in, len > 0 ? (size_t)len : 0, keys, v, NKEYS, NULL, NULL, 1, alias, out, sizeof out);
    fd = sceIoOpen(tmp, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0) {
        kh1_vita_log("kh1-vita: menu: %s: cannot write (0x%08x)\n", tmp, fd);
        return;
    }
    i = sceIoWrite(fd, out, len);
    sceIoClose(fd);
    if (i != len) {
        kh1_vita_log("kh1-vita: menu: %s: short write\n", tmp);
        return;
    }
    sceIoRemove(path);
    if (sceIoRename(tmp, path) < 0) kh1_vita_log("kh1-vita: menu: could not put %s in place\n", path);
    else kh1_vita_log("kh1-vita: menu: options saved to %s\n", path);
    dirty = 0;
}

/* wide= live: the hor+ view (or the PS2's), the HUD's anchors, the full-screen stretch, the recorder's targets,
 * the present.  Only from the menu: the game thread waits and the GS side's queues are empty */
static void apply_wide(int w) {
    if (w == 1 && !gpu) w = 2;
    *p_wide = w;
    kh1_view_init(w == 1 ? 960.0f / 544.0f : 4.0f / 3.0f);
    kh1_null_hud_wide(kh1_view_side16);
    kh1_vita_display_mode(w, *p_strip);
    kh1_vita_log("kh1-vita: menu: wide=%d\n", w);
}

static void change(int i, int dir) {
    static const int wides[3] = { 1, 2, 0 }, rcams[3] = { 1, 2, 0 };
    int j;
    switch (i) {
    case I_WIDE:
        for (j = 0; j < 3 && wides[j] != *p_wide; j++) {}
        do j = (j + (dir < 0 ? 2 : 1)) % 3;
        while (wides[j] == 1 && !gpu);
        apply_wide(wides[j]);
        break;
    case I_RCAM:
        for (j = 0; j < 3 && rcams[j] != kh1_vita_rcam; j++) {}
        kh1_vita_rcam = rcams[(j + (dir < 0 ? 2 : 1)) % 3];
        break;
    case I_RINV: kh1_vita_rcam_inv = !kh1_vita_rcam_inv; break;
    case I_FPS: kh1_vita_fps_osd = !kh1_vita_fps_osd; break;
    case I_SWAP: kh1_vita_swap_ox = !kh1_vita_swap_ox; break;
    case I_REAR: kh1_vita_rear_touch = !kh1_vita_rear_touch; break;
    case I_VOL:
        kh1_vita_volume += dir < 0 ? -10 : 10;
        if (kh1_vita_volume > 100) kh1_vita_volume = dir > 1 ? 0 : 100; /* a tap past the top wraps */
        if (kh1_vita_volume < 0) kh1_vita_volume = 0;
        kh1_vita_audio_volume(kh1_vita_volume);
        break;
    case I_PACE: *p_late = !*p_late; break;
    case I_REND: *p_native = !*p_native; break;
    case I_STRIP:
        *p_strip = !*p_strip;
        kh1_vita_display_mode(*p_wide, *p_strip);
        break;
    case I_DISTART:
        kh1_vita_di_start = !kh1_vita_di_start;
        kh1_vita_log("kh1-vita: menu: distart=%d (from the next boot)\n", kh1_vita_di_start);
        break;
    case I_SKIPMOV:
        kh1_movie_skipall = !kh1_movie_skipall;
        kh1_vita_log("kh1-vita: menu: skipmovies=%d\n", kh1_movie_skipall);
        break;
    case I_RES:
        res_pick = (res_pick + (dir < 0 ? RES_N - 1 : 1)) % RES_N;
        kh1_vita_log("kh1-vita: menu: rscale=%.4f (%s, from the next boot)\n", (double)res_scale(), res_names[res_pick]);
        break;
    case I_SKIP:
        kh1_skip_scenes = !kh1_skip_scenes;
        kh1_vita_log("kh1-vita: menu: skipscenes=%d\n", kh1_skip_scenes);
        break;
    case I_RESTART:
        if (dirty) save();
        kh1_vita_log("kh1-vita: menu: restart\n");
        kh1_vita_quit(-1);
        sceAppMgrLoadExec("app0:eboot.bin", NULL, NULL);
        return;
    case I_QUIT:
        if (dirty) save();
        kh1_vita_log("kh1-vita: menu: quit\n");
        kh1_vita_quit(0);
        return;
    case I_CLOSE: open_ = 0; return;
    }
    dirty = 1;
}

static const char *shown_value(int i, char *b, int n) {
    switch (i) {
    case I_WIDE: return *p_wide == 1 ? "16:9 wide view" : *p_wide == 2 ? "4:3 stretched" : "4:3 black bars";
    case I_RCAM:
        return kh1_vita_rcam == 1 ? "Free" : kh1_vita_rcam == -1 ? "Free, left / right flipped"
             : kh1_vita_rcam == 2 ? "Left / right only" : "Off (PS2 layout)";
    case I_RINV: return kh1_vita_rcam_inv ? "Inverted" : "Normal";
    case I_FPS: return kh1_vita_fps_osd ? "On" : "Off";
    case I_SWAP: return kh1_vita_swap_ox ? "Cross confirms" : "Circle confirms";
    case I_REAR: return kh1_vita_rear_touch ? "On" : "Off";
    case I_VOL: snprintf(b, n, "%d%%", kh1_vita_volume); return b;
    case I_PACE: return *p_late ? "Off" : "On";
    case I_REND:
        snprintf(b, n, "%s%s", *p_native ? "Native" : "GS path", *p_native != native_at_start ? " (after restart)" : "");
        return b;
    case I_STRIP: return *p_strip ? "On" : "Off";
    case I_SKIPMOV: return kh1_movie_skipall ? "On" : "Off";
    case I_SKIP: return kh1_skip_scenes ? "START skips" : "Off";
    case I_RES:
        if (!res_pick)
            snprintf(b, n, "Current: %dp (rscale %.2f)", (int)(448.0f * res_boot + 0.5f), (double)res_boot);
        else
            snprintf(b, n, "%s%s", res_names[res_pick], res_scale() != res_boot ? " (after restart)" : "");
        return b;
    case I_DISTART:
        if (di_start_at_boot < 0) di_start_at_boot = kh1_vita_di_start;
        return kh1_vita_di_start ? kh1_vita_di_start != di_start_at_boot ? "On (after restart)" : "On" : "Off";
    case I_RESTART:
        return *p_native != native_at_start ? "Applies the renderer"
               : res_scale() != res_boot ? "Applies the resolution"
               : di_start_at_boot >= 0 && kh1_vita_di_start != di_start_at_boot ? "Applies the start"
                                                                                 : "Unsaved progress is lost";
    case I_QUIT: return "Unsaved progress is lost";
    default: return "Start / Triangle";
    }
}

/* the panel's layout, screen pixels */
#define PX 150
#define PW 660
#define TOP 16
#define ROW 33
#define TABH 34 /* 0.0.45: the tabs' strip under the title */
#define RY(i) (TOP + 54 + TABH + (i) * ROW)
#define TABW 140
#define TABX(t) (PX + 20 + (t) * (TABW + 8))

/* one tap: a touch let go within 0.6 s, moved under 40 px (front touch's 1920 x 1088 halved); vita-port-kit's tap
 * detector (docs/vita-port-kit.md), a second finger allowed, as before.  A poll where the panel cannot be read
 * changes nothing */
static int tap(int *tx, int *ty) {
    static VpkTap t = { 600000, 41.0f, 0 };
    static int ready;
    VpkTouchFinger f[1];
    int n;
    if (!ready) {
        vpk_touch_init();
        ready = 1;
    }
    if ((n = vpk_touch_read(VPK_TOUCH_FRONT, f, 1)) < 0) return 0;
    if (!vpk_tap_poll(&t, n, (float)(f[0].x / 2), (float)(f[0].y / 2), f[0].id, sceKernelGetProcessTimeWide())) return 0;
    *tx = (int)t.x0;
    *ty = (int)t.y0;
    return 1;
}

/* each vblank (main.c, the game thread): 1 when a tap in the middle of the screen asks for the menu */
int kh1_vita_menu_poll(void) {
    int x, y;
    return tap(&x, &y) && x >= 320 && x < 640 && y >= 136 && y < 408;
}

/* pad.c: 1 while the game should see no buttons (the menu's own, until every one is let go) */
int kh1_vita_menu_swallow(unsigned int held) {
    if (swallow && !held) swallow = 0;
    return swallow;
}

/* the menu, paused in the game's vblank (main.c has emptied the GS side's queues); redraw draws the last picture
 * with the menu over it (display.c) */
void kh1_vita_menu_run(void (*redraw)(void)) {
    SceCtrlData c;
    unsigned int old = ~0u, rep = 0;
    int held_for = 0, x, y;
    kh1_vita_log("kh1-vita: menu: open at frame %lu\n", kh1_host_frame());
    open_ = 1;
    while (open_) {
        unsigned int b, press;
        int nr = rows_of(tab), it;
        if (sceCtrlPeekBufferPositive(0, &c, 1) < 0) c.buttons = 0;
        b = c.buttons;
        press = b & ~old;
        /* the d-pad repeats after 0.4 s held, every 0.1 s */
        if ((b & (SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) == rep && rep) {
            if (++held_for > 24 && held_for % 6 == 0) press |= rep;
        } else {
            rep = b & (SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT);
            held_for = 0;
        }
        old = b;
        if (press & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) { /* 0.0.45: the tabs, each keeping its row */
            tab_sel[tab] = sel;
            tab = (tab + (press & SCE_CTRL_LTRIGGER ? T_N - 1 : 1)) % T_N;
            sel = tab_sel[tab];
            nr = rows_of(tab);
        }
        if (press & SCE_CTRL_UP) sel = (sel + nr - 1) % nr;
        if (press & SCE_CTRL_DOWN) sel = (sel + 1) % nr;
        it = tab_rows[tab][sel];
        if (press & SCE_CTRL_LEFT && I_VALUE(it)) change(it, -1);
        if (press & SCE_CTRL_RIGHT && I_VALUE(it)) change(it, 1);
        if (press & (SCE_CTRL_CIRCLE | SCE_CTRL_CROSS)) change(it, 1);
        if (press & (SCE_CTRL_START | SCE_CTRL_TRIANGLE)) open_ = 0;
        if (tap(&x, &y)) {
            int i = (y - RY(0) + 8) / ROW, t;
            if (x < PX || x >= PX + PW || y < TOP || y >= RY(nr) + 8) open_ = 0;
            else if (y >= TOP + 54 && y < TOP + 54 + TABH) { /* a tab's name */
                for (t = 0; t < T_N; t++)
                    if (x >= TABX(t) && x < TABX(t) + TABW && t != tab) {
                        tab_sel[tab] = sel;
                        tab = t;
                        sel = tab_sel[tab];
                    }
            } else if (y >= RY(0) - 8 && i >= 0 && i < nr) {
                sel = i;
                it = tab_rows[tab][i];
                change(it, x < PX + PW / 3 && I_VALUE(it) ? -1 : 2);
            }
        }
        redraw();
        sceDisplayWaitVblankStart();
    }
    if (dirty) save();
    if (kh1_movie_skipall) kh1_movie_skip_now(); /* 0.0.45: a movie playing under the menu ends as it closes */
    swallow = 1;
    kh1_vita_log("kh1-vita: menu: closed\n");
}

/* the FPS counter: whole pictures a second (what the eye sees), measured over each half second */
static void fps_osd(void) {
    static SceUInt64 t0;
    static u32 pics0;
    static float fps;
    char b[32];
    SceUInt64 t = sceKernelGetProcessTimeWide();
    if (!t0 || t - t0 > 2000000) {
        t0 = t;
        pics0 = kh1_vita_pictures;
    } else if (t - t0 >= 500000) {
        fps = (float)(kh1_vita_pictures - pics0) * 1e6f / (float)(t - t0);
        t0 = t;
        pics0 = kh1_vita_pictures;
    }
    snprintf(b, sizeof b, "%.0f fps", fps);
    {
        int w = vita2d_pgf_text_width(font, 0.9f, b);
        vita2d_draw_rectangle((float)(960 - w - 20), 6.0f, (float)(w + 14), 26.0f, RGBA8(0, 0, 0, 160));
        vita2d_pgf_draw_text(font, 960 - w - 13, 25, fps >= 25.0f ? RGBA8(120, 255, 120, 255) : fps >= 15.0f ? RGBA8(255, 230, 90, 255) : RGBA8(255, 110, 90, 255),
                             0.9f, b);
    }
}

/* display.c's draw, inside vita2d's open scene after the picture: the FPS counter, and the menu while it is up */
void kh1_vita_menu_draw(void) {
    char b[64];
    int i, t, nr = rows_of(tab);
    if (!kh1_vita_fps_osd && !open_) return;
    if (!font) { /* the system font (ScePgf) */
        static int tried;
        if (tried) return;
        tried = 1;
        if (sceSysmoduleIsLoaded(SCE_SYSMODULE_PGF) != SCE_SYSMODULE_LOADED) sceSysmoduleLoadModule(SCE_SYSMODULE_PGF);
        if (!(font = vita2d_load_default_pgf())) {
            kh1_vita_log("kh1-vita: menu: no system font\n");
            return;
        }
    }
    if (kh1_vita_fps_osd) fps_osd();
    if (!open_) return;
    vita2d_draw_rectangle(0.0f, 0.0f, 960.0f, 544.0f, RGBA8(0, 0, 0, 110));
    vita2d_draw_rectangle((float)PX, (float)TOP, (float)PW, (float)(RY(nr) - TOP + 8), RGBA8(16, 20, 40, 235));
    vita2d_draw_rectangle((float)PX, (float)TOP, (float)PW, 3.0f, RGBA8(250, 200, 60, 255));
    vita2d_pgf_draw_text(font, PX + 20, TOP + 34, RGBA8(250, 210, 90, 255), 1.1f, "kh1-decomp options");
    vita2d_pgf_draw_text(font, PX + PW - 190, TOP + 32, RGBA8(150, 150, 170, 255), 0.75f, "game paused");
    for (t = 0; t < T_N; t++) { /* 0.0.45: the tabs, L / R */
        int w = vita2d_pgf_text_width(font, 0.95f, tab_names[t]);
        vita2d_draw_rectangle((float)TABX(t), (float)(TOP + 56), (float)TABW, (float)(TABH - 6),
                              t == tab ? RGBA8(250, 200, 60, 255) : RGBA8(40, 48, 80, 255));
        vita2d_pgf_draw_text(font, TABX(t) + (TABW - w) / 2, TOP + 56 + 21, t == tab ? RGBA8(20, 20, 30, 255) : RGBA8(200, 205, 225, 255),
                             0.95f, tab_names[t]);
    }
    vita2d_pgf_draw_text(font, PX + PW - 150, TOP + 56 + 21, RGBA8(150, 150, 170, 255), 0.75f, "L / R: tabs");
    for (i = 0; i < nr; i++) {
        int it = tab_rows[tab][i];
        const char *v = shown_value(it, b, sizeof b);
        unsigned int col = !I_VALUE(it) ? RGBA8(200, 200, 215, 255) : RGBA8(235, 235, 245, 255);
        int w, y = RY(i);
        if (i == sel) vita2d_draw_rectangle((float)PX + 8, (float)(y - 8), (float)PW - 16, (float)ROW - 2, RGBA8(60, 80, 150, 255));
        vita2d_pgf_draw_text(font, PX + 24, y + 18, col, 1.0f, names[it]);
        w = vita2d_pgf_text_width(font, 0.9f, v);
        vita2d_pgf_draw_text(font, PX + PW - 24 - w, y + 18, i == sel ? RGBA8(255, 225, 120, 255) : RGBA8(160, 190, 255, 255), 0.9f, v);
    }
}

/* display.c: the menu is up, so each draw is a whole one even with no new picture (present=1 skips those; the FPS
 * counter alone needs no such draw: it is drawn again with each new picture) */
int kh1_vita_menu_overlay(void) { return open_; }
