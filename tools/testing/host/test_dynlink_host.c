/*
 * M4KK1 4P1 - test_dynlink_host.c
 * Description: Host white-box unit tests for ELF32 dynamic relocation engine
 *              (sys/src/include/elf_dyn_core.h).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include <stdio.h>
#include <stdint.h>
#include <string.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;

#include "elf_dyn_core.h"

static int g_pass = 0;

#define CHECK(cond) do { \
	if (!(cond)) { \
		fprintf(stderr, "FAIL at line %d: %s\n", __LINE__, #cond); \
		return 1; \
	} \
	g_pass++; \
} while (0)

static uint32_t fake_resolver(const char *name, void *ctx)
{
	(void)ctx;
	if (strcmp(name, "ext_fn") == 0)
		return 0x00B01234u;
	return 0;
}

int main(void)
{
	uint8_t img[64];
	memset(img, 0, sizeof(img));

	/* Seed slots:
	 *  off 0: R_386_RELATIVE addend = 0x100
	 *  off 4: R_386_32 addend = 0x10 (local defined symbol val=0x20)
	 *  off 8: R_386_PC32 addend = 0 (ext_fn = 0x00B01234, place = bias+8)
	 *  off 12: R_386_GLOB_DAT (ext_fn)
	 *  off 16: R_386_JMP_SLOT (ext_fn)
	 */
	uint32_t *w = (uint32_t *)img;
	w[0] = 0x100u;
	w[1] = 0x10u;
	w[2] = 0u;
	w[3] = 0xDEADu;
	w[4] = 0xBEEFu;

	static const char strtab[] = "\0local_sym\0ext_fn\0weak_missing\0";
	mkrn_elf32_sym_t syms[4];
	memset(syms, 0, sizeof(syms));
	syms[1].st_name = 1;  /* "local_sym" */
	syms[1].st_value = 0x20u;
	syms[1].st_shndx = 1;
	syms[1].st_info = (1u << 4); /* STB_GLOBAL */

	syms[2].st_name = 11; /* "ext_fn" */
	syms[2].st_value = 0;
	syms[2].st_shndx = 0; /* SHN_UNDEF */
	syms[2].st_info = (1u << 4);

	syms[3].st_name = 18; /* "weak_missing" */
	syms[3].st_value = 0;
	syms[3].st_shndx = 0;
	syms[3].st_info = (2u << 4); /* STB_WEAK */

	mkrn_elf32_rel_t rels[6] = {
		{ 0,  M4K_R_386_RELATIVE },
		{ 4,  (1u << 8) | M4K_R_386_32 },
		{ 8,  (2u << 8) | M4K_R_386_PC32 },
		{ 12, (2u << 8) | M4K_R_386_GLOB_DAT },
		{ 16, (2u << 8) | M4K_R_386_JMP_SLOT },
		{ 20, (3u << 8) | M4K_R_386_GLOB_DAT }, /* weak unresolved -> 0 */
	};

	uint32_t bias = 0x00A00000u;
	int applied = m4k_elf32_apply_rel_table(
		img, sizeof(img), bias, rels, 6,
		syms, strtab, sizeof(strtab), fake_resolver, NULL);
	CHECK(applied == 6);
	CHECK(w[0] == bias + 0x100u);
	CHECK(w[1] == bias + 0x20u + 0x10u);
	CHECK(w[2] == 0x00B01234u - (bias + 8u));
	CHECK(w[3] == 0x00B01234u);
	CHECK(w[4] == 0x00B01234u);
	CHECK(w[5] == 0u);

	/* Error cases: out-of-bounds offset & unknown relocation rejected */
	mkrn_elf32_rel_t bad_oob[1] = { { 62, M4K_R_386_RELATIVE } };
	CHECK(m4k_elf32_apply_rel_table(img, sizeof(img), bias, bad_oob, 1,
	                                syms, strtab, sizeof(strtab),
	                                fake_resolver, NULL) < 0);

	mkrn_elf32_rel_t bad_type[1] = { { 0, (1u << 8) | 99u } };
	CHECK(m4k_elf32_apply_rel_table(img, sizeof(img), bias, bad_type, 1,
	                                syms, strtab, sizeof(strtab),
	                                fake_resolver, NULL) < 0);

	/* Unresolved strong symbol rejected */
	mkrn_elf32_rel_t bad_sym[1] = { { 12, (2u << 8) | M4K_R_386_GLOB_DAT } };
	CHECK(m4k_elf32_apply_rel_table(img, sizeof(img), bias, bad_sym, 1,
	                                syms, strtab, sizeof(strtab),
	                                NULL, NULL) < 0);

	printf("test_dynlink_host: %d assertions passed\n", g_pass);
	return 0;
}
