#include "c5r/landmarks/river_motion.h"
#include <cassert>
#include <cstdio>
using namespace DirectX::PackedVector;
using namespace c5r::landmarks::river_motion;
int main(){
    std::vector<uint8_t> data(20*12);
    unsigned i=0;
    for(float x:{-5.f,-1.3f,1.3f,5.f}) for(float t:{0.f,.5f,1.f}) {
        uint16_t v[10]={XMConvertFloatToHalf(x),XMConvertFloatToHalf(-3*t),XMConvertFloatToHalf(1-t*t)};
        v[9]=XMConvertFloatToHalf(t);
        std::memcpy(&data[20*i++],v,20);
    }
    auto strips=animatedStrips("spgr_damflow0.gr2",data);
    assert(strips.size()==1 && animatedStrips("spgr_damfoam0.gr2",data).empty());
    auto& s=strips.front();
    auto get=[&](int row,int offset){
        uint16_t h;std::memcpy(&h,&s.data[20*row+offset],2);return XMConvertHalfToFloat(h);
    };
    float last[4]={};
    for(int tick=0;tick<300;tick++){
        s.spill(101234.0+tick/30.);
        for(int j=0;j<4;j++){
            int k=j*3;
            assert(get(k,2)==0 && get(k,4)==1 && get(k+2,4)==0);
            assert(std::abs(get(k+1,4)-.75f)<.107f);
            assert(std::abs(get(k+2,18)-get(k,18)-1.02f)<.002f);
            float v=get(k,18),delta=last[j]-v;
            if(delta<0)delta+=1;
            if(tick)assert(delta>.036f && delta<.044f);
            last[j]=v;
        }
    }
    puts("4 lips pinned, downstream UV travel and pool contacts passed 300 ticks");
}
