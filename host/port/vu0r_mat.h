/* Included after vu_fmac in vu0r_ops.h. Keep ACC's penultimate sum, aliases,
 * and separate multiply/add rounding exactly as the original instructions. */
#ifndef KH1_VU0R_MAT_H
#define KH1_VU0R_MAT_H
#include "platform/vu0r_native.h"
#if defined(__ARM_NEON) && !defined(KH1_VU0R_SCALAR)
#include <arm_neon.h>
static __inline__ uint32x4_t vr_mat_bad(float32x4_t x) {
    uint32x4_t a=vandq_u32(vreinterpretq_u32_f32(x),vdupq_n_u32(0x7fffffffu));
    /* Zero or 2^-30 <= abs(x) <= 2^30. Products and every partial sum
     * remain normal or zero, even after cancellation. No NaN policy/FZ
     * differences between VFP and NEON can affect this domain. */
    return vandq_u32(vmvnq_u32(vceqq_u32(a,vdupq_n_u32(0))),
        vcgtq_u32(vsubq_u32(a,vdupq_n_u32(0x30800000u)),vdupq_n_u32(0x1e000000u)));
}
#endif
static __inline__ void vu_mat(int n,int d,int x,int a,int b,int c,int e) {
#if defined(__ARM_NEON) && !defined(KH1_VU0R_SCALAR)
    if(kh1_vu0r_mat) {
        unsigned int fpscr;
        float32x4_t v=vld1q_f32(VF(x)),m0=vld1q_f32(VF(a)),m1=vld1q_f32(VF(b)),m2=vld1q_f32(VF(c));
        float32x4_t m3=n==4?vld1q_f32(VF(e)):vdupq_n_f32(0.0f),sum,out;
        uint32x4_t bad=vorrq_u32(vr_mat_bad(v),vorrq_u32(vr_mat_bad(m0),vr_mat_bad(m1)));
        uint64x2_t bits;
        bad=vorrq_u32(bad,vorrq_u32(vr_mat_bad(m2),vr_mat_bad(m3)));
        bits=vreinterpretq_u64_u32(bad);
        __asm__ volatile("vmrs %0, fpscr" : "=r"(fpscr));
        if(!(vgetq_lane_u64(bits,0)|vgetq_lane_u64(bits,1)) && !(fpscr&(3u<<22))) {
            sum=vmulq_n_f32(m0,vgetq_lane_f32(v,0));
            sum=vaddq_f32(sum,vmulq_n_f32(m1,vgetq_lane_f32(v,1)));
            if(n==4) {
                sum=vaddq_f32(sum,vmulq_n_f32(m2,vgetq_lane_f32(v,2)));
                out=vaddq_f32(sum,vmulq_n_f32(m3,vgetq_lane_f32(v,3)));
            } else out=vaddq_f32(sum,vmulq_n_f32(m2,vgetq_lane_f32(v,2)));
            vst1q_f32(PlatVu0.acc,sum);
            if(d>0)vst1q_f32(VF(d),out);
            kh1_vu0r_mat_native++;
            return;
        }
    }
#endif
    kh1_vu0r_mat_fallback++;
    vu_fmac(PLAT_VU0_MUL,-1,15,a,x,0,0);
    vu_fmac(PLAT_VU0_MADD,-1,15,b,x,1,0);
    vu_fmac(PLAT_VU0_MADD,n==4?-1:d,15,c,x,2,0);
    if(n==4)vu_fmac(PLAT_VU0_MADD,d,15,e,x,3,0);
}
#endif
