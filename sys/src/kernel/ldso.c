/*
 * M4KK1 4P1 - ldso.c
 * Description: Dynamic linker/loader for M4KK1 —
 *              Real VFS-backed .m4ll and ELF32 ET_DYN shared library loading,
 *              symbol export/resolution, relocation, and dependency management.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "ldso.h"
#include "elf.h"
#include "elf_dyn_core.h"
#include "vfs.h"
#include "process.h"
#include "memory.h"
#include "kernel.h"
#include "console.h"
#include <string.h>
#include <stdint.h>

/* Global error state */
int mkrn_ll_errno = M4K_LL_ERROR_NONE;
char mkrn_ll_error_msg[256] = {0};

/* Global linker context */
static mkrn_ll_context_t ldso_context;

uint32_t mkrn_ll_hash_string(const char *str)
{
	uint32_t hash = 5381;
	int c;
	while ((c = *str++))
		hash = ((hash << 5) + hash) + (uint32_t)c;
	return hash;
}

int mkrn_ll_strcmp(const char *s1, const char *s2)
{
	while (*s1 && (*s1 == *s2)) {
		s1++;
		s2++;
	}
	return *(const unsigned char *)s1 - *(const unsigned char *)s2;
}

void *mkrn_ll_memcpy(void *dest, const void *src, size_t n)
{
	char *d = (char *)dest;
	const char *s = (const char *)src;
	while (n--)
		*d++ = *s++;
	return dest;
}

void *mkrn_ll_memset(void *s, int c, size_t n)
{
	unsigned char *p = (unsigned char *)s;
	while (n--)
		*p++ = (unsigned char)c;
	return s;
}

static void set_error(int error, const char *msg)
{
	mkrn_ll_errno = error;
	mkrn_strncpy(mkrn_ll_error_msg, msg, sizeof(mkrn_ll_error_msg) - 1);
	mkrn_ll_error_msg[sizeof(mkrn_ll_error_msg) - 1] = '\0';
	M4K_LOG_ERROR("LDSO Error");
}

static int validate_header(mkrn_ll_header_t *header)
{
	if (header->magic != M4K_LL_MAGIC) {
		set_error(M4K_LL_ERROR_INVALID_FORMAT, "Invalid magic number");
		return -1;
	}
	if (header->version != 1) {
		set_error(M4K_LL_ERROR_INVALID_FORMAT, "Unsupported version");
		return -1;
	}

	uint32_t checksum = header->checksum;
	header->checksum = 0;
	uint32_t computed = 0;
	for (uint32_t i = 0; i < (uint32_t)(sizeof(mkrn_ll_header_t) / 4); i++)
		computed += ((uint32_t *)header)[i];
	header->checksum = checksum;

	if (computed != checksum) {
		set_error(M4K_LL_ERROR_INVALID_FORMAT, "Header checksum mismatch");
		return -1;
	}
	return 0;
}

/* Check if string ends with suffix */
static int str_ends_with(const char *s, const char *suf)
{
	size_t sl = mkrn_strlen(s);
	size_t fl = mkrn_strlen(suf);
	if (fl > sl)
		return 0;
	return mkrn_ll_strcmp(s + sl - fl, suf) == 0;
}

/* Open a library path from VFS, preferring .lf (2026-12 manuscript
 * standard) while transparently falling back to legacy .m4ll. */
