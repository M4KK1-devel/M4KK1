# M4KK1 设计语言：Apple 风格的落地实现

> 依据：`apple-design` skill（https://github.com/emilkowalski/skills），
> 内容源自 Apple WWDC《Designing Fluid Interfaces》、《The Details of UI
> Typography》、《Principles of Great Design》，原文面向 Web 平台。
>
> 本文记录**本系统如何把那些原则搬到裸机 i386 图形栈上**，以及**哪些地方
> 刻意做了不同的选择、为什么**。这不是一份风格说明书，它对应的是已经编译、
> 已经在 QEMU 里截图验证过的代码。

---

## 1. 为什么不能照抄

skill 的每一条建议都建立在 Web 平台四个能力之上，而 M4KK1 一个都没有：

| Web 能力 | 本系统现实 | 后果 |
| --- | --- | --- |
| `backdrop-filter: blur()` | 无滤镜、无 GPU、无缩放器 | 材料只能靠**不透明度**做，不能模糊背景 |
| 弹簧动画库（Motion / Framer） | 无弹簧引擎、无插值框架、无帧调度器 | 不能做「可打断的连续动效」 |
| `transform: scale()` + 亚像素 | 位图合成，整数像素 blit | 不能缩放、不能亚像素位移 |
| 矢量字体 + 光学尺寸 | 单色点阵字（界面 5×7，终端 8×16） | 字距/行距只能按像素取舍 |

所以本系统采用的策略是：**保留原则，替换实现手段**。凡是可以做到的原则
（材料与层级、空间一致性、反馈时机、圆角、排版层级、对称进出）全部实做；
凡是平台做不到的（弹簧、动量投射、橡皮筋、缩放），用**同语义的替代方案**
并在第 5 节明确标注差异。

## 2. 已具备的底层能力

设计语言不是画出来的，是合成器算出来的。为此先在内核加了真 alpha 合成：

- `sys/src/kernel/video/vesa.c`
  - `vesa_blit_alpha_core()` —— 带**圆角**与**角部抗锯齿**的 alpha blit，
    支持子矩形（增量合成时只混交集，避免半透明层被叠加两次），
    `opacity==255 && radius==0` 走 `rep movsl` 快路径。
  - `m4k_syscall_gfx_blit_alpha_impl()` / `m4k_syscall_fill_alpha_impl()`
    —— 两个新系统调用（`0x4D000060` / `0x4D000061`），后者用于**多层
    嵌套阴影**。
- 之所以可行：内核本来就有一块全屏 `back_buffer`，`m4k_vesa_flip_rect`
  再把它拷到 LFB，光标用 XOR 叠在其上 —— 也就是说，混合发生在**离屏缓冲**
  里，可以安全地读改写。
- `usr/src/lib/libcopland.h`：`struct copland_surface` 尾部追加
  `opacity / radius / shadow`，值为 0 时行为与旧版完全一致（无 ABI 破坏）。
- `usr/src/cmd/copland.c`：`copland_render_surface()` 与
  `copland_composite_region()` 消费这三个字段；`copland_surface_shadow()`
  用 4 层递减 alpha 的圆角环画投影，光源在正上方。

## 3. 设计令牌（唯一来源）

`usr/src/lib/ui_apple.h` 是全系统唯一的令牌来源，任何界面代码不得写字面色值。

