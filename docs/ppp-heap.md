# The effects' heap ran out (0.0.212, Second District, 2026-11-23)

## The crash

`psp2core-1795482911-0x0000343941-eboot.bin` shows a data abort in the game thread (`KHDC00001`) at frame ~11,100. It
came at the Heartless wave before the Guard Armor. 0.0.212's code offset is 0x54000, the `w_block` anchor:
- `pc` `0x810fba90` is `func_00182588`, `src/ppp/pppsys.nostrict.c:478`: `str r3, [r0, #12]` with `r0` = 0.
- `lr` is in the same function, right after its call to `func_0017f958`.
- The caller is `func_0018dd08` (`src/ppp/kebornrnd.nostrict.c:412`, a Heartless birth effect).

`func_0017f958` is `func_00183a48`, the effects' heap allocator. It returns 0 when no free block is large enough, and
`func_00182588` writes through the result unchecked. That is the game's own code; on the PS2 the heap presumably never
fills. The heap is 512 KiB at `D_00595E40`, with its manager at `D_00615E40` (`func_00183a00` init, `func_00183b20`
free). The manager's +0xC counts the bytes in use.

Nothing in the port's own changes of that day touches the effects. `rbstale` is GPU-side. The merge's PPP changes are
logging (`pppstep.c`) and a host-only stack poison (`ppp.c`), and the decomp submodule's game code is the same. The
same fight ran without a crash earlier the same day.

## What 0.0.213 measures

A `ppp heap:` line per window gives:
- the KiB in use and the most so far;
- the blocks used and free;
- the largest free block and its lowest so far.

A steady climb means a leak: effects or instances that the port's paths (`pppffwd` fast-forward, skip runs) leave
allocated. A spike only in the fight means a peak beyond 512 KiB, or fragmentation (a small largest free block).

## 0.0.213 on the Vita: fragmentation, not a leak (2026-11-23)

There was no crash in 134 windows (Traverse Town, the Second District with the Heartless and the Guard Armor). Use
stays flat: 80-150 KiB of 512 in the Second District, 220 at the most, with no climb over the run. The largest free
block shrinks, though: 511 KiB at the start, ~350 in the first Second District windows, then 80-300, and **30 KiB at
the least**, with 36-103 free blocks. With the heap cut up like this, a request larger than the largest free piece
fails although over 300 KiB are free. That is 0.0.212's crash.

## pppheap (config `pppheap=`, host `KH1_HOST_PPPHEAP`, KiB; 1024 the default)

`func_00182058` sets the heap up in a 1 MiB buffer of the image (`kh1_ppp_heap_big`, bss), not the game's 512 KiB
at `D_00595E40`. It is in the image because DMA chains may point into the heap, and the walk takes only the image's
addresses. `pppheap=512` puts back the game's buffer. The `ppp heap:` line prints the heap's size.

Host island route: 1024 against 512, **0 of 140 digests differ**; 512 against the build before, 0 differ; no bad DMA
send. Selftest PASS.

## 0.0.214 on the Vita (2026-11-24): no crash

Traverse Town through the Heartless wave and the Guard Armor, 102 windows. With the 1 MiB heap, use peaks at 239 KiB,
and the largest free block never falls below **134 KiB** (it was 30 of 512). There was no crash and no new psp2core.

## Skip runs filled the heap (0.0.68, Disney Castle's hangar, 2026-12-02)

### The crash

