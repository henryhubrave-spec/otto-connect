#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
// Only the control AP runs a DNS endpoint. Answer known captive-network checks
// and our own setup name. Do not forward queries or retain client information.
namespace portal {
inline bool local(const char *name){
    static const char* const probes[]={
        "otto.setup","captive.apple.com","www.apple.com","www.appleiphonecell.com",
        "connectivitycheck.gstatic.com","connectivitycheck.android.com","clients3.google.com",
        "www.google.com","www.msftconnecttest.com","ipv6.msftconnecttest.com","www.msftncsi.com",
        "connect.rom.miui.com","connectivitycheck.platform.hicloud.com","detectportal.firefox.com",
        "nmcheck.gnome.org","connectivity-check.ubuntu.com","www.gstatic.com","connectivitycheck.cbg-app.huawei.com"
    };
    for(const char *v:probes)if(!strcmp(v,name))return true;
    return false;
}
inline size_t answer(uint8_t *pkt,size_t n,size_t cap){
    if(!pkt||n<17||n>cap||(pkt[2]&0xf8)||pkt[4]||pkt[5]!=1||pkt[6]||pkt[7]||pkt[8]||pkt[9])return 0;
    char name[254]{};
    size_t i=12,j=0;
    while(i<n&&pkt[i]){
        size_t count=pkt[i++];
        if(count>63||i+count>=n||j+count+1>=sizeof(name))return 0;
        if(j)name[j++]='.';
        while(count--){
            uint8_t c=pkt[i++];
            if(c==0||c=='.')return 0;
            name[j++]=char(c>='A'&&c<='Z'?c+32:c);
        }
    }
    if(!j||i+5>n||pkt[i+3]||pkt[i+4]!=1)return 0;
    bool allowed=local(name),v4=!pkt[i+1]&&pkt[i+2]==1;
    size_t end=i+5;
    const uint8_t record[]={0xc0,12,0,1,0,1,0,0,0,2,0,4,192,168,57,1};
    if(end+sizeof(record)>cap)return 0;
    pkt[2]=uint8_t(0x84|(pkt[2]&1));pkt[3]=allowed?0:3;
    pkt[10]=pkt[11]=0;
    if(!allowed||!v4)return end;
    pkt[7]=1;
    memcpy(pkt+end,record,sizeof(record));return end+sizeof(record);
}
}
