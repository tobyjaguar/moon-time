// EinkTest.ino — one-screen diagnostic for the 2.9" tri-color panel showing every other
// pixel column blank. Draws the pattern once at every boot (press RESET to redraw).
//
//   BLACK block | RED block | 1-px lines on EVEN x / on ODD x / horizontal ROWS
//
// Reading the result:
//   - Blocks solid                        -> the panel can drive every column
//   - Blocks show white stripes           -> those columns never turn dark (dead lines)
//   - Blocks show grey stripes            -> those columns are driven, but weakly
//   - One of EVEN / ODD is blank          -> tells which columns fail
//   - ROWS dotted instead of solid lines  -> confirms the alternate-column failure
//
// Same wiring and driver as LunarClock (GxEPD2, GxEPD2_290_C90c).
#include <SPI.h>
#include <GxEPD2_3C.h>

#define EPD_SCK   12
#define EPD_MOSI  11
#define EPD_CS    10
#define EPD_DC     9
#define EPD_RESET 46
#define EPD_BUSY   3

GxEPD2_3C<GxEPD2_290_C90c, GxEPD2_290_C90c::HEIGHT> display(
    GxEPD2_290_C90c(EPD_CS, EPD_DC, EPD_RESET, EPD_BUSY));

static void label(int16_t x, int16_t y, const char* s, uint16_t ink = GxEPD_BLACK) {
  display.setTextColor(ink);
  display.setCursor(x, y);
  display.print(s);
}

static void drawPattern() {
  display.fillScreen(GxEPD_WHITE);
  display.setTextSize(1);  // built-in 6x8 font; the cursor is the glyph's top-left

  label(4, 3, "BLACK");
  display.fillRect(4, 14, 88, 112, GxEPD_BLACK);

  label(102, 3, "RED", GxEPD_RED);
  display.fillRect(102, 14, 88, 112, GxEPD_RED);

  label(200, 3, "EVEN x");
  for (int x = 200; x < 292; x += 2) display.drawFastVLine(x, 14, 30, GxEPD_BLACK);
  label(200, 49, "ODD x");
  for (int x = 201; x < 292; x += 2) display.drawFastVLine(x, 60, 30, GxEPD_BLACK);
  label(200, 95, "ROWS");
  for (int y = 105; y < 126; y += 3) display.drawFastHLine(200, y, 92, GxEPD_BLACK);
}

void setup() {
  Serial.begin(115200);
  SPI.begin(EPD_SCK, -1, EPD_MOSI, -1);
  display.init(115200, true, 10, false, SPI, SPISettings(4000000, MSBFIRST, SPI_MODE0));
  display.setRotation(3);  // landscape, same orientation as LunarClock
  const uint32_t t0 = millis();
  display.setFullWindow();
  display.firstPage();
  do {
    drawPattern();
  } while (display.nextPage());
  display.hibernate();
  Serial.printf("test pattern drawn, refresh took %lu ms\n", (unsigned long)(millis() - t0));
}

void loop() {}
