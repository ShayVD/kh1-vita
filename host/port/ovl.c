/* The native overlays (include/platform/ovl.h, docs/native-overlays.md): the port links
 * an overlay's decompiled C (ovl/NAME/, built by tools/host/ovlnative.py into kh1_ovl_modules)
 * instead of running its MIPS bytes.  The game's loader still reads the file into the overlay
 * area, so the C finds its data (strings, tables, the variables past the file) where the PS2
 * code did; PlatOvlLoaded checks the bytes are the pinned file (ovl/overlays.tsv) and rewrites
 * the data's pointers into the overlay (ovl/NAME/relocs.tsv) to native ones.  Not part of the
 * PS2 build. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common.h"
#include "platform/ovl.h"
#include "platform/ovlcode.h"

extern u8 D_00F20000[];
extern u8 kh1_memmap[];
#define KH1_MEM_BASE 0x6A0000u

static const KH1OvlModule *current;

/* SHA-256 (FIPS 180-4), for the pin check (and lang.c's check of the disc's ELF) */
static const u32 K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
static void sha_block(u32 h[8], const u8 *p) {
    u32 w[64], a, b, c, d, e, f, g, k, t1, t2;
    int i;
    for (i = 0; i < 16; i++) w[i] = (u32)p[4 * i] << 24 | (u32)p[4 * i + 1] << 16 | (u32)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (; i < 64; i++)
        w[i] = (ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10)) + w[i - 7] +
               (ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3)) + w[i - 16];
    a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], k = h[7];
    for (i = 0; i < 64; i++) {
        t1 = k + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        k = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + t2;
    }
    h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e, h[5] += f, h[6] += g, h[7] += k;
}
void kh1_sha256_hex(const u8 *p, u32 n, char out[65]) {
    u32 h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    u8 last[128];
    u32 i, rest = n % 64, tail;
    for (i = 0; i + 64 <= n; i += 64) sha_block(h, p + i);
    memset(last, 0, sizeof last);
    memcpy(last, p + i, rest);
    last[rest] = 0x80;
    tail = rest < 56 ? 64 : 128;
    for (i = 0; i < 4; i++) last[tail - 1 - i] = (u8)((u64)n * 8 >> (8 * i));
    last[tail - 5] = (u8)(n >> 29);
    sha_block(h, last);
    if (tail == 128) sha_block(h, last + 64);
    for (i = 0; i < 8; i++) sprintf(out + 8 * i, "%08x", (unsigned)h[i]);
}

static int same_name(const char *a, const char *b) {
    for (; *a && *b; a++, b++)
        if ((*a | 0x20) != (*b | 0x20)) return 0;
    return *a == *b;
}

/* session 137v: every load the queue finishes (src/io/discfile.c func_00120678), with KH1_HOST_TRACE: its
 * size, and whether KINGDOM.IDX holds its name (func_00120190, by the name's hash func_001200f8) */
extern int kh1_host_trace;
s32 func_001200f8(s32);
void *func_00120190(s32);

/* 2026-12-11 (docs/disc-support.md): a file no pin names, whose size is the pinned one's and whose code hashes to
 * tools/vita/ovlcode.tsv's (a fan patch that changed only the data after the code) runs the native C too.  Every
 * relocs.tsv word is checked first: a function's must be the original address; a data pointer the patch retargeted
 * is followed when it stays in the file.  Any other word leaves the native C off.  kh1_ovl_codes is weak: a build
 * without native overlays has no modules.c */
