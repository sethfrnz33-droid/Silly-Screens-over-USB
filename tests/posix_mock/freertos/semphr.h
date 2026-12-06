#pragma once
#include <mutex>
using SemaphoreHandle_t=std::mutex*;
#define portMAX_DELAY 0
inline SemaphoreHandle_t xSemaphoreCreateMutex(){return new std::mutex;}
inline void xSemaphoreTake(SemaphoreHandle_t m,int){m->lock();}
inline void xSemaphoreGive(SemaphoreHandle_t m){m->unlock();}
inline void vSemaphoreDelete(SemaphoreHandle_t m){delete m;}
