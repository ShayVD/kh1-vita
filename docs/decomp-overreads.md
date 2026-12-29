# Decomp arrays the PS2 code reads past their end

Issue 338, found by issue 332. On the PS2 every data object sits at the address in its name, so a read one past an
array's end gives the next object's first word. In the port the linker places each object, so the same read gives
something else. The script library's entry 763 was such a read: `D_003D9FE0` has 763 entries in the decomp, the PS2's
word after it (`D_003DABCC`) is one more function address, and in the port the word was padding. The call jumped to 0.

This page says how to list such objects, and what each listed one was judged to be. Files and lines are in `decomp/src`
unless another path is given. No game bytes are in here: only names, addresses and sizes the decomp has.

## Result

Read by hand: the 99 objects of the tool's upper classes. The build measured is 0.4.18 (2026-12-26).

- **Confirmed: 3 objects are read past their end by the PS2's code.**
  - `D_003D9FE0` (issue 332): handled, `host/port/sceneskip.c` `lib_call`; tested by `tests/host/lib763_test.c`.
  - `D_0063D640` (snd_rpc.c's status block, read 0x18 bytes too far): handled before this audit, `HOST_TAIL` in
    `tools/host/census.py` adds zeros, and the comment there says why they are enough. It is one of `layoutcheck.py`'s
    reviewed rows, so the tables below leave it out.
  - `D_00306850`: **new**. Its last u16 is cut off. Harmless today by luck: the PS2's value is 0, and the port has two
    padding bytes there that are 0 too. Nothing guarantees that padding. See "D_00306850" below.
- **The other 97 are safe (79), kept (16) or of no use to the PS2 (2)**, as defined under "Verdicts". Five of the safe
  ones, `D_003514E8`, `D_00469FC8`, `D_00494C00`, `D_002E2FCF` and `D_0030884F`, take their index from the disc's data
  and nothing checks it. Issue 523 read the largest index from the disc; see "Indexes that come from the disc".
- **One write outside its array, found by issue 523**: `D_006450C0`, when a save folder's name does not end in 01 to
  99. The game makes no such name. Handled since issue 531: the port's search leaves such a folder out. See
  "D_006450C0".
- No second case of 332's kind (a function table with one more function behind it that code calls) was found among them.

## How to run it

```
python3 -I tools/host/overreads.py --port build/symbols/<version>/kh1.elf --ps2 <your SLPS_251.98> \
    --reviewed docs/decomp-overreads.md --tsv out/host/overreads.tsv
python3 -I tools/host/overreads_test.py        # the tool's own test, on made-up input
```

It takes about a minute. `--reviewed` reads the tables below and ends with the printed objects that are not in them, so
after a decomp update only new ones need reading. `--show bss,kept,passed` prints the lower classes. The tool's
docstring explains each class. Keep its output under `out/`, `build/` or `runtime/`.

The parts it uses:

- The port's ELF gives each object's place. Objects that keep their PS2 distances form a *run*. Only a read past the
  run's end differs from the PS2.
- `decomp/tools/shift/reach_check.py` follows the PS2's code and says which object each load indexes, and whether the
  index has a visible bound. `tools/host/layoutcheck.py` uses the same analysis, but hides accesses with no visible
  bound unless `--all` is given. That is why it did not report 332: the row was one of about 730.
- `decomp/data_relocs.tsv` says which words of the PS2's data are pointers.

## Why a table is cut

The decomp ends an object where the next *name* starts. Some names are no object: they are the base of an index that
starts at 1, which the compiler folds into `array - 1`. Such a name stands on the last element of the object before it.
`D_003DABCC` is `D_003DABD0 - 4`; `D_00307226` is a u16 table's start minus 2.

ee-gcc aligns every array to 8, so a name that code indexes at an address that is no multiple of 8 is a suspect. The
tool prints these as `cut?`. There are 5 in the whole image:

- `D_003DABCC` on the end of `D_003D9FE0`: cut and read (issue 332), handled.
- `D_00307226` on the end of `D_00306850`: cut and read, harmless today.
- `D_002E2FCF` on the end of `D_002E2FB8`: the cut byte is not read, that index is checked below 20 of 23. It is indexed
  by an item's number, from 1.
- `D_0030884F` on the end of `D_003085D8`: the cut byte is half of element 315. Its index is a kind, and the table next
  to it has room for 8 kinds.
- `D_00308874` on the end of `D_0030884F`: no cut, a table of offsets starts there. It is only 4-byte aligned.

## Counts

3449 data objects are in the port, in 1156 runs. 1155 objects have a PS2 neighbour that is not their neighbour in the
port. 786 of them have no access that may leave their run. The classes count the 664 objects, at any place in a run,
that have one:

| class | objects | read by hand |
|---|---|---|
| fixed 1, bound 9, ftab+ 6, ftab 14, one 8, part 38, ptab+ 3, ptab 8, data+ 1, data 11 | 99 | all, below |
| bss (an array filled at run time, no visible bound) | 113 | no |
| kept (the run goes on for at least one more element) | 124 | no |
| passed (the address is handed to a function) | 328 | no |

The 113 `bss` arrays went through the two mechanical tests only (`cut?`, and `part`: a size that is no whole number of
elements). Neither shows a cut one among them. A read past one of these gave the PS2 another live variable.

## Verdicts

- **safe**: the largest index is inside the object. Where a step was not followed, the row says so. "The party member's
  number" is taken as 0 to 9 (game/partyutil.c:89 checks it below 10); it was not traced at each reader.
- **kept**: the index may pass the object's end, but what follows on the PS2 follows in the port too, for the number of
  rows given. The index's own limit was not looked for in these rows.
- **no PS2 use**: the bound is not visible, but the PS2's next word cannot serve as an element (a call or a DMA send
  through it would have gone to address 0), so the shipped game cannot depend on it.
