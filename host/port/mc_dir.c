/* platform/mc.h on the port: a memory card is a directory (docs/vita-port-plan.md "Memory card").
 * kh1_mc_root[port] names it (the host's KH1_HOST_MC, the Vita's ux0:data/kh1/mc0); a port without
 * one, or whose directory does not exist, has no card, as the null platform answered before (every
 * request done at the next PlatMcSync with libmc's "no card detected", -10).  In the directory a save
 * is what the PS2 card holds: BISLPS-25198-NN/ with BISLPS-25198-NN (the 0x16c00-byte image),
 * system.bin, icon.sys and the icons, the bytes the PS2 game wrote (tools/host/ps2mc.py copies them
 * out of an emulator's card image).  The game reads and writes them through src/memcard/'s steps
 * unchanged.
 *
 * Every call does its work at once and keeps the libmc result PlatMcSync then answers (src/memcard
 * polls it with mode 1, mcqueue.c's start with mode 0).  The results are libmc's: >= 0 done (an fd,
 * a count, the entries read), -1 a new formatted card (the first GetInfo of a port), -4 no such
 * entry, -5 denied, -6 not empty, -7 no fd free.  GetDir's table is sceMcTblGetDir's 64 bytes:
 * created and modified times (resv, sec, min, hour, day, month, u16 year, JST as the card keeps
 * them), the size, the attributes and the name at 0x20; the load screen picks the newest save by
 * the modified time.  Names are the game's: absolute ("/BISLPS-25198-01/system.bin") or relative to
 * the directory the last Chdir set; "?" and "*" in the last part of a GetDir pattern.  One pattern,
 * the save folders', lists numbered folders only (MC_SAVES below).  Not part of the PS2 build. */
/* 64-bit file offsets before any include: a 32-bit Linux build (gcc -m32, the host game) otherwise
 * gets EOVERFLOW from its first readdir() on ext4/overlayfs, whose directory offsets are 64-bit,
 * and GetDir lists no saves.  64-bit hosts and the Vita's newlib already use 64-bit offsets. */
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include "platform/mc.h"

const char *kh1_mc_root[2];

#define MC_NO_CARD (-10)
#define MC_FREE_CLUSTERS 7000 /* of 8,000 on an 8 MB card: room for a save (132) and more */
#define MC_FDS 8

static int mc_result = MC_NO_CARD;
static int mc_seen[2];
static char mc_cwd[2][256] = {"/", "/"};
static struct {
    FILE *f;
} mc_fd[MC_FDS];

static int mc_card(int port) {
    struct stat st;
    return port >= 0 && port < 2 && kh1_mc_root[port] && stat(kh1_mc_root[port], &st) == 0 && S_ISDIR(st.st_mode);
}

static int done(int r) {
    mc_result = r;
    return 0;
}

/* the card path NAME means (absolute, or under the port's current directory), "." and ".." folded */
static void mc_norm(int port, const char *name, char *out, int n) {
    char tmp[512], *parts[32], *s, *save;
    int np = 0, i, len;
    if (name[0] == '/') snprintf(tmp, sizeof tmp, "%s", name);
    else snprintf(tmp, sizeof tmp, "%s/%s", mc_cwd[port], name);
    for (s = strtok_r(tmp, "/", &save); s; s = strtok_r(0, "/", &save)) {
        if (strcmp(s, ".") == 0) continue;
        if (strcmp(s, "..") == 0) {
            if (np) np--;
            continue;
        }
        if (np < 32) parts[np++] = s;
    }
    len = snprintf(out, n, "/");
    for (i = 0; i < np && len < n; i++) len += snprintf(out + len, n - len, i ? "/%s" : "%s", parts[i]);
}

static void mc_host(int port, const char *card, char *out, int n) {
    snprintf(out, n, "%s%s", kh1_mc_root[port], strcmp(card, "/") == 0 ? "" : card);
}

