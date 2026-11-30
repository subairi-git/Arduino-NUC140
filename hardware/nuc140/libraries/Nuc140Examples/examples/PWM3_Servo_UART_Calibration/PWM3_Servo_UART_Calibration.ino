#include <Arduino.h>
/*
 * Nu-LB-NUC140 V2.0 (NUC140VE3CN): RC servo using TRUE hardware PWM3.
 *
 * Signal: PA15 / PWM3. Servo power from suitable EXTERNAL supply;
 * connect supply GND to NUC140 GND. GPIO cannot power a servo.
 * This standalone example configures PWM3 at 50Hz (20ms period),
 * and outputs user-selected servo pulses, initially 1500us.
 * Interactive UART calibration: no automatic sweep or endpoint commands.
 *
 * IMPORTANT: PWM2 (PA14) shares the PWM2/3 prescaler with PWM3.
 * Do not call analogWrite(PA(14),...) or analogWrite(PA(15),...)
 * while this example owns PWM3. analogWrite() assumes 1kHz.
 * This example is experimental and uses user-controlled small steps.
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
static const uint16_t SERVO_MIN_US=1300U; // conservative diagnostic window
static const uint16_t SERVO_MAX_US=1900U; // conservative diagnostic window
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
 * UART controls (115200 baud, any line ending):
 *
 *   +  : increase target by 10us
 *   -  : decrease target by 10us
 *   >  : increase target by 50us
 *   <  : decrease target by 50us
 *   c  : center at 1500us
 *   s  : cancel pending motion and hold present pulse
 *   ?  : display commands and current status
 *   1450, 1600, ... : set absolute target in microseconds
 *
 * Safety:
 * - Start servo with no mechanical load. Servo must have separate,
 *   correctly rated supply and common GND with NUC140.
 * - Keep 1300..1900us until actual mechanical limits are known.
 * - Stop commanding motion immediately if binding or buzzing occurs.
 * - CAUTION: UART step count is not an angle measurement.
 */
static uint16_t currentPulse=1500U;
static uint16_t targetPulse=1500U;
static uint32_t lastStepMs=0;
static const uint32_t STEP_INTERVAL_MS=20UL;
static const uint16_t STEP_US=10U;
static char line[16];
static uint8_t lineLength=0;
static bool receiveOverflow=false;

static void showStatus() {
  Serial.print("PWM3 PA15 50Hz | now=");
  Serial.print((int)currentPulse);
  Serial.print(" us target=");
  Serial.print((int)targetPulse);
  Serial.print(" us range=");
  Serial.print((int)SERVO_MIN_US);
  Serial.print("..");
  Serial.print((int)SERVO_MAX_US);
  Serial.println(" us");
}

static void showHelp() {
  Serial.println("NUC140 PWM3 Servo UART Calibration");
  Serial.println("+ / - = target +/-10 us");
  Serial.println("> / < = target +/-50 us");
  Serial.println("c = center 1500 us; s = hold current pulse");
  Serial.println("Type an absolute pulse, e.g. 1600, and press Enter");
  Serial.println("? = help/status");
  Serial.println("No automatic sweep. Stop if servo strains.");
  showStatus();
}

static void setTarget(long requested) {
  if(requested<(long)SERVO_MIN_US || requested>(long)SERVO_MAX_US) {
    Serial.println("REJECTED: pulse outside safe diagnostic window");
    showStatus();
    return;
  }
  targetPulse=(uint16_t)requested;
  showStatus();
}

static void handleCommand(const char *cmd) {
  if(!cmd[0]) return;
  if(cmd[1]=='\0') {
    switch(cmd[0]) {
      case '+': setTarget((long)targetPulse+10L);return;
      case '-': setTarget((long)targetPulse-10L);return;
      case '>': setTarget((long)targetPulse+50L);return;
      case '<': setTarget((long)targetPulse-50L);return;
      case 'c': case 'C': setTarget(1500L);return;
      case 's': case 'S':
        targetPulse=currentPulse;
        Serial.println("HOLD: target set to current pulse");
        showStatus();return;
      case '?': showHelp();return;
      default:break;
    }
  }
  // Pure decimal input only; avoid atoi() accepting mixed strings.
  long requested=0L;
  for(uint8_t i=0;cmd[i]!='\0';++i) {
    if(cmd[i]<'0'||cmd[i]>'9') {
      Serial.println("Unknown command; enter ? for help");
      return;
    }
    requested=requested*10L+(long)(cmd[i]-'0');
    if(requested>99999L) {
      Serial.println("REJECTED: numeric input too large");
      return;
    }
  }
  setTarget(requested);
}

static void pollSerial() {
  while(Serial.available()>0) {
    const char c=(char)Serial.read();
    if(c=='\n'||c=='\r') {
      if(receiveOverflow) {
        Serial.println("REJECTED: line too long");
      } else {
        line[lineLength]='\0';
        handleCommand(line);
      }
      lineLength=0;
      receiveOverflow=false;
    } else if(!receiveOverflow) {
      if(lineLength+1U<sizeof(line)) line[lineLength++]=c;
      else receiveOverflow=true;
    }
  }
}
void setup() {
  Serial.begin(115200);
  if(!servoBegin()) {
    Serial.println("PWM3 SERVO INIT FAILED");
    return;
  }
  currentPulse=targetPulse=1500U;
  servoWriteMicroseconds(currentPulse);
  lastStepMs=millis();
  showHelp();
}
void loop() {
  if(!servoAttached)return;
  pollSerial();
  const uint32_t now=millis();
  if((uint32_t)(now-lastStepMs)>=STEP_INTERVAL_MS) {
    lastStepMs=now;
    if(currentPulse<targetPulse) {
      const uint16_t gap=(uint16_t)(targetPulse-currentPulse);
      currentPulse+=(gap>STEP_US?STEP_US:gap);
    } else if(currentPulse>targetPulse) {
      const uint16_t gap=(uint16_t)(currentPulse-targetPulse);
      currentPulse-=(gap>STEP_US?STEP_US:gap);
    } else return;
    servoWriteMicroseconds(currentPulse);
    if(currentPulse==targetPulse) {
      Serial.print("ARRIVED ");
      Serial.print((int)currentPulse);
      Serial.println(" us");
    }
  }
}
