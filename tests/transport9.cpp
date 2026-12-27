#include <cstdint>
#include <cstring>
#include <cassert>
#include <iostream>
#include <string>
#include "../firmware/OttoBody/channel9.h"

void readBlock(std::string &hex,uint8_t *dst,size_t count){
    assert(hex.size()==2*count);
    for(size_t i=0;i<count;i++)dst[i]=std::stoi(hex.substr(2*i,2),nullptr,16);
}
int main(){
    Channel9 wire;
    uint8_t salt[32]{},code[40]{};
    for(int i=0;i<32;i++)salt[i]=i;
    for(int i=0;i<40;i++)code[i]='0'+(i%10);
    assert(wire.derive(code,salt));
    for(unsigned i=0;i<10;i++){
        std::string a,b;std::cin>>a>>b;
        uint8_t down[336]{},expected[336]{},plain[320]{},result[336]{};
        size_t n=i?320:4;
        readBlock(a,down,n+16);readBlock(b,expected,n+16);
        assert(!wire.open(down,n,plain));
        assert(wire.open(down,n+16,plain));
        assert(wire.seal(plain,n,result));
        assert(!memcmp(result,expected,n+16));
        assert(!wire.open(down,n+16,plain));
    }
    std::cout<<"Browser and firmware interoperable, both directions, 10 vectors."<<std::endl;
}
