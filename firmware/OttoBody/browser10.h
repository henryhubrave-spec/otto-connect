#pragma once
// Included inside desk.cpp, where WLAN state and the authenticated controls live.
namespace tab9 {
std::atomic<unsigned> phase{0},startedAt{0},lastAt{0},epoch{0},host{0};
unsigned digits=0;
int rng(void*,unsigned char *p,size_t n){esp_fill_random(p,n);return 0;}
portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;

bool ready(){
    DeskState s{};deskSnapshot(s);auto p=s.report;
    return (p[7]&143)==3&&!p[10]&&!p[13]&&!p[14]&&!p[29]&&!usbBusy()&&
           !netAudioActive()&&!radioStatus()&&mode==3&&lan.load();
}
bool begin(){
    if(phase||!ready())return false;
    auto now=millis();
    portENTER_CRITICAL(&guard);
    ++epoch;host=lan.load();startedAt=lastAt=now;phase=5;
    portEXIT_CRITICAL(&guard);
    return true;
}
bool display(char* a,char* b){
    portENTER_CRITICAL(&guard);
    bool ok=phase==8;
    unsigned n=digits;
    portEXIT_CRITICAL(&guard);
    if(ok){snprintf(a,24,"CHECK %06u",n);snprintf(b,24,"CONFIRM ON PHONE");}
    return ok;
}
// Authenticated control page only. Bind approval to one attempt.
bool approve(unsigned attempt){
    if(!ready())return false;
    auto now=millis();
    portENTER_CRITICAL(&guard);
    bool ok=phase==8&&attempt==epoch&&now-startedAt<60000&&now-lastAt<6500;
    if(ok){digits=0;lastAt=now;phase=7;}
    portEXIT_CRITICAL(&guard);
    return ok;
}
void stop(unsigned gen=0){
    portENTER_CRITICAL(&guard);
    bool cancel=phase&&(!gen||epoch==gen);
    bool live=cancel&&phase==6;
    if(cancel){phase=0;digits=0;}
    portEXIT_CRITICAL(&guard);
    if(live)netAudioStop();
}
void tick(){
    auto generation=epoch.load();
    unsigned state=phase.load();
    if(!state)return;
    unsigned last=lastAt.load(), start=startedAt.load();
    auto now=millis();
    if(usbBusy()||mode!=3||!lan||lan.load()!=host.load()||
       (state==5&&now-start>=120000)||(state==7&&now-last>6500)||
       (state==8&&(now-last>6500||now-start>=60000))||
       (state==6&&(!netAudioActive()||now-last>720||now-start>=3600000)))stop(generation);
}
void release(void *raw){
    auto *ch=static_cast<Channel10*>(raw);
    if(ch){if(ch->owner)stop(ch->generation);delete ch;}
}
esp_err_t handler(httpd_req_t *r){
    if(mode!=3||isAP(r)||usbBusy()||!lan||host.load()!=lan.load())return ESP_FAIL;
    if(r->method==HTTP_GET){
        char origin[80]{},dest[24]{};
        if(phase!=5||!ready()||
           httpd_req_get_hdr_value_str(r,"Origin",origin,sizeof origin)!=ESP_OK||
           strcmp(origin,"chrome-extension://mdfdgbaemjaljkbgkdnlcjbghidajnaj")||
           httpd_req_get_hdr_value_str(r,"Host",dest,sizeof dest)!=ESP_OK||
           IPAddress(lan.load()).toString()!=dest)return ESP_FAIL;
        Channel10 *ch=new(std::nothrow) Channel10();
        if(!ch)return ESP_FAIL;
        ch->generation=epoch.load();
        r->sess_ctx=ch;r->free_ctx=release;
        int one=1;
        setsockopt(httpd_req_to_sockfd(r),IPPROTO_TCP,TCP_NODELAY,&one,sizeof one);
        return ESP_OK;
    }
    auto *ch=static_cast<Channel10*>(r->sess_ctx);
    if(!ch||ch->generation!=epoch||!phase)return ESP_FAIL;
    alignas(4) uint8_t packet[336]{};
    httpd_ws_frame_t f{};f.payload=packet;
    if(httpd_ws_recv_frame(r,&f,sizeof packet)!=ESP_OK||f.type!=HTTPD_WS_TYPE_BINARY)return ESP_FAIL;
    auto send=[&](const void* p,size_t n){
        memcpy(packet,p,n);f.len=n;return httpd_ws_send_frame(r,&f);
    };
    if(!ch->owner){
        if(f.len!=36||memcmp(packet,"OTP2",4)||!ready())return ESP_FAIL;
        auto now=millis();
        portENTER_CRITICAL(&guard);
        ch->owner=phase==5&&epoch==ch->generation&&now-startedAt<120000;
        if(ch->owner){lastAt=now;phase=7;}
        portEXIT_CRITICAL(&guard);
        if(!ch->owner||!ch->start(packet+4,rng))return ESP_FAIL;
        return send(ch->challenge,97);
    }
    if(!ch->derived){
        if(phase!=7||f.len!=97||!ch->finish(packet,rng))return ESP_FAIL;
        return send("AUTH",4);
    }
    if(!ch->proved){
        uint8_t proof[4]{};
        if(phase!=7||f.len!=20||!ch->open(packet,f.len,proof)||memcmp(proof,"OTX9",4)||!ready())return ESP_FAIL;
        auto now=millis();
        portENTER_CRITICAL(&guard);
        ch->proved=phase==7&&ch->generation==epoch&&now-lastAt<6500;
        if(ch->proved){digits=ch->comparison;startedAt=lastAt=now;phase=8;}
        portEXIT_CRITICAL(&guard);
        ch->comparison=0;
        return ch->proved?send("WAIT",4):ESP_FAIL;
    }
    if(!ch->seq){
        if(f.len!=4||memcmp(packet,"WAIT",4)||!ready())return ESP_FAIL;
        auto now=millis();
        if(now-lastAt>=6500||now-startedAt>=60000)return ESP_FAIL;
        if(phase==8){lastAt=now;return send("WAIT",4);}
        if(phase!=7||!netAudioBegin())return ESP_FAIL;
        startedAt=lastAt=now;
        unsigned expected=7;
        if(!phase.compare_exchange_strong(expected,6)){netAudioStop();return ESP_FAIL;}
        packets=0;
        if(!ch->seal((const uint8_t*)"OTX9",4,packet))return ESP_FAIL;
        f.len=20;
        return httpd_ws_send_frame(r,&f);
    }
    struct Samples {int16_t pcm[160]{};~Samples(){mbedtls_platform_zeroize(pcm,sizeof pcm);}} s;
    auto *data=(uint8_t*)s.pcm;
    if(!ch->open(packet,f.len,data))return ESP_FAIL;
    {
        if(phase!=6||!netAudioActive()||usbBusy()||millis()-lastAt>720||millis()-startedAt>=3600000)return ESP_FAIL;
        lastAt=millis();
        int gain=localGain();
        for(auto &sample:s.pcm)sample=int16_t(int32_t(sample)*gain/32768);
        soundPlay(s.pcm,160);
        if(!soundRead(s.pcm,160)||!netAudioActive()||phase!=6)memset(data,0,320);
        ++packets;
    }
    if(phase!=6||!netAudioActive()||!ch->seal(data,f.len-16,packet))return ESP_FAIL;
    return httpd_ws_send_frame(r,&f);
}
}
unsigned wireState(){
    auto state=tab9::phase.load();
    return state?state:radioStatus();
}
void stopWire(){tab9::stop();radioStop();}