static int open_library_with_fallback(const char *filename)
{
	int fd = mkrn_vfs_open(filename, M4K_O_RDONLY);
	if (fd >= 0)
		return fd;

	char alt[256];
	size_t len = mkrn_strlen(filename);
	if (len >= sizeof(alt) - 8)
		return -1;

	if (str_ends_with(filename, M4K_LL_LEGACY_EXT)) {
		/* Try replacing .m4ll -> .lf */
		size_t base = len - 5;
		mkrn_ll_memcpy(alt, filename, base);
		mkrn_ll_memcpy(alt + base, M4K_LF_EXT, 4);
		fd = mkrn_vfs_open(alt, M4K_O_RDONLY);
		if (fd >= 0)
			return fd;
	} else if (str_ends_with(filename, M4K_LF_EXT)) {
		/* Try replacing .lf -> .m4ll */
		size_t base = len - 3;
		mkrn_ll_memcpy(alt, filename, base);
		mkrn_ll_memcpy(alt + base, M4K_LL_LEGACY_EXT, 6);
		fd = mkrn_vfs_open(alt, M4K_O_RDONLY);
		if (fd >= 0)
			return fd;
	} else {
		/* No extension: try .lf first, then .m4ll */
		mkrn_ll_memcpy(alt, filename, len);
		mkrn_ll_memcpy(alt + len, M4K_LF_EXT, 4);
		fd = mkrn_vfs_open(alt, M4K_O_RDONLY);
		if (fd >= 0)
			return fd;
		mkrn_ll_memcpy(alt + len, M4K_LL_LEGACY_EXT, 6);
		fd = mkrn_vfs_open(alt, M4K_O_RDONLY);
		if (fd >= 0)
			return fd;
	}
	return -1;
}

/* Read an entire library file from VFS into kernel heap memory. */
static void *read_file_to_memory(const char *filename, size_t *size)
{
	if (!filename || !size) {
		set_error(M4K_LL_ERROR_FILE_NOT_FOUND, "Invalid filename");
		return NULL;
	}
	int fd = open_library_with_fallback(filename);
	if (fd < 0) {
		set_error(M4K_LL_ERROR_FILE_NOT_FOUND, "Library file not found");
		return NULL;
	}
	int fsize = mkrn_vfs_lseek(fd, 0, M4K_SEEK_END);
	if (fsize <= 0 || fsize > 4 * 1024 * 1024) {
		mkrn_vfs_close(fd);
		set_error(M4K_LL_ERROR_INVALID_FORMAT, "Invalid library file size");
		return NULL;
	}
	if (mkrn_vfs_lseek(fd, 0, M4K_SEEK_SET) < 0) {
		mkrn_vfs_close(fd);
		set_error(M4K_LL_ERROR_LOAD_FAILED, "Seek failed");
		return NULL;
	}

	uint8_t *buf = (uint8_t *)mkrn_alloc((size_t)fsize);
	if (!buf) {
		mkrn_vfs_close(fd);
		set_error(M4K_LL_ERROR_MEMORY_FAILED, "Out of memory reading library");
		return NULL;
	}

	int total = 0;
	while (total < fsize) {
		int r = mkrn_vfs_read(fd, buf + total, (uint32_t)(fsize - total));
		if (r <= 0)
			break;
		total += r;
	}
	mkrn_vfs_close(fd);

	if (total != fsize) {
		mkrn_free(buf);
		set_error(M4K_LL_ERROR_LOAD_FAILED, "Short read loading library");
		return NULL;
	}
	*size = (size_t)fsize;
	return buf;
}

static mkrn_ll_library_t *alloc_library(void)
{
	mkrn_ll_library_t *lib = (mkrn_ll_library_t *)mkrn_alloc(sizeof(mkrn_ll_library_t));
	if (!lib) {
		set_error(M4K_LL_ERROR_MEMORY_FAILED, "Failed to allocate library structure");
		return NULL;
	}
	mkrn_memset(lib, 0, sizeof(mkrn_ll_library_t));
	lib->status = M4K_LL_STATUS_UNLOADED;
	lib->ref_count = 1;
	return lib;
}

static void remove_symbols_for_library(mkrn_ll_library_t *lib)
{
	mkrn_ll_symbol_t **pp = &ldso_context.global_symbols;
	while (*pp) {
		mkrn_ll_symbol_t *cur = *pp;
		if (cur->library == lib) {
			*pp = cur->next;
			if (cur->name)
				mkrn_free(cur->name);
			mkrn_free(cur);
		} else {
			pp = &cur->next;
		}
	}
}

