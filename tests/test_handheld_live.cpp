#define BRICK_POSIX_TEST 1
#include <atomic>
#include <chrono>
#include <thread>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <errno.h>
#include <fcntl.h>
#include "../BrickCRT-3DS/source/connect_state.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <vector>
static uint32_t millis(){using namespace std::chrono;return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();}
static void vTaskDelay(int ms){std::this_thread::sleep_for(std::chrono::milliseconds(ms));}
#define pdMS_TO_TICKS(x) (x)
#define pdPASS 1
static int xTaskCreate(void(*f)(void*),const char*,int,void*p,int,void*){std::thread(f,p).detach();return pdPASS;}
static std::atomic<bool> holdSend{false};
static int testSend(int fd,const void*p,size_t n,int flags){if(holdSend.load()){errno=EAGAIN;return -1;}return ::send(fd,p,n,flags);}
#define send testSend
#include "../S3_USB_Bridge/HandheldServer.h"
#undef send
static void waitFor(std::atomic<uint32_t>& v,uint32_t expected){for(int i=0;i<3000&&v.load()!=expected;++i)vTaskDelay(1);assert(v.load()==expected);}
static void readAll(int fd,uint8_t*p,size_t n){while(n){int k=recv(fd,p,n,0);assert(k>0);p+=k;n-=k;}}
static std::atomic<uint32_t> padCalls{0},keyCalls{0},releaseCalls{0},padWord{0},keyWord{0};
static void padCapture(const uint8_t*p){padWord.store(uint32_t(p[0])|(uint32_t(p[6])<<8)|(uint32_t(p[7])<<16)|(uint32_t(p[8])<<24));padCalls.fetch_add(1);}
static void keyCapture(const uint8_t*p){keyWord.store(uint32_t(p[0])|(uint32_t(p[2])<<8));keyCalls.fetch_add(1);}
static void released(){padWord.store(0x800);keyWord.store(0);releaseCalls.fetch_add(1);}
static void writeAll(int fd,const uint8_t*p,size_t n){while(n){int k=send(fd,p,n,0);assert(k>0);p+=k;n-=k;}}
int main(){ds::padSink=padCapture;ds::keySink=keyCapture;ds::releaseSink=released;assert(ds::start());waitFor(ds::stage,ds::LISTENING);int fd=socket(AF_INET,SOCK_STREAM,0);assert(fd>=0);timeval timeout{3,0};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(handheld::PORT);a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);assert(fcntl(fd,F_SETFL,O_NONBLOCK)==0);int rc=connect(fd,(sockaddr*)&a,sizeof(a));TcpResult result=classify_connect(rc,rc<0?errno:0);int confirmErr=0;short events=0;for(int i=0;i<3000&&result==TCP_PENDING;i++){result=confirm_connect(fd,(sockaddr*)&a,sizeof(a),&confirmErr,&events);if(result==TCP_PENDING)vTaskDelay(1);}assert(result==TCP_READY);assert(fcntl(fd,F_SETFL,0)==0);assert(send(fd,"F",1,0)==1);waitFor(ds::requests,1);waitFor(ds::credit,1);uint8_t data[]={1,2,3,4,5};holdSend.store(true);assert(ds::begin(42,sizeof(data)));assert(ds::part(data,2,false));assert(ds::part(data+2,3,true));waitFor(ds::stage,ds::SENDING);
// A two-slot mailbox cannot publish while a frame is active. No premature credit.
#ifdef BRICK_TEST_NO_PSRAM
assert(ds::credit.load()==1);
#else
assert(ds::credit.load()==2);
#endif
vTaskDelay(50);holdSend.store(false);uint8_t h[12],out[5];readAll(fd,h,12);assert(!memcmp(h,"BD45",4)&&handheld::read32(h+4)==42&&handheld::read32(h+8)==5);readAll(fd,out,5);assert(!memcmp(data,out,5));waitFor(ds::credit,2);assert(send(fd,"GF",2,0)==2);waitFor(ds::decoded,1);waitFor(ds::requests,2);assert(ds::begin(43,5)&&ds::part(data,5,true));readAll(fd,h,12);readAll(fd,out,5);assert(send(fd,"B",1,0)==1);waitFor(ds::bad,1);uint8_t diag[ds::DIAG_SIZE];ds::diagnostics(diag,2);assert(diag[0]=='D'&&handheld::read32(diag+1)==1);assert(diag[15]=='p'&&handheld::read32(diag+16)==0x7f000001);assert(diag[20]=='f'&&handheld::read32(diag+21)==2);assert(handheld::read32(diag+26)==2&&handheld::read32(diag+31)==2&&handheld::read32(diag+36)==2&&handheld::read32(diag+41)==1&&handheld::read32(diag+46)==1);// Exercise both combined and split result/request commands and large JPEG-sized payloads.
for(unsigned k=0;k<64;k++){unsigned len=k%3==0?handheld::MAX_JPEG:5600+k*170;std::vector<uint8_t> payload(len),got(len);for(unsigned i=0;i<len;i++)payload[i]=uint8_t(i*31+k);
 if(k){if(k%2==0){assert(send(fd,"G",1,0)==1);waitFor(ds::decoded,k+1);assert(send(fd,"F",1,0)==1);}else assert(send(fd,"GF",2,0)==2);}else assert(send(fd,"F",1,0)==1);
 waitFor(ds::requests,k+3);assert(ds::begin(100+k,len));for(unsigned pos=0;pos<len;){unsigned n=std::min(2920u,len-pos);assert(ds::part(payload.data()+pos,n,pos+n==len));pos+=n;}
 readAll(fd,h,12);assert(!memcmp(h,"BD45",4)&&handheld::read32(h+4)==100+k&&handheld::read32(h+8)==len);readAll(fd,got.data(),len);assert(got==payload);
}assert(send(fd,"G",1,0)==1);waitFor(ds::decoded,65);waitFor(ds::delivered,66);waitFor(ds::credit,67);
#ifdef BRICK_TEST_NO_PSRAM
 assert(!ds::externalBuffers);
