#include "../src/render/landmarks/srv_aqueduct.h"
#include <cassert>
#include <initializer_list>
int main() {
    using namespace spaq;
    for(int i=0;i<6;++i) for(int deg=-180;deg<=180;++deg) {
        float edge=i*1.04719755f, chord=edge+deg*.0174532925f;
        float cut=socketAngle(chord,edge);
        assert(std::cos(cut-chord)>.4999f);
        if(std::abs(deg)<=60) for(float y:{-2.12f,-1.896f,-1.338f,1.338f,1.896f,2.12f})
            assert(std::hypot(y*(std::sin(cut)-std::sin(edge)),y*(std::cos(cut)-std::cos(edge)))<.00001f);
    }
    for(int x=-3;x<=3;++x) for(int y=-3;y<=3;++y) {
        if(!x && !y) continue;
        for(int dx=-4;dx<=4;++dx) for(int dy=-4;dy<=4;++dy) {
            const int side=wheelFacing(float(dx),float(dy),float(x),float(y));
            assert(-side*(dx*x+dy*y)>=0);
            if(dx*x+dy*y) assert(side==-wheelFacing(float(-dx),float(-dy),float(x),float(y)));
        }
    }
    for(unsigned mask=0;mask<64;++mask) {
        unsigned count=0;
        for(unsigned i=0;i<6;++i) count+=(mask>>i)&1u;
        Route r=route(mask);
        assert(r.rotation>=0 && r.rotation<6);
        auto edge=[&](int offset){return 1u<<((r.rotation+offset)%6);};
        if(count==0) assert(r.part==Straight);
        if(count==1) assert(r.part==Basin && mask==edge(1));
        if(count>=3) assert(r.part==Divider);
        if(count==2) {
            assert(r.part==Straight || r.part==Bend60 || r.part==Bend120);
            assert(mask==(edge(3)|edge(r.part==Straight?0:r.part==Bend60?1:2)));
        }
    }
}
