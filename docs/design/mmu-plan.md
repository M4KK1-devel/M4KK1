# i386 虚拟内存迁移与验证

## 阅读顺序

先检查 [架构层](../../sys/src/arch)和[内存管理](../../sys/src/mm)的实际实现。下文的地址表、风险和方案来自设计时的快照。变更前应重新核对链接脚本和内核映射，尤其是用户程序固定地址、共享缓冲和设备映射。

| 涉及路径 | 需要保留的证据 |
| --- | --- |
| 进程切换与异常 | PCB 中 user_frame 仍在偏移 204，汇编与静态断言匹配 |
| 用户空间 | 加载、brk、进程退出和非法访问测试 |
| 共享显示 | 多窗口读写、释放后重建、锁屏与双输出隔离 |
| 存储后备 | [Swap2](../../sys/src/mm/swap2/docs/design.md) 未链接，单独评审 |

每阶段先做 make check-arch 和 make test-selftest，再做完整镜像回归。下文列出的提案需经独立测试才能作为已交付功能。

## 1. 结论与定位

现在缺的不是"一整套 MMU"，而是**最后一步：把已经具备的 Ring 3 + 每进程 PCB + 物理页分配器，接到页表上**。

已有地基：

- 用户态已运行在 CPL3（`execve.c:260` 合成 `cs=0x23 / ss=0x2B` 的 iret 帧）
- 每进程私有内核栈，TSS `esp0` 逐进程设置（`execve.c:368`、`process.c:1113`）
- buddy 物理页分配器可返回 4KB 对齐物理地址（`memory.c:341`）
- 段重叠门禁（`execve.c:174`）、`check_elf_overlap.py` 构建期检查

缺失：

- `CR0.PG` 从未置位，无页目录、无页表
- 14 号向量（`#PF`）未注册，`mkrn_idt_handle_exception()` 对未注册异常直接 `cli; hlt`
- 用户指针零校验（无 `copy_from_user`）
- 用户栈用 buddy 返回的动态地址直接当虚拟地址（`execve.c:267`）

**核心结论**：这是一次"接线"而非"重写"。应用代码在正确设计下可以零改动，PCC 自举链完全不动。

---

## 2. 现状基线（证据表）

| 事实 | 证据 |
| :--- | :--- |
| 未启用分页 | 全树无 `CR0.PG` 置位、无页目录初始化；`process.c:1110` 留有 `FIXME: proper address space copy would need paging support` |
| 用户态 = CPL3 | `execve.c:260-275`：合成帧 `[eip][cs=0x23][eflags][esp][ss=0x2B]`，经 `mkrn_process_entry_iret` 执行 `iret` |
| 用户段 = flat 4GB | `gdt.asm:74,82` 中用户代码/数据段 `GDT_PRESENT｜GDT_DPL_3`，基址 0、限长 4GB，故 Ring 3 只挡特权指令，不挡数据访问 |
| ELF 直接 `memcpy` 到物理地址 | `execve.c:225` `mkrn_memcpy((void *)phdr->p_vaddr, ...)` |
| 用户栈是动态物理地址 | `execve.c:267` `sp = (u32 *)((u32)stack + M4K_STACK_SIZE)`，`stack` 来自 `mkrn_alloc()` |
| 内核保留区 | `memory.c:255-262`：`M4K_KERNEL_BASE + 0x400000`、`0x3000000 + 0x1000000` 标 RESERVED |
| buddy 起点 | `memory.c:269+`：`zone_start = max(__heap_end, 0x4000000)`，上限 `min(total, 512MB)` |
| 页大小 / 栈大小 | `kernel.h:37-38` `M4K_STACK_SIZE 65536`、`M4K_PAGE_SIZE 4096` |
| PCB 追加约束 | `process.h:150-159` 注释 + `process.c:1004` `_Static_assert(user_frame == 204)` |
| 异常分派 | `idt.c:165` `mkrn_idt_handle_exception()`：有 `interrupt_handlers[]` 则调用，否则 halt |

---

## 3. 目标与非目标

### 目标

1. 每进程独立地址空间：同一应用可多实例，同一虚拟地址映射不同物理页。D4-B 的做法是"全局页表 + PTE 时间复用"，具体机制见第 9 章 passby。
2. 崩溃收敛：应用野指针不再打穿内核或其他窗口。
3. 共享窗口显式化：`copland_shm`、按键信箱、协议连接表、像素池由"碰巧都在同一平坦空间"变为"显式映射同一物理页"。
4. 保留现有 ABI：`int 0x80` / `int 0x4D`、固定链接地址、PCC 输出格式不变。

### 非目标（本方案明确不做）

1. **不做 higher-half 内核**：会牵连全内核重链接、指针转换、ATA/SB16 的 DMA 物理地址假设。
2. **不做 PAE / NX**：i386 非 PAE 无 NX 位，本方案不宣称 W^X。
3. **不做 fork/COW、swap**：`swap2/` 仍不接入（见 `AGENTS.md` 未接线模块）。**按需分页要做**，但只做"文件后备 + 零页"这一层，由 passby（第 9 章）承担；不做出现在磁盘上的匿名页换入换出。
4. **不改 Copland 协议**：`buffer_ptr` 语义保持"进程内可直接读写的地址"。

---

## 4. 待决策项（请在此处勾选并修改）

### D1 内核虚拟布局

- [x] **A. identity（推荐）**：内核虚拟地址 = 物理地址，`0x100000` 起。
- [ ] B. higher-half：内核迁到 `0xC0000000` 起。
- [ ] C. 其它：______

影响：A 让 DMA、VESA 帧缓冲、`memcpy` 到固定窗口全部保持成立；B 需要动 `linker.ld`、所有 `__heap_start` 用法、以及 ATA/SB16 的 DMA 地址换算。

### D2 映射粒度

- [x] **A. P1 全部 4MB PSE；P2 只把私有窗口改成 4KB 页表（推荐）**
- [ ] B. 从 P1 起低端 0–8MB 就用 4KB 页表
- [ ] C. 全程 4MB PSE

**为什么 A 成立**：前提是 **D9 选 A**（共享窗口独占 `0x04000000` 起的一个 4MB 大页）。此时"共享/私有/supervisor"三类区域的边界全部落在 4MB 对齐线上，一个 PSE 项的 `US` 位就能精确表达权限，不需要任何 4KB 页表。P2 的私有窗口因为要装到任意地址、栈只有 64KB，才必须换成 4KB 粒度。

**若 D9 不选 A**（共享窗口留在低端 `0x6xxxxx`），则必须回到 B：那个 4MB 页里同时有内核堆和信箱，只能靠 4KB 页表分开。

### D3 信箱地址的迁移方式（与 D9 绑定）

- [x] **A. 随共享窗口整体迁到 `0x04040000` 起（推荐，与 D9-A 配套）**
- [ ] B. 保持 `0x61xxxx` 原址，低端改用 4KB 页表
- [ ] C. 其它：______

影响：A 需同步修改 `libcopland.h` 的 `COPLAND_SHM_BASE` / `TERM_MAILBOX_BASE`、`copland_proto.h` 的 `COPLAND_CONN_BASE`、`sprach.h` 的 `sp_catalog[]`，以及 12 个应用里的 `*_MAILBOX_BASE` 宏。全是常量替换、无逻辑改动，但**必须一次改完**——漏掉任何一个，该应用就会往旧地址写信箱而永远收不到键。

### D4 私有区的页表策略

- [ ] A. 每 AS 私有页表，PDE[2..7] 指向自己的页表
- [x] **B. 全局共享页表 + PTE 层区分（已定案）**
- [ ] C. 其它：______

选 B 必须一并接受三条后果，否则 B 不成立：

1. 32 位 PTE 里没有 ASID，**同一个虚拟地址只有一张 PTE**。多个 AS 复用同一段虚址，只能靠"换入时改 PTE"。
2. **PTE 只要 present，硬件就不再 fault**。所以"给 PTE 打个 AS 标记、访问时校验"这条路根本走不通（§9.2 有完整的否决理由）。唯一能拦住别的 AS 的手段，是把不属于当前 AS 的 PTE 清成非 present。
3. 于是切换成本 = 清掉移出 AS 的驻留 PTE + 装回移入 AS 的驻留 PTE。这份负担由 **passby**（第 9 章）压到 `O(驻留页数)`。

B 的账（按 8 个并发 AS 估算）：

| | D4-A 每 AS 私有页表 | D4-B 全局页表 + passby |
| :--- | :--- | :--- |
| 页表内存 | ~76KB/AS（含 16KB GUI 直通区副本） | 28KB 一次性 + ~2.5KB/AS |
| 8 AS 合计 | ~608KB | ~48KB |
| 切换动作 | `mov cr3` 一条 | `2R` 次 PTE 写 + 一次 CR3 重载（R = 驻留页，GUI 应用 8–20） |
| 切换后首次触碰 | 无额外 | 无（驻留集已装回，不靠缺页） |
| 多实例共享代码页 | 需自行实现 | 天然（同 PFN 的 PTE 值相同，切换时直接跳过） |
| 合成器跨进程读像素 | 每 AS 需复制 16KB 直通 PTE | 直通区全局常驻，零处理 |

结论：B 把"页表内存"换成"每次切换几十条指令"，换来 10 倍以上的内存下降，并让 GUI 直通区零成本 —— 对 13 个应用常驻的桌面是正确的取舍。**代价是 passby 成为必需组件，不再是可选优化。**

### D5 用户栈位置

- [x] **A. 固定虚拟地址 `0x01F00000`，每 AS 64KB**
- [ ] B. 固定在私有滚动区低端 `0x00800000` 起
- [ ] C. 其它：______

**原稿写的 `0x03F00000` 必须改掉**：`0x03000000–0x04000000` 是 16 个 1MB 格的 GUI 应用固定镜像/表面窗口（`memory.c:257` 整段 RESERVED；实测 `sysmon`=0x3100000、`mpl4yer`=0x3300000、`cal`=0x3400000、`disk`=0x3500000、`pref`=0x3600000、`calc`=0x3700000、`altr`=0x3800000、`uikit_demo`=0x3900000）。栈放 `0x03F00000` 正好压在最后一格上 —— 目前没有应用占该格，所以现在不会立刻炸，但只要有一个应用排到那里就冲突，而且 `execve` 的窗口检查会把栈址当成"合法用户区"，两边定义互相矛盾。

改为 `0x01F00000`（31MB）：位于滚动区顶端、ramdisk `0x02000000` 之下，与任何镜像、直通窗、共享窗都不相交。同时把 `brk` 硬上限压到 `0x01E00000`，防止堆长到栈里。

### D5b 私有滚动区的真实范围

D4-B 要求把"需要每 AS 独立物理页"的区间压缩到最小，其余全部做成全局 identity 直通。实测把 32 位虚址切成四段后，滚动区只剩 **`0x00800000–0x02000000`（24MB，PDE 2–7）**：

| 区间 | 现状用途 | paging 后的处理 |
| :--- | :--- | :--- |
| `0x00800000–0x02000000` | 应用 ELF（`0x800000`/`0x900000`/`0xC00000`/`0x1000000`/`0x1100000`）+ 堆 + 栈 | **每 AS 独立物理页，走 passby 滚动** |
| `0x02000000–0x03000000` | ramdisk（YAFS 后备） | identity，supervisor，**常驻直通** |
| `0x03000000–0x04000000` | 16 个 GUI 应用固定窗口（1MB/格） | identity，用户可读写，**全 AS 常驻直通** |
| `0x04000000–0x04400000` | 共享窗口（D9-A） | identity，用户可读写，**全 AS 常驻直通** |

因此原稿里"私有区 = `0x800000–0x4000000`（56MB，14 张页表）"应更正为 24MB / 6 张页表 / 6144 个 PTE 槽。滚动区变小不是损失：应用镜像最大 561KB（`m4shg`），24MB 的堆空间远超需求。

### D6 `#PF` 在 P1 阶段的行为

- [x] **A. 打印 `CR2`/`err`/`EIP` 后 `cli; hlt`（推荐，与现状一致）**
- [ ] B. P1 就实现"用户态 fault 杀进程"
- [ ] C. 其它：______

A 让 P1 的行为变化严格为零，便于二分定位；B 的功能留到 P4。

### D7 门禁策略

- [x] **A. P0/P1 每次提交都跑全套（`make test` + 四模式 ISO + `test_selftest`）**
- [ ] B. 仅 P4 完成后跑全套
- [ ] C. 其它：______

