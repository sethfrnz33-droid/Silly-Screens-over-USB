#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
// Single-owner byte queue. No partial admission or discarded CRT delta bytes.
struct ForwardQueue {
 uint8_t* buf=nullptr;size_t capacity=0,head=0,used=0,peak=0;
 void init(uint8_t*p,size_t n){buf=p;capacity=p?n:0;reset();}
 void reset(){head=used=peak=0;}
 size_t contiguous()const{size_t n=capacity-head;return used<n?used:n;}
 const uint8_t* data()const{return buf+head;}
 bool push(const uint8_t*p,size_t n){if(!capacity||n>capacity-used)return false;size_t tail=(head+used)%capacity;size_t k=capacity-tail;if(k>n)k=n;memcpy(buf+tail,p,k);if(n>k)memcpy(buf,p+k,n-k);used+=n;if(used>peak)peak=used;return true;}
 bool consume(size_t n){if(!capacity||n>used)return false;head=(head+n)%capacity;used-=n;return true;}
};
