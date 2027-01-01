#pragma once
#include "river_figures.h"
#include "../../server/src/extras/units/srv_river_placement.h"
#include <cstring>

namespace RiverFigures {
struct Pose {
    unsigned show, member;
    float world[16];
};

inline float asFloat(uint32_t word) {
    float value;
    std::memcpy(&value,&word,sizeof(value));
    return value;
}

// Prepare a private, row-vector world matrix. Never modify the native
// formation, which remains authoritative for movement and battle.
template<class Read>
bool prepare(Read read, uint32_t sim, int owner, int id, uint64_t expectedHandle,
             river_placement::NativeSample unit, bool combatKnown, bool embarked,
             const char* art, unsigned visible, Pose& out) {
    using namespace river_placement;
    out={};
    Link l;
    if(!combatKnown || unit.fighting || !lookup(read,sim,owner,id,l) ||
       l.handle()!=expectedHandle) return false;
    unit.matched=true;
    unsigned mask=visible;
    if(embarked) {
        // The shell has a verified embark flag and the actual native member
        // count. It does not resolve or replace the player's era-specific art.
        if(l.count!=2 || !visible || visible>3 || (art && !transport(art))) return false;
        mask=(visible&1u) ? 1u : 2u;
    } else if(l.count!=1 || visible!=1) return false;
    Pose result{};
    result.show=mask;
    result.member=mask==2 ? 1u : 0u;
    const auto p=l.matrix(result.member);
    const auto q=l.formation+result.member*44;
    if(!p || !read(q+40)) return false;
    for(unsigned i=0;i<16;++i) {
        result.world[i]=asFloat(read(p+4*i));
        if(!std::isfinite(result.world[i])) return false;
    }
    float* w=result.world;
    if(w[3]!=0 || w[7]!=0 || w[11]!=0 || w[15]!=1 ||
       w[12]!=asFloat(read(q)) || w[13]!=asFloat(read(q+4))) return false;
    unit.root={w[12],w[13],asFloat(read(q+8))};
    unit.yaw=std::atan2(w[1],w[0]);
    Correction c;
    if(!nativeCorrection(unit,c)) return false;
    if(embarked && unit.walking) {
        c.target.x=asFloat(read(l.origin));
        c.target.y=asFloat(read(l.origin+4));
    }
    for(unsigned i=0;i<16;i+=4) {
        Vec v{w[i],w[i+1],w[i+2]};
        v=i==12 ? c.point(v) : c.vector(v);
        if(!finiteVec(v)) return false;
        w[i]=v.x; w[i+1]=v.y; w[i+2]=v.z;
    }
    Link finalLink;
    if(!resolve(read,l.origin-0x2e0,finalLink) || finalLink.handle()!=expectedHandle ||
       finalLink.owner!=owner || finalLink.id!=id || finalLink.figures!=l.figures ||
       finalLink.count!=l.count || finalLink.formation!=l.formation) return false;
    out=result;
    return true;
}
}
