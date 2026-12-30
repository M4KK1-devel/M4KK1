/*
 * M4KK1 4P1 - execve.c
 * Description: ELF registration and process execution.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * The loader no longer copies anything.  Every PT_LOAD segment becomes
 * a file-backed VMA of the process's passby address space, the heap
 * and the user stack become anonymous VMAs, and the first touch of
 * each page brings it in (mm/passby.c).  Because address spaces are
 * private at the PTE level, images may share link addresses across
 * processes: several instances of one binary run at the same virtual
 * address on different physical frames.
 */

#include "elf.h"
#include "elf_dyn_core.h"
#include "ldso.h"
#include "process.h"
#include "passby.h"
#include "paging.h"
#include "memory.h"
#include "kernel.h"
#include "console.h"
#include "gdt.h"
#include "vfs.h"
#include <string.h>

extern unsigned char init_init_elf[];
extern unsigned int init_init_elf_len;

static void idle_loop(void)
{
    /* Never expected to run (kmain execve's init onto the idle pcb
     * before the first switch), but this is a ring-3 entry: `hlt` is
     * privileged and would #GP, so busy-spin instead. */
    for (;;)
        M4K_PAUSE();
}

/* Entry trampoline for a brand-new process: the scheduler pops
 * ebx/esi/edi/ebp and ret's here, then we iret the synthetic ring-3
 * interrupt frame (built by execve) into user mode. */
__attribute__((naked)) void mkrn_process_entry_iret(void)
{
    __asm__ volatile("iret" : : : "memory");
    __builtin_unreachable();
}

/* ── Section headers: which pages are read-only code ─────────────
 *
 * Program headers of the PCC-built images carry p_flags = RWX for
 * every segment, so "which bytes are text" can only be read off the
 * section table.  Every SHF_ALLOC, !SHF_WRITE section whose name
 * starts with .text or .rodata becomes a read-only range of the
 * address space: writing it from ring 3 is a #PF (SIGSEGV) and the
 * kernel never maps those pages writable. */

#define PB_SHDR_SIZE     40u
#define PB_SHT_PROGBITS  1u
#define PB_SHF_WRITE     1u
#define PB_SHF_ALLOC     2u

static u32 shdr_get(const u8 *base, u32 size, u32 shoff, u32 entsize,
                    u32 idx, u32 field_off)
{
    u32 at = shoff + idx * entsize + field_off;
    if (at + 4 > size)
        return 0xFFFFFFFFu;
    return (u32)base[at] | ((u32)base[at + 1] << 8)
           | ((u32)base[at + 2] << 16) | ((u32)base[at + 3] << 24);
}

static int name_starts(const u8 *base, u32 size, u32 strtab_off,
                       u32 strtab_size, u32 name_off, const char *prefix)
{
    if (name_off >= strtab_size)
        return 0;
    u32 p = strtab_off + name_off;
    for (u32 k = 0; prefix[k]; k++) {
        if (p + k >= size || k >= strtab_size - name_off)
            return 0;
        if (base[p + k] != (u8)prefix[k])
            return 0;
    }
    return 1;
}