The owner played build 0.0.68 (PR #374's VPK, `skipguard`) with `skipscenes=1`. The log and dump are in the main
checkout's `runtime/hw-crash-skip-pr374-20261202/` (not in Git). The raft's skip run on Destiny Islands' second day
was lifted by `skipguard` at frame 7,581, and the day went on. At the second day's end, three Disney Castle events
were skipped in a row: the courtyard (world 2 room 1, START at 36,360), the next scene (room 4, 36,743), and the
hangar (room 5, 37,937). The hangar's skip run never ended:

- `ppp heap:` went from 60 KiB of 1,024 at frame 37,986 to 287 KiB at 38,088. The log stops at 38,160.
- `psp2core-1796228751` shows a data abort in `KHDC00001` at address `0xc`:
  - `pc` is `func_00182588` (`src/ppp/pppsys.nostrict.c:497`), the write after `func_0017f958` returned NULL;
  - the stack is `pppVertexApFrame` -> `func_00184918` -> `func_00182588`, under `func_00182ec0`, the step that
    `host/ovr/pppstep.c`'s `func_00183840` runs.

### Reproduced on the host

ARM Linux build, the card copy of the raft route, `tests/host/pads/dc_hangar_skip_vita.txt` (new: `goto=2,1,1`, START
in rooms 1, 4 and 5). The hangar is reached at 3,984. START in the hangar at 4,900 / 5,300 / 5,700. `scenelog=2` now
prints a census every 16 frames of a skip run, with each effect's instance count, and the census lines give the heap's
use and its peak.

| START | `pppffwd=1` (0.0.68) | `pppffwd=0` |
| --- | --- | --- |
| 4,900 | heap peak 490 KiB | 89 KiB |
| 5,300 | 167 KiB | - |
| 5,700 | 712 KiB; one effect's instances (data key `036f5cb0`) 105 -> 1,868 | 104 KiB; the same effect 108-201 |

The Vita's START came later in the event, in game time, than these: the Vita's frames cover more vblanks when the
frame rate dips. There the heap ran out.

### Why

`pppffwd` (#186) steps a live effect once a pass of the stepper in a skip run. Its later checks were cut to
`time_only`: the effect's time moved on 0x1000 and its end was tested. But the check's `pppStepPrograms` is where each
instance's frame moves on, and where an instance past its life is freed (`pppDesObject`). So in a skip run instances
aged one frame a pass, 64 times slower than the effect's clock. Meanwhile the instances due by the effect's time (#186:
made at the next pass's step) were still made. An emitting effect's instances piled up until the heap had no room for
one more. `pppffwd=0` steps and checks 64 times a pass, and the heap stays near 100 KiB.

A first try stepped a pass in full once the heap passed a limit (256 KiB). That crashed the host at once: a full pass
over ~1,000 surplus instances overflowed the heap in that pass.

### The fix: pppffwdchk (config `pppffwdchk=`, default 1; host `KH1_HOST_PPPFFWDCHK`)

With `pppffwdchk=1`, a fast-forwarded effect's checks all run in full (the game's `func_00183878`, its draw flag 0 as
the stepper passes it). Only the later steps are left out. Instances age and end on the game's schedule.
`pppffwdchk=0` keeps the time-only checks, for comparisons.

Host, the same runs with `pppffwdchk=1`:

- START at 4,900 and at 5,700: the heap peaks at 65 KiB. The effect above stays at 96 instances.
- The skip runs end at the same frames as before: room 8 at 5,036 / 5,824, over at 5,042 / 5,830.

The first day's skip run (`di3_skip_vita.txt`, #186's measure, three runs side by side, `KH1_HOST_PCPROF`):

| frames | `pppffwdchk=1` | `pppffwdchk=0` | `pppffwd=0` |
| --- | --- | --- | --- |
| skip run, 4,002-4,386 (game-thread samples) | 1,527 | 1,533 | 12,743 |

In all three runs the room changes and `kh1-skip` lines are the same: Disney Castle at 4,388, over at 4,414. The skip
run's effect hash after it (`eefd5c70`) is also the same. #186's saving stays: what it saved was the steps
(`func_00182ec0`, the frame functions), not the checks.

`tests/host/pppffwd_test.c` (in `make test`) runs `pppstep.c` alone. Its stand-ins are a stepper and one emitting
effect, modelled on the game's. It checks:

- the instances stay bounded with `pppffwdchk=1`, as with `pppffwd=0`;
- the later steps are still left out;
- with the time-only checks the instances pile up (1,280 against 64);
- nothing is left out outside skip runs.

A copy of `pppstep.c` whose checks ignore `pppffwdchk` must fail it. The selftest also checks that `ppp.c` keeps
`pppffwdchk=1` as the default.

### Vita3K

VPK `KH-Vita-0.0.69.vpk`, built from this branch. The runs went through vita-port-kit's `v3k_run.sh` under the
autopilot's test lock: `dc_hangar_skip_vita.txt`, `goto=2,1,1`, `mc=ux0:data/kh1/mc-autopilot`, `skipscenes=1`,
`scenelog=2`, `cdasync=0`, `snd=0`, `frames=6900`. The logs are in the worktree's `build/r-dcskip/v3k/` (not in Git).

| run | result |
| --- | --- |
| `chk1` (`pppffwdchk=1`) | stop at 6,900; the hangar's skip run is over at 5,830; heap peak in it 88 KiB |
| `chk0` (`pppffwdchk=0`) | stop at 6,900; the same room changes and skip lines; heap peak in it 292 KiB |

Vita3K's START came at a gentler point than the owner's, so `chk0` did not run out here. The Vita run to ask the owner
for: this branch's VPK, `skipscenes=1`, and the second day's end with Disney Castle's three events skipped. Expected:
no crash, and the `ppp heap:` lines' "most so far" stay near 100 KiB.

## v0.3 on the Vita (2026-12-11): the same crash

The fix above was never merged, so the v0.3 pre-release (tag `v0.3`, commit `720b7c2c`) still had the time-only
checks. The owner's log, config and dump are in the main checkout's `runtime/hw-crash-20261211/` (not in Git).

- Build 0.3.0, `skipscenes=1`, `pppheap=1024`, the English patch's disc.
- Disney Castle's three events were skipped again: room 1 (START at 45,840, over at 46,071), then room 4 (START at
  46,196). Room 4's skip run stalled on room VM 1 (pc 233, instruction 24, argument 409), and `skipguard` lifted it at
  46,864. Then the hangar, room 5 (START at 47,196), whose skip run never ended.
