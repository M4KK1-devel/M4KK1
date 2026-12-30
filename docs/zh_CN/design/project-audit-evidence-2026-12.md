# 审计复现与证据边界

从[原报告](project-audit-2026-12.md)选定问题，记录源码版本并在独立目录复现。区分注册表静态统计、宿主测试和客体运行结果。

以下内容按历史记录保存。原始照片留在本地，文中的进度仅对应记录时点。

## 源码范围

基于本地 `ahead` 的已跟踪和未忽略新增文件，剔除已删除项。按路径排序，将相对路径、分隔符和文件内容摘要依次计入范围指纹。

先按目录和扩展名筛出 704 份文件，再对发布路径、故障点和手稿功能做针对性核查。指纹为 `55dee4ec62eddf3190822070d6fa6b2016d493e5c86f0f84139903a51a66d268`。

| 目录 | 文件数 | 行数 |
| --- | ---: | ---: |
| `.github/` | 1 | 215 |
| `include/` | 3 | 54 |
| `init/` | 3 | 93 |
| `m4sh/` | 14 | 5,154 |
| `pkg/` | 3 | 843 |
| `scripts/` | 3 | 266 |
| `sys/` | 154 | 42,099 |
| `tools/` | 277 | 27,685 |
| `usr/` | 246 | 73,929 |

扩展名含 `.asm`、`.c`、`.h`、`.inc`、`.ld`、`.py`、`.s`、`.sh`、`.yml`、`.zig`。上游 `pcc-*`、`make-*` 导入树与本机生成物单独排除。根 Makefile、文档、设计手稿、版本文件和构建结果作为对照材料。

## 系统调用注册核对

在 i386 的两个主头和 video.h 中枚举十六进制编号，并核对 syscall.c、syscall_m4k.c、syscall_net.c 的显式注册。按完整构建计算，图形调用另受 M4K_FULL 控制。空缺包含预留编号，已注册的处理器仍可能只实现一部分。

### M4K_SYS_ · 83 个编号，72 个显式注册，11 个缺口

[编号定义](../../../sys/src/include/m4k_syscall.h)

| 编号 | 缺少显式注册的名称 |
| --- | --- |
| `0x4d00000b` | `M4K_SYS_OPEN` |
| `0x4d00000c` | `M4K_SYS_CLOSE` |
| `0x4d00000d` | `M4K_SYS_EXEC` |
| `0x4d00000e` | `M4K_SYS_MMAP` |
| `0x4d00000f` | `M4K_SYS_MUNMAP` |
| `0x4d000010` | `M4K_SYS_MEMINFO` |
| `0x4d000011` | `M4K_SYS_IOCTL` |
| `0x4d000012` | `M4K_SYS_FCNTL` |
| `0x4d000013` | `M4K_SYS_SELECT` |
| `0x4d000014` | `M4K_SYS_POLL` |
| `0x4d000015` | `M4K_SYS_EPOLL` |

**libc 编号冲突** · [unistd.c](../../../usr/src/lib/m4k_libc/unistd.c) 的六个 0x4D 包装常量与内核命名不一致。

| libc 包装 | 编号 | 内核声明 |
| --- | --- | --- |
| `UNLINK` (L49) | `0x4d000015` | `EPOLL` |
| `RMDIR` (L50) | `0x4d000013` | `SELECT` |
| `CHDIR` (L51) | `0x4d000011` | `IOCTL` |
| `GETCWD` (L52) | `0x4d000010` | `MEMINFO` |
| `PIPE` (L53) | `0x4d000028` | `CHMOD` |
| `DUP2` (L54) | `0x4d00002a` | `ACCESS` |

### M4K_SC_ · 150 个编号，67 个显式注册，83 个缺口

[编号定义](../../../sys/src/include/syscall.h)

