#include "audio_alerts.h"

#include <cstring>
#include <strings.h>

namespace {

constexpr size_t   COOLDOWN_SLOTS = 16;
constexpr uint32_t COOLDOWN_MS    = 60000UL;  // Avoid re-beeping same aircraft every poll

struct ToneStep {
    uint16_t freqHz;    // 0 = silence gap
    uint16_t durationMs;
};

struct CooldownEntry {
    char     hex[8];
    uint32_t lastBeepMs;
};

CooldownEntry s_cooldowns[COOLDOWN_SLOTS];
uint8_t       s_cooldownNext = 0;

// Non-blocking playback queue (max 6 tone segments)
ToneStep s_queue[6];
uint8_t  s_queueLen = 0;
uint8_t  s_queueIdx = 0;
uint32_t s_stepEndMs = 0;
bool     s_playing   = false;
bool     s_initOk    = false;

void startSequence(const ToneStep* steps, uint8_t count, uint32_t nowMs) {
    if (!s_initOk || count == 0) return;
    if (count > 6) count = 6;
    for (uint8_t i = 0; i < count; ++i) {
        s_queue[i] = steps[i];
    }
    s_queueLen = count;
    s_queueIdx = 0;
    s_playing  = true;
    s_stepEndMs = nowMs + s_queue[0].durationMs;
    if (s_queue[0].freqHz > 0) {
        ledcWriteTone(AUDIO_PWM_CHANNEL, s_queue[0].freqHz);
    } else {
        ledcWriteTone(AUDIO_PWM_CHANNEL, 0);
    }
}

bool isOnCooldown(const char* hex, uint32_t nowMs) {
    if (!hex || hex[0] == '\0') return true;
    for (size_t i = 0; i < COOLDOWN_SLOTS; ++i) {
        if (s_cooldowns[i].hex[0] != '\0' && strcmp(s_cooldowns[i].hex, hex) == 0) {
            return (nowMs - s_cooldowns[i].lastBeepMs) < COOLDOWN_MS;
        }
    }
    return false;
}

void markCooldown(const char* hex, uint32_t nowMs) {
    for (size_t i = 0; i < COOLDOWN_SLOTS; ++i) {
        if (s_cooldowns[i].hex[0] != '\0' && strcmp(s_cooldowns[i].hex, hex) == 0) {
            s_cooldowns[i].lastBeepMs = nowMs;
            return;
        }
    }
    strlcpy(s_cooldowns[s_cooldownNext].hex, hex, sizeof(s_cooldowns[0].hex));
    s_cooldowns[s_cooldownNext].lastBeepMs = nowMs;
    s_cooldownNext = static_cast<uint8_t>((s_cooldownNext + 1) % COOLDOWN_SLOTS);
}

bool tokenMatchesField(const char* token, size_t tokLen, const char* field, bool prefixOnly) {
    if (!field || field[0] == '\0' || tokLen == 0) return false;
    size_t flen = strlen(field);
    if (prefixOnly) {
        if (tokLen > flen) return false;
        return strncasecmp(field, token, tokLen) == 0;
    }
    if (tokLen > flen) return false;
    for (size_t i = 0; i + tokLen <= flen; ++i) {
        if (strncasecmp(field + i, token, tokLen) == 0) return true;
    }
    return false;
}

} // namespace

