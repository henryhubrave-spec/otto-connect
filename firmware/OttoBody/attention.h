#pragma once
#include <stdint.h>

// Normalized image coordinates. No pixels, identities or features in the
// interaction state. Negative x is the left of the rendered face.
struct Attention {
    bool on=false,has=false,single=false;
    int x=0,y=0,size=0,lookX=0,lookY=0,headX=0,headY=0;
    uint32_t heartbeat=0,seen=0,acquired=0,started=0,drawn=0;
    int edge=0;
    uint32_t edgeAt=0;
    bool centered=false;
    void off(){*this={};}
    void open(uint32_t now){off();on=true;started=heartbeat=now;}
    void input(uint32_t now,int u,int v,int width){
        if(!on || u<0 || v<0 || u>200 || v>200 || width<0 || width>200)return;
        heartbeat=now;
        if(!width){single=false;edge=0;return;}
        if(!has || now-seen>520){acquired=now;centered=false;edge=0;}
        seen=now;has=true;
        x=u-100;y=v-100;
        single=width<=100;size=width>100?width-100:width;
        int side=(single && size>=12 && size<=68 && y>=-65 && y<=65)?
                 (x<=-55?-1:x>=55?1:0):0;
        if(side!=edge){edge=side;edgeAt=now;}
        if(!single || size<12 || size>68)centered=false;
        else if(x>=-25 && x<=25)centered=true;
    }
    static int easeTo(int v,int goal,int speed){
        const int d=goal-v;
        return v+(d>speed?speed:d< -speed?-speed:d);
    }
    void tick(uint32_t now){
        if(!on)return;
        if(now-heartbeat>2200 || now-started>=1800000){off();return;}
        if(now-seen>520){has=single=centered=false;edge=0;}
        if(now-drawn<27)return;
        drawn=now;
        lookX=easeTo(lookX,has?x*12/100:0,3);
        lookY=easeTo(lookY,has?y*8/100:0,2);
        bool settle=has && now-acquired>150;
        headX=easeTo(headX,settle?x*17/100:0,1);
        headY=easeTo(headY,settle?y*9/100:0,1);
    }
    int turn(uint32_t now)const{
        return on && has && single && centered && now-seen<300 && now-edgeAt>=950 ? edge:0;
    }
};
inline Attention attention;
