#!/bin/bash
# M4KK1 4P1 - mkdisk.sh
# Description: Create a raw ATA disk image with an MBR partition table.
#
# The kernel's ATA PIO driver mounts the first usable partition as the
# YAFS backing store, so this image is what makes "files survive a
# reboot" testable:
#
#   tools/build/mkdisk.sh --force
#   qemu-system-i386 -cdrom output/*.iso \
#       -drive file=output/m4kk1-disk.img,format=raw,if=ide,index=0
#
#   tools/build/mkdisk.sh --size-mb 128 --out /tmp/d.img --force
#
# Copyright (c) 2026 Yaku Makki
# SPDX-License-Identifier: 4P1-Custom

set -e

cd "$(dirname "$0")/../.."

DISK="output/m4kk1-disk.img"
SIZE_MB=64
FORCE=0

while [ $# -gt 0 ]; do
    case "$1" in
        --size-mb) SIZE_MB="$2"; shift 2 ;;
        --out)     DISK="$2"; shift 2 ;;
        --force)   FORCE=1; shift ;;
        -h|--help) sed -n '2,16p' "$0"; exit 0 ;;
        *) echo "mkdisk: unknown argument: $1" >&2; exit 2 ;;
    esac
done

mkdir -p "$(dirname "$DISK")"

if [ -f "$DISK" ] && [ "$FORCE" -ne 1 ]; then
    echo "mkdisk: refusing to erase existing $DISK (use --force)" >&2
    exit 1
fi

echo "=== Creating ${SIZE_MB}MB raw disk image: ${DISK} ==="
python3 - "$DISK" "$SIZE_MB" << 'PYEOF'
import sys, struct

disk = sys.argv[1]
size_mb = int(sys.argv[2])
total_sectors = size_mb * 1024 * 1024 // 512

# Partition 1: 1 MiB aligned, spans the rest of the disk (LBA28-safe).
part_start = 2048
part_count = total_sectors - part_start
if part_count <= 64:
    sys.exit("mkdisk: image too small for a filesystem")

mbr = bytearray(512)
mbr[0:8] = b'M4KK1MBR'            # visible marker for /dev/hda reads

e = 446
mbr[e + 0] = 0x00                 # status (non-bootable)
mbr[e + 1] = 0x00                 # CHS start
mbr[e + 2] = 0x00
mbr[e + 3] = 0x00
mbr[e + 4] = 0x83                 # type: Linux data (kernel accepts any)
mbr[e + 5] = 0xFE                 # CHS end (LBA-only)
mbr[e + 6] = 0xFF
mbr[e + 7] = 0xFF
struct.pack_into('<I', mbr, e + 8, part_start)
struct.pack_into('<I', mbr, e + 12, part_count)
mbr[510] = 0x55
mbr[511] = 0xAA

with open(disk, 'wb') as f:
    f.truncate(total_sectors * 512)   # sparse; no 64MB buffer in RAM
    f.seek(0)
    f.write(mbr)

print("  total_sectors=%d  part1: lba=%d count=%d (type=0x83)"
      % (total_sectors, part_start, part_count))
PYEOF
echo "   image created: $(stat -c%s "$DISK") bytes"
