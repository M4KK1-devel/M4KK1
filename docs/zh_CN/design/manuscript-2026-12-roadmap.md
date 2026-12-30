# 第一周 · 桌面符号与应用轮廓

12 页草图建立系统标志、图标和空间布局。对照 [Satin 规范](ui-guidelines.md)检查小尺寸轮廓。

以下内容按历史记录保存。原始照片留在本地，文中的进度仅对应记录时点。

## 一、冲突定案（权威口径）

手稿（12.1–12.4）与此前代码实现存在 4 处口径分歧，经确认全部**以手稿为准**：

1. **Dock 删除（12.4 最终决定）**：常驻底部 Dock 取消，由 `Alt+Tab` 动态底部胶囊切换条取代（随应用数扩展，无应用或全屏时不出现）；全屏工作区向下释放。
2. **动态库扩展名**：标准扩展名为 `.lf`（Library File）；内核动态加载器（`ldso.c`）以 `.lf` 为主路径，同时保留 `.m4ll` 向后兼容。
3. **版本号格式**：`M.m.p, build:<build>, date:<YYYYMMDD>, codename:"<codename>"`（`VERSION` 文件增加 `DATE`、`CODENAME`，同时保留 `CLASSIFIER` 以兼容既有 ISO 命名脚本）。
4. **`Sys` 修饰键映射**：绑定至物理 Super/Win 键（PS/2 扩展扫描码 `E0 5B` / `E0 5C`），内核导出 `KEYBOARD_MOD_SUPER (0x08)` 并在驱动层阻断未消费的 `Sys+<key>` 字符泄漏。

---

## 二、手稿全文规格整理（12 页完整归档）

### 2.1 系统布局与全局快捷键

| 功能 | 快捷键 | 交互与视觉规格 |
| :--- | :--- | :--- |
| 桌面 / 显示桌面 | `Sys + D` | 切换显示桌面 |
| 预览桌面 | `Sys + Shift + D` | 临时透明/隐藏窗口以预览桌面 |
| 切换虚拟桌面 | `Ctrl + 滚轮` | 滚动切换 Desktop 1–4；右侧虚拟桌面条**已删除**，改由虚拟桌面概览取代 |
| 应用切换（Coverflow） | `Sys + Tab` | 类 Coverflow 透视效果，当前应用居中，左右卡片呈透视缩放退远 |
| 应用切换（底部胶囊） | `Alt + Tab` | 底部胶囊条随运行应用数量动态扩展；无应用或全屏时不出现；**原常驻 Dock 已于 12.4 删除** |
| 锁屏 | `Sys + L` | 居中时钟与日期 + Autonomous 状态卡片；点击/滚轮上滑触发解锁动画（时间上移缩小，弹出密码输入，支持切牌切换） |
| 调度（历史中间态） | `Alt + Ctrl + Tab` | 类 Mission Control，**已删除并由 `Sys + Space` 取代** |
| 虚拟桌面概览 | `Sys + Space` | 按一次：当前桌面全部窗口平铺概览；按两次：2×2 全部虚拟桌面网格（Desktop 1–4，每屏带缩略窗口布局与桌面标识） |
| 通知中心 | `Sys + N` | 支持鼠标滚轮滚动至任意通知；已合并「正在播放」控件；后台更新仅显示进度条而非终端窗口 |
| 启动台（Launchpad） | `Sys + R` | 7×4 网格（横 7 竖 4），顶部搜索框，支持四向滑动/翻页及弹性阻尼动效；底部快捷条含 `Recent Pic` / `Paste Board` / `Files` |
| Bypass 快传 | `Sys + Z` | 悬浮底部快传条，支持 20 GB 以下文件实现观感上的「一步到位」极速传输与操作 |

#### 顶栏、控制中心与「关于」
- **顶栏（Menubar）**：左侧为 M4KK1 几何标志（`| V |`）与 `Window / File / Desktop` 菜单；中部为虚拟桌面圆点；右侧为电池/快速控制图标、通知图标与时间日期（如 `11:45:14, Jul 27`）。
- **快速控制（Control Center）**：包含亮度滑条（带百分比）、音量滑条（带百分比）、Wi-Fi 开关、蓝牙开关、截图（Screenshot）、用户卡片、电源操作（锁屏 / 休眠 / 重启 / 关机）。
  - **电池图标规则**：有电池设备才显示（台式机隐藏）；正常为白色、充电中为绿色、低功耗模式为黄色、低电量（≤ 20%）为红色。
