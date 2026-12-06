#include "../S3_USB_Bridge/Input55.h"
#include "../S3_USB_Bridge/DisplaySettings.h"
#include "../BrickCRT-3DS/source/input55.h"
#include <cassert>
#include <cstdio>
int main(){
 uint8_t p[9];ss_pad(p,0,0,0,0,0,0);assert(input55::validPad(p)&&p[6]==8);
 ss_pad(p,(1u<<1)|(1u<<0)|(1u<<11)|(1u<<10)|(1u<<9)|(1u<<8)|(1u<<2)|(1u<<3)|64|16,156,-156,-127,127,15);
 assert((int8_t)p[0]==127&&(int8_t)p[1]==127&&(int8_t)p[2]==-127&&p[3]==127&&p[4]==255&&p[5]==255&&p[6]==1&&p[7]==255&&p[8]==3);
 assert(input55::validPad(p));p[6]=9;assert(!input55::validPad(p));input55::neutral(p);assert(p[6]==8);
 assert(ss_touch_key(0,40)==30&&ss_touch_key(319,199)==0xe3&&ss_touch_key(0,39)==0);
 uint8_t k[8]={2,0,4};assert(input55::validKey(k));k[1]=1;assert(!input55::validKey(k));
 display32::Mux mux;unsigned enabled=0;static unsigned calls=0;mux.inputEnable=+[]()->bool{++calls;return true;};auto reject=[](const uint8_t*,size_t){return false;};auto ctrl=[](const uint8_t*){return false;};uint8_t cmd[]={'B','I','5','5'};for(auto b:cmd)assert(mux.feed(&b,1,reject,ctrl));assert(calls==1&&mux.used==0&&mux.phase==display32::Mux::Prefix);
 (void)enabled;puts("PASS Xbox-position button mapping, neutral axes, diagonal hat, triggers, touch keyboard, and fragmented HID opt-in");
}
