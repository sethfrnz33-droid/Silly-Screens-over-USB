#include <3ds.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <poll.h>
#include "audio.h"
#include "audio_gain.h"
#include "connect_state.h"
enum {RATE=24000,FRAMES=480,BYTES=1920,PORT=4779,SLOTS=5};
static atomic_bool running=false;
static atomic_uint gainPercent=200;
static atomic_uint packets=0,drops=0,underruns=0;
static bool primed=false;
static atomic_bool connected=false;static atomic_uint initError=0;
static Thread worker;
static uint8_t *samples;
static ndspWaveBuf wave[SLOTS];
static bool again(void){return errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR;}
static void clearAudio(void){ndspChnWaveBufClear(0);ndspChnSetPaused(0,true);primed=false;for(unsigned i=0;i<SLOTS;i++){memset(&wave[i],0,sizeof(wave[i]));wave[i].data_vaddr=samples+i*BYTES;wave[i].nsamples=FRAMES;}}
static bool readPacket(int fd,uint8_t*p){
 unsigned pos=0;uint64_t last=osGetTime();
 while(atomic_load(&running)&&(!pos||osGetTime()-last<1000)){
  int n=recv(fd,p+pos,BYTES-pos,0);
  if(n>0){pos+=(unsigned)n;last=osGetTime();if(pos==BYTES)return true;}
  else if(n==0||!again())return false;
  else svcSleepThread(1000000LL);
 }
 return false;
}
static bool ack(int fd){uint8_t a='A';uint64_t start=osGetTime();while(atomic_load(&running)&&osGetTime()-start<200){int n=send(fd,&a,1,0);if(n==1)return true;if(n==0||!again())return false;svcSleepThread(1000000LL);}return false;}
static unsigned queued(void){unsigned n=0;for(unsigned i=0;i<SLOTS;i++)if(wave[i].status==NDSP_WBUF_QUEUED||wave[i].status==NDSP_WBUF_PLAYING)n++;return n;}
static void play(const uint8_t*p){
 if(primed&&!queued()){atomic_fetch_add(&underruns,1);primed=false;ndspChnSetPaused(0,true);}
 for(unsigned i=0;i<SLOTS;i++)if(wave[i].status==NDSP_WBUF_FREE||wave[i].status==NDSP_WBUF_DONE){
  uint8_t *out=samples+i*BYTES;unsigned gain=atomic_load(&gainPercent);
  if(gain==100)memcpy(out,p,BYTES);else for(unsigned j=0;j<BYTES;j+=2){unsigned raw=(unsigned)p[j]|((unsigned)p[j+1]<<8);int16_t pcm=(int16_t)(raw>=32768?(int32_t)raw-65536:(int32_t)raw);uint16_t boosted=(uint16_t)ss_audio_gain(pcm,gain);out[j]=(uint8_t)boosted;out[j+1]=(uint8_t)(boosted>>8);}
  DSP_FlushDataCache(samples+i*BYTES,BYTES);ndspChnWaveBufAdd(0,&wave[i]);atomic_fetch_add(&packets,1);if(!primed&&queued()>=3){primed=true;ndspChnSetPaused(0,false);}return;
 }
 atomic_fetch_add(&drops,1);
}
static void run(void*unused){
 (void)unused;uint8_t p[BYTES];
 while(atomic_load(&running)){
  int fd=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
  if(fd>=0){
   int yes=1;setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,&yes,sizeof(yes));
   struct sockaddr_in a={0};a.sin_family=AF_INET;a.sin_port=htons(PORT);a.sin_addr.s_addr=inet_addr("192.168.83.1");
   if(fcntl(fd,F_SETFL,O_NONBLOCK)==0){
    int rc=connect(fd,(struct sockaddr*)&a,sizeof(a));TcpResult state=classify_connect(rc,rc<0?errno:0);int err=0;short ev=0;uint64_t start=osGetTime();
    while(state==TCP_PENDING&&atomic_load(&running)&&osGetTime()-start<2000){state=confirm_connect(fd,(struct sockaddr*)&a,sizeof(a),&err,&ev);if(state==TCP_PENDING)svcSleepThread(2000000LL);}
    if(state==TCP_READY){atomic_store(&connected,true);while(atomic_load(&running)&&readPacket(fd,p)){play(p);if(!ack(fd))break;}}
    atomic_store(&connected,false);
   }
   close(fd);clearAudio();
  }
  for(unsigned i=0;i<20&&atomic_load(&running);i++)svcSleepThread(25000000LL);
 }
}
bool audio_start(void){
 if(worker)return true;
 Result result=ndspInit();atomic_store(&initError,(unsigned)result);if(R_FAILED(result))return false;
 samples=linearAlloc(SLOTS*BYTES);if(!samples){atomic_store(&initError,0xffffffffu);ndspExit();return false;}
 ndspSetOutputMode(NDSP_OUTPUT_STEREO);ndspChnReset(0);ndspChnSetInterp(0,NDSP_INTERP_LINEAR);ndspChnSetRate(0,RATE);ndspChnSetFormat(0,NDSP_FORMAT_STEREO_PCM16);
 float mix[12]={1.0f,1.0f};ndspChnSetMix(0,mix);clearAudio();atomic_store(&packets,0);atomic_store(&drops,0);atomic_store(&underruns,0);atomic_store(&running,true);
 worker=threadCreate(run,NULL,16384,0x2f,0,false);if(!worker){atomic_store(&initError,0xfffffffeu);atomic_store(&running,false);ndspExit();linearFree(samples);samples=NULL;return false;}return true;
}
void audio_stop(void){if(!worker)return;atomic_store(&running,false);threadJoin(worker,U64_MAX);threadFree(worker);worker=NULL;atomic_store(&connected,false);ndspExit();linearFree(samples);samples=NULL;}
bool audio_running(void){return atomic_load(&running);}
unsigned audio_packets(void){return atomic_load(&packets);}
unsigned audio_drops(void){return atomic_load(&drops);}

bool audio_connected(void){return atomic_load(&connected);}
unsigned audio_error(void){return atomic_load(&initError);}

unsigned audio_underruns(void){return atomic_load(&underruns);}

unsigned audio_gain(void){return atomic_load(&gainPercent);}
void audio_set_gain(unsigned percent){atomic_store(&gainPercent,percent<100?100:percent>800?800:percent);}
