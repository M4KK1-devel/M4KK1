/*
 * M4KK1 4P1 - mmu.c
 * Description: i386 control-register primitives for the MMU layers.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "mmu.h"

uint32_t m4k_mmu_cr0_read(void)
{
    uint32_t v;
    __asm__ volatile("mov %%cr0, %0" : "=r"(v));
    return v;
}

void m4k_mmu_cr0_write(uint32_t v)
{
    __asm__ volatile("mov %0, %%cr0" : : "r"(v) : "memory");
}

uint32_t m4k_mmu_cr2_read(void)
{
    uint32_t v;
    __asm__ volatile("mov %%cr2, %0" : "=r"(v));
    return v;
}

uint32_t m4k_mmu_cr3_read(void)
{
    uint32_t v;
    __asm__ volatile("mov %%cr3, %0" : "=r"(v));
    return v;
}

void m4k_mmu_cr3_write(uint32_t v)
{
    __asm__ volatile("mov %0, %%cr3" : : "r"(v) : "memory");
}

uint32_t m4k_mmu_cr4_read(void)
{
    uint32_t v;
    __asm__ volatile("mov %%cr4, %0" : "=r"(v));
    return v;
}

void m4k_mmu_cr4_write(uint32_t v)
{
    __asm__ volatile("mov %0, %%cr4" : : "r"(v) : "memory");
}

static uint32_t g_tlb_invlpg_cnt = 0;
static uint32_t g_tlb_cr3_cnt = 0;
static uint32_t g_tlb_cr4_pge_cnt = 0;

void m4k_mmu_invlpg(uint32_t va)
{
    g_tlb_invlpg_cnt++;
    __asm__ volatile("invlpg (%0)" : : "r"(va) : "memory");
}

void m4k_mmu_tlb_flush_all(void)
{
    uint32_t v = m4k_mmu_cr3_read();
    g_tlb_cr3_cnt++;
    __asm__ volatile("mov %0, %%cr3" : : "r"(v) : "memory");
}

/**
 * Week 3 (1.jpg, 2.jpg): Flush global + non-global TLB entries by toggling
 * CR4.PGE (bit 7) directly, falling back to CR3 reload when PGE is absent.
 */
void m4k_mmu_tlb_flush_global_via_cr4(void)
{
    uint32_t cr4 = m4k_mmu_cr4_read();
    if (cr4 & M4K_MMU_CR4_PGE) {
        g_tlb_cr4_pge_cnt++;
        m4k_mmu_cr4_write(cr4 & ~M4K_MMU_CR4_PGE);
        m4k_mmu_cr4_write(cr4);
    } else {
        m4k_mmu_tlb_flush_all();
    }
}

/**
 * Adaptive TLB shootdown: use targeted invlpg for <= 16 pages so unrelated
 * user/kernel translations remain hot; fall back to CR3 reload for bulk unmaps.
 */
void m4k_mmu_tlb_flush_range(uint32_t va_start, uint32_t pages)
{
    if (pages == 0)
        return;
    if (pages <= 16u) {
        uint32_t va = va_start & ~0xFFFu;
        for (uint32_t i = 0; i < pages; i++) {
            m4k_mmu_invlpg(va + (i << 12));
        }
    } else {
        m4k_mmu_tlb_flush_all();
    }
}

void m4k_mmu_tlb_get_stats(uint32_t *invlpg_cnt, uint32_t *cr3_cnt,
                           uint32_t *cr4_pge_cnt, int *pge_active)
{
    if (invlpg_cnt)
        *invlpg_cnt = g_tlb_invlpg_cnt;
    if (cr3_cnt)
        *cr3_cnt = g_tlb_cr3_cnt;
    if (cr4_pge_cnt)
        *cr4_pge_cnt = g_tlb_cr4_pge_cnt;
    if (pge_active)
        *pge_active = (m4k_mmu_cr4_read() & M4K_MMU_CR4_PGE) ? 1 : 0;
}

int m4k_mmu_has_pse(void)
{
    uint32_t a, b, c, d;
    __asm__ volatile("cpuid"
                     : "=a"(a), "=b"(b), "=c"(c), "=d"(d)
                     : "a"(1));
    return (int)((d >> 3) & 1u);
}

int m4k_mmu_has_pge(void)
{
    uint32_t a, b, c, d;
    __asm__ volatile("cpuid"
                     : "=a"(a), "=b"(b), "=c"(c), "=d"(d)
                     : "a"(1));
    return (int)((d >> 13) & 1u);
}

/* Interrupt-state bracket for code that must mutate page tables
 * atomically (passby context switch).  irq_save returns the flags
 * word as it was and leaves interrupts disabled. */
uint32_t m4k_mmu_irq_save(void)
{
    uint32_t f;
    __asm__ volatile("pushfl\n\tpopl %0\n\tcli" : "=r"(f) : : "memory");
    return f;
}

void m4k_mmu_irq_restore(uint32_t flags)
{
    if (flags & 0x200u)
        __asm__ volatile("sti" : : : "memory");
}
