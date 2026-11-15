#!/usr/bin/env python3
"""Summarize the optional KH CPU PMU log and bounded GPU work capture.

GPU fractions describe sampled observations, not utilization or per-draw time.
An export without its matching footer is rejected.
"""
import argparse
import collections
import csv
import json
import re
import statistics
from pathlib import Path

CPU = re.compile(r"kh1-profile: cpu (\S+) (.*)")
FLOW = re.compile(r"kh1-profile: flow (\S+) (.*)")
FRAME = re.compile(r"kh1-vita: watchdog \d+ ms: frame (\d+),")

def cpu_report(path, low, high):
    pending, samples = [], collections.defaultdict(list)
    for line in path.read_text(errors="replace").splitlines():
        match = CPU.search(line)
        if match:
            values = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", match[2])}
            pending.append((match[1], values))
        frame = FRAME.search(line)
        if frame:
            number = int(frame[1])
            if low <= number <= high:
                for role, values in pending:
                    values["frame"] = number
                    samples[role].append(values)
            pending = []
    roles = {}
    for role, rows in samples.items():
        elapsed = sum(r["dt_us"] for r in rows)
        cycles = sum(r["cycles"] for r in rows)
        roles[role] = {
            "windows": len(rows), "frames": [min(r["frame"] for r in rows), max(r["frame"] for r in rows)],
            "summed_thread_snapshot_span_us": elapsed, "cycles": cycles,
            "median_counted_cycles_per_wall_us": statistics.median(r["cycles"] / r["dt_us"] for r in rows),
            "events": {name: {"count": sum(r[name] for r in rows),
                              "per_million_cycles": 1e6 * sum(r[name] for r in rows) / cycles if cycles else None}
                       for name in ("dcache", "dtlb", "reads", "writes", "branch_miss", "instruction_rename")},
        }
    return {"scope": "thread-local PMU including native calls; no stack or exclusive-function attribution",
            "roles": roles}

def flow_report(path, low, high):
    pending, samples = [], collections.defaultdict(list)
    for line in path.read_text(errors="replace").splitlines():
        match = FLOW.search(line)
        if match:
            values = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", match[2])}
            pending.append((match[1], values))
        frame = FRAME.search(line)
        if frame:
            number = int(frame[1])
            if low <= number <= high:
                for role, values in pending:
                    values["frame"] = number
                    samples[role].append(values)
            pending = []
    roles = {}
    events = ("dcache", "dtlb", "reads", "writes", "branch_miss", "instruction_rename")
    for role, rows in samples.items():
        calls = sum(r["calls"] for r in rows)
        count = sum(r["samples"] for r in rows)
        span = sum(r["sample_us"] for r in rows)
        probe = sum(r["probe_us"] for r in rows)
        cycles = sum(r["cycles"] for r in rows)
        divisors = sorted({r["divisor"] for r in rows})
        roles[role] = {
            "windows": len(rows), "frames": [min(r["frame"] for r in rows), max(r["frame"] for r in rows)],
            "calls": calls, "samples": count, "configured_divisors": divisors,
            "observed_sample_fraction": count / calls if calls else None,
            "sampled_span_us": span, "pmu_probe_overhead_us": probe,
            "mean_sample_us": span / count if count else None,
            "mean_cycles_per_sample": cycles / count if count else None,
            "counted_cycles_per_sampled_us": cycles / span if span else None,
            "events": {name: {"count": sum(r[name] for r in rows),
                              "per_million_cycles": 1e6 * sum(r[name] for r in rows) / cycles if cycles else None}
                       for name in events},
        }
    return {"scope": ("sampled overlapping graphics-thread spans; call sampling is not workload weighting and roles "
                       "must not be added; PMU probe overhead is outside sampled_span_us but affects gameplay"),
            "roles": roles}

