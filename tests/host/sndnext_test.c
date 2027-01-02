/* The music sections a scene's script chains (#562): host/port/snd.c's answer to "does the track play" (RPC 0x30) after
 * "next" (RPC 0x2F) for a section that plays once and is over before the game looks (config sndnext=), and the volume a
 * section asked for is owed (kh1_snd_next_owed, sceneskip.c's skipmusic=).  docs/skip-run-stalls.md "The music of a
 * skipped scene".  The driver is a stand-in with two tracks: "next" starts the section 40 ticks later, for 100 ticks (no
 * disc needed).  Both ways to run it: every call at once with four ticks a frame, and the Vita's two threads' steps, where
 * the queue's commands wait for the next tick.
 *   gcc -std=gnu89 -DKH1_HOST -Iinclude -Ihost/port -o sndnext_test tests/host/sndnext_test.c host/port/snd.c
 * Not part of the PS2 build. */
#include <string.h>
#include "common.h"
#include "iop.h"
int printf(const char *, ...);
void kh1_snd_rpc(unsigned num, void *send, int ssize, void *recv, int rsize);
int kh1_snd_start(void), kh1_snd_tick_step(void), kh1_snd_mix_step(s16 *out);
void kh1_snd_threads_begin(void);
void kh1_snd_set_lock(void (*l)(void), void (*u)(void));
void kh1_snd_frame(void);
s32 kh1_snd_next_owed(s32 t);
extern int kh1_snd_next_seen;

/* the stand-ins snd.c links against */
unsigned long kh1_host_frame(void) { return 0; }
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

static int threaded, fails, checks;
static void want(const char *what, s32 got, s32 exp) {
    checks++;
    if (got == exp) return;
    printf("sndnext_test: %s, %s: %d, not %d\n", threaded ? "threads" : "one thread", what, got, exp);
    fails++;
}

static int start_in[2], left[2]; /* each track's ticks to its start, and to its end */
static int looks, busy, held, unlocked; /* 0x30 calls; the driver takes no call; the lock; calls made without it */
static void lock(void) { held++; }
static void unlock(void) { held--; }
int kh1_iop_rpc(u32 sid, u32 fno, const void *send, int ssize, void *recv, int rsize) {
    s32 t = ((const s32 *)send)[0];
    if (threaded && held != 1) unlocked++; /* (one thread: a frame's ticks take no lock) */
    if (fno == 0x30) looks++;
    if (busy) return -1; /* (iop.c: the answer's buffer is left as it is) */
    if (fno == 0x2F) start_in[t] = 40;
    if (fno == 0x30) *(s32 *)recv = left[t] > 0 ? 9 : 0; /* its channels */
    return 0;
}
void kh1_iop_tick(void) {
    int t;
    for (t = 0; t < 2; t++) {
        if (left[t]) left[t]--;
        if (start_in[t] && !--start_in[t]) left[t] = 100;
    }
}

static void ticks(int n) {
    static s16 pcm[400];
    if (threaded) while (n--) { kh1_snd_tick_step(); kh1_snd_mix_step(pcm); }
    else for (n = (n + 3) / 4; n--;) kh1_snd_frame();
}
static s32 call(u32 fno, s32 t) {
    static s32 b[0x800];
    b[0] = t;
    kh1_snd_rpc(fno, b, sizeof b, b, sizeof b);
    return b[0];
}
static void queue(s32 c, s32 a, s32 b, s32 d) {
    static s32 q[256][8];
    memset(q, 0xFF, sizeof q);
    q[0][0] = c; q[0][1] = a; q[0][2] = b; q[0][3] = d;
    kh1_snd_rpc(30, q, sizeof q, 0, 0);
}
/* nothing asked for, both tracks stopped */
static void idle(void) {
    queue(0xD, 0, 0, 0); queue(0xD, 1, 0, 0); ticks(4);
    memset(start_in, 0, sizeof start_in); memset(left, 0, sizeof left);
}

