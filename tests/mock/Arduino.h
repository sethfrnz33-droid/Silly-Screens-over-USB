#pragma once
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <algorithm>
using std::min;
#define CONFIG_IDF_TARGET_ESP32S3 1
#define ARDUINO_USB_CDC_ON_BOOT 1
#define ARDUINO_USB_MODE 0
#define ARDUINO_USB_CDC_RX_OVERFLOW_EVENT 1
#define ARDUINO_USB_CDC_DISCONNECTED_EVENT 2
using esp_event_base_t=const char*;
inline uint32_t clockMs=0;
inline uint32_t millis(){return clockMs;}
inline uint32_t micros(){return clockMs*1000;}
inline void delay(uint32_t n){clockMs+=n;}
inline void yield(){++clockMs;}
inline void delayMicroseconds(uint32_t us){static uint32_t rem=0;rem+=us;clockMs+=rem/1000;rem%=1000;}
struct FakeSerial {
 std::vector<uint8_t> input,output;size_t pos=0;bool active=true;
 bool txBlocked=false; unsigned writeCalls=0;
 int availableForWrite(){return txBlocked?0:64;}
 bool gated=false;size_t visible=0,scan=0,maxVisible=0;
 void releaseChunk(){if(visible<input.size()){size_t n=input[visible]|(size_t(input[visible+1])<<8);visible=min(input.size(),visible+n+2);maxVisible=std::max(maxVisible,visible-pos);}}
 void enableCreditGate(unsigned window=1){gated=true;visible=0;scan=output.size();maxVisible=0;for(unsigned i=0;i<window;++i)releaseChunk();}
 void disableCreditGate(){gated=false;}
 explicit operator bool()const{return active;}
 uint32_t inputReadyAt=0;
 int available(){return clockMs<inputReadyAt?0:int((gated?visible:input.size())-pos);}
 int read(){return available()?input[pos++]:-1;}
 size_t read(uint8_t*p,size_t n){n=min(n,min(size_t(available()),size_t(53)));memcpy(p,input.data()+pos,n);pos+=n;return n;}
 size_t write(const uint8_t*p,size_t n){++writeCalls;n=min(n,size_t(2));output.insert(output.end(),p,p+n);if(gated){while(output.size()-scan>=5){if(output[scan]=='U')releaseChunk();scan+=5;}}return n;}
 void println(const char*){} template<class... A> void printf(const char*,A...){}
 void begin(int){} void end(){} void setDebugOutput(bool){} size_t setRxBufferSize(size_t n){return n;}
 template<class T> void onEvent(T){} template<class T> void onEvent(int,T){} void enableReboot(bool){} void setTxTimeoutMs(int){}
};
inline FakeSerial Serial,Serial0;
inline bool psramFound(){return false;}
struct {void restart(){} unsigned getFreeHeap(){return 250000;}unsigned getMinFreeHeap(){return 240000;}unsigned getFreePsram(){return 0;}} ESP;
