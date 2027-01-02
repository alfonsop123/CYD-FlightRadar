#include "adsb_client.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <cmath>
#include <cstring>
#include <ctime>
#include <strings.h>

#include "audio_alerts.h"
#include "settings.h"

namespace {

constexpr double DEG_TO_RAD_D         = 0.017453292519943295;
constexpr double RAD_TO_DEG_D         = 57.29577951308232;
constexpr float  MAX_SEEN_POS_SEC     = 120.0f;
constexpr size_t ROUTE_CACHE_SIZE     = 8;
constexpr uint32_t METAR_REFRESH_MS   = 600000UL;  // 10 min NOAA METAR cache
constexpr uint32_t FEED_COOLDOWN_MS   = 300000UL;  // 5 min circuit-breaker skip for failing mirrors
constexpr uint8_t  FEED_FAIL_THRESH   = 2;
constexpr size_t   UNIQUE_HEX_SLOTS   = 256;       // 1 KB compact RAM ring set

// ---------------------------------------------------------------------------
// Buffered Stream Wrapper (eliminates 1-byte-at-a-time TLS reads in ArduinoJson)
// ---------------------------------------------------------------------------
class BufferedStream : public Stream {
public:
    explicit BufferedStream(Stream& src, uint32_t timeoutMs = 5000UL)
        : _src(src), _timeoutMs(timeoutMs) {
        _src.setTimeout(0);  // Prevent Arduino default 1000ms stall per short TLS chunk
    }

    void setConnectedCheck(WiFiClient* client) { _client = client; }

    int available() override {
        return static_cast<int>(_len - _pos) + _src.available();
    }

    int read() override {
        if (_pos < _len) {
            return _buf[_pos++];
        }
        return fill() ? _buf[_pos++] : -1;
    }

    int peek() override {
        if (_pos < _len) {
            return _buf[_pos];
        }
        return fill() ? _buf[_pos] : -1;
    }

    void flush() override {}
    size_t write(uint8_t) override { return 0; }

    // Skips ASCII whitespace and optional commas while streaming an array
    int skipWsAndComma() {
        for (;;) {
            int c = peek();
            if (c < 0) return -1;
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',') {
                read();
                continue;
            }
            return c;
        }
    }

    // Advances stream to immediately after '[' for "ac":[ or "aircraft":[
    // Returns false if neither key is found before EOF/timeout.
    bool seekAircraftArray() {
        char ring[10] = {0};
        size_t pos = 0;
        auto matchSuffix = [&](const char* pat) {
            size_t plen = strlen(pat);
            for (size_t i = 0; i < plen; ++i) {
                if (ring[(pos + 10 - plen + i) % 10] != pat[i]) return false;
            }
            return true;
        };
        for (;;) {
            int c = read();
            if (c < 0) return false;
            ring[pos] = static_cast<char>(c);
            pos = (pos + 1) % 10;
            if (matchSuffix("\"ac\"") || matchSuffix("\"aircraft\"")) {
                int nc = skipWsAndComma();
                if (nc == ':') {
                    read();
                    nc = skipWsAndComma();
                    if (nc == '[') {
                        read();
                        return true;
                    }
                }
            }
        }
    }

private:
    bool fill() {
        _pos = 0;
        _len = 0;
        uint32_t startMs = millis();
        while ((millis() - startMs) < _timeoutMs) {
            int avail = _src.available();
            if (avail > 0) {
                size_t toRead = (static_cast<size_t>(avail) < sizeof(_buf))
                                    ? static_cast<size_t>(avail)
                                    : sizeof(_buf);
                int n = static_cast<int>(_src.readBytes(_buf, toRead));
                if (n > 0) {
                    _len = static_cast<size_t>(n);
                    return true;
                }
            }
            if (_client && !_client->connected() && _src.available() <= 0) {
                return false;
            }
            vTaskDelay(pdMS_TO_TICKS(2));
        }
        return false;
    }

    Stream&     _src;
    WiFiClient* _client = nullptr;
    uint32_t    _timeoutMs;
    uint8_t     _buf[512];
    size_t      _pos = 0;
    size_t      _len = 0;
};

// ---------------------------------------------------------------------------
// Module State
// ---------------------------------------------------------------------------
SemaphoreHandle_t s_mutex        = nullptr;
TaskHandle_t      s_taskHandle   = nullptr;
AppSettings       s_activeSettings;
RadarSnapshot     s_snapshot;
RadarSnapshot     s_workSnapshot;  // Accessed exclusively by Core 0 fetch task

volatile uint32_t s_settingsEpoch = 1;
volatile bool     s_paused        = false;
volatile bool     s_inFetch       = false;
volatile bool     s_forceRefresh  = false;

char              s_pendingCallsign[10] = {0};
char              s_pendingHex[8]       = {0};
volatile bool     s_infoPending         = false;

RouteInfo         s_routeCache[ROUTE_CACHE_SIZE];
uint8_t           s_routeCacheNext = 0;

// Per-feed circuit breaker state (0=FI2, 1=FI3, 2=APL, 3=LOL)
uint8_t           s_feedFailCount[4]       = {0, 0, 0, 0};
uint32_t          s_feedCooldownUntilMs[4] = {0, 0, 0, 0};

// Last 10 notable flyovers ring buffer (RAM-only, works with NO microSD card!)
FlyoverEntry      s_flyovers[MAX_FLYOVER_LOG];
uint8_t           s_flyoverHead = 0;
uint8_t           s_flyoverCnt  = 0;
struct FlyCd { char hex[8]; uint32_t ms; };
FlyCd             s_flyCd[12];
uint8_t           s_flyCdNext = 0;
FlyCd             s_whCd[12];
uint8_t           s_whCdNext = 0;
char              s_whPendingMsg[140] = {0};
volatile bool     s_whPending = false;

bool checkAndMarkCd(FlyCd* list, size_t sz, uint8_t& next, const char* hex, uint32_t nowMs, uint32_t cdMs) {
    if (!hex || hex[0] == '\0') return false;
    for (size_t i = 0; i < sz; ++i) {
        if (list[i].hex[0] && strcmp(list[i].hex, hex) == 0) {
            if ((nowMs - list[i].ms) < cdMs) return false;
            list[i].ms = nowMs;
            return true;
        }
    }
    strlcpy(list[next].hex, hex, sizeof(list[0].hex));
    list[next].ms = nowMs;
    next = static_cast<uint8_t>((next + 1) % sz);
    return true;
}

