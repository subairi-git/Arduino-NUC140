# Servo library for Arduino-NUC140

Experimental single-channel servo library for **Nu-LB-NUC140 V2.0 / NUC140VE3CN**.

## Hardware
- Signal pin: **PA15 / PWM3** (50Hz, 20ms period).
- Servo requires a **separate rated power supply**. Connect servo supply GND to NUC140 GND. **Never apply servo 5V/6V power to PA15.**
- PWM2 PA14 shares the PWM2/3 prescaler: do not use `analogWrite(PA(14),...)` alongside the library. Likewise avoid `analogWrite(PA(15),...)`.
- One Servo instance can own PWM3 at a time. `attach` returns `1` on success, `0` on failure.

## API
```cpp
#include <Servo.h>
Servo servo;
servo.attach(PA(15), 500, 2500);
servo.write(90);                 // 1500us
servo.write(120);                // 1833us
servo.writeMicroseconds(1600);   // direct pulse
int logicalAngle=servo.read();   // derived from commanded pulse; NOT a measured angle
int pulse=servo.readMicroseconds();
servo.detach();
```
Defaults for `attach(PA(15))`: 544..2400us. Explicit limits must be within 400..2600us, with min less than max.

`write(angle)` is **0..180 logical degrees**, mapped linearly between the `attach` pulse endpoints. This is intended to match the common Arduino Servo / ESP32Servo control convention; it **does not measure or guarantee physical travel**.

**Safety**: the servo tested previously appeared to bind around 1000us when driven from NUC140. Start at 1500us; test only previously verified small movements (e.g. commands 90..120 with 500..2500 mapping) before any wider range. Do not drive into a mechanical stop. The 500..2500 bounds define mapping; they do not command endpoints on attach.

## Limitations
- Experimental and board-specific; hardware bench validation pending.
- No multiple servos or arbitrary pins; only one independent PWM3 channel.
- No built-in speed ramp; sketch can update `writeMicroseconds()` gradually.
- Changing timer/PWM registers from other sketches may disturb output.
