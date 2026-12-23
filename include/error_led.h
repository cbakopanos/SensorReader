// Red error LED, connected the same way on both nodes
// Blinking = this node has a fault
// Steady   = this node seems fine, but the other side does not answer or send

#pragma once

#include <Arduino.h>

const int ERROR_LED_PIN = 25;
const unsigned long SLOW_BLINK = 1000;       // ms per blink
const unsigned long FAST_BLINK = 500;        // ms per blink

enum class ErrorLed
{
  Off,           // no problem found
  Steady,        // the other side does not answer or send
  FastBlink,     // CAN fault in this node
  SlowBlink      // temperature sensor broken
};

// Call this in every loop. It does not wait, so the rest of the program keeps running.
inline void updateErrorLed(ErrorLed state)
{
  bool on = state == ErrorLed::Steady;
  if (state == ErrorLed::FastBlink)
  {
    on = millis() % FAST_BLINK < FAST_BLINK / 2;
  }
  else if (state == ErrorLed::SlowBlink)
  {
    on = millis() % SLOW_BLINK < SLOW_BLINK / 2;
  }
  digitalWrite(ERROR_LED_PIN, on ? HIGH : LOW);
}
