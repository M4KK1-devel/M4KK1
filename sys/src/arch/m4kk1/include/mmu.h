/*
 * M4KK1 4P1 - mmu.h
 * Description: i386 control-register primitives for the MMU layers.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * These are the ONLY raw x86 MMU constructs in the tree (check-arch
 * gate): mm/paging.c and mm/passby.c are architecture independent and
 * call through this header.
 */

#pragma once

#include <stdint.h>

#define M4K_MMU_CR0_PG   0x80000000u
#define M4K_MMU_CR4_PSE  0x00000010u
#define M4K_MMU_CR4_PGE  0x00000080u

uint32_t m4k_mmu_cr0_read(void);
void     m4k_mmu_cr0_write(uint32_t v);
uint32_t m4k_mmu_cr2_read(void);
uint32_t m4k_mmu_cr3_read(void);
void     m4k_mmu_cr3_write(uint32_t v);
uint32_t m4k_mmu_cr4_read(void);
void     m4k_mmu_cr4_write(uint32_t v);

/* Flush one TLB entry. */
void     m4k_mmu_invlpg(uint32_t va);

/* Reload CR3 with the page directory currently in use: flushes every
 * non-global TLB entry in one instruction. */
void     m4k_mmu_tlb_flush_all(void);

/* Week 3 (1.jpg, 2.jpg): Direct CR4.PGE register-bit toggle to flush global
 * and non-global TLB entries without touching page tables, plus adaptive
 * range invalidation (invlpg for <= 16 pages, CR3 reload otherwise). */
void     m4k_mmu_tlb_flush_global_via_cr4(void);
void     m4k_mmu_tlb_flush_range(uint32_t va_start, uint32_t pages);
void     m4k_mmu_tlb_get_stats(uint32_t *invlpg_cnt, uint32_t *cr3_cnt,
                               uint32_t *cr4_pge_cnt, int *pge_active);

/* CPUID feature probes (1 = supported). */
int      m4k_mmu_has_pse(void);
int      m4k_mmu_has_pge(void);

/* Interrupt-state bracket (passby context switch).  irq_save returns
 * the flags word as it was and leaves interrupts disabled. */
uint32_t m4k_mmu_irq_save(void);
void     m4k_mmu_irq_restore(uint32_t flags);
