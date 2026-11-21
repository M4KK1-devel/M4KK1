# arch/ — 多架构说明（占位目录已在 S0 删除）

## 现状

这里**不再有任何架构代码**。历史上 `arch/{arm,arm64,powerpc,riscv,x86,x86_64}`
是一组"看起来有多架构"的占位树：它们用 i386 的 `nasm -f elf32` 去汇编 ARM /
RISC-V 汇编，`CFLAGS` 写死 `-m32`，`kernel/kmain.c` 只是打印 `✓ ... initialized`
的模板而没有真实的 MMU / 中断控制器 / 定时器初始化。

S0（基座可信）把它们整棵删除了，理由：

- 它们**从未**能产出可引导内核，留着只会让"多架构 OS"成为不实陈述；
- 它们会污染 `grep`、IDE 索引和任何"这个符号在哪定义"的判断；
- 真正的多架构基础是**接口抽象**，不是同名目录。

现在真实的架构后端都放在内核树里：

```
sys/src/arch/
  m4kk1/     # i386 32 位保护模式：GDT / IDT / PIT / ISR —— 出货产品
  amd64/     # x86-64 long mode：boot / isr / paging / kmain64 —— S4
```

## 两个真实目标

| 目标 | 状态 | 构建入口 | 产物 |
| :--- | :--- | :--- | :--- |
| **i386** | 真实，出货 | `tools/build/build_krn.sh` | `output/m4kk1_*.iso` / `.krn`（含全部 32 位用户态） |
| **amd64** | 真实，S4 内核 | `tools/build/build_amd64.sh` | `output/m4kk1_*-amd64.iso` / `.krn`（仅内核） |

### amd64 的明确边界

amd64 后端**有意不链接 32 位用户态**：

- 用户态 ABI 是 `int 0x80` / `int 0x4D` + 固定链接地址（`0x600000` copland、
  `0x800000` m4sh/mdm、`0xC00000` terminal …），这些在 64 位下不成立；
- 因此 amd64 目前是一个**能真正进入 long mode、开 4 级分页、接管中断、
  跑完 20 项白盒断言**的内核，而不是一套可日用的桌面。

已实现并在 QEMU 中验证的能力：

| 项目 | 实现 |
| :--- | :--- |
| 引导 | Multiboot1（GRUB legacy `multiboot`），`0x1BADB002` + flags 3 |
| 长模式 | CR4.PAE → EFER.LME → CR0.PG → far jump `0x08:long_mode` |
| 分页 | PML4 / 1×PDPT / 4×PD，2 MiB 大页，identity map 前 4 GiB |
| 中断 | 256 项 IDT，向量 0–31 + 32(PIT) + 48(APIC) + 255，`iretq` 返回 |
| 中断控制器 | PIC 重映射到 0x20/0x28；探测 LAPIC / IOAPIC 存在性 |
| 定时器 | PIT 100 Hz |
| CPUID | vendor / leaf 0x80000000 探测 |
| 测试 | `AMD64 SELFTEST` 20 项，`tools/testing/test_amd64.sh` 断言 `fail=0` |

## 推迟的目标

`arm`（主线）、`arm64`、`riscv`（开发用）按用户决定**先放一放**。
移植一份最小可引导后端需要做的事（不是加个目录就能完成）：

1. **引导**：UEFI 或设备树（DTB）入口，替换 Multiboot；解析内存映射与 UART 基址。
2. **异常向量**：`VBAR_EL1` 向量表、异常分类（IRQ/FIQ/SVC/SError）、上下文保存/恢复。
3. **MMU**：4 级页表（`TTBR0_EL1`）、`MAIR` 内存属性、identity map 后切高半区，
   替换 i386 的平坦地址空间假设。
4. **中断控制器**：GICv2/v3 初始化与 EOI，替换 8259A / LAPIC。
5. **定时器**：ARM generic timer 或平台 timer，替换 PIT。
6. **系统调用 ABI**：`svc #0` + `x8` 调用号，替换 `int 0x80` / `int 0x4D`。
7. **内核公共层抽象（S1 HAL）**：把 `sys/src/{kernel,fs,mm}` 里的 x86 假设
   （`inb/outb`、`cli/sti`、平坦段、固定链接地址）抽成 `arch_*` 接口。
   这是跨全内核的重构，也是 ARM 后端真正的前置条件。
8. **工具链**：交叉编译器 + 目标链接脚本 + 架构化构建脚本。

## 架构纯度闸门（S0）

因为 HAL 抽象（S1）还没做，当前用一道**只减不增**的闸门防止债务扩散：

```
tools/testing/host/check_arch_purity.sh          # 检查
tools/testing/host/check_arch_purity.sh --list   # 列出全部命中
```

它扫描架构无关层（`sys/src/kernel`、`fs`、`mm`、`net` 中的非驱动部分、
`usr/` 等）里的裸 x86 构造（`__asm__`、`inb/outb/cli/sti/hlt/rdmsr/wrmsr/
lgdt/lidt/lcr3`），与 `arch_purity_baseline.txt` 比对：

- 基线内允许存在（历史债务，44 处 / 7 文件）；
- **新增即失败**，除非把该文件加进豁免清单或真的抽成 HAL。

硬件层天然豁免：`sys/src/arch/*`、`sys/src/kernel/drivers/*`、
`sys/src/drivers/*`、`sys/src/kernel/video/*`、`sys/src/net/e1000.c`。

CI 已经在 `test` job 里把它作为阻塞步骤执行。

---

SPDX-License-Identifier: 4P1-Custom
