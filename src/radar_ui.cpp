#include "radar_ui.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "i18n.h"

namespace {

constexpr double   DEG2RAD_D           = 0.017453292519943295;
constexpr float    DEG2RAD_F           = 0.017453292519943295f;
constexpr float    SWEEP_DEG_PER_SEC   = 80.0f;
constexpr uint8_t  MAX_CALLSIGN_LABELS = 14;
constexpr uint8_t  MAX_SHARED_LABELS   = 22;  // Up to 8 airport tags + 14 aircraft tags
constexpr uint32_t LOCK_GRACE_MS       = 45000UL;
constexpr uint32_t TRAIL_EXPIRE_MS     = 180000UL;
constexpr float    TRAIL_MIN_MOVE_NM   = 0.15f;

bool rectsOverlap(const LabelRect& a, const LabelRect& b) {
    return !(a.x + a.w < b.x || b.x + b.w < a.x ||
             a.y + a.h < b.y || b.y + b.h < a.y);
}

bool labelFits(const LabelRect* used, uint8_t count, const LabelRect& cand) {
    for (uint8_t i = 0; i < count; ++i) {
        if (rectsOverlap(used[i], cand)) return false;
    }
    return true;
}

float displayDistance(float distNm, uint8_t units) {
    return (units == UNIT_KM) ? (distNm * NM_TO_KM) : distNm;
}

float displaySpeed(float speedKt, uint8_t units) {
    return (units == UNIT_KM) ? (speedKt * KT_TO_KMH) : speedKt;
}

const char* distUnitLabel(uint8_t units) {
    return (units == UNIT_KM) ? "KM" : "NM";
}

const char* distUnitLower(uint8_t units) {
    return (units == UNIT_KM) ? "km" : "nm";
}

const char* speedUnitLower(uint8_t units) {
    return (units == UNIT_KM) ? "km/h" : "kt";
}

const char* sourceBadge(uint8_t sourceMode, NetStatus status, const char* activeFeed) {
    if (status == NET_DEMO) return "DEMO";
    if (activeFeed && activeFeed[0] != '\0') return activeFeed;
    switch (sourceMode) {
        case SOURCE_AIRPLANES_LIVE: return "APL";
        case SOURCE_ADSB_LOL:       return "LOL";
        case SOURCE_CUSTOM_URL:     return "URL";
        case SOURCE_ADSB_FI:
        default:                    return "FI";
    }
}

const char* filterBadge(uint8_t filter, const LangStrings& L) {
    switch (filter) {
        case FILTER_AIR:   return L.fltAir;
        case FILTER_LOW:   return L.fltLow;
        case FILTER_HIGH:  return L.fltHigh;
        case FILTER_MIL:   return L.fltMil;
        case FILTER_WATCH: return L.fltWatch;
        default:           return "";
    }
}

bool hitRect(int16_t px, int16_t py, int16_t rx, int16_t ry, int16_t rw, int16_t rh) {
    return px >= rx && px < (rx + rw) && py >= ry && py < (ry + rh);
}

void formatAltitude(int32_t altFt, char* out, size_t outSize) {
    if (altFt >= 1000) {
        snprintf(out, outSize, "%ld,%03ld ft",
                 static_cast<long>(altFt / 1000),
                 static_cast<long>(altFt % 1000));
    } else {
        snprintf(out, outSize, "%ld ft", static_cast<long>(altFt));
    }
}

void formatCompactAlt(const AircraftData& ac, char* out, size_t outSize) {
    if (ac.onGround) {
        strlcpy(out, "GND", outSize);
    } else if (ac.altitudeFt >= 1000) {
        snprintf(out, outSize, "%ldk", static_cast<long>((ac.altitudeFt + 500) / 1000));
    } else {
        snprintf(out, outSize, "%ld", static_cast<long>(ac.altitudeFt));
    }
}

void formatAircraftLabel(const AircraftData& ac, uint8_t fmt, uint8_t units, char* out, size_t outSize) {
    char altBuf[10];
    formatCompactAlt(ac, altBuf, sizeof(altBuf));
    int spd = static_cast<int>(displaySpeed(ac.speedKt, units) + 0.5f);
    switch (fmt) {
        case LBL_CALLSIGN_ALT:
            snprintf(out, outSize, "%s %s", ac.callsign, altBuf);
            break;
        case LBL_ALT_SPD:
            snprintf(out, outSize, "%s %d", altBuf, spd);
            break;
        case LBL_CALLSIGN_SPD:
            snprintf(out, outSize, "%s %d", ac.callsign, spd);
            break;
        case LBL_TYPE_ALT:
            snprintf(out, outSize, "%s %s", ac.type[0] ? ac.type : ac.callsign, altBuf);
            break;
        case LBL_CALLSIGN_ALT_SPD:
            snprintf(out, outSize, "%s %s %d", ac.callsign, altBuf, spd);
            break;
        case LBL_CALLSIGN:
        default:
            strlcpy(out, ac.callsign, outSize);
            break;
    }
}

const char* categoryLabel(uint8_t cat) {
    switch (cat) {
        case CAT_LIGHT:   return "LIGHT";
        case CAT_JET:     return "JET";
        case CAT_HEAVY:   return "HEAVY";
        case CAT_ROTOR:   return "HELI";
        case CAT_SPECIAL: return "SPEC";
        case CAT_GROUND:  return "GND";
        default:          return "UNK";
    }
}

void drawTriangleArrow(TFT_eSPI& tft, int16_t x, int16_t y, int16_t vrFpm, uint16_t color) {
    if (vrFpm > 200) {
        tft.fillTriangle(x, y, x - 3, y + 6, x + 3, y + 6, color);
    } else if (vrFpm < -200) {
        tft.fillTriangle(x, y + 6, x - 3, y, x + 3, y, color);
    } else {
        tft.drawFastHLine(x - 3, y + 3, 7, COL_TEXT_DIM);
    }
}

bool isDataStale(const RadarSnapshot& snapshot, const AppSettings& settings, uint32_t nowMs) {
    if (settings.demoMode || snapshot.status == NET_DEMO || snapshot.lastUpdateMs == 0) {
        return false;
    }
    uint32_t maxAgeSec = static_cast<uint32_t>(settings.pollIntervalSec) * 3UL;
    if (maxAgeSec < 60UL) maxAgeSec = 60UL;
    return (nowMs - snapshot.lastUpdateMs) > (maxAgeSec * 1000UL);
}

} // namespace

RadarUI::RadarUI(TFT_eSPI& tft) : _tft(tft), _sprite(&tft) {
    memset(_trails, 0, sizeof(_trails));
    memset(_airports, 0, sizeof(_airports));
    memset(_cities, 0, sizeof(_cities));
    loadPalette(THEME_GREEN);
}

void RadarUI::initTrigLut() {
    for (int i = 0; i < 360; ++i) {
        float rad = static_cast<float>(i) * DEG2RAD_F;
        _sinLut[i] = sinf(rad);
        _cosLut[i] = cosf(rad);
    }
}

void RadarUI::fastSinCos(float deg, float& s, float& c) const {
    int idx = static_cast<int>(deg + 0.5f) % 360;
    if (idx < 0) idx += 360;
    s = _sinLut[idx];
    c = _cosLut[idx];
}

void RadarUI::loadPalette(uint8_t theme) {
    _activeTheme = (theme < THEME_COUNT) ? theme : THEME_GREEN;
    _palette = themePaletteFor(_activeTheme);
}

void RadarUI::setActiveTheme(uint8_t theme) {
    if (theme == _activeTheme) return;
    loadPalette(theme);
    _sidebarDirty = true;
    _buttonsDirty = true;
}

// Parses "KLAX:33.9416,-118.4085;KBUR:34.2007,-118.3585" once at config change
void RadarUI::parseAirports(const AppSettings& settings) {
    memset(_airports, 0, sizeof(_airports));
    if (settings.airportsStr[0] == '\0') return;
    if (fabs(settings.homeLat) < 0.0001 && fabs(settings.homeLon) < 0.0001) return;

    char copy[AIRPORTS_STR_MAX_LEN];
    strlcpy(copy, settings.airportsStr, sizeof(copy));

    char* savePtr = nullptr;
    char* entry = strtok_r(copy, ";\n", &savePtr);
    size_t idx = 0;

    while (entry && idx < MAX_AIRPORTS) {
        while (*entry == ' ' || *entry == '\r' || *entry == '\t') ++entry;
        char* colon = strchr(entry, ':');
        char* comma = colon ? strchr(colon + 1, ',') : nullptr;
        if (colon && comma) {
            *colon = '\0';
            *comma = '\0';
            AirportMarker& ap = _airports[idx];
            strlcpy(ap.code, entry, sizeof(ap.code));
            for (char* p = ap.code; *p; ++p) {
                if (*p >= 'a' && *p <= 'z') *p = static_cast<char>(*p - 32);
            }
            ap.lat = strtod(colon + 1, nullptr);
            ap.lon = strtod(comma + 1, nullptr);
            if (std::isfinite(ap.lat) && std::isfinite(ap.lon) &&
                ap.lat >= -90.0 && ap.lat <= 90.0 &&
                ap.lon >= -180.0 && ap.lon <= 180.0) {
                double dLat = (ap.lat - settings.homeLat) * DEG2RAD_D;
                double dLon = (ap.lon - settings.homeLon) * DEG2RAD_D;
                double avgLat = (ap.lat + settings.homeLat) * 0.5 * DEG2RAD_D;
                ap.northNm = static_cast<float>(dLat * EARTH_RADIUS_NM);
                ap.eastNm  = static_cast<float>(dLon * cos(avgLat) * EARTH_RADIUS_NM);
                ap.valid   = (ap.code[0] != '\0');
                if (ap.valid) ++idx;
            }
        }
        entry = strtok_r(nullptr, ";", &savePtr);
    }
}

void RadarUI::parseCities(const AppSettings& settings) {
    memset(_cities, 0, sizeof(_cities));
    if (settings.citiesStr[0] == '\0') return;
    if (fabs(settings.homeLat) < 0.0001 && fabs(settings.homeLon) < 0.0001) return;

    char copy[CITIES_STR_MAX_LEN];
    strlcpy(copy, settings.citiesStr, sizeof(copy));
    char* savePtr = nullptr;
    char* entry = strtok_r(copy, ";\n", &savePtr);
    size_t idx = 0;

    while (entry && idx < MAX_CITIES) {
        while (*entry == ' ') ++entry;
        char* colon = strchr(entry, ':');
        char* comma = colon ? strchr(colon + 1, ',') : nullptr;
        if (colon && comma) {
            *colon = '\0';
            *comma = '\0';
            double lat = strtod(colon + 1, nullptr);
            double lon = strtod(comma + 1, nullptr);
            if (std::isfinite(lat) && std::isfinite(lon) && entry[0] != '\0') {
                CityMarker& ct = _cities[idx];
                strlcpy(ct.name, entry, sizeof(ct.name));
                double dLat = (lat - settings.homeLat) * DEG2RAD_D;
                double dLon = (lon - settings.homeLon) * DEG2RAD_D;
                double avgLat = (lat + settings.homeLat) * 0.5 * DEG2RAD_D;
                ct.northNm = static_cast<float>(dLat * EARTH_RADIUS_NM);
                ct.eastNm  = static_cast<float>(dLon * cos(avgLat) * EARTH_RADIUS_NM);
                ct.valid   = true;
                ++idx;
            }
        }
        entry = strtok_r(nullptr, ";\n", &savePtr);
    }
}

