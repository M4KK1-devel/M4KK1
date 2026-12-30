/*
 * M4KK1 4P1 - m4sh.h
 * Description: Main header for M4KK1 shell
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#pragma once

/* Portable include guard alongside #pragma once.
 *
 * PCC (the self-hosting compiler that builds every userspace ELF) does
 * not implement #pragma once, so any translation unit that reached this
 * header through two different paths -- e.g. guiapp.h and libui.h --
 * got every struct and static inline redeclared.  The guard is what
 * actually protects those files. */
#ifndef M4SH_H_GUARD
#define M4SH_H_GUARD

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* Memory helpers (nostdlib - no libc available) */
static void *memcpy(void *d, const void *s, int n)
{
    char *cd = (char *)d;
    const char *cs = (const char *)s;
    for (int i = 0; i < n; i++)
        cd[i] = cs[i];
    return d;
}
static void *memset(void *d, int c, int n)
{
    char *cd = (char *)d;
    for (int i = 0; i < n; i++)
        cd[i] = c;
    return d;
}

/* String helpers */
static int musr_strlen(const char *s)
{
    int n = 0;
    while (*s++)
        n++;
    return n;
}
static void musr_strcpy(char *d, const char *s)
{
    while ((*d++ = *s++))
        ;
}
static void musr_strncpy(char *d, const char *s, size_t n)
{
    size_t i;
    for (i = 0; i < n && s[i]; i++)
        d[i] = s[i];
    if (i < n)
        d[i] = '\0';
    else if (n > 0)
        d[n - 1] = '\0';
}
static int musr_strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}
static void musr_strcat(char *d, const char *s)
{
    d += musr_strlen(d);
    while ((*d++ = *s++))
        ;
}
static void musr_strncat(char *d, const char *s, size_t n)
{
    size_t dlen = musr_strlen(d);
    size_t i;
    for (i = 0; i < n && s[i]; i++)
        d[dlen + i] = s[i];
    d[dlen + i] = '\0';
}
static int musr_strncmp(const char *a, const char *b, int n)
{
    for (int i = 0; i < n; i++) {
        if (a[i] != b[i]) return (unsigned char)a[i] - (unsigned char)b[i];
        if (a[i] == '\0') return 0;
    }
    return 0;
}
static int musr_strpref(const char *s, const char *p)
{
    while (*p)
        if (*s++ != *p++)
            return 0;
    return 1;
}
static int musr_strchr(const char *s, int c)
{
    while (*s) {
        if (*s == c)
            return 1;
        s++;
    }
    return 0;
}

/* Syscall numbers */
#define S_OPEN      0x05
#define S_CLOSE     0x06
#define S_READ      0x03
#define S_WRITE     0x04
#define S_GETDENTS  0x47
#define S_GETCWD    0x10
#define S_CHDIR     0x11
#define S_MKDIR     0x12
#define S_RMDIR     0x13
#define S_UNLINK    0x15
#define S_RENAME    0x16
#define S_PIPE      0x28
#define S_DUP2      0x2A
#define S_GETPID    0x09
#define S_TIME      0x1E
#define S_SETTIME   0x5D
#define S_UPTIME    0x8C
#define S_RTCREAD   0x8D
#define S_RTCWRITE  0x8E
#define S_TIMERLIST 0x8F
#define S_NETINFO   0x90
#define S_PING      0x91
#define S_TCPCONN   0x92
#define S_TCPSEND   0x93
#define S_TCPRECV   0x94
#define S_TCPCLOSE  0x95
#define S_DNSRESOLVE 0x96
#define S_SOCKET    0x30
#define S_BIND      0x31
#define S_LISTEN    0x32
#define S_ACCEPT    0x33
#define S_CONNECT   0x34
#define S_SEND      0x35
#define S_RECV      0x36
#define S_SENDTO    0x37
#define S_RECVFROM  0x38
#define S_SHUTDOWN  0x39
#define S_BRK       0x0B
#define S_UNAME     0x73
#define S_SYSINFO   0x84
#define S_DL_LOAD   0x80
#define S_DL_UNLOAD 0x81
#define S_DL_SYM    0x82
#define S_DL_ERROR  0x83
#define S_GETPROCS  0x85
#define S_STATFS    0x86
#define S_MOUNT     0x87
#define S_UMOUNT    0x88
#define S_MOUNTINFO 0x89
#define S_EXIT      0x01
#define S_FORK      0x02
#define S_WAITPID   0x07
#define S_GETPPID   0x0A
#define S_KILL      0x64
#define S_GETUID    0x20
#define S_GETGID    0x21
#define S_SETUID    0x22
#define S_SETGID    0x23
#define S_GETEUID   0x24
#define S_GETEGID   0x25
#define S_CHMOD     0x1B
#define S_CHOWN     0x1C
#define O_RDONLY    0x00000001
#define O_CREAT     0x00000100
#define O_WRONLY    0x00000002
#define O_TRUNC     0x00001000
#define DIRENT_NAME_MAX 256

struct dirent {
    uint64_t inode;
    uint32_t type;
    char name[DIRENT_NAME_MAX];
    uint64_t size;
};
struct sysinfo {
    uint32_t total_ram, free_ram, used_ram, process_count;
    uint32_t timer_waiters;
};
#define PROCBUF_MAX 64
struct procinfo {
    uint32_t pid, ppid, state, mem_kb;
    char name[32];
};
struct statfs {
    uint32_t block_size;
    uint32_t total_blocks;
    uint32_t free_blocks;
    uint32_t used_blocks;
};

#define MOUNT_MAX 16
struct mount_entry {
    char source[128];
    char target[128];
    char fstype[32];
    int mounted;
};

#define UTSNAME_LEN 65
struct utsname {
    char sysname[UTSNAME_LEN];
    char nodename[UTSNAME_LEN];
    char release[UTSNAME_LEN];
    char version[UTSNAME_LEN];
    char machine[UTSNAME_LEN];
};

/* Syscall wrappers */
static inline uint32_t musr_sc0(uint32_t n)
{
    uint32_t r;
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(n) : "memory");
    return r;
}
static inline uint32_t musr_sc1(uint32_t n, uint32_t a)
{
    uint32_t r;
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a) : "memory");
    return r;
}
static inline uint32_t musr_sc2(uint32_t n, uint32_t a, uint32_t b)
{
    uint32_t r;
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b)
                     : "memory");
    return r;
}
static inline uint32_t musr_sc3(uint32_t n, uint32_t a, uint32_t b,
                                uint32_t c)
{
    uint32_t r;
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c)
                     : "memory");
    return r;
}
static inline uint32_t musr_sc4(uint32_t n, uint32_t a, uint32_t b,
                                uint32_t c, uint32_t d)
{
    uint32_t r;
    __asm__ volatile("int $0x80" : "=a"(r)
                     : "a"(n), "b"(a), "c"(b), "d"(c), "S"(d)
                     : "memory");
    return r;
}
static inline uint32_t musr_sc5(uint32_t n, uint32_t a, uint32_t b,
                                uint32_t c, uint32_t d, uint32_t e)
{
    uint32_t r;
    __asm__ volatile("int $0x80" : "=a"(r)
                     : "a"(n), "b"(a), "c"(b), "d"(c), "S"(d), "D"(e)
                     : "memory");
    return r;
}

