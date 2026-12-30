/*
 * M4KK1 4P1 - m4k_layout.h
 * Description: Single source of truth for the fixed virtual layout.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * Every address the MMU design relies on lives here.  Kernel code must
 * use these names instead of numeric literals so that the layout can be
 * reviewed (and asserted) in one place.  See docs/design/mmu-plan.md.
 */

#ifndef _M4KK1_LAYOUT_H_
#define _M4KK1_LAYOUT_H_

/* ── Low memory: kernel image + linker heap (supervisor) ──
 * Image at 0x100000, linker heap 4 MiB after it (well below 8 MiB). */
#define M4K_LAYOUT_KERNEL_BASE     0x00100000u

/* ── Rolling window: per-address-space physical pages (passby) ──
 * PDE 2..7.  The only part of the page directory whose PTEs ever
 * change after boot.  User ELFs are loaded here. */
#define M4K_LAYOUT_ROLL_LO         0x00800000u
#define M4K_LAYOUT_ROLL_HI         0x02000000u
#define M4K_LAYOUT_ROLL_PDE_LO     2
#define M4K_LAYOUT_ROLL_PDE_N      6

/* ── Frame pool (docs/design/mmu-plan.md 16.1, option B2) ──
 * Physical 8..32 MiB is shadowed by the rolling window (its virtual
 * addresses no longer map to the same physical frames), so the buddy
 * allocator must never hand those pages out.  passby uses them as a
 * private frame pool that is only ever touched through user virtual
 * addresses. */
#define M4K_LAYOUT_POOL_LO         0x00800000u
#define M4K_LAYOUT_POOL_HI         0x02000000u

/* ── User stack (one per address space) ──
 * 64 KiB below STACK_TOP; the page below STACK_BASE is never mapped
 * and acts as a guard page (P4). */
#define M4K_LAYOUT_STACK_TOP        0x01F00000u
#define M4K_LAYOUT_STACK_SIZE      0x00010000u
#define M4K_LAYOUT_STACK_BASE      (M4K_LAYOUT_STACK_TOP - M4K_LAYOUT_STACK_SIZE)
#define M4K_LAYOUT_STACK_GUARD     (M4K_LAYOUT_STACK_BASE - 0x1000u)

/* ── Pinned regions: identity, resident in every address space ── */
#define M4K_LAYOUT_RAMDISK_LO      0x02000000u    /* YAFS backing, supervisor */
#define M4K_LAYOUT_RAMDISK_HI      0x03000000u
#define M4K_LAYOUT_GUIWIN_LO       0x03000000u    /* legacy fixed GUI window */
#define M4K_LAYOUT_GUIWIN_HI       0x04000000u

/* ── Shared window: copland_shm, mailboxes, conn table ──
 * Virtual == physical, one 4 MiB PSE page, user read/write, resident
 * in every address space.  Carved out of the buddy zone. */
#define M4K_LAYOUT_SHARED_LO       0x04000000u
#define M4K_LAYOUT_SHARED_HI       0x04400000u
#define M4K_LAYOUT_SHM_BASE         0x04000000u    /* struct copland_shm   */
#define M4K_LAYOUT_TERM_MB         0x04010000u    /* terminal key mailbox  */
#define M4K_LAYOUT_CONN_BASE       0x04020000u    /* protocol conn table   */
#define M4K_LAYOUT_MOUSE_CELL      0x04030000u    /* mouse event cell      */
#define M4K_LAYOUT_MAILBOX_BASE    0x04040000u    /* 16 x 4 KiB app mailboxes */
#define M4K_LAYOUT_MAILBOX_N       16
/* Protocol client connections.  A struct cp_conn used to be a static
 * in the client's .bss, which only worked while every process shared
 * one flat address space; under passby the daemon cannot read another
 * address space, so each client's connection now lives in the shared
 * window at a fixed per-slot address (slot i -> CONN_BASE + i *
 * CONN_STRIDE), paired with entry i of the conn table. */
#define M4K_LAYOUT_CONN_AREA        0x04080000u
#define M4K_LAYOUT_CONN_STRIDE      0x00004000u    /* > sizeof(struct cp_conn) */
#define M4K_LAYOUT_CONN_N           8u             /* == CP_CONN_SLOTS */

/* Copland publishes packed masks here before setting ready. Only the
 * masks are shared, never client-side metrics, pointers or array bounds. */
#define M4K_LAYOUT_GLYPHS          0x043e0000u
#define M4K_LAYOUT_GLYPHS_END      0x04400000u

/* ── Buddy zone ── */
#define M4K_LAYOUT_BUDDY_LO        0x04400000u
#define M4K_LAYOUT_IDENTITY_LIMIT   0x20000000u    /* 512 MiB */

/* ── Surface arena (docs/design/mmu-plan.md 16.2, S2) ──
 * Pixel buffers that the compositor reads across address spaces.  It
 * must sit at or above IDENTITY_LIMIT so that it never shadows RAM on
 * any machine the buddy allocator can serve.  One page table per live
 * slot; the page directory entry of a slot is visible only in the
 * address spaces that attached it (per-AS mask, passby). */
#define M4K_LAYOUT_ARENA_LO         0x20000000u
#define M4K_LAYOUT_ARENA_SLOT       0x00400000u
#define M4K_LAYOUT_ARENA_SLOTS      128
#define M4K_LAYOUT_ARENA_HI         \
    (M4K_LAYOUT_ARENA_LO + M4K_LAYOUT_ARENA_SLOT * M4K_LAYOUT_ARENA_SLOTS)

