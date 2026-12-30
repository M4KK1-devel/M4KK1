/*
 * M4KK1 4P1 - usr/src/user64/u64_syscall.h
 * Description: Portable 4P1 64-bit syscall inline wrappers for amd64,
 *              aarch64, and riscv64 userspace binaries.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#ifndef _M4KK1_U64_SYSCALL_H_
#define _M4KK1_U64_SYSCALL_H_

#include "../../../sys/src/include/m4k_abi64.h"

#if defined(__x86_64__)

static inline m4k_i64 m4k64_sc0(m4k_u64 num)
{
	m4k_u64 ret;
	__asm__ volatile("syscall"
	                 : "=a"(ret)
	                 : "a"(num)
	                 : "rcx", "r11", "memory");
	return (m4k_i64)ret;
}

static inline m4k_i64 m4k64_sc1(m4k_u64 num, m4k_u64 a1)
{
	m4k_u64 ret;
	__asm__ volatile("syscall"
	                 : "=a"(ret)
	                 : "a"(num), "D"(a1)
	                 : "rcx", "r11", "memory");
	return (m4k_i64)ret;
}

static inline m4k_i64 m4k64_sc2(m4k_u64 num, m4k_u64 a1, m4k_u64 a2)
{
	m4k_u64 ret;
	__asm__ volatile("syscall"
	                 : "=a"(ret)
	                 : "a"(num), "D"(a1), "S"(a2)
	                 : "rcx", "r11", "memory");
	return (m4k_i64)ret;
}

static inline m4k_i64 m4k64_sc3(m4k_u64 num, m4k_u64 a1, m4k_u64 a2, m4k_u64 a3)
{
	m4k_u64 ret;
	__asm__ volatile("syscall"
	                 : "=a"(ret)
	                 : "a"(num), "D"(a1), "S"(a2), "d"(a3)
	                 : "rcx", "r11", "memory");
	return (m4k_i64)ret;
}

#elif defined(__aarch64__)

static inline m4k_i64 m4k64_sc0(m4k_u64 num)
{
	register m4k_u64 x8 __asm__("x8") = num;
	register m4k_u64 x0 __asm__("x0");
	__asm__ volatile("svc #0" : "=r"(x0) : "r"(x8) : "memory");
	return (m4k_i64)x0;
}

static inline m4k_i64 m4k64_sc1(m4k_u64 num, m4k_u64 a1)
{
	register m4k_u64 x8 __asm__("x8") = num;
	register m4k_u64 x0 __asm__("x0") = a1;
	__asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory");
	return (m4k_i64)x0;
}

static inline m4k_i64 m4k64_sc2(m4k_u64 num, m4k_u64 a1, m4k_u64 a2)
{
	register m4k_u64 x8 __asm__("x8") = num;
	register m4k_u64 x0 __asm__("x0") = a1;
	register m4k_u64 x1 __asm__("x1") = a2;
	__asm__ volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x8) : "memory");
	return (m4k_i64)x0;
}

static inline m4k_i64 m4k64_sc3(m4k_u64 num, m4k_u64 a1, m4k_u64 a2, m4k_u64 a3)
{
	register m4k_u64 x8 __asm__("x8") = num;
	register m4k_u64 x0 __asm__("x0") = a1;
	register m4k_u64 x1 __asm__("x1") = a2;
	register m4k_u64 x2 __asm__("x2") = a3;
	__asm__ volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x8) : "memory");
	return (m4k_i64)x0;
}

#elif defined(__riscv) && (__riscv_xlen == 64)

static inline m4k_i64 m4k64_sc0(m4k_u64 num)
{
	register m4k_u64 a7 __asm__("a7") = num;
	register m4k_u64 a0 __asm__("a0");
	__asm__ volatile("ecall" : "=r"(a0) : "r"(a7) : "memory");
	return (m4k_i64)a0;
}

static inline m4k_i64 m4k64_sc1(m4k_u64 num, m4k_u64 a1)
{
	register m4k_u64 a7 __asm__("a7") = num;
	register m4k_u64 a0 __asm__("a0") = a1;
	__asm__ volatile("ecall" : "+r"(a0) : "r"(a7) : "memory");
	return (m4k_i64)a0;
}

static inline m4k_i64 m4k64_sc2(m4k_u64 num, m4k_u64 a1, m4k_u64 a2)
{
	register m4k_u64 a7 __asm__("a7") = num;
	register m4k_u64 a0 __asm__("a0") = a1;
	register m4k_u64 a1r __asm__("a1") = a2;
	__asm__ volatile("ecall" : "+r"(a0) : "r"(a1r), "r"(a7) : "memory");
	return (m4k_i64)a0;
}

static inline m4k_i64 m4k64_sc3(m4k_u64 num, m4k_u64 a1, m4k_u64 a2, m4k_u64 a3)
{
	register m4k_u64 a7 __asm__("a7") = num;
	register m4k_u64 a0 __asm__("a0") = a1;
	register m4k_u64 a1r __asm__("a1") = a2;
	register m4k_u64 a2r __asm__("a2") = a3;
	__asm__ volatile("ecall" : "+r"(a0) : "r"(a1r), "r"(a2r), "r"(a7) : "memory");
	return (m4k_i64)a0;
}

#else
#error "Unsupported 64-bit architecture for u64_syscall.h"
#endif

static inline void u64_puts(const char *s)
{
	m4k_u64 n = 0;
	while (s[n])
		n++;
	(void)m4k64_sc3(M4K64_SYS_WRITE, 1ULL, (m4k_u64)(unsigned long)s, n);
}

static inline void u64_put_dec(m4k_i64 v)
{
	char buf[24];
	int i = 23;
	buf[i--] = '\0';
	if (v < 0) {
		u64_puts("-");
		v = -v;
	}
	if (v == 0) {
		u64_puts("0");
		return;
	}
	while (v > 0 && i >= 0) {
		buf[i--] = (char)('0' + (v % 10));
		v /= 10;
	}
	u64_puts(&buf[i + 1]);
}

#endif /* _M4KK1_U64_SYSCALL_H_ */
