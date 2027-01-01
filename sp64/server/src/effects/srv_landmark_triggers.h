#pragma once
#include "c5models/art.h"
#include "c5models/logic.h"
#include "c5models/unit_mesh.h"
#include "effects/srv_facility_effects.h"
#include <algorithm>
#include <sstream>
#include <DirectXMath.h>

namespace srveffects {
// Rigid landmarks use EC 1000 at clip time zero. The lifetime of a
// persistent particle is the visible lifetime of its landmark state.
struct Attachment {
    std::string event;
    FacilityPoint local;
    unsigned states;
    float scale=1.f;
    std::array<float,4> tint{{1,1,1,1}};
    template<class Row> FacilityPoint world(const Row* r) const {
        return {{r[3].x+local[0]*r[0].x+local[1]*r[1].x+local[2]*r[2].x,
                 r[3].y+local[0]*r[0].y+local[1]*r[1].y+local[2]*r[2].y,
                 r[3].z+local[0]*r[0].z+local[1]*r[1].z+local[2]*r[2].z}};
    }
};
inline unsigned triggerStates(std::string states) {
    if(states.empty()) return 15;
    std::replace(states.begin(),states.end(),',',' ');
    std::istringstream in(states);
    unsigned mask=0;
    int i;
    while(in>>i) {
        if(i<0 || i>3) return 0;
        mask|=1u<<i;
    }
    return in.eof()?mask:0;
}
inline bool bindPoint(const c5m::FileInfo& info,const c5m::UnitBasis& basis,
                      const std::string& model,const std::string& bone,FacilityPoint& p) {
    using namespace DirectX;
    for(const auto& m:info.models) {
        if(!model.empty() && m.name!=model) continue;
        if(m.skeleton<0 || size_t(m.skeleton)>=info.skeletons.size()) continue;
        const auto& sk=info.skeletons[m.skeleton];
        const int i=sk.find(bone);
        if(i<0) continue;
        XMFLOAT4X4 inv(sk.bones[i].inverse_world);
        XMFLOAT3 q;
        XMStoreFloat3(&q,XMMatrixInverse(nullptr,XMLoadFloat4x4(&inv)).r[3]);
        for(int j=0;j<3;++j) {
            const float* a=basis.L+3*j;
            p[j]=basis.A[j]+a[0]*q.x+a[1]*q.y+a[2]*q.z;
            if(!std::isfinite(p[j]) || std::abs(p[j])>100000) return false;
        }
        return true;
    }
    return false;
}
template<class Read>
std::vector<Attachment> attachments(const c5m::FxsAsset& asset,const c5m::FileInfo& info,
                                    float scale,unsigned allowed,Read read) {
    std::vector<Attachment> out;
    c5m::UnitBasis basis;
    std::string why;
    if(!c5m::unit_basis(info,scale,basis,&why)) return out;
    for(const auto& t:asset.timed_triggers) {
        unsigned mask=allowed&triggerStates(t.state);
        std::vector<uint8_t> data;
        c5m::TriggerSystem sys;
        c5m::Error err;
        if(!mask || !read(t.file,data) ||
           !c5m::parse_ftsxml(reinterpret_cast<const char*>(data.data()),data.size(),sys,&err)) continue;
        for(const auto& f:sys.triggers) {
            if(f.type!=c5m::TriggerType::Effect || f.ec!=1000 || f.time!=0) continue;
            auto e=f.attrs.find("event"),b=f.attrs.find("bone");
            if(e==f.attrs.end() || e->second.find("ART_DEF_VEFFECT_")!=0 || b==f.attrs.end()) continue;
            if(std::find(asset.bones.begin(),asset.bones.end(),b->second)==asset.bones.end()) continue;
            FacilityPoint p;
            float factor=1.f;
            auto attr=f.attrs.find("scale");
            if(attr!=f.attrs.end()) {
                std::istringstream value(attr->second);
                value.imbue(std::locale::classic());
                if(!(value>>factor) || !value.eof() || !(factor>0 && factor<=16.f)) continue;
            }
            if(!bindPoint(info,basis,t.model,b->second,p)) continue;
            Attachment point{e->second,p,mask,factor};
            if(point.event=="ART_DEF_VEFFECT_SPGR_TORCH" || point.event=="ART_DEF_VEFFECT_SPGR_LAMP") {
                auto color=f.attrs.find("color"), power=f.attrs.find("brightness");
                if(color!=f.attrs.end()) {
                    const auto& s=color->second;
                    if(s.size()!=7 || s[0]!='#' || s.find_first_not_of("0123456789abcdefABCDEF",1)!=std::string::npos) continue;
                    for(int i=0;i<3;++i) point.tint[i]=std::stoul(s.substr(1+i*2,2),nullptr,16)/255.f;
                }
                if(power!=f.attrs.end()) {
                    std::istringstream value(power->second);
                    value.imbue(std::locale::classic());
                    auto& v=point.tint[3];
                    if(!(value>>v) || !value.eof() || !(v>=0 && v<=8)) continue;
                }
            }
            out.push_back(point);
        }
    }
    return out;
}
}
