#ifndef BRICKCRT_VIDEO_H
#define BRICKCRT_VIDEO_H
#include <stdint.h>
#include <stddef.h>
#define VIDEO_W 400
#define VIDEO_H 240
#define VIDEO_BYTES (VIDEO_W*VIDEO_H*3)
#define MAX_JPEG 24576u
static inline uint32_t get32(const uint8_t *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
/* Output is native 3DS BGR8 column-major, bottom-up within each column. */
int decode_video(const uint8_t *jpeg,size_t size,uint8_t *output);
#define BOTTOM_BYTES (320*240*3)
int decode_video_dual(const uint8_t *jpeg,size_t size,uint8_t *output,uint8_t *bottom,int *dual);
#endif
