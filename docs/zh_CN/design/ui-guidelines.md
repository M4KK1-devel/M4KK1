# 原生桌面界面规范

布局与交互以手稿为先。[交互演示](m4kk1-system-demo.html)用于比较材质和间距，最终检查使用原生画面。

| 属性 | 浅色 | 深色 |
| --- | --- | --- |
| 桌面 | #EEF3F9 | #111622 |
| 窗口 | #F8FAFC | #1A1F2A |
| 正文 | #111827 | #F3F4F6 |
| 次要内容 | #526173 | #A8B4C5 |
| 强调 | #0284C7 | #38BDF8 |

## 布局与图标

顶栏高 30 px，窗口圆角 12–15 px，控件圆角 6–9 px。正文和标题以 12–13 px 为基准，辅助文字 11 px。以 4 px 为基础间距。先在 800×600 检查菜单、弹窗和控制中心底部，再检查 1024×768 与 1280×800。

Satin 图标保留实物轮廓，用少量明暗区分结构。小尺寸优先辨识主体，避免重复的厚底板。检查[生成器](../../../tools/build/glass_icons.py)和[原生应用](../../../usr/src/cmd)的图标映射。

## 常用操作

Sys+E 打开 Files，Sys+R 打开启动器，Sys+N 显示控制与通知，Sys+Z 调用 Bypass。Alt+Tab 的胶囊仅在切换时显示，Sys+Tab 使用 Coverflow，Sys+Space 进入概览。外屏操作见[移动端](mobile-architecture.md)。

[逐项验收](ui-improvement-plan.md) · [手稿规格](ui-design-spec-2026-12.md)
