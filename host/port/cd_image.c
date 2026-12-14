/* The disc behind platform/cd.h off the EE (phase 5, docs/vita-port-plan.md section 5.1c): the
 * user's own disc image, read by sector, so PlatCdSearchFile and PlatCdRead answer what the
 * drive would.  The game asks for files by ISO9660 path ("\SYSTEM.CNF;1", "\KINGDOM.IDX;1",
 * src/io/discfile.c) and then reads absolute sectors (KINGDOM.IMG is not in the ISO directory:
 * its files are found through KINGDOM.IDX, relative to SYSTEM.CNF's sector), so the image is
 * read as it is, not extracted.  2048-byte sectors (.iso) or raw 2352-byte ones (.bin, mode 1
 * or mode 2 form 1), as tools/shift/extract_kingdom.py reads them.  Plain stdio on the host; on
 * the Vita (KH1_VITA) the kernel's sceIo calls, whose 64-bit seek reaches past 2 GiB (newlib's
 * fseek takes a 32-bit long, and the disc is larger); on the 32-bit hosts glibc's fopen64 /
 * fseeko64 for the same reason (a plain fopen of a 3.3 GiB image fails there).  Nothing is written.  Not part of the PS2
 * build.
 *
 * The reader is vita-port-kit's discimage (third_party/vita-port-kit/vita/runtime/discimage, vendored:
 * docs/vita-port-kit.md), reading straight from the file (no windows); what stays here is this port's names and the
 * English patch's check after an open. */
#include <stdlib.h>
#include <string.h>
#include "common.h"
#include "../../third_party/vita-port-kit/vita/runtime/discimage/vpk_discimage.h"

void kh1_lang_detect(void);

static VpkDisc disc;
extern int kh1_cd_bulk;
static char disc_path[256];

int kh1_cd_image_open(const char *path) {
    if (vpk_disc_open_any(&disc, path, 0) != 0) return 0;
    strncpy(disc_path, path, sizeof disc_path - 1);
#ifndef KH1_VITA
    if (getenv("KH1_HOST_CDBULK")) kh1_cd_bulk = atoi(getenv("KH1_HOST_CDBULK")); /* config cdbulk= */
#endif
    kh1_lang_detect(); /* lang.c: the disc's own data, by its SLPS_251.98 (docs/disc-support.md) */
    return 1;
}

int kh1_cd_image_is_open(void) { return vpk_disc_is_open(&disc); }

/* 2026-11-15 (docs/di-slow-stretch.md): the kit's vpk_disc_read asks the file system for one sector at a time (a
 * seek and a 2048-byte read each), so a room's 816-sector file was 1,632 sceIo calls on the game thread.  cdbulk=1
 * (the default; config cdbulk= / KH1_HOST_CDBULK) reads a whole request with one seek and one read when the image
 * holds 2048-byte sectors, and a raw image (2352 / 2448) through a buffer of CD_RAW_CHUNK sectors; 0 is the kit's
 * read, as before; 2 is 1 with every such read compared with the kit's (the check mode).  A request that reaches past
 * the image's end, or one the file system refuses, goes the kit's way (the same partial bytes, the same failure).  The counters are the disc line's (host/vita/main.c): reads asked, file-system calls made, and on
 * the Vita the microseconds inside them. */
int kh1_cd_bulk = 1;
u32 kh1_cd_us, kh1_cd_io_calls, kh1_cd_bulk_reads, kh1_cd_bulk_failed, kh1_cd_checked, kh1_cd_check_bad;
#define CD_RAW_CHUNK 64

#ifdef KH1_VITA
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
static u32 cd_now(void) { return (u32)sceKernelGetProcessTimeWide(); }
static int cd_pread(void *to, long long at, u32 bytes) {
    if (sceIoLseek(disc.fd, at, SCE_SEEK_SET) != at) return 0;
    return sceIoRead(disc.fd, to, bytes) == (int)bytes;
}
#else
#include <stdio.h>
static u32 cd_now(void) { return 0; }
#ifdef __GLIBC__ /* the 32-bit hosts: the 64-bit seek by its own name (the kit opened the file with fopen64) */
int fseeko64(FILE *f, long long at, int whence);
#define CD_SEEK(f, at) fseeko64(f, at, SEEK_SET)
#else
#define CD_SEEK(f, at) fseeko(f, (off_t)(at), SEEK_SET)
#endif
static int cd_pread(void *to, long long at, u32 bytes) {
    FILE *f = (FILE *)disc.fp;
    if (CD_SEEK(f, at) != 0) return 0;
    return fread(to, 1, bytes, f) == bytes;
}
#endif

static int cd_read_bulk(u32 lsn, u32 n, void *buf) {
    static unsigned char *raw;
    long long rel = (long long)lsn - disc.l.base;
    u8 *out = (u8 *)buf;
    u32 i, k;
    if (rel < 0 || rel + n > disc.nsect) return -1; /* past the end: the kit's read answers it */
    if (disc.l.sector == 2048 && disc.l.data_off == 0) {
        kh1_cd_io_calls++;
        return cd_pread(buf, rel * 2048, n * 2048);
    }
    if (!raw && !(raw = (unsigned char *)malloc((size_t)CD_RAW_CHUNK * disc.l.sector))) return -1;
    for (i = 0; i < n; i += k) {
        k = n - i < CD_RAW_CHUNK ? n - i : CD_RAW_CHUNK;
        kh1_cd_io_calls++;
        if (!cd_pread(raw, (rel + i) * disc.l.sector, k * (u32)disc.l.sector)) return 0;
        {
            u32 j;
            for (j = 0; j < k; j++) memcpy(out + (size_t)(i + j) * 2048, raw + (size_t)j * disc.l.sector + disc.l.data_off, 2048);
        }
    }
    return 1;
}

