# LunarClock

ESP32 day calendar on a 2.9" e-ink display, kept by the "True New Moon" calendar:
- The full moon is the True New Moon, and it begins each month.
- Day 1 of the month is set apart, outside the week. Days 2–29 make four weeks, with Sabbaths on Days 8, 15, 22 and 29. A 30-day month ends with Day 30, a free day: outside the week and not a holy day.
- The year begins at the first True New Moon on or after the March equinox.
- Each day begins at high noon: local apparent solar noon, the moment the sun crosses the meridian.
- The stars govern the ages: the page shows the astrological age, the constellation that holds the March equinox point (Pisces, until 2597).

The scheme follows Leo De Oro, [*Rediscovering the Esoteric Art of Lawful Timekeeping*](https://www.amazon.de/Rediscovering-Esoteric-Art-Lawful-Timekeeping/dp/B0DZ6DX94B).

## Hardware
The clock moved to the Adafruit MagTag in December 2026. The first version, an ESP32-S3-DevKitC-1 with a separate e-ink breakout, needed wiring and an external charger, and it ran only 3–4 days on a 1,200 mAh battery. The MagTag's battery life has not been measured yet.

The same sketch still builds for both. The board you select picks the display code.

### Adafruit MagTag (current)
The [MagTag](https://www.adafruit.com/product/4800) has everything on one board: an ESP32-S2, a 2.9" 296×128 grayscale panel, a LiPo connector and a charger. There is nothing to wire.
- **Library:** Adafruit EPD (tested with 4.6.14) and Adafruit GFX. GxEPD2 is not used.
- **Upload:** Tools → Board → **Adafruit MagTag 2.9"**, default settings. From the command line, use the FQBN `esp32:esp32:adafruit_magtag29_esp32s2`. `secrets.h` works the same way (see [Upload](#upload-with-the-arduino-ide)). If the USB port is missing because the board is asleep, press **Reset** and upload within about a minute. If that fails, hold **Boot**, press **Reset**, release **Boot**, upload, and press **Reset** again.
- **No red:** New Moon day and Sabbaths are white on a black band instead of red. A refresh takes about 6 s.
- **Three panel versions:** MagTags have shipped with different panels, so the sketch reads the panel's ID at run time (`magtag_panel.cpp`) and logs it. Only `0xCA` (ribbon FPC-7519rev.b) has been tested. The others follow Adafruit's drivers. If a page comes out as a negative, look at the `setColorBuffer`/`setBlackBuffer` lines there.
- **Battery:** plug a 3.7 V LiPo into the JST connector, after checking its polarity against the + and − marks on the board. USB charges it, and unlike on the DevKitC-1 it is fine to have both connected. The battery divider is built in, so the page's battery gauge always shows. The daily cycle, wake log and low-battery page work as described under [Battery power](#battery-power). Keep `BATTERY_POWER 1` on USB too.
- **Sleep:** the NeoPixels, light sensor and accelerometer are turned off. The sleep current has not been measured on this clock.

### ESP32-S3-DevKitC-1 with an e-ink breakout (first version)
- **ESP32-S3-DevKitC-1** (the one tested has an ESP32-S3 with 32 MB octal flash and 16 MB octal PSRAM, connected through its built-in USB-Serial/JTAG port).
- **Adafruit 2.9" 296×128 tri-color eInk breakout**, the SSD1680 version (Adafruit's June 2025 revision). It is driven by GxEPD2's `GxEPD2_290_C90c` and wired directly to SPI:

  | Display pin | VIN | GND | SCK | MOSI | ECS | D/C | RST | BUSY | SRCS, SDCS, MISO |
  |---|---|---|---|---|---|---|---|---|---|
  | ESP32-S3 | 3V3 | GND | 12 | 11 | 10 | 9 | 46 | 3 | not connected |

  The pins are set at the top of `LunarClock.ino`.
- Optional **DS3231** RTC for timekeeping without WiFi: set `USE_DS3231 1`. It uses I2C on GPIO 4 (SDA) and 5 (SCL), because GPIO 9 (the S3's default SCL) is the display's D/C.

## Display behaviour
This is a desk day calendar, not a clock. The page turns once per day, at high noon, and once at boot. A refresh takes about 15 s in tri-color (6 s on the MagTag) and flashes the panel, so it runs only when the page changes. After each refresh the panel goes into deep sleep. The image stays on screen without power, so the board can also be powered from USB just once a day: it syncs, draws the day's page in about 40 s, and can then be unplugged once the panel stops flashing.

High noon depends on where you are, so set `LONGITUDE_DEG` in `secrets.h` (degrees, west negative; the example is Denver, −104.98). Each degree moves it by 4 minutes. Across the year it also moves between about 11:44 and 12:14 local mean time (the equation of time), and an hour later on the clock during daylight saving time.

The page shows:
- the month: "9th Month of 12" (13 in a 13-month year)
- the day: "12th day", or "30 Free day"; on Day 1 "1 New Moon", and on a Sabbath e.g. "15 Sabbath", both in red (on the MagTag, white on a black band)
- what tomorrow brings: "Sabbath in 3 days", "end of week 2", "free day tomorrow", "New Moon tomorrow"
- the moon's phase. It is full on Day 1 and dark around Days 15–16.
- the year and the astrological age ("Age of Pisces")
- a footer with the two civil dates the day spans, e.g. "Dec 4 - Dec 5", because it runs from noon to noon

The text is bold, and the day number is drawn with doubled strokes, so it stays dark on e-ink.

**Driver (DevKitC-1).** The sketch uses GxEPD2 (`GxEPD2_290_C90c`). It keeps the panel's factory voltages and waveform, and it enables the panel's temperature sensor. Adafruit EPD's `ThinkInk_290_Tricolor_Z94` also drives this panel, but avoid Adafruit EPD 4.6.10: it loads a grayscale panel's waveform by mistake. That makes the black faint, with a refresh of about 3 s instead of about 16 s. 4.6.14 fixes it.

**Panel test.** `../EinkTest/EinkTest.ino` draws one test page at boot:
- solid black and red blocks
- 1-px lines on even and odd columns
- horizontal lines

The panel this was developed on leaves every other column white with every driver. That is a fault in the panel, not the software. Use the test page to check a panel before blaming the code.

`../EinkRawTest/EinkRawTest.ino` is the check that settled it. It drives the SSD1680 with raw commands (no display library) and shows the pattern twice: normally, then with each pair of neighbouring gate lines swapped inside the controller. On this panel the missing lines traded places: the same physical lines stayed white whichever image columns were sent to them. A code or data fault would have kept the same image columns missing.

## Upload with the Arduino IDE
1. Boards Manager: install **esp32 by Espressif Systems**. If it isn't listed, add `https://espressif.github.io/arduino-esp32/package_esp32_index.json` under Preferences → Additional boards manager URLs.
2. Library Manager: install **GxEPD2** (it pulls in Adafruit GFX), or **Adafruit EPD** for the MagTag. Also install **RTClib** if you set `USE_DS3231 1`.
3. File → Open → `LunarClock/LunarClock.ino`. The folder name must stay `LunarClock`.
4. Tools → Board: for the MagTag, **Adafruit MagTag 2.9"** and nothing else to set. For the DevKitC-1, **ESP32S3 Dev Module**, with these settings for the octal flash/PSRAM board:

   | Tools menu | Setting | Why |
   |---|---|---|
   | Flash Mode | **OPI 80MHz** | The default (QIO) does not boot on octal flash |
   | Flash Size | **32MB (256Mb)** | |
   | PSRAM | **OPI PSRAM** | |
   | USB CDC On Boot | **Enabled** | Without it, `Serial` goes to the UART pins, not the USB port |

   Tools → Port: the USB port (`/dev/cu.usbmodem…`).
5. Copy `secrets.example.h` to `secrets.h`, in the same folder, and fill it in:
   - `WIFI_SSID` and `WIFI_PASS`: your WiFi network. The ESP32-S3 joins only 2.4 GHz networks.
   - `LONGITUDE_DEG`: your longitude. The example is Denver.
   - `LOCAL_TZ`: your time zone, as a POSIX TZ string. The file lists common ones.

   Git ignores `secrets.h`, so your password and location stay out of the repository. Without the file, the sketch stops compiling with a message saying what to do.
6. At the top of `LunarClock.ino`, set `BATTERY_POWER`: `0` for USB power, `1` for a battery (see [Battery power](#battery-power)). Then Upload.
7. Open Serial Monitor at 115200 baud. It logs the time sync result and the date at each refresh.

The same steps from the command line (`arduino-cli` is bundled inside the IDE at `Arduino IDE.app/Contents/Resources/app/lib/backend/resources/arduino-cli`):
```
FQBN="esp32:esp32:esp32s3:FlashMode=opi,FlashSize=32M,PSRAM=opi,CDCOnBoot=cdc"
arduino-cli compile --fqbn "$FQBN" LunarClock
arduino-cli upload  --fqbn "$FQBN" -p /dev/cu.usbmodem1401 LunarClock
arduino-cli monitor -p /dev/cu.usbmodem1401 -c baudrate=115200
```

`double` must be 64-bit, which is true on ESP32, ESP32-S3 and RP2040. **Do not target AVR**: there `double` is 32-bit, and a Julian Date (~2.46e6) stored in a float only resolves to 0.25 day.

## Battery power
The wiring, battery choices and life estimates in this section are for the DevKitC-1. The daily cycle, clock drift, wake log and low-battery handling apply to both boards.

The DevKitC-1 has no battery connector or charger, but it can run from a battery wired to its pins. Espressif lists three ways to power it, and they are mutually exclusive: USB, the **5V** and **G** pins, or the **3V3** and **G** pins ([user guide](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html)). Its two USB ports are Micro-USB.

**Set `#define BATTERY_POWER 1`** in `LunarClock.ino` before running from a battery. This repository ships with it set to 1, because the original clock runs from a 3.7 V 1,200 mAh LiPo cell (PKCell LP503562) wired to the 5V and G pins. Set it to `0` for a clock that stays on USB. In battery mode:
- **Daily cycle:** the board wakes shortly before high noon and syncs the time over WiFi. It sleeps the last stretch, then wakes again and turns the page, correcting its clock by the measured drift instead of syncing again. It is awake about 30 s a day. In the default `0` mode it stays awake all the time, which drains a battery in days.
- **Clock drift:** deep sleep is timed by the chip's internal RC oscillator, which can run several percent slow or fast. Reports put it anywhere up to 5–10%, and it changes with temperature. On 2026-12-06 the first battery build, which allowed for only 4%, missed high noon by hours and kept no record of why. Now the wake before high noon syncs and measures how far the clock drifted since the last sync. It keeps the timer's average rate in flash and divides each sleep by it.
  - **Margin:** a long sleep still aims early, by 3% plus 5 minutes, or by 25% plus 5 minutes until the drift has been measured (on the first night). That wake sleeps the last stretch, so the page turns within a minute or two of high noon.
  - **If WiFi fails:** the clock is corrected by the measured rate instead, and the page-turn wake tries WiFi again.
- **Uploading:** the USB port disappears while the board sleeps. Press **RST** first: after a reset the board stays awake about 100 s (the sync and page, then a 60 s upload window), so start the upload then. If that fails, hold **BOOT**, press **RST**, release **BOOT**, upload, and press **RST** again.
- **Wake log:** the board records each wake in flash, keeping the last 40. Each record has the time, why it woke or reset, whether WiFi and NTP worked, how far the clock had drifted, and the page it drew. The log survives power-off and uploads. To read it, disconnect the battery, plug in USB and open the Serial Monitor at 115200 baud. During the 60 s upload window the board prints the log every 15 s, with the timer's measured rate.
- **Low battery:** if the battery sags and the chip resets on a brownout, it skips WiFi rather than looping. The clock survives the reset, so the board still turns the page from it. It tries WiFi again after 15 minutes, then 1 hour, then 4 hours, then every 6 hours while the brownouts continue, but always wakes for the next high noon.
- **Overrun guard:** a wake that runs more than 4 minutes, stuck on WiFi or the panel, is cut short. The board then sleeps 10 minutes and tries again, rather than draining the battery while awake. After a reset the limit is 5 minutes, to cover the upload window.

**Battery gauge (optional, needs two resistors).** The red power LED is no gauge: it stays fully lit until the battery is flat. And when the battery dies, the e-ink keeps showing the last page, so the only sign is a date that stops advancing. To let the board measure the battery, wire a divider from the 5V pin to GPIO 7, which is on the same header:

```
5V pin (battery +) ── 100 kΩ ──┬── GPIO 7
                               └── 100 kΩ ── GND
```

Then set `#define BATTERY_SENSE_PIN 7` and upload. The board reads the battery at each wake, before WiFi starts.
- **Page gauge:** a small battery icon in the footer, filled to the charge and drawn in red at 15% or less.
- **Empty battery:** below 3.45 V the board draws a **Battery empty** page and stops. That page stays on the panel, so a dead clock says so. It checks again every 6 hours.
- **Resistor values:** any two equal resistors from 47 kΩ to 1 MΩ work. The 100 kΩ pair adds about 21 µA, or about 1% of the sleep draw. A 0.1 µF capacitor from GPIO 7 to GND steadies the reading. If a multimeter disagrees with the logged `battery … V`, adjust `BATTERY_DIVIDER`.
- **Charge levels:** the percentage comes from a typical LiPo voltage curve, so it is approximate.

**Which battery, on which pin.** The 3V3 pin bypasses the board's regulator, so whatever is wired there must stay within the ESP32-S3's 3.0–3.6 V supply range.

| Battery | Pins | Notes |
|---|---|---|
| 1 LiFePO4 cell (3.2 V nominal, 3.6 V full) | 3V3, G | Stays within 3.0–3.6 V over its whole discharge, so it needs no regulator. Charge it off the board. |
| 1 LiPo / Li-ion cell (3.7 V nominal, 4.2 V full) | 5V, G | Too high for the 3V3 pin. The board's SGM2212 regulator drops only 0.05–0.25 V, so it holds 3.3 V until the cell is nearly empty. Use a protected cell and charge it off the board. |
| 3 AA alkaline (4.5 V fresh) | 5V, G | Simplest: no charging. Runs until the cells are down to about 1.2 V each. |

Avoid these:
- **2 AA on 3V3:** they fall below 3.0 V early.
- **A LiPo on 3V3:** a charged cell is over 3.6 V.
- **Most USB power banks:** many switch off when the draw stays low, which happens as soon as the board sleeps. One common power-bank chip, the IP5306, cuts out after 32 s below 45 mA. "Always on" banks such as Voltaic's V25 stay on, but they draw about 7 mA themselves.

**Never plug in USB while a battery is wired.** Each USB port feeds the 5V rail through a diode, which would push about 4.7 V into a battery on the 5V pin. On the 3V3 pin, the regulator's output would fight the battery. Disconnect the battery first, then plug in USB.

**How long it lasts (estimates, not measurements).**
- **Sleep current:** while asleep the board draws about 1.5 mA, roughly 36 mAh a day. This is the sum of datasheet typicals. Most of it is the always-on parts: the RGB LED (about 1 mA), the USB-serial chip (about 0.2 mA) and the red power LED (about 0.3 mA). The ESP32-S3 itself draws about 7 µA.
- **Awake time:** the 30 s awake each day, with one WiFi sync, adds about 1 mAh.
- **Typical cells:** a 1,500 mAh LiFePO4 18650, a 2,000 mAh LiPo or three AA alkalines last about 6–8 weeks.
- **Longer life:** removing the RGB LED (D6) and the power LED (D5) cuts the sleep current to about 0.3 mA, which is roughly 4–5 times longer.
- **Observed (December 2026):** the original clock's 1,200 mAh LiPo lasted only about 3–4 days, an average of roughly 12–15 mA, far above the estimate here. The wake log showed two short wakes a day, as designed, so the board draws much more while asleep than the datasheet sum. The cause has not been measured.
- **Measure it:** check the real draw with a multimeter in series with the battery before planning around these numbers.

The display breakout runs from the same 3.3 V rail. It has an ENA pin that could switch off its regulator during sleep, but that would save only about 30 µA, so it is not used.

## Code layout
- `lunar_calendar.h/.cpp`: the calendar, plus the full-moon, equinox and high-noon math. No Arduino dependencies.
- `lunar_screen.h/.cpp`: the screen layout. It draws on any `Adafruit_GFX` target.
- `magtag_panel.h/.cpp`: the MagTag's panel and power pins; compiled only for that board.
- `LunarClock.ino`: WiFi/NTP time, the e-ink panel and the refresh schedule.
- `secrets.h`: your WiFi network, longitude and time zone. It is not in the repository; `secrets.example.h` is the template.

## Calendar rules
- **Day**: from high noon to the next high noon at `LONGITUDE_DEG`. High noon is mean noon at that longitude, corrected by the equation of time. A day is labelled by the civil date of the noon that begins it. The clock shows only this count: sunrise and the sun's position are left to observation.
- **Month**: Day 1 is the day that contains the instant of full moon. The month lasts until the next such day, so it has 29 or 30 days:

  | Day | |
  |---|---|
  | 1 | New Moon day: set apart, not part of any week |
  | 2–7, 9–14, 16–21, 23–28 | the six work days of weeks 1–4 |
  | 8, 15, 22, 29 | Sabbaths |
  | 30 | only in 30-day months: a free day. It is not part of any week and not a holy day, so work is allowed. |

  The weeks restart at every New Moon day, so they never drift away from the moon. Day 30 absorbs the drift: the moon's cycle is 29.53 days, so about half of all months need a 30th day.
  - No scripture text names a 30th day, so its status is the keeper's judgement. "Free day" follows the full-moon-start keepers at [The Creator's Calendar](https://www.thecreatorscalendar.com/frequently-asked-questions/), who call it the "translation day" and "a mere workday or free day". Rabbinic practice instead makes the 30th the first of two Rosh Chodesh days; that practice comes from the uncertainty of crescent sighting, which a computed calendar doesn't have.
- **Year**: Month 1 is the first New Moon day on or after the day of the March equinox. A year has 12 or 13 months: 55 of the 150 years from 1950 to 2099 have 13, which is the Metonic 7-in-19 rate. The year number is the civil year in which Month 1 began.
  - Alternative: `YearStart::NearestEquinox` starts the year at the full moon nearest the equinox, which can fall up to about two weeks before it. The two rules give different years about half the time (2020–2040: 2020, 2022, 2023, 2025, 2028, 2030, 2031, 2033, 2036, 2039). In those years the nearest rule starts Month 1 one month earlier. Switch it in `makeConfig()` in `LunarClock.ino`.
- **Age**: the constellation that holds the March equinox point, by the IAU constellation boundaries. Precession moves the point west through the zodiac: Aries from 1864 BC, Pisces from 67 BC, Aquarius from AD 2597, Capricorn from AD 4312. The crossing years are a small table in `lunar_calendar.cpp`, checked against PyEphem. Astrologers who divide the zodiac into equal 30° signs date the ages differently, many putting Aquarius centuries earlier.
- **Check against a printed calendar**: a February 2025 page from the reference book has Sun Jan 26 = Day 14, Mon Jan 27 = Sabbath (Day 15), Tue Feb 11 = Day 1 of the 12th month, and Sabbaths on Feb 18 and 25. The code reproduces it at every continental-US longitude. A noon UT day boundary does not: it puts Day 1 on Feb 12, because that full moon came at 13:53 UT. So the book counts days from local noon.

## Accuracy
Checked against PyEphem:
- **Full and new moons** (Meeus, *Astronomical Algorithms*, ch. 49): within 55 s for 2000–2050. From 1900 to 2100, 1 of 2487 full moons lands on a different day than PyEphem gives; it falls within a minute of high noon.
- **March equinox** (Meeus ch. 27): within 71 s for 2000–2050.
- **High noon** (equation of time, Meeus ch. 28): within 4 s of the sun's meridian transit for 2024–2027.

Most of the error growth away from the 2020s comes from ΔT (TT − UT), which the code holds at 69 s (`Config::deltaTSeconds`).

`double` must be 64-bit, which is true on ESP32, ESP32-S3 and RP2040. **Do not target AVR**: there `double` is 32-bit, and a Julian Date (~2.46e6) stored in a float only resolves to 0.25 day.

## Tests (run on the computer, not the ESP32)
`tests/test_host.cpp` runs the accuracy checks above and the printed-calendar check. It also walks every day of 2024–2033 and checks that days, weeks, months and years follow on correctly. The PyEphem reference data (`tests/ref_*.txt`) is included. `gen_ref.py` regenerates it and needs `pip install ephem`:
```
cd tests
g++ -std=c++17 -O2 -Wall -Wextra -I.. test_host.cpp ../lunar_calendar.cpp -o test_host && ./test_host
```

`tests/preview_screen.cpp` renders the screen layout for several sample days into an image. That lets you check layout changes without a 15 s refresh per try. It builds the real Adafruit GFX code against the small Arduino stand-ins in `tests/host_shim/`. It fails if anything is drawn off the panel:
```
cd tests
GFX=~/Documents/Arduino/libraries/Adafruit_GFX_Library
g++ -std=c++17 -O2 -DARDUINO=100 -Ihost_shim -I"$GFX" -I.. preview_screen.cpp \
    ../lunar_screen.cpp ../lunar_calendar.cpp "$GFX/Adafruit_GFX.cpp" -o preview_screen
./preview_screen preview.bmp && sips -s format png preview.bmp --out preview.png
```
Add `mono` after `preview.bmp` for the MagTag's page.
