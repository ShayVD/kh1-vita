/* 2026-11-15 (docs/black-after-scenes.md): platform/math.h's PlatSqrtf is the EE's `sqrt.s` off the PS2 too: the root
 * of a negative number is the root of its magnitude, never a NaN.  The script library's jump (src/vm/vm_lib.c
 * func_001d2c68) takes sqrt((height + drop) x step / 0.48469386) with a negative sum when the landing point lies
 * further below than the jump is high (Destiny Islands' second morning: Sora dropped 100 units by a jump of less),
 * and the IEEE root's NaN became the jump's speed and the player's position. */
#include <stdio.h>
#include "platform/math.h"

static int bad;
static void is(const char *what, f32 got, f32 want) {
    if (!(got == want)) {
        printf("eesqrt_test: %s: %g, expected %g\n", what, (double)got, (double)want);
        bad = 1;
    }
}

int main(void) {
    volatile f32 height = 30.0f, y = -200.0f, land = -100.0f, step = 2.0f, r, s;
    is("sqrt(9)", PlatSqrtf(9.0f), 3.0f);
    is("sqrt(0)", PlatSqrtf(0.0f), 0.0f);
    is("sqrt(-0)", PlatSqrtf(-0.0f), 0.0f);
    is("sqrt(-4)", PlatSqrtf(-4.0f), 2.0f);
    is("sqrt(-2.25)", PlatSqrtf(-2.25f), 1.5f);
    /* the jump's two roots and the speed made of them, as func_001d2c68 computes them */
    r = PlatSqrtf(height * step / 0.48469386f);
    r = (r + PlatSqrtf((height + (y - land)) * step / 0.48469386f)) * 0.5f;
    s = 100.0f / r;
    if (!(r == r) || !(s == s) || !(r > 0.0f)) {
        printf("eesqrt_test: the jump's time %g and speed %g are not numbers\n", (double)r, (double)s);
        bad = 1;
    }
    if (!bad) printf("eesqrt_test: 6 checks, 0 failed\n");
    return bad;
}
