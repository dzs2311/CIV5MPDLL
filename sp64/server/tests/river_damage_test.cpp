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
 }
 // A plot event can precede the new native mesh. Never replace the tapped
 // file or split its batch. FX are submitted separately from the draw list.
 for(int state:{1,3,2}) {
   std::vector<ModelFile> files(3);
   files[0].gr2=name;
   const std::string base=name.substr(0,native==2?name.size()-4:name.rfind('_'));
   for(int k:{1,2}) {
     files[k].gr2=base+(k==1?"_work.gr2":"_ruin.gr2");
     files[k].ok=true;
     files[k].layout=l;
   }
   srvmodels::riverhouses::Houses houses;
   ModelScene scene; DrawItem parent{};parent.instanceCount=3;
   scene.items.push_back(parent);
   for(int j=0;j<3;++j) {
     scene.rows.push_back({1,0,0,0});scene.rows.push_back({0,1,0,0});
     scene.rows.push_back({0,0,1,0});scene.rows.push_back({float(j*64),0,0,1});
   }
   houses.append(scene,files,{{0,{22,3,0,2,true}},{4,{22,3,0,state,true}},{8,{22,3,0,2,true}}},std::vector<bool>(files.size(),true));
   if(scene.items.size()!=1 || scene.rows.size()!=12)return 11;
   const auto& d=scene.items.front();
   if(d.file!=0 || d.instRow!=0 || d.instanceCount!=3)return 18;
 }
 printf("%s mixed states OK\n",name.c_str());
 }
 return (argc==9 || argc==19 || argc==28)?0:4;
}
