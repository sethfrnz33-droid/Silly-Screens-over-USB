#include <Arduino.h>
#include <Wire.h>
#include <Preferences.h>
#include <fabgl.h>
#include <driver/gpio.h>
#include <esp_heap_caps.h>
#include "PWM64.h"
#include <WiFi.h>
#include <lwip/sockets.h>
#include <errno.h>
#include <atomic>
#include "LinkConfig.h"
#include "StreamProtocol.h"
// Original R7 wiring and IVAD initialization, including measured color cycle.
constexpr int PIN_R=25,PIN_G=23,PIN_B=26,PIN_H=19,PIN_V=18;
constexpr int PIN_SDA=21,PIN_SCL=22;
constexpr uint8_t IVAD=0x46,EE=0x53;
#ifndef CRT_COLOR_CYCLE
#define CRT_COLOR_CYCLE 1
#endif
const fabgl::RGB888 palette[8]={{0,0,0},{255,0,0},{0,255,0},{255,255,0},{0,0,255},{255,0,255},{0,255,255},{255,255,255}};
class RGBDisplay : public fabgl::VGA8Controller {
protected: void setupDefaultPalette() override {for(int i=0;i<8;++i)setPaletteItem(i,palette[i]);}
public: void restoreRGBPalette(){setupDefaultPalette();updateRGB2PaletteLUT();}
};
RGBDisplay Display;
fabgl::Canvas cv(&Display);
constexpr uint8_t DEFAULT_X=0xB0,DEFAULT_Y=0x49;
uint8_t positionX=DEFAULT_X,positionY=DEFAULT_Y;
Preferences geometryPrefs;
bool prefsReady=false,videoReady=false;
static std::atomic<bool> initialized{false};


// 59.05476 MHz / 984 = 60.015 kHz; 200*4 = 800 lines; 75.019 Hz.
// 768 samples = 256 logical pixels; QuadScan gives 768 visible lines.
const char *MODE="\"Brick PWM64\" 59.05476 768 780 852 984 192 193 194 200 +HSync +VSync QuadScan";
static_assert(pwm64::W==stream29::W && pwm64::H==stream29::H, "Geometry mismatch");
static pwm64::Encoder encoder;
static bool cycle=CRT_COLOR_CYCLE;
bool probe(uint8_t a) { Wire.beginTransmission(a); return Wire.endTransmission()==0; }
bool writeReg(uint8_t r,uint8_t v) {
  Serial.printf("WRITE IVAD [%02X] = %02X ...\n",r,v);
  Wire.beginTransmission(IVAD); Wire.write(r); Wire.write(v);
  uint8_t e=Wire.endTransmission();
  Serial.printf("IVAD [%02X] = %02X : %s (%u)\n",r,v,e?"FAIL":"ACK",e);
  return e==0;
}
bool selectEE(uint8_t p) { Wire.beginTransmission(EE); Wire.write(p); return Wire.endTransmission()==0; }
bool readBytes(uint8_t a,uint8_t n) {
  Serial.printf("READ %02X: ",a);
  while(n--) {
    if(Wire.requestFrom(a,(uint8_t)1)!=1){Serial.println("FAIL");return false;}
    Serial.printf("%02X ",Wire.read());
  }
  Serial.println();return true;
}
bool readCalibration(bool second) {
  for(int p=0;p<=0x5A;p+=10) {
    if(!selectEE(p)||!readBytes(EE,second&&p==0x5A?2:10))return false;
  }return true;
}
bool applySettings() {
  // Preserve the user's hardware-tested initialization values.
  const uint8_t v[]={0x93,0x93,0x8F,0x9A,0x7B,0x7B,0xB0,0xDC,0x49,0x92,0xA2,0xDF,0x20,0xC2,0xD2,0x40,0x09,0x27};
  for(uint8_t i=0;i<sizeof(v);++i){
    uint8_t reg=i+1;
    uint8_t value=reg==0x07?positionX:reg==0x09?positionY:v[i];
    if(!writeReg(reg,value))return false;
  }
  return writeReg(0,0xFA);
}
bool initCRT() {
  return writeReg(0x13,0)&&readBytes(IVAD,1)&&writeReg(9,0)&&selectEE(0x33)&&readBytes(EE,1)
    &&writeReg(0x13,0x0A)&&writeReg(0,0)&&writeReg(8,0xE4)&&writeReg(0x12,0xC9)
    &&readCalibration(false)&&applySettings()&&readCalibration(true)&&applySettings();
}

