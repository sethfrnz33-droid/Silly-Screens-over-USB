#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
namespace audio54 {
constexpr uint16_t PORT=4779;
constexpr unsigned RATE=24000, FRAMES=480, BYTES=FRAMES*4, SLOTS=3;
struct Queue {
 uint8_t slots[SLOTS][BYTES];unsigned first=0,count=0;uint32_t dropped=0;
 void clear(){first=count=0;}
 void push(const uint8_t*p){if(count==SLOTS){first=(first+1)%SLOTS;--count;++dropped;}memcpy(slots[(first+count)%SLOTS],p,BYTES);++count;}
 bool pop(uint8_t*p){if(!count)return false;memcpy(p,slots[first],BYTES);first=(first+1)%SLOTS;--count;return true;}
};
}
