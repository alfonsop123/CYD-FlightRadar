#pragma once

#include <TFT_eSPI.h>
#include "config.h"

enum MenuAction : uint8_t {
    MENU_NONE = 0,
    MENU_CHANGED_DISPLAY,   // Theme / invert / brightness / units / lang changed
    MENU_CHANGED_FEED,      // Demo / filter / heading-up changed
    MENU_AUDIO_TEST,        // Audio enabled -> play quick confirm beep
    MENU_CALIBRATE,         // Launch 2-corner touch calibration wizard
    MENU_LAUNCH_AP,         // Start WiFiManager AP portal (CYD-FlightRadar-Setup)
    MENU_CLOSE              // Return to live radar screen
};

namespace SettingsMenu {

// Draws the full on-device settings screen (Wi-Fi IP banner + 12 big touch tiles).
void draw(TFT_eSPI& tft, const AppSettings& settings, bool tempMuted);

// Handles a screen tap inside the settings screen and returns the requested action.
MenuAction handleTap(int16_t sx, int16_t sy, AppSettings& settings, bool& tempMuted, TFT_eSPI& tft);

} // namespace SettingsMenu
