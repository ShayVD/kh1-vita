/* The disc's own data (docs/disc-support.md): one build for every supported Kingdom Hearts Final Mix disc.
 *
 * At the disc image's open (kh1_cd_image_open, cd_image.c), before the game's main runs, the disc's SLPS_251.98 is
 * read and recognised: its layout (one PT_LOAD at 0x00100000 holding every data piece), then its SHA-256 or that of
 * its code bytes (0x00100000-0x00272c70) against tools/vita/discs.tsv (out/gen/discmap.c).  A recognised disc's data
 * pieces (src/data/data_*.s, by symbol: each piece's PS2 address is its name) and defs_host.c's blocks are copied from that
 * ELF into the port; a piece's `.word` slots keep the port's relocated pointers when the disc's word is the PS2
 * address they name, and follow the disc into another piece when the patch retargeted one.  The Vita build holds
 * zeros there (tools/vita/build.py), so the VPK carries no bytes of any disc's ELF.
 *
 * The disc's row also says whether the western-font C path runs (kh1_lang_en, include/lang.h KH1_EN: the fan
 * patches) and the language of the port's own menus.  A disc no row names (another patch that changed the code, a
 * different layout) is refused: host/vita/main.c shows the "disc not supported" screen.  config discany=1 loads it
 * anyway when the layout matches (western= forces the font path, default western); a slot no piece can take is
 * refused even then.  Not part of the PS2 build. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common.h"
#include "platform/discmap.h"
#ifdef KH1_DISCMAP
#include "discmap.c" /* out/gen: tools/vita/discmap.py */
#endif
#ifdef KH1_VITA
#include <psp2/kernel/processmgr.h>
static u32 now_us(void) { return (u32)sceKernelGetProcessTimeWide(); }
#else
static u32 now_us(void) { return 0; }
#endif

int kh1_lang_en;
int kh1_disc_any;
int kh1_disc_western = -1;
int kh1_disc_ui;
int kh1_disc_refused;
char kh1_disc_why[160];

/* out/host/defs_host.c (tools/host/census.py host_defs): its blocks inside the ELF's file; absent when no D_ name
 * needs one */
extern const KH1DiscRun kh1_disc_defs[] __attribute__((weak));
extern const u32 kh1_disc_defs_count __attribute__((weak));

int kh1_cd_image_search(const char *name, u32 *lsn, u32 *size);
int kh1_cd_image_read(u32 lsn, u32 n, void *buf);
void kh1_sha256_hex(const u8 *p, u32 n, char out[65]);

#define ELF_MAX (16u << 20)

static u32 rd32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }

static void hex_of(const u8 sha[32], char out[65]) {
    int i;
    for (i = 0; i < 32; i++) sprintf(out + 2 * i, "%02x", sha[i]);
}

static void refuse(const char *why) {
    kh1_disc_refused = 1;
    snprintf(kh1_disc_why, sizeof kh1_disc_why, "%s", why);
    printf("kh1-disc: %s\n", why);
}

#ifdef KH1_DISCMAP
/* the piece holding PS2 address a, or -1 (kh1_disc_pieces[] is in address order) */
static int piece_at(u32 a) {
    int lo = 0, hi = (int)kh1_disc_piece_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        const KH1DiscPiece *p = &kh1_disc_pieces[mid];
        if (a < p->vaddr) hi = mid - 1;
        else if (a >= p->vaddr + p->size) lo = mid + 1;
        else return mid;
    }
    return -1;
}

/* the pointer the port's PS2 address a stands for in slot form (a piece's own symbol plus the offset) */
static u32 port_addr(u32 a) {
    int k = piece_at(a);
    return (u32)(unsigned long)(kh1_disc_pieces[k].dst + (a - kh1_disc_pieces[k].vaddr));
}
#endif