| 类别 | 令牌 | 说明 |
| --- | --- | --- |
| 强调色 | `UA_BLUE 0x0A84FF` / `UA_BLUE_PRESSED` / `UA_BLUE_TINT` / `UA_BLUE_TINT2` | 系统蓝只有一种 |
| 文本 | `UA_LABEL` / `LABEL2` / `LABEL3` / `LABEL4` / `LABEL_ON_BLUE` | 四级层次 |
| 表面 | `UA_WINDOW_BG` / `WINDOW_TITLE` / `SIDEBAR` / `WELL` / `STATUS_BAR` | 窗口、标题栏、侧栏、凹槽、状态栏 |
| 填充 | `UA_FILL4..1` | 控件由浅到深的填充阶梯 |
| 描边 | `UA_SEP` / `UA_SEP_STRONG` | 发丝线，全系统只有 1 px |
| 材料 | `UA_MAT_BAR` / `MAT_MENU` / `MAT_POPUP` / `MAT_HUD` | 材料底色，配合不透明度由合成器混合 |
| 不透明度 | `UA_OP_BAR 210` / `OP_MENU 250` / `OP_POPUP 250` / `OP_HUD 214` | 材料「重量」 |
| 语义 | `UA_RED` / `GREEN` / `ORANGE` / `YELLOW` | 红=破坏性/错误，绿=成功，橙=警告 |
| 交通灯 | `UA_TL_CLOSE/MIN/MAX` + `_RIM` | 左上三个圆 |
| 圆角 | `UA_R_CONTROL 6` / `CARD 8` / `WINDOW 8` / `MENU 10` / `POPUP 12` / `DOCK 18` | 尺寸越大圆角越大 |
| 间距 | `UA_S1 2` … `UA_S6 20` | 只允许用这六级 |
| 几何 | `UA_TITLE_H 20`、`UA_TRAFFIC_X0/Y/GAP/R` | 全系统**一个**窗口 chrome |
| 壁纸 | `UA_WALLPAPER_TABLE` | 6 套柔和配色，外壳、登录界面、设置预览**共用一张表** |

绘制辅助：`ua_blend / ua_span / ua_isqrt / ua_inset / ua_fill_round /
ua_fill_round_a / ua_stroke_round / ua_hline / ua_vline / ua_disc`。

## 4. 十七条原则的映射

| # | skill 原则 | 本系统实现 | 代码位置 |
| --- | --- | --- | --- |
| 1 | 响应：按下即反馈 | 按下态在按键事件当帧重绘（菜单项按下即高亮） | `sprach.c` click 路径 |
| 2 | 1:1 直接操作 | 拖动标题栏时窗口跟手，保留抓取偏移 | `sprach.c` `drag_win` |
| 3 | 可打断性（最重要） | **替代**：状态之间无过渡即无「等待」，任何时刻点击立即可逆 | 见 §5.1 |
| 4 | 用行为而非动画（弹簧） | **替代**：不预设时长，直接呈现目标状态 | 见 §5.1 |
| 5 | 速度交接 | 不适用（无手势惯性模型） | — |
| 6 | 动量投射 | 不适用 | — |
| 7 | 空间一致性 | 菜单**从触发它的标题下方展开**，且左对齐该标题；Dock 悬停名称出现在菜单栏（同一处永远同一处） | `sprach_mbmenu_open_at()` |
| 8 | 中间帧指向结果 | 不适用（无中间帧） | — |
| 9 | 橡皮筋边界 | 不适用（窗口不能拖出屏幕外，光标由内核钳制） | `vesa.c` |
| 10 | 手势细节（10px 迟滞等） | 双击桌面图标；点击外部关闭菜单**吞掉该次点击** | `sprach.c` |
| 11 | 帧级平滑 | 只有真的变了才重绘：`sprach_taskbar_dirty()` / `sprach_menubar_hover_dirty()` 缓存 | `sprach.c` 主循环 |
| 12 | 材料与深度 | 见 §4.1 | `ui_apple.h` + `copland.c` |
| 13 | 多模态反馈 | 蜂鸣器仅用于闹钟（有因果、值得） | `clock_gui.c` |
| 14 | 减弱动效/无障碍 | 本系统没有动效可减，天然满足；透明度不可调，故材料默认走「重」 | §5.2 |
| 15 | 排版：光学尺寸/字距/行距 | 见 §4.2 | `sprach.c` `sp_draw_str*` |
| 16 | 八条设计原则 | 见 §4.3 | 全局 |
| 17 | 过程：可交互原型 | 每个改动都在 QEMU 里截图验证，不靠「看起来应该对」 | `tools/test/*.py` |

### 4.1 材料与深度

- **半透明层承载层级**：菜单栏 82 %（背后是平滑壁纸渐变，可以轻）；
  任何可能盖在**文字或图标**上的面板 98 %。