void computeCpa(AircraftData& ac) {
    ac.cpaDistNm = ac.distanceNm;
    ac.cpaEtaSec = 0;
    if (ac.onGround || !ac.hasHeading || ac.speedKt < 20.0f) return;
    float br = ac.bearingDeg * static_cast<float>(DEG_TO_RAD_D);
    float hr = ac.headingDeg * static_cast<float>(DEG_TO_RAD_D);
    // Aircraft position relative to home (nm) and velocity (nm/sec)
    float px = ac.distanceNm * sinf(br);
    float py = ac.distanceNm * cosf(br);
    float vNmSec = ac.speedKt / 3600.0f;
    float vx = vNmSec * sinf(hr);
    float vy = vNmSec * cosf(hr);
    float v2 = vx * vx + vy * vy;
    if (v2 < 1e-8f) return;
    float tSec = -(px * vx + py * vy) / v2;
    if (tSec <= 0.0f || tSec > 3600.0f) return;
    float cx = px + vx * tSec;
    float cy = py + vy * tSec;
    ac.cpaDistNm = sqrtf(cx * cx + cy * cy);
    ac.cpaEtaSec = static_cast<uint16_t>(tSec + 0.5f);
}

void recordFlyoverIfNotable(const AircraftData& ac, const AppSettings& settings, uint32_t nowMs) {
    const char* reason = nullptr;
    if (ac.emergency)                                      reason = "EMG";
    else if (ac.watched)                                   reason = "WTC";
    else if (ac.dbFlags & DBFLAG_MILITARY)                 reason = "MIL";
    else if (ac.dbFlags & DBFLAG_INTERESTING)              reason = "GOV";
    else if (!ac.onGround && settings.proxAlertNm > 0 && ac.distanceNm <= static_cast<float>(settings.proxAlertNm)) reason = "PROX";
    if (!reason) return;

    if (checkAndMarkCd(s_flyCd, 12, s_flyCdNext, ac.hex, nowMs, 300000UL)) {
        FlyoverEntry e;
        memset(&e, 0, sizeof(e));
        strlcpy(e.callsign, ac.callsign, sizeof(e.callsign));
        strlcpy(e.type, ac.type, sizeof(e.type));
        strlcpy(e.reason, reason, sizeof(e.reason));
        e.altFt  = ac.altitudeFt;
        e.distNm = ac.distanceNm;
        struct tm ti;
        if (getLocalTime(&ti, 0)) snprintf(e.timeStr, sizeof(e.timeStr), "%02d:%02d", ti.tm_hour, ti.tm_min);
        else                      snprintf(e.timeStr, sizeof(e.timeStr), "+%lum", static_cast<unsigned long>(millis() / 60000UL));
        s_flyovers[s_flyoverHead] = e;
        s_flyoverHead = static_cast<uint8_t>((s_flyoverHead + 1) % MAX_FLYOVER_LOG);
        if (s_flyoverCnt < MAX_FLYOVER_LOG) ++s_flyoverCnt;
    }

    // Queue lightweight webhook alert for EMG / WTC / MIL (10m per-hex cooldown)
    if (settings.webhookUrl[0] != '\0' && (strcmp(reason, "EMG") == 0 || strcmp(reason, "WTC") == 0 || strcmp(reason, "MIL") == 0)) {
        if (!s_whPending && checkAndMarkCd(s_whCd, 12, s_whCdNext, ac.hex, nowMs, 600000UL)) {
            snprintf(s_whPendingMsg, sizeof(s_whPendingMsg),
                     "[%s] %s (%s) %.1fnm %ldft sqk:%s",
                     reason, ac.callsign, ac.type[0] ? ac.type : "UNK",
                     ac.distanceNm, static_cast<long>(ac.altitudeFt), ac.squawk[0] ? ac.squawk : "----");
            s_whPending = true;
        }
    }
}

void sendWebhookIfPending(const char* webhookUrl, const char* msg) {
    if (!webhookUrl || webhookUrl[0] == '\0' || !msg || msg[0] == '\0' || WiFi.status() != WL_CONNECTED) return;
    bool isHttps = (strncasecmp(webhookUrl, "https://", 8) == 0);
    bool isDiscord = (strstr(webhookUrl, "discord.com/api/webhooks") != nullptr);

    HTTPClient http;
    WiFiClient plainClient;
    WiFiClientSecure secureClient;
    http.useHTTP10(true);
    http.setConnectTimeout(4500);
    http.setTimeout(5000);
    http.setUserAgent(APP_NAME "/" APP_VERSION);

    bool ok = false;
    if (isHttps) { secureClient.setInsecure(); secureClient.setTimeout(5); ok = http.begin(secureClient, webhookUrl); }
    else         { plainClient.setTimeout(5); ok = http.begin(plainClient, webhookUrl); }
    if (!ok) return;

    if (isDiscord) {
        http.addHeader("Content-Type", "application/json");
        String body = String("{\"content\":\"") + msg + "\"}";
        http.POST(body);
    } else {
        http.addHeader("Content-Type", "text/plain");
        http.POST(msg);
    }
    http.end();
}

// Compact RAM-only unique hex set & session records (zero Flash wear!)
uint32_t          s_seenHexes[UNIQUE_HEX_SLOTS];
SessionStats      s_sessionStats;
char              s_lastMetarStation[6] = {0};
uint32_t          s_nextMetarMs         = 0;

int mirrorHealthSlot(const char* badge) {
    if (!badge) return -1;
    if (strcmp(badge, "FI") == 0)  return 0;
    if (strcmp(badge, "FI3") == 0) return 1;
    if (strcmp(badge, "APL") == 0) return 2;
    if (strcmp(badge, "LOL") == 0) return 3;
    return -1;
}

uint32_t parseHex24(const char* hex) {
    if (!hex || hex[0] == '\0') return 0;
    uint32_t v = 0;
    for (int i = 0; i < 6 && hex[i]; ++i) {
        char c = hex[i];
        uint32_t d = 0;
        if (c >= '0' && c <= '9')      d = static_cast<uint32_t>(c - '0');
        else if (c >= 'A' && c <= 'F') d = static_cast<uint32_t>(10 + c - 'A');
        else if (c >= 'a' && c <= 'f') d = static_cast<uint32_t>(10 + c - 'a');
        else continue;
        v = (v << 4) | d;
    }
    return v;
}

