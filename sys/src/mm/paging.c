/*
 * M4KK1 4P1 - paging.c
 * Description: Global page directory — construction, pinned regions
 *              and device mappings.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * Layout (see m4k_layout.h, docs/design/mmu-plan.md chapter 6):
 *
 *   PDE 0-1     0..8 MiB     4 MiB PSE identity, supervisor, global
 *   PDE 2-7     8..32 MiB    six 4 KiB page tables — the rolling
 *                            window, maintained by passby (passby.c)
 *   PDE 8-11    32..48 MiB   ramdisk, identity, supervisor, global
 *   PDE 12-15   48..64 MiB   legacy GUI window, identity
 *   PDE 16      64..68 MiB   shared window, identity, USER, global
 *   PDE 17+     68 MiB+      buddy zone, identity, supervisor, global
 *   PDE 128-191 512..768 MiB surface arena (one PT per slot; PDE
 *                            visibility per address space)
 *   PDE 768-    0xC0000000 kmap of the 8..32 MiB frame pool (6 PTs)
 *   PDE 1020-25 removed: the old 0xFF000000 kmap ran off the end of
 *               the directory (PDE 1024 = first rolling PT page)
 *
 * The rolling window is the only region whose PTEs change after boot;
 * its PDE entries never carry the global bit (a global PDE would make
 * every page under it global, defeating passby's CR3 flush).
 */

#include "paging.h"
#include "memory.h"
#include "console.h"
#include "kernel.h"
#include "mmu.h"
#include <string.h>

#define ARENA_PDE_LO     (M4K_LAYOUT_ARENA_LO >> 22)
#define KMAP_PDE_LO      (M4K_LAYOUT_KMAP_BASE >> 22)

static uint32_t *g_pd;
static uint32_t *g_roll_pt[M4K_LAYOUT_ROLL_PDE_N];
static uint32_t *g_arena_pt[M4K_LAYOUT_ARENA_SLOTS];
static int g_enabled;
static int g_has_pge;

static uint32_t *pt_alloc(void)
{
    uint32_t *p = (uint32_t *)mkrn_memory_alloc_page(1);
    if (p)
        mkrn_memset(p, 0, M4K_PAGE_SIZE);
    return p;
}

static uint32_t global_bit(void)
{
    return g_has_pge ? M4K_PDE_G : 0u;
}

int mkrn_paging_enabled(void)
{
    return g_enabled;
}

uint32_t mkrn_paging_pd_phys(void)
{
    return (uint32_t)g_pd;
}

uint32_t *mkrn_paging_roll_pt(int i)
{
    if (i < 0 || i >= M4K_LAYOUT_ROLL_PDE_N)
        return NULL;
    return g_roll_pt[i];
}

int mkrn_paging_in_roll(uint32_t va)
{
    return va >= M4K_LAYOUT_ROLL_LO && va < M4K_LAYOUT_ROLL_HI;
}

uint32_t *mkrn_paging_roll_pte(uint32_t va)
{
    int i = (int)M4K_PD_INDEX(va) - M4K_LAYOUT_ROLL_PDE_LO;
    if (i < 0 || i >= M4K_LAYOUT_ROLL_PDE_N || !g_roll_pt[i])
        return NULL;
    return &g_roll_pt[i][M4K_PT_INDEX(va)];
}

int mkrn_paging_in_arena(uint32_t va)
{
    return va >= M4K_LAYOUT_ARENA_LO && va < M4K_LAYOUT_ARENA_HI;
}

uint32_t *mkrn_paging_arena_pt(int slot)
{
    if (slot < 0 || slot >= M4K_LAYOUT_ARENA_SLOTS)
        return NULL;
    if (!g_arena_pt[slot]) {
        uint32_t *pt = pt_alloc();
        if (!pt)
            return NULL;
        g_arena_pt[slot] = pt;
    }
    return g_arena_pt[slot];
}

void mkrn_paging_arena_pde_set(int slot, int on)
{
    if (!g_pd || slot < 0 || slot >= M4K_LAYOUT_ARENA_SLOTS)
        return;
    if (on && g_arena_pt[slot])
        g_pd[ARENA_PDE_LO + slot] = (uint32_t)g_arena_pt[slot]
                                    | M4K_PDE_P | M4K_PDE_RW | M4K_PDE_US;
    else
        g_pd[ARENA_PDE_LO + slot] = 0;
}

void mkrn_paging_flush_all(void)
{
    if (g_enabled)
        m4k_mmu_tlb_flush_all();
}

