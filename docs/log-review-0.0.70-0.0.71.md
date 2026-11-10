# User gameplay logs: 0.0.70 and 0.0.71

These are the two files supplied by the user after the first PPP implementation:

| File under `build/VPK/` | Bytes | SHA-256 |
|---|---:|---|
| `kh1_0.0.70.log` | 2,285,033 | `6248911011d9795e531c376fb8095d9752d4b246dcc5fd804acdb2a10c7f4b80` |
| `kh1_0.0.71.log` | 1,785,268 | `913da68d8315e93894231df4f3db3ca4f9c7d97e72d17a80ad37a192972a64ba` |

They are later user gameplay sessions, not the initial stationary
`build/hw/profiling-0.0.70/` on/off captures described in
[Deep profiling](deep-profiling.md).

## Main finding

The 0.0.71 log contains no `pppnative=1` watchdog rows. That build included the
new implementation but its compiled default was zero. The enabled path emits
these rows every watchdog window, including windows with zero accepted sends.
Thus this capture does **not** exercise the enabled PPP path and cannot measure
its performance benefit. Version 0.0.72 changes the default to one, explicitly
enables it in both configuration profiles, and logs the effective setting at
startup. The final **0.0.73** package also allows the native renderer's
non-state-reading send-count callback, so it can actually accept PPP batches
on that normal hardware path. Use that package for the next test. An explicit
`pppnative=0` in a device configuration remains an override.

Both logs report zero cumulative bad DMA sends through their final watchdog
reports. Neither contains a fatal/exception/crash marker. These observations
do not establish visual correctness or prove that execution continued beyond
the end of the files. Their last ordinary frame reports are 11,340 and 8,520.

## Descriptive results, not an A/B performance conclusion

Both sessions selected the native renderer and recorded ARM/bus/GPU clocks of
444/222/222 MHz, with the GPU crossbar at 166 MHz. They differ in length and in
room-entry timing and entrance, so their aggregate medians are not a controlled
comparison.

The existing `scripts/analyze_vita_log.py` computes picture rate from differences
in cumulative `shown` counts over actual watchdog milliseconds. Its active-3D
heuristic requires at least 100 ms of VU1 work and a presented picture:

| Measurement | 0.0.70 | 0.0.71 |
|---|---:|---:|
| Watchdog intervals parsed | 145 | 113 |
| Active-3D intervals selected | 125 | 97 |
| Median presented pictures/s, selected intervals | 19.481 | 17.982 |
| Range, selected intervals | 9.990–30.470 | 9.486–30.454 |
| Last watchdog wall time | 295.430 s | 231.406 s |
| Last watchdog game frame | 11,297 | 8,490 |
| Last watchdog cumulative pictures shown | 6,993 | 5,004 |
| Cumulative bad DMA sends at last report | 0 | 0 |

The room log enters world 1 / room 0 at frame 1,945, entrance 0 in 0.0.70,
and frame 2,178, entrance 1 in 0.0.71. Earlier entry into world 1 / room 1
also occurs at different frames (1,529 versus 1,470). The captures do not
provide a matched camera/action/effect window. A lower aggregate median here
is not evidence of a PPP regression, particularly because PPP was off.

The late samples show substantial simultaneous game, GS-worker and GPU-thread
CPU work, with frequent particle/trail builders and GIF sends. Those counters
support testing effect-heavy scenes next; they do not isolate a single cause
or quantify the benefit of removing per-object submission overhead.

## Reproduction and retained results

```sh
python3 scripts/analyze_vita_log.py build/VPK/kh1_0.0.70.log \
  --output build/reports/log-0.0.70.json
python3 scripts/analyze_vita_log.py build/VPK/kh1_0.0.71.log \
  --output build/reports/log-0.0.71.json
```

The raw files and generated JSON remain outside Git. Future measurements use
the same 0.0.73 executable with PPP on/off and matching settings. The user
guides the scene; capture the effective startup setting and nonzero accepted
send counters before interpreting the result.
