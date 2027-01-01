#include "../../../src/extras/units/srv_river_palette.h"
#include "c5models/anim.h"
#include <cstdio>
#include <limits>
using namespace river_placement;
#define CHECK(x) do { if(!(x)) { std::printf("failed line %d\n",__LINE__); return 1; } } while(false)
int main() {
    NativeSample u;
    u.visible=u.alive=u.boat=u.anchored=u.matched=true;
    u.root={101,30,3}; u.dock={99,40,4}; u.yaw=.4f; u.berthYaw=-.7f; u.scale=.6f;
    const float root[]={101,30,3}, dock[]={99,40,4};
    std::vector<c5m::Row34> skin(2), original, expected;
    skin[0]={1,0,0,0, 0,1,0,0, 0,0,1,0};
    for(float swing : {-1.f,1.f}) {
        skin[1]={0,-swing,0,2, swing,0,0,3, 0,0,1,-1};
        c5m::palette_rows(skin,2,u.yaw,root,original);
        c5m::palette_rows(skin,2*u.scale,u.berthYaw,dock,expected);
        std::vector<float> src(3*392,-77);
        for(unsigned slot : {0u,2u})
            for(unsigned k : {0u,1u})
                std::copy_n(original[k].data(),12,src.data()+392*slot+8+372*k);
        auto dst=src;
        DrawKey key{12,42,0};
        auto apply=[&](DrawKey d) {
            return placePalette(u,key,d,0x80000001u,src.data(),dst.data(),src.size());
        };
        CHECK(!apply({11,42,0}) && !apply({12,43,0}) && !apply({12,42,1}));
        CHECK(!placePalette(u,key,key,1,src.data(),dst.data(),391));
        u.fighting=true; CHECK(!apply(key)); u.fighting=false;
        float saved=src[391]; src[391]=std::numeric_limits<float>::quiet_NaN();
        CHECK(!apply(key));
        src[391]=saved;
        CHECK(dst==src);
        for(unsigned slot : {0u,2u}) {
            key.slot=slot;
            CHECK(apply(key) && apply(key));
        }
        for(unsigned i=0;i<src.size();++i) {
            unsigned j=i%392;
            if(i/392==1 || j<8 || (j>=20 && j<380)) CHECK(dst[i]==src[i]);
            else {
                unsigned col=(j-8)%12;
                float ref=expected[j>=380][col];
                // Native vertices already include the original database scale.
                CHECK(std::fabs(dst[i]-ref*(col%4==3 ? 1.f : u.scale))<.0001f);
            }
        }
    }
    RiverUpload src{8,19,std::vector<float>(7*392,0),{{4,0,1},{2,5},{6,3},{0}}}, dst{};
    std::vector<FigurePart> parts;
    for(unsigned slot=1;slot<=6;++slot) {
        parts.push_back({{8,19,slot},1,23,(slot-1)/3,1});
        auto p=src.palette.data()+slot*392+8;
        p[0]=p[5]=p[10]=1;
        p[3]=u.root.x; p[7]=u.root.y; p[11]=u.root.z;
    }
    auto run=[&](unsigned visible=3) {
        return prepareTransport(src,dst,u,1,23,true,"ART_DEF_UNIT_GALLEY",2,visible,
                                true,{105,32,3},3,parts);
    };
    auto stock=[&](){return src.palette==dst.palette && src.draws==dst.draws;};
    CHECK(run());
    CHECK((dst.draws==std::vector<std::vector<unsigned>>{{0,1},{2},{3},{0}}));
    u.walking=true; u.waterZ=7;
    CHECK(run() && dst.palette[392+11]==105 && dst.palette[392+15]==32 && dst.palette[392+19]==7);
    u.fighting=true; CHECK(!run() && stock()); u.fighting=false;
    u.anchored=false; CHECK(!run() && stock()); u.anchored=true;
    parts[1].owner=2; CHECK(!run() && stock()); parts[1].owner=1;
    parts[1].key.frame=7; CHECK(!run() && stock()); parts[1].key.frame=8;
    auto complete=parts;
    parts.erase(parts.begin()+5);
    parts.erase(parts.begin()+2);
    CHECK(!run() && stock());
    parts=complete;
    parts.pop_back(); CHECK(!run() && stock());
    parts.push_back({{8,19,6},1,23,1,1});
    parts.erase(parts.begin(),parts.begin()+3);
    src.draws={{4,0},{5},{6},{0}};
    CHECK(run(2) && dst.draws==src.draws && dst.palette[4*392+11]==105);
    std::puts("river palette PASS");
}
