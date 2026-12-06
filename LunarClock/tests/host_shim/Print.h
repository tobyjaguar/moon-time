// Just enough of Arduino's Print/String for Adafruit_GFX on a desktop.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

class __FlashStringHelper;

class String {
 public:
  String(const char* s = "") : s_(s) {}
  const char* c_str() const { return s_; }
  unsigned length() const { return (unsigned)strlen(s_); }
 private:
  const char* s_;
};

class Print {
 public:
  virtual ~Print() {}
  virtual size_t write(uint8_t c) = 0;
  virtual size_t write(const uint8_t* b, size_t n) {
    size_t k = 0;
    while (n--) k += write(*b++);
    return k;
  }
  size_t write(const char* s) { return write((const uint8_t*)s, strlen(s)); }
  size_t print(const char* s) { return write(s); }
  size_t print(char c) { return write((uint8_t)c); }
  size_t print(long v) { char b[24]; snprintf(b, sizeof b, "%ld", v); return write(b); }
  size_t print(int v) { return print((long)v); }
  size_t print(unsigned v) { return print((long)v); }
  size_t println(const char* s = "") { return write(s) + write("\n"); }
};
