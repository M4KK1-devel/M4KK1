# AGENTS.md — M4KK1 操作系统开发指南

## 1. 项目概述
M4KK1 是一个遵循 **4P1 独立标准** 的类 UNIX 操作系统，内核为单体内核，采用 GRUB 引导。

- **出货架构：i386（32 位 x86，保护模式）**，含完整 32 位用户态。
- **amd64（S4）**：`sys/src/arch/amd64/` 是真实的长模式内核后端，
  构建入口 `tools/build/build_amd64.sh`。**仅内核**——用户态 ABI 是
  `int 0x80` / `int 0x4D` + 固定链接地址，64 位下不成立，故不链接用户态。
- `arch/` 现在**只有文档**；历史上的 `arch/{arm,arm64,powerpc,riscv,x86,x86_64}`
  占位树已在 S0 删除（它们从未可引导）。AArch64、RISC-V 64 已有 QEMU virt 实验后端，
  见 `arch/README.md`。
- 真实内核源码在 `sys/src/`。
- 当前阶段目标：自托管（PCC 编译器） + 图形桌面环境（Copland/Sprach），均已具备实质实现。

## 2. 开发环境与测试

### 2.1 推荐主机环境
- **Linux**（原生或 WSL 2）；CI 使用 Ubuntu + `gcc-multilib`。
- **宿主机工具链**：`gcc`（需支持 `-m32` 与 `-m64`）、`nasm`、`ld`（i386 + x86_64）、`grub-mkrescue`、`xorriso`、`mtools`、`xxd`、`python3`、`make`、`qemu-system-i386` / `qemu-system-x86_64`（≥ 7.0）、`libncurses`（TUI 工具）。
- Windows 原生环境缺少上述工具链，**不能**直接构建；请使用 WSL/Linux 或 CI。

### 2.2 QEMU 测试命令（标准）
```bash
qemu-system-i386 -cdrom output/m4kk1_*.iso -m 4096 -vga std -serial stdio  # 推荐 4GB，最低 2GB (-m 2048)
```
- 内存要求：**最低 2GB（`-m 2048`），推荐 4GB（`-m 4096`）**
- 快速启动：`./scripts/quickrun.sh`（自动选最新 ISO；可用 `M4K_RAM=2048` 覆盖）
- 需要 VNC：`-vnc :1`
- 记录串口日志：`-serial file:serial.log`

### 2.3 构建命令
```bash
make iso                              # 完整桌面（默认）
M4K_DESKTOP_SIZE=1280x800 make iso     # i386 VBE + Sprach: 800x600 / 1024x768 / 1280x800
make iso ISO_MODE_ARGS=--cmd-only     # 串口命令行
make iso ISO_MODE_ARGS=--minimal      # 启动冒烟
make iso ISO_MODE_ARGS=--recovery     # 恢复模式
make kernel-aarch64                   # QEMU virt，make test-aarch64
make kernel-riscv64                   # QEMU virt，make test-riscv64
make kernel-amd64                     # S4：amd64 长模式内核 + ISO
bash tools/build/build_krn.sh --help     # 直接调用（五种模式，含 --full-test）
```
> `--full-test` 会编入固定测试口令（`M4K_TEST_AUTOLOGIN`）并开启
> `-DM4K_SELFTEST` 白箱断言，**仅供无头测试，禁止发布**。

### 2.4 测试覆盖范围（提交前必须执行）
- 构建：`make iso`（或 `build_krn.sh --full`）无错误
- 回归套件：`make test`（`tools/testing/test_all.sh`），覆盖：
  - ISO / ELF 产物存在
  - **源码级安全检查**：无固定默认口令（`boot.c` 生产分支）、无不安全字符串函数
  - 真实 `--full` 编译
  - QEMU 启动 + **panic 断言**（无 QEMU 时记为 SKIP，不记为 PASS）
  - Copland 协议层 / 合成器 host 单元测试
  - PCC 产物与命令表完整性
- **白箱验收（S4/S5/S6，改动相关模块时必跑）**：

  | 命令 | 断言 |
  | :--- | :--- |
  | `make test-selftest` | `SELFTEST SUMMARY pass=<本次通过数> fail=0`；无 panic / `[EXC]`；`YAFS DEV: 32-block round-trip OK` |
  | `make test-persist` | 同一磁盘两次启动：boot1 `PERSIST boot=1 (disk)`，boot2 `Existing YAFS found` + `boot=2 (disk)`，两次均 `fail=0` |
  | `make test-amd64` | `AMD64 SELFTEST SUMMARY pass=20 fail=0` |
  | `make check-arch` | 架构无关层无新增裸 x86 构造（基线 44 处 / 7 文件，只减不增） |

