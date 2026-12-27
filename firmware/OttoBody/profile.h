#pragma once
#include <esp_flash.h>
#include <esp_random.h>
#include <mbedtls/gcm.h>
#include <cstring>
// Private to this checked Otto Cam layout. The service installer must first
// verify that both sectors between phy_init and OTA0 are blank. Keep stock
// NVS and all app slots unchanged. This is NOT protection from a flash dump.
namespace profile {
struct Wifi {char ssid[33];char key[64];};
inline void wipe(void* p,size_t n){volatile uint8_t* b=(volatile uint8_t*)p;while(n--)*b++=0;}
struct Record {
    char tag[8];
    uint32_t id;
    uint8_t key[32],iv[12],cipher[sizeof(Wifi)],mac[16];
};
static constexpr uint32_t sector[2]={0x10000,0x11000};
static constexpr char tag[]="OTW0800";
inline bool sane(const Wifi& w){
    size_t n=strnlen(w.ssid,33),k=strnlen(w.key,64);
    return n&&n<=32&&k>=8&&k<=63&&!strchr(w.ssid,'\n')&&!strchr(w.key,'\n');
}
inline bool crypt(Record& r,Wifi& w,bool writing){
    mbedtls_gcm_context c;
    mbedtls_gcm_init(&c);
    int rc=mbedtls_gcm_setkey(&c,MBEDTLS_CIPHER_ID_AES,r.key,256);
    auto aad=(const unsigned char*)&r;
    auto data=(unsigned char*)&w;
    if(!rc){
        if(writing)rc=mbedtls_gcm_crypt_and_tag(&c,MBEDTLS_GCM_ENCRYPT,sizeof(w),r.iv,12,aad,12,data,r.cipher,16,r.mac);
        else rc=mbedtls_gcm_auth_decrypt(&c,sizeof(w),r.iv,12,aad,12,r.mac,16,r.cipher,data);
    }
    mbedtls_gcm_free(&c);return rc==0;
}
inline bool read(int i,Wifi &w,uint32_t &id){
    Record r{};
    bool ok=esp_flash_read(nullptr,&r,sector[i],sizeof r)==ESP_OK &&
            !memcmp(r.tag,tag,sizeof tag)&&crypt(r,w,false)&&sane(w);
    if(ok)id=r.id;else wipe(&w,sizeof w);
    wipe(&r,sizeof r);return ok;
}
inline int load(Wifi &out,uint32_t &id){
    int best=-1;id=0;Wifi w{};
    for(int i=0;i<2;i++){
        uint32_t now=0;
        if(read(i,w,now)&&(best<0||now>id)){id=now;out=w;best=i;}
        wipe(&w,sizeof w);
    }
    return best;
}
inline bool empty(int i){
    uint32_t data[64];
    for(unsigned k=0;k<4096;k+=sizeof data){
        if(esp_flash_read(nullptr,data,sector[i]+k,sizeof data)!=ESP_OK)return false;
        for(auto v:data)if(v!=0xffffffffU)return false;
    }
    return true;
}
inline bool remove(int i){
    if(empty(i))return true;
    char header[8]{};
    // Unknown data never belongs to this application.
    if(esp_flash_read(nullptr,header,sector[i],8)!=ESP_OK||memcmp(header,tag,8))return false;
    return esp_flash_erase_region(nullptr,sector[i],4096)==ESP_OK&&empty(i);
}
inline bool forget(){bool a=remove(0);bool b=remove(1);return a&&b;}
inline bool save(Wifi &w){
    if(!sane(w))return false;
    Wifi old{};uint32_t id=0;
    int prev=load(old,id);
    bool same=prev>=0&&!strcmp(w.ssid,old.ssid)&&!strcmp(w.key,old.key);
    wipe(&old,sizeof old);
    int next=prev==0?1:0;
    if(id==UINT32_MAX||!remove(next))return false;
    if(same)return true;
    Record r{};
    memcpy(r.tag,tag,8);r.id=id+1;
    esp_fill_random(r.key,32);esp_fill_random(r.iv,12);
    uint32_t actual=0;
    bool ok=crypt(r,w,true)&&esp_flash_write(nullptr,&r,sector[next],sizeof r)==ESP_OK&&
        read(next,old,actual)&&actual==id+1&&!strcmp(w.ssid,old.ssid)&&!strcmp(w.key,old.key);
    wipe(&old,sizeof old);wipe(&r,sizeof r);
    if(ok&&prev>=0)ok=remove(prev);
    return ok;
}
}
