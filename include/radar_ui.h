#pragma once

#include <TFT_eSPI.h>
#include "config.h"

enum UiAction : uint8_t {
    UI_ACTION_NONE = 0,
    UI_ACTION_CYCLE_RADIUS,
    UI_ACTION_CYCLE_FILTER,
    UI_ACTION_TOGGLE_UNITS,
    UI_ACTION_CYCLE_THEME,
    UI_ACTION_TOGGLE_MUTE,
    UI_ACTION_OPEN_CONFIG,
    UI_ACTION_SHOW_WEATHER,
    UI_ACTION_SHOW_AIRPORT,
    UI_ACTION_EXPAND_TARGET,
    UI_ACTION_TARGET_SELECTED,
    UI_ACTION_TARGET_CLEARED
};

struct LabelRect {
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
};

class RadarUI {
public:
    explicit RadarUI(TFT_eSPI& tft);

    bool begin(const AppSettings& settings);

    // Applies rotation, color inversion, language, theme palette, and parses airport markers.
    void applyDisplaySettings(const AppSettings& settings);

    // Overrides active theme temporarily (used by Quiet Hours Night Mode) without overwriting NVS.
    void setActiveTheme(uint8_t theme);

    void drawStaticFrame(const AppSettings& settings, bool isMuted);

    void render(const RadarSnapshot& snapshot, const AppSettings& settings,
                bool quietActive, bool isMuted, bool sdMounted, uint32_t nowMs);

    void showToast(const char* text, uint32_t nowMs, uint32_t durationMs = 1400UL);

    UiAction handleTouch(bool isLongPress, int16_t sx, int16_t sy,
                         const RadarSnapshot& snapshot, const AppSettings& settings, uint32_t nowMs);

    void clearSelection();
    void lockAircraft(const char* hex, const char* callsign, uint32_t nowMs) {
        if (!hex || hex[0] == '\0') return;
        if (strcmp(_lockedHex, hex) != 0) {
            _altHistCnt = 0;
            _altHistStamp = 0;
        }
        strlcpy(_lockedHex, hex, sizeof(_lockedHex));
        strlcpy(_lockedCallsign, callsign ? callsign : hex, sizeof(_lockedCallsign));
        _lockedLastSeenMs = nowMs;
        _detailPage = 0;
        _hasLock = true;
        _sidebarDirty = true;
    }

    const char* lockedCallsign() const { return _hasLock ? _lockedCallsign : nullptr; }
    const char* lockedHex() const      { return _hasLock ? _lockedHex : nullptr; }
    const AirportMarker* selectedAirport() const {
        return (_selAptIdx >= 0 && _selAptIdx < static_cast<int>(MAX_AIRPORTS)) ? &_airports[_selAptIdx] : nullptr;
    }
    uint8_t getLockedAltHistory(int32_t out[16]) const {
        for (uint8_t i = 0; i < _altHistCnt; ++i) out[i] = _altHist[i];
        return _altHistCnt;
    }
    uint32_t lastFrameRenderMs() const { return _lastRenderDurMs; }

    void drawSplash(const char* subtitle);
    void drawPortalScreen(const char* apSsid, const char* apIp, bool isFirstBoot);

private:
    struct TrailPoint {
        float eastNm;
        float northNm;
    };

    struct TrailTrack {
        char       hex[8];
        TrailPoint pts[TRAIL_POINTS];
        uint8_t    count;
        uint8_t    head;
        uint32_t   lastSeenMs;
        bool       visible;  // Cached once per update/filter check (O(1) trail draw)
    };

    TFT_eSPI&     _tft;
    TFT_eSprite   _sprite;
    ThemePalette  _palette;
    uint8_t       _activeTheme = THEME_GREEN;
    bool          _spriteOk    = false;

    float         _sinLut[360];
    float         _cosLut[360];

    AirportMarker _airports[MAX_AIRPORTS];
    CityMarker    _cities[MAX_CITIES];
    int8_t        _selAptIdx = -1;
    int32_t       _altHist[16] = {0};
    uint8_t       _altHistCnt  = 0;
    uint32_t      _altHistStamp = 0;
    uint32_t      _lastRenderDurMs = 0;
    uint8_t       _colorMode = COLOR_BY_ALT;
    int16_t       _activeEmgIdx = -1;
    TrailTrack    _trails[MAX_AIRCRAFT];
    uint32_t      _lastTrailStamp = 0;

    float    _sweepAngleDeg = 0.0f;
    float    _mapRotationDeg = 0.0f;  // Non-zero in Heading-Up mode
    uint32_t _lastFrameMs   = 0;
    uint32_t _lastSidebarMs = 0;

