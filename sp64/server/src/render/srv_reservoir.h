#pragma once
#include <array>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <vector>

namespace spdam {
inline std::atomic<int>& improvement() { static std::atomic<int> id{-1}; return id; }
struct Pose { float x,y,z,nx,ny; float period=0; int status=0; };
using Layout=std::map<int,Pose>;
inline std::shared_ptr<const Layout>& current() { static std::shared_ptr<const Layout> p; return p; }
inline void publish(std::shared_ptr<const Layout> p) { std::atomic_store(&current(),p); }

template<class Record> int state(const Record& p,int id) {
    if(id<0 || p.improvement!=id || !(p.fow&1)) return 0;
    if(p.improvementState==1) return 1;
    return (p.flags&2) || p.improvementState==3 ? 3 : 2;
}
template<class Record> uint32_t signature(const Record* p,size_t n,int id) {
    if(id<0) return 0;
    uint32_t h=0;
    for(size_t i=0;i<n;++i) if(int s=state(p[i],id))
        h=(h^(uint32_t(i+1)*4u+unsigned(s)))*16777619u;
    return h;
}
inline float smooth(float t) {
    t=(std::max)(0.f,(std::min)(t,1.f));return t*t*(3.f-2.f*t);
}
inline float local(float x,float period) {
    return period>0 ? x-period*std::round(x/period) : x;
}
// Keep the native station order, elevations and UVs. Only move the two banks;
// the terrain cutter and decals subsequently consume the same welded ribbon.
template<class Plan>
bool solve(Plan& plan,int plot,float x,float y,float period,int status,Layout& layout,
           const std::vector<std::vector<std::array<float,2>>>* joins=nullptr) {
    size_t path=0,mid=0;
    float best=32.f*32.f;
    bool found=false;
    for(size_t i=0;i<plan.sections.size();++i) {
        if(!plan.paths[i].bankDecal || plan.paths[i].waterPriority>1) continue;
        auto& row=plan.sections[i];
        if(row.size()<3) continue;
        for(size_t j=0;j<row.size();++j) {
            float dx=local(row[j].centre.x-x,period),dy=row[j].centre.y-y;
            float d=dx*dx+dy*dy;
            if(d<best) {best=d;path=i;mid=j;found=true;}
        }
    }
    if(!found || !status) return false;
    auto& row=plan.sections[path];
    // Main stems run towards their outlet. The left normal is local +X;
    // its counterclockwise perpendicular (local +Y) points upstream.
    const float origin=row[mid].along;
    size_t gate=mid;
    while(gate+1<row.size() && row[gate+1].along-origin<=13.5f) ++gate;
    auto& g=row[gate];
    layout[plot]={x+local(g.centre.x-x,period),g.centre.y,g.surfaceZ,g.normal.x,g.normal.y,period,status};
    if(status==1) return true;
    const float fill=status==3?.42f:1.f;
    for(size_t j=1;j+1<row.size();++j) {
        auto& b=row[j];
        const float t=b.along-origin;
        if(t<-36 || t>26) continue;
        float dx=local(b.centre.x-x,period),dy=b.centre.y-y;
        const float end=smooth((std::min)(b.along-row.front().along,row.back().along-b.along)/10.f);
        for(int side:{1,-1}) {
            const float nx=side*b.normal.x,ny=side*b.normal.y;
            const float base=side>0?b.leftHalf():b.rightHalf();
            if(!(base>.1f)) continue;
            // Intersect the outward ray with a rounded pool and an inset hex.
            const float dot=dx*nx+dy*ny;
            float radius=31.f+.85f*std::sin(.31f*t+side*1.4f+plot%23)+.42f*std::sin(.63f*t+side);
            float edge=std::sqrt((std::max)(0.f,radius*radius-dx*dx-dy*dy+dot*dot))-dot;
            auto clip=[&](float a,float c) {
                float slope=a*nx+c*ny;
                if(slope>.001f) edge=(std::min)(edge,(30.f-a*dx-c*dy)/slope);
            };
            for(float k:{-1.f,1.f}) {clip(k,0);clip(.5f*k,.8660254f);clip(.5f*k,-.8660254f);}
            // Never extend a bank past the intersection of adjacent normals on a tight bend.
            for(size_t q:{j-1,j+1}) {
                const auto& other=row[q];
                float a=other.centre.x-b.centre.x,c=other.centre.y-b.centre.y;
                float turn=side*((b.normal.x-other.normal.x)*a+(b.normal.y-other.normal.y)*c);
                if(turn>.00001f) edge=(std::min)(edge,.89f*(a*a+c*c)/turn);
            }
            const float upstream=smooth((t+34)/12);
            const float downstream=1.f-smooth((b.along-g.along-1.f)/7.f);
            float extra=(std::max)(0.f,edge-base)*upstream*downstream*fill*end;
            // Keep the surveyed opening on the tributary side. The fitted
            // feeder mesh does not move when the reservoir expands.
            if(joins && path<joins->size() && j<(*joins)[path].size())
                extra*=1.f-(*joins)[path][j][side>0?0:1];
            b.pool=(std::max)(b.pool,smooth(extra/8.f));
            (side>0?b.leftFactor:b.rightFactor)*=1.f+extra/base;
        }
    }
    return true;
}
} // namespace spdam
