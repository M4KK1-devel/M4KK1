# 显示与输入

[目录](../../../README.md) · [Display and input](../../../en_US/books/handbook/07-devices.md)

先在 800×600 的标准 VGA 上验证单屏登录。测试外屏时使用双显卡启动器，登录后检查内屏主页与外屏桌面，再检查挂起恢复。

    M4K_DESKTOP_SIZE=800x600 make iso
    python3 tools/senseless.py start output/*-full.iso --windows

源码与参考 · [tools/senseless.py](../../../../tools/senseless.py)
