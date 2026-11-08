/* The PS2 movie files' decoder (platform/moviedec.h): dkmovie.x's container, its packed sound, and
 * the IPU's intra pictures, so a port plays the movies straight from the user's disc image.
 *
 * The pictures are the IPU's IDEC stream (the PS2 decoded them on its IPU, func_00f23ae8): MPEG-2
 * intra macroblocks one after another, with no slices or headers, the picture's settings in IPU_CTRL
 * and the packet's IDEC flags.  Every macroblock is a macroblock_address_increment of 1 ('1', none
 * before the first), a macroblock_type of intra ('1') or intra with quantiser ('01' then a 5-bit
 * quantiser_scale_code), a dct_type bit when IDEC's DTD is set (the pictures are progressive: it is
 * read and ignored), then six intra blocks (four Y, Cb, Cr) as MPEG-2 codes them (ISO/IEC 13818-2
 * 7.2 and 7.4: DC sizes by tables B.12 / B.13 predicted from the previous block of the same colour,
 * AC run / levels by B.14 or B.15 with a 24-bit escape, the default intra matrix, saturation and
 * mismatch control), then an 8 x 8 inverse DCT (the Loeffler-Ligtenberg-Moschytz factorisation in
 * 13-bit fixed point, the accuracy of IEEE 1180).  IPU_CTRL gives intra_dc_precision (IDP),
 * alternate_scan (AS), intra_vlc_format (IVF), q_scale_type (QST) and MPEG-1 mode (MP1).  KH1's six
 * movies all use IDP 2, IVF 1, QST 1, zigzag scan, MPEG-2 mode; MPEG-1 mode is not taken.
 * The VLC tables below are the standard's (13818-2 annex B).  Not part of the PS2 build. */
#include <string.h>
#include "platform/moviedec.h"

static u32 rd32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static int rd16s(const u8 *p) { return (s16)(p[0] | p[1] << 8); }

int kh1_mvd_header(const u8 *head, KH1MvdHeader *h) {
    u32 wh = rd32(head + 8);
    h->width = (int)(wh & 0xFFFF);
    h->height = (int)(wh >> 16);
    h->pictures = (int)rd32(head + 0xC);
    h->data = rd32(head + 0x24) + 0x30;
    if (h->width <= 0 || h->width > 1024 || h->height <= 0 || h->height > 1024 || (h->width | h->height) & 15)
        return -1;
    if (h->pictures <= 0 || h->pictures > 1000000 || h->data < 0x30 + 4u * (u32)(h->pictures + 1)) return -1;
    return 0;
}

int kh1_mvd_chunk(const u8 *d, int n, KH1MvdChunk *c) {
    int p = 0;
    memset(c, 0, sizeof *c);
    while (p + 16 <= n) {
        if (d[p] == 4) {
            int len = rd16s(d + p + 4);
            if (len < 0 || p + 16 + len > n) return -1;
            if (c->nsound < KH1_MVD_MAX_SOUND) {
                c->sound[c->nsound] = d + p + 16;
                c->sound_len[c->nsound] = len;
                c->sound_mode[c->nsound] = d[p + 8];
                c->nsound++;
            }
            p += 16 + len;
        } else if (d[p] == 3) {
            u32 len = rd32(d + p + 8);
            if (len > (u32)(n - p - 16)) return -1;
            c->picture = d + p;
            c->picture_len = 16 + (int)len;
            return 0;
        } else
            return -1;
    }
    return 0;
}

/* ---- the sound ---- */

/* func_00f21998: one 256-sample block of mode 2 into out[0..255]; returns the bytes it took, or -1 */
static int unpack_block(const u8 *src, int n, s16 *out) {
    int len, i, got = 0;
    s32 prev;
    if (n < 1) return -1;
    if (src[0] == 0) {
        if (n < 513) return -1;
        for (i = 0; i < 256; i++) out[i] = (s16)(src[1 + 2 * i] | src[2 + 2 * i] << 8);
        return 513;
    }
    if (n < 5) return -1;
    len = src[1] | src[2] << 8;
    if (5 + len > n) return -1;
    prev = rd16s(src + 3);
    for (i = 5; i < 5 + len;) {
        s32 d;
        u32 c = src[i];
        if (c & 0x80) {
            d = (s32)(c & 0x7F);
            if (d & 0x40) d -= 0x80;
            i += 1;
        } else {
            d = (s32)(c << 8 | (i + 1 < n ? src[i + 1] : 0));
            if (d & 0x4000) d -= 0x8000;
            i += 2;
        }
        prev = (s32)(s16)(u16)(prev + d); /* the PS2's 16-bit wrap */
        if (got < 256) out[got] = (s16)prev;
        got++;
    }
    for (; got < 256; got++) out[got] = (s16)prev;
    return 5 + len;
}

