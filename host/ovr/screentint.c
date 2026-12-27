/* The script's tint filter on the GPU (#526; config.txt's tintgpu=1, the default; docs/ending-load.md "The filter on the
 * GPU").  Overrides of screen.c's func_001e15a0 and capture.c's func_00109cd0 through host/ovr/overrides.tsv.
 *
 * func_001e15a0 runs once a picture while the filter is on (the ending's room 31, ew32.ard; ew33.ard and pc13.ard).  The
 * game stores the whole 512 x 384 picture into D_00F20000, copies green to red and blue on the CPU, loads it back into
 * the Z area and draws it over the picture, times D_003DACC0's colour, blended by its alpha.  On the Vita the store
 * waits for the GPU and reads the target back, ~276 ms a picture (docs/ending-load.md).  Here the alpha steps as the
 * game's and the picture is made by one draw that reads the 3D target's own pixel (cmdbuf.c tint_prim, vitagl.c
 * tint_cg): no store, no loop, no load.
 *
 * What is left out is D_00F20000 holding each tinted picture in grey.  Who reads it (docs/ending-load.md has the
 * list): the tasks below, run later in the same picture (priority 0x2E630 against 0x280A0), and a fade started after the
 * filter with no capture of its own (ew33's).  So
 *   - the script's fade (capture.c func_00109e20, room 31's five) loads that grey picture into the Z area with
 *     func_00109cd0 and blends it: the GPU makes it there, from the 3D target before the filter, and the load is left out
 *     (but for the picture whose capture runs just before the fade: that load takes what the capture stored);
 *   - with one of the other readers queued (the script queues them before this runs), or a task that writes the Z area
 *     between the filter and the fade, the game's own code runs;
 *   - as it does in the filter's last picture, which leaves D_00F20000 as the game leaves it, and
 *   - where the renderer has no programs for the draws (the host builds, tintgpu=0) or had one it could not make.
 * When the filter ends with no last picture (its step is set to end at once), that store and loop are made then, unless
 * a capture has written D_00F20000 since.  Not part of the PS2 build. */
#include "common.h"
#include "data/bss_0049.h"
#include "data/pieces/D_003DACC0.h"

s32 kh1c_func_001e15a0(void);
void kh1c_func_00109cd0(void);
typedef struct Node { u16 type, f2; s32 key; struct Node *next; s32 fn; } Node;
Node *func_0011ef38(s32 fn); /* proc.c: the task's node, or 0 */
void func_001e05a8(void *tag);
void func_001e1480(void); /* screen.c: the store of the 3D target into D_00F20000 */
s32 func_00109e20(void);  /* capture.c: the script's fade from D_00F20000 */
s32 func_00109d98(void);  /* capture.c: the script's capture into it */
s32 func_001e0ab0(void);  /* screen.c: the cross-fade from it */
s32 func_001e0898(void);  /* frame.c: the frame drawn */
s32 func_001e08d8(void);  /* frame.c: the frame drawn, scaled and moved */
s32 func_001032b0(void);  /* sceneeff.c: the sway and the lens grid, the target copied into the Z area */
s32 func_00103c48(void);
s32 func_0010a120(void);  /* capture.c: the menu background's, a picture loaded there */
s32 func_0010a248(void);
s32 func_0010a378(void);
extern u8 D_00F20000[];
extern s32 D_003DACD0;     /* the alpha's step a picture */
extern u64 D_003DB028;     /* the sprite's RGBAQ */
extern u64 D_003DAF70[28]; /* the packet it is in (D_003DB050's data) */

/* host/port/cmdbuf.c */
extern int kh1_cmd_tintgpu;
extern const u32 kh1_cmd_tint_fix;
extern volatile int kh1_cmd_tint_on, kh1_cmd_tint_ready;
extern volatile u32 kh1_cmd_tint_miss;

/* pictures: by the GPU, those of them with the fade's grey picture; by the game's code: a reader queued, the last one, no
 * programs or a miss; the stores made at an end with no last picture (keys_gpu.c's line) */
u32 kh1_tint_stat[6];
enum { T_GPU, T_FADE, T_READER, T_LAST, T_OFF, T_END };

