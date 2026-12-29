#include "adsb_client.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <cmath>
#include <cstring>
#include <strings.h>

#include "settings.h"

namespace {

constexpr double DEG_TO_RAD_D = 0.017453292519943295;
constexpr double RAD_TO_DEG_D = 57.29577951308232;
constexpr float  MAX_SEEN_POS_SEC = 120.0f;

SemaphoreHandle_t s_mutex = nullptr;
TaskHandle_t      s_taskHandle = nullptr;
AppSettings       s_activeSettings;
RadarSnapshot     s_snapshot;
RadarSnapshot     s_workSnapshot;  // Accessed only from Core 0 fetch task
volatile bool     s_paused = false;

void trimCopy(char* dst, size_t dstSize, const char* src) {
    if (!dst || dstSize == 0) return;
    dst[0] = '\0';
    if (!src) return;

    // Skip leading whitespace
    while (*src == ' ' || *src == '\t' || *src == '\r' || *src == '\n') {
        ++src;
    }

    size_t len = 0;
    while (*src && len + 1 < dstSize) {
        dst[len++] = *src++;
    }
    // Trim trailing whitespace
    while (len > 0 && (dst[len - 1] == ' ' || dst[len - 1] == '\t' ||
                       dst[len - 1] == '\r' || dst[len - 1] == '\n')) {
        --len;
    }
    dst[len] = '\0';
}

void upperInPlace(char* s) {
    for (; s && *s; ++s) {
        if (*s >= 'a' && *s <= 'z') {
            *s = static_cast<char>(*s - 32);
        }
    }
}

void computeDistanceAndBearing(double lat1, double lon1, double lat2, double lon2,
                               float& outDistNm, float& outBearingDeg) {
    double rLat1 = lat1 * DEG_TO_RAD_D;
    double rLat2 = lat2 * DEG_TO_RAD_D;
    double dLat  = (lat2 - lat1) * DEG_TO_RAD_D;
    double dLon  = (lon2 - lon1) * DEG_TO_RAD_D;

    double sinDLat = sin(dLat * 0.5);
    double sinDLon = sin(dLon * 0.5);
    double a = sinDLat * sinDLat + cos(rLat1) * cos(rLat2) * sinDLon * sinDLon;
    if (a < 0.0) a = 0.0;
    if (a > 1.0) a = 1.0;
    double c = 2.0 * atan2(sqrt(a), sqrt(1.0 - a));
    outDistNm = static_cast<float>(EARTH_RADIUS_NM * c);

    double y = sin(dLon) * cos(rLat2);
    double x = cos(rLat1) * sin(rLat2) - sin(rLat1) * cos(rLat2) * cos(dLon);
    double brng = atan2(y, x) * RAD_TO_DEG_D;
    if (brng < 0.0) brng += 360.0;
    outBearingDeg = static_cast<float>(brng);
}

bool isEmergencyAircraft(const char* squawk, const char* emergStr) {
    if (squawk && squawk[0] != '\0') {
        if (strcmp(squawk, "7700") == 0 ||
            strcmp(squawk, "7600") == 0 ||
            strcmp(squawk, "7500") == 0) {
            return true;
        }
    }
    if (emergStr && emergStr[0] != '\0' && strcasecmp(emergStr, "none") != 0) {
        return true;
    }
    return false;
}

// Maintains `arr[0..count-1]` sorted ascending by distanceNm, keeping only
// the closest MAX_AIRCRAFT entries with zero extra temporary buffer RAM.
void insertClosest(AircraftData* arr, uint16_t& count, const AircraftData& candidate) {
    if (count == MAX_AIRCRAFT && candidate.distanceNm >= arr[MAX_AIRCRAFT - 1].distanceNm) {
        return;
    }

    int insertPos = (count < MAX_AIRCRAFT) ? static_cast<int>(count) : static_cast<int>(MAX_AIRCRAFT - 1);
    while (insertPos > 0 && candidate.distanceNm < arr[insertPos - 1].distanceNm) {
        if (insertPos < MAX_AIRCRAFT) {
            arr[insertPos] = arr[insertPos - 1];
        }
        --insertPos;
    }
    arr[insertPos] = candidate;
    if (count < MAX_AIRCRAFT) {
        ++count;
    }
}

void buildRequestUrl(const AppSettings& s, char* outUrl, size_t outSize) {
    outUrl[0] = '\0';
    switch (s.sourceMode) {
        case SOURCE_ADSB_LOL:
            snprintf(outUrl, outSize, ADSB_LOL_URL_FMT, s.homeLat, s.homeLon, s.radiusNm);
            break;
        case SOURCE_CUSTOM_URL:
            strlcpy(outUrl, s.customUrl, outSize);
            break;
        case SOURCE_ADSB_FI:
        default:
            snprintf(outUrl, outSize, ADSB_FI_URL_FMT, s.homeLat, s.homeLon, s.radiusNm);
            break;
    }
}

void buildFilterObject(JsonObject obj) {
    obj["hex"]       = true;
    obj["flight"]    = true;
    obj["r"]         = true;
    obj["t"]         = true;
    obj["lat"]       = true;
    obj["lon"]       = true;
    obj["alt_baro"]  = true;
    obj["alt_geom"]  = true;
    obj["baro_rate"] = true;
    obj["gs"]        = true;
    obj["track"]     = true;
    obj["squawk"]    = true;
    obj["emergency"] = true;
    obj["seen_pos"]  = true;
}

void commitSnapshot(const RadarSnapshot& src) {
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_snapshot = src;
        xSemaphoreGive(s_mutex);
    }
}

