/* host/port/moviedec.c on the desktop: a movie file (KINGDOM.IMG's opn.dat ..., from your own disc) to a
 * .y4m of its pictures and a .pcm of its sound (s16le stereo 48 kHz), with the decode's time a picture.
 * MVD_SCALAR=1 uses the C transform where NEON is there.  Nothing it writes may be shared.
 *   python3 -I tools/shift/extract_kingdom.py GAME.iso opn.dat --out /tmp/mv
 *   cc -O2 -Iinclude -Ihost/include -o mvdtest tools/vita/mvdtest.c host/port/moviedec.c
 *   ./mvdtest /tmp/mv/opn.dat out.y4m out.pcm [pictures]
 *   ffplay out.y4m   (or compare with ffmpeg's "ipu" decoder on the same pictures: -lavfi psnr) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "platform/moviedec.h"

extern int kh1_mvd_scalar_idct;

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

int main(int argc, char **argv) {
    FILE *f, *vy, *pa;
    long size;
    u8 *d, *y;
    u32 *offs;
    KH1MvdHeader h;
    int k, n, want, bad = 0;
    double t = 0;
    static s16 pcm[KH1_MVD_SOUND_FRAMES * 2];
    if (argc < 4) {
        fprintf(stderr, "usage: %s movie.dat out.y4m out.pcm [pictures]\n", argv[0]);
        return 2;
    }
    f = fopen(argv[1], "rb");
    if (!f) return perror(argv[1]), 1;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    d = malloc((size_t)size);
    if (fread(d, 1, (size_t)size, f) != (size_t)size) return 1;
    fclose(f);
    if (kh1_mvd_header(d, &h)) return fprintf(stderr, "not a movie\n"), 1;
    offs = (u32 *)(d + 0x30);
    kh1_mvd_scalar_idct = getenv("MVD_SCALAR") != 0;
    want = argc > 4 ? atoi(argv[4]) : h.pictures;
    if (want > h.pictures) want = h.pictures;
    printf("%dx%d, %d pictures\n", h.width, h.height, h.pictures);
    vy = fopen(argv[2], "wb");
    pa = fopen(argv[3], "wb");
    fprintf(vy, "YUV4MPEG2 W%d H%d F30:1 Ip A14:15 C420jpeg\n", h.width, h.height);
    y = malloc((size_t)(h.width * h.height * 3 / 2));
    for (k = 0; k < want; k++) {
        KH1MvdChunk c;
        int s;
        double t0;
        u32 a = h.data + offs[k], b = h.data + offs[k + 1];
        if (kh1_mvd_chunk(d + a, (int)(b - a), &c)) {
            fprintf(stderr, "picture %d: bad chunk\n", k);
            return 1;
        }
        for (s = 0; s < c.nsound; s++)
            if (c.sound_mode[s] != 1) {
                if (kh1_mvd_sound(c.sound[s], c.sound_len[s], c.sound_mode[s], pcm)) fprintf(stderr, "picture %d: bad sound\n", k);
                fwrite(pcm, 4, KH1_MVD_SOUND_FRAMES, pa);
            }
        if (!c.picture) continue;
        t0 = now();
        n = kh1_mvd_picture(c.picture, c.picture_len, h.width, h.height, y, h.width, y + h.width * h.height,
                            y + h.width * h.height * 5 / 4, h.width / 2);
        t += now() - t0;
        if (n) {
            if (bad++ < 5) fprintf(stderr, "picture %d: error %d\n", k, n);
        }
        fputs("FRAME\n", vy);
        fwrite(y, 1, (size_t)(h.width * h.height * 3 / 2), vy);
    }
    fclose(vy);
    fclose(pa);
    printf("%d pictures decoded, %d errors, %.3f ms a picture\n", want, bad, t * 1000 / want);
    return bad != 0;
}