- `ppp heap:` went from 59 KiB at frame 47,220 to 313 KiB (1,152 blocks) at 47,340. The 1 MiB heap was still too small.
- `psp2core-1796983101` shows the same data abort in `KHDC00001`: a write to `0xc`, `pc` at seg0+`0xa820c`,
  `func_00182588+0x2c` (`pppsys.nostrict.c:497`).
- `psp2dmp.py --stack` gives the same chain as on 2026-12-02: `func_00184918` <- `pppVertexApFrame` <-
  `func_00182ec0` <- `func_00183840` (`host/ovr/pppstep.c`, the fast-forwarded step) <- `func_00181738` <- the main
  loop.

### The symbols

A rebuild of `720b7c2c` does not give the installed eboot (SHA-1 `da4082ec…`). The two copies of the code differ
from `kh1_lang_detect` (`host/port/lang.c`) on:

- the installed `kh1_lang_detect` is 0x48 bytes longer;
- its data segment holds the English patch's text, like a `LANG=eniso` build's.

A `LANG=eniso` rebuild from `out/en.iso` matches the installed data except for code pointers and one counter. The
owner's log takes the plain English branch at runtime ("the disc's ELF is the English patch's"). So the owner's VPK
was most likely an eniso build made from an English disc image other than the one on the Vita, perhaps another patch
version. That build compiles both branches of `kh1_lang_detect`.

Everything below `kh1_lang_detect` (0x811ca3a0), the ppp code included, sits at the same addresses. The installed
`func_00182588` is byte for byte the rebuild's, so the symbols above are sure. The `pppstep.c` frames sit above the
shift, but they are the same as the 2026-12-02 dump's.

### Host, the fix on v0.3

The ARM Linux build of this branch, `dc_hangar_skip_vita.txt`'s START times (3,330, 3,660, 5,700), the Vita3K card
copied, `KH1_HOST_VITALIKE=1`, 6,900 frames. Both runs have the same room changes and skip windows (over at 3,488,
3,992, 5,830). The heap figures come from the skip-run census lines:

| run | heap peak | most in use at a census |
| --- | --- | --- |
| `KH1_HOST_PPPFFWDCHK=1` | 88 KiB | 64 KiB |
| `KH1_HOST_PPPFFWDCHK=0` | 712 KiB | 535 KiB |

### Vita3K, the fix on v0.3

`KH-Vita-0.3.1-pppffwdchk.vpk`: `720b7c2c` with the fix, `LANG=en`. Same route and arguments as above:

| run | result |
| --- | --- |
| `chk1` (`pppffwdchk=1`) | stop at 6,900; skip runs over at 3,488, 3,992, 5,830; heap peak 88 KiB |
| `chk0` (`pppffwdchk=0`) | stop at 6,900; the same room changes and skip lines; heap peak 217 KiB |

The hardware run is still needed: the owner's route (Disney Castle's three events skipped, with the room-4 stall
that `skipguard` lifts) on a VPK with `pppffwdchk=1`. Expected: no crash, and "most so far" near 100 KiB.