- **not visible**: the index comes from the disc or a script and I could not tell its largest value. No row has this
  verdict since issue 523.
- **over-read**: confirmed.

### Function-pointer tables

| object | verdict | reader | largest index | why |
|---|---|---|---|---|
| D_003D9FE0 | over-read, handled | vm/vm_lib.c:6043 | 763 of 763 entries | issue 332. The port sends 763 to func_001dca88, logs and stops the VM for a higher number |
| D_003DABCC | safe | vm/vm_lib.c:813 | 2 (1 and 2 used) | 1-based base; D_003DABD0 and D_003DABD4 follow it in the port. Index 3 would differ; the slots loaded are 1 and 2 (vm_lib.c:756, 773) |
| D_00362458, D_0036245C | kept | camera/camctl.c:602, camera/fieldcam.c:90 | camera mode, bound not visible | the run goes on for over 7000 rows |
| D_003F3DE0 | safe | menu/abilities.c:136 | 2 of 4 | the cursor of a list of three sort keys (abilities.nostrict.c:34, 42) |
| D_00469FD8, D_00469FF8, D_0046A018 | safe | util/sa_task.c:242 | 7 of 8 | a slot found by a loop to 8, with an assert |
| D_00350D88, D_00350D94, D_00350DA0, D_00350DA4 | safe | obj/actcore.c:279, obj/plctl.c:29, obj/plact.nostrict.c:309, obj/objmove.nostrict.c:683, game/partyutil.c:128 | 50 of 61 rows | one class table, 32 bytes a row; the names are its columns. 50 is the largest class registered and the largest state set by a number. One caller passes a stored state (`c->v`), not followed |
| D_00351970 | safe | obj/class1c.nostrict.c:480 | 6 of 8 | the state is only set to 0, 1, 2 and 6 |
| D_003701C0 | safe | ppp/pppsys.nostrict.c:1011 | 3 of 4 | a loop to a 0 that is inside the table |
| D_00372750 | safe | ppp/keth.nostrict.c:257, 314 | 2 of 4 | a random number `% 3`. That the number is never negative was not checked |
| D_003C5898 | no PS2 use | vm/vm_calc.c:134 | 17 of 18 defined | a script's sub-operation, not checked; the PS2's next word is 0 |
| D_003F32E8 | safe | menu/topmenu.c:235 | 7 of 8 | page numbers 0 to 7 |
| D_003F5A00 | safe | menu/journal.c:144 | 5 of 6 | from a list filled by a loop to 6 (journal.c:173) |
| D_00425BD0 | safe | memcard/mcstep.c:709 | 13 of 14 | the step is only set to 0 to 13 |
| D_00525368 | safe | game/memberfile.c:57, 66, 78, 114 | 6 of 7 | checked at line 57. The search at 114 would end at 7 without a match; its key is the buffer the same record gave (line 155) |
| D_0054C1B0 | safe | game/memberitem.c:326, 373 | 2 of 3 | func_001497c8 returns -1 without a match (a read before the start); its key is the buffer the same record gave (line 358) |

