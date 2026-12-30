/*
 * M4KK1 4P1 - surface.c
 * Description: Surface arena — cross-process pixel buffers.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * See surface.h.  A slot is a 4 MiB window of virtual address space at
 * M4K_LAYOUT_ARENA_LO + slot * 4 MiB, backed by one page table whose
 * pages are allocated on first touch.  Which slots an address space
 * may see is a per-AS bit mask (struct mkrn_as.arena_mask); passby
 * publishes the mask into the page directory on every context switch
 * (mkrn_surface_switch).  The compositor sets arena_all and sees every
 * slot.
 */

#include "surface.h"
#include "video.h"
#include "paging.h"
#include "process.h"
#include "memory.h"
#include "console.h"
#include <string.h>

struct surface_slot {
    uint32_t owner;                 /* 0 = free */
    uint32_t bytes;
};

static struct surface_slot g_slot[M4K_SURFACE_SLOTS];
static uint32_t g_owned[PB_ARENA_WORDS];    /* slots with a live owner */
static uint32_t g_pub[PB_ARENA_WORDS]; /* slot mask currently in the PD */
static struct m4k_surface_stat g_sstat;

static int slot_bit_on(const uint32_t *mask, int s)
{
    return (mask[s >> 5] & (1u << (s & 31))) != 0;
}

static void slot_bit_set(uint32_t *mask, int s)
{
    mask[s >> 5] |= 1u << (s & 31);
}

static void slot_bit_clear(uint32_t *mask, int s)
{
    mask[s >> 5] &= ~(1u << (s & 31));
}

const struct m4k_surface_stat *m4k_surface_stat(void)
{
    return &g_sstat;
}

uint32_t mkrn_surface_switch(const struct mkrn_as *next)
{
    uint32_t n = 0;
    for (int w = 0; w < PB_ARENA_WORDS; w++) {
        /* A compositor (arena_all) sees exactly the owned slots: newly
         * allocated slots appear on its next switch without help, and
         * no page table is wasted on an idle slot. */
        uint32_t want = 0;
        if (next)
            want = next->arena_all ? g_owned[w] : next->arena_mask[w];
        uint32_t diff = want ^ g_pub[w];
        while (diff) {
            int b = __builtin_ctz(diff);
            int s = w * 32 + b;
            uint32_t bit = 1u << b;
            diff &= ~bit;
            if (want & bit) {
                if (!mkrn_paging_arena_pt(s))
                    continue;       /* no memory for the PT: stay hidden */
                mkrn_paging_arena_pde_set(s, 1);
                g_pub[w] |= bit;
            } else {
                mkrn_paging_arena_pde_set(s, 0);
                g_pub[w] &= ~bit;
            }
            n++;
        }
    }
    return n;
}

static int slot_visible(const struct mkrn_as *as, int s)
{
    return as && (as->arena_all ? slot_bit_on(g_owned, s)
                                : slot_bit_on(as->arena_mask, s));
}

int mkrn_surface_fault(uint32_t va, const struct mkrn_as *as)
{
    int s = (int)((va - M4K_LAYOUT_ARENA_LO) / M4K_SURFACE_BYTES);
    if (s < 0 || s >= M4K_SURFACE_SLOTS || !slot_visible(as, s))
        return -1;
    uint32_t *pt = mkrn_paging_arena_pt(s);
    if (!pt)
        return -1;
    uint32_t pa = (uint32_t)mkrn_memory_alloc_page(1);
    if (!pa) {
        g_sstat.enomem++;
        return -1;
    }
    mkrn_memset((void *)pa, 0, M4K_PAGE_SIZE);
    pt[M4K_PT_INDEX(va)] = pa | M4K_PTE_P | M4K_PTE_RW | M4K_PTE_US;
    g_sstat.faults++;
    return 0;
}

static void slot_release_frames(int s)
{
    uint32_t *pt = mkrn_paging_arena_pt(s);
    if (!pt)
        return;
    for (int j = 0; j < 1024; j++) {
        if (pt[j] & M4K_PTE_P)
            mkrn_memory_free_page((void *)(pt[j] & ~0xFFFu), 1);
        pt[j] = 0;
    }
}

/* Free a slot and detach it from every address space. */
static void slot_release(int s)
{
    slot_release_frames(s);
    g_slot[s].owner = 0;
    g_slot[s].bytes = 0;
    slot_bit_clear(g_owned, s);
    g_sstat.slots_used--;

    uint32_t pids[256];
    uint32_t np = mkrn_process_get_pids(pids, 256);
    for (uint32_t i = 0; i < np; i++) {
        mkrn_process_t *p = mkrn_process_find(pids[i]);
        if (p && p->as)
            slot_bit_clear(p->as->arena_mask, s);
    }
    int w = s >> 5;
    uint32_t bit = 1u << (s & 31);
    if (g_pub[w] & bit) {
        mkrn_paging_arena_pde_set(s, 0);
        g_pub[w] &= ~bit;
        mkrn_paging_flush_all();
    }
}

