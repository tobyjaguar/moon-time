// Minimal Arduino stand-in so Adafruit_GFX and lunar_screen compile on a desktop
// (used only by tests/preview_screen.cpp, never by the ESP32 build).
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "Print.h"

#define PROGMEM
typedef bool boolean;
typedef uint8_t byte;
inline void yield() {}
#define radians(deg) ((deg) * 0.017453292519943295)
