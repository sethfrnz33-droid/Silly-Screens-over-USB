#pragma once
#include "Arduino.h"
class Preferences { public: inline static std::vector<uint8_t> flash; inline static unsigned writes=0; inline static bool fail=false; bool begin(const char*,bool){return true;} size_t getBytesLength(const char*){return flash.size();} size_t getBytes(const char*,void*p,size_t n){if(n<flash.size())return 0;memcpy(p,flash.data(),flash.size());return flash.size();} size_t putBytes(const char*,const void*p,size_t n){if(fail)return 0;const auto*b=(const uint8_t*)p;flash.assign(b,b+n);++writes;return n;} };
