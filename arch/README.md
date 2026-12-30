# 架构支持与测试边界

根目录 arch 只存说明。后端位于 [sys/src/arch](../sys/src/arch)，可通过 make list-arch 查看目标。按需要单独构建。

| 目标 | 构建 | 验证范围 |
| --- | --- | --- |
| i386 | make iso | GRUB、32 位内核和用户态、图形桌面，运行 make test |
| amd64 | make kernel-amd64 | 长模式内核，运行 make test-amd64 |
| aarch64 / arm64 | make kernel-aarch64 | QEMU virt 与 EL0 试验，运行 make test-aarch64 |
| riscv64 / riscv | make kernel-riscv64 | QEMU virt 与 U 模式试验，运行 make test-riscv64 |

i386 程序依赖固定链接地址和 int 0x80、int 0x4D 调用约定。跨架构验证需要逐项检查入口、寄存器传参、指针宽度和加载器。单个用户态探针成功只证明该探针覆盖的路径。

amd64 交接阶段必须保留 -mno-sse、-mno-sse2、-mno-mmx 和 -mgeneral-regs-only。通用层新增硬件操作应通过 HAL，并运行 make check-arch。旧的 32 位 ARM 占位目录已移除。