> 正文中还有两个与具体阶段绑定的决策项：**D8**（P1 是否包含用户态，见 7.P1）、**D9**（共享窗口物理页来源，见 8.1）。

---

## 5. 不可回退的约束

1. **PCB 新字段只能追加在 `mkrn_process_t` 末尾**（`sched_skip` 之后）。`user_frame` 必须仍在偏移 204，`process.c:1004` 的 `_Static_assert` 是最后防线。
2. **`-mno-sse -mno-sse2 -mno-mmx -mgeneral-regs-only` 只对 amd64 后端强制**；i386 侧不动编译选项。
3. **架构无关层不得新增裸 x86 构造**（`make check-arch`，基线 44 处 / 7 文件，只减不增）。页表操作必须落在 `sys/src/mm/` 或 `sys/src/arch/m4kk1/`。
4. **YAFS 写入后必须 `mkrn_yafs_dev_set_root()`**（S6 约束），分页改造不得绕过 VFS 层。
5. **PCC 输出格式不变**：仍为固定基址 `0xA00000` 的静态 ELF32。

---

## 6. 地址空间布局（目标态）

```
虚拟地址                        权限    PDE  物理映射              归属
────────────────────────────────────────────────────────────────────────────
0x00000000 – 0x000FFFFF         S       0    identity              低端保留 / BDA
0x00100000 – 0x00500000         S       0-1  identity              内核镜像（RESERVED 到 0x500000）
0x00500000 – 0x00800000         S       1    identity              内核堆（`__heap_end ≈ 0x69C000`）
0x00800000 – 0x01EFFFFF         U 读写  2-7  **每 AS 独立物理页**   应用 ELF / 堆（滚动区上部 22MB）
0x01F00000 – 0x01F0FFFF         U 读写  7    **每 AS 独立物理页**   用户栈（D5）
0x01F10000 – 0x01FFFFFF         —       7    未映射                guard 预留
0x02000000 – 0x02FFFFFF         S       8-11 identity              ramdisk（YAFS 后备）**常驻**
0x03000000 – 0x03FFFFFF         U 读写  12-15 identity             GUI 应用固定窗口 **全 AS 常驻**（§16.2 S1 起改为"每 AS 仅可见自己那一格"）
0x04000000 – 0x043FFFFF         U 读写  16   **全 AS 同一物理页**   共享窗口（独占一个 4MB 大页）
    0x04000000               copland_shm
    0x04010000               term mailbox
    0x04020000               协议连接表（8 × ~8.2KB）
    0x04030000               鼠标事件单元
    0x04040000 – 0x0404C000  应用按键信箱（12 × 4KB）
0x04400000 – 0x1FFFFFFF         S       17+  4MB PSE identity      buddy 区（起点由 0x4000000 上移到 0x4400000）
```

**这张表相对现状改了四处**：共享窗口从 `0x61xxxx–0x730800` 整体搬到 `0x04000000`（D9-A）；滚动区从 56MB 收到 24MB，把 ramdisk 与 GUI 窗口明确划为"常驻直通"（D4-B / D5b）；栈从 `0x03F00000` 改到 `0x01F00000`（原址落在 GUI 直通窗最后一格）；`0x30000000` 的笔误更正为 `0x03000000`。

代价：buddy 损失 4MB（起点 0x4000000 → 0x4400000），且 `copland_shm` 的物理地址不再等于 `0x700000`。后者只影响"写死地址"的调试脚本，不影响任何生产路径。

**PDE 只有 2–7 是"可变"的**，其余 26 项在 boot 时一次写定、之后永不修改。这条性质是 passby 全部性能的来源：切换时只需维护这 6 张页表里的 6144 个槽，内核、ramdisk、直通窗、共享窗的 PTE 从不参与。

> 唯一的例外是 **§16.2 S1**：它把 PDE 12–15 从 PSE 改成指向 per-AS 的窗口 PT，于是可变项从 6 个变成 10 个。S1 在 P4 才落地，不影响 P1–P3 的"全 PSE、无 4KB 页表"性质；且它只改 PDE 指针、不动 PT 内容，切换成本是 +4 条 PDE 写。

**一个额外但很关键的简化**：共享窗口的虚拟地址等于物理地址（都是 `0x04000000`）。因此 P2 里每个 AS 的页目录只要**原样复制内核的这一项**，就自动共享同一批物理页 —— 不需要任何 `mmap` 式的特殊映射代码。这正是"共享窗口放到 identity 区"比"搬到任意虚拟地址再重映射"更省事的原因。

---

## 7. 分阶段实现

### P0 抽象层（不启用分页）

**目的**：把散落的固定地址收拢成单一事实源，并给 `execve` 一个可替换的映射入口。此阶段行为变化为零。

#### 改动清单

| 文件 | 动作 |
| :--- | :--- |
| `sys/src/include/m4k_layout.h` | **新建**。定义所有固定地址、尺寸、归属，附 `_Static_assert` 保证区间不重叠 |
| `sys/src/mm/passby.c` / `sys/src/include/passby.h` | **新建**。VMA 与驻留集的 flat 实现（`pb_switch` 空操作，`pb_fault` 无人调用） |
| `sys/src/kernel/execve.c` | 段检查与装载体改走 `mkrn_pb_vma_add_*()`；`user_win_lo` 收紧到 `M4K_LAYOUT_ROLL_LO` |
| `tools/testing/host/check_elf.py` | 改为读 `m4k_layout.h` 的常量生成检查表 |
| `Makefile` | `check-elf` 依赖新增头文件 |

#### 骨架

```c
/* sys/src/include/m4k_layout.h */
#ifndef _M4KK1_LAYOUT_H_
#define _M4KK1_LAYOUT_H_

/* 低端：内核与保留区（supervisor） */
#define M4K_LAYOUT_KERNEL_BASE     0x00100000u
#define M4K_LAYOUT_KERNEL_TOP      0x00800000u   /* 镜像 0x500000 + 堆，留到 8MB 边界 */

/* 共享窗口：全 AS 映射同一物理页，用户可读写。
 * 独占 0x04000000 起的**一个 4MB 大页**（D9-A），因此可用 PSE 的
 * 整页 US 位精确控制可见性，无需 4KB 页表。 */
#define M4K_LAYOUT_SHARED_LO       0x04000000u
#define M4K_LAYOUT_SHARED_HI       0x04400000u
#define M4K_LAYOUT_SHM_BASE        0x04000000u   /* copland_shm */
#define M4K_LAYOUT_TERM_MB         0x04010000u
#define M4K_LAYOUT_CONN_BASE       0x04020000u
#define M4K_LAYOUT_MOUSE_CELL      0x04030000u
#define M4K_LAYOUT_MAILBOX_BASE    0x04040000u   /* 12 个 × 4KB，到 0x0404C000 */

/* 滚动区：每 AS 独立物理页，passby 维护（D4-B / D5b）。
 * 只有这一段是"可变"的，其余区间 boot 后永不改 PTE。 */
#define M4K_LAYOUT_ROLL_LO         0x00800000u
#define M4K_LAYOUT_ROLL_HI         0x02000000u
#define M4K_LAYOUT_ROLL_PDE_LO     2
#define M4K_LAYOUT_ROLL_PDE_N      6

#define M4K_LAYOUT_STACK_TOP       0x01F00000u
#define M4K_LAYOUT_STACK_SIZE      0x00010000u
#define M4K_LAYOUT_BRK_CEIL        0x01E00000u

/* 固定窗口：不属于任何单个 AS，identity 且全 AS 常驻（不参与滚动） */
#define M4K_LAYOUT_RAMDISK_LO      0x02000000u
#define M4K_LAYOUT_RAMDISK_HI      0x03000000u
#define M4K_LAYOUT_GUIWIN_LO       0x03000000u
#define M4K_LAYOUT_GUIWIN_HI       0x04000000u

_Static_assert(M4K_LAYOUT_SHARED_LO >= M4K_LAYOUT_GUIWIN_HI,
               "shared window overlaps GUI window");
_Static_assert(M4K_LAYOUT_ROLL_HI <= M4K_LAYOUT_RAMDISK_LO,
               "rolling window overlaps ramdisk");
_Static_assert(M4K_LAYOUT_STACK_TOP + M4K_LAYOUT_STACK_SIZE
               <= M4K_LAYOUT_ROLL_HI, "stack escapes rolling window");
_Static_assert(M4K_LAYOUT_BRK_CEIL <= M4K_LAYOUT_STACK_TOP,
               "brk ceiling overlaps stack");
_Static_assert((M4K_LAYOUT_GUIWIN_LO & 0x3FFFFFu) == 0
               && (M4K_LAYOUT_SHARED_LO & 0x3FFFFFu) == 0,
               "pinned regions must be 4MB aligned (PSE)");
#endif
```

```c
/* sys/src/include/passby.h —— flat 阶段与 passby 阶段共用同一接口 */
struct mkrn_as;

struct mkrn_as *mkrn_pb_as_alloc(void);
int  mkrn_pb_vma_add_file(struct mkrn_as *as, uint32_t vaddr, uint32_t memsz,
                          uint32_t off, uint32_t filesz, uint8_t prot);
int  mkrn_pb_vma_add_zero(struct mkrn_as *as, uint32_t vaddr, uint32_t len,
                          uint8_t prot);
void mkrn_pb_as_activate(struct mkrn_as *as);   /* 预装入口页 + 栈顶页 */
void mkrn_pb_switch(struct mkrn_as *as);        /* flat: 空操作 */
void mkrn_pb_as_destroy(struct mkrn_as *as);
int  mkrn_pb_check_user(const struct mkrn_as *as, uint32_t ptr, uint32_t len);
```

flat 实现要点：`pb_as_alloc` 只填 VMA 数组并记录"当前 AS"；`pb_vma_add_*` 校验区间落在滚动区内、不与内核/直通窗/共享窗重叠（**把现在 `execve.c:174` 的窗口检查搬到这里**）；`pb_switch` 为空操作，`res_n` 恒为 0。这样 P0 之后 `execve` 已经按 VMA 描述镜像，P2 只需把「空操作」换成真实滚动，无需再动调用方。

#### 验收

```bash
make iso && make test
```
- `make test` 全绿，且 `check_elf_overlap` 的拒绝行为与改造前一致（构造一个越界 ELF 必须仍被拒）。
- 串口启动日志与改造前逐行一致（可用 `diff` 比较两次 `logs/`）。

#### 回退

删除新增文件、`execve.c` 还原到 `git checkout`。无数据格式变化。

---

### P1 启用分页（全 identity，用户态路径不变）

**目的**：把 `CR0.PG` 打开但映射保持不变，从而把"分页本身会不会炸"与"每进程映射对不对"两个风险彻底拆开。

#### 插入点

`kmain.c` 现有顺序：`mkrn_memory_init`(190) → `mkrn_gdt_init`(203) → `mkrn_tss_flush`(204) → `mkrn_idt_init`(208) → `mkrn_timer_init`(212) → `mkrn_process_init`(216)。

在 **208 之后、212 之前**插入 `mkrn_pb_init();`。必须晚于 GDT/IDT（`#PF` 要有门）、早于 timer/process（后续代码都跑在分页下）。

#### 新增 `sys/src/mm/paging.c`

