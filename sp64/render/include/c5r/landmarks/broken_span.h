#pragma once
#include "c5r/landmarks/library.h"
#include <DirectXPackedVector.h>
#include <array>
#include <cmath>
#include <cstring>
#include <algorithm>

namespace c5r { namespace landmarks {
struct BrokenSpan {
    uint32_t first=0,count=0;
    using Vertex=std::array<float,10>;
    // Clipping instead of discarding whole faces keeps long deck and cable
    // triangles attached to their own bank. Local X is always the span axis.
    static float distance(const Vertex& p,float side) {
        return side*(p[0]-.13f*p[1]) - 3.2f;
    }
    static bool supported(const std::string& name) {
        return name=="spgr_timber.gr2" || name=="spgr_stockade.gr2" ||
               name=="spgr_stone.gr2" || name=="spgr_fort.gr2" ||
               name=="spgr_rail.gr2" || name=="spgr_armouredrail.gr2" ||
               name=="spgr_cablestayed.gr2" || name=="spgr_bunker.gr2";
    }
    template<class Buffers>
    void build(const FileLayout& layout,const Buffers& src,std::vector<uint8_t>& dst,bool work=false) {
        if(layout.parts.size()!=1 || layout.form!=VertexForm::Half20 || dst.size()%20) return;
        const auto& key=layout.parts[0].key;
        const size_t stride=layout.indexBytes;
        if((stride!=2 && stride!=4) || key.indexCount%3 ||
           size_t(key.firstIndex)+key.indexCount>src.indices.size()/stride) return;
        std::vector<uint8_t> out;
        auto pack=[&](const Vertex& p) {
            uint16_t packed[10];
            for(int i=0;i<10;++i) packed[i]=DirectX::PackedVector::XMConvertFloatToHalf(p[i]);
            auto bytes=reinterpret_cast<const uint8_t*>(packed);
            out.insert(out.end(),bytes,bytes+20);
        };
        auto emit=[&](Vertex p,float side) {
            if(!work) {
                float falloff=(std::max)(0.f,1.f-distance(p,side)/4.5f);
                // Uneven fracture, with the torn ends drooping towards the water.
                p[0]+=side*falloff*(.34f+.28f*std::sin(p[1]*3.1f+p[2]*1.7f));
                p[2]-=falloff*falloff*(1.65f+.32f*std::cos(p[1]*2.7f));
            }
            pack(p);
        };
        auto cut=[&](const Vertex& p,float side) {
            return work ? side*p[0]-6.f : distance(p,side);
        };
        for(size_t t=0;t<key.indexCount;t+=3) {
            Vertex v[3];
            for(int i=0;i<3;++i) {
                uint32_t id=0;
                std::memcpy(&id,src.indices.data()+(key.firstIndex+t+i)*stride,stride);
                int64_t j=int64_t(id)+key.baseVertex;
                if(j<0 || size_t(j)>=src.vertices.size()/20) return;
                uint16_t a[10]; std::memcpy(a,src.vertices.data()+size_t(j)*20,20);
                for(int k=0;k<10;++k) v[i][k]=DirectX::PackedVector::XMConvertHalfToFloat(a[k]);
            }
            for(float side:{-1.f,1.f}) {
                Vertex clipped[4]; int n=0;
                for(int i=0;i<3;++i) {
                    const Vertex& p=v[i]; const Vertex& q=v[(i+1)%3];
                    const float a=cut(p,side),b=cut(q,side);
                    if(a>=0) clipped[n++]=p;
                    if((a<0)!=(b<0)) {
                        const float u=a/(a-b);
                        for(int k=0;k<10;++k) clipped[n][k]=p[k]+(q[k]-p[k])*u;
                        ++n;
                    }
                }
                for(int i=2;i<n;++i) {emit(clipped[0],side);emit(clipped[i-1],side);emit(clipped[i],side);}
            }
        }
        if(out.empty()) return;
        // Each crossing keeps its own material. Use flat-faced blocks for
        // falsework or fallen masonry and leave the middle channel clear.
        auto block=[&](float x,float y,float z,float dx,float dy,float dz) {
            float mid[]={x,y,z},half[]={dx,dy,dz};
            for(int axis=0;axis<3;++axis) for(float sign:{-1.f,1.f}) {
                int u=(axis+1)%3,v=(axis+2)%3;
                for(int i:{0,1,2,0,2,3}) {
                    Vertex p={x,y,z,1,0,0,0,0,0,0};
                    p[axis]+=sign*half[axis];
                    p[4+axis]=sign;
                    float a=(i==1||i==2)?1.f:-1.f,b=i>=2?1.f:-1.f;
                    p[u]=mid[u]+sign*a*half[u];
                    p[v]=mid[v]+b*half[v];
                    p[8]=.42f+.018f*a; p[9]=.41f+.018f*b;
                    pack(p);
                }
            }
        };
        for(float side:{-1.f,1.f}) {
            if(work) {
                block(side*6.5f,0,-1.f,.68f,2.6f,2.6f);
                for(float y:{-3.6f,3.6f}) {
                    for(float x:{5.2f,7.6f}) block(side*x,y,.2f,.14f,.14f,4.7f);
                    for(float z:{.6f,2.6f,4.5f}) block(side*6.4f,y,z,1.55f,.16f,.12f);
                }
                for(float x:{5.2f,5.7f,6.2f}) block(side*x,0,2.35f,.22f,3.9f,.13f);
            } else {
                for(int i=0;i<7;++i) {
                    float y=(i-3)*.76f;
                    block(side*(3.99f+.26f*(i%3))+.13f*y,y,-.6f+.24f*(i%4),
                          .43f,.48f,.7f+.13f*(i%3));
                }
            }
        }
        first=uint32_t(dst.size()/20); count=uint32_t(out.size()/20);
        dst.insert(dst.end(),out.begin(),out.end());
    }
};
}}
