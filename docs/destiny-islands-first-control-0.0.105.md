# Destiny Islands 0.0.105: first split-cache control

On 2026-11-12 the user confirmed the heavy scene after loading the save.
Startup confirms version 0.0.105, vitaGL, `natjcsplit=1`, 8192 total entries,
8 MiB GPU index storage and ARM/bus/GPU/crossbar clocks 444/222/222/166 MHz.
`jcdiag=0`, `presenttrace=0`; the configuration retains `rscale=1.0000`.

## Measurement

The user was instructed to keep camera and character stationary. Boundary FTP
reads bracketed a quiet measurement period without device polling. The analysis
uses complete watchdog intervals beginning at least 4000 ms after the last
initial snapshot timestamp (179491 ms), and ending at least 4000 ms before the
last final snapshot timestamp (245599 ms). Selected runtime: 183498–241592 ms.

29 complete intervals contain 785 presented pictures over 58.094 seconds:
**13.5126 pictures/s**, or 74.005 ms per picture on average. Approximately
two-second interval rates span 13.4731–13.9790/s. These are not individual
frame-time percentiles or physical-scanout measurements. No disc reads occurred
within the selected intervals.

| Metric | Split-cache control |
| --- | ---: |
| Graphics thread CPU per picture | 67.645 ms |
| Graphics thread CPU occupancy | 91.41% |
| Recording elapsed per picture | 30.024 ms |
| Submission elapsed per picture | 34.401 ms |
| Game thread CPU per picture | 62.971 ms |
| GS thread CPU per picture | 47.852 ms |
| Native runs per picture | 2571.628 |
| Index lists widened per picture | 49.038 |
| Vertex copy per picture | 222.975 KiB |
| Map cache operations / hits | 167218 / 167218 |
| Map cache lists made / stale / no room | 0 / 0 / 0 |
| Chain lists written / found taken back / no room | 4786 / 0 / 3585 |
| Total resident entries | 4932–5367 |
| Total GPU index occupancy | 6344–7032 KiB of 8192 KiB |

Chain counters are summed from the 29 `natbjk` lines in those intervals.
A successful map cache does not imply all cache pressure is gone: the chain
path still reports 3585 no-room events. With diagnostics disabled their resource
and oldest-owner reasons are unknown. Partial aggregate occupancy is compatible
with a full isolated arena. Thread CPU times overlap and must not be summed to
infer frame latency; recording/submission are CPU scopes, not GPU execution.

## Interpretation and next condition

The historical 0.0.104 diagnostic-off 8192-entry control was 13.3695 pictures/s,
with 1182.894 widened lists and 36.951 ms recording per picture. This new window
shows much less index rebuilding and better map reuse, but only about 1.07%
higher cadence than that historical run. Different binaries, camera alignment,
cache histories and a single sample prevent attribution of that difference.
There is no demonstrated substantial FPS gain or 30 FPS result.

Next measure `natjcsplit=0` in the same 0.0.105 executable, then continue the
alternating repeats and matched diagnostics from the
[P1 protocol](destiny-islands-p1-cache-partition.md). No P2 implementation was
layered onto this unvalidated policy.

## Device state and evidence

After measurement, the device configuration was downloaded and confirmed
byte-identical to the saved original. A comparison configuration was uploaded
and read back with an exact byte comparison: `natjcsplit=0`,
`natjcentries=8192`, `natjcmb=8`, `jcdiag=0`, `presenttrace=0`. All other options
are retained. The current running process still uses split mode; the user must
close/reopen the game and return to the same scene for the next condition.
No executable was changed or remotely restarted. Preserve and restore the
original configuration after the campaign.

Artifacts: `build/reports/benchmark-0.0.105-first-control/`, including boundary
logs, original/staged/readback configurations, analyzer JSON/CSV, chain totals,
bounds and SHA-256 manifest. The existing `scripts/analyze_hardware_audit.py`
was used with `--start-ms 183491 --end-ms 241599`. Final log SHA-256:
`68050a18de5f1d279ba2b585c6e68f75b7df93f7cf840b665459bc300f9ee223`.