static void pb_mark_ro_sections(struct mkrn_as *as, const u8 *base, u32 size)
{
    const mkrn_elf32_ehdr_t *eh = (const mkrn_elf32_ehdr_t *)base;
    if (eh->e_shoff == 0 || eh->e_shnum == 0
        || eh->e_shentsize < PB_SHDR_SIZE)
        return;
    if (eh->e_shoff + (u32)eh->e_shnum * eh->e_shentsize > size)
        return;
    u32 entsize = eh->e_shentsize;
    if (eh->e_shstrndx >= eh->e_shnum)
        return;
    u32 strtab_off = shdr_get(base, size, eh->e_shoff, entsize,
                              eh->e_shstrndx, 16);
    u32 strtab_size = shdr_get(base, size, eh->e_shoff, entsize,
                               eh->e_shstrndx, 20);
    if (strtab_off == 0xFFFFFFFFu || strtab_size == 0xFFFFFFFFu
        || strtab_off + strtab_size > size)
        return;

    for (u32 i = 0; i < eh->e_shnum; i++) {
        u32 type = shdr_get(base, size, eh->e_shoff, entsize, i, 4);
        u32 flags = shdr_get(base, size, eh->e_shoff, entsize, i, 8);
        u32 addr = shdr_get(base, size, eh->e_shoff, entsize, i, 12);
        u32 sec_size = shdr_get(base, size, eh->e_shoff, entsize, i, 20);
        u32 name_off = shdr_get(base, size, eh->e_shoff, entsize, i, 0);
        if (type != PB_SHT_PROGBITS || (flags & PB_SHF_WRITE)
            || !(flags & PB_SHF_ALLOC) || sec_size == 0)
            continue;
        if (!name_starts(base, size, strtab_off, strtab_size, name_off,
                         ".text")
            && !name_starts(base, size, strtab_off, strtab_size, name_off,
                            ".rodata"))
            continue;
        /* Page granularity: the page that holds the end of .text
         * usually also holds the start of .data (sprach: text ends at
         * 0x111E66C, its first writable sits at 0x111E8BC).  Only
         * whole pages inside the section become read-only. */
        u32 ro_lo = (addr + M4K_PAGE_SIZE - 1) & ~(M4K_PAGE_SIZE - 1);
        u32 ro_hi = (addr + sec_size) & ~(M4K_PAGE_SIZE - 1);
        if (ro_lo < ro_hi)
            (void)mkrn_pb_vma_add_ro(as, ro_lo, ro_hi - ro_lo);
    }
}

/* ── Header staging ──────────────────────────────────────────────
 * With file-backed VMAs nothing but the ELF headers has to be in
 * memory: the segments are paged in from the file on first touch.  This
 * reads exactly as much of `path` as the loader inspects — the ELF
 * header, the program headers, the section headers and the section
 * name string table — into one page-granular buddy buffer.
 *
 * Return: 0 with *out_buf / *out_len set (caller frees with
 * mkrn_memory_free_page(out_buf, (out_len + 4095) / 4096)), -1 on any
 * error. */
int mkrn_elf_read_headers(const char *path, uint8_t **out_buf,
                          uint32_t *out_len)
{
    *out_buf = NULL;
    *out_len = 0;
    int fd = mkrn_vfs_open(path, M4K_O_RDONLY);
    if (fd < 0)
        return -1;

    mkrn_elf32_ehdr_t eh;
    int n = mkrn_vfs_read(fd, &eh, sizeof(eh));
    if (n != (int)sizeof(eh) || eh.e_ident[0] != M4K_ELFMAG0
        || eh.e_ident[1] != M4K_ELFMAG1
        || eh.e_ident[2] != M4K_ELFMAG2
        || eh.e_ident[3] != M4K_ELFMAG3
        || eh.e_ident[M4K_EI_CLASS] != M4K_ELFCLASS32
        || eh.e_phentsize == 0 || eh.e_phnum == 0
        || eh.e_shentsize < PB_SHDR_SIZE || eh.e_shnum == 0
        || eh.e_shstrndx >= eh.e_shnum
        || eh.e_phoff > 0x100000u || eh.e_shoff > 0x2000000u) {
        mkrn_vfs_close(fd);
        return -1;
    }

    u32 need_ph = eh.e_phoff + (u32)eh.e_phnum * eh.e_phentsize;
    u32 need_sh = eh.e_shoff + (u32)eh.e_shnum * eh.e_shentsize;
    u32 need = need_ph > need_sh ? need_ph : need_sh;
    if (need < sizeof(eh))
        need = sizeof(eh);

    /* Rewind: the staging buffer must start at file offset 0. */
    if (mkrn_vfs_lseek(fd, 0, M4K_SEEK_SET) < 0) {
        mkrn_vfs_close(fd);
        return -1;
    }

    /* The section headers carry the string table's extent; read them
     * to learn how far the staging must reach. */
    uint32_t pages = (need + M4K_PAGE_SIZE - 1) >> 12;
    u8 *buf = (u8 *)mkrn_memory_alloc_page(pages);
    if (!buf) {
        mkrn_vfs_close(fd);
        return -1;
    }
    u32 total = 0;
    for (;;) {
        int r = mkrn_vfs_read(fd, buf + total, need - total);
        if (r < 0) {
            mkrn_memory_free_page(buf, pages);
            mkrn_vfs_close(fd);
            return -1;
        }
        if (r == 0)
            break;
        total += (u32)r;
        if (total >= need)
            break;
    }
    if (total < sizeof(eh)) {
        mkrn_memory_free_page(buf, pages);
        mkrn_vfs_close(fd);
        return -1;
    }

    u32 strtab_end = 0;
    {
        const mkrn_elf32_ehdr_t *b = (const mkrn_elf32_ehdr_t *)buf;
        u32 entsize = b->e_shentsize;
        u32 strtab_off = shdr_get(buf, total, b->e_shoff, entsize,
                                  b->e_shstrndx, 16);
        u32 strtab_size = shdr_get(buf, total, b->e_shoff, entsize,
                                   b->e_shstrndx, 20);
        if (strtab_off != 0xFFFFFFFFu && strtab_size != 0xFFFFFFFFu)
            strtab_end = strtab_off + strtab_size;
    }

    if (strtab_end > total) {
        /* The string table sits past the headers: stage that far too. */
        uint32_t more_pages = (strtab_end + M4K_PAGE_SIZE - 1) >> 12;
        u8 *big = (u8 *)mkrn_memory_alloc_page(more_pages);
        if (!big) {
            mkrn_memory_free_page(buf, pages);
            mkrn_vfs_close(fd);
            return -1;
        }
        mkrn_memcpy(big, buf, total);
        mkrn_memory_free_page(buf, pages);
        buf = big;
        pages = more_pages;
        for (;;) {
            int r = mkrn_vfs_read(fd, buf + total, strtab_end - total);
            if (r < 0) {
                mkrn_memory_free_page(buf, pages);
                mkrn_vfs_close(fd);
                return -1;
            }
            if (r == 0)
                break;
            total += (u32)r;
            if (total >= strtab_end)
                break;
        }
    }

    mkrn_vfs_close(fd);
    *out_buf = buf;
    *out_len = total;
    return 0;
}

