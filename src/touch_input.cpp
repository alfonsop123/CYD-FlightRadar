#include "touch_input.h"

#include <WiFi.h>
#include <cstdio>
#include <cstring>

#include "i18n.h"
#include "touch_manager.h"

namespace {

void drainTouch(uint32_t ms = 220UL) {
    uint32_t start = millis();
    int16_t tx = 0, ty = 0;
    while ((millis() - start) < ms) {
        TouchManager::pollEvent(tx, ty);
        delay(10);
    }
}

void drawTextHeader(TFT_eSPI& tft, const ThemePalette& pal, uint16_t bg,
                    const char* title, const char* text, size_t maxLen) {
    tft.fillRect(0, 0, SCREEN_W, 56, bg);
    tft.drawFastHLine(0, 56, SCREEN_W, pal.gridOuter);
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(pal.sweepLead, bg);
    tft.drawString(title, 8, 5, 2);

    tft.setTextDatum(TR_DATUM);
    char cnt[16];
    snprintf(cnt, sizeof(cnt), "%u/%u", static_cast<unsigned>(strlen(text)), static_cast<unsigned>(maxLen - 1));
    tft.setTextColor(COL_TEXT_DIM, bg);
    tft.drawString(cnt, SCREEN_W - 8, 9, 1);

    tft.fillRoundRect(6, 26, SCREEN_W - 12, 24, 4, COL_BLACK);
    tft.drawRoundRect(6, 26, SCREEN_W - 12, 24, 4, pal.sweepLead);

    // Show rightmost characters when input is long so user always sees what they type
    const char* disp = text;
    size_t len = strlen(text);
    if (len > 36) disp = text + (len - 36);
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(COL_WHITE, COL_BLACK);
    String withCur = String(disp) + "_";
    tft.drawString(withCur, 12, 38, 2);
}

void drawKey(TFT_eSPI& tft, int16_t x, int16_t y, int16_t w, int16_t h,
             const char* lbl, uint16_t bg, uint16_t border, uint16_t fg, uint8_t font = 2) {
    tft.fillRoundRect(x, y, w, h, 4, bg);
    tft.drawRoundRect(x, y, w, h, 4, border);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(fg, bg);
    tft.drawString(lbl, x + w / 2, y + h / 2, font);
}

const char* const KB_ROWS_UPPER[3] = {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM.-"};
const char* const KB_ROWS_LOWER[3] = {"qwertyuiop", "asdfghjkl", "zxcvbnm,_"};
const char* const KB_ROWS_SYM[3]   = {"1234567890", "@#$%&*+-=/", ":;!?()._'\"\\"};

void drawKeyboardKeys(TFT_eSPI& tft, const ThemePalette& pal, uint16_t keyBg, uint8_t mode) {
    tft.fillRect(0, 57, SCREEN_W, SCREEN_H - 57, COL_BLACK);
    const char* const* rows = (mode == 0) ? KB_ROWS_UPPER : (mode == 1) ? KB_ROWS_LOWER : KB_ROWS_SYM;

    for (int r = 0; r < 3; ++r) {
        size_t len = strlen(rows[r]);
        int16_t kw = (SCREEN_W - 6 - static_cast<int16_t>(len) * 2) / static_cast<int16_t>(len);
        int16_t startX = (SCREEN_W - static_cast<int16_t>(len) * (kw + 2) + 2) / 2;
        int16_t y = 62 + r * 42;
        for (size_t c = 0; c < len; ++c) {
            char ch[2] = {rows[r][c], '\0'};
            drawKey(tft, startX + static_cast<int16_t>(c) * (kw + 2), y, kw, 38, ch, keyBg, pal.gridOuter, COL_WHITE, 2);
        }
    }

    // Bottom action row: [ABC/123] [SPACE] [DEL] [CNCL] [OK]
    int16_t by = 190;
    const char* mLbl = (mode == 0) ? "abc" : (mode == 1) ? "123" : "ABC";
    drawKey(tft, 4,   by, 54, 42, mLbl,    keyBg,       pal.proxRing,  pal.proxRing, 2);
    drawKey(tft, 62,  by, 84, 42, "SPACE", keyBg,       pal.gridOuter, COL_WHITE,    1);
    drawKey(tft, 150, by, 48, 42, "DEL",   0x4000,      COL_ERROR,     COL_WHITE,    1);
    drawKey(tft, 202, by, 54, 42, "CNCL",  keyBg,       COL_BORDER,    COL_TEXT_DIM, 1);
    drawKey(tft, 260, by, 56, 42, "OK",    pal.sweep1,  pal.sweepLead, pal.sweepLead, 2);
}

} // namespace

namespace TouchInput {

void showBusyScreen(TFT_eSPI& tft, const AppSettings& settings,
                    const char* title, const char* subtitle, uint16_t color) {
    const ThemePalette pal = themePaletteFor(settings.theme);
    tft.fillScreen(COL_BLACK);
    tft.drawRoundRect(14, 52, SCREEN_W - 28, 136, 8, pal.gridOuter);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(color, COL_BLACK);
    tft.drawString(title, SCREEN_W / 2, 100, 4);
    tft.setTextColor(COL_WHITE, COL_BLACK);
    if (subtitle) tft.drawString(subtitle, SCREEN_W / 2, 140, 2);
}

bool editText(TFT_eSPI& tft, const AppSettings& settings, const char* title,
              const char* initial, char* outBuf, size_t maxLen) {
    if (!outBuf || maxLen < 2) return false;
    strlcpy(outBuf, initial ? initial : "", maxLen);

    const ThemePalette pal = themePaletteFor(settings.theme);
    uint16_t hdrBg = (settings.theme == THEME_NIGHT) ? 0x2000 : COL_SIDEBAR_BG;
    uint16_t keyBg = (settings.theme == THEME_NIGHT) ? 0x1000 : COL_SIDEBAR_BG;
    uint8_t mode = 0;  // 0=UPPER, 1=lower, 2=123/sym

    tft.fillScreen(COL_BLACK);
    drawTextHeader(tft, pal, hdrBg, title, outBuf, maxLen);
    drawKeyboardKeys(tft, pal, keyBg, mode);
    drainTouch(220UL);

    for (;;) {
        int16_t tx = 0, ty = 0;
        if (TouchManager::pollEvent(tx, ty) == TOUCH_TAP) {
            if (ty >= 60 && ty < 186) {
                int r = (ty - 62) / 42;
                if (r >= 0 && r < 3) {
                    const char* const* rows = (mode == 0) ? KB_ROWS_UPPER : (mode == 1) ? KB_ROWS_LOWER : KB_ROWS_SYM;
                    size_t len = strlen(rows[r]);
                    int16_t kw = (SCREEN_W - 6 - static_cast<int16_t>(len) * 2) / static_cast<int16_t>(len);
                    int16_t startX = (SCREEN_W - static_cast<int16_t>(len) * (kw + 2) + 2) / 2;
                    int c = (tx - startX) / (kw + 2);
                    if (c >= 0 && static_cast<size_t>(c) < len) {
                        size_t curLen = strlen(outBuf);
                        if (curLen + 1 < maxLen) {
                            outBuf[curLen] = rows[r][c];
                            outBuf[curLen + 1] = '\0';
                            drawTextHeader(tft, pal, hdrBg, title, outBuf, maxLen);
                        }
                    }
                }
            } else if (ty >= 188) {
                if (tx < 60) {
                    mode = static_cast<uint8_t>((mode + 1) % 3);
                    drawKeyboardKeys(tft, pal, keyBg, mode);
                } else if (tx < 148) {
                    size_t curLen = strlen(outBuf);
                    if (curLen + 1 < maxLen) {
                        outBuf[curLen] = ' ';
                        outBuf[curLen + 1] = '\0';
                        drawTextHeader(tft, pal, hdrBg, title, outBuf, maxLen);
                    }
                } else if (tx < 200) {
                    size_t curLen = strlen(outBuf);
                    if (curLen > 0) {
                        outBuf[curLen - 1] = '\0';
                        drawTextHeader(tft, pal, hdrBg, title, outBuf, maxLen);
                    }
                } else if (tx < 258) {
                    return false;
                } else {
                    return true;
                }
            }
        }
        delay(8);
    }
}

bool editNumber(TFT_eSPI& tft, const AppSettings& settings, const char* title,
                const char* initial, char* outBuf, size_t maxLen,
                bool allowMinus, bool allowDot) {
    if (!outBuf || maxLen < 2) return false;
    strlcpy(outBuf, initial ? initial : "", maxLen);

    const ThemePalette pal = themePaletteFor(settings.theme);
    uint16_t hdrBg = (settings.theme == THEME_NIGHT) ? 0x2000 : COL_SIDEBAR_BG;
    uint16_t keyBg = (settings.theme == THEME_NIGHT) ? 0x1000 : COL_SIDEBAR_BG;

    const char* labels[4][4] = {
        {"7", "8", "9", "DEL"},
        {"4", "5", "6", "CLR"},
        {"1", "2", "3", allowMinus ? "+/-" : ""},
        {"0", allowDot ? "." : "", "CNCL", "OK"}
    };

    tft.fillScreen(COL_BLACK);
    drawTextHeader(tft, pal, hdrBg, title, outBuf, maxLen);

    int16_t kw = 74, kh = 40, gap = 4, ox = 6, oy = 62;
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            const char* lbl = labels[r][c];
            if (lbl[0] == '\0') continue;
            uint16_t bg = keyBg, bd = pal.gridOuter, fg = COL_WHITE;
            if (strcmp(lbl, "OK") == 0)   { bg = pal.sweep1; bd = pal.sweepLead; fg = pal.sweepLead; }
            else if (strcmp(lbl, "DEL") == 0) { bg = 0x4000; bd = COL_ERROR; }
            else if (strcmp(lbl, "CNCL") == 0) { fg = COL_TEXT_DIM; bd = COL_BORDER; }
            drawKey(tft, ox + c * (kw + gap), oy + r * (kh + gap), kw, kh, lbl, bg, bd, fg, 2);
        }
    }
    drainTouch(220UL);

