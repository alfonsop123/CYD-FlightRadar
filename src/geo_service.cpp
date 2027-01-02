#include "geo_service.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "adsb_client.h"
#include "config.h"

namespace {

// Prevents concurrent dual-TLS sessions between Core 0 (ADS-B) and Core 1 (Geo/Airports)
struct PauseAdsbGuard {
    PauseAdsbGuard() {
        AdsbClient::setPaused(true);
        uint32_t start = millis();
        while (AdsbClient::isBusy() && (millis() - start) < 3500UL) {
            delay(15);
        }
    }
    ~PauseAdsbGuard() {
        AdsbClient::setPaused(false);
    }
};

String urlEncode(const String& s) {
    String out;
    out.reserve(s.length() * 2);
    const char* hex = "0123456789ABCDEF";
    for (size_t i = 0; i < s.length(); ++i) {
        uint8_t c = static_cast<uint8_t>(s[i]);
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else if (c == ' ') {
            out += '+';
        } else {
            out += '%';
            out += hex[(c >> 4) & 0x0F];
            out += hex[c & 0x0F];
        }
    }
    return out;
}

float quickDistNm(double lat1, double lon1, double lat2, double lon2) {
    constexpr double D2R = 0.017453292519943295;
    double dLat = (lat2 - lat1) * D2R;
    double dLon = (lon2 - lon1) * D2R;
    double a = sin(dLat * 0.5) * sin(dLat * 0.5) +
               cos(lat1 * D2R) * cos(lat2 * D2R) * sin(dLon * 0.5) * sin(dLon * 0.5);
    return static_cast<float>(EARTH_RADIUS_NM * 2.0 * atan2(sqrt(a), sqrt(max(0.0, 1.0 - a))));
}

} // namespace

