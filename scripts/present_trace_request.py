#!/usr/bin/env python3
"""Prepare a launch-specific request for either present-start.req or present-stop.req."""
import argparse
import re
from pathlib import Path


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("log", type=Path)
    p.add_argument("--output", type=Path, required=True)
    a = p.parse_args()
    tokens = re.findall(r"kh1-presenttrace: armed for manual requests; token ([0-9a-f]{8}) (\d+);", a.log.read_text(errors="replace"))
    if not tokens:
        p.error("no presenttrace token: enable presenttrace=1 and collect the current launch log")
    a.output.parent.mkdir(parents=True, exist_ok=True)
    a.output.write_text(" ".join(tokens[-1])+"\n")
    print(f"Request saved to {a.output}; use only with the launch represented by this log")


if __name__ == "__main__":
    main()
