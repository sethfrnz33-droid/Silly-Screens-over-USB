#pragma once
#include <stdlib.h>
#include <stdint.h>
#include <stddef.h>
#if !defined(BRICK_HOST_TEST) && !defined(BRICK_POSIX_TEST)
#include <esp_heap_caps.h>
#endif
namespace videomem {
inline uint8_t* external(size_t n){
#if defined(BRICK_HOST_TEST) || defined(BRICK_POSIX_TEST)
#ifdef BRICK_TEST_NO_PSRAM
 return nullptr;
#else
 return static_cast<uint8_t*>(malloc(n));
#endif
#else
 return static_cast<uint8_t*>(heap_caps_malloc(n,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
#endif
}
inline uint32_t freeExternal(){
#if defined(BRICK_HOST_TEST) || defined(BRICK_POSIX_TEST)
#ifdef BRICK_TEST_NO_PSRAM
 return 0;
#else
 return 2097152;
#endif
#else
 return heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
#endif
}
inline uint32_t totalExternal(){
#if defined(BRICK_HOST_TEST) || defined(BRICK_POSIX_TEST)
 return freeExternal();
#else
 return heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
#endif
}
}
