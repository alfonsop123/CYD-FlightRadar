#include "settings.h"

#include <ArduinoJson.h>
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

uint8_t clampFpsCap(uint8_t fps) {
    if (fps <= 18) return 15;
    if (fps <= 26) return 24;
    return 30;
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
    s.language        = LANG_EN;
    s.pollIntervalSec = DEFAULT_POLL_SEC;
    s.fpsCap          = DEFAULT_FPS_CAP;
    s.theme           = THEME_GREEN;
    s.altFilter       = FILTER_ALL;
    s.minAltFt        = DEFAULT_ALT_MIN_FT;
    s.maxAltFt        = DEFAULT_ALT_MAX_FT;
    s.showTrails      = true;
    s.smoothMotion    = true;
    s.headingUp       = false;
    s.routeLookup     = true;
    s.proxAlertNm     = DEFAULT_PROX_ALERT_NM;
    s.autoBrightness  = false;
    s.brightness      = BL_DEFAULT_DUTY;
    s.ledAlerts       = true;
    s.audioEnabled    = false;
    s.alertMask       = ALERT_EMERGENCY | ALERT_WATCHLIST | ALERT_MILITARY | ALERT_PROXIMITY;
    s.watchlist[0]    = '\0';
    s.quietEnabled    = false;
    s.tzOffsetHours   = 0;
    s.quietStartHr    = DEFAULT_QUIET_START_HR;
    s.quietEndHr      = DEFAULT_QUIET_END_HR;
    s.quietMuteAudio  = true;
    s.quietAutoDim    = true;
    s.quietNightTheme = true;
    s.airportsStr[0]  = '\0';
    s.sdLogEnabled    = false;
    s.tsMinX          = TS_MINX;
    s.tsMaxX          = TS_MAXX;
    s.tsMinY          = TS_MINY;
    s.tsMaxY          = TS_MAXY;
    s.invertTouchX    = false;
    s.invertTouchY    = false;
    s.runTouchCalNext = false;
    s.demoMode        = false;
    s.configured      = false;
}

void load(AppSettings& s) {
    setDefaults(s);

    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) return;

    double lat = prefs.getDouble("lat", DEFAULT_LAT);
    double lon = prefs.getDouble("lon", DEFAULT_LON);
    s.homeLat = isValidCoord(lat, -90.0, 90.0) ? lat : DEFAULT_LAT;
    s.homeLon = isValidCoord(lon, -180.0, 180.0) ? lon : DEFAULT_LON;

    s.radiusNm = constrain(prefs.getUShort("radius", DEFAULT_RADIUS_NM), 5, 250);
    uint8_t src = prefs.getUChar("src", SOURCE_ADSB_FI);
    s.sourceMode = (src <= SOURCE_CUSTOM_URL) ? src : SOURCE_ADSB_FI;

    strlcpy(s.customUrl, prefs.getString("url", "").c_str(), sizeof(s.customUrl));
    s.invertColors = prefs.getBool("invert", CYD_DEFAULT_INVERT != 0);

    uint8_t rot = prefs.getUChar("rot", ROT_LANDSCAPE_RIGHT);
    s.rotation = (rot == ROT_LANDSCAPE_LEFT) ? ROT_LANDSCAPE_LEFT : ROT_LANDSCAPE_RIGHT;

    uint8_t units = prefs.getUChar("units", UNIT_NM);
    s.units = (units == UNIT_KM) ? UNIT_KM : UNIT_NM;

    uint8_t lang = prefs.getUChar("lang", LANG_EN);
    s.language = (lang < LANG_COUNT) ? lang : LANG_EN;

    s.pollIntervalSec = constrain(prefs.getUShort("poll", DEFAULT_POLL_SEC), MIN_POLL_SEC, MAX_POLL_SEC);
    s.fpsCap          = clampFpsCap(prefs.getUChar("fps", DEFAULT_FPS_CAP));

    uint8_t theme = prefs.getUChar("theme", THEME_GREEN);
    s.theme = (theme < THEME_COUNT) ? theme : THEME_GREEN;

    uint8_t flt = prefs.getUChar("filter", FILTER_ALL);
    s.altFilter = (flt < FILTER_COUNT) ? flt : FILTER_ALL;

    s.minAltFt = constrain(prefs.getInt("minalt", DEFAULT_ALT_MIN_FT), 0, 50000);
    s.maxAltFt = constrain(prefs.getInt("maxalt", DEFAULT_ALT_MAX_FT), 0, 50000);
    if (s.maxAltFt < s.minAltFt) s.maxAltFt = s.minAltFt;

    s.showTrails   = prefs.getBool("trails", true);
    s.smoothMotion = prefs.getBool("smooth", true);
    s.headingUp    = prefs.getBool("hdgup", false);
    s.routeLookup  = prefs.getBool("route", true);

    s.proxAlertNm    = constrain(prefs.getUShort("prox", DEFAULT_PROX_ALERT_NM), 0, 100);
    s.autoBrightness = prefs.getBool("autobl", false);
    s.brightness     = constrain(prefs.getUChar("bright", BL_DEFAULT_DUTY), BL_MIN_DUTY, BL_MAX_DUTY);

    s.ledAlerts   = prefs.getBool("led", true);
    s.audioEnabled = prefs.getBool("audio", false);
    s.alertMask    = prefs.getUChar("amask", ALERT_EMERGENCY | ALERT_WATCHLIST | ALERT_MILITARY | ALERT_PROXIMITY);
    strlcpy(s.watchlist, prefs.getString("watch", "").c_str(), sizeof(s.watchlist));

    s.quietEnabled    = prefs.getBool("qon", false);
    s.tzOffsetHours   = static_cast<int8_t>(constrain(static_cast<int>(prefs.getChar("tz", 0)), -12, 14));
    s.quietStartHr    = static_cast<uint8_t>(prefs.getUChar("qstart", DEFAULT_QUIET_START_HR) % 24);
    s.quietEndHr      = static_cast<uint8_t>(prefs.getUChar("qend", DEFAULT_QUIET_END_HR) % 24);
    s.quietMuteAudio  = prefs.getBool("qmute", true);
    s.quietAutoDim    = prefs.getBool("qdim", true);
    s.quietNightTheme = prefs.getBool("qnight", true);

    strlcpy(s.airportsStr, prefs.getString("apts", "").c_str(), sizeof(s.airportsStr));
    s.sdLogEnabled = prefs.getBool("sdlog", false);

    s.tsMinX       = static_cast<int16_t>(prefs.getShort("tsminx", TS_MINX));
    s.tsMaxX       = static_cast<int16_t>(prefs.getShort("tsmaxx", TS_MAXX));
    s.tsMinY       = static_cast<int16_t>(prefs.getShort("tsminy", TS_MINY));
    s.tsMaxY       = static_cast<int16_t>(prefs.getShort("tsmaxy", TS_MAXY));
    s.invertTouchX = prefs.getBool("invtx", false);
    s.invertTouchY = prefs.getBool("invty", false);
    s.demoMode     = prefs.getBool("demo", false);
    s.configured   = prefs.getBool("cfg", false);
    prefs.end();
}

