#include <Arduino.h>
/*
 * Nu-LB-NUC140 V2.0 (NUC140VE3CN): RC servo using TRUE hardware PWM3.
 *
 * Signal: PA15 / PWM3. Servo power from suitable EXTERNAL supply;
 * connect supply GND to NUC140 GND. GPIO cannot power a servo.
 * This standalone example configures PWM3 at 50Hz (20ms period),
 * and outputs user-calibratable servo pulses, initially CENTERED at 1500us.
 * This variant measures the real output using Timer0 input capture on PB15.
 * WIRE PA15 (PWM3 OUT) -> PB15 (T0EX IN), 3.3V signal only.
 * This test does NOT control a servo mechanically; connect only MCU pins.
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
/*
 * Timer0 hardware capture on PB15/T0EX.
 * Uses polling of the latched TCAP capture register, not a GPIO edge
 * interrupt, and measures both edges. Avoid blocking in loop().
 * Timer0 is dedicated to this measurement; timerBegin(0) must NOT run.
 */
static const uint32_t SYS_ALT_MFP=0x50000050UL;
static const uint32_t SYS_GPB_MFP=0x50000034UL;
static const uint32_t TIM0=0x40010000UL;
static const uint32_t TCSR=TIM0+0x00UL;
static const uint32_t TCMPR=TIM0+0x04UL;
static const uint32_t TISR=TIM0+0x08UL;
static const uint32_t TCAP=TIM0+0x10UL;
static const uint32_t TEXCON=TIM0+0x14UL;
static const uint32_t TEXISR=TIM0+0x18UL;
static const uint32_t TIMER_TICKS_HZ=921600UL; // 22,118,400 / (23+1)
static uint32_t lastRise=0;
static uint32_t highTicks=0;
static uint32_t periodTicks=0;
static bool haveRise=false;
static bool haveWidth=false;
static bool havePeriod=false;
static uint32_t events=0;
static uint32_t rawHighSamples=0;
static uint32_t rawLowSamples=0;

static bool captureBegin() {
  // Inputs are 3.3V-level, no pullup required.
  pinMode(PB(15), INPUT);
  if(!unlockRegisters()) return false;
  REG32(APBCLK)|=(1UL<<2); // Timer0 peripheral clock
  REG32(CLKSEL1)=(REG32(CLKSEL1)&~(7UL<<8))|(7UL<<8); // HIRC
  // PB15 T0EX requires BOTH bits: ALT_MFP[24]=1 and GPB_MFP[15]=1.
  // With only ALT_MFP[24] set, the pin can remain GPIO and EDGES stays 0.
  REG32(SYS_ALT_MFP)|=(1UL<<24);
  REG32(SYS_GPB_MFP)|=(1UL<<15);
  lockRegisters();
  REG32(TCSR)=0UL;  // Stop; disable timer interrupt.
  REG32(TCMPR)=0xFFFFFFUL; // 24-bit continuous counter range
  REG32(TISR)=1UL;
  REG32(TEXCON)=0UL;
  REG32(TEXISR)=1UL;
  // Prescaler 23 (/24), continuous mode 3, reset counter, start.
  REG32(TCSR)=(3UL<<27)|23UL|(1UL<<26);
  REG32(TCSR)=(3UL<<27)|23UL;
  // TEX_EDGE=2 (both rising and falling); TEXEN=1.
  // Hardware latches TCAP on each T0EX edge.
  REG32(TEXCON)=(2UL<<1)|(1UL<<3);
  REG32(TCSR)|=(1UL<<30);  // CEN
  return true;
}

static uint32_t deltaTicks(uint32_t later,uint32_t earlier) {
  // 24-bit timer, counts wrap at 0xFFFFFF.
  return (later-earlier)&0xFFFFFFUL;
}
static uint32_t ticksToUs(uint32_t ticks) {
  // Exact integer conversion: ticks / 921600 * 1000000 = ticks*125/115.2.
  return (uint32_t)(((uint64_t)ticks*1000000ULL+TIMER_TICKS_HZ/2U)/
                    TIMER_TICKS_HZ);
}
static void capturePoll() {
  if((REG32(TEXISR)&1UL)==0) return;
  const uint32_t captured=REG32(TCAP)&0xFFFFFFUL;
  REG32(TEXISR)=1UL;  // W1C capture flag
  const bool levelHigh=(digitalRead(PB(15))==HIGH);
  ++events;
  if(levelHigh) {
    if(haveRise) {
      periodTicks=deltaTicks(captured,lastRise);
      havePeriod=true;
    }
    lastRise=captured;
    haveRise=true;
  } else if(haveRise) {
    highTicks=deltaTicks(captured,lastRise);
    haveWidth=true;
  }
}

static const uint16_t pulses[]={1500U,1600U,1700U};
static uint8_t testIndex=0;
static uint32_t lastChange=0;
static uint32_t lastReport=0;

void setup() {
  Serial.begin(115200);
  if(!servoBegin() || !captureBegin()) {
    Serial.println("PWM3/TIMER0 CAPTURE INIT FAILED");
    return;
  }
  servoWriteMicroseconds(pulses[testIndex]);
  lastChange=lastReport=millis();
  Serial.println("NUC140 PWM3 PA15 -> PB15 T0EX capture test");
  Serial.println("PWM3=50Hz, Timer0 capture clock=921600Hz");
  Serial.println("Safe test pulses: 1500, 1600, 1700 us");
  Serial.println("NO external 5V/12V to either GPIO pin.");
}

void loop() {
  if(!servoAttached) return;
  capturePoll();
  if(digitalRead(PB(15))==HIGH) ++rawHighSamples;
  else ++rawLowSamples;
  const uint32_t now=millis();
  if((uint32_t)(now-lastChange)>=5000UL) {
    lastChange=now;
    testIndex=(uint8_t)((testIndex+1U)%3U);
    servoWriteMicroseconds(pulses[testIndex]);
    Serial.print("CMD_us=");Serial.println((int)pulses[testIndex]);
  }
  if((uint32_t)(now-lastReport)>=1000UL) {
    lastReport=now;
    Serial.print("CMD_us=");Serial.print((int)pulses[testIndex]);
    Serial.print(" HIGH_us=");
    if(haveWidth)Serial.print((unsigned long)ticksToUs(highTicks));
    else Serial.print("N/A");
    Serial.print(" PERIOD_us=");
    if(havePeriod)Serial.print((unsigned long)ticksToUs(periodTicks));
    else Serial.print("N/A");
    Serial.print(" EDGES=");
    Serial.print((unsigned long)events);
    Serial.print(" GPIO_H=");Serial.print((unsigned long)rawHighSamples);
    Serial.print(" GPIO_L=");Serial.print((unsigned long)rawLowSamples);
    Serial.print(" GPB_MFP=0x");Serial.print((unsigned long)REG32(SYS_GPB_MFP),16);
    Serial.print(" ALT_MFP=0x");Serial.print((unsigned long)REG32(SYS_ALT_MFP),16);
    Serial.print(" TEXCON=0x");Serial.print((unsigned long)REG32(TEXCON),16);
    Serial.print(" TCSR=0x");Serial.print((unsigned long)REG32(TCSR),16);
    Serial.println();
    rawHighSamples=rawLowSamples=0;
  }
}
