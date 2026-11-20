#!/bin/bash
# M4KK1 4P1 - build_iso.sh
# Description: LEGACY compatibility wrapper.  Delegates to the real build.
#
# Copyright (c) 2026 Yaku Makki
# SPDX-License-Identifier: 4P1-Custom
#
# This script used to implement an independent multi-stage ISO pipeline
# (genisoimage + sys/boot/bootcamp + *.kernel + build/sysroot).  That
# pipeline is obsolete: it referenced files and directories that no
# longer exist and could not produce a working image.
#
# The single source of truth is now tools/build/build_krn.sh, which
# builds the kernel, the userspace ELFs (including Copland/Sprach/PCC)
# and the GRUB ISO in one pass.  This wrapper exists so that any old
# invocation of scripts/build_iso.sh keeps working, but it does exactly
# what build_krn.sh does.
#
# Prefer:  make iso          (or: bash tools/build/build_krn.sh)

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(dirname "$SCRIPT_DIR")"

echo "[build_iso.sh] LEGACY wrapper -> tools/build/build_krn.sh"
exec bash "$PROJECT_ROOT/tools/build/build_krn.sh" "$@"
