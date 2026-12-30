# 构建与首次启动

[目录](../../../README.md) · [Build and first boot](../../../en_US/books/handbook/02-installation.md)

在 Linux 或 WSL 根目录构建。将下例中的 ISO 换成 output 下本次生成的完整镜像。首次使用按屏幕提示设置账户。光盘不保存会话，持久化测试使用独立测试盘。

    make iso
    qemu-system-i386 -m 4096 -vga std -serial stdio -cdrom output/*-full.iso

源码与参考 · [tools/build/build_krn.sh](../../../../tools/build/build_krn.sh)
