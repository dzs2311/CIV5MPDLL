// greatrivershot - offline prototype for the Great River renderer.
//
// Builds a tile-centre river path from the plot graph, tessellates it into one continuous
// ribbon (no per-tile direction variants) and draws it with the stock river WaterShader
// through c5r::water::RiverRenderer. The land is represented by the cleared background for
// now; in the real server draw the same ribbon is laid over the terrain pass.
//
// Usage: greatrivershot --exe <CivilizationV_DX11.exe> [--game <install root>]
//                     --out <rgba file> [--width W] [--height H]
// Writes width*height*4 bytes RGBA (top-left origin) to --out.
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "c5r/water/water.h"
#include "water_util.h"

using namespace c5r;

namespace {

struct P2 {
    float x = 0, y = 0;
};

std::wstring wide(const std::string& s) {
    std::wstring w;
    w.assign(s.begin(), s.end());
    return w;
}

bool writeAll(const std::string& path, const std::vector<uint8_t>& data) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const size_t n = std::fwrite(data.data(), 1, data.size(), f);
    std::fclose(f);
    return n == data.size();
}

// The prototype's river is a chain of adjacent pointy-top hex tiles.  Tile centres use the
// same world spacing as heightfield::HeightGrid (64 units in x, 64 * 0.866 in y; odd rows
// are shifted by half a tile).  The chain is centred on the world origin.
std::vector<P2> tileCentres() {
    static const int tiles[][2] = {
        {0, 4}, {1, 4}, {2, 4}, {2, 5}, {3, 5}, {4, 5}, {5, 4}, {6, 4}};
    const float sx = 64.0f, sy = 64.0f * 0.8660254f;
    std::vector<P2> out;
    P2 mean;
    for (const auto& t : tiles) {
        P2 p;
        p.x = (t[0] + (t[1] & 1 ? 0.5f : 0.0f)) * sx;
        p.y = t[1] * sy;
        out.push_back(p);
        mean.x += p.x;
        mean.y += p.y;
    }
    mean.x /= out.size();
    mean.y /= out.size();
    for (auto& p : out) {
        p.x -= mean.x;
        p.y -= mean.y;
    }
    return out;
}

// Catmull-Rom sample on the segment p1..p2 at t in [0,1).
P2 catmull(const P2& p0, const P2& p1, const P2& p2, const P2& p3, float t) {
    const float t2 = t * t, t3 = t2 * t;
    P2 r;
    r.x = 0.5f * ((2.0f * p1.x) + (-p0.x + p2.x) * t +
                  (2.0f * p0.x - 5.0f * p1.x + 4.0f * p2.x - p3.x) * t2 +
                  (-p0.x + 3.0f * p1.x - 3.0f * p2.x + p3.x) * t3);
    r.y = 0.5f * ((2.0f * p1.y) + (-p0.y + p2.y) * t +
                  (2.0f * p0.y - 5.0f * p1.y + 4.0f * p2.y - p3.y) * t2 +
                  (-p0.y + 3.0f * p1.y - 3.0f * p2.y + p3.y) * t3);
    return r;
}

std::vector<P2> samplePath(const std::vector<P2>& controls) {
    std::vector<P2> out;
    const int steps = 20;
    for (size_t i = 0; i + 1 < controls.size(); ++i) {
        const P2& p0 = controls[i == 0 ? i : i - 1];
        const P2& p1 = controls[i];
        const P2& p2 = controls[i + 1];
        const P2& p3 = controls[std::min(i + 2, controls.size() - 1)];
        for (int s = 0; s < steps; ++s) out.push_back(catmull(p0, p1, p2, p3, static_cast<float>(s) / steps));
    }
    out.push_back(controls.back());
    return out;
}

