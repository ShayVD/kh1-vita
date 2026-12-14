/* host/vita/shaderseed.h (config shaderseed=, docs/shader-cache-plan.md): the seed list's lines, the cache paths it
 * accepts and the check that skips a set an earlier boot copied.
 *   cc -std=c99 -Wall -Ihost/vita -o /tmp/shaderseed_test tests/host/shaderseed_test.c && /tmp/shaderseed_test */
#include <stdio.h>
#include <string.h>
#include "shaderseed.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int main(void) {
    static const char seed[] = "kh1-shader-seed 1 3 0123456789abcdef\n"
                               "v4/f/23/236F488D0CF40B8D.gxp\r\n"
                               "\n"
                               "v4/v/FC/FCA488B2F988DEF0.gxp";
    char line[96], small[8];
    size_t pos = 0, n = 0;
    /* (1) lines: CR dropped, an empty line kept, the last line without '\n' read */
    while (kh1_seed_next_line(seed, sizeof seed - 1, &pos, line, sizeof line)) {
        if (n == 1) CHECK(!strcmp(line, "v4/f/23/236F488D0CF40B8D.gxp"));
        if (n == 2) CHECK(line[0] == 0);
        if (n == 3) CHECK(!strcmp(line, "v4/v/FC/FCA488B2F988DEF0.gxp"));
        n++;
    }
    CHECK(n == 4);
    pos = 0; /* a line longer than out: cut, then refused */
    kh1_seed_next_line("v4/f/23/236F488D0CF40B8D.gxp\n", 29, &pos, small, sizeof small);
    CHECK(!strcmp(small, "v4/f/23") && pos == 29 && !kh1_seed_path_ok(small));
    /* (2) the paths vitaGL writes, and nothing else */
    CHECK(kh1_seed_path_ok("v4/f/23/236F488D0CF40B8D.gxp"));
    CHECK(kh1_seed_path_ok("v4/v/FC/FCA488B2F988DEF0.gxp"));
    CHECK(kh1_seed_path_ok("v12/f/00/0000000000000000.gxp"));
    CHECK(!kh1_seed_path_ok("v4/f/24/236F488D0CF40B8D.gxp"));  /* folder not the hash's top byte */
    CHECK(!kh1_seed_path_ok("v4/f/23/236f488d0cf40b8d.gxp"));  /* lower case: vitaGL prints %016llX */
    CHECK(!kh1_seed_path_ok("v4/x/23/236F488D0CF40B8D.gxp"));
    CHECK(!kh1_seed_path_ok("v4/f/23/236F488D0CF40B8.gxp"));   /* 15 digits */
    CHECK(!kh1_seed_path_ok("v4/f/23/236F488D0CF40B8D.gxp.tmp"));
    CHECK(!kh1_seed_path_ok("v4/f/23/../../../../x.gxp"));
    CHECK(!kh1_seed_path_ok("../v4/f/23/236F488D0CF40B8D.gxp"));
    CHECK(!kh1_seed_path_ok("v/f/23/236F488D0CF40B8D.gxp"));
    CHECK(!kh1_seed_path_ok("v12345/f/23/236F488D0CF40B8D.gxp"));
    CHECK(!kh1_seed_path_ok(""));
    /* (3) the set's name: copied once */
    CHECK(kh1_seed_header_ok(seed, sizeof seed - 1));
    CHECK(!kh1_seed_header_ok("kh1-shader-seed 2 3 x\n", 22));
    CHECK(!kh1_seed_done(seed, sizeof seed - 1, 0, 0));                      /* no copy in the cache yet */
    CHECK(kh1_seed_done(seed, sizeof seed - 1, seed, sizeof seed - 1));      /* the same file */
    CHECK(kh1_seed_done(seed, sizeof seed - 1, "kh1-shader-seed 1 3 0123456789abcdef\r\n", 39));
    CHECK(kh1_seed_done(seed, sizeof seed - 1, "kh1-shader-seed 1 3 0123456789abcdef", 36));
    CHECK(!kh1_seed_done(seed, sizeof seed - 1, "kh1-shader-seed 1 3 0123456789abcdee\n", 37)); /* another set */
    CHECK(!kh1_seed_done(seed, sizeof seed - 1, "kh1-shader-seed 1 3 0123456789abcdef0\n", 38));
    CHECK(!kh1_seed_done("junk\n", 5, "junk\n", 5));
    if (fails) return 1;
    printf("shaderseed_test: all checks passed\n");
    return 0;
}