```c
#include "paging.h"

#define PDE_P    0x001u
#define PDE_RW   0x002u
#define PDE_US   0x004u
#define PDE_PS   0x080u   /* 4MB page，需 CR4.PSE */
#define PDE_G    0x100u   /* global，需 CR4.PGE */
#define PTE_P    0x001u
#define PTE_RW   0x002u
#define PTE_US   0x004u

static uint32_t *g_pb_pd;
static uint32_t *g_pb_pt[M4K_LAYOUT_ROLL_PDE_N];

/**
 * mkrn_pb_init - 建立全局页表并置 CR0.PG
 *
 * 除滚动区（PDE 2–7，8–32MB）外全部 4MB PSE identity：内核、ramdisk、
 * GUI 直通窗、共享窗口、buddy 的边界都落在 4MB 对齐线上，一个 PDE 的
 * US 位就能精确表达权限。
 *
 * P1 阶段滚动区仍然 **identity 预填**（VA == PA），用户态路径与未开
 * 分页时完全一致；P2 才把这些 PTE 清空、交给 passby 滚动。
 */
void mkrn_pb_init(void)
{
    uint32_t total = mkrn_memory_get_total();
    uint32_t limit = (total > 0x20000000u) ? 0x20000000u : total;

    g_pb_pd = (uint32_t *)allocate_pages(1);
    mkrn_memset(g_pb_pd, 0, M4K_PAGE_SIZE);

    for (uint32_t a = 0; a < limit; a += 0x400000u) {
        if (a >= M4K_LAYOUT_ROLL_LO && a < M4K_LAYOUT_ROLL_HI)
            continue;                        /* 滚动区单独处理 */
        uint32_t f = PDE_P | PDE_RW | PDE_PS | PDE_G;
        if (a >= M4K_LAYOUT_GUIWIN_LO && a < M4K_LAYOUT_SHARED_HI)
            f |= PDE_US;                     /* GUI 直通窗 + 共享窗口 */
        g_pb_pd[a >> 22] = (a & 0xFFC00000u) | f;
    }

    for (int i = 0; i < M4K_LAYOUT_ROLL_PDE_N; i++) {
        uint32_t pa = allocate_pages(1);
        g_pb_pt[i] = (uint32_t *)pa;
        for (int j = 0; j < 1024; j++) {
            uint32_t v = M4K_LAYOUT_ROLL_LO
                       + (uint32_t)i * 0x400000u + j * M4K_PAGE_SIZE;
            uint32_t us = M4K_PB_P1_IDENTITY_US ? PTE_US : 0;   /* D8 */
            g_pb_pt[i][j] = v | PTE_P | PTE_RW | us;
        }
        g_pb_pd[M4K_LAYOUT_ROLL_PDE_LO + i] = pa | PDE_P | PDE_RW | PDE_US;
    }

    /* PSE / PGE 必须先于 PG；PGE 让内核与直通区跨 CR3 重载存活 */
    m4k_set_cr4_bits(0x10u | 0x80u);
    m4k_load_cr3((uint32_t)g_pb_pd);
    m4k_set_cr0_bits(0x80000000u);
}
```

> 与"全 PSE"的早期版本相比，这段代码多做两件事：滚动区改用 6 张 4KB PT（P2 的 passby 就在它们上面滚动），以及给内核与直通区加 `PDE_G`（P2 切换时一次 CR3 重载只冲用户页的前提）。

> **D8 决定了滚动区 PTE 的 US 位**：
>
> - **选 A**：`M4K_PB_P1_IDENTITY_US = 0`。P1 只能验证"内核初始化到 `mkrn_process_init`"，第一个用户态指令就 `#PF`。好处是验收标准极简（内核日志跑完即通过），坏处是这套 ISO 跑不了桌面回归。
> - **选 B**：`M4K_PB_P1_IDENTITY_US = 1`。滚动区 identity 且用户可读写，P1 结束时桌面仍可用，同时**已经拿到第一层收益**——用户态访问不到 64MB 以上的 buddy 物理页，也写不了 `0x100000` 的内核镜像。代价是"行为零变化"要精确成"用户态能跑的路径不变"。

#### D8（决策项）P1 是否包含用户态

- [ ] A. 不包含：P1 只验证内核启动，用户态在 P2 才恢复（最小风险，但 P1 后系统不可用）
- [x] **B. 包含：P1 就按目标布局设好 `US` 位，只是 AS 仍共用一套页表（推荐）**
- [ ] C. 其它：______

上文已按 B 写好：`M4K_PB_P1_IDENTITY_US = 1`，滚动区 PTE 带 `US`；选 A 时把它置 0 即可（一行编译期常量，不是删代码）。

#### `#PF` 处理（`idt.c` + `idt.asm` 核对）

1. 注册 14 号到 `interrupt_handlers[14]`。
2. handler 读 `CR2`、错误码（在栈上，`idt.asm` 的公共入口需确认是否压入了错误码）、faulting `EIP`。
3. 当前 `mkrn_idt_handle_exception()` 在 handler 返回后**不会**修正栈上的错误码 —— 必须确认 `idt.asm` 的 14 号桩是否 `add $4, %esp`。若缺失，P1 只需保证 fault 后 halt（D6 选 A），但 P4 要做"杀进程继续跑"时**这是必修项**。

```c
static void mkrn_page_fault_handler(void)
{
    uint32_t cr2, err, eip;
    __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
    err = 0; /* TODO(P1): 从异常帧取，见 idt.asm 公共入口 */
    __asm__ volatile("mov 4(%%ebp), %0" : "=r"(eip));

    M4K_LOG_ERROR("[PF] addr=0x");  mkrn_console_write_hex(cr2);
    M4K_LOG_ERROR(" err=0x");       mkrn_console_write_hex(err);
    M4K_LOG_ERROR(" eip=0x");       mkrn_console_write_hex(eip);
    M4K_LOG_ERROR("\n");

    mkrn_idt_disable_interrupts();
    for (;;) { __asm__ volatile("hlt"); }
}
```

#### 验收

```bash
make iso && make test
make test-selftest          # 期望 SELFTEST SUMMARY pass=15 fail=0
make test-persist           # 期望两次启动 fail=0
```
- 四模式 ISO 全部启动到各自终点（`--minimal` 到串口横幅，`--full` 到 MDM 登录）。
- 人为在 `kmain` 后触发一次 `mov 0xDEADB000, %eax`（临时补丁），确认 `[PF]` 日志格式可读且 `CR2` 正确。

#### 回退

`mkrn_pb_init()` 一行注释掉即可回到无分页状态（PG 未置位）。这是本方案最有价值的设计点：**P1 的回退成本是一次注释**。

---

### P2a 每进程地址空间（passby 滚动核心）

#### 2.1 PCB 追加（末尾追加，只加一个指针）

```c
/* process.h，追加在 sched_skip 之后 */
    uint32_t sched_skip;
    struct mkrn_as *as;     /* NULL = 内核 AS；页表信息全在 as 里 */
} mkrn_process_t;
```

D4-B 之后页表是全局的，PCB 不再需要 `cr3`/`as_id`/`vma` 四个字段 —— 这些放进 `struct mkrn_as`（约 2.5KB，内核堆分配）。PCB 保持紧凑，`_Static_assert(user_frame == 204)` 不受影响。


#### 2.2 全局页表构造（boot 时一次，之后只有 6 张 PT 会变）

D4-B 下全系统只有**一份**页目录。`mkrn_pb_init()` 在 `mkrn_memory_init()` 之后、`mkrn_process_init()` 之前调用：

| PDE | 覆盖 | 内容 | 之后是否修改 |
| :--- | :--- | :--- | :--- |
| 0–1 | 0–8MB | 4MB PSE identity，`US=0`，`G=1` | 否 |
| **2–7** | **8–32MB** | 6 张 4KB PT（空表），`US=1` | **是 —— passby 的滚动区** |
| 8–11 | 32–48MB | 4MB PSE identity，`US=0`（ramdisk） | 否 |
| 12–15 | 48–64MB | 4MB PSE identity，`US=1`（GUI 直通窗） | 否 |
| 16 | 64–68MB | 4MB PSE identity，`US=1`（共享窗口） | 否 |
| 17+ | 68MB+ | 4MB PSE identity，`US=0`（buddy） | 否 |

```c
static uint32_t *g_pb_pd;
static uint32_t *g_pb_pt[M4K_LAYOUT_ROLL_PDE_N];

void mkrn_pb_init(void)
{
    uint32_t total = mkrn_memory_get_total();
    uint32_t limit = (total > 0x20000000u) ? 0x20000000u : total;

    g_pb_pd = (uint32_t *)allocate_pages(1);
    mkrn_memset(g_pb_pd, 0, M4K_PAGE_SIZE);

    for (uint32_t a = 0; a < limit; a += 0x400000u) {
        uint32_t i = a >> 22;
        if (a >= M4K_LAYOUT_ROLL_LO && a < M4K_LAYOUT_ROLL_HI)
            continue;                       /* 2–7 留给滚动区 */
        uint32_t f = PDE_P | PDE_RW | PDE_PS | PDE_G;
        if (a >= M4K_LAYOUT_GUIWIN_LO && a < M4K_LAYOUT_SHARED_HI)
            f |= PDE_US;                    /* GUI 直通窗 + 共享窗口 */
        g_pb_pd[i] = (a & 0xFFC00000u) | f;
    }

    /* 滚动区：一次分配 6 张空 PT，之后永不换页表，只换 PTE */
    for (int i = 0; i < M4K_LAYOUT_ROLL_PDE_N; i++) {
        uint32_t pa = allocate_pages(1);
        g_pb_pt[i] = (uint32_t *)pa;
        mkrn_memset(g_pb_pt[i], 0, M4K_PAGE_SIZE);
        g_pb_pd[M4K_LAYOUT_ROLL_PDE_LO + i] = pa | PDE_P | PDE_RW | PDE_US;
    }

    /* PSE 与 PGE 必须先于 PG；PGE 让内核与直通区的 TLB 项跨 CR3 重载存活 */
    m4k_set_cr4_bits(0x10u | 0x80u);
    m4k_load_cr3((uint32_t)g_pb_pd);
    m4k_set_cr0_bits(0x80000000u);
}
```

`G=1` 不是细节而是性能前提：passby 每次切换末尾会重载 CR3 刷 TLB，只有内核与直通区标了 global，这次重载才**只冲掉用户页**。没开 PGE 的话，每次窗口切换都会把内核 TLB 一起冲掉，syscall 密集时开销翻倍。

#### 2.3 切换：交给 passby

```c
void mkrn_as_switch(struct mkrn_as *as)
{
    mkrn_pb_switch(as);      /* 详见 §9.4；同 AS 时是一次指针比较 */
}
```

调度器改动：`process.c` 的上下文切换路径里，在恢复寄存器前调用 `mkrn_as_switch(next->as)`，且必须在**关中断**状态下完成（否则 #PF 可能在半个驻留集装回时进来）。`mkrn_process_init` 里 `g_pb_cur` 初始化为 NULL（内核 AS）。


#### 2.4 ELF 装载改造（`execve.c`）

现流程：整文件读进堆缓冲 → 段检查 → `memcpy(p_vaddr)` → 填 iret 帧。
passby 流程：**一个字节都不拷**，只登记 VMA 并预装两页。

```
as = mkrn_pb_as_alloc()
for each PT_LOAD:
    mkrn_pb_vma_add_file(as, p_vaddr, p_memsz, p_offset, p_filesz, flags)
mkrn_pb_vma_add_zero(as, STACK_TOP - STACK_SIZE, STACK_SIZE)   /* 栈 */
mkrn_pb_as_activate(as)          /* 预装 .text 首两页 + 栈顶一页 */
esp = STACK_TOP
填 iret 帧 → iret
```

三点与旧流程不同：

1. **不再需要"先切 AS 再 memcpy"**。旧流程的顺序陷阱（写错映射）随拷贝一起消失。
2. **栈只预装栈顶 1 页**，其余由缺页补齐；`brk` 只移动 `brk_cur`，物理页在首次写时分配。
3. `execve` 里那段"整文件读进 `elf_buf`"可以删掉（B2 阶段），改为把 fd 交给 AS —— 见 §9.6。

#### 2.5 验收

```bash
make iso && make test
make test-selftest && make test-persist
# 多实例：在 m4sh 里连续两次 spawn /bin/terminal
```
- 串口 `[COPLAND] created surface` 计数正确，两个终端窗口都能收键。
- `make test-selftest` 15/15（`spawn` 相关 4 条断言是最敏感的回归位）。
- `pbstat` 满足 §9.8 的五条白箱断言（尤其"空 AS 切换零 PTE 写"）。

#### 回退

`mkrn_pb_switch()` 退化为空操作、`#PF` 回到"打印即 halt"，即等价于 P1 —— 但这只在单 AS 下成立。**D4-B 的回退不是开关，而是"退回 D4-A"**：那要恢复每 AS 页表、`cr3` 切换、`as_create` 全量拷贝，属于重做而非回退。所以 P2 必须一次做对，不能靠开关兜底；兜底手段是 §9.8 的隔离断言。


---

### P3 用户指针校验 + 共享窗口收口

#### 3.1 `sys/src/kernel/uaccess.c`

```c
int mkrn_copy_from_user(void *dst, const void *usrc, uint32_t len)
{
    struct mkrn_as *as = mkrn_current_as();
    if (!mkrn_pb_check_user(as, (uint32_t)usrc, len))
        return -M4K_EFAULT;
    mkrn_memcpy(dst, usrc, len);
    return 0;
}
```

`mkrn_pb_check_user()` 遍历 VMA 表，确认 `[ptr, ptr+len)` 完全落在**用户可访问**区间（私有区 + 共享窗口），且不跨越未映射空洞。

