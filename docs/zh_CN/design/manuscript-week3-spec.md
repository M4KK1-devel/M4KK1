# 第三周 · 系统边界与工程流程

7 页手稿给出接口和工程要求。实现情况分开查阅[架构支持](../../../arch/README.md)与[贡献流程](../../../CONTRIBUTING.md)。

以下内容按历史记录保存。原始照片留在本地，文中的进度仅对应记录时点。

## 一、Week 3 核心目标总览（`1.jpg`）

| 领域 | 核心目标 | 工程落点 |
| :--- | :--- | :--- |
| **网络相关** | • 互联<br>• 无缝切换 | `mount --net-mount`（Plan 9 `import` 风格远程/双向/设备挂载）+ Settings → SSH `Mount Connection` |
| **内核态** | • 直接修改寄存器比特以对 TLB（快表）进行优化<br>• 直接利用快照进行原子操作 | `sys/src/arch/m4kk1/mmu.c` + `sys/src/mm/paging.c`（`CR4.PGE` + `PAGE_GLOBAL` + `invlpg` + `/proc/tlb`）；YAFS CoW 根指针原子事务（`mkrn_yafs_atomic_*`） |
| **用户态** | • 将驱动移出内核态，在此基础上压缩内核使热编译逐步可行 | 按进程隔离的 `/lib` `.4df` 驱动/库命名空间（由 `.4sh` 声明访问视图），修改驱动无需重启内核 |
| **安全** | • 胁迫密码，创建无头终端<br>• 句柄绝对管理，对正在进行的进程修改（插入修改、进程控件拆分） | 登录/锁屏胁迫口令（加盐 SHA-256，零硬编码）→ 静默进入无头隔离终端；内核能力句柄表 `mkrn_handle_*` + `mdb` 实时插入修改与进程控件拆分 |

---

## 二、7 页手稿逐页规格归档

### Page 1（`1.jpg`）— 新一轮目标清单（Week 3）
- **网络相关**：互联、无缝切换。
- **内核态**：
  - 直接修改寄存器比特以对 TLB（快表）进行优化。
  - 直接利用快照进行原子操作。
- **用户态**：
  - 将驱动移出内核态，在此基础上压缩内核使热编译逐步可行。
- **安全**：
  - 胁迫密码，创建无头终端。
  - 句柄绝对管理，对正在进行的进程修改（插入修改，进程控件拆分）。

---

### Page 2（`2.jpg`）— 内核态修改（`.4df` 驱动移出内核 + `/lib` 进程命名空间 + TLB 优化）

1. **将驱动（`.4df`）文件自内核中移出，并作为访问控制**
   - `/lib` 文件受各类 `.4sh` 文件决定访问命名空间，且剔除内核驱动使对驱动修改时无需重启等必要操作。
   - **按进程隔离的 `/lib` 访问机制**：在 `/lib` 下，进程 A 与进程 B 读取的 `.4df` 库文件未必相同，因可依靠 `.4sh` 文件使进程确定所需文件。即进程 A 中的 `/lib` 包含文件与进程 B 中的 `/lib` 包含文件可不一致（似独立分段/沙箱视图）；同时可依此于进程出错时精确定位库文件进行调试。
2. **优化 TLB 快表**
   - 传统全量刷新 CR3 方式操作 TLB 快表并非优雅；改为直接通过控制寄存器比特（x86 `CR4.PGE` 位 + 内核页 `PAGE_GLOBAL` 标记 + 单页 `invlpg` 定向失效）减少上下文切换时的内核 TLB 颠簸，并在 `/proc/tlb` 暴露命中/定向刷新统计。

---

### Page 3（`3.jpg`）— `Makki`：系统可验证性声明语言（`.4df`）

1. **能力接口为一等声明（编译主产出是能力句柄类型）**
   ```makki
   capability (handle:handle:device) Camera {
       capture(format: Format, quality: 1..100) -> Image;
       stream(format: Format) -> Stream<Frame>;
       grant(to [Process], ops [capture]) -> Cap<Camera>;
   }
   ```
