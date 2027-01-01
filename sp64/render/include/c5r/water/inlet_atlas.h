#pragma once
#include "c5r/water/water.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>

namespace c5r { namespace water { namespace inlet {

// Both stock passes address t5 and t6 with TEXCOORD1. Bake both into the
// same local XY chart; only the opacity is replaced inside the junction.
struct Art {
    std::vector<uint8_t> alpha, rgba;
    bool ready() const { return alpha.size()==128*32 && rgba.size()==64*16*4; }
    void unpack(const uint8_t* bc3, const uint8_t* color, bool bgra) {
        rgba.assign(color,color+64*16*4);
        if (bgra) for (size_t i=0;i<rgba.size();i+=4) std::swap(rgba[i],rgba[i+2]);
        alpha.resize(128*32);
        for (int block=0;block<256;++block) {
            const auto* b=bc3+16*block;
            int table[8]={b[0],b[1],0,0,0,0,0,255};
            const int n=b[0]>b[1]?7:5;
            for (int i=1;i<n;++i) table[i+1]=((n-i)*b[0]+i*b[1])/n;
            uint64_t bits=0;
            for (int i=0;i<6;++i) bits|=uint64_t(b[i+2])<<(8*i);
            for (int i=0;i<16;++i,bits>>=3)
                alpha[(block/32*4+i/4)*128+block%32*4+i%4]=uint8_t(table[bits&7]);
        }
    }
};

inline float limit(float x,float a,float b) { return (std::max)(a,(std::min)(b,x)); }
inline float smooth(float x) {
    x=limit(x,0.f,1.f);
    return x*x*(3-2*x);
}
template<int W,int H,int C>
inline float sample(const std::vector<uint8_t>& src,float u,float v,int channel=0) {
    const float x=limit(u*W-.5f,0.f,float(W-1)), y=limit(v*H-.5f,0.f,float(H-1));
    const int i=int(x),j=int(y);
    auto row=[&](int r) {
        const auto* p=src.data()+(r*W+i)*C+channel;
        return p[0]+(x-i)*(p[i+1<W?C:0]-p[0]);
    };
    return row(j)+(y-j)*(row((std::min)(j+1,H-1))-row(j));
}

using Vertex=std::array<float,8>;
using Tri=std::array<uint32_t,3>;
struct Segment {
    float x,y,dx,dy,inv;
    float distance2(float px,float py) const {
        px-=x; py-=y;
        const float t=limit((px*dx+py*dy)*inv,0.f,1.f);
        px-=t*dx; py-=t*dy;
        return px*px+py*py;
    }
};
struct Atlas {
    static constexpr int tile=192;
    uint32_t width=0,height=0;
    std::vector<uint8_t> opacity,color;
    Mesh mesh;

