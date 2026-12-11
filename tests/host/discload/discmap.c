/* tests/host/discload_test.c's disc map: two made-up pieces (the second with one pointer slot) and one known code
 * hash, that of the test's made-up ELF (code byte i = i * 7 + 3).  Stands in for out/gen/discmap.c. */
#include "common.h"
#include "platform/discmap.h"
u8 T_P0[16] __attribute__((aligned(8)));
u8 T_P1[16] __attribute__((aligned(8)));
const KH1DiscSlot kh1_disc_slots[] = { {4, 0x00272c80u}, {0, 0} };
const KH1DiscPiece kh1_disc_pieces[] = { {T_P0, 0x00272c80u, 0x10u, 0u, 0u}, {T_P1, 0x00272c90u, 0x10u, 0u, 1u} };
const u32 kh1_disc_piece_count = 2;
const KH1DiscKnown kh1_disc_known[] = {
    {1, 1, 1, {0x37, 0xb8, 0xc3, 0x3f, 0x9d, 0x53, 0xcf, 0x9c, 0x3f, 0x36, 0x8b, 0x56, 0x2d, 0x3e, 0x44, 0x35, 0xaa, 0xf2, 0xf0, 0x8d, 0x85, 0xf5, 0x5f, 0x8a, 0x02, 0x8f, 0x23, 0x24, 0xff, 0x90, 0x34, 0x9a}, "the test's code"},
};
const u32 kh1_disc_known_count = 1;
const u32 kh1_disc_code_start = 0x00100000u, kh1_disc_code_end = 0x00272c70u;