int kh1_mvd_sound(const u8 *src, int n, int mode, s16 *out) {
    static s16 blk[512];
    int b, i, pos = 0, r;
    if (mode == 1) return 0;
    for (b = 0; b < 25; b++) {
        if (mode == 2) {
            r = unpack_block(src + pos, n - pos, blk);
            if (r < 0) return -1;
            pos += r;
            r = unpack_block(src + pos, n - pos, blk + 256);
            if (r < 0) return -1;
            pos += r;
        } else
            for (i = 0; i < 512; i++) {
                int at = (b * 512 + i) * 2;
                blk[i] = at + 1 < n ? (s16)(src[at] | src[at + 1] << 8) : 0;
            }
        for (i = 0; i < 256; i++) {
            out[(b * 256 + i) * 2] = blk[i];
            out[(b * 256 + i) * 2 + 1] = blk[256 + i];
        }
    }
    return 0;
}

/* ---- the pictures ---- */

/* (code, length) of each (run, level) below: table B.14, then B.15 (intra_vlc_format 1); escape and end of block last */
static const u16 vlc_b14[113][2] = {
    {0x3,2}, {0x4,4}, {0x5,5}, {0x6,7}, {0x26,8}, {0x21,8}, {0xa,10}, {0x1d,12},
    {0x18,12}, {0x13,12}, {0x10,12}, {0x1a,13}, {0x19,13}, {0x18,13}, {0x17,13}, {0x1f,14},
    {0x1e,14}, {0x1d,14}, {0x1c,14}, {0x1b,14}, {0x1a,14}, {0x19,14}, {0x18,14}, {0x17,14},
    {0x16,14}, {0x15,14}, {0x14,14}, {0x13,14}, {0x12,14}, {0x11,14}, {0x10,14}, {0x18,15},
    {0x17,15}, {0x16,15}, {0x15,15}, {0x14,15}, {0x13,15}, {0x12,15}, {0x11,15}, {0x10,15},
    {0x3,3}, {0x6,6}, {0x25,8}, {0xc,10}, {0x1b,12}, {0x16,13}, {0x15,13}, {0x1f,15},
    {0x1e,15}, {0x1d,15}, {0x1c,15}, {0x1b,15}, {0x1a,15}, {0x19,15}, {0x13,16}, {0x12,16},
    {0x11,16}, {0x10,16}, {0x5,4}, {0x4,7}, {0xb,10}, {0x14,12}, {0x14,13}, {0x7,5},
    {0x24,8}, {0x1c,12}, {0x13,13}, {0x6,5}, {0xf,10}, {0x12,12}, {0x7,6}, {0x9,10},
    {0x12,13}, {0x5,6}, {0x1e,12}, {0x14,16}, {0x4,6}, {0x15,12}, {0x7,7}, {0x11,12},
    {0x5,7}, {0x11,13}, {0x27,8}, {0x10,13}, {0x23,8}, {0x1a,16}, {0x22,8}, {0x19,16},
    {0x20,8}, {0x18,16}, {0xe,10}, {0x17,16}, {0xd,10}, {0x16,16}, {0x8,10}, {0x15,16},
    {0x1f,12}, {0x1a,12}, {0x19,12}, {0x17,12}, {0x16,12}, {0x1f,13}, {0x1e,13}, {0x1d,13},
    {0x1c,13}, {0x1b,13}, {0x1f,16}, {0x1e,16}, {0x1d,16}, {0x1c,16}, {0x1b,16}, {0x1,6},
    {0x2,2},
};
static const u16 vlc_b15[113][2] = {
    {0x2,2}, {0x6,3}, {0x7,4}, {0x1c,5}, {0x1d,5}, {0x5,6}, {0x4,6}, {0x7b,7},
    {0x7c,7}, {0x23,8}, {0x22,8}, {0xfa,8}, {0xfb,8}, {0xfe,8}, {0xff,8}, {0x1f,14},
    {0x1e,14}, {0x1d,14}, {0x1c,14}, {0x1b,14}, {0x1a,14}, {0x19,14}, {0x18,14}, {0x17,14},
    {0x16,14}, {0x15,14}, {0x14,14}, {0x13,14}, {0x12,14}, {0x11,14}, {0x10,14}, {0x18,15},
    {0x17,15}, {0x16,15}, {0x15,15}, {0x14,15}, {0x13,15}, {0x12,15}, {0x11,15}, {0x10,15},
    {0x2,3}, {0x6,5}, {0x79,7}, {0x27,8}, {0x20,8}, {0x16,13}, {0x15,13}, {0x1f,15},
    {0x1e,15}, {0x1d,15}, {0x1c,15}, {0x1b,15}, {0x1a,15}, {0x19,15}, {0x13,16}, {0x12,16},
    {0x11,16}, {0x10,16}, {0x5,5}, {0x7,7}, {0xfc,8}, {0xc,10}, {0x14,13}, {0x7,5},
    {0x26,8}, {0x1c,12}, {0x13,13}, {0x6,6}, {0xfd,8}, {0x12,12}, {0x7,6}, {0x4,9},
    {0x12,13}, {0x6,7}, {0x1e,12}, {0x14,16}, {0x4,7}, {0x15,12}, {0x5,7}, {0x11,12},
    {0x78,7}, {0x11,13}, {0x7a,7}, {0x10,13}, {0x21,8}, {0x1a,16}, {0x25,8}, {0x19,16},
    {0x24,8}, {0x18,16}, {0x5,9}, {0x17,16}, {0x7,9}, {0x16,16}, {0xd,10}, {0x15,16},
    {0x1f,12}, {0x1a,12}, {0x19,12}, {0x17,12}, {0x16,12}, {0x1f,13}, {0x1e,13}, {0x1d,13},
    {0x1c,13}, {0x1b,13}, {0x1f,16}, {0x1e,16}, {0x1d,16}, {0x1c,16}, {0x1b,16}, {0x1,6},
    {0x6,4},
};
static const u8 vlc_run[111] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 3,
    3, 3, 3, 4, 4, 4, 5, 5, 5, 6, 6, 6, 7, 7, 8, 8,
    9, 9, 10, 10, 11, 11, 12, 12, 13, 13, 14, 14, 15, 15, 16, 16,
    17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31,
};
static const u8 vlc_level[111] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
    17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32,
    33, 34, 35, 36, 37, 38, 39, 40, 1, 2, 3, 4, 5, 6, 7, 8,
    9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 1, 2, 3, 4, 5, 1,
    2, 3, 4, 1, 2, 3, 1, 2, 3, 1, 2, 3, 1, 2, 1, 2,
    1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2, 1, 2,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
};

