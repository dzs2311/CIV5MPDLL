#pragma once
#include "c5r/bake/grid.h"
#include "srv_greatriver.h"
#include "srv_canal_layout.h"

namespace srvrender { namespace greatriver {
inline uint32_t canalHash(const SrvFeed::PlotRecord* p,int w,int h,bool wrap,int id) {
    uint32_t hash=0;
    if(id<0) return hash;
    for(int i=0;i<w*h;++i) if(p[i].improvement==id && (p[i].fow&1)) {
        hash=(hash^uint32_t(i+1))*16777619u;
        for(int d=0;d<6;++d) {
            int j=spcanal::neighbour(i,d,w,h,wrap);
            if(j>=0) hash=(hash^uint32_t(p[j].plotType+1))*16777619u;
        }
    }
    return hash;
}

inline bool buildCanals(const SrvFeed::PlotRecord* p,int w,int h,int id,
                        c5r::heightfield::HeightGrid& g,const RiverPlan& plan,
                        c5r::water::Mesh& water,std::unordered_map<size_t,uint32_t>& original) {
    using namespace spcanal;
    if(id<0) { publish(nullptr); return false; }
    auto result=std::make_shared<Layout>();
    const float* m=g.hexToWorld;
    result->grid={m[0]*g.sx,m[1]*g.sy,m[4]*g.sx,m[5]*g.sy,
                  m[12]*g.sx-g.ox,m[13]*g.sy-g.oy,w,h,g.wrapX!=0};
    auto at=[&](int x,int y) {
        float a[2]; c5r::arc::plotToWorldXY(g,x,y,a); return P2{a[0],a[1]};
    };
    struct Arm {
        P2 u; float half,throat,end,z; bool mouth;
        bool wetLip=false;
        float crossing=0.f;
        int next=-1;
        float reach=5.f, receiverWidth=0, drift=0, riverStation=0;
        float level(float centre) const { return centre+(z-centre)*throat/end; }
    };
    struct Tile {
        Arm arms[2]={};
        double weight=0,sum=0;
        int downstream=-1;
        P2 centre; float z;
        std::array<Link,6> edges{};
        Pair ports;
    };
    std::map<int,Tile> tiles;
    for(int i=0;i<w*h;++i) if(p[i].improvement==id && (p[i].fow&1) && p[i].plotType!=3) {
        auto& t=tiles[i]; t.centre=at(i%w,i/w);
        t.z=(std::max)(g.waterZ+0.25f,RiverTerrainZ(g,t.centre)+0.12f);
        for(int d=0;d<6;++d) {
            int j=neighbour(i,d,w,h,g.wrapX!=0);
            if(j<0) continue;
            t.edges[d]=p[j].improvement==id && (p[j].fow&1) ? Canal :
                       IsGreatRiver(p[j]) ? River : p[j].plotType==3 ? Coast : Closed;
        }
        t.ports=choose(t.edges);
    }
    junction::Coverage coverage;
    bool changed=false;
    std::unordered_map<size_t,uint16_t> beforeGrade;
    for(auto& entry:tiles) {
        int i=entry.first;
        Tile& t=entry.second;
        const P2 c=t.centre;
        const int a=t.ports.a,b=t.ports.b;
        const bool bent=b-a!=3;
        auto& arms=t.arms;
        for(int k=0;k<2;++k) {
            const int d=k?b:a, j=neighbour(i,d,w,h,g.wrapX!=0);
            static const int dq[]={1,1,0,-1,-1,0}, dr[]={0,-1,-1,0,1,1};
            const int y=i/w+dr[d];
            P2 q=at(i%w-(i/w>>1)+dq[d]+(y>>1),y);
            float dx=q.x-c.x,dy=q.y-c.y,L=std::sqrt(dx*dx+dy*dy);
            if(!(L>0.01f)) { publish(nullptr); return false; }
            Arm& arm=arms[k];
            arm.u={dx/L,dy/L}; arm.half=arm.throat=arm.end=L*.5f; arm.z=t.z;
            auto other=tiles.find(j);
            if(other!=tiles.end()) {
                const auto& pair=other->second.ports;
                if(pair.a==(d+3)%6 || pair.b==(d+3)%6) arm.next=j;
            }
            if(t.edges[d]!=Coast && t.edges[d]!=River) continue;
            arm.mouth=true;
            if(t.edges[d]==Coast) {
                // Trace the sampled shoreline instead of assuming the hex edge is the beach.
                arm.z=g.waterZ+.04f;
                // A single wet centre sample can be a notch in a diagonal
                // beach. Check the navigable opening on two consecutive rows.
                int wetRows=0;
                const float halfOpening=L*(bent?5.15f:4.55f)/48.f;
                for(int step=10;step<=48;++step) {
                    float s=L*step/48.f;
                    arm.end=s;
                    bool wet=true;
                    for(int lane=-2;lane<=2;++lane) {
                        float offset=lane*.5f*halfOpening;
                        P2 sample{c.x+arm.u.x*s-arm.u.y*offset,c.y+arm.u.y*s+arm.u.x*offset};
                        if(RiverTerrainZ(g,sample)>g.waterZ) { wet=false; break; }
                    }
                    wetRows=wet?wetRows+1:0;
                    if(wetRows==2) break;
                }
                arm.end=(std::min)(L,arm.end+.044f*L);
                arm.wetLip=wetRows==2;
                arm.reach=arm.wetLip?.17f*L:2.f;
            } else {
                float nearest=2.f*L;
                for(size_t r=0;r<plan.sections.size() && r<plan.paths.size();++r) {
                    if(!plan.paths[r].bankDecal) continue;
                    const auto& sections=plan.sections[r];
                    for(size_t k=0;k<sections.size();++k) {
                        const auto& bank=sections[k];
                        float x=bank.centre.x-c.x,y0=bank.centre.y-c.y;
                        const float period=g.samplesX*g.sx;
                        if(g.wrapX && period>0) x-=std::round(x/period)*period;
                        float along=x*arm.u.x+y0*arm.u.y, lateral=x*arm.u.y-y0*arm.u.x;
                        // Intersect the canal ray with the continuous river centreline.
                        float z=bank.surfaceZ;
                        if(k+1<sections.size()) {
                            const auto& b=sections[k+1];
                            float vx=b.centre.x-bank.centre.x,vy=b.centre.y-bank.centre.y;
                            if(g.wrapX && period>0) vx-=std::round(vx/period)*period;
                            float cross=vx*arm.u.y-vy*arm.u.x;
                            if(std::fabs(cross)>.0001f) {
                                float u=-lateral/cross;
                                if(u>0 && u<=1) {
                                    lateral=0;
                                    along+=u*(vx*arm.u.x+vy*arm.u.y);
                                    z+=u*(b.surfaceZ-z);
                                }
                            }
                        }
                        float dot=bank.normal.x*arm.u.x+bank.normal.y*arm.u.y;
                        float side=dot<0?bank.leftHalf():bank.rightHalf();
                        if(along<L*.36f || along>L*1.5f || std::fabs(lateral)>side) continue;
                        // A nearby off-axis sample must not displace a true crossing.
                        float score=std::fabs(lateral)+.15f*std::fabs(along-L)+(lateral!=0?L:0.f);
                        if(score>=nearest) continue;
                        nearest=score;
                        arm.riverStation=along;
                        arm.crossing=std::fabs(dot);
                        arm.end=along-.25f*side*std::fabs(dot);
                        arm.z=z+.03f;
                        arm.receiverWidth=(std::min)(bank.leftHalf(),bank.rightHalf());
                        arm.reach=(std::min)(7.f,.38f*arm.receiverWidth);
                        arm.drift=-lateral;
                    }
                }
                if(nearest>=2.f*L) { arm.mouth=false; continue; }
            }
            arm.end=(std::max)(arm.end,.36f*L);
            arm.throat=(std::max)(.24f*L,arm.end-.27f*L);
        }
        for(auto& arm:arms) if(bent && arm.mouth) {
            arm.throat=arm.half;
            arm.end=(std::max)(arm.end,arm.throat+.25f*arm.half);
        }
    }
    // Reciprocal chains have at most two mouths. Inverse distance weighting
    // yields a linear grade between them and a flat level for a single mouth.
    for(auto& entry:tiles) for(const Arm& source:entry.second.arms) if(source.mouth) {
        int i=entry.first;
        const Arm* incoming=&source;
        float distance=source.end;
        for(size_t n=0;n<tiles.size();++n) {
            Tile& tile=tiles.at(i);
            tile.weight+=1./distance;
            tile.sum+=source.z/distance;
            const Arm& exit=tile.arms[incoming==tile.arms?1:0];
            if(exit.next<0) break;
            auto& next=tiles.at(exit.next).arms;
            incoming=&next[next[0].next==i?0:1];
            distance+=exit.half+incoming->half;
            i=exit.next;
        }
    }
    for(auto& entry:tiles) if(entry.second.weight)
        entry.second.z=float(entry.second.sum/entry.second.weight);
    // Walk upstream from a single outlet per chain. Prefer real mouths,
    // then lower water, then stable plot/port order. Closed loops need one seed.
    auto orient=[&](int i,int port) {
        while(tiles.at(i).downstream<0) {
            Tile& tile=tiles.at(i);
            tile.downstream=port;
            int next=tile.arms[1-port].next;
            if(next<0) break;
            port=tiles.at(next).arms[0].next==i?0:1;
            i=next;
        }
    };
    std::map<std::pair<float,int>,int> outlets;
    for(auto& entry:tiles) for(int k=0;k<2;++k) {
        const Arm& arm=entry.second.arms[k];
        if(arm.next<0) outlets[{arm.mouth?arm.z:1.e20f,entry.first*2+k}]=k;
    }
    for(const auto& outlet:outlets) orient(outlet.first.second/2,outlet.second);
    for(auto& entry:tiles) orient(entry.first,0);
    auto channelHalf=[](const Tile& tile) {
        return (tile.arms[0].half+tile.arms[1].half)/48.f*
               (tile.ports.b-tile.ports.a==3?4.55f:5.15f);
    };
    for(auto& entry:tiles) {
        Tile& t=entry.second;
        auto& arms=t.arms;
        for(auto& arm:arms) if(!arm.mouth)
            arm.z=arm.next<0?t.z:(t.z+tiles.at(arm.next).z)*.5f;
        auto& poses=result->plots[entry.first];
        const P2 c=t.centre;
        const bool bent=t.ports.b-t.ports.a!=3;
        // Fit both body ports exactly. Bent_180 has local unit exits (-1,0) and (.5,-sqrt(3)/2).
        const Arm& l=arms[0]; const Arm& r=arms[1];
        float scale=(l.half+r.half)/48.f;
        const float across=channelHalf(t);
        if(!bent) {
            const float mid=(l.throat-r.throat)*.5f;
            const float sx=(l.throat+r.throat)/48.f;
            poses.push_back({0,c.x+l.u.x*mid,c.y+l.u.y*mid,(l.level(t.z)+r.level(t.z))*.5f,l.u.x*sx,l.u.y*sx,scale,scale,(l.level(t.z)-r.level(t.z))/48.f});
            if(t.downstream==1) {
                auto& pose=poses.back();
                pose.ax=-pose.ax; pose.ay=-pose.ay; pose.dz=-pose.dz;
            }
        } else {
            const Arm& start=arms[1-t.downstream];
            const Arm& finish=&start==&l?r:l;
            const float handed=start.u.x*finish.u.y-start.u.y*finish.u.x>0?1.f:-1.f;
            const float dz=(t.z-start.level(t.z))/24.f;
            const float dy=(12.f*dz+t.z-finish.level(t.z))/20.78461f;
            poses.push_back({1,c.x,c.y,t.z,-start.u.x*scale,-start.u.y*scale,handed*scale,scale,dz,dy});
        }
        std::vector<BankSection> banks;
        float distance=0;
        auto add=[&](P2 pt,P2 normal,float z,float half) {
            if(!banks.empty()) {
                float x=pt.x-banks.back().centre.x,y=pt.y-banks.back().centre.y;
                distance+=std::sqrt(x*x+y*y);
            }
            banks.push_back({pt,normal,distance,half/kRibbonHalfWidth,z});
        };
        auto armSection=[&](const Arm& arm,float sign,bool outer) {
            float len=outer?arm.end:arm.throat;
            // Straight and bent bodies have different widths. Give both
            // ribbons the same two edge vertices at a reciprocal port.
            float half=across*(outer && arm.mouth?1.68f:1.f);
            if(outer && arm.next>=0) half=(std::max)(half,channelHalf(tiles.at(arm.next)));
            add({c.x+arm.u.x*len,c.y+arm.u.y*len},{-sign*arm.u.y,sign*arm.u.x},
                outer ? arm.z+(arm.receiverWidth>0?.32f:0.f) : arm.level(t.z),half);
        };
        for(auto& arm:arms) if(arm.mouth) {
            const float sx=(arm.end-arm.throat)/14.1f;
            for(float f:{.5f,1.f}) {
                float dist=arm.throat+(arm.end-arm.throat)*f;
                result->mouths.push_back({c.x+arm.u.x*dist,c.y+arm.u.y*dist,across*1.6f});
                if(!arm.receiverWidth) result->coastGaps.push_back(result->mouths.back());
            }
            poses.push_back({2,c.x+arm.u.x*arm.throat,c.y+arm.u.y*arm.throat,arm.level(t.z),
                -arm.u.x*sx,-arm.u.y*sx,across/4.5f,scale,(arm.level(t.z)-arm.z)/14.1f});
        }
        // The apron overlaps the receiving water. Its opacity is assigned
        // separately below, without shrinking the excavated channel.
        auto apron=[&](const Arm& arm,float sign,float f) {
            const float w0=across*1.68f;
            float width=arm.receiverWidth>0?(std::min)(w0,.73f*arm.receiverWidth):w0*1.12f;
            // Keep the stone lip in place and taper towards the river axis.
            const bool river=arm.receiverWidth>0;
            const float join=(std::max)(arm.end+.25f,arm.riverStation);
            const float len=river?join+(f==1.f?arm.reach:0.f):arm.end+arm.reach*f;
            const float shift=river?arm.drift:0.f;
            const P2 pt{c.x+arm.u.x*len-arm.u.y*shift,c.y+arm.u.y*len+arm.u.x*shift};
            add(pt,{-sign*arm.u.y,sign*arm.u.x},arm.z+.015f*(1-f),w0+(width-w0)*f);
            if(f==1.f) result->mouths.push_back({pt.x,pt.y,width+1.f});
        };
        // Lowest stair tread is only 0.09 above water, at local |y|=8.63.
        // Lift all connected masonry equally, leaving the water profile unchanged.
        for(auto& pose:poses) pose.z+=.28f*scale;
        if(l.mouth) { apron(l,-1,1.f); apron(l,-1,.35f); }
        armSection(l,-1,true);
        if(l.mouth) armSection(l,-1,false);
        float nx=l.u.y-r.u.y,ny=r.u.x-l.u.x,nn=std::sqrt(nx*nx+ny*ny);
        add(c,{nx/nn,ny/nn},t.z,across*(bent?1.1547f:1.f));
        if(r.mouth) armSection(r,1,false);
        armSection(r,1,true);
        if(r.mouth) { apron(r,1,.35f); apron(r,1,1.f); }
        RiverPath path; path.uvAlong.assign(banks.size(),.5f);
        std::vector<std::array<float,2>> weights(banks.size(),{{.32f,.32f}});
        auto feather=[&](size_t tip,int step,const Arm& arm) {
            // Clamp-sampled opacity is zero at the outside edge of the fan.
            path.uvAlong[tip]=1.f;
            weights[tip]={{0.f,0.f}};
            if(arm.receiverWidth>0) {
                // A skew crossing can leave one corner over dry ground.
                // Fade only when the flared span fits inside the river.
                const float skew=std::sqrt((std::max)(0.f,1.f-arm.crossing*arm.crossing));
                const float margin=arm.receiverWidth-1.68f*across*skew-std::fabs(arm.drift);
                const float lip=BankSmooth((margin-std::fabs(arm.riverStation-arm.end)*arm.crossing-1.f)/3.f);
                const float axis=BankSmooth((margin-1.f)/3.f);
                path.uvAlong[tip+2*step]=.5f+.23f*lip;
                path.uvAlong[tip+step]=.5f+.37f*axis;
                weights[tip+2*step]={{.32f*(1-lip),.32f*(1-lip)}};
                weights[tip+step]={{.32f*(1-axis),.32f*(1-axis)}};
            } else {
                // The lip is already two wet rows beyond shore. Start blending
                // inside the flared walls, not beyond the last stone.
                if(arm.wetLip) {
                    path.uvAlong[tip+2*step]=.736f;
                    // Water already covers both corners. Sample the transparent
                    // mask border here too, rather than the opaque masonry inset.
                    weights[tip+2*step]={{0.f,0.f}};
                }
                path.uvAlong[tip+step]=.84f;
                weights[tip+step]={{0.f,0.f}};
            }
        };
        if(l.mouth) feather(0,1,l);
        if(r.mouth) feather(banks.size()-1,-1,r);
        AppendRibbon(water,coverage,path,banks,&weights,nullptr,false);
        // Lower only the bed. Keep the original samples for demolition/load restoration.
        for(size_t k=1;k<banks.size();++k) {
            // Stop at the first offshore row. The outer fan is visual only.
            if((l.wetLip && k==1) || (r.wetLip && k+1==banks.size())) continue;
            const bool seaward=(l.wetLip && k==2) || (r.wetLip && k+2==banks.size());
            const auto& A=banks[k-1]; const auto& B=banks[k];
            const float dx=B.centre.x-A.centre.x,dy=B.centre.y-A.centre.y,len2=dx*dx+dy*dy;
            if(len2<.0001f) continue;
            // Rounded caps cover the outside wedge at bends. Grade dry land
            // behind the walls instead of cutting a vertical cliff at the waterline.
            const float pad=(std::max)(g.sx,g.sy);
            const bool outlet=(l.mouth && k<=3) || (r.mouth && k+3>=banks.size());
            const float landing=scale*4.95f+pad;
            const float shoulder=scale*10.f;
            const float radius=(std::max)(A.leftHalf(),B.leftHalf())+landing+shoulder;
            int x0=int(std::floor(((std::min)(A.centre.x,B.centre.x)-radius+g.ox)/g.sx));
            int x1=int(std::ceil(((std::max)(A.centre.x,B.centre.x)+radius+g.ox)/g.sx));
            int y0=int(std::floor(((std::min)(A.centre.y,B.centre.y)-radius+g.oy)/g.sy));
            int y1=int(std::ceil(((std::max)(A.centre.y,B.centre.y)+radius+g.oy)/g.sy));
            for(int y=(std::max)(0,y0);y<=y1 && y<int(g.samplesY);++y)
            for(int x=x0;x<=x1;++x) {
                int col=x;
                if(g.wrapX) col=(x%int(g.samplesX)+int(g.samplesX))%int(g.samplesX);
                if(col<0 || col>=int(g.samplesX)) continue;
                float px=x*g.sx-g.ox-A.centre.x,py=y*g.sy-g.oy-A.centre.y;
                float u=(std::min)(1.f,(std::max)(0.f,(px*dx+py*dy)/len2));
                float rx=px-u*dx,ry=py-u*dy;
                float edge=std::sqrt(rx*rx+ry*ry)-(A.leftHalf()+(B.leftHalf()-A.leftHalf())*u);
                if(edge>=landing+shoulder) continue;
                // No rounded cap or grading beyond the surveyed sea opening.
                if(seaward && (edge>=0 || u<=0 || u>=1)) continue;
                // Cap every segment, including the body's rounded shoulder:
                // an inland segment must not grade the far bank either.
                auto beyond=[&](const Arm& arm,bool apronSegment) {
                    if(!arm.mouth || (!arm.receiverWidth && !arm.wetLip)) return false;
                    float along=(px+A.centre.x-c.x)*arm.u.x+(py+A.centre.y-c.y)*arm.u.y;
                    if(along<=arm.end) return false;
                    const float limit=arm.receiverWidth>0 ?
                        (std::max)(arm.end+.25f,arm.riverStation)+arm.reach :
                        arm.end+.35f*arm.reach;
                    return along>limit || !apronSegment || edge>0;
                };
                if(beyond(l,k<=2) || beyond(r,k+2>=banks.size())) continue;
                size_t idx=size_t(y)*g.samplesX+size_t(col);
                // The river pass paints a sand strip before the canal is cut.
                // Restore it even if the river has already lowered this sample.
                if(outlet && edge<=pad && idx<g.mat.size()) {
                    auto prev=original.find(idx);
                    if(prev!=original.end() && g.mat[idx]!=uint8_t(prev->second>>16)) {
                        g.mat[idx]=uint8_t(prev->second>>16);
                        changed=true;
                    }
                }
                const float z=A.surfaceZ+u*(B.surfaceZ-A.surfaceZ);
                // A level, dry verge under the steps. Never raise the receiving bed.
                const float ramp=(std::min)(1.f,(std::max)(0.f,(edge-pad)/(1.6f*scale)));
                const float depth=outlet?(std::max)(.85f,3.f*g.sz):.32f;
                float bed=z-depth+(depth+.22f*scale)*ramp;
                if(outlet) {
                    const bool left=l.mouth && k<=3;
                    const Arm& arm=left?l:r;
                    // Deepen inside the channel only. Use the receiver level
                    // rather than the raised lip as the reference at the join.
                    float t=left?float(k)-u:float(banks.size()-1-k)+u;
                    float blend=BankSmooth((3.f-t)*1.5f)*BankSmooth(-edge/(2.f*scale));
                    if(seaward) blend*=BankSmooth(t-1.f);
                    const float floor=arm.receiverWidth>0 ? g.waterZ+kCarveFloorLift : 0.f;
                    const float bottom=(std::max)(floor,(std::min)(z,arm.z)-depth-.72f*scale);
                    bed+=blend*((std::min)(bottom,bed)-bed);
                    if(seaward) {
                        if(blend<=0) continue;
                        const float ground=g.h[idx]*g.sz/255.f;
                        bed=ground+blend*(bed-ground);
                    }
                }
                float packed=bed*255.f/g.sz;
                if(packed>=g.h[idx]) continue;
                if(edge>landing) {
                    float grade=(edge-landing)/shoulder;
                    // Do not compound the falloff where adjacent segments overlap.
                    float ground=beforeGrade.emplace(idx,g.h[idx]).first->second;
                    packed+=(ground-packed)*grade*grade*(3.f-2.f*grade);
                }
                if(packed>=g.h[idx]) continue;
                original.emplace(idx,uint32_t(g.h[idx])|(idx<g.mat.size()?uint32_t(g.mat[idx])<<16:0u));
                g.h[idx]=uint16_t((std::max)(0.f,packed)); changed=true;
            }
        }
    }
    publish(result);
    return changed;
}

// The coast compositor already clips shoreline triangles around river mouth samples.
// Remove only overlapping triangles from the generated bank strips, never an entire run.
inline void clearCanalBanks(c5r::decal::DecalSet& bank,const c5r::heightfield::HeightGrid& g,
                            std::vector<std::array<float,3>>& mouths) {
    const auto layout=std::atomic_load(&spcanal::current());
    if(!layout || layout->mouths.empty()) return;
    mouths.insert(mouths.end(),layout->mouths.begin(),layout->mouths.end());
    const float period=g.samplesX*g.sx;
    for(auto& d:bank.decals) for(uint32_t i=0;i+2<d.vertexCount;i+=3) {
        auto* v=bank.vertices.data()+d.firstVertex+i;
        float u=0,t=0;
        for(int j=0;j<3;++j) { u+=c5r::bake::halfToFloat(v[j].px); t+=c5r::bake::halfToFloat(v[j].py); }
        float x=(d.rect[0]+(d.rect[2]-d.rect[0])*u/3)*g.sx-g.ox;
        float y=(d.rect[1]+(d.rect[3]-d.rect[1])*t/3)*g.sy-g.oy;
        for(const auto& pt:layout->mouths) {
            float dx=x-pt[0],dy=y-pt[1];
            if(g.wrapX && period>0) dx-=period*std::round(dx/period);
            if(dx*dx+dy*dy<pt[2]*pt[2]) { v[1]=v[2]=v[0]; break; }
        }
    }
}

inline void appendCanalWater(c5r::water::Mesh& mesh,const c5r::water::Mesh& canal) {
    if(canal.ib.empty()) return;
    c5r::water::Mesh::Draw draw;
    draw.startIndex=uint32_t(mesh.ib.size()/4);
    draw.indexCount=uint32_t(canal.ib.size()/4);
    draw.topology=D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    draw.pass=4;
    mesh.stride=32; mesh.indexFormat=DXGI_FORMAT_R32_UINT;
    const uint32_t base=uint32_t(mesh.vb.size()/32);
    mesh.vb.insert(mesh.vb.end(),canal.vb.begin(),canal.vb.end());
    for(uint32_t i=0;i<draw.indexCount;++i) {
        uint32_t index=base+i;
        const auto* bytes=reinterpret_cast<const uint8_t*>(&index);
        mesh.ib.insert(mesh.ib.end(),bytes,bytes+4);
    }
    mesh.canalLast=true;
    mesh.draws.push_back(draw);
}
}}
