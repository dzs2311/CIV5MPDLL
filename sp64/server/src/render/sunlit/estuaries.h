#pragma once
#include "c5r/water/water.h"
#include <cmath>
#include <cstring>
#include <vector>
namespace sunlit {
// RGBA: discharge, flow direction XY, inland confluence. Same lattice as shore map.
template<class Grid>
std::vector<unsigned char> estuaries(const Grid& g,const c5r::water::Mesh& m,int w,int h){
    std::vector<unsigned char> out(size_t(w)*h*4);
    if(m.stride!=32 || m.vb.empty() || g.sx<=0 || g.sy<=0)return out;
    struct P{float x,y,z,u,v,s,t,c;};
    const size_t count=m.vb.size()/32;
    auto at=[&](size_t i){P p; std::memcpy(&p,m.vb.data()+32*i,32);return p;};
    auto mid=[&](size_t i,size_t j){
        P a=at(i),b=at(j);
        a.x=(a.x+b.x)*.5f;a.y=(a.y+b.y)*.5f;a.z=(a.z+b.z)*.5f;return a;
    };
    const float sx=g.sx*4,sy=g.sy*4;
    const int radius=int(std::ceil(60.f/(std::max)(.1f,(std::min)(sx,sy))));
    auto stamp=[&](P a,P b,float r,bool inland){
        float dx=b.x-a.x,dy=b.y-a.y,len=std::hypot(dx,dy);
        if(!(len>.1f && len<48.f && std::abs(b.x)<1e7f && std::abs(b.y)<1e7f))return;
        dx/=len;dy/=len;
        int cx=int((b.x+g.ox)/sx),cy=int((b.y+g.oy)/sy);
        if(!inland){
            int ix=int(std::round((b.x+dx*8+g.ox)/g.sx)),iy=int(std::round((b.y+dy*8+g.oy)/g.sy));
            int nx=int(g.samplesX);
            if(g.wrapX) ix=(ix%nx+nx)%nx;
            if(ix<0||ix>=nx||iy<0||iy>=int(g.samplesY)||(g.h[g.index(ix,iy)]>>8)*g.sz>=g.waterZ)return;
        }
        for(int y=(std::max)(0,cy-radius);y<=(std::min)(h-1,cy+radius);++y)
        for(int x=cx-radius;x<=cx+radius;++x){
            if(!g.wrapX && (x<0||x>=w))continue;
            auto p=&out[(size_t(y)*w+(x%w+w)%w)*4];
            float u=x*sx-g.ox-b.x,v=y*sy-g.oy-b.y;
            auto sat=[](float t){return (std::max)(0.f,(std::min)(1.f,t));};
            if(inland){p[3]=(std::max)(p[3],(unsigned char)(255*sat((17-std::hypot(u,v))/9)));continue;}
            float along=u*dx+v*dy,side=v*dx-u*dy;
            float f=sat((along+8)/(r*4+12)),width=r+.36f*(std::max)(0.f,along);
            float density=std::exp(-1.12f*side*side/(width*width))*(1-f*f*(3-2*f))*sat((along+16)/12);
            if(density*255>p[0]+.5f){
                p[0]=(unsigned char)(255*density+.5f);p[1]=(unsigned char)(127.5f*(1+dx));p[2]=(unsigned char)(127.5f*(1+dy));
            }
        }
    };
    for(auto span:m.thin)for(size_t i=span.begin;i+3<span.end && i+3<count;i++){
        P a=at(i),b=at(i+1),c=at(i+2),d=at(i+3);
        if(std::abs(a.t-b.t)<.9f||std::abs(c.t-a.t)>.01f||std::abs(d.t-b.t)>.01f||std::abs(a.s-b.s)>.001f)continue;
        a=mid(i,i+1);b=mid(i+2,i+3);
        if(a.z<b.z)std::swap(a,b);
        if(a.z>=g.waterZ && b.z<g.waterZ && std::hypot(a.x-b.x,a.y-b.y)<5)stamp(a,b,6,false);
    }
    if(m.canalLast && !m.draws.empty()){
        auto draw=m.draws.back();
        if(draw.indexCount<=count)for(size_t i=count-draw.indexCount;i+6<=count;i+=6){
            P a=mid(i,i+1),b=mid(i+5,i+2);
            if(a.s>b.s)std::swap(a,b);
            if(a.s<.001f && b.s>.001f)stamp(b,a,10,false);
            if(a.s>.25f && a.s<.45f && b.s>=.49f)stamp(b,a,10,true);
        }
    }
    return out;
}
}
