/* Compile with the actual arc initializer extracted into arc.h.
 * Expected words from EE interpreter calls to 0x14d428 for #587. */
#include <stdio.h>
#include <string.h>
#include "platform/math.h"
#define M2C_FIELD(p,t,k) (*(t)((char *)(p)+(k)))
#define PlatVu0CopyVector(dst,src) memcpy(dst,src,16)
static void func_0014f658(void *actor, int mode) {
    M2C_FIELD(actor, int *, 0x70) = mode;
}
#include "arc.h"

int main(void) {
    static const struct { float y, duration; u32 accel, half, speed; } cases[] = {
        { 0, 0, 0x7f7fffff, 0, 0x80000000 },
        { 1, 0, 0x7f7fffff, 0, 0x80000000 },
        {-1, 0, 0xff7fffff, 0, 0 },
        { 0, 8, 0, 0x40800000, 0x80000000 },
        { 2, 8, 0x3e800000, 0x40800000, 0xbf800000 },
        {-2, 8, 0xbe800000, 0x40800000, 0x3f800000 },
    };
    int failures = 0;
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        _Alignas(16) char actor[0x4b0] = {0};
        float vector[] = {0, cases[i].y, 0, 1};
        func_0014d428(actor, vector, 1, cases[i].duration);
        u32 words[6];
        memcpy(words, actor + 0x3b0, sizeof words);
        if (words[1] != cases[i].accel || words[2] != cases[i].half ||
            words[5] != cases[i].speed || M2C_FIELD(actor, int *, 0x70) != 3) {
            printf("case %u failed: %08x %08x %08x\n", i, words[1], words[2], words[5]);
            ++failures;
        }
    }
    printf("jump_arc_test: %d failures in 6 cases\n", failures);
    return failures;
}
