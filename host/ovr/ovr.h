/* Stage 9 (docs/native-plan.md): the port override table's runtime side.  host/ovr/overrides.tsv lists the game
 * functions a port build (the Vita, and the ARM Linux build) replaces by name; tools/vita/build.py makes each one
 * weak in the game's object and names the same matching C kh1c_<name>.  Each override here is the strong
 * definition: it runs its hand-written form when its bit of kh1_ovr_mask is set (config neon=MASK, host
 * KH1_HOST_NEON=MASK; every bit by default), else calls the matching C as before.
 *
 * kh1_ovr_prof (config neonprof=1, host KH1_HOST_NEONPROF=1) times 1 call in OVR_SAMPLE of each, either form, so
 * the watchdog can print each function's estimated ms a window (host/vita/main.c "neon:"). */
#ifndef KH1_OVR_H
#define KH1_OVR_H
#include "common.h"

/* the bits of kh1_ovr_mask, one per row of overrides.tsv (its second column) */
enum {
    OVR_P21,       /* func_00162cd0: VU0 microprogram P21, the Euler angles to a bone's matrix */
    OVR_MTXMUL,    /* func_00162c5c: a 4x4 product (the bone's local by its parent's) */
    OVR_APPLY1,    /* func_00162848: a point (w 1) through a matrix */
    OVR_AABB,      /* func_00115940: a map collision triangle against the query box */
    OVR_CLIP8,     /* func_00107ab8: a box's eight corners through a matrix, clipped (round 2) */
    OVR_CULL8,     /* func_0024edf0: the same test, all eight outside one plane (host/port/asm_c.c) */
    OVR_MDLDRAW,   /* func_001606d0: a model's draw, its bone matrices through the camera (mdldraw) */
    OVR_OBJWIN,    /* func_0010a4d8: objwin's quads, four vertices through a matrix and divided by w (round 3) */
    OVR_MDLGS,     /* func_0015fd20: a model's bone matrices copied into its GS packet (mdlgs) */
    OVR_NODES,     /* func_00116368: mapcoll's tree walk, each node's box against the query box */
    OVR_IK,        /* func_001636d0: the skeleton's pass, its plain bones in one piece (#217, host/ovr/ik.c) */
    OVR_MOTION,    /* func_001655e0: the motion's pose builder, its key curves inline (#225, host/ovr/motion.c) */
    OVR_MOFUSE,    /* (within OVR_MOTION) its joints' matrices and products in one piece (#235, host/ovr/motion.c) */
    OVR_WMPOSE,    /* wm_00f65480 / wm_00f5dd78: wm.x's Gummi bone pass and block matrices in one piece (#281, host/ovr/wmpose.c) */
    OVR_WMOBJ,     /* wm_00f3be50 / wm_00f29dc0 (and wm_00f5dd78's products): wm.x's Gummi object loop (#307, host/ovr/wmobj.c) */
    OVR_WMCURVE,   /* wm_00f37028, and the object loop's course curve: point and tangent from one search (#512, host/ovr/wmobj.c) */
    OVR_COUNT
};

extern u32 kh1_ovr_mask;
extern int kh1_ovr_prof;
extern u32 kh1_ovr_calls[OVR_COUNT], kh1_ovr_us[OVR_COUNT], kh1_ovr_timed[OVR_COUNT];
extern const char *const kh1_ovr_names[OVR_COUNT];
u32 kh1_ovr_now_us(void);
/* the host's KH1_HOST_NEON / KH1_HOST_NEONPROF (the Vita reads config.txt instead) */
void kh1_ovr_env(void);
#ifndef KH1_VITA
/* #235 (host/ovr/skel.c): an override about to use forms.h's cos / sin memo checks it is on the memo's thread */
void kh1_ovr_cs_thread(void);
#endif

#define OVR_SAMPLE 16
#define OVR_ON(id) (kh1_ovr_mask >> (id) & 1)

/* run NEON_CALL or C_CALL by the mask, timing 1 call in OVR_SAMPLE when kh1_ovr_prof is on */
#define OVR_DISPATCH(id, NEON_CALL, C_CALL)                                    \
    do {                                                                       \
        if (kh1_ovr_prof && (kh1_ovr_calls[id]++ & (OVR_SAMPLE - 1)) == 0) {    \
            u32 ovr_t0 = kh1_ovr_now_us();                                     \
            if (OVR_ON(id)) NEON_CALL; else C_CALL;                            \
            kh1_ovr_us[id] += kh1_ovr_now_us() - ovr_t0;                       \
            kh1_ovr_timed[id]++;                                               \
        } else if (OVR_ON(id))                                                 \
            NEON_CALL;                                                         \
        else                                                                   \
            C_CALL;                                                            \
    } while (0)

#endif
