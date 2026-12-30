# 内核与异常

[目录](../../../README.md) · [Kernel diagnostics](../../../en_US/books/handbook/05-kernel.md)

在串口中按顺序检查引导、内核自测摘要和用户态启动。即使已有成功行，也要检查后续 panic 或异常。白箱测试使用专用构建。

    make test-selftest

源码与参考 · [sys/src/kernel](../../../../sys/src/kernel)