- **为什么菜单是 98 % 而不是 Apple 的 60–80 %**：Apple 靠
  `backdrop-filter: blur()` 把背景细节抹掉，只留颜色。本系统没有模糊，
  每一次半透明都是与**可读文字**的混合 —— 实测 95 % 时菜单里仍能看出
  桌面图标标签的鬼影（"terminal"、"calc9"），比不透明更糟。这正是 skill
  自己的规则：「材质越盖在复杂内容上，就要越重」。
- **禁止浅材质叠浅材质**：Dock 不叠在菜单栏下、弹层互斥（
  `sprach_dismiss_popups()`，一次只允许一个弹层）。
- **更大的表面更厚**：窗口 `shadow 6` > 菜单 `shadow 4` > 通知 `shadow 6`；
  Dock 胶囊 4 层递减 alpha 环。
- **Dock 是浮动胶囊**：表面仍占用 48 px 的底部 band，但 band 逐行铺
  **真实壁纸**（`sp_wall_at()`），视觉上只有圆角胶囊浮在桌面上。
- **vibrancy**：没有模糊可用，于是 `sp_material()` 用已知的壁纸公式
  **预混合**材质色与真实背景，得到「真 vibrancy」而不是假透明。

### 4.2 排版

只有一套 5×7 点阵字（pitch 6×10）与一套 8×16（终端）。

- **层次来自「重量 + 颜色」而不是字号**：`sp_draw_str_bold()`（加粗描边）
  用于品牌名与标题，`UA_LABEL` 用于主文本，`UA_LABEL2/3/4` 逐级退后。
- **字距**：5×7 字模自带 1 px 间隙，`UA_TRACK_CAPS` 为全大写小标签额外
  加 1 px（大写字母在点阵里显得挤）。
- **不做负字距**：位图字没有亚像素，收负字距会直接把笔画粘在一起。
- 标题栏文字**居中**、菜单项**左对齐 10 px**、列表行**左对齐 8 px** ——
  三种对齐各自只在一种容器里出现，不混用。

### 4.3 八条设计原则的落点

- **目的**：没有文档模型就不摆 File/Edit/View 三个空菜单；菜单栏只保留
  Window / Desktop / Help 三个**真有行为**的菜单。
- **掌控（Agency）**：关闭是左上红点（`UA_TRAFFIC_X0`），全系统一致；
  破坏性操作才确认（关窗口不确认，Force Quit 才确认）。
- **责任**：登录失败的提示是行内红字，不弹窗；首启口令写在
  `/export/cfg/firstboot.txt` 并在登录卡上指出路径。
- **熟悉**：交通灯在左上、菜单在顶部、Dock 在底部、双击打开 ——
  「看起来一样的必须行为一样」。
- **灵活**：窗口 chrome 一套代码（`ga_chrome()`）被所有应用共用，
  `uikit-demo` 是令牌画廊，可用作回归基线。
- **简洁**：删掉了 1995 风格的双线标题栏渐变、3D 斜角按钮、右上红叉、
  桌面格子的方块选中 —— 每删一项都不损失信息。
- **工艺**：所有间距只取 `UA_S1..S6`；圆角只有六档；分隔线永远 1 px。
- **愉悦**：来自前七条都对了，不额外加装饰（不加阴影闪烁、不加渐变光斑）。

## 5. 刻意不同之处（必须知道的偏离）

### 5.1 没有过渡动画，一律「立即到达」

skill 最重要的一条是「可打断性」，其前提是存在一段**可以被打断的过程**。
本系统没有弹簧引擎、没有帧调度器、没有插值框架，硬做固定时长的过渡只会
得到一个**不可打断**的假动效 —— 恰好违反该原则的本意。

因此：**状态切换即刻生效**。菜单弹出、面板出现、按下高亮、窗口置顶都在
产生该状态的那一帧完成。这是「时长为 0 的可打断过渡」，在语义上等价于
skill 给的减弱动效方案（cross-fade / static transition），而不是偷懒。

如果将来引入帧调度与插值，第一位要补的是**按下态到常态的 4 帧颜色插值**，
而不是转场动画。

### 5.2 不提供透明度开关

`prefers-reduced-transparency` 的等价物需要用户设置项 + 令牌运行时可改。
当前材料不透明度是编译期常量，且默认取了**偏重**的一侧（见 §4.1），
所以「减弱透明」这个需求已经被默认值覆盖，不额外做开关。

