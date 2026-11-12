#!/usr/bin/env python3
"""Export complete watchdog intervals, keeping CPU submission distinct from GPU execution."""
import argparse
import csv
import hashlib
import json
import re
from pathlib import Path


def reports(text):
    rows = []
    row = None
    for line in text.splitlines():
        m = re.search(r"watchdog (\d+) ms: frame (\d+), (\d+) disc reads, .*?, (\d+) shown;", line)
        if m:
            row = dict(zip(("time_ms", "game_frame", "disc_reads", "shown"), map(int, m.groups())))
            rows.append(row)
        if row is None:
            continue
        patterns = (
            (("map_plan_hits_count", "map_plan_builds_count", "map_plan_batches_count", "map_material_hits_count", "map_material_builds_count"),
             r"natgridplan=\d+: (\d+) plans reused, (\d+) built, (\d+) batch orders reused; materials (\d+) reused, (\d+) interned"),
            (("map_descriptor_hits_count", "map_descriptor_misses_count", "map_record_hashes_avoided_count"),
             r"natjcplan=\d+: (\d+) descriptor hits, (\d+) lookup misses, (\d+) record hashes avoided"),
            (("record_ms", "submit_ms", "render_frames"), r"rec/submit .*?: recording (\d+) ms .*?submit (\d+) ms \((\d+) frames\)"),
            (("native_runs", "native_draws", "native_triangles"), r"native renderer: (\d+) runs .*?, (\d+) draws, (\d+) triangles;"),
            (("vertex_copy_kib",), r"vertex copy: (\d+) KiB"),
            (("gpu_queued_ms",), r"gpu busy: (\d+) ms of the window with work queued"),
            (("vu1_ms",), r"vu1: (\d+) ms in programs"),
            (("decode_count",), r"texture cache \(texver=\d+\): .*?, (\d+) decodes;"),
            (("jc_map_ops", "jc_hits", "jc_no_join_runs", "jc_lists_made", "jc_stale", "jc_no_room_count", "jc_used_kib", "jc_capacity_kib", "jc_entries"),
             r"natjc=\d+: (\d+) map ops, (\d+) from kept lists \((\d+) runs with no join\), (\d+) lists made, (\d+) dropped .*?, (\d+) no room; (\d+) KiB of (\d+) in use, (\d+) entries"),
            (("index_lists_widened",), r"natvbixm=\d+: (\d+) index lists widened"),
            (("slowest_cpu_frame_ms",), r"slowest frame ([\d.]+) ms"),
            (("gpu_wait_start_ms", "gpu_wait_upload_ms", "gpu_wait_palette_ms", "gpu_wait_blit_ms"),
             r"gpu waits: (\d+) ms .*?, (\d+) for uploads .*?, (\d+) for CLUT .*?, (\d+) for blits"),
            (("game_cpu_ms", "gs_cpu_ms", "graphics_cpu_ms"),
             r"threads: game (\d+) ms .*?, gs worker (\d+) ms .*?, gpu (\d+) ms"),
        )
        for keys, pattern in patterns:
            found = re.search(pattern, line)
            if found:
                row.update(zip(keys, (float(v) if "." in v else int(v) for v in found.groups())))
        if "gpu ops:" in line:
            for name, ms, calls in re.findall(r"(begin|end|pal readback|target upload|blit|programs|texture|region|uniforms|draw) (\d+) ms \((\d+)\)", line):
                key = name.replace(" ", "_")
                row[key + "_ms"] = int(ms)
                row[key + "_calls"] = int(calls)
        if "threads:" in line:
            for role, ms in re.findall(r"(log|watchdog|sound ticks|sound mix|sound out) (\d+) ms", line):
                row[role.replace(" ", "_") + "_cpu_ms"] = int(ms)
        diag = re.search(r"jcdiag kind=([012]): attempts=(\d+) success=(\d+) failed=(\d+); reasons gpu-cap=(\d+) gpu-span=(\d+) cpu-cap=(\d+) cpu-span=(\d+) entries=(\d+) gpu-oversize=(\d+) cpu-oversize=(\d+); blocked-by=(\d+)/(\d+)/(\d+); resident GPU=(\d+) bytes CPU=(\d+) qwords entries=(\d+)", line)
        if diag:
            kind, *values = map(int, diag.groups())
            names = ("attempts", "success", "failed", "gpu_cap", "gpu_span", "cpu_cap", "cpu_span", "entry_limit",
                     "gpu_oversize", "cpu_oversize", "blocked_map", "blocked_replay", "blocked_chain")
            for key, value in zip(names, values[:13]):
                row[f"jcdiag_{kind}_{key}_count"] = value
            for key, value in zip(("gpu_bytes", "cpu_qwords", "entries"), values[13:]):
                row[f"jcdiag_{kind}_resident_{key}"] = value
        if re.search(r"log: \d+ writes, .*?bad DMA sends", line):
            row["complete"] = True
    return rows


