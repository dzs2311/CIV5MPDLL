#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace c5r { namespace landmarks { namespace guard {
inline bool model(const std::string& name) {
    return name.compare(0,10,"spgr_guard")==0 &&
        (name=="spgr_guarda.gr2" || name=="spgr_guardawork.gr2" || name=="spgr_guardaruin.gr2" ||
         name=="spgr_guardi.gr2" || name=="spgr_guardiwork.gr2" || name=="spgr_guardiruin.gr2");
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
