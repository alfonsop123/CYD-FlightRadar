#pragma once

#include <Arduino.h>
#include "config.h"

enum LanAction : uint8_t {
    LAN_ACTION_NONE = 0,
    LAN_ACTION_SETTINGS_CHANGED,
    LAN_ACTION_CALIBRATE,
    LAN_ACTION_TOGGLE_MUTE,
    LAN_ACTION_TEST_BEEP,
    LAN_ACTION_REFRESH,
    LAN_ACTION_OPEN_PORTAL,
    LAN_ACTION_CHECK_OTA,
    LAN_ACTION_REBOOT
};

namespace LanWeb {

// Starts mDNS (cyd-flightradar.local) and port-80 LAN dashboard server.
void start();

// Stops the LAN server cleanly (called before WiFiManager binds port 80).
void stop();

// Handles incoming HTTP requests (call each loop() while connected to Wi-Fi).
// Populates `pendingAction` if a POST endpoint requested a runtime action.
void handle(AppSettings& settings, const RadarSnapshot& snapshot,
            float currentFps, bool quietActive, bool tempMuted,
            LanAction& pendingAction);

} // namespace LanWeb