void setStatusOnly(NetStatus status, int16_t httpCode = 0) {
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_snapshot.status        = status;
        s_snapshot.lastHttpCode  = httpCode;
        s_snapshot.freeHeapBytes = ESP.getFreeHeap();
        xSemaphoreGive(s_mutex);
    }
}

uint32_t performFetch(const AppSettings& settings) {
    uint32_t defaultWaitSec = settings.pollIntervalSec;
    if (defaultWaitSec < MIN_POLL_SEC) defaultWaitSec = MIN_POLL_SEC;

    if (!SettingsStore::hasValidLocation(settings)) {
        setStatusOnly(NET_NO_LOCATION, 0);
        return 10;
    }

    if (settings.sourceMode == SOURCE_CUSTOM_URL && settings.customUrl[0] == '\0') {
        setStatusOnly(NET_HTTP_ERROR, 0);
        return 10;
    }

    if (WiFi.status() != WL_CONNECTED) {
        setStatusOnly(NET_WIFI_ERROR, 0);
        return 5;
    }

    char url[CUSTOM_URL_MAX_LEN + 64];
    buildRequestUrl(settings, url, sizeof(url));

    setStatusOnly(NET_CONNECTING, 0);
    uint32_t startMs = millis();

    bool isHttps = (strncasecmp(url, "https://", 8) == 0);
    HTTPClient http;
    // Force HTTP/1.0 so servers send unchunked responses for streaming ArduinoJson.
    http.useHTTP10(true);
    http.setConnectTimeout(8000);
    http.setTimeout(10000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent(APP_NAME "/" APP_VERSION " (ESP32)");

    WiFiClient plainClient;
    WiFiClientSecure secureClient;
    bool began = false;

    if (isHttps) {
        // Public ADS-B endpoints rotate certs frequently; skip CA pinning on MCU.
        secureClient.setInsecure();
        began = http.begin(secureClient, url);
    } else {
        began = http.begin(plainClient, url);
    }

    if (!began) {
        Serial.println("[adsb] http.begin() failed");
        setStatusOnly(NET_HTTP_ERROR, -1);
        return defaultWaitSec;
    }

    http.addHeader("Accept", "application/json");
    int httpCode = http.GET();

    if (httpCode == 429) {
        Serial.println("[adsb] HTTP 429 rate limited; backing off 60s");
        http.end();
        setStatusOnly(NET_RATE_LIMITED, 429);
        return (defaultWaitSec > 60) ? defaultWaitSec : 60;
    }

    if (httpCode != HTTP_CODE_OK) {
        Serial.printf("[adsb] HTTP error: %d\n", httpCode);
        http.end();
        setStatusOnly(NET_HTTP_ERROR, static_cast<int16_t>(httpCode));
        return defaultWaitSec;
    }

    // ArduinoJson v7 streaming filter: supports both "ac" (adsb.fi/adsb.lol)
    // and "aircraft" (dump1090/tar1090 local aircraft.json).
    JsonDocument filter;
    buildFilterObject(filter["ac"][0].to<JsonObject>());
    buildFilterObject(filter["aircraft"][0].to<JsonObject>());

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, http.getStream(),
                                               DeserializationOption::Filter(filter));
    http.end();

    if (err) {
        Serial.printf("[adsb] JSON parse error: %s\n", err.c_str());
        setStatusOnly(NET_JSON_ERROR, 200);
        return defaultWaitSec;
    }

    JsonArray acArray;
    if (doc["ac"].is<JsonArray>()) {
        acArray = doc["ac"].as<JsonArray>();
    } else if (doc["aircraft"].is<JsonArray>()) {
        acArray = doc["aircraft"].as<JsonArray>();
    }

    memset(&s_workSnapshot, 0, sizeof(s_workSnapshot));
    uint16_t kept = 0;
    uint16_t inRange = 0;

    if (!acArray.isNull()) {
        for (JsonObject obj : acArray) {
            if (!obj["lat"].is<double>() || !obj["lon"].is<double>()) {
                continue;
            }
            if (obj["seen_pos"].is<float>() && obj["seen_pos"].as<float>() > MAX_SEEN_POS_SEC) {
                continue;
            }

            double acLat = obj["lat"].as<double>();
            double acLon = obj["lon"].as<double>();
            if (!std::isfinite(acLat) || !std::isfinite(acLon)) {
                continue;
            }

            float distNm = 0.0f;
            float bearingDeg = 0.0f;
            computeDistanceAndBearing(settings.homeLat, settings.homeLon,
                                      acLat, acLon, distNm, bearingDeg);

            if (distNm > static_cast<float>(settings.radiusNm)) {
                continue;
            }
            ++inRange;

            AircraftData ac;
            memset(&ac, 0, sizeof(ac));

            trimCopy(ac.hex, sizeof(ac.hex), obj["hex"] | "");
            upperInPlace(ac.hex);

            trimCopy(ac.reg, sizeof(ac.reg), obj["r"] | "");
            upperInPlace(ac.reg);

            trimCopy(ac.type, sizeof(ac.type), obj["t"] | "");
            upperInPlace(ac.type);

            trimCopy(ac.squawk, sizeof(ac.squawk), obj["squawk"] | "");

            char cs[sizeof(ac.callsign)];
            trimCopy(cs, sizeof(cs), obj["flight"] | "");
            upperInPlace(cs);
            if (cs[0] != '\0') {
                strlcpy(ac.callsign, cs, sizeof(ac.callsign));
            } else if (ac.reg[0] != '\0') {
                strlcpy(ac.callsign, ac.reg, sizeof(ac.callsign));
            } else if (ac.hex[0] != '\0') {
                strlcpy(ac.callsign, ac.hex, sizeof(ac.callsign));
            } else {
                strlcpy(ac.callsign, "UNKNOWN", sizeof(ac.callsign));
            }

            ac.lat        = static_cast<float>(acLat);
            ac.lon        = static_cast<float>(acLon);
            ac.distanceNm = distNm;
            ac.bearingDeg = bearingDeg;

            // Altitude can be numeric feet or literal "ground"
            if (obj["alt_baro"].is<const char*>()) {
                const char* altStr = obj["alt_baro"].as<const char*>();
                if (altStr && strcasecmp(altStr, "ground") == 0) {
                    ac.onGround = true;
                    ac.altitudeFt = 0;
                }
            } else if (obj["alt_baro"].is<int>() || obj["alt_baro"].is<float>()) {
                ac.altitudeFt = static_cast<int32_t>(obj["alt_baro"].as<float>());
                if (ac.altitudeFt < 0) ac.altitudeFt = 0;
            } else if (obj["alt_geom"].is<int>() || obj["alt_geom"].is<float>()) {
                ac.altitudeFt = static_cast<int32_t>(obj["alt_geom"].as<float>());
                if (ac.altitudeFt < 0) ac.altitudeFt = 0;
            }

            if (obj["baro_rate"].is<int>() || obj["baro_rate"].is<float>()) {
                float vr = obj["baro_rate"].as<float>();
                if (vr > 32000.0f) vr = 32000.0f;
                if (vr < -32000.0f) vr = -32000.0f;
                ac.vertRateFpm = static_cast<int16_t>(vr);
            }

            if (obj["gs"].is<float>() || obj["gs"].is<int>()) {
                ac.speedKt = obj["gs"].as<float>();
            }

            if (obj["track"].is<float>() || obj["track"].is<int>()) {
                float hdg = obj["track"].as<float>();
                while (hdg < 0.0f) hdg += 360.0f;
                while (hdg >= 360.0f) hdg -= 360.0f;
                ac.headingDeg = hdg;
                ac.hasHeading = true;
            }

            const char* emergStr = obj["emergency"].is<const char*>() ? obj["emergency"].as<const char*>() : "";
            ac.emergency = isEmergencyAircraft(ac.squawk, emergStr);

            insertClosest(s_workSnapshot.aircraft, kept, ac);
        }
    }

    s_workSnapshot.count           = kept;
    s_workSnapshot.totalInRange    = inRange;
    s_workSnapshot.status          = NET_OK;
    s_workSnapshot.lastHttpCode    = 200;
    s_workSnapshot.lastUpdateMs    = millis();
    s_workSnapshot.fetchDurationMs = millis() - startMs;
    s_workSnapshot.freeHeapBytes   = ESP.getFreeHeap();

    commitSnapshot(s_workSnapshot);

    Serial.printf("[adsb] OK: %u/%u in range (%ums, heap %uB)\n",
                  kept, inRange, s_workSnapshot.fetchDurationMs, s_workSnapshot.freeHeapBytes);
    return defaultWaitSec;
}

