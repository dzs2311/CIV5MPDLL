#include "../../../src/extras/units/srv_river_placement.h"
#include "../../../src/extras/units/srv_river_probe.h"
#include <cstdio>
#include <limits>
using namespace river_placement;
static bool nearVec(Vec a, Vec b) {
    return std::fabs(a.x-b.x)<0.0001f && std::fabs(a.y-b.y)<0.0001f && std::fabs(a.z-b.z)<0.0001f;
}
#define CHECK(x) do { if(!(x)) { std::printf("failed line %d\n",__LINE__); return 1; } } while(false)
int main() {
    using namespace SrvFeed;
    Batch batch;
    batch.unitTableGen=7;
    UnitRecord boat{};
    boat.owner=1; boat.id=13; boat.flags=kUnitFlagVisible;
    UnitRecord land=boat;
    land.owner=2; land.domain=2;
    Event pos{};
    pos.kind=kUiMirror; pos.flags=6; pos.plot=1; pos.a[0]=13;
    batch.events.push_back(pos);
    pos.plot=2;
    batch.events.push_back(pos);
    auto river=[](int32_t plot){return plot==0;};
    auto anchor=[](int32_t plot){return plot==0;};
    auto stats=probePositions(batch,{boat,land},7,river,anchor);
    CHECK(stats.samples==2 && stats.boats==1 && stats.river==1 && stats.unknown==0);
    CHECK(probePositions(batch,{land},7,river,anchor).unknown==1);
    CHECK(probePositions(batch,{boat,land},8,river,anchor).ambiguous==2);
    land.flags|=kUnitFlagEmbarked;
    CHECK(probePositions(batch,{boat,land},7,river,anchor).boats==2);
    Batch idle;
    idle.unitTableGen=7;
    auto parked=probePositions(idle,{boat,land},7,river,anchor);
    CHECK(parked.samples==0 && parked.riverUnits==2 && parked.withAnchor==2 && parked.stacked==2);
    CHECK(probePositions(idle,{boat,land},8,river,anchor).riverUnits==0);
    CHECK(probePositions(idle,{boat,boat},7,river,anchor).riverUnits==0);
    parked=probePositions(idle,{boat},7,river,[](int32_t){return false;});
    CHECK(parked.riverUnits==1 && parked.withAnchor==0 && parked.stacked==0);
    boat.flags|=kUnitFlagInvisible;
    CHECK(probePositions(batch,{boat,land},7,river,anchor).boats==1);
    Event swap{};
    swap.kind=kUnitEmbark; swap.a[0]=2; swap.a[1]=13;
    batch.events.push_back(swap);
    stats=probePositions(batch,{boat,land},7,river,anchor);
    CHECK(stats.ambiguous==1 && stats.boats==0);
    batch.events.back().kind=kOverflow;
    CHECK(probePositions(batch,{boat,land},7,river,anchor).ambiguous==2);
    batch.events.pop_back();
    batch.events.back().turn=1;
    CHECK(probePositions(batch,{boat,land},7,river,anchor).arrivals==1);
    NativeSample u;
    Correction c;
    u.root={100,200,2};
    u.dock={112,208,6};
    u.yaw=0;
    u.berthYaw=1.570796327f;
    u.scale=beamScale(32,0.7f);
    u.matched=u.visible=u.alive=u.boat=u.anchored=true;
    for(const char* art : {"ART_DEF_UNIT_GALLEY","ART_DEF_UNIT_GALLEON",
                           "ART_DEF_UNIT_TRANSPORT","ART_DEF_UNIT_U_POLYNESIAN_WAR_CANOE",
                           "ART_DEF_UNIT_U_DANISH_LONGBOAT"}) {
        NativeSample ship=u;
        auto plan=[&](unsigned mask) { return nativeTransport(ship,true,art,2,mask,true); };
        ship.anchored=false;
        CHECK(plan(3).show==3);
        ship.walking=ship.anchored=true;
        CHECK(plan(3).show==1 && plan(3).centerSurvivor);
        ship.walking=false;
        CHECK(plan(2).show==2 && plan(2).centerSurvivor);
        CHECK(plan(1).show==1 && plan(0).show==0 && !plan(0).centerSurvivor);
        CHECK(nativeTransport(ship,false,art,2,3,true).show==3);
        CHECK(nativeTransport(ship,true,art,2,3,false).show==3);
        CHECK(nativeTransport(ship,true,art,3,7,true).show==7);
        ship.fighting=true;
        CHECK(plan(3).show==3 && !plan(3).centerSurvivor);
        ship.fighting=false;
        CHECK(plan(3).show==1);
        ship.anchored=false;
        CHECK(plan(3).show==3 && plan(2).show==2);
    }
    CHECK(nativeCorrection(u,c));
    CHECK(nearVec(c.point(u.root),u.dock));
    CHECK(nearVec(c.point({104,200,4}),{112,210,7}));
    CHECK(nearVec(c.vector({0,2,0}),{-1,0,0}));
    u.walking=true;
    u.waterZ=9;
    CHECK(nativeCorrection(u,c));
    CHECK(nearVec(c.point({104,200,4}),{102,200,10}));
    for(bool* flag : {&u.matched,&u.visible,&u.alive,&u.boat,&u.anchored,&u.fighting}) {
        CHECK(nativeCorrection(u,c));
        *flag=!*flag;
        CHECK(!nativeCorrection(u,c));
        CHECK(nearVec(c.point(u.root),u.root));
        *flag=!*flag;
    }
    u.waterZ=std::numeric_limits<float>::quiet_NaN();
    CHECK(!nativeCorrection(u,c));
    u.walking=false;
    u.scale=0;
    CHECK(!nativeCorrection(u,c));
    CHECK(beamScale(8,0.5f)==1 && beamScale(0,0.7f)==0.7f);
    CHECK(dockYaw(0,7,1)==0 && dockYaw(0,1,1)>3);
    CHECK(!transport("ART_DEF_UNIT_FRIGATE"));
    CHECK(std::string(transport("ART_DEF_UNIT_GALLEY"))=="ART_DEF_UNIT_SP_RIVER_TRANSPORT_GALLEY");
    std::puts("river placement PASS");
}