### Tables of data pointers

| object | verdict | reader | largest index | why |
|---|---|---|---|---|
| D_00304B00 | kept | game/summon.c:269 | a summon's number, room for 16 | six names, then the run goes on |
| D_003E8CD8 | safe | text/text.nofill.c:481 | 9 of 10 | a decimal digit |
| D_0046A568 | safe | menu/nameentry.c:57, 82, 195 | 4 of 6 | the page wraps at 5 (lines 138, 141) |
| D_002BCC28 | safe | game/roomload.c:94 | 20 of 22 | worlds 0 to 20; the last entry is 0 |
| D_00304BF0 | safe | game/partyutil.c:91 | 9 of 10 | checked below 10 |
| D_00351BE0 | no PS2 use | model/mdlgs.nostrict.c:559 | 23 of 24 | the object's flag byte with two bits masked, not checked; the PS2's next word is 0, a DMA send from address 0 |
| D_003F32C8 | safe | menu/topmenu.c:231 | 7 of 8 | as D_003F32E8 |
| D_003F59E8 | safe | menu/journal.c:142 | 5 of 6 | as D_003F5A00 |
| D_003F5C50 | safe | menu/journal_s2.c:225 | 2 of 4 | three lists |
| D_00425BC0 | kept | game/xsload.c:16 | 0 (room for 4) | no caller in C; the next three words follow in the port |
| D_0046A058 | safe | game/movies.c:16 | 5 of 6 | movies 0 to 5 |

### An index with a visible bound that passes the end, or a fixed access outside

| object | verdict | reader | largest index | why |
|---|---|---|---|---|
| D_00308874 | safe | game/datatbl.c:46 | 6 | offsets counted from the address 4 before the table; that address is only built. Callers pass 0, 1, 5 and 6, and those offsets land inside the object |
| D_002C6460 | safe | obj/actor.c:90, 92 | 10 of 11 | checked below 11 when the id has no record, a known class when it has one |
| D_002E2FB8 | safe | obj/objfx.nostrict.c:43 | 19 of 23 | checked below 20 |
| D_003514E8 | safe | obj/class1b.nostrict.c:274 | 8 of 9 | byte 3 of an item's record, from the disc: the largest of all 256 records (idxmax.py) |
| D_0035BC80 | safe | ai/partyai.nostrict.c:74 | 9 of 10 | the party member's number. The function starts a party member's AI |
| D_003F6568 | safe | menu/journal_s5.c:465 | 8 of 10 | from a list of the numbers 1 to 8 (lines 89 to 96) |
| D_00469FB0 | safe | hud/timload.c:80, 82 | 4 of 6 | the picture's type byte, not checked. The two pictures in the program that use it have types 3 and 4; no other caller was found |
| D_00469FC8 | safe | util/decode.c:32 | 1 (0 to 2 defined, entry 3 is 0) | the method byte of a packed block, from the disc (idxmax.py): the gummi help's picture; no movie has a packed packet |
| D_0052AE70 | safe | game/partyutil.c:99, obj/plctl.c:108 | 9 of 10 | the party member's number; the fill loop goes to 10 |
| D_00575090 | safe | ai/partyctl.c:168, ai/partyctl.nostrict.c:2216, 2410 | 39 of 40 | every loop ends at 40 |

### The name is a base, or the object is no whole number of elements

