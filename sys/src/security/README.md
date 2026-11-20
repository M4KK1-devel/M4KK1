# sys/src/security/ — 未接入构建的安全框架

`selinux.c`（约 440 行）实现了一套 SELinux 风格的框架（context / policy /
SID / audit），但**当前没有被任何构建路径编译或链接**：

- `tools/build/build_krn.sh` 的 `KRN_OBJS` 不包含 `security/selinux.c`，也不链接
  本目录的 `security.a`。
- 本目录的 `Makefile` 会 `$(AR) rcs security.a ...`，但主构建脚本从不调用它。

因此它是一个**离线/未接线的模块**：源码存在，但不参与内核行为。

## 为什么不直接接进去？

1. 它依赖若干内核内部接口，接入前需要确认 ABI/结构体与当前内核一致；
2. 项目当前无 MMU、单用户、Ring 0 用户态，强制启用访问控制会改变既有启动
   路径（init → MDM → Sprach），需要完整的回归验证；
3. 在没有可编译验证的环境下强行加入 `KRN_OBJS` 可能直接导致链接失败。

## 后续接入清单

- [ ] 让 `selinux.c` 在 `build_krn.sh` 的 CFLAGS/头文件路径下独立编译通过
- [ ] 加入 `KRN_OBJS`，并提供 `-DM4K_ENABLE_SELINUX` 开关（默认关闭）
- [ ] 在 `kmain.c` 初始化流程中调用策略加载
- [ ] 为策略决策补充单元测试（host 侧，类似 Copland 的 cleanroom 测试）

在完成以上步骤前，请勿在文档中把「SELinux 支持」列为已实现能力。

---
SPDX-License-Identifier: 4P1-Custom
