#pragma once
#include "c5r/bake/layers.h"
#include "c5r/bake/bank_texture.h"

namespace srvrender { namespace greatriver {

// Extend only the server's bake table, after the stock checkerboard. Never
// renumber material bytes from the game or mutate the shared coast set.
inline uint8_t AppendBankMaterial(c5r::bake::LayerTables& t, unsigned kind)
{
	if (kind>=6) return 255;
	const auto row = t.sets.size();
	if (row >= c5r::bake::kMaxTextureSets || t.layerCount >= c5r::bake::kMaxLayerIds)
		return 255;
	const c5r::bake::TextureSet* coast = nullptr;
	const c5r::bake::TextureSet* plain = nullptr;
	for (const auto& s : t.sets) {
		if (s.diffuse == "Euro_Coast_D.dds") coast = &s;
		// The private grass row reuses this diffuse with a different height map.
		if (!plain && s.diffuse == "Euro_Plain_D.dds") plain = &s;
	}
	if (!coast || (kind==2 && !plain) || coast->projection != 0) return 255;
	auto bank = *coast;
	bank.id = -2-static_cast<int>(kind);
	if (kind!=2) bank.diffuse=c5r::bake::kBankTints[kind].name;
	else {
		bank.diffuse = plain->diffuse;
		bank.specmap.clear();
	}
	t.sets.push_back(bank);
	t.firstLayerOfMaterial[row] = static_cast<uint8_t>(t.layerCount);
	t.slopeProjected[row] = 0;
	t.setOfLayer.push_back(static_cast<uint32_t>(row));
	t.projectionOfLayer.push_back(0);
	++t.layerCount;
	return static_cast<uint8_t>(row);
}

}} // namespace srvrender::greatriver