    for (;;) {
        int16_t tx = 0, ty = 0;
        if (TouchManager::pollEvent(tx, ty) == TOUCH_TAP) {
            int c = (tx - ox) / (kw + gap);
            int r = (ty - oy) / (kh + gap);
            if (r >= 0 && r < 4 && c >= 0 && c < 4) {
                const char* lbl = labels[r][c];
                if (lbl[0] == '\0') continue;
                size_t len = strlen(outBuf);

                if (strcmp(lbl, "OK") == 0) return true;
                if (strcmp(lbl, "CNCL") == 0) return false;
                if (strcmp(lbl, "CLR") == 0) {
                    outBuf[0] = '\0';
                } else if (strcmp(lbl, "DEL") == 0) {
                    if (len > 0) outBuf[len - 1] = '\0';
                } else if (strcmp(lbl, "+/-") == 0 && allowMinus) {
                    if (outBuf[0] == '-') {
                        memmove(outBuf, outBuf + 1, len);
                    } else if (len + 1 < maxLen) {
                        memmove(outBuf + 1, outBuf, len + 1);
                        outBuf[0] = '-';
                    }
                } else if (strcmp(lbl, ".") == 0 && allowDot) {
                    if (strchr(outBuf, '.') == nullptr && len + 1 < maxLen) {
                        outBuf[len] = '.';
                        outBuf[len + 1] = '\0';
                    }
                } else if (strlen(lbl) == 1 && len + 1 < maxLen) {
                    outBuf[len] = lbl[0];
                    outBuf[len + 1] = '\0';
                }
                drawTextHeader(tft, pal, hdrBg, title, outBuf, maxLen);
            }
        }
        delay(8);
    }
}

