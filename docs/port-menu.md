# The port menu and the cutscene pause menu (2026-12-03)

The Vita port's own menu (host/vita/menu.c; called "the mod menu" in older notes and in docs/vita-build.md) pauses
the game and lists the port's options. Most rows are config.txt keys: they change live where the port can, and the
menu writes them back to `ux0:data/kh1/config.txt` when it closes. Each key the menu owns is rewritten in place, and
every other line, comments included, is kept as it was.

## Opening it

- A tap in the middle of the front touch screen (the middle third each way, let go within 0.6 s). The game never
  reads the front touch screen, since the PS2 had none.
- **L + R + START** (new). While L and R are held, pad.c keeps START from the game, so the combination never opens
  the game's own pause.

`menuopen=` (Settings tab, "Open this menu") chooses between them: `3` (the default) either one, `1` the tap only,
`2` the buttons only.

## Controls inside the menu

D-pad up / down picks a row, left / right change it, and L / R (or a tap on a tab's name) move between tabs. The
**confirm button** (circle, or cross with `swapox=1`) changes a row or runs its action. The other face button, START
and triangle close the menu. On the screen, a tap on a row changes it (its left third steps back), and a tap outside
the panel closes the menu. After the menu closes, its buttons are kept from the game until every button is let go.

## Tabs

| Tab | Row | config.txt | Notes |
| --- | --- | --- | --- |
| Settings | Widescreen: 16:9 wide view / 4:3 stretched / 4:3 black bars | `wide=1/2/0` | live (the wide view needs the GPU picture) |
| Settings | FPS counter | `fps=1` | live |
| Settings | Volume, 0-100% in tens | `volume=N` | live |
| Settings | Frame catch-up | `latewait=1` turns it off | live |
| Settings | Status strip | `strip=1` | live |
| Settings | Open this menu: centre touch or L + R + START / centre touch only / L + R + START only | `menuopen=3/1/2` | live |
| Gameplay | Confirm button: Circle (Japanese) / Cross (Western) | `swapox=0/1` | live, for the whole game (below) |
| Gameplay | START in cutscenes: Pause menu / The game's own | `scenepause=1/0` | live (below) |
| Gameplay | Right stick camera: free / left-right only / off | `rcam=1/2/0` | live |
| Gameplay | Camera left / right: normal / inverted | `rcaminvx=1` | live, for the free camera and for left-right only (#537). An older config.txt's `rcam=-1` (free, left / right flipped) still works: it is read as `rcam=1` with `rcaminvx=1` |
| Gameplay | Camera up / down: normal / inverted | `rcaminv=1` | live |
| Gameplay | Rear touch as L2 / R2 / L3 / R3 | `reartouch=0` turns it off | live |
| Debug | Skip movies (CGs) | `skipmovies=1` | live; see docs/vita-build.md "The mod menu" |
| Debug | Destiny Islands: debug choice scenario | `distart=1` | from the next boot |
| every tab | Restart game | | press twice: the second press saves the options and runs `sceAppMgrLoadExec("app0:eboot.bin")`. Unsaved game progress is lost |
| every tab | Quit game | | press twice; unsaved game progress is lost |
| every tab | Close | | |

The **renderer** (`renderer=`) and **3D internal resolution** (`rscale=`) rows were removed. config.txt still reads
both keys, and the menu no longer writes them, so any lines a config.txt already holds stay as they are.

### The confirm button (`swapox=`)

The disc is the Japanese one: circle confirms and cross cancels. With `swapox=1`, pad.c swaps the circle and cross
bits in the libpad2 bytes the game reads (`PlatPadRead`), before padread's table `D_002C5990` turns them into the
game's bits. The swap therefore covers the whole game, its menus and the field, and also this menu's own confirm and
close buttons. When both buttons are held at once, nothing is swapped. A pad script's reads (`pad=`) are never
swapped.

`swapicons=` (config.txt only, default 1; 2026-12-13): with `swapox=1`, the HUD's circle and cross icons swap too
(host/ovr/hudicons.c). The HUD atlas, `command2/uitex.bin` image 1, holds all four face buttons on its last row. A
HUD sprite drawn from the circle's cell is drawn from the cross's cell, and the other way round. The L1 shortcuts'
frame then shows cross, triangle and square, and cross casts the first shortcut. Prompts drawn from other textures
(the text's own glyphs, the menus' pictures) are not covered. `swapicons=0` keeps the disc's icons.

`swapoxl1=` (config.txt only; 1 the default from 2026-12-12, 0 since 2026-12-13): with `swapox=1`, a circle or cross
pressed while L1 is held in the field (game state 3, field menu closed) is not swapped, so circle casts the first
shortcut as the disc's icon said. The owner wants cross to cast it, with the icon changed instead (`swapicons=`), so
it is off by default. Each button keeps the mapping it was pressed with until it is let go.

## The cutscene pause menu (`scenepause=1`, the default)

Before 2026-12-03, `skipscenes=1` made START during a cutscene skip it at once. Now the player's START in a scene
START could skip pauses that scene instead. The scenes are an event scene in the field, or a movie the event script
plays (the opening, the endings). Two choices then appear in the middle of the screen: **Pular cena** and
**Continuar** in the PT-BR build (`KH1_LANG_PTBR`), and "Skip scene" and "Continue" in the English build.

- While the menu is up, the game thread waits in its vblank, as it does for the port menu. The playing movie is held
  (host/port/movie.c `kh1_movie_hold`: the back end's pause, which holds its picture and its sound), and so is the
  game's sound. audio.c's `kh1_vita_snd_hold` stops the mixer. The tick thread runs at most `SND_AHEAD` ticks ahead
  of the mixer, so it stops too, and nothing is made up afterwards.
- The cursor starts on **Continuar**, so a second START or a stray press loses nothing. D-pad up / down moves the
  cursor, and the confirm button picks the selected choice. START and the other face button pick Continuar. A tap on
  a choice picks it.
- **Pular cena** does exactly what START's skip did (host/port/sceneskip.c `skip_it`): an event runs to its end in
  the game's own skip run, and a script movie fades out and ends. The skip runs at the next pad read, from the same
  place in the frame as before. The skip run's guard (`skipguard=`, docs/skip-run-stalls.md) is unchanged.
- **Continuar** lets the scene go on. In both cases the START that closed the menu is kept from the game until it is
  let go, so the game's own event pause does not open.
- START where nothing can be skipped is the game's, as before. That covers the event pause, menus, battles, a choice
  waiting for its answer, and the open name entry.
- With `scenepause=0`, START in a cutscene is the game's again (its own event pause, no skip).

### Pad scripts keep the at-once skip (`skipscenes=`)

A pad script has no one to choose, so its START still skips at once when `skipscenes=1`. This covers the host's
`KH1_HOST_SKIPSCENES=1` and the Vita's pad routes, which pin `skipscenes=1` (tools/vita/hw.game,
docs/tt-route-skipscenes.md). The routes, and the host digests that depend on them, are unchanged.
`skipscenes=` is no longer a menu row, and only a pad script's reads use it.

### How it is wired

1. `PlatPadRead` (host/vita/pad.c) passes the player's pad to `kh1_sceneskip_pad_live(data, 1)`. A pad script's
   reads go through `kh1_sceneskip_pad` (live 0), as on the host.
2. In a skippable scene, START is hidden from the game and `kh1_scene_pause_ask` is set (1 for a movie, 2 for an
   event).
3. main.c's vblank calls `kh1_vita_menu_poll`, which returns 2. `menu_pause(2)` empties the GS side's queues and runs
   `kh1_vita_menu_run(redraw, 2)`, which runs menu.c's `scene_run`.
4. `kh1_sceneskip_choose(skip)` records the answer. The next pad read runs the skip (or nothing).

Host test: tests/host/scenepause_test.c in tests/port_selftest.sh (18 checks, plus a mutant whose live START skips
at once, which the test must catch). The drawing and the buttons inside the menu are Vita-only and are checked on the
device.
