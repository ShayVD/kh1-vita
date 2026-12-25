/* #281 (docs/gummi-flight-profile.md, candidate 4): the overrides of two wm.x functions (host/ovr/overrides.tsv, bit 13,
 * "wmpose"), the Gummi flight's matrix work.  The rows name them wm_00f65480 / wm_00f5dd78, as tools/host/ovlnative.py
 * renames the overlay's functions; tools/host/census.py's link step weakens them in the overlay's objects and names the
 * matching C kh1c_wm_<addr> (for the Vita and the ARM Linux build too).  neon= without bit 13 (0x1fff) calls the game's
 * code instead.
 *
 * wm_00f65480 (ovl/wm/hand/func_00f65480.c), a Gummi model's bone pass.  For each bone the game builds
 * Rz(Ry(Rx(unit))) with three sceVu0RotMatrix* calls (each a full 4x4 product), then a TransMatrix, a MulMatrix and a
 * CopyMatrix; then, by the parent, two 4x4 products.  Here:
 *
 *   - the rotation straight from its three cos / sin pairs (wp_rot below).  Every lane of the game's products is a
 *     four-term sum whose last term is a +0 (a zero row lane by a +0 or a 1 by a zero), so its result is the nonzero
 *     terms' sum, or +0 where that sum is a zero: x + 0.0f, which is what wp_rot writes.  The full derivation is at
 *     wp_rot; it holds for every finite angle, zeros of either sign included.
 *   - the translation as row 3 (TransMatrix on the unit matrix is +0 + pos, then the product by the rotation leaves
 *     the rotation's rows and that row as they are), and m2 the same rotation with row 3 (0, 0, 0, 1).
 *   - the m2 parent product as 3x3: both factors are rotation-only (rows 0-2 lane 3 +0, row 3 (0, 0, 0, 1)), so each
 *     lane of rows 0-2 is the three-term sum plus a +0, lane 3 +0 and row 3 unchanged.  The m product (rows 0-2 with
 *     the parent's translation's +0 multiples, row 3 the full sum) is forms.h's ovr_mtxmul, the game's own product.
 *
 * cosf / sinf come from forms.h's memo (libm's results, as libvu0.c's own memo gives).  The products are scalar VFP here
 * where the game's are NEON, so a denormal operand or result can differ (NEON flushes it to a zero of its sign):
 * forms.h's tolerance.  A parent at or past the bone count (never seen) takes the game's 4x4 product.
 *
 * wm_00f5dd78: the game builds a constant RotX(3.141592503) on the unit matrix (not quite a sign flip: sinf of the
 * float nearest pi is 1.5e-7) and makes four 4x4 products.  Here the rotation is computed once, by the same derivation,
 * and the products are ovr_mtxmul inline.  With bit 14 too (#307) it is wb_form2, two products and a half.
 *
 * Check mode (host KH1_HOST_WMCHECK=1): each call first runs the game's code on the same inputs (wm_00f65480's with its
 * header's part count set to 0 for that call, so its draw calls run once, from this form), keeps what it wrote (every
 * bone's m and m2; wm_00f5dd78's four matrices), puts the inputs back, runs this form and compares the bytes.  The
 * counts of calls compared and that differ (must be 0) are printed at the end.  KH1_HOST_WMCHECK=2 is #307's mutant
 * (wmobj.c): one lane's last bit changed in wb_form2, so every block call must differ. */
#include "common.h"
#include "ovr.h"
#include "forms.h"
#include "wv.h"

typedef f32 WpMtx[4][4] __attribute__((aligned(16)));
typedef struct { f32 rot[4]; f32 pos[4]; f32 sc[4]; s32 parent; u8 pad34[12]; } WpBone;
typedef struct { s32 count; s32 off; u8 pad8[32]; } WpPart;
typedef struct { s32 off; s32 bone; u8 pad8[32]; } WpEnt;
typedef struct { u8 pad0[16]; WpMtx m; WpMtx m2; } WpWork;
typedef struct { u8 pad0[0x90]; s32 nbones; s32 bones; s32 nparts; s32 parts; } WpHdr;
typedef struct { u8 chan; u8 pad[3]; void *curve; } WpKey;
typedef struct { u16 bone; u16 nkeys; u8 pad4[4]; WpKey *keys; } WpTrack;
typedef struct { u8 pad0[8]; u32 count; WpTrack *tracks; } WpAnm;
typedef struct { f32 rot[4]; f32 pos[4]; f32 sc[4]; } WpPose;