- **需要交互的检查**（`pcc -v` 运行时版本、`cat /etc/passwd`、`who`、图形帧率）在无头套件中标记为 **SKIP**；发布前须在 QEMU 中手动验证。

### Sprach 独立编译检查

在根目录完成 `make iso` 后，执行 `make -C usr/src/sprach` 可独立链接 stack、tiling、scroll 三种布局。独立检查使用 GCC 和 C 绘制路径，目标文件位于 `build_objs/sprach-host`。正式镜像仍由根构建脚本选择 stack。输入和焦点改动需关注 `make test` 内的 Sprach 主机测试，诊断版可用 `desktop_bench.py --focus-only` 检查 Files 与 Terminal 双向切换。

## 3. 提交与分支规则

### 3.1 分支策略
以本文末尾的「分支策略（4P1 Git Workflow）」表为准：`main` / `ahead` / `private` / `legacy`。
（早期文档中的 `dev` 分支已不再使用，新功能一律进入 `ahead`。）

### 3.2 大改动与 `ahead` 分支
若单次提交涉及以下任一情况，应在 `ahead` 上完成并在合并前完整自测：
- 修改超过 10 个文件
- 新增独立子系统（如网络驱动、文件系统）
- 修改核心内核 API（如系统调用表）
- 涉及工具链（PCC / libc）更新

**流程**：
1. 在 `ahead` 分支完成开发与自测。
2. 构建通过并在 QEMU 中完整运行至少 3 次。
3. 推送至远程，发起合并请求至 `ahead`/`main`（按上表权限）。
4. CI（`.github/workflows/ci.yml`）通过后方可合并。

### 3.3 提交消息格式
```
<type>(<scope>): <subject>
<空行>
<body>
<空行>
<footer>
```
- **type**：`feat`（新功能）, `fix`（修复）, `refactor`（重构）, `docs`（文档）, `test`（测试）, `style`（代码风格）
- **scope**：模块名（如 `vfs`, `sprach`, `pcc`, `kmain`）
- **示例**：`feat(sprach): add taskbar with window switching`

## 4. 代码风格（4P1 标准）

### 4.1 命名前缀
- **内核**：`mkrn_`（如 `mkrn_vesa_init`）
- **用户态**：`musr_`（如 `musr_cmd_ls`）
- **系统调用**：`m4k_`（如 `m4k_get_framebuffer_info`）
- **类型**：`struct`, `enum`, `typedef` 使用全小写 + 下划线（如 `struct mkrn_process`）

### 4.2 缩进与括号
- 使用 **Tab** 缩进（宽度 8）
- 花括号采用 **K&R 风格**（左括号与声明同行）：
```c
int main(int argc, char **argv) {
    // code
}
```

### 4.3 注释
- 文件头部：包含说明、作者（若贡献）、日期
- 函数：使用 Doxygen 风格注释（`/** ... */`）描述功能、参数、返回值
- 内部逻辑：使用 `/* ... */`，避免 `//`（除非用于临时注释）

### 4.4 头文件保护
使用 `#ifndef` / `#define` / `#endif`，宏命名为全大写（如 `_M4KK1_VFS_H_`）。

### 4.5 错误处理
- 内核函数返回 `int`，负值表示错误（如 `-M4K_EPERM`）。
- 用户态工具应打印错误信息并返回非零退出码。

## 5. 测试与验证要求

### 5.1 本地测试清单
- [ ] 构建无错误（`make iso` 或 `bash tools/build/build_krn.sh --full`）
- [ ] `make test` 全绿（SKIP 项须人工确认）
- [ ] 启动 QEMU，图形桌面可见（无 panic）
- [ ] 执行 `ls /`, `cat /etc/passwd`, `who`
- [ ] 若涉及 PCC，验证 `pcc -v` 输出
- [ ] 若涉及网络，验证 `ping` / `ifconfig`（静态 IP 10.0.2.15）
- [ ] 若涉及进程模型（`spawn` / `brk` / `nice` / 调度）：`make test-selftest`
- [ ] 若涉及 ATA / YAFS / VFS：`make test-persist`（两次启动）
- [ ] 若涉及 `sys/src/arch/amd64/`：`make test-amd64`
- [ ] 若在架构无关层动了内联汇编：`make check-arch`

