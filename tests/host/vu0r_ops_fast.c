/* tests/host/vu0r_ops_test.c's other half: host/port/vu0r_ops.h's ops as host/port/vu0r_fast.c compiles them
 * (KH1_VU0R_FAST: forced inline, and NEON on ARM) */
#define KH1_VU0R_FAST 1
#include "common.h"
#include "platform/vu.h"
#include "vu0r_ops.h"
/* host/port/vu0r.c's switch (config vu0rflags=), which this test does not link: 1 as there, so the NEON form's
 * flags (vn_flags) are the ones compared on ARM */
int kh1_vu0r_nflags = 1;
#define OPS(p)                                                                                                     \
    void p##fmac(int op, int d, int mask, int s, int t, int bc, int flags) { vu_fmac(op, d, mask, s, t, bc, flags); } \
    void p##opmula(int s, int t, int flags) { vu_opmula(s, t, flags); }                                                \
    void p##opmsub(int d, int s, int t, int flags) { vu_opmsub(d, s, t, flags); }                                      \
    void p##move(int d, int mask, int s, int rot) { vu_move(d, mask, s, rot); }                                        \
    void p##ftoi(int d, int mask, int s, int frac) { vu_ftoi(d, mask, s, frac); }                                      \
    void p##itof(int d, int mask, int s, int frac) { vu_itof(d, mask, s, frac); }                                      \
    void p##clipw(int s, int t) { vu_clipw(s, t); }
OPS(fast_)
