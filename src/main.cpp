#include <Arduino.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <esp_bt.h>
#include <cmath>
#include <cstdlib>
#include <ctime>

#include "adsb_client.h"
#include "audio_alerts.h"
#include "config.h"
#include "geo_service.h"
#include "i18n.h"
#include "lan_web.h"
#include "ota_updater.h"
#include "portal.h"
#include "radar_ui.h"
#include "sd_logger.h"
#include "settings.h"
#include "settings_menu.h"
#include "touch_input.h"
#include "touch_manager.h"

namespace {

TFT_eSPI      g_tft;
RadarUI       g_ui(g_tft);
AppSettings   g_settings;
RadarSnapshot g_snapshot;

constexpr uint32_t LDR_SAMPLE_MS     = 120;
constexpr uint32_t WIFI_RECONNECT_MS = 30000;
constexpr uint32_t DIAG_INTERVAL_MS  = 15000;

uint32_t g_lastRenderMs    = 0;
uint32_t g_lastLdrMs       = 0;
uint32_t g_lastReconnectMs = 0;
uint32_t g_lastDiagMs      = 0;
uint32_t g_lastActivityMs  = 0;
uint32_t g_framesInWindow  = 0;
float    g_currentFps      = 0.0f;
float    g_smoothedDuty    = BL_DEFAULT_DUTY;
bool     g_lastQuietActive = false;
bool     g_tempMuted       = false;
bool     g_screenSleeping  = false;
bool     g_inSettingsMenu  = false;
uint32_t g_menuOpenedMs    = 0;

uint32_t frameIntervalMs() {
    uint8_t fps = g_settings.fpsCap;
    if (fps <= 15) return 66;
    if (fps <= 24) return 41;
    if (fps <= 30) return 33;
    return 22;  // 45 FPS turbo mode
}

const char* themeLabel(uint8_t theme, const LangStrings& L) {
    switch (theme) {
        case THEME_AMBER:   return L.thmAmber;
        case THEME_CYAN:    return L.thmCyan;
        case THEME_STEALTH: return L.thmStealth;
        case THEME_NIGHT:   return L.thmNight;
        case THEME_GREEN:
        default:            return L.thmGreen;
    }
}

const char* filterLabel(uint8_t filter, const LangStrings& L) {
    switch (filter) {
        case FILTER_AIR:   return L.fltAir;
        case FILTER_LOW:   return L.fltLow;
        case FILTER_HIGH:  return L.fltHigh;
        case FILTER_MIL:   return L.fltMil;
        case FILTER_WATCH: return L.fltWatch;
        case FILTER_ALL:
        default:           return L.fltAll;
    }
}

void setRgbLed(bool r, bool g, bool b) {
    digitalWrite(CYD_LED_R, r ? LOW : HIGH);
    digitalWrite(CYD_LED_G, g ? LOW : HIGH);
    digitalWrite(CYD_LED_B, b ? LOW : HIGH);
}

void applyBacklightImmediate(uint8_t duty) {
    if (duty < 15) duty = 15;
    g_smoothedDuty = static_cast<float>(duty);
    ledcWrite(BL_PWM_CHANNEL, duty);
}

void initBacklightPwm() {
    // Must be called AFTER g_tft.init() so TFT_eSPI never detaches GPIO 21 from LEDC!
    ledcSetup(BL_PWM_CHANNEL, BL_PWM_FREQ, BL_PWM_RES);
    ledcAttachPin(CYD_TFT_BL, BL_PWM_CHANNEL);
    applyBacklightImmediate(g_settings.brightness > 0 ? g_settings.brightness : BL_DEFAULT_DUTY);
}

void syncNtpTime() {
    if (WiFi.status() != WL_CONNECTED) return;
    if (!g_settings.quietEnabled && !g_settings.sdLogEnabled) return;
    long offsetSec = static_cast<long>(g_settings.tzOffsetHours) * 3600L;
    configTime(offsetSec, 0, "pool.ntp.org", "time.nist.gov");
}

bool isQuietHoursNow() {
    if (!g_settings.quietEnabled) return false;
    struct tm timeinfo;
    if (!getLocalTime(&timeinfo, 0)) return false;
    uint8_t hr = static_cast<uint8_t>(timeinfo.tm_hour);
    uint8_t s  = g_settings.quietStartHr;
    uint8_t e  = g_settings.quietEndHr;
    if (s == e) return false;
    return (s < e) ? (hr >= s && hr < e) : (hr >= s || hr < e);
}

void wakeScreen(uint32_t nowMs) {
    g_lastActivityMs = nowMs;
    if (g_screenSleeping) {
        g_screenSleeping = false;
        applyBacklightImmediate(g_settings.brightness);
        Serial.println("[power] Screen woken by touch");
    }
}

void updateBacklight(bool quietActive, uint32_t nowMs) {
    // Check configurable wake/tap backlight auto-sleep timeout
    bool sleepAllowed = (g_settings.sleepTimeoutMin > 0) && (!g_settings.sleepOnlyQuiet || quietActive);
    if (sleepAllowed && !g_inSettingsMenu) {
        uint32_t timeoutMs = static_cast<uint32_t>(g_settings.sleepTimeoutMin) * 60000UL;
        if ((nowMs - g_lastActivityMs) >= timeoutMs) {
            if (!g_screenSleeping) {
                g_screenSleeping = true;
                ledcWrite(BL_PWM_CHANNEL, 0);
                Serial.println("[power] Screen sleeping (tap anywhere to wake)");
            }
            return;
        }
    } else if (g_screenSleeping) {
        wakeScreen(nowMs);
    }

    if (quietActive && g_settings.quietAutoDim) {
        if (static_cast<uint8_t>(g_smoothedDuty + 0.5f) != BL_MIN_DUTY) {
            applyBacklightImmediate(BL_MIN_DUTY);
        }
        return;
    }
    if (!g_settings.autoBrightness || (nowMs - g_lastLdrMs) < LDR_SAMPLE_MS) return;
    g_lastLdrMs = nowMs;

    int raw = analogRead(CYD_LDR_PIN);
    float target = static_cast<float>(map(constrain(raw, 0, 4095), 0, 4095, BL_MIN_DUTY, BL_MAX_DUTY));
    g_smoothedDuty = g_smoothedDuty * 0.85f + target * 0.15f;
    ledcWrite(BL_PWM_CHANNEL, static_cast<uint8_t>(g_smoothedDuty + 0.5f));
}

void updateAlertLed(const RadarSnapshot& snap, bool quietActive, uint32_t nowMs) {
    if (!g_settings.ledAlerts || (quietActive && g_settings.quietAutoDim)) {
        setRgbLed(false, false, false);
        return;
    }
    if (snap.anyEmergency) {
        bool flash = ((nowMs / 250UL) % 2UL) == 0UL;
        setRgbLed(flash, false, false);
        return;
    }
    bool proxActive = (g_settings.proxAlertNm > 0 &&
                       snap.closestAirborneIdx >= 0 &&
                       snap.closestAirborneIdx < static_cast<int16_t>(snap.count) &&
                       snap.aircraft[snap.closestAirborneIdx].distanceNm <= static_cast<float>(g_settings.proxAlertNm));
    if (proxActive) {
        bool pulse = ((nowMs / 700UL) % 2UL) == 0UL;
        setRgbLed(pulse, pulse, false);
        return;
    }
    setRgbLed(false, false, false);
}

uint8_t  g_wifiRetryIdx    = 0;

void maintainWifi(uint32_t nowMs) {
    if (g_settings.demoMode || !g_settings.configured) return;
    if (WiFi.status() == WL_CONNECTED) {
        g_wifiRetryIdx = 0;
        return;
    }
    if ((nowMs - g_lastReconnectMs) >= WIFI_RECONNECT_MS) {
        g_lastReconnectMs = nowMs;
        SavedWifi list[MAX_SAVED_WIFI];
        SettingsStore::loadSavedWifi(list);
        for (int tries = 0; tries < MAX_SAVED_WIFI; ++tries) {
            uint8_t idx = static_cast<uint8_t>((g_wifiRetryIdx + tries) % MAX_SAVED_WIFI);
            if (list[idx].ssid[0] != '\0') {
                g_wifiRetryIdx = static_cast<uint8_t>((idx + 1) % MAX_SAVED_WIFI);
                Serial.printf("[wifi] Reconnecting to saved network: %s\n", list[idx].ssid);
                WiFi.begin(list[idx].ssid, list[idx].pass);
                return;
            }
        }
        Serial.println("[wifi] Connection lost -> attempting reconnect...");
        WiFi.reconnect();
    }
}

void initBoardPins() {
    pinMode(CYD_LED_R, OUTPUT);
    pinMode(CYD_LED_G, OUTPUT);
    pinMode(CYD_LED_B, OUTPUT);
    setRgbLed(false, false, false);

    pinMode(CYD_LDR_PIN, INPUT);
    pinMode(CYD_BOOT_BTN, INPUT_PULLUP);
    AudioAlerts::begin();

    // Free unused Bluetooth DRAM (~30-40 KB extra heap for TLS, sprite & LAN UI!)
    btStop();
    esp_bt_controller_mem_release(ESP_BT_MODE_BTDM);
}

void applyTouchAndDisplay() {
    setCpuFrequencyMhz(g_settings.cpuMhz);
    g_ui.applyDisplaySettings(g_settings);
    applyBacklightImmediate(g_settings.brightness);
    TouchManager::setRotation(g_settings.rotation);
    TouchManager::setCalibration(g_settings.tsMinX, g_settings.tsMaxX, g_settings.tsMinY, g_settings.tsMaxY);
    TouchManager::setInversion(g_settings.invertTouchX, g_settings.invertTouchY);
    SdLogger::begin(g_settings.sdLogEnabled);
    syncNtpTime();
}

void maybeRunTouchCalibration() {
    if (!g_settings.runTouchCalNext) return;
    g_settings.runTouchCalNext = false;
    if (TouchManager::runCalibrationWizard(g_tft, g_settings)) {
        SettingsStore::save(g_settings);
        if (g_settings.audioEnabled && !g_tempMuted) AudioAlerts::playConfirmBeep();
    }
}

void pauseBackgroundTasks() {
    AudioAlerts::stop();
    LanWeb::stop();
    AdsbClient::setPaused(true);
    uint32_t waitStart = millis();
    while (AdsbClient::isBusy() && (millis() - waitStart) < 4000UL) {
        delay(25);
    }
}

void resumeBackgroundTasks() {
    AdsbClient::updateSettings(g_settings, true);
    AdsbClient::setPaused(false);
    if (WiFi.status() == WL_CONNECTED) {
        LanWeb::start();
    }
}

void openOnDeviceSettings() {
    g_inSettingsMenu = true;
    g_menuOpenedMs   = millis();
    SettingsMenu::draw(g_tft, g_settings, g_tempMuted);
}

void closeOnDeviceSettings() {
    g_inSettingsMenu = false;
    g_ui.applyDisplaySettings(g_settings);
    applyBacklightImmediate(g_settings.brightness);
    g_ui.drawStaticFrame(g_settings, g_tempMuted);
}

void reopenConfigPortal() {
    g_inSettingsMenu = false;
    Serial.println("[main] Opening configuration portal (pausing ADS-B & LAN server)...");
    pauseBackgroundTasks();
    ConfigPortal::openOnDemand(g_settings, g_tft);
    applyTouchAndDisplay();
    maybeRunTouchCalibration();
    g_ui.drawStaticFrame(g_settings, g_tempMuted);
    resumeBackgroundTasks();
}

void runOtaFromGitHub() {
    pauseBackgroundTasks();
    OtaUpdater::checkAndInstallFromGitHub(g_tft);
    g_ui.drawStaticFrame(g_settings, g_tempMuted);
    resumeBackgroundTasks();
}

} // namespace

