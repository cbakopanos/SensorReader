// Fake Arduino functions, so the programs can be tested on a computer without an ESP32

#pragma once

#include <math.h>
#include <stdint.h>
#include <string.h>

#define HIGH 1
#define LOW 0
#define OUTPUT 1

// The tests set and read these values
inline unsigned long fakeMillis = 0;
inline int fakeAnalogValue = 0;
inline int fakePins[40] = {};

inline unsigned long millis() { return fakeMillis; }
inline void delay(unsigned long ms) { fakeMillis += ms; }
inline void pinMode(int, int) {}
inline void digitalWrite(int pin, int value) { fakePins[pin] = value; }
inline int analogRead(int) { return fakeAnalogValue; }

struct FakeSerial
{
  void begin(unsigned long) {}
  template <typename T> void print(T) {}
  template <typename T> void println(T) {}
};
inline FakeSerial Serial;

// The cloud task is never started in the tests
inline int xTaskCreatePinnedToCore(void (*)(void *), const char *, int, void *, int, void *, int) { return 1; }