void reportGeometry(){Serial.printf("GEOMETRY X=%02X Y=%02X\n",positionX,positionY);}
void loadGeometry(){
  prefsReady=geometryPrefs.begin("crtgeometry",false);
  if(prefsReady){
    uint8_t x=geometryPrefs.getUChar("x",DEFAULT_X),y=geometryPrefs.getUChar("y",DEFAULT_Y);
    if(x>=0x80)positionX=x;
    if(y<=0x7F)positionY=y;
  }
  reportGeometry();
}
void adjustGeometry(bool horizontal,int delta){
  if(!initialized){Serial.println("Wait for IVAD initialization.");return;}
  uint8_t &value=horizontal?positionX:positionY;
  int next=constrain((int)value+delta,horizontal?0x80:0x00,horizontal?0xFF:0x7F);
  if(next!=value && writeReg(horizontal?0x07:0x09,(uint8_t)next))value=(uint8_t)next;
  reportGeometry();
}
void restoreGeometry(){
  if(!initialized){Serial.println("Wait for IVAD initialization.");return;}
  if(writeReg(0x07,DEFAULT_X))positionX=DEFAULT_X;
  if(writeReg(0x09,DEFAULT_Y))positionY=DEFAULT_Y;
  reportGeometry();
}
void saveGeometry(){
  if(!initialized||!prefsReady){Serial.println("Geometry save unavailable.");return;}
  bool ok=geometryPrefs.putUChar("x",positionX)==1;
  ok=(geometryPrefs.putUChar("y",positionY)==1)&&ok;
  Serial.println(ok?"GEOMETRY SAVED IN ESP32":"GEOMETRY SAVE FAILED");
}

// A single DMA viewport plus packed RX staging uses 18,432 fewer bytes
// than two DMA viewports, and keeps partially received frames off screen.
static stream29::Parser parser;
static uint8_t* stagedFrame=nullptr;
static size_t rasterH=192;
static const char *HIGH_MODE="\"Brick PWM64 high\" 59.05476 768 780 852 984 384 386 388 400 +HSync +VSync DoubleScan";
static void drawTestPattern(){
 uint8_t row[pwm64::W];
 for(int y=0;y<(int)rasterH;++y){
  for(int x=0;x<pwm64::W;++x){
   if(y*192/rasterH<16)row[x]=(x/32&1?3:0)|(x/32&2?12:0)|(x/32&4?48:0);
   else if(y*192/rasterH>=176)row[x]=((x/8+y/8)&1)?63:0;
   else row[x]=((y*192/rasterH-16)/20)*8+x/32;
  }
  encoder.row(row,Display.getScanline(y));
 }
 Serial.printf("Local PWM64 test pattern drawn (256 x %u logical raster)\n",(unsigned)rasterH);
}
static bool tryVideoMode(size_t h,const char* timing){
  // Prefer external RAM for receive staging only, never for FabGL DMA.
  size_t bytes=256*h*3/4;
  if(psramFound())stagedFrame=(uint8_t*)heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
  if(!stagedFrame)stagedFrame=(uint8_t*)heap_caps_malloc(bytes,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
  if(!stagedFrame){Serial.printf("No RX staging RAM for %u rows\n",(unsigned)h);return false;}
  // DMA viewport plus reserve for radio, descriptors and task allocation.
  if(h==384 && heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)<pwm64::STRIDE*h+36000){
    Serial.println("Insufficient internal RAM for high raster plus radio reserve");heap_caps_free(stagedFrame);stagedFrame=nullptr;return false;
  }
  Display.setResolution(timing,pwm64::SW,h,false);
  Serial.printf("Viewport %d x %d double=%d heap=%u\n",Display.getViewPortWidth(),Display.getViewPortHeight(),Display.isDoubleBuffered(),(unsigned)ESP.getFreeHeap());
  if(Display.getViewPortWidth()!=pwm64::SW||Display.getViewPortHeight()!=(int)h||Display.isDoubleBuffered()||(h==384&&heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)<24000)){heap_caps_free(stagedFrame);stagedFrame=nullptr;return false;}
  rasterH=h;parser.maxRaw=bytes;parser.reference=stagedFrame;Display.restoreRGBPalette();drawTestPattern();return true;
}
static bool selectVideoMode(){
 Serial.printf("Before scanout: heap=%u largest DMA=%u\n",(unsigned)ESP.getFreeHeap(),(unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA));
#ifndef BRICK_FORCE_LEGACY_RASTER
 if(tryVideoMode(384,HIGH_MODE))return true;
 Serial.println("High-resolution allocation unavailable; trying proven 192-row raster");
#endif
 return tryVideoMode(192,MODE);
}
static WiFiServer server(LINK_PORT);
static WiFiClient client;

