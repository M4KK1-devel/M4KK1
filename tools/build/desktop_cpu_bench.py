#!/usr/bin/env python3
"""Run the shared headless desktop probe with explicit readiness checks."""
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[2]
probe = root / "tools/testing/desktop_bench.py"
if len(sys.argv) != 3:
    sys.exit("usage: desktop_cpu_bench.py <iso> <label>")
args = ["--iso", sys.argv[1], "--tag", sys.argv[2], "--idle-only", "--seconds", "12"]
sys.exit(subprocess.call([sys.executable, str(probe), "--out-dir", str(root / "logs"), *args]))