| 编号 | 缺少显式注册的名称 |
| --- | --- |
| `0x0c` | `M4K_SC_MMAP` |
| `0x0d` | `M4K_SC_MUNMAP` |
| `0x0e` | `M4K_SC_MPROTECT` |
| `0x0f` | `M4K_SC_MSYNC` |
| `0x14` | `M4K_SC_LINK` |
| `0x17` | `M4K_SC_STAT` |
| `0x18` | `M4K_SC_FSTAT` |
| `0x19` | `M4K_SC_LSTAT` |
| `0x1d` | `M4K_SC_UTIME` |
| `0x1f` | `M4K_SC_TIMES` |
| `0x26` | `M4K_SC_SETEUID` |
| `0x27` | `M4K_SC_SETEGID` |
| `0x29` | `M4K_SC_DUP` |
| `0x2b` | `M4K_SC_SELECT` |
| `0x2c` | `M4K_SC_POLL` |
| `0x2d` | `M4K_SC_EPOLL_CREATE` |
| `0x2e` | `M4K_SC_EPOLL_CTL` |
| `0x2f` | `M4K_SC_EPOLL_WAIT` |
| `0x3a` | `M4K_SC_SETSOCKOPT` |
| `0x3b` | `M4K_SC_GETSOCKOPT` |
| `0x3c` | `M4K_SC_IOCTL` |
| `0x3d` | `M4K_SC_FCNTL` |
| `0x3e` | `M4K_SC_READDIR` |
| `0x3f` | `M4K_SC_TELLDIR` |
| `0x40` | `M4K_SC_SEEKDIR` |
| `0x41` | `M4K_SC_CLOSEDIR` |
| `0x42` | `M4K_SC_OPENDIR` |
| `0x43` | `M4K_SC_MKNOD` |
| `0x44` | `M4K_SC_MKFIFO` |
| `0x45` | `M4K_SC_TRUNCATE` |
| `0x46` | `M4K_SC_FTRUNCATE` |
| `0x48` | `M4K_SC_SYNC` |
| `0x49` | `M4K_SC_FSYNC` |
| `0x4a` | `M4K_SC_FDATASYNC` |
| `0x4b` | `M4K_SC_MLOCK` |
| `0x4c` | `M4K_SC_MUNLOCK` |
| `0x4d` | `M4K_SC_MLOCKALL` |
| `0x4e` | `M4K_SC_MUNLOCKALL` |
| `0x4f` | `M4K_SC_NANOSLEEP` |
| `0x50` | `M4K_SC_CLOCK_GETTIME` |
| `0x51` | `M4K_SC_CLOCK_SETTIME` |
| `0x52` | `M4K_SC_CLOCK_GETRES` |
| `0x53` | `M4K_SC_SCHED_YIELD` |
| `0x54` | `M4K_SC_SCHED_SETSCHEDULER` |
| `0x55` | `M4K_SC_SCHED_GETSCHEDULER` |
| `0x56` | `M4K_SC_SCHED_SETPARAM` |
| `0x57` | `M4K_SC_SCHED_GETPARAM` |
| `0x58` | `M4K_SC_SCHED_SETAFFINITY` |
| `0x59` | `M4K_SC_SCHED_GETAFFINITY` |
| `0x5a` | `M4K_SC_PRLIMIT64` |
| `0x5b` | `M4K_SC_GETRUSAGE` |
| `0x5c` | `M4K_SC_GETTIMEOFDAY` |
| `0x5e` | `M4K_SC_ADJTIMEX` |
| `0x5f` | `M4K_SC_TIMER_CREATE` |
| `0x60` | `M4K_SC_TIMER_DELETE` |
| `0x61` | `M4K_SC_TIMER_SETTIME` |
| `0x62` | `M4K_SC_TIMER_GETTIME` |
| `0x63` | `M4K_SC_TIMER_GETOVERRUN` |
| `0x65` | `M4K_SC_TKILL` |
| `0x66` | `M4K_SC_TGKILL` |
| `0x67` | `M4K_SC_SIGACTION` |
| `0x68` | `M4K_SC_SIGPROCMASK` |
| `0x69` | `M4K_SC_SIGPENDING` |
| `0x6a` | `M4K_SC_SIGSUSPEND` |
| `0x6b` | `M4K_SC_SIGTIMEDWAIT` |
| `0x6c` | `M4K_SC_SIGRETURN` |
| `0x6e` | `M4K_SC_KEXEC_LOAD` |
| `0x6f` | `M4K_SC_EXIT_GROUP` |
| `0x70` | `M4K_SC_WAIT4` |
| `0x71` | `M4K_SC_CLONE` |
| `0x72` | `M4K_SC_VFORK` |
| `0x74` | `M4K_SC_SEMGET` |
| `0x75` | `M4K_SC_SEMOP` |
| `0x76` | `M4K_SC_SEMCTL` |
| `0x77` | `M4K_SC_SEMTIMEDOP` |
| `0x78` | `M4K_SC_MSGGET` |
| `0x79` | `M4K_SC_MSGSND` |
| `0x7a` | `M4K_SC_MSGRCV` |
| `0x7b` | `M4K_SC_MSGCTL` |
| `0x7c` | `M4K_SC_SHMGET` |
| `0x7d` | `M4K_SC_SHMAT` |
| `0x7e` | `M4K_SC_SHMDT` |
| `0x7f` | `M4K_SC_SHMCTL` |

