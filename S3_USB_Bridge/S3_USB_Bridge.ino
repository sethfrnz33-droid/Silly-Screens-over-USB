#include <Arduino.h>
#include <WiFi.h>
#include <USB.h>
#include <USBCDC.h>
#include "tusb.h"
#include <Preferences.h>
#include "DisplaySettings.h"
#include "LinkConfig.h"
#include <lwip/sockets.h>
#include <errno.h>
#include <atomic>
#include <esp_system.h>
#include "SessionRecovery.h"
#include "ForwardQueue.h"
#include "VideoMemory.h"
#ifndef BRICK_HOST_TEST
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif
#include "HandheldServer.h"
#include "LocalNetwork.h"

// ESP32-S3, Arduino ESP32 2.0.17, native TinyUSB device CDC.
#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error Select an ESP32-S3 board.
#endif
#if !ARDUINO_USB_CDC_ON_BOOT || ARDUINO_USB_MODE
#error Enable USB CDC On Boot and select USB-OTG (TinyUSB).
#endif

static const IPAddress AP_IP(192,168,83,1), CRT_IP(192,168,83,2), MASK(255,255,255,0), DHCP_START(192,168,83,100);
static const char OPEN_MAGIC[]="BR43OPEN";
static WiFiClient crt;
static constexpr size_t USB_BATCH=2920;
// The R20 bridge used a 49152-byte Arduino CDC queue. Reserve enough
// for the largest BC29 frame if possible; the PC limits two-frame bursts to 44KB.
static constexpr size_t RX_FULL=81920, RX_LEGACY=49152;
static size_t rxCapacity=0;
static uint32_t psramFlags=0;
static std::atomic<bool> overflow{false};
static std::atomic<uint32_t> disconnectEpoch{0}, loopHeartbeat{0};
static uint32_t activeEpoch=0, observedEpoch=0;
static RecoveryState recovery;
static bool sessionActive=false;
static bool guardArmed=false;
static ForwardQueue forwardQueue;
static constexpr size_t FORWARD_CAPACITY=256*1024;
static uint32_t forwardProgress=0;
static bool forwardBlocked=false;
static void heartbeat(){loopHeartbeat.store(millis());}
#ifndef BRICK_HOST_TEST
static void usbSupervisor(void*){
  for(;;){vTaskDelay(pdMS_TO_TICKS(250));
    if(RecoveryState::loopStalled(millis(),loopHeartbeat.load()))ESP.restart();
  }
}
#endif
static const char TEST_MAGIC[]="BR43TEST";
static size_t testUsed=0;
void onCDC(void *,esp_event_base_t,int32_t id,void *){
  if(id==ARDUINO_USB_CDC_RX_OVERFLOW_EVENT)overflow.store(true);
  if(id==ARDUINO_USB_CDC_DISCONNECTED_EVENT)disconnectEpoch.fetch_add(1);
}
static uint8_t data[USB_BATCH], reverseData[5];
static size_t reverseUsed=0;
static const char* fault="IDLE";static char remoteFault[5];
static int socketError=0;
static const char* peerFault(const char* tcp){return WiFi.softAPgetStationNum()?tcp:"WIFI";}
static uint32_t chunks=0, ackCount=0, stalls=0,tcpUs=0,queuePeak=0;
static bool streaming=false;
static bool wasConnected=false;
static bool apReady=false;
static uint32_t lastAP=0;
static size_t magicUsed=0, getUsed=0, bothUsed=0, onlyUsed=0;
static const char BOTH_MAGIC[]="BR45BOTH", ONLY_MAGIC[]="BR45ONLY";
static bool dsEnabled=false, dsOnly=false;
static const char GET_MAGIC[]="BR43GET!";
static Preferences prefs;
static bool prefsReady=false, hasSettings=false;
static display32::Settings saved;
static display32::Mux mux;
static const char* openError="NOAP!!!!";
static uint32_t statusAt=0;

