#include "settings.h"

#include <Preferences.h>
#include <cmath>
#include <cstring>

namespace {

constexpr const char* NVS_NAMESPACE = "flightradar";
constexpr uint16_t RADIUS_STEPS[] = {10, 25, 50, 100, 150, 250};
constexpr size_t RADIUS_STEP_COUNT = sizeof(RADIUS_STEPS) / sizeof(RADIUS_STEPS[0]);

bool isValidCoord(double val, double minVal, double maxVal) {
    return std::isfinite(val) && val >= minVal && val <= maxVal;
}

} // namespace

namespace SettingsStore {

void setDefaults(AppSettings& s) {
    memset(&s, 0, sizeof(s));
    s.homeLat         = DEFAULT_LAT;
    s.homeLon         = DEFAULT_LON;
    s.radiusNm        = DEFAULT_RADIUS_NM;
    s.sourceMode      = SOURCE_ADSB_FI;
    s.customUrl[0]    = '\0';
    s.invertColors    = (CYD_DEFAULT_INVERT != 0);
    s.rotation        = ROT_LANDSCAPE_RIGHT;
    s.units           = UNIT_NM;
    s.pollIntervalSec = DEFAULT_POLL_SEC;
    s.configured      = false;
}

void load(AppSettings& s) {
    setDefaults(s);

    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) {
        // Fresh NVS partition (first boot): keep defaults.
        return;
    }

    double lat = prefs.getDouble("lat", DEFAULT_LAT);
    double lon = prefs.getDouble("lon", DEFAULT_LON);
    s.homeLat = isValidCoord(lat, -90.0, 90.0) ? lat : DEFAULT_LAT;
    s.homeLon = isValidCoord(lon, -180.0, 180.0) ? lon : DEFAULT_LON;

    uint16_t rad = prefs.getUShort("radius", DEFAULT_RADIUS_NM);
    if (rad < 5) rad = 5;
    if (rad > 250) rad = 250;
    s.radiusNm = rad;

    uint8_t src = prefs.getUChar("src", SOURCE_ADSB_FI);
    s.sourceMode = (src <= SOURCE_CUSTOM_URL) ? src : SOURCE_ADSB_FI;

    String url = prefs.getString("url", "");
    strlcpy(s.customUrl, url.c_str(), sizeof(s.customUrl));

    s.invertColors = prefs.getBool("invert", CYD_DEFAULT_INVERT != 0);

    uint8_t rot = prefs.getUChar("rot", ROT_LANDSCAPE_RIGHT);
    s.rotation = (rot == ROT_LANDSCAPE_LEFT) ? ROT_LANDSCAPE_LEFT : ROT_LANDSCAPE_RIGHT;

    uint8_t units = prefs.getUChar("units", UNIT_NM);
    s.units = (units == UNIT_KM) ? UNIT_KM : UNIT_NM;

    uint16_t poll = prefs.getUShort("poll", DEFAULT_POLL_SEC);
    if (poll < MIN_POLL_SEC) poll = MIN_POLL_SEC;
    if (poll > MAX_POLL_SEC) poll = MAX_POLL_SEC;
    s.pollIntervalSec = poll;

    s.configured = prefs.getBool("cfg", false);
    prefs.end();
}

void save(const AppSettings& s) {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        Serial.println("[settings] ERROR: failed to open NVS namespace for writing");
        return;
    }

    prefs.putDouble("lat", s.homeLat);
    prefs.putDouble("lon", s.homeLon);
    prefs.putUShort("radius", s.radiusNm);
    prefs.putUChar("src", s.sourceMode);
    prefs.putString("url", s.customUrl);
    prefs.putBool("invert", s.invertColors);
    prefs.putUChar("rot", s.rotation);
    prefs.putUChar("units", s.units);
    prefs.putUShort("poll", s.pollIntervalSec);
    prefs.putBool("cfg", s.configured);
    prefs.end();

    Serial.printf("[settings] Saved: lat=%.4f lon=%.4f r=%unm src=%u inv=%d rot=%u units=%u poll=%us\n",
                  s.homeLat, s.homeLon, s.radiusNm, s.sourceMode,
                  s.invertColors ? 1 : 0, s.rotation, s.units, s.pollIntervalSec);
}

void clearAll() {
    Preferences prefs;
    if (prefs.begin(NVS_NAMESPACE, false)) {
        prefs.clear();
        prefs.end();
    }
}

bool hasValidLocation(const AppSettings& s) {
    if (!isValidCoord(s.homeLat, -90.0, 90.0) || !isValidCoord(s.homeLon, -180.0, 180.0)) {
        return false;
    }
    return (fabs(s.homeLat) >= 0.0001 || fabs(s.homeLon) >= 0.0001);
}

uint16_t nextRadiusNm(uint16_t currentNm) {
    for (size_t i = 0; i < RADIUS_STEP_COUNT; ++i) {
        if (currentNm < RADIUS_STEPS[i]) {
            return RADIUS_STEPS[i];
        }
    }
    return RADIUS_STEPS[0];
}

} // namespace SettingsStore
