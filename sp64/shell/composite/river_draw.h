#pragma once
#include "river_pose.h"

namespace RiverFigures {
// Snapshot only the world transforms. Never touch simulation coordinates,
// animation tracks, visibility bits, or the list of live members.
struct FramePose {
    Link link;
    unsigned mask;
    bool walking;
    float before[2][16], after[2][16];
};
template<class Read>
bool planFrame(Read read,uint32_t sim,int owner,int id,bool embarked,
               river_placement::NativeSample sample,FramePose& frame) {
    frame={};
    Link& l=frame.link;
    if(!lookup(read,sim,owner,id,l) || l.count!=(embarked?2u:1u)) return false;
    const float dx=asFloat(read(l.origin))-sample.dock.x;
    const float dy=asFloat(read(l.origin+4))-sample.dock.y;
    // The feed can already point at the final plot while the native model
    // is sailing through earlier tiles. Only a berth snap needs proximity.
    if(!std::isfinite(dx) || !std::isfinite(dy)) return false;
    if(!sample.walking && dx*dx+dy*dy>48.f*48.f) return false;
    frame.walking=sample.walking;
    unsigned visible=0;
    for(unsigned i=0;i<l.count;++i)
        if(read(l.formation+44*i+40)) visible|=1u<<i;
    Pose pose;
    if(!prepare(read,sim,owner,id,l.handle(),sample,true,embarked,nullptr,visible,pose)) return false;
    for(unsigned i=0;i<l.count;++i) {
        if(!(visible&(1u<<i))) continue;
        const auto p=l.matrix(i);
        const auto q=l.formation+44*i;
        for(unsigned k=0;k<16;++k) {
            const auto f=asFloat(read(p+4*k));
            if(!std::isfinite(f)) return false;
            frame.before[i][k]=f;
            frame.after[i][k]=pose.world[k];
        }
        if(frame.before[i][15]!=1 || frame.before[i][12]!=asFloat(read(q)) ||
           frame.before[i][13]!=asFloat(read(q+4))) return false;
        if(i!=pose.member) {
            // Submerge a non-singular, subpixel copy for this draw only.
            for(unsigned k=0;k<12;++k) frame.after[i][k]*=.0001f;
            frame.after[i][14]=sample.waterZ-4.f;
            if(!std::isfinite(frame.after[i][14])) return false;
        }
    }
    frame.mask=visible;
    return true;
}
template<class Read>
bool stillBound(Read read,const Link& l) {
    Link current;
    return resolve(read,l.origin-0x2e0,current) && l.handle()==current.handle() &&
        current.owner==l.owner && current.id==l.id && current.count==l.count &&
        l.figures==current.figures && l.formation==current.formation;
}
template<class Read,class Write>
bool transfer(Read read,Write write,const FramePose& f,bool restore) {
    if(!f.mask || !stillBound(read,f.link)) return false;
    unsigned eligible=0;
    for(unsigned i=0;i<f.link.count;++i) {
        if(!(f.mask&(1u<<i))) continue;
        const float* expected=restore ? f.after[i] : f.before[i];
        unsigned j=0;
        for(;j<16;++j) {
            uint32_t bits;
            std::memcpy(&bits,expected+j,4);
            if(bits!=read(f.link.matrix(i)+4*j)) break;
        }
        if(j==16) eligible|=1u<<i;
    }
    if(!restore && eligible!=f.mask) return false;
    for(unsigned i=0;i<f.link.count;++i)
        if(eligible&(1u<<i)) write(f.link.matrix(i),restore ? f.before[i] : f.after[i]);
    return eligible==f.mask;
}
}
