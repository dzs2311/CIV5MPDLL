#pragma once
#include <DirectXPackedVector.h>
#include <cmath>
#include <cstring>
#include <vector>
#include <string>

namespace c5r { namespace landmarks { namespace canal_fire {
using DirectX::PackedVector::XMConvertHalfToFloat;
using DirectX::PackedVector::XMConvertFloatToHalf;
struct Bowl { float x,y,z; };
// Smoke occupies its own vertex range. Intact and damaged instances can
// share the same building buffer without rewriting one another's lights.
struct Smoke {
    unsigned first=0;
    int64_t tick=-1;
    Bowl vents[2]{};
    std::vector<uint8_t> vertices;
    void bank(std::vector<uint8_t>& mesh) {
        vents[0]={0,0,1.3f}; vents[1]={-2.f,1.5f,.8f};
        first=unsigned(mesh.size()/20);
        animate(0);
        mesh.insert(mesh.end(),vertices.begin(),vertices.end());
    }
    bool anchors(const std::string& name) {
        const bool bend=name.find("bent.gr2")!=std::string::npos;
        if(!bend && name.find("straight.gr2")==std::string::npos) return false;
        const bool industrial=name.find("spgr_canali")==0 || name.find("spgr_canalruini")==0;
        vents[0]=bend?Bowl{4.7f,-6.2f,industrial?5.9f:3.1f}:Bowl{20.f,3.8f,industrial?5.9f:3.1f};
        vents[1]=bend?Bowl{-2.1f,5.1f,2.f}:Bowl{0,5.f,2.f};
        return true;
    }
    void prepare(const std::string& name,std::vector<uint8_t>& mesh) {
        if(!anchors(name)) return;
        first=unsigned(mesh.size()/20);
        animate(0);
        mesh.insert(mesh.end(),vertices.begin(),vertices.end());
    }
    void animate(double seconds) {
        vertices.clear();
        for(auto v:vents) for(int i=0;i<16;++i) {
            const double t=seconds/3.6+i/16.+v.x*.033;
            float u=float(t-std::floor(t)),phase=float(std::floor(t)*2.3+i*1.63);
            float radius=(1.05f+u*3.3f)*(std::min)(1.f,u*12)*(std::min)(1.f,(1-u)*3);
            float x=v.x+u*(3.6f+.8f*std::sin(phase+u*5));
            float y=v.y+u*(1.f+.9f*std::cos(phase+u*4));
            float z=v.z+u*10.5f;
            for(int j=0;j<3;++j) {
                uint16_t a[10]={XMConvertFloatToHalf(x+(j==1?radius:0)),XMConvertFloatToHalf(y),
                    XMConvertFloatToHalf(z+(j==2?radius*1.6f:0)),0,0,0,0x3c00,0,0,0};
                const auto* p=reinterpret_cast<const uint8_t*>(a);
                vertices.insert(vertices.end(),p,p+20);
            }
        }
    }
};
struct Fire {
    std::vector<Bowl> bowls;
    std::vector<uint8_t> vertices;
    unsigned first=0;
    int64_t tick=-1;
    bool lamp=false;
    // The industrial lanterns have four glass panes within a tapered frame.
    bool lamps(const std::string& name,std::vector<uint8_t>& mesh) {
        const bool end=name=="spgr_canaliend.gr2";
        if(!end && name!="spgr_canalistraight.gr2" && name!="spgr_canalibent.gr2") return false;
        std::vector<Bowl> corners;
        std::vector<size_t> fixture;
        for(size_t i=0;i+20<=mesh.size();i+=20) {
            uint16_t a[10]; std::memcpy(a,mesh.data()+i,20);
            auto get=[&](int j){return XMConvertHalfToFloat(a[j]);};
            if(get(8)<.947f || get(8)>.996f || get(9)<.75f || get(9)>.83f) continue;
            if(end) fixture.push_back(i);
            if(std::abs(get(2)-(end?-.948f:1.164f))>.01f) continue;
            bool duplicate=false;
            for(auto p:corners) if(p.x==get(0) && p.y==get(1)) duplicate=true;
            if(!duplicate) corners.push_back({get(0),get(1),get(2)});
        }
        if(corners.size()!=(end?8u:16u) || (end && fixture.size()!=124)) return false;
        for(size_t i:fixture) {
            uint16_t a[3]; std::memcpy(a,mesh.data()+i,6);
            a[2]=XMConvertFloatToHalf(XMConvertHalfToFloat(a[2])+1.22f);
            std::memcpy(mesh.data()+i,a,6);
        }
        for(auto c:corners) {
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
                    auto Z=c.z+(end?1.22f:0.f)+1.24f*h;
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

    // The three ancient GR2s share the same brazier UV island. Industrial
    // lamps, the original tap keys and the source library stay untouched.
    bool prepare(const std::string& name,std::vector<uint8_t>& mesh) {
        if(name.find("spgr_canali")==0) return lamps(name,mesh);
        const bool end=name=="spgr_canalaend.gr2";
        if(!end && name!="spgr_canalastraight.gr2" && name!="spgr_canalabent.gr2") return false;
        struct Group { Bowl centre; std::vector<size_t> offsets; };
        std::vector<Group> groups;
        for(size_t i=0;i+20<=mesh.size();i+=20) {
            uint16_t a[10]; std::memcpy(a,mesh.data()+i,20);
            auto get=[&](int k){return XMConvertHalfToFloat(a[k]);};
            const float u=get(8),v=get(9),x=get(0),y=get(1),z=get(2);
            if(!(u>.410f && u<.476f && v>.546f && v<.604f && z>-.6f)) continue;
            size_t k=0;
            for(;k<groups.size();++k) {
                float dx=groups[k].centre.x-x,dy=groups[k].centre.y-y;
                if(dx*dx+dy*dy<3.f) break;
            }
            if(k==groups.size()) groups.push_back({{x,y,z},{}});
            groups[k].offsets.push_back(i);
        }
        if(groups.size()!=(end?2u:4u)) return false;
        for(auto& group:groups) if(group.offsets.size()!=38) return false;
        for(auto& group:groups) {
            float lo[]={100,100,100},hi[]={-100,-100,-100};
            for(size_t i:group.offsets) {
                uint16_t a[3]; std::memcpy(a,mesh.data()+i,6);
                for(int j=0;j<3;++j) {
                    float t=XMConvertHalfToFloat(a[j]);
                    lo[j]=(std::min)(lo[j],t); hi[j]=(std::max)(hi[j],t);
                }
            }
            const float x=(hi[0]+lo[0])*.5f,y=(hi[1]+lo[1])*.5f;
            // Seat the outlet pair on the level coping before it flares down.
            Bowl target=end?Bowl{-5.7f,y>0?4.68f:-4.68f,1.57f}:Bowl{x,y,lo[2]};
            for(size_t i:group.offsets) {
                uint16_t a[10]; std::memcpy(a,mesh.data()+i,20);
                auto get=[&](int k){return XMConvertHalfToFloat(a[k]);};
                if(end) {
                    a[0]=XMConvertFloatToHalf(target.x+.82f*(get(0)-x));
                    a[1]=XMConvertFloatToHalf(target.y+.82f*(get(1)-y));
                    a[2]=XMConvertFloatToHalf(target.z+get(2)-lo[2]);
                }
                // Warm brown patch with zero SREF instead of the chrome island.
                a[8]=XMConvertFloatToHalf(.484375f+.3f*(get(8)-.443f));
                a[9]=XMConvertFloatToHalf(.609375f+.3f*(get(9)-.575f));
                std::memcpy(mesh.data()+i,a,20);
            }
            target.z+=hi[2]-lo[2]-.12f;
            bowls.push_back(target);
        }
        first=unsigned(mesh.size()/20);
        animate(0);
        mesh.insert(mesh.end(),vertices.begin(),vertices.end());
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
                uint16_t packed[10]={XMConvertFloatToHalf(x+dx),XMConvertFloatToHalf(y),
                    XMConvertFloatToHalf(z+dz),0,0,0,0x3c00,0,0,0};
                auto p=reinterpret_cast<const uint8_t*>(packed);
                vertices.insert(vertices.end(),p,p+20);
            };
            emit(0,0); emit(size,0); emit(0,size*(spark?1.6f:2.1f));
        }
    }
};
}}}
