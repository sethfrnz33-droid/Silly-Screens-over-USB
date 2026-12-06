#define BRICK_HOST_TEST 1
#include "../S3_USB_Bridge/S3_USB_Bridge.ino"
#include "../CRT_Receiver_PWM64/StreamProtocol.h"
#include <cassert>
using namespace stream29;
static unsigned calls=0;static bool blockWrites=false;static uint32_t blockUntil=0;
int send(int,const void*p,size_t n,int){if(blockWrites||millis()<blockUntil||(++calls%7)==0){errno=EAGAIN;return -1;}return crt.write((const uint8_t*)p,n);}
static int forcedRecv=0;static bool eofRecv=false;
int recv(int fd,void*p,size_t n,int){if(eofRecv)return 0;if(forcedRecv){errno=forcedRecv;return -1;}if(fd<0){errno=ENOTCONN;return -1;}int k=crt.read((uint8_t*)p,n);if(k<0)errno=EAGAIN;return k;}
static std::vector<uint32_t> records(char kind,size_t start=8){std::vector<uint32_t> out;assert((Serial.output.size()-start)%5==0);for(size_t i=start;i<Serial.output.size();i+=5)if(Serial.output[i]==kind)out.push_back(get32(Serial.output.data()+i+1));return out;}
static void beginStream(const std::vector<uint8_t>& input){Serial.input=input;Serial.pos=0;Serial.output.clear();crt.tx.clear();crt.parsed=0;crt.frames=0;crt.rx={'B','C','4','2',0,1,128,1};crt.pos=0;assert(openCRT());}
int main(){setup();assert(rxCapacity==RX_FULL);Parser p;p.init(LINK_KEY);std::vector<uint8_t> raw(RAW,0x63),wire;for(uint32_t id=1;id<=2;++id){uint8_t h[16];memcpy(h,"BC29",4);put32(h+4,LINK_KEY);put32(h+8,id);put32(h+12,RAW);wire.insert(wire.end(),h,h+16);for(size_t i=0;i<RAW;i+=BLOCK){wire.push_back(BLOCK&255);wire.push_back(BLOCK>>8);wire.insert(wire.end(),raw.begin()+i,raw.begin()+i+BLOCK);}uint8_t c[4];put32(c,~p.update(~0u,raw.data(),RAW));wire.insert(wire.end(),c,c+4);}
 Serial.input=wire;crt.rx={'B','C','4','2',0,1,192,0};apReady=true;assert(openCRT());stream();assert(crt.tx==wire);assert((records('A')==std::vector<uint32_t>{1,2}));assert(records('U').empty());assert(records('E').size()==1);assert(!crt.connected());
 crt.online=true;blockWrites=true;uint32_t start=millis();assert(!writeTCP(wire.data(),10));assert(millis()-start==5000);blockWrites=false;Serial.active=false;assert(!writeTCP(wire.data(),10));Serial.active=true;WiFi.stations=0;assert(!openCRT()&&strcmp(openError,"NOSTA!!!")==0);WiFi.stations=1;crt.allowConnect=false;assert(!openCRT()&&strcmp(openError,"NOTCP!!!")==0);crt.allowConnect=true;
 for(const char* code:{"VIDFAIL!","IVADWAIT"}){crt.rx.assign(code,code+8);crt.pos=0;assert(!openCRT()&&strcmp(openError,code)==0);}
 // Late association, beyond R30's old five-second handshake deadline.
 WiFi.stationReadyAt=millis()+12000;crt.rx={'B','C','4','2',0,1,192,0};crt.pos=0;uint32_t before=millis();assert(openCRT());assert(millis()-before>=12000);WiFi.stationReadyAt=0;crt.stop();
 // Exercise actual S3 flash load, GET command and a SET interleaved with two frames.
 crt.rx={'B','C','4','2',0,1,128,1};crt.pos=0;assert(openCRT());crt.stop();
 Preferences::flash.clear();Preferences::writes=0;loadSettings();assert(!hasSettings);
 recovery.opened();Serial.input={'B','R','4','3','G','E','T','!'};Serial.pos=0;Serial.output.clear();loop();
 display32::Settings cfg;assert(Serial.output.size()==32&&display32::decode(Serial.output.data(),"BN32",cfg));
 cfg.zoom=155;cfg.x=-24;cfg.y=13;cfg.gamma=150;cfg.fps=120;cfg.cursor=256|(2<<4)|(4<<1)|1|(1<<9)|(4<<11)|(3<<15);
 uint8_t setting[display32::SIZE];display32::encode(setting,"BC32",cfg);
 // Payload contains the config magic; it must NOT be intercepted.
 auto mixed=wire;const size_t half=wire.size()/2; mixed.insert(mixed.begin()+half,setting,setting+sizeof(setting));
 Serial.input=mixed;Serial.pos=0;Serial.output.clear();crt.tx.clear();crt.parsed=0;crt.frames=0;crt.rx={'B','C','4','2',0,1,192,0};crt.pos=0;assert(openCRT());stream();assert(crt.tx==wire&&Preferences::writes==1&&hasSettings&&display32::equal(saved,cfg));
 assert(records('S').size()==1);bool saw=false;for(size_t i=8;i+5<=Serial.output.size();i+=5)if(!memcmp(Serial.output.data()+i,"SOK32",5))saw=true;assert(saw);assert((records('A')==std::vector<uint32_t>{1,2}));
 // Reboot RAM state and verify the bytes stored by the actual bridge reload.
 saved=display32::Settings();hasSettings=false;loadSettings();assert(hasSettings&&display32::equal(saved,cfg));
 recovery.opened();Serial.input={'B','R','4','3','G','E','T','!'};Serial.pos=0;Serial.output.clear();loop();assert(Serial.output.size()==32);display32::Settings read;assert(display32::decode(Serial.output.data(),"BS32",read)&&display32::equal(read,cfg));
 assert(saveSettings(setting)&&Preferences::writes==1); // unchanged save avoids a flash write
 setting[7]^=1;assert(saveSettings(setting)&&Preferences::writes==1&&!memcmp(Serial.output.data()+Serial.output.size()-4,"ER32",4));setting[7]^=1;
 Preferences::fail=true;cfg.x=100;display32::encode(setting,"BC32",cfg);assert(saveSettings(setting)&&Preferences::writes==1&&saved.x==-24&&!memcmp(Serial.output.data()+Serial.output.size()-4,"ER32",4));Preferences::fail=false;
 // Test every split position of a settings message and payload magic preservation.
 auto embedded=wire;memcpy(embedded.data()+18,"BC32",4); // deliberately modify raw bytes; mux must preserve them, CRC is receiver's job
 for(size_t split=0;split<=sizeof(setting);++split){display32::Mux m;std::vector<uint8_t> forwarded;unsigned configs=0;auto f=[&](const uint8_t*p,size_t n){forwarded.insert(forwarded.end(),p,p+n);return true;};auto c=[&](const uint8_t*p){++configs;return !memcmp(p,setting,sizeof(setting));};assert(m.feed(embedded.data(),half,f,c));assert(m.feed(setting,split,f,c));assert(m.feed(setting+split,sizeof(setting)-split,f,c));assert(m.feed(embedded.data()+half,embedded.size()-half,f,c));assert(configs==1&&forwarded==embedded);}
 // Largest legal uncompressed frames, fragmented and paced by USB credits.
 std::vector<uint8_t> large,highRaw(mode33::modes[4].raw(),0x9a);
 for(uint32_t id=1;id<=3;++id){uint8_t h[16];memcpy(h,"BC29",4);put32(h+4,LINK_KEY);put32(h+8,id);put32(h+12,highRaw.size());large.insert(large.end(),h,h+16);size_t block=mode33::modes[4].block();for(size_t i=0;i<highRaw.size();i+=block){large.push_back(block&255);large.push_back(block>>8);large.insert(large.end(),highRaw.begin()+i,highRaw.begin()+i+block);}uint8_t c[4];put32(c,~p.update(~0u,highRaw.data(),highRaw.size()));large.insert(large.end(),c,c+4);}
 beginStream(large);blockUntil=millis()+1500;stream();assert(crt.tx==large);assert((records('A')==std::vector<uint32_t>{1,2,3}));assert(records('U').empty());assert(stalls>=1500);
 // Verify actual S3 forwarding of a full frame followed by unchanged-block delta.
 auto deltaWire=wire;deltaWire.resize(wire.size()/2);uint8_t dh[16];memcpy(dh,"BC29",4);put32(dh+4,LINK_KEY);put32(dh+8,2);put32(dh+12,RAW);deltaWire.insert(deltaWire.end(),dh,dh+16);
 for(size_t i=0;i<RAW/BLOCK;++i){deltaWire.push_back(0);deltaWire.push_back(0x40);}uint8_t dc[4];put32(dc,~p.update(~0u,raw.data(),RAW));deltaWire.insert(deltaWire.end(),dc,dc+4);
 beginStream(deltaWire);stream();assert(crt.tx==deltaWire&&(records('A')==std::vector<uint32_t>{1,2}));puts("PASS actual bridge forwarding of unchanged-block delta");
 // No success credit for a completely stalled chunk. Then reconnect and deliver.
 beginStream(large);blockWrites=true;stream();blockWrites=false;assert(records('U').empty()&&records('A').empty());assert(!memcmp(Serial.output.data()+Serial.output.size()-5,"ETCPW",5));
 beginStream(large);stream();assert(crt.tx==large&&(records('A')==std::vector<uint32_t>{1,2,3}));
 // A lost CRT ACK is not converted into a successful display ACK by the S3.
 beginStream(large);crt.dropAck=true;stream();crt.dropAck=false;assert(crt.tx==large&&records('A').empty()&&records('U').empty());assert(!memcmp(Serial.output.data()+Serial.output.size()-5,"EIDLE",5));
 // A malformed USB envelope cannot be forwarded to the CRT.
 beginStream({1,0x80,0,0});stream();assert(crt.tx.empty()&&records('U').empty());assert(!memcmp(Serial.output.data()+Serial.output.size()-5,"EFRAM",5));
 // A partial ACK must remain buffered until its remaining bytes arrive.
 crt.online=true;crt.rx={'A',7};crt.pos=0;Serial.output.clear();reverseUsed=0;assert(pumpACK()&&Serial.output.empty()&&reverseUsed==2);crt.rx.insert(crt.rx.end(),{0,0,0});assert(pumpACK()&&Serial.output.size()==5&&get32(Serial.output.data()+1)==7);
 // Diagnostic records are never counted as display ACKs, even fragmented.
 crt.rx={'R',20,0,10,0,'I',24,0,196,0,'A',8,0,0,0};crt.pos=0;Serial.output.clear();reverseUsed=0;unsigned countBefore=ackCount;assert(pumpACK());assert(Serial.output==crt.rx&&ackCount==countBefore+1);
 crt.rx={'E','C','F','M','T'};crt.pos=0;Serial.output.clear();assert(!pumpACK()&&!strcmp(fault,"CFMT")&&Serial.output.empty());
 puts("PASS fragmented receiver timing/health records, genuine ACK counting and remote fault propagation");
 // A full CDC transmit FIFO must never enter the core's blocking write().
 Serial.txBlocked=true;unsigned oldWrites=Serial.writeCalls;uint32_t txStart=millis();uint8_t msg[5]={0};assert(!writeCDC(msg,5));assert(Serial.writeCalls==oldWrites&&millis()-txStart==2000);Serial.txBlocked=false;assert(writeCDC(msg,5));
 // A closed/reopened CDC session must not forward or emit old bytes.
 crt.online=true;Serial.active=false;assert(!healthy());assert(!writeCDC(msg,5));Serial.active=true;assert(healthy());
 // Low-heap fallback limits the advertised source mode, not the CRT scanout.
 rxCapacity=RX_LEGACY;crt.rx={'B','C','4','2',0,1,128,1};crt.pos=0;Serial.output.clear();assert(openCRT());assert(Serial.output[6]==192&&Serial.output[7]==0);crt.stop();rxCapacity=RX_FULL;
 // Verify USB-only path with the real benchmark receiver, and overflow detection.
 Serial.output.clear();Serial.input.resize(16*32768);Serial.pos=0;
 for(size_t j=0;j<Serial.input.size();++j)Serial.input[j]=uint8_t((j%32768+(j/32768)*17u)*29u+7u);
 benchmarkUSB();assert(Serial.output.size()==8+16*5&&!memcmp(Serial.output.data(),"USB43OK!",8));
 for(unsigned i=0;i<16;++i){auto p=Serial.output.data()+8+i*5;assert(p[0]=='B'&&get32(p+1)==i+1);}
 Serial.input[5]^=1;Serial.pos=0;Serial.output.clear();benchmarkUSB();assert(Serial.output.size()==13&&!memcmp(Serial.output.data()+8,"EDATA",5));
 crt.online=true;onCDC(nullptr,nullptr,ARDUINO_USB_CDC_RX_OVERFLOW_EVENT,nullptr);assert(!healthy()&&!strcmp(fault,"OVER"));overflow.store(false);
 puts("PASS USB-only 512 KiB integrity test, invalid test byte rejection, CDC overflow abort");
 puts("PASS full USB TX FIFO bounded without entering write; CDC disconnect stops active session");
 puts("PASS continuous buffered USB ingress, 3 maximum-sized frames with 1.5 s Wi-Fi stall, no USB credits, fatal stall and reconnect, malformed frame, fragmented ACK");
 puts("PASS S3 settings GET/SET, flash reload, failed write, CRC rejection, duplicate save, all 33 config splits, payload magic and byte-identical frame forwarding");
 puts("PASS actual bridge: fragmented handshake/USB/TCP/ACK, two queued frames, backpressure timeout, CDC disconnect and delayed association");
 // Legacy R41 and R42 receiver handshakes have byte-identical frame protocol.
 crt.rx={'B','C','4','1',0,1,192,0};crt.pos=0;Serial.output.clear();assert(openCRT());assert(Serial.output[3]=='1');crt.stop();
 crt.rx={'B','C','4','4',0,1,192,0};crt.pos=0;Serial.output.clear();assert(openCRT());assert(Serial.output[3]=='4');crt.stop();
 puts("PASS R41, R42 and R44 CRT compatibility, real negotiated version preserved");
 // Explicit clean stop is consumed by bridge, never forwarded or armed for reboot.
 auto clean=deltaWire;clean.insert(clean.end(),{'B','C','4','3'});
 beginStream(clean);stream();assert(crt.tx==deltaWire&&!recovery.pending);
 assert(!memcmp(Serial.output.data()+Serial.output.size()-5,"SSTOP",5));
 puts("PASS graceful stop at frame boundary, no recovery reboot, no bytes sent to CRT");
 // DTR transition invalidates an in-progress stream even if Serial is high again.
 activeEpoch=disconnectEpoch.load();sessionActive=true;assert(usbOnline());
 onCDC(nullptr,nullptr,ARDUINO_USB_CDC_DISCONNECTED_EVENT,nullptr);assert(!usbOnline());sessionActive=false;assert(usbOnline());
 RecoveryState r;assert(!r.due(100000));r.failed(0xfffffff0u);r.failed(10);assert(!r.due(100));assert(r.due(20000));r.opened();assert(!r.due(90000));
 assert(!RecoveryState::loopStalled(100,0xfffffff0u));assert(RecoveryState::loopStalled(20000,0xfffffff0u));
 // Distinguish a real FIN, RST and ordinary nonblocking backpressure.
 crt.online=true;crt.rx.clear();crt.pos=0;reverseUsed=0;WiFi.stations=1;
 forcedRecv=EAGAIN;assert(pumpACK());forcedRecv=ECONNRESET;assert(!pumpACK()&&!strcmp(fault,"RST!")&&socketError==ECONNRESET);forcedRecv=0;
 eofRecv=true;assert(!pumpACK()&&!strcmp(fault,"FIN!"));WiFi.stations=0;assert(!pumpACK()&&!strcmp(fault,"WIFI"));eofRecv=false;WiFi.stations=1;
 puts("PASS direct socket receive: EAGAIN is not disconnect; distinguish EOF, reset, association loss");
 puts("PASS disconnect epoch, recovery deadline, successful reconnect cancellation, rollover-safe watchdog");
 // 3DS-only mode must not require a CRT TCP connection, and upload ACKs are not CRT ACKs.
 std::vector<uint8_t> jpeg(12+2048,0x77);memcpy(jpeg.data(),"BD45",4);put32(jpeg.data()+4,55);put32(jpeg.data()+8,2048);
 std::vector<uint8_t> dsSession={'B','R','4','5','O','N','L','Y'};dsSession.insert(dsSession.end(),jpeg.begin(),jpeg.end());dsSession.insert(dsSession.end(),{'B','C','4','3'});
 crt.stop();crt.tx.clear();Serial.input=dsSession;Serial.pos=0;Serial.output.clear();observedEpoch=disconnectEpoch.load();recovery.opened();loop();assert(crt.tx.empty());assert(!memcmp(Serial.output.data(),"DS45OK!!",8));assert((records('J')==std::vector<uint32_t>{55})&&records('A').empty());assert(!memcmp(Serial.output.data()+Serial.output.size()-5,"SSTOP",5));
 // Combined transport must send JPEG only to its local sink and never to the CRT socket.
 std::vector<uint8_t> both={'B','R','4','5','B','O','T','H'};both.insert(both.end(),wire.begin(),wire.end());both.insert(both.end(),jpeg.begin(),jpeg.end());both.insert(both.end(),{'B','C','4','3'});
 Serial.input=both;Serial.pos=0;Serial.output.clear();crt.tx.clear();crt.parsed=0;crt.frames=0;crt.rx={'B','C','4','4',0,1,192,0};crt.pos=0;loop();assert(crt.tx==wire);assert((records('A')==std::vector<uint32_t>{1,2})&&(records('J')==std::vector<uint32_t>{55}));assert(!memcmp(Serial.output.data()+Serial.output.size()-5,"SSTOP",5));
 // On a blocked CRT socket, JPEG upload still completes without waiting for CRT.
 Serial.input=both;Serial.pos=0;Serial.output.clear();crt.tx.clear();crt.parsed=0;crt.frames=0;crt.rx={'B','C','4','4',0,1,192,0};crt.pos=0;blockUntil=millis()+1500;loop();
 size_t jAt=0,aAt=0;for(size_t off=8;off+5<=Serial.output.size();off+=5){if(Serial.output[off]=='J'&&!jAt)jAt=off;if(Serial.output[off]=='A'&&!aAt)aAt=off;}
 assert(jAt&&aAt&&jAt<aAt&&crt.tx==wire);assert(forwardQueue.peak>0);puts("PASS PSRAM queued CRT backpressure: JPEG USB ACK precedes CRT ACK; CRT bytes remain exact");
 puts("PASS actual bridge 3DS-only and combined session dispatch with independent upload/display ACKs and graceful stop (radio mocked)");
 // 3DS-only idle is valid: no video for seven seconds after OPEN, then an actual JPEG and STOP.
 dsOnly=dsEnabled=true;ds::connected.store(true);ds::credit.store(1);Serial.input=jpeg;Serial.input.insert(Serial.input.end(),{'B','C','4','3'});Serial.pos=0;Serial.output.clear();Serial.inputReadyAt=millis()+7000;uint32_t idleStart=millis();stream();Serial.inputReadyAt=0;
 assert(millis()-idleStart>=7000&&!memcmp(Serial.output.data()+Serial.output.size()-5,"SSTOP",5));
 bool gotD=false,gotK=false,gotJ=false;for(size_t i=0;i+5<=Serial.output.size();i+=5){if(Serial.output[i]=='D'&&get32(Serial.output.data()+i+1)==1)gotD=true;if(Serial.output[i]=='K'&&get32(Serial.output.data()+i+1)==1)gotK=true;if(Serial.output[i]=='J'&&get32(Serial.output.data()+i+1)==55)gotJ=true;}assert(gotD&&gotK&&gotJ);ds::connected.store(false);dsEnabled=dsOnly=false;
 puts("PASS 3DS idle over 7 seconds, immediate connection/credit, first JPEG and clean stop");
 dsOnly=dsEnabled=true;Serial.input={'B','D','4','5',1};Serial.pos=0;Serial.output.clear();stream();assert(!memcmp(Serial.output.data()+Serial.output.size()-5,"EPART",5));dsOnly=dsEnabled=false;puts("PASS partial 3DS USB envelope still has bounded timeout");
}
