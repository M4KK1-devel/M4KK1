#!/usr/bin/env bash
#
# test_selftest.sh — run the in-kernel S5/S6 white-box self-test.
#
#   tools/testing/test_selftest.sh [iso]
#
# Boots the --full-test ISO in QEMU with a scratch disk, captures the
# serial log and fails on:
#   * any "SELFTEST FAIL" line
#   * a missing / non-zero "SELFTEST SUMMARY ... fail=N"
#   * a panic or an unexpected CPU exception
#
# Without arguments it uses the newest output/*full-test*.iso, building
# one if none exists.
#
# SPDX-License-Identifier: 4P1-Custom

set -uo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"

ISO="${1:-}"
if [ -z "$ISO" ] && [ "${M4K_REUSE_ISO:-0}" = "1" ]; then
    ISO="$(ls -t output/*full-test*.iso 2>/dev/null | head -1 || true)"
fi
if [ -z "$ISO" ] || [ ! -f "$ISO" ]; then
    echo "-- building fresh full-test ISO"
    BUILD_LOG="$(mktemp /tmp/m4k-selftest-build.XXXXXX.log)"
    bash tools/build/build_krn.sh --full-test >"$BUILD_LOG" 2>&1 || {
        echo "BUILD FAILED (see $BUILD_LOG)"; tail -n 30 "$BUILD_LOG"; exit 1; }
    rm -f "$BUILD_LOG"
    ISO="$(ls -t output/*full-test*.iso | head -1)"
fi

QEMU="$(command -v qemu-system-i386 || command -v qemu-system-x86_64 || true)"
[ -z "$QEMU" ] && { echo "SKIP: qemu-system-i386 not installed"; exit 0; }

SER="$(mktemp)"
DISK="$(mktemp)"
trap 'rm -f "$SER" "$DISK"' EXIT

bash tools/build/mkdisk.sh --force --out "$DISK" >/dev/null || exit 1

echo "-- booting $ISO"
timeout 180 "$QEMU" -boot d -cdrom "$ISO" -m 2048 -display none \
    -drive file="$DISK",format=raw,if=ide,index=0 \
    -serial file:"$SER" -monitor none -no-reboot >/dev/null 2>&1 &
qpid=$!

# The kernel idles forever after the summary; stop the VM as soon as the
# summary is on the wire instead of waiting out the whole timeout.
for _ in $(seq 1 180); do
    if grep -aq "SELFTEST SUMMARY" "$SER" 2>/dev/null; then sleep 1; break; fi
    kill -0 "$qpid" 2>/dev/null || break
    sleep 1
done
kill "$qpid" 2>/dev/null
wait "$qpid" 2>/dev/null

echo "-- selftest output"
grep -a "SELFTEST" "$SER" | tr -d '\r'

fails=0
fail() { echo "FAIL: $1"; fails=$((fails+1)); }

grep -aq "SELFTEST SUMMARY" "$SER" || fail "no SELFTEST SUMMARY (kernel did not reach the tests)"
grep -aq "SELFTEST FAIL"    "$SER" && fail "at least one SELFTEST FAIL"
grep -aq "fail=0"           "$SER" || fail "summary is not fail=0"
grep -aqiE "KERNEL PANIC|\[EXC\]" "$SER" && fail "panic / unexpected exception in log"
grep -aq "YAFS DEV: 32-block round-trip OK" "$SER" || fail "ATA block round-trip did not pass"

pass_line=$(grep -a "SELFTEST SUMMARY" "$SER" | tail -1 | tr -d '\r')
echo "-- $pass_line"

if [ "$fails" -eq 0 ]; then
    echo "RESULT: PASS"
    exit 0
fi
echo "RESULT: FAIL ($fails checks)"
exit 1
