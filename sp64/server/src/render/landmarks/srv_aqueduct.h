#pragma once
#include <cmath>
#include <atomic>
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>

namespace spaq {
struct Bed {
    float dx,dy,z,angle,width,depth,dzX,dzY;
    unsigned variant;
};
using Beds=std::unordered_map<int,std::vector<Bed>>;
inline std::shared_ptr<Beds>& crops(){static std::shared_ptr<Beds> beds;return beds;}
inline std::string cropName(int i){return "sp_aq_crop"+std::to_string(i)+".gr2";}
inline std::atomic<int>& canalPlot(){static std::atomic<int> id{-1};return id;}
inline std::atomic<int>& wheelPlot(){static std::atomic<int> id{-1};return id;}
// Four consecutive files per module: finished, construction, ruin, water.
enum Part { Wheel=0, Straight=4, Bend60=8, Bend120=12, Divider=16, Basin=20, Spur=24, Rotor=28 };
// Wheel local +X faces into the water, so its foundation lies on -X.
// Compare the actual edge socket with the river section, not the hex centre.
inline int wheelFacing(float dx,float dy,float nx,float ny)
{
    return dx*nx+dy*ny>0 ? -1 : 1;
}
// The spur runs along the chord, but its cut faces follow the adjacent
// hex socket. Limit shear for grazing/backward links to prevent inversion.
inline float socketAngle(float chord,float edge)
{
    const float delta=std::atan2(std::sin(edge-chord),std::cos(edge-chord));
    constexpr float limit=1.04719755f;
    return chord+(delta>limit?limit:delta<-limit?-limit:delta);
}
struct Route { int part, rotation; };
inline Route route(unsigned mask)
{
    int a=-1,b=-1;
    for(int i=0;i<6;++i) if(mask&(1u<<i)) {
        if(a<0) a=i;
        else if(b<0) b=i;
        else return {Divider,a};
    }
    if(a<0) return {Straight,0};
    if(b<0) return {Basin,(a+5)%6};
    // Input is local -X. The positive bend goes from +X towards +Y.
    int separation=b-a;
    if(separation>3) {b=a;separation=6-separation;}
    return {separation==3?Straight:separation==2?Bend60:Bend120,(b+3)%6};
}
}

