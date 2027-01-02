#pragma once

#include <Arduino.h>

// ---------------------------------------------------------------------------
// Project Identity & OTA Update Source
// ---------------------------------------------------------------------------
#define APP_NAME            "CYD-FlightRadar"
#define APP_VERSION         "2.4.0"
#define AP_SETUP_SSID       "CYD-FlightRadar-Setup"
#define AP_TIMEOUT_SECONDS  300
#define MDNS_HOSTNAME       "cyd-flightradar"

#define GITHUB_RELEASES_API "https://api.github.com/repos/alfonsop123/CYD-FlightRadar/releases/latest"

#ifndef CYD_VARIANT_NAME
#define CYD_VARIANT_NAME "ILI9341"
#endif

#ifndef CYD_OTA_ASSET_NAME
#define CYD_OTA_ASSET_NAME "cyd-flightradar-ili9341-firmware.bin"
#endif

#ifndef CYD_DEFAULT_INVERT
#define CYD_DEFAULT_INVERT 0
#endif

// ---------------------------------------------------------------------------
// CYD (ESP32-2432S028R) Hardware Pins
// Bus allocation (ZERO SPI conflicts!):
//   HSPI (hw)     -> TFT Display   (12/13/14/15)
//   VSPI (hw)     -> microSD Card  (18/19/23/5)
//   Software SPI  -> XPT2046 Touch (25/39/32/33)
// ---------------------------------------------------------------------------
#define CYD_TFT_BL          21
#define CYD_SPEAKER_PIN     26
#define CYD_LDR_PIN         34
#define CYD_BOOT_BTN        0

// microSD card slot (hardware VSPI)
#define CYD_SD_CS           5
#define CYD_SD_SCK          18
#define CYD_SD_MISO         19
#define CYD_SD_MOSI         23

// Backlight LEDC PWM (Channel 0)
#define BL_PWM_CHANNEL      0
#define BL_PWM_FREQ         5000
#define BL_PWM_RES          8
#define BL_MIN_DUTY         20
#define BL_MAX_DUTY         255
#define BL_DEFAULT_DUTY     220

// Speaker LEDC PWM (Channel 1)
#define AUDIO_PWM_CHANNEL   1
#define AUDIO_PWM_RES       8

// Onboard RGB LED (active LOW)
#define CYD_LED_R           4
#define CYD_LED_G           16
#define CYD_LED_B           17

// Resistive Touchscreen (XPT2046) — software SPI avoids VSPI collision with SD
#define XPT2046_IRQ         36
#define XPT2046_MOSI        32
#define XPT2046_MISO        39
#define XPT2046_CLK         25
#define XPT2046_CS          33

// Default XPT2046 calibration bounds (overridable via Touch Calibration Wizard)
#define TS_MINX             200
#define TS_MAXX             3700
#define TS_MINY             240
#define TS_MAXY             3800
#define TS_MIN_PRESSURE     180

// ---------------------------------------------------------------------------
// Screen & Layout Geometry (Landscape 320x240)
// ---------------------------------------------------------------------------
#define SCREEN_W            320
#define SCREEN_H            240

// 220x220 offscreen TFT_eSprite radar canvas (8-bit = ~48.4 KB contiguous SRAM)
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

// Touch regions inside sidebar (screen coordinates)
#define HDR_UNITS_X         234
#define HDR_UNITS_Y         0
#define HDR_UNITS_W         86
#define HDR_UNITS_H         31

#define BTN_RANGE_X         238
#define BTN_RANGE_Y         178
#define BTN_RANGE_W         78
#define BTN_RANGE_H         26

// Bottom row split: [CFG] + larger finger-friendly [MUTE]
#define BTN_CFG_X           238
#define BTN_CFG_Y           209
#define BTN_CFG_W           44
#define BTN_CFG_H           26

#define BTN_MUTE_X          285
#define BTN_MUTE_Y          209
#define BTN_MUTE_W          31
#define BTN_MUTE_H          26

#define AIRCRAFT_TAP_RADIUS 34
#define AIRCRAFT_SNAP_RADIUS 54

