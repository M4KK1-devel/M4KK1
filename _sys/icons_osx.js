/* ============================================================================
   OS X 10.9 拟物图标库（暂代 M4KK1 手稿线稿图标）
   ---------------------------------------------------------------------------
   来源：docs/zh_CN/design/m4kk1-osx-reference.html 的 IC9 图标集，
        按 10.9 Aqua 材质重绘：圆角方底座 + 顶部玻璃高光 + 1px 内描边 + 椭圆投影。
   IC9[k]() 返回 100×100 viewBox 的 <svg>，无外部资源。
   说明：这是「暂时代替」方案。手稿第 11 页的 16 个线稿仍完整保留在
         pic.js / PICLIB 中，加 ?line=1 可随时切回核对。
   ========================================================================== */
var _uido=0;
function GS(t,stops){
  var id='g'+(++_uido), tag=(t==='r'?'radialGradient':'linearGradient'), head;
  if(t==='r') head='<radialGradient id="'+id+'" cx=".36" cy=".22" r=".92">';
  else head='<linearGradient id="'+id+'" x1="0" y1="0" x2="'+(t==='h'?1:0)+'" y2="'+(t==='v'?1:0)+'">';
  return {d:head+stops.map(function(s){
    return '<stop offset="'+s[0]+'" stop-color="'+s[1]+'" stop-opacity="'+(s[2]==null?1:s[2])+'"/>';
  }).join('')+'</'+tag+'>', i:id};
}
/* 圆角方形底座 + 玻璃高光 + 描边 */
function plate(c1,c2,rx){
  rx=rx==null?21:rx;
  var b=GS('v',[[0,c1],[1,c2]]),
      gl=GS('v',[[0,'#ffffff',.62],[.5,'#ffffff',.16],[1,'#ffffff',0]]);
  return '<defs>'+b.d+gl.d+'</defs>'
   +'<rect x="2.6" y="2.6" width="94.8" height="94.8" rx="'+rx+'" fill="url(#'+b.i+')"'
   +' stroke="#000" stroke-opacity=".36" stroke-width="1.3"/>'
   +'<rect x="4" y="4" width="92" height="43" rx="'+(rx-2)+'" fill="url(#'+gl.i+')"/>';
}
/* 圆形底座（Safari / iTunes / App Store） */
function disc(c1,c2){
  var b=GS('v',[[0,c1],[1,c2]]),
      gl=GS('v',[[0,'#ffffff',.6],[1,'#ffffff',0]]);
  return '<defs>'+b.d+gl.d+'</defs>'
   +'<circle cx="50" cy="50" r="47.2" fill="url(#'+b.i+')" stroke="#000" stroke-opacity=".3" stroke-width="1.3"/>'
   +'<path d="M50 2.9 A47.1 47.1 0 0 1 97.1 50 Q50 64 2.9 50 A47.1 47.1 0 0 1 50 2.9 Z" fill="url(#'+gl.i+')"/>';
}
function svgi(defs,body){
  return '<svg viewBox="0 0 100 100" xmlns="http://www.w3.org/2000/svg">'+defs+body+'</svg>';
}
var IC9={};

/* Finder：浅蓝左脸 / 深蓝右脸 + 双眼 + 微笑 */
IC9.finder=function(){
  var cp='c'+(++_uido),
      l=GS('v',[[0,'#eaf7ff'],[1,'#b3d8f2']]),
      r=GS('v',[[0,'#4b8ed6'],[1,'#1b57a4']]),
      gl=GS('v',[[0,'#ffffff',.5],[1,'#ffffff',0]]);
  return svgi('<defs>'+l.d+r.d+gl.d+'<clipPath id="'+cp+'"><rect x="2.6" y="2.6" width="94.8" height="94.8" rx="21"/></clipPath></defs>',
    '<g clip-path="url(#'+cp+')">'
   +'<rect x="0" y="0" width="100" height="100" fill="url(#'+l.i+')"/>'
   +'<path d="M57 0 h43 v100 h-43 c0-23 -4-38 -4-50 s4-27 4-50 Z" fill="url(#'+r.i+')"/>'
   +'</g>'
   +'<rect x="4" y="4" width="92" height="42" rx="19" fill="url(#'+gl.i+')"/>'
   +'<ellipse cx="36" cy="47" rx="4.6" ry="8" fill="#2a5d9e"/>'
   +'<ellipse cx="66" cy="47" rx="4.6" ry="8" fill="#fff" fill-opacity=".95"/>'
   +'<path d="M27 65 Q38 79 50 66" fill="none" stroke="#2a5d9e" stroke-width="4.8" stroke-linecap="round"/>'
   +'<path d="M50 66 Q62 79 73 65" fill="none" stroke="#fff" stroke-opacity=".92" stroke-width="4.8" stroke-linecap="round"/>');
};

/* Launchpad：银色底座 + 深灰九宫格 */
IC9.launchpad=function(){
  var p=plate('#eef2f6','#98a2ad',21), s='';
  for(var i=0;i<3;i++)for(var j=0;j<3;j++)
    s+='<circle cx="'+(31+j*19)+'" cy="'+(31+i*19)+'" r="5.4" fill="#3c444e" fill-opacity=".86"/>';
  return svgi('', p+s);
};