static void free_library(mkrn_ll_library_t *lib)
{
	if (!lib)
		return;
	remove_symbols_for_library(lib);
	if (lib->name) mkrn_free(lib->name);
	if (lib->base_addr) mkrn_free(lib->base_addr);
	if (lib->header) mkrn_free(lib->header);
	if (lib->symtab) mkrn_free(lib->symtab);
	if (lib->strtab) mkrn_free(lib->strtab);
	if (lib->reltab) mkrn_free(lib->reltab);
	if (lib->deptab) mkrn_free(lib->deptab);
	mkrn_free(lib);
}

static int add_global_symbol_ex(const char *name, void *address,
                                uint32_t type, uint32_t binding,
                                mkrn_ll_library_t *owner)
{
	mkrn_ll_symbol_t *symbol = (mkrn_ll_symbol_t *)mkrn_alloc(sizeof(mkrn_ll_symbol_t));
	if (!symbol) {
		set_error(M4K_LL_ERROR_MEMORY_FAILED, "Failed to allocate symbol structure");
		return -1;
	}
	symbol->name = mkrn_strdup(name);
	if (!symbol->name) {
		mkrn_free(symbol);
		set_error(M4K_LL_ERROR_MEMORY_FAILED, "Failed to duplicate symbol name");
		return -1;
	}
	symbol->address = address;
	symbol->size = 0;
	symbol->type = type;
	symbol->binding = binding;
	symbol->library = owner;
	symbol->next = ldso_context.global_symbols;
	ldso_context.global_symbols = symbol;
	return 0;
}

void *mkrn_ll_find_symbol(const char *name)
{
	if (!name)
		return NULL;
	mkrn_ll_symbol_t *symbol = ldso_context.global_symbols;
	while (symbol) {
		if (mkrn_ll_strcmp(symbol->name, name) == 0)
			return symbol->address;
		symbol = symbol->next;
	}
	return NULL;
}

int mkrn_ll_add_symbol(const char *name, void *address, uint32_t type, uint32_t binding)
{
	return add_global_symbol_ex(name, address, type, binding, NULL);
}

static uint32_t ldso_elf_sym_cb(const char *name, void *ctx)
{
	(void)ctx;
	return (uint32_t)(uintptr_t)mkrn_ll_find_symbol(name);
}

