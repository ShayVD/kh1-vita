/* 2026-12-11 (docs/disc-support.md): host/port/lang.c's disc loader on a made-up disc.  lang.c is built with
 * tests/host/discload/discmap.c as its disc map (two pieces, the second with a pointer slot, one known code hash) and
 * this file stands in for the disc image (kh1_cd_image_search / kh1_cd_image_read) with a made-up SLPS_251.98: the
 * Final Mix layout (one PT_LOAD at 0x00100000), code byte i = i * 7 + 3, then the pieces' bytes.  host/port/ovl.c
 * gives the SHA-256.
 *
 *   1. the known code: both pieces and the defs run copied, the slot keeps the port's pointer, the western path on
 *   2. the slot retargeted into the first piece: followed (32-bit pointers only)
 *   3. one code byte changed: refused, nothing copied; with discany=1 loaded, western by default; western=0 obeyed
 *   4. a slot no piece holds: refused, even with discany=1
 *   5. another layout (the load segment elsewhere): refused
 *   6. no SLPS_251.98 on the disc: refused
 *
 * Build and run (tests/port_selftest.sh, or by hand from the repo root):
 *   cc -std=gnu99 -DKH1_HOST -DKH1_DISCMAP -Iinclude -Ihost/include -Itests/host/discload -o discload \
 *      tests/host/discload_test.c host/port/lang.c host/port/ovl.c (+ -Wl,--unresolved-symbols=ignore-all on Linux,
 *      -Wl,-undefined,dynamic_lookup on macOS: ovl.c's game calls are never made)
 * Not part of the PS2 build. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common.h"
#include "platform/discmap.h"

extern u8 T_P0[16], T_P1[16];
/* host/port/ovl.c's data, unused here (only its SHA-256 is): defined so the link needs no game objects */
u8 D_00F20000[16], kh1_memmap[16];
int kh1_ovl_modules[1], kh1_ovl_module_count, kh1_host_trace, kh1_host_frame;
void kh1_lang_detect(void);
/* ovl.c's KINGDOM.IDX calls (its kh1_host_trace line, never taken here): defined, because a 32-bit PIE that leaves
 * them unresolved gets R_386_NONE in .rel.plt, which ld.so refuses ("unexpected PLT reloc type 0x00", #416) */
s32 func_001200f8(s32 name) { (void)name; return 0; }
void *func_00120190(s32 name) { (void)name; return 0; }

/* the defs_host.c table: one 8-byte block at 0x00272ca0 */
static u8 defs_blk[8];
const KH1DiscRun kh1_disc_defs[] = { {defs_blk, 0x00272ca0u, 8u}, {0, 0, 0} };
const u32 kh1_disc_defs_count = 1;

#define FILE_OFF 0x80u
#define VA 0x00100000u
#define CODE_END 0x00272c70u
#define DATA_END 0x00272cb0u
#define ELF_SIZE (FILE_OFF + DATA_END - VA)
static u8 *elf;
static int have_elf;

int kh1_cd_image_search(const char *name, u32 *lsn, u32 *size) {
    if (!have_elf || strcmp(name, "\\SLPS_251.98;1") != 0) return 0;
    *lsn = 100;
    *size = ELF_SIZE;
    return 1;
}
int kh1_cd_image_read(u32 lsn, u32 n, void *buf) {
    if (lsn != 100 || n * 2048 < ELF_SIZE) return 0;
    memset(buf, 0, n * 2048);
    memcpy(buf, elf, ELF_SIZE);
    return 1;
}

static void put32(u8 *p, u32 v) { p[0] = (u8)v, p[1] = (u8)(v >> 8), p[2] = (u8)(v >> 16), p[3] = (u8)(v >> 24); }
static u8 *at(u32 va) { return elf + FILE_OFF + (va - VA); }

static void make_elf(u32 load_va) {
    u32 i;
    memset(elf, 0, ELF_SIZE);
    memcpy(elf, "\177ELF\001\001\001", 7);
    put32(elf + 24, 0x00100008u);              /* entry */
    put32(elf + 28, 52);                       /* phoff */
    elf[42] = 32, elf[44] = 1;                 /* phentsize, phnum */
    put32(elf + 52, 1);                        /* PT_LOAD */
    put32(elf + 56, FILE_OFF);
    put32(elf + 60, load_va);
    put32(elf + 68, DATA_END - VA);            /* filesz */
    put32(elf + 72, 0x00575018u);              /* memsz */
    for (i = 0; i < CODE_END - VA; i++) elf[FILE_OFF + i] = (u8)(i * 7 + 3);
    for (i = 0; i < 16; i++) at(0x00272c80u)[i] = (u8)(0xA0 + i), at(0x00272c90u)[i] = (u8)(0xB0 + i);
    put32(at(0x00272c94u), 0x00272c80u);       /* P1's slot: the PS2 address of P0 */
    for (i = 0; i < 8; i++) at(0x00272ca0u)[i] = (u8)(0xC0 + i);
}

