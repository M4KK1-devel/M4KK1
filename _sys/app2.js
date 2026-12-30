/* ============================================================================
   M4KK1 桌面演示 —— 面板 / 锁屏 / 切换器 / 快捷键
   ========================================================================== */

/* ============================ 互斥关闭 ============================ */
function closeAll(keep) {
  ['#cc', '#nc', '#lp', '#cover', '#ov'].forEach(function (s) {
    if (s === keep) return;
    var e = $(s); if (e) e.classList.remove('open');
  });
  var m = $('#mb-menu'); if (m) m.classList.remove('open');
  $$('.mb-item').forEach(function (e) { e.classList.remove('open'); });
  var d = $('#dim'); if (d) d.classList.remove('on');
}
on(document, 'click', function (e) {
  if (e.target.closest('#menubar') || e.target.closest('#cc') || e.target.closest('#nc') ||
      e.target.closest('#ctx') || e.target.closest('.window') || e.target.closest('#lp') ||
      e.target.closest('#cover') || e.target.closest('#ov') || e.target.closest('#capsule') ||
      e.target.closest('#lock') || e.target.closest('#bypass')) return;
  closeAll();
  $$('#desktop .dsk').forEach(function (x) { x.classList.remove('sel'); });
});

/* ============================ 控制中心 ============================ */
var ccOn = { wifi: true, bt: true, shot: false, bypass: true };

function toggleCC(force) {
  var e = $('#cc');
  var want = force === undefined ? !e.classList.contains('open') : force;
  closeAll(want ? '#cc' : null);
  e.classList.toggle('open', want);
}

function initCC() {
  $$('#cc [data-cc]').forEach(function (t) {
    on(t, 'click', function () {
      var k = t.getAttribute('data-cc');
      if (k === 'shot') { toast('截图已保存到 Desktop/screenshot.png'); return; }
      if (k === 'bypass') { toggleBypass(true); return; }
      ccOn[k] = !ccOn[k];
      t.classList.toggle('on', ccOn[k]);
      if (k === 'wifi') $('#cc-wifi-s').textContent = ccOn.wifi ? 'Home-5G' : '已关闭';
      if (k === 'bt') $('#cc-bt-s').textContent = ccOn.bt ? '已打开' : '已关闭';
      $('#cc-net').textContent = ccOn.wifi ? 'Home-5G · 866 Mbps' : '未连接';
    });
  });

  [['#sl-br', '#cc-br-v'], ['#sl-vol', '#cc-vol-v']].forEach(function (pair) {
    var el = $(pair[0]), lab = $(pair[1]);
    function setFrom(clientX) {
      var r = el.getBoundingClientRect();
      var v = Math.max(0.04, Math.min(1, (clientX - r.left) / r.width));
      el.setAttribute('data-v', v);
      $('i', el).style.width = (v * 100) + '%';
      $('b', el).style.left = (v * 100) + '%';
      lab.textContent = Math.round(v * 100) + '%';
    }
    on(el, 'mousedown', function (e) {
      setFrom(e.clientX); e.preventDefault();
      var mv = function (ev) { setFrom(ev.clientX); };
      var up = function () { document.removeEventListener('mousemove', mv); document.removeEventListener('mouseup', up); };
      document.addEventListener('mousemove', mv); document.addEventListener('mouseup', up);
    });
  });
}

/* ============================ 通知中心 ============================ */
var NOTIFS = [
  { app: 'stacks', ic: 'stacks', b: 'Stacks', p: 'Demos 已安装 · 42.6 MB', s: '刚刚' },
  { app: 'autonomous', ic: 'autonomous', b: 'Autonomous', p: 'Task 2「Deploy build 221」完成，用时 2m 14s。', s: '3 分钟前' },
  { app: 'mail', ic: 'mail', b: 'Mail', p: 'M4KK1 项目组：Phase 1 验收清单已更新。', s: '18 分钟前' },
  { app: 'saves', ic: 'saves', b: 'Saves', p: '已创建增量快照 · 删除 6 bit · 移除 1 个程序。', s: '42 分钟前' },
  { app: 'bypass', ic: 'bypass', b: 'Bypass', p: 'm4kk1-1.0.0.iso → Drive 0，1.4 GB 已就绪。', s: '1 小时前' }
];

