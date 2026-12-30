# 把 _sys 下的源片段拼成自包含单文件
import os
d = os.path.dirname(os.path.abspath(__file__))
css = "\n".join(open(os.path.join(d, f), encoding='utf-8').read() for f in
                ('style1.css', 'style2.css', 'style3.css'))
body = open(os.path.join(d, 'body.html'), encoding='utf-8').read()
js = "\n".join(open(os.path.join(d, f), encoding='utf-8').read() for f in
               ('pic.js', 'icons_osx.js', 'icons.js', 'app1.js', 'app2.js'))

html = """<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>M4KK1 — 系统设计演示</title>
<!--
  M4KK1 系统演示（自包含单文件，无外部依赖）

  依据：docs/zh_CN/design/manuscript-2026-12-roadmap.md（12 页手稿定案）
        docs/zh_CN/design/ui-apple-design.md + usr/src/lib/ui_apple.h（令牌 / 几何）
        docs/zh_CN/design/ui-guidelines.md（控件状态 / 空态 / 文案）
        docs/zh_CN/design/ui-design-spec-2026-12.md（本演示对应的界面规格）

  说明：这是设计演示，不是系统截屏。几何按实机 ×1.3 呈现；
        实机为 5×7 点阵字、无 subpixel、无缩放合成、Dock 已由 Alt+Tab 胶囊取代。
-->
<style>
%s
</style>
</head>
%s
<script>
%s
</script>
</body>
</html>
""" % (css, body, js)

out = os.path.join(os.path.dirname(d), 'docs', 'zh_CN', 'design', 'm4kk1-system-demo.html')
open(out, 'w', encoding='utf-8').write(html)
print('wrote', out, len(html.encode('utf-8')), 'bytes')