namespace GeoService {

bool geocodeAddress(const char* query, double& outLat, double& outLon,
                    String& outName, String& outError) {
    outName = "";
    outError = "";
    if (!query || strlen(query) < 2) {
        outError = "Type at least 2 characters";
        return false;
    }
    if (WiFi.status() != WL_CONNECTED) {
        outError = "Wi-Fi offline";
        return false;
    }

    PauseAdsbGuard guard;

    String url = "https://nominatim.openstreetmap.org/search?format=json&limit=1&q=" + urlEncode(query);
    WiFiClientSecure client;
    client.setInsecure();
    client.setTimeout(8);

    HTTPClient http;
    http.useHTTP10(true);
    http.setConnectTimeout(6000);
    http.setTimeout(8000);
    http.setUserAgent(APP_NAME "/" APP_VERSION " (github@multiple-uses.site)");

    if (!http.begin(client, url) || http.GET() != HTTP_CODE_OK) {
        http.end();
        outError = "Geocoder unreachable";
        return false;
    }

    JsonDocument filter;
    filter[0]["lat"]          = true;
    filter[0]["lon"]          = true;
    filter[0]["display_name"] = true;
    JsonDocument doc;
    http.getStream().setTimeout(0);
    DeserializationError err = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
    http.end();

    if (err || !doc.is<JsonArray>() || doc.as<JsonArray>().size() == 0) {
        outError = "Address not found";
        return false;
    }

    JsonObject first = doc[0];
    double lat = strtod(first["lat"] | "0", nullptr);
    double lon = strtod(first["lon"] | "0", nullptr);
    if (!std::isfinite(lat) || !std::isfinite(lon) || (fabs(lat) < 0.0001 && fabs(lon) < 0.0001)) {
        outError = "Invalid coordinates returned";
        return false;
    }

    outLat  = lat;
    outLon  = lon;
    outName = first["display_name"] | "";
    return true;
}

bool findNearestAirports(double homeLat, double homeLon,
                         char* outAirportsStr, size_t outStrSize,
                         String& outSummary, String& outSource, String& outError,
                         String* outJsonArray) {
    outSummary = "";
    outSource  = "";
    outError   = "";
    if (outAirportsStr && outStrSize > 0) outAirportsStr[0] = '\0';
    if (outJsonArray) *outJsonArray = "[]";

    if (!std::isfinite(homeLat) || !std::isfinite(homeLon) ||
        (fabs(homeLat) < 0.0001 && fabs(homeLon) < 0.0001)) {
        outError = "Set Home Lat/Lon first";
        return false;
    }
    if (WiFi.status() != WL_CONNECTED) {
        outError = "Wi-Fi offline";
        return false;
    }

    PauseAdsbGuard guard;

    struct FoundApt { char code[6]; double lat; double lon; float dist; };
    FoundApt top[MAX_AIRPORTS];
    memset(top, 0, sizeof(top));
    int foundCnt = 0;

    auto insertApt = [&](const char* rawCode, double lat, double lon) {
        if (!rawCode || rawCode[0] == '\0') return;
        if (!std::isfinite(lat) || !std::isfinite(lon) || (fabs(lat) < 0.001 && fabs(lon) < 0.001)) return;
        char code[6];
        strlcpy(code, rawCode, sizeof(code));
        for (char* p = code; *p; ++p) {
            if (*p >= 'a' && *p <= 'z') *p = static_cast<char>(*p - 32);
        }
        float d = quickDistNm(homeLat, homeLon, lat, lon);
        for (int i = 0; i < foundCnt; ++i) {
            if (strcmp(top[i].code, code) == 0) return;
        }
        if (foundCnt < MAX_AIRPORTS || d < top[MAX_AIRPORTS - 1].dist) {
            int pos = (foundCnt < MAX_AIRPORTS) ? foundCnt : (MAX_AIRPORTS - 1);
            while (pos > 0 && d < top[pos - 1].dist) {
                if (pos < MAX_AIRPORTS) top[pos] = top[pos - 1];
                --pos;
            }
            strlcpy(top[pos].code, code, sizeof(top[pos].code));
            top[pos].lat  = lat;
            top[pos].lon  = lon;
            top[pos].dist = d;
            if (foundCnt < MAX_AIRPORTS) ++foundCnt;
        }
    };

    // Tier 1 & 2: Overpass primary + Kumi mirror
    // Use `nwr` (node + way + relation) + `out center` because major airports
    // are almost always mapped as polygon ways/relations in OpenStreetMap!
    // Filter by `icao` (4-letter codes, compatible with METAR) or `iata`.
    char query[280];
    snprintf(query, sizeof(query),
             "[out:json][timeout:10];("
             "nwr[\"aeroway\"=\"aerodrome\"][\"icao\"](around:250000,%.4f,%.4f);"
             "nwr[\"aeroway\"=\"aerodrome\"][\"iata\"](around:250000,%.4f,%.4f);"
             ");out center tags;",
             homeLat, homeLon, homeLat, homeLon);
    String body = "data=" + urlEncode(query);
    const char* mirrors[2] = {
        "https://overpass-api.de/api/interpreter",
        "https://overpass.kumi.systems/api/interpreter"
    };
    const char* mirrorNames[2] = {"Overpass", "Overpass-Kumi"};

    for (int m = 0; m < 2 && foundCnt == 0; ++m) {
        WiFiClientSecure client;
        client.setInsecure();
        client.setTimeout(12);
        HTTPClient http;
        http.useHTTP10(true);
        http.setConnectTimeout(6000);
        http.setTimeout(12000);
        http.setUserAgent(APP_NAME "/" APP_VERSION " (github@multiple-uses.site)");
        if (!http.begin(client, mirrors[m])) continue;
        http.addHeader("Content-Type", "application/x-www-form-urlencoded");
        int code = http.POST(body);
        if (code == HTTP_CODE_OK) {
            JsonDocument filter;
            filter["elements"][0]["lat"]           = true;
            filter["elements"][0]["lon"]           = true;
            filter["elements"][0]["center"]["lat"] = true;
            filter["elements"][0]["center"]["lon"] = true;
            filter["elements"][0]["tags"]["iata"]  = true;
            filter["elements"][0]["tags"]["icao"]  = true;
            JsonDocument doc;
            http.getStream().setTimeout(0);
            if (!deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter))) {
                for (JsonObject el : doc["elements"].as<JsonArray>()) {
                    const char* icao = el["tags"]["icao"] | "";
                    const char* iata = el["tags"]["iata"] | "";
                    const char* cs   = (icao[0] != '\0') ? icao : iata;
                    double lat = el["lat"].is<double>() ? el["lat"].as<double>()
                               : (el["center"]["lat"] | 0.0);
                    double lon = el["lon"].is<double>() ? el["lon"].as<double>()
                               : (el["center"]["lon"] | 0.0);
                    insertApt(cs, lat, lon);
                }
                if (foundCnt > 0) outSource = mirrorNames[m];
            }
        }
        http.end();
    }

    // Tier 3 fallback: OpenStreetMap Nominatim airport search
    if (foundCnt == 0) {
        double dLat = 1.6;
        double cosLat = fabs(cos(homeLat * 0.017453292519943295));
        double dLon = (cosLat > 0.2) ? (1.6 / cosLat) : 4.0;
        char nUrl[220];
        snprintf(nUrl, sizeof(nUrl),
                 "https://nominatim.openstreetmap.org/search?format=json&limit=8&q=international+airport"
                 "&viewbox=%.3f,%.3f,%.3f,%.3f&bounded=1&extratags=1",
                 homeLon - dLon, homeLat + dLat, homeLon + dLon, homeLat - dLat);

        WiFiClientSecure client;
        client.setInsecure();
        client.setTimeout(8);
        HTTPClient http;
        http.useHTTP10(true);
        http.setConnectTimeout(6000);
        http.setTimeout(8000);
        http.setUserAgent(APP_NAME "/" APP_VERSION " (github@multiple-uses.site)");
        if (http.begin(client, nUrl) && http.GET() == HTTP_CODE_OK) {
            JsonDocument filter;
            filter[0]["lat"]               = true;
            filter[0]["lon"]               = true;
            filter[0]["name"]              = true;
            filter[0]["extratags"]["iata"] = true;
            filter[0]["extratags"]["icao"] = true;
            JsonDocument doc;
            http.getStream().setTimeout(0);
            if (!deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter)) && doc.is<JsonArray>()) {
                int autoIdx = 1;
                for (JsonObject el : doc.as<JsonArray>()) {
                    const char* cs = el["extratags"]["icao"] | (el["extratags"]["iata"] | "");
                    char fallback[6];
                    if (!cs || cs[0] == '\0') {
                        snprintf(fallback, sizeof(fallback), "AP%d", autoIdx++);
                        cs = fallback;
                    }
                    insertApt(cs, strtod(el["lat"] | "0", nullptr), strtod(el["lon"] | "0", nullptr));
                }
                if (foundCnt > 0) outSource = "Nominatim";
            }
        }
        http.end();
    }

    if (foundCnt == 0) {
        outError = "All airport APIs busy - retry";
        return false;
    }

    String strBuild;
    String sumBuild;
    JsonDocument arrDoc;
    JsonArray arr = arrDoc.to<JsonArray>();
    for (int i = 0; i < foundCnt; ++i) {
        if (i > 0) { strBuild += ';'; sumBuild += ", "; }
        char seg[32];
        snprintf(seg, sizeof(seg), "%s:%.4f,%.4f", top[i].code, top[i].lat, top[i].lon);
        strBuild += seg;
        sumBuild += top[i].code;
        if (outJsonArray) {
            JsonObject o = arr.add<JsonObject>();
            o["code"] = top[i].code;
            o["lat"]  = top[i].lat;
            o["lon"]  = top[i].lon;
            o["dist"] = top[i].dist;
        }
    }
    if (outAirportsStr && outStrSize > 0) {
        strlcpy(outAirportsStr, strBuild.c_str(), outStrSize);
    }
    outSummary = sumBuild;
    if (outJsonArray) {
        *outJsonArray = "";
        serializeJson(arrDoc, *outJsonArray);
    }
    return true;
}

