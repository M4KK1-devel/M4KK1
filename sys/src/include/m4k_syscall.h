/*
 * M4KK1 4P1 - m4k_syscall.h
 * Description: M4KK1 native system call numbers (int 0x4D ABI)
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 *
 * Syscall numbers MUST match docs/4P1/standard.md §4.7.2 and §6.12.
 */

#pragma once

#include <stdint.h>

/* ── Process Management (§4.7.2) ── */

#define M4K_SYS_EXIT        0x4D000001
#define M4K_SYS_SPAWN       0x4D000002
#define M4K_SYS_WAIT        0x4D000003
#define M4K_SYS_GETPID      0x4D000004
#define M4K_SYS_KILL        0x4D000005
#define M4K_SYS_GETPPID     0x4D000006
#define M4K_SYS_FORK_ST     0x4D000007
#define M4K_SYS_SETNS       0x4D000008

/* ── File I/O (unallocated range) ── */

#define M4K_SYS_READ        0x4D000009
#define M4K_SYS_WRITE       0x4D00000A
#define M4K_SYS_OPEN        0x4D00000B
#define M4K_SYS_CLOSE       0x4D00000C
#define M4K_SYS_EXEC        0x4D00000D
#define M4K_SYS_MMAP        0x4D00000E
#define M4K_SYS_MUNMAP      0x4D00000F
#define M4K_SYS_MEMINFO     0x4D000010
#define M4K_SYS_IOCTL       0x4D000011
#define M4K_SYS_FCNTL       0x4D000012
#define M4K_SYS_SELECT      0x4D000013
#define M4K_SYS_POLL        0x4D000014
#define M4K_SYS_EPOLL       0x4D000015
#define M4K_SYS_GETPROCS    0x4D000016

/* ── User & Identity Model (§6.12) ── */

#define M4K_SYS_GETUID      0x4D000020
#define M4K_SYS_GETEUID     0x4D000021
#define M4K_SYS_GETGID      0x4D000022
#define M4K_SYS_GETEGID     0x4D000023
#define M4K_SYS_SETUID      0x4D000024
#define M4K_SYS_SETGID      0x4D000025
#define M4K_SYS_GETGROUPS   0x4D000026
#define M4K_SYS_SETGROUPS   0x4D000027
#define M4K_SYS_CHMOD       0x4D000028
#define M4K_SYS_CHOWN       0x4D000029
#define M4K_SYS_ACCESS      0x4D00002A
#define M4K_SYS_BRK                   0x4D000040
#define M4K_SYS_REGISTER_SESSION      0x4D000041
#define M4K_SYS_GET_SESSION_LIST      0x4D000042
#define M4K_SYS_YIELD                 0x4D000043
/* Scheduling class (nice) and true process creation. */
#define M4K_SYS_SETPRIORITY           0x4D000044
#define M4K_SYS_GETPRIORITY           0x4D000045
/* Unlike M4K_SYS_SPAWN (which execs and replaces the caller), this
 * creates a second process and returns its pid. */
#define M4K_SYS_SPAWN_PROC            0x4D000046
/* Symlink pair.  YAFS has always stored link targets, but only the
 * built-in FHS table could write them; these two let user space create
 * and inspect a link the same way it does for a directory. */
#define M4K_SYS_SYMLINK               0x4D000047
#define M4K_SYS_READLINK              0x4D000048
#define M4K_SYS_SETRLIMIT   0x4D000030
#define M4K_SYS_GETRLIMIT   0x4D000031

/* ── Graphics (§6.12 continued) ── */

#define M4K_SYS_GET_FRAMEBUFFER_INFO  0x4D000050
#define M4K_SYS_DRAW_TEST_PATTERN     0x4D000051
#define M4K_SYS_GET_MOUSE_EVENT       0x4D000052
#define M4K_SYS_FLIP                  0x4D000053
#define M4K_SYS_GET_KEYBOARD_EVENT    0x4D000056
#define M4K_SYS_GFX_BLIT              0x4D000057
#define M4K_SYS_GFX_BLIT_STRIDE       0x4D00005F
#define M4K_SYS_FLIP_RECT             0x4D000058
#define M4K_SYS_UPDATE_CURSOR         0x4D000059
#define M4K_SYS_BEEP                  0x4D00005A
#define M4K_SYS_PLAY_PCM              0x4D00005E
#define M4K_SYS_SLEEP                 0x4D00005B
#define M4K_SYS_GET_MOUSE_POS         0x4D00005C
#define M4K_SYS_FILL_GRADIENT         0x4D00005D
/* Compositing primitives for the design-language layer: blend a
 * buffer over the back buffer with per-surface opacity and rounded
 * corners (materials), and blend a solid rounded rect (shadows). */
#define M4K_SYS_GFX_BLIT_ALPHA        0x4D000060
#define M4K_SYS_FILL_ALPHA            0x4D000061
/* Surface arena (passby / MMU): a cross-process pixel buffer lives in
 * a private 4 MiB slot of the arena, visible only to the address
 * spaces that attached it.  PBSTAT reports the passby counters. */
#define M4K_SYS_DISPLAY_ROUTE          0x4D00007E
#define M4K_DISPLAY_QUERY              0u
#define M4K_DISPLAY_DOCK               1u
#define M4K_DISPLAY_UNDOCK             2u
#define M4K_DISPLAY_PHONE_FRAME        3u
#define M4K_SYS_SURFACE_OWNER          0x4D00007D
#define M4K_SYS_SURFACE_ALLOC         0x4D000062
#define M4K_SYS_SURFACE_FREE           0x4D000063
#define M4K_SYS_SURFACE_ATTACH_ALL     0x4D000064
#define M4K_SYS_PBSTAT                 0x4D000065
/* Frosted glass: blur the CURRENT back-buffer content inside a rect.
 * Called by the compositor immediately before an alpha-blit, so a
 * translucent chrome layer samples a defocused backdrop instead of
 * leaking readable glyphs from the windows underneath. */
