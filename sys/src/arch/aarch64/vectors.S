/*
 * M4KK1 4P1 - sys/src/arch/aarch64/vectors.S
 * Description: AArch64 EL1 exception vectors, EL0 entry (enter_user_el0),
 *              and SVC #0 syscall trampoline.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

.section .text, "ax"
.extern aarch64_sync_handler
.extern aarch64_irq_handler
.extern aarch64_el0_sync_handler

.macro SAVE_REGS
	sub sp, sp, #272
	stp x0,  x1,  [sp, #0]
	stp x2,  x3,  [sp, #16]
	stp x4,  x5,  [sp, #32]
	stp x6,  x7,  [sp, #48]
	stp x8,  x9,  [sp, #64]
	stp x10, x11, [sp, #80]
	stp x12, x13, [sp, #96]
	stp x14, x15, [sp, #112]
	stp x16, x17, [sp, #128]
	stp x18, x19, [sp, #144]
	stp x20, x21, [sp, #160]
	stp x22, x23, [sp, #176]
	stp x24, x25, [sp, #192]
	stp x26, x27, [sp, #208]
	stp x28, x29, [sp, #224]
	mrs x10, elr_el1
	mrs x11, spsr_el1
	stp x30, x10, [sp, #240]
	str x11,      [sp, #256]
.endm

.macro RESTORE_REGS
	ldr x11,      [sp, #256]
	ldp x30, x10, [sp, #240]
	msr spsr_el1, x11
	msr elr_el1,  x10
	ldp x28, x29, [sp, #224]
	ldp x26, x27, [sp, #208]
	ldp x24, x25, [sp, #192]
	ldp x22, x23, [sp, #176]
	ldp x20, x21, [sp, #160]
	ldp x18, x19, [sp, #144]
	ldp x16, x17, [sp, #128]
	ldp x14, x15, [sp, #112]
	ldp x12, x13, [sp, #96]
	ldp x10, x11, [sp, #80]
	ldp x8,  x9,  [sp, #64]
	ldp x6,  x7,  [sp, #48]
	ldp x4,  x5,  [sp, #32]
	ldp x2,  x3,  [sp, #16]
	ldp x0,  x1,  [sp, #0]
	add sp, sp, #272
.endm

.balign 2048
.global vectors_el1
vectors_el1:
	/* Current EL with SP0 */
	.balign 128
	b .vec_el1_sync
	.balign 128
	b .vec_el1_irq
	.balign 128
	b .vec_unhandled
	.balign 128
	b .vec_unhandled

	/* Current EL with SPx */
	.balign 128
	b .vec_el1_sync
	.balign 128
	b .vec_el1_irq
	.balign 128
	b .vec_unhandled
	.balign 128
	b .vec_unhandled

	/* Lower EL (AArch64 EL0) */
	.balign 128
	b .vec_el0_sync
	.balign 128
	b .vec_el1_irq
	.balign 128
	b .vec_unhandled
	.balign 128
	b .vec_unhandled

	/* Lower EL (AArch32) */
	.balign 128
	b .vec_unhandled
	.balign 128
	b .vec_unhandled
	.balign 128
	b .vec_unhandled
	.balign 128
	b .vec_unhandled

.vec_el1_sync:
	SAVE_REGS
	mov x0, sp
	bl aarch64_sync_handler
	RESTORE_REGS
	eret

.vec_el1_irq:
	SAVE_REGS
	mov x0, sp
	bl aarch64_irq_handler
	RESTORE_REGS
	eret

.vec_el0_sync:
	SAVE_REGS
	mov x0, sp
	bl aarch64_el0_sync_handler
	RESTORE_REGS
	eret

.vec_unhandled:
	wfi
	b .vec_unhandled

/* u64 enter_user_el0(u64 entry, u64 user_sp) */
.global enter_user_el0
enter_user_el0:
	stp x19, x20, [sp, #-96]!
	stp x21, x22, [sp, #16]
	stp x23, x24, [sp, #32]
	stp x25, x26, [sp, #48]
	stp x27, x28, [sp, #64]
	stp x29, x30, [sp, #80]

	ldr x9, =aarch64_resume_sp
	mov x10, sp
	str x10, [x9]

	msr sp_el0, x1
	msr elr_el1, x0
	/* SPSR_EL1 = 0x0 (EL0t, interrupts unmasked) */
	msr spsr_el1, xzr
	isb
	eret

/* void user_el0_exit_to_kernel(u64 exit_code) */
.global user_el0_exit_to_kernel
user_el0_exit_to_kernel:
	ldr x9, =aarch64_resume_sp
	ldr x10, [x9]
	mov sp, x10
	/* x0 already holds exit_code */
	ldp x29, x30, [sp, #80]
	ldp x27, x28, [sp, #64]
	ldp x25, x26, [sp, #48]
	ldp x23, x24, [sp, #32]
	ldp x21, x22, [sp, #16]
	ldp x19, x20, [sp], #96
	ret

.section .bss
.align 8
.global aarch64_resume_sp
aarch64_resume_sp:
	.quad 0
