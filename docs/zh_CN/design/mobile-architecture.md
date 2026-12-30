# 手机主页与 Senseless 外接桌面

## 双显示器工作流

手机提供运算、存储和登录会话。内屏保留手机主页，外接显示器承载 Sprach 窗口桌面。当前在 QEMU 中通过主 VGA 与 secondary-vga 验证，两屏共享一套键鼠。准备好唯一的完整镜像后，在有图形环境的 Linux 或 WSL 中运行以下命令。

    python3 tools/senseless.py start output/*-full.iso --windows

| 操作 | 内屏与外屏的预期行为 |
| --- | --- |
| 启动未登录 | 内屏显示 MDM，外屏清黑 |
| 登录 | 保持手机主页，外屏进入桌面，Sys+E 启动 Files |
| Sys+M | 挂起外屏并恢复手机输入，再按一次恢复外屏 |
| Sys+L | 锁定会话，手机端重新验证后才可恢复 |

单显卡布局预览只能检查尺寸。真实接口热插拔、独立触控和无线设备发现需要实机证据。

## 包与应用可见性

在客体内使用可信程序验证双端包。安装会写入当前环境，请在测试盘上进行。

    ccf --universal /bin/calcg -o /tmp/dual.prog
    senseless install /tmp/dual.prog

双端包分别检查手机和外屏入口。仅含桌面版本的包应只在桌面列出。格式校验不能证明来源可信。重启后检查安装记录时须挂载同一数据盘。

## 共享与隔离

剪贴板、存储和 Bypass 以手机账户为边界。tweak-chain 的调试请求与普通桌面输入分别验收。独立设备名采用手机名称加 Senseless 后缀。蓝牙独立连接与锁定时撤销调试权限都要在对应硬件和服务可用时单独检查。

[启动器](../../../tools/senseless.py) · [移动交互演示](m4kk1-mobile-demo.html) · [里程碑](milestones-rework-expansion.md)
