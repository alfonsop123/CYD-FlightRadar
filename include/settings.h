#pragma once

#include "config.h"

namespace SettingsStore {

void setDefaults(AppSettings& s);
void load(AppSettings& s);
void save(const AppSettings& s);
void clearAll();
bool hasValidLocation(const AppSettings& s);
uint16_t nextRadiusNm(uint16_t currentNm);

// Exports current settings as JSON string (used by LAN web UI & config.json backup).
String toJson(const AppSettings& s);

// Applies partial or full settings JSON (used by LAN web UI & config.json import).
// Returns true if JSON parsed successfully.
bool applyJson(AppSettings& s, const char* json);

} // namespace SettingsStore
