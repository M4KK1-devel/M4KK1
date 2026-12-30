/*
 * M4KK1 4P1 - paging.h
 * Description: Global page directory — construction, pinned regions
 *              and device mappings.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * There is exactly ONE page directory for the whole system (design
 * decision D4-B, docs/design/mmu-plan.md).  Every per-process
 * difference is expressed by PTEs inside the six rolling page tables
 * (mm/passby.c) and by the arena PDE mask.  Everything else is written
 * once in mkrn_paging_init() and never touched again.
 */

#pragma once

#include <stdint.h>
#include <m4k_layout.h>

/* Page-directory / page-table flag bits (i386). */
#define M4K_PDE_P      0x001u
#define M4K_PDE_RW     0x002u
#define M4K_PDE_US     0x004u
#define M4K_PDE_PS     0x080u    /* 4 MiB page (CR4.PSE)        */
#define M4K_PDE_G      0x100u    /* global (CR4.PGE, PSE only)  */

#define M4K_PTE_P      0x001u
#define M4K_PTE_RW     0x002u
#define M4K_PTE_US     0x004u
#define M4K_PTE_G      0x100u    /* global on 4 KiB pages       */

#define M4K_PD_INDEX(va)   ((uint32_t)(va) >> 22)
#define M4K_PT_INDEX(va)   (((uint32_t)(va) >> 12) & 0x3FFu)

/* Build the page directory and switch paging on.  Must run after
 * mkrn_memory_init()/mkrn_idt_init() and before any user process. */
void mkrn_paging_init(void);

int      mkrn_paging_enabled(void);
uint32_t mkrn_paging_pd_phys(void);

/* Rolling window (PDE 2..7): the six page tables passby rolls. */
uint32_t *mkrn_paging_roll_pt(int i);
/* Pointer to the live PTE slot of a rolling-window virtual address. */
uint32_t *mkrn_paging_roll_pte(uint32_t va);
int      mkrn_paging_in_roll(uint32_t va);

/* Arena (0x20000000+): one page table per slot.  Returns the page
 * table of a slot, allocating it on first use; NULL when the slot
 * number is out of range or no memory is left. */
uint32_t *mkrn_paging_arena_pt(int slot);
int      mkrn_paging_in_arena(uint32_t va);
/* Publish (present) or hide (absent) an arena slot PDE. */
void     mkrn_paging_arena_pde_set(int slot, int on);

/* Identity-map a device region (framebuffer, MMIO BAR) with 4 KiB
 * granularity.  `user` != 0 makes it accessible from ring 3 (the
 * compositor writes the LFB directly). */
int      mkrn_paging_map_device(uint32_t pa, uint32_t len, int user);

/* White-box: dump the rolling page tables on the console. */
void     mkrn_paging_debug_dump(void);

/* Flush every non-global TLB entry (one CR3 reload). */
void     mkrn_paging_flush_all(void);

/* Week 3 TLB optimization: selective range invlpg & CR4.PGE global flush. */
void     mkrn_paging_flush_range(uint32_t va, uint32_t pages);
void     mkrn_paging_flush_global(void);
void     mkrn_paging_tlb_stats(uint32_t *invlpg_cnt, uint32_t *cr3_cnt,
                               uint32_t *cr4_pge_cnt, int *pge_active);

/* Kernel virtual address of a passby frame.  Frames may come from the
 * pool (8..32 MiB, no identity mapping -> kmap window) or from the
 * buddy zone (identity).  Only valid for supervisor code. */
static inline void *m4k_paging_frame_ptr(uint32_t pa)
{
    if (pa >= M4K_LAYOUT_POOL_LO && pa < M4K_LAYOUT_POOL_HI)
        return (void *)(pa - M4K_LAYOUT_POOL_LO + M4K_LAYOUT_KMAP_BASE);
    return (void *)pa;
}

/* Page-fault entry called by isr_page_fault.  err = CPU error code
 * (bit0 not-present, bit1 write, bit2 user mode), eip/cs of the fault.
 * Returns 0 to resume, 1 to halt, 2 to unwind the current syscall
 * with -EFAULT.  May not return at all (faulting process killed). */
uint32_t mkrn_pf_handle(uint32_t err, uint32_t eip, uint32_t cs, uint32_t uesp);