/* ── ELF32 ET_DYN shared object loader ── */
static int load_elf_so(mkrn_ll_library_t *lib, uint8_t *file_data, size_t file_size)
{
	if (file_size < sizeof(mkrn_elf32_ehdr_t)) {
		set_error(M4K_LL_ERROR_INVALID_FORMAT, "ELF too small");
		return -1;
	}
	const mkrn_elf32_ehdr_t *eh = (const mkrn_elf32_ehdr_t *)file_data;
	if (eh->e_ident[M4K_EI_CLASS] != M4K_ELFCLASS32
	    || eh->e_type != M4K_ET_DYN
	    || eh->e_machine != M4K_EM_386
	    || eh->e_phoff + (uint32_t)eh->e_phnum * eh->e_phentsize > file_size) {
		set_error(M4K_LL_ERROR_INVALID_FORMAT, "Not a valid i386 ET_DYN ELF");
		return -1;
	}

	uint32_t lo = 0xFFFFFFFFu, hi = 0;
	const mkrn_elf32_phdr_t *dyn_ph = NULL;
	for (uint32_t i = 0; i < eh->e_phnum; i++) {
		const mkrn_elf32_phdr_t *ph = (const mkrn_elf32_phdr_t *)(
			file_data + eh->e_phoff + i * eh->e_phentsize);
		if (ph->p_type == M4K_PT_DYNAMIC)
			dyn_ph = ph;
		if (ph->p_type != M4K_PT_LOAD || ph->p_memsz == 0)
			continue;
		if (ph->p_offset + ph->p_filesz > file_size) {
			set_error(M4K_LL_ERROR_INVALID_FORMAT, "LOAD segment out of file");
			return -1;
		}
		if (ph->p_vaddr < lo)
			lo = ph->p_vaddr;
		if (ph->p_vaddr + ph->p_memsz > hi)
			hi = ph->p_vaddr + ph->p_memsz;
	}
	if (hi <= lo || hi - lo > 4 * 1024 * 1024) {
		set_error(M4K_LL_ERROR_INVALID_FORMAT, "Invalid ET_DYN span");
		return -1;
	}

	uint32_t span = hi - lo;
	uint8_t *img = (uint8_t *)mkrn_alloc(span);
	if (!img) {
		set_error(M4K_LL_ERROR_MEMORY_FAILED, "Cannot allocate ET_DYN image");
		return -1;
	}
	mkrn_memset(img, 0, span);

	for (uint32_t i = 0; i < eh->e_phnum; i++) {
		const mkrn_elf32_phdr_t *ph = (const mkrn_elf32_phdr_t *)(
			file_data + eh->e_phoff + i * eh->e_phentsize);
		if (ph->p_type != M4K_PT_LOAD || ph->p_memsz == 0)
			continue;
		if (ph->p_filesz > 0)
			mkrn_memcpy(img + (ph->p_vaddr - lo),
			            file_data + ph->p_offset, ph->p_filesz);
	}

	lib->base_addr = img;
	uint32_t load_bias = (uint32_t)(uintptr_t)img - lo;

	if (dyn_ph && dyn_ph->p_offset + dyn_ph->p_filesz <= file_size) {
		uint32_t dt_rel = 0, dt_relsz = 0;
		uint32_t dt_jmprel = 0, dt_pltrelsz = 0;
		uint32_t dt_symtab = 0, dt_strtab = 0, dt_strsz = 0;
		const mkrn_elf32_dyn_t *dyn =
			(const mkrn_elf32_dyn_t *)(file_data + dyn_ph->p_offset);
		uint32_t ndyn = dyn_ph->p_filesz / sizeof(mkrn_elf32_dyn_t);
		for (uint32_t i = 0; i < ndyn && dyn[i].d_tag != M4K_DT_NULL; i++) {
			switch (dyn[i].d_tag) {
			case M4K_DT_REL:      dt_rel = dyn[i].d_val; break;
			case M4K_DT_RELSZ:    dt_relsz = dyn[i].d_val; break;
			case M4K_DT_JMPREL:   dt_jmprel = dyn[i].d_val; break;
			case M4K_DT_PLTRELSZ: dt_pltrelsz = dyn[i].d_val; break;
			case M4K_DT_SYMTAB:   dt_symtab = dyn[i].d_val; break;
			case M4K_DT_STRTAB:   dt_strtab = dyn[i].d_val; break;
			case M4K_DT_STRSZ:    dt_strsz = dyn[i].d_val; break;
			default: break;
			}
		}

		const mkrn_elf32_sym_t *symtab = (dt_symtab >= lo && dt_symtab < hi)
			? (const mkrn_elf32_sym_t *)(img + (dt_symtab - lo)) : NULL;
		const char *strtab = (dt_strtab >= lo && dt_strtab < hi)
			? (const char *)(img + (dt_strtab - lo)) : NULL;

		if (dt_rel && dt_relsz && dt_rel >= lo && dt_rel + dt_relsz <= hi) {
			const mkrn_elf32_rel_t *rels =
				(const mkrn_elf32_rel_t *)(img + (dt_rel - lo));
			if (m4k_elf32_apply_rel_table(img, span, load_bias, rels,
			                              dt_relsz / sizeof(mkrn_elf32_rel_t),
			                              symtab, strtab, dt_strsz,
			                              ldso_elf_sym_cb, NULL) < 0) {
				set_error(M4K_LL_ERROR_RELOCATION_FAILED, "ELF DT_REL failed");
				return -1;
			}
		}
		if (dt_jmprel && dt_pltrelsz && dt_jmprel >= lo
		    && dt_jmprel + dt_pltrelsz <= hi) {
			const mkrn_elf32_rel_t *jrels =
				(const mkrn_elf32_rel_t *)(img + (dt_jmprel - lo));
			if (m4k_elf32_apply_rel_table(img, span, load_bias, jrels,
			                              dt_pltrelsz / sizeof(mkrn_elf32_rel_t),
			                              symtab, strtab, dt_strsz,
			                              ldso_elf_sym_cb, NULL) < 0) {
				set_error(M4K_LL_ERROR_RELOCATION_FAILED, "ELF JMPREL failed");
				return -1;
			}
		}

		/* Export defined global/weak dynamic symbols */
		if (symtab && strtab && dt_strtab > dt_symtab) {
			uint32_t max_syms = (dt_strtab - dt_symtab) / sizeof(mkrn_elf32_sym_t);
			for (uint32_t i = 1; i < max_syms; i++) {
				if (symtab[i].st_shndx != 0 && symtab[i].st_name < dt_strsz) {
					const char *sname = strtab + symtab[i].st_name;
					if (sname[0]) {
						add_global_symbol_ex(sname,
						                     (void *)(uintptr_t)(load_bias + symtab[i].st_value),
						                     symtab[i].st_info & 0xFu,
						                     symtab[i].st_info >> 4, lib);
					}
				}
			}
		}
	}

	return 0;
}