/* Safari：金属外环 + 蓝色罗盘面 + 红白指针 */
IC9.safari=function(){
  var ring=GS('v',[[0,'#fdfefe'],[.34,'#e4e8ec'],[.62,'#bcc3ca'],[.86,'#9aa2ab'],[1,'#c8ced4']]),
      face=GS('r',[[0,'#6cc0ee'],[.55,'#1f74b0'],[1,'#0a4070']]),
      gl=GS('v',[[0,'#ffffff',.42],[1,'#ffffff',0]]), ticks='';
  for(var i=0;i<12;i++){
    var a=i*30*Math.PI/180, r1=34, r2=40.5;
    ticks+='<line x1="'+(50+Math.sin(a)*r1).toFixed(1)+'" y1="'+(50-Math.cos(a)*r1).toFixed(1)
      +'" x2="'+(50+Math.sin(a)*r2).toFixed(1)+'" y2="'+(50-Math.cos(a)*r2).toFixed(1)
      +'" stroke="#fff" stroke-opacity=".9" stroke-width="1.9" stroke-linecap="round"/>';
  }
  return svgi('<defs>'+ring.d+face.d+gl.d+'</defs>',
    '<circle cx="50" cy="50" r="47.2" fill="url(#'+ring.i+')" stroke="#000" stroke-opacity=".34" stroke-width="1.2"/>'
   +'<circle cx="50" cy="50" r="41.8" fill="url(#'+face.i+')" stroke="#082f52" stroke-opacity=".55" stroke-width="1"/>'
   +'<circle cx="50" cy="50" r="41.8" fill="url(#'+gl.i+')"/>'
   +ticks
   +'<path d="M50 50 L69.5 30.5 L57.5 50 Z" fill="#fbfcfd" stroke="#33628f" stroke-opacity=".4" stroke-width=".9"/>'
   +'<path d="M50 50 L28.5 71.5 L43.5 50 Z" fill="#e01b12" stroke="#8f1a14" stroke-opacity=".6" stroke-width="1"/>'
   +'<circle cx="50" cy="50" r="2.6" fill="#f2f5f8" stroke="#33628f" stroke-opacity=".45" stroke-width=".7"/>');
};

/* Mail：蓝底 + 白色信封 */
IC9.mail=function(){
  return svgi('', plate('#bfe0fb','#2c73bd',21)
   +'<rect x="17" y="29" width="66" height="43" rx="4" fill="#fbfdff" stroke="#a8c0d4" stroke-width="1"/>'
   +'<path d="M18 32 L50 57 L82 32" fill="none" stroke="#b9cfe2" stroke-width="2.2" stroke-linejoin="round"/>'
   +'<path d="M18 70 L40 50 M82 70 L60 50" stroke="#d6e4f0" stroke-width="1.6"/>');
};

/* 信息：绿底 + 白色气泡 */
IC9.messages=function(){
  return svgi('', plate('#a6e88f','#2c9c37',21)
   +'<path d="M24 26 h52 a11 11 0 0 1 11 11 v22 a11 11 0 0 1 -11 11 H44 L30 82 V70 H24 a11 11 0 0 1 -11 -11 V37 a11 11 0 0 1 11 -11 Z" fill="#fff" stroke="#cfe0d6" stroke-width="1"/>'
   +'<circle cx="36" cy="48" r="4" fill="#8fae9c"/><circle cx="50" cy="48" r="4" fill="#8fae9c"/><circle cx="64" cy="48" r="4" fill="#8fae9c"/>');
};

/* 地图：米色纸 + 水域/绿地/道路 + 红色定位针 */
IC9.maps=function(){
  var cp='c'+(++_uido);
  return svgi('<defs><clipPath id="'+cp+'"><rect x="2.6" y="2.6" width="94.8" height="94.8" rx="21"/></clipPath></defs>',
    plate('#f7edd6','#e2d1ac',21)
   +'<g clip-path="url(#'+cp+')">'
   +'<path d="M0 0 h42 v26 c-12 8 -28 6 -42 10 Z" fill="#a8d8e8"/>'
   +'<path d="M0 62 c16 -6 26 2 44 -6 v44 H0 Z" fill="#cfe3b2"/>'
   +'<path d="M66 0 h34 v42 c-12 4 -22 -6 -34 -2 Z" fill="#cfe3b2"/>'
   +'<path d="M0 50 C20 44 34 60 56 52 S84 38 100 44" fill="none" stroke="#fff" stroke-width="3.6"/>'
   +'<path d="M22 100 C26 78 46 74 50 52 S57 22 60 0" fill="none" stroke="#fff" stroke-width="2.6"/>'
   +'<path d="M62 26 a10.5 10.5 0 0 1 10.5 10.5 c0 8.5 -10.5 21 -10.5 21 s-10.5 -12.5 -10.5 -21 A10.5 10.5 0 0 1 62 26 Z" fill="#e8352e" stroke="#a81c17" stroke-width="1.2"/>'
   +'<circle cx="62" cy="36.5" r="4" fill="#fff"/></g>');
};

/* 照片：白框 + 八瓣彩色太阳花 */
IC9.photos=function(){
  var cols=['#e8352e','#f0803a','#f5c33a','#7fc243','#3fb8a8','#3f8ad8','#7f5fd0','#d34fa8'], petals='';
  for(var i=0;i<8;i++)
    petals+='<ellipse cx="50" cy="27" rx="9.5" ry="18.5" fill="'+cols[i]+'" opacity=".92" transform="rotate('+(i*45)+' 50 50)"/>';
  return svgi('', plate('#ffffff','#dee2e7',21)
   +'<rect x="7" y="7" width="86" height="86" rx="16" fill="#fbfcfd"/>'
   +'<path d="M7 76 h86 v14 a16 16 0 0 1 -16 16 H23 a16 16 0 0 1 -16 -16 Z" fill="#e6ebf0"/>'
   +petals
   +'<circle cx="50" cy="50" r="8.5" fill="#fff8d8" stroke="#e8d48a" stroke-width="1"/>');
};

