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
    // For spill strips the point weight is bind V and phase is the outlet index.
    // The two animations share the same immutable rest positions and 20-byte stride.
    void spill(double seconds) {
        using DirectX::PackedVector::XMConvertFloatToHalf;
        for (const auto& p : points) {
            const double clock=seconds*(1.13+.046*p.phase)+.21*p.phase;
            const double t=clock-std::floor(clock);
            // Use one integral wrap per sheet, not per vertex: interpolating
            // individually wrapped UVs would stretch a seam across the cascade.
            const float v=p.weight*(1.32f-.30f*p.weight);
            const double a=6.28318530718*(v-t);
            const float wave=float(.072*std::sin(2*a)+.032*std::sin(3*a));
            const float f=p.weight*(1.f-p.weight)*4.f;
            const uint16_t yz[]={XMConvertFloatToHalf(p.y-wave*p.weight*f),
                                 XMConvertFloatToHalf(p.z+wave*f)};
            const uint16_t tex=XMConvertFloatToHalf(v-float(t));
            std::memcpy(data.data()+20*p.row+2,yz,sizeof yz);
            std::memcpy(data.data()+20*p.row+18,&tex,sizeof tex);
        }
    }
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
inline std::vector<Strip> animatedStrips(const std::string& name, const std::vector<uint8_t>& bytes) {
    if ((name=="spgr_damflow0.gr2" || name=="spgr_damflow1.gr2") &&
        !bytes.empty() && bytes.size()%20==0) {
        Strip sheet{0,bytes,{}};
        for (size_t i=0;i<bytes.size();i+=20) {
            uint16_t h[10];
            std::memcpy(h,bytes.data()+i,sizeof h);
            using DirectX::PackedVector::XMConvertHalfToFloat;
            const float x=XMConvertHalfToFloat(h[0]), v=XMConvertHalfToFloat(h[9]);
            // The dry gap between gates separates the inner and outer streams.
            const int source=(x>0?2:0)+(std::abs(x)>(name=="spgr_damflow0.gr2"?3.f:3.34f)?1:0);
            sheet.points.push_back({uint32_t(i/20),XMConvertHalfToFloat(h[1]),XMConvertHalfToFloat(h[2]),
                                  v,float(source)});
        }
        return {sheet};
    }
    struct Mast { float x,y,low,high,width; bool banded=false; };
    std::vector<Mast> poles;
    if (name=="spgr_stockade.gr2") {
        for (float s : {-1.f,1.f}) poles.push_back({s*17.65625f,s*8.01f,13,15.1f,3.67f,true});
    } else if (name=="spgr_fort.gr2") {
        poles.push_back({0,0,20.4f,23,4.32f,true});
        for (float y : {-6.875f,6.875f}) {
            poles.push_back({-20.6875f,y,14,16.2f,4.24f,true});
            poles.push_back({20.6875f,y,14,16.2f,6.734375f,true});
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
            if (!(w>(m.banded ? .05f : .5f) && w<1.04f && std::abs(y-m.y)<.15f && z>=m.low && z<=m.high)) continue;
            if (strips.empty() || i>strips.back().first+strips.back().data.size()/20+32)
                strips.push_back({i,{},{}});
            auto& strip=strips.back();
            // A band crosses several cloth triangles. Use one phase per banded
            // flag so displacement is linear in x on both meshes, including
            // triangles running directly from the mast to either tip.
            const float phaseAt = m.banded ? 1.f : w;
            strip.points.push_back({i-strip.first,y,z,w,m.x*.17f+m.y*.23f-4*phaseAt});
            strip.data.insert(strip.data.end(),bytes.data()+20*strip.first+strip.data.size(),bytes.data()+20*(i+1));
            break;
        }
    }
    return strips;
}
}}}