void kh1_lang_detect(void) {
    u32 lsn, size, i, j, phoff, phn, phsz, off = 0, va = 0, fs = 0, loads = 0, t0 = now_us();
    u32 copied = 0, moved = 0, unresolved = 0, missing = 0;
    char hex[65], code[65], want[65];
    const KH1DiscKnown *by_elf = 0, *by_code = 0, *known;
    u8 *elf;
#ifndef KH1_VITA
    if (getenv("KH1_HOST_DISCANY")) kh1_disc_any = atoi(getenv("KH1_HOST_DISCANY")); /* config discany= */
    if (getenv("KH1_HOST_WESTERN")) kh1_disc_western = atoi(getenv("KH1_HOST_WESTERN")); /* config western= */
#endif
    kh1_lang_en = 0;
    kh1_disc_ui = KH1_UI_EN;
    kh1_disc_refused = 0;
    kh1_disc_why[0] = 0;
    if (!kh1_cd_image_search("\\SLPS_251.98;1", &lsn, &size) || size < 0x100 || size > ELF_MAX) {
        refuse("no SLPS_251.98 on the disc image: not a Kingdom Hearts Final Mix disc");
        return;
    }
    elf = malloc((size + 2047) & ~2047u);
    if (!elf || !kh1_cd_image_read(lsn, (size + 2047) / 2048, elf)) {
        free(elf);
        refuse("the disc's SLPS_251.98 could not be read");
        return;
    }
    kh1_sha256_hex(elf, size, hex);
    /* the layout: a little-endian ELF32 with one PT_LOAD at the code's start that holds the code and the pieces */
    if (memcmp(elf, "\177ELF\001\001", 6) == 0) {
        phoff = rd32(elf + 28);
        phsz = (u32)elf[42] | (u32)elf[43] << 8;
        phn = (u32)elf[44] | (u32)elf[45] << 8;
        for (i = 0; i < phn && phoff + (i + 1) * phsz <= size && phsz >= 32; i++) {
            const u8 *ph = elf + phoff + i * phsz;
            if (rd32(ph) != 1) continue;
            loads++;
            off = rd32(ph + 4), va = rd32(ph + 8), fs = rd32(ph + 16);
        }
    }
#ifdef KH1_DISCMAP
    if (loads != 1 || va != kh1_disc_code_start || off > size || fs > size - off || va + fs < kh1_disc_code_end) {
        free(elf);
        printf("kh1-disc: SLPS_251.98 sha256 %s, %u bytes, %u load segments at 0x%x\n", hex, (unsigned)size,
               (unsigned)loads, (unsigned)va);
        refuse("this disc's SLPS_251.98 does not have the Final Mix layout: disc not supported");
        return;
    }
    kh1_sha256_hex(elf + off + (kh1_disc_code_start - va), kh1_disc_code_end - kh1_disc_code_start, code);
    for (i = 0; i < kh1_disc_known_count; i++) {
        hex_of(kh1_disc_known[i].sha, want);
        if (!kh1_disc_known[i].code && !by_elf && strcmp(want, hex) == 0) by_elf = &kh1_disc_known[i];
        if (kh1_disc_known[i].code && !by_code && strcmp(want, code) == 0) by_code = &kh1_disc_known[i];
    }
    known = by_elf ? by_elf : by_code;
    printf("kh1-disc: SLPS_251.98 sha256 %s, code sha256 %s: %s%s\n", hex, code,
           known ? known->name : "not a disc this build knows",
           by_elf && by_code ? " (and its code)" : by_code ? " (by its code)" : "");
    if (!known && !kh1_disc_any) {
        free(elf);
        refuse("this disc's code is not one this build knows: disc not supported (config discany=1 tries it)");
        return;
    }
    /* the slots first: nothing is copied from a disc whose pointers cannot all be placed */
    for (i = 0; i < kh1_disc_piece_count; i++) {
        const KH1DiscPiece *p = &kh1_disc_pieces[i];
        if (p->vaddr + p->size > va + fs) {
            missing++;
            continue;
        }
        for (j = 0; j < p->nslot; j++) {
            const KH1DiscSlot *s = &kh1_disc_slots[p->slot + j];
            u32 v = rd32(elf + off + (p->vaddr - va) + s->off);
            if (v == s->ps2) continue;
            if (piece_at(v) >= 0) moved++;
            else unresolved++;
        }
    }
    if (missing || unresolved) {
        char why[160];
        free(elf);
        snprintf(why, sizeof why, "%u data pieces past the ELF's end, %u pointers no piece holds: disc not supported",
                 (unsigned)missing, (unsigned)unresolved);
        refuse(why);
        return;
    }
    for (i = 0; i < kh1_disc_piece_count; i++) {
        const KH1DiscPiece *p = &kh1_disc_pieces[i];
        const u8 *from = elf + off + (p->vaddr - va);
        u32 at = 0;
        for (j = 0; j <= p->nslot; j++) {
            const KH1DiscSlot *s = j < p->nslot ? &kh1_disc_slots[p->slot + j] : 0;
            u32 end = s ? s->off : p->size;
            if (end > at) memcpy(p->dst + at, from + at, end - at);
            if (s) {
                u32 v = rd32(from + s->off);
                if (v != s->ps2) {
                    u32 q = port_addr(v);
                    memcpy(p->dst + s->off, &q, 4);
                }
                at = s->off + 4;
            }
        }
        copied += p->size;
    }
    if (&kh1_disc_defs_count)
        for (i = 0; i < kh1_disc_defs_count; i++) {
            const KH1DiscRun *r = &kh1_disc_defs[i];
            u32 n = r->vaddr >= va + fs ? 0 : r->vaddr + r->size > va + fs ? va + fs - r->vaddr : r->size;
            if (r->vaddr < va || !n) continue;
            memcpy(r->dst, elf + off + (r->vaddr - va), n);
            copied += n;
        }
    kh1_lang_en = kh1_disc_western >= 0 ? kh1_disc_western != 0 : known ? known->western : 1;
    kh1_disc_ui = known ? known->ui : KH1_UI_EN;
    printf("kh1-disc: %u data pieces and %u blocks loaded from the disc (%u bytes, %u pointers retargeted) in %u us; "
           "%s font path%s\n", (unsigned)kh1_disc_piece_count, &kh1_disc_defs_count ? (unsigned)kh1_disc_defs_count : 0u,
           (unsigned)copied, (unsigned)moved, (unsigned)(now_us() - t0), kh1_lang_en ? "western" : "Japanese",
           known ? "" : " (discany=1: an unknown disc)");
#else
    (void)loads, (void)off, (void)va, (void)fs, (void)code, (void)want, (void)by_elf, (void)by_code, (void)known;
    (void)copied, (void)moved, (void)unresolved, (void)missing, (void)t0, (void)j, (void)hex_of, (void)rd32;
    printf("kh1-disc: SLPS_251.98 sha256 %s: built without the disc map, the build's own data stays\n", hex);
#endif
    free(elf);
}