// ---------------------------------------------------------------------------
// Radar, Alerts & Networking Defaults (NO personal data or local IPs)
// ---------------------------------------------------------------------------
#define DEFAULT_LAT             0.0
#define DEFAULT_LON             0.0
#define DEFAULT_RADIUS_NM       25
#define DEFAULT_POLL_SEC        15
#define MIN_POLL_SEC            5
#define MAX_POLL_SEC            600
#define DEFAULT_PROX_ALERT_NM   5
#define DEFAULT_ALT_MIN_FT      0
#define DEFAULT_ALT_MAX_FT      50000
#define DEFAULT_FPS_CAP         30
#define MAX_AIRCRAFT            64
#define MAX_AIRPORTS            8
#define MAX_CITIES              6
#define MAX_FLYOVER_LOG         10
#define MAX_SAVED_WIFI          3
#define TRAIL_POINTS            8
#define DEAD_RECKON_MAX_SEC     30.0f
#define CUSTOM_URL_MAX_LEN      192
#define WEBHOOK_URL_MAX_LEN     160
#define WATCHLIST_MAX_LEN       128
#define AIRPORTS_STR_MAX_LEN    256
#define CITIES_STR_MAX_LEN      180

#define NM_TO_KM                1.852f
#define KT_TO_KMH               1.852f
#define EARTH_RADIUS_NM         3440.065f

// Public unfiltered ADS-B API templates (no API key required)
#define ADSB_FI_URL_FMT         "https://opendata.adsb.fi/api/v2/lat/%.4f/lon/%.4f/dist/%u"
#define ADSB_FI_V3_URL_FMT      "https://opendata.adsb.fi/api/v3/lat/%.4f/lon/%.4f/dist/%u"
#define ADSB_AIRPLANES_LIVE_FMT "https://api.airplanes.live/v2/point/%.4f/%.4f/%u"
#define ADSB_LOL_URL_FMT        "https://api.adsb.lol/v2/lat/%.4f/lon/%.4f/dist/%u"
#define ADSBDB_ROUTE_URL_FMT    "https://api.adsbdb.com/v0/callsign/%s"
#define ADSBDB_AIRCRAFT_URL_FMT    "https://api.adsbdb.com/v0/aircraft/%s"
#define AVIATION_WEATHER_METAR_FMT "https://aviationweather.gov/api/data/metar?ids=%s&format=json"

// dbFlags bitmasks
#define DBFLAG_MILITARY         0x01
#define DBFLAG_INTERESTING      0x02
#define DBFLAG_PIA              0x04
#define DBFLAG_LADD             0x08

// Audio alert trigger bitmasks
#define ALERT_EMERGENCY         0x01
#define ALERT_PROXIMITY         0x02
#define ALERT_MILITARY          0x04
#define ALERT_GOVERNMENT        0x08
#define ALERT_HELICOPTER        0x10
#define ALERT_WATCHLIST         0x20

// Default quiet hours (22:00 -> 07:00 local)
#define DEFAULT_QUIET_START_HR  22
#define DEFAULT_QUIET_END_HR    7

// ---------------------------------------------------------------------------
// RGB332-Safe Common Colors
// ---------------------------------------------------------------------------
#define COL_BLACK           0x0000
#define COL_WHITE           0xFFFF
#define COL_SIDEBAR_BG      0x0842
#define COL_BORDER          0x2945
#define COL_BTN_BG          0x0120
#define COL_BTN_CFG_BG      0x2104

#define COL_ALT_GND         0x8410
#define COL_ALT_LOW         0xFC00
#define COL_ALT_CLIMB       0xFFE0
#define COL_ALT_MID         0x07E0
#define COL_ALT_CRUISE      0x07FF
#define COL_ALT_HIGH        0xF81F
#define COL_EMERGENCY       0xF800
#define COL_MILITARY        0xFE00
#define COL_WATCHED         0xF81F
#define COL_AIRPORT         0xFFFF
#define COL_LOCKED          0xFFFF
#define COL_WARN            0xFC00
#define COL_ERROR           0xF800
#define COL_TEXT_DIM        0x8410

#define COL_SWEEP_LEAD      0x07E0
#define COL_GRID_OUTER      0x0480
#define COL_GRID_RING       0x0240
#define COL_GRID_LABEL      0x05A0

// ---------------------------------------------------------------------------
// Shared Enums & Data Structures
// ---------------------------------------------------------------------------
enum DataSourceMode : uint8_t {
    SOURCE_ADSB_FI        = 0,
    SOURCE_ADSB_LOL       = 1,
    SOURCE_CUSTOM_URL     = 2,
    SOURCE_AIRPLANES_LIVE = 3
};

