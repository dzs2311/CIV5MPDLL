#include <cstdio>
#include <cmath>
#include <vector>
#include <string>
#include <cstring>
#include "c5r/arc/arc.h"
#include "c5r/heightfield/heightfield.h"
namespace c5r { namespace arc {
void plotToWorldXY(const heightfield::HeightGrid& g, int32_t gx, int32_t gy, float out[2], float sampleOut[2]) {
    const float hx = static_cast<float>(gx - (gy >> 1)), hy = static_cast<float>(gy);
    const float* m = g.hexToWorld;
    const float x = hx * m[0] + hy * m[4] + m[12];
    const float y = hx * m[1] + hy * m[5] + m[13];
    out[0] = x * g.sx - g.ox;
    out[1] = y * g.sy - g.oy;
    if (sampleOut) { sampleOut[0] = x; sampleOut[1] = y; }
}
float worldWidth(const heightfield::HeightGrid& g) { return (g.wrapX && g.samplesX > 0) ? float(g.samplesX - 1) * g.sx : 0.0f; }
}}
namespace c5r { namespace heightfield {
float heightAtSample(const HeightGrid& g, int x, int y) {
    if (g.samplesX == 0 || g.samplesY == 0) return 0.0f;
    if (g.wrapX) { const int w = (int)g.samplesX; x = ((x % w) + w) % w; }
    if (x < 0 || y < 0 || x >= (int)g.samplesX || y >= (int)g.samplesY) return 0.0f;
    return (float)g.h[g.index((uint32_t)x, (uint32_t)y)] * (1.0f / 255.0f) * g.sz;
}
}}
#include "render/srv_greatriver.h"
#include "render/srv_greatriver_shore.h"
namespace c5r { namespace liveterrain {
const CoastStyle& CoastStyles::lookup(int kind) const { static CoastStyle z; return (kind >= 0 && kind < kKinds && present[kind]) ? style[kind] : z; }
int StripMaterials::find(uint32_t id) const { for (size_t k = 0; k < rowId.size(); ++k) if (rowId[k] == id) return (int)k; return -1; }
uint8_t StripMaterials::resolveBand(int code) const { if (code == -1) return kNoMaterial; int r = find(0x110000u | unsigned(code)); if (r < 0) r = find(0x100000u | unsigned(code)); return (r < 0 || r > 0xFE) ? kNoMaterial : (uint8_t)r; }
}}
#include "render/srv_greatriver_decals.h"
namespace c5r { namespace bake {
uint16_t floatToHalf(float f) {
    uint32_t u; std::memcpy(&u, &f, 4);
    const uint32_t sign = (u >> 16) & 0x8000u;
    const uint32_t a = u & 0x7FFFFFFFu;
    if (a >= 0x7F800000u) return (uint16_t)(sign | (a > 0x7F800000u ? 0x7E00u | ((a >> 13) & 0x3FFu) : 0x7C00u));
    if (a >= 0x477FF000u) return (uint16_t)(sign | 0x7C00u);
    if (a < 0x38800000u) {
        if (a < 0x33000000u) return (uint16_t)(sign);
        const uint32_t e = a >> 23;
        const uint32_t m = (a & 0x7FFFFFu) | 0x800000u;
        const uint32_t shift = 126u - e;
        uint32_t q = m >> shift;
        const uint32_t rem = m & ((1u << shift) - 1u);
        const uint32_t halfway = 1u << (shift - 1u);
        if (rem > halfway || (rem == halfway && (q & 1u))) ++q;
        return (uint16_t)(sign | q);
    }
    uint32_t v = a - 0x38000000u;
    const uint32_t rem = v & 0x1FFFu;
    v >>= 13;
    if (rem > 0x1000u || (rem == 0x1000u && (v & 1u))) ++v;
    return (uint16_t)(sign | v);
}
}}
namespace srvrender { void RNote(const char* fmt, ...) {} }
using namespace srvrender::greatriver;
static int W = 128, H = 80;
static size_t idx(int x, int y) { return (size_t)y * W + x; }
int main(int argc, char** argv) {
    bool failed = false;
    // Outside wall rises sooner, inside shelf stays low. Both join the same waterline.
    for (int side = -1; side <= 1; ++side) {
        float prev = 0.0f;
        for (int i = 0; i <= 140; ++i) {
            const float z = BankCarveZ(i * 0.1f, 1, 11, 12, 10, float(side));
            if (!std::isfinite(z) || z < prev || (i == 80 && std::fabs(z - 11) > 0.001f) ||
                (i == 140 && std::fabs(z - 12) > 0.001f)) failed = true;
            prev = z;
        }
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    SrvFeed::PlotRecord empty;
    std::vector<SrvFeed::PlotRecord> recs((size_t)W * H, empty);
    for (auto& r : recs) { r.known = 0xFF; r.plotType = 2; r.feature = -1; r.riverEdges = 0; }
    srvrender::LiveTerrainFeatureArtTagSeen(7, "ART_DEF_FEATURE_SP_GREAT_RIVER");
    std::vector<std::pair<int,int>> chain = {{38,45},{37,45},{37,46},{36,47},{36,48},{36,49},{36,50},{35,50},{34,50},{33,51},{32,51},{32,52},{31,52},{30,53},{31,54},{31,55}};
    for (size_t i = 0; i < chain.size(); ++i) {
        auto& r = recs[idx(chain[i].first, chain[i].second)];
        r.feature = 7;
        r.terrain = int8_t((i / 3) % 5);
    }
    // mouth water block: outlet water is (32,56)
    for (int y = 55; y <= 58; ++y) for (int x = 30; x <= 35; ++x) { recs[idx(x,y)].plotType = 3; }
    for (auto& t : chain) recs[idx(t.first,t.second)].plotType = 2;
    // scenario: which thin rivers meet the chain (arg 3)
    std::string scenario = argc > 3 ? argv[3] : "all";
    const bool scSource = scenario == "all" || scenario == "source" || scenario == "two";
    const bool scMid1 = scenario == "all" || scenario == "mid1" || scenario == "two";
    const bool scMid2 = scenario == "mid2" || scenario == "two";
    if (scSource) recs[idx(38,45)].riverEdges |= 4;   // preserved thin river at the source dock (NE edge bit 4)
    if (scMid1) recs[idx(35,48)].riverEdges |= 2;     // mid-chain tributary on the west side
    if (scMid2) recs[idx(36,46)].riverEdges |= 2;     // second mid-chain tributary
    c5r::heightfield::HeightGrid g;
    g.mapW = W; g.mapH = H + 4; g.samplesX = W * 64; g.samplesY = (H + 4) * 64;
    g.wrapX = true;
    g.sx = 1.0f; g.sy = 0.8660254f; g.sz = 0.2f;
    g.ox = (float)g.samplesX / 2.0f; g.oy = (float)g.samplesY / 2.0f * 0.8660254f;
    g.waterZ = 10.117f;
    const float m[16] = {64, 0, 0, 0, 32, 64, 0, 0, 0, 0, 0, 0, 32, 128, 0, 1};
    for (int i = 0; i < 16; ++i) g.hexToWorld[i] = m[i];
    // height: land 12.0, ocean 9.0
    g.h.assign((size_t)g.samplesX * g.samplesY, (uint16_t)(12.0f / 0.2f * 255.0f));
    for (int y = 0; y < (int)g.samplesY; ++y)
        for (int x = 0; x < (int)g.samplesX; ++x) {
            int gx = x / 64, gy = y / 64;
            // grid plots: map row = gy - 2? (wrap: rows 2..H+2). Use storage conversion: plot (gx-? , gy-2): for wrap x, q = gx - (gy>>1) ...
            int rr = gy - 2;
            if (rr < 0 || rr >= H) continue;
            int qq = gx - (gy >> 1);
            int px = qq + (rr >> 1);
            if (px < 0 || px >= W) continue;
            if (recs[idx(px, rr)].plotType == 3) g.h[g.index(x, y)] = (uint16_t)(9.0f / 0.2f * 255.0f);
        }
    std::vector<RiverPath> paths; std::vector<P2> docks;
    BuildPaths(recs.data(), recs.size(), W, H, g, paths, &docks);
    FILE* f = fopen(argv[1], "wb");
    fprintf(f, "{\n\"docks\":[");
    for (size_t i = 0; i < docks.size(); ++i) fprintf(f, "%s[%.2f,%.2f]", i?",":"", docks[i].x, docks[i].y);
    fprintf(f, "],\n\"paths\":[\n");
    for (size_t i = 0; i < paths.size(); ++i) {
        auto& p = paths[i];
        const auto sec = BuildBankSections(p, g);
        fprintf(f, "{\"prio\":%d,\"bank\":%d,\"pts\":[", p.waterPriority, (int)p.bankDecal);
        for (size_t k = 0; k < sec.size(); ++k)
            fprintf(f, "%s[%.2f,%.2f,%.3f,%.3f,%.3f,%.3f]", k?",":"", sec[k].centre.x, sec[k].centre.y, sec[k].scale, sec[k].surfaceZ, sec[k].leftFactor, sec[k].rightFactor);
        fprintf(f, "]}%s\n", i+1<paths.size()?",":"");
    }
    fprintf(f, "],\n\"decals\":[\n");
    std::vector<MouthSample> openings;
    c5r::decal::DecalSet ds; BuildBankDecals(recs.data(), recs.size(), W, H, g, ds, &openings);
    std::set<uint32_t> materials;
    for (const auto& decal : ds.decals) materials.insert(decal.texture[0]);
    if (openings.empty() || !materials.count(0) || !materials.count(4) ||
        !materials.count(5) || !materials.count(6)) failed = true;
    printf("bank materials=%zu mouth samples=%zu\n", materials.size(), openings.size());
    for (size_t di = 0; di < ds.decals.size(); ++di) {
        auto& d = ds.decals[di];
        fprintf(f, "{\"rect\":[%.2f,%.2f,%.2f,%.2f],\"tex\":[%u,%u,%u],\"nvert\":%u,\"verts\":[", d.rect[0],d.rect[1],d.rect[2],d.rect[3], d.texture[0],d.texture[1],d.texture[2], d.vertexCount);
        for (uint32_t k = 0; k < d.vertexCount; ++k) {
            auto& v = ds.vertices[d.firstVertex + k];
            // decode half
            auto h2f = [](uint16_t h) -> float {
                uint32_t s = (h >> 15) & 1, e = (h >> 10) & 31, f = h & 1023; float v;
                if (e == 0) v = f ? ldexpf((float)f, -24) : 0.0f;
                else if (e == 31) v = f ? NAN : INFINITY;
                else v = ldexpf((float)(f + 1024), (int)e - 25);
                return s ? -v : v;
            };
            float px = h2f(v.px), py = h2f(v.py), u = h2f(v.u), vv = h2f(v.v);
            fprintf(f, "%s[%.5f,%.5f,%.5f,%.5f]", k?",":"", px, py, u, vv);
        }
        fprintf(f, "]}%s\n", di+1<ds.decals.size()?",":"");
    }
    fprintf(f, "]}\n"); fclose(f);
    printf("paths=%zu decals=%zu docks=%zu\n", paths.size(), ds.decals.size(), docks.size());
    for (size_t i = 0; i < paths.size(); ++i) printf("path %zu prio=%d bank=%d pts=%zu\n", i, paths[i].waterPriority, (int)paths[i].bankDecal, paths[i].pts.size());
    for (auto& d : ds.decals) printf("decal rect=(%.1f,%.1f)-(%.1f,%.1f) n=%u\n", d.rect[0],d.rect[1],d.rect[2],d.rect[3], d.vertexCount);
    // ---- mesh probe ----
    {
        c5r::water::Mesh mesh; std::vector<P2> docks2;
        BuildMesh(recs.data(), recs.size(), W, H, g, mesh, &docks2);
        printf("mesh vb=%zu ib=%zu draws=%zu docks=%zu\n", mesh.vb.size(), mesh.ib.size(), mesh.draws.size(), docks2.size());
        if (argc > 2) {
            std::string pre = argv[2];
            if (FILE* mf = fopen((pre + "_mesh.bin").c_str(), "wb")) { fwrite(mesh.vb.data(), 1, mesh.vb.size(), mf); fclose(mf); }
            if (FILE* mf = fopen((pre + "_mesh_idx.bin").c_str(), "wb")) { fwrite(mesh.ib.data(), 1, mesh.ib.size(), mf); fclose(mf); }
            if (FILE* mf = fopen((pre + "_meta.txt").c_str(), "w")) { fprintf(mf, "%d %d %f %f %f %f %f %f %d %d\n", W, H, g.waterZ, g.ox, g.oy, g.sx, g.sy, g.sz, g.samplesX, g.samplesY); fclose(mf); }
        }
    }
    // ---- carve probe ----
    {
        std::vector<uint16_t> before = g.h;
        const std::vector<GreatHex> cellsW = BuildGreatHexes(recs.data(), W, H, g, false);
        const bool changed = CarveChannel(recs.data(), recs.size(), W, H, g);
        size_t mouths = 0;
        for (const auto& path : paths) {
            if (path.zOverride.size() != path.pts.size()) continue;
            auto checkMouth = [&](float z) {
                ++mouths;
                printf("mouth lift %.3f\n", z - g.waterZ);
                if (std::fabs(z - g.waterZ - kMouthEndLift) > 0.001f) failed = true;
            };
            if (path.frontWater) checkMouth(path.zOverride.front());
            if (path.backWater) checkMouth(path.zOverride.back());
            size_t buried = 0;
            float worst = 0;
            for (size_t i = 0; i < path.pts.size(); ++i) {
                float dz = RiverTerrainZ(g, path.pts[i]) - path.zOverride[i];
                if (dz > 0) {
                    if (i == 0 || RiverTerrainZ(g, path.pts[i-1]) <= path.zOverride[i-1])
                        printf("range start %zu xy %.1f %.1f\n", i, path.pts[i].x, path.pts[i].y);
                    ++buried;
                }
                worst = (std::max)(worst, dz);
            }
            printf("profile priority=%d buried=%zu/%zu maxDepth=%.3f\n",
                   path.waterPriority, buried, path.pts.size(), worst);
            if (buried) failed = true;
        }
        if (!mouths) failed = true;
        int minDrawn = 999, maxDrawn = -1; size_t grSamples = 0; size_t changedSamples = 0;
        size_t changedNonGr = 0;
        for (int r = 0; r < (int)g.samplesY; r += 1)
            for (int c = 0; c < (int)g.samplesX; c += 1) {
                uint16_t a = before[g.index(c, r)], b = g.h[g.index(c, r)];
                if (a == b) continue;
                ++changedSamples;
                // which plot? sample (c,r): grid plot (c/64, r/64); wrap map: plot = (gx, gy-2)? x: hexagonal grid tile; use hex containment via tile centre index: cx=floor(c/64), cy=floor(r/64)
                const float wx = c * g.sx - g.ox, wy = r * g.sy - g.oy;
                bool isGr = false;
                for (const GreatHex& cell : cellsW) {
                    if (wx < cell.minx || wx > cell.maxx || wy < cell.miny || wy > cell.maxy) continue;
                    bool inside = true;
                    for (int e2 = 0; e2 < 6; ++e2) {
                        const P2& a2 = cell.c[e2]; const P2& b2 = cell.c[(e2 + 1) % 6];
                        if ((b2.x - a2.x) * (wy - a2.y) - (b2.y - a2.y) * (wx - a2.x) < -0.01f) { inside = false; break; }
                    }
                    if (inside) { isGr = true; break; }
                }
                if (!isGr) ++changedNonGr;
                if (isGr) {
                    ++grSamples;
                    int drawn = (b >> 8);
                    if (drawn < minDrawn) minDrawn = drawn;
                    if (drawn > maxDrawn) maxDrawn = drawn;
                }
            }
        printf("carve changed=%d samples=%zu grSamples=%zu nonGrChanged=%zu minDrawnByte=%d (%.2f) maxDrawnByte=%d\n",
               (int)changed, changedSamples, grSamples, changedNonGr, minDrawn, minDrawn*0.2, maxDrawn);
    }
    {
        std::vector<RiverPath> all;
        std::vector<P2> dk;
        BuildPaths(recs.data(), recs.size(), W, H, g, all, &dk, true);
        int thin = 0, mainp = 0, conn = 0;
        for (auto& p : all) { if (p.waterPriority == 3) ++thin; else if (p.waterPriority == 0) ++mainp; else if (p.waterPriority == 2) ++conn; }
        printf("ALL paths=%zu main=%d conn=%d thin=%d\n", all.size(), mainp, conn, thin);
        for (auto& p : all) if (p.waterPriority == 3) printf("  thin pts=%zu first=(%.1f,%.1f) last=(%.1f,%.1f)\n", p.pts.size(), p.pts.front().x, p.pts.front().y, p.pts.back().x, p.pts.back().y);
        if (argc > 2) {
            std::string dn = argv[1]; const size_t dot = dn.rfind(".json"); if (dot != std::string::npos) dn.resize(dot);
            dn += "_all.json";
            if (FILE* fa = fopen(dn.c_str(), "wb")) {
                fprintf(fa, "{\n\"paths\":[\n");
                for (size_t pi = 0; pi < all.size(); ++pi) {
                    const RiverPath& rp = all[pi];
                    const auto sec = BuildBankSections(rp, g);
                    fprintf(fa, "{\"prio\":%d,\"bank\":%d,\"pts\":[", rp.waterPriority, (int)rp.bankDecal);
                    for (size_t k = 0; k < sec.size(); ++k)
                        fprintf(fa, "%s[%.3f,%.3f,%.4f,%.4f,%.4f,%.4f]", k?",":"", sec[k].centre.x, sec[k].centre.y, sec[k].scale, sec[k].surfaceZ, sec[k].leftFactor, sec[k].rightFactor);
                    fprintf(fa, "]}%s\n", pi + 1 < all.size() ? "," : "");
                }
                fprintf(fa, "]}\n"); fclose(fa);
            }
        }
    }    // ---- Plan A probes ----
    {
        float worstBelow = -1e9f, zmin = 1e30f, zmax = -1e30f;
        size_t totalPts = 0, branches = 0;
        for (const auto& p : paths) {
            if (p.waterPriority > 0) ++branches;
            for (size_t k = 0; k < p.pts.size() && k < p.zOverride.size(); ++k) {
                const float tz = RiverTerrainZ(g, p.pts[k]);
                worstBelow = std::max(worstBelow, tz - p.zOverride[k]);
                zmin = std::min(zmin, p.zOverride[k]); zmax = std::max(zmax, p.zOverride[k]);
                ++totalPts;
            }
        }
        printf("planA surface z=[%.2f,%.2f] worst (terrain - surface)=%.3f (must be < 0) branchPaths=%zu pts=%zu\n", zmin, zmax, worstBelow, branches, totalPts);
    }
    {
        g.mat.assign(g.h.size(), (uint8_t)18);
        c5r::liveterrain::CoastStyles st; c5r::liveterrain::StripMaterials mm;
        st.present[0] = true; st.style[0].terrainHigh = 5; st.style[0].terrainLow = 5;
        st.style[0].offset[1] = -1.5f; st.style[0].offset[3] = 1.5f;
        mm.rowId = {0x100005u, 0x110005u};
        std::vector<uint8_t> before = g.mat;
        const size_t changed = PaintLakeShore(recs.data(), recs.size(), W, H, g, st, mm);
        const auto cellsW = BuildGreatHexes(recs.data(), W, H, g, false);
        size_t outside = 0, total = 0;
        for (int r = 0; r < (int)g.samplesY; ++r) for (int c = 0; c < (int)g.samplesX; ++c) {
            const size_t i = g.index(c, r);
            if (before[i] == g.mat[i]) continue;
            ++total;
            const float wx = c * g.sx - g.ox, wy = r * g.sy - g.oy;
            bool in = false;
            for (const GreatHex& cell : cellsW) {
                if (wx < cell.minx || wx > cell.maxx || wy < cell.miny || wy > cell.maxy) continue;
                bool inside = true;
                for (int e2 = 0; e2 < 6; ++e2) { const P2& a2 = cell.c[e2]; const P2& b2 = cell.c[(e2+1)%6]; if ((b2.x-a2.x)*(wy-a2.y)-(b2.y-a2.y)*(wx-a2.x) < -0.01f) { inside=false; break; } }
                if (inside) { in = true; break; }
            }
            if (!in) ++outside;
        }
        printf("shore painted=%zu totalChanged=%zu outsideGR=%zu\n", changed, total, outside);
    }
    if (argc > 2) {
        std::string pre = argv[2];
        const int st = 2;
        const int cw = (int)g.samplesX / st, ch = (int)g.samplesY / st;
        if (FILE* tf = fopen((pre + "_terrain.bin").c_str(), "wb")) {
            for (int r = 0; r < ch; ++r) for (int c = 0; c < cw; ++c) {
                uint16_t v = g.h[g.index((uint32_t)(c * st), (uint32_t)(r * st))];
                fwrite(&v, 2, 1, tf);
            }
            fclose(tf);
        }
        if (FILE* mf = fopen((pre + "_terrain_meta.txt").c_str(), "w")) { fprintf(mf, "%d %d %d %f %f %f %f %f\n", cw, ch, st, g.sx, g.sy, g.sz, g.ox, g.oy); fclose(mf); }
    }
    return failed ? 1 : 0;
}





