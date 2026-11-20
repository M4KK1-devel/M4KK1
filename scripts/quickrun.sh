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
    ISO="$(ls -t output/m4kk1_*.iso 2>/dev/null | head -1 || true)"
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

echo "=== M4KK1 quick run ==="
echo "ISO : $ISO"
echo "QEMU: $QEMU"
echo "Serial is on stdio; press Ctrl-A then X to quit."
echo

exec "$QEMU" -cdrom "$ISO" -m 512 -vga std -serial stdio "$@"
