#pragma once

#include <Arduino.h>

// ---------------------------------------------------------------------------
// Project Identity
// ---------------------------------------------------------------------------
#define APP_NAME            "CYD-FlightRadar"
#define APP_VERSION         "1.0.0"
#define AP_SETUP_SSID       "CYD-FlightRadar-Setup"
#define AP_TIMEOUT_SECONDS  300

#ifndef CYD_VARIANT_NAME
#define CYD_VARIANT_NAME "ILI9341"
#endif

#ifndef CYD_DEFAULT_INVERT
#define CYD_DEFAULT_INVERT 0
#endif

// ---------------------------------------------------------------------------
// CYD (ESP32-2432S028R) Hardware Pins
// Display SPI (HSPI) pins are configured in platformio.ini build_flags.
// ---------------------------------------------------------------------------
#define CYD_TFT_BL          21
#define CYD_BOOT_BTN        0

// Onboard RGB LED (active LOW)
#define CYD_LED_R           4
#define CYD_LED_G           16
#define CYD_LED_B           17

// Resistive Touchscreen (XPT2046) on dedicated VSPI bus
#define XPT2046_IRQ         36
#define XPT2046_MOSI        32
#define XPT2046_MISO        39
#define XPT2046_CLK         25
#define XPT2046_CS          33

// Default XPT2046 calibration bounds (typical CYD panels)
#define TS_MINX             200
#define TS_MAXX             3700
#define TS_MINY             240
#define TS_MAXY             3800
#define TS_MIN_PRESSURE     280

// ---------------------------------------------------------------------------
// Screen & Layout Geometry (Landscape 320x240)
// ---------------------------------------------------------------------------
#define SCREEN_W            320
#define SCREEN_H            240

// 220x220 offscreen TFT_eSprite radar canvas (8-bit = ~48.4 KB RAM)
#define RADAR_SIZE          220
#define RADAR_X             8
#define RADAR_Y             10
#define RADAR_CX            (RADAR_SIZE / 2)
#define RADAR_CY            (RADAR_SIZE / 2)
#define RADAR_RADIUS_PX     100

// Right sidebar panel
#define SIDEBAR_X           234
#define SIDEBAR_Y           0
#define SIDEBAR_W           (SCREEN_W - SIDEBAR_X)
#define SIDEBAR_H           SCREEN_H

// Touch buttons inside sidebar (screen coordinates)
#define BTN_RANGE_X         238
#define BTN_RANGE_Y         178
#define BTN_RANGE_W         78
#define BTN_RANGE_H         26

#define BTN_CFG_X           238
#define BTN_CFG_Y           209
#define BTN_CFG_W           78
#define BTN_CFG_H           26

// Touch hit radius when tapping an aircraft marker
#define AIRCRAFT_TAP_RADIUS 20

// ---------------------------------------------------------------------------
// Radar & Networking Defaults (NO personal data or local IPs)
// ---------------------------------------------------------------------------
#define DEFAULT_LAT         0.0
#define DEFAULT_LON         0.0
#define DEFAULT_RADIUS_NM   25
#define DEFAULT_POLL_SEC    15
#define MIN_POLL_SEC        5
#define MAX_POLL_SEC        600
#define MAX_AIRCRAFT        64
#define CUSTOM_URL_MAX_LEN  192

#define NM_TO_KM            1.852f
#define KT_TO_KMH           1.852f
#define EARTH_RADIUS_NM     3440.065f

// Public unfiltered ADS-B API templates (no API key required)
// adsb.fi public endpoint allows up to 1 req/sec (recommended default).
#define ADSB_FI_URL_FMT     "https://opendata.adsb.fi/api/v2/lat/%.4f/lon/%.4f/dist/%u"
// adsb.lol anonymous keyless endpoint is limited to 500 req/day per IP.
#define ADSB_LOL_URL_FMT    "https://api.adsb.lol/v2/lat/%.4f/lon/%.4f/dist/%u"

