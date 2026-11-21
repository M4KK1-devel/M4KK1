# M4KK1 测试套件

## 目录结构

```
tools/testing/
├── README.md               # 本文件
├── test_all.sh             # 回归套件入口（make test）
├── test_selftest.sh        # S5/S6 白箱断言（make test-selftest）
├── test_persist.sh         # S6 跨重启持久化（make test-persist）
├── test_amd64.sh           # S4 amd64 启动断言（make test-amd64）
├── target/                 # 目标机测试 (在 M4KK1 上运行)
│   ├── run_all.sh          # 入口：执行所有测试
│   ├── lib/
│   │   └── test_util.m4sh  # 通用测试函数
│   ├── syscall/            # 系统调用测试
│   ├── fs/                 # 文件系统测试
│   ├── proc/               # /sys/proc 测试
│   └── stress/             # 压力测试
├── host/                   # 宿主机测试 (在 WSL/Linux 上运行)
│   ├── check_arch_purity.sh    # S0 架构纯度闸门（make check-arch）
│   ├── arch_purity_baseline.txt# 该闸门的基线（只减不增）
│   ├── check_elf.py        # ELF 格式检查
│   ├── check_style.sh      # C 代码风格检查
│   └── qemu_runner.sh      # QEMU 自动化测试
└── fixtures/               # 测试数据文件
```

## 使用方法

### 在 M4KK1 上运行测试

```sh
cd /tools/testing/target
sh run_all.sh
```

### 在宿主机上运行测试

```sh
cd tools/testing/host
./check_style.sh
./check_arch_purity.sh            # 架构无关层不得新增裸 x86 构造
./check_elf.py ../../m4kk1.krn
./qemu_runner.sh
```

### 白箱验收（S4/S5/S6）

三者都以「启动 QEMU → 读串口日志 → 断言 → 一旦看到 summary 立刻关掉 VM」
的方式工作，因此几秒内完成，而不是等满超时。

```sh
make test-selftest    # 15 项：FS 探测 / brk / nice / spawn / 持久计数
make test-persist     # 同一磁盘两次启动，文件系统必须存活
make test-amd64       # 20 项：CPUID / EFER / 分页 / PIT / LAPIC / #PF
```

断言本身编译进内核（`-DM4K_SELFTEST`）：
`sys/src/kernel/selftest.c`（i386）与 `sys/src/arch/amd64/kmain64.c`（amd64）。
它们走的是系统真正使用的代码路径，不是外部探针，因此属于白箱测试。

判定规则（三个脚本一致）：

- 必须出现 `SELFTEST SUMMARY ... fail=0`（或 `AMD64 SELFTEST SUMMARY ... fail=0`）
- 不得出现任何 `SELFTEST FAIL`
- 不得出现 `KERNEL PANIC` 或 `[EXC]`
- 关键正向标记必须存在（例如 `YAFS DEV: 32-block round-trip OK`、
  `Existing YAFS found`、`long mode`）

缺少 QEMU 时脚本输出 `SKIP` 并返回 0，**不**会把未执行的检查算作通过。
