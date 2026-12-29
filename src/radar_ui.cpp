#include "radar_ui.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

constexpr float DEG2RAD_F = 0.017453292519943295f;
constexpr float SWEEP_DEG_PER_SEC = 75.0f;  // ~4.8s per full sweep revolution
constexpr uint8_t MAX_CALLSIGN_LABELS = 14;

float displayDistance(float distNm, uint8_t units) {
    return (units == UNIT_KM) ? (distNm * NM_TO_KM) : distNm;
}

float displaySpeed(float speedKt, uint8_t units) {
    return (units == UNIT_KM) ? (speedKt * KT_TO_KMH) : speedKt;
}

const char* distUnitLabel(uint8_t units) {
    return (units == UNIT_KM) ? "KM" : "NM";
}

const char* distUnitLower(uint8_t units) {
    return (units == UNIT_KM) ? "km" : "nm";
}

const char* speedUnitLower(uint8_t units) {
    return (units == UNIT_KM) ? "km/h" : "kt";
}

const char* sourceBadge(uint8_t sourceMode) {
    switch (sourceMode) {
        case SOURCE_ADSB_LOL:   return "LOL";
        case SOURCE_CUSTOM_URL: return "URL";
        case SOURCE_ADSB_FI:
        default:                return "FI";
    }
}

bool hitRect(int16_t px, int16_t py, int16_t rx, int16_t ry, int16_t rw, int16_t rh) {
    return px >= rx && px < (rx + rw) && py >= ry && py < (ry + rh);
}

void drawTriangleArrow(TFT_eSPI& tft, int16_t x, int16_t y, int16_t vrFpm, uint16_t color) {
    if (vrFpm > 200) {
        // Climbing arrow (up)
        tft.fillTriangle(x, y, x - 3, y + 6, x + 3, y + 6, color);
    } else if (vrFpm < -200) {
        // Descending arrow (down)
        tft.fillTriangle(x, y + 6, x - 3, y, x + 3, y, color);
    } else {
        // Level bar
        tft.drawFastHLine(x - 3, y + 3, 7, COL_TEXT_DIM);
    }
}

} // namespace

RadarUI::RadarUI(TFT_eSPI& tft) : _tft(tft), _sprite(&tft) {}

bool RadarUI::begin(const AppSettings& settings) {
    applyDisplaySettings(settings);

    // 8-bit RGB332 depth uses ~48.4 KB contiguous SRAM instead of ~96.8 KB,
    // leaving ample heap headroom for WiFiClientSecure TLS on non-PSRAM ESP32.
    _sprite.setColorDepth(8);
    void* buf = _sprite.createSprite(RADAR_SIZE, RADAR_SIZE);
    _spriteOk = (buf != nullptr);

    if (!_spriteOk) {
        Serial.println("[ui] ERROR: failed to allocate 220x220 8-bit radar sprite!");
    } else {
        Serial.printf("[ui] Radar sprite allocated (%dx%d 8-bit, free heap %uB)\n",
                      RADAR_SIZE, RADAR_SIZE, ESP.getFreeHeap());
    }
    return _spriteOk;
}

void RadarUI::applyDisplaySettings(const AppSettings& settings) {
    _tft.setRotation(settings.rotation);
    _tft.invertDisplay(settings.invertColors);
}

void RadarUI::drawSplash(const char* subtitle) {
    _tft.fillScreen(COL_BLACK);
    _tft.drawCircle(SCREEN_W / 2, SCREEN_H / 2 - 12, 58, COL_GRID_RING);
    _tft.drawCircle(SCREEN_W / 2, SCREEN_H / 2 - 12, 34, COL_GRID_RING);
    _tft.drawLine(SCREEN_W / 2 - 64, SCREEN_H / 2 - 12, SCREEN_W / 2 + 64, SCREEN_H / 2 - 12, COL_GRID_RING);
    _tft.drawLine(SCREEN_W / 2, SCREEN_H / 2 - 76, SCREEN_W / 2, SCREEN_H / 2 + 52, COL_GRID_RING);
    _tft.drawLine(SCREEN_W / 2, SCREEN_H / 2 - 12, SCREEN_W / 2 + 40, SCREEN_H / 2 - 52, COL_SWEEP_LEAD);

    _tft.setTextDatum(MC_DATUM);
    _tft.setTextColor(COL_WHITE, COL_BLACK);
    _tft.drawString(APP_NAME, SCREEN_W / 2, SCREEN_H / 2 - 12, 4);

    _tft.setTextColor(COL_SWEEP_LEAD, COL_BLACK);
    if (subtitle) {
        _tft.drawString(subtitle, SCREEN_W / 2, SCREEN_H - 36, 2);
    }

    char verLine[48];
    snprintf(verLine, sizeof(verLine), "v%s  |  %s", APP_VERSION, CYD_VARIANT_NAME);
    _tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
    _tft.drawString(verLine, SCREEN_W / 2, SCREEN_H - 16, 1);
}

