#pragma once
#include <stdint.h>
#include <cstring>
#include "score.h"
#include "attention.h"
#include "wide_image.h"

// OTC6. Frames are bounded by the travel physically observed on this boot.
// Joint calibration, complete routine rehearsal and one-shot permission are
// separate operations. Nothing is driven on connection, reset or approval.
namespace ottoctl {
enum Op : uint8_t { Stop=1, Mute=2, Expression=3, Gesture=4, Level=5,
                    Prepare=16, Accept=17, Enable=18, Cancel=19,
                    Rehearse=20, Confirm=21, Permit=22, Talk=23, Camera=24, Aim=25, TurnFollow=26 };
enum Code : uint8_t { OK, BAD, LOCKED, BUSY, UNAVAILABLE, WAIT_KEY, TEST_DONE, ABORTED, IO_ERROR };
enum Face : uint8_t { Normal, Happy, Wink, Love, Think, Surprise, Tender, Sleep, Nod, Shake, Curious, CountFaces };
enum Phase : uint8_t { Idle, Waiting, Holding, Testing, Review, Running, Reenable };
constexpr uint8_t pins[6]={4,7,5,43,6,44};
constexpr int home[6]={45,135,90,90,90,90};
constexpr uint8_t limit[6]={16,16,8,8,6,6};
constexpr uint8_t Rest=0;
constexpr unsigned CountMoves=score::count;
static_assert(CountMoves<=32,"routine bitmap overflow");
struct View {
    uint8_t face=Normal, move=0, phase=Idle, joint=0, level=255, progress=0;
    uint8_t valid=0, enabled=0, driven=0;
    int8_t trims[6]{};
    uint8_t spans[6]{};
    int target[6]{};
};
inline uint8_t checksum(const uint8_t* p){
    uint8_t sum=0;
    for(int i=0;i<31;++i)sum=uint8_t(sum+p[i]);
    return uint8_t(0-sum);
}
inline bool header(const uint8_t* p){
    if(memcmp(p,"OTC6",4)!=0 || !(p[4]|p[5]) || p[31]!=checksum(p))return false;
    for(int i=10;i<31;++i)if(p[i])return false;
    return true;
}
inline int ease(uint32_t t,unsigned duration){
    if(t>=duration)return 1000;
    const unsigned u=t*1000/duration;
    return int((uint64_t(u)*u*(3000-2*u)+500000)/1000000);
}
// Last post-gain audio sample used by the lips. No microphone data here.
struct VoiceSample {uint32_t at=0; bool talking=false; uint8_t accent=0;};
inline VoiceSample playback{};

struct ExpressionFlow {
    uint32_t frame=0,first=0,heard=0,changed=0;
    uint8_t face=Normal,emphasis=0,count=0,beat=0;
    bool speaking=false,ending=false;
    void observe(uint32_t now) {
        if(now-playback.at>=100){*this={};return;}
        if(frame==playback.at)return;
        frame=playback.at;
        if(playback.talking && playback.accent>=3){
            if(!count || now-heard>165){first=now;count=0;emphasis=0;}
            heard=now;
            if(count<20)++count;
            emphasis=uint8_t((int(emphasis)*2+int(playback.accent)+1)/3);
            if(count>=3 && (!speaking || ending)){
                speaking=true;ending=false;changed=now;
                face=(beat++%3==0)?Happy:(emphasis>=9?Curious:Tender);
            }else if(speaking && !ending && now-changed>=(face==Surprise?550u:1050u)){
                uint8_t next;
                if(emphasis>=12 && face!=Surprise && beat%3==1)next=Surprise;
                else if(emphasis>=9)next=face==Happy?Nod:Happy;
                else next=face==Tender?Curious:Tender;
                ++beat;face=next;changed=now;
            }
        }else if(count && now-heard>165){
            count=0;emphasis=0;
        }
        if(speaking && !ending && now-heard>235){
            ending=true;face=Nod;changed=now;
        }
        if(ending && now-changed>440){face=Normal;speaking=ending=false;}
    }
    bool accented(uint32_t now)const{
        return speaking && !ending && count>=5 && now-first>=120 && now-heard<60 &&
               (emphasis>=7 || (count>=10 && emphasis>=4));
    }
};
class Controller {
    uint32_t staged=0,start=0,last=0,faceAt=0,levelAt=0,cool=0,grantAt=0,approved=0;
    uint16_t faceDuration=0;
    uint8_t kind=0,span=0;
    int8_t trim=0;
    bool consume=false,cooling=false,beganLive=false;
    ExpressionFlow flow;
    bool turning=false;
    uint8_t turns=0;
    uint32_t lastTurn=0;
    static constexpr uint32_t bothDirections=(uint32_t(1)<<21)|(uint32_t(1)<<22);
    void trackTurn(uint32_t now,bool down){
        if(down || !attention.on || now-grantAt>=120000 || (v.valid&60)!=60){
            if(down){consume=true;muteRequest=true;}
            halt(now);return;
        }
        if(v.phase==Running){
            if(!attention.has || !attention.single || attention.size>68 || attention.size<12 || now-attention.seen>450){
                halt(now);return;
            }
            advance(now);return;
        }
        if(turns>=3){halt(now,OK);return;}
        int side=attention.turn(now);
        if(!side || now-lastTurn<6000)return;
        uint8_t id=side>0?21:22;
        if(!(approved&(uint32_t(1)<<id)) || (score::tracks[id].mask&~60)){halt(now);return;}
        v.move=id;v.phase=Running;v.progress=0;last=start=now;lastTurn=now;
        ++turns;attention.centered=false;attention.edge=0;
    }
    bool pendingTalk=false,following=false,liveCall=false,returning=false;
    uint32_t callAt=0,lastBeat=0,riseAt=0,fallAt=0,stepAt=0;
    unsigned used=0,side=0,amplitude=0,peakDelta=0;
    void follow(uint32_t now,bool muted,bool streaming,bool down){
        // Authorization never drives outputs. Require a fresh speech onset
        // after the mic is live. One shoulder at a time, no legs or feet.
        if(!liveCall){
            if(now-grantAt>=120000){halt(now);return;}
            // The physical press that opened the mic can still be held.
            // Do not enter a moving state before its first release. Every
            // subsequent press is an immediate stop, even during a pause.
            if(!streaming || muted || down)return;
            liveCall=true;callAt=now;lastBeat=now-5000;used=0;
            flow={};
        }
        if(down||muted||!streaming||now-callAt>=600000||!v.enabled||
                (v.enabled&~3)||(v.valid&v.enabled)!=v.enabled){
            if(down){consume=true;muteRequest=true;}
            halt(now);return;
        }
        if(!v.driven){
            if(used>=80){halt(now,OK);return;}
            const unsigned interval=2800u+((used*827u)%1600u);
            if(now-lastBeat<interval || !flow.accented(now))return;
            side=(used&1u);
            if(!(v.enabled&(1u<<side)))side^=1u;
            if(v.spans[side]!=16){fail(now);return;}
            amplitude=6+unsigned(flow.emphasis)*6/16;
            if(amplitude>12){fail(now);return;}
            returning=false;riseAt=lastBeat=stepAt=now;peakDelta=0;
            ++used;v.phase=Running;
            set(side,home[side]+v.trims[side],0);
            return;
        }
        if(now-stepAt>150 || now-riseAt>1350 || v.driven!=(1u<<side)){halt(now);return;}
        if(now-stepAt<20)return;
        stepAt=now;
        unsigned t=now-riseAt;
        int delta;
        if(!returning){
            delta=int(amplitude)*ease(t,360)/1000;
            if(t>=410 || now-flow.heard>=135 || !flow.speaking){
                returning=true;fallAt=now;
                peakDelta=unsigned(delta);
            }
        }else{
            delta=int(peakDelta)*(1000-ease(now-fallAt,400))/1000;
        }
        int base=home[side]+v.trims[side];
        set(side,base,side?-delta:delta);
        if(returning && now-fallAt>=500 && v.target[side]==base){
            v.driven=0;v.phase=Idle;v.progress=0;
        }
    }
    void idle(){
        turning=false;
        pendingTalk=following=liveCall=false;
        v.phase=Idle; v.move=0; v.joint=0; v.enabled=0; v.driven=0; v.progress=0;
        kind=0; span=0; trim=0; beganLive=false;
    }
    void set(unsigned i,int base,int delta){
        int prev=(v.driven&(1<<i))?v.target[i]:base;
        int d=base+delta-prev;
        if(d>2)d=2;
        if(d< -2)d=-2;
        v.target[i]=prev+d;
        v.driven|=uint8_t(1<<i);
    }
    void advance(uint32_t now){
        const uint32_t elapsed=now-start;
        if(now-last>150){halt(now);return;}
        if(v.driven && now-last<20)return;
        last=now;
        unsigned duration=0;
        if(v.joint){
            const unsigned i=v.joint-1;
            int dir=i==1?-1:1;
            const uint32_t window=i<2?2000:2800;
            duration=window+240;
            int level=0;
            if(elapsed<window){
                unsigned cycle=i<2?window:window/2;
                const unsigned u=elapsed%cycle;
                if(i>=2 && elapsed>=cycle)dir=-1;
                level=ease(u<cycle/2?u:cycle-u,cycle/2);
            }
            set(i,home[i]+trim,dir*level*span/1000);
        }else{
            if(!v.move || v.move>=CountMoves){halt(now,IO_ERROR);return;}
            const auto &track=score::tracks[v.move];
            const unsigned frames=track.count-1;
            duration=frames*track.step+240;
            unsigned n=elapsed/track.step;
            int f=ease(elapsed%track.step,track.step);
            for(unsigned j=0;j<6;++j)if(track.mask&(1<<j)){
                int amount=0;
                if(n<frames){
                    int x=score::poses[track.offset+n][j], y=score::poses[track.offset+n+1][j];
                    amount=(x*(1000-f)+y*f)*v.spans[j]/100000;
                }
                set(j,home[j]+v.trims[j],j==1?-amount:amount);
            }
        }
        if(elapsed<duration){
            v.progress=uint8_t(elapsed*100/duration);
            return;
        }
        for(unsigned i=0;i<6;++i)if(v.driven&(1<<i)){
            const int neutral=home[i]+(v.joint?trim:v.trims[i]);
            if(v.target[i]!=neutral){halt(now);return;}
        }
        cooling=true;cool=now;v.driven=0;
        if(turning){
            v.phase=Idle;v.move=0;v.progress=0;result=OK;
            attention.centered=false;attention.edge=0;lastTurn=now;
            if(turns>=3)idle();
        }else if(v.phase==Testing){
            v.phase=Review;v.progress=100;staged=now;result=TEST_DONE;
        }else {idle();result=OK;}
    }
public:
    View v;
    uint16_t sequence=0;
    uint8_t result=OK;
    bool muteRequest=false;
    void halt(uint32_t now,uint8_t reason=ABORTED){
        if(v.driven){cool=now;cooling=true;}
        idle();flow={};faceDuration=0;v.face=Normal;v.level=255;result=reason;
    }
    void fail(uint32_t now){approved=0;v.valid=0;halt(now,IO_ERROR);}
    uint8_t command(const uint8_t* p,uint32_t now,bool ready,bool muted,bool streaming,bool pressed){
        if(!header(p))return BAD;
        const uint16_t id=p[4]|(uint16_t(p[5])<<8);
        const uint8_t op=p[6],a=p[7],b=p[8],c=p[9];
        if(op==Stop || op==Cancel || op==Mute){
            sequence=id;
            if(op==Mute)muteRequest=true;
            if(op==Stop||op==Mute)attention.off();
            halt(now,OK);return OK;
        }
        if(sequence==id)return result;
        sequence=id;
        if(!ready)return result=UNAVAILABLE;
        if(op!=Prepare && (b||c))return result=BAD;
        if(op==Camera){
            if(a>3)return result=BAD;
            if(!a){
                attention.off();
                if(turning||kind==TurnFollow)halt(now,OK);
            }else{
                if(pressed||v.phase!=Idle||v.enabled||attention.on)return result=BUSY;
                wide::mode=a;
                attention.open(now);
            }
            return result=OK;
        }
        if(op==Expression || op==Level){
            if(v.phase!=Idle && v.phase!=Running)return result=BUSY;
            if(op==Expression){
                if(a>=CountFaces)return result=BAD;
                v.face=a;faceAt=now;faceDuration=a==Wink?1100:(a==Nod||a==Shake?1650:4200);
            }else{
                if(a>100)return result=BAD;
                v.level=a;levelAt=now;
            }
            return result=OK;
        }
        if(op==Accept || op==Confirm){
            if(v.phase!=Review || !muted || streaming || pressed || now-staged>60000)return result=LOCKED;
            if(op==Accept){
                if(kind!=Prepare || !v.joint || a!=v.joint || !span)return result=LOCKED;
                const unsigned i=a-1;
                v.valid|=uint8_t(1<<i);v.trims[i]=trim;v.spans[i]=span;
            }else{
                if(kind!=Rehearse || !a || a!=v.move)return result=LOCKED;
                approved|=uint32_t(1)<<a;
            }
            idle();return result=OK;
        }
        if(following||turning)return result=LOCKED;
        if(v.phase!=Idle||pressed||(cooling && now-cool<700))return result=BUSY;
        if(op==Gesture){
            if(a==0 || a>=CountMoves)return result=BAD;
            const uint8_t wanted=score::tracks[a].mask;
            if(!v.enabled || now-grantAt>=120000 || (v.enabled&wanted)!=wanted ||
               (v.valid&wanted)!=wanted || (v.move?v.move!=a:a>2) || (streaming==muted))return result=LOCKED;
            beganLive=streaming;
            v.enabled=wanted;v.move=a;v.phase=Running;v.progress=0;last=start=now;
            return result=OK;
        }
        if(v.enabled||!muted||streaming)return result=LOCKED;
        if(op==Prepare){
            if(a<1||a>6||int8_t(b)<-12||int8_t(b)>12)return result=BAD;
            const unsigned i=a-1;
            if(c!=4 && c!=limit[i])return result=BAD;
            if(c>4 && (!(v.valid&(1<<i))||v.trims[i]!=int8_t(b)||v.spans[i]<4))return result=LOCKED;
            // Invalidate every older rehearsal involving this exact joint.
            for(unsigned k=1;k<CountMoves;++k)
                if(score::tracks[k].mask&(1<<i))approved&=~(uint32_t(1)<<k);
            v.valid&=uint8_t(~(1<<i));
            trim=int8_t(b);span=c;v.joint=a;
        }else if(op==TurnFollow){
            if(a || !attention.on || !attention.has || !attention.single ||
               (v.valid&60)!=60 || (approved&bothDirections)!=bothDirections)return result=LOCKED;
            for(int i=2;i<6;++i)if(v.spans[i]!=limit[i])return result=LOCKED;
        }else if(op==Talk){
            if(a || (v.valid&3)!=3 || v.spans[0]!=16 || v.spans[1]!=16)return result=LOCKED;
            pendingTalk=true;
        }else if(op==Enable){
            if(a || !(v.valid&3))return result=LOCKED;
        }else if(op==Rehearse || op==Permit){
            if(!a||a>=CountMoves)return result=BAD;
            const uint8_t need=score::tracks[a].mask;
            if((need&v.valid)!=need)return result=LOCKED;
            if(op==Permit && !(approved&(uint32_t(1)<<a)))return result=LOCKED;
            if(op==Rehearse)approved&=~(uint32_t(1)<<a);
            v.move=a;
        }else return result=BAD;
        staged=now;kind=op;v.phase=Waiting;
        return result=WAIT_KEY;
    }
    bool tick(uint32_t now,bool ok,bool muted,bool streaming,bool down){
        if(!down)consume=false;
        attention.tick(now);
        if(!ok)attention.off();
        if(ok&&(v.phase==Idle||v.phase==Running))flow.observe(now);
        else flow={};
        if(now-faceAt>=faceDuration)v.face=flow.face;
        if(now-levelAt>=1800)v.level=255;
        if(cooling && now-cool>=700)cooling=false;
        if(!ok){
            if(v.phase!=Idle || v.enabled || v.driven || v.face || v.level!=255)halt(now);
            return consume;
        }
        if(turning){
            // Release the authorization press before accepting any target.
            if(consume && down && attention.on && now-grantAt<120000)return true;
            trackTurn(now,down);
            return consume;
        }
        if(following){
            follow(now,muted,streaming,down);
            return consume;
        }
        if(v.phase==Idle){
            if(v.enabled && now-grantAt>=120000)idle();
            return consume;
        }
        if(v.phase==Running){
            if(down || (beganLive && (muted||!streaming)) || (!beganLive && (!muted||streaming))){
                if(down){consume=true;muteRequest=true;}
                halt(now);return true;
            }
            advance(now);return consume;
        }
        if(down)consume=true;
        if(!muted || streaming || now-staged>(v.phase==Review?60000u:30000u)){
            halt(now);return true;
        }
        if(v.phase==Waiting && down){start=now;v.phase=Holding;}
        else if(v.phase==Holding){
            if(!down){halt(now);return true;}
            unsigned t=now-start;
            v.progress=uint8_t(t>=1600?100:t/16);
            if(t>=1600){
                if(kind==TurnFollow){
                    if(!attention.on || !attention.has || !attention.single){halt(now);return true;}
                    idle();turning=true;turns=0;v.enabled=60;grantAt=now;lastTurn=now-6000;result=OK;
                    attention.centered=false;attention.edge=0;
                }else if(kind==Talk){
                    idle();following=true;v.enabled=3;grantAt=now;result=OK;
                }else if(kind==Enable||kind==Permit){
                    const uint8_t selection=v.move;
                    const uint8_t mask=kind==Enable?v.valid&3:score::tracks[selection].mask;
                    idle();v.enabled=mask;v.move=selection;grantAt=now;result=OK;
                }else{
                    v.phase=Testing;v.progress=0;last=start=now;
                }
            }
        }else if(v.phase==Testing){
            if(!down)halt(now);
            else advance(now);
        }
        return true;
    }
    void report(uint8_t* o,bool ready,bool muted,bool listening,bool hostMute,uint8_t fault)const{
        memset(o,0,32);memcpy(o,"OTC6",4);
        o[4]=uint8_t(sequence);o[5]=uint8_t(sequence>>8);o[6]=result;
        o[7]=(attention.on?128:0)|(ready?1:0)|(muted?2:0)|(listening?4:0)|(hostMute?8:0)|(fault?16:0)|(following?32:0)|(pendingTalk?64:0);
        o[8]=v.face;o[9]=v.move;o[10]=v.phase;o[11]=v.joint;
        o[12]=v.valid;o[13]=v.enabled;o[14]=v.driven;o[15]=v.level;
        for(unsigned i=0;i<6;++i){o[16+i]=uint8_t(v.trims[i]);o[22+i]=v.spans[i];}
        o[28]=v.progress|(turning?128:0);o[29]=fault;o[30]=6;o[31]=checksum(o);
    }
};
}
