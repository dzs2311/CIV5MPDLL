#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <mutex>
#include <string>
#include <utility>

namespace srveffects {
using FacilityPoint=std::array<float,3>;
struct FacilityKey {
    std::string event;
    std::array<int,3> position;
    float scale;
    bool operator<(const FacilityKey& other) const {
        if(scale!=other.scale) return scale<other.scale;
        return event==other.event ? position<other.position : event<other.event;
    }
};
inline FacilityKey facilityKey(const FacilityPoint& p,const std::string& event,float scale=1.f) {
    return {event,{int(std::round(p[0]*8)),int(std::round(p[1]*8)),int(std::round(p[2]*8))},scale};
}
// The landmark tap owns positions. The trigger stream alone owns handles.
// Missing routes suspend playback until the native stream is available.
struct FacilityMailbox {
    std::mutex lock;
    std::map<FacilityKey,FacilityPoint> wanted;
    uint64_t serial=0;
    void clear() {
        std::lock_guard<std::mutex> guard(lock);
        wanted.clear(); ++serial;
    }
};
inline FacilityMailbox& facilityMailbox() { static FacilityMailbox m; return m; }

struct FacilityEffects {
    struct Live { uint32_t handle; double sent; };
    std::map<FacilityKey,Live> live;
    uint64_t serial=0;
    double lastTap=-1;
    template<class Emitter,class Valid>
    void sync(FacilityMailbox& box,Emitter& em,double now,bool enabled,Valid valid) {
        std::lock_guard<std::mutex> guard(box.lock);
        if(serial!=box.serial) { serial=box.serial; lastTap=now; }
        const bool fresh=enabled && lastTap>=0 && now>=lastTap && now-lastTap<1500;
        const float q[]={0,0,0,1};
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
            ++it;
        }
        if(!fresh) return;
        for(auto& p:box.wanted) {
            if(live.size()>=128) break;
            if(live.count(p.first) || !valid(p.first.event)) continue;
            uint32_t h=em.facilityEffect(p.first.event,p.second.data(),p.first.scale);
            if(h) {live[p.first]={h,now};}
        }
    }
};
}