bool fetchAirportInfo(const char* icaoCode, String& outName, MetarInfo& outMetar) {
    outName = "";
    memset(&outMetar, 0, sizeof(outMetar));
    if (!icaoCode || strlen(icaoCode) != 4 || WiFi.status() != WL_CONNECTED) return false;

    PauseAdsbGuard guard;

    char url[96];
    snprintf(url, sizeof(url), AVIATION_WEATHER_METAR_FMT, icaoCode);

    WiFiClientSecure client;
    client.setInsecure();
    client.setTimeout(6);

    HTTPClient http;
    http.useHTTP10(true);
    http.setConnectTimeout(5000);
    http.setTimeout(7000);
    http.setUserAgent(APP_NAME "/" APP_VERSION " (ESP32)");

    if (!http.begin(client, url) || http.GET() != HTTP_CODE_OK) {
        http.end();
        return false;
    }

    JsonDocument filter;
    filter[0]["icaoId"] = true;
    filter[0]["name"]   = true;
    filter[0]["fltCat"] = true;
    filter[0]["wdir"]   = true;
    filter[0]["wspd"]   = true;
    filter[0]["temp"]   = true;
    filter[0]["visib"]  = true;
    filter[0]["altim"]  = true;

    JsonDocument doc;
    http.getStream().setTimeout(0);
    DeserializationError err = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
    http.end();

    if (err || !doc.is<JsonArray>() || doc.as<JsonArray>().size() == 0) return false;

    JsonObject obj = doc[0];
    outName = obj["name"] | "";
    strlcpy(outMetar.station, obj["icaoId"] | icaoCode, sizeof(outMetar.station));
    strlcpy(outMetar.fltCat, obj["fltCat"] | "VFR", sizeof(outMetar.fltCat));
    outMetar.windKt = static_cast<int16_t>(obj["wspd"] | 0);
    if (outMetar.windKt <= 0) {
        strlcpy(outMetar.windDir, "CALM", sizeof(outMetar.windDir));
    } else if (obj["wdir"].is<int>() || obj["wdir"].is<float>()) {
        snprintf(outMetar.windDir, sizeof(outMetar.windDir), "%03d", obj["wdir"].as<int>());
    } else if (obj["wdir"].is<const char*>()) {
        strlcpy(outMetar.windDir, obj["wdir"].as<const char*>(), sizeof(outMetar.windDir));
    } else {
        strlcpy(outMetar.windDir, "VRB", sizeof(outMetar.windDir));
    }
    if (obj["temp"].is<float>() || obj["temp"].is<int>()) {
        outMetar.tempC = static_cast<int16_t>(roundf(obj["temp"].as<float>()));
        outMetar.hasTemp = true;
    }
    if (obj["visib"].is<const char*>()) {
        strlcpy(outMetar.visib, obj["visib"].as<const char*>(), sizeof(outMetar.visib));
    } else if (obj["visib"].is<float>() || obj["visib"].is<int>()) {
        snprintf(outMetar.visib, sizeof(outMetar.visib), "%.1f", obj["visib"].as<float>());
    }
    outMetar.altim       = obj["altim"] | 0.0f;
    outMetar.valid       = true;
    outMetar.lastFetchMs = millis();
    return true;
}

