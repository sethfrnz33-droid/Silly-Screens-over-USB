#pragma once
#include "HandheldProtocol.h"
#include "VideoMemory.h"
#include "Input55.h"
#ifndef BRICK_HOST_TEST
#include <freertos/semphr.h>
#include <lwip/inet.h>
#include <lwip/tcp.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdlib.h>
#endif
namespace ds {
// Counters are lifetime totals (reset on S3 reboot); only the USB task writes CDC.
enum Stage {OFF=0,STARTING,LISTENING,CONNECTED,WAIT_FRAME,SENDING,DELIVERED,LISTEN_ERROR};
enum Failure {NONE=0,SOCKET_FAIL,BIND_FAIL,LISTEN_FAIL,ACCEPT_FAIL,REMOTE_CLOSE,RECV_FAIL,SEND_FAIL,IDLE_TIMEOUT,BAD_COMMAND};
static std::atomic<bool> connected{false};
static std::atomic<uint32_t> stage{OFF},failure{NONE},lastErr{0},peerIP{0},requests{0},received{0},published{0},delivered{0},decoded{0},bad{0};
static uint32_t inputSeq=0;
static std::atomic<uint32_t> clientTiming{0},sendTiming{0};
// Latest state, bounded relative movement; bit 31 means a report is available.
static std::atomic<uint32_t> mouseReport{0};
static void (*padSink)(const uint8_t*)=nullptr;static void (*keySink)(const uint8_t*)=nullptr;static void (*releaseSink)()=nullptr;
static void mouseInput(const uint8_t*p){const unsigned flags=p[2];if(flags==0x40u){if(!p[0]||p[1])return;}else if((flags&0xfcu)==0x80u){if((unsigned(p[0])|((flags&2u)<<7))>=320u||p[1]>=192u)return;}else if((flags&~3u)!=0)return;mouseReport.store(0x80000000u|uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16));}
static uint32_t takeMouse(){return mouseReport.exchange(0);}
// Absolute, lifetime upload credit: one on connection; replenish on acquire with three buffers, on release with two.
static std::atomic<uint32_t> credit{0};
static void recordFailure(uint32_t why,int err){lastErr.store(uint32_t(err));failure.store(why);}
static void appendRecord(uint8_t *p,char tag,uint32_t value){p[0]=uint8_t(tag);handheld::write32(p+1,value);}
// 11 fixed five-byte records; compatible with the original CDC framing.
static constexpr size_t DIAG_SIZE=55;
static void diagnostics(uint8_t *p,unsigned stations){
 appendRecord(p,'D',connected.load());appendRecord(p+5,'d',stage.load()|(uint32_t(stations&255)<<8)|(failure.load()<<16));
 appendRecord(p+10,'e',lastErr.load());appendRecord(p+15,'p',peerIP.load());appendRecord(p+20,'f',requests.load());
 appendRecord(p+25,'u',received.load());appendRecord(p+30,'m',published.load());appendRecord(p+35,'v',delivered.load());
 appendRecord(p+40,'g',decoded.load());appendRecord(p+45,'b',bad.load());appendRecord(p+50,'c',inputSeq);
}
#ifndef BRICK_HOST_TEST
static handheld::Mailbox mailbox;
static SemaphoreHandle_t lock=nullptr;
static std::atomic<bool> enabled{false};
static std::atomic<uint32_t> generation{0};
static bool started=false;
static bool externalBuffers=false;
// Protected by mailbox lock; low-latency sessions replenish on publish, not acquire.
static bool lowLatency=false;
static uint32_t inputSize=0,inputUsed=0;
static bool sendExact(int fd,const uint8_t*p,size_t n,uint32_t epoch){
 uint32_t start=millis();while(n&&enabled.load()&&generation.load()==epoch&&millis()-start<1500){
  int k=send(fd,p,n>8192?8192:n,MSG_DONTWAIT);if(k>0){p+=k;n-=k;}else if(k<0&&errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR){recordFailure(SEND_FAIL,errno);return false;}else {fd_set writable;FD_ZERO(&writable);FD_SET(fd,&writable);timeval wait={0,2000};select(fd+1,nullptr,&writable,nullptr,&wait);}
 }if(n&&enabled.load()&&generation.load()==epoch)recordFailure(SEND_FAIL,ETIMEDOUT);return !n;
}
static void serve(void*){
 for(;;){
  if(!enabled.load()){stage.store(OFF);vTaskDelay(pdMS_TO_TICKS(50));continue;}
  uint32_t listenerEpoch=generation.load();stage.store(STARTING);
  int listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
  if(listener<0){recordFailure(SOCKET_FAIL,errno);stage.store(LISTEN_ERROR);vTaskDelay(pdMS_TO_TICKS(250));continue;}
  if(fcntl(listener,F_SETFL,O_NONBLOCK)<0){recordFailure(SOCKET_FAIL,errno);close(listener);vTaskDelay(pdMS_TO_TICKS(250));continue;}
  int yes=1;setsockopt(listener,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof(yes));
  sockaddr_in addr={};addr.sin_family=AF_INET;addr.sin_port=htons(handheld::PORT);addr.sin_addr.s_addr=htonl(INADDR_ANY);
  if(bind(listener,(sockaddr*)&addr,sizeof(addr))<0){recordFailure(BIND_FAIL,errno);stage.store(LISTEN_ERROR);close(listener);vTaskDelay(pdMS_TO_TICKS(250));continue;}
  if(listen(listener,1)<0){recordFailure(LISTEN_FAIL,errno);stage.store(LISTEN_ERROR);close(listener);vTaskDelay(pdMS_TO_TICKS(250));continue;}
  stage.store(LISTENING);
  while(enabled.load()&&generation.load()==listenerEpoch){
   fd_set f;FD_ZERO(&f);FD_SET(listener,&f);timeval tv={0,100000};int sel=select(listener+1,&f,nullptr,nullptr,&tv);if(sel<0&&errno!=EINTR){recordFailure(ACCEPT_FAIL,errno);break;}if(sel<=0)continue;
   sockaddr_in peer={};socklen_t peerLen=sizeof(peer);int client=accept(listener,(sockaddr*)&peer,&peerLen);if(client<0){if(errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR)recordFailure(ACCEPT_FAIL,errno);continue;}
   if(!enabled.load()||generation.load()!=listenerEpoch){close(client);break;}
   if(fcntl(client,F_SETFL,O_NONBLOCK)<0){recordFailure(SOCKET_FAIL,errno);close(client);continue;}
   setsockopt(client,IPPROTO_TCP,TCP_NODELAY,&yes,sizeof(yes));peerIP.store(ntohl(peer.sin_addr.s_addr));
   failure.store(NONE);lastErr.store(0);clientTiming.store(0);sendTiming.store(0);
   xSemaphoreTake(lock,portMAX_DELAY);lowLatency=false;mailbox.clear();connected.store(true);credit.fetch_add(1);xSemaphoreGive(lock);stage.store(CONNECTED);uint32_t last=millis();bool request=false,awaitResult=false,push=false;unsigned outstanding=0;
   uint8_t input[9];unsigned inputUsed=0,inputNeed=0;char inputKind=0;uint8_t timing[4],mouse[3];unsigned timingUsed=0,mouseUsed=0;bool timingPending=false,mousePending=false,mouseSeen=false;
   unsigned pushWindow=3; // P: throughput; L: one outstanding display result
   while(enabled.load()&&generation.load()==listenerEpoch){
    if(millis()-last>=10000){recordFailure(IDLE_TIMEOUT,0);break;}
    bool progress=false;
    // Read ACKs even when a new frame is waiting. P enables continuous mode;
    // legacy F/G/B request mode remains supported for existing clients.
    if(push||!request){uint8_t commands[32];int n=recv(client,commands,sizeof(commands),MSG_DONTWAIT);
     if(n>0){last=millis();progress=true;bool valid=true;for(int i=0;i<n;i++){uint8_t cmd=commands[i];
      if(inputNeed){input[inputUsed++]=cmd;if(inputUsed==inputNeed){if(inputKind=='V'&&input55::validPad(input)&&padSink)padSink(input);if(inputKind=='U'&&input55::validKey(input)&&keySink)keySink(input);inputUsed=inputNeed=0;}continue;}
      if(mousePending){mouse[mouseUsed++]=cmd;if(mouseUsed==3){mouseInput(mouse);mouseSeen=true;mousePending=false;mouseUsed=0;}continue;}
      if(timingPending){timing[timingUsed++]=cmd;if(timingUsed==4){clientTiming.store(handheld::read32(timing));timingPending=false;timingUsed=0;}continue;}
      if((cmd=='P'||cmd=='L')&&!push&&!request&&!awaitResult){
       push=true;pushWindow=cmd=='L'?1u:3u;
       xSemaphoreTake(lock,portMAX_DELAY);
       lowLatency=cmd=='L';
       // A pre-request USB upload may already be waiting. Return its credit once.
       if(lowLatency&&externalBuffers&&mailbox.len)credit.fetch_add(1);
       xSemaphoreGive(lock);
       requests.fetch_add(1);stage.store(WAIT_FRAME);
      }
      else if(push&&(cmd=='V'||cmd=='U')){inputKind=cmd;inputNeed=cmd=='V'?input55::PAD_BYTES:input55::KEY_BYTES;inputUsed=0;}
      else if(push&&cmd=='M'){mousePending=true;mouseUsed=0;}
      else if(push&&cmd=='T'){timingPending=true;timingUsed=0;}
      else if(push&&(cmd=='G'||cmd=='B')&&outstanding){--outstanding;if(cmd=='G')decoded.fetch_add(1);else bad.fetch_add(1);}
      else if(!push&&cmd=='F'&&!request){requests.fetch_add(1);request=true;awaitResult=false;stage.store(WAIT_FRAME);}
      else if(!push&&(cmd=='G'||cmd=='B')&&awaitResult&&!request){if(cmd=='G')decoded.fetch_add(1);else bad.fetch_add(1);awaitResult=false;}
      else{recordFailure(BAD_COMMAND,cmd);valid=false;break;}}
      if(!valid)break;
     }else if(n==0){recordFailure(REMOTE_CLOSE,0);break;}else if(errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR){recordFailure(RECV_FAIL,errno);break;}}
    bool canSend=push?outstanding<pushWindow:request;
    if(canSend){uint32_t n=0,id=0;uint8_t* payload=nullptr;xSemaphoreTake(lock,portMAX_DELAY);if(mailbox.acquire(n,id)){payload=mailbox.active;if(externalBuffers&&!lowLatency)credit.fetch_add(1);}xSemaphoreGive(lock);
     if(payload){stage.store(SENDING);uint8_t *h=payload-12;memcpy(h,"BD45",4);handheld::write32(h+4,id);handheld::write32(h+8,n);uint32_t sendStart=millis();bool ok=sendExact(client,h,n+12,listenerEpoch);sendTiming.store(millis()-sendStart);xSemaphoreTake(lock,portMAX_DELAY);mailbox.release();if(ok&&!externalBuffers)credit.fetch_add(1);xSemaphoreGive(lock);if(!ok)break;delivered.fetch_add(1);if(push){++outstanding;}else{awaitResult=true;request=false;}stage.store(DELIVERED);last=millis();progress=true;}
    }
    if(!progress){
     if(canSend)vTaskDelay(1);
     else{fd_set readable;FD_ZERO(&readable);FD_SET(client,&readable);timeval wait={0,20000};select(client+1,&readable,nullptr,nullptr,&wait);}
    }
   }
   if(releaseSink){releaseSink();}
   if(mouseSeen){mouseReport.store(0x80000000u);}
   connected.store(false);close(client);xSemaphoreTake(lock,portMAX_DELAY);if(generation.load()==listenerEpoch)mailbox.clear();xSemaphoreGive(lock);stage.store(LISTENING);
  }
  close(listener);
 }
}
static bool start(){
 if(!started){const size_t slot=handheld::MAX_JPEG+12;
  uint8_t*a=videomem::external(slot),*b=videomem::external(slot),*c=videomem::external(slot);
  externalBuffers=a&&b&&c;
  if(!externalBuffers){free(a);free(b);free(c);a=(uint8_t*)malloc(slot);b=(uint8_t*)malloc(slot);c=nullptr;}
  lock=xSemaphoreCreateMutex();
  if(!a||!b||!lock){free(a);free(b);free(c);if(lock)vSemaphoreDelete(lock);lock=nullptr;return false;}
  mailbox.init(a+12,b+12,c?c+12:nullptr);if(xTaskCreate(serve,"3ds-video",4096,nullptr,1,nullptr)!=pdPASS){free(a);free(b);free(c);vSemaphoreDelete(lock);lock=nullptr;return false;}started=true;
 }
 generation.fetch_add(1);xSemaphoreTake(lock,portMAX_DELAY);mailbox.clear();xSemaphoreGive(lock);stage.store(STARTING);failure.store(NONE);lastErr.store(0);peerIP.store(0);enabled.store(true);return true;
}
static void stop(){mouseReport.store(0);enabled.store(false);generation.fetch_add(1);connected.store(false);stage.store(OFF);}
static bool begin(uint32_t id,uint32_t size){if(!enabled.load()||!size||size>handheld::MAX_JPEG)return false;inputSize=size;inputUsed=0;inputSeq=id;return true;}
static bool part(const uint8_t*p,size_t n,bool end){if(inputUsed>inputSize||n>inputSize-inputUsed)return false;memcpy(mailbox.incoming+inputUsed,p,n);inputUsed+=n;if(end){if(inputUsed!=inputSize)return false;received.fetch_add(1);xSemaphoreTake(lock,portMAX_DELAY);if(connected.load()&&mailbox.publish(inputSize,inputSeq)){published.fetch_add(1);if(lowLatency&&externalBuffers)credit.fetch_add(1);}xSemaphoreGive(lock);}return true;}
#else
static bool start(){stage.store(LISTENING);return true;}static void stop(){stage.store(OFF);}static bool begin(uint32_t id,uint32_t){inputSeq=id;return true;}static bool part(const uint8_t*,size_t,bool end){if(end)received.fetch_add(1);return true;}
#endif
}
