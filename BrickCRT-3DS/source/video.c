#include "video.h"
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#include <string.h>
#include <jpeglib.h>
struct decode_error {struct jpeg_error_mgr base;jmp_buf jump;};
struct decoder {struct jpeg_decompress_struct c;struct decode_error e;};
static void fail(j_common_ptr c){struct decode_error *e=(struct decode_error*)c->err;longjmp(e->jump,1);}
static void warning(j_common_ptr c,int level){if(level<0)fail(c);}
int decode_video_dual(const uint8_t *jpeg,size_t size,uint8_t *output,uint8_t *bottom,int *dual){
 if(dual)*dual=0;
 if(!jpeg||!output||size<4||size>MAX_JPEG||jpeg[0]!=255||jpeg[1]!=216||jpeg[size-2]!=255||jpeg[size-1]!=217)return 0;
 struct decoder *d=calloc(1,sizeof(*d));if(!d)return 0;
 d->c.err=jpeg_std_error(&d->e.base);d->e.base.error_exit=fail;d->e.base.emit_message=warning;
 if(setjmp(d->e.jump)){jpeg_destroy_decompress(&d->c);free(d);return 0;}
 jpeg_create_decompress(&d->c);jpeg_mem_src(&d->c,jpeg,(unsigned long)size);
 if(jpeg_read_header(&d->c,TRUE)!=JPEG_HEADER_OK){jpeg_destroy_decompress(&d->c);free(d);return 0;}
 unsigned iw=d->c.image_width,ih=d->c.image_height;
 unsigned topWidth=0;int both=0;
 const unsigned widths[]={200,240,280,320,400};
 for(unsigned i=0;i<sizeof(widths)/sizeof(widths[0]);i++){unsigned w=widths[i];if(iw==w*3/5&&(ih==w||ih==w*9/5)){topWidth=w;both=ih!=w;break;}}
 const int rotated=topWidth!=0;
 if(both&&!bottom){jpeg_destroy_decompress(&d->c);free(d);return 0;}
 if(!rotated&&(iw!=VIDEO_W||ih!=VIDEO_H)){jpeg_destroy_decompress(&d->c);free(d);return 0;}
#ifdef JCS_EXTENSIONS
 d->c.out_color_space=rotated?JCS_EXT_BGR:JCS_RGB;
#else
 d->c.out_color_space=JCS_RGB;
#endif
 d->c.dct_method=JDCT_IFAST;d->c.do_fancy_upsampling=FALSE;
 jpeg_start_decompress(&d->c);
 if(d->c.output_width!=iw||d->c.output_height!=ih||d->c.output_components!=3){jpeg_destroy_decompress(&d->c);free(d);return 0;}
 uint8_t row[VIDEO_W*3],expanded[VIDEO_H*3];JSAMPROW rows[1]={row};
 if(rotated){
  unsigned column=0;unsigned sourceX[VIDEO_H];for(unsigned x=0;x<VIDEO_H;x++)sourceX[x]=x*iw/VIDEO_H*3;
  while(d->c.output_scanline<ih){
   unsigned y=d->c.output_scanline;
   unsigned partWidth=y<topWidth?topWidth:ih-topWidth,partRow=y<topWidth?y:y-topWidth;
   unsigned screenWidth=y<topWidth?VIDEO_W:320;uint8_t *screen=y<topWidth?output:bottom;
   if(y==topWidth)column=0;
#ifdef JCS_EXTENSIONS
   if(iw==VIDEO_H&&partWidth==screenWidth){JSAMPROW direct=screen+(size_t)partRow*VIDEO_H*3;if(jpeg_read_scanlines(&d->c,&direct,1)!=1)fail((j_common_ptr)&d->c);continue;}
#endif
   if(jpeg_read_scanlines(&d->c,rows,1)!=1)fail((j_common_ptr)&d->c);
   for(unsigned x=0;x<VIDEO_H;x++){unsigned p=sourceX[x];
#ifdef JCS_EXTENSIONS
    expanded[x*3]=row[p];expanded[x*3+1]=row[p+1];expanded[x*3+2]=row[p+2];
#else
    expanded[x*3]=row[p+2];expanded[x*3+1]=row[p+1];expanded[x*3+2]=row[p];
#endif
   }
   while(column<screenWidth&&column*partWidth/screenWidth==partRow){memcpy(screen+(size_t)column*VIDEO_H*3,expanded,sizeof(expanded));++column;}
  }
 }else while(d->c.output_scanline<VIDEO_H){unsigned y=d->c.output_scanline;if(jpeg_read_scanlines(&d->c,rows,1)!=1)fail((j_common_ptr)&d->c);
  for(unsigned x=0;x<VIDEO_W;x++){size_t p=((size_t)x*VIDEO_H+(VIDEO_H-1-y))*3;output[p]=row[x*3+2];output[p+1]=row[x*3+1];output[p+2]=row[x*3];}}
 jpeg_finish_decompress(&d->c);jpeg_destroy_decompress(&d->c);free(d);if(dual)*dual=both;return 1;
}
int decode_video(const uint8_t *jpeg,size_t size,uint8_t *output){return decode_video_dual(jpeg,size,output,NULL,NULL);}
