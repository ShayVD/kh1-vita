/* The script's tint filter on the GPU (#526; config.txt's tintgpu=1, the default; docs/ending-load.md "The filter on the
 * GPU").  An override of screen.c's func_001e15a0 through host/ovr/overrides.tsv.
 *
 * The task runs once a picture while the filter is on (the ending's room 31, ew32.ard; ew33.ard and pc13.ard).  The
 * game stores the whole 512 x 384 picture into D_00F20000, copies green to red and blue on the CPU, loads it back into
 * the Z area and draws it over the picture, times D_003DACC0's colour, blended by its alpha.  On the Vita the store
 * waits for the GPU and reads the target back, ~276 ms a picture (docs/ending-load.md).  Here the alpha steps as the
 * game's and the picture is made by one draw that reads the 3D target's own pixel (cmdbuf.c tint_prim, vitagl.c
 * tint_cg): no store, no loop, no load.
 *
 * What is left out is D_00F20000 holding each tinted picture in grey.  Who reads it (docs/ending-load.md has the
 * list): the fades and frame draws below, run later in the same picture (priority 0x2E630 against 0x280A0), and a fade
 * started after the filter with no capture of its own (ew33's).  So the game's own code runs
 *   - in a picture where one of those tasks is queued (the script queues them before this runs);
 *   - in the filter's last picture, which leaves the grey picture the game leaves;
 *   - where the renderer has no program for the draw (the host builds, tintgpu=0) or drew one elsewhere than on the 3D
 *     target.
 * When the filter ends with no last picture (its step is set to end at once), that store and loop are made then.
 * Not part of the PS2 build. */
#include "common.h"
#include "data/pieces/D_003DACC0.h"

s32 kh1c_func_001e15a0(void);
s32 func_0011ef38(s32 fn);
void func_001e05a8(void *tag);
void func_001e1480(void); /* screen.c: the store of the 3D target into D_00F20000 */
s32 func_00109e20(void);  /* capture.c: the script's fade from the captured frame */
s32 func_001e0ab0(void);  /* screen.c: the cross-fade from it */
s32 func_001e0898(void);  /* frame.c: the frame drawn */
s32 func_001e08d8(void);  /* frame.c: the frame drawn, scaled and moved */
extern u8 D_00F20000[];
extern s32 D_003DACD0;      /* the alpha's step a picture */
extern u64 D_003DB028;      /* the sprite's RGBAQ */
extern u64 D_003DAF70[28];  /* the packet it is in (D_003DB050's data) */

/* host/port/cmdbuf.c */
extern int kh1_cmd_tintgpu;
extern const u32 kh1_cmd_tint_fix;
extern volatile int kh1_cmd_tint_on, kh1_cmd_tint_ready;
extern volatile u32 kh1_cmd_tint_miss;

/* pictures: by the GPU; by the game's code: a reader queued, the last one, no program or a miss; the stores made at an
 * end with no last picture (keys_gpu.c's line) */
u32 kh1_tint_stat[5];
enum { T_GPU, T_READER, T_LAST, T_OFF, T_END };

static int stale; /* D_00F20000 lacks the last tinted picture */

static int reader(void) {
    return func_0011ef38((s32)func_00109e20) || func_0011ef38((s32)func_001e0ab0) || func_0011ef38((s32)func_001e0898) ||
           func_0011ef38((s32)func_001e08d8);
}

/* the game's packet with no texture, the mark in ALPHA_1's FIX (unread by its As blend) and the register put back after
 * the sprite: every other register is left as the game leaves it.  Two, in turn: the one before may still be walked */
static void send(void) {
    static u64 pk[2][32] ALIGNED(16), tag[2][2] ALIGNED(16);
    static u32 turn;
    u64 *p = pk[turn ^= 1], *t = tag[turn];
    u32 i;
    for (i = 0; i < 28; i++) p[i] = D_003DAF70[i];
    p[0x80 / 8] |= (u64)kh1_cmd_tint_fix << 32; /* ALPHA_1 */
    p[0xA0 / 8] &= ~0x8000ULL;                  /* (EOP: a tag follows) */
    p[0xB0 / 8] &= ~0x10ULL;                    /* PRIM: TME off */
    p[28] = 0x1000000000008001ULL;              /* one A+D, EOP */
    p[29] = 0xE;
    p[30] = D_003DAF70[0x80 / 8];
    p[31] = D_003DAF70[0x88 / 8];
    t[0] = (u64)(u32)p << 32 | 16; /* DMA: refe, 16 qwords (D_003DB050's) */
    t[1] = 0;
    kh1_cmd_tint_on = 1;
    func_001e05a8(t);
}

s32 func_001e15a0(void) {
    s32 d = D_003DACC0.d + D_003DACD0;
    if (d > 128) d = 128;
    if (d < 0) {
        if (stale) { /* the filter ends here with its last picture made by the GPU: the grey picture, from this one */
            u8 *p = D_00F20000, *e = p + 512 * 384 * 3;
            func_001e1480();
            for (; p < e; p += 3) p[2] = p[0] = p[1];
            stale = 0;
            kh1_tint_stat[T_END]++;
        }
        return kh1c_func_001e15a0();
    }
    if (!kh1_cmd_tintgpu || !kh1_cmd_tint_ready || kh1_cmd_tint_miss) {
        kh1_tint_stat[T_OFF]++;
    } else if (d + D_003DACD0 < 0) {
        kh1_tint_stat[T_LAST]++;
    } else if (reader()) {
        kh1_tint_stat[T_READER]++;
    } else {
        D_003DACC0.d = d;
        D_003DB028 = (u64)((s64)D_003DACC0.a | (s64)D_003DACC0.b << 8 | (s64)D_003DACC0.c << 16 | (s64)d << 24) |
                     0x100000000ULL;
        send();
        stale = 1;
        kh1_tint_stat[T_GPU]++;
        return 0;
    }
    stale = 0;
    return kh1c_func_001e15a0();
}
