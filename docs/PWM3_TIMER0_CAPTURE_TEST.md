# PWM3 to Timer0 capture loopback (Nu-LB-NUC140 V2.0)

This diagnostic is designed to test the **actual high pulse width** output by the Arduino NUC140 core, independent of servo mechanics.

## Wiring

Power OFF before wiring. Jumper **PA15 (PWM3 output) -> PB15 (T0EX Timer0 external capture input)**. Both signals are native 3.3V logic, no servo power to either pin. GND is already common because both pins are on the same board. The servo may be disconnected during this diagnostic; do not attach any motor to the jumper.

**No 5V or 12V applied to PA15 or PB15.** Do not bridge 5V and output pins.

## Signals

- PWM3 on PA15, 50Hz, expected period ~20000us; commanded widths cycle **1500, 1600, 1700us**, changing each 5s.
- Timer0 captured via PB15/T0EX, capture on both edges, prescaled HIRC 22.1184MHz /24 = 921600 ticks/s. TCAP is a hardware-latched timestamp; the main loop polls TEXISR, so avoid slow serial processing or delays that could miss edges.
- Output on UART Serial 115200: `CMD_us=1500 HIGH_us=... PERIOD_us=... EDGES=...`.

## Limits

- This is **not an oscilloscope**. If polling misses a narrow pulse, or Timer0 capture overruns, the printed widths may be invalid. Look for consistent data and use a scope or logic analyzer if possible.
- Timer0 is occupied by measurement and must not be allocated by `timerBegin(0,...)` at the same time.
- PB15 must not be simultaneously used for a button external interrupt.
- PWM3 PA15 and PWM2 PA14 share prescaler; do not use `analogWrite(PA(14),...)` alongside this sketch.
- Output has not yet been validated on physical hardware; compile validation is only a preliminary check.