static inline uint32_t musr_sc_dns_resolve(const char *host, uint32_t timeout_ms)
{
    return musr_sc2(S_DNSRESOLVE, (uint32_t)host, timeout_ms);
}
static inline int musr_sc_socket(int domain, int type, int proto)
{
    return (int)musr_sc3(S_SOCKET, (uint32_t)domain, (uint32_t)type,
                         (uint32_t)proto);
}
static inline int musr_sc_bind(int fd, const void *addr, uint32_t addrlen)
{
    return (int)musr_sc3(S_BIND, (uint32_t)fd, (uint32_t)addr, addrlen);
}
static inline int musr_sc_listen(int fd, int backlog)
{
    return (int)musr_sc2(S_LISTEN, (uint32_t)fd, (uint32_t)backlog);
}
static inline int musr_sc_accept(int fd, void *addr, uint32_t *addrlen)
{
    return (int)musr_sc3(S_ACCEPT, (uint32_t)fd, (uint32_t)addr,
                         (uint32_t)addrlen);
}
static inline int musr_sc_connect(int fd, const void *addr, uint32_t addrlen)
{
    return (int)musr_sc3(S_CONNECT, (uint32_t)fd, (uint32_t)addr, addrlen);
}
static inline int musr_sc_send(int fd, const void *buf, uint32_t len, uint32_t flags)
{
    return (int)musr_sc4(S_SEND, (uint32_t)fd, (uint32_t)buf, len, flags);
}
static inline int musr_sc_recv(int fd, void *buf, uint32_t len, uint32_t flags)
{
    return (int)musr_sc4(S_RECV, (uint32_t)fd, (uint32_t)buf, len, flags);
}
static inline int musr_sc_sendto(int fd, const void *buf, uint32_t len,
                                 uint32_t flags, const void *dest)
{
    return (int)musr_sc5(S_SENDTO, (uint32_t)fd, (uint32_t)buf, len, flags,
                         (uint32_t)dest);
}
static inline int musr_sc_recvfrom(int fd, void *buf, uint32_t len,
                                   uint32_t flags, void *src)
{
    return (int)musr_sc5(S_RECVFROM, (uint32_t)fd, (uint32_t)buf, len, flags,
                         (uint32_t)src);
}
static inline int musr_sc_shutdown(int fd, int how)
{
    return (int)musr_sc2(S_SHUTDOWN, (uint32_t)fd, (uint32_t)how);
}
static inline void *musr_dl_load(const char *path)
{
    uint32_t r = musr_sc1(S_DL_LOAD, (uint32_t)path);
    return (r == 0xFFFFFFFFu) ? (void *)0 : (void *)r;
}
static inline int musr_dl_unload(void *handle)
{
    return (int)musr_sc1(S_DL_UNLOAD, (uint32_t)handle);
}
static inline void *musr_dl_sym(const char *name)
{
    uint32_t r = musr_sc1(S_DL_SYM, (uint32_t)name);
    return (r == 0xFFFFFFFFu) ? (void *)0 : (void *)r;
}
static inline int musr_dl_error(char *buf, uint32_t size)
{
    return (int)musr_sc2(S_DL_ERROR, (uint32_t)buf, size);
}

static int musr_sc_open(const char *p, int f)
{
    return (int)musr_sc2(S_OPEN, (uint32_t)p, (uint32_t)f);
}
static int musr_sc_close(int f)
{
    return (int)musr_sc1(S_CLOSE, (uint32_t)f);
}
static int musr_sc_read(int f, void *b, int c)
{
    return (int)musr_sc3(S_READ, (uint32_t)f, (uint32_t)b, (uint32_t)c);
}
static int musr_sc_write(int f, const void *b, int c)
{
    return (int)musr_sc3(S_WRITE, (uint32_t)f, (uint32_t)b, (uint32_t)c);
}
static int musr_sc_getdents(int f, struct dirent *b, int c)
{
    return (int)musr_sc3(S_GETDENTS, (uint32_t)f, (uint32_t)b, (uint32_t)c);
}
static int musr_sc_getcwd(char *b, int s)
{
    return (int)musr_sc2(S_GETCWD, (uint32_t)b, (uint32_t)s);
}
static int musr_sc_chdir(const char *p)
{
    return (int)musr_sc1(S_CHDIR, (uint32_t)p);
}
static int musr_sc_mkdir(const char *p)
{
    return (int)musr_sc1(S_MKDIR, (uint32_t)p);
}
static int musr_sc_unlink(const char *p)
{
    return (int)musr_sc1(S_UNLINK, (uint32_t)p);
}
static int musr_sc_rmdir(const char *p)
{
    return (int)musr_sc1(S_RMDIR, (uint32_t)p);
}
static int musr_sc_rename(const char *o, const char *n)
{
    return (int)musr_sc2(S_RENAME, (uint32_t)o, (uint32_t)n);
}
static int musr_sc_pipe(int *f)
{
    return (int)musr_sc1(S_PIPE, (uint32_t)f);
}
static int musr_sc_dup2(int o, int n)
{
    return (int)musr_sc2(S_DUP2, (uint32_t)o, (uint32_t)n);
}
static int musr_sc_uname(struct utsname *u)
{
    return (int)musr_sc1(S_UNAME, (uint32_t)u);
}
static int musr_sc_getpid(void)
{
    return (int)musr_sc0(S_GETPID);
}
static int musr_sc_getppid(void)
{
    return (int)musr_sc0(S_GETPPID);
}
static int musr_sc_fork(void)
{
    return (int)musr_sc0(S_FORK);
}
static int musr_sc_waitpid(int pid, int *status, int opts)
{
    return (int)musr_sc3(S_WAITPID, (uint32_t)pid,
                         (uint32_t)status, (uint32_t)opts);
}
static int musr_sc_kill(int pid, int sig)
{
    return (int)musr_sc2(S_KILL, (uint32_t)pid, (uint32_t)sig);
}
static uint32_t musr_sc_getuid(void)
{
    return musr_sc0(S_GETUID);
}
static uint32_t musr_sc_geteuid(void)
{
    return musr_sc0(S_GETEUID);
}
static int musr_sc_setuid(uint32_t uid)
{
    return (int)musr_sc1(S_SETUID, uid);
}
static uint32_t musr_sc_getgid(void)
{
    return musr_sc0(S_GETGID);
}
static uint32_t musr_sc_getegid(void)
{
    return musr_sc0(S_GETEGID);
}
static int musr_sc_setgid(uint32_t gid)
{
    return (int)musr_sc1(S_SETGID, gid);
}
#define S_GETGROUPS 0x8A
static int musr_sc_getgroups(int size, uint32_t *list)
{
    return (int)musr_sc2(S_GETGROUPS, (uint32_t)size, (uint32_t)list);
}
static int musr_sc_time(void)
{
    return (int)musr_sc0(S_TIME);
}
static int musr_sc_settime(uint32_t epoch)
{
    return (int)musr_sc1(S_SETTIME, epoch);
}
static uint32_t musr_sc_uptime(void)
{
    return musr_sc0(S_UPTIME);
}
static int musr_sc_rtcread(uint32_t *buf)
{
    return (int)musr_sc1(S_RTCREAD, (uint32_t)buf);
}
static int musr_sc_rtcwrite(uint32_t *buf)
{
    return (int)musr_sc1(S_RTCWRITE, (uint32_t)buf);
}
static uint32_t musr_sc_timerlist(void)
{
    return musr_sc0(S_TIMERLIST);
}
static int musr_sc_sysinfo(struct sysinfo *i)
{
    return (int)musr_sc1(S_SYSINFO, (uint32_t)i);
}
static int musr_sc_getprocs(struct procinfo *b, int m)
{
    return (int)musr_sc2(S_GETPROCS, (uint32_t)b, (uint32_t)m);
}
static int musr_sc_statfs(struct statfs *s)
{
    return (int)musr_sc1(S_STATFS, (uint32_t)s);
}
static int musr_sc_mount(const char *src, const char *tgt, const char *fst)
{
    return (int)musr_sc3(S_MOUNT, (uint32_t)src, (uint32_t)tgt,
                         (uint32_t)fst);
}
static int musr_sc_umount(const char *tgt)
{
    return (int)musr_sc1(S_UMOUNT, (uint32_t)tgt);
}
static int musr_sc_mountinfo(void *buf, int max)
{
    return (int)musr_sc2(S_MOUNTINFO, (uint32_t)buf, (uint32_t)max);
}

/* ── musr_* library aliases (§5.1) ── */

static int musr_atoi(const char *s)
{
    int v = 0, sign = 1;
    while (*s == ' ') s++;
    if (*s == '-') { sign = -1; s++; }
    else if (*s == '+') s++;
    while (*s >= '0' && *s <= '9')
        v = v * 10 + (*s++ - '0');
    return v * sign;
}
#define musr_printf out_puts
#define musr_getchar ser_getc
#define musr_putchar ser_putc
#define musr_memcpy memcpy

/* ── m4k_* ABI wrappers (§4.7, §6.12) — native int 0x4D ABI ── */

static inline uint32_t m4k_sc0(uint32_t n)
{
    uint32_t r;
    __asm__ volatile("int $0x4D" : "=a"(r) : "a"(n) : "memory");
    return r;
}
static inline uint32_t m4k_sc1(uint32_t n, uint32_t a)
{
    uint32_t r;
    __asm__ volatile("int $0x4D" : "=a"(r) : "a"(n), "b"(a) : "memory");
    return r;
}
static inline uint32_t m4k_sc2(uint32_t n, uint32_t a, uint32_t b)
{
    uint32_t r;
    __asm__ volatile("int $0x4D" : "=a"(r) : "a"(n), "b"(a), "c"(b) : "memory");
    return r;
}
static inline uint32_t m4k_sc3(uint32_t n, uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t r;
    __asm__ volatile("int $0x4D" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c) : "memory");
    return r;
}
static inline uint32_t m4k_sc4(uint32_t n, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    uint32_t r;
    __asm__ volatile("int $0x4D" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c), "S"(d) : "memory");
    return r;
}

static inline uint32_t m4k_sc5(uint32_t n, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    uint32_t r;
    __asm__ volatile("int $0x4D" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c), "S"(d), "D"(e) : "memory");
    return r;
}

