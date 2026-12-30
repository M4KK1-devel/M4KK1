/* ============================================================================
   图标：手稿线稿层 → 填色层
   ---------------------------------------------------------------------------
   依据：docs/draft_pic「11. 图标（以此为准）」页的 16 个应用图标手稿。
   每个图标只定义一次几何（100×100 坐标），两种渲染：
     pic(def,'line')  线稿 —— 只描边，复刻手稿的铅笔轮廓
     pic(def,'fill')  填色 —— 同一批 path，按半拟物/半扁平填色 + 玻璃高光
   形状同源，不存在「线稿对了填色走样」的问题。
   ========================================================================== */
var _picn = 0;

/* 部件：
   {d:'path'}            路径
   {c:[cx,cy,r]}         圆
   {e:[cx,cy,rx,ry]}     椭圆
   {t:{s,x,y,size,w}}    文字
   f  填色模式的颜色 / 线稿模式下若给出 f 则此件不参与线稿（装饰件用 soft）
   s  描边色（填色模式）
   sw 描边宽度（填色模式）
   ln 填色模式下该件仍是「线」而不是「面」
   soft 装饰件：只在填色模式出现
*/
function _pp(p, mode, ink) {
  var line = ink || '#1D1D1F';
  if (mode === 'line') {
    if (p.soft) return '';
    var st = 'fill="none" stroke="' + line + '" stroke-width="' + (p.lw || 4.2) +
             '" stroke-linejoin="round" stroke-linecap="round"';
    if (p.t) {
      return '<text x="' + p.t.x + '" y="' + p.t.y + '" text-anchor="middle" ' +
        'font-family="Helvetica,Arial,sans-serif" font-size="' + p.t.size + '" ' +
        'font-weight="' + (p.t.w || 700) + '" fill="' + line + '">' + p.t.s + '</text>';
    }
    if (p.c) return '<circle cx="' + p.c[0] + '" cy="' + p.c[1] + '" r="' + p.c[2] + '" ' + st + '/>';
    if (p.e) return '<ellipse cx="' + p.e[0] + '" cy="' + p.e[1] + '" rx="' + p.e[2] + '" ry="' + p.e[3] + '" ' + st + '/>';
    return '<path d="' + p.d + '" ' + st + '/>';
  }
  /* 填色模式 */
  if (p.t) {
    return '<text x="' + p.t.x + '" y="' + p.t.y + '" text-anchor="middle" ' +
      'font-family="Helvetica,Arial,sans-serif" font-size="' + p.t.size + '" ' +
      'font-weight="' + (p.t.w || 700) + '" fill="' + (p.f || '#1D1D1F') + '">' + p.t.s + '</text>';
  }
  var fill = p.f || 'none';
  var stroke = p.s || 'none';
  var sw = p.sw === undefined ? 1.6 : p.sw;
  var extra = '';
  if (p.ln) { fill = 'none'; stroke = p.s || p.f || '#1D1D1F'; sw = p.sw === undefined ? 5 : p.sw; }
  if (p.op !== undefined) extra += ' opacity="' + p.op + '"';
  if (p.c) return '<circle cx="' + p.c[0] + '" cy="' + p.c[1] + '" r="' + p.c[2] + '" fill="' + fill +
    '" stroke="' + stroke + '" stroke-width="' + sw + '"' + extra + '/>';
  if (p.e) return '<ellipse cx="' + p.e[0] + '" cy="' + p.e[1] + '" rx="' + p.e[2] + '" ry="' + p.e[3] +
    '" fill="' + fill + '" stroke="' + stroke + '" stroke-width="' + sw + '"' + extra + '/>';
  return '<path d="' + p.d + '" fill="' + fill + '" stroke="' + stroke + '" stroke-width="' + sw +
    '" stroke-linejoin="round" stroke-linecap="round"' + extra + '/>';
}

