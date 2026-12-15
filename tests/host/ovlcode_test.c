/* 2026-12-11 (docs/disc-support.md): host/port/ovl.c PlatOvlLoaded on an overlay file no pin names, by its code hash
 * (tools/vita/ovlcode.tsv).  A made-up overlay "t.x" of 0x80 bytes: code 0x00-0x40 (byte i = i * 5 + 1), a function
 * pointer at +0x40 (0x00F20010) and a data pointer at +0x44 (0x00F20060).
 *
 *   1. the known code, original words: native C, the function word -> its C, the data word -> the memory map
 *   2. the data word retargeted by the patch (0x00F20070, in the file): followed
 *   3. the function word changed: native C off, nothing written
 *   4. one code byte changed: native C off
 *
 *   cc -std=gnu99 -DKH1_HOST -Iinclude -Ihost/include -o ovlcode tests/host/ovlcode_test.c host/port/ovl.c
 *      (+ -Wl,--unresolved-symbols=ignore-all on Linux, -Wl,-undefined,dynamic_lookup on macOS)
 * Not part of the PS2 build. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "common.h"
#include "platform/ovl.h"
#include "platform/ovlcode.h"

#define BASE 0x6A0000u
#define AT(a) (kh1_memmap + (a) - BASE)
u8 kh1_memmap[0x00F20000u - BASE + 0x100];
u8 D_00F20000[0x80];
int kh1_host_trace, kh1_host_frame;
/* ovl.c's KINGDOM.IDX calls (its kh1_host_trace line, never taken here): defined, because a 32-bit PIE that leaves
 * them unresolved gets R_386_NONE in .rel.plt, which ld.so refuses ("unexpected PLT reloc type 0x00", #416) */
s32 func_001200f8(s32 name) { (void)name; return 0; }
void *func_00120190(s32 name) { (void)name; return 0; }

static void t_func(void) {}
static const KH1OvlFix fix[] = { {0x00F20040u, 0x00F20010u, (void *)t_func}, {0x00F20044u, 0x00F20060u, 0}, {0, 0, 0} };
const KH1OvlModule kh1_ovl_modules[] = { {"t.x", 0x80, "0000000000000000000000000000000000000000000000000000000000000000",
                                          0, fix, 2} };
const int kh1_ovl_module_count = 1;
const KH1OvlCode kh1_ovl_codes[] = {
    {"t.x", 0x80, 0x40, "bb8e3f07f0e47a7d1dd7080e83387b7ba5d554f95e1ec7a1c05d389e0974d6b8"}, {0, 0, 0, 0} };
const int kh1_ovl_code_count = 1;

static void put32(u8 *p, u32 v) { memcpy(p, &v, 4); }
static u32 get32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }

static void load(u32 data_word, u32 func_word, int code_flip) {
    u32 i;
    for (i = 0; i < 0x80; i++) D_00F20000[i] = i < 0x40 ? (u8)(i * 5 + 1) : 0;
    put32(D_00F20000 + 0x40, func_word);
    put32(D_00F20000 + 0x44, data_word);
    if (code_flip) D_00F20000[0x13] ^= 0x20;
    memcpy(AT(0x00F20000u), D_00F20000, 0x80); /* the loaded file, as the memory map holds it */
    PlatOvlLoaded("t.x", D_00F20000, 0x80);
}

static int fails;
#define CHECK(c, what) do { if (!(c)) { printf("ovlcode_test: FAIL: %s\n", what); fails++; } } while (0)

int main(void) {
    load(0x00F20060u, 0x00F20010u, 0);
    CHECK(get32(AT(0x00F20040u)) == (u32)(uintptr_t)t_func, "1: the function word was not fixed up to its C");
    CHECK(get32(AT(0x00F20044u)) == (u32)(uintptr_t)AT(0x00F20060u), "1: the data word was not fixed up");
    load(0x00F20070u, 0x00F20010u, 0);
    CHECK(get32(AT(0x00F20044u)) == (u32)(uintptr_t)AT(0x00F20070u), "2: the retargeted data word was not followed");
    load(0x00F20060u, 0x00F20014u, 0);
    CHECK(get32(AT(0x00F20040u)) == 0x00F20014u && get32(AT(0x00F20044u)) == 0x00F20060u,
          "3: a changed function word did not leave the native C off");
    load(0x00F20060u, 0x00F20010u, 1);
    CHECK(get32(AT(0x00F20040u)) == 0x00F20010u, "4: changed code did not leave the native C off");
    printf("ovlcode_test: %s\n", fails ? "FAIL" : "PASS (code hash, fix-ups, retargeted data, changed word, changed code)");
    return fails != 0;
}