/* 日历：白色翻页 + 红色顶栏 + 日期 */
IC9.calendar=function(){
  var cp='c'+(++_uido), red=GS('v',[[0,'#f05a4e'],[1,'#c31f18']]);
  return svgi('<defs>'+red.d+'<clipPath id="'+cp+'"><rect x="2.6" y="2.6" width="94.8" height="94.8" rx="21"/></clipPath></defs>',
    plate('#ffffff','#dfe2e6',21)
   +'<g clip-path="url(#'+cp+')"><rect x="0" y="0" width="100" height="31" fill="url(#'+red.i+')"/>'
   +'<rect x="0" y="0" width="100" height="11" fill="#fff" opacity=".2"/></g>'
   +'<text x="50" y="23" text-anchor="middle" font-family="Helvetica,Arial,sans-serif" font-size="12.5" font-weight="700" fill="#fff" letter-spacing="1">SEP</text>'
   +'<text x="50" y="77" text-anchor="middle" font-family="Helvetica,Arial,sans-serif" font-size="45" font-weight="300" fill="#3a3a3a">17</text>');
};

/* 通讯录：橙褐底 + 白色书页 + 蓝色头像 */
IC9.contacts=function(){
  var cp='c'+(++_uido);
  return svgi('<defs><clipPath id="'+cp+'"><rect x="2.6" y="2.6" width="94.8" height="94.8" rx="21"/></clipPath></defs>',
    plate('#f7d9a8','#ab7030',21)
   +'<g clip-path="url(#'+cp+')">'
   +'<rect x="24" y="10" width="58" height="80" rx="4" fill="#fdfbf4" stroke="#d8c9a8" stroke-width="1"/>'
   +'<rect x="16" y="10" width="11" height="80" fill="#8a5a2b" opacity=".9"/>'
   +'<circle cx="53" cy="42" r="12.5" fill="#7f9ab8"/>'
   +'<path d="M33 84 a20 20 0 0 1 40 0 Z" fill="#7f9ab8"/></g>');
};

/* 备忘录：黄纸横线 + 顶部装订条 */
IC9.notes=function(){
  return svgi('', plate('#cdb26a','#8a6d2f',21)
   +'<rect x="10" y="10" width="80" height="80" rx="4" fill="#fdf6d8"/>'
   +'<rect x="10" y="10" width="80" height="15" rx="4" fill="#f7e9ad"/>'
   +'<path d="M10 25 h80" stroke="#e2d193" stroke-width="1.2"/>'
   +'<g stroke="#e2d69c" stroke-width="1.7">'
   +'<path d="M19 38 h62 M19 50 h62 M19 62 h62 M19 74 h62 M19 86 h62"/></g>');
};

/* iTunes：蓝紫圆盘 + 白色音符 */
IC9.music=function(){
  var b=GS('r',[[0,'#a7bdf5'],[1,'#4257c4']]);
  return svgi('<defs>'+b.d+'</defs>',
    '<circle cx="50" cy="50" r="47.2" fill="url(#'+b.i+')" stroke="#000" stroke-opacity=".3" stroke-width="1.3"/>'
   +'<path d="M50 2.9 A47.1 47.1 0 0 1 97.1 50 Q50 64 2.9 50 A47.1 47.1 0 0 1 50 2.9 Z" fill="#fff" opacity=".26"/>'
   +'<path d="M64 24 L43 29 v31 a11.5 9.5 0 1 0 6.5 8.4 V39.5 L64 36 Z" fill="#fff"/>');
};

/* App Store：蓝圆盘 + 白色 A */
IC9.appstore=function(){
  var b=GS('r',[[0,'#93c8f4'],[1,'#1866b2']]);
  return svgi('<defs>'+b.d+'</defs>',
    '<circle cx="50" cy="50" r="47.2" fill="url(#'+b.i+')" stroke="#000" stroke-opacity=".3" stroke-width="1.3"/>'
   +'<path d="M50 2.9 A47.1 47.1 0 0 1 97.1 50 Q50 64 2.9 50 A47.1 47.1 0 0 1 50 2.9 Z" fill="#fff" opacity=".3"/>'
   +'<path d="M50 21 L34 60 h8.6 l3.4 -8 h8 l3.4 8 H66 Z M46.2 45.5 L50 35 l3.8 10.5 Z" fill="#fff"/>'
   +'<rect x="26" y="64" width="48" height="6.4" rx="3.2" fill="#fff" opacity=".92"/>');
};

/* 系统偏好设置：银色底座 + 深灰齿轮 */
IC9.prefs=function(){
  var p=plate('#f2f5f8','#8d96a0',21), s='';
  for(var i=0;i<8;i++)
    s+='<rect x="44.5" y="9" width="11" height="16" rx="2.5" fill="#7b838d" transform="rotate('+(i*45)+' 50 50)"/>';
  return svgi('', p+s
   +'<circle cx="50" cy="50" r="29" fill="#9ba4ae" stroke="#69717b" stroke-width="1.2"/>'
   +'<circle cx="50" cy="50" r="29" fill="none" stroke="#fff" stroke-opacity=".45" stroke-width="1"/>'
   +'<circle cx="50" cy="50" r="12.5" fill="#525a64"/>');
};

/* 终端：黑底窗口 + 交通灯 + 提示符 */
IC9.terminal=function(){
  return svgi('', plate('#5a5a5a','#141414',21)
   +'<rect x="6" y="6" width="88" height="15" rx="7" fill="#868686" opacity=".45"/>'
   +'<circle cx="14" cy="13.5" r="2.6" fill="#e8695e"/><circle cx="23" cy="13.5" r="2.6" fill="#e8b45e"/><circle cx="32" cy="13.5" r="2.6" fill="#6fc46a"/>'
   +'<text x="13" y="64" font-family="Menlo,Consolas,monospace" font-size="23" fill="#ededed">&gt;_</text>');
};

