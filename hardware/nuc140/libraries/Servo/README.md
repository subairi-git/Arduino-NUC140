# Servo library 0.2.0 — multi-servo + speed (experimental)

For **Nu-LB-NUC140 V2.0 / NUC140VE3CN** on the Arduino-NUC140 core.

## Features
- 4 independent hardware PWM servo channels: **PWM0 PA12, PWM1 PA13, PWM2 PA14, PWM3 PA15** at **50Hz / 20ms**.
- `attach(pin, minUs, maxUs)`, `write(angle)`, `writeMicroseconds(us)`, `read()`, `readMicroseconds()`, `attached()`, `detach()`.
- **NEW**: `write(angle, speedDegPerSec)` ramps in firmware with `update()` called from loop. `speedDegPerSec=0` is immediate. `isMoving()` checks whether the commanded target has been reached.
- `read()` is the commanded logical angle, not servo feedback or measured physical angle.
- Command 0..180 maps linearly to attach pulse endpoints. For `attach(pin,500,2500)`, 90deg=1500us and 120deg=1833us.

## Example
```cpp
#include <Servo.h>
Servo a,b;
void setup(){
  a.attach(PA(15),500,2500);
  b.attach(PA(14),500,2500);
  a.write(90);b.write(90);
  a.write(120,30); // target 120deg, 30 degrees/second
  b.write(120,15);
}
void loop(){
  a.update();
  b.update();
}
```

## Hardware caveats
- Servo signal uses 3.3V digital PWM. Supply servos from an external **properly rated** power supply; connect common GND to the board. **Never feed servo supply voltage into PA12..PA15.**
- `analogWrite(PA(12)..PA(15))` shares these peripherals and cannot be used concurrently with this Servo library. PWM0/1 share one prescaler, PWM2/3 share another.
- One `Servo` object per channel. `attach()` returns 1 if succeeded, 0 if invalid or already owned.
- This release provides **4 simultaneous independent widths**, a single shared 50Hz frequency. It does not implement arbitrary PWM frequencies.
- Smooth control is **nonblocking** but requires frequent `update()` calls for each servo; blocking `delay()` during movement will pause the ramp. PWM continues at the last commanded pulse.
- Speed means target **logical degrees per second**, not measured physical speed; actual motion depends on servo and load.
- `attach` starts at a neutral 1500us (or nearest pulse inside supplied endpoints); this does not command endpoints automatically.
- `write(angle,speed)` works only if `update()` is called in loop. Changing speed or target starts a new ramp from current commanded width.
- Bounds 400..2600us are capability limits, **not verified safe mechanical travel**. User previously observed servo binding around 1000us. Start from 1500us and test only known-good movements, e.g. 90..120deg with 500..2500 mapping, before trying other positions.
- Only PA15 PWM3 has previously passed physical servo validation. PWM0..2 have **not** yet been hardware-validated with servo loads.

## GNU Arm linker compatibility
This version intentionally does **not** register a global C++ destructor for Servo objects. The current NUC140 core uses a minimal bare-metal CRT without full `__cxa_atexit` / `__dso_handle` / `_fini` support. For global or static Servo objects, explicitly call `detach()` if an output must be released; automatic cleanup at process exit is not meaningful on the continuously running microcontroller. This fixes the `_GLOBAL__sub_I_servos` linker errors from global Servo arrays.
