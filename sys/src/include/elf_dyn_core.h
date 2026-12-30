/*
 * M4KK1 4P1 - elf_dyn_core.h
 * Description: Pure-C ELF32 dynamic relocation engine shared by the kernel
 *              dynamic linker (ldso.c), PIE loader (execve.c), and host
 *              white-box unit tests (test_dynlink_host.c).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_ELF_DYN_CORE_H_
#define _M4KK1_ELF_DYN_CORE_H_

#include <stdint.h>
#include "elf.h"

typedef uint32_t (*m4k_dyn_sym_resolver_t)(const char *name, void *ctx);

/**
 * m4k_elf32_apply_rel_table - Apply an ELF32 REL relocation table.
 * @image_base:   pointer to mapped start of the loaded ET_DYN image
 * @image_size:   mapped image span in bytes (bounds check)
 * @load_bias:    runtime virtual base added to relative addresses
 * @rels:         array of mkrn_elf32_rel_t entries
 * @rel_count:    number of entries in @rels
 * @symtab:       optional dynamic symbol table (may be NULL if only RELATIVE)
 * @strtab:       optional dynamic string table
 * @strtab_size:  length of @strtab in bytes
 * @resolver:     optional external symbol lookup callback
 * @resolver_ctx: opaque pointer passed to @resolver
 *
 * Return: number of relocations applied (>= 0), or -1 on error.
 */
static inline int m4k_elf32_apply_rel_table(
	uint8_t *image_base, uint32_t image_size, uint32_t load_bias,
	const mkrn_elf32_rel_t *rels, uint32_t rel_count,
	const mkrn_elf32_sym_t *symtab, const char *strtab,
	uint32_t strtab_size,
	m4k_dyn_sym_resolver_t resolver, void *resolver_ctx)
{
	if (!image_base)
		return -1;
	if (rel_count > 0 && !rels)
		return -1;

	int applied = 0;
	for (uint32_t i = 0; i < rel_count; i++) {
		uint32_t r_off = rels[i].r_offset;
		uint32_t r_type = M4K_ELF32_R_TYPE(rels[i].r_info);
		uint32_t r_sym = M4K_ELF32_R_SYM(rels[i].r_info);

		if (r_type == M4K_R_386_NONE)
			continue;
		if (r_off > image_size || image_size - r_off < 4u)
			return -1;

		uint32_t *slot = (uint32_t *)(image_base + r_off);

		if (r_type == M4K_R_386_RELATIVE) {
			*slot = load_bias + *slot;
			applied++;
			continue;
		}

		/* Symbol-based relocations require symtab + strtab */
		if (!symtab || !strtab)
			return -1;
		uint32_t name_off = symtab[r_sym].st_name;
		if (name_off >= strtab_size)
			return -1;

		uint32_t sym_val = 0;
		if (symtab[r_sym].st_shndx != 0) {
			sym_val = load_bias + symtab[r_sym].st_value;
		} else if (resolver) {
			sym_val = resolver(strtab + name_off, resolver_ctx);
		}

		/* STB_WEAK == 2 (upper nibble of st_info) */
		uint8_t bind = (uint8_t)(symtab[r_sym].st_info >> 4);
		if (sym_val == 0 && bind != 2u)
			return -1;

		uint32_t place = load_bias + r_off;
		switch (r_type) {
		case M4K_R_386_32:
			*slot = sym_val + *slot;
			applied++;
			break;
		case M4K_R_386_PC32:
			*slot = sym_val + *slot - place;
			applied++;
			break;
		case M4K_R_386_GLOB_DAT:
		case M4K_R_386_JMP_SLOT:
			*slot = sym_val;
			applied++;
			break;
		default:
			return -1;
		}
	}
	return applied;
}

#endif /* _M4KK1_ELF_DYN_CORE_H_ */
