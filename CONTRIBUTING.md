# 参与 M4KK1 开发

先按[架构支持表](arch/README.md)确定验证目标，再按[测试矩阵](tools/testing/README.md)准备记录。人工贡献采用下文的 feature 分支流程。自动化代理只在 ahead 工作，遵守 [AGENTS.md](AGENTS.md) 的分支限制。

## 提交前的检查顺序

1. 用 git status --short 核对新增、删除和改名。拆分模块时同时检查链接脚本与构建清单。
2. 在不含本机缓存的目录构建补丁，按模块执行回归。说明测试硬件、失败与跳过项。
3. 检查 git diff --cached --check 和 git diff --cached --stat。排除私人资料、磁盘、镜像和账号输出。
4. 按下文要求签署提交，披露 AI 辅助范围，并请对应模块维护者审查。

## 1. 分支策略与命名规范

### 1.1 核心分支

目前 M4KK1 采用以下开发与发布分支体系：

| 分支 | 定位与说明 |
| :--- | :--- |
| `main` | **最新 / 稳定发行分支**。仅接受经过完整验证的 `ahead` 分支合入。 |
| `ahead` | **ahead 版本集成分支**。各 `feature` 分支经优化、测试与审查后合入此分支。 |
| `feature/*` | **主 Pull Request 开发分支**。所有新功能开发、缺陷修复与文档更新均从此分支发起 PR。 |
| `legacy` | 上一正式发行版只读归档分支（维护发布历史）。 |

### 1.2 分支命名规范

所有 PR 分支必须统一遵循以下格式：

```text
feature/[模块]_[更新内容]
```

常用模块缩写（与 `tools/checkout_maintainer.py` 一致）：

| 模块标识 | 说明 | 典型源码路径 |
| :--- | :--- | :--- |
| `docs` | 文档与设计规范 | `docs/`, `README.md`, `CONTRIBUTING.md`, `AGENTS.md` |
| `gui` | 图形桌面与 GUI 应用（Copland / Sprach / 桌面应用） | `usr/src/sprach/`, `usr/src/cmd/*_gui*`, `sys/src/copland/` |
| `kernel` | 单体内核核心、调度、系统调用与驱动 | `sys/src/kernel/`, `sys/src/drivers/` |
| `mm` | 内存管理、分页与 passby 表面区 | `sys/src/mm/` |
| `vfs` | 虚拟文件系统与 YAFS 持久化存储 | `sys/src/fs/`, `sys/src/kernel/vfs/` |
| `net` | 网络协议栈（e1000 / ARP / TCP / UDP / DNS / Socket） | `sys/src/net/` |
| `arch` | 架构后端（i386 / amd64 HAL 与启动代码） | `sys/src/arch/`, `arch/` |
| `m4sh` | M4SH 终端外壳与命令行工具集 | `m4sh/`, `usr/src/cmd/` |
| `vioxide` | Vioxide (`v11de`) 集成开发环境 | `usr/src/cmd/altr/` |
| `m2` | M² 专业创作套件（M²ovie / M²edium / M²ontagem 等） | `usr/src/cmd/m2*` |
| `toolchain` | 编译器与构建工具链（PCC / CCF / libc / 构建脚本） | `usr/src/tools/`, `usr/src/lib/m4k_libc/`, `tools/` |
| `tests` | 回归测试、自测与验收脚本 | `tools/testing/` |

**分支命名示例**：
- `feature/gui_rendered_pipe_fix`
- `feature/vfs_yafs_cow_cache`
- `feature/docs_week2_spec_archive`

---

## 2. 提交之前（Pre-Submission Checklist）

在发起 Pull Request 之前，必须满足以下全部质量要求：

### 2.1 代码与质量要求
- **代码测试覆盖率 ≥ 80%**：核心逻辑、边界条件及错误路径均应被单测或集成测试覆盖。
- **代码注释率 ≥ 10%**：严格遵循 4P1 注释风格（文件头说明、函数级 Doxygen `/** ... */` 注释、关键算法内部 `/* ... */` 注释）。
- **已运行 Linter 与 Formatter**：确保缩进（Tab 宽度 8、K&R 花括号）、命名规范（`mkrn_` / `musr_` / `m4k_`）与安全约束（零 `musr_strcpy`、零 `sprintf(`、零硬编码凭证）全部通过。
- **架构纯洁性闸门**：执行 `make check-arch`，确保架构无关层无新增裸 x86 内联汇编。

### 2.2 本地测试与日志留档
- 已为本次改动编写好对应的**单元测试 / 集成测试**。
- **强烈建议在提交前完整运行一次本地构建与回归套件，并在 PR 中附上运行日志**：

```bash
make iso
make test
make test-selftest
make test-persist
make test-amd64
make check-arch
```

---

## 3. 提交 Pull Request

### 3.1 提交文本格式（PR Description Template）

PR 正文必须包含以下要素（涉及界面或视觉改动时**最好附图**）：

```markdown
## 标题
<type>(<scope>): <简明扼要的变更标题>

## 更新模块
<例如：gui / kernel / vfs / docs>

## 更新内容
- 清晰列出本次变更的功能点、修复根因或架构调整
- 若涉及 UI/图形变更，请在此附上 QEMU 运行截图或前后对比图

## 验证步骤
1. 执行 `make iso && make test`
2. 启动 QEMU 并复现/验证目标交互路径
3. 附上测试输出日志摘要

## AI 辅助编写声明（如适用）
- 是否使用 AI 辅助：是 / 否
- 若为「是」，请明确列出 AI 参与编写或修改的文件与具体代码段：
  - `path/to/file.c`（L10-L85）：...

## 维护者审查
@<maintainer-1> @<maintainer-2> @<maintainer-3> @RealYakuMakki

Signed-off-by: Your Name <your.email@example.com>
```

