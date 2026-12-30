# Kernel diagnostics

[Contents](../../../README.md) · [内核与异常](../../../zh_CN/books/handbook/05-kernel.md)

Inspect serial output in order, from boot through the self-test summary to user process startup. Check for a later panic or exception even when a success marker is present. White-box tests use a separate build.

    make test-selftest

Reference · [sys/src/kernel](../../../../sys/src/kernel)
