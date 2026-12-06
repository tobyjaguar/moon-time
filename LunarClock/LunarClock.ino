// LunarClock.ino — ESP32-S3 "True New Moon" day calendar on a 2.9" tri-color e-ink display
//
// Calendar (lunar_calendar.h): the full moon is the True New Moon and begins each month;
// Day 1 is set apart, Days 2-29 are four weeks with Sabbaths on 8, 15, 22 and 29, and a
// 30-day month ends with Day 30, a free day. Month 1 is the first True New Moon on or after
// the March equinox. Each day begins at high noon (local apparent solar noon) at LONGITUDE_DEG.
//
// Hardware: ESP32-S3-DevKitC-1 + Adafruit 2.9" 296x128 red/black/white eInk breakout
//           (SSD1680 panel, June 2025 revision), wired straight to SPI (pins below).
//           Optional DS3231 RTC on I2C for offline timekeeping.
// Libraries: GxEPD2 (driver GxEPD2_290_C90c), Adafruit GFX; RTClib (Adafruit) if
//            USE_DS3231 = 1.
//
// Time: UTC from NTP (and/or DS3231). The day rolls over at high noon, computed from
// LONGITUDE_DEG; LOCAL_TZ is used only for the civil dates in the footer.
//
// Refresh: this is a day calendar, not a clock. The page turns once per day, at high noon
// (between about 11:44 and 12:14 local mean time through the year, plus an hour in
// daylight saving time), and once at boot. A tri-color refresh takes ~15 s and
// flashes the panel, so it should not run more often than it must. The image stays on the
// panel without power, so the board can also be powered up just once a day to turn the page.
//
// Power: on USB (BATTERY_POWER 0) the board stays awake and waits for each high noon. On a
// battery (BATTERY_POWER 1) it deep-sleeps between page turns: it wakes at high noon, syncs
// the time, draws the page and sleeps again, awake about 40 s a day. In deep sleep the USB
// port disappears; to upload, press RST (the board then stays awake UPLOAD_WINDOW_MS), or
// hold BOOT and press RST for the ROM download mode.

#include <Arduino.h>
#include <SPI.h>
#include <WiFi.h>
#include <time.h>
#include <sys/time.h>
#include <esp_sntp.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <functional>
#include <GxEPD2_3C.h>
#include "lunar_calendar.h"
#include "lunar_screen.h"

// ---------------- configuration ----------------
// Your WiFi network (WIFI_SSID, WIFI_PASS) and location (LONGITUDE_DEG, LOCAL_TZ) live in
// secrets.h, which git ignores. Copy secrets.example.h to start.
#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Copy secrets.example.h to secrets.h (in the LunarClock folder) and fill in your WiFi network and location"
#endif
static const uint32_t RESYNC_MS = 24UL * 3600UL * 1000UL;  // NTP resync interval (USB power)
#define USE_DS3231 0
// 1 = running from a battery: deep-sleep between page turns (see "Power" above)
#define BATTERY_POWER 1
static const uint32_t UPLOAD_WINDOW_MS = 60000;  // battery: stay awake after a reset or power-on
static const uint32_t NO_TIME_RETRY_S = 600;     // battery: no time source, try again in 10 min
static const uint32_t BROWNOUT_SLEEP_S = 6 * 3600;  // battery: after a brownout, rest 6 hours
// Battery gauge (BATTERY_POWER 1 only). Wire two equal resistors (100k each) as a divider:
// 5V pin (battery +) -> 100k -> BATTERY_SENSE_PIN -> 100k -> GND. Then set the pin to 7
// (GPIO 7, an ADC1 pin on the same header as 5V). -1 = no divider, no gauge.
#define BATTERY_SENSE_PIN -1
static const float BATTERY_DIVIDER = 2.0f;   // (R_top + R_bottom) / R_bottom
static const float BATTERY_EMPTY_V = 3.45f;  // LiPo at rest: stop and show "Battery empty"
// ------------------------------------------------

// E-ink wiring, ESP32-S3-DevKitC-1 GPIOs (same as the Crypto_Ticker / eInk_Art-Weather sketches)
#define EPD_SCK   12
#define EPD_MOSI  11
#define EPD_CS    10  // ECS on the display (not SRCS / MEMCS)
#define EPD_DC     9
#define EPD_RESET 46
#define EPD_BUSY   3

// GxEPD2's driver for the 2.9" SSD1680 tri-color panel (GDEM029C90). The page buffer is
// the full screen, so each refresh draws in one pass.
GxEPD2_3C<GxEPD2_290_C90c, GxEPD2_290_C90c::HEIGHT> display(
    GxEPD2_290_C90c(EPD_CS, EPD_DC, EPD_RESET, EPD_BUSY));
static_assert(screen::INK_WHITE == GxEPD_WHITE && screen::INK_BLACK == GxEPD_BLACK &&
                  screen::INK_RED == GxEPD_RED,
              "lunar_screen ink values must match GxEPD2 colors");

