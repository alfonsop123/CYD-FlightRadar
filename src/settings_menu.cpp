#include "settings_menu.h"

#include <WiFi.h>
#include <cstdio>

#include "i18n.h"
#include "settings.h"

namespace {

constexpr int16_t COLS       = 3;
constexpr int16_t ROWS       = 4;
constexpr int16_t PAD_X      = 6;
constexpr int16_t PAD_Y      = 5;
constexpr int16_t TOP_Y      = 50;
constexpr int16_t TILE_W     = (SCREEN_W - PAD_X * (COLS + 1)) / COLS;   // 98 px
constexpr int16_t TILE_H     = (SCREEN_H - TOP_Y - PAD_Y * (ROWS + 1)) / ROWS;  // 41 px
constexpr uint8_t PAGE_COUNT = 5;

uint8_t s_page = 0;  // 0=Display, 1=Perf/Radar, 2=Location/Feed, 3=Alerts/Quiet, 4=WiFi/OTA/Sys

int16_t tileX(int c) { return PAD_X + c * (TILE_W + PAD_X); }
int16_t tileY(int r) { return TOP_Y + PAD_Y + r * (TILE_H + PAD_Y); }

void drawTile(TFT_eSPI& tft, int c, int r, const char* title, const char* val,
              uint16_t borderCol, uint16_t valCol, uint16_t bgCol, uint16_t titleCol) {
    int16_t x = tileX(c);
    int16_t y = tileY(r);
    tft.fillRoundRect(x, y, TILE_W, TILE_H, 5, bgCol);
    tft.drawRoundRect(x, y, TILE_W, TILE_H, 5, borderCol);
    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(titleCol, bgCol);
    tft.drawString(title, x + TILE_W / 2, y + 6, 1);
    tft.setTextColor(valCol, bgCol);
    tft.drawString(val, x + TILE_W / 2, y + 19, 2);
}

const char* shortLang(uint8_t lang) {
    switch (lang) {
        case LANG_ES: return "ES";
        case LANG_FR: return "FR";
        case LANG_DE: return "DE";
        default:      return "EN";
    }
}

const char* shortLabelFmt(uint8_t fmt) {
    switch (fmt) {
        case LBL_CALLSIGN_ALT:     return "CS+ALT";
        case LBL_ALT_SPD:          return "ALT+SP";
        case LBL_CALLSIGN_SPD:     return "CS+SPD";
        case LBL_TYPE_ALT:         return "TYP+A";
        case LBL_CALLSIGN_ALT_SPD: return "ALL";
        default:                   return "CS";
    }
}

const char* shortFeed(uint8_t src) {
    switch (src) {
        case SOURCE_AIRPLANES_LIVE: return "APL";
        case SOURCE_ADSB_LOL:       return "LOL";
        case SOURCE_CUSTOM_URL:     return "URL";
        default:                    return "FI";
    }
}

const char* shortFilter(uint8_t f, const LangStrings& L) {
    switch (f) {
        case FILTER_AIR:   return L.fltAir;
        case FILTER_LOW:   return L.fltLow;
        case FILTER_HIGH:  return L.fltHigh;
        case FILTER_MIL:   return L.fltMil;
        case FILTER_WATCH: return L.fltWatch;
        default:           return L.fltAll;
    }
}

const char* shortTheme(uint8_t t, const LangStrings& L) {
    switch (t) {
        case THEME_AMBER:   return L.thmAmber;
        case THEME_CYAN:    return L.thmCyan;
        case THEME_STEALTH: return L.thmStealth;
        case THEME_NIGHT:   return L.thmNight;
        default:            return L.thmGreen;
    }
}

uint16_t nextPollSec(uint16_t cur) {
    if (cur < 10) return 10;
    if (cur < 15) return 15;
    if (cur < 30) return 30;
    if (cur < 60) return 60;
    return 5;
}

uint16_t nextProxNm(uint16_t cur) {
    if (cur == 0)  return 3;
    if (cur <= 3)  return 5;
    if (cur <= 5)  return 10;
    if (cur <= 10) return 20;
    return 0;
}

} // namespace