void mkrn_paging_flush_range(uint32_t va, uint32_t pages)
{
    if (g_enabled)
        m4k_mmu_tlb_flush_range(va, pages);
}

void mkrn_paging_flush_global(void)
{
    if (g_enabled)
        m4k_mmu_tlb_flush_global_via_cr4();
}

void mkrn_paging_tlb_stats(uint32_t *invlpg_cnt, uint32_t *cr3_cnt,
                           uint32_t *cr4_pge_cnt, int *pge_active)
{
    m4k_mmu_tlb_get_stats(invlpg_cnt, cr3_cnt, cr4_pge_cnt, pge_active);
}

/**
 * mkrn_paging_map_device - identity-map a device region at 4 KiB
 * granularity.
 *
 * Pinned RAM regions are 4 MiB PSE pages; a device BAR rarely is
 * 4 MiB aligned, so the enclosing PDE is converted into a page table
 * whose entries preserve the previous attributes for RAM pages and
 * get P|RW|(US) for the device pages themselves.
 */
int mkrn_paging_map_device(uint32_t pa, uint32_t len, int user)
{
    if (!g_pd || len == 0 || (pa + len) < pa)
        return -1;

    uint32_t lo = pa & ~0xFFFu;
    uint32_t hi = (pa + len + 0xFFFu) & ~0xFFFu;
    uint32_t us = user ? M4K_PDE_US : 0u;

    for (uint32_t p = lo; p < hi; p += M4K_PAGE_SIZE) {
        uint32_t idx = M4K_PD_INDEX(p);
        if (idx >= ARENA_PDE_LO
            && idx < ARENA_PDE_LO + M4K_LAYOUT_ARENA_SLOTS)
            return -1;                      /* would shadow the arena */
        if (idx >= KMAP_PDE_LO
            && idx < KMAP_PDE_LO + M4K_LAYOUT_ROLL_PDE_N)
            return -1;                     /* would clobber kmap    */
        if (p >= M4K_LAYOUT_ROLL_LO && p < M4K_LAYOUT_ROLL_HI)
            return -1;                     /* rolling window       */
        if (p < M4K_LAYOUT_ROLL_LO)
            return -1;                     /* kernel image / heap  */

        uint32_t pde = g_pd[idx];
        uint32_t *pt;
        if (pde & M4K_PDE_PS) {
            /* Split the 4 MiB page into 1024 4 KiB pages. */
            pt = pt_alloc();
            if (!pt)
                return -1;
            uint32_t base = idx << 22;
            uint32_t ram_flags = M4K_PTE_P | (pde & M4K_PDE_RW)
                                 | (pde & M4K_PDE_US)
                                 | (g_has_pge ? M4K_PTE_G : 0u);
            for (int j = 0; j < 1024; j++)
                pt[j] = (base + (uint32_t)j * M4K_PAGE_SIZE) | ram_flags;
            g_pd[idx] = (uint32_t)pt | M4K_PDE_P | M4K_PDE_RW
                        | (pde & M4K_PDE_US);
        } else if (pde & M4K_PDE_P) {
            pt = (uint32_t *)(pde & ~0xFFFu);
        } else {
            pt = pt_alloc();
            if (!pt)
                return -1;
            g_pd[idx] = (uint32_t)pt | M4K_PDE_P | M4K_PDE_RW;
        }

        uint32_t j = M4K_PT_INDEX(p);
        pt[j] = p | M4K_PTE_P | M4K_PTE_RW | us
                | (g_has_pge ? M4K_PTE_G : 0u);
        if (user)
            g_pd[idx] |= M4K_PDE_US;
    }

    mkrn_paging_flush_all();
    return 0;
}

/**
 * mkrn_paging_init - build the page directory and enable paging.
 *
 * Must run after mkrn_memory_init() (buddy pages for the tables) and
 * mkrn_idt_init() (#PF needs a gate), before the first user process.
 */
