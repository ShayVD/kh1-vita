# Destiny Islands 0.0.104: first paired entry-capacity observations

Date: 2026-11-11 (America/Sao_Paulo). Implementation: 8905588.

## Capture validation

The 4096-entry startup confirmed version 0.0.104, 8 MiB GPU index storage, jcdiag=1, presenttrace=1, and ARM/bus/GPU/crossbar 444/222/222/166 MHz. Start and stop were accepted for PID 0a632d09, nonce 28912614007, capture 1. Export contains 2079 records, capacity_stop=0. Existing analysis validates complete CSV header/footer, matching log export identity, timestamp differences and monotonically increasing picture IDs/observed game frames.

User confirmed the heavy scene and was instructed to hold camera and character still. The initial watchdog snapshot ended at 119411 ms. As in the preceding capture, select complete intervals starting at least 4000 ms after that point and ending at least 4000 ms before the trace's last sample. The selected watchdog range is 123424–169538 ms: 23 intervals, 46.114 seconds. The matching trace filter uses observed game frames 5180–6450: 635 intervals over 46.044850 seconds. Observed game frames identify phase, not exact cross-thread picture identity. No FTP polling took place during the quiet 40-second wait.

## First comparison

| Metric | 8192 entries | 4096 entries |
| --- | ---: | ---: |
| Diagnostic-on picture cadence | 12.9691/s | 13.7909/s |
| p50 interval | 77.381 ms | 72.762 ms |
| p95 interval | 79.138 ms | 79.414 ms |
| p99 interval | 83.450 ms | 80.515 ms |
| Maximum interval | 84.682 ms | 85.316 ms |
| Graphics CPU occupancy | 98.79% | 91.18% |
| Graphics CPU per picture | 76.177 ms | 66.112 ms |
| Recording elapsed per picture | 39.085 ms | 29.275 ms |
| Submission elapsed per picture | 36.774 ms | 32.624 ms |
| Index lists widened per picture | 1323.654 | 57.948 |
| Native runs per picture | 2567.717 | 2532.352 |
| GPU index occupancy | 8159–8192 KiB | 3431–8192 KiB |
| Entry occupancy | 2080–2634 | 2776–4096 |
| Allocation failures | 135603 | 21920 |
| GPU byte-capacity reasons | 135603 | 1819 |
| Entry-limit reasons | 0 | 20101 |

Cadence is CPU return from swap for fresh pictures, not physical scanout or exclusive GPU execution. p95 is slightly worse in the 4096 run despite its higher mean cadence; neither mean alone nor one percentile is an acceptance gate.

The observed cadence difference is +6.34% for 4096, but one run per condition is not a controlled estimate of the cap's causal effect. Manual approach/camera/warm-up, cache history and different per-picture work remain confounders. The repeat protocol (at least three windows per condition with alternating order) is not complete. Do not claim a confirmed regression, improvement or optimal capacity from this pair.

## 4096 allocation diagnosis

| Producer | Attempts | Successful | Failed | GPU capacity | Entry limit |
| --- | ---: | ---: | ---: | ---: | ---: |
| Map | 4257 | 170 | 4087 | 71 | 4016 |
| Replay | 1117 | 40 | 1077 | 53 | 1024 |
| Chain | 20739 | 3983 | 16756 | 1695 | 15061 |

Other resource reasons (GPU span, CPU capacity/span, oversized requests) were zero. Failure reasons are generally non-exclusive; here the resource totals match the failure total. Blocking oldest owners were map in 14578 attempts and replay in 7342; none was a chain, unlike the previous 8192 capture.

This was not a stationary allocator regime, even though the user held the scene still. At 125429 ms the cache held 2776 entries and 8192 KiB. It reached 4096 entries by 139463 ms; occupancy then declined toward 3436 KiB while retaining 4096 entries at the final snapshot. Final resident owners: map 170 entries/330112 GPU bytes, replay 40/44304, chains 3886/3144176. Resident charges include wrap padding and fields are not a transactionally consistent snapshot.

## Engineering decision and remaining work

The capacity-only experiment has not passed its performance acceptance gate. Both byte exhaustion and entry exhaustion are reproducible on this workload, and the identity of the owner blocking FIFO retirement changes with cache history. Do not increase the byte budget or shorten JC_KEEP based on this pair.

The next P1 policy investigation should measure allocation lifetimes/admission and separate stable owner identity from byte-storage retirement. Evaluate per-kind storage/retirement arenas or transient handling of one-use chains, with existing fallback paths and JC_KEEP=4 preserved. Metadata quotas alone cannot release a shared byte ring blocked by its oldest live span. Repeated-failure suppression must be keyed to allocator state and must not suppress a later successful allocation after retirement.

Before adopting a policy change, extend host tests for mixed map/replay/chain pressure, in-flight references, ring-end padding, generations and room resets. Keep the current capacity switch for repeated same-build comparisons. P2 persistent map commands remain the structural follow-up; this experiment does not demonstrate that either cap can deliver 30 FPS.

## Restoration and artifacts

The device config still matched the staged 4096 diagnostic config before restoration. The exact pre-experiment original config was uploaded and downloaded again; byte comparison passed. On the next launch, that original config uses 0.0.104 defaults (8192 entries, jcdiag=0, presenttrace=0). The running process retains startup options until closed/reopened; capture itself is stopped. No executable or VPK was uploaded or compiled.

Evidence is archived under `build/reports/benchmark-0.0.104-4096-diagnostic/`: logs, CSV, analysis script, summaries and restoration snapshots. The original backup also remains under `build/reports/benchmark-0.0.104-first-control/`. Full trace SHA-256: b50b4bc8bf4077276acd0ee29c2226a819088a5e46d4d441d3d73e45264a549c.
