#!/usr/bin/env bash
#
# build_amd64.sh — S4 backend: build the x86-64 (long mode) kernel.
#
#   tools/build/build_amd64.sh                 # -> output/*-amd64.{krn,iso}
#   tools/build/build_amd64.sh --output out    # alternate output dir
#
# This is a separate pipeline from build_krn.sh on purpose: the amd64
# kernel is a different ABI, a different linker script and does not
# link the 32-bit userland.  Keeping them apart means an amd64 break
# cannot take down the shipping i386 product.
#
# Requires: nasm, gcc (x86_64), ld, grub-mkrescue, xorriso.
#
# SPDX-License-Identifier: 4P1-Custom

set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"

OUTPUT_DIR="output"
while [ $# -gt 0 ]; do
    case "$1" in
        --output) OUTPUT_DIR="$2"; shift 2 ;;
        -h|--help) sed -n '2,14p' "$0"; exit 0 ;;
        *) echo "build_amd64: unknown argument: $1" >&2; exit 2 ;;
    esac
done

ARCH_DIR="sys/src/arch/amd64"
OBJ="build_objs/amd64"
mkdir -p "$OBJ" "$OUTPUT_DIR" "$OBJ/iso/boot/grub"

command -v nasm   >/dev/null || { echo "build_amd64: nasm missing" >&2; exit 1; }
command -v gcc    >/dev/null || { echo "build_amd64: gcc missing" >&2; exit 1; }
command -v grub-mkrescue >/dev/null || { echo "build_amd64: grub-mkrescue missing" >&2; exit 1; }

# ── version ──
MAJOR=0; MINOR=0; PATCH=1; BUILD=0; CLASSIFIER=""
if [ -f VERSION ]; then
    MAJOR=$(grep '^MAJOR='      VERSION | cut -d= -f2 | tr -d '\r')
    MINOR=$(grep '^MINOR='      VERSION | cut -d= -f2 | tr -d '\r')
    PATCH=$(grep '^PATCH='      VERSION | cut -d= -f2 | tr -d '\r')
    BUILD=$(grep '^BUILD='      VERSION | cut -d= -f2 | tr -d '\r')
    CLASSIFIER=$(grep '^CLASSIFIER=' VERSION | cut -d= -f2 | tr -d '\r')
fi
MAJOR=${MAJOR:-0}; MINOR=${MINOR:-0}; PATCH=${PATCH:-1}
BUILD=${BUILD:-0}
if [ -n "${CLASSIFIER:-}" ]; then
    BASE="m4kk1_${MAJOR}.${MINOR}.${PATCH}_build${BUILD}-${CLASSIFIER}-amd64"
else
    BASE="m4kk1_${MAJOR}.${MINOR}.${PATCH}_build${BUILD}-amd64"
fi

CFLAGS="-std=gnu11 -O2 -g -Wall -Wextra -Wno-unused-parameter \
-ffreestanding -nostdlib -nostdinc -fno-pic -fno-pie -fno-stack-protector \
-fno-builtin -mno-red-zone -mcmodel=kernel -m64 \
-mno-sse -mno-sse2 -mno-mmx -mgeneral-regs-only"
ASFLAGS="-f elf64"

echo "=== [amd64] assembling boot/isr ==="
nasm $ASFLAGS "$ARCH_DIR/boot.asm" -o "$OBJ/boot.o"
nasm $ASFLAGS "$ARCH_DIR/isr.asm"  -o "$OBJ/isr.o"

echo "=== [amd64] compiling kernel ==="
gcc $CFLAGS -c "$ARCH_DIR/kmain64.c" -o "$OBJ/kmain64.o"

echo "=== [amd64] linking ==="
ld -m elf_x86_64 -nostdlib -z max-page-size=0x1000 \
   -T "$ARCH_DIR/linker64.ld" \
   -o "$OUTPUT_DIR/$BASE.krn" \
   "$OBJ/boot.o" "$OBJ/isr.o" "$OBJ/kmain64.o"

echo "=== [amd64] building ISO ==="
cp "$OUTPUT_DIR/$BASE.krn" "$OBJ/iso/boot/m4kk1.krn"
cat > "$OBJ/iso/boot/grub/grub.cfg" <<'EOF'
set timeout=0
set default=0
serial --unit=0 --speed=115200
terminal_input serial
terminal_output serial

menuentry "M4KK1 amd64 (long mode)" {
    multiboot /boot/m4kk1.krn
    boot
}
EOF

grub-mkrescue -o "$OUTPUT_DIR/$BASE.iso" "$OBJ/iso" \
    >/dev/null 2>&1 || {
        echo "build_amd64: grub-mkrescue failed" >&2
        exit 1
    }

echo "=== [amd64] kernel: $OUTPUT_DIR/$BASE.krn ($(stat -c%s "$OUTPUT_DIR/$BASE.krn") bytes) ==="
echo "=== [amd64] ISO:    $OUTPUT_DIR/$BASE.iso ($(stat -c%s "$OUTPUT_DIR/$BASE.iso") bytes) ==="
