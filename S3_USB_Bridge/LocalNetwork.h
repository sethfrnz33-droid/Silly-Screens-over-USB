#pragma once
#include "LocalNetProtocol.h"
#ifndef BRICK_HOST_TEST
#include <esp_netif.h>
#include <esp_event.h>
#include <esp_wifi.h>
#include <dhcpserver/dhcpserver.h>
#include <lwip/inet.h>
#include <unistd.h>
#endif
namespace apnet {
static std::atomic<uint32_t> flags{0},leases{0},leaseIP{0},dnsQueries{0},httpChecks{0};
static constexpr size_t DIAG_SIZE=25;
static void diagnostics(uint8_t*p){const char tags[]={'n','l','i','q','h'};const uint32_t values[]={flags.load(),leases.load(),leaseIP.load(),dnsQueries.load(),httpChecks.load()};for(unsigned i=0;i<5;++i){p[i*5]=tags[i];handheld::write32(p+i*5+1,values[i]);}}
#ifndef BRICK_HOST_TEST
// IDF 4.4.7: DHCP option 6 and router option are byte-sized enable flags.
static bool configureDHCP(){
 esp_netif_t*netif=esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");if(!netif){Serial0.println("R47 DHCP: AP interface missing");return false;}
 esp_err_t stop=esp_netif_dhcps_stop(netif);if(stop!=ESP_OK&&stop!=ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED){Serial0.printf("R47 DHCP stop failed %x\n",(unsigned)stop);return false;}
 uint8_t yes=1;esp_netif_dns_info_t dns={};dns.ip.type=ESP_IPADDR_TYPE_V4;dns.ip.u_addr.ip4.addr=inet_addr("192.168.83.1");
 esp_err_t d=esp_netif_set_dns_info(netif,ESP_NETIF_DNS_MAIN,&dns);
 esp_err_t o=esp_netif_dhcps_option(netif,ESP_NETIF_OP_SET,ESP_NETIF_DOMAIN_NAME_SERVER,&yes,sizeof(yes));
 esp_err_t g=esp_netif_dhcps_option(netif,ESP_NETIF_OP_SET,ESP_NETIF_ROUTER_SOLICITATION_ADDRESS,&yes,sizeof(yes));
 dhcps_lease_t range={};range.enable=true;range.start_ip.addr=inet_addr("192.168.83.100");range.end_ip.addr=inet_addr("192.168.83.120");
 esp_err_t pool=esp_netif_dhcps_option(netif,ESP_NETIF_OP_SET,ESP_NETIF_REQUESTED_IP_ADDRESS,&range,sizeof(range));
 esp_err_t s=esp_netif_dhcps_start(netif);uint8_t offered=0,router=0;esp_netif_dns_info_t actual={};esp_netif_ip_info_t ip={};
 dhcps_lease_t actualRange={};esp_netif_dhcp_status_t status=ESP_NETIF_DHCP_INIT;
 bool verified=s==ESP_OK&&esp_netif_dhcps_get_status(netif,&status)==ESP_OK&&status==ESP_NETIF_DHCP_STARTED&&esp_netif_dhcps_option(netif,ESP_NETIF_OP_GET,ESP_NETIF_REQUESTED_IP_ADDRESS,&actualRange,sizeof(actualRange))==ESP_OK&&actualRange.enable&&actualRange.start_ip.addr==range.start_ip.addr&&actualRange.end_ip.addr==range.end_ip.addr&&esp_netif_dhcps_option(netif,ESP_NETIF_OP_GET,ESP_NETIF_DOMAIN_NAME_SERVER,&offered,1)==ESP_OK&&esp_netif_dhcps_option(netif,ESP_NETIF_OP_GET,ESP_NETIF_ROUTER_SOLICITATION_ADDRESS,&router,1)==ESP_OK&&esp_netif_get_dns_info(netif,ESP_NETIF_DNS_MAIN,&actual)==ESP_OK&&esp_netif_get_ip_info(netif,&ip)==ESP_OK&&offered&&router&&actual.ip.u_addr.ip4.addr==dns.ip.u_addr.ip4.addr&&ip.gw.addr==dns.ip.u_addr.ip4.addr&&ip.ip.addr==dns.ip.u_addr.ip4.addr&&ip.netmask.addr==inet_addr("255.255.255.0");
 bool ok=d==ESP_OK&&o==ESP_OK&&g==ESP_OK&&pool==ESP_OK&&verified;if(ok)flags.fetch_or(1);else flags.fetch_and(~1u);
 Serial0.printf("R47 DHCP %s | DNS 192.168.83.1 | gateway 192.168.83.1 | mask /24 | pool .100-.120 | set=%x/%x/%x/%x start=%x\n",ok?"verified":"FAILED",(unsigned)d,(unsigned)o,(unsigned)g,(unsigned)pool,(unsigned)s);return ok;
}
static void ipEvent(void*,esp_event_base_t,int32_t,void*data){if(!data)return;auto*e=(ip_event_ap_staipassigned_t*)data;uint32_t ip=ntohl(e->ip.addr);leaseIP.store(ip);leases.fetch_add(1);Serial0.printf("R47 DHCP lease %u.%u.%u.%u\n",unsigned(ip>>24),unsigned(ip>>16&255),unsigned(ip>>8&255),unsigned(ip&255));}
static void wifiEvent(void*,esp_event_base_t,int32_t id,void*){Serial0.printf("R47 Wi-Fi station %s\n",id==WIFI_EVENT_AP_STACONNECTED?"associated":"disassociated");}
static int bindLocal(int type,uint16_t port){int fd=socket(AF_INET,type,0);if(fd<0)return -1;int yes=1;setsockopt(fd,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof(yes));sockaddr_in a={};a.sin_family=AF_INET;a.sin_addr.s_addr=inet_addr("192.168.83.1");a.sin_port=htons(port);if(bind(fd,(sockaddr*)&a,sizeof(a))<0||(type==SOCK_STREAM&&listen(fd,2)<0)){int e=errno;close(fd);errno=e;return -1;}return fd;}
static void services(void*){
 int udp=-1,tcp=-1,client=-1;uint32_t retry=0,accepted=0;size_t used=0,sent=0,responseLen=0;static char req[1024],response[512];static uint8_t packet[512];
 for(;;){uint32_t now=millis();if((udp<0||tcp<0)&&int32_t(now-retry)>=0){retry=now+1000;if(udp<0){udp=bindLocal(SOCK_DGRAM,53);if(udp>=0){flags.fetch_or(2);Serial0.println("R47 local DNS listening :53");}else Serial0.printf("R47 DNS bind errno %d\n",errno);}if(tcp<0){tcp=bindLocal(SOCK_STREAM,80);if(tcp>=0){flags.fetch_or(4);Serial0.println("R47 local HTTP connectivity check listening :80");}else Serial0.printf("R47 HTTP bind errno %d\n",errno);}}
  if(udp>=0){sockaddr_in peer={};socklen_t sz=sizeof(peer);int n=recvfrom(udp,packet,sizeof(packet),MSG_DONTWAIT,(sockaddr*)&peer,&sz);if(n>0){size_t out=localnet::dnsReply(packet,size_t(n),sizeof(packet));if(out&&sendto(udp,packet,out,MSG_DONTWAIT,(sockaddr*)&peer,sz)==int(out))dnsQueries.fetch_add(1);}}
  if(tcp>=0&&client<0){fd_set rd;FD_ZERO(&rd);FD_SET(tcp,&rd);timeval tv={0,0};if(select(tcp+1,&rd,nullptr,nullptr,&tv)>0){client=accept(tcp,nullptr,nullptr);if(client>=0){used=sent=responseLen=0;accepted=now;}}}
  if(client>=0){bool done=now-accepted>=2500;if(!done&&!responseLen){int n=recv(client,req+used,sizeof(req)-1-used,MSG_DONTWAIT);if(n>0){used+=n;req[used]=0;if(strstr(req,"\r\n\r\n")){bool probe=localnet::probeRequest(req);const char* body=probe?"<html><body>This is test.html page</body></html>":"BrickCRT local network; no internet access.";int k=snprintf(response,sizeof(response),"HTTP/1.0 %s\r\nContent-Type: text/html\r\n%sConnection: close\r\nContent-Length: %u\r\n\r\n%s",probe?"200 OK":"404 Not Found",probe?"X-Organization: Nintendo\r\n":"",unsigned(strlen(body)),body);if(k>0&&size_t(k)<sizeof(response)){responseLen=k;if(probe){httpChecks.fetch_add(1);Serial0.println("R47 3DS local connection probe received");}}else done=true;}else if(used==sizeof(req)-1)done=true;}else if(n==0||(n<0&&errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR))done=true;}
   if(!done&&responseLen){int n=send(client,response+sent,responseLen-sent,MSG_DONTWAIT);if(n>0){sent+=n;if(sent==responseLen)done=true;}else if(n==0||(n<0&&errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR))done=true;}
   if(done){close(client);client=-1;}
  }vTaskDelay(pdMS_TO_TICKS(10)>0?pdMS_TO_TICKS(10):1);
 }
}
static void start(){static bool events=false,task=false;if(!events){esp_err_t a=esp_event_handler_register(IP_EVENT,IP_EVENT_AP_STAIPASSIGNED,ipEvent,nullptr);esp_err_t b=esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_AP_STACONNECTED,wifiEvent,nullptr);esp_err_t c=esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_AP_STADISCONNECTED,wifiEvent,nullptr);events=true;Serial0.printf("R47 network event registration %x/%x/%x\n",(unsigned)a,(unsigned)b,(unsigned)c);}configureDHCP();if(!task){task=xTaskCreate(services,"local-network",4096,nullptr,1,nullptr)==pdPASS;if(!task)Serial0.println("R47 network service task allocation failed");}}
#else
static void start(){flags.store(7);}
#endif
}
