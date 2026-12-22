// Renders the e-ink calendar page (lunar_screen.cpp) for several sample moments into one
// image, so the layout can be checked without a ~15 s tri-color refresh per try.
//
// Build (GFX = the Adafruit GFX library folder):
//   GFX=~/Documents/Arduino/libraries/Adafruit_GFX_Library
//   g++ -std=c++17 -O2 -DARDUINO=100 -Ihost_shim -I"$GFX" -I.. preview_screen.cpp \
//       ../lunar_screen.cpp ../lunar_calendar.cpp "$GFX/Adafruit_GFX.cpp" -o preview_screen
//   ./preview_screen preview.bmp && sips -s format png preview.bmp --out preview.png
// Add "mono" after the file name for the page on a panel without red (the MagTag).
//
// Exits non-zero if anything was drawn outside the 296x128 panel.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>
#include "lunar_calendar.h"
#include "lunar_screen.h"

using namespace lunar;

class PreviewGFX : public Adafruit_GFX {
 public:
  PreviewGFX() : Adafruit_GFX(screen::WIDTH, screen::HEIGHT), px(screen::WIDTH * screen::HEIGHT) {}
  void drawPixel(int16_t x, int16_t y, uint16_t ink) override {
    if (x < 0 || y < 0 || x >= screen::WIDTH || y >= screen::HEIGHT) { ++outOfBounds; return; }
    px[y * screen::WIDTH + x] = ink;
  }
  std::vector<uint16_t> px;
  long outOfBounds = 0;
};

// Stack the panels vertically, scaled up, with a grey gap; write a 24-bit BMP.
static bool writeBMP(const char* path, const std::vector<PreviewGFX*>& panels, int scale) {
  const int gap = 6, w = screen::WIDTH * scale;
  const int h = (int)panels.size() * (screen::HEIGHT * scale + gap) - gap;
  const int rowBytes = (w * 3 + 3) & ~3;
  std::vector<uint8_t> img((size_t)rowBytes * h, 0x80);  // grey gaps
  for (size_t p = 0; p < panels.size(); ++p)
    for (int y = 0; y < screen::HEIGHT * scale; ++y)
      for (int x = 0; x < w; ++x) {
        const uint16_t ink = panels[p]->px[(y / scale) * screen::WIDTH + x / scale];
        const int iy = (int)p * (screen::HEIGHT * scale + gap) + y;
        uint8_t* o = &img[(size_t)(h - 1 - iy) * rowBytes + x * 3];  // BMP rows are bottom-up
        // BGR: white paper, black ink, the panel's red
        if (ink == screen::INK_BLACK) { o[0] = o[1] = o[2] = 0x10; }
        else if (ink == screen::INK_RED) { o[0] = 0x20; o[1] = 0x20; o[2] = 0xC8; }
        else { o[0] = 0xE8; o[1] = 0xEE; o[2] = 0xF0; }
      }
  FILE* f = fopen(path, "wb");
  if (!f) return false;
  const uint32_t dataSize = (uint32_t)img.size(), fileSize = 54 + dataSize;
  uint8_t hdr[54] = {'B', 'M'};
  auto put32 = [&](int at, uint32_t v) { for (int i = 0; i < 4; ++i) hdr[at + i] = (uint8_t)(v >> (8 * i)); };
  put32(2, fileSize); put32(10, 54); put32(14, 40); put32(18, (uint32_t)w); put32(22, (uint32_t)h);
  hdr[26] = 1; hdr[28] = 24; put32(34, dataSize);
  fwrite(hdr, 1, 54, f);
  fwrite(img.data(), 1, img.size(), f);
  fclose(f);
  return true;
}

int main(int argc, char** argv) {
  const char* out = argc > 1 ? argv[1] : "preview.bmp";
  const bool mono = argc > 2 && !strcmp(argv[2], "mono");
  setenv("TZ", "MST7MDT,M3.2.0,M11.1.0", 1);  // Denver, the default longitude
  tzset();

  Calendar cal;  // the sketch's configuration (LunarClock.ino makeConfig) at its default longitude

  // The day numbered `day` of `month` in lunar year `year`.
  auto find = [&](int year, int month, int day) {
    const int32_t k = cal.yearStartMonth(year) + month - 1;
    return cal.fullMoonDay(k) + day - 1;
  };
  // Today (2026-12-05 at 11:00 MST, before high noon); then, in the same month, its New
  // Moon day, the Sabbath that spans Nov 30 - Dec 1, a mid-month Sabbath, the fourth Sabbath
  // of a 30-day month and its Day 30; and a widest-text case (13th month, 23rd day).
  const int64_t now = daysFromCivil(2026, 12, 5) * 86400 + 18 * 3600;
  const int32_t today = cal.dayOf(jdFromUnix(now));
  // Each page with its battery gauge (-1 = none, as on USB power): the widest footer
  // (Nov 30 - Dec 1) at 80%, and a low battery at 10%.
  const std::vector<std::pair<int32_t, int>> days = {
      {today, -1},             {find(2026, 9, 1), -1},  {find(2026, 9, 8), 80},
      {find(2026, 9, 15), -1}, {find(2026, 9, 29), -1}, {find(2026, 9, 30), 10},
      {find(2027, 13, 23), -1}};

  std::vector<PreviewGFX*> panels;
  long oob = 0;
  for (const auto& [day, pct] : days) {
    // Each page is drawn just after the high noon that begins its day, as on the device.
    const int64_t start = cal.dayStartUnix(day);
    const LunarDate ld = cal.fromDay(day);
    auto* g = new PreviewGFX();
    screen::drawLunarDate(*g, ld, cal.phaseFraction(jdFromUnix(start + 30)), (time_t)start, pct,
                          !mono);
    char when[32]; struct tm lt; const time_t ts = (time_t)start;
    localtime_r(&ts, &lt); strftime(when, sizeof when, "%Y-%m-%d %H:%M %Z", &lt);
    printf("%s  year %d month %u/%u day %u/%u  (%ld px off-panel)\n", when, ld.year, ld.month,
           ld.monthsInYear, ld.day, ld.daysInMonth, g->outOfBounds);
    oob += g->outOfBounds;
    panels.push_back(g);
  }
  for (auto [title, detail] : {std::pair<const char*, const char*>{"No time source", "WiFi or NTP failed. Retrying."},
                               {"Battery empty", "Charge it, then reconnect it."}}) {
    auto* msg = new PreviewGFX();
    screen::drawMessage(*msg, title, detail);
    printf("message screen \"%s\"  (%ld px off-panel)\n", title, msg->outOfBounds);
    oob += msg->outOfBounds;
    panels.push_back(msg);
  }

  if (mono)  // red ink comes out black, as in magtag_panel.cpp
    for (auto* p : panels)
      for (auto& ink : p->px)
        if (ink == screen::INK_RED) ink = screen::INK_BLACK;

  if (!writeBMP(out, panels, 3)) { perror(out); return 1; }
  printf("wrote %s\n", out);
  return oob ? 1 : 0;
}