void mkrn_paging_init(void)
{
    if (g_enabled)
        return;

    g_has_pge = m4k_mmu_has_pge();
    if (!m4k_mmu_has_pse()) {
        mkrn_console_write("[PAGING] FATAL: CPU has no PSE\n");
        for (;;)
            M4K_HLT();
    }

    uint32_t total = mkrn_memory_get_total();
    uint32_t limit = (total > M4K_LAYOUT_IDENTITY_LIMIT)
                          ? M4K_LAYOUT_IDENTITY_LIMIT : total;

    g_pd = pt_alloc();
    if (!g_pd) {
        mkrn_console_write("[PAGING] FATAL: no page for PD\n");
        for (;;)
            M4K_HLT();
    }

    /* Pinned identity region: 4 MiB PSE pages, global.  Only the shared
     * window is user-accessible: the legacy GUI window is ordinary
     * buddy memory now (kernel stacks, page tables) and must stay
     * supervisor-only, like everything else above the ramdisk. */
    for (uint32_t a = 0; a < limit; a += 0x400000u) {
        if (a >= M4K_LAYOUT_ROLL_LO && a < M4K_LAYOUT_ROLL_HI)
            continue;
        uint32_t f = M4K_PDE_P | M4K_PDE_RW | M4K_PDE_PS | global_bit();
        if (a >= M4K_LAYOUT_SHARED_LO && a < M4K_LAYOUT_SHARED_HI)
            f |= M4K_PDE_US;
        g_pd[M4K_PD_INDEX(a)] = a | f;
    }

    /* Rolling window: six page tables, user-accessible, NOT global.
     * They start out EMPTY (invariant I1): an untouched page has no
     * frame and no PTE until passby installs one on first touch.
     * mkrn_passby_init() owns them from here on. */
    for (int i = 0; i < M4K_LAYOUT_ROLL_PDE_N; i++) {
        uint32_t *pt = pt_alloc();
        if (!pt) {
            mkrn_console_write("[PAGING] FATAL: no page for PT\n");
            for (;;)
                M4K_HLT();
        }
        g_roll_pt[i] = pt;
        g_pd[M4K_LAYOUT_ROLL_PDE_LO + i] = (uint32_t)pt
                                           | M4K_PDE_P | M4K_PDE_RW
                                           | M4K_PDE_US;
    }

    /* kmap window for the frame pool (supervisor only, global). */
    for (int i = 0; i < M4K_LAYOUT_ROLL_PDE_N; i++) {
        uint32_t *pt = pt_alloc();
        if (!pt) {
            mkrn_console_write("[PAGING] FATAL: no page for kmap\n");
            for (;;)
                M4K_HLT();
        }
        for (int j = 0; j < 1024; j++)
            pt[j] = (M4K_LAYOUT_POOL_LO + (uint32_t)i * 0x400000u
                     + (uint32_t)j * M4K_PAGE_SIZE)
                    | M4K_PTE_P | M4K_PTE_RW
                    | (g_has_pge ? M4K_PTE_G : 0u);
        g_pd[KMAP_PDE_LO + i] = (uint32_t)pt | M4K_PDE_P | M4K_PDE_RW;
    }

    uint32_t cr4 = m4k_mmu_cr4_read();
    cr4 |= M4K_MMU_CR4_PSE;
    if (g_has_pge)
        cr4 |= M4K_MMU_CR4_PGE;
    m4k_mmu_cr4_write(cr4);
    m4k_mmu_cr3_write((uint32_t)g_pd);
    m4k_mmu_cr0_write(m4k_mmu_cr0_read() | M4K_MMU_CR0_PG);
    g_enabled = 1;

    mkrn_console_write("[PAGING] PG on: pd=0x");
    mkrn_console_write_hex((uint32_t)g_pd);
    mkrn_console_write(g_has_pge ? " PSE+PGE" : " PSE");
    mkrn_console_write(" identity<=");
    mkrn_console_write_hex(limit);
    mkrn_console_write(" kmap=0x");
    mkrn_console_write_hex(M4K_LAYOUT_KMAP_BASE);
    mkrn_console_write("\n");
}

/* White-box: print the rolling window's page tables (PD entry, PT
 * address, every non-zero PTE) for bring-up and the selftest. */
void mkrn_paging_debug_dump(void)
{
    mkrn_console_write("[PAGING] pd=0x");
    mkrn_console_write_hex((uint32_t)g_pd);
    mkrn_console_write("\n");
    for (int i = 0; i < M4K_LAYOUT_ROLL_PDE_N; i++) {
        mkrn_console_write("[PAGING] roll[");
        mkrn_console_write_dec((uint32_t)i);
        mkrn_console_write("] pde=0x");
        mkrn_console_write_hex(g_pd ? g_pd[M4K_LAYOUT_ROLL_PDE_LO + i] : 0);
        mkrn_console_write(" pt=0x");
        mkrn_console_write_hex((uint32_t)g_roll_pt[i]);
        if (g_roll_pt[i]) {
            for (int j = 0; j < 1024; j++) {
                if (g_roll_pt[i][j]) {
                    mkrn_console_write(" [");
                    mkrn_console_write_hex((uint32_t)j);
                    mkrn_console_write("]=0x");
                    mkrn_console_write_hex(g_roll_pt[i][j]);
                }
            }
        }
        mkrn_console_write("\n");
    }
}
