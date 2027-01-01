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
    // Surveyed pool and connector at (45,49). The widened bank crosses
    // the tributary well before its original attachment to the trunk.
    {
        RiverPlan pool;
        pool.paths.resize(2);
        pool.paths[1].waterPriority=2;
        pool.sections.resize(2);
        pool.junctionBanks.resize(2);
        BankSection b={{1.17f,.58f},{.47f,-.88f},0,29.93f/8.f,11.29f};
        b.pool=1;
        pool.sections[0].push_back(b);
        b.centre={-1.94f,.69f}; b.normal={0,-1}; b.scale=30.f/8.f;
        pool.sections[0].push_back(b);
        pool.sections[1]={{{-2.31f,32.12f},{.98f,.2f},0,.34f,11.23f},
                          {{-2.66f,30.47f},{.97f,.23f},1.7f,.35f,11.24f},
                          {{-3.04f,28.84f},{.97f,.26f},3.4f,.35f,11.25f}};
        pool.junctionBanks[0].resize(2);
        OpenPoolInlets(pool,8191);
        CHECK(pool.junctionBanks[0][0][1]==0.f);
        CHECK(pool.junctionBanks[0][1][1]>.95f && pool.junctionBanks[0][1][0]==0.f);
        // A feeder runs two units into the reservoir. Preserve the receiving
        // diagonal and the upstream half of the feeder in both shader modes.
        using V=std::array<float,8>;
        const V v[]={{0,0,11},{4,0,11},{4,4,11},{0,0,11},{4,4,11},{0,4,11},
                     {1,2,11},{3,2,11},{3,6,11},{1,2,11},{3,6,11},{1,6,11}};
        uint32_t ids[]={0,1,2,3,4,5,6,7,8,9,10,11};
        c5r::water::Mesh m;
        m.stride=32; m.indexFormat=DXGI_FORMAT_R32_UINT;
        m.vb.resize(sizeof(v)); std::memcpy(m.vb.data(),v,sizeof(v));
        m.ib.resize(sizeof(ids)); std::memcpy(m.ib.data(),ids,sizeof(ids));
        m.draws.resize(1); m.draws[0].indexCount=12;
        m.clippedStemIndices={12,12};
        pool.ribbonStartByPath={0,6};
        auto ordinary=m;
        CHECK(ClipPoolFeeders(m,pool)==2);
        CHECK(!std::memcmp(m.ib.data(),ids,24) && !std::memcmp(m.vb.data(),v,sizeof(v)));
        CHECK(m.clippedStemIndices.begin==6 && m.draws[0].indexCount==m.ib.size()/4);
        float area=0;
        for(size_t j=24;j<m.ib.size();j+=12) {
            uint32_t tri[3];std::memcpy(tri,m.ib.data()+j,12);
            V face[3];
            for(int k=0;k<3;++k) {
                CHECK(tri[k]<m.vb.size()/32);
                std::memcpy(face[k].data(),m.vb.data()+32*tri[k],32);
                CHECK(face[k][1]>=4.f);
            }
            area+=junction::side(face[0],face[1],face[2])*.5f;
        }
        CHECK(std::fabs(area-4.f)<.001f);
        for(auto& station:pool.sections[0]) station.pool=0;
        CHECK(!ClipPoolFeeders(ordinary,pool));
        CHECK(ordinary.ib.size()==sizeof(ids) && !std::memcmp(ordinary.ib.data(),ids,sizeof(ids)));
    }
    {
        // A long inlet turns into the reservoir. At the first crossing
        // connect to whole bank edges, with no triangles beyond the lip.
        RiverPlan pool;
        pool.paths.resize(2);pool.paths[1].waterPriority=2;
        pool.sections.resize(2);pool.ribbonStartByPath={0,24};
        c5r::water::Mesh m;
        m.stride=32;m.indexFormat=DXGI_FORMAT_R32_UINT;m.draws.resize(1);
        using V=junction::Vertex;
        for(int branch=0;branch<2;++branch) {
            int n=branch?8:4;
            pool.sections[branch].resize(n+1);
            for(auto& station:pool.sections[branch])station.pool=branch?0.f:1.f;
            auto at=[&](int k,int side)->V {
                if(branch)return {side?3.f:5.f,8.5f-k,11.f};
                return {2.f*k,side?0.f:4.f,11.f};
            };
            for(int j=0;j<n;++j) {
                for(auto v:{at(j,0),at(j,1),at(j+1,1),at(j,0),at(j+1,1),at(j+1,0)}) {
                    uint32_t id=uint32_t(m.vb.size()/32);
                    auto data=reinterpret_cast<const uint8_t*>(v.data());
                    m.vb.insert(m.vb.end(),data,data+32);
                    auto ptr=reinterpret_cast<const uint8_t*>(&id);
                    m.ib.insert(m.ib.end(),ptr,ptr+4);
                }
            }
        }
        size_t extra=m.vb.size()/32;
        CHECK(ClipPoolFeeders(m,pool)>0);
        int edges=0;
        for(size_t i=24*4;i<m.ib.size();i+=12) {
            uint32_t ids[3];std::memcpy(ids,m.ib.data()+i,12);
            int lip=0;
            for(auto id:ids) {
                V v;std::memcpy(v.data(),m.vb.data()+32*id,32);
                CHECK(v[1]>=4.f);
                if(v[1]==4.f){CHECK(v[0]==2.f || v[0]==4.f || v[0]==6.f);++lip;}
            }
            if(lip==2)++edges;
        }
        CHECK(edges==2);
        CHECK(m.inlets.size()==1 && m.inlets[0].pool);
        CHECK(std::fabs(m.inlets[0].x-4.f)<.001f && m.inlets[0].outwardY>.99f);
        auto ridge=g;
        ridge.sx=ridge.sy=1;ridge.ox=ridge.oy=0;ridge.sz=.2f;ridge.waterZ=10;
        ridge.h.assign(384*384,65535);
        size_t exposed=0;
        CHECK(LowerWaterEdgePokes(m,extra,ridge,nullptr,nullptr,extra,&exposed)>0);
        CHECK(!exposed && ridge.h[5*384+4]<65535 && ridge.h[5*384+1]==65535);
    }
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
        CHECK(v[12*8+5]>.20f && v[12*8+5]<.35f && v[36*8+5]<.35f);
        // Both wet lips must reach the transparent sides of the canal mask.
        for(int i : {12,36}) {
            CHECK(std::fabs(v[i*8+5]-.264f)<.0001f);
            CHECK(v[i*8+6]==1.f && v[(i+1)*8+6]==0.f);
        }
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
    bool crossed=false, featheredAxis=false, featheredLip=false;
    for(size_t k=0;k<sparse.vb.size()/32;++k) {
        const float* v=waterVerts+8*k;
        if(v[0]>224 && v[5]<.001f) crossed=true;
        if(std::fabs(v[0]-224)<.001f && v[5]>.10f && v[5]<.16f) featheredAxis=true;
        if(std::fabs(v[0]-222)<.001f && v[5]>.25f && v[5]<.30f) featheredLip=true;
    }
    CHECK(crossed && g.mat[sand]==1);
    CHECK(featheredAxis && featheredLip);
    for(int x=234;x<=240;++x) CHECK(g.h[160*384+x]==4000);
    for(int x=220;x<=225;++x) for(int y=158;y<=162;++y)
        CHECK(RiverTerrainZ(g,{float(x),y*g.sy})<.95f);
    // Treat this ribbon as stock water. Only the inlet may cut the ridge.
    {
        c5r::water::Mesh indexed;
        appendCanalWater(indexed,sparse);
        auto ridge=g;
        ridge.h.assign(g.h.size(),4000);
        std::unordered_map<size_t,uint32_t> undo;
        std::vector<P2> docks={{224,160*g.sy}};
        CHECK(!LowerWaterEdgePokes(indexed,0,ridge,&undo));
        CHECK(LowerWaterEdgePokes(indexed,0,ridge,&undo,&docks)>0);
        CHECK(RiverTerrainZ(ridge,{224,160*g.sy})<1.2f);
        CHECK(ridge.h[160*384+195]==4000 && ridge.h[175*384+224]==4000);
        for(auto& kv:undo) ridge.h[kv.first]=uint16_t(kv.second);
        CHECK(std::count(ridge.h.begin(),ridge.h.end(),4000)==int(ridge.h.size()));
    }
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
    CHECK(EstuaryBed(10.1f,10.16f,10.f,0.f)<9.3f);
    CHECK(EstuaryBed(10.1f,10.16f,10.f,.95f)==10.1f);
    CHECK(EstuaryBed(8.f,10.16f,10.f,0.f)==8.f);
    CHECK(EstuaryBed(11.f,11.5f,10.f,0.f)==11.f);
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
