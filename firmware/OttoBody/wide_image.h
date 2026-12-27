#pragma once
#include <stdint.h>
#include <stddef.h>

namespace wide {
inline uint8_t mode=1; // Written and read only on the body control task.
constexpr unsigned width=320, height=240, bytes=2*width*height;
constexpr unsigned sourceWidth(unsigned m){return m==1?800:m==2?320:m==3?640:0;}

// RGB565 in camera byte order. Each output cell covers the entire source
// interval between adjacent boundaries. The very last column and row count.
inline bool reduce(const uint8_t *src,size_t len,unsigned w,unsigned h,uint8_t *dst,size_t cap){
    if(!src||!dst||src==dst||cap<bytes||!((w==800&&h==600)||(w==640&&h==480))||len!=2*w*h)return false;
    for(unsigned y=0;y<height;++y){
        unsigned y0=y*h/height,y1=(y+1)*h/height;
        for(unsigned x=0;x<width;++x){
            unsigned x0=x*w/width,x1=(x+1)*w/width;
            unsigned r=0,g=0,b=0,n=(x1-x0)*(y1-y0);
            for(unsigned j=y0;j<y1;++j){
                const auto *p=src+2*(j*w+x0);
                for(unsigned i=x0;i<x1;++i,p+=2){
                    unsigned rgb=(unsigned(p[0])<<8)|p[1];
                    r+=rgb>>11;g+=(rgb>>5)&63;b+=rgb&31;
                }
            }
            const unsigned v=(((r+n/2)/n)<<11)|(((g+n/2)/n)<<5)|((b+n/2)/n);
            *dst++=uint8_t(v>>8);*dst++=uint8_t(v);
        }
    }
    return true;
}
}