void recordUniqueAndStats(const AircraftData& ac) {
    uint32_t h = parseHex24(ac.hex);
    if (h != 0) {
        size_t idx = (h * 2654435761U) & (UNIQUE_HEX_SLOTS - 1);
        for (size_t step = 0; step < 8; ++step) {
            size_t slot = (idx + step) & (UNIQUE_HEX_SLOTS - 1);
            if (s_seenHexes[slot] == h) break;
            if (s_seenHexes[slot] == 0) {
                s_seenHexes[slot] = h;
                ++s_sessionStats.uniqueSeen;
                break;
            }
        }
    }
    if (!ac.onGround) {
        if (s_sessionStats.closestDistNm <= 0.0f || ac.distanceNm < s_sessionStats.closestDistNm) {
            s_sessionStats.closestDistNm = ac.distanceNm;
            strlcpy(s_sessionStats.closestCs, ac.callsign, sizeof(s_sessionStats.closestCs));
        }
        if (ac.altitudeFt > s_sessionStats.highestAltFt) {
            s_sessionStats.highestAltFt = ac.altitudeFt;
            strlcpy(s_sessionStats.highestCs, ac.callsign, sizeof(s_sessionStats.highestCs));
        }
        if (ac.speedKt > s_sessionStats.fastestKt) {
            s_sessionStats.fastestKt = ac.speedKt;
            strlcpy(s_sessionStats.fastestCs, ac.callsign, sizeof(s_sessionStats.fastestCs));
        }
    }
}

bool extractFirstIcao(const char* airportsStr, char outIcao[6]) {
    outIcao[0] = '\0';
    if (!airportsStr || airportsStr[0] == '\0') return false;
    const char* p = airportsStr;
    while (*p == ' ' || *p == ';' || *p == '\n' || *p == '\r') ++p;
    size_t len = 0;
    while (*p && *p != ':' && *p != ',' && *p != ';' && *p != ' ' && len < 5) {
        char c = *p++;
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            outIcao[len++] = c;
        }
    }
    outIcao[len] = '\0';
    return (len == 4);  // AviationWeather.gov expects 4-char ICAO station IDs
}

void trimCopy(char* dst, size_t dstSize, const char* src) {
    if (!dst || dstSize == 0) return;
    dst[0] = '\0';
    if (!src) return;

    while (*src == ' ' || *src == '\t' || *src == '\r' || *src == '\n') {
        ++src;
    }

    size_t len = 0;
    while (*src && len + 1 < dstSize) {
        dst[len++] = *src++;
    }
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

uint8_t parseCategory(const char* catStr) {
    if (!catStr || catStr[0] == '\0') return CAT_UNKNOWN;
    char g = catStr[0];
    char n = catStr[1];
    if (g >= 'a' && g <= 'z') g = static_cast<char>(g - 32);

    if (g == 'A') {
        if (n == '1' || n == '2') return CAT_LIGHT;
        if (n == '3')             return CAT_JET;
        if (n == '4' || n == '5') return CAT_HEAVY;
        if (n == '7')             return CAT_ROTOR;
        return CAT_JET;
    }
    if (g == 'B') return CAT_SPECIAL;
    if (g == 'C') return CAT_GROUND;
    return CAT_UNKNOWN;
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

// Positive when aircraft velocity vector moves closer to home center
bool isApproachingHome(float bearingDeg, float headingDeg, float speedKt, bool hasHeading, bool onGround) {
    if (onGround || !hasHeading || speedKt < 20.0f) return false;
    // Vector from aircraft toward home is bearing + 180 deg
    double diff = (headingDeg - (bearingDeg + 180.0f)) * DEG_TO_RAD_D;
    return cos(diff) > 0.25;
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

bool isAlnumId(const char* s, size_t minLen, size_t maxLen) {
    if (!s || s[0] == '\0' || strcmp(s, "UNKNOWN") == 0) return false;
    size_t len = strlen(s);
    if (len < minLen || len > maxLen) return false;
    for (size_t i = 0; i < len; ++i) {
        char c = s[i];
        bool ok = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (!ok) return false;
    }
    return true;
}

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

struct FeedEndpoint {
    const char* badge;
    const char* fmt;
    bool        isCustom;
};

int buildFailoverChain(const AppSettings& s, FeedEndpoint out[4]) {
    if (s.sourceMode == SOURCE_CUSTOM_URL) {
        out[0] = {"URL", s.customUrl, true};
        return 1;
    }
    const FeedEndpoint fi2 = {"FI",  ADSB_FI_URL_FMT,         false};
    const FeedEndpoint fi3 = {"FI3", ADSB_FI_V3_URL_FMT,      false};
    const FeedEndpoint apl = {"APL", ADSB_AIRPLANES_LIVE_FMT, false};
    const FeedEndpoint lol = {"LOL", ADSB_LOL_URL_FMT,        false};

    if (s.sourceMode == SOURCE_AIRPLANES_LIVE) {
        out[0] = apl; out[1] = fi2; out[2] = lol; out[3] = fi3;
        return 4;
    }
    if (s.sourceMode == SOURCE_ADSB_LOL) {
        out[0] = lol; out[1] = apl; out[2] = fi2; out[3] = fi3;
        return 4;
    }
    out[0] = fi2; out[1] = fi3; out[2] = apl; out[3] = lol;
    return 4;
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
    obj["category"]  = true;
    obj["dbFlags"]   = true;
    obj["seen_pos"]  = true;
}

bool findCachedInfo(const char* callsign, const char* hex, RouteInfo& out) {
    for (size_t i = 0; i < ROUTE_CACHE_SIZE; ++i) {
        if (!s_routeCache[i].fetched) continue;
        bool csMatch  = (callsign && callsign[0] != '\0' && strcmp(s_routeCache[i].callsign, callsign) == 0);
        bool hexMatch = (hex && hex[0] != '\0' && strcmp(s_routeCache[i].hex, hex) == 0);
        if (csMatch || hexMatch) {
            out = s_routeCache[i];
            return true;
        }
    }
    return false;
}

void storeCachedInfo(const RouteInfo& info) {
    for (size_t i = 0; i < ROUTE_CACHE_SIZE; ++i) {
        if (info.hex[0] != '\0' && strcmp(s_routeCache[i].hex, info.hex) == 0) {
            s_routeCache[i] = info;
            return;
        }
    }
    s_routeCache[s_routeCacheNext] = info;
    s_routeCacheNext = static_cast<uint8_t>((s_routeCacheNext + 1) % ROUTE_CACHE_SIZE);
}

void setSnapshotRoute(const RouteInfo& info) {
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_snapshot.route = info;
        ++s_snapshot.seq;
        xSemaphoreGive(s_mutex);
    }
}

void commitSnapshot(const RadarSnapshot& src, uint32_t expectedEpoch) {
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (s_settingsEpoch == expectedEpoch) {
            RouteInfo preserveRoute = s_snapshot.route;
            MetarInfo preserveMetar = s_snapshot.metar;
            uint32_t nextSeq = s_snapshot.seq + 1;
            s_snapshot = src;
            s_snapshot.route = preserveRoute;
            s_snapshot.metar = preserveMetar;
            s_snapshot.stats = s_sessionStats;
            s_snapshot.seq   = nextSeq;
        }
        xSemaphoreGive(s_mutex);
    }
}

void setSnapshotMetar(const MetarInfo& m) {
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_snapshot.metar = m;
        ++s_snapshot.seq;
        xSemaphoreGive(s_mutex);
    }
}