/* 废纸篓：金属网篓 */
IC9.trash=function(){
  var met=GS('v',[[0,'#f2f5f8'],[.5,'#c6cfd9'],[1,'#95a2af']]),
      bd=GS('v',[[0,'#e2e9f0'],[1,'#9caab8']]);
  return svgi('<defs>'+met.d+bd.d+'</defs>',
    '<path d="M26 26 h48 l-5 66 a4 4 0 0 1 -4 3 H35 a4 4 0 0 1 -4 -3 Z" fill="url(#'+bd.i+')" stroke="#6d7883" stroke-opacity=".75" stroke-width="1.2"/>'
   +'<g stroke="#7d8a96" stroke-opacity=".55" stroke-width="1.7">'
   +'<path d="M38 30 V93 M46 30 V93 M54 30 V93 M62 30 V93"/></g>'
   +'<rect x="20" y="16" width="60" height="9.5" rx="4.7" fill="url(#'+met.i+')" stroke="#6d7883" stroke-opacity=".75" stroke-width="1"/>'
   +'<rect x="42" y="10" width="16" height="6.5" rx="3.2" fill="url(#'+met.i+')" stroke="#6d7883" stroke-opacity=".75" stroke-width="1"/>');
};

/* ---------- 文件类型图标（10.9 拟物） ---------- */
IC9.folder=function(){
  var b=GS('v',[[0,'#a8d6f6'],[1,'#2c70b4']]), cp='c'+(++_uido),
      d='M8 27 a5 5 0 0 1 5 -6 h21 l8 8 h45 a5 5 0 0 1 5 5 v47 a5 5 0 0 1 -5 5 H13 a5 5 0 0 1 -5 -5 Z';
  return svgi('<defs>'+b.d+'<clipPath id="'+cp+'"><path d="'+d+'"/></clipPath></defs>',
    '<path d="'+d+'" fill="url(#'+b.i+')" stroke="#2f6a9e" stroke-opacity=".55" stroke-width="1.5"/>'
   +'<g clip-path="url(#'+cp+')"><rect x="8" y="10" width="84" height="24" fill="#fff" opacity=".26"/>'
   +'<path d="M8 21 h84" stroke="#fff" stroke-opacity=".45" stroke-width="1"/></g>');
};
IC9.doc=function(){
  var d='M25 8 h37 l17 17 v67 a4 4 0 0 1 -4 4 H25 a4 4 0 0 1 -4 -4 V12 a4 4 0 0 1 4 -4 Z';
  return svgi('',
    '<path d="'+d+'" fill="#fdfefe" stroke="#9aa3ac" stroke-width="1.5"/>'
   +'<path d="M62 8 l17 17 h-17 Z" fill="#e3e8ee" stroke="#9aa3ac" stroke-width="1.2"/>'
   +'<g stroke="#bcc4cc" stroke-width="2.6" stroke-linecap="round"><path d="M31 42 h44 M31 54 h44 M31 66 h44 M31 78 h28"/></g>');
};
IC9.rtf=function(){
  var d='M25 8 h37 l17 17 v67 a4 4 0 0 1 -4 4 H25 a4 4 0 0 1 -4 -4 V12 a4 4 0 0 1 4 -4 Z';
  return svgi('',
    '<path d="'+d+'" fill="#fdfefe" stroke="#9aa3ac" stroke-width="1.5"/>'
   +'<path d="M62 8 l17 17 h-17 Z" fill="#e3e8ee" stroke="#9aa3ac" stroke-width="1.2"/>'
   +'<g stroke-width="3" stroke-linecap="round"><path d="M31 42 h44" stroke="#5b8fd0"/><path d="M31 54 h44" stroke="#d05b5b"/>'
   +'<path d="M31 66 h44" stroke="#6bb06b"/><path d="M31 78 h26" stroke="#b0b0b0"/></g>');
};
IC9.image=function(){
  return svgi('', plate('#ffffff','#d9dee4',12)
   +'<rect x="10" y="12" width="80" height="76" rx="6" fill="#bfe6ff"/>'
   +'<circle cx="34" cy="34" r="9" fill="#fff3b0"/>'
   +'<path d="M10 76 L34 50 L52 70 L66 54 L90 80 v4 a4 4 0 0 1 -4 4 H14 a4 4 0 0 1 -4 -4 Z" fill="#6fae5a"/>'
   +'<rect x="10" y="12" width="80" height="76" rx="6" fill="none" stroke="#9aa3ac" stroke-width="1.4"/>');
};
IC9.sheet=function(){
  var cp='c'+(++_uido);
  return svgi('<defs><clipPath id="'+cp+'"><rect x="16" y="12" width="68" height="78" rx="5"/></clipPath></defs>',
    '<rect x="16" y="12" width="68" height="78" rx="5" fill="#fff" stroke="#7fa889" stroke-width="1.5"/>'
   +'<g clip-path="url(#'+cp+')"><rect x="16" y="12" width="68" height="16" fill="#3fa04e"/>'
   +'<g stroke="#9cbfab" stroke-width="1.1"><path d="M16 44 h68 M16 58 h68 M16 72 h68 M38 28 V90 M60 28 V90"/></g></g>');
};
IC9.disk=function(){
  var met=GS('v',[[0,'#fbfdff'],[.45,'#d7dee6'],[.8,'#a9b4c0'],[1,'#e8eef4']]);
  return svgi('<defs>'+met.d+'</defs>',
    '<circle cx="50" cy="50" r="41" fill="url(#'+met.i+')" stroke="#6d7885" stroke-opacity=".55" stroke-width="1.4"/>'
   +'<circle cx="50" cy="50" r="41" fill="none" stroke="#fff" stroke-opacity=".6" stroke-width="1"/>'
   +'<circle cx="50" cy="50" r="14" fill="#fff" fill-opacity=".55" stroke="#8d98a5" stroke-width="1"/>'
   +'<circle cx="50" cy="50" r="5" fill="#dfe6ee" stroke="#8d98a5" stroke-width="1"/>'
   +'<path d="M50 9 a41 41 0 0 1 29 12" fill="none" stroke="#fff" stroke-width="2.5" stroke-opacity=".85"/>');
};
IC9.script=function(){
  var cp='c'+(++_uido);
  return svgi('<defs><clipPath id="'+cp+'"><rect x="12" y="16" width="76" height="68" rx="6"/></clipPath></defs>',
    '<rect x="12" y="16" width="76" height="68" rx="6" fill="#1e2228" stroke="#5a6470" stroke-width="1.5"/>'
   +'<g clip-path="url(#'+cp+')"><rect x="12" y="16" width="76" height="13" fill="#4a535e"/>'
   +'<circle cx="21" cy="22.5" r="2.4" fill="#e8695e"/><circle cx="29" cy="22.5" r="2.4" fill="#e8b45e"/><circle cx="37" cy="22.5" r="2.4" fill="#6fc46a"/>'
   +'<text x="20" y="66" font-family="Menlo,Consolas,monospace" font-size="17" fill="#8fe8a8">&gt;_</text></g>');
};
IC9.keynote=function(){
  return svgi('', plate('#8ec2f0','#1f66ad',12)
   +'<rect x="18" y="22" width="64" height="44" rx="3" fill="#fff"/>'
   +'<g fill="#3f86d8"><rect x="26" y="46" width="9" height="14"/><rect x="40" y="38" width="9" height="22"/>'
   +'<rect x="54" y="42" width="9" height="18"/><rect x="68" y="32" width="9" height="28"/></g>'
   +'<path d="M46 66 h8 l3 12 h-14 Z" fill="#dfe8f2"/><rect x="34" y="78" width="32" height="4" rx="2" fill="#dfe8f2"/>');
};
IC9.log=function(){
  return svgi('',
    '<path d="M25 8 h37 l17 17 v67 a4 4 0 0 1 -4 4 H25 a4 4 0 0 1 -4 -4 V12 a4 4 0 0 1 4 -4 Z" fill="#fdfefe" stroke="#9aa3ac" stroke-width="1.5"/>'
   +'<path d="M62 8 l17 17 h-17 Z" fill="#e3e8ee" stroke="#9aa3ac" stroke-width="1.2"/>'
   +'<g stroke="#c8ced5" stroke-width="1.8"><path d="M30 40 h44 M30 48 h44 M30 56 h44 M30 64 h44 M30 72 h44 M30 80 h44"/></g>');
};
IC9.movie=function(){
  var cp='c'+(++_uido);
  return svgi('<defs><clipPath id="'+cp+'"><rect x="8" y="20" width="84" height="60" rx="4"/></clipPath></defs>',
    '<rect x="8" y="20" width="84" height="60" rx="4" fill="#7a58c0" stroke="#4a3080" stroke-width="1.5"/>'
   +'<g clip-path="url(#'+cp+')"><rect x="8" y="20" width="12" height="60" fill="#3a2a60"/>'
   +'<rect x="80" y="20" width="12" height="60" fill="#3a2a60"/>'
   +'<g fill="#cfc4e8"><rect x="10" y="26" width="8" height="7" rx="2"/><rect x="10" y="40" width="8" height="7" rx="2"/><rect x="10" y="54" width="8" height="7" rx="2"/><rect x="10" y="68" width="8" height="7" rx="2"/>'
   +'<rect x="82" y="26" width="8" height="7" rx="2"/><rect x="82" y="40" width="8" height="7" rx="2"/><rect x="82" y="54" width="8" height="7" rx="2"/><rect x="82" y="68" width="8" height="7" rx="2"/></g>'
   +'<path d="M42 40 l22 10 -22 10 Z" fill="#fff" opacity=".92"/></g>');
};
IC9.audio=function(){
  return svgi('', plate('#ffc4d2','#d02a55',12)
   +'<path d="M62 24 L40 29 v30 a11.5 9.5 0 1 0 6.5 8.4 V39 L62 36 Z" fill="#fff"/>');
};
IC9.zip=function(){
  return svgi('', plate('#e8d0a8','#a8823e',12)
   +'<rect x="14" y="26" width="72" height="58" rx="4" fill="#c9a872" stroke="#8a6a34" stroke-width="1.4"/>'
   +'<rect x="14" y="26" width="72" height="12" fill="#dcbe92"/>'
   +'<g stroke="#7a5a28" stroke-width="2"><path d="M46 26 v58 M54 26 v58"/></g>'
   +'<g fill="#f6ecd8"><rect x="46" y="34" width="8" height="5"/><rect x="46" y="44" width="8" height="5"/>'
   +'<rect x="46" y="54" width="8" height="5"/><rect x="46" y="64" width="8" height="5"/></g>');
};
IC9.hd=function(){
  var met=GS('v',[[0,'#fbfdff'],[.5,'#cfd8e2'],[1,'#93a0ae']]);
  return svgi('<defs>'+met.d+'</defs>',
    '<rect x="14" y="20" width="72" height="62" rx="7" fill="url(#'+met.i+')" stroke="#5f6b78" stroke-opacity=".8" stroke-width="1.5"/>'
   +'<rect x="22" y="30" width="56" height="34" rx="4" fill="#e8eef4" stroke="#9aa6b4" stroke-width="1.2"/>'
   +'<g stroke="#bcc7d3" stroke-width="1.4"><path d="M28 38 h44 M28 45 h44 M28 52 h44"/></g>'
   +'<circle cx="72" cy="72" r="3.4" fill="#6fc46a" stroke="#3f8a3c" stroke-width=".8"/>'
   +'<rect x="22" y="68" width="34" height="4" rx="2" fill="#aab6c2"/>');
};

