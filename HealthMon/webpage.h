// The settings page: one HTML file (styles and script inside) that talks to the JSON API in portal.cpp.
#pragma once
#include <Arduino.h>
#include "version.h"

static const char PAGE_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="color-scheme" content="light dark">
<title>HealthMon</title>
<style>
:root{--bg:#f2f4f8;--card:#fff;--text:#101828;--muted:#667085;--line:#e4e7ec;--soft:#f7f8fa;--field:#fff;--accent:#2f6bff;--accent2:#1f54d6;--accentSoft:#e9efff;--ok:#12a150;--okSoft:#e3f6eb;--alarm:#d98200;--alarmSoft:#fff3dc;--down:#e5343d;--downSoft:#fde8e9;--idle:#8a94a6;--idleSoft:#eef0f4;--shadow:0 1px 2px rgba(16,24,40,.05),0 8px 24px rgba(16,24,40,.06);--r:16px}
@media (prefers-color-scheme:dark){:root{--bg:#0c111c;--card:#141b2a;--text:#e8ecf3;--muted:#8d98ac;--line:#243047;--soft:#19212f;--field:#0f1624;--accent:#5b8cff;--accent2:#7aa2ff;--accentSoft:#1b2a4a;--ok:#33c172;--okSoft:#12301f;--alarm:#f3a83b;--alarmSoft:#352710;--down:#ff6b6b;--downSoft:#3a1719;--idle:#6b7891;--idleSoft:#1b2335;--shadow:0 1px 2px rgba(0,0,0,.4)}}
*{box-sizing:border-box}html,body{margin:0}
body{font:15px/1.5 -apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,"Helvetica Neue",Arial,sans-serif;background:var(--bg);color:var(--text);-webkit-font-smoothing:antialiased}
[hidden]{display:none!important}
a{color:var(--accent)}
h1,h2,h3{margin:0;font-weight:650;letter-spacing:-.01em}h1{font-size:24px}h2{font-size:17px}h3{font-size:15px}
p{margin:0}b{font-weight:650}
.muted{color:var(--muted)}.small{font-size:13px}
.mono{font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;font-size:13px}
svg.i{width:20px;height:20px;fill:none;stroke:currentColor;stroke-width:2;stroke-linecap:round;stroke-linejoin:round;flex:none}
.card{background:var(--card);border:1px solid var(--line);border-radius:var(--r);box-shadow:var(--shadow);padding:22px}
.card+.card{margin-top:18px}
.head{display:flex;align-items:flex-start;justify-content:space-between;gap:12px;margin-bottom:16px}
.head p{margin-top:3px}
.grid{display:grid;gap:16px}.g2{grid-template-columns:repeat(2,minmax(0,1fr))}
@media(max-width:700px){.g2{grid-template-columns:1fr}}
.lbl{display:block;font-size:13px;font-weight:600;color:var(--muted);margin-bottom:6px}
.field{min-width:0}
input[type=text],input[type=password],input[type=number],select{width:100%;font:inherit;color:var(--text);background:var(--field);border:1px solid var(--line);border-radius:10px;padding:10px 12px;outline:none;transition:border-color .15s,box-shadow .15s}
input:focus,select:focus{border-color:var(--accent);box-shadow:0 0 0 3px var(--accentSoft)}
.hint{font-size:12.5px;color:var(--muted);margin-top:6px}
.btn{display:inline-flex;align-items:center;justify-content:center;gap:8px;font:inherit;font-weight:600;font-size:14px;line-height:1.2;border-radius:10px;padding:10px 16px;border:1px solid var(--line);background:var(--card);color:var(--text);cursor:pointer;transition:background .15s,border-color .15s;white-space:nowrap;text-decoration:none}
.btn:hover{background:var(--soft)}
.btn.primary{background:var(--accent);border-color:var(--accent);color:#fff}.btn.primary:hover{background:var(--accent2);border-color:var(--accent2)}
.btn.danger{color:var(--down)}.btn.danger:hover{background:var(--downSoft);border-color:var(--down)}
.btn.block{width:100%}.btn[disabled]{opacity:.6;cursor:default}
.btn svg.i{width:17px;height:17px}
.spin{width:15px;height:15px;border:2px solid currentColor;border-right-color:transparent;border-radius:50%;animation:spin .7s linear infinite;flex:none}
@keyframes spin{to{transform:rotate(360deg)}}
.actions{display:flex;flex-wrap:wrap;gap:10px;margin-top:20px}
.switch{position:relative;display:inline-block;width:42px;height:24px;flex:none}
.switch input{position:absolute;opacity:0;width:0;height:0}
.switch span{position:absolute;inset:0;background:var(--line);border-radius:99px;transition:.2s;cursor:pointer}
.switch span:before{content:"";position:absolute;width:18px;height:18px;left:3px;top:3px;background:#fff;border-radius:50%;box-shadow:0 1px 2px rgba(0,0,0,.25);transition:.2s}
.switch input:checked+span{background:var(--accent)}.switch input:checked+span:before{transform:translateX(18px)}
.switch input:focus-visible+span{box-shadow:0 0 0 3px var(--accentSoft)}
.trow{display:flex;align-items:center;justify-content:space-between;gap:16px}
.nowrap{white-space:nowrap}
.pill{display:inline-flex;align-items:center;gap:6px;font-size:12.5px;font-weight:650;padding:3px 10px;border-radius:99px;background:var(--idleSoft);color:var(--idle);white-space:nowrap}
.pill:before{content:"";width:7px;height:7px;border-radius:50%;background:currentColor}
.pill.ok{background:var(--okSoft);color:var(--ok)}.pill.alarm{background:var(--alarmSoft);color:var(--alarm)}.pill.down{background:var(--downSoft);color:var(--down)}
.layout{display:flex;min-height:100vh}
.side{width:250px;flex:none;background:var(--card);border-right:1px solid var(--line);display:flex;flex-direction:column;padding:20px 14px;position:sticky;top:0;height:100vh}
.brand{display:flex;align-items:center;gap:11px;padding:2px 8px 22px}
.brand b{display:block;font-size:16px;line-height:1.2}.brand small{display:block;color:var(--muted);font-size:12px}
.logo{width:36px;height:36px;flex:none;display:block}
nav a{display:flex;align-items:center;gap:12px;padding:10px 12px;margin-bottom:2px;border-radius:10px;color:var(--muted);text-decoration:none;font-weight:600;font-size:14.5px}
nav a:hover{background:var(--soft);color:var(--text)}
nav a.on{background:var(--accentSoft);color:var(--accent)}
.foot{margin-top:auto;padding:14px 8px 0;border-top:1px solid var(--line);display:flex;align-items:center;justify-content:space-between;font-size:12.5px;color:var(--muted)}
.link{background:none;border:0;color:var(--accent);font:inherit;font-weight:650;cursor:pointer;padding:4px}
.btypes{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:12px}@media(max-width:700px){.btypes{grid-template-columns:1fr}}
.btp{border:1px solid var(--line);border-radius:12px;padding:12px 14px}.btp b{display:block;margin-bottom:8px}
.btp .row{display:flex;gap:8px;align-items:center;font-size:13px;color:var(--muted)}.btp .row+.row{margin-top:6px}.btp .row span:first-child{width:30px}.btp input{width:80px;padding:7px 9px}
.ind{border:1px solid var(--line);border-radius:12px;padding:14px 16px}.ind+.ind{margin-top:12px}
.ihead{display:flex;align-items:center;gap:12px;flex-wrap:wrap;margin-bottom:12px}.ihead .sp{flex:1}.ihead b{font-size:15px}
.ck{display:inline-flex;align-items:center;gap:6px;font-size:14px;font-weight:600;cursor:pointer}.ck input{accent-color:var(--accent);width:16px;height:16px}
.ihead select{width:auto;padding:6px 10px}.btn.sm{padding:6px 11px;font-size:13px}
.mats{display:flex;gap:22px;flex-wrap:wrap}
.mx{display:grid;grid-template-columns:repeat(8,24px);gap:6px;padding:12px;background:#0d0d10;border-radius:12px;width:max-content;user-select:none;-webkit-user-select:none;touch-action:none}
.mx i{width:24px;height:24px;border-radius:50%;background:#3b1416;cursor:pointer}
.mx i.on{background:#ff3b30;box-shadow:0 0 9px rgba(255,59,48,.8)}
.mx i.rs{outline:1.5px dashed #8a8f99;outline-offset:2px}
.mt{margin-top:4px;font-size:12.5px;color:var(--muted)}
main{flex:1;min-width:0;padding:34px 38px 64px}
.wrap{max-width:980px}
.ph{margin-bottom:22px}.ph p{margin-top:4px}
@media(max-width:860px){
.layout{flex-direction:column}
.side{width:auto;height:auto;z-index:5;padding:12px 12px 0;border-right:0;border-bottom:1px solid var(--line)}
.brand{padding:0 4px 10px}
nav{display:flex;gap:4px;overflow-x:auto;scrollbar-width:none;margin:0 -12px;padding:0 12px 10px}
nav::-webkit-scrollbar{display:none}
nav a{flex:none;margin:0;padding:8px 12px;font-size:14px}
.foot{display:none}main{padding:22px 16px 56px}}
.banner{display:flex;gap:12px;align-items:flex-start;background:var(--alarmSoft);border:1px solid var(--line);border-radius:14px;padding:14px 16px;margin-bottom:20px;font-size:14px}
.banner>svg{color:var(--alarm);margin-top:1px}.banner .btn{margin-left:auto;padding:7px 12px;font-size:13px}
.hero{display:flex;align-items:center;gap:20px;flex-wrap:wrap}
.hero .ic{width:68px;height:68px;border-radius:20px;display:grid;place-items:center;flex:none;background:var(--idleSoft);color:var(--idle)}
.hero .ic svg{width:34px;height:34px;stroke-width:2.2}
.hero.ok .ic{background:var(--okSoft);color:var(--ok)}.hero.alarm .ic{background:var(--alarmSoft);color:var(--alarm)}.hero.down .ic{background:var(--downSoft);color:var(--down)}
.hero h2{font-size:22px}.hero .meta{margin-top:3px}
.hero .acts{margin-left:auto;display:flex;gap:10px;flex-wrap:wrap}
.stats{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:14px;margin-top:18px}
.stat{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:14px 16px;box-shadow:var(--shadow);min-width:0}
.stat .k{font-size:12.5px;color:var(--muted);font-weight:600}.stat .v{font-size:16px;font-weight:650;margin-top:3px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
@media(max-width:900px){.stats{grid-template-columns:repeat(2,minmax(0,1fr))}}
.list{border:1px solid var(--line);border-radius:12px;overflow:hidden}
.srow{display:flex;align-items:center;gap:10px;max-width:560px}.srow input[type=range]{flex:1;accent-color:var(--accent)}.srow input[type=number]{width:84px}
.cal{border:1px solid var(--accent);background:var(--accentSoft);border-radius:12px;padding:14px 16px;margin-top:12px;max-width:560px}
.cal .st{font-size:12px;font-weight:700;color:var(--accent);text-transform:uppercase;letter-spacing:.04em}
.chips{display:flex;gap:6px;flex-wrap:wrap;margin-top:10px;min-height:26px}
.chip{padding:3px 10px;border-radius:99px;background:var(--card);border:1px solid var(--line);font-size:12.5px;font-weight:650}
.knocks{display:grid;gap:7px;border:1px solid var(--line);border-radius:12px;padding:12px 14px}
.kn{display:grid;grid-template-columns:minmax(0,1fr) 210px;gap:12px;align-items:center;font-size:12.5px;color:var(--muted)}
.kb{position:relative;height:10px;border-radius:5px;background:var(--soft)}
.kb i{position:absolute;left:0;top:0;bottom:0;border-radius:5px;background:var(--idle)}.kb i.ok{background:var(--ok)}
.kb b{position:absolute;top:-4px;bottom:-4px;width:2px;margin-left:-1px;background:var(--accent)}
@media(max-width:700px){.kn{grid-template-columns:1fr}}
.item{display:flex;align-items:center;gap:14px;padding:13px 16px;border-top:1px solid var(--line)}
.item:first-child{border-top:0}
.item .m{flex:1;min-width:0}.item .t{font-weight:650}
.item .s{font-size:12.5px;color:var(--muted);overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.item .d{font-size:13px;color:var(--muted);text-align:right;max-width:42%;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
@media(max-width:600px){.item{flex-wrap:wrap}.item .d{max-width:none;text-align:left;width:100%}}
.list.wrap .d{white-space:normal;max-width:58%}
.empty{padding:30px 16px;text-align:center;color:var(--muted)}
.tblw{overflow-x:auto;border:1px solid var(--line);border-radius:12px}
.tbl{width:100%;border-collapse:collapse;font-size:14px}
.tbl th{text-align:left;font-size:12px;font-weight:650;color:var(--muted);padding:9px 14px;background:var(--soft);white-space:nowrap}
.tbl td{padding:10px 14px;border-top:1px solid var(--line);white-space:nowrap}
.tbl .num{text-align:right;font-variant-numeric:tabular-nums}
.tbl td.wrap{white-space:normal;overflow-wrap:anywhere;min-width:240px}
.tbl td.ok{color:var(--ok)}.tbl td.alarm{color:var(--alarm)}.tbl td.down{color:var(--down)}.tbl td.off{color:var(--muted)}
.dev{border:1px solid var(--line);border-radius:14px;padding:14px;background:var(--soft)}
.dev+.dev{margin-top:12px}
.dtop{display:flex;align-items:center;gap:12px;margin-bottom:12px}.dtop input{font-weight:650}
.dgrid{display:grid;grid-template-columns:minmax(0,1fr) 180px 140px;gap:12px}
@media(max-width:760px){.dgrid{grid-template-columns:1fr 1fr}.dgrid .url{grid-column:1/-1}}
.ib{width:40px;height:40px;flex:none;display:grid;place-items:center;border-radius:10px;border:1px solid var(--line);background:var(--card);color:var(--muted);cursor:pointer}
.ib:hover{color:var(--down);border-color:var(--down)}.ib svg.i{width:18px;height:18px}
.seg{display:inline-flex;flex-wrap:wrap;background:var(--soft);border:1px solid var(--line);border-radius:12px;padding:3px;gap:2px}
.seg button{font:inherit;font-size:14px;font-weight:600;border:0;background:none;color:var(--muted);padding:8px 14px;border-radius:9px;cursor:pointer}
.seg button.on{background:var(--card);color:var(--text);box-shadow:0 1px 3px rgba(16,24,40,.14)}
input[type=range]{width:100%;accent-color:var(--accent)}
.rrow{display:flex;align-items:center;gap:14px}.rrow output{min-width:26px;text-align:right;font-weight:650}
.kv{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:0 28px}
.kv div{display:flex;justify-content:space-between;gap:12px;padding:11px 0;border-bottom:1px solid var(--line);font-size:14px}
.kv span:first-child{color:var(--muted)}.kv span:last-child{font-weight:600;text-align:right;overflow-wrap:anywhere}
@media(max-width:700px){.kv{grid-template-columns:1fr}}
.nets{margin-top:12px;max-height:260px;overflow:auto}
.net{display:flex;align-items:center;gap:12px;width:100%;padding:10px 14px;border:0;border-top:1px solid var(--line);background:none;color:var(--text);font:inherit;text-align:left;cursor:pointer}
.net:first-child{border-top:0}.net:hover{background:var(--soft)}.net .nm{flex:1;font-weight:600;min-width:0;overflow:hidden;text-overflow:ellipsis}
.bars{display:inline-flex;align-items:flex-end;gap:2px;height:14px}.bars i{width:4px;background:var(--line);border-radius:1px}.bars i.on{background:var(--accent)}
.guide{display:grid;gap:12px}
.gi{display:flex;gap:12px;align-items:flex-start;font-size:13.5px}
.gk{flex:none;width:92px;text-align:center;font-size:12px;font-weight:700;background:var(--accentSoft);color:var(--accent);border-radius:8px;padding:5px 6px}
.auth{min-height:100vh;display:flex;flex-direction:column;align-items:center;justify-content:center;padding:28px 16px;gap:18px}
.abox{width:100%;max-width:440px}
.abrand{display:flex;flex-direction:column;align-items:center;text-align:center;gap:10px;margin-bottom:22px}
.abrand .logo{width:54px;height:54px}
.err{color:var(--down);font-size:13.5px;margin-top:10px}
.note{background:var(--accentSoft);color:var(--text);border-radius:10px;padding:10px 12px;font-size:13.5px;margin-bottom:16px}
.pw{position:relative}.pw input{padding-right:46px}
.pw button{position:absolute;right:4px;top:50%;transform:translateY(-50%);width:38px;height:36px;border:0;background:none;color:var(--muted);cursor:pointer;display:grid;place-items:center}
.pw button svg.i{width:18px;height:18px}
.bar{height:8px;background:var(--soft);border-radius:99px;overflow:hidden;border:1px solid var(--line);margin-top:12px}.bar i{display:block;height:100%;width:0;background:var(--accent);transition:width .2s}
#toast{position:fixed;left:50%;bottom:24px;transform:translate(-50%,16px);opacity:0;pointer-events:none;background:#101828;color:#fff;padding:12px 18px;border-radius:12px;font-size:14px;font-weight:600;box-shadow:0 10px 30px rgba(0,0,0,.25);transition:.25s;max-width:calc(100% - 32px);z-index:50}
#toast.show{opacity:1;transform:translate(-50%,0)}#toast.bad{background:var(--down)}
dialog{border:0;border-radius:18px;padding:0;background:var(--card);color:var(--text);box-shadow:0 24px 64px rgba(0,0,0,.3);width:min(440px,calc(100% - 32px))}
dialog::backdrop{background:rgba(10,15,30,.5)}
.dlg{padding:24px}.dlg p{margin-top:8px;color:var(--muted);font-size:14px}.dlg input{margin-top:14px}.dlg .actions{justify-content:flex-end}
#over{position:fixed;inset:0;background:var(--bg);display:flex;flex-direction:column;align-items:center;justify-content:center;gap:14px;z-index:60;text-align:center;padding:24px}
#over .spin{width:34px;height:34px;border-width:3px;color:var(--accent)}
#over.dim{background:rgba(8,12,20,.62);color:#fff;-webkit-backdrop-filter:blur(3px);backdrop-filter:blur(3px)}#over.dim .muted{color:#d5dbe6;max-width:440px}#over.dim .spin{color:#fff}
.item.ver{cursor:pointer}.item.ver input{margin:0;accent-color:var(--accent)}.item.ver.off{opacity:.55;cursor:default}
.item.ver .t{display:flex;align-items:center;gap:8px;flex-wrap:wrap}
.vsep{padding:8px 16px;font-size:12px;font-weight:650;color:var(--muted);background:var(--soft);border-top:1px solid var(--line)}.vsep:first-child{border-top:0}
</style>
</head>
<body>
<svg width="0" height="0" style="position:absolute">
<symbol id="i-status" viewBox="0 0 24 24"><path d="M3 12h4l2.5-7 5 14 2.5-7h4"/></symbol>
<symbol id="i-devices" viewBox="0 0 24 24"><rect x="3" y="4" width="18" height="7" rx="2"/><rect x="3" y="13" width="18" height="7" rx="2"/><path d="M7 7.5h.01M7 16.5h.01"/></symbol>
<symbol id="i-network" viewBox="0 0 24 24"><path d="M2.5 9a14 14 0 0 1 19 0M5.5 12.5a9.5 9.5 0 0 1 13 0M9 16a4.5 4.5 0 0 1 6 0M12 19.5h.01"/></symbol>
<symbol id="i-display" viewBox="0 0 24 24"><rect x="3" y="3" width="18" height="18" rx="3"/><path d="M8 8h.01M12 8h.01M16 8h.01M8 12h.01M12 12h.01M16 12h.01M8 16h.01M12 16h.01M16 16h.01"/></symbol>
<symbol id="i-updates" viewBox="0 0 24 24"><path d="M12 4v11M7 10l5 5 5-5M5 20h14"/></symbol>
<symbol id="i-access" viewBox="0 0 24 24"><rect x="5" y="11" width="14" height="9" rx="2"/><path d="M8 11V8a4 4 0 0 1 8 0v3"/></symbol>
<symbol id="i-system" viewBox="0 0 24 24"><circle cx="12" cy="12" r="3"/><path d="M12 2v3M12 19v3M4.9 4.9 7 7M17 17l2.1 2.1M2 12h3M19 12h3M4.9 19.1 7 17M17 7l2.1-2.1"/></symbol>
<symbol id="i-ok" viewBox="0 0 24 24"><path d="M5 12.5l4.5 4.5L19 7.5"/></symbol>
<symbol id="i-bell" viewBox="0 0 24 24"><path d="M6 16V11a6 6 0 0 1 12 0v5l1.5 2h-15zM10 20.5a2 2 0 0 0 4 0"/></symbol>
<symbol id="i-alert" viewBox="0 0 24 24"><path d="M12 3.5 2.5 20h19zM12 10v4.5M12 17.5h.01"/></symbol>
<symbol id="i-wait" viewBox="0 0 24 24"><circle cx="12" cy="12" r="8.5"/><path d="M12 7.5V12l3 2"/></symbol>
<symbol id="i-trash" viewBox="0 0 24 24"><path d="M4 7h16M9 7V4.5h6V7M6.5 7l1 13h9l1-13"/></symbol>
<symbol id="i-plus" viewBox="0 0 24 24"><path d="M12 5v14M5 12h14"/></symbol>
<symbol id="i-eye" viewBox="0 0 24 24"><path d="M2 12s3.5-7 10-7 10 7 10 7-3.5 7-10 7S2 12 2 12z"/><circle cx="12" cy="12" r="3"/></symbol>
<symbol id="i-hotspot" viewBox="0 0 24 24"><path d="M12 9v11M8.5 5.5a5 5 0 0 0 0 7M15.5 5.5a5 5 0 0 1 0 7M5.5 2.5a9.5 9.5 0 0 0 0 13M18.5 2.5a9.5 9.5 0 0 1 0 13"/></symbol>
<symbol id="i-logo" viewBox="0 0 40 40"><rect width="40" height="40" rx="11" fill="#2f6bff" stroke="none"/><g fill="#fff" stroke="none"><rect x="12" y="12" width="4" height="4" rx="1"/><rect x="24" y="12" width="4" height="4" rx="1"/><rect x="8" y="21" width="4" height="4" rx="1"/><rect x="28" y="21" width="4" height="4" rx="1"/><rect x="12" y="25" width="4" height="4" rx="1"/><rect x="16" y="26" width="8" height="4" rx="1"/><rect x="24" y="25" width="4" height="4" rx="1"/></g></symbol>
</svg>

<div id="auth" class="auth" hidden>
 <div class="abox">
  <div class="card">
   <div class="abrand"><svg class="logo"><use href="#i-logo"/></svg><div><h1 id="aTitle">Sign in</h1><p class="muted small" id="aSub">HealthMon</p></div></div>
   <form id="fLogin" autocomplete="on">
    <div class="note" id="firstNote" hidden>First access: this board has no password yet. Leave the field empty and sign in, then choose one.</div>
    <label class="lbl" for="lPass">Password</label>
    <div class="pw"><input type="password" id="lPass" autocomplete="current-password"><button type="button" data-eye title="Show"><svg class="i"><use href="#i-eye"/></svg></button></div>
    <div class="err" id="lErr"></div>
    <div class="actions"><button class="btn primary block" id="lBtn">Sign in</button></div>
   </form>
   <form id="fFirst" hidden>
    <div class="note">Choose a password for this board. You'll use it to sign in from now on. At least 6 characters.</div>
    <div class="grid">
     <div class="field"><label class="lbl" for="sNew">New password</label><div class="pw"><input type="password" id="sNew" autocomplete="new-password" minlength="6"><button type="button" data-eye title="Show"><svg class="i"><use href="#i-eye"/></svg></button></div></div>
     <div class="field"><label class="lbl" for="sAgain">Repeat it</label><input type="password" id="sAgain" autocomplete="new-password"></div>
    </div>
    <div class="err" id="sErr"></div>
    <div class="actions"><button class="btn primary block" id="sBtn">Save and continue</button></div>
   </form>
  </div>
 </div>
 <div class="abox">
  <div class="card">
   <div class="head"><div><h2>The RST button</h2><p class="muted small">Next to the USB socket. It restarts the board, so the board tells the presses apart when it starts again.</p></div></div>
   <div class="guide" id="guideA"></div>
  </div>
 </div>
 <div class="abox" id="tapBox" hidden>
  <div class="card">
   <div class="head"><div><h2>Tapping the box</h2><p class="muted small">Tap the case with a finger, about 3 or 4 taps a second. The display answers once you stop.</p></div></div>
   <div class="guide" id="tapA"></div>
  </div>
 </div>
</div>

<div id="app" class="layout" hidden>
 <aside class="side">
  <div class="brand"><svg class="logo"><use href="#i-logo"/></svg><div><b>HealthMon</b><small id="bTag"></small></div></div>
  <nav id="nav">
   <a href="#status" data-p="status"><svg class="i"><use href="#i-status"/></svg>Status</a>
   <a href="#devices" data-p="devices"><svg class="i"><use href="#i-devices"/></svg>Devices</a>
   <a href="#network" data-p="network"><svg class="i"><use href="#i-network"/></svg>Network</a>
   <a href="#display" data-p="display"><svg class="i"><use href="#i-display"/></svg>Display</a>
   <a href="#updates" data-p="updates"><svg class="i"><use href="#i-updates"/></svg>Updates</a>
   <a href="#access" data-p="access"><svg class="i"><use href="#i-access"/></svg>Access</a>
   <a href="#system" data-p="system"><svg class="i"><use href="#i-system"/></svg>System</a>
  </nav>
  <div class="foot"><span id="fFw"></span><button class="link" data-logout>Sign out</button></div>
 </aside>
 <main><div class="wrap">
  <div class="banner" id="hsBanner" hidden><svg class="i"><use href="#i-hotspot"/></svg><div><b>Setup hotspot is open.</b> <span id="hsText"></span></div><button class="btn" data-restart>Finish and restart</button></div>

  <section id="p-status">
   <div class="ph"><h1>Status</h1><p class="muted">What the display is showing, and each device's last answer.</p></div>
   <div class="card hero" id="hero"><div class="ic"><svg class="i"><use href="#i-wait"/></svg></div><div><h2 id="hTitle">Loading…</h2><p class="muted meta" id="hMeta"></p></div>
    <div class="acts"><button class="btn" id="bIp">Show IP on display</button><button class="btn" id="bErrs">Show errors on display</button><button class="btn" id="bQuiet" hidden></button><button class="btn primary" id="bCheck">Check now</button></div></div>
   <div class="stats">
    <div class="stat"><div class="k">Wi-Fi</div><div class="v" id="stWifi">—</div></div>
    <div class="stat"><div class="k">Address</div><div class="v" id="stIp">—</div></div>
    <div class="stat"><div class="k">Signal</div><div class="v" id="stSig">—</div></div>
    <div class="stat"><div class="k">Local time</div><div class="v" id="stTime">—</div></div>
   </div>
   <div class="card" style="margin-top:18px">
    <div class="head"><div><h2>Devices</h2><p class="muted small" id="devSum"></p></div><a class="btn" href="#devices">Edit</a></div>
    <div class="list" id="stList"></div>
   </div>
   <div class="card" style="margin-top:18px">
    <div class="head"><div><h2>Uptime</h2><p class="muted small">How much of the time each device answered (OK or alarm), from the board's own checks. Kept through restarts; times the board was off don't count.</p></div></div>
    <div class="tblw"><table class="tbl" id="upTbl"></table></div>
   </div>
   <div class="card" style="margin-top:18px">
    <div class="head"><div><h2>Log</h2><p class="muted small">The past 7 days, newest first: device failures, restarts, updates and errors.</p></div></div>
    <div class="tblw"><table class="tbl" id="evTbl"></table></div>
   </div>
  </section>

  <section id="p-devices" hidden>
   <div class="ph"><h1>Devices</h1><p class="muted">Up to 10 addresses. Switched-off devices are kept but not checked.</p></div>
   <div class="card">
    <div class="head"><div><h2>Monitored devices</h2><p class="muted small" id="devCount"></p></div><button class="btn" id="bAdd"><svg class="i"><use href="#i-plus"/></svg>Add device</button></div>
    <div id="devList"></div>
    <div class="actions"><button class="btn primary" id="bDevSave">Save devices</button></div>
   </div>
   <div class="card">
    <h2>How each check type is judged</h2>
    <div class="list wrap" style="margin-top:14px">
     <div class="item"><div class="m"><div class="t">OK/ALARM text</div><div class="s">For JOTA2 <span class="mono">/api/monitor</span></div></div><div class="d">200 OK = fine · ALARM, 503 or 404 = alarm</div></div>
     <div class="item"><div class="m"><div class="t">Web page</div><div class="s">Any site or health URL</div></div><div class="d">HTTP below 400 = fine · slower than the limit = alarm · 400 and up = down</div></div>
     <div class="item"><div class="m"><div class="t">JSON status</div><div class="s">Answers like <span class="mono">{"status":"ok"}</span></div></div><div class="d">ok = fine · degraded or 404 = alarm · anything else = down</div></div>
    </div>
    <p class="hint">No answer at all is always down. Times include the board's own HTTPS handshake, about 1 s.</p>
   </div>
  </section>

  <section id="p-network" hidden>
   <div class="ph"><h1>Network</h1><p class="muted">The Wi-Fi the board joins, and its own setup hotspot.</p></div>
   <div class="card">
    <div class="head"><div><h2>Wi-Fi</h2><p class="muted small" id="wNow"></p></div><button class="btn" id="bScan">Scan</button></div>
    <div class="list nets" id="nets" hidden></div>
    <div class="grid g2" style="margin-top:16px">
     <div class="field"><label class="lbl" for="wSsid">Network name</label><input type="text" id="wSsid" maxlength="32" autocomplete="off" spellcheck="false"></div>
     <div class="field"><label class="lbl" for="wPass">Password</label><div class="pw"><input type="password" id="wPass" maxlength="64" autocomplete="new-password"><button type="button" data-eye title="Show"><svg class="i"><use href="#i-eye"/></svg></button></div><p class="hint" id="wPassHint"></p></div>
    </div>
    <div class="actions"><button class="btn primary" id="bWifi">Save and join</button></div>
   </div>
   <div class="card">
    <div class="head"><div><h2>Setup hotspot</h2><p class="muted small">Opened by pressing RST twice, or by itself when there's no Wi-Fi. Its page is at <span class="mono">192.168.4.1</span>.</p></div></div>
    <div class="grid g2">
     <div class="field"><label class="lbl" for="aSsid">Hotspot name</label><input type="text" id="aSsid" maxlength="32" spellcheck="false"></div>
     <div class="field"><label class="lbl" for="aPass">Hotspot password</label><div class="pw"><input type="password" id="aPass" maxlength="63" autocomplete="new-password" placeholder="Leave empty to keep it"><button type="button" data-eye title="Show"><svg class="i"><use href="#i-eye"/></svg></button></div><p class="hint">8 to 63 characters. It's healthmon until you change it.</p></div>
    </div>
    <div class="actions"><button class="btn primary" id="bAp">Save hotspot</button></div>
   </div>
  </section>

  <section id="p-display" hidden>
   <div class="ph"><h1>Display</h1><p class="muted">How the 8×8 matrix looks, and how often devices are checked.</p></div>
   <div class="card">
    <div class="grid">
     <div class="field"><label class="lbl" for="dBright">Brightness</label><div class="rrow"><input type="range" id="dBright" min="0" max="15"><output id="dBrightV"></output></div></div>
     <div class="field"><span class="lbl">Image rotation</span><div class="seg" id="dRot"><button type="button" data-v="0">0°</button><button type="button" data-v="90">90° clockwise</button><button type="button" data-v="180">180°</button><button type="button" data-v="-90">90° counter-clockwise</button></div><p class="hint">Turns everything shown, measured from the image as built. Shows at once.</p></div>
     <div class="grid g2" style="max-width:560px">
      <div class="field"><label class="lbl" for="dEvery">Check every (seconds)</label><input type="number" id="dEvery" min="5" max="3600"></div>
      <div class="field"><label class="lbl" for="dRetries">Retries before an error</label><select id="dRetries"><option value="0">None: one failed check shows it</option><option value="1">1</option><option value="2">2</option><option value="3">3</option><option value="4">4</option><option value="5">5</option></select><p class="hint">A device that turns to alarm or offline is checked again, 3 s apart, before the display shows it.</p></div>
      <div class="field"><label class="lbl" for="dCheckLed">Top-right LED while checking</label><select id="dCheckLed"><option value="0">Off</option><option value="1">Lit</option><option value="2">Blink type 1</option><option value="3">Blink type 2</option><option value="4">Blink type 3</option></select></div>
     </div>
    </div>
    <div class="actions"><button class="btn primary" id="bDisp">Save display</button></div>
   </div>
   <div class="card">
    <div class="head"><div><h2>Status images</h2><p class="muted small">What the display shows for each result, and at start-up until the first checks are done. Click an LED to switch it, or drag across several. With <b>Blink</b> on, the display alternates between the ON and OFF images, at the speed of the chosen blink type. The images are edited as built (0°); the image rotation above turns them only on the display. Dashed LEDs also light by themselves: top-right while a check runs, bottom-right while errors are silenced.</p></div></div>
    <span class="lbl">Blink types</span>
    <div class="btypes" id="bTypes"></div>
    <div id="indList" style="margin-top:16px"></div>
    <div class="actions"><button class="btn primary" id="bInd">Save images</button></div>
   </div>
   <div class="card">
    <div class="head"><div><h2>Display test</h2><p class="muted small">Lights every LED at full brightness for 3 s (the chip's own test), then each row, each column, and every LED at the set brightness. About 8 s. If nothing lights, check the module's power (VCC on 5V, GND on G) and its CLK, CS and DIN pins.</p></div><button class="btn" id="bTest">Run test</button></div>
   </div>
   <div class="card">
    <div class="head"><div><h2>Tap sensor and silence</h2><p class="muted small" id="tPins"></p></div></div>
    <div class="grid">
     <div class="trow"><div><b>Tap sensor fitted</b><p class="muted small" id="tLast"></p></div><label class="switch"><input type="checkbox" id="tOn"><span></span></label></div>
     <div class="field"><span class="lbl">Knocks, live</span><div class="knocks" id="tKnocks"></div><p class="hint">Each knock the sensor felt, newest first: how many times it switched (its strength) and how long it rang. Green bars count as taps; the blue line is the minimum strength. Tap the box a few times, knock the table it stands on, then set the minimum between the two.</p></div>
     <div class="field"><label class="lbl" for="tStrR">How hard a tap must be</label>
      <div class="srow"><span class="muted small">Light</span><input type="range" id="tStrR" min="1" max="60"><span class="muted small">Hard</span><input type="number" id="tStr" min="1" max="500" title="Minimum strength (changes)"></div>
      <p class="hint">A knock counts as a tap from this strength up (the blue line above); weaker ones are ignored. 1 = every knock counts. Not sure? <b>Calibrate</b> measures your taps and the bumps to ignore, and picks it for you.</p>
      <div class="actions" style="margin-top:8px"><button type="button" class="btn" id="bCal">Calibrate…</button></div>
      <div class="cal" id="calBox" hidden>
       <div class="st" id="calStep"></div><b id="calT" style="display:block;margin-top:2px"></b><p class="small" id="calP" style="margin-top:4px"></p>
       <div class="chips" id="calChips"></div>
       <div class="actions" style="margin-top:12px"><button type="button" class="btn" id="calCancel">Cancel</button><button type="button" class="btn" id="calAgain" hidden>Start again</button><button type="button" class="btn primary" id="calNext"></button></div>
      </div>
     </div>
     <div class="guide" id="tapB"></div>
     <div class="field" style="max-width:260px"><label class="lbl" for="tMin">Silence for (minutes)</label><input type="number" id="tMin" min="1" max="1440"><p class="hint">3 taps hide the devices failing at that moment for this long. Another device failing still shows at once.</p></div>
     <div class="trow"><div><b>Show again when it gets worse</b><p class="muted small">A silenced device in alarm that goes down shows at once.</p></div><label class="switch"><input type="checkbox" id="tWorse"><span></span></label></div>
     <div class="trow"><div><b>Show again after it recovers</b><p class="muted small">A silenced device that comes back fine is no longer silenced: if it fails again, it shows at once.</p></div><label class="switch"><input type="checkbox" id="tRecover"><span></span></label></div>
     <div class="trow"><div><b>Keep the silence after a restart</b><p class="muted small">Needs the internet time. Without it, a kept silence ends 10 minutes after the restart.</p></div><label class="switch"><input type="checkbox" id="tKeep"><span></span></label></div>
    </div>
    <div class="actions"><button class="btn primary" id="bTaps">Save</button></div>
   </div>
   <div class="card">
    <h2>What the display shows</h2>
    <div class="list wrap" style="margin-top:14px">
     <div class="item"><div class="m"><div class="t">All good image</div><div class="s">Default: smiley, steady</div></div><div class="d">Every monitored device is fine</div></div>
     <div class="item"><div class="m"><div class="t">Alarm image</div><div class="s">Default: bell with blinking rays</div></div><div class="d">A device is in alarm, none is down</div></div>
     <div class="item"><div class="m"><div class="t">Error image</div><div class="s">Default: flashing exclamation mark</div></div><div class="d">A device is down</div></div>
     <div class="item"><div class="m"><div class="t">Start-up image</div><div class="s">Default: square on the outer LEDs, steady</div></div><div class="d">The board is starting, until its first checks are done</div></div>
     <div class="item"><div class="m"><div class="t">Wi-Fi symbol, struck through, blinking</div></div><div class="d">The board lost its Wi-Fi: checks pause, each device keeps its last result</div></div>
     <div class="item"><div class="m"><div class="t">Wi-Fi symbol</div></div><div class="d">The setup hotspot is open</div></div>
     <div class="item"><div class="m"><div class="t">Down arrow</div></div><div class="d">Installing an update</div></div>
     <div class="item"><div class="m"><div class="t">Top-right LED</div></div><div class="d">A check is running (as set above)</div></div>
     <div class="item"><div class="m"><div class="t">Bottom-right LED</div></div><div class="d">Silenced errors are hidden (3 taps)</div></div>
    </div>
   </div>
  </section>

  <section id="p-updates" hidden>
   <div class="ph"><h1>Updates</h1><p class="muted">New versions come from the project's GitHub releases. Settings are kept.</p></div>
   <div class="card">
    <div class="head"><div><h2>Firmware <span id="uFw"></span></h2><p class="muted small" id="uLast"></p></div><div class="actions" style="margin-top:0"><button class="btn" id="bCheckVer">Check now</button><button class="btn primary" id="bUpNow">Update now</button></div></div>
    <div id="uVers" hidden style="margin-bottom:18px">
     <p class="small" id="uSum" style="margin-bottom:10px"></p>
     <div class="list" id="uList"></div>
     <p class="hint" id="uWarn"></p>
     <div class="actions"><button class="btn primary" id="bInstall" disabled>Pick a version</button></div>
    </div>
    <div class="grid">
     <div class="trow"><div><b>Automatic daily update</b><p class="muted small">Installs a newer release once a day.</p></div><label class="switch"><input type="checkbox" id="uAuto"><span></span></label></div>
     <div class="grid g2"><div class="field"><label class="lbl" for="uHour">At</label><select id="uHour"></select></div><div class="field"><label class="lbl" for="uTz">Time zone</label><select id="uTz"></select></div></div>
    </div>
    <div class="actions"><button class="btn primary" id="bUpd">Save</button></div>
   </div>
   <div class="card">
    <h2>Install a file</h2><p class="muted small" style="margin-top:3px">A <span class="mono">HealthMon.bin</span> built for this board. It restarts when it's installed.</p>
    <div class="actions" style="align-items:center"><input type="file" id="fwFile" accept=".bin"><button class="btn primary" id="bFw">Install</button></div>
    <div class="bar" id="fwBar" hidden><i></i></div>
   </div>
  </section>

  <section id="p-access" hidden>
   <div class="ph"><h1>Access</h1><p class="muted">The password that protects this page, on the network and on the setup hotspot.</p></div>
   <div class="card">
    <h2>Change the password</h2>
    <div class="grid" style="margin-top:16px;max-width:460px">
     <div class="field"><label class="lbl" for="pCur">Current password</label><div class="pw"><input type="password" id="pCur" autocomplete="current-password"><button type="button" data-eye title="Show"><svg class="i"><use href="#i-eye"/></svg></button></div></div>
     <div class="field"><label class="lbl" for="pNew">New password</label><div class="pw"><input type="password" id="pNew" autocomplete="new-password"><button type="button" data-eye title="Show"><svg class="i"><use href="#i-eye"/></svg></button></div><p class="hint">At least 6 characters. Other browsers signed in to this board are signed out.</p></div>
     <div class="field"><label class="lbl" for="pAgain">Repeat it</label><input type="password" id="pAgain" autocomplete="new-password"></div>
    </div>
    <div class="actions"><button class="btn primary" id="bPass">Save password</button></div>
   </div>
   <div class="card">
    <div class="trow"><div><h2>Sign out</h2><p class="muted small" style="margin-top:3px">You're signed out by yourself after 8 hours without using the page.</p></div><button class="btn" data-logout>Sign out</button></div>
   </div>
   <div class="card">
    <h2>Forgot it?</h2><p class="muted small" style="margin-top:6px">In the serial menu (USB, 115200 baud), option 12 removes the password; the next sign-in sets a new one. A factory reset (RST held 10 to 20 s, then pressed once more while the X flashes) erases it with every other setting.</p>
   </div>
  </section>

  <section id="p-system" hidden>
   <div class="ph"><h1>System</h1><p class="muted">The board itself.</p></div>
   <div class="card"><h2>About this board</h2><div class="kv" id="sysKv" style="margin-top:8px"></div></div>
   <div class="card">
    <div class="head"><div><h2>Wiring</h2><p class="muted small">How the display module is connected. Changing it restarts the board.</p></div></div>
    <div class="field" style="max-width:460px"><select id="sWiring"><option value="0">D1 mini soldered onto the module (DIN D4, CS D3, CLK D2)</option><option value="1">Wired, e.g. a NodeMCU (DIN D7, CS D6, CLK D5, Flash on D3)</option></select></div>
    <div class="actions"><button class="btn primary" id="bWiring">Save and restart</button></div>
   </div>
   <div class="card"><h2>The RST button</h2><div class="guide" id="guideB" style="margin-top:14px"></div></div>
   <div class="card">
    <h2>Restart or reset</h2>
    <p class="muted small" style="margin-top:3px">A factory reset erases every setting, the password included. The board then opens its setup hotspot.</p>
    <div class="actions"><button class="btn" data-restart>Restart</button><button class="btn danger" id="bFactory">Factory reset</button></div>
   </div>
  </section>
 </div></main>
</div>

<dialog id="dlg"><form class="dlg" method="dialog"><h2 id="dT"></h2><p id="dP"></p><input type="text" id="dIn" autocomplete="off" hidden><div class="actions"><button class="btn" value="no" id="dNo">Cancel</button><button class="btn primary" value="ok" id="dOk">OK</button></div></form></dialog>
<div id="over" hidden><div class="spin"></div><h2 id="oT"></h2><p class="muted" id="oP"></p></div>
<div id="toast"></div>

<script>
const $=s=>document.querySelector(s),$$=s=>[...document.querySelectorAll(s)];
const H=s=>String(s??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const icon=n=>`<svg class="i"><use href="#i-${n}"/></svg>`;
const PAGES=['status','devices','network','display','updates','access','system'];
const PAGE_FW=')HTML" FW_VERSION R"HTML(';
let S=null,INFO={},cur='status',poll=null,tt=null,HIST=null,hTick=0;

async function api(path,data){
 const o={method:data?'POST':'GET',headers:{'X-HM':'1'},cache:'no-store'};
 if(data){o.headers['Content-Type']='application/x-www-form-urlencoded';o.body=new URLSearchParams(data)}
 let r,j={};
 try{r=await fetch(path,o)}catch(e){const x=new Error('The board did not answer.');x.code='net';throw x}
 try{j=await r.json()}catch(e){}
 if(!r.ok||j.ok===false){const x=new Error(j.error||('Error '+r.status));x.code=j.code||'';
  if(x.code==='login')auth('login');else if(x.code==='set_password')auth('first');throw x}
 return j}
function toast(m,bad){const t=$('#toast');t.textContent=m;t.className='show'+(bad?' bad':'');clearTimeout(tt);tt=setTimeout(()=>t.className=bad?'bad':'',3400)}
async function busy(btn,fn){if(btn.disabled)return;const h=btn.innerHTML;btn.disabled=true;btn.innerHTML='<span class="spin"></span>'+h;try{return await fn()}catch(e){if(e.code!=='login'&&e.code!=='set_password')toast(e.message,1)}finally{btn.disabled=false;btn.innerHTML=h}}
function ask(t,p,okText,danger,word){return new Promise(res=>{const d=$('#dlg'),i=$('#dIn'),b=$('#dOk');$('#dT').textContent=t;$('#dP').textContent=p;i.hidden=!word;i.value='';i.placeholder=word?'Type '+word:'';b.textContent=okText;b.className='btn '+(danger?'danger':'primary');
 d.onclose=()=>res(d.returnValue==='ok');b.onclick=e=>{if(word&&i.value.trim().toUpperCase()!==word){e.preventDefault();i.focus()}};d.returnValue='';d.showModal();(word?i:b).focus()})}
function over(t,p,ms,dim){$('#oT').textContent=t;$('#oP').textContent=p;$('#over').classList.toggle('dim',!!dim);$('#over').hidden=false;if(ms)setTimeout(()=>location.reload(),ms)}
const vc=(a,b)=>{const p=x=>String(x).replace(/^v/,'').split('.').map(Number),A=p(a),B=p(b);for(let i=0;i<3;i++){const x=A[i]||0,y=B[i]||0;if(x!==y)return x<y?-1:1}return 0};

// The page dims while the board updates. It restarts on success (a new version, or a shorter uptime), or reports why not.
async function updating(title,text,seq0){over(title,text,0,1);const t0=Date.now(),fw0=S.fw,up0=S.uptime;
 while(Date.now()-t0<300000){await new Promise(r=>setTimeout(r,3000));let r,j;
  try{r=await fetch('/api/state',{headers:{'X-HM':'1'},cache:'no-store'})}catch(e){continue}
  if(r.status===401){location.reload();return}
  try{j=await r.json()}catch(e){continue}
  if(j.ok&&(j.fw!==fw0||j.uptime<up0)){location.reload();return}
  if(j.ok&&j.updates.seq!==seq0){$('#over').hidden=true;S=j;common();FILL[cur]();toast(j.updates.last,!/^Up to date/.test(j.updates.last));return}}
 location.reload()}

let VERS=null;
function versList(){const l=$('#uList'),rs=VERS.releases,cur0=VERS.current||S.fw,newer=rs.filter(r=>vc(r.tag,cur0)>0),older=rs.filter(r=>vc(r.tag,cur0)<0),inst=rs.find(r=>!vc(r.tag,cur0))||{tag:'v'+cur0,date:'',bin:false,pre:false,local:true};
 $('#uSum').innerHTML=newer.length?'<b>'+newer.length+(newer.length==1?' newer version: ':' newer versions: ')+newer.map(r=>H(r.tag)).join(', ')+'</b>. Pick one to install.':(inst.local&&rs.length&&vc(cur0,rs[0].tag)>0?'<b>Installed '+H(cur0)+' is newer than the latest release ('+H(rs[0].tag)+')</b>: it was installed by USB or from a file. To go back, pick an older one.':'<b>You have the latest version ('+H(cur0)+').</b> To go back, pick an older one.');
 const row=r=>{const c=vc(r.tag,cur0),off=!r.bin||r.local,pill=!c?'<span class="pill ok">Installed</span>':c>0?'<span class="pill ok">Newer</span>':'<span class="pill">Older</span>';
  return`<label class="item ver${off?' off':''}"><input type="radio" name="ver" value="${H(r.tag)}"${off?' disabled':''}><div class="m"><div class="t">${H(r.tag)} ${pill}${r.pre?' <span class="pill alarm">Pre-release</span>':''}</div><div class="s">${r.date?H(r.date)+' · ':''}${r.local?'Not a published release':`<a href="https://github.com/${S.updates.repo}/releases/tag/${encodeURIComponent(r.tag)}" target="_blank" rel="noopener">Release notes</a>${r.bin?'':' · no HealthMon.bin'}`}</div></div></label>`};
 l.innerHTML=(newer.length?'<div class="vsep">Newer</div>'+newer.map(row).join(''):'')+(inst?'<div class="vsep">Installed</div>'+row(inst):'')+(older.length?'<div class="vsep">Older: go back (downgrade)</div>'+older.map(row).join(''):'');
 $$('#uList input').forEach(i=>i.onchange=versPick);$('#uVers').hidden=false;versPick()}
function versPick(){const i=$('#uList input:checked'),b=$('#bInstall'),w=$('#uWarn');if(!i){b.disabled=true;b.textContent='Pick a version';b.className='btn primary';w.textContent='';return}
 const t=i.value,down=vc(t,S.fw)<0,soldered=S.wiring==0;b.disabled=false;b.textContent=(down?'Go back to ':vc(t,S.fw)?'Install ':'Reinstall ')+t;b.className='btn '+(down?'danger':'primary');
 const n=[];if(down){n.push('Settings are kept. Ones added after '+t+' are ignored by it, and work again once you update.');
  if(vc(t,'2.1.0')<0)n.push('Before 2.1.0 there is no tap sensor.');
  if(vc(t,'2.0.0')<0)n.push('Before 2.0.0 the page has no password'+(soldered?', and only the wired pins are driven: on this soldered D1 mini the display stays dark':'')+'.');
  if(S.updates.auto)n.push('The automatic daily update will install the latest version again at its hour: switch it off below to stay on '+t+'.')}
 w.textContent=n.join(' ')}
function ago(s){if(s==null)return'';if(s<5)return'just now';if(s<120)return s+' s ago';if(s<7200)return Math.round(s/60)+' min ago';return Math.round(s/3600)+' h ago'}
function upFor(s){const d=Math.floor(s/86400),h=Math.floor(s%86400/3600),m=Math.floor(s%3600/60);return d?d+' d '+h+' h':h?h+' h '+m+' min':m+' min'}
function sig(r){return r>-60?'Excellent':r>-70?'Good':r>-80?'Fair':'Weak'}
function bars(r){const n=r>-60?4:r>-70?3:r>-80?2:1;return'<span class="bars">'+[6,9,12,14].map((h,i)=>`<i style="height:${h}px"${i<n?' class="on"':''}></i>`).join('')+'</span>'}

function guide(){const ap=(S&&S.ap.ssid)||INFO.ap||'HealthMon-…',wired=(S?S.wiring:INFO.wiring)==1;
 const g=[['Press once','The board restarts and, once it is on Wi-Fi, scrolls its IP address across the display. Without Wi-Fi it opens the setup hotspot instead.'],
 ['Press twice','Press again within 3 seconds, while the start-up image shows: the setup hotspot <b>'+H(ap)+'</b> opens. Join it and open <span class="mono">192.168.4.1</span>.'],
 ['Hold 10–20 s','Then let go. Once the board is back online it flashes an <b>X</b> for 8 s: press RST once more to erase every setting. The hold is timed with the internet clock, so it only works when the board was online before.'],
 ['No Wi-Fi','If the board can\'t join its network within 20 seconds of starting, or loses it for a minute, the setup hotspot opens by itself.']];
 if(wired)g.push(['Flash','A short press (0.5–2 s) scrolls the IP address. Pressed in the first 3 seconds after start-up, it opens the setup hotspot.']);
 const h=g.map(([k,t])=>`<div class="gi"><span class="gk">${k}</span><p>${t}</p></div>`).join('');$('#guideA').innerHTML=h;$('#guideB').innerHTML=h}

function tLine(t){$('#tLast').textContent=!t.on?'Off: taps do nothing.':t.last?'Last: '+t.last+(t.last==1?' tap, ':' taps, ')+ago(t.ago)+'.':'No taps since the board started.'}
let LIVE=null;
async function live(){try{LIVE=await api('/api/taps-live');tLine(LIVE);knocks();calSee()}catch(e){}}

// ---- calibration: measure a few taps, then the bumps to ignore, and suggest the minimum strength between them
let CAL=null,calTimer=null;
const newest=()=>LIVE&&LIVE.knocks.length?LIVE.knocks[0].n:-1;
async function calStart(){if(!LIVE||!LIVE.on)return toast('Switch the tap sensor on (and save) first.',1);
 await api('/api/tap-calibrate',{on:1});CAL={step:1,last:newest(),taps:[],bumps:[],th:0};$('#calBox').hidden=false;$('#bCal').hidden=true;
 clearInterval(calTimer);calTimer=setInterval(live,400);calDraw()}
async function calStop(){clearInterval(calTimer);calTimer=null;CAL=null;$('#calBox').hidden=true;$('#bCal').hidden=false;try{await api('/api/tap-calibrate',{on:0})}catch(e){}}
function calSee(){if(!CAL||CAL.step>2||!LIVE)return;const fresh=LIVE.knocks.filter(k=>k.n>CAL.last).reverse();if(!fresh.length)return;
 CAL.last=fresh[fresh.length-1].n;fresh.forEach(k=>(CAL.step==1?CAL.taps:CAL.bumps).push(k.e));calDraw()}
function calDraw(){const c=CAL,chips=a=>a.map(e=>`<span class="chip">${e}</span>`).join('');$('#calAgain').hidden=c.step!=3;
 if(c.step==1){$('#calStep').textContent='Step 1 of 2';$('#calT').textContent='Tap the box 3 times, the way you will use it.';
  $('#calP').textContent=c.taps.length?c.taps.length+(c.taps.length==1?' tap':' taps')+' felt, strength:':'Waiting for taps… They do nothing while calibrating.';
  $('#calChips').innerHTML=chips(c.taps);$('#calNext').textContent='Next';$('#calNext').disabled=c.taps.length<3}
 else if(c.step==2){$('#calStep').textContent='Step 2 of 2';$('#calT').textContent='Now what should NOT count as a tap.';
  $('#calP').textContent='Knock the table it stands on, put a cup down next to it, close a drawer nearby… Then press Done. '+(c.bumps.length?c.bumps.length+' felt, strength:':'Nothing felt yet: that is fine too.');
  $('#calChips').innerHTML=chips(c.bumps);$('#calNext').textContent='Done';$('#calNext').disabled=false}
 else{const tMin=Math.min(...c.taps),tMax=Math.max(...c.taps),bMax=c.bumps.length?Math.max(...c.bumps):0;$('#calStep').textContent='Result';
  if(bMax<tMin){c.th=Math.floor((tMin+bMax)/2)+1;$('#calT').textContent='Suggested minimum strength: '+c.th;
   $('#calP').textContent='Your taps: '+tMin+(tMax>tMin?' to '+tMax:'')+'. '+(c.bumps.length?'Bumps: up to '+bMax+'.':'No bumps felt.')+' '+c.th+' sits between them, so taps count and bumps don\'t.'}
  else{c.th=tMin;$('#calT').textContent='Bumps were as strong as taps';
   $('#calP').textContent='Bumps reached '+bMax+', your weakest tap was '+tMin+'. With '+c.th+' your taps count, but so would those bumps. Turn the module\'s trimmer a little towards less sensitive, or tap harder, and start again.'}
  $('#calChips').innerHTML='';$('#calNext').textContent='Use '+c.th+' and save';$('#calNext').disabled=false}}
function strSet(v){v=Math.max(1,Math.min(500,Math.round(+v)||1));$('#tStr').value=v;const r=$('#tStrR');r.max=Math.max(60,v);r.value=v;knocks()}
function knocks(){if(!LIVE)return;const k=LIVE.knocks,th=Math.max(1,+$('#tStr').value||LIVE.strength),max=Math.max(10,th*2,...k.map(x=>x.e));
 $('#tKnocks').innerHTML=!LIVE.on?'<div class="muted small">The tap sensor is off.</div>':k.length?k.map(x=>`<div class="kn"><div class="kb"><i class="${x.e>=th&&x.v!=2?'ok':''}" style="width:${Math.max(2,x.e/max*100)}%"></i><b style="left:${th/max*100}%"></b></div><span>${x.e} change${x.e==1?'':'s'} · ${x.ms} ms · ${ago(x.ago)}${x.v==2?' · too soon after a tap':''}</span></div>`).join(''):'<div class="muted small">No knocks yet. Tap the box.</div>'}

function tapGuide(min){const h=[['1 tap','Scrolls the devices in alarm or down: <b>2 errs</b>, <b>1- name</b>, <b>2- name</b> … <b>end</b>. Silenced ones say <b>(silenced)</b>.'],
 ['2 taps','Scrolls the IP address of this page.'],
 ['3 taps','Silences the devices failing now for '+min+' min: the display shows them as fine and lights its bottom-right LED. Another device failing shows at once. Nothing failing: <b>0 errs</b>.']]
 .map(([k,t])=>`<div class="gi"><span class="gk">${k}</span><p>${t}</p></div>`).join('');$('#tapA').innerHTML=h;$('#tapB').innerHTML=h}

function auth(which){clearInterval(poll);$('#app').hidden=true;$('#auth').hidden=false;const first=which==='first';
 $('#fLogin').hidden=first;$('#fFirst').hidden=!first;$('#aTitle').textContent=first?'Create a password':'Sign in';
 $('#aSub').textContent='HealthMon · '+(INFO.ap||'');$('#firstNote').hidden=!INFO.firstAccess;guide();
 $('#tapBox').hidden=!INFO.taps;tapGuide(INFO.quietMin||60);
 setTimeout(()=>(first?$('#sNew'):$('#lPass')).focus(),50)}
function showApp(){$('#auth').hidden=true;$('#app').hidden=false;go(location.hash.slice(1))}

function go(p){if(!PAGES.includes(p))p='status';cur=p;
 PAGES.forEach(x=>$('#p-'+x).hidden=x!==p);$$('nav a').forEach(a=>a.classList.toggle('on',a.dataset.p===p));
 if(location.hash!=='#'+p)history.replaceState(null,'','#'+p);window.scrollTo(0,0);
 clearInterval(poll);if(p==='status'){hist();poll=setInterval(()=>{load().catch(()=>{});if(++hTick%12===0)hist()},5000)}
 if(CAL)calStop();if(p==='display'){live();poll=setInterval(live,1000)}
 if(S){common();FILL[p]()}load(true).catch(()=>{})}
async function load(fill){S=await api('/api/state');common();if(cur==='status')FILL.status();else if(fill)FILL[cur]();}

// The failure log and uptime: when Status opens, then every minute.
async function hist(){try{HIST=await api('/api/history');histFill()}catch(e){}}
function pctTxt(v){return v==null?'—':v>=10000?'100%':(v/100).toFixed(v>=9900?2:1)+'%'}
function pctCls(v){return v==null?'off':v>=9990?'ok':v>=9500?'alarm':'down'}
function dur(s){s=Math.max(0,Math.round(s));if(s<60)return s+' s';if(s<3600)return Math.round(s/60)+' min';
 const d=Math.floor(s/86400),h=Math.floor(s%86400/3600),m=Math.floor(s%3600/60);return d?d+' d '+h+' h':h+' h '+m+' min'}
function when(e){return new Date(e*1000).toLocaleString(undefined,{month:'short',day:'numeric',hour:'2-digit',minute:'2-digit'})}
function histFill(){if(!HIST)return;const u=HIST.uptime,ev=HIST.events.slice().sort((a,b)=>b.start-a.start);
 $('#upTbl').innerHTML=u.length?'<tr><th>Device</th><th class="num">24 hours</th><th class="num">7 days</th><th class="num">30 days</th></tr>'+
  u.map(d=>`<tr><td>${H(d.name)}${d.on?'':' <span class="muted small">(not monitored)</span>'}</td>${[d.d1,d.d7,d.d30].map(v=>`<td class="num ${pctCls(v)}">${pctTxt(v)}</td>`).join('')}</tr>`).join('')
  :'<tr><td class="empty" colspan="4">No devices yet.</td></tr>';
 const K={DOWN:['down','Offline'],ALARM:['alarm','Alarm'],restart:['','Restart'],update:['ok','Update'],error:['down','Error'],info:['','Info']};
 $('#evTbl').innerHTML=ev.length?'<tr><th>When</th><th>Type</th><th>What</th></tr>'+
  ev.map(e=>{const k=K[e.kind]||K.info,dev=e.kind==='DOWN'||e.kind==='ALARM',
   t=!dev?H(e.text):'<b>'+H(e.text)+'</b> · '+(e.end==null?'still failing, '+dur(HIST.now-e.start)+' so far':e.end==='reset'?'the board restarted before it ended':'OK again after '+dur(e.end-e.start)+' ('+H(when(e.end))+')');
   return`<tr><td class="nowrap">${H(when(e.start))}</td><td><span class="pill ${k[0]}">${k[1]}</span></td><td class="wrap">${t}</td></tr>`}).join('')
  :'<tr><td class="empty" colspan="3">Nothing in the past 7 days.</td></tr>'}

function common(){if(S.fw!==PAGE_FW){if(!sessionStorage.hmFw||sessionStorage.hmFw!==S.fw){sessionStorage.hmFw=S.fw;location.reload();return}}else sessionStorage.removeItem('hmFw');
 $('#bTag').textContent=S.ap.ssid;$('#fFw').textContent='Firmware '+S.fw;
 tLine(S.taps);
 const hs=S.mode==='hotspot';$('#hsBanner').hidden=!hs;
 if(hs)$('#hsText').textContent=S.reason==='no_wifi'?'The board could not use its Wi-Fi, so monitoring is paused. Once it can join it again and nobody is using this page, it goes back to monitoring by itself.':'Monitoring is paused until you finish. With no page use for 10 minutes it restarts by itself.'}

const FILL={
status(){const o=S.overall,c={OK:'ok',ALARM:'alarm',DOWN:'down'}[o]||'idle',on=S.devices.filter(d=>d.on).length,hs=S.mode==='hotspot';
 $('#hero').className='card hero '+c;$('#hero .ic').innerHTML=icon({ok:'ok',alarm:'bell',down:'alert',idle:'wait'}[c]);
 $('#hTitle').textContent=hs?'Monitoring paused':!on?'Nothing monitored':{OK:'All devices are fine',ALARM:'A device is in alarm',DOWN:'A device is down'}[o]||'Waiting for the first check';
 const q=S.quiet,fails=S.devices.filter(d=>d.on&&(d.status==='ALARM'||d.status==='DOWN')).length;
 $('#hMeta').textContent=(hs?'The setup hotspot is open. Check now still asks every device.':S.lastCheck==null?'The first check starts in a moment.':'Checked '+ago(S.lastCheck)+' · every '+S.every+' s')
  +(q.on?' · '+q.hiding+' silenced '+(q.until?'until '+q.until:'for '+Math.ceil(q.left/60)+' min'):'');
 $('#bIp').hidden=hs;$('#bQuiet').hidden=!q.on&&!fails;$('#bQuiet').textContent=q.on?'End silence':'Silence errors';
 const w=S.wifi;$('#stWifi').textContent=w.connected?w.ssid:w.ssid?'Not connected':'Not set';$('#stIp').textContent=w.ip||(hs?'192.168.4.1':'—');
 $('#stSig').innerHTML=w.rssi!=null?bars(w.rssi)+' '+sig(w.rssi):'—';$('#stSig').title=w.rssi!=null?w.rssi+' dBm':'';$('#stTime').textContent=/^\d/.test(S.time)?S.time.slice(11):'Not known yet';
 $('#devSum').textContent=S.devices.length?on+' of '+S.devices.length+' monitored':'';
 const pill=s=>({OK:['ok','OK'],ALARM:['alarm','Alarm'],DOWN:['down','Down'],off:['','Off']}[s]||['','Waiting']);
 $('#stList').innerHTML=S.devices.length?S.devices.map(d=>{const[k,t]=pill(d.status);return`<div class="item"><div class="m"><div class="t">${H(d.name)}</div><div class="s">${H(d.url)}</div></div><div class="d">${H(d.on?d.detail:'Not monitored')}</div><span class="pill ${k}">${t}${d.quiet?' · silenced':''}</span></div>`}).join(''):'<div class="empty">No devices yet. <a href="#devices">Add one</a>.</div>'},
devices(){const l=$('#devList');l.innerHTML='';S.devices.forEach(d=>l.appendChild(devRow(d)));devCount()},
network(){const w=S.wifi;$('#wNow').textContent=w.connected?'Connected to '+w.ssid+' · '+w.ip:w.ssid?'Not connected to '+w.ssid:'No network saved';
 $('#wSsid').value=w.ssid;$('#wPass').value='';$('#wPass').placeholder=w.hasPass?'Leave empty to keep it':'';
 $('#wPassHint').textContent=w.hasPass?'For a different network, type its password (empty = open network).':'Empty = open network.';
 $('#aSsid').value=S.ap.ssid;$('#aPass').value='';$('#nets').hidden=true},
display(){$('#dBright').value=S.display.bright;$('#dBrightV').textContent=S.display.bright;setSeg(S.display.rotation);$('#dEvery').value=S.every;$('#dRetries').value=S.retries;
 $('#dCheckLed').value=S.display.checkLed;indFill();
 const t=S.taps;$('#tOn').checked=t.on;strSet(t.strength);$('#tMin').value=t.min;$('#tWorse').checked=t.worse;$('#tRecover').checked=t.recover;$('#tKeep').checked=t.keep;
 $('#tPins').textContent='A vibration switch module (spring sensor, VCC AO DO GND) on 3.3 V: '+t.pins+'. Set its trimmer once, as sensitive as it goes without its DO LED flickering at rest; the minimum strength below does the rest.';tapGuide(t.min)},
updates(){const u=S.updates;$('#uFw').textContent=S.fw;$('#uLast').textContent='Last check: '+u.last;$('#uAuto').checked=u.auto;
 $('#uHour').innerHTML=[...Array(24)].map((_,h)=>`<option value="${h}"${h==u.hour?' selected':''}>${String(h).padStart(2,'0')}:00</option>`).join('');
 $('#uTz').innerHTML=S.tzs.map(t=>`<option value="${H(t.posix)}"${t.posix===u.tz?' selected':''}>${H(t.label)}</option>`).join('')},
access(){['#pCur','#pNew','#pAgain'].forEach(s=>$(s).value='')},
system(){const kv=[['Firmware',S.fw],['Board ID',S.tag],['Mode',S.mode==='hotspot'?'Setup hotspot':'Monitoring'],['Running for',upFor(S.uptime)],['Last restart',S.reset],['HTTPS stack peak',S.tlsPeak?S.tlsPeak+' of '+S.tlsSize+' bytes':'No HTTPS yet'],['Free memory',Math.round(S.heap/1024)+' KB'+(S.heapMax!=null?', largest block '+Math.round(S.heapMax/1024)+' KB':'')],['Local time',S.time],['Wi-Fi',S.wifi.connected?S.wifi.ssid+' ('+S.wifi.ip+')':'Not connected'],['Hotspot',S.ap.ssid]];
 $('#sysKv').innerHTML=kv.map(([k,v])=>`<div><span>${k}</span><span>${H(v)}</span></div>`).join('');$('#sWiring').value=S.wiring;guide()}};

function devRow(d){const e=document.createElement('div');e.className='dev';
 e.innerHTML=`<div class="dtop"><label class="switch" title="Monitored"><input type="checkbox" data-k="on"${d.on?' checked':''}><span></span></label><input type="text" data-k="name" maxlength="24" placeholder="Name" value="${H(d.name)}"><button type="button" class="ib" title="Remove" data-del>${icon('trash')}</button></div>
<div class="dgrid"><div class="field url"><label class="lbl">URL</label><input type="text" data-k="url" placeholder="http://10.2.1.5:8000/api/monitor" value="${H(d.url)}" autocomplete="off" spellcheck="false"></div>
<div class="field"><label class="lbl">Check type</label><select data-k="kind">${S.kinds.map((k,i)=>`<option value="${i}"${d.kind==i?' selected':''}>${H(k)}</option>`).join('')}</select></div>
<div class="field slow"><label class="lbl">Slow limit (ms)</label><input type="number" data-k="slow" min="0" max="60000" value="${d.slow||0}" title="0 = no limit"></div></div>`;
 const k=e.querySelector('[data-k=kind]'),sl=e.querySelector('.slow'),f=()=>sl.style.visibility=k.value==='1'?'visible':'hidden';k.onchange=f;f();
 e.querySelector('[data-del]').onclick=()=>{e.remove();devCount()};return e}
function devCount(){const n=$$('#devList .dev').length;$('#devCount').textContent=n+' of 10';$('#bAdd').disabled=n>=10;
 if(!n)$('#devList').innerHTML='<div class="empty">No devices. Add one to start monitoring.</div>';else{const em=$('#devList .empty');if(em)em.remove()}}
// ---- status images: a working copy, saved with "Save images"
const IND_NAMES=['All good','Alarm','Error (down)','Start-up'];
let IND=[],PAINT=null;
const fromHex=h=>[...Array(8)].map((_,r)=>parseInt(h.substr(r*2,2),16)||0);
const toHex=a=>a.map(b=>(b&255).toString(16).padStart(2,'0')).join('');
const indCopy=d=>({blink:d.blink,type:d.type,on:fromHex(d.on),off:fromHex(d.off)});
// The editor shows each image as built (0°): the image rotation only turns it on the display.
function src(r,c){return[r,c]}
function mx(k,half){let h='';for(let r=0;r<8;r++)for(let c=0;c<8;c++){const[sr,sc]=src(r,c),lit=IND[k][half][sr]>>(7-sc)&1,
  t=sr==0&&sc==7?'Also lights while a check runs':sr==7&&sc==7?'Also lights while errors are silenced':'';
  h+=`<i data-h="${half}" data-r="${sr}" data-c="${sc}" class="${lit?'on':''}${t?' rs':''}"${t?` title="${t}"`:''}></i>`}
 return`<div class="mx" data-k="${k}">${h}</div>`}
function indPanels(){$('#indList').innerHTML=IND.map((d,k)=>`<div class="ind" data-k="${k}">
<div class="ihead"><b>${IND_NAMES[k]}</b><label class="ck"><input type="checkbox" data-blink${d.blink?' checked':''}>Blink</label>
<select data-type${d.blink?'':' hidden'}>${[0,1,2].map(t=>`<option value="${t}"${d.type==t?' selected':''}>Blink type ${t+1}</option>`).join('')}</select>
<span class="sp"></span><button type="button" class="btn sm" data-try>Try on display</button><button type="button" class="btn sm" data-def>Default</button></div>
<div class="mats"><div><span class="lbl">ON</span>${mx(k,'on')}<div class="mt"><button type="button" class="link" data-clear="on">Clear</button> · <button type="button" class="link" data-fill="on">All on</button></div></div>
${d.blink?`<div><span class="lbl">OFF</span>${mx(k,'off')}<div class="mt"><button type="button" class="link" data-clear="off">Clear</button> · <button type="button" class="link" data-copy>Copy ON</button></div></div>`:''}</div></div>`).join('')}
function btFill(){$('#bTypes').innerHTML=S.display.blinks.map((b,i)=>`<div class="btp"><b>Type ${i+1}</b><div class="row"><span>ON</span><input type="number" id="bt${i}on" min="0.1" max="10" step="0.1" value="${(b[0]/1000).toFixed(1)}"><span>s</span></div><div class="row"><span>OFF</span><input type="number" id="bt${i}off" min="0.1" max="10" step="0.1" value="${(b[1]/1000).toFixed(1)}"><span>s</span></div></div>`).join('')}
function indFill(){IND=S.display.ind.map(indCopy);btFill();indPanels()}
function btMs(i,half){const v=Math.round(+$('#bt'+i+half).value*1000);return v>=100&&v<=10000?v:0}
function setLed(el,on){const k=+el.parentNode.dataset.k,f=IND[k][el.dataset.h],r=+el.dataset.r,b=0x80>>+el.dataset.c;
 f[r]=on?f[r]|b:f[r]&~b;$$(`#indList .mx[data-k="${k}"] i[data-h="${el.dataset.h}"][data-r="${r}"][data-c="${el.dataset.c}"]`).forEach(x=>x.classList.toggle('on',on))}
$('#indList').addEventListener('pointerdown',e=>{const el=e.target.closest('.mx i');if(!el)return;e.preventDefault();PAINT=!el.classList.contains('on');setLed(el,PAINT)});
$('#indList').addEventListener('pointerover',e=>{const el=e.target.closest('.mx i');if(el&&PAINT!==null&&e.buttons)setLed(el,PAINT)});
$('#indList').addEventListener('pointermove',e=>{if(PAINT===null||e.pointerType==='mouse')return;const el=document.elementFromPoint(e.clientX,e.clientY);if(el&&el.matches('.mx i'))setLed(el,PAINT)});
document.addEventListener('pointerup',()=>PAINT=null);
$('#indList').addEventListener('change',e=>{const p=e.target.closest('.ind');if(!p)return;const d=IND[+p.dataset.k];
 if(e.target.matches('[data-blink]')){d.blink=e.target.checked;indPanels()}else if(e.target.matches('[data-type]'))d.type=+e.target.value});
$('#indList').addEventListener('click',e=>{const p=e.target.closest('.ind'),t=e.target;if(!p)return;const k=+p.dataset.k,d=IND[k];
 if(t.dataset.clear){d[t.dataset.clear]=Array(8).fill(0);indPanels()}
 else if(t.dataset.fill){d[t.dataset.fill]=Array(8).fill(255);indPanels()}
 else if(t.matches('[data-copy]')){d.off=d.on.slice();indPanels()}
 else if(t.matches('[data-def]')){IND[k]=indCopy(S.display.indDefault[k]);indPanels()}
 else if(t.matches('[data-try]')){const on=btMs(d.type,'on'),off=btMs(d.type,'off');if(d.blink&&(!on||!off))return toast('Blink type '+(d.type+1)+': 0.1 to 10 s on and off.',1);
  busy(t,async()=>{const r=await api('/api/ind-preview',{blink:d.blink?1:0,type:d.type,on:toHex(d.on),off:toHex(d.off),bon:on||100,boff:off||100});toast(r.message)})}});

function setSeg(v){$$('#dRot button').forEach(b=>b.classList.toggle('on',b.dataset.v==String(v)))}

$$('[data-eye]').forEach(b=>b.onclick=()=>{const i=b.previousElementSibling;i.type=i.type==='password'?'text':'password'});
$$('[data-logout]').forEach(b=>b.onclick=()=>busy(b,async()=>{await api('/api/logout',{});S=null;auth('login')}));
$$('[data-restart]').forEach(b=>b.onclick=async()=>{const hs=S&&S.mode==='hotspot';if(!await ask(hs?'Finish and restart?':'Restart the board?',hs?'The hotspot closes and the board goes back to monitoring.':'It is back in about 20 seconds.','Restart'))return;
 await busy(b,async()=>{await api('/api/restart',{});over('Restarting…',hs?'You can leave the hotspot now. The board goes back to monitoring.':'This page reloads in 20 seconds.',hs?0:20000)})});
window.onhashchange=()=>{if(!$('#app').hidden)go(location.hash.slice(1))};

$('#fLogin').onsubmit=e=>{e.preventDefault();$('#lErr').textContent='';busy($('#lBtn'),async()=>{try{const r=await api('/api/login',{password:$('#lPass').value});$('#lPass').value='';if(r.mustSet)return auth('first');await load();showApp()}catch(x){$('#lErr').textContent=x.message}})};
$('#fFirst').onsubmit=e=>{e.preventDefault();const a=$('#sNew').value,b=$('#sAgain').value;$('#sErr').textContent='';
 if(a.length<6)return $('#sErr').textContent='Use at least 6 characters.';if(a!==b)return $('#sErr').textContent='The two passwords are different.';
 busy($('#sBtn'),async()=>{try{await api('/api/password',{current:'',new:a});INFO.firstAccess=false;$('#sNew').value=$('#sAgain').value='';await load();showApp();toast('Password saved')}catch(x){$('#sErr').textContent=x.message}})};

$('#bCheck').onclick=e=>busy(e.currentTarget,async()=>{await api('/api/check',{});await load();toast('Checked every device')});
$('#bIp').onclick=e=>busy(e.currentTarget,async()=>{await api('/api/show-ip',{});toast('Scrolling '+(S.wifi.ip||'the address')+' on the display')});
$('#bAdd').onclick=()=>{$('#devList').appendChild(devRow({name:'',url:'',on:true,kind:1,slow:0}));devCount();$('#devList .dev:last-child [data-k=name]').focus()};
$('#bDevSave').onclick=e=>{const d={},rows=$$('#devList .dev');let n=0,bad='';
 rows.forEach((r,i)=>{const v=k=>r.querySelector(`[data-k=${k}]`),url=v('url').value.trim(),name=v('name').value.trim();
  if(!url){if(name&&!bad)bad=(name||'Device '+(i+1))+' needs a URL.';return}
  if(!/^https?:\/\//.test(url)&&!bad)bad=(name||'Device '+(i+1))+': the URL must start with http:// or https://';
  d['d'+n+'_on']=v('on').checked?1:0;d['d'+n+'_name']=name;d['d'+n+'_url']=url;d['d'+n+'_kind']=v('kind').value;d['d'+n+'_slow']=v('slow').value||0;n++});
 if(bad)return toast(bad,1);d.n=n;busy(e.currentTarget,async()=>{const r=await api('/api/devices',d);toast(r.message);await load(true)})};

$('#bScan').onclick=e=>busy(e.currentTarget,async()=>{const r=await api('/api/scan'),l=$('#nets');l.hidden=false;
 l.innerHTML=r.nets.length?r.nets.map(n=>`<button type="button" class="net" data-s="${H(n.ssid)}">${bars(n.rssi)}<span class="nm">${H(n.ssid)}</span><span class="muted small">${n.open?'Open':''} ${n.rssi} dBm</span></button>`).join(''):'<div class="empty">No networks found.</div>';
 $$('#nets .net').forEach(b=>b.onclick=()=>{$('#wSsid').value=b.dataset.s;$('#wPass').value='';$('#wPass').focus()})});
$('#bWifi').onclick=e=>{const s=$('#wSsid').value.trim();if(!s)return toast('Type or pick a network name.',1);busy(e.currentTarget,async()=>{const r=await api('/api/wifi',{ssid:s,pass:$('#wPass').value});toast(r.message);setTimeout(()=>load(true).catch(()=>{}),6000)})};
$('#bAp').onclick=e=>{const p=$('#aPass').value;if(p&&(p.length<8||p.length>63))return toast('The hotspot password needs 8 to 63 characters.',1);busy(e.currentTarget,async()=>{const r=await api('/api/hotspot',{ap_ssid:$('#aSsid').value.trim(),ap_pass:p});toast(r.message);await load(true)})};

$('#dBright').oninput=e=>$('#dBrightV').textContent=e.target.value;
$$('#dRot button').forEach(b=>b.onclick=()=>setSeg(b.dataset.v));
$('#bInd').onclick=e=>{const d={};for(let i=0;i<3;i++){const on=btMs(i,'on'),off=btMs(i,'off');if(!on||!off)return toast('Blink type '+(i+1)+': 0.1 to 10 s on and off.',1);d['b'+i+'on']=on;d['b'+i+'off']=off}
 IND.forEach((x,k)=>{d['s'+k+'_blink']=x.blink?1:0;d['s'+k+'_type']=x.type;d['s'+k+'_on']=toHex(x.on);d['s'+k+'_off']=toHex(x.off)});
 busy(e.currentTarget,async()=>{const r=await api('/api/indications',d);toast(r.message);await load(true)})};
$('#bDisp').onclick=e=>{const r=$('#dRot .on');busy(e.currentTarget,async()=>{const x=await api('/api/display',{bright:$('#dBright').value,rotation:r?r.dataset.v:0,every:$('#dEvery').value,retries:$('#dRetries').value,checkled:$('#dCheckLed').value});toast(x.message);await load(true)})};

$('#tStr').oninput=()=>{const v=+$('#tStr').value;if(v>=1){const r=$('#tStrR');r.max=Math.max(60,v);r.value=v}knocks()};
$('#tStrR').oninput=e=>strSet(e.target.value);
$('#bCal').onclick=()=>calStart().catch(e=>toast(e.message,1));
$('#calCancel').onclick=()=>calStop();
$('#calAgain').onclick=()=>{calStop().then(calStart)};
$('#calNext').onclick=async()=>{if(!CAL)return;
 if(CAL.step<3){CAL.step++;if(CAL.step==2)await api('/api/tap-calibrate',{on:1}).catch(()=>{});calDraw();if(CAL.step==3){clearInterval(calTimer);calTimer=null;api('/api/tap-calibrate',{on:0}).catch(()=>{})}return}
 strSet(CAL.th);calStop();$('#bTaps').click()};
$('#bTaps').onclick=e=>{const m=+$('#tMin').value,st=+$('#tStr').value;if(!(m>=1&&m<=1440))return toast('Silence for 1 to 1440 minutes.',1);if(!(st>=1&&st<=500))return toast('Minimum strength: 1 to 500.',1);
 busy(e.currentTarget,async()=>{const r=await api('/api/taps',{on:$('#tOn').checked?1:0,strength:st,min:m,worse:$('#tWorse').checked?1:0,recover:$('#tRecover').checked?1:0,keep:$('#tKeep').checked?1:0});toast(r.message);await load(true)})};
$('#bErrs').onclick=e=>busy(e.currentTarget,async()=>{await api('/api/show-errors',{});toast('Scrolling the error list on the display')});
$('#bQuiet').onclick=e=>busy(e.currentTarget,async()=>{const r=await api('/api/silence',{action:S.quiet.on?'end':'start'});toast(r.message);await load()}).then(()=>{if(S)FILL.status()});
$('#bTest').onclick=e=>busy(e.currentTarget,async()=>{const r=await api('/api/display-test',{});toast(r.message);await new Promise(x=>setTimeout(x,8500))});
$('#bUpd').onclick=e=>busy(e.currentTarget,async()=>{const r=await api('/api/updates',{auto:$('#uAuto').checked?1:0,hour:$('#uHour').value,tz:$('#uTz').value});toast(r.message);await load(true)});
$('#bUpNow').onclick=e=>busy(e.currentTarget,async()=>{const seq=S.updates.seq;await api('/api/update-now',{});
 updating('Updating…','Checking GitHub for a newer version. If there is one, it is downloaded and installed, and the board restarts: about a minute. Don\'t unplug it. This page reloads by itself.',seq)});
$('#bCheckVer').onclick=e=>busy(e.currentTarget,async()=>{VERS=await api('/api/releases');await load(true);versList()});
$('#bInstall').onclick=async e=>{const btn=e.currentTarget;const i=$('#uList input:checked');if(!i)return;const t=i.value,down=vc(t,S.fw)<0;
 if(!await ask(down?'Go back to '+t+'?':'Install '+t+'?',(down?'The board replaces '+S.fw+' with the older '+t+'. ':'')+$('#uWarn').textContent+' It restarts when it is done, in about a minute.',down?'Go back to '+t:'Install '+t,down))return;
 busy(btn,async()=>{const seq=S.updates.seq;await api('/api/install',{tag:t});
  updating('Updating…','Downloading '+t+' from GitHub and installing it. The board restarts by itself: about a minute. Don\'t unplug it. This page reloads by itself.',seq)})};
$('#bFw').onclick=e=>{const f=$('#fwFile').files[0];if(!f)return toast('Choose a .bin file first.',1);const b=e.currentTarget,bar=$('#fwBar');b.disabled=true;bar.hidden=false;
 const x=new XMLHttpRequest();x.open('POST','/api/firmware');x.setRequestHeader('X-HM','1');x.upload.onprogress=v=>{if(v.lengthComputable)bar.firstChild.style.width=(v.loaded/v.total*100)+'%'};
 x.onload=()=>{let j={};try{j=JSON.parse(x.responseText)}catch(_){}b.disabled=false;if(x.status==200&&j.ok)over('Installed','The board restarts. This page reloads in 25 seconds.',25000);else{bar.hidden=true;toast(j.error||'Not installed',1)}};
 x.onerror=()=>{b.disabled=false;bar.hidden=true;toast('The upload failed.',1)};const fd=new FormData();fd.append('firmware',f,f.name);x.send(fd)};

$('#bPass').onclick=e=>{const c=$('#pCur').value,a=$('#pNew').value,b=$('#pAgain').value;
 if(a.length<6)return toast('Use at least 6 characters.',1);if(a!==b)return toast('The two new passwords are different.',1);
 busy(e.currentTarget,async()=>{const r=await api('/api/password',{current:c,new:a});toast(r.message);FILL.access()})};

$('#bWiring').onclick=async e=>{const btn=e.currentTarget;const w=$('#sWiring').value;if(w==S.wiring)return toast('That is the wiring in use.');
 if(!await ask('Change the wiring?','The board restarts and drives the display on the other pins. With the wrong choice the display stays dark until you change it back.','Save and restart'))return;
 busy(btn,async()=>{await api('/api/wiring',{wiring:w});over('Restarting…','This page reloads in 20 seconds.',20000)})};
$('#bFactory').onclick=async e=>{const btn=e.currentTarget;if(!await ask('Factory reset?','Every setting is erased: Wi-Fi, devices and the password. The board restarts into its setup hotspot.','Erase everything',1,'ERASE'))return;
 busy(btn,async()=>{await api('/api/factory',{confirm:'ERASE'});over('Erasing…','The board restarts into its setup hotspot HealthMon-'+S.tag+' (password healthmon).',0)})};

(async()=>{try{INFO=await api('/api/info')}catch(e){}guide();try{await load();showApp()}catch(e){if(e.code!=='login'&&e.code!=='set_password')auth('login')}})();
</script>
</body>
</html>
)HTML";