#if USE_DS3231
#include <Wire.h>
#include <RTClib.h>
#define RTC_SDA 4  // not the S3's default I2C pins: GPIO 9 (default SCL) is EPD_DC
#define RTC_SCL 5
RTC_DS3231 rtc;
bool rtcOk = false;
#endif

// To start the year at the True New Moon nearest the equinox instead (it can then fall up to
// two weeks before it), set c.yearStart = lunar::YearStart::NearestEquinox.
static lunar::Config makeConfig() {
  lunar::Config c;
  c.longitudeDeg = LONGITUDE_DEG;
  c.yearStart = lunar::YearStart::FirstOnOrAfterEquinox;
  return c;
}
lunar::Calendar cal(makeConfig());

static bool clockValid() { return time(nullptr) > 1700000000; }  // after Nov 2023

// Kept in RTC memory, which survives deep sleep and is cleared at power-on or reset. The
// system clock also keeps running through deep sleep, on the chip's RTC timer.
RTC_DATA_ATTR static int32_t shownDay = INT32_MIN;  // day number currently on the panel
RTC_DATA_ATTR static bool showingNoTime = false;
RTC_DATA_ATTR static int64_t lastSyncUnix = 0;      // last successful NTP sync
RTC_DATA_ATTR static bool showingEmpty = false;     // "Battery empty" is on the panel
static int batteryPct = -1;  // battery charge for the page's gauge, -1 = no gauge

#if USE_DS3231
static void setSystemTime(time_t t) {
  struct timeval tv = {t, 0};
  settimeofday(&tv, nullptr);
}
#endif

// Set by the SNTP client when a server reply actually sets the clock. clockValid() alone
// can't tell a fresh sync from a clock that was already valid before this resync.
static volatile bool ntpSynced = false;
static void onNtpSync(struct timeval*) { ntpSynced = true; }

static void syncTime() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) delay(250);
  bool ntpOk = false;
  if (WiFi.status() == WL_CONNECTED) {
    ntpSynced = false;
    sntp_set_time_sync_notification_cb(onNtpSync);
    configTzTime(LOCAL_TZ, "pool.ntp.org", "time.nist.gov");
    t0 = millis();
    while (!ntpSynced && millis() - t0 < 10000) delay(200);
    ntpOk = ntpSynced;
    if (ntpOk) lastSyncUnix = (int64_t)time(nullptr);
  }
  Serial.printf("time sync: wifi %s, ntp %s\n",
                WiFi.status() == WL_CONNECTED ? "ok" : "FAILED", ntpOk ? "ok" : "FAILED");
#if USE_DS3231
  if (rtcOk) {
    if (ntpOk) rtc.adjust(DateTime((uint32_t)time(nullptr)));
    else if (!clockValid() && !rtc.lostPower()) setSystemTime((time_t)rtc.now().unixtime());
  }
#endif
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

// Draw a page and run a full refresh (~16 s), then hibernate the panel. GxEPD2 wakes it
// with a hardware reset before the next refresh.
static void showPage(const std::function<void()>& draw) {
  const uint32_t t0 = millis();
  display.setFullWindow();
  display.firstPage();
  do {
    draw();
  } while (display.nextPage());
  display.hibernate();
  Serial.printf("e-ink refresh took %lu ms\n", (unsigned long)(millis() - t0));
}

static void showLunarDate(int32_t day, time_t now) {
  const lunar::LunarDate ld = cal.fromDay(day);
  const double phase = cal.phaseFraction(lunar::jdFromUnix((int64_t)now));
  const time_t dayStart = (time_t)cal.dayStartUnix(day);
  Serial.printf("day %ld: year %ld, day %u/%u of month %u/%u, week %u weekday %u\n", (long)day,
                (long)ld.year, ld.day, ld.daysInMonth, ld.month, ld.monthsInYear, ld.week,
                ld.weekday);
  showPage([&] { screen::drawLunarDate(display, ld, phase, dayStart, batteryPct); });
}

// Make sure the panel shows today's page, or the "no time" page once if the clock is not
// set. Returns the day number shown, or INT32_MIN without a valid time.
static int32_t updatePage() {
  if (!clockValid()) {
    if (!showingNoTime) {  // draw once; e-ink keeps the image without power
      showPage([] { screen::drawMessage(display, "No time source", "WiFi or NTP failed. Retrying."); });
      showingNoTime = true;
    }
    return INT32_MIN;
  }
  showingNoTime = false;
  const time_t now = time(nullptr);
  const int32_t day = cal.dayOf(lunar::jdFromUnix((int64_t)now));
  if (day != shownDay) {
    showLunarDate(day, now);
    shownDay = day;
  }
  return day;
}

#if BATTERY_POWER
// Battery voltage through the divider, or NAN without one. Read before WiFi starts, so it is
// the cell's resting voltage.
static float batteryVolts() {
#if BATTERY_SENSE_PIN >= 0
  uint32_t mv = 0;
  for (int i = 0; i < 16; ++i) mv += analogReadMilliVolts(BATTERY_SENSE_PIN);
  return (float)mv / 16.0f * BATTERY_DIVIDER / 1000.0f;
#else
  return NAN;
#endif
}

