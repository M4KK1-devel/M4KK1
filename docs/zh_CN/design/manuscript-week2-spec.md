# 第二周 · 从登录到应用

16 页转录中，第 5 页对应登录，第 4、7 页对应 Files，第 8 页对应控制与通知。先按页面复现操作，再检查状态是否来自系统。

以下内容按历史记录保存。原始照片留在本地，文中的进度仅对应记录时点。

## 一、Week 2 相对 Week 1 的核心演进与定案

| 维度 | Week 1 口径 | Week 2 最新定案（权威） | 依据页码 |
| :--- | :--- | :--- | :--- |
| **系统标志 `\|V\|` 比例** | `1 : 0.8 : 1` | **`1 : 1.25 : 1`**（左柱 : 中间倒三角 `V` : 右柱） | `3.jpg` |
| **顶栏菜单** | 静态 `Window / File / Desktop` | **全局应用菜单栏**：随前台活跃应用动态切换（如 `Desktop Files Window`、`Player Play Files`、`M²ontagem Files Actions Nodes`、`Autonomous Schedules Nodes About`） | `3.jpg`, `7.jpg`, `8.jpg` |
| **快捷控制与通知中心** | 快捷控制与通知中心分列 | **统一右上角纵列面板**：控制滑条/开关 + 用户 5 电源键 + 下方紧接通知流与迷你播放器 | `8.jpg` |
| **锁屏与登录** | 单框登录面板 | **毛玻璃 3D 切牌多用户登录**（`User 2` / `User 1` 切卡牌效果）；旧式单框登录盒**明确废弃** | `5.jpg` |
| **Bypass 快传** | 底部固定快传条（`Sys+Z`） | **文件旁局部环形/紧凑快传菜单**：在文件上**双击右键**即地弹出（`Terminal / Archive / Add to Todo`） | `7.jpg` |
| **IDE 命名** | `Altr` | 正式更名为 **`Vioxide`（简称 `v11de`）**，代码中同步以 `v11de` 作为变量/类命名 | `1.jpg`, `6.jpg`, `7.jpg` |
| **系统导览** | `Tour Guide` | 正式更名为 **`Init`** | `1.jpg` |
| **播放器主形态** | 唱片机 / Coverflow 双态 | **展开态 Coverflow**：中心专辑上方打光、可选塑料盒反光外观、黑胶唱片可向左侧**抽出点击** | `3.jpg` |
| **Autonomous 蓝图** | 纵向节点流 | **横向节点蓝图编辑器** + 左侧节点库 + 右下角小地图与运行/缩放栏 | `9.jpg` |
| **系统设置（Preference）** | 5 项简版侧栏 | **20 项 5 分组专业侧栏**，新增 `Detail Preference`、`Privacy & Invisible`、`Appearance`、`Developer & Automation` 等深度配置 | `12.jpg`–`16.jpg` |
| **Turing 渲染内核** | 轻量自研 | 明确标注 **Turing 使用 Gecko 内核**，全新 `turing://home` 居中标志 + 搜索/`Random Website` + 右侧垂直 `Pinned / Tabs` 边栏 | `10.jpg` |
| **终端快捷键与提示符** | 标准提示符 | 快捷键 **`Sys + T`**，标准化普通用户 `$` 与 Root `%` 多段提示符（含 Git 分支/状态与耗时） | `11.jpg` |

---

## 二、16 页手稿逐页规格归档

### Page 1（`1.jpg`）— 新一轮生态应用体系（M² 套件、开发套件与其他）

#### 1. M² 创作套件（`M4KK1 Make`，可选下载，对标 Adobe 全家桶但无捆绑）
| 应用 | 定位与对标 |
| :--- | :--- |
| **`M²ovie`** | 对标 DaVinci Resolve / After Effects 的视频处理软件，强大且轻量 |
| **`M²edium`** | 对标 Photoshop 的绘画与像素编辑软件 |
| **`M²ontagem`** | 强大的 DAW，对标 FL Studio，并具备与 Audition 等同的单项音频处理能力 |
| **`M²atte`** | 对标 Lightroom 的照片与图像调色处理软件 |
| **`M²esh`** | 对标 Blender 的三维建模软件 |
| **`M²otif`** | 对标 Illustrator 的矢量图形设计软件 |
| **`M²ake`** | 资产库统一管理中心，兼作全格式预览器 |

