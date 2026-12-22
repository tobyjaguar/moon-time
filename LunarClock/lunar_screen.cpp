// lunar_screen.cpp — layout of the e-ink day calendar (see lunar_screen.h).
//
//  +------------------------------------------+
//  | 9th Month of 12                 .-""-.   |   left: the date, "12th day of the 9th month"
//  |                                /      \  |   right: phase disc, shadow in black
//  | 12th day                       \ moon /  |   New Moon day and Sabbaths in red (or on a band)
//  | Sabbath in 3 days               Year 2026|   right: the year and the astrological age
//  | Dec 4 - Dec 5               Age of Pisces|   footer: the civil dates the day spans
//  +------------------------------------------+
//
// The page is redrawn once per day, at high noon, so everything is stated in whole days.
#include "lunar_screen.h"
#include <math.h>
#include <stdio.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSansBold24pt7b.h>

namespace screen {
namespace {

constexpr double PI_D = 3.14159265358979323846;
constexpr int16_t LEFT = 6;
constexpr int16_t MOON_CX = 248, MOON_CY = 47, MOON_R = 44;
constexpr int16_t RIGHT = 293;  // right edge of the year and age lines
// Baselines of the left-column rows, the footer, and the year line above it
constexpr int16_t Y_HEADER = 24, Y_DAY = 76, Y_NEXT = 100, Y_FOOTER = 123, Y_YEAR = 106;

// The band behind a holy day: from the page's left edge to just short of the moon
constexpr int16_t Y_BAND = 35, BAND_H = 48, BAND_W = 194;

// `heavy` draws the string twice, one pixel apart, to thicken every vertical stroke:
// thin strokes look faint on e-ink.
void text(Adafruit_GFX& g, const GFXfont* font, uint16_t ink, int16_t x, int16_t y, const char* s,
          bool heavy = false) {
  g.setFont(font);
  g.setTextColor(ink);
  if (heavy) {
    g.setCursor(x, y);
    g.print(s);
  }
  g.setCursor(x + (heavy ? 1 : 0), y);
  g.print(s);
}

void textRight(Adafruit_GFX& g, const GFXfont* font, uint16_t ink, int16_t right, int16_t y,
               const char* s) {
  int16_t x1, y1;
  uint16_t w, h;
  g.setFont(font);
  g.getTextBounds(s, 0, y, &x1, &y1, &w, &h);
  text(g, font, ink, (int16_t)(right - x1 - (int16_t)w), y, s);
}

const char* ordinalSuffix(unsigned n) {
  if (n % 100 >= 11 && n % 100 <= 13) return "th";
  switch (n % 10) {
    case 1: return "st";
    case 2: return "nd";
    case 3: return "rd";
    default: return "th";
  }
}

// What the next page will bring, in whole days.
void describeNext(char* buf, size_t n, const lunar::LunarDate& ld) {
  using lunar::DayKind;
  const bool lastDay = ld.day == ld.daysInMonth;
  if (lastDay) snprintf(buf, n, "New Moon tomorrow");
  else if (ld.kind == DayKind::NewMoon) snprintf(buf, n, "Sabbath in 7 days");
  else if (ld.kind == DayKind::Sabbath && ld.week == 4) snprintf(buf, n, "free day tomorrow");
  else if (ld.kind == DayKind::Sabbath) snprintf(buf, n, "end of week %u", ld.week);
  else if (ld.weekday == 6) snprintf(buf, n, "Sabbath tomorrow");
  else snprintf(buf, n, "Sabbath in %u days", 7 - ld.weekday);
}

// f = fraction of the moon's cycle (0 dark, 0.5 full). The unlit part is filled black and
// the lit part is left as white paper. Waxing is lit on the right (northern-hemisphere view).
void drawMoon(Adafruit_GFX& g, double f) {
  const double c = cos(2.0 * PI_D * f);
  for (int dy = -MOON_R; dy <= MOON_R; ++dy) {
    const double w = sqrt((double)(MOON_R * MOON_R - dy * dy));
    int s0, s1;  // shadowed span of this row, relative to the centre
    if (f < 0.5) { s0 = (int)lround(-w);    s1 = (int)lround(w * c); }
    else         { s0 = (int)lround(-w * c); s1 = (int)lround(w); }
    if (s1 > s0) g.drawFastHLine(MOON_CX + s0, MOON_CY + dy, s1 - s0 + 1, INK_BLACK);
  }
  g.drawCircle(MOON_CX, MOON_CY, MOON_R, INK_BLACK);  // 2 px outline
  g.drawCircle(MOON_CX, MOON_CY, MOON_R - 1, INK_BLACK);
}

// Battery gauge between the footer's dates and the age: an outline with a fill for the
// charge, all in red at 15% or less.
void drawBattery(Adafruit_GFX& g, int pct) {
  constexpr int16_t X = 142, Y = 112, W = 20, H = 10;
  const uint16_t ink = pct <= 15 ? INK_RED : INK_BLACK;
  g.drawRect(X, Y, W, H, ink);
  g.drawRect(X + 1, Y + 1, W - 2, H - 2, ink);  // 2 px outline, like the moon
  g.fillRect(X + W, Y + 3, 2, H - 6, ink);       // the terminal
  int fill = (W - 6) * pct / 100;
  if (pct > 0 && fill < 1) fill = 1;
  if (fill > 0) g.fillRect(X + 3, Y + 3, fill, H - 6, ink);
}

// "Dec 4 - Dec 5": the local dates of the high noon that began the day and of the next.
void describeSpan(char* buf, size_t n, time_t dayStart) {
  struct tm a, b;
  const time_t next = dayStart + 86400;
  localtime_r(&dayStart, &a);
  localtime_r(&next, &b);
  char ma[8], mb[8];
  strftime(ma, sizeof ma, "%b", &a);
  strftime(mb, sizeof mb, "%b", &b);
  snprintf(buf, n, "%s %d - %s %d", ma, a.tm_mday, mb, b.tm_mday);
}

}  // namespace

void drawLunarDate(Adafruit_GFX& g, const lunar::LunarDate& ld, double phase, time_t dayStart,
                   int batteryPct, bool redInk) {
  using lunar::DayKind;
  char buf[40];

  g.fillScreen(INK_WHITE);
  g.setTextWrap(false);
  g.setTextSize(1);

  // "9th Month of 12"
  snprintf(buf, sizeof buf, "%u%s Month", ld.month, ordinalSuffix(ld.month));
  text(g, &FreeSansBold12pt7b, INK_BLACK, LEFT, Y_HEADER, buf);
  snprintf(buf, sizeof buf, "of %u", ld.monthsInYear);
  text(g, &FreeSansBold9pt7b, INK_BLACK, g.getCursorX() + 6, Y_HEADER, buf);

  // The day: "12th day" or "30 Free day", or "1 New Moon" / "15 Sabbath" in
  // red, or without red ink in white on a black band
  const bool holy = ld.kind == DayKind::NewMoon || ld.kind == DayKind::Sabbath;
  const bool band = holy && !redInk;
  const uint16_t ink = band ? INK_WHITE : holy ? INK_RED : INK_BLACK;
  if (band) g.fillRect(0, Y_BAND, BAND_W, BAND_H, INK_BLACK);
  snprintf(buf, sizeof buf, "%u", ld.day);
  text(g, &FreeSansBold24pt7b, ink, LEFT, Y_DAY, buf, true);
  if (ld.kind == DayKind::NewMoon) snprintf(buf, sizeof buf, "New Moon");
  else if (ld.kind == DayKind::Sabbath) snprintf(buf, sizeof buf, "Sabbath");
  else if (ld.kind == DayKind::FreeDay) snprintf(buf, sizeof buf, "Free day");
  else snprintf(buf, sizeof buf, "%s day", ordinalSuffix(ld.day));
  const bool word = ld.kind != DayKind::Work;  // a word, not an ordinal suffix: leave a gap
  text(g, &FreeSansBold12pt7b, ink, g.getCursorX() + (word ? 8 : 2), Y_DAY, buf);

  describeNext(buf, sizeof buf, ld);
  text(g, &FreeSansBold9pt7b, INK_BLACK, LEFT, Y_NEXT, buf);

  describeSpan(buf, sizeof buf, dayStart);
  text(g, &FreeSansBold9pt7b, INK_BLACK, LEFT, Y_FOOTER, buf);
  if (batteryPct >= 0) drawBattery(g, batteryPct > 100 ? 100 : batteryPct);

  drawMoon(g, phase);
  snprintf(buf, sizeof buf, "Year %ld", (long)ld.year);
  textRight(g, &FreeSansBold9pt7b, INK_BLACK, RIGHT, Y_YEAR, buf);
  snprintf(buf, sizeof buf, "Age of %s", lunar::astrologicalAge(lunar::jdFromUnix((int64_t)dayStart)));
  textRight(g, &FreeSansBold9pt7b, INK_BLACK, RIGHT, Y_FOOTER, buf);
}

void drawMessage(Adafruit_GFX& g, const char* title, const char* detail) {
  g.fillScreen(INK_WHITE);
  g.setTextWrap(false);
  g.setTextSize(1);
  text(g, &FreeSansBold12pt7b, INK_RED, LEFT, 52, title);
  text(g, &FreeSansBold9pt7b, INK_BLACK, LEFT, 84, detail);
}

}  // namespace screen
