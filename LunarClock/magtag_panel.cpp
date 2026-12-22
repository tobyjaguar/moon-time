// magtag_panel.cpp: see magtag_panel.h.
#include "magtag_panel.h"
#if defined(ARDUINO_MAGTAG29_ESP32S2)
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_ThinkInk.h>
#include <driver/gpio.h>
#include "lunar_screen.h"

namespace magtag {
namespace {

Adafruit_EPD* epd = nullptr;

// lunar_screen draws in RGB565 inks; Adafruit EPD wants its own colour numbers.
class InkAdapter : public Adafruit_GFX {
 public:
  InkAdapter() : Adafruit_GFX(screen::WIDTH, screen::HEIGHT) {}
  void drawPixel(int16_t x, int16_t y, uint16_t ink) override {
    epd->drawPixel(x, y, ink == screen::INK_WHITE ? EPD_WHITE : EPD_BLACK);
  }
};

// The first byte of the SSD1680 controller's User ID (register 0x2E). MagTags have shipped
// with three panels, and this tells them apart, the way Adafruit's CircuitPython does:
//   0xFF          IL0373 controller, which has no such register
//   0x00          SSD1680, ribbon "FPC-A005"
//   0x44 or 0xCA  SSD1680, ribbon "FPC-7519rev.b"
// The controller answers on the MOSI line, so it is read by hand rather than over SPI.
uint8_t readPanelId() {
  auto clockPulse = [] {
    digitalWrite(SCK, HIGH);
    delayMicroseconds(1);
    digitalWrite(SCK, LOW);
    delayMicroseconds(1);
  };
  pinMode(EPD_CS, OUTPUT);
  pinMode(EPD_DC, OUTPUT);
  pinMode(SCK, OUTPUT);
  pinMode(MOSI, OUTPUT);
  pinMode(EPD_RESET, OUTPUT);
  digitalWrite(SCK, LOW);
  digitalWrite(EPD_CS, HIGH);
  digitalWrite(EPD_RESET, LOW);  // a hardware reset wakes the panel from its deep sleep
  delay(10);
  digitalWrite(EPD_RESET, HIGH);
  delay(10);

  digitalWrite(EPD_DC, LOW);  // command
  digitalWrite(EPD_CS, LOW);
  for (int bit = 7; bit >= 0; --bit) {
    digitalWrite(MOSI, (0x2E >> bit) & 1);
    clockPulse();
  }
  pinMode(MOSI, INPUT_PULLUP);
  digitalWrite(EPD_DC, HIGH);  // data
  uint8_t id = 0;
  for (int bit = 0; bit < 8; ++bit) {
    id = (uint8_t)(id << 1 | digitalRead(MOSI));
    clockPulse();
  }
  digitalWrite(EPD_CS, HIGH);
  return id;
}

void startPanel() {
  const uint8_t id = readPanelId();
  Serial.printf("MagTag panel ID 0x%02X\n", id);
  if (id == 0xFF) {
    auto* p = new ThinkInk_290_Grayscale4_T5(EPD_DC, EPD_RESET, EPD_CS, -1, EPD_BUSY);
    p->begin(THINKINK_GRAYSCALE4);
    epd = p;
  } else if (id == 0x00) {
    auto* p = new ThinkInk_290_Grayscale4_EAAMFGN(EPD_DC, EPD_RESET, EPD_CS, -1, EPD_BUSY);
    p->begin(THINKINK_GRAYSCALE4);
    epd = p;
  } else {
    auto* p = new ThinkInk_290_Grayscale4_FPC7519(EPD_DC, EPD_RESET, EPD_CS, -1, EPD_BUSY);
    p->begin(THINKINK_GRAYSCALE4);
    // Adafruit EPD 4.6.14's defaults give a negative on this panel: its waveform drives
    // memory bits 0,0 black and 1,1 white. Its FeatherWingGray4 example flips them too.
    p->setColorBuffer(1, true);
    p->setBlackBuffer(0, true);
    epd = p;
  }
  epd->setRotation(0);  // landscape, buttons along the bottom
}

}  // namespace

void begin(bool coldStart) {
  // Set the level before releasing the hold from deep sleep, so the LEDs never flicker on.
  pinMode(NEOPIXEL_POWER, OUTPUT);
  digitalWrite(NEOPIXEL_POWER, !NEOPIXEL_POWER_ON);
  gpio_hold_dis((gpio_num_t)NEOPIXEL_POWER);
  if (coldStart) {
    // The LIS3DH accelerometer powers up off, but a reset doesn't stop it if an earlier
    // sketch, such as the factory demo, started it. CTRL_REG1 = 0 is power-down.
    Wire.begin();
    Wire.beginTransmission(0x19);
    Wire.write(0x20);
    Wire.write(0x00);
    Wire.endTransmission();
    Wire.end();
  }
}

void show(const std::function<void(Adafruit_GFX&)>& draw) {
  gpio_hold_dis((gpio_num_t)EPD_RESET);
  if (!epd) startPanel();
  epd->clearBuffer();
  InkAdapter canvas;
  draw(canvas);
  epd->display(true);  // true: then the panel's deep sleep
}

void holdPinsForSleep() {
  // Both are RTC pins, so the hold lasts through deep sleep.
  digitalWrite(NEOPIXEL_POWER, !NEOPIXEL_POWER_ON);
  gpio_hold_en((gpio_num_t)NEOPIXEL_POWER);
  pinMode(EPD_RESET, OUTPUT);
  digitalWrite(EPD_RESET, HIGH);
  gpio_hold_en((gpio_num_t)EPD_RESET);
}

}  // namespace magtag
#endif