## 重建与复现步骤

在 WSL Linux 文件系统的独立目录展开当前工作区的源码副本。排除现有输出、对象缓存、忽略文件和设计素材，保留未跟踪源码。复制时给脚本设置可执行权限。宿主为 GCC 16.2.1、QEMU 11.0.3，用户态优先使用本机交叉 PCC。以下命令在副本中运行。

首次运行 `make iso` 与 `make test` 暴露缺失归档。为继续检查，在副本内手动编译运行库与五个对象。此时再次构建可观察到缺失 crt0.o。最后补上启动对象再运行门禁。

```bash
export PATH="$HOME/.local/bin:$PATH"
lib=usr/src/lib/m4k_libc
i386-pc-m4kk1-pcc -I$lib/include -c $lib/pcc_runtime.c -o $lib/pcc_runtime.o
ar rcs $lib/libpcc.a $lib/pcc_runtime.o
objdump -dr $lib/pcc_runtime.o
for part in stdio string stdlib unistd errno
do
    i386-pc-m4kk1-pcc -ffreestanding -nostdlib -nostdinc -m32 -mno-sse -std=gnu99 \
        -fno-stack-protector -fno-pic -fno-pie -Isys/src/include -Iinclude \
        -Isys/src/arch/m4kk1/include -Im4sh -I$lib/include \
        -c $lib/$part.c -o $lib/${part}_pcc.o
done
as --32 $lib/crt0.s -o $lib/crt0.o
make iso
make test
make test-selftest
make test-persist
```

正式版先运行 `make iso`，在切换构建模式前用 2048、3072、4096 三个内存档位各启动一次，观察 24 秒串口。无盘对照改用 full-test ISO、2048 MiB 和 `-nic none`。白箱标准路径由脚本创建临时 ATA 磁盘。

```bash
qemu-system-i386 -cdrom output/m4kk1_*-full.iso -m 4096 -vga std -display none -serial stdio -monitor none -no-reboot
```

## 四项新增检查

在第三份独立副本中把下列块插入 [selftest.c](../../../sys/src/kernel/selftest.c) 的 week3-yafs-atomic 判定结束后、句柄测试前。沿用该作用域已有的事务声明。运行 `bash tools/build/build_krn.sh --full-test`，再运行 `bash tools/testing/test_selftest.sh`。先单独跑 A/B 覆盖实验，再加入 ProcFS 和 socket。两轮回滚结果相同。探针使用新建的临时测试盘。