#else
 assert(ds::externalBuffers);
#endif
close(fd);waitFor(ds::failure,ds::REMOTE_CLOSE);waitFor(ds::stage,ds::LISTENING);
// Continuous client: send P once, get three whole frames before any display ACK.
fd=socket(AF_INET,SOCK_STREAM,0);assert(fd>=0);setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));assert(connect(fd,(sockaddr*)&a,sizeof(a))==0);assert(send(fd,"P",1,0)==1);waitFor(ds::requests,67);waitFor(ds::credit,68);
uint32_t base=ds::delivered.load();for(unsigned i=0;i<3;i++){assert(ds::begin(500+i,5)&&ds::part(data,5,true));readAll(fd,h,12);readAll(fd,out,5);assert(handheld::read32(h+4)==500+i&&!memcmp(data,out,5));waitFor(ds::credit,69+i);}
waitFor(ds::delivered,base+3);assert(ds::begin(503,5)&&ds::part(data,5,true));vTaskDelay(100);assert(ds::delivered.load()==base+3);
// Fragment T across socket reads and release exactly one slot with G.
assert(send(fd,"GT",2,0)==2);uint8_t ticks[]={23,12,8,16};assert(send(fd,ticks,2,0)==2);vTaskDelay(10);assert(send(fd,ticks+2,2,0)==2);waitFor(ds::clientTiming,handheld::read32(ticks));readAll(fd,h,12);readAll(fd,out,5);assert(handheld::read32(h+4)==503);waitFor(ds::delivered,base+4);assert(send(fd,"GGB",3,0)==3);waitFor(ds::decoded,68);waitFor(ds::bad,2);
close(fd);waitFor(ds::failure,ds::REMOTE_CLOSE);waitFor(ds::stage,ds::LISTENING);
// Low latency: only one unacknowledged display frame; PSRAM ready slot is replaced by newest.
fd=socket(AF_INET,SOCK_STREAM,0);assert(fd>=0);setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));assert(connect(fd,(sockaddr*)&a,sizeof(a))==0);assert(send(fd,"L",1,0)==1);waitFor(ds::requests,68);uint32_t gameBase=ds::delivered.load();
assert(ds::begin(600,5)&&ds::part(data,5,true));readAll(fd,h,12);readAll(fd,out,5);assert(handheld::read32(h+4)==600);waitFor(ds::delivered,gameBase+1);
assert(ds::begin(601,5)&&ds::part(data,5,true));assert(ds::begin(602,5)&&ds::part(data,5,true));vTaskDelay(100);assert(ds::delivered.load()==gameBase+1);assert(send(fd,"G",1,0)==1);readAll(fd,h,12);readAll(fd,out,5);assert(handheld::read32(h+4)==602);waitFor(ds::delivered,gameBase+2);assert(send(fd,"G",1,0)==1);waitFor(ds::decoded,70);
// Fragmented mouse packet shares the existing command parser without disturbing timing.
uint8_t mouse[4]={'M',uint8_t(-8),12,3};assert(send(fd,mouse,2,0)==2);vTaskDelay(5);assert(ds::takeMouse()==0);assert(send(fd,mouse+2,2,0)==2);waitFor(ds::mouseReport,0x80030cf8u);assert(ds::takeMouse()==0x80030cf8u);assert(ds::takeMouse()==0);
// Exercise the actual TCP parser with input messages split at every boundary.
uint8_t padPacket[10]={'V',1,2,3,4,255,0,3,0x42,2};
uint8_t keyPacket[9]={'U',2,0,4,0,0,0,0,0};
for(unsigned split=1;split<sizeof(padPacket);split++){
 uint32_t count=padCalls.load();writeAll(fd,padPacket,split);vTaskDelay(5);assert(padCalls.load()==count);
 writeAll(fd,padPacket+split,sizeof(padPacket)-split);waitFor(padCalls,count+1);assert(padWord.load()==0x02420301);
}
for(unsigned split=1;split<sizeof(keyPacket);split++){
 uint32_t count=keyCalls.load();writeAll(fd,keyPacket,split);vTaskDelay(5);assert(keyCalls.load()==count);
 writeAll(fd,keyPacket+split,sizeof(keyPacket)-split);waitFor(keyCalls,count+1);assert(keyWord.load()==0x402);
}
// Invalid payloads are consumed without injection or corrupting the next command.
uint32_t pc=padCalls.load(),kc=keyCalls.load();uint8_t invalidPad[10];memcpy(invalidPad,padPacket,10);invalidPad[7]=9;
uint8_t invalidKey[9];memcpy(invalidKey,keyPacket,9);invalidKey[2]=1;
writeAll(fd,invalidPad,10);writeAll(fd,invalidKey,9);
writeAll(fd,padPacket,10);writeAll(fd,keyPacket,9);waitFor(padCalls,pc+1);waitFor(keyCalls,kc+1);
assert(padWord.load()==0x02420301&&keyWord.load()==0x402);
// Coalesced traffic crosses the server's 32-byte receive boundary repeatedly.
std::vector<uint8_t> burst;for(unsigned i=0;i<1024;i++){burst.insert(burst.end(),padPacket,padPacket+10);burst.insert(burst.end(),keyPacket,keyPacket+9);}
pc=padCalls.load();kc=keyCalls.load();writeAll(fd,burst.data(),burst.size());waitFor(padCalls,pc+1024);waitFor(keyCalls,kc+1024);
assert(ds::connected.load());
// Disconnect in the middle of a report: release both devices, drop partial data.
pc=padCalls.load();kc=keyCalls.load();uint32_t releases=releaseCalls.load();writeAll(fd,padPacket,5);close(fd);
waitFor(releaseCalls,releases+1);waitFor(ds::failure,ds::REMOTE_CLOSE);waitFor(ds::stage,ds::LISTENING);
assert(padCalls.load()==pc&&keyCalls.load()==kc&&padWord.load()==0x800&&keyWord.load()==0);
fd=socket(AF_INET,SOCK_STREAM,0);assert(fd>=0);assert(connect(fd,(sockaddr*)&a,sizeof(a))==0);
assert(send(fd,"L",1,0)==1);writeAll(fd,padPacket,10);writeAll(fd,keyPacket,9);waitFor(padCalls,pc+1);waitFor(keyCalls,kc+1);
releases=releaseCalls.load();ds::stop();waitFor(releaseCalls,releases+1);assert(padWord.load()==0x800&&keyWord.load()==0);close(fd);vTaskDelay(150);
puts("PASS R55 TCP input: all report splits, invalid packet rejection, 2048 coalesced reports, disconnect/reconnect, stop release callback");puts("PASS continuous stream: three frames without per-frame requests, bounded outstanding window, split timing records, ACK releases next frame");puts("PASS real loopback TCP handheld listener, peer IP, requests, fragmented producer, JPEG delivery, display/decode result, diagnostic serialization, disconnect reason");}
