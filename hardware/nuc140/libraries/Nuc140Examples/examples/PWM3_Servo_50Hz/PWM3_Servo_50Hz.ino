#include <Arduino.h>
/*
 * Nu-LB-NUC140 V2.0 (NUC140VE3CN): RC servo using TRUE hardware PWM3.
 *
 * Signal: PA15 / PWM3. Servo power from suitable EXTERNAL supply;
 * connect supply GND to NUC140 GND. GPIO cannot power a servo.
 * This standalone example configures PWM3 at 50Hz (20ms period),
 * and outputs user-calibratable servo pulses, initially CENTERED at 1500us.
 * Smooth 1-degree interpolation every 20 ms avoids sudden angle jumps.
 *
 * IMPORTANT: PWM2 (PA14) shares the PWM2/3 prescaler with PWM3.
 * Do not call analogWrite(PA(14),...) or analogWrite(PA(15),...)
 * while this example owns PWM3. analogWrite() assumes 1kHz.
 * This example is experimental and still needs physical servo testing.
 */
#define REG32(a) (*(volatile uint32_t *)(a))
static const uint32_t PROTECT=0x50000100UL;
static const uint32_t GPA_MFP=0x50000030UL;
static const uint32_t ALT_MFP=0x50000050UL;
static const uint32_t APBCLK=0x50000208UL;
static const uint32_t CLKSEL1=0x50000214UL;
static const uint32_t CLKSEL2=0x5000021CUL;
static const uint32_t PWM_BASE=0x40040000UL;
static const uint32_t PPR=PWM_BASE+0x00UL;
static const uint32_t CSR=PWM_BASE+0x04UL;
static const uint32_t PCR=PWM_BASE+0x08UL;
static const uint32_t CNR3=PWM_BASE+0x0CUL+12UL*3UL;
static const uint32_t CMR3=PWM_BASE+0x10UL+12UL*3UL;
static const uint32_t POE=PWM_BASE+0x7CUL;

// Core HCLK: 22,118,400 Hz, PWM3 source HCLK,
// PPR CP23=7 => /8, CSR PWM3=0 => /2, tick=1,382,400Hz.
// 50 Hz frame => 27648 ticks, within 16-bit CNR register range.
static const uint32_t PERIOD_TICKS=27648UL;
// Calibrate for your specific servo. First test with NO mechanical load.
// This servo is reported to have 270-degree travel. Begin conservatively.
// Datasheets of SIMILAR DS-series servos may specify 500..2500us,
// but DS2335-specific limits are NOT verified. Do not assume extremes are safe.
static const uint16_t SERVO_MIN_US=900U;  // example calibration; not universal
static const uint16_t SERVO_MAX_US=2100U; // example calibration; not universal
static bool servoAttached=false;
static bool unlockRegisters() {
  REG32(PROTECT)=0x59UL;REG32(PROTECT)=0x16UL;REG32(PROTECT)=0x88UL;
  return (REG32(PROTECT)&1UL)!=0;
}
static void lockRegisters() {REG32(PROTECT)=0UL;}

static void servoWriteMicroseconds(uint16_t us) {
  if(!servoAttached)return;
  if(us<SERVO_MIN_US)us=SERVO_MIN_US;
  if(us>SERVO_MAX_US)us=SERVO_MAX_US;
  // Width in PWM input ticks, with integer rounding.
  const uint32_t ticks=((uint32_t)us*13824UL+5000UL)/10000UL;
  REG32(CMR3)=ticks-1UL;
}
static bool servoBegin() {
  // PWM3 on PA15. Start in a neutral, stationary position.
  pinMode(PA(15),OUTPUT);
  digitalWrite(PA(15),LOW);
  if(!unlockRegisters())return false;
  REG32(APBCLK)|=(1UL<<21); // PWM2/3 module clock
  REG32(CLKSEL1)=(REG32(CLKSEL1)&~(3UL<<30))|(2UL<<30);
  REG32(CLKSEL2)&=~(1UL<<9); // PWM3 clock = HCLK
  // PA15 PWM3 function; clear conflicting I2S MCLK option.
  REG32(ALT_MFP)&=~((1UL<<11)|(1UL<<9));
  // Avoid accidental pulse before PERIOD/CMR setup.
  REG32(POE)&=~(1UL<<3);
  REG32(PCR)&=~(1UL<<24);
  // PWM2/3 shared prescaler is intentionally set for 50Hz PWM3.
  REG32(PPR)=(REG32(PPR)&~0xFF00UL)|0x0700UL;
  REG32(CSR)&=~(7UL<<12); // PWM3 clock divider /2
  REG32(PCR)=(REG32(PCR)&~((7UL<<25)|(1UL<<31)))|(1UL<<27);
  REG32(CNR3)=PERIOD_TICKS-1UL;
  REG32(CMR3)=2074UL; // 1500us = 2073.6 ticks, index 0-based
  REG32(GPA_MFP)|=(1UL<<15);
  REG32(POE)|=(1UL<<3);
  REG32(PCR)|=(1UL<<24);
  lockRegisters();
  servoAttached=true;
  return true;
}
static void servoWriteAngle(uint16_t angle) {
  if(angle>270U)angle=270U;
  const uint32_t range=(uint32_t)SERVO_MAX_US-SERVO_MIN_US;
  servoWriteMicroseconds((uint16_t)(SERVO_MIN_US + ((uint32_t)angle*range+135UL)/270UL));
}

// Set SPEED_STEP_MS larger to slow the servo and reduce abrupt movement.
// One small step per 20 ms matches the 50Hz servo control frame.
static const uint32_t SPEED_STEP_MS=20UL;
static const uint32_t HOLD_AT_TARGET_MS=500UL;
// Conservative internal sweep first, avoiding unverified mechanical endpoints.
static const uint16_t targets[]={0,90};
static uint8_t targetIndex=0;
static int currentAngle=90; // Start at the second test position
static uint32_t lastStep=0;
static uint32_t arrivedAt=0;
static bool resting=false;

void setup() {
  Serial.begin(115200);
  if(!servoBegin()){
    Serial.println("PWM3 SERVO INIT FAIL");
    return;
  }
  servoWriteAngle((uint16_t)currentAngle);
  lastStep=millis();
  Serial.println("NUC140 PWM3 SERVO SMOOTH: PA15, 50Hz, 1500us center");
  Serial.println("2-position verification: 90 -> 0 -> 90 -> 0 ... (270-degree scale)");
  Serial.print("Servo pulse range us: ");
  Serial.print((int)SERVO_MIN_US);
  Serial.print("..");
  Serial.println((int)SERVO_MAX_US);
  Serial.println("Each command increments 1 degree/20ms; pulse range is conservative.");
  Serial.println("0 deg is an endpoint command. Test without load; stop immediately if straining or hitting an end stop.");
}

void loop() {
  if(!servoAttached)return;
  const uint32_t now=millis();
  if(resting) {
    if((uint32_t)(now-arrivedAt) < HOLD_AT_TARGET_MS) return;
    resting=false;
    targetIndex=(uint8_t)((targetIndex+1U)%2U);
    lastStep=now;
  }
  if((uint32_t)(now-lastStep)<SPEED_STEP_MS) return;
  lastStep=now;
  const int target=targets[targetIndex];
  if(currentAngle<target) ++currentAngle;
  else if(currentAngle>target) --currentAngle;
  servoWriteAngle((uint16_t)currentAngle);
  if(currentAngle==target) {
    resting=true;
    arrivedAt=now;
    Serial.print("Arrived at ");
    Serial.print(currentAngle);
    Serial.println(" degrees");
  }
}
