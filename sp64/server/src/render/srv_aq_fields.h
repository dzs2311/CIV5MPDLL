#pragma once
#include "landmarks/srv_aqueduct.h"
#include "landmarks/srv_guard_id.h"
#include "c5r/farmfields/footprint.h"
#include "c5r/farmfields/farmfields.h"
#include "srv_greatriver_decals.h"
#include "../extras/srv_extras.h"

namespace srvrender { namespace aqfield {
inline uint64_t signature(const SrvFeed::PlotRecord* p,size_t n,int aq,int wheel,int guard=-1) {
    uint64_t h=1469598103934665603ull;
    if((aq<0 || wheel<0) && guard<0) return h;
    for(size_t i=0;i<n;++i) {
        const auto& r=p[i];
        if(!(r.fow&1)) continue;
        if(guard>=0 && r.improvement==guard) {
            h=(h^i)*1099511628211ull;
            h=(h^0x47554152u)*1099511628211ull;
            continue;
        }
        if(aq<0 || wheel<0 || (r.improvement!=aq && r.improvement!=wheel)) continue;
        h=(h^i)*1099511628211ull;
        h=(h^(unsigned(r.artType)*16u+(r.flags&2)+(r.improvement==aq)))*1099511628211ull;
    }
    return h;
}

// The two banks together fill a fort hex. Pad its perimeter for overhanging
// crowns, without clearing entire neighbouring forest plots. No terrain edits.
inline size_t guardCuts(const SrvFeed::PlotRecord* p,size_t n,unsigned width,int guard,
                        const c5r::heightfield::HeightGrid& g,c5r::farmfields::FarmLayout& clearing) {
    if(guard<0 || !width || n%width || !(g.sx>0 && g.sy>0)) return 0;
    const float xx=g.hexToWorld[0]*g.sx,xy=g.hexToWorld[1]*g.sy;
    const float radius=std::hypot(xx,xy)*.65f;
    const float base=std::atan2(xy,xx);
    size_t count=0;
    for(size_t id=0;id<n;++id) {
        if(!(p[id].fow&1) || p[id].improvement!=guard) continue;
        float origin[2],sample[2];
        c5r::arc::plotToWorldXY(g,int(id%width),int(id/width),origin,sample);
        ++count;
        for(int wrap=-1;wrap<=1;++wrap) {
            if(wrap && (!g.wrapX || (wrap>0 ? id%width!=0 : id%width+1!=width))) continue;
            c5r::farmfields::FieldPolygon poly;
            for(int i=0;i<6;++i) {
                const float a=base+(i+.5f)*1.04719755f;
                poly.corners.push_back(sample[0]+(radius*std::cos(a)+wrap*float(width)*xx)/g.sx);
                poly.corners.push_back(sample[1]+(radius*std::sin(a)+wrap*float(width)*xy)/g.sy);
            }
            clearing.fields.push_back(std::move(poly));
        }
    }
    return count;
}

// Keep terrain decorations independent of the optional server farm replacement.
// Use the same sample-space corners for decal projection and forest exclusion.
inline void build(const SrvFeed::PlotRecord* p,int w,int h,int aq,int wheel,
                  const c5r::heightfield::HeightGrid& g,c5r::decal::DecalSet& out,
                  c5r::farmfields::FarmLayout& clearing,spaq::Beds* beds=nullptr) {
    if(aq<0 || wheel<0 || w<2 || h<2 || !(g.sx>0 && g.sy>0)) return;
    const float xx=g.hexToWorld[0]*g.sx,xy=g.hexToWorld[1]*g.sy;
    const float unit=std::hypot(xx,xy)/64.f,base=std::atan2(xy,xx);
    if(!(unit>0)) return;
    auto tex=[&](const std::string& s){
        auto i=std::find(out.textures.begin(),out.textures.end(),s);
        if(i!=out.textures.end()) return uint32_t(i-out.textures.begin());
        out.textures.push_back(s);
        return uint32_t(out.textures.size()-1);
    };
    constexpr float step=1.04719755f;
    const auto placer=srvextras::GetGreatRiverFacilityPlacer();
    for(int id=0;id<w*h;++id) {
        const auto& r=p[id];
        if((r.improvement!=aq && r.improvement!=wheel) || !(r.fow&1) || (r.flags&2)) continue;
        int x=id%w,y=id/w;
        unsigned mask=0;
        const int dx[]={1,y&1,(y&1)-1,-1,(y&1)-1,y&1},dy[]={0,1,1,0,-1,-1};
        for(int k=0;k<6;k++){
            int u=x+dx[k],v=y+dy[k];
            if(g.wrapX) u=(u+w)%w;
            if(u<0||u>=w||v<0||v>=h) continue;
            const auto& n=p[v*w+u];
            if((n.fow&1)&&(n.improvement==aq||n.improvement==wheel)) mask|=1u<<k;
        }
        const auto route=spaq::route(mask);
        float origin[2],sample[2];
        c5r::arc::plotToWorldXY(g,x,y,origin,sample);
        const unsigned seed=unsigned(id)*2654435761u;
        int serial=0;
        enum Surface { Clear, Crop, Furrow, Track };
        auto bed=[&](float angle,float a,float b,float width,float depth,Surface surface=Crop){
            const float cs=std::cos(angle)*unit,sn=std::sin(angle)*unit;
            c5r::farmfields::FieldPolygon poly;
            c5r::decal::Decal d{};
            d.rect[0]=d.rect[1]=1e9f;
            for(int k=0;k<4;++k){
                float u=a+((k==1||k==2)?.5f:-.5f)*width,v=b+(k>=2?.5f:-.5f)*depth;
                const float X=sample[0]+(u*cs-v*sn)/g.sx,Y=sample[1]+(u*sn+v*cs)/g.sy;
                if(X<0||Y<0||X>g.samplesX-1||Y>g.samplesY-1) return;
                poly.corners.insert(poly.corners.end(),{X,Y});
                d.rect[0]=(std::min)(X,d.rect[0]);d.rect[1]=(std::min)(Y,d.rect[1]);
                d.rect[2]=(std::max)(X,d.rect[2]);d.rect[3]=(std::max)(Y,d.rect[3]);
            }
            clearing.fields.push_back(poly);
            if(surface==Clear) return;
            if(surface==Crop) {
                d.texture[0]=tex("sp_aq_loam_d.dds");
                d.texture[1]=tex("sp_aq_loam_h.dds");
                if(beds && !g.h.empty()){
                    const float X=sample[0]+(a*cs-b*sn)/g.sx,Y=sample[1]+(a*sn+b*cs)/g.sy;
                    auto z=[&](float u,float v){
                        return c5r::heightfield::heightAtSample(g,int(std::round(X+(cs*u-sn*v)/g.sx)),
                                                                  int(std::round(Y+(sn*u+cs*v)/g.sy)));
                    };
                    const float left=z(-width*.4f,0),right=z(width*.4f,0);
                    const float front=z(0,-depth*.4f),back=z(0,depth*.4f);
                    const float dzX=(right-left)/9.6f,dzY=(back-front)/12.f;
                    const float ground=.5f*z(0,0)+.125f*(left+right+front+back);
                    if(std::max(std::fabs(dzX),std::fabs(dzY))<.48f*unit && ground>=g.waterZ-.2f)
                        (*beds)[id].push_back({X*g.sx-g.ox-origin[0],Y*g.sy-g.oy-origin[1],
                            ground,angle,width/12.f,depth/15.f,dzX,dzY,((seed>>17)+r.artType+serial++)%3u});
                    else {clearing.fields.pop_back();return;}
                }
            } else if(surface==Furrow) {
                d.texture[0]=tex("sp_rill_d.dds");
                d.texture[1]=tex("grey.dds");
            }
            d.texture[2]=tex("blank_texture.dds");
            d.priority=surface==Track?.6f:surface==Furrow?.54f:.5f;
            d.firstVertex=uint32_t(out.vertices.size()); d.vertexCount=6;
            using c5r::bake::floatToHalf;
            for(int k:{0,1,2,0,2,3}) out.vertices.push_back({
                floatToHalf((poly.corners[2*k]-d.rect[0])/(d.rect[2]-d.rect[0])),
                floatToHalf((poly.corners[2*k+1]-d.rect[1])/(d.rect[3]-d.rect[1])),
                floatToHalf(k==1||k==2?1.f:0.f),floatToHalf(k>=2?1.f:0.f)});
            out.decals.push_back(d);
        };
        float a=base+route.rotation*step;
        if(r.improvement==wheel) {
            if(!placer || placer->grid.w!=w) continue;
            const float in[]={1,0,0,0,0,1,0,0,0,0,1,0,origin[0],origin[1],0,1};
            const auto bank=placer->place(in);
            if(!bank.moved) continue;
            sample[0]=(bank.targetX+g.ox)/g.sx;
            sample[1]=(bank.targetY+g.oy)/g.sy;
            const float normal=std::atan2(bank.rows[1],bank.rows[0]);
            for(int side:{-1,1}) {
                const float dir=normal+(side<0?3*step:0.f);
                const float offset=bank.width*.5f/unit+12;
                bed(dir,-offset,0,18,38,Clear);
                // Follow the bank on the side opposite the houses and intake.
                bed(dir,-offset,10,11,9);
                bed(dir,-offset,21,11,10);
            }
        } else if(route.part==spaq::Straight){
            bed(a,0,0,63,11,Clear);
            for(int side:{-1,1}){
                constexpr int count=3;
                const float shift=((seed>>15)&1?1.f:-1.f)*side*3.f;
                for(int j=0;j<count;j++) bed(a,shift+13*(j-.5f*(count-1)),side*(16.f+float(j%2)),12,15);
                bed(a,shift,side*8.f,13.f*count,.72f,Track);
                bed(a+step*1.5f,side*16.f,-shift+6.5f,17,3.2f,Furrow);
            }
        } else if(route.part==spaq::Divider){
            for(int i:{1,4}) bed(a+(i+.5f)*step,21,0,12,12);
            bed(a,0,0,19,19,Clear);
        } else if(route.part==spaq::Basin){
            a-=step*.5f;
            // Stagger the rows to leave the house at (-20,-10) and pool clear.
            bed(a,17,3,11,11);bed(a,17,-9,11,11);
            bed(a,-17,5,11,10);bed(a,-17,16,11,10);
            bed(a,0,-4,21,27,Clear);
            // The lower pool is centred 3.07 * 4 units downstream of the
            // tower. Allow for overhanging crowns, tapering at the front rim.
            bed(a,0,-13,34,22,Clear);
            bed(a,0,-27,24,8,Clear);
        } else {
            // Inside the turn the settlement occupies the narrow wedge.
            a+=(route.part==spaq::Bend60?2.f:2.5f)*step;
            bed(a,-14,12,12,11);bed(a,-14,-12,12,11);
            bed(a,20,0,14,14,Clear);
        }
    }
}
}}
