#include "effects/srv_facility_effects.h"
#include <cstdio>
using namespace srveffects;
struct Fake {
    int starts=0,stops=0,moves=0;
    bool refuse=false;
    uint32_t facilitySmoke(const float*) { return refuse?0u:uint32_t(++starts); }
    bool propMove(uint32_t,int,int,int,const float*,const float*) { ++moves; return true; }
    bool propStop(uint32_t,int,int,int) { ++stops; return true; }
};
#define CHECK(v) do { if(!(v)) {std::printf("failure at %d\n",__LINE__);return 1;} }while(0)
int main() {
    SmokeMailbox b;
    FacilityEffects fx;
    Fake em;
    SmokePoint p={{10,20,3}};
    b.wanted[smokeKey(p)]=p;
    ++b.serial;
    fx.sync(b,em,0,false);
    CHECK(!em.starts && b.accepted.empty());
    em.refuse=true;
    fx.sync(b,em,10,true);
    CHECK(b.accepted.empty());
    em.refuse=false;
    for(int t=100;t<=60100;t+=1000) {
        ++b.serial;
        fx.sync(b,em,t,true);
        CHECK(b.accepted.size()==1);
    }
    CHECK(em.starts==1 && em.moves==12 && !em.stops);
    b.wanted.clear();
    ++b.serial;
    fx.sync(b,em,60200,true);
    CHECK(em.stops==1 && b.accepted.empty());
    b.wanted[smokeKey(p)]=p;
    ++b.serial;
    fx.sync(b,em,60300,true);
    fx.sync(b,em,65000,true);
    CHECK(em.starts==2 && em.stops==2 && b.accepted.empty());
    ++b.serial;
    fx.sync(b,em,65100,true);
    fx.sync(b,em,65200,false);
    CHECK(em.starts==3 && em.stops==3 && b.accepted.empty());
    puts("Facility smoke lifecycle OK");
}
