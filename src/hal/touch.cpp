#include "hal/touch.h"

#include <Arduino.h>

#include "hal/pins.h"

namespace {

constexpr int NOBODY = 100;  // with less, the position means nothing and isn't read

void clock_bit() {
  digitalWrite(pin::TOUCH_CLK, HIGH);
  delayMicroseconds(1);
  digitalWrite(pin::TOUCH_CLK, LOW);
}

// Sends a command and reads its 12-bit answer, at less than 1 MHz (the chip takes 2).
int ask(uint8_t command) {
  for (int i = 7; i >= 0; i--) {
    digitalWrite(pin::TOUCH_MOSI, command >> i & 1);
    clock_bit();
  }
  digitalWrite(pin::TOUCH_MOSI, LOW);
  // One bit while it is busy, the 12 bits, and 3 zeros. They change as the clock falls.
  int value = 0;
  for (int i = 0; i < 16; i++) {
    digitalWrite(pin::TOUCH_CLK, HIGH);
    delayMicroseconds(1);
    value = value << 1 | digitalRead(pin::TOUCH_MISO);
    digitalWrite(pin::TOUCH_CLK, LOW);
  }
  return value >> 3 & 4095;
}

int pressure() {
  const int z1 = ask(0xB0), z2 = ask(0xC0);
  return touch_pressure(z1, z2);
}

int position(uint8_t command) {
  ask(command);  // the first one after another measurement is noisy
  const int a = ask(command), b = ask(command), c = ask(command);
  return max(min(a, b), min(max(a, b), c));
}

}  // namespace

void touch_begin() {
  pinMode(pin::TOUCH_CS, OUTPUT);
  digitalWrite(pin::TOUCH_CS, HIGH);
  pinMode(pin::TOUCH_CLK, OUTPUT);
  pinMode(pin::TOUCH_MOSI, OUTPUT);
  pinMode(pin::TOUCH_MISO, INPUT);
}

TouchSample touch_read() {
  digitalWrite(pin::TOUCH_CLK, LOW);
  digitalWrite(pin::TOUCH_CS, LOW);
  TouchSample s = {pressure(), 0, 0};
  if (s.pressure >= NOBODY) {
    s.x = position(0x90);
    s.y = position(0xD0);
    // The finger may have left in between, or be about to land.
    s.pressure = min(s.pressure, pressure());
  }
  digitalWrite(pin::TOUCH_CS, HIGH);
  return s;
}
