#pragma once
#include <stdint.h>

// NUC140 PWM0..PWM3 hardware servo outputs: PA12, PA13, PA14, PA15.
// Independent pulse width per channel, common 50Hz (20ms) frame.
// Supports up to four servos, one per PWM channel.
// PWM0/1 and PWM2/3 share PWM prescalers. Do not mix analogWrite
// on PA12..PA15 while Servo owns any channel.
//
// write(angle)                 : immediate command
// write(angle, speedDegPerSec) : nonblocking ramp, call update() in loop
// writeMicroseconds(us)        : immediate direct pulse
// read() and readMicroseconds() report COMMANDED output, not feedback.
class Servo {
 public:
  Servo();
  ~Servo();
  Servo(const Servo&)=delete;
  Servo& operator=(const Servo&)=delete;
  // 1=success; 0=invalid/occupied pin, invalid bounds, or init failed.
  uint8_t attach(int pin);
  uint8_t attach(int pin,int minUs,int maxUs);
  void detach();
  bool attached() const;
  void write(int angle);
  void write(int angle,uint8_t speedDegPerSec);
  void writeMicroseconds(int pulseUs);
  int read() const;
  int readMicroseconds() const;
  bool isMoving() const;
  void update(); // call frequently from loop() for speed-controlled movement

 private:
  bool active_;
  uint8_t channel_;
  uint8_t speedDegPerSec_;
  uint16_t minUs_;
  uint16_t maxUs_;
  uint16_t pulseUs_;
  uint16_t targetUs_;
  uint32_t lastUpdateMs_;
  uint32_t speedAccumulator_; // fraction in units of (degree*us)/second
};
