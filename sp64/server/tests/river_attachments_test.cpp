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
 unsigned models=0,total=0,torches=0,lamps=0;
 for(auto& entry:files) {
    if(entry.second.extension()!=".fxsxml")continue;
    c5m::Bytes data; c5m::Error err; c5m::FxsAsset asset;
    if(!read(entry.first,data)||!c5m::parse_fxsxml((char*)data.data(),data.size(),asset,&err))return 2;
    if(entry.first=="SPGR_Canal.fxsxml" && !asset.timed_triggers.empty())return 13;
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
    if(entry.first=="SPGR_FishingWreck.fxsxml") {
        // Use the real non-canal skeleton without changing its shipping effects.
        for(std::string kind:{"LAMP","TORCH"}) {
            auto simulate=[&](const std::string& name,c5m::Bytes& bytes) {
                if(!read(name,bytes)) return false;
                std::string xml(bytes.begin(),bytes.end()), smoke="ART_DEF_VEFFECT_PILLAGED_SMOKE_01";
                auto pos=xml.find(smoke);
                if(pos==std::string::npos) return false;
                xml.replace(pos,smoke.size(),"ART_DEF_VEFFECT_SPGR_"+kind+R"(" color="#FF8000" brightness="0.5" scale="0.75)");
                bytes.assign(xml.begin(),xml.end());
                return true;
            };
            auto points=srveffects::attachments(asset,info,scale,8,simulate);
            if(points.empty())return 18;
            auto& a=points.front();
            if(a.states!=8 || a.tint[1]!=128.f/255 || a.tint[3]!=.5f || a.scale!=.75f)return 19;
            canal_fire::Fixtures lights;
            if(!lights.add(a.event,a.local[0],a.local[1],a.local[2],a.scale,a.states,a.tint)) return 20;
            auto mesh=buf.vertices;
            canal_fire::Fire effect;
            if(!effect.prepare(lights,mesh) || effect.lamp!=(kind=="LAMP")) return 21;
            printf("non-canal %s ok\n",kind.c_str());
        }
    }
    canal_fire::Fixtures fixtures;
    for(auto& p:fx){
        if(damaged) events.insert(p.event);
        else if(!fixtures.add(p.event,p.local[0],p.local[1],p.local[2])) return 14;
        printf("scale %.3f ",p.scale);
        if(p.states!=(p.event=="ART_DEF_VEFFECT_PILLAGED_SMOKE_01"?8:4))return 6;
        printf("%s %s %.4f %.4f %.4f\n",entry.first.c_str(),p.event.c_str(),p.local[0],p.local[1],p.local[2]);
    }
    if(!damaged) {
        canal_fire::Fire fire;
        auto original=buf.vertices;
        if(!fire.prepare(fixtures,buf.vertices) ||
           !std::equal(original.begin(),original.end(),buf.vertices.begin()))return 15;
        if(fire.lamp) {
            if(fire.vertices.size()!=fx.size()*4*6*20)return 16;
            lamps+=unsigned(fx.size());
        } else {
            auto initial=fire.vertices;
            fire.animate(.317);
            if(initial==fire.vertices || fire.vertices.size()!=fx.size()*24*60)return 17;
            torches+=unsigned(fx.size());
        }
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
 printf("local torches=%u lamps=%u\n",torches,lamps);
 return models==24 && total==50 && torches==10 && lamps==10?0:7;
}