static const u8 intra_matrix[64] = { /* the default, raster order */
    8,  16, 19, 22, 26, 27, 29, 34, 16, 16, 22, 24, 27, 29, 34, 37, 19, 22, 26, 27, 29, 34, 34, 38,
    22, 22, 26, 27, 29, 34, 37, 40, 22, 26, 27, 29, 32, 35, 40, 48, 26, 27, 29, 32, 35, 40, 48, 58,
    26, 27, 29, 34, 38, 46, 56, 69, 27, 29, 35, 38, 46, 56, 69, 83,
};
static const u8 scan_zigzag[64] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
    41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
    30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};
static const u8 scan_alternate[64] = {
    0,  8,  16, 24, 1,  9,  2,  10, 17, 25, 32, 40, 48, 56, 57, 49, 41, 33, 26, 18, 3,  11,
    4,  12, 19, 27, 34, 42, 50, 58, 35, 43, 51, 59, 20, 28, 5,  13, 6,  14, 21, 29, 36, 44,
    52, 60, 37, 45, 53, 61, 22, 30, 7,  15, 23, 31, 38, 46, 54, 62, 39, 47, 55, 63,
};
static const u8 q_nonlinear[32] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 16, 18, 20, 22, 24, 28, 32, 36, 40, 44, 48, 52, 56, 64, 72, 80, 88, 96, 104, 112,
};
/* the DC size codes (B.12 luminance, B.13 chrominance), lengths and codes by size 0 ... 11 */
static const u8 dc_lum_len[12] = { 3, 2, 2, 3, 3, 4, 5, 6, 7, 8, 9, 9 };
static const u16 dc_lum_code[12] = { 0x4, 0x0, 0x1, 0x5, 0x6, 0xe, 0x1e, 0x3e, 0x7e, 0xfe, 0x1fe, 0x1ff };
static const u8 dc_chr_len[12] = { 2, 2, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10 };
static const u16 dc_chr_code[12] = { 0x0, 0x1, 0x2, 0x6, 0xe, 0x1e, 0x3e, 0x7e, 0xfe, 0x1fe, 0x3fe, 0x3ff };

/* the lookups: an AC code by its first 8 bits when they do not start with 6 zeros, else by the next 10
 * (every code longer than 8 bits starts with 6 zeros, in both tables); a DC size by its first 10 bits */
typedef struct {
    u8 run, level, len; /* level 0: run 0 end of block, 1 escape, 2 no such code */
} AcCode;
#define AC_EOB 0
#define AC_ESC 1
#define AC_BAD 2
static AcCode ac_short[2][256], ac_long[2][1024];
static u8 dc_size[2][1024], dc_len[2][1024];
static volatile int tables_made;

