#include "srv_aq_fields.h"
#include <cstdio>
struct Bank : srvextras::GreatRiverFacilityPlacer {
 Bank(){grid.w=8;}
 uint64_t generation() const override {return 1;}
 srvextras::GreatRiverFacilityPlaceResult place(const float in[16]) const override {
  srvextras::GreatRiverFacilityPlaceResult r{};
  r.moved=true;r.width=20;r.targetX=in[12];r.targetY=in[13];r.rows[0]=1;
  return r;
 }
};
int main(){
 using namespace srvrender;
 c5r::heightfield::HeightGrid g;
 g.h.assign(512*512,2550);g.samplesX=g.samplesY=512;g.hexToWorld[0]=64;g.hexToWorld[4]=32;g.hexToWorld[5]=64;
 for(int mask=0;mask<64;mask++){
 SrvFeed::PlotRecord p[64]={};
 p[27].improvement=40;p[27].artType=2;p[27].fow=3;
 int nb[]={28,36,35,26,19,20};
 for(int k=0;k<6;k++)if(mask&(1<<k)){p[nb[k]].improvement=41;p[nb[k]].fow=3;}
 c5r::decal::DecalSet set;c5r::farmfields::FarmLayout fl;
 spaq::Beds crops;aqfield::build(p,8,8,40,41,g,set,fl,&crops);
 if(set.decals.empty() || set.vertices.size()!=6*set.decals.size())return 1;
 float wr[]={0,0,511,511};
 c5r::farmfields::FieldFootprint cut;cut.setFrame(0,0);
 if(!cut.build(fl,wr).ok())return 2;
 for(auto& d:set.decals){if(d.priority!=.5f) continue;
 if(!cut.bitsAt((d.rect[0]+d.rect[2])*.5f,(d.rect[1]+d.rect[3])*.5f*g.sy)) return 3;
 if(set.textures.at(d.texture[0]).find("sp_aq_loam_d.dds")!=0)return 4;
 }
 const auto part=spaq::route(mask).part;
 if(part==spaq::Basin){
  float origin[2];
  c5r::arc::plotToWorldXY(g,3,3,origin);
  int inlet=0;
  while(!(mask&(1<<inlet)))++inlet;
  const float a=inlet*1.04719755f;
  for(float lateral:{-7.f,0.f,7.f}){
   const float x=origin[0]-26*std::cos(a)-lateral*std::sin(a);
   const float y=origin[1]-26*std::sin(a)+lateral*std::cos(a);
   if(!cut.bitsAt(x,y))return 8;
  }
 }
 const size_t expected=part==spaq::Straight?6:part==spaq::Basin?4:2;
 if(crops[27].size()!=expected)return 6;
 p[27].flags=2;set={};fl={};
 crops.clear();aqfield::build(p,8,8,40,41,g,set,fl,&crops);
 if(!set.decals.empty()||!fl.fields.empty())return 5;
 }
 srvextras::SetGreatRiverFacilityPlacer(std::make_shared<Bank>());
 SrvFeed::PlotRecord p[64]={};
 p[27].improvement=41;p[27].fow=3;
 c5r::decal::DecalSet set;c5r::farmfields::FarmLayout fl;
 spaq::Beds crops;aqfield::build(p,8,8,40,41,g,set,fl,&crops);
 srvextras::SetGreatRiverFacilityPlacer(nullptr);
 if(crops[27].size()!=4)return 7;
 puts("64 adjacency masks, crop styles, tree cuts and pillage OK");
}