#### 2. 开发套件（可选下载）
| 应用 | 定位与说明 |
| :--- | :--- |
| **`Vioxide (v11de)`** | 原 `Altr` 升级而来，简称 `v11de`（代码中统一以 `v11de` 命名变量与类） |
| **`Autonomous`** | 基于蓝图与事件/条件触发的自动化软件 |
| **`Diff`** | 专业文件与代码对比工具 |
| **`Wiretrap`** | 对标 Wireshark 的网络追踪、抓包与分析软件（可内置/配套 `rockyou.txt` 等安全字典） |
| **`Bench`** | 对标 Cinebench 的 CPU / 图形综合性能基准测试软件 |

#### 3. 其他系统工具
- **`QEMU-Forked`**：带原生图形界面移植的虚拟机管理器。
- **`Init`**（原 `Tour Guide` / 导览）：系统首次上手引导与功能导览应用。

---

### Page 2（`2.jpg`）— Pull Request 工程流程

> 已完整实施至 `CONTRIBUTING.md` 并配套实现 `tools/checkout_maintainer.py`。

1. **分支体系**：`main`（最新/稳定）、`ahead`（优化整合后的 ahead 分支）、`feature`（主 PR 开发分支）。
   - 分支命名：`feature/[模块]_[更新内容]`（例：`docs` - 文档、`gui` - GUI；示例 `feature/gui_rendered_pipe_fix`）。
2. **提交前门禁**：
   - 测试覆盖率 **≥ 80%**，注释率 **≥ 10%**。
   - 已运行 Linter 与 Formatter。
   - 已编写单元/集成测试，建议提交前完整执行并附运行日志。
3. **PR 提交与合入**：
   - 正文要点：标题、更新模块、更新内容、复现/验证步骤、`Sign-off-by`（最好附图）。
   - `@` 至少 **3 位模块维护者**（通过 `tools/checkout_maintainer.py` 查询，也可 `@RealYakuMakki`）。
   - 遵循 **Conventional Commits** 规范；若含 **AI 辅助编写代码必须声明并告知具体修改处**。
   - 跑通 CI/CD，解决全部 Reviewer Thread，获得 **≥ 2/3 LGTM** 并完成 **2 轮审查**，等待通知执行 **Rebase & Merge** 合入 `ahead`，再由 `ahead` 并入 `main` 发布。

---

### Page 3（`3.jpg`）— 全局顶栏、Logo 比例更新与播放器（Coverflow 展开态）

1. **System Logo `|V|`**
   - 几何宽比更新为 **`1 : 1.25 : 1`**（左柱 : 中间倒三角 `V` : 右柱）。
2. **全局应用菜单栏（Global Menubar）**
   - 结构（左 → 右）：`[|V| 图标]` → `[当前应用名称]` → `[应用专属菜单]` → `[虚拟桌面圆点]` → `[快捷控制]` → `[时间日期]`。
   - 默认桌面：`[|V|] Desktop  Files  Window     • • •     [CC]  11:45:14, Jul 27`
   - 应用示例 1：`[|V|] M²ontagem  Files  Actions  Nodes     ○ ○`
   - 应用示例 2：`[|V|] Autonomous  Schedules  Nodes  About     • ○`
   - 应用示例 3（播放器）：`[|V|] Player  Play  Files     ○ ○ ○ ○     Jul 27`
