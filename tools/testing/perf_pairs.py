#!/usr/bin/env python3
"""Alternate same-size full-test ISOs, preserving failures and individual samples."""
import argparse
import csv
import math
from pathlib import Path
import re
import statistics
import subprocess
import sys


def extract(log):
    patterns = {
        "boot_host_s": r"BOOT: OK in ([0-9.]+)s",
        "idle_host_cpu_pct": r"\[IDLE\] host_cpu_pct=([0-9.]+)",
        "files_host_ms": r"files event_to_present_host_ms=([0-9.]+)",
        "drag_presents_per_s": r"WIN_DRAG\] presents/s=([0-9.]+)",
        "drag_guest_p95_ms": r"WIN_DRAG\] presents/s=.*?frame_p95_ms=(\d+)",
        "invalid_markers": r"WIN_DRAG\].*?invalid_markers=(\d+)",
    }
    row = {}
    for name, pattern in patterns.items():
        match = re.search(pattern, log)
        if not match or not math.isfinite(float(match[1])):
            raise ValueError(f"missing or invalid {name}")
        row[name] = float(match[1])
    return row


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--rounds", type=int, default=5)
    parser.add_argument("--seconds", type=int, default=5)
    args = parser.parse_args()
    if args.rounds < 1 or args.seconds < 3:
        parser.error("at least 1 pair and 3 seconds per phase required")
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    probe = Path(__file__).with_name("desktop_bench.py")
    samples = []
    dimensions = None
    for i in range(1, args.rounds+1):
        for tag, iso in (("base", args.baseline), ("final", args.candidate)):
            name = f"{tag}{i}"
            log = out / f"{name}.run"
            print(name, flush=True)
            with log.open("w") as stream:
                subprocess.run([sys.executable, str(probe), "--iso", str(iso.resolve()),
                                "--profile", "--seconds", str(args.seconds),
                                "--tag", name, "--out-dir", str(out)],
                               stdout=stream, stderr=subprocess.STDOUT, check=True)
            with (out / f"{name}_idle.png").open("rb") as image:
                size = image.read(24)[16:24]
            if dimensions is not None and size != dimensions:
                raise ValueError("framebuffer size changed between boots")
            dimensions = size
            samples.append({"image": tag, "round": i, **extract(log.read_text())})
    with (out / "samples.csv").open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=samples[0].keys())
        writer.writeheader()
        writer.writerows(samples)
    for key in list(samples[0])[2:]:
        print(key, *(statistics.median(r[key] for r in samples if r["image"] == k)
                     for k in ("base", "final")))


if __name__ == "__main__":
    main()
