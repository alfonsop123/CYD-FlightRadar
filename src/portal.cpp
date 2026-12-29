#include "portal.h"

#include <WiFi.h>
#include <WiFiManager.h>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "settings.h"

namespace {

void setStatusLedBlue(bool on) {
    digitalWrite(CYD_LED_R, HIGH);
    digitalWrite(CYD_LED_G, HIGH);
    digitalWrite(CYD_LED_B, on ? LOW : HIGH);
}

String escapeHtmlAttr(const char* src) {
    String out;
    if (!src) return out;
    out.reserve(strlen(src) + 8);
    for (const char* p = src; *p; ++p) {
        switch (*p) {
            case '&':  out += "&amp;";  break;
            case '"':  out += "&quot;"; break;
            case '\'': out += "&#39;";  break;
            case '<':  out += "&lt;";   break;
            case '>':  out += "&gt;";   break;
            default:   out += *p;       break;
        }
    }
    return out;
}

bool isHttpUrl(const String& url) {
    if (url.length() == 0) return true;
    return url.startsWith("http://") || url.startsWith("https://");
}

void drawPortalBanner(TFT_eSPI& tft, const char* apSsid, const char* apIp, bool isFirstBoot) {
    tft.fillScreen(COL_BLACK);
    tft.drawRoundRect(6, 6, SCREEN_W - 12, SCREEN_H - 12, 8, COL_GRID_OUTER);

    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(COL_SWEEP_LEAD, COL_BLACK);
    tft.drawString(APP_NAME " Setup", SCREEN_W / 2, 18, 4);

    tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
    tft.drawString(isFirstBoot ? "First-boot configuration portal" : "Configuration portal active",
                   SCREEN_W / 2, 48, 2);

    tft.drawFastHLine(24, 70, SCREEN_W - 48, COL_BORDER);

    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(COL_WHITE, COL_BLACK);
    tft.drawString("1. Connect phone to Wi-Fi:", 22, 82, 2);
    tft.setTextColor(COL_ALT_CLIMB, COL_BLACK);
    tft.drawString(apSsid, 38, 102, 2);

    tft.setTextColor(COL_WHITE, COL_BLACK);
    tft.drawString("2. Open browser (auto-opens):", 22, 128, 2);
    tft.setTextColor(COL_ALT_CRUISE, COL_BLACK);
    String url = String("http://") + apIp;
    tft.drawString(url, 38, 148, 2);

    tft.setTextColor(COL_WHITE, COL_BLACK);
    tft.drawString("3. Configure & tap Save", 22, 174, 2);

    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
    char footer[64];
    snprintf(footer, sizeof(footer), "Panel: %s  |  v%s  |  Timeout: %us",
             CYD_VARIANT_NAME, APP_VERSION, AP_TIMEOUT_SECONDS);
    tft.drawString(footer, SCREEN_W / 2, 208, 1);
}

void appendCheckbox(String& out, const char* name, const char* label, bool checked) {
    out += "<label style='display:flex;align-items:center;gap:8px;'>"
           "<input type='checkbox' name='";
    out += name;
    out += "' value='1' style='width:auto;'";
    if (checked) out += " checked";
    out += ">";
    out += label;
    out += "</label>";
}

bool runPortal(AppSettings& settings, TFT_eSPI& tft, bool forcePortal) {
    WiFiManager wm;
    wm.setTitle(APP_NAME);
    wm.setDarkMode(true);
    wm.setConnectTimeout(20);
    wm.setConfigPortalTimeout(AP_TIMEOUT_SECONDS);
    wm.setHostname("cyd-flightradar");

    std::vector<const char*> menu = {"wifi", "info", "restart", "exit"};
    wm.setMenu(menu);

    char latBuf[16], lonBuf[16], radBuf[8], pollBuf[8], proxBuf[8], brightBuf[8];
    char tzBuf[8], qStartBuf[8], qEndBuf[8];
    snprintf(latBuf, sizeof(latBuf), "%.5f", settings.homeLat);
    snprintf(lonBuf, sizeof(lonBuf), "%.5f", settings.homeLon);
    snprintf(radBuf, sizeof(radBuf), "%u", settings.radiusNm);
    snprintf(pollBuf, sizeof(pollBuf), "%u", settings.pollIntervalSec);
    snprintf(proxBuf, sizeof(proxBuf), "%u", settings.proxAlertNm);
    snprintf(brightBuf, sizeof(brightBuf), "%u", settings.brightness);
    snprintf(tzBuf, sizeof(tzBuf), "%d", static_cast<int>(settings.tzOffsetHours));
    snprintf(qStartBuf, sizeof(qStartBuf), "%u", settings.quietStartHr);
    snprintf(qEndBuf, sizeof(qEndBuf), "%u", settings.quietEndHr);

    // Core location & feed inputs
    WiFiManagerParameter pHeader("<hr><h3>Radar &amp; Feed</h3>");
    WiFiManagerParameter pLat("fr_lat", "Home Latitude (decimal deg)", latBuf, sizeof(latBuf),
                              "inputmode='decimal' placeholder='e.g. 51.4779'");
    WiFiManagerParameter pLon("fr_lon", "Home Longitude (decimal deg)", lonBuf, sizeof(lonBuf),
                              "inputmode='decimal' placeholder='e.g. -0.0015'");
    WiFiManagerParameter pRad("fr_rad", "Radar Radius (nm, 5-250)", radBuf, sizeof(radBuf),
                              "type='number' min='5' max='250'");
    WiFiManagerParameter pPoll("fr_poll", "Poll Interval (sec, 5-600)", pollBuf, sizeof(pollBuf),
                               "type='number' min='5' max='600'");
    WiFiManagerParameter pProx("fr_prox", "Proximity Alert Radius (nm, 0=off)", proxBuf, sizeof(proxBuf),
                               "type='number' min='0' max='100'");

    String escUrl = escapeHtmlAttr(settings.customUrl);
    WiFiManagerParameter pUrl("fr_url", "Custom aircraft.json URL (optional)",
                              escUrl.c_str(), CUSTOM_URL_MAX_LEN - 1,
                              "placeholder='http://tar1090.local:8080/data/aircraft.json'");

    String escApts = escapeHtmlAttr(settings.airportsStr);
    WiFiManagerParameter pAirports("fr_apts", "Airport Markers (max 3: CODE:lat,lon;...)",
                                   escApts.c_str(), AIRPORTS_STR_MAX_LEN - 1,
                                   "placeholder='e.g. EGLL:51.4700,-0.4543'");

    String escWatch = escapeHtmlAttr(settings.watchlist);
    WiFiManagerParameter pWatch("fr_watch", "Watchlist (callsign/airline/tail/type/hex)",
                                escWatch.c_str(), WATCHLIST_MAX_LEN - 1,
                                "placeholder='e.g. DAL,B744,A388,C17,N123AB'");

    // Grouped selects + min/max altitude range sliders (keeps WiFiManager param slots lean!)
    String selectsHtml;
    selectsHtml.reserve(2200);
    selectsHtml += "<label>Data Source</label><select name='fr_src' style='width:100%;padding:7px;'>";
    selectsHtml += "<option value='0'"; if (settings.sourceMode == SOURCE_ADSB_FI) selectsHtml += " selected";
    selectsHtml += ">adsb.fi v2 (default, public, v3 fallback)</option>";
    selectsHtml += "<option value='1'"; if (settings.sourceMode == SOURCE_ADSB_LOL) selectsHtml += " selected";
    selectsHtml += ">adsb.lol v2 (500 req/day anon limit)</option>";
    selectsHtml += "<option value='2'"; if (settings.sourceMode == SOURCE_CUSTOM_URL) selectsHtml += " selected";
    selectsHtml += ">Custom JSON URL (dump1090/tar1090)</option></select>";

    selectsHtml += "<label>Language</label><select name='fr_lang' style='width:100%;padding:7px;'>";
    selectsHtml += "<option value='0'"; if (settings.language == LANG_EN) selectsHtml += " selected";
    selectsHtml += ">English</option><option value='1'"; if (settings.language == LANG_ES) selectsHtml += " selected";
    selectsHtml += ">Espanol</option><option value='2'"; if (settings.language == LANG_FR) selectsHtml += " selected";
    selectsHtml += ">Francais</option><option value='3'"; if (settings.language == LANG_DE) selectsHtml += " selected";
    selectsHtml += ">Deutsch</option></select>";

    selectsHtml += "<label>Radar Theme</label><select name='fr_theme' style='width:100%;padding:7px;'>";
    selectsHtml += "<option value='0'"; if (settings.theme == THEME_GREEN) selectsHtml += " selected";
    selectsHtml += ">Classic Green</option><option value='1'"; if (settings.theme == THEME_AMBER) selectsHtml += " selected";
    selectsHtml += ">Amber CRT</option><option value='2'"; if (settings.theme == THEME_CYAN) selectsHtml += " selected";
    selectsHtml += ">Cyan Tactical</option><option value='3'"; if (settings.theme == THEME_STEALTH) selectsHtml += " selected";
    selectsHtml += ">Stealth Slate</option><option value='4'"; if (settings.theme == THEME_NIGHT) selectsHtml += " selected";
    selectsHtml += ">Night Red (NVG)</option></select>";

    selectsHtml += "<label>Traffic Filter</label><select name='fr_flt' style='width:100%;padding:7px;'>";
    selectsHtml += "<option value='0'"; if (settings.altFilter == FILTER_ALL) selectsHtml += " selected";
    selectsHtml += ">All aircraft</option><option value='1'"; if (settings.altFilter == FILTER_AIR) selectsHtml += " selected";
    selectsHtml += ">Airborne only</option><option value='2'"; if (settings.altFilter == FILTER_LOW) selectsHtml += " selected";
    selectsHtml += ">Low (&lt;10,000 ft)</option><option value='3'"; if (settings.altFilter == FILTER_HIGH) selectsHtml += " selected";
    selectsHtml += ">High (28,000+ ft)</option><option value='4'"; if (settings.altFilter == FILTER_MIL) selectsHtml += " selected";
    selectsHtml += ">Military only</option><option value='5'"; if (settings.altFilter == FILTER_WATCH) selectsHtml += " selected";
    selectsHtml += ">Watchlist only</option></select>";

    selectsHtml += "<label>Units</label><select name='fr_units' style='width:100%;padding:7px;'>";
    selectsHtml += "<option value='0'"; if (settings.units == UNIT_NM) selectsHtml += " selected";
    selectsHtml += ">nm / kt</option><option value='1'"; if (settings.units == UNIT_KM) selectsHtml += " selected";
    selectsHtml += ">km / km/h</option></select>";

    selectsHtml += "<label>Rotation</label><select name='fr_rot' style='width:100%;padding:7px;'>";
    selectsHtml += "<option value='1'"; if (settings.rotation == ROT_LANDSCAPE_RIGHT) selectsHtml += " selected";
    selectsHtml += ">Landscape (USB right)</option><option value='3'"; if (settings.rotation == ROT_LANDSCAPE_LEFT) selectsHtml += " selected";
    selectsHtml += ">Landscape flipped (USB left)</option></select>";

    selectsHtml += "<label>FPS Cap (lower = cooler)</label><select name='fr_fps' style='width:100%;padding:7px;'>";
    selectsHtml += "<option value='15'"; if (settings.fpsCap == 15) selectsHtml += " selected";
    selectsHtml += ">15 FPS (eco)</option><option value='24'"; if (settings.fpsCap == 24) selectsHtml += " selected";
    selectsHtml += ">24 FPS</option><option value='30'"; if (settings.fpsCap >= 28) selectsHtml += " selected";
    selectsHtml += ">30 FPS (smooth)</option></select>";

    // Min / Max Altitude range sliders
    selectsHtml += "<hr><h3>Altitude Filter Sliders</h3>";
    selectsHtml += "<label>Min Altitude: <b id='minav'>" + String(settings.minAltFt) + " ft</b></label>";
    selectsHtml += "<input type='range' name='fr_minalt' min='0' max='45000' step='1000' value='" + String(settings.minAltFt) +
                   "' style='width:100%;' oninput=\"document.getElementById('minav').textContent=this.value+' ft'\">";
    selectsHtml += "<label>Max Altitude: <b id='maxav'>" + String(settings.maxAltFt) + " ft</b></label>";
    selectsHtml += "<input type='range' name='fr_maxalt' min='0' max='50000' step='1000' value='" + String(settings.maxAltFt) +
                   "' style='width:100%;' oninput=\"document.getElementById('maxav').textContent=this.value+' ft'\">";
    WiFiManagerParameter pSelects(selectsHtml.c_str());

    // Display brightness & Quiet hours
    WiFiManagerParameter pBright("fr_bright", "Screen Brightness (45-255)", brightBuf, sizeof(brightBuf),
                                 "type='number' min='45' max='255' step='5'");
    WiFiManagerParameter pTz("fr_tz", "UTC Offset Hours (-12 to +14, for Quiet Hours)", tzBuf, sizeof(tzBuf),
                             "type='number' min='-12' max='14'");
    WiFiManagerParameter pQStart("fr_qs", "Quiet Hours Start (0-23)", qStartBuf, sizeof(qStartBuf),
                                 "type='number' min='0' max='23'");
    WiFiManagerParameter pQEnd("fr_qe", "Quiet Hours End (0-23)", qEndBuf, sizeof(qEndBuf),
                               "type='number' min='0' max='23'");

    // Grouped checkboxes (Display, Audio Triggers, Quiet Hours, Touch Troubleshooting)
    String flagsHtml;
    flagsHtml.reserve(2000);
    flagsHtml += "<hr><h3>Display &amp; Features</h3><div style='display:flex;flex-direction:column;gap:5px;'>";
    appendCheckbox(flagsHtml, "fr_inv",    "Invert display colors (ST7789 / 2USB)", settings.invertColors);
    appendCheckbox(flagsHtml, "fr_trails", "Show aircraft breadcrumb trails", settings.showTrails);
    appendCheckbox(flagsHtml, "fr_smooth", "Smooth glide interpolation", settings.smoothMotion);
    appendCheckbox(flagsHtml, "fr_hdgup",  "Heading-up mode (locked target UP)", settings.headingUp);
    appendCheckbox(flagsHtml, "fr_route",  "Route / airline / model lookup (adsbdb.com)", settings.routeLookup);
    appendCheckbox(flagsHtml, "fr_led",    "Onboard RGB LED alerts", settings.ledAlerts);
    appendCheckbox(flagsHtml, "fr_autobl", "Auto-brightness via LDR (GPIO 34)", settings.autoBrightness);
    appendCheckbox(flagsHtml, "fr_sd",     "Log flyovers to microSD (CSV)", settings.sdLogEnabled);
    appendCheckbox(flagsHtml, "fr_demo",   "Demo mode (simulated traffic)", settings.demoMode);
    flagsHtml += "</div>";

    flagsHtml += "<hr><h3>Audio Alerts (Speaker GPIO 26)</h3><div style='display:flex;flex-direction:column;gap:5px;'>";
    appendCheckbox(flagsHtml, "fr_audio",  "Enable audio alerts", settings.audioEnabled);
    appendCheckbox(flagsHtml, "fr_ae",     "Emergency squawks (7500/7600/7700)", (settings.alertMask & ALERT_EMERGENCY) != 0);
    appendCheckbox(flagsHtml, "fr_ap",     "Proximity radius breach", (settings.alertMask & ALERT_PROXIMITY) != 0);
    appendCheckbox(flagsHtml, "fr_am",     "Military aircraft (dbFlags)", (settings.alertMask & ALERT_MILITARY) != 0);
    appendCheckbox(flagsHtml, "fr_ag",     "Government / interesting (dbFlags)", (settings.alertMask & ALERT_GOVERNMENT) != 0);
    appendCheckbox(flagsHtml, "fr_ah",     "Helicopters / rotorcraft", (settings.alertMask & ALERT_HELICOPTER) != 0);
    appendCheckbox(flagsHtml, "fr_aw",     "Watchlist matches (above)", (settings.alertMask & ALERT_WATCHLIST) != 0);
    flagsHtml += "</div>";

    flagsHtml += "<hr><h3>Quiet Hours</h3><div style='display:flex;flex-direction:column;gap:5px;'>";
    appendCheckbox(flagsHtml, "fr_qon",    "Enable quiet hours (uses NTP)", settings.quietEnabled);
    appendCheckbox(flagsHtml, "fr_qmute",  "Mute audio during quiet hours", settings.quietMuteAudio);
    appendCheckbox(flagsHtml, "fr_qdim",   "Dim backlight during quiet hours", settings.quietAutoDim);
    appendCheckbox(flagsHtml, "fr_qnight", "Switch to Night Red theme during quiet hours", settings.quietNightTheme);
    flagsHtml += "</div>";

    flagsHtml += "<hr><h3>Touch Troubleshooting</h3><div style='display:flex;flex-direction:column;gap:5px;'>";
    appendCheckbox(flagsHtml, "fr_invtx",  "Invert touch X axis (clone CYD)", settings.invertTouchX);
    appendCheckbox(flagsHtml, "fr_invty",  "Invert touch Y axis (clone CYD)", settings.invertTouchY);
    appendCheckbox(flagsHtml, "fr_cal",    "Run 2-corner touch calibration after Save", false);
    flagsHtml += "</div><hr><h3>Import config.json (optional)</h3>"
                 "<textarea name='fr_json' rows='3' style='width:100%;font-size:11px;' "
                 "placeholder='Paste exported config.json here to restore (leave blank otherwise)'></textarea>"
                 "<input type='hidden' name='fr_present' value='1'>";
    WiFiManagerParameter pFlags(flagsHtml.c_str());

    wm.addParameter(&pHeader);
    wm.addParameter(&pLat);
    wm.addParameter(&pLon);
    wm.addParameter(&pRad);
    wm.addParameter(&pPoll);
    wm.addParameter(&pProx);
    wm.addParameter(&pUrl);
    wm.addParameter(&pAirports);
    wm.addParameter(&pWatch);
    wm.addParameter(&pSelects);
    wm.addParameter(&pBright);
    wm.addParameter(&pTz);
    wm.addParameter(&pQStart);
    wm.addParameter(&pQEnd);
    wm.addParameter(&pFlags);

    bool savedParams = false;

    auto applyFormValues = [&]() {
        if (!wm.server || !wm.server->hasArg("fr_present")) return;

        // If user pasted a config.json backup, apply it directly and save
        String impJson = wm.server->arg("fr_json");
        impJson.trim();
        if (impJson.length() > 2 && SettingsStore::applyJson(settings, impJson.c_str())) {
            SettingsStore::save(settings);
            savedParams = true;
            return;
        }

        double lat = strtod(wm.server->arg("fr_lat").c_str(), nullptr);
        double lon = strtod(wm.server->arg("fr_lon").c_str(), nullptr);
        if (std::isfinite(lat) && lat >= -90.0 && lat <= 90.0) settings.homeLat = lat;
        if (std::isfinite(lon) && lon >= -180.0 && lon <= 180.0) settings.homeLon = lon;

        int rad = wm.server->arg("fr_rad").toInt();
        if (rad >= 5 && rad <= 250) settings.radiusNm = static_cast<uint16_t>(rad);

        int poll = wm.server->arg("fr_poll").toInt();
        if (poll >= MIN_POLL_SEC && poll <= MAX_POLL_SEC) settings.pollIntervalSec = static_cast<uint16_t>(poll);

        int prox = wm.server->arg("fr_prox").toInt();
        if (prox >= 0 && prox <= 100) settings.proxAlertNm = static_cast<uint16_t>(prox);

        int src = wm.server->arg("fr_src").toInt();
        if (src >= SOURCE_ADSB_FI && src <= SOURCE_CUSTOM_URL) settings.sourceMode = static_cast<uint8_t>(src);

        String urlArg = wm.server->arg("fr_url");
        urlArg.trim();
        if (isHttpUrl(urlArg)) strlcpy(settings.customUrl, urlArg.c_str(), sizeof(settings.customUrl));

        String aptArg = wm.server->arg("fr_apts");
        aptArg.trim();
        strlcpy(settings.airportsStr, aptArg.c_str(), sizeof(settings.airportsStr));

        String watchArg = wm.server->arg("fr_watch");
        watchArg.trim();
        strlcpy(settings.watchlist, watchArg.c_str(), sizeof(settings.watchlist));

        int lang = wm.server->arg("fr_lang").toInt();
        if (lang >= 0 && lang < LANG_COUNT) settings.language = static_cast<uint8_t>(lang);

        int theme = wm.server->arg("fr_theme").toInt();
        if (theme >= 0 && theme < THEME_COUNT) settings.theme = static_cast<uint8_t>(theme);

        int flt = wm.server->arg("fr_flt").toInt();
        if (flt >= 0 && flt < FILTER_COUNT) settings.altFilter = static_cast<uint8_t>(flt);

        int minAlt = wm.server->arg("fr_minalt").toInt();
        int maxAlt = wm.server->arg("fr_maxalt").toInt();
        settings.minAltFt = constrain(minAlt, 0, 50000);
        settings.maxAltFt = constrain(maxAlt, 0, 50000);
        if (settings.maxAltFt < settings.minAltFt) settings.maxAltFt = settings.minAltFt;

        settings.units    = (wm.server->arg("fr_units").toInt() == UNIT_KM) ? UNIT_KM : UNIT_NM;
        settings.rotation = (wm.server->arg("fr_rot").toInt() == ROT_LANDSCAPE_LEFT) ? ROT_LANDSCAPE_LEFT : ROT_LANDSCAPE_RIGHT;
        int fps = wm.server->arg("fr_fps").toInt();
        settings.fpsCap   = (fps <= 18) ? 15 : ((fps <= 26) ? 24 : 30);

        int bright = wm.server->arg("fr_bright").toInt();
        if (bright >= BL_MIN_DUTY && bright <= BL_MAX_DUTY) settings.brightness = static_cast<uint8_t>(bright);

        settings.tzOffsetHours = static_cast<int8_t>(constrain(wm.server->arg("fr_tz").toInt(), -12, 14));
        settings.quietStartHr  = static_cast<uint8_t>(constrain(wm.server->arg("fr_qs").toInt(), 0, 23));
        settings.quietEndHr    = static_cast<uint8_t>(constrain(wm.server->arg("fr_qe").toInt(), 0, 23));

        settings.invertColors    = wm.server->hasArg("fr_inv");
        settings.showTrails      = wm.server->hasArg("fr_trails");
        settings.smoothMotion    = wm.server->hasArg("fr_smooth");
        settings.headingUp       = wm.server->hasArg("fr_hdgup");
        settings.routeLookup     = wm.server->hasArg("fr_route");
        settings.ledAlerts       = wm.server->hasArg("fr_led");
        settings.autoBrightness  = wm.server->hasArg("fr_autobl");
        settings.sdLogEnabled    = wm.server->hasArg("fr_sd");
        settings.demoMode        = wm.server->hasArg("fr_demo");

        settings.audioEnabled    = wm.server->hasArg("fr_audio");
        uint8_t mask = 0;
        if (wm.server->hasArg("fr_ae")) mask |= ALERT_EMERGENCY;
        if (wm.server->hasArg("fr_ap")) mask |= ALERT_PROXIMITY;
        if (wm.server->hasArg("fr_am")) mask |= ALERT_MILITARY;
        if (wm.server->hasArg("fr_ag")) mask |= ALERT_GOVERNMENT;
        if (wm.server->hasArg("fr_ah")) mask |= ALERT_HELICOPTER;
        if (wm.server->hasArg("fr_aw")) mask |= ALERT_WATCHLIST;
        settings.alertMask = mask;

        settings.quietEnabled    = wm.server->hasArg("fr_qon");
        settings.quietMuteAudio  = wm.server->hasArg("fr_qmute");
        settings.quietAutoDim    = wm.server->hasArg("fr_qdim");
        settings.quietNightTheme = wm.server->hasArg("fr_qnight");

        settings.invertTouchX    = wm.server->hasArg("fr_invtx");
        settings.invertTouchY    = wm.server->hasArg("fr_invty");
        settings.runTouchCalNext = wm.server->hasArg("fr_cal");
        settings.configured      = true;

        SettingsStore::save(settings);
        savedParams = true;
    };

    wm.setSaveConfigCallback(applyFormValues);
    wm.setSaveParamsCallback(applyFormValues);

    wm.setAPCallback([&](WiFiManager* activeWm) {
        setStatusLedBlue(true);
        String ipStr = WiFi.softAPIP().toString();
        drawPortalBanner(tft, AP_SETUP_SSID, ipStr.c_str(), !settings.configured);
        Serial.printf("[portal] AP started: SSID=%s IP=%s\n",
                      activeWm->getConfigPortalSSID().c_str(), ipStr.c_str());
    });

    bool result = false;
    if (forcePortal) {
        setStatusLedBlue(true);
        result = wm.startConfigPortal(AP_SETUP_SSID);
        setStatusLedBlue(false);
        WiFi.mode(WIFI_STA);
        WiFi.setSleep(false);
        if (WiFi.status() != WL_CONNECTED) {
            WiFi.begin();
        }
        return savedParams || result;
    }

    result = wm.autoConnect(AP_SETUP_SSID);
    setStatusLedBlue(false);
    return result;
}

} // namespace

namespace ConfigPortal {

bool autoConnect(AppSettings& settings, TFT_eSPI& tft) {
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    return runPortal(settings, tft, false);
}

bool openOnDemand(AppSettings& settings, TFT_eSPI& tft) {
    return runPortal(settings, tft, true);
}

} // namespace ConfigPortal