namespace SettingsMenu {

void drawFirstBootChooser(TFT_eSPI& tft) {
    tft.fillScreen(COL_BLACK);
    tft.drawRoundRect(6, 6, SCREEN_W - 12, SCREEN_H - 12, 8, COL_GRID_OUTER);

    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(COL_SWEEP_LEAD, COL_BLACK);
    tft.drawString(APP_NAME, SCREEN_W / 2, 16, 4);
    tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
    tft.drawString("Choose how to get started:", SCREEN_W / 2, 46, 2);

    const char* titles[3] = {"1. WI-FI HOTSPOT SETUP", "2. ON-DEVICE SETTINGS", "3. TRY DEMO MODE"};
    const char* subs[3]   = {"Connect phone -> 192.168.4.1", "Everything editable right on CYD!", "Live simulated radar (no Wi-Fi)"};
    const uint16_t cols[3] = {COL_SWEEP_LEAD, COL_ALT_CRUISE, COL_ALT_CLIMB};
    const uint16_t bgs[3]  = {0x0120, 0x0842, 0x2100};

    for (int i = 0; i < 3; ++i) {
        int16_t bx = 20, by = 72 + i * 50, bw = SCREEN_W - 40, bh = 42;
        tft.fillRoundRect(bx, by, bw, bh, 7, bgs[i]);
        tft.drawRoundRect(bx, by, bw, bh, 7, cols[i]);
        tft.setTextDatum(MC_DATUM);
        tft.setTextColor(cols[i], bgs[i]);
        tft.drawString(titles[i], SCREEN_W / 2, by + 14, 2);
        tft.setTextColor(COL_WHITE, bgs[i]);
        tft.drawString(subs[i], SCREEN_W / 2, by + 31, 1);
    }
}

FirstBootChoice handleFirstBootTap(int16_t sx, int16_t sy) {
    if (sx < 16 || sx > SCREEN_W - 16) return FB_NONE;
    if (sy >= 72 && sy < 114)  return FB_WIFI_AP;
    if (sy >= 122 && sy < 164) return FB_ON_DEVICE;
    if (sy >= 172 && sy < 214) return FB_DEMO;
    return FB_NONE;
}

void draw(TFT_eSPI& tft, const AppSettings& settings, bool tempMuted) {
    const LangStrings& L   = i18n(settings.language);
    const ThemePalette pal = themePaletteFor(settings.theme);

    bool isNight      = (settings.theme == THEME_NIGHT);
    uint16_t hdrBg    = isNight ? 0x2000 : COL_SIDEBAR_BG;
    uint16_t tileBg   = isNight ? 0x1000 : COL_SIDEBAR_BG;
    uint16_t retBg    = isNight ? 0x4000 : pal.sweep1;
    uint16_t textMain = isNight ? 0xF800 : COL_WHITE;
    uint16_t titleDim = isNight ? 0xA000 : COL_TEXT_DIM;
    uint16_t otaBg    = isNight ? 0x3000 : 0x2100;

    tft.fillScreen(COL_BLACK);
    tft.fillRect(0, 0, SCREEN_W, TOP_Y - 2, hdrBg);
    tft.drawFastHLine(0, TOP_Y - 2, SCREEN_W, pal.gridOuter);

    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(pal.sweepLead, hdrBg);
    char hdrTitle[36];
    snprintf(hdrTitle, sizeof(hdrTitle), "%s %u/%u", L.settingsTitle,
             static_cast<unsigned>(s_page + 1), static_cast<unsigned>(PAGE_COUNT));
    tft.drawString(hdrTitle, 8, 5, 2);

    tft.setTextDatum(TR_DATUM);
    char perf[40];
    snprintf(perf, sizeof(perf), "%uMHz %uFPS %uKB",
             settings.cpuMhz, settings.fpsCap,
             static_cast<unsigned>(ESP.getFreeHeap() / 1024U));
    tft.fillRoundRect(SCREEN_W - 122, 4, 116, 17, 4, tileBg);
    tft.drawRoundRect(SCREEN_W - 122, 4, 116, 17, 4, pal.gridOuter);
    tft.setTextColor(pal.sweepLead, tileBg);
    tft.drawString(perf, SCREEN_W - 10, 9, 1);

    tft.setTextDatum(TL_DATUM);
    char netLine[64];
    if (WiFi.status() == WL_CONNECTED) {
        snprintf(netLine, sizeof(netLine), "http://%s/ (%s.local)",
                 WiFi.localIP().toString().c_str(), MDNS_HOSTNAME);
        tft.setTextColor(pal.sweepLead, hdrBg);
    } else {
        strlcpy(netLine, L.offlineHint, sizeof(netLine));
        tft.setTextColor(COL_WARN, hdrBg);
    }
    tft.drawString(netLine, 8, 28, 1);

    char vBuf[20];
    if (s_page == 0) {
        // PAGE 1/5: Display & Everyday
        drawTile(tft, 0, 0, L.tileTheme, shortTheme(settings.theme, L), pal.sweepLead, pal.sweepLead, tileBg, titleDim);
        drawTile(tft, 1, 0, L.tileUnits, settings.units == UNIT_KM ? "KM" : "NM", pal.gridOuter, textMain, tileBg, titleDim);
        drawTile(tft, 2, 0, L.tileFilter, shortFilter(settings.altFilter, L), pal.gridOuter, pal.proxRing, tileBg, titleDim);

        bool soundOn = settings.audioEnabled && !tempMuted;
        drawTile(tft, 0, 1, L.tileAudio, soundOn ? L.onTxt : L.mutedTxt,
                 soundOn ? pal.sweepLead : pal.gridOuter, soundOn ? pal.sweepLead : COL_WARN, tileBg, titleDim);
        snprintf(vBuf, sizeof(vBuf), "%d%%", (static_cast<int>(settings.brightness) * 100) / 255);
        drawTile(tft, 1, 1, L.tileBright, vBuf, pal.gridOuter, textMain, tileBg, titleDim);
        drawTile(tft, 2, 1, L.tileInvert, settings.invertColors ? L.onTxt : L.offTxt,
                 settings.invertColors ? pal.sweepLead : pal.gridOuter, textMain, tileBg, titleDim);

        drawTile(tft, 0, 2, L.tileHdgUp, settings.headingUp ? L.onTxt : L.offTxt, pal.gridOuter, textMain, tileBg, titleDim);
        drawTile(tft, 1, 2, L.tileLang, shortLang(settings.language), pal.sweepLead, textMain, tileBg, titleDim);
        drawTile(tft, 2, 2, L.tileDemo, settings.demoMode ? L.onTxt : L.offTxt,
                 settings.demoMode ? COL_WARN : pal.gridOuter, settings.demoMode ? COL_WARN : textMain, tileBg, titleDim);

        drawTile(tft, 0, 3, "PAGE 2", L.tileMore, pal.sweepLead, pal.sweepLead, tileBg, titleDim);
        drawTile(tft, 1, 3, L.tileOta, "UPD", COL_WARN, COL_WARN, otaBg, titleDim);
        drawTile(tft, 2, 3, L.tileReturn, L.radar, pal.sweepLead, pal.sweepLead, retBg, titleDim);
    } else if (s_page == 1) {
        // PAGE 2/5: Performance & Radar
        snprintf(vBuf, sizeof(vBuf), "%u", settings.fpsCap);
        drawTile(tft, 0, 0, L.tileFps, vBuf, pal.sweepLead, pal.sweepLead, tileBg, titleDim);
        snprintf(vBuf, sizeof(vBuf), "%uMHz", settings.cpuMhz);
        drawTile(tft, 1, 0, L.tileCpu, vBuf, pal.sweepLead, textMain, tileBg, titleDim);
        drawTile(tft, 2, 0, L.tileLabels, shortLabelFmt(settings.labelFormat), pal.gridOuter, pal.proxRing, tileBg, titleDim);

        drawTile(tft, 0, 1, L.tileTrails, settings.showTrails ? L.onTxt : L.offTxt,
                 settings.showTrails ? pal.sweepLead : pal.gridOuter, textMain, tileBg, titleDim);
        drawTile(tft, 1, 1, L.tileSmooth, settings.smoothMotion ? L.onTxt : L.offTxt,
                 settings.smoothMotion ? pal.sweepLead : pal.gridOuter, textMain, tileBg, titleDim);
        drawTile(tft, 2, 1, L.tileRotate, settings.rotation == ROT_LANDSCAPE_LEFT ? "USB-L" : "USB-R",
                 pal.gridOuter, textMain, tileBg, titleDim);

        drawTile(tft, 0, 2, L.tileAutoBl, settings.autoBrightness ? L.onTxt : L.offTxt,
                 settings.autoBrightness ? pal.sweepLead : pal.gridOuter, textMain, tileBg, titleDim);
        if (settings.sleepTimeoutMin == 0) strlcpy(vBuf, L.offTxt, sizeof(vBuf));
        else snprintf(vBuf, sizeof(vBuf), "%um", settings.sleepTimeoutMin);
        drawTile(tft, 1, 2, L.tileSleep, vBuf, pal.gridOuter, textMain, tileBg, titleDim);
        drawTile(tft, 2, 2, "ROUTES", settings.routeLookup ? L.onTxt : L.offTxt,
                 settings.routeLookup ? pal.sweepLead : pal.gridOuter, textMain, tileBg, titleDim);

        drawTile(tft, 0, 3, "PAGE 3", L.tileMore, pal.sweepLead, pal.sweepLead, tileBg, titleDim);
        drawTile(tft, 1, 3, "LIVE LIST", "FLIGHTS", pal.proxRing, pal.proxRing, tileBg, titleDim);
        drawTile(tft, 2, 3, "PAGE 1", L.tileBack, pal.sweepLead, pal.sweepLead, retBg, titleDim);
    } else if (s_page == 2) {
        // PAGE 3/5: Location, Airports & Feed (100% standalone!)
        drawTile(tft, 0, 0, "ADDRESS", "SEARCH", pal.sweepLead, pal.sweepLead, tileBg, titleDim);
        snprintf(vBuf, sizeof(vBuf), "%.2f", settings.homeLat);
        drawTile(tft, 1, 0, "HOME LAT", vBuf, pal.gridOuter, textMain, tileBg, titleDim);
        snprintf(vBuf, sizeof(vBuf), "%.2f", settings.homeLon);
        drawTile(tft, 2, 0, "HOME LON", vBuf, pal.gridOuter, textMain, tileBg, titleDim);

        drawTile(tft, 0, 1, "AIRPORTS", "FIND 3", pal.proxRing, pal.proxRing, tileBg, titleDim);
        drawTile(tft, 1, 1, "AIRPORTS", settings.airportsStr[0] ? "CLEAR" : "NONE", pal.gridOuter,
                 settings.airportsStr[0] ? COL_WARN : titleDim, tileBg, titleDim);
        snprintf(vBuf, sizeof(vBuf), "%unm", settings.radiusNm);
        drawTile(tft, 2, 1, "RANGE", vBuf, pal.sweepLead, textMain, tileBg, titleDim);

        drawTile(tft, 0, 2, "API FEED", shortFeed(settings.sourceMode), pal.sweepLead, pal.sweepLead, tileBg, titleDim);
        drawTile(tft, 1, 2, "CUSTOM", settings.customUrl[0] ? "EDIT" : "SET URL", pal.gridOuter, textMain, tileBg, titleDim);
        snprintf(vBuf, sizeof(vBuf), "%us", settings.pollIntervalSec);
        drawTile(tft, 2, 2, "POLL", vBuf, pal.gridOuter, textMain, tileBg, titleDim);

        drawTile(tft, 0, 3, "PAGE 4", L.tileMore, pal.sweepLead, pal.sweepLead, tileBg, titleDim);
        if (settings.proxAlertNm == 0) strlcpy(vBuf, L.offTxt, sizeof(vBuf));
        else snprintf(vBuf, sizeof(vBuf), "%unm", settings.proxAlertNm);
        drawTile(tft, 1, 3, "PROX RAD", vBuf, pal.gridOuter, pal.proxRing, tileBg, titleDim);
        drawTile(tft, 2, 3, "PAGE 2", L.tileBack, pal.sweepLead, pal.sweepLead, retBg, titleDim);
    } else if (s_page == 3) {
        // PAGE 4/5: Alerts, Watchlist & Quiet Hours
        drawTile(tft, 0, 0, "LED ALRT", settings.ledAlerts ? L.onTxt : L.offTxt,
                 settings.ledAlerts ? pal.sweepLead : pal.gridOuter, textMain, tileBg, titleDim);
        drawTile(tft, 1, 0, "EMG ALRT", (settings.alertMask & ALERT_EMERGENCY) ? L.onTxt : L.offTxt,
                 (settings.alertMask & ALERT_EMERGENCY) ? COL_ERROR : pal.gridOuter, textMain, tileBg, titleDim);
        drawTile(tft, 2, 0, "MIL ALRT", (settings.alertMask & ALERT_MILITARY) ? L.onTxt : L.offTxt,
                 (settings.alertMask & ALERT_MILITARY) ? pal.proxRing : pal.gridOuter, textMain, tileBg, titleDim);

        drawTile(tft, 0, 1, "GOV ALRT", (settings.alertMask & ALERT_GOVERNMENT) ? L.onTxt : L.offTxt,
                 (settings.alertMask & ALERT_GOVERNMENT) ? pal.sweepLead : pal.gridOuter, textMain, tileBg, titleDim);
        drawTile(tft, 1, 1, "HELI", (settings.alertMask & ALERT_HELICOPTER) ? L.onTxt : L.offTxt,
                 (settings.alertMask & ALERT_HELICOPTER) ? pal.sweepLead : pal.gridOuter, textMain, tileBg, titleDim);
        drawTile(tft, 2, 1, "PROX", (settings.alertMask & ALERT_PROXIMITY) ? L.onTxt : L.offTxt,
                 (settings.alertMask & ALERT_PROXIMITY) ? pal.proxRing : pal.gridOuter, textMain, tileBg, titleDim);

        drawTile(tft, 0, 2, "WATCH", (settings.alertMask & ALERT_WATCHLIST) ? L.onTxt : L.offTxt,
                 (settings.alertMask & ALERT_WATCHLIST) ? COL_WATCHED : pal.gridOuter, textMain, tileBg, titleDim);
        drawTile(tft, 1, 2, "WATCHLST", settings.watchlist[0] ? "EDIT" : "ADD", pal.sweepLead, textMain, tileBg, titleDim);
        drawTile(tft, 2, 2, L.tileQuiet, settings.quietEnabled ? L.onTxt : L.offTxt,
                 settings.quietEnabled ? pal.sweepLead : pal.gridOuter, textMain, tileBg, titleDim);

        drawTile(tft, 0, 3, "PAGE 5", L.tileMore, pal.sweepLead, pal.sweepLead, tileBg, titleDim);
        snprintf(vBuf, sizeof(vBuf), "%+dh", static_cast<int>(settings.tzOffsetHours));
        drawTile(tft, 1, 3, "TZ UTC", vBuf, pal.gridOuter, textMain, tileBg, titleDim);
        drawTile(tft, 2, 3, "PAGE 3", L.tileBack, pal.sweepLead, pal.sweepLead, retBg, titleDim);
    } else {
        // PAGE 5/5: Wi-Fi, OTA Update, Quiet Schedule & System
        drawTile(tft, 0, 0, "WI-FI", "JOIN NET", pal.sweepLead, pal.sweepLead, tileBg, titleDim);
        drawTile(tft, 1, 0, L.tileOta, L.tileCheck, COL_WARN, COL_WARN, otaBg, titleDim);
        drawTile(tft, 2, 0, "VERSION", "v" APP_VERSION, pal.gridOuter, pal.gridLabel, tileBg, titleDim);

        drawTile(tft, 0, 1, L.tileSdLog, settings.sdLogEnabled ? L.onTxt : L.offTxt,
                 settings.sdLogEnabled ? pal.sweepLead : pal.gridOuter, textMain, tileBg, titleDim);
        snprintf(vBuf, sizeof(vBuf), "%02u:00", settings.quietStartHr);
        drawTile(tft, 1, 1, "Q-START", vBuf, pal.gridOuter, textMain, tileBg, titleDim);
        snprintf(vBuf, sizeof(vBuf), "%02u:00", settings.quietEndHr);
        drawTile(tft, 2, 1, "Q-END", vBuf, pal.gridOuter, textMain, tileBg, titleDim);

        drawTile(tft, 0, 2, "Q-MUTE", settings.quietMuteAudio ? L.onTxt : L.offTxt,
                 settings.quietMuteAudio ? pal.sweepLead : pal.gridOuter, textMain, tileBg, titleDim);
        drawTile(tft, 1, 2, "Q-NVG", settings.quietNightTheme ? L.onTxt : L.offTxt,
                 settings.quietNightTheme ? pal.sweepLead : pal.gridOuter, textMain, tileBg, titleDim);
        drawTile(tft, 2, 2, L.tileTouch, L.tileCal, pal.proxRing, pal.gridLabel, tileBg, titleDim);

        drawTile(tft, 0, 3, L.tileWifiAp, L.tileSetup, pal.proxRing, pal.proxRing, tileBg, titleDim);
        drawTile(tft, 1, 3, L.tileReboot, L.tileRestart, COL_ERROR, COL_ERROR, tileBg, titleDim);
        drawTile(tft, 2, 3, "PAGE 4", L.tileBack, pal.sweepLead, pal.sweepLead, retBg, titleDim);
    }
}

MenuAction handleTap(int16_t sx, int16_t sy, AppSettings& settings, bool& tempMuted, TFT_eSPI& tft) {
    // Tappable top-right perf pill cycles FPS cap right on device
    if (sy >= 0 && sy < 26 && sx >= SCREEN_W - 128) {
        if (settings.fpsCap <= 15)      settings.fpsCap = 24;
        else if (settings.fpsCap <= 24) settings.fpsCap = 30;
        else if (settings.fpsCap <= 30) settings.fpsCap = 45;
        else                            settings.fpsCap = 15;
        draw(tft, settings, tempMuted);
        return MENU_CHANGED_DISPLAY;
    }
    // Tapping "SETTINGS x/5" title cycles pages quickly
    if (sy >= 0 && sy < 26 && sx < 130) {
        s_page = static_cast<uint8_t>((s_page + 1) % PAGE_COUNT);
        draw(tft, settings, tempMuted);
        return MENU_NONE;
    }
    if (sy < TOP_Y) return MENU_NONE;

    int hitCol = -1, hitRow = -1;
    for (int r = 0; r < ROWS; ++r) {
        int16_t y = tileY(r);
        if (sy >= y && sy < y + TILE_H) { hitRow = r; break; }
    }
    for (int c = 0; c < COLS; ++c) {
        int16_t x = tileX(c);
        if (sx >= x && sx < x + TILE_W) { hitCol = c; break; }
    }
    if (hitCol < 0 || hitRow < 0) return MENU_NONE;

    int idx = hitRow * COLS + hitCol;
    if (s_page == 0) {
        switch (idx) {
            case 0: settings.theme = static_cast<uint8_t>((settings.theme + 1) % THEME_COUNT); draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 1: settings.units = (settings.units == UNIT_KM) ? UNIT_NM : UNIT_KM; draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 2: settings.altFilter = static_cast<uint8_t>((settings.altFilter + 1) % FILTER_COUNT); draw(tft, settings, tempMuted); return MENU_CHANGED_FEED;
            case 3:
                if (!settings.audioEnabled) { settings.audioEnabled = true; tempMuted = false; draw(tft, settings, tempMuted); return MENU_AUDIO_TEST; }
                tempMuted = !tempMuted; draw(tft, settings, tempMuted); return tempMuted ? MENU_NONE : MENU_AUDIO_TEST;
            case 4:
                if (settings.brightness < 50) settings.brightness = 70;
                else if (settings.brightness < 110) settings.brightness = 145;
                else if (settings.brightness < 210) settings.brightness = 255;
                else settings.brightness = 25;
                settings.autoBrightness = false; draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 5: settings.invertColors = !settings.invertColors; tft.invertDisplay(settings.invertColors); draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 6: settings.headingUp = !settings.headingUp; draw(tft, settings, tempMuted); return MENU_CHANGED_FEED;
            case 7: settings.language = static_cast<uint8_t>((settings.language + 1) % LANG_COUNT); draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 8: settings.demoMode = !settings.demoMode; draw(tft, settings, tempMuted); return MENU_CHANGED_FEED;
            case 9: s_page = 1; draw(tft, settings, tempMuted); return MENU_NONE;
            case 10: s_page = 0; return MENU_CHECK_OTA;
            case 11: s_page = 0; return MENU_CLOSE;
        }
    } else if (s_page == 1) {
        switch (idx) {
            case 0:
                if (settings.fpsCap <= 15) settings.fpsCap = 24;
                else if (settings.fpsCap <= 24) settings.fpsCap = 30;
                else if (settings.fpsCap <= 30) settings.fpsCap = 45;
                else settings.fpsCap = 15;
                draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 1:
                if (settings.cpuMhz <= 80) settings.cpuMhz = 160;
                else if (settings.cpuMhz <= 160) settings.cpuMhz = 240;
                else settings.cpuMhz = 80;
                draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 2: settings.labelFormat = static_cast<uint8_t>((settings.labelFormat + 1) % LBL_FORMAT_COUNT); draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 3: settings.showTrails = !settings.showTrails; draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 4: settings.smoothMotion = !settings.smoothMotion; draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 5: settings.rotation = (settings.rotation == ROT_LANDSCAPE_LEFT) ? ROT_LANDSCAPE_RIGHT : ROT_LANDSCAPE_LEFT; tft.setRotation(settings.rotation); draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 6: settings.autoBrightness = !settings.autoBrightness; draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 7:
                if (settings.sleepTimeoutMin == 0) settings.sleepTimeoutMin = 5;
                else if (settings.sleepTimeoutMin <= 5) settings.sleepTimeoutMin = 15;
                else if (settings.sleepTimeoutMin <= 15) settings.sleepTimeoutMin = 30;
                else settings.sleepTimeoutMin = 0;
                draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 8: settings.routeLookup = !settings.routeLookup; draw(tft, settings, tempMuted); return MENU_CHANGED_FEED;
            case 9: s_page = 2; draw(tft, settings, tempMuted); return MENU_NONE;
            case 10: return MENU_BROWSE_FLIGHTS;
            case 11: s_page = 0; draw(tft, settings, tempMuted); return MENU_NONE;
        }
    } else if (s_page == 2) {
        switch (idx) {
            case 0: return MENU_EDIT_ADDR;
            case 1: return MENU_EDIT_LAT;
            case 2: return MENU_EDIT_LON;
            case 3: return MENU_FIND_AIRPORTS;
            case 4: settings.airportsStr[0] = '\0'; draw(tft, settings, tempMuted); return MENU_CHANGED_FEED;
            case 5: settings.radiusNm = SettingsStore::nextRadiusNm(settings.radiusNm); draw(tft, settings, tempMuted); return MENU_CHANGED_FEED;
            case 6:
                if (settings.sourceMode == SOURCE_ADSB_FI) settings.sourceMode = SOURCE_AIRPLANES_LIVE;
                else if (settings.sourceMode == SOURCE_AIRPLANES_LIVE) settings.sourceMode = SOURCE_ADSB_LOL;
                else if (settings.sourceMode == SOURCE_ADSB_LOL) settings.sourceMode = SOURCE_CUSTOM_URL;
                else settings.sourceMode = SOURCE_ADSB_FI;
                draw(tft, settings, tempMuted); return MENU_CHANGED_FEED;
            case 7: return MENU_EDIT_CUSTOM_URL;
            case 8: settings.pollIntervalSec = nextPollSec(settings.pollIntervalSec); draw(tft, settings, tempMuted); return MENU_CHANGED_FEED;
            case 9: s_page = 3; draw(tft, settings, tempMuted); return MENU_NONE;
            case 10: settings.proxAlertNm = nextProxNm(settings.proxAlertNm); draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 11: s_page = 1; draw(tft, settings, tempMuted); return MENU_NONE;
        }
    } else if (s_page == 3) {
        switch (idx) {
            case 0: settings.ledAlerts = !settings.ledAlerts; draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 1: settings.alertMask ^= ALERT_EMERGENCY; draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 2: settings.alertMask ^= ALERT_MILITARY; draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 3: settings.alertMask ^= ALERT_GOVERNMENT; draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 4: settings.alertMask ^= ALERT_HELICOPTER; draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 5: settings.alertMask ^= ALERT_PROXIMITY; draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 6: settings.alertMask ^= ALERT_WATCHLIST; draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 7: return MENU_EDIT_WATCHLIST;
            case 8: settings.quietEnabled = !settings.quietEnabled; draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 9: s_page = 4; draw(tft, settings, tempMuted); return MENU_NONE;
            case 10:
                settings.tzOffsetHours = (settings.tzOffsetHours >= 14) ? -12 : static_cast<int8_t>(settings.tzOffsetHours + 1);
                draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 11: s_page = 2; draw(tft, settings, tempMuted); return MENU_NONE;
        }
    } else {
        switch (idx) {
            case 0: return MENU_JOIN_WIFI;
            case 1: s_page = 0; return MENU_CHECK_OTA;
            case 3: settings.sdLogEnabled = !settings.sdLogEnabled; draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 4: settings.quietStartHr = static_cast<uint8_t>((settings.quietStartHr + 1) % 24); draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 5: settings.quietEndHr = static_cast<uint8_t>((settings.quietEndHr + 1) % 24); draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 6: settings.quietMuteAudio = !settings.quietMuteAudio; draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 7: settings.quietNightTheme = !settings.quietNightTheme; settings.quietAutoDim = settings.quietNightTheme; draw(tft, settings, tempMuted); return MENU_CHANGED_DISPLAY;
            case 8: s_page = 0; return MENU_CALIBRATE;
            case 9: s_page = 0; return MENU_LAUNCH_AP;
            case 10: s_page = 0; return MENU_REBOOT;
            case 11: s_page = 3; draw(tft, settings, tempMuted); return MENU_NONE;
        }
    }
    return MENU_NONE;
}

} // namespace SettingsMenu
