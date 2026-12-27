// Offline harness. Exercise the actual firmware handler with a stub clock, WebSocket and audio device.
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <string>
#include <sys/random.h>
#include "../firmware/OttoBody/channel10.h"
using portMUX_TYPE=int;
constexpr int portMUX_INITIALIZER_UNLOCKED=0;
void portENTER_CRITICAL(int*){} void portEXIT_CRITICAL(int*){}
void esp_fill_random(unsigned char* p,size_t n){assert(getrandom(p,n,0)==ssize_t(n));}
unsigned clockMs=1;
unsigned millis(){return clockMs;}
unsigned packets=0,mode=3;
std::atomic<unsigned> lan{1};
struct DeskState {uint8_t report[64]{};};
void deskSnapshot(DeskState &s){s.report[7]=3;}
bool busy=false,active=false;
bool usbBusy(){return busy;}
bool netAudioActive(){return active;}
void netAudioStop(){active=false;}
bool netAudioBegin(){assert(!active);active=true;return true;}
unsigned radioStatus(){return 0;}
void radioStop(){}
int localGain(){return 32768;}
void soundPlay(int16_t *s,int n){assert(active&&n==160&&s[0]==415);}
bool soundRead(int16_t *s,int n){memset(s,0,n*2);return true;}
struct IPAddress{explicit IPAddress(unsigned){}std::string toString(){return "test.local";}};
using esp_err_t=int;
constexpr int ESP_OK=0,ESP_FAIL=-1,HTTP_GET=1,IPPROTO_TCP=2,TCP_NODELAY=3,HTTPD_WS_TYPE_BINARY=4;
std::string input,output;
struct httpd_req_t{int method=HTTP_GET;void *sess_ctx=nullptr;void (*free_ctx)(void*)=nullptr;};
struct httpd_ws_frame_t{int type=HTTPD_WS_TYPE_BINARY;uint8_t* payload;size_t len;};
bool isAP(httpd_req_t*){return false;}
int httpd_req_get_hdr_value_str(httpd_req_t*,const char*key,char* val,size_t n){
    snprintf(val,n,"%s",strcmp(key,"Host")?"chrome-extension://mdfdgbaemjaljkbgkdnlcjbghidajnaj":"test.local");return 0;
}
int httpd_req_to_sockfd(httpd_req_t*){return 1;}
void setsockopt(int,int,int,int*,size_t){}
int httpd_ws_recv_frame(httpd_req_t*,httpd_ws_frame_t*f,size_t n){
    assert(input.size()<=n);memcpy(f->payload,input.data(),input.size());f->len=input.size();return 0;
}
int httpd_ws_send_frame(httpd_req_t*,httpd_ws_frame_t*f){
    output.assign((char*)f->payload,f->len);return 0;
}
#include "../firmware/OttoBody/browser10.h"
int main(){
    using namespace tab9;
    auto xfer=[](httpd_req_t &r,int n){
        input.resize(n);std::cin.read(input.data(),n);assert(std::cin);
        output.clear();assert(handler(&r)==0);std::cout<<output<<std::flush;
    };
    for(int i=0;i<3;i++){
        httpd_req_t r;
        assert(begin()&&!begin()&&!approve(epoch));
        assert(handler(&r)==0);r.method=0;
        xfer(r,36);xfer(r,97);xfer(r,20);
        char a[24]{},b[24]{};
        assert(display(a,b)&&strlen(a)==12&&!strncmp(a,"CHECK ",6));
        std::cout<<a+6<<std::flush;
        xfer(r,4);
        assert(phase==8&&!active&&!approve(epoch-1));
        if(i==0){clockMs+=60001;tick();assert(!phase&&!approve(epoch));}
        if(i==1){stop();assert(!phase&&!approve(epoch));}
        if(i==2){
            assert(approve(epoch)&&!approve(epoch)&&!active);
            xfer(r,4);assert(phase==6&&active);
            xfer(r,336);assert(packets==1);
            clockMs+=900;tick();assert(!active&&!phase);
        }
        r.free_ctx(r.sess_ctx);assert(!active&&!display(a,b));
    }
}
