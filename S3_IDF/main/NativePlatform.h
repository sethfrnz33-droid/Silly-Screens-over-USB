#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <atomic>
#include <algorithm>
#include <esp_timer.h>
#include <esp_system.h>
#include <esp_heap_caps.h>
#include <esp_psram.h>
#include <esp_flash.h>
#include <esp_netif.h>
#include <esp_event.h>
#include <esp_wifi.h>
#include <nvs.h>
#include <nvs_flash.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>
#include <lwip/inet.h>
#include <lwip/tcp.h>
#include <unistd.h>
#include <fcntl.h>
#include "tinyusb.h"
#include "tusb.h"
using std::min;
static inline uint32_t millis(){return uint32_t(esp_timer_get_time()/1000);}
static inline uint32_t micros(){return uint32_t(esp_timer_get_time());}
static inline void delay(uint32_t ms){vTaskDelay(pdMS_TO_TICKS(ms)?pdMS_TO_TICKS(ms):1);}
static inline void yield(){taskYIELD();}
struct UartLog {void println(const char*s){puts(s);} template<class...T> void printf(const char*s,T...a){::printf(s,a...);} };
static UartLog Serial0;
static inline uint32_t internalFree(){return heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);}
static inline uint32_t internalMin(){return heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);}
#include "NativeHid55.h"
// Single producer / single consumer ring. The USB reader stops draining the
// TinyUSB FIFO when full, preserving USB endpoint backpressure instead of dropping bytes.
class UsbIngress {
 uint8_t *ring=nullptr; uint32_t cap=0;
 std::atomic<uint32_t> head{0},tail{0};
 std::atomic<uint32_t>* disconnect=nullptr;
 static void task(void *arg){static_cast<UsbIngress*>(arg)->run();}
 void run(){bool prior=false;for(;;){bool online=tud_cdc_n_connected(0);if(prior&&!online)disconnect->fetch_add(1);prior=online;
   if(online){uint32_t h=head.load(std::memory_order_relaxed),t=tail.load(std::memory_order_acquire),room=cap-(h-t);uint32_t n=std::min(room,cap-h%cap);n=std::min(n,uint32_t(tud_cdc_n_available(0)));if(n){uint32_t got=tud_cdc_n_read(0,ring+h%cap,n);head.store(h+got,std::memory_order_release);if(got){taskYIELD();continue;}}}
   else if(tud_cdc_n_available(0)){uint8_t trash[64];tud_cdc_n_read(0,trash,sizeof(trash));}
   vTaskDelay(1);
 }}
 public:
 size_t begin(size_t desired,std::atomic<uint32_t>&epoch){disconnect=&epoch;
  ring=(uint8_t*)heap_caps_malloc(desired,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);if(!ring)return 0;cap=desired;
  tinyusb_config_t cfg={};nativehid55::configure(cfg);esp_err_t e=tinyusb_driver_install(&cfg);if(e!=ESP_OK){Serial0.printf("USB init failed: %s\n",esp_err_to_name(e));free(ring);ring=nullptr;cap=0;return 0;}
  if(xTaskCreate(nativehid55::task,"usb-hid",3072,nullptr,2,nullptr)!=pdPASS){Serial0.println("USB HID task allocation failed");return 0;}
  if(xTaskCreatePinnedToCore(task,"usb-ingress",4096,this,5,nullptr,1)!=pdPASS){Serial0.println("USB ingress task allocation failed");return 0;}return cap;
 }
 explicit operator bool() const{return cap&&tud_cdc_n_connected(0);}
 int available() const {return int(head.load(std::memory_order_acquire)-tail.load(std::memory_order_relaxed));}
 size_t read(uint8_t*p,size_t n){uint32_t t=tail.load(std::memory_order_relaxed),h=head.load(std::memory_order_acquire);n=min(n,size_t(h-t));if(!n)return 0;size_t first=min(n,size_t(cap-t%cap));memcpy(p,ring+t%cap,first);if(n>first)memcpy(p+first,ring,n-first);tail.store(t+n,std::memory_order_release);return n;}
 int read(){uint8_t b;return read(&b,1)?b:-1;}
};
static UsbIngress Serial;
static bool startNativeAP(const char*ssid){
 static esp_netif_t *netif=nullptr;static bool init=false;
 if(!init){ESP_ERROR_CHECK(esp_netif_init());ESP_ERROR_CHECK(esp_event_loop_create_default());netif=esp_netif_create_default_wifi_ap();if(!netif)return false;wifi_init_config_t cfg=WIFI_INIT_CONFIG_DEFAULT();cfg.nvs_enable=0;ESP_ERROR_CHECK(esp_wifi_init(&cfg));ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));init=true;}
 esp_err_t e=esp_netif_dhcps_stop(netif);if(e!=ESP_OK&&e!=ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED)return false;
 esp_netif_ip_info_t ip={};ip.ip.addr=ip.gw.addr=inet_addr("192.168.83.1");ip.netmask.addr=inet_addr("255.255.255.0");if(esp_netif_set_ip_info(netif,&ip)!=ESP_OK)return false;
 wifi_config_t config={};size_t len=strlen(ssid);if(len>sizeof(config.ap.ssid))return false;memcpy(config.ap.ssid,ssid,len);config.ap.ssid_len=len;config.ap.channel=6;config.ap.max_connection=2;config.ap.authmode=WIFI_AUTH_OPEN;config.ap.beacon_interval=100;
 if(esp_wifi_set_mode(WIFI_MODE_AP)!=ESP_OK||esp_wifi_set_config(WIFI_IF_AP,&config)!=ESP_OK||esp_wifi_start()!=ESP_OK)return false;
 esp_wifi_set_ps(WIFI_PS_NONE);return true;
}
static int stations(){wifi_sta_list_t list={};return esp_wifi_ap_get_sta_list(&list)==ESP_OK?list.num:0;}
// The CRT socket has one owner (the bridge loop). All writes remain bounded.
class CrtSocket {
 int sock=-1;
 public:
 int fd()const{return sock;}
 void stop(){if(sock>=0){close(sock);sock=-1;}}
 bool connect(uint32_t ip,uint16_t port,unsigned timeout){stop();sock=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);if(sock<0)return false;
  if(fcntl(sock,F_SETFL,O_NONBLOCK)<0){stop();return false;}sockaddr_in a={};a.sin_family=AF_INET;a.sin_addr.s_addr=ip;a.sin_port=htons(port);
  int rc=::connect(sock,(sockaddr*)&a,sizeof(a));if(rc==0)return true;if(errno!=EINPROGRESS&&errno!=EWOULDBLOCK){stop();return false;}
  fd_set wr;FD_ZERO(&wr);FD_SET(sock,&wr);timeval tv={long(timeout/1000),long(timeout%1000)*1000};int error=0;socklen_t n=sizeof(error);if(select(sock+1,nullptr,&wr,nullptr,&tv)<=0||getsockopt(sock,SOL_SOCKET,SO_ERROR,&error,&n)<0||error){stop();return false;}return true;
 }
 void setNoDelay(bool on){int opt=on;setsockopt(sock,IPPROTO_TCP,TCP_NODELAY,&opt,sizeof(opt));}
};
class SettingsStore {
 nvs_handle_t handle=0;bool ready=false;
 public:
 bool begin(const char*ns,bool readonly){ready=nvs_open(ns,readonly?NVS_READONLY:NVS_READWRITE,&handle)==ESP_OK;return ready;}
 size_t getBytesLength(const char*key){size_t n=0;return ready&&nvs_get_blob(handle,key,nullptr,&n)==ESP_OK?n:0;}
 size_t getBytes(const char*key,void*data,size_t n){return ready&&nvs_get_blob(handle,key,data,&n)==ESP_OK?n:0;}
 size_t putBytes(const char*key,const void*data,size_t n){return ready&&nvs_set_blob(handle,key,data,n)==ESP_OK&&nvs_commit(handle)==ESP_OK?n:0;}
};