function pic(def, mode) {
  mode = mode || 'fill';
  var uid = ++_picn;
  var c = def.col || { c1: '#FFFFFF', c2: '#D8DDE4' };
  var sq = def.box === 'square';
  var out = [];
  if (mode === 'fill') {
    out.push('<defs>' + _g('p' + uid, c.c1, c.c2) + '</defs>');
    out.push('<rect x="2.6" y="2.6" width="94.8" height="94.8" rx="' + (sq ? 3 : 22) + '" fill="url(#p' + uid + ')"/>');
  }
  def.parts.forEach(function (p) { out.push(_pp(p, mode, def.ink)); });
  if (mode === 'fill') {
    out.push('<rect x="3" y="3" width="94" height="94" rx="' + (sq ? 3 : 23) +
      '" fill="none" stroke="#000" stroke-opacity=".16" stroke-width="1.4"/>');
    out.push('<rect x="5.5" y="4.5" width="89" height="38" rx="' + (sq ? 2 : 17) +
      '" fill="#fff" fill-opacity=".10"/>');
  } else {
    out.push('<rect x="4.2" y="4.2" width="91.6" height="91.6" rx="' + (sq ? 0 : 16) +
      '" fill="none" stroke="' + (def.ink || '#1D1D1F') + '" stroke-width="4.4"/>');
  }
  return '<svg viewBox="0 0 100 100" xmlns="http://www.w3.org/2000/svg" class="svgico">' +
    out.join('') + '</svg>';
}

/* ---- 锯齿邮票框（Mail）：沿矩形生成尖齿 ---- */
function _teeth(x0, y0, x1, y1, n, amp) {
  function edge(ax, ay, bx, by) {
    var s = '', i, t, nx, ny, px, py;
    var dx = (bx - ax) / n, dy = (by - ay) / n;
    var len = Math.sqrt(dx * dx + dy * dy) || 1;
    nx = -dy / len * amp; ny = dx / len * amp;
    for (i = 0; i < n; i++) {
      t = i / n;
      px = ax + dx * i; py = ay + dy * i;
      s += 'L' + (px + dx * 0.5 + nx).toFixed(1) + ' ' + (py + dy * 0.5 + ny).toFixed(1);
      s += 'L' + (px + dx).toFixed(1) + ' ' + (py + dy).toFixed(1);
    }
    return s;
  }
  return 'M' + x0 + ' ' + y0 +
    edge(x0, y0, x1, y0) + edge(x1, y0, x1, y1) +
    edge(x1, y1, x0, y1) + edge(x0, y1, x0, y0) + 'Z';
}

/* ============================ 16 个应用图标 ============================ */

/* 1 终端：圆角框 + 「>」 + 短横线 */
var G_TERM = {
  col: { c1: '#4C4C52', c2: '#121214' },
  parts: [
    { d: 'M22 32 L40 50 L22 68', ln: 1, s: '#3ED37A', sw: 7.4 },
    { d: 'M48 50 H76', ln: 1, s: '#EDEDF2', sw: 6.8 }
  ]
};

/* 2 文件（应用）：圆角框 + 顶部横线 + 右上折角 */
var G_FILES = {
  col: { c1: '#F6FAFE', c2: '#B9CBDF' },
  parts: [
    { d: 'M5 26 H95 V8 H5 Z', soft: 1, f: '#E6EFF9', s: 'none', sw: 0, op: .85 },
    { d: 'M12 26 H88', ln: 1, s: '#7E93A8', sw: 3.6 },
    { d: 'M62 10 V26', ln: 1, s: '#7E93A8', sw: 3 },
    { d: 'M78 10 L88 20 V26', ln: 1, s: '#7E93A8', sw: 3 }
  ]
};

/* 3 Turing：方角框 + 方角螺旋回路 + 中心圆点 */
var G_TURING = {
  box: 'square',
  col: { c1: '#FFFFFF', c2: '#E4E8EE' },
  parts: [
    { d: 'M20 40 H36 V18 H60 V78 H20 V40', ln: 1, s: '#0E5A3C', sw: 7.4 },
    { c: [46, 52, 8.2], f: '#FFCC00', s: '#0E5A3C', sw: 1.8 }
  ]
};

