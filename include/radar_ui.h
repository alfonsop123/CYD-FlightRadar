#pragma once

#include <TFT_eSPI.h>
#include "config.h"

enum UiAction : uint8_t {
    UI_ACTION_NONE = 0,
    UI_ACTION_CYCLE_RADIUS,
    UI_ACTION_OPEN_CONFIG,
    UI_ACTION_TARGET_SELECTED,
    UI_ACTION_TARGET_CLEARED
};

class RadarUI {
public:
    explicit RadarUI(TFT_eSPI& tft);

    // Allocates the 220x220 8-bit offscreen sprite BEFORE Wi-Fi/TLS allocates heap.
    // Returns true if the sprite buffer was allocated successfully.
    bool begin(const AppSettings& settings);

    // Applies rotation and color inversion changes live.
    void applyDisplaySettings(const AppSettings& settings);

    // Redraws the full screen frame (static chrome + sidebar).
    void drawStaticFrame(const AppSettings& settings);

    // Renders a single smooth radar sweep frame + updates sidebar when changed.
    void render(const RadarSnapshot& snapshot, const AppSettings& settings, uint32_t nowMs);

    // Processes a screen-coordinate touch tap and returns any triggered action.
    UiAction handleTap(int16_t sx, int16_t sy, const RadarSnapshot& snapshot, const AppSettings& settings);

    // Clears any locked target.
    void clearSelection();

    // Renders a brief status/boot banner.
    void drawSplash(const char* subtitle);

    // Renders the AP captive portal instructions screen.
    void drawPortalScreen(const char* apSsid, const char* apIp, bool isFirstBoot);

private:
    TFT_eSPI&   _tft;
    TFT_eSprite _sprite;
    bool        _spriteOk = false;

    float    _sweepAngleDeg = 0.0f;
    uint32_t _lastFrameMs   = 0;
    uint32_t _lastSidebarMs = 0;

    char     _lockedHex[8]  = {0};
    bool     _hasLock       = false;
    bool     _sidebarDirty  = true;

    // Last rendered sidebar cache to avoid flicker/unnecessary SPI transfers
    uint16_t  _lastCount        = 0xFFFF;
    uint16_t  _lastRadiusNm     = 0xFFFF;
    uint8_t   _lastUnits        = 0xFF;
    NetStatus _lastStatus       = NET_IDLE;
    uint32_t  _lastUpdateStamp  = 0xFFFFFFFF;
    char      _lastLockedHex[8] = {0};

    // Coordinate projection helper: polar (bearingDeg, distanceNm) -> sprite (x, y)
    void projectToSprite(float bearingDeg, float distanceNm, uint16_t radiusNm, int16_t& x, int16_t& y) const;

    // Color lookup by altitude / ground / emergency
    uint16_t altitudeColor(const AircraftData& ac, bool blinkOn) const;

    // Sub-renderers
    void drawRadarFrame(const RadarSnapshot& snapshot, const AppSettings& settings, uint32_t nowMs);
    void drawSweepBeam();
    void drawRingsAndCrosshairs(const AppSettings& settings);
    void drawAircraftMarkers(const RadarSnapshot& snapshot, const AppSettings& settings, bool blinkOn);
    void drawRadarOverlayMessage(const char* line1, const char* line2, uint16_t color);
    void drawSidebar(const RadarSnapshot& snapshot, const AppSettings& settings, uint32_t nowMs);
    void drawButtons(const AppSettings& settings, bool highlightRange = false, bool highlightCfg = false);
    void drawGearIcon(int16_t cx, int16_t cy, uint16_t color, uint16_t bg);
};
