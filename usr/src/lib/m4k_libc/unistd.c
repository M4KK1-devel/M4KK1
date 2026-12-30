/*
 * M4KK1 4P1 - unistd.c
 * Description: Minimal unistd implementation for M4KK1
 * Maps POSIX functions to M4KK1 system calls
 *
 * Copyright (c) 2026 Yaku Makki
 * SPDX-License-Identifier: 4P1-Custom
 */

#include "include/unistd.h"
#include "include/errno.h"

/* M4KK1 native syscall interface (int 0x4D) */
static inline long m4k_syscall1(long num, long a1)
{
    long ret;
    __asm__ volatile("int $0x4D" : "=a"(ret) : "a"(num), "b"(a1) : "memory");
    return ret;
}

static inline long m4k_syscall2(long num, long a1, long a2)
{
    long ret;
    __asm__ volatile("int $0x4D" : "=a"(ret) : "a"(num), "b"(a1), "c"(a2) : "memory");
    return ret;
}

static inline long m4k_syscall3(long num, long a1, long a2, long a3)
{
    long ret;
    __asm__ volatile("int $0x4D" : "=a"(ret) : "a"(num), "b"(a1), "c"(a2), "d"(a3) : "memory");
    return ret;
}

/* M4KK1 I/O & POSIX-compat syscall interface (int 0x80, M4K_SC_*) */
static inline long m4k_sc80_1(long num, long a1)
{
    long ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(num), "b"(a1) : "memory");
    return ret;
}

static inline long m4k_sc80_2(long num, long a1, long a2)
{
    long ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(num), "b"(a1), "c"(a2) : "memory");
    return ret;
}

static inline long m4k_sc80_3(long num, long a1, long a2, long a3)
{
    long ret;
    __asm__ volatile("int $0x80" : "=a"(ret) : "a"(num), "b"(a1), "c"(a2), "d"(a3) : "memory");
    return ret;
}

/* Native 0x4D syscall numbers (from sys/src/include/m4k_syscall.h) */
#define SYS_EXIT        0x4D000001
#define SYS_GETPID      0x4D000004
#define SYS_GETPPID     0x4D000006
#define SYS_GETUID      0x4D000020
#define SYS_GETEUID     0x4D000021
#define SYS_GETGID      0x4D000022
#define SYS_GETEGID     0x4D000023
#define SYS_SETUID      0x4D000024
#define SYS_SETGID      0x4D000025
#define SYS_SYMLINK     0x4D000047
#define SYS_READLINK    0x4D000048
#define SYS_SLEEP       0x4D00005B

/* 0x80 syscall numbers (from sys/src/include/syscall.h, R2-13) */
#define SC80_FORK       0x02
#define SC80_READ       0x03
#define SC80_WRITE      0x04
#define SC80_OPEN       0x05
#define SC80_CLOSE      0x06
#define SC80_EXECVE     0x08
#define SC80_GETCWD     0x10
#define SC80_CHDIR      0x11
#define SC80_RMDIR      0x13
#define SC80_UNLINK     0x15
#define SC80_PIPE       0x28
#define SC80_DUP2       0x2A
#define SC80_LSEEK      0x73

ssize_t read(int fd, void *buf, size_t count)
{
    return (ssize_t)m4k_sc80_3(SC80_READ, fd, (long)buf, (long)count);
}

ssize_t write(int fd, const void *buf, size_t count)
{
    return (ssize_t)m4k_sc80_3(SC80_WRITE, fd, (long)buf, (long)count);
}

int close(int fd)
{
    return (int)m4k_sc80_1(SC80_CLOSE, fd);
}

int open(const char *pathname, int flags, ...)
{
    return (int)m4k_sc80_2(SC80_OPEN, (long)pathname, flags);
}

off_t lseek(int fd, off_t offset, int whence)
{
    long r = m4k_sc80_3(SC80_LSEEK, fd, (long)offset, whence);
    if (r < 0) {
        errno = EINVAL;
        return -1;
    }
    return (off_t)r;
}

pid_t fork(void)
{
    return (pid_t)m4k_sc80_1(SC80_FORK, 0);
}