extern u32 wm_D_00FB1144;
f32 wm_00f64d48(void *, f32);
void *wm_00f66640(void *, s32, WpWork *, s32, void *, s32);
WpWork *kh1c_wm_00f65480(void **out, s32 a1, WpWork *w, s32 *arg3, WpHdr *h, WpAnm *an, s32 *arg5, f32 time);
void func_001bbbd0(WpMtx, s32);
void func_001bbce0(WpMtx, s32);
void kh1c_wm_00f5dd78(WpMtx arg0, WpMtx arg1, WpMtx arg2, WpMtx arg3, s32 arg4);

/* the bones posed here, over the run (neonprof=1's coverage line; its "wmpose" calls are both functions' calls) */
u32 kh1_ovr_wp_bones, kh1_ovr_wp_parents, kh1_ovr_wp_blocks;

/* A bone's m and m2 from its angles and position, as the game's RotX / RotY / RotZ on the unit matrix, TransMatrix,
 * MulMatrix and CopyMatrix leave them.  A product's lane j of row i is ((b0 r0j + b1 r1j) + b2 r2j) + b3 r3j (libvu0.c's
 * vu0_apply).  Write p(x) = x + 0.0f (x itself, or +0 for a zero of either sign).  In every product below b3 r3j is a
 * +0 (b3 is a +0 for rows 0-2 and r3 is (0, 0, 0, 1); row 3 is (+0, +0, +0, 1)), so each lane is p of its first three
 * terms, and a sum of terms that are all zeros is +0 by then.
 *   A = unit Rx:  (1, 0, 0, 0)  (0, cx, p(sx), 0)  (0, p(-sx), cx, 0)  (0, 0, 0, 1)   (cosf is never a zero)
 *   B = A Ry:     (cy, 0, p(-sy), 0)  (p(sx' sy), cx, p(sx' cy), 0)  (p(cx sy), nsx', p(cx cy), 0)  (0, 0, 0, 1)
 *                 with sx' = p(sx), nsx' = p(-sx): e.g. B1's lane 0 is (0 cy + cx 0) + sx' sy, zeros but for the last
 *   C = B Rz:     row i (p(bi0 cz + bi1 (-sz)), p(bi0 sz + bi1 cz), bi2, 0) for i < 3, row 3 (0, 0, 0, 1)
 * TransMatrix(t, unit, pos) gives row 3 (p(pos.x), p(pos.y), p(pos.z), 1); MulMatrix(m, t, C) keeps C's rows 0-2 (each
 * lane one nonzero term or a +0 plus zeros) and gives row 3 = t's row 3. */
static __inline__ void wp_rot(WpWork *w, f32 rx, f32 ry, f32 rz, const f32 *pos) {
    f32 cx, sx, cy, sy, cz, sz, nsz, sx1, nsx1;
    f32 b[3][3];
    s32 i;
    ovr_cossin(rx, &cx, &sx);
    ovr_cossin(ry, &cy, &sy);
    ovr_cossin(rz, &cz, &sz);
    nsz = -sz;
    sx1 = sx + 0.0f;
    nsx1 = -sx + 0.0f;
    b[0][0] = cy;
    b[0][1] = 0.0f;
    b[0][2] = -sy + 0.0f;
    b[1][0] = sx1 * sy + 0.0f;
    b[1][1] = cx;
    b[1][2] = sx1 * cy + 0.0f;
    b[2][0] = cx * sy + 0.0f;
    b[2][1] = nsx1;
    b[2][2] = cx * cy + 0.0f;
    for (i = 0; i < 3; i++) {
        f32 c0 = b[i][0] * cz + b[i][1] * nsz + 0.0f;
        f32 c1 = b[i][0] * sz + b[i][1] * cz + 0.0f;
        w->m[i][0] = w->m2[i][0] = c0;
        w->m[i][1] = w->m2[i][1] = c1;
        w->m[i][2] = w->m2[i][2] = b[i][2];
        w->m[i][3] = w->m2[i][3] = 0.0f;
    }
    w->m[3][0] = pos[0] + 0.0f;
    w->m[3][1] = pos[1] + 0.0f;
    w->m[3][2] = pos[2] + 0.0f;
    w->m[3][3] = 1.0f;
    w->m2[3][0] = 0.0f;
    w->m2[3][1] = 0.0f;
    w->m2[3][2] = 0.0f;
    w->m2[3][3] = 1.0f;
}