bool pickWifiNetwork(TFT_eSPI& tft, const AppSettings& settings,
                     char* outSsid, size_t ssidMaxLen) {
    if (!outSsid || ssidMaxLen < 2) return false;
    const ThemePalette pal = themePaletteFor(settings.theme);
    uint16_t rowBg = (settings.theme == THEME_NIGHT) ? 0x1000 : COL_SIDEBAR_BG;

    showBusyScreen(tft, settings, "SCANNING WI-FI", "Finding nearby networks...", pal.sweepLead);
    int n = WiFi.scanNetworks(false, false);
    if (n <= 0) {
        showBusyScreen(tft, settings, "NO NETWORKS", "Check Wi-Fi range & retry", COL_WARN);
        delay(1200);
        return false;
    }

    int count = (n > 5) ? 5 : n;
    char ssids[5][33];
    int32_t rssis[5];
    for (int i = 0; i < count; ++i) {
        strlcpy(ssids[i], WiFi.SSID(i).c_str(), sizeof(ssids[i]));
        rssis[i] = WiFi.RSSI(i);
    }
    WiFi.scanDelete();

    tft.fillScreen(COL_BLACK);
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(pal.sweepLead, COL_BLACK);
    tft.drawString("PICK WI-FI NETWORK", 8, 6, 2);

    for (int i = 0; i < count; ++i) {
        int16_t y = 30 + i * 33;
        tft.fillRoundRect(8, y, SCREEN_W - 16, 29, 5, rowBg);
        tft.drawRoundRect(8, y, SCREEN_W - 16, 29, 5, pal.gridOuter);
        tft.setTextDatum(ML_DATUM);
        tft.setTextColor(COL_WHITE, rowBg);
        tft.drawString(ssids[i], 16, y + 14, 2);
        char rBuf[16];
        snprintf(rBuf, sizeof(rBuf), "%lddBm", static_cast<long>(rssis[i]));
        tft.setTextDatum(MR_DATUM);
        tft.setTextColor(pal.sweepLead, rowBg);
        tft.drawString(rBuf, SCREEN_W - 16, y + 14, 1);
    }

    drawKey(tft, 80, 198, 160, 34, "CANCEL", rowBg, COL_BORDER, COL_TEXT_DIM, 2);
    drainTouch(220UL);

    for (;;) {
        int16_t tx = 0, ty = 0;
        if (TouchManager::pollEvent(tx, ty) == TOUCH_TAP) {
            if (ty >= 196) return false;
            int idx = (ty - 30) / 33;
            if (idx >= 0 && idx < count) {
                strlcpy(outSsid, ssids[idx], ssidMaxLen);
                return true;
            }
        }
        delay(10);
    }
}

