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
#include "input55.h"
#include "connect_state.h"
#define SOC_SIZE (1024*1024)
#define SERVER "192.168.83.1"
#define PORT 4778
static uint8_t jpeg[MAX_JPEG],bottomFrame[BOTTOM_BYTES];
static bool dualActive=false;static unsigned dualToken=0;static uint64_t dualUntil=0,dualSendAt=0;static bool chord=false,chordUsed=false;
static bool gaming=true,mouseEnabled=false,audioWanted=true;
static unsigned screenMode=SS_MENU,extraButtons=0;static uint8_t keyboardModifiers=0,keyUsage=0;
static int rightX=0,rightY=0;static bool rightTouch=false,uiDirty=true,keysArmed=false;
static uint32_t physicalHeld=0;static double avgNet=0,avgDecode=0,avgDisplay=0;static int circleX=0,circleY=0;
static uint8_t inputPacket[10];static unsigned inputOffset=0,inputLength=0,inputPhase=0;static uint64_t inputAt=0;
static bool drawTouch=false;static int drawX=0,drawY=0;static uint64_t drawUntil=0;
static bool trackTouch=false;static int trackX=0,trackY=0,trackDX=0,trackDY=0;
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
static void disconnect(const char *why){snprintf(lastFailure,sizeof(lastFailure),"%s",why);if(fd>=0){close(fd);fd=-1;}state=OFFLINE;dualActive=false;dualUntil=0;uiDirty=true;drawTouch=false;drawUntil=0;trackTouch=false;trackDX=trackDY=0;used=expected=0;ackOffset=0;mousePending=false;mouseOffset=0;mouseRelease=false;inputOffset=inputLength=0;inputPhase=0;retry=now()+750;snprintf(status,sizeof(status),"%s",why);}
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
static int mouseAxis(int value,unsigned elapsed){int mag=abs(value);if(mag<14)return 0;int speed=(mag-14)*(mag-14)/330+1;if(speed>65)speed=65;speed=ss_clamp(speed*(int)elapsed/16,1,127);return value<0?-speed:speed;}
// Never interleave partial input and render-result records on the TCP byte stream.
static bool sendMouse(void){
 if(!mousePending)return true;
 int n=send(fd,mousePacket+mouseOffset,sizeof(mousePacket)-mouseOffset,0);
 if(n>0){mouseOffset+=(unsigned)n;if(mouseOffset==sizeof(mousePacket)){mousePending=false;mouseOffset=0;return true;}return false;}
 if(n==0||!again())failSocket("Mouse send failed",n<0?errno:0);
 return false;
}
static bool sendInput(void){
 if(!inputLength)return true;
 int n=send(fd,inputPacket+inputOffset,inputLength-inputOffset,0);
 if(n>0){inputOffset+=(unsigned)n;if(inputOffset==inputLength){inputOffset=inputLength=0;return true;}return false;}
 if(n==0||!again())failSocket("Input send failed",n<0?errno:0);
 return false;
}
// RGB565 bottom console framebuffer; keep the 24px tabs and footer.
static void mirrorDrawing(const uint8_t *top){
 uint16_t *out=(uint16_t*)gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL);
 for(unsigned x=0;x<320;x++){
  const uint8_t *col=top+(size_t)(x*400/320)*240*3;
  uint16_t *dst=out+(size_t)x*240;
  for(unsigned y=0;y<192;y++){const uint8_t *p=col+(y*240/192)*3;dst[y+24]=(uint16_t)(((p[2]>>3)<<11)|((p[1]>>2)<<5)|(p[0]>>3));}
 }
}
static void presentBottom(void){
 uint16_t *out=(uint16_t*)gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL);
 for(unsigned i=0;i<320*240;i++){const uint8_t *p=bottomFrame+i*3;out[i]=(uint16_t)(((p[2]>>3)<<11)|((p[1]>>2)<<5)|(p[0]>>3));}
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
 if(inputLength&&!sendInput())return;
 if(state==RESULT_ACK){
  // Game mode allows one outstanding frame; Video mode allows three.
  int n=send(fd,resultAck+ackOffset,sizeof(resultAck)-ackOffset,0);
  if(n>0){ackOffset+=(unsigned)n;last=now();if(ackOffset<sizeof(resultAck))return;ackOffset=0;requestAt=last;state=HEADER;used=0;strcpy(status,"Waiting for streamed JPEG");}
  else{if(n==0||(n<0&&!again()))failSocket("send result/request failed",n<0?errno:0);return;}
 }
 if(state==REQUEST){uint8_t cmd=gaming?'L':'P';int n=send(fd,&cmd,1,0);if(n==1){requested++;state=HEADER;used=0;last=requestAt=now();strcpy(status,"Waiting for streamed JPEG");}else{if(n==0||(n<0&&!again()))failSocket("send stream start failed",n<0?errno:0);return;}}
 if(now()<dualUntil&&now()-dualSendAt>=25){mousePacket[0]='M';mousePacket[1]=(uint8_t)dualToken;mousePacket[2]=0;mousePacket[3]=0x40;mousePending=true;mouseOffset=0;dualSendAt=now();if(!sendMouse())return;}
 else if(((!dualActive&&(mouseEnabled||screenMode==SS_DRAW))||mouseRelease)&&now()-mouseAt>=8){
  uint64_t t=now();unsigned elapsed=(unsigned)(t-mouseAt>64?64:t-mouseAt);int dx=mouseEnabled?mouseAxis(circleX,elapsed):0,dy=mouseEnabled?mouseAxis(-circleY,elapsed):0;
  int tx=ss_clamp(trackDX,-127-dx,127-dx),ty=ss_clamp(trackDY,-127-dy,127-dy);trackDX-=tx;trackDY-=ty;
  mousePacket[0]='M';if(dualActive){mousePacket[1]=mousePacket[2]=mousePacket[3]=0;}else if(screenMode==SS_DRAW){ss_draw_report(mousePacket+1,drawX,drawY,drawTouch||t<drawUntil);}else{mousePacket[1]=(uint8_t)(int8_t)(mouseEnabled?dx+tx:0);mousePacket[2]=(uint8_t)(int8_t)(mouseEnabled?dy+ty:0);mousePacket[3]=mouseEnabled?((physicalHeld&KEY_L?1:0)|(physicalHeld&KEY_R?2:0)):0;}
  mousePending=true;mouseOffset=0;mouseAt=t;mouseRelease=false;if(!sendMouse())return;
 }
 if(keysArmed&&now()-inputAt>=8){inputAt=now();inputPacket[0]=inputPhase?'U':'V';if(inputPhase){memset(inputPacket+1,0,8);if(screenMode==SS_KEYS){inputPacket[1]=keyboardModifiers;inputPacket[3]=keyUsage;}inputLength=9;}else{ss_pad(inputPacket+1,screenMode==SS_GAMEPAD?physicalHeld:0,screenMode==SS_GAMEPAD?circleX:0,screenMode==SS_GAMEPAD?circleY:0,screenMode==SS_GAMEPAD?rightX:0,screenMode==SS_GAMEPAD?rightY:0,screenMode==SS_GAMEPAD?extraButtons:0);inputLength=10;}inputOffset=0;inputPhase^=1;if(!sendInput())return;}
 // Bounded by a single complete frame, no waiting in the UI/render loop.
 for(unsigned reads=0;reads<64;reads++){
  uint8_t *dest=state==HEADER?header:jpeg;size_t length=state==HEADER?sizeof(header):expected;
  int n=recv(fd,dest+used,length-used,0);
  if(n==0){failSocket("S3 closed; reconnecting",0);return;}if(n<0){if(!again())failSocket("recv() failed",errno);return;}
  used+=(size_t)n;last=now();if(used!=length)continue;
  if(state==HEADER){if(memcmp(header,"BD45",4)){failSocket("Invalid video header",0);return;}headers++;headerAt=now();seq=get32(header+4);expected=get32(header+8);if(!expected||expected>MAX_JPEG){failSocket("Invalid JPEG length",0);return;}used=0;state=PAYLOAD;strcpy(status,"Receiving JPEG");continue;}
  complete++;uint64_t arrived=now();uint8_t *fb=gfxGetFramebuffer(GFX_TOP,GFX_LEFT,NULL,NULL);
  int dual=0;bool ok=decode_video_dual(jpeg,expected,fb,bottomFrame,&dual);uint64_t afterDecode=now();
  if(ok){if(dualActive!=(dual!=0)){dualActive=dual!=0;drawTouch=false;drawUntil=0;trackTouch=false;trackDX=trackDY=0;mouseRelease=true;uiDirty=true;if(!dualActive)consoleClear();}if(dualActive)presentBottom();else if(screenMode==SS_DRAW)mirrorDrawing(fb);gfxFlushBuffers();gfxScreenSwapBuffers(GFX_TOP,false);gspWaitForVBlank();frames++;bytes+=expected;strcpy(status,"Streaming");resultAck[0]='G';}else{bad++;strcpy(status,"Bad JPEG skipped");resultAck[0]='B';}
  resultAck[1]='T';uint64_t values[4]={arrived-requestAt,afterDecode-arrived,now()-afterDecode,arrived-headerAt};
  for(unsigned i=0;i<4;i++)resultAck[i+2]=(uint8_t)(values[i]>255?255:values[i]);
  netMs+=arrived-requestAt;headerMs+=headerAt-requestAt;bodyMs+=arrived-headerAt;decodeMs+=afterDecode-arrived;displayMs+=now()-afterDecode;timed++;
  used=0;ackOffset=0;state=RESULT_ACK;last=now();return;
 }
}
static void setMode(unsigned mode){
 if(screenMode==mode)return;consoleClear();screenMode=mode;drawTouch=false;drawUntil=0;extraButtons=0;keyUsage=keyboardModifiers=0;rightX=rightY=0;rightTouch=false;trackTouch=false;trackDX=trackDY=0;mouseEnabled=mode==SS_MOUSE;mouseAt=now();mouseRelease=true;keysArmed=true;uiDirty=true;
}
static void bottom(bool paused,double fps,double mbps){
 if(dualActive)return;
 if(screenMode!=SS_DRAW)consoleClear();
 const char *tabs[]={" HOME   "," PAD    "," KEYS   "," MOUSE  "," DRAW   "};
 printf("\x1b[1;1H");for(unsigned i=0;i<5;i++)printf("%s%s\x1b[0m",i==screenMode?"\x1b[30;46m":"\x1b[37;44m",tabs[i]);
 if(screenMode==SS_DRAW){printf("\x1b[28;1H\x1b[36m TOUCH TO DRAW  |  HOME TO EXIT\x1b[0m");gfxFlushBuffers();return;}
 printf("\x1b[3;1H%s | %.1f FPS | %s",screenMode==SS_GAMEPAD?"GAMEPAD":screenMode==SS_KEYS?"KEYBOARD":screenMode==SS_MOUSE?"MOUSE":"STREAMING DECK",fps,gaming?"GAME":"VIDEO");
 if(screenMode==SS_GAMEPAD){
  printf("\x1b[6;1H LT  [%c]                         RT [%c]",extraButtons&1?'X':' ',extraButtons&2?'X':' ');
  printf("\x1b[9;12H+---------------+");
  for(int i=10;i<=22;i++)printf("\x1b[%d;12H|               |",i);
  printf("\x1b[23;12H+---------------+");
  printf("\x1b[%d;%dH+",16+rightY*6/127,20+rightX*6/127);
  printf("\x1b[17;1H L3 [%c]                          R3 [%c]",extraButtons&4?'X':' ',extraButtons&8?'X':' ');
  printf("\x1b[25;1H Circle Pad = left | Touch = right");
 }else if(screenMode==SS_KEYS){
  const char*rows[]={" 1   2   3   4   5   6   7   8   9   0"," Q   W   E   R   T   Y   U   I   O   P"," A   S   D   F   G   H   J   K   L  BS"," Z   X   C   V   B   N   M   ,   .   /","SHF CTL ALT    SPACE    ENT TAB ESC WIN"};
  for(int i=0;i<5;i++)printf("\x1b[%d;1H%s",7+i*4,rows[i]);
  printf("\x1b[26;1HModifiers: %s%s%s%s",keyboardModifiers&2?"SHIFT ":"",keyboardModifiers&1?"CTRL ":"",keyboardModifiers&4?"ALT ":"",keyboardModifiers&8?"WIN ":"");
 }else if(screenMode==SS_MOUSE){
  printf("\x1b[8;1H Circle Pad or drag touchscreen");
  printf("\x1b[10;1H L = left click | R = right click");
  printf("\x1b[13;1H Touch area below tabs = trackpad");
 }else{
  struct in_addr ip;ip.s_addr=(uint32_t)gethostid();printf("\x1b[5;1HWi-Fi %u/3 | %s",(unsigned)osGetWifiStrength(),inet_ntoa(ip));
  printf("\x1b[7;1H%s\nLast: %s\nErr %d | Seq %lu\n%.2f Mbps | bad %u\nAudio %s | pkts %u | drop %u",status,lastFailure,lastError,(unsigned long)seq,mbps,bad,audio_connected()?"LINK":audio_running()?"WAIT":audioWanted?"ERR":"OFF",audio_packets(),audio_drops());
  if(audioWanted&&!audio_running())printf("\x1b[12;1H DSP error %08X",audio_error());else printf("\x1b[12;1H Audio underruns %u",audio_underruns());
  printf("\x1b[13;1H Net %.1f Decode %.1f Render %.1f ms",avgNet,avgDecode,avgDisplay);
  printf("\x1b[16;1H\x1b[36m GAME / VIDEO       RECONNECT\x1b[0m");
  printf("\x1b[20;1H\x1b[36m AUDIO              %s\x1b[0m",paused?"RESUME":"PAUSE");
  printf("\x1b[24;1H\x1b[36m VOL -    %u%%\x1b[24;25H VOL +\x1b[0m",audio_gain());
  printf("\x1b[27;1H EXIT");
 }
 printf("\x1b[29;1H START+SELECT: second display");
 gfxFlushBuffers();
}
int main(void){
 gfxInitDefault();osSetSpeedupEnable(true);gfxSet3D(false);gfxSetDoubleBuffering(GFX_TOP,true);consoleInit(GFX_BOTTOM,NULL);gfxSetDoubleBuffering(GFX_BOTTOM,false);
 memset(gfxGetFramebuffer(GFX_TOP,GFX_LEFT,NULL,NULL),0,VIDEO_BYTES);gfxFlushBuffers();gfxScreenSwapBuffers(GFX_TOP,false);gspWaitForVBlank();memset(gfxGetFramebuffer(GFX_TOP,GFX_LEFT,NULL,NULL),0,VIDEO_BYTES);gfxFlushBuffers();gfxScreenSwapBuffers(GFX_TOP,false);gspWaitForVBlank();
 uint32_t *soc=memalign(0x1000,SOC_SIZE);Result r=soc?socInit(soc,SOC_SIZE):(Result)-1;
 if(R_FAILED(r)){printf("SOC initialization failed: %08lX\nSTART to exit\n",(unsigned long)r);while(aptMainLoop()){hidScanInput();if(hidKeysDown()&KEY_START)break;gspWaitForVBlank();}free(soc);gfxExit();return 1;}
 if(!audio_start())strcpy(status,"DSP unavailable: check DSP firmware");
 uint64_t report=now(),drawAt=0;bool paused=false,quit=false;double fps=0,mbps=0;
 while(aptMainLoop()&&!quit){
  hidScanInput();uint32_t down=hidKeysDown(),up=hidKeysUp();physicalHeld=hidKeysHeld();circlePosition circle;hidCircleRead(&circle);circleX=circle.dx;circleY=circle.dy;touchPosition touch;hidTouchRead(&touch);
  bool both=(physicalHeld&(KEY_START|KEY_SELECT))==(KEY_START|KEY_SELECT);
  if(both&&!chord){chord=true;chordUsed=true;dualToken=dualToken%255+1;dualUntil=now()+250;dualSendAt=0;drawTouch=false;drawUntil=0;mouseRelease=true;}
  if(!both)chord=false;
  if(chordUsed){down&=~(KEY_START|KEY_SELECT);up&=~(KEY_START|KEY_SELECT);physicalHeld&=~(KEY_START|KEY_SELECT);if(!(hidKeysHeld()&(KEY_START|KEY_SELECT)))chordUsed=false;}
  if(!dualActive&&(down&KEY_TOUCH)){
   if(touch.py<24){setMode(ss_clamp(touch.px/64,0,4));}
   else if(screenMode==SS_DRAW){if(touch.py<216){drawTouch=true;drawX=ss_clamp(touch.px,0,319);drawY=ss_clamp((int)touch.py-24,0,191);drawUntil=now()+24;}}
   else if(screenMode==SS_MENU){
    if(touch.py>=112&&touch.py<144){if(touch.px<160){gaming=!gaming;paused=false;disconnect("Stream mode changed");retry=0;}else{paused=false;disconnect("Reconnecting");retry=0;}}
    else if(touch.py>=144&&touch.py<176){if(touch.px<160){audioWanted=!audioWanted;if(!audioWanted)audio_stop();else if(!audio_start())strcpy(status,"DSP unavailable");}else{paused=!paused;if(paused){audio_stop();disconnect("Paused");}else{retry=0;if(audioWanted&&!audio_running())audio_start();}}}
    else if(touch.py>=176&&touch.py<208){unsigned gain=audio_gain();audio_set_gain(touch.px<160?(gain>=150?gain-50:100):gain+50);}
    else if(touch.py>=208&&touch.py<232&&touch.px<160)quit=true;
    uiDirty=true;
   }else if(screenMode==SS_GAMEPAD){
    if(touch.px>=88&&touch.px<224&&touch.py>=64&&touch.py<192)rightTouch=true;
    else if(touch.px<80&&touch.py>=32&&touch.py<80)extraButtons^=1;
    else if(touch.px>=240&&touch.py>=32&&touch.py<80)extraButtons^=2;
    else if(touch.px<80&&touch.py>=104&&touch.py<160)extraButtons^=4;
    else if(touch.px>=240&&touch.py>=104&&touch.py<160)extraButtons^=8;
    uiDirty=true;
   }else if(screenMode==SS_MOUSE){
    trackTouch=true;trackX=touch.px;trackY=touch.py;
   }else if(screenMode==SS_KEYS){
    uint8_t k=ss_touch_key(touch.px,touch.py);if(k>=0xe0&&k<=0xe7)keyboardModifiers^=(uint8_t)(1u<<(k-0xe0));else keyUsage=k;uiDirty=true;
   }
  }
  if(!dualActive&&screenMode==SS_GAMEPAD&&rightTouch&&(physicalHeld&KEY_TOUCH)){rightX=ss_clamp(((int)touch.px-156)*127/64,-127,127);rightY=ss_clamp(((int)touch.py-128)*127/64,-127,127);}
  if(!dualActive&&screenMode==SS_MOUSE&&trackTouch&&(physicalHeld&KEY_TOUCH)){trackDX=ss_clamp(trackDX+((int)touch.px-trackX)*3,-512,512);trackDY=ss_clamp(trackDY+((int)touch.py-trackY)*3,-512,512);trackX=touch.px;trackY=touch.py;}
  if(!dualActive&&screenMode==SS_DRAW&&drawTouch&&(physicalHeld&KEY_TOUCH)){drawX=ss_clamp(touch.px,0,319);drawY=ss_clamp((int)touch.py-24,0,191);}
  if(up&KEY_TOUCH){drawTouch=false;trackTouch=false;rightTouch=false;rightX=rightY=0;keyUsage=0;uiDirty=true;}
  // Physical buttons are exclusively game inputs while the PAD tab is active.
  if(!dualActive&&screenMode==SS_MENU){if(up&KEY_START)quit=true;if(down&KEY_A){paused=false;disconnect("Reconnecting");retry=0;}if(down&KEY_B){paused=!paused;if(paused){audio_stop();disconnect("Paused");}else{retry=0;if(audioWanted&&!audio_running())audio_start();}}if(down&KEY_X){gaming=!gaming;paused=false;disconnect("Stream mode changed");retry=0;}if(up&KEY_SELECT){audioWanted=!audioWanted;if(!audioWanted)audio_stop();else if(!audio_start())strcpy(status,"DSP unavailable");}}
  if(!paused&&!quit)tick();
  uint64_t time=now();if(time-report>=1000){double sec=(time-report)/1000.0;fps=frames/sec;mbps=bytes*8.0/sec/1000000.0;if(timed){avgNet=netMs/(double)timed;avgDecode=decodeMs/(double)timed;avgDisplay=displayMs/(double)timed;}frames=0;bytes=0;timed=0;netMs=headerMs=bodyMs=decodeMs=displayMs=0;report=time;uiDirty=true;}
  if(uiDirty||((screenMode==SS_GAMEPAD)&&time-drawAt>=100)){bottom(paused,fps,mbps);drawAt=time;uiDirty=false;}
  svcSleepThread(500000LL);
 }
 audio_stop();if(fd>=0)close(fd);socExit();free(soc);gfxExit();return 0;
}
