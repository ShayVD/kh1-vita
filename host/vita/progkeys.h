/* progkeys.h (#152, config progwarm=): the file of the GPU programs the port has built (vitagl.c program_of), so the
 * next start builds them before the game's first frame instead of on their first draw.  Header only, no Vita calls:
 * tests/host/progkeys_test.c runs it on the host.
 *
 * The file (ux0:data/kh1/progkeys.bin), little-endian:
 *   u32 magic 'KH1P', u16 version 1, u16 key_size (sizeof (KH1ShaderKey)), u16 variants (KH1_VERT_VARIANTS),
 *   u16 count, u32 checksum (FNV-1a over the records)
 *   count records of key_size bytes of the fragment shader's key (its fast form already chosen) and one byte of the
 *   vertex variant, each padded to 4 bytes.
 * A file of another key size or variant count (the key's struct changed) or with a wrong checksum (a write cut off)
 * is ignored as a whole: the list then starts again from the programs drawn. */
#ifndef KH1_PROGKEYS_H
#define KH1_PROGKEYS_H
#include <stdint.h>
#include <string.h>

#define KH1_PROGKEYS_MAGIC 0x5031484Bu /* "KH1P" */
#define KH1_PROGKEYS_VERSION 1u
#define KH1_PROGKEYS_HEADER 16u

static inline uint32_t kh1_progkeys_rec(uint32_t key_size) { return (key_size + 1u + 3u) & ~3u; }
static inline uint32_t kh1_progkeys_bytes(uint32_t n, uint32_t key_size) {
    return KH1_PROGKEYS_HEADER + n * kh1_progkeys_rec(key_size);
}
static inline uint32_t kh1_progkeys_sum(const uint8_t *p, uint32_t len) {
    uint32_t h = 2166136261u, i;
    for (i = 0; i < len; i++)
        h = (h ^ p[i]) * 16777619u;
    return h;
}
static inline void kh1_progkeys_put16(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static inline void kh1_progkeys_put32(uint8_t *p, uint32_t v) {
    kh1_progkeys_put16(p, v);
    kh1_progkeys_put16(p + 2, v >> 16);
}
static inline uint32_t kh1_progkeys_get16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static inline uint32_t kh1_progkeys_get32(const uint8_t *p) {
    return kh1_progkeys_get16(p) | kh1_progkeys_get16(p + 2) << 16;
}
/* the record i of a list in memory (records only, no header) */
static inline uint8_t *kh1_progkeys_at(uint8_t *recs, uint32_t i, uint32_t key_size) {
    return recs + i * kh1_progkeys_rec(key_size);
}
/* one record into a list in memory (padding zeroed, so a list's bytes depend only on its keys) */
static inline void kh1_progkeys_set(uint8_t *recs, uint32_t i, const void *key, uint32_t key_size, uint32_t vi) {
    uint8_t *r = kh1_progkeys_at(recs, i, key_size);
    memset(r, 0, kh1_progkeys_rec(key_size));
    memcpy(r, key, key_size);
    r[key_size] = (uint8_t)vi;
}
/* the file's bytes for n records; 0 when cap is too small */
static inline uint32_t kh1_progkeys_write(uint8_t *out, uint32_t cap, const uint8_t *recs, uint32_t n,
                                          uint32_t key_size, uint32_t variants) {
    uint32_t body = n * kh1_progkeys_rec(key_size);
    if (n > 0xffffu || key_size > 0xffffu || variants > 0xffffu || cap < KH1_PROGKEYS_HEADER + body)
        return 0;
    memcpy(out + KH1_PROGKEYS_HEADER, recs, body);
    kh1_progkeys_put32(out, KH1_PROGKEYS_MAGIC);
    kh1_progkeys_put16(out + 4, KH1_PROGKEYS_VERSION);
    kh1_progkeys_put16(out + 6, key_size);
    kh1_progkeys_put16(out + 8, variants);
    kh1_progkeys_put16(out + 10, n);
    kh1_progkeys_put32(out + 12, kh1_progkeys_sum(out + KH1_PROGKEYS_HEADER, body));
    return KH1_PROGKEYS_HEADER + body;
}
/* a file's records into recs (up to max); the count, or -1 when the file is not one this build can use (another
 * magic, version, key size or variant count, cut short, a wrong checksum, a vertex variant out of range) */
static inline int kh1_progkeys_read(const uint8_t *in, uint32_t len, uint32_t key_size, uint32_t variants,
                                    uint8_t *recs, uint32_t max) {
    uint32_t n, body, i, rs = kh1_progkeys_rec(key_size);
    if (len < KH1_PROGKEYS_HEADER || kh1_progkeys_get32(in) != KH1_PROGKEYS_MAGIC ||
        kh1_progkeys_get16(in + 4) != KH1_PROGKEYS_VERSION || kh1_progkeys_get16(in + 6) != key_size ||
        kh1_progkeys_get16(in + 8) != variants)
        return -1;
    n = kh1_progkeys_get16(in + 10);
    body = n * rs;
    if (len < KH1_PROGKEYS_HEADER + body ||
        kh1_progkeys_get32(in + 12) != kh1_progkeys_sum(in + KH1_PROGKEYS_HEADER, body))
        return -1;
    for (i = 0; i < n; i++)
        if (in[KH1_PROGKEYS_HEADER + i * rs + key_size] >= variants)
            return -1;
    if (n > max)
        n = max;
    memmove(recs, in + KH1_PROGKEYS_HEADER, n * rs); /* (recs may be in itself) */
    return (int)n;
}
#endif
