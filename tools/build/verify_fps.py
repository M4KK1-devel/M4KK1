#!/usr/bin/env python3
"""Run the shared headless desktop probe with explicit readiness checks."""
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[2]
probe = root / "tools/testing/desktop_bench.py"
images = list((root / "output").glob("*-full-test.iso"))
if not images:
    sys.exit("Build a full-test ISO with SPRACH_FPS_DIAG=1 first")
iso = max(images, key=lambda path: path.stat().st_mtime)
args = ["--iso", str(iso), "--tag", "fps", "--drag-gate"]
sys.exit(subprocess.call([sys.executable, str(probe), "--out-dir", str(root / "logs"), *args]))
