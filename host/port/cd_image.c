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
static char disc_path[256];

int kh1_cd_image_open(const char *path) {
    if (vpk_disc_open_any(&disc, path, 0) != 0) return 0;
    strncpy(disc_path, path, sizeof disc_path - 1);
    kh1_lang_detect(); /* lang.c: the English patch's disc */
    return 1;
}

int kh1_cd_image_is_open(void) { return vpk_disc_is_open(&disc); }

/* n sectors from lsn into buf; 0 if any is past the end of the image */
int kh1_cd_image_read(u32 lsn, u32 n, void *buf) { return vpk_disc_read(&disc, (int)lsn, (int)n, buf) == 0; }

/* name as libcdvd takes it: "\DIR\FILE.EXT;1" (a leading '\' or '/', either separator) */
int kh1_cd_image_search(const char *name, u32 *lsn, u32 *size) { return vpk_disc_find(&disc, name, lsn, size) == 0; }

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