function renderNc() {
  $('#nc-list').innerHTML = NOTIFS.map(function (n) {
    return '<div class="nc-card"><span class="ic">' + IC[n.ic]() + '</span>' +
      '<div><b>' + n.b + '</b><p>' + n.p + '</p><small>' + n.s + '</small></div></div>';
  }).join('');
  var w = $('#wave');
  if (w) {
    var h = '';
    for (var i = 0; i < 26; i++) {
      h += '<i style="animation-delay:' + (i * 0.06).toFixed(2) + 's;height:' +
           (14 + Math.round(Math.random() * 60)) + '%"></i>';
    }
    w.innerHTML = h;
  }
}

function toggleNotif(force) {
  var e = $('#nc');
  var want = force === undefined ? !e.classList.contains('open') : force;
  closeAll(want ? '#nc' : null);
  e.classList.toggle('open', want);
}

/* ============================ Launchpad（7×4，两页） ============================ */
var LP_PAGE2 = [
  { n: 'Turing', ic: 'turing' }, { n: 'Turing Ahead', ic: 'turing_ahead' },
  { n: 'Turing Nightly', ic: 'turing_nightly' }, { n: 'Turing LTS', ic: 'turing_lts' },
  { n: 'OpenJDK', ic: 'java' }, { n: 'OpenJRE', ic: 'jre' },
  { n: 'Python', ic: 'py' }, { n: 'Node.js', ic: 'node' },
  { n: 'Go', ic: 'go' }, { n: 'Rust', ic: 'rust' },
  { n: 'Zig', ic: 'zig' }, { n: 'Swift', ic: 'swift' }, { n: 'CCF', ic: 'ccf' }
];
var lpPage = 0;

function lpItems() {
  return lpPage === 0
    ? APPS.map(function (a) { return { n: a.n, ic: a.ic, win: a.win }; })
    : LP_PAGE2;
}

function renderLp() {
  var items = lpItems();
  $('#lp-grid').innerHTML = items.map(function (a, i) {
    return '<div class="lp-app" data-lp="' + i + '"><span class="ic" style="width:62px;height:62px;display:block">' +
      IC[a.ic]() + '</span><span>' + a.n + '</span></div>';
  }).join('');
  $$('#lp-grid .lp-app').forEach(function (e) {
    on(e, 'click', function () {
      var a = lpItems()[+e.getAttribute('data-lp')];
      toggleLP(false);
      if (a.win) openWin(a.win);
      else toast(a.n + ' · Phase 2/3/5 交付，本演示未实现界面');
    });
  });
  $$('.lp-dots i').forEach(function (d, i) { d.classList.toggle('on', i === lpPage); });
}

function lpGo(d) {
  lpPage = (lpPage + d + 2) % 2;
  renderLp();
}

function toggleLP(force) {
  var e = $('#lp');
  var want = force === undefined ? !e.classList.contains('open') : force;
  closeAll(want ? '#lp' : null);
  if (want) { lpPage = 0; renderLp(); }
  e.classList.toggle('open', want);
}
on($('#lp'), 'wheel', function (e) {
  if (!e.ctrlKey) return;
  e.preventDefault();
  lpGo(e.deltaY > 0 ? 1 : -1);
}, { passive: false });
$$('.lp-dots i').forEach(function (d, i) {
  on(d, 'click', function () { lpPage = i; renderLp(); });
});

/* ============================ 锁屏 ============================ */
var LK_USERS = [
  { n: 'LYH', r: '管理员', c: '#3D8FE0', i: 'L' },
  { n: 'root', r: '系统', c: '#8E8E93', i: 'R' },
  { n: 'guest', r: '访客', c: '#34C759', i: 'G' }
];
var lkSel = 0, lkUnlocked = false;