int execve(const char *filename, char *const argv[], char *const envp[])
{
    long r = m4k_sc80_3(SC80_EXECVE, (long)filename, (long)argv, (long)envp);
    if (r < 0) {
        errno = ENOENT;
        return -1;
    }
    return (int)r;
}

int execv(const char *filename, char *const argv[])
{
    return execve(filename, argv, NULL);
}

int execvp(const char *file, char *const argv[])
{
    return execv(file, argv);
}

void _exit(int status)
{
    m4k_syscall1(SYS_EXIT, status);
    while (1);
}

pid_t getpid(void)
{
    return (pid_t)m4k_syscall1(SYS_GETPID, 0);
}

pid_t getppid(void)
{
    return (pid_t)m4k_syscall1(SYS_GETPPID, 0);
}

uid_t getuid(void)
{
    return (uid_t)m4k_syscall1(SYS_GETUID, 0);
}

uid_t geteuid(void)
{
    return (uid_t)m4k_syscall1(SYS_GETEUID, 0);
}

gid_t getgid(void)
{
    return (gid_t)m4k_syscall1(SYS_GETGID, 0);
}

gid_t getegid(void)
{
    return (gid_t)m4k_syscall1(SYS_GETEGID, 0);
}

int setuid(uid_t uid)
{
    return (int)m4k_syscall1(SYS_SETUID, uid);
}

int setgid(gid_t gid)
{
    return (int)m4k_syscall1(SYS_SETGID, gid);
}

char *getcwd(char *buf, size_t size)
{
    long r = m4k_sc80_2(SC80_GETCWD, (long)buf, (long)size);
    if (r < 0) {
        errno = ERANGE;
        return NULL;
    }
    return buf;
}

int chdir(const char *path)
{
    return (int)m4k_sc80_1(SC80_CHDIR, (long)path);
}

int unlink(const char *pathname)
{
    return (int)m4k_sc80_1(SC80_UNLINK, (long)pathname);
}

int rmdir(const char *pathname)
{
    return (int)m4k_sc80_1(SC80_RMDIR, (long)pathname);
}

int link(const char *oldpath, const char *newpath)
{
    (void)oldpath;
    (void)newpath;
    errno = ENOSYS;
    return -1;
}

int symlink(const char *oldpath, const char *newpath)
{
    return (int)m4k_syscall2(SYS_SYMLINK, (long)oldpath, (long)newpath);
}

int readlink(const char *path, char *buf, size_t bufsiz)
{
    return (int)m4k_syscall3(SYS_READLINK, (long)path, (long)buf, (long)bufsiz);
}

int pipe(int pipefd[2])
{
    return (int)m4k_sc80_1(SC80_PIPE, (long)pipefd);
}

int dup(int oldfd)
{
    (void)oldfd;
    errno = ENOSYS;
    return -1;
}

int dup2(int oldfd, int newfd)
{
    return (int)m4k_sc80_2(SC80_DUP2, oldfd, newfd);
}

unsigned int sleep(unsigned int seconds)
{
    /* Blocking SYS_SLEEP parks the caller off the ready queue until
     * the PIT tick scan wakes it (mkrn_process_sleep).  The kernel
     * clamps one sleep to 10 s, so chunk longer waits.  The old
     * nop-busy-wait burned 100% CPU for the whole interval. */
    while (seconds > 10) {
        m4k_syscall1(SYS_SLEEP, 10000);
        seconds -= 10;
    }
    if (seconds)
        m4k_syscall1(SYS_SLEEP, seconds * 1000);
    return 0;
}

int usleep(useconds_t usec)
{
    /* Same blocking syscall, millisecond resolution: round up so a
     * sub-tick request still yields one full tick to other tasks
     * instead of returning early via the busy path. */
    unsigned int ms = (unsigned int)(usec / 1000);
    if (usec % 1000)
        ms++;
    if (ms == 0)
        ms = 1;
    while (ms > 10000) {
        m4k_syscall1(SYS_SLEEP, 10000);
        ms -= 10000;
    }
    if (ms)
        m4k_syscall1(SYS_SLEEP, ms);
    return 0;
}