2. **对象 Schema 即持久化**
   ```makki
   object (object:schema:object) Note {
       id: Uuid;
       body: Text;
       tags: Set<Text>, Set<Note>;
       created: Timestamp;
   }
   ```
3. **注释语法**：`#这是注释，两个井号之间就是#`
4. **语法风格**：
   - 声明式为主，**没有函数体，没有控制流**。
   - 需要逻辑就在文件开头使用 `@<logic.4sh>`（包含根目录的 `.4sh`，使 `.4sh` 可访问调用）。
   - 工具链命令：编译 `ccf build -Of`、CI 检查 `ccf check`、统一格式化 `ccf fmt`。
5. **参考**：`.nix` 文件。
6. **文件名**：`.4df`（M4KK1 define）文件，可直接作为系统库/驱动声明文件。

---

### Page 4（`4.jpg`）— `CCF`（Compiler Collection Forked）与 `MDB`

1. **`CCF` 支持语言（17 种）**：
   `Ada`, `ASM`, `C`, `C++`, `D`, `Fortran`, `Go`, `Haskell`, `Java`, `Kotlin`, `Lua`, `OCaml`, `Pascal`, `Rust`, `TypeScript`, `Zig`, `Makki`
2. **`CCF` 支持命令（11 个二进位工具子命令 + Makki 工作流）**：
   `ccf as`, `ccf ld`, `ccf ar`, `ccf objcopy`, `ccf objdump`, `ccf nm`, `ccf size`, `ccf strip`, `ccf readelf`, `ccf strings`, `ccf close`（以及 `ccf build [-Of]`, `ccf check`, `ccf fmt`）。
3. **`MDB`（M4KK1 Native Debugger）**：
   原生进程与二进制调试器，配合 Week 3 安全目标支持句柄表审查（`--handles`）、运行中进程实时插入修改（`--patch`）与进程控件拆分（`--split`）。

---

### Page 5（`5.jpg`）— 网络互联挂载（`mount --net-mount`，参考 Plan 9 `import`）

1. **挂载本机文件系统到远端互联网主机（单向远程控制）**：
   ```bash
   mount --net-mount / 172.102.10.1@testmachine1@/net --remote
   ```
   将本机文件系统挂载至 `172.102.10.1` 上 `testmachine1` 的 `/net`，依靠内核态安全隔离控制远端读写操作。
2. **双向互相挂载与关键操作鉴权（相互可控控制）**：
   ```bash
   mount --net-mount localhost@mymachine@/net 172.102.10.1@testmachine2@/net --remote --verify-req
   ```
   双向互挂，当远端发起关键操作（如调用 `root` 提权）时强制在本机弹出/触发确认验证。
3. **仅挂载对方单个设备**：
   ```bash
   mount --net-mount 172.102.10.1@testmachine3@/net --device 172.102.10.1@testmachine3/dev/camera
   ```
4. **交互界面**：在 **Settings → SSH** 子页下新增 **`Mount Connection`** 管理面板（参考 Plan 9 `import`）。

---

### Page 6（`6.jpg`）— 发布节奏与新版版本号/ISO 命名规划

1. **发布节奏与桌面/移动端版本号统一**：
   - 计划于 **2027 年 11 月 10 日前**发布后，每月 **2 号**发布一次小版本；大版本每 **16–20 个小版本**更新一次。
   - **Desktop 与 Mobile 两个系统统一到同一版本号**。
2. **新版 ISO 命名格式**：
   ```text
   M.m.p.b_(Timestamp)_(branch)_(size).iso
   ```
   - `M`：大版本，每 16–20 个小版本更新一次。
   - `m`：小版本，每月 2 号更新；**奇数为实验版，偶数为稳定版，4 的倍数为长期支持版（LTS，最长支持 18 个月；普通版本支持 6 个月）**。
   - `p`：补丁号，统计自 `feature` 合并至 `ahead` 的提交次数；达到 **20 次**后递增 1 个小版本并由 GitHub Actions 重置计数。
   - `b`：构建号（Build）。
   - `Timestamp`：日期戳，格式 `YYYYMMDD`。
   - `branch`：分支标识，包含 Git 分支（`release`, `ahead`, `lts`）与架构分支（`amd64`, `aarch64`, `i386` 等）。
   - `size`：镜像体积，以 `MB` 为单位。

