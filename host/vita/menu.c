/* The Vita port's own menu (docs/port-menu.md; before 2026-12-03 "the mod menu", docs/vita-build.md): it pauses the
 * game and lists the port's options, most of them config.txt's keys, changed live where the port can and written back
 * to ux0:data/kh1/config.txt when the menu closes.  It opens with a tap in the middle of the front touch screen (the
 * game never reads it: the PS2 had none) or with L + R + START (menuopen=, the Settings tab).  Three tabs, L / R (or
 * a tap on a tab's name) from one to the next:
 *
 *   Settings
 *     Widescreen          wide=: the 16:9 wide view (1), 4:3 stretched (2), 4:3 in black bars (0); live (the view,
 *                         the HUD's anchors and the present are only parameters: host/port/view.c, plat_null.c)
 *     FPS counter         fps=1: the pictures a second, top right; live
 *     Volume              volume=0..100: the sound's output level (audio.c); live
 *     Frame catch-up      latewait=: on (0, frames after a late one run without waiting) or off (1); live
 *     Status strip        strip=1; live
 *     Open this menu      menuopen=: 3 (the default) the centre tap or L + R + START, 1 the tap only, 2 the
 *                         buttons only; live (pad.c keeps START from the game while L + R are held, when 2 is in)
 *   Gameplay (the controls)
 *     Confirm button      swapox=: circle (0, the Japanese disc's layout) or cross (1, the western one); for the
 *                         whole game, its menus and the field (pad.c swaps the two bits before the game reads them)
 *                         and this menu; live
 *     START in cutscenes  scenepause=: 1 (the default) START in an event scene or a script movie pauses it and
 *                         opens the cutscene pause menu below; 0 START is the game's (its own event pause); live
 *     Right stick camera  rcam=: free (1: left / right and up / down), left / right only (2: as L2 / R2), off (0,
 *                         the PS2's right stick); live (pad.c, fieldcam.c)
 *     Camera left / right rcaminvx=1: the stick's left / right the other way, free or left / right only; live
 *     Camera up / down    rcaminv=1: the free camera's up / down the other way; live
 *     Rear touch          reartouch=0: the rear pad's quarters off (no presses from the hands holding it); live
 *   Debug
 *     Skip movies         skipmovies=1: every movie (the opening, the title's demo, the endings) ends as it opens,
 *                         as movies=0's stub does; live, and turned on while a movie plays it ends that one
 *     Destiny Islands     distart=1 (0.0.46): from the next boot, the game plays itself (main.c di_start) from the
 *       debug start       title through the Dive into the Destiny Islands room, then hands over the controls
 *   every tab, at its end: Restart game / Quit game (each asks for a second press: unsaved progress is lost;
 *     sceAppMgrLoadExec of the app's own eboot / sceKernelExitProcess) and Close.
 *
 * 2026-12-03: the renderer (renderer=) and the 3D internal resolution (rscale=) are no longer the menu's: config.txt
 * still takes both, and the menu leaves their lines alone.
 *
 * The cutscene pause menu (kh1_vita_menu_run's which 2): START in a scene (host/port/sceneskip.c, scenepause=1)
 * asks for it; the game, the movie (host/port/movie.c kh1_movie_hold) and the game's sound (audio.c
 * kh1_vita_snd_hold) are held while two choices stand in the middle of the screen, "skip the scene" (what START's
 * skip did: sceneskip.c runs it at the next pad read) and "continue" (the cursor's start, as are START and the cancel
 * button).  On the PT-BR translation's disc (host/port/lang.c kh1_disc_ui) it says "Pular cena" / "Continuar", on the Spanish one
 * "Saltar escena" / "Continuar".
 *
 * While a menu is open the game thread waits here, inside its vblank (main.c), after the GS worker and the GPU
 * frame's thread have finished their queues, so the options can change the GS side's parameters and the menu
 * draws the last picture itself.  Its buttons are kept from the game until all are released.  The confirm button
 * (circle, or cross with swapox=1) changes a row or does its action, the other one, START and triangle close.
 * Touch: a tap on a row changes it (its left third steps back), a tap outside the panel closes it.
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
#include "platform/discmap.h"
#include "vita.h"
#include "../../third_party/vita-port-kit/vita/runtime/modmenu/vpk_menu.h"

void kh1_null_hud_wide(s32 margin16); /* host/null/plat_null.c */
void kh1_vita_audio_volume(int percent); /* audio.c */
unsigned long kh1_host_frame(void);     /* main.c */