void fetchTask(void* /*param*/) {
    // Small initial settle delay so Core 1 paints the radar frame first.
    vTaskDelay(pdMS_TO_TICKS(300));

    for (;;) {
        if (s_paused) {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
            continue;
        }

        AppSettings localSettings;
        if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(200)) == pdTRUE) {
            localSettings = s_activeSettings;
            xSemaphoreGive(s_mutex);
        } else {
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }

        uint32_t waitSec = performFetch(localSettings);

        // Sleep until next poll interval, or wake immediately on notification.
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(waitSec * 1000UL));
    }
}

} // namespace

namespace AdsbClient {

void start(const AppSettings& initialSettings) {
    if (s_mutex == nullptr) {
        s_mutex = xSemaphoreCreateMutex();
    }
    memset(&s_snapshot, 0, sizeof(s_snapshot));
    s_snapshot.status = NET_IDLE;
    s_activeSettings = initialSettings;

    if (s_taskHandle == nullptr) {
        xTaskCreatePinnedToCore(
            fetchTask,
            "adsb_fetch",
            12288,  // Stack headroom for WiFiClientSecure + HTTPClient + ArduinoJson v7
            nullptr,
            1,
            &s_taskHandle,
            0       // Pin strictly to Core 0 (UI runs on Core 1)
        );
    }
}

void updateSettings(const AppSettings& newSettings, bool requestImmediateFetch) {
    if (s_mutex == nullptr) return;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(200)) == pdTRUE) {
        s_activeSettings = newSettings;
        xSemaphoreGive(s_mutex);
    }
    if (requestImmediateFetch && s_taskHandle != nullptr) {
        xTaskNotifyGive(s_taskHandle);
    }
}

void triggerRefresh() {
    if (s_taskHandle != nullptr) {
        xTaskNotifyGive(s_taskHandle);
    }
}

void setPaused(bool paused) {
    s_paused = paused;
    if (!paused && s_taskHandle != nullptr) {
        xTaskNotifyGive(s_taskHandle);
    }
}

void getSnapshot(RadarSnapshot& out) {
    if (s_mutex != nullptr && xSemaphoreTake(s_mutex, pdMS_TO_TICKS(15)) == pdTRUE) {
        out = s_snapshot;
        xSemaphoreGive(s_mutex);
    }
}

} // namespace AdsbClient
