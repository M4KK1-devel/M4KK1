/*
 * M4KK1 4P1 - machdep.h
 * Description: i386 machine-dependent CPU barriers, interrupt control,
 *              and block memory primitives (HAL for arch-independent layers).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_MACHDEP_H_
#define _M4KK1_MACHDEP_H_

#include <stddef.h>
#include <stdint.h>

#define M4K_CLI()            __asm__ volatile ("cli")
#define M4K_STI()            __asm__ volatile ("sti")
#define M4K_HLT()            __asm__ volatile ("hlt")
#define M4K_PAUSE()          __asm__ volatile ("pause")
#define M4K_CLI_HLT()        __asm__ volatile ("cli; hlt")
#define M4K_MEMORY_BARRIER() __asm__ volatile ("" ::: "memory")
#define M4K_READ_BARRIER()   __asm__ volatile ("" ::: "memory")
#define M4K_WRITE_BARRIER()  __asm__ volatile ("" ::: "memory")

/**
 * mkrn_arch_copy32 - Copy 32-bit words via rep movsl.
 * @pDest: Destination word-aligned pointer.
 * @pSrc:  Source word-aligned pointer.
 * @n:     Number of 32-bit words to copy.
 */
static inline void
mkrn_arch_copy32(uint32_t *pDest, const uint32_t *pSrc, size_t n)
{
	__asm__ __volatile__(
		"rep movsl"
		: "+D"(pDest), "+S"(pSrc), "+c"(n)
		:
		: "memory");
}

/**
 * mkrn_arch_fill32 - Fill 32-bit words via rep stosl.
 * @pDest: Destination word-aligned pointer.
 * @n:     Number of 32-bit words to fill.
 * @c:     32-bit fill pattern.
 */
static inline void
mkrn_arch_fill32(uint32_t *pDest, size_t n, uint32_t c)
{
	__asm__ __volatile__(
		"rep stosl"
		: "+D"(pDest), "+c"(n)
		: "a"(c)
		: "memory");
}

#endif /* _M4KK1_MACHDEP_H_ */
