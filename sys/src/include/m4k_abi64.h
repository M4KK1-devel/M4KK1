/*
 * M4KK1 4P1 - sys/src/include/m4k_abi64.h
 * Description: Architecture-independent 4P1 64-bit userspace ABI contract
 *              shared by amd64, aarch64, and riscv64 backends.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * Register conventions per architecture:
 *   amd64   (SYSCALL/SYSRET): RAX=nr/ret, RDI, RSI, RDX, R10, R8, R9
 *   aarch64 (SVC #0):         X8=nr,      X0..X5=args, X0=ret
 *   riscv64 (ECALL):          A7=nr,      A0..A5=args, A0=ret
 *
 * Return convention:
 *   >= 0  : success (or non-negative value / address)
 *   <  0  : negative M4K64_E* error code (cast to m4k_u64 in registers)
 */

#ifndef _M4KK1_M4K_ABI64_H_
#define _M4KK1_M4K_ABI64_H_

typedef unsigned char      m4k_u8;
typedef unsigned short     m4k_u16;
typedef unsigned int       m4k_u32;
typedef unsigned long long m4k_u64;
typedef signed int         m4k_i32;
typedef signed long long   m4k_i64;

/* ── 4P1 64-bit Syscall Numbers (frozen, shared across all 64-bit arches) ── */
#define M4K64_SYS_READ     0ULL
#define M4K64_SYS_WRITE    1ULL
#define M4K64_SYS_GETPID   2ULL
#define M4K64_SYS_BRK      3ULL
#define M4K64_SYS_YIELD    4ULL
#define M4K64_SYS_OPEN     5ULL
#define M4K64_SYS_CLOSE    6ULL
#define M4K64_SYS_STAT     7ULL
#define M4K64_SYS_GETDENTS 8ULL
#define M4K64_SYS_SPAWN    9ULL
#define M4K64_SYS_DLOPEN   10ULL
#define M4K64_SYS_DLSYM    11ULL
#define M4K64_SYS_DLCLOSE  12ULL
#define M4K64_SYS_UPTIME   13ULL
#define M4K64_SYS_UNLINK   14ULL
#define M4K64_SYS_EXIT     60ULL
#define M4K64_SYS_UNAME    63ULL

/* ── Open flags (4P1 consistent with i386 O_* bits) ── */
#define M4K64_O_RDONLY     0x0001ULL
#define M4K64_O_WRONLY     0x0002ULL
#define M4K64_O_RDWR       0x0003ULL
#define M4K64_O_CREAT      0x0100ULL
#define M4K64_O_TRUNC      0x1000ULL

/* ── Negative error codes (fixed across all 64-bit arches) ── */
#define M4K64_OK           0LL
#define M4K64_EPERM       (-1LL)
#define M4K64_ENOENT      (-2LL)
#define M4K64_EIO         (-5LL)
#define M4K64_ENOEXEC     (-8LL)
#define M4K64_EBADF       (-9LL)
#define M4K64_ENOMEM      (-12LL)
#define M4K64_EACCES      (-13LL)
#define M4K64_EFAULT      (-14LL)
#define M4K64_EEXIST      (-17LL)
#define M4K64_EINVAL      (-22LL)
#define M4K64_EMFILE      (-24LL)
#define M4K64_ENOSPC      (-28LL)
#define M4K64_ENOSYS      (-38LL)

/* ── Fixed-width ABI structures (no host-pointer fields) ── */

#define M4K64_DT_REG       1U
#define M4K64_DT_DIR       2U

struct m4k64_stat {
	m4k_u32 size;
	m4k_u32 mode;
	m4k_u32 type;
	m4k_u32 reserved;
};

struct m4k64_dirent {
	m4k_u32 type;
	m4k_u32 size;
	char    name[56];
};

_Static_assert(sizeof(struct m4k64_stat) == 16, "m4k64_stat size");
_Static_assert(sizeof(struct m4k64_dirent) == 64, "m4k64_dirent size");

#endif /* _M4KK1_M4K_ABI64_H_ */