/* ── Native .m4ll dynamic library loader ── */
static int parse_header(mkrn_ll_library_t *lib, void *file_data, size_t file_size)
{
	if (file_size < sizeof(mkrn_ll_header_t)) {
		set_error(M4K_LL_ERROR_INVALID_FORMAT, "File smaller than header");
		return -1;
	}
	mkrn_ll_header_t *header = (mkrn_ll_header_t *)file_data;
	if (validate_header(header) < 0)
		return -1;

	lib->header = (mkrn_ll_header_t *)mkrn_alloc(sizeof(mkrn_ll_header_t));
	if (!lib->header) {
		set_error(M4K_LL_ERROR_MEMORY_FAILED, "Failed to allocate header");
		return -1;
	}
	mkrn_memcpy(lib->header, header, sizeof(mkrn_ll_header_t));
	return 0;
}

static int parse_m4ll_tables(mkrn_ll_library_t *lib, uint8_t *file_data, size_t file_size)
{
	mkrn_ll_header_t *h = lib->header;

	/* Copy the entire image into a live allocation for code/data execution. */
	lib->base_addr = mkrn_alloc(file_size);
	if (!lib->base_addr) {
		set_error(M4K_LL_ERROR_MEMORY_FAILED, "Failed to allocate library image");
		return -1;
	}
	mkrn_memcpy(lib->base_addr, file_data, file_size);

	if (h->symtab_count > 0) {
		size_t bytes = (size_t)h->symtab_count * sizeof(mkrn_ll_sym_t);
		if (h->symtab_offset + bytes > file_size) {
			set_error(M4K_LL_ERROR_INVALID_FORMAT, "symtab out of bounds");
			return -1;
		}
		lib->symtab = (mkrn_ll_sym_t *)mkrn_alloc(bytes);
		if (!lib->symtab) return -1;
		mkrn_memcpy(lib->symtab, file_data + h->symtab_offset, bytes);
	}
	if (h->strtab_size > 0) {
		if (h->strtab_offset + h->strtab_size > file_size) {
			set_error(M4K_LL_ERROR_INVALID_FORMAT, "strtab out of bounds");
			return -1;
		}
		lib->strtab = (char *)mkrn_alloc(h->strtab_size);
		if (!lib->strtab) return -1;
		mkrn_memcpy(lib->strtab, file_data + h->strtab_offset, h->strtab_size);
	}
	if (h->rel_count > 0) {
		size_t bytes = (size_t)h->rel_count * sizeof(mkrn_ll_rel_t);
		if (h->rel_offset + bytes > file_size) {
			set_error(M4K_LL_ERROR_INVALID_FORMAT, "reltab out of bounds");
			return -1;
		}
		lib->reltab = (mkrn_ll_rel_t *)mkrn_alloc(bytes);
		if (!lib->reltab) return -1;
		mkrn_memcpy(lib->reltab, file_data + h->rel_offset, bytes);
	}
	if (h->dep_count > 0) {
		size_t bytes = (size_t)h->dep_count * sizeof(mkrn_ll_dep_t);
		if (h->dep_offset + bytes > file_size) {
			set_error(M4K_LL_ERROR_INVALID_FORMAT, "deptab out of bounds");
			return -1;
		}
		lib->deptab = (mkrn_ll_dep_t *)mkrn_alloc(bytes);
		if (!lib->deptab) return -1;
		mkrn_memcpy(lib->deptab, file_data + h->dep_offset, bytes);
	}

	/* Register exported symbols defined in this .m4ll library */
	for (uint32_t i = 0; i < h->symtab_count; i++) {
		mkrn_ll_sym_t *s = &lib->symtab[i];
		if (s->section != 0 && s->binding != M4K_LL_SYMBOL_LOCAL
		    && lib->strtab && s->name_offset < h->strtab_size) {
			void *addr = (uint8_t *)lib->base_addr + s->value;
			add_global_symbol_ex(lib->strtab + s->name_offset,
			                     addr, s->type, s->binding, lib);
		}
	}
	return 0;
}

