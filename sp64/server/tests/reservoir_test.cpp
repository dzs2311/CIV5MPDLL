#include "../src/render/srv_reservoir.h"
#include <cassert>
#include <iostream>
struct Point {float x,y;};
struct Station {
    Point centre,normal;
    float along,surfaceZ,leftFactor,rightFactor,pool=0.f;
    float leftHalf() const {return leftFactor*10;}
    float rightHalf() const {return rightFactor*10;}
};
struct Path {bool bankDecal;int waterPriority;};
struct Plan {std::vector<Path> paths;std::vector<std::vector<Station>> sections;};
struct Record {int improvement,fow,flags,improvementState;};
int main(){
    Record r{7,1,0,-1};
    auto hash=spdam::signature(&r,1,7);
    assert(hash && !spdam::signature(&r,1,-1));
    r.flags=2;assert(spdam::signature(&r,1,7)!=hash && spdam::state(r,7)==3);
    r.flags=0;r.fow=0;assert(!spdam::signature(&r,1,7));
    Plan p{{{true,0}},{{}}};
    for(int i=-48;i<=48;i+=2) p.sections[0].push_back({{0,float(-i)},{1,0},float(i+48),11,1,1});
    spdam::Layout sites;
    for(int state:{1,2,3}){
        auto q=p;
        assert(spdam::solve(q,7,8192,0,8192,state,sites));
        assert(sites.at(7).y==-12 && sites.at(7).x==8192);
        auto& s=q.sections[0];
        assert(s[24].surfaceZ==11 && s[39].leftHalf()==10 && s.front().rightHalf()==10);
        float w=s[24].leftHalf();
        assert(state==1?w==10:state==2?w>27:w>12 && w<22);
    }
    auto joined=p;
    std::vector<std::vector<std::array<float,2>>> joins(1);
    joins[0].resize(p.sections[0].size());
    joins[0][24]={1.f,0.f};
    assert(spdam::solve(joined,7,0,0,8192,2,sites,&joins));
    assert(joined.sections[0][24].leftHalf()==10 && joined.sections[0][24].rightHalf()>27);
    // Optional offline playback: centre, section count and surveyed cross sections.
    float x,y;int count;
    while(std::cin>>x>>y>>count){
        auto& row=p.sections[0];row.resize(count);
        for(auto& a:row) std::cin>>a.centre.x>>a.centre.y>>a.normal.x>>a.normal.y>>a.along>>a.leftFactor>>a.rightFactor;
        assert(spdam::solve(p,7,x,y,8192,2,sites));
        auto v=sites.at(7);std::cout<<v.x<<" "<<v.y<<" "<<v.nx<<" "<<v.ny<<"\n";
        for(auto& a:row) std::cout<<a.leftHalf()<<" "<<a.rightHalf()<<"\n";
    }
}
