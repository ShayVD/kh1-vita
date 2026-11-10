/* Stage 9: the overrides' recorded calls (host only: KH1_HOST_NEONCAP=DIR[:N]).  While on, an override runs the
 * matching C and appends its inputs and the C's results to DIR/<name>.cap (the first N calls of each, 200,000 by
 * default, then every 16th to 4 N); tests/host/ovr_test.c runs the hand-written forms on them and compares. */
#ifndef KH1_OVR_CAPTURE_H
#define KH1_OVR_CAPTURE_H
#include "common.h"

typedef struct { u32 alias; f32 a[4][4], b[4][4], d[4][4]; } OvrCapMtxmul; /* alias: 1 d == a, 2 d == b */
typedef struct { u32 alias; f32 m[4][4], v[4], d[4]; } OvrCapApply1;        /* alias: 1 d == v */
typedef struct { f32 rot[3], t[4], m[4][4]; } OvrCapP21;
typedef struct { s32 quad, keep; f32 p[4][3], mn[3][4], mx[3][4]; } OvrCapAabb; /* p[3] = p[0] when not quad */
typedef struct { s32 ret, pad[3]; f32 m[4][4], p[8][4]; } OvrCapClip8; /* clip8.cap and cull8.cap: the C's answer */
/* round 3 */
typedef struct { s32 n, pad[3]; f32 m[4][4], v[4][4], c[4][4], o[4], k[4]; u32 d[4][12]; } OvrCapObjwin; /* d: the C's */
typedef struct { s32 ret, pad; f32 nd[6], bmn[3][4], bmx[3][4]; } OvrCapNodes; /* ret: the C's overlap | inside << 1 */

#ifdef KH1_VITA
#define kh1_ovr_cap_on(id) 0
#else
int kh1_ovr_cap_on(int id);
void kh1_ovr_cap_put(int id, const void *rec, u32 n);
#endif
#endif
