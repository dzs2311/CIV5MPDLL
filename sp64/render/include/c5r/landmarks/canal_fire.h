#pragma once
#include <DirectXPackedVector.h>
#include <cmath>
#include <array>
#include <cstring>
#include <vector>
#include <string>

namespace c5r { namespace landmarks { namespace canal_fire {
using DirectX::PackedVector::XMConvertHalfToFloat;
using DirectX::PackedVector::XMConvertFloatToHalf;
struct Bowl { float x,y,z;
    float scale=1;
    unsigned states=4;
    std::array<float,4> tint{{1,1,1,1}}; };
struct Fixtures {
    std::vector<Bowl> bowls,lamps;
    bool add(const std::string& event,float x,float y,float z,float scale=1,unsigned states=4,
             std::array<float,4> tint={{1,1,1,1}}) {
        if(event=="ART_DEF_VEFFECT_SPGR_TORCH") bowls.push_back({x,y,z,scale,states,tint});
        else if(event=="ART_DEF_VEFFECT_SPGR_LAMP") lamps.push_back({x,y,z,scale,states,tint});
        else return false;
        return true;
    }
};
struct Fire {
    std::vector<Bowl> bowls;
    std::vector<uint8_t> vertices;
    Bowl style{};
    unsigned first=0;
    int64_t tick=-1;
    bool lamp=false;
    // The industrial lanterns have four glass panes within a tapered frame.
    bool prepare(const Fixtures& fx,std::vector<uint8_t>& mesh) {
        if(fx.bowls.empty()==fx.lamps.empty()) return false;
        first=unsigned(mesh.size()/20);
        if(!fx.bowls.empty()) {
            bowls=fx.bowls;
            animate(0);
            mesh.insert(mesh.end(),vertices.begin(),vertices.end());
            return true;
        }
        // The fixture height correction is already baked into the GR2.
        std::vector<Bowl> corners;
        for(auto anchor:fx.lamps) {
            const size_t before=corners.size();
            for(size_t i=0;i+20<=mesh.size();i+=20) {
                uint16_t a[10]; std::memcpy(a,mesh.data()+i,20);
                auto get=[&](int j){return XMConvertHalfToFloat(a[j]);};
                if(anchor.scale!=1.f) break;
                if(std::abs(get(2)+.62f-anchor.z)>.01f ||
                   std::hypot(get(0)-anchor.x,get(1)-anchor.y)>1.f) continue;
                bool duplicate=false;
                for(auto p:corners) if(p.x==get(0) && p.y==get(1)) duplicate=true;
                if(!duplicate) corners.push_back({get(0),get(1),get(2)});
            }
            if(corners.size()!=before+4) {
                corners.resize(before);
                for(float x:{-.5f,.5f}) for(float y:{-.5f,.5f})
                    corners.push_back({anchor.x+x,anchor.y+y,anchor.z-.62f});
            }
        }
        for(const auto& c:corners) {
            float x=0,y=0;
            int count=0;
            for(auto q:corners) {
                float dx=q.x-c.x,dy=q.y-c.y;
                if(dx*dx+dy*dy<2.25f) { x+=q.x; y+=q.y; ++count; }
            }
            if(count!=4) return false;
            x*=.25f; y*=.25f;
            for(auto q:corners) {
                float dx=q.x-c.x,dy=q.y-c.y;
                if(dx*dx+dy*dy>1.1f || (c.x-x)*dy-(c.y-y)*dx<=.1f) continue;
                auto pane=[&](float u,float h) {
                    float scale=1.05f+.13f*h;
                    auto X=x+((c.x-x)+u*dx)*scale;
                    auto Y=y+((c.y-y)+u*dy)*scale;
                    auto Z=c.z+1.24f*h;
                    auto& center=fx.lamps[(&c-corners.data())/4];
                    X=x+(X-x)*center.scale;
                    Y=y+(Y-y)*center.scale;
                    Z=center.z+(Z-center.z)*center.scale;
                    uint16_t a[10]={XMConvertFloatToHalf(X),XMConvertFloatToHalf(Y),XMConvertFloatToHalf(Z),0,0,0,0x3c00,0,0,0};
                    auto p=reinterpret_cast<const uint8_t*>(a);
                    vertices.insert(vertices.end(),p,p+20);
                };
                pane(.16f,.16f);pane(.84f,.16f);pane(.84f,.84f);
                pane(.16f,.16f);pane(.84f,.84f);pane(.16f,.84f);
            }
        }
        if(vertices.size()!=corners.size()*120) return false;
        first=unsigned(mesh.size()/20);
        mesh.insert(mesh.end(),vertices.begin(),vertices.end());
        lamp=true;
        return true;
    }

    void animate(double time) {
        vertices.clear();
        // One triangle of control points per particle. The GS expands these
        // after the stock instancing VS, so zoom and wrap copies stay aligned.
        for(auto b:bowls) for(int i=0;i<24;++i) {
            const bool spark=i>=20;
            const double seed=b.x*.73+b.y*2.1+i*4.7;
            const double cycle=time/((spark?.93:.58)+.12*std::sin(seed))+i*.618+seed;
            const float age=float(cycle-std::floor(cycle));
            float a=float(seed+std::floor(cycle)*2.39);
            float spread=(spark?.35f:.28f)*(1-age);
            float x=b.x+spread*std::sin(a)+age*.16f*float(std::sin(time*6+b.y));
            float y=b.y+spread*std::cos(a)+age*.09f*float(std::cos(time*8+a));
            float z=b.z+.04f+age*(spark?2.1f:1.14f+.21f*std::sin(a));
            float size=(spark?.069f:.36f)*std::sqrt(1-age)*(std::min)(1.f,age*12);
            auto emit=[&](float dx,float dz) {
                uint16_t packed[10]={XMConvertFloatToHalf(b.x+(x+dx-b.x)*b.scale),XMConvertFloatToHalf(b.y+(y-b.y)*b.scale),
                    XMConvertFloatToHalf(b.z+(z+dz-b.z)*b.scale),0,0,0,0x3c00,0,0,0};
                auto p=reinterpret_cast<const uint8_t*>(packed);
                vertices.insert(vertices.end(),p,p+20);
            };
            emit(0,0); emit(size,0); emit(0,size*(spark?1.6f:2.1f));
        }
    }
};
}}}
