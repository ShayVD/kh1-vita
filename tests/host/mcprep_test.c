/* host/port/mc_dir.c's kh1_mc_prepare, the Vita's first-launch card (host/vita/main.c, config.txt mcauto=).
 * argv[1]: an empty scratch directory.
 *
 *   fresh     ROOT/data/kh1/mc0 with none of its parents: made (2), then the game's view through libmc's calls
 *             is a formatted PS2 card with room (-1 "new formatted card", type 2, format 1), and the save
 *             screen's steps work at once: Mkdir BISLPS-25198-01, create + write its files, read them back,
 *             and the load screen's GetDir lists the save.
 *   again     the same directory a second time: found (1), the save still there.
 *   existing  a card that already holds a save: found (1), every file's bytes, size and mtime as before,
 *             no file added.
 *   file      a plain file where the card should be, and a card under a file: not made (0), the file as it
 *             was (the caller logs one line and runs with no card). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include "platform/mc.h"

extern const char *kh1_mc_root[2];
int kh1_mc_prepare(const char *dir);

static int fails, checks;
#define CHECK(name, cond) do { checks++; if (!(cond)) { printf("mcprep_test: %s\n", name); fails++; } } while (0)

static int sync(void) {
    int r = 12345;
    PlatMcSync(1, 0, &r);
    return r;
}

static void put(const char *path, const char *bytes, size_t n) {
    FILE *f = fopen(path, "wb");
    fwrite(bytes, 1, n, f);
    fclose(f);
}

static int count(const char *dir) {
    DIR *d = opendir(dir);
    struct dirent *e;
    int n = 0;
    if (!d) return -1;
    while ((e = readdir(d)))
        if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) n++;
    closedir(d);
    return n;
}

/* a file's bytes and stat, to compare after */
struct snap { char path[512]; unsigned char buf[8192]; long n; struct stat st; };
static void take(struct snap *s, const char *path) {
    FILE *f = fopen(path, "rb");
    snprintf(s->path, sizeof s->path, "%s", path);
    s->n = f ? (long)fread(s->buf, 1, sizeof s->buf, f) : -1;
    if (f) fclose(f);
    stat(path, &s->st);
}
static int same(const struct snap *s) {
    struct snap t;
    take(&t, s->path);
    return t.n == s->n && memcmp(t.buf, s->buf, s->n) == 0 && t.st.st_size == s->st.st_size &&
           t.st.st_mtime == s->st.st_mtime && t.st.st_mode == s->st.st_mode;
}

