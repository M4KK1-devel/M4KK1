# arch/ — 多架构占位目录（PLACEHOLDERS，不可构建）

**这些目录不是可工作的架构实现，也不能产出可引导内核。**

## 实证结论（2026-11-21 实测）

在 Arch Linux + gcc 16.2.1 + nasm 3.02 + make 4.4.1 + QEMU 11.0.3 环境中实测：

```
$ make -C arch/arm
boot/entry.asm:21: 错误：no such instruction: `msr cpsr_c, r0'
boot/entry.asm:24: 错误：no such instruction: `ldr sp, =m4k_stack_top'
boot/entry.asm:45: 错误：no such instruction: `bl mkrn_main'
make: *** [Makefile:36：boot/entry.o] 错误 1
```

根因有三处，且都是**结构性的**，不是缺个参数就能修好：

1. **汇编器错配**：`boot/*.asm` 写的是真实 ARM/ARM64/RISC-V/PowerPC 汇编，但
   Makefile 用 `nasm -f elf32`（i386 汇编器）去汇编它们，必然报
   `no such instruction`。
2. **编译标志错配**：`CFLAGS := ... -m32`，对 ARM64 / RISC-V / PowerPC 无意义。
3. **头文件路径不存在**：`-I$(srctree)/sys/src/arch/<arch>/include`，而
   `sys/src/arch/` 下只有 `m4kk1/`（i386）。
4. 另外 `arch/x86_64/Makefile` include 的是
   `../../sys/src/scripts/Makefile.include`，该文件也不存在。

`kernel/kmain.c` 的内容是同质化模板：打印 `✓ ... initialized` 进度行，但没有
真实的 MMU/中断控制器/定时器初始化。例如 `arch/x86/kernel/kmain.c`：

```c
/* TODO: 中断系统初始化 */      mkrn_console_write("   ✓ Interrupt system initialized\n");
/* TODO: 文件系统初始化 */      mkrn_console_write("   ✓ File system initialized\n");
```

## 现行为：显式失败

每个 `arch/<arch>/Makefile` 顶部都加了保护，直接 `make` 会立刻以清晰信息退出，
而不是吐出几十行误导性的汇编错误：

```
$ make -C arch/arm
arch/arm/Makefile:20: *** arch/arm is a placeholder, NOT a bootable target
- see arch/README.md。 停止。
```

确需复现原始失败，可 `make -C arch/arm M4K_ALLOW_STUB_BUILD=1`。

## 真实的 i386 内核在哪里？

唯一真实、可构建、可引导的内核位于 `sys/src/`：

```
sys/src/
  kernel/       # kmain.c, process.c, syscall*.c, signal.c ...
  arch/m4kk1/   # GDT / IDT / timer —— 真正的 x86 初始化
  fs/  mm/  net/  drivers/  copland/
```

构建入口是 `tools/build/build_krn.sh`（32 位保护模式，GRUB 引导），它**不引用**
`arch/` 下的任何目录。

已验证的构建与启动事实（同一环境）：

| 模式 | 构建 | 启动（QEMU i386, 512M） |
| :--- | :--- | :--- |
| `--full` | OK，ISO 34,791,424 B | OK，进入 MDM 图形登录 |
| `--cmd-only` | OK，ISO 33,851,392 B | OK，内核初始化 + 串口登录 |
| `--minimal` | OK，ISO 32,849,920 B | OK，`[MINIMAL] System ready` |
| `--recovery` | OK，ISO 33,914,880 B | OK，内核初始化 |

## 移植到真实架构需要做什么（尚未开始）

以 ARM64 为例，最小可引导移植的工作清单：

1. **引导**：实现 UEFI 或设备树（DTB）入口，替换 Multiboot；解析内存映射与
   UART 基址。
2. **异常向量**：实现 `VBAR_EL1` 向量表、异常分类（IRQ/FIQ/SVC/SError）、
   上下文保存/恢复。
3. **MMU**：4 级页表（`TTBR0_EL1`）、内存属性（MAIR）、identity map 后切换到
   高半区，替换 i386 的平坦地址空间假设。
4. **中断控制器**：GICv2/v3 初始化与 EOI，替换 i386 的 8259A/PIC。
5. **定时器**：ARM generic timer 或平台 timer，替换 PIT。
6. **系统调用 ABI**：`svc #0` + `x8` 调用号，替换 `int 0x80` / `int 0x4D`。
7. **内核公共层抽象**：把 `sys/src/{kernel,fs,mm}` 中的 x86 假设
   （`inb/outb`、`cli/sti`、平坦段、`0x800000` 链接地址）抽成
   `arch_*` 接口——这是一个跨全内核的重构，不是加个目录就能完成的。
8. **工具链**：交叉编译器（`aarch64-linux-gnu-gcc`）+ 目标链接脚本 +
   架构化 `build_krn.sh`。

实测本机交叉编译器全部缺失：

```
MISS arm-none-eabi-gcc / aarch64-linux-gnu-gcc / aarch64-none-elf-gcc
MISS riscv64-linux-gnu-gcc / powerpc-linux-gnu-gcc / i686-linux-gnu-gcc
```

## 构建目标说明

| 目标 | 状态 |
| :--- | :--- |
| `i386` | **真实**，`make iso` 产出可引导 ISO（已实测 4 模式 + 启动） |
| `x86_64 x86 arm arm64 powerpc riscv` | **占位**，显式拒绝构建，不可引导 |

`make list-arch` 会再次提示这一点。`make multarch` 以非零退出码明确告知"只有
i386 已实现"。

---
SPDX-License-Identifier: 4P1-Custom