/* 4 阅读（Papers）：圆角框 + 右上折角文档 + 打开的书 */
var G_PAPERS = {
  col: { c1: '#FBF6EC', c2: '#D9C8A8' },
  parts: [
    { d: 'M56 10 H78 L86 18 V52 H56 Z', f: '#FFFFFF', s: '#B8A98C', sw: 1.5 },
    { d: 'M78 10 V18 H86', ln: 1, s: '#B8A98C', sw: 1.5 },
    { d: 'M62 22 H78 M62 28 H80 M62 34 H72', ln: 1, s: '#B8A98C', sw: 1.8 },
    { d: 'M50 56 C38 50 30 52 18 60 L18 86 C32 80 42 80 50 86 Z', f: '#FFFEFB', s: '#B8A98C', sw: 1.6 },
    { d: 'M50 56 C62 50 70 52 82 60 L82 86 C68 80 58 80 50 86 Z', f: '#FFFEFB', s: '#B8A98C', sw: 1.6 },
    { d: 'M50 56 V86', ln: 1, s: '#A89675', sw: 2.6 },
    { d: 'M50 62 C40 57 30 59 20 65 L20 86 C32 80 42 80 50 86 Z', soft: 1, f: '#F6EFE0', s: 'none', sw: 0 },
    { d: 'M24 64 C32 60 40 61 46 66 M76 64 C68 60 60 61 54 66', ln: 1, s: '#CDBFA4', sw: 1.3, soft: 1 }
  ]
};

/* 5 Autonomous：A（三角 + 横杠）与 V 错位并置 */
var G_AUTO = {
  col: { c1: '#FFC166', c2: '#D95A05' },
  parts: [
    { d: 'M7 88 L27 13 L47 88', ln: 1, s: '#FFFFFF', sw: 8 },
    { d: 'M15 62 H40', ln: 1, s: '#FFFFFF', sw: 6.4 },
    { d: 'M53 13 L71 88 L91 15', ln: 1, s: '#FFFFFF', sw: 8 }
  ]
};

/* 6 Cylinder：圆柱 + 顶面椭圆 + 盖上的胶囊 */
var G_CYL = {
  col: { c1: '#9AF6EA', c2: '#07807A' },
  parts: [
    { d: 'M28 24 V70 A22 7 0 0 0 72 70 V24', f: '#0E8A82', s: '#05534E', sw: 1.6 },
    { e: [50, 24, 22, 7], f: '#8DF3E6', s: '#05534E', sw: 1.6 },
    { e: [50, 24, 14, 4.4], f: '#C9FBF4', s: 'none', sw: 0 },
    { d: 'M43 24 H57', ln: 1, s: '#05534E', sw: 3.8 },
  ]
};

/* 7 播放器（Player）：竖条 + 圆 + 底部横线 */
var G_PLAYER = {
  col: { c1: '#3A2340', c2: '#140A17' },
  parts: [
    { d: 'M32 18 H48 V82 H32 Z', ln: 1, s: '#FF73A9', sw: 6.4 },
    { c: [65, 39, 21], ln: 1, s: '#FF73A9', sw: 6.2 },
    { d: 'M48 74 H84', ln: 1, s: '#FF73A9', sw: 6.2 }
  ]
};

/* 8 Stacks：自上而下三层，逐层加长 */
var G_STACKS = {
  col: { c1: '#F6F9FA', c2: '#C6D3D8' },
  parts: [
    { d: 'M36 20 H64 V32 H36 Z', f: '#FFFFFF', s: '#8FA3AA', sw: 1.6 },
    { d: 'M30 38 H70 V50 H30 Z', f: '#6FE0E6', s: '#3FA3AB', sw: 1.6 },
    { d: 'M22 56 H78 V68 H22 Z', f: '#33AE9C', s: '#23806F', sw: 1.6 }
  ]
};

/* 9 文稿（Write）：书本 + 书脊 + 书页卷边 + W */
var G_WRITE = {
  col: { c1: '#FDFDFF', c2: '#C6CFDC' },
  parts: [
    { d: 'M14 16 V86 M19 16 V86', ln: 1, s: '#A2B0C2', sw: 3.4 },
    { d: 'M24 16 H70 V86 H24 Z', f: '#FBFCFF', s: '#8E9CAF', sw: 1.8 },
    { d: 'M14 86 C17 80 21 80 24 86', ln: 1, s: '#A2B0C2', sw: 3.4 },
    { d: 'M70 60 C78 60 82 65 82 70 C82 76 78 81 72 81', ln: 1, s: '#8E9CAF', sw: 3.6 },
    { d: 'M30 46 L34 68 L38 54 L42 68 L46 46', ln: 1, s: '#2E6FB8', sw: 4 }
  ]
};