/* m2 = the parent's m2 by the bone's (both rotation-only): rows 0-2 the 3x3 product, each lane p of its three terms;
 * lane 3 and row 3 stay (+0 and (0, 0, 0, 1)).  Every load before a store (the parent may be the bone). */
static __inline__ void wp_mul3(WpMtx d, WpMtx a) {
#ifdef OVR_NEON
    float32x4_t a0 = vld1q_f32(a[0]), a1 = vld1q_f32(a[1]), a2 = vld1q_f32(a[2]);
    float32x4_t b0 = vld1q_f32(d[0]), b1 = vld1q_f32(d[1]), b2 = vld1q_f32(d[2]);
    const float32x4_t z = vdupq_n_f32(0.0f);
#define WP_ROW(bi)                                                                                              \
    vaddq_f32(vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(a0, vget_low_f32(bi), 0), a1, vget_low_f32(bi), 1), a2, \
                             vget_high_f32(bi), 0),                                                              \
              z)
    float32x4_t r0 = WP_ROW(b0), r1 = WP_ROW(b1), r2 = WP_ROW(b2);
#undef WP_ROW
    vst1q_f32(d[0], r0);
    vst1q_f32(d[1], r1);
    vst1q_f32(d[2], r2);
#else
    f32 ma[3][4], r[3][4];
    s32 i, j;
    for (i = 0; i < 3; i++)
        for (j = 0; j < 4; j++)
            ma[i][j] = a[i][j];
    for (i = 0; i < 3; i++) {
        f32 x = d[i][0], y = d[i][1], z = d[i][2];
        for (j = 0; j < 4; j++)
            r[i][j] = ma[0][j] * x + ma[1][j] * y + ma[2][j] * z + 0.0f;
    }
    for (i = 0; i < 3; i++)
        for (j = 0; j < 4; j++)
            d[i][j] = r[i][j];
#endif
}

/* the bone pass's matrices: the game's first three loops (ovl/wm/hand/func_00f65480.c), in its order */
static void wp_pose(WpWork *w, WpHdr *hh, WpAnm *an, f32 time) {
    WpBone *b = (WpBone *)((u8 *)hh + hh->bones);
    WpPose ps;
    s32 i, j, k, n = hh->nbones;
    for (i = 0; i < n; i++)
        wp_rot(&w[i], b[i].rot[0], b[i].rot[1], b[i].rot[2], b[i].pos);
    kh1_ovr_wp_bones += n > 0 ? n : 0;
    if (an) {
        WpPose *pp = &ps;
        WpTrack *tr;
        ps.rot[3] = 1.0f;
        ps.pos[3] = 1.0f;
        ps.sc[3] = 1.0f;
        for (i = 0, tr = an->tracks; i < (s32)an->count; i++, tr++) {
            s32 bone = tr->bone;
            WpKey *ky;
            pp->rot[0] = b[bone].rot[0];
            pp->rot[1] = b[bone].rot[1];
            pp->rot[2] = b[bone].rot[2];
            pp->pos[0] = b[bone].pos[0];
            pp->pos[1] = b[bone].pos[1];
            pp->pos[2] = b[bone].pos[2];
            pp->sc[0] = b[bone].sc[0];
            pp->sc[1] = b[bone].sc[1];
            pp->sc[2] = b[bone].sc[2];
            for (j = 0, ky = tr->keys; j < tr->nkeys; j++, ky++)
                ((f32 *)pp)[ky->chan] = wm_00f64d48(ky->curve, time);
            for (k = 0; k < 3; k++) {
                while (ps.rot[k] > 180.0f) ps.rot[k] -= 360.0f;
                while (ps.rot[k] < -180.0f) ps.rot[k] += 360.0f;
                ps.rot[k] = ps.rot[k] * 3.1415926f / 180.0f;
            }
            wp_rot(&w[bone], ps.rot[0], ps.rot[1], ps.rot[2], ps.pos);
        }
    }
    for (i = 0; i < n; i++) {
        s32 p = b[i].parent;
        if (p >= 0) {
            if (p < n) {
                wp_mul3(w[i].m2, w[p].m2);
                kh1_ovr_wp_parents++;
            } else
                ovr_mtxmul(w[i].m2, w[p].m2, w[i].m2);
            ovr_mtxmul(w[i].m, w[p].m, w[i].m);
        }
    }
}

