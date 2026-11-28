# M4KK1 项目进展与实现简报

> **读者**：Gemini（接手 / 并行开发）
> **与 `AGENTS.md` 的分工**：AGENTS.md 是「必须遵守的规范」；本文是「现在做到哪了、
> 关键部件怎么实现的、踩过的坑怎么解的、接下来可以怎么并行推」。
> 不复述规范，只补 AGENTS.md 里没有的信息。
> **时效**：2026-11-28，对应提交 `c6355dd`。所有数字均可按 §5 的命令复核。

---

## 1. 开发进度

### 1.1 阶段总表

| 阶段 | 内容 | 验收证据 | 状态 |
| :--- | :--- | :--- | :--- |
| S0 | 删除占位 arch 树；`check_arch_purity.sh` 闸门（基线 44 处/7 文件，只减不增） | `make check-arch` | 封板 |
| S4 | `sys/src/arch/amd64/` 长模式内核（仅内核，无 64 位用户态 ABI） | `make test-amd64` → 20 pass | 封板 |
| S5 | `spawn` / 真 `brk` / `nice`；PCB 尾部追加约束 | `make test-selftest` → 16 pass | 封板 |
| S6 | YAFS 落 ATA 真实分区，跨重启持久 | `make test-persist`（两次启动） | 封板 |
| U0 | 止血：7 项 P0 缺陷（含默认口令、测试假阴性） | 回归套件 | 封板 |
| U1–U4 | libui 四层、桌面外壳可用化、应用改造、一致性打磨 | 回归套件 + QEMU | 封板 |
| U5 | Apple 设计语言：真 alpha 合成、设计令牌、外壳与窗口统一 | `fa6828a`，QEMU 逐项截图 | 封板 |
| U6 | 程序化 squircle 图标 + 桌面「单击选中 / 双击打开」 | `c6355dd`，QEMU 截图 | 封板 |
| U7–U8 | 命令行可日用化：shell 通配符（`*`/`?`/`[a-z]`，含多级目录）、`$?`/`&&`/`||`、用户可创建符号链接（`symlink`/`readlink` 两个系统调用）、16 个新命令（`sed sort uniq tr find tee seq basename dirname which du ln true false printf`）、`ls`/`wc` 重写、15+1 份 man 页 | U8 白箱回归（`tools/build/u8_cmds.sh`）+ 全部 man 页烘入镜像 | 封板 |

**含义**：S0/S4/S5/S6 与 UI 六轮的成果已验收，**不要重做**；改动它们时以本文 §2 的约束为准。

### 1.2 子系统状态矩阵

四态：**已交付**（可用且有测试）/ **可用但薄**（能跑，功能面窄）/ **桩**（有代码未接线）/ **未实现**。

| 子系统 | 位置 | 状态 | 说明 |
| :--- | :--- | :--- | :--- |
| 引导 | `sys/src/kernel/kmain.c` | 已交付 | GRUB multiboot → kmain |
| 内存 | `sys/src/mm/` | 已交付 | 页分配、`brk`、`mmap/munmap`、`meminfo` |
| 交换 | `sys/src/mm/swap2/` | 桩 | 有源码与设计文档，**未接入链接** |
| 进程/调度 | `sys/src/kernel/process.c`、`proc/` | 已交付 | fork/spawn/kill/wait/nice/priority |
| 信号 | `sys/src/kernel/signal.c` | 已交付 | 基本投递与处理 |
| 命名空间/会话 | `sys/src/kernel/namespace.c`、`session.c` | 已交付 | 多会话注册、`setns` |
| VFS | `sys/src/fs/`（super/vfs/open/read/write/mount/writeback…） | 已交付 | 分层：super → inode → file |
| YAFS | `sys/src/fs/yafs/core/yafs/btree.c`、`yafs_vfs.c` | 已交付 | B+ 树 + ATA 分区，跨重启持久 |
| devfs / procfs | `sys/src/fs/devfs/`、`procfs/` | 已交付 | 设备节点、进程信息 |
| 键盘/鼠标 | `sys/src/drivers/keyboard/`、`mouse/` | 已交付 | PS/2，鼠标走相对位移 |
| 显示 | `sys/src/kernel/video/vesa.c` | 已交付 | VESA 线性帧缓冲 + alpha 合成 |
| ATA | `sys/src/kernel/drivers/ata.c` | 已交付 | PIO，YAFS 的落地层 |
| SB16 | `sys/src/kernel/drivers/sb16.c` | 可用但薄 | 单声道 PCM 播放（`play_pcm`） |
| 网络 | `sys/src/net/`（e1000/arp/net/tcp） | 可用但薄 | 见下 |
| Copland 合成器 | `sys/src/copland/` | 已交付 | 表面合成、圆角、阴影、半透明 |
| Sprach 外壳 | `usr/src/sprach/sprach.c`（约 1.8 万行） | 已交付 | 菜单栏/Dock/Launchpad/窗口管理 |
| libgui | `usr/src/lib/libgui.c` | 已交付 | 登录界面绘制原语 |
| 设计令牌 | `usr/src/lib/ui_apple.h` | 已交付 | 颜色/圆角/材料/壁纸唯一来源 |
| 图标 | `usr/src/lib/icons.c` | 已交付 | 纯程序化 squircle 集，无位图资产 |
| 用户态工具 | `usr/src/cmd/`（74 个 `.c`） | 已交付 | 见 §1.3 |
| PCC 自举 | `usr/src/tools/pcc/` | 已交付 | 装为 `/bin/pcc`、`/bin/cc` |
| amd64 后端 | `sys/src/arch/amd64/`（4 个文件） | 可用但薄 | 仅内核；无用户态 ABI |
| SELinux 式模块 | `sys/src/security/selinux.c` | 桩 | **未编译/未链接** |
| 桩库 | `sys/src/lib/stubs.c` | 桩 | 未编译 |

