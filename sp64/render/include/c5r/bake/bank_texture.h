#pragma once
#include "c5r/gamefs/gamefiles.h"

namespace c5r { namespace bake {
// Keep the virtual name as a separate GPU cache key in both loaders.
constexpr char kBankRock[] = "sp_river_rock_d.dds";
constexpr char kBankSilt[] = "sp_river_silt_d.dds";
constexpr char kBankSand[] = "sp_river_sand_d.dds";
inline std::string layerSource(const std::string& name) {
    return (name == kBankRock || name == kBankSilt || name == kBankSand) ? "Euro_Coast_D.dds" : name;
}

inline Status readLayerTexture(const gamefs::GameFiles& fs, const std::string& name,
                               std::vector<uint8_t>& bytes) {
    auto st = fs.read(layerSource(name), bytes);
    if (!st.ok() || (name != kBankRock && name != kBankSilt && name != kBankSand)) return st;
    const int dr=name==kBankSand?7:10;
    const int dg=name==kBankSand?18:name==kBankSilt?24:21;
    const int db=name==kBankSand?10:name==kBankSilt?12:8;
    // Legacy BC3: retain all alpha blocks and selector bits, including mips.
    // Leave unknown replacements unmodified.
    if (bytes.size() < 144 || (bytes.size()-128)%16 ||
        std::string(bytes.begin()+84,bytes.begin()+88)!="DXT5") return st;
    for (size_t block=128; block<bytes.size(); block+=16) {
        for (size_t i=block+8; i<block+12; i+=2) {
            const int c=bytes[i] | (bytes[i+1]<<8);
            const int r=c>>11, g=(c>>5)&63, b=c&31;
            // Shift pale limestone toward warm grey, retaining local contrast.
            const int rgb=((r>dr?r-dr:0)<<11) | ((g>dg?g-dg:0)<<5) | (b>db?b-db:0);
            bytes[i]=static_cast<uint8_t>(rgb);
            bytes[i+1]=static_cast<uint8_t>(rgb>>8);
        }
    }
    return st;
}
}}
