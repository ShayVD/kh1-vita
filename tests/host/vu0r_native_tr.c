/* tests/host/vu0r_native_test.c's reference: tools/host/vu0r_translate.py's translation of the seven builders (made
 * into the test's work directory, never committed) with host/port/vu0r_ops.h's plain ops, as host/port/vu0r.c
 * compiles it (config vu0rfast=0).  host/port/vu0r_fast.c is the other form (vu0rfast=1). */
#include "common.h"
#include "platform/vu.h"
#include "vu0r_ops.h"
#include "vu0r_tr.c"