// ---------------------------------------------------------------------------
// RGB332-Safe Palette (all values preserve distinct shades in 8-bit sprite)
// ---------------------------------------------------------------------------
#define COL_BLACK           0x0000  // (0,0,0)
#define COL_WHITE           0xFFFF  // (7,7,3)
#define COL_PANEL_BG        0x0001  // Subtle dark tint for 16-bit sidebar
#define COL_SIDEBAR_BG      0x0842  // Dark slate (16-bit main TFT)
#define COL_BORDER          0x2945  // Muted steel border (16-bit main TFT)
#define COL_BTN_BG          0x0120  // Dark green button fill
#define COL_BTN_CFG_BG      0x2104  // Dark slate button fill

// Radar phosphor greens (exact RGB332 steps so nothing collapses to black)
#define COL_GRID_RING       0x0240  // (0,2,0) dim ring
#define COL_GRID_AXIS       0x0240  // (0,2,0) crosshairs
#define COL_GRID_OUTER      0x0480  // (0,4,0) outer ring
#define COL_GRID_LABEL      0x05A0  // (0,5,0) ring / compass labels
#define COL_SWEEP_1         0x0120  // (0,1,0) trail tail
#define COL_SWEEP_2         0x0240  // (0,2,0) trail mid
#define COL_SWEEP_3         0x0360  // (0,3,0) trail near
#define COL_SWEEP_4         0x05A0  // (0,5,0) trail bright
#define COL_SWEEP_LEAD      0x07E0  // (0,7,0) leading beam

// Altitude-based aircraft colors (distinct in both RGB332 & RGB565)
#define COL_ALT_GND         0x8410  // Ground / taxi (gray)
#define COL_ALT_LOW         0xFC00  // < 5,000 ft (orange)
#define COL_ALT_CLIMB       0xFFE0  // 5,000 - 14,999 ft (yellow)
#define COL_ALT_MID         0x07E0  // 15,000 - 27,999 ft (green)
#define COL_ALT_CRUISE      0x07FF  // 28,000 - 37,999 ft (cyan)
#define COL_ALT_HIGH        0xF81F  // >= 38,000 ft (magenta)
#define COL_EMERGENCY       0xF800  // Squawk 7500/7600/7700 (red)
#define COL_LOCKED          0xFFFF  // Selected target reticle (white)
#define COL_WARN            0xFC00  // Warning / connecting (amber)
#define COL_ERROR           0xF800  // Error indicator (red)
#define COL_TEXT_DIM        0x8410  // Secondary sidebar text

// ---------------------------------------------------------------------------
// Shared Enums & Data Structures
// ---------------------------------------------------------------------------
enum DataSourceMode : uint8_t {
    SOURCE_ADSB_FI    = 0,
    SOURCE_ADSB_LOL   = 1,
    SOURCE_CUSTOM_URL = 2
};

enum DistanceUnit : uint8_t {
    UNIT_NM = 0,
    UNIT_KM = 1
};

enum DisplayRotation : uint8_t {
    ROT_LANDSCAPE_RIGHT = 1,  // USB port on right (standard CYD)
    ROT_LANDSCAPE_LEFT  = 3   // USB port on left (upside-down mount)
};

enum NetStatus : uint8_t {
    NET_IDLE = 0,
    NET_CONNECTING,
    NET_OK,
    NET_NO_LOCATION,
    NET_WIFI_ERROR,
    NET_HTTP_ERROR,
    NET_JSON_ERROR,
    NET_RATE_LIMITED
};

struct AppSettings {
    double   homeLat;
    double   homeLon;
    uint16_t radiusNm;
    uint8_t  sourceMode;
    char     customUrl[CUSTOM_URL_MAX_LEN];
    bool     invertColors;
    uint8_t  rotation;
    uint8_t  units;
    uint16_t pollIntervalSec;
    bool     configured;
};

struct AircraftData {
    char     hex[8];
    char     callsign[10];
    char     reg[10];
    char     type[6];
    char     squawk[6];
    float    lat;
    float    lon;
    float    distanceNm;
    float    bearingDeg;
    float    headingDeg;
    float    speedKt;
    int32_t  altitudeFt;
    int16_t  vertRateFpm;
    bool     onGround;
    bool     hasHeading;
    bool     emergency;
};

struct RadarSnapshot {
    AircraftData aircraft[MAX_AIRCRAFT];
    uint16_t     count;
    uint16_t     totalInRange;
    NetStatus    status;
    int16_t      lastHttpCode;
    uint32_t     lastUpdateMs;
    uint32_t     fetchDurationMs;
    uint32_t     freeHeapBytes;
};
