# 网络诊断

[目录](../../../README.md) · [Network diagnostics](../../../en_US/books/handbook/08-networking.md)

在 M4SH 检查接口地址。使用 QEMU 默认用户网络时可先试网关，外部 ICMP 可能受宿主限制。记录网卡型号、地址和实际回复。

    ifconfig
    ping 10.0.2.2

源码与参考 · [sys/src/net](../../../../sys/src/net)
