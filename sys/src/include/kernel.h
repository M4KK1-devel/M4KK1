/*
 * M4KK1 4P1 - kernel.h
 * Description: Core kernel data structures and function declarations.
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "multiboot.h"
#include "m4k_version.h"
#include <machdep.h>

#define M4K_MAGIC 0x4D344B4B

// Kernel version.  The authoritative source is the repo-root VERSION file
// (MAJOR/MINOR/PATCH/BUILD/DATE/CODENAME/CLASSIFIER).
// Format (2026-12 manuscript): M.m.p, build:<build>, date:<YYYYMMDD>, codename:"<codename>"
#ifndef M4K_VERSION_MAJOR
#define M4K_VERSION_MAJOR 0
#endif
#ifndef M4K_VERSION_MINOR
#define M4K_VERSION_MINOR 0
#endif
#ifndef M4K_VERSION_PATCH
#define M4K_VERSION_PATCH 1
#endif
#ifndef M4K_VERSION_BUILD
#define M4K_VERSION_BUILD 23
#endif
#ifndef M4K_VERSION_DATE
#define M4K_VERSION_DATE "20261205"
#endif
#ifndef M4K_VERSION_CODENAME
#define M4K_VERSION_CODENAME "Irregular Fix"
#endif
#ifndef M4K_VERSION_TYPE
#define M4K_VERSION_TYPE "alpha1"
#endif

#define M4K_MAX_PROCESSES 256
#define M4K_STACK_SIZE 65536
#define M4K_PAGE_SIZE 4096
#define M4K_HEAP_SIZE (1024 * 1024)

typedef struct {
    u32 magic;
    u32 version;
    char build_date[32];
    char build_time[32];
    u32 uptime_seconds;
    u32 process_count;
    u32 memory_total;
    u32 memory_free;
    u32 memory_used;
} mkrn_info_t;

/**
 * mkrn_main - Kernel entry point
 * @mb_info: Multiboot information structure
 * @magic: Bootloader magic number
 *
 * Return: void
 */
void mkrn_main(multiboot_info_t *mb_info, u32 magic);

/**
 * mkrn_panic - Trigger kernel panic
 * @message: Panic message
 *
 * Return: void
 */
void mkrn_panic(const char *message);

/**
 * mkrn_panic_ex - Trigger kernel panic with fault context (Week 2 10.jpg)
 * @addr: Faulting virtual/instruction address
 * @ring: Privilege ring (0, 3, etc.)
 * @err_code: Short fault/exception label (e.g. "Page Fault")
 * @message: Panic detail message
 *
 * Return: void
 */
void mkrn_panic_ex(u32 addr, u32 ring,
                   const char *err_code, const char *message);

/* ── Kernel runtime configuration (Week 2 13.jpg / 14.jpg) ── */
enum {
    M4K_KCFG_LOG_LEVEL = 1,
    M4K_KCFG_SCHED_MODE = 2,
    M4K_KCFG_PREEMPT_MODE = 3,
    M4K_KCFG_YAFS_COMPRESS = 4,
    M4K_KCFG_STRICT_WX = 5,
    M4K_KCFG_SYSCALL_RATELIMIT = 6,
    M4K_KCFG_CAP_AUDIT_LOG = 7,
    M4K_KCFG_KASAN_DETECT = 8,
    M4K_KCFG_DIRTY_RECT_MERGE = 9,
    M4K_KCFG_UPDATE_BRANCH = 10,
    M4K_KCFG_SNAP_CREATE = 11,
    M4K_KCFG_SNAP_RESTORE = 12,
    M4K_KCFG_SNAP_COUNT = 13
};

struct mkrn_kconfig {
    u32 log_level;         /* 0=INFO,1=ERROR,2=WARN,3=DEBUG,4=VERBOSE */
    u32 sched_mode;        /* 0=LNN,1=EEVDF,2=CFS,3=RT */
    u32 preempt_mode;      /* 0=None,1=Voluntary,2=Preempt */
    u32 yafs_compress;     /* 0=Lz4,1=Zstd,2=M-Compress */
    u32 strict_wx;         /* 0=off,1=on */
    u32 syscall_ratelimit; /* 0=off,1=on */
    u32 cap_audit_log;     /* 0=off,1=on */
    u32 kasan_detect;      /* 0=off,1=on */
    u32 dirty_rect_merge;  /* 0=off,1=on */
    u32 update_branch;     /* 0=main,1=ahead,2=lts */
};

const struct mkrn_kconfig *mkrn_kconfig_get(void);
int mkrn_kconfig_set(u32 key, u32 val);
int mkrn_kconfig_load(const char *path);

/**
 * mkrn_assert_failed - Handle assertion failure
 * @file: Source file name
 * @line: Line number
 * @expression: Failing expression
 *
 * Return: void
 */
void mkrn_assert_failed(const char *file, int line, const char *expression);

/**
 * mkrn_debug_dump - Dump kernel debug information
 *
 * Return: void
 */
void mkrn_debug_dump(void);

/**
 * mkrn_get_info - Get kernel information
 *
 * Return: Pointer to kernel info structure
 */
mkrn_info_t *mkrn_get_info(void);

/**
 * mkrn_sleep - Sleep for specified milliseconds
 * @milliseconds: Sleep duration in milliseconds
 *
 * Return: void
 */
