# moon-time

An e-ink desk calendar, on an Adafruit MagTag or an ESP32-S3 with an e-ink breakout, that keeps the "True New Moon" calendar. The full moon begins each month, Sabbaths fall on Days 8, 15, 22 and 29, and each day begins at high noon.

- [`LunarClock/`](LunarClock/): the calendar clock. Start with its [README](LunarClock/README.md) for the hardware, the calendar rules and how to upload.
- [`EinkTest/`](EinkTest/) and [`EinkRawTest/`](EinkRawTest/): test pages for the 2.9" tri-color e-ink panel.

Before uploading, copy `LunarClock/secrets.example.h` to `LunarClock/secrets.h` and fill in your WiFi network, longitude and time zone. Git ignores `secrets.h`.

## License

GPL-3.0: see [LICENSE](LICENSE). GxEPD2, the display library the clock uses on the ESP32-S3, is GPL-3.0 as well.
