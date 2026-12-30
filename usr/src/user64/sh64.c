/*
 * M4KK1 4P1 - usr/src/user64/sh64.c
 * Description: Minimal 64-bit native Ring 3 / EL0 / U-mode shell loaded from
 *              /bin/sh64. Runs scripted commands from /etc/rc64.4sh to verify
 *              uname, ls, cat, write, child spawn + exit status, and .lf
 *              dynamic library loading.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "u64_syscall.h"

static int str_eq(const char *a, const char *b)
{
	while (*a && *b) {
		if (*a != *b)
			return 0;
		a++;
		b++;
	}
	return *a == *b;
}

static int str_prefix(const char *s, const char *p)
{
	while (*p) {
		if (*s++ != *p++)
			return 0;
	}
	return 1;
}

static int exec_line(char *line)
{
	while (*line == ' ' || *line == '\t')
		line++;
	if (*line == '\0' || *line == '#')
		return 0;

	if (str_prefix(line, "echo ")) {
		u64_puts(line + 5);
		u64_puts("\n");
		return 0;
	}
	if (str_eq(line, "uname")) {
		char ub[48];
		m4k_i64 n = m4k64_sc2(M4K64_SYS_UNAME, (m4k_u64)(unsigned long)ub, sizeof(ub));
		if (n <= 0)
			return 1;
		u64_puts("[SH64] uname=");
		u64_puts(ub);
		u64_puts("\n");
		return 0;
	}
	if (str_eq(line, "ls")) {
		struct m4k64_dirent ents[16];
		m4k_i64 n = m4k64_sc3(M4K64_SYS_GETDENTS, 0ULL,
		                      (m4k_u64)(unsigned long)ents, 16ULL);
		if (n <= 0)
			return 2;
		u64_puts("[SH64] ls count=");
		u64_put_dec(n);
		u64_puts("\n");
		for (m4k_i64 i = 0; i < n; i++) {
			u64_puts("  ");
			u64_puts(ents[i].name);
			u64_puts("\n");
		}
		return 0;
	}
	if (str_prefix(line, "cat ")) {
		const char *path = line + 4;
		m4k_i64 fd = m4k64_sc2(M4K64_SYS_OPEN, (m4k_u64)(unsigned long)path, M4K64_O_RDONLY);
		if (fd < 0)
			return 3;
		char buf[256];
		m4k_i64 n = m4k64_sc3(M4K64_SYS_READ, (m4k_u64)fd,
		                      (m4k_u64)(unsigned long)buf, sizeof(buf) - 1);
		(void)m4k64_sc1(M4K64_SYS_CLOSE, (m4k_u64)fd);
		if (n < 0)
			return 4;
		buf[n] = '\0';
		u64_puts("[SH64] cat ");
		u64_puts(path);
		u64_puts(": ");
		u64_puts(buf);
		return 0;
	}
	if (str_prefix(line, "run ")) {
		const char *path = line + 4;
		m4k_i64 rc = m4k64_sc2(M4K64_SYS_SPAWN, (m4k_u64)(unsigned long)path, 0ULL);
		u64_puts("[SH64] run ");
		u64_puts(path);
		u64_puts(" -> exit=");
		u64_put_dec(rc);
		u64_puts("\n");
		if (rc != 77)
			return 5;
		return 0;
	}
	if (str_prefix(line, "dltest ")) {
		const char *path = line + 7;
		m4k_i64 h = m4k64_sc1(M4K64_SYS_DLOPEN, (m4k_u64)(unsigned long)path);
		if (h < 0) {
			u64_puts("[SH64] dlopen failed\n");
			return 6;
		}
		m4k_u64 fn_add = (m4k_u64)m4k64_sc2(M4K64_SYS_DLSYM, (m4k_u64)h,
		                                    (m4k_u64)(unsigned long)"m4k_add64");
		m4k_u64 fn_mul = (m4k_u64)m4k64_sc2(M4K64_SYS_DLSYM, (m4k_u64)h,
		                                    (m4k_u64)(unsigned long)"m4k_mul64");
		if (!fn_add || !fn_mul) {
			u64_puts("[SH64] dlsym failed\n");
			return 7;
		}
		typedef m4k_u64 (*binop_fn)(m4k_u64, m4k_u64);
		m4k_u64 sum = ((binop_fn)(unsigned long)fn_add)(19ULL, 23ULL);
		m4k_u64 prod = ((binop_fn)(unsigned long)fn_mul)(6ULL, 7ULL);
		(void)m4k64_sc1(M4K64_SYS_DLCLOSE, (m4k_u64)h);
		u64_puts("[SH64] dltest add=");
		u64_put_dec((m4k_i64)sum);
		u64_puts(" mul=");
		u64_put_dec((m4k_i64)prod);
		u64_puts("\n");
		if (sum != 42ULL || prod != 42ULL)
			return 8;
		return 0;
	}
	u64_puts("[SH64] unknown cmd: ");
	u64_puts(line);
	u64_puts("\n");
	return 9;
}

void _start(void)
{
	u64_puts("[SH64] M4KK1 64-bit native shell active\n");

	m4k_i64 fd = m4k64_sc2(M4K64_SYS_OPEN,
	                       (m4k_u64)(unsigned long)"/etc/rc64.4sh",
	                       M4K64_O_RDONLY);
	if (fd < 0) {
		u64_puts("[SH64] missing /etc/rc64.4sh\n");
		m4k64_sc1(M4K64_SYS_EXIT, 20ULL);
	}

	char script[512];
	m4k_i64 n = m4k64_sc3(M4K64_SYS_READ, (m4k_u64)fd,
	                      (m4k_u64)(unsigned long)script, sizeof(script) - 1);
	(void)m4k64_sc1(M4K64_SYS_CLOSE, (m4k_u64)fd);
	if (n <= 0)
		m4k64_sc1(M4K64_SYS_EXIT, 21ULL);
	script[n] = '\0';

	char *p = script;
	while (*p) {
		char *line = p;
		while (*p && *p != '\n' && *p != '\r')
			p++;
		while (*p == '\n' || *p == '\r')
			*p++ = '\0';
		int rc = exec_line(line);
		if (rc != 0) {
			u64_puts("[SH64] command failed rc=");
			u64_put_dec((m4k_i64)rc);
			u64_puts("\n");
			m4k64_sc1(M4K64_SYS_EXIT, (m4k_u64)(30 + rc));
		}
	}

	u64_puts("[SH64] all commands passed, exiting 0\n");
	m4k64_sc1(M4K64_SYS_EXIT, 0ULL);
	for (;;)
		;
}