bool RadarUI::matchesFilter(const AircraftData& ac, const AppSettings& settings) const {
    switch (settings.altFilter) {
        case FILTER_AIR:   if (ac.onGround) return false; break;
        case FILTER_LOW:   if (ac.onGround || ac.altitudeFt >= 10000) return false; break;
        case FILTER_HIGH:  if (ac.onGround || ac.altitudeFt < 28000) return false; break;
        case FILTER_MIL:   if ((ac.dbFlags & DBFLAG_MILITARY) == 0) return false; break;
        case FILTER_WATCH: if (!ac.watched) return false; break;
        case FILTER_ALL:
        default:           break;
    }

    // Apply min/max altitude sliders (only skip ground if minAltFt > 0)
    if (settings.minAltFt > 0 && (ac.onGround || ac.altitudeFt < settings.minAltFt)) {
        return false;
    }
    if (settings.maxAltFt < 50000 && !ac.onGround && ac.altitudeFt > settings.maxAltFt) {
        return false;
    }
    return true;
}

bool RadarUI::begin(const AppSettings& settings) {
    initTrigLut();
    applyDisplaySettings(settings);

    // 8-bit RGB332 depth = ~48.4 KB contiguous SRAM (leaves ample TLS headroom)
    _sprite.setColorDepth(8);
    void* buf = _sprite.createSprite(RADAR_SIZE, RADAR_SIZE);
    _spriteOk = (buf != nullptr);

    if (!_spriteOk) {
        Serial.println("[ui] ERROR: failed to allocate 220x220 8-bit radar sprite!");
    } else {
        Serial.printf("[ui] Radar sprite allocated (%dx%d 8-bit, free heap %uB)\n",
                      RADAR_SIZE, RADAR_SIZE, ESP.getFreeHeap());
    }
    return _spriteOk;
}

void RadarUI::applyDisplaySettings(const AppSettings& settings) {
    _tft.setRotation(settings.rotation);
    _tft.invertDisplay(settings.invertColors);
    _colorMode = settings.colorMode;
    loadPalette(settings.theme);
    parseAirports(settings);
    parseCities(settings);
    _sidebarDirty = true;
    _buttonsDirty = true;
}

void RadarUI::showToast(const char* text, uint32_t nowMs, uint32_t durationMs) {
    if (!text) return;
    strlcpy(_toastText, text, sizeof(_toastText));
    _toastUntilMs = nowMs + durationMs;
}

void RadarUI::drawSplash(const char* subtitle) {
    _tft.fillScreen(COL_BLACK);
    _tft.drawCircle(SCREEN_W / 2, SCREEN_H / 2 - 12, 58, _palette.gridRing);
    _tft.drawCircle(SCREEN_W / 2, SCREEN_H / 2 - 12, 34, _palette.gridRing);
    _tft.drawLine(SCREEN_W / 2 - 64, SCREEN_H / 2 - 12, SCREEN_W / 2 + 64, SCREEN_H / 2 - 12, _palette.gridRing);
    _tft.drawLine(SCREEN_W / 2, SCREEN_H / 2 - 76, SCREEN_W / 2, SCREEN_H / 2 + 52, _palette.gridRing);
    _tft.drawLine(SCREEN_W / 2, SCREEN_H / 2 - 12, SCREEN_W / 2 + 40, SCREEN_H / 2 - 52, _palette.sweepLead);

    _tft.setTextDatum(MC_DATUM);
    _tft.setTextColor(COL_WHITE, COL_BLACK);
    _tft.drawString(APP_NAME, SCREEN_W / 2, SCREEN_H / 2 - 12, 4);

    _tft.setTextColor(_palette.sweepLead, COL_BLACK);
    if (subtitle) {
        _tft.drawString(subtitle, SCREEN_W / 2, SCREEN_H - 36, 2);
    }

    char verLine[48];
    snprintf(verLine, sizeof(verLine), "v%s  |  %s", APP_VERSION, CYD_VARIANT_NAME);
    _tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
    _tft.drawString(verLine, SCREEN_W / 2, SCREEN_H - 16, 1);
}

void RadarUI::drawPortalScreen(const char* apSsid, const char* apIp, bool isFirstBoot) {
    _tft.fillScreen(COL_BLACK);
    _tft.drawRoundRect(6, 6, SCREEN_W - 12, SCREEN_H - 12, 8, _palette.gridOuter);
    _tft.setTextDatum(TC_DATUM);
    _tft.setTextColor(_palette.sweepLead, COL_BLACK);
    _tft.drawString(APP_NAME " Setup", SCREEN_W / 2, 20, 4);
    _tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
    _tft.drawString(isFirstBoot ? "Connect phone to configure" : "Portal active", SCREEN_W / 2, 52, 2);
    _tft.setTextColor(COL_ALT_CLIMB, COL_BLACK);
    _tft.drawString(apSsid, SCREEN_W / 2, 92, 2);
    _tft.setTextColor(COL_ALT_CRUISE, COL_BLACK);
    _tft.drawString(apIp, SCREEN_W / 2, 124, 4);
}

void RadarUI::rotatePoint(float eastNm, float northNm, float& outX, float& outY) const {
    if (_mapRotationDeg == 0.0f) {
        outX = eastNm;
        outY = northNm;
        return;
    }
    // Rotate map counter-clockwise by locked aircraft heading so heading points UP
    float s, c;
    fastSinCos(_mapRotationDeg, s, c);
    outX = eastNm * c - northNm * s;
    outY = eastNm * s + northNm * c;
}

void RadarUI::drawStaticFrame(const AppSettings& settings, bool isMuted) {
    _tft.fillScreen(COL_BLACK);
    _tft.drawRoundRect(RADAR_X - 3, RADAR_Y - 3, RADAR_SIZE + 6, RADAR_SIZE + 6, 4, dividerCol());
    _tft.fillRect(SIDEBAR_X, SIDEBAR_Y, SIDEBAR_W, SIDEBAR_H, sidebarBg());
    _tft.drawFastVLine(SIDEBAR_X, 0, SCREEN_H, dividerCol());

    _sidebarDirty = true;
    _buttonsDirty = true;
    _lastMuted    = isMuted;
    drawButtons(settings, isMuted);
    _buttonsDirty = false;
}

void RadarUI::updateTrails(const RadarSnapshot& snapshot, const AppSettings& settings) {
    if (snapshot.lastUpdateMs == 0) return;

    bool newStamp = (snapshot.lastUpdateMs != _lastTrailStamp);
    bool filterChanged = (_lastFilter != settings.altFilter ||
                          _lastMinAlt != settings.minAltFt ||
                          _lastMaxAlt != settings.maxAltFt);

    if (!newStamp && !filterChanged) return;

    if (newStamp) {
        _lastTrailStamp = snapshot.lastUpdateMs;
        uint32_t stamp = snapshot.lastUpdateMs;

        for (uint16_t i = 0; i < snapshot.count; ++i) {
            const AircraftData& ac = snapshot.aircraft[i];
            if (ac.onGround || ac.hex[0] == '\0') continue;

            float s = 0.0f, c = 0.0f;
            fastSinCos(ac.bearingDeg, s, c);
            float eastNm  = ac.distanceNm * s;
            float northNm = ac.distanceNm * c;

            int slot = -1;
            int oldestSlot = 0;
            uint32_t oldestTime = 0xFFFFFFFF;
            for (int t = 0; t < MAX_AIRCRAFT; ++t) {
                if (_trails[t].hex[0] != '\0' && strcmp(_trails[t].hex, ac.hex) == 0) {
                    slot = t;
                    break;
                }
                if (_trails[t].hex[0] == '\0') {
                    oldestSlot = t;
                    oldestTime = 0;
                } else if (_trails[t].lastSeenMs < oldestTime) {
                    oldestTime = _trails[t].lastSeenMs;
                    oldestSlot = t;
                }
            }

            if (slot < 0) {
                slot = oldestSlot;
                memset(&_trails[slot], 0, sizeof(TrailTrack));
                strlcpy(_trails[slot].hex, ac.hex, sizeof(_trails[slot].hex));
            }

            TrailTrack& tr = _trails[slot];
            bool shouldPush = (tr.count == 0);
            if (!shouldPush) {
                uint8_t prevIdx = (tr.head + TRAIL_POINTS - 1) % TRAIL_POINTS;
                float dx = eastNm - tr.pts[prevIdx].eastNm;
                float dy = northNm - tr.pts[prevIdx].northNm;
                if ((dx * dx + dy * dy) >= (TRAIL_MIN_MOVE_NM * TRAIL_MIN_MOVE_NM)) {
                    shouldPush = true;
                }
            }

            if (shouldPush) {
                tr.pts[tr.head].eastNm  = eastNm;
                tr.pts[tr.head].northNm = northNm;
                tr.head = static_cast<uint8_t>((tr.head + 1) % TRAIL_POINTS);
                if (tr.count < TRAIL_POINTS) ++tr.count;
            }
            tr.lastSeenMs = stamp;
            tr.visible = matchesFilter(ac, settings);
        }

        for (int t = 0; t < MAX_AIRCRAFT; ++t) {
            if (_trails[t].hex[0] != '\0' && (stamp - _trails[t].lastSeenMs) > TRAIL_EXPIRE_MS) {
                _trails[t].hex[0]  = '\0';
                _trails[t].count   = 0;
                _trails[t].head    = 0;
                _trails[t].visible = false;
            }
        }
    } else if (filterChanged) {
        // Refresh cached O(1) visibility mask once when filter changes
        for (int t = 0; t < MAX_AIRCRAFT; ++t) {
            if (_trails[t].hex[0] == '\0') continue;
            _trails[t].visible = false;
            for (uint16_t i = 0; i < snapshot.count; ++i) {
                if (strcmp(snapshot.aircraft[i].hex, _trails[t].hex) == 0) {
                    _trails[t].visible = matchesFilter(snapshot.aircraft[i], settings);
                    break;
                }
            }
        }
    }
}

void RadarUI::computeAircraftSpritePos(const AircraftData& ac, const AppSettings& settings,
                                       uint32_t lastUpdateMs, uint32_t nowMs, float scale,
                                       int16_t& x, int16_t& y) const {
    float sb, cb;
    fastSinCos(ac.bearingDeg, sb, cb);
    float eastNm  = ac.distanceNm * sb;
    float northNm = ac.distanceNm * cb;

    if (settings.smoothMotion && !ac.onGround && ac.hasHeading && ac.speedKt > 10.0f && lastUpdateMs > 0) {
        float dtSec = static_cast<float>(nowMs - lastUpdateMs) * 0.001f;
        if (dtSec > 0.0f) {
            if (dtSec > DEAD_RECKON_MAX_SEC) dtSec = DEAD_RECKON_MAX_SEC;
            float movedNm = (ac.speedKt / 3600.0f) * dtSec;
            float sh, ch;
            fastSinCos(ac.headingDeg, sh, ch);
            eastNm  += movedNm * sh;
            northNm += movedNm * ch;
        }
    }

    float maxR = static_cast<float>(settings.radiusNm);
    float rSq = eastNm * eastNm + northNm * northNm;
    if (maxR > 0.0f && rSq > (maxR * maxR)) {
        float invR = maxR / sqrtf(rSq);
        eastNm  *= invR;
        northNm *= invR;
    }

    float rx, ry;
    rotatePoint(eastNm, northNm, rx, ry);

    x = static_cast<int16_t>(RADAR_CX + rx * scale);
    y = static_cast<int16_t>(RADAR_CY - ry * scale);
}

