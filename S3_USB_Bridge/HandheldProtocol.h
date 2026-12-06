#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
namespace handheld {
constexpr uint32_t MAX_JPEG=24576;
constexpr uint16_t PORT=4778;
inline uint32_t read32(const uint8_t*p){return uint32_t(p[0])|uint32_t(p[1])<<8|uint32_t(p[2])<<16|uint32_t(p[3])<<24;}
inline void write32(uint8_t*p,uint32_t n){for(int i=0;i<4;++i)p[i]=uint8_t(n>>(8*i));}
// Producer and consumer own distinct buffers; mutex required around publish/acquire/release.
struct Mailbox {
 uint8_t *incoming=nullptr,*ready=nullptr,*spare=nullptr,*active=nullptr; uint32_t len=0,seq=0; bool busy=false;
 void init(uint8_t*a,uint8_t*b,uint8_t*c=nullptr){incoming=a;ready=b;spare=c;active=nullptr;len=seq=0;busy=false;}
 bool publish(uint32_t n,uint32_t id){if((busy&&!spare)||!incoming||!ready||!n||n>MAX_JPEG)return false;auto*p=ready;ready=incoming;incoming=p;len=n;seq=id;return true;}
 bool acquire(uint32_t &n,uint32_t&id){if(busy||!len)return false;busy=true;n=len;id=seq;active=ready;if(spare){ready=spare;len=0;}return true;}
 void release(){if(spare)spare=active;else len=0;active=nullptr;busy=false;}
 void clear(){if(!busy||spare)len=0;}
};
}
