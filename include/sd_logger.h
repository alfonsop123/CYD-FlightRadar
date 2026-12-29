#pragma once

#include <Arduino.h>
#include "config.h"

namespace SdLogger {

// Initializes microSD on hardware VSPI (SCK=18, MISO=19, MOSI=23, CS=5).
// Safe no-op if no SD card is inserted or logging is disabled.
bool begin(bool enabled);

// Returns true if a microSD card is currently mounted and ready.
bool isMounted();

// Logs watched / military / government / emergency flyovers into daily CSV
// files (/logs/YYYY-MM-DD.csv, or /logs/flightlog.csv before NTP sync).
void logSnapshot(const RadarSnapshot& snapshot, const AppSettings& settings, uint32_t nowMs);

// Appends a JSON array of available log filenames into `outJson`.
void listLogsJson(String& outJson);

// Opens a log file strictly inside /logs/ (sanitizes filename against path traversal).
bool openLogFile(const char* filename, void* outFileHandle);

// Streams a log file safely over HTTP (avoids exposing fs::File in header).
bool readLogToString(const char* filename, String& outContent, size_t maxBytes = 32768);

} // namespace SdLogger
