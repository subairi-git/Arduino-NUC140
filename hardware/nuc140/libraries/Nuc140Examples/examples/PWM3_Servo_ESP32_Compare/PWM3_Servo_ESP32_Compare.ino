#include <Arduino.h>
/*
 * NUC140VE3CN / Nu-LB-NUC140 V2.0
 * ESP32Servo-like 50Hz PWM3 servo comparator.
 * PA15 -> servo SIGNAL, external rated servo supply (label DC 4.8..6.8V),
 * NUC140 GND -> servo supply GND.
 *
 * For safety do not automatically sweep into unverified endpoints.
 * Serial commands are angles. Initial allowed range 75..120 degrees;
 * larger physical range should be validated before changing bounds.
 * 0..180 mapping: 500..2500us; 90deg=1500us exactly.
 * UART monitor: 115200 baud.
 *
 * PWM2 PA14 shares PWM2/3 prescaler: do not analogWrite(PA(14),...).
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
// Mathematical 0..180-degree mapping identical to ESP32Servo attach(pin,500,2500).
// This does not establish actual mechanical limits of DSSERVO.
static const uint16_t SERVO_MIN_US=500U;  // ESP32Servo mapping reference
static const uint16_t SERVO_MAX_US=2500U; // ESP32Servo mapping reference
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

static const uint16_t ANGLE_MIN_SAFE=75U;
static const uint16_t ANGLE_MAX_SAFE=120U;
static uint16_t currentUs=1500U;
static uint16_t targetUs=1500U;
static const uint16_t STEP_US=10U;
static uint32_t lastStep=0UL;
static char buf[12];
static uint8_t len=0U;

static uint16_t angleToPulse(uint16_t angle) {
  if(angle>180U)angle=180U;
  return (uint16_t)(500UL+((uint32_t)angle*2000UL+90UL)/180UL);
}
static void setAngle(uint16_t angle) {
  if(angle<ANGLE_MIN_SAFE||angle>ANGLE_MAX_SAFE) {
    Serial.print("REJECT: safe diagnostic angle ");
    Serial.print((int)ANGLE_MIN_SAFE);
    Serial.print("..");
    Serial.println((int)ANGLE_MAX_SAFE);
    return;
  }
  targetUs=angleToPulse(angle);
  Serial.print("TARGET angle=");
  Serial.print((int)angle);
  Serial.print(" deg; PWM=");
  Serial.print((int)targetUs);
  Serial.println(" us; frame=20000 us");
}
static void parseCommand(const char* s) {
  if(s[0]=='?' && s[1]=='\0') {
    Serial.println("Type a target angle (75..120) and press Enter.");
    Serial.println("c = return to 90deg; s = stop/hold current PWM.");
    return;
  }
  if(s[0]=='c'&&s[1]=='\0') {setAngle(90U);return;}
  if(s[0]=='s'&&s[1]=='\0') {
    targetUs=currentUs;
    Serial.println("HOLD current PWM");
    return;
  }
  if(s[0]=='\0')return;
  uint32_t a=0UL;
  for(uint8_t i=0;s[i]!='\0';++i) {
    if(s[i]<'0'||s[i]>'9') {
      Serial.println("Bad command; enter ? for help");
      return;
    }
    a=a*10UL+(uint32_t)(s[i]-'0');
    if(a>180UL) {
      Serial.println("REJECT: 0..180 degrees only");
      return;
    }
  }
  setAngle((uint16_t)a);
}
void setup() {
  Serial.begin(115200);
  if(!servoBegin()) {
    Serial.println("PWM3 initialization FAILED");
    return;
  }
  currentUs=targetUs=1500U;
  servoWriteMicroseconds(currentUs);
  lastStep=millis();
  Serial.println("NUC140 servo comparator: PWM3 PA15, 50Hz, 20ms frame.");
  Serial.println("ESP32Servo map: attach(pin,500,2500), angles 0..180.");
  Serial.println("Safety-limited test: 75..120 degrees. Start=90deg, 1500us.");
  Serial.println("Send 90, 100, 110, 120, c, s, or ? then Enter.");
}
void loop() {
  if(!servoAttached)return;
  while(Serial.available()>0) {
    const char c=(char)Serial.read();
    if(c=='\r'||c=='\n') {
      buf[len]='\0';
      parseCommand(buf);
      len=0U;
    } else if(len+1U<sizeof(buf)) {
      buf[len++]=c;
    } else {
      len=0U;
      Serial.println("Input too long");
    }
  }
  const uint32_t now=millis();
  if((uint32_t)(now-lastStep)<20UL)return;
  lastStep=now;
  if(currentUs<targetUs) {
    const uint16_t gap=(uint16_t)(targetUs-currentUs);
    currentUs+=(gap>STEP_US?STEP_US:gap);
  } else if(currentUs>targetUs) {
    const uint16_t gap=(uint16_t)(currentUs-targetUs);
    currentUs-=(gap>STEP_US?STEP_US:gap);
  } else return;
  servoWriteMicroseconds(currentUs);
  if(currentUs==targetUs) {
    Serial.print("ARRIVED: HIGH=");
    Serial.print((int)currentUs);
    Serial.println("us PERIOD=20000us (configured)");
  }
}
