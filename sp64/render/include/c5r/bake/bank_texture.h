#pragma once
#include "c5r/gamefs/gamefiles.h"

namespace c5r { namespace bake {
// Keep the virtual name as a separate GPU cache key in both loaders.
struct BankTint { const char* name; int dr,dg,db; };
// RGB565 endpoint offsets, indexed by TerrainTypes. Desert keeps its existing row.
constexpr BankTint kBankTints[] = {
    {"sp_river_grass_d.dds",9,18,10}, {"sp_river_plain_d.dds",7,17,9},
    {nullptr,0,0,0}, {"sp_river_tundra_d.dds",10,20,7},
    {"sp_river_snow_d.dds",4,5,-1}, {"sp_river_rock_d.dds",7,15,6}
};
inline const BankTint* bankTint(const std::string& name) {
    for (const auto& tint:kBankTints)
        if (tint.name && name==tint.name) return &tint;
    return nullptr;
}
inline std::string layerSource(const std::string& name) {
    return bankTint(name) ? "Euro_Coast_D.dds" : name;
}

inline Status readLayerTexture(const gamefs::GameFiles& fs, const std::string& name,
                               std::vector<uint8_t>& bytes) {
    auto st = fs.read(layerSource(name), bytes);
    const auto* tint=bankTint(name);
    if (!st.ok() || !tint) return st;
    const int dr=tint->dr, dg=tint->dg, db=tint->db;
    // Legacy BC3: retain all alpha blocks and selector bits, including mips.
    // Leave unknown replacements unmodified.
    if (bytes.size() < 144 || (bytes.size()-128)%16 ||
        std::string(bytes.begin()+84,bytes.begin()+88)!="DXT5") return st;
    for (size_t block=128; block<bytes.size(); block+=16) {
        for (size_t i=block+8; i<block+12; i+=2) {
            const int c=bytes[i] | (bytes[i+1]<<8);
            const int r=c>>11, g=(c>>5)&63, b=c&31;
            const int blue=b>db?b-db:0;
            const int rgb=((r>dr?r-dr:0)<<11) | ((g>dg?g-dg:0)<<5) | (blue>31?31:blue);
            bytes[i]=static_cast<uint8_t>(rgb);
            bytes[i+1]=static_cast<uint8_t>(rgb>>8);
        }
    }
    return st;
}
}}
