#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <mutex>

namespace srveffects {
constexpr const char* kPillageSmoke="ART_DEF_VEFFECT_PILLAGED_SMOKE_01";
using SmokePoint=std::array<float,3>;
using SmokeKey=std::array<int,3>;
inline SmokeKey smokeKey(const SmokePoint& p) {
    return {{int(std::round(p[0]*8)),int(std::round(p[1]*8)),int(std::round(p[2]*8))}};
}
// The landmark tap owns positions. The trigger stream alone owns handles.
// A missing or disabled stream leaves the renderer's local particles enabled.
struct SmokeMailbox {
    std::mutex lock;
    std::map<SmokeKey,SmokePoint> wanted;
    std::set<SmokeKey> accepted;
    uint64_t serial=0;
    void clear() {
        std::lock_guard<std::mutex> guard(lock);
        wanted.clear(); accepted.clear(); ++serial;
    }
};
inline SmokeMailbox& smokeMailbox() { static SmokeMailbox m; return m; }

struct FacilityEffects {
    struct Live { uint32_t handle; double sent; };
    std::map<SmokeKey,Live> live;
    uint64_t serial=0;
    double lastTap=-1;
    template<class Emitter>
    void sync(SmokeMailbox& box,Emitter& em,double now,bool enabled) {
        std::lock_guard<std::mutex> guard(box.lock);
        if(serial!=box.serial) { serial=box.serial; lastTap=now; }
        const bool fresh=enabled && lastTap>=0 && now>=lastTap && now-lastTap<1500;
        const float q[]={0,0,0,1};
        box.accepted.clear();
        for(auto it=live.begin();it!=live.end();) {
            auto p=box.wanted.find(it->first);
            auto& ent=it->second;
            if(!fresh || p==box.wanted.end() || now<ent.sent || now-ent.sent>20000) {
                if(em.propStop(ent.handle,-1,-1,-1) || !enabled) it=live.erase(it);
                else ++it;
                continue;
            }
            // The shell watchdog expires 25 seconds after the last update.
            if(now-ent.sent>=5000 && em.propMove(ent.handle,-1,-1,-1,p->second.data(),q)) ent.sent=now;
            box.accepted.insert(it->first);
            ++it;
        }
        if(!fresh) return;
        for(auto& p:box.wanted) {
            if(live.size()>=128) break;
            if(live.count(p.first)) continue;
            uint32_t h=em.facilitySmoke(p.second.data());
            if(h) {live[p.first]={h,now};box.accepted.insert(p.first);}
        }
    }
};
}
