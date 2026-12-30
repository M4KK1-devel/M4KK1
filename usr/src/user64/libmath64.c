/*
 * M4KK1 4P1 - usr/src/user64/libmath64.c
 * Description: Minimal 64-bit dynamic library (.lf) for verifying ELF64
 *              DT_SYMTAB / DT_STRTAB dynamic symbol resolution in Ring 3 / EL0 / U-mode.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "../../../sys/src/include/m4k_abi64.h"

m4k_u64 m4k_add64(m4k_u64 a, m4k_u64 b)
{
	return a + b;
}

m4k_u64 m4k_mul64(m4k_u64 a, m4k_u64 b)
{
	return a * b;
}