bool browseFlights(TFT_eSPI& tft, const RadarSnapshot& snapshot, const AppSettings& settings,
                   char outHex[8], char outCallsign[10]) {
    const ThemePalette pal = themePaletteFor(settings.theme);
    uint16_t rowBg = (settings.theme == THEME_NIGHT) ? 0x1000 : COL_SIDEBAR_BG;
    int page = 0;
    const int perPage = 5;
    int totalPages = (snapshot.count + perPage - 1) / perPage;
    if (totalPages < 1) totalPages = 1;

    auto drawPage = [&]() {
        tft.fillScreen(COL_BLACK);
        tft.setTextDatum(TL_DATUM);
        tft.setTextColor(pal.sweepLead, COL_BLACK);
        char hdr[40];
        snprintf(hdr, sizeof(hdr), "FLIGHTS (%u)  P%d/%d", snapshot.count, page + 1, totalPages);
        tft.drawString(hdr, 8, 6, 2);

        if (snapshot.count == 0) {
            tft.setTextDatum(MC_DATUM);
            tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
            tft.drawString("No aircraft in range", SCREEN_W / 2, 110, 2);
        } else {
            for (int row = 0; row < perPage; ++row) {
                uint16_t idx = static_cast<uint16_t>(page * perPage + row);
                if (idx >= snapshot.count) break;
                const AircraftData& ac = snapshot.aircraft[idx];
                int16_t y = 30 + row * 32;
                uint16_t bd = ac.emergency ? COL_EMERGENCY
                            : ac.watched   ? COL_WATCHED
                            : (ac.dbFlags & DBFLAG_MILITARY) ? COL_MILITARY
                                           : pal.gridOuter;
                tft.fillRoundRect(6, y, SCREEN_W - 12, 28, 4, rowBg);
                tft.drawRoundRect(6, y, SCREEN_W - 12, 28, 4, bd);

                tft.setTextDatum(ML_DATUM);
                tft.setTextColor(ac.emergency ? COL_EMERGENCY : COL_WHITE, rowBg);
                tft.drawString(ac.callsign, 12, y + 14, 2);

                char info[42];
                float dVal = (settings.units == UNIT_KM) ? (ac.distanceNm * NM_TO_KM) : ac.distanceNm;
                const char* u = (settings.units == UNIT_KM) ? "km" : "nm";
                if (ac.onGround) snprintf(info, sizeof(info), "%s %.1f%s GND", ac.type, dVal, u);
                else snprintf(info, sizeof(info), "%s %.1f%s %ldk", ac.type, dVal, u, static_cast<long>((ac.altitudeFt + 500) / 1000));
                tft.setTextDatum(MR_DATUM);
                tft.setTextColor(pal.gridLabel, rowBg);
                tft.drawString(info, SCREEN_W - 12, y + 14, 1);
            }
        }

        drawKey(tft, 6,   196, 86, 36, "< PREV", rowBg, pal.gridOuter, pal.sweepLead, 1);
        drawKey(tft, 117, 196, 86, 36, "CLOSE",  rowBg, COL_BORDER,    COL_WHITE,     1);
        drawKey(tft, 228, 196, 86, 36, "NEXT >", rowBg, pal.gridOuter, pal.sweepLead, 1);
    };

    drawPage();
    drainTouch(220UL);

    for (;;) {
        int16_t tx = 0, ty = 0;
        if (TouchManager::pollEvent(tx, ty) == TOUCH_TAP) {
            if (ty >= 194) {
                if (tx < 100) {
                    if (page > 0) { --page; drawPage(); }
                } else if (tx > 220) {
                    if (page + 1 < totalPages) { ++page; drawPage(); }
                } else {
                    return false;
                }
            } else if (ty >= 30 && ty < 190 && snapshot.count > 0) {
                int row = (ty - 30) / 32;
                uint16_t idx = static_cast<uint16_t>(page * perPage + row);
                if (idx < snapshot.count) {
                    strlcpy(outHex, snapshot.aircraft[idx].hex, 8);
                    strlcpy(outCallsign, snapshot.aircraft[idx].callsign, 10);
                    return true;
                }
            }
        }
        delay(10);
    }
}

} // namespace TouchInput