替换面：`syscall.c` / `syscall_m4k.c` / `syscall/mkrn_syscall.c` 里所有直接解引用用户指针的位置。建议先加 `#define USER_PTR(p) ...` 包装并在 P3 阶段用 `-DM4K_UACCESS_STRICT` 控制是否真的返回 `-EFAULT`。

#### 3.2 共享窗口变为显式映射

D9-A 之后这件事几乎不需要代码：

1. `mkrn_memory_init()` 把 `0x04000000–0x043FFFFF` 标为 RESERVED，并把 `zone_start` 提到 `0x4400000` —— 这 4MB 从此不归 buddy 管。
2. 因为共享窗口的**虚拟地址等于物理地址**，而 D4-B 的页目录是全局唯一一份，PDE[16] 在 boot 时写一次就对所有 AS 生效。**没有额外的映射代码，也没有 per-AS 复制** —— 这是 D4-B 比 D4-A 省事的地方。
3. 客户端像素缓冲若要离开各进程的 `.bss`，在共享区 `0x04050000` 之后做一个 bump 分配器即可（`mkrn_pb_alloc_shared(size)`），`buffer_ptr` 语义不变。P3 阶段可以先不动，等真的需要跨进程 blit 时再做。

#### 3.3 验收

```bash
make test && ./test_apps.sh
```
- 13 个应用全部通过 banner 探针。
- 故意传一个野指针给 `write`，确认返回 `-EFAULT` 而不是崩机。

---

### P4 硬化

| 项 | 做法 | 验收 |
| :--- | :--- | :--- |
| 用户态 fault 杀进程 | `#PF` handler 判断 `err & 4`（US 位），向该进程投递 `SIGSEGV` 而不是 halt | 故意空指针，其余窗口存活 |
| guard page | 用户栈底留一页不映射；ELF 段间隙留一页 | 递归爆栈 → `#PF` 而非静默破坏 |
| 只读代码段 | `.text` 的 PTE 清 `RW` | 应用自改代码 → `#PF` |
| 共享窗口越界 | 共享区 PTE 之外的 `0x600000` 以下保持 `US=0` | 用户写 `0x500000` → `#PF` |

---

## 8. 关键子系统改造细则

### 8.1 物理页来源

- 页目录/页表/用户页统一走 `allocate_pages(n)`（返回物理地址，4KB 对齐）。
- **不可用 `mkrn_memory_alloc()`**：它返回的地址虽然也是物理=虚拟，但没有页对齐保证。
- buddy 区起始 `max(__heap_end, 0x4000000)`（`memory.c:269+`），所以 `0x4000000` **以上**的页可以从 `allocate_pages()` 拿，`0x4000000` 以下的页只能靠 `memory_add_region(..., RESERVED)` 预留。
- 共享窗口放在 `0x04000000` 起（D9-A）后，正好落在 buddy 的起点上：必须在 `mkrn_memory_init()` 里新增
  `memory_add_region(0x04000000u, 0x00400000u, M4K_MEM_TYPE_RESERVED)`，
  并把 `zone_start` 从 `0x4000000` 提到 `0x4400000`。这一步做漏，buddy 会把共享页发给别人，表现为"窗口内容随机花屏"。
- **全局页表只有 7 页**：1 张 PD + 6 张滚动 PT = 28KB，`mkrn_pb_init` 一次拿完，不进任何 AS 的账（D4-B 的主要收益就体现在这里）。

**一个必须提前说清的副作用：物理 8–32MB 被滚动窗遮蔽。** 滚动窗占用 VA `0x00800000–0x02000000`，而这段 VA 原本对应同号物理页；PDE 2–7 改成指向滚动 PT 之后，内核**再也没有任何虚地址能访问物理 8–32MB**。

- 影响可控：buddy 起点已经是 `0x4400000`，这段物理本来就不参与分配，所以不是"泄漏"而是"闲置"。
- 512MB 机器上损失 24MB（4.7%）；256MB 上是 9.4%。
- 想收回：**不做"缩窗"，改用帧池**（§16.1 B2）。把 8–32MB 变成 pb 专用帧池，只有 passby 的帧从这里取、且只经用户 VA 访问；`pb_backing_fill` 相应改成"先装 PTE 再经 VA 写"。24MB 全额回收，128MB 机型用户帧上限 +40%。缩窗（`ROLL_HI` 收到 `0x01400000`）仍然保留为"连帧池都不想动"时的退路，但那只减小影子、不回收。
- 这条也解释了为什么当前 `pb_backing_fill` 里的 `(void *)pa` 能直写：帧来自 buddy（≥ `0x4400000`），那段 identity 没被遮蔽。**绝不能对 8–32MB 的物理地址做同样假设** —— §16.1.4 用 `pb_page_install()` 把清零与拷贝都改走 VA，正是为了消除这个假设。

**方案（请确认，D9）**：

- [x] **A. 共享窗口独占 `0x04000000–0x043FFFFF` 一个 4MB 大页，整页 `US=1`（推荐）**
- [ ] B. 留在低端 `0x61xxxx–0x730800`，低端改用 4KB 页表精细控制
- [ ] C. 共享区用 `.bss` 静态数组，仅靠 PTE 映射到各 AS

A 的代价是 4MB 物理与虚拟（实际只用 ~130KB），换来三个收益：与内核堆彻底分离（附录 A1 消失）、可用单个 PSE 页表达权限（D2-A 成立）、信箱区变成连续区间。C 最省内存，但"共享页"与"某个进程的静态数组"耦合，未来要动态扩容就得推翻重来。

### 8.2 TSS 与内核栈

已 per-process，无需改动。唯一注意：`#PF` 若发生在 Ring 3，硬件用 TSS `esp0` 切栈，`esp0` 必须是**当前进程**的 —— `process.c:1113` 已在切换时更新，P2 不要破坏这个顺序。

### 8.3 DMA 与帧缓冲

identity 映射保证 `物理 == 虚拟`，ATA/SB16/VESA 均无需改动。若将来改 higher-half，这三处是首当其冲的返工点。

### 8.4 `check_arch_purity.sh`

页表操作会引入 `mov %cr3` / `mov %cr4` 等裸 x86 构造。**必须放进 `sys/src/mm/` 或 `sys/src/arch/m4kk1/`**，否则基线会涨，CI 直接红。

### 8.5 PCC

零改动。固定基址 `0xA00000` 在每 AS 里各自映射不同物理页，因此**同一程序多实例天然成立**——这是本方案最大的功能收益。

---

## 9. passby：按需快速分页（D4-B 的支撑机制）

> **本章是 D4-B 的实现规格。passby 在现有代码树中不存在**（全仓 `grep -ri passby` 命中 0），是本方案新增的子系统，不是既有 feature。

### 9.0 定义与四条不变式

passby 是"页只在该出现时出现"的分页策略：物理帧在**首次触碰**时分配，PTE 在**首次触碰**时安装，切换时只搬运**当前驻留的那几十个 PTE**。未被触碰的页在整个进程生命周期里既没有物理帧也没有 PTE —— 它们只是路过。

| # | 不变式 | 违反后的现象 |
| :--- | :--- | :--- |
| I1 | 未触碰的页不分配帧、不写 PTE | 退化成预拷贝，内存不省、启动更慢 |
| I2 | 移出 AS 的驻留 PTE 必须清成 0 | 跨进程读到别人的数据，**而且不报错**（最危险的一类 bug） |
| I3 | 全系统只有一份 PD + 6 张滚动 PT（§16.2 S1/S2 会把 PT 扩成三类，见 16.2.6） | 退化成 D4-A，60KB/AS |
| I4 | PDE 0–1、8–16、17+ 永不修改 | 切换成本随地址空间线性增长 |

### 9.1 成本推导：为什么"必须有" passby

滚动区 24MB = 6144 个 PTE 槽，某 AS 的驻留页数为 R。

| 实现 | 一次跨 AS 切换的动作 | 量级 |
| :--- | :--- | :--- |
| 全量重写 | 清 6144 + 装 6144 个 PTE + 6144 次 `invlpg` | ~20 万条指令，每次窗口切换数十 µs |
| 全量清、按需装 | 6144 次写 + 6144 次 `invlpg` + R 次缺页 | 仍十万条量级 |
| **passby** | `R_out + R_in` 次 PTE 写（GUI 应用 8–20）+ 一次 CR3 重载 | **≤ 40 条写指令，约 0.2µs** |

第三行成立靠两个观察：

1. 只有"曾经装过"的槽需要清 —— 未触碰的槽本来就是 0，不用管。
2. TLB 不必逐条 `invlpg`。切换末尾重载一次 CR3 就能刷掉全部非 global 项；配合 `CR4.PGE` 把内核与直通区标成 global，这次重载**只冲用户页**。

必须承认的边界：passby 无法消除 `O(R)`，只能把 6144 压到 R。这是 D4-B 的固有税，换来 10 倍内存下降与直通区零成本。

### 9.2 被否决的四条捷径

| 方案 | 否决理由 |
| :--- | :--- |
| PTE 的 AVL 位（bit 9–11）存 AS tag，访问时校验 | **present 的 PTE 不触发 fault**，硬件没有"校验 tag"这一步，tag 永远读不到。除非先清 present —— 那就回到 passby |
| 每 AS 用不同的私有区虚址（VA 轮转），PTE 归属天然分开 | 应用是**固定基址非 PIE** 的静态 ELF（PCC 输出 `0xA00000`，GUI 应用 `0x3100000`），轮转要重链接全部应用或重写 PCC |
| 每 AS 分一个独立 4MB PSE 块 | 一个 PDE 只能指向一个 4MB 帧，无法表达"同一虚址不同物理页"；共享代码页、4KB 粒度直通窗都做不到 |
| 用 FS/GS 段基址整体平移私有区 | 段基址只能平移，同样受固定链接地址的死结限制 |

四条捷径撞的是同一堵墙：**M4KK1 的用户态是固定地址的静态链接镜像**。不动链接地址，PTE 时间复用就是唯一解。

### 9.3 数据结构

```c
/* sys/src/include/passby.h */
#define PB_ROLL_PDE_LO   M4K_LAYOUT_ROLL_PDE_LO     /* 2 */
#define PB_ROLL_PDE_N    M4K_LAYOUT_ROLL_PDE_N      /* 6 */
#define PB_SLOT_MAX      (PB_ROLL_PDE_N * 1024)     /* 6144 */
#define PB_RES_MAX       256                        /* 每 AS 驻留上限 */

/* 一条驻留记录 = 一个 PTE 槽的快照（12B；256 条 = 3KB/AS） */
struct pb_slot {
    uint32_t idx;    /* 槽号 = pde_local * 1024 + pte_local（0..6143） */
    uint32_t pte;    /* 本 AS 在该槽的 PTE 值（PFN | flags） */
    uint32_t stamp;  /* 淘汰用：最近触碰的 tick */
};

enum pb_kind { PB_ZERO = 1, PB_FILE = 2 };

struct pb_vma {
    uint32_t lo, hi;       /* 页对齐，半开区间 */
    uint32_t file_off;     /* PB_FILE：lo 对应的文件偏移 */
    uint32_t file_end;     /* 文件数据结束的**绝对**偏移（p_offset + p_filesz） */
    uint8_t  kind;
    uint8_t  prot;         /* PB_R | PB_W | PB_X */
    uint8_t  pad[2];
};

struct mkrn_as {
    uint32_t id;
    struct pb_vma vma[8];
    uint8_t  vma_n;

    struct pb_slot res[PB_RES_MAX];   /* 按 idx 升序，便于归并与二分 */
    uint16_t res_n;

    uint32_t brk_cur, brk_end;
    int32_t  elf_fd;                  /* B2：文件后备；-1 = 仅内存镜像 */
    const uint8_t *elf_img;           /* B1：临时内存后备，B2 后删除 */
    uint32_t text_key;                /* 共享文本页缓存键（inode + size） */
    uint32_t frames_live;             /* 本 AS 持有帧数，泄漏检查用 */
};

_Static_assert(sizeof(struct pb_slot) == 12, "pb_slot must stay 12B");
_Static_assert(sizeof(((struct mkrn_as *)0)->res) <= 0x1000,
               "resident array must fit one page");
```

`res[]` 用**有序数组**而不是链表或哈希：切换时两个集合要做归并（判断哪些槽可以跳过），有序归并是线性、无分配、无失败的；插入时 `memmove` 最多 3KB，只发生在缺页路径（本来就要花几千周期），不敏感。

### 9.4 切换算法

