#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>
#include <malloc.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/socket.h>
#include <poll.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include "video.h"
#include "audio.h"
#include "connect_state.h"
#define SOC_SIZE (1024*1024)
#define SERVER "192.168.83.1"
#define PORT 4778
static uint8_t jpeg[MAX_JPEG];
static bool gaming=true,mouseEnabled=false;
static uint8_t mousePacket[4];static unsigned mouseOffset=0;static uint64_t mouseAt=0;static bool mousePending=false,mouseRelease=false;
static uint8_t header[12];static int fd=-1;
static struct sockaddr_in serverAddr;
static int initialConnectError=0,confirmError=0;static short connectEvents=0;
static unsigned confirmAttempts=0;
static enum {OFFLINE,CONNECTING,REQUEST,HEADER,PAYLOAD,RESULT_ACK} state=OFFLINE;
static size_t used=0,expected=0;static uint32_t seq=0;
static uint8_t resultAck[6];static unsigned ackOffset=0;static uint64_t requestAt=0,headerAt=0,netMs=0,headerMs=0,bodyMs=0,decodeMs=0,displayMs=0;static unsigned timed=0;static unsigned requested=0,headers=0,complete=0;static int lastError=0;static char lastFailure[64]="none";
static uint64_t last=0,retry=0;static unsigned frames=0,bad=0,reconnects=0;static size_t bytes=0;static char status[64]="Waiting for S3";
static uint64_t now(void){return osGetTime();}
static bool again(void){return errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR;}
static void disconnect(const char *why){snprintf(lastFailure,sizeof(lastFailure),"%s",why);if(fd>=0){close(fd);fd=-1;}state=OFFLINE;used=expected=0;ackOffset=0;mousePending=false;mouseOffset=0;mouseRelease=false;retry=now()+750;snprintf(status,sizeof(status),"%s",why);}
static void failSocket(const char *why,int error){lastError=error;disconnect(why);}
static void start(void){
 fd=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);if(fd<0){failSocket("socket() failed",errno);return;}
 if(fcntl(fd,F_SETFL,O_NONBLOCK)<0){failSocket("fcntl() failed",errno);return;}
 int yes=1;setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,&yes,sizeof(yes));
 memset(&serverAddr,0,sizeof(serverAddr));serverAddr.sin_family=AF_INET;serverAddr.sin_port=htons(PORT);serverAddr.sin_addr.s_addr=inet_addr(SERVER);
 confirmError=0;connectEvents=0;confirmAttempts=0;
 int rc=connect(fd,(struct sockaddr*)&serverAddr,sizeof(serverAddr));initialConnectError=rc<0?errno:0;last=now();
 TcpResult result=classify_connect(rc,initialConnectError);
 if(result==TCP_READY){state=REQUEST;reconnects++;strcpy(status,"Connected; requesting frame");}
 else if(result==TCP_PENDING){state=CONNECTING;strcpy(status,"Connecting to S3");}
 else failSocket("connect() failed",initialConnectError);
}
static int mouseAxis(int value){int mag=abs(value);if(mag<18)return 0;int speed=(mag-18)*(mag-18)/950+1;if(speed>24)speed=24;return value<0?-speed:speed;}
// Never interleave partial input and render-result records on the TCP byte stream.
static bool sendMouse(void){
 if(!mousePending)return true;
 int n=send(fd,mousePacket+mouseOffset,sizeof(mousePacket)-mouseOffset,0);
 if(n>0){mouseOffset+=(unsigned)n;if(mouseOffset==sizeof(mousePacket)){mousePending=false;mouseOffset=0;return true;}return false;}
 if(n==0||!again())failSocket("Mouse send failed",n<0?errno:0);
 return false;
}
static void tick(void){
 if(state==OFFLINE){if(now()>=retry)start();return;}
 if(now()-last>6000){const char *why=state==CONNECTING?"TCP connect timeout":state==HEADER?"No JPEG header received":state==PAYLOAD?"JPEG payload timeout":"Request/ACK timeout";failSocket(why,ETIMEDOUT);return;}
 if(state==CONNECTING){
  confirmAttempts++;
  TcpResult result=confirm_connect(fd,(struct sockaddr*)&serverAddr,sizeof(serverAddr),&confirmError,&connectEvents);
  if(result==TCP_FAILED){failSocket("TCP confirmation failed",confirmError);return;}
  if(result==TCP_PENDING)return;
  state=REQUEST;last=now();reconnects++;strcpy(status,"Connected; requesting frame");
 }
 if(mousePending&&!sendMouse())return;
 if(state==RESULT_ACK){
  // Game mode allows one outstanding frame; Video mode allows three.
  int n=send(fd,resultAck+ackOffset,sizeof(resultAck)-ackOffset,0);
  if(n>0){ackOffset+=(unsigned)n;last=now();if(ackOffset<sizeof(resultAck))return;ackOffset=0;requestAt=last;state=HEADER;used=0;strcpy(status,"Waiting for streamed JPEG");}
  else{if(n==0||(n<0&&!again()))failSocket("send result/request failed",n<0?errno:0);return;}
 }
 if(state==REQUEST){uint8_t cmd=gaming?'L':'P';int n=send(fd,&cmd,1,0);if(n==1){requested++;state=HEADER;used=0;last=requestAt=now();strcpy(status,"Waiting for streamed JPEG");}else{if(n==0||(n<0&&!again()))failSocket("send stream start failed",n<0?errno:0);return;}}
 if((mouseEnabled||mouseRelease)&&now()-mouseAt>=16){circlePosition c;hidCircleRead(&c);uint32_t keys=hidKeysHeld();mousePacket[0]='M';mousePacket[1]=(uint8_t)(int8_t)(mouseEnabled?mouseAxis(c.dx):0);mousePacket[2]=(uint8_t)(int8_t)(mouseEnabled?mouseAxis(-c.dy):0);mousePacket[3]=mouseEnabled?((keys&KEY_L?1:0)|(keys&KEY_R?2:0)):0;mousePending=true;mouseOffset=0;mouseAt=now();mouseRelease=false;if(!sendMouse())return;}
 // Bounded by a single complete frame, no waiting in the UI/render loop.
 for(unsigned reads=0;reads<64;reads++){
  uint8_t *dest=state==HEADER?header:jpeg;size_t length=state==HEADER?sizeof(header):expected;
  int n=recv(fd,dest+used,length-used,0);
  if(n==0){failSocket("S3 closed; reconnecting",0);return;}if(n<0){if(!again())failSocket("recv() failed",errno);return;}
  used+=(size_t)n;last=now();if(used!=length)continue;
  if(state==HEADER){if(memcmp(header,"BD45",4)){failSocket("Invalid video header",0);return;}headers++;headerAt=now();seq=get32(header+4);expected=get32(header+8);if(!expected||expected>MAX_JPEG){failSocket("Invalid JPEG length",0);return;}used=0;state=PAYLOAD;strcpy(status,"Receiving JPEG");continue;}
  complete++;uint64_t arrived=now();uint8_t *fb=gfxGetFramebuffer(GFX_TOP,GFX_LEFT,NULL,NULL);
  bool ok=decode_video(jpeg,expected,fb);uint64_t afterDecode=now();
  if(ok){gfxFlushBuffers();gfxScreenSwapBuffers(GFX_TOP,false);gspWaitForVBlank();frames++;bytes+=expected;strcpy(status,"Streaming");resultAck[0]='G';}else{bad++;strcpy(status,"Bad JPEG skipped");resultAck[0]='B';}
  resultAck[1]='T';uint64_t values[4]={arrived-requestAt,afterDecode-arrived,now()-afterDecode,arrived-headerAt};
  for(unsigned i=0;i<4;i++)resultAck[i+2]=(uint8_t)(values[i]>255?255:values[i]);
  netMs+=arrived-requestAt;headerMs+=headerAt-requestAt;bodyMs+=arrived-headerAt;decodeMs+=afterDecode-arrived;displayMs+=now()-afterDecode;timed++;
  used=0;ackOffset=0;state=RESULT_ACK;last=now();return;
 }
}
int main(void){
 gfxInitDefault();osSetSpeedupEnable(true);gfxSet3D(false);gfxSetDoubleBuffering(GFX_TOP,true);consoleInit(GFX_BOTTOM,NULL);gfxSetDoubleBuffering(GFX_BOTTOM,false);
 memset(gfxGetFramebuffer(GFX_TOP,GFX_LEFT,NULL,NULL),0,VIDEO_BYTES);gfxFlushBuffers();gfxScreenSwapBuffers(GFX_TOP,false);gspWaitForVBlank();memset(gfxGetFramebuffer(GFX_TOP,GFX_LEFT,NULL,NULL),0,VIDEO_BYTES);gfxFlushBuffers();gfxScreenSwapBuffers(GFX_TOP,false);gspWaitForVBlank();
 uint32_t *soc=memalign(0x1000,SOC_SIZE);Result r=soc?socInit(soc,SOC_SIZE):(Result)-1;
 if(R_FAILED(r)){printf("SOC initialization failed: %08lX\nSTART to exit\n",(unsigned long)r);while(aptMainLoop()){hidScanInput();if(hidKeysDown()&KEY_START)break;gspWaitForVBlank();}free(soc);gfxExit();return 1;}
 uint64_t report=now()-1000;bool paused=false;
 while(aptMainLoop()){
  hidScanInput();uint32_t keys=hidKeysDown();if(keys&KEY_START)break;
  if(keys&KEY_SELECT){if(audio_running())audio_stop();else if(!audio_start())strcpy(status,"Audio DSP unavailable (dspfirm.cdc)");}
  if(keys&KEY_Y){mouseEnabled=!mouseEnabled;if(!mouseEnabled)mouseRelease=true;}
  if(keys&KEY_X){gaming=!gaming;paused=false;disconnect("Mode changed; reconnecting");retry=0;}
  if(keys&KEY_A){paused=false;disconnect("Reconnecting");retry=0;}
  if(keys&KEY_B){paused=!paused;if(paused){audio_stop();disconnect("Paused");}else{retry=0;strcpy(status,"Resuming");}}
  if(!paused)tick();
  uint64_t t=now();if(t-report>=1000){double sec=(t-report)/1000.0;consoleClear();struct in_addr ip;ip.s_addr=(uint32_t)gethostid();const char *local=inet_ntoa(ip);printf("SILLY SCREENS R54 / %s 400x240\nWi-Fi bars %u/3 | IP %s\nServer %s:%d\n%s\nLast: %s\nerrno %d | start %d | check %d\nPoll 0x%X | checks %u\nConnections %u | stream starts %u\nHeaders %u | complete JPEG %u\nPayload %u/%u bytes\nFrame %lu | decode errors %u\nDisplay %.1f FPS | %.2f Mbps\n\nA reconnect | B pause | X mode\nY mouse %s | L/R click | START exit\n",gaming?"GAME":"VIDEO",(unsigned)osGetWifiStrength(),local?local:"unknown",SERVER,PORT,status,lastFailure,lastError,initialConnectError,confirmError,(unsigned)connectEvents,confirmAttempts,reconnects,requested,headers,complete,(unsigned)used,(unsigned)expected,(unsigned long)seq,bad,frames/sec,bytes*8.0/sec/1000000.0,mouseEnabled?"ON":"OFF");printf("Avg ms: net %.1f (head %.1f/body %.1f)\nDecode %.1f | display %.1f\n",netMs/(double)(timed?timed:1),headerMs/(double)(timed?timed:1),bodyMs/(double)(timed?timed:1),decodeMs/(double)(timed?timed:1),displayMs/(double)(timed?timed:1));frames=0;bytes=0;timed=0;netMs=headerMs=bodyMs=decodeMs=displayMs=0;printf("SELECT audio %s | packets %u | drops %u\n",audio_running()?"ON":"OFF",audio_packets(),audio_drops());report=t;gfxFlushBuffers();}
  // Poll networking independently of the 60 Hz display refresh.
  svcSleepThread(500000LL);
 }
 audio_stop();if(fd>=0)close(fd);
 socExit();free(soc);gfxExit();return 0;
}