bool connectSavedWifiList() {
    SavedWifi list[MAX_SAVED_WIFI];
    SettingsStore::loadSavedWifi(list);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    for (int i = 0; i < MAX_SAVED_WIFI; ++i) {
        if (list[i].ssid[0] == '\0') continue;
        Serial.printf("[wifi] Trying saved network: %s\n", list[i].ssid);
        WiFi.begin(list[i].ssid, list[i].pass);
        uint32_t start = millis();
        while (WiFi.status() != WL_CONNECTED && (millis() - start) < 7000UL) {
            delay(100);
        }
        if (WiFi.status() == WL_CONNECTED) return true;
    }
    return false;
}

void runFirstBootChooser() {
    SettingsMenu::drawFirstBootChooser(g_tft);
    for (;;) {
        int16_t tx = 0, ty = 0;
        if (TouchManager::pollEvent(tx, ty) == TOUCH_TAP) {
            FirstBootChoice ch = SettingsMenu::handleFirstBootTap(tx, ty);
            if (ch == FB_WIFI_AP) {
                ConfigPortal::openOnDemand(g_settings, g_tft);
                // Persist Wi-FiManager creds into our multi-SSID list too!
                if (WiFi.status() == WL_CONNECTED) {
                    SettingsStore::addOrUpdateSavedWifi(WiFi.SSID().c_str(), WiFi.psk().c_str());
                }
                applyTouchAndDisplay();
                maybeRunTouchCalibration();
                return;
            } else if (ch == FB_ON_DEVICE) {
                g_inSettingsMenu = true;
                g_menuOpenedMs   = millis();
                SettingsMenu::draw(g_tft, g_settings, g_tempMuted);
                return;
            } else if (ch == FB_DEMO) {
                g_settings.demoMode   = true;
                g_settings.configured = true;
                SettingsStore::save(g_settings);
                return;
            }
        }
        delay(15);
    }
}

