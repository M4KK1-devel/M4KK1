# 开发与回归

[目录](../../../README.md) · [Development workflow](../../../en_US/books/handbook/09-development.md)

在 ahead 检查改动。完整构建后运行回归，再按受影响模块补测。记录跳过项和复现方法，提交前检查暂存差异。

    make iso
    make test
    git diff --cached --check

源码与参考 · [CONTRIBUTING.md](../../../../CONTRIBUTING.md)
