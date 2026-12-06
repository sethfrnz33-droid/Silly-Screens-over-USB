#pragma once
#include "Arduino.h"
inline bool tud_cdc_n_connected(uint8_t){return bool(Serial);}
inline uint32_t tud_cdc_n_available(uint8_t){return Serial.available();}
inline uint32_t tud_cdc_n_read(uint8_t,void*p,uint32_t n){return Serial.read((uint8_t*)p,n);}
inline int32_t tud_cdc_n_read_char(uint8_t){return Serial.read();}
inline void tud_cdc_n_read_flush(uint8_t){while(Serial.available())Serial.read();}
inline uint32_t tud_cdc_n_write_available(uint8_t){return Serial.availableForWrite();}
inline uint32_t tud_cdc_n_write(uint8_t,const void*p,uint32_t n){return Serial.write((const uint8_t*)p,n);}
inline uint32_t tud_cdc_n_write_flush(uint8_t){return 0;}
inline bool tud_cdc_n_write_clear(uint8_t){return true;}
