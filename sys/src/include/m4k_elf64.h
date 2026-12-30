/*
 * M4KK1 4P1 - sys/src/include/m4k_elf64.h
 * Description: Architecture-independent ELF64 PIE/ET_DYN loader and .lf
 *              dynamic library symbol resolver (x86_64, AArch64, RISC-V 64).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_M4K_ELF64_H_
#define _M4KK1_M4K_ELF64_H_

#include "m4k_abi64.h"

/* ELF64 machine types */
#define M4K_EM_X86_64      62U
#define M4K_EM_AARCH64     183U
#define M4K_EM_RISCV       243U

/* Relocation types (RELATIVE per architecture) */
#define M4K_R_X86_64_RELATIVE  8ULL
#define M4K_R_AARCH64_RELATIVE 1027ULL
#define M4K_R_RISCV_RELATIVE   3ULL

/* Dynamic tags */
#define M4K_DT_NULL        0LL
#define M4K_DT_HASH        4LL
#define M4K_DT_STRTAB      5LL
#define M4K_DT_SYMTAB      6LL
#define M4K_DT_RELA        7LL
#define M4K_DT_RELASZ      8LL
#define M4K_DT_SYMENT      11LL
#define M4K_DT_GNU_HASH    0x6FFFFEF5LL

struct m4k_elf64_ehdr {
	m4k_u8  e_ident[16];
	m4k_u16 e_type;
	m4k_u16 e_machine;
	m4k_u32 e_version;
	m4k_u64 e_entry;
	m4k_u64 e_phoff;
	m4k_u64 e_shoff;
	m4k_u32 e_flags;
	m4k_u16 e_ehsize;
	m4k_u16 e_phentsize;
	m4k_u16 e_phnum;
	m4k_u16 e_shentsize;
	m4k_u16 e_shnum;
	m4k_u16 e_shstrndx;
} __attribute__((packed));

struct m4k_elf64_phdr {
	m4k_u32 p_type;
	m4k_u32 p_flags;
	m4k_u64 p_offset;
	m4k_u64 p_vaddr;
	m4k_u64 p_paddr;
	m4k_u64 p_filesz;
	m4k_u64 p_memsz;
	m4k_u64 p_align;
} __attribute__((packed));

struct m4k_elf64_dyn {
	m4k_i64 d_tag;
	m4k_u64 d_val;
} __attribute__((packed));

struct m4k_elf64_rela {
	m4k_u64 r_offset;
	m4k_u64 r_info;
	m4k_i64 r_addend;
} __attribute__((packed));

struct m4k_elf64_sym {
	m4k_u32 st_name;
	m4k_u8  st_info;
	m4k_u8  st_other;
	m4k_u16 st_shndx;
	m4k_u64 st_value;
	m4k_u64 st_size;
} __attribute__((packed));

struct m4k_elf64_loaded {
	m4k_u64 base;
	m4k_u64 end;
	m4k_u64 entry;
	m4k_u64 symtab;
	m4k_u64 strtab;
	m4k_u32 nsyms;
	m4k_u32 in_use;
};

static inline m4k_u64 m4k_elf64_rel_type_for_machine(m4k_u16 machine)
{
	if (machine == M4K_EM_X86_64)
		return M4K_R_X86_64_RELATIVE;
	if (machine == M4K_EM_AARCH64)
		return M4K_R_AARCH64_RELATIVE;
	if (machine == M4K_EM_RISCV)
		return M4K_R_RISCV_RELATIVE;
	return 0ULL;
}

/**
 * Load an ELF64 executable or shared library (.lf) into [region_base, region_limit).
 * Applies RELATIVE relocations and records DT_SYMTAB / DT_STRTAB / DT_HASH for dlsym.
 */
static inline int m4k_elf64_load_image(const m4k_u8 *img, m4k_u64 size,
                                       m4k_u16 expected_machine,
                                       m4k_u64 load_base,
                                       m4k_u64 region_limit,
                                       struct m4k_elf64_loaded *out)
{
	if (!img || !out || size < sizeof(struct m4k_elf64_ehdr))
		return -1;
	const struct m4k_elf64_ehdr *eh = (const struct m4k_elf64_ehdr *)img;
	if (eh->e_ident[0] != 0x7F || eh->e_ident[1] != 'E'
	    || eh->e_ident[2] != 'L' || eh->e_ident[3] != 'F')
		return -1;
	if (eh->e_ident[4] != 2 || eh->e_machine != expected_machine)
		return -1;
	if (eh->e_type != 3 && eh->e_type != 2) /* ET_DYN or ET_EXEC */
		return -1;
	if (eh->e_phoff + (m4k_u64)eh->e_phnum * eh->e_phentsize > size)
		return -1;

	m4k_u64 bias = (eh->e_type == 3) ? load_base : 0ULL;
	const struct m4k_elf64_phdr *dyn_ph = 0;
	m4k_u64 max_end = load_base;

