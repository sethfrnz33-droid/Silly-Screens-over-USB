#ifndef BRICK_VIDEO_MODES_33_H
#define BRICK_VIDEO_MODES_33_H
#include <stdint.h>
#include <stddef.h>
namespace mode33 {
struct Mode {size_t w,h; constexpr size_t row() const{return w*3/4;} constexpr size_t block() const{return row()*8;} constexpr size_t raw() const{return row()*h;}};
constexpr Mode modes[]={{256,192},{192,144},{160,120},{128,96},{256,384},{256,288}};
constexpr size_t count=sizeof(modes)/sizeof(modes[0]);
inline const Mode* find(size_t raw){for(size_t i=0;i<count;++i)if(modes[i].raw()==raw)return &modes[i];return nullptr;}
inline void expandRow(const uint8_t* packed,const Mode& m,uint8_t* out){
 for(size_t x=0;x<256;++x){size_t sx=x*m.w/256;size_t group=sx/4*3;uint32_t v=packed[group]|(uint32_t(packed[group+1])<<8)|(uint32_t(packed[group+2])<<16);out[x]=(v>>(6*(sx%4)))&63;}
}
}
#endif