int main(void) {
    kh1_snd_set_lock(lock, unlock);
    want("sndnext on by default", kh1_snd_next_seen, 1);
    kh1_snd_start();
    for (threaded = 0; threaded < 2; threaded++) {
        if (threaded) kh1_snd_threads_begin();
        kh1_snd_next_seen = 1;
        idle(); call(0x2F, 1);
        want("before the section starts", call(0x30, 1), 0);
        ticks(400); /* the port's menu: the section starts and ends */
        want("a section that has come and gone", call(0x30, 1), 1);
        want("asked again", call(0x30, 1), 0);
        want("the other track", call(0x30, 0), 0);
        idle(); call(0x2F, 0); ticks(60);
        want("while it plays", call(0x30, 0), 9);
        ticks(400);
        want("seen playing, then over", call(0x30, 0), 0);
        idle(); call(0x2F, 1); ticks(400); queue(0xB, 1, 0, 0); ticks(4);
        want("a new sequence loaded on the track since", call(0x30, 1), 0);
        idle(); call(0x2F, 1); ticks(400); queue(0x26, 1, 1, 0); ticks(4);
        want("its sequence freed since", call(0x30, 1), 0);
        idle(); call(0x2F, 1); ticks(400); queue(0xB, 0, 0, 0); ticks(4);
        want("a new sequence loaded on the other track", call(0x30, 1), 1);
        idle(); ticks(400);
        want("a track nobody asked for", call(0x30, 1), 0);
        /* the driver takes no call: the buffer still holds the question */
        idle(); call(0x2F, 1); busy = 1; ticks(20);
        call(0x30, 1);
        busy = 0;
        want("a look and a question the driver did not take", call(0x30, 1), 0);
        ticks(400);
        want("the section still counts after them", call(0x30, 1), 1);
        kh1_snd_next_seen = 0;
        idle(); call(0x2F, 1); looks = 0; ticks(400);
        want("the switch off: looks", looks, 0);
        want("the switch off", call(0x30, 1), 0);
        kh1_snd_next_seen = 1;

        /* what the looks cost: nothing without a question, 15 a second while a section is awaited, none once it has played */
        idle(); looks = 0; ticks(1600);
        want("looks with nothing asked for", looks, 0);
        call(0x2F, 1); start_in[1] = 0; looks = 0; ticks(1600);
        want("looks at a section that never starts", looks, 100);
        idle(); call(0x2F, 1); ticks(80); looks = 0; ticks(1600);
        want("looks once it has played", looks, 0);

        /* the volume a section is owed: the other track's, at the time of the question */
        idle();
        want("owed: nothing asked for", kh1_snd_next_owed(1), -1);
        queue(0xC, 0, 0, 0x3000); call(0x2F, 1);
        want("owed: the playing track's volume", kh1_snd_next_owed(1), 0x3000);
        want("owed: the playing track itself", kh1_snd_next_owed(0), -1);
        queue(0xE, 0, 0x1800, 320); /* (threads: not run by a tick yet) */
        want("owed: after a fade", kh1_snd_next_owed(1), 0x1800);
        ticks(60);
        want("owed: it plays", kh1_snd_next_owed(1), -1);
        call(0x30, 1); call(0x2F, 0);
        want("owed: handed on to the next section", kh1_snd_next_owed(0), 0x1800);
        queue(0xE, 1, 0, 320);
        want("owed: the playing track faded out", kh1_snd_next_owed(0), 0x3FFF);
        idle(); queue(0xC, 0, 0, 0x2000); call(0x2F, 1); queue(0xD, 0, 0, 0);
        want("owed: the playing track stopped", kh1_snd_next_owed(1), 0x3FFF);
        queue(0xC, 1, 0, 0x1000);
        want("owed: started by the game itself", kh1_snd_next_owed(1), -1);
    }
    want("calls to the driver without the lock", unlocked, 0);
    want("the lock is free again", held, 0);
    printf("sndnext_test: %d of %d checks passed\n", checks - fails, checks);
    return fails != 0;
}
