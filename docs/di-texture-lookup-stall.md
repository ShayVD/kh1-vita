# Destiny Islands room 2: texture lookups at the cache's budget (#179)

The owner's Vita play on 2026-11-18 (build 0.0.170, `renderer=native skipscenes=1`; log pulled read-only to
`runtime/hw-pull-20261118T1342/kh1.log`, not in git) ran world 1 room 2 at ~5 pictures/s for about 60 s, frames
~10,150-11,200 (302 pictures in 60.1 s). This note names the cause from the code and the log, describes the fix
(`texrefuse=`, on by default), and lists the console run that should confirm it.

## What the log shows

A typical window in the stretch (watchdog at frame 10,197, 3 pictures):

| line | value |
| --- | --- |
| `gs worker` | 1,977 ms busy; the game waited 2,069 ms for it (`split:`) |
| `texture lookups (texskip=1)` | 683 lookups, 0 decoded, 1,916 ms |
| `texture lookups' parts` | 1,911 ms the cache's get |
| `texture cache's get by path` | 0 ms stamp hits, 12 block signatures, 54 raw words, **1,841 decodes (0 of them, 0 K texels)** |
| `texture layouts (texslots=256 texindex=1)` | 156 occupied, 170 indexed searches, 2,209 bucket visits, 2,107 candidates, 123 max chain |
| `texture cache (texcachemb=48)` | 12,156 K of 12,288 K texels held; 0 entries dropped; **of 0 decodes ... 90 a layout held with other bytes (changed)** |
| `texture cache (texver=2)` | 646 lookups, 410 stamp hits, 21 version hits, 14 signature hits, 0 decodes |
| `gs worker's texture work by GS address` | map pages: 485 lookups, 1,906,577 us |
| `gs worker ops` | `81123609` 1,738 ms (893 calls) |
| `loose textures` | 5 converted from GS memory (2,560 KiB) |

Over the 27 windows from frame 10,172 to 10,908 the cache's "decodes" path took 46.9 s, against 2,263 "changed" counts
and 0 decodes in most windows: **~20.7 ms per count**. The stretch ends at frame ~10,977, when 30 entries are dropped
for the budget and 41 textures are decoded; from frame 11,214 the path takes 0-2 ms a window.

## The cause, from the code

`host/port/texcache.c` `texcache_get`, on a lookup that is not a stamp, version, signature or raw-word hit:

1. reads the whole texture out of GS memory (`read`, pipes.c `tex_read`: `kh1_gsmem_read_rect`), hashes it (`fnv`) and
   compares it with every entry of the same layout;
2. counts what the decode would be (`changed` when an entry of the same layout holds other bytes; `redecodes` when the
   bytes are in the dropped-entry history);
3. asks `take()` for room. `take()` returns 0 when the budget is short and every entry was drawn this frame (`lru()`
   finds none), when every slot is held by such entries, or when `malloc` cannot supply the texels;
4. on that 0 counts `full` and returns 0. Nothing is remembered. pipes.c passes slot -1 on, and the GPU thread converts the
   texture as a loose texture (gxm.c `tex_loose`, keyed by the page stamp, so it converts again only when the bytes change).