// Restore R20's stock CDC receive callback and buffered Serial.read().
// Only the short, single-owner TX replies use the bounded TinyUSB FIFO writer.
bool usbOnline(){return bool(Serial)&&tud_cdc_n_connected(0)&&(!sessionActive||activeEpoch==disconnectEpoch.load());}
void drainUSB(){
  // Never let garbage from a failed session keep the loop occupied indefinitely.
  uint32_t start=millis();size_t drained=0;
  while(Serial.available()>0&&drained<RX_FULL&&millis()-start<250){
    size_t n=Serial.read(data,min(sizeof(data),size_t(Serial.available())));
    if(!n||n>sizeof(data))break;drained+=n;heartbeat();yield();
  }
}
void clearUSB(){drainUSB();tud_cdc_n_write_clear(0);}
void logStatus(const char *msg){Serial0.println(msg);}
void startAP(){
  lastAP=millis();WiFi.persistent(false);WiFi.mode(WIFI_AP);WiFi.setSleep(false);
  apReady=WiFi.softAPConfig(AP_IP,AP_IP,MASK,DHCP_START)&&WiFi.softAP(LINK_SSID,nullptr,6,false,2);
  if(apReady)apnet::start();
  logStatus(apReady?"R52 S3 open AP 192.168.83.1 | DHCP .100+ | CRT .2":"R47 S3 AP start FAILED");
}
bool writeCDC(const uint8_t *p,size_t n){
  uint32_t start=millis();
  while(n&&usbOnline()&&millis()-start<2000){
    heartbeat();
    size_t room=tud_cdc_n_write_available(0);
    size_t offered=min(n,room);
    size_t k=offered?tud_cdc_n_write(0,p,offered):0;
    if(k>offered)return false;
    if(k){p+=k;n-=k;}
    else{tud_cdc_n_write_flush(0);delay(1);}
  }
  tud_cdc_n_write_flush(0);
  return n==0;
}
void loadSettings(){
  prefsReady=prefs.begin("brickcrt",false);hasSettings=false;saved=display32::Settings();
  uint8_t b[display32::SIZE];
  if(prefsReady&&prefs.getBytesLength("display32")==sizeof(b)&&prefs.getBytes("display32",b,sizeof(b))==sizeof(b))hasSettings=display32::decode(b,"BC32",saved);
  logStatus(hasSettings?"R45 settings restored from S3 flash":prefsReady?"R45 no saved settings":"R45 NVS unavailable");
}
bool replySettings(){uint8_t b[display32::SIZE];display32::encode(b,hasSettings?"BS32":"BN32",saved);return writeCDC(b,sizeof(b));}
bool saveSettings(const uint8_t*b){
  display32::Settings next;bool ok=prefsReady&&display32::decode(b,"BC32",next);
  if(ok&&(!hasSettings||!display32::equal(saved,next))){ok=prefs.putBytes("display32",b,display32::SIZE)==display32::SIZE;if(ok){saved=next;hasSettings=true;}}
  uint8_t reply[5]={'S'};memcpy(reply+1,ok?"OK32":"ER32",4);return writeCDC(reply,5);
}
// Only complete five-byte CRT ACK records are emitted to USB. Never insert
// a chunk credit between fragmented bytes of a genuine display ACK.
bool pumpACK(){
  // Single socket reader, no WiFiClient prefetch or zero-length connected() probe.
  for(unsigned budget=0;budget<128;++budget){
    int n=recv(crt.fd(),reverseData+reverseUsed,sizeof(reverseData)-reverseUsed,MSG_DONTWAIT);
    if(n==0){fault=peerFault("FIN!");return false;}
    if(n<0){const int e=errno;if(e==EINTR)continue;if(e==EAGAIN||e==EWOULDBLOCK)break;socketError=e;fault=peerFault(e==ECONNRESET?"RST!":"TCPR");return false;}
    reverseUsed+=size_t(n);
    if(reverseUsed==sizeof(reverseData)){
      const uint8_t type=reverseData[0];
      if(type=='E'){memcpy(remoteFault,reverseData+1,4);remoteFault[4]=0;reverseUsed=0;fault=remoteFault;return false;}
      if(type!='A'&&type!='R'&&type!='I'){fault="ACK!";return false;}
      // Diagnostic traffic is expendable; the display ACK is not.
      if(type=='A'||tud_cdc_n_write_available(0)>=sizeof(reverseData)){
        if(!writeCDC(reverseData,sizeof(reverseData))){fault="USBT";return false;}
      }
      reverseUsed=0;if(type=='A')++ackCount;
    }
  }
  return true;
}
bool healthy(){
  if(!usbOnline()){fault="USB!";return false;}
  if(overflow.load()){fault="OVER";return false;}
  if(!dsOnly&&crt.fd()<0){fault=peerFault("SOCK");return false;}
  return true;
}
bool writeTCP(const uint8_t *p,size_t n){
  uint32_t last=millis(), start=micros();
  while(n&&healthy()){
    heartbeat();
    int k=send(crt.fd(),p,n,MSG_DONTWAIT);
    if(k>0){p+=k;n-=k;last=millis();}
    else if(k==0||errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR){
      ++stalls;if(streaming&&!pumpACK())return false;
      if(millis()-last>=5000){fault="TCPW";return false;}delay(1);
    }else{socketError=errno;fault=peerFault(errno==ECONNRESET?"RST!":"TCPW");return false;}
  }
  tcpUs+=micros()-start;return n==0;
}
// Keep the USB parser independent of TCP backpressure. A byte queue retains
// the original CRT frame order (including delta dependencies). Only this task
// touches the CRT socket, and it never drops queued bytes to catch up.
static bool enqueueCRT(const uint8_t*p,size_t n){
 if(!forwardQueue.capacity)return writeTCP(p,n); // legacy no-PSRAM fallback
 if(!forwardQueue.used){forwardProgress=millis();forwardBlocked=false;}
 if(!forwardQueue.push(p,n)){fault="QFUL";return false;}return true;
}
static bool pumpCRT(bool&progress){
 if(!forwardQueue.used)return true;
 for(unsigned budget=0;budget<4&&forwardQueue.used;++budget){
  uint32_t t=micros();size_t n=min(size_t(2920),forwardQueue.contiguous());
  int k=send(crt.fd(),forwardQueue.data(),n,MSG_DONTWAIT);tcpUs+=micros()-t;
  if(k>0){if(size_t(k)>n||!forwardQueue.consume(k)){fault="TCPW";return false;}forwardProgress=millis();forwardBlocked=false;progress=true;}
  else if(k==0||errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR){++stalls;forwardBlocked=true;if(millis()-forwardProgress>=5000){fault="TCPW";return false;}break;}
  else{socketError=errno;fault=peerFault(errno==ECONNRESET?"RST!":"TCPW");return false;}
 }
 return true;
}
static bool flushCRT(){
 while(forwardQueue.used){heartbeat();if(!healthy()||!pumpACK())return false;bool progress=false;if(!pumpCRT(progress))return false;if(!progress)delay(1);else yield();}
 return pumpACK();
}
bool openCRT(){
  uint32_t started=millis(),lastLog=0;
  openError="NOAP!!!!";
  while(usbOnline()&&millis()-started<60000){
    heartbeat();
    if(sessionActive&&recovery.due(millis()))return false;
    if(!apReady){if(millis()-lastAP>=2000)startAP();delay(100);continue;}
    if(WiFi.softAPgetStationNum()==0){openError="NOSTA!!!";delay(100);continue;}
    openError="NOTCP!!!";
    if(millis()-lastLog>=2000){logStatus("CRT station present; connecting TCP 4777");lastLog=millis();}
    if(!crt.connect(CRT_IP,LINK_PORT,750)){crt.stop();delay(250);continue;}
    crt.setNoDelay(true);crt.setTimeout(1);openError="NOHELLO!";
    uint8_t hello[8];size_t used=0;uint32_t t=millis();
    while(usbOnline()&&used<8&&millis()-t<2000){int n=recv(crt.fd(),hello+used,8-used,MSG_DONTWAIT);if(n>0)used+=n;else if(n==0)break;else if(errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR)delay(1);else break;}
    if(used==8&&(memcmp(hello,"BC44",4)==0||memcmp(hello,"BC42",4)==0||memcmp(hello,"BC41",4)==0)&&hello[4]==0&&hello[5]==1&&((hello[6]==192&&hello[7]==0)||(hello[6]==128&&hello[7]==1))){
      if(rxCapacity<RX_FULL&&hello[7]==1){hello[6]=192;hello[7]=0;logStatus("USB RAM fallback: restrict source modes to 256x192");}
      logStatus("CRT PWM64 handshake OK; streaming");bool ok=writeCDC(hello,8);if(ok)recovery.opened();return ok;
    }
    if(used==8){
      if(memcmp(hello,"VIDFAIL!",8)==0){openError="VIDFAIL!";crt.stop();return false;}
      if(memcmp(hello,"IVADWAIT",8)==0){openError="IVADWAIT";crt.stop();return false;}
      openError="BADHELLO";
    }
    crt.stop();delay(250);
  }
  return false;
}
// R20-style continuous byte pump: aggregate CDC packets, flush short tails,
// no USB-only credits or frame-sized blocking reads. The host bounds the
// outstanding bytes below the allocated CDC queue; overflow aborts the session.
static bool dsPart(const uint8_t*p,size_t n,bool end){
 if(!ds::part(p,n,end))return false;if(end){uint8_t a[5]={'J'};display32::put(a+1,ds::inputSeq);if(!writeCDC(a,5)){fault="USBT";return false;}return true;}return true;
}
void stream(){
  uint32_t report=millis(),last=report,bytes=0,started=0,lastYield=micros();
  size_t pending=0;
  chunks=ackCount=stalls=tcpUs=queuePeak=0;reverseUsed=0;socketError=0;fault="IDLE";streaming=true;forwardQueue.reset();forwardBlocked=false;mux.reset();mux.jpegBegin=dsEnabled?ds::begin:nullptr;mux.jpegPart=dsEnabled?dsPart:nullptr;
  uint32_t dsReport=millis()-500,netReport=millis()-500,memReport=millis()-500,creditSent=0;bool creditKnown=false,connectionSent=false;
  while(usbOnline()&&!overflow.load()){
    heartbeat();
    if((!dsOnly&&!pumpACK())||!healthy())break;
    if(dsEnabled){bool online=ds::connected.load();uint32_t credit=ds::credit.load();
      if((!creditKnown||creditSent!=credit||connectionSent!=online)&&tud_cdc_n_write_available(0)>=10){
        uint8_t d[10];ds::appendRecord(d,'D',online);ds::appendRecord(d+5,'K',credit);
        if(!writeCDC(d,sizeof(d))){fault="USBT";break;}creditSent=credit;connectionSent=online;creditKnown=true;
      }
    }
    if(dsEnabled&&millis()-dsReport>=500&&tud_cdc_n_write_available(0)>=ds::DIAG_SIZE){uint8_t d[ds::DIAG_SIZE];ds::diagnostics(d,WiFi.softAPgetStationNum());if(!writeCDC(d,sizeof(d))){fault="USBT";break;}dsReport=millis();}
    if(dsEnabled&&millis()-netReport>=500&&tud_cdc_n_write_available(0)>=apnet::DIAG_SIZE){uint8_t d[apnet::DIAG_SIZE];apnet::diagnostics(d);if(!writeCDC(d,sizeof(d))){fault="USBT";break;}netReport=millis();}
    if(millis()-memReport>=500&&tud_cdc_n_write_available(0)>=45){
      uint8_t d[45];ds::appendRecord(d,'X',uint32_t(videomem::freeExternal()/1024));ds::appendRecord(d+5,'Y',uint32_t(forwardQueue.used));ds::appendRecord(d+10,'Z',uint32_t(forwardQueue.peak));ds::appendRecord(d+15,'r',uint32_t(esp_reset_reason()));ds::appendRecord(d+20,'H',min(65535u,unsigned(ESP.getFreeHeap()/1024u)) | (min(65535u,unsigned(ESP.getMinFreeHeap()/1024u))<<16));
      ds::appendRecord(d+25,'P',uint32_t(videomem::totalExternal()/1024));ds::appendRecord(d+30,'a',psramFlags);ds::appendRecord(d+35,'t',ds::clientTiming.load());ds::appendRecord(d+40,'j',ds::sendTiming.load());
      if(!writeCDC(d,sizeof(d))){fault="USBT";break;}memReport=millis();
    }
    bool progress=false;
    if(!dsOnly&&!pumpCRT(progress))break;
    int avail=Serial.available();if(avail>0&&uint32_t(avail)>queuePeak)queuePeak=avail;
    if(avail>0&&pending<sizeof(data)){
      if(!pending)started=micros();
      size_t offered=min(size_t(avail),sizeof(data)-pending);
      size_t n=Serial.read(data+pending,offered);
      if(n>offered){fault="USBR";break;}
      pending+=n;progress=progress||n>0;
    }
    if(pending&&(pending==sizeof(data)||micros()-started>=2000u)){
      fault="FRAM";
      if(!mux.feed(data,pending,[](const uint8_t*p,size_t n){return !dsOnly&&enqueueCRT(p,n);},[](const uint8_t*p){if(saveSettings(p))return true;fault="USBT";return false;}))break;
      bytes+=pending;pending=0;++chunks;progress=true;
      if(mux.stopped){if(dsOnly||flushCRT())fault="STOP";break;}
    }
    if(progress)last=millis();
    if(!dsOnly&&millis()-last>=5000){fault="IDLE";break;}
    // Idle 3DS-only sessions are valid, including clients joining long after OPEN.
    // Only a partially received USB envelope is subject to an ingress timeout.
    if(dsOnly&&(pending||mux.phase!=display32::Mux::Prefix||mux.used)&&millis()-last>=5000){fault="PART";break;}
    if(!progress||forwardBlocked||micros()-lastYield>=4000u){delay(1);lastYield=micros();}else yield();
    if(millis()-report>=5000){Serial0.printf("R45 S3 %.2f Mbit/s | batches %u | display ACKs %u | TCP waits %u | heap %u\n",bytes*8.0/(millis()-report)/1000.0,(unsigned)chunks,(unsigned)ackCount,(unsigned)stalls,(unsigned)ESP.getFreeHeap());Serial0.printf("R44 TCP send time %u ms/interval | USB queue peak %u bytes\n",(unsigned)(tcpUs/1000),(unsigned)queuePeak);// W: percentage of elapsed interval spent inside TCP send; Q: peak USB RX bytes.
      uint8_t diag[15]={'W',0,0,0,0,'Q',0,0,0,0,'H',0,0,0,0};
      uint32_t elapsed=millis()-report;display32::put(diag+1,elapsed?uint32_t(uint64_t(tcpUs)*100u/(uint64_t(elapsed)*1000u)):0);display32::put(diag+6,queuePeak);
      display32::put(diag+11, min(65535u,unsigned(ESP.getFreeHeap()/1024u)) | (min(65535u,unsigned(ESP.getMinFreeHeap()/1024u))<<16));
      // Best effort: never wait for optional telemetry if the USB FIFO is full.
      if(tud_cdc_n_write_available(0)>=sizeof(diag)&&!writeCDC(diag,sizeof(diag))){fault="USBT";break;}
      tcpUs=queuePeak=0;report=millis();bytes=0;}
  }
  if(strcmp(fault,"STOP")!=0){if(!usbOnline())fault="USB!";else if(overflow.load())fault="OVER";}
  streaming=false;crt.stop();if(dsEnabled)ds::stop();
  Serial0.printf("R44 link ended: %s | batches %u | display ACKs %u | TCP waits %u | stations %d | RX queued %d | heap %u\n",fault,(unsigned)chunks,(unsigned)ackCount,(unsigned)stalls,WiFi.softAPgetStationNum(),Serial.available(),(unsigned)ESP.getFreeHeap());
  Serial0.printf("R44 last socket errno %d\n",socketError);
  if(usbOnline()){uint8_t error[5]={uint8_t(!strcmp(fault,"STOP")?'S':'E')};memcpy(error+1,fault,4);writeCDC(error,5);}
  // A failed live session must either receive a new valid OPEN or reset the
  // S3 autonomously. No reboot loop when no stream has ever been started.
  if(strcmp(fault,"STOP")!=0)recovery.failed(millis());
#ifndef BRICK_HOST_TEST
  // A full/failed USB reply means the current CDC session cannot be trusted.
  // Re-enumerate instead of repeatedly accepting an unresponsive control path.
  if(!strcmp(fault,"USBT")||!strcmp(fault,"OVER")){delay(50);ESP.restart();}
#endif
}
// Separate USB-only test: 16 x 32768 bytes, checked end-to-end; each block
// fits even the fallback queue. No socket, no CRT, no writes to NVS.
void benchmarkUSB(){
  overflow.store(false);
  const uint8_t ready[8]={'U','S','B','4','3','O','K','!'};
  if(!writeCDC(ready,sizeof(ready)))return;
  for(uint32_t block=0;block<16;++block){
    size_t pos=0;uint32_t last=millis();
    while(pos<32768&&usbOnline()&&!overflow.load()&&millis()-last<5000){
      heartbeat();
      int a=Serial.available();
      if(a<=0){delay(1);continue;}
      size_t want=min(sizeof(data),min(size_t(a),size_t(32768-pos)));
      size_t n=Serial.read(data,want);if(n>want)return;
      if(!n){delay(1);continue;}
      for(size_t i=0;i<n;++i)if(data[i]!=uint8_t((pos+i+block*17u)*29u+7u)){
        const uint8_t e[5]={'E','D','A','T','A'};writeCDC(e,5);return;
      }
      pos+=n;last=millis();yield();
    }
    if(pos!=32768||overflow.load()){
      const uint8_t e[5]={'E','O','V','E','R'};writeCDC(e,5);return;
    }
    uint8_t ack[5]={'B'};display32::put(ack+1,block+1);if(!writeCDC(ack,5))return;
  }
}
void setup(){
  Serial0.begin(115200);Serial.setDebugOutput(false);Serial0.setDebugOutput(true);
  Serial.enableReboot(false);
#ifndef BRICK_HOST_TEST
  // Arduino's own PSRAM initialization (only for a PSRAM-enabled build).
  // Report compile-time configuration separately from actual heap registration.
#ifdef BOARD_HAS_PSRAM
  psramFlags|=1;
#endif
#if CONFIG_SPIRAM_SUPPORT || CONFIG_SPIRAM
  psramFlags|=2;
#endif
#ifdef CONFIG_SPIRAM_BOOT_INIT
  psramFlags|=16;
#endif
#ifdef CONFIG_SPIRAM_MODE_OCT
  psramFlags|=32;
#endif
#ifdef CONFIG_SPIRAM_MODE_QUAD
  psramFlags|=64;
#endif
#ifdef BOARD_HAS_PSRAM
  if(psramInit())psramFlags|=8;
#endif
  if(psramFound())psramFlags|=4;
  Serial0.printf("R52 PSRAM flags 0x%02X | chip %s | registered %u bytes | free %u bytes\n",(unsigned)psramFlags,ESP.getChipModel(),(unsigned)videomem::totalExternal(),(unsigned)videomem::freeExternal());
#endif
  // Allocate the CRT forwarding ring in PSRAM before Wi-Fi, never consume
  // internal DMA/network RAM for this large optional buffer.
  forwardQueue.init(videomem::external(FORWARD_CAPACITY),FORWARD_CAPACITY);
  Serial0.printf("R52 PSRAM free %u KiB | CRT forwarding ring %u bytes\n",(unsigned)(videomem::freeExternal()/1024),(unsigned)forwardQueue.capacity);
  // Allocate before Wi-Fi. Never detach the Arduino USB callbacks.
  rxCapacity=Serial.setRxBufferSize(RX_FULL);
  if(rxCapacity!=RX_FULL)rxCapacity=Serial.setRxBufferSize(RX_LEGACY);
  if(rxCapacity!=RX_FULL&&rxCapacity!=RX_LEGACY){
    rxCapacity=0;logStatus("R44 USB RX allocation FAILED; restart with adequate heap");
  }
  Serial.onEvent(ARDUINO_USB_CDC_RX_OVERFLOW_EVENT,onCDC);
  Serial.onEvent(ARDUINO_USB_CDC_DISCONNECTED_EVENT,onCDC);
  Serial.setTxTimeoutMs(1000);Serial.begin(115200);
  Serial0.printf("R52 buffered CDC | queue %u | boot reset reason %d | heap %u\n",(unsigned)rxCapacity,(int)esp_reset_reason(),(unsigned)ESP.getFreeHeap());
  loadSettings();startAP();heartbeat();
#ifndef BRICK_HOST_TEST
  guardArmed=xTaskCreate(usbSupervisor,"usb-recovery",2048,nullptr,2,nullptr)==pdPASS;
  if(!guardArmed)logStatus("R44 supervisor allocation failed; timed session recovery still enabled");
#endif
}
void loop(){
  heartbeat();
  if(recovery.due(millis())){logStatus("R44 recovery: no successful OPEN after stream fault; reboot S3");ESP.restart();return;}
  // An epoch catches a close/reopen even if the bridge never observed DTR low.
  uint32_t epoch=disconnectEpoch.load();
  if(epoch!=observedEpoch){observedEpoch=epoch;magicUsed=getUsed=testUsed=bothUsed=onlyUsed=0;clearUSB();overflow.store(false);wasConnected=false;}
  if(!apReady&&millis()-lastAP>=2000)startAP();
  if(millis()-statusAt>=3000){statusAt=millis();Serial0.printf("R45 S3 | AP=%d stations=%d heap=%u\n",apReady,WiFi.softAPgetStationNum(),(unsigned)ESP.getFreeHeap());}
  if(!usbOnline()){
    magicUsed=getUsed=testUsed=bothUsed=onlyUsed=0;
    if(wasConnected){clearUSB();overflow.store(false);wasConnected=false;}
    delay(1);return;
  }
  wasConnected=true;
  for(size_t scanned=0;scanned<USB_BATCH&&Serial.available()>0;++scanned){
    int c=Serial.read();if(c<0)break;
    if(c==TEST_MAGIC[testUsed])++testUsed;else testUsed=(c==TEST_MAGIC[0])?1:0;
    if(testUsed==sizeof(TEST_MAGIC)-1){testUsed=magicUsed=getUsed=0;if(rxCapacity)benchmarkUSB();else writeCDC((const uint8_t*)"NOMEMUSB",8);drainUSB();break;}
    if(c==GET_MAGIC[getUsed])++getUsed;else getUsed=(c==GET_MAGIC[0])?1:0;
    if(getUsed==sizeof(GET_MAGIC)-1){getUsed=magicUsed=testUsed=0;if(!replySettings())recovery.failed(millis());continue;}
    if(c==BOTH_MAGIC[bothUsed])++bothUsed;else bothUsed=(c==BOTH_MAGIC[0])?1:0;
    if(c==ONLY_MAGIC[onlyUsed])++onlyUsed;else onlyUsed=(c==ONLY_MAGIC[0])?1:0;
    if(c==OPEN_MAGIC[magicUsed])++magicUsed;else magicUsed=(c==OPEN_MAGIC[0])?1:0;
    if(magicUsed==sizeof(OPEN_MAGIC)-1||bothUsed==sizeof(BOTH_MAGIC)-1||onlyUsed==sizeof(ONLY_MAGIC)-1){
      dsOnly=onlyUsed==sizeof(ONLY_MAGIC)-1;dsEnabled=dsOnly||bothUsed==sizeof(BOTH_MAGIC)-1;
      magicUsed=getUsed=testUsed=bothUsed=onlyUsed=0;overflow.store(false);
      if(!rxCapacity){writeCDC((const uint8_t*)"NOMEMUSB",8);dsEnabled=dsOnly=false;drainUSB();break;}
      activeEpoch=disconnectEpoch.load();sessionActive=true;
      if(dsEnabled&&!ds::start()){writeCDC((const uint8_t*)"NOMEM3DS",8);}
      else if(dsOnly){if(writeCDC((const uint8_t*)"DS45OK!!",8)){recovery.opened();stream();}}
      else if(openCRT()){stream();}else{writeCDC((const uint8_t*)openError,8);logStatus(openError);}
      if(dsEnabled)ds::stop();dsEnabled=dsOnly=false;
      sessionActive=false;crt.stop();drainUSB();break;
    }
  }
  delay(1);
}
