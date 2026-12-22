// magtag_panel.h: the Adafruit MagTag's built-in 2.9" e-ink screen and power-saving pins.
// Compiled only when the board is "Adafruit MagTag 2.9\"".
#pragma once
#if defined(ARDUINO_MAGTAG29_ESP32S2)
#include <Adafruit_GFX.h>
#include <functional>

namespace magtag {

// Call first at every boot: NeoPixels and light sensor off, and on a `coldStart` (not a
// wake from deep sleep) the accelerometer too.
void begin(bool coldStart);

// Draw a page and run a full refresh, then put the panel to sleep. `draw` uses the
// lunar_screen inks; the panel has no red, so INK_RED comes out black.
void show(const std::function<void(Adafruit_GFX&)>& draw);

// Call just before deep sleep: keeps the NeoPixel power off and the panel's reset line high.
void holdPinsForSleep();

}  // namespace magtag
#endif