extern const KH1OvlCode kh1_ovl_codes[] __attribute__((weak));
extern const int kh1_ovl_code_count __attribute__((weak));
static int ovl_by_code(const char *name, s32 size) {
    int i, k;
    char hex[65];
    const KH1OvlModule *m = 0;
    const KH1OvlCode *c = 0;
    u32 moved = 0;
    if (!&kh1_ovl_code_count) return 0;
    for (i = 0; i < kh1_ovl_code_count && !c; i++)
        if (same_name(name, kh1_ovl_codes[i].file) && (u32)size == kh1_ovl_codes[i].size) c = &kh1_ovl_codes[i];
    for (i = 0; i < kh1_ovl_module_count && !m; i++)
        if (same_name(name, kh1_ovl_modules[i].file) && (u32)size == kh1_ovl_modules[i].size) m = &kh1_ovl_modules[i];
    if (!c || !m || c->code_end > (u32)size) return 0;
    kh1_sha256_hex(D_00F20000, c->code_end, hex);
    if (strcmp(hex, c->code_sha256) != 0) {
        printf("kh1-ovl: %s: its code (sha256 %.12s...) is not the native C's: native C off\n", name, hex);
        return 1;
    }
    for (k = 0; k < 2; k++)
        for (i = 0; i < m->nfix; i++) {
            const KH1OvlFix *f = &m->fix[i];
            u32 w, v;
            memcpy(&w, kh1_memmap + f->at - KH1_MEM_BASE, 4);
            if (w != f->target && (f->func || w < 0x00F20000u || w >= 0x00F20000u + (u32)size)) {
                printf("kh1-ovl: %s: its code is the native C's, but the word at 0x%08X is 0x%08X, not 0x%08X: "
                       "native C off\n", name, (unsigned)f->at, (unsigned)w, (unsigned)f->target);
                return 1;
            }
            if (!k) continue;
            moved += w != f->target;
            v = f->func ? (u32)(unsigned long)f->func : (u32)(unsigned long)(kh1_memmap + w - KH1_MEM_BASE);
            memcpy(kh1_memmap + f->at - KH1_MEM_BASE, &v, 4);
        }
    current = m;
    printf("kh1-ovl: %s loaded: native C by its code (another disc's file; %d pointers fixed up, %u retargeted)\n",
           name, m->nfix, (unsigned)moved);
    return 1;
}

void PlatOvlLoaded(const char *name, void *buf, s32 size) {
    int i;
    char hex[65];
    if (kh1_host_trace) {
        const u32 *e = (const u32 *)func_00120190((s32)(unsigned long)name);
        printf("kh1-host: loaded %s: %d bytes at %p (hash 0x%08x, %s)\n", name, (int)size, buf,
               (unsigned)func_001200f8((s32)(unsigned long)name), e ? "in the index" : "NOT in the index");
        if (e) printf("kh1-host:   index entry %08x %08x %08x %08x\n", e[0], e[1], e[2], e[3]);
    }
    if (buf != (void *)D_00F20000) return;
    current = 0;
    hex[0] = 0;
    for (i = 0; i < kh1_ovl_module_count; i++) {
        const KH1OvlModule *m = &kh1_ovl_modules[i];
        int k, named = 0;
        if (!same_name(name, m->file)) continue;
        /* session 142: an overlay can have more than one pinned file (ovl/NAME/pins.tsv: the English
         * patch's wm.x), one module row each */
        if ((u32)size != m->size) continue;
        if (!hex[0]) kh1_sha256_hex(D_00F20000, (u32)size, hex);
        if (strcmp(hex, m->sha256) != 0) continue;
        for (k = 0; k < i; k++)
            if (same_name(name, kh1_ovl_modules[k].file)) named++;
        for (i = 0; i < m->nfix; i++) {
            const KH1OvlFix *f = &m->fix[i];
            u32 v = f->func ? (u32)(unsigned long)f->func : (u32)(unsigned long)(kh1_memmap + f->target - KH1_MEM_BASE);
            memcpy(kh1_memmap + f->at - KH1_MEM_BASE, &v, 4);
        }
        current = m;
        printf("kh1-ovl: %s loaded: native C (%d pointers fixed up%s)\n", name, m->nfix,
               named ? "; another pinned file of it" : "");
        return;
    }
    if (ovl_by_code(name, size)) return;
    for (i = 0; i < kh1_ovl_module_count; i++)
        if (same_name(name, kh1_ovl_modules[i].file)) {
            if (!hex[0]) kh1_sha256_hex(D_00F20000, (u32)size, hex);
            printf("kh1-ovl: %s (%d bytes, sha256 %.12s...) is not a pinned file: its native C stays off\n", name,
                   (int)size, hex);
            return;
        }
    i = (int)strlen(name);
    if (i > 2 && name[i - 2] == '.' && (name[i - 1] | 0x20) == 'x') /* session 136: music also loads here */
        printf("kh1-ovl: %s loaded (%d bytes): no native C\n", name, (int)size);
}

