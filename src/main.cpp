#include <Arduino.h>
#include <TFT_eSPI.h>

#include "adsb_client.h"
#include "config.h"
#include "portal.h"
#include "radar_ui.h"
#include "settings.h"
#include "touch_manager.h"

namespace {

TFT_eSPI      g_tft;
RadarUI       g_ui(g_tft);
AppSettings   g_settings;
RadarSnapshot g_snapshot;

constexpr uint32_t FRAME_INTERVAL_MS = 40;  // ~25 FPS smooth radar sweep
uint32_t g_lastRenderMs = 0;

void initBoardPins() {
    // Turn off bright active-LOW RGB LED by default
    pinMode(CYD_LED_R, OUTPUT);
    pinMode(CYD_LED_G, OUTPUT);
    pinMode(CYD_LED_B, OUTPUT);
    digitalWrite(CYD_LED_R, HIGH);
    digitalWrite(CYD_LED_G, HIGH);
    digitalWrite(CYD_LED_B, HIGH);

    // Enable TFT backlight
    pinMode(CYD_TFT_BL, OUTPUT);
    digitalWrite(CYD_TFT_BL, HIGH);

    // Boot button (active LOW) can force config portal during startup
    pinMode(CYD_BOOT_BTN, INPUT_PULLUP);
}

void reopenConfigPortal() {
    Serial.println("[main] Opening on-demand configuration portal...");
    AdsbClient::setPaused(true);
    delay(150);
    ConfigPortal::openOnDemand(g_settings, g_tft);
    g_ui.applyDisplaySettings(g_settings);
    TouchManager::setRotation(g_settings.rotation);
    g_ui.drawStaticFrame(g_settings);
    AdsbClient::updateSettings(g_settings, false);
    AdsbClient::setPaused(false);
}

} // namespace

void setup() {
    Serial.begin(115200);
    delay(150);
    Serial.printf("\n=== %s v%s (%s) ===\n", APP_NAME, APP_VERSION, CYD_VARIANT_NAME);

    initBoardPins();
    SettingsStore::load(g_settings);

    // Initialize display and allocate 220x220 8-bit sprite BEFORE Wi-Fi/TLS allocates heap.
    g_tft.init();
    g_ui.begin(g_settings);
    g_ui.drawSplash("Initializing touch & Wi-Fi...");

    TouchManager::begin(g_settings.rotation);

    // Holding BOOT (GPIO 0) at startup opens the configuration portal directly.
    if (digitalRead(CYD_BOOT_BTN) == LOW) {
        delay(500);
        if (digitalRead(CYD_BOOT_BTN) == LOW) {
            Serial.println("[main] BOOT button held -> launching setup portal");
            ConfigPortal::openOnDemand(g_settings, g_tft);
            g_ui.applyDisplaySettings(g_settings);
            TouchManager::setRotation(g_settings.rotation);
        }
    } else {
        g_ui.drawSplash("Connecting to Wi-Fi...");
        ConfigPortal::autoConnect(g_settings, g_tft);
        g_ui.applyDisplaySettings(g_settings);
        TouchManager::setRotation(g_settings.rotation);
    }

    // Draw radar chrome and start Core 0 ADS-B fetch task
    g_ui.drawStaticFrame(g_settings);
    AdsbClient::start(g_settings);
}

void loop() {
    uint32_t nowMs = millis();

    // Grab latest thread-safe aircraft snapshot from Core 0
    AdsbClient::getSnapshot(g_snapshot);

    // Process touchscreen taps
    int16_t tx = 0, ty = 0;
    if (TouchManager::pollTap(tx, ty)) {
        UiAction action = g_ui.handleTap(tx, ty, g_snapshot, g_settings);
        switch (action) {
            case UI_ACTION_CYCLE_RADIUS: {
                uint16_t newRadius = SettingsStore::nextRadiusNm(g_settings.radiusNm);
                g_settings.radiusNm = newRadius;
                SettingsStore::save(g_settings);
                AdsbClient::updateSettings(g_settings, true);
                Serial.printf("[main] Radius cycled -> %u nm\n", newRadius);
                break;
            }
            case UI_ACTION_OPEN_CONFIG:
                reopenConfigPortal();
                break;
            case UI_ACTION_TARGET_SELECTED:
            case UI_ACTION_TARGET_CLEARED:
            case UI_ACTION_NONE:
            default:
                break;
        }
    }

    // Render flicker-free 220x220 radar sweep + sidebar at ~25 FPS on Core 1
    if (nowMs - g_lastRenderMs >= FRAME_INTERVAL_MS) {
        g_lastRenderMs = nowMs;
        g_ui.render(g_snapshot, g_settings, nowMs);
    }

    delay(1);
}
