#pragma once
#include <stdint.h>
// A stored profile starts directly in station mode. No setup AP until loss,
// failed association, or explicit physical/web recovery. DHCP is sufficient.
struct StationMode {
    enum Mode : uint8_t {Dual=0, Home=3, Recover=4};
    enum Change {None,DisableHotspot,RestoreHotspot};
    Mode mode=Dual;
    bool manual=false,seen=false;
    uint32_t lastGood=0;
    void start(bool saved,uint32_t now){
        mode=saved?Home:Dual;
        lastGood=now;seen=manual=false;
    }
    Change tick(uint32_t now,bool joined,bool changeNetwork,bool restore,bool safe){
        if(restore)manual=true;
        else if(changeNetwork)manual=false;
        if(mode==Home){
            if(joined){seen=true;lastGood=now;}
            if(restore||(!joined&&now-lastGood>=(seen?12000u:30000u)))mode=Recover;
        }
        if(mode==Recover)return RestoreHotspot;
        if(mode==Dual&&joined&&!manual&&safe){
            mode=Home;seen=true;lastGood=now;
            return DisableHotspot;
        }
        return None;
    }
};