void setup() {
    Serial.begin(115200);
    delay(150);
    Serial.printf("\n=== %s v%s (%s) ===\n", APP_NAME, APP_VERSION, CYD_VARIANT_NAME);

    initBoardPins();
    SettingsStore::load(g_settings);
    setCpuFrequencyMhz(g_settings.cpuMhz);
    g_lastActivityMs = millis();

    // Allocate 220x220 8-bit sprite BEFORE Wi-Fi/TLS fragments heap.
    g_tft.init();
    // Attach LEDC PWM AFTER g_tft.init() so GPIO 21 stays under PWM control!
    initBacklightPwm();
    g_ui.begin(g_settings);
    g_ui.drawSplash("Initializing...");

    TouchManager::begin(g_settings);

    if (digitalRead(CYD_BOOT_BTN) == LOW) {
        delay(500);
        if (digitalRead(CYD_BOOT_BTN) == LOW) {
            Serial.println("[main] BOOT button held -> launching setup portal");
            ConfigPortal::openOnDemand(g_settings, g_tft);
            applyTouchAndDisplay();
            maybeRunTouchCalibration();
        }
    } else if (g_settings.demoMode) {
        g_ui.drawSplash("Starting Demo Mode...");
        SdLogger::begin(g_settings.sdLogEnabled);
        delay(300);
    } else if (!g_settings.configured && !SettingsStore::hasAnySavedWifi()) {
        // First boot: let the user choose between AP Hotspot, On-Device Settings, or Demo!
        runFirstBootChooser();
    } else {
        g_ui.drawSplash("Connecting to Wi-Fi...");
        if (!connectSavedWifiList()) {
            ConfigPortal::autoConnect(g_settings, g_tft);
            if (WiFi.status() == WL_CONNECTED) {
                SettingsStore::addOrUpdateSavedWifi(WiFi.SSID().c_str(), WiFi.psk().c_str());
            }
        }
        applyTouchAndDisplay();
        maybeRunTouchCalibration();
    }

    if (!g_inSettingsMenu) {
        g_ui.drawStaticFrame(g_settings, g_tempMuted);
    }
    AdsbClient::start(g_settings);

    if (WiFi.status() == WL_CONNECTED) {
        LanWeb::start();
        if (!g_inSettingsMenu) {
            String ipMsg = String("WEB: ") + WiFi.localIP().toString();
            g_ui.showToast(ipMsg.c_str(), millis(), 2800UL);
        }
    }
}

