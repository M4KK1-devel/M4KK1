#!/usr/bin/env bash
#
# test_riscv64.sh — E4 acceptance: boot RISC-V 64 QEMU virt kernel and verify U-mode userland.
#
#   tools/testing/test_riscv64.sh [krn]
#
# SPDX-License-Identifier: 4P1-Custom

set -uo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"

KRN="${1:-}"
if [ -z "$KRN" ]; then
    KRN="$(ls -t output/*riscv64*.krn 2>/dev/null | head -1 || true)"
fi
if [ -z "$KRN" ] || [ ! -f "$KRN" ]; then
    echo "-- building riscv64 kernel"
    if ! bash tools/build/build_riscv64.sh >/tmp/m4k-riscv64-build.log 2>&1; then
        cat /tmp/m4k-riscv64-build.log
        echo "RESULT: BLOCKED (riscv64 cross-toolchain missing or build failed)"
        exit 2
    fi
    KRN="$(ls -t output/*riscv64*.krn | head -1)"
fi

QEMU="$(command -v qemu-system-riscv64 || true)"
[ -z "$QEMU" ] && { echo "SKIP: qemu-system-riscv64 not installed"; exit 0; }

if command -v readelf >/dev/null 2>&1; then
    if ! readelf -h "$KRN" | grep -q "RISC-V"; then
        echo "FAIL: $KRN is not a RISC-V ELF"
        exit 1
    fi
fi

SER="$(mktemp)"
trap 'rm -f "$SER"' EXIT

echo "-- booting $KRN on qemu-system-riscv64 -M virt"
timeout 60 "$QEMU" -M virt -bios default -m 512M \
    -nographic -serial "file:$SER" -monitor none -kernel "$KRN" >/dev/null 2>&1

echo "-- selftest output"
grep -a "RISCV64" "$SER" | tr -d '\r'

fails=0
fail() { echo "FAIL: $1"; fails=$((fails+1)); }

grep -aq "RISCV64 SELFTEST SUMMARY" "$SER" || fail "no RISCV64 SELFTEST SUMMARY"
grep -aq "RISCV64 SELFTEST FAIL" "$SER" && fail "at least one RISCV64 SELFTEST FAIL"
grep -aq "RISCV64 SELFTEST SUMMARY.*fail=0" "$SER" || fail "summary is not fail=0"
grep -aq "\[HELLO64\] file round-trip OK, exiting 77" "$SER" || fail "hello64 U-mode output missing"
grep -aq "\[SH64\] dltest add=42 mul=42" "$SER" || fail "sh64 .lf dynamic library output missing"

if [ "$fails" -eq 0 ]; then
    echo "RESULT: PASS"
    exit 0
fi
echo "RESULT: FAIL ($fails checks)"
exit 1