static void mc_path(int port, const char *name, char *out, int n) {
    char card[512];
    mc_norm(port, name, card, sizeof card);
    mc_host(port, card, out, n);
}

/* 0.4: a first launch's card.  DIR (the Vita's ux0:data/kh1/mc0 or config.txt's mc=) that does not
 * exist is made, its parents first: an empty directory is a formatted card with room (PlatMcGetInfo
 * above: type 2, format 1, -1 "new formatted card" once), as a real PS2 card fresh from sceMcFormat
 * holds no files, so the game saves to slot 1 with no "no card" / "not formatted" prompt.  A DIR that
 * exists is not touched (nothing written, its saves byte for byte as they were).  Returns 1 found,
 * 2 made, 0 not made (no card, as before; the caller logs it).  "ux0:" style device prefixes are
 * kept whole: the walk makes each part after the first '/'. */
int kh1_mc_prepare(const char *dir) {
    char p[256];
    struct stat st;
    size_t i, n;
    if (!dir || !*dir || strlen(dir) >= sizeof p) return 0;
    if (stat(dir, &st) == 0) return S_ISDIR(st.st_mode) ? 1 : 0;
    snprintf(p, sizeof p, "%s", dir);
    n = strlen(p);
    while (n > 1 && p[n - 1] == '/') p[--n] = 0;
    for (i = 1; i < n; i++) {
        if (p[i] != '/' || p[i - 1] == ':' || p[i - 1] == '/') continue;
        p[i] = 0;
        if (stat(p, &st) != 0) mkdir(p, 0777); /* a parent that fails shows as the last stat below */
        p[i] = '/';
    }
    mkdir(p, 0777);
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode) ? 2 : 0;
}

int PlatMcInit(void) { return 0; }
int PlatMcGetSlotMax(int port) { return 1; }

int PlatMcGetInfo(int port, int slot, int *type, int *free, int *format) {
    if (!mc_card(port)) {
        if (type) *type = 0;
        if (free) *free = 0;
        if (format) *format = 0;
        return done(MC_NO_CARD);
    }
    if (type) *type = 2; /* a PS2 card */
    if (free) *free = MC_FREE_CLUSTERS;
    if (format) *format = 1;
    if (!mc_seen[port]) {
        mc_seen[port] = 1;
        strcpy(mc_cwd[port], "/");
        return done(-1);
    }
    return done(0);
}

int PlatMcOpen(int port, int slot, const char *name, int mode) {
    char p[600];
    struct stat st;
    FILE *f;
    int fd;
    if (!mc_card(port)) return done(MC_NO_CARD);
    if (mode & 0x40) return PlatMcMkdir(port, slot, name);
    for (fd = 0; fd < MC_FDS && mc_fd[fd].f; fd++);
    if (fd == MC_FDS) return done(-7);
    mc_path(port, name, p, sizeof p);
    if (stat(p, &st) == 0) {
        if (S_ISDIR(st.st_mode)) return done(-5);
        f = fopen(p, (mode & 3) == 1 ? "rb" : "r+b");
    } else if (mode & 0x200) {
        f = fopen(p, "w+b");
    } else {
        return done(-4);
    }
    if (!f) return done(-4);
    mc_fd[fd].f = f;
    return done(fd);
}

int PlatMcClose(int fd) {
    if (fd < 0 || fd >= MC_FDS || !mc_fd[fd].f) return done(-4);
    fclose(mc_fd[fd].f);
    mc_fd[fd].f = 0;
    return done(0);
}

int PlatMcRead(int fd, void *buf, int size) {
    if (fd < 0 || fd >= MC_FDS || !mc_fd[fd].f) return done(-4);
    return done((int)fread(buf, 1, size, mc_fd[fd].f));
}

int PlatMcWrite(int fd, const void *buf, int size) {
    int n;
    if (fd < 0 || fd >= MC_FDS || !mc_fd[fd].f) return done(-4);
    n = (int)fwrite(buf, 1, size, mc_fd[fd].f);
    fflush(mc_fd[fd].f);
    return done(n == size ? n : -3);
}