/* ── struct m4k_rlimit (needed by m4k_setrlimit/m4k_getrlimit) ── */

struct m4k_rlimit {
    uint64_t rlim_cur;
    uint64_t rlim_max;
};

#define M4K_RLIMIT_CPU        0
#define M4K_RLIMIT_DATA       1
#define M4K_RLIMIT_STACK      2
#define M4K_RLIMIT_NPROC      3
#define M4K_RLIMIT_NOFILE     4
#define M4K_RLIMIT_MEMLOCK    5
#define M4K_RLIMIT_NLIMITS    6

#define M4K_RLIM_INFINITY    (~0ULL)

/* ── M4KK1 native syscall numbers (§4.7.2, §6.12) ── */

#define M4K_SYS_EXIT        0x4D000001
#define M4K_SYS_SPAWN       0x4D000002
#define M4K_SYS_WAIT        0x4D000003
#define M4K_SYS_GETPID      0x4D000004
#define M4K_SYS_KILL        0x4D000005
#define M4K_SYS_GETPPID     0x4D000006
#define M4K_SYS_FORK_ST     0x4D000007
#define M4K_SYS_SETNS       0x4D000008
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
#define M4K_SYS_SETRLIMIT   0x4D000030
#define M4K_SYS_GETRLIMIT   0x4D000031
#define M4K_SYS_BRK         0x4D000040
#define M4K_SYS_REGISTER_SESSION   0x4D000041
#define M4K_SYS_GET_SESSION_LIST   0x4D000042
#define M4K_SYS_YIELD      0x4D000043
#define M4K_SYS_SETPRIORITY 0x4D000044
#define M4K_SYS_GETPRIORITY 0x4D000045
#define M4K_SYS_SPAWN_PROC 0x4D000046
#define M4K_SYS_MMAP        0x4D00000E
#define M4K_SYS_MUNMAP      0x4D00000F
#define M4K_SYS_MEMINFO     0x4D000010

static inline int m4k_getpid(void)    { return (int)m4k_sc0(M4K_SYS_GETPID); }
static inline int m4k_yield(void)     { return (int)m4k_sc0(M4K_SYS_YIELD); }
static inline int m4k_getppid(void)   { return (int)m4k_sc0(M4K_SYS_GETPPID); }
static inline int m4k_exit(uint32_t status) { return (int)m4k_sc1(M4K_SYS_EXIT, status); }
static inline int m4k_getuid(void)    { return (int)m4k_sc0(M4K_SYS_GETUID); }
static inline int m4k_geteuid(void)   { return (int)m4k_sc0(M4K_SYS_GETEUID); }
static inline int m4k_getgid(void)    { return (int)m4k_sc0(M4K_SYS_GETGID); }
static inline int m4k_getegid(void)   { return (int)m4k_sc0(M4K_SYS_GETEGID); }
static inline int m4k_setuid(uint32_t u) { return (int)m4k_sc1(M4K_SYS_SETUID, u); }
static inline int m4k_setgid(uint32_t g) { return (int)m4k_sc1(M4K_SYS_SETGID, g); }
static inline int m4k_getgroups(int s, uint32_t *l) { return (int)m4k_sc2(M4K_SYS_GETGROUPS, (uint32_t)s, (uint32_t)l); }
static inline int m4k_setgroups(int s, uint32_t *l) { return (int)m4k_sc2(M4K_SYS_SETGROUPS, (uint32_t)s, (uint32_t)l); }
static inline int m4k_chmod(const char *p, int m) { return (int)m4k_sc2(M4K_SYS_CHMOD, (uint32_t)p, (uint32_t)m); }
static inline int m4k_chown(const char *p, uint32_t u, uint32_t g) { return (int)m4k_sc3(M4K_SYS_CHOWN, (uint32_t)p, u, g); }
static inline int m4k_access(const char *p, int m) { return (int)m4k_sc2(M4K_SYS_ACCESS, (uint32_t)p, (uint32_t)m); }
#define M4K_SYS_SYMLINK     0x4D000047
#define M4K_SYS_READLINK    0x4D000048
static inline int m4k_symlink(const char *t, const char *p) { return (int)m4k_sc2(M4K_SYS_SYMLINK, (uint32_t)p, (uint32_t)t); }
static inline int m4k_readlink(const char *p, char *b, int s) { return (int)m4k_sc3(M4K_SYS_READLINK, (uint32_t)p, (uint32_t)b, (uint32_t)s); }
static inline int m4k_kill(int pid, int s) { return (int)m4k_sc2(M4K_SYS_KILL, (uint32_t)pid, (uint32_t)s); }
static inline int m4k_waitpid(int p, int *s, int o) { return (int)m4k_sc3(M4K_SYS_WAIT, (uint32_t)p, (uint32_t)s, (uint32_t)o); }
static inline int m4k_spawn(const char *path, uint32_t flags) { return (int)m4k_sc1(M4K_SYS_SPAWN, (uint32_t)path); }
/* Create a second process; returns its pid (does NOT replace the caller). */
static inline int m4k_spawn_proc(const char *path) { return (int)m4k_sc1(M4K_SYS_SPAWN_PROC, (uint32_t)path); }
static inline int m4k_brk(uint32_t addr) { return (int)m4k_sc1(M4K_SYS_BRK, addr); }
static inline int m4k_setpriority(int pid, int prio) { return (int)m4k_sc2(M4K_SYS_SETPRIORITY, (uint32_t)pid, (uint32_t)prio); }
static inline int m4k_getpriority(int pid) { return (int)m4k_sc1(M4K_SYS_GETPRIORITY, (uint32_t)pid); }
static inline int m4k_setns(const char *p, const char *t, uint32_t f) { return (int)m4k_sc3(M4K_SYS_SETNS, (uint32_t)p, (uint32_t)t, f); }
static inline int m4k_get_memory_usage(uint32_t *t, uint32_t *u, uint32_t *f) { return (int)m4k_sc3(M4K_SYS_MEMINFO, (uint32_t)t, (uint32_t)u, (uint32_t)f); }
static inline int m4k_setrlimit(int r, const struct m4k_rlimit *l) { return (int)m4k_sc2(M4K_SYS_SETRLIMIT, (uint32_t)r, (uint32_t)l); }
static inline int m4k_getrlimit(int r, struct m4k_rlimit *l) { return (int)m4k_sc2(M4K_SYS_GETRLIMIT, (uint32_t)r, (uint32_t)l); }

/* ── Framebuffer / video ── */
#define M4K_SYS_GET_FRAMEBUFFER_INFO 0x4D000050
#define M4K_SYS_DRAW_TEST_PATTERN    0x4D000051
#define M4K_SYS_GET_MOUSE_EVENT      0x4D000052
#define M4K_SYS_FLIP                 0x4D000053
#define M4K_SYS_DRAW_RECT            0x4D000054
#define M4K_SYS_DRAW_TEXT            0x4D000055
#define M4K_SYS_GET_KEYBOARD_EVENT   0x4D000056
#define M4K_SYS_GFX_BLIT             0x4D000057
#define M4K_SYS_GFX_BLIT_STRIDE      0x4D00005F
#define M4K_SYS_FLIP_RECT            0x4D000058
#define M4K_SYS_UPDATE_CURSOR        0x4D000059
#define M4K_SYS_BEEP                  0x4D00005A
#define M4K_SYS_PLAY_PCM              0x4D00005E
#define M4K_SYS_SLEEP                 0x4D00005B
#define M4K_SYS_GET_MOUSE_POS         0x4D00005C
#define M4K_SYS_FILL_GRADIENT         0x4D00005D
/* Materials: blend into the back buffer with opacity + rounded
 * corners (0x4D000060) and a solid rounded rect for shadows
 * (0x4D000061).  Numbers must match sys/src/include/m4k_syscall.h. */
#define M4K_SYS_GFX_BLIT_ALPHA        0x4D000060
#define M4K_SYS_FILL_ALPHA            0x4D000061
/* Surface arena (passby / MMU): a pixel buffer in a private 4 MiB
 * arena slot, readable by the compositor and nobody else. */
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
/* Frosted glass: defocus the back buffer inside a rect before an
 * alpha-blit.  arg5 = radius (1..8); 0 is a no-op. */