static void make_tables(void) {
    int t, i, k;
    for (t = 0; t < 2; t++) {
        const u16(*vlc)[2] = t ? vlc_b15 : vlc_b14;
        const u8 *len = t ? dc_chr_len : dc_lum_len;
        const u16 *code = t ? dc_chr_code : dc_lum_code;
        for (i = 0; i < 256; i++) ac_short[t][i].run = AC_BAD, ac_short[t][i].level = 0, ac_short[t][i].len = 0;
        for (i = 0; i < 1024; i++) ac_long[t][i].run = AC_BAD, ac_long[t][i].level = 0, ac_long[t][i].len = 0;
        for (i = 0; i < 113; i++) {
            u32 c = vlc[i][0], l = vlc[i][1];
            AcCode e;
            e.run = (u8)(i < 111 ? vlc_run[i] : i == 111 ? AC_ESC : AC_EOB);
            e.level = (u8)(i < 111 ? vlc_level[i] : 0);
            e.len = (u8)l;
            if (l <= 8 && (c << (16 - l)) >> 10) {
                for (k = 0; k < 1 << (8 - l); k++) ac_short[t][(c << (8 - l)) | (u32)k] = e;
            } else {
                u32 rest = (c << (16 - l)) & 0x3FF; /* the bits after the 6 zeros */
                for (k = 0; k < 1 << (16 - l); k++) ac_long[t][rest | (u32)k] = e;
            }
        }
        for (i = 0; i < 1024; i++) dc_len[t][i] = 0;
        for (i = 0; i < 12; i++)
            for (k = 0; k < 1 << (10 - len[i]); k++) {
                dc_size[t][(code[i] << (10 - len[i])) | (u32)k] = (u8)i;
                dc_len[t][(code[i] << (10 - len[i])) | (u32)k] = len[i];
            }
    }
    tables_made = 1;
}

/* the bits, first bit first: at least 25 in buf after a fill */
typedef struct {
    const u8 *p, *end;
    u32 buf;
    int left;
} Bits;

static inline void bits_fill(Bits *b) {
    while (b->left <= 24) {
        u32 c = b->p < b->end ? *b->p : 0;
        b->p++;
        b->buf |= c << (24 - b->left);
        b->left += 8;
    }
}
static inline u32 bits_peek(const Bits *b, int n) { return b->buf >> (32 - n); }
static inline void bits_skip(Bits *b, int n) {
    b->buf <<= n;
    b->left -= n;
}
static inline u32 bits_get(Bits *b, int n) {
    u32 v = b->buf >> (32 - n);
    b->buf <<= n;
    b->left -= n;
    return v;
}

/* ---- the inverse DCT: the LLM factorisation, 13-bit constants, 2 extra bits between the passes ---- */
#define CB 13
#define P1 2
#define F0_298 2446
#define F0_390 3196
#define F0_541 4433
#define F0_765 6270
#define F0_899 7373
#define F1_175 9633
#define F1_501 12299
#define F1_847 15137
#define F1_961 16069
#define F2_053 16819
#define F2_562 20995
#define F3_072 25172

#define IDCT_1D(i0, i1, i2, i3, i4, i5, i6, i7, SHIFTIN, o0, o1, o2, o3, o4, o5, o6, o7)                        \
    do {                                                                                                     \
        s32 z1, z2, z3, z4, z5, t0, t1, t2, t3, t10, t11, t12, t13;                                          \
        z2 = (i2);                                                                                           \
        z3 = (i6);                                                                                           \
        z1 = (z2 + z3) * F0_541;                                                                             \
        t2 = z1 - z3 * F1_847;                                                                               \
        t3 = z1 + z2 * F0_765;                                                                               \
        t0 = ((s32)(i0) + (s32)(i4)) * (1 << CB);                                                            \
        t1 = ((s32)(i0) - (s32)(i4)) * (1 << CB);                                                            \
        t0 += (SHIFTIN);                                                                                     \
        t1 += (SHIFTIN);                                                                                     \
        t10 = t0 + t3;                                                                                       \
        t13 = t0 - t3;                                                                                       \
        t11 = t1 + t2;                                                                                       \
        t12 = t1 - t2;                                                                                       \
        t0 = (i7);                                                                                           \
        t1 = (i5);                                                                                           \
        t2 = (i3);                                                                                           \
        t3 = (i1);                                                                                           \
        z1 = t0 + t3;                                                                                        \
        z2 = t1 + t2;                                                                                        \
        z3 = t0 + t2;                                                                                        \
        z4 = t1 + t3;                                                                                        \
        z5 = (z3 + z4) * F1_175;                                                                             \
        t0 *= F0_298;                                                                                        \
        t1 *= F2_053;                                                                                        \
        t2 *= F3_072;                                                                                        \
        t3 *= F1_501;                                                                                        \
        z1 *= -F0_899;                                                                                       \
        z2 *= -F2_562;                                                                                       \
        z3 = z3 * -F1_961 + z5;                                                                              \
        z4 = z4 * -F0_390 + z5;                                                                              \
        t0 += z1 + z3;                                                                                       \
        t1 += z2 + z4;                                                                                       \
        t2 += z2 + z3;                                                                                       \
        t3 += z1 + z4;                                                                                       \
        o0 = t10 + t3;                                                                                       \
        o7 = t10 - t3;                                                                                       \
        o1 = t11 + t2;                                                                                       \
        o6 = t11 - t2;                                                                                       \
        o2 = t12 + t1;                                                                                       \
        o5 = t12 - t1;                                                                                       \
        o3 = t13 + t0;                                                                                       \
        o4 = t13 - t0;                                                                                       \
    } while (0)

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
/* the same factorisation on NEON, four lanes of 32 bits: the columns first (a lane a column), a transpose,
 * then the rows */
