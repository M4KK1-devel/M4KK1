# 用户身份与登录

[目录](../../README.md) · [Identity and login](../../en_US/articles/user-identity.md)

who 用于了解会话。核验权限时还要检查执行操作的进程身份和系统调用返回值。错误口令不得进入桌面，测试日志应隐藏账户敏感数据。

    who

源码与参考 · [sys/src/kernel/syscall_m4k.c](../../../sys/src/kernel/syscall_m4k.c)
