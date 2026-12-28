/* #531: the save folders host/port/mc_dir.c lists for the game's "BISLPS-25198-??" (the load menu, the save menu and
 * the save check).  All three store an entry by the number its name ends in, unchecked, in tables of 99 places
 * (docs/decomp-overreads.md, "D_006450C0"), so a folder that does not end in 01 to 99 must not be in the answer.
 * Made-up empty folders in the directory argv[1], which must be empty.
 *
 *   endings  one folder at a time, every pair of the characters in ENDS: listed when the pair is 01 to 99, and only then.
 *   card     the issue's card, 01 99 00 AA d9 1x: 01 and 99, in that order, the 64 bytes of each those "*" gives.
 *   others   every other search still finds all of them: "*", a full name, "?" elsewhere, a save's own files.
 *   parts    a folder left out takes no place of the caller's (maxent), in every order of ORDERS.  The game asks once
 *            (mode 0); a further part (mode 1) is empty, as before.
 *   many     #535: a card with all 99 saves beside 20 other folders, its names given in every order of ORDERS: all 99, in
 *            name order; with room for fewer, the first of them; and nothing is written past the caller's count.  Before,
 *            the search kept the first 64 names it met, so some saves were missing from the menus and the save menu
 *            showed their rows as empty.
 *   log      nothing for a card with only good names; one line with the number of folders, once.
 *   card kept   the searches change no folder's name and make or remove none. */
/* as mc_dir.c: without it a 32-bit Linux build's readdir() stops at once on ext4 / overlayfs (#171) */
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "platform/mc.h"

/* host/port/mc_dir.c (or a broken copy of it) is part of this file, with a readdir() of the test's.  A file system gives a
 * folder's names in an order of its own, which differs from machine to machine, and some faults show only in certain
 * orders: the test chooses it. */
static struct dirent *given(DIR *d);
#define readdir given
#include MC_DIR_C
#undef readdir

#define GAME "BISLPS-25198-??" /* the load menu's pattern, and the other two's */
#define ENDS "0123456789:.- Aadxz"

enum { AS_FOUND, UP, DOWN, SAVES_LAST, INWARDS, ORDERS };
static const char *const order_name[ORDERS] = {"as the folder gives them", "up", "down", "the saves last", "from both ends"};
static int order; /* AS_FOUND but where a check says */

static int is_save(const char *s) {
    return strlen(s) == 15 && strncmp(s, GAME, 13) == 0 && s[13] >= '0' && s[13] <= '9' && s[14] >= '0' && s[14] <= '9' &&
           strcmp(s + 13, "00") != 0;
}
static int byorder(const void *a, const void *b) {
    int r = order == SAVES_LAST ? is_save(a) - is_save(b) : 0;
    if (!r) r = strcmp(a, b);
    return order == DOWN ? -r : r;
}
static struct dirent *given(DIR *d) { /* mc_dir.c reads a folder to its end */
    static char v[160][256];
    static struct dirent one;
    static int n, at;
    struct dirent *de;
    if (!at) {
        for (n = 0; n < 160 && (de = readdir(d)) != 0; n++) snprintf(v[n], sizeof v[0], "%s", de->d_name);
        if (order != AS_FOUND) qsort(v, n, sizeof v[0], byorder);
    }
    if (at == n) {
        at = 0;
        return 0;
    }
    strcpy(one.d_name, v[order != INWARDS ? at : at & 1 ? n - 1 - at / 2 : at / 2]);
    at++;
    return &one;
}

static int fails, checks;
#define CHECK(name, cond) do { checks++; if (!(cond)) { fprintf(stderr, "mcnames_test: %s\n", name); fails++; } } while (0)

static const char *top;
static char card[512];
static unsigned char tbl[99][64], all[99][64];

static char *name(unsigned char *e) { return (char *)e + 0x20; }

static int find(const char *pat, unsigned int mode, int maxent, void *t) {
    int r = 12345;
    memset(t, 0xEE, 99 * 64);
    PlatMcGetDir(0, 0, pat, mode, maxent, t);
    PlatMcSync(1, 0, &r);
    return r;
}

/* the card DIR of the test's directory, made now */
static void use(const char *dir) {
    snprintf(card, sizeof card, "%s/%s", top, dir);
    if (mkdir(card, 0777) != 0) { perror(card); exit(2); }
    kh1_mc_root[0] = card;
}

static char *folder(const char *end) {
    static char p[600];
    snprintf(p, sizeof p, "%s/BISLPS-25198-%s", card, end);
    return p;
}

