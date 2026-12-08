# Wonderland's Trickmaster fight on 0.0.238: the crash and the boss with parts missing

The owner's run on 0.0.238 (`build/logs/0.0.238-fp`: `kh1.log`, `boss.jpg`, `crash.psp2dmp.tmp`; config with
`frameparts=1`): save 08 in Wonderland, rooms 4:3 e11 → 4:4 e13 → 4:9 e31 → 4:8 e30 → 4:3 e9 → 4:1 e2 (the Bizarre
Room, frame 23,928). `aw02_r011.evm` (Trickmaster's entrance) ran from frame 25,106 to 26,577, then the fight to
frame 46,488, whose `event starts` is the log's last line. The owner saw the boss with its head and upper body
missing and black zig-zag shapes where its arms are, and shortly after the app stopped. The system's crash dump
stayed at 0%: only `ux0:/data/psp2core-…-eboot.bin.psp2dmp.tmp`, 5 KiB, was written.

The log names nothing: no NaN player (`view:` lines: 4-5 NaN words, as in every room), no failed allocation
(`texoom=1: 0`, `0 creations failed`, CDRAM never short), no bad DMA send, no refused natobj part, objtex's and
otkeep's checks clean. The log thread writes in batches, so the last second or two before a crash is not in it.

## The crash: an event effect's 12-byte local and a 16-byte write (fixed)

**The dump is readable.** The `.tmp` is gzip cut short; its first 15 KiB decompress and hold the `THREAD_INFO` and
`THREAD_REG_INFO` notes. `tools/vita/psp2dmp_threads.py DUMP --elf build/symbols/0.0.238/kh1.elf --code-off 0x12000`
prints them (the code offset is the log's `image: code 81012000` less the ELF's 0x81000000; the threads waiting in
`sceKernelDelayThread` land there, which checks it):

```
thread 40010003 KHDC00001  status 00000001 stop 30004 (data abort) pc 810e72f2  func_0011f130 proc.c:131
regs   40010003 KHDC00001  r0=00000000 r1=89200b84 r2=c28df638 r3=816f2e90 r4=3f800000 r5=818cc3a0 r6-r11=0
                           r12=89200b84 sp=89200c08 lr=810e72f3 pc=810e72f2 cpsr=680f0030
```

The game thread stopped on a data abort in `func_0011f130` (src/util/proc.c, a frame-callback list's run) at
`ldrh r3, [r4]` (`n->flags &= ~0x10`), right after the call to the node's callback and the empty `func_0015f010`.
r4 is the node, and it is `0x3f800000`, the bits of `1.0f`. r5, the list, is `0x818cc3a0`: less the data offset
(0x120000) it is `D_0062A630`, the event effects' task list (src/event/effect.c `func_001dd148`). r0 = 0 is the
callback's return.

**The callback.** One task of that list, `func_001df698` (effect.c; registered by the script call `func_001df708`,
"keep D_0062A428[0] at bone stk[sp-1] of VM stk[sp-2]'s entity"), passes a local `EvVec4 v` to `func_001315c0`
(src/obj/objbone.c), which writes a whole quadword (`PlatVu0CopyVector`) and then `out->w = 1.0f`. Session 137 gave
the local its fourth word, but under `#ifdef KH1_HOST` only, and the Vita build defines `KH1_VITA`, not `KH1_HOST`
(tools/vita/build.py). In 0.0.238's ELF `func_001df698` is `push {r4, lr}; sub sp, #24` with `v` at sp+12, 12 bytes:
the fourth word lands at sp+24, the saved r4. The callback returns 0 with r4 = 1.0f, and its caller's next use of
its node stops the app. Every call of it that reaches `func_001315c0` does this, so it had never run before in this
run: most likely the event after Trickmaster's defeat (it starts at the log's last line) is the first that keeps an
effect on a bone this way.

The host never saw it: its build has the fourth word. `tools/host/localcheck.py`, which looks for exactly this
(a local smaller than what its callee writes, portability rule 15), compiles src/ with `-DKH1_HOST`, so it checked
the host's frame.

**The fix** (src/event/effect.c, in the `decomp` submodule): the four-word local on every target but the PS2
(`#ifndef KH1_PS2`; the PS2 build keeps its 12-byte local, so the matching build is unchanged). Compiled for
the Vita, `v` is at sp+8, 16 bytes, inside the 24-byte frame; the saved r4 is at sp+24. No switch: an off switch
would only bring the stack overwrite back. The only other `#ifdef KH1_HOST` in src/ are mapcoll.c's two (a
`flags` word set to 0 that the EE leaves as stack leftover): not an overflow, left as they are.