3. **播放器（Coverflow 展开状态）**
   - 窗口采用极简无彩色三圆点控制（`○ ○ ○`），取消红黄绿交通灯。
   - 左侧精简快捷工具栏，主区为横向 3D 透视 Coverflow 专辑画廊。
   - **视觉细节**：中心专辑（如《The Dark Side of the Moon》）正上方施加柔光打光；专辑封面支持人工切换「带塑料壳外观」（模拟实体专辑表面高光反射）；左侧唱片可**抽出并点击**播放。
   - 底部控制条：曲目名（`Money`）、进度条与时长（`4:10 / 5:26`）、列表切换、传输按钮（`|< < || > >|`）与音量滑块。

---

### Page 4（`4.jpg`）— 文件管理器（Files）、常用格式图标与音乐 Coverflow 视图

1. **标准文件浏览视图**
   - 顶部多标签页（`~/Devel | ~/Music  +  v`）+ 极简三圆点控制；导航栏含前进/后退/刷新、路径输入框与右侧 `Search` 搜索框。
   - 左侧导航栏：`Home`、`Downloads`、`Devel`、`Documents`、`Music`；5 色标签（`Red`、`Yellow`、`Green`、`Blue`、`Orange`）；底部挂载盘符（`225G Disk`）。
   - 主区图标网格示例：`CProj`、`CppProj`、`Fmat`、`a.txt`、`a.tar.gz`、`a.md`。
2. **7 款标准文件与设备格式图标**
   - `文件夹`（带标签页圆角矩形）
   - `txt`（折角纸页 + 横排文本行）
   - `压缩包`（纵向拉链袋造型）
   - `markdown`（折角纸页内嵌 `M↓` 标识）
   - `iso`（半露光盘封套）
   - `音乐文件`（光盘 + 右下音符）
   - `硬盘`（梯形机身外壳，涵盖实体硬盘与虚拟硬盘）
3. **音乐文件夹专属视图（Coverflow + 曲目表）**
   - 进入 `~/Music` 自动呈现上方 Coverflow 专辑轮播 + 下方详细曲目列表（左侧为光盘音符缩略图，右侧展示格式、艺术家与体积，如 `Breath (in the air)` `.MP4 File Pink Floyd 505MB`、`Time`、`Greatest Gig in the sky`、`Money`、`Brain Damage`、`Any colour you like`、`Eclipse`）。

---

### Page 5（`5.jpg`）— 锁屏与毛玻璃切牌登录界面

1. **锁屏画面**：顶部居中日期 `Jul 27` 与大号时钟 `11:45`；底部居中 `User` 头像及下方堆叠任务卡（`Stack: Now Downloading - Demos`）；右下角单电源按钮。
2. **锁屏 → 登录界面**：
   - 背景全屏毛玻璃模糊化。
   - 居中多用户 **3D 切卡牌切换器**（当前 `User 2` 居前，左侧露出 `User 1` 卡片边缘，点击/滑动切换用户）。
   - 卡片下方居中密码输入框，右下角电源按钮。
3. **废弃声明**：底部传统居中单框登录面板（`已废弃的登录方案`）正式停用。

---

### Page 6（`6.jpg`）— Vioxide (`v11de`) IDE 功能 1–3

- **IDE 功能 1（UI/UX 实时渲染器）**：左侧文件树 + 中部带行号与代码缩略图（Minimap）的编辑器（标签如 `fm.c | v11de.c | sead.c | ipc.c | pkgmgr.c`）+ 右侧 `Terminal 1 | Preview | Terminal 2 | Renderer` 实时渲染画布（如实时预览正在编辑的 `M²ovie` 界面），底部附实时渲染日志（`Log: Render OK.`）。
- **IDE 功能 2（内置 Git 版本控制）**：左侧切换至 `Git` 视图，展示分支拓扑图与提交列表（哈希 + 增删行数，如 `ef3f66b +16501 -12100`、`6a7f1ca +96761 -21037`、`7ffeale +46125 -4376`、`ef31a1b +103216 -17122` 等）。
- **IDE 功能 3（嵌入式 QEMU 虚拟机与调试日志）**：右侧 `QEMU | Terminal` 面板直接显示运行中的客体机画面与下方调试日志（默认日志等级 `Debug`，如 `[log] System started. [debug] 0.`），并支持**在虚拟机内中键点击界面控件直接反查跳转至对应源码位置**。