function renderLockCards() {
  var h = '';
  for (var i = 0; i < 3; i++) {
    var u = LK_USERS[i], cls = (i - lkSel + 3) % 3;
    h += '<div class="lk-card c' + cls + '" data-lk="' + i + '">' +
      '<div class="av" style="background:linear-gradient(160deg,' + u.c + ',#1D2A3A)">' + u.i + '</div>' +
      '<div class="nm">' + u.n + '</div><div class="rl">' + u.r + '</div></div>';
  }
  $('#lk-cards').innerHTML = h;
  $$('#lk-cards .lk-card').forEach(function (c) {
    on(c, 'click', function () {
      lkSel = +c.getAttribute('data-lk'); renderLockCards();
    });
  });
}

function showLock() {
  closeAll();
  lkUnlocked = false;
  $('#lock').classList.add('open');
  $('#lock').classList.remove('unlocked');
  $('#lk-input').value = '';
  renderLockCards();
  updLockTime();
}

function unlockStep() {
  if (!$('#lock').classList.contains('open')) return;
  if (!lkUnlocked) {
    lkUnlocked = true;
    $('#lock').classList.add('unlocked');
    setTimeout(function () { var i = $('#lk-input'); if (i) i.focus(); }, 380);
    return;
  }
  var v = $('#lk-input').value;
  if (!v) {
    var w = $('.lk-wrap'); w.classList.add('lk-shake');
    setTimeout(function () { w.classList.remove('lk-shake'); }, 380);
    $('#lk-hint').textContent = '请输入密码（演示：任意字符即可）';
    return;
  }
  $('#lock').classList.remove('open', 'unlocked');
  lkUnlocked = false;
  toast('欢迎回来，' + LK_USERS[lkSel].n);
}

function updLockTime() {
  var d = new Date();
  var hh = String(d.getHours()).padStart(2, '0'), mm = String(d.getMinutes()).padStart(2, '0');
  var e1 = $('#lk-time'); if (e1) e1.textContent = hh + ':' + mm;
  var e2 = $('#lk-date');
  if (e2) e2.textContent = (d.getMonth() + 1) + '月' + d.getDate() + '日 ' + '周' + '日一二三四五六'[d.getDay()];
}

/* 滚轮切牌 */
on($('#lock'), 'wheel', function (e) {
  if (!lkUnlocked) { unlockStep(); return; }
  e.preventDefault();
  lkSel = (lkSel + (e.deltaY > 0 ? 1 : -1) + 3) % 3;
  renderLockCards();
}, { passive: false });

/* 上滑 / 点击解锁 */
var lkDrag = null;
on($('#lock'), 'mousedown', function (e) {
  if (e.target.closest('.lk-foot') || e.target.closest('.lk-card') || e.target.closest('input')) return;
  lkDrag = { y: e.clientY };
});
on($('#lock'), 'mouseup', function (e) {
  if (!lkDrag) return;
  var dy = lkDrag.y - e.clientY; lkDrag = null;
  if (e.target.closest('.lk-foot') || e.target.closest('.lk-card')) return;
  if (dy > 30 || !lkUnlocked) unlockStep();
});
on($('#lk-input'), 'keydown', function (e) { if (e.key === 'Enter') unlockStep(); });

/* ============================ Coverflow ============================ */
var CV_APPS = ['files', 'player', 'term', 'prefs', 'turing', 'autonomous', 'stacks', 'about'];
var cvIdx = 0;

