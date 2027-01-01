#pragma once
#include "srv_river_placement.h"
#include <cstdint>
#include <cstddef>
#include <vector>
#include <utility>

namespace river_placement {
// A buffer version identifies one upload, including DISCARDs within a frame.
// Only an explicit figure-to-draw association can supply this key.
struct DrawKey {
    std::uint64_t frame, upload;
    unsigned slot;
};

// src and dst are separate, full buffers. dst starts as a copy of src.
// Never accumulate transforms on repeated draws. Preserve tint and unused rows.
inline bool placePalette(const NativeSample& unit, DrawKey verified, DrawKey draw,
                         std::uint32_t bones, const float* src, float* dst, std::size_t floats)
{
    Correction c;
    if(!src || !dst || src == dst || !bones || verified.frame != draw.frame ||
       verified.upload != draw.upload || verified.slot != draw.slot ||
       draw.slot >= floats / (98*4) || !nativeCorrection(unit,c)) return false;
    const std::size_t base = (std::size_t(draw.slot)*98+2)*4;
    float rows[32*12];
    for(unsigned k=0;k<32;++k) {
        if(!(bones & (1u<<k))) continue;
        for(unsigned j=0;j<4;++j) {
            const unsigned i=k*12+j;
            const float* p=src+base+i;
            Vec v{p[0],p[4],p[8]};
            v=j==3 ? c.point(v) : c.vector(v);
            if(!finiteVec(v)) return false;
            rows[i]=v.x; rows[i+4]=v.y; rows[i+8]=v.z;
        }
    }
    for(unsigned k=0;k<32;++k)
        if(bones & (1u<<k))
            std::copy_n(rows+k*12,12,dst+base+k*12);
    return true;
}

// One complete set of draws sharing a palette upload. Only accept bindings
// supplied by the native producer, never inferred from instance ordering.
struct FigurePart {
    DrawKey key;
    int owner, id;
    unsigned member;
    std::uint32_t bones;
};
struct RiverUpload {
    std::uint64_t frame, upload;
    std::vector<float> palette;
    std::vector<std::vector<unsigned>> draws;
};

// Rebuild from the native snapshot each time. Failure leaves a stock copy,
// including all members, so a partial match cannot hide half a boat.
inline bool prepareTransport(const RiverUpload& src, RiverUpload& dst,
    const NativeSample& unit, int owner, int id, bool embarked, const std::string& art,
    unsigned members, unsigned visible, bool combatKnown, Vec formationRoot,
    unsigned expectedPartsPerMember, const std::vector<FigurePart>& parts)
{
    if(&src==&dst) return false;
    dst=src;
    const auto plan=nativeTransport(unit,embarked,art,members,visible,combatKnown);
    if(!plan.centerSurvivor || owner<0 || id<0 || !finiteVec(formationRoot) ||
       !expectedPartsPerMember || parts.size()>src.palette.size()/392) return false;
    NativeSample placed=unit;
    if(unit.walking) {
        // Keep native yaw and the moving formation center, not the surviving
        // member's lateral offset. Pivot remains the member's own waterline.
        placed.walking=false;
        placed.dock={formationRoot.x,formationRoot.y,unit.waterZ};
        placed.berthYaw=unit.yaw;
    }
    RiverUpload next=src;
    std::vector<unsigned> masks(src.palette.size()/392,0);
    unsigned counts[2]={};
    for(const auto& part:parts) {
        const auto k=part.key;
        if(k.frame!=src.frame || k.upload!=src.upload || k.slot>=masks.size() ||
           part.owner!=owner || part.id!=id || part.member>=2 || masks[k.slot] ||
           !(visible & (1u<<part.member))) return false;
        masks[k.slot]=1u<<part.member;
        ++counts[part.member];
        if((plan.show & masks[k.slot]) &&
           !placePalette(placed,k,{src.frame,src.upload,k.slot},part.bones,
                         src.palette.data(),next.palette.data(),src.palette.size())) return false;
    }
    for(unsigned m=0;m<2;++m)
        if((visible & (1u<<m)) && counts[m]!=expectedPartsPerMember) return false;
    unsigned seen=0;
    std::vector<bool> used(masks.size(),false);
    for(auto& draw:next.draws) {
        unsigned here=0;
        for(unsigned slot:draw) {
            if(slot>=masks.size()) return false;
            if(!masks[slot]) continue;
            used[slot]=true;
            here|=masks[slot];
        }
        if(!here) continue;
        if(here!=visible) return false;
        seen|=here;
        draw.erase(std::remove_if(draw.begin(),draw.end(),[&](unsigned slot) {
            return masks[slot] && !(masks[slot]&plan.show);
        }),draw.end());
    }
    if(seen!=visible) return false;
    for(const auto& p:parts) if(!used[p.key.slot]) return false;
    dst=std::move(next);
    return true;
}
}
