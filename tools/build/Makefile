# M4KK1 4P1 - tools/build/Makefile
# Description: Build front-end for M4KK1.  Delegates to build_krn.sh.
#
# Copyright (c) 2026 Yaku Makki
# SPDX-License-Identifier: 4P1-Custom
#
# HISTORY / WHY THIS FILE IS SO SMALL:
#   This Makefile used to include ../../sys/src/Makefile, which in turn
#   pulled in the per-arch tree and re-declared `all`, `kernel`, `clean`
#   and `install`.  Because GNU make merges/overrides recipes for the
#   same target, the effective `kernel` target ended up depending on
#   ../../scripts/mkversion — a file that does not exist (the real one is
#   at sys/src/scripts/mkversion.c) — so `make kernel` always failed.
#
#   The actual, working build is tools/build/build_krn.sh.  This Makefile
#   is now a thin wrapper around it and no longer includes any other
#   Makefile, eliminating the target-collision class of bugs entirely.

# Real, implemented architecture.
REAL_ARCH := i386
# Placeholder trees (source stubs only; do NOT produce a bootable kernel).
PLACEHOLDER_ARCHES := x86_64 x86 arm arm64 powerpc riscv

BUILD_SCRIPT := ./build_krn.sh
ISO_MODE_ARGS ?=

.PHONY: all
all: kernel

.PHONY: help
help:
	@echo "M4KK1 build front-end (delegates to build_krn.sh)"
	@echo ""
	@echo "Targets:"
	@echo "  all / kernel   - Build kernel + userspace + ISO (full mode)"
	@echo "  iso            - Same as kernel (build_krn.sh always makes an ISO)"
	@echo "  clean          - Remove build artifacts"
	@echo "  list-arch      - Show implemented vs placeholder architectures"
	@echo "  help           - This message"
	@echo ""
	@echo "Pass build modes via ISO_MODE_ARGS, e.g.:"
	@echo "  make ISO_MODE_ARGS=--cmd-only"
	@echo ""
	@echo "Implemented: $(REAL_ARCH)"
	@echo "Placeholders: $(PLACEHOLDER_ARCHES)"

.PHONY: kernel iso
kernel iso:
	@bash $(BUILD_SCRIPT) $(ISO_MODE_ARGS)

# Architecture targets: i386 is real; the rest are placeholders.
.PHONY: $(REAL_ARCH) $(PLACEHOLDER_ARCHES)
$(REAL_ARCH):
	@bash $(BUILD_SCRIPT) $(ISO_MODE_ARGS)

$(PLACEHOLDER_ARCHES):
	@echo "ERROR: '$@' is a placeholder architecture (source stubs only)."
	@echo "       Only '$(REAL_ARCH)' produces a bootable kernel."
	@echo "       Build it with: make $(REAL_ARCH)"
	@exit 1

.PHONY: multarch
multarch:
	@echo "Only $(REAL_ARCH) is implemented; other arch trees are placeholders."
	@exit 1

.PHONY: list-arch
list-arch:
	@echo "Implemented:"
	@echo "  $(REAL_ARCH)"
	@echo "Placeholders (NOT bootable):"
	@echo "  $(PLACEHOLDER_ARCHES)"

.PHONY: clean
clean:
	@rm -rf ../../build_objs
	@rm -f ../../output/*.krn ../../output/*.iso
	@rm -f ../../m4sh/*.elf ../../init/init.elf
	@echo "Cleaned build artifacts."

# No install path exists.  Say so instead of silently doing nothing.
.PHONY: install
install:
	@echo "No disk-install path yet. Build a bootable ISO with: make kernel"
	@exit 1
