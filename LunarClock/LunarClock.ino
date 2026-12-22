// LunarClock.ino — "True New Moon" day calendar on a 2.9" e-ink display
//
// Calendar (lunar_calendar.h): the full moon is the True New Moon and begins each month;
// Day 1 is set apart, Days 2-29 are four weeks with Sabbaths on 8, 15, 22 and 29, and a
// 30-day month ends with Day 30, a free day. Month 1 is the first True New Moon on or after
// the March equinox. Each day begins at high noon (local apparent solar noon) at LONGITUDE_DEG.
//
// Hardware, chosen by the board you compile for:
//   - Adafruit MagTag 2.9" (ESP32-S2, built-in grayscale panel): nothing to wire.
//     Library: Adafruit EPD (see magtag_panel.h).
//   - ESP32-S3-DevKitC-1 + Adafruit 2.9" 296x128 red/black/white eInk breakout (SSD1680
//     panel, June 2025 revision), wired straight to SPI (pins below). Optional DS3231 RTC
//     on I2C for offline timekeeping. Library: GxEPD2 (driver GxEPD2_290_C90c); RTClib
//     (Adafruit) if USE_DS3231 = 1.
// Both need Adafruit GFX.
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
// battery (BATTERY_POWER 1) it deep-sleeps between page turns: it wakes shortly before high
// noon, syncs the time, sleeps the last stretch, then wakes to draw the page, awake about
// 30 s a day. The sleep timer drifts, so each sync measures the drift, and the sleeps and
// the page-turn wake allow for it. A wake log in flash prints over USB after a power-on or
// reset. In deep
// sleep the USB port disappears; to upload, press RST (the board then stays awake
// UPLOAD_WINDOW_MS), or hold BOOT and press RST for the ROM download mode.

#include <Arduino.h>
#include <SPI.h>
#include <WiFi.h>
#include <time.h>
#include <sys/time.h>
#include <esp_sntp.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <Preferences.h>
#include <functional>
#include "lunar_calendar.h"
#include "lunar_screen.h"
#if defined(ARDUINO_MAGTAG29_ESP32S2)
#define BOARD_MAGTAG 1
#include "magtag_panel.h"
#else
#define BOARD_MAGTAG 0
#include <GxEPD2_3C.h>
#endif

// ---------------- configuration ----------------
// Your WiFi network (WIFI_SSID, WIFI_PASS) and location (LONGITUDE_DEG, LOCAL_TZ) live in
// secrets.h, which git ignores. Copy secrets.example.h to start.
#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Copy secrets.example.h to secrets.h (in the LunarClock folder) and fill in your WiFi network and location"
#endif
static const uint32_t RESYNC_MS = 24UL * 3600UL * 1000UL;  // NTP resync interval (USB power)
#define USE_DS3231 0  // DevKitC-1 only
#if BOARD_MAGTAG && USE_DS3231
#error "USE_DS3231 is set up for the DevKitC-1's pins only"
#endif
// 1 = running from a battery: deep-sleep between page turns (see "Power" above)
#define BATTERY_POWER 1
static const uint32_t UPLOAD_WINDOW_MS = 60000;  // battery: stay awake after a reset or power-on
static const uint32_t NO_TIME_RETRY_S = 600;     // battery: no time source, try again in 10 min
static const uint32_t BROWNOUT_SLEEP_S = 6 * 3600;  // battery: longest rest after brownouts in a row
// Battery gauge (BATTERY_POWER 1 only). Wire two equal resistors (100k each) as a divider:
// 5V pin (battery +) -> 100k -> BATTERY_SENSE_PIN -> 100k -> GND. Then set the pin to 7
// (GPIO 7, an ADC1 pin on the same header as 5V). -1 = no divider, no gauge.
// The MagTag has this divider built in.
#if BOARD_MAGTAG
#define BATTERY_SENSE_PIN BATT_MONITOR
#else
#define BATTERY_SENSE_PIN -1
#endif
static const float BATTERY_DIVIDER = 2.0f;   // (R_top + R_bottom) / R_bottom
static const float BATTERY_EMPTY_V = 3.45f;  // LiPo at rest: stop and show "Battery empty"
// ------------------------------------------------

static const bool HAS_RED_INK = !BOARD_MAGTAG;  // else holy days get a black band
#if !BOARD_MAGTAG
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
#endif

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