void performMetarLookup(const char* icao) {
    if (!icao || icao[0] == '\0' || WiFi.status() != WL_CONNECTED) return;

    char url[96];
    snprintf(url, sizeof(url), AVIATION_WEATHER_METAR_FMT, icao);

    WiFiClientSecure client;
    client.setInsecure();
    client.setTimeout(6);

    HTTPClient http;
    http.useHTTP10(true);
    http.setConnectTimeout(5000);
    http.setTimeout(6500);
    http.setUserAgent(APP_NAME "/" APP_VERSION " (ESP32)");

    if (!http.begin(client, url)) return;
    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        http.end();
        Serial.printf("[metar] %s HTTP %d\n", icao, code);
        return;
    }

    JsonDocument filter;
    filter[0]["icaoId"] = true;
    filter[0]["fltCat"] = true;
    filter[0]["wdir"]   = true;
    filter[0]["wspd"]   = true;
    filter[0]["temp"]   = true;
    filter[0]["visib"]  = true;
    filter[0]["altim"]  = true;

    BufferedStream bStream(http.getStream(), 4500UL);
    bStream.setConnectedCheck(&client);
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, bStream, DeserializationOption::Filter(filter));
    http.end();

    if (err || !doc.is<JsonArray>() || doc.as<JsonArray>().size() == 0) return;

    JsonObject obj = doc[0];
    MetarInfo m;
    memset(&m, 0, sizeof(m));
    strlcpy(m.station, obj["icaoId"] | icao, sizeof(m.station));
    strlcpy(m.fltCat, obj["fltCat"] | "VFR", sizeof(m.fltCat));

    if (obj["wdir"].is<int>() || obj["wdir"].is<float>()) {
        snprintf(m.windDir, sizeof(m.windDir), "%03d", obj["wdir"].as<int>());
    } else if (obj["wdir"].is<const char*>()) {
        strlcpy(m.windDir, obj["wdir"].as<const char*>(), sizeof(m.windDir));
    } else {
        strlcpy(m.windDir, "CALM", sizeof(m.windDir));
    }
    m.windKt = static_cast<int16_t>(obj["wspd"] | 0);
    if (m.windKt <= 0) strlcpy(m.windDir, "CALM", sizeof(m.windDir));
    if (obj["temp"].is<float>() || obj["temp"].is<int>()) {
        m.tempC = static_cast<int16_t>(roundf(obj["temp"].as<float>()));
        m.hasTemp = true;
    }
    if (obj["visib"].is<const char*>()) {
        strlcpy(m.visib, obj["visib"].as<const char*>(), sizeof(m.visib));
    } else if (obj["visib"].is<float>() || obj["visib"].is<int>()) {
        snprintf(m.visib, sizeof(m.visib), "%.1f", obj["visib"].as<float>());
    }
    m.altim       = obj["altim"] | 0.0f;
    m.valid       = true;
    m.lastFetchMs = millis();

    setSnapshotMetar(m);
    Serial.printf("[metar] %s %s %s/%dkt %dC\n", m.station, m.fltCat, m.windDir, m.windKt, m.tempC);
}

void setStatusOnly(NetStatus status, int16_t httpCode = 0) {
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        s_snapshot.status        = status;
        s_snapshot.lastHttpCode  = httpCode;
        s_snapshot.wifiRssi      = (WiFi.status() == WL_CONNECTED) ? static_cast<int8_t>(WiFi.RSSI()) : -127;
        s_snapshot.freeHeapBytes = ESP.getFreeHeap();
        ++s_snapshot.seq;
        xSemaphoreGive(s_mutex);
    }
}