#define M4K_SYS_GFX_BACKDROP_BLUR      0x4D000066
struct m4k_pbstat {
    uint32_t switches, fast_switches, pte_writes;
    uint32_t faults, fills, segv, evicts, enomem, efaults, kernel_faults;
    uint32_t frames_live, frames_peak;
    uint32_t pool_free, pool_total;
    uint32_t as_count, surface_slots, surface_pages;
};
/* Allocate a surface pixel buffer (bytes), 0 on failure. */
static inline uint32_t m4k_surface_alloc(uint32_t bytes) { return m4k_sc1(M4K_SYS_SURFACE_ALLOC, bytes); }
/** Select the external scanout or refresh the built-in phone panel. */
static inline int m4k_display_route(uint32_t op, uint32_t *phone) {
	return (int)m4k_sc2(M4K_SYS_DISPLAY_ROUTE, op, (uint32_t)phone);
}
static inline int m4k_surface_owner(uint32_t va) { return (int)m4k_sc1(M4K_SYS_SURFACE_OWNER, va); }
static inline int m4k_surface_free(uint32_t va) { return (int)m4k_sc1(M4K_SYS_SURFACE_FREE, va); }
/* Compositor / window manager: see every live surface slot. */
static inline int m4k_surface_attach_all(void) { return (int)m4k_sc0(M4K_SYS_SURFACE_ATTACH_ALL); }
static inline int m4k_pbstat(struct m4k_pbstat *st) { return (int)m4k_sc1(M4K_SYS_PBSTAT, (uint32_t)st); }
struct m4k_framebuffer_info {
    uint32_t phys_addr;
    uint32_t width;
    uint32_t height;
    uint32_t bpp;
    uint32_t pitch;
};
struct m4k_mouse_event {
    int16_t dx;
    int16_t dy;
    uint8_t buttons;
    uint8_t dz;    /* wheel: +1 down notch, -1 up notch (int8) */
};

struct m4k_keyboard_event {
    uint8_t ascii_char;
    uint8_t keycode;
    uint8_t modifiers;
    uint8_t reserved;
};

/* Keyboard modifier bits returned in m4k_keyboard_event.modifiers
 * (mirrors the kernel's KEYBOARD_MOD_* low byte). */
#define M4K_MOD_SHIFT  0x01
#define M4K_MOD_CTRL   0x02
#define M4K_MOD_ALT    0x04
#define M4K_MOD_SUPER  0x08

static inline int m4k_get_framebuffer_info(struct m4k_framebuffer_info *fb) {
    return (int)m4k_sc1(M4K_SYS_GET_FRAMEBUFFER_INFO, (uint32_t)fb);
}
static inline int m4k_draw_test_pattern(void) {
    return (int)m4k_sc0(M4K_SYS_DRAW_TEST_PATTERN);
}
static inline int m4k_get_mouse_event(struct m4k_mouse_event *ev) {
    return (int)m4k_sc1(M4K_SYS_GET_MOUSE_EVENT, (uint32_t)ev);
}
static inline int m4k_flip(void) {
    return (int)m4k_sc0(M4K_SYS_FLIP);
}
static inline int m4k_flip_rect(int x, int y, int w, int h) {
    return (int)m4k_sc4(M4K_SYS_FLIP_RECT, (uint32_t)x, (uint32_t)y,
                        (uint32_t)w, (uint32_t)h);
}
static inline int m4k_update_cursor(void) {
    return (int)m4k_sc0(M4K_SYS_UPDATE_CURSOR);
}
static inline int m4k_beep(uint32_t hz, uint32_t ms) {
    return (int)m4k_sc2(M4K_SYS_BEEP, hz, ms);
}
/* Play raw 8-bit unsigned mono PCM at 22050 Hz (SB16 single-cycle
 * DMA).  len must be <= 0x8000; the caller chunks longer files. */