uint16_t RadarUI::altitudeColor(const AircraftData& ac, bool blinkOn) const {
    if (_activeTheme == THEME_NIGHT) {
        if (ac.emergency && blinkOn) return COL_WHITE;
        return ac.onGround ? 0x4000 : (ac.watched ? 0xF800 : 0xC000);
    }
    if (ac.emergency && blinkOn) return COL_EMERGENCY;
    if (ac.onGround)             return COL_ALT_GND;
    if (_colorMode == COLOR_BY_VRATE) {
        if (ac.vertRateFpm > 250)  return COL_ALT_MID;     // Climbing green
        if (ac.vertRateFpm < -250) return COL_ALT_LOW;     // Descending orange
        return COL_ALT_CRUISE;                             // Level cyan
    }
    if (_colorMode == COLOR_BY_ROLE) {
        if (ac.watched)                    return COL_WATCHED;
        if (ac.dbFlags & DBFLAG_MILITARY)  return COL_MILITARY;
        if (ac.category == CAT_ROTOR)      return COL_ALT_CLIMB;
        if (ac.category == CAT_HEAVY)      return COL_ALT_CRUISE;
        if (ac.category == CAT_LIGHT)      return COL_WHITE;
        return COL_ALT_MID;
    }
    if (ac.altitudeFt < 5000)    return COL_ALT_LOW;
    if (ac.altitudeFt < 15000)   return COL_ALT_CLIMB;
    if (ac.altitudeFt < 28000)   return COL_ALT_MID;
    if (ac.altitudeFt < 38000)   return COL_ALT_CRUISE;
    return COL_ALT_HIGH;
}

void RadarUI::drawSweepFan() {
    struct Band { float backStart; float backEnd; uint16_t color; };
    const Band bands[] = {
        {32.0f, 22.0f, _palette.sweep1},
        {22.0f, 13.0f, _palette.sweep2},
        {13.0f,  6.0f, _palette.sweep3},
        { 6.0f,  0.0f, _palette.sweep4}
    };

    const float r = static_cast<float>(RADAR_RADIUS_PX - 1);
    for (const Band& b : bands) {
        float s1, c1, s2, c2;
        fastSinCos(_sweepAngleDeg - b.backStart, s1, c1);
        fastSinCos(_sweepAngleDeg - b.backEnd, s2, c2);
        _sprite.fillTriangle(RADAR_CX, RADAR_CY,
                             static_cast<int16_t>(RADAR_CX + s1 * r),
                             static_cast<int16_t>(RADAR_CY - c1 * r),
                             static_cast<int16_t>(RADAR_CX + s2 * r),
                             static_cast<int16_t>(RADAR_CY - c2 * r),
                             b.color);
    }

    float ls, lc;
    fastSinCos(_sweepAngleDeg, ls, lc);
    _sprite.drawLine(RADAR_CX, RADAR_CY,
                     static_cast<int16_t>(RADAR_CX + ls * r),
                     static_cast<int16_t>(RADAR_CY - lc * r),
                     _palette.sweepLead);
}

void RadarUI::drawRingsAndCrosshairs(const AppSettings& settings, bool proxActive,
                                     bool quietActive, bool blinkOn) {
    const LangStrings& L = i18n(settings.language);

    for (int i = 1; i <= 3; ++i) {
        _sprite.drawCircle(RADAR_CX, RADAR_CY, (RADAR_RADIUS_PX * i) / 4, _palette.gridRing);
    }
    _sprite.drawCircle(RADAR_CX, RADAR_CY, RADAR_RADIUS_PX, _palette.gridOuter);

    if (settings.proxAlertNm > 0 && settings.proxAlertNm < settings.radiusNm) {
        int16_t pr = static_cast<int16_t>((static_cast<float>(settings.proxAlertNm) /
                                           static_cast<float>(settings.radiusNm)) * RADAR_RADIUS_PX);
        if (pr >= 6) {
            if (proxActive) {
                _sprite.drawCircle(RADAR_CX, RADAR_CY, pr, blinkOn ? _palette.proxRing : _palette.gridOuter);
            } else {
                for (int deg = 0; deg < 360; deg += 15) {
                    float s, c;
                    fastSinCos(static_cast<float>(deg), s, c);
                    _sprite.drawPixel(static_cast<int16_t>(RADAR_CX + s * pr),
                                      static_cast<int16_t>(RADAR_CY - c * pr),
                                      _palette.gridOuter);
                }
            }
        }
    }

    _sprite.drawFastHLine(RADAR_CX - RADAR_RADIUS_PX, RADAR_CY, RADAR_RADIUS_PX * 2, _palette.gridRing);
    _sprite.drawFastVLine(RADAR_CX, RADAR_CY - RADAR_RADIUS_PX, RADAR_RADIUS_PX * 2, _palette.gridRing);

    for (int deg = 0; deg < 360; deg += 30) {
        float s, c;
        fastSinCos(static_cast<float>(deg), s, c);
        int16_t inner = (deg % 90 == 0) ? (RADAR_RADIUS_PX - 6) : (RADAR_RADIUS_PX - 3);
        _sprite.drawLine(static_cast<int16_t>(RADAR_CX + s * inner),
                         static_cast<int16_t>(RADAR_CY - c * inner),
                         static_cast<int16_t>(RADAR_CX + s * RADAR_RADIUS_PX),
                         static_cast<int16_t>(RADAR_CY - c * RADAR_RADIUS_PX),
                         _palette.gridOuter);
    }

    // Orbiting cardinal compass labels (stay accurate in Heading-Up mode!)
    const char* dirs[4] = {"N", "E", "S", "W"};
    const float dirAngles[4] = {0.0f, 90.0f, 180.0f, 270.0f};
    _sprite.setTextColor(_palette.gridLabel);
    _sprite.setTextDatum(MC_DATUM);
    for (int i = 0; i < 4; ++i) {
        float s, c;
        fastSinCos(dirAngles[i] - _mapRotationDeg, s, c);
        int16_t cx = static_cast<int16_t>(RADAR_CX + s * (RADAR_RADIUS_PX + 5));
        int16_t cy = static_cast<int16_t>(RADAR_CY - c * (RADAR_RADIUS_PX + 5));
        cx = constrain(cx, 5, RADAR_SIZE - 5);
        cy = constrain(cy, 5, RADAR_SIZE - 5);
        _sprite.drawString(dirs[i], cx, cy, 1);
    }

    char lbl[12];
    float halfDist = displayDistance(settings.radiusNm * 0.5f, settings.units);
    float fullDist = displayDistance(static_cast<float>(settings.radiusNm), settings.units);
    _sprite.setTextDatum(TL_DATUM);
    snprintf(lbl, sizeof(lbl), "%.0f", halfDist);
    _sprite.drawString(lbl, RADAR_CX + 3, RADAR_CY - (RADAR_RADIUS_PX / 2) + 2, 1);
    snprintf(lbl, sizeof(lbl), "%.0f%s", fullDist, distUnitLower(settings.units));
    _sprite.drawString(lbl, RADAR_CX + 3, RADAR_CY - RADAR_RADIUS_PX + 8, 1);

    // Subtle corner badges (filter, quiet hours, demo mode)
    if (settings.altFilter != FILTER_ALL) {
        _sprite.setTextDatum(TL_DATUM);
        _sprite.setTextColor(_palette.proxRing);
        _sprite.drawString(filterBadge(settings.altFilter, L), 2, 2, 1);
    } else if (settings.minAltFt > 0 || settings.maxAltFt < 50000) {
        _sprite.setTextDatum(TL_DATUM);
        _sprite.setTextColor(_palette.proxRing);
        _sprite.drawString("ALT", 2, 2, 1);
    }
    if (settings.demoMode) {
        _sprite.setTextDatum(TR_DATUM);
        _sprite.setTextColor(COL_WARN);
        _sprite.drawString(L.demo, RADAR_SIZE - 2, 2, 1);
    } else if (quietActive) {
        _sprite.setTextDatum(TR_DATUM);
        _sprite.setTextColor(_palette.gridLabel);
        _sprite.drawString(L.quiet, RADAR_SIZE - 2, 2, 1);
    }

    _sprite.fillCircle(RADAR_CX, RADAR_CY, 2, (proxActive && blinkOn) ? _palette.proxRing : _palette.sweepLead);
}

void RadarUI::drawCities(const AppSettings& settings, float scale,
                         LabelRect* usedLabels, uint8_t& usedCount) {
    float maxRSq = static_cast<float>(settings.radiusNm) * static_cast<float>(settings.radiusNm);
    uint16_t dotCol = (_activeTheme == THEME_NIGHT) ? 0x4000 : 0x4208;
    _sprite.setTextDatum(TL_DATUM);
    for (size_t i = 0; i < MAX_CITIES; ++i) {
        const CityMarker& ct = _cities[i];
        if (!ct.valid) continue;
        if ((ct.eastNm * ct.eastNm + ct.northNm * ct.northNm) > maxRSq) continue;
        float rx, ry;
        rotatePoint(ct.eastNm, ct.northNm, rx, ry);
        int16_t x = static_cast<int16_t>(RADAR_CX + rx * scale);
        int16_t y = static_cast<int16_t>(RADAR_CY - ry * scale);
        if (x < 6 || x >= RADAR_SIZE - 6 || y < 10 || y >= RADAR_SIZE - 6) continue;
        _sprite.fillCircle(x, y, 1, dotCol);
        int16_t tw = static_cast<int16_t>(strlen(ct.name) * 6);
        LabelRect r{static_cast<int16_t>(x + 3), static_cast<int16_t>(y - 3), tw, 8};
        if (r.x + r.w < RADAR_SIZE - 4 && labelFits(usedLabels, usedCount, r)) {
            _sprite.setTextColor(dotCol);
            _sprite.drawString(ct.name, r.x, r.y, 1);
            if (usedCount < MAX_SHARED_LABELS) usedLabels[usedCount++] = r;
        }
    }
}

