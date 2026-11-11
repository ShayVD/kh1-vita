# Merged baseline: 0.0.102, first capture

The user held the heavy Destiny Islands view while a 31-second window elapsed.
The log was fetched once by read-only FTP afterward. Build 0.0.102 confirms
vitaGL, primbulk=1, fastfs=2 and natjcext=1.

Raw log: build/hw/3d-heavy-0.0.102/kh1.log.
SHA-256: ed1152e68718af7422bf23043867f05f5245bc90c7840176bb4fa05c3de245df.

Fifteen complete reports ending at watchdog 119287 through 147333 ms
contain 15668 ms recording and 14357 ms submission. Thread CPU totals are
24808 ms game, 19084 ms GS worker and 29900 ms graphics. The graphics CPU
remains almost fully occupied; recording and submission contribute roughly
equal shares. The selected reports show zero explicit GPU waits, which does
not establish actual GPU execution duration.

In steady reports, bulk recording handles about 42700 primitives in about
1900 puts per two seconds. natjcext materializes about 130 lists, copies about
25 KiB and joins every materialized list. Fast shader variants are active.
The final 28.046-second span from watchdog 119287 to 147333 presents 364
pictures, or 12.979 pictures/s. This is a span calculation excluding the
first report's preceding interval, not a sum over all fifteen report deltas.

This is the first merged baseline sample, not a controlled optimization A/B.
Visual correctness still requires user confirmation. Two more stationary
captures are needed for the planned three-repeat baseline. Subsequent feature
comparisons must use this executable with one option changed per run. GPU
duration and resolution sensitivity remain separate diagnostic experiments.

## Baseline repetitions

The user confirmed the same stationary heavy view before two further
31-second waits. Each log was fetched once after its wait. Fifteen complete
watchdog intervals were selected from each snapshot, using the preceding
report as the cumulative picture/time boundary:

| Capture | Watchdog interval (ms) | Pictures | Pictures/s | Recording (ms) | Submission (ms) |
| --- | --- | ---: | ---: | ---: | ---: |
| repeat2.log | 317604–347652 | 409 | 13.612 | 12497 | 14473 |
| repeat3.log | 371691–401739 | 408 | 13.578 | 12519 | 14490 |

Files are under build/hw/3d-heavy-0.0.102/. The two repetitions differ by
approximately 0.25% in picture rate. Their recording cost is about 30.6 ms per
picture and submission about 35.4–35.5 ms per picture. The earlier first
capture was slower, so it must not be treated as an exact same-workload A/B.
These are steady-window averages; the watchdog does not provide per-picture
p95/p99 latency.

Next: compare primbulk=0 against primbulk=1 on the same executable, save,
camera and warm cache. Restarting is needed for configuration changes; the
user must return to the agreed view before acquisition. Preserve the existing
configuration and change only this key. Measure another on-condition afterward
to detect drift. Do not attribute the whole merge's effect to primbulk.

## Off-condition preparation

At the user's request, the device config was downloaded to
build/hw/3d-heavy-0.0.102/config-before-primbulk.txt. Only `primbulk=0`
was appended. The resulting config was uploaded to ux0:data/kh1/config.txt,
downloaded again and compared byte-for-byte with the intended file. All other
settings, including rscale=1.0000, were preserved. The change takes effect
after the user closes and launches the game again. The off-condition capture
is pending the user's return to the stationary heavy view. Restore the saved
configuration or explicitly set primbulk=1 for the subsequent on-condition.

## Off-condition capture

The user returned to the stationary view after restarting. The log confirms
build 0.0.102 and primbulk=0, with zero bulk puts. Raw capture:
build/hw/3d-heavy-0.0.102/primbulk-off.log.

Watchdog 101250–131298 ms contains 401 presented pictures in 30.048 seconds:
13.345 pictures/s. Fifteen complete intervals contain 14225 ms recording,
14041 ms submission, 25421 ms game CPU, 19652 ms GS CPU and 28766 ms graphics
CPU. Backend draws total 245456 and draw-operation time totals 4206 ms.

Recording is 35.474 ms/picture, versus approximately 30.6 with bulk enabled;
submission is 35.015 ms/picture. Picture rate is approximately 1.9% below the
mean of the two on-condition repetitions. This supports keeping primbulk
enabled, but requires the final on-condition repeat to check scene drift.
Zero explicit GPU waits and zero texture decodes were reported in the last
complete interval; these are not proof of zero GPU work or zero asset cost.

The original configuration was restored over FTP and downloaded again for an
exact comparison. It omits primbulk, enabling the compiled default of 1.
The user must restart and return to the same view before the final capture.
