/* 2026-11-13 (busy-profile): two of host/port/vu0r_ops.h's NEON ops against the forms they replace.
 *
 * vn_flags (the MAC / status flags of a flagged FMAC computed on
 * the NEON result as integer masks) against vu_flags (the result stored, each field tested by a VFP compare), on ARM
 * with the Vita's flush-to-zero: every field mask, the results of NEON adds, subtracts, multiplies and multiply-adds
 * of random operands (zeros of both signs, denormals that the ops flush, the largest floats, infinities, NaNs).  The
 * whole PlatVu0 (the MAC word, the status word with its sticky bits) must be the same.  KH1_VU0R_FLAGS_BREAK=n
 * compiles a fault into vn_flags (tests/port_selftest.sh checks each is caught).
 *
 * vu_clipw2 / 3 / 4 (a run of vclipw judged at once, vu0r_translate.py fuse_clips) against the same vu_clipw one after
 * another, from random registers (the coordinates around +-w, w of either sign or 0, the edges above) and a random clip
 * register: the clip register must be the same.  KH1_VU0R_CLIP_BREAK=n compiles a fault in.
 *   vu0r_flags_test [N]   (N random results, default 400000) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define KH1_VU0R_FAST 1
#include "../../host/port/vu0r_ops.h"

int kh1_vu0r_nflags = 1;
int kh1_vu0r_nclip = 1;
PlatVu0Regs PlatVu0;
u32 kh1_vu0r_hw_rd(u32 a) { return a; }
void kh1_vu0r_hw_wr(u32 a, u32 v) { (void)a, (void)v; }
void kh1_vu0r_fail(const char *fn, u32 pc) { (void)fn, (void)pc; }
int kh1_vu0r_mat = 0;
u32 kh1_vu0r_mat_native, kh1_vu0r_mat_fallback, kh1_vu0r_mat_mac_native, kh1_vu0r_mat_mac_fallback;

static u32 rng = 0x9E3779B9;
static u32 rnd(void) {
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}
static f32 rndf(void) {
    static const u32 edge[] = {0x00000000, 0x80000000, 0x00000001, 0x807FFFFF, 0x00800000, 0x80800000, 0x7F7FFFFF,
                               0xFF7FFFFF, 0x7F800000, 0xFF800000, 0x7FC00000, 0x3F800000, 0xBF800000};
    u32 k = rnd() % 8;
    if (k == 0) return PlatVu0Float(edge[rnd() % (sizeof edge / sizeof edge[0])]);
    if (k == 1) return PlatVu0Float(rnd());
    if (k == 2) return (f32)(s32)(rnd() % 5 - 2); /* small integers: exact zeros from subtractions */
    return PlatVu0Float((rnd() & 0x807FFFFFu) | ((100 + rnd() % 55) << 23));
}

int main(int argc, char **argv) {
    long n = argc > 1 ? atol(argv[1]) : 400000, i;
    unsigned long bad = 0, zeros = 0, negs = 0;
#if !(defined(__ARM_NEON) || defined(__ARM_NEON__))
    printf("vu0r_flags_test: not an ARM NEON build: nothing to test\n");
    return 0;
#else
    unsigned fpscr;
    __asm__ volatile("vmrs %0, fpscr" : "=r"(fpscr));
    __asm__ volatile("vmsr fpscr, %0" : : "r"(fpscr | (1u << 24))); /* the Vita's flush-to-zero (host/vita/main.c) */
    for (i = 0; i < n; i++) {
        f32 a[4], b[4], c[4], f_[4];
        float32x4_t r;
        PlatVu0Regs want, got;
        int k, mask = rnd() % 16;
        u32 m0 = rnd(), s0 = rnd() & 0xfff;
        for (k = 0; k < 4; k++) a[k] = rndf(), b[k] = rnd() % 4 ? rndf() : a[k], c[k] = rndf();
        switch (rnd() % 4) {
        case 0: r = vaddq_f32(vld1q_f32(a), vld1q_f32(b)); break;
        case 1: r = vsubq_f32(vld1q_f32(a), vld1q_f32(b)); break;
        case 2: r = vmulq_f32(vld1q_f32(a), vld1q_f32(b)); break;
        default: r = vaddq_f32(vld1q_f32(c), vmulq_f32(vld1q_f32(a), vld1q_f32(b))); break;
        }
        /* both from one starting state: the stored form, then vn_flags */
        vst1q_f32(f_, r);
        PlatVu0.mac = m0, PlatVu0.stat = s0;
        vu_flags(mask, f_);
        want = PlatVu0;
        PlatVu0.mac = m0, PlatVu0.stat = s0;
        vn_flags(mask, r);
        got = PlatVu0;
        zeros += (want.mac & 0x0f) != 0, negs += (want.mac & 0xf0) != 0;
        if (memcmp(&want, &got, sizeof want) && bad++ < 8)
            printf("vu0r_flags_test: mask %x, result %08x %08x %08x %08x: mac %02x stat %03x, vu_flags' %02x %03x\n", mask,
                   PlatVu0Bits(f_[0]), PlatVu0Bits(f_[1]), PlatVu0Bits(f_[2]), PlatVu0Bits(f_[3]), got.mac, got.stat,
                   want.mac, want.stat);
    }
    { /* the clip runs */
        unsigned long cbad = 0, runs = 0;
        for (i = 0; i < n / 4; i++) {
            int r, k, st[8];
            u32 c0 = rnd(), want, got;
            for (r = 1; r < 32; r++)
                for (k = 0; k < 4; k++) {
                    f32 w = rnd() % 3 ? (f32)(s32)(rnd() % 2001 - 1000) : rndf();
                    PlatVu0.vf[r][k] = rnd() % 4 ? w : (rnd() & 1 ? 1.0f : -1.0f) * PlatVu0.vf[r][3];
                }
            for (k = 0; k < 8; k++) st[k] = 1 + rnd() % 31;
            for (k = 2; k <= 4; k++) {
                PlatVu0.clip = c0;
                kh1_vu0r_nclip = 0;
                if (k == 2) vu_clipw2(st[0], st[1], st[2], st[3]);
                if (k == 3) vu_clipw3(st[0], st[1], st[2], st[3], st[4], st[5]);
                if (k == 4) vu_clipw4(st[0], st[1], st[2], st[3], st[4], st[5], st[6], st[7]);
                want = PlatVu0.clip;
                PlatVu0.clip = c0;
                kh1_vu0r_nclip = 1;
                if (k == 2) vu_clipw2(st[0], st[1], st[2], st[3]);
                if (k == 3) vu_clipw3(st[0], st[1], st[2], st[3], st[4], st[5]);
                if (k == 4) vu_clipw4(st[0], st[1], st[2], st[3], st[4], st[5], st[6], st[7]);
                got = PlatVu0.clip;
                runs++;
                if (want != got && cbad++ < 8)
                    printf("vu0r_flags_test: a run of %d vclipw: clip %06x, one after another %06x\n", k, got, want);
            }
        }
        printf("vu0r_flags_test: %lu runs of vclipw, %lu differ\n", runs, cbad);
        bad += cbad;
    }
    printf("vu0r_flags_test: %ld results (%lu with a zero field, %lu with a sign), %lu differ\n", n, zeros, negs, bad);
    return bad != 0;
#endif
}