	for (m4k_u16 i = 0; i < eh->e_phnum; i++) {
		const struct m4k_elf64_phdr *ph = (const struct m4k_elf64_phdr *)(
			img + eh->e_phoff + (m4k_u64)i * eh->e_phentsize);
		if (ph->p_type == 2) /* PT_DYNAMIC */
			dyn_ph = ph;
		if (ph->p_type != 1 || ph->p_memsz == 0) /* PT_LOAD */
			continue;
		m4k_u64 dst_va = bias + ph->p_vaddr;
		if (dst_va < load_base || dst_va + ph->p_memsz > region_limit)
			return -1;
		if (ph->p_offset + ph->p_filesz > size)
			return -1;
		m4k_u8 *dst = (m4k_u8 *)(unsigned long)dst_va;
		for (m4k_u64 k = 0; k < ph->p_filesz; k++)
			dst[k] = img[ph->p_offset + k];
		for (m4k_u64 k = ph->p_filesz; k < ph->p_memsz; k++)
			dst[k] = 0;
		if (dst_va + ph->p_memsz > max_end)
			max_end = dst_va + ph->p_memsz;
	}

	out->base = load_base;
	out->end = (max_end + 4095ULL) & ~4095ULL;
	out->entry = bias + eh->e_entry;
	out->symtab = 0;
	out->strtab = 0;
	out->nsyms = 0;
	out->in_use = 1;

	if (dyn_ph && dyn_ph->p_memsz > 0) {
		const struct m4k_elf64_dyn *dyn =
			(const struct m4k_elf64_dyn *)(unsigned long)(bias + dyn_ph->p_vaddr);
		m4k_u64 rela_va = 0, rela_sz = 0;
		m4k_u64 hash_va = 0, sym_va = 0, str_va = 0;
		m4k_u64 ndyn = dyn_ph->p_memsz / sizeof(struct m4k_elf64_dyn);
		for (m4k_u64 i = 0; i < ndyn && dyn[i].d_tag != M4K_DT_NULL; i++) {
			if (dyn[i].d_tag == M4K_DT_RELA)        rela_va = dyn[i].d_val;
			else if (dyn[i].d_tag == M4K_DT_RELASZ) rela_sz = dyn[i].d_val;
			else if (dyn[i].d_tag == M4K_DT_HASH)   hash_va = dyn[i].d_val;
			else if (dyn[i].d_tag == M4K_DT_SYMTAB) sym_va  = dyn[i].d_val;
			else if (dyn[i].d_tag == M4K_DT_STRTAB) str_va  = dyn[i].d_val;
		}
		m4k_u64 rel_want = m4k_elf64_rel_type_for_machine(expected_machine);
		if (eh->e_type == 3 && rela_va && rela_sz && rel_want) {
			const struct m4k_elf64_rela *r =
				(const struct m4k_elf64_rela *)(unsigned long)(bias + rela_va);
			m4k_u64 nrel = rela_sz / sizeof(struct m4k_elf64_rela);
			for (m4k_u64 i = 0; i < nrel; i++) {
				if ((r[i].r_info & 0xFFFFFFFFULL) == rel_want) {
					m4k_u64 *slot = (m4k_u64 *)(unsigned long)(bias + r[i].r_offset);
					*slot = (m4k_u64)((m4k_i64)bias + r[i].r_addend);
				}
			}
		}
		if (sym_va && str_va) {
			out->symtab = bias + sym_va;
			out->strtab = bias + str_va;
			if (hash_va) {
				const m4k_u32 *ht = (const m4k_u32 *)(unsigned long)(bias + hash_va);
				out->nsyms = ht[1]; /* SysV DT_HASH: [nbucket, nchain] */
			} else if (str_va > sym_va) {
				out->nsyms = (m4k_u32)((str_va - sym_va) / sizeof(struct m4k_elf64_sym));
			}
		}
	}

	return 0;
}

static inline int m4k_elf64_streq(const char *a, const char *b)
{
	while (*a && *b) {
		if (*a != *b)
			return 0;
		a++;
		b++;
	}
	return *a == *b;
}

/**
 * Look up a dynamic symbol by name in a loaded ELF64 shared library (.lf).
 */
static inline m4k_u64 m4k_elf64_dlsym(const struct m4k_elf64_loaded *lib,
                                      const char *name)
{
	if (!lib || !lib->in_use || !lib->symtab || !lib->strtab || !name)
		return 0ULL;
	const struct m4k_elf64_sym *syms =
		(const struct m4k_elf64_sym *)(unsigned long)lib->symtab;
	const char *strs = (const char *)(unsigned long)lib->strtab;
	m4k_u32 limit = lib->nsyms ? lib->nsyms : 64U;
	for (m4k_u32 i = 0; i < limit; i++) {
		if (syms[i].st_shndx == 0 || syms[i].st_value == 0)
			continue;
		if (m4k_elf64_streq(strs + syms[i].st_name, name))
			return lib->base + syms[i].st_value;
	}
	return 0ULL;
}

#endif /* _M4KK1_M4K_ELF64_H_ */