// ---------------------------------------------------------------------------
// Simulated Demo Traffic Generator (zero Wi-Fi or coordinates required)
// ---------------------------------------------------------------------------
void generateDemoSnapshot(const AppSettings& settings, uint32_t expectedEpoch) {
    struct DemoSpec {
        const char* hex;
        const char* callsign;
        const char* reg;
        const char* type;
        const char* squawk;
        float       startBrg;
        float       distFrac;
        float       hdg;
        float       spdKt;
        int32_t     altFt;
        int16_t     vs;
        uint8_t     cat;
        uint8_t     dbFlags;
        bool        onGround;
        bool        emergency;
    };

    static const DemoSpec SPECS[] = {
        {"DM0001", "DEMO101", "N101DM", "B738", "2412",  35.0f, 0.16f, 215.0f, 260.0f,  4200,  -750, CAT_JET,   0, false, false},
        {"DM0002", "DEMO204", "N204AF", "A359", "3105", 120.0f, 0.48f, 290.0f, 485.0f, 36000,     0, CAT_HEAVY, 0, false, false},
        {"DM0003", "HELI07",  "N07HEL", "EC35", "1200", 250.0f, 0.24f,  60.0f, 118.0f,  1800,   200, CAT_ROTOR, 0, false, false},
        {"DM0004", "RCH44",   "08-8194","C17",  "4521", 310.0f, 0.62f, 130.0f, 420.0f, 29500,  -300, CAT_HEAVY, DBFLAG_MILITARY, false, false},
        {"DM0005", "N172DM",  "N172DM", "C172", "1200", 195.0f, 0.34f,  10.0f, 105.0f,  3500,   450, CAT_LIGHT, 0, false, false},
        {"DM0006", "DEMO88",  "N880DM", "A320", "5102",  75.0f, 0.72f, 240.0f, 410.0f, 22400,  1400, CAT_JET,   0, false, false},
        {"DM0007", "DEMO55",  "N559DM", "B789", "2034", 215.0f, 0.80f,  45.0f, 498.0f, 39000,     0, CAT_HEAVY, 0, false, false},
        {"DM0008", "TWR01",   "OPS-01", "B737", "1000",   5.0f, 0.08f,  90.0f,  12.0f,     0,     0, CAT_JET,   0, true,  false},
        {"DM0009", "DEMO312", "N312DM", "E190", "6320", 345.0f, 0.56f, 185.0f, 345.0f, 14800, -1100, CAT_JET,   0, false, false},
        {"DM0010", "VIPER2",  "70-1567","T38",  "0412", 155.0f, 0.42f, 330.0f, 460.0f, 19200,  2200, CAT_LIGHT, DBFLAG_MILITARY, false, false},
        {"DM0011", "DEMO77",  "N770DM", "A20N", "7700", 285.0f, 0.66f, 105.0f, 310.0f,  9500, -1500, CAT_JET,   0, false, true},
    };
    constexpr size_t SPEC_COUNT = sizeof(SPECS) / sizeof(SPECS[0]);

    uint32_t nowMs = millis();
    float tSec = static_cast<float>(nowMs % 360000UL) * 0.001f;
    float maxR = static_cast<float>(settings.radiusNm);

    memset(&s_workSnapshot, 0, sizeof(s_workSnapshot));
    s_workSnapshot.closestAirborneIdx = -1;
    uint16_t kept = 0;

    for (size_t i = 0; i < SPEC_COUNT; ++i) {
        const DemoSpec& d = SPECS[i];
        float bRad = d.startBrg * static_cast<float>(DEG_TO_RAD_D);
        float hRad = d.hdg * static_cast<float>(DEG_TO_RAD_D);
        float east  = (d.distFrac * maxR) * sinf(bRad);
        float north = (d.distFrac * maxR) * cosf(bRad);

        if (!d.onGround) {
            // Wrap traffic cleanly across a circular sector so radar stays lively
            float travel = (d.spdKt / 3600.0f) * tSec * 3.0f;
            float span = maxR * 1.9f;
            float cycle = fmodf(travel, span);
            east  += sinf(hRad) * (cycle - maxR * 0.45f);
            north += cosf(hRad) * (cycle - maxR * 0.45f);
        }

        float dist = sqrtf(east * east + north * north);
        if (dist > maxR) continue;
        float brg = atan2f(east, north) * static_cast<float>(RAD_TO_DEG_D);
        if (brg < 0.0f) brg += 360.0f;

        AircraftData ac;
        memset(&ac, 0, sizeof(ac));
        strlcpy(ac.hex, d.hex, sizeof(ac.hex));
        strlcpy(ac.callsign, d.callsign, sizeof(ac.callsign));
        strlcpy(ac.reg, d.reg, sizeof(ac.reg));
        strlcpy(ac.type, d.type, sizeof(ac.type));
        strlcpy(ac.squawk, d.squawk, sizeof(ac.squawk));
        ac.distanceNm  = dist;
        ac.bearingDeg  = brg;
        ac.headingDeg  = d.hdg;
        ac.speedKt     = d.spdKt;
        ac.altitudeFt  = d.altFt;
        ac.vertRateFpm = d.vs;
        ac.category    = d.cat;
        ac.dbFlags     = d.dbFlags;
        ac.onGround    = d.onGround;
        ac.hasHeading  = true;
        ac.approaching = isApproachingHome(brg, d.hdg, d.spdKt, true, d.onGround);
        computeCpa(ac);
        ac.watched     = AudioAlerts::matchesWatchlist(ac, settings.watchlist);
        ac.emergency   = d.emergency;

        if (ac.dbFlags & DBFLAG_MILITARY) ++s_workSnapshot.milCount;
        if (ac.watched) ++s_workSnapshot.watchCount;
        recordUniqueAndStats(ac);
        recordFlyoverIfNotable(ac, settings, nowMs);
        insertClosest(s_workSnapshot.aircraft, kept, ac);
    }

    for (uint16_t i = 0; i < kept; ++i) {
        if (s_workSnapshot.aircraft[i].emergency) s_workSnapshot.anyEmergency = true;
        if (s_workSnapshot.closestAirborneIdx < 0 && !s_workSnapshot.aircraft[i].onGround) {
            s_workSnapshot.closestAirborneIdx = static_cast<int16_t>(i);
        }
    }

    s_workSnapshot.count         = kept;
    s_workSnapshot.totalInRange  = kept;
    s_workSnapshot.status        = NET_DEMO;
    s_workSnapshot.lastHttpCode  = 200;
    s_workSnapshot.lastUpdateMs  = nowMs;
    s_workSnapshot.wifiRssi      = -52;
    s_workSnapshot.freeHeapBytes = ESP.getFreeHeap();
    strlcpy(s_workSnapshot.activeFeed, "DEMO", sizeof(s_workSnapshot.activeFeed));

    commitSnapshot(s_workSnapshot, expectedEpoch);
}

