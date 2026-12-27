#include "../firmware/OttoBody/detect.h"
#include <fstream>
#include <cassert>
#include <vector>
#include <iostream>

int main(int argc,char **argv){
    using namespace eyes;
    assert(argc==2 || argc==3);
    std::vector<unsigned char> model(239632),raw(800*600*2),gray(W*H);
    std::ifstream file(argv[1],std::ios::binary);
    assert(file.read((char*)model.data(),model.size()));
    auto keep=[](){return true;};
    assert(!sample(gray.data(),raw.data(),raw.size()-2));
    assert(sample(gray.data(),raw.data(),raw.size()));
    assert(search(model.data(),gray.data(),keep).count==0);
    for(int y=0;y<5;y++) for(int x=0;x<5;x++) {
        raw[(y*800+x)*2]=raw[(y*800+x)*2+1]=255;
    }
    assert(sample(gray.data(),raw.data(),raw.size()));
    assert(gray[119]>240 && gray[118]==0 && gray[0]==0 && gray.back()==0);
    assert(search(model.data(),gray.data(),[](){return false;}).count==0);
    for(auto &p:gray)p=uint8_t(rand()%256);
    auto noise=search(model.data(),gray.data(),keep);
    assert(noise.x>=0 && noise.x<W && noise.y>=0 && noise.y<H);
    Filter f;
    assert(!f.smooth({60,80,36,1}).count);
    auto t=f.smooth({60,80,36,1});
    assert(t.x==100 && t.y==100 && t.w==30 && t.count==1);
    assert(!f.smooth({}).count && !f.smooth({60,80,36,1}).count);
    assert(f.smooth({60,80,36,2}).w==130);
    assert(!f.smooth({10,80,36,1}).count);
    if(argc==3){
        std::ifstream input(argv[2],std::ios::binary);
        assert(input.read((char*)gray.data(),gray.size()));
        auto face=search(model.data(),gray.data(),keep);
        std::cout<<face.x<<' '<<face.y<<' '<<face.w<<' '<<face.count<<std::endl;
        assert(face.count);
    }
}
