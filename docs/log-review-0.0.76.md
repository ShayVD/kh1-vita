# User-supplied 0.0.76 hardware log

Source: `build/VPK/kh1.log`, supplied by the user; no device connection was used.
SHA-256: `78f8c68402400c613303acf5a0e2118e7c00d82aa113f291ae89e8434c13a400`.
The log identifies build 0.0.76, vitaGL, `pppnative=1`, `texslots=256`,
`texindex=1`, native rendering and a 48 MiB decoded-texture budget. ARM/GPU
clocks are 444/222 MHz. The file contains 171 watchdog snapshots and reaches
345.723 seconds, game frame 12,516 and 7,099 presented pictures.

## Findings

Every reported bad-DMA-send count and PPP fallback count is zero. There is no
recorded VU0 builder error. The session reaches world 1 and includes several
room transitions. This is evidence that the exercised paths ran; a log
alone cannot establish visual correctness or exclude every crash after its end.

The sustained heavy interval between watchdog timestamps **99,415 and 179,514
ms** contains 40 windows, **809 presented pictures in 80.099 seconds**, or
**10.100 pictures/s**. Individual windows range from 9.985 to 10.490 pictures/s.
The cache holds **174 entries**, above the previous 128-slot limit. Across these
40 windows it reports **zero decodes, redecodes, slot evictions and budget
evictions**. Cache-get elapsed time totals approximately **4.481 ms per presented
picture**, and indexed slow lookups visit approximately **28.35 bucket nodes
per search**, including alternate versions of the same layout.

The earlier instrumented 0.0.75 capture reported 12.546 ms of cache-get elapsed
time per picture and recurring slot evictions. Its profiling overhead, scene
alignment and workload differ, so the elapsed-time difference is not a
controlled speedup. The new log supports the intended retention behavior while
showing that removing this pressure does not resolve the roughly 10 FPS scene.

Across the intervals with a previous timestamp (startup excluded), the changing
session reports 109 slot evictions, three budget evictions and 40 redecodes.
Later it reaches all 256 entries; maximum chain length is 70. These counters are
not zero for every workload. Peak decoded retention is 12,280 K texels against
12,288 K configured. Peak reported allocated heap is **130,269 KiB**. The
`mallinfo` arena total is not the process's remaining memory; do not interpret
the small arena gap as all free RAM.

## Next implementation

Keep the cache defaults and address model-builder arithmetic next, following
the earlier inclusive `b3870` scope of 17.260 ms per picture. Start with bounded
matrix/vector kernels in that translated builder while preserving packet
construction, VU state, Q scheduling and the corrected descriptor alignment.
Retain a runtime comparison switch and scalar fallback. Validate state and
packet behavior before issuing a separate normal VPK for user installation.
