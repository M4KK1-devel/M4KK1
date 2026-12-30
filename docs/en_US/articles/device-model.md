# From device to window

[Contents](../../README.md) · [设备到窗口](../../zh_CN/articles/device-model.md)

Trace input from device events to focus and the target window. For missing output inspect buffer commits, composition and adapter routing separately. Check that a workspace switch does not leak keys to the previous window.

    make -C usr/src/sprach

Reference · [docs/copland/spec-event-flow.md](../../copland/spec-event-flow.md)
