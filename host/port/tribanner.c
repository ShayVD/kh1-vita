/* The triangle's context action above the command menu (docs/command-triangle.md; config trictx=, host
 * KH1_HOST_TRICTX; game/cmdmenu.nostrict.c kh1_tri_*).  With trictx the actions the game put in the command menu's 4th
 * entry (open, examine, save, the Trinity marks, the objects' commands) are the triangle's, as in the HD remaster: this
 * draws the action above the menu while one can be taken: the menu's selected entry in green, a triangle mark at its
 * left and the action's name in the menu's glyphs.
 *
 * It uses the menu's own machinery, in the drawing environment and packet buffer the menu's lists use
 * (hud/cmdmenu.nostrict_nofill.c func_0023a318):
 * - the bar: the pieces of the top list's selected entry (D_00650120[0]'s x20[]: 1 the frame, a filled bar with the
 *   rounded right end; 2 and 3 the lower and upper half of the field inside it; 0 is the shadow, not drawn: it would
 *   fall on the COMMAND header) with green vertex colours.  Each is a light texture that takes its colour from them.
 *   Until #539 it was a middle entry (x14[0]), which has no top edge and square right corners: in the menu another
 *   entry always sits on it;
 * - the mark: the game's own triangle glyph, the L1 shortcut frame's part 3 (D_0064FD60 + 576), moved beside the bar;
 * - the name: func_00239558 (text.c's glyphs), as the menu's entries.
 * Called from the menu's draw hook (hud/cmdmenu.c func_0023a968) after its lists, with the menu's fade. */
#include "common.h"
#include "data/pieces/D_002E3170.h"

typedef struct { u8 b[192]; } TriSpr;
typedef struct {
    void *x0; void *x4; u8 pad8[4]; void *xc; void *x10;
    TriSpr *x14; void *x18; void *x1c; TriSpr *x20; TriSpr *x24;
    TriSpr *x28; TriSpr *x2c; void *x30; TriSpr *x34;
} TriOb;

extern int kh1_trictx;
extern s32 kh1_tri_id, kh1_tri_grey;
extern Q8_2e3170 D_002E2FD8[7];
extern u8 D_00650120[];      /* (hud/cmdmenu.c: the lists' sprite sets, [0] the top list's) */
extern u8 D_00648630[];      /* (the lists' drawing environment) */
extern u8 D_00351E10[];      /* (the packet buffer) */
extern u8 *D_006488F4;
extern u8 *D_006488F0;
extern f32 D_00650DD0;
extern f32 D_00650DD4;
void func_002370c8(void *);
void func_00237018(void *, s32, s32);
void func_00239860(void *, void *, s32, s32, f32, s32, s32 *, s32);
void func_00239b90(void *, void *, s32, s32, f32, s32, s32 (*)[4], s32);
void func_00239558(s32, s32, s32, s32);
void func_0024ac08(void *, s32 *);
void func_0024ac68(void *, s32 (*)[4]);

/* (where it sits: the top list is drawn at (16, 260), its header first) */
#define TRI_X 16
#define TRI_Y 236
s32 kh1_tri_force; /* (host KH1_HOST_TRIFORCE=ID: an action shown though none is near, to look at the drawing) */
/* the bar's green (the menu's blue: 0x14 0x38 0x77), and the field's, black running down into a darker green as the
 * selected entry's does into blue (corners: top left, bottom left, top right, bottom right) */
static s32 tri_bar[4] = { 0x18, 0x70, 0x24, 0x80 };
static s32 tri_black[4] = { 0, 0, 0, 0x80 };
static s32 tri_field[4][4] = {
    { 0, 0, 0, 0x80 }, { 0x0c, 0x38, 0x12, 0x80 }, { 0, 0, 0, 0x80 }, { 0x0c, 0x38, 0x12, 0x80 }
};
/* the game's triangle glyph: the L1 shortcut frame's part 3 (D_0064FD60 + 576, texture D_004267F0; part 2 is the circle,
 * 4 the square), 14 x 14 at (91, 45) of the frame, in its own green; full alpha here (the frame dims it to 0x50) */
extern u8 D_0064FD60[], D_004267F0[];
static s32 tri_mark[4] = { 0x5d, 0xb6, 0x81, 0x80 };
#define TRI_MARK_X 91
#define TRI_MARK_Y 45

/* piece i of the selected entry at rest: its own tracks start again each time the cursor moves, and the bar must not
 * move with them (UiSpr's flags at +0x60: 8 the colour's track plays, 0x80 the four colours', 0x10 the rectangle's) */
static void *tri_piece(TriOb *o, s32 i) {
    static TriSpr t ALIGNED(16);
    t = o->x20[i];
    *(u32 *)(t.b + 0x60) &= ~(8 | 0x80 | 0x10);
    return &t;
}

void kh1_tri_banner(f32 fade) {
    TriOb *o = (TriOb *)D_00650120;
    s32 id = kh1_tri_id, pos[4], col[4][4], x, i;
    if (!kh1_trictx || fade <= 0.0f) return;
    if (!id || kh1_tri_grey) id = kh1_tri_force;
    if (!id || D_002E3170[0] != &D_002E2FD8[0] || !o->x14 || !o->x20) return;
    func_002370c8(D_00648630);
    *(u64 *)(D_00648630 + 0xE0) = 5;
    *(u64 *)(D_00648630 + 0x60) = 0x30003;
    func_00237018(D_00648630, 0x16, 1);
    D_006488F4 = D_00351E10;
    D_006488F0 = D_00351E10 + 0x10;
    D_00650DD0 = D_00650DD4 = fade;
    /* the bar (100 x 24): the first entry's place and alpha, so it slides in with the menu's entries.  Its field is the
     * entry's (from TRI_Y, 20 high), the frame's top edge the 2 rows above; 2 rows stay free over the header */
    func_0024ac08(&o->x14[0], pos);
    func_0024ac68(&o->x14[0], col);
    x = TRI_X + pos[0];
    tri_bar[3] = tri_black[3] = col[0][3];
    for (i = 0; i < 4; i++) tri_field[i][3] = col[0][3];
    func_00239860(tri_piece(o, 1), o->x0, x, TRI_Y - 2, 1.0f, 0, tri_bar, 1);
    func_00239b90(tri_piece(o, 2), o->x0, x, TRI_Y - 2, 1.0f, 0, tri_field, 1);
    func_00239860(tri_piece(o, 3), o->x0, x, TRI_Y - 2, 1.0f, 0, tri_black, 1);
    /* the triangle at its left, 4 px in */
    func_00239860(D_0064FD60 + 576, D_004267F0, TRI_X + 4 - TRI_MARK_X, TRI_Y + 4 - TRI_MARK_Y, 1.0f, 0, tri_mark, 1);
    /* the action's name, right of it */
    func_00239558(id, x + 14, TRI_Y + pos[1], 230);
    func_00237018(D_006488F4, (s32)((D_006488F0 - D_006488F4) >> 4), 1);
}
