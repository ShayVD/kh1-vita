/* The sound transfer count's hand-over with the driver on its own thread (#514, docs/sound-boot-hang.md): the boot's
 * wait (src/sound/sndctl.c func_0011cd20) against host/port/snd.c, with 0..12 driver ticks forced between the send and
 * the game's first look at the count.  The driver is a stand-in that takes a queue's transfers on the first tick after it
 * and is done on the second, as LIBSSL.IRX is on the port (no disc needed).  Exit 1 on a failure.
 *   gcc -m32 -std=gnu89 -DKH1_HOST -Iinclude -Ihost/port -o sndcount_test tests/host/sndcount_test.c host/port/snd.c
 * Not part of the PS2 build. */
#include <string.h>
#include "common.h"
#include "iop.h"
int printf(const char *, ...);
void kh1_snd_rpc(unsigned num, void *send, int ssize, void *recv, int rsize);
int kh1_snd_start(void), kh1_snd_tick_step(void), kh1_snd_mix_step(s16 *out);
void kh1_snd_threads_begin(void);
extern int kh1_snd_count_hold;
extern void (*kh1_iop_sif_put)(u8 *dst, const u8 *from, u32 size);

/* the stand-ins snd.c links against */
static unsigned long frame;
unsigned long kh1_host_frame(void) { return frame; }
void (*kh1_iop_sif_put)(u8 *, const u8 *, u32);
u32 kh1_iop_insns;
int kh1_cd_image_is_open(void) { return 1; }
int kh1_cd_image_search(const char *n, u32 *lsn, u32 *size) { *lsn = 0; *size = 4; return 1; }
int kh1_cd_image_read(u32 lsn, u32 n, void *buf) { return 1; }
void kh1_spu2_reset(void) {}
void kh1_spu2_mix(s16 *out, int frames) {}
int kh1_spu2_find_presets(const u8 *irx, u32 size) { return 0; }
void kh1_spu2_set_deferred(int on) {}
u32 kh1_spu2_log_room(void) { return 1 << 20; }
void kh1_spu2_tick_mark(void) {}
int kh1_spu2_apply_tick(void) { return 1; }
int kh1_iop_load(const u8 *irx, u32 size) { return 0; }
u32 kh1_iop_timer_hz(void) { return 240; }

static u8 status[0x2100] ALIGNED(64);
#define COUNT (*(volatile s32 *)(status + 0x1F00))
static s32 drv_count, drv_dirty;
static void put(void) {
    s32 w[16];
    memset(w, 0, sizeof w);
    w[0] = drv_count;
    if (kh1_iop_sif_put) kh1_iop_sif_put(status + 0x1F00, (u8 *)w, sizeof w);
    else memcpy(status + 0x1F00, w, sizeof w);
}
int kh1_iop_rpc(u32 sid, u32 fno, const void *send, int ssize, void *recv, int rsize) {
    const s32 *q = send;
    int i;
    if (fno == 30)
        for (i = 0; i < ssize / 32 && q[i * 8] != -1; i++)
            if (q[i * 8] == 3 || q[i * 8] == 4) drv_count++, drv_dirty = 1;
    return 0;
}
void kh1_iop_tick(void) {
    if (!drv_dirty) return;
    put();
    if (!drv_count) drv_dirty = 0;
    drv_count = 0;
}

static s32 queue[256][8];
static void tick(int n) { static s16 pcm[400]; while (n--) { kh1_snd_tick_step(); kh1_snd_mix_step(pcm); } }
/* one load as the boot does it: the vblanks waited, -1 when the loop is not left in 100 */
static int boot(int ticks) {
    int n;
    memset(queue, 0xFF, sizeof queue);
    COUNT += 1; queue[0][0] = 4;
    COUNT += 1; queue[1][0] = 3;
    kh1_snd_rpc(30, queue, sizeof queue, 0, 0);
    tick(ticks);
    for (n = 0; !COUNT; n++) {
        if (n == 100) return -1;
        frame++;
        tick(4);
    }
    return n;
}
int main(void) {
    static u32 bind[2048];
    int t, hold, hung[2] = { 0, 0 }, fails = 0, i;
    kh1_snd_start();
    kh1_snd_threads_begin();
    bind[0] = (u32)(unsigned long)status;
    for (hold = 0; hold < 2; hold++) {
        kh1_snd_count_hold = hold;
        for (t = 0; t <= 12; t++) {
            drv_count = drv_dirty = 0;
            memset(status, 0, sizeof status);
            kh1_snd_rpc(0, bind, sizeof bind, 0, 0);
            if (boot(t) != 0) hung[hold]++;
            for (i = 0; COUNT && i < 10; i++) frame++, tick(4); /* and the waits for 0 must end */
            if (COUNT) printf("sndcount_test: hold %d, %d ticks: the count stays at %d\n", hold, t, COUNT), fails++;
        }
    }
    if (!hung[0]) printf("sndcount_test: the forced order does not lose the count without the fix\n"), fails++;
    if (hung[1]) printf("sndcount_test: %d of 13 orders lose the count\n", hung[1]), fails++;
    /* the next transfers added while a zero is held back: only the first's are taken off */
    boot(4);
    COUNT += 1;
    frame++;
    tick(1);
    if (COUNT != 1) printf("sndcount_test: a transfer added since: count %d, not 1\n", COUNT), fails++;
    printf("sndcount_test: %s (without the fix %d of 13 orders hang)\n", fails ? "FAILED" : "ok", hung[0]);
    return fails != 0;
}
