/* The disc's whole-request read (host/port/cd_image.c cd_read_bulk, config cdbulk=; docs/di-slow-stretch.md) against
 * the kit's sector-at-a-time read: the same bytes and the same answer for every request, on a 2048-byte image and
 * on a raw mode 1 image with a pregap, past the image's end included; the file-system calls each makes; and the
 * check mode (cdbulk=2) finding them equal.
 *     cdbulk_test WORKDIR */
#include "common.h"

#include <stdio.h>
#include <string.h>

int kh1_cd_image_open(const char *path);
int kh1_cd_image_read(u32 lsn, u32 n, void *buf);
extern int kh1_cd_bulk;
extern u32 kh1_cd_io_calls, kh1_cd_bulk_reads, kh1_cd_checked, kh1_cd_check_bad;
void kh1_lang_detect(void) {}

static int checks, fails;
#define CHECK(name, cond) do { checks++; if (!(cond)) { printf("cdbulk_test: %s\n", name); fails++; } } while (0)

#define NSECT 300
/* sector lba's 2048 data bytes: the volume descriptor at 16, else a pattern of the sector and the offset */
static void data(u32 lba, u8 *d) {
    u32 i;
    for (i = 0; i < 2048; i++) d[i] = (u8)(lba * 7 + i * 13 + (i >> 8) + (lba >> 3));
    if (lba == 16) {
        d[0] = 1;
        memcpy(d + 1, "CD001", 5);
    }
}
static int bcd(int v) { return (v / 10) << 4 | v % 10; }
/* raw: 2352-byte mode 1 sectors, the first one LBA -pregap */
static void write_image(const char *path, int raw, int pregap) {
    static u8 sec[2352];
    FILE *f = fopen(path, "wb");
    int lba;
    for (lba = -pregap; lba < NSECT; lba++) {
        if (raw) {
            int msf = lba + 150;
            memset(sec, 0, sizeof sec);
            memset(sec + 1, 0xff, 10);
            sec[12] = (u8)bcd(msf / 75 / 60);
            sec[13] = (u8)bcd(msf / 75 % 60);
            sec[14] = (u8)bcd(msf % 75);
            sec[15] = 1;
            data((u32)lba, sec + 16);
            fwrite(sec, 1, 2352, f);
        } else {
            data((u32)lba, sec);
            fwrite(sec, 1, 2048, f);
        }
    }
    fclose(f);
}

static u8 a[130 * 2048], b[130 * 2048], want[2048];
static void image(const char *path, const char *what, int raw) {
    static const u32 req[][2] = { { 0, 1 }, { 16, 1 }, { 0, 2 }, { 17, 63 }, { 5, 64 }, { 5, 65 }, { 100, 129 }, { 171, 129 },
                                  { 299, 1 }, { 298, 2 }, { 298, 3 }, { 250, 64 }, { 300, 1 }, { 300, 4 }, { 4000, 2 } };
    char name[96];
    u32 i, k, calls0, bulk0;
    CHECK(what, kh1_cd_image_open(path));
    for (i = 0; i < sizeof req / sizeof req[0]; i++) {
        int ra, rb, in = req[i][0] + req[i][1] <= NSECT;
        memset(a, 0xa5, sizeof a);
        memset(b, 0xa5, sizeof b);
        kh1_cd_bulk = 0;
        calls0 = kh1_cd_io_calls;
        ra = kh1_cd_image_read(req[i][0], req[i][1], a);
        sprintf(name, "%s: lsn %u, %u sectors: the kit's read makes a call a sector", what, req[i][0], req[i][1]);
        CHECK(name, kh1_cd_io_calls - calls0 == req[i][1]);
        kh1_cd_bulk = 1;
        calls0 = kh1_cd_io_calls;
        bulk0 = kh1_cd_bulk_reads;
        rb = kh1_cd_image_read(req[i][0], req[i][1], b);
        sprintf(name, "%s: lsn %u, %u sectors: the same answer", what, req[i][0], req[i][1]);
        CHECK(name, ra == rb && ra == in);
        sprintf(name, "%s: lsn %u, %u sectors: the same bytes", what, req[i][0], req[i][1]);
        CHECK(name, memcmp(a, b, sizeof a) == 0);
        if (in) {
            int same = 1;
            for (k = 0; k < req[i][1]; k++) {
                data(req[i][0] + k, want);
                if (memcmp(b + k * 2048, want, 2048) != 0) same = 0;
            }
            sprintf(name, "%s: lsn %u, %u sectors: the image's bytes", what, req[i][0], req[i][1]);
            CHECK(name, same);
            {
                u32 chk0 = kh1_cd_checked;
                kh1_cd_bulk = 2;
                memset(b, 0x5a, sizeof b);
                rb = kh1_cd_image_read(req[i][0], req[i][1], b);
                sprintf(name, "%s: lsn %u, %u sectors: check mode compares and finds the same", what, req[i][0], req[i][1]);
                CHECK(name, rb == 1 && memcmp(a, b, req[i][1] * 2048) == 0 && kh1_cd_check_bad == 0 &&
                            kh1_cd_checked - chk0 == (req[i][1] > 1));
                kh1_cd_bulk = 1;
                calls0 = kh1_cd_io_calls;
                bulk0 = kh1_cd_bulk_reads;
                rb = kh1_cd_image_read(req[i][0], req[i][1], b);
            }
            if (req[i][1] > 1) {
                sprintf(name, "%s: lsn %u, %u sectors: one call (a raw image: one a 64 sectors)", what, req[i][0], req[i][1]);
                CHECK(name, kh1_cd_bulk_reads == bulk0 + 1 && kh1_cd_io_calls - calls0 == (raw ? (req[i][1] + 63) / 64 : 1));
            }
        } else {
            sprintf(name, "%s: lsn %u, %u sectors: past the end goes the kit's way", what, req[i][0], req[i][1]);
            CHECK(name, kh1_cd_bulk_reads == bulk0);
        }
    }
}

int main(int argc, char **argv) {
    char path[512];
    if (argc < 2) return 2;
    sprintf(path, "%s/cdbulk.iso", argv[1]);
    write_image(path, 0, 0);
    image(path, "iso", 0);
    sprintf(path, "%s/cdbulk.bin", argv[1]);
    write_image(path, 1, 150);
    image(path, "raw", 1);
    printf("cdbulk_test: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