uint32_t m4k_surface_alloc(uint32_t bytes)
{
    mkrn_process_t *cur = mkrn_process_get_current();
    if (!cur || !cur->as || bytes == 0 || bytes > M4K_SURFACE_BYTES)
        return 0;

    for (int s = 0; s < M4K_SURFACE_SLOTS; s++) {
        if (g_slot[s].owner)
            continue;
        uint32_t *pt = mkrn_paging_arena_pt(s);
        if (!pt)
            return 0;
        slot_release_frames(s);             /* stale frames, if any */
        g_slot[s].owner = cur->pid;
        g_slot[s].bytes = bytes;
        g_sstat.slots_used++;
        g_sstat.allocs++;

        slot_bit_set(g_owned, s);
        slot_bit_set(cur->as->arena_mask, s);
        int w = s >> 5;
        uint32_t bit = 1u << (s & 31);
        if (cur->as == mkrn_pb_current() && !(g_pub[w] & bit)) {
            mkrn_paging_arena_pde_set(s, 1);
            g_pub[w] |= bit;
            mkrn_paging_flush_all();          /* PDE changed under us */
        }
        return M4K_LAYOUT_ARENA_LO + (uint32_t)s * M4K_SURFACE_BYTES;
    }
    return 0;
}

/** Return the PID for an attached pixel buffer, zero for a freed slot. */
int mkrn_surface_owner(uint32_t va) {
	mkrn_process_t *cur = mkrn_process_get_current();
	if (!cur || !cur->as || va < M4K_LAYOUT_ARENA_LO || va >= M4K_LAYOUT_ARENA_HI)
		return -1;
	uint32_t offset = va - M4K_LAYOUT_ARENA_LO;
	int s = offset / M4K_SURFACE_BYTES;
	if (!cur->as->arena_all && !slot_bit_on(cur->as->arena_mask, s))
		return -1;
	if (g_slot[s].owner && offset % M4K_SURFACE_BYTES >= g_slot[s].bytes)
		return -1;
	return (int)g_slot[s].owner;
}

int m4k_surface_free(uint32_t va)
{
    if (va < M4K_LAYOUT_ARENA_LO || va >= M4K_LAYOUT_ARENA_HI)
        return -1;
    int s = (int)((va - M4K_LAYOUT_ARENA_LO) / M4K_SURFACE_BYTES);
    mkrn_process_t *cur = mkrn_process_get_current();
    if (!cur || g_slot[s].owner != cur->pid)
        return -1;
    slot_release(s);
    g_sstat.frees++;
    return 0;
}

int m4k_surface_attach_all(void)
{
    mkrn_process_t *cur = mkrn_process_get_current();
    if (!cur || !cur->as)
        return -1;
    cur->as->arena_all = 1;
    if (cur->as == mkrn_pb_current()) {
        mkrn_surface_switch(cur->as);
        mkrn_paging_flush_all();              /* PDEs changed under us */
    }
    return 0;
}

void m4k_surface_owner_exit(uint32_t pid)
{
#ifdef M4K_FULL
	mkrn_display_owner_exit(pid);
#endif
    for (int s = 0; s < M4K_SURFACE_SLOTS; s++) {
        if (g_slot[s].owner == pid)
            slot_release(s);
    }
}

/* Validate a user buffer range before kernel-side blit reads it.
 * If the range lies inside the surface arena, confirm the slot is
 * currently owned, the span stays within that slot, and the active
 * address space is permitted to read it (ensuring the PDE is live).
 * Prevents [PF] EFAULT when a client exits or is killed concurrently
 * with a compositor blit. */
int mkrn_surface_range_valid(uint32_t va, uint32_t bytes)
{
    if (bytes == 0)
        return 1;
    if (va + bytes < va)
        return 0;
    if (va >= M4K_LAYOUT_ARENA_LO && va < M4K_LAYOUT_ARENA_HI) {
        int s = (int)((va - M4K_LAYOUT_ARENA_LO) / M4K_SURFACE_BYTES);
        uint32_t off = (va - M4K_LAYOUT_ARENA_LO) % M4K_SURFACE_BYTES;
        if (s < 0 || s >= M4K_SURFACE_SLOTS)
            return 0;
        if (!g_slot[s].owner)
            return 0;
        if (bytes > M4K_SURFACE_BYTES - off)
            return 0;
        mkrn_process_t *cur = mkrn_process_get_current();
        if (!cur || !slot_visible(cur->as, s))
            return 0;
        int w = s >> 5;
        uint32_t bit = 1u << (s & 31);
        if (!(g_pub[w] & bit)) {
            if (!mkrn_paging_arena_pt(s))
                return 0;
            mkrn_paging_arena_pde_set(s, 1);
            g_pub[w] |= bit;
            mkrn_paging_flush_all();
        }
        return 1;
    }
    if (va >= M4K_LAYOUT_ARENA_HI)
        return 0;
    if (va < M4K_LAYOUT_ARENA_LO && va + bytes > M4K_LAYOUT_ARENA_LO)
        return 0;
    return 1;
}
