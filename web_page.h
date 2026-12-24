#pragma once
// The web page served by web.h: the same screens and functions as vld3_app.py. Self-contained: no internet needed.
const char WEB_PAGE[] PROGMEM = R"html(<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>V-LD3 Radar</title><style>
:root{color-scheme:dark}*{box-sizing:border-box}[hidden]{display:none!important}
body{margin:0;display:flex;min-height:100vh;background:#0d1117;color:#e6edf3;font:13px 'Segoe UI',system-ui,sans-serif}
nav{width:200px;flex:none;background:#010409;padding:26px 12px;display:flex;flex-direction:column;gap:4px}
h1{font-size:22px;margin:0 10px}.sub{color:#8b949e;margin:0 10px 20px;font-size:11px}.foot{margin:auto 10px 0;color:#484f58;font-size:11px}
button,input,select,textarea,.file{font:inherit;color:inherit;background:#21262d;border:1px solid #30363d;border-radius:8px;padding:7px 12px}
button{cursor:pointer}button:hover:not(:disabled){filter:brightness(1.3)}button:disabled,input:disabled{opacity:.4;cursor:default}
nav button{text-align:left;border:0;background:none;color:#8b949e;height:40px}nav button.on{background:#1f2a3a;color:#e6edf3}
button.p{background:#2f81f7;border-color:#2f81f7;color:#fff}button.bad{background:#3d1418;color:#ff7b72}
main{flex:1;min-width:0;padding:14px 16px}.c{background:#161b22;border:1px solid #30363d;border-radius:12px;padding:12px 14px;margin-bottom:10px}
h2{font-size:11px;color:#8b949e;text-transform:uppercase;margin:0 0 8px}.row{display:flex;flex-wrap:wrap;gap:6px;align-items:center;margin:6px 0}.end{margin-left:auto}
.chip{border-radius:12px;padding:4px 12px;background:#21262d;font-size:11px}.ok{background:#12301c;color:#3fb950}.warn{background:#3a2f0b;color:#e3b341}.err{background:#3d1418;color:#ff7b72}.off{color:#8b949e}
.grid{display:grid;grid-template-columns:minmax(0,1fr) 340px;gap:10px}.tiles{display:grid;grid-template-columns:repeat(4,1fr);gap:10px}
.tiles .c{text-align:center}.tiles b{font-size:18px}.tiles .live{background:#10261a;border-color:#238636;color:#3fb950}
#view{padding:2px 2px 0}canvas{display:block;width:100%;height:52vh;min-height:380px;background:#0a0e14;border-radius:10px;touch-action:none}
#view .row{padding:0 8px 4px}.mut{color:#8b949e;font-size:11px}
.x{overflow-x:auto}table{width:100%;border-collapse:collapse;text-align:center;white-space:nowrap}th{color:#8b949e;font-size:11px}td,th{padding:4px 6px}
.zr{display:flex;gap:6px;align-items:center;background:#0d1117;border:2px solid #30363d;border-radius:8px;padding:6px 8px;margin:4px 0;cursor:pointer}
.zr span:first-child{flex:1}.zr.sel{border-color:#2f81f7;background:#10233a}.zr.hit{background:#2b2608}
.two{display:grid;grid-template-columns:1fr 1fr;gap:6px;margin:8px 0}#width{flex:1;min-width:0}
.led{width:12px;height:12px;border-radius:50%;background:#3a4452}.rr b{margin-left:auto;color:#8b949e}
label.f{display:block;color:#8b949e;font-size:11px}label.f input,label.f select{display:block;width:100%;max-width:360px;margin:2px 0 8px;background:#0d1117;font-size:13px}
textarea,pre{width:100%;background:#0d1117;font:12px Consolas,monospace;overflow:auto;border:1px solid #30363d;border-radius:8px;padding:8px}
textarea{height:65vh;color:#a5d6ff}pre{height:42vh;color:#9fb3c8;white-space:pre-wrap;margin:4px 0}
progress{width:100%;height:10px;accent-color:#2f81f7}.kv{display:grid;grid-template-columns:130px 1fr;gap:4px}.kv span{color:#8b949e}
.sw{display:flex;align-items:center;gap:8px;margin:auto 10px 8px;color:#8b949e;font-size:11px;cursor:pointer}.sw+.foot{margin-top:0}
.sw input{appearance:none;width:34px;height:18px;padding:0;margin:0;border-radius:9px;position:relative;cursor:pointer}
.sw input::after{content:'';position:absolute;top:2px;left:2px;width:12px;height:12px;border-radius:50%;background:#8b949e;transition:left .15s}
.sw input:checked{background:#2f81f7}.sw input:checked::after{left:18px;background:#fff}
@media(max-width:1000px){.grid{grid-template-columns:1fr}}
@media(max-width:700px){body{display:block}.sw{width:100%;margin:6px 10px 0}nav{width:auto;flex-direction:row;flex-wrap:wrap;padding:8px}h1{width:100%}.sub{display:none}.foot{width:100%;margin:4px 10px}.tiles{grid-template-columns:1fr 1fr}main{padding:8px}}
</style></head><body>
<nav><h1>V-LD3 Radar</h1><p class="sub">Radar control</p>
<button data-p="radar" class="on">◎&nbsp; Radar</button><button data-p="config">⚙&nbsp; Config</button><button data-p="device">▤&nbsp; Device &amp; log</button><button data-p="flash"><svg width="10" height="13" viewBox="0 0 10 14" fill="currentColor"><path d="M6 0 0 8h4l-1 6 7-9H6z"/></svg>&nbsp; Flash firmware</button><button data-p="wifi">◉&nbsp; Wi-Fi</button>
<label class="sw"><input type="checkbox" id="lm">Light mode</label>
<span class="foot">Wi-Fi link<br>Developed by Leffyz15</span></nav>
<main>
<div class="c row"><button class="p" id="con">Connect</button><button class="bad" id="dis">Disconnect</button>
<span class="end chip off" id="conn">offline</span><span class="chip off" id="state">radar: -</span><span class="chip err" id="fchip" hidden></span></div>

<section id="radar"><div class="grid"><div>
<div class="tiles"><div class="c" id="dett"><h2>Detection</h2><b id="det">NO HUMAN</b></div><div class="c"><h2>Direction</h2><b id="dir">-</b></div><div class="c"><h2>Angle</h2><b id="ang">-</b></div><div class="c"><h2>Speed</h2><b id="spd">-</b></div></div>
<div class="c" id="view"><canvas id="cv"></canvas><div class="row">
<label style="color:#58a6ff"><input type="checkbox" id="v1" checked> Human</label><label style="color:#f0883e"><input type="checkbox" id="v-1" checked> Non-Human</label><label style="color:#db61a2"><input type="checkbox" id="v0" checked> Unknown</label>
<span class="end mut" id="info"></span><button id="fit">Fit</button><button id="zo">−</button><button id="zi">+</button></div></div>
<div class="c x"><h2>Targets</h2><table><thead><tr><th>ID<th>X (m)<th>Y (m)<th>Dist (m)<th>Speed (km/h)<th>Radial (m/s)<th>Human %<th>Votes<th>Class</tr></thead><tbody id="tb"></tbody></table></div></div>
<div>
<div class="c"><h2>Roads &amp; zones</h2><div id="zs"></div>
<div class="two"><button class="p" id="bdraw">Draw road</button><button id="bzr">Reset zone</button><button id="bdel">Delete road</button><button class="bad" id="ball">Clear all</button></div>
<div class="row"><span class="mut" id="wl">Road width</span><input type="range" id="width" min="1" max="12" step="0.5" value="3"><span id="wv">-</span></div>
<label><input type="checkbox" id="flip"> Mirror left / right</label><p class="mut" id="hint" style="white-space:pre-line"></p></div>
<div class="c"><h2>Relays</h2><div id="rl"></div><p id="why" style="color:#ff7b72;margin:4px 0 0"></p></div>
<div class="c"><h2>Radar control</h2><div class="two"><button class="p" id="apply">Send config</button><button id="reset">Reset radar</button></div></div>
</div></div></section>

<section id="config" class="c" hidden><h2>Radar config file (stored on the ESP32)</h2><div class="row">
<button id="cl">Load from ESP32</button><button id="ci">Import file…</button><button id="ce">Export file…</button><button id="cd">Restore default</button>
<label class="end"><input type="checkbox" id="ca" checked> Send to radar after saving</label><button class="p" id="cs">Save to ESP32</button></div>
<p class="mut" id="cinfo">Not loaded yet. Connect, then press “Load from ESP32”.</p>
<input type="file" id="cf" accept=".cfg,.txt" hidden><textarea id="cfg" wrap="off" spellcheck="false"></textarea></section>

<section id="device" class="c" hidden><h2>Device</h2><div class="kv" id="kv"></div><p><button id="restart">Restart ESP32</button></p><h2>Log</h2><pre id="log"></pre></section>

<section id="flash" class="c" hidden><h2>Flash ESP32 firmware over Wi-Fi</h2>
<p class="mut">In the Arduino IDE use Sketch &gt; Export Compiled Binary, then pick the file ending in .ino.bin (the app only, not .merged.bin). Keep this page open and the ESP32 powered until it finishes.</p>
<div class="row"><input type="file" id="fwf" accept=".bin"></div>
<div class="row"><button class="p" id="fwgo"><svg width="10" height="13" viewBox="0 0 10 14" fill="currentColor"><path d="M6 0 0 8h4l-1 6 7-9H6z"/></svg> Flash firmware</button><button class="bad" id="fwx" disabled>Cancel</button></div>
<progress id="fwbar" max="100" value="0"></progress><p id="fwst" class="mut">Ready.</p><pre id="fwlog"></pre></section>

<section id="wifi" hidden>
<div class="c"><h2>Access point (the ESP32's own network)</h2><p id="api">Not connected</p>
<label class="f">Network name<input id="an" maxlength="32"></label><label class="f">New password (8 to 63 characters)<input id="ap" type="password" maxlength="63"></label><button class="p" id="as">Save access point</button></div>
<div class="c"><h2>Router (2.4 GHz)</h2><p id="sti">-</p>
<label class="f">Available networks<select id="nets"><option value="">Press Scan networks first</option></select></label><label class="f">Network name<input id="sn" maxlength="32"></label><label class="f">Password<input id="sp" type="password" maxlength="63"></label>
<div class="row"><button class="p" id="ss">Connect to router</button><button id="scan">Scan networks</button><button class="bad" id="forget">Forget router</button></div><p class="mut" id="wmsg"></p></div></section>
</main>
<script>
const $=i=>document.getElementById(i),N={1:'Human','-1':'Non-Human',0:'Unknown'},C={1:'#58a6ff','-1':'#f0883e',0:'#db61a2'};
const MAXR=50,FITR=20,MINL=1,WDEF=3,WMIN=1,WMAX=12,MINZ=.5,hyp=Math.hypot;
const mk=i=>({id:i,hidden:false,a:null,b:null,w:WDEF,s0:.1,s1:.9,u0:-.8,u1:.8});
const roads=[mk(1),mk(2)];
let ws=null,nid=0,wait={},on=false,manual=false,retry=null,rxAt=0,last=null,spd={},bi={};
let sel=1,flip=false,drawMode=false,line=null,drag=null,push=null,sc=10,cx=0,cy=0,cw=0,ch=0;

/* ---- link ---- */
const esc=s=>s.replace(/\\/g,'\\\\').replace(/\r/g,'').replace(/\n/g,'\\n'),unesc=s=>s.replace(/\\([\\n])/g,(m,c)=>c=='n'?'\n':c);
function log(m){const l=$('log'),end=l.scrollTop+l.clientHeight>=l.scrollHeight-20;l.textContent=(l.textContent+m+'\n').split('\n').slice(-600).join('\n');if(end)l.scrollTop=l.scrollHeight}
function req(c,a,cb,err){if(!ws||ws.readyState!=1)return false;wait[++nid]=[cb,err];ws.send(nid+' '+c+(a?' '+esc(a):''));return true}
function chip(id,t,k){const e=$(id);e.textContent=t;e.className=(id=='conn'?'end ':'')+'chip '+(k||'off')}
function buttons(){$('con').disabled=!!ws;$('dis').disabled=!ws}
function connect(){if(ws)return;manual=false;clearTimeout(retry);chip('conn','connecting…','warn');
const s=ws=new WebSocket('ws://'+location.host+'/ws');rxAt=Date.now();buttons();draw();
s.onopen=()=>req('hello','',p=>{on=true;chip('conn','connected','ok');try{bi=JSON.parse(p)}catch(e){}zonesGet();status();wifiGet(true);cfgLoad();draw()});
s.onclose=()=>{if(ws===s)drop()};
s.onmessage=e=>{if(ws!==s)return;rxAt=Date.now();const m=e.data,t=m.slice(2);
if(m[0]=='F'){try{frame(JSON.parse(t))}catch(x){console.error(x)}}
else if(m[0]=='L')log(t);
else if(m[0]=='S'){const n=JSON.parse(t).filter(x=>x);const u=[...new Set(n)];$('nets').replaceChildren(new Option(u.length?'Choose a network':'No networks found',''),...u.map(x=>new Option(x,x)));$('wmsg').textContent=u.length+' networks found. Pick one from the list.'}
else if(m[0]=='@'){const p=m.trim().split(' '),i=p[0].slice(1),f=wait[i]||[];delete wait[i];const v=unesc(p.slice(2).join(' '));
if(p[1]=='ok'){if(f[0])f[0](v)}else{log('ESP32: '+v);if(f[1])f[1](v)}}}}
function drop(){const s=ws;ws=null;on=false;wait={};if(s)s.close();chip('conn','offline');chip('state','radar: -');$('fchip').hidden=true;buttons();frame(null);
clearTimeout(retry);if(!manual)retry=setTimeout(connect,2000)}
$('con').onclick=connect;$('dis').onclick=()=>{manual=true;drop()};

/* ---- geometry (same as the desktop app) ---- */
const rnd=p=>[Math.round(p[0]*100)/100,Math.round(p[1]*100)/100];
function rframe(a,b,w){const dx=b[0]-a[0],dy=b[1]-a[1],L=hyp(dx,dy)||1e-6;return{L,d:[dx/L,dy/L],n:[-dy/L,dx/L],h:w/2}}
const rpt=(a,f,s,u)=>[a[0]+f.d[0]*s*f.L+f.n[0]*u*f.h,a[1]+f.d[1]*s*f.L+f.n[1]*u*f.h];
const roadPoly=(a,b,w)=>{const f=rframe(a,b,w);return[rpt(a,f,0,1),rpt(a,f,1,1),rpt(a,f,1,-1),rpt(a,f,0,-1)]};
const zoneQuad=r=>{const f=rframe(r.a,r.b,r.w);return[rpt(r.a,f,r.s0,r.u1),rpt(r.a,f,r.s1,r.u1),rpt(r.a,f,r.s1,r.u0),rpt(r.a,f,r.s0,r.u0)]};
const inView=p=>p[1]>=0&&hyp(p[0],p[1])<=MAXR;
const geomOk=(a,b,w)=>hyp(b[0]-a[0],b[1]-a[1])>=MINL&&w>=WMIN&&roadPoly(a,b,w).every(inView);
function inPoly(p,x,y){let n=false;for(let i=0,j=p.length-1;i<p.length;j=i++){const[a,b]=p[i],[c,d]=p[j];if((b>y)!=(d>y)&&x<(c-a)*(y-b)/(d-b)+a)n=!n}return n}
function clampMove(pts,dx,dy){const ok=f=>pts.every(p=>p[1]+dy*f>=0&&hyp(p[0]+dx*f,p[1]+dy*f)<=MAXR);if(ok(1))return[dx,dy];let lo=0,hi=1;for(let i=0;i<30;i++){const m=(lo+hi)/2;ok(m)?lo=m:hi=m}return[dx*lo,dy*lo]}
const selRoad=()=>roads.find(r=>r.id==sel),partner=r=>roads.find(q=>q!==r&&q.a);
const mid=r=>[(r.a[0]+r.b[0])/2,(r.a[1]+r.b[1])/2];
function sideTo(r,p){const f=rframe(r.a,r.b,r.w),m=mid(r),q=mid(p);return(q[0]-m[0])*f.n[0]+(q[1]-m[1])*f.n[1]>=0?1:-1}
function snap(a,b,w,pw,side){const f=rframe(a,b,w),o=side*(w+pw)/2,mv=p=>rnd([p[0]+f.n[0]*o,p[1]+f.n[1]*o]);return[mv(a),mv(b)]}
function reshape(r,a,b,w){const p=partner(r),side=p?sideTo(r,p):0,na=rnd(a),nb=rnd(b),nw=Math.round(w*100)/100;let q;
if(p){q=snap(na,nb,nw,p.w,side);if(!geomOk(q[0],q[1],p.w))return false}
if(!geomOk(na,nb,nw))return false;r.a=na;r.b=nb;r.w=nw;if(p){p.a=q[0];p.b=q[1]}return true}
function setWidth(r,w){const p=partner(r),f=rframe(r.a,r.b,r.w),h=p?-sideTo(r,p)*(w-r.w)/2:0,mv=q=>[q[0]+f.n[0]*h,q[1]+f.n[1]*h];return reshape(r,mv(r.a),mv(r.b),w)}
const handleKeys=r=>{const p=partner(r),s=p?sideTo(r,p):0;return['a','b',...(s==1?['wr']:s==-1?['wl']:['wl','wr'])]};
function handles(r){const f=rframe(r.a,r.b,r.w),o=18/sc,m=mid(r),k=f.h+o;return{a:[r.a[0]-f.d[0]*o,r.a[1]-f.d[1]*o],b:[r.b[0]+f.d[0]*o,r.b[1]+f.d[1]*o],wl:[m[0]+f.n[0]*k,m[1]+f.n[1]*k],wr:[m[0]-f.n[0]*k,m[1]-f.n[1]*k]}}

/* ---- live frame ---- */
const counts=t=>last.cu?t.cls!=-1:t.cls==1;
const inAny=t=>roads.some(r=>r.a&&inPoly(zoneQuad(r),t.x,t.y));
const speedShown=t=>counts(t)&&roads.some(r=>r.a&&inPoly(roadPoly(r.a,r.b,r.w),t.x,t.y));
const zoneHuman=r=>!!last&&!!r.a&&last.t.some(t=>counts(t)&&inPoly(zoneQuad(r),t.x,t.y));
const azim=t=>Math.atan2(flip?-t.x:t.x,t.y)*180/Math.PI;
function frame(d){last=d;const seen={};
if(d){d.t.forEach(t=>{const raw=hyp(t.vx||0,t.vy||0),o=spd[t.id];let v=o===undefined?raw:o+.5*(raw-o);if(v<.15)v=0;seen[t.id]=v;t.kmh=v*3.6});
chip('state','radar: '+d.state,{running:'ok',configuring:'warn',error:'err',stopped:'warn'}[d.state])}
spd=seen;
const h=d?d.t.filter(t=>counts(t)&&inAny(t)):[];
$('det').textContent=h.length?'HUMAN DETECTED':d&&d.age>2000&&d.state=='running'?'NO DATA':'NO HUMAN';$('dett').className='c'+(h.length?' live':'');
const up=h.some(t=>t.vy>.1),dn=h.some(t=>t.vy<-.1);
$('dir').textContent=!h.length?'-':up&&dn?'Both':up?'Moving away':dn?'Approaching':'Still';
let a='-';if(h.length){if(h.some(t=>azim(t)<0)&&h.some(t=>azim(t)>=0))a='Left + Right';else{const v=azim(h.reduce((p,q)=>hyp(p.x,p.y)<=hyp(q.x,q.y)?p:q));a=Math.abs(v)<5?'Center':(v<0?'Left ':'Right ')+Math.trunc(Math.abs(v))+'°'}}
$('ang').textContent=a;
const sp=d?d.t.filter(speedShown):[];$('spd').textContent=sp.length?Math.max(...sp.map(t=>t.kmh)).toFixed(1)+' km/h':'-';
$('info').textContent=d?'frame '+d.f+' · '+d.pts+' points':'';
$('tb').innerHTML=d?d.t.map(t=>'<tr style="color:'+C[t.cls]+'"><td>'+[t.id,t.x.toFixed(2),t.y.toFixed(2),hyp(t.x,t.y).toFixed(2),speedShown(t)?t.kmh.toFixed(1):'-',t.vr.toFixed(2),t.ph<0?'-':Math.round(t.ph*100),(t.votes<0?'':'+')+t.votes+' ('+t.n+'/5)',N[t.cls]+(inAny(t)?' • in zone':'')].join('<td>')).join(''):'';
relays(d);rows();draw()}
function relays(d){$('rl').innerHTML=['Relay 1 · Zone 1','Relay 2 · Zone 2','Relay 3 · Fault'].map((n,i)=>{const v=d&&d.rl[i],col=!d?'':v?'#3fb950':i==2?'#f85149':'';
const t=!d?'-':i<2?(v?'ON':'OFF'):(v?'OK':'FAULT');return'<div class="row rr"><i class="led" style="background:'+col+'"></i>'+n+'<b style="color:'+col+'">'+t+'</b></div>'}).join('');
const f=d&&d.fault;$('why').textContent=f?'Fault: '+d.why:'';$('fchip').hidden=!f;if(f)$('fchip').textContent='FAULT: '+d.why}

/* ---- canvas ---- */
const cv=$('cv'),g=cv.getContext('2d');
const fitScale=r=>Math.max(1,Math.min(cw/2-24,ch-36))/r;
function fit(){sc=fitScale(FITR);cx=cw/2;cy=ch-18;draw()}
new ResizeObserver(()=>{const w=cv.clientWidth,h=cv.clientHeight;if(!w||!h)return;const k=devicePixelRatio||1;cv.width=w*k;cv.height=h*k;g.setTransform(k,0,0,k,0,0);
if(cw){const q=w/cw;sc*=q;cx*=q;cy+=h-ch;cw=w;ch=h;draw()}else{cw=w;ch=h;fit()}}).observe(cv);
function zoomAt(px,py,f){const ns=Math.min(fitScale(1.5),Math.max(fitScale(MAXR)*.6,sc*f)),k=ns/sc;cx=px-(px-cx)*k;cy=py-(py-cy)*k;sc=ns;draw()}
const S=p=>[cx+(flip?-p[0]:p[0])*sc,cy-p[1]*sc];
function path(pts,close){g.beginPath();pts.forEach((p,i)=>i?g.lineTo(...p):g.moveTo(...p));if(close)g.closePath()}
function paint(fill,stroke,w,dash){if(fill){g.fillStyle=fill;g.fill()}if(stroke){g.strokeStyle=stroke;g.lineWidth=w||1;g.setLineDash(dash||[]);g.stroke();g.setLineDash([])}}
function dot(p,r,fill,stroke,w,dash){g.beginPath();g.arc(p[0],p[1],r,0,7);paint(fill,stroke,w,dash)}
function box(p,fill,stroke){g.beginPath();g.rect(p[0]-6,p[1]-6,12,12);paint(fill,stroke,2)}
function text(s,x,y,col,font,al){g.fillStyle=col;g.font=font||'11px sans-serif';g.textAlign=al||'left';g.fillText(s,x,y)}
function draw(){if(!cw)return;g.clearRect(0,0,cw,ch);
const step=[.5,1,2,5,10,20].find(v=>v*sc>=60)||20;
for(let r=step;r<=MAXR+1e-6;r+=step){g.beginPath();g.arc(cx,cy,r*sc,Math.PI,2*Math.PI);paint(null,'#1c2430');text(r+' m',cx+6,cy-r*sc-3,'#4d5a6b')}
for(let a=-90;a<=90;a+=30){const q=a*Math.PI/180,s=Math.sin(q),c=Math.cos(q);path([[cx,cy],[cx+MAXR*s*sc,cy-MAXR*c*sc]]);paint(null,'#1c2430');
text((flip?-a:a)+'°',cx+FITR*1.04*s*sc,cy-FITR*1.04*c*sc-8,'#4d5a6b',0,'center')}
const vis=roads.filter(r=>r.a&&!r.hidden);
vis.forEach(r=>{path(roadPoly(r.a,r.b,r.w).map(S),1);paint('#111c2b',r.id==sel?'#58a6ff':'#3d4b5e',r.id==sel?2:1,[7,4])});
vis.forEach(r=>{const hum=zoneHuman(r),s=r.id==sel,q=zoneQuad(r);path(q.map(S),1);paint(hum?'#3d3410':'#12281c',hum?'#e3b341':s?'#3fb950':'#2c6b44',s||hum?2.5:1.5);
const p=S([q.reduce((t,v)=>t+v[0],0)/4,q.reduce((t,v)=>t+v[1],0)/4]);text('ZONE '+r.id,p[0],p[1]+4,hum?'#e3b341':'#4f9a6c','bold 12px sans-serif','center')});
if(last)last.t.forEach(t=>{if(!$('v'+t.cls).checked||t.y<0||hyp(t.x,t.y)>MAXR)return;const p=S([t.x,t.y]),col=C[t.cls];
dot(p,13,null,col,1,[2,3]);dot(p,7,col,inAny(t)?'#fff':col,2);text(t.id+(speedShown(t)?'  '+t.kmh.toFixed(0)+' km/h':''),p[0]+17,p[1]+3,'#c9d1d9','bold 12px sans-serif')});
if(line){const[a,b]=line;if(hyp(b[0]-a[0],b[1]-a[1])>.05){path(roadPoly(a,b,WDEF).map(S),1);paint('#111c2b')}
path([S(a),S(b)]);paint(null,'#2f81f7',2,[6,4]);dot(S(a),6,'#e3b341','#000');dot(S(b),6,'#e3b341','#000')}
g.beginPath();g.arc(cx,cy,16,Math.PI,2*Math.PI);paint('#21262d','#58a6ff',2);dot([cx,cy],3,'#58a6ff');
const sr=selRoad();if(sr&&sr.a&&!sr.hidden){const hp=handles(sr),f=rframe(sr.a,sr.b,sr.w),m=mid(sr),
root={a:sr.a,b:sr.b,wl:[m[0]+f.n[0]*f.h,m[1]+f.n[1]*f.h],wr:[m[0]-f.n[0]*f.h,m[1]-f.n[1]*f.h]};
handleKeys(sr).forEach(k=>{path([S(root[k]),S(hp[k])]);paint(null,'#2f81f7',1.5);const fill=drag&&drag.k==k?'#2f81f7':'#0a0e14';
k.length==1?dot(S(hp[k]),7,fill,'#2f81f7',2):box(S(hp[k]),fill,'#2f81f7')});
zoneQuad(sr).forEach((p,i)=>box(S(p),drag&&drag.zi===i?'#3fb950':'#fff','#3fb950'))}
if(!on||!last){const m=on?['Waiting for radar data…','The radar is starting or the config is being sent.']:ws?['Connecting…','Waiting for the ESP32 to answer.']:['Not connected','Press Connect.'];
text(m[0],cw/2,ch*.42,'#c9d1d9','bold 22px sans-serif','center');text(m[1],cw/2,ch*.42+28,'#6e7681','13px sans-serif','center')}}

/* ---- road editing: mouse and touch ---- */
const pos=e=>{const b=cv.getBoundingClientRect();return[e.clientX-b.left,e.clientY-b.top]};
const raw=p=>[(flip?-1:1)*(p[0]-cx)/sc,(cy-p[1])/sc];
function clamped(p){let x=(p[0]-cx)/sc,y=Math.max(0,(cy-p[1])/sc);const r=hyp(x,y);if(r>MAXR){x*=MAXR/r;y*=MAXR/r}return[flip?-x:x,y]}
const near=(p,q)=>{const s=S(q);return hyp(p[0]-s[0],p[1]-s[1])<=14};
function hitZone(p){const r=selRoad();return r&&r.a&&!r.hidden?zoneQuad(r).findIndex(q=>near(p,q)):-1}
function hitRoadHandle(p){const r=selRoad();if(!r||!r.a||r.hidden)return null;const h=handles(r);return handleKeys(r).find(k=>near(p,h[k]))}
function roadAt(p){const[x,y]=raw(p),hit=roads.filter(r=>r.a&&!r.hidden&&inPoly(roadPoly(r.a,r.b,r.w),x,y));return hit.find(r=>r.id==sel)||hit[hit.length-1]}
function select(i){sel=i;rows();ui();draw()}
const fingers=new Map();let pinch=0;
cv.onpointerdown=e=>{cv.setPointerCapture(e.pointerId);const p=pos(e);fingers.set(e.pointerId,p);
if(fingers.size>1){line=null;drag=null;const[a,b]=[...fingers.values()];pinch=hyp(a[0]-b[0],a[1]-b[1]);draw();return}
const zi=hitZone(p);if(zi>=0){const r=selRoad();drag={kind:'zone',r,zi,init:[r.s0,r.s1,r.u0,r.u1]};return}
const k=hitRoadHandle(p);if(k){const r=selRoad();drag={kind:'rh',r,k,p:partner(r),init:[r.a,r.b,r.w],p0:raw(p)};return}
const road=drawMode?null:roadAt(p);
if(road){if(road.id!=sel)select(road.id);const q=partner(road);drag={kind:'move',r:road,p:q,start:p,a0:road.a,b0:road.b,pa0:q&&q.a,pb0:q&&q.b,moved:false};return}
if(drawMode){const a=clamped(p);line=[a,a];drag={kind:'line'};return}
drag={kind:'pan',start:p,cx0:cx,cy0:cy,moved:false}};
cv.onpointermove=e=>{const p=pos(e);if(fingers.has(e.pointerId))fingers.set(e.pointerId,p);
if(fingers.size>1){const[a,b]=[...fingers.values()],d=hyp(a[0]-b[0],a[1]-b[1]);if(pinch&&d)zoomAt((a[0]+b[0])/2,(a[1]+b[1])/2,d/pinch);pinch=d;return}
const d=drag;if(!d){cv.style.cursor=hitZone(p)>=0||hitRoadHandle(p)?'pointer':roadAt(p)?'move':drawMode?'crosshair':'default';return}
if(d.kind=='zone'){const r=d.r,q=raw(p),f=rframe(r.a,r.b,r.w),dx=q[0]-r.a[0],dy=q[1]-r.a[1],
s=Math.min(1,Math.max(0,(dx*f.d[0]+dy*f.d[1])/f.L)),u=Math.min(1,Math.max(-1,(dx*f.n[0]+dy*f.n[1])/f.h)),ms=MINZ/f.L,mu=MINZ/f.h,[s0,s1,u0,u1]=d.init,i=d.zi;
if(i==0||i==3)r.s0=Math.max(0,Math.min(s,s1-ms));if(i==1||i==2)r.s1=Math.min(1,Math.max(s,s0+ms));
if(i<2)r.u1=Math.min(1,Math.max(u,u0+mu));else r.u0=Math.max(-1,Math.min(u,u1-mu))}
else if(d.kind=='rh'){const o=d.init,q=raw(p),m=[q[0]-d.p0[0],q[1]-d.p0[1]];let[a,b,w]=o;
if(d.k=='a')a=[a[0]+m[0],a[1]+m[1]];else if(d.k=='b')b=[b[0]+m[0],b[1]+m[1]];
else{const f=rframe(o[0],o[1],o[2]),pr=m[0]*f.n[0]+m[1]*f.n[1],sg=d.k=='wl'?1:-1;
w=Math.min(WMAX,Math.max(WMIN,o[2]+(d.p?1:2)*sg*pr));
if(d.p){const h=sg*(w-o[2])/2,mv=v=>[v[0]+f.n[0]*h,v[1]+f.n[1]*h];a=mv(a);b=mv(b)}}
if(reshape(d.r,a,b,w))ui()}
else if(d.kind=='line')line=[line[0],clamped(p)];
else{const dx=p[0]-d.start[0],dy=p[1]-d.start[1];if(hyp(dx,dy)>4)d.moved=true;if(!d.moved)return;
if(d.kind=='pan'){cx=d.cx0+dx;cy=d.cy0+dy}
else{const r=d.r,q=d.p,pts=roadPoly(d.a0,d.b0,r.w).concat(q?roadPoly(d.pa0,d.pb0,q.w):[]),[mx,my]=clampMove(pts,dx/sc*(flip?-1:1),-dy/sc),mv=v=>rnd([v[0]+mx,v[1]+my]);
r.a=mv(d.a0);r.b=mv(d.b0);if(q){q.a=mv(d.pa0);q.b=mv(d.pb0)}}}
draw()};
cv.onpointerup=cv.onpointercancel=e=>{fingers.delete(e.pointerId);pinch=0;const d=drag;drag=null;if(!d)return;
if(d.kind=='zone'||d.kind=='rh'||(d.kind=='move'&&d.moved))pushZones();
else if(d.kind=='line'){const[a,b]=line;line=null;if(hyp(b[0]-a[0],b[1]-a[1])>=MINL)commit(a,b);else hint('That line is too short. Drag at least '+MINL+' m.')}
else if(d.kind=='pan'&&!d.moved&&sel!==null)select(null);
rows();draw()};
cv.addEventListener('wheel',e=>{e.preventDefault();zoomAt(...pos(e),e.deltaY<0?1.15:1/1.15)},{passive:false});
cv.ondblclick=fit;$('fit').onclick=fit;$('zi').onclick=()=>zoomAt(cw/2,ch/2,1.4);$('zo').onclick=()=>zoomAt(cw/2,ch/2,1/1.4);
['v1','v-1','v0'].forEach(i=>$(i).onchange=draw);
addEventListener('keydown',e=>{if(e.key!='Escape')return;if(line){line=null;drag=null}else if(drawMode)drawMode=false;else if(sel!==null)return select(null);ui();hint();draw()});

/* ---- roads panel ---- */
function commit(a,b){const free=roads.find(r=>!r.a);
if(!free||roads.some(r=>r.a))return hint('A road is already drawn. Press + Add to add the second one beside it.');
let w=WDEF;while(w>=WMIN&&!geomOk(rnd(a),rnd(b),w))w-=.5;
if(w<WMIN)return hint('That road would reach outside the radar view. Draw it further from the edge.');
Object.assign(free,mk(free.id),{a:rnd(a),b:rnd(b),w});drawMode=false;select(free.id);pushZones();hint(' Road '+free.id+' created with its zone inside.')}
function addRoad(){const base=roads.find(r=>r.a),free=roads.find(r=>!r.a);
if(!base)return hint('Draw the first road before adding another one.');
if(!free)return hint('Both roads are already added.');
const nx=rframe(base.a,base.b,base.w).n[0]*(flip?-1:1),pref=nx<-.001?1*-1:1;
for(const side of[pref,-pref])for(let w=base.w;w>=WMIN;w-=.5){const[a,b]=snap(base.a,base.b,base.w,w,side);
if(geomOk(a,b,w)){Object.assign(free,mk(free.id),{a,b,w:Math.round(w*100)/100});select(free.id);pushZones();return hint('Road '+free.id+' added beside Road '+base.id+'. The two roads are joined and move together.')}}
hint('There is no room beside the road inside the radar view. Move it or make it narrower.')}
function hint(pre){const n=roads.filter(r=>r.a).length;
let t=!n?'Press Draw road, then drag ONE line on the radar view. A road with its zone inside appears.':n==2?'The two roads move together. Blue handles change length and width, white squares resize the zone. Select a road to use the width slider.':'Drag the road to move it. Round handle = length/direction, square = width, white squares = zone size. Press + Add for the second road.';
if(drawMode)t+=' Drawing is on: drag on empty space.';$('hint').textContent=(pre?pre.trim()+'\n':'')+t}
function rows(){roads.forEach(r=>{let e=$('z'+r.id);
if(!e){e=document.createElement('div');e.id='z'+r.id;e.innerHTML='<span>Road '+r.id+' → Zone '+r.id+'</span><span class="mut"></span><button class="p">+ Add</button><button></button>';
e.onclick=()=>select(r.id);const[add,hide]=e.querySelectorAll('button');add.onclick=v=>{v.stopPropagation();addRoad()};hide.onclick=v=>{v.stopPropagation();r.hidden=!r.hidden;rows();draw()};$('zs').append(e)}
const hit=!!last&&!!r.a&&!!last.z[r.id-1],other=roads.some(q=>q!==r&&q.a),[,st,add,hide]=e.children;
e.className='zr'+(r.id==sel?' sel':'')+(hit?' hit':'');
st.textContent=!r.a?(other?'not added':'not drawn'):!last?'placed':hit?'HUMAN':'clear';st.style.color=hit?'#e3b341':'';
add.hidden=!!r.a||!other;hide.hidden=!r.a;hide.textContent=r.hidden?'Show':'Hide'})}
function ui(){const r=selRoad(),has=!!(r&&r.a),n=roads.filter(q=>q.a).length;
$('bdraw').textContent=n?'+ Add road':drawMode?'Cancel drawing':'Draw road';$('bdraw').disabled=n>=2;
$('bzr').disabled=!has;$('bdel').disabled=!has;$('bdel').textContent='Delete '+(r?'Road '+r.id:'road');$('ball').disabled=!n;
$('width').disabled=!has;$('wl').textContent=has&&n==2?'Width · Road '+r.id:'Road width';if(has)$('width').value=r.w;$('wv').textContent=has?r.w.toFixed(1)+' m':'-'}
function after(msg){rows();ui();draw();pushZones();hint(msg)}
$('bdraw').onclick=()=>{if(roads.some(r=>r.a))return addRoad();drawMode=!drawMode;ui();hint()};
$('bzr').onclick=()=>{const r=selRoad();if(r&&r.a){const z=mk(0);r.s0=z.s0;r.s1=z.s1;r.u0=z.u0;r.u1=z.u1;draw();pushZones()}};
$('bdel').onclick=()=>{const r=selRoad();if(r&&r.a){Object.assign(r,mk(r.id));after('Road '+r.id+' and its zone deleted.')}};
$('ball').onclick=()=>{roads.forEach(r=>Object.assign(r,mk(r.id)));drawMode=false;line=null;after('All roads cleared.')};
$('width').oninput=()=>{const r=selRoad();if(!r||!r.a)return;const w=+$('width').value;if(w==r.w)return;if(setWidth(r,w)){ui();draw();pushZones()}else $('width').value=r.w};
$('flip').onchange=()=>{flip=$('flip').checked;draw();pushZones()};

/* ---- zones <-> ESP32 ---- */
function zonesText(){let t='flip '+(flip?1:0)+'\n';
roads.forEach(r=>{if(r.a)t+='road '+r.id+' '+[...r.a,...r.b,r.w].join(' ')+' '+[r.s0,r.s1,r.u0,r.u1].map(v=>v.toFixed(3)).join(' ')+'\n'});
roads.forEach(r=>{t+=('poly '+r.id+' '+(r.a?zoneQuad(r).map(p=>rnd(p).map(v=>v.toFixed(2)).join(' ')).join(' '):'')).trim()+'\n'});return t}
function pushZones(){clearTimeout(push);push=setTimeout(()=>{push=null;if(on)req('zones.set',zonesText())},250)}
function zonesGet(){req('zones.get','',s=>{if(drag||push)return;const z=JSON.parse(s);flip=!!z.flip;$('flip').checked=flip;
roads.forEach(r=>Object.assign(r,mk(r.id),{hidden:r.hidden}));
(z.roads||[]).forEach(q=>{const r=roads.find(x=>x.id==q.id),v=q.v;if(r&&v.length==9){r.a=[v[0],v[1]];r.b=[v[2],v[3]];[r.w,r.s0,r.s1,r.u0,r.u1]=v.slice(4)}});
const[base,oth]=roads.filter(r=>r.a);
if(oth){const s0=sideTo(base,oth),q=[s0,-s0].map(s=>snap(base.a,base.b,base.w,oth.w,s)).find(q=>geomOk(q[0],q[1],oth.w));
if(q){oth.a=q[0];oth.b=q[1]}else Object.assign(oth,mk(oth.id))}
rows();ui();draw()})}

/* ---- radar control, config, device ---- */
$('apply').onclick=()=>req('apply');
$('reset').onclick=()=>req('reset','',null,m=>alert(m));
$('restart').onclick=()=>req('restart','',()=>log('Restarting ESP32...'));
function status(){req('status','',p=>{const s=JSON.parse(p),m=s.uptime/60|0;
$('kv').innerHTML=[['Firmware build',bi.build||'-'],['Chip',bi.chip||'-'],['Radar state',s.state],['Radar baud',s.baud],['Frames received',s.frames],['Uptime',m>=60?(m/60|0)+' h '+m%60+' min':m+' min'],['Free heap',(s.heap/1024|0)+' kB']].map(k=>'<span>'+k[0]+'</span><b>'+k[1]+'</b>').join('')})}
const cmds=t=>t.split('\n').filter(s=>s.trim()&&!s.trim().startsWith('%')).length;
function cinfo(t,col){$('cinfo').textContent=t;$('cinfo').style.color=col||''}
function cfgLoad(){req('cfg.get','',p=>{$('cfg').value=p;cinfo('Config on the ESP32: '+cmds(p)+' commands')})}
function cfgSave(){const t=$('cfg').value.replace(/\r\n/g,'\n').trim()+'\n';
if(!on)return alert('Connect to the ESP32 first.');
if(t.length<10||t.length>12000)return alert('The config must be between 10 and 12000 characters (the ESP32 limit).');
if((cmds(t)<5||!t.includes('sensorStart'))&&!confirm('This does not look like a radar config (needs a sensorStart line). Save it anyway?'))return;
req('cfg.set',t,()=>{let m='Saved to the ESP32: '+cmds(t)+' commands';if($('ca').checked){req('apply');m+=' · sending to the radar, see the Device log'}cinfo(m,'#3fb950')},e=>alert(e))}
$('cl').onclick=cfgLoad;$('cs').onclick=cfgSave;$('ci').onclick=()=>$('cf').click();
$('cf').onchange=async e=>{const f=e.target.files[0];if(f){$('cfg').value=await f.text();cfgSave()}e.target.value=''};
$('ce').onclick=()=>{const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([$('cfg').value.replace(/\n+$/,'')+'\n']));a.download='radar.cfg';a.click()};
$('cd').onclick=()=>{if(confirm('Replace the stored config with the built-in default?'))req('cfg.default','',()=>{cfgLoad();if($('ca').checked)req('apply')})};

/* ---- flash ---- */
let up=null;
function fw(msg,col){$('fwst').textContent=msg;$('fwst').style.color=col||'';$('fwlog').textContent+=msg+'\n'}
function fwBusy(b){$('fwgo').disabled=b;$('fwx').disabled=!b}
$('fwgo').onclick=()=>{const f=$('fwf').files[0];
if(!f)return alert('Choose a firmware .bin file first.');
if(!f.name.toLowerCase().endsWith('.bin')||/merged|bootloader|partitions/i.test(f.name))return alert('Pick the file ending in .ino.bin.');
$('fwlog').textContent='';$('fwbar').value=0;fwBusy(true);fw('Uploading '+f.name+' ('+f.size+' bytes)');
up=new XMLHttpRequest();up.open('POST','/update');up.setRequestHeader('X-Radar','1');
up.upload.onprogress=e=>{const p=e.loaded/e.total*100|0;$('fwbar').value=p;$('fwst').textContent='Writing… '+p+'%'};
up.onload=()=>{fwBusy(false);up.status==200?fw('Done. The ESP32 is restarting.','#3fb950'):fw('Failed: '+(up.responseText||up.status),'#f85149')};
up.onerror=()=>{fwBusy(false);fw('Failed: the connection was lost.','#f85149')};
up.onabort=()=>{fwBusy(false);fw('Cancelled.','#e3b341')};
up.send(f)};
$('fwx').onclick=()=>up&&up.abort();

/* ---- Wi-Fi ---- */
const wmsg=m=>$('wmsg').textContent=m;
function wifiGet(fill){req('wifi.get','',p=>{const w=JSON.parse(p);$('api').textContent='"'+w.ap+'"  at  http://'+w.apip;
$('sti').textContent=w.up?'Connected to '+w.sta+'  at  http://'+w.ip+'  ('+w.rssi+' dBm)':w.sta?'Not connected to '+w.sta+'. Retrying.':'No router set up.';
if(fill){$('an').value=w.ap;$('sn').value=w.sta}})}
function wifiSave(c,n,p){if(!on)return alert('Connect to the ESP32 first.');req(c,$(n).value+'\n'+$(p).value,wmsg,m=>alert(m))}
$('as').onclick=()=>wifiSave('wifi.ap','an','ap');$('ss').onclick=()=>wifiSave('wifi.sta','sn','sp');
$('nets').onchange=()=>{const v=$('nets').value;if(v){$('sn').value=v;$('sp').value='';$('sp').focus()}};
$('scan').onclick=()=>req('wifi.scan','',()=>wmsg('Scanning...'));
$('forget').onclick=()=>req('wifi.forget','',wmsg);

document.querySelectorAll('[data-p]').forEach(b=>b.onclick=()=>document.querySelectorAll('[data-p]').forEach(o=>{$(o.dataset.p).hidden=o!=b;o.className=o==b?'on':''}));
setInterval(()=>{if(on){status();wifiGet();zonesGet()}if(ws&&Date.now()-rxAt>8000)drop()},3000);
relays(null);rows();ui();hint();buttons();connect();
// light / dark theme
const LIGHT=Object.fromEntries(('010409:eaeef2 0a0e14:ffffff 0d1117:f6f8fa 161b22:ffffff 30363d:d0d7de 21262d:eaeef2 1f2a3a:ddf4ff 10233a:ddf4ff 10261a:dafbe1 111c2b:e7f0fa 12281c:dafbe1 12301c:dafbe1 1c2430:d8dee4 2b2608:fff8c5 3a2f0b:fff8c5 3a4452:c8d1da 3d1418:ffebe9 3d3410:fff1b8 3d4b5e:8c959f 484f58:8c959f 4d5a6b:57606a 8b949e:57606a e6edf3:1f2328 c9d1d9:24292f 9fb3c8:424a53 a5d6ff:0a3069 3fb950:1a7f37 e3b341:9a6700 f85149:cf222e ff7b72:cf222e').split(' ').map(p=>p.split(':').map(c=>'#'+c)));
const sheet=document.querySelector('style'),darkCss=sheet.textContent;let isLight=false;
for(const k of['fillStyle','strokeStyle']){const P=CanvasRenderingContext2D.prototype,d=Object.getOwnPropertyDescriptor(P,k);
Object.defineProperty(P,k,{configurable:true,get:d.get,set(v){d.set.call(this,isLight&&LIGHT[v]||v)}})}
function theme(on){isLight=on;$('lm').checked=on;sheet.textContent=on?darkCss.replace('color-scheme:dark','color-scheme:light').replace(/#[0-9a-f]{6}/g,c=>LIGHT[c]||c):darkCss;draw()}
$('lm').onchange=()=>{theme($('lm').checked);try{localStorage.setItem('light',isLight?1:0)}catch(e){}};
try{theme(localStorage.getItem('light')=='1')}catch(e){}
</script></body></html>)html";
