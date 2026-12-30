/* ============================================================================
   M4KK1 桌面演示 —— 外壳 / 窗口 / 应用
   ========================================================================== */
var $ = function (s, r) { return (r || document).querySelector(s); };
var $$ = function (s, r) { return Array.prototype.slice.call((r || document).querySelectorAll(s)); };
function on(el, ev, fn) { if (el) el.addEventListener(ev, fn); }
function esc(s) { return String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;'); }

var _toastTimer = 0;
function toast(msg) {
  var t = $('#toast');
  t.textContent = msg; t.classList.add('show');
  clearTimeout(_toastTimer);
  _toastTimer = setTimeout(function () { t.classList.remove('show'); }, 1900);
}

/* ============================ 壁纸（六套，同 ui_apple.h UA_WALLPAPER_TABLE） ============================ */
var WALLS = [
  { k: 'sequoia',  n: 'Sequoia',  a: '#152233', b: '#395C7A', g: '#6FA3CC' },
  { k: 'horizon',  n: 'Horizon',  a: '#222C3E', b: '#596884', g: '#8FA6C4' },
  { k: 'twilight', n: 'Twilight', a: '#291F36', b: '#58446B', g: '#A98FC8' },
  { k: 'graphite', n: 'Graphite', a: '#202022', b: '#434549', g: '#8A8D92' },
  { k: 'sand',     n: 'Sand',     a: '#302619', b: '#70603F', g: '#C9A972' },
  { k: 'forest',   n: 'Forest',   a: '#1A2A20', b: '#3C5F48', g: '#7FB08F' }
];
var wallIdx = 0;

function wallSVG(k) {
  var w = WALLS[k], u = 'w' + k;
  return '<svg viewBox="0 0 1600 900" preserveAspectRatio="xMidYMid slice" xmlns="http://www.w3.org/2000/svg">' +
    '<defs>' +
      '<linearGradient id="sky' + u + '" x1="0" y1="0" x2=".18" y2="1">' +
        '<stop offset="0" stop-color="' + w.a + '"/><stop offset="1" stop-color="' + w.b + '"/></linearGradient>' +
      '<radialGradient id="glow' + u + '" cx=".72" cy=".22" r=".62">' +
        '<stop offset="0" stop-color="' + w.g + '" stop-opacity=".38"/>' +
        '<stop offset="1" stop-color="' + w.g + '" stop-opacity="0"/></radialGradient>' +
      '<linearGradient id="rd' + u + '" x1="0" y1="0" x2="0" y2="1">' +
        '<stop offset="0" stop-color="' + w.g + '" stop-opacity=".30"/>' +
        '<stop offset="1" stop-color="' + w.a + '" stop-opacity=".0"/></linearGradient>' +
      '<filter id="bl' + u + '" x="-30%" y="-30%" width="160%" height="160%"><feGaussianBlur stdDeviation="42"/></filter>' +
      '<filter id="bl2' + u + '" x="-30%" y="-30%" width="160%" height="160%"><feGaussianBlur stdDeviation="12"/></filter>' +
    '</defs>' +
    '<rect width="1600" height="900" fill="url(#sky' + u + ')"/>' +
    '<rect width="1600" height="900" fill="url(#glow' + u + ')"/>' +
    '<ellipse cx="1180" cy="700" rx="700" ry="340" fill="' + w.g + '" opacity=".16" filter="url(#bl' + u + ')"/>' +
    '<ellipse cx="300" cy="240" rx="520" ry="300" fill="' + w.g + '" opacity=".09" filter="url(#bl' + u + ')"/>' +
    '<path d="M-80 640 C 260 520 470 700 760 588 C 1030 484 1290 640 1680 512 L1680 960 L-80 960 Z" fill="url(#rd' + u + ')"/>' +
    '<path d="M-80 742 C 280 650 520 800 820 700 C 1090 610 1320 760 1680 664 L1680 960 L-80 960 Z" fill="' + w.b + '" opacity=".30"/>' +
    '<path d="M-80 830 C 300 760 600 860 940 792 C 1210 738 1440 828 1680 780 L1680 960 L-80 960 Z" fill="' + w.a + '" opacity=".42"/>' +
    '<path d="M-80 706 C 320 604 600 776 900 660 C 1150 564 1380 690 1680 596" fill="none" stroke="' + w.g + '" stroke-opacity=".16" stroke-width="30" filter="url(#bl2' + u + ')"/>' +
    '<path d="M240 300 C 520 258 760 300 1020 268" fill="none" stroke="#fff" stroke-opacity=".06" stroke-width="7" filter="url(#bl2' + u + ')"/>' +
  '</svg>';
}

function setWall(k) {
  wallIdx = k;
  $('#wallpaper').innerHTML = wallSVG(k) + '<div class="grain"></div>';
  var lb = $('#lock-bg');
  if (lb) lb.innerHTML = wallSVG(k);
  $$('#pref-body .wp').forEach(function (e, i) { e.classList.toggle('on', i === k); });
  var dots = $$('#mb-desks .desk-dot');
  dots.forEach(function () {});
}

/* ============================ 应用表（手稿 2.4 四层体系） ============================ */
var APPS = [
  { id: 'files', n: 'Files', ic: 'files', win: 'files' },
  { id: 'prefs', n: 'Preference', ic: 'prefs', win: 'prefs' },
  { id: 'term', n: 'Terminal', ic: 'term', win: 'term' },
  { id: 'player', n: 'Player', ic: 'player', win: 'player' },
  { id: 'calendar', n: 'Calendar', ic: 'calendar' },
  { id: 'clock', n: 'Clock', ic: 'clock' },
  { id: 'calc', n: 'Calculator', ic: 'calc' },
  { id: 'mail', n: 'Mail', ic: 'mail' },
  { id: 'stacks', n: 'Stacks', ic: 'stacks', win: 'stacks' },
  { id: 'pkgmgr', n: 'PkgMgr', ic: 'pkgmgr' },
  { id: 'demos', n: 'Demos', ic: 'demos' },
  { id: 'notes', n: 'Notes', ic: 'notes' },
  { id: 'write', n: 'Write', ic: 'write' },
  { id: 'charts', n: 'Charts', ic: 'charts' },
  { id: 'altr', n: 'Altr', ic: 'altr' },
  { id: 'turing', n: 'Turing', ic: 'turing' },
  { id: 'papers', n: 'Papers', ic: 'papers' },
  { id: 'autonomous', n: 'Autonomous', ic: 'autonomous' },
  { id: 'cylinder', n: 'Cylinder', ic: 'cylinder' },
  { id: 'albums', n: 'Albums', ic: 'albums' },
  { id: 'recorder', n: 'Recorder', ic: 'recorder' },
  { id: 'fonts', n: 'Fonts', ic: 'fonts' },
  { id: 'saves', n: 'Saves', ic: 'saves' },
  { id: 'todo', n: 'Todo', ic: 'todo' },
  { id: 'resources', n: 'Resources', ic: 'resources' },
  { id: 'disk', n: 'Disk Utility', ic: 'disk' },
  { id: 'about', n: 'About M4KK1', ic: 'about', win: 'about' },
  { id: 'turing_ahead', n: 'Turing Ahead', ic: 'turing_ahead' }
];
var APP = {};
APPS.forEach(function (a) { APP[a.id] = a; });

function appIcon(id, sz) {
  var a = APP[id];
  var fn = IC[a ? a.ic : id];
  var s = fn ? fn() : IC.files();
  return '<span class="ic" style="width:' + (sz || 44) + 'px;height:' + (sz || 44) + 'px;' +
         'display:inline-block;flex:0 0 auto">' + s + '</span>';
}

/* ============================ 窗口管理 ============================ */
var zTop = 100, curApp = 'files';
var WIN_IDS = ['files', 'player', 'term', 'prefs', 'about', 'stacks'];

function winEl(id) { return $('#win-' + id); }

function focusWin(id) {
  var el = winEl(id); if (!el) return;
  zTop += 1; el.style.zIndex = zTop;
  $$('.window').forEach(function (w) { w.classList.remove('front'); });
  el.classList.add('front');
  curApp = id;
  var a = APP[id];
  if (a) $('.mb-app').textContent = a.n === 'About M4KK1' ? 'About' : a.n;
}

function openWin(id, silent) {
  var el = winEl(id); if (!el) return;
  el.classList.add('open'); el.classList.remove('back');
  focusWin(id);
  if (!silent) closeAll();          // 菜单/面板互斥
  renderCapsule();
}

function closeWin(id) {
  var el = winEl(id); if (!el) return;
  el.classList.remove('open', 'front');
  renderCapsule();
  var open = $$('.window.open');
  if (open.length) focusWin(open[open.length - 1].getAttribute('data-app'));
  else { curApp = ''; $('.mb-app').textContent = 'Desktop'; }
}

/* 拖动 + 前置 */
WIN_IDS.forEach(function (id) {
  var el = winEl(id); if (!el) return;
  on(el, 'mousedown', function (e) {
    focusWin(id);
    if (e.button === 2) return;
  });
  var tb = $('.win-title', el), dragging = false, ox = 0, oy = 0;
  on(tb, 'mousedown', function (e) {
    if (e.target.closest('.tl')) return;
    dragging = true;
    var r = el.getBoundingClientRect();
    ox = e.clientX - r.left; oy = e.clientY - r.top;
    el.style.transition = 'none';
    e.preventDefault();
  });
  on(document, 'mousemove', function (e) {
    if (!dragging) return;
    var x = Math.max(-40, Math.min(window.innerWidth - 120, e.clientX - ox));
    var y = Math.max(26, Math.min(window.innerHeight - 40, e.clientY - oy));
    el.style.left = x + 'px'; el.style.top = y + 'px';
  });
  on(document, 'mouseup', function () { dragging = false; el.style.transition = ''; });
});

/* ============================ 顶栏 ============================ */
var DESKS = ['Desktop 1', 'Desktop 2', 'Desktop 3', 'Desktop 4'], deskIdx = 0;

function renderDesks() {
  var h = '';
  for (var i = 0; i < 4; i++)
    h += '<i class="desk-dot' + (i === deskIdx ? ' on' : '') + '" data-desk="' + i + '"></i>';
  h += '<span class="desk-name">' + DESKS[deskIdx] + '</span>';
  $('#mb-desks').innerHTML = h;
  $$('#mb-desks .desk-dot').forEach(function (d) {
    on(d, 'click', function (e) { e.stopPropagation(); setDesk(+d.getAttribute('data-desk')); });
  });
}
function setDesk(i) {
  deskIdx = (i + 4) % 4;
  renderDesks();
  toast(DESKS[deskIdx]);
}

var MENUS = {
  logo: [
    { t: '关于本系统', fn: function () { openWin('about'); } },
    { t: '系统信息', fn: function () { openWin('term'); } },
    '-',
    { t: '系统偏好设置…', fn: function () { openWin('prefs'); } },
    { t: '软件更新…', fn: function () { toast('已是最新：1.0.0 build 221'); } },
    '-',
    { t: '睡眠', fn: function () { toast('睡眠（演示不真的睡）'); } },
    { t: '重新启动…', fn: function () { bootAgain(); } },
    { t: '关机…', fn: function () { toast('关机（演示不真的关）'); } }
  ],
  app: [
    { t: '关于 Files', fn: function () { toast('Files 1.4.0 · libui 窗口 chrome'); } },
    '-',
    { t: '偏好设置…', k: 'Sys+,', fn: function () { openWin('prefs'); } },
    { t: '隐藏 Files', k: 'Sys+H', fn: function () { closeWin('files'); } },
    '-',
    { t: '退出 Files', k: 'Sys+Q', fn: function () { closeWin('files'); } }
  ],
  window: [
    { t: '最小化', k: 'Sys+M', fn: function () { toast('最小化（演示保留窗口）'); } },
    { t: '缩放', fn: function () { toast('客户端固定尺寸，Zoom 语义为居中'); } },
    '-',
    { t: '循环窗口', k: 'Sys+`', fn: function () { cycleWin(); } },
    { t: '前置全部', fn: function () { var o = $$('.window.open'); if (o.length) focusWin(o[o.length - 1].getAttribute('data-app')); } }
  ],
  file: [
    { t: '新建窗口', k: 'Sys+N', fn: function () { toast('新建 Files 窗口（演示复用同一窗口）'); } },
    { t: '新建标签页', k: 'Sys+T', fn: function () { toast('新标签页：devel'); } },
    { t: '打开…', k: 'Sys+O', fn: function () { toast('打开：请双击文件'); } },
    '-',
    { t: '关闭窗口', k: 'Sys+W', fn: function () { closeWin(curApp); } }
  ],
  desktop: [
    { t: '显示桌面', k: 'Sys+D', fn: function () { showDeskToggle(); } },
    { t: '预览桌面', k: 'Sys+⇧D', fn: function () { toast('预览桌面：窗口临时透明'); } },
    '-',
    { t: '虚拟桌面概览', k: 'Sys+Space', fn: function () { showOverview(); } },
    { t: '切换壁纸', fn: function () { setWall((wallIdx + 1) % 6); toast('壁纸：' + WALLS[wallIdx].n); } },
    '-',
    { t: '启动台', k: 'Sys+R', fn: function () { toggleLP(true); } }
  ]
};

function openMenu(key, anchor) {
  var list = MENUS[key]; if (!list) return;
  var m = $('#mb-menu');
  m.innerHTML = list.map(function (it) {
    if (it.t === '-') return '<div class="msep"></div>';
    return '<div class="mi' + (it.dis ? ' dis' : '') + '" data-mi="' + esc(it.t) + '">' +
      esc(it.t) + (it.k ? '<span class="k">' + it.k + '</span>' : '') + '</div>';
  }).join('');
  var r = anchor.getBoundingClientRect();
  m.style.left = Math.min(r.left, window.innerWidth - 230) + 'px';
  m.classList.add('open');
  $$('.mb-item').forEach(function (e) { e.classList.remove('open'); });
  anchor.classList.add('open');
  $$('#mb-menu .mi').forEach(function (row) {
    if (row.classList.contains('dis')) return;
    on(row, 'click', function () {
      var it = list.filter(function (x) { return x.t === row.getAttribute('data-mi'); })[0];
      closeAll();
      setTimeout(function () { if (it && it.fn) it.fn(); }, 60);
    });
  });
}

function cycleWin() {
  var open = $$('.window.open').map(function (w) { return w.getAttribute('data-app'); });
  if (!open.length) return;
  var i = open.indexOf(curApp);
  openWin(open[(i + 1) % open.length]);
}

/* ============================ 桌面图标 ============================ */
var DESK_ICONS = [
  { id: 'drive0', n: 'Drive 0', ic: 'disk', right: 30, top: 18 },
  { id: 'm4kk1', n: 'M4KK1', ic: 'folder', right: 30, top: 112 },
  { id: 'info', n: '说明.rtf', ic: 'write', right: 30, top: 206 }
];

function renderDesktop() {
  $('#desktop').innerHTML = DESK_ICONS.map(function (d) {
    return '<div class="dsk" data-dsk="' + d.id + '" style="right:' + d.right + 'px;top:' + d.top + 'px">' +
      '<div class="ic">' + IC[d.ic]() + '</div><span class="lb">' + d.n + '</span></div>';
  }).join('');
  $$('#desktop .dsk').forEach(function (e) {
    on(e, 'click', function (ev) {
      ev.stopPropagation();
      $$('#desktop .dsk').forEach(function (x) { x.classList.remove('sel'); });
      e.classList.add('sel');
    });
    on(e, 'dblclick', function () {
      var id = e.getAttribute('data-dsk');
      if (id === 'drive0') { openWin('files'); toast('Drive 0 · 512 GB · YAFS'); }
      else if (id === 'm4kk1') { openWin('files'); }
      else { toast('说明.rtf · Write 未在本演示实现'); }
    });
  });
}

/* ============================ Files ============================ */
var NAVS = [
  { g: '个人收藏' },
  { n: 'home', i: 'grid', c: '#0A84FF', on: true },
  { n: 'devel', i: 'folder', c: '#0A84FF' },
  { n: 'Desktop', i: 'folder', c: '#5AC8FA' },
  { n: 'Downloads', i: 'folder', c: '#FF9500' },
  { n: 'Pictures', i: 'folder', c: '#FF3B30', tag: true },
  { n: 'Projects', i: 'folder', c: '#FFCC00', tag: true },
  { g: '设备' },
  { n: 'Drive 0', i: 'disk', c: '#8E8E93' },
  { n: 'SATA 1', i: 'disk', c: '#8E8E93' },
  { n: 'YAFS 快照', i: 'saves', c: '#5E6AD2' }
];

var FILES = [
  { n: 'devel', t: 'folder' }, { n: 'design', t: 'folder' }, { n: 'backup', t: 'folder' },
  { n: 'm4kk1-1.0.0.iso', t: 'disk' }, { n: 'kernel.prog', t: 'prog', ic: 'hd' },
  { n: 'build.4sh', t: 'script' }, { n: 'libui.lf', t: 'lib' },
  { n: 'roadmap.md', t: 'doc' }, { n: 'wallpaper.mp4', t: 'movie' },
  { n: 'notes.txt', t: 'doc' }, { n: 'charts.png', t: 'image' },
  { n: 'sources.tar.gz', t: 'zip' }, { n: 'Player.prog', t: 'prog', ic: 'movie' },
  { n: 'Altr.prog', t: 'prog', ic: 'script' }
];

function fileIcon(t, k) {
  if (ICON_MODE !== 'line' && k && IC9[k]) return IC9[k]();
  switch (t) {
    case 'folder': return IC.folder();
    case 'disk': return IC.disk();
    case 'prog': return IC.pkgmgr();
    case 'script': return IC.term();
    case 'lib': return IC.prefs();
    case 'movie': return osxIco('movie');
    case 'image': return osxIco('image');
    case 'zip': return osxIco('zip');
    default: return ic('#FFFFFF', '#D8DDE6',
      '<path d="M30 16h30l12 12v56H30z" fill="#FCFDFF" stroke="#B4BECC" stroke-width="1.3"/>' +
      '<path d="M60 16v12h12" fill="#E4EAF4" stroke="#B4BECC" stroke-width="1.3"/>' +
      '<path d="M40 40h24M40 48h24M40 56h16" stroke="#B8C2D0" stroke-width="2" stroke-linecap="round"/>');
  }
}

function renderFiles() {
  $('#files-side').innerHTML = NAVS.map(function (x) {
    if (x.g) return '<div class="grp">' + x.g + '</div>';
    var ic = x.i === 'grid' ? UI.grid : (x.i === 'disk' ? IC.disk() : (x.i === 'saves' ? IC.saves() : UI.folder));
    var tag = x.tag ? '<span class="tag" style="background:' + x.c + '"></span>' : '';
    return '<div class="nv' + (x.on ? ' on' : '') + '">' + tag +
      '<span style="width:14px;height:14px;display:flex;align-items:center;justify-content:center;color:' +
      (x.on ? '#fff' : x.c) + '">' + (x.i === 'grid' ? UI.grid : (x.i === 'disk' ? IC.disk() : (x.i === 'saves' ? IC.saves() : UI.folder))) + '</span>' +
      esc(x.n) + '</div>';
  }).join('');

  $('#files-grid').innerHTML = FILES.map(function (f, i) {
    return '<div class="fi' + (i === 0 ? ' sel' : '') + '" data-fi="' + i + '">' +
      '<div class="ic">' + fileIcon(f.t, f.ic) + '</div>' +
      '<span class="lb">' + esc(f.n) + '</span></div>';
  }).join('');
  $('#files-count').textContent = FILES.length + ' 个项目';

  $$('#files-grid .fi').forEach(function (e) {
    on(e, 'click', function (ev) {
      ev.stopPropagation();
      $$('#files-grid .fi').forEach(function (x) { x.classList.remove('sel'); });
      e.classList.add('sel');
      var f = FILES[+e.getAttribute('data-fi')];
      $('#files-path').textContent = f.n;
    });
    on(e, 'dblclick', function (ev) {
      var f = FILES[+e.getAttribute('data-fi')];
      if (f.t === 'folder') { toast('打开目录 ' + f.n + '（演示为同一视图）'); }
      else if (f.n === 'Player.prog') openWin('player');
      else if (f.n === 'kernel.prog') openWin('term');
      else if (f.t === 'zip') openCtx(ev, e);
      else toast('无法打开 ' + f.n + '：未注册的处理程序。请用 PkgMgr 安装。');
    });
    on(e, 'contextmenu', function (ev) { ev.preventDefault(); openCtx(ev, e); });
  });
}

/* 右键：顶部 5 图标 + 上下文动作（手稿 2.3） */
var CTX_ICONS = [
  { i: 'cut', t: '剪切', on: 1 }, { i: 'bypass', t: 'Bypass', on: 1 },
  { i: 'copy', t: '拷贝', on: 1 }, { i: 'pen', t: '重命名', on: 1 },
  { i: 'trash', t: '删除', on: 1 }
];
function openCtx(ev, node) {
  var c = $('#ctx');
  c.innerHTML = '<div class="ctx-icons">' + CTX_ICONS.map(function (x) {
    return '<button' + (x.on ? '' : ' class="dis"') + '>' + UI[x.i] + '</button>';
  }).join('') + '</div>' +
    '<div class="mi">打开</div><div class="mi">在终端中打开</div>' +
    '<div class="msep"></div>' +
    (node && /tar\.gz$/.test(node.textContent || '') ?
      '<div class="mi">Install</div><div class="mi">Extract</div><div class="mi">Open as…</div><div class="mi">Send to…</div>' :
      '<div class="mi">压缩</div><div class="mi">Send to…</div><div class="mi">显示简介</div>') +
    '<div class="msep"></div><div class="mi">复制为路径</div>';
  var x = Math.min(ev.clientX, window.innerWidth - 220), y = Math.min(ev.clientY, window.innerHeight - 240);
  c.style.left = x + 'px'; c.style.top = y + 'px';
  c.classList.add('open');
  $$('#ctx .mi').forEach(function (m) {
    on(m, 'click', function () { c.classList.remove('open'); toast(m.textContent); });
  });
  $$('#ctx .ctx-icons button').forEach(function (b) {
    on(b, 'click', function () { c.classList.remove('open'); toast(b.textContent || '操作'); });
  });
}
on(document, 'click', function () { var c = $('#ctx'); if (c) c.classList.remove('open'); });
on(document, 'contextmenu', function (e) {
  if (!e.target.closest('#files-grid')) { e.preventDefault(); }
});

/* ============================ Player ============================ */
var TRACKS = [
  { t: 'Speak to Me', d: 90 }, { t: 'Breathe', d: 163 }, { t: 'On the Run', d: 216 },
  { t: 'Time', d: 413 }, { t: 'The Great Gig in the Sky', d: 276 },
  { t: 'Money', d: 383 }, { t: 'Us and Them', d: 462 },
  { t: 'Any Colour You Like', d: 205 }, { t: 'Brain Damage', d: 228 }, { t: 'Eclipse', d: 125 }
];
var plIdx = 5, plPlaying = false, plCur = 134, plTimer = 0;

function fmt(s) { var m = Math.floor(s / 60), x = Math.floor(s % 60); return m + ':' + (x < 10 ? '0' : '') + x; }

function renderPlayer() {
  $('#pl-list').innerHTML = '<div class="h">The Dark Side of the Moon</div>' +
    TRACKS.map(function (t, i) {
      return '<div class="pl-row' + (i === plIdx ? ' on' : '') + '" data-tr="' + i + '">' +
        '<span class="n">' + (i + 1) + '</span><div><b>' + esc(t.t) + '</b><small>Pink Floyd</small></div></div>';
    }).join('');
  $$('#pl-list .pl-row').forEach(function (r) {
    on(r, 'click', function () { plIdx = +r.getAttribute('data-tr'); plCur = 0; renderPlayer(); renderNcNow(); });
  });
  $('#pl-title').textContent = TRACKS[plIdx].t;
  $('#pl-dur').textContent = fmt(TRACKS[plIdx].d);
  updPl();
}
function updPl() {
  var d = TRACKS[plIdx].d, p = Math.min(100, plCur / d * 100);
  $('#pl-cur').textContent = fmt(plCur);
  var tr = $('#pl-track'); if (tr) { $('i', tr).style.width = p + '%'; $('b', tr).style.left = p + '%'; }
  var nc = $('#nc-cur'); if (nc) nc.textContent = fmt(plCur);
}
function plToggle() {
  plPlaying = !plPlaying;
  $('#pl-record').classList.toggle('play', plPlaying);
  $('.arm').classList.toggle('playing', plPlaying);
  $$('[data-pl="play"]').forEach(function (b) {
    b.innerHTML = '<svg viewBox="0 0 24 24" width="' + (b.classList.contains('main') ? 16 : 12) + '" height="' +
      (b.classList.contains('main') ? 16 : 12) + '"><path d="M8 5h3v14H8zM13 5h3v14h-3z" fill="currentColor"/></svg>';
  });
  clearInterval(plTimer);
  if (plPlaying) plTimer = setInterval(function () {
    plCur += 1;
    if (plCur >= TRACKS[plIdx].d) { plIdx = (plIdx + 1) % TRACKS.length; plCur = 0; renderPlayer(); }
    else updPl();
  }, 1000);
}
function plNext(d) {
  plIdx = (plIdx + d + TRACKS.length) % TRACKS.length; plCur = 0; renderPlayer();
  clearInterval(plTimer);
  if (plPlaying) {
    plTimer = setInterval(function () {
      plCur += 1;
      if (plCur >= TRACKS[plIdx].d) { plIdx = (plIdx + 1) % TRACKS.length; plCur = 0; renderPlayer(); }
      else updPl();
    }, 1000);
  }
}

function renderNcNow() {
  var el = $('#nc-now-title');
  if (el) el.textContent = TRACKS[plIdx].t;
}

/* ============================ Preference ============================ */
var PREF_NAV = [
  { g: '系统', rows: [
    { n: '通用', c: '#8E8E93', k: 'general' },
    { n: '外观', c: '#1D1D1F', k: 'look' },
    { n: '桌面与壁纸', c: '#3D8FE0', k: 'wall' },
    { n: '存储', c: '#5E6AD2', k: 'disk' } ] },
  { g: '硬件', rows: [
    { n: '显示器', c: '#34C759', k: 'disp' },
    { n: '声音', c: '#FF3B30', k: 'sound' } ] },
  { g: '账户', rows: [
    { n: '用户与群组', c: '#FF9500', k: 'user' },
    { n: '网络', c: '#0A84FF', k: 'net' } ] }
];
var prefPane = 'disk';

function renderPrefs() {
  var cur = PREF_NAV.reduce(function (a, g) { return a.concat(g.rows); }, [])
    .filter(function (r) { return r.k === prefPane; })[0];
  $('#pref-crumb').innerHTML = '<b>' + (cur ? cur.n : '存储') + '</b>';
  $('#pref-side').innerHTML = PREF_NAV.map(function (g) {
    return '<div class="grp">' + g.g + '</div>' + g.rows.map(function (r) {
      return '<div class="row' + (r.k === prefPane ? ' on' : '') + '" data-pane="' + r.k + '">' +
        '<span class="d" style="background:' + r.c + '">' + r.n.charAt(0) + '</span>' + r.n + '</div>';
    }).join('');
  }).join('');
  $$('#pref-side .row').forEach(function (r) {
    on(r, 'click', function () { prefPane = r.getAttribute('data-pane'); renderPrefs(); });
  });
  renderPrefBody();
}

function renderPrefBody() {
  var b = $('#pref-body');
  if (prefPane === 'disk') {
    b.innerHTML =
      '<h3>存储</h3><p class="sub">NVMe 0 与 SATA 1 的真实容量由 ACPI / AHCI 上报，YAFS 统计分类占用。</p>' +
      '<div class="disk-card"><div class="h"><b>NVMe 0 · 512 GB</b><span>YAFS · 已用 356 GB</span></div>' +
        '<div class="bar-col">' +
          '<div class="c"><div class="b" style="height:78%"></div><span>Programs 148 GB</span></div>' +
          '<div class="c"><div class="b" style="height:34%"></div><span>Downloads 64 GB</span></div>' +
          '<div class="c"><div class="b" style="height:74%"></div><span>Files 144 GB</span></div>' +
        '</div>' +
        '<div class="cat-bar"><i style="width:41%;background:#2E86D6"></i><i style="width:18%;background:#54A6E8"></i><i style="width:41%;background:#8FC4F2"></i></div>' +
        '<div class="cat-legend"><span><i style="background:#2E86D6"></i>Programs 148 GB</span>' +
        '<span><i style="background:#54A6E8"></i>Downloads 64 GB</span>' +
        '<span><i style="background:#8FC4F2"></i>Files 144 GB</span></div>' +
      '</div>' +
      '<div class="disk-card"><div class="h"><b>SATA 1 · 128 GB</b><span>备份 · 剩余 71 GB</span></div>' +
        '<div class="cat-bar"><i style="width:56%;background:#34C759"></i><i style="width:44%;background:#A8DDB4"></i></div>' +
        '<div class="cat-legend"><span><i style="background:#34C759"></i>Dota OS 0.71 GB</span>' +
        '<span><i style="background:#A8DDB4"></i>Drive 0 71 GB</span></div>' +
      '</div>' +
      '<div class="tog-row"><span>动态壁纸（.mp4）</span><span class="tog on" data-tog="dyn"></span></div>' +
      '<div class="tog-row" style="border:0"><span>自动清理旧快照（Saves）</span><span class="tog" data-tog="snap"></span></div>';
  } else if (prefPane === 'wall') {
    b.innerHTML = '<h3>桌面与壁纸</h3><p class="sub">六套柔和配色，外壳、登录界面与预览共用同一张表（UA_WALLPAPER_TABLE）。</p>' +
      '<div class="wp-grid">' + WALLS.map(function (w, i) {
        return '<div class="wp' + (i === wallIdx ? ' on' : '') + '" data-wp="' + i + '" ' +
          'style="background:linear-gradient(160deg,' + w.a + ',' + w.b + ')"><span>' + w.n + '</span></div>';
      }).join('') + '</div>' +
      '<div style="margin-top:12px" class="tog-row"><span>根据环境光调整图标阴影</span><span class="tog" data-tog="amb"></span></div>' +
      '<p class="sub" style="margin-top:8px">环境光照图标阴影需要 UVC 摄像头采集，属 Phase 4。</p>';
    $$('#pref-body .wp').forEach(function (e) {
      on(e, 'click', function () { setWall(+e.getAttribute('data-wp')); renderPrefBody(); toast('壁纸：' + WALLS[wallIdx].n); });
    });
  } else {
    var nm = (PREF_NAV.reduce(function (a, g) { return a.concat(g.rows); }, [])
      .filter(function (r) { return r.k === prefPane; })[0] || {}).n || '';
    b.innerHTML = '<h3>' + nm + '</h3><p class="sub">此面板在本演示中未实现。</p>' +
      '<div class="empty" style="height:180px;background:var(--fill4);border-radius:8px;display:flex">' +
      '<div>Phase 2 · 与真实驱动对接后交付</div>' +
      '<button class="btn" data-act="goto-disk">查看存储</button></div>';
    on($('[data-act="goto-disk"]'), 'click', function () { prefPane = 'disk'; renderPrefs(); });
  }
  $$('#pref-body .tog').forEach(function (t) {
    on(t, 'click', function () { t.classList.toggle('on'); });
  });
}

/* ============================ Stacks ============================ */
var STK_SCHED = [{ n: 'Write', v: '1.0.0' }, { n: 'Charts', v: '1.1.0' }, { n: 'Notes', v: '1.0.3' }];
var STK_DONE = [{ n: 'PkgMgr', v: '1.4.0' }, { n: 'Papers', v: '1.0.1' }, { n: 'Fonts', v: '1.0.0' }];
var stkPct = 67;

function renderStacks() {
  $('#stk-sched').innerHTML = STK_SCHED.map(function (s) {
    return '<div class="stk-row"><span class="ic">' + IC.pkgmgr() + '</span>' + s.n +
      '<span class="s">' + s.v + ' · 等待</span></div>';
  }).join('');
  $('#stk-done').innerHTML = STK_DONE.map(function (s) {
    return '<div class="stk-row"><span class="ic">' + IC.pkgmgr() + '</span>' + s.n +
      '<span class="s" style="color:var(--green)">' + s.v + ' · 完成</span></div>';
  }).join('');
  $('#stk-bar').style.width = stkPct + '%';
  $('#stk-pct').textContent = stkPct + '%';
}

function stkTick() {
  if (!$('#win-stacks').classList.contains('open')) return;
  stkPct += 1;
  if (stkPct > 100) {
    var done = STK_SCHED.shift();
    if (done) { STK_DONE.unshift(done); toast('Stacks：' + done.n + ' 安装完成'); }
    stkPct = 4;
    renderStacks();
    $('#stk-now').textContent = 'Now installing: ' + (STK_SCHED[0] ? STK_SCHED[0].n : '完成');
  } else {
    $('#stk-bar').style.width = stkPct + '%';
    $('#stk-pct').textContent = stkPct + '%';
  }
}
