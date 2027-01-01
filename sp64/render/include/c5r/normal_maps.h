#pragma once
#include <d3d11.h>
#include <map>
#include <string>
#include <vector>
#include <memory>
#include <cstdint>
#include <cmath>

namespace c5m { class TableSource; }
namespace c5r {
// Register before preparing models. Both names are lower-case VFS basenames.
// A zero strength disables the binding. Negative greenSign selects flipped Y.
struct NormalMap {
    std::string file;
    float strength = 0, greenSign = 1;
    std::vector<uint8_t> bytes;
    bool attempted = false;
};
class NormalMaps {
    std::map<std::string, NormalMap> bindings_;
public:
    const std::map<std::string,NormalMap>& entries() const { return bindings_; }
    void load(c5m::TableSource& db);
    void bind(const std::string& diffuse, const std::string& normal, float strength=1, float greenSign=1) {
        if (diffuse.empty()) return;
        auto& b=bindings_[diffuse];
        b=NormalMap{};
        if (normal.empty() || !std::isfinite(strength) || strength<=0) return;
        b.file=normal;
        b.strength=strength>2 ? 2 : strength;
        b.greenSign=greenSign<0 ? -1.f : 1.f;
    }
    // Reserved VFS suffix is explicit opt-in, unlike ordinary stock *_normal.dds.
    // Remember misses too. Do not probe the filesystem every frame.
    template<class Exists> void discover(const std::string& diffuse, Exists exists) {
        if (diffuse.empty() || bindings_.count(diffuse)) return;
        const auto file=diffuse.substr(0,diffuse.rfind('.')) + "_sp64_normal.dds";
        bind(diffuse,exists(file) ? file : std::string());
    }
    template<class Read> const NormalMap* resolve(const std::string& diffuse, Read read) {
        auto it=bindings_.find(diffuse);
        if (it==bindings_.end() || !it->second.strength) return nullptr;
        auto& b=it->second;
        if (!b.attempted) {
            b.attempted=true;
            if (!read(b.file,b.bytes)) b.bytes.clear();
        }
        return b.bytes.empty() ? nullptr : &b;
    }
};

// Per-device, colour-only detail pass. Reuses the live vertex stream and palette.
enum class NormalUV { Landmark, Unit };
class NormalPass {
    const NormalUV layout_;
    struct State;
    std::unique_ptr<State> state_;
public:
    explicit NormalPass(NormalUV layout);
    ~NormalPass();
    void reset();
    void draw(ID3D11DeviceContext* ctx, const NormalMap& map, const D3D11_VIEWPORT& vp,
              const void* viewProjection, UINT indices, UINT instances, UINT start, INT base,
              ID3D11PixelShader* ps, ID3D11BlendState* blend, ID3D11DepthStencilState* depth);
};
}
