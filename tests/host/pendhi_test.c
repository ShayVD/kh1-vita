/* #497 (host/vita/vitagl.c pendhi=): which bits of a render target's pixels an upload of each 32-bit format changes when
 * its pending block is written, against the bits gsmem.c's own store changes in GS memory.  pendhi_inc.h is vitagl.c's
 * own text (tests/port_selftest.sh cuts pend_fmt .. pend_high_a and pend_tables .. pend_write out of it), here with
 * stand-ins for the GPU side's names.  For every format, whole and partial blocks: a target with random pixels (what the GPU drew) over GS memory
 * with other random words, the upload made in GS memory, its blocks written by pend_write; pendhi 0 (the old way) and 1. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__ARM_NEON__) || defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include "common.h"
#include "../../host/null/gsmem.h"
#include "platform/target.h"
#include "platform/blend.h"

typedef unsigned long long SceUInt64;
typedef struct { u32 w, h, stride, rt, fbp, fbw, used; u8 *mem; u32 wver; } Target;
#define PC(x) ((void)0)
#define GSPROV_BLK(k, b) ((void)0)
#define kh1_vita_log printf
#define sceKernelGetProcessTimeWide() 0ull
#define kh1_pipes_snap 0
#define kh1_vita_gsreadsrc 0
#define gs_read_block kh1_gsmem_read_block
static u32 kh1_vita_gsreads, kh1_vita_gsreads_k[2], kh1_vita_gsreads_src, kh1_vita_game_frame, kh1_vita_pend_smp,
    kh1_vita_pend_smp_read_ns, kh1_vita_pend_smp_write_ns, kh1_vita_pend_lazy_written, kh1_vita_pend_lazy_bad,
    kh1_vita_pend_lazy_bad_px, kh1_vita_ph_mixed, kh1_vita_ph_blk, kh1_vita_ph_px, kh1_vita_ph_old;
static int kh1_vita_pendhi;
static u8 inv_x[2048], inv_y[2048], lz_cmp[0x4000], lz_suspect[0x4000];
static u32 (*lz_old)[64];
static u64 lz_fresh[0x4000];
static u32 pend_px(u32 v, int ct24);
static int pend_differ(u32 v, u32 w, int fmt) { return v != w && fmt >= 0; }
#include "pendhi_inc.h"

#define W 512u
#define H 64u
static u32 px[W * H], was[W * H], seed = 1;
static u32 rnd(void) { seed = seed * 1664525u + 1013904223u; return seed ^ seed >> 15; }
static u32 gs(u32 x, u32 y) { return kh1_gsmem_read_pixel(KH1_PSMCT32, 0x1A00, 8, x, y); }

int main(void) {
    static const struct { u32 psm; const char *name; u32 bits; } f[] = {
        { KH1_PSMCT32, "CT32", ~0u }, { KH1_PSMCT24, "CT24", 0xFFFFFF }, { KH1_PSMT8H, "T8H", 0xFF000000u },
        { KH1_PSMT4HL, "T4HL", 0x0F000000 }, { KH1_PSMT4HH, "T4HH", 0xF0000000u } };
    static u32 g0[W * H];
    Target t = { W, H, W, KH1_RT_MAIN, 0xD0, 8, 0, 0, 0 };
    u32 k, hi, part, x, y, bad = 0;
    t.mem = (u8 *)px;
    kh1_gsmem_reset();
    for (hi = 0; hi < 2; hi++)
        for (k = 0; k < 5; k++)
            for (part = 0; part < 2; part++) {
                /* a 64 x 32 page's left half, or a rectangle that covers its blocks in part */
                u32 x0 = part ? 3 : 0, y0 = part ? 5 : 0, x1 = part ? 29 : 32, y1 = part ? 27 : 32, b, c, col = 0, gsb = 0, tb = 0,
                    wrong = 0, out = 0;
                int fmt;
                kh1_vita_pendhi = (int)hi;
                fmt = pend_fmt(f[k].psm);
                for (y = 0; y < H; y++)
                    for (x = 0; x < W; x++) {
                        kh1_gsmem_write_pixel(KH1_PSMCT32, 0x1A00, 8, x, y, g0[y * W + x] = rnd());
                        /* the GPU's pixel: an alpha the 0x80 scale can hold */
                        was[y * W + x] = px[y * W + x] = (rnd() & 0xFFFFFF) | (u32)kh1_blend_store_alpha(rnd() % 129) << 24;
                    }
                for (y = y0; y < y1; y++)
                    for (x = x0; x < x1; x++) kh1_gsmem_write_pixel(f[k].psm, 0x1A00, 8, x, y, rnd());
                for (b = 0; b < 32; b++) {
                    u64 m = 0;
                    pend_tables();
                    for (c = 0; c < 64; c++) {
                        u32 a = b * 64 + c;
                        if (inv_x[a] >= x0 && inv_x[a] < x1 && inv_y[a] >= y0 && inv_y[a] < y1) m |= 1ull << c;
                    }
                    if (m) pend_write(&t, 0x1A00 + b, m, fmt);
                }
                for (y = 0; y < H; y++)
                    for (x = 0; x < W; x++) {
                        u32 i = y * W + x, d = px[i] ^ was[i], g = gs(x, y), ga, want;
                        if (x < x0 || x >= x1 || y < y0 || y >= y1) { out += d != 0; continue; }
                        gsb |= g ^ g0[i];
                        tb |= d;
                        col += (d & 0xFFFFFF) != 0;
                        /* what the GS would hold: the drawn pixel with the format's bits replaced by the upload's */
                        ga = ((was[i] >> 24) + 1) >> 1;
                        want = (((was[i] & 0xFFFFFF) | ga << 24) & ~f[k].bits) | (g & f[k].bits);
                        want = (want & 0xFFFFFF) | (k == 1 ? 0x80u : (u32)kh1_blend_store_alpha(want >> 24)) << 24;
                        wrong += px[i] != want;
                    }
                printf("pendhi_test: pendhi=%u %-4s %s: GS memory's bits %08x, the target's %08x; %u of %u pixels' colour changed, "
                       "%u not the GS's pixel, %u outside\n", hi, f[k].name, part ? "partial" : "whole  ", gsb, tb, col,
                       (x1 - x0) * (y1 - y0), wrong, out);
                bad += out || (gsb & ~f[k].bits) || (hi || k < 2 ? wrong != 0 : !wrong || !col);
            }
    /* the display's pixels are CT24: no upper bits */
    t.rt = KH1_RT_DISPLAY;
    for (k = 2; k < 5; k++) {
        memcpy(was, px, sizeof px);
        pend_write(&t, 0x1A00, ~0ull, pend_fmt(f[k].psm));
        if (memcmp(was, px, sizeof px)) bad++, printf("pendhi_test: %s wrote into the display\n", f[k].name);
    }
    /* the format of a block two uploads share */
    kh1_vita_ph_mixed = 0;
#define MIX(o, h, n, m, want, mx) do { u32 q = kh1_vita_ph_mixed; int r = pend_mix(o, h, n, m); \
        if (r != (want) || kh1_vita_ph_mixed - q != (mx)) bad++, printf("pendhi_test: pend_mix line %d: %d\n", __LINE__, r); } while (0)
    MIX(0, 0, 6, ~0ull, 6, 0); MIX(6, 0, 1, 5, 1, 0); MIX(0, ~0ull, 1, 3, 1, 0); MIX(1, ~0ull, 0, 3, 0, 0);
    MIX(0, ~0ull, 6, 3, 0, 0); MIX(1, ~0ull, 2, ~0ull, 0, 0); MIX(0, 3, 6, 5, 0, 1);
    MIX(6, 3, 0, 7, 0, 0); MIX(4, 3, 1, 1, 1, 1);
    MIX(2, ~0ull, 4, ~0ull, 6, 0); MIX(2, 3, 2, 12, 2, 0); MIX(2, 3, 4, 12, 6, 1);
    printf("pendhi_test: %s\n", bad ? "FAIL" : "PASS");
    return bad != 0;
}
