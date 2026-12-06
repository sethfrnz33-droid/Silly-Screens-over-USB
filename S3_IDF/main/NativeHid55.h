#pragma once
#include "Input55.h"
#include <atomic>
#include <esp_mac.h>
#include "class/hid/hid_device.h"
// Two top-level HID collections in a single HID interface. Windows supplies hidclass.
static const uint8_t input55_descriptor[]={
 0x05,0x01,0x09,0x05,0xa1,0x01,0x85,0x01,
 0x09,0x30,0x09,0x31,0x09,0x33,0x09,0x34,0x15,0x81,0x25,0x7f,0x75,0x08,0x95,0x04,0x81,0x02,
 0x09,0x32,0x09,0x35,0x15,0x00,0x26,0xff,0x00,0x75,0x08,0x95,0x02,0x81,0x02,
 0x09,0x39,0x15,0x00,0x25,0x07,0x35,0x00,0x46,0x3b,0x01,0x65,0x14,0x75,0x08,0x95,0x01,0x81,0x42,
 0x65,0x00,0x05,0x09,0x19,0x01,0x29,0x10,0x15,0x00,0x25,0x01,0x75,0x01,0x95,0x10,0x81,0x02,0xc0,
 TUD_HID_REPORT_DESC_KEYBOARD(HID_REPORT_ID(2))
};
static const uint8_t input55_config[]={
 TUD_CONFIG_DESCRIPTOR(1,3,0,TUD_CONFIG_DESC_LEN+TUD_CDC_DESC_LEN+TUD_HID_DESC_LEN,0,100),
 TUD_CDC_DESCRIPTOR(0,4,0x81,8,0x02,0x82,64),
 TUD_HID_DESCRIPTOR(2,5,HID_ITF_PROTOCOL_NONE,sizeof(input55_descriptor),0x83,16,1)
};
static char input55_serial[13];
static const char input55_language[]={0x09,0x04};
static const char* input55_strings[]={ input55_language,"Silly Screens","Silly Screens USB",input55_serial,"Video CDC","3DS controller"};
extern "C" const uint8_t* tud_hid_descriptor_report_cb(uint8_t){return input55_descriptor;}
extern "C" uint16_t tud_hid_get_report_cb(uint8_t,uint8_t,hid_report_type_t,uint8_t*,uint16_t){return 0;}
extern "C" void tud_hid_set_report_cb(uint8_t,uint8_t,hid_report_type_t,const uint8_t*,uint16_t){}
namespace nativehid55 {
static void configure(tinyusb_config_t&cfg){
 uint8_t mac[6]={};esp_efuse_mac_get_default(mac);snprintf(input55_serial,sizeof(input55_serial),"%02X%02X%02X%02X%02X%02X",mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
 cfg.string_descriptor=input55_strings;cfg.string_descriptor_count=6;cfg.configuration_descriptor=input55_config;
}
// HID task owns USB report sending. Main loop grants permission for one CDC session.
static std::atomic<bool> allowed{false};
static std::atomic<uint32_t> lastPad{0},lastKey{0};
static portMUX_TYPE gate=portMUX_INITIALIZER_UNLOCKED;
static uint8_t pad[input55::PAD_BYTES]={0,0,0,0,0,0,8,0,0},key[input55::KEY_BYTES]={};
static void setAllowed(bool enabled){
 portENTER_CRITICAL(&gate);allowed.store(enabled);input55::neutral(pad);memset(key,0,sizeof(key));lastPad.store(0);lastKey.store(0);portEXIT_CRITICAL(&gate);
}
static void submitPad(const uint8_t*p){if(!input55::validPad(p))return;portENTER_CRITICAL(&gate);if(allowed.load()){memcpy(pad,p,sizeof(pad));lastPad.store(millis());}portEXIT_CRITICAL(&gate);}
static void submitKey(const uint8_t*p){if(!input55::validKey(p))return;portENTER_CRITICAL(&gate);if(allowed.load()){memcpy(key,p,sizeof(key));lastKey.store(millis());}portEXIT_CRITICAL(&gate);}
static void release(){portENTER_CRITICAL(&gate);input55::neutral(pad);memset(key,0,sizeof(key));lastPad.store(0);lastKey.store(0);portEXIT_CRITICAL(&gate);}
static void task(void*){
 uint8_t previousPad[input55::PAD_BYTES]={},previousKey[input55::KEY_BYTES]={};bool validPad=false,validKey=false,turn=false;
 for(;;){
  if(!tud_mounted()){validPad=validKey=false;release();vTaskDelay(pdMS_TO_TICKS(10));continue;}
  if(!tud_cdc_n_connected(0)){setAllowed(false);}
  uint8_t p[input55::PAD_BYTES],k[input55::KEY_BYTES];uint32_t now=millis();
  portENTER_CRITICAL(&gate);
  if(!allowed.load()||now-lastPad.load()>250)input55::neutral(pad);
  if(!allowed.load()||now-lastKey.load()>250)memset(key,0,sizeof(key));
  memcpy(p,pad,sizeof(p));memcpy(k,key,sizeof(k));portEXIT_CRITICAL(&gate);
  if(tud_hid_ready()){
   bool pd=!validPad||memcmp(p,previousPad,sizeof(p)),kd=!validKey||memcmp(k,previousKey,sizeof(k));
   if(kd&&(!pd||turn)){if(tud_hid_report(2,k,sizeof(k))){memcpy(previousKey,k,sizeof(k));validKey=true;turn=false;}}
   else if(pd){if(tud_hid_report(1,p,sizeof(p))){memcpy(previousPad,p,sizeof(p));validPad=true;turn=true;}}
  }
  vTaskDelay(1);
 }
}
}
