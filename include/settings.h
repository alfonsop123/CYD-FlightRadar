#pragma once

#include "config.h"

namespace SettingsStore {

void setDefaults(AppSettings& s);
void load(AppSettings& s);
void save(const AppSettings& s);
void clearAll();
bool hasValidLocation(const AppSettings& s);
uint16_t nextRadiusNm(uint16_t currentNm);

} // namespace SettingsStore