```c
static struct mkrn_as *g_pb_cur;   /* NULL = 内核 AS */

static inline uint32_t *pb_pte_ptr(uint32_t idx)
{
    return &g_pb_pt[idx >> 10][idx & 0x3FF];
}

/* 把 as 的驻留集写进全局 PT；返回实际写入条数 */
static uint32_t pb_install(struct mkrn_as *as)
{
    uint32_t n = 0;
    for (uint16_t i = 0; i < as->res_n; i++) {
        uint32_t *p = pb_pte_ptr(as->res[i].idx);
        if (*p == as->res[i].pte)      /* 共享代码页：值已相同，跳过 */
            continue;
        *p = as->res[i].pte;
        n++;
    }
    return n;
}

/* 清掉 as 的驻留 PTE；next 在同一槽映射同一物理页时保留 */
static uint32_t pb_uninstall(struct mkrn_as *as, const struct mkrn_as *next)
{
    uint32_t n = 0;
    for (uint16_t i = 0; i < as->res_n; i++) {
        uint32_t idx = as->res[i].idx;
        if (next && pb_lookup(next, idx) == as->res[i].pte)
            continue;
        uint32_t *p = pb_pte_ptr(idx);
        if (*p) { *p = 0; n++; }
    }
    return n;
}

void mkrn_pb_switch(struct mkrn_as *next)
{
    if (next == g_pb_cur) {            /* 快路径：同 AS，零 PTE 写 */
        g_pb_stat.fast_switches++;
        return;
    }
    if (g_pb_cur)
        g_pb_stat.pte_writes += pb_uninstall(g_pb_cur, next);
    if (next)
        g_pb_stat.pte_writes += pb_install(next);

    g_pb_cur = next;
    m4k_reload_cr3();                  /* 刷全部非 global 项，一条指令 */
    g_pb_stat.switches++;
}
```

三个必须注意的点：

1. **先 uninstall 再 install**。反过来的话，incoming 的 PTE 会被 outgoing 的清零循环抹掉。
2. **禁止在 `m4k_reload_cr3()` 之前访问私有区**。此刻 PTE 已改但 TLB 还是旧的，读到的是上一个 AS 的帧。切换路径里因此不能调 `printk` 之类会碰用户缓冲的东西。
3. 切换必须在**关中断**下完成。半个驻留集装回时来一次 `#PF`，`pb_fault` 会看到不完整的映射表。

### 9.5 缺页算法

```c
#define PB_OK            0
#define PB_SEGV         (-1)
#define PB_ENOMEM       (-2)
#define PB_KERNEL_FAULT (-3)

int mkrn_pb_fault(uint32_t va, uint32_t err, uint32_t eip)
{
    struct mkrn_as *as = g_pb_cur;

    if (!(err & 0x4) || !as)            /* ring0 fault：真 bug，不自动补装 */
        return PB_KERNEL_FAULT;

    struct pb_vma *v = pb_vma_find(as, va);
    if (!v)
        return PB_SEGV;                 /* 野指针 / 落在未映射空洞 */
    if ((err & 0x2) && !(v->prot & PB_W))
        return PB_SEGV;                 /* 写只读段 */
    if (err & 0x1)                      /* present 但保护错（P4 的 RO 段自改） */
        return PB_SEGV;

    uint32_t pa = pb_backing_fill(as, v, va);
    if (!pa)
        return PB_ENOMEM;

    int slot = pb_res_insert(as, va, pa | pb_prot(v));
    if (slot < 0)
        return PB_ENOMEM;

    /* 该槽此前是 non-present，i386 不缓存 non-present 项，无需 invlpg */
    *pb_pte_ptr(as->res[slot].idx) = as->res[slot].pte;
    g_pb_stat.fills++;
    return PB_OK;                       /* iret 回原指令重试 */
}

static uint32_t pb_backing_fill(struct mkrn_as *as, struct pb_vma *v,
                                uint32_t va)
{
    uint32_t pa = allocate_pages(1);
    if (!pa)
        return 0;
    mkrn_memset((void *)pa, 0, M4K_PAGE_SIZE);

    if (v->kind == PB_ZERO)             /* bss / 堆 / 栈：零页 */
        return pa;

    uint32_t off = v->file_off + (va - v->lo);
    uint32_t n = (off < v->file_end) ? (v->file_end - off) : 0;
    if (n > M4K_PAGE_SIZE)
        n = M4K_PAGE_SIZE;
    if (!n)
        return pa;

    if (as->elf_fd >= 0) {              /* B2：直接从 YAFS 读进物理帧 */
        mkrn_vfs_lseek(as->elf_fd, (int)off, SEEK_SET);
        if (mkrn_vfs_read(as->elf_fd, (void *)pa, (int)n) != (int)n) {
            free_pages(pa, 1);
            return 0;
        }
    } else {                            /* B1：从内存镜像拷 */
        mkrn_memcpy((void *)pa, as->elf_img + off, n);
    }
    return pa;
}
```

三个关键前提：

- **`(void *)pa` 可直接写**：帧来自 buddy（物理 ≥ `0x4400000`），那段 identity 没有被滚动窗遮蔽，所以物理地址就是可写虚拟地址，无需临时映射窗口。**换个来源就不成立了** —— 8–32MB 的物理页已被滚动窗遮蔽（§8.1）。
- ⚠️ 若同时实施 **§16.1 B2（帧池，推荐）**，上面这段 `mkrn_memset((void *)pa, ...)` / `mkrn_vfs_read(..., (void *)pa, ...)` 必须换成 `pb_page_install()`（先装 PTE，再经 VA 清零/拷贝）。**这是 B2 唯一的侵入点**，也是最容易漏改的一处：漏了就是往别的进程窗口里写。
- **缺页路径里做文件 I/O 只因为 YAFS 是 ramdisk 内存拷贝**。若将来 YAFS 改成 ATA 落盘（DMA 阻塞），这条路径必须改成"装零页 + 异步填充"，否则在 `#PF` 上下文里睡死（风险 R11）。
- **淘汰只能淘汰 `PB_FILE` 页**。匿名页（栈/堆/bss）一旦淘汰就得有 swap，方案里没有 swap。因此驻留集满且全是匿名页时返回 `-ENOMEM`，由 `pbstat` 计数暴露（风险 R10）。

**预取**：`M4K_PB_PREFETCH` 默认 1（不预取）。理由：4KB 的 `memcpy` 与一次 fault 的开销同量级，"fault-around 4 页"只在顺序读时可省，但会多占内存。这属于实测项，不作为默认。

### 9.6 生命周期

| 时机 | 动作 |
| :--- | :--- |
| `execve` | `pb_as_alloc` → 逐段 `pb_vma_add_file` → 栈 `pb_vma_add_zero` → `pb_as_activate`（装直通窗 + 预装入口页与栈顶页）|
| `fork` | 新 AS 复制父的 VMA 与驻留集（R 页 `memcpy`，GUI 应用 8–20 页）；共享代码页直接共享帧并加引用计数 |
| `brk`/`sbrk` | 只移动 `brk_cur`，上限 `M4K_LAYOUT_BRK_CEIL`；物理页在首次写时分配（I1）|
| `exit` | 逐条 `free_pages(res[i].pte & 0xFFFFF000, 1)` + 清 PTE + `frames_live` 归零 |
| `execve` 覆盖 | 先按 exit 回收旧 AS，再按 exec 建新 AS；同一 PCB 的 `as` 指针必须原子替换 |

**B1 → B2 的迁移**：B1（P2a 首版）保留 `elf_img` 内存镜像，缺页时 `memcpy`，好处是缺页路径零 I/O、最容易做对；B2 把 `execve` 里"整文件读进 `elf_buf`"整段删掉，改为只保留 fd，缺页时从 YAFS 读。二者共用 `pb_backing_fill`，切换只取决于 `elf_fd >= 0`。**建议 B1 与 P2a 同批提交，B2（即 P2b）单独一批** —— 这样出问题时能立刻分清是"分页逻辑错"还是"后备路径错"。

### 9.7 直通区与共享区（pinned）

| 区间 | PTE 属性 | 为什么不参与滚动 |
| :--- | :--- | :--- |
| `0x02000000–0x03000000` ramdisk | identity，`US=0`，`G=1` | 内核私有，用户不可见 |
| `0x03000000–0x04000000` GUI 应用窗口 | identity，`US=1`，`RW=1`，`G=1` | **合成器要靠裸指针跨进程读客户端像素**。每应用的窗口地址唯一，全 AS 常驻不会互相覆盖 |
| `0x04000000–0x04400000` 共享窗口 | 同上 | `copland_shm`、信箱、协议连接表本来就是全 AS 共享 |

这一格是 D4-B 相对 D4-A 的实质优势：D4-A 每 AS 独立页表，要读别的进程窗口，就得把那 16MB 的直通 PTE 复制进每个 AS（4 张 PT = 16KB/AS）；D4-B 里它只是全局页表里 4 个 PSE 项，**一次写定、永不修改**。

代价要写清楚：**GUI 窗口区在 P4 之前没有隔离**。任何进程都能改写别人的窗口（现在也如此）。改造路径见 **§16.2**：主案不是"代理 blit"，而是**窗口 PT 私有化（S1）** —— 把 PDE 12–15 从 4 个 PSE 项换成 per-AS PT，每 AS 只保留自己那 1MB 槽，跨窗口访问直接 `#PF`；代理 blit 因为要多一次全表面拷贝，被降为 Plan C（§16.2.4）。

### 9.8 计数器与白箱门禁

```c
struct pb_stat {
    uint32_t switches, fast_switches, pte_writes;
    uint32_t faults, fills, segv, evicts, enomem;
    uint32_t frames_live, frames_peak;
};
```

暴露方式：m4sh 内建 `pbstat` 打印一行，或 `/proc/pb`。`make test-mmu` 的宿主侧断言针对 `pb_res_insert` / `pb_lookup` / 归并逻辑（纯函数，可脱离硬件测）；QEMU 侧断言针对以下六条：

| # | 断言 | 判据 |
| :--- | :--- | :--- |
| A1 | 空 AS 来回切换 10 次 | `pte_writes == 0`，`switches == 10` |
| A2 | 各驻留 1 页的 A/B 切换 10 次 | `pte_writes <= 2 * switches`，`fills == 2` |
| A3 | 两 AS 写同一 VA `0x100000` | 各自读回自己的值（I2） |
| A4 | 淘汰后重访文件页 | 数据与文件内容一致 |
| A5 | 进程退出 | `frames_live` 归零，全局 `frames_live` 回基线 |
| A6 | 用户读 GUI 窗口地址 | `faults` 不增加（直通区常驻） |

A3 是唯一能抓住"漏清 PTE"的断言，**必须做**，而且要在 `M4K_PB_STRICT` 下再加一道：每次进入用户态前校验当前 AS 的驻留槽与全局 PTE 一致，不一致直接 panic 并打印槽号。

### 9.9 分阶段落地

| 阶段 | passby 内容 | 门禁 |
| :--- | :--- | :--- |
| P0 | `passby.h` 接口 + flat 后端（`res_n` 恒 0，switch 空操作） | `make test` 全绿，行为零变化 |
| P1 | 全局 PD/PT 构造 + 直通区 PTE + `#PF` 打印（D6-A/B 见 §7.P1） | 四模式 ISO 启动，`[PF] CR2` 可读 |
| **P2a** | 滚动窗口 + 驻留集 + `pb_switch` + `pb_fault`（B1 内存后备） | A1–A3、A5、A6；双 terminal |
| P2b | B2：删 eager 拷贝，改 YAFS 直读 | A4；`test_apps.sh` 13/13 |
| P3 | `uaccess` 走 VMA；客户端像素缓冲进共享窗 | 野指针返回 `-EFAULT` |
| P4 | RO 段、栈 guard、用户态 fault 杀进程 | 写崩一个应用，其余存活 |

### 9.10 明确不做

COW、swap、页缓存回写、NX/W^X（需 PAE）、SMP TLB shootdown、透明大页、`mmap` 系统调用语义。前四项都需要额外的设备或架构前提，写进来会让 P2 从"两周"变成"一季"。

### 9.11 性能预期（可测量，不含猜测）

| 指标 | 预期 | 测量方式 |
| :--- | :--- | :--- |
| 同 AS 再调度 | 1 次指针比较 | `fast_switches` / `switches` |
| 跨 AS 切换 | ≤ 40 次 PTE 写 + 1 次 CR3 重载 | `pte_writes / switches` |
| 首次触碰一页 | 1 次 `#PF`（约 1.5–3k 周期）+ 1 次 4KB 拷贝 | `faults`、`fills` |
| 每 AS 静态开销 | ~3KB（`mkrn_as`）+ 驻留帧 | `frames_live` |
| 小应用启动延迟 | **与改造前相近**（15–35KB 只有 4–9 页） | 串口时间戳 |
| 大二进制启动延迟 | 明显下降（`m4sh` 561KB ≈ 140 页，实际执行前只装几页） | 同上 |
| 桌面整体 | 窗口切换 ~10 次/秒 × 0.2µs = 无感 | 主观 + `pbstat` |