### 5.3 绿色 zoom 不缩放

窗口「最大化」是重新居中到工作区，而不是放大。原因：客户端（guiapp / fm /
terminal）持有**固定尺寸**的像素缓冲，WM 无法重设 surface 尺寸而不让合成器
读越界。放大一个不能重排的位图只会得到模糊或裁切，所以 zoom 的语义退化为
「回到工作区中央」，并在 `mb_win_is_client()` 为真时**从 Window 菜单里移除
Zoom 项** —— 一个点了没反应的菜单项比少一个菜单项更糟。

### 5.4 悬停提示放在菜单栏，不做浮动气泡

Dock 悬停的应用名显示在**菜单栏的上下文槽**（品牌名右侧固定 92 px 槽位）。
浮动气泡需要额外一个位于 Dock 之上的 surface，而菜单栏本来就是「说明当前
前台是谁」的地方，名称放在那里既不会盖住被描述的图标，也符合 macOS 模型。
槽位宽度固定，所以菜单标题（Window / Desktop / Help）**永不因名称长短而位移**。

### 5.5 壁纸只做柔和低饱和

六套主题（Sequoia / Horizon / Twilight / Graphite / Sand / Forest）全部
低饱和。原因不是审美偏好：菜单栏 82 % 半透明直接采样壁纸，高饱和背景会让
其上每一层半透明材料看起来「脏」。这条约束反过来决定了令牌表的值。

## 6. 代码地图

| 层 | 文件 | 职责 |
| --- | --- | --- |
| 内核 | `sys/src/kernel/video/vesa.c` | 圆角 alpha blit、抗锯齿角、多层阴影填充 |
| 系统调用 | `sys/src/kernel/syscall_m4k.c`、`sys/src/include/m4k_syscall.h` | 注册 `0x4D000060/61` |
| 用户态封装 | `m4sh/m4sh.h` | `m4k_gfx_blit_alpha(_sub)`、`m4k_gfx_fill_alpha` |
| 表面协议 | `usr/src/lib/libcopland.h` | `opacity / radius / shadow` |
| 合成器 | `usr/src/cmd/copland.c` | 消费材料字段、画阴影、增量合成求交 |
| 令牌 | `usr/src/lib/ui_apple.h` | 颜色/几何/材料/排版/壁纸的唯一来源 |
| 外壳 | `usr/src/sprach/sprach.c` | 菜单栏、Dock 胶囊、桌面、全部弹层 |
| 窗口 chrome | `usr/src/cmd/guiapp.h` | `ga_chrome()` / `ga_chrome_hit()` / 控件 |
| 自带 chrome 的应用 | `usr/src/cmd/fm.c`、`terminal.c`、`calc_gui.c`、`clock_gui.c` | 用同一套几何 |
| 登录界面 | `usr/src/cmd/mdm.c`、`usr/src/lib/libgui.c` | 圆角卡片、圆角输入井、蓝色主按钮 |

## 7. 验收清单

在 QEMU 里逐项截图确认（`output/shots/`）：

- [x] 登录界面：柔和壁纸 + 圆角卡片 + 圆角输入井 + 蓝色主按钮，无灰色 3D 面板
- [x] 菜单栏：半透明材料 + 1 px 发丝线 + 品牌圆点 + 上下文槽（悬停即时更新）
- [x] 下拉菜单：圆角、阴影、圆角蓝选中条、发丝分组线，**背后无鬼影文字**
- [x] 点击菜单外任意位置关闭菜单，且该次点击不穿透到下层
- [x] 上下文槽显示前台应用名（客户端窗口/终端/桌面三种情况都正确）
- [x] Dock：浮动圆角胶囊，band 铺真壁纸，悬停高亮
- [x] 窗口：圆角 + 投影 + 浅色标题栏 + 左上交通灯 + 居中标题
- [x] Files / Calculator / Clock / System Monitor 全部使用同一套 chrome
- [x] 应用控件：按钮/进度条/图表改为平涂圆角 + 令牌配色，无斜角
- [x] 壁纸色板单一来源（外壳、登录界面、设置预览不再漂移）
- [x] `test_all.sh` 与 `test_selftest.sh` 全绿