---

### Page 7（`7.jpg`）— Vioxide (`v11de`) IDE 功能 4–5 与新版 Bypass

- **IDE 功能 4（多进制二进制查看器）**：支持以 **16 进制 / 8 进制 / 2 进制** 浏览任意二进制文件（`Hex view` 标签，展示偏移行号与字节矩阵，省略冗余文本列）。
- **IDE 功能 5（原生 AI 插件）**：右侧常驻 AI 对话面板（需用户自行填入 API Key / Endpoint），支持任务完成汇报、思考状态（`Thinking...... I'll modify fm.c.`）与底部 `Send Message......` 交互输入。
- **新版 Bypass（局部双击右键浮层）**：
  - 在文件管理器（顶栏 `Files About`）中对目标文件（如 `g.txt`）**双击右键**即可在文件四周弹出紧凑型图标快捷菜单。
  - 示例操作：`Terminal`（用终端打开）、`Archive`（压缩）、`Add to Todo`（加入待办），点击图标即刻执行。

---

### Page 8（`8.jpg`）— 磁盘管理、新版「关于本机」与统一快捷控制/通知面板

1. **磁盘管理（Disk Management，三栏架构）**
   - **左栏**：物理与虚拟磁盘列表（`nvme0n1`、`sda`）。
   - **中栏（抽象层，自上而下）**：分区占比横条（`Snapshot 1.2GB | / 512GB | Unused 504GB`）→ 磁盘信息（`Used: 520GB`、`Unused: 504GB`、`Disk Hour: 1885H`）→ 抽象层目录/文件树（`/bin` 等）。
   - **右栏（物理层）**：磁盘物理扇区/磁头块矩阵，支持**拖动块调整物理布局/文件分布**，以及**点击任意物理块高亮导航至中栏对应抽象层文件**。
2. **新版「关于本机」（About M4KK1）**
   - 居中 `|V|` 标志 → `M4KK1` → `1.1.2 build 2017` → 三枚居中胶囊按钮（`Copy version`、`Update`、`More info`）→ 底部 `© 2027` 与 `Terms`。
3. **新版统一快捷控制与通知面板（合并至右上角单一纵列）**
   - **快捷控制区（自上而下）**：电池条（`100%` / `70%`）→ 亮度条（`67%`）→ 音量条（`50%`）→ `WLAN` 行 + 快捷动作键 → `Bluetooth` 行 → **用户行**：`User` 卡片 + **5 个操作按钮**（`睡眠`、`锁屏`、`更新`、`重启`、`关机`）。
   - **通知流与迷你播放器（紧接其下）**：`Now Downloading: Demos`、`Calendar: To commit`、`Autonomous: Executed`、`Saves: Saved in 10 min.`，底部为 `On the Run - Pink Floyd` 专辑封面与播放控制卡。

---

### Page 9（`9.jpg`）— Autonomous 横向蓝图与自适应日历

1. **Autonomous（横向蓝图编辑器）**
   - 左侧可拖拽节点面板：`Start.1`、`Start.2`、`Start.3`、`NOT.1`、`XOR.1`。
   - 主画布横向流：顶部紧凑控制条 + 复合触发器节点（`At 05:20 AM triggered & On Tuesday triggered`）连向 `Opened Terminal triggered`、`Opened Turing triggered`、`Check Calendar triggered`（含 `True` / `False` 条件输出引脚）及下游执行节点；右下角附蓝图缩略小地图与 `▶ | + | - | ⛶` 运行缩放栏。
2. **日历（Calendar，全屏/窗口双形态自适应）**
   - **全屏模式**：左侧日程摘要栏（`Standard Discuss Meeting 14:00-18:00`、`Date with GF 18:30-22:00`、`Training CS2 22:30-05:30`）+ 右侧日期标题（`2027/07/27`）与水平时间轴排程卡片（标注 `17:00` / `18:00` / `19:00` 刻度）。
   - **非全屏模式**：自动折叠为紧凑型 7 列月历网格视图（顶部 `2027/07/27` + 导航箭头）。

