#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "VideoModes.h"
#include "HandheldProtocol.h"
#include "AudioQueue.h"
namespace display32 {
constexpr size_t SIZE=32;
inline uint32_t get(const uint8_t*p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
inline void put(uint8_t*p,uint32_t v){for(int i=0;i<4;++i)p[i]=uint8_t(v>>(8*i));}
inline uint32_t crc(const uint8_t*p,size_t n){uint32_t c=~0u;while(n--){c^=*p++;for(int i=0;i<8;++i)c=(c>>1)^((c&1)?0xedb88320u:0u);}return ~c;}
struct Settings {int32_t zoom=100,x=0,y=0,gamma=125,fps=75,cursor=1;};
inline bool validFlags(int32_t c){return (c>=0&&(c<=1||(c>=8&&c<=15)))||(c>=256&&(c&256)&&!(c&~0x7ff3f)&&((c>>1)&7)<mode33::count&&((c>>9)&3)<=2&&((c>>11)&15)<=8&&((c>>15)&15)<=8);}
inline bool valid(const Settings&s){return s.zoom>=25&&s.zoom<=400&&s.x>=-256&&s.x<=256&&s.y>=-192&&s.y<=192&&s.gamma>=50&&s.gamma<=250&&s.fps>=1&&s.fps<=120&&validFlags(s.cursor);}
inline void encode(uint8_t*p,const char*magic,const Settings&s){memcpy(p,magic,4);put(p+4,s.zoom);put(p+8,s.x);put(p+12,s.y);put(p+16,s.gamma);put(p+20,s.fps);put(p+24,s.cursor);put(p+28,crc(p,28));}
inline bool decode(const uint8_t*p,const char*magic,Settings&s){if(memcmp(p,magic,4)||get(p+28)!=crc(p,28))return false;Settings t;t.zoom=int32_t(get(p+4));t.x=int32_t(get(p+8));t.y=int32_t(get(p+12));t.gamma=int32_t(get(p+16));t.fps=int32_t(get(p+20));t.cursor=int32_t(get(p+24));if(!valid(t))return false;s=t;return true;}
inline bool equal(const Settings&a,const Settings&b){return a.zoom==b.zoom&&a.x==b.x&&a.y==b.y&&a.gamma==b.gamma&&a.fps==b.fps&&a.cursor==b.cursor;}
// USB-only multiplexing: recognize configuration messages ONLY at frame boundaries.
// Forward the original BC29 frame bytes without decompression or recompression.
// Never search compressed payload bytes for control magic.
struct Mux {
 enum Phase {Prefix,Header,Tag,Payload,Tail,Config,JpegHeader,JpegPayload,AudioHeader,AudioPayload};
 Phase phase=Prefix;size_t used=0,left=0;unsigned blocks=0;const mode33::Mode* mode=&mode33::modes[0];uint8_t field[SIZE];
 uint8_t out[4096+16];size_t pending=0;bool stopped=false;
 bool (*jpegBegin)(uint32_t,uint32_t)=nullptr; bool (*jpegPart)(const uint8_t*,size_t,bool)=nullptr;
 bool (*inputEnable)()=nullptr;
 bool (*audioBegin)(uint32_t,uint32_t)=nullptr;bool (*audioPart)(const uint8_t*,size_t,bool)=nullptr;
 void reset(){phase=Prefix;used=left=pending=0;blocks=0;stopped=false;}
 template<class Forward> bool flush(Forward& forward){if(!pending)return true;if(!forward(out,pending))return false;pending=0;return true;}
 template<class Forward> bool append(const uint8_t*p,size_t n,Forward& forward){while(n){size_t k=sizeof(out)-pending;if(k>n)k=n;memcpy(out+pending,p,k);p+=k;n-=k;pending+=k;if(pending==sizeof(out)&&!flush(forward))return false;}return true;}
 template<class Forward,class Control> bool feed(const uint8_t*p,size_t n,Forward forward,Control control){
  while(n){
   if(phase==AudioPayload){size_t k=n<left?n:left;if(!audioPart(p,k,k==left))return false;p+=k;n-=k;left-=k;if(!left){phase=Prefix;used=0;}continue;}
   if(phase==JpegPayload){size_t k=n<left?n:left;if(!jpegPart(p,k,k==left))return false;p+=k;n-=k;left-=k;if(!left){phase=Prefix;used=0;}continue;}
   if(phase==Payload||phase==Tail){size_t k=n<left?n:left;if(!append(p,k,forward))return false;p+=k;n-=k;left-=k;if(!left){if(phase==Tail){phase=Prefix;used=0;}else if(++blocks==mode->h/8){phase=Tail;left=4;}else{phase=Tag;used=0;}}continue;}
   size_t need=phase==Prefix?4:phase==Header?16:(phase==JpegHeader||phase==AudioHeader)?12:phase==Tag?2:SIZE;size_t k=need-used;if(k>n)k=n;memcpy(field+used,p,k);used+=k;p+=k;n-=k;if(used!=need)continue;
   if(phase==Prefix){if(!memcmp(field,"BC29",4))phase=Header;else if(!memcmp(field,"BC32",4))phase=Config;else if(!memcmp(field,"BD45",4)&&jpegBegin&&jpegPart)phase=JpegHeader;else if(!memcmp(field,"BA54",4)&&audioBegin&&audioPart)phase=AudioHeader;else if(!memcmp(field,"BI55",4)&&inputEnable){if(!flush(forward)||!inputEnable())return false;used=0;continue;}else if(!memcmp(field,"BC43",4)){if(n||!flush(forward))return false;stopped=true;return true;}else return false;continue;}
   if(phase==AudioHeader){left=get(field+8);if(left!=audio54::BYTES||!flush(forward)||!audioBegin(get(field+4),left))return false;phase=AudioPayload;used=0;continue;}
   if(phase==JpegHeader){left=get(field+8);if(!left||left>handheld::MAX_JPEG||!flush(forward)||!jpegBegin(get(field+4),left))return false;phase=JpegPayload;used=0;continue;}
   if(phase==Header){if(!(mode=mode33::find(get(field+12))))return false;if(!append(field,16,forward))return false;blocks=0;phase=Tag;used=0;continue;}
   if(phase==Tag){unsigned tag=field[0]|(unsigned(field[1])<<8);left=tag&0x3fff;if(tag==0x4000){if(!append(field,2,forward))return false;used=0;if(++blocks==mode->h/8){phase=Tail;left=4;}else phase=Tag;continue;}if(!left||left>mode->block()||(!(tag&0x8000)&&((tag&0x4000)||left!=mode->block())))return false;if(!append(field,2,forward))return false;phase=Payload;used=0;continue;}
   if(!flush(forward)||!control(field))return false;
   phase=Prefix;used=0;
  }
  return flush(forward);
 }
};
}
