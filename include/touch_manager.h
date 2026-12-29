#pragma once

#include <Arduino.h>
#include "config.h"

namespace TouchManager {

// Initializes the XPT2046 touchscreen on the CYD's dedicated VSPI bus.
void begin(uint8_t rotation);

// Updates touchscreen rotation to match TFT display rotation (1 or 3).
void setRotation(uint8_t rotation);

// Returns true exactly once per debounced finger tap, populating screen coords (0..319, 0..239).
bool pollTap(int16_t& screenX, int16_t& screenY);

} // namespace TouchManager