### 3.2 提交硬性要求
1. **指定维护者审查**：
   - 必须 `@` 到 **3 位对应模块的维护者**，也可同时 `@RealYakuMakki`（项目负责人）。
   - 使用内置脚本查询所需维护者：
     ```bash
     # 按模块名查询
     python3 tools/checkout_maintainer.py gui

     # 按当前 Git 变更文件自动识别模块并输出 @mention 列表
     python3 tools/checkout_maintainer.py --git-diff

     # 按指定文件路径查询
     python3 tools/checkout_maintainer.py --files usr/src/sprach/sprach.c docs/zh_CN/design/manuscript-week2-spec.md
     ```
2. **Conventional Commits 规范**：
   - 所有 Commit 与 PR 标题必须遵循：
     ```text
     <type>(<scope>): <subject>
     ```
   - 允许的 `type`：`feat`、`fix`、`refactor`、`docs`、`test`、`perf`、`style`、`chore`、`build`、`ci`。
   - 必须附带 `Signed-off-by: Name <email>`（可使用 `git commit -s` 自动生成）。
3. **AI 编写透明声明**：
   - 若提交中包含任何由 AI 生成或辅助修改的代码/文档，**必须在 PR 描述与 Commit Body 中明确声明，并告知具体修改处**，以便 Reviewer 重点审计。

### 3.3 提交之后（CI、审查与合入）
1. **跑通 CI/CD 流水线**：确认 `.github/workflows/ci.yml` 中的构建矩阵、回归套件与 QEMU 启动冒烟全部绿灯通过。
2. **两轮代码审查与 2/3 LGTM 机制**：
   - 逐一解决 Reviewer 提出的全部讨论线程（Thread），不得遗留未解决意见。
   - 需获得参与审查维护者 **至少 2/3 的 LGTM**，并完成 **共 2 轮审查**（首轮架构/逻辑审查 + 次轮修改复核）。
3. **Rebase & Merge 与发布**：
   - 审查通过后，等待邮件/系统通知，由维护者执行 **Rebase & Merge** 合入 `ahead` 分支。
   - 待 `ahead` 分支完成阶段回归与冒烟验收后，统一合并至 `main` 分支发布新版本。

---

## 4. 代码风格与安全速查（4P1 标准）

- **前缀规范**：内核 `mkrn_*`、用户态 `musr_*`、系统调用 `m4k_*`、结构体/枚举全小写下划线。
- **安全红线**：严禁硬编码密码/密钥；严禁使用不安全字符串函数（使用 `strncpy`/`musr_strncpy`/`snprintf` 替代）；密码必须加盐 SHA-256 存储。
- **文档同步**：修改系统调用同步更新 `docs/syscalls.md`，新增命令同步更新 `docs/commands.md`，变更构建流程同步更新 `README.md` 与 `AGENTS.md`。

---

## 5. 看板标签与难度分级规范（Week 3，`week3/7.jpg`）

### 5.1 状态 Tags（以 `$` 开头）
- **主线 Side（`mainline`）**（由 Maintainer 讨论达成）：
  `$discussing` / `$code required` / `$assigned` / `$work in progress` / `$reviewing` / `$approved` / `$merged`
- **插入 Side（`unexpected`）**（由 Issues 等通过 GitHub Actions 自动创建）：
  `$fix required` / `$assigned` / `$work in progress` / `$reviewing` / `$merged`

### 5.2 分类 Tags（以 `#` 开头）
- **主线**：`#mainline/<大类>-<描述词_下划线分隔>-<日期>`
- **插入**：`#unexpected/<大类>-<描述词>-[可选难度分级]-<最早发现日期>`
- **主线大类**：`docs`、`yafs`、`toolchain`、`applications`、`architects`、`sprach`、`kernel`、`i18n`、`drivers`

### 5.3 难度分级（每个难度同时最多认领 2 项）
| 级别 | 说明 |
| :--- | :--- |
| `L1` | 可作为初学者 PR（Good First Issue） |
| `L2` | 基础模块改动或独立命令增强 |
| `L3` | 跨模块功能实现或子系统联调 |
| `L4` | 核心内核/图形合成/架构级改动 |
| `L5` | 仅项目核心成员认领 |

---

## 6. 版本号与 ISO 命名规范（Week 3，`week3/6.jpg`）

- **桌面与移动端统一版本号**；计划于 2027-11-10 前发布后，**每月 2 号**更新小版本，每 **16–20 个小版本**更新一次大版本。
- **新版 ISO 命名格式**：`M.m.p.b_(Timestamp)_(branch)_(size).iso`
  - `M`：大版本（每 16–20 个小版本更新一次）。
  - `m`：小版本（每月 2 号更新；**奇数 = 实验版**，**偶数 = 稳定版**，**4 的倍数 = LTS 长期支持版（最长 18 个月）**；普通版本支持 6 个月）。
  - `p`：补丁计数（自 `feature` 合并至 `ahead` 的提交数；满 20 次晋升 1 个小版本并由 GitHub Actions 重置）。
  - `b`：构建号（Build）。
  - `Timestamp`：`YYYYMMDD`。
  - `branch`：Git 分支（`release` / `ahead` / `lts`）与架构分支（`amd64` / `aarch64` / `i386`）。
  - `size`：镜像大小（单位 `MB`）。
