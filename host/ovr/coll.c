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

/* ---- Round 3, bit 9: mapcoll.c's func_00116368, the collision tree walk: for each node of the query's cells, its
 * box against the query box (overlap, then inside), and each triangle of a node that reaches it to the kind's
 * callback (D_002BD178 inside, D_002BD1A8 overlapping; the callbacks are func_00115940 and its kin).  The function's
 * C is copied below from the source with only its two box tests replaced: the source's static inline overlap() and
 * inside() are here forms.h's ovr_nodebox, which answers both at once (overlap() keeps the "inside" bit for the
 * inside() that follows).  tools/host/ovrcopy.py (tests/port_selftest.sh) checks the copy is still the source's.
 * With the capture on, each node's two answers come from the source's tests (copied here as ref_overlap /
 * ref_inside) and are recorded with the node's and the query box's bounds for tests/host/ovr_test.c. */
#include "data/pieces/D_002A6244.h"
typedef Node01 Node368;
typedef struct { u8 pad[0x18]; u16 cnt; } Out368;
extern s32 D_004E0428[];
extern void (*D_002BD178[11])(s32, s32 *);
extern void (*D_002BD1A8[11])(s32, s32 *);
s32 func_00115d58(void *);
void func_001158c8(s32);
void kh1c_func_00116368(Out368 *o, s32 k);
typedef OvrBox Box_2c1260;
#define D_002A6238 ((struct { u8 pad[0x10]; union { u32 w; } f; } *)D_002A6238)

static u32 nodes_in;
#ifndef KH1_VITA
static int nodes_cap;
/* mapcoll.c's overlap() and inside(), the references */
static s32 ref_overlap(f32 *mn, f32 *mx, Box_2c1260 *b) {
    if (mn[0] <= b->mx[0][0] && b->mn[0][0] <= mx[0]
        && b->mx[1][0] >= mn[1] && b->mn[1][0] <= mx[1]
        && b->mx[2][0] >= mn[2] && b->mn[2][0] <= mx[2]) return 1;
    return 0;
}
static s32 ref_inside(f32 *mn, f32 *mx, Box_2c1260 *b) {
    if (b->mn[0][0] < mn[0] && b->mx[0][0] > mx[0]
        && b->mn[1][0] < mn[1] && b->mx[1][0] > mx[1]
        && b->mn[2][0] < mn[2] && b->mx[2][0] > mx[2]) return 1;
    return 0;
}
#endif
static s32 overlap(f32 *mn, f32 *mx, Box_2c1260 *b) {
    u32 r;
#ifndef KH1_VITA
    if (nodes_cap) {
        OvrCapNodes c;
        __builtin_memset(&c, 0, sizeof c);
        __builtin_memcpy(c.nd, mn, 12);
        __builtin_memcpy(c.nd + 3, mx, 12);
        __builtin_memcpy(c.bmn, b->mn, sizeof c.bmn);
        __builtin_memcpy(c.bmx, b->mx, sizeof c.bmx);
        r = ref_overlap(mn, mx, b);
        if (r && ref_inside(mn, mx, b)) r |= 2;
        c.ret = r;
        if (kh1_ovr_cap_on(OVR_NODES)) kh1_ovr_cap_put(OVR_NODES, &c, sizeof c);
        nodes_in = r >> 1;
        return r & 1;
    }
#endif
    (void)mx;
    r = ovr_nodebox(mn, (const f32 (*)[4])b->mn, (const f32 (*)[4])b->mx);
    nodes_in = r >> 1;
    return r & 1;
}
static s32 inside(f32 *mn, f32 *mx, Box_2c1260 *b) {
    (void)mn, (void)mx, (void)b;
    return nodes_in;
}

/* ---- copy: src/coll/mapcoll.c (ovr_func_00116368 is func_00116368), func_00116368 */
#define func_00115d58 ((s32 (*)(void *)) func_00115d58)
#define func_001158c8 ((void (*)(Out368 *)) func_001158c8)
static void ovr_func_00116368(Out368 *o, s32 k) {
    s32 n, i, j;
    u16 *q;
    s32 *p;
    Node368 *nd;
    void (*f1)(s32, s32 *);
    void (*f2)(s32, s32 *);
    s32 id; s32 *fl;
    D_002C12C4 = 0;
    n = func_00115d58(o);
    p = D_004E0428;
    func_001158c8(o);
    f2 = D_002BD1A8[k];
    f1 = D_002BD178[k];
    for (j = 0; j < n; j++) {
        nd = D_002A6244[*p++];
        if (overlap(nd->mn, nd->mx, &D_002C1260)) {
            if (inside(nd->mn, nd->mx, &D_002C1260)) {
                q = nd->ids;
                for (i = 0; i < nd->n; i++) {
                    id = *q++;
                    fl = &D_002A6238[id].f.w;
                    if (!(*fl & 1)) f1(id, fl);
                }
            } else {
                q = nd->ids;
                for (i = 0; i < nd->n; i++) {
                    id = *q++;
                    fl = &D_002A6238[id].f.w;
                    if (!(*fl & 1)) f2(id, fl);
                }
            }
        }
    }
    o->cnt = *(u16 *)&D_002C12C4;
}
#undef func_00115d58
#undef func_001158c8
/* ---- end of the copy */
#undef D_002A6238

void func_00116368(Out368 *o, s32 k) {
#ifndef KH1_VITA
    if (kh1_ovr_cap_on(OVR_NODES)) {
        /* the walk with the source's tests, each node's answers recorded (overlap() above) */
        nodes_cap = 1;
        ovr_func_00116368(o, k);
        nodes_cap = 0;
        return;
    }
#endif
    OVR_DISPATCH(OVR_NODES, ovr_func_00116368(o, k), kh1c_func_00116368(o, k));
}