**不要宣称"passby 让启动更快"**：对 15–35KB 的 GUI 应用，它主要在省内存与支持多实例；启动延迟的收益只对 `m4sh`/`copland` 这类几百 KB 的镜像成立。这个界限写在这里，免得将来拿小应用测完得出相反结论。

---

## 10. 测试计划

| 阶段 | 必须通过 | 新增断言 |
| :--- | :--- | :--- |
| P0 | `make test` | `check_elf` 对越界 ELF 仍拒绝 |
| P1 | `make test`、`make test-selftest`、`make test-persist`、四模式 ISO | `[PF]` 日志含正确 `CR2` |
| P2a | 同上 + 双 `spawn /bin/terminal` | selftest 的 `spawn-*` 4 条不回归；**passby A1–A3、A5、A6** |
| P2b | 同上 + `./test_apps.sh` 13/13 | passby A4（淘汰后重访） |
| P3 | 同上 | `-EFAULT` 探针 1 条 |
| P4 | 同上 | 崩溃收敛探针 1 条 |

**注意**：`./test_apps.sh` 当前选 `*-full.iso`，而 `suite_probe.py` 自己 glob `*-full-test.iso`（两者不一致）。做 P3 前先统一，否则你会在"探针没跑"和"探针失败"之间浪费一轮。

---

## 11. 风险登记表

| # | 风险 | 触发条件 | 缓解 |
| :--- | :--- | :--- | :--- |
| R1 | 开 PG 后立即三重故障 | P1 | identity 映射全 RAM；先在 `--minimal` 验证 |
| R2 | 共享窗口落在未映射页 | P1/P2 | 附录 A1 必须先拆；`_Static_assert` 守布局 |
| R3 | 用户栈地址失效 | P2 | 栈固定化与 AS 改造同批提交，不拆分 |
| R4 | syscall 入口 `#PF` | P2 | 全局 PD 必须覆盖内核全段（本方案为 identity，天然满足）；`m4k_reload_cr3` 前禁止碰用户缓冲 |
| R5 | `#PF` 错误码未出栈导致返回错位 | P4 | 核对 `idt.asm` 14 号桩的 `add $4, %esp` |
| R6 | 页表内存耗尽 | P2 多实例 | 全局页表固定 28KB；每 AS 约 3KB 结构体；`pb_as_alloc` 失败返回 `-ENOMEM` 而非崩 |
| R7 | 性能下降 | P2 | 同 AS 不刷 TLB；直通区与内核带 `G=1`，一次 CR3 重载只冲用户页；`pbstat.pte_writes/switches` 守 40 条上限 |
| **R8** | **漏清 PTE → 跨 AS 脏读，且不报错** | P2 起每时每刻 | 切换只允许走 `mkrn_pb_switch` 一个入口；`M4K_PB_STRICT` 下每次进用户态校验驻留槽一致；断言 A3 必做 |
| **R9** | 清 PTE 后 TLB 未刷 | P2 | 切换末统一重载 CR3；**淘汰路径必须逐条 `invlpg`**（它不在切换路径上，没有 CR3 兜底） |
| **R10** | 驻留集溢出、匿名页无法淘汰导致 `-ENOMEM` | P2 大应用 | 256 槽（3KB）；只淘汰 `PB_FILE` 页；`pbstat.evicts/enomem` 监控；`m4sh` 实测约 160 页，余量尚可 |
| **R11** | 缺页路径做 I/O：YAFS 若改落盘会阻塞 | P2b | 当前 YAFS 是 ramdisk 内存拷贝，安全；改 ATA 后备前必须换成"零页 + 异步填充" |
| **R12** | 帧泄漏（exit 漏 free） | P2 起 | `frames_live` 归零断言 A5；`pbstat` 与 `ps` 的 `mem_kb` 交叉核对 |
| **R13** | 物理 8–32MB 被滚动窗遮蔽，不可访问 | P1 起 | **可由 §16.1 B2 消除**：帧池 + 只经 VA 访问，24MB 全额回收；临时退路是把 `M4K_LAYOUT_ROLL_HI` 收到 `0x01400000`（只减小影子，不回收） |

**R14–R17**（窗口 PT 私有化与表面竞技场引入的风险）见 **§16.2.5**，不在此表重复。

---

## 12. 影响面清单

**新增（约 1100 行）**

- `sys/src/include/m4k_layout.h`、`sys/src/include/passby.h`、`sys/src/include/paging.h`
- `sys/src/mm/paging.c`（~250：PD/PT 构造、CR0/CR4、`invlpg`、`reload_cr3`）
- `sys/src/mm/passby.c`（~450：驻留集、switch、fault、backing、生命周期、`pbstat`）
- `sys/src/kernel/uaccess.c`（~200）
- `tools/testing/host/test_passby_host.c`（~150：驻留集插入/二分/归并的纯函数测试）

**改动**

| 文件 | 改动量级 |
| :--- | :--- |
| `sys/src/kernel/kmain.c` | +3 行（插入 `mkrn_pb_init`） |
| `sys/src/mm/memory.c` | 新增共享窗口 RESERVED 区 + `zone_start` 提到 `0x4400000` |
| `sys/src/kernel/execve.c` | ~60 行（删 eager 拷贝、改 VMA 登记、栈固定化） |
| `sys/src/include/process.h` | +1 字段（`struct mkrn_as *as`，末尾追加） |
| `sys/src/kernel/process.c` | ~40 行（切换挂 `pb_switch`、fork/exit 的 AS 生命周期） |
| `sys/src/arch/m4kk1/idt.c` + `idt.asm` | +40 行（14 号桩、错误码出栈、`CR2` 读取） |
| `sys/src/kernel/syscall*.c` | 校验点若干（P3） |
| `m4sh/core/m4sh_main.c` | +1 内建 `pbstat`（约 30 行） |
| 16 个地址常量文件 | 见附录 A1 迁移表（纯常量替换） |
| `tools/testing/host/check_elf.py` | 改读布局头 |
| `Makefile` | 新增 `mm/paging.c`、`mm/passby.c`、`uaccess.c`；新增 `test-mmu` |

**用户态改动**：0 行（前提是 D3/D9 采用"共享窗口 + 固定虚拟地址"方案）。

**§16 两项改造带来的增量**

| 项 | 新增 / 改动 | 量级 |
| :--- | :--- | :--- |
| 16.1 B2 帧池 | `passby.c` 内新增 `pb_pool_*`（位图、分配、释放、统计）+ `pb_page_install()` 替换 `pb_backing_fill` 的直写 | ~150 行 |
| 16.2 S1 窗口 PT | `paging.c` 新增 `g_win_master_pt[4]` 与 `as_build_win_pt()`；`process.c` 切换时写 PDE 12–15 | ~200 行 |
| 16.2 S2 表面竞技场 | 新增 `sys/src/mm/surface.c` + `include/surface.h`（alloc/attach/detach/free/va，~250）+ `m4sh` 之外的 5 个 syscall 号；`guiapp.h` 一行、`terminal/fm/altr/calc_gui` 各自的 `buffer_ptr` 赋值 | ~350 行 |
| 门禁 | `test_passby_host.c` 增 A7；新增 `test_mmu_probe` 里的 A8/A10 探针 | ~80 行 |

S2 会**减少**用户态内存占用（应用静态表面缓冲从 `.bss` 移除，13 个应用合计约 20MB），这是本方案唯一一处"改动反而省资源"的地方。

---

## 13. 附录 A：地址冲突清单（实测）

### A1 应用信箱落在内核堆上限之内（**由 D9-A 一次迁移消除**）

- 现状：`__heap_end ≈ 0x69C000`（`execve.c:174` 注释实测值），而应用信箱自 `0x610000` 起、鼠标单元在 `0x6F0000`、`copland_shm` 在 `0x700000`。
- 后果：identity map 按 `__heap_end` 给内核堆 supervisor 权限时，`0x610000–0x69C000` 这一段信箱会被划进 supervisor 页，用户写信箱立即 `#PF`。
- 解法：**D9-A + D3-A 把整个共享区搬到 `0x04000000`**，冲突自然消失，内核堆也不再被挤压。

迁移对照表（旧 → 新，均为常量替换）：

| 用途 | 旧地址 | 新地址 | 定义位置 |
| :--- | :--- | :--- | :--- |
| `copland_shm` | `0x00700000` | `0x04000000` | `usr/src/lib/libcopland.h` |
| term mailbox | `0x00710000` | `0x04010000` | 同上 |
| 协议连接表 | `0x00720000` | `0x04020000` | `sys/src/copland/copland_proto.h` |
| 鼠标事件单元 | `0x006F0000` | `0x04030000` | `usr/src/cmd/guiapp.h` |
| fm | `0x00610000` | `0x04040000` | `usr/src/cmd/fm.c` |
| altr | `0x00620000` | `0x04041000` | `usr/src/cmd/altr/main.c` |
| calc | `0x00630000` | `0x04042000` | `usr/src/cmd/calc_gui.c` |
| clock | `0x00640000` | `0x04043000` | `usr/src/cmd/clock_gui.c` |
| logview | `0x00650000` | `0x04044000` | `usr/src/cmd/logview.c` |
| info | `0x00660000` | `0x04045000` | `usr/src/cmd/info_gui.c` |
| sysmon | `0x00690000` | `0x04046000` | `usr/src/cmd/sysmon.c` |
| mpl4yer | `0x006A0000` | `0x04047000` | `usr/src/cmd/mpl4yer.c` |
| cal | `0x006B0000` | `0x04048000` | `usr/src/cmd/cal_gui.c` |
| disk | `0x006C0000` | `0x04049000` | `usr/src/cmd/disk_gui.c` |
| pref | `0x006D0000` | `0x0404A000` | `usr/src/cmd/pref_gui.c` |
| uikit_demo | `0x006E0000` | `0x0404B000` | `usr/src/cmd/uikit_demo.c` |
| `sp_catalog[].addr` | 上表旧值 | 上表新值 | `usr/src/sprach/sprach.c:612`（结构在 `sprach.h:445`） |

`0x00670000`（automission）与 `0x00680000`（backup）在目录表里存在但无对应二进制，迁移时一并删除（见 `docs/design/` 中桌面套件清理项）。

### A2 `execve` 的窗口下界过宽

- 现状：`user_win_lo = 0x400000u`（`execve.c:190`），允许 ELF 装到 `0x400000`，而该处正是内核堆区。
- 后果：现在靠"没人这么链"侥幸成立；上分页后必须收紧到 `M4K_LAYOUT_ROLL_LO`（`0x800000`）。

### A3 GUI 应用固定窗口的粒度

- 现状：`0x3000000–0x4000000` 每应用 **1MB** 一格，共 16 格（`memory.c:257` RESERVED；实测链接基址 `0x3100000`…`0x3900000`）。
- 上分页后：这些地址仍需 identity 映射且 `US=1`（应用要读写自己的窗口），且必须**全 AS 常驻**（合成器要跨进程读）。因此它们**不受 AS 隔离保护**，P4 也无法靠"并入滚动区"解决 —— 并入后合成器每次 blit 都会 `#PF`。真正的隔离要改成 Copland 代理 blit（§9.7）。

### A4 地址常量分散在 9 个 `.ld` 注释里

`m4sh.ld`、`m4shg.ld`、`m4sht.ld`、`copland.ld`、`cptest.ld`、`altr.ld`、`cal_gui.ld` 及 `usr/src/cmd/*.ld` 的注释各自描述地址，没有单一事实源。**这是 P0 要解决的第一件事**，否则 P2 会在"到底哪段是空的"上反复踩坑。

### A5 用户栈默认地址压在 GUI 直通窗上（**P2 前必须处理**）

