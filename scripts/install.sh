#!/bin/bash
# M4KK1 4P1 - install.sh
# Description: Disk-installation is not implemented.
#
# Copyright (c) 2026 Yaku Makki
# SPDX-License-Identifier: 4P1-Custom
#
# This script previously claimed to install M4KK1 to a block device but
# did not: install_kernel() only searched for non-existent *.kernel files
# and printed "completed", install_system() was an empty echo, and the
# whole flow depended on the obsolete sys/boot/bootcamp bootloader and a
# `*.kernel` artifact that the current build never produces.  It also
# performed a raw `dd` to a user-supplied device with no verification.
#
# Rather than ship a dangerous no-op, this script now fails loudly and
# points at the supported path: build a bootable ISO and run it.

set -e

cat >&2 <<'EOF'
========================================================================
M4KK1 disk installation is NOT implemented.

There is no partition layout, no filesystem population step, and no
bootloader installer for real hardware yet.  Do not run the old `dd`
flow: it could overwrite the wrong disk.

Supported path — build and boot a live ISO instead:

    make iso                                   # full desktop
    make iso ISO_MODE_ARGS=--cmd-only          # serial shell
    qemu-system-i386 -cdrom output/m4kk1_*.iso -m 512 -serial stdio

Or:  ./scripts/quickrun.sh
========================================================================
EOF

exit 1
