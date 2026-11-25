# KH Vita development and debugging

This records the tools actually used, the alternatives investigated, and what
was validated on the project's retail Vita. It is a reproducible workflow, not
a claim that an installed tool or a firmware compatibility plugin provides all
the facilities of a development kit.

## Repository and toolchain

The active port is `KH-Vita/`. `decomp/` contains the pinned game decompilation;
`src/`, `ovl/`, headers and symbol tables are imported/linked from it. Port
implementations live in `host/port/`, the portable GS/DMA model in `host/null/`,
and Vita integration in `host/vita/`. Keep platform adaptations outside the
matching game sources when possible.

| Resource | Purpose and project use |
|---|---|
| VitaSDK, GCC and Vita packaging tools | Compile ARM code, generate the SELF, SFO and VPK; configured by `VITASDK` |
| Python 3.11+ | Versioned builds, PT-BR extraction/audit, symbol/data maps, hardware transfer and analysis scripts |
| `scripts/build_vpk.py` | Builds and archives a distinct version, manifest and build log |
| `scripts/import_decomp.py` | Checks the source checkout and generated-output layout |
| `scripts/audit_ptbr.py`, `scripts/cut_ptbr_pieces.py` | Validate the authorized PT-BR ELF/data profile and extract its data pieces |
| `tools/shift/`, `tools/host/ovlnative.py` | Extract and translate overlays into native platform builds |
| `third_party/vitaGL` | Pinned local renderer library, from `ggdrn/vitaGL-KH1`; no global SDK library replacement |
| `third_party/vita-port-kit` | Vendored stack/context, configuration, logging, clock, watchdog and hardware-run helpers; see its `VENDORED` record |
| `third_party/encore-docker` | Vendored Encore `tools/docker`: the machine's Docker queue the host container scripts wait in (docs/host-container.md) |
| `tools/host/census.py` | Compile and link the 32-bit host executable and classify unresolved symbols |
| `tests/port_selftest.sh` | Synthetic DMA, GIF/GS, queues, VU translations, caches, audio, controller and portability checks |
| Linux container `kh1-hosttest:latest` | Locally available x86 Linux environment with GCC multilib, used on the ARM Mac for `gcc -m32` tests and game replays |
| ARM Linux build and QEMU | Supported alternative in `tools/vita/build.py --linux-arm`; requires a separate ARM Linux compiler and QEMU, which were not present in the local host-test image |

The checked vitaGL library is currently pinned to
`0a7602f67406a3b3d5a0e644b3a73065c5304361`. Its library hash, flags and source
revision are recorded in `build/deps/vitagl.json` and each package manifest.
Check those records rather than assuming a sibling vitaGL checkout was used.

Typical PT-BR build, from the repository root:

```sh
export VITASDK="$HOME/vitasdk"
python3 --version                 # must be 3.11 or later for the VPK helper
make deps                        # when the pinned local library needs building
python3 scripts/build_vpk.py --version NEXT.VERSION --lang ptbr
```

Replace `NEXT.VERSION` with an unused semantic version. The PT-BR flow reads the
user's ISO at `runtime/ux0/data/kh1/kh1.iso` and verifies the pinned ELF hash.
The English flow expects its own retail ELF; an existing PT-BR ELF is not
interchangeable. `out` points to `build/work`, as does `decomp/out` through its
relative link. Archives are `build/VPK/KH-Vita-VERSION.vpk`, build logs are in
`build/logs/`, and package metadata is in `build/reports/`.

Preserve older packages. Retain the matching unstripped ELF when collecting
addresses or profiling data; address-to-source results require that exact
executable. Game data, extracted pieces and VPK contents are local artifacts;
do not add them to Git. Commit source changes with English messages.

Do not bypass the translated-input checks for a performance build. Missing
`SLPS_251.98` or `LIBSSL.IRX` previously produced packages that silently ran
VU1 or audio-driver code in interpreters and consumed substantially more CPU.
The current Vita builder refuses that configuration unless the developer
explicitly requests `--allow-interpreter` or `KH1_VITA_ALLOW_INTERP=1`.
Likewise, a successful link says nothing about whether an optimization's
runtime flag was actually enabled; preserve the startup log and counters.