int PlatMcMkdir(int port, int slot, const char *name) {
    char p[600];
    struct stat st;
    if (!mc_card(port)) return done(MC_NO_CARD);
    mc_path(port, name, p, sizeof p);
    if (stat(p, &st) == 0) return done(-4); /* sceMcResNoEntry: it exists */
    return done(mkdir(p, 0777) == 0 ? 0 : -4);
}

int PlatMcChdir(int port, int slot, const char *name, char *cur) {
    char card[512], p[600];
    struct stat st;
    if (!mc_card(port)) return done(MC_NO_CARD);
    if (cur) strcpy(cur, mc_cwd[port]);
    mc_norm(port, name, card, sizeof card);
    mc_host(port, card, p, sizeof p);
    if (stat(p, &st) != 0 || !S_ISDIR(st.st_mode)) return done(-4);
    snprintf(mc_cwd[port], sizeof mc_cwd[port], "%s", card);
    return done(0);
}

static int mc_match(const char *pat, const char *s) {
    for (; *pat; pat++, s++) {
        if (*pat == '*') {
            for (;; s++) {
                if (mc_match(pat + 1, s)) return 1;
                if (!*s) return 0;
            }
        }
        if (!*s || (*pat != '?' && *pat != *s)) return 0;
    }
    return !*s;
}

/* sceMcStDateTime from a host time: the card keeps JST */
static void mc_time(unsigned char *t, time_t when) {
    time_t j = when + 9 * 3600;
    struct tm *tm = gmtime(&j);
    memset(t, 0, 8);
    if (!tm) return;
    t[1] = tm->tm_sec;
    t[2] = tm->tm_min;
    t[3] = tm->tm_hour;
    t[4] = tm->tm_mday;
    t[5] = tm->tm_mon + 1;
    t[6] = (tm->tm_year + 1900) & 0xFF;
    t[7] = (tm->tm_year + 1900) >> 8;
}

static void mc_entry(unsigned char *e, const char *name, const struct stat *st) {
    unsigned int size = S_ISDIR(st->st_mode) ? 0 : (unsigned int)st->st_size;
    unsigned short attr = S_ISDIR(st->st_mode) ? 0x8427 : 0x8497;
    memset(e, 0, 64);
    mc_time(e, st->st_mtime);
    mc_time(e + 8, st->st_mtime);
    memcpy(e + 0x10, &size, 4);
    memcpy(e + 0x14, &attr, 2);
    strncpy((char *)e + 0x20, name, 31);
}

/* #531: the load menu, the save menu and the save check list the save folders with this pattern and store each
 * entry by the number its name ends in, unchecked, in tables of 99 places (docs/decomp-overreads.md, "D_006450C0").
 * The game's own names end in 01 to 99.  "?" matches any character, so a folder a person made or renamed ("00",
 * "AA") was stored outside the table: it is left out of this one answer.  Nothing on the card is changed, and every
 * other search ("*", a full name) still finds it. */
#define MC_SAVES "BISLPS-25198-??"

static int mc_numbered(const char *s) {
    s += strlen(s) - 2;
    return s[0] >= '0' && s[0] <= '9' && s[1] >= '0' && s[1] <= '9' && (s[0] != '0' || s[1] != '0');
}

#define MC_NAME(t, i) ((char *)(t) + 64 * (i) + 0x20) /* the name in a table's entry I */

