#pragma once
#include "../../feed/srv_feed.h"
#include <map>
#include <utility>

namespace river_placement {
// Native animation completion is not in the unit feed. Prefer leaving the
// original pose alone after a fight, including both sides of city attacks.
class Motion {
    using Key=std::pair<int,int>;
    struct State { uint64_t hold=0, walking=0; };
    std::map<Key,State> units;
    uint64_t pause=0;
public:
    void update(const SrvFeed::Batch& batch,uint64_t now) {
        using namespace SrvFeed;
        for(const auto& e:batch.events) {
            Key key{e.a[0],e.a[1]};
            switch(e.kind) {
            case kLoadBegin: units.clear(); pause=now+500; break;
            case kOverflow: units.clear(); pause=now+15000; break;
            case kUnitDestroyed: case kUnitDestroyedInCombat: units.erase(key); break;
            case kUnitCreated: case kUnitEmbark: case kUnitTeleported:
                units[key].walking=0;
                if(units[key].hold<now+250) units[key].hold=now+250;
                break;
            case kUnitMoved: units[key].walking=now+5000; break;
            case kUiMirror:
                if(e.flags==6) units[{e.plot,e.a[0]}].walking=e.turn==1 ? 0 : now+750;
                break;
            case kCityCombat: case kUnitCombat:
                if(e.a[2]<0 || size_t(e.a[2])>=batch.combats.size()) pause=now+15000;
                break;
            }
        }
        for(const auto& c:batch.combats) {
            if(c.attackerUnit>=0) units[{c.attackerOwner,c.attackerUnit}].hold=now+15000;
            if(c.defenderUnit>=0) units[{c.defenderOwner,c.defenderUnit}].hold=now+15000;
        }
    }
    bool allow(int owner,int id,uint64_t now,bool& moving) const {
        auto it=units.find({owner,id});
        moving=it!=units.end() && it->second.walking>now;
        return now>=pause && (it==units.end() || now>=it->second.hold);
    }
};
}
