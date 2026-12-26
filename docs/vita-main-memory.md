# The Vita's main memory

How much main memory the port has left, what takes it, and the crash that came from using it up (#530).

## The crash (0.8.317, 2026-12-26)

The owner went to save at Wonderland's first save point (world 4 room 3), after walking through rooms 4 and 1. The game
crashed. The log ends with:

```
Failed to create a rendertarget of size 678x384 for framebuffer 0x886976D8 (SCE_GXM_ERROR_OUT_OF_MEMORY).
Scene reset failed due to sceGxmBeginScene erroring (SCE_GXM_ERROR_INVALID_POINTER)
```

GXM makes a render target's own data from the app's main memory. vitaGL asks for it at the first scene on a new target,
and on a failure only logs a line. The next draw then writes its uniforms to address 0.

The memory was used up. The watchdog's `heap:` line shows what no block has taken:

| build | at the title | lowest seen |
| --- | --- | --- |
| 0.8.312 (0.4.15) | 6,144 KiB | 0 |
| 0.8.317 (0.4.20) | 4,096 KiB | -2,048 KiB, then the crash |

- The log printed the last number as 4192256: it is negative, and was printed unsigned. It is signed now.
- The kernel still gave out memory below 0, so this figure is a guide and not an exact limit.
- The 2 MiB between the builds are one table: `at_pool` in `host/null/gsmem.c` grew from 4 to 6 MiB of .bss in #477.

**Vita3K cannot show this.** It reports 160,768 KiB free whatever the port takes. Only the console's logs can.

It was the session's first menu. A room change had made one more full-size target thousands of frames before, and took
the figure to its lowest.

### Repeated on the console (2026-12-27)

The owner's save, a walk of a few steps onto the save point, TRIANGLE for the Save Menu, CROSS, then START, with `wide=1`:

| build | taken with `eatmem=` | at the title | lowest | result |
| --- | --- | --- | --- | --- |
| 0.8.317's code | 1 MiB | 3,072 KiB | -2,048 KiB | the owner's crash, at the Save Menu |
| the fix | 0 | 10,240 KiB | 4,096 KiB | both menus open and close |
| the fix | 2 MiB | 8,192 KiB | 3,072 KiB | both menus open and close |
| the fix | 8 MiB | 2,048 KiB | -2,048 KiB | memory ran out; targets of 256 x 192 and 256 x 256 left out, both menus open and close |

Without `eatmem=` the short route does not crash 0.8.317's code: it has not made the room change's target. `parambuf=`
is no way to shorten main memory: the parameter buffer is in CDRAM. The pictures of the last run were not looked at.

## What takes it

- the program: code, data and .bss, 122,363 KiB in 0.4.20;
- newlib's heap, 160 MiB, taken whole at the start;
- vitaGL's main memory pool (48 MiB), its rings and the parameter buffer (16 MiB), and the threads' stacks;
- each render target's own data.

CDRAM (48 MiB) and the physically contiguous part (26 MiB) are counted apart, and are free but for a movie's frames.

## What the port does now

- **`at_pool` is not .bss any more.** `kh1_plat_bigmem` (`host/vita/main.c`) takes its 6 MiB from the physically
  contiguous part, as ordinary cached memory. If there is none, it comes from the heap. `bigmem=0` takes the heap at once.
- **A new target's render target is tried first** (`rt_fits` in `host/vita/vitagl.c`). If it cannot be made for
  `rtscenes=` (8) scenes a frame, one scene a frame is tried. If that fails too, the target is left out and the log says
  so. The draws into it are skipped, and whatever reads it reads the GS memory behind it instead. On Vita3K with
  `rtfail=3000` the field menu stays up and works, but its middle shows coloured noise: the target left out is the
  picture of the room that the game takes as the menu opens. It is a last resort, not a good picture.
- **The menus' kept background** has one scene a frame, so its render target is made for one, as the shadow copies' are.
- **The VPK build has a limit on static memory** (`STATIC_MAX_KIB` in `tools/vita/build.py`, 118 MiB), and prints the
  program's size at each build.

On Vita3K the room, the field menu and its Items page look the same as in 0.8.317 (window grabs at frames 3500, 3900 and
4300 of `tests/host/pads/menus_wide_vita.txt`: only the Mac window's edge and corners differ).

`eatmem=N` is a test switch: it takes N MiB of the app's main memory at the start and keeps them, so that a short route
ends as short of it as a long game.

`rtfail=N` is a test switch: from GPU frame N on, no new target gets a render target. `rtfail=-N` allows only those made for
one scene a frame.

## Adding a large table

Do not make it static. Take it from the heap when it is first needed, or from `kh1_plat_bigmem` when only the CPU uses it
and it lives as long as the game. Then compare the `heap:` line on the console with the last build's.
