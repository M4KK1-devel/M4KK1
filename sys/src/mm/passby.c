/*
 * M4KK1 4P1 - passby.c
 * Description: passby — on-demand, fast, per-address-space paging.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * One page directory serves the whole system (D4-B).  The six page
 * tables of the rolling window (8..32 MiB, PDE 2..7) are the only
 * place where address spaces differ: each `struct mkrn_as` keeps an
 * ordered array of the PTE slots it has resident, and a context switch
 * writes exactly those entries — R_out clears plus R_in installs —
 * followed by a single CR3 reload.  Nothing else in the page directory
 * ever changes (invariant I4).  See docs/design/mmu-plan.md ch. 9.
 *
 * Frame sources (16.1, option B2):
 *   pool  physical 8..32 MiB — shadowed by the rolling window, so it
 *                           has no identity VA; reached via kmap
 *   buddy physical 68 MiB+  — pool exhausted
 * Only this file allocates user frames; everything else (page tables,
 * kernel stacks, heap, arena frames) comes from the buddy zone and is
 * never shadowed.
 */

#include "passby.h"
#include "paging.h"
#include "surface.h"
#include "memory.h"
#include "vfs.h"
#include "process.h"
#include "signal.h"
#include "kernel.h"
#include "console.h"
#include "idt.h"
#include "mmu.h"
#include <string.h>

/* Non-zero while a syscall is executing (idt.asm): a kernel-mode fault
 * on a user-range address is then a wild user pointer, not a bug. */
extern uint32_t g_sys_rec_esp;

static struct mkrn_as *g_cur;          /* NULL = kernel address space */
static struct pb_stat g_stat;
static uint32_t g_as_next_id = 1;

/* ── Frame pool: physical 8..32 MiB (6144 frames, 768-byte bitmap) ── */
#define POOL_FRAMES \
    ((M4K_LAYOUT_POOL_HI - M4K_LAYOUT_POOL_LO) >> 12)
static uint32_t g_pool_bm[POOL_FRAMES / 32];
static uint32_t g_pool_hint;

static int pb_in_pool(uint32_t pa)
{
    return pa >= M4K_LAYOUT_POOL_LO && pa < M4K_LAYOUT_POOL_HI;
}

static uint32_t pb_pool_alloc(void)
{
    for (uint32_t n = 0; n < POOL_FRAMES / 32; n++) {
        uint32_t w = (g_pool_hint + n) % (POOL_FRAMES / 32);
        if (g_pool_bm[w] == 0xFFFFFFFFu)
            continue;
        for (uint32_t b = 0; b < 32; b++) {
            uint32_t m = 1u << b;
            if (g_pool_bm[w] & m)
                continue;
            g_pool_bm[w] |= m;
            g_pool_hint = w;
            g_stat.pool_free--;
            return M4K_LAYOUT_POOL_LO + ((w * 32 + b) << 12);
        }
    }
    return 0;
}

static void pb_pool_free(uint32_t pa)
{
    uint32_t f = (pa - M4K_LAYOUT_POOL_LO) >> 12;
    g_pool_bm[f >> 5] &= ~(1u << (f & 31));
    g_stat.pool_free++;
}

/* ── Frames ─────────────────────────────────────────────────────── */

static uint32_t pb_frame_alloc(void)
{
    uint32_t pa = pb_pool_alloc();
    if (pa)
        return pa;
    return (uint32_t)mkrn_memory_alloc_page(1);
}

static void pb_frame_free(uint32_t pa)
{
    if (!pa)
        return;
    if (pb_in_pool(pa))
        pb_pool_free(pa);
    else
        mkrn_memory_free_page((void *)pa, 1);
}

static void frame_live_inc(void)
{
    g_stat.frames_live++;
    if (g_stat.frames_live > g_stat.frames_peak)
        g_stat.frames_peak = g_stat.frames_live;
}

/* ── Resident set (ordered by slot index) ───────────────────────── */

static uint32_t slot_va(uint32_t idx)
{
    return M4K_LAYOUT_ROLL_LO + idx * M4K_PAGE_SIZE;
}

static uint32_t *slot_pte(uint32_t idx)
{
    return mkrn_paging_roll_pte(slot_va(idx));
}