int mkrn_ll_perform_relocations(mkrn_ll_library_t *lib)
{
	if (!lib || !lib->header)
		return 0;
	mkrn_ll_header_t *header = lib->header;

	for (uint32_t i = 0; i < header->rel_count; i++) {
		mkrn_ll_rel_t *rel = &lib->reltab[i];
		if (rel->sym_index >= header->symtab_count) {
			set_error(M4K_LL_ERROR_RELOCATION_FAILED, "Bad sym_index");
			return -1;
		}
		mkrn_ll_sym_t *sym = &lib->symtab[rel->sym_index];
		const char *sym_name = &lib->strtab[sym->name_offset];

		void *sym_addr = (sym->section != 0)
			? (void *)((uint8_t *)lib->base_addr + sym->value)
			: mkrn_ll_find_symbol(sym_name);
		if (!sym_addr && sym->binding != M4K_LL_SYMBOL_WEAK) {
			set_error(M4K_LL_ERROR_SYMBOL_NOT_FOUND, "Symbol not found");
			return -1;
		}

		uint32_t *rel_addr = (uint32_t *)((uint8_t *)lib->base_addr + rel->offset);
		switch (rel->info & 0xFFu) {
		case M4K_LL_RELOCATION_32:
			*rel_addr = (uint32_t)(uintptr_t)sym_addr + (uint32_t)rel->addend;
			break;
		case M4K_LL_RELOCATION_PC32:
			*rel_addr = (uint32_t)(uintptr_t)sym_addr + (uint32_t)rel->addend
				- (uint32_t)(uintptr_t)rel_addr;
			break;
		case M4K_LL_RELOCATION_GOT32:
		case M4K_LL_RELOCATION_PLT32:
			*rel_addr = (uint32_t)(uintptr_t)sym_addr;
			break;
		default:
			set_error(M4K_LL_ERROR_RELOCATION_FAILED, "Unknown relocation type");
			return -1;
		}
	}
	lib->status = M4K_LL_STATUS_RELOCATED;
	return 0;
}

int mkrn_ll_resolve_dependencies(mkrn_ll_library_t *lib)
{
	if (!lib || !lib->header)
		return 0;
	for (uint32_t i = 0; i < lib->header->dep_count; i++) {
		mkrn_ll_dep_t *dep = &lib->deptab[i];
		const char *dep_name = &lib->strtab[dep->name_offset];
		mkrn_ll_library_t *dep_lib = NULL;
		if (mkrn_ll_load_library(dep_name, &dep_lib) < 0) {
			set_error(M4K_LL_ERROR_DEPENDENCY_FAILED, "Failed to load dependency");
			return -1;
		}
		dep_lib->next = lib->deps;
		lib->deps = dep_lib;
	}
	return 0;
}