### 5.2 性能基准
- 图形帧率 ≥ 20 FPS（光标平滑）
- 内核启动时间 < 3 秒（QEMU 内）
> 目前无自动化门禁，发布前需人工测量（参考 `tools/build/verify_fps.py`、`desktop_cpu_bench.py`）。

## 6. 安全要求
- **禁止**硬编码凭证出现在任何 `.c` 或 `.h` 中。
  - 唯一例外：`--full-test` 构建下由 `M4K_TEST_AUTOLOGIN` 隔离的测试口令（`M4K_TEST_AUTOLOGIN_PW`），生产构建会将其编译剔除。
- **必须**使用加盐哈希（SHA-256）存储密码。
- **必须**检查所有字符串操作（`strncpy`, `snprintf` 代替不安全版本）。

## 7. 文档更新
- 新增或修改系统调用时，更新 `docs/syscalls.md`。
- 新增用户命令时，更新 `docs/commands.md`。
- 更改构建流程时，更新 `README.md` 和此文档。

---

## 分支策略（4P1 Git Workflow）

| 分支 | 用途 | 权限 | CI/CD |
| :--- | :--- | :--- | :--- |
| `main` | **最新稳定发行版**。仅接受来自 `ahead` 的合并。 | 仅 CI（自动）或项目负责人手动 | **必须通过**（`.github/workflows/ci.yml` 全绿） |
| `ahead` | **开发集成分支**。所有 PR/功能合并到此。**所有错误必须在此消灭**。 | Agent + 协作者 | **必须通过**（构建矩阵 + 回归 + 启动冒烟） |
| `private` | **个人沙盒**。可随意破坏、重写、实验。 | **仅限你本人**（Agent 禁止触碰） | 无要求 |
| `legacy` | **上一个正式版的存档**（只读标签/分支）。 | 只读 | 不适用 |

### 合并规则
1. **`private` → `ahead`**：**必须由你手动发起**（Agent 不得自动将 `private` 合并到 `ahead`）。
2. **`ahead` → `main`**：需满足以下条件：
   - `ahead` 上最后一次 **构建** 与 **QEMU 启动测试** 全部通过（日志存档）。
   - CI（`.github/workflows/ci.yml`）通过。
   - 通过 `git log --oneline ahead ^main` 查看变更，确认无回退。
   - 使用 `git merge --ff-only ahead`（或 PR 合并）。
3. **打 Tag**：合并到 `main` 后，立即打标签 `vX.Y.Z`，并将旧版 `main` 移至 `legacy`（例如 `git branch -f legacy main~1`）。

### Agent 行为约束
- **唯一工作分支**：`ahead`。
- **禁止**：直接修改 `main`、`private`、`legacy`。
- **必须**：每次向 `ahead` 推送代码前，**先在本地构建 `make iso` 并做最小 QEMU 启动测试**；失败必须自动修正后再推送。
- **日志**：每次构建输出建议保存至 `logs/build_$(date +%Y%m%d_%H%M%S).log`。

---

## 未接线模块（勿误认为已启用）
- `sys/src/security/selinux.c` —— 未编译/未链接（见该目录 `README.md`）
- `sys/src/lib/stubs.c` —— 未编译（`USE_STUB_*` 兜底实现）
- `sys/src/mm/swap2/` —— 有源码与设计文档，未接入链接
- `arch/` —— 只剩文档；占位树已在 S0 删除，实验后端位于 sys/src/arch/

## 已交付阶段（勿再当作待办）

| 阶段 | 内容 | 不可回退的约束 |
| :--- | :--- | :--- |
| **S0** | 占位 arch 树删除；`usr/bin/`、`init/*_elf.c` 移出版本库；`check_arch_purity.sh` 闸门 | 新增裸 x86 构造必须走 HAL 或加豁免；基线只能减 |
| **S4** | `sys/src/arch/amd64/` 长模式内核 | 必须保留 `-mno-sse -mno-sse2 -mno-mmx -mgeneral-regs-only`，否则 GRUB 交接后立即 `#UD` |
| **S5** | `spawn`（新进程）/ 真 `brk` / `nice` | **PCB 新字段只能追加在 `mkrn_process_t` 末尾**——`idt.asm` 硬编码 `user_frame` 在偏移 204，`process.c` 有 `_Static_assert` 守着 |
| **S6** | YAFS 落在 ATA 真实分区上，跨重启持久 | 每次 VFS 写后必须 `mkrn_yafs_dev_set_root()`；btree 分裂后 superblock 不更新会导致下次启动"能挂载但 open 全失败" |

**最后更新**：2026-11-21
**维护者**：项目负责人
