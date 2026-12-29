#pragma once

#include "config.h"

namespace SettingsStore {

void setDefaults(AppSettings& s);
void load(AppSettings& s);
void save(const AppSettings& s);
void clearAll();
bool hasValidLocation(const AppSettings& s);
uint16_t nextRadiusNm(uint16_t currentNm);

// Exports current settings as JSON string (never includes Wi-Fi passwords).
String toJson(const AppSettings& s);

// Applies partial or full settings JSON (used by LAN web UI & config.json import).
// Returns true if JSON parsed successfully.
bool applyJson(AppSettings& s, const char* json);

// Multi-SSID Saved Wi-Fi Network Manager (up to MAX_SAVED_WIFI networks in NVS).
void loadSavedWifi(SavedWifi list[MAX_SAVED_WIFI]);
void saveSavedWifi(const SavedWifi list[MAX_SAVED_WIFI]);
bool addOrUpdateSavedWifi(const char* ssid, const char* pass);
bool removeSavedWifi(const char* ssid);
bool hasAnySavedWifi();

} // namespace SettingsStore