static inline int m4k_play_pcm(const void *buf, uint32_t len) {
    return (int)m4k_sc2(M4K_SYS_PLAY_PCM, (uint32_t)buf, len);
}
static inline int m4k_sleep(uint32_t ms) {
    return (int)m4k_sc1(M4K_SYS_SLEEP, ms);
}
static inline int m4k_draw_rect(int x, int y, int w, int h, uint32_t color) {
    return (int)m4k_sc5(M4K_SYS_DRAW_RECT, (uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h, color);
}
static inline int m4k_draw_text(int x, int y, const char *str, uint32_t fg, uint32_t bg) {
    return (int)m4k_sc5(M4K_SYS_DRAW_TEXT, (uint32_t)x, (uint32_t)y, (uint32_t)str, fg, bg);
}
static inline int m4k_get_keyboard_event(struct m4k_keyboard_event *ev) {
    return (int)m4k_sc1(M4K_SYS_GET_KEYBOARD_EVENT, (uint32_t)ev);
}
/* Absolute cursor position as the kernel mouse driver sees it
 * (2x ballistics + screen clamp) — identical to the visible cursor. */
static inline int m4k_get_mouse_pos(int32_t *x, int32_t *y) {
    int32_t pos[2];
    int r = (int)m4k_sc1(M4K_SYS_GET_MOUSE_POS, (uint32_t)pos);
    if (x) *x = pos[0];
    if (y) *y = pos[1];
    return r;
}
static inline int m4k_gfx_blit(int x, int y, int w, int h, const void *src) {
    return (int)m4k_sc5(M4K_SYS_GFX_BLIT, (uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h, (uint32_t)src);
}
/* Blit with an explicit source row stride (pixels) — for client
 * buffers wider than the visible surface (terminal 800-px stride
 * serving both 680-px normal and 800-px maximized geometries).
 * stride 0 or <w falls back to stride==w inside the kernel. */
static inline int m4k_gfx_blit_stride(int x, int y, int w, int h,
                                      const void *src, uint32_t stride) {
    struct m4k_blit_stride_params_packed {
        const void *src;
        uint32_t stride;
    } p;
    p.src = src;
    p.stride = stride;
    return (int)m4k_sc5(M4K_SYS_GFX_BLIT_STRIDE, (uint32_t)x, (uint32_t)y,
                        (uint32_t)w, (uint32_t)h, (uint32_t)&p);
}
/* Compositing with materials.
 *
 * m4k_gfx_blit_alpha blends `src` over what is already on screen
 * (opacity 0..255) and clips it to a rounded rectangle of `radius`
 * pixels (0 = square).  This is what makes translucent chrome honest:
 * the surface sees the real backdrop — wallpaper or the window it
 * overlaps — instead of a colour pre-blended against a guess.
 *
 * m4k_gfx_fill_alpha blends a solid rounded rect, used for window
 * drop shadows. */
struct m4k_blit_alpha_params_packed {
    const void *src;
    uint32_t stride;
    uint32_t opacity;
    uint32_t radius;
    uint32_t full_w, full_h;   /* 0 = same as w/h */
    uint32_t off_x, off_y;     /* sub-rect offset inside the full rect */
};
static inline int m4k_gfx_blit_alpha(int x, int y, int w, int h,
                                     const void *src, uint32_t stride,
                                     uint32_t opacity, uint32_t radius) {
    struct m4k_blit_alpha_params_packed p;
    p.src = src;
    p.stride = stride ? stride : (uint32_t)w;
    p.opacity = opacity;
    p.radius = radius;
    p.full_w = (uint32_t)w;
    p.full_h = (uint32_t)h;
    p.off_x = 0;
    p.off_y = 0;
    return (int)m4k_sc5(M4K_SYS_GFX_BLIT_ALPHA, (uint32_t)x, (uint32_t)y,
                        (uint32_t)w, (uint32_t)h, (uint32_t)&p);
}
/* Sub-rectangle variant: blend only the (w,h) block at (off_x,off_y)
 * inside a rounded rect of full_w x full_h.  Copland's damage path
 * needs this — compositing the intersection is what keeps a
 * translucent layer from being blended twice at damage seams. */
static inline int m4k_gfx_blit_alpha_sub(int x, int y, int w, int h,
                                         const void *src, uint32_t stride,
                                         uint32_t opacity, uint32_t radius,
                                         uint32_t full_w, uint32_t full_h,
                                         uint32_t off_x, uint32_t off_y) {
    struct m4k_blit_alpha_params_packed p;
    p.src = src;
    p.stride = stride ? stride : (uint32_t)w;
    p.opacity = opacity;
    p.radius = radius;
    p.full_w = full_w;
    p.full_h = full_h;
    p.off_x = off_x;
    p.off_y = off_y;
    return (int)m4k_sc5(M4K_SYS_GFX_BLIT_ALPHA, (uint32_t)x, (uint32_t)y,
                        (uint32_t)w, (uint32_t)h, (uint32_t)&p);
}
struct m4k_fill_alpha_params_packed {
    uint32_t color;
    uint32_t opacity;
    uint32_t radius;
};
static inline int m4k_gfx_fill_alpha(int x, int y, int w, int h,
                                     uint32_t color, uint32_t opacity,
                                     uint32_t radius) {
    struct m4k_fill_alpha_params_packed p;
    p.color = color;
    p.opacity = opacity;
    p.radius = radius;
    return (int)m4k_sc5(M4K_SYS_FILL_ALPHA, (uint32_t)x, (uint32_t)y,
                        (uint32_t)w, (uint32_t)h, (uint32_t)&p);
}
/* Kernel-side vertical gradient fill: one syscall replaces the
 * per-scanline m4k_draw_rect loop (which paid a syscall + scheduler
 * yield per row).  Colors span the full screen height (top at y=0,
 * bottom at height-1) regardless of the clip rect, matching the old
 * gui_draw_gradient / copland_wallpaper_rect math. */
/* Frosted-glass backdrop blur.  The kernel clamps each call to 64
 * rows; taller chrome (a long menu) is processed in sequential chunks
 * so every row is blurred exactly once (no double-blurred seams). */
static inline int m4k_gfx_backdrop_blur(int x, int y, int w, int h,
                                        uint32_t radius)
{
    int done = 0;

    if (w <= 0 || h <= 0 || radius == 0)
        return 0;
    while (done < h) {
        int chunk = h - done;
        if (chunk > 64) chunk = 64;
        m4k_sc5(M4K_SYS_GFX_BACKDROP_BLUR, (uint32_t)x,
                (uint32_t)(y + done), (uint32_t)w, (uint32_t)chunk,
                radius);
        done += chunk;
    }
    return 0;
}
static inline int m4k_fill_gradient(int x, int y, int w, int h,
                                    uint32_t top, uint32_t bottom) {
    uint32_t params[2];
    params[0] = top;
    params[1] = bottom;
    return (int)m4k_sc5(M4K_SYS_FILL_GRADIENT, (uint32_t)x, (uint32_t)y,
                        (uint32_t)w, (uint32_t)h, (uint32_t)params);
}

/* ── System clipboard (int 0x4D 0x4D000067..69) ── */
#define M4K_SYS_CLIPBOARD_SET   0x4D000067u
#define M4K_SYS_CLIPBOARD_GET   0x4D000068u
#define M4K_SYS_CLIPBOARD_INFO  0x4D000069u
#define M4K_CLIP_MAX_BYTES      8192
#define M4K_CLIP_MIME_MAX       32

struct m4k_clip_info {
    uint32_t length;
    uint32_t seq;
    char     mime[M4K_CLIP_MIME_MAX];
};

static inline int m4k_clipboard_set(const void *data, uint32_t len,
                                    const char *mime)
{
    return (int)m4k_sc3(M4K_SYS_CLIPBOARD_SET, (uint32_t)data, len,
                        (uint32_t)mime);
}

static inline int m4k_clipboard_get(void *buf, uint32_t maxlen,
                                    char *mime_out, uint32_t mime_cap)
{
    return (int)m4k_sc4(M4K_SYS_CLIPBOARD_GET, (uint32_t)buf, maxlen,
                        (uint32_t)mime_out, mime_cap);
}

static inline int m4k_clipboard_info(struct m4k_clip_info *out)
{
    return (int)m4k_sc1(M4K_SYS_CLIPBOARD_INFO, (uint32_t)out);
}

/* ── #3 System IPC Bus (int 0x4D 0x4D000070..75) ── */
#define M4K_SYS_BUS_PUBLISH     0x4D000070u
#define M4K_SYS_BUS_READ        0x4D000071u
#define M4K_SYS_BUS_QUERY       0x4D000072u
#define M4K_SYS_BUS_NOTIFY      0x4D000073u
#define M4K_SYS_BUS_MEDIA       0x4D000074u
#define M4K_SYS_BUS_BYPASS      0x4D000075u
/* ── #4 Hardware, Power & Audio (0x4D000076..79) ── */
#define M4K_SYS_POWER           0x4D000076u
#define M4K_SYS_BRIGHTNESS      0x4D000077u
#define M4K_SYS_AUDIO_CTL       0x4D000078u
#define M4K_SYS_AUDIO_PLAY      0x4D000079u
/* ── #6 Compositor & Dev Hooks (0x4D00007A..7B) ── */
#define M4K_SYS_FB_READ         0x4D00007Au
#define M4K_SYS_GFX_BLIT_SCALED 0x4D00007Bu

#define M4K_BUS_TOPIC_SENSELESS  4u
#define M4K_BUS_TOPIC_GENERIC    0u
#define M4K_BUS_TOPIC_AUTONOMOUS 1u
#define M4K_BUS_TOPIC_CONTROL    2u
#define M4K_BUS_TOPIC_UPDATES    3u
#define M4K_BUS_PAYLOAD_MAX      256u

struct m4k_bus_msg {
    uint32_t seq;
    uint32_t topic;
    uint32_t key;
    uint32_t sender_pid;
    uint32_t ticks;
    uint32_t flags;
    uint32_t len;
    uint8_t  data[M4K_BUS_PAYLOAD_MAX];
};

struct m4k_bus_topic_info {
    uint32_t topic;
    uint32_t latest_seq;
    uint32_t count;
    uint32_t capacity;
};

struct m4k_bus_auto_status {
    uint32_t active_count;
    uint32_t working_count;
    uint32_t total_runs;
    uint32_t last_ticks;
    uint32_t next_ticks;
    char     summary[64];
    char     next_label[48];
};

#define M4K_NOTIFY_MAX           16u
#define M4K_NOTIFY_OP_POST       0u
#define M4K_NOTIFY_OP_DISMISS    1u
#define M4K_NOTIFY_OP_LIST       2u
#define M4K_NOTIFY_OP_SEQ        3u
#define M4K_NOTIFY_F_PROGRESS    0x00000001u
#define M4K_NOTIFY_F_PERSISTENT  0x00000002u
#define M4K_NOTIFY_F_URGENT      0x00000004u
#define M4K_NOTIFY_F_DONE        0x00000008u

struct m4k_bus_notification {
    uint32_t id;
    uint32_t flags;
    uint32_t progress;
    uint32_t ticks;
    char     app[24];
    char     title[48];
    char     body[96];
};

#define M4K_MEDIA_OP_SET_STATE   0u
#define M4K_MEDIA_OP_GET_STATE   1u
#define M4K_MEDIA_OP_SEND_CMD    2u
#define M4K_MEDIA_OP_POLL_CMD    3u
#define M4K_MEDIA_CMD_NONE       0u
#define M4K_MEDIA_CMD_PLAY       1u
#define M4K_MEDIA_CMD_PAUSE      2u
#define M4K_MEDIA_CMD_TOGGLE     3u
#define M4K_MEDIA_CMD_NEXT       4u
#define M4K_MEDIA_CMD_PREV       5u
#define M4K_MEDIA_CMD_STOP       6u
#define M4K_MEDIA_CMD_SEEK_MS    7u
#define M4K_MEDIA_CMD_SET_VOL    8u
#define M4K_MEDIA_BANDS          16u

struct m4k_bus_media_state {
    uint32_t active;
    uint32_t playing;
    uint32_t volume;
    uint32_t muted;
    uint32_t pos_ms;
    uint32_t dur_ms;
    uint32_t sample_rate;
    uint32_t channels;
    uint32_t seq;
    uint32_t owner_pid;
    char     title[64];
    char     artist[48];
    char     album[48];
    uint8_t  bands[M4K_MEDIA_BANDS];
};

struct m4k_bus_media_cmd {
    uint32_t cmd;
    uint32_t arg;
    uint32_t seq;
};

#define M4K_BYPASS_MAX           8u
#define M4K_BYPASS_OP_STAGE      0u
#define M4K_BYPASS_OP_LIST       1u
#define M4K_BYPASS_OP_EXEC       2u
#define M4K_BYPASS_OP_REMOVE     3u
#define M4K_BYPASS_OP_CLEAR      4u
#define M4K_BYPASS_ACT_COPY      0u
#define M4K_BYPASS_ACT_MOVE      1u
#define M4K_BYPASS_ST_STAGED     0u
#define M4K_BYPASS_ST_RUNNING    1u
#define M4K_BYPASS_ST_DONE       2u
#define M4K_BYPASS_ST_ERROR      3u

struct m4k_bus_bypass_item {
    uint32_t id;
    uint32_t action;
    uint32_t state;
    uint32_t size_bytes;
    uint32_t done_bytes;
    uint32_t ticks;
    char     src_path[128];
    char     dst_path[128];
    char     mime[32];
};

#define M4K_PWR_OP_GET_INFO      0u
#define M4K_PWR_OP_SHUTDOWN      1u
#define M4K_PWR_OP_REBOOT        2u
#define M4K_PWR_OP_SLEEP         3u
#define M4K_PWR_OP_SET_STATE     4u
#define M4K_BAT_DISCHARGING      0u
#define M4K_BAT_CHARGING         1u
#define M4K_BAT_FULL             2u
#define M4K_BAT_LOW_POWER        3u
#define M4K_PWR_SET_WIFI         0x00000001u
#define M4K_PWR_SET_BT           0x00000002u
#define M4K_PWR_SET_LOW_POWER    0x00000004u
#define M4K_PWR_SET_VIRT_BAT     0x00000008u

struct m4k_power_info {
    uint8_t  battery_present;
    uint8_t  battery_pct;
    uint8_t  battery_state;
    uint8_t  low_power_mode;
    uint8_t  ac_online;
    uint8_t  wifi_enabled;
    uint8_t  bt_enabled;
    uint8_t  brightness_pct;
    uint32_t uptime_ms;
    uint32_t caps;
    uint16_t acpi_pm1a_port;
    uint16_t reserved;
};

struct m4k_power_set_req {
    uint32_t mask;
    uint8_t  wifi_enabled;
    uint8_t  bt_enabled;
    uint8_t  low_power_mode;
    uint8_t  battery_present;
    uint8_t  battery_pct;
    uint8_t  battery_state;
    uint8_t  pad[2];
};

#define M4K_AUDIO_OP_GET_INFO     0u
#define M4K_AUDIO_OP_SET_VOL      1u
#define M4K_AUDIO_OP_SET_MUTE     2u
#define M4K_AUDIO_OP_GET_SPECTRUM 3u
#define M4K_AUDIO_FMT_U8_MONO     0u
#define M4K_AUDIO_FMT_U8_STEREO   1u
#define M4K_AUDIO_FMT_S16_MONO    2u
#define M4K_AUDIO_FMT_S16_STEREO  3u

struct m4k_audio_info {
    uint8_t  present;
    uint8_t  vol_left;
    uint8_t  vol_right;
    uint8_t  muted;
    uint32_t sample_rate;
    uint32_t play_count;
};

struct m4k_audio_play_req {
    const void *buf;
    uint32_t    bytes;
    uint32_t    sample_rate;
    uint32_t    format;
};

struct m4k_blit_scaled_params_packed {
    const uint32_t *src;
    uint32_t src_w;
    uint32_t src_h;
    uint32_t src_stride;
    uint32_t *dst;
    uint32_t dst_stride;
    uint32_t dst_w;
    uint32_t dst_h;
    uint32_t opacity;
};

static inline int m4k_bus_publish(uint32_t topic, uint32_t key,
                                  const void *data, uint32_t len, uint32_t flags)
{
    return (int)m4k_sc5(M4K_SYS_BUS_PUBLISH, topic, key,
                        (uint32_t)data, len, flags);
}
static inline int m4k_bus_read(uint32_t topic, uint32_t *cursor_seq,
                               struct m4k_bus_msg *out)
{
    return (int)m4k_sc3(M4K_SYS_BUS_READ, topic,
                        (uint32_t)cursor_seq, (uint32_t)out);
}
static inline int m4k_bus_query(uint32_t topic, struct m4k_bus_topic_info *out)
{
    return (int)m4k_sc2(M4K_SYS_BUS_QUERY, topic, (uint32_t)out);
}
static inline int m4k_notify_post(const struct m4k_bus_notification *n)
{
    return (int)m4k_sc3(M4K_SYS_BUS_NOTIFY, M4K_NOTIFY_OP_POST,
                        (uint32_t)n, 0u);
}
static inline int m4k_notify_dismiss(uint32_t id)
{
    return (int)m4k_sc3(M4K_SYS_BUS_NOTIFY, M4K_NOTIFY_OP_DISMISS, 0u, id);
}
static inline int m4k_notify_list(struct m4k_bus_notification *out, uint32_t max)
{
    return (int)m4k_sc3(M4K_SYS_BUS_NOTIFY, M4K_NOTIFY_OP_LIST,
                        (uint32_t)out, max);
}
static inline uint32_t m4k_notify_seq(void)
{
    return m4k_sc3(M4K_SYS_BUS_NOTIFY, M4K_NOTIFY_OP_SEQ, 0u, 0u);
}
static inline int m4k_media_set_state(const struct m4k_bus_media_state *st)
{
    return (int)m4k_sc3(M4K_SYS_BUS_MEDIA, M4K_MEDIA_OP_SET_STATE,
                        (uint32_t)st, 0u);
}
static inline int m4k_media_get_state(struct m4k_bus_media_state *out)
{
    return (int)m4k_sc3(M4K_SYS_BUS_MEDIA, M4K_MEDIA_OP_GET_STATE,
                        (uint32_t)out, 0u);
}
static inline int m4k_media_send_cmd(uint32_t cmd, uint32_t arg)
{
    struct m4k_bus_media_cmd c;
    c.cmd = cmd; c.arg = arg; c.seq = 0u;
    return (int)m4k_sc3(M4K_SYS_BUS_MEDIA, M4K_MEDIA_OP_SEND_CMD,
                        (uint32_t)&c, cmd);
}
static inline int m4k_media_poll_cmd(struct m4k_bus_media_cmd *out)
{
    return (int)m4k_sc3(M4K_SYS_BUS_MEDIA, M4K_MEDIA_OP_POLL_CMD,
                        (uint32_t)out, 0u);
}
static inline int m4k_bypass_stage(const struct m4k_bus_bypass_item *req)
{
    return (int)m4k_sc3(M4K_SYS_BUS_BYPASS, M4K_BYPASS_OP_STAGE,
                        (uint32_t)req, 0u);
}
static inline int m4k_bypass_list(struct m4k_bus_bypass_item *out, uint32_t max)
{
    return (int)m4k_sc3(M4K_SYS_BUS_BYPASS, M4K_BYPASS_OP_LIST,
                        (uint32_t)out, max);
}
static inline int m4k_bypass_exec(uint32_t id, const char *dst_override)
{
    return (int)m4k_sc3(M4K_SYS_BUS_BYPASS, M4K_BYPASS_OP_EXEC,
                        (uint32_t)dst_override, id);
}
static inline int m4k_bypass_remove(uint32_t id)
{
    return (int)m4k_sc3(M4K_SYS_BUS_BYPASS, M4K_BYPASS_OP_REMOVE, 0u, id);
}
static inline int m4k_bypass_clear(void)
{
    return (int)m4k_sc3(M4K_SYS_BUS_BYPASS, M4K_BYPASS_OP_CLEAR, 0u, 0u);
}
static inline int m4k_power_get_info(struct m4k_power_info *out)
{
    return (int)m4k_sc2(M4K_SYS_POWER, M4K_PWR_OP_GET_INFO, (uint32_t)out);
}
static inline int m4k_power_set_state(const struct m4k_power_set_req *req)
{
    return (int)m4k_sc2(M4K_SYS_POWER, M4K_PWR_OP_SET_STATE, (uint32_t)req);
}
static inline void m4k_power_shutdown(void)
{
    (void)m4k_sc1(M4K_SYS_POWER, M4K_PWR_OP_SHUTDOWN);
}
static inline void m4k_power_reboot(void)
{
    (void)m4k_sc1(M4K_SYS_POWER, M4K_PWR_OP_REBOOT);
}
static inline int m4k_power_sleep(uint32_t ms)
{
    return (int)m4k_sc3(M4K_SYS_POWER, M4K_PWR_OP_SLEEP, 0u, ms);
}
static inline uint32_t m4k_brightness_get(void)
{
    return m4k_sc2(M4K_SYS_BRIGHTNESS, 0u, 0u);
}
static inline uint32_t m4k_brightness_set(uint32_t pct)
{
    return m4k_sc2(M4K_SYS_BRIGHTNESS, 1u, pct);
}
static inline int m4k_audio_get_info(struct m4k_audio_info *out)
{
    return (int)m4k_sc2(M4K_SYS_AUDIO_CTL, M4K_AUDIO_OP_GET_INFO, (uint32_t)out);
}
static inline int m4k_audio_set_vol(uint32_t left_pct, uint32_t right_pct)
{
    return (int)m4k_sc3(M4K_SYS_AUDIO_CTL, M4K_AUDIO_OP_SET_VOL, left_pct, right_pct);
}
static inline int m4k_audio_set_mute(int muted)
{
    return (int)m4k_sc2(M4K_SYS_AUDIO_CTL, M4K_AUDIO_OP_SET_MUTE, (uint32_t)(muted ? 1u : 0u));
}
static inline int m4k_audio_get_spectrum(uint8_t bands[16])
{
    return (int)m4k_sc2(M4K_SYS_AUDIO_CTL, M4K_AUDIO_OP_GET_SPECTRUM, (uint32_t)bands);
}
static inline int m4k_audio_play(const void *buf, uint32_t bytes,
                                 uint32_t rate, uint32_t format)
{
    struct m4k_audio_play_req req;
    req.buf = buf; req.bytes = bytes; req.sample_rate = rate; req.format = format;
    return (int)m4k_sc1(M4K_SYS_AUDIO_PLAY, (uint32_t)&req);
}
static inline int m4k_fb_read(int x, int y, int w, int h, void *dst)
{
    return (int)m4k_sc5(M4K_SYS_FB_READ, (uint32_t)x, (uint32_t)y,
                        (uint32_t)w, (uint32_t)h, (uint32_t)dst);
}
static inline int m4k_gfx_blit_scaled(int dx, int dy, int dw, int dh,
                                      const uint32_t *src, uint32_t sw,
                                      uint32_t sh, uint32_t sstride,
                                      uint32_t *dst, uint32_t dstride,
                                      uint32_t dw_clip, uint32_t dh_clip,
                                      uint32_t opacity)
{
    struct m4k_blit_scaled_params_packed p;
    p.src = src; p.src_w = sw; p.src_h = sh; p.src_stride = sstride;
    p.dst = dst; p.dst_stride = dstride; p.dst_w = dw_clip; p.dst_h = dh_clip;
    p.opacity = opacity;
    return (int)m4k_sc5(M4K_SYS_GFX_BLIT_SCALED, (uint32_t)dx, (uint32_t)dy,
                        (uint32_t)dw, (uint32_t)dh, (uint32_t)&p);
}

#define M4K_SESSION_MAX 16
struct m4k_session_info {
    char tty[32];
    uint32_t uid;
    uint32_t pid;
    uint32_t login_time;
    char username[64];
    int active;
};

static inline int m4k_register_session(const char *tty, uint32_t pid, const char *username) {
    return (int)m4k_sc3(M4K_SYS_REGISTER_SESSION, (uint32_t)tty, pid, (uint32_t)username);
}
static inline int m4k_get_session_list(struct m4k_session_info *buf, int max) {
    return (int)m4k_sc2(M4K_SYS_GET_SESSION_LIST, (uint32_t)buf, (uint32_t)max);
}

static inline int m4k_chdir(const char *p) {
    return musr_sc_chdir(p);
}

/* Serial I/O */
#define COM1_DATA 0x3F8
#define COM1_LSR 0x3FD
#define LSR_THR_EMPTY 0x20
#define LSR_DR 0x01

static inline void outb(uint16_t p, uint8_t v)
{
#ifdef __PCC__
    __asm__ volatile("outb %b0, %w1" : : "a"(v), "d"(p));
#else
    __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(p));
#endif
}
static inline uint8_t inb(uint16_t p)
{
    uint8_t r;
#ifdef __PCC__
    __asm__ volatile("inb %w1, %b0" : "=a"(r) : "d"(p));
#else
    __asm__ volatile("inb %1, %0" : "=a"(r) : "Nd"(p));
#endif
    return r;
}
static void ser_putc(char c)
{
#ifdef M4SH_GRAPHICAL
    /* Graphical terminal (m4shg): stdout is a pipe owned by the
     * terminal emulator process — never touch the COM1 hardware. */
    musr_sc_write(1, &c, 1);
#else
    while (!(inb(COM1_DATA + 5) & LSR_THR_EMPTY))
        ;
    outb(COM1_DATA, c);
#endif
}
static void ser_puts(const char *s)
{
    while (*s)
        ser_putc(*s++);
}

/* Pixel buffer for a GUI client, in the kernel's surface arena: a
 * private 4 MiB slot (m4k_surface_alloc) instead of this process's
 * .bss.  Address spaces are private page tables, so a .bss buffer is
 * invisible to Copland and Sprach; an arena slot is readable by the
 * compositor and by nobody else.  Pages are zero on first touch.
 * Exits the process when the arena is exhausted. */
static uint32_t *m4k_surface_pixels(uint32_t w, uint32_t h)
{
    uint32_t va = m4k_surface_alloc(w * h * sizeof(uint32_t));
    if (!va) {
        ser_puts("surface_alloc failed\n");
        m4k_exit(1);
    }
    return (uint32_t *)(uintptr_t)va;
}
static int ser_getc(void)
{
    static int ser_idle_polls = 0;
#ifdef M4SH_GRAPHICAL
    /* Graphical terminal (m4shg): stdin is a pipe fed by the terminal
     * emulator forwarding keystrokes.  Pipe reads are non-blocking
     * (return 0 when empty) — yield for short bursts, sleep when idle
     * so idle shells do not starve the desktop compositor/WM. */
    char c;
    int n = musr_sc_read(0, &c, 1);
    if (n == 1) {
        ser_idle_polls = 0;
        return (unsigned char)c;
    }
    if (ser_idle_polls < 4) {
        ser_idle_polls++;
        m4k_yield();
    } else {
        m4k_sleep(5);
    }
    return -1;
#else
    if (inb(COM1_LSR) & LSR_DR) {
        ser_idle_polls = 0;
        return inb(COM1_DATA);
    }
    if (ser_idle_polls < 4) {
        ser_idle_polls++;
        m4k_yield();
    } else {
        m4k_sleep(5);
    }
    return -1;
#endif
}

/* Colours */
#define COL_RST "\x1B[0m"
#define COL_RED "\x1B[31m"
#define COL_GRN "\x1B[32m"
#define COL_YLW "\x1B[33m"
#define COL_BLU "\x1B[34m"
#define COL_MAG "\x1B[35m"
#define COL_CYN "\x1B[36m"
#define COL_WHT "\x1B[37m"

/* Colour escapes are for the terminal only.  When stdout has been
 * redirected, out_fd is the file, and writing escape sequences to it
 * used to leave \x1B[32m ... \x1B[37m smeared through redirected output
 * (man > page.txt, ls -l > list).  ser_puts() bypasses out_fd by design
 * — it is the raw console path — so the guard lives here. */
extern int out_fd;

static void c_grn(void)
{
    if (out_fd == 1)
        ser_puts("\x1B[32m");
}
static void c_red(void)
{
    if (out_fd == 1)
        ser_puts("\x1B[31m");
}
static void c_ylw(void)
{
    if (out_fd == 1)
        ser_puts("\x1B[33m");
}
static void c_cyn(void)
{
    if (out_fd == 1)
        ser_puts("\x1B[36m");
}
static void c_mag(void)
{
    if (out_fd == 1)
        ser_puts("\x1B[35m");
}
static void c_wht(void)
{
    if (out_fd == 1)
        ser_puts("\x1B[37m");
}
static void c_rst(void)
{
    ser_puts("\x1B[0m");
}

/* Output abstraction */
extern int out_fd;

static void out_putc(char c)
{
    if (out_fd == 1)
        ser_putc(c);
    else
        musr_sc_write(out_fd, &c, 1);
}
static void out_puts(const char *s)
{
    if (out_fd == 1)
        ser_puts(s);
    else {
        while (*s) {
            musr_sc_write(out_fd, s, 1);
            s++;
        }
    }
}
static void out_printf(const char *s)
{
    out_puts(s);
}

static void print_u32(uint32_t v)
{
    char d[16];
    int p = 0;
    do {
        d[p++] = '0' + (char)(v % 10);
        v /= 10;
    } while (v > 0);
    while (p > 0)
        out_putc(d[--p]);
}
static void print_u64(uint64_t v)
{
    if (v > 0xFFFFFFFFUL) {
        out_puts("~~~~");
        return;
    }
    print_u32((uint32_t)v);
}
static void print_s32(int32_t v)
{
    if (v < 0) {
        out_putc('-');
        v = -v;
    }
    print_u32((uint32_t)v);
}

/* CWD management */
extern char cwd[256];

static void cwd_init(void)
{
    int n = musr_sc_getcwd(cwd, 256);
    if (n <= 0)
        musr_strncpy(cwd, "/", sizeof(cwd)-1);
}
static void cwd_to_abs(const char *in, char *out, int osize)
{
    if (!in || !*in) {
        musr_strncpy(out, cwd, osize-1);
        return;
    }
    if (in[0] == '/') {
        musr_strncpy(out, in, osize-1);
        return;
    }
    int i, j;
    for (i = 0; cwd[i] && i < osize - 1; i++)
        out[i] = cwd[i];
    int clen = i;
    if (clen > 0 && cwd[clen - 1] != '/')
        out[clen++] = '/';
    for (j = 0; in[j] && clen < osize - 1; j++, clen++)
        out[clen] = in[j];
    out[clen] = '\0';
}

/* Join dir + name with exactly one '/' between them.
 *
 * Returns 0 on success, -1 when the result would not fit.  Callers must
 * treat -1 as fatal rather than truncating: a truncated path handed to
 * rm/cp would silently operate on the wrong file. */
static inline int musr_path_join(char *out, int osize, const char *dir,
                                 const char *name)
{
    int dl = musr_strlen(dir);
    int nl = musr_strlen(name);
    int o = 0;
    int i;

    if (dl + 1 + nl + 1 > osize)
        return -1;
    for (i = 0; i < dl; i++)
        out[o++] = dir[i];
    if (dl > 0 && dir[dl - 1] != '/')
        out[o++] = '/';
    for (i = 0; i < nl; i++)
        out[o++] = name[i];
    out[o] = 0;
    return 0;
}

/* Trailing path component ("/a/b/c" -> "c", "/a/b/" -> "b"). */
static inline const char *musr_basename(const char *p)
{
    const char *s = p;
    int len = musr_strlen(p);

    while (len > 1 && p[len - 1] == '/')
        len--;
    for (int i = len - 1; i >= 0; i--)
        if (p[i] == '/')
            return p + i + 1;
    return s;
}

/* Is this path a directory?  There is no stat syscall; opening and
 * asking for a directory entry is the portable test (an empty
 * directory returns 0, a regular file returns -1). */
static inline int musr_is_dir(const char *p)
{
    struct dirent d;
    int fd = musr_sc_open(p, O_RDONLY);
    int r;

    if (fd < 0)
        return 0;
    r = musr_sc_getdents(fd, &d, 1);
    musr_sc_close(fd);
    return r >= 0;
}

/* ── Pathname expansion (m4sh/core/glob.c) ──
 * Wildcards are expanded by the shell, not by each command, so every
 * command gets the same behaviour for free. */
int musr_glob_match(const char *pat, const char *name);
int musr_glob_expand(const char *word, char *out, int osize);
int musr_glob_line(const char *in, char *out, int osize);

/* Read a symlink's target into out.  Returns length, or -1 when the
 * path is not a link (there is no lstat to ask first). */
static inline int musr_readlink(const char *p, char *out, int osize)
{
    return m4k_readlink(p, out, osize);
}

/* Command table type */
typedef void (*musr_cmd_f)(int, char **);
typedef struct {
    const char *name;
    musr_cmd_f func;
    const char *desc;
} musr_cmd_t;

extern musr_cmd_t musr_cmd_table[];

/* Environment variables */
extern char envars[16][128];
extern int envar_cnt;

/* Helpers for command files */
static void print_pad_u32(uint32_t v, int w)
{
    int pad = w;
    uint32_t t = v;
    do {
        if (pad > 0)
            pad--;
        t /= 10;
    } while (t > 0);
    while (pad > 0) {
        out_putc(' ');
        pad--;
    }
    print_u32(v);
}

/* ── Password & identity library (pwd.c) ── */

typedef struct {
    char username[64];
    uint32_t uid;
    uint32_t gid;
    char home[128];
    char shell[64];
    char gecos[128];
    char password_hash[256];
} passwd_entry_t;

typedef struct {
    char class_name[32];
    uint64_t cputime;
    uint64_t datasize;
    uint64_t stacksize;
    uint32_t maxproc;
    uint32_t openfiles;
} login_class_t;

void musr_hash_password(const char *password, const uint8_t *salt, char *hash_out);
int musr_verify_password(const char *password, const char *stored_hash);
void musr_make_password_hash(const char *password, char *hash_out);

#ifdef M4K_TEST_AUTOLOGIN
/* Shared fixed test credential for full-test ISOs ONLY.  boot.c seeds
 * the initial password with it; mdm.c autologin uses it to authenticate
 * headlessly.  The macro (and both use sites) are compiled out of every
 * production build, so no fixed credential ships in a released ISO. */
#define M4K_TEST_AUTOLOGIN_PW "123456"
#endif
int musr_read_passwd_db(passwd_entry_t *entries, int max);
int musr_getpwnam(const char *name, passwd_entry_t *out);
int musr_getpwuid(uint32_t uid, passwd_entry_t *out);
int musr_update_passwd_db(const passwd_entry_t *entries, int count);
int musr_parse_login_conf(const char *username, login_class_t *out);

/* ── Group database (grp.c, §6.6) ── */

typedef struct {
    char groupname[64];
    uint32_t gid;
    char members[256];
} group_entry_t;

int musr_read_groups_db(group_entry_t *entries, int max);
int musr_getgrnam(const char *name, group_entry_t *out);
int musr_getgrgid(uint32_t gid, group_entry_t *out);
int musr_in_group(const char *username, const char *groupname);
int musr_update_groups_db(const group_entry_t *entries, int count);

/* Forward declarations for all command functions */
void musr_cmd_help(int, char **);
void musr_cmd_cd(int, char **);
void musr_cmd_ls(int, char **);
void musr_cmd_cat(int, char **);
void musr_cmd_echo(int, char **);
void musr_cmd_exit(int, char **);
void musr_cmd_pwd(int, char **);
void musr_cmd_touch(int, char **);
void musr_cmd_mkdir(int, char **);
void musr_cmd_mv(int, char **);
void musr_cmd_rm(int, char **);
void musr_cmd_rmdir(int, char **);
void musr_cmd_cp(int, char **);
void musr_cmd_ps(int, char **);
void musr_cmd_kill(int, char **);
void musr_cmd_nice(int, char **);
void musr_cmd_time(int, char **);
void musr_cmd_grep(int, char **);
void musr_cmd_wc(int, char **);
void musr_cmd_chmod(int, char **);
void musr_cmd_head(int, char **);
void musr_cmd_tail(int, char **);
void musr_cmd_sleep(int, char **);
/* Exit status of the command that just ran (see exec_one). */
extern int musr_cmd_status;
void musr_cmd_ln(int, char **);
void musr_cmd_sed(int, char **);
void musr_cmd_sort(int, char **);
void musr_cmd_uniq(int, char **);
void musr_cmd_tr(int, char **);
void musr_cmd_find(int, char **);
void musr_cmd_tee(int, char **);
void musr_cmd_seq(int, char **);
void musr_cmd_basename(int, char **);
void musr_cmd_dirname(int, char **);
void musr_cmd_which(int, char **);
void musr_cmd_du(int, char **);
void musr_cmd_true(int, char **);
void musr_cmd_false(int, char **);
void musr_cmd_printf(int, char **);
void musr_cmd_export(int, char **);
void musr_cmd_last(int, char **);
void musr_cmd_date(int, char **);
void musr_cmd_clear(int, char **);
void musr_cmd_rain(int, char **);
void musr_cmd_uname(int, char **);
void musr_cmd_free(int, char **);
void musr_cmd_df(int, char **);
void musr_cmd_senseless(int, char **);
void musr_cmd_tweak_chain(int, char **);
void musr_cmd_mount(int, char **);
void musr_cmd_umount(int, char **);
void musr_cmd_at(int, char **);
void musr_cmd_batch(int, char **);
void musr_cmd_automission(int, char **);
void musr_cmd_backup(int, char **);
void musr_cmd_spawn(int, char **);
void musr_cmd_calc(int, char **);
void musr_cmd_blkid(int, char **);
void musr_cmd_dd(int, char **);
void musr_cmd_beep(int, char **);
void musr_cmd_cal(int, char **);
void musr_cmd_diff(int, char **);
void musr_cmd_sead(int, char **);
void musr_cmd_id(int, char **);
void musr_cmd_login(int, char **);
void musr_cmd_quell(int, char **);
void musr_cmd_passwd(int, char **);
void musr_cmd_who(int, char **);
void musr_cmd_usermod(int, char **);
void musr_cmd_groupmod(int, char **);
void musr_cmd_cu(int, char **);
void musr_cmd_userlog(int, char **);
void musr_cmd_gfx_test(int, char **);
void musr_cmd_pcc(int, char **);
void musr_cmd_cc(int, char **);
void musr_cmd_man(int, char **);
void musr_cmd_ping(int, char **);
void musr_cmd_wget(int, char **);
void musr_cmd_ifconfig(int, char **);
void musr_cmd_clip(int, char **);
void musr_cmd_pkgmgr(int, char **);
void musr_cmd_todo(int, char **);
void musr_cmd_ccf(int, char **);
void musr_cmd_tar(int, char **);
void musr_cmd_python(int, char **);
void musr_cmd_node(int, char **);
void musr_cmd_lang(int, char **);
void musr_cmd_mdb(int, char **);
void musr_boot_setup(void);
void musr_setup_env(void);
extern int musr_login_ok;
void musr_at_check_jobs(void);

/* ── flow.c: eval / shift / trap ── */
extern int last_exit_code;
void musr_exec_line(char *line);
extern char musr_pos_args[9][128];
void musr_set_args(int ac, char **av);
int  musr_pos_param(int n, char *out, int osize);
void musr_cmd_eval(int ac, char **av);
void musr_cmd_shift(int ac, char **av);
void musr_cmd_trap(int ac, char **av);
void musr_cmd_scrstress(int ac, char **av);
void musr_trap_fire(const char *name);
void musr_trap_on_exit(void);

#endif /* M4SH_H_GUARD */
