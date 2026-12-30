/*
 * M4KK1 4P1 - surface.h
 * Description: Surface arena — cross-process pixel buffers.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * The arena (docs/design/mmu-plan.md 16.2, option S2) gives every
 * surface a private 4 MiB slot of virtual address space at 0x20000000+.
 * A client allocates a slot, draws into it, and publishes the address
 * as surface->buffer_ptr; the compositor reads the pixels in place.  A
 * slot's page directory entry is visible only in the address spaces
 * that attached it, so one client can neither read nor write another
 * client's surface (or its code).
 */

#pragma once

#include <stdint.h>
#include <m4k_layout.h>
#include <passby.h>

#define M4K_SURFACE_SLOTS   M4K_LAYOUT_ARENA_SLOTS
#define M4K_SURFACE_BYTES  M4K_LAYOUT_ARENA_SLOT

/* Called by passby on every address-space switch: publish the arena
 * slots `next` may see.  Returns the number of PDEs written. */
uint32_t mkrn_surface_switch(const struct mkrn_as *next);

/* Page fault inside the arena: allocate the frame for a page of a
 * slot visible to `as`.  Returns 0 when installed, -1 otherwise. */
int   mkrn_surface_fault(uint32_t va, const struct mkrn_as *as);

/* syscall bodies: return slot VA (alloc) / 0 / -1 */
uint32_t m4k_surface_alloc(uint32_t bytes);
int   mkrn_surface_owner(uint32_t va);
int   m4k_surface_free(uint32_t va);
int   m4k_surface_attach_all(void);
void  m4k_surface_owner_exit(uint32_t pid);

struct m4k_surface_stat {
    uint32_t slots_used;
    uint32_t allocs, frees, faults, enomem;
};
const struct m4k_surface_stat *m4k_surface_stat(void);