static u32 built_ptr; /* the slot's value as the port's linker left it */
static void reset_port(void) {
    memset(T_P0, 0, 16), memset(T_P1, 0, 16), memset(defs_blk, 0, 8);
    built_ptr = (u32)(uintptr_t)T_P0;
    memcpy(T_P1 + 4, &built_ptr, 4);
    kh1_disc_any = 0, kh1_disc_western = -1;
}

static int fails;
#define CHECK(c, what) do { if (!(c)) { printf("discload_test: FAIL: %s\n", what); fails++; } } while (0)

static int pieces_loaded(void) {
    u32 i, v;
    for (i = 0; i < 16; i++) {
        if (T_P0[i] != (u8)(0xA0 + i)) return 0;
        if ((i < 4 || i >= 8) && T_P1[i] != (u8)(0xB0 + i)) return 0;
    }
    for (i = 0; i < 8; i++)
        if (defs_blk[i] != (u8)(0xC0 + i)) return 0;
    memcpy(&v, T_P1 + 4, 4);
    return v == built_ptr;
}
static int untouched(void) {
    u32 i;
    for (i = 0; i < 16; i++)
        if (T_P0[i] || ((i < 4 || i >= 8) && T_P1[i])) return 0;
    return 1;
}

int main(void) {
    u32 v;
    elf = malloc(ELF_SIZE);
    have_elf = 1;

    make_elf(VA), reset_port();
    kh1_lang_detect();
    CHECK(!kh1_disc_refused, "1: the known code was refused");
    CHECK(pieces_loaded(), "1: the pieces / defs run were not copied as the disc has them, or the slot changed");
    CHECK(kh1_lang_en == 1 && kh1_disc_ui_pt == 1, "1: the known disc's row (western, ui) not applied");

#if UINTPTR_MAX == 0xffffffffu
    make_elf(VA), reset_port();
    put32(at(0x00272c94u), 0x00272c88u);
    kh1_lang_detect();
    memcpy(&v, T_P1 + 4, 4);
    CHECK(!kh1_disc_refused && v == (u32)(uintptr_t)(T_P0 + 8), "2: a retargeted slot was not followed into P0 + 8");
#else
    (void)v;
    printf("discload_test: 64-bit pointers, case 2 (a retargeted slot) skipped\n");
#endif

    make_elf(VA), reset_port();
    elf[FILE_OFF + 0x1234] ^= 1;
    kh1_lang_detect();
    CHECK(kh1_disc_refused && untouched(), "3: changed code was not refused, or something was copied");
    reset_port();
    kh1_disc_any = 1;
    kh1_lang_detect();
    CHECK(!kh1_disc_refused && pieces_loaded() && kh1_lang_en == 1 && kh1_disc_ui_pt == 0,
          "3: discany=1 did not load the unknown disc with the western path and English menus");
    reset_port();
    kh1_disc_any = 1, kh1_disc_western = 0;
    kh1_lang_detect();
    CHECK(!kh1_disc_refused && kh1_lang_en == 0, "3: western=0 not obeyed");

    make_elf(VA), reset_port();
    put32(at(0x00272c94u), 0x00500000u);
    kh1_disc_any = 1;
    kh1_lang_detect();
    CHECK(kh1_disc_refused && untouched(), "4: a slot no piece holds was not refused");

    make_elf(0x00200000u), reset_port();
    kh1_disc_any = 1;
    kh1_lang_detect();
    CHECK(kh1_disc_refused && untouched(), "5: another layout was not refused");

    have_elf = 0, reset_port();
    kh1_lang_detect();
    CHECK(kh1_disc_refused && kh1_lang_en == 0, "6: a disc without SLPS_251.98 was not refused");

    free(elf);
    printf("discload_test: %s\n", fails ? "FAIL" : "PASS (known code, retarget, unknown code, discany / western, "
                                                   "bad slot, other layout, no ELF)");
    return fails != 0;
}