## Local validation before hardware

Run `make test` in a suitable Linux environment with GCC multilib. The direct
entry point is `bash tests/port_selftest.sh`; `make test` additionally runs the
asset check. Run `tools/check_no_assets.sh` under Linux: it uses GNU `stat -c`,
which the macOS `stat` does not implement. A missing optional cross-compiler is a skipped target, not an ARM
test pass. A compiler/link failure with a working compiler is a failed test.
Do not edit a running shell test script: Bash can read subsequent chunks after
an edit, invalidating the run. Re-run the final saved script after such edits.

The local container needs no network for these tests. On an ARM host select
`--platform linux/amd64`. Bind the project at its existing absolute path when
running the full game build: generated files can contain absolute paths.

Host build after the project's data inputs have been prepared:

```sh
python3 -I tools/host/census.py --exe --out build/host-check \
  --cflags=-DKH1_LANG_PTBR
```

Host runs use the user's ISO and scripted pads under `tests/host/pads/`.
`KH1_HOST_FRAMES` limits the run, `KH1_HOST_PAD` selects input,
`KH1_HOST_WARP=runtime/di_start.sav` enables the saved-door route to Destiny
Islands, and `KH1_HOST_GSQ=1` starts the GS worker. At trace 2,
`KH1_HOST_GSQ_CHECK=N` records GS state/memory digests and command/pass counts.
For PPP comparisons set `KH1_HOST_QUIET=1` and explicitly select
`KH1_HOST_PPPNATIVE=0` or `1`.

The host's legacy `KH1_HOST_NATIVE` selection requires trace 5, while PPP
batching intentionally falls back under detailed tracing. A trace-2 PPP replay
therefore validates the GS decoder and game integration; do not describe it as
a full native GPU hardware validation. Vertex/order tests and real-console
visual checks cover different parts of the implementation.

## Wi-Fi access used on this console

The tested console runs unlocked firmware **3.60**. The session address was
`192.168.1.30`; rediscover it if DHCP changes. USB was unavailable, so the
working transport is Wi-Fi.

| Component | Role and verified status |
|---|---|
| VitaShell FTP, port 1337 | Initial file inspection and bootstrap transfer while VitaShell's FTP server is enabled |
| Vitacompanion 1.07 | Installed and verified after reboot; persistent development access without keeping VitaShell open |
| Vitacompanion FTP, port 1337 | Upload/download game files and logs |
| Vitacompanion command socket, port 1338 | Version query, launch/quit and app promotion commands; separate from FTP |
| `tools/vita/hw_ftp.py` | Standard-library client, restricted writes to the KH data/app folders by `tools/vita/hw.game` |
| `tools/vita/hw_check.sh` | Read-only connectivity and project prerequisite checks |
| `tools/vita/hw_run.sh` | Existing automated deployment/run/collection/restore helper; use gameplay automation only when the user has agreed to the route |

VitaShell FTP alone does not implement launch commands, CPU counters or GPU
profiling. The two FTP servers use the same usual port; confirm which server
owns it. The verified Vitacompanion configuration adds:

```text
*KERNEL
ur0:tai/vitacompanion_kernel.skprx

*main
ur0:tai/vitacompanion.suprx
```

These are excerpts from the existing configuration, not a replacement for the
whole file. The installation preserved the other plugins, staged new files,
verified downloaded bytes, retained the original configuration and rebooted.
The project transfer wrapper deliberately cannot rewrite `ur0:tai/`.

Read-only examples from the repository root:

```sh
export VITA_IP=192.168.1.30
tools/vita/hw_check.sh
python3 -I tools/vita/hw_ftp.py cmd version
python3 -I tools/vita/hw_ftp.py get ux0:data/kh1/config.txt build/config-device.txt
python3 -I tools/vita/hw_ftp.py get ux0:data/kh1/kh1.log build/kh1-device.log
```