- **正在播放（Now Playing）**：已合并入通知中心/顶栏弹出区；显示频谱波形、曲目名（如 `Now Playing - Money - Pink Floyd`）、进度时间、上一首/暂停播放/下一首/音量滑块。
- **动态壁纸**：系统偏好设置需原生支持动态壁纸，包括 `.mp4` 格式。
- **关于本系统（About M4KK1）**：竖向卡片，顶部居中 M4KK1 几何标志（`| V |`），依次显示 `M4KK1`、版本号、完整 `current ver`、`build`，下方双按钮 `Update`（有更新时高亮出现）与 `More Info`，底部版权与条款。

---

### 2.2 图标与视觉规范

1. **M4KK1 系统标志**：左右两条等宽长方形与中间倒三角 `V` 组合，宽比 `左 : 中 : 右 = 1 : 0.8 : 1`；设计隐喻：左侧组合为罗马数字 `IV`（4），右侧为 `I`（1），整体轮廓构成字母 `M`，呼应 `M4KK1` 与 `4P1`。
2. **应用图标设计风格**：拟物扁平结合，圆角 squircle 基底，全系统统一一套绘制源：
   - `Terminal`（终端）、`Files`（文件）、`Turing`（浏览器）、`Papers`（阅读，附注：斜角打开书页+排版纸页）
   - `Autonomous`（折带 A 字）、`Cylinder`（斜置圆筒容器）、`Player`（极简 P 字母）、`Stacks`（自上而下渐长三层堆叠，配色白/青/蓝绿）
   - `Write`（W 折纸文档）、`Demos`（演示屏与讲台）、`Charts`（圆柱图表）、`Notes`（N 字便签与笔）
   - `PkgMgr`（开启的纸箱包裹）、`Calendar`（日历 `Jul 27`）、`Mail`（邮票锯齿画框）、`Todo`（带勾选的待办卡）

---

### 2.3 应用界面设计稿

1. **播放器（Player）**：
   - 第 1 版（Coverflow 简版）：12.2 已弃用。
   - 第 2 版（Coverflow 滚轮切换）：支持滚轮切换专辑封面、唱片弹出动效、全屏歌词。
   - **第 3 版（唱片机视图，当前最终稿）**：左侧播放列表，主区域黑胶唱片旋转（随播放转动）、唱臂随播放进度移动；下方进度条、音量与控制键；后续特性支持多格式音频扩展（如 FLAC/无损）。
2. **设置（Preference）**：
   - 第 1 版（`About This Machine` 卡片页）：因视觉过于接近 Windows 而弃用。
   - **第 2 版（存储视图为代表）**：顶部用户与类别侧栏，主区展示多盘符柱状容量图（NVMe 0 / SATA 1）与分类占用条（Programs / Downloads / Files）。
3. **文件管理器（Files）**：
   - 左侧导航（Home / Devel / Desktop + 颜色标签 Red / Yellow），顶部前进/后退/路径栏/标签页。
   - **右键菜单（暂定稿）**：顶部一排 5 个图标按钮（剪切 / Bypass / 拷贝 / 重命名 / 删除），下方为上下文动作（压缩包 `.tar.gz` 显示 `Install` / `Extract` / `Open as...` / `Send to...`）。
4. **计算器（Calculator）**：
   - 需支持普通、科学、函数、程序员（2/8/10/16 进制转换）与分数自然书写显示（如 `0 + 0 + 650/2 = 325`）；支持键盘快捷键与流畅动效。
5. **Autonomous（自动化）**：
   - 左侧任务列表（Task 1/2/3），右侧节点流画布（`Start Trigger` → `Activate` / `Working` / `Stop` 连线）；演进方向为类似虚幻引擎的蓝图（Blueprint）节点系统。
6. **回溯（Saves）**：
   - 开关页（On/Off 切换，不作为最终界面）。
   - **回溯历史界面（目前设计）**：类似 Time Machine 的三维叠层历史桌面浏览，底部显示时间戳（如 `2027 7/27, 11:45:14`）与变更摘要（`[+] Opened About` / `[-] Delete 6 bit` / `[-] Remove 1 Program`）；点子方向：实时增量快照。
7. **安装器（Stacks）**：
   - **系统安装向导**：步骤顺序为 `Language` → `Location` → `Keyboard` → `Partition & Encrypt` → `Net & Mirrors` → `User` → `Install`（支持预装应用选择与实时进度）→ `Done`。
   - **开机加载画面**：居中 M4KK1 `| V |` 标志（带呼吸灯效果）+ `initiating DE...` 进度条。
   - **系统内安装器（Stacks）**：显示当前安装任务（`Now installing: Demos 67%`）、待安装队列（`Scheduled`）与已完成列表（`Completed`）。

---

### 2.4 应用生态四层体系

- **第 I 层（系统核心与基础预装）**：
  - `Files`、`Preference`、`Terminal`
  - 基础套件：`Disk Utility`、`Resources`（原 sysmon）、`Player`、`Calendar`、`Clock`、`Calculator`
  - `Stacks`（安装器）、`Mail`