void RadarUI::drawAirports(const RadarSnapshot& snapshot, const AppSettings& settings, float scale,
                           LabelRect* usedLabels, uint8_t& usedCount) {
    float maxRSq = static_cast<float>(settings.radiusNm) * static_cast<float>(settings.radiusNm);
    uint16_t markerCol = (_activeTheme == THEME_NIGHT) ? 0xF800 : COL_AIRPORT;

    _sprite.setTextDatum(TL_DATUM);

    for (size_t i = 0; i < MAX_AIRPORTS; ++i) {
        const AirportMarker& ap = _airports[i];
        if (!ap.valid) continue;
        float rSq = ap.eastNm * ap.eastNm + ap.northNm * ap.northNm;
        if (rSq > maxRSq) continue;

        float rx, ry;
        rotatePoint(ap.eastNm, ap.northNm, rx, ry);
        int16_t x = static_cast<int16_t>(RADAR_CX + rx * scale);
        int16_t y = static_cast<int16_t>(RADAR_CY - ry * scale);
        if (x < 6 || x >= RADAR_SIZE - 6 || y < 6 || y >= RADAR_SIZE - 6) continue;

        // Extended dashed runway approach centerline on closest airport (aligned to METAR wind!)
        if (i == 0 && settings.radiusNm <= 100) {
            float rwyDeg = 0.0f;
            if (snapshot.metar.valid && snapshot.metar.windKt > 0 && isdigit(snapshot.metar.windDir[0])) {
                rwyDeg = static_cast<float>(atoi(snapshot.metar.windDir));
            }
            float sh, ch;
            fastSinCos(rwyDeg - _mapRotationDeg, sh, ch);
            uint16_t rwyCol = (_activeTheme == THEME_NIGHT) ? 0x6000 : _palette.gridOuter;
            for (int d = 6; d <= 22; d += 5) {
                int16_t ax1 = static_cast<int16_t>(x + sh * d);
                int16_t ay1 = static_cast<int16_t>(y - ch * d);
                int16_t ax2 = static_cast<int16_t>(x + sh * (d + 2));
                int16_t ay2 = static_cast<int16_t>(y - ch * (d + 2));
                _sprite.drawLine(ax1, ay1, ax2, ay2, rwyCol);
                _sprite.drawLine(static_cast<int16_t>(x - sh * d), static_cast<int16_t>(y + ch * d),
                                 static_cast<int16_t>(x - sh * (d + 2)), static_cast<int16_t>(y + ch * (d + 2)), rwyCol);
            }
        }

        // Always draw crisp airport diamond marker
        _sprite.drawLine(x, y - 4, x + 4, y, markerCol);
        _sprite.drawLine(x + 4, y, x, y + 4, markerCol);
        _sprite.drawLine(x, y + 4, x - 4, y, markerCol);
        _sprite.drawLine(x - 4, y, x, y - 4, markerCol);
        _sprite.drawPixel(x, y, markerCol);

        // 4-anchor collision-free label placement (right, left, above, below)
        int16_t tw = static_cast<int16_t>(strlen(ap.code) * 6);
        int16_t th = 9;
        const LabelRect cands[4] = {
            {static_cast<int16_t>(x + 6),          static_cast<int16_t>(y - 4), tw, th},
            {static_cast<int16_t>(x - tw - 6),     static_cast<int16_t>(y - 4), tw, th},
            {static_cast<int16_t>(x - tw / 2),     static_cast<int16_t>(y - 14), tw, th},
            {static_cast<int16_t>(x - tw / 2),     static_cast<int16_t>(y + 6), tw, th}
        };
        for (int c = 0; c < 4; ++c) {
            const LabelRect& r = cands[c];
            if (r.x < 4 || r.x + r.w > RADAR_SIZE - 4 || r.y < 10 || r.y + r.h > RADAR_SIZE - 4) continue;
            if (!labelFits(usedLabels, usedCount, r)) continue;
            _sprite.setTextColor(markerCol, COL_BLACK);
            _sprite.drawString(ap.code, r.x, r.y, 1);
            if (usedCount < MAX_SHARED_LABELS) usedLabels[usedCount++] = r;
            break;
        }
    }
}

void RadarUI::drawTrails(const AppSettings& settings, float scale) {
    if (!settings.showTrails) return;

    // O(1) visibility check — cached once per snapshot/filter change!
    for (int t = 0; t < MAX_AIRCRAFT; ++t) {
        const TrailTrack& tr = _trails[t];
        if (tr.hex[0] == '\0' || !tr.visible || tr.count < 2) continue;

        uint8_t startIdx = (tr.head + TRAIL_POINTS - tr.count) % TRAIL_POINTS;
        for (uint8_t k = 0; k < tr.count; ++k) {
            uint8_t idx = (startIdx + k) % TRAIL_POINTS;
            float rx, ry;
            rotatePoint(tr.pts[idx].eastNm, tr.pts[idx].northNm, rx, ry);
            int16_t x = static_cast<int16_t>(RADAR_CX + rx * scale);
            int16_t y = static_cast<int16_t>(RADAR_CY - ry * scale);
            if (x < 6 || x >= RADAR_SIZE - 6 || y < 6 || y >= RADAR_SIZE - 6) continue;
            uint16_t dotCol = (k + 2 >= tr.count) ? _palette.gridOuter : _palette.trailDim;
            _sprite.drawPixel(x, y, dotCol);
            if (k + 1 == tr.count) {
                _sprite.drawPixel(x + 1, y, dotCol);
            }
        }
    }
}

void RadarUI::drawAircraftMarkers(const RadarSnapshot& snapshot, const AppSettings& settings,
                                  uint32_t nowMs, float scale, bool blinkOn,
                                  LabelRect* usedLabels, uint8_t usedCount) {
    int16_t posX[MAX_AIRCRAFT];
    int16_t posY[MAX_AIRCRAFT];
    bool    visible[MAX_AIRCRAFT];

    for (uint16_t i = 0; i < snapshot.count; ++i) {
        const AircraftData& ac = snapshot.aircraft[i];
        bool isLocked = (_hasLock && strcmp(ac.hex, _lockedHex) == 0);
        visible[i] = isLocked || matchesFilter(ac, settings);
        if (!visible[i]) continue;

        int16_t x = 0, y = 0;
        computeAircraftSpritePos(ac, settings, snapshot.lastUpdateMs, nowMs, scale, x, y);
        posX[i] = x;
        posY[i] = y;

        uint16_t col = altitudeColor(ac, blinkOn);
        bool isMil = (ac.dbFlags & DBFLAG_MILITARY) != 0;

        if (ac.emergency && blinkOn) {
            _sprite.drawCircle(x, y, 8, (_activeTheme == THEME_NIGHT) ? COL_WHITE : COL_EMERGENCY);
        } else if (ac.watched && blinkOn) {
            _sprite.drawCircle(x, y, 7, (_activeTheme == THEME_NIGHT) ? 0xF800 : COL_WATCHED);
        } else if (isMil) {
            uint16_t mCol = (_activeTheme == THEME_NIGHT) ? 0xC000 : COL_MILITARY;
            _sprite.drawLine(x, y - 6, x + 6, y, mCol);
            _sprite.drawLine(x + 6, y, x, y + 6, mCol);
            _sprite.drawLine(x, y + 6, x - 6, y, mCol);
            _sprite.drawLine(x - 6, y, x, y - 6, mCol);
        }

        if (ac.onGround || ac.category == CAT_GROUND) {
            _sprite.fillRect(x - 2, y - 2, 4, 4, col);
        } else if (ac.category == CAT_ROTOR) {
            int16_t spin = blinkOn ? 4 : 3;
            _sprite.drawFastHLine(x - spin, y, spin * 2 + 1, col);
            _sprite.drawFastVLine(x, y - spin, spin * 2 + 1, col);
            _sprite.fillCircle(x, y, 1, col);
        } else if (ac.hasHeading) {
            float sh, ch;
            fastSinCos(ac.headingDeg - _mapRotationDeg, sh, ch);

            float tipLen  = (ac.category == CAT_HEAVY) ? 6.0f : ((ac.category == CAT_LIGHT) ? 4.5f : 5.0f);
            float wingLen = (ac.category == CAT_HEAVY) ? 4.5f : ((ac.category == CAT_LIGHT) ? 2.4f : 3.5f);
            float tailLen = (ac.category == CAT_HEAVY) ? 3.5f : 2.8f;

            int16_t tipX = static_cast<int16_t>(x + sh * tipLen);
            int16_t tipY = static_cast<int16_t>(y - ch * tipLen);
            int16_t lX   = static_cast<int16_t>(x - sh * tailLen - ch * wingLen);
            int16_t lY   = static_cast<int16_t>(y + ch * tailLen - sh * wingLen);
            int16_t rX   = static_cast<int16_t>(x - sh * tailLen + ch * wingLen);
            int16_t rY   = static_cast<int16_t>(y + ch * tailLen + sh * wingLen);
            _sprite.fillTriangle(tipX, tipY, lX, lY, rX, rY, col);

            float leadLen = 6.0f + (ac.speedKt / 130.0f);
            if (leadLen > 12.0f) leadLen = 12.0f;
            _sprite.drawLine(tipX, tipY,
                             static_cast<int16_t>(x + sh * leadLen),
                             static_cast<int16_t>(y - ch * leadLen),
                             col);
        } else {
            _sprite.fillCircle(x, y, 3, col);
        }

        if (isLocked) {
            // ATC dotted home-bearing line + dashed forward track projection
            uint16_t vecCol = (_activeTheme == THEME_NIGHT) ? 0x6000 : _palette.gridOuter;
            int16_t dx = x - RADAR_CX;
            int16_t dy = y - RADAR_CY;
            int steps = max(abs(dx), abs(dy)) / 6;
            for (int k = 1; k < steps; ++k) {
                int16_t lx = RADAR_CX + (dx * k) / steps;
                int16_t ly = RADAR_CY + (dy * k) / steps;
                _sprite.drawPixel(lx, ly, vecCol);
            }
            if (ac.hasHeading && !ac.onGround && ac.speedKt > 20.0f) {
                float sh, ch;
                fastSinCos(ac.headingDeg - _mapRotationDeg, sh, ch);
                uint16_t projCol = (_activeTheme == THEME_NIGHT) ? 0xC000 : _palette.sweepLead;
                for (int d = 10; d <= 44; d += 6) {
                    int16_t px1 = static_cast<int16_t>(x + sh * static_cast<float>(d));
                    int16_t py1 = static_cast<int16_t>(y - ch * static_cast<float>(d));
                    int16_t px2 = static_cast<int16_t>(x + sh * static_cast<float>(d + 3));
                    int16_t py2 = static_cast<int16_t>(y - ch * static_cast<float>(d + 3));
                    if (px2 > 4 && px2 < RADAR_SIZE - 4 && py2 > 4 && py2 < RADAR_SIZE - 4) {
                        _sprite.drawLine(px1, py1, px2, py2, projCol);
                    }
                }
            }

            int16_t s = blinkOn ? 9 : 8;
            uint16_t lCol = (_activeTheme == THEME_NIGHT) ? 0xF800 : COL_LOCKED;
            _sprite.drawFastHLine(x - s, y - s, 4, lCol);
            _sprite.drawFastVLine(x - s, y - s, 4, lCol);
            _sprite.drawFastHLine(x + s - 3, y - s, 4, lCol);
            _sprite.drawFastVLine(x + s, y - s, 4, lCol);
            _sprite.drawFastHLine(x - s, y + s, 4, lCol);
            _sprite.drawFastVLine(x - s, y + s - 3, 4, lCol);
            _sprite.drawFastHLine(x + s - 3, y + s, 4, lCol);
            _sprite.drawFastVLine(x + s, y + s - 3, 4, lCol);
        }
    }

    // Callsign labels with shared AABB collision avoidance (also avoids airport tags!)
    uint8_t acLabelsDrawn = 0;
    _sprite.setTextDatum(TL_DATUM);

    auto tryDrawLabel = [&](uint16_t idx, uint16_t color, bool force) {
        const AircraftData& ac = snapshot.aircraft[idx];
        char lblText[26];
        formatAircraftLabel(ac, settings.labelFormat, settings.units, lblText, sizeof(lblText));
        int16_t x = posX[idx];
        int16_t y = posY[idx];
        int16_t textW = static_cast<int16_t>(strlen(lblText) * 6);
        int16_t lx = x + (force ? 10 : 7);
        int16_t ly = y - 4;
        if (lx + textW > RADAR_SIZE - 4) lx = x - textW - 6;
        if (lx < 4) lx = 4;
        if (ly < 10) ly = 10;
        if (ly > RADAR_SIZE - 16) ly = RADAR_SIZE - 16;

        LabelRect cand{lx, ly, textW, 9};
        if (!force && !labelFits(usedLabels, usedCount, cand)) return;
        if (force) {
            _sprite.setTextColor(color, COL_BLACK);
        } else {
            _sprite.setTextColor(color);
        }
        _sprite.drawString(lblText, lx, ly, 1);
        if (usedCount < MAX_SHARED_LABELS) {
            usedLabels[usedCount++] = cand;
        }
        ++acLabelsDrawn;
    };

    if (_hasLock) {
        for (uint16_t i = 0; i < snapshot.count; ++i) {
            if (strcmp(snapshot.aircraft[i].hex, _lockedHex) == 0) {
                tryDrawLabel(i, (_activeTheme == THEME_NIGHT) ? 0xF800 : COL_LOCKED, true);
                break;
            }
        }
    }

    for (uint16_t i = 0; i < snapshot.count && acLabelsDrawn < MAX_CALLSIGN_LABELS; ++i) {
        if (!visible[i]) continue;
        if (_hasLock && strcmp(snapshot.aircraft[i].hex, _lockedHex) == 0) continue;
        tryDrawLabel(i, altitudeColor(snapshot.aircraft[i], blinkOn), false);
    }
}

