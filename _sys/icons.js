/* ============================================================================
   图标工厂 —— 手稿 2.2 节「拟物扁平结合，圆角 squircle 基底，全系统统一一套绘制源」
   坐标系 100×100，圆角 23（squircle 比例）。所有图标由本文件生成，无外部资源。
   ========================================================================== */
var _uid = 0;

function _g(n, c1, c2, x1, y1, x2, y2) {
  return '<linearGradient id="' + n + '" x1="' + (x1 || 0) + '" y1="' + (y1 || 0) +
         '" x2="' + (x2 === undefined ? 0 : x2) + '" y2="' + (y2 === undefined ? 1 : y2) + '">' +
         '<stop offset="0" stop-color="' + c1 + '"/><stop offset="1" stop-color="' + c2 + '"/></linearGradient>';
}

/* 基底：渐变圆角方 + 顶部玻璃高光 + 1px 内描边 */
function ic(c1, c2, inner, opt) {
  opt = opt || {};
  var n = ++_uid, r = opt.r || 23;
  return '<svg viewBox="0 0 100 100" xmlns="http://www.w3.org/2000/svg" class="svgico">' +
    '<defs>' + _g('b' + n, c1, c2) +
      '<linearGradient id="s' + n + '" x1="0" y1="0" x2="0" y2="1">' +
        '<stop offset="0" stop-color="#fff" stop-opacity=".40"/>' +
        '<stop offset=".42" stop-color="#fff" stop-opacity=".08"/>' +
        '<stop offset="1" stop-color="#fff" stop-opacity="0"/></linearGradient>' +
    '</defs>' +
    '<rect x="2.5" y="2.5" width="95" height="95" rx="' + r + '" fill="url(#b' + n + ')"/>' +
    '<rect x="2.5" y="2.5" width="95" height="95" rx="' + r + '" fill="url(#s' + n + ')"/>' +
    inner +
    '<rect x="3" y="3" width="94" height="94" rx="' + r + '" fill="none" stroke="#000" stroke-opacity=".17" stroke-width="1.4"/>' +
    '<rect x="4" y="4" width="92" height="44" rx="' + Math.max(6, r - 4) + '" fill="#fff" fill-opacity=".07"/>' +
  '</svg>';
}

var IC = {};

/* —— 系统标志：左竖长方体 + 倒三角 + 右竖长方体，宽比 1 : 0.8 : 1 —— */
IC.logo = function (col, bg) {
  col = col || '#1D1D1F';
  var body = '<path d="M8 4 h26 v122 h-26 z" fill="' + col + '"/>' +
             '<path d="M68 4 h26 v122 h-26 z" fill="' + col + '"/>' +
             '<path d="M40 4 h22 l-11 88 z" fill="' + col + '"/>';
  return bg ? ic(bg[0], bg[1], body) : '<svg viewBox="4 0 92 130" class="svgico">' + body + '</svg>';
};
IC.about = function () { return osxIco('about'); };

/* ============================================================================
   应用图标：暂用 OS X 10.9 拟物图标（icons_osx.js）
   ---------------------------------------------------------------------------
   手稿「11. 图标」页的 16 个线稿几何仍完整保留在 pic.js（PICLIB），
   此处只做「哪一套渲染」的开关：
     fill（默认）  IC9 拟物图标，10.9 材质：圆角底座 + 玻璃高光 + 内描边
     line（?line=1） 手稿铅笔线稿，用于随时核对形状
   ========================================================================== */
var ICON_MODE = /[?&]line=1(&|$)/.test(location.search) ? 'line' : 'fill';
function picm(def) { return pic(def, ICON_MODE); }
function osxIco(k) { return (typeof IC9 !== 'undefined' && IC9[k]) ? IC9[k]() : ''; }
/* 有 OS X 替身就用替身，线稿模式退回手稿几何 */
function A(k, def) { return ICON_MODE === 'line' ? picm(def) : osxIco(k); }

