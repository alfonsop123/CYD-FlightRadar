#pragma once

#include "config.h"

// Compact ASCII-safe localization strings (zero heap usage, compatible with
// TFT_eSPI built-in GLCD / Font 2 across EN, ES, FR, DE).
struct LangStrings {
    const char* radar;
    const char* cfg;
    const char* live;
    const char* sync;
    const char* stale;
    const char* noLoc;
    const char* noWifi;
    const char* waiting;
    const char* holding;
    const char* demo;
    const char* nearest;
    const char* proxAlert;
    const char* ground;
    const char* distBrg;
    const char* distBrgIn;
    const char* alt;
    const char* spd;
    const char* hdgVs;
    const char* holdHint;
    const char* setCoords;
    const char* tapCfgCoords;
    const char* wifiOffline;
    const char* tapCfgWifi;
    const char* rateLimited;
    const char* backingOff;
    const char* quiet;
    const char* fltAll;
    const char* fltAir;
    const char* fltLow;
    const char* fltHigh;
    const char* fltMil;
    const char* fltWatch;
    const char* thmGreen;
    const char* thmAmber;
    const char* thmCyan;
    const char* thmStealth;
    const char* thmNight;
    const char* calTitle;
    const char* calTapCross;
    const char* calDone;
    const char* calTimeout;
    const char* calFailed;
};

inline const LangStrings& i18n(uint8_t lang) {
    static const LangStrings TABLE[LANG_COUNT] = {
        // LANG_EN — English
        {
            "RADAR", "CFG", "LIVE", "SYNC...", "STALE", "NO LOC", "NO WIFI",
            "WAITING...", "HOLDING...", "DEMO", "NEAREST", "PROX ALERT", "GROUND",
            "DIST / BRG", "DIST/BRG IN", "ALT", "SPD", "HDG / VS", "HOLD:FLT/THM",
            "SET HOME COORDS", "Tap CFG -> Enter Lat/Lon",
            "WIFI OFFLINE", "Tap CFG to reconnect",
            "RATE LIMITED", "HTTP 429 - Backing off",
            "QUIET",
            "ALL", "AIR", "<10K", "28K+", "MIL", "WATCH",
            "GREEN", "AMBER", "CYAN", "STEALTH", "NIGHT",
            "TOUCH CALIBRATION", "Tap crosshair center", "CALIBRATION SAVED!", "TIMED OUT", "BAD SPAN - RETRY"
        },
        // LANG_ES — Spanish
        {
            "RADAR", "AJU", "VIVO", "SINC...", "VIEJO", "SIN UBIC", "SIN WIFI",
            "ESPERANDO..", "RETEN...", "DEMO", "CERCANO", "ALERTA PROX", "TIERRA",
            "DIST / RUM", "DIST/RUM EN", "ALT", "VEL", "RUM / VV", "MANT:FLT/TEM",
            "FIJAR COORDS", "Toca AJU -> Lat/Lon",
            "WIFI CAIDO", "Toca AJU p/reconectar",
            "LIMITE API", "HTTP 429 - Esperando",
            "SILENC",
            "TODO", "AIRE", "<10K", "28K+", "MIL", "LISTA",
            "VERDE", "AMBAR", "CIAN", "SIGILO", "NOCHE",
            "CALIBRAR TACTIL", "Toca la cruz", "CALIBRACION LISTA!", "TIEMPO AGOTADO", "RANGO INVALIDO"
        },
        // LANG_FR — French
        {
            "RADAR", "CFG", "DIRECT", "SYNC...", "ANCIEN", "SANS POS", "SANS WIFI",
            "ATTENTE...", "MAINTIEN..", "DEMO", "PROCHE", "ALERTE PROX", "SOL",
            "DIST / CAP", "DIST/CAP IN", "ALT", "VIT", "CAP / VV", "APP:FLT/THM",
            "REGLER POSITION", "CFG -> Entrer Lat/Lon",
            "WIFI HORS LIGNE", "CFG pour reconnecter",
            "LIMITE API", "HTTP 429 - Pause",
            "CALME",
            "TOUS", "VOL", "<10K", "28K+", "MIL", "SUIVI",
            "VERT", "AMBRE", "CYAN", "FURTIF", "NUIT",
            "CALIBRAGE TACTILE", "Touchez la croix", "CALIBRAGE ENREGISTRE", "DELAI EXPIRE", "PLAGE INVALIDE"
        },
        // LANG_DE — German
        {
            "RADAR", "OPT", "LIVE", "SYNC...", "ALT", "KEIN ORT", "KEIN WLAN",
            "WARTE...", "HALTE...", "DEMO", "NAECHST", "NAEHE ALARM", "BODEN",
            "DIST / PEIL", "DIST/PEIL AN", "ALT", "GSW", "KURS / VS", "HALT:FLT/THM",
            "HEIMATSETZEN", "OPT -> Lat/Lon eingeben",
            "WLAN OFFLINE", "OPT zum Verbinden",
            "API LIMIT", "HTTP 429 - Warte",
            "RUHE",
            "ALLE", "LUFT", "<10K", "28K+", "MIL", "LISTE",
            "GRUEN", "BERNST", "CYAN", "TARN", "NACHT",
            "TOUCH KALIBRIERUNG", "Kreuz antippen", "KALIBRIERUNG OK!", "ZEIT ABGELAUFEN", "UNGUELTIGER BEREICH"
        }
    };
    return TABLE[(lang < LANG_COUNT) ? lang : LANG_EN];
}
