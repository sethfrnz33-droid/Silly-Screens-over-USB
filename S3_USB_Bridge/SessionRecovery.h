#pragma once
#include <stdint.h>
// Millisecond wrap-safe, bounded recovery; never arm on normal DTR close.
struct RecoveryState {
 static constexpr uint32_t RetryMs=20000, StallMs=20000;
 bool pending=false;uint32_t since=0;
 void failed(uint32_t now){if(!pending){pending=true;since=now;}}
 void opened(){pending=false;}
 bool due(uint32_t now)const{return pending&&uint32_t(now-since)>=RetryMs;}
 static bool loopStalled(uint32_t now,uint32_t heartbeat){return uint32_t(now-heartbeat)>=StallMs;}
};
