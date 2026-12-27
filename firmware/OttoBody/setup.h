#pragma once
#include "profile.h"
#include "portal.h"
#include "radio.h"
#include <esp_netif.h>
#include <lwip/sockets.h>
#include <esp_wifi.h>
#include <WiFi.h>
#include <atomic>
#include <esp_http_server.h>
namespace onboarding {
std::atomic<bool> remembered{false},pendingSave{false},erasing{false},apRunning{false},searching{false};
std::atomic<unsigned> storageError{0},portalCount{0};
std::atomic<bool> saveOk{false};
profile::Wifi draft{};
SemaphoreHandle_t configLock=nullptr;
void cancel(){
    if(xSemaphoreTake(configLock,pdMS_TO_TICKS(150))!=pdTRUE)return;
    pendingSave=false;saveOk=false;profile::wipe(&draft,sizeof draft);
    xSemaphoreGive(configLock);
}
void commit(bool joined,bool safe){
    if(!(erasing||(pendingSave&&saveOk&&joined))||!safe)return;
    if(xSemaphoreTake(configLock,0)!=pdTRUE)return;
    if(erasing){
        storageError=profile::forget()?0:2;
        if(!storageError)remembered=false;
        erasing=false;pendingSave=false;saveOk=false;
    }else if(pendingSave&&saveOk&&joined){
        // Verify the actually associated SSID before storing the draft.
        wifi_ap_record_t ap{};
        bool valid=esp_wifi_sta_get_ap_info(&ap)==ESP_OK&&!strcmp(draft.ssid,(char*)ap.ssid);
        storageError=(valid&&profile::save(draft))?0:1;
        if(!storageError)remembered=true;
        saveOk=false;pendingSave=false;
    }
    profile::wipe(&draft,sizeof draft);
    xSemaphoreGive(configLock);
}
bool connect(const char* n,const char* key,bool remember){
    if(!configLock||xSemaphoreTake(configLock,pdMS_TO_TICKS(200))!=pdTRUE)return false;
    saveOk=false;pendingSave=false;storageError=0;profile::wipe(&draft,sizeof draft);
    if(remember){
        strlcpy(draft.ssid,n,sizeof draft.ssid);strlcpy(draft.key,key,sizeof draft.key);
        pendingSave=true;
    }
    xSemaphoreGive(configLock);
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
    esp_wifi_set_bandwidth(WIFI_IF_STA,WIFI_BW_HT20);
    WiFi.setAutoReconnect(true);
    WiFi.begin(n,key);
    return true;
}
// Keep the DNS socket on the setup interface. No forwarding to home DNS,
// no HTTP proxy, no credentials on the OS test origin, no TLS interception.
void dnsService(void*){
    int fd=-1;uint8_t pkt[512];
    for(;;){
        if(!apRunning){
            if(fd>=0){close(fd);fd=-1;}
            delay(160);continue;
        }
        if(fd<0){
            sockaddr_in bindAddr{};bindAddr.sin_family=AF_INET;bindAddr.sin_port=htons(53);
            bindAddr.sin_addr.s_addr=inet_addr("192.168.57.1");
            fd=socket(AF_INET,SOCK_DGRAM,0);
            if(fd<0||bind(fd,(sockaddr*)&bindAddr,sizeof bindAddr)<0){
                if(fd>=0)close(fd);
                fd=-1;delay(500);continue;
            }
            timeval wait{0,180000};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&wait,sizeof wait);
        }
        sockaddr_in from{};socklen_t len=sizeof from;
        int n=recvfrom(fd,pkt,sizeof pkt,0,(sockaddr*)&from,&len);
        if(n<=0||!apRunning||(ntohl(from.sin_addr.s_addr)&0xffffff00u)!=0xc0a83900u)continue;
        auto bytes=portal::answer(pkt,n,sizeof pkt);
        if(bytes)sendto(fd,pkt,bytes,0,(sockaddr*)&from,len);
        delay(1);
    }
}
esp_err_t redirect(httpd_req_t* r){
    ++portalCount;
    httpd_resp_set_status(r,"302 Found");
    httpd_resp_set_hdr(r,"Location","http://192.168.57.1/");
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    httpd_resp_set_type(r,"text/html; charset=utf-8");
    return httpd_resp_sendstr(r,"<a href='http://192.168.57.1/'>Open Otto Studio</a>");
}
// The authenticated page asks for visible, personal Wi-Fi networks only.
// Do not return identifiers of access points. Deduplicate names and discard the scan.
bool compatible(wifi_auth_mode_t a){
    return a==WIFI_AUTH_WPA2_PSK||a==WIFI_AUTH_WPA_WPA2_PSK||a==WIFI_AUTH_WPA3_PSK||a==WIFI_AUTH_WPA2_WPA3_PSK;
}
String visible(int count){
    String out="{\"items\":[";String names[18];int total=0;
    for(int i=0;i<count&&i<200&&total<18;++i){
        if(!compatible(WiFi.encryptionType(i)))continue;
        String ssid=WiFi.SSID(i);
        if(!ssid.length()||ssid.length()>32||ssid.indexOf('\n')>=0||ssid.indexOf('\r')>=0)continue;
        bool seen=false;for(int j=0;j<total;j++)if(names[j]==ssid)seen=true;
        if(seen)continue;
        if(total)out+=',';
        names[total++]=ssid;
        out+="[\"";
        for(unsigned j=0;j<ssid.length();j++){
            uint8_t c=ssid[j];
            if(c<32){char esc[8];snprintf(esc,sizeof esc,"\\u%04x",c);out+=esc;}
            else{if(c=='"'||c=='\\')out+='\\';out+=char(c);}
        }
        out+="\",";out+=String(WiFi.RSSI(i));out+=']';
    }
    out+="]}";WiFi.scanDelete();searching=false;return out;
}
}