namespace AudioAlerts {

void begin() {
    memset(s_cooldowns, 0, sizeof(s_cooldowns));
    ledcSetup(AUDIO_PWM_CHANNEL, 2000, AUDIO_PWM_RES);
    ledcAttachPin(CYD_SPEAKER_PIN, AUDIO_PWM_CHANNEL);
    ledcWriteTone(AUDIO_PWM_CHANNEL, 0);
    s_initOk = true;
}

bool matchesWatchlist(const AircraftData& ac, const char* watchlist) {
    if (!watchlist || watchlist[0] == '\0') return false;

    const char* p = watchlist;
    while (*p) {
        // Skip separators & spaces
        while (*p == ' ' || *p == ',' || *p == ';' || *p == '\t') ++p;
        if (!*p) break;

        const char* start = p;
        while (*p && *p != ',' && *p != ';') ++p;
        size_t len = static_cast<size_t>(p - start);
        while (len > 0 && (start[len - 1] == ' ' || start[len - 1] == '\t')) --len;
        if (len == 0) continue;

        // Match against callsign/airline prefix, registration, aircraft type, or ICAO hex
        if (tokenMatchesField(start, len, ac.callsign, true) ||
            tokenMatchesField(start, len, ac.reg, false) ||
            tokenMatchesField(start, len, ac.type, true) ||
            tokenMatchesField(start, len, ac.hex, true)) {
            return true;
        }
    }
    return false;
}

void evaluate(const RadarSnapshot& snapshot, const AppSettings& settings,
              bool quietMuted, uint32_t nowMs) {
    if (!settings.audioEnabled || quietMuted || s_playing) {
        return;
    }
    if (snapshot.status != NET_OK && snapshot.status != NET_DEMO) {
        return;
    }

    // Priority order: Emergency > Watchlist > Military/Government > Helicopter > Proximity
    uint8_t bestPriority = 0;
    const AircraftData* bestAc = nullptr;

    for (uint16_t i = 0; i < snapshot.count; ++i) {
        const AircraftData& ac = snapshot.aircraft[i];
        if (isOnCooldown(ac.hex, nowMs)) continue;

        uint8_t prio = 0;
        if ((settings.alertMask & ALERT_EMERGENCY) && ac.emergency) {
            prio = 5;
        } else if ((settings.alertMask & ALERT_WATCHLIST) && ac.watched) {
            prio = 4;
        } else if ((settings.alertMask & ALERT_MILITARY) && (ac.dbFlags & DBFLAG_MILITARY)) {
            prio = 3;
        } else if ((settings.alertMask & ALERT_GOVERNMENT) && (ac.dbFlags & DBFLAG_INTERESTING)) {
            prio = 3;
        } else if ((settings.alertMask & ALERT_HELICOPTER) && ac.category == CAT_ROTOR && !ac.onGround) {
            prio = 2;
        } else if ((settings.alertMask & ALERT_PROXIMITY) && settings.proxAlertNm > 0 &&
                   !ac.onGround && ac.distanceNm <= static_cast<float>(settings.proxAlertNm)) {
            prio = 1;
        }

        if (prio > bestPriority) {
            bestPriority = prio;
            bestAc = &ac;
            if (prio == 5) break;  // Highest priority found
        }
    }

    if (!bestAc) return;
    markCooldown(bestAc->hex, nowMs);

    if (bestPriority == 5) {
        // Emergency: urgent triple high beep
        static const ToneStep SEQ[] = {
            {1760, 120}, {0, 80}, {1760, 120}, {0, 80}, {1760, 180}
        };
        startSequence(SEQ, 5, nowMs);
    } else if (bestPriority == 4) {
        // Watchlist match: pleasant ascending 3-note chime
        static const ToneStep SEQ[] = {
            {880, 90}, {1175, 90}, {1568, 160}
        };
        startSequence(SEQ, 3, nowMs);
    } else if (bestPriority == 3) {
        // Military / Government: crisp double chirp
        static const ToneStep SEQ[] = {
            {1046, 80}, {0, 60}, {1318, 140}
        };
        startSequence(SEQ, 3, nowMs);
    } else if (bestPriority == 2) {
        // Helicopter: quick soft double blip
        static const ToneStep SEQ[] = {
            {660, 60}, {0, 50}, {660, 60}
        };
        startSequence(SEQ, 3, nowMs);
    } else {
        // Proximity: gentle 2-tone ping
        static const ToneStep SEQ[] = {
            {784, 80}, {1046, 120}
        };
        startSequence(SEQ, 2, nowMs);
    }
}

void update(uint32_t nowMs) {
    if (!s_playing) return;
    if (static_cast<int32_t>(nowMs - s_stepEndMs) < 0) return;

    ++s_queueIdx;
    if (s_queueIdx >= s_queueLen) {
        stop();
        return;
    }

    s_stepEndMs = nowMs + s_queue[s_queueIdx].durationMs;
    ledcWriteTone(AUDIO_PWM_CHANNEL, s_queue[s_queueIdx].freqHz);
}

void stop() {
    s_playing = false;
    s_queueIdx = 0;
    s_queueLen = 0;
    if (s_initOk) {
        ledcWriteTone(AUDIO_PWM_CHANNEL, 0);
    }
}

void playConfirmBeep() {
    static const ToneStep SEQ[] = {
        {1046, 65}, {1568, 100}
    };
    startSequence(SEQ, 2, millis());
}

} // namespace AudioAlerts