/* the game's last loop: each part's entries drawn through func_00f66640 */
static WpWork *wp_draw(void **out, s32 a1, WpWork *w, s32 *arg3, WpHdr *hh, s32 *arg5) {
    WpPart *pt = (WpPart *)((u8 *)hh + hh->parts);
    s32 i, j;
    for (j = 0; j < hh->nparts; j++, pt++) {
        s32 tt = 0;
        WpEnt *e;
        if (arg3) tt = arg3[j];
        e = (WpEnt *)((u8 *)hh + pt->off);
        for (i = 0; i < pt->count; i++, e++) {
            if (wm_D_00FB1144 & (1 << i))
                out[j] = wm_00f66640(out[j], a1, &w[e->bone], tt, (u8 *)hh + e->off, arg5[j]);
        }
    }
    return &w[hh->nbones];
}

static WpWork *wp_form(void **out, s32 a1, WpWork *w, s32 *arg3, WpHdr *h, WpAnm *an, s32 *arg5, f32 time) {
    wp_pose(w, h, an, time);
    return wp_draw(out, a1, w, arg3, h, arg5);
}

/* wm_00f5dd78's RotX(3.141592503) on the unit matrix (A above with that angle), computed once */
static WpMtx wb_rx;
static int wb_rx_ok;
static void wb_rx_make(void) {
    f32 c, s;
    ovr_cossin(3.141592503f, &c, &s);
    __builtin_memset(wb_rx, 0, sizeof wb_rx);
    wb_rx[0][0] = 1.0f;
    wb_rx[1][1] = c;
    wb_rx[1][2] = s + 0.0f;
    wb_rx[2][1] = -s + 0.0f;
    wb_rx[2][2] = c;
    wb_rx[3][3] = 1.0f;
    wb_rx_ok = 1;
}

/* #307 (neon= bit 14, "wmobj"): the four products as two and a half.
 *
 * func_001bbbd0's matrix R depends on the piece's turn alone (three axis numbers, 12 bits) and a constant table, so
 * M = R x RotX(pi), the first product, is kept by the turn (a ship has a few of the 24).  N, func_001bbce0's, is a
 * translation: rows 0-2 of the unit matrix and row 3 (x, y, z, 1).  Row i < 3 of N by M is
 * ((N0 mi0 + N1 mi1) + N2 mi2) + N3 mi3 with mi3 a +0: the three-term sum depends on the turn alone and is kept too,
 * and the last term, a zero of N3's lane's sign, is added as the game adds it (it turns a -0 into +0 or leaves it).
 * Row 3 of M is (0, 0, 0, 1), its lanes +0, so N by it is N3 + 0.  Then the camera's product, in registers. */
