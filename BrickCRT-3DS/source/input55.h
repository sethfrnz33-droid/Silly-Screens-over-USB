#pragma once
#include <stdint.h>
#include <string.h>
enum { SS_MENU=0,SS_GAMEPAD=1,SS_KEYS=2,SS_MOUSE=3,SS_DRAW=4 };
static inline int ss_clamp(int v,int lo,int hi){return v<lo?lo:v>hi?hi:v;}
// Drawing report: full 320 x 192 mirror, 9-bit X, 8-bit Y, absolute marker and left button.
static inline void ss_draw_report(uint8_t*p,int x,int y,int pressed){
 x=ss_clamp(x,0,319);y=ss_clamp(y,0,191);
 p[0]=(uint8_t)x;p[1]=(uint8_t)y;p[2]=(uint8_t)(0x80|((x>>8)<<1)|(pressed?1:0));
}
static inline int ss_axis(int v){int a=v<0?-v:v;if(a<=12)return 0;int n=ss_clamp((a-12)*127/144,0,127);return v<0?-n:n;}
// libctru physical key bits. Physical positions follow Xbox labels.
static inline void ss_pad(uint8_t*p,uint32_t held,int lx,int ly,int rx,int ry,unsigned extra){
 memset(p,0,9);p[0]=(uint8_t)(int8_t)ss_axis(lx);p[1]=(uint8_t)(int8_t)-ss_axis(ly);p[2]=(uint8_t)(int8_t)ss_clamp(rx,-127,127);p[3]=(uint8_t)(int8_t)ss_clamp(ry,-127,127);
 p[4]=(extra&1)?255:0;p[5]=(extra&2)?255:0;
 int dx=!!(held&16)-!!(held&32),dy=!!(held&128)-!!(held&64);
 p[6]=dy<0?(dx<0?7:dx>0?1:0):dy>0?(dx<0?5:dx>0?3:4):dx>0?2:dx<0?6:8;
 unsigned bits=0;const unsigned physical[]={1,0,11,10,9,8,2,3};
 for(unsigned i=0;i<8;i++)if(held&(1u<<physical[i]))bits|=1u<<i;
 if(extra&4)bits|=1u<<8;if(extra&8)bits|=1u<<9;if(held&(1u<<14))p[4]=255;if(held&(1u<<15))p[5]=255;
 p[7]=(uint8_t)bits;p[8]=(uint8_t)(bits>>8);
}
// Each touch cell is 32x32px, rows begin at y=40. USB HID usage codes.
static const uint8_t ss_keys[5][10]={
 {30,31,32,33,34,35,36,37,38,39},
 {20,26,8,21,23,28,24,12,18,19},
 {4,22,7,9,10,11,13,14,15,42},
 {29,27,6,25,5,17,16,54,55,56},
 {0xe1,0xe0,0xe2,44,44,44,40,43,41,0xe3}
};
static inline uint8_t ss_touch_key(int x,int y){return x>=0&&x<320&&y>=40&&y<200?ss_keys[(y-40)/32][x/32]:0;}
