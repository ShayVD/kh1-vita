/* Stage 9: the overrides of the skeleton build's math (host/ovr/overrides.tsv, forms.h).  func_00163490 (skel.nostrict.c)
 * and the motion code call these per bone per frame: P21's Euler angles to the bone's matrix, the bone's matrix by
 * its parent's, its point through the parent's.  func_00162c5c is the game's asm, whose C is port code
 * (host/port/asm_c.c: kh1c_func_00162c5c, with func_00162c5c a weak alias of it); the other two are the game's C
 * (src/hand/vu0.c), weakened in its object by tools/vita/build.py. */
#include "ovr.h"
#include "forms.h"
#include "capture.h"

void kh1c_func_00162c5c(f32 (*d)[4], f32 (*a)[4], f32 (*b)[4]);
void kh1c_func_00162848(f32 *d, f32 (*m)[4], const f32 *v);
void kh1c_func_00162cd0(const f32 *rot, const f32 *t, f32 (*m)[4]);

OvrCosSin kh1_ovr_cs[4096];
u32 kh1_ovr_cs_n[2];

/* #235: forms.h's cos / sin memo is the game thread's alone, as libvu0.c's (no lock).  On the host each override that
 * reaches it (P21 here, the skeleton's pass in ik.c, the motion's joints in motion.c) says so once a call: the first
 * caller's thread owns it, calls from any other are counted (printed at the end by ovr.c; 0 is the only right answer) */
#ifndef KH1_VITA
#include <pthread.h>
u32 kh1_ovr_cs_calls, kh1_ovr_cs_foreign;
static pthread_t ovr_cs_owner;
void kh1_ovr_cs_thread(void) {
    pthread_t t = pthread_self();
    if (kh1_ovr_cs_calls++ == 0) ovr_cs_owner = t;
    else if (!pthread_equal(t, ovr_cs_owner)) kh1_ovr_cs_foreign++;
}
#endif

void func_00162c5c(f32 (*d)[4], f32 (*a)[4], f32 (*b)[4]) {
#ifndef KH1_VITA
    if (kh1_ovr_cap_on(OVR_MTXMUL)) {
        OvrCapMtxmul r;
        r.alias = (d == a) | (d == b) << 1;
        __builtin_memcpy(r.a, a, 64);
        __builtin_memcpy(r.b, b, 64);
        kh1c_func_00162c5c(d, a, b);
        __builtin_memcpy(r.d, d, 64);
        kh1_ovr_cap_put(OVR_MTXMUL, &r, sizeof r);
        return;
    }
#endif
    OVR_DISPATCH(OVR_MTXMUL, ovr_mtxmul(d, a, b), kh1c_func_00162c5c(d, a, b));
}

void func_00162848(f32 *d, f32 (*m)[4], const f32 *v) {
#ifndef KH1_VITA
    if (kh1_ovr_cap_on(OVR_APPLY1)) {
        OvrCapApply1 r;
        r.alias = d == v;
        __builtin_memcpy(r.m, m, 64);
        __builtin_memcpy(r.v, v, 16);
        kh1c_func_00162848(d, m, v);
        __builtin_memcpy(r.d, d, 16);
        kh1_ovr_cap_put(OVR_APPLY1, &r, sizeof r);
        return;
    }
#endif
    OVR_DISPATCH(OVR_APPLY1, ovr_apply1(d, m, v), kh1c_func_00162848(d, m, v));
}

void func_00162cd0(const f32 *rot, const f32 *t, f32 (*m)[4]) {
#ifndef KH1_VITA
    if (kh1_ovr_cap_on(OVR_P21)) {
        OvrCapP21 r;
        __builtin_memcpy(r.rot, rot, 12);
        __builtin_memcpy(r.t, t, 16);
        kh1c_func_00162cd0(rot, t, m);
        __builtin_memcpy(r.m, m, 64);
        kh1_ovr_cap_put(OVR_P21, &r, sizeof r);
        return;
    }
#endif
#ifndef KH1_VITA
    if (OVR_ON(OVR_P21)) kh1_ovr_cs_thread();
#endif
    OVR_DISPATCH(OVR_P21, ovr_p21(rot, t, m), kh1c_func_00162cd0(rot, t, m));
}