#define WB_TURNS 64
static struct { u32 key; WpMtx m; WpMtx n; } wb_turn[WB_TURNS] __attribute__((aligned(16)));
u32 kh1_ovr_wb_made; /* turns made (the rest found) */
static int wb_mut; /* the check mode's mutant (KH1_HOST_WMCHECK=2) */
static void wb_form2(WpMtx arg0, WpMtx arg1, WpMtx arg2, WpMtx arg3, s32 arg4) {
    u32 turn = *(u16 *)(arg4 + 2) & 0xFFF, h = (turn ^ turn >> 5) & (WB_TURNS - 1);
    WpMtx n;
    WM c;
    WV n3, z;
    s32 i;
    if (!wb_rx_ok) wb_rx_make();
    if (wb_turn[h].key != turn + 1) {
        static const f32 e[3][4] __attribute__((aligned(16))) = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } };
        func_001bbbd0(wb_turn[h].m, arg4);
        ovr_mtxmul(wb_turn[h].m, wb_turn[h].m, wb_rx);
        for (i = 0; i < 3; i++)
            wv_st(wb_turn[h].n[i], wv_row3(wv_ld(e[0]), wv_ld(e[1]), wv_ld(e[2]), wv_ld(wb_turn[h].m[i])));
        wb_turn[h].key = turn + 1;
        kh1_ovr_wb_made++;
    }
    func_001bbce0(n, arg4);
    wm_st(arg1, wm_mul(wm_ld(arg3), wm_ld(wb_turn[h].m)));
    n3 = wv_ld(n[3]);
    z = wv_scale(n3, 0.0f);
    c = wm_ld(arg2);
    wv_st(arg0[0], wm_row(c, wv_add(wv_ld(wb_turn[h].n[0]), z)));
    wv_st(arg0[1], wm_row(c, wv_add(wv_ld(wb_turn[h].n[1]), z)));
    wv_st(arg0[2], wm_row(c, wv_add(wv_ld(wb_turn[h].n[2]), z)));
    wv_st(arg0[3], wm_row(c, n3));
    if (wb_mut) ((u32 *)arg0)[0] ^= 1;
    kh1_ovr_wp_blocks++;
}

static void wb_form(WpMtx arg0, WpMtx arg1, WpMtx arg2, WpMtx arg3, s32 arg4) {
    WpMtx m, n;
    if (OVR_ON(OVR_WMOBJ)) {
        wb_form2(arg0, arg1, arg2, arg3, arg4);
        return;
    }
    func_001bbbd0(m, arg4);
    func_001bbce0(n, arg4);
    if (!wb_rx_ok) wb_rx_make();
    __builtin_memcpy(arg0, wb_rx, 64);
    ovr_mtxmul(m, m, arg0);
    ovr_mtxmul(arg1, arg3, m);
    ovr_mtxmul(arg0, n, m);
    ovr_mtxmul(arg0, arg2, arg0);
    kh1_ovr_wp_blocks++;
}

#ifndef KH1_VITA
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int wp_check = -1;
static u32 wp_checked, wp_differ, wp_skipped, wb_checked, wb_differ;
static void wp_report(void) {
    if (wp_check)
        printf("kh1-host: wmcheck: %u bone passes compared, %u differ, %u skipped (too large to keep); %u block calls "
               "compared, %u differ\n", wp_checked, wp_differ, wp_skipped, wb_checked, wb_differ);
    printf("kh1-host: wmpose (neon bit 13%s): %u bones posed, %u parent products as 3x3, %u block matrices\n",
           OVR_ON(OVR_WMPOSE) ? "" : ", off", kh1_ovr_wp_bones, kh1_ovr_wp_parents, kh1_ovr_wp_blocks);
}
static void wp_init(void) {
    if (wp_check < 0) {
        const char *e = getenv("KH1_HOST_WMCHECK");
        wp_check = e && atoi(e);
        wb_mut = e && atoi(e) == 2;
        atexit(wp_report);
    }
}
#define WP_MAX 1024
static WpWork wp_in[WP_MAX], wp_c[WP_MAX];
/* the first matrix that differs, or -1 */
static int wp_diff(const WpWork *a, const WpWork *b, s32 n, const char **what) {
    s32 i;
    for (i = 0; i < n; i++) {
        if (memcmp(a[i].m, b[i].m, 64)) { *what = "m"; return i; }
        if (memcmp(a[i].m2, b[i].m2, 64)) { *what = "m2"; return i; }
    }
    return -1;
}
#endif

