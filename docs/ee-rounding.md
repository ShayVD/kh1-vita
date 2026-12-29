# The PS2's float constants: chopped, not rounded (#565)

2026-12-29. ee-gcc chops a float constant to its 24 bits where today's compilers round it to nearest, and the EE's FPU
chops every result. The port runs the same C with IEEE rounding, so some numbers come out one step higher. Nearly
always that is invisible. This page holds the places where it was not.

## `acosf(0)`: the first Darkside turned its back

A player's report: in the Station of Awakening the first Darkside rises with its back to Sora, and its first blow goes
the wrong way.

| | `acosf(0)` | rest of the old direction after the turn | heading |
| --- | --- | --- | --- |
| PS2 (constant at 0x0026CD00) | 0x3FC90FDA, just under pi / 2 | +7.55e-8 | 0: faces Sora |
| Port's libm | 0x3FC90FDB, just over it | -4.37e-8 | 180 degrees |

1. The event places the boss at heading 0 and raises him 500 units straight up (library 11, a move to a point).
2. The mover (`src/vm/vm_lib.nofill.c` `func_001dcb00`) turns the direction towards the target and takes the heading as
   `atan2f(x, z)` of what comes out.
3. The turn (`src/util/vecutil.c` `func_00121860`) is by the angle between the two, `acosf` of their dot product. From
   level to straight up that is `acosf(0)`.
4. What is left of the level part is the cosine of that angle: a tiny positive number on the PS2, a tiny negative one in
   the port. `atan2f` answers 0 for the first and pi for the second.

fdlibm returns `pio2_hi + pio2_lo` for an argument within 2^-57 of 0, and `pi + 2 * pio2_lo` for -1 (0x40490FDA at
0x0026CCB4). `kh1_ee_acosf` (host/port/sdk_host.c) now answers with the PS2's two constants. `eemath=0` (host
`KH1_HOST_EEMATH=0`) is the off switch; it also brings back the libm's NaN outside [-1, 1].

Checked:

- `tests/host/eeacos_test.c`: the game's own turn and mover (cut out of its files by tests/port_selftest.sh), a rise and a
  fall at frame times 1 to 5 and at the skipped event's 128. All turn by half a turn with the libm's constant, none with
  the PS2's.
- The PS2's machine code for the rise, run in an interpreter: heading 0 in every frame, 180 with only that constant
  changed.
- In Vita3K, played and skipped, with only the constant changed in the emulated memory: the boss faces Sora.

Limits:

- Only heading 0 is proved equal to the PS2. From another heading a straight vertical move leaves rounding noise there too.
- Other answers of `acosf` still differ from the PS2's in the last bit for a third to a half of the arguments tried.
- `asinf(1)`, `asinf(-1)`, `atan2f(y, 0)` and `atan2f(0, -x)` are one step up as well. No fault is known from them.

Other straight vertical moves in the game's scripts (a scan of all rooms, constant positions only): two more are ever
started. Hundred Acre Wood `po06` VM 5 label 22 has the same heading either way. `po05` VM 5 label 28, where Pooh drops
straight down, was not looked at.
