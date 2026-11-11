# Extending compatible natjc kept lists (0.0.101)

## Hardware basis

The 0.0.100 stationary Destiny Islands capture found 13,727 kept-list
boundaries in 30.043 seconds. Every list came from `natjc`, and 13,356
(97.30%) passed all draw-state checks except the immutable-list restriction.
Neither `natbjk` nor `natjcb` contributed a boundary.

Build 0.0.101 implements the narrow `natjc` opportunity. It does not change
the other kept-list producers.

## Implementation

With `natjcext=1` (the default), `vb_join` may extend a preceding
`KH1_KEEP_JC` draw:

1. The normal command-boundary, draw-state, batch-key, matrix-range, uniform
   ring and cached-entry-span checks run first.
2. The vertex ring must have room for both the complete old 32-bit list and the
   incoming run, including alignment.
3. The old list is copied from its CPU-addressable
   `kh1_natjc_mem + xoff` location into the frame ring exactly once.
4. The command becomes an ordinary ring-backed 32-bit indexed draw.
5. The unchanged join path appends the incoming run's widened indices and
   matrices.

The source list is bounds-checked against `kh1_natjc_bytes`. The command is not
modified when any check fails. No partial materialization is retained and the
incoming run falls back to its old separate draw.

The provisional `natjcb` follower is closed before materialization because a
map-operation `natjc` list is not a renderer-B replay list. This prevents the
two independent kept-list mechanisms from being confused.

## Scope and controls

Only `KH1_KEEP_JC` is eligible. `KH1_KEEP_BJK`, `KH1_KEEP_JCB`, unknown kept
lists and non-kept cached draws retain their previous paths.

Disable the optimization for a controlled A/B:

```text
natjcext=0
```

The host runner equivalent is:

```sh
KH1_HOST_NATJCEXT=0
```

The optimization is enabled by default so ordinary Vita testing exercises it.

## Counters

The watchdog reports:

```text
kh1-vita: natjcext=1: N kept lists materialized (K KiB copied), J following
runs joined, R left kept for unavailable bytes or ring room
```

`N` and `J` should be equal: materialization occurs only after every
non-ring join check passes. A difference indicates an unexpected later
fallback and should be treated as a bug. The byte total quantifies the CPU read
and frame-ring write that must be weighed against saved backend draws.

## Verification

The direct host command-buffer suite passes 89 checks. The new cases verify:

- the materialized 32-bit list is byte-for-byte the original kept list;
- the following run's indices are appended relative to the original draw's
  vertex base;
- one command and two primitive runs remain after a successful extension;
- list, byte and joined-run counters advance exactly once; and
- `natjcext=0` retains the old two-draw result.
- an out-of-bounds kept-list reference is not modified and takes the fallback.

## Vita A/B decision

Compare the same stationary 30-second Destiny Islands view with the 0.0.100
capture. The important measurements are:

- backend draws per picture and total joined runs;
- bytes copied per picture;
- recording and graphics-thread time per picture;
- draw-operation time; and
- presented pictures/s.

Keep the optimization enabled only if the reduction in draw/recording cost
outweighs copying the kept index lists. Correct rendering and zero skipped
draws are mandatory regardless of the timing result.