/* First position whose index is >= idx. */
static uint32_t pb_res_lower(const struct mkrn_as *as, uint32_t idx)
{
    uint32_t lo = 0, hi = as->res_n;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (as->res[mid].idx < idx)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

static int32_t pb_res_find(const struct mkrn_as *as, uint32_t idx)
{
    uint32_t p = pb_res_lower(as, idx);
    if (p < as->res_n && as->res[p].idx == idx)
        return (int32_t)p;
    return -1;
}

static struct pb_vma *pb_vma_find(const struct mkrn_as *as, uint32_t va)
{
    for (uint32_t i = 0; i < as->vma_n; i++) {
        if (va >= as->vma[i].lo && va < as->vma[i].hi)
            return (struct pb_vma *)&as->vma[i];
    }
    return NULL;
}

static int pb_is_ro(const struct mkrn_as *as, uint32_t va)
{
    for (uint32_t i = 0; i < as->ro_n; i++) {
        if (va >= as->ro[i].lo && va < as->ro[i].hi)
            return 1;
    }
    return 0;
}

/* Drop resident entry `pos`: clear its PTE and release the frame. */
static void pb_res_drop(struct mkrn_as *as, uint32_t pos)
{
    uint32_t idx = as->res[pos].idx;
    uint32_t pte = as->res[pos].pte;
    uint32_t *p = slot_pte(idx);
    if (p && (*p & ~0xFFFu) == (pte & ~0xFFFu)) {
        *p = 0;
        if (as == g_cur)
            m4k_mmu_invlpg(slot_va(idx));
    }
    pb_frame_free(pte & ~0xFFFu);
    as->frames_live--;
    g_stat.frames_live--;
    if (pos + 1 < as->res_n)
        mkrn_memmove(&as->res[pos], &as->res[pos + 1],
                     (as->res_n - pos - 1) * sizeof(struct pb_slot));
    as->res_n--;
}

/* Resident set full: retire the oldest clean read-only file page.
 * Anonymous and writable pages have no swap, so they must stay. */
static int pb_evict_one(struct mkrn_as *as)
{
    int32_t best = -1;
    for (uint32_t i = 0; i < as->res_n; i++) {
        uint32_t va = slot_va(as->res[i].idx);
        struct pb_vma *v = pb_vma_find(as, va);
        if (!v || v->kind != PB_FILE || !pb_is_ro(as, va))
            continue;
        if (best < 0 || (int32_t)(as->res[i].stamp - as->res[best].stamp) < 0)
            best = (int32_t)i;
    }
    if (best < 0)
        return -1;
    pb_res_drop(as, (uint32_t)best);
    g_stat.evicts++;
    return 0;
}

/* Insert (idx, pte) keeping the array ordered. */
static int pb_res_insert(struct mkrn_as *as, uint32_t idx, uint32_t pte)
{
    if (as->res_n >= PB_RES_MAX && pb_evict_one(as) != 0)
        return -1;
    uint32_t p = pb_res_lower(as, idx);
    if (p < as->res_n)
        mkrn_memmove(&as->res[p + 1], &as->res[p],
                     (as->res_n - p) * sizeof(struct pb_slot));
    as->res[p].idx = idx;
    as->res[p].pte = pte;
    as->res[p].stamp = as->stamp++;
    as->res_n++;
    return 0;
}

/* ── Page fill: allocate a frame and back it ───────────────────── */

static int pb_fill(struct mkrn_as *as, struct pb_vma *v, uint32_t va)
{
    uint32_t pa = pb_frame_alloc();
    if (!pa) {
        g_stat.enomem++;
        return -1;
    }
    uint8_t *fp = (uint8_t *)m4k_paging_frame_ptr(pa);
    mkrn_memset(fp, 0, M4K_PAGE_SIZE);

    if (v->kind == PB_FILE) {
        uint32_t off = v->file_off + (va - v->lo);
        uint32_t n = (off < v->file_end) ? (v->file_end - off) : 0;
        if (n > M4K_PAGE_SIZE)
            n = M4K_PAGE_SIZE;
        if (n) {
            if (as->elf_fd >= 0) {
                if (mkrn_vfs_pread(as->elf_fd, fp, n, off) != (int)n) {
                    pb_frame_free(pa);
                    g_stat.enomem++;
                    return -1;
                }
            } else if (as->elf_img && off + n <= as->elf_size) {
                mkrn_memcpy(fp, as->elf_img + off, n);
            } else {
                pb_frame_free(pa);
                g_stat.enomem++;
                return -1;
            }
        }
    }

    uint32_t idx = (va - M4K_LAYOUT_ROLL_LO) >> 12;
    uint32_t pte = pa | M4K_PTE_P | M4K_PTE_US
                   | (pb_is_ro(as, va) ? 0u : M4K_PTE_RW);
    if (pb_res_insert(as, idx, pte) != 0) {
        pb_frame_free(pa);
        return -1;
    }
    uint32_t *p = slot_pte(idx);
    if (!p) {
        pb_res_drop(as, pb_res_find(as, idx));
        return -1;
    }
    *p = pte;                    /* slot was non-present: no stale TLB */
    as->frames_live++;
    frame_live_inc();
    g_stat.fills++;
    return 0;
}

/* ── Address-space construction ─────────────────────────────────── */

void mkrn_passby_init(void)
{
    mkrn_memset(&g_stat, 0, sizeof(g_stat));
    g_stat.pool_total = POOL_FRAMES;
    g_stat.pool_free = POOL_FRAMES;
    g_cur = NULL;
}

const struct pb_stat *mkrn_pb_stat(void)
{
    return &g_stat;
}

struct mkrn_as *mkrn_pb_as_alloc(void)
{
    uint32_t pages = (sizeof(struct mkrn_as) + M4K_PAGE_SIZE - 1)
                     >> 12;
    struct mkrn_as *as = (struct mkrn_as *)mkrn_memory_alloc_page(pages);
    if (!as)
        return NULL;
    mkrn_memset(as, 0, sizeof(struct mkrn_as));
    as->npages = pages;
    as->id = g_as_next_id++;
    as->elf_fd = -1;
    g_stat.as_count++;
    return as;
}

/* Every VMA must live inside the rolling window.  The user stack
 * range (and its guard page) belongs to the stack VMA alone; any
 * other mapping that would overlap it is refused. */
static int pb_range_ok(uint32_t lo, uint32_t hi, int is_stack)
{
    if (lo < M4K_LAYOUT_ROLL_LO || hi > M4K_LAYOUT_ROLL_HI || lo >= hi)
        return 0;
    if (!is_stack && lo < M4K_LAYOUT_STACK_TOP && hi > M4K_LAYOUT_STACK_GUARD)
        return 0;
    if (is_stack && (lo < M4K_LAYOUT_STACK_BASE
                     || hi > M4K_LAYOUT_STACK_TOP))
        return 0;
    return 1;
}

int mkrn_pb_vma_add_file(struct mkrn_as *as, uint32_t vaddr, uint32_t memsz,
                         uint32_t off, uint32_t filesz, uint8_t prot)
{
    if (!as || as->vma_n >= PB_VMA_MAX || memsz == 0)
        return -1;
    uint32_t lo = vaddr & ~0xFFFu;
    uint32_t hi = (vaddr + memsz + 0xFFFu) & ~0xFFFu;
    if (!pb_range_ok(lo, hi, 0) || filesz > memsz)
        return -1;
    /* The page head before vaddr is file bytes `off - (vaddr-lo)`. */
    struct pb_vma *v = &as->vma[as->vma_n++];
    v->lo = lo;
    v->hi = hi;
    v->file_off = off - (vaddr - lo);
    v->file_end = off + filesz;
    v->kind = PB_FILE;
    v->prot = prot;
    return 0;
}

int mkrn_pb_vma_add_zero(struct mkrn_as *as, uint32_t vaddr, uint32_t len,
                         uint8_t prot)
{
    return mkrn_pb_vma_add_zero_ex(as, vaddr, len, prot, 0);
}

int mkrn_pb_vma_add_zero_ex(struct mkrn_as *as, uint32_t vaddr, uint32_t len,
                            uint8_t prot, int is_stack)
{
    if (!as || as->vma_n >= PB_VMA_MAX || len == 0)
        return -1;
    uint32_t lo = vaddr & ~0xFFFu;
    uint32_t hi = (vaddr + len + 0xFFFu) & ~0xFFFu;
    if (!pb_range_ok(lo, hi, is_stack))
        return -1;
    struct pb_vma *v = &as->vma[as->vma_n++];
    v->lo = lo;
    v->hi = hi;
    v->file_off = 0;
    v->file_end = 0;
    v->kind = PB_ZERO;
    v->prot = prot;
    return 0;
}

/* The user stack VMA: [STACK_BASE, STACK_TOP).  The page just below
 * it (STACK_GUARD) is deliberately left unmapped — and every other
 * VMA is refused if it would reach past STACK_GUARD — so a stack
 * overflow faults instead of silently trampling the heap. */
int mkrn_pb_vma_add_stack(struct mkrn_as *as)
{
    return mkrn_pb_vma_add_zero_ex(as, M4K_LAYOUT_STACK_BASE,
                                   M4K_LAYOUT_STACK_SIZE, PB_R | PB_W, 1);
}

int mkrn_pb_vma_add_ro(struct mkrn_as *as, uint32_t vaddr, uint32_t len)
{
    if (!as || as->ro_n >= PB_RO_MAX || len == 0)
        return -1;
    uint32_t lo = vaddr & ~0xFFFu;
    uint32_t hi = (vaddr + len + 0xFFFu) & ~0xFFFu;
    if (lo < M4K_LAYOUT_ROLL_LO || hi > M4K_LAYOUT_ROLL_HI)
        return -1;
    as->ro[as->ro_n].lo = lo;
    as->ro[as->ro_n].hi = hi;
    as->ro_n++;
    return 0;
}

void mkrn_pb_as_set_backing(struct mkrn_as *as, int fd,
                             const uint8_t *img, uint32_t size)
{
    if (!as)
        return;
    as->elf_fd = fd;
    as->elf_img = img;
    as->elf_size = size;
}

/** Keep lazy ELF reads out of stdio and the shell redirection slots
 * (10 and 11). The procfs descriptor namespace starts at 1000. */
int mkrn_pb_dup_backing(int fd) {
	for (int i = 12; i < M4K_VFS_MAX_FDS && i < 1000; i++) {
		if (!mkrn_vfs_fd_in_use(i))
			return mkrn_vfs_dup2(fd, i);
	}
	return -1;
}

struct mkrn_as *mkrn_pb_as_copy(struct mkrn_as *parent)
{
    if (!parent)
        return NULL;
    struct mkrn_as *as = mkrn_pb_as_alloc();
    if (!as)
        return NULL;

    as->vma_n = parent->vma_n;
    mkrn_memcpy(as->vma, parent->vma, sizeof(as->vma));
    as->ro_n = parent->ro_n;
    mkrn_memcpy(as->ro, parent->ro, sizeof(as->ro));
    as->brk_lo = parent->brk_lo;
    as->brk_end = parent->brk_end;
    as->stamp = parent->stamp;
    as->arena_all = parent->arena_all;
    mkrn_memcpy(as->arena_mask, parent->arena_mask,
                sizeof(as->arena_mask));

    if (parent->elf_fd >= 0) {
        /* A descriptor is global state; the child needs its own
         * reference so that either side may exit first. */
        int dup = mkrn_pb_dup_backing(parent->elf_fd);
        if (dup < 0) {
            mkrn_pb_as_destroy(as);
            return NULL;
        }
        as->elf_fd = dup;
    } else {
        as->elf_fd = -1;
        as->elf_img = parent->elf_img;
        as->elf_size = parent->elf_size;
    }

    /* Private copy of every resident page: no COW, no swap — the
     * child simply owns fresh frames with the same bytes. */
    for (uint32_t i = 0; i < parent->res_n; i++) {
        uint32_t pa = pb_frame_alloc();
        if (!pa) {
            mkrn_pb_as_destroy(as);
            return NULL;
        }
        mkrn_memcpy(m4k_paging_frame_ptr(pa),
                    m4k_paging_frame_ptr(parent->res[i].pte & ~0xFFFu),
                    M4K_PAGE_SIZE);
        uint32_t pte = (parent->res[i].pte & 0xFFFu) | pa;
        as->res[i].idx = parent->res[i].idx;
        as->res[i].pte = pte;
        as->res[i].stamp = parent->res[i].stamp;
        as->res_n++;
        as->frames_live++;
        frame_live_inc();
    }
    return as;
}

void mkrn_pb_as_release_range(struct mkrn_as *as, uint32_t lo, uint32_t hi)
{
    if (!as)
        return;
    lo &= ~0xFFFu;
    uint32_t i = 0;
    while (i < as->res_n) {
        uint32_t va = slot_va(as->res[i].idx);
        if (va >= lo && va < hi)
            pb_res_drop(as, i);
        else
            i++;
    }
}

void mkrn_pb_as_destroy(struct mkrn_as *as)
{
    if (!as)
        return;
    if (as == g_cur) {
        /* Leaving the CPU: every resident PTE must go (I2). */
        for (uint32_t i = 0; i < as->res_n; i++) {
            uint32_t *p = slot_pte(as->res[i].idx);
            if (p && *p == as->res[i].pte)
                *p = 0;
        }
        mkrn_paging_flush_all();
        g_cur = NULL;
    }
    while (as->res_n > 0)
        pb_res_drop(as, as->res_n - 1);
    if (as->elf_fd >= 0)
        mkrn_vfs_close(as->elf_fd);
    g_stat.as_count--;
    mkrn_memory_free_page(as, as->npages);
}

/* ── Scheduling ─────────────────────────────────────────────────── */

struct mkrn_as *mkrn_pb_current(void)
{
    return g_cur;
}

static uint32_t pb_uninstall(struct mkrn_as *cur, const struct mkrn_as *next)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < cur->res_n; i++) {
        uint32_t idx = cur->res[i].idx;
        uint32_t pte = cur->res[i].pte;
        /* Compare the physical frame, not the whole PTE: the CPU is
         * free to set the accessed/dirty bits at any time, so an exact
         * comparison would miss the very PTE we must clear and leave
         * the outgoing process's page mapped for the next one (I2
         * violation -> cross-address-space stack/code aliasing). */
        if (next && pb_res_find(next, idx) >= 0
            && (next->res[pb_res_lower(next, idx)].pte & ~0xFFFu)
               == (pte & ~0xFFFu))
            continue;                      /* same frame in both: keep */
        uint32_t *p = slot_pte(idx);
        if (p && (*p & ~0xFFFu) == (pte & ~0xFFFu)) {
            *p = 0;
            n++;
        }
    }
    return n;
}

