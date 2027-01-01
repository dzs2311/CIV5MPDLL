#include "c5r/landmarks/broken_span.h"
#include <algorithm>
#include <cctype>
#include "c5r/landmarks/library.h"
#include "c5models/gr2.h"
#include "srv_river_houses.h"
#include <fstream>
#include <cstdio>
int main(int argc,char** argv){
 for(int i=1;i<argc;i++){
 std::ifstream file(argv[i],std::ios::binary);
 std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)),{});
 c5m::FileInfo info;c5m::Error e;
 if(!c5m::read_gr2(data.data(),data.size(),nullptr,info,&e)){puts(e.what.c_str());return 1;}
 using namespace c5r::landmarks;
 FileLayout l;FileBuffers b;
 auto st=layoutFile(info,false,1.f,l);
 if(!st.ok()){puts(st.str().c_str());return 2;}
 st=repackFile(info,l,b);
 if(!st.ok()){puts(st.str().c_str());return 3;}
 std::string name=argv[i]; name=name.substr(name.find_last_of("/\\")+1);
 for(auto& c:name)c=char(std::tolower(static_cast<unsigned char>(c)));
 const int native=srvmodels::riverhouses::crossingState(name);
 if(native!=2) {
   auto type=srvmodels::riverhouses::bridge(name);
   if(!type || l.parts.size()!=1 || b.vertices.empty() || b.indices.empty()) return 15;
   float gap=type->ferry?(native==1?10.f:7.f):(native==1?4.8f:3.18f);
   for(size_t j=0;j<b.vertices.size();j+=20) {
       uint16_t xy[2];std::memcpy(xy,b.vertices.data()+j,4);
       float d=DirectX::PackedVector::XMConvertHalfToFloat(xy[0]);
       if(native==3)d-=.13f*DirectX::PackedVector::XMConvertHalfToFloat(xy[1]);
       if(!std::isfinite(d) || std::abs(d)<gap)return 16;
   }
   printf("%s native state %d OK\n",name.c_str(),native);
   continue;
 }
 // One EXE batch, with no construction scaffold and no other damaged item.
 for(int state:{1,3,2}) {
   std::vector<ModelFile> files(1); files[0].gr2=name;
   srvmodels::riverhouses::Houses houses;
   ModelScene scene; DrawItem parent{};parent.instanceCount=3;
   scene.items.push_back(parent);
   for(int j=0;j<3;++j) {
     scene.rows.push_back({1,0,0,0});scene.rows.push_back({0,1,0,0});
     scene.rows.push_back({0,0,1,0});scene.rows.push_back({float(j*64),0,0,1});
   }
   houses.append(scene,files,{{0,{22,3,0,2,true}},{4,{22,3,0,state,true}},{8,{22,3,0,2,true}}},{true});
   int working=0,damaged=0,smoke=0,whole=0;
   for(auto& d:scene.items) {
     if(d.riverSmokeOnly) ++smoke;
     else if(d.workSpan) { if(d.instRow!=4 || d.instanceCount!=1 || d.brokenSpan)return 12; ++working; }
     else if(d.brokenSpan) { if(d.instRow!=4 || d.instanceCount!=1)return 10; ++damaged; }
     else whole+=int(d.instanceCount);
   }
   if(damaged!=(state==3) || smoke!=damaged || working!=(state==1) || whole+working+damaged!=3)return 11;
 }
 BrokenSpan span;
 auto dst=b.vertices;
 if(!BrokenSpan::supported(name))return 5;
 span.build(l,b,dst);
 if(span.count==0 || span.count%3 || span.first*20!=b.vertices.size() ||
    !std::equal(b.vertices.begin(),b.vertices.end(),dst.begin()))return 6;
 bool left=false,right=false;
 for(size_t j=span.first;j<span.first+span.count;++j) {
    uint16_t xy[2]; std::memcpy(xy,dst.data()+j*20,4);
    float x=DirectX::PackedVector::XMConvertHalfToFloat(xy[0])-.13f*DirectX::PackedVector::XMConvertHalfToFloat(xy[1]);
    if(std::abs(x)<3.19f)return 7;
    if(j%3==span.first%3) { left|=x<0;right|=x>0; }
    else { uint16_t prev[2];std::memcpy(prev,dst.data()+(j-1)*20,4);
        if(x*(DirectX::PackedVector::XMConvertHalfToFloat(prev[0])-.13f*DirectX::PackedVector::XMConvertHalfToFloat(prev[1]))<0)return 8; }
 }
 if(!left||!right)return 9;
 BrokenSpan work;
 auto before=dst;
 work.build(l,b,dst,true);
 if(!work.count || work.count%3 || work.first*20!=before.size() ||
    !std::equal(before.begin(),before.end(),dst.begin()))return 13;
 for(size_t j=work.first;j<work.first+work.count;++j) {
   uint16_t x;std::memcpy(&x,dst.data()+j*20,2);
   if(std::abs(DirectX::PackedVector::XMConvertHalfToFloat(x))<4.8f)return 14;
 }
 float low=1000,high=-1000;
 for(size_t j=0;j<b.vertices.size();j+=20) {
   uint16_t x;std::memcpy(&x,b.vertices.data()+j,2);
   float a=DirectX::PackedVector::XMConvertHalfToFloat(x);
   low=(std::min)(a,low);high=(std::max)(a,high);
 }
 printf("%s %.1f..%.1f %zu parts %zu bytes\n",name.c_str(),low,high,l.parts.size(),b.vertices.size());
 }
 return (argc==9 || argc==19)?0:4;
}
