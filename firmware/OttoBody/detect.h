#pragma once
// Pixel intensity comparisons, Markus et al. (2013). The MIT-licensed
// facefinder parameters are compiled separately. No descriptors or identities.
#include <stdint.h>
#include <string.h>
#include <algorithm>
namespace eyes {
constexpr int W=120,H=160;
struct Target {int x=0,y=0,w=0,count=0;};
inline float real(const uint8_t *p){float x;memcpy(&x,p,4);return x;}
inline float classify(const uint8_t *model,const uint8_t *image,int x,int y,int scale){
    float sum=0,threshold=0;
    auto t=model+16;
    for(int tree=0;tree<468;++tree,t+=512){
        int node=1;
        for(int depth=0;depth<6;++depth){
            const auto *p=reinterpret_cast<const int8_t*>(t+(node-1)*4);
            int a=((256*y+scale*p[0])>>8)*W+((256*x+scale*p[1])>>8);
            int b=((256*y+scale*p[2])>>8)*W+((256*x+scale*p[3])>>8);
            node=node*2+(image[a]<=image[b]);
        }
        sum+=real(t+252+4*(node-64));
        threshold=real(t+508);
        if(sum<=threshold)return 0;
    }
    return sum-threshold;
}
struct Group{float x=0,y=0,w=0,weight=0;int n=0;};
template<class Check>
Target search(const uint8_t *model,const uint8_t *image,Check keep){
    Group g[20]{};
    int used=0;
    constexpr int scales[]={26,31,37,44,52,62,74,88,104,116};
    for(int s:scales){
        if(!keep())return {};
        const int step=std::max(2,s/12);
        const int half=(s+1)/2;
        for(int y=half;y+half<H;y+=step)for(int x=half;x+half<W;x+=step){
            float v=classify(model,image,x,y,s);
            if(v<.35f)continue;
            int k=0;
            for(;k<used;++k){
                float dx=x-g[k].x,dy=y-g[k].y;
                float radius=.20f*(s+g[k].w);
                if(dx*dx+dy*dy<radius*radius)break;
            }
            if(k==20)continue;
            if(k==used)++used;
            auto &a=g[k];a.weight+=v;++a.n;
            a.x+=(x-a.x)*v/a.weight;a.y+=(y-a.y)*v/a.weight;a.w+=(s-a.w)*v/a.weight;
        }
    }
    Target t;
    float best=0;
    for(auto &a:g)if(a.weight>=4.0f && a.n>=2){
        ++t.count;
        if(a.weight>best){
            best=a.weight;t.x=int(a.x+.5f);t.y=int(a.y+.5f);t.w=int(a.w+.5f);
        }
    }
    return t;
}
inline uint8_t luma(const uint8_t *p){
    int v=(p[0]<<8)|p[1];
    return uint8_t((77*(v>>11)+75*((v>>5)&63)+29*(v&31))>>5);
}
// Clockwise 90 degrees. Cover the full SVGA source, trading fine detail for speed.
inline bool sample(uint8_t *out,const uint8_t *src,size_t len){
    if(!src||!out||len!=800*600*2)return false;
    for(int j=0;j<120;++j)for(int i=0;i<160;++i){
        auto p=src+2*((5*j+1)*800+5*i+1);
        out[i*W+119-j]=(luma(p)+luma(p+4)+luma(p+3200)+luma(p+3204)+2)/4;
    }
    return true;
}
struct Filter{
    int x=0,y=0,w=0,hits=0;
    Target smooth(Target t){
        if(!t.count){hits=0;return {};}
        if(!hits||abs(t.x-x)>40||abs(t.y-y)>55){
            x=t.x;y=t.y;w=t.w;hits=1;return {};
        }
        x=(x*2+t.x*3+2)/5;y=(y*2+t.y*3+2)/5;w=(w*2+t.w*3+2)/5;
        return {x*200/W,y*200/H,std::max(1,w*100/W)+(t.count>1?100:0),t.count};
    }
};
}