enum DistanceUnit : uint8_t {
    UNIT_NM = 0,
    UNIT_KM = 1
};

enum DisplayRotation : uint8_t {
    ROT_LANDSCAPE_RIGHT = 1,
    ROT_LANDSCAPE_LEFT  = 3
};

enum RadarTheme : uint8_t {
    THEME_GREEN   = 0,
    THEME_AMBER   = 1,
    THEME_CYAN    = 2,
    THEME_STEALTH = 3,
    THEME_NIGHT   = 4,
    THEME_COUNT   = 5
};

enum AltFilter : uint8_t {
    FILTER_ALL   = 0,
    FILTER_AIR   = 1,
    FILTER_LOW   = 2,
    FILTER_HIGH  = 3,
    FILTER_MIL   = 4,
    FILTER_WATCH = 5,
    FILTER_COUNT = 6
};

enum Language : uint8_t {
    LANG_EN    = 0,
    LANG_ES    = 1,
    LANG_FR    = 2,
    LANG_DE    = 3,
    LANG_COUNT = 4
};

enum AircraftCategory : uint8_t {
    CAT_UNKNOWN = 0,
    CAT_LIGHT   = 1,
    CAT_JET     = 2,
    CAT_HEAVY   = 3,
    CAT_ROTOR   = 4,
    CAT_SPECIAL = 5,
    CAT_GROUND  = 6
};

struct ThemePalette {
    uint16_t gridRing;
    uint16_t gridOuter;
    uint16_t gridLabel;
    uint16_t sweep1;
    uint16_t sweep2;
    uint16_t sweep3;
    uint16_t sweep4;
    uint16_t sweepLead;
    uint16_t trailDim;
    uint16_t proxRing;
};

// Radar on-screen aircraft label formats
enum LabelFormat : uint8_t {
    LBL_CALLSIGN         = 0,  // DAL123
    LBL_CALLSIGN_ALT     = 1,  // DAL123 34k
    LBL_ALT_SPD          = 2,  // 34k 450kt
    LBL_CALLSIGN_SPD     = 3,  // DAL123 450
    LBL_TYPE_ALT         = 4,  // B738 34k
    LBL_CALLSIGN_ALT_SPD = 5,  // DAL123 34k 450
    LBL_FORMAT_COUNT     = 6
};

// Sidebar detail card visibility bitmask
#define DTL_ROUTE            0x01
#define DTL_DIST_BRG         0x02
#define DTL_ALT_VS           0x04
#define DTL_SPEED            0x08
#define DTL_HDG              0x10
#define DTL_SQUAWK           0x20
#define DTL_REG_HEX          0x40
#define DTL_DEFAULT_MASK     0x7F

struct SavedWifi {
    char ssid[33];
    char pass[65];
};
struct AirportMarker {
    char   code[6];
    double lat;
    double lon;
    float  eastNm;
    float  northNm;
    bool   valid;
};

enum NetStatus : uint8_t {
    NET_IDLE = 0,
    NET_CONNECTING,
    NET_OK,
    NET_DEMO,
    NET_NO_LOCATION,
    NET_WIFI_ERROR,
    NET_HTTP_ERROR,
    NET_JSON_ERROR,
    NET_RATE_LIMITED
};

// Color-by modes for aircraft markers
enum ColorMode : uint8_t {
    COLOR_BY_ALT   = 0,  // Rainbow altitude bands (default)
    COLOR_BY_VRATE = 1,  // Climbing green / level cyan / descending orange
    COLOR_BY_ROLE  = 2,  // Military / Watch / Heli / Heavy / Jet / Light
    COLOR_MODE_CNT = 3
};

// Onboard RGB LED modes
enum LedMode : uint8_t {
    LED_MODE_OFF      = 0,
    LED_MODE_ALERTS   = 1,  // Emergency red / prox yellow (default)
    LED_MODE_TRAFFIC  = 2,  // Subtle pulse indicating nearby traffic
    LED_MODE_COUNT    = 3
};

struct CityMarker {
    char  name[14];
    float eastNm;
    float northNm;
    bool  valid;
};

struct FlyoverEntry {
    char     callsign[10];
    char     type[6];
    char     reason[6];   // EMG, WTC, MIL, GOV, PROX
    char     timeStr[8];  // HH:MM or up+Xm
    int32_t  altFt;
    float    distNm;
};

