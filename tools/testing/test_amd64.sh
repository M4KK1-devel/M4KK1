#!/usr/bin/env bash
#
# test_amd64.sh — S4 acceptance: boot the long-mode kernel and check it.
#
#   tools/testing/test_amd64.sh [iso]
#
# Boots the amd64 ISO under qemu-system-x86_64, reads the serial log and
# fails on:
#   * a missing / non-zero "AMD64 SELFTEST SUMMARY ... fail=N"
#   * any "AMD64 SELFTEST FAIL" line
#   * a triple fault (QEMU exits with no output at all)
#
# Without an argument it uses the newest output/*amd64.iso, building one
# if none exists.
#
# SPDX-License-Identifier: 4P1-Custom

set -uo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"

ISO="${1:-}"
if [ -z "$ISO" ]; then
    ISO="$(ls -t output/*amd64*.iso 2>/dev/null | head -1 || true)"
fi
if [ -z "$ISO" ] || [ ! -f "$ISO" ]; then
    echo "-- no amd64 ISO, building one"
    bash tools/build/build_amd64.sh >/tmp/m4k-amd64-build.log 2>&1 || {
        echo "BUILD FAILED (see /tmp/m4k-amd64-build.log)"; exit 1; }
    ISO="$(ls -t output/*amd64*.iso | head -1)"
fi

QEMU="$(command -v qemu-system-x86_64 || true)"
[ -z "$QEMU" ] && { echo "SKIP: qemu-system-x86_64 not installed"; exit 0; }

SER="$(mktemp)"
trap 'rm -f "$SER"' EXIT

echo "-- booting $ISO"
timeout 120 "$QEMU" -boot d -cdrom "$ISO" -m 2048 -display none \
    -serial file:"$SER" -monitor none -no-reboot >/dev/null 2>&1 &
qpid=$!

# The long-mode kernel parks in an idle loop after the summary.
for _ in $(seq 1 120); do
    if grep -aq "AMD64 SELFTEST SUMMARY" "$SER" 2>/dev/null; then sleep 1; break; fi
    kill -0 "$qpid" 2>/dev/null || break
    sleep 1
done
kill "$qpid" 2>/dev/null
wait "$qpid" 2>/dev/null

echo "-- selftest output"
grep -a "AMD64" "$SER" | tr -d '\r'

fails=0
fail() { echo "FAIL: $1"; fails=$((fails+1)); }

grep -aq "AMD64 SELFTEST SUMMARY" "$SER" || fail "no AMD64 SELFTEST SUMMARY (kernel never reached the tests)"
grep -aq "AMD64 SELFTEST FAIL"    "$SER" && fail "at least one AMD64 SELFTEST FAIL"
grep -aq "AMD64 SELFTEST SUMMARY.*fail=0" "$SER" || fail "summary is not fail=0"
grep -aq "long mode"      "$SER" || fail "kernel did not report long-mode entry"
grep -aq "cpuid-vendor"   "$SER" || fail "CPUID probe missing"
grep -aq "Ring 3 PIE active via SYSCALL/SYSRET" "$SER" || fail "Ring 3 64-bit userland SYSCALL/SYSRET output missing"
grep -aq "user64-ring3-exit42" "$SER" || fail "Ring 3 exit42 assertion missing"
grep -aq "user64-sh64-exit0" "$SER" || fail "sh64 exit0 assertion missing"
grep -aq "\[HELLO64\] file round-trip OK, exiting 77" "$SER" || fail "hello64 child file I/O output missing"
grep -aq "\[SH64\] dltest add=42 mul=42" "$SER" || fail "sh64 .lf dynamic library call output missing"

summary=$(grep -a "AMD64 SELFTEST SUMMARY" "$SER" | tail -1 | tr -d '\r')
echo "-- $summary"

if [ "$fails" -eq 0 ]; then
    echo "RESULT: PASS"
    exit 0
fi
echo "RESULT: FAIL ($fails checks)"
exit 1