int kh1_vita_fps_osd;         /* config.txt's fps= */
int kh1_vita_di_start;        /* 0.0.46: config.txt's distart= (main.c di_start) */
static int di_start_at_boot = -1;
int kh1_vita_swap_ox;         /* config.txt's swapox= (pad.c) */
extern int kh1_vita_swap_ox_l1; /* config.txt's swapoxl1= (pad.c, default 1): L1's shortcuts keep the circle */
int kh1_vita_rear_touch = 1;  /* config.txt's reartouch= (pad.c) */
int kh1_vita_menu_open = 3;   /* config.txt's menuopen=: 1 the centre tap, 2 L + R + START (pad.c), 3 both */
extern int kh1_skip_scenes;   /* config.txt's skipscenes= (host/port/sceneskip.c): a pad script's START */
extern int kh1_skip_guard;    /* config.txt's skipguard= (host/port/sceneskip.c, default 1) */
extern int kh1_skip_stall;    /* config.txt's skipstall= (host/port/sceneskip.c, default 120 frames) */
extern int kh1_skip_voice;    /* config.txt's skipvoice= (host/port/sceneskip.c, default 1200 frames, issue 457) */
extern int kh1_skip_snd;      /* config.txt's skipsnd= (host/port/sceneskip.c, default 1, issue 521) */
extern int kh1_skip_music;    /* config.txt's skipmusic= (host/port/sceneskip.c, default 1, issue 562) */
extern int kh1_skip_ai;       /* config.txt's skipai= (host/port/sceneskip.c, default 1, issue 565) */
extern int kh1_skip_chain;    /* config.txt's skipchain= (host/port/sceneskip.c, default 1, issue 463) */
extern int kh1_scene_pause;   /* config.txt's scenepause= (host/port/sceneskip.c, default 1) */
extern volatile int kh1_scene_pause_ask;  /* sceneskip.c: START in a scene asks for the pause menu */
void kh1_sceneskip_choose(int skip);       /* sceneskip.c: the pause menu's answer */
volatile u32 kh1_vita_pictures; /* whole pictures made (main.c's GPU frame, display.c's software present) */

static int *p_wide, *p_late, *p_strip; /* main.c's own (kh1_vita_menu_init) */
static int gpu;
static volatile int open_; /* 1 the port menu is up, 2 the cutscene pause menu (display.c draws either) */
static int sel, dirty, swallow;
static int confirm = -1; /* Restart / Quit pressed once: the next press does it */
static vita2d_pgf *font;

enum { I_WIDE, I_FPS, I_VOL, I_PACE, I_STRIP, I_OPEN, I_SWAP, I_SCENE, I_RCAM, I_RINX, I_RINV, I_REAR, I_SKIPMOV,
       I_DISTART, I_RESTART, I_QUIT, I_CLOSE, I_N };
/* the menu's words in the disc's language (host/port/lang.c kh1_disc_ui: the disc's row in tools/vita/discs.tsv):
 * the Spanish translation's disc has them in Spanish, every other disc in English */
extern int kh1_disc_ui;
#define UI_ES (kh1_disc_ui == KH1_UI_ES)
#define TR(en, es) (UI_ES ? (es) : (en))
static const char *const names_en[I_N] = { "Widescreen", "FPS counter", "Volume", "Frame catch-up", "Status strip",
                                           "Open this menu", "Confirm button", "START in cutscenes", "Right stick camera",
                                           "Camera left / right", "Camera up / down",
                                           "Rear touch as L2 / R2 / L3 / R3", "Skip movies (CGs)",
                                           "Destiny Islands: debug choice scenario", "Restart game", "Quit game", "Close" };