---

### Page 10（`10.jpg`）— Turing 起始页（Gecko 内核）与 Kernel Panic 崩溃恢复界面

1. **Turing 浏览器（`turing://home`）**
   - 明确声明：**Turing 使用 Gecko 内核**。
   - 布局：顶部导航与地址栏（`< > ↻ ⌂` + `turing://home` + 菜单）→ 中央主区居中 Turing 图标、搜索栏（`Search the web or ask ......`）与 `Random Website` 按钮 → 右侧垂直边栏（`Pinned` 固定站点图标行 + `Tabs` 垂直标签列表如 `Github.com` + 底部工作区切换/新建控制）。
2. **Kernel Panic 崩溃与恢复界面**
   - **颜文字特权级映射**：
     - `>_<`：Ring 3 异常
     - `qwq`：Ring 0 内核致命异常
     - `=(`：其他异常
   - **标题**：`qwq  Fatal Exception on 0x3fee9178, at Ring 0!`
   - **诊断信息块**：`CPU`（如 `Intel i5-7200U`）、`RAM`（如 `SAMSUNG DDR4 3200 8GB`）、`Process`（如 `0x7f3a (Vioxide)`）、`System Version`（如 `M4KK1 1.1.2 build 1145 (ahead branch)`）、`Fault address`、`Error code`（如 `Page Fault`）。
   - **提示与 5 项恢复操作**：
     - 文案：`Oops...... Your computer ran into a fatal error which caused kernel panic. Relax, that's not end of the world, do those:`
     - `[S]napshots of saves`（回溯至 Saves 快照）
     - `[R]eboot your computer`（重启）
     - `[L]ogs dump to USB/YAFS`（导出崩溃日志至 USB 或 YAFS）
     - `[T]TY Rescue`（进入串口/TTY 救援模式）
     - `[P]ray`（祈祷彩蛋：按下 `P` 后在同行后方追加 `[P]rayed`，"虽然没什么用"）

---

### Page 11（`11.jpg`）— QEMU-Forked 与终端（`Sys+T`）提示符规范

1. **QEMU-Forked（图形虚拟机客户端）**
   - 顶部多虚拟机标签页（`QEMU: M4KK1 | ArchLinux | Debian 13 x64 +`）与运行控制栏（启动/暂停/快照/重启）。
   - 左侧 4 项实时折线监控：`CPU 52%`、`RAM 40%`、`GPU 21%`、`Disk Read 40%`。
   - 右侧主视口直接渲染客体机屏幕。
2. **终端（快捷键：`Sys + T`）提示符标准**
   - **普通用户提示符**：
     ```text
     [|V|] - [当前路径] [当前目录 Git [branch名] [状态]] - [上一条命令执行时长] - [时间] $
     ```
     示例：`[|V|] - ~/Devel/M4KK1 ⎇ahead ✗ - 27s - 9:03 $ whoami`
   - **Root 提示符**：
     ```text
     [|V|](root) - [当前路径] [Git [branch名] [状态]] - [上一条命令执行时长] - [时间] %
     ```
     示例：`[|V|](root) - ~ - 0.1s - 9:03 % git status`
   - `su -` 提权登录提示：`Log in root in 07/27, 9:03:57 from m4sh, YakuMakki`。

---

### Page 12（`12.jpg`）— 回溯（Saves）设置页与系统设置（Preference）20 项全侧栏

1. **回溯（Saves）设置面板**
   - 左侧：文件柜图标 + `Saves` 标题 + `Off / On` 拨动开关 + 安全锁（`Click the lock to prevent further changes`）。
   - 右侧上部（磁盘 S.M.A.R.T 面板）：`nvme0n1`（`Select disk` / `Options` 按钮），展示 `Available 1.14TB of 2TB, 58.368%`、`Power-On Hours Count: 2321.6 H`、`Sequential: Read 7450MB/s, Write 6700MB/s`、`Percentage Used: 24%`、`Data Units Written: 155TB`、`Temperature: 47°C`、`Unsafe Shutdowns: 21`。
   - 右侧中部：`Saving Datas ......` 实时备份进度条（`~/Devel/a.bak`，`50MB of 105MB`）。
   - 右侧下部：`Oldest Saves on this disk: 2026/12/21, 20:54:50`、`Latest Saves on this disk: 2027/07/27, 11:45:14`、`Saves Folder: ~/.snapshot_saves`，底部版权行 `Saves was developed by Yaku Makki with M-Compress.`。
