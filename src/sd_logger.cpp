#include "sd_logger.h"

#include <SD.h>
#include <SPI.h>
#include <cstring>
#include <ctime>

namespace {

constexpr const char* LOG_DIR        = "/logs";
constexpr size_t      LOG_CD_SLOTS   = 24;
constexpr uint32_t    LOG_COOLDOWN_MS = 300000UL;  // 5 min cooldown per aircraft hex

struct LogCooldown {
    char     hex[8];
    uint32_t lastLogMs;
};

SPIClass    s_sdSpi(VSPI);
bool        s_mounted      = false;
uint32_t    s_lastStamp    = 0;
LogCooldown s_cooldowns[LOG_CD_SLOTS];
uint8_t     s_cdNext       = 0;

bool isOnCooldown(const char* hex, uint32_t nowMs) {
    if (!hex || hex[0] == '\0') return true;
    for (size_t i = 0; i < LOG_CD_SLOTS; ++i) {
        if (s_cooldowns[i].hex[0] != '\0' && strcmp(s_cooldowns[i].hex, hex) == 0) {
            return (nowMs - s_cooldowns[i].lastLogMs) < LOG_COOLDOWN_MS;
        }
    }
    return false;
}

void markCooldown(const char* hex, uint32_t nowMs) {
    for (size_t i = 0; i < LOG_CD_SLOTS; ++i) {
        if (s_cooldowns[i].hex[0] != '\0' && strcmp(s_cooldowns[i].hex, hex) == 0) {
            s_cooldowns[i].lastLogMs = nowMs;
            return;
        }
    }
    strlcpy(s_cooldowns[s_cdNext].hex, hex, sizeof(s_cooldowns[0].hex));
    s_cooldowns[s_cdNext].lastLogMs = nowMs;
    s_cdNext = static_cast<uint8_t>((s_cdNext + 1) % LOG_CD_SLOTS);
}

bool isSafeFilename(const char* name) {
    if (!name || name[0] == '\0') return false;
    if (strstr(name, "..") != nullptr || strchr(name, '/') != nullptr || strchr(name, '\\') != nullptr) {
        return false;
    }
    size_t len = strlen(name);
    return (len >= 5 && len <= 32 && strcmp(name + len - 4, ".csv") == 0);
}

void currentLogPathAndTime(char* pathBuf, size_t pathSize, char* timeBuf, size_t timeSize) {
    struct tm timeinfo;
    if (getLocalTime(&timeinfo, 0)) {
        snprintf(pathBuf, pathSize, "%s/%04d-%02d-%02d.csv", LOG_DIR,
                 timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday);
        snprintf(timeBuf, timeSize, "%04d-%02d-%02dT%02d:%02d:%02d",
                 timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday,
                 timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
    } else {
        snprintf(pathBuf, pathSize, "%s/flightlog.csv", LOG_DIR);
        snprintf(timeBuf, timeSize, "up+%lus", static_cast<unsigned long>(millis() / 1000UL));
    }
}

} // namespace

namespace SdLogger {

bool begin(bool enabled) {
    if (!enabled) {
        if (s_mounted) {
            SD.end();
            s_mounted = false;
            Serial.println("[sd] Unmounted (buffers freed)");
        }
        return false;
    }
    if (s_mounted) return true;

    memset(s_cooldowns, 0, sizeof(s_cooldowns));
    s_sdSpi.begin(CYD_SD_SCK, CYD_SD_MISO, CYD_SD_MOSI, CYD_SD_CS);

    if (!SD.begin(CYD_SD_CS, s_sdSpi, 4000000)) {
        Serial.println("[sd] No microSD card detected (logging skipped)");
        s_mounted = false;
        return false;
    }

    if (!SD.exists(LOG_DIR)) {
        SD.mkdir(LOG_DIR);
    }
    s_mounted = true;
    Serial.printf("[sd] Mounted OK (%llu MB)\n",
                  static_cast<unsigned long long>(SD.cardSize() / (1024ULL * 1024ULL)));
    return true;
}

bool isMounted() {
    return s_mounted;
}

void logSnapshot(const RadarSnapshot& snapshot, const AppSettings& settings, uint32_t nowMs) {
    if (!settings.sdLogEnabled || !s_mounted) return;
    if (snapshot.status != NET_OK || snapshot.lastUpdateMs == 0 || snapshot.lastUpdateMs == s_lastStamp) {
        return;
    }
    s_lastStamp = snapshot.lastUpdateMs;

    char pathBuf[40];
    char timeBuf[28];
    currentLogPathAndTime(pathBuf, sizeof(pathBuf), timeBuf, sizeof(timeBuf));

    File f;
    bool opened = false;

    for (uint16_t i = 0; i < snapshot.count; ++i) {
        const AircraftData& ac = snapshot.aircraft[i];
        const char* reason = nullptr;
        if (ac.emergency)                            reason = "EMG";
        else if (ac.watched)                         reason = "WATCH";
        else if (ac.dbFlags & DBFLAG_MILITARY)       reason = "MIL";
        else if (ac.dbFlags & DBFLAG_INTERESTING)    reason = "GOV";

        if (!reason || isOnCooldown(ac.hex, nowMs)) continue;

        if (!opened) {
            bool isNew = !SD.exists(pathBuf);
            f = SD.open(pathBuf, FILE_APPEND);
            if (!f) {
                Serial.println("[sd] ERROR: failed to open log file");
                return;
            }
            if (isNew) {
                f.println("time,reason,callsign,hex,reg,type,alt_ft,spd_kt,hdg,dist_nm,squawk,lat,lon");
            }
            opened = true;
        }

        f.printf("%s,%s,%s,%s,%s,%s,%ld,%.0f,%.0f,%.1f,%s,%.5f,%.5f\n",
                 timeBuf, reason, ac.callsign, ac.hex, ac.reg, ac.type,
                 static_cast<long>(ac.altitudeFt), ac.speedKt, ac.headingDeg,
                 ac.distanceNm, ac.squawk, ac.lat, ac.lon);
        markCooldown(ac.hex, nowMs);
    }

    if (opened) {
        f.close();
    }
}

void listLogsJson(String& outJson) {
    outJson = "[";
    if (!s_mounted) {
        outJson += "]";
        return;
    }

    File dir = SD.open(LOG_DIR);
    if (!dir || !dir.isDirectory()) {
        outJson += "]";
        return;
    }

    bool first = true;
    int count = 0;
    File entry = dir.openNextFile();
    while (entry && count < 30) {
        if (!entry.isDirectory()) {
            String name = entry.name();
            int slash = name.lastIndexOf('/');
            if (slash >= 0) name = name.substring(slash + 1);
            if (!first) outJson += ",";
            outJson += "{\"name\":\"";
            outJson += name;
            outJson += "\",\"size\":";
            outJson += String(static_cast<unsigned long>(entry.size()));
            outJson += "}";
            first = false;
            ++count;
        }
        entry.close();
        entry = dir.openNextFile();
    }
    dir.close();
    outJson += "]";
}

bool openLogFile(const char* /*filename*/, void* /*outFileHandle*/) {
    return false;
}

bool readLogToString(const char* filename, String& outContent, size_t maxBytes) {
    if (!s_mounted || !isSafeFilename(filename)) return false;
    char path[48];
    snprintf(path, sizeof(path), "%s/%s", LOG_DIR, filename);
    if (!SD.exists(path)) return false;

    File f = SD.open(path, FILE_READ);
    if (!f) return false;

    size_t sz = f.size();
    bool truncated = false;
    if (sz > maxBytes) {
        // Return tail of large daily files while preserving CSV header & whole lines
        f.seek(sz - maxBytes);
        while (f.available() && f.read() != '\n') {}
        sz = f.available();
        truncated = true;
    }

    static const char* CSV_HEADER = "time,reason,callsign,hex,reg,type,alt_ft,spd_kt,hdg,dist_nm,squawk,lat,lon\n";
    outContent = "";
    outContent.reserve(sz + (truncated ? strlen(CSV_HEADER) : 0) + 4);
    if (truncated) {
        outContent += CSV_HEADER;
    }
    uint8_t buf[256];
    size_t total = 0;
    while (total < sz && f.available()) {
        size_t toRead = min(sizeof(buf), sz - total);
        int n = f.read(buf, toRead);
        if (n <= 0) break;
        outContent.concat(reinterpret_cast<const char*>(buf), static_cast<size_t>(n));
        total += static_cast<size_t>(n);
    }
    f.close();
    return true;
}

} // namespace SdLogger
