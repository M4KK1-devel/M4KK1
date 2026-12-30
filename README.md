# M4KK1

M4KK1 是采用 4P1 接口的类 UNIX 操作系统。完整系统以 i386 保护模式运行，从 GRUB 进入单体内核，提供 M4SH、YAFS、Copland 合成器和 Sprach 桌面。当前 [VERSION](VERSION) 为 0.0.1 alpha1，构建号 23。实验架构的覆盖范围见[支持表](arch/README.md)。

[中文手册 / English handbook](docs/README.md) · [路线图](GOALS.md) · [参与开发](CONTRIBUTING.md) · [验证方法](tools/testing/README.md)

## 从源码启动

在 Linux 或 WSL 2 中运行。准备支持 -m32 的 GCC、binutils、NASM、Make、Python 3、GRUB 的 i386 PC 模块与 grub-mkrescue、xorriso、mtools、xxd 和 QEMU 7 以上版本。在 Ubuntu 上可用 gcc-multilib 提供 32 位编译支持。图形会话需要可用的显示服务。

    make iso
    ls -lt output/*-full.iso
    qemu-system-i386 -cdrom output/*-full.iso -m 4096 -vga std -serial stdio

示例假定只匹配一个完整镜像。有多个文件时请填入本次生成的确切路径。客体最低 2048 MiB，推荐 4096 MiB。首次启动按 MDM 提示配置账户。使用 Ctrl+Alt+T 打开终端，尝试 who、ls / 和 man ls。

## 选择启动方式

| 使用场景 | 在项目根目录执行 |
| --- | --- |
| 默认完整镜像 | `make iso` |
| 指定桌面尺寸 | `M4K_DESKTOP_SIZE=1280x800 make iso`，另支持 800x600 与 1024x768 |
| 串口、精简或恢复 | `make iso ISO_MODE_ARGS=--cmd-only`，也可选 --minimal 或 --recovery |
| 双显示器 | `python3 tools/senseless.py start output/*-full.iso --windows` |
| 内核白箱验收 | `make test-selftest` |

双显示器模式在手机端登录后显示外屏桌面，Sys+M 挂起或恢复，Sys+L 锁定。当前验证环境为 QEMU 双显卡。详见[移动端与外屏](docs/zh_CN/design/mobile-architecture.md)。

**禁止分发 --full-test 镜像。** 该模式编入固定测试口令和自测逻辑。保留数据需为虚拟机单独配置持久磁盘。验证写回时使用可丢弃的测试盘。

## 从哪里开始读代码

| 模块 | 入口 |
| --- | --- |
| 启动与打包 | [构建脚本](tools/build/build_krn.sh)、[内核初始化](sys/src/init) |
| 进程与系统调用 | [内核](sys/src/kernel)、[用户态包装](m4sh/m4sh.h) |
| 存储 | [YAFS](sys/src/fs/yafs/docs/design.md) |
| 图形 | [Copland](sys/src/copland)、[Sprach](usr/src/sprach)、[应用](usr/src/cmd) |

提交前运行 `make test`。检查末尾汇总、跳过项和串口异常，再按修改范围追加专项测试。不要将个人磁盘、测试口令、生成镜像或串口原始账户信息纳入补丁。
