/*
 * M4KK1 4P1 - sys/src/arch/aarch64/boot.S
 * Description: AArch64 EL1 boot entry for QEMU virt. Sets up stack, clears BSS,
 *              installs VBAR_EL1, and jumps to kmain_aarch64(dtb_addr).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

.section .text.boot, "ax"
.global _start
.extern kmain_aarch64
.extern vectors_el1
.extern __bss_start
.extern __bss_end

_start:
	/* x0 holds DTB address from QEMU */
	mov x19, x0

	/* Mask DAIF interrupts */
	msr daifset, #0xf

	/* Check current EL; if EL2, drop to EL1h */
	mrs x1, CurrentEL
	and x1, x1, #0xc
	cmp x1, #8
	b.ne .el1_entry

	/* Configure EL1 to AArch64 in HCR_EL2 */
	mov x2, #(1 << 31)
	msr hcr_el2, x2
	/* Allow EL1/EL0 timer access in CNTHCTL_EL2 */
	mov x2, #3
	msr cnthctl_el2, x2
	msr cntvoff_el2, xzr
	/* SPSR_EL2: EL1h (0x5) + DAIF masked (0x3c0) */
	mov x2, #0x3c5
	msr spsr_el2, x2
	adr x2, .el1_entry
	msr elr_el2, x2
	eret

.el1_entry:
	/* Enable FP/SIMD access just in case, though kernel uses general regs */
	mov x1, #(3 << 20)
	msr cpacr_el1, x1
	isb

	/* Set EL1 stack */
	ldr x1, =kstack_top
	mov sp, x1

	/* Zero BSS */
	ldr x1, =__bss_start
	ldr x2, =__bss_end
.bss_loop:
	cmp x1, x2
	b.hs .bss_done
	str xzr, [x1], #8
	b .bss_loop
.bss_done:

	/* Install exception vector table */
	ldr x1, =vectors_el1
	msr vbar_el1, x1
	isb

	/* Call C entry with DTB address in x0 */
	mov x0, x19
	bl kmain_aarch64

.hang:
	wfi
	b .hang

.section .bss
.align 16
kstack_bottom:
	.space 32768
.global kstack_top
kstack_top:
