/* The PT-BR build (scripts/build_vpk.py --lang ptbr, which adds -DKH1_LANG_PTBR): the SHA-256 of the
 * PT-BR translation's SLPS_251.98.  Such a VPK embeds that ELF's data pieces at build time, so
 * host/port/lang.c only turns on the western-font path when the disc is that exact ELF.
 * Keep in sync with PTBR_ELF_SHA in scripts/build_vpk.py.  Not part of the PS2 build. */
#ifndef KH1_LANG_PTBR_H
#define KH1_LANG_PTBR_H

#define KH1_PTBR_ELF_SHA256 "b447ee707f1f3ad36d70b4b3c2909632e69b242f6d6fcaabaa0d5a48f1c82485"

#endif