void loop() {
    uint32_t nowMs = millis();

    maintainWifi(nowMs);
    AdsbClient::getSnapshot(g_snapshot);

    // Log qualifying flyovers to microSD (no-op if disabled or no card inserted)
    SdLogger::logSnapshot(g_snapshot, g_settings, nowMs);

    bool quietActive = isQuietHoursNow();
    if (quietActive != g_lastQuietActive) {
        g_lastQuietActive = quietActive;
        if (quietActive && g_settings.quietNightTheme) {
            g_ui.setActiveTheme(THEME_NIGHT);
        } else {
            g_ui.setActiveTheme(g_settings.theme);
            applyBacklightImmediate(g_settings.brightness);
        }
    }

    // Handle non-blocking audio alerts
    bool audioMutedNow = g_tempMuted || (quietActive && g_settings.quietMuteAudio);
    AudioAlerts::update(nowMs);
    AudioAlerts::evaluate(g_snapshot, g_settings, audioMutedNow, nowMs);

    // Serve LAN web dashboard (http://<cyd-ip>/ and http://cyd-flightradar.local/)
    LanAction lanAct = LAN_ACTION_NONE;
    LanWeb::handle(g_settings, g_snapshot, g_currentFps, quietActive, g_tempMuted, lanAct);
    switch (lanAct) {
        case LAN_ACTION_SETTINGS_CHANGED:
            wakeScreen(nowMs);
            applyTouchAndDisplay();
            if (quietActive && g_settings.quietNightTheme) {
                g_ui.setActiveTheme(THEME_NIGHT);
            }
            if (g_inSettingsMenu) {
                SettingsMenu::draw(g_tft, g_settings, g_tempMuted);
            } else {
                g_ui.drawStaticFrame(g_settings, g_tempMuted);
            }
            AdsbClient::updateSettings(g_settings, true);
            break;
        case LAN_ACTION_CALIBRATE:
            g_inSettingsMenu = false;
            g_settings.runTouchCalNext = true;
            maybeRunTouchCalibration();
            g_ui.drawStaticFrame(g_settings, g_tempMuted);
            break;
        case LAN_ACTION_TOGGLE_MUTE:
            g_tempMuted = !g_tempMuted;
            if (g_tempMuted) AudioAlerts::stop();
            if (g_inSettingsMenu) {
                SettingsMenu::draw(g_tft, g_settings, g_tempMuted);
            } else {
                g_ui.showToast(g_tempMuted ? "AUDIO MUTED" : "AUDIO ON", nowMs);
            }
            break;
        case LAN_ACTION_TEST_BEEP:
            AudioAlerts::playConfirmBeep();
            break;
        case LAN_ACTION_REFRESH:
            AdsbClient::triggerRefresh();
            g_ui.showToast("REFRESHING...", nowMs);
            break;
        case LAN_ACTION_OPEN_PORTAL:
            reopenConfigPortal();
            break;
        case LAN_ACTION_CHECK_OTA:
            runOtaFromGitHub();
            break;
        case LAN_ACTION_REBOOT:
            delay(250);
            ESP.restart();
            break;
        case LAN_ACTION_NONE:
        default:
            break;
    }

    // Handle resistive touch events (first touch wakes screen cleanly when asleep!)
    int16_t tx = 0, ty = 0;
    TouchEvent ev = TouchManager::pollEvent(tx, ty);
    if (ev != TOUCH_NONE) {
        if (g_screenSleeping) {
            wakeScreen(nowMs);
            return;  // Consume wake tap so no button triggers accidentally
        }
        g_lastActivityMs = nowMs;

        if (g_inSettingsMenu) {
            if (ev == TOUCH_TAP && (nowMs - g_menuOpenedMs) >= 150UL) {
                MenuAction ma = SettingsMenu::handleTap(tx, ty, g_settings, g_tempMuted, g_tft);
                switch (ma) {
                    case MENU_CHANGED_DISPLAY:
                        SettingsStore::save(g_settings);
                        applyTouchAndDisplay();
                        if (quietActive && g_settings.quietNightTheme) {
                            g_ui.setActiveTheme(THEME_NIGHT);
                        }
                        break;
                    case MENU_CHANGED_FEED:
                        SettingsStore::save(g_settings);
                        AdsbClient::updateSettings(g_settings, true);
                        break;
                    case MENU_AUDIO_TEST:
                        SettingsStore::save(g_settings);
                        AudioAlerts::playConfirmBeep();
                        break;
                    case MENU_EDIT_ADDR: {
                        char query[64] = {0};
                        if (TouchInput::editText(g_tft, g_settings, "SEARCH ADDRESS / CITY", "", query, sizeof(query)) && query[0] != '\0') {
                            TouchInput::showBusyScreen(g_tft, g_settings, "SEARCHING...", query);
                            double lat = 0.0, lon = 0.0;
                            String name, err;
                            if (GeoService::geocodeAddress(query, lat, lon, name, err)) {
                                g_settings.homeLat = lat;
                                g_settings.homeLon = lon;
                                g_settings.configured = true;
                                SettingsStore::save(g_settings);
                                AdsbClient::updateSettings(g_settings, true);
                                char okBuf[40];
                                snprintf(okBuf, sizeof(okBuf), "%.4f, %.4f", lat, lon);
                                TouchInput::showBusyScreen(g_tft, g_settings, "LOCATION SET!", okBuf);
                            } else {
                                TouchInput::showBusyScreen(g_tft, g_settings, "NOT FOUND", err.c_str(), COL_WARN);
                            }
                            delay(1300);
                        }
                        SettingsMenu::draw(g_tft, g_settings, g_tempMuted);
                        g_menuOpenedMs = millis();
                        break;
                    }
                    case MENU_EDIT_LAT: {
                        char buf[16];
                        snprintf(buf, sizeof(buf), "%.4f", g_settings.homeLat);
                        if (TouchInput::editNumber(g_tft, g_settings, "HOME LATITUDE", buf, buf, sizeof(buf))) {
                            double v = strtod(buf, nullptr);
                            if (std::isfinite(v) && v >= -90.0 && v <= 90.0) {
                                g_settings.homeLat = v;
                                g_settings.configured = true;
                                SettingsStore::save(g_settings);
                                AdsbClient::updateSettings(g_settings, true);
                            }
                        }
                        SettingsMenu::draw(g_tft, g_settings, g_tempMuted);
                        g_menuOpenedMs = millis();
                        break;
                    }
                    case MENU_EDIT_LON: {
                        char buf[16];
                        snprintf(buf, sizeof(buf), "%.4f", g_settings.homeLon);
                        if (TouchInput::editNumber(g_tft, g_settings, "HOME LONGITUDE", buf, buf, sizeof(buf))) {
                            double v = strtod(buf, nullptr);
                            if (std::isfinite(v) && v >= -180.0 && v <= 180.0) {
                                g_settings.homeLon = v;
                                g_settings.configured = true;
                                SettingsStore::save(g_settings);
                                AdsbClient::updateSettings(g_settings, true);
                            }
                        }
                        SettingsMenu::draw(g_tft, g_settings, g_tempMuted);
                        g_menuOpenedMs = millis();
                        break;
                    }
                    case MENU_FIND_AIRPORTS: {
                        TouchInput::showBusyScreen(g_tft, g_settings, "FINDING AIRPORTS", "Overpass / Kumi / Nominatim...");
                        char newApts[AIRPORTS_STR_MAX_LEN];
                        String summary, source, err;
                        if (GeoService::findNearestAirports(g_settings.homeLat, g_settings.homeLon,
                                                            newApts, sizeof(newApts), summary, source, err)) {
                            strlcpy(g_settings.airportsStr, newApts, sizeof(g_settings.airportsStr));
                            SettingsStore::save(g_settings);
                            applyTouchAndDisplay();
                            AdsbClient::updateSettings(g_settings, false);
                            TouchInput::showBusyScreen(g_tft, g_settings, "AIRPORTS ADDED!", summary.c_str());
                        } else {
                            TouchInput::showBusyScreen(g_tft, g_settings, "AIRPORT ERROR", err.c_str(), COL_WARN);
                        }
                        delay(1500);
                        SettingsMenu::draw(g_tft, g_settings, g_tempMuted);
                        g_menuOpenedMs = millis();
                        break;
                    }
                    case MENU_EDIT_CUSTOM_URL: {
                        char buf[CUSTOM_URL_MAX_LEN];
                        if (TouchInput::editText(g_tft, g_settings, "CUSTOM JSON URL", g_settings.customUrl, buf, sizeof(buf))) {
                            strlcpy(g_settings.customUrl, buf, sizeof(g_settings.customUrl));
                            if (buf[0] != '\0') g_settings.sourceMode = SOURCE_CUSTOM_URL;
                            SettingsStore::save(g_settings);
                            AdsbClient::updateSettings(g_settings, true);
                        }
                        SettingsMenu::draw(g_tft, g_settings, g_tempMuted);
                        g_menuOpenedMs = millis();
                        break;
                    }
                    case MENU_EDIT_WATCHLIST: {
                        char buf[WATCHLIST_MAX_LEN];
                        if (TouchInput::editText(g_tft, g_settings, "WATCHLIST (COMMA SEP)", g_settings.watchlist, buf, sizeof(buf))) {
                            strlcpy(g_settings.watchlist, buf, sizeof(g_settings.watchlist));
                            SettingsStore::save(g_settings);
                            AdsbClient::updateSettings(g_settings, true);
                        }
                        SettingsMenu::draw(g_tft, g_settings, g_tempMuted);
                        g_menuOpenedMs = millis();
                        break;
                    }
                    case MENU_JOIN_WIFI: {
                        char ssid[33] = {0};
                        if (TouchInput::pickWifiNetwork(g_tft, g_settings, ssid, sizeof(ssid))) {
                            char pass[65] = {0};
                            char pTitle[44];
                            snprintf(pTitle, sizeof(pTitle), "PASS: %s", ssid);
                            if (TouchInput::editText(g_tft, g_settings, pTitle, "", pass, sizeof(pass))) {
                                SettingsStore::addOrUpdateSavedWifi(ssid, pass);
                                g_settings.demoMode = false;
                                g_settings.configured = true;
                                SettingsStore::save(g_settings);
                                TouchInput::showBusyScreen(g_tft, g_settings, "CONNECTING...", ssid);
                                WiFi.mode(WIFI_STA);
                                WiFi.setSleep(false);
                                WiFi.begin(ssid, pass);
                                uint32_t st = millis();
                                while (WiFi.status() != WL_CONNECTED && (millis() - st) < 12000UL) delay(150);
                                if (WiFi.status() == WL_CONNECTED) {
                                    LanWeb::start();
                                    TouchInput::showBusyScreen(g_tft, g_settings, "CONNECTED!", WiFi.localIP().toString().c_str());
                                    delay(1200);
                                } else {
                                    TouchInput::showBusyScreen(g_tft, g_settings, "FAILED", "Check password & retry", COL_WARN);
                                    delay(1400);
                                }
                            }
                        }
                        SettingsMenu::draw(g_tft, g_settings, g_tempMuted);
                        g_menuOpenedMs = millis();
                        break;
                    }
                    case MENU_BROWSE_FLIGHTS: {
                        char hex[8] = {0}, cs[10] = {0};
                        if (TouchInput::browseFlights(g_tft, g_snapshot, g_settings, hex, cs)) {
                            g_ui.lockAircraft(hex, cs, millis());
                            if (g_settings.routeLookup && !g_settings.demoMode) {
                                AdsbClient::requestTargetInfo(cs, hex);
                            }
                            closeOnDeviceSettings();
                        } else {
                            SettingsMenu::draw(g_tft, g_settings, g_tempMuted);
                            g_menuOpenedMs = millis();
                        }
                        break;
                    }
                    case MENU_CALIBRATE:
                        g_settings.runTouchCalNext = true;
                        maybeRunTouchCalibration();
                        SettingsMenu::draw(g_tft, g_settings, g_tempMuted);
                        g_menuOpenedMs = millis();
                        break;
                    case MENU_LAUNCH_AP:
                        reopenConfigPortal();
                        break;
                    case MENU_CHECK_OTA:
                        g_inSettingsMenu = false;
                        runOtaFromGitHub();
                        break;
                    case MENU_REBOOT:
                        delay(200);
                        ESP.restart();
                        break;
                    case MENU_CLOSE:
                        closeOnDeviceSettings();
                        break;
                    case MENU_NONE:
                    default:
                        break;
                }
            }
        } else {
            const LangStrings& L = i18n(g_settings.language);
            bool isLong = (ev == TOUCH_LONG_PRESS);
            UiAction action = g_ui.handleTouch(isLong, tx, ty, g_snapshot, g_settings, nowMs);

            switch (action) {
                case UI_ACTION_CYCLE_RADIUS: {
                    g_settings.radiusNm = SettingsStore::nextRadiusNm(g_settings.radiusNm);
                    SettingsStore::save(g_settings);
                    AdsbClient::updateSettings(g_settings, true);
                    char msg[28];
                    float rDisp = (g_settings.units == UNIT_KM) ? (g_settings.radiusNm * NM_TO_KM) : g_settings.radiusNm;
                    snprintf(msg, sizeof(msg), "%.0f %s", rDisp, g_settings.units == UNIT_KM ? "KM" : "NM");
                    g_ui.showToast(msg, nowMs);
                    break;
                }
                case UI_ACTION_CYCLE_FILTER:
                    g_settings.altFilter = static_cast<uint8_t>((g_settings.altFilter + 1) % FILTER_COUNT);
                    SettingsStore::save(g_settings);
                    g_ui.showToast(filterLabel(g_settings.altFilter, L), nowMs);
                    break;
                case UI_ACTION_TOGGLE_UNITS:
                    g_settings.units = (g_settings.units == UNIT_KM) ? UNIT_NM : UNIT_KM;
                    SettingsStore::save(g_settings);
                    AdsbClient::updateSettings(g_settings, false);
                    g_ui.showToast(g_settings.units == UNIT_KM ? "KM / KM/H" : "NM / KT", nowMs);
                    break;
                case UI_ACTION_CYCLE_THEME:
                    g_settings.theme = static_cast<uint8_t>((g_settings.theme + 1) % THEME_COUNT);
                    SettingsStore::save(g_settings);
                    g_ui.setActiveTheme(g_settings.theme);
                    g_ui.showToast(themeLabel(g_settings.theme, L), nowMs);
                    break;
                case UI_ACTION_TOGGLE_MUTE:
                    g_tempMuted = !g_tempMuted;
                    if (g_tempMuted) AudioAlerts::stop();
                    g_ui.showToast(g_tempMuted ? "AUDIO MUTED" : "AUDIO ON", nowMs);
                    break;
                case UI_ACTION_TARGET_SELECTED:
                    if (g_settings.routeLookup && !g_settings.demoMode) {
                        AdsbClient::requestTargetInfo(g_ui.lockedCallsign(), g_ui.lockedHex());
                    }
                    break;
                case UI_ACTION_TARGET_CLEARED:
                    AdsbClient::requestTargetInfo(nullptr, nullptr);
                    break;
                case UI_ACTION_OPEN_CONFIG:
                    openOnDeviceSettings();
                    break;
                case UI_ACTION_SHOW_AIRPORT: {
                    const AirportMarker* ap = g_ui.selectedAirport();
                    if (ap != nullptr) {
                        const ThemePalette pal = themePaletteFor(g_settings.theme);
                        TouchInput::showBusyScreen(g_tft, g_settings, ap->code, "Fetching airport info & weather...");
                        String fullName;
                        MetarInfo m;
                        bool hasInfo = GeoService::fetchAirportInfo(ap->code, fullName, m);

                        g_tft.fillScreen(COL_BLACK);
                        g_tft.drawRoundRect(8, 8, SCREEN_W - 16, SCREEN_H - 16, 8, pal.gridOuter);
                        g_tft.setTextDatum(TC_DATUM);
                        g_tft.setTextColor(pal.sweepLead, COL_BLACK);
                        g_tft.drawString(ap->code, SCREEN_W / 2, 16, 4);

                        if (fullName.length() > 0) {
                            char nm[40];
                            strlcpy(nm, fullName.c_str(), sizeof(nm));
                            g_tft.setTextColor(COL_WHITE, COL_BLACK);
                            g_tft.drawString(nm, SCREEN_W / 2, 46, 2);
                        }
                        g_tft.drawFastHLine(22, 68, SCREEN_W - 44, COL_BORDER);

                        float distNm = sqrtf(ap->eastNm * ap->eastNm + ap->northNm * ap->northNm);
                        float brgDeg = atan2f(ap->eastNm, ap->northNm) * 57.2957795f;
                        if (brgDeg < 0.0f) brgDeg += 360.0f;
                        float dDisp = (g_settings.units == UNIT_KM) ? (distNm * NM_TO_KM) : distNm;

                        g_tft.setTextDatum(TL_DATUM);
                        g_tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
                        char ln[48];
                        snprintf(ln, sizeof(ln), "Dist: %.1f %s   Bearing: %03.0f deg",
                                 dDisp, g_settings.units == UNIT_KM ? "km" : "nm", brgDeg);
                        g_tft.setTextColor(COL_WHITE, COL_BLACK);
                        g_tft.drawString(ln, 20, 80, 2);

                        snprintf(ln, sizeof(ln), "Coords: %.4f, %.4f", ap->lat, ap->lon);
                        g_tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
                        g_tft.drawString(ln, 20, 102, 1);

                        if (hasInfo && m.valid) {
                            const char* desc = "Clear / Good vis";
                            uint16_t wc = pal.sweepLead;
                            if (strcmp(m.fltCat, "MVFR") == 0)      { desc = "Marginal / Cloudy"; wc = COL_ALT_CRUISE; }
                            else if (strcmp(m.fltCat, "IFR") == 0)  { desc = "Low vis / Rain or fog"; wc = COL_ERROR; }
                            else if (strcmp(m.fltCat, "LIFR") == 0) { desc = "Very poor / Dense fog"; wc = COL_ALT_HIGH; }
                            g_tft.drawFastHLine(22, 118, SCREEN_W - 44, COL_BORDER);
                            snprintf(ln, sizeof(ln), "Weather: %s (%s)", m.fltCat, desc);
                            g_tft.setTextColor(wc, COL_BLACK);
                            g_tft.drawString(ln, 20, 126, 2);

                            if (m.windKt <= 0) strlcpy(ln, "Wind: Calm (0 kt)", sizeof(ln));
                            else snprintf(ln, sizeof(ln), "Wind: %s deg @ %d kt", m.windDir, static_cast<int>(m.windKt));
                            g_tft.setTextColor(COL_WHITE, COL_BLACK);
                            g_tft.drawString(ln, 20, 150, 2);

                            if (m.hasTemp) {
                                int tf = (static_cast<int>(m.tempC) * 9) / 5 + 32;
                                snprintf(ln, sizeof(ln), "Temp: %dC (%dF)  Vis: %smi",
                                         static_cast<int>(m.tempC), tf, m.visib[0] ? m.visib : "--");
                                g_tft.drawString(ln, 20, 174, 2);
                            }
                            if (m.altim > 0.0f) {
                                if (m.altim > 500.0f) snprintf(ln, sizeof(ln), "Pressure: %.0f hPa", m.altim);
                                else snprintf(ln, sizeof(ln), "Pressure: %.2f inHg", m.altim);
                                g_tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
                                g_tft.drawString(ln, 20, 198, 1);
                            }
                        } else {
                            g_tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
                            g_tft.drawString("No live METAR station for this field", 20, 134, 1);
                        }

                        g_tft.setTextDatum(BC_DATUM);
                        g_tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
                        g_tft.drawString("Tap anywhere to return to radar", SCREEN_W / 2, SCREEN_H - 14, 1);

                        uint32_t opened = millis();
                        int16_t rx = 0, ry = 0;
                        while ((millis() - opened) < 18000UL) {
                            if ((millis() - opened) > 350UL && TouchManager::pollEvent(rx, ry) == TOUCH_TAP) break;
                            delay(15);
                        }
                        g_ui.drawStaticFrame(g_settings, g_tempMuted);
                    }
                    break;
                }
                case UI_ACTION_EXPAND_TARGET: {
                    const char* lHex = g_ui.lockedHex();
                    const AircraftData* ac = nullptr;
                    if (lHex) {
                        for (uint16_t i = 0; i < g_snapshot.count; ++i) {
                            if (strcmp(g_snapshot.aircraft[i].hex, lHex) == 0) {
                                ac = &g_snapshot.aircraft[i];
                                break;
                            }
                        }
                    }
                    if (ac != nullptr) {
                        const ThemePalette pal = themePaletteFor(g_settings.theme);
                        bool isMil = (ac->dbFlags & DBFLAG_MILITARY) != 0;
                        bool infoOk = (g_snapshot.route.fetched && g_snapshot.route.found &&
                                       ((g_snapshot.route.hex[0] && strcmp(g_snapshot.route.hex, ac->hex) == 0) ||
                                        strcmp(g_snapshot.route.callsign, ac->callsign) == 0));

                        g_tft.fillScreen(COL_BLACK);
                        g_tft.drawRoundRect(8, 8, SCREEN_W - 16, SCREEN_H - 16, 8,
                                            ac->emergency ? COL_EMERGENCY : isMil ? COL_MILITARY : pal.gridOuter);

                        g_tft.setTextDatum(TL_DATUM);
                        g_tft.setTextColor(ac->emergency ? COL_EMERGENCY : pal.sweepLead, COL_BLACK);
                        g_tft.drawString(ac->callsign, 20, 16, 4);

                        g_tft.setTextDatum(TR_DATUM);
                        const char* badge = ac->emergency ? "EMERGENCY!" : ac->watched ? "WATCHED" : isMil ? "MILITARY" : ac->onGround ? "GROUND" : "AIRBORNE";
                        g_tft.setTextColor(ac->emergency ? COL_EMERGENCY : isMil ? COL_MILITARY : ac->watched ? COL_WATCHED : COL_WHITE, COL_BLACK);
                        g_tft.drawString(badge, SCREEN_W - 20, 22, 2);

                        char sub[48];
                        if (infoOk && !g_snapshot.route.isAircraftFallback) {
                            snprintf(sub, sizeof(sub), "%s -> %s  %s", g_snapshot.route.origin, g_snapshot.route.dest, g_snapshot.route.airline);
                        } else if (infoOk && g_snapshot.route.model[0]) {
                            snprintf(sub, sizeof(sub), "%s  %s", g_snapshot.route.model, g_snapshot.route.airline);
                        } else {
                            snprintf(sub, sizeof(sub), "Type: %s   Reg: %s   Hex: %s",
                                     ac->type[0] ? ac->type : "--", ac->reg[0] ? ac->reg : "--", ac->hex);
                        }
                        g_tft.setTextDatum(TL_DATUM);
                        g_tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
                        g_tft.drawString(sub, 20, 48, 1);
                        g_tft.drawFastHLine(20, 62, SCREEN_W - 40, COL_BORDER);

                        char b[36];
                        float dDisp = (g_settings.units == UNIT_KM) ? (ac->distanceNm * NM_TO_KM) : ac->distanceNm;
                        float sDisp = (g_settings.units == UNIT_KM) ? (ac->speedKt * KT_TO_KMH) : ac->speedKt;

                        // Left column
                        g_tft.setTextColor(COL_TEXT_DIM, COL_BLACK); g_tft.drawString("ALTITUDE", 20, 72, 1);
                        if (ac->onGround) strlcpy(b, "GROUND", sizeof(b));
                        else snprintf(b, sizeof(b), "%ld ft", static_cast<long>(ac->altitudeFt));
                        g_tft.setTextColor(COL_WHITE, COL_BLACK); g_tft.drawString(b, 20, 84, 2);

                        g_tft.setTextColor(COL_TEXT_DIM, COL_BLACK); g_tft.drawString("DISTANCE / BEARING", 20, 110, 1);
                        snprintf(b, sizeof(b), "%.1f%s %03.0fd%s", dDisp, g_settings.units == UNIT_KM ? "km" : "nm",
                                 ac->bearingDeg, ac->approaching ? " IN" : "");
                        g_tft.setTextColor(ac->approaching ? pal.sweepLead : COL_WHITE, COL_BLACK); g_tft.drawString(b, 20, 122, 2);

                        g_tft.setTextColor(COL_TEXT_DIM, COL_BLACK); g_tft.drawString("SQUAWK / FLAGS", 20, 148, 1);
                        snprintf(b, sizeof(b), "%s%s%s", ac->squawk[0] ? ac->squawk : "----",
                                 isMil ? " MIL" : "", (ac->dbFlags & DBFLAG_INTERESTING) ? " GOV" : "");
                        g_tft.setTextColor(ac->emergency ? COL_EMERGENCY : COL_WHITE, COL_BLACK); g_tft.drawString(b, 20, 160, 2);

                        // Right column
                        g_tft.setTextColor(COL_TEXT_DIM, COL_BLACK); g_tft.drawString("GROUND SPEED", 174, 72, 1);
                        snprintf(b, sizeof(b), "%.0f %s", sDisp, g_settings.units == UNIT_KM ? "km/h" : "kt");
                        g_tft.setTextColor(COL_WHITE, COL_BLACK); g_tft.drawString(b, 174, 84, 2);

                        g_tft.setTextColor(COL_TEXT_DIM, COL_BLACK); g_tft.drawString("HEADING / V.SPEED", 174, 110, 1);
                        snprintf(b, sizeof(b), "%03.0fd %+d", ac->headingDeg, static_cast<int>(ac->vertRateFpm));
                        g_tft.setTextColor(COL_WHITE, COL_BLACK); g_tft.drawString(b, 174, 122, 2);

                        g_tft.setTextColor(COL_TEXT_DIM, COL_BLACK); g_tft.drawString("TYPE / REG", 174, 148, 1);
                        snprintf(b, sizeof(b), "%s / %s", ac->type[0] ? ac->type : "--", ac->reg[0] ? ac->reg : ac->hex);
                        g_tft.setTextColor(COL_WHITE, COL_BLACK); g_tft.drawString(b, 174, 160, 2);

                        g_tft.drawFastHLine(20, 186, SCREEN_W - 40, COL_BORDER);
                        snprintf(b, sizeof(b), "ICAO: %s   Pos: %.4f, %.4f", ac->hex, ac->lat, ac->lon);
                        g_tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
                        g_tft.drawString(b, 20, 194, 1);

                        g_tft.setTextDatum(BC_DATUM);
                        g_tft.drawString("Tap anywhere to return to radar", SCREEN_W / 2, SCREEN_H - 12, 1);

                        uint32_t opened = millis();
                        int16_t rx = 0, ry = 0;
                        while ((millis() - opened) < 20000UL) {
                            if ((millis() - opened) > 350UL && TouchManager::pollEvent(rx, ry) == TOUCH_TAP) break;
                            delay(15);
                        }
                        g_ui.drawStaticFrame(g_settings, g_tempMuted);
                    }
                    break;
                }
                case UI_ACTION_SHOW_WEATHER: {
                    const MetarInfo& m = g_snapshot.metar;
                    if (m.valid) {
                        const ThemePalette pal = themePaletteFor(g_settings.theme);
                        g_tft.fillScreen(COL_BLACK);
                        g_tft.drawRoundRect(8, 8, SCREEN_W - 16, SCREEN_H - 16, 8, pal.gridOuter);
                        g_tft.setTextDatum(TC_DATUM);
                        char ttl[32];
                        snprintf(ttl, sizeof(ttl), "WEATHER: %s", m.station);
                        g_tft.setTextColor(pal.sweepLead, COL_BLACK);
                        g_tft.drawString(ttl, SCREEN_W / 2, 20, 4);

                        const char* desc = "Clear / Good flying weather";
                        uint16_t col = pal.sweepLead;
                        if (strcmp(m.fltCat, "MVFR") == 0)      { desc = "Marginal / Lower clouds"; col = COL_ALT_CRUISE; }
                        else if (strcmp(m.fltCat, "IFR") == 0)  { desc = "Low visibility / Rain or fog"; col = COL_ERROR; }
                        else if (strcmp(m.fltCat, "LIFR") == 0) { desc = "Very poor / Dense fog"; col = COL_ALT_HIGH; }
                        char catLine[44];
                        snprintf(catLine, sizeof(catLine), "%s - %s", m.fltCat, desc);
                        g_tft.setTextColor(col, COL_BLACK);
                        g_tft.drawString(catLine, SCREEN_W / 2, 54, 2);
                        g_tft.drawFastHLine(24, 78, SCREEN_W - 48, COL_BORDER);

                        g_tft.setTextDatum(TL_DATUM);
                        g_tft.setTextColor(COL_WHITE, COL_BLACK);
                        char ln[48];
                        if (m.windKt <= 0) snprintf(ln, sizeof(ln), "Wind: Calm (0 kt)");
                        else snprintf(ln, sizeof(ln), "Wind: %s deg @ %d kt", m.windDir, static_cast<int>(m.windKt));
                        g_tft.drawString(ln, 24, 92, 2);

                        if (m.hasTemp) {
                            int tempF = (static_cast<int>(m.tempC) * 9) / 5 + 32;
                            snprintf(ln, sizeof(ln), "Temp: %d C  (%d F)", static_cast<int>(m.tempC), tempF);
                            g_tft.drawString(ln, 24, 118, 2);
                        }
                        if (m.visib[0]) {
                            snprintf(ln, sizeof(ln), "Visibility: %s mi", m.visib);
                            g_tft.drawString(ln, 24, 144, 2);
                        }
                        if (m.altim > 0.0f) {
                            if (m.altim > 500.0f) snprintf(ln, sizeof(ln), "Pressure: %.0f hPa", m.altim);
                            else snprintf(ln, sizeof(ln), "Pressure: %.2f inHg", m.altim);
                            g_tft.drawString(ln, 24, 170, 2);
                        }

                        g_tft.setTextDatum(BC_DATUM);
                        g_tft.setTextColor(COL_TEXT_DIM, COL_BLACK);
                        g_tft.drawString("Tap anywhere to return to radar", SCREEN_W / 2, SCREEN_H - 18, 1);

                        uint32_t opened = millis();
                        int16_t rx = 0, ry = 0;
                        while ((millis() - opened) < 15000UL) {
                            if ((millis() - opened) > 350UL && TouchManager::pollEvent(rx, ry) == TOUCH_TAP) break;
                            delay(15);
                        }
                        g_ui.drawStaticFrame(g_settings, g_tempMuted);
                    }
                    break;
                }
                case UI_ACTION_NONE:
                default:
                    break;
            }
        }
    }

    updateBacklight(quietActive, nowMs);
    updateAlertLed(g_snapshot, quietActive, nowMs);

    uint32_t intervalMs = frameIntervalMs();
    if (!g_screenSleeping && !g_inSettingsMenu && (nowMs - g_lastRenderMs) >= intervalMs) {
        g_lastRenderMs = nowMs;
        g_ui.render(g_snapshot, g_settings, quietActive, g_tempMuted, SdLogger::isMounted(), nowMs);
        ++g_framesInWindow;
    }

    if ((nowMs - g_lastDiagMs) >= DIAG_INTERVAL_MS) {
        g_currentFps = static_cast<float>(g_framesInWindow) / (static_cast<float>(nowMs - g_lastDiagMs) * 0.001f);
        g_framesInWindow = 0;
        g_lastDiagMs = nowMs;
        Serial.printf("[diag] fps=%.1f freeHeap=%uB minHeap=%uB ac=%u sd=%d\n",
                      g_currentFps, ESP.getFreeHeap(), ESP.getMinFreeHeap(),
                      g_snapshot.count, SdLogger::isMounted() ? 1 : 0);
    }

    // Smart idle sleep: saves CPU heat & power while keeping touch snappy
    uint32_t elapsed = millis() - g_lastRenderMs;
    if (elapsed + 2 < intervalMs) {
        uint32_t sleepMs = intervalMs - elapsed - 2;
        if (sleepMs > 10) sleepMs = 10;
        delay(sleepMs);
    } else {
        delay(1);
    }
}