IC.folder    = function () { return A('folder', G_FOLDER); };
IC.files     = function () { return A('finder', G_FILES); };
IC.term      = function () { return A('terminal', G_TERM); };
IC.turing    = function () { return A('turing', G_TURING); };
IC.turing_ahead   = function () { return A('turing_ahead', picTuring('#0A84FF', '#FFFFFF')); };
IC.turing_nightly = function () { return A('turing_nightly', picTuring('#6B3FA0', '#FF9500')); };
IC.turing_lts     = function () { return A('turing_lts', picTuring('#0B6E6E', '#FF3B30')); };
IC.papers    = function () { return A('papers', G_PAPERS); };
IC.autonomous= function () { return A('automator', G_AUTO); };
IC.cylinder  = function () { return A('diskutil', G_CYL); };
IC.player    = function () { return A('music', G_PLAYER); };
IC.stacks    = function () { return A('launchpad', G_STACKS); };
IC.write     = function () { return A('textedit', G_WRITE); };
IC.demos     = function () { return A('imovie', G_DEMOS); };
IC.charts    = function () { return A('keynote', G_CHARTS); };
IC.notes     = function () { return A('notes', G_NOTES); };
IC.pkgmgr    = function () { return A('appstore', G_PKG); };
IC.calendar  = function () { return A('calendar', G_CAL); };
IC.mail      = function () { return A('mail', G_MAIL); };
IC.todo      = function () { return A('reminders', G_TODO); };

/* —— Preference：八齿齿轮 —— */
IC.prefs = function () { return osxIco('prefs'); };

/* —— Calculator：显示 + 键盘 —— */
IC.calc = function () { return osxIco('calculator'); };

/* —— Clock：钟面 —— */
IC.clock = function () { return osxIco('clock'); };

/* —— Resources：活动曲线 —— */
IC.resources = function () { return osxIco('activity'); };

/* —— Disk Utility：金属硬盘 —— */
IC.disk = function () { return osxIco('disk'); };

/* —— Saves：时间机器 —— */
IC.saves = function () { return osxIco('timemachine'); };

/* —— Altr：代码编辑器 —— */
IC.altr = function () { return osxIco('script'); };

/* —— Albums：相册 —— */
IC.albums = function () { return osxIco('image'); };

/* —— Recorder：录音 —— */
IC.recorder = function () { return osxIco('audio'); };

/* —— Fonts：Aa —— */
IC.fonts = function () { return osxIco('dictionary'); };

/* —— Bypass：快传 —— */
IC.bypass = function () { return osxIco('bypass'); };

/* —— 第 III 层运行时：色块 + 语言标记（手稿 2.4 明列） —— */
IC.rt = function (mark, c1, c2, fg) {
  fg = fg || '#fff';
  var n = ++_uid;
  return '<svg viewBox="0 0 100 100" xmlns="http://www.w3.org/2000/svg" class="svgico">' +
    '<defs>' + _g('rt' + n, c1, c2) + '</defs>' +
    '<rect x="2.5" y="2.5" width="95" height="95" rx="23" fill="url(#rt' + n + ')"/>' +
    '<text x="50" y="50" text-anchor="middle" dominant-baseline="central" ' +
      'font-family="Helvetica,Arial,sans-serif" font-size="' + (mark.length > 3 ? 23 : 32) + '" ' +
      'font-weight="700" fill="' + fg + '">' + mark + '</text>' +
    '<rect x="3" y="3" width="94" height="94" rx="23" fill="none" stroke="#000" stroke-opacity=".16" stroke-width="1.4"/>' +
  '</svg>';
};
IC.java  = function () { return IC.rt('J', '#5A8FBF', '#2B5A82'); };
IC.jre   = function () { return IC.rt('JRE', '#7FA8C9', '#3D6B8C'); };
IC.py    = function () { return IC.rt('Py', '#4B8BBE', '#2B5A7E'); };
IC.node  = function () { return IC.rt('JS', '#7FAF4A', '#3D7028'); };
IC.go    = function () { return IC.rt('Go', '#5AC8E8', '#0F7EA0'); };
IC.rust  = function () { return IC.rt('Rs', '#D08A5A', '#8A4A1E'); };
IC.zig   = function () { return IC.rt('Zg', '#E8B23A', '#9A6A10'); };
IC.swift = function () { return IC.rt('Sw', '#F0803A', '#B03A10'); };
IC.ccf   = function () { return IC.rt('CCF', '#8E8E93', '#48484A'); };

