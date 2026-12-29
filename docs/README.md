# Development documentation

Start with [Development and debugging](development-debugging.md) for the local
toolchain, Wi-Fi access, firmware compatibility, build/test cycle, log analysis
and the tools evaluated for this port.

| Topic | Document |
|---|---|
| Native map renderer: design, all-maps survey, milestones | [natmap design](native-map-renderer.md) |
| The graphics thread after the native map (0.0.140): where its time goes, what can take it off the limit | [gpu thread 0.0.140](gpu-thread-0.0.140.md) |
| Cutting the CPU cost of each draw with GXM precomputed draws: path today, API, references, plan (research) | [vita gpu draw submission](vita-gpu-draw-submission.md) |
| origin/main #80–#95 merged (2026-11-15): what came, the conflicts, what it means for the next steps | [main merge 2026-11-15](main-merge-2026-11-15.md) |
| PR 99's review fixes (2026-11-16): main #96–#104 merged, C4's cut batches, drawrep off by default, host and Vita results | [PR 99 review fixes](pr99-review-fixes.md) |
| Native objects renderer (renderer B): costs per chain, milestones | [objects](native-objects-renderer.md) |
| Characters without an arm, a leg or the waist (#569): the word nobody writes, the `aimfix=` log line, the test key | [missing limbs](missing-limbs.md) |
| Disney Castle rooms 0 / 3 (#222): the shadow chains' extra 3D scenes, the 512 x 512 still, the CLUT readbacks; `dlsro` | [disney castle gpu](disney-castle-gpu.md) |
| The waterfall pool's fill and CPU cost; PPP effects' discard (`fxnodiscard`) | [waterfall](waterfall-fill.md) |
| A native b3870 (PPP flag-4 models projected on the GPU): design | [b3870](native-b3870.md) |
| origin/main merged (#67–#75) and the plan reviewed: map or renderer B | [main merge 2026-11-13](main-merge-2026-11-13.md) |
| Live view A/B on hardware: waterfall, sky, ground, horizon; loose 256×256 texture, GS-worker sync, behind-eye P3 | [0.0.107 live views](destiny-islands-live-views-0.0.107.md) |
| Vita-native action plan: PS2 subsystem map, far-plane P2/P3, five-bone P13, texture/palette premises corrected | [Vita-native action plan](vita-native-action-plan.md) |
| Main merge and renderer integration checks | [Next user build 0.0.107](main-merge-0.0.107.md) |
| P1 closed with four samples; P2a persistent opaque plans and P0 descriptor hints | [0.0.106 implementation, validation and user build](destiny-islands-p2-map-plans-0.0.106.md) |
| Second shared-cache control: 13.39 FPS with higher per-picture draw workload | [0.0.105 shared control, repeat 2](destiny-islands-shared-control-2-0.0.105.md) |
| Second split-cache control repeats 13.51 FPS; second shared run pending | [0.0.105 split control, repeat 2](destiny-islands-split-control-2-0.0.105.md) |
| First same-build cache-policy pair: 13.51 versus 13.44 FPS, repeats still required | [0.0.105 shared control and comparison](destiny-islands-shared-control-0.0.105.md) |
| First split-cache hardware control: 13.5126 FPS, full map reuse and remaining chain pressure | [0.0.105 first control and staged shared-cache comparison](destiny-islands-first-control-0.0.105.md) |
| P1 implementation: independent index-cache arenas, shared-mode switch and hardware gate | [Cache partition policy and 0.0.105 user build](destiny-islands-p1-cache-partition.md) |
| Hardware references, complete Destiny Islands evidence review and ordered implementation roadmap to 30 FPS | [30 FPS hardware and renderer roadmap](destiny-islands-30fps-hardware-roadmap.md) |
| First 0.0.103 hardware result: 4096-entry bottleneck and measured individual p50/p95/p99 cadence | [Entry pressure and presentation intervals](destiny-islands-diagnostic-0.0.103.md) |
| Diagnostic build with cache failure reasons and bounded presentation interval capture | [0.0.103 measurement implementation and user build](hardware-diagnostic-0.0.103.md) |
| Consolidated hardware audit, live approach/horizon benchmark, culling/LOD design and measurement gaps | [2026-11-11 hardware and renderer audit](hardware-performance-audit-2026-11-11.md) |
| Build details and platform layout | [Vita build](vita-build.md) |
| Shared platform modules and hardware tools | [vita-port-kit](vita-port-kit.md) |
| Native renderer architecture | [Native renderer](native-renderer.md) |
| Implemented optimizations and remaining work | [Native plan](native-plan.md) |
| What runs natively on the Vita and what is still emulated PS2 (CPU, VU0 / VU1, DMA / VIF, GS, IOP / SPU2), by cost | [Emulation map](emulation-map.md) |
| DMA + VIF1 natively: every VIF1 sender, what each still leaves to the walk, the order to take them at the game's call | [DMA / VIF1 plan](dma-vif-native.md) |
| Ordered plan to 30 pictures/s in every measured stretch, what is still emulated and its cost, what was tried and did not help | [Road to 30](road-to-30.md) |
| Native plan archives: closed stage sections moved out unchanged | [Stages 0 to 5](native-plan-stages-0-5.md), [stages 8 and 9](native-plan-stages-8-9.md) |
| Translated overlays | [Native overlays](native-overlays.md) |
| CPU/GPU profiling setup, limits and hardware results | [Deep profiling](deep-profiling.md) |
| First-stage native PPP submission | [Native PPP](ppp-native.md) |
| User-supplied 0.0.70/0.0.71 logs | [Log review](log-review-0.0.70-0.0.71.md) |
| First enabled-PPP hardware session, 0.0.73 | [Hardware result and remaining costs](log-review-0.0.73.md) |
| Measuring the next 10–20 FPS scene | [User-guided 3D measurement protocol](3d-measurement-protocol.md) |
| Destiny Islands broad-view/ground measurements | [10.22 versus 29.10 FPS and optimization candidates](destiny-islands-heavy-view-0.0.73.md) |
| Manual deep capture and corrected diagnostic VPK | [0.0.75 and the save-load alignment regression](profiling-manual-0.0.75.md) |
| Completed Destiny Islands PMU/builder/GPU capture | [0.0.75 measurements and next priorities](destiny-islands-deep-profile-0.0.75.md) |
| First cache optimization after the deep capture | [0.0.76 texture layout index and slot capacity](texture-cache-0.0.76.md) |
| User-supplied cache-build hardware session | [0.0.76 results and next implementation](log-review-0.0.76.md) |
| Bounded native arithmetic in the model builder | [0.0.77 b3870 matrix kernels](vu0r-matrix-0.0.77.md) |
| Live user-guided test of 0.0.77 in the heavy view | [10.087 FPS and no execution of the migrated sites](destiny-islands-heavy-view-0.0.77.md) |
| MAC-producing projections and internal builder coverage | [0.0.78 implementation and validation](b3870-mac-projection-0.0.78.md) |
| User-guided hardware test of the MAC projections | [0.0.78: native coverage confirmed, 10.287 FPS](destiny-islands-heavy-view-0.0.78.md) |
| Reuse conversion context and batch keys while recording | [0.0.79 primitive preparation](primitive-preparation-0.0.79.md) |
| User-supplied test of primitive preparation | [0.0.79: coverage confirmed, no controlled or noticeable FPS gain](destiny-islands-heavy-view-0.0.79.md) |
| Integrated post-merge performance strategy | [0.0.94 measurement and implementation plan](performance-action-plan-0.0.94.md) |
| Live integrated-build test in the heavy view | [0.0.94: 12.748 FPS and merged-feature coverage](destiny-islands-heavy-view-0.0.94.md) |
| Graphics-thread bottleneck attribution | [0.0.95 sampled PMU flow diagnostic and capture protocol](graphics-flow-deep-profile-0.0.95.md) |
| Deep hardware result and bottleneck decision | [0.0.95: CPU graphics-thread limit, 69.92% GPU queue occupancy](destiny-islands-graphics-flow-0.0.95.md) |
| Vertex-uniform upload reduction | [0.0.96: copy only the vertex-uniform rows read by each draw](vertex-uniform-rows-0.0.96.md) |
| Hardware result of vertex-uniform rows | [0.0.96: lower submission cost, unchanged 12.6 FPS, next draw-count target](destiny-islands-heavy-view-0.0.96.md) |
| Cached-run draw-count reduction | [0.0.97: join only byte-identical overlapping matrix ranges](cached-matrix-overlap-0.0.97.md) |
| Hardware result of cached matrix overlap | [0.0.97: no stationary-view gain; classify command-boundary rejections next](destiny-islands-heavy-view-0.0.97.md) |
| Cached-join boundary diagnosis | [0.0.98: exact low-cost reasons for runs rejected after a command boundary](cached-join-boundary-reasons-0.0.98.md) |
| Hardware result of boundary diagnosis | [0.0.98: CLUT/palette commands cause 91% of cached-draw boundaries](destiny-islands-heavy-view-0.0.98.md) |
| CLUT-boundary diagnosis | [0.0.99: distinguish no-ops, CPU fills, readbacks and compatible draws](clut-boundary-classification-0.0.99.md) |
| Hardware result of CLUT diagnosis | [0.0.99: palette slots change; zero CLUT boundaries are safely redundant](destiny-islands-heavy-view-0.0.99.md) |
| Kept-list boundary diagnosis | [0.0.100: identify natbjk, natjc and natjcb producers and compatible draws](kept-list-boundary-classification-0.0.100.md) |
| Hardware result of kept-list diagnosis | [0.0.100: natjc produces every boundary and 97.3% pass state checks](destiny-islands-heavy-view-0.0.100.md) |
| natjc kept-list extension | [0.0.101: materialize only fully compatible map lists, then use the unchanged join path](natjc-list-extension-0.0.101.md) |
| The 3D target one scene with shadows | [shcopy: each slot capture but the last copied to a target of its own, so every shadow goes ahead of the 3D scene](shadow-copies.md) |
| GPU programs before the first frame | [progwarm (#152): the programs of earlier runs built at start-up, no shader compile when a new kind of enemy appears](shader-prewarm.md) |

New development notes and technical reports are written in English. Historical
Portuguese documents remain available; this index points to the English
reference material for the ongoing work. Generated files, game data and device
captures belong in ignored `build/` or `runtime/` directories.

P1 implementation kickoff: [Startup-selectable index-cache capacity and hardware action plan](destiny-islands-p1-entry-capacity.md).

First P1 hardware pair: [0.0.104 entry-capacity comparison and restored device configuration](destiny-islands-entry-cap-comparison-0.0.104.md).
