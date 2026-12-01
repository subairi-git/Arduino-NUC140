# Arduino NUC140 v0.1.7 — Four-channel Servo PWM & C++ linker compatibility

Experimental community Arduino Core for **Nu-LB-NUC140 V2.0 (NUC140VE3CN)**.

## New features
- Bundled **Servo library v0.2.0** with up to **four concurrent independent 50Hz / 20ms PWM channels**:
  - PWM0 = PA12; PWM1 = PA13; PWM2 = PA14; PWM3 = PA15.
- Arduino-style Servo commands: `attach(pin,minUs,maxUs)`, `write(angle)`, `writeMicroseconds(us)`, `read()`, `readMicroseconds()`, `detach()`.
- **Nonblocking smooth movement:** `write(angle,speedDegPerSec)`, `update()`, and `isMoving()`.
- Dedicated examples: `Servo_PWM3_90_120` and `MultiServo_Smooth_4Channels`.
- NUC140 core bare-metal C++ linker fix for `__dso_handle` / `_fini` symbols (GNU Arm embedded toolchains), avoiding earlier undefined-symbol link failures.
- Servo calibration, PWM3 and Timer0 input capture experimental examples and documentation.

## Hardware verification (1 December 2026)
User confirmed four simultaneous PWM servo outputs on a real Nu-LB-NUC140 V2.0 board function correctly with installed multi-servo library.
Earlier tests established UART control and measured PWM3 50Hz/20ms and pulse width. With mapping 500..2500us:
- 90deg: 1500us
- 120deg: 1833us
- Actual servo movement between these two commands: approximately 30deg.

This does **not** validate full 0..180 physical travel, long-term reliability, motor load, or all other board features.

## Compatibility and constraints
- Independent PWM width, shared 50Hz frequency. `analogWrite` on PA12..PA15 must not run concurrently with Servo control.
- Speed is in *logical command degrees per second*; actual physical speed varies with servo/load.
- Call `update()` frequently for speed-controlled motion.
- **Servo power**: use separate power supply appropriate to servo rating, with common ground. Never feed servo power into GPIO pins.
- 500..2500us is a logical mapping setting **not proof of safe endpoints**; initially test within known safe angles.
- UART `Serial` uses PB0 RX / PB1 TX, not USB CDC.
- Experimental `SerialUSB` USB CDC remains **opt-in**, requiring authorized VID/PID; the public package keeps IDs disabled by default. Do not distribute unlicensed identifiers.

## Boards Manager
Additional Boards Manager URL:

https://raw.githubusercontent.com/subairi-git/Arduino-NUC140/main/package_nuc140_index.json

Select **Nuvoton NUC140 (Experimental) v0.1.7** then **Nu-LB-NUC140 V2.0 (NUC140VE3CN)**. Nu-Link Command Tool is required separately for uploading on Windows. Old versions remain selectable.

## Notes for users upgrading from locally installed ZIP libraries
Arduino IDE may select `Documents/Arduino/libraries/Servo` ahead of the Servo library bundled with the board core. If compile output reports `Using library Servo at version 0.1.0`, relocate the old local Servo folder out of the Arduino libraries directory and restart Arduino IDE.

Source: https://github.com/subairi-git/Arduino-NUC140
