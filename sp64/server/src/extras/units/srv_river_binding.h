#pragma once
#include "srv_river_palette.h"
#include "srv_river_probe.h"

namespace river_placement {
// Offline snapshot contract. A handle can be reused even within one game.
// Require a producer stamp for the exact frame, not the estimated art slot.
struct NativeLink {
    std::uint64_t frame, handle;
    std::uint32_t generation, sequence;
    int owner, id;
};
struct NativePart {
    DrawKey key;
    std::uint64_t handle;
    unsigned member, mesh;
    std::uint32_t bones;
};

inline bool bindTransport(const RiverUpload& src, const SrvFeed::UnitRecord& u,
    std::uint32_t generation, const std::vector<NativeLink>& links,
    const std::vector<NativePart>& captured, unsigned visible, unsigned meshCount,
    std::vector<FigurePart>& result)
{
    result.clear();
    if(!visibleBoat(u) || !(u.flags & SrvFeed::kUnitFlagEmbarked) || !u.seq ||
       !visible || visible>3 || !meshCount || meshCount>src.palette.size()/392) return false;
    const NativeLink* match=nullptr;
    for(const auto& link:links) {
        if(link.owner!=u.owner || link.id!=u.id) continue;
        if(match || !link.handle || link.frame!=src.frame || link.generation!=generation ||
           link.sequence!=u.seq) return false;
        match=&link;
    }
    if(!match) return false;
    for(const auto& link:links)
        if(&link!=match && link.handle==match->handle) return false;
    std::set<unsigned> slots;
    std::set<std::pair<unsigned,unsigned>> meshes;
    std::vector<FigurePart> parts;
    for(const auto& p:captured) {
        if(p.key.frame!=src.frame || p.key.upload!=src.upload ||
           p.key.slot>=src.palette.size()/392 || !slots.insert(p.key.slot).second) return false;
        if(p.handle!=match->handle) continue;
        if(!p.bones || p.member>=2 || !(visible & (1u<<p.member)) || p.mesh>=meshCount ||
           !meshes.emplace(p.member,p.mesh).second) return false;
        parts.push_back({p.key,u.owner,u.id,p.member,p.bones});
    }
    if(parts.size()!=std::size_t(meshCount)*(visible==3 ? 2u : 1u)) return false;
    result.swap(parts);
    return true;
}
}