Game paths are `ux0:data/kh1/`, title ID `KHDC00001`, application directory
`ux0:app/KHDC00001`, and save-card directory `ux0:data/kh1/mc0`. Back up the
whole card directory; there is no newly added single-file autosave. The log is
replaced at application startup, so collect it before launching another run.

For a manual deployment, close KH, upload the versioned VPK, install it in
VitaShell, and let the user launch and play the agreed scene. For example,
`hw_ftp.py put build/VPK/KH-Vita-VERSION.vpk ux0:data/kh1/KH-Vita-VERSION.vpk`
stays within the transfer wrapper's permitted game directory. Vitacompanion's
`cmd "launch KHDC00001"` can launch an installed app and `cmd "quit KHDC00001"`
can close it when appropriate; neither command supplies gameplay input.
Preserve the previous package and device config before changing a test setup.

`hw_check.sh` also checks for the runtime shader compiler at
`ur0:data/libshacccg.suprx` or `ur0:data/external/libshacccg.suprx`. It is used
for shader compilation, not CPU/GPU profiling. Existing compatibility, storage,
clock and quality-of-life plugins are separate from the debug transport;
their presence alone does not identify a profiling backend.

Earlier Vitacompanion 1.05 testing stalled during repeated FTP polling while
the game ran. `hw.game` consequently has a long quiet interval. Version 1.07
was subsequently installed, but that is not evidence that aggressive polling
is free: collect after the user-guided scene rather than continually competing
with gameplay. For any changed file, retain the original, verify the remote
readback/hash, and keep the executable, config and log from the same run.

## Other tooling evaluated

The sibling `toolkit/` directory contains the following checkouts. Repository
presence is distinct from device installation and verified use.

