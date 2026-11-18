/* #152 (host/vita/progkeys.h): the list of built GPU programs survives a write and a read, and a file this build
 * cannot use (another key size or variant count, cut short, a byte changed, a variant out of range) is refused whole */
#include <stdio.h>
#include <stdlib.h>
#include "progkeys.h"

#define KEY 28u
#define VARS 49u
static int fails;
static void check(int ok, const char *what) {
    if (!ok) {
        printf("progkeys_test: FAIL %s\n", what);
        fails++;
    }
}
int main(void) {
    static uint8_t recs[16 * 32], back[16 * 32], file[1024];
    uint8_t key[KEY];
    uint32_t i, n, len;
    check(kh1_progkeys_rec(KEY) == 32, "a 28-byte key's record is 32 bytes");
    check(kh1_progkeys_rec(29) == 32 && kh1_progkeys_rec(31) == 32 && kh1_progkeys_rec(32) == 36, "records pad to 4");
    for (n = 0; n < 10; n++) {
        for (i = 0; i < KEY; i++)
            key[i] = (uint8_t)(n * 7 + i);
        kh1_progkeys_set(recs, n, key, KEY, n % VARS);
    }
    len = kh1_progkeys_write(file, sizeof file, recs, n, KEY, VARS);
    check(len == kh1_progkeys_bytes(10, KEY) && len == 16 + 320, "the file's size");
    check(kh1_progkeys_write(file, len - 1, recs, n, KEY, VARS) == 0, "a buffer too small refused");
    check(kh1_progkeys_read(file, len, KEY, VARS, back, 16) == 10 && !memcmp(back, recs, 320), "read back whole");
    check(kh1_progkeys_read(file, len, KEY, VARS, back, 4) == 4 && !memcmp(back, recs, 128), "read back up to max");
    check(kh1_progkeys_read(file, len, KEY + 1, VARS, back, 16) == -1, "another key size refused");
    check(kh1_progkeys_read(file, len, KEY, VARS + 1, back, 16) == -1, "another variant count refused");
    check(kh1_progkeys_read(file, len - 1, KEY, VARS, back, 16) == -1, "a file cut short refused");
    check(kh1_progkeys_read(file, 10, KEY, VARS, back, 16) == -1, "a header cut short refused");
    file[40] ^= 1;
    check(kh1_progkeys_read(file, len, KEY, VARS, back, 16) == -1, "a changed byte refused");
    file[40] ^= 1;
    file[0] ^= 1;
    check(kh1_progkeys_read(file, len, KEY, VARS, back, 16) == -1, "another magic refused");
    file[0] ^= 1;
    recs[32 + KEY] = VARS; /* record 1's vertex variant out of range, with a checksum that matches */
    len = kh1_progkeys_write(file, sizeof file, recs, n, KEY, VARS);
    check(kh1_progkeys_read(file, len, KEY, VARS, back, 16) == -1, "a vertex variant out of range refused");
    len = kh1_progkeys_write(file, sizeof file, recs, 0, KEY, VARS);
    check(len == 16 && kh1_progkeys_read(file, len, KEY, VARS, back, 16) == 0, "an empty list");
    if (fails)
        return 1;
    printf("progkeys_test: ok\n");
    return 0;
}