static void make(const char *end) {
    if (mkdir(folder(end), 0777) != 0) { perror(folder(end)); exit(2); }
}

/* the names in the card, sorted and joined */
static int byname(const void *a, const void *b) { return strcmp(a, b); }
static void names(char *out, int n) {
    static char v[128][32];
    struct dirent *de;
    DIR *d = opendir(card);
    int k = 0, i, len = 0;
    while (d && k < 128 && (de = readdir(d)) != 0)
        if (de->d_name[0] != '.') snprintf(v[k++], sizeof v[0], "%s", de->d_name);
    if (d) closedir(d);
    qsort(v, k, sizeof v[0], byname);
    out[0] = 0;
    for (i = 0; i < k && len < n; i++) len += snprintf(out + len, n - len, "%s/", v[i]);
}

/* the log: stdout goes to a file while the searches run */
static int out_was;
static char logp[600];
static void log_to_file(void) {
    int fd;
    snprintf(logp, sizeof logp, "%s/log", top);
    fflush(stdout);
    out_was = dup(1);
    fd = open(logp, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    dup2(fd, 1);
    close(fd);
}
static int log_lines(char *last, int n) {
    int k = 0;
    FILE *f;
    fflush(stdout);
    last[0] = 0;
    f = fopen(logp, "r");
    while (f && fgets(last, n, f)) k++;
    if (f) fclose(f);
    return k;
}

int main(int argc, char **argv) {
    static const char *const issue[] = {"01", "99", "00", "AA", "d9", "1x"};
    static const char *const bad[] = {"00", "0A", "1x", "AA", "d9", "zz"};
    static char before[4096], after[4096];
    char end[3] = "", line[512], p[700];
    const char *a, *b;
    int i, n, ok, good, listed = 0;
    if (argc < 2) return 2;
    top = argv[1];
    log_to_file();

    /* log: a card with only good names says nothing (first: the line comes once a run) */
    use("clean");
    make("01");
    make("42");
    CHECK("log: two saves", find(GAME, 0, 99, tbl) == 2);
    CHECK("log: nothing for good names", log_lines(line, sizeof line) == 0);

    /* card */
    use("issue");
    for (i = 0; i < 6; i++) make(issue[i]);
    snprintf(p, sizeof p, "%s/system.bin", folder("01"));
    fclose(fopen(p, "w"));
    names(before, sizeof before);
    n = find(GAME, 0, 99, tbl);
    CHECK("card: two saves", n == 2);
    CHECK("card: 01, then 99", n >= 2 && strcmp(name(tbl[0]), "BISLPS-25198-01") == 0 &&
          strcmp(name(tbl[1]), "BISLPS-25198-99") == 0);
    CHECK("card: nothing after them", n == 2 && tbl[2][0] == 0xEE && tbl[2][0x20] == 0xEE);
    CHECK("log: one line, four folders", log_lines(line, sizeof line) == 1 && strstr(line, "memory card 1: 4 folders") != 0);
    find(GAME, 0, 99, tbl);
    CHECK("log: once", log_lines(line, sizeof line) == 1);

    /* others */
    n = find("*", 0, 99, all);
    CHECK("others: * lists all six", n == 6);
    for (i = ok = 0; i < n; i++)
        ok += (strcmp(name(all[i]), "BISLPS-25198-01") == 0 && memcmp(all[i], tbl[0], 64) == 0) ||
              (strcmp(name(all[i]), "BISLPS-25198-99") == 0 && memcmp(all[i], tbl[1], 64) == 0);
    CHECK("card: the entries as * gives them", ok == 2);
    for (i = 0; i < 6; i++) {
        snprintf(p, sizeof p, "BISLPS-25198-%s", issue[i]);
        CHECK("others: a full name", find(p, 0, 99, all) == 1 && strcmp(name(all[0]), p) == 0);
        snprintf(p, sizeof p, "/BISLPS-25198-%s", issue[i]);
        CHECK("others: a full path", find(p, 0, 99, all) == 1);
    }
    CHECK("others: ?9", find("BISLPS-25198-?9", 0, 99, all) == 2 && strcmp(name(all[1]), "BISLPS-25198-d9") == 0);
    CHECK("others: *", find("BISLPS-25198-*", 0, 99, all) == 6);
    CHECK("others: a save's files", find("/BISLPS-25198-01/*", 0, 99, all) == 3 && strcmp(name(all[2]), "system.bin") == 0);
    CHECK("others: ?? in a save", find("/BISLPS-25198-01/system.b??", 0, 99, all) == 1);
    names(after, sizeof after);
    CHECK("card kept", before[0] && strcmp(before, after) == 0);

    /* parts */
    use("parts");
    make("00");
    make("0A");
    make("1x");
    make("02");
    make("20");
    make("30");
    for (order = 0; order < ORDERS; order++) {
        n = find(GAME, 0, 2, tbl);
        snprintf(line, sizeof line, "parts: the first two of three saves, %s", order_name[order]);
        CHECK(line, n == 2 && strcmp(name(tbl[0]), "BISLPS-25198-02") == 0 &&
              strcmp(name(tbl[1]), "BISLPS-25198-20") == 0 && tbl[2][0] == 0xEE);
    }
    order = AS_FOUND;
    CHECK("parts: a further part is empty", find(GAME, 1, 2, tbl) == 0);
    use("full");
    for (i = 0; i < 6; i++) make(bad[i]);
    for (i = 1; i <= 64; i++) {
        snprintf(end, sizeof end, "%02d", i);
        make(end);
    }
    names(before, sizeof before);
    n = find(GAME, 0, 99, tbl);
    for (i = ok = 0; i < n && i < 64; i++) {
        snprintf(p, sizeof p, "BISLPS-25198-%02d", i + 1);
        ok += strcmp(name(tbl[i]), p) == 0;
    }
    CHECK("parts: 64 saves beside six other folders", n == 64 && ok == 64);
    names(after, sizeof after);
    CHECK("card kept: 70 folders", strlen(before) == 70 * 16 && strcmp(before, after) == 0);

    /* many */
    use("many");
    for (i = 0; i < 119; i++) {
        if (i < 99) {
            snprintf(end, sizeof end, "%02d", i + 1);
            make(end);
        } else if (i < 105) {
            make(bad[i - 99]);
        } else {
            snprintf(p, sizeof p, "%s/%s-%d", card, i & 1 ? "AAAA" : "ZZZZ", i);
            if (mkdir(p, 0777) != 0) { perror(p); exit(2); }
        }
    }
    names(before, sizeof before);
    for (order = 0; order < ORDERS; order++) {
        static char joined[8192];
        int len;
        n = find(GAME, 0, 99, tbl);
        for (i = ok = 0; i < n; i++) {
            snprintf(p, sizeof p, "BISLPS-25198-%02d", i + 1);
            ok += strcmp(name(tbl[i]), p) == 0 && find(p, 0, 99, all) == 1 && memcmp(all[0], tbl[i], 64) == 0;
        }
        snprintf(line, sizeof line, "many, %s: all 99 saves in name order (%d listed, %d of them right)", order_name[order],
                 n, ok);
        CHECK(line, n == 99 && ok == 99);
        n = find(GAME, 0, 10, all);
        CHECK("many: the first ten", n == 10 && memcmp(all, tbl, 10 * 64) == 0);
        for (i = 10 * 64, ok = 1; i < 99 * 64; i++) ok &= all[0][i] == 0xEE;
        CHECK("many: nothing past the caller's ten", ok);
        n = find(GAME, 0, 0, all);
        for (i = 0, ok = 1; i < 99 * 64; i++) ok &= all[0][i] == 0xEE;
        CHECK("many: room for none", n == 0 && ok);
        n = find("*", 0, 99, all);
        for (i = len = 0; i < n; i++) len += snprintf(joined + len, sizeof joined - len, "%s/", name(all[i]));
        CHECK("many: * gives the first 99 of the 119 names", n == 99 && strncmp(joined, before, len) == 0);
    }
    order = AS_FOUND;
    names(after, sizeof after);
    CHECK("card kept: 119 folders", strlen(before) > 1800 && strcmp(before, after) == 0);

    /* endings */
    use("ends");
    for (a = ENDS; *a; a++) {
        for (b = ENDS; *b; b++) {
            end[0] = *a;
            end[1] = *b;
            make(end);
            good = *a >= '0' && *a <= '9' && *b >= '0' && *b <= '9' && !(*a == '0' && *b == '0');
            n = find(GAME, 0, 99, tbl);
            listed += n == 1;
            snprintf(p, sizeof p, "endings: %s %s", end, good ? "must be listed" : "must be left out");
            CHECK(p, n == good && (!n || strcmp(name(tbl[0]) + 13, end) == 0));
            rmdir(folder(end));
        }
    }
    CHECK("endings: 99 of them", listed == 99);
    CHECK("log: still one line", log_lines(line, sizeof line) == 1);

    fflush(stdout);
    dup2(out_was, 1);
    printf("mcnames_test: %s (%d checks, %d failed)\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails != 0;
}
