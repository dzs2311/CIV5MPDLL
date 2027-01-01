// Included by offline_lab.cpp after the renderer stubs.
#include <chrono>
#include <cstdlib>
#include <fstream>

static bool dualDockTest(int quads,int wrap,bool angled=false) {
    c5r::water::Mesh m, stock;
    m.stride=stock.stride=32;
    m.indexFormat=stock.indexFormat=42;
    auto index=[](auto& mesh,uint32_t id) {
        auto p=reinterpret_cast<uint8_t*>(&id);
        mesh.ib.insert(mesh.ib.end(),p,p+4);
    };
    auto vertex=[](auto& mesh,float x,int side,float u) {
        float v[]={x,side?-4.f:4.f,12.f,0,float(side),u,float(side),1};
        auto p=reinterpret_cast<uint8_t*>(v);
        mesh.vb.insert(mesh.vb.end(),p,p+32);
    };
    const int slots=6*quads;
    const float length=2.f*quads;
    for(int i=0;i<quads;++i) for(int j:{0,1,3,0,3,2}) {
        index(m,uint32_t(m.vb.size()/32));
        vertex(m,float(2*i+2*(j/2)),j%2,1-kStockJoinU);
    }
    for(int end:{0,1}) for(int i=0;i<=14;++i) {
        uint32_t base=uint32_t(stock.vb.size()/32);
        const float shift=(wrap & (1<<end))?(end?-512.f:512.f):0.f;
        for(int side:{0,1}) vertex(stock,shift+(end?length+28.f:8.f)-2*i,side,
            end?(i==14?1.f:.5f):(std::min)(.5f,i*.125f));
        if(i) for(int j:{0,1,3,0,3,2}) index(stock,base-2+j);
    }
    if(angled) {
        // Turn the incoming strip 60 degrees around its seam centre.
        auto* v=reinterpret_cast<float*>(stock.vb.data());
        for(int k=0;k<30;++k,v+=8) {
            float x=v[0],y=v[1];
            v[0]=.5f*x-.8660254f*y;
            v[1]=.8660254f*x+.5f*y;
        }
    }
    c5r::heightfield::HeightGrid g;
    g.wrapX=wrap!=0;g.samplesX=513;g.sx=1;
    const std::vector<P2> docks={{0,0},{length,0}};
    if(quads==40 && !wrap && !angled) {
        auto invalid=m;
        invalid.ib[0]=1;
        if(AppendStockThinRiverMesh(invalid,stock,g,docks)) return false;
    }
    SeamStats stats;
    if(!AppendStockThinRiverMesh(m,stock,g,docks,&stats)) return false;
    auto id=[&](int k){uint32_t i; memcpy(&i,m.ib.data()+4*k,4);return i;};
    if(stats.front!=1 || stats.back!=1 || stats.tails!=1 || stats.flips!=1 ||
       (id(0)<slots)!=bool(wrap&1) || (id(slots-1)<slots)!=bool(wrap&2)) return false;
    const auto* vb=reinterpret_cast<const float*>(m.vb.data());
    for(int k:{0,1,slots-4,slots-1}) {
        const float* v=vb+8*id(k);
        const float* expected=reinterpret_cast<const float*>(stock.vb.data())+
            8*(k<2?8+k:58+int(k==slots-4));
        float dx=v[0]-expected[0];
        if(wrap) dx-=512.f*std::round(dx/512.f);
        if(std::fabs(dx)>.001f || std::fabs(v[1]-expected[1])>.001f) return false;
    }
    for(int i=0;i<slots;i+=6) {
        if(i && (id(i)!=id(i-1) || id(i+1)!=id(i-4))) return false;
        for(int j:{i,i+3}) {
            const auto* v=reinterpret_cast<const float*>(m.vb.data());
            auto a=v+8*id(j), b=v+8*id(j+1), c=v+8*id(j+2);
            if(!((b[0]-a[0])*(c[1]-a[1])>(b[1]-a[1])*(c[0]-a[0]))) return false;
        }
    }
    return true;
}

