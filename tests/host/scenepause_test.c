/* The cutscene pause menu (host/port/sceneskip.c's kh1_sceneskip_pad_live, config.txt scenepause=, 2026-12-03;
 * docs/port-menu.md).  The player's START in a scene START could skip no longer skips at once: it is kept from the
 * game and asks the port for its pause menu (kh1_scene_pause_ask); the menu's choice (kh1_sceneskip_choose) skips at
 * the next pad read or lets the scene go on.  Here, with sceneskip.c alone and stand-ins for the game symbols it
 * names, the pad's read once a "frame":
 *   - a live START in an event: no skip run, START kept from the game, the menu asked for (2, an event);
 *   - while the menu is asked for, START asks nothing more;
 *   - "continue": no skip run, and START, still held, is kept from the game until let go;
 *   - "skip": the next read starts the game's skip run (D_0037A378 bit 0), START kept from the game;
 *   - a live START in a script movie asks for the menu (1, a movie); "skip" ends the movie (kh1_movie_skip);
 *   - a live START outside a scene, or with scenepause=0, is the game's: nothing asked, nothing skipped;
 *   - a pad script's START (kh1_sceneskip_pad) with skipscenes=1 still skips at once, asking nothing;
 *     with skipscenes=0 it is the game's.
 * Built (tests/port_selftest.sh): gcc -std=gnu89 -O1 -w -DKH1_HOST -Iinclude -Ihost/include
 * tests/host/scenepause_test.c host/port/sceneskip.c; then against a copy of sceneskip.c whose live START skips at
 * once (the old way), which must fail it. */
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "data/types/vm_rec.h"

typedef s32 (*VmOpFn)(VmRec *, s32);

s32 func_001dcad0(VmRec *vm, s32 k) { (void)vm; (void)k; return 2; }
s32 func_001dca88(VmRec *vm) { (void)vm; return 2; }
VmOpFn D_0037A198[33] = {[24] = func_001dcad0};

s32 D_0037A378, D_002BBDE0, D_002C130C, D_004D9330, D_004D9340, D_0039A570, D_003A7980, D_003B4D90, D_003C21A0;
volatile s32 D_002C1308;
u8 D_00389C90[0x4000], D_00629E70[0x400];
VmRec D_0038D170[2], D_0039A580[1], D_003A7990[1], D_003B4DA0[1];
void func_001caae0(void) {}
static unsigned long frame;
unsigned long kh1_host_frame(void) { return frame; }
static int movie_on, movie_skips;
int kh1_movie_skippable(void) { return movie_on; }
int kh1_movie_skip(void) {
    if (!movie_on) return 0;
    movie_on = 0;
    movie_skips++;
    return 1;
}
s32 func_0024d490(void) { return 1; }
unsigned int kh1_host_cd_reads;
extern int kh1_skip_scenes, kh1_scene_pause;
extern volatile int kh1_scene_pause_ask;
void kh1_sceneskip_pad(u8 *data);
void kh1_sceneskip_pad_live(u8 *data, int live);
void kh1_sceneskip_choose(int skip);

static int fails, checks;
static void check(int ok, const char *what) {
    checks++;
    if (!ok) {
        fails++;
        fprintf(stderr, "scenepause_test: FAIL %s\n", what);
    }
}

/* a pad read, START held or not, live (the player's) or a script's; 1 when the game sees START */
static int pad(int start, int live) {
    u8 d[8];
    memset(d, 0xff, sizeof d);
    if (start) d[0] &= ~0x08;
    frame++;
    kh1_sceneskip_pad_live(d, live);
    return !(d[0] & 0x08);
}

/* a fresh event in the field, no skip run, nothing asked */
static void event(void) {
    int i;
    D_0037A378 = 2;
    D_002BBDE0 = 3;
    movie_on = 0;
    kh1_scene_pause_ask = 0;
    for (i = 0; i < 3; i++) pad(0, 1);
}

int main(void) {
    int i, seen;
    static s8 code[64 * 4];
    for (i = 0; i < 64; i++) code[i * 4 + 3] = 16;
    D_0039A570 = 1;
    D_0038D170[0].code = code;

    check(kh1_scene_pause == 1, "scenepause on by default");
    check(kh1_skip_scenes == 0, "skipscenes (a pad script's at-once skip) off by default");

    /* a live START in an event: the menu, no skip */
    event();
    seen = pad(1, 1);
    check(kh1_scene_pause_ask == 2, "a live START in an event asks for the pause menu (2)");
    check(!(D_0037A378 & 1), "a live START in an event starts no skip run");
    check(!seen, "a live START in an event is kept from the game");
    pad(0, 1);
    seen = pad(1, 1);
    check(kh1_scene_pause_ask == 2 && !(D_0037A378 & 1) && !seen, "START while the menu is asked for: nothing more");
    pad(0, 1);

    /* continue */
    kh1_sceneskip_choose(0);
    seen = pad(1, 1); /* START still held from the menu */
    check(kh1_scene_pause_ask == 0 && !(D_0037A378 & 1), "continue: no skip run");
    pad(0, 1);
    seen = pad(1, 1);
    check(kh1_scene_pause_ask == 2 && !seen, "after continue, START asks for the menu again");
    pad(0, 1);

    /* skip */
    kh1_sceneskip_choose(1);
    seen = pad(1, 1);
    check((D_0037A378 & 3) == 3, "skip: the next read starts the game's skip run");
    check(!seen, "skip: START, still held, is kept from the game");
    check(kh1_scene_pause_ask == 0, "skip: nothing asked");
    seen = pad(0, 1);
    seen = pad(1, 1);
    check(!kh1_scene_pause_ask, "START in a skip run asks nothing");

    /* a script movie */
    event();
    movie_on = 1;
    D_0037A378 = 0;
    pad(1, 1);
    check(kh1_scene_pause_ask == 1 && movie_skips == 0, "a live START in a movie asks for the menu (1), skips nothing");
    pad(0, 1);
    kh1_sceneskip_choose(1);
    pad(0, 1);
    check(movie_skips == 1 && !movie_on, "skip in a movie ends it");

    /* outside a scene */
    event();
    D_0037A378 = 0;
    seen = pad(1, 1);
    check(seen && !kh1_scene_pause_ask, "a live START outside a scene is the game's");
    pad(0, 1);

    /* scenepause=0 */
    kh1_scene_pause = 0;
    event();
    seen = pad(1, 1);
    check(seen && !kh1_scene_pause_ask && !(D_0037A378 & 1), "scenepause=0: a live START in an event is the game's");
    pad(0, 1);
    kh1_scene_pause = 1;

    /* a pad script: skipscenes=1 skips at once, 0 leaves START to the game */
    event();
    seen = pad(1, 0);
    check(seen && !(D_0037A378 & 1) && !kh1_scene_pause_ask, "a script's START, skipscenes=0: the game's");
    pad(0, 0);
    kh1_skip_scenes = 1;
    event();
    seen = pad(1, 0);
    check((D_0037A378 & 3) == 3 && !seen && !kh1_scene_pause_ask, "a script's START, skipscenes=1: skipped at once");

    printf("scenepause_test: %d of %d checks passed\n", checks - fails, checks);
    return fails != 0;
}
