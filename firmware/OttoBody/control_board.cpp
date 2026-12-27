#include <Arduino.h>
#include <USB.h>
#include <esp32-hal-tinyusb.h>
#include <atomic>
#include <cstring>
#include "control_board.h"
#include "control_usb.h"
#include "link.h"
#include "local_link.h"
#include "radio.h"

namespace {
ottoctl::Controller ctl;
std::atomic<bool> trip{false};
portMUX_TYPE guard = portMUX_INITIALIZER_UNLOCKED;
uint8_t pending[32]{}, snapshot[32]{};
bool hasPacket=false;
DeskState published{};
LocalPoint lastPoint{};
uint8_t attached=0;
int sentAngles[6]={-1,-1,-1,-1,-1,-1};
uint32_t arrival=0;

void detach(unsigned i) {
    if(!(attached & (1<<i)))return;
    const auto pin=ottoctl::pins[i];
    ledcWrite(pin,0);
    ledcDetach(pin);
    pinMode(pin,OUTPUT);
    digitalWrite(pin,LOW);
    attached&=uint8_t(~(1<<i));
    sentAngles[i]=-1;
}

void apply(uint32_t now) {
    const auto &v=ctl.v;
    for(unsigned i=0;i<6;++i)
        if(!(v.driven&(1<<i)))detach(i);
    for(unsigned i=0;i<6;++i)if(v.driven&(1<<i)) {
        const auto pin=ottoctl::pins[i];
        const int deg=v.target[i];
        // A second set of limits independent of the trajectory code.
        const int lo=i==0?33:i==1?75:70;
        const int hi=i==0?105:i==1?147:110;
        if(deg<lo || deg>hi || (v.phase!=ottoctl::Testing && !(v.enabled&(1<<i)))) {
            ctl.fail(now); break;
        }
        if(!(attached&(1<<i))) {
            if(!ledcAttach(pin,50,13)){ctl.fail(now);break;}
            attached|=uint8_t(1<<i);
        }
        if(sentAngles[i]==deg)continue;
        const uint32_t usec=500+(uint32_t(deg)*2000u+90u)/180u;
        if(!ledcWrite(pin,(usec*8191u+10000u)/20000u)){ctl.fail(now);break;}
        sentAngles[i]=deg;
    }
    if(!v.driven)for(unsigned i=0;i<6;++i)detach(i);
}
}

extern "C" uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance) {
    return instance==0?bodyusb::reportDescriptor:nullptr;
}
extern "C" uint16_t tud_hid_get_report_cb(uint8_t instance,uint8_t id,hid_report_type_t kind,
                                           uint8_t* dst,uint16_t n) {
    if(instance || id || !dst)return 0;
    if(kind==HID_REPORT_TYPE_INPUT && n>=64){
        extern void lanInfo(uint8_t*);
        if(!requestedAudioKey(dst))lanInfo(dst);
        return 64;
    }
    if(kind!=HID_REPORT_TYPE_FEATURE || n<32)return 0;
    portENTER_CRITICAL(&guard);
    memcpy(dst,snapshot,32);
    portEXIT_CRITICAL(&guard);
    return 32;
}
extern "C" void tud_hid_set_report_cb(uint8_t instance,uint8_t id,hid_report_type_t kind,
                                       uint8_t const *src,uint16_t n) {
    if(instance || id || !src || kind!=HID_REPORT_TYPE_FEATURE || n!=32 || !ottoctl::header(src))return;
    if(src[6]==28 && !src[7] && !src[8] && !src[9]){requestAudioKey();return;}
    const bool urgent=src[6]==ottoctl::Stop || src[6]==ottoctl::Mute || src[6]==ottoctl::Cancel;
    uint32_t now=millis();
    portENTER_CRITICAL(&guard);
    // A host can stop but cannot request frames, inject a target or enable the camera.
    if(src[6]!=25 && !(src[6]==24 && src[7]) && (!hasPacket || urgent)) {memcpy(pending,src,32);arrival=now;hasPacket=true;}
    portEXIT_CRITICAL(&guard);
}

void bodyEmergency(){trip.store(true);}
const ottoctl::View &bodyView(){return ctl.v;}

bool bodyService(uint32_t now,bool ok,bool muted,bool streaming,bool pressed,bool hostMute,uint8_t fault) {
    uint8_t request[32]{},report[32]{};
    uint32_t received=0;
    LocalPoint point{0,0,-1,0,0};
    bool packet;
    portENTER_CRITICAL(&guard);
    packet=hasPacket;
    if(packet){memcpy(request,pending,32);received=arrival;hasPacket=false;}
    portEXIT_CRITICAL(&guard);
    const bool lost=trip.exchange(false);
    if(lost)ctl.halt(now,ctl.v.phase==ottoctl::Idle ? ctl.result : uint8_t(ottoctl::ABORTED));
    if(!ok)attention.off();
    if(lost)attention.off();
    if(packet && !lost && int32_t(now-received)<300)
        ctl.command(request,now,ok,muted,streaming,pressed);
    localCamera(ok && attention.on,now,&point);
    if(attention.on && localFault)attention.off();
    if(attention.on && point.w>=0){
        lastPoint=point;
        attention.input(now,point.x,point.y,point.w);
    }
    if(!attention.on)lastPoint={};
    bool consumed=ctl.tick(now,ok,muted,streaming,pressed);
    if(ctl.muteRequest){ctl.muteRequest=false;linkRequireMute();}
    if(trip.load() && ctl.v.driven)ctl.halt(now);
    apply(now);
    if(!attention.on)localCamera(false,now,nullptr);
    ctl.report(report,ok,muted,streaming&&!muted,hostMute,fault);
    portENTER_CRITICAL(&guard);
    memcpy(snapshot,report,32);
    memcpy(published.report,report,32);
    published.x=attention.has?attention.x:0;
    published.y=attention.has?attention.y:0;
    published.width=attention.has?attention.size:0;
    published.people=attention.has?lastPoint.people:0;
    published.scanTime=lastPoint.elapsed;
    published.found=attention.has;
    portEXIT_CRITICAL(&guard);
    return consumed;
}

void deskSnapshot(DeskState &s){
    portENTER_CRITICAL(&guard);s=published;portEXIT_CRITICAL(&guard);
}
bool deskCommand(uint8_t op,uint8_t a,uint8_t b,uint8_t c){
    if(op!=1 && op!=2 && op!=3 && op!=5 && op!=16 && op!=17 &&
       op!=20 && op!=21 && op!=23 && op!=24)return false;
    uint32_t stamp=millis();
    portENTER_CRITICAL(&guard);
    bool ok=!hasPacket || op==2;
    if(ok){
        unsigned id=1+((snapshot[4]+256u*snapshot[5])%65535);
        uint8_t cmd[32]={'O','T','C','6',uint8_t(id),uint8_t(id>>8),op,a,b,c};
        cmd[31]=ottoctl::checksum(cmd);
        memcpy(pending,cmd,32);arrival=stamp;hasPacket=true;
    }
    portEXIT_CRITICAL(&guard);
    return ok;
}
