#include <Servo.h>

// Connect servo signals PA12, PA13, PA14, PA15 (PWM0..PWM3).
// Each servo needs properly rated external servo supply with a common GND.
// Test first without load. Do not drive into mechanical end stops.
// Range of logical command angles 90..120 is previously validated on PA15;
// other outputs are not yet validated on physical hardware.
//
// Speed parameter is degrees/second. Call update() for every servo in loop.
// PWM output remains hardware-driven between updates (no timer ISR).
Servo servos[4];
static const uint8_t kPins[4]={PA(12),PA(13),PA(14),PA(15)};
static const uint8_t kSpeeds[4]={15,30,45,60};
static bool ready=false;
static bool targetHigh=false;

void setup() {
  Serial.begin(115200); // UART0 PB0 RX, PB1 TX; not J3 USB CDC
  for(uint8_t i=0;i<4;i++) {
    if(!servos[i].attach(kPins[i],500,2500)) {
      Serial.print("Servo attach failed: channel ");
      Serial.println((int)i);
      for(uint8_t j=0;j<i;j++)servos[j].detach();
      return;
    }
    servos[i].write(90);
  }
  ready=true;
  Serial.println("4-servo PWM0..3 attached at 50Hz; 90deg -> 120deg");
}
void loop() {
  if(!ready)return;
  for(uint8_t i=0;i<4;i++)servos[i].update();
  bool moving=false;
  for(uint8_t i=0;i<4;i++)if(servos[i].isMoving())moving=true;
  static uint32_t waitStartMs=0;
  if(moving) {
    waitStartMs=millis();
    return;
  }
  if((uint32_t)(millis()-waitStartMs)<2000UL)return;
  targetHigh=!targetHigh;
  for(uint8_t i=0;i<4;i++)
    servos[i].write(targetHigh?120:90,kSpeeds[i]);
  waitStartMs=millis();
  Serial.println(targetHigh?"Move to 120deg":"Move to 90deg");
}
