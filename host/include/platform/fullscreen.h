#ifndef PLATFORM_FULLSCREEN_H
#define PLATFORM_FULLSCREEN_H

/* The static full-screen packets (docs/renderer-spec.md 5.4 "Session 92" / "Session 93"): port data,
 * not game code, beside the HUD's anchor table (include/platform/hudanchor.h) and keyed the same way,
 * by the send's start (what func_00106b18 is given).  These packets hold the 4:3 canvas's constants as
 * words in the ELF's data, so under a wide view a port stretches what they draw to the whole view:
 * KH1_FS_X maps each XYZ X from canvas 0 .. 512 to the view's x0 .. x1, KH1_FS_U maps each UV u (a
 * texel of a copy of the target or the display) the same way, from the view's left edge
 * (include/platform/canvas.h).  The full-screen passes built in C already use include/platform/view.h
 * and are not listed.  Not part of the PS2 build. */
#ifndef KH1_PS2
#define KH1_FS_X 1  /* XYZ X: canvas 0 .. 512 to the view's x0 .. x1 (a buffer laid out like the target) */
#define KH1_FS_U 2  /* UV u: 0 .. 512 texels to 0 .. the view's width, from its left edge */
#define KH1_FS_XS 4 /* XYZ X scaled from 0x7000 only: a buffer of its own (the capture) starts at 0 */
#define KH1_FS_CLAMP 8 /* CLAMP REGION_CLAMP's MAXU grows by the view's added width (session 94: the lens
                        * grid's copy of the target is the view's width) */
#define KH1_FS_UOWN 16 /* with KH1_FS_U: the u reads a buffer of its own (session 99: the menu and depth
                        * blurs' half-size capture at 0x3600, texel 0 at the view's left edge whatever the
                        * layout); the stretch is the same, only a 512-wide model (the host's) tells the two
                        * apart, reading a copy of a buffer laid out like the target back by the margin */
#define KH1_FS_REF 32 /* #414: no send of its own: `send` is the packet's data (its first GIF tag), which a chain built
                       * at run time queues by reference (dmapool.c func_00106cd0's REF tags: the underwater sway's).
                       * Those qwords alone are stretched, not the chain round them, and only in a send that has no
                       * row itself (the lens grid sends the same data by a tag of its own) */

typedef struct {
    const void *send; /* the packet's DMA tag, the send's start (KH1_FS_REF: the data's start) */
    u32 what;         /* KH1_FS_X or KH1_FS_XS, | KH1_FS_U (| KH1_FS_UOWN) (| KH1_FS_REF); or KH1_FS_CLAMP */
    const char *name;
    s32 off;          /* a copy whose X and u do not start together: what keeps them apart, in canvas sixteenths, kept as
                       * it is and not stretched with the rest (#414, #546), so a copy of one texel a pixel stays one and
                       * reads the same place in its texel as at 4:3.  Below 0 it is X's (KH1_FS_X): the strips lie that
                       * far left of their texels, whose u starts at 0.  Above 0 it is u's (KH1_FS_U): the texels start
                       * that far right of an X that starts at the canvas's edge (or comes from C), which must stay there
                       * or the view's first column would go.  0: nothing apart, or a copy that scales */
} KH1FullScreen;

extern const KH1FullScreen kh1_fullscreen[];
extern const s32 kh1_nfullscreen;
#endif

#endif
