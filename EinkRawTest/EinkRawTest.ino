// EinkRawTest.ino — is the striping in the panel, or in the code/driver?
//
// Talks to the SSD1680 with raw SPI commands: no Adafruit_EPD, no GxEPD2 (Adafruit GFX is
// used only to draw into an off-screen bitmap). It shows the same pattern twice:
//
//   Frame A  normal scan            RAM row n drives gate line n
//   Frame B  gate pairs swapped     RAM row n drives gate line n^1  (GD bit of command 0x01)
//
// Frame B sends the same pattern as frame A (only the title differs). What changes is the
// routing inside the controller between image rows and physical gate lines.
//
//   - If the same picture elements are missing in A and B (the "ODD x" patch shows in
//     both), the fault follows the DATA: code, driver or SPI.
//   - If they trade places (A shows "ODD x", B shows "EVEN x"), the fault stays with the
//     PHYSICAL LINES: half of the panel's gate lines do not work, whatever is sent to them.
//
// Frame A is held for 40 s, then frame B stays on the panel.
#include <SPI.h>
#include <Adafruit_GFX.h>

#define EPD_SCK   12
#define EPD_MOSI  11
#define EPD_CS    10
#define EPD_DC     9
#define EPD_RESET 46
#define EPD_BUSY   3

static const int16_t NATIVE_W = 128, NATIVE_H = 296;  // source lines x gate lines
static GFXcanvas1 black(NATIVE_W, NATIVE_H), red(NATIVE_W, NATIVE_H);  // bit 1 = ink
static const SPISettings spiCfg(2000000, MSBFIRST, SPI_MODE0);  // slow on purpose

static void cmd(uint8_t c) {
  SPI.beginTransaction(spiCfg);
  digitalWrite(EPD_DC, LOW);
  digitalWrite(EPD_CS, LOW);
  SPI.transfer(c);
  digitalWrite(EPD_CS, HIGH);
  digitalWrite(EPD_DC, HIGH);
  SPI.endTransaction();
}
static void data(uint8_t d) {
  SPI.beginTransaction(spiCfg);
  digitalWrite(EPD_CS, LOW);
  SPI.transfer(d);
  digitalWrite(EPD_CS, HIGH);
  SPI.endTransaction();
}
static uint32_t waitBusy(uint32_t timeoutMs) {
  const uint32_t t0 = millis();
  delay(2);
  while (digitalRead(EPD_BUSY) && millis() - t0 < timeoutMs) delay(5);
  return millis() - t0;
}

static void drawPattern(const char* title) {
  for (GFXcanvas1* c : {&black, &red}) {
    c->setRotation(3);  // landscape 296x128, same mapping as GxEPD2 / LunarClock
    c->fillScreen(0);
    c->setTextSize(1);
    c->setTextColor(1);
  }
  black.setTextSize(2);
  black.setCursor(4, 2);
  black.print(title);
  black.setTextSize(1);

  black.fillRect(4, 30, 60, 96, 1);
  red.fillRect(72, 30, 60, 96, 1);

  // 1-px lines on even and on odd screen columns
  black.setCursor(140, 22);  black.print("EVEN x");
  for (int x = 140; x < 292; x += 2) black.drawFastVLine(x, 32, 26, 1);
  black.setCursor(140, 62);  black.print("ODD x");
  for (int x = 141; x < 292; x += 2) black.drawFastVLine(x, 72, 26, 1);
  // Staircase: one step per pixel column. Shows whether every image column lands in
  // the right place, or whether columns are doubled / dropped / reordered.
  for (int i = 0; i < 24; ++i) black.drawFastVLine(140 + i, 126 - i, i + 1, 1);
  for (int i = 0; i < 24; ++i) red.drawFastVLine(170 + i, 126 - i, i + 1, 1);
  for (int y = 104; y < 126; y += 3) black.drawFastHLine(200, y, 92, 1);
}

// One full refresh. swapGatePairs sets GD in Driver Output Control (0x01).
static void show(bool swapGatePairs) {
  digitalWrite(EPD_RESET, LOW);  delay(10);
  digitalWrite(EPD_RESET, HIGH); delay(10);
  waitBusy(1000);
  cmd(0x12);                       // software reset
  Serial.printf("  sw reset busy %lu ms\n", (unsigned long)waitBusy(1000));
  cmd(0x01); data(0x27); data(0x01); data(swapGatePairs ? 0x04 : 0x00);  // 296 gates; GD
  cmd(0x11); data(0x03);           // data entry: x+, y+
  cmd(0x3C); data(0x05);           // border
  cmd(0x18); data(0x80);           // internal temperature sensor
  cmd(0x21); data(0x00); data(0x80);
  cmd(0x44); data(0x00); data(NATIVE_W / 8 - 1);
  cmd(0x45); data(0x00); data(0x00); data((NATIVE_H - 1) & 0xFF); data((NATIVE_H - 1) >> 8);

  const uint8_t* planes[2] = {black.getBuffer(), red.getBuffer()};
  for (int p = 0; p < 2; ++p) {
    cmd(0x4E); data(0x00);
    cmd(0x4F); data(0x00); data(0x00);
    cmd(p == 0 ? 0x24 : 0x26);     // black RAM: 0 = black.  red RAM: 1 = red.
    for (int i = 0; i < NATIVE_W / 8 * NATIVE_H; ++i) data(p == 0 ? (uint8_t)~planes[p][i] : planes[p][i]);
  }
  cmd(0x22); data(0xF7);           // load temperature + waveform from OTP, refresh, power off
  cmd(0x20);
  Serial.printf("  refresh busy %lu ms\n", (unsigned long)waitBusy(40000));
  cmd(0x10); data(0x01);           // deep sleep
}

void setup() {
  Serial.begin(115200);
  pinMode(EPD_CS, OUTPUT);    digitalWrite(EPD_CS, HIGH);
  pinMode(EPD_DC, OUTPUT);    digitalWrite(EPD_DC, HIGH);
  pinMode(EPD_RESET, OUTPUT); digitalWrite(EPD_RESET, HIGH);
  pinMode(EPD_BUSY, INPUT);
  SPI.begin(EPD_SCK, -1, EPD_MOSI, -1);
  delay(1500);  // let the USB serial port come up

  Serial.println("frame A: normal scan");
  drawPattern("A normal");
  show(false);
  Serial.println("holding frame A for 40 s");
  delay(40000);
  Serial.println("frame B: gate pairs swapped");
  drawPattern("B swapped");
  show(true);
  Serial.println("done: frame B stays on the panel");
}

void loop() {}
