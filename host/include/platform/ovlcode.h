/* The overlays' code hashes (docs/disc-support.md, tools/vita/ovlcode.tsv): an overlay file that is not a pinned one
 * (include/platform/ovl.h KH1OvlModule) still runs its native C when its size is the pinned one's and its bytes up to
 * code_end hash to code_sha256 (a fan patch that changed only the data after the code).  out/<build>/ovl/modules.c
 * (tools/host/ovlnative.py) defines the table; host/port/ovl.c PlatOvlLoaded reads it.  Not part of the PS2 build. */
#ifndef KH1_PLATFORM_OVLCODE_H
#define KH1_PLATFORM_OVLCODE_H
typedef struct {
    const char *file; /* "wm.x" */
    u32 size, code_end;
    const char *code_sha256;
} KH1OvlCode;
extern const KH1OvlCode kh1_ovl_codes[];
extern const int kh1_ovl_code_count;
#endif
