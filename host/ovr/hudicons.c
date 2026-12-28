/* The HUD's button icons with swapox=1 (2026-12-13, docs/port-menu.md "The confirm button"; config swapicons=, 1 the
 * default, 0 off; host KH1_HOST_SWAPOX / KH1_HOST_SWAPICONS).  An override of ui.c's func_0024aa48, which builds a HUD
 * sprite's GS packet (its UVs from the sprite's texel rectangle), through host/ovr/overrides.tsv.
 *
 * The disc is the Japanese one: circle confirms, and the HUD draws the circle where it means "confirm" (the L1
 * shortcuts' frame, hud/cmdmenu.nostrict_nofill.c func_0023a490: circle, triangle, square).  swapox=1 (host/vita/pad.c)
 * swaps circle and cross for the whole game, so cross does what circle did, but the icons still said circle.  The HUD's
 * atlas, command2/uitex.bin's image 1 (D_004267F0, 128 x 128, 4 bits), holds all four face buttons on its last row:
 * circle at texels 56-71, cross at 74-89 (triangle 92-107, square 111-125), rows 110-125.  With swapox=1 a sprite of
 * that image whose rectangle is the circle's cell is drawn from the cross's cell, and the other way round: the icon
 * names the button that does it.  Nothing else changes (the sprite's place, size and colours).  Not part of the PS2
 * build. */
#include "common.h"
#include "platform/thread.h"
#include "platform/gs.h"
#include "hud/ui.h"
#include "data/pieces/D_004268B0.h"

int printf(const char *, ...);
void *memcpy(void *, const void *, unsigned long);

extern Tex_4268b0 D_004267F0[1]; /* hudtex.nostrict_nofill.c: uitex.bin's image 1, the HUD's words and icons */
void kh1c_func_0024aa48(UiSpr *a, UiPkt *p, Tex_4268b0 *s);
int kh1_port_swap_ox;     /* the game's circle and cross swapped (the Vita's swapox=, set by pad.c) */
int kh1_hud_swap_icons = 1;
u32 kh1_hud_icons_swapped;
static u32 kh1_hud_icons_logged;

#define ICON_ROW0 106 /* texels: the icons' row */
#define CIRCLE_U 56
#define CROSS_U 74
#define ICON_W 18 /* the cells' stride: cross = circle + 18 */

void func_0024aa48(UiSpr *a, UiPkt *p, Tex_4268b0 *s) {
    s32 u0, u1, v0, v1, uc, d, i;
    kh1c_func_0024aa48(a, p, s);
    if (!kh1_port_swap_ox || !kh1_hud_swap_icons || s != D_004267F0) return;
    u0 = p->uv[0][0] < p->uv[2][0] ? p->uv[0][0] : p->uv[2][0];
    u1 = p->uv[0][0] < p->uv[2][0] ? p->uv[2][0] : p->uv[0][0];
    v0 = p->uv[0][1] < p->uv[1][1] ? p->uv[0][1] : p->uv[1][1];
    v1 = p->uv[0][1] < p->uv[1][1] ? p->uv[1][1] : p->uv[0][1];
    if (v0 < ICON_ROW0 * 16 || v1 > 128 * 16 + 16 || u1 - u0 > (ICON_W + 2) * 16) return; /* not one icon's cell */
    if (kh1_hud_icons_logged < 4 && ++kh1_hud_icons_logged) /* the first few, to check the cells against the atlas
                                                               (2026-12-17: counted apart; another icon of the row kept
                                                               logging, ~30 lines a 2 s window in 0.4.38's log) */
        printf("kh1-hud: swapicons: an icon sprite, texels u %d-%d v %d-%d\n", u0 / 16, u1 / 16, v0 / 16, v1 / 16);
    uc = (u0 + u1) / 32; /* the cell's centre, in texels */
    if (uc >= CIRCLE_U && uc < CIRCLE_U + ICON_W) d = (CROSS_U - CIRCLE_U) * 16;
    else if (uc >= CROSS_U && uc < CROSS_U + ICON_W) d = (CIRCLE_U - CROSS_U) * 16;
    else return;
    for (i = 0; i < 4; i++) p->uv[i][0] += d;
    kh1_hud_icons_swapped++;
}

/* 2026-12-13 (docs/reddit-report-2026-12.md "No EXP counter"; the hudadd diagnostic): hud/counter.nostrict.c's
 * func_00244a10 starts the munny counter or adds to it.  Counted here so the Vita's hudadd log (vitagl.c) logs the
 * additive draws that follow a pickup, not the title screen's.  Nothing else changes. */
void kh1c_func_00244a10(void *a0, s32 a1);
volatile u32 kh1_hud_counter_starts;

void func_00244a10(void *a0, s32 a1) {
    kh1c_func_00244a10(a0, a1);
    kh1_hud_counter_starts++;
}

/* #538 (docs/reddit-report-2026-12.md "No EXP counter"): the HUD's palettes.  On the PS2 they are one 16 x 16 CT32 image
 * of 1,024 bytes: D_00648230 holds its first 0x180 (CSA 0-5) and D_006483B0, right behind it, the rest (CSA 6: uitex
 * image 0, the digits and the lock-on marks' parts; CSA 7: image 4, the action and the party marks).  hudtex's
 * func_00238a70 fills both and hud.c's func_00239368 uploads the 1,024 bytes from D_00648230.  In a port they are two
 * variables of two objects and the linker does not keep them together, so CSA 6 and 7 went up as whatever came after
 * D_00648230: zeros, and all that is drawn with them (the munny and EXP numbers first) added nothing to the picture.
 * This is func_00239368 with the image put together first.  The sheet stays: an upload may be read after the call. */
#define HUD_CLUT_A 0x180
#define HUD_CLUT_B 0x280
typedef struct { u8 b[0x60]; } HudLoadImage; /* sceGsLoadImage, as hud.c has it */
extern u8 D_00648230[], D_006483B0[]; /* Slot32 [0xc] and [0x14]: eight colours a slot */
void func_00238a70(void);
void func_002499f0(void);
u8 kh1_hud_clut_sheet[HUD_CLUT_A + HUD_CLUT_B] __attribute__((aligned(64)));

void func_00239368(void) {
    HudLoadImage li;
    func_00238a70();
    memcpy(kh1_hud_clut_sheet, D_00648230, HUD_CLUT_A);
    memcpy(kh1_hud_clut_sheet + HUD_CLUT_A, D_006483B0, HUD_CLUT_B);
    PlatGsSetDefLoadImage(&li, 0x3FD8, 1, 0, 0, 0, 16, 16);
    PlatFlushCache(0);
    PlatGsSyncPath(0, 0);
    PlatGsExecLoadImage(&li, kh1_hud_clut_sheet);
    func_002499f0();
}
