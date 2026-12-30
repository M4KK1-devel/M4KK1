/*
 * M4KK1 4P1 - arch/amd64/user64_abi.h
 * Description: Native 64-bit long-mode userspace ABI contract (SYSCALL/SYSRET).
 *
 * Register convention (System V AMD64 SYSCALL):
 *   RAX = syscall number / return value
 *   RDI = arg1, RSI = arg2, RDX = arg3, R10 = arg4, R8 = arg5, R9 = arg6
 *   RCX, R11 clobbered by CPU (RIP, RFLAGS)
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_AMD64_USER64_ABI_H_
#define _M4KK1_AMD64_USER64_ABI_H_

#include "../../include/m4k_abi64.h"

typedef m4k_u8  u8;
typedef m4k_u16 u16;
typedef m4k_u32 u32;
typedef m4k_u64 u64;

/* Ring 3 virtual layout (mapped 4 KiB U/S=1 pages) */
#define M4K64_USER_BASE       0x00400000ULL
#define M4K64_USER_HEAP_BASE  0x00480000ULL
#define M4K64_USER_HEAP_LIMIT 0x00580000ULL
#define M4K64_USER_DLIB_BASE  0x00580000ULL
#define M4K64_USER_DLIB_LIMIT 0x005C0000ULL
#define M4K64_USER_STACK_TOP  0x005FF000ULL
#define M4K64_CHILD_BASE      0x00600000ULL
#define M4K64_CHILD_LIMIT     0x00680000ULL
#define M4K64_CHILD_STACK_TOP 0x007FF000ULL
#define M4K64_USER_VA_END     0x00800000ULL

/* GDT selectors for SYSCALL/SYSRET */
#define M4K64_SEL_KCODE  0x08
#define M4K64_SEL_KDATA  0x10
#define M4K64_SEL_UDATA  0x23
#define M4K64_SEL_UCODE  0x2B
#define M4K64_SEL_TSS    0x30

static inline u64 m4k64_sc0(u64 num)
{
	u64 ret;
	__asm__ volatile("syscall"
	                 : "=a"(ret)
	                 : "a"(num)
	                 : "rcx", "r11", "memory");
	return ret;
}

static inline u64 m4k64_sc1(u64 num, u64 a1)
{
	u64 ret;
	__asm__ volatile("syscall"
	                 : "=a"(ret)
	                 : "a"(num), "D"(a1)
	                 : "rcx", "r11", "memory");
	return ret;
}

static inline u64 m4k64_sc2(u64 num, u64 a1, u64 a2)
{
	u64 ret;
	__asm__ volatile("syscall"
	                 : "=a"(ret)
	                 : "a"(num), "D"(a1), "S"(a2)
	                 : "rcx", "r11", "memory");
	return ret;
}

static inline u64 m4k64_sc3(u64 num, u64 a1, u64 a2, u64 a3)
{
	u64 ret;
	__asm__ volatile("syscall"
	                 : "=a"(ret)
	                 : "a"(num), "D"(a1), "S"(a2), "d"(a3)
	                 : "rcx", "r11", "memory");
	return ret;
}

#endif /* _M4KK1_AMD64_USER64_ABI_H_ */
