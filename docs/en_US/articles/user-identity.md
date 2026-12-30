# Identity and login

[Contents](../../README.md) · [用户身份与登录](../../zh_CN/articles/user-identity.md)

Use who to inspect sessions. To diagnose permissions, also check the calling process identity and syscall result. A failed password must leave the desktop inaccessible. Redact account details in test logs.

    who

Reference · [sys/src/kernel/syscall_m4k.c](../../../sys/src/kernel/syscall_m4k.c)
