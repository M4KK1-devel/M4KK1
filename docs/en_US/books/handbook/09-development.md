# Development workflow

[Contents](../../../README.md) · [开发与回归](../../../zh_CN/books/handbook/09-development.md)

Work on ahead. Build the full image and run regressions, then add tests for affected modules. Record skipped cases and reproduction steps. Inspect the staged diff before committing.

    make iso
    make test
    git diff --cached --check

Reference · [CONTRIBUTING.md](../../../../CONTRIBUTING.md)
