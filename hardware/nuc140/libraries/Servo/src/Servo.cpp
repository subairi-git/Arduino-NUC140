#include <Arduino.h>
#include "Servo.h"

#define SERVO_REG32(addr) (*reinterpret_cast<volatile uint32_t *>(addr))
namespace {
const uint32_t kProtect=0x50000100UL;
const uint32_t kGpaMfp=0x50000030UL;
const uint32_t kAltMfp=0x50000050UL;
const uint32_t kApbClk=0x50000208UL;
const uint32_t kClkSel1=0x50000214UL;
const uint32_t kClkSel2=0x5000021CUL;
const uint32_t kPwmBase=0x40040000UL;
const uint32_t kPpr=kPwmBase+0x00UL;
const uint32_t kCsr=kPwmBase+0x04UL;
const uint32_t kPcr=kPwmBase+0x08UL;
const uint32_t kPoe=kPwmBase+0x7CUL;
const uint32_t kPeriodTicks=27648UL;  // 22118400 / 8 / 2 / 50
const uint16_t kDefaultMin=544U;
const uint16_t kDefaultMax=2400U;
const uint16_t kNeutralUs=1500U;
const uint8_t kChannels=4U;
const uint32_t kUpdateIntervalMs=20UL;
const uint32_t kSpeedDenominator=180000UL; // 180deg * 1000ms

Servo* owners[kChannels]={nullptr,nullptr,nullptr,nullptr};
inline uint32_t cnr(uint8_t channel) {return kPwmBase+0x0CUL+12UL*channel;}
inline uint32_t cmr(uint8_t channel) {return kPwmBase+0x10UL+12UL*channel;}

bool unlock() {
  SERVO_REG32(kProtect)=0x59UL;
  SERVO_REG32(kProtect)=0x16UL;
  SERVO_REG32(kProtect)=0x88UL;
  return (SERVO_REG32(kProtect)&1UL)!=0UL;
}
void lock() {SERVO_REG32(kProtect)=0UL;}

uint32_t usToTicks(uint16_t us) {
  return ((uint32_t)us*13824UL+5000UL)/10000UL;
}
void setPulse(uint8_t ch,uint16_t us) {
  SERVO_REG32(cmr(ch))=usToTicks(us)-1UL;
}
bool enableChannel(uint8_t ch) {
  const uint32_t bit=1UL<<ch;
  const uint32_t runBit=1UL<<(8U*ch);
  const uint32_t centerBit=1UL<<(8U*ch+3U);
  const uint32_t modeMask=7UL<<(8U*ch+1U);
  const uint32_t groupMask=1UL<<(30U+(ch/2U));
  const uint32_t pinBit=1UL<<(12U+ch);
  const uint32_t extraBit=ch==0U?21U:ch==1U?22U:ch==2U?23U:9U;

  pinMode(PA(12U+ch),OUTPUT);
  digitalWrite(PA(12U+ch),LOW);
  if(!unlock())return false;
  // Ensure both PWM clock pairs are enabled, with matching HCLK sources.
  // Shared pair prescalers are always /8; do not vary other live channels.
  SERVO_REG32(kApbClk)|=(1UL<<20)|(1UL<<21);
  SERVO_REG32(kClkSel1)=(SERVO_REG32(kClkSel1)&~(15UL<<28))
                       |(2UL<<28)|(2UL<<30);
  SERVO_REG32(kClkSel2)&=~((1UL<<8)|(1UL<<9));
  SERVO_REG32(kAltMfp)&=~((1UL<<11)|(1UL<<extraBit));
  lock();

  SERVO_REG32(kPoe)&=~bit;
  SERVO_REG32(kPcr)&=~runBit;
  // CP01 / CP23: divide clock by (7+1). Same value for all 4 channels.
  SERVO_REG32(kPpr)=(SERVO_REG32(kPpr)&~0xFFFFUL)|0x0707UL;
  SERVO_REG32(kCsr)&=~(7UL<<(4U*ch)); // PWM channel clock divider /2
  SERVO_REG32(kPcr)=(SERVO_REG32(kPcr)&~(modeMask|groupMask))|centerBit;
  SERVO_REG32(cnr(ch))=kPeriodTicks-1UL;
  setPulse(ch,kNeutralUs);
  if(!unlock())return false;
  SERVO_REG32(kGpaMfp)|=pinBit;
  lock();
  SERVO_REG32(kPoe)|=bit;
  SERVO_REG32(kPcr)|=runBit;
  return true;
}
void disableChannel(uint8_t ch) {
  SERVO_REG32(kPoe)&=~(1UL<<ch);
  SERVO_REG32(kPcr)&=~(1UL<<(8U*ch));
  if(unlock()) {
    SERVO_REG32(kGpaMfp)&=~(1UL<<(12U+ch));
    lock();
  }
  pinMode(PA(12U+ch),OUTPUT);
  digitalWrite(PA(12U+ch),LOW);
}
} // namespace