// Approximate charge of a 1-cell LiPo from its resting voltage. 0% here (3.45 V) leaves a
// small reserve above the cell's protection cutoff.
static int lipoPercent(float v) {
  static const float V[] = {3.45f, 3.50f, 3.60f, 3.65f, 3.70f, 3.75f, 3.80f, 3.90f, 4.00f, 4.10f, 4.20f};
  static const int   P[] = {0,     2,     8,     15,    24,    36,    46,    62,    77,    90,    100};
  if (v <= V[0]) return 0;
  for (int i = 1; i < 11; ++i)
    if (v < V[i]) return P[i - 1] + (int)((v - V[i - 1]) / (V[i] - V[i - 1]) * (P[i] - P[i - 1]));
  return 100;
}

static void deepSleepFor(int64_t seconds) {  // does not return
  if (seconds < 1) seconds = 1;
  Serial.printf("deep sleep for %lld s\n", (long long)seconds);
  Serial.flush();
  esp_sleep_enable_timer_wakeup((uint64_t)seconds * 1000000ULL);
  esp_deep_sleep_start();
}

// One battery wake: sync, turn the page if the day has changed, and sleep until the next
// high noon. Deep sleep is timed by the chip's internal RC clock, which can be off by
// seconds to minutes a day (one report: 2%). So a long sleep aims early, by 4% plus 5
// minutes: that wake syncs the time over WiFi and sleeps the last stretch, so the page
// turns within about a minute of high noon. Any wake that finds the day unchanged simply
// sleeps again.
static void batteryWake() {  // does not return: ends in deep sleep
  if (esp_reset_reason() == ESP_RST_BROWNOUT) {  // the battery sagged: don't retry at once
    Serial.println("brownout reset: battery low");
    deepSleepFor(BROWNOUT_SLEEP_S);
  }
  // Battery gauge. Below BATTERY_EMPTY_V, show "Battery empty" once and check again every
  // 6 hours (no WiFi, no refresh); it must climb 0.1 V above that to resume.
  const float volts = batteryVolts();
  if (!isnan(volts)) {
    Serial.printf("battery %.2f V\n", volts);
    if (volts < BATTERY_EMPTY_V + (showingEmpty ? 0.1f : 0.0f)) {
      if (!showingEmpty) {
        showPage([] { screen::drawMessage(display, "Battery empty", "Charge it, then reconnect it."); });
        showingEmpty = true;
        shownDay = INT32_MIN;  // redraw the date once the battery is back
      }
      deepSleepFor(BROWNOUT_SLEEP_S);
    }
    showingEmpty = false;
    batteryPct = lipoPercent(volts);
  }
  const bool timerWake = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER;
  // Sync at most once an hour, so the short re-sleep after an early wake needs no WiFi.
  if (!clockValid() || (int64_t)time(nullptr) - lastSyncUnix > 3600) syncTime();
  const int32_t day = updatePage();
  if (!timerWake) {  // powered on or reset: keep the USB port up for an upload
    Serial.printf("awake %lu s for uploads\n", (unsigned long)(UPLOAD_WINDOW_MS / 1000));
    delay(UPLOAD_WINDOW_MS);
  }
  if (day == INT32_MIN) deepSleepFor(NO_TIME_RETRY_S);
  const int64_t remaining = cal.dayStartUnix(day + 1) + 2 - (int64_t)time(nullptr);
  deepSleepFor(remaining > 2 * 3600 ? remaining - remaining / 25 - 300 : remaining);
}
#endif

void setup() {
  Serial.begin(115200);
  setenv("TZ", LOCAL_TZ, 1);
  tzset();
  SPI.begin(EPD_SCK, -1, EPD_MOSI, -1);
  // 115200: GxEPD2 logs its busy times to Serial. 10 ms reset pulse, as for Adafruit boards.
  display.init(115200, true, 10, false, SPI, SPISettings(4000000, MSBFIRST, SPI_MODE0));
  display.setRotation(3);  // landscape 296x128, same orientation as before
#if USE_DS3231
  Wire.begin(RTC_SDA, RTC_SCL);
  rtcOk = rtc.begin();
#endif
#if BATTERY_POWER
  batteryWake();  // never returns: ends in deep sleep
#else
  syncTime();  // no "syncing" splash: it would cost an extra 15 s refresh at every boot
#endif
}

// USB power only: stay awake and wait for each high noon.
void loop() {
  static uint32_t lastSync = millis();
  if (millis() - lastSync > RESYNC_MS) { syncTime(); lastSync = millis(); }

  const int32_t day = updatePage();
  if (day == INT32_MIN) {
    delay(60000);
    syncTime();
    return;
  }

  // Wait until the page turns at the next high noon (plus a second, so the new day has
  // surely begun), in steps of at most a minute so the daily NTP resync still runs.
  const int64_t wait = cal.dayStartUnix(day + 1) + 1 - (int64_t)time(nullptr);
  delay((uint32_t)(wait <= 0 ? 0 : wait > 60 ? 60 : wait) * 1000 + 50);
}
