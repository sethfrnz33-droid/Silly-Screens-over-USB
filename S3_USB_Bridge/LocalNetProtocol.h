#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
namespace localnet {
// Only resolve the local service and the legacy 3DS connectivity probe.
inline char lower(char c){return c>='A'&&c<='Z'?char(c+32):c;}
inline bool equal(const char*a,const char*b){while(*a&&*b&&lower(*a)==lower(*b)){++a;++b;}return *a==*b;}
inline uint16_t be16(const uint8_t*p){return uint16_t(p[0])<<8|p[1];}
inline void put16(uint8_t*p,uint16_t v){p[0]=v>>8;p[1]=v;}
inline size_t dnsReply(uint8_t*p,size_t n,size_t cap){
 if(n<17||n>cap||(p[2]&0xF8)||be16(p+4)!=1)return 0;
 char name[254];size_t pos=12,len=0;
 for(;;){if(pos>=n)return 0;unsigned k=p[pos++];if(!k)break;if(k>63||k>n-pos||len+k+1>=sizeof(name))return 0;if(len)name[len++]='.';for(unsigned i=0;i<k;++i){uint8_t c=p[pos++];if(c<=32||c>=127||c=='.')return 0;name[len++]=char(c);}}
 name[len]=0;if(n-pos<4)return 0;uint16_t type=be16(p+pos),cls=be16(p+pos+2);pos+=4;
 bool known=equal(name,"conntest.nintendowifi.net")||equal(name,"brickcrt.lan");bool answer=known&&cls==1&&(type==1||type==255);
 if(answer&&cap-pos<16)return 0;
 p[2]=0x84|(p[2]&1);p[3]=known?0:3;put16(p+4,1);put16(p+6,answer?1:0);put16(p+8,0);put16(p+10,0);
 if(answer){const uint8_t rr[]={0xC0,0x0C,0,1,0,1,0,0,0,30,0,4,192,168,83,1};memcpy(p+pos,rr,sizeof(rr));pos+=sizeof(rr);}return pos;
}
// Strictly local, no proxying, no credential handling, no general DNS redirection.
inline bool probeRequest(const char* req){
 if(strncmp(req,"GET / HTTP/",11)!=0&&strncmp(req,"GET http://conntest.nintendowifi.net/ HTTP/",sizeof("GET http://conntest.nintendowifi.net/ HTTP/")-1)!=0)return false;
 const char*p=strstr(req,"\r\n");if(!p)return false;p+=2;
 while(*p){const char*end=strstr(p,"\r\n");if(!end||end==p)return false;if(end-p>=5&&lower(p[0])=='h'&&lower(p[1])=='o'&&lower(p[2])=='s'&&lower(p[3])=='t'&&p[4]==':'){p+=5;while(p<end&&(*p==' '||*p=='\t'))++p;char host[80];size_t n=size_t(end-p);if(n>=sizeof(host))return false;memcpy(host,p,n);host[n]=0;return equal(host,"conntest.nintendowifi.net")||equal(host,"conntest.nintendowifi.net:80");}p=end+2;}return false;
}
}
