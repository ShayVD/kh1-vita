# CLUT boundary classification (0.0.99)

## Motivation

The 0.0.98 stationary Destiny Islands capture classified 77,694 cached-draw
boundary rejections in 30.044 seconds. CLUT/palette commands caused 70,709 of
them (91.01%, or 181.77 per presented picture). Uploads, copies, texture
uploads and pass splits caused none.

That result does not by itself authorize crossing a CLUT command. A command can
upload a CPU-backed palette, read a GPU target back as a palette, or merely
record a palette binding that emits no GXM operation. Build 0.0.99 separates
those semantics without changing the command list or any draw.

## Counters

Every boundary whose final intervening command is `KH1_CMD_CLUT` increments
exactly one of the first three counters:

| Log field | Meaning |
| --- | --- |
| `no-op` | No target source and `fill == 0`; `gxmrec.c` emits no GPU operation. |
| `CPU fill` | No target source and `fill != 0`; the command emits `PAL_FILL`. |
| `target readback` | The CLUT buffer lies in a tracked render target; the command emits `PAL_READBACK`. |

The same boundary also records:

- whether the preceding cached draw and incoming draw use the same palette
  slot;
- whether exactly one CLUT command separates the draws;
- whether that single command is a no-op and cannot affect the incoming draw
  (`redundant no-op`); and
- whether the two cached draws additionally pass the existing vertex kind,
  cull mode, texture/palette slot and batch-key tests (`state-compatible`).

For a non-indexed incoming draw, the palette slot is unobserved, so a single
no-op CLUT can be redundant even if the recorder's current palette slot has
changed. Matrix range, cached-entry span and ring-room constraints are not
included in `state-compatible`; they remain later `vb_join` checks.

The watchdog reports interval deltas in one line:

```text
kh1-vita: natvb CLUT boundary: no-op ..., CPU fill ..., target readback ...;
same slot ..., changed slot ...; single command ..., redundant no-op ...,
otherwise state-compatible ...
```

## Safety and cost

This is diagnostic instrumentation, always active in the normal build. It does
not remove, move or cross a CLUT command. Most boundaries add only counter and
slot comparisons. A redundant candidate also builds and compares the same
batch key used by the existing join path.

The host command-buffer suite passes 87 checks. It covers no-op, CPU-fill and
target-readback classification, a state-compatible no-op candidate, and the
0.0.98 invariant that detailed boundary reasons sum to the broad rejection
count.

## Hardware decision rule

Measure the same stationary 30-second Destiny Islands view. Interpret the
result as follows:

- If real fills or target readbacks dominate, do not cross them; investigate
  why the game changes palette content so frequently and whether the existing
  palette cache can suppress more repeated loads.
- If no-ops dominate but `redundant no-op` is small, the palette bindings are
  meaningful state boundaries and draw joining is not the correct target.
- If `state-compatible` is large, implement an opt-out, default-on path that
  omits only the proven redundant no-op command, then let the unchanged
  `vb_join` matrix/span/ring checks decide whether the draws can join.

No CLUT optimization is enabled in 0.0.99; this build supplies the semantic
evidence required to implement one safely.
