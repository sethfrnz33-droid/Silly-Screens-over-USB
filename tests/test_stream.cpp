#include "../CRT_Receiver_PWM64/StreamProtocol.h"
#include "../CRT_Receiver_PWM64/PWM64.h"
#include <cassert>
#include <vector>
#include <random>
#include <cstdio>
#include <algorithm>
using namespace stream29;
constexpr uint32_t key=0xFAF84D98;
std::vector<uint8_t> makeFrame(Parser& p,const std::vector<uint8_t>& raw,uint32_t id,bool compress){
 std::vector<uint8_t> w(16);memcpy(w.data(),"BC29",4);put32(w.data()+4,key);put32(w.data()+8,id);put32(w.data()+12,RAW);
 for(size_t j=0;j<RAW;j+=BLOCK){std::vector<uint8_t> b;if(compress){ // constant-byte block: one literal then overlapping distance-1 matches
 b={0,raw[j]};size_t left=BLOCK-1;while(left){size_t n=std::min(size_t(130),left);if(n<3){b.push_back(n-1);while(n--)b.push_back(raw[j]);break;}b.push_back(128+n-3);b.push_back(1);b.push_back(0);left-=n;}}
 else b.assign(raw.begin()+j,raw.begin()+j+BLOCK);
 unsigned tag=b.size()|(compress?0x8000:0);w.push_back(tag&255);w.push_back(tag>>8);w.insert(w.end(),b.begin(),b.end());}
 uint8_t c[4];put32(c,~p.update(~0u,raw.data(),RAW));w.insert(w.end(),c,c+4);return w;
}
int main(){Parser p;p.init(key);std::mt19937 rng(28);std::vector<uint8_t> raw(RAW),staged(RAW),front(RAW,0);unsigned shown=0;
 auto stage=[&](size_t row,const uint8_t*d){assert(row+ROWS<=H);memcpy(staged.data()+row*ROW,d,BLOCK);};auto present=[&](uint32_t id){assert(id==shown+1);front=staged;++shown;return true;};
 auto feed=[&](const std::vector<uint8_t>& wire){for(size_t i=0;i<wire.size();){size_t n=std::min(wire.size()-i,size_t(1+rng()%1500));if(!p.feed(wire.data()+i,n,stage,present))return false;i+=n;}return true;};
 for(unsigned id=1;id<=1000;++id){bool c=id%2;for(auto&v:raw)v=c?uint8_t(id):uint8_t(rng());auto w=makeFrame(p,raw,id,c);assert(w.size()<=MAX_WIRE);assert(feed(w));assert(front==raw&&!p.partial());}
 auto prev=front;auto bad=makeFrame(p,raw,1001,false);bad.back()^=1;assert(!feed(bad));assert(front==prev&&shown==1000);p.reset();shown=0;
 auto w=makeFrame(p,raw,1,false);assert(p.feed(w.data(),w.size()/2,stage,present));assert(p.partial()&&front==prev);p.reset();assert(feed(w)&&shown==1);
 auto next=makeFrame(p,raw,2,false);next[16]=0;next[17]=0x40;assert(!feed(next)&&shown==1);p.reset();shown=0;auto invalid=makeFrame(p,raw,2,false);assert(!feed(invalid)&&shown==0);p.reset();
 auto one=makeFrame(p,raw,1,false);auto two=makeFrame(p,raw,2,false);one.insert(one.end(),two.begin(),two.end());assert(p.feed(one.data(),one.size(),stage,present)&&shown==2);
 pwm64::Encoder enc;enc.init(true,true);uint8_t packed[ROW],logical[W],out[pwm64::STRIDE+2];for(int offset=0;offset<64;++offset){for(size_t x=0;x<W;x+=4){uint32_t v=0;for(unsigned j=0;j<4;++j)v|=uint32_t((x+j+offset)&63)<<(6*j);for(unsigned j=0;j<3;++j)packed[x/4*3+j]=v>>(8*j);}unpack(packed,logical);out[0]=99;out[sizeof(out)-1]=42;enc.row(logical,out+1);assert(out[0]==99&&out[sizeof(out)-1]==42);for(size_t x=0;x<W;++x){assert(logical[x]==((x+offset)&63));for(unsigned phase=0;phase<3;++phase){unsigned px=x*3+phase,off=px/8*3+1;uint32_t val=out[off]|(uint32_t(out[off+1])<<8)|(uint32_t(out[off+2])<<16);assert(((val>>(21-(px%8)*3))&7)==pwm64::sample(logical[x],phase,true,true));}}}
 puts("PASS 1000 fragmented frames (raw/LZ), CRC rejection, partial-frame reconnect, invalid tag/sequence rejection, coalesced frames, all 64 PWM colours and packed rows");
}
