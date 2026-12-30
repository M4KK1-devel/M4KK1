# M4KK1 文档 / Documentation

[项目起步](../README.md) · [开发规则](../CONTRIBUTING.md) · [测试矩阵](../tools/testing/README.md) · [架构支持](../arch/README.md)

## 使用手册 / Handbook

- [系统组成](zh_CN/books/handbook/01-introduction.md) · [System overview](en_US/books/handbook/01-introduction.md)
- [构建与首次启动](zh_CN/books/handbook/02-installation.md) · [Build and first boot](en_US/books/handbook/02-installation.md)
- [桌面基本操作](zh_CN/books/handbook/03-basics.md) · [Desktop controls](en_US/books/handbook/03-basics.md)
- [会话与管理](zh_CN/books/handbook/04-system-administration.md) · [Sessions and administration](en_US/books/handbook/04-system-administration.md)
- [内核与异常](zh_CN/books/handbook/05-kernel.md) · [Kernel diagnostics](en_US/books/handbook/05-kernel.md)
- [文件与持久化](zh_CN/books/handbook/06-filesystems.md) · [Files and persistence](en_US/books/handbook/06-filesystems.md)
- [显示与输入](zh_CN/books/handbook/07-devices.md) · [Display and input](en_US/books/handbook/07-devices.md)
- [网络诊断](zh_CN/books/handbook/08-networking.md) · [Network diagnostics](en_US/books/handbook/08-networking.md)
- [开发与回归](zh_CN/books/handbook/09-development.md) · [Development workflow](en_US/books/handbook/09-development.md)

## 专题 / Articles

- [设备到窗口](zh_CN/articles/device-model.md) · [From device to window](en_US/articles/device-model.md)
- [使用 M4SH](zh_CN/articles/shell-m4sh.md) · [Using M4SH](en_US/articles/shell-m4sh.md)
- [用户身份与登录](zh_CN/articles/user-identity.md) · [Identity and login](en_US/articles/user-identity.md)
- [YAFS 写回路径](zh_CN/articles/yafs-internals.md) · [YAFS write path](en_US/articles/yafs-internals.md)

## 接口与设计

- 4P1 的 [调用号](../sys/src/include/m4k_syscall.h)、[原生分派](../sys/src/kernel/syscall_m4k.c) 和 [用户态包装](../m4sh/m4sh.h) 需按同一版本核对。
- Copland 的 [对象](copland/spec-protocol.md)、[编码](copland/spec-wire-format.md) 与 [事件](copland/spec-event-flow.md) 分开查阅。
- [桌面规范](zh_CN/design/ui-guidelines.md) · [移动端与外屏](zh_CN/design/mobile-architecture.md) · [Zig 边界](zig-standard.md) · [内存设计](design/mmu-plan.md)
- [路线图](../GOALS.md) · [审计记录](zh_CN/design/project-audit-2026-12.md) · [历史周报](weekly_reports.md)

中文 man 源在 zh_CN/man，英文版在 en_US/man。构建时生成嵌入式中文手册，修改后应重新构建并在客体内检查排版。
