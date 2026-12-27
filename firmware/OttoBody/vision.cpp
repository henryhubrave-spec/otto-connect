// On-device inference only. The camera buffer never enters a transport.
#include <Arduino.h>
#include <esp_camera.h>
#include "local_link.h"
#include "detect.h"
#include "local_assets.h"
std::atomic<unsigned> localFrames{0}, localFault{0};
std::atomic<bool> mirrorView{false};
namespace {
std::atomic<bool> want{false};
std::atomic<unsigned> epoch{0};
TaskHandle_t task=nullptr;
portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
LocalPoint latest{};
bool fresh=false;
bool init(){
    camera_config_t c{};
    c.pin_pwdn=-1;c.pin_reset=-1;c.pin_xclk=3;
    c.pin_sccb_sda=15;c.pin_sccb_scl=16;
    c.pin_d0=12;c.pin_d1=14;c.pin_d2=21;c.pin_d3=13;
    c.pin_d4=11;c.pin_d5=9;c.pin_d6=46;c.pin_d7=8;
    c.pin_vsync=17;c.pin_href=18;c.pin_pclk=10;
    c.xclk_freq_hz=16000000;c.ledc_timer=LEDC_TIMER_3;c.ledc_channel=LEDC_CHANNEL_7;
    c.pixel_format=PIXFORMAT_RGB565;c.frame_size=FRAMESIZE_SVGA;
    c.fb_count=1;c.grab_mode=CAMERA_GRAB_WHEN_EMPTY;
    c.fb_location=CAMERA_FB_IN_PSRAM;c.jpeg_quality=18;
    if(esp_camera_init(&c)!=ESP_OK)return false;
    auto *s=esp_camera_sensor_get();
    if(!s){esp_camera_deinit();return false;}
    s->set_vflip(s,1);s->set_hmirror(s,1);
    return true;
}
void worker(void*){
    for(;;){
        if(!want){delay(60);continue;}
        const unsigned token=epoch.load();
        auto active=[&](){return want.load() && epoch.load()==token;};
        auto *gray=(uint8_t*)heap_caps_malloc(eyes::W*eyes::H,MALLOC_CAP_8BIT|MALLOC_CAP_INTERNAL);
        if(!gray)gray=(uint8_t*)ps_malloc(eyes::W*eyes::H);
        if(!gray||!init()){
            if(active())localFault=1;
            if(gray)free(gray);
            while(active())delay(30);
            continue;
        }
        eyes::Filter filter;
        while(active()){
            const uint32_t start=millis();
            auto fb=esp_camera_fb_get();
            bool valid=fb && fb->width==800 && fb->height==600 && fb->format==PIXFORMAT_RGB565 &&
                eyes::sample(gray,fb->buf,fb->len);
            if(fb)esp_camera_fb_return(fb);
            if(!valid){if(active())localFault=2;break;}
            auto t=filter.smooth(eyes::search(localCascade,gray,active));
            if(!active())break;
            uint32_t dt=millis()-start;
            if(mirrorView && t.w)t.x=200-t.x;
            portENTER_CRITICAL(&guard);
            if(active()){latest={t.x,t.y,t.w,t.count,dt};fresh=true;++localFrames;}
            portEXIT_CRITICAL(&guard);
            delay(dt<120?120-dt:8);
        }
        esp_camera_deinit();
        memset(gray,0,eyes::W*eyes::H);free(gray);
        if(localFault)while(active())delay(20);
    }
}
}
void localCamera(bool on,uint32_t,LocalPoint *p){
    if(!on){
        if(want.exchange(false))++epoch;
        return;
    }
    if(!want){
        localFrames=localFault=0;
        if(!task && xTaskCreatePinnedToCore(worker,"localface",8192,nullptr,1,&task,0)!=pdPASS){
            localFault=3;return;
        }
        portENTER_CRITICAL(&guard);fresh=false;want=true;portEXIT_CRITICAL(&guard);
    }
    portENTER_CRITICAL(&guard);
    if(fresh){*p=latest;fresh=false;}
    portEXIT_CRITICAL(&guard);
}
