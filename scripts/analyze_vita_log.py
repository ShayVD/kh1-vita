#!/usr/bin/env python3
"""Summarize wall-clock picture rates and costs from Vita watchdog logs."""
import argparse
import hashlib
import json
import re
import statistics
from pathlib import Path


def analyze(text):
    rows = []
    current = None
    for line in text.splitlines():
        watchdog = re.search(r"watchdog (\d+) ms: frame (\d+), .*?, (\d+) shown;", line)
        if watchdog:
            current = dict(zip(("time_ms", "vblanks", "shown"), map(int, watchdog.groups())))
            rows.append(current)
        if current is None:
            continue
        for key, pattern in (
            ("vu1_ms", r"vu1: (\d+) ms in programs"),
            ("recording_ms", r"recording: (\d+) ms on the gpu thread"),
            ("submit_ms", r"gpu: (\d+) ms submitting"),
            ("log_ms", r"log: \d+ writes, (\d+) ms in them"),
            ("log_writes", r"log: (\d+) writes"),
            ("p0_ms", r"vu1 programs:.*? P0 (\d+) ms"),
            ("p18_ms", r"vu1 programs:.*? P18 (\d+) ms"),
        ):
            match = re.search(pattern, line)
            if match:
                current[key] = int(match[1])
    windows = []
    for previous, current in zip(rows, rows[1:]):
        elapsed = current["time_ms"] - previous["time_ms"]
        pictures = current["shown"] - previous["shown"]
        if elapsed <= 0 or pictures < 0:
            continue
        window = dict(current, elapsed_ms=elapsed, pictures=pictures,
                      picture_fps=round(pictures * 1000 / elapsed, 3))
        windows.append(window)
    active = [row for row in windows if row.get("vu1_ms", 0) >= 100 and row["pictures"] > 0]
    summary = {}
    for key in ("picture_fps", "vu1_ms", "p0_ms", "p18_ms", "recording_ms", "submit_ms", "log_ms", "log_writes"):
        values = [row[key] for row in active if key in row]
        if values:
            summary[key] = {"median": round(statistics.median(values), 3), "min": min(values), "max": max(values)}
    return {"active_3d_windows": len(active), "summary": summary, "windows": windows,
            "note": "Shown pictures per wall-clock second; vblank counters are not rendered FPS. Concurrent thread times overlap."}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    raw = args.log.read_bytes()
    report = analyze(raw.decode(errors="replace"))
    report["source"] = {"path": str(args.log), "bytes": len(raw), "sha256": hashlib.sha256(raw).hexdigest()}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({key: value for key, value in report.items() if key != "windows"}, indent=2))


if __name__ == "__main__":
    main()
