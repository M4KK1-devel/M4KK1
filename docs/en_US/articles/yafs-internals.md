# YAFS write path

[Contents](../../README.md) · [YAFS 写回路径](../../zh_CN/articles/yafs-internals.md)

A B-tree split can change the root block. The VFS write path must persist the current root through mkrn_yafs_dev_set_root. Compare the in-memory root, disk root and lookup after remount when investigating data loss.

    make test-persist

Reference · [tools/testing/test_persist.sh](../../../tools/testing/test_persist.sh)