static const char *const names_es[I_N] = { "Pantalla panorámica", "Contador de FPS", "Volumen", "Recuperar fotogramas",
                                           "Barra de estado", "Abrir este menú", "Botón de confirmar", "START en escenas",
                                           "Cámara con stick derecho", "Cámara izquierda / derecha", "Cámara arriba / abajo",
                                           "Panel trasero como L2 / R2 / L3 / R3", "Saltar vídeos (CG)",
                                           "Islas del Destino: escenario de depuración", "Reiniciar juego", "Salir del juego",
                                           "Cerrar" };
#define names (UI_ES ? names_es : names_en)
/* an item's value changes with left / right (the rest are actions) */
#define I_VALUE(i) ((i) < I_RESTART)

/* the tabs and their rows, L / R between them */
enum { T_SETTINGS, T_GAMEPLAY, T_DEBUG, T_N };
static const char *const tab_names_en[T_N] = { "Settings", "Gameplay", "Debug" };
static const char *const tab_names_es[T_N] = { "Ajustes", "Juego", "Depuración" };
#define tab_names (UI_ES ? tab_names_es : tab_names_en)
static const signed char tab_rows[T_N][I_N + 1] = {
    { I_WIDE, I_FPS, I_VOL, I_PACE, I_STRIP, I_OPEN, I_RESTART, I_QUIT, I_CLOSE, -1 },
    { I_SWAP, I_SCENE, I_RCAM, I_RINX, I_RINV, I_REAR, I_RESTART, I_QUIT, I_CLOSE, -1 },
    { I_SKIPMOV, I_DISTART, I_RESTART, I_QUIT, I_CLOSE, -1 },
};
static int tab, tab_sel[T_N];
static int rows_of(int t) {
    int n = 0;
    while (tab_rows[t][n] >= 0) n++;
    return n;
}

/* config.txt's keys the menu writes (the menu's own and main.c's it changes); widescreen= is wide='s other name */
static const char *const keys[] = { "wide", "rcam", "rcaminv", "fps", "swapox", "reartouch", "volume", "latewait", "strip",
                                    "skipmovies", "distart", "scenepause", "menuopen", "rcaminvx" };
#define NKEYS (int)(sizeof keys / sizeof keys[0])

void kh1_vita_menu_init(int *wide, int *late_wait, int *strip, int gpu_on) {
    p_wide = wide;
    p_late = late_wait;
    p_strip = strip;
    gpu = gpu_on;
    if (kh1_vita_volume != 100) kh1_vita_audio_volume(kh1_vita_volume);
    if (kh1_vita_rcam == -1) kh1_vita_rcam = kh1_vita_rcam_invx = 1; /* a config.txt from before rcaminvx= (#537) */
    kh1_vita_log("kh1-vita: menu: swapox=%d (%s confirms), scenepause=%d, menuopen=%d\n", kh1_vita_swap_ox,
                 kh1_vita_swap_ox ? "cross" : "circle", kh1_scene_pause, kh1_vita_menu_open);
}