int mkrn_ll_load_library(const char *filename, mkrn_ll_library_t **lib)
{
	void *file_data;
	size_t file_size = 0;
	mkrn_ll_library_t *library;

	if (!filename || !lib)
		return -1;

	/* Reuse already loaded library (bump refcount) */
	for (mkrn_ll_library_t *cur = ldso_context.loaded_libs; cur; cur = cur->next) {
		if (cur->name && mkrn_ll_strcmp(cur->name, filename) == 0) {
			cur->ref_count++;
			*lib = cur;
			return 0;
		}
	}

	file_data = read_file_to_memory(filename, &file_size);
	if (!file_data)
		return -1;

	library = alloc_library();
	if (!library) {
		mkrn_free(file_data);
		return -1;
	}

	library->name = mkrn_strdup(filename);
	if (!library->name) {
		free_library(library);
		mkrn_free(file_data);
		set_error(M4K_LL_ERROR_MEMORY_FAILED, "Failed to duplicate library name");
		return -1;
	}

	uint8_t *bytes = (uint8_t *)file_data;
	if (file_size >= 4 && bytes[0] == M4K_ELFMAG0 && bytes[1] == M4K_ELFMAG1
	    && bytes[2] == M4K_ELFMAG2 && bytes[3] == M4K_ELFMAG3) {
		if (load_elf_so(library, bytes, file_size) < 0) {
			free_library(library);
			mkrn_free(file_data);
			return -1;
		}
	} else {
		if (parse_header(library, file_data, file_size) < 0
		    || parse_m4ll_tables(library, bytes, file_size) < 0
		    || mkrn_ll_resolve_dependencies(library) < 0
		    || mkrn_ll_perform_relocations(library) < 0) {
			free_library(library);
			mkrn_free(file_data);
			return -1;
		}
	}

	library->status = M4K_LL_STATUS_LOADED;
	library->next = ldso_context.loaded_libs;
	ldso_context.loaded_libs = library;
	*lib = library;

	mkrn_free(file_data);
	M4K_LOG_INFO("Library loaded successfully");
	return 0;
}

int mkrn_ll_unload_library(mkrn_ll_library_t *lib)
{
	if (!lib)
		return 0;
	if (lib->ref_count > 1) {
		lib->ref_count--;
		return 0;
	}
	mkrn_ll_library_t *prev = NULL;
	mkrn_ll_library_t *curr = ldso_context.loaded_libs;
	while (curr) {
		if (curr == lib) {
			if (prev)
				prev->next = curr->next;
			else
				ldso_context.loaded_libs = curr->next;
			break;
		}
		prev = curr;
		curr = curr->next;
	}
	free_library(lib);
	M4K_LOG_INFO("Library unloaded");
	return 0;
}

int mkrn_ll_init(void)
{
	M4K_LOG_INFO("Initializing dynamic linker...");
	mkrn_memset(&ldso_context, 0, sizeof(mkrn_ll_context_t));
	ldso_context.base_address = 0x00C00000u;
	mkrn_ll_errno = M4K_LL_ERROR_NONE;
	mkrn_ll_error_msg[0] = '\0';
	M4K_LOG_INFO("Dynamic linker initialized");
	return 0;
}

void mkrn_ll_cleanup(void)
{
	mkrn_ll_library_t *lib = ldso_context.loaded_libs;
	while (lib) {
		mkrn_ll_library_t *next = lib->next;
		lib->ref_count = 1;
		mkrn_ll_unload_library(lib);
		lib = next;
	}
	mkrn_ll_symbol_t *sym = ldso_context.global_symbols;
	while (sym) {
		mkrn_ll_symbol_t *next = sym->next;
		if (sym->name) mkrn_free(sym->name);
		mkrn_free(sym);
		sym = next;
	}
	ldso_context.global_symbols = NULL;
}

void *mkrn_ll_allocate_memory(size_t size, uint32_t flags)
{
	(void)flags;
	return mkrn_alloc(size);
}

void mkrn_ll_free_memory(void *ptr)
{
	mkrn_free(ptr);
}
