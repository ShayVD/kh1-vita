/* Stage 9: the override of mapcoll.c's func_00115940 (host/ovr/overrides.tsv, forms.h ovr_aabb_keep): a collision
 * triangle (or quad) of the map against the query box, kept in the hit list D_002BD250 when it may touch.  The tree
 * walk func_00116368 calls it for every triangle of every node the box reaches, on each query. */
#include "ovr.h"
#include "forms.h"
#include "capture.h"

typedef struct {
    s16 v[4];
    s16 n;
    u8 act, id;
    u32 d, f;
} OvrTri; /* include/data/pieces/D_002A6238.h's Ent20_2a6238 (20 bytes) */
typedef struct {
    f32 x[3];
} OvrVtx; /* D_002A624C.h's Vec3_2a624c */
typedef struct {
    f32 mn[3][4];
    f32 mx[3][4];
} OvrBox; /* D_002C1260.h's Box_2c1260 */
extern OvrTri *D_002A6238;
extern OvrVtx *D_002A624C;
extern OvrBox D_002C1260;
extern s32 D_002BD250[0x800];
extern s32 D_002C12C4;
void kh1c_func_00115940(s32 id);

static void aabb(s32 id) {
    OvrTri *t = &D_002A6238[id];
    const u16 *q = (const u16 *)t->v;
    s32 quad = t->v[3] != -1 && t->v[3] != -2;
    const OvrVtx *v = D_002A624C;
    if (ovr_aabb_keep(v[q[0]].x, v[q[1]].x, v[q[2]].x, quad ? v[q[3]].x : v[q[0]].x, quad,
                      (const f32 (*)[4])D_002C1260.mn, (const f32 (*)[4])D_002C1260.mx))
        D_002BD250[D_002C12C4++] = id;
}

void func_00115940(s32 id) {
#ifndef KH1_VITA
    if (kh1_ovr_cap_on(OVR_AABB)) {
        OvrCapAabb r;
        OvrTri *t = &D_002A6238[id];
        const u16 *q = (const u16 *)t->v;
        s32 n0 = D_002C12C4, i;
        r.quad = t->v[3] != -1 && t->v[3] != -2;
        for (i = 0; i < 4; i++) {
            const OvrVtx *p = &D_002A624C[q[i < 3 || r.quad ? i : 0]];
            r.p[i][0] = p->x[0];
            r.p[i][1] = p->x[1];
            r.p[i][2] = p->x[2];
        }
        __builtin_memcpy(r.mn, D_002C1260.mn, sizeof r.mn);
        __builtin_memcpy(r.mx, D_002C1260.mx, sizeof r.mx);
        kh1c_func_00115940(id);
        r.keep = D_002C12C4 != n0;
        kh1_ovr_cap_put(OVR_AABB, &r, sizeof r);
        return;
    }
#endif
    OVR_DISPATCH(OVR_AABB, aabb(id), kh1c_func_00115940(id));
}
