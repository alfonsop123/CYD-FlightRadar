#include "touch_manager.h"

#include <cmath>
#include <cstdlib>

#include "i18n.h"

namespace {

// ---------------------------------------------------------------------------
// Zero-Conflict Software SPI Driver for XPT2046 (CLK=25, MOSI=32, MISO=39, CS=33)
// Keeps hardware HSPI dedicated to TFT and hardware VSPI dedicated to microSD!
// Command bytes and rotation mapping match Paul Stoffregen's XPT2046_Touchscreen.
// ---------------------------------------------------------------------------
int16_t  s_minX        = TS_MINX;
int16_t  s_maxX        = TS_MAXX;
int16_t  s_minY        = TS_MINY;
int16_t  s_maxY        = TS_MAXY;
uint8_t  s_rotation    = ROT_LANDSCAPE_RIGHT;
bool     s_invertX     = false;
bool     s_invertY     = false;

bool     s_isDown      = false;
bool     s_longFired   = false;
uint32_t s_downMs      = 0;
uint32_t s_lastEventMs = 0;
uint32_t s_lastPollMs  = 0;
int16_t  s_downX       = 0;
int16_t  s_downY       = 0;

constexpr uint32_t POLL_INTERVAL_MS = 18;
constexpr uint32_t DEBOUNCE_MS      = 150;
constexpr uint32_t LONG_PRESS_MS    = 600;

inline uint16_t spiTransfer12(uint8_t cmd) {
    // Shift out 8-bit command MSB-first (SPI Mode 0: set MOSI while CLK low, latch on rising edge)
    for (int i = 7; i >= 0; --i) {
        digitalWrite(XPT2046_MOSI, (cmd >> i) & 1);
        delayMicroseconds(2);
        digitalWrite(XPT2046_CLK, HIGH);
        delayMicroseconds(2);
        digitalWrite(XPT2046_CLK, LOW);
    }
    digitalWrite(XPT2046_MOSI, LOW);

    // Clock in 16 bits (1 busy bit + 12 data bits + 3 trailing zeros)
    uint16_t val = 0;
    for (int i = 0; i < 16; ++i) {
        delayMicroseconds(1);
        digitalWrite(XPT2046_CLK, HIGH);
        delayMicroseconds(2);
        val = (val << 1) | (digitalRead(XPT2046_MISO) & 1);
        digitalWrite(XPT2046_CLK, LOW);
    }
    return (val >> 3) & 0x0FFF;
}

bool readRawSample(int16_t& outX, int16_t& outY, int16_t& outZ) {
    digitalWrite(XPT2046_CS, LOW);
    delayMicroseconds(2);

    int16_t z1 = static_cast<int16_t>(spiTransfer12(0xB1));
    int16_t z2 = static_cast<int16_t>(spiTransfer12(0xC1));
    int16_t z  = z1 + 4095 - z2;
    if (z < 0) z = 0;

    int16_t x = 0, y = 0;
    if (z >= TS_MIN_PRESSURE) {
        // XPT2046 standard command mapping matching XPT2046_Touchscreen:
        //   0x91 -> X-axis differential (12-bit)
        //   0xD1 -> Y-axis differential (12-bit)
        //   0x90 -> dummy read with power-down (PD=00)
        x = static_cast<int16_t>(spiTransfer12(0x91));
        y = static_cast<int16_t>(spiTransfer12(0xD1));
        spiTransfer12(0x90);
    } else {
        spiTransfer12(0x90);
    }

    digitalWrite(XPT2046_CS, HIGH);

    // Exact rotation normalization matching XPT2046_Touchscreen.cpp
    switch (s_rotation) {
        case 0:
            outX = 4095 - y;
            outY = x;
            break;
        case 1:  // Landscape (USB on right — standard CYD)
            outX = x;
            outY = y;
            break;
        case 2:
            outX = y;
            outY = 4095 - x;
            break;
        case 3:  // Landscape flipped (USB on left)
        default:
            outX = 4095 - x;
            outY = 4095 - y;
            break;
    }
    outZ = z;
    return z >= TS_MIN_PRESSURE;
}

int16_t median3(int16_t a, int16_t b, int16_t c) {
    if (a > b) { int16_t t = a; a = b; b = t; }
    if (b > c) { int16_t t = b; b = c; c = t; }
    if (a > b) { int16_t t = a; a = b; b = t; }
    return b;
}

void mapRaw(int16_t rawX, int16_t rawY, int16_t& outX, int16_t& outY) {
    int32_t mx = map(rawX, s_minX, s_maxX, 0, SCREEN_W - 1);
    int32_t my = map(rawY, s_minY, s_maxY, 0, SCREEN_H - 1);
    mx = constrain(mx, 0, SCREEN_W - 1);
    my = constrain(my, 0, SCREEN_H - 1);
    if (s_invertX) mx = (SCREEN_W - 1) - mx;
    if (s_invertY) my = (SCREEN_H - 1) - my;
    outX = static_cast<int16_t>(mx);
    outY = static_cast<int16_t>(my);
}

void drawCrosshair(TFT_eSPI& tft, int16_t cx, int16_t cy, uint16_t color) {
    tft.drawFastHLine(cx - 12, cy, 25, color);
    tft.drawFastVLine(cx, cy - 12, 25, color);
    tft.drawCircle(cx, cy, 6, color);
    tft.fillCircle(cx, cy, 2, color);
}

bool waitForRawTap(int16_t& outX, int16_t& outY, uint32_t timeoutMs) {
    uint32_t startMs = millis();
    int16_t x = 0, y = 0, z = 0;

    while (readRawSample(x, y, z) && (millis() - startMs) < 3000UL) {
        delay(20);
    }
    delay(120);

    while ((millis() - startMs) < timeoutMs) {
        if (readRawSample(x, y, z)) {
            int16_t x1 = x, y1 = y;
            delay(20);
            int16_t x2 = x1, y2 = y1, z2 = 0;
            readRawSample(x2, y2, z2);
            delay(20);
            int16_t x3 = x2, y3 = y2, z3 = 0;
            readRawSample(x3, y3, z3);

            outX = median3(x1, x2, x3);
            outY = median3(y1, y2, y3);

            uint32_t relStart = millis();
            while (readRawSample(x, y, z) && (millis() - relStart) < 2000UL) {
                delay(15);
            }
            return true;
        }
        delay(15);
    }
    return false;
}

} // namespace

