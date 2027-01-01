#include "effects/srv_landmark_triggers.h"
#include "c5r/landmarks/library.h"
#include "c5r/effects/projectile_model.h"
#include "c5r/gamefs/gamefiles.h"
#include "c5r/units/art.h"
#include <filesystem>
#include <fstream>
#include <cstdio>
namespace fs=std::filesystem;
int main(int argc,char** argv){
 if(argc!=2 && argc!=3)return 1;
 std::set<std::string> events;
 c5r::gamefs::GameFiles game;
 if(argc==3) {
    c5r::gamefs::GameFiles::Options options;
    options.extraLooseRoots.push_back(fs::absolute(argv[1]).wstring());
    if(!game.open(c5r::gamefs::fromUtf8(argv[2]),options).ok())return 8;
 }
 std::map<std::string,fs::path> files;
 for(auto& entry:fs::recursive_directory_iterator(argv[1]))
    if(entry.is_regular_file())files[entry.path().filename().string()]=entry.path();
 auto read=[&](const std::string& path,c5m::Bytes& bytes){
    if(argc==3)return game.read(c5m::basename_lower(path),bytes).ok();
    auto it=files.find(path);if(it==files.end())return false;
    std::ifstream f(it->second,std::ios::binary);
    bytes.assign(std::istreambuf_iterator<char>(f),{});return !bytes.empty();
 };
 unsigned models=0,total=0;
 for(auto& entry:files) {
    if(entry.second.extension()!=".fxsxml")continue;
    c5m::Bytes data; c5m::Error err; c5m::FxsAsset asset;
    if(!read(entry.first,data)||!c5m::parse_fxsxml((char*)data.data(),data.size(),asset,&err))return 2;
    if(asset.timed_triggers.empty())continue;
    c5m::FileInfo info;
    if(!read(asset.mesh,data)||!c5m::read_gr2(data.data(),data.size(),nullptr,info,&err)){puts(err.what.c_str());return 3;}
    using namespace c5r::landmarks;
    FileLayout layout; FileBuffers buf;
    if(!layoutFile(info,false,1,layout).ok()||!repackFile(info,layout,buf).ok())return 4;
    float scale=entry.first=="SPGR_FishingWreck.fxsxml"?.375f:1.f;
    auto fx=srveffects::attachments(asset,info,scale,14,read);
    if(fx.empty()||fx.size()!=asset.bones.size()) {puts(entry.first.c_str());return 5;}
    if(!srveffects::attachments(asset,info,scale,2,read).empty())return 11;
    const bool damaged=entry.first.find("Ruin")!=std::string::npos || entry.first=="SPGR_FishingWreck.fxsxml";
    if(!srveffects::attachments(asset,info,scale,damaged?4:8,read).empty())return 12;
    for(auto& p:fx){
        events.insert(p.event);
        if(p.states!=(p.event=="ART_DEF_VEFFECT_PILLAGED_SMOKE_01"?8:4))return 6;
        printf("%s %s %.4f %.4f %.4f\n",entry.first.c_str(),p.event.c_str(),p.local[0],p.local[1],p.local[2]);
    }
    ++models; total+=unsigned(fx.size());
 }
 if(argc==3){
    c5r::units::GameFilesProvider provider(game);
    c5m::EffectLibrary lib;
    std::string why;
    if(!c5r::effects::loadInstallEffects(game,provider,lib,why)){puts(why.c_str());return 9;}
    for(auto& event:events){
        c5m::ResolvedEffect result;
        c5m::Error error;
        bool ok=lib.resolve(provider,event,c5m::FxSubstitutions{},result,&error)&&result.complete();
        printf("%s resolved=%d %s\n",event.c_str(),ok,error.what.c_str());
        if(!ok)return 10;
    }
 }
 printf("validated %u models, %u attachments\n",models,total);
 return models==24 && total==50?0:7;
}