#define M4K_SYS_GFX_BACKDROP_BLUR      0x4D000066
/* Cross-application clipboard (M2): text + MIME metadata. */
#define M4K_SYS_CLIPBOARD_SET          0x4D000067
#define M4K_SYS_CLIPBOARD_GET          0x4D000068
#define M4K_SYS_CLIPBOARD_INFO         0x4D000069
/* System IPC Bus (#3): topics, notifications, media/Now Playing, Bypass. */
#define M4K_SYS_BUS_PUBLISH            0x4D000070
#define M4K_SYS_BUS_READ               0x4D000071
#define M4K_SYS_BUS_QUERY              0x4D000072
#define M4K_SYS_BUS_NOTIFY             0x4D000073
#define M4K_SYS_BUS_MEDIA              0x4D000074
#define M4K_SYS_BUS_BYPASS             0x4D000075
/* Hardware, Power & Audio (#4): ACPI/QEMU power, brightness, SB16 ctl/play. */
#define M4K_SYS_POWER                  0x4D000076
#define M4K_SYS_BRIGHTNESS             0x4D000077
#define M4K_SYS_AUDIO_CTL              0x4D000078
#define M4K_SYS_AUDIO_PLAY             0x4D000079
/* Compositor & Dev Hooks (#6): back-buffer readback & scaled live thumbnails. */
#define M4K_SYS_FB_READ                0x4D00007A
#define M4K_SYS_GFX_BLIT_SCALED        0x4D00007B
#define M4K_SYS_SYSCTL                 0x4D00007C

/* White-box counters of the passby pager (m4k_syscall_pbstat). */
struct m4k_pbstat {
    uint32_t switches, fast_switches, pte_writes;
    uint32_t faults, fills, segv, evicts, enomem, efaults, kernel_faults;
    uint32_t frames_live, frames_peak;
    uint32_t pool_free, pool_total;
    uint32_t as_count, surface_slots, surface_pages;
};

/* ── Process cloning flags ── */

#define M4K_CLONE_VM        0x00000100
#define M4K_CLONE_FS        0x00000200
#define M4K_CLONE_FILES     0x00000400
#define M4K_CLONE_SIGHAND   0x00000800
#define M4K_CLONE_THREAD    0x00010000

/* ── File flags ── */

#ifndef M4K_O_RDONLY
#define M4K_O_RDONLY        0x0001
#define M4K_O_WRONLY        0x0002
#define M4K_O_RDWR          0x0004
#define M4K_O_CREAT         0x0100
#define M4K_O_EXCL          0x0200
#define M4K_O_TRUNC         0x1000
#define M4K_O_APPEND        0x2000
#endif
#define M4K_O_NONBLOCK      0x4000

/* ── Memory protection flags (§3.4) ── */

#define M4K_PROT_NONE       0x00
#define M4K_PROT_READ       0x01
#define M4K_PROT_WRITE      0x02
#define M4K_PROT_EXEC       0x04

/* ── Memory mapping flags (§3.5) ── */

#define M4K_MAP_PRIVATE     0x01
#define M4K_MAP_SHARED      0x02
#define M4K_MAP_ANONYMOUS   0x04
#define M4K_MAP_FIXED       0x08
#define M4K_MAP_GROWSDOWN   0x10

/* ── Syscall wrappers ── */

long m4k_syscall0(long syscall_num);
long m4k_syscall1(long syscall_num, long arg1);
long m4k_syscall2(long syscall_num, long arg1, long arg2);
long m4k_syscall3(long syscall_num, long arg1, long arg2, long arg3);
long m4k_syscall4(long syscall_num, long arg1, long arg2, long arg3, long arg4);
long m4k_syscall5(long syscall_num, long arg1, long arg2, long arg3, long arg4, long arg5);
long m4k_syscall6(long syscall_num, long arg1, long arg2, long arg3, long arg4, long arg5, long arg6);

static inline long m4k_exit(int status) {
    return m4k_syscall1(M4K_SYS_EXIT, status);
}
static inline long m4k_read(int fd, void *buf, unsigned long count) {
    return m4k_syscall3(M4K_SYS_READ, fd, (long)buf, count);
}
static inline long m4k_write(int fd, const void *buf, unsigned long count) {
    return m4k_syscall3(M4K_SYS_WRITE, fd, (long)buf, count);
}
static inline int m4k_open(const char *pathname, int flags) {
    return m4k_syscall2(M4K_SYS_OPEN, (long)pathname, flags);
}
static inline long m4k_close(int fd) {
    return m4k_syscall1(M4K_SYS_CLOSE, fd);
}
static inline void *m4k_mmap(void *addr, unsigned long length, int prot, int flags, int fd, long offset) {
    return (void *)m4k_syscall6(M4K_SYS_MMAP, (long)addr, length, prot, flags, fd, offset);
}
static inline long m4k_munmap(void *addr, unsigned long length) {
    return m4k_syscall2(M4K_SYS_MUNMAP, (long)addr, length);
}

long m4k_clone(unsigned long flags, void *child_stack, void *ptid, void *ctid);
long m4k_fcntl(int fd, int cmd, long arg);
long m4k_ioctl(int fd, unsigned long request, void *arg);
long m4k_execve(const char *filename, char *const argv[], char *const envp[]);