/* KH1_HOST_TRACE >= 1 (2026-11-06): a line whenever the overlay entry's call or answer changes, so a run
 * shows a summon's states (xs_*.x: 0 start, 1 still running?, 2 end) without a line every frame */
extern int kh1_host_trace;
unsigned long kh1_host_frame(void);
int PlatOvlCall(int cmd, int arg, int *ret) {
    static const void *lm;
    static int lc = -1, lr;
    if (!current) return 0;
    *ret = current->entry(cmd, arg);
#ifndef KH1_VITA /* the Vita's main.c logs its entry calls itself */
    if (kh1_host_trace >= 1 && (lm != current || lc != cmd || lr != *ret)) {
        printf("kh1-ovl: frame %lu: %s entry (%d, 0x%x) returned %d\n", kh1_host_frame(), current->file, cmd,
               (unsigned)arg, *ret);
        lm = current;
        lc = cmd;
        lr = *ret;
    }
#endif
    return 1;
}

const char *PlatOvlCurrent(void) { return current ? current->file : 0; }

/* include/platform/ovlsdk.h: func_0024e640(stack, size, fn, arg) runs fn(arg) on a stack of its
 * own; a port's thread already has one */
void PlatCallOnStack(void *stack, int size, void (*fn)(void *), void *arg) {
    (void)stack;
    (void)size;
    fn(arg);
}

/* 2026-12-11 (docs/ard-align.md): include/platform/ovl.h PlatArdAlign.  A user's English-patched disc (v0.3.0 EN, the
 * Olympus Coliseum's third barrel trial) has the room table of he02.ard's area 2 at +0x12492e: the patch's tool packed
 * the blocks after a resized text without their alignment.  func_00132790's ldrd of the table's offsets then took a
 * data abort on the Vita (an lw there is an address error on a real PS2; PCSX2 lets it through).  The block is copied
 * to an aligned buffer kept for its object list (`key`), grown as needed and reused at the next room; the room's
 * entries are then parsed and written there, as the game did in the file.  Retail files keep every block at 0x80:
 * nothing is copied for them.  ardalign=0 (config.txt) / KH1_HOST_ARDALIGN=0: the block as it is (the crash) */
int kh1_ardalign = 1;
unsigned int kh1_ardalign_copies;
#define ARD_SLOTS 16
void *PlatArdAlign(void *p, s32 size, const void *key) {
    static struct { const void *key; u8 *raw, *al; s32 cap; } slot[ARD_SLOTS];
    int i;
#ifndef KH1_VITA
    static int env;
    if (!env) {
        const char *e = getenv("KH1_HOST_ARDALIGN");
        env = 1;
        if (e) kh1_ardalign = atoi(e);
    }
#endif
    if (!kh1_ardalign || !((unsigned long)p & 15) || size <= 0) return p;
    for (i = 0; i < ARD_SLOTS && slot[i].key && slot[i].key != key; i++) {}
    if (i == ARD_SLOTS) {
        /* 2026-12-11 (docs/disc-support.md): more object lists at once than slots (4 before, which then gave back the
         * unaligned block: the data abort).  A copy of its own, kept: a little memory each time instead of the crash */
        u8 *raw = malloc((size_t)size + 64), *al;
        if (!raw) return p;
        al = (u8 *)(((unsigned long)raw + 63) & ~63ul);
        memmove(al, p, (size_t)size);
        kh1_ardalign_copies++;
        printf("kh1-host: ardalign: more than %d object lists with an unaligned block: a kept copy (%d bytes, #%u)\n",
               ARD_SLOTS, (int)size, kh1_ardalign_copies);
        return al;
    }
    slot[i].key = key;
    if (size > slot[i].cap) {
        u8 *raw = malloc((size_t)size + 64);
        if (!raw) return p;
        free(slot[i].raw);
        slot[i].raw = raw;
        slot[i].al = (u8 *)(((unsigned long)raw + 63) & ~63ul);
        slot[i].cap = size;
    }
    memmove(slot[i].al, p, (size_t)size);
    kh1_ardalign_copies++;
    if (kh1_ardalign_copies <= 16)
        printf("kh1-host: ardalign: an area set's block at %p (%d bytes) is not 16-byte aligned: parsed from an "
               "aligned copy (#%u)\n", p, (int)size, kh1_ardalign_copies);
    return slot[i].al;
}
