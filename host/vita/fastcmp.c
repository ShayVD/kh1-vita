/*
 * 0.4.9 (config fastcmp=; docs/tenkaichi3-comparison.md item 3): memcmp 16 bytes a pass.
 *
 * VitaSDK's memcmp is newlib's small one: a word at a time with a loop's bookkeeping per word.  The Tenkaichi 3 Vita
 * port measured it at 6% of its drawing thread (state, matrix and constant compares); this port compares states, keys,
 * palettes (palcache.c `same`, 1 KiB a 256-colour palette) and vitaGL compares its own, all through memcmp.  The link
 * puts this in front of every memcmp call of the program, vitaGL's included (tools/vita/build.py: --wrap=memcmp).
 *
 * The result is newlib's to the bit: 0 when equal, else the difference of the first differing bytes as unsigned
 * chars.  Two pointers at the same offset from a word go 16 bytes a pass after a byte-wise lead-in; a pass that
 * differs is finished byte by byte.  Pointers at different offsets go byte by byte, as newlib's do.
 * fastcmp=0 calls newlib's (the switch costs one load per call).  tests/host/fastcmp_test.c checks it against the
 * host's memcmp.
 */
#include <stddef.h>
#include <stdint.h>

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O2", "no-tree-vectorize", "no-unroll-loops") /* (vectorized, the byte loop saves d8-d15) */
#endif

typedef uint32_t __attribute__((may_alias)) kh1_cmp_word;

int kh1_vita_fastcmp = 1;
int __real_memcmp(const void *a, const void *b, size_t n);

int kh1_fastcmp(const void *a, const void *b, size_t n) {
    const uint8_t *p = (const uint8_t *)a, *q = (const uint8_t *)b;
    if (n >= 8 && !(((uintptr_t)p ^ (uintptr_t)q) & 3)) {
        for (; (uintptr_t)p & 3; p++, q++, n--)
            if (*p != *q) return (int)*p - (int)*q;
        for (; n >= 16; p += 16, q += 16, n -= 16) {
            const kh1_cmp_word *x = (const kh1_cmp_word *)(const void *)p, *y = (const kh1_cmp_word *)(const void *)q;
            if ((x[0] ^ y[0]) | (x[1] ^ y[1]) | (x[2] ^ y[2]) | (x[3] ^ y[3])) break;
        }
        for (; n >= 4 && *(const kh1_cmp_word *)(const void *)p == *(const kh1_cmp_word *)(const void *)q; p += 4, q += 4)
            n -= 4;
    }
    for (; n; n--, p++, q++)
        if (*p != *q) return (int)*p - (int)*q;
    return 0;
}

#ifndef KH1_FASTCMP_TEST
int __wrap_memcmp(const void *a, const void *b, size_t n) {
    return kh1_vita_fastcmp ? kh1_fastcmp(a, b, n) : __real_memcmp(a, b, n);
}
#endif