// ---------------------------------------------------------------------------
// Async Route / Airline Lookup with Aircraft Model Fallback (api.adsbdb.com)
// ---------------------------------------------------------------------------
void performTargetInfoLookup(const char* callsign, const char* hex) {
    if (WiFi.status() != WL_CONNECTED) return;

    RouteInfo info;
    memset(&info, 0, sizeof(info));
    strlcpy(info.callsign, callsign ? callsign : "", sizeof(info.callsign));
    strlcpy(info.hex, hex ? hex : "", sizeof(info.hex));

    if (findCachedInfo(info.callsign, info.hex, info)) {
        setSnapshotRoute(info);
        return;
    }

    // 1. Try commercial route lookup by callsign first
    if (isAlnumId(info.callsign, 3, 9)) {
        char url[96];
        snprintf(url, sizeof(url), ADSBDB_ROUTE_URL_FMT, info.callsign);

        WiFiClientSecure secureClient;
        secureClient.setInsecure();
        secureClient.setTimeout(5);

        HTTPClient http;
        http.useHTTP10(true);
        http.setConnectTimeout(4500);
        http.setTimeout(5000);
        http.setUserAgent(APP_NAME "/" APP_VERSION " (ESP32)");

        if (http.begin(secureClient, url)) {
            int code = http.GET();
            if (code == HTTP_CODE_OK) {
                JsonDocument filter;
                JsonObject fr = filter["response"]["flightroute"].to<JsonObject>();
                fr["origin"]["iata_code"]      = true;
                fr["destination"]["iata_code"] = true;
                fr["airline"]["name"]          = true;

                BufferedStream bStream(http.getStream(), 4000UL);
                bStream.setConnectedCheck(&secureClient);

                JsonDocument doc;
                DeserializationError err = deserializeJson(doc, bStream, DeserializationOption::Filter(filter));
                if (!err) {
                    JsonObject routeObj = doc["response"]["flightroute"];
                    if (!routeObj.isNull()) {
                        trimCopy(info.origin, sizeof(info.origin), routeObj["origin"]["iata_code"] | "");
                        trimCopy(info.dest, sizeof(info.dest), routeObj["destination"]["iata_code"] | "");
                        trimCopy(info.airline, sizeof(info.airline), routeObj["airline"]["name"] | "");
                        info.found = (info.origin[0] != '\0' && info.dest[0] != '\0');
                    }
                }
            }
            http.end();
        }
    }

    // 2. Fallback for GA / private / military aircraft: lookup model & operator by ICAO hex
    if (!info.found && isAlnumId(info.hex, 6, 6)) {
        char url[96];
        snprintf(url, sizeof(url), ADSBDB_AIRCRAFT_URL_FMT, info.hex);

        WiFiClientSecure secureClient;
        secureClient.setInsecure();
        secureClient.setTimeout(5);

        HTTPClient http;
        http.useHTTP10(true);
        http.setConnectTimeout(4500);
        http.setTimeout(5000);
        http.setUserAgent(APP_NAME "/" APP_VERSION " (ESP32)");

        if (http.begin(secureClient, url)) {
            int code = http.GET();
            if (code == HTTP_CODE_OK) {
                JsonDocument filter;
                JsonObject acObj = filter["response"]["aircraft"].to<JsonObject>();
                acObj["type"]             = true;
                acObj["registered_owner"] = true;

                BufferedStream bStream(http.getStream(), 4000UL);
                bStream.setConnectedCheck(&secureClient);

                JsonDocument doc;
                DeserializationError err = deserializeJson(doc, bStream, DeserializationOption::Filter(filter));
                if (!err) {
                    JsonObject acRes = doc["response"]["aircraft"];
                    if (!acRes.isNull()) {
                        trimCopy(info.model, sizeof(info.model), acRes["type"] | "");
                        trimCopy(info.airline, sizeof(info.airline), acRes["registered_owner"] | "");
                        if (info.model[0] != '\0' || info.airline[0] != '\0') {
                            info.found = true;
                            info.isAircraftFallback = true;
                        }
                    }
                }
            }
            http.end();
        }
    }

    info.fetched = true;
    storeCachedInfo(info);
    setSnapshotRoute(info);
    Serial.printf("[info] %s/%s -> found=%d route=%s>%s model=%s\n",
                  info.callsign, info.hex, info.found ? 1 : 0,
                  info.origin, info.dest, info.model);
}

