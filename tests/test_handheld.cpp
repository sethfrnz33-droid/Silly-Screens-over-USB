#include "../S3_USB_Bridge/DisplaySettings.h"
#include <cassert>
#include <vector>
#include <algorithm>
#include <cstdio>
static std::vector<uint8_t> jpg;static uint32_t expected,id;static unsigned done;
static bool begin(uint32_t s,uint32_t n){jpg.clear();expected=n;id=s;return true;}
static bool part(const uint8_t*p,size_t n,bool end){jpg.insert(jpg.end(),p,p+n);if(end){assert(jpg.size()==expected);++done;}return true;}
int main(){
 using namespace display32;std::vector<uint8_t> raw(mode33::modes[0].raw(),0x42),crt(16);memcpy(crt.data(),"BC29",4);put(crt.data()+12,raw.size());
 size_t block=mode33::modes[0].block();for(size_t p=0;p<raw.size();p+=block){crt.push_back(block&255);crt.push_back(block>>8);crt.insert(crt.end(),raw.begin()+p,raw.begin()+p+block);}crt.resize(crt.size()+4);
 std::vector<uint8_t> payload(handheld::MAX_JPEG);for(size_t i=0;i<payload.size();i++)payload[i]=(i*31)&255;memcpy(payload.data()+8,"BC29BC32BD45BC43",16);
 std::vector<uint8_t> ds(12);memcpy(ds.data(),"BD45",4);put(ds.data()+4,123);put(ds.data()+8,payload.size());ds.insert(ds.end(),payload.begin(),payload.end());
 uint8_t cfg[SIZE];encode(cfg,"BC32",Settings());std::vector<uint8_t> mixed=crt;mixed.insert(mixed.end(),ds.begin(),ds.end());mixed.insert(mixed.end(),cfg,cfg+SIZE);mixed.insert(mixed.end(),crt.begin(),crt.end());
 for(size_t step=1;step<=256;++step){Mux m;m.jpegBegin=begin;m.jpegPart=part;done=0;std::vector<uint8_t> f;unsigned saves=0;for(size_t p=0;p<mixed.size();p+=step)assert(m.feed(mixed.data()+p,std::min(step,mixed.size()-p),[&](const uint8_t*p,size_t n){f.insert(f.end(),p,p+n);return true;},[&](const uint8_t*p){++saves;return !memcmp(cfg,p,SIZE);}));assert(done==1&&id==123&&jpg==payload&&saves==1&&f.size()==crt.size()*2&&std::equal(crt.begin(),crt.end(),f.begin())&&std::equal(crt.begin(),crt.end(),f.begin()+crt.size()));}
 Mux m;m.jpegBegin=begin;m.jpegPart=part;auto f=[](const uint8_t*,size_t){return true;};uint8_t bad[12]={'B','D','4','5'};put(bad+8,handheld::MAX_JPEG+1);assert(!m.feed(bad,12,f,[](const uint8_t*){return true;}));m.reset();put(bad+8,0);assert(!m.feed(bad,12,f,[](const uint8_t*){return true;}));m.reset();m.jpegBegin=nullptr;assert(!m.feed(ds.data(),ds.size(),f,[](const uint8_t*){return true;}));
 // Mailbox latest replaces old queued frame; in-flight memory cannot be overwritten.
 uint8_t a[handheld::MAX_JPEG],b[handheld::MAX_JPEG];handheld::Mailbox box;box.init(a,b);uint32_t n,s;assert(!box.acquire(n,s));box.incoming[0]=1;assert(box.publish(10,1));box.incoming[0]=2;assert(box.publish(20,2));assert(box.acquire(n,s)&&n==20&&s==2&&box.ready[0]==2);box.incoming[0]=3;assert(!box.publish(30,3)&&box.ready[0]==2);box.clear();assert(box.busy);box.release();assert(!box.acquire(n,s));assert(box.publish(30,3));assert(box.acquire(n,s)&&s==3&&box.ready[0]==3);box.release();assert(!box.publish(handheld::MAX_JPEG+1,4));
 // Triple-buffer ownership under simultaneous publish and send: in-flight bytes never change.
 uint8_t c[handheld::MAX_JPEG];box.init(a,b,c);box.incoming[0]=7;assert(box.publish(10,7));assert(box.acquire(n,s)&&s==7);auto* inflight=box.active;
 for(unsigned j=8;j<1000;j++){box.incoming[0]=uint8_t(j);assert(box.publish(12,j));assert(box.active==inflight&&inflight[0]==7&&box.incoming!=inflight&&box.ready!=inflight);}
 box.release();assert(box.acquire(n,s)&&s==999&&box.active[0]==uint8_t(999));box.incoming[0]=0x55;assert(box.publish(1,1000));box.clear();assert(box.active[0]==uint8_t(999));box.release();assert(!box.acquire(n,s));
 puts("PASS 992 triple-buffer replacements during transmission; no in-flight corruption, latest wins, clear preserves active");
 puts("PASS 256 fragmentation patterns, CRT/JPEG/config separation, embedded magic, oversize and disabled JPEG rejection, bounded latest-frame mailbox");
}