void RadarUI::drawRadarOverlayMessage(const char* line1, const char* line2, uint16_t color) {
    _sprite.fillRoundRect(18, RADAR_CY - 24, RADAR_SIZE - 36, 48, 6, COL_BLACK);
    _sprite.drawRoundRect(18, RADAR_CY - 24, RADAR_SIZE - 36, 48, 6, color);
    _sprite.setTextDatum(MC_DATUM);
    _sprite.setTextColor(color);
    _sprite.drawString(line1, RADAR_CX, RADAR_CY - 9, 2);
    _sprite.setTextColor(COL_WHITE);
    _sprite.drawString(line2, RADAR_CX, RADAR_CY + 11, 1);
}

void RadarUI::drawRadarFrame(const RadarSnapshot& snapshot, const AppSettings& settings,
                             bool quietActive, uint32_t nowMs) {
    if (!_spriteOk) return;
    const LangStrings& L = i18n(settings.language);

    bool blinkOn = ((nowMs / 350UL) % 2UL) == 0UL;
    float scale = (settings.radiusNm > 0)
                      ? (static_cast<float>(RADAR_RADIUS_PX) / static_cast<float>(settings.radiusNm))
                      : 1.0f;

    bool proxActive = (settings.proxAlertNm > 0 &&
                       snapshot.closestAirborneIdx >= 0 &&
                       snapshot.closestAirborneIdx < static_cast<int16_t>(snapshot.count) &&
                       snapshot.aircraft[snapshot.closestAirborneIdx].distanceNm <= static_cast<float>(settings.proxAlertNm));

    uint32_t tStart = millis();
    _sprite.fillSprite(COL_BLACK);
    drawSweepFan();
    drawRingsAndCrosshairs(settings, proxActive, quietActive, blinkOn);
    LabelRect usedLabels[MAX_SHARED_LABELS];
    uint8_t usedCount = 0;
    drawAirports(snapshot, settings, scale, usedLabels, usedCount);
    drawCities(settings, scale, usedLabels, usedCount);
    drawTrails(settings, scale);
    drawAircraftMarkers(snapshot, settings, nowMs, scale, blinkOn, usedLabels, usedCount);

    // Pulsing Emergency Squawk Banner (tap to jump straight to emergency lock!)
    _activeEmgIdx = -1;
    for (uint16_t i = 0; i < snapshot.count; ++i) {
        if (snapshot.aircraft[i].emergency) {
            _activeEmgIdx = static_cast<int16_t>(i);
            break;
        }
    }
    if (_activeEmgIdx >= 0) {
        const AircraftData& em = snapshot.aircraft[_activeEmgIdx];
        uint16_t eBg = blinkOn ? COL_EMERGENCY : 0x6000;
        _sprite.fillRoundRect(10, 2, RADAR_SIZE - 20, 14, 3, eBg);
        _sprite.setTextDatum(MC_DATUM);
        _sprite.setTextColor(COL_WHITE);
        char eTxt[32];
        snprintf(eTxt, sizeof(eTxt), "! %s: %s (TAP) !", em.squawk[0] ? em.squawk : "EMG", em.callsign);
        _sprite.drawString(eTxt, RADAR_CX, 9, 1);
    }

    if (snapshot.status == NET_NO_LOCATION && !settings.demoMode) {
        drawRadarOverlayMessage(L.setCoords, L.tapCfgCoords, COL_WARN);
    } else if (snapshot.status == NET_WIFI_ERROR && !settings.demoMode) {
        drawRadarOverlayMessage(L.wifiOffline, L.tapCfgWifi, COL_ERROR);
    } else if (snapshot.status == NET_RATE_LIMITED) {
        drawRadarOverlayMessage(L.rateLimited, L.backingOff, COL_WARN);
    }

    if (_toastText[0] != '\0' && static_cast<int32_t>(_toastUntilMs - nowMs) > 0) {
        int16_t tw = static_cast<int16_t>(strlen(_toastText) * 6 + 16);
        int16_t tx = RADAR_CX - tw / 2;
        _sprite.fillRoundRect(tx, 16, tw, 17, 4, COL_BLACK);
        _sprite.drawRoundRect(tx, 16, tw, 17, 4, _palette.sweepLead);
        _sprite.setTextDatum(MC_DATUM);
        _sprite.setTextColor(_palette.sweepLead);
        _sprite.drawString(_toastText, RADAR_CX, 25, 1);
    }

    if (_tapRippleX >= 0 && static_cast<int32_t>(_tapRippleUntilMs - nowMs) > 0) {
        _sprite.drawCircle(_tapRippleX, _tapRippleY, 8, _palette.sweepLead);
        _sprite.drawCircle(_tapRippleX, _tapRippleY, 14, _palette.gridOuter);
    }

    _sprite.pushSprite(RADAR_X, RADAR_Y);
    _lastRenderDurMs = millis() - tStart;
}

void RadarUI::drawWifiBars(int16_t x, int16_t y, int8_t rssi, NetStatus status) {
    if (status == NET_DEMO) return;
    int bars = 0;
    if (rssi > -60)      bars = 3;
    else if (rssi > -72) bars = 2;
    else if (rssi > -86) bars = 1;

    for (int i = 0; i < 3; ++i) {
        int16_t h = (i + 1) * 2 + 1;
        uint16_t c = (i < bars) ? _palette.sweepLead : COL_BORDER;
        _tft.fillRect(x + i * 4, y + (7 - h), 2, h, c);
    }
}

void RadarUI::drawGearIcon(int16_t cx, int16_t cy, uint16_t color, uint16_t bg) {
    for (int deg = 0; deg < 360; deg += 45) {
        float s, c;
        fastSinCos(static_cast<float>(deg), s, c);
        int16_t tx = static_cast<int16_t>(cx + c * 6.0f);
        int16_t ty = static_cast<int16_t>(cy + s * 6.0f);
        _tft.fillRect(tx - 1, ty - 1, 3, 3, color);
    }
    _tft.fillCircle(cx, cy, 5, color);
    _tft.fillCircle(cx, cy, 2, bg);
}

void RadarUI::drawMuteIcon(int16_t cx, int16_t cy, bool isMuted, uint16_t color, uint16_t bg) {
    // Minimal speaker silhouette + sound wave or mute slash
    _tft.fillRect(cx - 5, cy - 2, 3, 5, color);
    _tft.fillTriangle(cx - 2, cy - 2, cx - 2, cy + 2, cx + 2, cy - 5, color);
    _tft.fillTriangle(cx - 2, cy + 2, cx + 2, cy - 5, cx + 2, cy + 5, color);
    if (isMuted) {
        _tft.drawLine(cx - 6, cy - 6, cx + 6, cy + 6, COL_ERROR);
        _tft.drawLine(cx - 5, cy - 6, cx + 6, cy + 5, COL_ERROR);
    } else {
        _tft.drawPixel(cx + 5, cy - 2, color);
        _tft.drawFastVLine(cx + 5, cy - 1, 3, color);
        _tft.drawPixel(cx + 5, cy + 2, color);
    }
    (void)bg;
}

void RadarUI::drawButtons(const AppSettings& settings, bool isMuted,
                          bool highlightRange, bool highlightCfg) {
    const LangStrings& L = i18n(settings.language);
    uint16_t sBg = sidebarBg();
    uint16_t dCol = dividerCol();
    uint16_t baseBtn = (_activeTheme == THEME_NIGHT) ? 0x2000 : COL_BTN_CFG_BG;
    _tft.fillRect(SIDEBAR_X + 1, BTN_RANGE_Y - 3, SIDEBAR_W - 1, SCREEN_H - (BTN_RANGE_Y - 3), sBg);

    uint16_t rBg = highlightRange ? _palette.sweep3 : ((_activeTheme == THEME_NIGHT) ? 0x2000 : COL_BTN_BG);
    _tft.fillRoundRect(BTN_RANGE_X, BTN_RANGE_Y, BTN_RANGE_W, BTN_RANGE_H, 4, rBg);
    _tft.drawRoundRect(BTN_RANGE_X, BTN_RANGE_Y, BTN_RANGE_W, BTN_RANGE_H, 4, _palette.gridOuter);

    char rLabel[16];
    float rVal = displayDistance(static_cast<float>(settings.radiusNm), settings.units);
    snprintf(rLabel, sizeof(rLabel), "%.0f %s", rVal, distUnitLabel(settings.units));
    _tft.setTextDatum(MC_DATUM);
    _tft.setTextColor(_palette.sweepLead, rBg);
    _tft.drawString(rLabel, BTN_RANGE_X + BTN_RANGE_W / 2, BTN_RANGE_Y + BTN_RANGE_H / 2 + 1, 2);

    // Compact CFG button (left)
    uint16_t cBg = highlightCfg ? dCol : baseBtn;
    _tft.fillRoundRect(BTN_CFG_X, BTN_CFG_Y, BTN_CFG_W, BTN_CFG_H, 4, cBg);
    _tft.drawRoundRect(BTN_CFG_X, BTN_CFG_Y, BTN_CFG_W, BTN_CFG_H, 4, dCol);
    drawGearIcon(BTN_CFG_X + 11, BTN_CFG_Y + BTN_CFG_H / 2, (_activeTheme == THEME_NIGHT) ? 0xF800 : COL_WHITE, cBg);
    _tft.setTextDatum(ML_DATUM);
    _tft.setTextColor((_activeTheme == THEME_NIGHT) ? 0xF800 : COL_WHITE, cBg);
    _tft.drawString(L.cfg, BTN_CFG_X + 21, BTN_CFG_Y + BTN_CFG_H / 2 + 1, 1);

    // Larger 1-Tap Mute/Unmute button (right)
    uint16_t mBg = isMuted ? 0x4000 : baseBtn;
    _tft.fillRoundRect(BTN_MUTE_X, BTN_MUTE_Y, BTN_MUTE_W, BTN_MUTE_H, 4, mBg);
    _tft.drawRoundRect(BTN_MUTE_X, BTN_MUTE_Y, BTN_MUTE_W, BTN_MUTE_H, 4, isMuted ? COL_ERROR : dCol);
    drawMuteIcon(BTN_MUTE_X + BTN_MUTE_W / 2, BTN_MUTE_Y + BTN_MUTE_H / 2,
                 isMuted, (settings.audioEnabled ? _palette.sweepLead : COL_TEXT_DIM), mBg);
}