static int replayStock(const char* file) {
    if(!dualDockTest(40,0,true)) return 20;
    for(int quads:{3,5,8,16,40}) for(int wrap=0;wrap<4;++wrap)
        if(!dualDockTest(quads,wrap)) {
            fprintf(stderr,"dual dock failed: quads=%d wrap=%d\n",quads,wrap);
            return 20;
        }
    std::ifstream input(file,std::ios::binary);
    auto read=[&](void* p,size_t n){input.read(static_cast<char*>(p),n);};
    uint32_t header[8]; float meta[6];
    read(header,sizeof(header)); read(meta,sizeof(meta));
    if(!input) return 21;
    W=header[0]; H=header[1];
    c5r::heightfield::HeightGrid g;
    g.mapW=W;g.mapH=H+4;g.samplesX=header[2];g.samplesY=header[3];g.wrapX=header[4];
    g.sx=meta[0];g.sy=meta[1];g.sz=meta[2];g.ox=meta[3];g.oy=meta[4];g.waterZ=meta[5];
    const float m[]={64,0,0,0,32,64,0,0,0,0,0,0,32,128,0,1};
    memcpy(g.hexToWorld,m,sizeof(m));
    srvrender::LiveTerrainFeatureArtTagSeen(7,"ART_DEF_FEATURE_SP_GREAT_RIVER");
    std::vector<SrvFeed::PlotRecord> recs(size_t(W)*H);
    for(auto& r:recs) {
        int row[5]; read(row,sizeof(row));
        if(!input) return 21;
        // Infrastructure is absent in legacy captures.
        r.route=-1; r.improvement=-1;
        r.feature=row[0]?7:-1;r.riverEdges=row[1];r.terrain=row[2];r.plotType=row[3];r.known=row[4];
    }
    g.h.resize(size_t(g.samplesX)*g.samplesY);
    for(uint32_t y=0;y<g.samplesY;y+=2) for(uint32_t x=0;x<g.samplesX;x+=2) {
        uint16_t h=0;read(&h,2);
        for(uint32_t j=y;j<y+2 && j<g.samplesY;++j)
            for(uint32_t i=x;i<x+2 && i<g.samplesX;++i) g.h[g.index(i,j)]=h;
    }
    if(header[7]) {
        g.mat.resize(g.h.size());
        for(uint32_t y=0;y<g.samplesY;y+=2) for(uint32_t x=0;x<g.samplesX;x+=2) {
            uint8_t m=0;read(&m,1);
            for(uint32_t j=y;j<y+2 && j<g.samplesY;++j)
                for(uint32_t i=x;i<x+2 && i<g.samplesX;++i) g.mat[g.index(i,j)]=m;
        }
    }
    c5r::water::Mesh stock,mesh,weld;
    stock.stride=32;stock.indexFormat=42;
    stock.vb.resize(header[5]); stock.ib.resize(header[6]);
    read(stock.vb.data(),header[5]);read(stock.ib.data(),header[6]);
    if(!input) return 21;
    using Clock=std::chrono::steady_clock;
    auto start=Clock::now();
    std::vector<P2> docks;
    std::vector<StemRange> stems;
    std::vector<size_t> ribbons;
    std::vector<uint32_t> stations;
    std::vector<std::pair<P2,P2>> links;
    RiverPlan plan;
    BuildRiverPlan(recs.data(),recs.size(),W,H,g,plan,false);
    BuildMeshFromPlan(plan,mesh,&docks,&stations,&links,&stems,&ribbons);
    size_t base=mesh.vb.size()/32;
    auto built=Clock::now();
    const bool unified=UnifiedRiversEnabled();
    std::vector<RiverConnector> connections;
    for(auto link:links) connections.push_back({link.first.x,link.first.y,link.second.x,link.second.y});
    std::vector<int> starts;
    if(!unified && !BuildWeldedRiverMesh(mesh,stations,stock,weld,nullptr,&starts,&connections,&g)) return 22;
    StockLift lift;
    SeamStats stats;
    c5r::water::Mesh planar;
    if(unified) {
        // Freeze the planar stock seam before the terrain carve, exactly as
        // the runtime does. Height correction follows after applying ground.
        if(!AppendStockThinRiverMesh(mesh,stock,g,docks,&stats,&ribbons,&lift,false)) return 23;
        base=lift.base; // Inlet subdivision adds generated vertices before stock.
        if (base+stock.vb.size()/32!=mesh.vb.size()/32) return 43;
        ClipWideJoins(mesh,stems);
        SyncPlanSectionsFromMesh(plan,mesh,&lift.inletPatches);
        if (plan.inletPatches.size()!=stats.patches) return 40;
        for (const auto& opening:plan.inletPatches) {
            if (opening.triangles.empty()) return 41;
            for (size_t j=opening.first+1;j<opening.last;++j)
                if (plan.junctionBanks[opening.trunk][j][opening.side]!=1.f ||
                    plan.openingBanks[opening.trunk][j][opening.side]<=0.f) return 42;
            if (plan.openingBanks[opening.trunk][opening.first][opening.side]!=0.f ||
                plan.openingBanks[opening.trunk][opening.last][opening.side]!=0.f) return 42;
            printf("frozen inlet opening trunk=%zu stations=%zu..%zu side=%zu inlet=%zu cut=%zu triangles=%zu\n",
                   opening.trunk,opening.first,opening.last,opening.side,opening.inlet,opening.cut,opening.triangles.size());
        }
        planar=mesh;
    }
    if(!unified) SyncPlanSectionsFromMesh(plan,mesh);
    auto merged=Clock::now();
    const bool wantStages=std::getenv("SP64_R4_STAGES")!=nullptr;
    CarveStages stages;
    auto ground=g;
    // Offline snapshots lack the install's layer table. Use a marker byte
    // to verify the beach footprint independently of terrain row ordering.
    const bool lakeBanks=std::getenv("SP64_R5_LAKE_TEST")!=nullptr;
    const uint8_t beach=lakeBanks?254:255;
    const uint8_t markers[6]={252,251,254,250,249,253};
    const auto* rows=lakeBanks && std::getenv("SP64_R5_ROCK_TEST")?markers:nullptr;
    CarveChannel(plan,recs.data(),recs.size(),W,H,ground,unified?nullptr:&starts,nullptr,
                 wantStages?&stages:nullptr,beach,rows);
    const size_t edgeCleared=LowerWaterEdgePokes(mesh,unified?base:mesh.vb.size()/32,ground);
    if(edgeCleared) printf("water-edge clearance: %zu ground samples lowered\n",edgeCleared);
    auto carved=Clock::now();
    if(unified) {
        LiftStockVertices(mesh,lift,ground);
        // The split pipeline must only change Z of stock vertices. XY, UV and
        // the whole index buffer were frozen before the terrain carve.
        if(mesh.vb.size()!=planar.vb.size() || mesh.ib!=planar.ib) return 35;
        const float* a=reinterpret_cast<const float*>(planar.vb.data());
        const float* b=reinterpret_cast<const float*>(mesh.vb.data());
        for(size_t i=0;i<mesh.vb.size()/32;++i) {
            const bool stockVertex=i>=base && i<base+stock.vb.size()/32;
            for(int k=0;k<8;++k) {
                if(stockVertex && (k>=2 && k<3)) continue;
                if(a[8*i+k]!=b[8*i+k]) return 36;
            }
        }
        printf("planar freeze OK: stock z-only correction=%zu\n", lift.vertices);
    } else {
        if(!BuildWeldedRiverMesh(mesh,stations,stock,weld,nullptr,nullptr,&connections,&ground)) return 24;
        mesh=std::move(weld);
    }
    auto done=Clock::now();
    auto ms=[](auto a,auto b){return std::chrono::duration<double,std::milli>(b-a).count();};
    const double seamMs=ms(built,merged), carveMs=ms(merged,carved), finishMs=ms(carved,done);
    printf("unified=%d docks=%zu front=%zu back=%zu tails=%zu flips=%zu forks=%zu patches=%zu build=%.1fms carve+copy+plan=%.1fms merge=%.1fms\n",
        unified,docks.size(),stats.front,stats.back,stats.tails,stats.flips,stats.forks,stats.patches,
        ms(start,built),carveMs,seamMs+finishMs);
    printf("pipeline: plan+mesh=%.1fms planar-stock+clip=%.1fms carve=%.1fms lift+final=%.1fms\n",
        ms(start,built),seamMs,carveMs,finishMs);
    if(unified && !stats.front && !stats.back) return 25;
    if(mesh.ib.empty() || mesh.ib.size()%12 || mesh.draws.size()!=1 || mesh.draws[0].indexCount!=mesh.ib.size()/4) return 26;
    for(size_t i=0;i<mesh.ib.size();i+=4) {
        uint32_t id;memcpy(&id,mesh.ib.data()+i,4);
        if(id>=mesh.vb.size()/32) return 27;
        float v[8];memcpy(v,mesh.vb.data()+32*id,32);
        for(float x:v) if(!std::isfinite(x)) return 28;
    }
    if(unified) {
        // Count only edges actually shared between stock and generated faces.
        std::set<std::pair<uint32_t,uint32_t>> stockEdges, seamEdges;
        std::map<std::pair<uint32_t,uint32_t>,std::pair<int,int>> bankEdges;
        const size_t stemEnd=stems.empty()?0:stems.back().end;
        auto isStem=[&](size_t id) {
            if(id<base-lift.splitParents.size() || id>=base) return id<stemEnd;
            const auto edge=lift.splitParents[id-(base-lift.splitParents.size())];
            return edge.first<stemEnd && edge.second<stemEnd;
        };
        float maxArea=0;
        for(size_t i=0;i<mesh.ib.size();i+=12) {
            uint32_t tri[3]; memcpy(tri,mesh.ib.data()+i,12);
            auto isStock=[&](uint32_t id){return id>=base && id<base+stock.vb.size()/32;};
            int n=int(isStock(tri[0]))+int(isStock(tri[1]))+int(isStock(tri[2]));
            // A turn tighter than the half-width can invert a bank
            // well beyond the shared stock edge. Check the whole ribbon.
            if(n<3) {
                auto v=reinterpret_cast<const float*>(mesh.vb.data());
                auto a=v+8*tri[0], b=v+8*tri[1], c=v+8*tri[2];
                const float area=0.5f*((b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0]));
                if(!(area>0)) {
                    printf("NEG area=%.4f tri=%zu pts=(%.2f,%.2f)(%.2f,%.2f)(%.2f,%.2f)\n",
                           area,i,a[0],a[1],b[0],b[1],c[0],c[1]);
                    return 30;
                }
                maxArea=(std::max)(maxArea,area);
            }
            for(int j=0;j<3;++j) {
                auto l=tri[j],r=tri[(j+1)%3];
                // Every trunk edge borrowed by an inlet must still
                // have exactly one face on the other side.
                if(isStem(l) && isStem(r) && tri[(j+2)%3]<base) {
                    auto& count=bankEdges[std::minmax(l,r)];
                    if(isStem(tri[(j+2)%3])) ++count.first;
                    else ++count.second;
                }
                if(isStock(l) && isStock(r)) (n==3?stockEdges:seamEdges).insert(std::minmax(l,r));
            }
        }
        printf("shared edges=%zu / %zu docks\n",seamEdges.size(),docks.size());
        if(seamEdges.size()!=stats.front+stats.back || seamEdges.size()!=docks.size()) return 31;
        for(auto edge:seamEdges) if(!stockEdges.count(edge)) return 32;
        size_t shared=0;
        for(const auto& edge:bankEdges) if(edge.second.second) {
            if(edge.second.first!=1 || edge.second.second!=1) return 33;
            ++shared;
        }
        printf("shared bank edges=%zu max generated area=%.2f\n",shared,maxArea);
        if(shared<stats.patches*2) return 34;
    }
    // Optional local stock DDS fixture; emit exactly the upload-time mask.
    if (const char* dir=std::getenv("SP_RIVER_ATLAS_ART")) {
        if (unified && stats.patches) {
            namespace field=c5r::water::inlet;
            auto read=[&](const char* name, std::vector<uint8_t>& bytes) {
                FILE* f=fopen((std::string(dir)+"/"+name).c_str(),"rb");
                if (!f) return false;
                bool ok=fread(bytes.data(),1,bytes.size(),f)==bytes.size();
                fclose(f);
                return ok;
            };
            std::vector<uint8_t> mask(128+4096),color(128+4096);
            if (!read("river_alpha_new.dds",mask) || !read("river_diffuse_new.dds",color) ||
                memcmp(mask.data()+84,"DXT5",4)) return 44;
            field::Art art;
            art.unpack(mask.data()+128,color.data()+128,true);
            field::Atlas atlas;
            if (mesh.inlets.size()!=stats.patches || !atlas.bake(mesh,art) ||
                atlas.mesh.ib.size()!=mesh.ib.size() || atlas.mesh.draws.size()!=2) return 45;
            FILE* out=fopen("inlet-alpha.pgm","wb");
            if (!out) return 46;
            fprintf(out,"P5\n%u %u\n255\n",atlas.width,atlas.height);
            for (size_t i=3;i<atlas.opacity.size();i+=4) fputc(atlas.opacity[i],out);
            if (fclose(out)) return 47;
            // Measure jumps in the opaque core, excluding the stock transition.
            // Compare the same texels before and after remapping diffuse UVs.
            for (size_t i=0;i<mesh.inlets.size();++i) {
                const size_t cols=atlas.width/field::Atlas::tile;
                const size_t x0=(i%cols)*field::Atlas::tile+field::Atlas::tile/2;
                const size_t y0=(i/cols)*field::Atlas::tile+field::Atlas::tile/2;
                int maxStep=0, samples=0;
                for(int y=-24;y<=24;++y) for(int x=-24;x<=24;++x) {
                    if(x*x+y*y>24*24) continue;
                    const size_t k=4*((y0+y)*atlas.width+x0+x);
                    for(size_t step:{size_t(4),size_t(4)*atlas.width}) {
                        if(atlas.opacity[k+3]<180 || atlas.opacity[k+step+3]<180) continue;
                        for(int c=0;c<3;++c) maxStep=(std::max)(maxStep,
                            std::abs(int(atlas.color[k+c])-int(atlas.color[k+step+c])));
                        ++samples;
                    }
                }
                printf("inlet %zu core samples=%d max RGB step=%d\n",i,samples,maxStep);
                if (!samples) return 48;
            }
            printf("inlet charts=%zu local triangles=%u\n",mesh.inlets.size(),atlas.mesh.draws[1].indexCount/3);
        }
    }
    // R4.0: export the atlas metadata (paths, stock vertex range, stem range)
    // into the current run directory. This replaces the old temporary
    // BuildTemp/atlas.h copy that wrote to one fixed location.
    if (FILE* mf = fopen("river-meta.txt", "w")) {
        fprintf(mf, "%zu %zu %zu\n", base, stock.vb.size()/32,
                plan.stems.empty() ? size_t(0) : plan.stems.back().end);
        for (const auto& p : plan.paths)
            fprintf(mf, "%d %d %d %zu %zu %zu\n", (int)p.frontWater, (int)p.backWater,
                    (int)p.joinsStem, p.frontReceiver, p.backReceiver, p.forkBanks.size());
        fclose(mf);
    }
    // Post-carve ground at full sample resolution for exact water/bed checks.
    if (FILE* tf = fopen("river-terrain-final.bin", "wb")) {
        for (uint32_t r = 0; r < ground.samplesY; ++r)
            for (uint32_t c = 0; c < ground.samplesX; ++c) {
                const uint16_t v = ground.h[ground.index(c, r)];
                fwrite(&v, 2, 1, tf);
            }
        fclose(tf);
    }
    if (ground.mat.size() == ground.h.size()) {
        if (FILE* mf = fopen("river-terrain-final.mat", "wb")) {
            for (uint32_t r = 0; r < ground.samplesY; r += 2)
                for (uint32_t c = 0; c < ground.samplesX; c += 2) {
                    const uint8_t m = ground.mat[ground.index(c, r)];
                    fwrite(&m, 1, 1, mf);
                }
            fclose(mf);
        }
    }
    // R4.4 diagnostics: raw / old-valley-restored / first-pass snapshots.
    if (wantStages && stages.restoredH.size()==ground.h.size() && stages.passAH.size()==ground.h.size()) {
        auto writeH=[&](const char* name,const std::vector<uint16_t>& v) {
            if (FILE* f=fopen(name,"wb")) {
                for (uint32_t r=0;r<ground.samplesY;++r)
                    for (uint32_t c=0;c<ground.samplesX;++c) {
                        const uint16_t x=v[ground.index(c,r)];
                        fwrite(&x,2,1,f);
                    }
                fclose(f);
            }
        };
        writeH("river-terrain-raw.bin",g.h);
        writeH("river-terrain-restored.bin",stages.restoredH);
        writeH("river-terrain-passA.bin",stages.passAH);
        auto writeM=[&](const char* name,const std::vector<uint8_t>& v) {
            if (v.size()!=ground.h.size()) return;
            if (FILE* f=fopen(name,"wb")) {
                for (uint32_t r=0;r<ground.samplesY;r+=2)
                    for (uint32_t c=0;c<ground.samplesX;c+=2) {
                        const uint8_t m=v[ground.index(c,r)];
                        fwrite(&m,1,1,f);
                    }
                fclose(f);
            }
        };
        writeM("river-material-raw.mat",g.mat);
        writeM("river-material-restored.mat",stages.restoredMat);
        writeM("river-material-passA.mat",stages.passAMat);
        printf("R4.4 stages written: raw/restored/passA/final\n");
    }
    {
        c5r::decal::DecalSet ds;
        std::vector<MouthSample> openings;
        BuildBankDecals(plan, recs.data(), recs.size(), W, H, g, ds, &openings,lakeBanks);
        if (lakeBanks && !ds.decals.empty()) return 61;
        // A single inland lake must not get a distributary. A connected
        // receiving sea is eligible, including across a wrapping edge.
        std::vector<SrvFeed::PlotRecord> coast(32);
        for (auto& plot:coast) plot.plotType=2;
        coast[0].plotType=3;
        if (DeltaOpenWater(coast.data(),8,4,true,0)) return 57;
        for (int row=0;row<4;++row)
            for (int col:{0,6,7}) coast[row*8+col].plotType=3;
        if (!DeltaOpenWater(coast.data(),8,4,true,0) ||
             DeltaOpenWater(coast.data(),8,4,false,0)) return 58;
        for (int test=0;test<3;++test) {
            auto blocked=recs;
            for (auto& plot:blocked) {
                if (test==0) plot.route=0;
                if (test==1) plot.improvement=0;
                if (test==2) plot.flags|=16;
            }
            c5r::decal::DecalSet check;
            BuildBankDecals(plan, blocked.data(), blocked.size(), W, H, g, check);
            for (const auto& d:check.decals)
                if (check.textures[d.texture[0]].find("sp_rill_")==0 ||
                    check.textures[d.texture[0]].find("sp_silt_")==0 ||
                    check.textures[d.texture[0]].find("sp_fringe_")==0 ||
                    check.textures[d.texture[0]].find("sp_delta_")==0) return 49;
        }
        if (FILE* f = fopen("river-decals.json", "w")) {
            fprintf(f, "{\"units\":\"world\",\"textures\":[");
            for (size_t k = 0; k < ds.textures.size(); ++k)
                fprintf(f, "%s\"%s\"", k ? "," : "", ds.textures[k].c_str());
            fprintf(f, "],\"decals\":[\n");
            for (size_t di = 0; di < ds.decals.size(); ++di) {
                const auto& d = ds.decals[di];
                const float wx0 = d.rect[0] * g.sx - g.ox;
                const float wy0 = d.rect[1] * g.sy - g.oy;
                const float wx1 = d.rect[2] * g.sx - g.ox;
                const float wy1 = d.rect[3] * g.sy - g.oy;
                fprintf(f, "{\"rect\":[%.4f,%.4f,%.4f,%.4f],\"tex\":[%u,%u,%u],\"nvert\":%u,\"verts\":[",
                        wx0, wy0, wx1, wy1,
                        d.texture[0], d.texture[1], d.texture[2], d.vertexCount);
                for (uint32_t k = 0; k < d.vertexCount; ++k) {
                    const auto& v = ds.vertices[d.firstVertex + k];
                    auto h2f = [](uint16_t h) -> float {
                        const uint32_t s = (h >> 15) & 1, e = (h >> 10) & 31, f = h & 1023;
                        float val;
                        if (e == 0) val = f ? std::ldexp(static_cast<float>(f), -24) : 0.0f;
                        else if (e == 31) val = f ? NAN : INFINITY;
                        else val = std::ldexp(static_cast<float>(f + 1024), static_cast<int>(e) - 25);
                        return s ? -val : val;
                    };
                    const float px = h2f(v.px), py = h2f(v.py);
                    fprintf(f, "%s[%.5f,%.5f,%.5f,%.5f]", k ? "," : "",
                            wx0 + px * (wx1 - wx0), wy0 + py * (wy1 - wy0),
                            h2f(v.u), h2f(v.v));
                }
                fprintf(f, "]}%s\n", di + 1 < ds.decals.size() ? "," : "");
            }
            fprintf(f, "]}\n");
            fclose(f);
        }
    }
    if (unified) {
        BuildShipAnchors(recs.data(),recs.size(),W,g,mesh,base,plan);
        size_t ships=0, missing=0;
        for (size_t i=0;i<recs.size();++i) if (IsGreatRiver(recs[i])) {
            ++ships;
            if (i>=g.riverAnchors.size() || !g.riverAnchors[i].valid) {
                printf("no ship anchor %zu,%zu\n",i%W,i/W);
                ++missing;
            }
        }
        printf("river ship anchors %zu/%zu\n",ships-missing,ships);
        for (size_t i=0;i<recs.size();++i) if (IsGreatRiver(recs[i]) && i<g.riverAnchors.size() && g.riverAnchors[i].valid) {
            const auto& a=g.riverAnchors[i];
            printf("ship anchor %zu,%zu dx=%.2f dy=%.2f z=%.2f yaw=%.3f width=%.2f\n",
                   i%W,i/W,a.dx,a.dy,a.z,a.yaw,a.waterWidth);
        }
        if (missing) return 50;
        if (std::getenv("SP64_R4_REFRESH")) {
            auto restored=g;
            std::unordered_map<size_t,uint32_t> original;
            for (int pass=0;pass<10;++pass) {
                CarveChannel(plan,recs.data(),recs.size(),W,H,restored,nullptr,&original,nullptr,beach,rows);
                LowerWaterEdgePokes(mesh,base,restored,&original);
                if (restored.h!=ground.h || restored.mat!=ground.mat) return 51;
                for (const auto& sample:original) {
                    restored.h[sample.first]=uint16_t(sample.second);
                    if (sample.first<restored.mat.size()) restored.mat[sample.first]=uint8_t(sample.second>>16);
                }
                if (restored.h!=g.h || restored.mat!=g.mat) return 52;
                original.clear();
            }
            const auto signature=GreatRiverMaskHash(recs.data(),recs.size(),W,g.wrapX);
            auto changed=recs;
            for (auto& r:changed) if (IsGreatRiver(r)) {
                const auto old=r;
                r.riverEdges^=1;
                if (GreatRiverMaskHash(changed.data(),changed.size(),W,g.wrapX)==signature) return 53;
                r=old; r.plotType=3;
                if (GreatRiverMaskHash(changed.data(),changed.size(),W,g.wrapX)==signature) return 54;
                r=old; r.feature=-1;
                if (GreatRiverMaskHash(changed.data(),changed.size(),W,g.wrapX)==signature) return 55;
                break;
            }
            BuildShipAnchors(recs.data(),recs.size(),W,g,mesh,0,plan);
            if (!g.riverAnchors.empty()) return 56;
            printf("10 carve/restore cycles and invalidation checks passed\n");
        }
    }
    return WriteRiverSnapshot(plan,recs.data(),recs.size(),W,H,g,1,&mesh)?0:29;
}
