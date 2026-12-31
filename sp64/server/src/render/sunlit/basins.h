#pragma once
#include <cmath>
#include <vector>
#include "c5r/water/water.h"
namespace sunlit {
// SuperPower Gameplay/XML/GlobalDefines.xml: LAKE_MAX_AREA_SIZE = 18.
// Only classify complete components. Unknown neighbours could hide open sea.
template<class Plot,class Project>
void lakes(c5r::water::Mesh& mesh,const Plot* plots,size_t n,int w,int h,bool wrap,Project project) {
    if(!plots||w<=0||h<=0||size_t(w)*h!=n) return;
    const int dq[]={1,1,0,-1,-1,0},dr[]={0,-1,-1,0,1,1};
    std::vector<bool> seen(n);
    std::vector<int> pending;
    for(int start=0;start<w*h;++start) {
        if(seen[start]||!plots[start].known||plots[start].plotType!=3) continue;
        pending.clear();
        pending.push_back(start);
        seen[start]=true;
        bool complete=true;
        for(size_t k=0;k<pending.size();++k) {
            int x=pending[k]%w,y=pending[k]/w;
            for(int d=0;d<6;++d) {
                int ny=y+dr[d];
                if(ny<0||ny>=h) continue;
                int nx=x-(y>>1)+dq[d]+(ny>>1);
                if(wrap) nx=(nx+w)%w;
                if(nx<0||nx>=w) continue;
                int j=ny*w+nx;
                if(!plots[j].known){complete=false;continue;}
                if(seen[j]||plots[j].plotType!=3) continue;
                seen[j]=true;
                pending.push_back(j);
            }
        }
        if(complete && pending.size()<=18)
            for(int cell:pending) {
                float xy[2];project(cell%w,cell/w,xy);
                mesh.lakes.push_back({xy[0],xy[1]});
            }
    }
}

// Packed alongside depth and shore distance: B = inland water, A = river plume.
inline void stamp(std::vector<unsigned char>& data,int w,int h,float dx,float dy,
                  const c5r::heightfield::HeightGrid& grid,const c5r::water::Mesh& mesh) {
    auto paint=[&](float x,float y,float tx,float ty,bool lake,float scale) {
        const int cx=int(std::round((x+grid.ox)/dx)),cy=int(std::round((y+grid.oy)/dy));
        const int rx=int(86*scale/dx)+1,ry=int(86*scale/dy)+1;
        for(int j=cy-ry;j<=cy+ry;++j) {
            if(j<0||j>=h) continue;
            for(int i=cx-rx;i<=cx+rx;++i) {
                int u=grid.wrapX?((i%w+w)%w):i;
                if(u<0||u>=w) continue;
                float a=i*dx-grid.ox-x,b=j*dy-grid.oy-y;
                float along=(a*tx+b*ty)/scale,across=(b*tx-a*ty)/scale;
                if(!lake) across+=.26f*(std::max)(0.f,along);
                float reach=along>0?61.f:29.f;
                float width=14.f+.36f*(std::max)(along,0.f);
                float r=lake?(46.f-std::sqrt(a*a+b*b))/11.f:
                    1.f-along*along/(reach*reach)-across*across/(width*width);
                if(r<=0) continue;
                r=(std::min)(1.f,r);
                auto& dst=data[4*(size_t(j)*w+u)+(lake?2:3)];
                dst=(std::max)(dst,static_cast<unsigned char>(255*r*r*(3-2*r)+.5f));
            }
        }
    };
    for(const auto& p:mesh.lakes) paint(p.x,p.y,1,0,true,1.f);
    for(const auto& p:mesh.mouths) paint(p.x,p.y,p.dx,p.dy,false,p.scale);
}
}
