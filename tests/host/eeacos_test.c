/* #565: the SDK's acosf at 0 and -1 is the EE's, and a mover sent straight up or down keeps its heading.
 *
 * fdlibm answers acosf(+-0) with pio2_hi + pio2_lo.  ee-gcc chopped that constant to 0x3FC90FDA (at 0x0026CD00 of the
 * ELF), just under pi / 2; the ports' libm rounds it to nearest, 0x3FC90FDB, just over it (acosf(-1) likewise, at
 * 0x0026CCB4).  A turn by that angle, from level to straight up, leaves a rest of the old direction on the PS2 and of
 * its opposite in the port, and the mover takes the heading from that rest: the first Darkside, which its event raises
 * 500 units straight up, turned its back to Sora.
 *
 * The turn (src/util/vecutil.c), the unit vector (host/port/asm_c.c) and the mover (src/vm/vm_lib.nofill.c
 * func_001dcb00) are the game's own text, cut out of those files by tests/port_selftest.sh (eeacos_*.h), as vecutil.c
 * itself needs a 32-bit build. */
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "platform/vu.h"
#include "platform/math.h"

extern int kh1_ee_math;
f32 func_0026b978(f32);  /* the game's acosf (host/port/sdk_host.c) */
f32 acosf(f32);          /* the libm's own */
f32 atan2f(f32, f32);
f32 D_002BBDFC = 1.0f;   /* the frame's time in vblanks */
/* the rest of sdk_host.c */
void *PlatDmaGetChan(int i) { (void)i; return 0; }
void PlatDmaSend(void *c, void *t) { (void)c; (void)t; }
int PlatGsSyncPath(int m, unsigned short t) { (void)m; (void)t; return 0; }

typedef f32 Row[4] __attribute__((aligned(16)));
#define V4 Row
#include "eeacos_turn.h"
#undef V4
#undef func_00120bf8
#undef func_00120cf8
#undef func_00121748
#undef func_00121840

typedef struct { f32 x, y, z, w; } Vec __attribute__((aligned(16)));
struct VmObj { f32 pos[4], dir[4], f150; s32 f8, f90; } __attribute__((aligned(16)));
typedef struct { struct VmObj *obj; s32 f60; f32 f64; } VmRec;
static VmRec D_0038D170[1], D_0039A580[1];
static s32 D_0039A570, D_003A7980; /* no script waits for the mover here */
static void func_00137688(struct VmObj *o, f32 a) { o->f150 = a; }
#define V4 Vec
#define func_00121840(a, b) func_00121840((f32 *)(a), (f32 *)(b))
#define func_00121860(a, b, d, r) func_00121860((f32 *)(a), (f32 *)(b), (f32 *)(d), r)
#define func_00121fc4(d, s) func_00121fc4((f32 *)(d), (const f32 *)(s))
#include "eeacos_mover.h"

static int bad, n;
static u32 bits(f32 x) { u32 u; memcpy(&u, &x, 4); return u; }
static void is(const char *what, u32 got, u32 want) {
    n++;
    if (got != want) { printf("eeacos_test: %s: %08x, expected %08x\n", what, got, want); bad++; }
}

/* the event's move (src/obj/objcmd.nostrict_nofill.c func_001342c8, node 2) from heading 0, dy units along y at speed 3,
 * at a frame time of dt: the largest heading on the way, as bits */
static u32 rise(f32 dy, f32 dt) {
    struct VmObj o;
    Vec to;
    f32 most = 0.0f;
    int i, k;
    memset(&o, 0, sizeof o);
    o.pos[0] = to.x = -2200.0f;
    o.pos[1] = -1000.0f;
    to.y = -1000.0f + dy;
    o.pos[2] = to.z = 7900.0f;
    to.w = 1.0f;
    o.dir[2] = 1.0f;
    D_002BBDFC = dt;
    for (i = 0; i < 400; i++) {
        f32 left = func_001dcb00(&o, &to, 3.0f, 179.99998f / 180.0f * 3.1415928f);
        f32 h = o.f150 < 0.0f ? -o.f150 : o.f150;
        if (h > most) most = h;
        if (left < 3.0f * dt) break;
        for (k = 0; k < 3; k++) o.pos[k] += o.dir[k] * o.dir[3] * dt;
    }
    if (i == 400) { printf("eeacos_test: the move of %g at frame time %g did not end\n", (double)dy, (double)dt); bad++; }
    return bits(most);
}

int main(void) {
    static const f32 dt[] = { 1, 2, 3, 4, 5, 128 }; /* 128: a skipped event's step (host/port/sceneskip.c) */
    volatile f32 zero = 0.0f, minus = -1.0f; /* (so that the libm answers, not the compiler) */
    char what[80];
    unsigned i;
    is("acosf(0)", bits(func_0026b978(0.0f)), 0x3FC90FDA);
    is("acosf(-0)", bits(func_0026b978(-0.0f)), 0x3FC90FDA);
    is("acosf(-1)", bits(func_0026b978(-1.0f)), 0x40490FDA);
    is("acosf(1)", bits(func_0026b978(1.0f)), 0);
    is("acosf(2)", bits(func_0026b978(2.0f)), 0x7F7FFFFF);
    for (i = 0; i < sizeof dt / sizeof *dt; i++) {
        sprintf(what, "the largest heading of a rise, frame time %g", (double)dt[i]);
        is(what, rise(-500.0f, dt[i]), 0);
        sprintf(what, "the largest heading of a fall, frame time %g", (double)dt[i]);
        is(what, rise(500.0f, dt[i]), 0);
    }
    kh1_ee_math = 0; /* the off switch: the libm's own answers, and the boss's back where its acosf(0) is past pi / 2 */
    is("eemath=0: acosf(0)", bits(func_0026b978(0.0f)), bits(acosf(zero)));
    is("eemath=0: acosf(-1)", bits(func_0026b978(-1.0f)), bits(acosf(minus)));
    if (bits(acosf(zero)) == 0x3FC90FDB) is("eemath=0: a rise turns by half a turn", rise(-500.0f, 1) > bits(3.14f), 1);
    printf("eeacos_test: %d checks, %d failed\n", n, bad);
    return bad != 0;
}
