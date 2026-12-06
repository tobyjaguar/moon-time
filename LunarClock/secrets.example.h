// secrets.example.h: copy this file to secrets.h, in this folder, and fill in your WiFi
// network and your location. secrets.h is listed in .gitignore, so none of it is committed.
#pragma once

// WiFi, used only to set the time (NTP). The ESP32-S3 joins 2.4 GHz networks only.
static const char* WIFI_SSID = "your-network-name";
static const char* WIFI_PASS = "your-password";

// Where high noon is observed: your longitude in degrees, east positive (west is negative).
// Each degree moves the day boundary by 4 minutes. Only the longitude is used, not the latitude.
// The example is Denver, Colorado.
static const double LONGITUDE_DEG = -104.98;

// Your time zone as a POSIX TZ string, used only for the civil dates in the footer.
// Examples: "EST5EDT,M3.2.0,M11.1.0" (US Eastern), "CST6CDT,M3.2.0,M11.1.0" (Central),
// "MST7MDT,M3.2.0,M11.1.0" (Mountain), "MST7" (Arizona), "PST8PDT,M3.2.0,M11.1.0" (Pacific),
// "GMT0BST,M3.5.0/1,M10.5.0" (UK).
static const char* LOCAL_TZ = "MST7MDT,M3.2.0,M11.1.0";
