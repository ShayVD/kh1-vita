# Cached-run matrix-overlap joins (0.0.97)

## Evidence from 0.0.96

The 0.0.96 heavy-view capture still produced about 638 backend draws per
presented picture. Existing cached-run joining reported, in each approximately
two-second watchdog window:

- about 1,475–1,534 cached runs successfully joined;
- about 7,925–8,242 runs beginning after another command;
- no rejection for a different pipeline/texture/cull state;
- about 375–390 runs rejected only because their matrix home was before the
  preceding draw's matrix end; and
- no rejection for uniform-ring or index-list capacity.

The third category is a narrow opportunity that does not require reordering
commands or changing state. The old recorder rejected every overlap without
checking whether both runs requested the same matrix values in those slots.

At roughly 25 presented pictures per watchdog window, eliminating all such
rejections would remove at most about 15 backend draws per picture. Actual
coverage depends on how many overlaps are identical and is measured by the new
counters rather than assumed.

## Implementation

`vb_join` now handles an incoming cached run whose matrix interval starts
before the preceding joined draw's matrix end as follows:

1. locate the already-recorded bytes for the overlapping `u_m` slots;
2. compare them byte for byte with the incoming matrices;
3. reject the join exactly as before if any byte differs;
4. if all overlap is identical, reuse those slots and append only a
   non-overlapping tail, if one exists; and
5. join the index lists through the existing 32-bit relative-index path.

The byte comparison is intentionally strict. Numerically equivalent but
bit-different floats do not join. This avoids changing NaN payloads, signed
zero, rounding history, or any shader-visible bit pattern. The existing checks
for command adjacency, pass, pipeline key, texture, palette, cull mode, vertex
layout, index span and ring capacity remain unchanged.

The original matrix home is retained in the joined-run cache identity, so
`natjcb` replay still describes the original vertices and matrix indices.

## Controls and counters

The optimization is enabled by default:

```text
natvboverlap=1
```

Set `natvboverlap=0` in `ux0:data/kh1/config.txt` and restart the game to
restore the old unconditional rejection for an A/B comparison.

The existing `natvbjoin=` watchdog line now reports:

```text
natvboverlap=1: ... N with identical overlapping matrices ...; M overlaps differed
```

`N` is the number of backend draws removed by this new path in the window.
`M` proves that different matrices continue to take separate draws. The old
`a home before the draw's matrices' end` count now contains only overlaps that
were disabled, could not be represented, or differed.

## Validation

The command-buffer host test covers both sides in one sequence:

- two cached runs with the same two matrices at home zero join into one command
  with two primitive groups; and
- a third run with different matrices at the same home remains a separate
  command.

The explicit off switch also keeps identical overlaps separate. The complete
command-buffer test passes **82 checks**, including command replay,
GXM call replay, pass order, transfers and DATE behavior. The macOS test driver
still stops earlier because of its existing BSD/GNU `sed` incompatibility, so
the command-buffer binary was compiled and executed directly.

Hardware validation must confirm three things: no visual change or skipped
draw, nonzero identical-overlap joins in the heavy view, and a corresponding
drop in backend draw calls. If identical-overlap coverage is small, the next
draw-count work must target command boundaries or kept index lists rather than
relaxing matrix equality.
