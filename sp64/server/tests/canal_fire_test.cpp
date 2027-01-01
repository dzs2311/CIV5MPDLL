#include "c5r/landmarks/canal_fire.h"
#include <algorithm>
#include <cctype>
#include "c5r/landmarks/library.h"
#include "c5models/gr2.h"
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
 if(l.parts.size()!=1)return 4;
 std::string path=argv[i];
 auto name=path.substr(path.find_last_of("/\\")+1);
 for(auto& c:name)c=char(std::tolower(static_cast<unsigned char>(c)));

 canal_fire::Fire fire;
 bool has=fire.prepare(name,b.vertices);
 bool ancient=name.find("spgr_canala")==0;
 bool ruin=name.find("spgr_canalruin")==0;
 if(ruin || name.find("spgr_canalwork")==0 || name.find("spgr_canalscaf")==0) {
    if(has || !fire.vertices.empty())return 15;
    if(ruin) {
       canal_fire::Smoke smoke;
       smoke.prepare(name,b.vertices);
       if(smoke.vertices.empty()!=(name.find("end.gr2")!=std::string::npos))return 16;
    }
    printf("%s unlit OK\n",name.c_str());
    continue;
 }
 if(!has)return 5;
 auto packed=b.vertices;
 auto lit=fire.vertices;
 canal_fire::Smoke smoke;
 smoke.prepare(name,packed);
 if(name.find("end.gr2")!=std::string::npos) {
    if(!smoke.vertices.empty() || packed!=b.vertices)return 12;
 } else {
    if(smoke.first*20!=b.vertices.size() || smoke.vertices.size()!=32*60)return 13;
    auto prev=smoke.vertices;
    smoke.animate(2.57);
    if(prev==smoke.vertices || prev.size()!=smoke.vertices.size() ||
       fire.vertices!=lit || !std::equal(b.vertices.begin(),b.vertices.end(),packed.begin()))return 14;
    printf("%s smoke OK, two vents\n",name.c_str());
 }
 if(!ancient) {
    size_t lights=name=="spgr_canaliend.gr2"?2:4;
    if(!fire.lamp || fire.vertices.size()!=lights*4*120)return 11;
    printf("%s %zu warm lamps\n",name.c_str(),lights);
    continue;
 }

 const bool end=name=="spgr_canalaend.gr2";
 if(fire.bowls.size()!=(end?2:4))return 7;
 for(auto p:fire.bowls)if(p.z<1.98f || p.z>2.05f || (end && std::fabs(p.x+5.7f)>.001f))return 8;
 auto initial=fire.vertices;
 fire.animate(.317);
 if(initial.size()!=fire.bowls.size()*24*60 || initial==fire.vertices || initial.size()!=fire.vertices.size() ||
    b.vertices.size()!=size_t(fire.first)*20+fire.vertices.size())return 9;
 printf("%s %zu bowls, %zu particles\n",name.c_str(),fire.bowls.size(),initial.size()/60);
 }
 return (argc==7 || argc==23)?0:10;
}
