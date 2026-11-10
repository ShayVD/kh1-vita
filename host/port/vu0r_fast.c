/* The VU0 packet builders' translation (out/gen/vu0r_tr.c) a second time, with host/port/vu0r_ops.h's ops forced
 * inline and, on ARM, in NEON (KH1_VU0R_FAST; 2026-11-10 "ppp-native", item (c) of docs/native-plan.md's hardware
 * plan).  The functions are renamed kh1_vu0rf_*; host/port/vu0r.c calls them instead of kh1_vu0r_* when config
 * vu0rfast= (host KH1_HOST_VU0RFAST) is 1, the default.  Not part of the PS2 build. */
#define KH1_VU0R_FAST 1
#include "common.h"
#include "platform/vu.h"
#ifdef KH1_VU0R_TR
#define kh1_vu0r_func_001ab0e0 kh1_vu0rf_func_001ab0e0
#define kh1_vu0r_func_001ae010 kh1_vu0rf_func_001ae010
#define kh1_vu0r_func_001afac0 kh1_vu0rf_func_001afac0
#define kh1_vu0r_func_001b1ab8 kh1_vu0rf_func_001b1ab8
#define kh1_vu0r_func_001b3870 kh1_vu0rf_func_001b3870
#define kh1_vu0r_func_001b6910 kh1_vu0rf_func_001b6910
#define kh1_vu0r_func_001b8198 kh1_vu0rf_func_001b8198
#include "vu0r_tr.c"
#endif