/* 通用拟物底座（次要应用） */
function genIco(c1,c2,sym,circle){
  return svgi('', (circle?disc(c1,c2):plate(c1,c2,21)) + sym);
}

/* ---------- 系统偏好设置各面板图标（10.9：彩色拟物底座 + 白色符号） ---------- */
var PANE_ICONS={
 general:['#e2e8ee','#8b98a5','<rect x="23" y="35" width="54" height="30" rx="6" fill="none" stroke="#fff" stroke-width="3.4"/><circle cx="39" cy="50" r="7" fill="#fff"/><path d="M50 50 h14" stroke="#fff" stroke-width="3.4" stroke-linecap="round"/>'],
 desktop:['#bfe4f8','#2a6fa8','<rect x="18" y="24" width="64" height="42" rx="3" fill="#fff"/><rect x="32" y="68" width="36" height="6" rx="2" fill="#fff"/><path d="M40 74 h20 l5 8 h-30 Z" fill="#fff"/>'],
 dock:['#c9d2dc','#5a6470','<rect x="14" y="58" width="72" height="20" rx="8" fill="#fff"/><rect x="22" y="34" width="14" height="16" rx="3" fill="#fff"/><rect x="43" y="34" width="14" height="16" rx="3" fill="#fff" opacity=".8"/><rect x="64" y="34" width="14" height="16" rx="3" fill="#fff" opacity=".6"/>'],
 mission:['#d8dee5','#6b737d','<rect x="20" y="22" width="26" height="22" rx="2.5" fill="#fff"/><rect x="54" y="22" width="26" height="22" rx="2.5" fill="#fff" opacity=".78"/><rect x="20" y="52" width="26" height="22" rx="2.5" fill="#fff" opacity=".78"/><rect x="54" y="52" width="26" height="22" rx="2.5" fill="#fff" opacity=".58"/>'],
 lang:['#a9e2d4','#1a8a72','<circle cx="50" cy="50" r="27" fill="#fff"/><ellipse cx="50" cy="50" rx="12" ry="27" fill="none" stroke="#8fc0b2" stroke-width="2.6"/><path d="M24 50 h52" stroke="#8fc0b2" stroke-width="2.6"/>'],
 security:['#c3d2f0','#38558f','<rect x="28" y="44" width="44" height="34" rx="6" fill="#fff"/><path d="M37 44 v-9 a13 13 0 0 1 26 0 v9" fill="none" stroke="#fff" stroke-width="6"/><circle cx="50" cy="60" r="4.5" fill="#7f93b8"/>'],
 spotlight:['#e8eef4','#8b98a5','<circle cx="45" cy="43" r="17" fill="none" stroke="#fff" stroke-width="5"/><path d="M57 56 L74 73" stroke="#fff" stroke-width="6.5" stroke-linecap="round"/>'],
 notif:['#f5cf9a','#c07a26','<path d="M50 24 a15 15 0 0 1 15 15 v13 l5 8 H30 l5 -8 V39 a15 15 0 0 1 15 -15 Z" fill="#fff"/><circle cx="50" cy="72" r="5.5" fill="#fff"/>'],
 displays:['#bfe4f8','#2a6fa8','<rect x="16" y="26" width="68" height="42" rx="3" fill="#fff"/><path d="M38 76 h24 v6 h-24 Z" fill="#fff"/><rect x="30" y="70" width="40" height="6" fill="#fff"/>'],
 energy:['#ffd98f','#d99a10','<path d="M55 20 L33 55 h14 l-3 25 22 -34 h-14 Z" fill="#fff"/>'],
 keyboard:['#dfe6ec','#8b98a5','<rect x="14" y="36" width="72" height="32" rx="5" fill="#fff"/><g fill="#c3ccd6"><rect x="22" y="43" width="8" height="7" rx="1.5"/><rect x="33" y="43" width="8" height="7" rx="1.5"/><rect x="44" y="43" width="8" height="7" rx="1.5"/><rect x="55" y="43" width="8" height="7" rx="1.5"/><rect x="66" y="43" width="8" height="7" rx="1.5"/><rect x="29" y="54" width="42" height="7" rx="1.5"/></g>'],
 mouse:['#e8eef4','#8b98a5','<rect x="34" y="20" width="32" height="58" rx="16" fill="#fff"/><path d="M50 22 v20" stroke="#c3ccd6" stroke-width="2.4"/><path d="M38 44 h24" stroke="#c3ccd6" stroke-width="2.4"/>'],
 trackpad:['#e8eef4','#8b98a5','<rect x="18" y="28" width="64" height="44" rx="7" fill="#fff"/><rect x="26" y="36" width="48" height="28" rx="4" fill="none" stroke="#c3ccd6" stroke-width="2"/>'],
 sound:['#bfddf8','#2a6cb2','<path d="M28 40 h11 L57 25 v50 L39 60 H28 Z" fill="#fff"/><path d="M66 37 a20 20 0 0 1 0 26" fill="none" stroke="#fff" stroke-width="4.4"/><path d="M76 30 a30 30 0 0 1 0 40" fill="none" stroke="#fff" stroke-width="4" opacity=".7"/>'],
 users:['#f0d0a0','#8a5a2b','<circle cx="50" cy="38" r="13" fill="#fff"/><path d="M26 80 a24 24 0 0 1 48 0 Z" fill="#fff"/>'],
 datetime:['#c3d4ea','#3d6fa8','<circle cx="50" cy="50" r="26" fill="none" stroke="#fff" stroke-width="4.4"/><path d="M50 32 v20 l13 8" fill="none" stroke="#fff" stroke-width="4.4" stroke-linecap="round"/>'],
 sharing:['#bfe6c8','#2b8b4c','<circle cx="50" cy="50" r="25" fill="none" stroke="#fff" stroke-width="4.4"/><path d="M50 24 v52" stroke="#fff" stroke-width="3"/><path d="M30 36 a26 26 0 0 1 40 0" fill="none" stroke="#fff" stroke-width="3" opacity=".7"/>'],
 network:['#bfddf8','#2a6cb2','<circle cx="50" cy="50" r="25" fill="none" stroke="#fff" stroke-width="4.4"/><ellipse cx="50" cy="50" rx="10" ry="25" fill="none" stroke="#fff" stroke-width="3"/><path d="M26 50 h48" stroke="#fff" stroke-width="3"/>'],
 bt:['#c3d2f0','#38558f','<path d="M42 24 L60 40 L42 50 L60 60 L42 76 V24" fill="none" stroke="#fff" stroke-width="4.4" stroke-linejoin="round" stroke-linecap="round"/>'],
 appstore:['#8fc8f2','#1567a8','<path d="M50 22 L34 60 h8 l3 -6 h10 l3 6 h8 Z M46 48 L50 37 l4 11 Z" fill="#fff"/><rect x="28" y="66" width="44" height="6" rx="3" fill="#fff" opacity=".9"/>']
};
Object.keys(PANE_ICONS).forEach(function(k){
  IC9['p_'+k]=function(){
    var a=PANE_ICONS[k];
    return genIco(a[0],a[1],a[2]);
  };
});

