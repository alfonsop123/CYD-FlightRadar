#include "lan_web.h"

#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include "ota_updater.h"
#include "sd_logger.h"
#include "settings.h"

namespace {

WebServer s_server(80);
bool      s_running       = false;
bool      s_mdnsStarted   = false;
LanAction s_pendingAction = LAN_ACTION_NONE;
bool      s_otaUploadOk   = false;
uint32_t  s_lastPollMs    = 0;

String urlEncode(const String& s) {
    String out;
    out.reserve(s.length() * 2);
    const char* hex = "0123456789ABCDEF";
    for (size_t i = 0; i < s.length(); ++i) {
        uint8_t c = static_cast<uint8_t>(s[i]);
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else if (c == ' ') {
            out += '+';
        } else {
            out += '%';
            out += hex[(c >> 4) & 0x0F];
            out += hex[c & 0x0F];
        }
    }
    return out;
}

// Clean, beginner-friendly 4-tab Dashboard served straight from Flash (PROGMEM).
const char INDEX_HTML[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>CYD-FlightRadar Setup</title>
<style>
:root{color-scheme:dark;--bg:#061009;--card:#0c1b11;--bd:#1d4b2c;--ac:#39ff74;--tx:#e8f5ec;--mu:#8da996;--wn:#ffb347;--er:#ff6363}
*{box-sizing:border-box}
body{margin:0;padding:14px 12px 68px;font:14px/1.45 system-ui,-apple-system,sans-serif;background:var(--bg);color:var(--tx)}
main{max-width:860px;margin:0 auto}
.top{display:flex;flex-wrap:wrap;justify-content:space-between;align-items:center;gap:8px;margin-bottom:10px}
h1{margin:0;font-size:1.35rem;color:#fff}
.pill{display:inline-block;padding:2px 8px;border-radius:99px;font-size:.74rem;background:#153620;color:var(--ac);vertical-align:middle}
.status{font-size:.82rem;color:var(--mu);margin-bottom:12px}
.tabs{display:flex;gap:6px;overflow-x:auto;padding-bottom:6px;margin-bottom:12px}
.tab{background:#0e1f14;color:var(--mu);border:1px solid var(--bd);padding:8px 13px;border-radius:8px;cursor:pointer;font-weight:600;white-space:nowrap}
.tab.active{background:#166534;color:#fff;border-color:var(--ac)}
.pane{display:none}.pane.active{display:block}
.card{background:var(--card);border:1px solid var(--bd);border-radius:12px;padding:14px;margin-bottom:12px}
h2{margin:0 0 6px;font-size:1rem;color:var(--ac)}
.hint{margin:0 0 10px;font-size:.82rem;color:var(--mu)}
label{display:block;font-size:.82rem;color:var(--mu);margin:9px 0 3px}
input[type=text],input[type=number],select{width:100%;padding:8px 10px;background:#07120b;border:1px solid var(--bd);border-radius:7px;color:#fff;font-size:.92rem}
input[type=range]{width:100%}
.searchbar{display:flex;gap:6px}.searchbar input{flex:1}
.grid2{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:10px}
.chk{display:flex;align-items:center;gap:8px;margin:7px 0;color:var(--tx);font-size:.9rem;cursor:pointer}
.chk input{width:16px;height:16px;accent-color:var(--ac)}
.row{display:flex;flex-wrap:wrap;gap:8px;margin-top:10px}
button,.btn{background:#166534;color:#fff;border:1px solid var(--bd);padding:8px 13px;border-radius:8px;cursor:pointer;font-weight:600;font-size:.88rem;text-decoration:none;display:inline-flex;align-items:center;gap:6px}
button.sec{background:#18291f}button.warn{background:#7c4a03;border-color:#b45309}button:hover{filter:brightness(1.12)}
.swatches{display:flex;flex-wrap:wrap;gap:6px;margin-top:6px}
.sw{padding:6px 10px;border-radius:7px;border:1px solid var(--bd);background:#08140c;color:#fff;cursor:pointer;font-size:.82rem}
.sw.sel{border-color:#fff;box-shadow:0 0 0 2px var(--ac)}
.savebar{position:fixed;left:0;right:0;bottom:0;background:rgba(8,20,12,.96);border-top:1px solid var(--bd);padding:10px 14px;display:flex;justify-content:center;gap:10px;z-index:20}
.savebar button{min-width:150px;justify-content:center}
table{width:100%;border-collapse:collapse;font-size:.82rem}th,td{padding:5px 6px;border-bottom:1px solid #163320;text-align:left}
#geoRes,#aptRes{margin-top:6px;font-size:.82rem;color:var(--ac)}
#msg{position:fixed;top:14px;right:14px;background:#166534;color:#fff;padding:10px 14px;border-radius:8px;display:none;box-shadow:0 8px 24px rgba(0,0,0,.5);z-index:30}
.chips{display:flex;flex-wrap:wrap;gap:5px;margin-top:6px}
.chip{background:#132a1b;border:1px solid var(--bd);color:var(--tx);padding:3px 8px;border-radius:99px;font-size:.76rem;cursor:pointer}
</style>
</head>
<body>
<main>
  <div class="top">
    <h1>CYD-FlightRadar <span id="ver" class="pill">v--</span></h1>
    <button class="sec" onclick="act('refresh')">Refresh Flights</button>
  </div>
  <div class="status" id="stat">Connecting to radar...</div>

  <div class="tabs">
    <button class="tab active" onclick="showTab('quick',this)">1. Quick Start</button>
    <button class="tab" onclick="showTab('display',this)">2. Display &amp; Map</button>
    <button class="tab" onclick="showTab('alerts',this)">3. Alerts &amp; Audio</button>
    <button class="tab" onclick="showTab('system',this)">4. System &amp; Tools</button>
  </div>

  <!-- TAB 1: QUICK START -->
  <section id="pane-quick" class="pane active">
    <div class="card">
      <h2>Set Your Home Location by Address</h2>
      <p class="hint">Type any city, street address, ZIP code, or airport — we'll look up the exact latitude and longitude automatically.</p>
      <div class="searchbar">
        <input id="geoQ" type="text" placeholder="e.g. Chicago, IL or London Heathrow or 90210">
        <button onclick="findAddr('geoQ','homeLat','homeLon','geoRes')">Find Coords</button>
      </div>
      <div id="geoRes"></div>
      <div class="grid2">
        <div><label>Home Latitude</label><input id="homeLat" type="number" step="0.0001"></div>
        <div><label>Home Longitude</label><input id="homeLon" type="number" step="0.0001"></div>
      </div>
    </div>

    <div class="card">
      <h2>Radar Basics</h2>
      <div class="grid2">
        <div><label>Radar Range (nautical miles, 5-250)</label><input id="radiusNm" type="number" min="5" max="250"></div>
        <div><label>Units</label><select id="units"><option value="0">Nautical miles / knots (nm, kt)</option><option value="1">Kilometers / km/h</option></select></div>
        <div><label>Language on Screen</label><select id="language"><option value="0">English</option><option value="1">Espanol</option><option value="2">Francais</option><option value="3">Deutsch</option></select></div>
        <div><label>Refresh Every (seconds, 5-600)</label><input id="pollIntervalSec" type="number" min="5" max="600"></div>
      </div>
      <label>Radar Color Theme</label>
      <div class="swatches" id="themeSwatches">
        <button type="button" class="sw" data-t="0" onclick="pickTheme(0)">&#9679; Classic Green</button>
        <button type="button" class="sw" data-t="1" onclick="pickTheme(1)" style="color:#ffb347">&#9679; Amber CRT</button>
        <button type="button" class="sw" data-t="2" onclick="pickTheme(2)" style="color:#38bdf8">&#9679; Cyan Tactical</button>
        <button type="button" class="sw" data-t="3" onclick="pickTheme(3)" style="color:#94a3b8">&#9679; Stealth Slate</button>
        <button type="button" class="sw" data-t="4" onclick="pickTheme(4)" style="color:#f87171">&#9679; Night Red (NVG)</button>
      </div>
      <input id="theme" type="hidden">
      <label class="chk" style="margin-top:10px"><input id="demoMode" type="checkbox">Demo Mode (show simulated aircraft for testing without Wi-Fi/location)</label>
    </div>

    <div class="card">
      <h2>Live Aircraft (<span id="acCnt">0</span>)</h2>
      <div style="overflow-x:auto">
        <table><thead><tr><th>Callsign</th><th>Type</th><th>Dist</th><th>Alt</th><th>Spd</th><th>Hdg</th><th>Tags</th></tr></thead>
        <tbody id="acBody"><tr><td colspan="7" style="color:var(--mu)">Waiting for data...</td></tr></tbody></table>
      </div>
    </div>
  </section>

  <!-- TAB 2: DISPLAY & MAP -->
  <section id="pane-display" class="pane">
    <div class="card">
      <h2>Screen &amp; Performance</h2>
      <div class="grid2">
        <div><label>Screen Orientation</label><select id="rotation"><option value="1">Landscape (USB port on right)</option><option value="3">Landscape flipped (USB on left)</option></select></div>
        <div><label>Frame Rate Cap (lower = cooler)</label><select id="fpsCap"><option value="15">15 FPS (eco / coolest)</option><option value="24">24 FPS (balanced)</option><option value="30">30 FPS (smoothest)</option></select></div>
      </div>
      <label>Screen Brightness: <b id="brVal">220</b> / 255</label>
      <input id="brightness" type="range" min="45" max="255" oninput="brVal.textContent=this.value">
      <label class="chk"><input id="invertColors" type="checkbox">Invert display colors (toggle if screen looks white or negative — ST7789 / 2USB)</label>
      <label class="chk"><input id="autoBrightness" type="checkbox">Auto-brightness using onboard light sensor (GPIO 34 LDR)</label>
      <label class="chk"><input id="showTrails" type="checkbox">Show fading aircraft breadcrumb trails</label>
      <label class="chk"><input id="smoothMotion" type="checkbox">Smooth glide motion between API refreshes</label>
      <label class="chk"><input id="headingUp" type="checkbox">Heading-up mode (rotate radar so locked flight points straight UP)</label>
      <label class="chk"><input id="routeLookup" type="checkbox">Look up route, airline &amp; model when locking a flight (adsbdb.com)</label>
    </div>

    <div class="card">
      <h2>Altitude &amp; Traffic Filters</h2>
      <label>Quick Filter Preset</label>
      <select id="altFilter"><option value="0">All aircraft</option><option value="1">Airborne only (hide parked ground traffic)</option><option value="2">Low altitude (&lt;10,000 ft)</option><option value="3">High altitude (28,000+ ft)</option><option value="4">Military only</option><option value="5">Watchlist matches only</option></select>
      <label>Minimum Altitude: <b id="minVal">0 ft</b></label>
      <input id="minAltFt" type="range" min="0" max="45000" step="1000" oninput="minVal.textContent=this.value+' ft'">
      <label>Maximum Altitude: <b id="maxVal">50000 ft</b></label>
      <input id="maxAltFt" type="range" min="0" max="50000" step="1000" oninput="maxVal.textContent=this.value+' ft'">
    </div>

    <div class="card">
      <h2>Custom Airport Markers (up to 3)</h2>
      <p class="hint">Plot nearby airports as tiny + markers. Search an airport below to auto-add, or enter manually as <code>CODE:lat,lon;...</code></p>
      <div class="searchbar">
        <input id="aptQ" type="text" placeholder="Search airport, e.g. LAX Airport or JFK">
        <button class="sec" onclick="addAirport()">Add Airport</button>
      </div>
      <div id="aptRes"></div>
      <label>Airport Markers List</label>
      <input id="airportsStr" type="text" placeholder="EGLL:51.4700,-0.4543;EGKK:51.1537,-0.1821">
    </div>
  </section>

  <!-- TAB 3: ALERTS & AUDIO -->
  <section id="pane-alerts" class="pane">
    <div class="card">
      <h2>Audio Speaker &amp; LED Alerts</h2>
      <p class="hint">Audio uses the CYD speaker header (GPIO 26). Disabled by default until you turn it on.</p>
      <div class="row" style="margin:0 0 10px">
        <button class="sec" onclick="act('mute')" id="muteBtn">Mute / Unmute</button>
        <button class="sec" onclick="act('beep')">Test Speaker Beep</button>
      </div>
      <label>Proximity Alert Radius (nm, 0 = disabled)</label>
      <input id="proxAlertNm" type="number" min="0" max="100">
      <label class="chk"><input id="ledAlerts" type="checkbox">Blink onboard RGB LED on emergency / proximity</label>
      <label class="chk"><input id="audioEnabled" type="checkbox">Enable speaker audio alerts</label>
      <label class="chk"><input id="aE" type="checkbox">Emergency squawks (7500 / 7600 / 7700)</label>
      <label class="chk"><input id="aP" type="checkbox">Proximity radius breach (airborne)</label>
      <label class="chk"><input id="aM" type="checkbox">Military aircraft (dbFlags)</label>
      <label class="chk"><input id="aG" type="checkbox">Government / interesting aircraft (dbFlags)</label>
      <label class="chk"><input id="aH" type="checkbox">Helicopters / rotorcraft</label>
      <label class="chk"><input id="aW" type="checkbox">Custom Watchlist matches (below)</label>
    </div>

    <div class="card">
      <h2>Custom Watchlist</h2>
      <p class="hint">Comma-separated list matching <b>callsign/airline prefix</b>, <b>tail number</b>, <b>aircraft type</b>, or <b>ICAO hex</b>. Click a chip to add an example.</p>
      <input id="watchlist" type="text" placeholder="e.g. DAL,UAL,B744,A388,C17,N123AB">
      <div class="chips">
        <span class="chip" onclick="addWatch('A388')">+ A388 (Superjumbo)</span>
        <span class="chip" onclick="addWatch('B744')">+ B744 (747)</span>
        <span class="chip" onclick="addWatch('C17')">+ C17 (Cargo Mil)</span>
        <span class="chip" onclick="addWatch('RCH')">+ RCH (USAF Reach)</span>
        <span class="chip" onclick="addWatch('DAL')">+ DAL (Delta)</span>
        <span class="chip" onclick="addWatch('UAL')">+ UAL (United)</span>
      </div>
    </div>

    <div class="card">
      <h2>Quiet Hours (Auto-Mute &amp; Night Mode)</h2>
      <p class="hint">Uses NTP internet time to automatically quiet alerts, dim the screen, and switch to Night Red mode overnight.</p>
      <label class="chk"><input id="quietEnabled" type="checkbox">Enable Quiet Hours</label>
      <div class="grid2">
        <div><label>UTC Timezone Offset (-12 to +14)</label><input id="tzOffsetHours" type="number" min="-12" max="14"></div>
        <div><label>Start Hour (0-23, e.g. 22)</label><input id="quietStartHr" type="number" min="0" max="23"></div>
        <div><label>End Hour (0-23, e.g. 7)</label><input id="quietEndHr" type="number" min="0" max="23"></div>
      </div>
      <label class="chk"><input id="quietMuteAudio" type="checkbox">Mute speaker during quiet hours</label>
      <label class="chk"><input id="quietAutoDim" type="checkbox">Dim screen to minimum brightness</label>
      <label class="chk"><input id="quietNightTheme" type="checkbox">Auto-switch to Night Red (NVG) theme</label>
    </div>
  </section>

  <!-- TAB 4: SYSTEM & TOOLS -->
  <section id="pane-system" class="pane">
    <div class="card">
      <h2>ADS-B Data Source</h2>
      <label>Data Feed</label>
      <select id="sourceMode">
        <option value="0">adsb.fi v2 (default, free, automatic v3 fallback)</option>
        <option value="1">adsb.lol v2 (free, 500 req/day anonymous limit)</option>
        <option value="2">Custom JSON URL (dump1090 / tar1090 / readsb)</option>
      </select>
      <label>Custom aircraft.json URL (only if using Custom mode)</label>
      <input id="customUrl" type="text" placeholder="http://tar1090.local:8080/data/aircraft.json">
    </div>

    <div class="card">
      <h2>Wi-Fi, Touch &amp; Backup</h2>
      <div class="row">
        <button class="sec" onclick="act('portal')">Open Wi-Fi AP Portal</button>
        <button class="sec" onclick="act('calibrate')">Touch Calibration Wizard</button>
        <button class="sec" onclick="dlConfig()">Export config.json</button>
        <button class="sec" onclick="document.getElementById('impFile').click()">Import config.json</button>
        <input id="impFile" type="file" accept=".json" hidden onchange="impConfig(this)">
        <button class="sec" onclick="act('reboot')">Reboot CYD</button>
      </div>
      <label class="chk" style="margin-top:10px"><input id="invertTouchX" type="checkbox">Invert touch X axis (only if touches are mirrored horizontally)</label>
      <label class="chk"><input id="invertTouchY" type="checkbox">Invert touch Y axis (only if touches are mirrored vertically)</label>
    </div>

    <div class="card">
      <h2>microSD Flight Logger</h2>
      <label class="chk"><input id="sdLogEnabled" type="checkbox">Log watched, military, gov &amp; emergency flyovers to microSD (daily CSV)</label>
      <div class="row"><button class="sec" onclick="loadLogs()">List CSV Logs</button></div>
      <div id="logs" style="margin-top:8px;color:var(--mu)">Click "List CSV Logs" to view files on the SD card.</div>
    </div>

    <div class="card">
      <h2>Firmware Updates (OTA)</h2>
      <p class="hint">Update wirelessly without a USB cable — either pull the latest matching release from GitHub or upload a local <code>firmware.bin</code>.</p>
      <div class="row" style="margin-bottom:10px"><button class="warn" onclick="act('ota')">Check &amp; Install GitHub OTA</button></div>
      <form method="POST" action="/api/ota-upload" enctype="multipart/form-data" class="row">
        <input type="file" name="firmware" accept=".bin" required>
        <button type="submit" class="sec">Upload firmware.bin</button>
      </form>
    </div>
  </section>
</main>

<div class="savebar">
  <button onclick="saveCfg()">Save All Settings</button>
</div>
<div id="msg"></div>

<script>
const $=id=>document.getElementById(id);
const numFields=['homeLat','homeLon','radiusNm','pollIntervalSec','proxAlertNm','sourceMode','language','theme','units','rotation','fpsCap','brightness','altFilter','minAltFt','maxAltFt','tzOffsetHours','quietStartHr','quietEndHr'];
const txtFields=['customUrl','airportsStr','watchlist'];
const chkFields=['invertColors','autoBrightness','showTrails','smoothMotion','headingUp','routeLookup','demoMode','ledAlerts','audioEnabled','quietEnabled','quietMuteAudio','quietAutoDim','quietNightTheme','sdLogEnabled','invertTouchX','invertTouchY'];
function toast(t,ok=true){const m=$('msg');m.textContent=t;m.style.background=ok?'#166534':'#991b1b';m.style.display='block';setTimeout(()=>m.style.display='none',2600);}
function showTab(name,btn){document.querySelectorAll('.pane').forEach(p=>p.classList.remove('active'));document.querySelectorAll('.tab').forEach(b=>b.classList.remove('active'));$('pane-'+name).classList.add('active');btn.classList.add('active');}
function pickTheme(t){$('theme').value=t;document.querySelectorAll('.sw').forEach(b=>b.classList.toggle('sel',Number(b.dataset.t)===Number(t)));}
function addWatch(tok){const cur=$('watchlist').value.trim();const parts=cur?cur.split(',').map(s=>s.trim().toUpperCase()):[];if(!parts.includes(tok))parts.push(tok);$('watchlist').value=parts.join(',');toast('Added '+tok+' (remember to Save)');}
async function geocode(q){
  // Try device-side proxy first (works reliably on local HTTP without browser CORS limits)
  try{
    const r=await fetch('/api/geocode?q='+encodeURIComponent(q));
    if(r.ok){const d=await r.json();if(d.ok)return d;}
  }catch(e){}
  const r2=await fetch('https://nominatim.openstreetmap.org/search?format=json&limit=1&q='+encodeURIComponent(q));
  if(!r2.ok)return {ok:false};
  const arr=await r2.json();
  if(!arr.length)return {ok:false};
  return {ok:true,lat:Number(arr[0].lat),lon:Number(arr[0].lon),name:arr[0].display_name};
}
async function findAddr(inId,latId,lonId,resId){
  const q=$(inId).value.trim();if(!q){toast('Enter an address or city',false);return;}
  $(resId).textContent='Searching...';
  const d=await geocode(q);
  if(!d.ok){$(resId).textContent='Not found. Try a city name, ZIP, or airport code.';return;}
  $(latId).value=d.lat.toFixed(4);$(lonId).value=d.lon.toFixed(4);
  $(resId).textContent='Found: '+(d.name||q)+' ('+d.lat.toFixed(4)+', '+d.lon.toFixed(4)+') — click Save All Settings!';
}
async function addAirport(){
  const q=$('aptQ').value.trim();if(!q)return;
  $('aptRes').textContent='Searching...';
  const d=await geocode(q);
  if(!d.ok){$('aptRes').textContent='Airport not found.';return;}
  const code=q.toUpperCase().replace(/[^A-Z0-9]/g,'').slice(0,4)||'APT';
  const cur=$('airportsStr').value.trim();
  const entry=code+':'+d.lat.toFixed(4)+','+d.lon.toFixed(4);
  $('airportsStr').value=cur?(cur+';'+entry):entry;
  $('aptRes').textContent='Added '+entry+' — click Save All Settings!';
}
async function loadCfg(){
  const c=await (await fetch('/api/config')).json();
  numFields.forEach(k=>{if($(k))$(k).value=c[k]??0});
  txtFields.forEach(k=>{if($(k))$(k).value=c[k]??''});
  chkFields.forEach(k=>{if($(k))$(k).checked=!!c[k]});
  pickTheme(c.theme||0);
  $('brVal').textContent=c.brightness;$('minVal').textContent=c.minAltFt+' ft';$('maxVal').textContent=c.maxAltFt+' ft';
  const m=c.alertMask||0;aE.checked=!!(m&1);aP.checked=!!(m&2);aM.checked=!!(m&4);aG.checked=!!(m&8);aH.checked=!!(m&16);aW.checked=!!(m&32);
}
async function saveCfg(){
  const o={};
  numFields.forEach(k=>o[k]=Number($(k).value));
  txtFields.forEach(k=>o[k]=$(k).value);
  chkFields.forEach(k=>o[k]=$(k).checked);
  o.alertMask=(aE.checked?1:0)|(aP.checked?2:0)|(aM.checked?4:0)|(aG.checked?8:0)|(aH.checked?16:0)|(aW.checked?32:0);
  const r=await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(o)});
  toast(r.ok?'Saved & applied live!':'Save failed',r.ok);
}
function dlConfig(){location.href='/api/config?download=1';}
async function impConfig(inp){
  if(!inp.files[0])return;
  const txt=await inp.files[0].text();
  const r=await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:txt});
  toast(r.ok?'Config imported!':'Invalid JSON',r.ok);
  if(r.ok)loadCfg();inp.value='';
}
async function act(a){
  const r=await fetch('/api/action',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({action:a})});
  toast(r.ok?('Sent: '+a):'Action failed',r.ok);
}
async function loadStatus(){
  try{
    const s=await (await fetch('/api/status')).json();
    $('ver').textContent='v'+s.version+' '+s.variant;
    $('stat').textContent=`Wi-Fi: ${s.ip} (${s.rssi} dBm)  |  ${s.fps.toFixed(1)} FPS  |  Heap ${Math.round(s.freeHeap/1024)} KB  |  SD: ${s.sdMounted?'OK':'--'}  |  ${s.muted?'MUTED':'SND'}  |  OTA: ${s.otaStatus}`;
    $('muteBtn').textContent=s.muted?'Unmute Speaker':'Mute Speaker';
    $('acCnt').textContent=s.aircraftCount;
    $('acBody').innerHTML=s.aircraft.map(a=>`<tr><td><b>${a.cs}</b></td><td>${a.t}</td><td>${a.d.toFixed(1)}nm</td><td>${a.gnd?'GND':a.alt+'ft'}</td><td>${Math.round(a.spd)}kt</td><td>${Math.round(a.hdg)}&deg;</td><td>${a.f}</td></tr>`).join('')||'<tr><td colspan="7" style="color:var(--mu)">No aircraft in range</td></tr>';
  }catch(e){}
}
async function loadLogs(){
  const arr=await (await fetch('/api/logs')).json();
  $('logs').innerHTML=arr.length?arr.map(x=>`<a class="btn sec" style="margin:3px" href="/api/log?name=${encodeURIComponent(x.name)}">${x.name} (${x.size}B)</a>`).join(''):'No SD card logs found.';
}
loadCfg();loadStatus();setInterval(loadStatus,3500);
</script>
</body></html>)rawliteral";

void registerRoutes(AppSettings& settings, const RadarSnapshot& snapshot,
                    float& currentFps, bool& quietActive, bool& tempMuted) {
    s_server.on("/", HTTP_GET, []() {
        s_server.send_P(200, "text/html", INDEX_HTML);
    });

    s_server.on("/api/config", HTTP_GET, [&settings]() {
        String json = SettingsStore::toJson(settings);
        if (s_server.hasArg("download")) {
            s_server.sendHeader("Content-Disposition", "attachment; filename=\"cyd-flightradar-config.json\"");
        }
        s_server.send(200, "application/json", json);
    });

    s_server.on("/api/config", HTTP_POST, [&settings]() {
        if (!s_server.hasArg("plain")) {
            s_server.send(400, "application/json", "{\"ok\":false,\"error\":\"missing body\"}");
            return;
        }
        String body = s_server.arg("plain");
        if (!SettingsStore::applyJson(settings, body.c_str())) {
            s_server.send(400, "application/json", "{\"ok\":false,\"error\":\"invalid json\"}");
            return;
        }
        SettingsStore::save(settings);
        s_pendingAction = LAN_ACTION_SETTINGS_CHANGED;
        s_server.send(200, "application/json", "{\"ok\":true}");
    });

    // Server-side address / city / airport geocoder via OpenStreetMap Nominatim
    s_server.on("/api/geocode", HTTP_GET, []() {
        String q = s_server.arg("q");
        q.trim();
        if (q.length() < 2 || WiFi.status() != WL_CONNECTED) {
            s_server.send(400, "application/json", "{\"ok\":false}");
            return;
        }

        String url = "https://nominatim.openstreetmap.org/search?format=json&limit=1&q=" + urlEncode(q);
        WiFiClientSecure client;
        client.setInsecure();
        client.setTimeout(8);

        HTTPClient http;
        http.useHTTP10(true);
        http.setConnectTimeout(6000);
        http.setTimeout(8000);
        http.setUserAgent(APP_NAME "/" APP_VERSION " (github@multiple-uses.site)");

        if (!http.begin(client, url)) {
            s_server.send(502, "application/json", "{\"ok\":false}");
            return;
        }

        int code = http.GET();
        if (code != HTTP_CODE_OK) {
            http.end();
            s_server.send(502, "application/json", "{\"ok\":false}");
            return;
        }

        JsonDocument filter;
        filter[0]["lat"]          = true;
        filter[0]["lon"]          = true;
        filter[0]["display_name"] = true;

        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, http.getStream(),
                                                   DeserializationOption::Filter(filter));
        http.end();

        if (err || !doc.is<JsonArray>() || doc.as<JsonArray>().size() == 0) {
            s_server.send(404, "application/json", "{\"ok\":false}");
            return;
        }

        JsonObject first = doc[0];
        JsonDocument out;
        out["ok"]   = true;
        out["lat"]  = strtod(first["lat"] | "0", nullptr);
        out["lon"]  = strtod(first["lon"] | "0", nullptr);
        out["name"] = first["display_name"] | "";

        String resp;
        serializeJson(out, resp);
        s_server.send(200, "application/json", resp);
    });

    s_server.on("/api/status", HTTP_GET, [&snapshot, &currentFps, &quietActive, &tempMuted]() {
        JsonDocument doc;
        doc["version"]       = APP_VERSION;
        doc["variant"]       = CYD_VARIANT_NAME;
        doc["ip"]            = WiFi.localIP().toString();
        doc["rssi"]          = snapshot.wifiRssi;
        doc["uptimeSec"]     = millis() / 1000UL;
        doc["freeHeap"]      = ESP.getFreeHeap();
        doc["minHeap"]       = ESP.getMinFreeHeap();
        doc["fps"]           = currentFps;
        doc["aircraftCount"] = snapshot.count;
        doc["milCount"]      = snapshot.milCount;
        doc["watchCount"]    = snapshot.watchCount;
        doc["sdMounted"]     = SdLogger::isMounted();
        doc["quietActive"]   = quietActive;
        doc["muted"]         = tempMuted;
        doc["lastHttpCode"]  = snapshot.lastHttpCode;
        doc["otaStatus"]     = OtaUpdater::lastStatus();

        JsonArray arr = doc["aircraft"].to<JsonArray>();
        uint16_t maxRows = (snapshot.count < 24) ? snapshot.count : 24;
        for (uint16_t i = 0; i < maxRows; ++i) {
            const AircraftData& ac = snapshot.aircraft[i];
            JsonObject o = arr.add<JsonObject>();
            o["cs"]  = ac.callsign;
            o["t"]   = ac.type;
            o["d"]   = ac.distanceNm;
            o["alt"] = ac.altitudeFt;
            o["gnd"] = ac.onGround;
            o["spd"] = ac.speedKt;
            o["hdg"] = ac.headingDeg;
            String flags;
            if (ac.emergency) flags += "EMG ";
            if (ac.watched)   flags += "W ";
            if (ac.dbFlags & DBFLAG_MILITARY) flags += "MIL ";
            if (ac.dbFlags & DBFLAG_INTERESTING) flags += "GOV";
            flags.trim();
            o["f"] = flags;
        }

        String out;
        serializeJson(doc, out);
        s_server.send(200, "application/json", out);
    });

    s_server.on("/api/action", HTTP_POST, []() {
        JsonDocument doc;
        if (!s_server.hasArg("plain") || deserializeJson(doc, s_server.arg("plain"))) {
            s_server.send(400, "application/json", "{\"ok\":false}");
            return;
        }
        const char* a = doc["action"] | "";
        if (strcmp(a, "calibrate") == 0)      s_pendingAction = LAN_ACTION_CALIBRATE;
        else if (strcmp(a, "mute") == 0)      s_pendingAction = LAN_ACTION_TOGGLE_MUTE;
        else if (strcmp(a, "beep") == 0)      s_pendingAction = LAN_ACTION_TEST_BEEP;
        else if (strcmp(a, "refresh") == 0)   s_pendingAction = LAN_ACTION_REFRESH;
        else if (strcmp(a, "portal") == 0)    s_pendingAction = LAN_ACTION_OPEN_PORTAL;
        else if (strcmp(a, "ota") == 0)       s_pendingAction = LAN_ACTION_CHECK_OTA;
        else if (strcmp(a, "reboot") == 0)    s_pendingAction = LAN_ACTION_REBOOT;
        else {
            s_server.send(400, "application/json", "{\"ok\":false,\"error\":\"unknown\"}");
            return;
        }
        s_server.send(200, "application/json", "{\"ok\":true}");
    });

    s_server.on("/api/logs", HTTP_GET, []() {
        String out;
        SdLogger::listLogsJson(out);
        s_server.send(200, "application/json", out);
    });

    s_server.on("/api/log", HTTP_GET, []() {
        String name = s_server.arg("name");
        String content;
        if (!SdLogger::readLogToString(name.c_str(), content)) {
            s_server.send(404, "text/plain", "Log not found");
            return;
        }
        s_server.sendHeader("Content-Disposition", "attachment; filename=\"" + name + "\"");
        s_server.send(200, "text/csv", content);
    });

    s_server.on(
        "/api/ota-upload",
        HTTP_POST,
        []() {
            s_server.send(s_otaUploadOk ? 200 : 500, "text/plain",
                          s_otaUploadOk ? "OTA uploaded! Rebooting..." : "OTA upload failed.");
            if (s_otaUploadOk) {
                delay(600);
                ESP.restart();
            }
        },
        []() {
            HTTPUpload& upload = s_server.upload();
            if (upload.status == UPLOAD_FILE_START) {
                s_otaUploadOk = Update.begin(UPDATE_SIZE_UNKNOWN);
                Serial.printf("[ota-upload] Start: %s (ok=%d)\n", upload.filename.c_str(), s_otaUploadOk ? 1 : 0);
            } else if (upload.status == UPLOAD_FILE_WRITE && s_otaUploadOk) {
                if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
                    s_otaUploadOk = false;
                }
            } else if (upload.status == UPLOAD_FILE_END && s_otaUploadOk) {
                s_otaUploadOk = Update.end(true);
                Serial.printf("[ota-upload] End: ok=%d bytes=%u\n", s_otaUploadOk ? 1 : 0, upload.totalSize);
            }
        }
    );

    s_server.onNotFound([]() {
        s_server.send(404, "text/plain", "Not found");
    });
}

AppSettings*         s_settingsPtr = nullptr;
const RadarSnapshot* s_snapPtr     = nullptr;
float                s_curFps      = 0.0f;
bool                 s_curQuiet    = false;
bool                 s_curMuted    = false;
bool                 s_routesBound = false;

} // namespace

namespace LanWeb {

void start() {
    if (s_running) return;
    if (!s_mdnsStarted && WiFi.status() == WL_CONNECTED) {
        if (MDNS.begin(MDNS_HOSTNAME)) {
            MDNS.addService("http", "tcp", 80);
            s_mdnsStarted = true;
            Serial.printf("[web] mDNS active: http://%s.local/\n", MDNS_HOSTNAME);
        }
    }
    s_server.begin();
    s_running = true;
    Serial.printf("[web] LAN dashboard ready: http://%s/\n", WiFi.localIP().toString().c_str());
}

void stop() {
    if (!s_running) return;
    s_server.stop();
    s_running = false;
}

void handle(AppSettings& settings, const RadarSnapshot& snapshot,
            float currentFps, bool quietActive, bool tempMuted,
            LanAction& pendingAction) {
    s_curFps   = currentFps;
    s_curQuiet = quietActive;
    s_curMuted = tempMuted;
    pendingAction = LAN_ACTION_NONE;

    if (!s_routesBound) {
        s_settingsPtr = &settings;
        s_snapPtr     = &snapshot;
        registerRoutes(*s_settingsPtr, *s_snapPtr, s_curFps, s_curQuiet, s_curMuted);
        s_routesBound = true;
    }

    if (!s_running && WiFi.status() == WL_CONNECTED) {
        start();
    }

    // Slight poll throttle keeps Core 1 frame pacing crisp when idle
    uint32_t nowMs = millis();
    if (s_running && (nowMs - s_lastPollMs) >= 10UL) {
        s_lastPollMs = nowMs;
        s_server.handleClient();
        if (s_pendingAction != LAN_ACTION_NONE) {
            pendingAction = s_pendingAction;
            s_pendingAction = LAN_ACTION_NONE;
        }
    }
}

} // namespace LanWeb
