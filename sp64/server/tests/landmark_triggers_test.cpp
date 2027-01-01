#include "effects/srv_landmark_triggers.h"
#include <fstream>
#include <filesystem>
#include <cstdio>
using namespace srveffects;
int main(int argc,char** argv) {
 if(argc<3)return 1;
 std::string dir=argv[1];
 auto read=[&](std::string path,std::vector<uint8_t>& data){
    std::ifstream f(dir+"/"+path,std::ios::binary);
    if(!f)return false;
    data.assign(std::istreambuf_iterator<char>(f),{});
    return true;
 };
 c5m::FxsAsset asset;
 c5m::Error err;
 std::vector<uint8_t> xml,gr2;
 if(!read(argv[2],xml)||!c5m::parse_fxsxml((const char*)xml.data(),xml.size(),asset,&err))return 2;
 c5m::StringDatabase strings;
 if(argc==4)for(const auto& entry:std::filesystem::directory_iterator(argv[3])){
    if(entry.path().extension()!=".gsd")continue;
    std::ifstream in(entry.path(),std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)),{});
    if(!strings.add_gsd(bytes.data(),bytes.size(),&err))return 8;
 }
 c5m::FileInfo info;
 if(!read(asset.mesh,gr2)||!c5m::read_gr2(gr2.data(),gr2.size(),&strings,info,&err)){puts(err.what.c_str());return 3;}
 for(auto& m:info.models)printf("model=%s skeleton=%d\n",m.name.c_str(),m.skeleton);
 auto fx=attachments(asset,info,1,8,read);
 for(auto& f:fx)printf("%s %.3f %.3f %.3f mask=%u\n",f.event.c_str(),f.local[0],f.local[1],f.local[2],f.states);
 if(fx.empty()||fx[0].event!="ART_DEF_VEFFECT_PILLAGED_SMOKE_01"||fx[0].states!=8)return 4;
 asset.timed_triggers.front().state="1,2";
 if(!attachments(asset,info,1,8,read).empty())return 5;
 asset.timed_triggers.front().state="3";
 asset.bones.clear();
 if(!attachments(asset,info,1,8,read).empty())return 6;
 struct R {float x,y,z;};
 R rows[]={{0,2,0},{-1,0,0},{0,0,3},{10,20,30}};
 Attachment test{"ART_DEF_VEFFECT_PILLAGED_SMOKE_01",{{1,2,3}},8};
 return test.world(rows)==FacilityPoint{{8,22,39}}?0:7;
}
