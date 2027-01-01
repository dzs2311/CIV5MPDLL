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

// Each of the twelve coping blocks spans 30 degrees. Its inner corners
// extend slightly past the half-sector, so classify by the outer edge.
inline void openDivider(std::vector<uint8_t>& data,const std::vector<float>& ports) {
    using namespace DirectX::PackedVector;
    constexpr float step=.5235987756f;
    for(size_t off=0;off+20<=data.size();off+=20) {
        uint16_t v[3];std::memcpy(v,data.data()+off,sizeof v);
        const float x=XMConvertHalfToFloat(v[0]),y=XMConvertHalfToFloat(v[1]);
        const float z=XMConvertHalfToFloat(v[2]),r=std::hypot(x,y);
        if(std::fabs(z-27.82f)>.01f || r<6.4f || r>7.16f) continue;
        const float t=std::atan2(y,x)/step;
        float block=std::round(t);
        if(r<6.7f) block+=t>block?1.f:-1.f;
        bool open=false;
        for(float a:ports) if(std::cos(a-block*step)>.98f) open=true;
        if(!open) {
            v[2]=XMConvertFloatToHalf(28.54f);
            std::memcpy(data.data()+off,v,sizeof v);
        }
    }
}

// Shared dimensions in model units. Both top rings follow the same stations.
// The first port is the wheel feeder; remaining ports are land-side spurs.
inline void openTank(std::vector<uint8_t>& data,const std::vector<float>& ports) {
    using namespace DirectX::PackedVector;
    constexpr float step=6.28318530718f/128, length=4.875f;
    for(size_t i=0;i+20<=data.size();i+=20) {
        uint16_t h[3];std::memcpy(h,data.data()+i,sizeof h);
        const float z=XMConvertHalfToFloat(h[2]);
        const bool water=z==27.921875f;
        if(!water && z!=27.6875f && z!=28.5625f) continue;
        const float x=XMConvertHalfToFloat(h[0])+1.84f,y=XMConvertHalfToFloat(h[1])+7.12f;
        const float r=std::hypot(x,y);
        if(water ? std::fabs(r-4.4f)>.010f :
           (std::fabs(r-4.38f)>.012f && std::fabs(r-4.98f)>.012f)) continue;
        const float az=std::round(std::atan2(y,x)/step)*step;
        float nearest=4;
        size_t index=0;
        for(size_t j=0;j<ports.size();++j) {
            const float d=std::remainder(az-ports[j],128*step);
            if(std::fabs(d)<std::fabs(nearest)) {nearest=d;index=j;}
        }
        if(ports.empty()) continue;
        const bool wood=index==0;
        const float width=wood?1.636f:1.304f;
        const float fillet=(length*length+width*width-4.38f*4.38f)/(2*(4.38f-width));
        const float cy=width+fillet;
        const float tangent=std::atan2(cy,length);
        if(std::fabs(nearest)>=tangent) continue;
        const int station=int(std::round(nearest/step));
        const int k=std::abs(station);
        const float sign=station<0?-1.f:1.f;
        const float u=(std::max)(0.f,(std::fabs(nearest)-2.51f*step)/(tangent-2.51f*step));
        const float theta=u*(1.570796327f-tangent);
        const bool inner=r<4.7f;
        const float radius=fillet-(water?(wood?.004f:.034f):inner?0.f:wood?.408f:.592f);
        const float px=length-radius*std::sin(theta);
        const float py=k==0?0.f:sign*(cy-radius*std::cos(theta));
        const float c=std::cos(ports[index]),s=std::sin(ports[index]);
        h[0]=XMConvertFloatToHalf(px*c-py*s-1.84f);
        h[1]=XMConvertFloatToHalf(px*s+py*c-7.12f);
        if(!water) {
            const float base=27.377f, top=28.433f;
            const float edge=k<2 || z<28?base:top;
            h[2]=XMConvertFloatToHalf(edge+(z-edge)*u);
        }
        std::memcpy(data.data()+i,h,sizeof h);
    }
}

