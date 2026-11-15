# Destiny Islands 0.0.104: first 8192-entry control

Date: 2026-11-11 (America/Sao_Paulo). User confirmed stationary heavy horizon. This is one diagnostic-off run, not a paired A/B result.

Startup verified build 0.0.104, vitaGL, 8192 active entries, 524288 metadata bytes, 8 MiB GPU index budget, ARM/bus/GPU/crossbar 444/222/222/166 MHz. jcdiag=0 and presenttrace=0. User configuration retained rscale=1.0000 and wide=1.

## Observed interval

The analysis excludes intervals starting before the last initial log watchdog timestamp plus 4000 ms, to leave a margin after the initial FTP read. Only complete watchdog reports are selected. Result: runtime 97253–143328 ms, 23 intervals, 46075 ms, 616 presented pictures, **13.3695 pictures/s**. Two-second window rates range from 12.9741 to 13.9790; these are not individual frame-time percentiles. No FTP polling was performed during the quiet 40-second wait; boundary downloads still warrant exclusion margins in subsequent captures.

| Quantity | Result |
| --- | ---: |
| Game CPU per picture | 62.273 ms |
| GS CPU per picture | 46.573 ms |
| Graphics CPU per picture | 73.084 ms |
| Recording elapsed per picture | 36.951 ms |
| Submission elapsed per picture | 35.307 ms |
| Graphics thread busy | 97.71% |
| Index-cache occupancy | 8143–8192 KiB of 8192 KiB |
| Index-cache live entries | 1841–3153 of 8192 |
| Shared no-room counter increase | 113830 |
| Index lists widened | 728663 |

The shared no-room counter has multiple producer call sites; it is not a diagnostic failure-reason split. CPU stage times overlap and must not be added as frame latency. Exclusive GPU execution and individual cadence percentiles were not measured.

## Interpretation and next capture

This run reached near-full GPU index bytes while entry occupancy stayed below even 4096. The 8192-entry change cannot by itself remove this observed pressure regime. Diagnostics are required to distinguish total capacity, contiguous spans and in-flight FIFO blocking. Historical 0.0.103 exhibited a different occupancy regime; no causal regression or improvement can be inferred from comparing these unmatched runs. Do not increase the byte budget or modify retirement policy on this result alone.

The next launch is staged with natjcentries=8192, jcdiag=1, presenttrace=1, pmuprof=0, gpuprof=0, flowprof=0, scopeprof=0 and gputime=0. The complete original config is preserved, and the uploaded config was downloaded and byte-compared successfully. This is an intentional pending experiment configuration, not yet restored; it requires user close/reopen and save reload. No executable was uploaded and no VPK compiled.

After restart: confirm current launch token, capture approach plus marked stationary horizon, export and validate CSV/log identity. Later compare 4096/8192 in the same build with matched approach, diagnostics and warm-up, then restore and verify the original config. User installation remains user-controlled.

## Evidence

Raw logs, original/staged/readback configs and JSON summary are archived in `build/reports/benchmark-0.0.104-first-control/` (ignored generated data). Source implementation is commit `8905588`. The original configuration must remain available for restoration.
