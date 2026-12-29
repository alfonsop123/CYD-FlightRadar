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

void drawPortalBanner(TFT_eSPI& tft, const char* apSsid, const char* apIp, bool isFirstBoot) {
    tft.fillScreen(COL_BLACK);
    tft.drawRoundRect(6, 6, SCREEN_W - 12, SCREEN_H - 12, 8, COL_GRID_OUTER);

    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(COL_SWEEP_LEAD, COL_BLACK);
    tft.drawString(APP_NAME " Setup", SCREEN_W / 2, 16, 4);

    tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
    tft.drawString(isFirstBoot ? "Quick Wi-Fi Setup (Step 1 of 2)" : "Wi-Fi AP Setup Active",
                   SCREEN_W / 2, 46, 2);

    tft.drawFastHLine(24, 68, SCREEN_W - 48, COL_BORDER);

    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(COL_WHITE, COL_BLACK);
    tft.drawString("1. Connect phone to Wi-Fi:", 20, 78, 2);
    tft.setTextColor(COL_ALT_CLIMB, COL_BLACK);
    tft.drawString(apSsid, 36, 98, 2);

    tft.setTextColor(COL_WHITE, COL_BLACK);
    tft.drawString("2. Open in browser:", 20, 122, 2);
    tft.setTextColor(COL_ALT_CRUISE, COL_BLACK);
    String url = String("http://") + apIp;
    tft.drawString(url, 36, 142, 2);

    tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
    tft.drawString("Tip: After connecting to home Wi-Fi,", 20, 174, 1);
    tft.drawString("open the IP shown on screen to search", 20, 186, 1);
    tft.drawString("by address & access all settings!", 20, 198, 1);

    tft.setTextDatum(TC_DATUM);
    char footer[64];
    snprintf(footer, sizeof(footer), "%s  |  v%s  |  Timeout: %us",
             CYD_VARIANT_NAME, APP_VERSION, AP_TIMEOUT_SECONDS);
    tft.drawString(footer, SCREEN_W / 2, 218, 1);
}

bool runPortal(AppSettings& settings, TFT_eSPI& tft, bool forcePortal) {
    WiFiManager wm;
    wm.setTitle(APP_NAME);
    wm.setDarkMode(true);
    wm.setConnectTimeout(20);
    wm.setConfigPortalTimeout(AP_TIMEOUT_SECONDS);
    wm.setHostname(MDNS_HOSTNAME);

    std::vector<const char*> menu = {"wifi", "info", "restart", "exit"};
    wm.setMenu(menu);

    char latBuf[16], lonBuf[16], radBuf[8];
    snprintf(latBuf, sizeof(latBuf), "%.4f", settings.homeLat);
    snprintf(lonBuf, sizeof(lonBuf), "%.4f", settings.homeLon);
    snprintf(radBuf, sizeof(radBuf), "%u", settings.radiusNm);

    // Beginner-friendly Quick Setup ONLY (no overwhelming 35-field wall!).
    // Full tabbed dashboard + address search lives at http://<cyd-ip>/ once online.
    WiFiManagerParameter pIntro(
        "<div style='background:#0d2215;border:1px solid #1d4b2c;border-radius:8px;padding:10px;margin:10px 0;font-size:13px;line-height:1.45;'>"
        "<b style='color:#39ff74;'>Quick Setup (2 easy steps)</b><br>"
        "1. Pick your home Wi-Fi &amp; password above and tap <b>Save</b>.<br>"
        "2. Once connected, the screen shows an IP like <code>http://cyd-flightradar.local/</code> — "
        "open it on your phone/PC to <b>search your address</b>, set watchlist alerts, themes, airports, quiet hours &amp; OTA updates!"
        "</div>"
        "<p style='font-size:12px;color:#9ab;margin:4px 0 8px;'>Optional — leave coordinates at 0.0 to set by address later:</p>");

    WiFiManagerParameter pLat("fr_lat", "Home Latitude (optional)", latBuf, sizeof(latBuf),
                              "inputmode='decimal' placeholder='e.g. 51.4779'");
    WiFiManagerParameter pLon("fr_lon", "Home Longitude (optional)", lonBuf, sizeof(lonBuf),
                              "inputmode='decimal' placeholder='e.g. -0.0015'");
    WiFiManagerParameter pRad("fr_rad", "Radar Range (nm, 5-250)", radBuf, sizeof(radBuf),
                              "type='number' min='5' max='250'");

    String optsHtml;
    optsHtml.reserve(700);
    optsHtml += "<label>Language</label><select name='fr_lang' style='width:100%;padding:8px;margin-top:3px;'>";
    optsHtml += "<option value='0'"; if (settings.language == LANG_EN) optsHtml += " selected";
    optsHtml += ">English</option><option value='1'"; if (settings.language == LANG_ES) optsHtml += " selected";
    optsHtml += ">Espanol</option><option value='2'"; if (settings.language == LANG_FR) optsHtml += " selected";
    optsHtml += ">Francais</option><option value='3'"; if (settings.language == LANG_DE) optsHtml += " selected";
    optsHtml += ">Deutsch</option></select>";

    optsHtml += "<label style='display:flex;align-items:center;gap:8px;margin-top:10px;'>"
                "<input type='checkbox' name='fr_inv' value='1' style='width:auto;'";
    if (settings.invertColors) optsHtml += " checked";
    optsHtml += ">Invert display colors (for ST7789 / 2USB panels)</label>"
                "<label style='display:flex;align-items:center;gap:8px;margin-top:6px;'>"
                "<input type='checkbox' name='fr_demo' value='1' style='width:auto;'";
    if (settings.demoMode) optsHtml += " checked";
    optsHtml += ">Start in Demo Mode (simulated aircraft)</label>"
                "<input type='hidden' name='fr_present' value='1'>";
    WiFiManagerParameter pOpts(optsHtml.c_str());

    wm.addParameter(&pIntro);
    wm.addParameter(&pLat);
    wm.addParameter(&pLon);
    wm.addParameter(&pRad);
    wm.addParameter(&pOpts);

    bool savedParams = false;

    auto applyFormValues = [&]() {
        if (!wm.server || !wm.server->hasArg("fr_present")) return;

        double lat = strtod(wm.server->arg("fr_lat").c_str(), nullptr);
        double lon = strtod(wm.server->arg("fr_lon").c_str(), nullptr);
        if (std::isfinite(lat) && lat >= -90.0 && lat <= 90.0) settings.homeLat = lat;
        if (std::isfinite(lon) && lon >= -180.0 && lon <= 180.0) settings.homeLon = lon;

        int rad = wm.server->arg("fr_rad").toInt();
        if (rad >= 5 && rad <= 250) settings.radiusNm = static_cast<uint16_t>(rad);

        int lang = wm.server->arg("fr_lang").toInt();
        if (lang >= 0 && lang < LANG_COUNT) settings.language = static_cast<uint8_t>(lang);

        settings.invertColors = wm.server->hasArg("fr_inv");
        settings.demoMode     = wm.server->hasArg("fr_demo");
        settings.configured   = true;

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