/* 10 演示（Demos）：投影幕（含 ☮）+ 立杆底座 + 投影机 */
var G_DEMOS = {
  col: { c1: '#5C86E8', c2: '#1A3C8C' },
  parts: [
    { d: 'M20 18 H80 V50 H20 Z', f: '#F8FBFF', s: '#122C66', sw: 1.8 },
    { d: 'M25 23 H75 V45 H25 Z', ln: 1, s: '#3D7FD6', sw: 2.2 },
    { c: [50, 34, 9], ln: 1, s: '#3D7FD6', sw: 2.4 },
    { d: 'M50 25 V43 M50 34 L43 41 M50 34 L57 41', ln: 1, s: '#3D7FD6', sw: 2.4 },
    { d: 'M75 50 L80 56', ln: 1, s: '#C9DAF8', sw: 3 },
    { d: 'M50 50 V72', ln: 1, s: '#D8E4FF', sw: 4.4 },
    { e: [50, 75, 15, 4], f: '#D8E4FF', s: '#122C66', sw: 1.6 },
    { d: 'M14 54 H32 V70 H14 Z', f: '#E8F1FF', s: '#122C66', sw: 1.6 }
  ]
};

/* 11 表格（Charts）：两只叠放的杯子（左高有把手、右矮在前） */
var G_CHARTS = {
  col: { c1: '#F2F6FA', c2: '#B9C6D4' },
  parts: [
    { e: [42, 32, 15, 5], f: '#FFFFFF', s: '#6E8496', sw: 2 },
    { d: 'M27 32 V68 A15 6 0 0 0 57 68 V32', f: '#EAF2F8', s: '#6E8496', sw: 2 },
    { d: 'M57 40 C68 40 68 60 57 60', ln: 1, s: '#6E8496', sw: 3.6 },
    { d: 'M29 44 H55 M29 54 H55 M29 64 H55', ln: 1, s: '#9FB3C6', sw: 1.8 },
    { e: [68, 50, 13, 4.6], f: '#FFFFFF', s: '#5E7488', sw: 2 },
    { d: 'M55 50 V70 A13 5 0 0 0 81 70 V50', f: '#DCE8F2', s: '#5E7488', sw: 2 },
    { d: 'M57 58 H79 M57 66 H79', ln: 1, s: '#9FB3C6', sw: 1.8 }
  ]
};

/* 12 笔记（Notes）：便签 + 顶部夹子 + N + 铅笔 + 波浪 */
var G_NOTES = {
  col: { c1: '#FFF0B8', c2: '#F0BE28' },
  parts: [
    { d: 'M26 14 H74 V86 H26 Z', f: '#FFFDF2', s: '#D9B84A', sw: 1.6 },
    { d: 'M26 22 H74', ln: 1, s: '#D9B84A', sw: 3.2 },
    { d: 'M34 10 V22 M66 10 V22', ln: 1, s: '#D9B84A', sw: 3.2 },
    { d: 'M29 44 V68 M29 44 L43 68 M43 44 V68', ln: 1, s: '#C9971A', sw: 4 },
    { d: 'M62 30 L74 42 L68 48 L56 36 Z', f: '#3A3A3C', s: '#1D1D1F', sw: 1.4 },
    { d: 'M56 36 L52 42 L58 42 Z', f: '#F0BE28', s: '#1D1D1F', sw: 1 },
    { d: 'M29 78 Q35 74 41 78 T53 78', ln: 1, s: '#C9971A', sw: 2.4 }
  ]
};

/* 13 PkgMgr：等轴测纸箱 + 翻盖 + 标签 */
var G_PKG = {
  col: { c1: '#F0CE9A', c2: '#A9712F' },
  parts: [
    { d: 'M28 42 L52 32 L80 32 L56 42 Z', f: '#E8BE84', s: '#7C4E1B', sw: 1.6 },
    { d: 'M56 42 L80 32 V72 L56 82 Z', f: '#C08A47', s: '#7C4E1B', sw: 1.6 },
    { d: 'M28 42 V82 H56 V42', f: '#D9A45F', s: '#7C4E1B', sw: 1.6 },
    { d: 'M28 42 L16 24 L40 14 L52 32', f: '#EFD0A2', s: '#7C4E1B', sw: 1.6 },
    { d: 'M32 62 H46 V74 H32 Z', f: '#FBF4E6', s: '#7C4E1B', sw: 1.2 },
    { d: 'M35 66 H43 M35 69 H43 M35 72 H40', ln: 1, s: '#7C4E1B', sw: 1 },
    { d: 'M52 32 L28 42', ln: 1, s: '#7C4E1B', sw: 1.4 }
  ]
};

