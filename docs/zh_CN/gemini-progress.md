# 开发交接与复查入口

开始前核对当前分支和未提交改动。保留本地设计源与磁盘。先从[完整构建](../../README.md)建立独立基线，再检查目标模块。

| 任务 | 从哪里开始 | 交接时记录 |
| --- | --- | --- |
| 架构移植 | [支持表](../../arch/README.md) | 目标、工具链、引导与用户态探针 |
| 桌面 | [原生规范](design/ui-guidelines.md) | 分辨率、主题、输入与实际呈现 |
| 外屏 | [Senseless](design/mobile-architecture.md) | 双屏路由、锁定和断开结果 |
| 回归 | [测试矩阵](../../tools/testing/README.md) | 镜像类型、失败、跳过与复现命令 |

历史故障见[审计](design/project-audit-2026-12.md)。当前任务按[重修与扩展](../../GOALS.md)跟踪。