- **第 II 层（系统扩展套件）**：
  - `PkgMgr`（包管理器）
  - 杂项套件：`Recorder`、`Albums`、`Papers`、`Fonts`、`Saves`（回溯）
  - `Autonomous`、`Cylinder`、`Todo`
- **第 III 层（通过 PkgMgr 获取的官方外部生态）**：
  - 办公套件：`Write`、`Demos`、`Charts`、`Notes`
  - 开发套件：`Altr`（代码编辑器）
  - 浏览器：`Turing`（四发布通道：`Turing` / `Turing Ahead` / `Turing Nightly` / `Turing LTS`）
  - 编程语言与运行时：`OpenJDK`、`OpenJRE`、`Python`、`Node.js`、`Go`、`Rust`、`Zig`、`Swift`、`CCF (Compiler Collection Forked)`
  - 其余开发工具（待扩展）
- **第 IV 层（专业创作生态，经 PkgMgr 获取）**：
  - 创作套件：`M²Ovie`（视频剪辑等）

---

### 2.5 文件格式、安装方式与版本号规范

- **应用格式**：`.prog`（Program 封装格式，包含元数据头 + ELF 可执行映像或应用包目录）
- **源码标准打包格式**：`.tar.gz` 或 `.tar.xz`
- **脚本格式**：M4SH Script 使用 `.4sh`
- **动态库格式**：`.lf`（Library File；保留 `.m4ll` 兼容）
- **安装器**：`Stacks`（图形）/ `pkgmgr`（命令行）
- **三种安装方式**：
  1. 通过 `PkgMgr` 图形界面或命令 `pkgmgr -i <pkg>` 安装；
  2. 双击预编译的 `.prog` 文件安装/启动；
  3. 右键 `.tar.gz` / `.tar.xz` 利用编译器本地编译安装（包内需含 `install.4sh`），或在源码目录通过 `pkgmgr -ic ./configure` 编译安装。
- **版本号格式**：
  - 标准：`M.m.p, build:<build>, date:<YYYYMMDD>, codename:"<codename>"`
  - 示例：`1.0.0, build 221, date 20270727, codename "Irregular Fix"`
  - **LTS 策略**：LTS 版本需经 2 个月验证周期确认稳定，随后提供 10 个月更新维护（即总生命周期为 1 年）。

---

### 2.6 长期创意点子清单（全部纳入路线图）

- [ ] **快捷查看源码**：在任意界面控件上可唤出「查看源码」，并由默认编辑器（Altr）直接跳转至对应源码行。
- [ ] **热更新 / 不重启重编**：支持不重启系统直接重新编译与更新组件（理想目标覆盖 Ring 0，最低必须完整支持 Ring 3 用户态热替换）。
- [ ] **环境光照图标阴影**：通过摄像头采集环境光照方向，动态调整桌面图标侧面投影与高光。
- [ ] **AI 锯齿与推理优化**：在高像素密度（高 PPI）设备上引入轻量 CNN 抗锯齿管线，并增加 Transformer 与 CNN 计算系列库。
- [ ] **回溯实时化**：将 `Saves` 桌面回溯从离散快照升级为实时增量时间带。
- [ ] **全局 Todo 聚合**：`Todo` 应用自动扫描工作区所有源码文件中的 `TODO` 注释并集中追踪。
- [ ] **Autonomous 蓝图化**：将 `Autonomous` 升级为类虚幻引擎（Unreal Blueprint）的可视化节点图编程系统。

---

## 三、多阶段总实施路线图（Phase 1 – Phase 5）

为确保每一阶段均可在真实构建与 QEMU 门禁下可验证交付，全部手稿内容拆分为 5 个阶段推进：

### Phase 1：桌面外壳范式切换 + 规范地基（本阶段交付）
- **规范与内核地基**：
  - `VERSION` 增加 `DATE`、`CODENAME`，贯通 `build_krn.sh`、`kernel.h`、`kmain.c`、`uname` 与 About 面板。
  - 动态加载器 `ldso.c` 切换至 `.lf` 标准（兼容 `.m4ll`）并补充内核白盒自测。
  - PS/2 键盘驱动暴露 `KEYBOARD_MOD_SUPER (0x08)`，完整打通 `Sys` 键全局热键且无字符泄漏。
  - `m4sh` 支持 `.4sh` 脚本直接执行、`.prog` 包识别，新增内建 `pkgmgr`（`-i` / `-ic` / `list` / `info`）与 `todo`（源码 `TODO` 聚合扫描）命令。