void RadarUI::drawAgeLineOnly(const RadarSnapshot& snapshot, const AppSettings& settings,
                              uint32_t nowMs, bool isStale) {
    const LangStrings& L = i18n(settings.language);
    uint16_t sBg = sidebarBg();
    int16_t sx = SIDEBAR_X + 5;
    _tft.fillRect(sx, 57, SIDEBAR_W - 8, 11, sBg);
    _tft.setTextDatum(TL_DATUM);
    char ageBuf[24];
    if (snapshot.status == NET_DEMO) {
        strlcpy(ageBuf, "SIMULATED", sizeof(ageBuf));
        _tft.setTextColor(COL_WARN, sBg);
    } else if (snapshot.lastUpdateMs > 0) {
        uint32_t ageSec = (nowMs - snapshot.lastUpdateMs) / 1000UL;
        if (isStale) {
            snprintf(ageBuf, sizeof(ageBuf), "%s %lus", L.stale, static_cast<unsigned long>(ageSec));
            _tft.setTextColor(COL_WARN, sBg);
        } else {
            snprintf(ageBuf, sizeof(ageBuf), "UPD %lus", static_cast<unsigned long>(ageSec));
            _tft.setTextColor(COL_TEXT_DIM, sBg);
        }
    } else {
        strlcpy(ageBuf, L.waiting, sizeof(ageBuf));
        _tft.setTextColor(COL_TEXT_DIM, sBg);
    }
    _tft.drawString(ageBuf, sx, 59, 1);
}

