#pragma once
#include <stdint.h>
#include <string.h>
namespace pwm64 {
constexpr int W=256,H=192,SAMPLES=3,SW=W*SAMPLES,STRIDE=SW*3/8;
inline uint8_t rgb(unsigned r,unsigned g,unsigned b){return (r&3)|((g&3)<<2)|((b&3)<<4);}
inline uint8_t native(unsigned c,bool cycle){return cycle?((c&1)<<2)|((c&2)>>1)|((c&4)>>1):c;}
inline uint8_t sample(uint8_t c,unsigned phase,bool cycle,bool enabled=true){
 unsigned r=c&3,g=(c>>2)&3,b=(c>>4)&3;
 if(!enabled){r=r>=2?3:0;g=g>=2?3:0;b=b>=2?3:0;}
 return native((phase<r?1:0)|(phase<g?2:0)|(phase<b?4:0),cycle);
}
// Encode eight logical pixels as 24 native VGA8 samples (9 bytes).
struct Encoder {
 uint16_t lut[64];
 void init(bool cycle,bool enabled){for(unsigned c=0;c<64;++c){lut[c]=0;for(unsigned p=0;p<3;++p)lut[c]=(lut[c]<<3)|sample(c,p,cycle,enabled);}}
 void row(const uint8_t* src,uint8_t* dst) const {
  for(int x=0;x<W;x+=8,dst+=9){
   uint32_t a=lut[src[x]&63],b=lut[src[x+1]&63],c=lut[src[x+2]&63],d=lut[src[x+3]&63];
   uint32_t e=lut[src[x+4]&63],f=lut[src[x+5]&63],g=lut[src[x+6]&63],h=lut[src[x+7]&63];
   uint32_t p=(a<<15)|(b<<6)|(c>>3),q=((c&7)<<21)|(d<<12)|(e<<3)|(f>>6),r=((f&63)<<18)|(g<<9)|h;
   dst[0]=p;dst[1]=p>>8;dst[2]=p>>16;dst[3]=q;dst[4]=q>>8;dst[5]=q>>16;dst[6]=r;dst[7]=r>>8;dst[8]=r>>16;
  }
 }
};
}
