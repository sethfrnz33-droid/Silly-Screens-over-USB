#include "../CRT_Receiver_PWM64/StreamProtocol.h"
#include "../S3_USB_Bridge/DisplaySettings.h"
#include <vector>
#include <cassert>
#include <random>
#include <cstdio>
#include <algorithm>
using namespace stream29;
// Encode synthetic deltas with the same LZ token format as the Windows host.
static std::vector<uint8_t> pack(const uint8_t *p,size_t n){std::vector<uint8_t> b;size_t i=0;while(i<n){size_t run=1;while(i+run<n&&p[i+run]==p[i]&&run<131)++run;if(run>=4){b.push_back(0);b.push_back(p[i]);b.push_back(128+run-4);b.push_back(1);b.push_back(0);i+=run;}else{size_t k=1;while(k<128&&i+k<n){if(i+k+3<n&&p[i+k]==p[i+k+1]&&p[i+k]==p[i+k+2]&&p[i+k]==p[i+k+3])break;++k;}b.push_back(k-1);b.insert(b.end(),p+i,p+i+k);i+=k;}}return b;}
int main(){Parser p;p.init(42);display32::Mux mux;std::vector<uint8_t> staging(73728),front,raw,prev; p.reference=staging.data();uint32_t shown=0;unsigned staged=0;std::mt19937 rng(41);size_t total=0,baseline=0;const mode33::Mode* m=&mode33::modes[0];
 auto make=[&](uint32_t seq,bool useDelta){std::vector<uint8_t> w(16);memcpy(w.data(),"BC29",4);put32(w.data()+4,42);put32(w.data()+8,seq);put32(w.data()+12,raw.size());for(size_t i=0;i<raw.size();i+=m->block()){size_t n=m->block();unsigned tag=n;std::vector<uint8_t> b(raw.begin()+i,raw.begin()+i+n);if(useDelta&&prev.size()==raw.size()){std::vector<uint8_t> d(n);for(size_t j=0;j<n;++j)d[j]=raw[i+j]^prev[i+j];if(std::all_of(d.begin(),d.end(),[](uint8_t v){return v==0;})){tag=0x4000;b.clear();}else{auto z=pack(d.data(),n);if(z.size()<n){b=z;tag=0xc000|b.size();}}}w.push_back(tag);w.push_back(tag>>8);w.insert(w.end(),b.begin(),b.end());}uint8_t c[4];put32(c,~p.update(~0u,raw.data(),raw.size()));w.insert(w.end(),c,c+4);return w;};
 auto stage=[&](size_t row,const uint8_t*d){++staged;memcpy(staging.data()+row*p.mode->row(),d,p.mode->block());};auto present=[&](uint32_t id){front.assign(staging.begin(),staging.begin()+p.mode->raw());++shown;assert(id==shown);return true;};
 auto send=[&](const std::vector<uint8_t>& w){std::vector<uint8_t> delivered;auto f=[&](const uint8_t*a,size_t n){delivered.insert(delivered.end(),a,a+n);return p.feed(a,n,stage,present);};auto c=[](const uint8_t*){return false;};for(size_t i=0;i<w.size();){size_t n=std::min(w.size()-i,size_t(1+rng()%100));if(!mux.feed(w.data()+i,n,f,c))return false;i+=n;}return delivered==w;};
 for(unsigned i=1;i<=600;++i){if(i%100==1){m=&mode33::modes[(i-1)/100];raw.resize(m->raw());for(auto& b:raw)b=rng();}else if(i%3){for(int j=0;j<40;++j)raw[rng()%raw.size()]=rng();}auto w=make(i,true);if(i%100!=1&&i%3==0){assert(w.size()==20+2*m->h/8);staged=0;}assert(send(w)&&front==raw);if(i%100!=1&&i%3==0)assert(staged==0);total+=w.size();baseline+=make(i,false).size();prev=raw;}
 // Corrupt a delta CRC: the last displayed image remains valid. Reset requires an independent frame.
 raw[0]^=1;auto bad=make(601,true);bad.back()^=1;auto old=front;assert(!send(bad)&&front==old&&shown==600&&!strcmp(p.error,"CCRC"));p.reset();mux.reset();shown=0;assert(!send(make(1,true))&&!strcmp(p.error,"CREF"));p.reset();mux.reset();assert(send(make(1,false))&&front==raw);prev=raw;
 // A changed resolution cannot reference the old frame, even with a valid sequence.
 m=&mode33::modes[0];raw.resize(m->raw());auto illegal=make(2,false);illegal[16]=0;illegal[17]=0x40;assert(!send(illegal)&&shown==1);p.reset();mux.reset();shown=0;assert(send(make(1,false))&&front==raw);
 printf("PASS 600 fragmented delta/mode frames, unchanged blocks, CRC failure, mode mismatch and reconnect keyframes; synthetic sparse workload %zu vs %zu raw bytes\n",total,baseline);
}