- 实测：`memory.c:257` 把 `0x03000000–0x04000000` 整段 RESERVED 给 GUI 应用窗口，`sysmon.ld` 载入 `0x3100000`、`cal_gui.ld` 载入 `0x3400000`、`disk_gui.ld` 载入 `0x3500000`、`pref_gui.ld` 载入 `0x3600000` —— 应用镜像与表面缓冲都在这一段里。
- 原 D5-A 给的 `0x03F00000` 落在该段的最后一格（`0x3F00000–0x3FFFFFF`）。这一格现在没有应用占用，所以**不会立刻炸**，但它属于 RESERVED 直通窗：一旦有应用排到该格，栈与镜像直接互踩；而且 `execve` 的窗口检查会把栈址当合法用户区放行，两处定义互相矛盾。属于"必须先拆、否则将来某次加应用会莫名其妙崩"的隐患。
- 处理：D5 改为 `0x01F00000`，`brk` 上限压到 `0x01E00000`，布局头用 `_Static_assert` 守住（见 §7.P0）。
- 同批修正：文档早期版本把 GUI 窗口写成 `0x30000000–0x3FFFFFFF`（多一个 0），与 `memory.c` 的 `0x3000000` 相差 16 倍。已统一为 `0x03000000`。

### A6 直通窗的权限是"用户可写"，不是"只读共享"

- 需求面：应用要写自己的表面缓冲；合成器要靠 `buffer_ptr` **跨进程读**别人的表面。两者都要求 `US=1, RW=1`。
- 后果：直通窗在语义上是"全 AS 可见可写"，**不提供隔离**。这与现状一致，但必须写下来：上了 MMU 之后，`0x03000000–0x04000000` 仍然是谁都能改。
- **泄漏面实测**：落在这 16MB 里的只有 7 个应用（`sysmon` 0x3100000、`mpl4yer` 0x3300000、`cal` 0x3400000、`disk` 0x3500000、`pref` 0x3600000、`calc` 0x3700000、`uikit_demo` 0x3900000）。其余应用（`terminal` 0xC00000、`logview` 0xE20000、`clock` 0xFD8000、`sprach` 0x1100000、`fm` 0x1D00000、`info` 0x1F90000）在滚动窗内，passby 落地后天然私有。
- 泄漏的是**代码页**，不只是像素：那 7 个应用的 `.text` 就在自己的 1MB 窗内。改造见 **§16.2 S1**（窗口 PT 私有化，P4 阶段 ~200 行，应用零改动）。
- 也因此不能把直通窗直接塞进 passby 滚动区：滚动会把别的进程的窗口 PTE 清掉，合成器下一次 blit 就 `#PF`。S1 走的是另一条路 —— 交换 PDE 指向的 PT，不动 PT 内容。

---

## 14. 附录 B：可复用的 amd64 经验

`sys/src/arch/amd64/`（S4）已经实现 4-level paging + 2MB 页 + `#PF` + CR2 读取，20 条白箱断言覆盖 PML4/PDPT/PD 与 identity map。可复用的是**结构与断言思路**，不可复用的是代码本身（64 位页表格式与 32 位二级页表不同）。

建议 `make test-amd64` 的断言清单作为 P1 `#PF` 断言的模板。

---

## 15. 施工顺序建议

> 本章给出主线（P0–P4）。两项代价的展开在**第 16 章**：16.1 挂 P2a，16.2 S1 挂 P4、S2 作为 P5。不动第 16 章也能一路做完 P4。

```
P0（布局头 + passby 接口的 flat 后端）        ← 行为零变化
  ↓
D9-A / D3-A / D5（共享窗 + 信箱 + 栈 的地址搬迁） ← 纯常量替换，先在无分页状态下验证桌面照常
  ↓
P1（全局 PD/PT + PSE/PGE + #PF 打印）          ← 回退 = 注释一行
  ↓
P2a（滚动窗 + 驻留集 + switch + fault，B1 内存后备） ← 最敏感，3 次 QEMU 完整运行
      └─ 同批并入 §16.1 B2（帧池，回收 8–32MB）  ← 必须早于第一次 pb_frame_alloc
  ↓
P2b（B2：删 eager 拷贝，YAFS 直读）            ← 与 P2a 分开提交，便于二分
  ↓
P3（uaccess + 共享池收口）                     ← 单独提交
  ↓
P4（SIGSEGV + guard + RO + §16.2 S1 窗口 PT）  ← 可分批；S1 与桌面项 2 的 client_tag 同批
  ↓
P5（§16.2 S2 表面竞技场，多实例）              ← 独立里程碑，可单独发布
```

**为什么把地址搬迁单独拆成一步**：它只是把 16 个常量从 `0x6xxxxx` 改成 `0x04xxxxxx`，在**没有分页**的情况下就能完整验证（桌面能起来、键鼠能通、13 个应用 banner 全过）。如果把它和 P1 混在一起，一旦开 PG 后崩了，你就分不清是映射写错还是某个常量漏改。

每步合并前的最低门禁：`make iso`（四模式）→ `make test` → `make test-selftest` → `make test-persist` → 串口无 panic。

从 P2a 起，门禁再加一条：**串口打印的 `pbstat` 必须满足 `pte_writes / switches <= 40`**。这条比任何功能测试都灵敏 —— 它一旦超标，说明有槽没被清或驻留集在膨胀。

---

## 16. 两项代价的改造方案

第 8.1 节与附录 A6 各留了一项"必须接受的代价"。这一章把它们从"接受"改成"可施工"：16.1 回收物理 8–32MB，16.2 改写 GUI 表面隔离模型。

两项的**性质不同**，不要混在同一次提交里：

| 项 | 本质 | 挂在哪个阶段 | 工作量 |
| :--- | :--- | :--- | :--- |
| 16.1 | 内存回收（把闲置变成可用） | P2a 同批（帧池必须在 passby 首次分配帧之前就位） | ~150 行 |
| 16.2 | 隔离模型改写（把"全 AS 可见"改成"每 AS 私有"） | S1 挂 P4；S2 独立里程碑 P5 | ~200 / ~350 行 |

### 16.1 物理 8–32MB 的回收

#### 16.1.1 这段物理在 P2a 之后确实是空的

| 区间 | P1 之前 | P2a 之后 |
| :--- | :--- | :--- |
| `0x00800000–0x0127BE40` | 用户 ELF 扁平装载窗的上半段（装载窗自 `0x600000` 起，`memory.c:265` 注释实测到 `0x127BE40`） | **空**（镜像变成帧，装载不再落这里） |
| `0x0127BE40–0x02000000` | 空 | 空 |
| `0x02000000–0x03000000` | ramdisk（YAFS 后备；**不在 buddy 内**，靠 `zone_start = 0x4000000` 保护，`memory.c:265` 注释） | 不变，**不可动** |
| `0x03000000–0x04000000` | GUI 应用固定窗（`memory.c:257` RESERVED） | 不变 |

所以 8–32MB 在 P2a 之后是**纯空闲 24MB**，而它恰好被滚动窗（VA `0x00800000–0x02000000`）整段遮住 —— 同一段地址既是"想要的物理"又是"被占用的虚拟"。这是本项唯一的麻烦。

#### 16.1.2 为什么不能直接把它塞回 buddy

buddy 的隐含契约是"返回的物理地址立刻可以当指针用"：`mkrn_memory_alloc()` 就是把 `allocate_pages()` 的结果直接转型返回（`memory.c:393`）。24MB 帧一旦进入 buddy，任何 `(void *)pa` 都会写到**别人进程的窗口帧**或未映射区域，而且**不报错**。

因此只有两条路：给内核留一条到这段物理的可达路径（kmap 窗），或者保证只有"经用户 VA 访问"的消费者能拿到这些帧。

#### 16.1.3 三条候选

| | 做法 | 内核改动 | 应用改动 | 回收 | 副作用 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **B1** | `kmap` 窗：`0xF0000000` 建 24MB 内核影射，`kmap(pa)` 临时映射 | 大（所有 `(void *)pa` 改 `kmap`，buddy 语义分裂为两类） | 无 | 24MB | 每次直写多一次页表改 + `invlpg`；易漏改，漏了就是静默损坏 |
| **B2** | **帧池 + 消费者分离**：pb 帧来自专用池，只能经用户 VA 访问 | 小（~150 行，集中在 passby 填充路径） | 无 | 24MB | 池内帧不可 `(void *)pa` 直写，需断言守护 |
| **B3** | 用户链接基址上移到 `0x40000000`+，8–32MB 恢复 identity | 中（删掉影子概念） | **大**（17 个 ELF 重链接 + PCC 默认基址 + GUI 窗搬迁 + 门禁脚本） | 24MB | 一次性 rebase，之后"虚拟=物理"在所有低端成立 |

**推荐 B2**：它是唯一"改动局部、收益确定、回退只需一个宏"的选项。B1 的收益与 B2 相同，却把风险摊到整个内核；B3 是最干净的终局，但要等链接脚本能统一生成时再做（见 16.1.5）。

#### 16.1.4 B2 详细设计

**池的定义**

```c
/* sys/src/mm/passby.c */
#define M4K_PB_POOL_LO   0x00800000u          /* 8MB  */
#define M4K_PB_POOL_HI   0x02000000u          /* 32MB  */
#define M4K_PB_POOL_PAGES ((M4K_PB_POOL_HI - M4K_PB_POOL_LO) >> 12)  /* 6144 */

static uint32_t g_pb_pool_bitmap[M4K_PB_POOL_PAGES / 32];  /* 768 字节 */
static uint32_t g_pb_pool_free;                            /* 空闲页数 */
```

位图只有 768 字节，放在 `passby.c` 的 `.bss` 里，不占 buddy。

**分配策略**

```c
uint32_t mkrn_pb_frame_alloc(void)
{
    uint32_t pa = pb_pool_alloc();          /* 先池：8–32MB */
    if (pa) return pa;
    return allocate_pages(1);               /* 池空再回落 buddy（>= 0x4400000） */
}
```

只有 passby 的帧走这个入口；`kpt_alloc()`（PD/PT）、`mkrn_memory_alloc()`（内核堆）、内核栈**只走 buddy**，从构造上保证它们永远不会落在被遮蔽的区间。

**访问规则表（这张表是 B2 的全部纪律）**

| 消费者 | 帧来源 | 内核访问方式 |
| :--- | :--- | :--- |
| passby 用户页 | `pb_pool` → buddy | **只能经用户 VA**（装好 PTE 之后），禁止 `(void *)pa` |
| 页目录 / 滚动页表 | 只 buddy | `(void *)pa` 直写 |
| 内核堆 / 内核栈 | 只 buddy | `(void *)pa` 直写 |
| 共享窗 / 直通窗 | 静态保留，不进分配器 | identity 直写 |

**填充路径改造**（这是唯一需要动脑的地方）

现状：`pb_backing_fill` 先拿帧，再 `mkrn_memcpy((void *)pa, src, len)`。
改造后：先装 PTE，再经 VA 写 —— 因为 `pa` 可能落在 8–32MB，而那个物理地址在内核里没有对应虚址，但**它刚被映射到的那个用户 VA 是可达的**。

```c
/* 装 PTE 时就清零 + 拷数据，全程走 VA，永不碰 (void *)pa */
static void pb_page_install(struct mkrn_as *as, uint32_t va, uint32_t pa,
                            const void *src, uint32_t len)
{
    uint32_t pde_i = va >> 22, pte_i = (va >> 12) & 0x3FF;

    as->pt[pde_i][pte_i] = pa | PTE_P | PTE_RW | PTE_US;
    mkrn_pb_invlpg(va);

    mkrn_memset((void *)(uintptr_t)va, 0, M4K_PAGE_SIZE);   /* 清零也走 VA */
    if (src && len)
        mkrn_memcpy((void *)(uintptr_t)va, src, len);
}
```

**断言闸门（`M4K_PB_STRICT`）**

```c
/* 允许把物理地址当指针用的两个区间：内核低端 与 buddy 段 */
static inline int pb_pa_direct_ok(uint32_t pa)
{
    return pa < M4K_PB_POOL_LO || pa >= M4K_PB_POOL_HI;
}
```

在 `allocate_pages()` 的返回点、以及所有 `(void *)(uintptr_t)pa` 出现处（P3 计划里的 purity 闸门正好是同一处）插入校验；违反时打印 `[PB] PA direct-use violation: %x` 并 halt。这条断言比任何测试都灵敏：它抓的是"静默写坏别人窗口"这一类最难查的 bug。

**收益（按机型）**

| 内存 | 回收前用户帧上限 | 回收后 | 增幅 |
| :--- | :--- | :--- | :--- |
| 128MB（QEMU 默认） | 60MB | **84MB** | **+40%** |
| 256MB | 188MB | 212MB | +13% |
| 512MB | 444MB | 468MB | +5.4% |

结论很直接：**这项改造的价值几乎全在小内存机型上**。如果 CI 只跑 512MB，收益可以忽略，那就别做 —— 但 QEMU 冒烟测试现在用的就是 128MB，这是真实约束。