| Resource | Capability | Status in this 3.60 workflow |
|---|---|---|
| [Grarak/psp2-tooling](https://github.com/Grarak/psp2-tooling) | DevKit/retail-CP USB tooling, debugger, dumps, CPU stack sampling, Razor metrics/captures | Investigated; upstream retail patches target tested 3.65 offsets and depend on USB; not the active Wi-Fi debugging backend |
| [LiEnby/psvita-elfs](https://github.com/LiEnby/psvita-elfs/tree/365-TOOL/os0/kd) | Reference decrypted development-module ELFs for imports, symbols and code comparison | Local analysis reference; not a general compatibility layer or a set of modules to load blindly on 3.60 |
| [shoui520/vita-agent-use](https://github.com/shoui520/vita-agent-use) | Paired TLS agent, screenshots/input, deployment and events; optional agent bridge | Checkout inspected; upstream documents 3.65; installation/pairing and operation on this console were not established |
| `toolkit/libperf` | Application PMU cycle/event measurements | Adapted and hardware-tested in SELF-only mode on this 3.60 console |
| `toolkit/psp2-cex-gpues4-prof` | GPU transfer/work observations and timer diagnostics | Exact-driver 3.60 profile adapted and tested; sampled work observations, not validated per-draw shader attribution |

User-space compatibility plugins can satisfy some newer application imports;
they do not establish that firmware-specific kernel offsets or signatures
match. For this console the CPU/GPU providers were adapted against observed
imports and exact signatures rather than treating 3.60 as an arbitrary 3.65
kernel. Keep those guards when rebuilding.

## Deep profiling: what was actually configured

See [Deep profiling](deep-profiling.md) for build variables, configuration and
the complete hardware results. The CPU provider at `5e98d02` omits four missing
ThreadMgr control exports with `LIBPERF_SELF_ONLY=ON`. Each measured thread
initializes its own counters using thread ID 0 (SELF). The GPU provider at
`8249ebe` accepts the specifically checked `0x4069f83b` driver fingerprint only
when `GPUPROF_ENABLE_FW360_PROFILE=ON` is selected.

The compatibility diagnostic VPK (`KHPRF0001`, “KH Profiler Compatibility”) was
installed and run by the user. Its reports identified the available imports
and driver code before integration. Follow-up smoke tests checked CPU events
across yields on cores 0–2, GPU transfers, work reads and timer calibration.
The providers are session-resident, loaded by a diagnostic launcher before KH;
they are not boot plugins. A reported hot-unload error was treated as failure;
a reboot and signature checks verified cleanup.

`KH1_DEEP_PROFILE=1` builds optional diagnostic imports. Runtime keys are
`pmuprof=1`, `gpuprof=1`, and `profstart=N`. Ordinary performance builds do not
need the providers. The request to enable **performance improvements** by
default does not imply enabling intrusive measurement, stress tests or kernel
profilers on every launch.

CPU counters describe thread-local events/cycles, including native code and
measurement overhead; they are not statistical stacks. GPU sampled active
signals are not utilization or exclusive job time. A Wi-Fi connection does
not turn these APIs into an interactive source debugger.

## Reading logs and comparing changes

The watchdog reports approximately every two seconds: cumulative game frames,
presented pictures, disc reads, DMA sends/errors, queue waits, thread CPU time,
renderer work, texture/cache behavior and audio. Startup records the build,
clock configuration and renderer. CPU time in a submit routine is not GPU
execution time; concurrent thread times overlap and must not be added as if
they ran sequentially.

Rendered-picture rate is `delta(shown) / delta(wall time)`. The frame/vblank
counter is not an FPS measurement. Use:

```sh
python3 scripts/analyze_vita_log.py build/kh1-device.log \
  --output build/reports/device-log.json
python3 tools/vita/analyze_deep_profile.py RUN/kh1.log \
  --gpu RUN/gpu-profile.csv --min-frame START --max-frame END
```

The first script's “active 3D” selection is a heuristic based on VU1 time. It
does not identify identical scenes or align user input. Review room/entrance,
camera, character actions and effect density before comparing medians. Keep
raw files plus hashes, build/ELF, config, provider revisions, clocks and the
chosen frame range. A truncated GPU CSV without its completion marker is an
incomplete capture, not a successful result.

For an address-level investigation use the VitaSDK's `arm-vita-eabi-nm`,
`arm-vita-eabi-objdump` and `arm-vita-eabi-addr2line` with that build's
unstripped `kh1.elf`. Account for the runtime code/data relocation reported by
the `image:` startup line before looking up an address. Numeric sender/op
addresses change between packages; never symbolize one version's log against
another version's ELF. Keep any crash dump alongside its executable and log.

New performance implementations are enabled by default for Vita testing,
with an explicit off switch for comparisons. PPP is enabled by default from
0.0.72; 0.0.71 included the implementation but defaulted off. An existing
`pppnative=0` in the device config still overrides the new default. Use the
final 0.0.73 package, which additionally preserves the native renderer's
non-state-reading send-count callback. Keep an
initialization message and counters so a test can prove which path ran.

Future gameplay measurements are **user-guided**. Prepare the build and
collection locally, let the user control the scene, then collect the agreed
window. Do not start another scripted hardware route merely because the
automated runner exists.

## Evidence retained locally

`build/hw/profiling-0.0.70/` contains the initial KH captures, CSV, ELF and
restoration evidence. The sibling `runtime/vita-wifi-2026-11-09/` preserves the
one-off compatibility probe, loaders, module snapshots, configuration backups,
smoke-test scripts and readback reports. These scripts describe a specific
session and include temporary build paths; they are evidence, not the stable
public CLI. Stable transfer/build/analysis entry points are listed above.

The uploaded `build/VPK/kh1_0.0.70.log` and `kh1_0.0.71.log` are separate,
later user gameplay sessions. Do not confuse the former with the initial
stationary diagnostic capture just because both have version 0.0.70.
Their review is recorded [separately](log-review-0.0.70-0.0.71.md).

The final PPP package is `build/VPK/KH-Vita-0.0.73.vpk`. Its manifest records
the incremental relink from the complete 0.0.72 build, the exact recompiled
sources, flags and base/final ELF hashes. The final ELF is retained at
`build/symbols/0.0.73/kh1.elf`; a subsequent build must not overwrite that copy.
