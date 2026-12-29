#pragma once

#include "config.h"

namespace AudioAlerts {

// Configures LEDC PWM on CYD speaker pin (GPIO 26). Zero I2S RAM overhead.
void begin();

// Checks whether an aircraft matches any comma-separated entry in `watchlist`
// (callsign/airline prefix, tail registration, aircraft type, or ICAO hex).
bool matchesWatchlist(const AircraftData& ac, const char* watchlist);

// Evaluates the current snapshot against enabled alert rules & quiet hours,
// queuing a non-blocking tone sequence when a new qualifying aircraft appears.
void evaluate(const RadarSnapshot& snapshot, const AppSettings& settings,
              bool quietMuted, uint32_t nowMs);

// Advances the non-blocking tone sequencer. Call each loop().
void update(uint32_t nowMs);

// Immediately silences any active tone.
void stop();

// Plays a quick confirmation beep (e.g., calibration complete).
void playConfirmBeep();

} // namespace AudioAlerts