/* ── Kernel mapping of the frame pool ──
 * Pool frames (physical 8..32 MiB) have no identity virtual address,
 * so the kernel reaches them through this fixed supervisor window:
 * kmap_va(pa) = pa - POOL_LO + KMAP_BASE.  Six page tables, written
 * once at boot.  It sits above the surface arena and below the PCI
 * hole (QEMU i440fx places BARs from 0xF0000000 up), and occupies
 * exactly six page-directory entries (0x300..0x305) — the old
 * 0xFF000000 base started at PDE 1020 and ran off the end of the
 * directory, straight into the first rolling page table. */
#define M4K_LAYOUT_KMAP_BASE        0xC0000000u
#define M4K_LAYOUT_KMAP_HI          \
    (M4K_LAYOUT_KMAP_BASE + M4K_LAYOUT_POOL_HI - M4K_LAYOUT_POOL_LO)

/* ── Highest virtual address a user pointer may legally take ──
 * Used by the page-fault path to tell "wild user pointer handed to a
 * syscall" (EFAULT) from "kernel dereference bug" (halt). */
#define M4K_LAYOUT_USER_LIMIT       M4K_LAYOUT_ARENA_HI

/* ── Compile-time layout checks ──
 * Expressed as negative-size arrays so they work in every -std mode. */
#define M4K_LAYOUT_CHECK(name, cond) \
    typedef char m4k_layout_check_##name[(cond) ? 1 : -1]

M4K_LAYOUT_CHECK(roll_in_pool,
    M4K_LAYOUT_ROLL_LO == M4K_LAYOUT_POOL_LO
    && M4K_LAYOUT_ROLL_HI == M4K_LAYOUT_POOL_HI);
M4K_LAYOUT_CHECK(roll_below_ramdisk,
    M4K_LAYOUT_ROLL_HI <= M4K_LAYOUT_RAMDISK_LO);
M4K_LAYOUT_CHECK(stack_in_roll,
    M4K_LAYOUT_STACK_BASE >= M4K_LAYOUT_ROLL_LO
    && M4K_LAYOUT_STACK_TOP <= M4K_LAYOUT_ROLL_HI);
M4K_LAYOUT_CHECK(shared_above_guiwin,
    M4K_LAYOUT_SHARED_LO >= M4K_LAYOUT_GUIWIN_HI);
M4K_LAYOUT_CHECK(buddy_above_shared,
    M4K_LAYOUT_BUDDY_LO >= M4K_LAYOUT_SHARED_HI);
M4K_LAYOUT_CHECK(shared_is_one_pse_page,
    (M4K_LAYOUT_SHARED_LO & 0x3FFFFFu) == 0
    && M4K_LAYOUT_SHARED_HI - M4K_LAYOUT_SHARED_LO == 0x400000u);
M4K_LAYOUT_CHECK(roll_pde_covers_window,
    (M4K_LAYOUT_ROLL_LO >> 22) == M4K_LAYOUT_ROLL_PDE_LO
    && (M4K_LAYOUT_ROLL_HI >> 22)
       == M4K_LAYOUT_ROLL_PDE_LO + M4K_LAYOUT_ROLL_PDE_N);
M4K_LAYOUT_CHECK(arena_above_identity,
    M4K_LAYOUT_ARENA_LO >= M4K_LAYOUT_IDENTITY_LIMIT);
M4K_LAYOUT_CHECK(kmap_above_arena,
    M4K_LAYOUT_KMAP_BASE >= M4K_LAYOUT_ARENA_HI
    && (M4K_LAYOUT_KMAP_BASE >> 22) + M4K_LAYOUT_ROLL_PDE_N <= 1024
    && M4K_LAYOUT_KMAP_HI <= 0xF0000000u);
M4K_LAYOUT_CHECK(arena_fits_pde_range,
    (M4K_LAYOUT_ARENA_HI >> 22) <= 1024
    && (M4K_LAYOUT_ARENA_LO & 0x3FFFFFu) == 0);
M4K_LAYOUT_CHECK(stack_guard_unmapped,
    M4K_LAYOUT_STACK_GUARD >= M4K_LAYOUT_ROLL_LO);
M4K_LAYOUT_CHECK(mailbox_fits_window,
    M4K_LAYOUT_MAILBOX_BASE
        + M4K_LAYOUT_MAILBOX_N * 0x1000u
    <= M4K_LAYOUT_SHARED_HI);
M4K_LAYOUT_CHECK(glyph_cache_fits,
    M4K_LAYOUT_GLYPHS >= M4K_LAYOUT_CONN_AREA + M4K_LAYOUT_CONN_N * M4K_LAYOUT_CONN_STRIDE
    && M4K_LAYOUT_GLYPHS_END <= M4K_LAYOUT_SHARED_HI);
M4K_LAYOUT_CHECK(conn_area_fits_window,
    M4K_LAYOUT_CONN_AREA >= M4K_LAYOUT_MAILBOX_BASE
        + M4K_LAYOUT_MAILBOX_N * 0x1000u
    && M4K_LAYOUT_CONN_AREA + M4K_LAYOUT_CONN_N * M4K_LAYOUT_CONN_STRIDE
        <= M4K_LAYOUT_SHARED_HI);

#endif /* _M4KK1_LAYOUT_H_ */
