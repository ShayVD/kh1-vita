/* #538: the HUD's palette sheet (host/ovr/hudicons.c, the override of hud.c's func_00239368).  The game keeps one
 * 16 x 16 CT32 image in D_00648230 (0x180 bytes) and D_006483B0 (0x280), neighbours on the PS2 only.  What goes up to
 * 0x3FD8 must be the two in this order, wherever the linker put them, read after the textures' set-up has filled them,
 * and still there after the call (an upload may be read later).  tests/port_selftest.sh also runs it on a copy without
 * the second part, which must fail. */
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "platform/thread.h"
#include "platform/gs.h"
#include "hud/ui.h"
#include "data/pieces/D_004268B0.h"

/* apart, as a port's linker leaves them: each on a page of its own, so other bytes follow the first */
u8 D_00648230[0x180] __attribute__((aligned(4096)));
u8 D_006483B0[0x280] __attribute__((aligned(4096)));

Tex_4268b0 D_004267F0[1];
void func_00239368(void);
void kh1c_func_0024aa48(UiSpr *a, UiPkt *p, Tex_4268b0 *s) { (void)a; (void)p; (void)s; }
void kh1c_func_00244a10(void *a, s32 n) { (void)a; (void)n; }

static int bad, step, set_ok, ups;
static const u8 *sent;
static u8 got[1024];
static void check(int ok, const char *what) { if (!ok) { printf("hudclut_test: FAIL %s\n", what); bad++; } }

/* the textures' set-up (hudtex.nostrict_nofill.c): each image's 16 colours into two slots of 8 */
void func_00238a70(void) {
    int i;
    check(step++ == 0, "the set-up is not the first step");
    for (i = 0; i < 0x180; i++) D_00648230[i] = (u8)(i * 7 + 1);
    for (i = 0; i < 0x80; i++) D_006483B0[i] = (u8)(0x40 + i); /* CSA 6 and 7; the rest of the sheet stays 0 */
}
#undef PlatGsSetDefLoadImage
#undef PlatGsExecLoadImage
#undef PlatGsSyncPath
#undef PlatFlushCache
int PlatGsSetDefLoadImage(void *lp, short dbp, short dbw, short psm, short x, short y, short w, short h) {
    (void)lp;
    set_ok = dbp == 0x3FD8 && dbw == 1 && psm == 0 && x == 0 && y == 0 && w == 16 && h == 16;
    return 0;
}
int PlatGsExecLoadImage(void *lp, void *src) {
    (void)lp;
    check(step++ == 1, "the upload is not after the set-up");
    ups++;
    sent = src;
    memcpy(got, src, sizeof got);
    return 0;
}
int PlatGsSyncPath(int mode, unsigned short timeout) { (void)mode; (void)timeout; return 0; }
void PlatFlushCache(int op) { (void)op; }
void func_002499f0(void) { check(step++ == 2, "the last call is not after the upload"); }

int main(void) {
    func_00239368();
    check(ups == 1 && step == 3, "one upload and three steps");
    check(set_ok, "the image is 16 x 16 CT32 at 0x3FD8");
    check(D_006483B0 != D_00648230 + 0x180, "the test keeps the two apart");
    check(!memcmp(got, D_00648230, 0x180), "the first 0x180 bytes are D_00648230 (CSA 0-5)");
    check(!memcmp(got + 0x180, D_006483B0, 0x280), "the rest is D_006483B0 (CSA 6 and 7: the digits, the marks)");
    check(sent && !memcmp(sent, got, sizeof got), "the sheet is still there after the call");
    printf("hudclut_test: %s: the HUD's palette sheet goes up whole from its two variables\n", bad ? "FAIL" : "PASS");
    return bad != 0;
}
