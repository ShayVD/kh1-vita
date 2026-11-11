/* Stage 9 round 3 (docs/native-plan.md): two overrides on the draw side (host/ovr/overrides.tsv, forms.h).
 * - func_0010a4d8 (src/hand/vu0.c, the game's VU0 asm, its C the port's), bit 7: objwin.c's window quads, four
 *   vertices through a matrix, divided by w, their colours scaled and their positions to 12.4 fixed point
 *   (ovr_objwin).  2.1 % of the game thread's qemu-arm samples in the Destiny Islands room.
 * - func_0015fd20 (src/model/mdlgs.nostrict.c), bit 8: a model's bone matrices copied into its GS packet in qwords
 *   in place of words (ovr_mdlgs).  3.6 % in the room, 2.7 % in Traverse Town (qemu-arm). */
#include "ovr.h"
#include "forms.h"
#include "capture.h"

void kh1c_func_0010a4d8(s32 a0, s32 a1, s32 a2, s32 a3, s32 a4, s32 a5, s32 a6);
u32 *kh1c_func_0015fd20(u32 *p, u8 *src, s32 f1, s32 f2, s32 base);

void func_0010a4d8(s32 a0, s32 a1, s32 a2, s32 a3, s32 a4, s32 a5, s32 a6) {
#ifndef KH1_VITA
    if (a4 >= 1 && a4 <= 4 && kh1_ovr_cap_on(OVR_OBJWIN)) {
        OvrCapObjwin r;
        __builtin_memset(&r, 0, sizeof r);
        r.n = a4;
        __builtin_memcpy(r.m, (void *)a1, 64);
        __builtin_memcpy(r.v, (void *)a2, 16 * a4);
        __builtin_memcpy(r.c, (void *)a3, 16 * a4);
        __builtin_memcpy(r.o, (void *)a5, 8);
        __builtin_memcpy(r.k, (void *)a6, 16);
        kh1c_func_0010a4d8(a0, a1, a2, a3, a4, a5, a6);
        __builtin_memcpy(r.d, (void *)a0, 48 * a4);
        kh1_ovr_cap_put(OVR_OBJWIN, &r, sizeof r);
        return;
    }
#endif
    OVR_DISPATCH(OVR_OBJWIN,
                 ovr_objwin((u8 *)a0, (f32 (*)[4])a1, (const f32 *)a2, (const f32 *)a3, a4, (const f32 *)a5, (const f32 *)a6),
                 kh1c_func_0010a4d8(a0, a1, a2, a3, a4, a5, a6));
}

u32 *func_0015fd20(u32 *p, u8 *src, s32 f1, s32 f2, s32 base) {
    u32 *r;
    OVR_DISPATCH(OVR_MDLGS, r = ovr_mdlgs(p, src, f1, f2, base), r = kh1c_func_0015fd20(p, src, f1, f2, base));
    return r;
}
