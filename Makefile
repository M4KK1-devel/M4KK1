# M4KK1 4P1 - Makefile
# Description: Top-level build front-end for M4KK1.
#
# Copyright (c) 2026 Yaku Makki
# SPDX-License-Identifier: 4P1-Custom
#
# IMPORTANT: The single source of truth for building M4KK1 is
#   tools/build/build_krn.sh        (i386, shipping product)
#   tools/build/build_amd64.sh      (amd64 long mode, S4 backend)
# This Makefile is a thin front-end that delegates to them.  The historical
# multi-arch make tree (tools/build/Makefile -> sys/src/Makefile ->
# arch/*/Makefile) is retained only for reference; it is NOT a working
# build path (see tools/build/Makefile header).
#
# Targets (see arch/README.md for test coverage):
#   aarch64 and riscv64 — experimental QEMU virt ports
#   i386   — 32-bit protected mode, full userland, the shipping product
#   amd64  — 64-bit long mode kernel (S4).  Kernel-only: it does NOT link
#            the 32-bit userland (no int 0x4D ABI, no fixed-address ELFs).
# The placeholder arch/{arm,arm64,powerpc,riscv,x86,x86_64} trees were
# deleted in S0 — they were never buildable and only produced misleading
# assembler errors.  See arch/README.md.

# Default / advertised architectures.  See `make list-arch` for the
# implemented-vs-deferred breakdown.
DEFAULT_ARCH := i386
SUPPORTED_ARCHES := i386 amd64 aarch64 riscv64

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
	@echo "  make kernel-amd64               - Build the S4/E3 amd64 long-mode kernel + 64-bit userland ISO"
	@echo "  make kernel-aarch64             - Build the E3 AArch64 QEMU virt kernel + EL0 userland"
	@echo "  make kernel-riscv64             - Build the E4 RISC-V 64 QEMU virt kernel + U-mode userland"
	@echo "  make test                       - Run regression suite"
	@echo "  make test-selftest              - S5/S6 in-kernel white-box assertions"
	@echo "  make test-persist               - S6 reboot persistence (2 boots, 1 disk)"
	@echo "  make test-amd64                 - S4/E3 boot + 64-bit userland assertion for amd64"
	@echo "  make test-aarch64               - E3 QEMU virt boot + EL0 userland assertion for AArch64"
	@echo "  make test-riscv64               - E4 QEMU virt boot + U-mode userland assertion for RISC-V 64"
	@echo "  make check-arch                 - Arch-purity gate (no new raw x86 in common code)"
	@echo "  make clean                      - Clean build artifacts"
	@echo ""
	@echo "Interactive TUIs:"
	@echo "  make menuconfig                 - Build configuration menu"
	@echo "  make tui-build                  - Build dashboard"
	@echo "  make tui-test                   - Test dashboard"
	@echo ""
	@echo "Info:"
	@echo "  make list-arch                  - Show implemented vs deferred arches"
	@echo ""
	@echo "NOTE: i386 is the shipping product; amd64 is the S4 long-mode kernel"
	@echo "      (kernel-only, no 32-bit userland).  AArch64 and RISC-V 64 use"
	@echo "      experimental QEMU virt targets."
	@echo "========================================"

# List architectures, clearly separating implemented from deferred.
.PHONY: list-arch
list-arch:
	@echo "Implemented build targets:"
	@echo "  i386        - REAL (tools/build/build_krn.sh, 32-bit protected mode)"
	@echo "  amd64       - REAL (tools/build/build_amd64.sh, long mode, S4)"
	@echo "                kernel-only: no int 0x4D ABI, no 32-bit userland"
	@echo ""
	@echo "  aarch64     - experimental QEMU virt (kernel-aarch64)"
	@echo "  riscv64     - experimental QEMU virt (kernel-riscv64)"
	@echo ""
	@echo "Removed in S0: the non-buildable placeholder trees arch/{x86,x86_64}"
	@echo "and arch/{arm,arm64,powerpc,riscv}."
	@echo ""

# Architecture targets are retained for compatibility and map to a real
# build; backends that do not exist yet fail loudly instead of silently.
.PHONY: i386 amd64 kernel-amd64 aarch64 kernel-aarch64 riscv64 kernel-riscv64 arm arm64 riscv x86 x86_64 powerpc
i386:
	@$(MAKE) iso

amd64 kernel-amd64:
	@bash tools/build/build_amd64.sh

aarch64 arm64 kernel-aarch64:
	@bash tools/build/build_aarch64.sh

riscv64 riscv kernel-riscv64:
	@bash tools/build/build_riscv64.sh

arm x86 x86_64 powerpc:
	@echo "$@: no backend yet — arch/README.md lists what a port requires." >&2
	@exit 1

.PHONY: multarch
multarch:
	@echo "Implemented: i386 (shipping), amd64 (S4 long-mode kernel)."
	@echo "Experimental: aarch64, riscv64. Use individual targets. See arch/README.md."
	@exit 1

# White-box test entry points.
.PHONY: test-selftest test-persist test-amd64 test-aarch64 test-riscv64 check-arch
test-selftest:
	@bash tools/testing/test_selftest.sh
test-persist:
	@bash tools/testing/test_persist.sh
test-amd64:
	@bash tools/testing/test_amd64.sh
test-aarch64:
	@bash tools/testing/test_aarch64.sh
test-riscv64:
	@bash tools/testing/test_riscv64.sh
check-arch:
	@bash tools/testing/host/check_arch_purity.sh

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
	@echo "  qemu-system-i386 -cdrom output/m4kk1_*.iso -m 2048 -serial stdio"
	@exit 1