/* 14 日历：日历页 + 两个装订环 + Jul + 27 */
var G_CAL = {
  col: { c1: '#FFFFFF', c2: '#E7E9EE' },
  parts: [
    { d: 'M4.2 30 H95.8', ln: 1, s: '#C0271C', sw: 2.6 },
    { d: 'M34 30 V16 A4.4 4.4 0 0 1 42.8 16 V30', ln: 1, s: '#8A8F98', sw: 2.4 },
    { d: 'M57 30 V16 A4.4 4.4 0 0 1 65.8 16 V30', ln: 1, s: '#8A8F98', sw: 2.4 },
    { d: 'M2.5 30 H97.5 V74 A23 23 0 0 1 74.5 97.5 H25.5 A23 23 0 0 1 2.5 74 Z', soft: 1, f: '#FAFAFC' },
    { t: { s: 'Jul', x: 50, y: 42, size: 11, w: 700 }, f: '#C0271C' },
    { t: { s: '27', x: 50, y: 80, size: 38, w: 500 }, f: '#1D1D1F' }
  ]
};

/* 15 邮件（Mail）：锯齿邮票框 + 内框风景（山 + 太阳） */
var G_MAIL = {
  col: { c1: '#6FB6F5', c2: '#1C5FA8' },
  parts: [
    { d: _teeth(18, 18, 82, 82, 9, 2.4), f: '#FFFFFF', s: '#3A7EC4', sw: 1.2 },
    { d: 'M30 30 H70 V72 H30 Z', ln: 1, s: '#5C93C8', sw: 1.8 },
    { d: 'M34 66 L46 46 L55 61 L63 49 L70 66', ln: 1, s: '#3A7EC4', sw: 2.6 },
    { c: [61, 40, 4.6], ln: 1, s: '#3A7EC4', sw: 2.2 }
  ]
};

/* 16 待办（Todo）：纸张 + 大对勾 + 右下折角 + 底部三条 */
var G_TODO = {
  col: { c1: '#FCFDFF', c2: '#CBD5E1' },
  parts: [
    { d: 'M26 16 H74 V84 H26 Z', f: '#FCFDFF', s: '#8C9CAD', sw: 1.8 },
    { d: 'M62 84 L74 72 V84 Z', f: '#E2E8F0', s: '#9FAEBD', sw: 1.4 },
    { d: 'M34 50 L46 64 L68 30', ln: 1, s: '#2E86D6', sw: 5 },
    { d: 'M30 74 H36 V80 H30 Z M42 74 H48 V80 H42 Z M54 74 H60 V80 H54 Z', ln: 1, s: '#B4C1CE', sw: 2.4 }
  ]
};


/* 附：文件夹（不是应用图标，供 Files 与桌面复用）——手稿方形底座 + 蓝色双片 */
var G_FOLDER = {
  col: { c1: '#EAF5FF', c2: '#AFD3F6' },
  parts: [
    { d: 'M14 34 A6 6 0 0 1 20 28 H40 L47 36 H82 A6 6 0 0 1 88 42 V46 H14 Z', f: '#8FC4F2', s: '#5A9BD4', sw: 1.4 },
    { d: 'M12 46 H88 L84 76 A7 7 0 0 1 77 82 H23 A7 7 0 0 1 16 76 Z', f: '#3E93DC', s: '#1B6DB4', sw: 1.4 },
    { d: 'M12 46 H88 L86.4 58 H13.6 Z', f: '#5FAEEA', s: 'none', sw: 0 }
  ]
};

var PICLIB = {
  term: G_TERM, files: G_FILES, turing: G_TURING, papers: G_PAPERS,
  autonomous: G_AUTO, cylinder: G_CYL, player: G_PLAYER, stacks: G_STACKS,
  write: G_WRITE, demos: G_DEMOS, charts: G_CHARTS, notes: G_NOTES,
  pkgmgr: G_PKG, calendar: G_CAL, mail: G_MAIL, todo: G_TODO, folder: G_FOLDER
};

/* Turing 四通道配色：只换线色与点色 */
function picTuring(ring, dot) {
  var d = JSON.parse(JSON.stringify(G_TURING));
  d.parts[0].s = ring;
  d.parts[1].s = ring;
  d.parts[1].f = dot;
  return d;
}
