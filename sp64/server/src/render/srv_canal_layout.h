#pragma once
#include <atomic>
#include <memory>
#include <map>
#include <array>
#include <vector>
#include <cmath>
#include "extras/srv_extras.h"

namespace spcanal {
// The landmark layer knows database IDs. The terrain layer owns solved water and bank positions.
inline std::atomic<int>& improvement() { static std::atomic<int> id{-1}; return id; }
// The route-pillage bit is independent. Only a revealed improvement can
// suppress lights, and smoke is live information limited to visible tiles.
inline bool damaged(int actual,int expected,unsigned flags,int state,unsigned fow) {
    return expected>=0 && actual==expected && (fow&1) && ((flags&2) || state==3);
}
struct Pose { int shape; float x,y,z, ax,ay, width,height; float dz=0,dy=0; };
struct Layout {
    srvextras::RiverPlotGrid grid;
    std::vector<std::array<float,3>> mouths, coastGaps;
    std::map<int,std::vector<Pose>> plots;
};
inline std::shared_ptr<const Layout>& current() { static std::shared_ptr<const Layout> p; return p; }
inline void publish(std::shared_ptr<const Layout> p) { std::atomic_store(&current(),p); }

// Axial order E, SE, SW, W, NW, NE. Opposite ports differ by three.
inline int neighbour(int i,int d,int w,int h,bool wrap) {
    static const int dq[]={1,1,0,-1,-1,0}, dr[]={0,-1,-1,0,1,1};
    const int y=i/w, row=y+dr[d];
    if(row<0 || row>=h) return -1;
    int x=i%w-(y>>1)+dq[d]+(row>>1);
    if(wrap) x=(x+w)%w;
    return x<0 || x>=w ? -1 : row*w+x;
}
}
#include "srv_canal_ports.h"
