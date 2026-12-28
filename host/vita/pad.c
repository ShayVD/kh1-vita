/* platform/pad.h on the Vita (docs/vita-port-plan.md section 1): sceCtrl's buttons and sticks
 * written in libpad2's layout, so src/pad/padread*.c decodes them unchanged.  libpad2's digital
 * bits are SceCtrl's (SELECT 0x1 .. SQUARE 0x8000), active low in bytes 0-1; bytes 2-5 the sticks,
 * right x / y then left x / y, 0-255 with 128 the centre.  The Vita has two shoulder buttons: they
 * are L1 / R1 (the game's lock-on and camera); L2 / R2 / L3 / R3 are the rear touch pad's four
 * quarters (upper left L2, upper right R2, lower left L3, lower right R3).  Circle confirms and
 * cross cancels, as on the Japanese PS2.  Vibration is a no-op.  Session 137v: config.txt's pad=FILE plays a
 * host pad script (host/null/pad.c, tests/host/pads/) instead, so a run reaches a place unattended.  The right
 * stick turns the camera: the game (Final Mix included) turns it with L2 / R2 only (fieldcam.c func_00178e10, 2
 * degrees a step while held) and gives the right stick the d-pad's actions (the command menu's cursor;
 * docs/vita-port-plan.md 5.1ab).  config.txt's rcam=1 (the default, 2026-10-31): a free camera, the stick's
 * both axes handed to func_00178e10 through PlatCamStick (left / right turns, up / down pitches; rcaminv=1 flips
 * up / down) and kept from the game; rcam=-1 the same with left / right the other way.  rcam=2, the older way:
 * the x past half way sent as R2 (right) or L2 (left), held, never pulsed (each press also steps the lock-on
 * target), the y left as it was.  rcam=0 sends the stick as it is.  The port menu (menu.c, docs/port-menu.md)
 * adds swapox=1 (circle and cross swapped for the whole game: its menus and the field read these bits, through
 * padread's table D_002C5990, so cross does what circle did and the other way round: cross confirms, the western
 * layout; the HUD's circle / cross icons follow it, host/ovr/hudicons.c's swapicons=1; swapoxl1=1, 0 the default since
 * 2026-12-13, leaves a press made with L1 held in the field unswapped; swap_ox below),
 * reartouch=0 (the rear pad's quarters off), menuopen='s L + R + START (START then kept from the game) and
 * scenepause=1 (START in a cutscene opens the port's pause menu: host/port/sceneskip.c), and keeps its own presses
 * from the game.  Not part of the PS2 build. */
#include <psp2/ctrl.h>
#include <psp2/touch.h>
#include "common.h"
#include "platform/pad.h"
#include "platform/room.h"
#include "../../third_party/vita-port-kit/vita/runtime/touch/vpk_touch.h"
#include "vita.h"

static unsigned int cur;
int kh1_vita_rcam = 1; /* config.txt's rcam= (main.c): 1 free, 2 left / right only, 0 off (-1: 1 with rcaminvx=1, menu.c) */
int kh1_vita_rcam_inv; /* config.txt's rcaminv=1: the free camera's up / down the other way (menu.c) */
int kh1_vita_rcam_invx; /* config.txt's rcaminvx=1 (#537): the stick's left / right the other way, rcam=1 and 2 (menu.c) */
static int free_x, free_y; /* the right stick past its dead zone this frame, -107 .. 107 (PlatCamStick) */

/* rcam=2: the right stick's x as L2 / R2: on past 64 from the centre, off again inside 48 */
static unsigned int rcam(u8 *stick) {
    static int held; /* -1 left, 1 right */
    int dx = ((int)stick[0] - 128) * (kh1_vita_rcam_invx ? -1 : 1);
    if (kh1_vita_rcam != 2) return 0;
    if (dx > 64) held = 1;
    else if (dx < -64) held = -1;
    else if (dx > -48 && dx < 48) held = 0;
    stick[0] = 128;
    return held > 0 ? PAD_R2 : held < 0 ? PAD_L2 : 0;
}

/* rcam=1: the free camera.  The stick is kept from the game (so it no longer moves the command menu's
 * cursor) and handed to fieldcam.c through PlatCamStick, both axes, past a dead zone of 20 */
