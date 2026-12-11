#pragma once

// Served at GET /. Dark ASA-style mirror of the TFT panel + XY plot.
static const char WEB_PAGE[] PROGMEM = R"HTML(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8"/>
<meta name="viewport" content="width=device-width,initial-scale=1"/>
<title>ASA Component Tester</title>
<style>
:root{--bg:#050505;--panel:#0c0c0c;--grid:#0a3a0a;--axis:#0e5a0e;--text:#c0c0c0;--hi:#00e0ff;--dim:#666;--hold:#ff8c00;--clip:#ffe000}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--text);font:14px/1.35 Consolas,Menlo,monospace}
header{display:flex;justify-content:space-between;align-items:baseline;padding:10px 16px;background:#102030;border-bottom:1px solid #1a3a4a}
header h1{margin:0;font-size:18px;color:var(--hi);letter-spacing:.04em}
header .meta{color:var(--dim);font-size:12px}
main{display:flex;flex-wrap:wrap;gap:16px;padding:16px;max-width:960px;margin:0 auto}
.scope{flex:1 1 360px;min-width:280px}
.side{flex:0 1 240px;min-width:200px}
canvas{width:100%;height:auto;background:#000;border:1px solid var(--axis);display:block}
.card{background:var(--panel);border:1px solid #1a1a1a;padding:12px 14px;margin-bottom:12px}
.lbl{color:var(--dim);font-size:11px;text-transform:uppercase;letter-spacing:.06em}
.val{font-size:20px;color:#fff;margin:2px 0 10px}
.val.hold{color:var(--hold)}
.val.hi{color:var(--hi)}
.val.clip{color:var(--clip)}
.row{display:flex;justify-content:space-between;gap:8px;margin:4px 0}
.small{font-size:12px;color:var(--dim)}
form label{display:block;margin:8px 0 2px;color:var(--dim);font-size:11px}
input,select,button{width:100%;padding:8px;margin:0 0 6px;background:#111;color:#eee;border:1px solid #333;font:inherit}
button{cursor:pointer;background:#123;border-color:#246;color:var(--hi)}
button:hover{background:#184}
#toast{min-height:1.2em;color:var(--hi);font-size:12px}
</style>
</head>
<body>
<header>
  <h1>ASA</h1>
  <div class="meta">Analogsignature Component Tester &middot; <span id="fw">FW</span></div>
</header>
<main>
  <section class="scope">
    <canvas id="xy" width="400" height="400"></canvas>
    <p class="small">X = V &nbsp; Y = I &nbsp; unpowered parts only</p>
  </section>
  <aside class="side">
    <div class="card">
      <div class="lbl">Mode</div>
      <div class="val" id="mode">RUN</div>
      <div class="lbl">Frequency</div>
      <div class="val hi" id="freq">--</div>
      <div class="lbl">SW1 range</div>
      <div class="val" id="range">--</div>
      <div class="lbl">Vpp</div>
      <div class="val" id="vpp">--</div>
      <div class="lbl">Ipp</div>
      <div class="val" id="ipp">--</div>
      <div class="lbl">Phase</div>
      <div class="val" id="phase">--</div>
      <div class="lbl">Kind</div>
      <div class="val hi" id="kind">--</div>
      <div id="detail" class="small"></div>
      <div id="over" class="val clip" style="display:none">OVERLOAD</div>
    </div>
    <div class="card">
      <div class="lbl">WiFi</div>
      <div class="row"><span>Mode</span><span id="wmode">--</span></div>
      <div class="row"><span>IP</span><span id="wip">--</span></div>
      <div class="row"><span>SSID</span><span id="wssid">--</span></div>
      <div id="toast"></div>
      <form id="wform" onsubmit="return saveWifi(event)">
        <label>Enable</label>
        <select id="wen"><option value="1">on</option><option value="0">off</option></select>
        <label>Mode</label>
        <select id="wsel"><option value="ap">AP</option><option value="sta">Station</option></select>
        <label>Station SSID</label>
        <input id="ssid" maxlength="32" autocomplete="off"/>
        <label>Station password</label>
        <input id="pass" type="password" maxlength="64" autocomplete="off"/>
        <button type="submit">Save WiFi</button>
      </form>
      <p class="small">AP default: ASA-Tester / asa12345<br/>Open http://&lt;IP&gt;/</p>
    </div>
  </aside>
</main>
<script>
const cv=document.getElementById('xy'), ctx=cv.getContext('2d');
function drawGrid(){
  const w=cv.width,h=cv.height,cx=w/2,cy=h/2;
  ctx.fillStyle='#000'; ctx.fillRect(0,0,w,h);
  ctx.strokeStyle='#0a3a0a'; ctx.lineWidth=1;
  for(let d=1;d<=3;d++){
    const o=(w/2)*(d/4);
    ctx.beginPath(); ctx.moveTo(cx-o,1); ctx.lineTo(cx-o,h-1); ctx.stroke();
    ctx.beginPath(); ctx.moveTo(cx+o,1); ctx.lineTo(cx+o,h-1); ctx.stroke();
    ctx.beginPath(); ctx.moveTo(1,cy-o); ctx.lineTo(w-1,cy-o); ctx.stroke();
    ctx.beginPath(); ctx.moveTo(1,cy+o); ctx.lineTo(w-1,cy+o); ctx.stroke();
  }
  ctx.strokeStyle='#0e5a0e';
  ctx.beginPath(); ctx.moveTo(cx,1); ctx.lineTo(cx,h-1); ctx.stroke();
  ctx.beginPath(); ctx.moveTo(1,cy); ctx.lineTo(w-1,cy); ctx.stroke();
  ctx.strokeRect(0.5,0.5,w-1,h-1);
}
function drawTrace(pts,color,width){
  if(!pts||pts.length<2) return;
  ctx.strokeStyle=color||'#00ff66';
  ctx.lineWidth=width||2;
  ctx.beginPath();
  for(let i=0;i<pts.length;i++){
    const x=cv.width/2+pts[i][0]*(cv.width/2-6);
    const y=cv.height/2-pts[i][1]*(cv.height/2-6);
    if(i===0) ctx.moveTo(x,y); else ctx.lineTo(x,y);
  }
  ctx.stroke();
}
async function tick(){
  try{
    const s=await (await fetch('/api/status')).json();
    document.getElementById('fw').textContent=s.fw||'';
    const mode=document.getElementById('mode');
    mode.textContent=s.hold?'HOLD':'RUN';
    mode.className='val'+(s.hold?' hold':' hi');
    document.getElementById('freq').textContent=s.freq;
    document.getElementById('range').textContent='SW1 '+s.range;
    document.getElementById('vpp').textContent=s.vpp;
    document.getElementById('ipp').textContent=s.ipp;
    document.getElementById('phase').textContent=s.phase;
    const kind=document.getElementById('kind');
    kind.textContent=s.kind||'';
    kind.className='val'+(s.overload?' clip':' hi');
    document.getElementById('detail').textContent=s.detail||'';
    document.getElementById('over').style.display=s.overload?'block':'none';
    document.getElementById('wmode').textContent=s.wifiMode;
    document.getElementById('wip').textContent=s.ip;
    document.getElementById('wssid').textContent=s.ssid;
    document.getElementById('wen').value=s.wifiEn?'1':'0';
    document.getElementById('wsel').value=s.wifiAp?'ap':'sta';
    if(document.activeElement!==document.getElementById('ssid'))
      document.getElementById('ssid').value=s.staSsid||'';
    const t=await (await fetch('/api/trace')).json();
    drawGrid();
    drawTrace(t.pts,t.color,t.width);
  }catch(e){}
}
async function saveWifi(ev){
  ev.preventDefault();
  const body=new URLSearchParams({
    en:document.getElementById('wen').value,
    mode:document.getElementById('wsel').value,
    ssid:document.getElementById('ssid').value,
    pass:document.getElementById('pass').value
  });
  document.getElementById('toast').textContent='Saving...';
  try{
    const r=await fetch('/api/wifi',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body});
    const j=await r.json();
    document.getElementById('toast').textContent=j.msg||'OK';
    document.getElementById('pass').value='';
  }catch(e){document.getElementById('toast').textContent='Save failed';}
  return false;
}
drawGrid();
tick();
setInterval(tick,300);
</script>
</body>
</html>
)HTML";