def gpu_report(path, low, high):
    rows = list(csv.reader(path.open()))
    if not rows or rows[0] != ["kh-gpu-work", "1"]:
        raise ValueError("Unsupported GPU capture header")
    if len(rows[-1]) != 2 or rows[-1][0] != "end":
        raise ValueError("Incomplete GPU capture: missing footer")
    pid = next(r[1].lower() for r in rows if r[0] == "pid")
    calls, work = {}, {}
    for r in rows[1:-1]:
        if r[0] == "call":
            ident = int(r[1])
            if ident in calls or len(r) != 8:
                raise ValueError("Duplicate or malformed GPU call")
            calls[ident] = {"frame": int(r[2]), "before": int(r[3]), "after": int(r[4]),
                            "result": int(r[5]), "clock0": int(r[6]), "clock1": int(r[7])}
        elif r[0] == "work":
            ident, core = int(r[1]), int(r[2])
            if (ident, core) in work or len(r) != 19 or core not in range(4):
                raise ValueError("Duplicate or malformed GPU work observation")
            work[ident, core] = r
    if int(rows[-1][1]) != len(calls) or set(calls) != set(range(len(calls))):
        raise ValueError("GPU capture footer/call sequence mismatch")
    counts = collections.Counter()
    cores = [collections.Counter() for _ in range(4)]
    costs, rates, previous = [], [], None
    for ident, call in sorted(calls.items()):
        if not low <= call["frame"] <= high:
            continue
        counts["calls"] += 1
        if call["result"]:
            counts[f"error_{call['result'] & 0xffffffff:08x}"] += 1
            previous = None
            continue
        costs.append(call["after"] - call["before"])
        for core in range(4):
            r = work.get((ident, core))
            if r is None:
                raise ValueError("Successful GPU call lacks a core observation")
            flags, signal = int(r[6], 16), int(r[5], 16)
            counts["core_observations"] += 1
            c = cores[core]
            c["observations"] += 1
            c["changed"] += bool(flags & 2)
            c["inactive"] += bool(flags & 4)
            c["unverified"] += bool(flags & 1)
            c["other_or_unknown_pid"] += r[10].lower() != pid or r[16].lower() != pid
            if flags & ~7 or not flags & 1:
                raise ValueError("Unknown GPU observation flags")
            active = bool(signal & (1 << 29)) and not flags & (2 | 4)
            matched = r[10].lower() == pid and r[16].lower() == pid
            c["application_active_hits"] += active and matched
        r = work[ident, 0]
        tick = (int(r[3]) + ((int(r[4]) - int(r[3])) & 0xffffffff) // 2) & 0xffffffff
        cpu = (call["before"] + call["after"]) / 2
        clock = call["clock0"] if call["clock0"] == call["clock1"] else None
        if previous and previous[2] == clock and clock and cpu > previous[0]:
            rates.append(((tick - previous[1]) & 0xffffffff) / (cpu - previous[0]))
        previous = cpu, tick, clock
    for c in cores:
        c["application_active_hit_fraction_pct"] = 100 * c["application_active_hits"] / c["observations"] if c["observations"] else None
    return {"scope": "sampled application-associated fragment activity; experimental, not utilization or per-draw timing",
            "counts": counts, "cores": cores,
            "median_acquisition_us": statistics.median(costs) if costs else None,
            "median_gpu_timer_ticks_per_us": statistics.median(rates) if rates else None}

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--gpu", type=Path)
    parser.add_argument("--min-frame", type=int, default=0)
    parser.add_argument("--max-frame", type=int, default=2**32 - 1)
    args = parser.parse_args()
    result = {"cpu": cpu_report(args.log, args.min_frame, args.max_frame),
              "graphics_flow": flow_report(args.log, args.min_frame, args.max_frame)}
    if args.gpu:
        if "kh1-profile: GPU export complete," not in args.log.read_text(errors="replace"):
            raise ValueError("Log does not confirm a completed GPU export; do not analyze a stale capture")
        result["gpu"] = gpu_report(args.gpu, args.min_frame, args.max_frame)
    print(json.dumps(result, indent=2))

if __name__ == "__main__":
    main()
