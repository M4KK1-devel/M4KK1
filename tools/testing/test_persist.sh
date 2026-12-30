#!/usr/bin/env bash
#
# test_persist.sh — prove the root filesystem survives a reboot.
#
#   tools/testing/test_persist.sh [iso]
#
# Fresh disk -> boot 1 writes /persist.seq and provisions /bin ->
# boot 2 must mount the EXISTING tree and read the counter back.
# This is the S6 acceptance test for "真实硬盘".
#
# Asserts:
#   boot1: SELFTEST PERSIST boot=1 (disk), summary fail=0
#   boot2: "Existing YAFS found", SELFTEST PERSIST boot=2 (disk),
#          summary fail=0, no panic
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
    BUILD_LOG="$(mktemp /tmp/m4k-persist-build.XXXXXX.log)"
    bash tools/build/build_krn.sh --full-test >"$BUILD_LOG" 2>&1 || {
        echo "BUILD FAILED (see $BUILD_LOG)"; tail -n 30 "$BUILD_LOG"; exit 1; }
    rm -f "$BUILD_LOG"
    ISO="$(ls -t output/*full-test*.iso | head -1)"
fi

QEMU="$(command -v qemu-system-i386 || command -v qemu-system-x86_64 || true)"
[ -z "$QEMU" ] && { echo "SKIP: qemu-system-i386 not installed"; exit 0; }

WORK="$(mktemp -d)"
DISK="$WORK/disk.img"
trap 'rm -rf "$WORK"' EXIT

bash tools/build/mkdisk.sh --force --out "$DISK" >/dev/null || exit 1

# One boot. Returns the serial log path. The kernel idles forever after the
# self-test summary, so poll the log and stop the VM once the summary has
# landed (with a short grace period so the last ATA flush completes).
boot() {
    local n="$1"
    local out="$WORK/serial$n.log"
    echo "-- boot $n" >&2
    timeout 240 "$QEMU" -boot d -cdrom "$ISO" -m 2048 -display none \
        -drive file="$DISK",format=raw,if=ide,index=0 \
        -serial file:"$out" -monitor none -no-reboot >/dev/null 2>&1 &
    local qpid=$! i
    for i in $(seq 1 240); do
        if grep -aq "SELFTEST SUMMARY" "$out" 2>/dev/null; then sleep 2; break; fi
        kill -0 "$qpid" 2>/dev/null || break
        sleep 1
    done
    kill "$qpid" 2>/dev/null
    wait "$qpid" 2>/dev/null
    echo "$out"
}

S1="$(boot 1)"
S2="$(boot 2)"

fails=0
chk() { if eval "$2"; then echo "OK   $1"; else echo "FAIL $1"; fails=$((fails+1)); fi; }

chk "boot1 counted first boot"      "grep -aq 'PERSIST boot=1 (disk)' '$S1'"
chk "boot1 selftest clean"          "grep -aq 'SELFTEST SUMMARY pass=[0-9]* fail=0' '$S1'"
chk "boot2 mounts existing YAFS"    "grep -aq 'Existing YAFS found' '$S2'"
chk "boot2 counter incremented"     "grep -aq 'PERSIST boot=2 (disk)' '$S2'"
chk "boot2 selftest clean"          "grep -aq 'SELFTEST SUMMARY pass=[0-9]* fail=0' '$S2'"
chk "no panic in either boot"       "! grep -aqiE 'KERNEL PANIC|\[EXC\]' '$S1' && ! grep -aqiE 'KERNEL PANIC|\[EXC\]' '$S2'"

echo "-- boot1 summary: $(grep -a 'SELFTEST SUMMARY' "$S1" | tail -1 | tr -d '\r')"
echo "-- boot2 summary: $(grep -a 'SELFTEST SUMMARY' "$S2" | tail -1 | tr -d '\r')"

if [ "$fails" -eq 0 ]; then
    echo "RESULT: PASS"
    exit 0
fi
echo "RESULT: FAIL ($fails checks)"
exit 1
