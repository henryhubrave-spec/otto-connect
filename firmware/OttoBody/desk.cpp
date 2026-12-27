// Self-contained control plane. No upstream server, third-party JS, recordings or camera routes.
#include <Arduino.h>
#include <WiFi.h>
#include <esp_http_server.h>
#include <esp_random.h>
#include <esp_wifi.h>
#include <lwip/sockets.h>
#include <lwip/netif.h>
#include <lwip/etharp.h>
#include <lwip/tcpip.h>
#include "station_mode.h"
#include <atomic>
#include "sound.h"
#include "link.h"
#include "local_link.h"
#include "local_assets.h"
#include "setup.h"
#include <lwip/tcp.h>
#include <new>
#include "channel10.h"
using namespace onboarding;

extern "C" esp_err_t __real_esp_wifi_init(const wifi_init_config_t*);
extern "C" esp_err_t __wrap_esp_wifi_init(const wifi_init_config_t* cfg){
    auto v=*cfg;v.nvs_enable=0;return __real_esp_wifi_init(&v);
}
namespace {
const IPAddress apIP(192,168,57,1);
char name[12]{},pass[12]{},pin[8]{};
std::atomic<unsigned> driverMode{0},apStarts{0};
std::atomic<unsigned> started{0},lan{0},joinAt{0},lastPCM{0},audioAt{0},packets{0};
std::atomic<int> owner{-1};
std::atomic<unsigned> mode{0},channel{0},resolved{0},visits{0},paired{0},subnet{0},starts{0},stops{0};
std::atomic<int> signalDb{0};
std::atomic<bool> trialRequest{false},restoreRequest{false},lanSession{false};
// Inspect only our own station and the DHCP gateway in lwIP's TCP/IP thread.
// No host discovery, no alternate destinations, no network names in the report.
struct StatusCheck{unsigned address;bool refresh,announce;};
void checkRouter(void *arg){
    auto c=*static_cast<StatusCheck*>(arg);
    struct netif *it;
    NETIF_FOREACH(it){
        if(!netif_is_up(it)||netif_ip4_addr(it)->addr!=c.address)continue;
        if(c.announce)etharp_gratuitous(it);
        subnet=__builtin_popcount(netif_ip4_netmask(it)->addr);
        const auto *gw=netif_ip4_gw(it);
        if(ip4_addr_isany(gw)||!ip4_addr_netcmp(gw,netif_ip4_addr(it),netif_ip4_netmask(it)))break;
        struct eth_addr *eth=nullptr;const ip4_addr_t *ip=nullptr;
        resolved=etharp_find_addr(it,gw,&eth,&ip)>=0;
        if(c.refresh&&!resolved)etharp_request(it,gw);
        return;
    }
    resolved=0;
}
struct Session{char token[33]{};uint32_t seen=0;};
Session sessions[2];
unsigned bad=0;uint32_t failedAt=0;
httpd_handle_t server=nullptr;

bool isAP(httpd_req_t *r);
#include "browser10.h"
bool isAP(httpd_req_t *r){
    sockaddr_storage addr{};socklen_t len=sizeof(addr);
    if(getsockname(httpd_req_to_sockfd(r),(sockaddr*)&addr,&len))return false;
    uint32_t ip=0;
    if(addr.ss_family==AF_INET)ip=((sockaddr_in*)&addr)->sin_addr.s_addr;
    else if(addr.ss_family==AF_INET6){
        const auto *a=&((sockaddr_in6*)&addr)->sin6_addr;
        if(!IN6_IS_ADDR_V4MAPPED(a))return false;
        memcpy(&ip,&a->s6_addr[12],4);
    }
    return ip==uint32_t(apIP);
}
bool same(httpd_req_t *r){
    char host[48]{},origin[64]{};
    if(httpd_req_get_hdr_value_str(r,"Host",host,sizeof(host))!=ESP_OK)return false;
    const IPAddress ip=isAP(r)?apIP:IPAddress(lan.load());
    if(!uint32_t(ip)||ip.toString()!=host)return false;
    if(httpd_req_get_hdr_value_len(r,"Origin")){
        if(httpd_req_get_hdr_value_str(r,"Origin",origin,sizeof(origin))!=ESP_OK)return false;
        if(String("http://")+host!=origin)return false;
    }
    return true;
}
bool auth(httpd_req_t *r){
    char key[36]{};
    if(!same(r)||httpd_req_get_hdr_value_str(r,"X-Otto",key,sizeof(key))!=ESP_OK)return false;
    Session &s=sessions[isAP(r)?0:1];
    if(!s.token[0]||millis()-s.seen>1800000||strcmp(s.token,key))return false;
    s.seen=millis();return true;
}
esp_err_t reply(httpd_req_t *r,const char *body,int code=200){
    if(code!=200)httpd_resp_set_status(r,code==403?"403 Forbidden":code==429?"429 Too Many Requests":"409 Conflict");
    httpd_resp_set_type(r,"application/json");
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    httpd_resp_set_hdr(r,"X-Content-Type-Options","nosniff");
    return httpd_resp_sendstr(r,body);
}
esp_err_t home(httpd_req_t *r){
    if(!isAP(r))++visits;
    else if(apRunning&&!same(r))return redirect(r);
    if(!same(r))return httpd_resp_send_err(r,HTTPD_403_FORBIDDEN,"Use Otto IP");
    httpd_resp_set_type(r,"text/html; charset=utf-8");
    httpd_resp_set_hdr(r,"Content-Encoding","gzip");
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    httpd_resp_set_hdr(r,"Referrer-Policy","no-referrer");
    httpd_resp_set_hdr(r,"Content-Security-Policy","default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; connect-src 'self' ws://192.168.57.1; frame-ancestors 'none'; base-uri 'none'; form-action 'none'");
    return httpd_resp_send(r,(const char*)localPage,localPageSize);
}
bool readText(httpd_req_t* r,char *s,size_t size){
    if(!r->content_len||r->content_len>=size)return false;
    size_t pos=0;
    while(pos<r->content_len){
        int n=httpd_req_recv(r,s+pos,r->content_len-pos);if(n<=0)return false;pos+=n;
    }
    s[pos]=0;return strlen(s)==pos;
}
esp_err_t pairDesk(httpd_req_t *r){
    char typed[12]{},header[8]{};
    if(!same(r)||httpd_req_get_hdr_value_str(r,"X-Otto",header,sizeof(header))!=ESP_OK||
       strcmp(header,"pair")||!readText(r,typed,sizeof(typed)))return reply(r,"{}",403);
    if(bad>=5 && millis()-failedAt<60000)return reply(r,"{}",429);
    if(millis()-failedAt>=60000)bad=0;
    if(strcmp(typed,pin)){++bad;failedAt=millis();return reply(r,"{}",403);}
    bad=0;
    if(!isAP(r)){++paired;lanSession=true;if(pendingSave)saveOk=true;}
    Session &s=sessions[isAP(r)?0:1];
    for(int i=0;i<4;++i)snprintf(s.token+8*i,9,"%08x",(unsigned)esp_random());
    s.seen=millis();
    char out[64];snprintf(out,sizeof(out),"{\"token\":\"%s\"}",s.token);
    return reply(r,out);
}
esp_err_t state(httpd_req_t *r){
    if(!auth(r))return reply(r,"{}",403);
    DeskState s{};deskSnapshot(s);
    const auto p=s.report;
    char out[1024];
    const auto ip=IPAddress(lan.load()).toString();
    const unsigned joining=joinAt.load();
    snprintf(out,sizeof(out),R"({"v":"0902","attempt":%u,"saved":%u,"savePending":%u,"saveError":%u,"portal":%u,"radio":%u,"mode":%u,"gateway":%u,"visits":%u,"channel":%u,"ap":%d,"ip":"%s","joining":%d,"signal":%d,"usb":%d,"db":%d,"mic":%d,"mute":%d,"cam":%d,"found":%d,"people":%d,"x":%d,"y":%d,"width":%d,"reverse":%d,"frames":%u,"ms":%u,"camError":%u,"fault":%d,"face":%d,"phase":%d,"joint":%d,"checked":%d,"enabled":%d,"driven":%d,"progress":%d,"result":%d,"seq":%d,"move":%d,"spans":[%d,%d,%d,%d,%d,%d],"audio":%d,"busy":%d,"packets":%u,"heap":%u})",
        tab9::epoch.load(),unsigned(remembered.load()),unsigned(pendingSave.load()),storageError.load(),portalCount.load(),wireState(),
        mode.load(),resolved.load(),visits.load(),channel.load(),
        isAP(r),ip.c_str(),joining && !lan && millis()-joining<25000,lan?WiFi.RSSI():0,linkReady(),deviceDb(),
        !!(p[7]&4),!!(p[7]&2),!!(p[7]&128),s.found,s.people,s.x,s.y,s.width,int(mirrorView.load()),
        localFrames.load(),s.scanTime,localFault.load(),p[29],p[8],p[10],p[11],p[12],p[13],p[14],p[28]&127,
        p[6],p[4]+256*p[5],p[9],p[22],p[23],p[24],p[25],p[26],p[27],netAudioActive(),usbBusy(),
        packets.load(),unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
    return reply(r,out);
}
bool safeHome(const uint8_t *p){return (p[7]&7)==3 && !p[10] && !p[13] && !p[14] && !p[29];}
esp_err_t landing(httpd_req_t *r){
    if(isAP(r)&&apRunning)return redirect(r);
    return httpd_resp_send_err(r,HTTPD_404_NOT_FOUND,"Not found");
}
std::atomic<unsigned> scanStarted{0};
esp_err_t networks(httpd_req_t *r){
    if(!isAP(r)||!auth(r))return reply(r,"{}",403);
    DeskState s{};deskSnapshot(s);
    if(mode||!safeHome(s.report)||(s.report[7]&128)||netAudioActive()||usbBusy()||wireState())return reply(r,"{}",409);
    if(!searching){
        const uint32_t now=millis();
        if((scanStarted&&now-scanStarted<5000)||(joinAt&&!lan&&now-joinAt<25000))return reply(r,"{}",409);
        scanStarted=now;
        if(WiFi.scanNetworks(true,false,false,120)==WIFI_SCAN_FAILED)return reply(r,"{}",409);
        searching=true;
        return reply(r,R"({"wait":1})");
    }
    int n=WiFi.scanComplete();
    if(n==WIFI_SCAN_RUNNING&&millis()-scanStarted<12500)return reply(r,R"({"wait":1})");
    if(n<0){searching=false;WiFi.scanDelete();return reply(r,"{}",409);}
    String data=visible(n);return reply(r,data.c_str());
}
esp_err_t join(httpd_req_t *r){
    if(mode||!isAP(r)||!auth(r))return reply(r,"{}",403);
    struct Secret{char data[104]{};~Secret(){profile::wipe(data,sizeof data);}} secret;
    auto &buf=secret.data;
    if(searching&&WiFi.scanComplete()!=WIFI_SCAN_RUNNING){WiFi.scanDelete();searching=false;}
    if(searching||wireState()||erasing)return reply(r,"{}",409);
    DeskState s{};deskSnapshot(s);
    if(!safeHome(s.report)||(s.report[7]&128)||netAudioActive()||usbBusy()||!readText(r,buf,sizeof(buf)))return reply(r,"{}",409);
    if((buf[0]!='0'&&buf[0]!='1')||buf[1]!='\n')return reply(r,"{}",409);
    const bool remember=buf[0]=='1';
    char *ssid=buf+2,*key=strchr(ssid,'\n');
    if(!key||strchr(key+1,'\n')||key==ssid||key-ssid>32||strlen(key+1)<8||strlen(key+1)>63)return reply(r,"{}",409);
    *key++=0;
    sessions[1]={};lanSession=false;lan=0;
    if(!onboarding::connect(ssid,key,remember))return reply(r,"{}",409);
    joinAt=millis();
    return reply(r,"{}");
}
esp_err_t act(httpd_req_t *r){
    if(!auth(r))return reply(r,"{}",403);
    char cmd[64]{};
    if(!readText(r,cmd,sizeof(cmd)))return reply(r,"{}",409);
    DeskState s{};deskSnapshot(s);
    auto p=s.report;
    bool ok=false;
    int v=0,w=0,trim=0;char tail=0;
    if(!strcmp(cmd,"stop")||!strcmp(cmd,"leave")){
        stopWire();netAudioStop();ok=deskCommand(2,0);
        if(ok&&!strcmp(cmd,"leave"))sessions[isAP(r)?0:1]={};
    }
    else if(!strcmp(cmd,"forget")&&safeHome(p)&&!(p[7]&128)&&!usbBusy()&&!netAudioActive()&&!wireState()){
        erasing=true;restoreRequest=true;ok=true;
    }
    else if(!isAP(r)&&sscanf(cmd,"approve %d%c",&v,&tail)==1&&v>0){
        ok=tab9::approve(unsigned(v));
    }
    else if(!strcmp(cmd,"browser")&&!isAP(r)&&!wireState()&&!erasing){
        ok=tab9::begin();
    }
    else if(!strcmp(cmd,"bridge")&&!isAP(r)&&mode==3&&safeHome(p)&&!usbBusy()&&!netAudioActive()&&!(p[7]&128)&&!wireState()){
        ok=radioBegin(lan.load());
    }
    else if(!strcmp(cmd,"endbridge")){stopWire();ok=true;}
    else if(!strcmp(cmd,"homeonly")&&isAP(r)&&lan&&!mode&&safeHome(p)&&!(p[7]&128)&&!usbBusy()&&!netAudioActive()){
        lanSession=false;trialRequest=true;ok=true;
    }
    else if(!strcmp(cmd,"hotspot")&&!wireState()&&!isAP(r)&&mode&&safeHome(p)&&!(p[7]&128)&&!usbBusy()&&!netAudioActive()){
        restoreRequest=true;ok=true;
    }
    else if(tab9::phase&&(!strcmp(cmd,"arms")||!strncmp(cmd,"practice ",9)||!strncmp(cmd,"joint ",6)))return reply(r,"{}",409);
    else if(!strcmp(cmd,"off"))ok=deskCommand(24,0);
    else if(!strcmp(cmd,"on")&&!wireState()&&!netAudioActive()&&!(p[7]&128)&&!p[13]&&!p[10])ok=deskCommand(24,1);
    else if(!strcmp(cmd,"mirror")&&!p[13]&&!p[10]){mirrorView=!mirrorView;ok=true;}
    else if(!strcmp(cmd,"louder")||!strcmp(cmd,"quieter")||!strcmp(cmd,"restore")){
        int db=deviceDb();
        if(!strcmp(cmd,"restore"))db=-6;
        else if(!strcmp(cmd,"louder"))db=std::min(0,db+(db>=-6?1:3));
        else db=std::max(-60,db-(db> -6?1:3));
        deviceLevel(db);ok=true;
    }else if(sscanf(cmd,"face %d%c",&v,&tail)==1 && v>=0&&v<=10)ok=deskCommand(3,v);
    else if(!strcmp(cmd,"lock"))ok=deskCommand(1,0);
    else if(!(p[7]&128) && !usbBusy() && !netAudioActive() && safeHome(p) &&
            sscanf(cmd,"joint %d %d %d%c",&v,&trim,&w,&tail)==3 && v>=1&&v<=6&&trim>=-12&&trim<=12&&
            (w==4 || w==(v<3?16:v<5?8:6)))ok=deskCommand(16,v,uint8_t(trim),w);
    else if(safeHome(p)&&!usbBusy()&&!netAudioActive()&&!(p[7]&128)&&
            sscanf(cmd,"practice %d%c",&v,&tail)==1&&v>=1&&v<=31)ok=deskCommand(20,v);
    else if(sscanf(cmd,"confirm %d%c",&v,&tail)==1&&p[10]==4&&p[6]==6&&
            (p[7]&7)==3&&v==p[4]+256*p[5]&&!p[14]&&!p[13]&&!netAudioActive()&&!usbBusy())
        ok=deskCommand(p[11]?17:21,p[11]?p[11]:p[9]);
    else if(!strcmp(cmd,"arms")&&safeHome(p)&&!usbBusy()&&!netAudioActive()&&
            p[22]==16&&p[23]==16&&(p[12]&3)==3)ok=deskCommand(23,0);
    return reply(r,"{}",ok?200:409);
}
// PCM is available only to an authenticated client on the direct AP, never
// through the home LAN. At most 20 seconds. A fresh physical B press is mandatory.
esp_err_t pcm(httpd_req_t *r){
    int fd=httpd_req_to_sockfd(r);
    if(r->method==HTTP_GET){
        if(mode||!isAP(r)||!same(r))return ESP_FAIL;
        r->sess_ctx=nullptr;return ESP_OK;
    }
    if(!isAP(r)||mode||wireState())return ESP_FAIL;
    alignas(4) int16_t data[161]{};
    httpd_ws_frame_t frame{};frame.payload=(uint8_t*)data;
    if(httpd_ws_recv_frame(r,&frame,sizeof(data)-2)!=ESP_OK)return ESP_FAIL;
    if(frame.type==HTTPD_WS_TYPE_TEXT && frame.len==32 && !r->sess_ctx && !netAudioActive()){
        auto &s=sessions[0];
        if(!s.token[0]||memcmp(data,s.token,32)||millis()-s.seen>1800000)return ESP_FAIL;
        DeskState st{};deskSnapshot(st);
        if(!safeHome(st.report)||(st.report[7]&128)||usbBusy())return ESP_FAIL;
        audioAt=lastPCM=millis();packets=0;owner=fd;
        if(!netAudioBegin()){owner=-1;return ESP_FAIL;}
        r->sess_ctx=calloc(1,1);
        if(!r->sess_ctx){netAudioStop();return ESP_FAIL;}
        frame.payload=(uint8_t*)"OK";frame.len=2;
        return httpd_ws_send_frame(r,&frame);
    }
    if(owner!=fd||!r->sess_ctx||!netAudioActive())return ESP_FAIL;
    if(frame.type!=HTTPD_WS_TYPE_BINARY||frame.len!=320||usbBusy()||
       millis()-lastPCM>550||millis()-audioAt>20000){
        netAudioStop();return ESP_FAIL;
    }
    lastPCM=millis();
    int gain=localGain();
    for(int i=0;i<160;i++)data[i]=int16_t(std::max(-6000,std::min(6000,(int)data[i]))*gain/32768);
    soundPlay(data,160);
    if(!soundRead(data,160)||!netAudioActive())memset(data,0,320);
    ++packets;
    return httpd_ws_send_frame(r,&frame);
}
void setupNet(void*){
    configLock=xSemaphoreCreateMutex();
    if(!configLock){started=7;vTaskDelete(nullptr);return;}
    profile::Wifi saved{};
    uint32_t generation=0;
    const bool known=profile::load(saved,generation)>=0;
    remembered=known;
    StationMode policy;
    policy.start(known,millis());
    mode=policy.mode;
    WiFi.persistent(false);
    if(!WiFi.mode(known?WIFI_STA:WIFI_AP_STA)){profile::wipe(&saved,sizeof saved);started=2;vTaskDelete(nullptr);return;}
    WiFi.setSleep(false);
    snprintf(name,sizeof(name),"OTTO-%04u",(unsigned)(esp_random()%10000));
    snprintf(pass,sizeof(pass),"%05u%05u",(unsigned)(esp_random()%100000),(unsigned)(esp_random()%100000));
    snprintf(pin,sizeof(pin),"%06u",(unsigned)(esp_random()%1000000));
    auto startHotspot=[](){
        bool ok=WiFi.mode(WIFI_AP_STA) &&
            WiFi.softAPConfig(apIP,apIP,IPAddress(255,255,255,0),IPAddress(192,168,57,2),apIP) &&
            WiFi.softAP(name,pass,6,false,2,false,WIFI_AUTH_WPA2_PSK);
        apRunning=ok;if(ok)++apStarts;return ok;
    };
    if(!known&&!startHotspot()){
        WiFi.mode(WIFI_OFF);started=3;vTaskDelete(nullptr);return;
    }
    httpd_config_t cfg=HTTPD_DEFAULT_CONFIG();
    cfg.uri_match_fn=httpd_uri_match_wildcard;cfg.max_uri_handlers=12;cfg.max_req_hdr_len=2560;cfg.lru_purge_enable=true;cfg.max_open_sockets=5;cfg.stack_size=11264;cfg.task_priority=3;
    cfg.recv_wait_timeout=2;cfg.send_wait_timeout=2;
    if(httpd_start(&server,&cfg)!=ESP_OK){profile::wipe(&saved,sizeof saved);started=4;vTaskDelete(nullptr);return;}
    auto route=[](const char* path,httpd_method_t method,esp_err_t(*handler)(httpd_req_t*),bool ws=false){
        httpd_uri_t uri{};uri.uri=path;uri.method=method;uri.handler=handler;uri.is_websocket=ws;
        return httpd_register_uri_handler(server,&uri)==ESP_OK;
    };
    if(!route("/",HTTP_GET,home)||!route("/pair",HTTP_POST,pairDesk)||!route("/state",HTTP_GET,state)||
       !route("/act",HTTP_POST,act)||!route("/join",HTTP_POST,join)||!route("/pcm",HTTP_GET,pcm,true)||
       !route("/connect9",HTTP_GET,tab9::handler,true)||!route("/networks",HTTP_GET,networks)||!route("/*",HTTP_GET,landing)){
        profile::wipe(&saved,sizeof saved);started=5;vTaskDelete(nullptr);return;
    }
    if(xTaskCreatePinnedToCore(dnsService,"otto_dns",3584,nullptr,2,nullptr,0)!=pdPASS)storageError=3;
    started=1;
    if(known){
        joinAt=millis();onboarding::connect(saved.ssid,saved.key,false);
    }
    profile::wipe(&saved,sizeof saved);
    unsigned retryAt=millis();
    bool changing=false,usedButton=false;
    unsigned buttonAt=0;
    unsigned old=0,round=0;
    for(;;){
        unsigned ip=WiFi.status()==WL_CONNECTED?uint32_t(WiFi.localIP()):0;
        lan=ip;
        if(old!=ip){
            old=ip;resolved=0;subnet=0;round=0;
            if(ip){WiFi.setSleep(false);++starts;}else ++stops;
        }
        channel=ip?WiFi.channel():0;
        signalDb=ip?WiFi.RSSI():0;
        if(ip){
            StatusCheck status{ip,(round%30)==0,round==0||round==3||round==12};++round;
            tcpip_callback_wait(checkRouter,&status);
        }
        if(!ip&&millis()-retryAt>30000&&remembered&&!pendingSave&&!searching&&!joinAt){
            retryAt=millis();WiFi.reconnect();
        }
        if(joinAt)changing=true;
        if(ip&&joinAt&&millis()-joinAt>=1200)joinAt=0;
        if(!ip&&joinAt&&millis()-joinAt>26000){joinAt=0;cancel();changing=false;}
        if(!ip&&wireState())stopWire();
        DeskState st{};deskSnapshot(st);
        bool safe=safeHome(st.report)&&!(st.report[7]&128)&&!usbBusy()&&!netAudioActive();
        // Local fallback if the saved LAN hands out an address but the browser cannot reach it.
        // A is power. Hold B only AFTER normal startup. This never grants a joint.
        const auto p=st.report;
        if(!usedButton&&!usbBusy()&&!netAudioActive()&&!wireState()&&!p[10]&&!p[13]&&!p[14]&&
           !(p[7]&128)&&digitalRead(0)==LOW){
            if(!buttonAt)buttonAt=millis();
            if(millis()-buttonAt>=5000){
                usedButton=true;
                deskCommand(2,0);restoreRequest=true;
            }
        }else if(digitalRead(0)==HIGH){buttonAt=0;usedButton=false;}
        else buttonAt=0;
        commit(ip!=0,safe&&!wireState());
        bool request=trialRequest.exchange(false);
        bool restore=restoreRequest.exchange(false);
        bool applied=ip&&!joinAt&&changing;
        if(applied||restore)changing=false;
        auto change=policy.tick(millis(),ip!=0,request||applied,restore,
                                !wireState()&&!netAudioActive()&&!searching&&!joinAt);
        if(change==StationMode::DisableHotspot){
            if(!WiFi.mode(WIFI_STA))policy.mode=StationMode::Recover;
            else {apRunning=false;WiFi.setSleep(false);round=0;}
        }else if(change==StationMode::RestoreHotspot){
            if(startHotspot()){policy.mode=StationMode::Dual;if(pendingSave&&!saveOk)cancel();}
            else delay(2000);
        }
        mode=policy.mode;
        driverMode=uint8_t(WiFi.getMode());
        delay(500);
    }
}
}
// Optional read-only USB status. No PIN, credentials, video, identity or audio.
extern "C" void lanInfo(uint8_t* out){
    memset(out,0,64);memcpy(out,"OLAN",4);
    out[4]=1;out[5]=started;out[6]=mode;out[7]=resolved;
    unsigned ip=lan.load();memcpy(out+8,&ip,4);
    out[12]=subnet;out[13]=channel;out[14]=uint8_t(signalDb.load());
    out[24]=driverMode;out[25]=apRunning;out[26]=apStarts;
    out[19]=remembered;out[20]=pendingSave;out[21]=storageError;out[22]=portalCount;out[23]=wireState();
    out[15]=visits;out[16]=paired;out[17]=starts;out[18]=stops;
    for(int i=0;i<63;i++)out[63]-=out[i];
}
void deskStart(){
    if(xTaskCreatePinnedToCore(setupNet,"otto_wlan",6144,nullptr,2,nullptr,0)!=pdPASS)started=6;
}
bool deskOnline(){return started==1;}
void netAudioTick(){
    if(tab9::phase){tab9::tick();return;}
    if(radioStatus()){radioTick();return;}
    if(netAudioActive() && (millis()-lastPCM>550 || millis()-audioAt>20000 || usbBusy()))netAudioStop();
}
void deskLine(char* top,char* bottom){
    if(started!=1){snprintf(top,24,"WIFI %u",started.load());return;}
    if(tab9::display(top,bottom)||radioLine(top,bottom))return;
    if(!apRunning&&!lan){snprintf(top,24,"WI-FI ...");bottom[0]=0;return;}
    if(lan&&(!apRunning||pendingSave||(mode==0&&((millis()/5000)%2))))snprintf(top,24,"%s",IPAddress(lan.load()).toString().c_str());
    else snprintf(top,24,"%s %s",name,pass);
    snprintf(bottom,24,"PIN %s",pin);
}
