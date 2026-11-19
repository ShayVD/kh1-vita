/* vitagl.c's always-on GL work counts by pass (kh1_vita_pc[9][KH1_PC_N], vitagl.c's PC(x): an increment each), the
 * columns named here so host/vita/perfcount.c can read them (issue 168).  kh1_vita_pc_name (vitagl.c) keeps the
 * watchdog's names in the same order. */
#ifndef KH1_VGL_PC_H
#define KH1_VGL_PC_H

enum {
    PC_SCENES, PC_DRAWS, PC_VERTS, PC_PROG, PC_PIPE, PC_STENCIL, PC_CULL, PC_TEXOP, PC_TEXMODE, PC_UNI_SET, PC_UNI_KEPT,
    PC_MAT_SET, PC_MAT_KEPT, PC_UNI_UP, PC_ATTR_SET, PC_PEND_BLK, PC_RB, PC_TU, PC_NOLOAD, PC_NOSTORE, PC_FLUSH, PC_N
};
#define KH1_PC_PASSES 9 /* the pass kinds, row 8 outside any scene */

#endif
