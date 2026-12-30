#!/usr/bin/env bash
# M4KK1 4P1 desktop rendering parity, 2026-12-30.
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -f "$work"/{text,embedded,shared,embedded.rgb,shared.rgb,masks.bin}; rmdir "$work"' EXIT
flags=(-std=gnu11 -I. -O2 -fsanitize=undefined,bounds -fno-sanitize-recover=all)
gcc "${flags[@]}" tools/testing/test_ui_host.c -o "$work/text"
"$work/text"
gcc "${flags[@]}" tools/testing/host/test_prism.c -o "$work/embedded"
gcc "${flags[@]}" -DM4K_UI_SHARED tools/testing/host/test_prism.c -o "$work/shared"
cd "$work"
./embedded >embedded.rgb
./shared <masks.bin >shared.rgb
cmp embedded.rgb shared.rgb
echo "PASS: embedded and shared glyphs, icons and clipping across three sizes and two themes"
