# Destiny Islands heavy view: 0.0.100 kept-list producers

## Capture

The user held the character and camera stationary in the broad Destiny Islands
view. After an uninterrupted 31-second wait, the complete log was fetched once
from `ux0:data/kh1/kh1.log` over read-only FTP.

The selected interval is watchdog 95,232–125,275 ms, game frames
3,771–4,515. It contains 15 complete watchdog windows and 372 presented
pictures in 30.043 seconds. Startup confirms build 0.0.100, vitaGL, the native
renderer and no skipped draws or crash.

Raw capture (ignored build output):
`build/hw/3d-heavy-0.0.100/live/kh1-heavy.log`, 1,096,864 bytes, SHA-256
`45032a5105fee1ee8a4ee5327c486d5ef24b9d5e3b22e745ae1185a3c0594a91`.

## Performance snapshot

The window presented 12.382 pictures/s. Per presented picture:

- game thread: 69.105 ms;
- GS worker: 58.022 ms;
- graphics thread: 80.352 ms;
- recording: 43.608 ms;
- submission: 37.129 ms;
- backend draw operation: 10.879 ms;
- backend draw calls: 644.737; and
- backend draw time: 16.874 us/call.

This capture is diagnostic rather than a performance A/B. The classifier does
not change rendering, and the workload/timing distribution differs from the
0.0.99 window.

## Kept-list result

All 13,727 kept-list boundaries came from one producer:

| Producer | Boundaries | State-compatible | Compatible share |
| --- | ---: | ---: | ---: |
| `natbjk` renderer-B chain | 0 | 0 | — |
| `natjc` map operation | **13,727** | **13,356** | **97.30%** |
| `natjcb` cached-run replay | 0 | 0 | — |
| Unknown | 0 | 0 | — |

That is 36.90 `natjc` boundaries and 35.90 state-compatible candidates per
presented picture. The distribution is stable: typical two-second windows
contain 925 boundaries and 900 compatible candidates.

## Decision

The kept-list path is a real draw-count opportunity, but specifically for
`natjc`. The chain and renderer-B replay paths do not participate in this
scene and should remain untouched.

The safe implementation is to materialize a `natjc` list into the frame index
ring only after all state, matrix-range and cached-entry-span checks pass and
only when the ring has room for both the existing list and the incoming run.
The existing list is already CPU-addressable at `kh1_natjc_mem + xoff`; check
mode and the Vita backend read that same address today. After materialization,
the unchanged `vb_join` path can append the incoming run.

Requirements for the implementation:

- default on, with an explicit `natjcext=0` and host-environment off switch;
- only `KH1_KEEP_JC` lists are eligible;
- no allocation or copy when later join checks would fail;
- exact counters for materialized lists, bytes copied, runs joined and no-room
  fallbacks;
- the kept draw remains unchanged on every failure; and
- host tests compare the resulting 32-bit list with the original kept bytes.

The hardware A/B must determine whether the saved draws outweigh reading and
copying the kept GPU buffer. If recording time rises without a corresponding
draw-count/FPS improvement, disable the path by default and retain the
measurement as a closed experiment.