| object | verdict | reader | largest index | why |
|---|---|---|---|---|
| D_00306850 | over-read, harmless today | game/objreq.nostrict.c:160, 195 | u16 1259 of 1259 | see below |
| D_00307226 | safe | game/objreq.nostrict.c:345 | 2520 of 2521 | `[material + (world * 8 + kind) * 15]`, material from 1, worlds to 20, kinds to 7. Material 0 reads the element before, as on the PS2 |
| D_003F31C0 | safe | menu/partymdl.c:96 | reads the word before `D_003F31D0` | when no model is loaded (index 0 - 1); the value is not used |
| D_004906D0 | safe | vm/vm_lib.c:4896 | 54 of 55 | a copy of a whole table |
| D_0054C440 | safe | obj/atkhit.c:104, 123 | record 64 | the spare record; one object of 0x32f8 bytes holds it |
| D_00550400 | safe | obj/objslot.c:133 | slot 63 | one object holds the 64 slots |
| D_00573AC0 | safe | model/mdlgs.nostrict.c:251 | one object | made one definition earlier (vita-port-plan.md 5.1) |
| D_00640E00 | safe | menu/topmenu.c:450 to 457 | 7 of 8 | at most eight pages |
| D_006437C8, D_006437D0 | safe | menu/loadmenu.c:265, 624 | 1 of 2 | the memory card slot, from a list of two (loadframe.c:139) |
| D_002BCA00, D_002C5AD0 | safe | game/framectl.c:333, gummi/gumisave.c:404 | 1 of 2 | the two pads' records |
| D_003041E4, D_003041F0 | kept | game/memberfile.c:122, 155 | 7 kinds x 3 | one table under two names, the first a 1-based base |
| D_003044D8, D_003044DC, D_003044E0 | kept | coll/colobj.c:108, 522, 570 | room for 102 rows | the room's moving objects; their boxes (`D_004E2430`) have 64 rows |
| D_00351930, D_0035193C | safe | obj/class1c.c:391, 447, obj/class1c.nostrict.c:185 | 3 of 4 | one table of four rows; the second name is its last column. The row is passed by callers, not followed |
| D_00351E10 | kept | the staging arena, many readers | room for 0xe00 bytes more | a buffer, not a table |
| D_003E3D70, D_003E3E50 | kept | game/gamedata.c:620, 640, menu/equip.c:503 | a party member's number, room for 260 | |
| D_003F2BD8, D_003F2C40, D_003F2C50 | kept | text/winpart.nostrict.c:285, text/winrow.c:99, 185 | room for 44 rows and more | the windows' part tables |
| D_003F4CF0 | kept | menu/journalfx.nostrict.c:46, 146, 247 | room for 125 rows more | |
| D_00494C00 | safe | gfx/grideff.c:633, 645, gfx/grideff.nostrict.c:218 | 31 of 32 in the loops, 1 to 30 from the scripts | the two script functions vm_lib.c:3982 and 3988 store at a number the script gives, not checked. The disc's 495 calls give 1 to 30 (idxmax.py) |
| D_004DBC20 | safe | gfx/roommdl.c:164, 226 | 63 of 64, twice | |
| D_004E0428 | safe | coll/mapcoll.c:593 | 1023 of 2050 | each of the 1024 marks is counted once |
| D_004E2430, D_004E2450, D_004E2458 | safe | coll/colobj.c:69, 292, 312, 341 | 63 of 64 | one table; the names are its columns |
| D_0055C698 | safe | model/mdldraw.nostrict.c:60, 297 | inside one struct | the counters of its lists are not checked; a list that overflows runs into the next one of the same struct, as on the PS2 |
| D_00621220 | safe | gummi/gumisave.c:404 | 1 of 2 | two records of 0x70 bytes |
| D_00623E40, D_00623E49, D_00623ED4 | safe | gummi/ship.c:674 to 700, 958, 1059 | 58 of 64 | at most 48 blueprints and ten ships, from row 1; the last name is row 1's text |
| D_006298F0 | safe | msgwin/msgwin.c:116 | 7 of 8 | |
| D_00629E70 | safe | msgwin/msgwin.c:163 to 204 | 4 of 5 | |
| D_00643210 | safe | menu/journal_s2.c:150 | 56 of 60 | filled by a loop from 127 to 184 |
| D_00645250 | safe | menu/loadmenu.c:270, 529 | 98 of 99 | the loop ends at 99 |
| D_006477B0 | safe | memcard/mcqueue.c:97, 123 | 63 of 64 | a ring, `& 63` |
| D_00650120 | safe | hud/cmdmenu.c:91 to 140 | 6 of 7 | |
| D_00651E50 | safe | hud/gauge.nostrict.c:113 | inside one struct | |
| D_00656510 | safe | hud/popup.nostrict.c:179 to 183 | 3 x 5 | a character outside the party gives group -1, which reads inside the same struct |