**网络栈的真实边界**（容易误判，特此写明）：

- 内核侧**已接线**：`e1000.o net.o arp.o tcp.o syscall_net.o` 均在 `build_krn.sh` 链接表内，`kmain` 第 253 行调用 `mkrn_net_init()`。
- 暴露的系统调用是 **0x90–0x95** 六个：`NETINFO` / `PING` / `TCP_CONNECT` / `TCP_SEND` / `TCP_RECV` / `TCP_CLOSE`。
- **没有** BSD socket 抽象（无 `socket/bind/listen/accept`），**没有**服务端能力，`ping` 只有单等待者（同步语义）。
- 用户态工具：`ifconfig`、`ping`、`wget` 存在；域名解析能力未验证。
- 因此状态是「能发能收的直连 TCP」，不是「可移植 socket 层」。

### 1.3 规模

| 指标 | 数值 | 复核命令 |
| :--- | :--- | :--- |
| 内核代码 | 31,646 行（`.c/.h/.asm`） | `find sys/src -name "*.c" -o -name "*.h" -o -name "*.asm" \| xargs wc -l \| tail -1` |
| 用户态代码 | 9,721 行（`usr/src` 下 `.c/.h`） | 同上，路径换 `usr/src` |
| 系统调用 | 60 个（`M4K_SYS_*`）+ 网络 6 个（0x90–0x95） | `grep -c "#define M4K_SYS_" sys/src/include/m4k_syscall.h` |
| 用户态程序 | 93 个 `.c` | `ls usr/src/cmd/*.c \| wc -l` |
| 回归用例 | 43 pass / 0 fail / 2 skip | `make test` |
| 白箱自测 | 16 pass / 0 fail | `make test-selftest` |

### 1.4 已知缺口（反向清单）

这些不是 bug，是「还没有的东西」，直接构成 §4 的任务池：

1. **无 socket 抽象层**，无监听/服务端，无 UDP、DNS。
2. **无窗口拖拽与缩放**：窗口位置由应用自定，WM 只管最小化/关闭/叠放。
3. **无剪贴板**，跨应用复制粘贴不存在。
4. **无输入法**，只有 ASCII 点阵键盘输入。
5. **无多用户会话切换 UI**：内核有 sessions，外壳只有一个前台会话。
6. **amd64 无用户态**：`int 0x80/0x4D` + 固定链接地址在 64 位不成立。
7. **无交换**、无内存压力回收。
8. **无设备热插拔/枚举总线**（PCI 有基础扫描）。
9. **无包管理、无动态链接**（静态链接 + 固定镜像地址）。
10. **PCC 不能编内核**（内核头文件是 GCC 专用）。

---

## 2. 关键实现方式

每条只写「本项目的具体做法 + 为什么必须这样」，不写通用原理。

### 2.1 启动与执行链

```
GRUB(multiboot) → kmain → init → mdm(登录界面) → sprach(外壳) → fork+spawn(应用)
```