static bool listening=false,connected=false,moreNetwork=false;
static uint32_t lastJoin=0,lastListen=0,lastByte=0,reportAt=0,frames=0,statusAt=0;
static bool firstFrame=false;
static bool dirtyBlock[48];static size_t shownRaw=0;static uint32_t renderUs=0,parseUs=0;static bool ackFailed=false;
static void reportStatus(){Serial.printf("R44 CRT | video=%s IVAD=%s WiFi=%d IP=%s RSSI=%d TCP=%s heap=%u largest DMA=%u\n",videoReady?"OK":"FAILED",initialized?"OK":"WAIT",(int)WiFi.status(),WiFi.localIP().toString().c_str(),WiFi.RSSI(),connected?"STREAM":listening?"LISTEN":"WAIT",(unsigned)ESP.getFreeHeap(),(unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA));}
static uint8_t networkBuffer[1460],logicalRow[pwm64::W];
static void closeClient(const char* reason){if(connected)Serial.printf("Stream closed: %s\n",reason);client.stop();connected=false;parser.reset();shownRaw=0;memset(dirtyBlock,0,sizeof(dirtyBlock));}
static void joinRadio(){
 closeClient("radio reconnect");if(listening)server.end();listening=false;lastListen=0;
 bool modeOK=WiFi.mode(WIFI_STA);WiFi.setAutoReconnect(true);WiFi.setSleep(false);
 Serial.printf("Join %s | mode=%d | heap=%u\n",LINK_SSID,modeOK,(unsigned)ESP.getFreeHeap());
 WiFi.disconnect(false,false);
 bool ok=WiFi.config(IPAddress(192,168,83,2),IPAddress(192,168,83,1),IPAddress(255,255,255,0));
 if(modeOK&&ok)WiFi.begin(LINK_SSID);else Serial.println("Wi-Fi mode or static IP configuration failed");
 lastJoin=millis();
}
static bool writeExact(const uint8_t*p,size_t n){uint32_t start=millis();while(n&&millis()-start<1500){int k=send(client.fd(),p,n,MSG_DONTWAIT);if(k>0){p+=k;n-=k;}else if(k==0||errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR)delay(1);else return false;}return n==0;}
// A congested socket may skip an optional record only if zero bytes were sent.
// Once partially sent, finish it or close to avoid corrupting ACK framing.
static bool diagnosticRecord(const uint8_t*p){int n=send(client.fd(),p,5,MSG_DONTWAIT);if(n==5)return true;if(n>0)return writeExact(p+n,5-n);if(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK||errno==EINTR))return true;return false;}
static void stageRows(size_t row,const uint8_t*data){
 auto* dst=stagedFrame+row*parser.mode->row();size_t bytes=parser.mode->block();
 dirtyBlock[row/8]=!firstFrame||shownRaw!=parser.mode->raw()||memcmp(dst,data,bytes)!=0;
 if(dirtyBlock[row/8])memcpy(dst,data,bytes);
}
static bool presentFrame(uint32_t seq){const auto& m=*parser.mode;size_t lastRow=SIZE_MAX;uint32_t start=micros();bool full=!firstFrame||shownRaw!=m.raw();
 for(size_t y=0;y<rasterH;++y){size_t sy=y*m.h/rasterH;
  if(!full&&!dirtyBlock[sy/8])continue;
  if(sy==lastRow){auto* dst=Display.getScanline(y);auto* prev=Display.getScanline(y-1);if(dst!=prev)memcpy(dst,prev,pwm64::STRIDE);continue;}
  const uint8_t* src=stagedFrame+sy*m.row();if(m.w==stream29::W)stream29::unpack(src,logicalRow);else mode33::expandRow(src,m,logicalRow);
  encoder.row(logicalRow,Display.getScanline(y));lastRow=sy;
 }shownRaw=m.raw();memset(dirtyBlock,0,sizeof(dirtyBlock));renderUs+=micros()-start;if(!firstFrame){firstFrame=true;Serial.println("CRC-valid first frame copied to scanout");}++frames;uint8_t ack[5]={'A'};stream29::put32(ack+1,seq);bool ok=writeExact(ack,sizeof(ack));ackFailed=!ok;return ok;}