```c
        {
            int first_bad = -1, first_err = -1;
            for (int i = 0; i < 40; ++i) {
                int fd = mkrn_vfs_open("/proc/tlb", M4K_O_RDONLY);
                char data[80];
                int read_rc = mkrn_vfs_read(fd, data, sizeof data);
                int close_rc = mkrn_vfs_close(fd);
                if ((read_rc <= 0 || close_rc != 0) && first_bad < 0) {
                    first_bad = i + 1;
                    first_err = fd;
                }
            }
            mkrn_console_write("SELFTEST AUDIT proc first bad call=");
            mkrn_console_write_dec(first_bad);
            mkrn_console_write(" fd=");
            mkrn_console_write_dec(first_err);
            mkrn_console_write("\n");
            if (first_bad > 0) st_bad("audit-proc", "read or close");
            else st_ok("audit-proc");
            int sock = mkrn_sock_create(M4K_AF_INET, M4K_SOCK_DGRAM, M4K_IPPROTO_UDP);
            if (sock < 0) st_bad("audit-sock", "setup");
            else {
                int closed = mkrn_vfs_close(sock);
                int leaked = mkrn_sock_close(sock) == 0;
                if (closed != 0 || leaked) st_bad("audit-sock", "VFS close did not release socket");
                else st_ok("audit-sock");
            }
        }
        {
            extern int mkrn_yafs_snap_create(const char *);
            extern int mkrn_yafs_snap_restore(int);
            const char *path = "/audit-byte";
            char value = '?';
            int fd = mkrn_vfs_open(path, M4K_O_CREAT | M4K_O_WRONLY | M4K_O_TRUNC);
            int ok = fd >= 0 && mkrn_vfs_write(fd, "A", 1) == 1;
            if (fd >= 0) mkrn_vfs_close(fd);
            int snap = mkrn_yafs_snap_create("audit");
            ok = ok && snap >= 0 && mkrn_yafs_tx_begin() == 0;
            fd = mkrn_vfs_open(path, M4K_O_WRONLY);
            ok = ok && fd >= 0 && mkrn_vfs_write(fd, "B", 1) == 1;
            if (fd >= 0) mkrn_vfs_close(fd);
            ok = ok && mkrn_yafs_tx_abort() == 0;
            fd = mkrn_vfs_open(path, M4K_O_RDONLY);
            ok = ok && fd >= 0 && mkrn_vfs_read(fd, &value, 1) == 1;
            if (fd >= 0) mkrn_vfs_close(fd);
            if (!ok) st_bad("audit-abort", "setup or I/O failed");
            else if (value != 'A') st_bad_hex("audit-abort", 'A', value);
            else st_ok("audit-abort");
            ok = ok && mkrn_yafs_snap_restore(snap) == 0;
            value = '?';
            fd = mkrn_vfs_open(path, M4K_O_RDONLY);
            ok = ok && fd >= 0 && mkrn_vfs_read(fd, &value, 1) == 1;
            if (fd >= 0) mkrn_vfs_close(fd);
            if (!ok) st_bad("audit-restore", "setup or I/O failed");
            else if (value != 'A') st_bad_hex("audit-restore", 'A', value);
            else st_ok("audit-restore");
        }
```

### 本次串口摘录

```text
SELFTEST PASS week3-yafs-atomic
SELFTEST AUDIT proc first bad call=25 fd=1024
SELFTEST FAIL audit-proc read or close
SELFTEST FAIL audit-sock VFS close did not release socket
SELFTEST FAIL audit-abort want=0x41 got=0x42
SELFTEST FAIL audit-restore want=0x41 got=0x42
SELFTEST PASS week3-libns-handles
SELFTEST SUMMARY pass=38 fail=4
```

脚本末尾的 `FAIL (2 checks)` 统计的是两个外层判断失败。内核摘要的 `fail=4` 才是失败用例数。

### 无盘 full-test 对照

```text
SELFTEST SKIP persist-no-disk (RAM backing store)
SELFTEST FAIL persist-write open failed
SELFTEST FAIL dynlink-m4ll-vfs load_library failed
SELFTEST FAIL sysbus-bypass-vfs bypass VFS copy mismatch
SELFTEST SUMMARY pass=34 fail=3
```

### 正式版 4096 MiB 启动

```text
Total memory: 24512 KB
Free memory: 0 KB
ERROR: M4KK1 requires at least 2 GiB RAM (got 23 MiB). Halting.
=== KERNEL PANIC ===
```