static uint32_t pb_install(struct mkrn_as *as)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < as->res_n; i++) {
        uint32_t *p = slot_pte(as->res[i].idx);
        if (!p)
            continue;
        if (*p != as->res[i].pte) {
            *p = as->res[i].pte;
            n++;
        }
    }
    return n;
}

void mkrn_pb_switch(struct mkrn_as *next)
{
    if (next == g_cur) {
        g_stat.fast_switches++;
        return;
    }

    /* Must be atomic against interrupts: a #PF half-way through the
     * install would see an incomplete resident set. */
    uint32_t ie = m4k_mmu_irq_save();

    uint32_t writes = 0;
    struct mkrn_as *cur = g_cur;
    if (cur)
        writes += pb_uninstall(cur, next);     /* out first, then in */
    if (next)
        writes += pb_install(next);
    writes += mkrn_surface_switch(next);

    g_cur = next;
    mkrn_paging_flush_all();                  /* one CR3 reload */
    g_stat.switches++;
    g_stat.pte_writes += writes;

    m4k_mmu_irq_restore(ie);
}

/* ── User-pointer validation ────────────────────────────────────── */

int mkrn_pb_check_user(const struct mkrn_as *as, uint32_t ptr, uint32_t len)
{
    if (len == 0)
        return 1;
    if (!as || ptr + len < ptr)
        return 0;
    uint32_t end = ptr + len;

    /* Pinned user regions: the shared window (VA == PA, one PSE page). */
    if (ptr >= M4K_LAYOUT_SHARED_LO && end <= M4K_LAYOUT_SHARED_HI)
        return 1;

    /* Arena: every slot touched must be visible to this AS. */
    if (ptr >= M4K_LAYOUT_ARENA_LO && end <= M4K_LAYOUT_ARENA_HI) {
        for (uint32_t s = (ptr - M4K_LAYOUT_ARENA_LO) / M4K_SURFACE_BYTES;
             s <= (end - 1 - M4K_LAYOUT_ARENA_LO) / M4K_SURFACE_BYTES;
             s++) {
            int vis = as->arena_all
                      || ((as->arena_mask[s >> 5] >> (s & 31)) & 1u);
            if (!vis)
                return 0;
        }
        return 1;
    }

    /* Rolling window: each page must belong to a VMA. */
    for (uint32_t va = ptr & ~0xFFFu; va < end; va += M4K_PAGE_SIZE) {
        if (!mkrn_paging_in_roll(va) || !pb_vma_find(as, va))
            return 0;
    }
    return 1;
}