void save(const AppSettings& s) {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        Serial.println("[settings] ERROR: failed to open NVS namespace");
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
    prefs.putUChar("lang", s.language);
    prefs.putUShort("poll", s.pollIntervalSec);
    prefs.putUChar("fps", s.fpsCap);
    prefs.putUChar("theme", s.theme);
    prefs.putUChar("filter", s.altFilter);
    prefs.putInt("minalt", s.minAltFt);
    prefs.putInt("maxalt", s.maxAltFt);
    prefs.putBool("trails", s.showTrails);
    prefs.putBool("smooth", s.smoothMotion);
    prefs.putBool("hdgup", s.headingUp);
    prefs.putBool("route", s.routeLookup);
    prefs.putUShort("prox", s.proxAlertNm);
    prefs.putBool("autobl", s.autoBrightness);
    prefs.putUChar("bright", s.brightness);
    prefs.putBool("led", s.ledAlerts);
    prefs.putBool("audio", s.audioEnabled);
    prefs.putUChar("amask", s.alertMask);
    prefs.putString("watch", s.watchlist);
    prefs.putBool("qon", s.quietEnabled);
    prefs.putChar("tz", static_cast<int8_t>(s.tzOffsetHours));
    prefs.putUChar("qstart", s.quietStartHr);
    prefs.putUChar("qend", s.quietEndHr);
    prefs.putBool("qmute", s.quietMuteAudio);
    prefs.putBool("qdim", s.quietAutoDim);
    prefs.putBool("qnight", s.quietNightTheme);
    prefs.putString("apts", s.airportsStr);
    prefs.putBool("sdlog", s.sdLogEnabled);
    prefs.putShort("tsminx", s.tsMinX);
    prefs.putShort("tsmaxx", s.tsMaxX);
    prefs.putShort("tsminy", s.tsMinY);
    prefs.putShort("tsmaxy", s.tsMaxY);
    prefs.putBool("invtx", s.invertTouchX);
    prefs.putBool("invty", s.invertTouchY);
    prefs.putBool("demo", s.demoMode);
    prefs.putBool("cfg", s.configured);
    prefs.end();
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

String toJson(const AppSettings& s) {
    JsonDocument doc;
    doc["version"]         = APP_VERSION;
    doc["homeLat"]         = s.homeLat;
    doc["homeLon"]         = s.homeLon;
    doc["radiusNm"]        = s.radiusNm;
    doc["sourceMode"]      = s.sourceMode;
    doc["customUrl"]       = s.customUrl;
    doc["invertColors"]    = s.invertColors;
    doc["rotation"]        = s.rotation;
    doc["units"]           = s.units;
    doc["language"]        = s.language;
    doc["pollIntervalSec"] = s.pollIntervalSec;
    doc["fpsCap"]          = s.fpsCap;
    doc["theme"]           = s.theme;
    doc["altFilter"]       = s.altFilter;
    doc["minAltFt"]        = s.minAltFt;
    doc["maxAltFt"]        = s.maxAltFt;
    doc["showTrails"]      = s.showTrails;
    doc["smoothMotion"]    = s.smoothMotion;
    doc["headingUp"]       = s.headingUp;
    doc["routeLookup"]     = s.routeLookup;
    doc["proxAlertNm"]     = s.proxAlertNm;
    doc["autoBrightness"]  = s.autoBrightness;
    doc["brightness"]      = s.brightness;
    doc["ledAlerts"]       = s.ledAlerts;
    doc["audioEnabled"]    = s.audioEnabled;
    doc["alertMask"]       = s.alertMask;
    doc["watchlist"]       = s.watchlist;
    doc["quietEnabled"]    = s.quietEnabled;
    doc["tzOffsetHours"]   = s.tzOffsetHours;
    doc["quietStartHr"]    = s.quietStartHr;
    doc["quietEndHr"]      = s.quietEndHr;
    doc["quietMuteAudio"]  = s.quietMuteAudio;
    doc["quietAutoDim"]    = s.quietAutoDim;
    doc["quietNightTheme"] = s.quietNightTheme;
    doc["airportsStr"]     = s.airportsStr;
    doc["sdLogEnabled"]    = s.sdLogEnabled;
    doc["tsMinX"]          = s.tsMinX;
    doc["tsMaxX"]          = s.tsMaxX;
    doc["tsMinY"]          = s.tsMinY;
    doc["tsMaxY"]          = s.tsMaxY;
    doc["invertTouchX"]    = s.invertTouchX;
    doc["invertTouchY"]    = s.invertTouchY;
    doc["demoMode"]        = s.demoMode;

    String out;
    serializeJsonPretty(doc, out);
    return out;
}

bool applyJson(AppSettings& s, const char* json) {
    if (!json || json[0] == '\0') return false;
    JsonDocument doc;
    if (deserializeJson(doc, json)) return false;

    if (doc["homeLat"].is<double>()) {
        double v = doc["homeLat"].as<double>();
        if (isValidCoord(v, -90.0, 90.0)) s.homeLat = v;
    }
    if (doc["homeLon"].is<double>()) {
        double v = doc["homeLon"].as<double>();
        if (isValidCoord(v, -180.0, 180.0)) s.homeLon = v;
    }
    if (doc["radiusNm"].is<int>())        s.radiusNm        = constrain(doc["radiusNm"].as<int>(), 5, 250);
    if (doc["sourceMode"].is<int>())      s.sourceMode      = constrain(doc["sourceMode"].as<int>(), 0, 2);
    if (doc["customUrl"].is<const char*>()) {
        const char* u = doc["customUrl"].as<const char*>();
        if (u && (u[0] == '\0' || strncasecmp(u, "http://", 7) == 0 || strncasecmp(u, "https://", 8) == 0)) {
            strlcpy(s.customUrl, u, sizeof(s.customUrl));
        }
    }
    if (doc["invertColors"].is<bool>())   s.invertColors    = doc["invertColors"].as<bool>();
    if (doc["rotation"].is<int>())        s.rotation        = (doc["rotation"].as<int>() == ROT_LANDSCAPE_LEFT) ? ROT_LANDSCAPE_LEFT : ROT_LANDSCAPE_RIGHT;
    if (doc["units"].is<int>())           s.units           = (doc["units"].as<int>() == UNIT_KM) ? UNIT_KM : UNIT_NM;
    if (doc["language"].is<int>())        s.language        = constrain(doc["language"].as<int>(), 0, LANG_COUNT - 1);
    if (doc["pollIntervalSec"].is<int>()) s.pollIntervalSec = constrain(doc["pollIntervalSec"].as<int>(), MIN_POLL_SEC, MAX_POLL_SEC);
    if (doc["fpsCap"].is<int>())          s.fpsCap          = clampFpsCap(static_cast<uint8_t>(doc["fpsCap"].as<int>()));
    if (doc["theme"].is<int>())           s.theme           = constrain(doc["theme"].as<int>(), 0, THEME_COUNT - 1);
    if (doc["altFilter"].is<int>())       s.altFilter       = constrain(doc["altFilter"].as<int>(), 0, FILTER_COUNT - 1);
    if (doc["minAltFt"].is<int>())        s.minAltFt        = constrain(doc["minAltFt"].as<int>(), 0, 50000);
    if (doc["maxAltFt"].is<int>())        s.maxAltFt        = constrain(doc["maxAltFt"].as<int>(), 0, 50000);
    if (s.maxAltFt < s.minAltFt)          s.maxAltFt        = s.minAltFt;
    if (doc["showTrails"].is<bool>())     s.showTrails      = doc["showTrails"].as<bool>();
    if (doc["smoothMotion"].is<bool>())   s.smoothMotion    = doc["smoothMotion"].as<bool>();
    if (doc["headingUp"].is<bool>())      s.headingUp       = doc["headingUp"].as<bool>();
    if (doc["routeLookup"].is<bool>())    s.routeLookup     = doc["routeLookup"].as<bool>();
    if (doc["proxAlertNm"].is<int>())     s.proxAlertNm     = constrain(doc["proxAlertNm"].as<int>(), 0, 100);
    if (doc["autoBrightness"].is<bool>()) s.autoBrightness  = doc["autoBrightness"].as<bool>();
    if (doc["brightness"].is<int>())      s.brightness      = constrain(doc["brightness"].as<int>(), BL_MIN_DUTY, BL_MAX_DUTY);
    if (doc["ledAlerts"].is<bool>())      s.ledAlerts       = doc["ledAlerts"].as<bool>();
    if (doc["audioEnabled"].is<bool>())   s.audioEnabled    = doc["audioEnabled"].as<bool>();
    if (doc["alertMask"].is<int>())       s.alertMask       = static_cast<uint8_t>(doc["alertMask"].as<int>() & 0x3F);
    if (doc["watchlist"].is<const char*>()) strlcpy(s.watchlist, doc["watchlist"].as<const char*>(), sizeof(s.watchlist));
    if (doc["quietEnabled"].is<bool>())   s.quietEnabled    = doc["quietEnabled"].as<bool>();
    if (doc["tzOffsetHours"].is<int>())   s.tzOffsetHours   = static_cast<int8_t>(constrain(doc["tzOffsetHours"].as<int>(), -12, 14));
    if (doc["quietStartHr"].is<int>())    s.quietStartHr    = static_cast<uint8_t>(constrain(doc["quietStartHr"].as<int>(), 0, 23));
    if (doc["quietEndHr"].is<int>())      s.quietEndHr      = static_cast<uint8_t>(constrain(doc["quietEndHr"].as<int>(), 0, 23));
    if (doc["quietMuteAudio"].is<bool>()) s.quietMuteAudio  = doc["quietMuteAudio"].as<bool>();
    if (doc["quietAutoDim"].is<bool>())   s.quietAutoDim    = doc["quietAutoDim"].as<bool>();
    if (doc["quietNightTheme"].is<bool>())s.quietNightTheme = doc["quietNightTheme"].as<bool>();
    if (doc["airportsStr"].is<const char*>()) strlcpy(s.airportsStr, doc["airportsStr"].as<const char*>(), sizeof(s.airportsStr));
    if (doc["sdLogEnabled"].is<bool>())   s.sdLogEnabled    = doc["sdLogEnabled"].as<bool>();
    if (doc["tsMinX"].is<int>())          s.tsMinX          = static_cast<int16_t>(constrain(doc["tsMinX"].as<int>(), 0, 4095));
    if (doc["tsMaxX"].is<int>())          s.tsMaxX          = static_cast<int16_t>(constrain(doc["tsMaxX"].as<int>(), 0, 4095));
    if (doc["tsMinY"].is<int>())          s.tsMinY          = static_cast<int16_t>(constrain(doc["tsMinY"].as<int>(), 0, 4095));
    if (doc["tsMaxY"].is<int>())          s.tsMaxY          = static_cast<int16_t>(constrain(doc["tsMaxY"].as<int>(), 0, 4095));
    if (doc["invertTouchX"].is<bool>())   s.invertTouchX    = doc["invertTouchX"].as<bool>();
    if (doc["invertTouchY"].is<bool>())   s.invertTouchY    = doc["invertTouchY"].as<bool>();
    if (doc["demoMode"].is<bool>())       s.demoMode        = doc["demoMode"].as<bool>();

    s.configured = true;
    return true;
}

} // namespace SettingsStore
