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
    // Settings Menu & First-Boot Strings
    const char* settingsTitle;
    const char* offlineHint;
    const char* tileTheme;
    const char* tileUnits;
    const char* tileFilter;
    const char* tileAudio;
    const char* tileBright;
    const char* tileInvert;
    const char* tileHdgUp;
    const char* tileLang;
    const char* tileDemo;
    const char* tileTouch;
    const char* tileCal;
    const char* tileWifiAp;
    const char* tileSetup;
    const char* tileReturn;
    const char* onTxt;
    const char* offTxt;
    const char* mutedTxt;
    const char* cancelBack;
    const char* fbPrompt;
    const char* fbOpt1;
    const char* fbOpt2;
    const char* fbOpt3;
    // Settings Page 2 tiles
    const char* tileMore;
    const char* tileBack;
    const char* tileFps;
    const char* tileCpu;
    const char* tileLabels;
    const char* tileTrails;
    const char* tileSmooth;
    const char* tileRotate;
    const char* tileAutoBl;
    const char* tileSleep;
    const char* tileQuiet;
    const char* tileSdLog;
    // Settings Page 3 tiles (Updates & Tools)
    const char* tileOta;
    const char* tileCheck;
    const char* tileReboot;
    const char* tileRestart;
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
            "TOUCH CALIBRATION", "Tap crosshair center", "CALIBRATION SAVED!", "TIMED OUT", "BAD SPAN - RETRY",
            "SETTINGS", "OFFLINE - tap SETUP",
            "THEME", "UNITS", "FILTER", "AUDIO", "BRIGHT", "INVERT",
            "HDG-UP", "LANG", "DEMO", "TOUCH", "CAL", "WI-FI AP", "SETUP", "RETURN",
            "ON", "OFF", "MUTED", "CANCEL / BACK",
            "Choose how to start:", "1. WI-FI HOTSPOT SETUP", "2. ON-DEVICE SETTINGS", "3. TRY DEMO MODE",
            "MORE >", "< BACK", "FPS CAP", "CPU CLK", "LABELS", "TRAILS",
            "SMOOTH", "ROTATE", "AUTO-BL", "SLEEP", "QUIET", "SD LOG",
            "OTA UPDATE", "CHECK", "REBOOT", "RESTART"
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
            "CALIBRAR TACTIL", "Toca la cruz", "CALIBRACION LISTA!", "TIEMPO AGOTADO", "RANGO INVALIDO",
            "AJUSTES", "SIN RED - toca AP",
            "TEMA", "UNID", "FILTRO", "AUDIO", "BRILLO", "INVERT",
            "RUM-AR", "IDIOMA", "DEMO", "TACTIL", "CAL", "WI-FI AP", "CONFIG", "VOLVER",
            "SI", "NO", "MUDO", "CANCELAR / VOLVER",
            "Elige como iniciar:", "1. CONFIG WI-FI AP", "2. AJUSTES PANTALLA", "3. MODO DEMO",
            "MAS >", "< VOLV", "FPS MAX", "CPU CLK", "ETIQUET", "ESTELAS",
            "SUAVE", "ROTAR", "AUTO-BR", "REPOSO", "SILENC", "LOG SD",
            "ACT. OTA", "BUSCAR", "REINIC.", "REINIC"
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
            "CALIBRAGE TACTILE", "Touchez la croix", "CALIBRAGE ENREGISTRE", "DELAI EXPIRE", "PLAGE INVALIDE",
            "REGLAGES", "HORS LIGNE - AP",
            "THEME", "UNITES", "FILTRE", "AUDIO", "LUMIN", "INVERT",
            "CAP-HT", "LANGUE", "DEMO", "TACTIL", "CAL", "WI-FI AP", "CONFIG", "RETOUR",
            "OUI", "NON", "MUET", "ANNULER / RETOUR",
            "Choisir le demarrage:", "1. HOTSPOT WI-FI", "2. REGLAGES ECRAN", "3. MODE DEMO",
            "PLUS >", "< RETR", "FPS MAX", "CPU CLK", "LABELS", "TRACES",
            "FLUIDE", "ROTAT.", "AUTO-LU", "VEILLE", "CALME", "LOG SD",
            "MAJ OTA", "VERIF", "REDEMAR", "REBOOT"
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
            "TOUCH KALIBRIERUNG", "Kreuz antippen", "KALIBRIERUNG OK!", "ZEIT ABGELAUFEN", "UNGUELTIGER BEREICH",
            "EINSTELL.", "OFFLINE - WLAN AP",
            "THEMA", "EINH.", "FILTER", "TON", "HELL", "INVERT",
            "KURS-O", "SPR.", "DEMO", "TOUCH", "KAL", "WLAN AP", "SETUP", "ZURUCK",
            "AN", "AUS", "STUMM", "ABBRECHEN / ZURUCK",
            "Startoption wahlen:", "1. WLAN HOTSPOT", "2. GERATE-MENUE", "3. DEMO MODUS",
            "MEHR >", "< ZUR", "FPS MAX", "CPU CLK", "LABELS", "SPUREN",
            "WEICH", "DREHEN", "AUTO-BL", "SCHLAF", "RUHE", "SD LOG",
            "OTA UPDATE", "PRUFEN", "NEUST.", "NEUST."
        }
    };
    return TABLE[(lang < LANG_COUNT) ? lang : LANG_EN];
}

inline ThemePalette themePaletteFor(uint8_t theme) {
    switch (theme) {
        case THEME_AMBER:
            return {0x6120, 0x8240, 0xC480, 0x4120, 0x6120, 0x8240, 0xC480, 0xFC00, 0x6120, 0xFFE0};
        case THEME_CYAN:
            return {0x0255, 0x0375, 0x05BF, 0x012A, 0x0255, 0x0375, 0x05BF, 0x07FF, 0x0255, 0xFC00};
        case THEME_STEALTH:
            return {0x2104, 0x4208, 0x630C, 0x2104, 0x3186, 0x4208, 0x630C, 0x8410, 0x2104, 0xFC00};
        case THEME_NIGHT:
            return {0x2000, 0x4000, 0x8000, 0x2000, 0x4000, 0x6000, 0x8000, 0xC000, 0x4000, 0xF800};
        case THEME_GREEN:
        default:
            return {0x0240, 0x0480, 0x05A0, 0x0120, 0x0240, 0x0360, 0x05A0, 0x07E0, 0x0240, 0xFFE0};
    }
}