- `kmain` 顺序：控制台 → 内存 → 中断/IDT → 驱动 → 网络 → VFS/YAFS → 会话 → 起 `init`。
- `init` 拉起 `mdm`；`mdm` 校验口令后写共享内存会话标志，再 `spawn` `sprach`。
- `sprach` 是**唯一**窗口管理者：应用只注册共享内存表面，不直接碰帧缓冲。
- 应用启动统一走 `fork` + `m4k_spawn(path)`，子进程立即 `m4k_exit(1)` 让父进程继续。

### 2.2 进程与地址空间

- PCB 是 `mkrn_process_t`。**硬约束**：`idt.asm` 把 `user_frame` 硬编码在偏移 **204**，`process.c` 用 `_Static_assert` 守着。**新字段只能追加在结构体末尾**。
- `brk` 是真实现（S5），不是桩；`mmap/munmap` 另行提供。
- **僵尸回收是外壳的责任**：`sprach` 主循环用 `waitpid(-1, WNOHANG)` 排空。漏掉这一步会导致 ELF 固定镜像窗口 `0x1D00000` 不被释放，同一程序第二次启动 `execve: image ... collides with pid N`（见 §3 第 1 条）。
- 应用二进制**静态链接到固定地址**，因此同一程序不能有两个实例同时运行——这不是缺陷，是当前链接模型的直接结果。

### 2.3 内存

- 物理页分配器（`sys/src/mm/memory.c`）+ 每进程地址空间。
- 用户态拿到的是线性映射的堆（`brk`）与匿名映射（`mmap`）。
- `meminfo` 系统调用把统计送到用户态（System Monitor 的数据源）。
- **没有换页**：`swap2/` 存在但未接线，内存耗尽即失败。

### 2.4 文件系统

分层：`super.c`（挂载点）→ `vfs.c`（路径解析、命名空间）→ `open/read/write/close` → 具体 FS → `yafs/`。

两个**必须遵守的时序约束**（违反会「能挂载但 open 全失败」）：

1. 每次 VFS 写后必须 `mkrn_yafs_dev_set_root()`——否则下次启动根指针指向旧块。
2. btree 分裂后必须同步更新 superblock；分裂而 superblock 不更新 = 新子树不可达。

其他：`writeback` 控制回写时机；`devfs` 提供 `/dev` 节点；`procfs` 提供进程信息；
`aio`/`anon` 是在位但窄的辅助路径。

### 2.5 图形栈

```
应用 → 共享内存表面(shm->surfaces[slot]) → Copland 合成器 → VESA 帧缓冲
```

- 表面结构尾部追加了 `opacity / radius / shadow` 三个字段，**0 = 旧行为**，这是兼容策略：老应用不填也能正常显示。
- 合成器对 `opacity < 255` 的表面走 alpha 路径，并绘制 4 环阴影。
- 内核 `vesa_blit_alpha_core()` 支持**圆角 + 角部抗锯齿 + 子矩形**。
  **子矩形是正确性要求，不是优化**：增量合成只混交集，否则半透明层会被叠两次，颜色偏深。
- 两个底层系统调用：`0x4D000060`（alpha blit）、`0x4D000061`（实心圆角填充，用于嵌套阴影）。

### 2.6 自举链（PCC）

- 源码 `usr/src/tools/pcc/pcc.c` + `pcc_shims.c`；构建时优先用 `i386-pc-m4kk1-pcc`，回退宿主 gcc。
- 产物 `pcc.elf` 装为 `/bin/pcc` 与 `/bin/cc`——**系统内可以编译 C**。
- 运行时库 `usr/src/lib/m4k_libc/libpcc.a`（stdio/string/stdlib/unistd/errno 的 `*_pcc.o`）。
- **不能编内核**：内核头文件（`multiboot.h` 等）是 GCC 专用语法，内核仍由宿主 gcc 编译。
- 因此「自举」的准确含义是：**用户态 C 程序可在系统内编译**，不是「内核可自举」。

### 2.7 设计语言实现

- `usr/src/lib/ui_apple.h` 是**唯一**令牌来源：颜色、圆角、间距、材料不透明度、壁纸表。
- 材料不透明度取 **98%**（`UA_OP_MENU`），不是 Web 常见的 60–80%。理由：本系统**没有背景模糊**，半透明就是与背后可读文字直接混合；实测 95% 时菜单里仍能读出桌面图标标签的鬼影，比不透明更糟。
- 壁纸表只有一份，被外壳、登录界面、设置预览三处共同读取（历史上是三份副本，已经漂移）。
- 图标是 `icons.c` 的程序化生成（squircle 底板 + 笔触符号），**不要引入 PNG 位图资产**——旧的 `icons_data` 资产集已删除。