void RadarUI::drawPortalScreen(const char* apSsid, const char* apIp, bool isFirstBoot) {
    _tft.fillScreen(COL_BLACK);
    _tft.drawRoundRect(6, 6, SCREEN_W - 12, SCREEN_H - 12, 8, COL_GRID_OUTER);

    _tft.setTextDatum(TC_DATUM);
    _tft.setTextColor(COL_SWEEP_LEAD, COL_BLACK);
    _tft.drawString(APP_NAME " Setup", SCREEN_W / 2, 20, 4);
    _tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
    _tft.drawString(isFirstBoot ? "Connect phone to configure" : "Portal active",
                    SCREEN_W / 2, 52, 2);
    _tft.setTextColor(COL_ALT_CLIMB, COL_BLACK);
    _tft.drawString(apSsid, SCREEN_W / 2, 92, 2);
    _tft.setTextColor(COL_ALT_CRUISE, COL_BLACK);
    _tft.drawString(apIp, SCREEN_W / 2, 124, 4);
}

void RadarUI::drawStaticFrame(const AppSettings& settings) {
    _tft.fillScreen(COL_BLACK);

    // Subtle radar bezel border around the 220x220 canvas
    _tft.drawRoundRect(RADAR_X - 3, RADAR_Y - 3, RADAR_SIZE + 6, RADAR_SIZE + 6, 4, COL_BORDER);

    // Sidebar background & divider line
    _tft.fillRect(SIDEBAR_X, SIDEBAR_Y, SIDEBAR_W, SIDEBAR_H, COL_SIDEBAR_BG);
    _tft.drawFastVLine(SIDEBAR_X, 0, SCREEN_H, COL_BORDER);

    drawButtons(settings);
    _sidebarDirty = true;
}

void RadarUI::projectToSprite(float bearingDeg, float distanceNm, uint16_t radiusNm,
                              int16_t& x, int16_t& y) const {
    float frac = (radiusNm > 0) ? (distanceNm / static_cast<float>(radiusNm)) : 0.0f;
    if (frac > 1.0f) frac = 1.0f;
    float rPx = frac * static_cast<float>(RADAR_RADIUS_PX);
    float rad = bearingDeg * DEG2RAD_F;
    x = static_cast<int16_t>(RADAR_CX + sinf(rad) * rPx);
    y = static_cast<int16_t>(RADAR_CY - cosf(rad) * rPx);
}

uint16_t RadarUI::altitudeColor(const AircraftData& ac, bool blinkOn) const {
    if (ac.emergency && blinkOn) return COL_EMERGENCY;
    if (ac.onGround)             return COL_ALT_GND;
    if (ac.altitudeFt < 5000)    return COL_ALT_LOW;
    if (ac.altitudeFt < 15000)   return COL_ALT_CLIMB;
    if (ac.altitudeFt < 28000)   return COL_ALT_MID;
    if (ac.altitudeFt < 38000)   return COL_ALT_CRUISE;
    return COL_ALT_HIGH;
}

void RadarUI::drawSweepBeam() {
    // Draw trailing phosphor wedge behind leading sweep edge (clockwise).
    constexpr int TRAIL_STEPS = 20;
    for (int i = TRAIL_STEPS; i >= 1; --i) {
        float ang = (_sweepAngleDeg - static_cast<float>(i) * 1.8f) * DEG2RAD_F;
        int16_t ex = static_cast<int16_t>(RADAR_CX + sinf(ang) * (RADAR_RADIUS_PX - 1));
        int16_t ey = static_cast<int16_t>(RADAR_CY - cosf(ang) * (RADAR_RADIUS_PX - 1));

        uint16_t col = COL_SWEEP_1;
        if (i <= 3)       col = COL_SWEEP_4;
        else if (i <= 7)  col = COL_SWEEP_3;
        else if (i <= 13) col = COL_SWEEP_2;

        _sprite.drawLine(RADAR_CX, RADAR_CY, ex, ey, col);
    }

    float leadRad = _sweepAngleDeg * DEG2RAD_F;
    int16_t lx = static_cast<int16_t>(RADAR_CX + sinf(leadRad) * (RADAR_RADIUS_PX - 1));
    int16_t ly = static_cast<int16_t>(RADAR_CY - cosf(leadRad) * (RADAR_RADIUS_PX - 1));
    _sprite.drawLine(RADAR_CX, RADAR_CY, lx, ly, COL_SWEEP_LEAD);
}

