/* The disc map (docs/disc-support.md): the data the port takes from the user's own disc ELF at boot.
 * out/gen/discmap.c (tools/vita/discmap.py) holds the pieces and the known discs; out/host/defs_host.c
 * (tools/host/census.py host_defs) the D_ blocks only the PS2 linker script places.  host/port/lang.c loads them.
 * Names, addresses, sizes and hashes only: no game bytes.  Not part of the PS2 build. */
#ifndef KH1_PLATFORM_DISCMAP_H
#define KH1_PLATFORM_DISCMAP_H

/* one `.word` of a PIECE_BEGIN piece: a pointer the port's linker relocated; ps2 is the address it names */
typedef struct { u32 off, ps2; } KH1DiscSlot;
/* one data piece: the port's symbol, its PS2 address and size, its slots in kh1_disc_slots[] */
typedef struct { u8 *dst; u32 vaddr, size, slot, nslot; } KH1DiscPiece;
/* a run of bytes copied as they are (defs_host.c's blocks) */
typedef struct { u8 *dst; u32 vaddr, size; } KH1DiscRun;
/* a recognised disc: code 0 = the whole ELF's SHA-256, 1 = its code bytes'; ui: the port's menus (KH1_UI_EN / _PT / _ES) */
enum { KH1_UI_EN, KH1_UI_PT, KH1_UI_ES };
typedef struct { u8 code, western, ui; u8 sha[32]; const char *name; } KH1DiscKnown;

extern const KH1DiscSlot kh1_disc_slots[];
extern const KH1DiscPiece kh1_disc_pieces[];
extern const u32 kh1_disc_piece_count;
extern const KH1DiscKnown kh1_disc_known[];
extern const u32 kh1_disc_known_count;
extern const u32 kh1_disc_code_start, kh1_disc_code_end;

/* host/port/lang.c */
extern int kh1_lang_en;       /* the western-font path (include/lang.h KH1_EN) */
extern int kh1_disc_any;      /* config discany=1: load a disc no row of tools/vita/discs.tsv names */
extern int kh1_disc_western;  /* config western=0/1: force the font path; -1 (the default): the disc's row */
extern int kh1_disc_ui;       /* the language of the port's own menus (host/vita/menu.c, KH1_UI_*): the disc's row */
extern int kh1_disc_refused;  /* the disc's ELF was not loaded: host/vita/main.c shows the "not supported" screen */
extern char kh1_disc_why[160];

#endif