2. **系统设置（Preference）20 项 5 分组侧栏（自上而下完整顺序）**
   - **分组 1**：`User`、`Config Files`
   - **分组 2**：`Appearance`、`Quick Control`、`Notification`、`Search`、`Region, Language & Keyboard`、`Date, Time & Temp`
   - **分组 3**：`Network`、`Bluetooth`、`Proxy`、`Power`、`Display`、`Mouse, Touchpad & TrackPoint`、`Wacom Tablet`、`Printer`
   - **分组 4**：`Developer & Automation`、`SSH`、`Privacy & Invisible`
   - **分组 5**：`Detail Preference`、`This Machine`

---

### Page 13（`13.jpg`）— 设置子页：`Detail Preference`

| 分类 | 配置项 | 可选值 / 注释 |
| :--- | :--- | :--- |
| **调度与内存** | `Scheduler` | `LNN+EEVDF` / `CFS` / `RT` |
| | `Preemption Model` | `None` / `Voluntary` / `Preempt` |
| | `Tickless Idle` | 开关 |
| | `Memory Allocator` | 分配器选择 |
| | `Huge Pages` | 大页策略 |
| **YAFS Tweaks** | `CoW Cache` | 写时复制缓存开关/策略 |
| | `Compress Option` | `LZ4` / `Zstd` / `M-Compress` |
| | `Block Size` | 块大小设置 |
| | `Encryption Cipher` | 加密算法选择 |
| **调试与检测** | `Debug Info` | `INFO` / `ERROR` / `WARNING` / `DEBUG` / `VERBOSE` |
| | `KASAN Detect` | 内核地址消毒开关 |
| **Rendering & GUI** | `Dirty Rectangle Merge` | 脏矩形合并开关 |
| | `AA-Engine` | 引擎：`SIMD` / `CNN` / `Transformer`；倍率：`None` / `2x` / `4x` / `8x` |
| | `Lazy Rendering` | 惰性渲染开关 |
| **4P1 Core & IPC Layer** | `Capability Audit Log` | 能力审计日志 |
| | `IPC Bypass Rules` | IPC 旁路规则 |
| | `IPC Queue Depth` | IPC 队列深度 |
| **故障与更新** | `Panic Screen Action` | 可自定义填入崩溃后执行命令 |
| | `Update → Branch` | `main` / `ahead` / `lts` |

---

### Page 14（`14.jpg`）— 设置子页：`Privacy & Invisible`

| 分类 | 配置项 | 可选值 / 注释 |
| :--- | :--- | :--- |
| **Network Anonymity** | `Global Onion Routing` | `Off` / `Tor-Circuit` / `obfs4` / `shadowsocks` |
| | `DNS over HTTPS/TLS` | `None` / `DoH` / `DoT` |
| | `DNS Leak Protection` | 开关 |
| | `Kill Switch` | 断网保护开关 |
| | `MAC Randomization` | MAC 地址随机化 |
| | `TCP Timestamp Obfuscation` | TCP 时间戳混淆 |
| **Anti Exploit** | `Anti Code Injection` | 反代码注入保护 |
| | `Disable Global Handle Scan` | 禁用全局句柄枚举 |
| | `Strict Memory W^X` | 严格写异或执行策略 |
| | `Bypass Transfer Integrity` | Bypass 传输完整性校验 |
| | `Syscall Rate Limiting` | 系统调用频控 |
| **Auditing & Telemetry** | `IPC Eavesdropping Alert` | IPC 窃听告警 |
| | `Zero Telemetry Mode` | 零遥测模式 |
| | `Hardware Port Lockdown` | 硬件端口锁定 |
| | `Prompt on Capability Request` | 能力申请弹窗确认 |
| | `Invisible Mode` | 隐身模式 |
| **记录与鉴权** | `Logs` | 隐私安全日志查看 |
| | `Rules Script & Modules` | 规则脚本与安全模块 |
| | `Unlock & Info` | 解锁密码管理、指纹等生物信息存储 |