// Kept in RTC memory, which survives deep sleep and is cleared at power-on or any reset, a
// brownout included. The system clock also keeps running through deep sleep, on the chip's RTC timer.
RTC_DATA_ATTR static int32_t shownDay = INT32_MIN;  // day number currently on the panel
RTC_DATA_ATTR static bool showingNoTime = false;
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

// The last syncTime() result. syncWifiOk: WiFi connected. syncCorrection: true time minus
// the board's clock just before the sync, in seconds (positive = the clock was behind);
// NAN if NTP failed.
static bool syncWifiOk = false;
static double syncCorrection = NAN;

static double clockNow() {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  return tv.tv_sec + tv.tv_usec * 1e-6;
}

static void syncTime() {
  syncCorrection = NAN;
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) delay(250);
  syncWifiOk = WiFi.status() == WL_CONNECTED;
  bool ntpOk = false;
  if (syncWifiOk) {
    ntpSynced = false;
    sntp_set_time_sync_notification_cb(onNtpSync);
    const double before = clockNow();
    const uint32_t m0 = millis();
    configTzTime(LOCAL_TZ, "pool.ntp.org", "time.nist.gov");
    t0 = millis();
    while (!ntpSynced && millis() - t0 < 10000) delay(200);
    ntpOk = ntpSynced;
    if (ntpOk) {
      // Without the sync the clock would now read `before` plus the time since, which
      // millis() counts on the CPU's crystal.
      syncCorrection = clockNow() - (before + (millis() - m0) * 1e-3);
    }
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

// Draw a page and run a full refresh (~16 s in tri-color), then put the panel to sleep. A
// hardware reset wakes it before the next refresh.
static void showPage(const std::function<void(Adafruit_GFX&)>& draw) {
  const uint32_t t0 = millis();
#if BOARD_MAGTAG
  magtag::show(draw);
#else
  display.setFullWindow();
  display.firstPage();
  do {
    draw(display);
  } while (display.nextPage());
  display.hibernate();
#endif
  Serial.printf("e-ink refresh took %lu ms\n", (unsigned long)(millis() - t0));
}

static void showLunarDate(int32_t day, time_t now) {
  const lunar::LunarDate ld = cal.fromDay(day);
  const double phase = cal.phaseFraction(lunar::jdFromUnix((int64_t)now));
  const time_t dayStart = (time_t)cal.dayStartUnix(day);
  Serial.printf("day %ld: year %ld, day %u/%u of month %u/%u, week %u weekday %u\n", (long)day,
                (long)ld.year, ld.day, ld.daysInMonth, ld.month, ld.monthsInYear, ld.week,
                ld.weekday);
  showPage([&](Adafruit_GFX& g) {
    screen::drawLunarDate(g, ld, phase, dayStart, batteryPct, HAS_RED_INK);
  });
}

// Make sure the panel shows today's page, or the "no time" page once if the clock is not
// set. Returns the day number shown, or INT32_MIN without a valid time.
static int32_t updatePage() {
  if (!clockValid()) {
    if (!showingNoTime) {  // draw once; e-ink keeps the image without power
      showPage([](Adafruit_GFX& g) {
        screen::drawMessage(g, "No time source", "WiFi or NTP failed. Retrying.");
      });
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

// ---- Sleep-timer drift ----
// Deep sleep is timed by the chip's internal RC oscillator (about 136 kHz). Its rate is only
// roughly calibrated, and reports put its error anywhere up to 5-10%. On 2026-12-06 the first
// battery build missed high noon by hours; it kept no record of why. So the wake before high
// noon syncs over WiFi and measures how far the clock (which runs on the same oscillator in
// deep sleep) drifted since the last sync. From that it keeps clockRate, the true seconds per
// sleep-timer second. Each sleep asks for the wanted time divided by clockRate. Wakes that
// don't sync (the page-turn wake, or when WiFi fails) correct the clock by clockRate instead.
//
// RTC_DATA_ATTR memory (shownDay above) survives deep sleep only: any restart, a brownout
// included, resets it. This state is "noinit" RTC memory instead, which also survives
// restarts, as does the system clock. Power-on, or a check word that doesn't match, starts
// it afresh.
struct BatteryState {
  uint32_t magic;
  double clockSetAt;     // the clock's reading when it was last set (NTP or estimate), 0 = never
  double ntpSetAt;       // the clock's reading just after the last NTP sync, 0 = never
  double shiftSinceNtp;  // drift estimates added to the clock since that sync, s
  uint32_t sleepAsked;   // the sleep asked for before this wake, s
  bool guardFired;       // the last wake overran and was cut short
};
static const uint32_t STATE_MAGIC = 0x4C4E5432;  // "LNT2"
RTC_NOINIT_ATTR static BatteryState bs;
// Kept in flash with the wake log (survives power-off and uploads):
static float clockRate = 1.0f;  // true seconds per sleep-timer second
static uint8_t rateSamples = 0;  // measurements behind clockRate (0 = not measured yet)

// ---- Wake log ----
// One record per wake, the last LOG_LEN of them, in flash (NVS). It prints over USB serial
// during the upload window after a power-on or reset, so plugging in USB shows how the
// last days went. About three short writes a day, so flash wear is no concern.
struct WakeRecord {
  int64_t when;        // time of the wake: true if synced, else the board's clock (0 = unset)
  int32_t drift;       // true time minus the board's clock at the sync, s (INT32_MIN = no sync)
  uint32_t sinceSet;   // the clock's seconds since it was last set (0 = unknown)
  uint32_t asked;      // the sleep asked for before this wake, s (0 = not a timer wake)
  int32_t day;         // day number on the panel after this wake (INT32_MIN = none)
  uint8_t reset;       // esp_reset_reason()
  uint8_t flags;       // WAKE_* bits
  uint8_t battery;     // percent, 255 = no gauge
  uint8_t pad;
};
enum : uint8_t {
  WAKE_WIFI = 1, WAKE_NTP = 2, WAKE_DREW = 4, WAKE_ESTIMATED = 8, WAKE_GUARD = 16,
  WAKE_SYNC_TRIED = 32
};
static const uint32_t LOG_LEN = 40;
static WakeRecord wakeLog[LOG_LEN];
static uint32_t wakeCount = 0;  // records ever written; the newest is wakeLog[(wakeCount-1) % LOG_LEN]
static WakeRecord rec;          // this wake's record
static Preferences prefs;

static void loadLog() {
  prefs.begin("lunarclock", false);
  memset(wakeLog, 0, sizeof wakeLog);
  wakeCount = 0;
  if (prefs.isKey("log") && prefs.getBytes("log", wakeLog, sizeof wakeLog) == sizeof wakeLog)
    wakeCount = prefs.getUInt("count", 0);
  clockRate = prefs.getFloat("rate", 1.0f);
  rateSamples = prefs.getUChar("nrate", 0);
  if (!(clockRate > 0.7f && clockRate < 1.5f)) { clockRate = 1.0f; rateSamples = 0; }
}

static const char* resetName(uint8_t r) {
  switch (r) {
    case ESP_RST_POWERON: return "power-on";
    case ESP_RST_EXT: return "reset pin";
    case ESP_RST_SW: return "restart";
    case ESP_RST_PANIC: return "CRASH";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "WATCHDOG";
    case ESP_RST_DEEPSLEEP: return "timer";
    case ESP_RST_BROWNOUT: return "BROWNOUT";
    case ESP_RST_USB: return "USB reset";
    default: return "other reset";
  }
}

static void dumpLog() {
  const uint32_t n = wakeCount < LOG_LEN ? wakeCount : LOG_LEN;
  Serial.printf("\n--- wake log: the last %lu of %lu wakes, oldest first (~ = clock not synced) ---\n",
                (unsigned long)n, (unsigned long)wakeCount);
  if (rateSamples)
    Serial.printf("sleep timer runs %.2f%% %s (from %u measurements)\n",
                  fabs(clockRate - 1.0f) * 100.0f, clockRate >= 1.0f ? "slow" : "fast", rateSamples);
  else
    Serial.println("sleep timer drift: not measured yet");
  for (uint32_t i = wakeCount - n; i < wakeCount; ++i) {
    const WakeRecord& r = wakeLog[i % LOG_LEN];
    char when[24] = "clock not set";
    if (r.when > 0) {
      const time_t t = (time_t)r.when;
      struct tm lt;
      localtime_r(&t, &lt);
      strftime(when, sizeof when, "%a %b %d %H:%M:%S", &lt);
    }
    Serial.printf("%s%s  %s", r.drift == INT32_MIN ? "~" : " ", when, resetName(r.reset));
    if (r.asked) Serial.printf(", slept %.2f h", r.asked / 3600.0);
    if (r.flags & WAKE_SYNC_TRIED)
      Serial.printf(", wifi %s, ntp %s", r.flags & WAKE_WIFI ? "ok" : "FAILED",
                    r.flags & WAKE_NTP ? "ok" : "FAILED");
    if (r.drift != INT32_MIN && r.sinceSet)
      Serial.printf(", clock %ld s %s after %.2f h (%.2f%%)", labs((long)r.drift),
                    r.drift >= 0 ? "behind" : "ahead", r.sinceSet / 3600.0,
                    100.0 * fabs((double)r.drift) / r.sinceSet);
    if (r.flags & WAKE_ESTIMATED) Serial.print(", clock corrected by the measured drift");
    if (r.day != INT32_MIN) {
      const lunar::LunarDate ld = cal.fromDay(r.day);
      Serial.printf(", month %u day %u%s", ld.month, ld.day, r.flags & WAKE_DREW ? " (page drawn)" : "");
    }
    if (r.battery != 255) Serial.printf(", battery %u%%", r.battery);
    if (r.flags & WAKE_GUARD) Serial.print(", the wake before this overran and was cut short");
    Serial.println();
  }
  Serial.println("--- end of wake log ---");
}

static void enterDeepSleep(int64_t seconds) {  // does not return
#if BOARD_MAGTAG
  magtag::holdPinsForSleep();
#endif
  esp_sleep_enable_timer_wakeup((uint64_t)seconds * 1000000ULL);
  esp_deep_sleep_start();
}

static void deepSleepFor(int64_t seconds) {  // does not return
  if (seconds < 1) seconds = 1;
  Serial.printf("deep sleep for %lld s\n", (long long)seconds);
  Serial.flush();
  enterDeepSleep(seconds);
}

// Save this wake's record and sleep. Does not return.
static void finishWake(int64_t seconds) {
  if (seconds < 1) seconds = 1;
  rec.day = shownDay;
  rec.battery = batteryPct < 0 ? 255 : (uint8_t)batteryPct;
  wakeLog[wakeCount % LOG_LEN] = rec;
  ++wakeCount;
  prefs.putBytes("log", wakeLog, sizeof wakeLog);
  prefs.putUInt("count", wakeCount);
  prefs.end();
  bs.sleepAsked = (uint32_t)seconds;
  deepSleepFor(seconds);
}

// If a wake runs far longer than it should (stuck on WiFi or the panel), sleep and retry
// rather than drain the battery awake.
static void guardExpired(void*) {
  bs.guardFired = true;
  enterDeepSleep(NO_TIME_RETRY_S);
}

// Brownout resets just before this wake, back to back in the log.
static uint32_t brownoutsBefore() {
  const uint32_t avail = wakeCount < LOG_LEN ? wakeCount : LOG_LEN;
  uint32_t n = 0;
  while (n < avail && wakeLog[(wakeCount - 1 - n) % LOG_LEN].reset == ESP_RST_BROWNOUT) ++n;
  return n;
}

// The sleep, in sleep-timer seconds, until the next high noon after `day`. A long sleep aims
// early, for day-to-day changes in the drift (the RC oscillator varies with temperature): by
// 25% plus 5 minutes until the drift has been measured, then by 3% plus 5 minutes.
static int64_t sleepToNoon(int32_t day) {
  const int64_t remaining = cal.dayStartUnix(day + 1) + 2 - (int64_t)time(nullptr);
  const double early = rateSamples ? 0.03 : 0.25;
  const double aim = remaining > 2 * 3600 ? remaining - remaining * early - 300 : (double)remaining;
  return (int64_t)llround(aim / clockRate);
}

// No network time this wake: move the clock by the drift measured before, for the time since
// it was last set. Returns false if there is nothing to go on.
static bool correctClockByRate(double wokeAt) {
  if (!rateSamples || !clockValid() || !(bs.clockSetAt > 0) || wokeAt < bs.clockSetAt) return false;
  const double shift = (wokeAt - bs.clockSetAt) * (clockRate - 1.0);
  const double t = clockNow() + shift;
  struct timeval tv;
  tv.tv_sec = (time_t)floor(t);
  tv.tv_usec = (suseconds_t)((t - floor(t)) * 1e6);
  settimeofday(&tv, nullptr);
  bs.shiftSinceNtp += shift;
  bs.clockSetAt = clockNow();
  rec.flags |= WAKE_ESTIMATED;
  rec.when = (int64_t)(wokeAt + shift);
  Serial.printf("clock moved %+.1f s by the measured drift\n", shift);
  return true;
}

// One battery wake: sync, turn the page if the day has changed, and sleep until the next
// high noon. A long sleep aims early (see sleepToNoon): that wake syncs and sleeps the last
// stretch, so the page turns within about a minute of high noon.
static void batteryWake() {  // does not return: ends in deep sleep
  const bool timerWake = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER;
  esp_timer_create_args_t guardArgs = {};
  guardArgs.callback = guardExpired;
  guardArgs.name = "awake guard";
  esp_timer_handle_t guard;
  if (esp_timer_create(&guardArgs, &guard) == ESP_OK)
    esp_timer_start_once(guard, (240000ULL + (timerWake ? 0 : UPLOAD_WINDOW_MS)) * 1000ULL);

  if (esp_reset_reason() == ESP_RST_POWERON || bs.magic != STATE_MAGIC) {
    bs = BatteryState{};
    bs.magic = STATE_MAGIC;
  }
  loadLog();
  rec = WakeRecord{};
  rec.drift = INT32_MIN;
  rec.day = INT32_MIN;
  rec.reset = (uint8_t)esp_reset_reason();
  rec.asked = timerWake ? bs.sleepAsked : 0;
  if (bs.guardFired) rec.flags |= WAKE_GUARD;
  bs.guardFired = false;
  const double wokeAt = clockNow();
  if (clockValid()) rec.when = (int64_t)wokeAt;

  if (rec.reset == ESP_RST_BROWNOUT) {
    // The supply dipped, most likely as WiFi started: a weak battery or a loose contact.
    // No WiFi now. The restart reset shownDay, so take the panel's page from the log. The
    // clock survives a restart: if it is set, turn the page from it. Retry WiFi after
    // 15 min, then 1 h and 4 h, then every BROWNOUT_SLEEP_S, but wake for the next page turn.
    if (wakeCount) shownDay = wakeLog[(wakeCount - 1) % LOG_LEN].day;
    static const uint32_t BACKOFF_S[] = {900, 3600, 4 * 3600};
    const uint32_t before = brownoutsBefore();
    int64_t s = before < 3 ? BACKOFF_S[before] : BROWNOUT_SLEEP_S;
    Serial.printf("brownout reset (%lu in a row)\n", (unsigned long)(before + 1));
    if (clockValid()) {
      correctClockByRate(wokeAt);
      const int32_t shownBefore = shownDay;
      const int32_t day = updatePage();
      if (shownDay != shownBefore) rec.flags |= WAKE_DREW;
      const int64_t toNoon = sleepToNoon(day);
      if (toNoon < s) s = toNoon;
    }
    finishWake(s);
  }
  // Battery gauge. Below BATTERY_EMPTY_V, show "Battery empty" once and check again every
  // BROWNOUT_SLEEP_S (no WiFi, no refresh); it must climb 0.1 V above that to resume.
  const float volts = batteryVolts();
  if (!isnan(volts)) {
    Serial.printf("battery %.2f V\n", volts);
    if (volts < BATTERY_EMPTY_V + (showingEmpty ? 0.1f : 0.0f)) {
      if (!showingEmpty) {
        showPage([](Adafruit_GFX& g) {
          screen::drawMessage(g, "Battery empty",
                              BOARD_MAGTAG ? "Plug in USB to charge it."
                                           : "Charge it, then reconnect it.");
        });
        showingEmpty = true;
        shownDay = INT32_MIN;  // redraw the date once the battery is back
      }
      finishWake(BROWNOUT_SLEEP_S);
    }
    showingEmpty = false;
    batteryPct = lipoPercent(volts);
  }

  const bool hadClock = clockValid() && bs.clockSetAt > 0 && wokeAt >= bs.clockSetAt;
  const double sinceSet = hadClock ? wokeAt - bs.clockSetAt : 0;
  // The page-turn wake: the wake before it synced less than 3 hours ago and the drift is
  // measured, so correct the clock by the drift and skip WiFi. Every other wake syncs.
  const bool recentSync = timerWake && hadClock && rateSamples && bs.ntpSetAt > 0 &&
                          wokeAt >= bs.ntpSetAt && wokeAt - bs.ntpSetAt < 3 * 3600;
  if (recentSync) {
    correctClockByRate(wokeAt);
  } else {
    syncTime();
    rec.flags |= WAKE_SYNC_TRIED | (syncWifiOk ? WAKE_WIFI : 0);
    if (!isnan(syncCorrection)) {
      rec.flags |= WAKE_NTP;
      rec.when = (int64_t)(wokeAt + syncCorrection);
      if (hadClock) {
        rec.drift = (int32_t)lround(syncCorrection);
        rec.sinceSet = (uint32_t)sinceSet;
      }
      // Learn the timer's rate over at least an hour since the last NTP sync. Drift
      // estimates added since then are taken out, to compare the timer's own count.
      if (hadClock && bs.ntpSetAt > 0 && wokeAt >= bs.ntpSetAt) {
        const double trueSecs = wokeAt + syncCorrection - bs.ntpSetAt;
        const double timerSecs = wokeAt - bs.ntpSetAt - bs.shiftSinceNtp;
        const double r = timerSecs > 0 ? trueSecs / timerSecs : 0;
        if (timerSecs >= 3600 && r > 0.7 && r < 1.5) {
          clockRate = rateSamples ? (float)(0.5 * clockRate + 0.5 * r) : (float)r;
          if (rateSamples < 255) ++rateSamples;
          prefs.putFloat("rate", clockRate);
          prefs.putUChar("nrate", rateSamples);
          Serial.printf("sleep timer measured over %.2f h: rate now %.4f\n", timerSecs / 3600.0,
                        clockRate);
        }
      }
      bs.clockSetAt = bs.ntpSetAt = clockNow();
      bs.shiftSinceNtp = 0;
    } else if (!correctClockByRate(wokeAt) && clockValid() && !(bs.clockSetAt > 0)) {
      bs.clockSetAt = wokeAt;  // a clock but no sync yet: measure from here
    }
  }

  const int32_t shownBefore = shownDay;
  int32_t day = updatePage();
  // An early wake can land a little before high noon: wait for it awake, which costs less
  // than another wake.
  while (day != INT32_MIN) {
    const int64_t r = cal.dayStartUnix(day + 1) + 2 - (int64_t)time(nullptr);
    if (r > 90) break;
    delay((uint32_t)(r > 0 ? r : 0) * 1000 + 50);
    day = updatePage();
  }

  if (!timerWake) {  // powered on or reset: keep the USB port up for an upload
    Serial.printf("awake %lu s for uploads\n", (unsigned long)(UPLOAD_WINDOW_MS / 1000));
    // Print the wake log every 15 s while a computer is attached, so a serial monitor
    // opened at any point in the window sees it.
    const uint32_t t0 = millis();
    uint32_t lastDump = 0;
    bool dumped = false;
    while (millis() - t0 < UPLOAD_WINDOW_MS) {
      if (Serial && (!dumped || millis() - lastDump > 15000)) {
        dumpLog();
        lastDump = millis();
        dumped = true;
      }
      delay(100);
    }
    day = updatePage();  // high noon may have passed during the window
  }
  if (shownDay != shownBefore) rec.flags |= WAKE_DREW;

  if (day == INT32_MIN) finishWake(NO_TIME_RETRY_S);
  finishWake(sleepToNoon(day));
}
#endif

void setup() {
  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
  // USB-Serial/JTAG: without this, each print can block for about 2 s when a computer is
  // attached but no serial monitor is reading.
  Serial.setTxTimeoutMs(0);
#endif
  setenv("TZ", LOCAL_TZ, 1);
  tzset();
#if BOARD_MAGTAG
  magtag::begin(esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_TIMER);
#else
  SPI.begin(EPD_SCK, -1, EPD_MOSI, -1);
  // 115200: GxEPD2 logs its busy times to Serial. 10 ms reset pulse, as for Adafruit boards.
  display.init(115200, true, 10, false, SPI, SPISettings(4000000, MSBFIRST, SPI_MODE0));
  display.setRotation(3);  // landscape 296x128, same orientation as before
#endif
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