bool findNearbyCities(double homeLat, double homeLon,
                      char* outCitiesStr, size_t outStrSize,
                      String& outSummary, String& outError) {
    outSummary = "";
    outError = "";
    if (outCitiesStr && outStrSize > 0) outCitiesStr[0] = '\0';
    if (!std::isfinite(homeLat) || !std::isfinite(homeLon) ||
        (fabs(homeLat) < 0.0001 && fabs(homeLon) < 0.0001)) {
        outError = "Set Home Lat/Lon first";
        return false;
    }
    if (WiFi.status() != WL_CONNECTED) {
        outError = "Wi-Fi offline";
        return false;
    }

    PauseAdsbGuard guard;

    char query[180];
    snprintf(query, sizeof(query),
             "[out:json][timeout:8];node[\"place\"~\"^(city|town)$\"](around:200000,%.4f,%.4f);out 18;",
             homeLat, homeLon);
    String body = "data=" + urlEncode(query);

    struct FoundCity { char name[14]; double lat; double lon; float dist; };
    FoundCity top[MAX_CITIES];
    memset(top, 0, sizeof(top));
    int foundCnt = 0;

    const char* mirrors[2] = {
        "https://overpass-api.de/api/interpreter",
        "https://overpass.kumi.systems/api/interpreter"
    };

    for (int m = 0; m < 2 && foundCnt == 0; ++m) {
        WiFiClientSecure client;
        client.setInsecure();
        client.setTimeout(9);
        HTTPClient http;
        http.useHTTP10(true);
        http.setConnectTimeout(5500);
        http.setTimeout(9000);
        http.setUserAgent(APP_NAME "/" APP_VERSION " (github@multiple-uses.site)");
        if (!http.begin(client, mirrors[m])) continue;
        http.addHeader("Content-Type", "application/x-www-form-urlencoded");
        if (http.POST(body) == HTTP_CODE_OK) {
            JsonDocument filter;
            filter["elements"][0]["lat"]          = true;
            filter["elements"][0]["lon"]          = true;
            filter["elements"][0]["tags"]["name"] = true;
            JsonDocument doc;
            http.getStream().setTimeout(0);
            if (!deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter))) {
                for (JsonObject el : doc["elements"].as<JsonArray>()) {
                    const char* rawName = el["tags"]["name"] | "";
                    if (!rawName || rawName[0] == '\0') continue;
                    double lat = el["lat"] | 0.0;
                    double lon = el["lon"] | 0.0;
                    float d = quickDistNm(homeLat, homeLon, lat, lon);
                    if (d < 3.0f) continue;  // Skip exact home dot center
                    char nm[14];
                    size_t nl = 0;
                    for (const char* p = rawName; *p && nl < 12; ++p) {
                        char c = *p;
                        if (c == ':' || c == ';' || c == ',') break;
                        if (c >= 32 && c <= 126) nm[nl++] = c;
                    }
                    nm[nl] = '\0';
                    if (nl == 0) continue;
                    bool dup = false;
                    for (int i = 0; i < foundCnt; ++i) {
                        if (strcasecmp(top[i].name, nm) == 0) { dup = true; break; }
                    }
                    if (dup) continue;
                    if (foundCnt < MAX_CITIES || d < top[MAX_CITIES - 1].dist) {
                        int pos = (foundCnt < MAX_CITIES) ? foundCnt : (MAX_CITIES - 1);
                        while (pos > 0 && d < top[pos - 1].dist) {
                            if (pos < MAX_CITIES) top[pos] = top[pos - 1];
                            --pos;
                        }
                        strlcpy(top[pos].name, nm, sizeof(top[pos].name));
                        top[pos].lat = lat;
                        top[pos].lon = lon;
                        top[pos].dist = d;
                        if (foundCnt < MAX_CITIES) ++foundCnt;
                    }
                }
            }
        }
        http.end();
    }

    if (foundCnt == 0) {
        outError = "No nearby cities returned";
        return false;
    }
    String build, sum;
    for (int i = 0; i < foundCnt; ++i) {
        if (i > 0) { build += ';'; sum += ", "; }
        char seg[40];
        snprintf(seg, sizeof(seg), "%s:%.3f,%.3f", top[i].name, top[i].lat, top[i].lon);
        build += seg;
        sum += top[i].name;
    }
    if (outCitiesStr && outStrSize > 0) strlcpy(outCitiesStr, build.c_str(), outStrSize);
    outSummary = sum;
    return true;
}

} // namespace GeoService