static int dead(int v) {
    v -= 128;
    return v > 20 ? v - 20 : v < -20 ? v + 20 : 0;
}
static void free_cam(u8 *stick) {
    free_x = free_y = 0;
    if (kh1_vita_rcam != 1) return;
    free_x = dead(stick[0]) * (kh1_vita_rcam_invx ? -1 : 1);
    free_y = dead(stick[1]) * (kh1_vita_rcam_inv ? -1 : 1);
    stick[0] = stick[1] = 128;
}

/* full tilt: 2 degrees a time step across (the game's own L2 / R2 speed), 1.5 up and down */
int PlatCamStick(f32 *yaw, f32 *pitch) {
    *yaw = (f32)free_x / 107.0f * 0.034906585f;
    *pitch = (f32)free_y / 107.0f * 0.026179939f;
    return free_x || free_y;
}

static void sample(u8 *stick) {
    SceCtrlData c;
    VpkTouchFinger t[SCE_TOUCH_MAX_REPORT];
    unsigned int b;
    int n;
    static int ready;
    if (!ready) {
        sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
        vpk_touch_init(); /* vita-port-kit's touch (docs/vita-port-kit.md): both panels sampled */
        ready = 1;
    }
    if (sceCtrlPeekBufferPositive(0, &c, 1) < 0) {
        c.buttons = 0;
        c.lx = c.ly = c.rx = c.ry = 128;
    }
    b = c.buttons & (PAD_SELECT | PAD_START | PAD_UP | PAD_RIGHT | PAD_DOWN | PAD_LEFT | PAD_TRIANGLE | PAD_CIRCLE |
                     PAD_CROSS | PAD_SQUARE);
    if (c.buttons & SCE_CTRL_LTRIGGER) b |= PAD_L1;
    if (c.buttons & SCE_CTRL_RTRIGGER) b |= PAD_R1;
    /* the rear pad: 1920 x 890 or so, its middle at (960, 500) */
    if (kh1_vita_rear_touch && (n = vpk_touch_read(VPK_TOUCH_BACK, t, SCE_TOUCH_MAX_REPORT)) > 0) { /* reartouch=0: off (menu.c) */
        unsigned int q = vpk_touch_quarters(t, n, 960, 500);
        if (q & VPK_TOUCH_UL) b |= PAD_L2;
        if (q & VPK_TOUCH_UR) b |= PAD_R2;
        if (q & VPK_TOUCH_LL) b |= PAD_L3;
        if (q & VPK_TOUCH_LR) b |= PAD_R3;
    }
    cur = b;
    if (stick) {
        stick[0] = c.rx;
        stick[1] = c.ry;
        stick[2] = c.lx;
        stick[3] = c.ly;
    }
}

unsigned int kh1_vita_buttons(void) {
    sample(0);
    return cur;
}

extern const char *kh1_vita_pad_script; /* host/null/pad.c */
int kh1_null_pad_ended(void);           /* host/null/pad.c: the script reached its end line */
void kh1_vita_log(const char *fmt, ...);
unsigned long kh1_host_frame(void);
/* 0.0.46: a script that reached its end line hands the controls to the Vita's own */
static int script_on(void) {
    if (kh1_vita_pad_script && (kh1_null_pad_ended() || kh1_room_warp_done)) { /* (0.0.49: or the jump made) */
        kh1_vita_log("kh1-vita: pad script %s ended at frame %lu: the Vita's controls from here\n", kh1_vita_pad_script,
                     kh1_host_frame());
        kh1_vita_pad_script = 0;
    }
    return kh1_vita_pad_script != 0;
}
int kh1_script_PadGetState(int socket);
int kh1_script_PadGetButtonProfile(int socket, void *profile);
int kh1_script_PadRead(int socket, u8 *data);

