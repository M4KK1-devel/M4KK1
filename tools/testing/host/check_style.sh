#!/bin/bash
# check_style.sh — 检查 C 代码风格（4P1 标准）
#
# Copyright (c) 2026 Yaku Makki
# SPDX-License-Identifier: 4P1-Custom
#
# 规则来源优先级：docs/style/README.md → AGENTS.md（§4 代码风格）。
# 此前脚本仅依赖 docs/style/README.md，而该文件不存在，导致每次都
# 打印 WARN 后 exit 0 —— 风格检查从未真正执行（静默通过）。现在回退
# 到 AGENTS.md，并在两者都缺失时才跳过。

ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
cd "$ROOT" || exit 1

STYLE_FILE=""
for cand in docs/style/README.md AGENTS.md; do
    if [ -f "$cand" ]; then
        STYLE_FILE="$cand"
        break
    fi
done

if [ -z "$STYLE_FILE" ]; then
    echo "WARN: 未找到风格规则文件 (docs/style/README.md 或 AGENTS.md)，跳过"
    exit 0
fi

echo "=== C 代码风格检查（规则来源: $STYLE_FILE）==="
errors=0

# 优先用 PCRE（GNU grep）；BSD grep 不支持 -P 时回退到基本正则。
if grep -qP '' /dev/null 2>/dev/null; then
    GREP='grep -nP'
    WS_INDENT='^    '
    TRAILING='[ \t]+$'
else
    GREP='grep -nE'
    WS_INDENT='^    '
    TRAILING='[[:space:]]+$'
fi

while IFS= read -r f; do
    [ -f "$f" ] || continue

    if $GREP "$WS_INDENT" "$f" > /dev/null 2>&1; then
        echo "WARN: $f 使用了空格缩进 (应为 tab)"
        errors=$((errors + 1))
    fi

    if $GREP "$TRAILING" "$f" > /dev/null 2>&1; then
        echo "WARN: $f 包含尾随空格"
        errors=$((errors + 1))
    fi

    head -1 "$f" | grep -q 'M4KK1 4P1'
    if [ $? -ne 0 ]; then
        echo "WARN: $f 缺少标准头部"
        errors=$((errors + 1))
    fi
done < <(find sys/src -name '*.c' -o -name '*.h' | sort)

if [ $errors -eq 0 ]; then
    echo "PASS: 所有文件风格正确"
else
    echo "FAIL: 发现 $errors 个风格问题"
fi
exit $((errors > 0 ? 1 : 0))
