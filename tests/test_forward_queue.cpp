#include "../S3_USB_Bridge/ForwardQueue.h"
#include <cassert>
#include <deque>
#include <random>
#include <cstdio>
int main(){uint8_t buf[257];ForwardQueue q;q.init(buf,sizeof(buf));std::deque<uint8_t> ref;std::mt19937 r(50);for(unsigned i=0;i<50000;i++){if(r()%2){uint8_t p[100];size_t n=r()%100+1;for(size_t j=0;j<n;j++)p[j]=r();bool ok=q.push(p,n);assert(ok==(n<=sizeof(buf)-ref.size()));if(ok)ref.insert(ref.end(),p,p+n);}else{size_t n=q.contiguous();if(n){n=1+r()%n;for(size_t j=0;j<n;j++){assert(q.data()[j]==ref.front());ref.pop_front();}assert(q.consume(n));}}assert(q.used==ref.size()&&q.peak<=sizeof(buf));}q.reset();assert(!q.used&&!q.peak);q.init(nullptr,0);assert(!q.push(buf,1));puts("PASS 50000 ring operations: wrap, ordered bytes, atomic capacity rejection, reset and no-PSRAM fallback");}