int PlatMcGetDir(int port, int slot, const char *name, unsigned int mode, int maxent, void *table) {
    char card[512], dirp[600], fp[700], *pat;
    unsigned char *out = table, *t;
    char nm[32];
    struct dirent *de;
    struct stat st;
    DIR *d;
    int n = 0, nde, i, saves, room, left = 0;
    static int said;
    if (!mc_card(port)) return done(MC_NO_CARD);
    if (mode) return done(0); /* the game asks once (mode 0) for up to maxent */
    mc_norm(port, name, card, sizeof card);
    pat = strrchr(card, '/');
    *pat++ = 0;
    mc_host(port, card[0] ? card : "/", dirp, sizeof dirp);
    d = opendir(dirp);
    if (!d) return done(-4);
    /* a directory lists "." and ".." first, as the card's own entries */
    if (card[0] && stat(dirp, &st) == 0) {
        if (n < maxent && mc_match(pat, ".")) mc_entry(out + 64 * n++, ".", &st);
        if (n < maxent && mc_match(pat, "..")) mc_entry(out + 64 * n++, "..", &st);
    }
    /* in name order (session 142): readdir's order depends on how the host made the folder, and the
     * load menu lists the saves in the order it gets them, so a copied card moved a pad script's slot.
     * #535: the names wait in the caller's table, in that order, so every name of the folder is looked at and the
     * answer is the first MAXENT of them all.  Before, the first 64 readdir gave were kept and then sorted: with more
     * saves than that some were missing from the menus, any of them, and the save menu showed their rows as empty. */
    t = out + 64 * n;
    room = maxent - n;
    nde = 0;
    saves = strcmp(pat, MC_SAVES) == 0;
    while ((de = readdir(d)) != 0) {
        if (de->d_name[0] == '.' || strlen(de->d_name) > 31 || !mc_match(pat, de->d_name)) continue;
        if (saves && !mc_numbered(de->d_name)) {
            left++;
            continue;
        }
        for (i = nde; i > 0 && strcmp(MC_NAME(t, i - 1), de->d_name) > 0; i--);
        if (i >= room) continue; /* behind the last one there is room for */
        if (nde < room) nde++;
        memmove(t + 64 * (i + 1), t + 64 * i, 64 * (nde - 1 - i));
        strcpy(MC_NAME(t, i), de->d_name);
    }
    closedir(d);
    if (left && !said) {
        said = 1;
        printf("kh1-host: memory card %d: %d folder%s named " MC_SAVES " without a number from 01 to 99 at the end: left out "
               "of the list of saves (not changed)\n", port + 1, left, left == 1 ? "" : "s");
    }
    for (i = 0; i < nde; i++) {
        strcpy(nm, MC_NAME(t, i)); /* mc_entry clears the entry first */
        snprintf(fp, sizeof fp, "%s/%s", dirp, nm);
        if (stat(fp, &st) == 0) mc_entry(out + 64 * n++, nm, &st);
    }
    return done(n);
}

int PlatMcDelete(int port, int slot, const char *name) {
    char p[600];
    struct stat st;
    if (!mc_card(port)) return done(MC_NO_CARD);
    mc_path(port, name, p, sizeof p);
    if (stat(p, &st) != 0) return done(-4);
    if (S_ISDIR(st.st_mode)) return done(rmdir(p) == 0 ? 0 : -6);
    return done(remove(p) == 0 ? 0 : -5);
}

/* a host directory is never formatted or unformatted from the game */
int PlatMcFormat(int port, int slot) { return done(mc_card(port) ? 0 : MC_NO_CARD); }
int PlatMcUnformat(int port, int slot) { return done(mc_card(port) ? -5 : MC_NO_CARD); }

/* sceMcSetFileInfo with only the name valid: NEWNAME is a name in NAME's directory */
int PlatMcRename(int port, int slot, const char *name, const char *newname) {
    char p[600], q[700], *slash;
    if (!mc_card(port)) return done(MC_NO_CARD);
    mc_path(port, name, p, sizeof p);
    snprintf(q, sizeof q, "%s", p);
    slash = strrchr(q, '/');
    snprintf(slash + 1, sizeof q - (slash + 1 - q), "%s", newname);
    return done(rename(p, q) == 0 ? 0 : -4);
}

int PlatMcSync(int mode, int *cmd, int *result) {
    if (cmd) *cmd = 0;
    if (result) *result = mc_result;
    return 1;
}
