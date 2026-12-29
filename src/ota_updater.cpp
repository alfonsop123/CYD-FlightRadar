#include "ota_updater.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Update.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <cstring>

#include "config.h"

namespace {

char s_statusMsg[64] = "idle";

void setStatus(const char* msg) {
    strlcpy(s_statusMsg, msg, sizeof(s_statusMsg));
    Serial.printf("[ota] %s\n", s_statusMsg);
}

void drawProgressScreen(TFT_eSPI& tft, const char* title, const char* sub, int pct) {
    tft.fillScreen(COL_BLACK);
    tft.drawRoundRect(10, 10, SCREEN_W - 20, SCREEN_H - 20, 8, COL_GRID_OUTER);
    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(COL_SWEEP_LEAD, COL_BLACK);
    tft.drawString(title, SCREEN_W / 2, 46, 4);

    tft.setTextColor(COL_WHITE, COL_BLACK);
    if (sub) tft.drawString(sub, SCREEN_W / 2, 92, 2);

    if (pct >= 0) {
        int barX = 36, barY = 132, barW = SCREEN_W - 72, barH = 22;
        tft.drawRect(barX, barY, barW, barH, COL_WHITE);
        int fillW = (constrain(pct, 0, 100) * (barW - 4)) / 100;
        tft.fillRect(barX + 2, barY + 2, fillW, barH - 4, COL_SWEEP_LEAD);
        char pctStr[16];
        snprintf(pctStr, sizeof(pctStr), "%d%%", constrain(pct, 0, 100));
        tft.setTextColor(COL_WHITE, COL_BLACK);
        tft.drawString(pctStr, SCREEN_W / 2, 166, 2);
    }
}

void updateProgressBar(TFT_eSPI& tft, int pct) {
    int barX = 36, barY = 132, barW = SCREEN_W - 72, barH = 22;
    int fillW = (constrain(pct, 0, 100) * (barW - 4)) / 100;
    tft.fillRect(barX + 2, barY + 2, fillW, barH - 4, COL_SWEEP_LEAD);
    char pctStr[16];
    snprintf(pctStr, sizeof(pctStr), "%d%%", constrain(pct, 0, 100));
    tft.fillRect(SCREEN_W / 2 - 30, 162, 60, 22, COL_BLACK);
    tft.setTextDatum(TC_DATUM);
    tft.setTextColor(COL_WHITE, COL_BLACK);
    tft.drawString(pctStr, SCREEN_W / 2, 166, 2);
}

// Simple semver compare: returns true if `remoteTag` (e.g. "v1.5.0") > `current` ("1.4.0")
bool isNewerVersion(const char* remoteTag, const char* current) {
    if (!remoteTag || !current) return false;
    if (remoteTag[0] == 'v' || remoteTag[0] == 'V') ++remoteTag;
    int rMaj = 0, rMin = 0, rPat = 0;
    int cMaj = 0, cMin = 0, cPat = 0;
    sscanf(remoteTag, "%d.%d.%d", &rMaj, &rMin, &rPat);
    sscanf(current, "%d.%d.%d", &cMaj, &cMin, &cPat);
    if (rMaj != cMaj) return rMaj > cMaj;
    if (rMin != cMin) return rMin > cMin;
    return rPat > cPat;
}

} // namespace

