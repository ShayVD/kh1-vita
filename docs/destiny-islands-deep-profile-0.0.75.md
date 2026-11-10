# Destiny Islands deep diagnostic capture, 0.0.75

The user manually installed 0.0.75, rebooted, opened the profiling launcher
and loaded the save. They returned to the heavy broad view and held the
character/camera stationary. The host collected logs and sent one agreed GPU
request token; no controls, executable replacement or VPK installation were
performed remotely in this measurement.

The save reached the scene successfully after the
[descriptor-alignment fix](profiling-manual-0.0.75.md). This validates this
reported save-load path, not every possible game scene or save.

## Reference window

PMU and inclusive elapsed scopes were enabled; GPU acquisition was armed but
not running. The selected watchdog span is **149,491–179,530 ms**, frames
**5,355–5,939**, 15 intervals / 30.039 s, with **291 presented pictures**:
**9.687 pictures/s**, window range 9.486–9.990. PPP remained enabled, with no
recorded bad DMA sends or PPP fallbacks in the selected intervals.

| Inclusive scope | Calls | Total elapsed | Elapsed per presented picture |
|---|---:|---:|---:|
| Model builder `func_001b3870` | 6,614 | 5.023 s | **17.260 ms** |
| Trail builder `func_001b8198` | 35,478 | 1.523 s | **5.232 ms** |
| Entire PPP traversal | 292 | 11.760 s | **40.413 ms** |

The other five builder scopes did not report calls in this window. The two
observed builders total approximately **22.492 ms/picture**, inside PPP's
40.413 ms. They must not be added to the outer scope. The remaining PPP
elapsed time is not an isolated arithmetic bucket: it includes other object,
matrix, packet and synchronization work. Scope elapsed time includes
preemption, waits, clock reads and instrumentation, so it is neither exclusive
CPU time nor a promise that NEON can remove the whole measured duration.
Counters at watchdog boundaries are not a single atomic frame snapshot;
292 completed traversals and 291 presentations are consistent with that scope.

## CPU and renderer evidence

The three PMU roles each supplied 15 selected windows, with actual snapshot
spans totaling approximately 30 s per role:

| PMU role | Median counted cycles per wall microsecond | D-cache events per million counted cycles |
|---|---:|---:|
| Game | 374.809 | 4,812.839 |
| GS worker | 348.905 | 6,134.797 |
| Graphics submit | 335.392 | 4,328.200 |

These are thread-local counters including native code, at observed ARM
444 MHz. They are not a statistical stack profile, a cache miss percentage or
exclusive function attribution. The instruction-rename event is not retired
instructions. Event counts support examining data reuse in GS/texture work,
but do not alone prove memory stalls caused the frame-rate limit.

Normalized reference-window counters:

| Measurement | Per presented picture |
|---|---:|
| Game-thread CPU | 87.553 ms |
| GS-worker CPU | 82.649 ms |
| Graphics-thread CPU | 79.258 ms |
| Recording stage elapsed | 35.485 ms |
| Submit stage elapsed | 38.976 ms |
| DMA walk elapsed | 33.103 ms |
| Texture lookup elapsed | 14.326 ms |
| Cache get within texture lookup | 12.546 ms |
| CLUT load elapsed | 6.732 ms |
| Backend draw calls | 610.306 |
| Native-source triangles | 54,719 |
| Accepted PPP sends | 254.818 |

All three CPU stages carry substantial work. These metrics overlap and must
not be summed. The reference still shows median ten cache-slot evictions and
repeat decodes per two-second interval, with no memory-budget evictions,
consistent with the [earlier cache-entry finding](destiny-islands-heavy-view-0.0.73.md).

## GPU observations and collection cost

The current-launch token was accepted at frame **7,391**. Acquisition spans
frames **7,391–7,631**, **12.472348 s**, with GPU clocks 222/222 MHz before/after
all calls. The CSV identifies PID `00072ff3`, driver fingerprint `4069f83b`,
ABI 1, and its matching completed-export log marker and footer were checked.

- 2,048 attempts; **2,044 valid reads**, four transient `0xbffffffe` results.
- 8,176 core observations; median acquisition bracket **72 us**.
- Median timer rate **13.840812 ticks/us**, consistent with the prior 222 MHz calibration.
- Application-associated fragment active-hit fractions are approximately
  **43.44%, 44.77%, 43.84%, 44.62%** for the four observed cores.

The last values are sampled signals with experimental, non-atomic
observations. They are **not GPU utilization percentages**, exclusive draw
times or a shader ranking. They cannot exclude limits in other GPU stages or
prove that lower resolution would or would not help.

Five complete watchdog intervals wholly inside acquisition presented
**9.588 pictures/s**, versus 9.687/s in the longer reference. Both have PMU
and scopes on. This short, sequential comparison does not establish zero
sampler overhead and does not measure the full PMU/scope instrumentation cost.
It is also not a controlled performance comparison to the earlier normal
0.0.73 capture: visible/dynamic workload and instrumentation differ.

The request upload's client size check reported a missing file because the
consumer removed the accepted request. Success was established by the current
PID/nonce acceptance and completed export, not by assuming that client error
meant failure or resending the token. The first simultaneous CSV/log transfer
hit an FTP allocation error; a sequential CSV retry completed and was validated.
Avoid concurrent transfers on this server during future collection.

## Implementation priorities supported by this capture

1. Target **b3870 first** when developing native/NEON builders: it accounts
   for substantially more measured elapsed work than the trail builder here.
   Separate calculation from packet/submission work; preserve outputs/order
   and compare the same view before claiming a saving.
2. Investigate **texture entry retention and lookup**, including the 128-slot
   pressure, repeat decoding and repeated data validation. More byte budget
   alone does not address the observed slot evictions.
3. Reduce **native/map command recording and draw submission** work across
   the rendering CPU stages. PPP math improvements alone leave substantial
   GS and graphics-thread work.

These are optimization candidates, not measured gains. The capture supports
a multi-stage CPU/renderer investigation; it does not establish continuous
GPU saturation as the sole cause of the 10 FPS view.

## Evidence and end state

All raw data is retained under `build/hw/3d-heavy-0.0.75/`:
`baseline/analysis.json`, `baseline/pmu.json`, `baseline/scopes.json`,
`gpu/gpu-profile.csv`, `gpu/kh1.log`, `gpu/summary.json`,
`gpu/fps-comparison.json`, bounds/request records and `capture-manifest.json`.
The matching ELF is `build/symbols/0.0.75/kh1.elf`.

GPU CSV SHA-256:
`03b4ce319a0ecbc50d84fb0680635054bd4138348f0be0063bc021d0ef1a68e6`.

The exact pre-diagnostic user configuration was restored and read back,
SHA-256 `849f42396b7730b80a1802f35023b7810d447624f08e3958f71a1df048db9382`.
It takes effect at the next application start; the current process retains
its initialized diagnostic flags. The active diagnostic config is backed up
locally and at `ux0:data/kh1/config.txt.profile075-active`.

**Kernel cleanup remains pending the user's reboot.** Providers are not boot
plugins and were not hot-unloaded. No remote executable restoration was done;
the user-installed 0.0.75 and temporary profiling launcher remain installed.
After saving any desired progress, close KH and reboot to end this profiling
session. The restored config disables measurement on the next normal launch.
