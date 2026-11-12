/* 2026-11-12 (stage7-texsrc): the loose textures' conversions (a texture with no cache entry and no target, read from
 * GS memory and converted by the GPU thread), counted for the watchdog's line, the first big ones' TEX0 logged with
 * what GS memory says of their pages.  The 0.3.0 beach cutscene converted 57 MiB a window this way (one 1024 x 1024
 * texture a frame).  Included by vitagl.c and gxm.c (one of them in a build). */
#ifndef KH1_LOOSELOG_H
#define KH1_LOOSELOG_H
void kh1_vita_log(const char *fmt, ...);
u32 kh1_gsmem_tex_target(u32 lo, u32 hi);
volatile u32 kh1_loose_n, kh1_loose_kib; /* conversions, their texels' KiB (4 bytes a texel) */
static void kh1_loose_note(u32 lo, u32 hi, u32 texels, u32 old_stamp, u32 stamp, u32 frame) {
    static u32 logged, seen_lo[8], seen_hi[8], seen_n[8];
    u32 i;
    kh1_loose_n++;
    kh1_loose_kib += texels >> 8;
    if (texels < 64 * 1024 || logged >= 24) return;
    for (i = 0; i < 8 && seen_n[i] && (seen_lo[i] != lo || seen_hi[i] != hi); i++) ;
    if (i == 8) return;
    seen_lo[i] = lo;
    seen_hi[i] = hi;
    if (++seen_n[i] > 3) return;
    logged++;
    kh1_vita_log("kh1-loose: frame %u: TEX0 %08x %08x (TBP %04x TBW %u PSM %02x %ux%u) converted from GS memory, key %08x -> "
                 "%08x, GS memory's target for its pages %u\n", frame, lo, hi, lo & 0x3FFF, lo >> 14 & 63, lo >> 20 & 63,
                 1u << (lo >> 26 & 15), 1u << ((lo >> 30 | hi << 2) & 15), old_stamp, stamp, kh1_gsmem_tex_target(lo, hi));
}
#endif
