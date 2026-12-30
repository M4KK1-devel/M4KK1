#!/bin/sh
# M4KK1 4P1 - quickrun.sh
# Description: Boot the newest built M4KK1 ISO in QEMU.
#
# Copyright (c) 2026 Yaku Makki
# SPDX-License-Identifier: 4P1-Custom
#
# Usage:
#   ./scripts/quickrun.sh                 # newest output/m4kk1_*.iso
#   ./scripts/quickrun.sh path/to/x.iso   # explicit ISO
#   ./scripts/quickrun.sh "" -nographic   # extra args go to QEMU
#
# Build an ISO first with:  make iso

set -e

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

ISO="$1"
if [ -n "$ISO" ]; then
    shift
else
    if [ -f output/LATEST_ISO.txt ]; then
        CAND="output/$(tr -d '\r\n' < output/LATEST_ISO.txt)"
        [ -f "$CAND" ] && ISO="$CAND"
    fi
    if [ -z "$ISO" ]; then
        ISO="$(ls -t output/m4kk1_*.iso 2>/dev/null | grep -v -- '-full-test\.iso$' | head -1 || true)"
    fi
fi

if [ -z "$ISO" ] || [ ! -f "$ISO" ]; then
    echo "No ISO found. Build one first:" >&2
    echo "  make iso" >&2
    exit 1
fi

QEMU="${QEMU:-qemu-system-i386}"
if ! command -v "$QEMU" >/dev/null 2>&1; then
    echo "Error: $QEMU not found (install qemu-system-x86)." >&2
    exit 1
fi

# Memory: minimum 2 GiB (-m 2048), recommended 4 GiB (-m 4096).
# Override with M4K_RAM=<MB> (e.g. M4K_RAM=2048 ./scripts/quickrun.sh).
MEM="${M4K_RAM:-}"
if [ -z "$MEM" ]; then
    if [ -r /proc/meminfo ]; then
        AVAIL_KB="$(awk '/^MemAvailable:/ {print $2}' /proc/meminfo 2>/dev/null || echo 0)"
        if [ "${AVAIL_KB:-0}" -ge 6291456 ]; then
            MEM=4096
        else
            MEM=2048
        fi
    else
        MEM=4096
    fi
fi

echo "=== M4KK1 quick run ==="
echo "ISO : $ISO"
echo "QEMU: $QEMU"
echo "RAM : ${MEM} MiB (min 2048, rec 4096)"
echo "Serial is on stdio; press Ctrl-A then X to quit."
echo

exec "$QEMU" -cdrom "$ISO" -m "$MEM" -vga std -serial stdio "$@"