    // Only the unified river's single, validated, absolute-index draw is eligible.
    bool bake(const Mesh& src,const Art& art) {
        if (!art.ready() || src.inlets.empty() || src.inlets.size()>128 || src.draws.size()!=1 ||
            src.stride!=32 || src.indexFormat!=42 || src.draws[0].baseVertex || src.draws[0].startIndex ||
            size_t(src.draws[0].indexCount)*4!=src.ib.size() || src.ib.size()%12) return false;
        std::vector<Vertex> verts(src.vb.size()/32);
        std::memcpy(verts.data(),src.vb.data(),verts.size()*32);
        std::vector<Tri> tris(src.ib.size()/12),ordinary,local;
        std::memcpy(tris.data(),src.ib.data(),src.ib.size());
        const size_t cols=size_t(std::ceil(std::sqrt(double(src.inlets.size()))));
        width=uint32_t(cols*tile);
        height=uint32_t(((src.inlets.size()+cols-1)/cols)*tile);
        opacity.assign(width*height*4,0);
        color.resize(opacity.size());
        std::vector<std::vector<Tri>> charts(src.inlets.size());
        // Coincident copies on unwelded quads must cancel too.
        using XY=std::pair<float,float>;
        std::map<std::pair<XY,XY>,int> edges;
        for (const auto& tri:tris) {
            float best=1e30f;
            size_t chart=charts.size();
            for (size_t i=0;i<charts.size();++i) {
                const auto centre=src.inlets[i];
                float far2=0,near2=1e30f;
                for (auto id:tri) {
                    const float x=verts[id][0]-centre.x,y=verts[id][1]-centre.y,d=x*x+y*y;
                    far2=(std::max)(far2,d); near2=(std::min)(near2,d);
                }
                const float reach=centre.pool?92.f:47.f;
                if (near2<best && near2<26*26 && far2<reach*reach) { best=near2; chart=i; }
            }
            if (chart==charts.size()) ordinary.push_back(tri);
            else charts[chart].push_back(tri);
            for (int k=0;k<3;++k) {
                const auto& a=verts[tri[k]]; const auto& b=verts[tri[(k+1)%3]];
                XY p{a[0],a[1]},q{b[0],b[1]};
                const auto key=std::minmax(p,q);
                ++edges[key];
            }
        }
        for (size_t i=0;i<charts.size();++i) {
            const auto centre=src.inlets[i];
            // Reservoir faces can extend beyond the ordinary half-tile.
            const float scale=centre.pool?1.f:2.f;
            const int ox=int(i%cols)*tile+tile/2,oy=int(i/cols)*tile+tile/2;
            std::vector<Segment> banks;
            for (const auto& edge:edges) if (edge.second==1) {
                const auto a=edge.first.first,b=edge.first.second;
                const float dx=b.first-a.first,dy=b.second-a.second;
                Segment s{a.first-centre.x,a.second-centre.y,dx,dy,1.f/(dx*dx+dy*dy+1e-8f)};
                if (s.distance2(0,0)<24*24) banks.push_back(s);
            }
            if (banks.empty()) return false;
            std::map<uint32_t,uint32_t> copies;
            for (auto tri:charts[i]) {
                Vertex p[3];
                for (int j=0;j<3;++j) {
                    auto& id=tri[j];
                    p[j]=verts[id];
                    p[j][0]=(p[j][0]-centre.x)*scale; p[j][1]=(p[j][1]-centre.y)*scale;
                    auto& copy=copies[id];
                    if (!copy) {
                        auto v=verts[id];
                        v[5]=(ox+p[j][0])/width; v[6]=(oy+p[j][1])/height;
                        copy=uint32_t(verts.size());
                        verts.push_back(v);
                    }
                    id=copy;
                }
                local.push_back(tri);
                const float bx=p[1][0]-p[0][0],by=p[1][1]-p[0][1];
                const float cx=p[2][0]-p[0][0],cy=p[2][1]-p[0][1],det=bx*cy-by*cx;
                if (std::fabs(det)<1e-7f) continue;
                auto lo=[&](int k){return int(std::floor((std::min)({p[0][k],p[1][k],p[2][k]})));};
                auto hi=[&](int k){return int(std::ceil((std::max)({p[0][k],p[1][k],p[2][k]})));};
                for (int y=lo(1);y<hi(1);++y) for (int x=lo(0);x<hi(0);++x) {
                    const float dx=x+.5f-p[0][0],dy=y+.5f-p[0][1];
                    const float b=(dx*cy-dy*cx)/det,c=(dy*bx-dx*by)/det,a=1-b-c;
                    if ((std::min)({a,b,c})<-.0001f) continue;
                    const float u=a*p[0][5]+b*p[1][5]+c*p[2][5],v=a*p[0][6]+b*p[1][6]+c*p[2][6];
                    const float px=(x+.5f)/scale,py=(y+.5f)/scale;
                    const float radius=std::sqrt(px*px+py*py);
                    const float mix=centre.pool?smooth((13.f-radius)/7.f):smooth((21.f-radius)/8.f);
                    float dist2=36.f;
                    if (mix>0) for (const auto& s:banks) dist2=(std::min)(dist2,s.distance2(px,py));
                    // Narrow tributaries need a shorter feather so their two
                    // fades do not meet before the centre becomes opaque.
                    const float along=px*centre.outwardX+py*centre.outwardY;
                    // The last intact cross-section already flares into the
                    // opening. Cap its estimate at the thin ribbon body width.
                    const float branch=smooth((along+4.f)/9.f);
                    const float fade=5.5f+branch*(limit(centre.branchHalf*.8f,1.25f,1.85f)-5.5f);
                    const float mask=smooth(std::sqrt(dist2)/fade);
                    const float original=sample<128,32,1>(art.alpha,u,v);
                    const size_t idx=((oy+y)*width+(ox+x))*4;
                    opacity[idx]=opacity[idx+1]=opacity[idx+2]=255;
                    opacity[idx+3]=uint8_t(.5f+original*(1-mix)+(centre.pool?229.f:205.f)*mask*mix);
                    // Use one continuous diffuse profile across the weld. The
                    // two ribbons can run in opposite UV directions, so average
                    // the two shores at equal depth, retaining local variation
                    // along the trunk. Preserve stock material alpha and LEAN.
                    const float cross=py*centre.outwardX-px*centre.outwardY;
                    const float waterU=limit(centre.trunkU,.20f,.80f)+cross*.003f;
                    const float shoreV=.05f+.45f*mask;
                    for (int k=0;k<4;++k) {
                        float value=sample<64,16,4>(art.rgba,u,v,k);
                        if (k<3 && mix>0) {
                            const float paired=.5f*(sample<64,16,4>(art.rgba,waterU,shoreV,k)
                                +sample<64,16,4>(art.rgba,waterU,1.f-shoreV,k));
                            value+=mix*(paired-value);
                        }
                        color[idx+k]=uint8_t(.5f+value);
                    }
                }
            }
        }
        if (ordinary.empty() || local.empty()) return false;
        // Extend the last valid texel across the bilinear filtering footprint.
        // Red is a coverage marker until padding is complete.
        for (size_t i=width+1;i+width+1<opacity.size()/4;++i) if (!opacity[4*i]) {
            for (int dy=-1;dy<=1 && !opacity[4*i];++dy) for (int dx=-1;dx<=1;++dx) {
                const size_t j=i+dy*int(width)+dx;
                if (opacity[4*j]!=255) continue;
                std::memcpy(&color[4*i],&color[4*j],4);
                opacity[4*i+3]=opacity[4*j+3];
                opacity[4*i]=1;
                break;
            }
        }
        for (size_t i=0;i<opacity.size();i+=4) opacity[i]=opacity[i+1]=opacity[i+2]=255;
        mesh.stride=32; mesh.indexFormat=42; mesh.ownConstants=src.ownConstants;
        mesh.vb.resize(verts.size()*32); mesh.ib.resize(src.ib.size());
        std::memcpy(mesh.vb.data(),verts.data(),mesh.vb.size());
        std::memcpy(mesh.ib.data(),ordinary.data(),ordinary.size()*12);
        std::memcpy(mesh.ib.data()+ordinary.size()*12,local.data(),local.size()*12);
        auto d=src.draws[0];
        d.indexCount=uint32_t(ordinary.size()*3); mesh.draws.push_back(d);
        d.startIndex=d.indexCount; d.indexCount=uint32_t(local.size()*3);
        d.vertexCount=uint32_t(verts.size()); mesh.draws.push_back(d);
        return true;
    }
};
}}}