function renderCover() {
  var st = $('#cv-stage');
  st.innerHTML = CV_APPS.map(function (id, i) {
    var a = APP[id], d = i - cvIdx;
    var x = d * 168, rot = d === 0 ? 0 : (d > 0 ? -58 : 58), z = -Math.abs(d) * 120;
    var op = Math.abs(d) > 3 ? 0 : 1 - Math.abs(d) * 0.18;
    return '<div class="cv-card' + (d === 0 ? ' act' : '') + '" data-cv="' + i + '" style="' +
      'transform:translateX(' + x + 'px) translateZ(' + z + 'px) rotateY(' + rot + 'deg) scale(' +
      (d === 0 ? 1 : 0.86) + ');opacity:' + op + '">' +
      '<span class="ic">' + IC[a.ic]() + '</span><b>' + a.n + '</b><small>' + (a.win ? '运行中' : '已安装') + '</small></div>';
  }).join('');
  $('#cv-lbl').innerHTML = '<b>' + APP[CV_APPS[cvIdx]].n + '</b> · 滚轮切换 · 点按打开 · Esc 退出';
  $$('#cv-stage .cv-card').forEach(function (c) {
    on(c, 'click', function () {
      var i = +c.getAttribute('data-cv');
      if (i !== cvIdx) { cvIdx = i; renderCover(); return; }
      toggleCover(false);
      var a = APP[CV_APPS[i]];
      if (a.win) openWin(a.win); else toast(a.n + ' · Phase 2 交付');
    });
  });
}
function toggleCover(force) {
  var e = $('#cover');
  var want = force === undefined ? !e.classList.contains('open') : force;
  closeAll(want ? '#cover' : null);
  if (want) { cvIdx = Math.max(0, CV_APPS.indexOf(curApp)); renderCover(); }
  e.classList.toggle('open', want);
}
on($('#cover'), 'wheel', function (e) {
  e.preventDefault();
  cvIdx = (cvIdx + (e.deltaY > 0 ? 1 : -1) + CV_APPS.length) % CV_APPS.length;
  renderCover();
}, { passive: false });

/* ============================ 虚拟桌面概览（两段式） ============================ */
var ovStage = 0;

function showOverview() {
  if (ovStage === 0) {
    ovStage = 1;
    renderOverview(1);
    closeAll('#ov');
    $('#ov').classList.add('open');
  } else if (ovStage === 1) {
    ovStage = 2; renderOverview(2);
  } else {
    ovStage = 0; $('#ov').classList.remove('open');
  }
}

function thumb(appId) {
  var a = APP[appId] || APP.files;
  return '<div class="ov-th"><div class="tb"><i></i><i></i><i></i></div>' +
    '<div class="bd"><span class="ic">' + IC[a.ic]() + '</span></div></div>';
}

function renderOverview(stage) {
  var g = $('#ov-grid'), h = '';
  if (stage === 1) {
    g.className = 'ov-grid one';
    $('#ov-h').innerHTML = '<b>Desktop ' + (deskIdx + 1) + '</b> · 当前桌面窗口平铺 · 再按一次 ⌃⌥Space 查看全部虚拟桌面';
    h = '<div class="ov-pane"><div class="lbl"><b>Desktop ' + (deskIdx + 1) + '</b><span>' +
        $$('.window.open').length + ' 个窗口</span></div><div class="ov-thumbs">';
    var open = $$('.window.open').map(function (w) { return w.getAttribute('data-app'); });
    if (!open.length) h += '<div class="ov-empty">桌面无窗口 · 按 ⌃⌥R 打开启动台</div>';
    open.forEach(function (id) { h += thumb(id); });
    h += '</div></div>';
  } else {
    g.className = 'ov-grid four';
    $('#ov-h').innerHTML = '<b>虚拟桌面 1–4</b> · Ctrl + 滚轮切换 · 再按一次 ⌃⌥Space 退出';
    for (var d = 0; d < 4; d++) {
      h += '<div class="ov-pane"><div class="lbl"><b>Desktop ' + (d + 1) + '</b><span>' +
        (d === deskIdx ? '当前' : '空闲') + '</span></div><div class="ov-thumbs">' +
        (d === deskIdx ? $$('.window.open').map(function (w) { return thumb(w.getAttribute('data-app')); }).join('') :
          (d === 1 ? thumb('player') + thumb('prefs') : (d === 2 ? thumb('term') : thumb('stacks')))) +
        '</div></div>';
    }
  }
  g.innerHTML = h;
  $$('#ov .ov-th').forEach(function (t) {
    on(t, 'click', function () { ovStage = 0; $('#ov').classList.remove('open'); });
  });
}