IC9.podcasts=function(){
  return genIco('#d8b8f5','#6f3fb0',
    '<circle cx="50" cy="40" r="6" fill="#fff"/><path d="M32 40 a18 18 0 0 1 36 0" fill="none" stroke="#fff" stroke-width="3.2" stroke-linecap="round"/>'
   +'<path d="M24 40 a26 26 0 0 1 52 0" fill="none" stroke="#fff" stroke-width="3.2" stroke-linecap="round" opacity=".75"/>'
   +'<path d="M44 52 h12 l-2.5 30 a3.5 3.5 0 0 1 -7 0 Z" fill="#fff"/>',true);
};
IC9.facetime=function(){
  return genIco('#a8e8b0','#1c9440',
    '<rect x="22" y="34" width="40" height="32" rx="6" fill="#fff"/>'
   +'<path d="M64 44 L80 34 v32 L64 56 Z" fill="#fff"/>');
};
IC9.camera=function(){
  return genIco('#9aa3ad','#3c444e',
    '<rect x="16" y="30" width="68" height="42" rx="8" fill="#2a3038" stroke="#8f98a2" stroke-width="1.5"/>'
   +'<circle cx="50" cy="51" r="14" fill="#5b6672" stroke="#c6ced8" stroke-width="2"/>'
   +'<circle cx="50" cy="51" r="7" fill="#8d99a6"/><rect x="26" y="24" width="14" height="7" rx="2" fill="#2a3038"/>');
};
IC9.reminders=function(){
  return svgi('', plate('#ffffff','#dcdfe4',21)
   +'<g stroke="#f0b03a" stroke-width="3"><path d="M18 32 h64 M18 50 h64 M18 68 h64"/></g>'
   +'<g fill="#4a90d9"><circle cx="26" cy="32" r="4.5"/><circle cx="26" cy="50" r="4.5"/><circle cx="26" cy="68" r="4.5"/></g>'
   +'<path d="M20 32 h56" stroke="#c8ccd2" stroke-width="1"/>');
};
IC9.activity=function(){
  return genIco('#a8e8d8','#128a72',
    '<path d="M18 66 L32 52 L44 62 L58 34 L70 46 L84 28" fill="none" stroke="#fff" stroke-width="4" stroke-linejoin="round" stroke-linecap="round"/>'
   +'<circle cx="84" cy="28" r="5" fill="#fff"/>');
};
IC9.diskutil=function(){
  return genIco('#e4e9ee','#8b949e',
    '<path d="M28 34 h44 v10 a22 9 0 0 1 0 18 v10 H28 v-10 a22 9 0 0 1 0 -18 Z" fill="#b9c3cd" stroke="#6d7680" stroke-width="1.4"/>'
   +'<path d="M28 44 a22 9 0 0 0 44 0" fill="none" stroke="#6d7680" stroke-width="1.4"/>'
   +'<path d="M28 62 a22 9 0 0 0 44 0" fill="none" stroke="#6d7680" stroke-width="1.4"/>');
};
IC9.textedit=function(){
  return svgi('', plate('#ffffff','#dbdfe4',21)
   +'<rect x="20" y="12" width="60" height="76" rx="4" fill="#fff" stroke="#c6ccd4" stroke-width="1.2"/>'
   +'<g stroke="#b9c0c9" stroke-width="2.4" stroke-linecap="round">'
   +'<path d="M29 30 h42 M29 42 h42 M29 54 h42 M29 66 h26"/></g>');
};
IC9.preview=function(){
  return genIco('#bfe4f8','#2470ad',
    '<circle cx="46" cy="44" r="17" fill="none" stroke="#fff" stroke-width="4"/>'
   +'<path d="M58 57 L76 75" stroke="#fff" stroke-width="5.5" stroke-linecap="round"/>');
};
IC9.papers=function(){
  return genIco('#ffcaa0','#d4521f',
    '<path d="M26 20 h34 l14 14 v50 a4 4 0 0 1 -4 4 H26 a4 4 0 0 1 -4 -4 V24 a4 4 0 0 1 4 -4 Z" fill="#fff"/>'
   +'<path d="M60 20 l14 14 h-14 Z" fill="#dfe6ee"/>'
   +'<g stroke="#c2cbd6" stroke-width="2.4"><path d="M32 46 h36 M32 58 h36 M32 70 h26"/></g>');
};
IC9.timemachine=function(){
  return genIco('#a8e8c8','#1f8a58',
    '<circle cx="50" cy="50" r="24" fill="#fff"/>'
   +'<path d="M50 34 v17 l12 8" fill="none" stroke="#2a7a52" stroke-width="3.4" stroke-linecap="round"/>'
   +'<circle cx="50" cy="50" r="24" fill="none" stroke="#e6f6ee" stroke-width="3"/>',true);
};
IC9.calculator=function(){
  return svgi('', plate('#f2f4f7','#a8b0ba',21)
   +'<rect x="18" y="14" width="64" height="18" rx="3" fill="#3a424c"/>'
   +'<g fill="#5b6570">'
   +'<rect x="18" y="40" width="14" height="12" rx="2.5"/><rect x="36" y="40" width="14" height="12" rx="2.5"/><rect x="54" y="40" width="14" height="12" rx="2.5"/>'
   +'<rect x="18" y="58" width="14" height="12" rx="2.5"/><rect x="36" y="58" width="14" height="12" rx="2.5"/>'
   +'<rect x="18" y="76" width="14" height="12" rx="2.5"/>'
   +'</g><rect x="54" y="58" width="28" height="30" rx="3" fill="#f0803a"/>');
};
IC9.dictionary=function(){
  return svgi('', plate('#f6ead0','#b08c54',21)
   +'<rect x="20" y="16" width="60" height="70" rx="4" fill="#fffdf6" stroke="#cbb894" stroke-width="1.2"/>'
   +'<rect x="20" y="16" width="11" height="70" fill="#8a6a3a"/>'
   +'<text x="56" y="62" text-anchor="middle" font-family="Georgia,serif" font-size="26" fill="#5a4a2a">Aa</text>');
};
IC9.automator=function(){
  return genIco('#c3d8ee','#526f8f',
    '<circle cx="50" cy="34" r="11" fill="#fff"/><path d="M36 78 a14 16 0 0 1 28 0 Z" fill="#fff"/>'
   +'<rect x="30" y="58" width="40" height="7" rx="3.5" fill="#dfe8f2"/>');
};
IC9.imovie=function(){
  return genIco('#c4a8f2','#5f3aa8',
    '<path d="M18 22 L34 40 L50 22 L66 40 L82 22 v56 H18 Z" fill="#fff" opacity=".92"/>'
   +'<circle cx="50" cy="52" r="14" fill="#5f3aa8"/>'
   +'<path d="M46 45 l12 7 -12 7 Z" fill="#fff"/>');
};
/* ---------- M4KK1 补充：时钟 / 快传 ---------- */
IC9.clock = function () {
  return svgi('', plate('#fdfdfd', '#c9d0d8', 21)
   + '<circle cx="50" cy="50" r="33" fill="#fcfcfd" stroke="#98a1ab" stroke-width="2.2"/>'
   + '<circle cx="50" cy="50" r="33" fill="none" stroke="#fff" stroke-opacity=".9" stroke-width="1"/>'
   + '<g stroke="#9aa3ad" stroke-width="1.6" stroke-linecap="round">'
   + '<path d="M50 24 v4 M50 72 v4 M24 50 h4 M72 50 h4"/></g>'
   + '<path d="M50 28 v22 l15 10" fill="none" stroke="#2f3338" stroke-width="3.6" stroke-linecap="round" stroke-linejoin="round"/>'
   + '<circle cx="50" cy="50" r="3.2" fill="#d0342c"/>');
};
IC9.bypass = function () {
  return svgi('', plate('#7fe8b4', '#0f7a46', 21)
   + '<path d="M20 50 h38 M44 32 l18 18 -18 18" fill="none" stroke="#fff" stroke-width="7" stroke-linecap="round" stroke-linejoin="round"/>'
   + '<path d="M76 26 v48" stroke="#fff" stroke-width="7" stroke-linecap="round"/>');
};

