#!/usr/bin/env bash
#
# check_arch_purity.sh — keep machine-specific code out of the core layers.
#
# Why this exists
#   M4KK1's core (kernel/fs/mm/net/lib) is supposed to be architecture
#   independent.  Today it is not: raw `inb/outb/cli/sti/lgdt/lidt` and inline
#   assembly are scattered through syscall.c, process.c, shell.c and friends.
#   That is survivable while i386 is the only backend, but it is exactly what
#   makes a second backend (amd64 / aarch64 / riscv) a rewrite instead of a
#   port.  This gate freezes the current debt and rejects new debt.
#
# Policy
#   - Hardware layers MAY use raw instructions:
#       sys/src/arch/**            (the backend itself)
#       sys/src/kernel/drivers/**  (ATA, PCI, PS/2, ...)
#       sys/src/drivers/**         (console, keyboard, mouse)
#       sys/src/kernel/video/**    (VESA/VBE)
#       sys/src/net/e1000.c        (MMIO-mapped NIC driver)
#   - Everything else must call a HAL wrapper.  Since the HAL does not exist
#     yet, the existing occurrences are recorded in
#     tools/testing/host/arch_purity_baseline.txt and tolerated.  Any NEW
#     occurrence — or any file whose count grows — fails the build.
#
# Usage
#   tools/testing/host/check_arch_purity.sh          # verify (CI gate)
#   tools/testing/host/check_arch_purity.sh --list   # show every hit
#   tools/testing/host/check_arch_purity.sh --update-baseline
#
# Exit: 0 = clean/no regression, 1 = new violation, 2 = bad invocation.

set -u

ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
BASELINE="$ROOT/tools/testing/host/arch_purity_baseline.txt"
MODE="${1:-check}"

# Raw privileged / ISA-specific constructs.
PATTERN='__asm__|asm[[:space:]]+volatile|asm[[:space:]]*\(|\binb[[:space:]]*\(|\boutb[[:space:]]*\(|\bcli[[:space:]]*\(|\bsti[[:space:]]*\(|\bhlt[[:space:]]*\(|\brdmsr|\bwrmsr|\blgdt|\blidt|\blcr3'

is_hw_layer() {
    case "$1" in
        sys/src/arch/*)           return 0 ;;
        sys/src/kernel/drivers/*) return 0 ;;
        sys/src/drivers/*)        return 0 ;;
        sys/src/kernel/video/*)   return 0 ;;
        sys/src/net/e1000.c)      return 0 ;;
    esac
    return 1
}

cd "$ROOT" || exit 2

# Collect file -> count for every non-hardware layer .c/.h under sys/src.
scan() {
    find sys/src -type f \( -name '*.c' -o -name '*.h' \) 2>/dev/null | sort | while IFS= read -r f; do
        rel="${f#./}"
        is_hw_layer "$rel" && continue
        n=$(grep -cE "$PATTERN" "$f" 2>/dev/null || true)
        [ "${n:-0}" -gt 0 ] && printf '%s %s\n' "$rel" "$n"
    done
}

CURRENT="$(scan)"

case "$MODE" in
    --list)
        echo "$CURRENT" | while read -r f n; do
            [ -z "$f" ] && continue
            echo "── $f ($n)"
            grep -nE "$PATTERN" "$f" | sed 's/^/   /'
        done
        exit 0
        ;;
    --update-baseline)
        {
            echo "# arch purity baseline — generated $(date -u +%Y-%m-%dT%H:%M:%SZ)"
            echo "# file<TAB>count of raw x86 constructs in non-hardware layers."
            echo "# Regenerate: tools/testing/host/check_arch_purity.sh --update-baseline"
            echo "# This list is technical debt to be paid down by the HAL work,"
            echo "# not a licence to add more."
            echo "$CURRENT" | awk 'NF==2 {printf "%s\t%s\n", $1, $2}'
        } > "$BASELINE"
        echo "baseline written: $BASELINE ($(grep -cv '^#' "$BASELINE") files)"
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
    echo "      run: $0 --update-baseline" >&2
    exit 1
fi

TMP_NEW="$(mktemp)"; TMP_FIXED="$(mktemp)"
trap 'rm -f "$TMP_NEW" "$TMP_FIXED"' EXIT

# New files, or files whose count grew.
echo "$CURRENT" | while read -r f n; do
    [ -z "$f" ] && continue
    base=$(awk -v k="$f" -F'\t' '$1==k {print $2}' "$BASELINE")
    base="${base:-0}"
    if [ "$n" -gt "$base" ]; then
        printf '%s\t%s\t(base %s)\n' "$f" "$n" "$base"
    fi
done > "$TMP_NEW"

# Files that improved — report so the baseline can be ratcheted down.
awk -F'\t' '!/^#/ && NF==2 {print $1"\t"$2}' "$BASELINE" | while IFS=$'\t' read -r f base; do
    cur=$(echo "$CURRENT" | awk -v k="$f" '$1==k {print $2}')
    cur="${cur:-0}"
    [ "$cur" -lt "$base" ] && printf '%s\t%s\t(now %s)\n' "$f" "$base" "$cur"
done > "$TMP_FIXED"

TOTAL=$(echo "$CURRENT" | awk '{s+=$2} END {print s+0}')
FILES=$(echo "$CURRENT" | awk 'NF==2 {c++} END {print c+0}')

if [ -s "$TMP_NEW" ]; then
    echo "ARCH PURITY: FAIL — new raw x86 constructs in arch-independent layers:"
    sed 's/^/   /' "$TMP_NEW"
    echo ""
    echo "   Fix: add a HAL wrapper under sys/src/arch/<arch>/ (or sys/src/include/machdep.h)"
    echo "        and call that instead. See arch/README.md."
    exit 1
fi

if [ -s "$TMP_FIXED" ]; then
    echo "ARCH PURITY: OK (debt decreased — ratchet the baseline down)"
    sed 's/^/   improved: /' "$TMP_FIXED"
fi

echo "ARCH PURITY: OK — no new violations (baseline debt: $TOTAL hits in $FILES files)"
exit 0