/* ============================ 应用切换胶囊 ============================ */
function runningApps() {
  return $$('.window.open').map(function (w) { return w.getAttribute('data-app'); });
}
function renderCapsule() {
  var c = $('#capsule'), ids = runningApps();
  c.classList.toggle('visible', ids.length > 0);
  c.innerHTML = ids.map(function (id) {
    var a = APP[id];
    return '<div class="cap-app' + (id === curApp ? ' on' : '') + '" data-cap="' + id + '">' +
      '<span class="ic" style="width:38px;height:38px;display:block">' + IC[a.ic]() + '</span>' +
      '<span>' + a.n + '</span></div>';
  }).join('');
  $$('#capsule .cap-app').forEach(function (e) {
    on(e, 'click', function () { var id = e.getAttribute('data-cap'); openWin(id); hideCapsule(); });
  });
}
var capTimer = 0;
function showCapsule() {
  $('#capsule').classList.add('open');
  renderCapsule();
  clearTimeout(capTimer);
  capTimer = setTimeout(hideCapsule, 2600);
}
function hideCapsule() { $('#capsule').classList.remove('open'); }
function capCycle() {
  var ids = runningApps();
  if (!ids.length) { toast('没有运行中的应用'); return; }
  var i = ids.indexOf(curApp);
  var next = ids[(i + 1) % ids.length];
  openWin(next, true);
  renderCapsule();
}

/* ============================ Bypass ============================ */
var bpTimer = 0, bpPct = 0;
function toggleBypass(force) {
  var e = $('#bypass');
  var want = force === undefined ? !e.classList.contains('open') : force;
  closeAll(want ? '#bypass' : null);
  e.classList.toggle('open', want);
  $('#capsule').style.visibility = want ? 'hidden' : '';
  if (want) {
    bpPct = 0; runBypass();
  } else {
    clearInterval(bpTimer);
  }
}
function runBypass() {
  clearInterval(bpTimer);
  bpTimer = setInterval(function () {
    bpPct += 3 + Math.random() * 5;
    if (bpPct >= 100) {
      bpPct = 100; clearInterval(bpTimer);
      $('#bp-spd').textContent = '已完成';
      toast('Bypass：1.4 GB 已写入 Drive 0（一步到位）');
    }
    var gb = (1.4 * bpPct / 100).toFixed(2);
    $('#bp-bar').style.width = bpPct + '%';
    $('#bp-pct').textContent = Math.floor(bpPct) + '% · ' + gb + ' GB / 1.4 GB';
    if (bpPct < 100) $('#bp-spd').textContent = (0.9 + Math.random() * 0.6).toFixed(1) + ' GB/s';
  }, 120);
}

/* ============================ 显示桌面 ============================ */
var deskHidden = false;
function showDeskToggle() {
  deskHidden = !deskHidden;
  $$('.window').forEach(function (w) {
    if (deskHidden) { w.dataset.prev = w.classList.contains('open') ? '1' : '0'; w.classList.remove('open'); }
    else if (w.dataset.prev === '1') w.classList.add('open');
  });
  toast(deskHidden ? '显示桌面' : '恢复窗口');
}

/* ============================ 时钟 / 电池 ============================ */
var MON = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];
function pad(n) { return n < 10 ? '0' + n : '' + n; }

function tickClock() {
  var d = new Date();
  $('#mb-time').textContent = pad(d.getHours()) + ':' + pad(d.getMinutes()) + ':' + pad(d.getSeconds()) +
    ', ' + MON[d.getMonth()] + ' ' + d.getDate();
  var ncT = $('#nc-time'); if (ncT) ncT.textContent = pad(d.getHours()) + ':' + pad(d.getMinutes());
  var ncD = $('#nc-date');
  if (ncD) ncD.textContent = (d.getMonth() + 1) + '月' + d.getDate() + '日 周' + '日一二三四五六'[d.getDay()];
  updLockTime();
}

