#include "../S3_USB_Bridge/DisplaySettings.h"
#include <cassert>
#include <cstdio>
static audio54::Queue q;static uint8_t p[audio54::BYTES];static size_t used;
static bool begin(uint32_t id,uint32_t n){used=0;return id==42&&n==sizeof(p);}
static bool part(const uint8_t*src,size_t n,bool end){assert(used+n<=sizeof(p));memcpy(p+used,src,n);used+=n;if(end){assert(used==sizeof(p));q.push(p);}return true;}
int main(){
 uint8_t a[audio54::BYTES],b[audio54::BYTES];for(int k=1;k<=5;k++){memset(a,k,sizeof(a));q.push(a);}assert(q.dropped==2);
 for(int k=3;k<=5;k++){assert(q.pop(b));for(auto x:b)assert(x==k);}assert(!q.pop(b));
 display32::Mux mux;mux.audioBegin=begin;mux.audioPart=part;uint8_t wire[12+audio54::BYTES];memcpy(wire,"BA54",4);display32::put(wire+4,42);display32::put(wire+8,audio54::BYTES);memset(wire+12,77,audio54::BYTES);
 auto forward=[](const uint8_t*,size_t){assert(false);return false;};auto control=[](const uint8_t*){assert(false);return false;};
 for(unsigned i=0;i<sizeof(wire);i++)assert(mux.feed(wire+i,1,forward,control));assert(q.pop(b));for(auto x:b)assert(x==77);assert(mux.phase==display32::Mux::Prefix);
 display32::put(wire+8,1919);assert(!mux.feed(wire,12,forward,control));
 puts("PASS audio queue drop-oldest, exact 20ms PCM packet framing and malformed length rejection");
}
