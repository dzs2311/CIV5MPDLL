// Standalone regression test. Link with c5render.lib using the server render compile flags.
#include "srv_canal_water.h"
#include <cstdio>
#define CHECK(x) do { if(!(x)) { std::printf("check failed at %d: %s\n",__LINE__,#x);return 1; } } while(false)
int main(){
    using namespace srvrender::greatriver;
    using namespace spcanal;
    for(int i=0;i<25;++i) for(int d=0;d<6;++d) {
        int j=neighbour(i,d,5,5,true);
        if(j>=0) CHECK(neighbour(j,(d+3)%6,5,5,true)==i);
    }
    c5r::heightfield::HeightGrid g;
    g.mapW=g.mapH=5; g.samplesX=g.samplesY=384;
    g.hexToWorld[0]=64; g.hexToWorld[4]=32; g.hexToWorld[5]=64;
    g.hexToWorld[12]=g.hexToWorld[13]=32;
    std::vector<SrvFeed::PlotRecord> p(25);
    const int id=42;
    CHECK(!damaged(id,id,0,2,3));
    CHECK(damaged(id,id,2,3,3));
    CHECK(damaged(id,id,2,-1,3));
    CHECK(damaged(id,id,0,3,3));
    CHECK(!damaged(id,id,4,2,3)); // damaged road, repaired canal
    CHECK(!damaged(id+1,id,2,3,3));
    CHECK(!damaged(id,id,2,3,0));
    RiverPlan plan;
    for(int a=0;a<6;++a) for(int delta:{2,3}) {
        for(auto& r:p) { r.feature=-1; r.improvement=-1; r.fow=3; r.plotType=2; }
        p[12].improvement=id;
        for(int d:{a,(a+delta)%6}) p[neighbour(12,d,5,5,false)].plotType=3;
        g.h.assign(384*384,4000);
        std::unordered_map<size_t,uint32_t> saved;
        c5r::water::Mesh water,mesh;
        CHECK(buildCanals(p.data(),5,5,id,g,plan,water,saved));
        auto layout=std::atomic_load(&current());
        const auto& poses=layout->plots.at(12);
        CHECK(poses.size()==3 && poses[0].shape==(delta==2?1:0));
        // Equal-level outlets use the first port. The lock sits on local +X
        // for straight meshes, and on (+.5,-.866) for either handed bend.
        const auto& body=poses[0];
        float vx=body.ax,vy=body.ay;
        if(delta==2) {
            float hand=body.width<0?-1.f:1.f;
            vx=.5f*body.ax+.8660254f*hand*body.ay;
            vy=.5f*body.ay-.8660254f*hand*body.ax;
        }
        const auto& down=poses[1];
        CHECK(vx*down.ax+vy*down.ay<0);
        CHECK(std::fabs(vx*down.ay-vy*down.ax)<.001f);
        CHECK(poses[1].shape==2 && poses[2].shape==2);
        CHECK(std::fabs(poses[0].z-.28f*poses[0].height-.04f)<.001f && std::fabs(poses[0].dz)<.001f);
        CHECK(layout->mouths.size()==6 && layout->coastGaps.size()==4);
        for(int d:{a,(a+delta)%6}) {
            int j=neighbour(12,d,5,5,false);
            float q[2]; c5r::arc::plotToWorldXY(g,j%5,j/5,q);
            bool aligned=false;
            for(int k=1;k<=2;++k) {
                const auto& pose=poses[k];
                const float x=q[0]-160,y=q[1]-160*g.sy;
                aligned|=std::fabs(pose.ax*y-pose.ay*x)<.05f && pose.ax*x+pose.ay*y<0;
                CHECK(std::fabs(pose.z-.28f*pose.height-14.1f*pose.dz-.04f)<.001f);
            }
            CHECK(aligned);
        }
        std::vector<std::array<float,3>> mouths;
        c5r::decal::DecalSet bank;
        clearCanalBanks(bank,g,mouths);
        CHECK(mouths.size()==6);
        CHECK(layout->grid.plot(poses[0].x,poses[0].y)==12);
        appendCanalWater(mesh,water);
        CHECK(mesh.draws.size()==1 && mesh.draws[0].indexCount==48);
        const auto* verts=reinterpret_cast<const float*>(water.vb.data());
        CHECK(std::fabs(verts[5])<.001f);
        CHECK(mesh.canalLast && verts[12*8+5]==.5f && verts[36*8+5]==.5f);
        CHECK(std::fabs(verts[47*8+5])<.001f);
        if(a==0 && delta==3) {
            const float verge=RiverTerrainZ(g,{160.f+20.f*poses[0].ax,160*g.sy+8.63f*poses[0].width});
            CHECK(verge>.04f && verge<poses[0].z+.09f*poses[0].height);
        }
        if(a==0 && delta==2) {
            // Outside the turn, beyond both rectangular strips.
            CHECK(g.h[164*384+158]<4000);
            CHECK(g.h[164*384+158]==0);
            CHECK(g.h[180*384+150]>0 && g.h[180*384+150]<4000);
            CHECK(g.h[203*384+150]==4000);
        }
        for(auto& kv:saved)g.h[kv.first]=uint16_t(kv.second);
        CHECK(std::count(g.h.begin(),g.h.end(),4000)==int(g.h.size()));
    }
    // A shallow notch on the centreline and a sloping bank across the mouth.
    for(auto& r:p) r.plotType=2;
    p[11].plotType=p[13].plotType=3;
    g.h.assign(384*384,4000);
    for(int y=140;y<=180;++y) for(int x=70;x<=250;++x)
        if(x<=112 || x>=198+y-160 || (y==160 && x>=176)) g.h[y*384+x]=0;
    {
        std::unordered_map<size_t,uint32_t> original;
        c5r::water::Mesh coast;
        CHECK(buildCanals(p.data(),5,5,id,g,plan,coast,original));
        const auto* v=reinterpret_cast<const float*>(coast.vb.data());
        CHECK(v[12*8]>=205 && v[12*8]<218);
        CHECK(v[36*8]<=112 && v[36*8]>100);
        for(auto& kv:original) g.h[kv.first]=uint16_t(kv.second);
        CHECK(g.h[160*384+175]==4000);
    }
    g.h.assign(384*384,4000);
    for(auto& r:p) r.plotType=2;
    p[13].feature=5;
    srvrender::LiveTerrainFeatureArtTagSeen(5,"ART_DEF_FEATURE_SP_GREAT_RIVER");
    plan.paths.resize(1);
    plan.sections={{{{224,160*g.sy},{1,0},0,1,2}}};
    p[11].improvement=id;
    p[10].plotType=3;
    std::unordered_map<size_t,uint32_t> saved;
    c5r::water::Mesh mesh;
    CHECK(buildCanals(p.data(),5,5,id,g,plan,mesh,saved));
    auto layout=std::atomic_load(&current());
    CHECK(layout->plots.at(12).size()==2 && layout->plots.at(11).size()==2);
    const auto& left=layout->plots.at(11)[0];
    const auto& right=layout->plots.at(12)[0];
    CHECK(left.ax<0 && right.ax<0);
    CHECK(.04f<left.z && left.z<right.z && right.z<2.03f);
    CHECK(std::fabs(left.z-24*left.dz-right.z-24*right.dz)<.001f);
    CHECK(layout->plots.at(12)[1].ax<0);
    const auto& mouth=layout->plots.at(12)[1];
    CHECK(std::fabs(mouth.z-.28f*mouth.height-14.1f*mouth.dz-2.03f)<.001f);
    CHECK(std::fabs(mouth.x-14.1f*mouth.ax-(224.f-.25f*8.f))<.001f);
    // Sparse river samples straddle the outlet, both outside the old lateral cutoff.
    plan.sections={{{{224,160*g.sy-14},{1,0},0,1,1},{{224,160*g.sy+14},{1,0},28,1,3}}};
    g.h.assign(384*384,4000);
    saved.clear();
    g.mat.assign(g.h.size(),1);
    size_t sand=160*384+224;
    g.mat[sand]=8;
    saved[sand]=uint32_t(g.h[sand])|(1u<<16);
    c5r::water::Mesh sparse;
    CHECK(buildCanals(p.data(),5,5,id,g,plan,sparse,saved));
    auto solved=std::atomic_load(&current());
    CHECK(solved->plots.at(12).size()==2);
    const auto& outlet=solved->plots.at(12)[1];
    CHECK(std::fabs(outlet.z-.28f*outlet.height-14.1f*outlet.dz-2.03f)<.001f);
    const auto* waterVerts=reinterpret_cast<const float*>(sparse.vb.data());
    bool crossed=false, solidJoin=false;
    for(size_t k=0;k<sparse.vb.size()/32;++k) {
        const float* v=waterVerts+8*k;
        if(v[0]>224 && v[5]<.001f) crossed=true;
        if(std::fabs(v[0]-224)<.001f && v[5]>=.49f) solidJoin=true;
    }
    CHECK(crossed && g.mat[sand]==1);
    CHECK(solidJoin);
    CHECK(RiverTerrainZ(g,{224,160*g.sy})<1.3f);
    // A near-axis sample at the nominal tile centre competes with a
    // shallow-angle crossing farther downstream. Follow the actual crossing.
    plan.sections={{{{248,160*g.sy-1},{.083f,.9965f},0,1,2},
                    {{224,160*g.sy+1},{.083f,.9965f},24,1,2}}};
    g.h.assign(384*384,4000);
    saved.clear();
    c5r::water::Mesh angled;
    CHECK(buildCanals(p.data(),5,5,id,g,plan,angled,saved));
    const auto* av=reinterpret_cast<const float*>(angled.vb.data());
    int sides=0;
    for(size_t k=0;k<angled.vb.size()/32;++k) {
        const float* v=av+8*k;
        // Nearly parallel banks require a minimum .25 span beyond the lip.
        if(v[0]>=236 && v[0]<=236.25f && v[5]>=.49f)
            sides|=v[1]>160*g.sy?1:2;
    }
    CHECK(sides==3);
    // Straight tile 11 meets bent tile 12 on the same full-width edge.
    p[13].feature=-1;
    p[neighbour(12,1,5,5,false)].plotType=3;
    g.h.assign(384*384,4000);
    saved.clear();
    c5r::water::Mesh mixed;
    CHECK(buildCanals(p.data(),5,5,id,g,plan,mixed,saved));
    CHECK(std::atomic_load(&current())->plots.at(12)[0].shape==1);
    const auto* mv=reinterpret_cast<const float*>(mixed.vb.data());
    int edgeCount=0;
    for(size_t k=0;k<mixed.vb.size()/32;++k) {
        const float* v=mv+8*k;
        if(std::fabs(v[0]-128)>.001f) continue;
        CHECK(std::fabs(std::fabs(v[1]-160*g.sy)-5.15f*64/48)<.002f);
        CHECK(v[5]==.5f);
        ++edgeCount;
    }
    CHECK(edgeCount==6);
    p[12].improvement=p[11].improvement=-1;
    CHECK(!canalHash(p.data(),5,5,false,id));
    CHECK(!buildCanals(p.data(),5,5,-1,g,plan,mesh,saved));
    CHECK(!std::atomic_load(&current()));
    // Both ends are wet, including across the X seam. A dry sample
    // between sparse stations must suppress only the affected fade.
    g.wrapX=true;
    g.waterZ=1.f;
    g.h.assign(384*384,0);
    RiverPath estuary;
    estuary.pts={{382,160*g.sy},{12,160*g.sy}};
    estuary.scale={1,1};
    CHECK(SubmergedMouth(g,estuary,false) && SubmergedMouth(g,estuary,true));
    g.h[160*384+1]=4000;
    CHECK(!SubmergedMouth(g,estuary,false) && SubmergedMouth(g,estuary,true));
    g.h[160*384+1]=0;
    g.h[165*384+10]=4000;
    CHECK(SubmergedMouth(g,estuary,false) && !SubmergedMouth(g,estuary,true));
    estuary.pts.back().x=1;
    CHECK(!SubmergedMouth(g,estuary,false));
    puts("Canal layout OK");
}
