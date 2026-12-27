#include "../firmware/OttoBody/station_mode.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
int main(){
    for(uint32_t clock: {0u,0xfffffff0u}){
        StationMode m;
        m.start(true,clock);
        assert(m.mode==m.Home);
        assert(m.tick(clock+29999,false,false,false,true)==m.None);
        assert(m.tick(clock+30000,false,false,false,true)==m.RestoreHotspot);
        m.mode=m.Dual;
        assert(m.tick(clock+31500,true,false,false,true)==m.DisableHotspot);
        assert(m.tick(clock+43499,false,false,false,true)==m.None);
        assert(m.tick(clock+43500,false,false,false,true)==m.RestoreHotspot);
        m.start(false,clock);
        assert(m.mode==m.Dual);
        assert(m.tick(clock+10,true,false,false,false)==m.None);
        assert(m.tick(clock+20,true,false,false,true)==m.DisableHotspot);
        assert(m.tick(clock+120021,true,false,false,true)==m.None);
        assert(m.mode==m.Home);
        assert(m.tick(clock+120022,true,false,true,true)==m.RestoreHotspot);
        m.mode=m.Dual;
        assert(m.tick(clock+120023,true,false,false,true)==m.None);
        assert(m.tick(clock+120024,true,true,false,true)==m.DisableHotspot);
    }
    puts("PASS station-only boot, DHCP auto-switch, AP fallback, manual override and wrap");
}
