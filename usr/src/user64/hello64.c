/*
 * M4KK1 4P1 - usr/src/user64/hello64.c
 * Description: Standalone 64-bit PIE userland binary loaded from /bin/hello64.
 *              Exercises file open/read/write/close and non-zero exit status (77).
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "u64_syscall.h"

void _start(void)
{
	u64_puts("[HELLO64] running from /bin/hello64\n");

	/* Read /etc/motd */
	m4k_i64 fd = m4k64_sc2(M4K64_SYS_OPEN,
	                       (m4k_u64)(unsigned long)"/etc/motd",
	                       M4K64_O_RDONLY);
	if (fd < 0)
		m4k64_sc1(M4K64_SYS_EXIT, 11ULL);

	char buf[128];
	m4k_i64 n = m4k64_sc3(M4K64_SYS_READ, (m4k_u64)fd,
	                      (m4k_u64)(unsigned long)buf, sizeof(buf) - 1);
	(void)m4k64_sc1(M4K64_SYS_CLOSE, (m4k_u64)fd);
	if (n <= 0)
		m4k64_sc1(M4K64_SYS_EXIT, 12ULL);
	buf[n] = '\0';
	u64_puts("[HELLO64] motd=");
	u64_puts(buf);

	/* Write /tmp/hello64.txt and read it back */
	const char msg[] = "4P1-64BIT-IO-OK\n";
	m4k_i64 wfd = m4k64_sc2(M4K64_SYS_OPEN,
	                        (m4k_u64)(unsigned long)"/tmp/hello64.txt",
	                        M4K64_O_WRONLY | M4K64_O_CREAT | M4K64_O_TRUNC);
	if (wfd < 0)
		m4k64_sc1(M4K64_SYS_EXIT, 13ULL);
	m4k_i64 wn = m4k64_sc3(M4K64_SYS_WRITE, (m4k_u64)wfd,
	                       (m4k_u64)(unsigned long)msg, sizeof(msg) - 1);
	(void)m4k64_sc1(M4K64_SYS_CLOSE, (m4k_u64)wfd);
	if (wn != (m4k_i64)(sizeof(msg) - 1))
		m4k64_sc1(M4K64_SYS_EXIT, 14ULL);

	m4k_i64 rfd = m4k64_sc2(M4K64_SYS_OPEN,
	                        (m4k_u64)(unsigned long)"/tmp/hello64.txt",
	                        M4K64_O_RDONLY);
	if (rfd < 0)
		m4k64_sc1(M4K64_SYS_EXIT, 15ULL);
	char rbuf[64];
	m4k_i64 rn = m4k64_sc3(M4K64_SYS_READ, (m4k_u64)rfd,
	                       (m4k_u64)(unsigned long)rbuf, sizeof(rbuf) - 1);
	(void)m4k64_sc1(M4K64_SYS_CLOSE, (m4k_u64)rfd);
	if (rn != wn)
		m4k64_sc1(M4K64_SYS_EXIT, 16ULL);
	for (m4k_i64 i = 0; i < rn; i++) {
		if (rbuf[i] != msg[i])
			m4k64_sc1(M4K64_SYS_EXIT, 17ULL);
	}

	u64_puts("[HELLO64] file round-trip OK, exiting 77\n");
	m4k64_sc1(M4K64_SYS_EXIT, 77ULL);
	for (;;)
		;
}