void RadarUI::drawRingsAndCrosshairs(const AppSettings& settings) {
    // Concentric range rings (25%, 50%, 75%, 100%)
    for (int i = 1; i <= 3; ++i) {
        int16_t r = (RADAR_RADIUS_PX * i) / 4;
        _sprite.drawCircle(RADAR_CX, RADAR_CY, r, COL_GRID_RING);
    }
    _sprite.drawCircle(RADAR_CX, RADAR_CY, RADAR_RADIUS_PX, COL_GRID_OUTER);

    // Cardinal crosshairs
    _sprite.drawFastHLine(RADAR_CX - RADAR_RADIUS_PX, RADAR_CY, RADAR_RADIUS_PX * 2, COL_GRID_AXIS);
    _sprite.drawFastVLine(RADAR_CX, RADAR_CY - RADAR_RADIUS_PX, RADAR_RADIUS_PX * 2, COL_GRID_AXIS);

    // Subtle 30-degree compass ticks on outer perimeter
    for (int deg = 0; deg < 360; deg += 30) {
        float rad = static_cast<float>(deg) * DEG2RAD_F;
        int16_t inner = (deg % 90 == 0) ? (RADAR_RADIUS_PX - 6) : (RADAR_RADIUS_PX - 3);
        int16_t x1 = static_cast<int16_t>(RADAR_CX + sinf(rad) * inner);
        int16_t y1 = static_cast<int16_t>(RADAR_CY - cosf(rad) * inner);
        int16_t x2 = static_cast<int16_t>(RADAR_CX + sinf(rad) * RADAR_RADIUS_PX);
        int16_t y2 = static_cast<int16_t>(RADAR_CY - cosf(rad) * RADAR_RADIUS_PX);
        _sprite.drawLine(x1, y1, x2, y2, COL_GRID_OUTER);
    }

    // Cardinal compass labels
    _sprite.setTextColor(COL_GRID_LABEL);
    _sprite.setTextDatum(TC_DATUM);
    _sprite.drawString("N", RADAR_CX, 1, 1);
    _sprite.setTextDatum(BC_DATUM);
    _sprite.drawString("S", RADAR_CX, RADAR_SIZE - 1, 1);
    _sprite.setTextDatum(ML_DATUM);
    _sprite.drawString("W", 1, RADAR_CY, 1);
    _sprite.setTextDatum(MR_DATUM);
    _sprite.drawString("E", RADAR_SIZE - 1, RADAR_CY, 1);

    // Range ring labels (half-radius and full-radius)
    char lbl[12];
    float halfDist = displayDistance(settings.radiusNm * 0.5f, settings.units);
    float fullDist = displayDistance(static_cast<float>(settings.radiusNm), settings.units);

    _sprite.setTextDatum(TL_DATUM);
    _sprite.setTextColor(COL_GRID_LABEL);
    snprintf(lbl, sizeof(lbl), "%.0f", halfDist);
    _sprite.drawString(lbl, RADAR_CX + 3, RADAR_CY - (RADAR_RADIUS_PX / 2) + 2, 1);

    snprintf(lbl, sizeof(lbl), "%.0f%s", fullDist, distUnitLower(settings.units));
    _sprite.drawString(lbl, RADAR_CX + 3, RADAR_CY - RADAR_RADIUS_PX + 8, 1);

    // Home marker at exact center
    _sprite.fillCircle(RADAR_CX, RADAR_CY, 2, COL_SWEEP_LEAD);
}

