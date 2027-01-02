#include "lan_web.h"

#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "adsb_client.h"
#include "geo_service.h"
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

// Clean 4-tab Dashboard + Live HTML5 Canvas Radar served straight from PROGMEM!
const char INDEX_HTML[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>CYD-FlightRadar Dashboard</title>
<style>
:root{color-scheme:dark;--bg:#061009;--card:#0c1b11;--bd:#1d4b2c;--ac:#39ff74;--tx:#e8f5ec;--mu:#8da996;--wn:#ffb347;--er:#ff6363}
*{box-sizing:border-box}
body{margin:0;padding:14px 12px 68px;font:14px/1.45 system-ui,-apple-system,sans-serif;background:var(--bg);color:var(--tx)}
main{max-width:920px;margin:0 auto}
.top{display:flex;flex-wrap:wrap;justify-content:space-between;align-items:center;gap:8px;margin-bottom:8px}
h1{margin:0;font-size:1.35rem;color:#fff}h2{margin:0 0 6px;font-size:1rem;color:var(--ac)}
.pill{display:inline-block;padding:2px 8px;border-radius:99px;font-size:.74rem;background:#153620;color:var(--ac);vertical-align:middle}
.status{font-size:.81rem;color:var(--mu);margin-bottom:10px}
.tabs{display:flex;gap:6px;overflow-x:auto;padding-bottom:6px;margin-bottom:10px}
.tab{background:#0e1f14;color:var(--mu);border:1px solid var(--bd);padding:8px 13px;border-radius:8px;cursor:pointer;font-weight:600;white-space:nowrap}
.tab.active{background:#166534;color:#fff;border-color:var(--ac)}
.pane{display:none}.pane.active{display:block}
.card{background:var(--card);border:1px solid var(--bd);border-radius:12px;padding:14px;margin-bottom:12px}
.hint{margin:0 0 10px;font-size:.82rem;color:var(--mu)}
.tip{display:block;font-size:.73rem;color:var(--mu);margin:1px 0 6px}
label{display:block;font-size:.83rem;color:var(--mu);margin:9px 0 3px;font-weight:500}
input[type=text],input[type=password],input[type=number],select{width:100%;min-height:40px;padding:8px 10px;background:#07120b;border:1px solid var(--bd);border-radius:8px;color:#fff;font-size:16px}
@media(min-width:700px){input[type=text],input[type=password],input[type=number],select{font-size:.9rem;min-height:36px}}
input[type=range]{width:100%;min-height:28px}
.searchbar{display:flex;gap:6px;flex-wrap:wrap}.searchbar input{flex:1;min-width:180px}
.grid2{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:10px}
.radarWrap{display:grid;grid-template-columns:minmax(260px,330px) 1fr;gap:14px;align-items:start}
@media(max-width:680px){.radarWrap{grid-template-columns:1fr}}
canvas{width:100%;max-width:330px;aspect-ratio:1/1;background:#000;border:1px solid var(--bd);border-radius:12px;display:block;margin:0 auto;cursor:crosshair}
.chk{display:flex;align-items:center;gap:10px;margin:8px 0;color:var(--tx);font-size:.92rem;cursor:pointer;min-height:30px}
.chk input{width:19px;height:19px;accent-color:var(--ac);flex-shrink:0}
.row{display:flex;flex-wrap:wrap;gap:8px;margin-top:8px}
button,.btn{background:#166534;color:#fff;border:1px solid var(--bd);min-height:38px;padding:8px 13px;border-radius:8px;cursor:pointer;font-weight:600;font-size:.88rem;text-decoration:none;display:inline-flex;align-items:center;justify-content:center;gap:6px}
button.sec{background:#18291f}button.warn{background:#7c4a03;border-color:#b45309}button.del{background:#5f1a1a}button:hover{filter:brightness(1.12)}
.swatches{display:flex;flex-wrap:wrap;gap:6px;margin-top:6px}
.sw{padding:6px 10px;border-radius:7px;border:1px solid var(--bd);background:#08140c;color:#fff;cursor:pointer;font-size:.8rem}
.sw.sel{border-color:#fff;box-shadow:0 0 0 2px var(--ac)}
.savebar{position:fixed;left:0;right:0;bottom:0;background:rgba(8,20,12,.96);border-top:1px solid var(--bd);padding:10px 14px;display:flex;justify-content:center;gap:10px;z-index:20}
.savebar button{min-width:160px;justify-content:center}
table{width:100%;border-collapse:collapse;font-size:.8rem}th,td{padding:5px 6px;border-bottom:1px solid #163320;text-align:left}
#geoRes,#aptRes,#wifiRes{margin-top:6px;font-size:.82rem;color:var(--ac)}
#msg{position:fixed;top:14px;right:14px;background:#166534;color:#fff;padding:10px 14px;border-radius:8px;display:none;box-shadow:0 8px 24px rgba(0,0,0,.5);z-index:30}
.chips{display:flex;flex-wrap:wrap;gap:5px;margin-top:6px}
.chip{background:#132a1b;border:1px solid var(--bd);color:var(--tx);padding:3px 8px;border-radius:99px;font-size:.76rem;cursor:pointer}
.detailBox{background:#08140c;border:1px solid #183d25;border-radius:10px;padding:10px;font-size:.85rem}
.kv{display:grid;grid-template-columns:1fr 1fr;gap:4px 10px;margin-top:6px}.kv b{color:#fff}
.kpiRow{display:grid;grid-template-columns:repeat(auto-fit,minmax(88px,1fr));gap:6px;margin-bottom:10px}
.kpi{background:#08140c;border:1px solid var(--bd);border-radius:8px;padding:6px 8px;text-align:center}
.kpi b{display:block;font-size:1.05rem;color:var(--ac)}.kpi span{font-size:.7rem;color:var(--mu)}
.filterRow{display:flex;flex-wrap:wrap;gap:5px;align-items:center;margin:8px 0 6px}
.filterRow input{flex:1;min-width:130px;padding:5px 8px;font-size:.8rem}
.fchip{background:#0e1f14;color:var(--mu);border:1px solid var(--bd);padding:4px 8px;border-radius:99px;font-size:.75rem;cursor:pointer}
.fchip.on{background:#166534;color:#fff;border-color:var(--ac)}
th.sort{cursor:pointer;user-select:none}th.sort:hover{color:var(--ac)}
.detailBox a{color:var(--ac);text-decoration:none;font-weight:600;margin-right:10px;font-size:.78rem}
.detailBox a:hover{text-decoration:underline}
.wifiRow{display:flex;justify-content:space-between;align-items:center;padding:6px 8px;border-bottom:1px solid #163320;gap:6px}
.metarBar{display:none;background:#08140c;border:1px solid var(--bd);border-radius:8px;padding:6px 10px;margin-bottom:8px;font-size:.82rem;align-items:center;gap:8px;flex-wrap:wrap}
.metarBar.show{display:flex}
.mcat{font-weight:700;padding:1px 7px;border-radius:99px;font-size:.73rem;color:#000;background:#39ff74}
.recBar{display:flex;flex-wrap:wrap;gap:10px;font-size:.76rem;color:var(--mu);margin:0 0 8px}.recBar b{color:var(--tx)}
</style>
</head>
<body>
<main>
  <div class="top">
    <h1>CYD-FlightRadar <span id="ver" class="pill">v--</span></h1>
    <div style="display:flex;gap:6px;flex-wrap:wrap">
      <button class="sec" id="webAudioBtn" onclick="toggleWebAudio()">Browser Alert: Off</button>
      <button class="sec" onclick="act('refresh')">Refresh</button>
    </div>
  </div>
  <div class="status" id="stat">Connecting...</div>

  <div class="tabs">
    <button class="tab active" onclick="showTab('quick',this)">1. Live &amp; Start</button>
    <button class="tab" onclick="showTab('display',this)">2. Display &amp; Labels</button>
    <button class="tab" onclick="showTab('alerts',this)">3. Alerts &amp; Quiet</button>
    <button class="tab" onclick="showTab('system',this)">4. Wi-Fi &amp; System</button>
  </div>

  <!-- TAB 1: LIVE RADAR CANVAS + ADDRESS QUICK START -->
  <section id="pane-quick" class="pane active">
    <div class="card">
      <h2>Live Radar View (<span id="acCnt">0</span> aircraft)</h2>
      <div class="kpiRow">
        <div class="kpi"><b id="kTot">0</b><span>TOTAL</span></div>
        <div class="kpi"><b id="kAir">0</b><span>AIRBORNE</span></div>
        <div class="kpi"><b id="kMil">0</b><span>MILITARY</span></div>
        <div class="kpi"><b id="kWtc">0</b><span>WATCHED</span></div>
        <div class="kpi"><b id="kCls">--</b><span>CLOSEST</span></div>
      </div>
      <div class="metarBar" id="metarBar"></div>
      <div class="recBar" id="recBar"></div>
      <div class="radarWrap">
        <canvas id="radarCanvas" width="320" height="320"></canvas>
        <div>
          <div class="detailBox" id="selCard">
            <b style="color:var(--ac)">Click any aircraft on the radar</b>
            <p class="hint" style="margin:6px 0 0">Inspect callsign, tail registration, ICAO hex, category, squawk, altitude, speed, heading, vertical speed, distance, bearing &amp; exact position.</p>
          </div>
          <div class="filterRow">
            <span class="fchip on" data-f="all" onclick="setFlt('all',this)">All</span>
            <span class="fchip" data-f="air" onclick="setFlt('air',this)">Air</span>
            <span class="fchip" data-f="mil" onclick="setFlt('mil',this)">Mil</span>
            <span class="fchip" data-f="watch" onclick="setFlt('watch',this)">Watch</span>
            <span class="fchip" data-f="emg" onclick="setFlt('emg',this)">EMG</span>
            <input id="acSearch" type="text" placeholder="Filter cs/type/reg..." oninput="renderAcTable()">
            <button type="button" class="sec" style="padding:4px 8px;font-size:.75rem" onclick="exportCsv()">CSV</button>
          </div>
          <div style="overflow-x:auto;max-height:190px">
            <table><thead><tr>
              <th class="sort" onclick="setSort('cs')">Flight</th>
              <th>Type</th>
              <th class="sort" onclick="setSort('d')">Dist</th>
              <th class="sort" onclick="setSort('alt')">Alt</th>
              <th class="sort" onclick="setSort('spd')">Spd</th>
              <th>Tags</th>
            </tr></thead>
            <tbody id="acBody"><tr><td colspan="6" style="color:var(--mu)">Waiting...</td></tr></tbody></table>
          </div>
        </div>
      </div>
    </div>

    <div class="card">
      <h2>Set Home Location &amp; Range</h2>
      <p class="hint">Step 1: Search your city, ZIP, or address below (no typing coordinates needed!). Step 2: Tap <b>Save All Settings</b> at the bottom.</p>
      <div class="searchbar">
        <input id="geoQ" type="text" placeholder="City, street address, ZIP, or airport">
        <button onclick="findAddr()">Find Coords</button>
      </div>
      <div id="geoRes"></div>
      <div class="grid2">
        <div><label>Home Latitude</label><input id="homeLat" type="number" step="0.0001"></div>
        <div><label>Home Longitude</label><input id="homeLon" type="number" step="0.0001"></div>
        <div>
          <label>Radar Range (nm, 5-250)</label>
          <input id="radiusNm" type="number" min="5" max="250">
          <div class="chips">
            <span class="chip" onclick="$('radiusNm').value=10">10</span>
            <span class="chip" onclick="$('radiusNm').value=25">25</span>
            <span class="chip" onclick="$('radiusNm').value=50">50</span>
            <span class="chip" onclick="$('radiusNm').value=100">100</span>
            <span class="chip" onclick="$('radiusNm').value=150">150</span>
            <span class="chip" onclick="$('radiusNm').value=250">250</span>
          </div>
        </div>
        <div><label>Units</label><select id="units"><option value="0">Nautical miles / knots</option><option value="1">Kilometers / km/h</option></select></div>
      </div>
      <label class="chk"><input id="demoMode" type="checkbox">Demo Mode (simulated flights for testing)</label>
      <span class="tip">Turn this off once your location is saved to see live planes overhead.</span>
    </div>
  </section>

  <!-- TAB 2: DISPLAY, LABELS & AIRPORTS -->
  <section id="pane-display" class="pane">
    <div class="card">
      <h2>Themes, Labels &amp; Sidebar Details</h2>
      <label>Radar Color Theme</label>
      <div class="swatches" id="themeSwatches">
        <button type="button" class="sw" data-t="0" onclick="pickTheme(0)">&#9679; Green</button>
        <button type="button" class="sw" data-t="1" onclick="pickTheme(1)" style="color:#ffb347">&#9679; Amber</button>
        <button type="button" class="sw" data-t="2" onclick="pickTheme(2)" style="color:#38bdf8">&#9679; Cyan</button>
        <button type="button" class="sw" data-t="3" onclick="pickTheme(3)" style="color:#94a3b8">&#9679; Stealth</button>
        <button type="button" class="sw" data-t="4" onclick="pickTheme(4)" style="color:#f87171">&#9679; Night Red</button>
      </div>
      <input id="theme" type="hidden">
      <div class="grid2">
        <div><label>Language</label><select id="language"><option value="0">English</option><option value="1">Espanol</option><option value="2">Francais</option><option value="3">Deutsch</option></select></div>
        <div><label>On-Screen Aircraft Label Format</label><select id="labelFormat">
          <option value="0">Callsign (DAL123)</option>
          <option value="1">Callsign + Alt (DAL123 34k)</option>
          <option value="2">Alt + Speed (34k 450)</option>
          <option value="3">Callsign + Speed (DAL123 450)</option>
          <option value="4">Type + Alt (B738 34k)</option>
          <option value="5">Callsign + Alt + Spd</option>
        </select></div>
        <div><label>Screen Orientation</label><select id="rotation"><option value="1">Landscape (USB right)</option><option value="3">Flipped (USB left)</option></select></div>
        <div><label>FPS Cap</label><select id="fpsCap"><option value="15">15 FPS (eco)</option><option value="24">24 FPS</option><option value="30">30 FPS (smooth)</option><option value="45">45 FPS (turbo)</option></select></div>
        <div><label>CPU Clock</label><select id="cpuMhz"><option value="80">80 MHz (eco)</option><option value="160">160 MHz</option><option value="240">240 MHz (100% max)</option></select></div>
      </div>
      <label style="margin-top:10px">Sidebar Detail Fields (Page 1 when locked — tap card on CYD for Page 2!)</label>
      <div class="grid2">
        <label class="chk"><input id="dRoute" type="checkbox">Route / Airline / Model</label>
        <label class="chk"><input id="dDist" type="checkbox">Distance &amp; Bearing</label>
        <label class="chk"><input id="dAlt" type="checkbox">Altitude &amp; Climb Arrow</label>
        <label class="chk"><input id="dSpd" type="checkbox">Ground Speed</label>
        <label class="chk"><input id="dHdg" type="checkbox">Heading &amp; Vertical Speed</label>
        <label class="chk"><input id="dSqk" type="checkbox">Squawk Code</label>
        <label class="chk"><input id="dReg" type="checkbox">Tail Reg / ICAO Hex</label>
      </div>
      <label>Brightness: <b id="brVal">220</b>/255</label><input id="brightness" type="range" min="20" max="255" oninput="brVal.textContent=this.value">
      <div class="grid2">
        <label class="chk"><input id="invertColors" type="checkbox">Invert colors (ST7789/2USB)</label>
        <label class="chk"><input id="autoBrightness" type="checkbox">Auto-brightness (light sensor)</label>
        <label class="chk"><input id="showTrails" type="checkbox">Breadcrumb trails</label>
        <label class="chk"><input id="smoothMotion" type="checkbox">Smooth glide motion</label>
        <label class="chk"><input id="headingUp" type="checkbox">Heading-up mode</label>
        <label class="chk"><input id="routeLookup" type="checkbox">Route/model lookup (adsbdb.com)</label>
      </div>
      <span class="tip">Toggle <b>Invert colors</b> if white looks black or colors look reversed. <b>Heading-up</b> rotates the map so a locked plane points straight up.</span>
    </div>

    <div class="card">
      <h2>Auto-Sleep &amp; Altitude Filters</h2>
      <div class="grid2">
        <div><label>Screen Auto-Sleep Timeout (min, 0 = never)</label><input id="sleepTimeoutMin" type="number" min="0" max="240"></div>
        <div><label>Quick Filter</label><select id="altFilter"><option value="0">All</option><option value="1">Airborne only</option><option value="2">Low (&lt;10k)</option><option value="3">High (28k+)</option><option value="4">Military</option><option value="5">Watchlist</option></select></div>
      </div>
      <label class="chk"><input id="sleepOnlyQuiet" type="checkbox">Auto-sleep screen only during Quiet Hours (tap anywhere to wake)</label>
      <label>Min Altitude: <b id="minVal">0 ft</b></label><input id="minAltFt" type="range" min="0" max="45000" step="1000" oninput="minVal.textContent=this.value+' ft'">
      <label>Max Altitude: <b id="maxVal">50000 ft</b></label><input id="maxAltFt" type="range" min="0" max="50000" step="1000" oninput="maxVal.textContent=this.value+' ft'">
    </div>

    <div class="card">
      <h2>Nearest Airport Markers (max 8)</h2>
      <p class="hint">Shows airport diamonds &amp; collision-free codes on both the CYD screen and the live browser radar above. Works right after searching your address (even before saving!).</p>
      <div class="row" style="margin:0 0 8px">
        <button type="button" onclick="findNearestAirports()">Auto-Find Nearest Airports (up to 8)</button>
        <button type="button" class="sec" onclick="$('airportsStr').value='';$('aptRes').textContent='Cleared — tap Save All Settings.'">Clear</button>
      </div>
      <div id="aptRes"></div>
      <label>Airport Markers (<code>CODE:lat,lon;...</code>)</label>
      <input id="airportsStr" type="text" placeholder="EGLL:51.4700,-0.4543;EGKK:51.1537,-0.1821">
    </div>
  </section>

  <!-- TAB 3: ALERTS & QUIET HOURS -->
  <section id="pane-alerts" class="pane">
    <div class="card">
      <h2>Speaker Audio &amp; LED Alerts (GPIO 26)</h2>
      <div class="row" style="margin:0 0 8px">
        <button class="sec" onclick="act('mute')" id="muteBtn">Mute / Unmute</button>
        <button class="sec" onclick="act('beep')">Test Speaker Beep</button>
      </div>
      <label>Proximity Alert Radius (nm, 0 = off)</label><input id="proxAlertNm" type="number" min="0" max="100">
      <div class="grid2">
        <label class="chk"><input id="ledAlerts" type="checkbox">RGB LED alerts</label>
        <label class="chk"><input id="audioEnabled" type="checkbox">Enable speaker alerts</label>
        <label class="chk"><input id="aE" type="checkbox">Emergency (7500/7600/7700)</label>
        <label class="chk"><input id="aP" type="checkbox">Proximity breach</label>
        <label class="chk"><input id="aM" type="checkbox">Military (dbFlags)</label>
        <label class="chk"><input id="aG" type="checkbox">Government / interesting</label>
        <label class="chk"><input id="aH" type="checkbox">Helicopters</label>
        <label class="chk"><input id="aW" type="checkbox">Watchlist matches</label>
      </div>
      <label style="margin-top:10px">Custom Watchlist (callsign/airline/tail/type/hex)</label>
      <input id="watchlist" type="text" placeholder="DAL,UAL,B744,A388,C17,N123AB">
      <div class="chips">
        <span class="chip" onclick="addWatch('A388')">+ A388</span><span class="chip" onclick="addWatch('B744')">+ B744</span>
        <span class="chip" onclick="addWatch('C17')">+ C17</span><span class="chip" onclick="addWatch('RCH')">+ RCH</span>
        <span class="chip" onclick="addWatch('DAL')">+ DAL</span><span class="chip" onclick="addWatch('UAL')">+ UAL</span>
      </div>
    </div>

    <div class="card">
      <h2>Quiet Hours (NTP)</h2>
      <label class="chk"><input id="quietEnabled" type="checkbox">Enable Quiet Hours</label>
      <div class="grid2">
        <div><label>UTC Offset (-12..14)</label><input id="tzOffsetHours" type="number" min="-12" max="14"></div>
        <div><label>Start Hour (0-23)</label><input id="quietStartHr" type="number" min="0" max="23"></div>
        <div><label>End Hour (0-23)</label><input id="quietEndHr" type="number" min="0" max="23"></div>
      </div>
      <label class="chk"><input id="quietMuteAudio" type="checkbox">Mute audio in quiet hours</label>
      <label class="chk"><input id="quietAutoDim" type="checkbox">Dim screen in quiet hours</label>
      <label class="chk"><input id="quietNightTheme" type="checkbox">Auto-switch to Night Red theme</label>
      <label class="chk"><input id="nightClockMode" type="checkbox">Nightstand Big Clock + Weather during Quiet Hours</label>
      <label style="margin-top:8px">Webhook Alerts (Discord / ntfy.sh / Home Assistant)</label>
      <input id="webhookUrl" type="text" placeholder="https://ntfy.sh/your-topic or Discord webhook">
      <span class="tip">Sends a phone/PC alert when an Emergency, Watchlist, or Military flight enters range (10m cooldown).</span>
    </div>

    <div class="card">
      <h2>Nearby Cities &amp; Last 10 Flyovers</h2>
      <div class="row" style="margin:0 0 6px">
        <button type="button" onclick="findCities()">Auto-Find Nearby Cities (up to 6)</button>
        <button type="button" class="sec" onclick="$('citiesStr').value='';$('cityRes').textContent='Cleared — tap Save.'">Clear</button>
      </div>
      <div id="cityRes" class="hint"></div>
      <input id="citiesStr" type="text" placeholder="City:lat,lon;...">
      <h2 style="margin-top:14px">Color Mode, Auto-Zoom &amp; LED</h2>
      <div class="grid2">
        <div><label>Marker Color Mode</label><select id="colorMode"><option value="0">Altitude (rainbow)</option><option value="1">Vertical Rate (climb/desc)</option><option value="2">Role (Mil/Watch/Heli/Jet)</option></select></div>
        <div><label>RGB LED Mode</label><select id="ledMode"><option value="0">Off</option><option value="1">Alerts (EMG/Prox)</option><option value="2">Traffic Overhead Pulse</option></select></div>
      </div>
      <label class="chk"><input id="autoZoom" type="checkbox">Auto-Zoom Smart Range (expands when empty, zooms in when close)</label>
    </div>

    <div class="card">
      <h2>Watchlist Quick-Alert Packs</h2>
      <div class="chips">
        <span class="chip" onclick="addPack('C17,C5M,KC10,KC46,A400,KC135')">+ Mil Transports</span>
        <span class="chip" onclick="addPack('A388,B748,B744,A124')">+ Superheavies</span>
        <span class="chip" onclick="addPack('EC35,EC45,B407,H60,A109,R44')">+ Helis/MedEvac</span>
        <span class="chip" onclick="addPack('G650,GLF6,CL60,C56X,E55P')">+ Bizjets</span>
      </div>
      <h2 style="margin-top:14px">24-Hour Sky Traffic (this browser)</h2>
      <div id="hrChart" style="display:flex;align-items:flex-end;gap:2px;height:52px;margin:6px 0 4px"></div>
      <div id="histBox" class="hint" style="margin-top:8px">No notable flyovers yet.</div>
      <div id="diagBox" class="hint" style="margin-top:4px"></div>
    </div>
  </section>

  <!-- TAB 4: WI-FI MANAGER, SD, BACKUP & OTA -->
  <section id="pane-system" class="pane">
    <div class="card">
      <h2>Saved Wi-Fi Networks (switch without AP mode!)</h2>
      <p class="hint">Store up to 3 networks (home, office, hotspot). Passwords are never exported in JSON.</p>
      <div id="savedWifiList"></div>
      <div class="grid2" style="margin-top:8px">
        <div><label>Network Name (SSID)</label><input id="wifiSsid" type="text" placeholder="Scan or type SSID"></div>
        <div><label>Password</label><input id="wifiPass" type="password" placeholder="Leave blank if open"></div>
      </div>
      <div class="row">
        <button onclick="saveWifi(false)">Save Network</button>
        <button class="sec" onclick="saveWifi(true)">Save &amp; Connect Now</button>
        <button class="sec" onclick="scanWifi()">Scan Nearby</button>
      </div>
      <div id="wifiRes"></div>
    </div>

    <div class="card">
      <h2>Data Source (Auto-Failover Enabled!)</h2>
      <p class="hint">Public feeds automatically fail over across <b>adsb.fi</b>, <b>Airplanes.live</b>, and <b>adsb.lol</b> if one is down or rate-limited.</p>
      <div class="grid2">
        <div><label>Preferred Feed</label><select id="sourceMode">
          <option value="0">adsb.fi v2 (default, auto-failover)</option>
          <option value="3">Airplanes.live v2 (auto-failover)</option>
          <option value="1">adsb.lol v2 (auto-failover)</option>
          <option value="2">Custom aircraft.json URL (no failover)</option>
        </select></div>
        <div><label>Refresh Interval (sec)</label><input id="pollIntervalSec" type="number" min="5" max="600"></div>
      </div>
      <label>Custom aircraft.json URL (optional)</label><input id="customUrl" type="text" placeholder="http://tar1090.local:8080/data/aircraft.json">
    </div>

    <div class="card">
      <h2>Tools, Backup, microSD &amp; OTA</h2>
      <div class="row">
        <button class="sec" onclick="act('calibrate')">Touch Calibrate</button>
        <button class="sec" onclick="act('portal')">AP Wi-Fi Portal</button>
        <button class="sec" onclick="dlConfig()">Export config.json</button>
        <button class="sec" onclick="document.getElementById('impFile').click()">Import config.json</button>
        <input id="impFile" type="file" accept=".json" hidden onchange="impConfig(this)">
        <button class="warn" onclick="act('ota')">Check GitHub OTA</button>
        <button class="sec" onclick="act('reboot')">Reboot</button>
      </div>
      <div class="grid2" style="margin-top:8px">
        <label class="chk"><input id="invertTouchX" type="checkbox">Invert touch X axis</label>
        <label class="chk"><input id="invertTouchY" type="checkbox">Invert touch Y axis</label>
        <label class="chk"><input id="sdLogEnabled" type="checkbox">microSD CSV Logging</label>
      </div>
      <div class="row"><button class="sec" onclick="loadLogs()">List SD Logs</button></div>
      <div id="logs" style="margin-top:6px;color:var(--mu)"></div>
      <form method="POST" action="/api/ota-upload" enctype="multipart/form-data" class="row" style="margin-top:10px">
        <input type="file" name="firmware" accept=".bin" required>
        <button type="submit" class="sec">Upload firmware.bin</button>
      </form>
    </div>
  </section>
</main>
<div class="savebar"><button onclick="saveCfg()">Save All Settings</button></div>
<div id="msg"></div>

<script>
const $=id=>document.getElementById(id);
const numF=['homeLat','homeLon','radiusNm','pollIntervalSec','proxAlertNm','sourceMode','language','theme','units','rotation','fpsCap','cpuMhz','labelFormat','colorMode','ledMode','brightness','altFilter','minAltFt','maxAltFt','tzOffsetHours','quietStartHr','quietEndHr','sleepTimeoutMin'];
const txtF=['customUrl','webhookUrl','airportsStr','citiesStr','watchlist'];
const chkF=['invertColors','autoBrightness','showTrails','smoothMotion','headingUp','autoZoom','routeLookup','demoMode','ledAlerts','audioEnabled','quietEnabled','quietMuteAudio','quietAutoDim','quietNightTheme','nightClockMode','sleepOnlyQuiet','sdLogEnabled','invertTouchX','invertTouchY'];
let lastStatus={aircraft:[],radiusNm:25,theme:0,units:0,labelFormat:0},selHex='',sweep=0,tblFlt='all',sortKey='d',sortAsc=true,webAudioOn=false,seenAlertHex=new Set();
const themePal={0:['#093818','#1b8a3e','#39ff74'],1:['#3a2204','#a15c07','#ffb347'],2:['#082f49','#0284c7','#38bdf8'],3:['#1e293b','#475569','#94a3b8'],4:['#300707','#801515','#ef4444']};
const uiCss={0:['#061009','#0c1b11','#1d4b2c','#39ff74'],1:['#120b02','#1e1305','#6b4108','#ffb347'],2:['#030d14','#081926','#0c4a6e','#38bdf8'],3:['#0b0f14','#121821','#334155','#94a3b8'],4:['#0f0202','#1b0505','#5c1111','#f87171']};
function esc(s){return String(s??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));}
function applyUiTheme(t){const c=uiCss[t]||uiCss[0],r=document.documentElement.style;r.setProperty('--bg',c[0]);r.setProperty('--card',c[1]);r.setProperty('--bd',c[2]);r.setProperty('--ac',c[3]);}
function toast(t,ok=true){const m=$('msg');m.textContent=t;m.style.background=ok?'#166534':'#991b1b';m.style.display='block';setTimeout(()=>m.style.display='none',2500);}
function showTab(n,b){document.querySelectorAll('.pane').forEach(p=>p.classList.remove('active'));document.querySelectorAll('.tab').forEach(x=>x.classList.remove('active'));$('pane-'+n).classList.add('active');b.classList.add('active');if(n==='system')loadWifi();}
function pickTheme(t){$('theme').value=t;applyUiTheme(Number(t));document.querySelectorAll('.sw').forEach(b=>b.classList.toggle('sel',Number(b.dataset.t)===Number(t)));}
function setFlt(f,el){tblFlt=f;document.querySelectorAll('.fchip').forEach(c=>c.classList.remove('on'));el.classList.add('on');renderAcTable();}
function setSort(k){if(sortKey===k)sortAsc=!sortAsc;else{sortKey=k;sortAsc=(k==='cs'||k==='d');}renderAcTable();}
function toggleWebAudio(){webAudioOn=!webAudioOn;$('webAudioBtn').textContent='Browser Alert: '+(webAudioOn?'ON':'Off');if(webAudioOn)pingBrowser(880,1046);}
function pingBrowser(f1,f2){try{const ac=new(window.AudioContext||window.webkitAudioContext)();[f1,f2].forEach((f,i)=>{const o=ac.createOscillator(),g=ac.createGain();o.type='sine';o.frequency.value=f;g.gain.value=0.06;o.connect(g);g.connect(ac.destination);o.start(ac.currentTime+i*0.11);o.stop(ac.currentTime+i*0.11+0.1);});}catch(e){}}
function exportCsv(){
  const hdr='callsign,hex,reg,type,squawk,alt_ft,spd_kt,hdg,vs_fpm,dist_nm,brg,lat,lon,tags\n';
  const rows=(lastStatus.aircraft||[]).map(a=>[a.cs,a.hex,a.reg,a.t,a.sqk,a.gnd?0:a.alt,Math.round(a.spd),Math.round(a.hdg),a.vs,a.d.toFixed(1),Math.round(a.brg),a.lat.toFixed(4),a.lon.toFixed(4),a.f].map(v=>`"${String(v??'').replace(/"/g,'""')}"`).join(',')).join('\n');
  const u=URL.createObjectURL(new Blob([hdr+rows],{type:'text/csv'})),l=document.createElement('a');l.href=u;l.download='cyd-live-aircraft.csv';l.click();URL.revokeObjectURL(u);
}
function addWatch(tok){const c=$('watchlist').value.trim();const p=c?c.split(',').map(s=>s.trim().toUpperCase()):[];if(!p.includes(tok))p.push(tok);$('watchlist').value=p.join(',');toast('Added '+tok);}
function addPack(csv){const c=$('watchlist').value.trim();const p=c?c.split(',').map(s=>s.trim().toUpperCase()):[];csv.split(',').forEach(t=>{if(!p.includes(t))p.push(t);});$('watchlist').value=p.join(',');toast('Added preset pack — tap Save!');}
async function findCities(){
  const lat=parseFloat($('homeLat').value),lon=parseFloat($('homeLon').value);
  $('cityRes').textContent='Finding nearby cities...';
  const r=await fetch(`/api/cities/nearest?lat=${encodeURIComponent(lat)}&lon=${encodeURIComponent(lon)}`);
  const d=await r.json();
  if(!d.ok){$('cityRes').textContent=d.error||'No cities found.';return;}
  $('citiesStr').value=d.citiesStr;lastStatus.citiesStr=d.citiesStr;
  $('cityRes').textContent='Found: '+d.summary+' — tap Save!';
}
function updateHrChart(cnt){
  try{
    const k='cyd_hr_traffic',h=JSON.parse(localStorage.getItem(k)||'[]');while(h.length<24)h.push(0);
    const hr=new Date().getHours();h[hr]=Math.max(h[hr]||0,cnt||0);localStorage.setItem(k,JSON.stringify(h));
    const mx=Math.max(1,...h),el=$('hrChart');if(!el)return;
    el.innerHTML=h.map((v,i)=>`<div title="${i}:00 — max ${v}" style="flex:1;height:${Math.max(4,Math.round(v/mx*48))}px;background:${i===hr?'var(--ac)':'var(--bd)'};border-radius:2px 2px 0 0"></div>`).join('');
  }catch(e){}
}
async function findAddr(){
  const q=$('geoQ').value.trim();if(!q)return;$('geoRes').textContent='Searching...';
  const r=await fetch('/api/geocode?q='+encodeURIComponent(q));const d=await r.json();
  if(!d.ok){$('geoRes').textContent='Not found.';return;}
  $('homeLat').value=d.lat.toFixed(4);$('homeLon').value=d.lon.toFixed(4);
  $('geoRes').textContent='Found: '+d.name+' ('+d.lat.toFixed(4)+', '+d.lon.toFixed(4)+')';
}
async function findNearestAirports(){
  const lat=parseFloat($('homeLat').value),lon=parseFloat($('homeLon').value);
  if(!Number.isFinite(lat)||!Number.isFinite(lon)||(Math.abs(lat)<0.001&&Math.abs(lon)<0.001)){
    $('aptRes').textContent='Please set your Home Latitude/Longitude (or use Find Coords on Tab 1) first.';
    return;
  }
  $('aptRes').textContent='Searching nearby airports (Overpass + mirror + Nominatim)...';
  try{
    const r=await fetch(`/api/airports/nearest?lat=${encodeURIComponent(lat)}&lon=${encodeURIComponent(lon)}`);
    const d=await r.json();
    if(!d.ok||!d.airports||!d.airports.length){
      $('aptRes').textContent=d.error||'No airports found nearby — try again in a few seconds.';
      return;
    }
    const str=d.airports.map(a=>a.code+':'+a.lat.toFixed(4)+','+a.lon.toFixed(4)).join(';');
    $('airportsStr').value=str;
    lastStatus.airportsStr=str;lastStatus.homeLat=lat;lastStatus.homeLon=lon;
    $('aptRes').textContent='Found via '+(d.source||'OSM')+': '+d.airports.map(a=>a.code+' ('+a.dist.toFixed(1)+'nm)').join(', ')+' — tap Save All Settings!';
    toast('Airports added — tap Save!');
  }catch(e){$('aptRes').textContent='Network error while searching airports.';}
}
async function loadCfg(){
  const c=await (await fetch('/api/config')).json();
  numF.forEach(k=>{if($(k))$(k).value=c[k]??0});txtF.forEach(k=>{if($(k))$(k).value=c[k]??''});chkF.forEach(k=>{if($(k))$(k).checked=!!c[k]});
  pickTheme(c.theme||0);$('brVal').textContent=c.brightness;$('minVal').textContent=c.minAltFt+' ft';$('maxVal').textContent=c.maxAltFt+' ft';
  const m=c.alertMask||0;aE.checked=!!(m&1);aP.checked=!!(m&2);aM.checked=!!(m&4);aG.checked=!!(m&8);aH.checked=!!(m&16);aW.checked=!!(m&32);
  const dm=c.detailMask??127;dRoute.checked=!!(dm&1);dDist.checked=!!(dm&2);dAlt.checked=!!(dm&4);dSpd.checked=!!(dm&8);dHdg.checked=!!(dm&16);dSqk.checked=!!(dm&32);dReg.checked=!!(dm&64);
}
async function saveCfg(){
  const o={};numF.forEach(k=>o[k]=Number($(k).value));txtF.forEach(k=>o[k]=$(k).value);chkF.forEach(k=>o[k]=$(k).checked);
  o.alertMask=(aE.checked?1:0)|(aP.checked?2:0)|(aM.checked?4:0)|(aG.checked?8:0)|(aH.checked?16:0)|(aW.checked?32:0);
  o.detailMask=(dRoute.checked?1:0)|(dDist.checked?2:0)|(dAlt.checked?4:0)|(dSpd.checked?8:0)|(dHdg.checked?16:0)|(dSqk.checked?32:0)|(dReg.checked?64:0);
  const r=await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(o)});
  toast(r.ok?'Saved & applied live!':'Save failed',r.ok);
}
function dlConfig(){location.href='/api/config?download=1';}
async function impConfig(i){if(!i.files[0])return;const r=await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:await i.files[0].text()});toast(r.ok?'Imported!':'Invalid JSON',r.ok);if(r.ok)loadCfg();i.value='';}
async function act(a){const r=await fetch('/api/action',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({action:a})});toast(r.ok?('Sent: '+a):'Failed',r.ok);}
async function loadWifi(){
  const d=await (await fetch('/api/wifi')).json();
  const box=$('savedWifiList');
  box.innerHTML=d.networks.length?d.networks.map(n=>`<div class="wifiRow"><span><b>${esc(n.ssid)}</b> ${n.hasPass?'&#128274;':''}</span><span><button class="sec" data-act="conn" data-ssid="${esc(n.ssid)}">Connect</button> <button class="del" data-act="del" data-ssid="${esc(n.ssid)}">Del</button></span></div>`).join(''):'<p class="hint">No saved networks yet.</p>';
  box.querySelectorAll('button[data-ssid]').forEach(b=>b.onclick=()=>{if(b.dataset.act==='conn')connWifi(b.dataset.ssid);else delWifi(b.dataset.ssid);});
}
async function scanWifi(){
  $('wifiRes').textContent='Scanning...';const a=await (await fetch('/api/wifi/scan')).json();
  const box=$('wifiRes');
  box.innerHTML=a.map(n=>`<span class="chip" data-ssid="${esc(n.ssid)}">${esc(n.ssid)} (${n.rssi}dBm)</span>`).join(' ');
  box.querySelectorAll('.chip').forEach(c=>c.onclick=()=>{wifiSsid.value=c.dataset.ssid;});
}
async function saveWifi(conn){
  const r=await fetch('/api/wifi/save',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({ssid:wifiSsid.value,pass:wifiPass.value,connect:conn})});
  toast(r.ok?(conn?'Saved & connecting...':'Network saved!'):'Failed',r.ok);wifiPass.value='';loadWifi();
}
async function connWifi(s){const r=await fetch('/api/wifi/connect',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({ssid:s})});toast(r.ok?('Switching to '+s):'Connect failed',r.ok);}
async function delWifi(s){const r=await fetch('/api/wifi/delete',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({ssid:s})});toast(r.ok?'Removed':'Delete failed',r.ok);loadWifi();}
async function loadLogs(){const a=await (await fetch('/api/logs')).json();$('logs').innerHTML=a.length?a.map(x=>`<a class="btn sec" style="margin:3px" href="/api/log?name=${encodeURIComponent(x.name)}">${x.name} (${x.size}B)</a>`).join(''):'No SD logs found.';}
function altCol(a){if(a.gnd)return '#888';if(a.alt<5000)return '#ff9900';if(a.alt<15000)return '#ffee00';if(a.alt<28000)return '#00ff66';if(a.alt<38000)return '#00eeff';return '#ff55ff';}
function fmtLbl(a,fmt){const ak=a.gnd?'GND':Math.round(a.alt/1000)+'k',s=Math.round(a.spd);if(fmt==1)return a.cs+' '+ak;if(fmt==2)return ak+' '+s;if(fmt==3)return a.cs+' '+s;if(fmt==4)return (a.t||a.cs)+' '+ak;if(fmt==5)return a.cs+' '+ak+' '+s;return a.cs;}
function showSel(){
  const a=(lastStatus.aircraft||[]).find(x=>x.hex===selHex);if(!a)return;
  const adsbx=`https://globe.adsbexchange.com/?icao=${encodeURIComponent(a.hex)}`;
  const fr24=`https://www.flightradar24.com/${encodeURIComponent(a.cs)}`;
  const cpaTxt=(a.cpaE>0)?`<span>CPA: <b>${a.cpaD.toFixed(1)}nm in ${Math.floor(a.cpaE/60)}m${String(a.cpaE%60).padStart(2,'0')}s</b></span>`:'';
  $('selCard').innerHTML=`<b style="color:${a.emg?'#ff4444':'#fff'};font-size:1.05rem">${esc(a.cs)}</b> <span class="pill">${esc(a.t||'--')}</span> <span class="pill">${esc(a.hex)}</span><div class="kv"><span>Reg: <b>${esc(a.reg||'--')}</b></span><span>Sqk: <b>${esc(a.sqk||'--')}</b></span><span>Alt: <b>${a.gnd?'GND':a.alt+' ft'}</b></span><span>Spd: <b>${Math.round(a.spd)} kt</b></span><span>Dist: <b>${a.d.toFixed(1)} nm</b></span><span>Brg: <b>${Math.round(a.brg)}&deg;</b></span><span>Hdg: <b>${Math.round(a.hdg)}&deg;</b></span><span>VS: <b>${a.vs} fpm</b></span>${cpaTxt}<span>Lat: <b>${a.lat.toFixed(3)}</b></span><span>Lon: <b>${a.lon.toFixed(3)}</b></span></div><div style="margin-top:7px"><a href="${adsbx}" target="_blank" rel="noopener">ADSBexchange &nearr;</a><a href="${fr24}" target="_blank" rel="noopener">Flightradar24 &nearr;</a></div>`;
}
function renderAcTable(){
  const q=($('acSearch')?.value||'').trim().toUpperCase();
  let rows=(lastStatus.aircraft||[]).filter(a=>{
    if(tblFlt==='air'&&a.gnd)return false;
    if(tblFlt==='mil'&&!(a.f||'').includes('MIL'))return false;
    if(tblFlt==='watch'&&!(a.f||'').includes('W'))return false;
    if(tblFlt==='emg'&&!a.emg)return false;
    if(q&&!((a.cs||'').toUpperCase().includes(q)||(a.t||'').toUpperCase().includes(q)||(a.reg||'').toUpperCase().includes(q)||(a.hex||'').toUpperCase().includes(q)))return false;
    return true;
  });
  rows.sort((a,b)=>{
    const av=a[sortKey]??'',bv=b[sortKey]??'';
    if(typeof av==='string')return sortAsc?av.localeCompare(bv):bv.localeCompare(av);
    return sortAsc?(av-bv):(bv-av);
  });
  const body=$('acBody');
  body.innerHTML=rows.map(a=>`<tr style="cursor:pointer" data-hex="${esc(a.hex)}"><td><b>${esc(a.cs)}</b></td><td>${esc(a.t)}</td><td>${a.d.toFixed(1)}</td><td>${a.gnd?'GND':a.alt}</td><td>${Math.round(a.spd)}</td><td>${esc(a.f)}</td></tr>`).join('')||'<tr><td colspan="6" style="color:var(--mu)">No matches</td></tr>';
  body.querySelectorAll('tr[data-hex]').forEach(tr=>tr.onclick=()=>{selHex=tr.dataset.hex;showSel();});
}
function drawRadar(){
  const cv=$('radarCanvas'),ctx=cv.getContext('2d'),W=cv.width,C=W/2,R=C-18,pal=themePal[lastStatus.theme||0]||themePal[0];
  ctx.fillStyle='#000';ctx.fillRect(0,0,W,W);
  sweep=(sweep+1.8)%360;const sr=sweep*Math.PI/180;
  ctx.beginPath();ctx.moveTo(C,C);ctx.arc(C,C,R,sr-Math.PI/2-0.55,sr-Math.PI/2);ctx.closePath();
  ctx.fillStyle=pal[0];ctx.fill();
  ctx.strokeStyle=pal[2];ctx.lineWidth=2;ctx.beginPath();ctx.moveTo(C,C);ctx.lineTo(C+Math.sin(sr)*R,C-Math.cos(sr)*R);ctx.stroke();
  ctx.strokeStyle=pal[1];ctx.lineWidth=1;
  [0.25,0.5,0.75,1].forEach(f=>{ctx.beginPath();ctx.arc(C,C,R*f,0,Math.PI*2);ctx.stroke();});
  ctx.beginPath();ctx.moveTo(C-R,C);ctx.lineTo(C+R,C);ctx.moveTo(C,C-R);ctx.lineTo(C,C+R);ctx.stroke();
  ctx.fillStyle=pal[2];ctx.font='11px monospace';ctx.textAlign='center';
  ctx.fillText('N',C,12);ctx.fillText('S',C,W-5);ctx.fillText('W',9,C+4);ctx.fillText('E',W-9,C+4);
  const radNm=Math.max(1,lastStatus.radiusNm||25),fmt=lastStatus.labelFormat||0;
  // Range ring distance labels & subtle pulsing home beacon
  const dUnit=lastStatus.units?'km':'nm',dMul=lastStatus.units?1.852:1;
  ctx.fillStyle=pal[1];ctx.font='9px monospace';ctx.textAlign='left';
  ctx.fillText(Math.round(radNm*0.5*dMul)+dUnit,C+4,C-R*0.5+9);
  ctx.fillText(Math.round(radNm*dMul)+dUnit,C+4,C-R+10);
  const pr=3+Math.sin(performance.now()*0.005)*1.5;
  ctx.fillStyle=pal[2];ctx.beginPath();ctx.arc(C,C,pr,0,Math.PI*2);ctx.fill();
  // Draw up to 8 added airport markers with 4-anchor collision-free labels!
  const aptStr=(lastStatus.airportsStr||'').trim(),hLat=Number(lastStatus.homeLat||0),hLon=Number(lastStatus.homeLon||0);
  const aptBoxes=[];window._apts=[];
  if(aptStr&&(Math.abs(hLat)>0.001||Math.abs(hLon)>0.001)){
    ctx.font='9px monospace';
    aptStr.split(/[;\n]/).slice(0,8).forEach(ent=>{
      const m=ent.trim().match(/^([A-Za-z0-9]+)\s*:\s*([-\d.]+)\s*,\s*([-\d.]+)/);if(!m)return;
      const aLat=parseFloat(m[2]),aLon=parseFloat(m[3]);
      const dLat=(aLat-hLat)*Math.PI/180,dLon=(aLon-hLon)*Math.PI/180,avg=(aLat+hLat)*0.5*Math.PI/180;
      const nNm=dLat*3440.065,eNm=dLon*Math.cos(avg)*3440.065,dist=Math.hypot(eNm,nNm);
      let brg=Math.atan2(eNm,nNm)*180/Math.PI;if(brg<0)brg+=360;
      if(dist>radNm)return;
      const px=C+(eNm/radNm)*R,py=C-(nNm/radNm)*R;
      window._apts.push({code:m[1].toUpperCase(),lat:aLat,lon:aLon,dist,brg,px,py});
      ctx.strokeStyle='#ffffff';ctx.lineWidth=1.2;ctx.beginPath();
      ctx.moveTo(px,py-4);ctx.lineTo(px+4,py);ctx.lineTo(px,py+4);ctx.lineTo(px-4,py);ctx.closePath();ctx.stroke();
      const lbl=m[1].toUpperCase(),tw=ctx.measureText(lbl).width+2,th=10;
      const cands=[[px+6,py-5],[px-tw-6,py-5],[px-tw/2,py-14],[px-tw/2,py+6]];
      for(const [lx,ly] of cands){
        if(lx<2||lx+tw>W-2||ly<2||ly+th>W-2)continue;
        if(aptBoxes.some(b=>!(lx+tw<b[0]||b[0]+b[2]<lx||ly+th<b[1]||b[1]+b[3]<ly)))continue;
        ctx.fillStyle='rgba(0,0,0,0.75)';ctx.fillRect(lx-1,ly,tw+2,th);
        ctx.fillStyle='#ffffff';ctx.textAlign='left';ctx.fillText(lbl,lx,ly+8);
        aptBoxes.push([lx,ly,tw,th]);break;
      }
    });
  }
  const cStr=(lastStatus.citiesStr||'').trim();
  if(cStr&&(Math.abs(hLat)>0.001||Math.abs(hLon)>0.001)){
    ctx.font='8px monospace';ctx.fillStyle='rgba(160,180,170,0.65)';ctx.textAlign='left';
    cStr.split(/[;\n]/).slice(0,6).forEach(ent=>{
      const m=ent.trim().match(/^([^:]+):([-\d.]+),([-\d.]+)/);if(!m)return;
      const dLat=(parseFloat(m[2])-hLat)*Math.PI/180,dLon=(parseFloat(m[3])-hLon)*Math.PI/180,avg=(parseFloat(m[2])+hLat)*0.5*Math.PI/180;
      const nNm=dLat*3440.065,eNm=dLon*Math.cos(avg)*3440.065;if(Math.hypot(eNm,nNm)>radNm)return;
      const px=C+(eNm/radNm)*R,py=C-(nNm/radNm)*R;
      ctx.beginPath();ctx.arc(px,py,1.5,0,Math.PI*2);ctx.fill();ctx.fillText(m[1],px+3,py+3);
    });
  }
  (lastStatus.aircraft||[]).forEach(a=>{
    const br=a.brg*Math.PI/180,px=C+Math.sin(br)*(Math.min(a.d,radNm)/radNm)*R,py=C-Math.cos(br)*(Math.min(a.d,radNm)/radNm)*R;
    a._px=px;a._py=py;const hr=a.hdg*Math.PI/180;ctx.save();ctx.translate(px,py);ctx.rotate(hr);
    ctx.fillStyle=a.emg?'#ff3333':altCol(a);ctx.beginPath();ctx.moveTo(0,-6);ctx.lineTo(-4,4);ctx.lineTo(4,4);ctx.closePath();ctx.fill();ctx.restore();
    if(a.hex===selHex){
      // Matching ATC dotted home-bearing line + dashed forward track projection
      ctx.save();ctx.setLineDash([3,4]);ctx.strokeStyle=pal[1];ctx.lineWidth=1;
      ctx.beginPath();ctx.moveTo(C,C);ctx.lineTo(px,py);ctx.stroke();
      if(!a.gnd&&a.spd>20){
        ctx.strokeStyle=pal[2];ctx.lineWidth=1.2;ctx.beginPath();ctx.moveTo(px,py);
        ctx.lineTo(px+Math.sin(hr)*46,py-Math.cos(hr)*46);ctx.stroke();
      }
      ctx.restore();
      ctx.strokeStyle='#fff';ctx.lineWidth=1.5;ctx.strokeRect(px-9,py-9,18,18);
    }
    ctx.fillStyle=a.hex===selHex?'#fff':altCol(a);ctx.textAlign='left';ctx.font='10px monospace';ctx.fillText(fmtLbl(a,fmt),px+7,py+3);
  });
  requestAnimationFrame(drawRadar);
}
$('radarCanvas').addEventListener('click',e=>{
  const r=$('radarCanvas').getBoundingClientRect(),sx=(e.clientX-r.left)*(320/r.width),sy=(e.clientY-r.top)*(320/r.height);
  let best=null,bd=900;(lastStatus.aircraft||[]).forEach(a=>{const d=(sx-a._px)**2+(sy-a._py)**2;if(d<bd){bd=d;best=a;}});
  let bestApt=null,bad=256;(window._apts||[]).forEach(ap=>{const d=(sx-ap.px)**2+(sy-ap.py)**2;if(d<bad){bad=d;bestApt=ap;}});
  if(bestApt&&(!best||bad<bd)){
    selHex='';
    const gUrl=`https://www.google.com/maps?q=${bestApt.lat},${bestApt.lon}`;
    const sUrl=`https://skyvector.com/airport/${encodeURIComponent(bestApt.code)}`;
    $('selCard').innerHTML=`<b style="color:#fff;font-size:1.05rem">&#9992; Airport ${esc(bestApt.code)}</b><div class="kv"><span>Dist: <b>${bestApt.dist.toFixed(1)} nm</b></span><span>Brg: <b>${Math.round(bestApt.brg)}&deg;</b></span><span>Lat: <b>${bestApt.lat.toFixed(4)}</b></span><span>Lon: <b>${bestApt.lon.toFixed(4)}</b></span></div><div style="margin-top:7px"><a href="${gUrl}" target="_blank" rel="noopener">Google Maps &nearr;</a><a href="${sUrl}" target="_blank" rel="noopener">SkyVector Info &nearr;</a></div>`;
    return;
  }
  if(best){selHex=best.hex;showSel();}
});
async function loadStatus(){
  try{
    const s=await (await fetch('/api/status')).json();lastStatus=s;
    $('ver').textContent='v'+s.version+' '+s.variant;
    $('stat').textContent=`Wi-Fi: ${s.ip} (${s.rssi} dBm) | Feed: ${s.activeFeed||'--'} (${s.fetchMs||0}ms) | ${s.cpuMhz||240}MHz | ${s.fps.toFixed(1)}/${s.fpsCap||30} FPS | Heap ${Math.round(s.freeHeap/1024)} KB | SD ${s.sdMounted?'OK':'--'} | ${s.muted?'MUTED':'SND'} | OTA: ${s.otaStatus}`;
    $('muteBtn').textContent=s.muted?'Unmute Speaker':'Mute Speaker';$('acCnt').textContent=s.aircraftCount;
    const air=(s.aircraft||[]).filter(a=>!a.gnd);
    $('kTot').textContent=s.aircraftCount;$('kAir').textContent=air.length;$('kMil').textContent=s.milCount||0;$('kWtc').textContent=s.watchCount||0;
    $('kCls').textContent=air.length?(Math.min(...air.map(a=>a.d)).toFixed(1)+(s.units?'km':'nm')):'--';
    const mb=$('metarBar');
    if(s.metar&&s.metar.valid){
      const mc={VFR:'#39ff74',MVFR:'#38bdf8',IFR:'#ff5555',LIFR:'#f472b6'}[s.metar.cat]||'#39ff74';
      const md={VFR:'Clear / Good vis',MVFR:'Marginal / Cloudy',IFR:'Low vis / Rain or fog',LIFR:'Very poor / Dense fog'}[s.metar.cat]||'';
      const altTxt=s.metar.altim>0?(s.metar.altim>500?(Math.round(s.metar.altim)+' hPa'):(s.metar.altim.toFixed(2)+' inHg')):'';
      mb.innerHTML=`<span class="mcat" style="background:${mc}" title="${esc(md)}">${esc(s.metar.cat)}</span><b>${esc(s.metar.st)}</b><span>${esc(md)}</span><span>&bull; Wind ${s.metar.wspd>0?esc(s.metar.wdir)+'&deg; @ '+s.metar.wspd+'kt':'Calm'}</span>${s.metar.hasTemp?`<span>${s.metar.temp}&deg;C (${Math.round(s.metar.temp*9/5+32)}&deg;F)</span>`:''}${s.metar.vis?`<span>Vis ${esc(s.metar.vis)}mi</span>`:''}${altTxt?`<span>${altTxt}</span>`:''}`;
      mb.classList.add('show');
    }else mb.classList.remove('show');
    const rb=$('recBar');
    if(s.stats){
      const st=s.stats;
      rb.innerHTML=`<span>Session Unique: <b>${st.uniq||0}</b></span>${st.cCs?`<span>Closest: <b>${esc(st.cCs)} (${st.cNm.toFixed(1)}nm)</b></span>`:''}${st.hCs?`<span>Highest: <b>${esc(st.hCs)} (${st.hAlt}ft)</b></span>`:''}${st.fCs?`<span>Fastest: <b>${esc(st.fCs)} (${Math.round(st.fKt)}kt)</b></span>`:''}`;
    }
    updateHrChart(s.aircraftCount||0);
    if($('histBox')&&s.flyovers){
      $('histBox').innerHTML=s.flyovers.length?'<b>Last Flyovers:</b> '+s.flyovers.map(f=>`${esc(f.t)} ${esc(f.r)} <b>${esc(f.cs)}</b> (${f.d.toFixed(1)}nm)`).join(' &bull; '):'No notable flyovers yet.';
    }
    if($('diagBox')&&s.feeds){
      $('diagBox').textContent='Feed Health: '+s.feeds.map(f=>`${f.b}:${f.cd?'COOLDOWN':'OK'}`).join(' | ');
    }
    if(webAudioOn){
      (s.aircraft||[]).forEach(a=>{
        if((a.emg||(a.f||'').includes('W'))&&!seenAlertHex.has(a.hex)){
          seenAlertHex.add(a.hex);pingBrowser(a.emg?1320:880,a.emg?1760:1175);
        }
      });
    }
    renderAcTable();
    if(selHex)showSel();
  }catch(e){}
}
loadCfg();loadStatus();drawRadar();setInterval(loadStatus,3500);
</script>
</body></html>)rawliteral";

void registerRoutes(AppSettings& settings, const RadarSnapshot& snapshot,
                    float& currentFps, bool& quietActive, bool& tempMuted) {
    s_server.on("/", HTTP_GET, []() {
        static const char* ETAG = "\"v" APP_VERSION "\"";
        if (s_server.hasHeader("If-None-Match") && s_server.header("If-None-Match") == ETAG) {
            s_server.sendHeader("ETag", ETAG);
            s_server.send(304, "text/plain", "");
            return;
        }
        s_server.sendHeader("ETag", ETAG);
        s_server.sendHeader("Cache-Control", "no-cache");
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
        if (!SettingsStore::applyJson(settings, s_server.arg("plain").c_str())) {
            s_server.send(400, "application/json", "{\"ok\":false,\"error\":\"invalid json\"}");
            return;
        }
        SettingsStore::save(settings);
        s_pendingAction = LAN_ACTION_SETTINGS_CHANGED;
        s_server.send(200, "application/json", "{\"ok\":true}");
    });

    // Address / city / airport geocoder (shared GeoService used by BOTH CYD & Web UI)
    s_server.on("/api/geocode", HTTP_GET, []() {
        String q = s_server.arg("q");
        q.trim();
        double lat = 0.0, lon = 0.0;
        String name, err;
        if (!GeoService::geocodeAddress(q.c_str(), lat, lon, name, err)) {
            JsonDocument out;
            out["ok"] = false;
            out["error"] = err;
            String resp;
            serializeJson(out, resp);
            s_server.send(404, "application/json", resp);
            return;
        }
        JsonDocument out;
        out["ok"]   = true;
        out["lat"]  = lat;
        out["lon"]  = lon;
        out["name"] = name;
        String resp;
        serializeJson(out, resp);
        s_server.send(200, "application/json", resp);
    });

    // 3 nearest airports lookup (shared GeoService: ?lat=&lon=, 3-tier failover)
    s_server.on("/api/airports/nearest", HTTP_GET, [&settings]() {
        double hLat = settings.homeLat;
        double hLon = settings.homeLon;
        if (s_server.hasArg("lat") && s_server.hasArg("lon")) {
            double qLat = strtod(s_server.arg("lat").c_str(), nullptr);
            double qLon = strtod(s_server.arg("lon").c_str(), nullptr);
            if (std::isfinite(qLat) && std::isfinite(qLon) &&
                qLat >= -90.0 && qLat <= 90.0 && qLon >= -180.0 && qLon <= 180.0) {
                hLat = qLat;
                hLon = qLon;
            }
        }
        char aptsStr[AIRPORTS_STR_MAX_LEN];
        String summary, source, err, arrJson;
        bool ok = GeoService::findNearestAirports(hLat, hLon, aptsStr, sizeof(aptsStr),
                                                  summary, source, err, &arrJson);
        String resp;
        resp.reserve(arrJson.length() + 128);
        resp = ok ? "{\"ok\":true,\"source\":\"" : "{\"ok\":false,\"error\":\"";
        resp += ok ? source : err;
        resp += "\",\"airports\":";
        resp += arrJson;
        resp += "}";
        s_server.send(ok ? 200 : 502, "application/json", resp);
    });

    s_server.on("/api/cities/nearest", HTTP_GET, [&settings]() {
        double hLat = s_server.hasArg("lat") ? strtod(s_server.arg("lat").c_str(), nullptr) : settings.homeLat;
        double hLon = s_server.hasArg("lon") ? strtod(s_server.arg("lon").c_str(), nullptr) : settings.homeLon;
        char cBuf[CITIES_STR_MAX_LEN];
        String summary, err;
        bool ok = GeoService::findNearbyCities(hLat, hLon, cBuf, sizeof(cBuf), summary, err);
        JsonDocument out;
        out["ok"]        = ok;
        out["citiesStr"] = cBuf;
        out["summary"]   = summary;
        out["error"]     = err;
        String resp;
        serializeJson(out, resp);
        s_server.send(ok ? 200 : 502, "application/json", resp);
    });

    // Saved Multi-SSID Wi-Fi Manager APIs (NEVER exposes passwords!)
    s_server.on("/api/wifi", HTTP_GET, []() {
        SavedWifi list[MAX_SAVED_WIFI];
        SettingsStore::loadSavedWifi(list);
        JsonDocument doc;
        JsonArray arr = doc["networks"].to<JsonArray>();
        for (int i = 0; i < MAX_SAVED_WIFI; ++i) {
            if (list[i].ssid[0] == '\0') continue;
            JsonObject o = arr.add<JsonObject>();
            o["ssid"]    = list[i].ssid;
            o["hasPass"] = (list[i].pass[0] != '\0');
        }
        String out;
        serializeJson(doc, out);
        s_server.send(200, "application/json", out);
    });

    s_server.on("/api/wifi/scan", HTTP_GET, []() {
        int n = WiFi.scanNetworks(false, false);
        JsonDocument doc;
        JsonArray arr = doc.to<JsonArray>();
        int lim = (n > 15) ? 15 : n;
        for (int i = 0; i < lim; ++i) {
            JsonObject o = arr.add<JsonObject>();
            o["ssid"] = WiFi.SSID(i);
            o["rssi"] = WiFi.RSSI(i);
        }
        WiFi.scanDelete();
        String out;
        serializeJson(doc, out);
        s_server.send(200, "application/json", out);
    });

    s_server.on("/api/wifi/save", HTTP_POST, []() {
        JsonDocument doc;
        if (!s_server.hasArg("plain") || deserializeJson(doc, s_server.arg("plain"))) {
            s_server.send(400, "application/json", "{\"ok\":false}");
            return;
        }
        const char* ssid = doc["ssid"] | "";
        const char* pass = doc["pass"] | "";
        bool conn = doc["connect"] | false;
        if (!SettingsStore::addOrUpdateSavedWifi(ssid, pass)) {
            s_server.send(400, "application/json", "{\"ok\":false}");
            return;
        }
        s_server.send(200, "application/json", "{\"ok\":true}");
        if (conn) {
            delay(150);
            WiFi.disconnect(false);
            WiFi.begin(ssid, pass);
        }
    });

    s_server.on("/api/wifi/connect", HTTP_POST, []() {
        JsonDocument doc;
        if (!s_server.hasArg("plain") || deserializeJson(doc, s_server.arg("plain"))) {
            s_server.send(400, "application/json", "{\"ok\":false}");
            return;
        }
        const char* ssid = doc["ssid"] | "";
        SavedWifi list[MAX_SAVED_WIFI];
        SettingsStore::loadSavedWifi(list);
        for (int i = 0; i < MAX_SAVED_WIFI; ++i) {
            if (strcmp(list[i].ssid, ssid) == 0) {
                s_server.send(200, "application/json", "{\"ok\":true}");
                delay(150);
                WiFi.disconnect(false);
                WiFi.begin(list[i].ssid, list[i].pass);
                return;
            }
        }
        s_server.send(404, "application/json", "{\"ok\":false}");
    });

    s_server.on("/api/wifi/delete", HTTP_POST, []() {
        JsonDocument doc;
        if (!s_server.hasArg("plain") || deserializeJson(doc, s_server.arg("plain"))) {
            s_server.send(400, "application/json", "{\"ok\":false}");
            return;
        }
        SettingsStore::removeSavedWifi(doc["ssid"] | "");
        s_server.send(200, "application/json", "{\"ok\":true}");
    });

    // Zero-churn /api/status (stack flags buffer + single String reserve!)
    s_server.on("/api/status", HTTP_GET, [&settings, &snapshot, &currentFps, &quietActive, &tempMuted]() {
        JsonDocument doc;
        doc["version"]       = APP_VERSION;
        doc["variant"]       = CYD_VARIANT_NAME;
        doc["ip"]            = WiFi.localIP().toString();
        doc["rssi"]          = snapshot.wifiRssi;
        doc["uptimeSec"]     = millis() / 1000UL;
        doc["freeHeap"]      = ESP.getFreeHeap();
        doc["minHeap"]       = ESP.getMinFreeHeap();
        doc["fps"]           = currentFps;
        doc["fpsCap"]        = settings.fpsCap;
        doc["cpuMhz"]        = settings.cpuMhz;
        doc["radiusNm"]      = settings.radiusNm;
        doc["homeLat"]       = settings.homeLat;
        doc["homeLon"]       = settings.homeLon;
        doc["airportsStr"]   = settings.airportsStr;
        doc["citiesStr"]     = settings.citiesStr;
        doc["activeFeed"]    = snapshot.activeFeed;
        doc["fetchMs"]       = snapshot.fetchDurationMs;
        doc["theme"]         = settings.theme;
        {
            FlyoverEntry fl[MAX_FLYOVER_LOG];
            uint8_t fcnt = AdsbClient::getFlyoverLog(fl);
            JsonArray farr = doc["flyovers"].to<JsonArray>();
            for (uint8_t i = 0; i < fcnt && i < 6; ++i) {
                JsonObject fo = farr.add<JsonObject>();
                fo["t"] = fl[i].timeStr;
                fo["r"] = fl[i].reason;
                fo["cs"] = fl[i].callsign;
                fo["d"] = fl[i].distNm;
            }
            FeedHealth fh[4];
            AdsbClient::getFeedHealth(fh);
            JsonArray hArr = doc["feeds"].to<JsonArray>();
            for (int i = 0; i < 4; ++i) {
                JsonObject ho = hArr.add<JsonObject>();
                ho["b"] = fh[i].badge;
                ho["cd"] = fh[i].coolingDown;
            }
        }
        if (snapshot.metar.valid) {
            JsonObject m = doc["metar"].to<JsonObject>();
            m["valid"]   = true;
            m["st"]      = snapshot.metar.station;
            m["cat"]     = snapshot.metar.fltCat;
            m["wdir"]    = snapshot.metar.windDir;
            m["wspd"]    = snapshot.metar.windKt;
            m["hasTemp"] = snapshot.metar.hasTemp;
            m["temp"]    = snapshot.metar.tempC;
            m["vis"]     = snapshot.metar.visib;
            m["altim"]   = snapshot.metar.altim;
        }
        JsonObject st = doc["stats"].to<JsonObject>();
        st["uniq"] = snapshot.stats.uniqueSeen;
        st["cNm"]  = snapshot.stats.closestDistNm;
        st["cCs"]  = snapshot.stats.closestCs;
        st["hAlt"] = snapshot.stats.highestAltFt;
        st["hCs"]  = snapshot.stats.highestCs;
        st["fKt"]  = snapshot.stats.fastestKt;
        st["fCs"]  = snapshot.stats.fastestCs;
        doc["units"]         = settings.units;
        doc["labelFormat"]   = settings.labelFormat;
        doc["aircraftCount"] = snapshot.count;
        doc["milCount"]      = snapshot.milCount;
        doc["watchCount"]    = snapshot.watchCount;
        doc["sdMounted"]     = SdLogger::isMounted();
        doc["quietActive"]   = quietActive;
        doc["muted"]         = tempMuted;
        doc["lastHttpCode"]  = snapshot.lastHttpCode;
        doc["otaStatus"]     = OtaUpdater::lastStatus();

        JsonArray arr = doc["aircraft"].to<JsonArray>();
        uint16_t maxRows = (snapshot.count < 32) ? snapshot.count : 32;
        for (uint16_t i = 0; i < maxRows; ++i) {
            const AircraftData& ac = snapshot.aircraft[i];
            JsonObject o = arr.add<JsonObject>();
            o["hex"] = ac.hex;
            o["cs"]  = ac.callsign;
            o["reg"] = ac.reg;
            o["t"]   = ac.type;
            o["sqk"] = ac.squawk;
            o["d"]   = ac.distanceNm;
            o["brg"] = ac.bearingDeg;
            o["alt"] = ac.altitudeFt;
            o["vs"]  = ac.vertRateFpm;
            o["gnd"] = ac.onGround;
            o["emg"] = ac.emergency;
            o["spd"] = ac.speedKt;
            o["hdg"] = ac.headingDeg;
            o["cpaD"] = ac.cpaDistNm;
            o["cpaE"] = ac.cpaEtaSec;
            o["lat"] = ac.lat;
            o["lon"] = ac.lon;

            char flags[20];
            flags[0] = '\0';
            if (ac.emergency)                    strlcat(flags, "EMG ", sizeof(flags));
            if (ac.watched)                      strlcat(flags, "W ", sizeof(flags));
            if (ac.dbFlags & DBFLAG_MILITARY)    strlcat(flags, "MIL ", sizeof(flags));
            if (ac.dbFlags & DBFLAG_INTERESTING) strlcat(flags, "GOV", sizeof(flags));
            size_t fl = strlen(flags);
            if (fl > 0 && flags[fl - 1] == ' ') flags[fl - 1] = '\0';
            o["f"] = flags;
        }

        // Reusable static String buffer eliminates heap malloc/free churn on 3.5s polls
        static String s_statusBuf;
        s_statusBuf.remove(0);
        if (s_statusBuf.length() == 0) s_statusBuf.reserve(3072);
        serializeJson(doc, s_statusBuf);
        s_server.send(200, "application/json", s_statusBuf);
    });

    s_server.on("/api/action", HTTP_POST, []() {
        JsonDocument doc;
        if (!s_server.hasArg("plain") || deserializeJson(doc, s_server.arg("plain"))) {
            s_server.send(400, "application/json", "{\"ok\":false}");
            return;
        }
        const char* a = doc["action"] | "";
        if (strcmp(a, "calibrate") == 0)    s_pendingAction = LAN_ACTION_CALIBRATE;
        else if (strcmp(a, "mute") == 0)    s_pendingAction = LAN_ACTION_TOGGLE_MUTE;
        else if (strcmp(a, "beep") == 0)    s_pendingAction = LAN_ACTION_TEST_BEEP;
        else if (strcmp(a, "refresh") == 0) s_pendingAction = LAN_ACTION_REFRESH;
        else if (strcmp(a, "portal") == 0)  s_pendingAction = LAN_ACTION_OPEN_PORTAL;
        else if (strcmp(a, "ota") == 0)     s_pendingAction = LAN_ACTION_CHECK_OTA;
        else if (strcmp(a, "reboot") == 0)  s_pendingAction = LAN_ACTION_REBOOT;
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
                AdsbClient::setPaused(true);
                uint32_t waitStart = millis();
                while (AdsbClient::isBusy() && (millis() - waitStart) < 3000UL) delay(15);
                s_otaUploadOk = Update.begin(UPDATE_SIZE_UNKNOWN);
            } else if (upload.status == UPLOAD_FILE_WRITE && s_otaUploadOk) {
                if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
                    s_otaUploadOk = false;
                    Update.abort();
                }
            } else if (upload.status == UPLOAD_FILE_END) {
                if (s_otaUploadOk) {
                    s_otaUploadOk = Update.end(true);
                } else {
                    Update.abort();
                }
                if (!s_otaUploadOk) AdsbClient::setPaused(false);
            } else if (upload.status == UPLOAD_FILE_ABORTED) {
                Update.abort();
                s_otaUploadOk = false;
                AdsbClient::setPaused(false);
            }
        }
    );

    s_server.onNotFound([]() { s_server.send(404, "text/plain", "Not found"); });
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
    static const char* COLLECT_HDRS[] = {"If-None-Match"};
    s_server.collectHeaders(COLLECT_HDRS, 1);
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

    if (!s_running && WiFi.status() == WL_CONNECTED) start();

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
