#!/usr/bin/env python3
"""Scan all M4KK1 user ELFs for address-layout violations.

Since passby (docs/design/mmu-plan.md) every process has a private
address space built on demand: each PT_LOAD segment becomes a VMA of
the rolling window (8..32 MiB) and gets physical frames on first
touch.  Two programs may therefore share a link address — several
instances of one binary do by design — so pairwise LOAD overlaps are
reported for information only.

What IS fatal is anything the loader (kernel/execve.c) would refuse:

  * a LOAD segment outside the rolling window [0x800000, 0x2000000),
  * a LOAD segment touching the fixed user stack or its guard page
    [0x1EEE000, 0x1F00000),
  * an image whose end leaves no heap window below the guard page
    (mkrn_elf_load_into fails such an image: brk_hi <= brk_lo).
"""

import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

ROLL_LO = 0x800000
ROLL_HI = 0x2000000
STACK_GUARD = 0x1EEE000      # guard page below the 64 KiB user stack
STACK_TOP = 0x1F00000

# Every ELF that can be exec'd, besides the desktop family's builds.
EXTRA = [
    ("sprach", "usr/src/sprach/sprach_stack"),
    ("m4shg", "m4sh/m4shg.elf"),
    ("m4sh", "m4sh/m4sh.elf"),
    ("m4sht", "m4sh/m4sht.elf"),
    ("pcc", "usr/src/tools/pcc/pcc.elf"),
]


def load_segments(path: Path):
    """Return [(vaddr, memsz), ...] for PT_LOAD segments."""
    out = subprocess.run(
        ["readelf", "-lW", str(path)],
        capture_output=True, text=True, check=True).stdout
    segs = []
    for line in out.splitlines():
        m = re.match(r"\s*LOAD\s+(0x[0-9a-fA-F]+)\s+(0x[0-9a-fA-F]+)"
                     r"\s+(0x[0-9a-fA-F]+)\s+(0x[0-9a-fA-F]+)"
                     r"\s+(0x[0-9a-fA-F]+)", line)
        if m:
            vaddr = int(m.group(2), 16)
            memsz = int(m.group(5), 16)
            segs.append((vaddr, memsz))
    return segs


def main():
    elifs = []
    for p in sorted((ROOT / "usr" / "bin").iterdir()):
        if not p.is_file():
            continue
        try:
            magic = p.read_bytes()[:4]
        except OSError:
            continue
        if magic == b"ELF":
            elifs.append((p.stem, str(p.relative_to(ROOT))))
    # build-tree images that the ISO packs from their build directory
    for pat in ("usr/src/cmd/*.elf", "usr/src/cmd/altr/*.elf",
                "usr/src/tools/pcc/*.elf", "m4sh/*.elf"):
        for p in sorted(ROOT.glob(pat)):
            elifs.append((p.stem, str(p.relative_to(ROOT))))
    elifs += EXTRA
    # Only images the build script actually produces: stale .elf files
    # left in the tree by older builds are not part of the ISO.
    build = (ROOT / "tools" / "build" / "build_krn.sh").read_text()
    elifs = [e for e in elifs if e[0] in build]

    seen = set()
    elifs = [e for e in elifs
             if not (e[1] in seen or seen.add(e[1]))]

    spans = []          # (name, lo, hi)
    images = []         # (name, lo, hi)
    errors = []
    warnings = []

    for name, rel in elifs:
        p = ROOT / rel
        if not p.exists():
            continue                    # optional ELFs (m4sht etc.)
        try:
            segs = load_segments(p)
        except subprocess.CalledProcessError:
            errors.append(f"{name}: readelf failed")
            continue
        if not segs:
            errors.append(f"{name}: no PT_LOAD (broken ELF?)")
            continue
        img_lo, img_hi = 1 << 32, 0
        for lo, sz in segs:
            hi = lo + sz
            spans.append((name, lo, hi))
            img_lo = min(img_lo, lo)
            img_hi = max(img_hi, hi)
            if lo < ROLL_LO or hi > ROLL_HI:
                errors.append(
                    f"{name}: segment [0x{lo:x},0x{hi:x}) outside the"
                    f" rolling window [0x{ROLL_LO:x},0x{ROLL_HI:x})")
            if lo < STACK_TOP and hi > STACK_GUARD:
                errors.append(
                    f"{name}: segment [0x{lo:x},0x{hi:x}) overlaps the"
                    f" user stack / guard [0x{STACK_GUARD:x},0x{STACK_TOP:x})")
        images.append((name, img_lo, img_hi))
        if img_hi > STACK_GUARD:
            errors.append(
                f"{name}: image ends at 0x{img_hi:x}, no heap window"
                f" below 0x{STACK_GUARD:x}")

    # pairwise overlap: legal under passby, reported for information
    for i in range(len(spans)):
        for j in range(i + 1, len(spans)):
            n1, lo1, hi1 = spans[i]
            n2, lo2, hi2 = spans[j]
            if n1 == n2:
                continue             # same ELF's own segments
            if lo1 < hi2 and lo2 < hi1:
                warnings.append(
                    f"OVERLAP {n1} [0x{lo1:x},0x{hi1:x}) X "
                    f"{n2} [0x{lo2:x},0x{hi2:x})  [private AS — ok]")

    for w in warnings:
        print("  NOTE " + w)
    if errors:
        print("=== ELF LAYOUT CHECK: FAIL ===")
        for e in errors:
            print("  " + e)
        return 1
    print("=== ELF layout check: OK "
          f"({len(spans)} segments, {len(images)} ELFs,"
          f" {len(warnings)} shared link ranges)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