void RadarUI::drawAircraftMarkers(const RadarSnapshot& snapshot, const AppSettings& settings, bool blinkOn) {
    uint8_t labelsDrawn = 0;

    // Pass 1: Draw all aircraft markers & heading vectors
    for (uint16_t i = 0; i < snapshot.count; ++i) {
        const AircraftData& ac = snapshot.aircraft[i];
        int16_t x = 0, y = 0;
        projectToSprite(ac.bearingDeg, ac.distanceNm, settings.radiusNm, x, y);

        bool isLocked = (_hasLock && strcmp(ac.hex, _lockedHex) == 0);
        uint16_t col = altitudeColor(ac, blinkOn);

        if (ac.emergency && blinkOn) {
            _sprite.drawCircle(x, y, 7, COL_EMERGENCY);
        }

        if (ac.hasHeading && !ac.onGround) {
            float rad = ac.headingDeg * DEG2RAD_F;
            float sinH = sinf(rad);
            float cosH = cosf(rad);

            // Directional chevron pointing along aircraft track
            int16_t tipX = static_cast<int16_t>(x + sinH * 5.0f);
            int16_t tipY = static_cast<int16_t>(y - cosH * 5.0f);
            int16_t lX   = static_cast<int16_t>(x - sinH * 3.0f - cosH * 3.5f);
            int16_t lY   = static_cast<int16_t>(y + cosH * 3.0f - sinH * 3.5f);
            int16_t rX   = static_cast<int16_t>(x - sinH * 3.0f + cosH * 3.5f);
            int16_t rY   = static_cast<int16_t>(y + cosH * 3.0f + sinH * 3.5f);
            _sprite.fillTriangle(tipX, tipY, lX, lY, rX, rY, col);

            // Subtle speed leader tick
            float leadLen = 6.0f + (ac.speedKt / 140.0f);
            if (leadLen > 12.0f) leadLen = 12.0f;
            int16_t vx = static_cast<int16_t>(x + sinH * leadLen);
            int16_t vy = static_cast<int16_t>(y - cosH * leadLen);
            _sprite.drawLine(tipX, tipY, vx, vy, col);
        } else {
            _sprite.fillCircle(x, y, ac.onGround ? 2 : 3, col);
        }

        // Targeting reticle brackets on locked aircraft
        if (isLocked) {
            int16_t s = blinkOn ? 8 : 7;
            _sprite.drawFastHLine(x - s, y - s, 4, COL_LOCKED);
            _sprite.drawFastVLine(x - s, y - s, 4, COL_LOCKED);
            _sprite.drawFastHLine(x + s - 3, y - s, 4, COL_LOCKED);
            _sprite.drawFastVLine(x + s, y - s, 4, COL_LOCKED);
            _sprite.drawFastHLine(x - s, y + s, 4, COL_LOCKED);
            _sprite.drawFastVLine(x - s, y + s - 3, 4, COL_LOCKED);
            _sprite.drawFastHLine(x + s - 3, y + s, 4, COL_LOCKED);
            _sprite.drawFastVLine(x + s, y + s - 3, 4, COL_LOCKED);
        }
    }

    // Pass 2: Callsign labels (locked aircraft first, then closest targets)
    _sprite.setTextDatum(TL_DATUM);
    if (_hasLock) {
        for (uint16_t i = 0; i < snapshot.count; ++i) {
            const AircraftData& ac = snapshot.aircraft[i];
            if (strcmp(ac.hex, _lockedHex) != 0) continue;

            int16_t x = 0, y = 0;
            projectToSprite(ac.bearingDeg, ac.distanceNm, settings.radiusNm, x, y);
            int16_t lx = x + 9;
            int16_t ly = y - 4;
            if (lx > RADAR_SIZE - 46) lx = x - 48;
            if (lx < 4) lx = 4;
            if (ly < 10) ly = 10;
            if (ly > RADAR_SIZE - 16) ly = RADAR_SIZE - 16;

            _sprite.setTextColor(COL_LOCKED, COL_BLACK);
            _sprite.drawString(ac.callsign, lx, ly, 1);
            ++labelsDrawn;
            break;
        }
    }

    for (uint16_t i = 0; i < snapshot.count && labelsDrawn < MAX_CALLSIGN_LABELS; ++i) {
        const AircraftData& ac = snapshot.aircraft[i];
        if (_hasLock && strcmp(ac.hex, _lockedHex) == 0) continue;

        int16_t x = 0, y = 0;
        projectToSprite(ac.bearingDeg, ac.distanceNm, settings.radiusNm, x, y);
        int16_t lx = x + 6;
        int16_t ly = y - 4;
        if (lx > RADAR_SIZE - 44) lx = x - 44;
        if (lx < 4) lx = 4;
        if (ly < 10) ly = 10;
        if (ly > RADAR_SIZE - 16) ly = RADAR_SIZE - 16;

        _sprite.setTextColor(altitudeColor(ac, blinkOn));
        _sprite.drawString(ac.callsign, lx, ly, 1);
        ++labelsDrawn;
    }
}

void RadarUI::drawRadarOverlayMessage(const char* line1, const char* line2, uint16_t color) {
    _sprite.fillRoundRect(24, RADAR_CY - 24, RADAR_SIZE - 48, 48, 6, COL_BLACK);
    _sprite.drawRoundRect(24, RADAR_CY - 24, RADAR_SIZE - 48, 48, 6, color);
    _sprite.setTextDatum(MC_DATUM);
    _sprite.setTextColor(color);
    _sprite.drawString(line1, RADAR_CX, RADAR_CY - 9, 2);
    _sprite.setTextColor(COL_WHITE);
    _sprite.drawString(line2, RADAR_CX, RADAR_CY + 11, 1);
}