- **图形与图标**：
  - `icons.c` 新增 M4KK1 `| V |` 几何系统标志及全部手稿新应用图标（Turing / Papers / Autonomous / Cylinder / Stacks / Write / Demos / Charts / Notes / PkgMgr / Mail / Todo）。
- **Sprach 桌面外壳重构**：
  - 依据 12.4 决策**移除常驻 Dock**，改造为 **`Alt+Tab` 底部动态胶囊切换条**（无应用/全屏时自动隐藏）。
  - 完整实现 `Sys` 快捷键体系：`Sys+D`（显示桌面）、`Sys+Shift+D`（预览桌面）、`Sys+Tab`（Coverflow 透视切换器）、`Sys+Space`（两段式虚拟桌面概览：单次平铺当前桌面 / 二次 2×2 虚拟桌面网格）+ `Ctrl+滚轮` 切换虚拟桌面、`Sys+L`（锁屏 + Autonomous 卡片 + 解锁动画）、`Sys+N`（可滚动通知中心 + 合并 Now Playing 波形条）、`Sys+R`（7×4 Launchpad + 底部 `Recent Pic / Paste Board / Files` 快捷条）、`Sys+Z`（Bypass 快传悬浮面板）。
  - 升级顶栏控制中心（亮度/音量滑条、Wi-Fi/蓝牙状态开关、截图、用户、电源按钮、分级变色电池图标）与新版「关于 M4KK1」卡片。

### Phase 2：第 I / II 层核心应用全面升级与补齐
- **Player 第 3 版**：黑胶唱片机转动视图 + 唱臂进度联动 + 2 版 Coverflow 切换 + SB16 音频播放对接。
- **Preference 第 2 版**：存储柱状分析视图（读取真实 ATA/YAFS 分区容量）+ 动态壁纸帧序列引擎 + 外观/控制项统一。
- **Files 增强**：右键顶部 5 图标快捷栏（剪切/Bypass/拷贝/重命名/删除）+ `.tar.gz`/`.tar.xz`/`.prog` 专属上下文菜单。
- **Calculator 增强**：科学函数、自然分数渲染、2/8/10/16 进制程序员模式。
- **新 GUI 应用落地**：`Autonomous`（蓝图节点画布原型）、`Saves`（基于 YAFS 快照的时间机器界面）、`Stacks`（系统内安装队列 UI + 引导安装向导）、`Todo`（带源码 `TODO` 聚合的 GUI 界面）、`PkgMgr`（GUI 包管理商店）、`Mail`、`Papers`、`Albums`、`Recorder`、`Fonts`、`Cylinder`。

### Phase 3：热更新、包生态与第 III 层办公/开发套件
- **Ring 3 不重启热更新**：结合 M3 动态链接（`.lf`）与进程重启/状态接管机制实现用户态应用与服务热重编替换；探索 Ring 0 可加载模块热替换。
- **快捷查看源码**：Copland 表面元数据携带源码路径与行号，Ctrl+Shift+右键控件唤起 `Altr` 定位。
- **办公套件（Write / Demos / Charts / Notes）**：基于统一 M4K UI Kit 与文档模型落地。
- **压缩包编译链路**：`.tar.gz`/`.tar.xz` 解压器 + `install.4sh` 自动化构建管线 + `CCF` 编译器封装。

### Phase 4：硬件驱动扩展与 amd64 全用户态迁移
- **存储与电源硬件**：AHCI/NVMe 驱动、ACPI 电源管理与真实电池电量上报、实时块缓存与 YAFS 日志恢复。
- **总线与外设**：USB xHCI/UHCI 栈、UVC 摄像头采集框架（为光照阴影铺路）、网络栈 DHCP + 完整 TCP 拥塞控制 + TLS 1.3。
- **amd64 完整桌面**：将 M3 的 amd64 Ring 3 ABI 扩展至 Copland/Sprach 与全套用户态 ELF64 迁移，打破 i386 虚拟地址空间天花板（为浏览器与现代运行时提供前提）。

### Phase 5：Turing 浏览器、多语言运行时与 AI 图形/推理
- **Turing 浏览器**（`Turing` / `Ahead` / `Nightly` / `LTS` 四通道）：HTTP/2+TLS 网络层、HTML5/CSS 排版引擎与 JS 解释器/JIT 渐进构建。
- **语言运行时移植**：按复杂度分批移植 `Python`（CPython/MicroPython）、`Zig`、`Go`、`Rust`、`Node.js`、`OpenJDK/OpenJRE`、`Swift` 与 `M²Ovie` 创作套件（含视频编解码器，顺带原生解锁 `.mp4` 动态壁纸）。
- **AI 与传感创意落地**：轻量级 CNN 抗锯齿着色器 + Transformer/CNN 张量基础库；基于 UVC 摄像头的实时环境光照估算与桌面图标动态阴影渲染。