Servo::Servo():active_(false),channel_(255U),speedDegPerSec_(0U),
               minUs_(kDefaultMin),maxUs_(kDefaultMax),
               pulseUs_(kNeutralUs),targetUs_(kNeutralUs),
               lastUpdateMs_(0UL),speedAccumulator_(0UL) {}
Servo::~Servo() {detach();}

uint8_t Servo::attach(int pin) {return attach(pin,kDefaultMin,kDefaultMax);}
uint8_t Servo::attach(int pin,int minUs,int maxUs) {
  if(pin<(int)PA(12)||pin>(int)PA(15))return 0U;
  if(minUs<400||maxUs>2600||minUs>=maxUs)return 0U;
  const uint8_t ch=(uint8_t)(pin-(int)PA(12));
  if(owners[ch]!=nullptr && owners[ch]!=this)return 0U;
  if(active_ && channel_!=ch)return 0U; // detach first to move pin
  if(!active_) {
    if(!enableChannel(ch))return 0U;
    owners[ch]=this;
    active_=true;
    channel_=ch;
  }
  minUs_=(uint16_t)minUs;
  maxUs_=(uint16_t)maxUs;
  int neutral=(int)kNeutralUs;
  if(neutral<minUs)neutral=minUs;
  if(neutral>maxUs)neutral=maxUs;
  pulseUs_=targetUs_=(uint16_t)neutral;
  speedDegPerSec_=0U;
  speedAccumulator_=0UL;
  lastUpdateMs_=millis();
  setPulse(ch,pulseUs_);
  return 1U;
}
void Servo::detach() {
  if(!active_)return;
  disableChannel(channel_);
  if(owners[channel_]==this)owners[channel_]=nullptr;
  active_=false;
  channel_=255U;
  speedDegPerSec_=0U;
}
bool Servo::attached() const {return active_;}
void Servo::write(int angle) {write(angle,0U);}
void Servo::write(int angle,uint8_t speedDegPerSec) {
  if(!active_)return;
  if(angle<0)angle=0;
  if(angle>180)angle=180;
  const uint32_t range=(uint32_t)(maxUs_-minUs_);
  const uint16_t target=(uint16_t)(minUs_+
        ((uint32_t)angle*range+90UL)/180UL);
  if(speedDegPerSec==0U) {
    writeMicroseconds(target);
    return;
  }
  targetUs_=target;
  speedDegPerSec_=speedDegPerSec;
  speedAccumulator_=0UL;
  lastUpdateMs_=millis();
}
void Servo::writeMicroseconds(int pulseUs) {
  if(!active_)return;
  if(pulseUs<(int)minUs_)pulseUs=minUs_;
  if(pulseUs>(int)maxUs_)pulseUs=maxUs_;
  pulseUs_=targetUs_=(uint16_t)pulseUs;
  speedDegPerSec_=0U;
  speedAccumulator_=0UL;
  setPulse(channel_,pulseUs_);
}
int Servo::read() const {
  if(!active_)return 0;
  return (int)(((uint32_t)(pulseUs_-minUs_)*180UL+
    (uint32_t)(maxUs_-minUs_)/2UL)/(maxUs_-minUs_));
}
int Servo::readMicroseconds() const {return active_?(int)pulseUs_:0;}
bool Servo::isMoving() const {return active_ && pulseUs_!=targetUs_;}

void Servo::update() {
  if(!active_||speedDegPerSec_==0U||pulseUs_==targetUs_)return;
  const uint32_t now=millis();
  const uint32_t elapsed=now-lastUpdateMs_;
  if(elapsed<kUpdateIntervalMs)return;
  // Avoid a large jump following a long blocking delay or pause.
  lastUpdateMs_=now;
  const uint32_t range=(uint32_t)(maxUs_-minUs_);
  // Convert deg/s into pulse-width change per 20ms, retaining fraction.
  // Numerator <= 255*20*2200 = 11,220,000 (safe uint32).
  speedAccumulator_+=(uint32_t)speedDegPerSec_*kUpdateIntervalMs*range;
  uint32_t step=speedAccumulator_/kSpeedDenominator;
  speedAccumulator_%=kSpeedDenominator;
  if(step==0UL)return;
  const uint16_t gap=pulseUs_>targetUs_?
    (uint16_t)(pulseUs_-targetUs_):(uint16_t)(targetUs_-pulseUs_);
  if(step>(uint32_t)gap)step=gap;
  if(pulseUs_<targetUs_)pulseUs_=(uint16_t)(pulseUs_+step);
  else pulseUs_=(uint16_t)(pulseUs_-step);
  setPulse(channel_,pulseUs_);
  if(pulseUs_==targetUs_)speedDegPerSec_=0U;
}
