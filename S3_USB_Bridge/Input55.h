#pragma once
#include <stdint.h>
#include <string.h>
// Wire and USB HID payload: four signed axes, two unsigned triggers, hat, 16 buttons.
// Hat 0..7 clockwise from up; 8 = neutral. No vendor/XUSB identity impersonation.
namespace input55 {
constexpr unsigned PAD_BYTES=9,KEY_BYTES=8;
inline void neutral(uint8_t*p){memset(p,0,PAD_BYTES);p[6]=8;}
inline bool validPad(const uint8_t*p){return p[6]<=8&&!(p[8]&0xf0)&&p[0]!=128&&p[1]!=128&&p[2]!=128&&p[3]!=128;}
inline bool validKey(const uint8_t*p){if(p[1])return false;for(unsigned i=2;i<8;i++)if(p[i]&&(p[i]<4||p[i]>0x73))return false;return true;}
}
