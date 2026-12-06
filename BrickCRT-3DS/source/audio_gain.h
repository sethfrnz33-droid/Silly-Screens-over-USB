#pragma once
#include <stdint.h>
// PCM16 boost with a continuous soft knee. Unity bypass is bit-exact.
// Positive and negative peaks remain inside the PCM16 range.
static inline int16_t ss_audio_gain(int16_t sample,unsigned percent){
 if(percent<100)percent=100;if(percent>800)percent=800;
 if(percent==100)return sample;
 int32_t magnitude=sample<0?-(int32_t)sample:(int32_t)sample;
 int32_t value=magnitude*(int32_t)percent/100;
 const int32_t knee=24576,headroom=8191;
 if(value>knee){int32_t excess=value-knee;value=knee+(int32_t)((int64_t)headroom*excess/(headroom+excess));}
 return (int16_t)(sample<0?-value:value);
}
