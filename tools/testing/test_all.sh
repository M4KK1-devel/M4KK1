#!/bin/bash
# M4KK1 4P1 - test_all.sh
# Description: Regression suite (static + build + QEMU smoke).
# Copyright (c) 2026 Yaku Makki
# SPDX-License-Identifier: 4P1-Custom
#
# Exit code: 0 only if FAIL == 0.  SKIP items are reported but do not
# fail the run (they mark checks that need an environment we don't have,
# e.g. QEMU).  This keeps CI honest: a skipped check is never a PASS.

set -e

echo "=========================================="
echo "M4KK1 完整功能测试"
echo "=========================================="
echo ""

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

PASS=0
FAIL=0
SKIP=0

check_pass() {
    echo -e "${GREEN}[PASS]${NC} $1"
    PASS=$((PASS+1))
}

check_fail() {
    echo -e "${RED}[FAIL]${NC} $1"
    FAIL=$((FAIL+1))
}

check_skip() {
    echo -e "${YELLOW}[SKIP]${NC} $1"
    SKIP=$((SKIP+1))
}

# ── Environment ──────────────────────────────────────────────────────
# Pull QEMU settings from build.config if present (menuconfig writes it).
QEMU_MEMORY=1024
QEMU_VGA=std
if [ -f build.config ]; then
    # shellcheck disable=SC1091
    . ./build.config || true
fi
QEMU_MEMORY=${QEMU_MEMORY:-1024}
QEMU_VGA=${QEMU_VGA:-std}

HAS_QEMU=0
if command -v qemu-system-i386 >/dev/null 2>&1; then
    HAS_QEMU=1
fi
# CI escape hatch: set M4KK1_SKIP_QEMU=1 to run the static + build + host
# unit tests only (no guest boot).  Useful on runners without KVM where
# the TCG boot can exceed the smoke-test window.
if [ "${M4KK1_SKIP_QEMU:-0}" = "1" ]; then
    HAS_QEMU=0
fi

# 测试0: 前置构建（--full）
# 测试1 断言 ISO、测试2 断言 usr/bin 下的 MDM/flip_test，两者都是 --full
# 的产物。若把构建放在后面，整套测试的结果会取决于"上一次构建用的是哪个
# 模式"——先跑过 --cmd-only 就会让测试2 假失败。因此这里先构建一次，
# 后续测试只复用结果，不再重复构建（README 里的 make test 因此约 1.5 分钟）。
echo "=== 测试0: 前置编译（--full）==="
BUILD_OK=0
if ./tools/build/build_krn.sh --full > /tmp/build.log 2>&1; then
    BUILD_OK=1
    check_pass "编译成功（--full）"
else
    check_fail "编译失败（--full）"
    echo "查看编译日志: tail -50 /tmp/build.log"
fi

# 测试1: 检查ISO文件
echo "=== 测试1: ISO文件检查 ==="
if ls output/m4kk1_*.iso >/dev/null 2>&1; then
    check_pass "ISO文件存在"
else
    check_fail "ISO文件不存在"
    exit 1
fi

# 测试2: 检查ELF文件
echo ""
echo "=== 测试2: ELF文件检查 ==="
ELFS=("m4sh" "login" "mdm" "flip_test" "init")
for elf in "${ELFS[@]}"; do
    if [ -f "usr/bin/$elf" ]; then
        SIZE=$(stat -c%s "usr/bin/$elf" 2>/dev/null || echo "0")
        check_pass "$elf 存在 ($SIZE bytes)"
    else
        check_fail "$elf 不存在"
    fi
done

if [ -f "usr/bin/mdm_mini" ]; then
    SIZE=$(stat -c%s "usr/bin/mdm_mini" 2>/dev/null || echo "0")
    check_pass "mdm_mini 存在 ($SIZE bytes)"
else
    echo -e "${YELLOW}[INFO]${NC} mdm_mini 不存在（可选测试程序）"
fi

# 测试3: 安全检查
echo ""
echo "=== 测试3: 安全修复验证 ==="

if grep -q "123456" usr/src/cmd/login.c; then
    check_fail "login.c 中仍存在硬编码密码"
else
    check_pass "login.c 硬编码密码已移除"
fi

if grep -q "musr_getpwnam" usr/src/cmd/mdm.c; then
    check_pass "mdm.c 使用 passwd.db 验证"