### Other data

| object | verdict | reader | largest index | why |
|---|---|---|---|---|
| D_00304B88 | safe | game/memberdata.c:177 | 9 of 10 | the party member's number |
| D_002BD160 | safe | coll/mapcoll.c:390, 1424, 2358 | 3 of 4 | used for four corners, `D_002BD150` for three |
| D_002E2FCF | safe | obj/objfx.c:104 | 8 of 9 bytes | the number of the item used, from 1. Only items 1 to 8 can be used in the field (idxmax.py) |
| D_0030884F | safe | game/objreq.nostrict.c:272 | 26 of 37 bytes | the kind of a sound event in the disc's motion data (objmotion.c:348): the largest of 4877 events (idxmax.py) |
| D_00350CE8 | safe | game/memberitem.c:185, 356, memberitem.nostrict.c:109 | 9 of 10 | the party member's number |
| D_0035AE80 | safe | ai/partyai.nostrict.c:77 | 9 of 10 | a table of offsets into itself; all 125 offsets of the ten members land inside |
| D_0035BCC8 | safe | ai/partyctl.nostrict.c:1381, 1392 | 4 of 5, twice | |
| D_003F3280 | safe | menu/topmenu.c:164 | 7 of 8 | the read is of `D_003F32A8`, inside it, by page number |
| D_003F59D0 | safe | menu/journal.c:155, 412 | 5 of 6 | as D_003F5A00 |
| D_003F7248 | safe | menu/gamesetup.c:109 | 1 of 2 | an on/off setting |
| D_00425C88 | safe | memcard/mcqueue.c:188, 195, mcstep.c:238 | 1 of 2, 3 of 4 | port and slot |
| D_00494050 | safe | asm/crt0_start.s | the whole of `.bss` | the PS2's start-up code, not in the port |

### D_00306850

`func_00146c98` (game/objreq.nostrict.c:160 and 195) picks a row of 15 u16 with `[world * 4 + type]`, then reads
`(row - 1)[material]` with a material from 1 to 15. 21 worlds, 4 types and 15 materials are 1260 entries. The decomp's
object has 1259 (0x9d6 bytes), because the next table's 1-based base, `D_00307226`, stands on the last one.

The read is world 20, type 3, material 15. The PS2 has 0 there, and the function returns on 0. The port has two bytes of
padding there in 0.4.18, both 0, so it returns too. I did not find out whether the game ever has material 15 in world
20.

The fix belongs in the decomp: one piece for both tables, with `D_00307226` as a label inside it. That is a proposed
issue, not done here.

## Reads before the start

The tool prints the 50 C lines that index with `k - 1`. They read before the array when `k` is 0.

- `D_003044D8`, `D_003DABD0`, `D_006305D0`, and all the list menu's lines (list/list.c): `k` is tested or starts at 1.
- `D_003E8D40` (text/text.nofill.c:265): character 31 reads the byte before, which is the same object as on
  the PS2.