int main(int argc, char **argv) {
    char card[512], p[600], dirname[600];
    unsigned char tbl[8][64], buf[512];
    unsigned char img[3000];
    struct stat st;
    int type, freec, format, fd, i, n;
    if (argc < 2) return 2;

    /* fresh */
    snprintf(card, sizeof card, "%s/data/kh1/mc0", argv[1]);
    CHECK("fresh: absent before", stat(card, &st) != 0);
    CHECK("fresh: made", kh1_mc_prepare(card) == 2);
    CHECK("fresh: a directory, empty", stat(card, &st) == 0 && S_ISDIR(st.st_mode) && count(card) == 0);
    kh1_mc_root[0] = card;
    PlatMcGetInfo(0, 0, &type, &freec, &format);
    CHECK("fresh: new formatted card", sync() == -1 && type == 2 && format == 1 && freec >= 132);
    PlatMcGetInfo(0, 0, &type, &freec, &format);
    CHECK("fresh: then the same card", sync() == 0 && format == 1);
    PlatMcGetDir(0, 0, "BISLPS-25198-??", 0, 8, tbl);
    CHECK("fresh: no saves yet", sync() == 0);
    PlatMcMkdir(0, 0, "/BISLPS-25198-01");
    CHECK("fresh: Mkdir slot 1", sync() == 0);
    for (i = 0; i < (int)sizeof img; i++) img[i] = (unsigned char)(i * 7 + 1);
    PlatMcOpen(0, 0, "/BISLPS-25198-01/BISLPS-25198-01", 0x203);
    fd = sync();
    CHECK("fresh: create the image", fd >= 0);
    PlatMcWrite(fd, img, sizeof img);
    CHECK("fresh: write it", sync() == (int)sizeof img);
    PlatMcClose(fd);
    CHECK("fresh: close", sync() == 0);
    PlatMcOpen(0, 0, "/BISLPS-25198-01/system.bin", 0x203);
    fd = sync();
    PlatMcWrite(fd, "sysbin", 6);
    CHECK("fresh: system.bin", fd >= 0 && sync() == 6);
    PlatMcClose(fd);
    sync();
    PlatMcOpen(0, 0, "/BISLPS-25198-01/BISLPS-25198-01", 1);
    fd = sync();
    PlatMcRead(fd, buf, sizeof buf);
    CHECK("fresh: read back", fd >= 0 && sync() == (int)sizeof buf && memcmp(buf, img, sizeof buf) == 0);
    PlatMcClose(fd);
    sync();
    PlatMcGetDir(0, 0, "BISLPS-25198-??", 0, 8, tbl);
    n = sync();
    CHECK("fresh: the load screen lists slot 1", n == 1 && strcmp((char *)tbl[0] + 0x20, "BISLPS-25198-01") == 0);

    /* again */
    snprintf(p, sizeof p, "%s/BISLPS-25198-01/BISLPS-25198-01", card);
    {
        struct snap s;
        take(&s, p);
        CHECK("again: found", kh1_mc_prepare(card) == 1);
        CHECK("again: the save as it was", same(&s) && count(card) == 1);
    }

    /* existing: a card made by hand, two saves */
    {
        static struct snap s[4];
        char old[512];
        snprintf(old, sizeof old, "%s/old/mc0", argv[1]);
        snprintf(p, sizeof p, "%s/old", argv[1]);
        mkdir(p, 0777);
        mkdir(old, 0777);
        for (i = 0; i < 2; i++) {
            snprintf(dirname, sizeof dirname, "%s/BISLPS-25198-0%d", old, i + 1);
            mkdir(dirname, 0777);
            snprintf(p, sizeof p, "%s/BISLPS-25198-0%d", dirname, i + 1);
            put(p, (const char *)img + i, sizeof img - i);
            take(&s[i * 2], p);
            snprintf(p, sizeof p, "%s/system.bin", dirname);
            put(p, i ? "second" : "first", i ? 6 : 5);
            take(&s[i * 2 + 1], p);
        }
        /* the mtimes are a second apart from anything prepare could write */
        {
            struct snap d;
            take(&d, old);
            CHECK("existing: found", kh1_mc_prepare(old) == 1);
            CHECK("existing: no file added", count(old) == 2 && same(&d));
        }
        for (i = 0; i < 4; i++) CHECK("existing: byte for byte", same(&s[i]));
        /* with a trailing slash, the way config.txt may name it */
        snprintf(p, sizeof p, "%s/", old);
        CHECK("existing: trailing slash", kh1_mc_prepare(p) == 1 && count(old) == 2);
    }

    /* file */
    {
        struct snap s;
        snprintf(p, sizeof p, "%s/plain", argv[1]);
        put(p, "not a card", 10);
        take(&s, p);
        CHECK("file: not made", kh1_mc_prepare(p) == 0 && same(&s));
        snprintf(dirname, sizeof dirname, "%s/mc0", p);
        CHECK("file: under a file, not made", kh1_mc_prepare(dirname) == 0 && same(&s));
        CHECK("file: empty name", kh1_mc_prepare("") == 0 && kh1_mc_prepare(0) == 0);
    }

    printf("mcprep_test: %d checks, %s\n", checks, fails ? "FAIL" : "PASS");
    return fails != 0;
}
