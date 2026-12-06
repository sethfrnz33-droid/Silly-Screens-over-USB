#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "VideoModes.h"
namespace stream29 {
constexpr size_t W=256,H=192,ROW=W*6/8,ROWS=8,BLOCK=ROW*ROWS,RAW=ROW*H,MAX_WIRE=RAW+2*H/ROWS+20;
inline uint32_t get32(const uint8_t*p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
inline void put32(uint8_t*p,uint32_t n){for(unsigned i=0;i<4;++i)p[i]=uint8_t(n>>(8*i));}
inline void unpack(const uint8_t*src,uint8_t*dst){for(size_t x=0;x<W;x+=4,src+=3){uint32_t v=src[0]|(uint32_t(src[1])<<8)|(uint32_t(src[2])<<16);for(unsigned i=0;i<4;++i)dst[x+i]=(v>>(6*i))&63;}}
inline bool decode(const uint8_t*src,size_t size,uint8_t*out,size_t block=BLOCK){size_t r=0,w=0;while(r<size){uint8_t t=src[r++];size_t n=t>=128?(t&127)+3:t+1;if(n>block-w)return false;if(t>=128){if(size-r<2)return false;size_t d=src[r]|(size_t(src[r+1])<<8);r+=2;if(!d||d>4096||d>w)return false;while(n--){out[w]=out[w-d];++w;}}else{if(n>size-r)return false;memcpy(out+w,src+r,n);r+=n;w+=n;}}return w==block;}
struct Parser {
 const char* error="CFMT";
 bool fail(const char* code){error=code;return false;}
 size_t maxRaw=256*384*3/4;
 const uint8_t* reference=nullptr;size_t previousRaw=0;bool delta=false;
 uint32_t table[256], key=0, previous=0, seq=0, crc=~0u;
 uint8_t header[16],tag[2],payload[BLOCK],decoded[BLOCK],tail[4];
 const mode33::Mode* mode=&mode33::modes[0];
 size_t used=0,row=0,length=0; unsigned phase=0;bool compressed=false;
 void init(uint32_t k){key=k;for(unsigned i=0;i<256;++i){uint32_t c=i;for(int j=0;j<8;++j)c=(c>>1)^((c&1)?0xEDB88320u:0u);table[i]=c;}reset();}
 void frameReset(){used=row=length=phase=0;crc=~0u;}
 void reset(){error="CFMT";previous=seq=0;previousRaw=0;frameReset();}
 uint32_t update(uint32_t c,const uint8_t*p,size_t n)const{while(n--)c=(c>>8)^table[(c^*p++)&255];return c;}
 bool partial()const{return phase!=0||used!=0;}
 // Rows are staged into the back buffer; only the CRC-verified frame is presented.
 template<class Stage,class Present> bool feed(const uint8_t*p,size_t n,Stage stage,Present present){
  while(n){uint8_t*dst;size_t need;
   if(phase==0){dst=header;need=16;}else if(phase==1){dst=tag;need=2;}else if(phase==2){dst=payload;need=length;}else{dst=tail;need=4;}
   size_t k=need-used;if(k>n)k=n;memcpy(dst+used,p,k);used+=k;p+=k;n-=k;if(used!=need)continue;used=0;
   if(phase==0){if(memcmp(header,"BC29",4)||get32(header+4)!=key)return fail("CHDR");if(!(mode=mode33::find(get32(header+12)))||mode->raw()>maxRaw)return fail("CMOD");seq=get32(header+8);if(seq!=previous+1u)return fail("CSEQ");phase=1;}
   else if(phase==1){unsigned t=tag[0]|(unsigned(tag[1])<<8);compressed=(t&0x8000)!=0;delta=(t&0x4000)!=0;length=t&0x3fff;
    if(delta&&(!reference||!previous||previousRaw!=mode->raw()))return fail("CREF");
    if(delta&&!compressed){if(length)return fail("CTAG");crc=update(crc,reference+row*mode->row(),mode->block());row+=ROWS;phase=row==mode->h?3:1;continue;}
    if(!length||length>mode->block()||(!compressed&&length!=mode->block()))return fail("CTAG");phase=2;}
   else if(phase==2){const uint8_t*raw=payload;if(compressed){if(!decode(payload,length,decoded,mode->block()))return fail("CLZ!");if(delta){const uint8_t* old=reference+row*mode->row();for(size_t i=0;i<mode->block();++i)decoded[i]^=old[i];}raw=decoded;}crc=update(crc,raw,mode->block());stage(row,raw);row+=ROWS;phase=row==mode->h?3:1;}
   else {if(get32(tail)!=~crc)return fail("CCRC");if(!present(seq))return fail("CACK");previous=seq;previousRaw=mode->raw();frameReset();}
  }return true;
 }
};
}
