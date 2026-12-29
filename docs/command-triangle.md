# The triangle's context action and the summons in the 4th entry (`trictx=1`, 2026-12-03)

The HD remaster's command menu, on the port: whatever the game shows in the command menu's 4th entry (Open, Examine,
Save, the Trinity marks, the objects' own commands) becomes a context action on the triangle. It is shown above the
menu as a green bar with a triangle mark and the action's name. The 4th entry always holds the summons, moved out of
the magic list, and shows a dash when no summon has been learnt. Attack, Magic and Items stay as they were, including
Talk in place of Attack near people.

config.txt `trictx=` (host `KH1_HOST_TRICTX`): 1 is the default, 0 is the menu as the game had it.

## How the game builds the menu (read from the code)

- The top list `D_002E2FD8[0]` (`Q8_2e3170`: `ids[4]`, the dim mask `f4`, the off mask `f8`, the cursor `fc`) is
  built every frame by `func_0012dc70` (game/cmdmenu.c):
  - `func_0012d068`: Attack, or the world's own first command;
  - `func_0012d468`: Magic, and through it `func_0012d368` and `func_0012d188`. `func_0012d188` adds Summon (id 6,
    its list `D_002E3080`; 79 while a summon is out) to the magic list `D_002E3010`;
  - `func_0012d6c0`: Items;
  - `func_0012d930`: the 4th entry, reset, then the context actions near the player.
- Every write to the 4th entry goes through `func_0012cc38(3, id)` (set it if free) and `func_0012ccb0(3)` (dim and
  free it):
  - `func_0012d930`'s chests and the objects' scripts (`func_00137330`);
  - class1a / class1b / class1c / objheal;
  - trinity.nostrict.c.
- The pad: the game's buttons come from the table `D_002C5990`, where the triangle is bit 8 in the press / hold
  words, and with L1 the shortcut bit 0x100000. Without trictx the triangle sets `D_002E3168 |= 1` in
  `func_0012e4b0`: in battle, ai/partyctl.nostrict.c sends the party at the target.

## What trictx changes (port-only, `#ifndef KH1_PS2`; the PS2 build is unchanged)

- `func_0012cc38(3, id)` stores `kh1_tri_id = id` instead of the 4th entry. `func_0012ccb0(3)` sets
  `kh1_tri_grey`, so the action is not shown and not taken. `func_0012d930` clears both with the entry each frame.
- `func_0012d468` no longer calls `func_0012d188`, so Summon is out of the magic list. `kh1_tri_summon`, called
  after `func_0012d930` in `func_0012dc70`, puts the summons in the 4th entry:
  - id 6, opening `D_002E3080`;
  - 79 while a summon is out;
  - dim when none can be cast, off as `func_0012d188` had it;
  - 66, the dash, when no summon is learnt.
- The triangle (`kh1_tri_fire`, from `func_0012e4b0` in place of the party's bit):
  - while an action is shown, it takes it as choosing the 4th entry did: `func_0012dea0` on the top list's entry 3
    holding it, with the entry put back after. An action the circle had to hold (`o->f0 & 0x10`) is held by the
    triangle;
  - otherwise it orders the party as before.
- hud/cmdmenu.c:
  - the summons' list (kind 3) opens beside the 4th entry when the top list is its parent;
  - after the lists, `kh1_tri_banner` (host/port/tribanner.c) draws the action above the menu: the bar (below), the
    game's own triangle glyph (the L1 shortcut frame's part 3, `D_0064FD60 + 576`: 14 x 14, part 2 the circle, 4 the
    square) at its left, and the name in the menu's glyphs (`func_00239558`).

## The bar (#539)

The menu's pieces are light sprites of one 128 x 128 texture (`D_00426790`, image 2 of command2/uitex.bin) that take
their colour from the vertices (`func_00239860` one colour, `func_00239b90` four). The top list's set `D_00650120[0]`:

| field | piece | texels (u, v) | shape |
|---|---|---|---|
| `xc` | the header | (2, 2)-(101, 21) | closed, rounded top corners, its right end filled |
| `x14[i]` | a middle entry | (2, 24)-(101, 45) | open at the top, square right corners |
| `x18` | the last entry | (2, 48)-(101, 69) | open at the top, only the bottom right corner rounded |
| `x20[0]`, `x20[1]` | the selected entry's shadow and frame | (2, 100)-(101, 123) | one filled bar, 100 x 24, right end rounded |
| `x20[2]`, `x20[3]` | the lower and upper half of its field | (2, 85)-(93, 97), (2, 76)-(93, 82) | 92 wide, 6 px in, 2 px down |

An entry's top edge is the lower edge of the piece above it. The bar was `x14[0]` alone, so its black field reached the
top and its right corners were square (reported by the owner on 0.8.322). It is now the selected entry, the only closed
piece with both right corners rounded: the frame in the bar's green (0x18 0x70 0x24; the menu's blue is 0x14 0x38 0x77),
then the field, black running down into half that green as the menu's runs into blue.

- It is drawn from `TRI_Y - 2`, 24 high: the field stays where the entry's was (20 high from `TRI_Y`), the 2 rows above
  it are the new top edge, and 2 rows stay free above the COMMAND header (y 260).
- The shadow (`x20[0]`, 3 px down and right) is left out: it would fall on the header.
- The menu starts the selected entry's tracks (its slide and fade in) again at every cursor move, so the bar draws copies
  of the pieces with the tracks off. Its place and alpha are still the first entry's (`x14[0]`), so it slides in with the
  menu's entries.
- All of it goes out in the bar's one send, so the wide view's anchor (host/port/hudanchor.c) moves it with the menu.
- Checked on Vita3K at a save point (window grabs of one frame, `wide=1` and `wide=0`): against the build before, only
  pixels of the bar differ; with `trictx=0` none do. The longest name looked at, Ragnarok, ends well inside the field.

## Host

`KH1_HOST_TRIFORCE=ID` shows an action though none is near, to look at the drawing in `KH1_HOST_SHOT` pictures. The
host's shots do not draw the HUD's textured sprites (the menu's bars are missing there too), so the bar is checked on
Vita3K (`hold=` with `CAPTURE=1`, docs/autopilot-routes.md) or the Vita; the text shows on the host.
