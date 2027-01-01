# KH1 Vita issue order, 2027-01-01

All 69 open issues at restart. Work left to right within each row when files and dependencies permit. Use the existing Vita phase 7 and 8 gates. Keep checks on the host and Vita3K. Revisit this list when a blocker clears or a new player report arrives.

| Order | Issues | Reason |
| --- | --- | --- |
| P0 | #586, #587 | Boot failure on two installs and a player soft lock. Check the release build and develop separately. Cache deletion did not resolve #586. Investigate #587 alongside the enemy position work without assuming the same cause. |
| Resume | #522 with #340, #567, #573 with #575 | Finish the matching build and shadow tests already queued. Preserve the partial enemy fix. |
| P1 stability | #552, #558, #494, #551, #559, #560, #541 | Prevent persistent startup failures, missing textures, dialogue pauses, runaway logging and broken skip or question handling. |
| P1 rendering | #570, #579, #518, #568, #553 | Check depth before command comparisons, then transfer correctness, angles and misleading controls. |
| P1 speed | #583, #577, #582, #588, #584, #566 | Frequent slow areas and shared GPU costs. Finish #567 before #577 and both before #582. Baseline Olympus before comparing shadows. |
| P2 validation | #581, #561, #554, #556, #576, #578, #589, #590 | Improve gate reliability and reproduce the new log findings. #578 follows #573. |
| P2 gameplay | #585, #557, #571, #550, #549, #555, #533, #532, #572, #525, #574 | Loading, display fidelity and targeted optimizations. #557 follows #552. |
| P3 | #458, #367, #305, #580 | Profiling, maintenance and documentation. |
| Await hardware or evidence | #434, #528, #529, #260 | Keep device-dependent conclusions pending. |
| Implemented or awaiting player feedback | #569, #565, #562, #414 | Check release status before duplicating fixes. Atlantica still has separate work above. |
| Other contributors | #542, #326, #380, #121, #122, #123, #124, #126, #127 | Respect assignments and the existing handoff. |

## Completed since restart

- #433 and #373 merged locally in batches 143 and 144. Both tickets remain open on GitHub.
- #453 and #503 closed on GitHub after matched comparisons on the physical Vita.
  See [Destiny Islands](../docs/dma-vif-native.md) and [Traverse Town](../docs/emulation-map.md).
