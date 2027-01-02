#pragma once

#include "config.h"

namespace AdsbClient {

// Initializes synchronization primitives and starts the FreeRTOS fetch task
// pinned to Core 0. Call once during setup().
void start(const AppSettings& initialSettings);

// Safely updates active runtime settings (radius, coords, source, interval, demoMode)
// and wakes Core 0 to re-fetch immediately when requestImmediateFetch is true.
void updateSettings(const AppSettings& newSettings, bool requestImmediateFetch = true);

// Requests an immediate ADS-B refresh without changing settings.
void triggerRefresh();

// Queues an async route/airline lookup (with aircraft model fallback via /v0/aircraft/{HEX})
// for the locked aircraft. Pass nullptr/"" to clear.
void requestTargetInfo(const char* callsign, const char* hex);

// Pauses or resumes background fetching (used while AP config portal is open).
void setPaused(bool paused);

// Returns true while Core 0 is actively executing an HTTP/TLS request.
bool isBusy();

// Copies the latest thread-safe aircraft snapshot into `out`.
void getSnapshot(RadarSnapshot& out);

// Copies the RAM ring buffer of the last MAX_FLYOVER_LOG notable flyovers (newest first).
uint8_t getFlyoverLog(FlyoverEntry out[MAX_FLYOVER_LOG]);

// Returns per-feed circuit breaker health for diagnostics (4 slots: FI, FI3, APL, LOL).
void getFeedHealth(FeedHealth out[4]);

} // namespace AdsbClient
