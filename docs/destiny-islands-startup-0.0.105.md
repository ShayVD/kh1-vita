# Destiny Islands 0.0.105: startup verification

On 2026-11-12 the user reported installing the package and loading the save.
A read-only FTP snapshot verified build 0.0.105, vitaGL, `natjcsplit=1`,
8192 total entries, an 8 MiB GPU index budget, and clocks ARM/bus/GPU/crossbar
444/222/222/166 MHz. `jcdiag=0` and `presenttrace=0` confirm the initial
throughput-control configuration. The downloaded configuration retains
`rscale=1.0000` and `wide=1`.

The original configuration and startup log are preserved under
`build/reports/benchmark-0.0.105-first-control/`. No device files were modified.
The user has not yet confirmed a stationary heavy-horizon window, so these
startup samples do not establish benchmark FPS or an optimization result.
Continue with the [P1 comparison protocol](destiny-islands-p1-cache-partition.md).