#define V_IDCT_1D(i0, i1, i2, i3, i4, i5, i6, i7, RND, o0, o1, o2, o3, o4, o5, o6, o7)                         \
    do {                                                                                                     \
        int32x4_t z1, z2, z3, z4, z5, t0, t1, t2, t3, t10, t11, t12, t13;                                    \
        z1 = vmulq_n_s32(vaddq_s32(i2, i6), F0_541);                                                         \
        t2 = vmlsq_n_s32(z1, i6, F1_847);                                                                    \
        t3 = vmlaq_n_s32(z1, i2, F0_765);                                                                    \
        t0 = vaddq_s32(vshlq_n_s32(vaddq_s32(i0, i4), CB), RND);                                             \
        t1 = vaddq_s32(vshlq_n_s32(vsubq_s32(i0, i4), CB), RND);                                             \
        t10 = vaddq_s32(t0, t3);                                                                             \
        t13 = vsubq_s32(t0, t3);                                                                             \
        t11 = vaddq_s32(t1, t2);                                                                             \
        t12 = vsubq_s32(t1, t2);                                                                             \
        z1 = vaddq_s32(i7, i1);                                                                              \
        z2 = vaddq_s32(i5, i3);                                                                              \
        z3 = vaddq_s32(i7, i3);                                                                              \
        z4 = vaddq_s32(i5, i1);                                                                              \
        z5 = vmulq_n_s32(vaddq_s32(z3, z4), F1_175);                                                         \
        z1 = vmulq_n_s32(z1, -F0_899);                                                                       \
        z2 = vmulq_n_s32(z2, -F2_562);                                                                       \
        z3 = vmlaq_n_s32(z5, z3, -F1_961);                                                                   \
        z4 = vmlaq_n_s32(z5, z4, -F0_390);                                                                   \
        t0 = vmlaq_n_s32(vaddq_s32(z1, z3), i7, F0_298);                                                     \
        t1 = vmlaq_n_s32(vaddq_s32(z2, z4), i5, F2_053);                                                     \
        t2 = vmlaq_n_s32(vaddq_s32(z2, z3), i3, F3_072);                                                     \
        t3 = vmlaq_n_s32(vaddq_s32(z1, z4), i1, F1_501);                                                     \
        o0 = vaddq_s32(t10, t3);                                                                             \
        o7 = vsubq_s32(t10, t3);                                                                             \
        o1 = vaddq_s32(t11, t2);                                                                             \
        o6 = vsubq_s32(t11, t2);                                                                             \
        o2 = vaddq_s32(t12, t1);                                                                             \
        o5 = vsubq_s32(t12, t1);                                                                             \
        o3 = vaddq_s32(t13, t0);                                                                             \
        o4 = vsubq_s32(t13, t0);                                                                             \
    } while (0)

/* a 4 x 4 transpose of int32 lanes */
#define V_T4(a, b, c, d)                                                                                     \
    do {                                                                                                     \
        int32x4x2_t p = vtrnq_s32(a, b), q = vtrnq_s32(c, d);                                                \
        a = vcombine_s32(vget_low_s32(p.val[0]), vget_low_s32(q.val[0]));                                    \
        b = vcombine_s32(vget_low_s32(p.val[1]), vget_low_s32(q.val[1]));                                    \
        c = vcombine_s32(vget_high_s32(p.val[0]), vget_high_s32(q.val[0]));                                  \
        d = vcombine_s32(vget_high_s32(p.val[1]), vget_high_s32(q.val[1]));                                  \
    } while (0)

