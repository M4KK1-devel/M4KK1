#!/bin/bash
# qemu_runner.sh — 启动 QEMU 并注入测试
#
# Copyright (c) 2026 Yaku Makki
# SPDX-License-Identifier: 4P1-Custom
#
# 用法: ./qemu_runner.sh [iso] [extra qemu args...]
#   不带参数时自动选用 output/ 下最新的 m4kk1_*.iso。
#
# 注意：M4KK1 是 32 位 i386 内核，必须用 qemu-system-i386。
# 此前脚本误用了 qemu-system-x86_64（全仓库唯一一处），已修正。

ROOT_DIR="$(cd "$(dirname "$0")/../../.." && pwd)"

# 仅当第一个参数确实是 ISO 文件时才当作 ISO 消费，避免吞掉额外的 QEMU 参数。
ISO=""
if [ $# -gt 0 ] && [ -f "$1" ]; then
    ISO="$1"
    shift
fi
if [ -z "$ISO" ]; then
    ISO="$(ls -t "$ROOT_DIR"/output/m4kk1_*.iso 2>/dev/null | head -1 || true)"
fi

QEMU="qemu-system-i386"

if ! command -v "$QEMU" >/dev/null 2>&1; then
    echo "错误: 未找到 $QEMU（请安装 qemu-system-x86）"
    exit 1
fi

if [ -z "$ISO" ] || [ ! -f "$ISO" ]; then
    echo "错误: 未找到 ISO 文件"
    echo "请先在项目根目录运行: make iso"
    exit 1
fi

echo "=== M4KK1 QEMU 测试运行器 ==="
echo "ISO: $ISO"
echo "QEMU: $QEMU"
echo "启动 QEMU (串口输出到 stdout)..."
echo

# 注意：不能用 -nographic，它与 -serial stdio 都会抢占 stdio，QEMU 会报
#   "-serial stdio: cannot use stdio by multiple character devices"
# 并直接退出。这里显式关掉显示与监控，只把串口留在 stdio。
exec "$QEMU" -cdrom "$ISO" -m 2048 -no-reboot \
     -display none -serial stdio -monitor none "$@"