/* ============================ 快捷键 ============================ */
var KEYS = { d: 0, l: 0, n: 0, r: 0, c: 0, z: 0, t: 0, b: 0, space: 0, tab: 0 };
on(document, 'keydown', function (e) {
  if (e.key === 'Escape') {
    if ($('#ctx').classList.contains('open')) { $('#ctx').classList.remove('open'); return; }
    if ($('#lock').classList.contains('open')) { if (lkUnlocked) { $('#lock').classList.remove('unlocked'); lkUnlocked = false; } return; }
    if ($('#cover').classList.contains('open')) { toggleCover(false); return; }
    if ($('#ov').classList.contains('open')) { ovStage = 0; $('#ov').classList.remove('open'); return; }
    if ($('#lp').classList.contains('open')) { toggleLP(false); return; }
    if ($('#cc').classList.contains('open') || $('#nc').classList.contains('open')) { closeAll(); return; }
    hideCapsule();
    return;
  }
  if (e.ctrlKey && e.altKey) {
    var k = e.key.toLowerCase();
    if (k === 'd') { e.preventDefault(); e.shiftKey ? toast('预览桌面：窗口临时透明') : showDeskToggle(); return; }
    if (k === 'l') { e.preventDefault(); showLock(); return; }
    if (k === 'n') { e.preventDefault(); toggleNotif(true); return; }
    if (k === 'r') { e.preventDefault(); toggleLP(true); return; }
    if (k === 'c') { e.preventDefault(); toggleCC(true); return; }
    if (k === 'z') { e.preventDefault(); toggleBypass(true); return; }
    if (k === 't') { e.preventDefault(); toggleCover(true); return; }
    if (k === 'b') { e.preventDefault(); setWall((wallIdx + 1) % 6); toast('壁纸：' + WALLS[wallIdx].n); return; }
    if (e.code === 'Space') { e.preventDefault(); showOverview(); return; }
    if (e.key === 'Tab') { e.preventDefault(); showCapsule(); capCycle(); return; }
  }
  if (e.key === '?' || e.key === '/') {
    toast('Sys+D 桌面 · Sys+L 锁屏 · Sys+N 通知 · Sys+R 启动台 · Sys+Space 概览 · Alt+Tab 切换');
  }
});

/* Ctrl + 滚轮切换虚拟桌面（手稿：Ctrl + 滚轮） */
var wheelLock = 0;
on(document, 'wheel', function (e) {
  if (!e.ctrlKey) return;
  var now = Date.now();
  if (now - wheelLock < 260) return;
  wheelLock = now;
  setDesk(deskIdx + (e.deltaY > 0 ? 1 : -1));
}, { passive: true });

/* ============================ 顶栏绑定 ============================ */
function initMenubar() {
  $$('.mb-item[data-menu]').forEach(function (e) {
    on(e, 'click', function (ev) {
      ev.stopPropagation();
      var k = e.getAttribute('data-menu');
      if (k === 'app') {
        var a = APP[curApp];
        if (a) $('.mb-app').textContent = a.n === 'About M4KK1' ? 'About' : a.n;
      }
      if ($('#mb-menu').classList.contains('open') && e.classList.contains('open')) { closeAll(); return; }
      openMenu(k, e);
    });
    on(e, 'mouseenter', function () {
      if ($('#mb-menu').classList.contains('open')) openMenu(e.getAttribute('data-menu'), e);
    });
  });
  $$('.mb-item[data-act]').forEach(function (e) {
    on(e, 'click', function (ev) {
      ev.stopPropagation();
      var a = e.getAttribute('data-act');
      if (a === 'cc-bat') cycleBat();
      if (a === 'cc') toggleCC(true);
      if (a === 'nc') toggleNotif(true);
    });
  });
}

