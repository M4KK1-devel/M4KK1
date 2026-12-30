#!/bin/bash
# M4KK1 4P1 - scripts/install.sh
# Description: Real QEMU / ATA disk image installer workflow for M4KK1 OS.
#              Provisions a partitioned raw ATA disk image via tools/build/mkdisk.sh
#              and boots the M4KK1 ISO attached to that persistent ATA YAFS drive
#              so the in-OS Stacks installer (/bin/stacks) can install users,
#              configs, and packages persistently across reboots.
#
# Copyright (c) 2026 Yaku Makki
# SPDX-License-Identifier: 4P1-Custom

set -e

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT_DIR"

DISK="output/m4kk1-disk.img"
ISO=""
SIZE_MB=64
MEM_MB=2048
FORCE=0
HEADLESS=0
PREPARE_ONLY=0
BOOT_INSTALLED=0
VNC_DISP=""
SERIAL_LOG=""

usage() {
    cat <<'EOF'
Usage: ./scripts/install.sh [OPTIONS]

Prepare a persistent MBR-partitioned ATA raw disk image (via tools/build/mkdisk.sh)
and boot M4KK1 in QEMU so you can run the Stacks System Installer (/bin/stacks).

Options:
  --iso <path>       Path to M4KK1 ISO (default: newest output/m4kk1_*.iso)
  --disk <path>      Target raw ATA disk image (default: output/m4kk1-disk.img)
  --size-mb <N>      Disk image size in MiB (default: 64)
  --mem <MB>         QEMU memory in MiB (default: 2048; M4KK1 minimum 2048)
  --force            Overwrite existing disk image when creating
  --boot-installed   Skip disk creation and boot an existing installed disk image
  --prepare-only     Create & verify the MBR disk image without launching QEMU
  --headless         Run QEMU with -display none -serial stdio
  --vnc <disp>       Attach QEMU VNC display (e.g. :1)
  --serial-log <f>   Write serial output to file instead of stdio
  -h, --help         Show this help and exit

Examples:
  ./scripts/install.sh --force                  # Create 64MB ATA disk & launch QEMU
  ./scripts/install.sh --size-mb 128 --force    # Create 128MB ATA disk & launch QEMU
  ./scripts/install.sh --boot-installed         # Reboot into installed persistent disk
  ./scripts/install.sh --prepare-only --force   # Provision disk image only (CI/test)
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        --iso)            ISO="$2"; shift 2 ;;
        --disk)           DISK="$2"; shift 2 ;;
        --size-mb)        SIZE_MB="$2"; shift 2 ;;
        --mem)            MEM_MB="$2"; shift 2 ;;
        --force)          FORCE=1; shift ;;
        --boot-installed) BOOT_INSTALLED=1; shift ;;
        --prepare-only)   PREPARE_ONLY=1; shift ;;
        --headless)       HEADLESS=1; shift ;;
        --vnc)            VNC_DISP="$2"; shift 2 ;;
        --serial-log)     SERIAL_LOG="$2"; shift 2 ;;
        -h|--help)        usage; exit 0 ;;
        *)
            echo "install.sh: unknown argument: $1" >&2
            usage >&2
            exit 2
            ;;
    esac
done

# Safety guard: never touch raw host block devices
case "$DISK" in
    /dev/sd*|/dev/hd*|/dev/vd*|/dev/nvme*|/dev/mmcblk*|/dev/disk*)
        echo "install.sh: REFUSING to write to raw host block device '$DISK'." >&2
        echo "Specify a disk image file (e.g. --disk output/m4kk1-disk.img)." >&2
        exit 1
        ;;
esac

if [ ! -x "tools/build/mkdisk.sh" ] && [ ! -f "tools/build/mkdisk.sh" ]; then
    echo "install.sh: missing tools/build/mkdisk.sh" >&2
    exit 1
fi

echo "========================================================================"
echo " M4KK1 4P1 System Installer (Stacks + Persistent ATA YAFS Disk)"
echo "========================================================================"

# Step 1: Provision or verify the raw ATA disk image
if [ "$BOOT_INSTALLED" -eq 1 ]; then
    if [ ! -f "$DISK" ]; then
        echo "install.sh: --boot-installed specified, but '$DISK' does not exist." >&2
        exit 1
    fi
    echo "[1/3] Using existing persistent ATA disk image: $DISK"
else
    if [ -f "$DISK" ] && [ "$FORCE" -ne 1 ]; then
        echo "[1/3] Reusing existing ATA disk image: $DISK (pass --force to recreate)"
    else
        echo "[1/3] Provisioning ${SIZE_MB}MB MBR ATA disk image via tools/build/mkdisk.sh..."
        MKDISK_ARGS=(--size-mb "$SIZE_MB" --out "$DISK")
        if [ "$FORCE" -eq 1 ]; then
            MKDISK_ARGS+=(--force)
        fi
        bash tools/build/mkdisk.sh "${MKDISK_ARGS[@]}"
    fi
fi

# Verify MBR signature (0x55AA at bytes 510..511)
python3 - "$DISK" <<'PYEOF'
import sys
disk = sys.argv[1]
with open(disk, "rb") as f:
    mbr = f.read(512)
if len(mbr) < 512 or mbr[510] != 0x55 or mbr[511] != 0xAA:
    sys.exit(f"install.sh: invalid MBR signature in {disk}")
marker = mbr[0:8].decode("ascii", errors="replace")
print(f"      MBR verified: signature=0x55AA marker={marker!r}")
PYEOF

if [ "$PREPARE_ONLY" -eq 1 ]; then
    echo "[2/3] --prepare-only set: skipping QEMU launch."
    echo "[3/3] Disk image ready at: $DISK"
    exit 0
fi

# Step 2: Locate bootable ISO
if [ -z "$ISO" ]; then
    ISO="$(ls -t output/m4kk1_*.iso 2>/dev/null | head -1 || true)"
fi
if [ -z "$ISO" ] || [ ! -f "$ISO" ]; then
    echo "install.sh: no M4KK1 ISO found. Build one first:" >&2
    echo "    make iso" >&2
    exit 1
fi
echo "[2/3] Boot ISO: $ISO"

if ! command -v qemu-system-i386 >/dev/null 2>&1; then
    echo "install.sh: qemu-system-i386 not found in PATH." >&2
    echo "Install QEMU >= 7.0, then re-run ./scripts/install.sh" >&2
    exit 1
fi

# Step 3: Launch QEMU with persistent ATA IDE primary drive + e1000 NIC
QEMU_ARGS=(
    -cdrom "$ISO"
    -drive "file=${DISK},format=raw,if=ide,index=0"
    -m "$MEM_MB"
    -vga std
    -nic user,model=e1000
)

if [ "$HEADLESS" -eq 1 ]; then
    QEMU_ARGS+=(-display none)
elif [ -n "$VNC_DISP" ]; then
    QEMU_ARGS+=(-vnc "$VNC_DISP")
fi

if [ -n "$SERIAL_LOG" ]; then
    QEMU_ARGS+=(-serial "file:${SERIAL_LOG}")
else
    QEMU_ARGS+=(-serial stdio)
fi

echo "[3/3] Launching QEMU (${MEM_MB} MiB RAM, ATA IDE disk=$DISK)..."
echo "      Inside the desktop, launch 'Stacks' (/bin/stacks) from Launchpad (Sys+R)"
echo "      to configure Language, Location, Keyboard, Partition, Net, User, and"
echo "      persist /etc/installed.cfg & /etc/passwd.db onto the ATA YAFS disk."
echo "------------------------------------------------------------------------"

exec qemu-system-i386 "${QEMU_ARGS[@]}"