---

### Page 15（`15.jpg`）— 设置子页：`Appearance`

| 分类 | 配置项 |
| :--- | :--- |
| **General & Decoration** | `Theme Engine`、`Wallpaper & Palette`、`Cursor Theme & Size`、`Round Radius`、`Gaps In/Out`、`Activate & Inactivate Borders`、`Dynamic Opacity` |
| **Blur & Shadows** | `Blur Sizes & Passes`、`Vibrancy`、`Blur X-ray` |
| **Animations & Beziers** | `Bezier Curves`、`Animation Speed & Styles`、`Animation Tree` |
| **规则与杂项** | `Window Rules`、`Layer Rules`、`Miscs` |

---

### Page 16（`16.jpg`）— 设置子页：`Developer & Automation`

| 分类 | 配置项 | 可选值 / 注释 |
| :--- | :--- | :--- |
| **工具链** | `Default Compiler` | `CCF` / `Clangd (Legacy)` |
| | `Default Debugger` | `MDB` / `GDB (Legacy)` / `Valkyrie (Legacy)` |
| | `Optimization Level` | `-O0` / `-O1` / `-O2` / `-O3` / `-Of`（`-Of` 为 `Optimization Fastest`） |
| | `Target Architecture` | `x86_64` / `x86_64_v3` / `RISC-V 64` / `AArch64` / `i386` |
| **Live Building（热编译）** | `Target` | `Ring 0` / `Ring 3` / `Full` |
| | `Building Strategy` | `Adding` / `Replace` |
| **自动化与服务** | `Autonomous Daemon` | `Always On` / `Idle` / `Disable` |
| | `Local Service Ports` | 本地服务端口管理 |
| **Runtime & Environments** | `Language Runtimes` | 语言运行时管理 |
| | `Language Modules` | 语言包与模块管理 |
| | `Environments` | 环境变量与隔离配置 |
| **衔接项** | `Users` | 用户权限衔接 |

---

## 三、工程落地对照表

| 手稿产出 | 仓库对应实现 |
| :--- | :--- |
| Pull Request 流程（`2.jpg`） | `CONTRIBUTING.md` |
| 模块维护者查询脚本（`2.jpg`） | `tools/checkout_maintainer.py` |
| 交互式设计演示（全 16 页） | `docs/zh_CN/design/m4kk1-system-demo.html` |
| 顶栏 / 锁屏 / 切牌登录 / 统一控制中心 / 关于（`3, 5, 8.jpg`） | `usr/src/sprach/sprach.c`, `usr/src/cmd/mdm.c` |
| Kernel Panic 恢复界面（`10.jpg`） | `sys/src/kernel/panic.c` / 异常与 VESA 渲染层 |
| Files / Player / Terminal / Turing / Calendar（`3, 4, 7, 9, 10, 11.jpg`） | `usr/src/cmd/fm*`, `mpl4yer.c`, `terminal.c`, `turing_gui.c`, `cal_gui.c` |
| Settings 20 项 / Saves / Disk / Autonomous / Stacks（`1, 8, 9, 12–16.jpg`） | `usr/src/cmd/pref_gui*`, `saves_gui.c`, `disk_gui.c`, `autonomous_gui.c`, `stacks_gui*` |
| Vioxide (`v11de`) / QEMU-Forked / Init / Wiretrap / Bench / M² Suite（`1, 6, 7, 11.jpg`） | `usr/src/cmd/altr/*`, `qemu_gui.c`, `init_guide.c`, `wiretrap_gui.c`, `bench_gui.c`, `m2_suite_gui.c` |
