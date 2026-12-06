#pragma once
#include "Arduino.h"
#include "../../S3_USB_Bridge/VideoModes.h"
#define WIFI_AP 1
struct IPAddress{IPAddress(int,int,int,int){}};
struct {int stations=1;uint32_t stationReadyAt=0;void persistent(bool){}void mode(int){}void setSleep(bool){}bool softAPConfig(IPAddress,IPAddress,IPAddress,IPAddress){return true;}bool softAP(const char*,const char*,int,bool,int){return true;}int softAPgetStationNum(){return stationReadyAt&&millis()<stationReadyAt?0:stations;}} WiFi;
struct WiFiClient{
 bool online=true,dropAck=false,allowConnect=true; int fd() const{return online?1:-1;}std::vector<uint8_t> tx,rx;size_t pos=0,parsed=0;uint32_t frames=0;std::vector<std::vector<uint8_t>> packets;
 bool connected(){return online;}int available(){return int(rx.size()-pos);}void stop(){online=false;}void setNoDelay(bool){}void setTimeout(int){}bool connect(IPAddress,int,int){online=allowConnect;return allowConnect;}
 int read(uint8_t*p,size_t n){n=min(n,min(size_t(available()),size_t(2)));if(!n)return -1;memcpy(p,rx.data()+pos,n);pos+=n;return int(n);}
 size_t write(const uint8_t*p,size_t n){if(!online)return 0; n=min(n,size_t(701));tx.insert(tx.end(),p,p+n); // detect complete radio frame from block tags
  while(tx.size()-parsed>=16){size_t off=parsed+16;bool complete=true;size_t raw=0;for(int j=0;j<4;++j)raw|=size_t(tx[parsed+12+j])<<(8*j);const auto* mode=mode33::find(raw);if(!mode)break;for(size_t i=0;i<mode->h/8;i++){if(tx.size()-off<2){complete=false;break;}size_t len=(tx[off]|unsigned(tx[off+1])<<8)&0x3fff;off+=2;if(tx.size()-off<len){complete=false;break;}off+=len;}if(!complete||tx.size()-off<4)break;off+=4;packets.emplace_back(tx.begin()+parsed,tx.begin()+off);parsed=off;++frames;if(!dropAck){rx.push_back('A');for(int i=0;i<4;i++)rx.push_back(uint8_t(frames>>(8*i)));}}
  return n;
 }
};
