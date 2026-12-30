#!/usr/bin/env bash
#
# check_file_sizes.sh — prevent new single-file .c monoliths in userspace apps.
#
# Policy:
#   - Every NEW .c file under usr/src/cmd/ and usr/src/sprach/ must stay <= MAX_LINES
#     (default: 800 lines). Split larger apps into usr/src/cmd/<app>/{main.c,...}
#     (automatically compiled by build_user_app() in tools/build/build_krn.sh)
#     or usr/src/sprach/sp_*.c.
#   - Legacy files currently above MAX_LINES are frozen in
#     tools/testing/host/file_size_baseline.txt; they may shrink, never grow.
#
# Usage:
#   tools/testing/host/check_file_sizes.sh                   # check (CI gate)
#   tools/testing/host/check_file_sizes.sh --list            # list files > MAX_LINES
#   tools/testing/host/check_file_sizes.sh --update-baseline # refresh baseline
#
# SPDX-License-Identifier: 4P1-Custom

set -u

ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
BASELINE="$ROOT/tools/testing/host/file_size_baseline.txt"
MAX_LINES="${MAX_LINES:-800}"
MODE="${1:-check}"

cd "$ROOT" || exit 2

scan() {
    find usr/src/cmd usr/src/sprach -type f -name '*.c' 2>/dev/null | sort | while IFS= read -r f; do
        rel="${f#./}"
        n=$(wc -l < "$rel")
        if [ "$n" -gt "$MAX_LINES" ]; then
            printf '%s\t%s\n' "$rel" "$n"
        fi
    done
}

CURRENT="$(scan)"

case "$MODE" in
    --list)
        echo "Files over $MAX_LINES lines:"
        echo "$CURRENT" | awk -F'\t' 'NF==2 {printf "  %5d  %s\n", $2, $1}' | sort -rn
        exit 0
        ;;
    --update-baseline)
        {
            echo "# Userspace .c file-size baseline (limit: $MAX_LINES lines)"
            echo "# Regenerate after splitting files: tools/testing/host/check_file_sizes.sh --update-baseline"
            echo "$CURRENT" | awk -F'\t' 'NF==2 {printf "%s\t%s\n", $1, $2}'
        } > "$BASELINE"
        echo "baseline written: $BASELINE ($(grep -cv '^#' "$BASELINE") files over $MAX_LINES lines)"
        exit 0
        ;;
    check) ;;
    *)
        echo "usage: $0 [--list|--update-baseline]" >&2
        exit 2
        ;;
esac

if [ ! -f "$BASELINE" ]; then
    echo "FAIL: baseline missing ($BASELINE)" >&2
    exit 1
fi

FAIL=0
while IFS=$'\t' read -r f n; do
    [ -z "$f" ] && continue
    base=$(awk -v k="$f" -F'\t' '$1==k {print $2}' "$BASELINE")
    if [ -z "$base" ]; then
        echo "FAIL: new monolith $f ($n lines > limit $MAX_LINES)" >&2
        FAIL=1
    elif [ "$n" -gt "$base" ]; then
        echo "FAIL: $f grew from $base to $n lines (limit $MAX_LINES)" >&2
        FAIL=1
    fi
done <<< "$CURRENT"

if [ "$FAIL" -ne 0 ]; then
    echo "FILE SIZE GATE: FAIL — split oversized .c files into modular directory TUs" >&2
    exit 1
fi

COUNT=$(echo "$CURRENT" | grep -c . || true)
echo "FILE SIZE GATE: OK — no new/growing monoliths ($COUNT legacy files > $MAX_LINES lines)"
exit 0