// ---------------------------------------------------------------------------
// Live ADS-B Feed Fetch (with automatic adsb.fi v2 -> v3 fallback)
// ---------------------------------------------------------------------------
uint32_t performFetch(const AppSettings& settings, uint32_t expectedEpoch) {
    if (settings.demoMode) {
        generateDemoSnapshot(settings, expectedEpoch);
        return 3;  // Smooth periodic updates in demo mode
    }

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

    setStatusOnly(NET_CONNECTING, 0);
    uint32_t startMs = millis();

    FeedEndpoint chain[4];
    int chainLen = buildFailoverChain(settings, chain);
    const char* usedBadge = chain[0].badge;
    bool allRateLimited = true;
    int httpCode = -1;
    HTTPClient http;
    WiFiClient plainClient;
    WiFiClientSecure secureClient;
    WiFiClient* activeClient = nullptr;

    uint32_t nowMsAttempt = millis();
    bool anyReady = false;
    for (int i = 0; i < chainLen; ++i) {
        int slot = mirrorHealthSlot(chain[i].badge);
        if (slot < 0 || static_cast<int32_t>(nowMsAttempt - s_feedCooldownUntilMs[slot]) >= 0) {
            anyReady = true;
            break;
        }
    }

    for (int attempt = 0; attempt < chainLen; ++attempt) {
        if (WiFi.status() != WL_CONNECTED) {
            setStatusOnly(NET_WIFI_ERROR, 0);
            return 5;
        }
        int slot = mirrorHealthSlot(chain[attempt].badge);
        if (anyReady && slot >= 0 && static_cast<int32_t>(millis() - s_feedCooldownUntilMs[slot]) < 0) {
            continue;  // Skip cooling-down mirror straight to healthy feed!
        }

        char url[CUSTOM_URL_MAX_LEN + 64];
        if (chain[attempt].isCustom) {
            strlcpy(url, chain[attempt].fmt, sizeof(url));
        } else {
            snprintf(url, sizeof(url), chain[attempt].fmt,
                     settings.homeLat, settings.homeLon, settings.radiusNm);
        }
        usedBadge = chain[attempt].badge;

        bool isHttps = (strncasecmp(url, "https://", 8) == 0);
        uint32_t reqTimeoutMs = (settings.radiusNm >= 150) ? 14000UL : 8500UL;
        http.useHTTP10(true);
        http.setConnectTimeout(6500);
        http.setTimeout(reqTimeoutMs);
        http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
        http.setUserAgent(APP_NAME "/" APP_VERSION " (ESP32)");

        bool began = false;
        if (isHttps) {
            secureClient.setInsecure();
            secureClient.setTimeout(10);
            activeClient = &secureClient;
            began = http.begin(secureClient, url);
        } else {
            plainClient.setTimeout(10);
            activeClient = &plainClient;
            began = http.begin(plainClient, url);
        }

        if (!began) {
            Serial.printf("[adsb] %s http.begin() failed\n", usedBadge);
            allRateLimited = false;
            continue;
        }

        http.addHeader("Accept", "application/json");
        httpCode = http.GET();

        if (httpCode == HTTP_CODE_OK) {
            allRateLimited = false;
            if (slot >= 0) {
                s_feedFailCount[slot] = 0;
                s_feedCooldownUntilMs[slot] = 0;
            }
            if (attempt > 0) {
                Serial.printf("[adsb] Failover succeeded via %s\n", usedBadge);
            }
            break;
        }

        if (slot >= 0) {
            if (s_feedFailCount[slot] < 250) ++s_feedFailCount[slot];
            if (s_feedFailCount[slot] >= FEED_FAIL_THRESH) {
                s_feedCooldownUntilMs[slot] = millis() + FEED_COOLDOWN_MS;
                Serial.printf("[adsb] %s tripped circuit breaker (5m cooldown)\n", usedBadge);
            }
        }
        if (httpCode != 429) allRateLimited = false;
        Serial.printf("[adsb] %s returned HTTP %d%s\n", usedBadge, httpCode,
                      (attempt + 1 < chainLen) ? " -> failing over..." : "");
        http.end();
        if (s_settingsEpoch != expectedEpoch) return 0;
    }

    if (httpCode != HTTP_CODE_OK) {
        if (allRateLimited && httpCode == 429) {
            Serial.println("[adsb] All feeds rate limited (429); backing off 60s");
            setStatusOnly(NET_RATE_LIMITED, 429);
            return (defaultWaitSec > 60) ? defaultWaitSec : 60;
        }
        Serial.printf("[adsb] All feeds failed (last HTTP %d)\n", httpCode);
        setStatusOnly(NET_HTTP_ERROR, static_cast<int16_t>(httpCode));
        return defaultWaitSec;
    }

    if (s_settingsEpoch != expectedEpoch) {
        http.end();
        return 0;
    }

    // TRUE STREAMING PARSER: parses ONE aircraft object at a time (<1 KB peak RAM!)
    // Eliminates NoMemory / JSON ERR at 150nm, 200nm, and 250nm even with 400+ planes!
    JsonDocument acFilter;
    buildFilterObject(acFilter.to<JsonObject>());
    JsonDocument acDoc;

    BufferedStream buffered(http.getStream(), 9000UL);
    buffered.setConnectedCheck(activeClient);

    if (!buffered.seekAircraftArray()) {
        http.end();
        Serial.println("[adsb] JSON parse error: 'ac'/'aircraft' array not found");
        setStatusOnly(NET_JSON_ERROR, 200);
        return defaultWaitSec;
    }

    memset(&s_workSnapshot, 0, sizeof(s_workSnapshot));
    s_workSnapshot.closestAirborneIdx = -1;
    uint16_t kept     = 0;
    uint16_t inRange  = 0;
    uint16_t milCnt   = 0;
    uint16_t watchCnt = 0;
    uint16_t parsed   = 0;
    bool     firstErr = false;

    for (;;) {
        int nc = buffered.skipWsAndComma();
        if (nc < 0 || nc == ']') {
            if (nc == ']') buffered.read();
            break;
        }
        if (nc != '{') {
            Serial.printf("[adsb] Stream stop: unexpected char '%c' after %u objs\n",
                          static_cast<char>(nc), parsed);
            if (parsed == 0) firstErr = true;
            break;
        }

        if ((parsed & 7) == 0 && s_settingsEpoch != expectedEpoch) {
            http.end();
            Serial.println("[adsb] Cancelled stale streaming fetch after settings change");
            return 0;
        }

        acDoc.clear();
        DeserializationError err = deserializeJson(acDoc, buffered,
                                                   DeserializationOption::Filter(acFilter));
        if (err) {
            Serial.printf("[adsb] Stream object err after %u objs: %s\n", parsed, err.c_str());
            if (parsed == 0) firstErr = true;
            break;
        }
        ++parsed;

        JsonObject obj = acDoc.as<JsonObject>();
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
        ac.category   = parseCategory(obj["category"] | "");
        ac.dbFlags    = static_cast<uint8_t>(obj["dbFlags"] | 0);
        if (ac.dbFlags & DBFLAG_MILITARY) ++milCnt;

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

        ac.approaching = isApproachingHome(ac.bearingDeg, ac.headingDeg, ac.speedKt, ac.hasHeading, ac.onGround);
        computeCpa(ac);
        ac.watched     = AudioAlerts::matchesWatchlist(ac, settings.watchlist);
        if (ac.watched) ++watchCnt;

        const char* emergStr = obj["emergency"].is<const char*>() ? obj["emergency"].as<const char*>() : "";
        ac.emergency = isEmergencyAircraft(ac.squawk, emergStr);

        recordUniqueAndStats(ac);
        recordFlyoverIfNotable(ac, settings, millis());
        insertClosest(s_workSnapshot.aircraft, kept, ac);
    }

    http.end();

    if (firstErr) {
        setStatusOnly(NET_JSON_ERROR, 200);
        return defaultWaitSec;
    }

    if (s_settingsEpoch != expectedEpoch) {
        Serial.println("[adsb] Discarded stale fetch after settings change");
        return 0;
    }

    for (uint16_t i = 0; i < kept; ++i) {
        if (s_workSnapshot.aircraft[i].emergency) {
            s_workSnapshot.anyEmergency = true;
        }
        if (s_workSnapshot.closestAirborneIdx < 0 && !s_workSnapshot.aircraft[i].onGround) {
            s_workSnapshot.closestAirborneIdx = static_cast<int16_t>(i);
        }
    }

    s_workSnapshot.count           = kept;
    s_workSnapshot.totalInRange    = inRange;
    s_workSnapshot.milCount        = milCnt;
    s_workSnapshot.watchCount      = watchCnt;
    s_workSnapshot.wifiRssi        = static_cast<int8_t>(WiFi.RSSI());
    s_workSnapshot.status          = NET_OK;
    s_workSnapshot.lastHttpCode    = 200;
    s_workSnapshot.lastUpdateMs    = millis();
    s_workSnapshot.fetchDurationMs = millis() - startMs;
    s_workSnapshot.freeHeapBytes   = ESP.getFreeHeap();
    strlcpy(s_workSnapshot.activeFeed, usedBadge, sizeof(s_workSnapshot.activeFeed));

    commitSnapshot(s_workSnapshot, expectedEpoch);

    Serial.printf("[adsb] OK [%s]: %u/%u (mil:%u, %ums, rssi:%ddBm, heap:%uB)\n",
                  usedBadge, kept, inRange, milCnt, s_workSnapshot.fetchDurationMs,
                  s_workSnapshot.wifiRssi, s_workSnapshot.freeHeapBytes);
    return defaultWaitSec;
}

