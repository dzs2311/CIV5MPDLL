#include <filesystem>
#include <fstream>
#include <iostream>
#include "c5models/gr2.h"
#include "srv_river_houses.h"
using namespace srvmodels::riverhouses;
using namespace c5r::landmarks;
std::vector<uint8_t> readfile(std::filesystem::path path){
 std::ifstream f(path,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};
}
int main(int argc,char** argv){
 if(argc!=2)return 2;
 std::filesystem::path root=argv[1];
 c5m::StringDatabase strings;c5m::Error err;
 for(auto& file:std::filesystem::directory_iterator(root/"gsd")){
 if(file.path().extension()!=".gsd")continue;
 auto data=readfile(file.path());strings.add_gsd(data.data(),data.size(),&err);}
 Houses houses;int slot=0;
 for(auto name:{"rennlighthouse.gr2","indlighthouse.gr2","med_trading_post1.gr2","mod_trading_post1.gr2"}){
 auto data=readfile(root/"models_all"/name);
 c5m::FileInfo info;ModelFile f;FileBuffers buffers;
 f.ok=c5m::read_gr2(data.data(),data.size(),&strings,info,&err)&&layoutFile(info,false,1,f.layout).ok()&&repackFile(info,f.layout,buffers).ok();
 houses.selectShore(slot,slot,f,buffers);
 auto& fit=houses.shore[slot++];
 std::cout<<name<<" "<<fit.parts.size()<<"/"<<f.layout.parts.size()<<" scale "<<fit.scale<<" base "<<fit.base<<std::endl;
 }
 if(houses.resources.size()!=4)return 1;
 for(int i=0;i<4;i++) if(houses.shore[i].parts.size()!=(i<2?2u:1u))return 3;
 houses.boats={{0,1,2,3}};
 for(int era=0;era<4;++era) for(int state=1;state<=3;++state)
 for(auto name:{"spgr_ferry.gr2","spgr_timber.gr2","spgr_rail.gr2"}){
  auto type=bridge(name);if(!type)return 4;
  ModelScene scene;DrawItem item{};
  houses.appendBoats(scene,item,{22.f,3,era,state,true},{0,0,0,1},1,0,1,std::vector<bool>(4,true),*type);
  bool ferry=type->ferry&&state==2;
  if(scene.items.size()!=1||scene.rows.size()!=(ferry?8:4))return 5;
  if((scene.items[0].ferryTravel>0)!=ferry)return 6;
  if((scene.rows[0].z!=0)!=(state==3))return 7;
 }
 std::cout<<"36 boat cases passed"<<std::endl;
 Set village;village.file=4;
 for(int i=0;i<4;i++){village.parts[i].push_back(i);village.scale[i]=1;}
 houses.styles[{3,0}]=village;
 houses.boats.fill(6);
 std::vector<ModelFile> files(7);files[5].gr2="spgr_timber.gr2";
 for(int era=0;era<4;++era) for(int state=1;state<=3;++state) for(bool ready:{false,true}){
  ModelScene scene;DrawItem parent{};
  parent.file=5;parent.material=Material::Instanced;parent.instanceCount=1;
  scene.items.push_back(parent);scene.rows={{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,0}};
  std::vector<bool> prepared(7,true);for(int i=0;i<4;i++)prepared[i]=ready;
  houses.append(scene,files,{{0,{22.f,3,era,state,true}}},prepared);
  int homes=0,lights=0,markets=0;
  for(auto& item:scene.items){
   if(item.instRow+4*item.instanceCount>scene.rows.size())return 8;
   if(item.file==4)homes+=item.instanceCount;
   if(item.file<2)lights++;
   if(item.file==2||item.file==3)markets++;
  }
  bool props=ready&&state==2;
  if(lights!=(props&&era>0?2:0)||markets!=int(props))return 9;
  if(homes+lights/2+markets!=(state==2?20:state==1?4:8))return 10;
 }
 std::cout<<"24 shoreline layout cases passed"<<std::endl;
 return 0;
}