/* cdbulk=2, the check mode: after a whole-request read the same sectors read the kit's way, CD_RAW_CHUNK at a time,
 * and compared; a request that differs is counted and left as the kit read it */
static int cd_check(u32 lsn, u32 n, u8 *buf) {
    static u8 *one;
    u32 i, k;
    int same = 1;
    if (!one && !(one = (u8 *)malloc(CD_RAW_CHUNK * 2048))) return 1;
    for (i = 0; i < n; i += k) {
        k = n - i < CD_RAW_CHUNK ? n - i : CD_RAW_CHUNK;
        if (vpk_disc_read(&disc, (int)(lsn + i), (int)k, one) != 0) return 1; /* (the bulk read's range was inside the image) */
        if (memcmp(one, buf + (size_t)i * 2048, (size_t)k * 2048) != 0) {
            same = 0;
            memcpy(buf + (size_t)i * 2048, one, (size_t)k * 2048);
        }
    }
    return same;
}

/* 2026-11-16 (cdasync, host/null/plat_null.c): PlatCdRead's reads run on a thread of their own on the Vita, so a read
 * and a search (the game thread's) may come at the same time; both go through one lock on the image's file handle.
 * The movie player has its own handle (below) and takes no lock */
#ifdef KH1_VITA
static SceUID cd_lock_id = -1;
static void cd_lock(void) {
    if (cd_lock_id < 0) cd_lock_id = sceKernelCreateMutex("kh1_cd_image", 0, 0, 0); /* (first use: the game thread, at boot) */
    if (cd_lock_id >= 0) sceKernelLockMutex(cd_lock_id, 1, 0);
}
static void cd_unlock(void) {
    if (cd_lock_id >= 0) sceKernelUnlockMutex(cd_lock_id, 1);
}
#else
static void cd_lock(void) {}
static void cd_unlock(void) {}
#endif

static int cd_image_read(u32 lsn, u32 n, void *buf);
/* n sectors from lsn into buf; 0 if any is past the end of the image */
int kh1_cd_image_read(u32 lsn, u32 n, void *buf) {
    int ok;
    cd_lock();
    ok = cd_image_read(lsn, n, buf);
    cd_unlock();
    return ok;
}
static int cd_image_read(u32 lsn, u32 n, void *buf) {
    u32 t0 = cd_now();
    int ok = -1;
    if (kh1_cd_bulk && n > 1 && vpk_disc_is_open(&disc) && !disc.windows) {
        ok = cd_read_bulk(lsn, n, buf);
        if (ok == 0) { /* the file system refused the one read: the kit's way, and say so in the disc line */
            kh1_cd_bulk_failed++;
            ok = -1;
        }
    }
    if (ok < 0) {
        kh1_cd_io_calls += n;
        ok = vpk_disc_read(&disc, (int)lsn, (int)n, buf) == 0;
    } else {
        kh1_cd_bulk_reads++;
        if (kh1_cd_bulk == 2) {
            kh1_cd_checked++;
            if (!cd_check(lsn, n, (u8 *)buf)) kh1_cd_check_bad++;
        }
    }
    kh1_cd_us += cd_now() - t0;
    return ok;
}

/* name as libcdvd takes it: "\DIR\FILE.EXT;1" (a leading '\' or '/', either separator) */
int kh1_cd_image_search(const char *name, u32 *lsn, u32 *size) {
    int ok;
    cd_lock();
    ok = vpk_disc_find(&disc, name, lsn, size) == 0;
    cd_unlock();
    return ok;
}

/* A second reader of the same image for another thread (the movie player, host/vita/movie.c, which streams
 * a movie while the game may read): its own file handle, read through vita-port-kit's two 32-sector
 * windows (a movie's chunks are read in order).  0 if the image is not open or cannot be opened again. */
void *kh1_cd_image_reader_open(void) {
    VpkDisc *d;
    if (!vpk_disc_is_open(&disc)) return 0;
    d = (VpkDisc *)calloc(1, sizeof *d);
    if (!d) return 0;
    if (vpk_disc_open(d, disc_path, &disc.l, 1) != 0) {
        free(d);
        return 0;
    }
    return d;
}

int kh1_cd_image_reader_read(void *r, u32 lsn, u32 n, void *buf) {
    return vpk_disc_read((VpkDisc *)r, (int)lsn, (int)n, buf) == 0;
}

void kh1_cd_image_reader_close(void *r) {
    VpkDisc *d = (VpkDisc *)r;
    int i;
    if (!d) return;
    vpk_disc_close(d);
    for (i = 0; i < 2; i++) free(d->win[i].buf);
    free(d);
}