void fetchTask(void* /*param*/) {
    vTaskDelay(pdMS_TO_TICKS(250));
    uint32_t nextFetchMs = 0;

    for (;;) {
        if (s_paused) {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(250));
            continue;
        }

        AppSettings localSettings;
        uint32_t epoch = 0;
        char csBuf[10] = {0};
        char hexBuf[8] = {0};
        bool doInfo = false;

        if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(200)) == pdTRUE) {
            localSettings = s_activeSettings;
            epoch = s_settingsEpoch;
            if (s_infoPending) {
                strlcpy(csBuf, s_pendingCallsign, sizeof(csBuf));
                strlcpy(hexBuf, s_pendingHex, sizeof(hexBuf));
                s_infoPending = false;
                doInfo = (localSettings.routeLookup && !localSettings.demoMode &&
                          (csBuf[0] != '\0' || hexBuf[0] != '\0'));
            }
            xSemaphoreGive(s_mutex);
        } else {
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }

        if (doInfo && !s_paused) {
            s_inFetch = true;
            performTargetInfoLookup(csBuf, hexBuf);
            s_inFetch = false;
        }

        uint32_t nowMs = millis();
        if (s_forceRefresh || static_cast<int32_t>(nowMs - nextFetchMs) >= 0) {
            s_forceRefresh = false;
            s_inFetch = true;
            uint32_t waitSec = performFetch(localSettings, epoch);
            s_inFetch = false;
            nextFetchMs = millis() + (waitSec * 1000UL);
        }

        // Lightweight async webhook dispatch (Discord / ntfy / Home Assistant)
        if (!s_paused && s_whPending && localSettings.webhookUrl[0] != '\0' && WiFi.status() == WL_CONNECTED) {
            char msgCopy[sizeof(s_whPendingMsg)];
            strlcpy(msgCopy, s_whPendingMsg, sizeof(msgCopy));
            s_whPending = false;
            s_inFetch = true;
            sendWebhookIfPending(localSettings.webhookUrl, msgCopy);
            s_inFetch = false;
        }

        // Keyless live METAR lookup every 10 min for first 4-char ICAO airport marker
        if (!s_paused && !localSettings.demoMode && WiFi.status() == WL_CONNECTED) {
            char icao[6];
            if (extractFirstIcao(localSettings.airportsStr, icao)) {
                bool changed = (strcmp(icao, s_lastMetarStation) != 0);
                if (changed || static_cast<int32_t>(millis() - s_nextMetarMs) >= 0) {
                    strlcpy(s_lastMetarStation, icao, sizeof(s_lastMetarStation));
                    s_inFetch = true;
                    performMetarLookup(icao);
                    s_inFetch = false;
                    s_nextMetarMs = millis() + METAR_REFRESH_MS;
                }
            } else if (s_lastMetarStation[0] != '\0') {
                s_lastMetarStation[0] = '\0';
                MetarInfo empty;
                memset(&empty, 0, sizeof(empty));
                setSnapshotMetar(empty);
            }
        }

        uint32_t remainingMs = (static_cast<int32_t>(nextFetchMs - millis()) > 0)
                                   ? (nextFetchMs - millis())
                                   : 200UL;
        if (remainingMs > 5000UL) remainingMs = 5000UL;
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(remainingMs));
    }
}

} // namespace

namespace AdsbClient {

void start(const AppSettings& initialSettings) {
    if (s_mutex == nullptr) {
        s_mutex = xSemaphoreCreateMutex();
    }
    memset(&s_snapshot, 0, sizeof(s_snapshot));
    memset(s_seenHexes, 0, sizeof(s_seenHexes));
    memset(&s_sessionStats, 0, sizeof(s_sessionStats));
    s_snapshot.status = NET_IDLE;
    s_snapshot.closestAirborneIdx = -1;
    s_snapshot.wifiRssi = -127;
    s_activeSettings = initialSettings;
    s_forceRefresh = true;

    if (s_taskHandle == nullptr) {
        xTaskCreatePinnedToCore(
            fetchTask,
            "adsb_fetch",
            12288,
            nullptr,
            1,
            &s_taskHandle,
            0
        );
    }
}

void updateSettings(const AppSettings& newSettings, bool requestImmediateFetch) {
    if (s_mutex == nullptr) return;
    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(200)) == pdTRUE) {
        s_activeSettings = newSettings;
        if (requestImmediateFetch) {
            ++s_settingsEpoch;
            s_forceRefresh = true;
        }
        xSemaphoreGive(s_mutex);
    }
    if (requestImmediateFetch && s_taskHandle != nullptr) {
        xTaskNotifyGive(s_taskHandle);
    }
}

void triggerRefresh() {
    s_forceRefresh = true;
    if (s_taskHandle != nullptr) {
        xTaskNotifyGive(s_taskHandle);
    }
}

void requestTargetInfo(const char* callsign, const char* hex) {
    if (s_mutex == nullptr) return;

    if ((!callsign || callsign[0] == '\0') && (!hex || hex[0] == '\0')) {
        if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            memset(&s_snapshot.route, 0, sizeof(s_snapshot.route));
            s_pendingCallsign[0] = '\0';
            s_pendingHex[0] = '\0';
            s_infoPending = false;
            xSemaphoreGive(s_mutex);
        }
        return;
    }

    RouteInfo cached;
    bool hit = findCachedInfo(callsign, hex, cached);

    if (xSemaphoreTake(s_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        if (hit) {
            s_snapshot.route = cached;
            s_infoPending = false;
        } else {
            memset(&s_snapshot.route, 0, sizeof(s_snapshot.route));
            strlcpy(s_pendingCallsign, callsign ? callsign : "", sizeof(s_pendingCallsign));
            strlcpy(s_pendingHex, hex ? hex : "", sizeof(s_pendingHex));
            s_infoPending = true;
        }
        xSemaphoreGive(s_mutex);
    }

    if (!hit && s_taskHandle != nullptr) {
        xTaskNotifyGive(s_taskHandle);
    }
}

void setPaused(bool paused) {
    s_paused = paused;
    if (!paused && s_taskHandle != nullptr) {
        xTaskNotifyGive(s_taskHandle);
    }
}

bool isBusy() {
    return s_inFetch;
}

void getSnapshot(RadarSnapshot& out) {
    // Sequence-checked fast copy: skips ~5.5 KB memcpy when Core 0 hasn't updated.
    if (s_mutex != nullptr && xSemaphoreTake(s_mutex, pdMS_TO_TICKS(10)) == pdTRUE) {
        if (out.seq != s_snapshot.seq || s_snapshot.seq == 0) {
            out = s_snapshot;
        }
        xSemaphoreGive(s_mutex);
    }
}

uint8_t getFlyoverLog(FlyoverEntry out[MAX_FLYOVER_LOG]) {
    uint8_t cnt = s_flyoverCnt;
    for (uint8_t i = 0; i < cnt; ++i) {
        uint8_t idx = static_cast<uint8_t>((s_flyoverHead + MAX_FLYOVER_LOG - 1 - i) % MAX_FLYOVER_LOG);
        out[i] = s_flyovers[idx];
    }
    return cnt;
}

void getFeedHealth(FeedHealth out[4]) {
    static const char* BADGES[4] = {"FI", "FI3", "APL", "LOL"};
    uint32_t now = millis();
    for (int i = 0; i < 4; ++i) {
        out[i].badge       = BADGES[i];
        out[i].fails       = s_feedFailCount[i];
        out[i].coolingDown = (static_cast<int32_t>(now - s_feedCooldownUntilMs[i]) < 0);
    }
}

} // namespace AdsbClient
