# Development documentation

Start with [Development and debugging](development-debugging.md) for the local
toolchain, Wi-Fi access, firmware compatibility, build/test cycle, log analysis
and the tools evaluated for this port.

| Topic | Document |
|---|---|
| Build details and platform layout | [Vita build](vita-build.md) |
| Shared platform modules and hardware tools | [vita-port-kit](vita-port-kit.md) |
| Native renderer architecture | [Native renderer](native-renderer.md) |
| Implemented optimizations and remaining work | [Native plan](native-plan.md) |
| Translated overlays | [Native overlays](native-overlays.md) |
| CPU/GPU profiling setup, limits and hardware results | [Deep profiling](deep-profiling.md) |
| First-stage native PPP submission | [Native PPP](ppp-native.md) |
| User-supplied 0.0.70/0.0.71 logs | [Log review](log-review-0.0.70-0.0.71.md) |
| First enabled-PPP hardware session, 0.0.73 | [Hardware result and remaining costs](log-review-0.0.73.md) |
| Measuring the next 10–20 FPS scene | [User-guided 3D measurement protocol](3d-measurement-protocol.md) |
| Destiny Islands broad-view/ground measurements | [10.22 versus 29.10 FPS and optimization candidates](destiny-islands-heavy-view-0.0.73.md) |
| Manual deep capture and corrected diagnostic VPK | [0.0.75 and the save-load alignment regression](profiling-manual-0.0.75.md) |
| Completed Destiny Islands PMU/builder/GPU capture | [0.0.75 measurements and next priorities](destiny-islands-deep-profile-0.0.75.md) |

New development notes and technical reports are written in English. Historical
Portuguese documents remain available; this index points to the English
reference material for the ongoing work. Generated files, game data and device
captures belong in ignored `build/` or `runtime/` directories.