void mkrn_sleep(u32 milliseconds);

/**
 * mkrn_busy_wait - Busy wait loop
 * @count: Iteration count
 *
 * Return: void
 */
void mkrn_busy_wait(u32 count);

/**
 * mkrn_alloc - Allocate kernel memory
 * @size: Allocation size in bytes
 *
 * Return: Pointer to allocated memory, NULL on failure
 */
void *mkrn_alloc(size_t size);

/**
 * mkrn_free - Free kernel memory
 * @ptr: Pointer to memory to free
 *
 * Return: void
 */
void mkrn_free(void *ptr);

/**
 * mkrn_strcpy - Copy string
 * @dest: Destination buffer
 * @src: Source string
 *
 * Return: void
 */
char *mkrn_strcpy(char *dest, const char *src);

/**
 * mkrn_strlen - Get string length
 * @str: Null-terminated string
 *
 * Return: Length of the string
 */
size_t mkrn_strlen(const char *str);

/**
 * mkrn_strcmp - Compare two strings
 * @str1: First string
 * @str2: Second string
 *
 * Return: 0 if equal, negative if str1 < str2, positive if str1 > str2
 */
int mkrn_strcmp(const char *str1, const char *str2);

/**
 * mkrn_memcpy - Copy memory block
 * @dest: Destination pointer
 * @src: Source pointer
 * @n: Number of bytes to copy
 *
 * Return: void
 */
void *mkrn_memcpy(void *dest, const void *src, size_t n);

/**
 * mkrn_memset - Set memory block to a value
 * @dest: Destination pointer
 * @value: Value to set
 * @n: Number of bytes to set
 *
 * Return: void
 */
void *mkrn_memset(void *dest, int value, size_t n);

#define M4K_ASSERT(expr) \
    do { \
        if (!(expr)) { \
            mkrn_assert_failed(__FILE__, __LINE__, #expr); \
        } \
    } while (0)

#define M4K_VERIFY_MAGIC(magic) \
    M4K_ASSERT((magic) == M4K_MAGIC)

#define M4K_VERSION_STRING \
    "Y4KU-" \
    M4K_STRINGIFY(M4K_VERSION_MAJOR) "." \
    M4K_STRINGIFY(M4K_VERSION_MINOR) "." \
    M4K_STRINGIFY(M4K_VERSION_PATCH) "-" \
    M4K_VERSION_TYPE

#define M4K_STRINGIFY(x) _M4K_STRINGIFY(x)
#define _M4K_STRINGIFY(x) #x

#define M4K_BUILD_TIME __TIME__
#define M4K_BUILD_DATE __DATE__

/* Error codes — negative values; absolute value identifies error (§2, §7) */
#define M4K_EPERM       0x4D000001
#define M4K_ENOENT      0x4D000002
#define M4K_EINTR       0x4D000003
#define M4K_EIO         0x4D000004
#define M4K_ENOMEM      0x4D000005
#define M4K_EACCES      0x4D000006
#define M4K_EFAULT      0x4D000007
#define M4K_EBUSY       0x4D000008
#define M4K_EEXIST      0x4D000009
#define M4K_ENODEV      0x4D00000A
#define M4K_ENOTDIR     0x4D00000B
#define M4K_EISDIR      0x4D00000C
#define M4K_EINVAL      0x4D00000D
#define M4K_ENFILE      0x4D00000E
#define M4K_EMFILE      0x4D00000F
#define M4K_ENOSPC      0x4D000010
#define M4K_ESPIPE      0x4D000011
#define M4K_EROFS       0x4D000012
#define M4K_ETIMEOUT    0x4D000013
#define M4K_ECHILD      0x4D000014
#define M4K_EAGAIN      0x4D000015
#define M4K_ESRCH       0x4D000015
#define M4K_EEXEC       0x4D000016
#define M4K_EMFILEPROC  0x4D000017
#define M4K_ERANGE      0x4D000018

#define M4K_LOG_DEBUG(msg) \
    do { \
        mkrn_console_write("[DEBUG] "); \
        mkrn_console_write(msg); \
        mkrn_console_write("\n"); \
    } while (0)

#define M4K_LOG_INFO(msg) \
    do { \
        mkrn_console_write("[INFO] "); \
        mkrn_console_write(msg); \
        mkrn_console_write("\n"); \
    } while (0)

#define M4K_LOG_WARN(msg) \
    do { \
        mkrn_console_write("[WARN] "); \
        mkrn_console_write(msg); \
        mkrn_console_write("\n"); \
    } while (0)

#define M4K_LOG_ERROR(msg) \
    do { \
        mkrn_console_write("[ERROR] "); \
        mkrn_console_write(msg); \
        mkrn_console_write("\n"); \
    } while (0)

#define M4K_PANIC(msg) \
    do { \
        mkrn_console_panic(msg); \
        while (1) { \
            M4K_CLI_HLT(); \
        } \
    } while (0)

#define M4K_MEMORY_PANIC(msg) \
    do { \
        mkrn_console_memory_error(msg); \
        while (1) { \
            M4K_CLI_HLT(); \
        } \
    } while (0)

#define M4K_SYSTEM_PANIC(msg) \
    do { \
        mkrn_console_system_error(msg); \
        while (1) { \
            M4K_CLI_HLT(); \
        } \
    } while (0)
