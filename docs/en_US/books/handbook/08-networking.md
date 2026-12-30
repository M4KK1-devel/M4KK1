# Network diagnostics

[Contents](../../../README.md) · [网络诊断](../../../zh_CN/books/handbook/08-networking.md)

Inspect the interface inside M4SH. With QEMU default user networking, probe the gateway first. The host can restrict external ICMP. Record the adapter, address and actual replies.

    ifconfig
    ping 10.0.2.2

Reference · [sys/src/net](../../../../sys/src/net)