---

### Page 7（`7.jpg`）— 项目看板与 Issue/PR 标签规范（Kanban Tags）

1. **状态 Tags（以 `$` 开头）**：
   - **主线 Side（`mainline`）**（由 Maintainer 讨论达成）：
     `$discussing` → `$code required` → `$assigned` → `$work in progress` → `$reviewing` → `$approved` → `$merged`
   - **插入 Side（`unexpected`）**（由 Issues 经 GitHub Actions 自动创建）：
     `$fix required` → `$assigned` → `$work in progress` → `$reviewing` → `$merged`
2. **分类 Tags（以 `#` 开头）**：
   - 主线：`#mainline/<大类>-<描述词_下划线分隔>-<日期>`
   - 插入：`#unexpected/<大类>-<描述词>-[可选难度分级]-<最早发现日期>`
3. **主线大类（9 项）**：
   `docs`, `yafs`, `toolchain`, `applications`, `architects`, `sprach`, `kernel`, `i18n`, `drivers`
4. **难度分级（供贡献者评估，每个难度同时最多认领 2 项）**：
   - `L1`：可作为初学者 PR（Good First Issue）
   - `L2`：基础模块改动
   - `L3`：跨模块功能实现
   - `L4`：核心子系统/架构级改动
   - `L5`：仅项目核心成员认领

---

## 三、Week 3 + Week 2 Mobile 工程落地对照表

| 规格条目 | 仓库实现路径 |
| :--- | :--- |
| Week 3 看板与新版版本规范（`6, 7.jpg`） | `CONTRIBUTING.md`, `tools/check_pr_gates.py`, `VERSION`, `tools/build/build_krn.sh` |
| Mobile 触控事件与 `/proc/power` 电池状态机（Week 2 M1/M3） | `sys/src/include/input.h`, `sys/src/drivers/input/input.c`, `sys/src/copland/copland_proto.h`, `sys/src/fs/procfs/mkrn_procfs.c`, `usr/src/sprach/sp_desktop.c` |
| TLB `CR4.PGE` + `invlpg` 优化与 `/proc/tlb`（`1, 2.jpg`） | `sys/src/arch/m4kk1/mmu.c`, `sys/src/arch/m4kk1/include/mmu.h`, `sys/src/mm/paging.c`, `sys/src/fs/procfs/mkrn_procfs.c` |
| YAFS 快照原子事务 API（`1.jpg`） | `sys/src/include/vfs.h`, `sys/src/fs/vfs.c`, `sys/src/kernel/selftest.c` |
| `.4df` 按进程 `/lib` 命名空间 + 绝对句柄管理（`1, 2.jpg`） | `sys/src/include/cap_handle.h`, `sys/src/kernel/cap_handle.c`, `sys/src/fs/procfs/mkrn_procfs.c`, `sys/src/kernel/selftest.c` |
| 胁迫密码 → 无头终端（`1.jpg`） | `usr/src/cmd/mdm.c`, `m4sh/core/m4sh_main.c` |
| `CCF` 17 语言 + 11 命令 + `Makki (.4df)` 解析/检查/格式化（`3, 4.jpg`） | `usr/src/cmd/ccf.c`, `docs/design/examples/Camera.4df`, `docs/design/examples/Note.4df` |
| `MDB` 句柄审查、实时插入修改与进程控件拆分（`1, 4.jpg`） | `usr/src/cmd/mdb.c` |
| `mount --net-mount` + Settings → SSH `Mount Connection`（`5.jpg`） | `usr/src/cmd/mount.c` / `m4sh/core/m4sh_main.c`, `usr/src/cmd/pref_gui/`, `docs/zh_CN/design/m4kk1-system-demo.html`, `docs/zh_CN/design/m4kk1-mobile-demo.html` |