namespace OtaUpdater {

const char* lastStatus() {
    return s_statusMsg;
}

bool checkAndInstallFromGitHub(TFT_eSPI& tft) {
    if (WiFi.status() != WL_CONNECTED) {
        setStatus("No Wi-Fi connection");
        return false;
    }

    drawProgressScreen(tft, "OTA UPDATE", "Checking GitHub Releases...", -1);
    setStatus("Checking GitHub Releases...");

    String assetUrl;
    String tagName;

    {
        WiFiClientSecure client;
        client.setInsecure();
        client.setTimeout(10);

        HTTPClient http;
        http.useHTTP10(true);
        http.setConnectTimeout(8000);
        http.setTimeout(10000);
        http.setUserAgent(APP_NAME "/" APP_VERSION " (ESP32)");
        http.addHeader("Accept", "application/vnd.github+json");

        if (!http.begin(client, GITHUB_RELEASES_API)) {
            setStatus("GitHub API begin failed");
            return false;
        }

        int code = http.GET();
        if (code == 404) {
            http.end();
            setStatus("No GitHub release published yet");
            drawProgressScreen(tft, "OTA UPDATE", "No release found yet", -1);
            delay(1500);
            return false;
        }
        if (code != HTTP_CODE_OK) {
            char msg[48];
            snprintf(msg, sizeof(msg), "GitHub API HTTP %d", code);
            http.end();
            setStatus(msg);
            drawProgressScreen(tft, "OTA UPDATE", msg, -1);
            delay(1500);
            return false;
        }

        JsonDocument filter;
        filter["tag_name"] = true;
        filter["assets"][0]["name"] = true;
        filter["assets"][0]["browser_download_url"] = true;

        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, http.getStream(),
                                                   DeserializationOption::Filter(filter));
        http.end();

        if (err) {
            setStatus("Failed parsing release JSON");
            drawProgressScreen(tft, "OTA UPDATE", "Release JSON error", -1);
            delay(1500);
            return false;
        }

        tagName = doc["tag_name"] | "";
        if (!isNewerVersion(tagName.c_str(), APP_VERSION)) {
            char msg[64];
            snprintf(msg, sizeof(msg), "Up to date (v%s)", APP_VERSION);
            setStatus(msg);
            drawProgressScreen(tft, "UP TO DATE", msg, -1);
            delay(1400);
            return false;
        }

        JsonArray assets = doc["assets"].as<JsonArray>();
        for (JsonObject a : assets) {
            const char* name = a["name"] | "";
            if (strcmp(name, CYD_OTA_ASSET_NAME) == 0) {
                assetUrl = a["browser_download_url"] | "";
                break;
            }
        }
    }

    if (assetUrl.length() == 0) {
        setStatus("Matching variant .bin missing");
        drawProgressScreen(tft, "OTA UPDATE", "Variant binary not found", -1);
        delay(1500);
        return false;
    }

    String dlMsg = String("Downloading ") + tagName + "...";
    setStatus(dlMsg.c_str());
    drawProgressScreen(tft, "OTA UPDATE", dlMsg.c_str(), 0);

    WiFiClientSecure client;
    client.setInsecure();
    client.setTimeout(15);

    HTTPClient http;
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setConnectTimeout(10000);
    http.setTimeout(20000);
    http.setUserAgent(APP_NAME "/" APP_VERSION " (ESP32)");

    if (!http.begin(client, assetUrl)) {
        setStatus("Firmware download begin failed");
        return false;
    }

    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        char msg[48];
        snprintf(msg, sizeof(msg), "Download HTTP %d", code);
        http.end();
        setStatus(msg);
        drawProgressScreen(tft, "OTA FAILED", msg, -1);
        delay(1800);
        return false;
    }

    int contentLen = http.getSize();
    if (!Update.begin(contentLen > 0 ? static_cast<size_t>(contentLen) : UPDATE_SIZE_UNKNOWN)) {
        http.end();
        setStatus("Update.begin() failed");
        drawProgressScreen(tft, "OTA FAILED", "Not enough OTA space", -1);
        delay(1800);
        return false;
    }

    WiFiClient* stream = http.getStreamPtr();
    uint8_t buf[1024];
    int written = 0;
    int lastPct = -1;
    uint32_t lastDataMs = millis();

    while (http.connected() && (contentLen <= 0 || written < contentLen)) {
        int avail = stream->available();
        if (avail > 0) {
            size_t toRead = min(static_cast<size_t>(avail), sizeof(buf));
            int n = stream->readBytes(buf, toRead);
            if (n > 0) {
                if (Update.write(buf, static_cast<size_t>(n)) != static_cast<size_t>(n)) {
                    Update.abort();
                    http.end();
                    setStatus("Flash write error");
                    drawProgressScreen(tft, "OTA FAILED", "Flash write error", -1);
                    delay(1800);
                    return false;
                }
                written += n;
                lastDataMs = millis();
                if (contentLen > 0) {
                    int pct = (written * 100) / contentLen;
                    if (pct != lastPct && (pct % 2 == 0 || pct == 100)) {
                        lastPct = pct;
                        updateProgressBar(tft, pct);
                    }
                }
            }
        } else {
            if ((millis() - lastDataMs) > 15000UL) {
                Update.abort();
                http.end();
                setStatus("Download timed out");
                drawProgressScreen(tft, "OTA FAILED", "Download timed out", -1);
                delay(1800);
                return false;
            }
            delay(5);
        }
    }

    http.end();

    if (!Update.end(true)) {
        setStatus("Update.end() verification failed");
        drawProgressScreen(tft, "OTA FAILED", "Verify failed", -1);
        delay(1800);
        return false;
    }

    setStatus("OTA complete - rebooting");
    drawProgressScreen(tft, "UPDATED!", "Rebooting...", 100);
    delay(1200);
    ESP.restart();
    return true;
}

} // namespace OtaUpdater
