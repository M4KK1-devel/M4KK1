/*
 * M4KK1 4P1 - sys/src/arch/riscv64/trap.S
 * Description: RISC-V 64 S-mode trap handler, U-mode entry (enter_user_umode),
 *              and ECALL syscall trampoline.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

.section .text, "ax"
.extern riscv64_trap_dispatch

.align 4
.global riscv64_trap_entry
riscv64_trap_entry:
	/* Swap sp with sscratch if coming from U-mode (sscratch holds kernel trap stack top) */
	csrrw sp, sscratch, sp
	bnez sp, .have_kstack
	/* Came from S-mode: swap back */
	csrrw sp, sscratch, sp
.have_kstack:
	addi sp, sp, -272
	sd ra,  0(sp)
	sd gp,  8(sp)
	sd tp,  16(sp)
	sd t0,  24(sp)
	sd t1,  32(sp)
	sd t2,  40(sp)
	sd s0,  48(sp)
	sd s1,  56(sp)
	sd a0,  64(sp)
	sd a1,  72(sp)
	sd a2,  80(sp)
	sd a3,  88(sp)
	sd a4,  96(sp)
	sd a5,  104(sp)
	sd a6,  112(sp)
	sd a7,  120(sp)
	sd s2,  128(sp)
	sd s3,  136(sp)
	sd s4,  144(sp)
	sd s5,  152(sp)
	sd s6,  160(sp)
	sd s7,  168(sp)
	sd s8,  176(sp)
	sd s9,  184(sp)
	sd s10, 192(sp)
	sd s11, 200(sp)
	sd t3,  208(sp)
	sd t4,  216(sp)
	sd t5,  224(sp)
	sd t6,  232(sp)
	csrr t0, sepc
	csrr t1, sstatus
	csrr t2, sscratch
	sd t0,  240(sp)
	sd t1,  248(sp)
	sd t2,  256(sp)

	/* While in S-mode, keep sscratch = 0 so nested S-mode traps reuse sp */
	csrw sscratch, zero

	mv a0, sp
	call riscv64_trap_dispatch

	ld t0,  240(sp)
	ld t1,  248(sp)
	ld t2,  256(sp)
	csrw sepc, t0
	csrw sstatus, t1
	/* If returning to U-mode (SPP == 0), restore sscratch = kernel trap stack */
	andi t3, t1, (1 << 8)
	bnez t3, .ret_smode
	addi t4, sp, 272
	csrw sscratch, t4
.ret_smode:
	ld ra,  0(sp)
	ld gp,  8(sp)
	ld tp,  16(sp)
	ld t0,  24(sp)
	ld t1,  32(sp)
	ld t2,  40(sp)
	ld s0,  48(sp)
	ld s1,  56(sp)
	ld a0,  64(sp)
	ld a1,  72(sp)
	ld a2,  80(sp)
	ld a3,  88(sp)
	ld a4,  96(sp)
	ld a5,  104(sp)
	ld a6,  112(sp)
	ld a7,  120(sp)
	ld s2,  128(sp)
	ld s3,  136(sp)
	ld s4,  144(sp)
	ld s5,  152(sp)
	ld s6,  160(sp)
	ld s7,  168(sp)
	ld s8,  176(sp)
	ld s9,  184(sp)
	ld s10, 192(sp)
	ld s11, 200(sp)
	ld t3,  208(sp)
	ld t4,  216(sp)
	ld t5,  224(sp)
	ld t6,  232(sp)

	/* Swap back to user sp if returning to U-mode */
	addi sp, sp, 272
	csrrw sp, sscratch, sp
	bnez sp, .do_sret
	csrrw sp, sscratch, sp
.do_sret:
	sret

/* u64 enter_user_umode(u64 entry, u64 user_sp, u64 ktrap_sp) */
.global enter_user_umode
enter_user_umode:
	addi sp, sp, -112
	sd ra,  0(sp)
	sd s0,  8(sp)
	sd s1,  16(sp)
	sd s2,  24(sp)
	sd s3,  32(sp)
	sd s4,  40(sp)
	sd s5,  48(sp)
	sd s6,  56(sp)
	sd s7,  64(sp)
	sd s8,  72(sp)
	sd s9,  80(sp)
	sd s10, 88(sp)
	sd s11, 96(sp)

	la t0, riscv64_resume_sp
	sd sp, 0(t0)

	/* Set sscratch = kernel trap stack top for U-mode entry */
	csrw sscratch, a2
	csrw sepc, a0

	/* sstatus: clear SPP (U-mode), set SPIE (enable interrupts on sret) */
	csrr t1, sstatus
	li t2, ~(1 << 8)
	and t1, t1, t2
	ori t1, t1, (1 << 5)
	csrw sstatus, t1

	mv sp, a1
	sret

/* void user_umode_exit_to_kernel(u64 exit_code) */
.global user_umode_exit_to_kernel
user_umode_exit_to_kernel:
	csrw sscratch, zero
	la t0, riscv64_resume_sp
	ld sp, 0(t0)
	/* a0 already holds exit_code */
	ld ra,  0(sp)
	ld s0,  8(sp)
	ld s1,  16(sp)
	ld s2,  24(sp)
	ld s3,  32(sp)
	ld s4,  40(sp)
	ld s5,  48(sp)
	ld s6,  56(sp)
	ld s7,  64(sp)
	ld s8,  72(sp)
	ld s9,  80(sp)
	ld s10, 88(sp)
	ld s11, 96(sp)
	addi sp, sp, 112
	ret

.section .bss
.align 8
.global riscv64_resume_sp
riscv64_resume_sp:
	.quad 0
