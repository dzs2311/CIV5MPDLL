#pragma once
#include "../../feed/srv_feed.h"
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <utility>

namespace river_placement {
// Diagnostic only. A UI position identifies a logical unit, not a mesh.
struct ProbeCounts {
    unsigned samples=0, boats=0, river=0, unknown=0, ambiguous=0, invalid=0, arrivals=0;
    unsigned riverUnits=0, withAnchor=0, stacked=0;
};

inline bool visibleBoat(const SrvFeed::UnitRecord& u)
{
    using namespace SrvFeed;
    return u.owner>=0 && u.owner<64 && u.id>=0 && u.plot>=0 &&
        (u.flags & kUnitFlagVisible) &&
        !(u.flags & (kUnitFlagInvisible|kUnitFlagDead|kUnitFlagDelayedDeath)) &&
        (u.domain==0 || (u.flags & kUnitFlagEmbarked));
}

template<class IsRiver, class HasAnchor>
inline ProbeCounts probePositions(const SrvFeed::Batch& batch,
                                 const std::vector<SrvFeed::UnitRecord>& units, uint32_t generation,
                                 IsRiver isRiver, HasAnchor hasAnchor)
{
    using namespace SrvFeed;
    using Key = std::pair<int32_t,int32_t>;
    ProbeCounts result;
    std::map<Key,const UnitRecord*> byId;
    std::set<Key> changed;
    bool lost = generation != batch.unitTableGen;
    for(const auto& e : batch.events) {
        if(e.kind == kOverflow) lost=true;
        if(e.kind == kUnitEmbark || e.kind == kUnitDestroyed || e.kind == kUnitCreated)
            changed.emplace(e.a[0],e.a[1]);
    }
    for(const auto& u : units) {
        Key key{u.owner,u.id};
        if(!byId.emplace(key,&u).second) changed.insert(key);
    }
    // Position events are sparse while parked. Check the complete snapshot
    // separately, counting units sharing a plot, not the number of UI updates.
    std::map<int32_t,unsigned> occupancy;
    if(!lost) for(const auto& item : byId) {
        const auto& u=*item.second;
        if(changed.count(item.first) || !visibleBoat(u) || !isRiver(u.plot)) continue;
        ++result.riverUnits;
        if(hasAnchor(u.plot)) ++result.withAnchor;
        ++occupancy[u.plot];
    }
    for(const auto& slot : occupancy)
        if(slot.second>1) result.stacked+=slot.second;
    for(const auto& e : batch.events) {
        if(e.kind != kUiMirror || e.flags != 6) continue;
        ++result.samples;
        Key key{e.plot,e.a[0]};
        float xyz[3];
        std::memcpy(xyz,&e.a[1],sizeof xyz);
        if(e.plot<0 || e.plot>=64 || e.a[0]<0 || (e.turn!=0 && e.turn!=1) ||
           !std::isfinite(xyz[0]) || !std::isfinite(xyz[1]) || !std::isfinite(xyz[2])) {
            ++result.invalid;
            continue;
        }
        if(lost || changed.count(key)) { ++result.ambiguous; continue; }
        auto it=byId.find(key);
        if(it==byId.end()) { ++result.unknown; continue; }
        const auto& u=*it->second;
        if(!visibleBoat(u)) continue;
        if(e.turn) ++result.arrivals;
        else {
            ++result.boats;
            if(isRiver(u.plot)) ++result.river;
        }
    }
    return result;
}
}
