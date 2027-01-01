// Link srv_feed.cpp and srv_units_seed.cpp. No graphics device or game needed.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define SRV_REMOTE_UI_RECORD_ONLY
#include "../../../src/remote/srv_remote.h"
#include "../../../src/extras/units/srv_river_probe.h"
#include "../../../src/extras/units/srv_river_art_probe.h"
#include "../../../src/extras/units/srv_river_binding.h"
#include "../../../src/extras/units/srv_river_motion.h"
#include <cstdio>

#define CHECK(c) do { if(!(c)) { std::printf("failed line %d\n",__LINE__); return 1; } } while(false)
int main()
{
    using namespace SrvFeed;
    namespace ui = SrvRemote::UiRec;
    SetEnabled(true);
    SetUnitsEnabled(true);
    Batch batch;
    {
        Batch b;
        river_placement::Motion motion;
        bool walking=false;
        Event e{};
        e.kind=kUnitMoved; e.a[0]=1; e.a[1]=23;
        b.events.push_back(e);
        motion.update(b,100);
        CHECK(motion.allow(1,23,101,walking) && walking);
        CombatRecord c{};
        c.attackerOwner=1; c.attackerUnit=23; c.defenderOwner=2; c.defenderUnit=23;
        b.events.clear(); b.combats.push_back(c); motion.update(b,200);
        CHECK(!motion.allow(1,23,201,walking) && !motion.allow(2,23,201,walking));
        CHECK(motion.allow(3,23,201,walking) && !walking);
        CHECK(motion.allow(2,23,15201,walking) && !walking);
        b.combats.clear(); e.kind=kOverflow; b.events.push_back(e); motion.update(b,16000);
        CHECK(!motion.allow(3,23,16001,walking));
    }
    for(int player : {1,2}) {
        UnitRecord u{};
        u.owner=static_cast<int8_t>(player);
        u.id=23;
        u.plot=9;
        u.domain=player==1 ? 0 : 2;
        u.flags=kUnitFlagVisible;
        Event create{};
        create.kind=kUnitCreated;
        create.plot=u.plot;
        create.a[0]=player;
        create.a[1]=u.id;
        CHECK(PushUnit(create,&u,UnitOp::kUpsert));
    }
    CHECK(Drain(batch));
    std::vector<UnitRecord> units;
    uint32_t gen=0;
    river_placement::ArtProbe art;
    double clock=0;
    auto read=[&] {
        CopyUnits(units,gen);
        art.consume(batch,units,gen,++clock);
        auto river=[](int32_t p){return p==9;};
        return river_placement::probePositions(batch,units,gen,river,river);
    };
    CHECK(read().riverUnits==0); // creation batch is ambiguous
    CHECK(units.size()==2);
    UnitRecord first=units[0], other=units[1];
    uint32_t slot=0, second=0;
    CHECK(art.lookup(first,gen,slot) && art.lookup(other,gen,second) && slot!=second);
    CHECK(!art.uncertainOrder());
    auto position=[](unsigned player,bool arrived) {
        ui::Fields wire{};
        wire.kind=ui::kKindUnitPosition;
        wire.flags=(player<<ui::kPosPlayerShift) | (arrived ? ui::kPosArrival : 0u);
        wire.a[0]=23;
        Push(ui::ToEvent(wire));
    };
    position(1,false);
    position(2,false);
    position(1,true);
    CHECK(Drain(batch));
    const auto p=read();
    CHECK(p.samples==3 && p.river==1 && p.arrivals==1 && p.withAnchor==1);
    Drain(batch);
    CHECK(read().withAnchor==1 && batch.events.empty());
    Event swap{};
    swap.kind=kUnitEmbark;
    swap.a[0]=first.owner;
    swap.a[1]=first.id;
    swap.a[2]=1;
    first.flags|=kUnitFlagEmbarked;
    CHECK(PushUnit(swap,&first,UnitOp::kUpsert) && Drain(batch));
    read();
    {
        using namespace river_placement;
        const auto& u=units.front();
        CHECK(u.id==23 && u.owner==1 && u.seq);
        RiverUpload upload{12,8,std::vector<float>(392*3,0),{{2,0,1}}}, output{};
        std::vector<NativeLink> links={{12,61,gen,u.seq,1,23},{12,62,gen,other.seq,2,23}};
        std::vector<NativePart> tags={{{12,8,2},61,1,0,1},{{12,8,0},62,0,0,1},{{12,8,1},61,0,0,1}};
        std::vector<FigurePart> parts;
        auto bind=[&](){return bindTransport(upload,u,gen,links,tags,3,1,parts);};
        CHECK(bind() && parts.size()==2);
        NativeSample sample;
        sample.visible=sample.alive=sample.boat=sample.matched=sample.anchored=true;
        sample.dock={11,4,3};
        CHECK(prepareTransport(upload,output,sample,u.owner,u.id,true,"ART_DEF_UNIT_GALLEY",
                               2,3,true,{},1,parts));
        CHECK((output.draws[0]==std::vector<unsigned>{0,1}));
        CHECK(output.palette[11]==0 && output.palette[392+11]==11);
        links[1].handle=61; CHECK(!bind() && parts.empty()); links[1].handle=62;
        ++links[0].sequence; CHECK(!bind()); --links[0].sequence;
        ++links[0].generation; CHECK(!bind()); --links[0].generation;
        tags[1].key.slot=1; CHECK(!bind()); tags[1].key.slot=0;
        tags[0].member=0; CHECK(!bind()); tags[0].member=1;
        tags.clear(); CHECK(!bind() && parts.empty());
    }
    uint32_t now=0;
    CHECK(art.lookup(first,gen,now) && art.lookup(other,gen,now) && now==second);
    CHECK(art.lookup(first,gen,slot));
    swap.kind=kUnitDestroyed;
    CHECK(PushUnit(swap,nullptr,UnitOp::kRemove) && Drain(batch));
    read();
    CHECK(!art.lookup(first,gen,now));
    first.id=41;
    swap.kind=kUnitCreated;
    swap.a[1]=first.id;
    CHECK(PushUnit(swap,&first,UnitOp::kUpsert) && Drain(batch));
    read();
    CHECK(art.lookup(first,gen,now) && now==slot);
    const auto previous=gen;
    ResetUnits();
    position(1,false);
    CHECK(Drain(batch));
    CHECK(read().unknown==1 && units.empty());
    CHECK(!art.lookup(first,previous,now) && !art.lookup(other,gen,now));
    SetUnitsEnabled(false);
    SetEnabled(false);
    std::puts("native river feed PASS");
}
