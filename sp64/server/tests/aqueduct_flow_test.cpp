#include "c5r/landmarks/river_motion.h"
#include <cassert>
using namespace c5r::landmarks::river_motion;
int main() {
    std::vector<uint8_t> vb(20*32);
    for(unsigned i=0;i<32;++i) {
        uint16_t v=DirectX::PackedVector::XMConvertFloatToHalf(i*.125f);
        std::memcpy(vb.data()+20*i+18,&v,2);
    }
    for(auto n:{"straight","turn60","turn120","spur"}) {
        auto strips=animatedStrips(std::string("spgr_aq")+n+"water.gr2",vb);
        assert(strips.size()==1);
        auto& strip=strips[0];
        for(unsigned k=0;k<300;++k) {
            double t=k/30.;
            strip.current(t);
            for(unsigned i=0;i<32;++i) {
                assert(std::memcmp(strip.data.data()+20*i,vb.data()+20*i,18)==0);
                uint16_t v;
                std::memcpy(&v,strip.data.data()+20*i+18,2);
                assert(std::abs(DirectX::PackedVector::XMConvertHalfToFloat(v)-(i*.125-std::fmod(t*.31,1.)))<.002);
            }
        }
    }

    using namespace DirectX::PackedVector;
    std::vector<uint8_t> basin;
    for(float x:{-6.44f,0.f,6.44f}) for(float t:{0.f,.5f,1.f}) {
        uint16_t h[10]={XMConvertFloatToHalf(x),XMConvertFloatToHalf(-9.44f-4*t),
            XMConvertFloatToHalf(10.f-6.5f*t*t),0,0,0,0,0,XMConvertFloatToHalf(.70f),
            XMConvertFloatToHalf(.761963f+.226074f*t)};
        auto a=reinterpret_cast<uint8_t*>(h);
        basin.insert(basin.end(),a,a+20);
    }
    auto jets=animatedStrips("spgr_aqbasinwater.gr2",basin);
    assert(jets.size()==1 && jets.front().points.size()==9);
    auto& j=jets.front();
    for(int k=0;k<300;++k) {
        j.spill(k/30.,true);
        for(int i=0;i<9;++i) {
            auto a=j.data.data()+20*i,b=basin.data()+20*i;
            assert(std::memcmp(a+16,b+16,4)==0);
            if(i%3!=1) assert(std::memcmp(a,b,20)==0);
        }
    }
    assert(j.data!=basin);

    // Short and long intakes on both banks. Match the full-width terminal
    // cross-section, and check that the centreline never doubles back.
    for(float angle:{-1.047f,-.785f,0.f,.785f,1.047f}) for(float aspect:{.35f,.84f,1.2f}) {
        std::vector<uint8_t> arc(33*20);
        for(int i=0;i<=32;++i) {
            uint16_t x=XMConvertFloatToHalf(float(i));
            std::memcpy(arc.data()+20*i,&x,2);
        }
        bendSpur(arc,angle,aspect);
        float prev=-1;
        for(int i=0;i<=32;++i) {
            uint16_t pt[2];std::memcpy(pt,arc.data()+20*i,4);
            float x=XMConvertHalfToFloat(pt[0]);
            assert(x>prev);prev=x;
            if(!i || i==32) assert(x==i && XMConvertHalfToFloat(pt[1])==0);
        }
        for(float side:{-1.896f,-1.338f,1.338f,1.896f}) {
            uint16_t pt[]={XMConvertFloatToHalf(32),XMConvertFloatToHalf(side)};
            std::vector<uint8_t> end(20);std::memcpy(end.data(),pt,4);
            bendSpur(end,angle,aspect);std::memcpy(pt,end.data(),4);
            assert(std::abs((XMConvertHalfToFloat(pt[0])-32)*aspect+side*std::sin(angle))<.02f);
            assert(std::abs(XMConvertHalfToFloat(pt[1])-side*std::cos(angle))<.002f);
        }
    }

    // Half20 rounding occurs before the socket is cut. Test the water edge,
    // both curb faces and both shoulders against actual bent spur vertices.
    constexpr float step=6.28318530718f/128;
    for(int deg=0;deg<360;++deg) {
        const float a=deg*.01745329252f;
        for(int kind=0;kind<3;++kind) for(int side:{-1,1}) {
            float radius=kind==0?4.4f:kind==1?4.38f:4.98f;
            float width=kind==0?1.338f:kind==1?1.304f:1.896f;
            float t=(std::round(a/step)+2*side)*step;
            uint16_t pt[]={XMConvertFloatToHalf(radius*std::cos(t)-1.84f),
                           XMConvertFloatToHalf(radius*std::sin(t)-7.12f),
                           XMConvertFloatToHalf(kind?28.5625f:27.916967f)};
            std::vector<uint8_t> v(20);std::memcpy(v.data(),pt,6);
            openTank(v,{a+3.14f,a});std::memcpy(pt,v.data(),6);
            float x=XMConvertHalfToFloat(pt[0])+1.84f,y=XMConvertHalfToFloat(pt[1])+7.12f;
            for(float aspect:{.18f,.5f,1.f,1.4f}) {
                uint16_t end[]={0,XMConvertFloatToHalf(side*width),XMConvertFloatToHalf(kind?28.433f:27.916967f)};
                std::memcpy(v.data(),end,6);
                bendSpur(v,(deg%121-60)*.01745329252f,aspect,true);
                std::memcpy(end,v.data(),6);
                assert(end[0]==0 && end[2]==pt[2]);
                assert(std::abs(x*std::cos(a)+y*std::sin(a)-4.875f)<.006f);
                assert(std::abs(y*std::cos(a)-x*std::sin(a)-XMConvertHalfToFloat(end[1]))<.006f);
            }
        }
    }
}