void RadarUI::drawRadarFrame(const RadarSnapshot& snapshot, const AppSettings& settings, uint32_t nowMs) {
    if (!_spriteOk) return;

    bool blinkOn = ((nowMs / 350UL) % 2UL) == 0UL;

    _sprite.fillSprite(COL_BLACK);
    drawSweepBeam();
    drawRingsAndCrosshairs(settings);
    drawAircraftMarkers(snapshot, settings, blinkOn);

    if (snapshot.status == NET_NO_LOCATION) {
        drawRadarOverlayMessage("SET HOME COORDS", "Tap CFG -> Enter Lat/Lon", COL_WARN);
    } else if (snapshot.status == NET_WIFI_ERROR) {
        drawRadarOverlayMessage("WIFI OFFLINE", "Tap CFG to reconnect", COL_ERROR);
    } else if (snapshot.status == NET_RATE_LIMITED) {
        drawRadarOverlayMessage("RATE LIMITED", "HTTP 429 - Backing off", COL_WARN);
    }

    _sprite.pushSprite(RADAR_X, RADAR_Y);
}

void RadarUI::drawGearIcon(int16_t cx, int16_t cy, uint16_t color, uint16_t bg) {
    for (int deg = 0; deg < 360; deg += 45) {
        float rad = static_cast<float>(deg) * DEG2RAD_F;
        int16_t tx = static_cast<int16_t>(cx + cosf(rad) * 6.0f);
        int16_t ty = static_cast<int16_t>(cy + sinf(rad) * 6.0f);
        _tft.fillRect(tx - 1, ty - 1, 3, 3, color);
    }
    _tft.fillCircle(cx, cy, 5, color);
    _tft.fillCircle(cx, cy, 2, bg);
}

void RadarUI::drawButtons(const AppSettings& settings, bool highlightRange, bool highlightCfg) {
    // Range cycle button
    uint16_t rBg = highlightRange ? COL_SWEEP_3 : COL_BTN_BG;
    _tft.fillRoundRect(BTN_RANGE_X, BTN_RANGE_Y, BTN_RANGE_W, BTN_RANGE_H, 4, rBg);
    _tft.drawRoundRect(BTN_RANGE_X, BTN_RANGE_Y, BTN_RANGE_W, BTN_RANGE_H, 4, COL_GRID_OUTER);

    char rLabel[16];
    float rVal = displayDistance(static_cast<float>(settings.radiusNm), settings.units);
    snprintf(rLabel, sizeof(rLabel), "%.0f %s", rVal, distUnitLabel(settings.units));
    _tft.setTextDatum(MC_DATUM);
    _tft.setTextColor(COL_SWEEP_LEAD, rBg);
    _tft.drawString(rLabel, BTN_RANGE_X + BTN_RANGE_W / 2, BTN_RANGE_Y + BTN_RANGE_H / 2 + 1, 2);

    // Gear / Config Portal button
    uint16_t cBg = highlightCfg ? COL_BORDER : COL_BTN_CFG_BG;
    _tft.fillRoundRect(BTN_CFG_X, BTN_CFG_Y, BTN_CFG_W, BTN_CFG_H, 4, cBg);
    _tft.drawRoundRect(BTN_CFG_X, BTN_CFG_Y, BTN_CFG_W, BTN_CFG_H, 4, COL_BORDER);
    drawGearIcon(BTN_CFG_X + 16, BTN_CFG_Y + BTN_CFG_H / 2, COL_WHITE, cBg);
    _tft.setTextDatum(ML_DATUM);
    _tft.setTextColor(COL_WHITE, cBg);
    _tft.drawString("CFG", BTN_CFG_X + 28, BTN_CFG_Y + BTN_CFG_H / 2 + 1, 2);
}