namespace TouchManager {

void begin(const AppSettings& settings) {
    s_minX     = settings.tsMinX;
    s_maxX     = settings.tsMaxX;
    s_minY     = settings.tsMinY;
    s_maxY     = settings.tsMaxY;
    s_rotation = settings.rotation;
    s_invertX  = settings.invertTouchX;
    s_invertY  = settings.invertTouchY;

    pinMode(XPT2046_CS, OUTPUT);
    pinMode(XPT2046_CLK, OUTPUT);
    pinMode(XPT2046_MOSI, OUTPUT);
    pinMode(XPT2046_MISO, INPUT);
    pinMode(XPT2046_IRQ, INPUT);
    digitalWrite(XPT2046_CS, HIGH);
    digitalWrite(XPT2046_CLK, LOW);
    digitalWrite(XPT2046_MOSI, LOW);
}

void setRotation(uint8_t rotation) {
    s_rotation = rotation;
}

void setInversion(bool invertX, bool invertY) {
    s_invertX = invertX;
    s_invertY = invertY;
}

void setCalibration(int16_t minX, int16_t maxX, int16_t minY, int16_t maxY) {
    if (abs(maxX - minX) >= 800 && abs(maxY - minY) >= 800) {
        s_minX = minX;
        s_maxX = maxX;
        s_minY = minY;
        s_maxY = maxY;
    }
}

bool runCalibrationWizard(TFT_eSPI& tft, AppSettings& settings) {
    const LangStrings& L = i18n(settings.language);
    constexpr int16_t MARGIN = 20;

    tft.fillScreen(COL_BLACK);
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(COL_SWEEP_LEAD, COL_BLACK);
    tft.drawString(L.calTitle, SCREEN_W / 2, SCREEN_H / 2 - 14, 2);
    tft.setTextColor(COL_WHITE, COL_BLACK);
    tft.drawString(L.calTapCross, SCREEN_W / 2, SCREEN_H / 2 + 12, 2);

    int16_t rx1 = 0, ry1 = 0;
    drawCrosshair(tft, MARGIN, MARGIN, COL_ALT_CLIMB);
    if (!waitForRawTap(rx1, ry1, 15000UL)) {
        tft.setTextColor(COL_WARN, COL_BLACK);
        tft.drawString(L.calTimeout, SCREEN_W / 2, SCREEN_H / 2 + 40, 2);
        delay(900);
        return false;
    }
    drawCrosshair(tft, MARGIN, MARGIN, COL_SWEEP_LEAD);

    int16_t rx2 = 0, ry2 = 0;
    drawCrosshair(tft, SCREEN_W - 1 - MARGIN, SCREEN_H - 1 - MARGIN, COL_ALT_CLIMB);
    if (!waitForRawTap(rx2, ry2, 15000UL)) {
        tft.setTextColor(COL_WARN, COL_BLACK);
        tft.drawString(L.calTimeout, SCREEN_W / 2, SCREEN_H / 2 + 40, 2);
        delay(900);
        return false;
    }
    drawCrosshair(tft, SCREEN_W - 1 - MARGIN, SCREEN_H - 1 - MARGIN, COL_SWEEP_LEAD);

    float spanX = static_cast<float>(rx2 - rx1);
    float spanY = static_cast<float>(ry2 - ry1);
    if (fabsf(spanX) < 800.0f || fabsf(spanY) < 800.0f) {
        tft.setTextColor(COL_ERROR, COL_BLACK);
        tft.drawString(L.calFailed, SCREEN_W / 2, SCREEN_H / 2 + 40, 2);
        delay(1200);
        return false;
    }

    float pxSpanX = static_cast<float>((SCREEN_W - 1) - 2 * MARGIN);
    float pxSpanY = static_cast<float>((SCREEN_H - 1) - 2 * MARGIN);
    float fullMinX = rx1 - spanX * (static_cast<float>(MARGIN) / pxSpanX);
    float fullMaxX = rx2 + spanX * (static_cast<float>(MARGIN) / pxSpanX);
    float fullMinY = ry1 - spanY * (static_cast<float>(MARGIN) / pxSpanY);
    float fullMaxY = ry2 + spanY * (static_cast<float>(MARGIN) / pxSpanY);

    settings.tsMinX       = static_cast<int16_t>(constrain(static_cast<int>(fullMinX), 0, 4095));
    settings.tsMaxX       = static_cast<int16_t>(constrain(static_cast<int>(fullMaxX), 0, 4095));
    settings.tsMinY       = static_cast<int16_t>(constrain(static_cast<int>(fullMinY), 0, 4095));
    settings.tsMaxY       = static_cast<int16_t>(constrain(static_cast<int>(fullMaxY), 0, 4095));
    settings.invertTouchX = false;
    settings.invertTouchY = false;

    setCalibration(settings.tsMinX, settings.tsMaxX, settings.tsMinY, settings.tsMaxY);
    setInversion(false, false);

    tft.fillRect(20, SCREEN_H / 2 + 28, SCREEN_W - 40, 26, COL_BLACK);
    tft.setTextColor(COL_SWEEP_LEAD, COL_BLACK);
    tft.drawString(L.calDone, SCREEN_W / 2, SCREEN_H / 2 + 40, 2);
    Serial.printf("[touch] Calibrated: X[%d..%d] Y[%d..%d]\n",
                  settings.tsMinX, settings.tsMaxX, settings.tsMinY, settings.tsMaxY);
    delay(800);
    return true;
}

TouchEvent pollEvent(int16_t& screenX, int16_t& screenY) {
    uint32_t nowMs = millis();
    if ((nowMs - s_lastPollMs) < POLL_INTERVAL_MS) {
        return TOUCH_NONE;
    }
    s_lastPollMs = nowMs;

    int16_t x1 = 0, y1 = 0, z1 = 0;
    bool pressed = readRawSample(x1, y1, z1);

    if (pressed) {
        if (!s_isDown) {
            int16_t x2 = x1, y2 = y1, z2 = 0;
            int16_t x3 = x1, y3 = y1, z3 = 0;
            readRawSample(x2, y2, z2);
            readRawSample(x3, y3, z3);
            int16_t rx = median3(x1, x2, x3);
            int16_t ry = median3(y1, y2, y3);
            mapRaw(rx, ry, s_downX, s_downY);
            Serial.printf("[touch] raw=(%d,%d,z=%d) rot=%u -> (%d,%d)\n",
                          rx, ry, z1, s_rotation, s_downX, s_downY);
            s_isDown    = true;
            s_longFired = false;
            s_downMs    = nowMs;
            return TOUCH_NONE;
        }

        if (!s_longFired && (nowMs - s_downMs) >= LONG_PRESS_MS) {
            s_longFired   = true;
            s_lastEventMs = nowMs;
            screenX = s_downX;
            screenY = s_downY;
            return TOUCH_LONG_PRESS;
        }
        return TOUCH_NONE;
    }

    if (s_isDown) {
        bool emitTap = !s_longFired && ((nowMs - s_lastEventMs) >= DEBOUNCE_MS);
        s_isDown    = false;
        s_longFired = false;
        if (emitTap) {
            s_lastEventMs = nowMs;
            screenX = s_downX;
            screenY = s_downY;
            return TOUCH_TAP;
        }
    }

    return TOUCH_NONE;
}

} // namespace TouchManager
