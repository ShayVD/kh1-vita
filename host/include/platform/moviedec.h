/* The PS2 movie files' decoder (host/port/moviedec.c): dkmovie.x's six movies (movies.c's
 * func_0024b9a8: opn.dat ... ffx2.dat), files in KINGDOM.IMG on the user's own disc, decoded as the
 * PS2 player decoded them, so a port plays them straight from the disc image.  Portable C: no I/O,
 * the caller reads the bytes.  Not part of the PS2 build.
 *
 * The format (read from dkmovie.x, ovl/dkmovie/hand and the decode task func_00f23ae8):
 *   - a header of u32s: +0x08 width | height << 16, +0x0C the picture count, +0x24 the data offset
 *     less 0x30; from +0x30 one u32 per picture and one past the end: its chunk's offset from the
 *     data start;
 *   - a chunk is packets until its picture.  Type 4 is sound, [u8 4][..][s16 bytes at +4][u8 mode
 *     at +8][..] then the bytes: 6,400 stereo samples at 48 kHz (25 pairs of 256 left then 256
 *     right), mode 2 packed per 256-sample block (func_00f21a20 / func_00f21998), mode 1 none, any
 *     other raw.  Type 3 is the picture, [u8 3][..][u8 IDEC flags][..][u16 w][u16 h][u32 bytes]
 *     [u32 IPU_CTRL] then the IPU's IDEC stream: MPEG-2 intra macroblocks, no slices, ending in
 *     0x000001B0 (as Sony's .ipu files).
 * One sound packet comes every 4 pictures (6,400 / 4 = 1,600 samples a picture): 30 pictures a
 * second. */
#ifndef KH1_PLATFORM_MOVIEDEC_H
#define KH1_PLATFORM_MOVIEDEC_H

#include "common.h"

#define KH1_MVD_RATE 48000
#define KH1_MVD_FPS 30
#define KH1_MVD_SOUND_FRAMES 6400 /* stereo samples in a sound packet */
#define KH1_MVD_MAX_SOUND 4       /* sound packets kept from one chunk */

typedef struct {
    int width, height, pictures;
    u32 data; /* the data start: chunk offsets count from it */
} KH1MvdHeader;

typedef struct {
    int nsound;
    const u8 *sound[KH1_MVD_MAX_SOUND]; /* each packet's bytes */
    int sound_len[KH1_MVD_MAX_SOUND], sound_mode[KH1_MVD_MAX_SOUND];
    const u8 *picture; /* the type 3 packet, header included; 0 if the chunk has none */
    int picture_len;
} KH1MvdChunk;

/* the file's first 0x30 bytes: 0 when they look like a movie */
int kh1_mvd_header(const u8 *head, KH1MvdHeader *h);
/* a chunk's packets: 0, or -1 on a packet of an unknown type */
int kh1_mvd_chunk(const u8 *d, int n, KH1MvdChunk *c);
/* a sound packet to KH1_MVD_SOUND_FRAMES interleaved stereo samples; 0 for mode 1 (no sound) */
int kh1_mvd_sound(const u8 *src, int n, int mode, s16 *out);
/* a picture packet (a chunk's picture) to planar YCbCr 4:2:0: y (w x h, stride ystride), cb and cr
 * (w/2 x h/2, stride cstride).  0, or a negative error: -1 a size not the header's, -2 a stream the
 * decoder does not take (MPEG-1 mode), -3 a broken stream */
int kh1_mvd_picture(const u8 *pkt, int n, int w, int h, u8 *y, int ystride, u8 *cb, u8 *cr, int cstride);

#endif