/* ── Page fault ────────────────────────────────────────────────── */

static void pb_dump(const char *tag, uint32_t err, uint32_t eip,
                    uint32_t cs, uint32_t cr2, uint32_t uesp)
{
    mkrn_process_t *cur = mkrn_process_get_current();
    mkrn_console_write("[PF] ");
    mkrn_console_write(tag);
    mkrn_console_write(" pid=");
    mkrn_console_write_dec(cur ? cur->pid : 0);
    mkrn_console_write(" (");
    mkrn_console_write(cur ? cur->name : "-");
    mkrn_console_write(") addr=0x");
    mkrn_console_write_hex(cr2);
    mkrn_console_write(" eip=0x");
    mkrn_console_write_hex(eip);
    mkrn_console_write(" err=0x");
    mkrn_console_write_hex(err);
    mkrn_console_write(" cs=0x");
    mkrn_console_write_hex(cs);
    if (mkrn_paging_in_roll(cr2)) {
        uint32_t *p = mkrn_paging_roll_pte(cr2 & ~0xFFFu);
        mkrn_console_write(" pte=");
        mkrn_console_write_hex(p ? *p : 0xFFFFFFFFu);
        mkrn_console_write(" faults=");
        mkrn_console_write_dec(g_stat.faults);
        mkrn_console_write(" as=");
        mkrn_console_write_hex((uint32_t)g_cur);
    }
    /* White-box aid: the faulting ring-3 stack, when it is mapped. */
    if ((cs & 3u) && mkrn_paging_in_roll(uesp)
        && (uesp & 0xFFFu) <= 0xFDCu) {
        uint32_t *p = mkrn_paging_roll_pte(uesp);
        if (p && (*p & M4K_PTE_P)) {
            mkrn_console_write(" uesp=0x");
            mkrn_console_write_hex(uesp);
            mkrn_console_write(" stack:");
            for (int i = 0; i < 8; i++) {
                mkrn_console_write(" ");
                mkrn_console_write_hex(((uint32_t *)uesp)[i]);
            }
        }
    }
    mkrn_console_write("\n");
}

