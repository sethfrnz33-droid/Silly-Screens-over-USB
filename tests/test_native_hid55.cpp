// Run production HID task with deterministic TinyUSB and RTOS mocks.
// This tests report scheduling and lifecycle, not USB enumeration or descriptor macros.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <array>
using portMUX_TYPE=int;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
#define pdMS_TO_TICKS(x) (x)
#define TUD_HID_REPORT_DESC_KEYBOARD(...) 0
#define TUD_CONFIG_DESCRIPTOR(...) 0
#define TUD_CDC_DESCRIPTOR(...) 0
#define TUD_HID_DESCRIPTOR(...) 0
#define HID_REPORT_ID(x) (x)
using hid_report_type_t=int;
struct tinyusb_config_t {const char** string_descriptor;unsigned string_descriptor_count;const uint8_t* configuration_descriptor;};
static int esp_efuse_mac_get_default(uint8_t*p){memset(p,0,6);return 0;}
static uint32_t clockMs=1000;
static bool mounted=true,dtr=true,ready=true,acceptReport=true;
static unsigned attempts=0;
static uint32_t millis(){return clockMs;}
static bool tud_mounted(){return mounted;}
static bool tud_cdc_n_connected(int){return dtr;}
static bool tud_hid_ready(){return ready;}
struct Report {unsigned id;std::vector<uint8_t> data;};
static std::vector<Report> reports;
static bool tud_hid_report(uint8_t id,const void*p,uint16_t n){
 ++attempts;if(!acceptReport)return false;
 auto b=static_cast<const uint8_t*>(p);reports.push_back({id,{b,b+n}});return true;
}
static void vTaskDelay(int);
#include "../S3_IDF/main/NativeHid55.h"
static const uint8_t activePad[]={10,20,30,40,255,0,3,1,2};
static const uint8_t activeKey[]={2,0,4,0,0,0,0,0};
static const uint8_t neutralPad[]={0,0,0,0,0,0,8,0,0};
static const uint8_t neutralKey[8]={};
static void expect(unsigned count,unsigned id,const uint8_t*p,size_t n){
 assert(reports.size()==count);assert(reports.back().id==id);
 assert(reports.back().data==std::vector<uint8_t>(p,p+n));
}
static void submit(){nativehid55::submitPad(activePad);nativehid55::submitKey(activeKey);}
struct Done{};
static void vTaskDelay(int){
 static unsigned step=0;
 switch(step++){
 case 0:expect(1,1,neutralPad,9);break;
 case 1:expect(2,2,neutralKey,8);submit();break;
 case 2:assert(reports.size()==2);nativehid55::setAllowed(true);submit();break;
 case 3:expect(3,1,activePad,9);break;
 case 4:expect(4,2,activeKey,8);break;
 case 5:assert(reports.size()==4);clockMs=1250;break;
 case 6:assert(reports.size()==4);clockMs=1251;break;
 case 7:expect(5,1,neutralPad,9);break;
 case 8:expect(6,2,neutralKey,8);submit();ready=false;break;
 case 9:assert(reports.size()==6&&attempts==6);ready=true;acceptReport=false;break;
 case 10:assert(reports.size()==6&&attempts==7);acceptReport=true;break;
 case 11:expect(7,1,activePad,9);break;
 case 12:expect(8,2,activeKey,8);dtr=false;break;
 case 13:expect(9,1,neutralPad,9);assert(!nativehid55::allowed.load());break;
 case 14:expect(10,2,neutralKey,8);break;
 case 15:assert(reports.size()==10);dtr=true;nativehid55::setAllowed(true);clockMs=0xfffffff0u;submit();break;
 case 16:expect(11,1,activePad,9);break;
 case 17:expect(12,2,activeKey,8);clockMs=0x10;break;
 case 18:assert(reports.size()==12);clockMs=0xebu;break; // elapsed 251
 case 19:expect(13,1,neutralPad,9);break;
 case 20:expect(14,2,neutralKey,8);submit();break;
 case 21:expect(15,1,activePad,9);break;
 case 22:expect(16,2,activeKey,8);nativehid55::release();break;
 case 23:expect(17,1,neutralPad,9);break;
 case 24:expect(18,2,neutralKey,8);submit();break;
 case 25:expect(19,1,activePad,9);break;
 case 26:expect(20,2,activeKey,8);mounted=false;break;
 case 27:assert(reports.size()==20);mounted=true;dtr=false;break;
 case 28:expect(21,1,neutralPad,9);break;
 case 29:expect(22,2,neutralKey,8);assert(!nativehid55::allowed.load());throw Done{};
 default:assert(false);
 }
}
int main(){
 tinyusb_config_t cfg{};nativehid55::configure(cfg);
 assert(cfg.string_descriptor_count==6&&!strcmp(cfg.string_descriptor[3],"000000000000"));
 try{nativehid55::task(nullptr);}catch(const Done&){
 puts("PASS production HID task: permission, duplicate suppression, 250 ms timeout, endpoint busy/retry, CDC loss, clock wrap, release, USB unmount/remount");
 return 0;}
 return 1;
}