void RadarUI::drawSidebar(const RadarSnapshot& snapshot, const AppSettings& settings,
                          bool quietActive, bool sdMounted, uint32_t nowMs, bool proxActive, bool isStale) {
    const LangStrings& L = i18n(settings.language);
    uint16_t sBg = sidebarBg();
    uint16_t dCol = dividerCol();
    uint16_t fgMain = (_activeTheme == THEME_NIGHT) ? 0xF800 : COL_WHITE;
    _tft.fillRect(SIDEBAR_X + 1, 0, SIDEBAR_W - 1, BTN_RANGE_Y - 3, sBg);
    _tft.drawFastVLine(SIDEBAR_X, 0, SCREEN_H, dCol);

    _tft.setTextDatum(TL_DATUM);
    _tft.setTextColor(_palette.sweepLead, sBg);
    _tft.drawString(L.radar, SIDEBAR_X + 5, 6, 1);

    drawWifiBars(SCREEN_W - 29, 5, snapshot.wifiRssi, snapshot.status);

    uint16_t dotCol = COL_TEXT_DIM;
    switch (snapshot.status) {
        case NET_OK:           dotCol = isStale ? COL_WARN : _palette.sweepLead; break;
        case NET_DEMO:
        case NET_CONNECTING:
        case NET_NO_LOCATION:
        case NET_RATE_LIMITED: dotCol = COL_WARN;  break;
        case NET_WIFI_ERROR:
        case NET_HTTP_ERROR:
        case NET_JSON_ERROR:   dotCol = COL_ERROR; break;
        default:               break;
    }
    _tft.fillCircle(SCREEN_W - 9, 9, 4, dotCol);

    char countBuf[24];
    if (snapshot.watchCount > 0) {
        snprintf(countBuf, sizeof(countBuf), "%u AC %uW", snapshot.count, snapshot.watchCount);
    } else if (snapshot.totalInRange > snapshot.count) {
        snprintf(countBuf, sizeof(countBuf), "%u/%u AC", snapshot.count, snapshot.totalInRange);
    } else if (snapshot.milCount > 0) {
        snprintf(countBuf, sizeof(countBuf), "%u AC %uM", snapshot.count, snapshot.milCount);
    } else {
        snprintf(countBuf, sizeof(countBuf), "%u AC %s%s", snapshot.count,
                 sourceBadge(settings.sourceMode, snapshot.status, snapshot.activeFeed), sdMounted ? " SD" : "");
    }
    _tft.setTextColor(fgMain, sBg);
    _tft.drawString(countBuf, SIDEBAR_X + 5, 19, 1);
    _tft.drawFastHLine(SIDEBAR_X + 4, 31, SIDEBAR_W - 8, dCol);

    const AircraftData* locked = nullptr;
    if (_hasLock) {
        for (uint16_t i = 0; i < snapshot.count; ++i) {
            if (strcmp(snapshot.aircraft[i].hex, _lockedHex) == 0) {
                locked = &snapshot.aircraft[i];
                break;
            }
        }
    }

    int16_t sx = SIDEBAR_X + 5;
    if (locked != nullptr) {
        bool isMil = (locked->dbFlags & DBFLAG_MILITARY) != 0;
        uint16_t csCol = locked->emergency ? COL_EMERGENCY
                        : locked->watched  ? COL_WATCHED
                        : isMil            ? COL_MILITARY
                                           : COL_LOCKED;
        _tft.setTextColor(csCol, sBg);
        _tft.drawString(locked->callsign, sx, 34, 2);

        char line2[24];
        bool infoMatches = (snapshot.route.fetched && snapshot.route.found &&
                            ((snapshot.route.hex[0] != '\0' && strcmp(snapshot.route.hex, locked->hex) == 0) ||
                             strcmp(snapshot.route.callsign, locked->callsign) == 0));

        if (locked->emergency) {
            snprintf(line2, sizeof(line2), "SQK %s!", locked->squawk[0] ? locked->squawk : "EMG");
            _tft.setTextColor(COL_EMERGENCY, sBg);
        } else if (infoMatches && !snapshot.route.isAircraftFallback) {
            snprintf(line2, sizeof(line2), "%s>%s %s",
                     snapshot.route.origin, snapshot.route.dest, locked->type);
            _tft.setTextColor(_palette.sweepLead, sBg);
        } else if (infoMatches && snapshot.route.model[0] != '\0') {
            strlcpy(line2, snapshot.route.model, 14);
            _tft.setTextColor(isMil ? COL_MILITARY : _palette.sweepLead, sBg);
        } else if (isMil) {
            snprintf(line2, sizeof(line2), "MIL %s", locked->type[0] ? locked->type : locked->hex);
            _tft.setTextColor(COL_MILITARY, sBg);
        } else if (locked->type[0] != '\0') {
            snprintf(line2, sizeof(line2), "%s %s", locked->type, locked->hex);
            _tft.setTextColor(COL_TEXT_DIM, sBg);
        } else {
            snprintf(line2, sizeof(line2), "HEX %s", locked->hex);
            _tft.setTextColor(COL_TEXT_DIM, sBg);
        }
        _tft.drawString(line2, sx, 52, 1);

        if (locked->watched) {
            _tft.setTextColor(COL_WATCHED, sBg);
            _tft.drawString("WATCH MATCH", sx, 62, 1);
        } else if (infoMatches && snapshot.route.airline[0] != '\0') {
            char airlineShort[14];
            strlcpy(airlineShort, snapshot.route.airline, sizeof(airlineShort));
            _tft.setTextColor(COL_TEXT_DIM, sBg);
            _tft.drawString(airlineShort, sx, 62, 1);
        } else if (locked->squawk[0] != '\0') {
            char sqkLine[16];
            snprintf(sqkLine, sizeof(sqkLine), "SQK %s%s", locked->squawk, isMil ? " MIL" : "");
            _tft.setTextColor(isMil ? COL_MILITARY : COL_TEXT_DIM, sBg);
            _tft.drawString(sqkLine, sx, 62, 1);
        }
        _tft.drawFastHLine(SIDEBAR_X + 4, 72, SIDEBAR_W - 8, COL_BORDER);

        char val[24];
        if (_detailPage == 2) {
            // Page 3/3: Aircraft Type, Category, Flags & Exact Position (spacious, zero overlap!)
            _tft.setTextColor(COL_TEXT_DIM, sBg);
            _tft.drawString("TYPE / CAT", sx, 76, 1);
            snprintf(val, sizeof(val), "%s %s", locked->type[0] ? locked->type : "--", categoryLabel(locked->category));
            _tft.setTextColor(COL_ALT_CRUISE, sBg);
            _tft.drawString(val, sx, 87, 1);

            _tft.setTextColor(COL_TEXT_DIM, sBg);
            _tft.drawString("FLAGS", sx, 102, 1);
            val[0] = '\0';
            if (locked->emergency)                    strlcat(val, "EMG ", sizeof(val));
            if (locked->watched)                      strlcat(val, "WTC ", sizeof(val));
            if (locked->dbFlags & DBFLAG_MILITARY)    strlcat(val, "MIL ", sizeof(val));
            if (locked->dbFlags & DBFLAG_INTERESTING) strlcat(val, "GOV", sizeof(val));
            if (val[0] == '\0') strlcpy(val, "CIVIL", sizeof(val));
            _tft.setTextColor(locked->emergency ? COL_EMERGENCY : fgMain, sBg);
            _tft.drawString(val, sx, 113, 1);

            _tft.setTextColor(COL_TEXT_DIM, sBg);
            _tft.drawString("LAT / LON", sx, 128, 1);
            snprintf(val, sizeof(val), "%.2f,%.2f", locked->lat, locked->lon);
            _tft.setTextColor(fgMain, sBg);
            _tft.drawString(val, sx, 139, 1);
        } else if (_detailPage == 1) {
            // Page 2/3: Heading, Squawk & Identifiers (cleanly spaced above nav bar!)
            _tft.setTextColor(COL_TEXT_DIM, sBg);
            _tft.drawString(L.hdgVs, sx, 76, 1);
            if (locked->hasHeading) snprintf(val, sizeof(val), "%03.0fd %+d", locked->headingDeg, static_cast<int>(locked->vertRateFpm));
            else snprintf(val, sizeof(val), "--- %+d", static_cast<int>(locked->vertRateFpm));
            _tft.setTextColor(fgMain, sBg);
            _tft.drawString(val, sx, 87, 1);

            _tft.setTextColor(COL_TEXT_DIM, sBg);
            _tft.drawString("SQUAWK", sx, 102, 1);
            snprintf(val, sizeof(val), "%s%s",
                     locked->squawk[0] ? locked->squawk : "----",
                     locked->emergency ? " EMG!" : "");
            _tft.setTextColor(locked->emergency ? COL_EMERGENCY : fgMain, sBg);
            _tft.drawString(val, sx, 113, 1);

            _tft.setTextColor(COL_TEXT_DIM, sBg);
            _tft.drawString("REG / HEX", sx, 128, 1);
            snprintf(val, sizeof(val), "%s %s", locked->reg[0] ? locked->reg : "--", locked->hex);
            _tft.setTextColor(fgMain, sBg);
            _tft.drawString(val, sx, 139, 1);
        } else {
            // Page 1/3: Primary Flight Telemetry (Dist/Brg, Alt/VS, Speed — zero clutter!)
            int16_t ry = 76;
            uint8_t dm = settings.detailMask;

            if (dm & DTL_DIST_BRG) {
                _tft.setTextColor(COL_TEXT_DIM, sBg);
                if (locked->approaching && locked->cpaEtaSec > 0) {
                    char cpaHdr[22];
                    snprintf(cpaHdr, sizeof(cpaHdr), "CPA %.1f %um%02us",
                             displayDistance(locked->cpaDistNm, settings.units),
                             locked->cpaEtaSec / 60, locked->cpaEtaSec % 60);
                    _tft.drawString(cpaHdr, sx, ry, 1);
                } else {
                    _tft.drawString(locked->approaching ? L.distBrgIn : L.distBrg, sx, ry, 1);
                }
                snprintf(val, sizeof(val), "%.1f%s %03.0fd",
                         displayDistance(locked->distanceNm, settings.units),
                         distUnitLower(settings.units),
                         locked->bearingDeg);
                _tft.setTextColor(locked->approaching ? _palette.sweepLead : fgMain, sBg);
                _tft.drawString(val, sx, ry + 11, 1);
                ry += 26;
            }
            if ((dm & DTL_ALT_VS) && ry <= 130) {
                _tft.setTextColor(COL_TEXT_DIM, sBg);
                _tft.drawString(L.alt, sx, ry, 1);
                if (locked->onGround) strlcpy(val, L.ground, sizeof(val));
                else formatAltitude(locked->altitudeFt, val, sizeof(val));
                uint16_t altCol = altitudeColor(*locked, false);
                _tft.setTextColor(altCol, sBg);
                _tft.drawString(val, sx, ry + 11, 1);
                if (!locked->onGround) drawTriangleArrow(_tft, SCREEN_W - 10, ry + 10, locked->vertRateFpm, altCol);
                ry += 26;
            }
            if ((dm & DTL_SPEED) && ry <= 132) {
                _tft.setTextColor(COL_TEXT_DIM, sBg);
                _tft.drawString(L.spd, sx, ry, 1);
                snprintf(val, sizeof(val), "%.0f %s",
                         displaySpeed(locked->speedKt, settings.units),
                         speedUnitLower(settings.units));
                _tft.setTextColor(fgMain, sBg);
                _tft.drawString(val, sx, ry + 11, 1);
            }
        }

        // Clean 3-button nav bar at y=159..174: [1/3] [+] [X]
        char pgBtn[8];
        snprintf(pgBtn, sizeof(pgBtn), "%u/3", static_cast<unsigned>(_detailPage + 1));
        uint16_t nbBg = (_activeTheme == THEME_NIGHT) ? 0x2000 : COL_BTN_CFG_BG;
        _tft.fillRoundRect(SIDEBAR_X + 4, 159, 32, 15, 3, nbBg);
        _tft.drawRoundRect(SIDEBAR_X + 4, 159, 32, 15, 3, _palette.gridOuter);
        _tft.setTextDatum(MC_DATUM);
        _tft.setTextColor(_palette.sweepLead, nbBg);
        _tft.drawString(pgBtn, SIDEBAR_X + 20, 167, 1);

        _tft.fillRoundRect(SIDEBAR_X + 39, 159, 20, 15, 3, nbBg);
        _tft.drawRoundRect(SIDEBAR_X + 39, 159, 20, 15, 3, _palette.sweepLead);
        _tft.setTextColor(COL_WHITE, nbBg);
        _tft.drawString("+", SIDEBAR_X + 49, 167, 1);

        _tft.fillRoundRect(SIDEBAR_X + 62, 159, 20, 15, 3, 0x4000);
        _tft.drawRoundRect(SIDEBAR_X + 62, 159, 20, 15, 3, COL_ERROR);
        _tft.setTextColor(COL_WHITE, 0x4000);
        _tft.drawString("X", SIDEBAR_X + 72, 167, 1);
        _tft.setTextDatum(TL_DATUM);
    } else if (_hasLock) {
        _tft.setTextColor(COL_WARN, sBg);
        _tft.drawString(_lockedCallsign, sx, 40, 2);
        _tft.setTextColor(COL_TEXT_DIM, sBg);
        _tft.drawString(L.holding, sx, 64, 1);
    } else {
        const char* statusText = "IDLE";
        uint16_t statusCol = COL_TEXT_DIM;
        char httpBuf[16];
        switch (snapshot.status) {
            case NET_OK:           statusText = isStale ? L.stale : L.live; statusCol = isStale ? COL_WARN : _palette.sweepLead; break;
            case NET_DEMO:         statusText = L.demo;   statusCol = COL_WARN;  break;
            case NET_CONNECTING:   statusText = L.sync;   statusCol = COL_WARN;  break;
            case NET_NO_LOCATION:  statusText = L.noLoc;  statusCol = COL_WARN;  break;
            case NET_WIFI_ERROR:   statusText = L.noWifi; statusCol = COL_ERROR; break;
            case NET_HTTP_ERROR:
                snprintf(httpBuf, sizeof(httpBuf), "HTTP %d", snapshot.lastHttpCode);
                statusText = httpBuf;
                statusCol = COL_ERROR;
                break;
            case NET_JSON_ERROR:   statusText = "JSON ERR"; statusCol = COL_ERROR; break;
            case NET_RATE_LIMITED: statusText = "HTTP 429"; statusCol = COL_WARN;  break;
            default:               break;
        }
        _tft.setTextColor(statusCol, sBg);
        _tft.drawString(statusText, sx, 38, 2);

        drawAgeLineOnly(snapshot, settings, nowMs, isStale);

        if (snapshot.closestAirborneIdx >= 0 && snapshot.closestAirborneIdx < static_cast<int16_t>(snapshot.count)) {
            const AircraftData& nearest = snapshot.aircraft[snapshot.closestAirborneIdx];
            _tft.drawFastHLine(SIDEBAR_X + 4, 72, SIDEBAR_W - 8, proxActive ? _palette.proxRing : dCol);
            _tft.setTextColor(proxActive ? _palette.proxRing : COL_TEXT_DIM, sBg);
            _tft.drawString(proxActive ? L.proxAlert : L.nearest, sx, 78, 1);
            _tft.setTextColor(altitudeColor(nearest, false), sBg);
            _tft.drawString(nearest.callsign, sx, 90, 1);

            char nDist[24];
            snprintf(nDist, sizeof(nDist), "%.1f%s%s",
                     displayDistance(nearest.distanceNm, settings.units),
                     distUnitLower(settings.units),
                     nearest.approaching ? " IN" : "");
            _tft.setTextColor(fgMain, sBg);
            _tft.drawString(nDist, sx, 102, 1);
        }

        _tft.drawFastHLine(SIDEBAR_X + 4, 118, SIDEBAR_W - 8, dCol);
        _tft.fillCircle(sx + 3, 127, 2, COL_ALT_LOW);
        _tft.setTextColor(COL_TEXT_DIM, sBg);
        _tft.drawString("<5k", sx + 9, 124, 1);
        _tft.fillCircle(sx + 40, 127, 2, COL_ALT_CLIMB);
        _tft.drawString("<15k", sx + 46, 124, 1);

        _tft.fillCircle(sx + 3, 138, 2, COL_ALT_MID);
        _tft.drawString("<28k", sx + 9, 135, 1);
        _tft.fillCircle(sx + 40, 138, 2, COL_ALT_CRUISE);
        _tft.drawString("<38k", sx + 46, 135, 1);

        _tft.fillCircle(sx + 3, 149, 2, COL_ALT_HIGH);
        _tft.drawString("38k+", sx + 9, 146, 1);
        _tft.fillRect(sx + 38, 147, 5, 5, COL_MILITARY);
        _tft.drawString("MIL", sx + 46, 146, 1);

        if (snapshot.metar.valid) {
            uint16_t catCol = (_activeTheme == THEME_NIGHT) ? 0xF800 : _palette.sweepLead;
            const char* plain = "CLEAR";
            if (strcmp(snapshot.metar.fltCat, "MVFR") == 0)      { plain = "CLOUDY";  if (_activeTheme != THEME_NIGHT) catCol = COL_ALT_CRUISE; }
            else if (strcmp(snapshot.metar.fltCat, "IFR") == 0)  { plain = "LOW VIS"; if (_activeTheme != THEME_NIGHT) catCol = COL_ERROR; }
            else if (strcmp(snapshot.metar.fltCat, "LIFR") == 0) { plain = "FOG/BAD"; if (_activeTheme != THEME_NIGHT) catCol = COL_ALT_HIGH; }
            char mLine1[22], mLine2[22];
            snprintf(mLine1, sizeof(mLine1), "%s %s", snapshot.metar.station, plain);
            if (snapshot.metar.windKt <= 0) {
                if (snapshot.metar.hasTemp) snprintf(mLine2, sizeof(mLine2), "CALM %dC ?", static_cast<int>(snapshot.metar.tempC));
                else                        strlcpy(mLine2, "CALM ?", sizeof(mLine2));
            } else if (snapshot.metar.hasTemp) {
                snprintf(mLine2, sizeof(mLine2), "%s/%dkt %dC",
                         snapshot.metar.windDir, static_cast<int>(snapshot.metar.windKt),
                         static_cast<int>(snapshot.metar.tempC));
            } else {
                snprintf(mLine2, sizeof(mLine2), "%s/%dkt",
                         snapshot.metar.windDir, static_cast<int>(snapshot.metar.windKt));
            }
            _tft.setTextColor(catCol, sBg);
            _tft.drawString(mLine1, sx, 158, 1);
            _tft.setTextColor(fgMain, sBg);
            _tft.drawString(mLine2, sx, 167, 1);
        } else {
            _tft.setTextColor(_palette.gridLabel, sBg);
            _tft.drawString(L.holdHint, sx, 162, 1);
        }
    }

    _lastCount       = snapshot.count;
    _lastRadiusNm    = settings.radiusNm;
    _lastUnits       = settings.units;
    _lastLang        = settings.language;
    _lastTheme       = _activeTheme;
    _lastFilter      = settings.altFilter;
    _lastLabelFmt    = settings.labelFormat;
    _lastDetailMask  = settings.detailMask;
    _lastDetailPage  = _detailPage;
    _lastMinAlt      = settings.minAltFt;
    _lastMaxAlt      = settings.maxAltFt;
    _lastRssi        = snapshot.wifiRssi;
    _lastStatus      = snapshot.status;
    _lastUpdateStamp = snapshot.lastUpdateMs;
    _lastMetarStamp  = snapshot.metar.lastFetchMs;
    _lastProxActive  = proxActive;
    _lastQuietActive = quietActive;
    _lastSdMounted   = sdMounted;
    strlcpy(_lastLockedHex, _lockedHex, sizeof(_lastLockedHex));
    snprintf(_lastInfoKey, sizeof(_lastInfoKey), "%s%s%s%d",
             snapshot.route.origin, snapshot.route.dest, snapshot.route.model,
             snapshot.route.found ? 1 : 0);
    _lastSidebarMs   = nowMs;
    _sidebarDirty    = false;
}