def intervals(rows):
    result = []
    for prev, row in zip(rows, rows[1:]):
        dt = row["time_ms"] - prev["time_ms"]
        pics = row["shown"] - prev["shown"]
        if not row.get("complete") or dt <= 0 or pics < 0 or row["game_frame"] < prev["game_frame"]:
            continue
        w = dict(row, start_ms=prev["time_ms"], elapsed_ms=dt, pictures=pics,
                 picture_fps=pics * 1000 / dt, disc_read_delta=row["disc_reads"] - prev["disc_reads"])
        for key, value in row.items():
            if key.endswith("_cpu_ms"):
                w[key.replace("_ms", "_busy_pct")] = value * 100 / dt
        result.append(w)
    return result


def summarize(windows):
    wall = sum(w["elapsed_ms"] for w in windows)
    pics = sum(w["pictures"] for w in windows)
    out = {"windows": len(windows), "wall_ms": wall, "pictures": pics,
           "picture_fps": pics * 1000 / wall if wall else None}
    if windows:
        out["start_ms"], out["end_ms"] = windows[0]["start_ms"], windows[-1]["time_ms"]
        keys = set.intersection(*(set(w) for w in windows))
        operation_ms = {name + "_ms" for name in ("begin", "end", "pal_readback", "target_upload", "blit", "programs", "texture", "region", "uniforms", "draw")}
        additive = sorted(k for k in keys if k.endswith(("_cpu_ms", "_calls")) or (k.startswith(("jcdiag_", "map_")) and k.endswith("_count")) or k in operation_ms or k.startswith("gpu_wait_") or k in (
            "record_ms", "submit_ms", "native_runs", "native_draws", "native_triangles", "vertex_copy_kib", "vu1_ms", "decode_count",
            "jc_map_ops", "jc_hits", "jc_no_join_runs", "jc_lists_made", "jc_stale", "jc_no_room_count", "index_lists_widened", "gpu_queued_ms"))
        out["totals"] = {k: sum(w[k] for w in windows) for k in additive}
        out["per_picture"] = {k: v / pics for k, v in out["totals"].items()} if pics else {}
        out["thread_busy_pct"] = {k: v * 100 / wall for k, v in out["totals"].items() if k.endswith("_cpu_ms")}
        if "gpu_queued_ms" in out["totals"]:
            out["gpu_queue_occupied_pct"] = out["totals"]["gpu_queued_ms"] * 100 / wall
        out["window_fps_range"] = [min(w["picture_fps"] for w in windows), max(w["picture_fps"] for w in windows)]
        gauge_keys = {"jc_used_kib", "jc_capacity_kib", "jc_entries"} | {k for k in keys if k.startswith("jcdiag_") and "_resident_" in k}
        out["gauges"] = {k: {"min": min(w[k] for w in windows), "max": max(w[k] for w in windows), "last": windows[-1][k]}
                         for k in sorted(gauge_keys) if k in keys}
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("log", type=Path)
    p.add_argument("--output", type=Path, required=True)
    p.add_argument("--start-ms", type=int, default=0)
    p.add_argument("--end-ms", type=int, default=2**63)
    p.add_argument("--last-seconds", type=float)
    args = p.parse_args()
    raw = args.log.read_bytes()
    windows = intervals(reports(raw.decode(errors="replace")))
    end = min(args.end_ms, max((w["time_ms"] for w in windows), default=0))
    start = max(args.start_ms, end - args.last_seconds * 1000) if args.last_seconds else args.start_ms
    selected = [w for w in windows if w["start_ms"] >= start and w["time_ms"] <= end]
    out = {"source": {"path": str(args.log), "sha256": hashlib.sha256(raw).hexdigest(), "bytes": len(raw)},
           "selection": {"start_ms": start, "end_ms": end, "rule": "complete intervals wholly inside bounds"},
           "summary": summarize(selected), "windows": selected,
           "limitations": ["CPU scope time includes preemption; thread CPU times overlap.",
                           "gpu/submit names denote CPU work, not measured GPU execution.",
                           "No per-picture latency distribution or camera/position markers in this log.",
                           "Final partial reports are excluded; counters are not atomic across threads."]}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(out, indent=2) + "\n")
    if selected:
        fields = sorted(set.union(*(set(w) for w in selected)))
        with args.output.with_suffix(".csv").open("w", newline="") as f:
            writer = csv.DictWriter(f, fieldnames=fields)
            writer.writeheader()
            writer.writerows(selected)
    print(json.dumps(out["summary"], indent=2))


if __name__ == "__main__":
    main()
