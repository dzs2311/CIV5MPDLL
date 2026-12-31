#pragma once
#include "c5r/landmarks/tap.h"
#include <DirectXPackedVector.h>
#include <cmath>
#include <cstring>

namespace c5r { namespace landmarks { namespace river_motion {

// Offset only the uploaded translation. The scene and the visibility cache
// always refer to the same stationary centre, even during a turnaround.
inline Float4 crossing(Float4 origin, Float4 axis, float travel, float period, double seconds) {
    const float len = std::sqrt(axis.x*axis.x + axis.y*axis.y);
    if (!(len > 0 && period > 0)) return origin;
    const double t = seconds / period + origin.x*.013 + origin.y*.007;
    float u = float(std::abs(2*(t-std::floor(t))-1));
    u = (std::min)(1.f, (std::max)(0.f, (u-.1f)/.8f));
    const float offset = travel*(2*u*u*(3-2*u)-1)/len;
    origin.x += axis.x*offset;
    origin.y += axis.y*offset;
    return origin;
}

struct Point { uint32_t row; float y,z,weight,phase; };
struct Strip {
    uint32_t first;
    std::vector<uint8_t> data;
    std::vector<Point> points;
    void wave(double seconds) {
        for (const auto& p : points) {
            const double t = seconds*5.4 + p.phase;
            const float sway = float(.66*std::sin(t)+.18*std::sin(1.8*t));
            using DirectX::PackedVector::XMConvertFloatToHalf;
            const uint16_t yz[] = {XMConvertFloatToHalf(p.y+p.weight*sway),
                                   XMConvertFloatToHalf(p.z+p.weight*.18f*float(std::cos(t)))};
            std::memcpy(data.data()+20*p.row+2,yz,sizeof yz);
        }
    }
};

// Half20 local mast anchors and cloth bounds from the four rigid GR2s.
// The free edge points along +X. Gold bands are separate geometry near the mast.
inline std::vector<Strip> flags(const std::string& name, const std::vector<uint8_t>& bytes) {
    struct Mast { float x,y,low,high,width,notch=0; };
    std::vector<Mast> poles;
    if (name=="spgr_stockade.gr2") {
        for (float s : {-1.f,1.f}) poles.push_back({s*17.65625f,s*8.01f,13,15.1f,3.67f,s<0 ? 2.6171875f : 2.609375f});
    } else if (name=="spgr_fort.gr2") {
        poles.push_back({0,0,20.4f,23,4.32f,3.25390625f});
        for (float y : {-6.875f,6.875f}) {
            poles.push_back({-20.6875f,y,14,16.2f,4.24f,3.3125f});
            poles.push_back({20.6875f,y,14,16.2f,6.734375f,4.953125f});
        }
    } else if (name=="spgr_armouredrail.gr2") {
        for (float s : {-1.f,1.f}) poles.push_back({s*15.47f,s*7.77f,11.4f,13.1f,3.06f});
    } else if (name=="spgr_bunker.gr2") {
        for (float s : {-1.f,1.f}) poles.push_back({s*16.62f,-s*11.075f,10.82f,12.2f,3.08f});
    } else return {};
    std::vector<Strip> strips;
    for (uint32_t i=0; i<bytes.size()/20; ++i) {
        uint16_t xyz[3];
        std::memcpy(xyz,bytes.data()+20*i,sizeof xyz);
        using DirectX::PackedVector::XMConvertHalfToFloat;
        const float x=XMConvertHalfToFloat(xyz[0]), y=XMConvertHalfToFloat(xyz[1]), z=XMConvertHalfToFloat(xyz[2]);
        for (const auto& m : poles) {
            const float w=(x-m.x)/m.width;
            if (!(w>(m.notch>0 ? .05f : .5f) && w<1.04f && std::abs(y-m.y)<.15f && z>=m.low && z<=m.high)) continue;
            if (strips.empty() || i>strips.back().first+strips.back().data.size()/20+32)
                strips.push_back({i,{},{}});
            auto& strip=strips.back();
            // The band spans the long triangles between mast and swallowtail.
            // Interpolate from the fixed mast, rather than giving it a separate
            // wave that can pull it through the cloth. Keep the tips flexible.
            const float phaseAt = (std::max)(w,m.notch/m.width);
            strip.points.push_back({i-strip.first,y,z,w,m.x*.17f+m.y*.23f-4*phaseAt});
            strip.data.insert(strip.data.end(),bytes.data()+20*strip.first+strip.data.size(),bytes.data()+20*(i+1));
            break;
        }
    }
    return strips;
}
}}}
