# 如何判断一次构建能否提交

从仓库根目录执行。先确认磁盘、编译器、GRUB 和 QEMU 可用，保存当前提交、工作区差异、构建模式和串口记录。测试可能共享输出路径，应按顺序运行。

| 改动 | 命令 | 要检查的结果 |
| --- | --- | --- |
| 所有改动 | make iso，make test | 完整镜像、产物、源码检查、宿主测试及 guest 启动。查看 FAIL 和 SKIP |
| 进程或内存 | make test-selftest | 自测汇总 fail=0，串口没有 panic 或异常 |
| ATA、VFS、YAFS | make test-persist | 同一测试盘两次启动，计数从 1 到 2，重挂载可读 |
| 架构 | make check-arch 和对应的 [架构测试](../../arch/README.md) | 无新增通用层裸硬件依赖，各目标单独记录 |
| 窗口与输入 | make -C usr/src/sprach | 完整构建后链接三种布局，再用 desktop_bench.py --help 选择场景 |
| 图标 | bash tools/testing/test_prism.sh，python3 tools/testing/test_week1_icons.py | 对照生成资源、回退路径和原生截图 |

## 手工验证

1. 使用正式镜像启动，记录 QEMU 参数、分辨率和首次可输入画面。大改动连续启动至少三次。
2. 在客体内执行 ls /、who、cat /etc/passwd。只记录判断结果，勿提交账户内容。涉及编译器时核查 pcc -v。
3. 测试 Files 和 Terminal 之间的焦点恢复，分别检查主题切换和空闲重绘。帧率用真实呈现记录计算，注明样本和加速方式。
4. 区分失败、跳过和已通过。回归脚本退出成功后仍要核对跳过项。自测镜像只能在隔离环境中使用。

[回归脚本](test_all.sh) · [桌面驱动](desktop_bench.py) · [双启动测试](test_persist.sh)
