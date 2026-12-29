#pragma once

#include "config.h"

namespace AdsbClient {

// Initializes synchronization primitives and starts the FreeRTOS fetch task
// pinned to Core 0. Call once during setup() after Wi-Fi is initialized.
void start(const AppSettings& initialSettings);

// Safely updates active runtime settings (radius, coords, source, interval)
// and wakes Core 0 to re-fetch immediately when requestImmediateFetch is true.
void updateSettings(const AppSettings& newSettings, bool requestImmediateFetch = true);

// Requests an immediate ADS-B refresh without changing settings.
void triggerRefresh();

// Pauses or resumes background fetching (used while AP config portal is open).
void setPaused(bool paused);

// Copies the latest thread-safe aircraft snapshot into `out`.
void getSnapshot(RadarSnapshot& out);

} // namespace AdsbClient