int PlatDbcInit(void) { return 0; }
int PlatPadInit(int mode) { return 0; }
int PlatPadCreateSocket(void *param, void *addr) { return 0; }
/* the Vita's own controls are always in: stable */
int PlatPadGetState(int socket) { return script_on() ? kh1_script_PadGetState(socket) : 1; }
/* a DualShock 2's: every digital button and both sticks */
int PlatPadGetButtonProfile(int socket, void *profile) {
    u8 *p = profile;
    if (script_on()) return kh1_script_PadGetButtonProfile(socket, profile);
    p[0] = p[1] = p[2] = p[3] = 0xFF;
    return 4;
}
/* swapox=1: circle and cross swapped for the game.  swapoxl1=1 (the default 2026-12-12, 0 since 2026-12-13: the owner
 * wants cross to cast, the frame's icon changed instead, host/ovr/hudicons.c): not for a press made while L1
 * is held in the field.  There L1 opens the shortcuts, whose frame (hud/cmdmenu.nostrict_nofill.c func_0023a490) draws
 * the Japanese disc's glyphs: circle, triangle, square (padread's D_002C5990: circle 0x80000, triangle 0x100000, square
 * 0x200000), and it has no cross glyph to draw instead.  A player's report (v0.3): with the western layout the frame
 * still said circle while cross cast it.  Left unswapped, the circle the frame shows is the circle that casts, and
 * cross stays the jump it is in the Japanese layout.  Each button keeps the mapping it was pressed with until it is let
 * go, so a cross held before L1 (an attack) is not turned into a jump.  The field menu and other modes swap as before. */
int kh1_vita_swap_ox_l1 = 0; /* 2026-12-13: 0 the default (the shortcuts' frame now shows the cross: swapicons=) */
extern s32 D_002BBDE0; /* the game state: 3 the field */
extern s32 D_004D9330; /* pause.c: the field menu opening / open */
static unsigned int swap_ox(unsigned int b) {
    static unsigned int held, plain; /* circle / cross down last read; of them, those pressed with L1 (not swapped) */
    unsigned int ox = b & (PAD_CIRCLE | PAD_CROSS), down = ox & ~held, out;
    if (down && kh1_vita_swap_ox_l1 && (b & PAD_L1) && D_002BBDE0 == 3 && !D_004D9330) plain |= down;
    else plain &= ~down;
    held = ox;
    plain &= ox;
    out = ox & plain; /* as pressed */
    if (ox & ~plain & PAD_CIRCLE) out |= PAD_CROSS;
    if (ox & ~plain & PAD_CROSS) out |= PAD_CIRCLE;
    if ((ox & ~plain) == (PAD_CIRCLE | PAD_CROSS)) out |= PAD_CIRCLE | PAD_CROSS;
    return (b & ~(PAD_CIRCLE | PAD_CROSS)) | out;
}

volatile u32 kh1_vita_pad_reads; /* main.c's padlog= */
void kh1_sceneskip_pad(u8 *data); /* host/port/sceneskip.c: skipscenes=1's START (a pad script's) */
void kh1_sceneskip_pad_live(u8 *data, int live); /* the player's START: the cutscene pause menu (scenepause=) */
int PlatPadRead(int socket, u8 *data) {
    u8 stick[4];
    unsigned int b;
    kh1_vita_pad_reads++;
    if (script_on()) {
        int r;
        free_x = free_y = 0;
        r = kh1_script_PadRead(socket, data);
        if (r == 6) kh1_sceneskip_pad(data);
        return r;
    }
    kh1_room_warp_poll(); /* 0.0.47: the Destiny Islands start (host/null/room.c; a script's read polls it itself) */
    sample(stick);
    b = cur | rcam(stick);
    free_cam(stick);
    {
        extern int kh1_port_swap_ox; /* host/ovr/hudicons.c: the HUD's circle / cross icons follow (swapicons=) */
        kh1_port_swap_ox = kh1_vita_swap_ox;
    }
    if (kh1_vita_swap_ox) b = swap_ox(b); /* swapox=1 (menu.c): cross confirms */
    if ((kh1_vita_menu_open & 2) && (b & (PAD_L1 | PAD_R1)) == (PAD_L1 | PAD_R1))
        b &= ~PAD_START; /* menuopen=: L + R + START opens the port menu (menu.c's poll), START is not the game's */
    if (kh1_vita_menu_swallow(b)) { /* the mod menu's own presses, until let go */
        b = 0;
        stick[0] = stick[1] = stick[2] = stick[3] = 128;
        free_x = free_y = 0;
    }
    data[0] = ~b & 0xFF;
    data[1] = (~b >> 8) & 0xFF;
    data[2] = stick[0];
    data[3] = stick[1];
    data[4] = stick[2];
    data[5] = stick[3];
    kh1_sceneskip_pad_live(data, 1);
    return 6;
}
int PlatVibSetActParam(int socket, int psize, u8 *profile, int dsize, void *data) { return 0; }
