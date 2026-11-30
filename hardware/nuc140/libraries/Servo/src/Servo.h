#pragma once
#include <stdint.h>

// Single-channel hardware PWM servo driver for Nu-LB-NUC140 V2.0.
// Output PA15/PWM3 only; fixed 50Hz (20ms). No timer interrupts.
// Not compatible with simultaneous analogWrite(PA(14)) or analogWrite(PA(15)).
// Uses Arduino Servo-style 0..180-degree mapping between the supplied
// attach() pulse endpoints. These are COMMAND angles, not encoder readings.
class Servo {
public:
  Servo();
  // Returns 1 on success, 0 on invalid pin, pulse range or occupied PWM3.
  uint8_t attach(int pin);
  uint8_t attach(int pin, int minUs, int maxUs);
  void detach();
  bool attached() const;
  void write(int angle);                    // 0..180 degrees
  void writeMicroseconds(int pulseUs);      // clamped to attach limits
  int read() const;                         // commanded logical angle
  int readMicroseconds() const;             // current commanded HIGH width
private:
  bool active_;
  uint16_t minUs_;
  uint16_t maxUs_;
  uint16_t pulseUs_;
};