static void idct_neon(const s16 *blk, u8 *out, int stride) {
    int32x4_t l[8], h[8], a0, a1, a2, a3, a4, a5, a6, a7, b0, b1, b2, b3, b4, b5, b6, b7, t;
    const int32x4_t r1 = vdupq_n_s32(1 << (CB - P1 - 1));
    const int32x4_t r2 = vdupq_n_s32(1 << (CB + P1 + 3 - 1));
    int i;
    for (i = 0; i < 8; i++) {
        int16x8_t row = vld1q_s16(blk + 8 * i);
        l[i] = vmovl_s16(vget_low_s16(row));  /* columns 0-3 */
        h[i] = vmovl_s16(vget_high_s16(row)); /* columns 4-7 */
    }
    /* the columns: lane c of row r */
    V_IDCT_1D(l[0], l[1], l[2], l[3], l[4], l[5], l[6], l[7], r1, a0, a1, a2, a3, a4, a5, a6, a7);
    V_IDCT_1D(h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7], r1, b0, b1, b2, b3, b4, b5, b6, b7);
    l[0] = vshrq_n_s32(a0, CB - P1), l[1] = vshrq_n_s32(a1, CB - P1), l[2] = vshrq_n_s32(a2, CB - P1);
    l[3] = vshrq_n_s32(a3, CB - P1), l[4] = vshrq_n_s32(a4, CB - P1), l[5] = vshrq_n_s32(a5, CB - P1);
    l[6] = vshrq_n_s32(a6, CB - P1), l[7] = vshrq_n_s32(a7, CB - P1);
    h[0] = vshrq_n_s32(b0, CB - P1), h[1] = vshrq_n_s32(b1, CB - P1), h[2] = vshrq_n_s32(b2, CB - P1);
    h[3] = vshrq_n_s32(b3, CB - P1), h[4] = vshrq_n_s32(b4, CB - P1), h[5] = vshrq_n_s32(b5, CB - P1);
    h[6] = vshrq_n_s32(b6, CB - P1), h[7] = vshrq_n_s32(b7, CB - P1);
    /* transpose: l[r] / h[r] (row r, columns 0-3 / 4-7) to vectors of a column, rows 0-3 / 4-7 */
    V_T4(l[0], l[1], l[2], l[3]); /* columns 0-3 of rows 0-3 */
    V_T4(l[4], l[5], l[6], l[7]); /* columns 0-3 of rows 4-7 */
    V_T4(h[0], h[1], h[2], h[3]); /* columns 4-7 of rows 0-3 */
    V_T4(h[4], h[5], h[6], h[7]); /* columns 4-7 of rows 4-7 */
    /* now column c, rows 0-3: c < 4 ? l[c] : h[c - 4]; rows 4-7: c < 4 ? l[c + 4] : h[c] */
    t = l[4], l[4] = h[0], h[0] = t; /* lo[c] = rows 0-3 of column c, hi[c] = rows 4-7 */
    t = l[5], l[5] = h[1], h[1] = t;
    t = l[6], l[6] = h[2], h[2] = t;
    t = l[7], l[7] = h[3], h[3] = t;
    /* the rows: lane r, inputs the columns */
    V_IDCT_1D(l[0], l[1], l[2], l[3], l[4], l[5], l[6], l[7], r2, a0, a1, a2, a3, a4, a5, a6, a7);
    V_IDCT_1D(h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7], r2, b0, b1, b2, b3, b4, b5, b6, b7);
    {
        /* a[c]: column c's rows 0-3, b[c] its rows 4-7: to bytes, then the columns back to rows */
        int16x8_t c0 = vcombine_s16(vqmovn_s32(vshrq_n_s32(a0, CB + P1 + 3)), vqmovn_s32(vshrq_n_s32(b0, CB + P1 + 3)));
        int16x8_t c1 = vcombine_s16(vqmovn_s32(vshrq_n_s32(a1, CB + P1 + 3)), vqmovn_s32(vshrq_n_s32(b1, CB + P1 + 3)));
        int16x8_t c2 = vcombine_s16(vqmovn_s32(vshrq_n_s32(a2, CB + P1 + 3)), vqmovn_s32(vshrq_n_s32(b2, CB + P1 + 3)));
        int16x8_t c3 = vcombine_s16(vqmovn_s32(vshrq_n_s32(a3, CB + P1 + 3)), vqmovn_s32(vshrq_n_s32(b3, CB + P1 + 3)));
        int16x8_t c4 = vcombine_s16(vqmovn_s32(vshrq_n_s32(a4, CB + P1 + 3)), vqmovn_s32(vshrq_n_s32(b4, CB + P1 + 3)));
        int16x8_t c5 = vcombine_s16(vqmovn_s32(vshrq_n_s32(a5, CB + P1 + 3)), vqmovn_s32(vshrq_n_s32(b5, CB + P1 + 3)));
        int16x8_t c6 = vcombine_s16(vqmovn_s32(vshrq_n_s32(a6, CB + P1 + 3)), vqmovn_s32(vshrq_n_s32(b6, CB + P1 + 3)));
        int16x8_t c7 = vcombine_s16(vqmovn_s32(vshrq_n_s32(a7, CB + P1 + 3)), vqmovn_s32(vshrq_n_s32(b7, CB + P1 + 3)));
        uint8x8_t u0 = vqmovun_s16(c0), u1 = vqmovun_s16(c1), u2 = vqmovun_s16(c2), u3 = vqmovun_s16(c3);
        uint8x8_t u4 = vqmovun_s16(c4), u5 = vqmovun_s16(c5), u6 = vqmovun_s16(c6), u7 = vqmovun_s16(c7);
        /* an 8 x 8 byte transpose */
        uint8x8x2_t p0 = vtrn_u8(u0, u1), p1 = vtrn_u8(u2, u3), p2 = vtrn_u8(u4, u5), p3 = vtrn_u8(u6, u7);
        uint16x4x2_t q0 = vtrn_u16(vreinterpret_u16_u8(p0.val[0]), vreinterpret_u16_u8(p1.val[0]));
        uint16x4x2_t q1 = vtrn_u16(vreinterpret_u16_u8(p0.val[1]), vreinterpret_u16_u8(p1.val[1]));
        uint16x4x2_t q2 = vtrn_u16(vreinterpret_u16_u8(p2.val[0]), vreinterpret_u16_u8(p3.val[0]));
        uint16x4x2_t q3 = vtrn_u16(vreinterpret_u16_u8(p2.val[1]), vreinterpret_u16_u8(p3.val[1]));
        uint32x2x2_t s0 = vtrn_u32(vreinterpret_u32_u16(q0.val[0]), vreinterpret_u32_u16(q2.val[0]));
        uint32x2x2_t s1 = vtrn_u32(vreinterpret_u32_u16(q1.val[0]), vreinterpret_u32_u16(q3.val[0]));
        uint32x2x2_t s2 = vtrn_u32(vreinterpret_u32_u16(q0.val[1]), vreinterpret_u32_u16(q2.val[1]));
        uint32x2x2_t s3 = vtrn_u32(vreinterpret_u32_u16(q1.val[1]), vreinterpret_u32_u16(q3.val[1]));
        vst1_u8(out, vreinterpret_u8_u32(s0.val[0]));
        vst1_u8(out + stride, vreinterpret_u8_u32(s1.val[0]));
        vst1_u8(out + 2 * stride, vreinterpret_u8_u32(s2.val[0]));
        vst1_u8(out + 3 * stride, vreinterpret_u8_u32(s3.val[0]));
        vst1_u8(out + 4 * stride, vreinterpret_u8_u32(s0.val[1]));
        vst1_u8(out + 5 * stride, vreinterpret_u8_u32(s1.val[1]));
        vst1_u8(out + 6 * stride, vreinterpret_u8_u32(s2.val[1]));
        vst1_u8(out + 7 * stride, vreinterpret_u8_u32(s3.val[1]));
    }
}
#define HAVE_NEON_IDCT 1
#endif

