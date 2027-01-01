#include "effects/srv_facility_effects.h"
#include <cstdio>
using namespace srveffects;
struct Fake {
    int starts=0,stops=0,moves=0;
    float lastScale=0;
    bool refuse=false;
    uint32_t facilityEffect(const std::string&,const float*,float scale) { lastScale=scale; return refuse?0u:uint32_t(++starts); }
    bool propMove(uint32_t,int,int,int,const float*,const float*) { ++moves; return true; }
    bool propStop(uint32_t,int,int,int) { ++stops; return true; }
};
#define CHECK(v) do { if(!(v)) {std::printf("failure at %d\n",__LINE__);return 1;} }while(0)
int main() {
    auto valid=[](const std::string& n){return n!="unknown";};
    FacilityMailbox b;
    FacilityEffects fx;
    Fake em;
    FacilityPoint p={{10,20,3}};
    b.wanted[facilityKey(p,"ART_DEF_VEFFECT_PILLAGED_SMOKE_01")]=p;
    ++b.serial;
    fx.sync(b,em,0,false,valid);
    CHECK(!em.starts && fx.live.empty());
    em.refuse=true;
    fx.sync(b,em,10,true,valid);
    CHECK(fx.live.empty());
    em.refuse=false;
    for(int t=100;t<=60100;t+=1000) {
        ++b.serial;
        fx.sync(b,em,t,true,valid);
        CHECK(fx.live.size()==1);
    }
    CHECK(em.starts==1 && em.moves==12 && !em.stops);
    b.wanted.clear();
    ++b.serial;
    fx.sync(b,em,60200,true,valid);
    CHECK(em.stops==1 && fx.live.empty());
    b.wanted[facilityKey(p,"ART_DEF_VEFFECT_PILLAGED_SMOKE_01")]=p;
    ++b.serial;
    fx.sync(b,em,60300,true,valid);
    fx.sync(b,em,65000,true,valid);
    CHECK(em.starts==2 && em.stops==2 && fx.live.empty());
    ++b.serial;
    fx.sync(b,em,65100,true,valid);
    fx.sync(b,em,65200,false,valid);
    CHECK(em.starts==3 && em.stops==3 && fx.live.empty());
    b.wanted[facilityKey(p,"ART_DEF_VEFFECT_SECOND")]=p;
    ++b.serial;
    b.wanted[facilityKey(p,"unknown")]=p;
    fx.sync(b,em,65300,true,valid);
    CHECK(em.starts==5 && fx.live.size()==2);
    b.wanted.clear();
    b.wanted[facilityKey(p,"torch",.22f)]=p;
    ++b.serial;
    fx.sync(b,em,65400,true,valid);
    CHECK(em.lastScale==.22f && fx.live.size()==1);
    puts("Facility smoke lifecycle OK");
}
