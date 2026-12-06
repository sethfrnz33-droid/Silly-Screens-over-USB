#pragma once
#include "AudioQueue.h"
#include <atomic>
#include <errno.h>
#include <lwip/sockets.h>
#include <lwip/inet.h>
#include <lwip/tcp.h>
#include <fcntl.h>
#include <unistd.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
namespace sound54 {
static audio54::Queue queue;
static SemaphoreHandle_t mutex=nullptr;
static std::atomic<bool> enabled{false},online{false};
static std::atomic<uint32_t> epoch{0};
static bool started=false;
static uint8_t incoming[audio54::BYTES];
static unsigned used=0;
static bool live(uint32_t e){return enabled.load()&&epoch.load()==e;}
static void clear(){xSemaphoreTake(mutex,portMAX_DELAY);queue.clear();xSemaphoreGive(mutex);}
static bool begin(uint32_t,uint32_t n){used=0;return n==audio54::BYTES;}
static bool part(const uint8_t*p,size_t n,bool end){
 if(n>sizeof(incoming)-used)return false;
 memcpy(incoming+used,p,n);used+=n;
 if(end){if(used!=sizeof(incoming))return false;if(online.load()&&mutex){xSemaphoreTake(mutex,portMAX_DELAY);if(online.load())queue.push(incoming);xSemaphoreGive(mutex);}}
 return true;
}
static bool sendPacket(int fd,const uint8_t*p,uint32_t e){
 unsigned pos=0;uint32_t start=millis();
 while(pos<audio54::BYTES&&live(e)&&millis()-start<250){
  int n=send(fd,p+pos,audio54::BYTES-pos,MSG_DONTWAIT);
  if(n>0){pos+=unsigned(n);continue;}
  if(n==0||(errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR))return false;
  vTaskDelay(1);
 }
 if(pos!=audio54::BYTES)return false;
 // Receiver ACK bounds queued TCP audio; DSP queue is independently bounded.
 start=millis();
 while(live(e)&&millis()-start<250){
  uint8_t ack=0;int n=recv(fd,&ack,1,MSG_DONTWAIT);
  if(n==1)return ack=='A';
  if(n==0||(errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR))return false;
  vTaskDelay(1);
 }
 return false;
}
static void serve(void*){
 uint8_t packet[audio54::BYTES];
 for(;;){
  if(!enabled.load()){vTaskDelay(pdMS_TO_TICKS(50));continue;}
  uint32_t e=epoch.load();int listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
  if(listener<0){vTaskDelay(pdMS_TO_TICKS(250));continue;}
  int yes=1;setsockopt(listener,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof(yes));
  sockaddr_in addr={};addr.sin_family=AF_INET;addr.sin_port=htons(audio54::PORT);addr.sin_addr.s_addr=htonl(INADDR_ANY);
  if(fcntl(listener,F_SETFL,O_NONBLOCK)<0||bind(listener,(sockaddr*)&addr,sizeof(addr))<0||listen(listener,1)<0){close(listener);vTaskDelay(pdMS_TO_TICKS(250));continue;}
  while(live(e)){
   int fd=accept(listener,nullptr,nullptr);
   if(fd<0){vTaskDelay(pdMS_TO_TICKS(10));continue;}
   if(fcntl(fd,F_SETFL,O_NONBLOCK)<0){close(fd);continue;}
   setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,&yes,sizeof(yes));clear();online.store(true);
   while(live(e)){
    bool have=false;xSemaphoreTake(mutex,portMAX_DELAY);have=queue.pop(packet);xSemaphoreGive(mutex);
    if(have){if(!sendPacket(fd,packet,e))break;}
    else{uint8_t probe;int n=recv(fd,&probe,1,MSG_DONTWAIT);if(n>=0||(errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR))break;vTaskDelay(1);}
   }
   online.store(false);close(fd);clear();
  }
  close(listener);
 }
}
static bool start(){
 if(!started){mutex=xSemaphoreCreateMutex();if(!mutex)return false;if(xTaskCreate(serve,"3ds-audio",4096,nullptr,1,nullptr)!=pdPASS){vSemaphoreDelete(mutex);mutex=nullptr;return false;}started=true;}
 epoch.fetch_add(1);clear();enabled.store(true);return true;
}
static void stop(){enabled.store(false);epoch.fetch_add(1);online.store(false);}
}