void RadarUI::drawSidebar(const RadarSnapshot& snapshot, const AppSettings& settings, uint32_t nowMs) {
    // Clear dynamic region of sidebar above buttons
    _tft.fillRect(SIDEBAR_X + 1, 0, SIDEBAR_W - 1, BTN_RANGE_Y - 3, COL_SIDEBAR_BG);

    // Top Header
    _tft.setTextDatum(TL_DATUM);
    _tft.setTextColor(COL_SWEEP_LEAD, COL_SIDEBAR_BG);
    _tft.drawString("RADAR", SIDEBAR_X + 5, 6, 1);

    uint16_t dotCol = COL_TEXT_DIM;
    switch (snapshot.status) {
        case NET_OK:           dotCol = COL_SWEEP_LEAD; break;
        case NET_CONNECTING:
        case NET_NO_LOCATION:
        case NET_RATE_LIMITED: dotCol = COL_WARN;       break;
        case NET_WIFI_ERROR:
        case NET_HTTP_ERROR:
        case NET_JSON_ERROR:   dotCol = COL_ERROR;      break;
        default:               dotCol = COL_TEXT_DIM;   break;
    }
    _tft.fillCircle(SCREEN_W - 10, 9, 4, dotCol);

    // Aircraft count line
    char countBuf[24];
    if (snapshot.totalInRange > snapshot.count) {
        snprintf(countBuf, sizeof(countBuf), "%u/%u AC", snapshot.count, snapshot.totalInRange);
    } else {
        snprintf(countBuf, sizeof(countBuf), "%u AC  %s", snapshot.count, sourceBadge(settings.sourceMode));
    }
    _tft.setTextColor(COL_WHITE, COL_SIDEBAR_BG);
    _tft.drawString(countBuf, SIDEBAR_X + 5, 19, 1);
    _tft.drawFastHLine(SIDEBAR_X + 4, 31, SIDEBAR_W - 8, COL_BORDER);

    // Find locked aircraft if active
    const AircraftData* locked = nullptr;
    if (_hasLock) {
        for (uint16_t i = 0; i < snapshot.count; ++i) {
            if (strcmp(snapshot.aircraft[i].hex, _lockedHex) == 0) {
                locked = &snapshot.aircraft[i];
                break;
            }
        }
    }

    int16_t sx = SIDEBAR_X + 5;
    if (locked != nullptr) {
        // Callsign header
        _tft.setTextColor(locked->emergency ? COL_EMERGENCY : COL_LOCKED, COL_SIDEBAR_BG);
        _tft.drawString(locked->callsign, sx, 36, 2);

        // Type + ICAO hex (or emergency squawk)
        char meta[24];
        if (locked->emergency) {
            snprintf(meta, sizeof(meta), "SQK %s!", locked->squawk[0] ? locked->squawk : "EMG");
            _tft.setTextColor(COL_EMERGENCY, COL_SIDEBAR_BG);
        } else if (locked->type[0] != '\0') {
            snprintf(meta, sizeof(meta), "%s %s", locked->type, locked->hex);
            _tft.setTextColor(COL_TEXT_DIM, COL_SIDEBAR_BG);
        } else {
            snprintf(meta, sizeof(meta), "HEX %s", locked->hex);
            _tft.setTextColor(COL_TEXT_DIM, COL_SIDEBAR_BG);
        }
        _tft.drawString(meta, sx, 55, 1);

        _tft.drawFastHLine(SIDEBAR_X + 4, 67, SIDEBAR_W - 8, COL_BORDER);

        char val[24];
        // Distance
        _tft.setTextColor(COL_TEXT_DIM, COL_SIDEBAR_BG);
        _tft.drawString("DIST", sx, 72, 1);
        snprintf(val, sizeof(val), "%.1f %s",
                 displayDistance(locked->distanceNm, settings.units),
                 distUnitLower(settings.units));
        _tft.setTextColor(COL_WHITE, COL_SIDEBAR_BG);
        _tft.drawString(val, sx, 82, 1);

        // Altitude + vertical trend arrow
        _tft.setTextColor(COL_TEXT_DIM, COL_SIDEBAR_BG);
        _tft.drawString("ALT", sx, 97, 1);
        if (locked->onGround) {
            strlcpy(val, "GROUND", sizeof(val));
        } else {
            snprintf(val, sizeof(val), "%ld ft", static_cast<long>(locked->altitudeFt));
        }
        uint16_t altCol = altitudeColor(*locked, false);
        _tft.setTextColor(altCol, COL_SIDEBAR_BG);
        _tft.drawString(val, sx, 107, 1);
        if (!locked->onGround) {
            drawTriangleArrow(_tft, SCREEN_W - 10, 107, locked->vertRateFpm, altCol);
        }

        // Speed
        _tft.setTextColor(COL_TEXT_DIM, COL_SIDEBAR_BG);
        _tft.drawString("SPD", sx, 122, 1);
        snprintf(val, sizeof(val), "%.0f %s",
                 displaySpeed(locked->speedKt, settings.units),
                 speedUnitLower(settings.units));
        _tft.setTextColor(COL_WHITE, COL_SIDEBAR_BG);
        _tft.drawString(val, sx, 132, 1);

        // Heading
        _tft.setTextColor(COL_TEXT_DIM, COL_SIDEBAR_BG);
        _tft.drawString("HDG", sx, 147, 1);
        if (locked->hasHeading) {
            snprintf(val, sizeof(val), "%03.0f deg", locked->headingDeg);
        } else {
            strlcpy(val, "---", sizeof(val));
        }
        _tft.setTextColor(COL_WHITE, COL_SIDEBAR_BG);
        _tft.drawString(val, sx, 157, 1);
    } else {
        // Summary view when no aircraft is locked
        const char* statusText = "IDLE";
        uint16_t statusCol = COL_TEXT_DIM;
        switch (snapshot.status) {
            case NET_OK:           statusText = "LIVE";     statusCol = COL_SWEEP_LEAD; break;
            case NET_CONNECTING:   statusText = "SYNC...";  statusCol = COL_WARN;       break;
            case NET_NO_LOCATION:  statusText = "NO LOC";   statusCol = COL_WARN;       break;
            case NET_WIFI_ERROR:   statusText = "NO WIFI";  statusCol = COL_ERROR;      break;
            case NET_HTTP_ERROR:   statusText = "HTTP ERR"; statusCol = COL_ERROR;      break;
            case NET_JSON_ERROR:   statusText = "JSON ERR"; statusCol = COL_ERROR;      break;
            case NET_RATE_LIMITED: statusText = "HTTP 429"; statusCol = COL_WARN;       break;
            default:               break;
        }
        _tft.setTextColor(statusCol, COL_SIDEBAR_BG);
        _tft.drawString(statusText, sx, 38, 2);

        char ageBuf[24];
        if (snapshot.lastUpdateMs > 0) {
            uint32_t ageSec = (nowMs - snapshot.lastUpdateMs) / 1000UL;
            snprintf(ageBuf, sizeof(ageBuf), "UPD %lus ago", static_cast<unsigned long>(ageSec));
        } else {
            strlcpy(ageBuf, "WAITING...", sizeof(ageBuf));
        }
        _tft.setTextColor(COL_TEXT_DIM, COL_SIDEBAR_BG);
        _tft.drawString(ageBuf, sx, 59, 1);

        // Closest aircraft preview (array is sorted ascending by distance)
        if (snapshot.count > 0) {
            const AircraftData& nearest = snapshot.aircraft[0];
            _tft.drawFastHLine(SIDEBAR_X + 4, 72, SIDEBAR_W - 8, COL_BORDER);
            _tft.setTextColor(COL_TEXT_DIM, COL_SIDEBAR_BG);
            _tft.drawString("NEAREST", sx, 78, 1);
            _tft.setTextColor(altitudeColor(nearest, false), COL_SIDEBAR_BG);
            _tft.drawString(nearest.callsign, sx, 90, 1);

            char nDist[24];
            snprintf(nDist, sizeof(nDist), "%.1f %s",
                     displayDistance(nearest.distanceNm, settings.units),
                     distUnitLower(settings.units));
            _tft.setTextColor(COL_WHITE, COL_SIDEBAR_BG);
            _tft.drawString(nDist, sx, 102, 1);
        }

        // Altitude color legend (tiny, clean)
        _tft.drawFastHLine(SIDEBAR_X + 4, 118, SIDEBAR_W - 8, COL_BORDER);
        _tft.fillCircle(sx + 3, 127, 2, COL_ALT_LOW);
        _tft.setTextColor(COL_TEXT_DIM, COL_SIDEBAR_BG);
        _tft.drawString("<5k", sx + 9, 124, 1);
        _tft.fillCircle(sx + 40, 127, 2, COL_ALT_CLIMB);
        _tft.drawString("<15k", sx + 46, 124, 1);

        _tft.fillCircle(sx + 3, 138, 2, COL_ALT_MID);
        _tft.drawString("<28k", sx + 9, 135, 1);
        _tft.fillCircle(sx + 40, 138, 2, COL_ALT_CRUISE);
        _tft.drawString("<38k", sx + 46, 135, 1);

        _tft.fillCircle(sx + 3, 149, 2, COL_ALT_HIGH);
        _tft.drawString("38k+", sx + 9, 146, 1);

        _tft.setTextColor(COL_GRID_LABEL, COL_SIDEBAR_BG);
        _tft.drawString("TAP AC DOT", sx, 162, 1);
    }

    _lastCount       = snapshot.count;
    _lastRadiusNm    = settings.radiusNm;
    _lastUnits       = settings.units;
    _lastStatus      = snapshot.status;
    _lastUpdateStamp = snapshot.lastUpdateMs;
    strlcpy(_lastLockedHex, _lockedHex, sizeof(_lastLockedHex));
    _lastSidebarMs   = nowMs;
    _sidebarDirty    = false;
}