// Ribbon vertex layout of the EXE's river mesh (water.h): POSITION float3, TEXCOORD0
// float2, TEXCOORD1 float2, COLOR (not read by the river VS).  TEXCOORD0 uses the
// stock world/64 UV; TEXCOORD1.x is the cross-river coordinate 0..1, .y stays 0.5.
// The ribbon width may vary along the path (tributary taper / mouth flare).
void appendRibbon(water::Mesh& m, const std::vector<P2>& path, const std::vector<float>& widths, float z) {
    if (path.size() != widths.size() || path.size() < 2) return;
    const uint32_t baseVertex = static_cast<uint32_t>(m.vb.size() / 32);
    const size_t n = path.size();
    for (size_t i = 0; i < n; ++i) {
        const P2& p = path[i];
        const P2& a = path[i == 0 ? i : i - 1];
        const P2& b = path[i + 1 == n ? i : i + 1];
        float tx = b.x - a.x, ty = b.y - a.y;
        const float len = std::sqrt(tx * tx + ty * ty);
        if (len > 1e-6f) { tx /= len; ty /= len; } else { tx = 1; ty = 0; }
        const float nx = -ty, ny = tx;
        const float halfWidth = widths[i] * 0.5f;
        const P2 left{p.x + nx * halfWidth, p.y + ny * halfWidth};
        const P2 right{p.x - nx * halfWidth, p.y - ny * halfWidth};
        for (int side = 0; side < 2; ++side) {
            const P2& q = side == 0 ? left : right;
            const float vtx[8] = {
                q.x, q.y, z,
                q.x / 64.0f, q.y / 64.0f,
                side == 0 ? 0.0f : 1.0f, 0.5f,
                0.0f};
            const uint8_t* bytes = reinterpret_cast<const uint8_t*>(vtx);
            m.vb.insert(m.vb.end(), bytes, bytes + sizeof(vtx));
        }
    }
    for (size_t i = 0; i + 1 < n; ++i) {
        const uint32_t l0 = baseVertex + static_cast<uint32_t>(i * 2), r0 = l0 + 1;
        const uint32_t l1 = l0 + 2, r1 = l0 + 3;
        const uint32_t tri[6] = {l0, r0, r1, l0, r1, l1};
        const uint8_t* bytes = reinterpret_cast<const uint8_t*>(tri);
        m.ib.insert(m.ib.end(), bytes, bytes + sizeof(tri));
    }
}

} // namespace

