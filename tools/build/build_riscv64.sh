#!/usr/bin/env bash
#
# build_riscv64.sh — E4 backend: build the RISC-V 64 QEMU virt kernel + U-mode userland.
#
#   tools/build/build_riscv64.sh                 # -> output/*-riscv64.krn
#   tools/build/build_riscv64.sh --output out    # alternate output dir
#
# Requires a RISC-V 64 cross-toolchain:
#   riscv64-linux-gnu-gcc + riscv64-linux-gnu-ld (or riscv64-unknown-elf-gcc / clang+ld.lld).
#
# SPDX-License-Identifier: 4P1-Custom

set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"

OUTPUT_DIR="output"
while [ $# -gt 0 ]; do
    case "$1" in
        --output) OUTPUT_DIR="$2"; shift 2 ;;
        -h|--help) sed -n '2,12p' "$0"; exit 0 ;;
        *) echo "build_riscv64: unknown argument: $1" >&2; exit 2 ;;
    esac
done

CC=""
LD=""
for prefix in riscv64-linux-gnu riscv64-unknown-elf riscv64-elf; do
    if command -v "${prefix}-gcc" >/dev/null 2>&1 && command -v "${prefix}-ld" >/dev/null 2>&1; then
        CC="${prefix}-gcc"
        LD="${prefix}-ld"
        break
    fi
done
if [ -z "$CC" ] && command -v clang >/dev/null 2>&1 && command -v ld.lld >/dev/null 2>&1; then
    CC="clang --target=riscv64-unknown-elf"
    LD="ld.lld"
fi
if [ -z "$CC" ]; then
    echo "build_riscv64: MISSING cross-toolchain (install riscv64-linux-gnu-gcc or riscv64-unknown-elf-gcc or clang+lld)" >&2
    exit 1
fi

ARCH_DIR="sys/src/arch/riscv64"
OBJ="build_objs/riscv64"
mkdir -p "$OBJ" "$OUTPUT_DIR"

MAJOR=0; MINOR=0; PATCH=1; BUILD=0; CLASSIFIER=""
if [ -f VERSION ]; then
    MAJOR=$(grep '^MAJOR=' VERSION | cut -d= -f2 | tr -d '\r')
    MINOR=$(grep '^MINOR=' VERSION | cut -d= -f2 | tr -d '\r')
    PATCH=$(grep '^PATCH=' VERSION | cut -d= -f2 | tr -d '\r')
    BUILD=$(grep '^BUILD=' VERSION | cut -d= -f2 | tr -d '\r')
    CLASSIFIER=$(grep '^CLASSIFIER=' VERSION | cut -d= -f2 | tr -d '\r')
fi
BASE="m4kk1_${MAJOR}.${MINOR}.${PATCH}_build${BUILD}${CLASSIFIER:+-$CLASSIFIER}-riscv64"

KCFLAGS="-std=gnu11 -O2 -g -Wall -Wextra -ffreestanding -nostdlib -nostdinc \
-march=rv64imac_zicsr_zifencei -mabi=lp64 -mcmodel=medany \
-fno-pic -fno-pie -fno-stack-protector -fno-builtin"
UCFLAGS="-std=gnu11 -O2 -g -Wall -Wextra -ffreestanding -nostdlib -nostdinc \
-march=rv64imac -mabi=lp64 -fPIE -fno-stack-protector -fno-builtin"
UPICFLAGS="-std=gnu11 -O2 -g -Wall -Wextra -ffreestanding -nostdlib -nostdinc \
-march=rv64imac -mabi=lp64 -fPIC -fno-stack-protector -fno-builtin"

echo "=== [riscv64] building U-mode ELF64 userland + initrd64.tar (CC=$CC) ==="
INITRD_DIR="$OBJ/initrd64"
rm -rf "$INITRD_DIR"
mkdir -p "$INITRD_DIR/bin" "$INITRD_DIR/lib" "$INITRD_DIR/etc"

$CC $UCFLAGS -c "usr/src/user64/hello64.c" -o "$OBJ/hello64.o"
$LD -pie -nostdlib -z max-page-size=0x1000 -e _start -o "$INITRD_DIR/bin/hello64" "$OBJ/hello64.o"

$CC $UCFLAGS -c "usr/src/user64/sh64.c" -o "$OBJ/sh64.o"
$LD -pie -nostdlib -z max-page-size=0x1000 -e _start -o "$INITRD_DIR/bin/sh64" "$OBJ/sh64.o"

$CC $UPICFLAGS -c "usr/src/user64/libmath64.c" -o "$OBJ/libmath64.o"
$LD -shared --hash-style=sysv -nostdlib -z max-page-size=0x1000 -o "$INITRD_DIR/lib/libmath64.lf" "$OBJ/libmath64.o"

printf 'M4KK1 4P1 RISC-V 64 Userspace Ready\n' > "$INITRD_DIR/etc/motd"
cat > "$INITRD_DIR/etc/rc64.4sh" <<'EOF'
echo [SH64] rc64.4sh starting
uname
ls
cat /etc/motd
run /bin/hello64
cat /tmp/hello64.txt
dltest /lib/libmath64.lf
EOF

tar --format=ustar -cf "$OBJ/initrd64.tar" -C "$INITRD_DIR" bin lib etc
xxd -i "$OBJ/initrd64.tar" | sed 's/build_objs_riscv64_initrd64_tar/initrd64_tar/g' > "$OBJ/initrd64_tar.c"
$CC $KCFLAGS -c "$OBJ/initrd64_tar.c" -o "$OBJ/initrd64_tar.o"

echo "=== [riscv64] assembling boot/trap & compiling kernel ==="
$CC $KCFLAGS -c "$ARCH_DIR/boot.S" -o "$OBJ/boot.o"
$CC $KCFLAGS -c "$ARCH_DIR/trap.S" -o "$OBJ/trap.o"
$CC $KCFLAGS -c "$ARCH_DIR/kmain_riscv64.c" -o "$OBJ/kmain_riscv64.o"

echo "=== [riscv64] linking ==="
$LD -nostdlib -z max-page-size=0x1000 -T "$ARCH_DIR/linker_riscv64.ld" \
    -o "$OUTPUT_DIR/$BASE.krn" \
    "$OBJ/boot.o" "$OBJ/trap.o" "$OBJ/kmain_riscv64.o" "$OBJ/initrd64_tar.o"

echo "=== [riscv64] kernel: $OUTPUT_DIR/$BASE.krn ($(stat -c%s "$OUTPUT_DIR/$BASE.krn") bytes) ==="