void RadarUI::render(const RadarSnapshot& snapshot, const AppSettings& settings, uint32_t nowMs) {
    if (_lastFrameMs == 0) _lastFrameMs = nowMs;
    float dtSec = static_cast<float>(nowMs - _lastFrameMs) * 0.001f;
    if (dtSec > 0.25f) dtSec = 0.25f;
    _lastFrameMs = nowMs;

    _sweepAngleDeg += SWEEP_DEG_PER_SEC * dtSec;
    if (_sweepAngleDeg >= 360.0f) {
        _sweepAngleDeg -= 360.0f;
    }

    // Release lock automatically if the locked aircraft leaves range.
    if (_hasLock) {
        bool stillPresent = false;
        for (uint16_t i = 0; i < snapshot.count; ++i) {
            if (strcmp(snapshot.aircraft[i].hex, _lockedHex) == 0) {
                stillPresent = true;
                break;
            }
        }
        if (!stillPresent && snapshot.status == NET_OK) {
            clearSelection();
        }
    }

    drawRadarFrame(snapshot, settings, nowMs);

    bool needSidebar = _sidebarDirty ||
                       _lastCount != snapshot.count ||
                       _lastRadiusNm != settings.radiusNm ||
                       _lastUnits != settings.units ||
                       _lastStatus != snapshot.status ||
                       _lastUpdateStamp != snapshot.lastUpdateMs ||
                       strcmp(_lastLockedHex, _lockedHex) != 0 ||
                       (nowMs - _lastSidebarMs >= 1000UL);

    if (needSidebar) {
        drawSidebar(snapshot, settings, nowMs);
        drawButtons(settings);
    }
}