int mkrn_elf_load_into(mkrn_process_t *proc, u8 *elf_data, u32 size,
                       const char *proc_name, const char *path)
{
    mkrn_process_t *init = proc;
    if (!init) {
        M4K_LOG_ERROR("execve: no target process");
        return -1;
    }

    mkrn_elf32_ehdr_t *ehdr = (mkrn_elf32_ehdr_t *)elf_data;
    mkrn_elf32_phdr_t *phdr;
    u32 i;

    if (size < sizeof(mkrn_elf32_ehdr_t)) {
        M4K_LOG_ERROR("execve: ELF too small");
        return -1;
    }

    if (ehdr->e_ident[0] != M4K_ELFMAG0
        || ehdr->e_ident[1] != M4K_ELFMAG1
        || ehdr->e_ident[2] != M4K_ELFMAG2
        || ehdr->e_ident[3] != M4K_ELFMAG3) {
        M4K_LOG_ERROR("execve: bad ELF magic");
        return -1;
    }

    if (ehdr->e_ident[M4K_EI_CLASS] != M4K_ELFCLASS32) {
        M4K_LOG_ERROR("execve: not 32-bit ELF");
        return -1;
    }

    if (ehdr->e_type != M4K_ET_EXEC && ehdr->e_type != M4K_ET_DYN) {
        M4K_LOG_ERROR("execve: not executable or PIE");
        return -1;
    }

    if (ehdr->e_machine != M4K_EM_386) {
        M4K_LOG_ERROR("execve: not i386");
        return -1;
    }

    if (ehdr->e_phoff == 0
        || ehdr->e_phentsize == 0
        || ehdr->e_phnum == 0) {
        M4K_LOG_ERROR("execve: no program headers");
        return -1;
    }
    if (ehdr->e_phoff + (u32)ehdr->e_phnum * ehdr->e_phentsize > size) {
        M4K_LOG_ERROR("execve: program headers outside file");
        return -1;
    }

    /* ── Page backing, opened first: it tells how long the file is ──
     * the open file when we know its path (spawn / execve), the
     * in-memory image otherwise (init, embedded in the kernel and
     * valid for ever).  `size` is only the staged header length; the
     * segments are checked against the file's real length. */
    struct mkrn_as *as = mkrn_pb_as_alloc();
    if (!as) {
        M4K_LOG_ERROR("execve: no address space");
        return -1;
    }
    u32 file_size = size;
    if (path) {
        int fd = mkrn_vfs_open(path, M4K_O_RDONLY);
        if (fd >= 0 && fd < 12) {
            int backing = mkrn_pb_dup_backing(fd);
            mkrn_vfs_close(fd);
            fd = backing;
        }
        if (fd < 0) {
            M4K_LOG_ERROR("execve: cannot reopen image for paging");
            mkrn_pb_as_destroy(as);
            return -1;
        }
        mkrn_pb_as_set_backing(as, fd, NULL, size);
        int end = mkrn_vfs_lseek(fd, 0, M4K_SEEK_END);
        if (end < 0) {
            M4K_LOG_ERROR("execve: cannot size image");
            mkrn_pb_as_destroy(as);
            return -1;
        }
        file_size = (u32)end;
    } else {
        mkrn_pb_as_set_backing(as, -1, elf_data, size);
    }

    /* ── Pass 1: validate every LOAD segment against the user window ──
     *
     * Every segment must lie inside the rolling window (8..32 MiB)
     * and keep clear of the user stack.  Anything below is kernel /
     * ramdisk / shared-window memory, anything above is pinned; both
     * are rejected loudly here instead of scribbling over them. */
    /* Dynamic load bias for ET_DYN (PIE) binaries (M3): relocate
     * zero-based PIE segments cleanly into the passby rolling window. */
    u32 load_bias = 0;
    const mkrn_elf32_phdr_t *dyn_phdr = NULL;
    if (ehdr->e_type == M4K_ET_DYN) {
        u32 raw_min = 0xFFFFFFFFu;
        for (i = 0; i < ehdr->e_phnum; i++) {
            phdr = (mkrn_elf32_phdr_t *)(
                elf_data + ehdr->e_phoff + i * ehdr->e_phentsize);
            if (phdr->p_type == M4K_PT_DYNAMIC)
                dyn_phdr = phdr;
            if (phdr->p_type == M4K_PT_LOAD && phdr->p_memsz > 0
                && phdr->p_vaddr < raw_min)
                raw_min = phdr->p_vaddr;
        }
        if (raw_min < M4K_LAYOUT_ROLL_LO)
            load_bias = 0x00A00000u - (raw_min & ~0xFFFu);
    }

    u32 img_lo = 0xFFFFFFFFu, img_hi = 0, mem_total = 0;
    for (i = 0; i < ehdr->e_phnum; i++) {
        phdr = (mkrn_elf32_phdr_t *)(
            elf_data + ehdr->e_phoff + i * ehdr->e_phentsize);
        if (phdr->p_type != M4K_PT_LOAD || phdr->p_memsz == 0)
            continue;
        u32 seg_lo = phdr->p_vaddr + load_bias;
        u32 seg_hi = seg_lo + phdr->p_memsz;
        if (seg_lo < M4K_LAYOUT_ROLL_LO
            || seg_hi > M4K_LAYOUT_ROLL_HI
            || seg_hi < seg_lo
            || phdr->p_filesz > phdr->p_memsz
            || (seg_lo < M4K_LAYOUT_STACK_TOP
                && seg_hi > M4K_LAYOUT_STACK_GUARD)
            || phdr->p_offset + phdr->p_filesz > file_size) {
            M4K_LOG_ERROR("execve: LOAD segment 0x");
            mkrn_console_write_hex(seg_lo);
            mkrn_console_write("..0x");
            mkrn_console_write_hex(seg_hi);
            mkrn_console_write(" outside user window\n");
            mkrn_pb_as_destroy(as);
            return -1;
        }
        if (seg_lo < img_lo)
            img_lo = seg_lo;
        if (seg_hi > img_hi)
            img_hi = seg_hi;
        mem_total += phdr->p_memsz;
    }
    if (img_hi == 0 || img_lo >= img_hi) {
        M4K_LOG_ERROR("execve: no LOAD segment");
        mkrn_pb_as_destroy(as);
        return -1;
    }
    u32 entry_va = ehdr->e_entry + load_bias;
    if (entry_va < img_lo || entry_va >= img_hi) {
        M4K_LOG_ERROR("execve: entry outside image");
        mkrn_pb_as_destroy(as);
        return -1;
    }

    /* ── Pass 2: build the new address space beside the old one ──
     * On any failure below the process keeps its current image. */

    mkrn_strncpy(init->name, proc_name ? proc_name : "unknown",
                 sizeof(init->name) - 1);
    init->name[sizeof(init->name) - 1] = '\0';
    mkrn_strcpy(init->cwd, "/");

    /* A loaded image is a normal task.  The idle PCB starts at
     * M4K_PRIO_LOW, and fork inherits it, so without this every user
     * process would inherit the idle scheduling class and — now that
     * LOW actually means something — yield on every syscall.  nice(1)
     * is the only thing that should ever move a task off NORMAL. */
    init->priority = M4K_PRIO_NORMAL;
    init->sched_skip = 0;

    for (i = 0; i < ehdr->e_phnum; i++) {
        phdr = (mkrn_elf32_phdr_t *)(
            elf_data + ehdr->e_phoff + i * ehdr->e_phentsize);
        if (phdr->p_type != M4K_PT_LOAD || phdr->p_memsz == 0)
            continue;

        M4K_LOG_INFO("execve: LOAD segment");
        mkrn_console_write("  vaddr=0x");
        mkrn_console_write_hex(phdr->p_vaddr);
        mkrn_console_write(" filesz=0x");
        mkrn_console_write_hex(phdr->p_filesz);
        mkrn_console_write(" memsz=0x");
        mkrn_console_write_hex(phdr->p_memsz);
        mkrn_console_write("\n");

        if (mkrn_pb_vma_add_file(as, phdr->p_vaddr + load_bias, phdr->p_memsz,
                                 phdr->p_offset, phdr->p_filesz,
                                 PB_R | PB_W | PB_X) != 0) {
            M4K_LOG_ERROR("execve: segment refused by passby");
            goto fail;
        }
    }

    if (ehdr->e_type == M4K_ET_EXEC)
        pb_mark_ro_sections(as, elf_data, size);

    /* Program break: from the image end up to the stack's guard page.
     * Address spaces are private now, so there is no neighbouring
     * image to stay clear of; the window is the largest it can be.
     * Physical pages appear when the heap is first written. */
    {
        u32 brk_lo = (img_hi + 0xFFFu) & ~0xFFFu;
        u32 brk_hi = M4K_LAYOUT_STACK_GUARD;
        if (brk_lo >= brk_hi)
            goto fail;
        if (mkrn_pb_vma_add_zero(as, brk_lo, brk_hi - brk_lo,
                                 PB_R | PB_W) != 0)
            goto fail;
        as->brk_lo = brk_lo;
        as->brk_end = brk_hi;
        init->brk_cur = brk_lo;
        init->brk_end = brk_hi;
    }

    /* User stack: a fixed window of the rolling window, one page of
     * which below the base stays unmapped as a guard.  No allocation
     * happens here — the top page is brought in by the first push. */
    if (mkrn_pb_vma_add_stack(as) != 0)
        goto fail;

    mkrn_console_write("[INFO] execve: ELF registered, entry=0x");
    mkrn_console_write_hex(entry_va);
    mkrn_console_write("\n");

    /* ── Dynamic relocations for ET_DYN (PIE) binaries (M3) ── */
    if (ehdr->e_type == M4K_ET_DYN && dyn_phdr && dyn_phdr->p_memsz > 0) {
        struct mkrn_as *prev_as = mkrn_pb_current();
        mkrn_pb_switch(as);
        const mkrn_elf32_dyn_t *dyn =
            (const mkrn_elf32_dyn_t *)(uintptr_t)(dyn_phdr->p_vaddr + load_bias);
        u32 dt_rel = 0, dt_relsz = 0, dt_jmprel = 0, dt_pltrelsz = 0;
        u32 dt_symtab = 0, dt_strtab = 0, dt_strsz = 0;
        u32 ndyn = dyn_phdr->p_memsz / sizeof(mkrn_elf32_dyn_t);
        for (u32 di = 0; di < ndyn && dyn[di].d_tag != M4K_DT_NULL; di++) {
            switch (dyn[di].d_tag) {
            case M4K_DT_REL:      dt_rel = dyn[di].d_val; break;
            case M4K_DT_RELSZ:    dt_relsz = dyn[di].d_val; break;
            case M4K_DT_JMPREL:   dt_jmprel = dyn[di].d_val; break;
            case M4K_DT_PLTRELSZ: dt_pltrelsz = dyn[di].d_val; break;
            case M4K_DT_SYMTAB:   dt_symtab = dyn[di].d_val; break;
            case M4K_DT_STRTAB:   dt_strtab = dyn[di].d_val; break;
            case M4K_DT_STRSZ:    dt_strsz = dyn[di].d_val; break;
            default: break;
            }
        }
        const mkrn_elf32_sym_t *symtab = dt_symtab
            ? (const mkrn_elf32_sym_t *)(uintptr_t)(dt_symtab + load_bias) : NULL;
        const char *strtab = dt_strtab
            ? (const char *)(uintptr_t)(dt_strtab + load_bias) : NULL;
        if (dt_rel && dt_relsz) {
            const mkrn_elf32_rel_t *rels =
                (const mkrn_elf32_rel_t *)(uintptr_t)(dt_rel + load_bias);
            (void)m4k_elf32_apply_rel_table(
                (uint8_t *)(uintptr_t)load_bias, img_hi - load_bias, load_bias,
                rels, dt_relsz / sizeof(mkrn_elf32_rel_t),
                symtab, strtab, dt_strsz, NULL, NULL);
        }
        if (dt_jmprel && dt_pltrelsz) {
            const mkrn_elf32_rel_t *jrels =
                (const mkrn_elf32_rel_t *)(uintptr_t)(dt_jmprel + load_bias);
            (void)m4k_elf32_apply_rel_table(
                (uint8_t *)(uintptr_t)load_bias, img_hi - load_bias, load_bias,
                jrels, dt_pltrelsz / sizeof(mkrn_elf32_rel_t),
                symtab, strtab, dt_strsz, NULL, NULL);
        }
        mkrn_pb_switch(prev_as);
    }

    /* ── Commit: the new address space replaces the old one ── */
    init->image_lo = img_lo;
    init->image_hi = img_hi;
    {
        struct mkrn_as *old = init->as;
        init->as = as;
        if (old)
            mkrn_pb_as_destroy(old);   /* frees every page of the old image */
    }
    if (init == mkrn_process_get_current())
        mkrn_pb_switch(as);

    /* Ring-3 entry frame (low -> high), built on the KERNEL stack: */
    u32 *sp = (u32 *)(init->kernel_stack);

    *--sp = M4K_GDT_USER_DATA | 0x3;        /* ss (ring 3, RPL=3) */
    *--sp = M4K_LAYOUT_STACK_TOP - 16;
    *--sp = 0x3202;                          /* eflags: IF + IOPL=3 (user port I/O) */
    *--sp = M4K_GDT_USER_CODE | 0x3;        /* cs (ring 3, RPL=3) */
    *--sp = entry_va;                       /* eip */
    *--sp = (u32)mkrn_process_entry_iret;   /* scheduler ret target */
    *--sp = 0;                              /* sched ebp */
    *--sp = 0;                              /* sched edi */
    *--sp = 0;                              /* sched esi */
    *--sp = 0;                              /* sched ebx */

    init->thread_esp = (u32)sp;
    /* RUNNING, not READY: this process is on the CPU right now (it
     * just replaced its own image).  A bare READY tag makes
     * mkrn_process_switch_pick's re-enqueue condition
     * (`state_tags & M4K_SCHED_RUNNING`) fail on its next yield —
     * the process is silently dropped from the ready queue and never
     * scheduled again (the "sprach vanishes after banner" bug: fork
     * child execs, runs to its first yield, gone). */
    init->state_tags = M4K_SCHED_RUNNING;

    /* Release a heap-resident stack of the replaced image (the idle
     * PCB's pre-init frame).  Fork children no longer own a separate
     * stack allocation: their pages lived in the old address space. */
    if (init->user_stack_base
        && init->user_stack_base < M4K_LAYOUT_BUDDY_LO) {
        mkrn_free((void *)init->user_stack_base);
    }
    init->user_stack_base = 0;

    /* Estimated footprint: LOAD segments + this user stack. */
    init->mem_kb = (mem_total + M4K_STACK_SIZE) >> 10;

    mkrn_console_write("[INFO] execve: process ready, stack at 0x");
    mkrn_console_write_hex(M4K_LAYOUT_STACK_BASE);
    mkrn_console_write(" thread_esp=0x");
    mkrn_console_write_hex(init->thread_esp);
    mkrn_console_write("\n");

    return 0;

fail:
    mkrn_pb_as_destroy(as);
    return -1;
}