int kh1_mvd_scalar_idct; /* the C transform even with NEON (a test) */

static inline u8 clamp8(s32 v) { return (u8)(v < 0 ? 0 : v > 255 ? 255 : v); }

/* blk (raster, dequantised) to 8 x 8 samples at out; rows: a bit per row holding a non-zero coefficient
 * (bit 0 the first) */
static void idct_put(s16 *blk, u32 rows, u8 *out, int stride) {
    s32 ws[64];
    int r, c;
    if (rows == 1 && !(blk[1] | blk[2] | blk[3] | blk[4] | blk[5] | blk[6] | blk[7])) { /* DC only */
        u8 v = clamp8((blk[0] + 4) >> 3);
        for (r = 0; r < 8; r++, out += stride) memset(out, v, 8);
        return;
    }
#ifdef HAVE_NEON_IDCT
    if (!kh1_mvd_scalar_idct) {
        idct_neon(blk, out, stride);
        return;
    }
#endif
    for (r = 0; r < 8; r++) { /* the rows, to 2 more bits than the coefficients */
        const s16 *i = blk + 8 * r;
        s32 *o = ws + 8 * r;
        if (!(rows >> r & 1)) {
            o[0] = o[1] = o[2] = o[3] = o[4] = o[5] = o[6] = o[7] = 0;
            continue;
        }
        if (!(i[1] | i[2] | i[3] | i[4] | i[5] | i[6] | i[7])) {
            s32 v = i[0] * (1 << P1);
            o[0] = o[1] = o[2] = o[3] = o[4] = o[5] = o[6] = o[7] = v;
            continue;
        }
        {
            s32 a0, a1, a2, a3, a4, a5, a6, a7;
            IDCT_1D(i[0], i[1], i[2], i[3], i[4], i[5], i[6], i[7], 1 << (CB - P1 - 1), a0, a1, a2, a3, a4, a5,
                    a6, a7);
            o[0] = a0 >> (CB - P1);
            o[1] = a1 >> (CB - P1);
            o[2] = a2 >> (CB - P1);
            o[3] = a3 >> (CB - P1);
            o[4] = a4 >> (CB - P1);
            o[5] = a5 >> (CB - P1);
            o[6] = a6 >> (CB - P1);
            o[7] = a7 >> (CB - P1);
        }
    }
    for (c = 0; c < 8; c++) { /* the columns, to samples (the 2-D transform's 1/8 in the last shift) */
        const s32 *i = ws + c;
        s32 a0, a1, a2, a3, a4, a5, a6, a7;
        const int sh = CB + P1 + 3;
        if (!(i[8] | i[16] | i[24] | i[32] | i[40] | i[48] | i[56])) {
            u8 v = clamp8((i[0] + (1 << (P1 + 2))) >> (P1 + 3));
            for (r = 0; r < 8; r++) out[r * stride + c] = v;
            continue;
        }
        IDCT_1D(i[0], i[8], i[16], i[24], i[32], i[40], i[48], i[56], 1 << (sh - 1), a0, a1, a2, a3, a4, a5, a6,
                a7);
        out[c] = clamp8(a0 >> sh);
        out[stride + c] = clamp8(a1 >> sh);
        out[2 * stride + c] = clamp8(a2 >> sh);
        out[3 * stride + c] = clamp8(a3 >> sh);
        out[4 * stride + c] = clamp8(a4 >> sh);
        out[5 * stride + c] = clamp8(a5 >> sh);
        out[6 * stride + c] = clamp8(a6 >> sh);
        out[7 * stride + c] = clamp8(a7 >> sh);
    }
}

