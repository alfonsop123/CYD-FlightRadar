#include "lan_web.h"

#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>

#include "ota_updater.h"
#include "sd_logger.h"
#include "settings.h"

namespace {

WebServer s_server(80);
bool      s_running       = false;
bool      s_mdnsStarted   = false;
LanAction s_pendingAction = LAN_ACTION_NONE;
bool      s_otaUploadOk   = false;

// Served straight from Flash (PROGMEM) -> 0 bytes heap allocated for HTML template!
const char INDEX_HTML[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>CYD-FlightRadar Dashboard</title>
<style>
:root{color-scheme:dark;--bg:#07100a;--card:#0e1c13;--bd:#1e4a2b;--ac:#39ff74;--tx:#e6f4ea;--mu:#8ba693;--wn:#ffb347;--er:#ff5b5b}
*{box-sizing:border-box}body{margin:0;padding:16px;font:14px/1.45 system-ui,sans-serif;background:var(--bg);color:var(--tx)}
main{max-width:900px;margin:0 auto}h1{margin:0 0 4px;font-size:1.5rem;color:#fff}h2{margin:0 0 10px;font-size:1.05rem;color:var(--ac)}
.sub{color:var(--mu);margin-bottom:14px}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(270px,1fr));gap:12px}
.card{background:var(--card);border:1px solid var(--bd);border-radius:10px;padding:14px;margin-bottom:12px}
label{display:block;font-size:.82rem;color:var(--mu);margin:8px 0 3px}
input[type=text],input[type=number],select{width:100%;padding:7px 9px;background:#08130c;border:1px solid var(--bd);border-radius:6px;color:#fff}
input[type=range]{width:100%}.chk{display:flex;align-items:center;gap:8px;margin:6px 0;color:var(--tx);font-size:.9rem}
.chk input{width:auto}.row{display:flex;flex-wrap:wrap;gap:8px;margin-top:10px}
button,.btn{background:#166534;color:#fff;border:1px solid var(--bd);padding:8px 12px;border-radius:7px;cursor:pointer;font-weight:600;text-decoration:none;display:inline-block}
button.sec{background:#1d2b22}button.warn{background:#7c4a03}button:hover{filter:brightness(1.15)}
table{width:100%;border-collapse:collapse;font-size:.82rem}th,td{padding:5px 6px;border-bottom:1px solid #163320;text-align:left}
.pill{display:inline-block;padding:2px 7px;border-radius:99px;font-size:.75rem;background:#163320;color:var(--ac);margin-right:4px}
#msg{position:fixed;bottom:14px;right:14px;background:#166534;color:#fff;padding:10px 14px;border-radius:8px;display:none;box-shadow:0 6px 20px rgba(0,0,0,.5)}
</style>
</head>
<body>
<main>
  <h1>CYD-FlightRadar <span id="ver" class="pill">v--</span></h1>
  <div class="sub" id="stat">Loading live telemetry...</div>

  <div class="card">
    <h2>Quick Actions</h2>
    <div class="row">
      <button onclick="act('refresh')">Refresh Now</button>
      <button class="sec" onclick="act('mute')" id="muteBtn">Mute / Unmute</button>
      <button class="sec" onclick="act('calibrate')">Touch Calibrate</button>
      <button class="sec" onclick="dlConfig()">Export config.json</button>
      <button class="sec" onclick="document.getElementById('impFile').click()">Import config.json</button>
      <input id="impFile" type="file" accept=".json" hidden onchange="impConfig(this)">
      <button class="warn" onclick="act('ota')">Check GitHub OTA</button>
      <button class="sec" onclick="act('portal')">AP Wi-Fi Portal</button>
      <button class="sec" onclick="act('reboot')">Reboot</button>
    </div>
  </div>

  <div class="card">
    <h2>Live Aircraft (<span id="acCnt">0</span>)</h2>
    <div style="overflow-x:auto">
      <table><thead><tr><th>Callsign</th><th>Type</th><th>Dist</th><th>Alt</th><th>Spd</th><th>Hdg</th><th>Flags</th></tr></thead>
      <tbody id="acBody"><tr><td colspan="7" style="color:var(--mu)">Waiting for data...</td></tr></tbody></table>
    </div>
  </div>

  <div class="grid">
    <div class="card">
      <h2>Location &amp; Feed</h2>
      <label>Home Latitude</label><input id="homeLat" type="number" step="0.0001">
      <label>Home Longitude</label><input id="homeLon" type="number" step="0.0001">
      <label>Radius (nm, 5-250)</label><input id="radiusNm" type="number" min="5" max="250">
      <label>Poll Interval (sec)</label><input id="pollIntervalSec" type="number" min="5" max="600">
      <label>Proximity Alert (nm, 0=off)</label><input id="proxAlertNm" type="number" min="0" max="100">
      <label>Data Source</label>
      <select id="sourceMode">
        <option value="0">adsb.fi v2 (default, v3 fallback)</option>
        <option value="1">adsb.lol v2 (500 req/day anon)</option>
        <option value="2">Custom aircraft.json URL</option>
      </select>
      <label>Custom URL</label><input id="customUrl" type="text" placeholder="http://tar1090.local:8080/data/aircraft.json">
      <label>Airports (max 3: CODE:lat,lon;...)</label><input id="airportsStr" type="text" placeholder="EGLL:51.4700,-0.4543">
    </div>

    <div class="card">
      <h2>Display &amp; Performance</h2>
      <label>Language</label>
      <select id="language"><option value="0">English</option><option value="1">Espanol</option><option value="2">Francais</option><option value="3">Deutsch</option></select>
      <label>Theme</label>
      <select id="theme"><option value="0">Classic Green</option><option value="1">Amber CRT</option><option value="2">Cyan Tactical</option><option value="3">Stealth Slate</option><option value="4">Night Red (NVG)</option></select>
      <label>Units</label><select id="units"><option value="0">nm / kt</option><option value="1">km / km/h</option></select>
      <label>Rotation</label><select id="rotation"><option value="1">USB Right</option><option value="3">USB Left</option></select>
      <label>FPS Cap (lower = cooler)</label><select id="fpsCap"><option value="15">15 FPS (eco)</option><option value="24">24 FPS</option><option value="30">30 FPS (smooth)</option></select>
      <label>Brightness: <b id="brVal">220</b></label><input id="brightness" type="range" min="45" max="255" oninput="brVal.textContent=this.value">
      <label class="chk"><input id="invertColors" type="checkbox">Invert display colors (ST7789)</label>
      <label class="chk"><input id="autoBrightness" type="checkbox">Auto-brightness (LDR GPIO 34)</label>
      <label class="chk"><input id="showTrails" type="checkbox">Show breadcrumb trails</label>
      <label class="chk"><input id="smoothMotion" type="checkbox">Smooth dead-reckoning glide</label>
      <label class="chk"><input id="headingUp" type="checkbox">Heading-up mode (locked target UP)</label>
      <label class="chk"><input id="routeLookup" type="checkbox">Route/airline/model lookup</label>
      <label class="chk"><input id="demoMode" type="checkbox">Demo mode (simulated traffic)</label>
    </div>

    <div class="card">
      <h2>Filters &amp; Watchlist</h2>
      <label>Quick Filter</label>
      <select id="altFilter"><option value="0">All</option><option value="1">Airborne</option><option value="2">Low (&lt;10k)</option><option value="3">High (28k+)</option><option value="4">Military</option><option value="5">Watchlist</option></select>
      <label>Min Altitude: <b id="minVal">0 ft</b></label><input id="minAltFt" type="range" min="0" max="45000" step="1000" oninput="minVal.textContent=this.value+' ft'">
      <label>Max Altitude: <b id="maxVal">50000 ft</b></label><input id="maxAltFt" type="range" min="0" max="50000" step="1000" oninput="maxVal.textContent=this.value+' ft'">
      <label>Watchlist (callsign/airline/tail/type/hex)</label><input id="watchlist" type="text" placeholder="DAL,B744,A388,C17,N123AB">
      <label class="chk"><input id="ledAlerts" type="checkbox">RGB LED alerts</label>
      <label class="chk"><input id="audioEnabled" type="checkbox">Audio alerts (GPIO 26 speaker)</label>
      <label class="chk"><input id="aE" type="checkbox">Alert: Emergency (7500/7600/7700)</label>
      <label class="chk"><input id="aP" type="checkbox">Alert: Proximity breach</label>
      <label class="chk"><input id="aM" type="checkbox">Alert: Military</label>
      <label class="chk"><input id="aG" type="checkbox">Alert: Government / interesting</label>
      <label class="chk"><input id="aH" type="checkbox">Alert: Helicopters</label>
      <label class="chk"><input id="aW" type="checkbox">Alert: Watchlist matches</label>
    </div>

    <div class="card">
      <h2>Quiet Hours, SD &amp; Touch</h2>
      <label class="chk"><input id="quietEnabled" type="checkbox">Enable Quiet Hours (NTP)</label>
      <label>UTC Offset Hours (-12..14)</label><input id="tzOffsetHours" type="number" min="-12" max="14">
      <label>Start Hour (0-23)</label><input id="quietStartHr" type="number" min="0" max="23">
      <label>End Hour (0-23)</label><input id="quietEndHr" type="number" min="0" max="23">
      <label class="chk"><input id="quietMuteAudio" type="checkbox">Mute audio in quiet hours</label>
      <label class="chk"><input id="quietAutoDim" type="checkbox">Dim screen in quiet hours</label>
      <label class="chk"><input id="quietNightTheme" type="checkbox">Switch to Night Red theme</label>
      <label class="chk"><input id="sdLogEnabled" type="checkbox">Log flyovers to microSD (CSV)</label>
      <label class="chk"><input id="invertTouchX" type="checkbox">Invert touch X axis</label>
      <label class="chk"><input id="invertTouchY" type="checkbox">Invert touch Y axis</label>
    </div>
  </div>

  <div class="row" style="margin-bottom:16px">
    <button onclick="saveCfg()">Save All Settings</button>
    <button class="sec" onclick="loadLogs()">Refresh SD Logs</button>
  </div>

  <div class="card">
    <h2>microSD Logs &amp; Local OTA Upload</h2>
    <div id="logs" style="margin-bottom:10px;color:var(--mu)">Click "Refresh SD Logs" to list CSV logs.</div>
    <form method="POST" action="/api/ota-upload" enctype="multipart/form-data" class="row">
      <input type="file" name="firmware" accept=".bin" required>
      <button type="submit" class="warn">Upload firmware.bin</button>
    </form>
  </div>
</main>
<div id="msg"></div>
<script>
const $=id=>document.getElementById(id);
function toast(t,ok=true){const m=$('msg');m.textContent=t;m.style.background=ok?'#166534':'#991b1b';m.style.display='block';setTimeout(()=>m.style.display='none',2400);}
const numFields=['homeLat','homeLon','radiusNm','pollIntervalSec','proxAlertNm','sourceMode','language','theme','units','rotation','fpsCap','brightness','altFilter','minAltFt','maxAltFt','tzOffsetHours','quietStartHr','quietEndHr'];
const txtFields=['customUrl','airportsStr','watchlist'];
const chkFields=['invertColors','autoBrightness','showTrails','smoothMotion','headingUp','routeLookup','demoMode','ledAlerts','audioEnabled','quietEnabled','quietMuteAudio','quietAutoDim','quietNightTheme','sdLogEnabled','invertTouchX','invertTouchY'];
async function loadCfg(){
  const c=await (await fetch('/api/config')).json();
  numFields.forEach(k=>{if($(k))$(k).value=c[k]??0});
  txtFields.forEach(k=>{if($(k))$(k).value=c[k]??''});
  chkFields.forEach(k=>{if($(k))$(k).checked=!!c[k]});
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
  toast(r.ok?'Settings saved!':'Save failed',r.ok);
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
  toast(r.ok?('Action: '+a):'Failed',r.ok);
}
async function loadStatus(){
  try{
    const s=await (await fetch('/api/status')).json();
    $('ver').textContent='v'+s.version+' '+s.variant;
    $('stat').textContent=`IP ${s.ip} | RSSI ${s.rssi} dBm | ${s.fps.toFixed(1)} FPS | Heap ${Math.round(s.freeHeap/1024)} KB | SD ${s.sdMounted?'OK':'--'} | ${s.muted?'MUTED':'SND'} | OTA: ${s.otaStatus}`;
    $('muteBtn').textContent=s.muted?'Unmute Speaker':'Mute Speaker';
    $('acCnt').textContent=s.aircraftCount;
    $('acBody').innerHTML=s.aircraft.map(a=>`<tr><td><b>${a.cs}</b></td><td>${a.t}</td><td>${a.d.toFixed(1)}nm</td><td>${a.gnd?'GND':a.alt+'ft'}</td><td>${Math.round(a.spd)}kt</td><td>${Math.round(a.hdg)}°</td><td>${a.f}</td></tr>`).join('')||'<tr><td colspan="7" style="color:var(--mu)">No aircraft in range</td></tr>';
  }catch(e){}
}
async function loadLogs(){
  const arr=await (await fetch('/api/logs')).json();
  $('logs').innerHTML=arr.length?arr.map(x=>`<a class="btn sec" style="margin:3px" href="/api/log?name=${encodeURIComponent(x.name)}">${x.name} (${x.size}B)</a>`).join(''):'No SD card logs found.';
}
loadCfg();loadStatus();setInterval(loadStatus,3000);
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

    // Local browser .bin OTA upload (works offline without GitHub!)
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

// Keep live pointers for lambda routes (initialized lazily on first handle())
AppSettings*   s_settingsPtr    = nullptr;
const RadarSnapshot* s_snapPtr  = nullptr;
float          s_curFps         = 0.0f;
bool           s_curQuiet       = false;
bool           s_curMuted       = false;
bool           s_routesBound    = false;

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

    if (s_running) {
        s_server.handleClient();
        if (s_pendingAction != LAN_ACTION_NONE) {
            pendingAction = s_pendingAction;
            s_pendingAction = LAN_ACTION_NONE;
        }
    }
}

} // namespace LanWeb
