# Texture layout indexing and slot capacity — 0.0.76

This is the first implementation following the
[0.0.75 Destiny Islands capture](destiny-islands-deep-profile-0.0.75.md).
The capture showed recurring slot evictions and redecodes (median ten per
two-second window), with no byte-budget eviction. Increasing the byte budget
would not address that limit. Texture lookup also remained a measurable CPU
cost. The [user-supplied hardware log](log-review-0.0.76.md) confirms the new
defaults and removal of slot pressure in its stable heavy interval. That
interval still runs at approximately 10 FPS; a controlled FPS improvement is
not established.

## Implementation

The decoded-texture cache now defaults to 256 slots, previously 128. The
configured decoded-texel byte budget is unchanged. More slots can retain more
small textures within that budget and avoid discarding a reusable texture only
because all 128 entries were occupied. Actual retained texture memory can
increase; the byte budget is not a limit on total process memory, raw copies or
backend allocations. Watch heap headroom during the hardware comparison.

Slow lookups use 256 hash buckets keyed by texture layout, rather than repeating
a full scan for each validation stage. Each bucket contains every occupied slot
assigned to it, including multiple versions of the same layout. Candidates are
filtered by the full layout and visited in the same circular order as the old
scan, starting at its hint. Stamp, content-version, signature, raw-word and
decoded-texel checks retain their precedence. Hash collisions do not imply a
texture match. Render-target bypass and current-frame eviction protection are
unchanged. The hinted stamp-hit path still returns directly.

Bucket chains change only when entries are inserted or dropped. Hint values are
now 16-bit because the one-based reference to slot 255 is 256. Backend texture
arrays are rebuilt with the larger storage limit. Cache capacity is fixed at
initialization; restart the game after changing it.

## Controls and telemetry

Both normal and debug configurations enable the change by default:

```ini
texslots=256
texindex=1
```

Use these combinations for a controlled comparison after restarting:

| Settings | Purpose |
|---|---|
| `texslots=128`, `texindex=0` | Original capacity and circular lookup |
| `texslots=128`, `texindex=1` | Isolate indexed lookup |
| `texslots=256`, `texindex=0` | Isolate increased slot capacity |
| `texslots=256`, `texindex=1` | New defaults |

Only 128 and 256 are accepted capacities. The circular-lookup option still
maintains the index on allocation/drop; it is a comparison within this build,
not a binary-identical reproduction of 0.0.75. Host equivalents are
`KH1_HOST_TEXSLOTS` and `KH1_HOST_TEXINDEX`.

Startup logs report effective settings. The watchdog adds occupied/peak slots,
indexed slow searches, bucket nodes visited, matching candidates and maximum
observed chain length. Search/visit/candidate counts cover the log window;
peak occupancy and maximum chain are cumulative. Existing byte, eviction and
redecode counters remain the primary checks for pressure and retention.

## Validation

`tests/host/texcache_index_test.c` compares indexed and circular searches at the
same capacity across 60,000 lookups, with five callback configurations and both
capacities. It checks fresh texture contents, selected slots, original cache
statistics and bucket membership/order through content changes, raw/signature
checks, eviction and target bypass. It also exercises slot 255's hint and a
fully pinned frame.

A synthetic cycle through 160 small textures decodes 480 times with 128 slots
and 160 times with 256 slots over three cycles. Both remain below the byte
budget. This demonstrates removal of slot pressure in that fixture; it is not
a game FPS measurement. The existing texture-cache test also passes all 33
checks. The full Linux `tests/port_selftest.sh` passes, including texture formats,
command recording and submission, VU state, PPP ownership and descriptor alignment.
The canonical PT-BR Vita build compiles all 517 game files and links 1,984 objects.
Package CRC, required files, SELF magic and title/version checks pass. The final
ELF has the cache controls and no deep-profiler provider imports.

A 5,800-frame host replay with the same 128-slot capacity compares circular
and indexed lookup: all **23 checkpoints have identical GS state, memory and
command digests**, and both runs exit successfully. The replay includes VU0
model/effect builder calls. It uses translated VU1/GS command recording, not
the Vita's native GPU renderer; it is not a hardware picture comparison.
Artifacts are in ignored `build/reports/texcache-0.0.76/gs-comparison.json`.
An optional legacy-GXM software pixel replay was stopped for execution cost
before the 3D portion: its ten completed early target hashes match across
128/circular, 128/indexed and 256/indexed modes. That partial boot/title check
does not establish visual equivalence throughout gameplay.

## Hardware follow-up

The user uploads and installs the normal PT-BR 0.0.76 VPK. This build does not
enable the opt-in deep-profiler integration. If a previous diagnostic session
left profiler providers active, reboot before the normal-build comparison.
Load the same save, return to the broad Destiny Islands view and hold position
and camera steady. The user guides the measurement. Compare frame time,
texture-cache time, slot/budget evictions, redecodes and heap headroom; check
animated textures, transitions and save loading for visual or stability issues.
Do not claim a performance gain until those hardware observations are available.