## The boss with parts missing (not found yet; a measurement added)

`boss.jpg`: the legs and the hips drawn right; above them the accordion arms in flat black and grey (no shading,
no texture to see) and a grey triangle; the torso and the head not there; the lock-on ring where the head should be.

What the log rules out, for the whole fight (188 windows in room 4:1):

- natobj (renderer B's native parts): no part refused, no reserve full, no failed build, no flip between native
  and chain, no P13 part native (the skinned parts went on their chains as before);
- objtex / otkeep: no wait ended by another texture's draw, no whole bind with another answer (their check modes
  were off: `objtex=1`, `otkeep=1`);
- texture memory: nothing dropped, nothing failed.

What changed near the end, and only there: natobj's mesh reserve. It grows room after room, because meshes are given
back only when room is wanted (natobjevict): 2.5 MiB in 4:3, 3.5 in 4:4, 4.9 in 4:9, 6.0 in 4:8, and in the
Bizarre Room 7.6-8.0 of its 8 MiB. The run's only mesh evictions (4, then 2) and b3870gpu's only "evicted in use"
(2) came in the two windows around frames 45,400-46,000, some 30 s before the crash. By the counters they did no
harm: no mesh was built again after them, so no evicted part was drawn natively again, and no part went back to its
chain (flips 0). But the line did not say which parts they were.

**Added** (host/port/natobj.c, host/vita/keys/keys_natobj.c, a line only in a window with evictions):

```
kh1-vita: [O4] natobjevict parts (first N): CHAIN[/z] (A draws ago, K KiB) ...
```

the part's chain, how many natobj draws ago its mesh was last drawn, its room's size and `/z` for P11 / P15's z rule.
A boss part evicted a few draws ago would say the eviction took a live mesh; parts thousands of draws old are
earlier rooms' models.

### 0.0.239: eviction ruled out

`build/logs/0.0.239` (`kh1.log`, `boss.jpg`): no crash at the fight's end (the effect.c fix holds), but the boss's
body is still missing. The legs, the accordion arms, the batons and the purple collar draw; the big torso and head do
not. All 124 `[O4] natobjevict` lines say 0 meshes evicted, and the "natobjevict parts" line never prints. The fight
windows are otherwise clean too: nothing refused, no flips, `natobj13` 0 refusals, objtex 0 waits ended by another
texture, otkeep 0 other answers. The owner's config has `natobj13=1`, so P13 (skinned) parts stay on their chains, in
both runs.

Trickmaster's parts, read offline (natobj_test with a per-part print, `build/natobj-models-tm/xa_aw_3000.mdls`):

- the first table: 12 P18-layout parts with 1-26 bones each, every one a single bone group. Parts 3/4/5 and 6/7/8
  share a slot, so they are alternatives picked by the mask byte;
- the second table: 3 xyz-only (P10) parts. Part 0 (chain +0x5bfc0) has 72 bones in 2 groups and 1606 vertices.
  P10 is the shadow pass's untextured strips, drawn in a flat colour (vu1_draw.h `nd_10_setup`).

Every mesh, its lit form and its bone groups match their packets. So the meshes are right. Any natobj fault would
be in how a part is drawn: its target, z, or its alternate (the mask byte). The next step is a config-only bisect
(no VPK), below. One suspect is the P10 shadow part. If it is drawn natively into the screen's target with z, it would
hide whatever is drawn after it there.

## On the Vita (0.0.239)

1. The crash: play Trickmaster to the end (from a save before the fight). The event after the defeat should start
   and run.
2. The parts: if the boss loses its head again, note the time (or the frame from the watchdog line) and send
   `kh1.log`. Worth one run with the check modes in `config.txt`: `otkeep=2` and `objtex=2` (each bind done whole
   and compared; slower), which name a texture bound wrong at the moment it happens; and if it still shows, one
   run with `natobj=0` to tell renderer B's native draws from the rest.
3. After 0.0.239 (no eviction), config only, one key change a run, the same build:
   - `natobj=0`. If the body draws, natobj is the cause. Then try `natobj=2` with `natobjprog=0x4a800`, which is
     every program but P10, so the shadow part goes back on its chain. If the body is back, the native P10 draw is
     the cause. If not, try `natobjpack=0`, which puts the parts over 31 bones back on their chains;
   - if the body is still missing with `natobj=0`, the cause is outside natobj. Then try `objtex=2` with
     `otkeep=2`.
