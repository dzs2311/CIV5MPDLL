#pragma once
#include <cstdint>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace c5r { namespace landmarks { namespace guard {
inline bool model(const std::string& name) {
    return name.compare(0,10,"spgr_guard")==0 &&
        (name=="spgr_guarda.gr2" || name=="spgr_guardawork.gr2" || name=="spgr_guardaruin.gr2" ||
         name=="spgr_guardi.gr2" || name=="spgr_guardiwork.gr2" || name=="spgr_guardiruin.gr2");
}

// Angles in world XY. Bend/Sharp have exits at +/-60 and +/-30 degrees,
// Fork at 90,210,330 and Mouth opens along +Y. Opposite exits keep the
// existing independently translated banks.
struct Site {
    unsigned edges=0;
    int wet=-1;
    void connect(float dx,float dy,bool water) {
        if (!(std::hypot(dx,dy)>0.01f)) return;
        int d=(int(std::lround(std::atan2(dy,dx)/1.0471975512f))+6)%6;
        if (water) wet=d;
        else edges|=1u<<d;
    }
    const char* layout(float& angle) const {
        constexpr float step=1.0471975512f;
        unsigned exits=edges;
        if(wet>=0 && edges && !(edges&(edges-1))) {
            // Only an opposite upstream edge fits the straight estuary mesh.
            // Use the two actual openings for a left or right turn at sea.
            if(edges==(1u<<((wet+3)%6))) {
                angle=(wet-1.5f)*step;
                return "mouth";
            }
            exits|=1u<<wet;
        }
        for(int d=0;d<6;++d) {
            const unsigned a=1u<<d,b=1u<<((d+2)%6);
            if(edges==(a|b|(1u<<((d+4)%6)))) { angle=(d-1.5f)*step; return "fork"; }
            if(exits==(a|b)) { angle=(d+1)*step; return "bend"; }
            if(exits==(a|(1u<<((d+1)%6)))) { angle=(d+.5f)*step; return "sharp"; }
        }
        return nullptr;
    }
};
inline std::string variant(const std::string& base,const char* kind) {
    return base.substr(0,11)+kind+base.substr(11);
}

// Only reorder the GPU copy. Keep the EXE's mesh hash, lead indices and vertex data intact.
inline uint32_t partition(const std::vector<uint8_t>& vb, const std::vector<uint8_t>& ib,
                          uint32_t stride, uint32_t first, uint32_t count, int32_t base,
                          std::vector<uint8_t>& out) {
    if ((stride!=2 && stride!=4) || count%3 || uint64_t(first)+count>ib.size()/stride) return 0;
    std::vector<uint8_t> side;
    uint32_t negative=0;
    for (uint32_t i=0;i<count;++i) {
        uint32_t index=0;
        std::memcpy(&index,ib.data()+size_t(first+i)*stride,stride);
        const int64_t v=int64_t(index)+base;
        if (v<0 || size_t(v)>=vb.size()/20) return 0;
        // Half20 position.x is the first little-endian binary16 component.
        const uint8_t sign=vb[size_t(v)*20+1]>>7;
        if (i%3==0) side.push_back(sign);
        else if (side.back()!=sign) return 0;
        negative+=sign;
    }
    if (!negative || negative==count) return 0;
    out=ib;
    size_t cursor[2]={size_t(first)+negative,first};
    for (size_t t=0;t<side.size();++t) {
        size_t& at=cursor[side[t]];
        std::memcpy(out.data()+at*stride,ib.data()+(first+3*t)*stride,3*stride);
        at+=3;
    }
    return negative;
}

// Remove only the bridge stretch, preserving the original uniform model scale.
inline void banks(float* neg, float* pos, float scaleX, float width) {
    for (int i=0;i<4;++i) neg[i]/=scaleX;
    std::memcpy(pos,neg,16*sizeof(float));
    // The quay edge in bake_guard.py is 3.38 * 2.4 + 3.14 from the centre.
    // Bound travel on extreme sections to keep piers apart and walls inside the plot.
    const float delta=width*.5f-11.252f;
    const float travel=delta < -5.f ? -5.f : delta > 4.f ? 4.f : delta;
    for (int i=0;i<2;++i) {
        const float d=travel*neg[i];
        neg[12+i]-=d;
        pos[12+i]+=d;
    }
}
}}}