The time is charged to path 5 ("decodes") from step 1 to step 4, but `decodes` counts only kept entries. **So the
"decodes" milliseconds with 0 decodes counted are refusals:** each one reads, hashes and compares a whole texture
(~20 ms on the GS worker, the map's 512 x 256 PSMT4 pages; the loose conversions in the stretch are 512 KiB each), then
throws the work away. `changed` (90 a window) counts them because their layout is held with other bytes; `full`, which
counts them directly, was not in the log (it is now, below).

Nothing records the refusal, so the next lookup of the same TEX0 at the same page stamp repeats it: in a frame (the
`texskip` shortcut covers only a repeat of the last lookup) and in every later frame, as long as the view draws more than
the budget. At ~30 refusals a picture and ~20 ms each, the GS worker is busy for ~600 ms a picture, and the game waits
for it.

Answers to the issue's questions:

- **What the "decodes" time is when no decode is counted:** refused decodes, read, hashed and compared for nothing (above).
- **Whether a full texel budget makes every lookup take the slow path:** no. The window's 410 stamp hits cost 0 ms and
  the 35 version and signature hits 12 ms. Only the textures the cache cannot keep take the slow path, but they take it
  on every lookup, because the refusal is not remembered. The log cannot tell which of `take()`'s three refusals it was
  (texels held stayed 12,156 K and nothing was dropped, consistent with a full budget of entries all drawn this frame, and
  also with an allocation failure while newlib's arena stayed at its 163,376 KiB maximum); the new `texrefuse` line
  counts them by reason.
- **The 123-long candidate chain:** in this 0.0.170 log `index_max_chain` is a maximum since boot, never reset per
  window (since #190 the watchdog resets it after each texture layouts line, so newer logs show each window's own
  maximum). It reached 123 at
  log line 14,150, long before the stall, and stays there. In the stall windows a search visits ~13 bucket entries
  (2,209 visits / 170 searches) and the stamp scan costs 0 ms: the chain is not the cost.

The other windows the issue names (frames ~2,037, 4,601, 8,541, 22,181, 23,543) have the same shape at a smaller scale:
lookups of 400-800 ms with the cache at its texel budget or at 256 of 256 slots, and "changed" counts above the decodes
(frame 22,181: 27 against 9).

## The fix: `texrefuse=` (pipes.c, on by default)

`host/null/pipes.c` `tex_lookup` keeps each refusal (`kh1_texcache_get` returned 0 for a texture that is not a target,
and `full` went up) in a 256-entry table keyed by TEX0 (TBP0, TBW, PSM, TW, TH) and the page stamp. A later lookup of
the same TEX0 at the same stamp is answered "not kept" without asking the cache: slot -1, no texels read, which is the
cache's own answer, so the GPU thread binds the same loose texture with the same bytes as before. A kept refusal is
asked again (the cache gets a new chance to keep it) when:

- the page stamp moves (new bytes: the key no longer matches);
- the cache has dropped an entry since (fewer texels or entries, or an eviction counted): room or memory may be there now;
- the retry period runs out: 600 frames with `texrefuse=1`, N frames with `texrefuse=N` (N > 1).

Switches: `texrefuse=1` (default) in config.txt, `texrefuse=0` asks the cache on every lookup as before. On the host,
`KH1_HOST_TEXREFUSE=0` / `1` / `N`.

What it does not change: texture bytes (a refused texture was already loose; texcheck and the texsrc check compare only
what the cache hands out), the cache's budget, its eviction order, or any lookup the cache answers.

Expected effect (estimate, not measured): in the frame 10,197 window the cache's get would drop from 1,911 ms to
~70 ms (the 1,841 ms of refusals go, except one read of each refused texture until a drop or the period), and the GS
worker from ~1,980 ms busy to ~150-250 ms. Whether the pictures/s rise depends on what limits next (the game thread or
the GPU thread); only the owner's hardware run says.

### Host test

`tests/host/texrefuse_test.c` (#188), run by `tests/port_selftest.sh` on macOS and Linux (32-bit where `gcc -m32`
links), includes the memo itself, `host/null/texrefuse.h` (the header pipes.c includes before `tex_lookup`), and looks
textures up as `tex_lookup` does against `host/port/texcache.c`. It fills a 16-texture budget with entries drawn every
frame, then looks up 4 more textures twice a frame for 50 frames: the refused textures are read 400 times with `texrefuse=0` and 4 times with `texrefuse=1`, the answers are the
same (0) either way, a new stamp is asked again, an eviction lets a kept refusal be asked again and kept, and the period
retry fires.

## The console run that should confirm it

VPK: the batch build that contains this change (`texrefuse=1` is the default; no config change needed). For an A/B, the
same VPK with `texrefuse=0` added to config.txt, one restart per config.

Route: Destiny Islands, world 1 room 2, the view the owner held from frame ~10,150 (the stretch of 2026-11-18). Hold it
~60 s.

Log lines that must change (per 2 s window in the stretch):

| line | 2026-11-18 (texrefuse absent) | expected with `texrefuse=1` |
| --- | --- | --- |
| `texture lookups (texskip=1): ..., N ms` | 1,400-1,980 ms | under ~100 ms |
| `texture lookups' parts: ... the cache's get` | 1,400-1,900 ms | under ~100 ms |
| `texture cache's get by path: ... X decodes (0.0.49: 0 of them` | X = 1,400-1,900 with 0 decodes | X near 0 when 0 decodes |
| `texrefuse=1: R lookups refused by the cache ..., S lookups answered from a kept refusal` | (new line) | R small (first refusals and retries), S ~ the old refusal count |
| `gs worker: ... ms busy; the game waited ... ms` | ~2,000 / ~2,000 | well below |
| pictures a window (watchdog `shown`) | 1-3 | higher (the hardware decides) |

Lines that must not change: `texcheck=` 0 differ (when the check is on), the `texsrc` check's 0 differ, `loose textures`
conversions in the same range (the refused textures were already loose), and `texture cache (texcachemb=48)` texels held.
The `texrefuse` line's reason counts say which of `take()`'s refusals happened (budget, slots, memory); "no memory" would
point at newlib's heap rather than the budget as the next issue.

## The heap behind "no memory" (#499, 2026-12-24)

The arena maximum this log met is explained in docs/vita-gpu-memory-stalls.md, "newlib's heap": the cache's texels and
raw words, a 24 MiB index copy that is mostly empty, and the frame's texel chunks. `heapres=6` keeps a reserve by dropping
textures no frame drew for 120 frames. In a view that draws the whole budget, as this one did, no entry is that old, so
the reserve is not kept there and the refusals above can still happen; the `heapres=` line counts those times.
