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
 // Exhaust every physical 12-bit combination and all touch trigger/click states.
 unsigned long long cases=0;
 const unsigned map[]={1,0,11,10,9,8,2,3};
 const int hats[3][3]={{7,0,1},{6,8,2},{5,4,3}};
 for(unsigned held=0;held<4096;held++)for(unsigned e=0;e<16;e++){
   ss_pad(p,held,0,0,0,0,e);
   unsigned b=0;for(unsigned j=0;j<8;j++)if(held&(1u<<map[j]))b|=1u<<j;
   b|=((e>>2)&3)<<8;
   int dx=int(bool(held&16))-int(bool(held&32));
   int dy=int(bool(held&128))-int(bool(held&64));
   assert(p[6]==hats[dy+1][dx+1]);
   assert((unsigned(p[7])|(unsigned(p[8])<<8))==b);
   assert(p[4]==((e&1)?255:0)&&p[5]==((e&2)?255:0));
   assert(input55::validPad(p));++cases;
 }
 for(unsigned zl=0;zl<4;zl++)for(unsigned e=0;e<4;e++){
   ss_pad(p,zl<<14,0,0,0,0,e);
   assert(p[4]==(((zl|e)&1)?255:0)&&p[5]==(((zl|e)&2)?255:0));++cases;
 }
 int last=-128;
 for(int v=-512;v<=512;v++){
   int a=ss_axis(v);assert(a>=-127&&a<=127&&a>=last&&a==-ss_axis(-v));last=a;
   if(v>=-12&&v<=12)assert(a==0);
   if(v>=156)assert(a==127);if(v<=-156)assert(a==-127);
   ss_pad(p,0,v,v,v,v,0);
   assert(int8_t(p[0])==a&&int8_t(p[1])==-a);
   assert(int8_t(p[2])==ss_clamp(v,-127,127)&&int8_t(p[3])==ss_clamp(v,-127,127));
   assert(input55::validPad(p));++cases;
 }
 // Validate every possible byte at every report position, independently.
 for(unsigned pos=0;pos<9;pos++)for(unsigned v=0;v<256;v++){
   input55::neutral(p);p[pos]=v;
   bool ok=pos<4?v!=128:pos==6?v<=8:pos==8?v<16:true;
   assert(input55::validPad(p)==ok);++cases;
 }
 for(unsigned pos=0;pos<8;pos++)for(unsigned v=0;v<256;v++){
   memset(k,0,8);k[pos]=v;
   bool ok=pos==0?true:pos==1?v==0:v==0||(v>=4&&v<=0x73);
   assert(input55::validKey(k)==ok);++cases;
 }
 // All touch pixels, including out-of-range edges, use the intended grid.
 const uint8_t expected[5][10]={{30,31,32,33,34,35,36,37,38,39},{20,26,8,21,23,28,24,12,18,19},{4,22,7,9,10,11,13,14,15,42},{29,27,6,25,5,17,16,54,55,56},{0xe1,0xe0,0xe2,44,44,44,40,43,41,0xe3}};
 for(int y=-1;y<=240;y++)for(int x=-1;x<=320;x++){
   uint8_t want=x>=0&&x<320&&y>=40&&y<200?expected[(y-40)/32][x/32]:0;
   assert(ss_touch_key(x,y)==want);++cases;
 }
 // USB opt-in framing: every split, multiple commands and reset after truncation.
 for(unsigned split=0;split<=4;split++){
   mux.reset();unsigned before=calls;
   assert(mux.feed(cmd,split,reject,ctrl));
   assert(calls==before+(split==4));
   assert(mux.feed(cmd+split,4-split,reject,ctrl));assert(calls==before+1);
   assert(mux.phase==display32::Mux::Prefix&&mux.used==0);++cases;
 }
 mux.reset();uint8_t two[]={'B','I','5','5','B','I','5','5'};unsigned before=calls;
 assert(mux.feed(two,8,reject,ctrl)&&calls==before+2);++cases;
 mux.reset();assert(mux.feed(cmd,3,reject,ctrl));mux.reset();assert(mux.feed(cmd,4,reject,ctrl));++cases;
 mux.reset();mux.inputEnable=nullptr;assert(!mux.feed(cmd,4,reject,ctrl));++cases;
 mux.reset();mux.inputEnable=+[]()->bool{return false;};assert(!mux.feed(cmd,4,reject,ctrl));++cases;
 printf("PASS %llu exhaustive R55 input and framing cases\n",cases);

}
