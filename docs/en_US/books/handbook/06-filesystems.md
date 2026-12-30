# Files and persistence

[Contents](../../../README.md) · [文件与持久化](../../../zh_CN/books/handbook/06-filesystems.md)

Path operations go through the VFS. Boot twice on the same test disk and verify that YAFS mounts existing data on the second boot. An in-memory write alone cannot demonstrate persistence.

    make test-persist

Reference · [sys/src/fs/yafs/docs/design.md](../../../../sys/src/fs/yafs/docs/design.md)