/* Replace the calling process's image (the original execve semantic).
 * spawn() goes through mkrn_elf_load_into() with a different PCB and
 * deliberately does NOT come here: it must not touch the caller.
 * `path` is the file the image was read from (page backing), NULL for
 * an in-memory image. */
int mkrn_execve(u8 *elf_data, u32 size, const char *proc_name,
                const char *path)
{
    mkrn_process_t *cur = mkrn_process_get_current();
    if (!cur) {
        M4K_LOG_ERROR("execve: no current process");
        return -1;
    }
    return mkrn_elf_load_into(cur, elf_data, size, proc_name, path);
}

static int setup_idle_stack(mkrn_process_t *proc)
{
    u32 *stack = (u32 *)mkrn_alloc(M4K_STACK_SIZE);
    if (!stack) {
        M4K_LOG_ERROR("idle: user stack alloc failed");
        return -1;
    }
    u32 *sp = (u32 *)((u32)stack + M4K_STACK_SIZE);

    /* Same ring-3 entry frame as execve (replaced before switch_first). */
    *--sp = M4K_GDT_USER_DATA | 0x3;
    *--sp = (u32)stack + M4K_STACK_SIZE;
    *--sp = 0x3202;                          /* eflags: IF + IOPL=3 (user code does direct port I/O) */
    *--sp = M4K_GDT_USER_CODE | 0x3;
    *--sp = (u32)idle_loop;
    *--sp = (u32)mkrn_process_entry_iret;
    *--sp = 0;
    *--sp = 0;
    *--sp = 0;
    *--sp = 0;

    proc->thread_esp = (u32)sp;
    proc->state_tags = M4K_SCHED_READY;
    proc->user_stack_base = (u32)stack;

    /* Private kernel stack: TSS esp0 is per-process (set on each
     * context switch), so a process's pending ISR frame can never be
     * clobbered by another process entering the kernel. */
    u32 *kstack = (u32 *)mkrn_alloc(M4K_STACK_SIZE);
    if (!kstack) {
        M4K_LOG_ERROR("idle: kernel stack alloc failed");
        mkrn_free(stack);
        return -1;
    }
    proc->kernel_stack = (uint32_t)kstack + M4K_STACK_SIZE;
    return 0;
}

mkrn_process_t *mkrn_execve_create_idle(void)
{
    mkrn_process_t *proc =
        (mkrn_process_t *)mkrn_alloc(
            sizeof(mkrn_process_t));
    if (!proc)
        return NULL;

    mkrn_memset(proc, 0, sizeof(mkrn_process_t));
    proc->pid = 1;
    proc->ppid = 0;
    proc->priority = M4K_PRIO_LOW;
    mkrn_strcpy(proc->name, "idle");
    mkrn_strcpy(proc->cwd, "/");
    proc->rlimits[M4K_RLIMIT_NPROC].rlim_cur = 256;
    proc->rlimits[M4K_RLIMIT_NPROC].rlim_max = 256;
    proc->rlimits[M4K_RLIMIT_NOFILE].rlim_cur = 128;
    proc->rlimits[M4K_RLIMIT_NOFILE].rlim_max = 128;

    if (setup_idle_stack(proc) != 0) {
        mkrn_free(proc);
        return NULL;
    }
    return proc;
}
