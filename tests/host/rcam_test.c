/* #537: the right stick's camera (host/vita/pad.c; config rcam=, rcaminv=, rcaminvx=).  pad.c itself, with a made-up
 * sceCtrl: which way the free camera turns, which of L2 / R2 the left / right only one presses, and what the game still
 * sees of the stick, with each inversion on and off.  tests/port_selftest.sh gives the two psp2 headers as empty files
 * and also runs it on two copies that ignore rcaminvx= in one of the modes, which must fail. */
#include <stdio.h>
#include <string.h>
typedef struct { unsigned int buttons; unsigned char lx, ly, rx, ry; } SceCtrlData;
enum { SCE_CTRL_MODE_ANALOG = 1, SCE_CTRL_LTRIGGER = 0x100, SCE_CTRL_RTRIGGER = 0x200, SCE_TOUCH_MAX_REPORT = 8 };
static SceCtrlData now;
static int sceCtrlSetSamplingMode(int m) { return m; }
static int sceCtrlPeekBufferPositive(int port, SceCtrlData *c, int n) { (void)port; (void)n; *c = now; return 1; }
#include "../../host/vita/pad.c"

const char *kh1_vita_pad_script;
int kh1_vita_menu_open = 3, kh1_vita_swap_ox, kh1_vita_rear_touch, kh1_port_swap_ox, kh1_room_warp_done;
s32 D_002BBDE0, D_004D9330;
int kh1_null_pad_ended(void) { return 0; }
void kh1_vita_log(const char *f, ...) { (void)f; }
unsigned long kh1_host_frame(void) { return 0; }
int kh1_script_PadGetState(int s) { return s; }
int kh1_script_PadGetButtonProfile(int s, void *p) { (void)p; return s; }
int kh1_script_PadRead(int s, u8 *d) { (void)d; return s; }
void kh1_sceneskip_pad(u8 *d) { (void)d; }
void kh1_sceneskip_pad_live(u8 *d, int live) { (void)d; (void)live; }
void kh1_room_warp_poll(void) {}
int kh1_vita_menu_swallow(unsigned int held) { (void)held; return 0; }
void vpk_touch_init(void) {}
int vpk_touch_read(int port, VpkTouchFinger *f, int max) { (void)port; (void)f; (void)max; return 0; }
unsigned int vpk_touch_quarters(const VpkTouchFinger *f, int n, int x, int y) { (void)f; (void)n; (void)x; (void)y; return 0; }

static int bad, n;
static void check(int ok, const char *what) { n++; if (!ok) { printf("rcam_test: FAIL %s\n", what); bad++; } }
static u8 d[8];
static f32 yaw, pitch;
static unsigned int read_at(int rx, int ry) { /* the buttons the game sees */
    now.buttons = 0; now.lx = now.ly = 128; now.rx = (unsigned char)rx; now.ry = (unsigned char)ry;
    PlatPadRead(0, d);
    PlatCamStick(&yaw, &pitch);
    return ~(d[0] | d[1] << 8) & 0xFFFF;
}
static void mode(int rcam_, int inv, int invx) { kh1_vita_rcam = rcam_; kh1_vita_rcam_inv = inv; kh1_vita_rcam_invx = invx; read_at(128, 128); }

int main(void) {
    f32 y0, p0;
    mode(1, 0, 0);
    check(read_at(255, 128) == 0 && yaw > 0 && pitch == 0 && d[2] == 128, "free: right turns right, kept from the game");
    y0 = yaw;
    check(read_at(128, 255) == 0 && pitch > 0 && yaw == 0 && d[3] == 128, "free: down pitches, kept from the game");
    p0 = pitch;
    mode(1, 0, 1);
    read_at(255, 128); check(yaw == -y0 && pitch == 0, "rcaminvx=1: right turns left, as fast");
    read_at(1, 128); check(yaw == y0, "rcaminvx=1: left turns right, as fast");
    read_at(128, 255); check(pitch == p0 && yaw == 0, "rcaminvx=1 leaves up / down alone");
    read_at(140, 128); check(yaw == 0, "rcaminvx=1: the dead zone as before");
    mode(1, 1, 0);
    read_at(255, 255); check(yaw == y0 && pitch == -p0, "rcaminv=1 flips up / down only");
    mode(1, 1, 1);
    read_at(255, 255); check(yaw == -y0 && pitch == -p0, "both flip both");
    mode(2, 0, 0);
    check(read_at(255, 128) == PAD_R2 && read_at(180, 128) == PAD_R2 && read_at(170, 128) == 0 && yaw == 0,
          "left / right only: right is R2 past 64, held to 48");
    check(read_at(0, 128) == PAD_L2, "left / right only: left is L2");
    mode(2, 0, 1);
    check(read_at(255, 128) == PAD_L2 && read_at(180, 128) == PAD_L2 && read_at(170, 128) == 0 && read_at(0, 128) == PAD_R2,
          "left / right only with rcaminvx=1: the two change places");
    mode(0, 1, 1);
    check(read_at(255, 0) == 0 && d[2] == 255 && d[3] == 0 && yaw == 0 && pitch == 0, "off: the stick is the game's, as it is");
    printf("rcam_test: %d of %d checks: %s\n", n - bad, n, bad ? "FAIL" : "PASS");
    return bad != 0;
}