/* ---------- M4KK1 补充：Xcode 风 Turing（锤子 + 扳手，10.9 拟物） ---------- */
IC9.turing = function (c1, c2, ink) {
  c1 = c1 || '#8fc4f0'; c2 = c2 || '#1f5f9e'; ink = ink || '#fdfefe';
  var cp = 'c' + (++_uido);
  return svgi('<defs><clipPath id="' + cp + '"><rect x="2.6" y="2.6" width="94.8" height="94.8" rx="21"/></clipPath></defs>',
    plate(c1, c2, 21)
   + '<g clip-path="url(#' + cp + ')" transform="translate(50,50) scale(.92) translate(-50,-50)">'
   + '<path d="M27 33 h27 l7 11 -7 11 H27 Z" fill="' + ink + '"/>'
   + '<rect x="26" y="30" width="9" height="28" rx="3" fill="' + ink + '" fill-opacity=".82"/>'
   + '<path d="M55 41 L79 71" stroke="' + ink + '" stroke-width="9" stroke-linecap="round"/>'
   + '<path d="M36 26 h10" stroke="' + ink + '" stroke-width="2.4" stroke-opacity=".6" stroke-linecap="round"/>'
   + '<path d="M70 22 a10 10 0 1 0 7 17 l-6 -6 -5 3 -3 -5 Z" fill="' + ink + '" fill-opacity=".9"/>'
   + '</g>');
};
IC9.turing_ahead   = function () { return IC9.turing('#8fd4ff', '#124a80', '#ffffff'); };
IC9.turing_nightly = function () { return IC9.turing('#c4a8f0', '#3a2064', '#ffffff'); };
IC9.turing_lts     = function () { return IC9.turing('#96f0e4', '#0d4a44', '#ffffff'); };

/* ---------- M4KK1 补充：关于本机（银色底座 + 深色系统标志） ---------- */
IC9.about = function () {
  return svgi('', plate('#f7f9fb', '#b6bfc9', 21)
   + '<g fill="#2f353b">'
   + '<path d="M28 16 h14 v66 h-14 Z"/><path d="M58 16 h14 v66 h-14 Z" fill-opacity=".72"/>'
   + '<path d="M44 16 h12 l-6 50 Z" fill-opacity=".88"/></g>'
   + '<rect x="28" y="86" width="44" height="3" rx="1.5" fill="#a3adb8"/>');
};
