#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>

namespace OtaUpdater {

// Last human-readable OTA status message (surfaced in /api/status).
const char* lastStatus();

// Queries GitHub Releases latest endpoint for a newer version matching this
// CYD hardware variant (ILI9341 or ST7789), streams it into the inactive OTA
// partition with an on-screen progress bar, and reboots on success.
bool checkAndInstallFromGitHub(TFT_eSPI& tft);

} // namespace OtaUpdater