// Bend in world proportions. A radial takeoff keeps the inlet tangent to its fillets.
inline void bendSpur(std::vector<uint8_t>& bytes,float angle,float aspect,bool intake=false) {
    using namespace DirectX::PackedVector;
    if(std::fabs(angle)<.0001f || !(aspect>0)) return;
    const float ax=intake?1.f:std::cos(.44f*angle), ay=intake?0.f:-std::sin(.44f*angle);
    const float bx=std::cos(angle), by=std::sin(angle);
    for(size_t i=0;i+20<=bytes.size();i+=20) {
        uint16_t h[8];std::memcpy(h,bytes.data()+i,sizeof h);
        const float x=XMConvertHalfToFloat(h[0]), y=XMConvertHalfToFloat(h[1]);
        const float t=x/32, u=1-t;
        const float vx=6*t*u+u*(1-3*t)*ax+t*(3*t-2)*bx;
        const float vy=u*(1-3*t)*ay+t*(3*t-2)*by;
        const float inverse=1/std::hypot(vx,vy);
        const float c=vx*inverse,s=vy*inverse;
        const float px=t*t*(3-2*t)+t*u*(u*ax-t*bx), py=t*u*(u*ay-t*by);
        h[0]=XMConvertFloatToHalf(32*px-y*s/aspect);
        h[1]=XMConvertFloatToHalf(32*aspect*py+y*c);
        const float nx=XMConvertHalfToFloat(h[4]),ny=XMConvertHalfToFloat(h[5]);
        h[4]=XMConvertFloatToHalf(nx*c-ny*s);
        h[5]=XMConvertFloatToHalf(nx*s+ny*c);
        std::memcpy(bytes.data()+i,h,sizeof h);
    }
}

struct Point { uint32_t row; float y,z,weight,phase; };
struct Strip {
    uint32_t first;
    std::vector<uint8_t> data;
    std::vector<Point> points;
    // For spill strips the point weight is bind V and phase is the outlet index.
    // The two animations share the same immutable rest positions and 20-byte stride.
    void current(double seconds) {
        using DirectX::PackedVector::XMConvertFloatToHalf;
        const float shift=float(std::fmod(seconds*.31,1.));
        for(const auto& p:points) {
            const uint16_t v=XMConvertFloatToHalf(p.weight-shift);
            std::memcpy(data.data()+20*p.row+18,&v,sizeof v);
        }
    }
    void spill(double seconds,bool basin=false) {
        using DirectX::PackedVector::XMConvertFloatToHalf;
        for (const auto& p : points) {
            const double clock=seconds*(basin?.68:1.)*(1.13+.046*p.phase)+.21*p.phase;
            const double t=clock-std::floor(clock);
            // Use one integral wrap per sheet, not per vertex: interpolating
            // individually wrapped UVs would stretch a seam across the cascade.
            const float v=p.weight*(1.32f-.30f*p.weight);
            const double a=6.28318530718*(v-t);
            const float wave=float(.072*std::sin(2*a)+.032*std::sin(3*a))*(basin?.72f:1.f);
            const float f=p.weight*(1.f-p.weight)*4.f;
            const uint16_t yz[]={XMConvertFloatToHalf(p.y-wave*p.weight*f),
                                 XMConvertFloatToHalf(p.z+wave*f)};
            // The basin shares its atlas with both pools. Preserve bind UVs and
            // scroll only the stream shading, never the pool coordinates.
            if(!basin) {
                const uint16_t tex=XMConvertFloatToHalf(v-float(t));
                std::memcpy(data.data()+20*p.row+18,&tex,2);
            }
            std::memcpy(data.data()+20*p.row+2,yz,sizeof yz);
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
    if(name=="spgr_aqbasinwater.gr2" && !bytes.empty() && bytes.size()%20==0) {
        using namespace DirectX::PackedVector;
        Strip basin{0,bytes,{}};
        for(size_t i=0;i<bytes.size();i+=20) {
            uint16_t h[10];std::memcpy(h,bytes.data()+i,20);
            const float x=XMConvertHalfToFloat(h[0]),y=XMConvertHalfToFloat(h[1]),z=XMConvertHalfToFloat(h[2]);
            if(XMConvertHalfToFloat(h[8])>.658f) {
                float t=(XMConvertHalfToFloat(h[9])-.761963f)*2048/463;
                if(t<.005f)t=0;
                if(t>.995f)t=1;
                basin.points.push_back({uint32_t(i/20),y,z,t,x<-3?0.f:x>3?2.f:1.f});
            } else if(z<4 && XMConvertHalfToFloat(h[6])>.9f) {
                // Encode lower pool position in a separate UV range for impact foam.
                const uint16_t uv[]={XMConvertFloatToHalf(2+x/32),XMConvertFloatToHalf((y+12.28f)/32)};
                std::memcpy(basin.data.data()+i+16,uv,4);
            }
        }
        return {std::move(basin)};
    }
    if ((name=="spgr_aqstraightwater.gr2" || name=="spgr_aqturn60water.gr2" ||
         name=="spgr_aqturn120water.gr2" || name=="spgr_aqspurwater.gr2") &&
        !bytes.empty() && bytes.size()%20==0) {
        Strip channel{0,bytes,{}};
        for(size_t i=0;i<bytes.size();i+=20) {
            uint16_t v;
            std::memcpy(&v,bytes.data()+i+18,sizeof v);
            channel.points.push_back({uint32_t(i/20),0,0,DirectX::PackedVector::XMConvertHalfToFloat(v),0});
        }
        return {std::move(channel)};
    }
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