UiAction RadarUI::handleTap(int16_t sx, int16_t sy, const RadarSnapshot& snapshot,
                            const AppSettings& settings) {
    // 1. Check Range cycle button
    if (hitRect(sx, sy, BTN_RANGE_X - 2, BTN_RANGE_Y - 2, BTN_RANGE_W + 4, BTN_RANGE_H + 4)) {
        drawButtons(settings, true, false);
        _sidebarDirty = true;
        return UI_ACTION_CYCLE_RADIUS;
    }

    // 2. Check Gear / Config button
    if (hitRect(sx, sy, BTN_CFG_X - 2, BTN_CFG_Y - 2, BTN_CFG_W + 4, BTN_CFG_H + 4)) {
        drawButtons(settings, false, true);
        _sidebarDirty = true;
        return UI_ACTION_OPEN_CONFIG;
    }

    // 3. Check tap inside radar area -> lock closest aircraft within tap tolerance
    if (hitRect(sx, sy, RADAR_X, RADAR_Y, RADAR_SIZE, RADAR_SIZE)) {
        int16_t localX = sx - RADAR_X;
        int16_t localY = sy - RADAR_Y;

        int32_t bestDistSq = AIRCRAFT_TAP_RADIUS * AIRCRAFT_TAP_RADIUS;
        int bestIdx = -1;

        for (uint16_t i = 0; i < snapshot.count; ++i) {
            int16_t ax = 0, ay = 0;
            projectToSprite(snapshot.aircraft[i].bearingDeg,
                            snapshot.aircraft[i].distanceNm,
                            settings.radiusNm, ax, ay);
            int32_t dx = localX - ax;
            int32_t dy = localY - ay;
            int32_t dSq = dx * dx + dy * dy;
            if (dSq <= bestDistSq) {
                bestDistSq = dSq;
                bestIdx = static_cast<int>(i);
            }
        }

        if (bestIdx >= 0) {
            strlcpy(_lockedHex, snapshot.aircraft[bestIdx].hex, sizeof(_lockedHex));
            _hasLock = true;
            _sidebarDirty = true;
            return UI_ACTION_TARGET_SELECTED;
        }

        if (_hasLock) {
            clearSelection();
            return UI_ACTION_TARGET_CLEARED;
        }
    }

    // 4. Tapping the sidebar info card clears any active selection
    if (_hasLock && hitRect(sx, sy, SIDEBAR_X, 32, SIDEBAR_W, BTN_RANGE_Y - 36)) {
        clearSelection();
        return UI_ACTION_TARGET_CLEARED;
    }

    return UI_ACTION_NONE;
}

void RadarUI::clearSelection() {
    _hasLock = false;
    _lockedHex[0] = '\0';
    _sidebarDirty = true;
}
