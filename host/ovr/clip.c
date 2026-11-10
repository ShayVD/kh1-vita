/* Stage 9 round 2: the overrides of the eight-corner clip tests (host/ovr/overrides.tsv, forms.h ovr_clip8).
 * func_00107ab8 (src/hand/vu0.c, the game's VU0 asm, its C the port's) decides whether a box is on screen: 2 when
 * all eight corners are outside one x / y / -z plane, else 1 when one of the first seven is beyond +z, else 0.
 * grideff.c's func_00107548 calls it for each cell of the map's grid (up to 1,024) each frame, through the camera;
 * it was the top of Traverse Town's game-thread profile (18 % of the qemu-arm samples).  func_0024edf0 (port C in host/port/asm_c.c, the game's asm;
 * kh1c_func_0024edf0 with func_0024edf0 a weak alias) is the same test for objvis / ppp / the shadows / the rooms:
 * 255 when all eight are outside one plane (only while D_002BBDE0 is 3), else 0. */
#include "ovr.h"
#include "forms.h"
#include "capture.h"

s32 kh1c_func_00107ab8(s32 a0, s32 a1);
s32 kh1c_func_0024edf0(f32 (*m)[4], f32 (*p)[4]);
extern s32 D_002BBDE0;

static s32 clip8(f32 (*m)[4], f32 (*p)[4]) {
    u32 z, all = ovr_clip8(m, p, &z);
    if (z == 0)
        all |= 0x80;
    if (all & 0x2f)
        return 2;
    return !(all & 0x80);
}

static s32 cull8(f32 (*m)[4], f32 (*p)[4]) {
    u32 z;
    if (D_002BBDE0 != 3)
        return 0;
    return ovr_clip8(m, p, &z) & 0x2f ? 255 : 0;
}

#ifndef KH1_VITA
static void cap(int id, s32 ret, f32 (*m)[4], f32 (*p)[4]) {
    OvrCapClip8 r;
    __builtin_memset(&r, 0, sizeof r);
    r.ret = ret;
    __builtin_memcpy(r.m, m, sizeof r.m);
    __builtin_memcpy(r.p, p, sizeof r.p);
    kh1_ovr_cap_put(id, &r, sizeof r);
}
#endif

s32 func_00107ab8(s32 a0, s32 a1) {
    s32 r;
#ifndef KH1_VITA
    if (kh1_ovr_cap_on(OVR_CLIP8)) {
        r = kh1c_func_00107ab8(a0, a1);
        cap(OVR_CLIP8, r, (f32 (*)[4])a0, (f32 (*)[4])a1);
        return r;
    }
#endif
    OVR_DISPATCH(OVR_CLIP8, r = clip8((f32 (*)[4])a0, (f32 (*)[4])a1), r = kh1c_func_00107ab8(a0, a1));
    return r;
}

s32 func_0024edf0(f32 (*m)[4], f32 (*p)[4]) {
    s32 r;
#ifndef KH1_VITA
    if (D_002BBDE0 == 3 && kh1_ovr_cap_on(OVR_CULL8)) {
        r = kh1c_func_0024edf0(m, p);
        cap(OVR_CULL8, r, m, p);
        return r;
    }
#endif
    OVR_DISPATCH(OVR_CULL8, r = cull8(m, p), r = kh1c_func_0024edf0(m, p));
    return r;
}
