// A deliberate, single-use, physically paired LAN session. TLS 1.2 PSK only.
// No web endpoint returns the key. No relay, cloud API or recording.
#include <Arduino.h>
#include <atomic>
#include <WiFi.h>
#include <lwip/sockets.h>
#include <lwip/tcp.h>
#include <mbedtls/ssl.h>
#include <mbedtls/net_sockets.h>
#include <esp_random.h>
#include "local_link.h"
#include "sound.h"
#include "radio.h"
namespace {
std::atomic<unsigned> state{0},address{0},lastBlock{0},began{0},requestAt{0};
std::atomic<bool> abortLink{false};
portMUX_TYPE lockKey=portMUX_INITIALIZER_UNLOCKED;
char digits[40]{};
bool reveal=false;
void hide(){
    portENTER_CRITICAL(&lockKey);
    reveal=false;memset(digits,0,sizeof digits);requestAt=0;
    portEXIT_CRITICAL(&lockKey);
}
int randomBytes(void*,unsigned char* dest,size_t len){esp_fill_random(dest,len);return 0;}
bool cancelled(){return abortLink||usbBusy()||WiFi.status()!=WL_CONNECTED||uint32_t(WiFi.localIP())!=address;}
struct Session {
    mbedtls_ssl_config config;
    mbedtls_ssl_context tls;
    mbedtls_net_context listener,peer;
    Session(){
        mbedtls_ssl_config_init(&config);mbedtls_ssl_init(&tls);
        mbedtls_net_init(&listener);mbedtls_net_init(&peer);
    }
    ~Session(){
        netAudioStop();hide();
        mbedtls_ssl_free(&tls);mbedtls_ssl_config_free(&config);
        mbedtls_net_free(&peer);mbedtls_net_free(&listener);
    }
    bool transfer(uint8_t *p,size_t n,bool sendData,uint32_t maxTime){
        uint32_t at=millis();
        while(n&&!cancelled()&&millis()-at<maxTime){
            int count=sendData?mbedtls_ssl_write(&tls,p,n):mbedtls_ssl_read(&tls,p,n);
            if(count==MBEDTLS_ERR_SSL_WANT_WRITE||count==MBEDTLS_ERR_SSL_WANT_READ){delay(1);continue;}
            if(count<=0)return false;
            p+=count;n-=count;
        }
        return n==0&&!cancelled();
    }
    bool run(){
        static const int suites[]={MBEDTLS_TLS_PSK_WITH_AES_128_GCM_SHA256,0};
        const unsigned char identity[]="OttoVoice8";
        if(mbedtls_ssl_config_defaults(&config,MBEDTLS_SSL_IS_SERVER,MBEDTLS_SSL_TRANSPORT_STREAM,MBEDTLS_SSL_PRESET_DEFAULT))return false;
        mbedtls_ssl_conf_ciphersuites(&config,suites);
        mbedtls_ssl_conf_rng(&config,randomBytes,nullptr);
        for(char &digit:digits){uint8_t x;do{x=uint8_t(esp_random());}while(x>=250);digit='0'+x%10;}
        // Pack both decimal digits in each byte. The key retains all 40 digits.
        unsigned char packed[20];
        static_assert(sizeof packed<=MBEDTLS_PSK_MAX_LEN,"TLS PSK capacity");
        for(unsigned i=0;i<sizeof packed;i++)packed[i]=((digits[2*i]-'0')<<4)|(digits[2*i+1]-'0');
        int code=mbedtls_ssl_conf_psk(&config,packed,sizeof packed,identity,sizeof(identity)-1);
        memset(packed,0,sizeof packed);
        if(code)return false;
        if(mbedtls_ssl_setup(&tls,&config))return false;
        if(cancelled())return false;
        auto ip=IPAddress(address.load()).toString();
        if(mbedtls_net_bind(&listener,ip.c_str(),"8808",MBEDTLS_NET_PROTO_TCP)||mbedtls_net_set_nonblock(&listener))return false;
        portENTER_CRITICAL(&lockKey);reveal=true;portEXIT_CRITICAL(&lockKey);
        state=2;
        uint32_t start=millis();
        while(!cancelled()&&millis()-start<120000){
            int rc=mbedtls_net_accept(&listener,&peer,nullptr,0,nullptr);
            if(!rc)break;
            if(rc!=MBEDTLS_ERR_SSL_WANT_READ)return false;
            delay(20);
        }
        hide();mbedtls_net_free(&listener);
        if(peer.fd<0||cancelled())return true;
        int one=1;setsockopt(peer.fd,IPPROTO_TCP,TCP_NODELAY,&one,sizeof one);
        if(mbedtls_net_set_nonblock(&peer))return false;
        mbedtls_ssl_set_bio(&tls,&peer,mbedtls_net_send,mbedtls_net_recv,nullptr);
        start=millis();
        for(;;){
            if(cancelled()||millis()-start>6000)return false;
            int rc=mbedtls_ssl_handshake(&tls);
            if(!rc)break;
            if(rc!=MBEDTLS_ERR_SSL_WANT_READ&&rc!=MBEDTLS_ERR_SSL_WANT_WRITE)return false;
            delay(1);
        }
        uint8_t hello[4]{};
        if(!transfer(hello,4,false,1500)||memcmp(hello,"OTV8",4))return false;
        DeskState s{};deskSnapshot(s);auto p=s.report;
        if((p[7]&143)!=3||p[10]||p[13]||p[14]||p[29]||cancelled()||!netAudioBegin())return false;
        began=lastBlock=millis();state=3;
        if(!transfer(hello,4,true,500))return false;
        int16_t pcm[160]{};
        while(!cancelled()&&netAudioActive()&&millis()-began<3600000){
            if(!transfer((uint8_t*)pcm,sizeof pcm,false,650)||!netAudioActive())break;
            lastBlock=millis();
            int gain=localGain();
            for(auto& sample:pcm)sample=int16_t(int32_t(sample)*gain/32768);
            soundPlay(pcm,160);
            if(!soundRead(pcm,160)||!netAudioActive())memset(pcm,0,sizeof pcm);
            if(!transfer((uint8_t*)pcm,sizeof pcm,true,400))break;
            memset(pcm,0,sizeof pcm);
        }
        memset(pcm,0,sizeof pcm);
        return true;
    }
};
void loopRadio(void*){
    bool ok;
    {Session s;ok=s.run();}
    if(!ok&&!abortLink){state=4;delay(3000);}
    state=0;
    vTaskDelete(nullptr);
}
}
unsigned radioStatus(){return state;}
bool radioBegin(unsigned ip){
    if(!ip||usbBusy()||netAudioActive()||state)return false;
    abortLink=false;address=ip;state=1;
    if(xTaskCreatePinnedToCore(loopRadio,"otto_tls",10240,nullptr,3,nullptr,0)!=pdPASS){state=0;return false;}
    return true;
}
void radioStop(){if(state){abortLink=true;if(state==3)netAudioStop();}}
void radioTick(){if(state==3&&(!netAudioActive()||millis()-lastBlock>700||millis()-began>=3600000||usbBusy()))radioStop();}
bool radioLine(char* a,char* b){
    portENTER_CRITICAL(&lockKey);
    bool show=reveal;
    if(show){memcpy(a,digits,20);memcpy(b,digits+20,20);a[20]=b[20]=0;}
    portEXIT_CRITICAL(&lockKey);return show;
}
void requestAudioKey(){if(state==2)requestAt=millis();}
bool requestedAudioKey(uint8_t* out){
    unsigned stamp=requestAt.exchange(0);
    if(!stamp||millis()-stamp>600)return false;
    portENTER_CRITICAL(&lockKey);
    bool show=reveal;
    if(show){memset(out,0,64);memcpy(out,"OVK8",4);memcpy(out+4,digits,40);}
    portEXIT_CRITICAL(&lockKey);
    return show;
}