/* main.c's config(): the menu's own keys; 1 when the key was one */
int kh1_vita_menu_config(const char *k, const char *v) {
    if (strcmp(k, "fps") == 0) kh1_vita_fps_osd = atoi(v) != 0;
    else if (strcmp(k, "rcaminv") == 0) kh1_vita_rcam_inv = atoi(v);
    else if (strcmp(k, "rcaminvx") == 0) kh1_vita_rcam_invx = atoi(v) != 0;
    else if (strcmp(k, "swapox") == 0) kh1_vita_swap_ox = atoi(v) != 0;
    else if (strcmp(k, "swapoxl1") == 0) kh1_vita_swap_ox_l1 = atoi(v) != 0;
    else if (strcmp(k, "reartouch") == 0) kh1_vita_rear_touch = atoi(v);
    else if (strcmp(k, "skipmovies") == 0) kh1_movie_skipall = atoi(v) != 0;
    else if (strcmp(k, "distart") == 0) kh1_vita_di_start = atoi(v) != 0;
    else if (strcmp(k, "skipscenes") == 0) kh1_skip_scenes = atoi(v) != 0;
    else if (strcmp(k, "skipguard") == 0) kh1_skip_guard = atoi(v) != 0; /* docs/skip-run-stalls.md */
    else if (strcmp(k, "skipstall") == 0) kh1_skip_stall = atoi(v); /* docs/skip-run-stalls.md */
    else if (strcmp(k, "skipvoice") == 0) kh1_skip_voice = atoi(v); /* docs/skip-run-stalls.md, issue 457 */
    else if (strcmp(k, "skipsnd") == 0) kh1_skip_snd = atoi(v) != 0; /* docs/skip-run-stalls.md, issue 521 */
    else if (strcmp(k, "skipmusic") == 0) kh1_skip_music = atoi(v) != 0; /* docs/skip-run-stalls.md, issue 562 */
    else if (strcmp(k, "skipai") == 0) kh1_skip_ai = atoi(v) != 0; /* docs/skip-run-stalls.md, issue 565 */
    else if (strcmp(k, "skipchain") == 0) kh1_skip_chain = atoi(v) != 0; /* docs/skip-run-windows.md, issue 463 */
    else if (strcmp(k, "scenepause") == 0) kh1_scene_pause = atoi(v) != 0;
    else if (strcmp(k, "menuopen") == 0) {
        kh1_vita_menu_open = atoi(v);
        if (kh1_vita_menu_open < 1 || kh1_vita_menu_open > 3) kh1_vita_menu_open = 3;
    } else if (strcmp(k, "volume") == 0) {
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
    case 8: snprintf(b, n, "%d", *p_strip); break;
    case 9: snprintf(b, n, "%d", kh1_movie_skipall); break;
    case 10: snprintf(b, n, "%d", kh1_vita_di_start); break;
    case 11: snprintf(b, n, "%d", kh1_scene_pause); break;
    case 12: snprintf(b, n, "%d", kh1_vita_menu_open); break;
    default: snprintf(b, n, "%d", kh1_vita_rcam_invx); break;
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
    static const int wides[3] = { 1, 2, 0 }, rcams[3] = { 1, 2, 0 }, opens[3] = { 3, 1, 2 };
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
    case I_RINX: kh1_vita_rcam_invx = !kh1_vita_rcam_invx; break;
    case I_RINV: kh1_vita_rcam_inv = !kh1_vita_rcam_inv; break;
    case I_FPS: kh1_vita_fps_osd = !kh1_vita_fps_osd; break;
    case I_SWAP:
        kh1_vita_swap_ox = !kh1_vita_swap_ox;
        kh1_vita_log("kh1-vita: menu: swapox=%d (%s confirms)\n", kh1_vita_swap_ox, kh1_vita_swap_ox ? "cross" : "circle");
        break;
    case I_SCENE:
        kh1_scene_pause = !kh1_scene_pause;
        kh1_vita_log("kh1-vita: menu: scenepause=%d\n", kh1_scene_pause);
        break;
    case I_OPEN:
        for (j = 0; j < 3 && opens[j] != kh1_vita_menu_open; j++) {}
        kh1_vita_menu_open = opens[(j + (dir < 0 ? 2 : 1)) % 3];
        kh1_vita_log("kh1-vita: menu: menuopen=%d\n", kh1_vita_menu_open);
        break;
    case I_REAR: kh1_vita_rear_touch = !kh1_vita_rear_touch; break;
    case I_VOL:
        kh1_vita_volume += dir < 0 ? -10 : 10;
        if (kh1_vita_volume > 100) kh1_vita_volume = dir > 1 ? 0 : 100; /* a tap past the top wraps */
        if (kh1_vita_volume < 0) kh1_vita_volume = 0;
        kh1_vita_audio_volume(kh1_vita_volume);
        break;
    case I_PACE: *p_late = !*p_late; break;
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
    case I_RESTART:
        if (confirm != I_RESTART) { /* a second press restarts */
            confirm = I_RESTART;
            return;
        }
        if (dirty) save();
        kh1_vita_log("kh1-vita: menu: restart\n");
        kh1_vita_quit(-1);
        sceAppMgrLoadExec("app0:eboot.bin", NULL, NULL);
        return;
    case I_QUIT:
        if (confirm != I_QUIT) {
            confirm = I_QUIT;
            return;
        }
        if (dirty) save();
        kh1_vita_log("kh1-vita: menu: quit\n");
        kh1_vita_quit(0);
        return;
    case I_CLOSE: open_ = 0; return;
    }
    dirty = 1;
}