static int stale; /* D_00F20000 lacks the last tinted picture */
static int grey;  /* the Z area holds this picture's, made by the GPU: the fade's load is left out */

static int queued(s32 (*fn)(void)) { return func_0011ef38((s32)fn) != 0; }
/* is a queued to run before b (a list of tasks of one priority runs in the order they were added) */
static int before(s32 (*a)(void), s32 (*b)(void)) {
    const Node *n = func_0011ef38((s32)a);
    while (n && n->fn != (s32)b) n = n->next;
    return n != 0;
}

#define QW 19 /* the longest packet below */
/* a packet of n qwords sent as D_003DB050's (refe), four buffers in turn: those of the picture before may still be walked */
static u64 pk[4][QW * 2] ALIGNED(16), tag[4][2] ALIGNED(16);
static u32 turn;
static u64 *room(void) { return pk[turn = (turn + 1) & 3]; }
static void send(u32 n) {
    tag[turn][0] = (u64)(u32)pk[turn] << 32 | n;
    tag[turn][1] = 0;
    kh1_cmd_tint_on = 1;
    func_001e05a8(tag[turn]);
}

/* the game's packet with no texture, the mark in ALPHA_1's FIX (unread by its As blend) and the register put back after
 * the sprite: every other register is left as the game leaves it.  zarea: the same sprite sent to the Z area (FRAME_1
 * put back too), which the recorder makes the grey picture */
static void sprite(int zarea) {
    u64 *p = room(), *q = p;
    u32 i;
    if (zarea) {
        *q++ = 0x1000000000000001ULL; /* one A+D */
        *q++ = 0xE;
        *q++ = 0x1080070; /* FRAME_1: the Z area, 512 wide, CT24, as sceneeff.c's copy into it (D_002A5FD0) */
        *q++ = 0x4C;
    }
    for (i = 0; i < 28; i++) q[i] = D_003DAF70[i];
    q[0x80 / 8] |= (u64)kh1_cmd_tint_fix << 32; /* ALPHA_1 */
    q[0xA0 / 8] &= ~0x8000ULL;                  /* (EOP: a tag follows) */
    q[0xB0 / 8] &= ~0x10ULL;                    /* PRIM: TME off */
    q[28] = zarea ? 0x2000000000008001ULL : 0x1000000000008001ULL; /* one or two A+D, EOP */
    q[29] = zarea ? 0xEE : 0xE;
    q[30] = D_003DAF70[0x80 / 8];
    q[31] = D_003DAF70[0x88 / 8];
    if (zarea) {
        q[32] = 0x800D0; /* FRAME_1: the 3D target (D_002A5FD0's last) */
        q[33] = 0x4C;
    }
    send((u32)(q - p) / 2 + (zarea ? 17 : 16));
}

s32 func_001e15a0(void) {
    s32 d = D_003DACC0.d + D_003DACD0;
    grey = 0;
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
    } else {
        int fade = queued(func_00109e20) && D_00495184 > 0.0f; /* (else it ends with no load) */
        if (queued(func_001e0ab0) || queued(func_001e0898) || queued(func_001e08d8) ||
            (fade && (queued(func_001032b0) || queued(func_00103c48) || queued(func_0010a120) || queued(func_0010a248) ||
                      queued(func_0010a378)))) {
            kh1_tint_stat[T_READER]++;
        } else {
            D_003DACC0.d = d;
            D_003DB028 = (u64)((s64)D_003DACC0.a | (s64)D_003DACC0.b << 8 | (s64)D_003DACC0.c << 16 | (s64)d << 24) |
                         0x100000000ULL;
            if (fade && !before(func_00109d98, func_00109e20)) { /* (else it loads what that capture stores: its first picture) */
                sprite(1);
                grey = 1;
                kh1_tint_stat[T_FADE]++;
            }
            sprite(0);
            stale = !queued(func_00109d98); /* (a capture later in this picture writes it) */
            kh1_tint_stat[T_GPU]++;
            return 0;
        }
    }
    stale = 0;
    return kh1c_func_001e15a0();
}

/* the load of D_00F20000 into the Z area (func_00109e20's alone) */
void func_00109cd0(void) {
    if (grey) {
        grey = 0;
        return;
    }
    kh1c_func_00109cd0();
}
