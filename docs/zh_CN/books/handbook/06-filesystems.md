# 文件与持久化

[目录](../../../README.md) · [Files and persistence](../../../en_US/books/handbook/06-filesystems.md)

路径操作经 VFS 分派。要验证 YAFS，使用同一块测试盘启动两次，核对第二次能重新挂载并读回数据。内存盘成功不能证明写回成功。

    make test-persist

源码与参考 · [sys/src/fs/yafs/docs/design.md](../../../../sys/src/fs/yafs/docs/design.md)