int main(int argc, char** argv) {
    std::string exe, game, out = "greatrivershot.rgba";
    uint32_t width = 960, height = 600;
    float ribbonWidth = 36.0f;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--exe" && i + 1 < argc) exe = argv[++i];
        else if (a == "--game" && i + 1 < argc) game = argv[++i];
        else if (a == "--out" && i + 1 < argc) out = argv[++i];
        else if (a == "--width" && i + 1 < argc) width = static_cast<uint32_t>(std::atoi(argv[++i]));
        else if (a == "--height" && i + 1 < argc) height = static_cast<uint32_t>(std::atoi(argv[++i]));
        else if (a == "--ribbon-width" && i + 1 < argc) ribbonWidth = static_cast<float>(std::atof(argv[++i]));
        else {
            std::fprintf(stderr, "usage: greatrivershot --exe EXE [--game DIR] [--out RGBA] [--width W] [--height H] [--ribbon-width U]\n");
            return 2;
        }
    }
    if (exe.empty()) {
        std::fprintf(stderr, "greatrivershot: --exe is required\n");
        return 2;
    }

    wtest::Device d;
    Status st = d.create(false);
    if (!st.ok()) {
        std::fprintf(stderr, "device: %s\n", st.str().c_str());
        return 6;
    }
    wtest::Target target;
    st = target.create(d.dev, width, height);
    if (!st.ok()) {
        std::fprintf(stderr, "target: %s\n", st.str().c_str());
        return 6;
    }

    water::Renderer river;
    st = river.init(d.dev, wide(exe), wide(game));
    if (!st.ok()) {
        std::fprintf(stderr, "river init: %s\n", st.str().c_str());
        return 4;
    }
    st = river.setHeightField(wtest::flatGrid(28, 16, 0));
    if (!st.ok()) {
        std::fprintf(stderr, "river field: %s\n", st.str().c_str());
        return 4;
    }

    // Main stem: starts at the left boundary edge midpoint of the first Great River tile,
    // runs through the 8 tile centres and then flares into the open-water side (mouth).
    const std::vector<P2> centres = tileCentres();
    P2 d0{centres[1].x - centres[0].x, centres[1].y - centres[0].y};
    {
        const float l = std::sqrt(d0.x * d0.x + d0.y * d0.y);
        d0.x /= l; d0.y /= l;
    }
    P2 d1{centres.back().x - centres[centres.size() - 2].x, centres.back().y - centres[centres.size() - 2].y};
    {
        const float l = std::sqrt(d1.x * d1.x + d1.y * d1.y);
        d1.x /= l; d1.y /= l;
    }
    std::vector<P2> controls;
    // First tile's left (upstream) edge midpoint, 32 units from the centre.
    controls.push_back({centres.front().x - d0.x * 32.0f, centres.front().y - d0.y * 32.0f});
    controls.insert(controls.end(), centres.begin(), centres.end());
    controls.push_back({centres.back().x + d1.x * 64.0f, centres.back().y + d1.y * 64.0f});
    controls.push_back({centres.back().x + d1.x * 128.0f, centres.back().y + d1.y * 128.0f});
    const std::vector<P2> path = samplePath(controls);
    std::vector<float> widths(path.size(), ribbonWidth);
    for (size_t i = 0; i < path.size(); ++i) {
        if (i > 160) {
            const float t = std::min(1.0f, static_cast<float>(i - 160) / 40.0f);
            const float s = t * t * (3.0f - 2.0f * t);
            widths[i] = ribbonWidth + (160.0f - ribbonWidth) * s;
        }
    }

    // A narrow river following the hex edges TL-T-TR-T of tile (1,4)->(2,4) ...
    // ... ending at the top vertex of the Great River tile (2,4).  The vertex chain is
    // three hex edges of the prototype lattice (no smooth centre-line here).
    const float R = 64.0f / std::sqrt(3.0f);
    const float edgeLowY = -27.7128f - R * 0.5f;   // TL/TR vertices of the two land/edge tiles
    const float edgeHighY = -27.7128f + R;         // top vertex of tile (2,4)
    const std::vector<P2> edgePath = {
        {-164.0f, edgeLowY}, {-132.0f, edgeHighY}, {-100.0f, edgeLowY}, {-68.0f, edgeHighY}};
    const std::vector<float> edgeWidths(edgePath.size(), 8.0f);
    // A tapered connector from the Great River centreline to that vertex.
    const std::vector<P2> connectorPath = {{-68.0f, -27.7128f}, {-68.0f, edgeHighY}};
    const std::vector<float> connectorWidths = {24.0f, 8.0f};

    water::Mesh mesh;
    mesh.stride = 32;
    mesh.indexFormat = DXGI_FORMAT_R32_UINT;
    appendRibbon(mesh, path, widths, 10.117f);
    appendRibbon(mesh, edgePath, edgeWidths, 10.118f);
    appendRibbon(mesh, connectorPath, connectorWidths, 10.118f);
    water::Mesh::Draw draw;
    draw.topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    draw.indexCount = static_cast<uint32_t>(mesh.ib.size() / 4);
    draw.pass = 4;
    mesh.draws.push_back(draw);
    st = river.setMesh(water::System::River, mesh);
    if (!st.ok()) {
        std::fprintf(stderr, "river mesh: %s\n", st.str().c_str());
        return 4;
    }

    const terrain::Camera cam = wtest::downCamera(0, 0, 600, width, height);
    water::FrameInputs in;
    in.cam = cam;
    in.fields = river.stockFields();
    in.world = water::worldFromGrid(wtest::flatGrid(28, 16, 0));
    water::Options opts;
    opts.ocean = false;
    opts.waves = false;
    opts.rivers = true;

    const float land[4] = {0.31f, 0.42f, 0.24f, 1.0f};
    d.ctx->ClearRenderTargetView(target.rtv, land);
    water::FrameStats stats;
    st = river.draw(d.ctx, target.rtv, nullptr, in, opts, &stats);
    if (!st.ok()) {
        std::fprintf(stderr, "river draw: %s\n", st.str().c_str());
        return 4;
    }
    std::vector<uint8_t> rgba;
    st = target.read(d.ctx, rgba);
    if (!st.ok()) {
        std::fprintf(stderr, "readback: %s\n", st.str().c_str());
        return 6;
    }
    if (!writeAll(out, rgba)) {
        std::fprintf(stderr, "cannot write %s\n", out.c_str());
        return 1;
    }
    std::printf("greatrivershot: %ux%u riverDraws=%u pass=%d -> %s\n", width, height, stats.riverDraws,
                stats.riverPassUsed, out.c_str());
    return 0;
}