uint32_t mkrn_pf_handle(uint32_t err, uint32_t eip, uint32_t cs, uint32_t uesp)
{
    uint32_t cr2 = m4k_mmu_cr2_read();
    uint32_t va = cr2 & ~0xFFFu;
    struct mkrn_as *as = g_cur;
    int user = (cs & 3u) != 0;

    g_stat.faults++;

    if (!(err & 1u)) {
        /* Not present: demand paging may resolve it — in ring 3, and
         * in ring 0 too, because the kernel touches lazy user pages
         * on the process's behalf (read() into a fresh buffer, ...). */
        if (mkrn_paging_in_arena(cr2)) {
            if (mkrn_surface_fault(va, as) == 0)
                return 0;
        } else if (as && mkrn_paging_in_roll(va)) {
            struct pb_vma *v = pb_vma_find(as, va);
            if (v && pb_fill(as, v, va) == 0)
                return 0;
        }
    }

    if (!user) {
        if (g_sys_rec_esp != 0 && cr2 < M4K_LAYOUT_USER_LIMIT) {
            /* Wild user pointer handed to a syscall: unwind it. */
            g_stat.efaults++;
            pb_dump("EFAULT", err, eip, cs, cr2, uesp);
            return 2;
        }
        g_stat.kernel_faults++;
        pb_dump("KERNEL-FAULT (halt)", err, eip, cs, cr2, uesp);
        mkrn_panic_ex(cr2, cs & 3u, "Page Fault", "Kernel page fault");
        return 1;
    }

    /* Ring-3 fault outside anything mappable, or a protection
     * violation (write to read-only text, user touch of a supervisor
     * page): the process is buggy, the system is not. */
    g_stat.segv++;
    pb_dump("SEGV", err, eip, cs, cr2, uesp);
    mkrn_process_t *cur = mkrn_process_get_current();
    if (!cur || cur->pid == 1) {
        mkrn_console_write("[PF] PID 1 faulted: halting\n");
        return 1;
    }
    mkrn_process_exit(M4K_SIGSEGV);
    return 1;                                /* not reached */
}
