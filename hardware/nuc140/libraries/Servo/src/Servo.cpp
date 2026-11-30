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
const uint32_t kCnr3=kPwmBase+0x0CUL+12UL*3UL;
const uint32_t kCmr3=kPwmBase+0x10UL+12UL*3UL;
const uint32_t kPoe=kPwmBase+0x7CUL;
const uint32_t kPeriodTicks=27648UL; // HCLK 22.1184MHz / 8 / 2 / 50Hz
const uint16_t kDefaultMinUs=544U;
const uint16_t kDefaultMaxUs=2400U;
const uint16_t kDefaultCenterUs=1500U;
Servo* owner=nullptr;

bool unlock() {
  SERVO_REG32(kProtect)=0x59UL;
  SERVO_REG32(kProtect)=0x16UL;
  SERVO_REG32(kProtect)=0x88UL;
  return (SERVO_REG32(kProtect)&1UL)!=0UL;
}
void lock() { SERVO_REG32(kProtect)=0UL; }

uint32_t usToTicks(uint16_t us) {
  // PWM3 counter tick = 1.3824MHz. Round to nearest tick.
  return ((uint32_t)us*13824UL+5000UL)/10000UL;
}
void setPulse(uint16_t us) {
  SERVO_REG32(kCmr3)=usToTicks(us)-1UL;
}
bool enablePwm3() {
  // Set GPIO level first; PWM output enabled only when configured.
  pinMode(PA(15),OUTPUT);
  digitalWrite(PA(15),LOW);
  if(!unlock())return false;

  SERVO_REG32(kApbClk)|=(1UL<<21);
  SERVO_REG32(kClkSel1)=(SERVO_REG32(kClkSel1)&~(3UL<<30))|(2UL<<30);
  SERVO_REG32(kClkSel2)&=~(1UL<<9);
  SERVO_REG32(kAltMfp)&=~((1UL<<11)|(1UL<<9));
  SERVO_REG32(kPoe)&=~(1UL<<3);
  SERVO_REG32(kPcr)&=~(1UL<<24);
  // PWM2 and PWM3 share CP23 prescaler. PWM3 divider CSR3=/2.
  SERVO_REG32(kPpr)=(SERVO_REG32(kPpr)&~0xFF00UL)|0x0700UL;
  SERVO_REG32(kCsr)&=~(7UL<<12);
  SERVO_REG32(kPcr)=(SERVO_REG32(kPcr)&~((7UL<<25)|(1UL<<31)))|(1UL<<27);
  SERVO_REG32(kCnr3)=kPeriodTicks-1UL;
  setPulse(kDefaultCenterUs);
  SERVO_REG32(kGpaMfp)|=(1UL<<15);
  SERVO_REG32(kPoe)|=(1UL<<3);
  SERVO_REG32(kPcr)|=(1UL<<24);
  lock();
  return true;
}
void disablePwm3() {
  // Disable PWM output, stop channel, restore PA15 GPIO LOW.
  SERVO_REG32(kPoe)&=~(1UL<<3);
  SERVO_REG32(kPcr)&=~(1UL<<24);
  SERVO_REG32(kGpaMfp)&=~(1UL<<15);
  pinMode(PA(15),OUTPUT);
  digitalWrite(PA(15),LOW);
}
} // namespace

Servo::Servo(): active_(false),minUs_(kDefaultMinUs),
                maxUs_(kDefaultMaxUs),pulseUs_(kDefaultCenterUs) {}

uint8_t Servo::attach(int pin) {
  return attach(pin,kDefaultMinUs,kDefaultMaxUs);
}
uint8_t Servo::attach(int pin,int minUs,int maxUs) {
  if(pin!=(int)PA(15))return 0U;
  // Endpoint limits are API capabilities, not validated mechanical travel.
  // Avoid 0us, out-of-period pulses, overflowing CMR and invalid ranges.
  if(minUs<400||maxUs>2600||minUs>=maxUs)return 0U;
  if(owner&&owner!=this)return 0U;
  if(!active_) {
    if(!enablePwm3())return 0U;
    owner=this;
    active_=true;
  }
  minUs_=(uint16_t)minUs;
  maxUs_=(uint16_t)maxUs;
  // Preserve neutral start when changing attach limits.
  int center=(int)kDefaultCenterUs;
  if(center<minUs)center=minUs;
  if(center>maxUs)center=maxUs;
  pulseUs_=(uint16_t)center;
  setPulse(pulseUs_);
  return 1U;
}
void Servo::detach() {
  if(!active_)return;
  disablePwm3();
  active_=false;
  if(owner==this)owner=nullptr;
}
bool Servo::attached() const {return active_;}
void Servo::write(int angle) {
  if(!active_)return;
  if(angle<0)angle=0;
  if(angle>180)angle=180;
  const uint32_t width=(uint32_t)(maxUs_-minUs_);
  const uint16_t us=(uint16_t)(minUs_+((uint32_t)angle*width+90UL)/180UL);
  writeMicroseconds(us);
}
void Servo::writeMicroseconds(int pulseUs) {
  if(!active_)return;
  if(pulseUs<(int)minUs_)pulseUs=minUs_;
  if(pulseUs>(int)maxUs_)pulseUs=maxUs_;
  pulseUs_=(uint16_t)pulseUs;
  setPulse(pulseUs_);
}
int Servo::read() const {
  if(!active_)return 0;
  return (int)(((uint32_t)(pulseUs_-minUs_)*180UL+
                (uint32_t)(maxUs_-minUs_)/2UL)/(maxUs_-minUs_));
}
int Servo::readMicroseconds() const {return active_?(int)pulseUs_:0;}