/* ============================ 电池分级变色（手稿：白/绿/黄/红） ============================ */
var BAT = [
  { p: 84, c: '', t: '电池 84% · 正常' },
  { p: 61, c: 'charging', t: '电池 61% · 充电中' },
  { p: 14, c: 'low', t: '电池 14% · 低电量（≤20%）' },
  { p: 32, c: 'saver', t: '电池 32% · 低功耗模式' }
], batIdx = 0;
function cycleBat() {
  batIdx = (batIdx + 1) % BAT.length;
  var b = $('#mb-bat');
  b.className = 'mb-bat ' + BAT[batIdx].c;
  $('i', b).style.width = BAT[batIdx].p + '%';
  toast(BAT[batIdx].t);
}

/* ============================ 启动画面 ============================ */
function bootAgain() {
  var b = $('#boot');
  if (!b) return;
  b.style.display = '';
  b.classList.remove('done');
  setTimeout(function () {
    b.classList.add('done');
    setTimeout(function () { b.style.display = 'none'; }, 520);
  }, 1800);
}

/* ============================ 初始化 ============================ */
function injectUi(root) {
  $$('[data-i]', root).forEach(function (e) {
    var n = e.getAttribute('data-i');
    if (UI[n]) e.innerHTML = UI[n];
    else if (IC[n]) e.innerHTML = IC[n]();
  });
}

function init() {
  setWall(0);
  renderDesks();
  renderDesktop();
  renderFiles();
  renderPlayer();
  renderPrefs();
  renderStacks();
  renderLp();
  renderNc();
  renderLockCards();
  initCC();
  initMenubar();
  injectUi(document);

  tickClock(); setInterval(tickClock, 1000);
  setInterval(stkTick, 260);
  renderCapsule();

  openWin('files', true);
  $('.mb-app').textContent = 'Files';

  /* ?view=lp|lock|cc|nc|<app> —— 直接跳到某一屏，便于逐屏评审与截图 */
  var view = (location.search.match(/[?&]view=([\w-]+)/) || [])[1];
  if (view === 'lp') toggleLP(true);
  else if (view === 'lock') showLock();
  else if (view === 'cc') toggleCC(true);
  else if (view === 'nc') toggleNotif(true);
  else if (view && APP[view]) openWin(APP[view].win || view, true);

  $$('[data-pl]').forEach(function (b) {
    on(b, 'click', function (ev) {
      ev.stopPropagation();
      var k = b.getAttribute('data-pl');
      if (k === 'play') plToggle();
      if (k === 'prev') plNext(-1);
      if (k === 'next') plNext(1);
    });
  });
  $$('[data-close]').forEach(function (e) {
    on(e, 'click', function (ev) { ev.stopPropagation(); closeWin(e.getAttribute('data-close')); });
  });
  $$('[data-max]').forEach(function (e) {
    on(e, 'click', function () { toast('缩放：居中到工作区（客户端固定尺寸）'); });
  });
  $$('[data-min]').forEach(function (e) {
    on(e, 'click', function () { toast('最小化：Alt+Tab 胶囊可恢复'); });
  });

  var acts = {
    lock: function () { showLock(); },
    unlock: unlockStep,
    sleep: function () { showLock(); toast('休眠：屏幕已熄灭'); },
    restart: bootAgain,
    shutdown: function () { toast('关机（演示不真的关）'); },
    'bp-close': function () { toggleBypass(false); },
    'pl-toggle': plToggle,
    update: function () { toast('正在检查更新… 已是最新 1.0.0 build 221'); },
    more: function () { openWin('term'); }
  };
  $$('[data-act]').forEach(function (e) {
    var k = e.getAttribute('data-act');
    if (!acts[k]) return;
    on(e, 'click', function (ev) { ev.stopPropagation(); acts[k](); });
  });

  setTimeout(function () {
    var b = $('#boot');
    b.classList.add('done');
    setTimeout(function () { b.style.display = 'none'; }, 520);
  }, 1750);
}
on(window, 'load', init);
