# Shortening the draw path on the Vita: GXM precomputed draws (research, 2026-11-14)

## The question

Would shortening the path from the port's commands to the GPU raise the number
of draws a frame can take, and is it worth a dedicated optimisation session?
Short answer: yes, because the limit is the CPU cost per draw on the graphics
thread, not the GPU. The native map is the best first case.

## The path today

Every step below runs on the CPU, on the graphics thread. Numbers are from
[gpu thread 0.0.140](gpu-thread-0.0.140.md) (the 0.0.142 `drawsplit=1` log), at
the wide island view, over a 2 s window.

| Stage | Where | Cost |
|---|---|---|
| Recording the commands | `host/null/pipes.c`, `host/port/cmdbuf.c` | ~950 ms per window |
| The port's translation | `host/vita/vitagl.c` | ~11.9 µs per draw |
| vitaGL's call | `vglDrawElementsPackedKH1` | ~7.4 µs per draw |
| GXM | `libgxm` | not separated |

Breakdown of the port's translation (11.9 µs): matrices 5.4, texture and
uniforms 2.5, checks 1.6, program 1.3, attributes 1.1.

Breakdown of vitaGL's call (7.4 µs): scene and fragment 0.76, textures 0.79,
vertex program 1.23, uniforms 1.90, stream and draw 2.68.

A window holds about 17,700 draws: map 4,125, other native 12,177, ring 1,427.
The GPU hardware is not the limit here; the thread that feeds it is.

## What GXM offers

Verified against `~/vitasdk/arm-vita-eabi/include/psp2/gxm.h`:

| Purpose | Functions |
|---|---|
| Build a draw once | `sceGxmPrecomputedDrawInit`, `sceGxmGetPrecomputedDrawSize` |
| Build vertex-side state once | `sceGxmPrecomputedVertexStateInit`, `sceGxmGetPrecomputedVertexStateSize`, `sceGxmPrecomputedVertexStateSetUniformBuffer`, `sceGxmPrecomputedVertexStateSetDefaultUniformBuffer` |
| Build fragment-side state once | `sceGxmPrecomputedFragmentStateInit`, `sceGxmGetPrecomputedFragmentStateSize`, `sceGxmPrecomputedFragmentStateSetTexture`, `sceGxmPrecomputedFragmentStateSetUniformBuffer`, `sceGxmPrecomputedFragmentStateSetDefaultUniformBuffer` |
| Replay | `sceGxmSetPrecomputedVertexState`, `sceGxmSetPrecomputedFragmentState`, `sceGxmDrawPrecomputed` |
| Write uniforms straight into a draw's buffer | `sceGxmReserveVertexDefaultUniformBuffer`, `sceGxmSetVertexUniformBuffer` |

The idea: the work vitaGL repeats on every draw (resolving program, textures,
uniforms, stream) is done once when the state is built, and a draw becomes a
few calls that point the GPU at ready-made data.

vitaGL (`third_party/vitaGL/source`) calls `sceGxmDrawPrecomputed` only for its
own blits, clears and the splash screen (`framebuffers.c`, `tests.c`, `misc.c`,
`splashscreen.c`), never for the game's draws.

## References

| Source | What it says |
|---|---|
| Sony SCEE, "De Re PlayStation Vita" slides: <https://www.jmeiners.com/shamans/papers/mobile/de_re_vita.pdf> | SGX543MP4+, tile-based deferred. The GPU consumes work in large jobs in submission order. Scenes (render-target switches) are pipelined vertex to fragment and each has a cost. Translucent fragments are shaded several times. |
| SEGA, Power Smash 4, PS Vita game conference 2012: <https://www.gamebusiness.jp/article/2012/04/03/5805.html> | The CPU was the bottleneck. They cut the cost of each draw call, moved skinning to the vertex shader, threaded the engine over the cores, and reached 960x544 at 60 fps. |
| Game Watch / Impress, 2013 Vita rendering article: <https://game.watch.impress.co.jp/docs/series/3dcg/20130213_586958.html> | Shadows, and the CPU reading GPU memory. |
| CEDEC 2013 timetable: <https://cedec.cesa.or.jp:443/2013/documents/guidebook/timetable_0822.pdf> | Vita talks on compressed textures and engine ports. No public talk found dedicated to libgxm draw submission; that material lived in Sony's closed SDK docs. |
| Copetti, PlayStation Vita architecture: <https://www.copetti.org/writings/consoles/playstation-vita> | Hardware overview. |
| Epic, "Bringing AAA graphics to mobile platforms" (SGX): <https://www.slideshare.net/slideshow/smedberg-niklas-bringingaaagraphics/36754982> | General SGX mobile guidance. |

Searches were done in English and Japanese, covering 2012 to 2014.

## The answer for this port

Shortening the path raises the draws a frame can take, because the cost is CPU
time per draw. The map is the ideal first case:

- natmap already lays its geometry out once in GPU memory;
- its textures are static within a room (natmap T1);
- one matrix per chain is shared by all draws of that chain, through one
  uniform buffer.

A map draw could fall from about 19 µs (11.9 + 7.4) to a few.

Limits:

- The map is about 4,100 of about 17,700 draws. The estimated saving is
  50 to 80 ms of submit per window, plus part of the recording cost.
- Objects (renderer B, about 12,200 draws) are the collaborator's area. They
  would take the same technique once the map has proved it.
- The texture is still resolved every frame by the GS worker's texture cache,
  so a precomputed fragment state has to be kept per texture slot.
- It touches the vitaGL fork and must coexist with vitaGL's own bound state.

## Plan

1. Proof of concept on the map's P0 draws: precomputed draws, the chain's
   matrix in one shared uniform buffer. Measure µs per draw against the ~19
   above.
2. P3 draws (fog, scroll rows).
3. Bring the model and the numbers to the collaborator for objects.
