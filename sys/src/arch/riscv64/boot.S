/*
 * M4KK1 4P1 - sys/src/arch/riscv64/boot.S
 * Description: RISC-V 64 S-mode entry point (OpenSBI -> 0x80200000).
 *              Sets up S-mode stack, clears BSS, installs stvec, and calls kmain_riscv64.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

.section .text.boot, "ax"
.global _start
.extern kmain_riscv64
.extern riscv64_trap_entry
.extern __bss_start
.extern __bss_end

_start:
	/* a0 = hartid, a1 = dtb_addr from OpenSBI */
	csrw sie, zero

	/* Set S-mode kernel stack */
	la sp, kstack_top

	/* Clear BSS */
	la t0, __bss_start
	la t1, __bss_end
.bss_loop:
	bgeu t0, t1, .bss_done
	sd zero, 0(t0)
	addi t0, t0, 8
	j .bss_loop
.bss_done:

	/* Install S-mode trap vector (Direct mode) */
	la t0, riscv64_trap_entry
	csrw stvec, t0

	call kmain_riscv64

.hang:
	wfi
	j .hang

.section .bss
.align 16
kstack_bottom:
	.space 32768
.global kstack_top
kstack_top:
