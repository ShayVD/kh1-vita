# Vertex-uniform row uploads (0.0.96)

## Why this is the next implementation

The 0.0.95 Destiny Islands capture established that the broad view is limited
by the CPU graphics path, not by GPU saturation or by raw geometry arithmetic:

- the graphics thread spent **74.462 ms per picture** in recording plus
  submission;
- submission alone cost **39.087 ms per picture**;
- the GPU was queued for **69.92%** of the capture rather than continuously;
- the backend still executed about **686 draws per picture**; and
- draw submission cost **13.259 ms per picture**.

The native vertex shaders declare `u_m[128]`, a 2 KiB default-uniform array.
Before this change, any changed uniform made vitaGL reserve a new vertex
uniform buffer and copy the program's entire vertex uniform buffer before the
draw. Most native draws read only a small consecutive subset of `u_m`.

This change attacks a measured part of submission without changing command
order, batching, shader math, vertices, indices, textures, or render targets.
It is deliberately lower risk than another geometry or batching rewrite.

## Implementation

The vitaGL KH1 fork now provides:

```c
void vglVertexUniformRowsKH1(GLint location, GLsizei rows);
```

The call describes the consecutive `float4` rows that the next draw can read.
When a vertex uniform upload is necessary, vitaGL copies only that interval
from its CPU shadow buffer into the newly reserved GPU uniform buffer.

The port calls it immediately before every backend draw:

- native shaders name `u_m[4 * mlo]` through `u_m[4 * nmat]`;
- non-native shaders name the single `u_xf` row; and
- fragment uniforms are unaffected because vitaGL stores them in a separate
  fragment uniform buffer.

The optimization is enabled by default. `ux0:data/kh-vita/config.txt` can set
`unirows=0` to restore full vertex-uniform-buffer copies for an A/B comparison.
No line is required for normal use.

The superproject now pins the merged vitaGL commit `49fd993` rather than the
pre-merge commit `0a7602f`. `make deps` builds that exact local library and
records its hash in `build/deps/vitagl.json`; it does not modify the global
VitaSDK installation.

## Runtime evidence

The normal watchdog `gpu ops:` line now includes:

```text
vertex rows N partial copies, K KiB (unirows=1)
```

These values come from vitaGL at the point where it actually performs a
partial copy, rather than from the port's requested ranges. Compare equal
30-second windows in the same save, position, and camera view:

1. run 0.0.96 normally (`unirows=1` by default);
2. repeat with `unirows=0` and restart the game;
3. compare picture rate, `gpu parts`, `draw` in `gpu ops`, graphics-thread CPU
   time, and the new partial-copy counters.

The primary correctness checks are an unchanged scene, no new skipped draws or
crash dump, and a stable draw/triangle count. The intended performance signal
is lower draw/submission time. This optimization does **not** reduce the number
of backend draws, so a modest gain or no visible FPS change remains a useful
result: it will quantify how much of the remaining per-draw cost is uniform
buffer traffic and whether the next step must instead target driver state or
draw coalescing.

## Validation before hardware

- the merged vitaGL library builds with the port's exact ABI flags;
- the backend audit requires and resolves `vglVertexUniformRowsKH1`;
- the Vita link verifies the extension is supplied by
  `source/custom_shaders.c`; and
- `unirows=0` retains the prior upload behavior for controlled comparison.

Hardware testing is still required because the final timing includes Vita GXM
driver and GPU-visible memory behavior that host tests cannot reproduce.

## Build artifact

The PT-BR hardware build completed with all **517/517** game files compiled and
the final linked-ELF backend audit passing:

- VPK: `build/VPK/KH-Vita-0.0.96.vpk`
- SHA-256: `b2ce9743001d4397260d0c5c197d0b8e2a989eb9a0901328ad71ce1ce2f2fd0c`
- port source commit embedded in the manifest: `b67f725a8feeb67410bf85d031d400e0082aee70`
- vitaGL commit: `49fd9933251613b82862e174eed9dc7c7ef6eed3`
- vitaGL library SHA-256: `593ea1c257a40180fc99cfe62f37be0f7f417564d4ec0c7fd15d1842f30b55dd`

The VPK passed archive CRC, required-file, SELF-magic, title-ID, version and
linked-backend checks. It has not yet been tested on hardware.
