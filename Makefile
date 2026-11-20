# M4KK1 4P1 - Makefile
# Description: Top-level build front-end for M4KK1.
#
# Copyright (c) 2026 Yaku Makki
# SPDX-License-Identifier: 4P1-Custom
#
# IMPORTANT: The single source of truth for building M4KK1 is
#   tools/build/build_krn.sh
# This Makefile is a thin front-end that delegates to it.  The historical
# multi-arch make tree (tools/build/Makefile -> sys/src/Makefile ->
# arch/*/Makefile) is retained only for reference; it is NOT a working
# build path (see tools/build/Makefile header).
#
# Only the i386 target is real.  arch/{arm,arm64,powerpc,riscv,x86_64}
# are placeholders (see `make list-arch`).

# Default / advertised architectures.  See `make list-arch` for the
# implemented-vs-placeholder breakdown.
DEFAULT_ARCH := i386
SUPPORTED_ARCHES := i386 x86_64 x86 arm arm64 powerpc riscv

# Extra args forwarded to build_krn.sh, e.g.
#   make iso ISO_MODE_ARGS=--cmd-only
ISO_MODE_ARGS ?=

# Export variables
export

# Include common build variables / implicit rules (no terminal targets;
# see the header of scripts/Makefile.include).
include scripts/Makefile.include

# Default target: show help
.PHONY: all
all: help

# Help target
.PHONY: help
help:
	@echo "========================================"
	@echo "M4KK1 Build System (i386)"
	@echo "========================================"
	@echo ""
	@echo "Quick build commands:"
	@echo "  make iso                        - Build full desktop ISO (default)"
	@echo "  make iso ISO_MODE_ARGS=--cmd-only   - Serial command-line ISO"
	@echo "  make iso ISO_MODE_ARGS=--minimal    - Boot smoke-test ISO"
	@echo "  make iso ISO_MODE_ARGS=--recovery   - Recovery ISO (fsck/reset-passwd)"
	@echo "  make kernel                     - Build kernel + userspace (no ISO)"
	@echo "  make test                       - Run regression suite"
	@echo "  make clean                      - Clean build artifacts"
	@echo ""
	@echo "Interactive TUIs:"
	@echo "  make menuconfig                 - Build configuration menu"
	@echo "  make tui-build                  - Build dashboard"
	@echo "  make tui-test                   - Test dashboard"
	@echo ""
	@echo "Info:"
	@echo "  make list-arch                  - Show implemented vs placeholder arches"
	@echo ""
	@echo "NOTE: Only i386 is a real build target.  The OTHER arch/* trees are"
	@echo "      placeholders and do not produce a bootable kernel."
	@echo "========================================"

# List architectures, clearly separating implemented from placeholder.
.PHONY: list-arch
list-arch:
	@echo "Implemented build targets:"
	@echo "  i386        - REAL (tools/build/build_krn.sh, 32-bit protected mode)"
	@echo ""
	@echo "Placeholders (source stubs only, NOT bootable):"
	@echo "  x86_64 x86 arm arm64 powerpc riscv"
	@echo ""

# Architecture targets are retained for compatibility but all map to the
# real i386 build; the other arch trees are stubs.
.PHONY: i386 x86_64 x86 arm arm64 powerpc riscv
i386 x86_64 x86 arm arm64 powerpc riscv:
	@$(MAKE) iso

.PHONY: multarch
multarch:
	@echo "Only i386 is implemented; the other arch trees are placeholders."
	@echo "Nothing to do for 'multarch'. Build i386 with: make iso"
	@exit 1

# Clean target
.PHONY: clean
clean:
	@bash -c 'rm -rf build_objs; rm -f output/*.krn output/*.iso m4sh/*.elf init/init.elf'
	@echo "Cleaned build artifacts."

# ISO image build target — the real entry point.
.PHONY: iso iso-legacy
iso:
	@bash tools/build/build_krn.sh $(ISO_MODE_ARGS)

# Legacy multi-stage ISO script.  Kept for historical reference only; it
# targets an obsolete layout (*.kernel, genisoimage, sys/boot/bootcamp)
# and is NOT supported.  Use `make iso`.
iso-legacy:
	@bash scripts/build_iso.sh

# Kernel-only build (no ISO) — still uses the real script for consistency,
# since kernel and userspace are always built together there.
.PHONY: kernel
kernel:
	@bash tools/build/build_krn.sh $(ISO_MODE_ARGS)

# Test target
.PHONY: test
test:
	@bash tools/testing/test_all.sh

# TUI build configuration menu (ncurses via python curses, bash
# fallback).  Writes build.config, sourced by tools/build/build_krn.sh.
.PHONY: menuconfig
menuconfig:
	@bash ./menuconfig

# ncurses build dashboard (C): runs build_krn.sh with a live log
# pane, stage progress bar and hotkeys.  Build the host tool first
# (gcc -lncurses), falls back to the python port when missing.
.PHONY: tui-build tui-buildc
tui-build:
	@if [ -x tools/build/tui_buildc ]; then \
		tools/build/tui_buildc $(MODE_ARG); \
	else \
		python3 tools/build/tui_build.py $(MODE_ARG); \
	fi

tui-buildc: tools/build/tui_buildc

tools/build/tui_buildc: tools/build/tui_build.c
	gcc -Wall -Wextra -O2 $< -o $@ -lncurses

# C ncurses menuconfig (preferred frontend of ./menuconfig)
.PHONY: menuconfigc
menuconfigc: tools/build/tui_menuconfigc

tools/build/tui_menuconfigc: tools/build/tui_menuconfig.c
	gcc -Wall -Wextra -O2 $< -o $@ -lncurses

# ncurses test dashboard (C preferred, python fallback): runs
# tools/testing/test_all.sh with live PASS/FAIL tally + s-save report.
.PHONY: tui-test tui-testc
tui-test:
	@if [ -x tools/testing/tui_testc ]; then \
		tools/testing/tui_testc; \
	else \
		python3 tools/testing/tui_test.py; \
	fi

tui-testc: tools/testing/tui_testc

tools/testing/tui_testc: tools/testing/tui_test.c
	gcc -Wall -Wextra -O2 $< -o $@ -lncurses

# Compiler target — M4KK1's self-hosted compiler is PCC
# (usr/src/tools/pcc), built by build_krn.sh and installed as /bin/pcc
# and /bin/cc.  The old usr/opt/langcc and usr/bin/MLang trees do not
# exist in this repository.
.PHONY: compilers
compilers:
	@echo "M4KK1 self-hosted compiler is PCC (/bin/pcc, /bin/cc)."
	@echo "It is built as part of: make iso   (installed into usr/bin/pcc)."
	@bash tools/build/build_krn.sh --full

# Install target — there is no disk-install path yet.  Do not pretend.
.PHONY: install
install:
	@echo "M4KK1 has no disk-install path yet (scripts/install.sh is a stub)."
	@echo "Build a bootable ISO instead:"
	@echo "  make iso"
	@echo "Then run it:"
	@echo "  qemu-system-i386 -cdrom output/m4kk1_*.iso -m 512 -serial stdio"
	@exit 1
