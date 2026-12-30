# Display and input

[Contents](../../../README.md) · [显示与输入](../../../zh_CN/books/handbook/07-devices.md)

Start with standard VGA at 800×600. For two displays use the dual-adapter launcher with a full ISO. Verify the phone home screen and external desktop after login, then suspend and resume with Sys+M.

    M4K_DESKTOP_SIZE=800x600 make iso
    python3 tools/senseless.py start output/*-full.iso --windows

Reference · [tools/senseless.py](../../../../tools/senseless.py)
