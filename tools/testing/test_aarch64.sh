#!/usr/bin/env bash
#
# test_aarch64.sh — E3 acceptance: boot AArch64 QEMU virt kernel and verify EL0 userland.
#
#   tools/testing/test_aarch64.sh [krn]
#
# SPDX-License-Identifier: 4P1-Custom

set -uo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"

KRN="${1:-}"
if [ -z "$KRN" ]; then
    KRN="$(ls -t output/*aarch64*.krn 2>/dev/null | head -1 || true)"
fi
if [ -z "$KRN" ] || [ ! -f "$KRN" ]; then
    echo "-- building aarch64 kernel"
    if ! bash tools/build/build_aarch64.sh >/tmp/m4k-aarch64-build.log 2>&1; then
        cat /tmp/m4k-aarch64-build.log
        echo "RESULT: BLOCKED (aarch64 cross-toolchain missing or build failed)"
        exit 2
    fi
    KRN="$(ls -t output/*aarch64*.krn | head -1)"
fi

QEMU="$(command -v qemu-system-aarch64 || true)"
[ -z "$QEMU" ] && { echo "SKIP: qemu-system-aarch64 not installed"; exit 0; }

# Verify ELF64 AArch64 target header
if command -v readelf >/dev/null 2>&1; then
    if ! readelf -h "$KRN" | grep -q "AArch64"; then
        echo "FAIL: $KRN is not an AArch64 ELF"
        exit 1
    fi
fi

SER="$(mktemp)"
trap 'rm -f "$SER"' EXIT

echo "-- booting $KRN on qemu-system-aarch64 -M virt,gic-version=2"
timeout 60 "$QEMU" -M virt,gic-version=2 -cpu cortex-a57 -m 512M \
    -nographic -serial "file:$SER" -monitor none -kernel "$KRN" >/dev/null 2>&1

echo "-- selftest output"
grep -a "AARCH64" "$SER" | tr -d '\r'

fails=0
fail() { echo "FAIL: $1"; fails=$((fails+1)); }

grep -aq "AARCH64 SELFTEST SUMMARY" "$SER" || fail "no AARCH64 SELFTEST SUMMARY"
grep -aq "AARCH64 SELFTEST FAIL" "$SER" && fail "at least one AARCH64 SELFTEST FAIL"
grep -aq "AARCH64 SELFTEST SUMMARY.*fail=0" "$SER" || fail "summary is not fail=0"
grep -aq "\[HELLO64\] file round-trip OK, exiting 77" "$SER" || fail "hello64 EL0 output missing"
grep -aq "\[SH64\] dltest add=42 mul=42" "$SER" || fail "sh64 .lf dynamic library output missing"

if [ "$fails" -eq 0 ]; then
    echo "RESULT: PASS"
    exit 0
fi
echo "RESULT: FAIL ($fails checks)"
exit 1
