#include "settings_menu.h"

#include <WiFi.h>
#include <cstdio>

#include "i18n.h"

namespace {

constexpr int16_t COLS    = 3;
constexpr int16_t ROWS    = 4;
constexpr int16_t PAD_X   = 6;
constexpr int16_t PAD_Y   = 5;
constexpr int16_t TOP_Y   = 50;
constexpr int16_t TILE_W  = (SCREEN_W - PAD_X * (COLS + 1)) / COLS;   // 98 px
constexpr int16_t TILE_H  = (SCREEN_H - TOP_Y - PAD_Y * (ROWS + 1)) / ROWS;  // 41 px

uint8_t s_page = 0;  // 0 = Display & Everyday, 1 = Performance, Power & System

int16_t tileX(int c) { return PAD_X + c * (TILE_W + PAD_X); }
int16_t tileY(int r) { return TOP_Y + PAD_Y + r * (TILE_H + PAD_Y); }

void drawTile(TFT_eSPI& tft, int c, int r, const char* title, const char* val,
              uint16_t borderCol, uint16_t valCol, uint16_t bgCol = COL_SIDEBAR_BG) {
    int16_t x = tileX(c);
    int16_t y = tileY(r);
    tft.fillRoundRect(x, y, TILE_W, TILE_H, 5, bgCol);
    tft.drawRoundRect(x, y, TILE_W, TILE_H, 5, borderCol);
    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(COL_TEXT_DIM, bgCol);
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
        case LBL_CALLSIGN:
        default:                   return "CS";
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
    const char* subs[3]   = {"Connect phone -> 192.168.4.1", "Theme, invert, touch cal & more", "Live simulated radar (no Wi-Fi)"};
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

    // Theme-aware background tints so tapping THEME gives an instant LIVE preview!
    uint16_t hdrBg    = (settings.theme == THEME_NIGHT) ? 0x2000 : COL_SIDEBAR_BG;
    uint16_t tileBg   = (settings.theme == THEME_NIGHT) ? 0x1000 : COL_SIDEBAR_BG;
    uint16_t retBg    = (settings.theme == THEME_NIGHT) ? 0x4000 : pal.sweep1;
    uint16_t textMain = (settings.theme == THEME_NIGHT) ? 0xF800 : COL_WHITE;

    tft.fillScreen(COL_BLACK);

    // Top info header: live IP + perf readout (MHz / FPS / free KB)
    tft.fillRect(0, 0, SCREEN_W, TOP_Y - 2, hdrBg);
    tft.drawFastHLine(0, TOP_Y - 2, SCREEN_W, pal.gridOuter);
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(pal.sweepLead, hdrBg);
    char hdrTitle[36];
    snprintf(hdrTitle, sizeof(hdrTitle), "%s %u/3", L.settingsTitle, static_cast<unsigned>(s_page + 1));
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

    if (s_page == 0) {
        // PAGE 1/2: Everyday & Display Controls
        drawTile(tft, 0, 0, L.tileTheme, shortTheme(settings.theme, L), pal.sweepLead, pal.sweepLead, tileBg);
        drawTile(tft, 1, 0, L.tileUnits, settings.units == UNIT_KM ? "KM" : "NM", pal.gridOuter, textMain, tileBg);
        drawTile(tft, 2, 0, L.tileFilter, shortFilter(settings.altFilter, L), pal.gridOuter, pal.proxRing, tileBg);

        bool soundOn = settings.audioEnabled && !tempMuted;
        drawTile(tft, 0, 1, L.tileAudio, soundOn ? L.onTxt : L.mutedTxt,
                 soundOn ? pal.sweepLead : pal.gridOuter, soundOn ? pal.sweepLead : COL_WARN, tileBg);

        char brVal[12];
        int pct = (static_cast<int>(settings.brightness) * 100) / 255;
        snprintf(brVal, sizeof(brVal), "%d%%", pct);
        drawTile(tft, 1, 1, L.tileBright, brVal, pal.gridOuter, textMain, tileBg);
        drawTile(tft, 2, 1, L.tileInvert, settings.invertColors ? L.onTxt : L.offTxt,
                 settings.invertColors ? pal.sweepLead : pal.gridOuter, textMain, tileBg);

        drawTile(tft, 0, 2, L.tileHdgUp, settings.headingUp ? L.onTxt : L.offTxt, pal.gridOuter, textMain, tileBg);
        drawTile(tft, 1, 2, L.tileLang, shortLang(settings.language), pal.sweepLead, textMain, tileBg);
        drawTile(tft, 2, 2, L.tileDemo, settings.demoMode ? L.onTxt : L.offTxt,
                 settings.demoMode ? COL_WARN : pal.gridOuter, settings.demoMode ? COL_WARN : textMain, tileBg);

        drawTile(tft, 0, 3, "PAGE 2", L.tileMore, pal.sweepLead, pal.sweepLead, tileBg);
        drawTile(tft, 1, 3, L.tileWifiAp, L.tileSetup, pal.proxRing, pal.proxRing, tileBg);
        drawTile(tft, 2, 3, L.tileReturn, L.radar, pal.sweepLead, pal.sweepLead, retBg);
    } else if (s_page == 1) {
        // PAGE 2/3: Performance, Power & Alerts
        char vBuf[16];
        snprintf(vBuf, sizeof(vBuf), "%u", settings.fpsCap);
        drawTile(tft, 0, 0, L.tileFps, vBuf, pal.sweepLead, pal.sweepLead, tileBg);
        snprintf(vBuf, sizeof(vBuf), "%uMHz", settings.cpuMhz);
        drawTile(tft, 1, 0, L.tileCpu, vBuf, pal.sweepLead, textMain, tileBg);
        drawTile(tft, 2, 0, L.tileLabels, shortLabelFmt(settings.labelFormat), pal.gridOuter, pal.proxRing, tileBg);

        drawTile(tft, 0, 1, L.tileTrails, settings.showTrails ? L.onTxt : L.offTxt,
                 settings.showTrails ? pal.sweepLead : pal.gridOuter, textMain, tileBg);
        drawTile(tft, 1, 1, L.tileSmooth, settings.smoothMotion ? L.onTxt : L.offTxt,
                 settings.smoothMotion ? pal.sweepLead : pal.gridOuter, textMain, tileBg);
        drawTile(tft, 2, 1, L.tileRotate, settings.rotation == ROT_LANDSCAPE_LEFT ? "USB-L" : "USB-R",
                 pal.gridOuter, textMain, tileBg);

        drawTile(tft, 0, 2, L.tileAutoBl, settings.autoBrightness ? L.onTxt : L.offTxt,
                 settings.autoBrightness ? pal.sweepLead : pal.gridOuter, textMain, tileBg);
        if (settings.sleepTimeoutMin == 0) strlcpy(vBuf, L.offTxt, sizeof(vBuf));
        else snprintf(vBuf, sizeof(vBuf), "%um", settings.sleepTimeoutMin);
        drawTile(tft, 1, 2, L.tileSleep, vBuf, pal.gridOuter, textMain, tileBg);
        drawTile(tft, 2, 2, L.tileQuiet, settings.quietEnabled ? L.onTxt : L.offTxt,
                 settings.quietEnabled ? pal.sweepLead : pal.gridOuter, textMain, tileBg);

        drawTile(tft, 0, 3, "PAGE 3", L.tileMore, pal.sweepLead, pal.sweepLead, tileBg);
        drawTile(tft, 1, 3, L.tileSdLog, settings.sdLogEnabled ? L.onTxt : L.offTxt,
                 settings.sdLogEnabled ? pal.sweepLead : pal.gridOuter, textMain, tileBg);
        drawTile(tft, 2, 3, "PAGE 1", L.tileBack, pal.sweepLead, pal.sweepLead, retBg);
    } else {
        // PAGE 3/3: Firmware OTA Update & System Tools (no phone required!)
        uint16_t otaBg = (settings.theme == THEME_NIGHT) ? 0x3000 : 0x2100;
        drawTile(tft, 0, 0, L.tileOta, L.tileCheck, COL_WARN, COL_WARN, otaBg);
        drawTile(tft, 1, 0, "VERSION", "v" APP_VERSION, pal.gridOuter, pal.gridLabel, tileBg);
        drawTile(tft, 2, 0, L.tileTouch, L.tileCal, pal.proxRing, pal.gridLabel, tileBg);

        drawTile(tft, 0, 1, L.tileWifiAp, L.tileSetup, pal.proxRing, pal.proxRing, tileBg);
        drawTile(tft, 1, 1, L.tileReboot, L.tileRestart, COL_ERROR, COL_ERROR, tileBg);
        drawTile(tft, 2, 1, L.tileReturn, L.radar, pal.sweepLead, pal.sweepLead, retBg);

        drawTile(tft, 0, 3, "PAGE 2", L.tileBack, pal.sweepLead, pal.sweepLead, tileBg);
        drawTile(tft, 2, 3, L.tileReturn, L.radar, pal.sweepLead, pal.sweepLead, retBg);
    }
}

MenuAction handleTap(int16_t sx, int16_t sy, AppSettings& settings, bool& tempMuted, TFT_eSPI& tft) {
    // Tappable top-right perf pill cycles FPS cap (15 -> 24 -> 30 -> 45) right on device!
    if (sy >= 0 && sy < 26 && sx >= SCREEN_W - 128) {
        if (settings.fpsCap <= 15)      settings.fpsCap = 24;
        else if (settings.fpsCap <= 24) settings.fpsCap = 30;
        else if (settings.fpsCap <= 30) settings.fpsCap = 45;
        else                            settings.fpsCap = 15;
        draw(tft, settings, tempMuted);
        return MENU_CHANGED_DISPLAY;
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
            case 0: // THEME (instant live preview!)
                settings.theme = static_cast<uint8_t>((settings.theme + 1) % THEME_COUNT);
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_DISPLAY;
            case 1: // UNITS
                settings.units = (settings.units == UNIT_KM) ? UNIT_NM : UNIT_KM;
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_DISPLAY;
            case 2: // FILTER
                settings.altFilter = static_cast<uint8_t>((settings.altFilter + 1) % FILTER_COUNT);
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_FEED;
            case 3: // AUDIO
                if (!settings.audioEnabled) {
                    settings.audioEnabled = true;
                    tempMuted = false;
                    draw(tft, settings, tempMuted);
                    return MENU_AUDIO_TEST;
                }
                tempMuted = !tempMuted;
                draw(tft, settings, tempMuted);
                return tempMuted ? MENU_NONE : MENU_AUDIO_TEST;
            case 4: // BRIGHTNESS (perceptual curve: 10% -> 27% -> 57% -> 100%)
                if (settings.brightness < 50)       settings.brightness = 70;
                else if (settings.brightness < 110) settings.brightness = 145;
                else if (settings.brightness < 210) settings.brightness = 255;
                else                                settings.brightness = 25;
                settings.autoBrightness = false;
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_DISPLAY;
            case 5: // INVERT
                settings.invertColors = !settings.invertColors;
                tft.invertDisplay(settings.invertColors);
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_DISPLAY;
            case 6: // HEADING-UP
                settings.headingUp = !settings.headingUp;
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_FEED;
            case 7: // LANGUAGE (translates entire Settings screen immediately!)
                settings.language = static_cast<uint8_t>((settings.language + 1) % LANG_COUNT);
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_DISPLAY;
            case 8: // DEMO
                settings.demoMode = !settings.demoMode;
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_FEED;
            case 9: // MORE -> Page 2/2
                s_page = 1;
                draw(tft, settings, tempMuted);
                return MENU_NONE;
            case 10: // LAUNCH AP PORTAL
                s_page = 0;
                return MENU_LAUNCH_AP;
            case 11: // BACK TO RADAR
                s_page = 0;
                return MENU_CLOSE;
            default:
                return MENU_NONE;
        }
    } else if (s_page == 1) {
        switch (idx) {
            case 0: // FPS CAP
                if (settings.fpsCap <= 15)      settings.fpsCap = 24;
                else if (settings.fpsCap <= 24) settings.fpsCap = 30;
                else if (settings.fpsCap <= 30) settings.fpsCap = 45;
                else                            settings.fpsCap = 15;
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_DISPLAY;
            case 1: // CPU CLK (80 -> 160 -> 240 MHz)
                if (settings.cpuMhz <= 80)       settings.cpuMhz = 160;
                else if (settings.cpuMhz <= 160) settings.cpuMhz = 240;
                else                             settings.cpuMhz = 80;
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_DISPLAY;
            case 2: // LABEL FORMAT
                settings.labelFormat = static_cast<uint8_t>((settings.labelFormat + 1) % LBL_FORMAT_COUNT);
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_DISPLAY;
            case 3: // TRAILS
                settings.showTrails = !settings.showTrails;
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_DISPLAY;
            case 4: // SMOOTH MOTION
                settings.smoothMotion = !settings.smoothMotion;
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_DISPLAY;
            case 5: // ROTATION
                settings.rotation = (settings.rotation == ROT_LANDSCAPE_LEFT) ? ROT_LANDSCAPE_RIGHT : ROT_LANDSCAPE_LEFT;
                tft.setRotation(settings.rotation);
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_DISPLAY;
            case 6: // AUTO-BRIGHTNESS (LDR)
                settings.autoBrightness = !settings.autoBrightness;
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_DISPLAY;
            case 7: // SCREEN AUTO-SLEEP (OFF -> 5m -> 15m -> 30m)
                if (settings.sleepTimeoutMin == 0)       settings.sleepTimeoutMin = 5;
                else if (settings.sleepTimeoutMin <= 5)  settings.sleepTimeoutMin = 15;
                else if (settings.sleepTimeoutMin <= 15) settings.sleepTimeoutMin = 30;
                else                                     settings.sleepTimeoutMin = 0;
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_DISPLAY;
            case 8: // QUIET HOURS
                settings.quietEnabled = !settings.quietEnabled;
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_DISPLAY;
            case 9: // MORE -> Page 3/3 (OTA & Tools)
                s_page = 2;
                draw(tft, settings, tempMuted);
                return MENU_NONE;
            case 10: // SD LOGGING
                settings.sdLogEnabled = !settings.sdLogEnabled;
                draw(tft, settings, tempMuted);
                return MENU_CHANGED_DISPLAY;
            case 11: // BACK -> Page 1/3
                s_page = 0;
                draw(tft, settings, tempMuted);
                return MENU_NONE;
            default:
                return MENU_NONE;
        }
    } else {
        switch (idx) {
            case 0: // CHECK GITHUB OTA UPDATE (no phone needed!)
                s_page = 0;
                return MENU_CHECK_OTA;
            case 2: // TOUCH CAL
                s_page = 0;
                return MENU_CALIBRATE;
            case 3: // LAUNCH AP PORTAL
                s_page = 0;
                return MENU_LAUNCH_AP;
            case 4: // REBOOT
                s_page = 0;
                return MENU_REBOOT;
            case 5: // RETURN TO RADAR
            case 11:
                s_page = 0;
                return MENU_CLOSE;
            case 9: // BACK -> Page 2/3
                s_page = 1;
                draw(tft, settings, tempMuted);
                return MENU_NONE;
            default:
                return MENU_NONE;
        }
    }
}

} // namespace SettingsMenu