WpWork *wm_00f65480(void **out, s32 a1, WpWork *w, s32 *arg3, WpHdr *h, WpAnm *an, s32 *arg5, f32 time) {
    WpWork *r;
#ifndef KH1_VITA
    wp_init();
    if (OVR_ON(OVR_WMPOSE)) kh1_ovr_cs_thread(); /* (forms.h's cos / sin memo) */
    if (wp_check && OVR_ON(OVR_WMPOSE)) {
        s32 n = h->nbones, np = h->nparts, d;
        const char *what = "";
        if (n < 0 || n > WP_MAX) {
            if (!wp_skipped++) printf("kh1-host: wmcheck: a bone pass too large to keep (%d bones)\n", n);
            return wp_form(out, a1, w, arg3, h, an, arg5, time);
        }
        memcpy(wp_in, w, n * sizeof(WpWork));
        h->nparts = 0; /* the game's matrices only: its draw calls run once, below */
        kh1c_wm_00f65480(out, a1, w, arg3, h, an, arg5, time);
        h->nparts = np;
        memcpy(wp_c, w, n * sizeof(WpWork));
        memcpy(w, wp_in, n * sizeof(WpWork));
        wp_pose(w, h, an, time);
        wp_checked++;
        d = wp_diff(w, wp_c, n, &what);
        if (d >= 0 && wp_differ++ < 4) {
            const u32 *x = (const u32 *)(*what == 'm' && what[1] ? w[d].m2 : w[d].m),
                      *y = (const u32 *)(*what == 'm' && what[1] ? wp_c[d].m2 : wp_c[d].m);
            int k;
            printf("kh1-host: wmcheck: a bone pass differs (%d bones, anim %s): bone %d's %s:", n, an ? "yes" : "no", d,
                   what);
            for (k = 0; k < 16; k++)
                if (x[k] != y[k]) printf(" [%d] %08x / game %08x", k, x[k], y[k]);
            printf("\n");
        }
        return wp_draw(out, a1, w, arg3, h, arg5);
    }
#endif
    OVR_DISPATCH(OVR_WMPOSE, r = wp_form(out, a1, w, arg3, h, an, arg5, time),
                 r = kh1c_wm_00f65480(out, a1, w, arg3, h, an, arg5, time));
    return r;
}

void wm_00f5dd78(WpMtx arg0, WpMtx arg1, WpMtx arg2, WpMtx arg3, s32 arg4) {
#ifndef KH1_VITA
    wp_init();
    if (OVR_ON(OVR_WMPOSE)) kh1_ovr_cs_thread();
    if (wp_check && OVR_ON(OVR_WMPOSE)) {
        WpMtx in[4], got[4];
        f32 (*a[4])[4];
        int i;
        a[0] = arg0, a[1] = arg1, a[2] = arg2, a[3] = arg3;
        for (i = 0; i < 4; i++) memcpy(in[i], a[i], 64);
        kh1c_wm_00f5dd78(arg0, arg1, arg2, arg3, arg4);
        for (i = 0; i < 4; i++) memcpy(got[i], a[i], 64);
        for (i = 0; i < 4; i++) memcpy(a[i], in[i], 64);
        wb_form(arg0, arg1, arg2, arg3, arg4);
        wb_checked++;
        for (i = 0; i < 4; i++)
            if (memcmp(got[i], a[i], 64)) {
                if (wb_differ++ < 4) printf("kh1-host: wmcheck: a block call differs (matrix %d)\n", i);
                break;
            }
        return;
    }
#endif
    OVR_DISPATCH(OVR_WMPOSE, wb_form(arg0, arg1, arg2, arg3, arg4), kh1c_wm_00f5dd78(arg0, arg1, arg2, arg3, arg4));
}