#define V_ON TR("On", "Sí")
#define V_OFF TR("Off", "No")
static const char *shown_value(int i, char *b, int n) {
    switch (i) {
    case I_WIDE: return *p_wide == 1 ? TR("16:9 wide view", "16:9 panorámica") : *p_wide == 2 ? TR("4:3 stretched", "4:3 estirada")
                                                                       : TR("4:3 black bars", "4:3 con bandas negras");
    case I_RCAM:
        return kh1_vita_rcam == 1 ? TR("Free", "Libre")
             : kh1_vita_rcam == 2 ? TR("Left / right only", "Solo izquierda / derecha") : TR("Off (PS2 layout)", "No (como en PS2)");
    case I_RINX: return kh1_vita_rcam_invx ? TR("Inverted", "Invertida") : "Normal";
    case I_RINV: return kh1_vita_rcam_inv ? TR("Inverted", "Invertida") : "Normal";
    case I_FPS: return kh1_vita_fps_osd ? V_ON : V_OFF;
    case I_SWAP: return kh1_vita_swap_ox ? TR("Cross (western)", "Cruz (occidental)") : TR("Circle (Japanese)", "Círculo (japonés)");
    case I_SCENE: return kh1_scene_pause ? TR("Pause menu (skip / continue)", "Menú de pausa (saltar / continuar)") : TR("The game's own", "El del juego");
    case I_OPEN:
        return kh1_vita_menu_open == 1 ? TR("Centre touch only", "Solo toque central")
             : kh1_vita_menu_open == 2 ? TR("L + R + START only", "Solo L + R + START")
                                       : TR("Centre touch or L + R + START", "Toque central o L + R + START");
    case I_REAR: return kh1_vita_rear_touch ? V_ON : V_OFF;
    case I_VOL: snprintf(b, n, "%d%%", kh1_vita_volume); return b;
    case I_PACE: return *p_late ? V_OFF : V_ON;
    case I_STRIP: return *p_strip ? V_ON : V_OFF;
    case I_SKIPMOV: return kh1_movie_skipall ? V_ON : V_OFF;
    case I_DISTART:
        if (di_start_at_boot < 0) di_start_at_boot = kh1_vita_di_start;
        return kh1_vita_di_start ? kh1_vita_di_start != di_start_at_boot ? TR("On (after restart)", "Sí (al reiniciar)") : V_ON : V_OFF;
    case I_RESTART:
        if (confirm == I_RESTART) return TR("Press again to restart", "Pulsa otra vez para reiniciar");
        return di_start_at_boot >= 0 && kh1_vita_di_start != di_start_at_boot ? TR("Applies the start", "Aplica el inicio")
                                                                              : TR("Unsaved progress is lost", "Se pierde lo no guardado");
    case I_QUIT: return confirm == I_QUIT ? TR("Press again to quit", "Pulsa otra vez para salir") : TR("Unsaved progress is lost", "Se pierde lo no guardado");
    default: return TR("START / Triangle", "START / Triángulo");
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

/* the scene pause menu's two choices: skip, continue; its box in the middle of the screen, screen pixels */
/* in the disc's language (host/port/lang.c kh1_disc_ui: the disc's row in tools/vita/discs.tsv) */
static const char *const scene_names_ui[3][2] = { { "Skip scene", "Continue" }, { "Pular cena", "Continuar" },
                                                  { "Saltar escena", "Continuar" } };
static const char *const scene_title_ui[3] = { "Scene paused", "Cena pausada", "Escena en pausa" };
#define scene_ui ((unsigned)kh1_disc_ui < 3 ? kh1_disc_ui : 0)
#define scene_names (scene_names_ui[scene_ui])
#define scene_title (scene_title_ui[scene_ui])
#define SBW 340
#define SBX ((960 - SBW) / 2)
#define SBY 172
#define SROW 52
#define SRY(i) (SBY + 66 + (i) * SROW)
#define SBH (SRY(2) - SBY + 14)
static int scene_sel;

/* each vblank (main.c, the game thread): 1 when a tap in the middle of the screen or L + R + START (menuopen=) asks
 * for the port menu, 2 when START in a scene asked for the cutscene pause menu (host/port/sceneskip.c) */
int kh1_vita_menu_poll(void) {
    static int combo_was;
    SceCtrlData c;
    int x, y, combo = 0, tapped = tap(&x, &y);
    if ((kh1_vita_menu_open & 2) && sceCtrlPeekBufferPositive(0, &c, 1) >= 0)
        combo = (c.buttons & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_START)) ==
                (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_START);
    if (combo && !combo_was) {
        combo_was = combo;
        return 1;
    }
    combo_was = combo;
    if ((kh1_vita_menu_open & 1) && tapped && x >= 320 && x < 640 && y >= 136 && y < 408) return 1;
    return kh1_scene_pause_ask ? 2 : 0;
}

/* pad.c: 1 while the game should see no buttons (the menu's own, until every one is let go) */
int kh1_vita_menu_swallow(unsigned int held) {
    if (swallow && !held) swallow = 0;
    return swallow;
}

/* the confirm button and the other one: circle and cross, or cross and circle with swapox=1, as the game's */
static unsigned int ok_button(void) { return kh1_vita_swap_ox ? SCE_CTRL_CROSS : SCE_CTRL_CIRCLE; }
static unsigned int back_button(void) { return kh1_vita_swap_ox ? SCE_CTRL_CIRCLE : SCE_CTRL_CROSS; }

/* the cutscene pause menu: the game, the movie and the game's sound held; skip or continue */
static void scene_run(void (*redraw)(void)) {
    SceCtrlData c;
    unsigned int old = ~0u;
    int x, y, skip = -1;
    kh1_vita_log("kh1-vita: scene pause at frame %lu (%s)\n", kh1_host_frame(), kh1_scene_pause_ask == 1 ? "a movie" : "an event");
    kh1_movie_hold(1);
    kh1_vita_snd_hold = 1;
    scene_sel = 1; /* "continue": a second START or a stray press loses nothing */
    open_ = 2;
    while (skip < 0) {
        unsigned int b, press;
        if (sceCtrlPeekBufferPositive(0, &c, 1) < 0) c.buttons = 0;
        b = c.buttons;
        press = b & ~old;
        old = b;
        if (press & (SCE_CTRL_UP | SCE_CTRL_DOWN)) scene_sel ^= 1;
        if (press & ok_button()) skip = scene_sel == 0;
        else if (press & (back_button() | SCE_CTRL_START)) skip = 0;
        if (tap(&x, &y) && x >= SBX && x < SBX + SBW) {
            int i;
            for (i = 0; i < 2; i++)
                if (y >= SRY(i) - 10 && y < SRY(i) + SROW - 14) skip = i == 0;
        }
        redraw();
        sceDisplayWaitVblankStart();
    }
    open_ = 0;
    kh1_sceneskip_choose(skip);
    kh1_vita_snd_hold = 0;
    kh1_movie_hold(0);
    swallow = 1;
    kh1_vita_log("kh1-vita: scene pause closed: %s\n", skip ? "skip" : "continue");
}

/* a menu, paused in the game's vblank (main.c has emptied the GS side's queues): which 1 the port menu, 2 the
 * cutscene pause menu; redraw draws the last picture with the menu over it (display.c) */
void kh1_vita_menu_run(void (*redraw)(void), int which) {
    SceCtrlData c;
    unsigned int old = ~0u, rep = 0;
    int held_for = 0, x, y;
    if (which == 2) {
        scene_run(redraw);
        return;
    }
    kh1_vita_log("kh1-vita: menu: open at frame %lu\n", kh1_host_frame());
    open_ = 1;
    confirm = -1;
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
        if (press & (SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER)) { /* the tabs, each keeping its row */
            tab_sel[tab] = sel;
            tab = (tab + (press & SCE_CTRL_LTRIGGER ? T_N - 1 : 1)) % T_N;
            sel = tab_sel[tab];
            nr = rows_of(tab);
        }
        if (press & SCE_CTRL_UP) sel = (sel + nr - 1) % nr;
        if (press & SCE_CTRL_DOWN) sel = (sel + 1) % nr;
        it = tab_rows[tab][sel];
        if (it != confirm) confirm = -1; /* Restart / Quit's second press must follow the first */
        if (press & SCE_CTRL_LEFT && I_VALUE(it)) change(it, -1);
        if (press & SCE_CTRL_RIGHT && I_VALUE(it)) change(it, 1);
        if (press & ok_button()) change(it, 1);
        else if (press & (back_button() | SCE_CTRL_START | SCE_CTRL_TRIANGLE)) open_ = 0;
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
                if (it != confirm) confirm = -1;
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
    if (open_ == 2) { /* the cutscene pause menu, in the middle of the screen */
        vita2d_draw_rectangle(0.0f, 0.0f, 960.0f, 544.0f, RGBA8(0, 0, 0, 120));
        vita2d_draw_rectangle((float)SBX, (float)SBY, (float)SBW, (float)SBH, RGBA8(16, 20, 40, 235));
        vita2d_draw_rectangle((float)SBX, (float)SBY, (float)SBW, 3.0f, RGBA8(250, 200, 60, 255));
        t = vita2d_pgf_text_width(font, 1.0f, scene_title);
        vita2d_pgf_draw_text(font, SBX + (SBW - t) / 2, SBY + 38, RGBA8(250, 210, 90, 255), 1.0f, scene_title);
        for (i = 0; i < 2; i++) {
            int w = vita2d_pgf_text_width(font, 1.1f, scene_names[i]), y = SRY(i);
            if (i == scene_sel)
                vita2d_draw_rectangle((float)SBX + 16, (float)(y - 10), (float)SBW - 32, (float)SROW - 14, RGBA8(60, 80, 150, 255));
            vita2d_pgf_draw_text(font, SBX + (SBW - w) / 2, y + 20, i == scene_sel ? RGBA8(255, 225, 120, 255) : RGBA8(235, 235, 245, 255),
                                 1.1f, scene_names[i]);
        }
        return;
    }
    vita2d_draw_rectangle(0.0f, 0.0f, 960.0f, 544.0f, RGBA8(0, 0, 0, 110));
    vita2d_draw_rectangle((float)PX, (float)TOP, (float)PW, (float)(RY(nr) - TOP + 8), RGBA8(16, 20, 40, 235));
    vita2d_draw_rectangle((float)PX, (float)TOP, (float)PW, 3.0f, RGBA8(250, 200, 60, 255));
    vita2d_pgf_draw_text(font, PX + 20, TOP + 34, RGBA8(250, 210, 90, 255), 1.1f, TR("kh1-decomp options", "Opciones de kh1-decomp"));
    vita2d_pgf_draw_text(font, PX + PW - 190, TOP + 32, RGBA8(150, 150, 170, 255), 0.75f, TR("game paused", "juego en pausa"));
    for (t = 0; t < T_N; t++) { /* 0.0.45: the tabs, L / R */
        int w = vita2d_pgf_text_width(font, 0.95f, tab_names[t]);
        vita2d_draw_rectangle((float)TABX(t), (float)(TOP + 56), (float)TABW, (float)(TABH - 6),
                              t == tab ? RGBA8(250, 200, 60, 255) : RGBA8(40, 48, 80, 255));
        vita2d_pgf_draw_text(font, TABX(t) + (TABW - w) / 2, TOP + 56 + 21, t == tab ? RGBA8(20, 20, 30, 255) : RGBA8(200, 205, 225, 255),
                             0.95f, tab_names[t]);
    }
    t = vita2d_pgf_text_width(font, 0.75f, TR("L / R: tabs", "L / R: pestañas"));
    vita2d_pgf_draw_text(font, t > 130 ? PX + PW - 20 - t : PX + PW - 150, TOP + 56 + 21, RGBA8(150, 150, 170, 255), 0.75f,
                         TR("L / R: tabs", "L / R: pestañas"));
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