static void serviceRadio(){
 moreNetwork=false;uint32_t now=millis();
 if(WiFi.status()!=WL_CONNECTED){if(connected)closeClient("Wi-Fi lost");if(listening){server.end();listening=false;lastListen=0;}if(now-lastJoin>=12000)joinRadio();return;}
 if(!listening){if(lastListen&&now-lastListen<2000)return;lastListen=now;server.begin();listening=bool(server);if(!listening){server.end();return;}server.setNoDelay(true);Serial.printf("TCP ready | IP %s | heap %u\n",WiFi.localIP().toString().c_str(),(unsigned)ESP.getFreeHeap());}
 if(!connected){WiFiClient incoming=server.available();if(!incoming)return;client=incoming;client.setNoDelay(true);client.setTimeout(1);parser.reset();connected=true;lastByte=reportAt=millis();frames=0;firstFrame=false;shownRaw=0;renderUs=parseUs=0;ackFailed=false;memset(dirtyBlock,0,sizeof(dirtyBlock));if(!videoReady){const char* reason="VIDFAIL!";writeExact((const uint8_t*)reason,8);closeClient(reason);return;}const uint8_t hello[8]={'B','C','4','4',uint8_t(pwm64::W),uint8_t(pwm64::W>>8),uint8_t(rasterH),uint8_t(rasterH>>8)};if(!writeExact(hello,8)){closeClient("hello failed");return;}Serial.println("PWM64 streaming connected");}
 size_t budget=16384;
 // Read directly from the same TCP socket; no Arduino RX prefetch buffer,
 // FIONREAD polling or duplicate availability checks in the hot path.
 while(budget){size_t want=min(budget,sizeof(networkBuffer));int n=recv(client.fd(),networkBuffer,want,MSG_DONTWAIT);
  if(n==0){closeClient("peer closed TCP");return;}
  if(n<0){if(errno==EINTR)continue;if(errno==EAGAIN||errno==EWOULDBLOCK)break;Serial.printf("TCP recv errno %d\n",errno);closeClient("TCP receive error");return;}
  budget-=n;lastByte=millis();uint32_t t=micros();
  if(!parser.feed(networkBuffer,n,stageRows,presentFrame)){
   const char* code=parser.error;Serial.printf("R44 receiver error %s sequence %u row %u\n",code,(unsigned)parser.seq,(unsigned)parser.row);uint8_t e[5]={'E'};memcpy(e+1,code,4);writeExact(e,5);
   closeClient("bad frame, CRC, sequence or ACK; last valid image retained");return;
  }parseUs+=micros()-t;lastByte=millis();
 }
 moreNetwork=budget==0;now=millis();if(now-lastByte>10000u){const uint8_t e[5]={'E','C','I','D','L'};writeExact(e,5);closeClient("receive timeout");return;}
 if(now-reportAt>=2000){
  Serial.printf("Displayed %.1f FPS | RSSI %d | free heap %u | PWM64\n",frames*1000.0f/(now-reportAt),WiFi.RSSI(),(unsigned)ESP.getFreeHeap());
  Serial.printf("R44 CRT parse+render %.2f ms/frame | scanout update %.2f ms/frame\n",parseUs/1000.0/(frames?frames:1),renderUs/1000.0/(frames?frames:1));
  if(frames){uint32_t divisor=frames*100u;uint32_t a=min(65535u,parseUs/divisor),b=min(65535u,renderUs/divisor);uint8_t msg[5]={'R'};stream29::put32(msg+1,a|(b<<16));if(!diagnosticRecord(msg)){closeClient("diagnostic send failed");return;}}
  uint8_t info[5]={'I'};uint32_t heapKiB=min(65535u,(unsigned)ESP.getFreeHeap()/1024u);uint32_t rssi=uint8_t(int8_t(WiFi.RSSI()));stream29::put32(info+1,heapKiB|(rssi<<16));if(!diagnosticRecord(info)){closeClient("diagnostic send failed");return;}
  frames=0;parseUs=renderUs=0;reportAt=now;
 }
}
static void initializeIVAD(void*) {
 while(!initialized.load()) {
  bool i=probe(IVAD),e=probe(EE);
  Serial.printf("IVAD %s | EEPROM %s\n",i?"FOUND":"MISSING",e?"FOUND":"MISSING");
  if(i&&e&&initCRT()){initialized.store(true);Serial.println("IVAD READY; initialization complete");break;}
  Serial.println("IVAD not ready; retrying in 2 seconds");vTaskDelay(pdMS_TO_TICKS(2000));
 }
 vTaskDelete(nullptr);
}
void setup(){
 Serial.begin(921600);delay(500);Serial.println("R44 PWM64 boot");
 loadGeometry();Wire.begin(PIN_SDA,PIN_SCL,10000);Wire.setTimeOut(50);gpio_pullup_en(GPIO_NUM_21);gpio_pullup_en(GPIO_NUM_22);
 // Reserve radio memory before video allocation; association can proceed during IVAD setup.
 encoder.init(cycle,true);parser.init(LINK_KEY);WiFi.persistent(false);joinRadio();
 Display.begin((gpio_num_t)PIN_R,(gpio_num_t)PIN_G,(gpio_num_t)PIN_B,(gpio_num_t)PIN_H,(gpio_num_t)PIN_V);
 videoReady=selectVideoMode();
 if(!videoReady)Serial.println("PWM viewport allocation failed; radio diagnostics remain active");
 if(videoReady){
  if(xTaskCreatePinnedToCore(initializeIVAD,"ivad_init",4096,nullptr,1,nullptr,1)!=pdPASS)Serial.println("IVAD worker allocation FAILED; radio stays active");
 }
 Serial.println("R44 PWM64 | X/x Y/y geometry | S save | D defaults | J reconnect | I status");reportStatus();
}
void loop(){
 while(Serial.available()){char c=Serial.read();if(c=='X'||c=='x'||c=='Y'||c=='y')adjustGeometry(c=='X'||c=='x',(c=='X'||c=='Y')?1:-1);else if(c=='S'||c=='s')saveGeometry();else if(c=='D'||c=='d')restoreGeometry();else if(c=='J'||c=='j')joinRadio();else if(c=='I'||c=='i')reportStatus();}
 serviceRadio();
 if(millis()-statusAt>=3000){statusAt=millis();reportStatus();}
 // Bound each service pass; yield to the Wi-Fi and IVAD tasks.
 if(moreNetwork)yield();else delay(1);
}
