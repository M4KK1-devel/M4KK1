# YAFS 写回路径

[目录](../../README.md) · [YAFS write path](../../en_US/articles/yafs-internals.md)

B 树分裂可能改变根块。VFS 写入后必须通过 mkrn_yafs_dev_set_root 更新设备记录。排查跨启动丢失时比较内存根、磁盘根和重挂载后的查询结果。

    make test-persist

源码与参考 · [tools/testing/test_persist.sh](../../../tools/testing/test_persist.sh)
