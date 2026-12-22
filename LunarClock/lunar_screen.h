// lunar_screen.h — the day-calendar page for a 296x128 e-ink display, with or without red.
//
// Draws on any Adafruit_GFX target: an e-ink panel in LunarClock.ino, or an off-screen
// canvas in tests/preview_screen.cpp (which renders the layout to an image).
#pragma once
#include <Adafruit_GFX.h>
#include <time.h>
#include "lunar_calendar.h"

namespace screen {

// RGB565 values, the same as GxEPD2's GxEPD_WHITE / GxEPD_BLACK / GxEPD_RED
// (static_assert in the sketch).
enum Ink : uint16_t { INK_WHITE = 0xFFFF, INK_BLACK = 0x0000, INK_RED = 0xF800 };

constexpr int16_t WIDTH = 296, HEIGHT = 128;

// `phase` = Calendar::phaseFraction() now (0 dark, 0.5 full): the moon drawn on the page.
// `dayStart` (UTC) = Calendar::dayStartUnix(ld.dayNumber), the high noon that began the
// day. The footer shows the local dates of that noon and the next, so TZ must be set
// (setenv + tzset), and the astrological age at that moment.
// `batteryPct` 0..100 draws a small battery gauge in the footer (red at 15% or less);
// -1 draws none.
// `redInk` = the panel has red. New Moon day and Sabbaths are then printed in red; without
// it they are white on a black band.
void drawLunarDate(Adafruit_GFX& g, const lunar::LunarDate& ld, double phase, time_t dayStart,
                   int batteryPct = -1, bool redInk = true);

// Full-screen status message, e.g. when there is no time source.
void drawMessage(Adafruit_GFX& g, const char* title, const char* detail);

}  // namespace screen