- `D_0054F450`: inside the one object `D_0054C440`.
- `D_00573F10`: judged earlier (layoutcheck's `REVIEWED`).
- `D_0063F748`: a pointer to a loaded file, not an array of the program.
- `D_00494AA0`, `D_00494B20` (gfx/grideff.c:409, 431): **cannot happen.** The counter goes up before the first use
  unless the first key is 0, and a cell with key 0 is skipped before that (`func_00107520` tests `mask & key`). The
  maps have no such cell either. The other end is in "Indexes that come from the disc".
- `D_006450C0` (menu/loadmenu.c:508): **could happen, with a folder the game did not make.** Handled (issue 531), see
  below.
- The rest are in overlays, see below.

### D_006450C0

The load menu lists the memory card with the pattern `BISLPS-25198-??` and stores each entry at
`[tens * 10 + ones - 1]`, from the name's last two characters, unchecked. The array has 99 entries. The game names its
saves 01 to 99, so its own saves give 0 to 98. But `?` matches any character, on the PS2's card and in the port's search
(`mc_match` in host/port/mc_dir.c). Before issue 531, a folder that a person renamed or copied in could give:

| name ends in | index | the PS2 has there | the port has there (0.4.18) |
|---|---|---|---|
| 00 | -1 | the end of the 99th directory entry | the last word of the memory card queue's 64th request (`D_006477B0`) |
| two letters, AA to zz | 186 to 813 | the saves' summaries (`D_00645250`) | other menu and memory card variables |
| a letter and a digit, for example d9 | 528 | the same | `D_006437C4`, the load menu's memory card slot |

It is a write of one pointer per such folder. On the PS2 the summaries are read from the card after it, so it does no
harm there. In the port "00" does none either: a request that uses that word sets it first. "d9" does: the menu goes on
with a pointer as the slot's number and uses it as an index (`func_00233f40` reads, `func_00233ff8` writes), far outside
any table. This is worked out from the code and the addresses; it was not run. Which names do harm changes with
every build, because the linker places the variables.

The save menu (savemenu.nostrict.c:297) and the save check (savefile.c:194) use the names the same way, but there every
index lands inside the one object `D_00351E10`, as on the PS2.

**The fix (issue 531)** is in the port's search, so the decomp's code stays as it is. `PlatMcGetDir` leaves a folder
whose last two characters are not 01 to 99 out of the answer to `BISLPS-25198-??`, and to no other search. Nothing on
the card is changed. The log says it once a run, with the number of folders:

```
kh1-host: memory card 1: 4 folders named BISLPS-25198-?? without a number from 01 to 99 at the end: left out of the list of saves (not changed)
```

These are all the searches the game makes on a card (the decomp's callers, and the same calls in the PS2 program; the
twelve overlays have none). Two requests of the card module reach `PlatMcGetDir` (memcard/mcstep.c), always with mode 0,
so an answer never comes in parts:

| request | pattern | caller | stores by the name's number |
|---|---|---|---|
| `func_00234148` | `BISLPS-25198-??` | the load menu, loadmenu.c:473 | yes, `D_006450C0` |
| `func_00234148` | `BISLPS-25198-??` (`D_004910B8`) | the save menu, savemenu.nostrict.c:269 | yes, `D_00351E10` |
| `func_00234148` | `BISLPS-25198-??` | the save check, savefile.c:176 | yes, `D_00351E10` |
| `func_00234148` | the new save's full name | the save menu after a first save, savemenu.nostrict.c:482 | no, by the chosen slot |
| `func_00234098` | `*` | none | - |

A folder the game makes is never left out. It makes one only in the save menu (savemenu.nostrict.c:426), named by the
chosen row plus 1 with two decimal digits (`func_00232f88`), and the list has 99 rows.

**More than 64 saves (issue 535).** The three searches ask for up to 99 entries, and the tables have 99 places in the
port as on the PS2 (`D_00643800` 6,336 bytes, `D_006450C0` 396, `D_00645250` 5,940, `D_00351E10` 36,976). But
`PlatMcGetDir` kept the first 64 names the folder gave, in the folder's order, and sorted those. A PS2 card holds about
60 saves, so the game never meets more; the port always reports room, so a player can go on to 99. With more than 64:

- The load menu and the save menu left some saves out. Which ones depended on the folder.
- The save menu showed their rows as empty. Saving there wrote nothing: the first step makes the save's folder, the
  port answers -4 ("it exists"), and the menu stops with its error window (savemenu.nostrict.c, state 29:
  `func_002348a0` gives 3). So no save was overwritten. Seen in Vita3K with a made-up card of 99 saves: the build before
  lists 64, and saving in the row of one that is left out ends with "Save failed." and changes no file on the card.

The search now looks at every name and keeps the first ones in name order, as many as the caller asked for, in the
caller's own table. The table cannot run over with 99 entries: only a save in an empty row adds an entry (state 48), so
there are at most 98 before it (in Vita3K: a card of 98 saved into its free row lists 99, and the new save loads). Two
things can still hide a save, both only by hand: a folder's name in small letters
(the search compares letters exactly; the Vita's card does not), and a name longer than the pattern.

`tests/host/mcnames_test.c` checks both rules on made-up folders, with twelve broken copies that it must catch. One card
there has all 99 saves beside 20 other folders, and the test gives its names in five orders: the folder's own, which
differs between file systems, and four it chooses.

## Indexes that come from the disc

Issue 523. `tools/host/idxmax.py` reads the user's own disc images and prints the largest and smallest index each of
these tables gets. It prints numbers and file names only.

```
python3 -I tools/host/idxmax.py <disc image> [<another disc image>]
python3 -I tools/host/idxmax.py --selftest      # made-up input with values outside the tables planted in it
```

It decodes every file of the container (3319, the overlays among them; the other seven index entries are the six movies,
read packet by packet, and the container itself) and the PS2 program. It takes two to five minutes a disc. Exit code 1
means an index outside its table, or that a count does not agree with the same thing counted another way. The Japanese
disc and an English-patched one were read. Every index below is the same on both; the counts are the Japanese disc's.

- **`D_003514E8`: 0 to 8 of 9.** The index is byte 3 of an item's record in btltbl.bin. All 256 records were read, so it
  does not matter which items the game drops. Checked by the offsets in the records, which must lie in the file.
- **`D_0030884F`: 0 to 26 of 37 bytes.** The index is the kind of a sound event in a motion. 4877 events in 13620
  motions. Checked by counting the sound tracks a second way, by their bytes: none is missing.
- **`D_00469FC8`: 1.** Entries 0 to 2 are functions. The game unpacks two things: the gummi help's picture (list 2 of
  three; the only one its two callers ask for, one picture in each of wm.x and gb.x), whose unpacked size is its
  picture's size, and movie sound packets of type 0x50 and 0x51. The six movies have 60649 packets and none of those
  types. The port plays the movies with its own code anyway.
- **`D_002E2FCF`: 1 to 8 of 9 bytes.** The index is the number of the item a character uses. (An earlier version of this
  page called it a hit's kind.) The commands of type 3 are items 1 to 16, and 9 to 16 would read past the end. They are
  the materials, of another kind, and only items of kind 0 (1 to 8) can get into a member's item slots: the shop, the
  menus and `func_0013c9e0` check the kind. The script function that does not check it (library 416) is called 78 times
  and never with 4 to 16. The party AI uses 3, 6 and two tables with 1 to 8. A save file edited by hand could still hold
  such an item.
- **`D_00494C00`: 1 to 30 of 32.** This is the write. The scripts have 495 calls: 491 with a constant, 1 to 30. Four,
  all in one room of the Dive to the Heart (dh05.ard), compute it as the number of the floor under the player - 135.
  They run only when that is at least 1, and the map's largest floor number is 162, so 27 is the most. Checked by the
  rooms' own tables (every script file they name was read; the English copy has one that is no script file, in
  dh01.ard) and by looking for the call's bytes in every file. One case is judged from the code only: before the player
  has stood on any floor, or with no floor below at all, the game reads triangle 65535. From the load order that byte
  is in the room's file and is 0, which does nothing.
- **`D_00494AA0`, `D_00494B20`, the upper end: 31 of 32.** The game writes a 0 one entry past the last group it counted,
  so 32 groups in one list would write outside. One map has 32 (dh00_02.bin, two rooms of the Dive to the Heart), but
  the world's room table switches the sorting off there. The most in a room that sorts is 31, in the Hundred Acre Wood
  (po00_02.bin). All 130 maps were read. Checked by the place of each map's mesh table, right after its cells.

What this does not prove: a modified disc or save, and, for `D_002E2FCF`, a command number that an object's script
computes. Of those scripts only the constants were found (none is an item's command), by a search for their bytes.

## What this does not cover

- **Overlay code that indexes the main program's data.** The overlays' own data is safe: all 2055 names are one block in
  the port, with every PS2 distance kept. But `reach_check.py` over the 12 overlays did not finish in two minutes, so
  their accesses to main-program tables are not analysed. Only the search for C text covers them.
- Reads through a pointer kept in a struct or passed on: the `passed` class, 328 objects, is counted but not judged.
- Objects the port's compiler makes itself: strings and switch tables (45 rows).
- For the indexes that come from the disc: any disc but the Japanese one and one English-patched copy of it.
- Everything here is read from code, from the linked files and from the disc. No game run was made for it.