void RadarUI::render(const RadarSnapshot& snapshot, const AppSettings& settings,
                     bool quietActive, bool isMuted, bool sdMounted, uint32_t nowMs) {
    if (_lastFrameMs == 0) _lastFrameMs = nowMs;
    float dtSec = static_cast<float>(nowMs - _lastFrameMs) * 0.001f;
    if (dtSec > 0.25f) dtSec = 0.25f;
    _lastFrameMs = nowMs;

    _sweepAngleDeg += SWEEP_DEG_PER_SEC * dtSec;
    if (_sweepAngleDeg >= 360.0f) {
        _sweepAngleDeg -= 360.0f;
    }

    updateTrails(snapshot, settings);

    // Determine Heading-Up map rotation when a target is locked
    _mapRotationDeg = 0.0f;
    if (_hasLock) {
        bool stillPresent = false;
        for (uint16_t i = 0; i < snapshot.count; ++i) {
            if (strcmp(snapshot.aircraft[i].hex, _lockedHex) == 0) {
                stillPresent = true;
                _lockedLastSeenMs = nowMs;
                strlcpy(_lockedCallsign, snapshot.aircraft[i].callsign, sizeof(_lockedCallsign));
                // Record altitude sparkline sample on each new ADS-B poll
                if (snapshot.lastUpdateMs != _altHistStamp && !snapshot.aircraft[i].onGround) {
                    _altHistStamp = snapshot.lastUpdateMs;
                    if (_altHistCnt < 16) {
                        _altHist[_altHistCnt++] = snapshot.aircraft[i].altitudeFt;
                    } else {
                        memmove(_altHist, _altHist + 1, sizeof(_altHist[0]) * 15);
                        _altHist[15] = snapshot.aircraft[i].altitudeFt;
                    }
                }
                if (settings.headingUp && snapshot.aircraft[i].hasHeading && !snapshot.aircraft[i].onGround) {
                    _mapRotationDeg = snapshot.aircraft[i].headingDeg;
                }
                break;
            }
        }
        if (!stillPresent && (snapshot.status == NET_OK || snapshot.status == NET_DEMO) &&
            (nowMs - _lockedLastSeenMs) > LOCK_GRACE_MS) {
            clearSelection();
        }
    }

    drawRadarFrame(snapshot, settings, quietActive, nowMs);

    bool isStale = isDataStale(snapshot, settings, nowMs);
    bool proxActive = (settings.proxAlertNm > 0 &&
                       snapshot.closestAirborneIdx >= 0 &&
                       snapshot.closestAirborneIdx < static_cast<int16_t>(snapshot.count) &&
                       snapshot.aircraft[snapshot.closestAirborneIdx].distanceNm <= static_cast<float>(settings.proxAlertNm));

    char infoKey[24];
    snprintf(infoKey, sizeof(infoKey), "%s%s%s%d",
             snapshot.route.origin, snapshot.route.dest, snapshot.route.model,
             snapshot.route.found ? 1 : 0);

    bool needFullSidebar = _sidebarDirty ||
                           _lastCount != snapshot.count ||
                           _lastRadiusNm != settings.radiusNm ||
                           _lastUnits != settings.units ||
                           _lastLang != settings.language ||
                           _lastTheme != _activeTheme ||
                           _lastFilter != settings.altFilter ||
                           _lastLabelFmt != settings.labelFormat ||
                           _lastDetailMask != settings.detailMask ||
                           _lastDetailPage != _detailPage ||
                           _lastMinAlt != settings.minAltFt ||
                           _lastMaxAlt != settings.maxAltFt ||
                           _lastStatus != snapshot.status ||
                           _lastUpdateStamp != snapshot.lastUpdateMs ||
                           _lastMetarStamp != snapshot.metar.lastFetchMs ||
                           _lastProxActive != proxActive ||
                           _lastQuietActive != quietActive ||
                           _lastSdMounted != sdMounted ||
                           abs(static_cast<int>(_lastRssi) - static_cast<int>(snapshot.wifiRssi)) >= 8 ||
                           strcmp(_lastLockedHex, _lockedHex) != 0 ||
                           strcmp(_lastInfoKey, infoKey) != 0;

    if (needFullSidebar) {
        drawSidebar(snapshot, settings, quietActive, sdMounted, nowMs, proxActive, isStale);
    } else if (!_hasLock && (nowMs - _lastSidebarMs >= 1000UL)) {
        drawAgeLineOnly(snapshot, settings, nowMs, isStale);
        _lastSidebarMs = nowMs;
    }

    if (_buttonsDirty || _lastRadiusNm != settings.radiusNm ||
        _lastUnits != settings.units || _lastLang != settings.language || _lastMuted != isMuted) {
        _lastMuted = isMuted;
        drawButtons(settings, isMuted);
        _buttonsDirty = false;
    }
}

UiAction RadarUI::handleTouch(bool isLongPress, int16_t sx, int16_t sy,
                              const RadarSnapshot& snapshot, const AppSettings& settings, uint32_t nowMs) {
    if (isLongPress) {
        if (hitRect(sx, sy, BTN_RANGE_X - 2, BTN_RANGE_Y - 2, BTN_RANGE_W + 4, BTN_RANGE_H + 4)) {
            _sidebarDirty = true;
            return UI_ACTION_CYCLE_FILTER;
        }
        if (hitRect(sx, sy, BTN_CFG_X - 2, BTN_CFG_Y - 2, BTN_CFG_W + 2, BTN_CFG_H + 4)) {
            _sidebarDirty = true;
            _buttonsDirty = true;
            return UI_ACTION_CYCLE_THEME;
        }
        return UI_ACTION_NONE;
    }

    if (hitRect(sx, sy, HDR_UNITS_X, HDR_UNITS_Y, HDR_UNITS_W, HDR_UNITS_H)) {
        _sidebarDirty = true;
        _buttonsDirty = true;
        return UI_ACTION_TOGGLE_UNITS;
    }

    if (hitRect(sx, sy, BTN_RANGE_X - 2, BTN_RANGE_Y - 2, BTN_RANGE_W + 4, BTN_RANGE_H + 4)) {
        drawButtons(settings, _lastMuted, true, false);
        _sidebarDirty = true;
        _buttonsDirty = true;
        return UI_ACTION_CYCLE_RADIUS;
    }

    if (hitRect(sx, sy, BTN_CFG_X - 2, BTN_CFG_Y - 2, BTN_CFG_W + 2, BTN_CFG_H + 4)) {
        drawButtons(settings, _lastMuted, false, true);
        _sidebarDirty = true;
        _buttonsDirty = true;
        return UI_ACTION_OPEN_CONFIG;
    }

    if (hitRect(sx, sy, BTN_MUTE_X - 1, BTN_MUTE_Y - 2, BTN_MUTE_W + 3, BTN_MUTE_H + 4)) {
        _buttonsDirty = true;
        return UI_ACTION_TOGGLE_MUTE;
    }

    if (hitRect(sx, sy, RADAR_X, RADAR_Y, RADAR_SIZE, RADAR_SIZE)) {
        int16_t localX = sx - RADAR_X;
        int16_t localY = sy - RADAR_Y;
        _tapRippleX = localX;
        _tapRippleY = localY;
        _tapRippleUntilMs = nowMs + 320UL;

        // 1-tap Jump to Emergency Lock when pulsing top alert banner is visible!
        if (_activeEmgIdx >= 0 && _activeEmgIdx < static_cast<int16_t>(snapshot.count) && localY <= 20) {
            lockAircraft(snapshot.aircraft[_activeEmgIdx].hex, snapshot.aircraft[_activeEmgIdx].callsign, nowMs);
            return UI_ACTION_TARGET_SELECTED;
        }

        float scale = (settings.radiusNm > 0)
                          ? (static_cast<float>(RADAR_RADIUS_PX) / static_cast<float>(settings.radiusNm))
                          : 1.0f;

        // Generous 34px direct tap radius + smart lone-aircraft snap within 54px!
        int32_t bestDistSq = AIRCRAFT_TAP_RADIUS * AIRCRAFT_TAP_RADIUS;
        int bestIdx = -1;
        int snapCount = 0;
        int snapIdx = -1;
        int32_t snapMaxSq = AIRCRAFT_SNAP_RADIUS * AIRCRAFT_SNAP_RADIUS;

        for (uint16_t i = 0; i < snapshot.count; ++i) {
            if (!matchesFilter(snapshot.aircraft[i], settings)) continue;
            int16_t ax = 0, ay = 0;
            computeAircraftSpritePos(snapshot.aircraft[i], settings, snapshot.lastUpdateMs, nowMs, scale, ax, ay);
            int32_t dx = localX - ax;
            int32_t dy = localY - ay;
            int32_t dSq = dx * dx + dy * dy;
            if (dSq <= bestDistSq) {
                bestDistSq = dSq;
                bestIdx = static_cast<int>(i);
            }
            if (dSq <= snapMaxSq) {
                ++snapCount;
                snapIdx = static_cast<int>(i);
            }
        }

        if (bestIdx < 0 && snapCount == 1) {
            bestIdx = snapIdx;  // Only one plane near fingertip -> lock it reliably!
        }

        // Check if user tapped directly on an airport diamond (within 16px, closer than nearest plane)
        int32_t aptBestSq = 16 * 16;
        int aptHit = -1;
        float maxRSq = static_cast<float>(settings.radiusNm) * static_cast<float>(settings.radiusNm);
        for (size_t i = 0; i < MAX_AIRPORTS; ++i) {
            if (!_airports[i].valid) continue;
            if ((_airports[i].eastNm * _airports[i].eastNm + _airports[i].northNm * _airports[i].northNm) > maxRSq) continue;
            float rx = 0.0f, ry = 0.0f;
            rotatePoint(_airports[i].eastNm, _airports[i].northNm, rx, ry);
            int16_t ax = static_cast<int16_t>(RADAR_CX + rx * scale);
            int16_t ay = static_cast<int16_t>(RADAR_CY - ry * scale);
            int32_t dx = localX - ax;
            int32_t dy = localY - ay;
            int32_t dSq = dx * dx + dy * dy;
            if (dSq <= aptBestSq) {
                aptBestSq = dSq;
                aptHit = static_cast<int>(i);
            }
        }
        if (aptHit >= 0 && (bestIdx < 0 || aptBestSq < bestDistSq)) {
            _selAptIdx = static_cast<int8_t>(aptHit);
            return UI_ACTION_SHOW_AIRPORT;
        }

        if (bestIdx >= 0) {
            strlcpy(_lockedHex, snapshot.aircraft[bestIdx].hex, sizeof(_lockedHex));
            strlcpy(_lockedCallsign, snapshot.aircraft[bestIdx].callsign, sizeof(_lockedCallsign));
            _lockedLastSeenMs = nowMs;
            _detailPage = 0;
            _hasLock = true;
            _sidebarDirty = true;
            return UI_ACTION_TARGET_SELECTED;
        }

        if (_hasLock) {
            clearSelection();
            return UI_ACTION_TARGET_CLEARED;
        }
    }

    if (!_hasLock && snapshot.metar.valid && hitRect(sx, sy, SIDEBAR_X, 152, SIDEBAR_W, 24)) {
        return UI_ACTION_SHOW_WEATHER;
    }

    if (_hasLock && hitRect(sx, sy, SIDEBAR_X, 32, SIDEBAR_W, BTN_RANGE_Y - 34)) {
        // Explicit [X] closes, [+] or callsign header expands to FULL SCREEN, body cycles 1/3 -> 2/3 -> 3/3!
        if (hitRect(sx, sy, SIDEBAR_X + 60, 155, 26, 22)) {
            clearSelection();
            return UI_ACTION_TARGET_CLEARED;
        }
        if (hitRect(sx, sy, SIDEBAR_X + 37, 155, 23, 22) || sy < 70) {
            return UI_ACTION_EXPAND_TARGET;
        }
        _detailPage = static_cast<uint8_t>((_detailPage + 1) % 3);
        _sidebarDirty = true;
        return UI_ACTION_NONE;
    }

    return UI_ACTION_NONE;
}

void RadarUI::clearSelection() {
    _hasLock = false;
    _detailPage = 0;
    _altHistCnt = 0;
    _altHistStamp = 0;
    _lockedHex[0] = '\0';
    _lockedCallsign[0] = '\0';
    _sidebarDirty = true;
}
