/*
 * M4KK1 4P1 - arch/amd64/user64_test.c
 * Description: Standalone 64-bit Ring 3 PIE (ET_DYN) userspace verification
 *              program. Exercises CPL=3 execution and SYSCALL/SYSRET ABI
 *              (getpid, write, brk, uname, exit).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "user64_abi.h"

static void u64_puts(const char *s)
{
	u64 len = 0;
	while (s[len])
		len++;
	(void)m4k64_sc3(M4K64_SYS_WRITE, 1ULL, (u64)s, len);
}

void _start(void)
{
	/* 1. Verify we are truly running at CPL=3 (Ring 3) */
	u16 cs = 0;
	__asm__ volatile("mov %%cs, %0" : "=r"(cs));
	if ((cs & 3u) != 3u)
		m4k64_sc1(M4K64_SYS_EXIT, 10ULL);

	/* 2. SYSCALL getpid */
	u64 pid = m4k64_sc0(M4K64_SYS_GETPID);
	if (pid != 100ULL)
		m4k64_sc1(M4K64_SYS_EXIT, 11ULL);

	/* 3. SYSCALL write */
	u64_puts("[USER64] Ring 3 PIE active via SYSCALL/SYSRET\n");

	/* 4. SYSCALL uname */
	char ubuf[32];
	u64 ulen = m4k64_sc2(M4K64_SYS_UNAME, (u64)ubuf, sizeof(ubuf));
	if (ulen < 5 || ubuf[0] != 'M' || ubuf[1] != '4')
		m4k64_sc1(M4K64_SYS_EXIT, 12ULL);

	/* 5. SYSCALL brk: grow 64-bit user heap by 4 KiB and verify RW */
	u64 b0 = m4k64_sc1(M4K64_SYS_BRK, 0ULL);
	u64 b1 = m4k64_sc1(M4K64_SYS_BRK, b0 + 4096ULL);
	if (b1 != b0 + 4096ULL)
		m4k64_sc1(M4K64_SYS_EXIT, 13ULL);

	volatile u64 *hp = (volatile u64 *)b0;
	*hp = 0x4D344B3634555352ULL;
	if (*hp != 0x4D344B3634555352ULL)
		m4k64_sc1(M4K64_SYS_EXIT, 14ULL);

	/* 6. SYSCALL yield */
	if (m4k64_sc0(M4K64_SYS_YIELD) != 0ULL)
		m4k64_sc1(M4K64_SYS_EXIT, 15ULL);

	/* 7. Clean exit back to kernel with status 42 */
	m4k64_sc1(M4K64_SYS_EXIT, 42ULL);
	for (;;)
		;
}
