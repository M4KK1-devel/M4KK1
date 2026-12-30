#!/usr/bin/env bash
# M4KK1 4P1 - tools/testing/weekly_runner.sh
# Quote-safe WSL entrypoint for scheduled optimization runs (Windows PS 5.1 -> WSL).
set -e

cd /mnt/f/M4KK1
CMD="${1:-preflight}"

case "$CMD" in
    preflight)
        echo "DATE=$(date '+%Y-%m-%d %H:%M %Z')"
        echo "BRANCH=$(git branch --show-current)"
        bash tools/testing/host/check_file_sizes.sh
        make check-arch
        ls -lh output/*.iso 2>/dev/null || echo "NO_ISO"
        ;;
    gates)
        bash tools/testing/host/check_file_sizes.sh
        make check-arch
        ;;
    update-baseline)
        bash tools/testing/host/check_file_sizes.sh --update-baseline
        ;;
    test)
        make test
        ;;
    selftest)
        make test-selftest
        ;;
    persist)
        make test-persist
        ;;
    amd64)
        make test-amd64
        ;;
    iso)
        rm -f output/*-full-test.iso
        make iso
        ;;
    fps)
        python3 tools/build/verify_fps.py
        ;;
    *)
        echo "Usage: $0 {preflight|gates|update-baseline|test|selftest|persist|amd64|iso|fps}" >&2
        exit 2
        ;;
esac
