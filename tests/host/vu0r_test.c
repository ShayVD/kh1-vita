/* tools/host/vu0r_translate.py (the VU0 packet builders as C, host/port/vu0r.c) on a fixture written by hand in the
 * builders' form, tests/host/vu0r/fixture.s: a branch's delay slot, a likely branch's slot run only when taken, a
 * jump table, the divider's latency (Q read one instruction after a vdiv is the old Q), the MMI word shuffles
 * (pextlb, pextlh, prot3w, pexew, ppacw: the EE manual's definitions), the MAC flags a cfc2 reads, a vclipw given
 * only as its word.  tests/port_selftest.sh translates the fixture into the work directory and builds this with
 * gcc -m32 (the translation's addresses are 32 bits). */
#include "common.h"
#include "platform/vu.h"

int printf(const char *, ...);
u8 *D_00616224;
u32 kh1_vu0r_hw_rd(u32 a) { return 0; }
void kh1_vu0r_hw_wr(u32 a, u32 v) {}
static int fails, checks;
void kh1_vu0r_fail(const char *fn, u32 pc) { printf("vu0r_test: %s failed at %08X\n", fn, pc); fails++; }
#define CHECK(name, cond) do { checks++; if (!(cond)) { printf("vu0r_test: %s\n", name); fails++; } } while (0)

#include "fixture_tr.c"

int main(void) {
    static u32 buf[48] __attribute__((aligned(16)));
    f32 *f = (f32 *)buf;
    int n;
    for (n = 0; n < 3; n++) {
        __builtin_memset(buf, 0, sizeof buf);
        f[4] = 2.0f, f[5] = 4.0f, f[6] = 8.0f, f[7] = 16.0f;
        PlatVu0.vf[13][3] = -3.0f;
        PlatVu0.clip = 0;
        kh1_vu0r_func_00100000((u32)(unsigned long)buf, n);
        CHECK("the delay slot and the likely branch", buf[0] == (n ? 1105u : 12u));
        CHECK("the old Q one instruction after vdiv", f[8] == 1.0f && f[9] == 2.0f && f[10] == 4.0f && f[11] == 8.0f);
        CHECK("the new Q after vwaitq", f[12] == 0.5f && f[13] == 1.0f && f[14] == 2.0f && f[15] == 4.0f);
        CHECK("pextlb / pextlh", buf[16] == 1 && buf[17] == 2 && buf[18] == 3 && buf[19] == 4);
        CHECK("prot3w", buf[24] == 2 && buf[25] == 3 && buf[26] == 1 && buf[27] == 4);
        CHECK("pexew", buf[28] == 3 && buf[29] == 2 && buf[30] == 1 && buf[31] == 4);
        CHECK("ppacw", buf[32] == 2 && buf[33] == 1 && buf[34] == 1 && buf[35] == 3);
        CHECK("the MAC flags of a zero result", buf[36] == 0x0f);
        CHECK("vclipw from its word", buf[37] == 0x14);
        CHECK("the jump table", buf[20] == (n & 1 ? 21u : 11u));
    }
    printf("vu0r_test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
