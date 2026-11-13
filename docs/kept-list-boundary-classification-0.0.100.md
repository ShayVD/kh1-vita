# Kept-list boundary classification (0.0.100)

## Motivation

The 0.0.99 hardware capture proved that CLUT boundaries are required palette
binding changes: zero of 68,844 CLUT boundaries were redundant or
state-compatible. The next large boundary class was a preceding draw that
reads an immutable kept 32-bit index list (`xi32 == 2`): 63,485 occurrences in
30.044 seconds, or 167.07 per presented picture.

Three independent paths create those kept lists. Their cost and safe
materialization options differ, so build 0.0.100 records the producer before
considering an implementation.

## Producer tag

`KH1Cmd.xkeep` uses existing structure padding and is set only when a draw is
changed to `xi32 == 2`:

| Log field | Producer | Materialization context |
| --- | --- | --- |
| `natbjk` | A renderer-B chain list kept by `natbjk` | The chain supplies a CPU 32-bit list when the draw is created. |
| `natjc` | A map-operation list kept by `natjc` | Built from cached runs and stored in the shared kept-list arena. |
| `natjcb` | A joined cached-run list replayed by `natjcb` | Its original 16-bit run lists are known while the replay is followed. |
| `unknown` | Missing or unexpected tag | Must remain on the old path. |

Adding the byte does not increase `KH1Cmd`: it occupies padding immediately
after `xi32`. All commands are zero-initialized, so ordinary draws remain
`KH1_KEEP_NONE`.

## Compatibility probe

For every kept-list rejection, the normal build also evaluates the same
front-door tests that `vb_join` would use if the preceding list were
extendable:

- cached native draw validity;
- cull mode and vertex kind;
- texture and palette slots;
- render pass; and
- complete batch key.

The log reports producer totals followed by compatible totals in the same
order:

```text
kh1-vita: natvb kept boundary: natbjk ..., natjc ..., natjcb ..., unknown ...;
otherwise state-compatible ... / ... / ... / ...
```

Matrix ranges, cached-entry span and frame-ring room remain later checks and
are intentionally not predicted here. No kept list is copied, changed or
extended in 0.0.100.

## Safety and verification

This instrumentation changes only command metadata and counters. GXM continues
to read the same index bytes from the same `xoff` in `kh1_natjc_mem`.

The direct host command-buffer suite passes 87 checks. Its kept-list case
verifies both the `natbjk` producer bucket and the matching state-compatible
bucket, while all prior boundary, CLUT, overlap and rendering tests remain
green.

## Hardware decision rule

Use the stationary 30-second Destiny Islands view:

- A large compatible `natbjk` result supports retaining its already available
  CPU list pointer and materializing it only when a following run can join.
- A large compatible `natjcb` result supports materializing from its tracked
  original runs, avoiding a GPU-memory readback.
- A large compatible `natjc` result requires more care: its list may only be
  available in the shared GPU arena, and copying it back could cost more than
  the saved draw.
- A small compatible total closes the kept-list path and redirects work to
  command recording or VU/GS processing rather than draw joining.

Any later optimization must remain default-on with an explicit off switch and
must fall back to the unchanged kept draw when materialization or later join
checks fail.