int kh1_mvd_picture(const u8 *pkt, int n, int w, int h, u8 *y, int ystride, u8 *cb, u8 *cr, int cstride) {
    s16 blk[64];
    s32 last_dc[3];
    u32 ctrl, pw, ph, len;
    int idp, ivf, qst, dtd, qscale = 1, mx, my, k;
    const u8 *scan;
    const AcCode *as, *al;
    Bits b;
    if (n < 16) return -3;
    pw = pkt[4] | pkt[5] << 8;
    ph = pkt[6] | pkt[7] << 8;
    len = rd32(pkt + 8);
    ctrl = rd32(pkt + 12);
    if ((int)pw != w || (int)ph != h || w & 15 || h & 15) return -1;
    if (ctrl & 0x800000) return -2; /* MP1 */
    if (len > (u32)(n - 16)) return -3;
    if (!tables_made) make_tables();
    idp = (int)(ctrl >> 16 & 3);
    scan = ctrl & 0x100000 ? scan_alternate : scan_zigzag;
    ivf = !!(ctrl & 0x200000);
    qst = !!(ctrl & 0x400000);
    dtd = pkt[2] & 1;
    as = ac_short[ivf];
    al = ac_long[ivf];
    last_dc[0] = last_dc[1] = last_dc[2] = 128 << idp;
    b.p = pkt + 16;
    b.end = pkt + 16 + len;
    b.buf = 0;
    b.left = 0;
    for (my = 0; my < h; my += 16)
        for (mx = 0; mx < w; mx += 16) {
            bits_fill(&b);
            if ((mx | my) && !bits_get(&b, 1)) return -3; /* macroblock_address_increment 1 */
            if (!bits_get(&b, 1)) {                         /* intra with a quantiser */
                if (!bits_get(&b, 1)) return -3;
                if (dtd) bits_skip(&b, 1);
                k = (int)bits_get(&b, 5);
                qscale = qst ? q_nonlinear[k] : k * 2;
            } else if (dtd)
                bits_skip(&b, 1);
            for (k = 0; k < 6; k++) {
                int cc = k < 4 ? 0 : k - 3, size, i = 0;
                u32 v, rows = 1;
                s32 dc, sum;
                if (b.p > b.end + 4) return -3; /* read past the stream */
                bits_fill(&b);
                v = bits_peek(&b, 10);
                size = dc_size[cc != 0][v];
                bits_skip(&b, dc_len[cc != 0][v]);
                dc = last_dc[cc];
                if (size) {
                    s32 diff = (s32)bits_get(&b, size);
                    if (diff < 1 << (size - 1)) diff -= (1 << size) - 1;
                    dc += diff;
                    last_dc[cc] = dc;
                }
                memset(blk, 0, sizeof blk);
                blk[0] = (s16)(dc << (3 - idp));
                sum = blk[0];
                for (;;) {
                    const AcCode *e;
                    s32 level, run, j;
                    bits_fill(&b);
                    v = bits_peek(&b, 16);
                    e = v >> 10 ? &as[v >> 8] : &al[v & 0x3FF];
                    if (!e->level) {
                        if (e->run == AC_EOB) {
                            bits_skip(&b, e->len);
                            break;
                        }
                        if (e->run != AC_ESC) return -3;
                        bits_skip(&b, 6);
                        run = (s32)bits_get(&b, 6);
                        level = (s32)bits_get(&b, 12);
                        if (level & 0x800) level -= 0x1000;
                        if (!(level & 0x7FF)) return -3; /* 0 and -2048 are forbidden */
                    } else {
                        bits_skip(&b, e->len);
                        run = e->run;
                        level = bits_get(&b, 1) ? -(s32)e->level : (s32)e->level;
                    }
                    i += run + 1;
                    if (i > 63) return -3;
                    j = scan[i];
                    if (level < 0) {
                        level = (-level * qscale * intra_matrix[j]) >> 4;
                        level = level > 2048 ? -2048 : -level;
                    } else {
                        level = (level * qscale * intra_matrix[j]) >> 4;
                        if (level > 2047) level = 2047;
                    }
                    blk[j] = (s16)level;
                    sum += level;
                    rows |= 1u << (j >> 3);
                }
                if (!(sum & 1)) { /* mismatch control */
                    blk[63] ^= 1;
                    rows |= 0x80;
                }
                if (k < 4)
                    idct_put(blk, rows, y + (my + (k >> 1) * 8) * ystride + mx + (k & 1) * 8, ystride);
                else
                    idct_put(blk, rows, (k == 4 ? cb : cr) + (my >> 1) * cstride + (mx >> 1), cstride);
            }
        }
    return 0;
}