struct FeedHealth {
    const char* badge;
    uint8_t     fails;
    bool        coolingDown;
};

struct AppSettings {
    double   homeLat;
    double   homeLon;
    uint16_t radiusNm;
    uint8_t  sourceMode;
    char     customUrl[CUSTOM_URL_MAX_LEN];
    char     webhookUrl[WEBHOOK_URL_MAX_LEN];
    bool     invertColors;
    uint8_t  rotation;
    uint8_t  units;
    uint8_t  language;
    uint16_t pollIntervalSec;
    uint8_t  fpsCap;           // 15, 24, 30, or 45 FPS
    uint16_t cpuMhz;           // 80, 160, or 240 MHz
    uint8_t  labelFormat;      // LabelFormat enum
    uint8_t  detailMask;       // DTL_* bitmask for locked sidebar card
    uint8_t  colorMode;        // ColorMode enum
    uint8_t  theme;
    uint8_t  altFilter;
    int32_t  minAltFt;
    int32_t  maxAltFt;
    bool     showTrails;
    bool     smoothMotion;
    bool     headingUp;        // Rotate radar so locked aircraft track points UP
    bool     autoZoom;         // Smart dynamic radius zoom when skies empty/busy
    bool     routeLookup;
    uint16_t proxAlertNm;
    bool     autoBrightness;
    uint8_t  brightness;
    bool     ledAlerts;
    uint8_t  ledMode;          // LedMode enum
    bool     audioEnabled;
    uint8_t  alertMask;
    char     watchlist[WATCHLIST_MAX_LEN];
    bool     quietEnabled;
    int8_t   tzOffsetHours;
    uint8_t  quietStartHr;
    uint8_t  quietEndHr;
    bool     quietMuteAudio;
    bool     quietAutoDim;
    bool     quietNightTheme;
    bool     nightClockMode;   // Dim big clock + weather during Quiet Hours
    uint16_t sleepTimeoutMin;  // 0 = always on; otherwise backlight off after N min idle
    bool     sleepOnlyQuiet;   // Only auto-sleep screen during Quiet Hours
    char     airportsStr[AIRPORTS_STR_MAX_LEN];
    char     citiesStr[CITIES_STR_MAX_LEN];
    bool     sdLogEnabled;
    int16_t  tsMinX;
    int16_t  tsMaxX;
    int16_t  tsMinY;
    int16_t  tsMaxY;
    bool     invertTouchX;
    bool     invertTouchY;
    bool     runTouchCalNext;
    bool     demoMode;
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
    uint8_t  category;
    uint8_t  dbFlags;
    bool     onGround;
    bool     hasHeading;
    bool     approaching;
    float    cpaDistNm;      // Closest Point of Approach distance (nm)
    uint16_t cpaEtaSec;      // Estimated seconds to CPA (0 if moving away)
    bool     watched;
    bool     emergency;
};

struct RouteInfo {
    char callsign[10];
    char hex[8];
    char origin[5];
    char dest[5];
    char airline[18];
    char model[18];
    bool found;
    bool isAircraftFallback;
    bool fetched;
};

struct MetarInfo {
    char     station[6];
    char     fltCat[6];    // VFR, MVFR, IFR, LIFR
    char     windDir[5];   // "270" or "VRB"
    char     visib[6];     // "10+", "6", "2.5"
    int16_t  windKt;
    int16_t  tempC;
    float    altim;        // hPa (>500) or inHg
    bool     hasTemp;
    bool     valid;
    uint32_t lastFetchMs;
};

struct SessionStats {
    float    closestDistNm;
    char     closestCs[10];
    int32_t  highestAltFt;
    char     highestCs[10];
    float    fastestKt;
    char     fastestCs[10];
    uint32_t uniqueSeen;
};

struct RadarSnapshot {
    AircraftData aircraft[MAX_AIRCRAFT];
    uint32_t     seq;
    uint16_t     count;
    uint16_t     totalInRange;
    uint16_t     milCount;
    uint16_t     watchCount;
    int16_t      closestAirborneIdx;
    int8_t       wifiRssi;
    bool         anyEmergency;
    NetStatus    status;
    int16_t      lastHttpCode;
    uint32_t     lastUpdateMs;
    uint32_t     fetchDurationMs;
    uint32_t     freeHeapBytes;
    char         activeFeed[6];
    RouteInfo    route;
    MetarInfo    metar;
    SessionStats stats;
};
