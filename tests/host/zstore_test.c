/* The depth stores answered without the sync (host/null/gsimage.c zstore_fast, config zstore=; docs/native-plan.md
 * "Traverse Town's waits"), with the GS queue's worker running: the first store of a buffer syncs; a later frame's
 * store is answered with zeros at once when the op of the frame before found every page it touches marked by a draw;
 * two stores in one frame both read the frame before's op; an upload into the depth buffer is found by the op after
 * it (counted) and the next frame's store syncs and reads the uploaded depth; a colour store always syncs; zstore=0
 * syncs every store.  tests/port_selftest.sh links it with gsimage.c, gsqueue.c and gsmem.c under gcc -m32. */
#include "common.h"
#include "platform/gs.h"
#include "../../host/null/gsregs.h"
#include "../../host/null/gsmem.h"
#include "../../host/null/gsqueue.h"

int printf(const char *, ...);
void *memset(void *, int, __SIZE_TYPE__);

int kh1_host_trace = 2;
int kh1_clocksmp, kh1_dma_cur_kind; /* (dmawalk.c's, defined by the runner's vu1.c) */
static unsigned long frame_no = 1;
unsigned long kh1_host_frame(void) { return frame_no; }
extern int kh1_gs_zstore;
extern u32 kh1_gs_zstore_fast, kh1_gs_zstore_sync;
extern volatile u32 kh1_gs_zstore_bad;

static int checks, fails;
#define CHECK(name, cond) do { checks++; if (!(cond)) { printf("zstore_test: %s\n", name); fails++; } } while (0)

static u8 buf[64 * 64 * 4 + 16];
static void store(u32 bp, u32 psm, u32 x, u32 y, u32 w, u32 h) {
    u32 sp[32];
    memset(buf, 0xA5, sizeof buf);
    PlatGsSetDefStoreImage(sp, (short)bp, 8, (short)psm, (short)x, (short)y, (short)w, (short)h);
    PlatGsExecStoreImage(sp, buf);
}
static int all(u32 n, u8 v) {
    u32 i;
    for (i = 0; i < n; i++)
        if (buf[i] != v) return 0;
    return 1;
}
static void w_draw(const u32 *a, const u32 *d, u32 n) {
    (void)a;
    (void)d;
    (void)n; /* the 3D pass: FRAME CT32 at 0, FBW 8, ZBUF 0x70 Z24 */
    kh1_gsmem_draw(0 | 8 << 16 | KH1_PSMCT32 << 24, 0, 0x70 | 1 << 24, 0, 511 << 16, 383 << 16, 0x5000d);
}
static u8 zpix[16 * 16 * 3];
static void upload_z(u32 x, u32 y, u32 z) {
    u32 lp[24], i;
    for (i = 0; i < 16 * 16; i++) {
        zpix[i * 3] = (u8)z;
        zpix[i * 3 + 1] = (u8)(z >> 8);
        zpix[i * 3 + 2] = (u8)(z >> 16);
    }
    PlatGsSetDefLoadImage(lp, 0xE00, 8, KH1_PSMZ24, (short)x, (short)y, 16, 16);
    PlatGsExecLoadImage(lp, zpix);
}

int main(void) {
    kh1_gs_reset();
    if (kh1_gsq_start(1u << 20)) {
        printf("zstore_test: no GS queue\n");
        return 1;
    }
    kh1_gsq_put(w_draw, 0, 0, 0, 0);

    store(0xE00, KH1_PSMZ24, 240, 184, 16, 16); /* frame 1: no op before it */
    CHECK("first store: synced", kh1_gs_zstore_sync == 1 && kh1_gs_zstore_fast == 0);
    CHECK("first store: drawn depth reads 0", all(16 * 16 * 3, 0) && buf[16 * 16 * 3] == 0xA5);

    frame_no = 3;
    kh1_gsq_put(w_draw, 0, 0, 0, 0);
    store(0xE00, KH1_PSMZ24, 244, 180, 16, 16);
    CHECK("next frame: answered with no sync", kh1_gs_zstore_sync == 1 && kh1_gs_zstore_fast == 1);
    CHECK("next frame: zeros, nothing past the box", all(16 * 16 * 3, 0) && buf[16 * 16 * 3] == 0xA5);
    store(0xE00, KH1_PSMZ24, 100, 300, 24, 8);
    CHECK("the same frame's second store: no sync either", kh1_gs_zstore_sync == 1 && kh1_gs_zstore_fast == 2);

    frame_no = 5; /* an upload into the depth buffer: this frame's answer is a frame late, the op finds it */
    upload_z(240, 184, 0x123456);
    store(0xE00, KH1_PSMZ24, 240, 184, 16, 16);
    CHECK("after an upload: still answered from the frame before", kh1_gs_zstore_fast == 3 && all(16 * 16 * 3, 0));
    kh1_gsq_sync();
    CHECK("after an upload: counted", kh1_gs_zstore_bad == 1);
    frame_no = 7;
    store(0xE00, KH1_PSMZ24, 240, 184, 16, 16);
    CHECK("the frame after: synced", kh1_gs_zstore_sync == 2 && kh1_gs_zstore_fast == 3);
    CHECK("the frame after: the uploaded depth", buf[0] == 0x56 && buf[1] == 0x34 && buf[2] == 0x12);
    frame_no = 9;
    store(0xE00, KH1_PSMZ24, 240, 184, 16, 16);
    CHECK("while the pages are unmarked: synced again", kh1_gs_zstore_sync == 3 && buf[0] == 0x56);
    kh1_gsq_put(w_draw, 0, 0, 0, 0); /* (a draw marks pages again only after an upload: this one does) */
    frame_no = 11;
    store(0xE00, KH1_PSMZ24, 240, 184, 16, 16);
    CHECK("drawn again, the op before said no: synced, zeros", kh1_gs_zstore_sync == 4 && all(16 * 16 * 3, 0));
    frame_no = 13;
    store(0xE00, KH1_PSMZ24, 240, 184, 16, 16);
    CHECK("and the frame after: no sync", kh1_gs_zstore_fast == 4 && all(16 * 16 * 3, 0));

    frame_no = 15; /* near the buffer's last drawn line (383): the rows below are not marked */
    store(0xE00, KH1_PSMZ24, 240, 400, 16, 16);
    frame_no = 17;
    store(0xE00, KH1_PSMZ24, 240, 400, 16, 16);
    CHECK("pages no draw marked: synced", kh1_gs_zstore_sync == 6 && kh1_gs_zstore_fast == 4);

    frame_no = 19;
    store(0, KH1_PSMCT32, 0, 0, 16, 16);
    CHECK("a colour store: not counted, the model's bytes", kh1_gs_zstore_sync == 6 && kh1_gs_zstore_fast == 4);

    kh1_gs_zstore = 0;
    frame_no = 21;
    store(0xE00, KH1_PSMZ24, 240, 184, 16, 16);
    CHECK("zstore=0: as before", kh1_gs_zstore_sync == 6 && kh1_gs_zstore_fast == 4 && all(16 * 16 * 3, 0));
    CHECK("no other late answers", kh1_gs_zstore_bad == 1);

    if (fails) { printf("zstore_test: %d of %d checks failed\n", fails, checks); return 1; }
    printf("zstore_test: PASS (%d checks)\n", checks);
    return 0;
}