    char     _lockedHex[8]       = {0};
    char     _lockedCallsign[10] = {0};
    uint32_t _lockedLastSeenMs   = 0;
    uint8_t  _detailPage         = 0;  // 0 = flight summary, 1 = technical details
    bool     _hasLock            = false;
    bool     _sidebarDirty       = true;
    bool     _buttonsDirty       = true;

    char     _toastText[28] = {0};
    uint32_t _toastUntilMs  = 0;

    // Brief visual tap ripple on radar for unmistakable touch feedback
    int16_t  _tapRippleX       = -1;
    int16_t  _tapRippleY       = -1;
    uint32_t _tapRippleUntilMs = 0;

    // Sidebar render cache (eliminates 1 Hz full-panel flicker)
    uint16_t  _lastCount        = 0xFFFF;
    uint16_t  _lastRadiusNm     = 0xFFFF;
    uint8_t   _lastUnits        = 0xFF;
    uint8_t   _lastLang         = 0xFF;
    uint8_t   _lastTheme        = 0xFF;
    uint8_t   _lastFilter       = 0xFF;
    uint8_t   _lastLabelFmt     = 0xFF;
    uint8_t   _lastDetailMask   = 0xFF;
    uint8_t   _lastDetailPage   = 0xFF;
    int32_t   _lastMinAlt       = -1;
    int32_t   _lastMaxAlt       = -1;
    int8_t    _lastRssi         = 0;
    NetStatus _lastStatus       = NET_IDLE;
    uint32_t  _lastUpdateStamp  = 0xFFFFFFFF;
    uint32_t  _lastMetarStamp   = 0xFFFFFFFF;
    char      _lastLockedHex[8] = {0};
    char      _lastInfoKey[24]  = {0};
    bool      _lastProxActive   = false;
    bool      _lastQuietActive  = false;
    bool      _lastMuted        = false;
    bool      _lastSdMounted    = false;

    void initTrigLut();
    void loadPalette(uint8_t theme);
    void parseAirports(const AppSettings& settings);
    void parseCities(const AppSettings& settings);
    void fastSinCos(float deg, float& s, float& c) const;
    bool matchesFilter(const AircraftData& ac, const AppSettings& settings) const;

    void updateTrails(const RadarSnapshot& snapshot, const AppSettings& settings);
    void computeAircraftSpritePos(const AircraftData& ac, const AppSettings& settings,
                                  uint32_t lastUpdateMs, uint32_t nowMs, float scale,
                                  int16_t& x, int16_t& y) const;

    uint16_t altitudeColor(const AircraftData& ac, bool blinkOn) const;
    uint16_t sidebarBg() const { return (_activeTheme == THEME_NIGHT) ? 0x1000 : COL_SIDEBAR_BG; }
    uint16_t dividerCol() const { return (_activeTheme == THEME_NIGHT) ? 0x4000 : COL_BORDER; }

    void rotatePoint(float eastNm, float northNm, float& outX, float& outY) const;
    void drawRadarFrame(const RadarSnapshot& snapshot, const AppSettings& settings,
                        bool quietActive, uint32_t nowMs);
    void drawSweepFan();
    void drawRingsAndCrosshairs(const AppSettings& settings, bool proxActive,
                                bool quietActive, bool blinkOn);
    void drawAirports(const RadarSnapshot& snapshot, const AppSettings& settings, float scale,
                      struct LabelRect* usedLabels, uint8_t& usedCount);
    void drawCities(const AppSettings& settings, float scale,
                    struct LabelRect* usedLabels, uint8_t& usedCount);
    void drawTrails(const AppSettings& settings, float scale);
    void drawAircraftMarkers(const RadarSnapshot& snapshot, const AppSettings& settings,
                             uint32_t nowMs, float scale, bool blinkOn,
                             struct LabelRect* usedLabels, uint8_t usedCount);
    void drawRadarOverlayMessage(const char* line1, const char* line2, uint16_t color);
    void drawWifiBars(int16_t x, int16_t y, int8_t rssi, NetStatus status);
    void drawSidebar(const RadarSnapshot& snapshot, const AppSettings& settings,
                     bool quietActive, bool sdMounted, uint32_t nowMs, bool proxActive, bool isStale);
    void drawAgeLineOnly(const RadarSnapshot& snapshot, const AppSettings& settings,
                         uint32_t nowMs, bool isStale);
    void drawButtons(const AppSettings& settings, bool isMuted,
                     bool highlightRange = false, bool highlightCfg = false);
    void drawGearIcon(int16_t cx, int16_t cy, uint16_t color, uint16_t bg);
    void drawMuteIcon(int16_t cx, int16_t cy, bool isMuted, uint16_t color, uint16_t bg);
};
