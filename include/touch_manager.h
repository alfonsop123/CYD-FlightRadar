#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>
#include "config.h"

enum TouchEvent : uint8_t {
    TOUCH_NONE = 0,
    TOUCH_TAP,
    TOUCH_LONG_PRESS
};

namespace TouchManager {

// Initializes the XPT2046 touchscreen on the CYD's dedicated VSPI bus.
void begin(const AppSettings& settings);

// Updates touchscreen rotation to match TFT display rotation (1 or 3).
void setRotation(uint8_t rotation);

// Configures optional axis inversion for clone CYD panels with mirrored touch.
void setInversion(bool invertX, bool invertY);

// Applies exact per-board raw calibration bounds (loaded from NVS or wizard).
void setCalibration(int16_t minX, int16_t maxX, int16_t minY, int16_t maxY);

// Runs an interactive 2-corner crosshair calibration wizard (triggered only from Settings).
// Saves new calibration values into `settings` and returns true on success.
bool runCalibrationWizard(TFT_eSPI& tft, AppSettings& settings);

// Polls debounced touch events (short tap on release, or long press at 600ms hold).
TouchEvent pollEvent(int16_t& screenX, int16_t& screenY);

} // namespace TouchManager
