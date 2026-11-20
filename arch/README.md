# arch/ — 多架构占位目录（PLACEHOLDERS）

**这些目录不是可工作的一架构内核实现。**

`arch/{arm,arm64,powerpc,riscv,x86,x86_64}/` 中的 `kernel/kmain.c`、`boot/entry.asm`、
`mm/paging.asm` 等文件，是由同一模板批量复制出的**同质化桩**：它们打印
`✓ ... initialized` 之类的进度行，但并不包含对应架构的真正初始化逻辑，也不会
产出可引导的内核镜像。例如 `arch/x86/kernel/kmain.c` 中：

```c
/* TODO: 中断系统初始化 */      mkrn_console_write("   ✓ Interrupt system initialized\n");
/* TODO: 文件系统初始化 */      mkrn_console_write("   ✓ File system initialized\n");
```

## 真实的 i386 内核在哪里？

唯一真实、可构建、可引导的内核位于：

```
sys/src/            # 内核源码树
  kernel/           # kmain.c, process.c, syscall*.c, signal.c ...
  arch/m4kk1/       # GDT/IDT/timer —— 真正的 x86 初始化
  fs/  mm/  net/  drivers/  copland/
```

构建入口是 `tools/build/build_krn.sh`（32 位保护模式，GRUB 引导）。它**不引用**
`arch/` 下的任何目录。

## 构建目标说明

| 目标 | 状态 |
| :--- | :--- |
| `i386` | **真实**，`make iso` 可产出可引导 ISO |
| `x86_64 x86 arm arm64 powerpc riscv` | **占位**，仅源码模板，不可引导 |

`make list-arch` 会再次提示这一点。若后续要真正移植到其他架构，需要在这些
目录中实现各自的引导、分页/MMU、中断控制器与定时器，并把 `build_krn.sh` 的
`-m32`/`elf32` 流程参数化——这是一项独立的、较大的工程，尚未开始。

---
SPDX-License-Identifier: 4P1-Custom
