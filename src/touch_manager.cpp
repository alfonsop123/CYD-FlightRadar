#include "touch_manager.h"

#include <SPI.h>
#include <XPT2046_Touchscreen.h>

namespace {

SPIClass touchSPI(VSPI);
XPT2046_Touchscreen touch(XPT2046_CS, XPT2046_IRQ);

bool     s_wasTouched = false;
uint32_t s_lastTapMs  = 0;
constexpr uint32_t TAP_COOLDOWN_MS = 220;

} // namespace

namespace TouchManager {

void begin(uint8_t rotation) {
    touchSPI.begin(XPT2046_CLK, XPT2046_MISO, XPT2046_MOSI, XPT2046_CS);
    touch.begin(touchSPI);
    touch.setRotation(rotation);
}

void setRotation(uint8_t rotation) {
    touch.setRotation(rotation);
}

bool pollTap(int16_t& screenX, int16_t& screenY) {
    bool pressed = touch.tirqTouched() && touch.touched();
    if (!pressed) {
        s_wasTouched = false;
        return false;
    }

    TS_Point p = touch.getPoint();
    if (p.z < TS_MIN_PRESSURE) {
        s_wasTouched = false;
        return false;
    }

    uint32_t nowMs = millis();
    if (s_wasTouched || (nowMs - s_lastTapMs) < TAP_COOLDOWN_MS) {
        return false;
    }

    s_wasTouched = true;
    s_lastTapMs  = nowMs;

    int32_t mappedX = map(p.x, TS_MINX, TS_MAXX, 0, SCREEN_W - 1);
    int32_t mappedY = map(p.y, TS_MINY, TS_MAXY, 0, SCREEN_H - 1);
    screenX = static_cast<int16_t>(constrain(mappedX, 0, SCREEN_W - 1));
    screenY = static_cast<int16_t>(constrain(mappedY, 0, SCREEN_H - 1));

    return true;
}

} // namespace TouchManager
