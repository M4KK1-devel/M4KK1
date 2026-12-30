/*
 * M4KK1 4P1 - passby.h
 * Description: passby — on-demand, fast, per-address-space paging.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * passby is the MMU feature behind design decision D4-B (one page
 * directory for the whole system).  A page gets a physical frame only
 * when it is first touched, its PTE is installed only at that moment,
 * and a context switch moves ONLY the resident PTEs of the two
 * address spaces involved (R_out + R_in writes), never the 6144
 * slots of the rolling window.  See docs/design/mmu-plan.md ch. 9.
 *
 * Invariants (chapter 9.0):
 *   I1  an untouched page gets neither a frame nor a PTE
 *   I2  the resident PTEs of an address space that left the CPU are
 *       cleared before the next one is installed
 *   I3  there is one page directory and six rolling page tables
 *   I4  PDE 0-1 and 8+ are never written after mkrn_paging_init()
 */

#pragma once

#include <stdint.h>
#include <m4k_layout.h>

#define PB_SLOT_MAX     (M4K_LAYOUT_ROLL_PDE_N * 1024)   /* 6144 */
#define PB_RES_MAX      2048        /* resident pages per address space */
#define PB_VMA_MAX      12
#define PB_RO_MAX       16          /* read-only ranges (text/rodata) */
#define PB_ARENA_WORDS  (M4K_LAYOUT_ARENA_SLOTS / 32)

#define PB_R            1u
#define PB_W            2u
#define PB_X            4u

enum pb_kind {
    PB_ZERO = 0,                    /* anonymous: bss / heap / stack */
    PB_FILE = 1                     /* file-backed: ELF LOAD segment */
};

/* One virtual memory area of an address space. */
struct pb_vma {
    uint32_t lo;                     /* page-aligned, half open */
    uint32_t hi;
    uint32_t file_off;              /* PB_FILE: file offset of `lo` */
    uint32_t file_end;              /* absolute file offset of data end */
    uint8_t  kind;
    uint8_t  prot;                  /* PB_R | PB_W | PB_X */
    uint8_t  pad[2];
};

/* One resident page = a snapshot of one rolling PTE slot. */
struct pb_slot {
    uint32_t idx;                   /* slot = pde_local * 1024 + pte_local */
    uint32_t pte;
    uint32_t stamp;                 /* fill order, FIFO eviction */
};

struct mkrn_as {
    uint32_t id;
    uint32_t npages;                /* size of this object, for free */
    struct pb_vma vma[PB_VMA_MAX];
    uint8_t  vma_n;
    struct { uint32_t lo, hi; } ro[PB_RO_MAX];   /* page-aligned */
    uint8_t  ro_n;
    struct pb_slot res[PB_RES_MAX];              /* sorted by idx */
    uint32_t res_n;
    uint32_t brk_lo;                /* heap VMA start (page aligned) */
    uint32_t brk_end;               /* heap ceiling */
    int32_t  elf_fd;                /* file backing, -1 = none */
    const uint8_t *elf_img;        /* in-memory backing (init), or NULL */
    uint32_t elf_size;
    uint32_t frames_live;
    uint32_t stamp;
    uint32_t arena_mask[PB_ARENA_WORDS]; /* surface slots attached to this AS */
    uint32_t arena_all;             /* compositor: every slot visible */
};

/* White-box counters (docs/design/mmu-plan.md 9.8). */
struct pb_stat {
    uint32_t switches, fast_switches, pte_writes;
    uint32_t faults, fills, segv, evicts, enomem, efaults, kernel_faults;
    uint32_t frames_live, frames_peak;
    uint32_t pool_free, pool_total;
    uint32_t as_count;
};

/* ── Address-space construction ─────────────────────────────────── */

void mkrn_passby_init(void);
const struct pb_stat *mkrn_pb_stat(void);

struct mkrn_as *mkrn_pb_as_alloc(void);
int   mkrn_pb_vma_add_file(struct mkrn_as *as, uint32_t vaddr, uint32_t memsz,
                           uint32_t off, uint32_t filesz, uint8_t prot);
int   mkrn_pb_vma_add_zero(struct mkrn_as *as, uint32_t vaddr, uint32_t len,
                           uint8_t prot);
int   mkrn_pb_vma_add_zero_ex(struct mkrn_as *as, uint32_t vaddr, uint32_t len,
                              uint8_t prot, int is_stack);
int   mkrn_pb_vma_add_ro(struct mkrn_as *as, uint32_t vaddr, uint32_t len);
int   mkrn_pb_vma_add_stack(struct mkrn_as *as);
void  mkrn_pb_as_set_backing(struct mkrn_as *as, int fd,
                             const uint8_t *img, uint32_t size);
/** Duplicate a file backing outside the shell's standard and saved descriptors. */
int mkrn_pb_dup_backing(int fd);
/* fork(): new AS with the same VMAs and private copies of every
 * resident page.  NULL on allocation failure. */
struct mkrn_as *mkrn_pb_as_copy(struct mkrn_as *parent);
void  mkrn_pb_as_destroy(struct mkrn_as *as);
void  mkrn_pb_as_release_range(struct mkrn_as *as, uint32_t lo, uint32_t hi);

/* ── Scheduling ─────────────────────────────────────────────────── */

struct mkrn_as *mkrn_pb_current(void);
/* Install `next`'s resident PTEs and arena slots; NULL = kernel AS. */
void  mkrn_pb_switch(struct mkrn_as *next);

/* ── User-pointer validation (uaccess.c builds on this) ─────────── */

/* 1 when [ptr, ptr+len) lies in an area the current process may
 * access from ring 3 (rolling window VMAs, arena slots, pinned
 * user regions), 0 otherwise. */
int   mkrn_pb_check_user(const struct mkrn_as *as, uint32_t ptr,
                         uint32_t len);
