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
  - after the lists, `kh1_tri_banner` (host/port/tribanner.c) draws the action above the menu: the top list's entry
    bar with a green vertex colour (the bars take their colour from it; the menu's blue is 0x14 0x38 0x77), the game's
    own triangle glyph (the L1 shortcut frame's part 3, `D_0064FD60 + 576`: 14 x 14, part 2 the circle, 4 the square)
    at its left, and the name in the menu's glyphs (`func_00239558`). On the Vita (0.0.251) the bar shows as the
    menu's bar in green.

## Host

`KH1_HOST_TRIFORCE=ID` shows an action though none is near, to look at the drawing in `KH1_HOST_SHOT` pictures. The
host's shots do not draw the HUD's textured sprites (the menu's bars are missing there too), so the bar is checked on
the Vita; the text shows on the host.
