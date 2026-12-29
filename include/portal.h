#pragma once

#include <TFT_eSPI.h>
#include "config.h"

namespace ConfigPortal {

// Starts WiFiManager in auto-connect mode (opens AP portal if no saved Wi-Fi
// or if settings have not been configured yet). Returns true if Wi-Fi connects.
bool autoConnect(AppSettings& settings, TFT_eSPI& tft);

// Forces the AP captive configuration portal open so the user can edit
// coordinates, data source, inversion, rotation, units, or Wi-Fi credentials.
// Returns true if new settings were saved.
bool openOnDemand(AppSettings& settings, TFT_eSPI& tft);

} // namespace ConfigPortal