---

## 3. 解决方案集

每条四段：现象 → 根因 → 解法 → **可迁移教训**（最后一列才是给 agent 的价值）。

| # | 现象 | 根因 | 解法 | 可迁移教训 |
| :-- | :--- | :--- | :--- | :--- |
| 1 | 关掉应用后再点图标永远打不开 | 外壳从不回收子进程；僵尸仍占固定 ELF 镜像窗口 `0x1D00000`，`execve` 报 `image ... collides` | 主循环 `waitpid(-1, WNOHANG)` 排空 | `execve` 失败先查僵尸与镜像窗口，别先怀疑内存 |
| 2 | 登录界面 `[EXC] vec=23`（#GP） | `libgui` 整数开方在 `t==0`（首行角点 `dy==r`）除零 | 加 `if (t > 0)` 保护 | 从内核抄算法要连防御分支一起抄 |
| 3 | 菜单里能读出桌面图标标签鬼影 | 95% 不透明度 + 无模糊 = 与文字直接混合 | 提到 98% | 有文字的场景，半透明要按可读性倒推，不是按"好看"取 |
| 4 | 点菜单外部菜单不关闭 | 根本没有 dismiss 路径 | 补路径，并**吞掉**该次点击 | 弹层要有三个出口：选中、Esc、点外部 |
| 5 | 应用名压住 "Window" 菜单标题 | 名称直接画在 `x=62`，长度不定 | 固定 92px 上下文槽 | 不定长文本不能画在定长布局的固定坐标 |
| 6 | 设置里选 Forest，登录界面仍是经典蓝 | 壁纸色板有三份副本且已漂移 | 合并为单一表 | 同一语义的数据只能有一处定义 |
| 7 | 107 个文件一碰就整文件 diff | blob 是 CRLF 而 `.gitattributes` 声明 `eol=lf` | 单独做纯行尾归一化提交 | 用 `--ignore-all-space` 证明"内容零变化"，再提交 |
| 8 | 自动化点击落点不准 | QMP 相对鼠标是 **9 位**位移，位移绝对值超过 255 被截断 | 分块 ≤200 多步移动 | 相对输入设备不能用大步长「归零」 |
| 9 | Launchpad 图标错位 | `LP_ICON_*` 与 `SP_ICON_*` 编号不同却被直接透传 | 拆「按名查表」与「按类查表」两个函数 | 两套枚举永不隐式转换 |
| 10 | 编辑器有关闭热区却看不见按钮 | 自绘标题栏时代遗留 | 统一走 `ga_chrome()` | 热区必须与可见控件一一对应 |

---

## 4. 下一步：Agent 集群路线图

### 4.0 工作模型（先读这段，否则 D 部分只是愿望清单）

**切分原则**：文件不相交 > 功能内聚。两个 agent 改同一个文件，收益归零。

**接口契约先行**：跨模块任务先落地头文件（谁定义、谁消费），再并行实现。

**冲突热点（禁止并行修改）**：

| 文件/区域 | 原因 |
| :--- | :--- |
| `usr/src/sprach/sprach.c`（约 1.8 万行） | 单文件承载外壳全部逻辑，任何两处改动都会冲突 |
| `sys/src/include/m4k_syscall.h` + `syscall_m4k.c` | 系统调用号是全局唯一资源 |
| `mkrn_process_t`（PCB） | 布局被 `idt.asm` 偏移 204 锁死 |
| `sys/src/copland/compositor.h` | 表面结构与所有应用共享 |
| `usr/src/lib/ui_apple.h` | 令牌全局共享，改一个值影响全部 UI |

**每个任务的验收门禁模板**（四道，缺一不算完成）：

1. `./tools/build/build_krn.sh --full` 无 `error:`
2. 相关测试绿：`make test` / `make test-selftest` / `make test-persist` / `make test-amd64`
3. QEMU 实机证据：截图或串口关键字（`SELFTEST SUMMARY`、无 `[EXC]`、无 `collides with`）
4. 提交消息符合 `AGENTS.md §3.3`，分支只能是 `ahead`

### 4.1 批 1：立即可并行（文件天然隔离）

