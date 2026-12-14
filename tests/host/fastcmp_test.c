/* host/vita/fastcmp.c (0.4.9, fastcmp=): the 16-byte memcmp against the host's: the sign and zero for every length
 * 0-80, every pair of offsets 0-7, a difference at every position (and none), bytes above 0x7F included */
#define KH1_FASTCMP_TEST 1
#include "../../host/vita/fastcmp.c"
#include <stdio.h>
#include <string.h>

static int sgn(int x) { return (x > 0) - (x < 0); }

int main(void) {
    static uint8_t a[128], b[128];
    unsigned checks = 0, bad = 0;
    size_t n, oa, ob, d;
    for (oa = 0; oa < 8; oa++)
        for (ob = 0; ob < 8; ob++)
            for (n = 0; n <= 80; n++)
                for (d = 0; d <= n; d++) { /* d == n: no difference */
                    size_t i;
                    for (i = 0; i < sizeof a; i++) a[i] = b[i] = (uint8_t)(i * 37 + 11);
                    if (d < n) {
                        a[oa + d] = (uint8_t)(0x80 + d);
                        b[ob + d] = (uint8_t)(0x7F - d);
                        if (d & 1) { uint8_t t = a[oa + d]; a[oa + d] = b[ob + d]; b[ob + d] = t; }
                    }
                    for (i = 0; i < n; i++) if (i != d) b[ob + i] = a[oa + i];
                    {
                        int r = kh1_fastcmp(a + oa, b + ob, n), e = memcmp(a + oa, b + ob, n);
                        checks++;
                        if (sgn(r) != sgn(e) || (d < n && r != (int)a[oa + d] - (int)b[ob + d])) {
                            if (bad++ < 5) printf("fastcmp_test: n %zu offsets %zu %zu diff at %zu: %d, expected %d\n", n, oa, ob, d, r, e);
                        }
                    }
                }
    printf("fastcmp_test: %u compares, %u wrong\n", checks, bad);
    return bad != 0;
}
