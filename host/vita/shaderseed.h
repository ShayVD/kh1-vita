/* shaderseed.h (0.4.7, config shaderseed=, docs/shader-cache-plan.md): the VPK's shader cache seed.  tools/vita/
 * shaderseed.py packs a vitaGL shader cache folder (made on a console, kept outside the repo) as app0:shaders/, with
 * app0:shaders/seed.txt listing it:
 *
 *   kh1-shader-seed 1 <count> <digest>      the set's name: the same line in the cache's seed.txt = already copied
 *   v4/f/23/236F488D0CF40B8D.gxp            one cache path a line (vN: vitaGL's SHADER_CACHE_MAGIC)
 *
 * At boot (vgl_ui.c, after vglInit made the cache's vN folder) each listed file the cache does not have is copied in,
 * so vitaGL reads it (a few ms) instead of compiling its source (~0.3-0.4 s a shader on the Vita).  A file the cache
 * has is never overwritten.  Header only, no Vita calls: tests/host/shaderseed_test.c runs it on the host. */
#ifndef KH1_SHADERSEED_H
#define KH1_SHADERSEED_H
#include <stddef.h>
#include <string.h>

#define KH1_SEED_TAG "kh1-shader-seed 1 "

/* the next line of buf[0..len) from *pos (without its '\n' or '\r'), into out (cap bytes, zero-ended); 0 at the end.
 * A line longer than out is cut (and then fails kh1_seed_path_ok) */
static inline int kh1_seed_next_line(const char *buf, size_t len, size_t *pos, char *out, size_t cap) {
    size_t n = 0;
    if (*pos >= len || !cap)
        return 0;
    while (*pos < len && buf[*pos] != '\n') {
        char c = buf[(*pos)++];
        if (c != '\r' && n + 1 < cap)
            out[n++] = c;
    }
    if (*pos < len)
        (*pos)++; /* the '\n' */
    out[n] = 0;
    return 1;
}

static inline int kh1_seed_hex(char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'); }

/* a cache path vitaGL writes: v<digits>/<v|f>/XX/<16 upper-case hex>.gxp, XX the hash's first two digits */
static inline int kh1_seed_path_ok(const char *p) {
    size_t i = 1;
    const char *h;
    if (p[0] != 'v' || !(p[1] >= '0' && p[1] <= '9'))
        return 0;
    while (p[i] >= '0' && p[i] <= '9')
        i++;
    if (i > 4 || p[i] != '/' || (p[i + 1] != 'v' && p[i + 1] != 'f') || p[i + 2] != '/')
        return 0;
    p += i + 3; /* "XX/<hash>.gxp" */
    if (!kh1_seed_hex(p[0]) || !kh1_seed_hex(p[1]) || p[2] != '/')
        return 0;
    h = p + 3;
    for (i = 0; i < 16; i++)
        if (!kh1_seed_hex(h[i]))
            return 0;
    return h[0] == p[0] && h[1] == p[1] && !strcmp(h + 16, ".gxp");
}

/* 1 when the seed's first line is a set this code reads and the cache's copy (cache, clen; 0 bytes when there is
 * none) starts with the same line: the set was copied by an earlier boot */
static inline int kh1_seed_header_ok(const char *seed, size_t slen) {
    size_t t = sizeof KH1_SEED_TAG - 1;
    return slen > t && !memcmp(seed, KH1_SEED_TAG, t);
}
static inline int kh1_seed_done(const char *seed, size_t slen, const char *cache, size_t clen) {
    size_t n = 0;
    if (!kh1_seed_header_ok(seed, slen))
        return 0;
    while (n < slen && seed[n] != '\n')
        n++;
    return clen >= n && !memcmp(seed, cache, n) && (clen == n || cache[n] == '\n' || cache[n] == '\r');
}
#endif