else
    check_fail "mdm.c 未使用 passwd.db 验证"
fi

# 生产构建不得含固定默认口令。boot.c 的固定口令必须只在
# M4K_TEST_AUTOLOGIN 分支内；生产分支使用随机初始口令。
if grep -q "gen_initial_password" m4sh/core/boot.c; then
    check_pass "boot.c 生产分支使用随机初始口令"
else
    check_fail "boot.c 未使用随机初始口令（可能存在固定默认口令）"
fi

# awk：统计 #ifdef M4K_TEST_AUTOLOGIN 之外的固定口令字面量。
# 处理 #ifdef / #else / #endif，使 #else..#endif 之间的生产代码计入。
PROD_PW_HITS=$(awk '
    /^[[:space:]]*#ifdef[[:space:]]+M4K_TEST_AUTOLOGIN/ { inblk=1; next }
    /^[[:space:]]*#else/  { if (inblk) { inblk=0; next } }
    /^[[:space:]]*#endif/ { if (inblk) { inblk=0; next } }
    !inblk && /("123456"|"yakumakki")/ { c++ }
    END { print c+0 }
' m4sh/core/boot.c)
if [ "$PROD_PW_HITS" -eq 0 ]; then
    check_pass "boot.c 生产分支无固定口令字面量"
else
    check_fail "boot.c 生产分支仍有 $PROD_PW_HITS 处固定口令字面量"
fi

if grep -q "M4K_TEST_AUTOLOGIN_PW" usr/src/cmd/mdm.c; then
    check_pass "mdm.c autologin 使用隔离的测试口令宏"
else
    check_fail "mdm.c autologin 仍使用硬编码口令"
fi

STRCPY_COUNT=$(grep -r "musr_strcpy" --include="*.c" 2>/dev/null | grep -v "musr_strncpy" | wc -l)
if [ "$STRCPY_COUNT" -eq 0 ]; then
    check_pass "所有 musr_strcpy 已替换"
else
    check_fail "仍有 $STRCPY_COUNT 处 musr_strcpy 未替换"
fi

# Third-party trees (vendored pcc/make) are excluded from security
# scans — upstream code we neither audit nor rewrite.  m4k_libc/stdio.c
# hosts the sprintf/vsprintf IMPLEMENTATION itself (not a call site).
#
# The pattern requires the opening paren and drops comment-only lines: a
# bare "sprintf" grep also matched doc prose (a comment reading "PCC has
# no sprintf in this build" tripped this gate), so it reported a defect
# that did not exist.  What this gate actually cares about is unbounded
# format CALL SITES.
SPRINTF_COUNT=$(grep -rn "sprintf(" --include="*.c" \
    --exclude-dir=pcc-20220331 --exclude-dir=make-4.4.1 --exclude-dir=repos \
    --exclude=stdio.c 2>/dev/null \
    | grep -v "snprintf(" | grep -v "vsprintf(" \
    | grep -Ev '^[^:]+:[0-9]+:[[:space:]]*(/\*|\*|//)' | wc -l)
if [ "$SPRINTF_COUNT" -eq 0 ]; then
    check_pass "所有 sprintf 已替换"
else
    check_fail "仍有 $SPRINTF_COUNT 处 sprintf 未替换"
fi

# 测试4: 编译验证（复用测试0 的构建结果，不重复耗时构建）
echo ""
echo "=== 测试4: 编译验证 ==="
if [ "$BUILD_OK" -eq 1 ]; then
    check_pass "编译成功"
else
    check_fail "编译失败"
    echo "查看编译日志: tail -50 /tmp/build.log"
fi

# 测试5: QEMU启动测试（串口模式）
echo ""
echo "=== 测试5: QEMU启动测试 ==="
if [ "$HAS_QEMU" -eq 0 ]; then
    check_skip "qemu-system-i386 未安装：跳过启动/panic 检查"
else
    TEST_ISO=$(ls -t output/m4kk1_*.iso | head -1)
    # Serial → FILE, not stdio: the stdio/mon:stdio backends need stdin
    # to be a real tty — piped/redirected stdin stalls or muxes the
    # monitor in.  A log file behaves identically in cron/CI/interactive.
    rm -f /tmp/qemu_test.log
    # Poll instead of sleeping a fixed 15 s.  Boot time on a loaded host
    # (WSL2, shared CI runner, TCG without KVM) easily exceeds 15 s once the
    # ATA probe and YAFS provisioning are in the path, which made this check
    # fail intermittently rather than deterministically.  We now wait for the
    # markers themselves, with a hard cap.
    BOOT_DEADLINE=${M4KK1_BOOT_DEADLINE:-90}
    timeout $((BOOT_DEADLINE + 15)) qemu-system-i386 -cdrom "$TEST_ISO" \
        -m "$QEMU_MEMORY" -vga "$QEMU_VGA" \
        -display none -serial file:/tmp/qemu_test.log -no-reboot &
    QEMU_PID=$!

    waited=0
    while [ "$waited" -lt "$BOOT_DEADLINE" ]; do
        if grep -q "Starting M4KK1 Display Manager" /tmp/qemu_test.log 2>/dev/null; then
            break
        fi
        if grep -qiE 'kernel panic|panic:|triple fault|BUG:' /tmp/qemu_test.log 2>/dev/null; then
            break
        fi
        sleep 1
        waited=$((waited + 1))
    done

    if grep -q "Init process started" /tmp/qemu_test.log; then
        check_pass "Init进程成功启动"
    else
        check_fail "Init进程未启动"
    fi

    if grep -q "Starting MDM" /tmp/qemu_test.log; then
        check_pass "Init尝试启动MDM图形登录"
    else
        check_fail "Init未尝试启动MDM"
    fi

    if grep -q "Starting M4KK1 Display Manager" /tmp/qemu_test.log && grep -q "ELF loaded" /tmp/qemu_test.log; then
        check_pass "MDM ELF成功加载并执行"
    else
        check_fail "MDM加载失败"
    fi

    # panic 断言：此前缺失，导致"打印里程碑后崩溃"被判为 PASS。
    PANIC_COUNT=$(grep -ciE 'kernel panic|panic:|triple fault|BUG:' /tmp/qemu_test.log || true)
    PANIC_COUNT=${PANIC_COUNT:-0}
    if [ "$PANIC_COUNT" -eq 0 ]; then
        check_pass "启动日志无 panic/triple fault"
    else
        check_fail "启动日志出现 $PANIC_COUNT 处 panic/triple fault"
    fi

    kill $QEMU_PID 2>/dev/null || true
    wait $QEMU_PID 2>/dev/null || true
fi

# 测试6: 检查关键文件
echo ""
echo "=== 测试6: 关键文件检查 ==="
KEY_FILES=(
    "m4sh/m4sh.h"
    "m4sh/lib/pwd.c"
    "usr/src/cmd/login.c"
    "usr/src/cmd/mdm.c"
    "usr/src/lib/libgui.c"
    "init/init.c"
    "sys/src/kernel/kmain.c"
)

for file in "${KEY_FILES[@]}"; do
    if [ -f "$file" ]; then
        check_pass "$file 存在"
    else
        check_fail "$file 不存在"
    fi
done

# 测试7: 检查密码哈希实现
echo ""
echo "=== 测试7: 密码哈希检查 ==="
if grep -q "sha256_ctx_t" m4sh/lib/pwd.c; then
    check_pass "SHA-256 已实现"
else
    check_fail "SHA-256 未实现"
fi

if grep -q "musr_hash_password" m4sh/lib/pwd.c; then
    check_pass "musr_hash_password 函数存在"
else
    check_fail "musr_hash_password 函数不存在"
fi

if grep -q "SALT_SIZE" m4sh/lib/pwd.c; then
    check_pass "加盐逻辑已实现"
else
    check_fail "加盐逻辑未实现"
fi

# 测试8: 检查命令注入防护
echo ""
echo "=== 测试8: 命令注入防护检查 ==="
if grep -q "validate_command_input" usr/src/cmd/batch.c; then
    check_pass "batch.c 有输入验证"
else
    check_fail "batch.c 缺少输入验证"
fi

if grep -q "validate_command_input" usr/src/cmd/at.c; then
    check_pass "at.c 有输入验证"
else
    check_fail "at.c 缺少输入验证"
fi

# 测试9: Copland 协议层单元测试
echo ""
echo "=== 测试9: Copland 协议层单元测试 ==="
if [ -f sys/src/copland/copland_proto.c ]; then
    if gcc -Wall -Wextra -Isys/src/copland \
        -o /tmp/cp_proto_test \
        tools/testing/copland/test_proto_host.c \
        sys/src/copland/copland_proto.c 2>/tmp/cp_proto_err.log; then
        if /tmp/cp_proto_test > /tmp/cp_proto_out.log 2>&1; then
            check_pass "copland 协议层单元测试 (42 asserts)"
        else
            check_fail "copland 协议层单元测试有断言失败"
            cat /tmp/cp_proto_out.log
        fi
    else
        check_fail "copland 协议层单元测试编译失败"
        cat /tmp/cp_proto_err.log
    fi
else
    check_fail "sys/src/copland/copland_proto.c 不存在"
fi

# 测试10: Copland 合成器核心单元测试
echo ""
echo "=== 测试10: Copland 合成器单元测试 ==="
if [ -f sys/src/copland/compositor.c ]; then
    if gcc -Wall -Wextra -Isys/src/copland \
        -o /tmp/cp_comp_test \
        tools/testing/copland/test_compositor_host.c \
        sys/src/copland/compositor.c \
        sys/src/copland/copland_proto.c 2>/tmp/cp_comp_err.log; then
        if /tmp/cp_comp_test > /tmp/cp_comp_out.log 2>&1; then
            check_pass "copland 合成器单元测试 (51 asserts)"
        else
            check_fail "copland 合成器单元测试有断言失败"
            cat /tmp/cp_comp_out.log
        fi
    else
        check_fail "copland 合成器单元测试编译失败"
        cat /tmp/cp_comp_err.log
    fi
else
    check_fail "sys/src/copland/compositor.c 不存在"
fi

# 测试11: PCC 自托管编译器
echo ""
echo "=== 测试11: PCC 自托管编译器检查 ==="
if [ -f usr/bin/pcc ]; then
    check_pass "usr/bin/pcc 存在"
else
    check_fail "usr/bin/pcc 不存在"
fi
if [ -f usr/bin/cc ]; then
    check_pass "usr/bin/cc 存在"
else
    check_fail "usr/bin/cc 不存在"
fi
if grep -q "PCC_VERSION" usr/src/tools/pcc/pcc.c; then
    check_pass "PCC 版本常量存在"
else
    check_fail "PCC 版本常量缺失"
fi
if [ -f tools/testing/test_selfhost.c ]; then
    check_pass "自托管测试源存在 (test_selfhost.c)"
else
    check_fail "自托管测试源缺失"
fi
# 运行时 `pcc -v` 需要在 QEMU 内交互（QMP/串口）。AGENTS.md 要求该项，
# 但它是交互式检查，无法在无头静态套件中断言，明确标记为 SKIP。
check_skip "pcc -v 运行时版本验证为交互式检查（见 tools/test/verify_flow.py）"

# 测试12: 内建命令表完整性
echo ""
echo "=== 测试12: 内建命令表完整性 ==="
for cmd in ls cat echo pwd pcc exit; do
    if grep -q "\"$cmd\"" m4sh/core/m4sh_main.c 2>/dev/null; then
        check_pass "命令 $cmd 已注册"
    else
        check_fail "命令 $cmd 未注册"
    fi
done

# 测试13: 性能门禁（可选）
echo ""
echo "=== 测试13: 性能门禁 ==="
if [ -f tools/build/verify_fps.py ] && [ "$HAS_QEMU" -eq 1 ]; then
    check_skip "FPS 门禁需图形会话与 QMP（tools/build/verify_fps.py），未纳入无头套件"
else
    check_skip "FPS 门禁跳过（无 QEMU 或脚本）"
fi

# 汇总
echo ""
echo "=========================================="
echo "测试汇总"
echo "=========================================="
echo -e "通过: ${GREEN}$PASS${NC}"
echo -e "失败: ${RED}$FAIL${NC}"
echo -e "跳过: ${YELLOW}$SKIP${NC}"
echo ""

if [ $FAIL -eq 0 ]; then
    echo -e "${GREEN}所有可执行测试通过（跳过 $SKIP 项需交互环境）${NC}"
    exit 0
else
    echo -e "${RED}有 $FAIL 项测试失败${NC}"
    exit 1
fi