**一个顺带的好处**：8–16MB 是 ISA DMA 唯一可达的区间（SB16 的 16MB 边界）。mpl4yer 目前只能靠低端静态缓冲；池化后可以由内核从池里分配一段 <16MB 的 DMA 缓冲。这条要先验证 SB16 的 DMA 地址确实按物理地址编程，不要在没确认前写进设计。

**验收**

- 新增断言 **A7**：从 `pb_pool` 分配一页 → 映射到某 VA → 写入特征值 → 换 AS 后再读回，值不变；
- `pbstat` 增加 `pool_frames` / `pool_free` 两个计数，串口可读；
- `qemu -m 128` 下 13 个应用 banner 全过、`make test-selftest` / `test-persist` 不回归；
- `M4K_PB_STRICT=1` 构建下跑满 10 分钟不出现 `PA direct-use violation`。

**回退**：`M4K_PB_POOL=0` 一个宏，`mkrn_pb_frame_alloc()` 直接走 `allocate_pages()`，池位图编译期消失。丢 24MB，行为与当前设计完全一致。

#### 16.1.5 什么时候改做 B3

满足任一条就值得整体 rebase 到 B3，把那 24MB 连同"影子"这个概念一起删掉：

1. 需要单 AS 私有区 > 64MB（滚动窗上限）；
2. 要把内核态文件缓存复用到用户帧上（内核必须按物理地址直读）；
3. `tools/build/ldgen.py` 已经把 17 个 `.ld` 变成生成物 —— 那时改基址是改一行配置。

在此之前的每次"想改基址"，都会变成 17 个文件的手工核对，**这是 B3 至今不划算的唯一原因**。

### 16.2 GUI 表面隔离的改写

#### 16.2.1 泄漏面比 A6 写的小，但性质更严重

事实链（实测）：

1. 应用在 `.bss` 里声明像素缓冲（`calc_gui.c:77` 的 `ca_buf`、`terminal.c:92` 的 `term_buf`），`ga_init()` 把它写进 `shm->surfaces[slot].buffer_ptr`（`guiapp.h:125`）；
2. copland 守护进程在 `cp_compositor_paint()` 里直接解引用：`(const uint8_t *)(uintptr_t)(p->addr + b->offset)`（`compositor.c:1058`）；
3. 所以这个 VA 必须在**所有 AS** 里都可解引用 → 只能是 identity 直通。

A6 说"任何进程都能改写别人的窗口"，这一点没错，但**范围需要收窄**：落在 `0x3000000–0x4000000` 直通窗里的只有 7 个应用（`sysmon` 0x3100000、`mpl4yer` 0x3300000、`cal` 0x3400000、`disk` 0x3500000、`pref` 0x3600000、`calc` 0x3700000、`uikit_demo` 0x3900000）。其余应用（`terminal` 0xC00000、`logview` 0xE20000、`clock` 0xFD8000、`sprach` 0x1100000、`fm` 0x1D00000、`info` 0x1F90000）落在滚动窗内 —— **passby 落地后它们的镜像与缓冲本来就是私有帧，天然隔离**。

但性质比 A6 写的更严重：泄漏的不只是像素，还有**代码页**。那 7 个应用的 `.text` 就在自己的 1MB 窗内，任何进程都能原地改写它的代码。

#### 16.2.2 D4-B 的结构性约束

单一 PD 意味着 per-AS 差异只能靠改 PDE/PTE。滚动窗（PDE 2–7）已经承担私有数据；直通窗（PDE 12–15）现在是 4 个 PSE 项，"每 AS 看见不同内容"就必须把它们换成 PT。

这不是缺陷，只是把代价说清楚：**S1 的代价是每 AS 4 张 PT + 每次切换 4 个 PDE 写。**

#### 16.2.3 三级方案

| | 做法 | 隔离强度 | 切换成本 | 内核改动 | 应用改动 | 多实例 | 表面上限 |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **S1** | 窗口 PT 私有化（PDE 12–15 指向 per-AS PT） | 跨窗口读/写/执行 → `#PF` | +4 PDE 写 | ~200 行 | **零** | 仍不支持 | 1MB |
| **S2** | 表面竞技场（`0x20000000`+，服务器分配 VA） | 同上，且覆盖多实例 | +1~2 PDE 写 | ~350 行 | 每个应用 1 行 | **支持** | 4MB |
| **S3** | S2 之后撤销直通语义，窗口只放镜像 | 同 S2，且代码页可 RO | 0 | 0（S2 的自然结果） | 0 | 支持 | 4MB |

**S1：窗口 PT 私有化（先做这个）**

```c
/* P1 把 PDE 12–15 写成 PSE；S1 改成指向 PT */
/* 每 AS 4 张窗口 PT，spawn 时从母版复制，清掉不属于自己的槽 */
static void as_build_win_pt(struct mkrn_as *as, int own_slot)
{
    for (int b = 0; b < 4; b++) {                   /* 4 个 4MB 块 */
        uint32_t *pt = kpt_alloc();
        mkrn_memcpy(pt, g_win_master_pt[b], M4K_PAGE_SIZE);
        for (int s = 0; s < 4; s++) {               /* 每块 4 个 1MB 槽 */
            int slot = b * 4 + s;
            if (slot == own_slot) continue;         /* 只留自己那一格 */
            for (int i = 0; i < 256; i++)
                pt[s * 256 + i] = 0;
        }
        as->win_pt[b] = pt;
    }
}
```

- 母版 `g_win_master_pt[4]` 在 boot 时一次生成（identity、`US=1`、`RW=1`），4 张 PT = 16KB。
- 切换时只改 4 个 PDE：`pd[12..15] = as->win_pt[b] | P|RW|US`，然后一次 CR3 重载。因为内核段与共享窗带 `G=1`，重载只冲用户页。
- 装载：`execve` 已经"先切 AS 再写 VA"（§7.P2a），写完落进本 AS 的窗口 PT —— 不需要额外改动。
- `sprach` 与 copland 守护进程 `own_slot = -1`（保留全部 16 槽），它们是唯一能跨窗口看的进程。
- 代价：每 AS +16KB（8 个 AS 共 128KB），每次切换 +4 条 PDE 写。

**S1 的门禁与它抓得住的东西**：新增断言 **A8** —— 进程 A 写进程 B 的窗口地址必须 `#PF`，且 A 存活。这条断言一旦通过，"应用能改写别人代码"这条事实就正式消失。

**S2：表面竞技场（多实例与尺寸上限的解法）**

- 竞技场 VA：`0x20000000–0x24000000`（16 槽 × 4MB）。**必须放在 512MB 之上**：buddy 的 `zone_end` 被钳在 512MB（`memory.c:277`），identity 映射的 `limit` 也是 512MB（§7.P1），所以这段 VA 不与任何物理页重叠，**不会产生第二个影子**。这一点和"表面放 0x10000000"有本质区别 —— 后者会在 >256MB 机型上遮住物理 256–320MB。
- 每槽 1 张 PT（4KB，1024 项），帧由内核分配；槽 VA = `0x20000000 + slot * 0x400000`。
- 内核 surface 服务（5 个调用）：

```c
int      m4k_surface_alloc(uint32_t w, uint32_t h);  /* -> slot，归调用者所有 */
int      m4k_surface_attach(int slot);               /* 把槽加入调用者 AS 的 surf_mask */
int      m4k_surface_detach(int slot);
int      m4k_surface_free(int slot);                 /* 仅 owner */
uint32_t m4k_surface_va(int slot);                   /* 0x20000000 + slot*4MB */
```

- 每 AS 一个 `uint16_t surf_mask`；切换时 `changed = old ^ new`，只写变化的 PDE（客户端 1–2 条，sprach 最多 8 条）。
- 协议改动极小：`ga_init()` 里那一行从"写 `buffer_ptr`"变成"从 `buffer_ptr` 读"，应用侧静态 `buf` 变为未使用（每应用省 0.3–1.7MB 内存，13 个应用合计约 20MB）。
- 守护进程在建表面后 `attach(slot)`；`COMMIT` 时校验 `buffer_ptr` 必须落在竞技场内且 `owner == sender`，否则拒绝（断言 **A10**）。
- 多实例天然成立：两个 Terminal 拿两个槽，各自只映射自己那个。

**S3**：S2 之后 `0x3000000` 区只剩镜像，P4 的 RO 映射可以覆盖代码页（`.text` 只读），"直通"这个词从设计里消失。

#### 16.2.4 为什么不做"代理 blit"

代理 blit（服务器不碰客户端内存，客户端按请求把损坏矩形拷进共享 staging）是真正的经典做法，但在这里不划算：

| | 代理 blit | S1 |
| :--- | :--- | :--- |
| 每帧成本 | 多一次全表面拷贝（800x528x4 = 1.7MB） | 0 |
| 同步 | 需要 tile 请求/应答 + 让出 CPU | 无 |
| 内核改动 | 0 | ~200 行 |
| 协议改动 | +2 opcode、共享 staging 区 | 0 |
| 隔离强度 | 强（连读都隔离） | 强（跨窗口访问直接 `#PF`） |

代理 blit 的价值在于"客户端与服务器不在同一物理内存"，而这里两者只隔一个 PDE。**留作 Plan C**：将来若 copland 与 sprach 合并成单进程、或要做远程显示，再回到 tile 协议。

#### 16.2.5 风险

| # | 风险 | 触发 | 缓解 |
| :--- | :--- | :--- | :--- |
| **R14** | 窗口 PT 母版与 per-AS 副本不一致 → 应用第一帧花屏 | S1 | 母版只在 boot 生成一次；`as_build_win_pt` 只做清零，不重填 |
| **R15** | sprach 的 chrome 槽与客户端槽撞车 | S1 起暴露 | 现在就有（按宽度认领），S1 只是把"静默写坏"变成 `#PF`；与桌面项 2 的 `client_tag` 同批修 |
| **R16** | 4MB 槽装不下表面（>1024x1024） | S2 | `CREATE_SURFACE` 时按 `w*h*4 > 4MB` 直接返回失败，不做静默截断 |
| **R17** | 竞技场 VA 被误放进 512MB 以下 | S2 | `_Static_assert(M4K_SURF_ARENA_LO >= 0x20000000)`；这条断言就是"不许造第二个影子" |

#### 16.2.6 与既有决策的关系

- **不推翻 D4-B**：S1/S2 都只是在全局 PD 上多几个"按 AS 指向不同 PT"的项，与 passby 的滚动窗正交。
- **修正不变式 I3**：从"只有一份 PD + 6 张滚动 PT"改为"一份 PD；PT 分三类：滚动 6 张全局 + 窗口 4 张/AS + 表面 16 张全局（S2）"。
- **与桌面项 2 同批更省事**：`client_tag` 与 `surf_mask` 是同一件事的两个视角（"这个表面属于谁"），建议 S1 与 `client_tag` 一起做，省一轮回归。
- **`pte_writes` 预算**：S1 的 4 条 PDE 写不计入 `pte_writes`（那是滚动槽的指标），另设 `pd_writes` 计数，上限 6（4 窗口 + 2 表面）。

### 16.3 执行顺序

```
P2a ─┬─ 16.1 B2（帧池，+24MB）           ← 必须早于第一次 pb_frame_alloc
     └─ passby 滚动核心
  ↓
P3（uaccess）
  ↓
P4 ── 16.2 S1（窗口 PT 私有化）           ← 与 client_tag 同批
  ↓
P5 ── 16.2 S2（表面竞技场）               ← 独立里程碑，可单独发布
  ↓
(可选) 16.1 B3（链接基址 rebase）         ← 等 ldgen.py 就绪
```

工作量与收益对照：

| 阶段 | 代码量 | 收益 | 风险 |
| :--- | :--- | :--- | :--- |
| 16.1 B2 | ~150 行 | 128MB 机型 +40% 用户帧 | 低（一个宏可回退） |
| 16.2 S1 | ~200 行 | 7 个应用的代码页与表面不再可被跨进程改写 | 中（PDE 12–15 语义变更，需 3 次 QEMU 完整运行） |
| 16.2 S2 | ~350 行 | 多实例 + 表面 4MB + 释放 20MB 应用内存 | 中高（新内核服务 + 协议语义变更） |

两项加起来 700 行左右，换来的是：**"谁都能写别人代码"和"24MB 白扔"这两件事同时消失**。它们都不阻塞 P0–P4，但拖着不做，P4 的"SIGSEGV 收敛"就只是一半 —— 崩溃能收，恶意写不能挡。
