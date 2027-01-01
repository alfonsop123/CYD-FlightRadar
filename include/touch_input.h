#pragma once

#include <TFT_eSPI.h>
#include "config.h"

namespace TouchInput {

// Full-screen landscape touch keyboard (ABC / abc / 123 modes, BS, SPACE, OK, CANCEL).
// Returns true if user tapped OK, false if user tapped CANCEL.
bool editText(TFT_eSPI& tft, const AppSettings& settings, const char* title,
              const char* initial, char* outBuf, size_t maxLen);

// Big finger-friendly 4x4 numpad for entering Latitude/Longitude or numbers.
bool editNumber(TFT_eSPI& tft, const AppSettings& settings, const char* title,
                const char* initial, char* outBuf, size_t maxLen,
                bool allowMinus = true, bool allowDot = true);

// Scans nearby Wi-Fi networks and lets user pick an SSID straight on the CYD.
// Returns true if user picked a network, false if cancelled.
bool pickWifiNetwork(TFT_eSPI& tft, const AppSettings& settings,
                     char* outSsid, size_t ssidMaxLen);

// Live paginated aircraft board on the CYD: tap any aircraft to lock onto it immediately.
bool browseFlights(TFT_eSPI& tft, const RadarSnapshot& snapshot, const AppSettings& settings,
                   char outHex[8], char outCallsign[10]);

// Brief centered status banner while blocking network lookups run (e.g. Nominatim / airports).
void showBusyScreen(TFT_eSPI& tft, const AppSettings& settings,
                    const char* title, const char* subtitle, uint16_t color = COL_SWEEP_LEAD);

} // namespace TouchInput