/* ============================ 16px 线性 UI 图标 ============================ */
var UI = {
  sliders: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round"><path d="M4 8h10M18 8h2M4 16h4M12 16h8"/><circle cx="16" cy="8" r="2.2" fill="currentColor" stroke="none"/><circle cx="10" cy="16" r="2.2" fill="currentColor" stroke="none"/></svg>',
  bell: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round"><path d="M6 16V11a6 6 0 1112 0v5l1.5 2h-15z"/><path d="M10 20a2 2 0 004 0"/></svg>',
  left: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M14 6l-6 6 6 6"/></svg>',
  right: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M10 6l6 6-6 6"/></svg>',
  grid: '<svg viewBox="0 0 24 24" fill="currentColor"><rect x="4" y="4" width="7" height="7" rx="1.5"/><rect x="13" y="4" width="7" height="7" rx="1.5"/><rect x="4" y="13" width="7" height="7" rx="1.5"/><rect x="13" y="13" width="7" height="7" rx="1.5"/></svg>',
  list: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round"><path d="M4 7h16M4 12h16M4 17h16"/></svg>',
  search: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8"><circle cx="11" cy="11" r="6.2"/><path d="M16 16l4 4" stroke-linecap="round"/></svg>',
  folder: '<svg viewBox="0 0 24 24" fill="currentColor"><path d="M3 7a2 2 0 012-2h4l2 2h8a2 2 0 012 2v9a2 2 0 01-2 2H5a2 2 0 01-2-2z"/></svg>',
  gear: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7"><circle cx="12" cy="12" r="3.2"/><path d="M12 3v2M12 19v2M3 12h2M19 12h2M5.6 5.6l1.4 1.4M17 17l1.4 1.4M18.4 5.6L17 7M7 17l-1.4 1.4"/></svg>',
  wifi: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round"><path d="M2 8.5C8 3.5 16 3.5 22 8.5M5.5 12.3c4-3.2 9-3.2 13 0M9 16c1.8-1.4 4.2-1.4 6 0"/><circle cx="12" cy="19.4" r="1.2" fill="currentColor" stroke="none"/></svg>',
  bt: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linejoin="round"><path d="M8 7l8 10V3L8 11h8"/></svg>',
  lock: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7"><rect x="5" y="10" width="14" height="10" rx="2"/><path d="M8 10V7a4 4 0 018 0v3"/></svg>',
  power: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round"><path d="M12 3v9"/><path d="M6.5 7a8 8 0 1011 0"/></svg>',
  moon: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7"><path d="M20 14a8 8 0 01-10-10 8.4 8.4 0 1010 10z"/></svg>',
  restart: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round"><path d="M20 12a8 8 0 11-2.6-5.9"/><path d="M20 4v5h-5"/></svg>',
  plus: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><path d="M12 5v14M5 12h14"/></svg>',
  trash: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round"><path d="M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13"/></svg>',
  copy: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7"><rect x="8" y="8" width="12" height="12" rx="2"/><path d="M16 8V6a2 2 0 00-2-2H6a2 2 0 00-2 2v8a2 2 0 002 2h2"/></svg>',
  cut: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7"><circle cx="6" cy="18" r="2.6"/><circle cx="18" cy="18" r="2.6"/><path d="M8 16L18 4M16 16L6 4"/></svg>',
  pen: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linejoin="round"><path d="M4 20l4-1 11-11-3-3L5 16z"/></svg>',
  send: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linejoin="round"><path d="M21 4L3 11l7 3 3 7z"/></svg>',
  zip: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7"><rect x="5" y="3" width="14" height="18" rx="2"/><path d="M10 3v8h4V3M10 13h4"/></svg>',
  autonomous: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linejoin="round"><path d="M6 19l5-14 2-1.5L15 5l5 14"/><path d="M9 14h6"/></svg>'
};
