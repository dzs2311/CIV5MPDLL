// Replay only the UnitSim and formation words supplied on stdin. No process access.
#include "../composite/river_draw.h"
#include <cstdio>
#include <iostream>
#include <map>
#include <set>
#include <utility>

int main() {
    unsigned table,size,live;
    if(!(std::cin>>table>>size>>live) || !live || live>size ||
       size>65536 || !RiverFigures::span(table,size*0x344)) return 1;
    std::map<unsigned,unsigned> mem;
    unsigned addr,word;
    while(std::cin>>addr>>word) mem[addr]=word;
    const auto read=[&](unsigned p){return mem.at(p);};
    const unsigned sim=0x10000;
    mem[sim+0xd0]=table; mem[sim+0xd4]=size;
    std::set<std::pair<int,int>> keys;
    std::set<uint64_t> handles;
    std::set<unsigned> matrices;
    unsigned pairs=0;
    for(unsigned i=0;i<size;++i) {
        unsigned a=table+i*0x344;
        RiverFigures::Link l;
        if(!(read(a+4)&0x80000000u)) {
            if(RiverFigures::resolve(read,a,l)) return 2;
            continue;
        }
        if(!RiverFigures::resolve(read,a,l) || !keys.emplace(l.owner,l.id).second ||
           !handles.insert(l.handle()).second || l.matrix(l.count)) return 3;
        if(l.count==2) ++pairs;
        RiverFigures::Link verified;
        if(!RiverFigures::lookup(read,sim,l.owner,l.id,verified) ||
           l.handle()!=verified.handle() || l.figures!=verified.figures) return 7;
        if(l.count<=2) {
            auto write=[&](unsigned pointer,const float* values) {
                for(unsigned k=0;k<16;++k) std::memcpy(&mem.at(pointer+4*k),values+k,4);
            };
            river_placement::NativeSample s;
            s.alive=s.visible=s.boat=s.anchored=true;
            s.scale=.65f;
            s.waterZ=7;
            s.dock={RiverFigures::asFloat(read(l.origin))+2,
                    RiverFigures::asFloat(read(l.origin+4))+1,7};
            RiverFigures::FramePose f;
            auto old=mem;
            if(!RiverFigures::planFrame(read,sim,l.owner,l.id,l.count==2,s,f) ||
               !RiverFigures::transfer(read,write,f,false)) return 16;
            if(RiverFigures::asFloat(read(l.matrix(0)+48))!=s.dock.x ||
               (l.count==2 && RiverFigures::asFloat(read(l.matrix(1)+56))!=3)) return 17;
            if(!RiverFigures::transfer(read,write,f,true) || mem!=old) return 18;
            if(!RiverFigures::transfer(read,write,f,false)) return 19;
            const auto changed=l.matrix(0)+48;
            mem[changed]=0x42c80000;
            if(RiverFigures::transfer(read,write,f,true) || read(changed)!=0x42c80000 ||
               (l.count==2 && read(l.matrix(1)+56)!=old.at(l.matrix(1)+56))) return 20;
            mem=old;
            auto far=s;
            far.dock.x+=256.f;
            if(RiverFigures::planFrame(read,sim,l.owner,l.id,l.count==2,far,f)) return 22;
            far.walking=true;
            if(!RiverFigures::planFrame(read,sim,l.owner,l.id,l.count==2,far,f) ||
               !RiverFigures::transfer(read,write,f,false)) return 23;
            const auto center=l.count==2 ? l.origin : l.matrix(0)+48;
            if(read(l.matrix(0)+48)!=old.at(center) || read(l.matrix(0)+52)!=old.at(center+4) ||
               (l.count==2 && RiverFigures::asFloat(read(l.matrix(1)+56))!=3)) return 24;
            for(unsigned k=0;k<3;++k)
                if(f.after[0][k]!=.65f*f.before[0][k]) return 25;
            if(!RiverFigures::transfer(read,write,f,true) || mem!=old) return 26;
            s.fighting=true;
            if(RiverFigures::planFrame(read,sim,l.owner,l.id,l.count==2,s,f)) return 21;
        }
        if(l.count==2) {
            river_placement::NativeSample u;
            u.alive=u.visible=u.boat=u.anchored=true;
            u.dock={20,30,4}; u.scale=.5f;
            RiverFigures::Pose pose{};
            auto test=[&](unsigned visible) {
                return RiverFigures::prepare(read,sim,l.owner,l.id,l.handle(),u,true,true,
                                             "ART_DEF_UNIT_GALLEY",visible,pose);
            };
            if(!test(3) || pose.show!=1 || pose.member!=0 ||
               pose.world[12]!=20 || pose.world[13]!=30 ||
               std::fabs(pose.world[0]-.5f)>.001f || std::fabs(pose.world[1])>.001f) return 8;
            u.walking=true; u.waterZ=7;
            if(!test(2) || pose.show!=2 || pose.member!=1 ||
               pose.world[12]!=RiverFigures::asFloat(read(l.origin)) ||
               pose.world[13]!=RiverFigures::asFloat(read(l.origin+4)) ||
               pose.world[0]!=.5f*RiverFigures::asFloat(read(l.matrix(1)))) return 9;
            const auto height=l.formation+44+8;
            const auto saved=read(height);
            mem[height]=0x40000000u;
            if(!test(2) || pose.world[14]!=7.f+
               .5f*(RiverFigures::asFloat(read(l.matrix(1)+56))-2.f)) return 12;
            mem[height]=saved;
            const auto strength=l.formation+40;
            const auto hp=read(strength);
            mem[strength]=0;
            if(test(3) || !test(2)) return 13;
            mem[strength]=hp;
            u.fighting=true;
            if(test(3) || pose.show) return 10;
            u.fighting=false; u.anchored=false;
            if(test(3) || pose.show) return 11;
        }
        if(l.count==1) {
            river_placement::NativeSample u;
            u.alive=u.visible=u.boat=u.anchored=u.walking=true;
            u.scale=.75f; u.waterZ=6;
            RiverFigures::Pose pose{};
            auto test=[&](bool known,uint64_t key) {
                return RiverFigures::prepare(read,sim,l.owner,l.id,key,u,known,false,"",1,pose);
            };
            if(!test(true,l.handle()) || pose.show!=1 ||
               pose.world[12]!=RiverFigures::asFloat(read(l.matrix(0)+48)) ||
               pose.world[13]!=RiverFigures::asFloat(read(l.matrix(0)+52))) return 14;
            if(test(false,l.handle()) || test(true,l.handle()+1)) return 15;
        }
        for(unsigned j=0;j<l.count;++j) {
            unsigned p=l.matrix(j), q=l.formation+j*44;
            if(!matrices.insert(p).second || read(p+48)!=read(q) ||
               read(p+52)!=read(q+4) || read(p+60)!=0x3f800000u) return 4;
        }
        const auto pool=read(l.host+0xc10);
        const auto flags=read(pool+8)+l.index*0x380+4;
        mem[flags]^=0x80000000u;
        if(RiverFigures::resolve(read,a,l)) return 5;
        mem[flags]^=0x80000000u;
    }
    if(keys.size()!=live) return 6;
    std::printf("PASS units=%u pairs=%u unique member matrices=%zu\n",live,pairs,matrices.size());
}