| 任务 | 改动面 | 并行安全性 | 验收 |
| :--- | :--- | :--- | :--- |
| 网络：加 socket 抽象层 | `sys/src/net/` + 新 `syscall_net.c` 分支 + `m4sh` 封装 | 契约先行（先定 `socket/bind/listen/accept` 号段） | `ping` 仍通；新增 echo server 自测 |
| 网络：UDP + DNS | `sys/src/net/`（新文件） | 可并行（不与 TCP 改动同文件） | `wget` 能用域名 |
| 驱动：补齐输入设备 | `sys/src/drivers/`（新目录） | 可并行 | 新设备在 `/dev` 出现并可读 |
| SB16 立体声/混音 | `sys/src/kernel/drivers/sb16.c` | 可并行（单文件独占） | 播放不破音，`play_pcm` 回归 |
| 单应用深化（任选） | `usr/src/cmd/<app>.c` 单文件 | 可并行 | 应用截图 + 无回归 |
| 测试补强 | `tools/testing/`（新脚本） | 可并行 | 新用例能捕获至少一个已知边界 |
| 文档与 man 页 | `docs/` | 可并行 | 与代码行为逐条对照 |

### 4.2 批 2：需契约先行的模块

| 任务 | 前置契约 | 说明 |
| :--- | :--- | :--- |
| 窗口拖拽/缩放 | 表面结构加 `x,y` 或新增 WM 消息 | 必须先定「位置归 WM 还是归应用」，否则两个 agent 各写一半 |
| 剪贴板 | 新 syscall 号段 + 数据格式 | 先定格式（纯文本/MIME），再并行做生产者与消费者 |
| 多窗口合成性能 | 无（只改 `compositor.c`） | 但与合成器其他改动互斥，需串行排队 |
| 主题系统（浅/深色） | `ui_apple.h` 令牌结构 | 令牌要从宏改成运行时查表，这是全局改动，**单独一人**做 |
| 会话切换 UI | 会话协议 | 内核 sessions 已有，缺 UI 与切换语义 |

### 4.3 批 3：串行高风险（不要并行）

| 任务 | 风险 |
| :--- | :--- |
| 内核 API / 系统调用表变更 | 全局唯一资源，且牵动所有用户态 |
| amd64 用户态 ABI | 需重做调用约定与链接模型（`int 0x80` 固定地址在 64 位不成立），是架构级决策 |
| PCB 布局调整 | 偏移 204 硬编码，需同步改 `idt.asm` + `_Static_assert` |
| 动态链接 | 与「固定镜像地址 + 静态链接」模型直接冲突，需先设计再动手 |

### 4.4 里程碑建议

- **M1 体验闭环**：批 1 的应用深化 + 测试补强。目标——桌面日常可用的观感与稳定性。
- **M2 可用性**：批 2 的拖拽/缩放 + 剪贴板 + 主题。目标——从「能看」到「能用」。
- **M3 架构扩展**：批 3 的 amd64 用户态 ABI + 动态链接。目标——摆脱 32 位固定地址模型。

### 4.5 给集群调度者的三条经验

1. **先派 1 个 agent 写契约，再放 4 个并行**——契约没落地就并行，合并成本高于串行。
2. **每个 agent 交付时必须带 QEMU 证据**，否则「写完了」等于没写（本项目历史上多次出现「文件写了但没验证」）。
3. **`sprach.c` 任何时刻只允许一个 agent 持有**，其他人排队。

---

## 5. 权威源与自查方法

**该信谁**：

| 主题 | 权威源 |
| :--- | :--- |
| 规范、分支、提交格式 | `AGENTS.md` |
| 设计令牌与「刻意不同」 | `docs/zh_CN/design/ui-apple-design.md` |
| 系统调用号 | `sys/src/include/m4k_syscall.h`（网络在 `syscall_net.c` 头部注释） |
| 构建模式 | `./tools/build/build_krn.sh --help` |
| 本文数字 | 下列命令 |

**复核本文是否过时**（任何一条对不上，说明代码已前进，以代码为准）：

```bash
grep -c "#define M4K_SYS_" sys/src/include/m4k_syscall.h   # 期望 60
ls usr/src/cmd/*.c | wc -l                                  # 期望 93
grep -c "M4K_SELFTEST" sys/src/kernel/selftest.c            # > 0
ls usr/src/tools/pcc/pcc.c usr/src/lib/ui_apple.h           # 均存在
git log --oneline -3                                        # 本文件对应 c6355dd
```

---

**文档定位**：这是给 LLM 的工程简报，不是用户手册。发现与代码不符时，先改代码再改本文，或明确标注「文档滞后」。
