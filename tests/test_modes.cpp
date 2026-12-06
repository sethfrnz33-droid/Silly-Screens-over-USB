#include "../CRT_Receiver_PWM64/StreamProtocol.h"
#include "../CRT_Receiver_PWM64/PWM64.h"
#include "../S3_USB_Bridge/DisplaySettings.h"
#include <vector>
#include <random>
#include <cassert>
#include <cstdio>
#include <algorithm>
using namespace stream29;
int main(){
 Parser parser;parser.init(0xFAF84D98);display32::Mux mux;
 std::mt19937 rng(33);std::vector<uint8_t> staged(256*384*3/4),wire,forwarded,raw;
 uint32_t seq=0,shown=0;unsigned configs=0;
 auto stage=[&](size_t row,const uint8_t*p){auto&m=*parser.mode;assert(row+ROWS<=m.h);memcpy(staged.data()+row*m.row(),p,m.block());};
 auto present=[&](uint32_t id){assert(id==seq&&id==shown+1);auto&m=*parser.mode;assert(raw.size()==m.raw()&&memcmp(staged.data(),raw.data(),raw.size())==0);uint8_t pixels[256],out[pwm64::STRIDE];pwm64::Encoder enc;enc.init(true,true);
  for(size_t y=0;y<m.h;++y){auto*p=staged.data()+y*m.row();mode33::expandRow(p,m,pixels);for(size_t x=0;x<256;++x){size_t sx=x*m.w/256,bit=sx*6;unsigned v=p[bit/8];if(bit%8>2)v|=unsigned(p[bit/8+1])<<8;assert(pixels[x]==((v>>(bit%8))&63));}enc.row(pixels,out);}++shown;return true;};
 auto fwd=[&](const uint8_t*p,size_t n){forwarded.insert(forwarded.end(),p,p+n);return parser.feed(p,n,stage,present);};
 auto control=[&](const uint8_t*p){display32::Settings s;assert(display32::decode(p,"BC32",s));assert(s.fps==120&&(s.cursor&256));++configs;return true;};
 for(unsigned iter=0;iter<600;++iter){size_t mode=iter%mode33::count;auto&m=mode33::modes[mode];bool compress=(iter/mode33::count)%2;raw.resize(m.raw());for(auto&v:raw)v=compress?uint8_t(iter):uint8_t(rng());wire.assign(16,0);memcpy(wire.data(),"BC29",4);put32(wire.data()+4,0xFAF84D98);put32(wire.data()+8,++seq);put32(wire.data()+12,raw.size());
  for(size_t off=0;off<raw.size();off+=m.block()){std::vector<uint8_t>b;if(compress){b={0,raw[off]};size_t left=m.block()-1;while(left){size_t n=std::min(size_t(130),left);if(n<3){b.push_back(n-1);while(n--)b.push_back(raw[off]);break;}b.push_back(128+n-3);b.push_back(1);b.push_back(0);left-=n;}}else b.assign(raw.begin()+off,raw.begin()+off+m.block());unsigned tag=b.size()|(compress?0x8000:0);wire.push_back(tag);wire.push_back(tag>>8);wire.insert(wire.end(),b.begin(),b.end());}
  uint8_t c[4];put32(c,~parser.update(~0u,raw.data(),raw.size()));wire.insert(wire.end(),c,c+4);forwarded.clear();display32::Settings s;s.cursor=256|((iter%4)<<4)|(mode<<1)|1;s.fps=120;uint8_t cfg[32];display32::encode(cfg,"BC32",s);auto mixed=wire;mixed.insert(mixed.end(),cfg,cfg+32);
  for(size_t off=0;off<mixed.size();){size_t n=std::min(mixed.size()-off,size_t(1+rng()%2000));assert(mux.feed(mixed.data()+off,n,fwd,control));off+=n;}assert(forwarded==wire&&shown==seq&&configs==seq);
 }
 // Invalid raw size and invalid tag rejected, all legal settings preserved.
 uint8_t bad[16]={};memcpy(bad,"BC29",4);put32(bad+4,0xFAF84D98);put32(bad+8,seq+1);put32(bad+12,123);assert(!parser.feed(bad,16,stage,present));assert(!mux.feed(bad,16,fwd,control));
 for(int i=0;i<(int)mode33::count;++i)for(int cursor=0;cursor<2;++cursor){display32::Settings a,b;a.cursor=256|(3<<4)|(i<<1)|cursor;a.fps=120;uint8_t enc[32];display32::encode(enc,"BC32",a);assert(display32::decode(enc,"BC32",b)&&display32::equal(a,b));}
 // Exhaustive valid quantizer settings and invalid reserved values.
 for(int m=0;m<6;++m)for(int q=0;q<3;++q)for(int b=0;b<=8;++b)for(int d=0;d<=8;++d){display32::Settings a,c;a.cursor=256|(m<<1)|(q<<9)|(b<<11)|(d<<15)|1;uint8_t enc[32];display32::encode(enc,"BC32",a);assert(display32::decode(enc,"BC32",c)&&display32::equal(a,c));}
 assert(!display32::validFlags(256|(3<<9)));assert(!display32::validFlags(256|(9<<11)));assert(!display32::validFlags(256|(9<<15)));assert(!display32::validFlags(256|64));
 puts("PASS 1458 quantizer settings round trips and invalid-field rejection");
 // Fallback must reject high frames before staging.
 parser.reset();parser.maxRaw=RAW;uint8_t high[16]={};memcpy(high,"BC29",4);put32(high+4,0xFAF84D98);put32(high+8,1);put32(high+12,mode33::modes[4].raw());bool stagedHigh=false;assert(!parser.feed(high,16,[&](size_t,const uint8_t*){stagedHigh=true;},present)&&!stagedHigh);
 puts("PASS 600 mixed-resolution fragmented frames, raw/LZ, no-dither nearest scaling, mode settings, CRC and invalid-size rejection");
}
