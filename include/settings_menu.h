#pragma once

#include <TFT_eSPI.h>
#include "config.h"

enum MenuAction : uint8_t {
    MENU_NONE = 0,
    MENU_CHANGED_DISPLAY,   // Theme / invert / brightness / units / lang changed
    MENU_CHANGED_FEED,      // Demo / filter / heading-up / feed / coords changed
    MENU_AUDIO_TEST,        // Audio enabled -> play quick confirm beep
    MENU_EDIT_ADDR,         // Open touch keyboard -> Nominatim address lookup
    MENU_EDIT_LAT,          // Open numpad -> edit Home Latitude
    MENU_EDIT_LON,          // Open numpad -> edit Home Longitude
    MENU_FIND_AIRPORTS,     // Run 3-tier nearest airports lookup on CYD
    MENU_FIND_CITIES,       // Fetch nearby city/town overlay dots via Overpass
    MENU_EDIT_CUSTOM_URL,   // Open touch keyboard -> edit custom aircraft.json URL
    MENU_EDIT_WEBHOOK,      // Open touch keyboard -> Discord/ntfy/HA webhook URL
    MENU_EDIT_WATCHLIST,    // Open touch keyboard -> edit watchlist tokens
    MENU_JOIN_WIFI,         // Scan nearby Wi-Fi + password keyboard on CYD
    MENU_BROWSE_FLIGHTS,    // Open live on-device aircraft list to lock any flight
    MENU_SHOW_HISTORY,      // Open Last 10 Flyovers RAM log screen
    MENU_SHOW_DIAG,         // Open live micro-benchmark & feed health diagnostics
    MENU_CALIBRATE,         // Launch 2-corner touch calibration wizard
    MENU_LAUNCH_AP,         // Start WiFiManager AP portal (CYD-FlightRadar-Setup)
    MENU_CHECK_OTA,         // Check & install latest GitHub Release straight over Wi-Fi
    MENU_REBOOT,            // Clean ESP.restart()
    MENU_CLOSE              // Return to live radar screen
};

enum FirstBootChoice : uint8_t {
    FB_NONE = 0,
    FB_WIFI_AP,
    FB_ON_DEVICE,
    FB_DEMO
};

namespace SettingsMenu {

// Draws the First-Boot Welcome Chooser (3 big choices instead of forcing AP immediately).
void drawFirstBootChooser(TFT_eSPI& tft);

// Handles a tap on the First-Boot Welcome Chooser.
FirstBootChoice handleFirstBootTap(int16_t sx, int16_t sy);

// Draws the full on-device settings screen (Wi-Fi IP banner + 12 big touch tiles).
void draw(TFT_eSPI& tft, const AppSettings& settings, bool tempMuted);

// Handles a screen tap inside the settings screen and returns the requested action.
MenuAction handleTap(int16_t sx, int16_t sy, AppSettings& settings, bool& tempMuted, TFT_eSPI& tft);

} // namespace SettingsMenu
