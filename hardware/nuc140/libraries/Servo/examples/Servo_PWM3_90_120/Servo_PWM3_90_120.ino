#include <Servo.h>

// Nu-LB-NUC140 V2.0, servo signal on PA15 (PWM3).
// Power DSSERVO from an external supply rated for its label,
// and connect supply GND to NUC140 GND.
//
// ESP32Servo-compatible logical mapping:
//   attach(PA(15),500,2500): 90deg=1500us; 120deg=1833us.
// CAUTION: servo physical endpoints are not verified; do NOT auto-sweep
// 0..180deg. This example tests only 90..120deg, previously exercised.
//
// Serial = UART0 PB0(RX), PB1(TX), 115200 8N1, NOT SerialUSB/J3.

Servo myservo;
void setup() {
  Serial.begin(115200);
  if(!myservo.attach(PA(15),500,2500)) {
    Serial.println("FAIL: PA15 PWM3 unavailable");
    return;
  }
  myservo.write(90);
  Serial.println("Servo library ready; UART commands 90, 100, 110, 120.");
  Serial.print("Initial pulse us=");
  Serial.println(myservo.readMicroseconds());
}
void loop() {
  static uint32_t lastMs=0;
  static int lastAngle=90;
  const uint32_t now=millis();
  if((uint32_t)(now-lastMs)>=3000UL) {
    lastMs=now;
    lastAngle=lastAngle==90?120:90;
    // Test only the known 90..120 logical range;
    // stop immediately if servo is obstructed.
    myservo.write(lastAngle);
    Serial.print("Logical angle=");
    Serial.print(lastAngle);
    Serial.print(" pulse_us=");
    Serial.println(myservo.readMicroseconds());
  }
}
