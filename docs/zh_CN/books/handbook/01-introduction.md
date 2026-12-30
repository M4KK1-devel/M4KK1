# 系统组成

[目录](../../../README.md) · [System overview](../../../en_US/books/handbook/01-introduction.md)

i386 是完整桌面目标。GRUB 交接给单体内核，后者初始化设备和文件系统，启动用户空间。MDM 管理登录，Copland 合成窗口，Sprach 处理布局与焦点。

    make list-arch

源码与参考 · [arch/README.md](../../../../arch/README.md)
