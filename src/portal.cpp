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
    tft.drawString("3. Enter Wi-Fi, Lat/Lon & Save", 22, 174, 2);

    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
    char footer[64];
    snprintf(footer, sizeof(footer), "Panel: %s  |  v%s  |  Timeout: %us",
             CYD_VARIANT_NAME, APP_VERSION, AP_TIMEOUT_SECONDS);
    tft.drawString(footer, SCREEN_W / 2, 208, 1);
}

bool runPortal(AppSettings& settings, TFT_eSPI& tft, bool forcePortal) {
    WiFiManager wm;
    wm.setTitle(APP_NAME);
    wm.setDarkMode(true);
    wm.setConnectTimeout(20);
    wm.setConfigPortalTimeout(AP_TIMEOUT_SECONDS);
    wm.setHostname("cyd-flightradar");

    // Put Wi-Fi and custom settings together on the main configure page.
    std::vector<const char*> menu = {"wifi", "info", "restart", "exit"};
    wm.setMenu(menu);

    char latBuf[16];
    char lonBuf[16];
    char radBuf[8];
    char pollBuf[8];
    snprintf(latBuf, sizeof(latBuf), "%.5f", settings.homeLat);
    snprintf(lonBuf, sizeof(lonBuf), "%.5f", settings.homeLon);
    snprintf(radBuf, sizeof(radBuf), "%u", settings.radiusNm);
    snprintf(pollBuf, sizeof(pollBuf), "%u", settings.pollIntervalSec);

    WiFiManagerParameter pHeader(
        "<hr><h3 style='margin:8px 0 4px;'>Radar Settings</h3>"
        "<p style='font-size:12px;color:#aaa;margin:0 0 8px;'>"
        "Settings are saved to ESP32 NVS. Leave custom URL blank unless using your own feed.</p>");

    WiFiManagerParameter pLat("fr_lat", "Home Latitude (decimal deg)", latBuf, sizeof(latBuf),
                              "inputmode='decimal' placeholder='e.g. 51.4779'");
    WiFiManagerParameter pLon("fr_lon", "Home Longitude (decimal deg)", lonBuf, sizeof(lonBuf),
                              "inputmode='decimal' placeholder='e.g. -0.0015'");
    WiFiManagerParameter pRad("fr_rad", "Radar Radius (nautical miles, 5-250)", radBuf, sizeof(radBuf),
                              "type='number' min='5' max='250' step='1'");
    WiFiManagerParameter pPoll("fr_poll", "Poll Interval (seconds, 5-600)", pollBuf, sizeof(pollBuf),
                               "type='number' min='5' max='600' step='1'");

    String srcHtml =
        "<br><label for='fr_src'>Data Source</label>"
        "<select id='fr_src' name='fr_src' style='width:100%;padding:8px;margin-top:4px;'>"
        "<option value='0'";
    if (settings.sourceMode == SOURCE_ADSB_FI) srcHtml += " selected";
    srcHtml += ">adsb.fi v2 (default, public, no key)</option>"
               "<option value='1'";
    if (settings.sourceMode == SOURCE_ADSB_LOL) srcHtml += " selected";
    srcHtml += ">adsb.lol v2 (public, 500 req/day anon limit)</option>"
               "<option value='2'";
    if (settings.sourceMode == SOURCE_CUSTOM_URL) srcHtml += " selected";
    srcHtml += ">Custom JSON URL (dump1090 / tar1090)</option></select>";
    WiFiManagerParameter pSource(srcHtml.c_str());

    String escapedUrl = escapeHtmlAttr(settings.customUrl);
    WiFiManagerParameter pUrl("fr_url", "Custom aircraft.json URL (optional)",
                              escapedUrl.c_str(), CUSTOM_URL_MAX_LEN - 1,
                              "placeholder='http://tar1090.local:8080/data/aircraft.json'");

    String unitsHtml =
        "<br><label for='fr_units'>Distance &amp; Speed Units</label>"
        "<select id='fr_units' name='fr_units' style='width:100%;padding:8px;margin-top:4px;'>"
        "<option value='0'";
    if (settings.units == UNIT_NM) unitsHtml += " selected";
    unitsHtml += ">Nautical miles / knots (nm, kt)</option>"
                 "<option value='1'";
    if (settings.units == UNIT_KM) unitsHtml += " selected";
    unitsHtml += ">Kilometers / km/h (km, km/h)</option></select>";
    WiFiManagerParameter pUnits(unitsHtml.c_str());

    String rotHtml =
        "<br><label for='fr_rot'>Display Rotation</label>"
        "<select id='fr_rot' name='fr_rot' style='width:100%;padding:8px;margin-top:4px;'>"
        "<option value='1'";
    if (settings.rotation == ROT_LANDSCAPE_RIGHT) rotHtml += " selected";
    rotHtml += ">Landscape (USB on right)</option>"
               "<option value='3'";
    if (settings.rotation == ROT_LANDSCAPE_LEFT) rotHtml += " selected";
    rotHtml += ">Landscape flipped (USB on left)</option></select>";
    WiFiManagerParameter pRot(rotHtml.c_str());

    String invHtml =
        "<br><label style='display:flex;align-items:center;gap:8px;margin:10px 0 4px;'>"
        "<input type='checkbox' id='fr_inv' name='fr_inv' value='1' style='width:auto;'";
    if (settings.invertColors) invHtml += " checked";
    invHtml += ">Invert display colors (toggle for ST7789 / 2USB panels)</label>"
               "<input type='hidden' name='fr_present' value='1'>";
    WiFiManagerParameter pInv(invHtml.c_str());

    wm.addParameter(&pHeader);
    wm.addParameter(&pLat);
    wm.addParameter(&pLon);
    wm.addParameter(&pRad);
    wm.addParameter(&pPoll);
    wm.addParameter(&pSource);
    wm.addParameter(&pUrl);
    wm.addParameter(&pUnits);
    wm.addParameter(&pRot);
    wm.addParameter(&pInv);

    bool savedParams = false;

    auto applyFormValues = [&]() {
        // Guard so saving a form without our fields won't wipe stored settings.
        if (!wm.server || !wm.server->hasArg("fr_present")) {
            return;
        }

        double lat = strtod(wm.server->arg("fr_lat").c_str(), nullptr);
        double lon = strtod(wm.server->arg("fr_lon").c_str(), nullptr);
        if (std::isfinite(lat) && lat >= -90.0 && lat <= 90.0) {
            settings.homeLat = lat;
        }
        if (std::isfinite(lon) && lon >= -180.0 && lon <= 180.0) {
            settings.homeLon = lon;
        }

        int rad = wm.server->arg("fr_rad").toInt();
        if (rad >= 5 && rad <= 250) {
            settings.radiusNm = static_cast<uint16_t>(rad);
        }

        int poll = wm.server->arg("fr_poll").toInt();
        if (poll >= MIN_POLL_SEC && poll <= MAX_POLL_SEC) {
            settings.pollIntervalSec = static_cast<uint16_t>(poll);
        }

        int src = wm.server->arg("fr_src").toInt();
        if (src >= SOURCE_ADSB_FI && src <= SOURCE_CUSTOM_URL) {
            settings.sourceMode = static_cast<uint8_t>(src);
        }

        String urlArg = wm.server->arg("fr_url");
        urlArg.trim();
        strlcpy(settings.customUrl, urlArg.c_str(), sizeof(settings.customUrl));

        int units = wm.server->arg("fr_units").toInt();
        settings.units = (units == UNIT_KM) ? UNIT_KM : UNIT_NM;

        int rot = wm.server->arg("fr_rot").toInt();
        settings.rotation = (rot == ROT_LANDSCAPE_LEFT) ? ROT_LANDSCAPE_LEFT : ROT_LANDSCAPE_RIGHT;

        settings.invertColors = wm.server->hasArg("fr_inv");
        settings.configured = true;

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
        drawPortalBanner(tft, AP_SETUP_SSID, "192.168.4.1", false);
        result = wm.startConfigPortal(AP_SETUP_SSID);
        setStatusLedBlue(false);
        WiFi.mode(WIFI_STA);
        WiFi.setSleep(false);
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
