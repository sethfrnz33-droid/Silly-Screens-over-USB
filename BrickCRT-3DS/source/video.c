#include "video.h"
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#include <jpeglib.h>
struct decode_error {struct jpeg_error_mgr base;jmp_buf jump;};
struct decoder {struct jpeg_decompress_struct c;struct decode_error e;};
static void fail(j_common_ptr c){struct decode_error *e=(struct decode_error*)c->err;longjmp(e->jump,1);}
static void warning(j_common_ptr c,int level){if(level<0)fail(c);}
int decode_video(const uint8_t *jpeg,size_t size,uint8_t *output){
 if(!jpeg||!output||size<4||size>MAX_JPEG||jpeg[0]!=255||jpeg[1]!=216||jpeg[size-2]!=255||jpeg[size-1]!=217)return 0;
 struct decoder *d=calloc(1,sizeof(*d));if(!d)return 0;
 d->c.err=jpeg_std_error(&d->e.base);d->e.base.error_exit=fail;d->e.base.emit_message=warning;
 if(setjmp(d->e.jump)){jpeg_destroy_decompress(&d->c);free(d);return 0;}
 jpeg_create_decompress(&d->c);jpeg_mem_src(&d->c,jpeg,(unsigned long)size);
 if(jpeg_read_header(&d->c,TRUE)!=JPEG_HEADER_OK){jpeg_destroy_decompress(&d->c);free(d);return 0;}
 const int rotated=d->c.image_width==VIDEO_H&&d->c.image_height==VIDEO_W;
 if(!rotated&&(d->c.image_width!=VIDEO_W||d->c.image_height!=VIDEO_H)){jpeg_destroy_decompress(&d->c);free(d);return 0;}
#ifdef JCS_EXTENSIONS
 d->c.out_color_space=rotated?JCS_EXT_BGR:JCS_RGB;
#else
 d->c.out_color_space=JCS_RGB;
#endif
d->c.dct_method=JDCT_IFAST;d->c.do_fancy_upsampling=FALSE;
 jpeg_start_decompress(&d->c);
 if(d->c.output_width!=(rotated?VIDEO_H:VIDEO_W)||d->c.output_height!=(rotated?VIDEO_W:VIDEO_H)||d->c.output_components!=3){jpeg_destroy_decompress(&d->c);free(d);return 0;}
 uint8_t row[VIDEO_W*3];JSAMPROW rows[1]={row};
 if(rotated){
  while(d->c.output_scanline<VIDEO_W){unsigned y=d->c.output_scanline;uint8_t *dst=output+(size_t)y*VIDEO_H*3;
#ifdef JCS_EXTENSIONS
   JSAMPROW direct=dst;if(jpeg_read_scanlines(&d->c,&direct,1)!=1)fail((j_common_ptr)&d->c);
#else
   if(jpeg_read_scanlines(&d->c,rows,1)!=1)fail((j_common_ptr)&d->c);for(unsigned x=0;x<VIDEO_H;x++){dst[x*3]=row[x*3+2];dst[x*3+1]=row[x*3+1];dst[x*3+2]=row[x*3];}
#endif
  }
 }else while(d->c.output_scanline<VIDEO_H){unsigned y=d->c.output_scanline;if(jpeg_read_scanlines(&d->c,rows,1)!=1)fail((j_common_ptr)&d->c);
  for(unsigned x=0;x<VIDEO_W;x++){size_t p=((size_t)x*VIDEO_H+(VIDEO_H-1-y))*3;output[p]=row[x*3+2];output[p+1]=row[x*3+1];output[p+2]=row[x*3];}}
 jpeg_finish_decompress(&d->c);jpeg_destroy_decompress(&d->c);free(d);return 1;
}
